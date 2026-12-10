"""
Stage 1 Streaming 6-Character Teacher + Optional L4-MCTS Distillation Trainer for STS2 E2E v4.0.

Key Properties:
  - Each DDP rank runs 1 of the 6 characters (Defect, Ironclad, Silent, Regent, Necrobinder, Fool)
    using its SOTA v3.1/v3.2 small EMA teacher (~14M, ~250K sps) + optional Direct L4 PIMC-MCTS
    on Boss/Elite combat turns.
  - Zero Teacher Obs Mismatch: C++ env emits full `map_dag_v32=True` (including 6-row map preview)
    for the v4.0 student; teachers trained with `map_dag_v32=False` automatically see masked
    v3-exact map slots (`act_feats[22:24]=0`, `cand_feats[13:16]=0`, depth>3 `TOK_MAP_PREVIEW` masked).
  - Exact Supervised Loss:
      L = KL(pi_target || pi_student)
          + 0.5 * BCE(v_win, target_win)
          + 0.5 * TwoHotCE(v_mile, target_mile)
          + 0.5 * TwoHotCE(v_combat, target_combat)
          + 0.25 * BCE(aux_hp, target_hp)
    with blended `alpha_mc * MC_return + (1 - alpha_mc) * teacher_value` targets and 50% Priv-Dropout.
  - Periodic 6-Character Parallel EMA Evaluation: every `eval_every_updates`, each rank evaluates
    v4.0 EMA on its assigned character and rank 0 prints the full 6-character A10 scoreboard!
"""
from __future__ import annotations

import argparse
import json
import math
import os
import queue
import shutil
import threading
import time
from pathlib import Path
from typing import Any

import numpy as np
import torch
import torch.distributed as dist
import torch.nn as nn
import torch.nn.functional as F
from torch.nn.parallel import DistributedDataParallel as DDP

from sts2.env.schema import TOK_MAP_PREVIEW
from sts2.env.vec_env import E2Ev3VectorEnv
from sts2.eval.deterministic import run_deterministic_eval_v3
from sts2.model.layers import twohot_ce_loss, update_ema
from sts2.model.transformer import (
    E2Ev3EntityTransformer,
    E2Ev3ModelConfig,
    strip_state_dict_prefix,
)
from sts2.train.dist_utils import init_distributed
from sts2.train.gae import compute_combat_end_hp_targets, compute_semimdp_dual_gae
from sts2.train.muon import HybridMuonAdamW, split_muon_adamw_params


ALL_CHARS = ("defect", "ironclad", "silent", "regent", "necrobinder", "fool")

DEFAULT_TEACHERS: dict[str, str] = {
    "defect": "/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/e2e_v32b_defect_clean_polish_2p5b_16gpu/best_unbiased.pt",
    "ironclad": "/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/e2e_v32_ironclad_clean_polish_2p5b_16gpu/best_unbiased.pt",
    "silent": "/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/e2e_v31_silent_multiban_4b_16gpu/ckpt_upd015000.pt",
    "regent": "/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/e2e_v31_regent_multiban_r2_mcts_3b_16gpu/best_unbiased.pt",
    "necrobinder": "/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/e2e_v31_necro_multiban_mcts_4b_32gpu/best_unbiased.pt",
    "fool": "/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/fool_multiban_r2_6b_16gpu/best_unbiased.pt",
}


def parse_args() -> argparse.Namespace:
    p = argparse.ArgumentParser(description="Stage 1 Streaming 6-Character Distillation for E2E v4.0")
    p.add_argument("--preset", default="v4_135m", type=str)
    p.add_argument("--characters", default="defect,ironclad,silent,regent,necrobinder,fool", type=str)
    p.add_argument("--teacher-map", default="", type=str, help="Optional JSON dict or char=path,... overrides")
    p.add_argument("--n-envs", type=int, default=128)
    p.add_argument("--rollout-steps", type=int, default=64)
    p.add_argument("--microbatch-size", type=int, default=128)
    p.add_argument("--global-batch-size", type=int, default=131072)
    p.add_argument("--total-steps", type=int, default=400_000_000)
    p.add_argument("--optimizer", default="muon", choices=["muon", "adamw"])
    p.add_argument("--lr", type=float, default=3e-4)
    p.add_argument("--min-lr", type=float, default=3e-5)
    p.add_argument("--lr-warmup-steps", type=int, default=10_000_000)
    p.add_argument("--muon-lr-mult", type=float, default=1.0)
    p.add_argument("--max-grad-norm", type=float, default=1.0)
    p.add_argument("--ema-decay", type=float, default=0.995)
    p.add_argument("--alpha-mc", type=float, default=0.50, help="Blend weight on empirical MC return vs teacher soft value")
    p.add_argument("--teacher-temp", type=float, default=1.0)
    p.add_argument("--priv-dropout", type=float, default=0.50)
    p.add_argument("--combat-practice-prob", type=float, default=0.25)
    p.add_argument("--lethal-assist-prob", type=float, default=0.0)
    p.add_argument("--lethal-max-expansions", type=int, default=128)
    p.add_argument("--allow-cross-class", action="store_true", help="Unlock cross-class events/relics during Stage 1")
    p.add_argument("--mcts-rollout", action="store_true", help="Enable Direct L4 PIMC-MCTS teacher boost on Boss/Elite combat")
    p.add_argument("--mcts-trigger", default="boss_elite", choices=["boss_elite", "sel_tiered", "boss", "all"])
    p.add_argument("--mcts-env-frac", type=float, default=0.50)
    p.add_argument("--mcts-worlds", type=int, default=8)
    p.add_argument("--mcts-sims", type=int, default=8)
    p.add_argument("--mcts-use-lethal", action="store_true", help="Enable C++ LethalSolver inside MCTS teacher (exact L4_vwin)")
    p.add_argument("--mcts-sharp-alpha", type=float, default=0.0, help="Blend alpha*one_hot(best_c) + (1-alpha)*visits for MCTS target policy")
    p.add_argument("--mcts-kl-weight", type=float, default=1.0, help="Relative KL loss weight on MCTS-searched steps vs non-searched anchor steps")
    p.add_argument("--vw-coef", type=float, default=0.5)
    p.add_argument("--vm-coef", type=float, default=0.5)
    p.add_argument("--vc-coef", type=float, default=0.5)
    p.add_argument("--hp-coef", type=float, default=0.25)
    p.add_argument("--init-ckpt", type=str, default="", help="Optional v4 checkpoint to warm-start student+EMA (and default unified self-teacher if --teacher-map is empty)")
    p.add_argument("--ascension", type=int, default=10)
    p.add_argument("--bf16", action="store_true")
    p.add_argument("--compile", action="store_true")
    p.add_argument("--eval-every-updates", type=int, default=50)
    p.add_argument("--eval-episodes-per-rank", type=int, default=128)
    p.add_argument("--eval-envs", type=int, default=32)
    p.add_argument("--eval-seed", type=int, default=990001)
    p.add_argument("--save-every-updates", type=int, default=100)
    p.add_argument("--log-every-updates", type=int, default=5)
    p.add_argument("--seed", type=int, default=4001)
    p.add_argument("--save-dir", type=str, required=True)
    p.add_argument("--resume", type=str, default="auto")
    return p.parse_args()


def _parse_teacher_map(raw: str) -> dict[str, str]:
    out = dict(DEFAULT_TEACHERS)
    if not raw.strip():
        return out
    if raw.strip().startswith("{"):
        out.update(json.loads(raw))
        return out
    for item in raw.split(","):
        if "=" in item:
            k, v = item.split("=", 1)
            out[k.strip().lower()] = v.strip()
    return out


def _load_teacher(ckpt_path: str, device: torch.device) -> tuple[E2Ev3EntityTransformer, bool]:
    raw = torch.load(ckpt_path, map_location="cpu", weights_only=False)
    cfg_d = dict(raw.get("cfg") or raw.get("model_cfg") or {})
    # Strip any v3.2 DOMiNO fields cleanly when loading into base v3 transformer
    for drop_k in ("domino_k",):
        cfg_d.pop(drop_k, None)
    cfg = E2Ev3ModelConfig(**cfg_d)
    model = E2Ev3EntityTransformer(cfg).to(device).eval()
    wkey = "ema_model" if ("ema_model" in raw and isinstance(raw["ema_model"], dict)) else "model"
    sd = strip_state_dict_prefix(raw[wkey])
    for k in list(sd.keys()):
        if k in ("z_emb.weight", "z_macro_film.weight") or k.startswith("v_div_head."):
            sd.pop(k, None)
    model.load_state_dict(sd, strict=True)
    for p in model.parameters():
        p.requires_grad_(False)
    teacher_map_dag = bool((raw.get("args") or {}).get("map_dag_v32", False) or cfg.use_full_entity_seq)
    return model, teacher_map_dag


@torch.no_grad()
def _teacher_forward(
    teacher: E2Ev3EntityTransformer,
    obs_gpu: dict[str, torch.Tensor],
    teacher_map_dag: bool,
    amp_dtype: torch.dtype | None,
) -> tuple[torch.Tensor, torch.Tensor, torch.Tensor, torch.Tensor, torch.Tensor]:
    act_types = obs_gpu["act_types"]
    act_feats = obs_gpu["act_feats"]
    cand_feats = obs_gpu["cand_feats"]
    if not teacher_map_dag:
        macro_m = obs_gpu["is_macro"].ne(0)
        if bool(macro_m.any()):
            act_types = act_types.clone()
            act_feats = act_feats.clone()
            cand_feats = cand_feats.clone()
            # Mask v4/v3.2 map_dag_v32 slots + depth>3 TOK_MAP_PREVIEW so v3.1 teachers see 100% bit-exact v3.1 obs!
            deep_preview = (act_types == TOK_MAP_PREVIEW) & (act_feats[:, :, 2] > 1.01) & macro_m.unsqueeze(-1)
            act_types.masked_fill_(deep_preview, 0)
            m_af = macro_m.view(-1, 1, 1)
            act_feats[:, :, 22:24] = act_feats[:, :, 22:24].masked_fill(m_af, 0.0)
            cand_feats[:, :, 13:16] = cand_feats[:, :, 13:16].masked_fill(m_af, 0.0)

    args = (
        obs_gpu["globals"], obs_gpu["relics"],
        act_types, obs_gpu["act_eids"], act_feats,
        obs_gpu["deck_eids"], obs_gpu["deck_counts"], obs_gpu["deck_meta"],
        obs_gpu["relic_eids"], obs_gpu["p_pwr_ids"], obs_gpu["p_pwr_amts"],
        obs_gpu["e_pwr_tok"], obs_gpu["e_pwr_ids"], obs_gpu["e_pwr_amts"],
        obs_gpu["cand_mask"], obs_gpu["cand_src"], obs_gpu["cand_dst"],
        obs_gpu["cand_sem"], cand_feats, obs_gpu["is_macro"],
    )
    if amp_dtype is not None and obs_gpu["globals"].is_cuda:
        with torch.autocast(device_type="cuda", dtype=amp_dtype):
            return teacher(*args)
    return teacher(*args)


def _distill_loss_with_stats(
    logits: torch.Tensor,
    vw_l: torch.Tensor,
    vm_l: torch.Tensor,
    vc_l: torch.Tensor,
    hp_l: torch.Tensor,
    cand_mask: torch.Tensor,
    is_macro: torch.Tensor,
    is_prac: torch.Tensor,
    was_mcts: torch.Tensor,
    pi_target: torch.Tensor,
    t_win: torch.Tensor,
    t_mile: torch.Tensor,
    t_combat: torch.Tensor,
    t_hp: torch.Tensor,
    has_hp: torch.Tensor,
    mile_min: float,
    mile_max: float,
    mile_bins: int,
    combat_min: float,
    combat_max: float,
    combat_bins: int,
    mcts_kl_weight: float,
    vw_coef: float,
    vm_coef: float,
    vc_coef: float,
    hp_coef: float,
) -> tuple[torch.Tensor, torch.Tensor, torch.Tensor, torch.Tensor, torch.Tensor, torch.Tensor, torch.Tensor, torch.Tensor, torch.Tensor, torch.Tensor]:
    # Exact masked KL(pi_target || pi_student)
    lg = logits.float().masked_fill(cand_mask == 0, -1e9)
    log_p = F.log_softmax(lg, dim=-1)
    pt = pi_target.float().clamp(min=0.0)
    pt_sum = pt.sum(dim=-1, keepdim=True).clamp(min=1e-8)
    pt = pt / pt_sum
    log_pt = torch.where(pt > 1e-8, torch.log(pt.clamp(min=1e-8)), torch.zeros_like(pt))
    kl_per = (pt * (log_pt - log_p.clamp(min=-30.0))).sum(dim=-1).clamp(min=0.0)

    macro_f = is_macro.ne(0).float()
    combat_f = 1.0 - macro_f
    full_f = 1.0 - is_prac.float()
    mcts_f = was_mcts.ne(0).float()

    w_kl = torch.where(was_mcts.ne(0), torch.full_like(kl_per, float(mcts_kl_weight)), torch.ones_like(kl_per))
    kl_loss = (kl_per * w_kl).sum() / w_kl.sum().clamp(min=1.0)
    kl_c = (kl_per * combat_f).sum() / combat_f.sum().clamp(min=1.0)
    kl_m = (kl_per * macro_f).sum() / macro_f.sum().clamp(min=1.0)
    kl_mcts = (kl_per * mcts_f).sum() / mcts_f.sum().clamp(min=1.0)

    agree = (lg.argmax(dim=-1) == pt.argmax(dim=-1)).float()
    acc_c = (agree * combat_f).sum() / combat_f.sum().clamp(min=1.0)
    acc_m = (agree * macro_f).sum() / macro_f.sum().clamp(min=1.0)
    acc_mcts = (agree * mcts_f).sum() / mcts_f.sum().clamp(min=1.0)

    vw_loss = (F.binary_cross_entropy_with_logits(vw_l.float(), t_win.float().clamp(0.0, 1.0), reduction="none") * full_f).sum() / full_f.sum().clamp(min=1.0)
    vm_loss = (twohot_ce_loss(vm_l, t_mile, mile_min, mile_max, mile_bins) * full_f).sum() / full_f.sum().clamp(min=1.0)
    vc_loss = (twohot_ce_loss(vc_l, t_combat, combat_min, combat_max, combat_bins) * combat_f).sum() / combat_f.sum().clamp(min=1.0)
    hp_m = has_hp.float() * combat_f
    hp_loss = (F.binary_cross_entropy_with_logits(hp_l.float(), t_hp.float().clamp(0.0, 1.0), reduction="none") * hp_m).sum() / hp_m.sum().clamp(min=1.0)

    total = kl_loss + float(vw_coef) * vw_loss + float(vm_coef) * vm_loss + float(vc_coef) * vc_loss + float(hp_coef) * hp_loss
    return total, kl_c.detach(), kl_m.detach(), kl_mcts.detach(), acc_c.detach(), acc_m.detach(), acc_mcts.detach(), vw_loss.detach(), vm_loss.detach(), vc_loss.detach()


def main() -> None:
    args = parse_args()
    rank, world, local_rank, device = init_distributed()
    torch.backends.cuda.matmul.allow_tf32 = True
    torch.backends.cudnn.allow_tf32 = True
    torch.manual_seed(args.seed + rank * 1009)
    np.random.seed(args.seed + rank * 1009)

    chars = [c.strip().lower() for c in args.characters.split(",") if c.strip()]
    if args.init_ckpt.strip() and not args.teacher_map.strip():
        # Self-distillation: unified v4 checkpoint serves as frozen teacher for all 6 characters
        teacher_map = {c: args.init_ckpt.strip() for c in chars}
    else:
        teacher_map = _parse_teacher_map(args.teacher_map)

    unified_teacher = (len({teacher_map[c] for c in chars}) == 1)
    n_c = len(chars)
    rem = world % n_c
    if unified_teacher and rem != 0 and rank >= (world - rem):
        train_char = "mixed_all"
        # Assign remainder eval ranks to hardest chars (necrobinder/fool) matching ppo.py
        eval_char = chars[max(0, n_c - rem + (rank - (world - rem)))]
    else:
        train_char = chars[rank % n_c]
        eval_char = train_char
    my_char = eval_char
    my_teacher_path = teacher_map[eval_char]

    save_dir = Path(args.save_dir)
    if rank == 0:
        save_dir.mkdir(parents=True, exist_ok=True)
        with (save_dir / "config.json").open("w") as f:
            json.dump({"args": vars(args), "teachers": teacher_map}, f, indent=2, sort_keys=True)
    if world > 1:
        dist.barrier()

    amp_dtype = torch.bfloat16 if (args.bf16 and device.type == "cuda") else None

    # 1. Load character teacher (frozen v3 EMA)
    teacher, teacher_map_dag = _load_teacher(my_teacher_path, device)
    if args.compile and device.type == "cuda":
        teacher_fwd = torch.compile(teacher)
    else:
        teacher_fwd = teacher

    # 2. Build v4.0 student + EMA
    cfg = E2Ev3ModelConfig.from_preset(args.preset)
    model = E2Ev3EntityTransformer(cfg).to(device)
    ema_model = E2Ev3EntityTransformer(cfg).to(device).eval()
    ema_model.load_state_dict(model.state_dict())

    start_update = 0
    global_steps = 0
    best_mean_wr = -1.0
    resume_path: Path | None = None
    if args.resume == "auto" and (save_dir / "latest.pt").is_file():
        resume_path = save_dir / "latest.pt"
    elif args.resume not in ("", "none", "auto") and Path(args.resume).is_file():
        resume_path = Path(args.resume)

    ckpt_loaded: dict[str, Any] | None = None
    if resume_path is not None:
        ckpt_loaded = torch.load(resume_path, map_location=device, weights_only=False)
        model.load_state_dict(strip_state_dict_prefix(ckpt_loaded["model"]))
        ema_model.load_state_dict(strip_state_dict_prefix(ckpt_loaded.get("ema_model", ckpt_loaded["model"])))
        start_update = int(ckpt_loaded.get("update", 0))
        global_steps = int(ckpt_loaded.get("global_steps", 0))
        best_mean_wr = float(ckpt_loaded.get("best_mean_wr", -1.0))
    elif args.init_ckpt.strip():
        init_raw = torch.load(args.init_ckpt.strip(), map_location=device, weights_only=False)
        init_key = "ema_model" if ("ema_model" in init_raw and isinstance(init_raw["ema_model"], dict)) else "model"
        init_sd = strip_state_dict_prefix(init_raw[init_key])
        model.load_state_dict(init_sd, strict=True)
        ema_model.load_state_dict(init_sd, strict=True)
        if rank == 0:
            print(f"[v4 Distill Init-Ckpt] Warm-started student+EMA from {args.init_ckpt.strip()} ({init_key})", flush=True)

    orig_model = model
    if args.compile and device.type == "cuda":
        # Avoid PyTorch DDPOptimizer FX-bucket split crash ('int' has no attribute 'meta') on large (>100M) models
        torch._dynamo.config.optimize_ddp = False
        model = torch.compile(model)
        ema_eval_model: nn.Module = torch.compile(ema_model)
        loss_fn = torch.compile(_distill_loss_with_stats)
    else:
        ema_eval_model = ema_model
        loss_fn = _distill_loss_with_stats
    ddp_model: nn.Module = (
        DDP(model, device_ids=[local_rank], gradient_as_bucket_view=True, broadcast_buffers=False, bucket_cap_mb=25)
        if world > 1 and device.type == "cuda"
        else (DDP(model) if world > 1 else model)
    )
    if world > 1 and device.type == "cuda" and amp_dtype == torch.bfloat16:
        from torch.distributed.algorithms.ddp_comm_hooks import default_hooks as ddp_comm_hooks
        ddp_model.register_comm_hook(state=None, hook=ddp_comm_hooks.bf16_compress_hook)
    if world > 1 and resume_path is None:
        ema_model.load_state_dict(orig_model.state_dict())

    if args.optimizer == "muon":
        muon_p, adamw_p = split_muon_adamw_params(ddp_model)
        optimizer: torch.optim.Optimizer = HybridMuonAdamW(
            muon_params=muon_p,
            adamw_params=adamw_p,
            lr=args.lr,
            muon_lr_mult=args.muon_lr_mult,
            muon_momentum=0.95,
            muon_nesterov=True,
            muon_ns_steps=5,
            weight_decay=1e-4,
            adam_eps=1e-5,
            use_fused_adamw=(device.type == "cuda"),
            compile_ns=(args.compile and device.type == "cuda"),
        )
    else:
        optimizer = torch.optim.AdamW(ddp_model.parameters(), lr=args.lr, eps=1e-5, weight_decay=1e-4, fused=(device.type == "cuda"))

    if ckpt_loaded is not None and "optimizer" in ckpt_loaded:
        optimizer.load_state_dict(ckpt_loaded["optimizer"])
        if isinstance(optimizer, HybridMuonAdamW):
            optimizer.move_state_to(device)

    # 3. Environments (train + per-rank eval)
    env = E2Ev3VectorEnv(
        n_envs=args.n_envs,
        seed=args.seed + rank * 100_003,
        ascension=args.ascension,
        character=train_char,
        emit_priv=cfg.use_priv_critic,
    )
    env.set_map_dag_v32(True)
    env.set_allow_cross_class(bool(args.allow_cross_class))
    env.set_dense_reward(True)
    env.set_curriculum(0.0, args.combat_practice_prob, args.ascension)
    env.set_lethal(args.lethal_assist_prob, args.lethal_max_expansions)

    eval_env = E2Ev3VectorEnv(
        n_envs=args.eval_envs,
        seed=args.eval_seed + rank * 7919,
        ascension=args.ascension,
        character=eval_char,
        emit_priv=False,
    )
    eval_env.set_map_dag_v32(True)
    eval_env.set_allow_cross_class(bool(args.allow_cross_class))

    mcts_helper = None
    if args.mcts_rollout:
        from sts2.train.mcts_rollout import DirectMctsRolloutHelper
        mcts_helper = DirectMctsRolloutHelper(
            orig_model=teacher,
            device=device,
            amp_dtype=amp_dtype,
            max_envs=args.n_envs,
            n_worlds=args.mcts_worlds,
            sims_per_world=args.mcts_sims,
            sharp_alpha=float(args.mcts_sharp_alpha),
            trigger=args.mcts_trigger,
            env_frac=args.mcts_env_frac,
            use_lethal=1 if args.mcts_use_lethal else 0,
            map_dag_v32=True,
            allow_cross_class=bool(args.allow_cross_class),
            use_compile=args.compile,
            use_cudagraph=True,
        )

    T = args.rollout_steps
    N = args.n_envs
    B_flat = T * N
    steps_per_rollout_global = B_flat * world
    total_updates = max(1, args.total_steps // steps_per_rollout_global)
    n_params = sum(p.numel() for p in orig_model.parameters())

    if rank == 0:
        print(
            f"[STS2 v4.0 Stage-1 Distill] preset={args.preset} d={cfg.d_model}x{cfg.n_layers}({cfg.n_heads}h) "
            f"cand_dec={cfg.cand_decoder_layers} full_seq={int(cfg.use_full_entity_seq)} params={n_params:,} "
            f"world={world} chars={chars} rollout_global={steps_per_rollout_global:,} "
            f"B_opt={args.global_batch_size:,} micro={args.microbatch_size} mcts={int(args.mcts_rollout)} "
            f"cross_class={int(args.allow_cross_class)} total_upd={total_updates}",
            flush=True,
        )

    # Pre-allocate compact GPU rollout buffers
    fd = amp_dtype if amp_dtype is not None else torch.float32
    buf: dict[str, torch.Tensor] = {
        "globals": torch.empty((T, N, env.global_f), dtype=fd, device=device),
        "relics": torch.empty((T, N, env.relic_bits), dtype=torch.uint8, device=device),
        "act_types": torch.empty((T, N, env.max_active), dtype=torch.uint8, device=device),
        "act_eids": torch.empty((T, N, env.max_active), dtype=torch.int16, device=device),
        "act_feats": torch.empty((T, N, env.max_active, env.token_f), dtype=fd, device=device),
        "deck_eids": torch.empty((T, N, env.max_deck_bag), dtype=torch.int16, device=device),
        "deck_counts": torch.empty((T, N, env.max_deck_bag, 3), dtype=torch.uint8, device=device),
        "deck_meta": torch.empty((T, N, env.max_deck_bag, 2), dtype=torch.uint8, device=device),
        "relic_eids": torch.empty((T, N, env.max_relic_bag), dtype=torch.int16, device=device),
        "p_pwr_ids": torch.empty((T, N, env.max_powers), dtype=torch.int16, device=device),
        "p_pwr_amts": torch.empty((T, N, env.max_powers), dtype=torch.int16, device=device),
        "e_pwr_tok": torch.empty((T, N, env.max_enemies), dtype=torch.uint8, device=device),
        "e_pwr_ids": torch.empty((T, N, env.max_enemies, env.max_powers), dtype=torch.int16, device=device),
        "e_pwr_amts": torch.empty((T, N, env.max_enemies, env.max_powers), dtype=torch.int16, device=device),
        "cand_mask": torch.empty((T, N, env.max_cands), dtype=torch.uint8, device=device),
        "cand_src": torch.empty((T, N, env.max_cands), dtype=torch.int16, device=device),
        "cand_dst": torch.empty((T, N, env.max_cands), dtype=torch.int16, device=device),
        "cand_sem": torch.empty((T, N, env.max_cands), dtype=torch.int16, device=device),
        "cand_feats": torch.empty((T, N, env.max_cands, env.cand_f), dtype=fd, device=device),
        "is_macro": torch.empty((T, N), dtype=torch.uint8, device=device),
        "pi_target": torch.empty((T, N, env.max_cands), dtype=fd, device=device),
        "t_vw": torch.empty((T, N), dtype=torch.float32, device=device),
        "t_vm": torch.empty((T, N), dtype=torch.float32, device=device),
        "t_vc": torch.empty((T, N), dtype=torch.float32, device=device),
        "rew_win": torch.empty((T, N), dtype=torch.float32, device=device),
        "rew_mile": torch.empty((T, N), dtype=torch.float32, device=device),
        "rew_cbt": torch.empty((T, N), dtype=torch.float32, device=device),
        "dones": torch.empty((T, N), dtype=torch.uint8, device=device),
        "cbt_done": torch.empty((T, N), dtype=torch.uint8, device=device),
        "was_prac": torch.empty((T, N), dtype=torch.uint8, device=device),
        "was_mcts": torch.empty((T, N), dtype=torch.uint8, device=device),
        "post_hp": torch.empty((T, N), dtype=torch.float32, device=device),
    }
    if cfg.use_priv_critic:
        buf["priv_globals"] = torch.empty((T, N, env.priv_global_f), dtype=fd, device=device)
        buf["priv_tok_types"] = torch.empty((T, N, env.priv_max_tokens), dtype=torch.uint8, device=device)
        buf["priv_tok_eids"] = torch.empty((T, N, env.priv_max_tokens), dtype=torch.int16, device=device)
        buf["priv_tok_feats"] = torch.empty((T, N, env.priv_max_tokens, env.priv_tok_f), dtype=fd, device=device)

    obs_keys = [
        "globals", "relics", "act_types", "act_eids", "act_feats",
        "deck_eids", "deck_counts", "deck_meta", "relic_eids",
        "p_pwr_ids", "p_pwr_amts", "e_pwr_tok", "e_pwr_ids", "e_pwr_amts",
        "cand_mask", "cand_src", "cand_dst", "cand_sem", "cand_feats", "is_macro",
    ]
    priv_keys = ["priv_globals", "priv_tok_types", "priv_tok_eids", "priv_tok_feats"] if cfg.use_priv_critic else []

    def _run_multi_char_eval(upd: int) -> float:
        t_ev0 = time.perf_counter()
        ema_model.eval()
        # Each rank evaluates its own character locally (world=1) so all 6 characters run in parallel!
        m = run_deterministic_eval_v3(
            model=ema_eval_model,
            mile_support=ema_model.mile_support,
            combat_support=ema_model.combat_support,
            eval_env=eval_env,
            target_episodes_global=args.eval_episodes_per_rank,
            eval_seed=args.eval_seed + (rank // len(chars)) * 100_000,
            rank=0,
            world=1,
            device=device,
            amp_dtype=amp_dtype,
        )
        c_idx = chars.index(my_char)
        pack = torch.zeros((len(chars), 5), dtype=torch.float64, device=device)
        eps_n = float(m.get("eval_episodes", args.eval_episodes_per_rank))
        pack[c_idx, 0] = float(m["eval_wr"]) * eps_n
        pack[c_idx, 1] = float(m["eval_avg_floor"]) * eps_n
        pack[c_idx, 2] = float(m["eval_act1_pass"]) * eps_n
        pack[c_idx, 3] = float(m.get("eval_act2_pass", 0.0)) * eps_n
        pack[c_idx, 4] = eps_n
        if world > 1:
            dist.all_reduce(pack, op=dist.ReduceOp.SUM)
        mean_wr = 0.0
        if rank == 0:
            parts = []
            wrs, fls, a1s, a2s = [], [], [], []
            rec: dict[str, Any] = {
                "type": "eval",
                "update": upd,
                "global_steps": global_steps,
                "ts": time.time(),
                "per_char": {},
            }
            for i, ch in enumerate(chars):
                cnt = max(1.0, float(pack[i, 4]))
                wr = float(pack[i, 0]) / cnt
                fl = float(pack[i, 1]) / cnt
                a1 = float(pack[i, 2]) / cnt
                a2 = float(pack[i, 3]) / cnt
                wrs.append(wr)
                fls.append(fl)
                a1s.append(a1)
                a2s.append(a2)
                parts.append(f"{ch[:3]}={wr*100:.1f}%")
                rec["per_char"][ch] = {
                    "wr": round(wr, 5),
                    "floor": round(fl, 3),
                    "a1": round(a1, 4),
                    "a2": round(a2, 4),
                    "eps": int(cnt),
                }
                rec[f"eval_wr_{ch}"] = round(wr, 5)
            mean_wr = float(sum(wrs) / max(1, len(wrs)))
            mean_fl = float(sum(fls) / max(1, len(fls)))
            mean_a1 = float(sum(a1s) / max(1, len(a1s)))
            mean_a2 = float(sum(a2s) / max(1, len(a2s)))
            rec["mean_wr"] = round(mean_wr, 5)
            rec["eval_wr"] = round(mean_wr, 5)
            rec["eval_avg_floor"] = round(mean_fl, 3)
            rec["eval_act1_pass"] = round(mean_a1, 5)
            rec["eval_act2_pass"] = round(mean_a2, 5)
            print(
                f"[v4 S1 EVAL Upd {upd:5d} | {global_steps/1e6:6.1f}M] "
                f"meanWR={mean_wr*100:.2f}% F={mean_fl:.1f} ({time.perf_counter()-t_ev0:.1f}s) | " + " ".join(parts),
                flush=True,
            )
            with (save_dir / "metrics.jsonl").open("a") as mf:
                mf.write(json.dumps(rec) + "\n")
        if world > 1:
            t_mw = torch.tensor([mean_wr], dtype=torch.float64, device=device)
            dist.broadcast(t_mw, src=0)
            mean_wr = float(t_mw.item())
        return mean_wr

    # Background async checkpoint writer on rank 0 so slow network VEPFS writes never stall 32 GPUs!
    save_q: queue.Queue[tuple[Path, Path | None, dict[str, Any]] | None] | None = None
    save_thread: threading.Thread | None = None
    if rank == 0:
        save_q = queue.Queue(maxsize=2)
        def _ckpt_writer_loop() -> None:
            assert save_q is not None
            while True:
                item = save_q.get()
                if item is None:
                    save_q.task_done()
                    break
                dst_path, alias_path, payload_cpu = item
                try:
                    tmp_path = dst_path.with_suffix(dst_path.suffix + ".tmp")
                    torch.save(payload_cpu, tmp_path)
                    os.replace(tmp_path, dst_path)
                    if alias_path is not None:
                        tmp_alias = alias_path.with_suffix(alias_path.suffix + ".tmp")
                        if tmp_alias.exists():
                            tmp_alias.unlink()
                        try:
                            os.link(dst_path, tmp_alias)
                        except OSError:
                            shutil.copy2(dst_path, tmp_alias)
                        os.replace(tmp_alias, alias_path)
                except Exception as exc:
                    print(f"[v4 S1 WARN] Async save failed for {dst_path}: {exc}", flush=True)
                finally:
                    save_q.task_done()
        save_thread = threading.Thread(target=_ckpt_writer_loop, daemon=True)
        save_thread.start()

    def _to_cpu_obj(obj: Any) -> Any:
        if isinstance(obj, torch.Tensor):
            return obj.detach().to("cpu", non_blocking=False)
        if isinstance(obj, dict):
            return {k: _to_cpu_obj(v) for k, v in obj.items()}
        if isinstance(obj, list):
            return [_to_cpu_obj(v) for v in obj]
        if isinstance(obj, tuple):
            return tuple(_to_cpu_obj(v) for v in obj)
        return obj

    def _enqueue_save(dst_path: Path, alias_path: Path | None, payload: dict[str, Any]) -> None:
        assert save_q is not None
        # Snapshot tensors to CPU RAM (~0.3s) so GPU training resumes immediately while VEPFS writes async
        cpu_payload = _to_cpu_obj(payload)
        save_q.put((dst_path, alias_path, cpu_payload))

    if start_update == 0 and args.init_ckpt.strip() and args.eval_every_updates > 0:
        best_mean_wr = _run_multi_char_eval(0)

    t_start = time.perf_counter()
    start_global_steps = global_steps
    upd = start_update
    while global_steps < args.total_steps:
        upd += 1
        # Step-based Cosine LR with linear warmup (world-size invariant on resume!)
        warmup_s = max(1, int(args.lr_warmup_steps))
        step_after = global_steps + steps_per_rollout_global
        if step_after <= warmup_s:
            lr_now = args.lr * (0.1 + 0.9 * (step_after / float(warmup_s)))
        else:
            frac = min(1.0, (step_after - warmup_s) / float(max(1, args.total_steps - warmup_s)))
            lr_now = args.min_lr + 0.5 * (args.lr - args.min_lr) * (1.0 + math.cos(math.pi * frac))
        for pg in optimizer.param_groups:
            pg["lr"] = lr_now

        # --- 1. Rollout with fast v3 teacher (+ optional L4 MCTS) ---
        t_r0 = time.perf_counter()
        mcts_searches = 0
        mcts_flips = 0
        for step in range(T):
            obs = env.obs_dict()
            obs_gpu = {k: obs[k].to(device, non_blocking=True) for k in obs_keys}
            t_lg, t_vw_l, t_vm_l, t_vc_l, _ = _teacher_forward(teacher_fwd, obs_gpu, teacher_map_dag, amp_dtype)
            t_vw, t_vm, t_vc = teacher.expected_values(t_vw_l, t_vm_l, t_vc_l)

            t_lg_f = t_lg.float().masked_fill(obs_gpu["cand_mask"] == 0, -1e9)
            pi_t = F.softmax(t_lg_f / max(0.05, float(args.teacher_temp)), dim=-1)
            # Sample from teacher policy for rich state coverage (or argmax? Sampling explores diverse real states!)
            acts_gpu = torch.multinomial(pi_t.clamp(min=1e-8), num_samples=1).squeeze(-1)
            acts_cpu = acts_gpu.to("cpu", dtype=torch.int32)

            buf["was_mcts"][step].zero_()
            if mcts_helper is not None:
                top1_np = pi_t.max(dim=-1).values.detach().cpu().numpy()
                s_loc, _, s_pi, ns, nf = mcts_helper.override_step(
                    env, t_lg_f, t_vw, top1_np, acts_cpu, step_seed=args.seed + upd * 1009 + step,
                )
                mcts_searches += ns
                mcts_flips += nf
                if ns > 0:
                    s_loc_g = torch.from_numpy(s_loc).to(device=device, dtype=torch.long)
                    pi_t[s_loc_g] = s_pi[:ns].to(device=device, dtype=torch.float32)
                    buf["was_mcts"][step][s_loc_g] = 1

            # Store obs + targets in compact GPU buffer
            for k in obs_keys:
                buf[k][step].copy_(obs_gpu[k].to(buf[k].dtype), non_blocking=True)
            for k in priv_keys:
                buf[k][step].copy_(obs[k].to(device=device, dtype=buf[k].dtype, non_blocking=True), non_blocking=True)
            buf["pi_target"][step].copy_(pi_t.to(fd), non_blocking=True)
            buf["t_vw"][step].copy_(t_vw, non_blocking=True)
            buf["t_vm"][step].copy_(t_vm, non_blocking=True)
            buf["t_vc"][step].copy_(t_vc, non_blocking=True)

            _, info = env.step(acts_cpu)
            buf["rew_win"][step].copy_(info["rewards_win"].to(device, non_blocking=True), non_blocking=True)
            buf["rew_mile"][step].copy_(info["rewards_mile"].to(device, non_blocking=True), non_blocking=True)
            # Practice combat reward: win/loss + HP preservation delta (matches ppo.py combat practice scale)
            r_cbt_step = info["rewards_win"] + 0.5 * info["prac_hp_delta_frac"]
            buf["rew_cbt"][step].copy_(r_cbt_step.to(device, non_blocking=True), non_blocking=True)
            buf["dones"][step].copy_(info["dones"].to(device, non_blocking=True), non_blocking=True)
            buf["cbt_done"][step].copy_(info["combat_ended"].to(device, non_blocking=True), non_blocking=True)
            buf["was_prac"][step].copy_(info["was_practice"].to(device, non_blocking=True), non_blocking=True)
            buf["post_hp"][step].copy_(info["combat_end_hp_frac"].to(device, non_blocking=True), non_blocking=True)

        # Bootstrap final value with teacher for exact empirical Semi-MDP GAE/MC returns
        obs_end = env.obs_dict()
        obs_end_g = {k: obs_end[k].to(device, non_blocking=True) for k in obs_keys}
        _, b_vw_l, b_vm_l, b_vc_l, _ = _teacher_forward(teacher_fwd, obs_end_g, teacher_map_dag, amp_dtype)
        b_vw, b_vm, b_vc = teacher.expected_values(b_vw_l, b_vm_l, b_vc_l)

        gae = compute_semimdp_dual_gae(
            is_macro=buf["is_macro"].cpu(),
            was_practice=buf["was_prac"].cpu(),
            dones=buf["dones"].cpu(),
            combat_ended=buf["cbt_done"].cpu(),
            rew_win=buf["rew_win"].cpu(),
            rew_mile=buf["rew_mile"].cpu(),
            rew_combat=buf["rew_cbt"].cpu(),
            v_win=buf["t_vw"].cpu(),
            v_mile=buf["t_vm"].cpu(),
            v_combat=buf["t_vc"].cpu(),
            boot_v_win=b_vw.cpu(),
            boot_v_mile=b_vm.cpu(),
            boot_v_combat=b_vc.cpu(),
            gamma_macro=1.0,
            lam_macro=0.98,
            lam_combat=0.95,
            mile_min=cfg.mile_min,
            mile_max=cfg.mile_max,
            combat_min=cfg.combat_min,
            combat_max=cfg.combat_max,
        )
        hp_tgt_cpu, hp_msk_cpu = compute_combat_end_hp_targets(
            is_macro=buf["is_macro"].cpu(),
            dones=buf["dones"].cpu(),
            combat_ended=buf["cbt_done"].cpu(),
            combat_end_hp_frac=buf["post_hp"].cpu(),
        )
        amc = float(args.alpha_mc)
        f_t_win = ((1.0 - amc) * buf["t_vw"] + amc * gae["ret_win"].to(device)).view(B_flat)
        f_t_mile = ((1.0 - amc) * buf["t_vm"] + amc * gae["ret_mile"].to(device)).view(B_flat)
        f_t_cbt = ((1.0 - amc) * buf["t_vc"] + amc * gae["ret_combat"].to(device)).view(B_flat)
        f_t_hp = hp_tgt_cpu.to(device).view(B_flat)
        f_has_hp = hp_msk_cpu.to(device).view(B_flat)
        t_roll = time.perf_counter() - t_r0

        # --- 2. Supervised Distillation Update on v4.0 Student (1 fresh pass!) ---
        t_o0 = time.perf_counter()
        ddp_model.train()
        perm = torch.randperm(B_flat, device=device)
        per_rank_opt_b = max(args.microbatch_size, args.global_batch_size // max(1, world))
        n_opt_steps = max(1, B_flat // per_rank_opt_b)
        accum_steps = max(1, per_rank_opt_b // args.microbatch_size)

        stat_vec = torch.zeros(9, dtype=torch.float64, device=device)
        n_mb_tot = 0

        for os_i in range(n_opt_steps):
            optimizer.zero_grad(set_to_none=True)
            base_i = os_i * per_rank_opt_b
            for ac_i in range(accum_steps):
                s_i = base_i + ac_i * args.microbatch_size
                e_i = min(B_flat, s_i + args.microbatch_size)
                if e_i <= s_i:
                    continue
                idx = perm[s_i:e_i]
                mb_g = buf["globals"].view(B_flat, -1)[idx]
                mb_rl = buf["relics"].view(B_flat, -1)[idx]
                mb_at = buf["act_types"].view(B_flat, -1)[idx]
                mb_ae = buf["act_eids"].view(B_flat, -1)[idx]
                mb_af = buf["act_feats"].view(B_flat, env.max_active, env.token_f)[idx]
                mb_de = buf["deck_eids"].view(B_flat, -1)[idx]
                mb_dc = buf["deck_counts"].view(B_flat, env.max_deck_bag, 3)[idx]
                mb_dm = buf["deck_meta"].view(B_flat, env.max_deck_bag, 2)[idx]
                mb_re = buf["relic_eids"].view(B_flat, -1)[idx]
                mb_ppi = buf["p_pwr_ids"].view(B_flat, -1)[idx]
                mb_ppa = buf["p_pwr_amts"].view(B_flat, -1)[idx]
                mb_ept = buf["e_pwr_tok"].view(B_flat, -1)[idx]
                mb_epi = buf["e_pwr_ids"].view(B_flat, env.max_enemies, env.max_powers)[idx]
                mb_epa = buf["e_pwr_amts"].view(B_flat, env.max_enemies, env.max_powers)[idx]
                mb_cm = buf["cand_mask"].view(B_flat, -1)[idx]
                mb_cs = buf["cand_src"].view(B_flat, -1)[idx]
                mb_cd = buf["cand_dst"].view(B_flat, -1)[idx]
                mb_csem = buf["cand_sem"].view(B_flat, -1)[idx]
                mb_cf = buf["cand_feats"].view(B_flat, env.max_cands, env.cand_f)[idx]
                mb_im = buf["is_macro"].view(B_flat)[idx]

                if cfg.use_priv_critic:
                    mb_pg = buf["priv_globals"].view(B_flat, -1)[idx]
                    mb_pt = buf["priv_tok_types"].view(B_flat, -1)[idx]
                    mb_pe = buf["priv_tok_eids"].view(B_flat, -1)[idx]
                    mb_pf = buf["priv_tok_feats"].view(B_flat, env.priv_max_tokens, env.priv_tok_f)[idx]
                    mb_hp_bit = (torch.rand((idx.shape[0],), device=device) >= args.priv_dropout).to(mb_g.dtype)
                else:
                    mb_pg = mb_pt = mb_pe = mb_pf = mb_hp_bit = None

                sync_ctx = ddp_model.no_sync() if (world > 1 and ac_i + 1 < accum_steps) else torch.enable_grad()
                with sync_ctx:
                    if amp_dtype is not None and device.type == "cuda":
                        with torch.autocast(device_type="cuda", dtype=amp_dtype):
                            lg, vw_l, vm_l, vc_l, hp_l = ddp_model(
                                mb_g, mb_rl, mb_at, mb_ae, mb_af,
                                mb_de, mb_dc, mb_dm, mb_re,
                                mb_ppi, mb_ppa, mb_ept, mb_epi, mb_epa,
                                mb_cm, mb_cs, mb_cd, mb_csem, mb_cf, mb_im,
                                mb_pg, mb_pt, mb_pe, mb_pf, mb_hp_bit,
                            )
                    else:
                        lg, vw_l, vm_l, vc_l, hp_l = ddp_model(
                            mb_g, mb_rl, mb_at, mb_ae, mb_af,
                            mb_de, mb_dc, mb_dm, mb_re,
                            mb_ppi, mb_ppa, mb_ept, mb_epi, mb_epa,
                            mb_cm, mb_cs, mb_cd, mb_csem, mb_cf, mb_im,
                            mb_pg, mb_pt, mb_pe, mb_pf, mb_hp_bit,
                        )
                    loss, klc, klm, klmcts, accc, accm, accmcts, lvw, lvm, lvc = loss_fn(
                        lg, vw_l, vm_l, vc_l, hp_l,
                        mb_cm, mb_im, buf["was_prac"].view(B_flat)[idx],
                        buf["was_mcts"].view(B_flat)[idx],
                        buf["pi_target"].view(B_flat, env.max_cands)[idx],
                        f_t_win[idx], f_t_mile[idx], f_t_cbt[idx], f_t_hp[idx], f_has_hp[idx],
                        cfg.mile_min, cfg.mile_max, cfg.mile_bins,
                        cfg.combat_min, cfg.combat_max, cfg.combat_bins,
                        float(args.mcts_kl_weight),
                        float(args.vw_coef), float(args.vm_coef), float(args.vc_coef), float(args.hp_coef),
                    )
                    (loss / float(accum_steps)).backward()
                stat_vec += torch.stack([klc, klm, klmcts, accc, accm, accmcts, lvw, lvm, lvc]).double()
                n_mb_tot += 1

            nn.utils.clip_grad_norm_(ddp_model.parameters(), args.max_grad_norm)
            optimizer.step()
            update_ema(ema_model, orig_model, decay=args.ema_decay)

        t_opt = time.perf_counter() - t_o0
        global_steps += steps_per_rollout_global

        is_last = global_steps >= args.total_steps
        if rank == 0 and (upd % args.log_every_updates == 0 or upd == start_update + 1 or is_last):
            inv_mb = 1.0 / max(1, n_mb_tot)
            stat_kl_c, stat_kl_m, stat_kl_mcts, stat_acc_c, stat_acc_m, stat_acc_mcts, stat_vw, stat_vm, stat_vc = (stat_vec * inv_mb).cpu().tolist()
            sps = (global_steps - start_global_steps) / max(1e-6, time.perf_counter() - t_start)
            inst_sps = steps_per_rollout_global / max(1e-6, t_roll + t_opt)
            vram_gb = (torch.cuda.max_memory_allocated(device) / (1024**3)) if device.type == "cuda" else 0.0
            mcts_str = f" mcts=({mcts_searches}s/{mcts_flips}f kl={stat_kl_mcts:.3f} acc={stat_acc_mcts*100:.1f}%)" if args.mcts_rollout else ""
            print(
                f"[v4 S1 Upd {upd:5d}] steps={global_steps:,}/{args.total_steps:,} sps={sps:,.0f}(inst={inst_sps:,.0f}) "
                f"(roll={t_roll:.2f}s opt={t_opt:.2f}s vram={vram_gb:.1f}G) | "
                f"klC={stat_kl_c:.4f} klM={stat_kl_m:.4f} "
                f"accC={stat_acc_c*100:.1f}% accM={stat_acc_m*100:.1f}% | "
                f"vw={stat_vw:.4f} vm={stat_vm:.3f} vc={stat_vc:.3f}{mcts_str} lr={lr_now:.2e}",
                flush=True,
            )
            with (save_dir / "metrics.jsonl").open("a") as mf:
                mf.write(json.dumps({
                    "type": "train",
                    "update": upd,
                    "global_steps": global_steps,
                    "ts": time.time(),
                    "sps": round(sps, 1),
                    "lr": lr_now,
                    "eff_global_batch": args.global_batch_size,
                    "kl_combat": round(stat_kl_c, 5),
                    "kl_macro": round(stat_kl_m, 5),
                    "kl_mcts": round(stat_kl_mcts, 5),
                    "acc_combat": round(stat_acc_c, 4),
                    "acc_macro": round(stat_acc_m, 4),
                    "acc_mcts": round(stat_acc_mcts, 4),
                    "v_win_loss": round(stat_vw, 5),
                    "v_mile_loss": round(stat_vm, 5),
                    "v_combat_loss": round(stat_vc, 5),
                }) + "\n")

        if args.eval_every_updates > 0 and (upd % args.eval_every_updates == 0 or is_last):
            mean_wr = _run_multi_char_eval(upd)
            if rank == 0 and mean_wr > best_mean_wr:
                best_mean_wr = mean_wr
                _enqueue_save(
                    save_dir / "best.pt",
                    None,
                    {
                        "model": orig_model.state_dict(),
                        "ema_model": ema_model.state_dict(),
                        "cfg": vars(cfg),
                        "args": vars(args),
                        "character": "mixed_all",
                        "update": upd,
                        "global_steps": global_steps,
                        "best_mean_wr": best_mean_wr,
                    },
                )

        if rank == 0 and args.save_every_updates > 0 and (upd % args.save_every_updates == 0 or is_last):
            _enqueue_save(
                save_dir / f"ckpt_upd{upd:06d}.pt",
                save_dir / "latest.pt",
                {
                    "model": orig_model.state_dict(),
                    "ema_model": ema_model.state_dict(),
                    "optimizer": optimizer.state_dict(),
                    "cfg": vars(cfg),
                    "args": vars(args),
                    "character": "mixed_all",
                    "update": upd,
                    "global_steps": global_steps,
                    "best_mean_wr": best_mean_wr,
                },
            )

    if save_q is not None and save_thread is not None:
        save_q.put(None)
        save_thread.join()

    env.close()
    eval_env.close()
    if mcts_helper is not None:
        mcts_helper.close()
    if dist.is_initialized():
        dist.destroy_process_group()


if __name__ == "__main__":
    main()
