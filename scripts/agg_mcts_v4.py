#!/usr/bin/env python3
"""Merge sharded wave JSONs from bench_mcts_v4.py and report 1:1 paired stats vs 0ply & mcts_8x16."""
from __future__ import annotations

import argparse
import json
import math
from pathlib import Path
from typing import Any

import numpy as np

ALL_CHARS = ("defect", "ironclad", "silent", "regent", "necrobinder", "fool")
BASE_DIR = Path("/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/tf_bench_v33_256")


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


def load_base(char: str, arm: str) -> dict[str, Any]:
    p = BASE_DIR / f"{char}_{arm}.json"
    d = json.loads(p.read_text(encoding="utf-8"))
    return d["arms"][arm]


def merge_arm(out_dir: Path, char: str, arm: str, n_waves: int) -> dict[str, Any] | None:
    shards = []
    for w in range(n_waves):
        p = out_dir / f"{char}_{arm}_w{w}.json"
        if not p.exists():
            return None
        shards.append(json.loads(p.read_text(encoding="utf-8")))

    won = []
    hp = []
    fl = []
    cbt = 0
    srch = 0
    flip = 0
    nn = 0
    snn = 0
    elap = 0.0
    v4: dict[str, int] = {}
    for s in shards:
        won.extend(s["per_ep_won"])
        hp.extend(s["per_ep_hp"])
        fl.extend(s["per_ep_floor"])
        cbt += int(s["combat_decisions"])
        srch += int(s.get("searched_decisions", 0))
        flip += int(s.get("flipped_decisions", 0))
        nn += int(s["total_nn_evals"])
        snn += int(s.get("search_nn_evals", 0))
        elap = max(elap, float(s["elapsed"]))
        for k, val in (s.get("v4_stats") or {}).items():
            v4[k] = v4.get(k, 0) + int(val)

    w_arr = np.asarray(won, dtype=np.int32)
    h_arr = np.asarray(hp, dtype=np.int32)
    f_arr = np.asarray(fl, dtype=np.int32)
    return {
        "n": int(w_arr.size),
        "wins": int(w_arr.sum()),
        "wr": float(w_arr.mean() * 100.0),
        "floor": float(f_arr.mean()),
        "elapsed": elap,
        "combat_decisions": cbt,
        "searched_decisions": srch,
        "flipped_decisions": flip,
        "total_nn_evals": nn,
        "search_nn_evals": snn,
        "nn_evals_per_ep": nn / max(1, w_arr.size),
        "nn_evals_per_cbt": nn / max(1, cbt),
        "v4_stats": v4,
        "per_ep_won": won,
        "per_ep_hp": hp,
        "per_ep_floor": fl,
    }


def main() -> None:
    p = argparse.ArgumentParser()
    p.add_argument("--dir", type=str, required=True)
    p.add_argument("--arms", type=str, required=True)
    p.add_argument("--waves", type=int, default=2)
    args = p.parse_args()

    out_dir = Path(args.dir)
    arms = [a.strip() for a in args.arms.split(",") if a.strip()]

    for arm in arms:
        print(f"\n==================== {arm} ====================")
        tot_w = 0
        tot_n = 0
        tot_fl = 0.0
        tot_nn = 0
        tot_cbt = 0
        tot_srch = 0
        all_won_cur: list[int] = []
        all_hp_cur: list[int] = []
        all_won_0: list[int] = []
        all_hp_0: list[int] = []
        all_won_m: list[int] = []
        all_hp_m: list[int] = []
        tot_v4: dict[str, int] = {}

        missing = 0
        for ch in ALL_CHARS:
            cur = merge_arm(out_dir, ch, arm, args.waves)
            if cur is None:
                print(f"  {ch:12s}: [INCOMPLETE]")
                missing += 1
                continue
            b0 = load_base(ch, "0ply")
            bm = load_base(ch, "mcts_8x16")
            n = min(cur["n"], len(b0["per_ep_won"]), len(bm["per_ep_won"]))
            wc = np.asarray(cur["per_ep_won"][:n])
            hc = np.asarray(cur["per_ep_hp"][:n])
            w0 = np.asarray(b0["per_ep_won"][:n])
            h0 = np.asarray(b0["per_ep_end_hp"][:n])
            wm = np.asarray(bm["per_ep_won"][:n])
            hm = np.asarray(bm["per_ep_end_hp"][:n])

            r0 = int(((w0 == 0) & (wc == 1)).sum())
            l0 = int(((w0 == 1) & (wc == 0)).sum())
            rm = int(((wm == 0) & (wc == 1)).sum())
            lm = int(((wm == 1) & (wc == 0)).sum())
            cw0 = (w0 == 1) & (wc == 1)
            dhp0 = float((hc[cw0] - h0[cw0]).mean()) if cw0.any() else 0.0
            cwm = (wm == 1) & (wc == 1)
            dhpm = float((hc[cwm] - hm[cwm]).mean()) if cwm.any() else 0.0
            nn_ratio = cur["nn_evals_per_ep"] / max(1.0, bm["nn_evals_per_ep"])

            print(
                f"  {ch:12s}: WR={cur['wr']:6.2f}% | vs 0ply {cur['wr']-b0['wr']:+6.2f}pp (+{r0}/-{l0}) dHP={dhp0:+5.2f} "
                f"| vs 8x16 {cur['wr']-bm['wr']:+6.2f}pp (+{rm}/-{lm}) dHP={dhpm:+5.2f} "
                f"| NN/ep={cur['nn_evals_per_ep']:7.0f} ({nn_ratio*100:5.1f}% of 8x16) | t={cur['elapsed']:5.0f}s"
            )

            tot_w += cur["wins"]
            tot_n += cur["n"]
            tot_fl += cur["floor"] * cur["n"]
            tot_nn += cur["total_nn_evals"]
            tot_cbt += cur["combat_decisions"]
            tot_srch += cur["searched_decisions"]
            all_won_cur.extend(wc.tolist())
            all_hp_cur.extend(hc.tolist())
            all_won_0.extend(w0.tolist())
            all_hp_0.extend(h0.tolist())
            all_won_m.extend(wm.tolist())
            all_hp_m.extend(hm.tolist())
            for k, val in cur["v4_stats"].items():
                tot_v4[k] = tot_v4.get(k, 0) + val

        if missing == 0 and tot_n > 0:
            wc = np.asarray(all_won_cur)
            hc = np.asarray(all_hp_cur)
            w0 = np.asarray(all_won_0)
            h0 = np.asarray(all_hp_0)
            wm = np.asarray(all_won_m)
            hm = np.asarray(all_hp_m)
            r0, l0 = int(((w0 == 0) & (wc == 1)).sum()), int(((w0 == 1) & (wc == 0)).sum())
            rm, lm = int(((wm == 0) & (wc == 1)).sum()), int(((wm == 1) & (wc == 0)).sum())
            p0 = exact_mcnemar_p(r0, l0)
            pm = exact_mcnemar_p(rm, lm)
            cw0 = (w0 == 1) & (wc == 1)
            cwm = (wm == 1) & (wc == 1)
            dhp0 = float((hc[cw0] - h0[cw0]).mean()) if cw0.any() else 0.0
            dhpm = float((hc[cwm] - hm[cwm]).mean()) if cwm.any() else 0.0
            bm_nn_ep = sum(load_base(ch, "mcts_8x16")["total_nn_evals"] for ch in ALL_CHARS) / float(tot_n)
            cur_nn_ep = tot_nn / float(tot_n)

            print(
                f"  --> 6-CHAR ({tot_n} eps): WR={wc.mean()*100:.2f}% ({tot_w}/{tot_n}) F={tot_fl/tot_n:.2f}\n"
                f"      vs 0ply (89.84%):      {(wc.mean()-w0.mean())*100:+.3f}pp (+{r0}/-{l0} = {r0-l0:+d}, p={p0:.4f}) dHP={dhp0:+.2f}\n"
                f"      vs mcts_8x16 (90.95%): {(wc.mean()-wm.mean())*100:+.3f}pp (+{rm}/-{lm} = {rm-lm:+d}, p={pm:.4f}) dHP={dhpm:+.2f}\n"
                f"      NN/ep={cur_nn_ep:.0f} ({cur_nn_ep/bm_nn_ep*100:.1f}% of 8x16's {bm_nn_ep:.0f}) | NN/cbt={tot_nn/max(1,tot_cbt):.2f} | srch={tot_srch}\n"
                f"      v4_stats={tot_v4}"
            )


if __name__ == "__main__":
    main()
