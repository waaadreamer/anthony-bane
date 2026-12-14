#!/usr/bin/env python3
"""Summarize 6-character paired Turn-Frontier vs 0-ply vs MCTS 8x16 benchmark JSONs."""
from __future__ import annotations

import argparse
import json
import math
from pathlib import Path

import numpy as np

ALL_CHARS = ("defect", "ironclad", "silent", "regent", "necrobinder", "fool")


def exact_mcnemar_p(b: int, c: int) -> float:
    n = b + c
    if n == 0:
        return 1.0
    k = min(b, c)
    log2n = n * math.log(2.0)
    s = sum(
        math.exp(math.lgamma(n + 1) - math.lgamma(i + 1) - math.lgamma(n - i + 1) - log2n)
        for i in range(k + 1)
    )
    return min(1.0, 2.0 * s)


def main() -> None:
    p = argparse.ArgumentParser()
    p.add_argument("--dir", type=str, required=True)
    p.add_argument("--arms", type=str, default="0ply,tf_k12_w2,mcts_8x16")
    args = p.parse_args()

    d = Path(args.dir)
    arms = [a.strip() for a in args.arms.split(",") if a.strip()]

    # Support either {char}.json (all arms) or {char}_{arm}.json (per-arm sharded across GPUs)
    data: dict[str, dict[str, dict]] = {}
    for ch in ALL_CHARS:
        data[ch] = {}
        fp = d / f"{ch}.json"
        if fp.exists():
            data[ch].update(json.loads(fp.read_text())["arms"])
        for arm in arms:
            fp2 = d / f"{ch}_{arm}.json"
            if fp2.exists():
                j = json.loads(fp2.read_text())["arms"]
                if arm in j:
                    data[ch][arm] = j[arm]

    for arm in arms:
        print(f"\n==================== {arm} ====================")
        all_w, all_hp, ref0_w, ref0_hp, refm_w, refm_hp = [], [], [], [], [], []
        tot_fl = 0.0
        tot_nn = 0
        tot_cbt = 0
        tot_t = 0.0
        n_ch = 0
        for ch in ALL_CHARS:
            if arm not in data[ch]:
                continue
            e = data[ch][arm]
            n_ch += 1
            w = np.asarray(e["per_ep_won"], dtype=np.int32)
            hp = np.asarray(e["per_ep_end_hp"], dtype=np.int32)
            all_w.append(w)
            all_hp.append(hp)
            tot_fl += e["floor"]
            tot_nn += e["total_nn_evals"]
            tot_cbt += e["combat_decisions"]
            tot_t += e["elapsed"]

            cmp_parts = []
            for ref, rw_list, rhp_list in (("0ply", ref0_w, ref0_hp), ("mcts_8x16", refm_w, refm_hp)):
                if ref != arm and ref in data[ch]:
                    rw = np.asarray(data[ch][ref]["per_ep_won"], dtype=np.int32)
                    rhp = np.asarray(data[ch][ref]["per_ep_end_hp"], dtype=np.int32)
                    rw_list.append(rw)
                    rhp_list.append(rhp)
                    plus = int(((w == 1) & (rw == 0)).sum())
                    minus = int(((w == 0) & (rw == 1)).sum())
                    bw = (w == 1) & (rw == 1)
                    dhp = float((hp[bw] - rhp[bw]).mean()) if bw.any() else 0.0
                    dwr = float((w.mean() - rw.mean()) * 100.0)
                    cmp_parts.append(f"vs {ref}: {dwr:+.2f}pp (+{plus:2d}/-{minus:2d}, p={exact_mcnemar_p(plus, minus):.4f}, dHP={dhp:+.2f})")
            cmp_s = (" | " + " | ".join(cmp_parts)) if cmp_parts else ""
            print(
                f"  {ch:11s}: WR={e['wr']:6.2f}% F={e['floor']:5.2f} NN/ep={e['nn_evals_per_ep']:7.1f} "
                f"({e['nn_evals_per_cbt']:5.2f}/cbt) t={e['elapsed']:5.1f}s{cmp_s}"
            )
            if "tf_stats" in e:
                st = e["tf_stats"]
                print(
                    f"               cache={st['cache_hits']} leth={st['imm_lethal']} pareto1={st['imm_pareto']} "
                    f"batch={st['batched_solves']} choice={st['choice_solves']} hptb={st['hp_tb_flips']} "
                    f"avg_leaves={st['avg_leaves_per_solve']}"
                )

        if n_ch > 0:
            cw = np.concatenate(all_w)
            chp = np.concatenate(all_hp)
            cmp_parts = []
            for ref, rw_list, rhp_list in (("0ply", ref0_w, ref0_hp), ("mcts_8x16", refm_w, refm_hp)):
                if len(rw_list) == n_ch:
                    rw = np.concatenate(rw_list)
                    rhp = np.concatenate(rhp_list)
                    plus = int(((cw == 1) & (rw == 0)).sum())
                    minus = int(((cw == 0) & (rw == 1)).sum())
                    bw = (cw == 1) & (rw == 1)
                    dhp = float((chp[bw] - rhp[bw]).mean()) if bw.any() else 0.0
                    dwr = float((cw.mean() - rw.mean()) * 100.0)
                    cmp_parts.append(f"vs {ref}: {dwr:+.3f}pp (+{plus}/-{minus}={plus-minus:+d}, p={exact_mcnemar_p(plus, minus):.4f}, dHP={dhp:+.2f})")
            cmp_s = (" | " + " | ".join(cmp_parts)) if cmp_parts else ""
            print(
                f"  {'6-CHAR ALL':11s}: WR={cw.mean()*100:6.2f}% F={tot_fl/n_ch:5.2f} NN/ep={tot_nn/cw.size:7.1f} "
                f"({tot_nn/max(1,tot_cbt):5.2f}/cbt) avg_t={tot_t/n_ch:5.1f}s{cmp_s}"
            )


if __name__ == "__main__":
    main()
