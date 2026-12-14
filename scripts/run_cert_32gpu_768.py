#!/usr/bin/env python3
"""
Balanced 32x RTX 5090 Large-Sample 1:1 Paired Profile-0 Certification Runner.
Default: 128 runs/char x 6 chars = 768 paired runs/arm (1,536 total runs).
  - silent, defect: 4 GPUs/arm x (n_envs=32, w=0..3) = 128 runs/char
  - regent, necrobinder, fool, ironclad: 2 GPUs/arm x (n_envs=64, w=0..1) = 128 runs/char
All 32 GPUs (a00, a01, a02, a15 x 8) run 1 shard each in parallel (~14-18 min wall-clock).
"""
from __future__ import annotations

import argparse
import json
import math
import os
import subprocess
import time
from pathlib import Path

CHARS = ("defect", "ironclad", "silent", "regent", "necrobinder", "fool")
KUBE = "/mnt/vepfs/base/infra/.kube/aliconfig"
REPO = "/mnt/vepfs/base2/wangzeyuan/sts2_sim/anthony-bane-v4"
PY = "/home/wangzeyuan/miniconda3/envs/embodied/bin/python"

# 16 GPUs/arm balanced shard layout -> 128 runs/char (scale=1) or 256 runs/char (scale=2 via wave_count=2)
# (char, n_shards, n_envs)
LAYOUT = [
    ("silent",      4, 32),
    ("defect",      4, 32),
    ("regent",      2, 64),
    ("necrobinder", 2, 64),
    ("fool",        2, 64),
    ("ironclad",    2, 64),
]

ARM_SLOTS = [
    [(p, g) for p in ("a00", "a01") for g in range(8)],  # 16 GPUs for test arm
    [(p, g) for p in ("a02", "a15") for g in range(8)],  # 16 GPUs for base arm
]


def mcnemar_exact_p(pw: int, pl: int) -> float:
    """Exact two-sided binomial (McNemar) p-value for discordant counts (pw, pl)."""
    n = pw + pl
    if n == 0:
        return 1.0
    k = min(pw, pl)
    # P(X <= k) under Bin(n, 0.5)
    cdf = sum(math.comb(n, i) for i in range(k + 1)) * (0.5 ** n)
    return min(1.0, 2.0 * cdf)


def launch_shard(
    pod: str, gpu: int, ch: str, arm: str, n_envs: int, ws: int, wc: int, out_dir: Path
) -> subprocess.Popen:
    out_j = out_dir / f"{arm}_{ch}_w{ws}.json"
    aud_j = out_dir / f"{arm}_{ch}_w{ws}_audit.json"
    log_f = out_dir / f"{arm}_{ch}_w{ws}.log"
    for fp in (out_j, aud_j):
        if fp.exists():
            fp.unlink()
    cmd = [
        "kubectl", "exec", f"wangzeyuan-rw20k-{pod}-2611011840-master-0", "--",
        "bash", "-c",
        f"cd {REPO} && PYTHONDONTWRITEBYTECODE=1 CUDA_VISIBLE_DEVICES={gpu} "
        f"{PY} scripts/bench_mcts_v4.py "
        f"--char {ch} --arm {arm} --n-envs {n_envs} --wave-start {ws} --wave-count {wc} "
        f"--out-json {out_j} --audit-json {aud_j} > {log_f} 2>&1",
    ]
    env = os.environ.copy()
    env["KUBECONFIG"] = KUBE
    return subprocess.Popen(cmd, env=env)


def load_arm(out_dir: Path, arm: str, wave_count: int):
    res = {}
    aud = {}
    for ch, n_shards, _ in LAYOUT:
        wons, hps, floors = [], [], []
        c_decs = s_decs = tot_nn = 0
        max_el = 0.0
        merged_aud = {"total_combat_decs": 0, "total_searched_decs": 0, "categories": {}}
        for s in range(n_shards):
            ws = s * wave_count
            r = json.loads((out_dir / f"{arm}_{ch}_w{ws}.json").read_text())
            a = json.loads((out_dir / f"{arm}_{ch}_w{ws}_audit.json").read_text())
            wons.extend(r["per_ep_won"])
            hps.extend(r["per_ep_hp"])
            floors.extend(r["per_ep_floor"])
            c_decs += r["combat_decisions"]
            s_decs += r["searched_decisions"]
            tot_nn += r["total_nn_evals"]
            max_el = max(max_el, r["elapsed"])
            merged_aud["total_combat_decs"] += a["total_combat_decs"]
            merged_aud["total_searched_decs"] += a["total_searched_decs"]
            for k, v in a["categories"].items():
                mc = merged_aud["categories"].setdefault(k, {"total": 0, "greedy": 0, "searched": 0, "examples": []})
                mc["total"] += v["total"]
                mc["greedy"] += v["greedy"]
                mc["searched"] += v["searched"]
                for ex in v["examples"]:
                    if len(mc["examples"]) < 4:
                        mc["examples"].append(ex)
        n = len(wons)
        res[ch] = {
            "n": n,
            "wins": sum(wons),
            "wr": 100.0 * sum(wons) / max(1, n),
            "floor": sum(floors) / max(1, n),
            "nn_evals_per_cbt": tot_nn / max(1, c_decs),
            "elapsed": max_el,
            "per_ep_won": wons,
            "per_ep_hp": hps,
            "per_ep_floor": floors,
        }
        aud[ch] = merged_aud
    return res, aud


def agg_audit(aud_by_char: dict):
    tot_decs = sum(a["total_combat_decs"] for a in aud_by_char.values())
    tot_srch = sum(a["total_searched_decs"] for a in aud_by_char.values())
    cats: dict[str, dict] = {}
    for ch in CHARS:
        for k, v in aud_by_char[ch]["categories"].items():
            if k not in cats:
                cats[k] = {"total": 0, "greedy": 0, "searched": 0, "by_char": {c: 0 for c in CHARS}, "examples": []}
            cats[k]["total"] += v["total"]
            cats[k]["greedy"] += v["greedy"]
            cats[k]["searched"] += v["searched"]
            cats[k]["by_char"][ch] += v["total"]
            for ex in v["examples"]:
                if len(cats[k]["examples"]) < 4:
                    cats[k]["examples"].append(ex)
    return tot_decs, tot_srch, cats


def floor_bucket(fl: int) -> str:
    if fl <= 17:
        return "Act1(1-17)"
    if fl <= 33:
        return "Act2(18-33)"
    if fl <= 45:
        return "Act3(34-45)"
    return "Boss(46+)"


def analyze(out_dir: Path, arm: str, base_arm: str, wave_count: int, wall: float = 0.0, max_examples: int = 1):
    test_res, test_aud = load_arm(out_dir, arm, wave_count)
    base_res, base_aud = load_arm(out_dir, base_arm, wave_count)
    t_decs, t_srch, t_cats = agg_audit(test_aud)
    b_decs, b_srch, b_cats = agg_audit(base_aud)

    tot_n = sum(test_res[c]["n"] for c in CHARS)
    print(f"\n================ 32-GPU PROFILE-0 CERT ({tot_n} runs/arm, wall={wall:.1f}s) ================")
    print(
        f"{'Char':12s} | {'N':>4s} | {'Base WR':>8s} | {'Test WR':>8s} | {'Delta':>7s} | "
        f"{'+W/-L':>8s} | {'p(McN)':>6s} | {'NN/cbt B->T':>13s} | {'Time(s)':>7s}"
    )
    print("-" * 98)
    b_wrs, t_wrs = [], []
    tot_pw = tot_pl = 0
    lost_buckets = {"Act1(1-17)": 0, "Act2(18-33)": 0, "Act3(34-45)": 0, "Boss(46+)": 0}
    won_buckets = {"Act1(1-17)": 0, "Act2(18-33)": 0, "Act3(34-45)": 0, "Boss(46+)": 0}
    for ch in CHARS:
        br, tr = base_res[ch], test_res[ch]
        b_wrs.append(br["wr"])
        t_wrs.append(tr["wr"])
        bw, tw = br["per_ep_won"], tr["per_ep_won"]
        bf, tf = br["per_ep_floor"], tr["per_ep_floor"]
        pw = sum(1 for a, b in zip(bw, tw) if a == 0 and b == 1)
        pl = sum(1 for a, b in zip(bw, tw) if a == 1 and b == 0)
        for a, b, f0, f1 in zip(bw, tw, bf, tf):
            if a == 1 and b == 0:
                lost_buckets[floor_bucket(f1)] += 1
            elif a == 0 and b == 1:
                won_buckets[floor_bucket(f0)] += 1
        tot_pw += pw
        tot_pl += pl
        pv = mcnemar_exact_p(pw, pl)
        print(
            f"{ch:12s} | {tr['n']:4d} | {br['wr']:7.2f}% | {tr['wr']:7.2f}% | {tr['wr']-br['wr']:+6.2f}% | "
            f"+{pw:2d}/-{pl:<3d} | {pv:6.3f} | {br['nn_evals_per_cbt']:5.1f} -> {tr['nn_evals_per_cbt']:5.1f} | {tr['elapsed']:6.1f}s"
        )

    mb = sum(b_wrs) / 6.0
    mt = sum(t_wrs) / 6.0
    diff = mt - mb
    # Paired SE for mean difference of binary outcomes
    p_diff = (tot_pw - tot_pl) / tot_n
    var_d = ((tot_pw + tot_pl) / tot_n) - p_diff * p_diff
    se_pct = 100.0 * math.sqrt(max(0.0, var_d) / tot_n)
    ci_lo, ci_hi = diff - 1.96 * se_pct, diff + 1.96 * se_pct
    tot_p = mcnemar_exact_p(tot_pw, tot_pl)
    print("-" * 98)
    print(
        f"{'MACRO AVG':12s} | {tot_n:4d} | {mb:7.2f}% | {mt:7.2f}% | {diff:+6.2f}% | "
        f"+{tot_pw:2d}/-{tot_pl:<3d} | {tot_p:6.3f} | 95%CI=[{ci_lo:+.2f}%, {ci_hi:+.2f}%] (SE={se_pct:.2f}%)"
    )
    print(f"Discordant death-floor breakdown:")
    print(f"  +W (Base died -> Test won)  by Base death floor: {won_buckets}")
    print(f"  -L (Base won  -> Test died) by Test death floor: {lost_buckets}")
    print(f"Combat decisions: Base={b_decs} (srch={100.0*b_srch/max(1,b_decs):.1f}%) | Test={t_decs} (srch={100.0*t_srch/max(1,t_decs):.1f}%)")

    all_keys = sorted(set(b_cats.keys()) | set(t_cats.keys()))
    print(f"\n{'Blunder Category':36s} | {'Base':>6s} | {'Test':>6s} | {'Chg%':>7s} | {'(G / S)':>11s} | {'De  IC  Si  Re  Ne  Fo'}")
    print("-" * 106)
    for k in all_keys:
        bt = b_cats.get(k, {}).get("total", 0)
        tv = t_cats.get(k, {"total": 0, "greedy": 0, "searched": 0, "by_char": {c: 0 for c in CHARS}, "examples": []})
        bc = tv["by_char"]
        chg = f"{100.0*(tv['total']-bt)/bt:+6.1f}%" if bt > 0 else "   n/a "
        print(
            f"{k:36s} | {bt:6d} | {tv['total']:6d} | {chg} | ({tv['greedy']:4d}/{tv['searched']:4d}) | "
            f"{bc['defect']:3d} {bc['ironclad']:3d} {bc['silent']:3d} {bc['regent']:3d} {bc['necrobinder']:3d} {bc['fool']:3d}"
        )
        for ex in tv["examples"][:max_examples]:
            print(f"    ex: {ex}")


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--arm", type=str, default="v11_live_p0")
    p.add_argument("--base-arm", type=str, default="v11_live_p0_base")
    p.add_argument("--wave-count", type=int, default=1)
    p.add_argument("--out-dir", type=str, required=True)
    p.add_argument("--analyze-only", action="store_true")
    p.add_argument("--max-examples", type=int, default=1)
    args = p.parse_args()

    out_dir = Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    if args.analyze_only:
        analyze(out_dir, args.arm, args.base_arm, args.wave_count, max_examples=args.max_examples)
        return

    t0 = time.perf_counter()
    procs: list[tuple[str, subprocess.Popen]] = []
    for arm_idx, arm in enumerate((args.arm, args.base_arm)):
        slots = ARM_SLOTS[arm_idx]
        si = 0
        for ch, n_shards, n_envs in LAYOUT:
            for s in range(n_shards):
                pod, gpu = slots[si]
                si += 1
                ws = s * args.wave_count
                procs.append((f"{arm}:{ch}:w{ws}", launch_shard(pod, gpu, ch, arm, n_envs, ws, args.wave_count, out_dir)))

    runs_per_char = 128 * args.wave_count
    print(
        f"Launched {len(procs)} RTX 5090 shards -> {out_dir} "
        f"({runs_per_char} runs/char x 6 = {runs_per_char*6} runs/arm, {runs_per_char*12} total runs)...",
        flush=True,
    )
    failed = []
    for label, pr in procs:
        rc = pr.wait()
        if rc != 0:
            failed.append((label, rc))
    wall = time.perf_counter() - t0
    if failed:
        print(f"FAILED SHARDS: {failed}", flush=True)
        for label, _ in failed[:4]:
            arm_f, ch_f, ws_f = label.split(":")
            log_p = out_dir / f"{arm_f}_{ch_f}_{ws_f}.log"
            if log_p.exists():
                print(f"--- {log_p} ---\n" + log_p.read_text()[-1500:], flush=True)
        raise SystemExit(1)

    analyze(out_dir, args.arm, args.base_arm, args.wave_count, wall=wall, max_examples=args.max_examples)


if __name__ == "__main__":
    main()
