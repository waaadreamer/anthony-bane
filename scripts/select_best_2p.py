#!/usr/bin/env python3
"""
Distributed 32-GPU Unbiased Multi-Seed Selection & Model Soup Evaluator for STSN-2P (21 Pairs, A10).

Evaluates multiple named checkpoint specs (raw paths OR `soup:<pathA>:<pathB>:<alpha>`) on the EXACT
same isolated fresh seed across all 21 character pairs (strictly equal episodes per pair when
`--eps-per-pair` is specified, or balanced across all ranks), computes 21-pair macro WR, overall WR,
floor, A2+/A3, per-pair breakdown, and saves the certified winning clean EMA checkpoint!

Usage (4x8 = 32 GPUs via torchrun):
  torchrun --nnodes=4 --node_rank=$R --nproc_per_node=8 --master_addr=... --master_port=29696 \
    scripts/select_best_2p.py \
    --seed 1100001 --eps-per-pair 256 --eval-envs 32 \
    --out /path/to/selection.json --save-best /path/to/best_ema.pt \
    --candidates "v2_125=/path/best.pt" "v2_300=/path/ckpt_iter000300.pt" "soup50=soup:/path/ckpt_iter000150.pt:/path/ckpt_iter000300.pt:0.5"
"""
from __future__ import annotations

import argparse
import json
import os
import time
from pathlib import Path
from typing import Any

import numpy as np
import torch
import torch.distributed as dist

from sts2.env.coop_vec_env import COOP_NUM_CHAR_PAIRS, CoopVecEnv
from sts2.model.transformer_2p import E2Ev4CoopModelConfig, E2Ev4CoopTransformer
from sts2.train.ppo_2p import OBS_KEYS_PUBLIC, _as_tensor, _forward_model

CHAR_NAMES = ["Ironclad", "Silent", "Fool", "Necrobinder", "Regent", "Defect"]
PAIR_NAMES = [f"{CHAR_NAMES[i]}+{CHAR_NAMES[j]}" for i in range(6) for j in range(i, 6)]


def _strip_sd(sd_raw: dict[str, torch.Tensor]) -> dict[str, torch.Tensor]:
    out: dict[str, torch.Tensor] = {}
    for k, v in sd_raw.items():
        while k.startswith(("_orig_mod.", "module.")):
            k = k[len("_orig_mod."):] if k.startswith("_orig_mod.") else k[len("module."):]
        out[k] = v.detach().cpu()
    return out


def _load_ema_sd(path: str) -> tuple[dict[str, torch.Tensor], dict[str, Any]]:
    ck = torch.load(path, map_location="cpu", weights_only=False)
    sd_raw = ck["ema_model"] if isinstance(ck, dict) and "ema_model" in ck else (
        ck["model"] if isinstance(ck, dict) and "model" in ck else ck
    )
    cfg = dict(ck["cfg"]) if isinstance(ck, dict) and "cfg" in ck else E2Ev4CoopModelConfig.from_preset("coop_135m").__dict__
    cfg["grad_ckpt"] = False
    return _strip_sd(sd_raw), cfg


def _resolve_spec(spec: str) -> tuple[dict[str, torch.Tensor], dict[str, Any]]:
    if spec.startswith("soup:"):
        # soup:<pathA>:<pathB>:<alpha>  -> (1 - alpha) * A + alpha * B
        parts = spec[len("soup:"):].rsplit(":", 2)
        if len(parts) != 3:
            raise ValueError(f"Invalid soup spec (expected soup:<pathA>:<pathB>:<alpha>): {spec}")
        path_a, path_b, alpha_s = parts
        alpha = float(alpha_s)
        sd_a, cfg = _load_ema_sd(path_a)
        sd_b, _ = _load_ema_sd(path_b)
        blended: dict[str, torch.Tensor] = {}
        for k, va in sd_a.items():
            vb = sd_b[k]
            if va.is_floating_point():
                blended[k] = ((1.0 - alpha) * va.float() + alpha * vb.float()).to(va.dtype)
            else:
                blended[k] = vb.clone()
        return blended, cfg
    return _load_ema_sd(spec)


@torch.no_grad()
def eval_exact_21pairs(
    model: torch.nn.Module,
    device: torch.device,
    ascension: int,
    eps_per_pair: int,
    eval_envs: int,
    base_seed: int,
    rank: int,
    world: int,
) -> dict[str, Any]:
    """Exact stratified evaluation: EVERY pair p in 0..20 gets exact `eps_per_pair` independent runs."""
    t0 = time.perf_counter()
    model.eval()
    use_amp = device.type == "cuda"
    amp_dtype = torch.bfloat16 if use_amp else torch.float32

    # Partition (pair_id, chunk_idx) jobs across DDP ranks deterministically so all 32 GPUs stay balanced!
    # Split each pair into chunks of size `eval_envs`
    jobs: list[tuple[int, int, int]] = []  # (pair_id, chunk_id, n_eps)
    for pid in range(COOP_NUM_CHAR_PAIRS):
        rem = eps_per_pair
        cid = 0
        while rem > 0:
            n_c = min(eval_envs, rem)
            jobs.append((pid, cid, n_c))
            rem -= n_c
            cid += 1

    my_jobs = [j for idx, j in enumerate(jobs) if idx % world == rank]
    loc_pair_eps = np.zeros(COOP_NUM_CHAR_PAIRS, dtype=np.int64)
    loc_pair_wins = np.zeros(COOP_NUM_CHAR_PAIRS, dtype=np.int64)
    loc_floors = 0
    loc_act2 = 0
    loc_act3 = 0

    for pid, cid, active_n in my_jobs:
        jseed = base_seed + pid * 1000003 + cid * 7919
        ev = CoopVecEnv(num_envs=active_n, seed=jseed, ascension=ascension, fixed_pair_idx=pid, include_priv=False)
        obs = ev.reset()
        has_priv = torch.zeros((active_n,), dtype=torch.float32, device=device)
        done_arr = np.zeros((active_n,), dtype=bool)
        won_arr = np.zeros((active_n,), dtype=np.int64)
        fl_arr = np.zeros((active_n,), dtype=np.int64)
        act_arr = np.zeros((active_n,), dtype=np.int64)
        for _ in range(12000):
            if done_arr.all():
                break
            obs_t = {k: _as_tensor(obs[k]).to(device, non_blocking=True) for k in OBS_KEYS_PUBLIC}
            with torch.autocast(device_type=device.type, dtype=amp_dtype, enabled=use_amp):
                logits, _, _, _, _ = _forward_model(model, obs_t, has_priv=has_priv)
            acts = logits.argmax(dim=-1).cpu().numpy()
            obs, info = ev.step(acts, auto_reset=False)
            newly = (~done_arr) & (info["done"] != 0)
            if np.any(newly):
                done_arr[newly] = True
                won_arr[newly] = info["won"][newly]
                fl_arr[newly] = info["floor"][newly]
                act_arr[newly] = info["act"][newly]
        if not done_arr.all():
            still = ~done_arr
            fl_arr[still] = info["floor"][still]
            act_arr[still] = info["act"][still]
        loc_pair_eps[pid] += active_n
        loc_pair_wins[pid] += int(won_arr.sum())
        loc_floors += int(fl_arr.sum())
        loc_act2 += int((act_arr >= 2).sum())
        loc_act3 += int((act_arr >= 3).sum())
        ev.close()

    if world > 1 and dist.is_initialized():
        vec = torch.tensor(
            [loc_floors, loc_act2, loc_act3] + loc_pair_eps.tolist() + loc_pair_wins.tolist(),
            dtype=torch.int64,
            device=device,
        )
        dist.all_reduce(vec, op=dist.ReduceOp.SUM)
        vals = vec.cpu().tolist()
        g_floors, g_act2, g_act3 = vals[0], vals[1], vals[2]
        g_pe = np.asarray(vals[3 : 3 + COOP_NUM_CHAR_PAIRS], dtype=np.int64)
        g_pw = np.asarray(vals[3 + COOP_NUM_CHAR_PAIRS :], dtype=np.int64)
    else:
        g_floors, g_act2, g_act3 = loc_floors, loc_act2, loc_act3
        g_pe, g_pw = loc_pair_eps, loc_pair_wins

    tot_eps = int(g_pe.sum())
    tot_wins = int(g_pw.sum())
    pair_wr = [round(float(g_pw[p]) / float(max(1, g_pe[p])), 5) for p in range(COOP_NUM_CHAR_PAIRS)]
    macro_wr = float(np.mean(pair_wr))
    return {
        "eval_eps": tot_eps,
        "eval_wins": tot_wins,
        "eval_wr": float(tot_wins) / float(max(1, tot_eps)),
        "macro_wr": macro_wr,
        "eval_floor": float(g_floors) / float(max(1, tot_eps)),
        "eval_act2": float(g_act2) / float(max(1, tot_eps)),
        "eval_act3": float(g_act3) / float(max(1, tot_eps)),
        "min_pair_wr": float(min(pair_wr)),
        "max_pair_wr": float(max(pair_wr)),
        "eval_pair_wr": pair_wr,
        "eval_pair_eps": g_pe.tolist(),
        "eval_pair_wins": g_pw.tolist(),
        "eval_time_s": round(time.perf_counter() - t0, 2),
    }


def main() -> None:
    p = argparse.ArgumentParser()
    p.add_argument("--seed", type=int, default=1100001)
    p.add_argument("--ascension", type=int, default=10)
    p.add_argument("--eps-per-pair", type=int, default=256, help="256 x 21 = 5,376 stratified episodes")
    p.add_argument("--eval-envs", type=int, default=32)
    p.add_argument("--out", type=str, required=True)
    p.add_argument("--save-best", type=str, default="")
    p.add_argument("--candidates", nargs="+", required=True, help="name=path_or_soup_spec")
    args = p.parse_args()

    world = int(os.environ.get("WORLD_SIZE", "1"))
    rank = int(os.environ.get("RANK", "0"))
    local_rank = int(os.environ.get("LOCAL_RANK", "0"))
    if world > 1:
        torch.cuda.set_device(local_rank)
        dist.init_process_group(backend="nccl")
        device = torch.device(f"cuda:{local_rank}")
    else:
        device = torch.device("cuda" if torch.cuda.is_available() else "cpu")

    torch.set_float32_matmul_precision("high")
    results: dict[str, Any] = {"seed": args.seed, "eps_per_pair": args.eps_per_pair, "candidates": {}}
    best_name = ""
    best_wr = -1.0
    best_spec = ""

    model: E2Ev4CoopTransformer | None = None
    for item in args.candidates:
        name, spec = item.split("=", 1)
        sd, cfg_dict = _resolve_spec(spec)
        if model is None:
            model = E2Ev4CoopTransformer(E2Ev4CoopModelConfig(**cfg_dict)).to(device).eval()
        model.load_state_dict(sd, strict=True)
        res = eval_exact_21pairs(
            model=model,
            device=device,
            ascension=args.ascension,
            eps_per_pair=args.eps_per_pair,
            eval_envs=args.eval_envs,
            base_seed=args.seed,
            rank=rank,
            world=world,
        )
        res["spec"] = spec
        results["candidates"][name] = res
        if rank == 0:
            print(
                f"[SELECT] {name:16s} | WR={res['eval_wr']*100:6.2f}% ({res['eval_wins']}/{res['eval_eps']}) "
                f"fl={res['eval_floor']:5.2f} A2+={res['eval_act2']*100:4.1f}% A3={res['eval_act3']*100:4.1f}% "
                f"range=[{res['min_pair_wr']*100:4.1f}%, {res['max_pair_wr']*100:5.1f}%] ({res['eval_time_s']:.1f}s)",
                flush=True,
            )
        if res["eval_wr"] > best_wr:
            best_wr = res["eval_wr"]
            best_name = name
            best_spec = spec

    results["winner"] = best_name
    results["winner_wr"] = best_wr
    if rank == 0:
        out_p = Path(args.out)
        out_p.parent.mkdir(parents=True, exist_ok=True)
        out_p.write_text(json.dumps(results, indent=2), encoding="utf-8")
        print(f"\n=== WINNER: {best_name} ({best_wr*100:.2f}%) -> saved {out_p} ===", flush=True)
        win_res = results["candidates"][best_name]
        rows = sorted(zip(win_res["eval_pair_wr"], win_res["eval_pair_eps"], PAIR_NAMES, range(COOP_NUM_CHAR_PAIRS)))
        print("Per-pair breakdown (weakest -> strongest):")
        for wr, ep, pname, pid in rows:
            print(f"  [{pid:2d}] {pname:24s}: {wr*100:5.1f}% (n={ep})")
        if args.save_best:
            sd_best, cfg_best = _resolve_spec(best_spec)
            save_p = Path(args.save_best)
            save_p.parent.mkdir(parents=True, exist_ok=True)
            torch.save(
                {
                    "cfg": cfg_best,
                    "model": sd_best,
                    "meta": {
                        "winner": best_name,
                        "spec": best_spec,
                        "seed": args.seed,
                        "eps_per_pair": args.eps_per_pair,
                        "eval_wr": win_res["eval_wr"],
                        "eval_floor": win_res["eval_floor"],
                        "eval_pair_wr": win_res["eval_pair_wr"],
                    },
                },
                save_p,
            )
            print(f"Saved clean winning EMA checkpoint to {save_p}", flush=True)

    if world > 1 and dist.is_initialized():
        dist.destroy_process_group()


if __name__ == "__main__":
    main()
