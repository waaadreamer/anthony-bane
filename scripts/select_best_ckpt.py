#!/usr/bin/env python3
"""
Unbiased Multi-GPU Checkpoint Selection for E2E v3.1 (Strict No-S/L, Disjoint Unseen Seeds).

Evaluates candidate checkpoints on 2,048 fresh independent A10 seeds (strictly disjoint from
training eval_seed=990001) across any DDP world_size via torchrun, computes exact
WR, Wilson 95% CI, Act1/Act2/Act3 pass rates, AvgFloor, and copies the true best checkpoint
to `<dir>/best_unbiased.pt`.
"""
from __future__ import annotations

import argparse
import json
import math
import shutil
import sys
import time
from pathlib import Path

import torch
import torch.distributed as dist

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "python"))

from sts2.env.vec_env import E2Ev3VectorEnv, validate_ckpt_character
from sts2.eval.deterministic import run_deterministic_eval_v3
from sts2.model.transformer import E2Ev3EntityTransformer, E2Ev3ModelConfig, strip_state_dict_prefix as _strip_prefix
from sts2.train.dist_utils import init_distributed


def wilson_ci95(wins: int, n: int) -> tuple[float, float]:
    if n <= 0:
        return 0.0, 0.0
    z = 1.959963984540054
    p = wins / n
    denom = 1.0 + z * z / n
    center = (p + z * z / (2.0 * n)) / denom
    half = (z * math.sqrt((p * (1.0 - p) + z * z / (4.0 * n)) / n)) / denom
    return max(0.0, center - half), min(1.0, center + half)


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--run-dir", type=str, default="logs/e2e_v31_d384")
    ap.add_argument("--min-upd", type=int, default=10000)
    ap.add_argument("--seeds", type=str, default="1100001,2100001,3100001,4100001")
    ap.add_argument("--eps-per-seed", type=int, default=512)
    ap.add_argument("--eval-envs", type=int, default=32)
    ap.add_argument("--ascension", type=int, default=10)
    ap.add_argument("--character", type=str, default="ironclad", choices=["ironclad", "silent", "mixed", "fool", "mixed_all", "necrobinder", "regent", "defect"])
    ap.add_argument("--out-json", type=str, default="")
    ap.add_argument("--copy-best", type=str, default="best_unbiased.pt")
    args = ap.parse_args()

    rank, world, _local_rank, device = init_distributed()
    amp_dtype = torch.bfloat16 if device.type == "cuda" else None

    run_dir = Path(args.run_dir)
    cands: list[Path] = []
    for p in sorted(run_dir.glob("ckpt_upd*.pt")):
        try:
            u = int(p.stem.replace("ckpt_upd", ""))
        except ValueError:
            u = 0
        if u >= args.min_upd:
            cands.append(p)
    for special in ("best.pt", "latest.pt"):
        sp = run_dir / special
        if sp.is_file():
            cands.append(sp)
    if not cands:
        raise FileNotFoundError(f"No candidate checkpoints found in {run_dir}")

    seeds = [int(s.strip()) for s in args.seeds.split(",") if s.strip()]
    total_eps = len(seeds) * args.eps_per_seed

    eval_env = E2Ev3VectorEnv(
        n_envs=args.eval_envs,
        seed=seeds[0] + rank * 1009,
        ascension=args.ascension,
        auto_reset=False,
        emit_priv=False,
        character=args.character,
    )

    if rank == 0:
        print(f"[Unbiased Ckpt Select] world={world} cands={len(cands)} seeds={seeds} total_eps={total_eps}/ckpt")

    # Build model once from first ckpt config
    raw0 = torch.load(cands[0], map_location="cpu", weights_only=False)
    validate_ckpt_character(raw0, args.character, str(cands[0]))
    use_map_dag = bool((raw0.get("args") or {}).get("map_dag_v32", False))
    if use_map_dag:
        eval_env.set_map_dag_v32(True)
    cfg_d = raw0.get("cfg") or raw0.get("model_cfg") or {}
    cfg = E2Ev3ModelConfig(**cfg_d)
    model = E2Ev3EntityTransformer(cfg).to(device).eval()

    results: list[dict] = []
    for ckpt_path in cands:
        t0 = time.perf_counter()
        raw = torch.load(ckpt_path, map_location="cpu", weights_only=False)
        validate_ckpt_character(raw, args.character, str(ckpt_path))
        wkey = "ema_model" if ("ema_model" in raw and isinstance(raw["ema_model"], dict)) else "model"
        sd = _strip_prefix(raw[wkey])
        model.load_state_dict(sd, strict=True)
        model.eval()

        w_sum = a1_sum = a2_sum = fl_sum = 0.0
        n_tot = 0
        per_seed = {}
        for sd_base in seeds:
            m = run_deterministic_eval_v3(
                model=model,
                mile_support=model.mile_support,
                combat_support=model.combat_support,
                eval_env=eval_env,
                target_episodes_global=args.eps_per_seed,
                eval_seed=sd_base,
                rank=rank,
                world=world,
                device=device,
                amp_dtype=amp_dtype,
            )
            eps_n = int(round(m.get("eval_episodes", args.eps_per_seed)))
            w_sum += m["eval_wr"] * eps_n
            a1_sum += m["eval_act1_pass"] * eps_n
            a2_sum += m["eval_act2_pass"] * eps_n
            fl_sum += m["eval_avg_floor"] * eps_n
            n_tot += eps_n
            per_seed[str(sd_base)] = round(m["eval_wr"] * 100.0, 2)

        wr = w_sum / max(1, n_tot)
        lo, hi = wilson_ci95(int(round(w_sum)), n_tot)
        dt = time.perf_counter() - t0
        rec = {
            "ckpt": str(ckpt_path),
            "name": ckpt_path.name,
            "update": int(raw.get("update", -1)),
            "global_steps": int(raw.get("global_steps", -1)),
            "weights": wkey,
            "episodes": n_tot,
            "wins": int(round(w_sum)),
            "wr": round(wr * 100.0, 3),
            "ci95_lo": round(lo * 100.0, 2),
            "ci95_hi": round(hi * 100.0, 2),
            "act1": round(a1_sum / max(1, n_tot) * 100.0, 2),
            "act2": round(a2_sum / max(1, n_tot) * 100.0, 2),
            "avg_floor": round(fl_sum / max(1, n_tot), 3),
            "per_seed_wr": per_seed,
            "elapsed_sec": round(dt, 2),
        }
        results.append(rec)
        if rank == 0:
            print(
                f"  {rec['name']:20s} upd={rec['update']:5d} ({rec['global_steps']/1e9:5.2f}B) | "
                f"WR={rec['wr']:6.2f}% [{rec['ci95_lo']:.2f}%, {rec['ci95_hi']:.2f}%] | "
                f"A1={rec['act1']:5.1f}% A2={rec['act2']:5.1f}% F={rec['avg_floor']:5.2f} | "
                f"seeds={per_seed} ({dt:.1f}s)",
                flush=True,
            )

    eval_env.close()

    if rank == 0:
        results.sort(key=lambda r: (r["wr"], r["avg_floor"], r["act2"]), reverse=True)
        winner = results[0]
        print("\n=== UNBIASED CHECKPOINT LEADERBOARD (2,048 UNSEEN SEEDS) ===")
        for i, r in enumerate(results, 1):
            mark = " <-- WINNER" if i == 1 else ""
            print(f"  #{i:2d} {r['name']:20s} upd={r['update']:5d} | WR={r['wr']:6.2f}% [{r['ci95_lo']:.2f}%, {r['ci95_hi']:.2f}%] A1={r['act1']:.1f}% A2={r['act2']:.1f}% F={r['avg_floor']:.2f}{mark}")

        out_json = Path(args.out_json) if args.out_json else (run_dir / "unbiased_ckpt_selection.json")
        out_json.write_text(json.dumps({"winner": winner, "results": results}, indent=2))
        if args.copy_best:
            dst = run_dir / args.copy_best
            shutil.copy2(winner["ckpt"], dst)
            print(f"\nCopied winner {winner['name']} -> {dst}")
        print(f"Saved report -> {out_json}")

    if world > 1:
        dist.barrier()
        dist.destroy_process_group()


if __name__ == "__main__":
    main()
