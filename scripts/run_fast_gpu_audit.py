#!/usr/bin/env python3
"""
Fast 24-GPU (or 12-GPU) 6-Character Blunder Audit + Paired Win-Rate Runner (RTX 5090 cluster).
Supports sharding each character across `shards_per_char` GPUs (e.g. 2 GPUs/char x 6 chars x 2 arms = 24 GPUs!)
for ~2-minute full 384-run Fast-MCTS paired A/B + full C++ Blunder Audit.
"""
from __future__ import annotations

import argparse
import json
import os
import subprocess
import time
from pathlib import Path

CHARS = ("defect", "ironclad", "silent", "regent", "necrobinder", "fool")
KUBE = "/mnt/vepfs/base/infra/.kube/aliconfig"
REPO = str(Path(__file__).resolve().parents[1])
PY = "/home/wangzeyuan/miniconda3/envs/embodied/bin/python"

# 32 RTX 5090 slots across 4 pods (a00, a01, a02, a15)
ALL_SLOTS = [(p, g) for p in ("a00", "a01", "a02", "a15") for g in range(8)]


def launch_shard(pod: str, gpu: int, ch: str, arm: str, n_envs: int, ws: int, wc: int, out_dir: Path) -> subprocess.Popen:
    out_j = out_dir / f"{arm}_{ch}_w{ws}.json"
    aud_j = out_dir / f"{arm}_{ch}_w{ws}_audit.json"
    log_f = out_dir / f"{arm}_{ch}_w{ws}.log"
    for fp in (out_j, aud_j):
        if fp.exists():
            fp.unlink()
    cmd = [
        "kubectl", "exec", f"wangzeyuan-rw20k-{pod}-2611011840-master-0", "--",
        "bash", "-c",
        f"cd {REPO} && CUDA_VISIBLE_DEVICES={gpu} {PY} scripts/bench_mcts_v4.py "
        f"--char {ch} --arm {arm} --n-envs {n_envs} --wave-start {ws} --wave-count {wc} "
        f"--out-json {out_j} --audit-json {aud_j} > {log_f} 2>&1"
    ]
    env = os.environ.copy()
    env["KUBECONFIG"] = KUBE
    return subprocess.Popen(cmd, env=env)


def load_arm(out_dir: Path, arm: str, shards_per_char: int, wave_count: int):
    res = {}
    aud = {}
    for ch in CHARS:
        wons, hps, floors = [], [], []
        c_decs = s_decs = tot_nn = 0
        max_el = 0.0
        merged_aud = {"total_combat_decs": 0, "total_searched_decs": 0, "categories": {}}
        for s in range(shards_per_char):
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


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--arm", type=str, required=True)
    p.add_argument("--base-arm", type=str, default="")
    p.add_argument("--n-envs", type=int, default=64)
    p.add_argument("--shards-per-char", type=int, default=1)
    p.add_argument("--wave-count", type=int, default=1)
    p.add_argument("--out-dir", type=str, required=True)
    p.add_argument("--max-examples", type=int, default=2)
    args = p.parse_args()

    out_dir = Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    t0 = time.perf_counter()

    slot_idx = 0
    procs: list[tuple[str, subprocess.Popen]] = []
    arms_to_run = [args.arm] + ([args.base_arm] if args.base_arm else [])
    for arm in arms_to_run:
        for ch in CHARS:
            for s in range(args.shards_per_char):
                pod, gpu = ALL_SLOTS[slot_idx]
                slot_idx += 1
                ws = s * args.wave_count
                procs.append((f"{arm}:{ch}:w{ws}", launch_shard(pod, gpu, ch, arm, args.n_envs, ws, args.wave_count, out_dir)))

    runs_per_char = args.n_envs * args.wave_count * args.shards_per_char
    print(f"Launched {len(procs)} RTX 5090 shards ({runs_per_char} runs/char x 6 = {runs_per_char * 6} runs/arm)...", flush=True)
    failed = []
    for label, pr in procs:
        rc = pr.wait()
        if rc != 0:
            failed.append((label, rc))
    wall = time.perf_counter() - t0
    if failed:
        print(f"FAILED SHARDS: {failed}", flush=True)
        for label, _ in failed[:3]:
            arm_f, ch_f, ws_f = label.split(":")
            log_p = out_dir / f"{arm_f}_{ch_f}_{ws_f}.log"
            if log_p.exists():
                print(f"--- {log_p} ---\n" + log_p.read_text()[-1500:], flush=True)
        raise SystemExit(1)

    test_res, test_aud = load_arm(out_dir, args.arm, args.shards_per_char, args.wave_count)
    t_decs, t_srch, t_cats = agg_audit(test_aud)

    print(f"\n================ GPU AUDIT DONE in {wall:.1f}s ({runs_per_char * 6} runs/arm) ================")
    if args.base_arm:
        base_res, base_aud = load_arm(out_dir, args.base_arm, args.shards_per_char, args.wave_count)
        b_decs, b_srch, b_cats = agg_audit(base_aud)
        print(f"{'Char':12s} | {'Base WR':>8s} | {'Test WR':>8s} | {'Delta':>7s} | {'+W/-L':>7s} | {'NN/cbt B->T':>13s} | {'Time(s)':>7s}")
        print("-" * 78)
        b_wrs, t_wrs = [], []
        tot_pw = tot_pl = 0
        for ch in CHARS:
            br, tr = base_res[ch], test_res[ch]
            b_wrs.append(br["wr"])
            t_wrs.append(tr["wr"])
            bw = br["per_ep_won"]
            tw = tr["per_ep_won"]
            pw = sum(1 for a, b in zip(bw, tw) if a == 0 and b == 1)
            pl = sum(1 for a, b in zip(bw, tw) if a == 1 and b == 0)
            tot_pw += pw
            tot_pl += pl
            print(f"{ch:12s} | {br['wr']:7.2f}% | {tr['wr']:7.2f}% | {tr['wr']-br['wr']:+6.2f}% | +{pw:2d}/-{pl:<2d} | {br['nn_evals_per_cbt']:5.2f} -> {tr['nn_evals_per_cbt']:5.2f} | {tr['elapsed']:6.1f}s")
        mb = sum(b_wrs) / 6.0
        mt = sum(t_wrs) / 6.0
        print("-" * 78)
        print(f"{'MACRO AVG':12s} | {mb:7.2f}% | {mt:7.2f}% | {mt-mb:+6.2f}% | +{tot_pw:2d}/-{tot_pl:<2d} | decs={t_decs} (srch={100.0*t_srch/max(1,t_decs):.1f}%)")
        all_keys = sorted(set(b_cats.keys()) | set(t_cats.keys()))
        print(f"\n{'Blunder Category':36s} | {'Base':>6s} | {'Test':>6s} | {'(G / S)':>11s} | {'De IC Si Re Ne Fo'}")
        print("-" * 92)
        for k in all_keys:
            bt = b_cats.get(k, {}).get("total", 0)
            tv = t_cats.get(k, {"total": 0, "greedy": 0, "searched": 0, "by_char": {c: 0 for c in CHARS}, "examples": []})
            bc = tv["by_char"]
            print(f"{k:36s} | {bt:6d} | {tv['total']:6d} | ({tv['greedy']:4d}/{tv['searched']:4d}) | "
                  f"{bc['defect']:2d} {bc['ironclad']:2d} {bc['silent']:2d} {bc['regent']:2d} {bc['necrobinder']:2d} {bc['fool']:2d}")
            for ex in tv["examples"][:args.max_examples]:
                print(f"    ex: {ex}")
    else:
        print(f"{'Char':12s} | {'Test WR':>8s} | {'Wins/N':>9s} | {'Floor':>6s} | {'NN/cbt':>6s} | {'Time(s)':>7s}")
        print("-" * 62)
        t_wrs = []
        for ch in CHARS:
            tr = test_res[ch]
            t_wrs.append(tr["wr"])
            print(f"{ch:12s} | {tr['wr']:7.2f}% | {tr['wins']:4d}/{tr['n']:<4d} | {tr['floor']:6.2f} | {tr['nn_evals_per_cbt']:6.2f} | {tr['elapsed']:6.1f}s")
        print("-" * 62)
        print(f"{'MACRO AVG':12s} | {sum(t_wrs)/6.0:7.2f}% | decs={t_decs} (srch={100.0*t_srch/max(1,t_decs):.1f}%)")
        print(f"\n{'Blunder Category':36s} | {'Total':>6s} | {'(G / S)':>11s} | {'De IC Si Re Ne Fo'}")
        print("-" * 82)
        for k in sorted(t_cats.keys()):
            tv = t_cats[k]
            bc = tv["by_char"]
            print(f"{k:36s} | {tv['total']:6d} | ({tv['greedy']:4d}/{tv['searched']:4d}) | "
                  f"{bc['defect']:2d} {bc['ironclad']:2d} {bc['silent']:2d} {bc['regent']:2d} {bc['necrobinder']:2d} {bc['fool']:2d}")
            for ex in tv["examples"][:args.max_examples]:
                print(f"    ex: {ex}")


if __name__ == "__main__":
    main()
