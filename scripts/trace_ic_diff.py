#!/usr/bin/env python3
"""Fast exact 1-episode lockstep divergence tracer: Base (dom=0) vs Test (dom=2, STS2_GUARD_MASK)."""
from __future__ import annotations

import argparse
import ctypes
import sys
from pathlib import Path

import numpy as np
import torch

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT / "python") not in sys.path:
    sys.path.insert(0, str(ROOT / "python"))

from sts2.env.schema import (
    CSEM_END_TURN,
    ENT_OFF_CARD,
    ENT_OFF_MONSTER,
    ENT_OFF_POTION,
    OBS_PREFIX_TOKENS,
    TOK_ENEMY,
    TOK_HAND_CARD,
    TOK_POTION,
)
from sts2.env.search_env import ObsBuffersV3
from sts2.env.vec_env import CHARACTER_MODE_MAP
from sts2.eval.autopsy import parse_generated_ids
from sts2.eval.search_eval import SearchEvaluatorV3
from scripts.bench_mcts_v4 import ALL_CHARS, build_spec


def desc_cand(obs_cpu, cand: int, ids) -> str:
    sm = int(obs_cpu["cand_sem"][0, cand].item())
    if sm == CSEM_END_TURN:
        return "END_TURN"
    sidx = int(obs_cpu["cand_src"][0, cand].item()) - OBS_PREFIX_TOKENS
    at = obs_cpu["act_types"][0].numpy()
    ae = obs_cpu["act_eids"][0].numpy()
    if 0 <= sidx < len(at):
        t, eid = int(at[sidx]), int(ae[sidx])
        if t == TOK_HAND_CARD:
            return "PLAY:" + ids["CardId"].get(eid - ENT_OFF_CARD, f"C{eid}")
        if t == TOK_POTION:
            return "POT:" + ids["PotionId"].get(eid - ENT_OFF_POTION, f"P{eid}")
    return f"SEM_{sm}(c={cand})"


def desc_state(obs_cpu, ids, hp: int, mhp: int) -> str:
    g = obs_cpu["globals"][0].numpy()
    blk = int(round(float(g[3]) * 50.0))
    en = int(round(float(g[4]) * 10.0))
    at = obs_cpu["act_types"][0].numpy()
    ae = obs_cpu["act_eids"][0].numpy()
    af = obs_cpu["act_feats"][0].numpy()
    enemies, hand = [], []
    for k in range(len(at)):
        t, eid = int(at[k]), int(ae[k])
        if t == TOK_ENEMY:
            nm = ids["MonsterId"].get(eid - ENT_OFF_MONSTER, f"M{eid}")
            ehp = int(round(float(af[k, 2]) * 100.0))
            inc = int(round(float(af[k, 7]) * 40.0))
            enemies.append(f"{nm}(hp={ehp},inc={inc})")
        elif t == TOK_HAND_CARD:
            cn = ids["CardId"].get(eid - ENT_OFF_CARD, f"C{eid}")
            cost = int(round(float(af[k, 3]) * 5.0))
            hand.append(f"{cn}({cost})")
    return f"HP={hp}/{mhp} B={blk} E={en} En={enemies} H={hand}"


def make_vec(ev, spec, ch: str, n_envs: int, wave_seed: int):
    lib = ev.lib
    vec = lib.s3_vec_create(n_envs, wave_seed, 10)
    if ev.allow_cross_class:
        lib.s3_vec_set_allow_cross_class(vec, 1)
    if ch != "ironclad":
        lib.s3_vec_set_character(vec, CHARACTER_MODE_MAP[ch])
    if ev.map_dag_v32:
        lib.s3_vec_set_map_dag_v32(vec, 1)
    lib.s3_search_configure(
        vec, spec.n_worlds, spec.sims_per_world, spec.c_puct, spec.fpu_reduction,
        spec.fpu_root_reduction, spec.q_scale_floor, spec.use_q_norm, spec.prior_temp,
        spec.w_mile, spec.eff_w_hp, spec.gamma_turn, spec.select_mode, spec.select_param,
    )
    lib.s3_search_configure_hybrid(vec, spec.use_tt, spec.use_lethal, spec.use_loop_ff, 0.0, 0, 384, 8)
    lib.s3_search_configure_hp_tiebreak(vec, spec.hp_tb_band, spec.hp_tb_margin, spec.hp_tb_min_v)
    lib.s3_search_configure_v4(vec, spec.use_dom_prune, spec.use_tree_reuse, spec.early_stop_min_sims, spec.ext_sims_per_world, spec.relic_scale)
    lib.s3_search_set_auto_chain(vec, spec.use_auto_chain)
    lib.s3_search_set_potion_floor(vec, getattr(spec, "potion_prior_floor", 0.0))
    lib.s3_search_set_boss_budget(vec, spec.boss_base_sims, spec.boss_ext_sims)
    lib.s3_search_configure_v9(vec, int(spec.use_zero_death), int(spec.use_final_lethal), int(spec.use_lethal_upgrade))
    lib.s3_search_set_max_eot_depth(vec, int(spec.max_eot_depth))
    lib.s3_search_set_boss_max_eot_depth(vec, int(spec.boss_max_eot_depth))
    lib.s3_vec_reset_all(vec, ctypes.c_uint64(wave_seed))
    return vec


def choose_one(ev, vec, spec, env_i: int, main_buf, leaf_buf, step_idx: int, wave_seed: int):
    lib = ev.lib
    i32_p = ctypes.POINTER(ctypes.c_int32)
    i16_p = ctypes.POINTER(ctypes.c_int16)
    f32_p = ctypes.POINTER(ctypes.c_float)
    u8_p = ctypes.POINTER(ctypes.c_uint8)
    max_cands = ev.dims["max_cands"]

    eids = torch.tensor([env_i], dtype=torch.int32)
    nleg = torch.zeros(1, dtype=torch.uint8)
    act = torch.zeros(1, dtype=torch.uint8)
    rk = torch.zeros(1, dtype=torch.uint8)
    bs = torch.zeros(1, dtype=torch.uint8)
    hp = torch.zeros(1, dtype=torch.int16)
    mhp = torch.zeros(1, dtype=torch.int16)
    lib.s3_vec_get_obs_subset(
        vec, ctypes.cast(eids.data_ptr(), i32_p), 1,
        *main_buf.pub_ptrs,
        ctypes.cast(nleg.data_ptr(), u8_p),
        ctypes.cast(act.data_ptr(), u8_p),
        ctypes.cast(rk.data_ptr(), u8_p),
        ctypes.cast(bs.data_ptr(), u8_p),
        ctypes.cast(hp.data_ptr(), i16_p),
        ctypes.cast(mhp.data_ptr(), i16_p),
    )
    logits, v_win = ev.forward_obs(main_buf, 1, "v_win")
    probs = torch.softmax(logits, dim=-1)
    greedy = int(torch.argmax(logits[0]).item())
    top1_p = float(probs[0].max().item())
    in_cbt = int(main_buf.cpu["globals"][0, 0].item() > 0.5)
    fl = int(round(float(main_buf.cpu["globals"][0, 2].item()) * 50.0))

    chosen = greedy
    reason = "greedy"
    if in_cbt and int(nleg[0]) > 1:
        g_t = torch.tensor([greedy], dtype=torch.int32)
        ov_m = torch.zeros(1, dtype=torch.uint8)
        ov_c = torch.zeros(1, dtype=torch.int32)
        fs = torch.zeros(1, dtype=torch.uint8)
        lib.s3_search_root_blunder_guard(
            vec, ctypes.cast(eids.data_ptr(), i32_p),
            ctypes.cast(g_t.data_ptr(), i32_p), 1,
            ctypes.cast(ov_m.data_ptr(), u8_p),
            ctypes.cast(ov_c.data_ptr(), i32_p),
            ctypes.cast(fs.data_ptr(), u8_p),
        )
        if int(ov_m[0]) == 1:
            chosen = int(ov_c[0])
            reason = f"guard_override(g={greedy})"
        else:
            need_search = (top1_p < spec.p_thresh) or (int(fs[0]) == 1)
            if need_search:
                r_lg = logits.float().cpu().contiguous()
                r_v = v_win.float().cpu().contiguous()
                s_seed = (424242 ^ ((wave_seed * 0x9E3779B97F4A7C15) & 0xFFFFFFFFFFFFFFFF) ^ (step_idx * 1000003)) & 0xFFFFFFFFFFFFFFFF
                lib.s3_search_init_roots(
                    vec, ctypes.cast(eids.data_ptr(), i32_p), 1,
                    ctypes.cast(r_lg.data_ptr(), f32_p),
                    ctypes.cast(r_v.data_ptr(), f32_p),
                    ctypes.c_uint64(s_seed),
                )
                max_leaf = spec.n_worlds
                l_lg = torch.zeros((max_leaf, max_cands), dtype=torch.float32)
                l_v = torch.zeros((max_leaf,), dtype=torch.float32)
                l_ahp = torch.zeros((max_leaf,), dtype=torch.float32)
                l_cend = torch.zeros((max_leaf,), dtype=torch.uint8)
                l_hp = torch.zeros((max_leaf,), dtype=torch.float32)
                max_sims = max(spec.sims_per_world, spec.ext_sims_per_world, spec.boss_base_sims, spec.boss_ext_sims)
                for _ in range(max_sims):
                    nl = lib.s3_search_select_leaves(
                        vec, 0, *leaf_buf.pub_ptrs, *leaf_buf.priv_ptrs,
                        ctypes.cast(l_cend.data_ptr(), u8_p),
                        ctypes.cast(l_hp.data_ptr(), f32_p),
                    )
                    if nl < 0:
                        break
                    if nl > 0:
                        lg_l, v_l, ahp_l = ev.forward_obs_with_hp(
                            leaf_buf, nl, "v_win", 0.0, 0.0, False, l_cend, l_hp
                        )
                        l_lg[:nl].copy_(lg_l.float().cpu())
                        l_v[:nl].copy_(v_l.float().cpu())
                        l_ahp[:nl].copy_(ahp_l.float().cpu())
                        lib.s3_search_expand_and_backprop_hp(
                            vec, nl,
                            ctypes.cast(l_lg.data_ptr(), f32_p),
                            ctypes.cast(l_v.data_ptr(), f32_p),
                            ctypes.cast(l_ahp.data_ptr(), f32_p),
                        )
                s_act = torch.zeros(1, dtype=torch.int32)
                s_q = torch.zeros(1, dtype=torch.float32)
                s_fl = torch.zeros(1, dtype=torch.uint8)
                lib.s3_search_get_actions(
                    vec, ctypes.cast(s_act.data_ptr(), i32_p),
                    ctypes.cast(s_q.data_ptr(), f32_p),
                    ctypes.cast(s_fl.data_ptr(), u8_p),
                )
                chosen = int(s_act[0])
                reason = f"mcts(fs={int(fs[0])},p={top1_p:.2f},q={float(s_q[0]):.3f})"
    return chosen, greedy, reason, in_cbt, fl, int(rk[0]), int(hp[0]), int(mhp[0])


def step_one(ev, vec, env_i: int, cand: int):
    lib = ev.lib
    i32_p = ctypes.POINTER(ctypes.c_int32)
    i16_p = ctypes.POINTER(ctypes.c_int16)
    u8_p = ctypes.POINTER(ctypes.c_uint8)
    eids = torch.tensor([env_i], dtype=torch.int32)
    acts = torch.tensor([cand], dtype=torch.int32)
    od = torch.zeros(1, dtype=torch.uint8)
    ow = torch.zeros(1, dtype=torch.uint8)
    oc = torch.zeros(1, dtype=torch.uint8)
    ocw = torch.zeros(1, dtype=torch.uint8)
    oa = torch.zeros(1, dtype=torch.uint8)
    of = torch.zeros(1, dtype=torch.uint8)
    ob = torch.zeros(1, dtype=torch.uint8)
    ork = torch.zeros(1, dtype=torch.uint8)
    ohp = torch.zeros(1, dtype=torch.int16)
    lib.s3_vec_step_subset(
        vec, ctypes.cast(eids.data_ptr(), i32_p), ctypes.cast(acts.data_ptr(), i32_p), 1,
        ctypes.cast(od.data_ptr(), u8_p), ctypes.cast(ow.data_ptr(), u8_p),
        ctypes.cast(oc.data_ptr(), u8_p), ctypes.cast(ocw.data_ptr(), u8_p),
        ctypes.cast(oa.data_ptr(), u8_p), ctypes.cast(of.data_ptr(), u8_p),
        ctypes.cast(ob.data_ptr(), u8_p), ctypes.cast(ork.data_ptr(), u8_p),
        ctypes.cast(ohp.data_ptr(), i16_p),
    )
    return int(od[0]), int(ow[0]), int(of[0]), int(ohp[0])


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--char", default="ironclad")
    p.add_argument("--wave", type=int, required=True)
    p.add_argument("--env-i", type=int, required=True)
    p.add_argument("--n-envs", type=int, default=64)
    p.add_argument("--ckpt", default="/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/e2e_v41_stage8_v115_eval/fine_alpha/emb_soup_v41_s8final_a055.pt")
    args = p.parse_args()

    ids = parse_generated_ids(ROOT / "cpp/include/sts2/core/generated_ids.hpp")
    device = torch.device("cuda:0" if torch.cuda.is_available() else "cpu")
    ev = SearchEvaluatorV3(Path(args.ckpt), device=device, use_ema=True, use_bf16=True)

    base_seed = 12_100_001 + ALL_CHARS.index(args.char) * 10_000_000
    wave_seed = base_seed + args.wave * 100003
    spec_b = build_spec("v11_live_p0_base")
    spec_t = build_spec("v11_live_p0")

    vec_b = make_vec(ev, spec_b, args.char, args.n_envs, wave_seed)
    vec_t = make_vec(ev, spec_t, args.char, args.n_envs, wave_seed)
    buf_b = ObsBuffersV3(1, ev.dims, device, with_priv=False)
    buf_t = ObsBuffersV3(1, ev.dims, device, with_priv=False)
    leaf_b = ObsBuffersV3(spec_b.n_worlds, ev.dims, device, with_priv=True)
    leaf_t = ObsBuffersV3(spec_t.n_worlds, ev.dims, device, with_priv=True)

    divs = 0
    done_b = done_t = 0
    won_b = won_t = 0
    fl_b = fl_t = 0
    for step in range(4000):
        if done_b and done_t:
            break
        if not done_b:
            cb, gb, rb, cbt_b, f_b, rk_b, hp_b, mhp_b = choose_one(ev, vec_b, spec_b, args.env_i, buf_b, leaf_b, step, wave_seed)
        if not done_t:
            ct, gt, rt, cbt_t, f_t, rk_t, hp_t, mhp_t = choose_one(ev, vec_t, spec_t, args.env_i, buf_t, leaf_t, step, wave_seed)
        if not done_b and not done_t and cb != ct:
            divs += 1
            if divs <= 12:
                print(
                    f"[DIV #{divs:2d} step={step:4d} F={f_b} rk={rk_b} cbt={cbt_b}] "
                    f"BASE={desc_cand(buf_b.cpu, cb, ids)}({rb}) vs "
                    f"TEST={desc_cand(buf_t.cpu, ct, ids)}({rt}) | "
                    f"{desc_state(buf_b.cpu, ids, hp_b, mhp_b)}",
                    flush=True,
                )
        if not done_b:
            done_b, won_b, fl_b, hp_b = step_one(ev, vec_b, args.env_i, cb)
        if not done_t:
            done_t, won_t, fl_t, hp_t = step_one(ev, vec_t, args.env_i, ct)

    print(f"=== RESULT (w={args.wave} env={args.env_i}): BASE won={won_b} F={fl_b} | TEST won={won_t} F={fl_t} | total_divs={divs} ===", flush=True)
    ev.lib.s3_vec_destroy(vec_b)
    ev.lib.s3_vec_destroy(vec_t)


if __name__ == "__main__":
    main()
