#!/usr/bin/env python3
"""Aggregate 3,072-episode (512 x 6 chars) 1:1 paired certification across waves 0-1 (dev) & 2-3 (held-out)."""
from __future__ import annotations

import argparse
import json
import math
from pathlib import Path
from typing import Any

import numpy as np

ALL_CHARS = ("defect", "ironclad", "silent", "regent", "necrobinder", "fool")
DEV_BASE_DIR = Path("/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/tf_bench_v33_256")
CERT_DIR = Path("/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/cert_512")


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


def _load_shard(p: Path) -> dict[str, Any]:
    d = json.loads(p.read_text(encoding="utf-8"))
    if "per_ep_won" in d:
        return {
            "won": [int(x) for x in d["per_ep_won"]],
            "hp": [int(x) for x in d.get("per_ep_hp", d.get("per_ep_end_hp", []))],
            "floor": [int(x) for x in d["per_ep_floor"]],
            "nn": int(d["total_nn_evals"]),
            "cbt": int(d["combat_decisions"]),
            "srch": int(d.get("searched_decisions", 0)),
        }
    raise ValueError(f"Unrecognized shard format: {p}")


def load_dev_base(char: str, arm: str) -> dict[str, Any]:
    p = DEV_BASE_DIR / f"{char}_{arm}.json"
    d = json.loads(p.read_text(encoding="utf-8"))["arms"][arm]
    return {
        "won": [int(x) for x in d["per_ep_won"]],
        "hp": [int(x) for x in d["per_ep_end_hp"]],
        "floor": [float(x) for x in d["per_ep_floor"]] if "per_ep_floor" in d else [float(d.get("avg_floor", d.get("floor", 0.0)))] * len(d["per_ep_won"]),
        "nn": int(d["total_nn_evals"]),
        "cbt": int(d["combat_decisions"]),
        "srch": int(d.get("searched_decisions", 0)),
    }


def load_waves(char: str, dev_dir: Path | None, arm_name: str, cert_arm_name: str | None = None) -> dict[str, dict[str, Any] | None]:
    c_arm = cert_arm_name or arm_name
    out: dict[str, dict[str, Any] | None] = {"dev": None, "heldout": None, "all": None}

    # Dev waves 0-1
    if dev_dir is None:
        out["dev"] = load_dev_base(char, arm_name)
    else:
        w0 = dev_dir / f"{char}_{arm_name}_w0.json"
        w1 = dev_dir / f"{char}_{arm_name}_w1.json"
        w01 = dev_dir / f"{char}_{arm_name}_w01.json"
        if w01.exists():
            out["dev"] = _load_shard(w01)
        elif w0.exists() and w1.exists():
            s0, s1 = _load_shard(w0), _load_shard(w1)
            out["dev"] = {
                "won": s0["won"] + s1["won"],
                "hp": s0["hp"] + s1["hp"],
                "floor": s0["floor"] + s1["floor"],
                "nn": s0["nn"] + s1["nn"],
                "cbt": s0["cbt"] + s1["cbt"],
                "srch": s0["srch"] + s1["srch"],
            }

    # Held-out waves 2-3
    w23 = CERT_DIR / f"{char}_{c_arm}_w23.json"
    w2 = CERT_DIR / f"{char}_{c_arm}_w2.json"
    w3 = CERT_DIR / f"{char}_{c_arm}_w3.json"
    if w23.exists():
        out["heldout"] = _load_shard(w23)
    elif w2.exists() and w3.exists():
        s2, s3 = _load_shard(w2), _load_shard(w3)
        out["heldout"] = {
            "won": s2["won"] + s3["won"],
            "hp": s2["hp"] + s3["hp"],
            "floor": s2["floor"] + s3["floor"],
            "nn": s2["nn"] + s3["nn"],
            "cbt": s2["cbt"] + s3["cbt"],
            "srch": s2["srch"] + s3["srch"],
        }

    if out["dev"] is not None and out["heldout"] is not None:
        d0, d1 = out["dev"], out["heldout"]
        out["all"] = {
            "won": d0["won"] + d1["won"],
            "hp": d0["hp"] + d1["hp"],
            "floor": d0["floor"] + d1["floor"],
            "nn": d0["nn"] + d1["nn"],
            "cbt": d0["cbt"] + d1["cbt"],
            "srch": d0["srch"] + d1["srch"],
        }
    return out


def report_arm(label: str, data_by_char: dict[str, dict[str, dict[str, Any] | None]],
               b0_by_char: dict[str, dict[str, dict[str, Any] | None]],
               bm_by_char: dict[str, dict[str, dict[str, Any] | None]],
               split: str) -> None:
    print(f"\n==================== {label} [{split.upper()}] ====================")
    all_wc, all_hc, all_fc = [], [], []
    all_w0, all_h0 = [], []
    all_wm, all_hm = [], []
    tot_nn = 0
    tot_bm_nn = 0
    tot_cbt = 0
    missing = 0

    for ch in ALL_CHARS:
        cur = data_by_char[ch][split]
        b0 = b0_by_char[ch][split]
        bm = bm_by_char[ch][split]
        if cur is None or b0 is None or bm is None:
            print(f"  {ch:12s}: [INCOMPLETE]")
            missing += 1
            continue
        n = min(len(cur["won"]), len(b0["won"]), len(bm["won"]))
        wc = np.asarray(cur["won"][:n])
        hc = np.asarray(cur["hp"][:n])
        fc = np.asarray(cur["floor"][:n])
        w0 = np.asarray(b0["won"][:n])
        h0 = np.asarray(b0["hp"][:n])
        wm = np.asarray(bm["won"][:n])
        hm = np.asarray(bm["hp"][:n])

        r0, l0 = int(((w0 == 0) & (wc == 1)).sum()), int(((w0 == 1) & (wc == 0)).sum())
        rm, lm = int(((wm == 0) & (wc == 1)).sum()), int(((wm == 1) & (wc == 0)).sum())
        cw0 = (w0 == 1) & (wc == 1)
        cwm = (wm == 1) & (wc == 1)
        dhp0 = float((hc[cw0] - h0[cw0]).mean()) if cw0.any() else 0.0
        dhpm = float((hc[cwm] - hm[cwm]).mean()) if cwm.any() else 0.0
        nn_ep = cur["nn"] / max(1, n)
        bm_ep = bm["nn"] / max(1, n)

        print(
            f"  {ch:12s} (n={n:3d}): WR={wc.mean()*100:6.2f}% | "
            f"vs 0ply {(wc.mean()-w0.mean())*100:+6.2f}pp (+{r0:2d}/-{l0:2d}) dHP={dhp0:+5.2f} | "
            f"vs 8x16 {(wc.mean()-wm.mean())*100:+6.2f}pp (+{rm:2d}/-{lm:2d}) dHP={dhpm:+5.2f} | "
            f"NN/ep={nn_ep:7.0f} ({nn_ep/max(1.0,bm_ep)*100:5.1f}%)"
        )

        all_wc.extend(wc.tolist())
        all_hc.extend(hc.tolist())
        all_fc.extend(fc.tolist())
        all_w0.extend(w0.tolist())
        all_h0.extend(h0.tolist())
        all_wm.extend(wm.tolist())
        all_hm.extend(hm.tolist())
        tot_nn += cur["nn"]
        tot_bm_nn += bm["nn"]
        tot_cbt += cur["cbt"]

    if missing == 0 and all_wc:
        wc, hc, fc = np.asarray(all_wc), np.asarray(all_hc), np.asarray(all_fc)
        w0, h0 = np.asarray(all_w0), np.asarray(all_h0)
        wm, hm = np.asarray(all_wm), np.asarray(all_hm)
        n = wc.size
        r0, l0 = int(((w0 == 0) & (wc == 1)).sum()), int(((w0 == 1) & (wc == 0)).sum())
        rm, lm = int(((wm == 0) & (wc == 1)).sum()), int(((wm == 1) & (wc == 0)).sum())
        p0, pm = exact_mcnemar_p(r0, l0), exact_mcnemar_p(rm, lm)
        cw0, cwm = (w0 == 1) & (wc == 1), (wm == 1) & (wc == 1)
        dhp0 = float((hc[cw0] - h0[cw0]).mean()) if cw0.any() else 0.0
        dhpm = float((hc[cwm] - hm[cwm]).mean()) if cwm.any() else 0.0
        print(
            f"  --> 6-CHAR ({n} eps): WR={wc.mean()*100:.2f}% ({int(wc.sum())}/{n}) F={fc.mean():.2f}\n"
            f"      vs 0ply ({w0.mean()*100:.2f}%):      {(wc.mean()-w0.mean())*100:+.3f}pp (+{r0}/-{l0} = {r0-l0:+d}, p={p0:.4f}) dHP={dhp0:+.2f}\n"
            f"      vs mcts_8x16 ({wm.mean()*100:.2f}%): {(wc.mean()-wm.mean())*100:+.3f}pp (+{rm}/-{lm} = {rm-lm:+d}, p={pm:.4f}) dHP={dhpm:+.2f}\n"
            f"      NN/ep={tot_nn/n:.0f} ({tot_nn/max(1,tot_bm_nn)*100:.1f}% of 8x16's {tot_bm_nn/n:.0f}) | NN/cbt={tot_nn/max(1,tot_cbt):.2f}"
        )


def main() -> None:
    p = argparse.ArgumentParser()
    p.add_argument("--splits", type=str, default="dev,heldout,all")
    args = p.parse_args()
    splits = [s.strip() for s in args.splits.split(",") if s.strip()]

    b0 = {ch: load_waves(ch, None, "0ply") for ch in ALL_CHARS}
    bm = {ch: load_waves(ch, None, "mcts_8x16") for ch in ALL_CHARS}

    arms = [
        ("mcts_8x16", bm),
        ("mcts_8x16_pub", {
            ch: load_waves(ch, Path("/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/mcts_8x16_pub_ctrl"), "mcts_8x16_pub")
            for ch in ALL_CHARS
        }),
        ("v10_fast_8x16_eot1_pub", {
            ch: load_waves(ch, Path("/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/mcts_v10_r7_256"), "v10_fast_8x16_eot1_pub")
            for ch in ALL_CHARS
        }),
        ("v11_sm7_hybrid_12w_pub", {
            ch: load_waves(ch, Path("/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/mcts_v11_r9_256"), "v11_sm7_hybrid_12w_pub")
            for ch in ALL_CHARS
        }),
        ("v9_ultra_12x16e32_b32e64_pub", {
            ch: load_waves(ch, Path("/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/mcts_v9_r6_256"), "v9_ultra_12x16e32_b32e64_pub")
            for ch in ALL_CHARS
        }),
        ("v11_ultra_hybrid_12w_pub", {
            ch: load_waves(ch, Path("/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/mcts_v11_r9_256"), "v11_ultra_hybrid_12w_pub")
            for ch in ALL_CHARS
        }),
        ("v12_fast_hybrid_8x16_sm7_pub", {
            ch: load_waves(ch, Path("/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/mcts_v12_fast_hybrid"), "v12_fast_hybrid_8x16_sm7_pub")
            for ch in ALL_CHARS
        }),
        ("v10_hybrid_16x16_eot1_beot0_pub", {
            ch: load_waves(ch, Path("/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/mcts_v10_r8_256"), "v10_hybrid_16x16_eot1_beot0_pub")
            for ch in ALL_CHARS
        }),
        ("v13_sweetspot_12w_b16e32_sm5_pub", {
            ch: load_waves(ch, Path("/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/mcts_v13_sweetspot"), "v13_sweetspot_12w_b16e32_sm5_pub")
            for ch in ALL_CHARS
        }),
    ]

    for label, data in arms:
        for sp in splits:
            if any(data[ch][sp] is not None for ch in ALL_CHARS):
                report_arm(label, data, b0, bm, sp)


if __name__ == "__main__":
    main()
