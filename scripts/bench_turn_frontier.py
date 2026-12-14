#!/usr/bin/env python3
"""
Head-to-Head 6-Character Paired Benchmark:
  0-ply Greedy  vs  PIMC-MCTS 8x16 (L4_hptb008)  vs  Turn-Frontier + 1-Batch Critic (0 MCTS!)

Exact 1:1 paired seeds across all arms (same wave_seed = base_seed + w * 100003).
Measures: WR, exact paired McNemar (+W/-L, p), Mean Floor, dEndHP on common wins,
total NN evals/ep, NN evals/combat_step, GPU forward calls/ep, wall-clock sec,
and full Turn-Frontier telemetry (cache hits, immediate lethal/Pareto, leaves/solve).
"""
from __future__ import annotations

import argparse
import ctypes
import json
import math
import sys
import time
from pathlib import Path
from typing import Any

import numpy as np
import torch

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT / "python") not in sys.path:
    sys.path.insert(0, str(ROOT / "python"))

from sts2.env.search_env import ObsBuffersV3
from sts2.env.vec_env import CHARACTER_MODE_MAP
from sts2.eval.search_eval import SearchEvaluatorV3, SearchSpecV3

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


def forward_obs_with_hp_chunked(
    ev: SearchEvaluatorV3,
    buf: ObsBuffersV3,
    n: int,
    leaf_priv: bool,
    leaf_cend_buf: torch.Tensor,
    leaf_hp_buf: torch.Tensor,
    chunk: int = 2048,
) -> tuple[torch.Tensor, torch.Tensor]:
    if n <= chunk:
        _, vals, hps = ev.forward_obs_with_hp(
            buf, n, "v_win", 0.0, 0.0,
            use_priv=leaf_priv,
            is_combat_end=leaf_cend_buf,
            leaf_hp_frac=leaf_hp_buf,
        )
        return vals, hps
    # Slice copies directly into GPU chunks matching SearchEvaluatorV3._forward_obs_impl bit-for-bit
    vals_out = torch.empty(n, dtype=torch.float32, device=ev.device)
    hps_out = torch.empty(n, dtype=torch.float32, device=ev.device)
    with torch.no_grad():
        for s0 in range(0, n, chunk):
            e0 = min(n, s0 + chunk)
            dev = ev.device
            c = buf.cpu
            pub = (
                c["globals"][s0:e0].to(dev, non_blocking=True),
                c["relics"][s0:e0].to(dev, non_blocking=True),
                c["act_types"][s0:e0].to(dev, non_blocking=True),
                c["act_eids"][s0:e0].to(dev, non_blocking=True),
                c["act_feats"][s0:e0].to(dev, non_blocking=True),
                c["deck_eids"][s0:e0].to(dev, non_blocking=True),
                c["deck_counts"][s0:e0].to(dev, non_blocking=True),
                c["deck_meta"][s0:e0].to(dev, non_blocking=True),
                c["relic_eids"][s0:e0].to(dev, non_blocking=True),
                c["p_pwr_ids"][s0:e0].to(dev, non_blocking=True),
                c["p_pwr_amts"][s0:e0].to(dev, non_blocking=True),
                c["e_pwr_tok"][s0:e0].to(dev, non_blocking=True),
                c["e_pwr_ids"][s0:e0].to(dev, non_blocking=True),
                c["e_pwr_amts"][s0:e0].to(dev, non_blocking=True),
                c["cand_mask"][s0:e0].to(dev, non_blocking=True),
                c["cand_src"][s0:e0].to(dev, non_blocking=True),
                c["cand_dst"][s0:e0].to(dev, non_blocking=True),
                c["cand_sem"][s0:e0].to(dev, non_blocking=True),
                c["cand_feats"][s0:e0].to(dev, non_blocking=True),
                c["is_macro"][s0:e0].to(dev, non_blocking=True),
            )
            if leaf_priv and buf.with_priv:
                priv = (
                    c["priv_globals"][s0:e0].to(dev, non_blocking=True),
                    c["priv_tok_types"][s0:e0].to(dev, non_blocking=True),
                    c["priv_tok_eids"][s0:e0].to(dev, non_blocking=True),
                    c["priv_tok_feats"][s0:e0].to(dev, non_blocking=True),
                    (leaf_cend_buf[s0:e0] == 0).to(torch.float32).to(dev, non_blocking=True),
                )
            else:
                priv = (None, None, None, None, None)
            if ev.amp_dtype is not None:
                with torch.autocast(device_type="cuda", dtype=ev.amp_dtype):
                    _lg, vw_l, _vm, _vc, ahp_l = ev.model(*pub, *priv)
            else:
                _lg, vw_l, _vm, _vc, ahp_l = ev.model(*pub, *priv)
            vw = torch.sigmoid(vw_l.float())
            ahp = torch.sigmoid(ahp_l.float())
            ce = leaf_cend_buf[s0:e0].to(dev, non_blocking=True).ne(0)
            if ce.any():
                ahp = torch.where(ce, leaf_hp_buf[s0:e0].to(dev, non_blocking=True), ahp)
            vals_out[s0:e0].copy_(vw)
            hps_out[s0:e0].copy_(ahp)
    return vals_out, hps_out


def eval_turn_frontier(
    ev: SearchEvaluatorV3,
    character: str,
    base_seed: int,
    eps: int,
    n_envs: int,
    tf_cfg: dict[str, Any],
    leaf_priv: int = 1,
    ascension: int = 10,
    max_steps: int = 6000,
    search_seed_base: int = 424242,
) -> dict[str, Any]:
    lib = ev.lib
    u8_p = ctypes.POINTER(ctypes.c_uint8)
    i16_p = ctypes.POINTER(ctypes.c_int16)
    i32_p = ctypes.POINTER(ctypes.c_int32)
    f32_p = ctypes.POINTER(ctypes.c_float)
    u64_p = ctypes.POINTER(ctypes.c_uint64)

    vec = lib.s3_vec_create(n_envs, base_seed, ascension)
    if ev.allow_cross_class and hasattr(lib, "s3_vec_set_allow_cross_class"):
        lib.s3_vec_set_allow_cross_class(vec, 1)
    if character != "ironclad":
        lib.s3_vec_set_character(vec, CHARACTER_MODE_MAP[character])
    if ev.map_dag_v32 and hasattr(lib, "s3_vec_set_map_dag_v32"):
        lib.s3_vec_set_map_dag_v32(vec, 1)

    max_cands = int(tf_cfg.get("max_cands", 12))
    n_worlds = int(tf_cfg.get("n_worlds", 2))
    lib.s3_tf_configure(
        vec,
        1,
        int(tf_cfg.get("max_bfs_nodes", 256)),
        int(tf_cfg.get("level_beam", 48)),
        int(tf_cfg.get("max_depth", 8)),
        int(tf_cfg.get("max_prefix_depth", 2)),
        max_cands,
        n_worlds,
        int(tf_cfg.get("include_nd_prefixes", 1)),
        int(tf_cfg.get("include_potions", 1)),
        int(tf_cfg.get("eval_choices", 1)),
        int(tf_cfg.get("lethal_shortcircuit", 1)),
        int(tf_cfg.get("use_plan_cache", 1)),
        float(tf_cfg.get("gamma_turn", 0.9995)),
        float(tf_cfg.get("combat_exit_bonus", 0.005)),
        float(tf_cfg.get("hp_tb_band", 0.008)),
        float(tf_cfg.get("hp_tb_margin", 0.010)),
        float(tf_cfg.get("hp_tb_min_v", 0.75)),
        float(tf_cfg.get("relic_scale", 0.0)),
        float(tf_cfg.get("prior_bonus", 0.008)),
        float(tf_cfg.get("p_thresh", 0.0)),
        int(tf_cfg.get("always_search_rk", 2)),
        int(tf_cfg.get("frontier_mode", 1)),
    )

    main_buf = ObsBuffersV3(n_envs, ev.dims, ev.device, with_priv=False)
    max_leaf_cap = max(1, n_envs * max_cands * n_worlds)
    leaf_buf = ObsBuffersV3(max_leaf_cap, ev.dims, ev.device, with_priv=(leaf_priv != 0))
    pin = ev.device.type == "cuda"

    env_ids_t = torch.zeros(n_envs, dtype=torch.int32)
    miss_ids_t = torch.zeros(n_envs, dtype=torch.int32)
    hit_mask_t = torch.zeros(n_envs, dtype=torch.uint8)
    hit_cands_t = torch.zeros(n_envs, dtype=torch.int32)

    num_legal_t = torch.zeros(n_envs, dtype=torch.uint8)
    act_t = torch.zeros(n_envs, dtype=torch.uint8)
    rk_t = torch.zeros(n_envs, dtype=torch.uint8)
    bs_t = torch.zeros(n_envs, dtype=torch.uint8)
    hp_t = torch.zeros(n_envs, dtype=torch.int16)
    max_hp_t = torch.zeros(n_envs, dtype=torch.int16)

    acts_t = torch.zeros(n_envs, dtype=torch.int32)
    out_done = torch.zeros(n_envs, dtype=torch.uint8)
    out_won = torch.zeros(n_envs, dtype=torch.uint8)
    out_cend = torch.zeros(n_envs, dtype=torch.uint8)
    out_cwon = torch.zeros(n_envs, dtype=torch.uint8)
    out_ep_act = torch.zeros(n_envs, dtype=torch.uint8)
    out_ep_floor = torch.zeros(n_envs, dtype=torch.uint8)
    out_bs = torch.zeros(n_envs, dtype=torch.uint8)
    out_rk = torch.zeros(n_envs, dtype=torch.uint8)
    out_hp = torch.zeros(n_envs, dtype=torch.int16)

    tf_ids_t = torch.zeros(n_envs, dtype=torch.int32)
    tf_greedy_t = torch.zeros(n_envs, dtype=torch.int32)
    tf_handled_t = torch.zeros(n_envs, dtype=torch.uint8)
    tf_acts_t = torch.zeros(n_envs, dtype=torch.int32)
    tf_q_t = torch.zeros(n_envs, dtype=torch.float32)
    tf_flip_t = torch.zeros(n_envs, dtype=torch.uint8)
    tf_root_lg_t = torch.zeros((n_envs, ev.dims["max_cands"]), dtype=torch.float32, pin_memory=pin)

    leaf_cend_buf = torch.zeros(max_leaf_cap, dtype=torch.uint8, pin_memory=pin)
    leaf_hp_buf = torch.zeros(max_leaf_cap, dtype=torch.float32, pin_memory=pin)
    leaf_vals_buf = torch.zeros(max_leaf_cap, dtype=torch.float32, pin_memory=pin)
    leaf_hps_buf = torch.zeros(max_leaf_cap, dtype=torch.float32, pin_memory=pin)

    p_env_ids = ctypes.cast(env_ids_t.data_ptr(), i32_p)
    p_miss_ids = ctypes.cast(miss_ids_t.data_ptr(), i32_p)
    p_hit_mask = ctypes.cast(hit_mask_t.data_ptr(), u8_p)
    p_hit_cands = ctypes.cast(hit_cands_t.data_ptr(), i32_p)
    p_nleg = ctypes.cast(num_legal_t.data_ptr(), u8_p)
    p_act = ctypes.cast(act_t.data_ptr(), u8_p)
    p_rk = ctypes.cast(rk_t.data_ptr(), u8_p)
    p_bs = ctypes.cast(bs_t.data_ptr(), u8_p)
    p_hp = ctypes.cast(hp_t.data_ptr(), i16_p)
    p_mhp = ctypes.cast(max_hp_t.data_ptr(), i16_p)
    p_acts = ctypes.cast(acts_t.data_ptr(), i32_p)
    p_out_done = ctypes.cast(out_done.data_ptr(), u8_p)
    p_out_won = ctypes.cast(out_won.data_ptr(), u8_p)
    p_out_cend = ctypes.cast(out_cend.data_ptr(), u8_p)
    p_out_cwon = ctypes.cast(out_cwon.data_ptr(), u8_p)
    p_ep_act = ctypes.cast(out_ep_act.data_ptr(), u8_p)
    p_ep_floor = ctypes.cast(out_ep_floor.data_ptr(), u8_p)
    p_out_bs = ctypes.cast(out_bs.data_ptr(), u8_p)
    p_out_rk = ctypes.cast(out_rk.data_ptr(), u8_p)
    p_out_hp = ctypes.cast(out_hp.data_ptr(), i16_p)
    p_tf_ids = ctypes.cast(tf_ids_t.data_ptr(), i32_p)
    p_tf_greedy = ctypes.cast(tf_greedy_t.data_ptr(), i32_p)
    p_tf_handled = ctypes.cast(tf_handled_t.data_ptr(), u8_p)
    p_tf_acts = ctypes.cast(tf_acts_t.data_ptr(), i32_p)
    p_tf_q = ctypes.cast(tf_q_t.data_ptr(), f32_p)
    p_tf_flip = ctypes.cast(tf_flip_t.data_ptr(), u8_p)
    p_tf_rlg = ctypes.cast(tf_root_lg_t.data_ptr(), f32_p)
    p_l_cend = ctypes.cast(leaf_cend_buf.data_ptr(), u8_p)
    p_l_hp = ctypes.cast(leaf_hp_buf.data_ptr(), f32_p)
    p_l_vals = ctypes.cast(leaf_vals_buf.data_ptr(), f32_p)
    p_l_hps = ctypes.cast(leaf_hps_buf.data_ptr(), f32_p)

    # Quick warmup
    lib.s3_vec_reset_all(vec, base_seed)
    w_n = min(32, n_envs)
    env_ids_t[:w_n].copy_(torch.arange(w_n, dtype=torch.int32))
    lib.s3_vec_get_obs_subset(vec, p_env_ids, w_n, *main_buf.pub_ptrs, p_nleg, p_act, p_rk, p_bs, p_hp, p_mhp)
    _ = ev.forward_obs(main_buf, w_n, "v_win", 0.0, 0.0, use_priv=False)
    if ev.device.type == "cuda":
        torch.cuda.synchronize(ev.device)

    all_won, all_floor, all_hp = [], [], []
    total_decisions = 0
    combat_decisions = 0
    total_nn_evals = 0
    search_nn_evals = 0
    total_gpu_calls = 0
    flipped_decisions = 0
    tf_cpu_sec = 0.0
    t0 = time.perf_counter()

    waves = math.ceil(eps / n_envs)
    for w in range(waves):
        wave_sz = min(n_envs, eps - w * n_envs)
        wave_seed = base_seed + w * 100003
        lib.s3_vec_reset_all(vec, wave_seed)

        done_mask = np.zeros(n_envs, dtype=bool)
        if wave_sz < n_envs:
            done_mask[wave_sz:] = True
        w_won = np.zeros(wave_sz, dtype=np.int32)
        w_floor = np.zeros(wave_sz, dtype=np.int32)
        w_hp = np.zeros(wave_sz, dtype=np.int32)

        for step in range(max_steps):
            if done_mask.all():
                break
            active_idx = np.flatnonzero(~done_mask)
            n_act = int(active_idx.size)
            total_decisions += n_act
            env_ids_t[:n_act].copy_(torch.from_numpy(active_idx.astype(np.int32)))

            # Step 1: TurnPlanCache pre-check (skips BOTH obs encoding AND root GPU forward on hit!)
            n_hits = int(lib.s3_tf_check_cache_subset(vec, p_env_ids, n_act, p_hit_mask, p_hit_cands))
            hit_np = hit_mask_t[:n_act].numpy() != 0
            combat_decisions += n_hits
            acts_t[:n_act].zero_()
            if n_hits > 0:
                acts_t[:n_act][torch.from_numpy(hit_np)] = hit_cands_t[:n_act][torch.from_numpy(hit_np)]

            miss_local = np.flatnonzero(~hit_np)
            n_miss = int(miss_local.size)
            if n_miss > 0:
                miss_idx = active_idx[miss_local]
                miss_ids_t[:n_miss].copy_(torch.from_numpy(miss_idx.astype(np.int32)))
                lib.s3_vec_get_obs_subset(vec, p_miss_ids, n_miss, *main_buf.pub_ptrs, p_nleg, p_act, p_rk, p_bs, p_hp, p_mhp)
                logits_gpu, _ = ev.forward_obs(main_buf, n_miss, "v_win", 0.0, 0.0, use_priv=False)
                total_nn_evals += n_miss
                total_gpu_calls += 1
                greedy_cpu = logits_gpu.argmax(dim=-1).to(torch.int32).cpu()

                is_mac_np = main_buf.cpu["is_macro"][:n_miss].numpy()
                nleg_np = num_legal_t[:n_miss].numpy()
                cmb_np = (is_mac_np == 0)
                combat_decisions += int(cmb_np.sum())

                miss_acts = greedy_cpu.clone()
                tf_local = np.flatnonzero(cmb_np & (nleg_np > 1))
                n_tf = int(tf_local.size)
                if n_tf > 0:
                    tf_env_ids = miss_idx[tf_local].astype(np.int32)
                    tf_ids_t[:n_tf].copy_(torch.from_numpy(tf_env_ids))
                    tf_local_t = torch.from_numpy(tf_local)
                    tf_greedy_t[:n_tf].copy_(greedy_cpu[tf_local_t])
                    tf_root_lg_t[:n_tf].copy_(logits_gpu.index_select(0, tf_local_t.to(ev.device)).float(), non_blocking=False)

                    step_seed = (
                        search_seed_base
                        ^ (wave_seed * 0x9E3779B97F4A7C15 & 0xFFFFFFFFFFFFFFFF)
                        ^ (step * 1000003)
                    ) & 0xFFFFFFFFFFFFFFFF

                    tc0 = time.perf_counter()
                    tf_bc = int(lib.s3_tf_select_leaves(
                        vec, p_tf_ids, n_tf, p_tf_rlg, p_tf_greedy,
                        int(step_seed), int(leaf_priv), int(max_leaf_cap),
                        *leaf_buf.pub_ptrs, *leaf_buf.priv_ptrs,
                        p_l_cend, p_l_hp, p_tf_handled,
                    ))
                    tf_cpu_sec += time.perf_counter() - tc0

                    if tf_bc > 0:
                        lv_gpu, lhp_gpu = forward_obs_with_hp_chunked(
                            ev, leaf_buf, tf_bc, (leaf_priv != 0), leaf_cend_buf, leaf_hp_buf, chunk=2048
                        )
                        leaf_vals_buf[:tf_bc].copy_(lv_gpu, non_blocking=False)
                        leaf_hps_buf[:tf_bc].copy_(lhp_gpu, non_blocking=False)
                        total_nn_evals += tf_bc
                        search_nn_evals += tf_bc
                        total_gpu_calls += math.ceil(tf_bc / 2048)

                    tc1 = time.perf_counter()
                    lib.s3_tf_get_actions(vec, tf_bc, p_l_vals, p_l_hps, p_tf_acts, p_tf_q, p_tf_flip)
                    tf_cpu_sec += time.perf_counter() - tc1

                    h_np = tf_handled_t[:n_tf].numpy() != 0
                    if h_np.any():
                        h_sub = np.flatnonzero(h_np)
                        miss_acts[torch.from_numpy(tf_local[h_sub])] = tf_acts_t[:n_tf][torch.from_numpy(h_sub)]
                        flipped_decisions += int(tf_flip_t[:n_tf][torch.from_numpy(h_sub)].sum().item())

                acts_t[:n_act][torch.from_numpy(miss_local)] = miss_acts

            lib.s3_vec_step_subset(
                vec, p_env_ids, p_acts, n_act,
                p_out_done, p_out_won, p_out_cend, p_out_cwon,
                p_ep_act, p_ep_floor, p_out_bs, p_out_rk, p_out_hp,
            )
            d_np = out_done[:n_act].numpy() != 0
            if d_np.any():
                d_locs = np.flatnonzero(d_np)
                for loc in d_locs:
                    g_i = int(active_idx[loc])
                    done_mask[g_i] = True
                    if g_i < wave_sz:
                        w_won[g_i] = int(out_won[loc].item())
                        w_floor[g_i] = int(out_ep_floor[loc].item())
                        w_hp[g_i] = int(out_hp[loc].item())

        all_won.append(w_won)
        all_floor.append(w_floor)
        all_hp.append(w_hp)

    if ev.device.type == "cuda":
        torch.cuda.synchronize(ev.device)
    elapsed = time.perf_counter() - t0

    stats8 = (ctypes.c_uint64 * 8)()
    lib.s3_tf_get_stats(vec, stats8)
    lib.s3_vec_destroy(vec)

    wons = np.concatenate(all_won)
    floors = np.concatenate(all_floor)
    hps = np.concatenate(all_hp)
    return {
        "wons": wons,
        "floors": floors,
        "end_hps": hps,
        "n": int(wons.size),
        "wins": int(wons.sum()),
        "wr": round(float(wons.mean() * 100.0), 4),
        "floor": round(float(floors.mean()), 3),
        "elapsed": round(elapsed, 2),
        "tf_cpu_sec": round(tf_cpu_sec, 2),
        "combat_decisions": combat_decisions,
        "total_nn_evals": total_nn_evals,
        "search_nn_evals": search_nn_evals,
        "nn_evals_per_ep": round(total_nn_evals / max(1, wons.size), 1),
        "nn_evals_per_cbt": round(total_nn_evals / max(1, combat_decisions), 2),
        "gpu_calls_per_ep": round(total_gpu_calls / max(1, wons.size), 1),
        "flipped": flipped_decisions,
        "tf_stats": {
            "calls": int(stats8[0]),
            "cache_hits": int(stats8[1]),
            "imm_lethal": int(stats8[2]),
            "imm_pareto": int(stats8[3]),
            "batched_solves": int(stats8[4]),
            "choice_solves": int(stats8[5]),
            "hp_tb_flips": int(stats8[6]),
            "total_leaves": int(stats8[7]),
            "avg_leaves_per_solve": round(int(stats8[7]) / max(1, int(stats8[4]) + int(stats8[5])), 2),
        },
    }


def main() -> None:
    p = argparse.ArgumentParser()
    p.add_argument("--ckpt", type=str, default="/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/e2e_v41_stage8_v115_eval/fine_alpha/emb_soup_v41_s8final_a055.pt")
    p.add_argument("--char", type=str, required=True)
    p.add_argument("--eps", type=int, default=512)
    p.add_argument("--n-envs", type=int, default=128)
    p.add_argument("--seed-base", type=int, default=12_100_001)
    p.add_argument("--arms", type=str, default="0ply,tf_k12_w2,mcts_8x16")
    p.add_argument("--out-json", type=str, required=True)
    args = p.parse_args()

    device = torch.device("cuda:0" if torch.cuda.is_available() else "cpu")
    ev = SearchEvaluatorV3(Path(args.ckpt), device=device, use_ema=True, use_bf16=True)
    c_idx = ALL_CHARS.index(args.char)
    base_seed = args.seed_base + c_idx * 10_000_000

    arm_names = [a.strip() for a in args.arms.split(",") if a.strip()]
    results: dict[str, Any] = {}
    wons_map: dict[str, np.ndarray] = {}
    hps_map: dict[str, np.ndarray] = {}

    for arm in arm_names:
        if arm == "0ply":
            spec = SearchSpecV3(name="0ply", trigger="none", n_worlds=0, sims_per_world=0)
            r = ev.run_multi_seed(spec, seeds=[base_seed], eps_per_seed=args.eps, n_envs=args.n_envs, ascension=10, character=args.char)
            wons = np.asarray(r["episode_won"], dtype=np.int32)
            hps = np.asarray(r["episode_end_hp"], dtype=np.int32)
            entry = {
                "n": int(wons.size),
                "wins": int(wons.sum()),
                "wr": round(float(wons.mean() * 100.0), 4),
                "floor": round(float(r["avg_floor"]), 3),
                "elapsed": round(float(r["elapsed_sec"]), 2),
                "combat_decisions": int(r["combat_decisions"]),
                "total_nn_evals": int(r["total_nn_evals"]),
                "nn_evals_per_ep": round(float(r["total_nn_evals"]) / max(1, wons.size), 1),
                "nn_evals_per_cbt": round(float(r["total_nn_evals"]) / max(1, int(r["combat_decisions"])), 2),
            }
        elif arm == "mcts_8x16":
            # Exact L4_hptb008 champion 8x16 MCTS config
            spec = SearchSpecV3(
                name="mcts_8x16_hptb008",
                trigger="sel",
                p_thresh=0.85,
                n_worlds=8,
                sims_per_world=16,
                leaf_value="v_win",
                leaf_priv=1,
                c_puct=1.0,
                fpu_reduction=0.03,
                prior_temp=1.25,
                gamma_turn=0.9995,
                select_mode=5,
                select_param=0.008,
                use_tt=1,
                use_lethal=0,
                use_loop_ff=1,
                hp_tb_band=0.008,
                hp_tb_margin=0.010,
                hp_tb_min_v=0.75,
            )
            r = ev.run_multi_seed(spec, seeds=[base_seed], eps_per_seed=args.eps, n_envs=args.n_envs, ascension=10, character=args.char)
            wons = np.asarray(r["episode_won"], dtype=np.int32)
            hps = np.asarray(r["episode_end_hp"], dtype=np.int32)
            entry = {
                "n": int(wons.size),
                "wins": int(wons.sum()),
                "wr": round(float(wons.mean() * 100.0), 4),
                "floor": round(float(r["avg_floor"]), 3),
                "elapsed": round(float(r["elapsed_sec"]), 2),
                "combat_decisions": int(r["combat_decisions"]),
                "total_nn_evals": int(r["total_nn_evals"]),
                "nn_evals_per_ep": round(float(r["total_nn_evals"]) / max(1, wons.size), 1),
                "nn_evals_per_cbt": round(float(r["total_nn_evals"]) / max(1, int(r["combat_decisions"])), 2),
            }
        elif arm.startswith("tf_"):
            # Parse variants: tf_k12_w4, tf_k12_w2_pub, tf_k12_w4_p008, tf_k12_w4_noleth, etc.
            cfg: dict[str, Any] = {
                "max_bfs_nodes": 512,
                "level_beam": 32,
                "max_depth": 8,
                "max_prefix_depth": 1,
                "max_cands": 12,
                "n_worlds": 4,
                "include_nd_prefixes": 1,
                "include_potions": 1,
                "eval_choices": 1,
                "lethal_shortcircuit": 1,
                "use_plan_cache": 1,
                "gamma_turn": 0.9995,
                "combat_exit_bonus": 0.0,
                "hp_tb_band": 0.0,
                "hp_tb_margin": 0.015,
                "hp_tb_min_v": 0.80,
                "relic_scale": 0.0,
                "prior_bonus": 0.008,
                "p_thresh": 0.0,
                "always_search_rk": 2,
                "frontier_mode": 1,
            }
            lp_flag = 1
            for tok in arm.split("_")[1:]:
                if tok.startswith("k") and tok[1:].isdigit():
                    cfg["max_cands"] = int(tok[1:])
                elif tok.startswith("w") and tok[1:].isdigit():
                    cfg["n_worlds"] = int(tok[1:])
                elif tok.startswith("m") and len(tok) == 2 and tok[1].isdigit():
                    cfg["frontier_mode"] = int(tok[1])
                elif tok == "noleth":
                    cfg["lethal_shortcircuit"] = 0
                elif tok == "nond":
                    cfg["include_nd_prefixes"] = 0
                elif tok == "nopot":
                    cfg["include_potions"] = 0
                elif tok == "nochoice":
                    cfg["eval_choices"] = 0
                elif tok == "nocache":
                    cfg["use_plan_cache"] = 0
                elif tok == "rel":
                    cfg["relic_scale"] = 0.25
                elif tok == "pub":
                    lp_flag = 0
                elif tok == "p0":
                    cfg["prior_bonus"] = 0.0
                elif tok == "p004":
                    cfg["prior_bonus"] = 0.004
                elif tok == "p006":
                    cfg["prior_bonus"] = 0.006
                elif tok == "p008":
                    cfg["prior_bonus"] = 0.008
                elif tok == "p010":
                    cfg["prior_bonus"] = 0.010
                elif tok == "p012":
                    cfg["prior_bonus"] = 0.012
                elif tok == "p015":
                    cfg["prior_bonus"] = 0.015
                elif tok == "p020":
                    cfg["prior_bonus"] = 0.020
                elif tok == "nohptb":
                    cfg["hp_tb_band"] = 0.0
                elif tok == "hptb003":
                    cfg["hp_tb_band"] = 0.003
                    cfg["hp_tb_margin"] = 0.015
                    cfg["hp_tb_min_v"] = 0.80
                elif tok == "hptb006":
                    cfg["hp_tb_band"] = 0.006
                    cfg["hp_tb_margin"] = 0.015
                    cfg["hp_tb_min_v"] = 0.80
                elif tok == "hptb008":
                    cfg["hp_tb_band"] = 0.008
                    cfg["hp_tb_margin"] = 0.010
                    cfg["hp_tb_min_v"] = 0.75
                elif tok == "sel80":
                    cfg["p_thresh"] = 0.80
                elif tok == "sel85":
                    cfg["p_thresh"] = 0.85
                elif tok == "sel90":
                    cfg["p_thresh"] = 0.90
                elif tok == "rk1":
                    cfg["always_search_rk"] = 1
                elif tok == "rk2":
                    cfg["always_search_rk"] = 2
                elif tok == "rk3":
                    cfg["always_search_rk"] = 3
            r = eval_turn_frontier(ev, args.char, base_seed, args.eps, args.n_envs, cfg, leaf_priv=lp_flag)
            wons = r.pop("wons")
            _ = r.pop("floors")
            hps = r.pop("end_hps")
            entry = r
        else:
            raise ValueError(f"Unknown arm: {arm}")

        wons_map[arm] = wons
        hps_map[arm] = hps
        entry["per_ep_won"] = wons.tolist()
        entry["per_ep_end_hp"] = hps.tolist()

        # Pairwise comparison against 0ply and mcts_8x16 if already computed
        extra_str = ""
        for ref in ("0ply", "mcts_8x16"):
            if ref in wons_map and ref != arm:
                plus = int(((wons == 1) & (wons_map[ref] == 0)).sum())
                minus = int(((wons == 0) & (wons_map[ref] == 1)).sum())
                both_w = (wons == 1) & (wons_map[ref] == 1)
                dhp = float((hps[both_w] - hps_map[ref][both_w]).mean()) if both_w.any() else 0.0
                pm = exact_mcnemar_p(plus, minus)
                entry[f"vs_{ref}"] = {"plus": plus, "minus": minus, "net": plus - minus, "p": round(pm, 5), "d_end_hp": round(dhp, 3)}
                extra_str += f" | vs {ref}: {entry['wr']-results[ref]['wr']:+.2f}pp (+{plus}/-{minus}, p={pm:.4f}, dHP={dhp:+.2f})"
        print(
            f"[{args.char:11s} {arm:14s}] WR={entry['wr']:6.2f}% F={entry['floor']:.2f} "
            f"NN/ep={entry['nn_evals_per_ep']:7.1f} ({entry['nn_evals_per_cbt']:5.2f}/cbt) t={entry['elapsed']:6.1f}s{extra_str}",
            flush=True,
        )
        if "tf_stats" in entry:
            print(f"    tf_stats={entry['tf_stats']} tf_cpu={entry['tf_cpu_sec']}s", flush=True)
        results[arm] = entry

    Path(args.out_json).parent.mkdir(parents=True, exist_ok=True)
    Path(args.out_json).write_text(json.dumps({"char": args.char, "eps": args.eps, "arms": results}, indent=2))


if __name__ == "__main__":
    main()
