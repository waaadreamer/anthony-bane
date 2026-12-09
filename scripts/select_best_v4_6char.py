#!/usr/bin/env python3
"""
Multi-Node 32-GPU Two-Stage Unbiased 6-Character Checkpoint Selector for STS2 E2E v4.0.

Evaluates top candidate checkpoints across all 6 characters in parallel (`rank % 6`) on
100% unseen, disjoint fresh seeds (zero train/val overlap, strict 0-ply No-S/L):
  - Round 1 (Screening): `--screen-eps-per-char` (default 1,024 eps/char = 6,144 total eps)
    on fresh seed base `--screen-seed` (default 1,100,001).
  - Round 2 (Final Certification): `--cert-eps-per-char` (default 4,096 eps/char = 24,576 total eps)
    on NEW fresh seed base `--cert-seed` (default 2,100,001) for Top-K finalists!
  - Writes `unbiased_selection_6char.json` + atomically copies the unbiased winner to
    `<log-dir>/best_unbiased.pt`.
"""
from __future__ import annotations

import argparse
import json
import math
import os
import shutil
import sys
import time
from pathlib import Path
from typing import Any

import torch
import torch.distributed as dist

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT / "python") not in sys.path:
    sys.path.insert(0, str(ROOT / "python"))

from sts2.env.vec_env import E2Ev3VectorEnv
from sts2.eval.deterministic import run_deterministic_eval_v3
from sts2.model.transformer import E2Ev3EntityTransformer, E2Ev3ModelConfig, strip_state_dict_prefix
from sts2.train.dist_utils import init_distributed

ALL_CHARS = ("defect", "ironclad", "silent", "regent", "necrobinder", "fool")


def wilson_ci(wins: int, n: int, z: float = 1.959963984540054) -> tuple[float, float]:
    if n <= 0:
        return (0.0, 0.0)
    p = wins / float(n)
    denom = 1.0 + z * z / n
    center = (p + z * z / (2.0 * n)) / denom
    half = (z * math.sqrt((p * (1.0 - p) + z * z / (4.0 * n)) / n)) / denom
    return (max(0.0, center - half), min(1.0, center + half))


def discover_candidates(log_dir: Path, max_tail_ckpts: int) -> list[Path]:
    cands: list[Path] = []
    seen_upd: set[int] = set()

    def _maybe_add(p: Path) -> None:
        if not p.is_file():
            return
        try:
            meta = torch.load(p, map_location="cpu", weights_only=False)
            upd = int(meta.get("update", -1))
            if upd >= 0 and upd in seen_upd:
                return
            if upd >= 0:
                seen_upd.add(upd)
            cands.append(p)
        except Exception as exc:
            print(f"[WARN] Skipping unreadable checkpoint {p}: {exc}", flush=True)

    _maybe_add(log_dir / "best.pt")
    _maybe_add(log_dir / "latest.pt")
    tail = sorted(log_dir.glob("ckpt_upd*.pt"))[-max_tail_ckpts:]
    for p in reversed(tail):
        _maybe_add(p)
    return cands


def eval_ckpt_6char(
    ckpt_path: Path,
    eval_env: E2Ev3VectorEnv,
    my_char: str,
    rank: int,
    world: int,
    device: torch.device,
    eps_per_char: int,
    seed_base: int,
    use_bf16: bool,
    use_compile: bool,
    compiled_cache: dict[str, Any],
) -> dict[str, Any]:
    raw = torch.load(ckpt_path, map_location="cpu", weights_only=False)
    cfg_d = dict(raw.get("cfg") or raw.get("model_cfg") or {})
    cfg = E2Ev3ModelConfig(**cfg_d)
    wkey = "ema_model" if ("ema_model" in raw and isinstance(raw["ema_model"], dict)) else "model"
    sd = strip_state_dict_prefix(raw[wkey])

    if "model" not in compiled_cache:
        m = E2Ev3EntityTransformer(cfg).to(device).eval()
        m.load_state_dict(sd, strict=True)
        m_fwd = torch.compile(m) if (use_compile and device.type == "cuda") else m
        compiled_cache["model"] = m
        compiled_cache["fwd"] = m_fwd
    else:
        m = compiled_cache["model"]
        m.load_state_dict(sd, strict=True)
        m_fwd = compiled_cache["fwd"]

    amp_dtype = torch.bfloat16 if (use_bf16 and device.type == "cuda") else None
    c_idx = ALL_CHARS.index(my_char)
    ranks_for_my_char = [r for r in range(world) if ALL_CHARS[r % len(ALL_CHARS)] == my_char]
    pos_in_char = ranks_for_my_char.index(rank)
    n_char_ranks = len(ranks_for_my_char)
    base_eps = eps_per_char // n_char_ranks
    rem_eps = eps_per_char % n_char_ranks
    my_eps = base_eps + (1 if pos_in_char < rem_eps else 0)
    my_seed = seed_base + c_idx * 10_000_000 + pos_in_char * 100_000

    t0 = time.perf_counter()
    res = run_deterministic_eval_v3(
        model=m_fwd,
        mile_support=m.mile_support,
        combat_support=m.combat_support,
        eval_env=eval_env,
        target_episodes_global=my_eps,
        eval_seed=my_seed,
        rank=0,
        world=1,
        device=device,
        amp_dtype=amp_dtype,
    )
    pack = torch.zeros((len(ALL_CHARS), 6), dtype=torch.float64, device=device)
    en = float(res.get("eval_episodes", my_eps))
    pack[c_idx, 0] = float(res["eval_wr"]) * en
    pack[c_idx, 1] = float(res["eval_avg_floor"]) * en
    pack[c_idx, 2] = float(res["eval_act1_pass"]) * en
    pack[c_idx, 3] = float(res.get("eval_act2_pass", 0.0)) * en
    pack[c_idx, 4] = float(res.get("eval_act3_pass", 0.0)) * en
    pack[c_idx, 5] = en
    if world > 1:
        dist.all_reduce(pack, op=dist.ReduceOp.SUM)
    pack_cpu = pack.cpu().tolist()
    dt = time.perf_counter() - t0

    per_char: dict[str, Any] = {}
    wrs, fls = [], []
    tot_wins, tot_eps = 0, 0
    for i, ch in enumerate(ALL_CHARS):
        cnt = int(round(pack_cpu[i][5]))
        wins = int(round(pack_cpu[i][0]))
        wr = wins / float(max(1, cnt))
        lo, hi = wilson_ci(wins, cnt)
        fl = pack_cpu[i][1] / float(max(1, cnt))
        a1 = pack_cpu[i][2] / float(max(1, cnt))
        a2 = pack_cpu[i][3] / float(max(1, cnt))
        wrs.append(wr)
        fls.append(fl)
        tot_wins += wins
        tot_eps += cnt
        per_char[ch] = {
            "wins": wins,
            "eps": cnt,
            "wr": round(wr, 5),
            "ci95": [round(lo, 5), round(hi, 5)],
            "floor": round(fl, 3),
            "a1": round(a1, 4),
            "a2": round(a2, 4),
        }
    mean_wr = sum(wrs) / float(len(ALL_CHARS))
    lo_all, hi_all = wilson_ci(tot_wins, tot_eps)
    return {
        "ckpt": str(ckpt_path),
        "name": ckpt_path.name,
        "update": int(raw.get("update", -1)),
        "global_steps": int(raw.get("global_steps", 0)),
        "weight_key": wkey,
        "mean_wr": round(mean_wr, 5),
        "ci95_pooled": [round(lo_all, 5), round(hi_all, 5)],
        "mean_floor": round(sum(fls) / float(len(ALL_CHARS)), 3),
        "total_eps": tot_eps,
        "sec": round(dt, 1),
        "per_char": per_char,
    }


def main() -> None:
    p = argparse.ArgumentParser(description="32-GPU Unbiased 6-Character Checkpoint Selector for v4.0")
    p.add_argument("--log-dir", type=str, required=True)
    p.add_argument("--ckpts", type=str, default="", help="Optional comma-separated explicit checkpoint paths")
    p.add_argument("--no-copy", action="store_true", help="Report unbiased results only without writing best_unbiased.pt")
    p.add_argument("--max-tail-ckpts", type=int, default=4)
    p.add_argument("--screen-eps-per-char", type=int, default=1024)
    p.add_argument("--cert-eps-per-char", type=int, default=4096)
    p.add_argument("--top-k", type=int, default=2)
    p.add_argument("--screen-seed", type=int, default=1_100_001)
    p.add_argument("--cert-seed", type=int, default=2_100_001)
    p.add_argument("--eval-envs", type=int, default=64)
    p.add_argument("--ascension", type=int, default=10)
    p.add_argument("--map-dag-v32", action="store_true", default=True)
    p.add_argument("--allow-cross-class", action="store_true", default=True)
    p.add_argument("--bf16", action="store_true", default=True)
    p.add_argument("--compile", action="store_true", default=True)
    args = p.parse_args()

    rank, world, local_rank, device = init_distributed()
    log_dir = Path(args.log_dir)
    my_char = ALL_CHARS[rank % len(ALL_CHARS)]

    if rank == 0:
        if args.ckpts.strip():
            cands = [Path(s.strip()) for s in args.ckpts.split(",") if s.strip() and Path(s.strip()).is_file()]
        else:
            cands = discover_candidates(log_dir, args.max_tail_ckpts)
        cand_strs = [str(c) for c in cands]
        print(f"[v4 Unbiased Select] Found {len(cand_strs)} unique candidates in {log_dir}: {[Path(s).name for s in cand_strs]}", flush=True)
    else:
        cand_strs = []

    if world > 1:
        obj = [cand_strs]
        dist.broadcast_object_list(obj, src=0)
        cand_strs = obj[0]
    cands = [Path(s) for s in cand_strs]
    assert len(cands) > 0, f"No checkpoints found in {log_dir}"

    eval_env = E2Ev3VectorEnv(
        n_envs=args.eval_envs,
        seed=args.screen_seed + rank * 7919,
        ascension=args.ascension,
        character=my_char,
        emit_priv=False,
    )
    eval_env.set_map_dag_v32(bool(args.map_dag_v32))
    eval_env.set_allow_cross_class(bool(args.allow_cross_class))

    cache: dict[str, Any] = {}
    screen_results: list[dict[str, Any]] = []
    for cpath in cands:
        res = eval_ckpt_6char(
            cpath, eval_env, my_char, rank, world, device,
            eps_per_char=args.screen_eps_per_char,
            seed_base=args.screen_seed,
            use_bf16=args.bf16,
            use_compile=args.compile,
            compiled_cache=cache,
        )
        screen_results.append(res)
        if rank == 0:
            p_str = " ".join(f"{ch[:3]}={res['per_char'][ch]['wr']*100:.1f}%" for ch in ALL_CHARS)
            print(
                f"[Screen {args.screen_eps_per_char}x6] {res['name']} (upd={res['update']}, {res['global_steps']/1e6:.1f}M): "
                f"meanWR={res['mean_wr']*100:.2f}% F={res['mean_floor']:.2f} ({res['sec']:.1f}s) | {p_str}",
                flush=True,
            )

    screen_sorted = sorted(screen_results, key=lambda r: (r["mean_wr"], r["mean_floor"]), reverse=True)
    finalists = [Path(r["ckpt"]) for r in screen_sorted[: max(1, min(args.top_k, len(screen_sorted)))]]

    cert_results: list[dict[str, Any]] = []
    for cpath in finalists:
        res = eval_ckpt_6char(
            cpath, eval_env, my_char, rank, world, device,
            eps_per_char=args.cert_eps_per_char,
            seed_base=args.cert_seed,
            use_bf16=args.bf16,
            use_compile=args.compile,
            compiled_cache=cache,
        )
        cert_results.append(res)
        if rank == 0:
            p_str = " ".join(
                f"{ch[:3]}={res['per_char'][ch]['wr']*100:.2f}%[{res['per_char'][ch]['ci95'][0]*100:.1f},{res['per_char'][ch]['ci95'][1]*100:.1f}]"
                for ch in ALL_CHARS
            )
            print(
                f"[CERT {args.cert_eps_per_char}x6] {res['name']} (upd={res['update']}, {res['global_steps']/1e6:.1f}M): "
                f"meanWR={res['mean_wr']*100:.2f}% F={res['mean_floor']:.2f} ({res['sec']:.1f}s) | {p_str}",
                flush=True,
            )

    if rank == 0:
        cert_sorted = sorted(cert_results, key=lambda r: (r["mean_wr"], r["mean_floor"]), reverse=True)
        winner = cert_sorted[0]
        if not args.no_copy:
            dst = log_dir / "best_unbiased.pt"
            tmp = log_dir / "best_unbiased.pt.tmp"
            shutil.copy2(winner["ckpt"], tmp)
            os.replace(tmp, dst)
            print(
                f"[WINNER] Copied {winner['name']} (upd={winner['update']}, meanWR={winner['mean_wr']*100:.2f}%) -> {dst}",
                flush=True,
            )
        else:
            print(
                f"[BEST] {winner['name']} (upd={winner['update']}, meanWR={winner['mean_wr']*100:.2f}%, F={winner['mean_floor']:.2f})",
                flush=True,
            )
        report = {
            "winner": winner,
            "cert_results": cert_sorted,
            "screen_results": screen_sorted,
            "args": vars(args),
        }
        with (log_dir / "unbiased_selection_6char.json").open("w") as f:
            json.dump(report, f, indent=2)

    eval_env.close()
    if dist.is_initialized():
        dist.destroy_process_group()


if __name__ == "__main__":
    main()
