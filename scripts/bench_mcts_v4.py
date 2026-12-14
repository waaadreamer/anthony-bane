#!/usr/bin/env python3
"""
Sharded 6-Character 1:1 Paired Benchmark & Tactical Blunder Auditor for MCTS v12.2.
Seed pairing:
  base_seed = seed_base + ALL_CHARS.index(char) * 10_000_000
  wave_seed = base_seed + w * 100003   (for w in [wave_start, wave_start + wave_count))
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path
from typing import Any

import numpy as np
import torch

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT / "python") not in sys.path:
    sys.path.insert(0, str(ROOT / "python"))

from sts2.eval.search_eval import SearchEvaluatorV3, SearchSpecV3

ALL_CHARS = ("defect", "ironclad", "silent", "regent", "necrobinder", "fool")


def build_spec(arm: str) -> SearchSpecV3:
    if arm == "0ply":
        return SearchSpecV3(name="0ply", trigger="none", n_worlds=0, sims_per_world=0)

    # Pure-public (Strict No-S/L, leaf_priv=0) base defaults
    kw: dict[str, Any] = dict(
        name=arm,
        trigger="sel",
        p_thresh=0.85,
        n_worlds=12,
        sims_per_world=16,
        ext_sims_per_world=24,
        boss_base_sims=24,
        boss_ext_sims=48,
        max_eot_depth=1,
        boss_max_eot_depth=0,
        leaf_value="v_win",
        leaf_priv=0,
        c_puct=1.0,
        fpu_reduction=0.03,
        prior_temp=1.25,
        gamma_turn=0.9995,
        select_mode=7,
        select_param=0.008,
        use_tt=1,
        use_lethal=0,
        use_loop_ff=1,
        hp_tb_band=0.008,
        hp_tb_margin=0.010,
        hp_tb_min_v=0.75,
        use_dom_prune=2,
        use_tree_reuse=1,
        use_auto_chain=1,
        early_stop_min_sims=8,
        relic_scale=1.0,
        use_zero_death=1,
        use_final_lethal=1,
    )

    if arm in ("v12_p0", "v11_live_p0"):
        # Certified v12.2 Live MOD Profile 0 Champion (768-pair: 92.84% Macro, ~4.8 ms/dec CPU INT8)
        return SearchSpecV3(**kw)
    if arm in ("v12_p0_base", "v11_live_p0_base"):
        # Profile 0 baseline without v12 tactical guards (controlled A/B base)
        kw.update(use_dom_prune=0)
        return SearchSpecV3(**kw)
    if arm in ("v12_fast", "v11_fast_mcts"):
        # Rapid 4w x 8->12 / Boss 12->20 iteration arm (~1-2 min on 32 GPUs)
        kw.update(n_worlds=4, sims_per_world=8, ext_sims_per_world=12, boss_base_sims=12, boss_ext_sims=20, early_stop_min_sims=4)
        return SearchSpecV3(**kw)
    if arm in ("v12_fast_base", "v11_fast_mcts_base"):
        kw.update(n_worlds=4, sims_per_world=8, ext_sims_per_world=12, boss_base_sims=12, boss_ext_sims=20, early_stop_min_sims=4, use_dom_prune=0)
        return SearchSpecV3(**kw)
    if arm == "mcts_8x16_pub":
        # Legacy MCTS 8x16 public baseline
        return SearchSpecV3(
            name="mcts_8x16_pub", trigger="sel", p_thresh=0.85,
            n_worlds=8, sims_per_world=16, leaf_priv=0,
            select_mode=5, select_param=0.008,
            hp_tb_band=0.008, hp_tb_margin=0.010, hp_tb_min_v=0.75,
        )

    # Generic token parser for custom ablations (e.g. mcts_w12_s16_e24_bb24_be48_es8_dom2_reuse_ac_zd_fl_eot1_beot0_sm7_pub)
    kw.update(
        n_worlds=8, sims_per_world=16, ext_sims_per_world=0,
        boss_base_sims=0, boss_ext_sims=0, max_eot_depth=0, boss_max_eot_depth=-1,
        use_dom_prune=0, use_tree_reuse=0, use_auto_chain=0, early_stop_min_sims=0,
        relic_scale=0.0, use_zero_death=0, use_final_lethal=0, select_mode=5,
    )
    for tok in arm.split("_"):
        if tok.startswith("w") and tok[1:].isdigit():
            kw["n_worlds"] = int(tok[1:])
        elif tok.startswith("s") and tok[1:].isdigit():
            kw["sims_per_world"] = int(tok[1:])
        elif tok.startswith("e") and tok[1:].isdigit():
            kw["ext_sims_per_world"] = int(tok[1:])
        elif tok.startswith("es") and tok[2:].isdigit():
            kw["early_stop_min_sims"] = int(tok[2:])
        elif tok.startswith("bb") and tok[2:].isdigit():
            kw["boss_base_sims"] = int(tok[2:])
        elif tok.startswith("be") and tok[2:].isdigit():
            kw["boss_ext_sims"] = int(tok[2:])
        elif tok.startswith("cp") and tok[2:].isdigit():
            kw["c_puct"] = int(tok[2:]) / 10.0
        elif tok.startswith("pt") and tok[2:].isdigit():
            kw["prior_temp"] = int(tok[2:]) / 100.0
        elif tok.startswith("dom") and tok[3:].isdigit():
            kw["use_dom_prune"] = int(tok[3:])
        elif tok == "dom":
            kw["use_dom_prune"] = 1
        elif tok == "reuse":
            kw["use_tree_reuse"] = 1
        elif tok == "ac":
            kw["use_auto_chain"] = 1
        elif tok == "zd":
            kw["use_zero_death"] = 1
        elif tok == "fl":
            kw["use_final_lethal"] = 1
        elif tok.startswith("eot") and tok[3:].isdigit():
            kw["max_eot_depth"] = int(tok[3:])
        elif tok.startswith("beot") and tok[4:].isdigit():
            kw["boss_max_eot_depth"] = int(tok[4:])
        elif tok == "sm7":
            kw["select_mode"] = 7
        elif tok.startswith("rel") and tok[3:].isdigit():
            kw["relic_scale"] = int(tok[3:]) / 100.0
        elif tok.startswith("p") and tok[1:].isdigit():
            kw["p_thresh"] = int(tok[1:]) / 100.0
        elif tok == "pub":
            kw["leaf_priv"] = 0
        elif tok == "all":
            kw["trigger"] = "all"
    return SearchSpecV3(**kw)


def main() -> None:
    p = argparse.ArgumentParser()
    p.add_argument(
        "--ckpt",
        type=str,
        default="/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/e2e_v41_stage8_v115_eval/fine_alpha/emb_soup_v41_s8final_a055.pt",
    )
    p.add_argument("--char", type=str, required=True, choices=ALL_CHARS)
    p.add_argument("--arm", type=str, required=True)
    p.add_argument("--n-envs", type=int, default=128)
    p.add_argument("--wave-start", type=int, default=0)
    p.add_argument("--wave-count", type=int, default=2)
    p.add_argument("--seed-base", type=int, default=12_100_001)
    p.add_argument("--out-json", type=str, required=True)
    p.add_argument("--audit-json", type=str, default="")
    args = p.parse_args()

    device = torch.device("cuda:0" if torch.cuda.is_available() else "cpu")
    ev = SearchEvaluatorV3(Path(args.ckpt), device=device, use_ema=True, use_bf16=True)

    c_idx = ALL_CHARS.index(args.char)
    base_seed = args.seed_base + c_idx * 10_000_000
    wave_seeds = [base_seed + w * 100003 for w in range(args.wave_start, args.wave_start + args.wave_count)]

    spec = build_spec(args.arm)
    r = ev.run_multi_seed(
        spec,
        seeds=wave_seeds,
        eps_per_seed=args.n_envs,
        n_envs=args.n_envs,
        ascension=10,
        character=args.char,
        audit_json_path=args.audit_json or None,
    )

    wons = np.asarray(r["episode_won"], dtype=np.int32)
    hps = np.asarray(r["episode_end_hp"], dtype=np.int32)
    floors = np.asarray(r["episode_floor"], dtype=np.int32)
    out = {
        "char": args.char,
        "arm": args.arm,
        "wave_start": args.wave_start,
        "wave_count": args.wave_count,
        "n_envs": args.n_envs,
        "wave_seeds": wave_seeds,
        "n": int(wons.size),
        "wins": int(wons.sum()),
        "wr": round(float(wons.mean() * 100.0), 4),
        "floor": round(float(floors.mean()), 3),
        "elapsed": round(float(r["elapsed_sec"]), 2),
        "combat_decisions": int(r["combat_decisions"]),
        "searched_decisions": int(r["searched_decisions"]),
        "flipped_decisions": int(r["flipped_decisions"]),
        "total_nn_evals": int(r["total_nn_evals"]),
        "search_nn_evals": int(r["search_nn_evals"]),
        "nn_evals_per_ep": round(float(r["total_nn_evals"]) / max(1, wons.size), 1),
        "nn_evals_per_cbt": round(float(r["total_nn_evals"]) / max(1, int(r["combat_decisions"])), 2),
        "tt_hits": int(r["tt_hits"]),
        "tt_lookups": int(r["tt_lookups"]),
        "hp_tiebreak_flips": int(r["hp_tiebreak_flips"]),
        "v4_stats": r.get("v4_stats", {}),
        "per_ep_won": wons.tolist(),
        "per_ep_hp": hps.tolist(),
        "per_ep_floor": floors.tolist(),
    }

    out_p = Path(args.out_json)
    out_p.parent.mkdir(parents=True, exist_ok=True)
    out_p.write_text(json.dumps(out, indent=2), encoding="utf-8")
    print(
        f"[{args.char} | {args.arm} | w={args.wave_start}+{args.wave_count}] "
        f"WR={out['wr']:.2f}% ({out['wins']}/{out['n']}) F={out['floor']:.2f} "
        f"NN/ep={out['nn_evals_per_ep']:.0f} NN/cbt={out['nn_evals_per_cbt']:.2f} "
        f"t={out['elapsed']:.1f}s v4={out['v4_stats']}",
        flush=True,
    )


if __name__ == "__main__":
    main()
