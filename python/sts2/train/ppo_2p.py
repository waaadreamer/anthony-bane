"""
Production Centralized 2-Player Co-op PPO Trainer (STSN-2P, T=256, M=128).

High-Utilization Multi-GPU RTX 5090 Architecture:
  - Single centralized policy controlling BOTH players with arbitrary interleaved play.
  - 100% lossless warm-start from 1P SOTA STSN v26 (135M) checkpoints via `--init-1p-ckpt`.
  - Optional Stage-0 adapter + critic warmup (`--adapter-warmup-iters`) before full backbone PPO.
  - 2-Half Async Ping-Pong Rollout (`ThreadPoolExecutor`) hiding C++ `CoopVecEnv` stepping behind
    compiled GPU inference, with pinned CPU staging + GPU-resident rollout `obs_buf` (zero H2D
    during PPO epochs!).
  - `torch.compile` + `DDP(gradient_as_bucket_view=True, bf16_compress_hook)` + `model.no_sync()`
    for multi-chunk gradient accumulation + FlashAttention-2 native Q/K-aug SDPA + `grad_ckpt`.
  - Dual-timescale Semi-MDP GAE (`compute_semimdp_dual_gae`), TwoHot distributional value heads,
    1-bit Privileged Critic (50% priv dropout), symmetric per-player `aux_hp` BCE loss, EMA,
    WSD / Cosine LR schedules, and Distributed Unbiased Multi-Seed 21-Pair Evaluation (`has_priv=0`).
"""
from __future__ import annotations

import argparse
import contextlib
import copy
import json
import math
import os
import time
from collections import deque
from concurrent.futures import Future, ThreadPoolExecutor
from pathlib import Path
from typing import Any

import numpy as np
import torch
import torch.distributed as dist
import torch.nn as nn
import torch.nn.functional as F
from torch.nn.parallel import DistributedDataParallel as DDP

from sts2.env.coop_vec_env import (
    COOP_CHAR_PAIRS,
    COOP_NUM_CHAR_PAIRS,
    CoopVecEnv,
)
from sts2.model.layers import twohot_ce_loss, update_ema
from sts2.model.transformer_2p import E2Ev4CoopModelConfig, E2Ev4CoopTransformer
from sts2.train.gae import (
    compute_combat_end_hp_targets,
    compute_semimdp_dual_gae,
    normalize_masked_global,
)
from sts2.train.muon import HybridMuonAdamW

OBS_KEYS_PUBLIC: tuple[str, ...] = (
    "globals_2p",
    "relic_bits_2p",
    "player_2p_ctx",
    "shared_2p_ctx",
    "act_types",
    "act_eids",
    "act_feats",
    "act_owners",
    "deck_eids_2p",
    "deck_counts_2p",
    "deck_meta_2p",
    "relic_eids_2p",
    "p_pwr_ids_2p",
    "p_pwr_amts_2p",
    "e_pwr_tok",
    "e_pwr_ids",
    "e_pwr_amts",
    "cand_mask",
    "cand_src_tok",
    "cand_dst_tok",
    "cand_sem_type",
    "cand_feats",
    "cand_owners",
    "is_macro",
)
OBS_KEYS_PRIV: tuple[str, ...] = (
    "priv_globals",
    "priv_tok_types",
    "priv_tok_eids",
    "priv_tok_feats",
)
OBS_KEYS_ALL: tuple[str, ...] = OBS_KEYS_PUBLIC + OBS_KEYS_PRIV


def split_coop_muon_adamw_params(
    model: nn.Module,
) -> tuple[list[nn.Parameter], list[nn.Parameter]]:
    """Split trainable params into Muon (hidden 2D Transformer matrices) vs AdamW."""
    muon_params: list[nn.Parameter] = []
    adamw_params: list[nn.Parameter] = []
    for raw_name, p in model.named_parameters():
        if not p.requires_grad:
            continue
        name = raw_name.replace("module.", "").replace("_orig_mod.", "")
        is_hidden_2d = p.ndim == 2 and (
            name.startswith("blocks.")
            or name.startswith("mq_pool.")
            or name.startswith("cand_blocks.")
        )
        if is_hidden_2d:
            muon_params.append(p)
        else:
            adamw_params.append(p)
    return muon_params, adamw_params


def build_optimizer(
    model: nn.Module,
    lr: float,
    weight_decay: float,
    use_muon: bool,
    device: torch.device,
    compile_ns: bool = False,
) -> torch.optim.Optimizer:
    if use_muon:
        muon_p, adamw_p = split_coop_muon_adamw_params(model)
        if len(muon_p) > 0:
            return HybridMuonAdamW(
                muon_params=muon_p,
                adamw_params=adamw_p,
                lr=lr,
                weight_decay=weight_decay,
                use_fused_adamw=(device.type == "cuda"),
                compile_ns=bool(compile_ns and device.type == "cuda"),
            )
    params = [p for p in model.parameters() if p.requires_grad]
    kwargs: dict[str, Any] = {"lr": lr, "weight_decay": weight_decay, "eps": 1e-5}
    if device.type == "cuda":
        kwargs["fused"] = True
    return torch.optim.AdamW(params, **kwargs)


def set_backbone_frozen(model: E2Ev4CoopTransformer, freeze: bool) -> None:
    if not freeze:
        for p in model.parameters():
            p.requires_grad_(True)
        return
    adapter_ids = {id(p) for p in model.get_2p_adapter_parameters(include_heads=True)}
    for p in model.parameters():
        p.requires_grad_(id(p) in adapter_ids)


def compute_combat_end_return_targets(
    is_macro: torch.Tensor,
    dones: torch.Tensor,
    combat_ended: torch.Tensor,
    rew_combat: torch.Tensor,
) -> tuple[torch.Tensor, torch.Tensor]:
    """Propagate terminal combat-end reward backward across EVERY step of each completed combat."""
    T, N = is_macro.shape
    targets = torch.zeros((T, N), dtype=torch.float32)
    mask = torch.zeros((T, N), dtype=torch.float32)
    cur_ret = torch.zeros((N,), dtype=torch.float32)
    cur_valid = torch.zeros((N,), dtype=torch.float32)
    for t in range(T - 1, -1, -1):
        mac = is_macro[t].ne(0)
        done = dones[t].ne(0)
        cend = combat_ended[t].ne(0)
        cur_valid = torch.where(mac | done, torch.zeros_like(cur_valid), cur_valid)
        cur_ret = torch.where(mac | done, torch.zeros_like(cur_ret), cur_ret)
        end_cbt = (~mac) & cend
        cur_ret = torch.where(end_cbt, rew_combat[t].float(), cur_ret)
        cur_valid = torch.where(end_cbt, torch.ones_like(cur_valid), cur_valid)
        step_m = (~mac).float() * cur_valid
        targets[t] = cur_ret * step_m
        mask[t] = step_m
    return targets, mask


def _as_tensor(x: Any) -> torch.Tensor:
    return x if isinstance(x, torch.Tensor) else torch.from_numpy(x)


def _copy_obs_into_pinned_and_dev(
    obs_np: dict[str, np.ndarray],
    pin_buf: dict[str, torch.Tensor],
    dev_buf: dict[str, torch.Tensor],
    keys: tuple[str, ...],
) -> None:
    for k in keys:
        pin_buf[k].copy_(torch.from_numpy(obs_np[k]))
        dev_buf[k].copy_(pin_buf[k], non_blocking=True)


def _forward_model(
    model: nn.Module,
    obs_dev: dict[str, torch.Tensor],
    has_priv: torch.Tensor | None = None,
) -> tuple[torch.Tensor, torch.Tensor, torch.Tensor, torch.Tensor, torch.Tensor]:
    return model(
        obs_dev["globals_2p"],
        obs_dev["relic_bits_2p"],
        obs_dev["player_2p_ctx"],
        obs_dev["shared_2p_ctx"],
        obs_dev["act_types"],
        obs_dev["act_eids"],
        obs_dev["act_feats"],
        obs_dev["act_owners"],
        obs_dev["deck_eids_2p"],
        obs_dev["deck_counts_2p"],
        obs_dev["deck_meta_2p"],
        obs_dev["relic_eids_2p"],
        obs_dev["p_pwr_ids_2p"],
        obs_dev["p_pwr_amts_2p"],
        obs_dev["e_pwr_tok"],
        obs_dev["e_pwr_ids"],
        obs_dev["e_pwr_amts"],
        obs_dev["cand_mask"],
        obs_dev["cand_src_tok"],
        obs_dev["cand_dst_tok"],
        obs_dev["cand_sem_type"],
        obs_dev["cand_feats"],
        obs_dev["cand_owners"],
        obs_dev["is_macro"],
        priv_globals=obs_dev.get("priv_globals"),
        priv_tok_types=obs_dev.get("priv_tok_types"),
        priv_tok_eids=obs_dev.get("priv_tok_eids"),
        priv_tok_feats=obs_dev.get("priv_tok_feats"),
        has_priv=has_priv,
    )


def run_distributed_unbiased_eval(
    eval_model: nn.Module,
    device: torch.device,
    use_amp: bool,
    amp_dtype: torch.dtype,
    ascension: int,
    fixed_pair: int,
    eval_episodes: int,
    eval_envs: int,
    eval_seed: int,
    rank: int,
    world: int,
    max_ep_steps: int = 3500,
) -> dict[str, Any]:
    """
    Strictly unbiased, multi-seed, No-S/L (`has_priv=0`), greedy 0-ply evaluation distributed
    across all DDP ranks. Covers all 21 character pairs uniformly (or `fixed_pair` if set).
    """
    eval_model.eval()
    t0 = time.perf_counter()

    # Divide episodes evenly across ranks (preserving exact pair coverage)
    local_target = (eval_episodes + world - 1) // world
    n_envs = max(1, min(eval_envs, local_target))
    n_waves = (local_target + n_envs - 1) // n_envs

    loc_eps = 0
    loc_wins = 0
    loc_floors = 0
    loc_act2 = 0
    loc_act3 = 0
    loc_pair_eps = np.zeros(COOP_NUM_CHAR_PAIRS, dtype=np.int64)
    loc_pair_wins = np.zeros(COOP_NUM_CHAR_PAIRS, dtype=np.int64)

    with torch.inference_mode():
        for w_idx in range(n_waves):
            rem = local_target - loc_eps
            if rem <= 0:
                break
            wave_seed = eval_seed + rank * 100003 + w_idx * 7919
            # Use fixed batch size `n_envs` every wave for zero torch.compile recompile!
            e_env = CoopVecEnv(
                num_envs=n_envs,
                seed=wave_seed,
                ascension=ascension,
                fixed_pair_idx=fixed_pair,
                include_priv=False,
            )
            try:
                obs = e_env.reset()
                pairs = e_env.get_pair_indices().copy()
                active_n = min(n_envs, rem)
                done_mask = np.zeros(n_envs, dtype=bool)
                done_mask[active_n:] = True  # ignore tail padding slots on final wave
                win_arr = np.zeros(n_envs, dtype=np.int32)
                fl_arr = np.zeros(n_envs, dtype=np.int32)
                act_arr = np.zeros(n_envs, dtype=np.int32)

                pin_eval = {
                    k: (torch.empty_like(torch.from_numpy(obs[k])).pin_memory() if device.type == "cuda" else torch.empty_like(torch.from_numpy(obs[k])))
                    for k in OBS_KEYS_PUBLIC
                }
                dev_eval = {
                    k: torch.empty_like(pin_eval[k], device=device) for k in OBS_KEYS_PUBLIC
                }

                steps = 0
                while not done_mask.all() and steps < max_ep_steps:
                    _copy_obs_into_pinned_and_dev(obs, pin_eval, dev_eval, OBS_KEYS_PUBLIC)
                    with torch.autocast(device_type=device.type, dtype=amp_dtype, enabled=use_amp):
                        logits, _, _, _, _ = _forward_model(eval_model, dev_eval, has_priv=None)
                    act_np = logits.argmax(dim=-1).cpu().numpy()
                    obs, info = e_env.step(act_np, auto_reset=False)
                    newly = (~done_mask) & (info["done"] != 0)
                    if newly.any():
                        win_arr[newly] = info["won"][newly]
                        fl_arr[newly] = info["floor"][newly]
                        act_arr[newly] = info["act"][newly]
                        done_mask |= newly
                    steps += 1
                # Count any rare step-capped episode as unfinished loss at its current floor/act
                if not done_mask[:active_n].all():
                    still = ~done_mask[:active_n]
                    fl_arr[:active_n][still] = info["floor"][:active_n][still]
                    act_arr[:active_n][still] = info["act"][:active_n][still]
                for ei in range(active_n):
                    loc_eps += 1
                    loc_wins += int(win_arr[ei])
                    loc_floors += int(fl_arr[ei])
                    if act_arr[ei] >= 2:
                        loc_act2 += 1
                    if act_arr[ei] >= 3:
                        loc_act3 += 1
                    pr = int(pairs[ei])
                    if 0 <= pr < COOP_NUM_CHAR_PAIRS:
                        loc_pair_eps[pr] += 1
                        loc_pair_wins[pr] += int(win_arr[ei])
            finally:
                e_env.close()

    if world > 1 and dist.is_initialized():
        vec = torch.tensor(
            [loc_eps, loc_wins, loc_floors, loc_act2, loc_act3]
            + loc_pair_eps.tolist()
            + loc_pair_wins.tolist(),
            dtype=torch.int64,
            device=device,
        )
        dist.all_reduce(vec, op=dist.ReduceOp.SUM)
        vals = vec.cpu().tolist()
        g_eps, g_wins, g_floors, g_act2, g_act3 = vals[:5]
        g_pe = np.asarray(vals[5 : 5 + COOP_NUM_CHAR_PAIRS], dtype=np.int64)
        g_pw = np.asarray(vals[5 + COOP_NUM_CHAR_PAIRS :], dtype=np.int64)
    else:
        g_eps, g_wins, g_floors, g_act2, g_act3 = loc_eps, loc_wins, loc_floors, loc_act2, loc_act3
        g_pe, g_pw = loc_pair_eps, loc_pair_wins

    denom = max(1, g_eps)
    pair_wr = [
        round(float(g_pw[i]) / float(g_pe[i]), 4) if g_pe[i] > 0 else -1.0
        for i in range(COOP_NUM_CHAR_PAIRS)
    ]
    return {
        "eval_eps": int(g_eps),
        "eval_wr": float(g_wins) / float(denom),
        "eval_floor": float(g_floors) / float(denom),
        "eval_act2": float(g_act2) / float(denom),
        "eval_act3": float(g_act3) / float(denom),
        "eval_pair_wr": pair_wr,
        "eval_pair_eps": g_pe.tolist(),
        "eval_time_s": time.perf_counter() - t0,
    }


def build_argparser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(description="STSN-2P Centralized 2-Player Co-op PPO Trainer")
    p.add_argument("--preset", type=str, default="coop_135m")
    p.add_argument("--init-1p-ckpt", type=str, default="")
    p.add_argument("--init-2p-ckpt", type=str, default="", help="Warm-start from a 2P checkpoint (loads EMA/model weights, fresh optimizer & iter=0)")
    p.add_argument("--eval-only", action="store_true", default=False, help="Run distributed unbiased eval on loaded model and exit")
    p.add_argument("--eval-out", type=str, default="", help="Optional JSON path to save --eval-only results on rank 0")
    p.add_argument("--resume", type=str, default="", help="Checkpoint path, or 'auto' to load save_dir/latest.pt")
    p.add_argument("--adapter-warmup-iters", type=int, default=0)
    p.add_argument("--adapter-lr", type=float, default=0.0, help="LR during Stage-0 adapter warmup (0 = use --lr)")
    p.add_argument("--critic-warmup-iters", type=int, default=0, help="First K iters: mask PG & update critic heads only")
    p.add_argument("--hard-seed-prob", type=float, default=0.0, help="Stage-2 B-PPO hard-seed replay prob (anneals to 0 in cooldown)")
    p.add_argument("--hard-seed-probe-retries", type=int, default=2)
    p.add_argument("--hard-seed-boundary-retries", type=int, default=6)
    p.add_argument("--hard-seed-boundary-pick", type=float, default=0.65)
    p.add_argument("--pair-weights", type=str, default="", help="Optional 21 comma-separated pair sampling weights (anneals to uniform 1.0 in cooldown)")
    p.add_argument("--per-pair-adv-norm", action="store_true", default=False, help="Enable 42-bucket (pair_id, is_hard) x (macro/combat) vectorized global DDP advantage normalization")
    p.add_argument("--ascension", type=int, default=10)
    p.add_argument("--fixed-pair", type=int, default=-1, help="-1 = uniform over all 21 pairs, or 0..20")
    p.add_argument("--num-envs", type=int, default=64)
    p.add_argument("--rollout-steps", type=int, default=128)
    p.add_argument("--epochs", type=int, default=2)
    p.add_argument("--minibatch-size", type=int, default=512)
    p.add_argument("--grad-accum", type=int, default=1, help="Microbatch gradient accumulation chunks per minibatch")
    p.add_argument("--grad-ckpt", action="store_true", default=False, help="Enable backbone activation checkpointing")
    p.add_argument("--compile", action="store_true", default=False, help="Enable torch.compile on model & Muon NS")
    p.add_argument("--iters", type=int, default=1000)
    p.add_argument("--schedule-mode", type=str, default="cosine", choices=("cosine", "wsd"))
    p.add_argument("--cooldown-iters", type=int, default=0, help="WSD cosine cooldown iterations at end of run")
    p.add_argument("--lr", type=float, default=1.5e-4)
    p.add_argument("--min-lr-frac", type=float, default=0.1)
    p.add_argument("--warmup-iters", type=int, default=20)
    p.add_argument("--weight-decay", type=float, default=1e-4)
    p.add_argument("--use-muon", action="store_true", default=True)
    p.add_argument("--no-muon", dest="use_muon", action="store_false")
    p.add_argument("--gamma-macro", type=float, default=1.0)
    p.add_argument("--lam-macro", type=float, default=0.98)
    p.add_argument("--lam-combat", type=float, default=0.95)
    p.add_argument("--w-win", type=float, default=1.0)
    p.add_argument("--w-mile", type=float, default=0.5)
    p.add_argument("--macro-pg-weight", type=float, default=1.0)
    p.add_argument("--clip-coef", type=float, default=0.15)
    p.add_argument("--ent-combat", type=float, default=0.008)
    p.add_argument("--ent-macro", type=float, default=0.015)
    p.add_argument("--ent-min-scale", type=float, default=1.0, help="Final entropy multiplier during WSD cooldown")
    p.add_argument("--vf-win-coef", type=float, default=0.5)
    p.add_argument("--vf-mile-coef", type=float, default=0.5)
    p.add_argument("--aux-hp-coef", type=float, default=0.25)
    p.add_argument("--priv-drop-prob", type=float, default=0.5)
    p.add_argument("--max-grad-norm", type=float, default=1.0)
    p.add_argument("--ema-decay", type=float, default=0.998)
    p.add_argument("--eval-every", type=int, default=0, help="0 = disabled; else run distributed unbiased eval every K iters")
    p.add_argument("--eval-episodes", type=int, default=1008)
    p.add_argument("--eval-envs", type=int, default=32)
    p.add_argument("--eval-seed", type=int, default=990001)
    p.add_argument("--eval-ema", action="store_true", default=True)
    p.add_argument("--no-eval-ema", dest="eval_ema", action="store_false")
    p.add_argument("--seed", type=int, default=42)
    p.add_argument("--device", type=str, default="auto")
    p.add_argument("--bf16", action="store_true", default=True)
    p.add_argument("--no-bf16", dest="bf16", action="store_false")
    p.add_argument("--save-dir", type=str, default="")
    p.add_argument("--save-every", type=int, default=50)
    p.add_argument("--archive-every", type=int, default=100)
    p.add_argument("--log-every", type=int, default=1)
    return p


def _compute_lr_and_ent_scale(
    it: int,
    args: argparse.Namespace,
    adapter_stage: bool,
) -> tuple[float, float]:
    if adapter_stage:
        base_lr = args.adapter_lr if args.adapter_lr > 0.0 else args.lr
        w_it = min(5, max(1, args.adapter_warmup_iters // 2))
        if it < w_it:
            return base_lr * float(it + 1) / float(w_it), 1.0
        return base_lr, 1.0

    eff_it = it - args.adapter_warmup_iters if args.adapter_warmup_iters > 0 else it
    eff_tot = max(1, args.iters - args.adapter_warmup_iters)
    if args.warmup_iters > 0 and eff_it < args.warmup_iters:
        return args.lr * float(eff_it + 1) / float(args.warmup_iters), 1.0

    if args.schedule_mode == "wsd":
        cool = max(0, min(int(args.cooldown_iters), eff_tot - args.warmup_iters))
        cool_start = eff_tot - cool
        if cool <= 0 or eff_it < cool_start:
            return args.lr, 1.0
        prog = min(1.0, max(0.0, float(eff_it - cool_start) / float(max(1, cool))))
        cos_f = 0.5 * (1.0 + math.cos(math.pi * prog))
        lr_now = args.lr * (args.min_lr_frac + (1.0 - args.min_lr_frac) * cos_f)
        ent_scale = args.ent_min_scale + (1.0 - args.ent_min_scale) * cos_f
        return lr_now, ent_scale

    # Cosine schedule
    prog = min(1.0, max(0.0, float(eff_it - args.warmup_iters) / float(max(1, eff_tot - args.warmup_iters))))
    cos_f = 0.5 * (1.0 + math.cos(math.pi * prog))
    lr_now = args.lr * (args.min_lr_frac + (1.0 - args.min_lr_frac) * cos_f)
    ent_scale = args.ent_min_scale + (1.0 - args.ent_min_scale) * cos_f
    return lr_now, ent_scale


def train_coop_ppo(args: argparse.Namespace) -> dict[str, Any]:
    # DDP detection
    world = int(os.environ.get("WORLD_SIZE", "1"))
    rank = int(os.environ.get("RANK", "0"))
    local_rank = int(os.environ.get("LOCAL_RANK", "0"))
    is_ddp = world > 1
    if args.device == "auto":
        if torch.cuda.is_available():
            device = torch.device(f"cuda:{local_rank}" if is_ddp else "cuda")
        else:
            device = torch.device("cpu")
    else:
        device = torch.device(args.device)
        if is_ddp and device.type == "cuda" and device.index is None:
            device = torch.device(f"cuda:{local_rank}")

    if device.type == "cuda":
        torch.cuda.set_device(device)
        torch.set_float32_matmul_precision("high")
        torch.backends.cuda.matmul.allow_tf32 = True
        torch.backends.cudnn.allow_tf32 = True

    if is_ddp and not dist.is_initialized():
        backend = "nccl" if device.type == "cuda" else "gloo"
        dist.init_process_group(backend=backend)

    use_amp = bool(args.bf16 and device.type == "cuda")
    amp_dtype = torch.bfloat16 if use_amp else torch.float32
    use_compile = bool(getattr(args, "compile", False) and device.type == "cuda")

    torch.manual_seed(args.seed + rank * 1009)
    np.random.seed(args.seed + rank * 1009)

    save_dir = Path(args.save_dir) if args.save_dir else None
    if save_dir is not None and rank == 0:
        save_dir.mkdir(parents=True, exist_ok=True)
    if is_ddp:
        dist.barrier()

    # Resolve --resume auto
    resume_path = ""
    if args.resume:
        if args.resume.lower() == "auto":
            if save_dir is not None and (save_dir / "latest.pt").exists():
                resume_path = str(save_dir / "latest.pt")
        else:
            resume_path = args.resume

    cfg = E2Ev4CoopModelConfig.from_preset(args.preset)
    cfg.grad_ckpt = bool(getattr(args, "grad_ckpt", False))
    raw_model = E2Ev4CoopTransformer(cfg).to(device)

    if args.init_2p_ckpt and not resume_path:
        ck2 = torch.load(args.init_2p_ckpt, map_location="cpu", weights_only=False)
        sd_raw = ck2["ema_model"] if isinstance(ck2, dict) and "ema_model" in ck2 else (
            ck2["model"] if isinstance(ck2, dict) and "model" in ck2 else ck2
        )
        sd_clean = {}
        for k, v in sd_raw.items():
            while k.startswith(("_orig_mod.", "module.")):
                k = k[len("_orig_mod."):] if k.startswith("_orig_mod.") else k[len("module."):]
            sd_clean[k] = v
        raw_model.load_state_dict(sd_clean, strict=True)
        if rank == 0:
            src_key = "ema_model" if isinstance(ck2, dict) and "ema_model" in ck2 else "model"
            print(f"[init-2p-ckpt] loaded {src_key} ({len(sd_clean)} tensors) from {args.init_2p_ckpt}", flush=True)
    elif args.init_1p_ckpt and not resume_path:
        info = raw_model.load_from_1p_sota(args.init_1p_ckpt)
        if rank == 0:
            print(
                f"[init-1p-sota] loaded={info['loaded']} partial={info['partial']} "
                f"new_2p={len(info['new_2p_params'])} from {args.init_1p_ckpt}",
                flush=True,
            )

    ema_model = copy.deepcopy(raw_model).eval()
    for p in ema_model.parameters():
        p.requires_grad_(False)

    start_iter = 0
    best_winrate = -1.0
    best_eval_wr = -1.0
    ckpt: dict[str, Any] = {}
    pair_wins = np.zeros(COOP_NUM_CHAR_PAIRS, dtype=np.int64)
    pair_eps = np.zeros(COOP_NUM_CHAR_PAIRS, dtype=np.int64)
    if resume_path:
        ckpt = torch.load(resume_path, map_location="cpu", weights_only=False)
        raw_model.load_state_dict(ckpt["model"])
        if "ema_model" in ckpt:
            ema_model.load_state_dict(ckpt["ema_model"])
        else:
            ema_model.load_state_dict(raw_model.state_dict())
        start_iter = int(ckpt.get("iter", 0))
        best_winrate = float(ckpt.get("best_winrate", -1.0))
        best_eval_wr = float(ckpt.get("best_eval_wr", -1.0))
        if "pair_wins" in ckpt and len(ckpt["pair_wins"]) == COOP_NUM_CHAR_PAIRS:
            pair_wins[:] = np.asarray(ckpt["pair_wins"], dtype=np.int64)
        if "pair_eps" in ckpt and len(ckpt["pair_eps"]) == COOP_NUM_CHAR_PAIRS:
            pair_eps[:] = np.asarray(ckpt["pair_eps"], dtype=np.int64)
        if rank == 0:
            print(
                f"[resume] resumed from {resume_path} at iter={start_iter} "
                f"best_eval_wr={best_eval_wr:.4f} best_train_wr={best_winrate:.4f}",
                flush=True,
            )

    adapter_stage = args.adapter_warmup_iters > 0 and start_iter < args.adapter_warmup_iters
    adapter_param_set: set[int] = {id(p) for p in raw_model.get_2p_adapter_parameters(include_heads=True)}
    critic_prefixes = ("v_win_head.", "v_mile_head.", "v_combat_head.", "aux_hp_head.", "priv_enc.")
    critic_param_set: set[int] = {
        id(p) for n, p in raw_model.named_parameters() if n.startswith(critic_prefixes)
    }
    assert len(critic_param_set) > 0, "critic_param_set must be non-empty"

    base_pair_weights: np.ndarray | None = None
    if getattr(args, "pair_weights", ""):
        pw_vals = [float(x.strip()) for x in args.pair_weights.split(",") if x.strip()]
        if len(pw_vals) != COOP_NUM_CHAR_PAIRS:
            raise ValueError(f"--pair-weights expects {COOP_NUM_CHAR_PAIRS} floats, got {len(pw_vals)}")
        base_pair_weights = np.asarray(pw_vals, dtype=np.float32)

    if use_compile:
        torch._dynamo.config.optimize_ddp = False
        compiled_model: nn.Module = torch.compile(raw_model)
        ema_eval_model: nn.Module = torch.compile(ema_model)
    else:
        compiled_model = raw_model
        ema_eval_model = ema_model

    if getattr(args, "eval_only", False):
        eval_res = run_distributed_unbiased_eval(
            eval_model=ema_eval_model,
            device=device,
            use_amp=use_amp,
            amp_dtype=amp_dtype,
            ascension=args.ascension,
            fixed_pair=args.fixed_pair,
            eval_episodes=args.eval_episodes,
            eval_envs=args.eval_envs,
            eval_seed=args.eval_seed,
            rank=rank,
            world=world,
        )
        if rank == 0:
            valid_pw = [w for w in eval_res["eval_pair_wr"] if w >= 0.0]
            min_pw = min(valid_pw) * 100.0 if valid_pw else 0.0
            max_pw = max(valid_pw) * 100.0 if valid_pw else 0.0
            print(
                f"[EVAL-ONLY] eps={eval_res['eval_eps']} WR={eval_res['eval_wr'] * 100:5.2f}% "
                f"fl={eval_res['eval_floor']:4.2f} A2+={eval_res['eval_act2'] * 100:4.1f}% "
                f"A3={eval_res['eval_act3'] * 100:4.1f}% pair_range=[{min_pw:4.1f}%, {max_pw:4.1f}%] "
                f"({eval_res['eval_time_s']:.1f}s)",
                flush=True,
            )
            if args.eval_out:
                out_p = Path(args.eval_out)
                out_p.parent.mkdir(parents=True, exist_ok=True)
                out_p.write_text(json.dumps(eval_res, indent=2), encoding="utf-8")
                print(f"[EVAL-ONLY] wrote {out_p}", flush=True)
        if is_ddp and dist.is_initialized():
            dist.destroy_process_group()
        return eval_res

    if is_ddp:
        # Single DDP wrapper for entire run; never double-wrap on Stage-0 -> Stage-1 transition!
        set_backbone_frozen(raw_model, freeze=False)
        ddp_kwargs: dict[str, Any] = {
            "find_unused_parameters": False,
            "gradient_as_bucket_view": True,
            "broadcast_buffers": False,
            "bucket_cap_mb": 20,
        }
        if device.type == "cuda":
            ddp_kwargs["device_ids"] = [local_rank]
        model: nn.Module = DDP(compiled_model, **ddp_kwargs)
        if device.type == "cuda" and amp_dtype == torch.bfloat16:
            from torch.distributed.algorithms.ddp_comm_hooks import default_hooks as ddp_comm_hooks
            model.register_comm_hook(state=None, hook=ddp_comm_hooks.bf16_compress_hook)
        if not resume_path and not args.init_1p_ckpt and not args.init_2p_ckpt:
            ema_model.load_state_dict(raw_model.state_dict())
        if adapter_stage:
            adapter_params = [p for p in raw_model.parameters() if id(p) in adapter_param_set]
            init_a_lr = args.adapter_lr if args.adapter_lr > 0.0 else args.lr
            kw: dict[str, Any] = {"lr": init_a_lr, "weight_decay": args.weight_decay, "eps": 1e-5}
            if device.type == "cuda":
                kw["fused"] = True
            optimizer: torch.optim.Optimizer = torch.optim.AdamW(adapter_params, **kw)
        else:
            optimizer = build_optimizer(model, args.lr, args.weight_decay, args.use_muon, device, compile_ns=use_compile)
    else:
        set_backbone_frozen(raw_model, freeze=adapter_stage)
        model = compiled_model
        init_lr_0 = (args.adapter_lr if (adapter_stage and args.adapter_lr > 0.0) else args.lr)
        optimizer = build_optimizer(model, init_lr_0, args.weight_decay, args.use_muon, device, compile_ns=use_compile)

    if resume_path and "optimizer" in ckpt:
        try:
            optimizer.load_state_dict(ckpt["optimizer"])
            if isinstance(optimizer, HybridMuonAdamW):
                optimizer.move_state_to(device)
        except Exception as e:
            if rank == 0:
                print(f"[resume] skipped optimizer state ({e})", flush=True)

    # 2-Half Async Ping-Pong CoopVecEnv (overlaps C++ env.step behind GPU inference -> ~98% GPU util!)
    N = int(args.num_envs)
    T = int(args.rollout_steps)
    use_pingpong = (N >= 2 and (N % 2 == 0))
    n_halves = 2 if use_pingpong else 1
    half_n = N // n_halves

    envs: list[CoopVecEnv] = [
        CoopVecEnv(
            num_envs=half_n,
            seed=args.seed + rank * 100003 + h * 50021,
            ascension=args.ascension,
            fixed_pair_idx=args.fixed_pair,
            include_priv=True,
        )
        for h in range(n_halves)
    ]
    cur_obs: list[dict[str, np.ndarray]] = [e.reset() for e in envs]
    cur_pairs: list[np.ndarray] = [e.get_pair_indices().copy() for e in envs]
    step_pool: ThreadPoolExecutor | None = ThreadPoolExecutor(max_workers=1) if use_pingpong else None

    # Pre-allocate GPU-resident rollout obs buffer (only ~240MB for T=128,N=64 -> ZERO H2D during PPO epochs!)
    obs_buf: dict[str, torch.Tensor] = {}
    pin_stage: list[dict[str, torch.Tensor]] = [{}, {}] if use_pingpong else [{}]
    dev_stage: list[dict[str, torch.Tensor]] = [{}, {}] if use_pingpong else [{}]
    for k in OBS_KEYS_ALL:
        t0 = _as_tensor(cur_obs[0][k])
        obs_buf[k] = torch.empty((n_halves, T, half_n, *t0.shape[1:]), dtype=t0.dtype, device=device)
        for h in range(n_halves):
            pt = torch.empty_like(t0)
            pin_stage[h][k] = pt.pin_memory() if device.type == "cuda" else pt
            dev_stage[h][k] = torch.empty_like(t0, device=device)

    act_buf_gpu = torch.empty((n_halves, T, half_n), dtype=torch.int64, device=device)
    logp_buf_gpu = torch.empty((n_halves, T, half_n), dtype=torch.float32, device=device)
    v_win_buf = torch.empty((n_halves, T, half_n), dtype=torch.float32)
    v_mile_buf = torch.empty((n_halves, T, half_n), dtype=torch.float32)
    v_cbt_buf = torch.empty((n_halves, T, half_n), dtype=torch.float32)
    rew_win_buf = torch.empty((n_halves, T, half_n), dtype=torch.float32)
    rew_mile_buf = torch.empty((n_halves, T, half_n), dtype=torch.float32)
    rew_cbt_buf = torch.empty((n_halves, T, half_n), dtype=torch.float32)
    done_buf = torch.empty((n_halves, T, half_n), dtype=torch.uint8)
    cend_buf = torch.empty((n_halves, T, half_n), dtype=torch.uint8)
    hp0_buf = torch.empty((n_halves, T, half_n), dtype=torch.float32)
    hp1_buf = torch.empty((n_halves, T, half_n), dtype=torch.float32)
    is_mac_buf = torch.empty((n_halves, T, half_n), dtype=torch.uint8)
    tier_buf = torch.zeros((n_halves, T, half_n), dtype=torch.uint8)
    pair_buf = torch.zeros((n_halves, T, half_n), dtype=torch.uint8)
    was_prac_buf = torch.zeros((T, N), dtype=torch.uint8)

    recent_wins: deque[int] = deque(maxlen=400)
    recent_floors: deque[int] = deque(maxlen=400)
    roll_has_priv = torch.ones((half_n,), dtype=torch.float32, device=device)

    last_metrics: dict[str, Any] = {}
    t_start = time.perf_counter()

    try:
        for it in range(start_iter, args.iters):
            # Transition out of Stage-0 adapter warmup cleanly (zero DDP double-wrap!)
            if adapter_stage and it >= args.adapter_warmup_iters:
                adapter_stage = False
                if not is_ddp:
                    set_backbone_frozen(raw_model, freeze=False)
                optimizer = build_optimizer(model, args.lr, args.weight_decay, args.use_muon, device, compile_ns=use_compile)
                if rank == 0:
                    print(f"[iter {it}] Stage-0 adapter warmup complete -> unfroze full STSN-2P backbone.", flush=True)

            lr_now, ent_scale = _compute_lr_and_ent_scale(it, args, adapter_stage)
            for pg in optimizer.param_groups:
                pg["lr"] = lr_now

            # Stage-2 B-PPO schedule: linear cooldown of hard_seed_prob -> 0.0 and pair_weights -> uniform 1.0
            is_critic_warmup = (args.critic_warmup_iters > 0 and it < args.critic_warmup_iters)
            cd_start = max(args.warmup_iters, args.iters - args.cooldown_iters) if args.cooldown_iters > 0 else args.iters
            if args.cooldown_iters > 0 and it >= cd_start:
                cd_prog = min(1.0, max(0.0, float(it - cd_start) / float(max(1, args.cooldown_iters - 1))))
            else:
                cd_prog = 0.0
            hs_prob_now = float(args.hard_seed_prob) * (1.0 - cd_prog) if (args.hard_seed_prob > 0.0 and not is_critic_warmup) else 0.0
            if args.hard_seed_prob > 0.0:
                for e in envs:
                    e.set_bppo_config(
                        hard_seed_prob=hs_prob_now,
                        probe_retries=args.hard_seed_probe_retries,
                        boundary_retries=args.hard_seed_boundary_retries,
                        boundary_pick_prob=args.hard_seed_boundary_pick,
                    )
            if base_pair_weights is not None:
                pw_now = 1.0 + (base_pair_weights - 1.0) * (1.0 - cd_prog)
                for e in envs:
                    e.set_pair_weights(pw_now)

            # --- 1. Async 2-Half Ping-Pong Rollout (GPU-pegged, compiled_model, explicit has_priv=1) ---
            compiled_model.eval()
            t_roll0 = time.perf_counter()
            iter_ep_cnt = 0
            iter_ep_wins = 0
            iter_ep_floors = 0
            iter_pair_wins = np.zeros(COOP_NUM_CHAR_PAIRS, dtype=np.int64)
            iter_pair_eps = np.zeros(COOP_NUM_CHAR_PAIRS, dtype=np.int64)

            pending_futs: list[Future[Any] | None] = [None] * n_halves
            pending_t: list[int] = [-1] * n_halves

            def _harvest_half(h: int) -> None:
                nonlocal iter_ep_cnt, iter_ep_wins, iter_ep_floors
                fut = pending_futs[h]
                if fut is None:
                    return
                next_o, info = fut.result()
                pending_futs[h] = None
                pt = pending_t[h]
                cur_obs[h] = next_o
                rew_win_buf[h, pt].copy_(torch.from_numpy(info["rew_win"]))
                rew_mile_buf[h, pt].copy_(torch.from_numpy(info["rew_mile"]))
                rew_cbt_buf[h, pt].copy_(torch.from_numpy(info["rew_combat"]))
                done_buf[h, pt].copy_(torch.from_numpy(info["done"]))
                cend_buf[h, pt].copy_(torch.from_numpy(info["combat_ended"]))
                hp0_buf[h, pt].copy_(torch.from_numpy(info["post_hp0"]))
                hp1_buf[h, pt].copy_(torch.from_numpy(info["post_hp1"]))
                tier_buf[h, pt].copy_(torch.from_numpy(info["seed_tier"]))
                pair_buf[h, pt].copy_(torch.from_numpy(info["pair_id"]))
                done_np = info["done"]
                if np.any(done_np):
                    done_idx = np.nonzero(done_np)[0]
                    for ei in done_idx:
                        if int(info["seed_tier"][ei]) == 0:
                            w = int(info["won"][ei])
                            fl = int(info["floor"][ei])
                            pr = int(info["pair_id"][ei])
                            iter_ep_cnt += 1
                            iter_ep_wins += w
                            iter_ep_floors += fl
                            if 0 <= pr < COOP_NUM_CHAR_PAIRS:
                                iter_pair_eps[pr] += 1
                                iter_pair_wins[pr] += w
                    cur_pairs[h] = envs[h].get_pair_indices().copy()

            boot_vw_parts: list[torch.Tensor] = []
            boot_vm_parts: list[torch.Tensor] = []
            boot_vc_parts: list[torch.Tensor] = []

            with torch.no_grad():
                for t in range(T):
                    for h in range(n_halves):
                        _harvest_half(h)
                        _copy_obs_into_pinned_and_dev(cur_obs[h], pin_stage[h], dev_stage[h], OBS_KEYS_ALL)
                        for k in OBS_KEYS_ALL:
                            obs_buf[k][h, t].copy_(dev_stage[h][k], non_blocking=True)
                        is_mac_buf[h, t].copy_(torch.from_numpy(cur_obs[h]["is_macro"]))

                        with torch.autocast(device_type=device.type, dtype=amp_dtype, enabled=use_amp):
                            logits, vw_l, vm_l, vc_l, _ = _forward_model(compiled_model, dev_stage[h], has_priv=roll_has_priv)
                        vw, vm, vc = raw_model.predict_values(vw_l, vm_l, vc_l)

                        dist_cat = torch.distributions.Categorical(logits=logits.float())
                        a_idx = dist_cat.sample()
                        lp = dist_cat.log_prob(a_idx)

                        act_buf_gpu[h, t].copy_(a_idx)
                        logp_buf_gpu[h, t].copy_(lp)
                        v_win_buf[h, t].copy_(vw.cpu())
                        v_mile_buf[h, t].copy_(vm.cpu())
                        v_cbt_buf[h, t].copy_(vc.cpu())

                        a_np = a_idx.cpu().numpy()
                        if step_pool is not None:
                            pending_t[h] = t
                            pending_futs[h] = step_pool.submit(envs[h].step, a_np)
                        else:
                            next_o, info = envs[h].step(a_np)
                            cur_obs[h] = next_o
                            rew_win_buf[h, t].copy_(torch.from_numpy(info["rew_win"]))
                            rew_mile_buf[h, t].copy_(torch.from_numpy(info["rew_mile"]))
                            rew_cbt_buf[h, t].copy_(torch.from_numpy(info["rew_combat"]))
                            done_buf[h, t].copy_(torch.from_numpy(info["done"]))
                            cend_buf[h, t].copy_(torch.from_numpy(info["combat_ended"]))
                            hp0_buf[h, t].copy_(torch.from_numpy(info["post_hp0"]))
                            hp1_buf[h, t].copy_(torch.from_numpy(info["post_hp1"]))
                            tier_buf[h, t].copy_(torch.from_numpy(info["seed_tier"]))
                            pair_buf[h, t].copy_(torch.from_numpy(info["pair_id"]))
                            done_np = info["done"]
                            if np.any(done_np):
                                done_idx = np.nonzero(done_np)[0]
                                for ei in done_idx:
                                    if int(info["seed_tier"][ei]) == 0:
                                        w = int(info["won"][ei])
                                        fl = int(info["floor"][ei])
                                        pr = int(info["pair_id"][ei])
                                        iter_ep_cnt += 1
                                        iter_ep_wins += w
                                        iter_ep_floors += fl
                                        if 0 <= pr < COOP_NUM_CHAR_PAIRS:
                                            iter_pair_eps[pr] += 1
                                            iter_pair_wins[pr] += w
                                cur_pairs[h] = envs[h].get_pair_indices().copy()

                for h in range(n_halves):
                    _harvest_half(h)
                    _copy_obs_into_pinned_and_dev(cur_obs[h], pin_stage[h], dev_stage[h], OBS_KEYS_ALL)
                    with torch.autocast(device_type=device.type, dtype=amp_dtype, enabled=use_amp):
                        _, b_vw_l, b_vm_l, b_vc_l, _ = _forward_model(compiled_model, dev_stage[h], has_priv=roll_has_priv)
                    bvw, bvm, bvc = raw_model.predict_values(b_vw_l, b_vm_l, b_vc_l)
                    boot_vw_parts.append(bvw.cpu())
                    boot_vm_parts.append(bvm.cpu())
                    boot_vc_parts.append(bvc.cpu())

            t_roll = time.perf_counter() - t_roll0

            # Aggregate episode stats across DDP ranks
            if is_ddp:
                ep_vec = torch.tensor(
                    [iter_ep_cnt, iter_ep_wins, iter_ep_floors]
                    + iter_pair_eps.tolist()
                    + iter_pair_wins.tolist(),
                    dtype=torch.int64,
                    device=device,
                )
                dist.all_reduce(ep_vec, op=dist.ReduceOp.SUM)
                ep_cpu = ep_vec.cpu().tolist()
                g_ep_cnt, g_ep_wins, g_ep_floors = ep_cpu[0], ep_cpu[1], ep_cpu[2]
                pair_eps += np.asarray(ep_cpu[3 : 3 + COOP_NUM_CHAR_PAIRS], dtype=np.int64)
                pair_wins += np.asarray(ep_cpu[3 + COOP_NUM_CHAR_PAIRS :], dtype=np.int64)
            else:
                g_ep_cnt, g_ep_wins, g_ep_floors = iter_ep_cnt, iter_ep_wins, iter_ep_floors
                pair_eps += iter_pair_eps
                pair_wins += iter_pair_wins
            if g_ep_cnt > 0:
                mean_fl_it = float(g_ep_floors) / float(g_ep_cnt)
                for wi in range(g_ep_cnt):
                    is_win_i = 1 if (((wi + 1) * g_ep_wins) // g_ep_cnt > (wi * g_ep_wins) // g_ep_cnt) else 0
                    recent_wins.append(is_win_i)
                    recent_floors.append(mean_fl_it)

            # --- 2. Dual-Timescale Semi-MDP GAE + Dual-Player Aux HP Targets ---
            # Reshape (n_halves, T, half_n) -> (T, N) with transpose(0, 1) -> contiguous (T, n_halves * half_n)
            def _to_tn(x: torch.Tensor) -> torch.Tensor:
                return x.transpose(0, 1).reshape(T, N)

            im_tn = _to_tn(is_mac_buf)
            dn_tn = _to_tn(done_buf)
            ce_tn = _to_tn(cend_buf)
            rw_tn = _to_tn(rew_win_buf)
            rm_tn = _to_tn(rew_mile_buf)
            rc_tn = _to_tn(rew_cbt_buf)
            vw_tn = _to_tn(v_win_buf)
            vm_tn = _to_tn(v_mile_buf)
            vc_tn = _to_tn(v_cbt_buf)
            h0_tn = _to_tn(hp0_buf)
            h1_tn = _to_tn(hp1_buf)
            tier_tn = _to_tn(tier_buf)
            pair_tn = _to_tn(pair_buf)

            gae = compute_semimdp_dual_gae(
                is_macro=im_tn,
                was_practice=was_prac_buf,
                dones=dn_tn,
                combat_ended=ce_tn,
                rew_win=rw_tn,
                rew_mile=rm_tn,
                rew_combat=rc_tn,
                v_win=vw_tn,
                v_mile=vm_tn,
                v_combat=vc_tn,
                boot_v_win=torch.cat(boot_vw_parts, dim=0),
                boot_v_mile=torch.cat(boot_vm_parts, dim=0),
                boot_v_combat=torch.cat(boot_vc_parts, dim=0),
                gamma_macro=args.gamma_macro,
                lam_macro=args.lam_macro,
                lam_combat=args.lam_combat,
                mile_min=cfg.mile_min,
                mile_max=cfg.mile_max,
                combat_min=cfg.combat_min,
                combat_max=cfg.combat_max,
            )
            raw_adv = args.w_win * gae["adv_win"] + args.w_mile * gae["adv_mile"]
            mac_m = im_tn.ne(0)
            cbt_m = ~mac_m
            if getattr(args, "per_pair_adv_norm", False):
                # Vectorized 84-bucket (21 pairs x 2 fresh/hard x 2 combat/macro) global DDP norm in ONE all_reduce!
                adv_f64 = raw_adv.reshape(-1).to(dtype=torch.float64)
                p_idx = pair_tn.reshape(-1).to(dtype=torch.int64).clamp(0, COOP_NUM_CHAR_PAIRS - 1)
                h_idx = tier_tn.reshape(-1).ne(0).to(dtype=torch.int64)
                m_idx = mac_m.reshape(-1).to(dtype=torch.int64)
                b_idx = p_idx * 4 + h_idx * 2 + m_idx  # in [0..83]
                n_buckets = COOP_NUM_CHAR_PAIRS * 4
                stats = torch.zeros((n_buckets, 3), dtype=torch.float64)
                stats[:, 0].scatter_add_(0, b_idx, torch.ones_like(adv_f64))
                stats[:, 1].scatter_add_(0, b_idx, adv_f64)
                stats[:, 2].scatter_add_(0, b_idx, adv_f64 * adv_f64)
                if world > 1 and dist.is_initialized():
                    stats_dev = stats.to(device=device)
                    dist.all_reduce(stats_dev, op=dist.ReduceOp.SUM)
                    stats = stats_dev.cpu()
                # Hierarchical fallback: (pair, hard, macro) -> (hard, macro) -> (macro)
                s_p = stats.view(COOP_NUM_CHAR_PAIRS, 2, 2, 3)
                s_hm = s_p.sum(dim=0)        # (2, 2, 3)
                s_m = s_hm.sum(dim=0)        # (2, 3)
                cnt_p = s_p[..., 0]
                cnt_hm = s_hm[..., 0].unsqueeze(0).expand_as(cnt_p)
                use_p = cnt_p >= 64.0
                use_hm = (~use_p) & (cnt_hm >= 64.0)
                eff = torch.where(
                    use_p.unsqueeze(-1),
                    s_p,
                    torch.where(
                        use_hm.unsqueeze(-1),
                        s_hm.unsqueeze(0).expand_as(s_p),
                        s_m.unsqueeze(0).unsqueeze(0).expand_as(s_p),
                    ),
                ).reshape(n_buckets, 3)
                eff_cnt = eff[:, 0].clamp_min(1.0)
                eff_mean = eff[:, 1] / eff_cnt
                eff_var = (eff[:, 2] / eff_cnt - eff_mean * eff_mean).clamp_min(0.0)
                eff_std = torch.sqrt(eff_var).clamp_min(1e-6)
                adv_tn = ((adv_f64 - eff_mean[b_idx]) / eff_std[b_idx]).to(dtype=torch.float32).view_as(raw_adv)
            elif args.hard_seed_prob > 0.0:
                # 4-bucket (fresh/hard x combat/macro) global DDP normalization
                fresh_m = tier_tn.eq(0)
                hard_m = ~fresh_m
                adv_tn = torch.empty_like(raw_adv)
                for src_m in (fresh_m, hard_m):
                    for mode_m in (mac_m, cbt_m):
                        bm = src_m & mode_m
                        normed = normalize_masked_global(raw_adv, bm, world, device)
                        adv_tn = torch.where(bm, normed, adv_tn)
            else:
                adv_mac = normalize_masked_global(raw_adv, mac_m, world, device)
                adv_cbt = normalize_masked_global(raw_adv, cbt_m, world, device)
                adv_tn = torch.where(mac_m, adv_mac, adv_cbt)

            # Explained variance of V_win strictly on Fresh steps for unbiased Critic calibration telemetry
            fresh_mask_flat = tier_tn.reshape(-1).eq(0)
            if int(fresh_mask_flat.sum().item()) >= 32:
                ret_w_f = gae["ret_win"].reshape(-1)[fresh_mask_flat]
                v_w_f = vw_tn.reshape(-1)[fresh_mask_flat]
            else:
                ret_w_f = gae["ret_win"].reshape(-1)
                v_w_f = vw_tn.reshape(-1)
            var_y = float(ret_w_f.var().item())
            ev_win = (1.0 - float((ret_w_f - v_w_f).var().item()) / var_y) if var_y > 1e-8 else 0.0
            hs_step_frac = float(tier_tn.ne(0).float().mean().item())

            hp0_tgt, hp0_mask = compute_combat_end_hp_targets(im_tn, dn_tn, ce_tn, h0_tn)
            hp1_tgt, hp1_mask = compute_combat_end_hp_targets(im_tn, dn_tn, ce_tn, h1_tn)
            hp_tgt_tn = torch.stack([hp0_tgt, hp1_tgt], dim=-1)    # (T, N, 2)
            hp_mask_tn = torch.stack([hp0_mask, hp1_mask], dim=-1) # (T, N, 2)
            cbt_ret_tgt, cbt_ret_mask = compute_combat_end_return_targets(im_tn, dn_tn, ce_tn, rc_tn)

            # Flatten everything in consistent (n_halves, T, half_n) order directly on GPU (ZERO H2D per minibatch!)
            # Note: (T, N) -> (T, n_halves, half_n) -> transpose(0,1) -> (n_halves, T, half_n) -> (B,)
            def _tn_to_flat_gpu(x: torch.Tensor) -> torch.Tensor:
                extra = x.shape[2:]
                return x.reshape(T, n_halves, half_n, *extra).transpose(0, 1).reshape(B, *extra).to(device, non_blocking=True)

            B = T * N
            flat_obs = {k: v.reshape(B, *v.shape[3:]) for k, v in obs_buf.items()}
            flat_act = act_buf_gpu.reshape(B)
            flat_logp = logp_buf_gpu.reshape(B)
            flat_adv = _tn_to_flat_gpu(adv_tn)
            flat_ret_win = _tn_to_flat_gpu(gae["ret_win"])
            flat_ret_mile = _tn_to_flat_gpu(gae["ret_mile"])
            flat_ret_cbt = _tn_to_flat_gpu(cbt_ret_tgt)
            flat_cbt_mask = _tn_to_flat_gpu(cbt_ret_mask)
            flat_hp_tgt = _tn_to_flat_gpu(hp_tgt_tn)
            flat_hp_mask = _tn_to_flat_gpu(hp_mask_tn)
            flat_is_mac = _tn_to_flat_gpu(im_tn).ne(0)
            flat_is_fresh = _tn_to_flat_gpu(tier_tn).eq(0).float()

            # --- 3. GPU-Pegged PPO Optimization (with DDP model.no_sync() on non-final grad_accum chunks!) ---
            model.train()
            t_opt0 = time.perf_counter()
            mb_size = min(args.minibatch_size, B)
            grad_accum = max(1, int(getattr(args, "grad_accum", 1)))
            tot_pg = 0.0
            tot_vf = 0.0
            tot_ent = 0.0
            tot_aux = 0.0
            tot_kl = 0.0
            tot_clip = 0.0
            n_mb = 0
            ent_c_eff = args.ent_combat * ent_scale
            ent_m_eff = args.ent_macro * ent_scale

            for _ in range(args.epochs):
                perm = torch.randperm(B, device=device)
                for s in range(0, B, mb_size):
                    idx_full = perm[s : s + mb_size]
                    if idx_full.numel() < 2:
                        continue
                    optimizer.zero_grad(set_to_none=True)
                    chunks = torch.chunk(idx_full, min(grad_accum, max(1, idx_full.numel() // 2)))
                    n_chunks = len(chunks)
                    mb_pg_acc = 0.0
                    mb_vf_acc = 0.0
                    mb_ent_acc = 0.0
                    mb_aux_acc = 0.0
                    mb_kl_acc = 0.0
                    mb_clip_acc = 0.0

                    for ci, idx in enumerate(chunks):
                        # GPU-resident gather -> ZERO H2D copy latency!
                        mb_obs = {k: flat_obs[k].index_select(0, idx) for k in OBS_KEYS_ALL}
                        mb_act = flat_act.index_select(0, idx)
                        mb_old_lp = flat_logp.index_select(0, idx)
                        mb_adv = flat_adv.index_select(0, idx)
                        mb_rw = flat_ret_win.index_select(0, idx)
                        mb_rm = flat_ret_mile.index_select(0, idx)
                        mb_rc = flat_ret_cbt.index_select(0, idx)
                        mb_cm = flat_cbt_mask.index_select(0, idx)
                        mb_hpt = flat_hp_tgt.index_select(0, idx)
                        mb_hpm = flat_hp_mask.index_select(0, idx)
                        mb_mac = flat_is_mac.index_select(0, idx)
                        mb_fresh = flat_is_fresh.index_select(0, idx)

                        if args.priv_drop_prob > 0.0:
                            has_priv = (torch.rand((idx.numel(),), device=device) >= args.priv_drop_prob).float()
                        else:
                            has_priv = torch.ones((idx.numel(),), device=device)

                        sync_ctx = (
                            model.no_sync()
                            if (isinstance(model, DDP) and ci < n_chunks - 1)
                            else contextlib.nullcontext()
                        )
                        with sync_ctx:
                            with torch.autocast(device_type=device.type, dtype=amp_dtype, enabled=use_amp):
                                logits, vw_l, vm_l, vc_l, aux_hp_l = _forward_model(model, mb_obs, has_priv=has_priv)

                            dist_cat = torch.distributions.Categorical(logits=logits.float())
                            new_lp = dist_cat.log_prob(mb_act)
                            ent = dist_cat.entropy()
                            log_ratio = (new_lp - mb_old_lp).clamp(-20.0, 20.0)
                            ratio = log_ratio.exp()
                            approx_kl = ((ratio - 1.0) - log_ratio).mean()
                            clipfrac = ((ratio - 1.0).abs() > args.clip_coef).float().mean()

                            pg1 = -mb_adv * ratio
                            pg2 = -mb_adv * ratio.clamp(1.0 - args.clip_coef, 1.0 + args.clip_coef)
                            pg_per = torch.maximum(pg1, pg2)
                            if args.macro_pg_weight != 1.0:
                                pg_w = torch.where(mb_mac, float(args.macro_pg_weight), 1.0)
                                pg_loss = (pg_per * pg_w).sum() / pg_w.sum().clamp_min(1.0)
                            else:
                                pg_loss = pg_per.mean()

                            ent_coef = torch.where(mb_mac, ent_m_eff, ent_c_eff)
                            ent_loss = (ent * ent_coef).mean()

                            # Critic Protection: mask ALL value & aux HP losses strictly to Fresh (tier == 0) steps!
                            c_denom = mb_fresh.sum().clamp_min(1.0)
                            vf_win_per = F.binary_cross_entropy_with_logits(vw_l.float(), mb_rw.clamp(0.0, 1.0), reduction="none")
                            vf_win_loss = (vf_win_per * mb_fresh).sum() / c_denom + 0.0 * vw_l.sum()
                            vf_mile_per = twohot_ce_loss(vm_l.float(), mb_rm, cfg.mile_min, cfg.mile_max, cfg.mile_bins)
                            vf_mile_loss = (vf_mile_per * mb_fresh).sum() / c_denom + 0.0 * vm_l.sum()
                            vf_cbt_per = twohot_ce_loss(vc_l.float(), mb_rc, cfg.combat_min, cfg.combat_max, cfg.combat_bins)
                            cbt_m_eff = mb_cm * mb_fresh
                            vf_cbt_loss = (vf_cbt_per * cbt_m_eff).sum() / cbt_m_eff.sum().clamp_min(1.0) + 0.0 * vc_l.sum()
                            vf_loss = args.vf_win_coef * vf_win_loss + args.vf_mile_coef * vf_mile_loss + 0.25 * vf_cbt_loss

                            hp_m_eff = mb_hpm * mb_fresh.unsqueeze(-1)
                            aux_denom = hp_m_eff.sum().clamp_min(1.0)
                            aux_loss = (
                                F.binary_cross_entropy_with_logits(aux_hp_l.float(), mb_hpt, reduction="none") * hp_m_eff
                            ).sum() / aux_denom + 0.0 * aux_hp_l.sum()

                            chunk_weight = float(idx.numel()) / float(idx_full.numel())
                            if is_critic_warmup:
                                loss = (vf_loss + args.aux_hp_coef * aux_loss + 0.0 * logits.sum()) * chunk_weight
                            else:
                                loss = (pg_loss + vf_loss + args.aux_hp_coef * aux_loss - ent_loss) * chunk_weight
                            loss.backward()

                        mb_pg_acc += float(pg_loss.item()) * chunk_weight
                        mb_vf_acc += float(vf_loss.item()) * chunk_weight
                        mb_ent_acc += float(ent.mean().item()) * chunk_weight
                        mb_aux_acc += float(aux_loss.item()) * chunk_weight
                        mb_kl_acc += float(approx_kl.item()) * chunk_weight
                        mb_clip_acc += float(clipfrac.item()) * chunk_weight

                    if is_critic_warmup:
                        for p in raw_model.parameters():
                            if id(p) not in critic_param_set:
                                p.grad = None
                        nn.utils.clip_grad_norm_(
                            [p for p in raw_model.parameters() if id(p) in critic_param_set],
                            args.max_grad_norm,
                        )
                    elif is_ddp and adapter_stage:
                        for p in raw_model.parameters():
                            if id(p) not in adapter_param_set:
                                p.grad = None
                        nn.utils.clip_grad_norm_(
                            [p for p in raw_model.parameters() if id(p) in adapter_param_set],
                            args.max_grad_norm,
                        )
                    else:
                        nn.utils.clip_grad_norm_(model.parameters(), args.max_grad_norm)
                    optimizer.step()
                    if not is_critic_warmup:
                        update_ema(ema_model, raw_model, decay=args.ema_decay)

                    tot_pg += mb_pg_acc
                    tot_vf += mb_vf_acc
                    tot_ent += mb_ent_acc
                    tot_aux += mb_aux_acc
                    tot_kl += mb_kl_acc
                    tot_clip += mb_clip_acc
                    n_mb += 1

            t_opt = time.perf_counter() - t_opt0
            wr = float(sum(recent_wins)) / max(1, len(recent_wins)) if recent_wins else 0.0
            avg_fl = float(sum(recent_floors)) / max(1, len(recent_floors)) if recent_floors else 0.0
            sps = float(B * world) / max(1e-6, t_roll + t_opt)
            peak_gb = (torch.cuda.max_memory_allocated(device) / (1024**3)) if device.type == "cuda" else 0.0

            bppo_agg = {"probe_pool": 0, "bnd_pool": 0, "fresh_wins": 0, "fresh_losses": 0, "probe_wins": 0, "probe_losses": 0, "bnd_wins": 0, "bnd_losses": 0}
            for e in envs:
                st = e.get_bppo_stats()
                for k_st in bppo_agg:
                    bppo_agg[k_st] += st[k_st]
            if is_ddp:
                bvec = torch.tensor(
                    [bppo_agg[k] for k in ("probe_pool", "bnd_pool", "fresh_wins", "fresh_losses", "probe_wins", "probe_losses", "bnd_wins", "bnd_losses")],
                    dtype=torch.int64,
                    device=device,
                )
                dist.all_reduce(bvec, op=dist.ReduceOp.SUM)
                bl = bvec.cpu().tolist()
                for i_k, k_st in enumerate(("probe_pool", "bnd_pool", "fresh_wins", "fresh_losses", "probe_wins", "probe_losses", "bnd_wins", "bnd_losses")):
                    bppo_agg[k_st] = int(bl[i_k])
            hs_bnd_tot = bppo_agg["bnd_wins"] + bppo_agg["bnd_losses"]
            hs_bnd_wr = float(bppo_agg["bnd_wins"]) / float(hs_bnd_tot) if hs_bnd_tot > 0 else 0.0

            last_metrics = {
                "iter": it + 1,
                "steps": int((it + 1) * B * world),
                "lr": lr_now,
                "sps": sps,
                "t_roll": t_roll,
                "t_opt": t_opt,
                "peak_gb": peak_gb,
                "pg_loss": tot_pg / max(1, n_mb),
                "vf_loss": tot_vf / max(1, n_mb),
                "aux_loss": tot_aux / max(1, n_mb),
                "ent": tot_ent / max(1, n_mb),
                "kl": tot_kl / max(1, n_mb),
                "clip": tot_clip / max(1, n_mb),
                "ev_win": ev_win,
                "winrate": wr,
                "avg_floor": avg_fl,
                "episodes": len(recent_wins),
                "adapter_stage": int(adapter_stage),
                "critic_warmup": int(is_critic_warmup),
                "hs_prob": hs_prob_now,
                "hs_step_frac": hs_step_frac,
                "hs_probe_pool": bppo_agg["probe_pool"],
                "hs_bnd_pool": bppo_agg["bnd_pool"],
                "hs_bnd_wr": hs_bnd_wr,
            }

            if rank == 0 and ((it + 1) % args.log_every == 0 or it + 1 == args.iters):
                hs_suffix = (
                    f" hs={hs_step_frac * 100:4.1f}%({hs_prob_now:.2f}) prb={bppo_agg['probe_pool']} bnd={bppo_agg['bnd_pool']}({hs_bnd_wr * 100:4.1f}%)"
                    if args.hard_seed_prob > 0.0
                    else ""
                )
                cw_tag = " [CW]" if is_critic_warmup else ""
                print(
                    f"[iter {it + 1:4d}/{args.iters}] sps={sps:7.0f} (r={t_roll:4.1f}s o={t_opt:4.1f}s {peak_gb:4.1f}G) "
                    f"lr={lr_now:.2e} pg={last_metrics['pg_loss']:+.4f} vf={last_metrics['vf_loss']:.4f} "
                    f"aux={last_metrics['aux_loss']:.4f} ent={last_metrics['ent']:.3f} kl={last_metrics['kl']:.4f} "
                    f"clip={last_metrics['clip']:.3f} ev={ev_win:+.3f} tr_wr={wr * 100:5.1f}% fl={avg_fl:4.1f}{hs_suffix}{cw_tag}",
                    flush=True,
                )

            # --- 4. Periodic Distributed Unbiased Multi-Seed Eval ---
            did_eval = False
            eval_res: dict[str, Any] = {}
            if args.eval_every > 0 and ((it + 1) % args.eval_every == 0 or it + 1 == args.iters):
                eval_mod = ema_eval_model if args.eval_ema else compiled_model
                eval_res = run_distributed_unbiased_eval(
                    eval_model=eval_mod,
                    device=device,
                    use_amp=use_amp,
                    amp_dtype=amp_dtype,
                    ascension=args.ascension,
                    fixed_pair=args.fixed_pair,
                    eval_episodes=args.eval_episodes,
                    eval_envs=args.eval_envs,
                    eval_seed=args.eval_seed,
                    rank=rank,
                    world=world,
                )
                did_eval = True
                last_metrics.update(eval_res)
                if rank == 0:
                    valid_pw = [w for w in eval_res["eval_pair_wr"] if w >= 0.0]
                    min_pw = min(valid_pw) * 100.0 if valid_pw else 0.0
                    max_pw = max(valid_pw) * 100.0 if valid_pw else 0.0
                    print(
                        f"  [EVAL iter {it + 1:4d}] eps={eval_res['eval_eps']} "
                        f"WR={eval_res['eval_wr'] * 100:5.2f}% fl={eval_res['eval_floor']:4.1f} "
                        f"A2+={eval_res['eval_act2'] * 100:4.1f}% A3={eval_res['eval_act3'] * 100:4.1f}% "
                        f"pair_range=[{min_pw:4.1f}%, {max_pw:4.1f}%] ({eval_res['eval_time_s']:.1f}s)",
                        flush=True,
                    )

            # --- 5. Checkpointing (rank 0 only) ---
            need_save = (
                save_dir is not None
                and rank == 0
                and (
                    (it + 1) % args.save_every == 0
                    or it + 1 == args.iters
                    or did_eval
                    or (args.archive_every > 0 and (it + 1) % args.archive_every == 0)
                )
            )
            if need_save and save_dir is not None:
                is_new_best = False
                if did_eval:
                    if eval_res["eval_wr"] > best_eval_wr:
                        best_eval_wr = eval_res["eval_wr"]
                        is_new_best = True
                elif args.eval_every <= 0:
                    if len(recent_wins) >= 50 and wr > best_winrate:
                        best_winrate = wr
                        is_new_best = True

                payload = {
                    "iter": it + 1,
                    "steps": int((it + 1) * B * world),
                    "cfg": cfg.__dict__,
                    "model": raw_model.state_dict(),
                    "ema_model": ema_model.state_dict(),
                    "optimizer": optimizer.state_dict(),
                    "best_winrate": best_winrate,
                    "best_eval_wr": best_eval_wr,
                    "pair_wins": pair_wins.tolist(),
                    "pair_eps": pair_eps.tolist(),
                }
                tmp_latest = save_dir / "latest.pt.tmp"
                torch.save(payload, tmp_latest)
                os.replace(tmp_latest, save_dir / "latest.pt")
                if is_new_best:
                    tmp_best = save_dir / "best.pt.tmp"
                    torch.save(payload, tmp_best)
                    os.replace(tmp_best, save_dir / "best.pt")
                if args.archive_every > 0 and ((it + 1) % args.archive_every == 0 or it + 1 == args.iters):
                    torch.save(
                        {
                            "iter": it + 1,
                            "steps": int((it + 1) * B * world),
                            "cfg": cfg.__dict__,
                            "model": raw_model.state_dict(),
                            "ema_model": ema_model.state_dict(),
                            "best_eval_wr": best_eval_wr,
                        },
                        save_dir / f"ckpt_iter{it + 1:06d}.pt",
                    )
                with open(save_dir / "metrics.jsonl", "a", encoding="utf-8") as f:
                    f.write(json.dumps(last_metrics) + "\n")
    finally:
        if step_pool is not None:
            step_pool.shutdown(wait=True)
        for e in envs:
            e.close()
        if is_ddp and dist.is_initialized():
            dist.destroy_process_group()

    last_metrics["elapsed_s"] = time.perf_counter() - t_start
    return last_metrics


def main() -> None:
    args = build_argparser().parse_args()
    train_coop_ppo(args)


if __name__ == "__main__":
    main()
