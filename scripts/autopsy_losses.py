#!/usr/bin/env python3
"""Fast exact Combat Loss Autopsy for 1:1 paired STS2 MCTS losing episodes."""
from __future__ import annotations

import argparse
import collections
import ctypes
import json
import sys
from pathlib import Path
from typing import Any

import numpy as np
import torch

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT / "python") not in sys.path:
    sys.path.insert(0, str(ROOT / "python"))

from sts2.env.schema import (
    CSEM_END_TURN,
    CSEM_PLAY_CARD_SELF,
    CSEM_PLAY_CARD_TARGET,
    CSEM_USE_POTION_SELF,
    CSEM_USE_POTION_TARGET,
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
from sts2.eval.search_eval import SearchEvaluatorV3, SearchSpecV3

ALL_CHARS = ("defect", "ironclad", "silent", "regent", "necrobinder", "fool")


def decode_state(obs_cpu: dict[str, torch.Tensor], row: int, ids: dict[str, dict[int, str]], hp_v: int, mhp_v: int) -> dict[str, Any]:
    g = obs_cpu["globals"][row].numpy()
    at = obs_cpu["act_types"][row].numpy()
    ae = obs_cpu["act_eids"][row].numpy()
    af = obs_cpu["act_feats"][row].numpy()
    cm = obs_cpu["cand_mask"][row].numpy()
    csem = obs_cpu["cand_sem"][row].numpy()

    blk = int(round(float(g[3]) * 50.0))
    energy = int(round(float(g[4]) * 10.0))

    enemies = []
    tot_inc = 0
    tot_ehp = 0
    pots = []
    hand = []
    for k in range(len(at)):
        t = int(at[k])
        eid = int(ae[k])
        if t == TOK_ENEMY:
            mname = ids["MonsterId"].get(eid - ENT_OFF_MONSTER, f"M{eid}")
            ehp = int(round(float(af[k, 2]) * 100.0))
            inc = int(round(float(af[k, 7]) * 40.0))
            enemies.append(f"{mname}(hp={ehp},inc={inc})")
            tot_inc += inc
            tot_ehp += ehp
        elif t == TOK_POTION:
            pname = ids["PotionId"].get(eid - ENT_OFF_POTION, f"P{eid}")
            usable = bool(af[k, 2] > 0.5)
            pots.append((pname, usable))
        elif t == TOK_HAND_CARD:
            cname = ids["CardId"].get(eid - ENT_OFF_CARD, f"C{eid}")
            cost = int(round(float(af[k, 3]) * 5.0))
            hand.append(f"{cname}({cost})")

    usable_pots_cands = 0
    playable_card_cands = 0
    for c in range(len(cm)):
        if cm[c] == 0:
            continue
        sm = int(csem[c])
        if sm in (CSEM_USE_POTION_SELF, CSEM_USE_POTION_TARGET):
            usable_pots_cands += 1
        elif sm in (CSEM_PLAY_CARD_SELF, CSEM_PLAY_CARD_TARGET):
            playable_card_cands += 1

    return dict(
        hp=hp_v, max_hp=mhp_v, blk=blk, energy=energy,
        enemies=enemies, tot_inc=tot_inc, tot_ehp=tot_ehp,
        pots=pots, hand=hand,
        usable_pots_cands=usable_pots_cands,
        playable_card_cands=playable_card_cands,
    )


def describe_cand(obs_cpu: dict[str, torch.Tensor], row: int, cand: int, ids: dict[str, dict[int, str]]) -> str:
    sm = int(obs_cpu["cand_sem"][row, cand].item())
    if sm == CSEM_END_TURN:
        return "END_TURN"
    sidx = int(obs_cpu["cand_src"][row, cand].item()) - OBS_PREFIX_TOKENS
    at = obs_cpu["act_types"][row].numpy()
    ae = obs_cpu["act_eids"][row].numpy()
    if 0 <= sidx < len(at):
        t = int(at[sidx])
        eid = int(ae[sidx])
        if t == TOK_HAND_CARD:
            return "PLAY:" + ids["CardId"].get(eid - ENT_OFF_CARD, f"C{eid}")
        if t == TOK_POTION:
            return "POT:" + ids["PotionId"].get(eid - ENT_OFF_POTION, f"P{eid}")
    return f"SEM_{sm}"


def main() -> None:
    p = argparse.ArgumentParser()
    p.add_argument("--char", required=True, choices=ALL_CHARS)
    p.add_argument("--ckpt", default="/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/e2e_v41_stage8_v115_eval/fine_alpha/emb_soup_v41_s8final_a055.pt")
    p.add_argument("--base-dir", default="/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/tf_bench_v33_256")
    p.add_argument("--seed-base", type=int, default=12_100_001)
    p.add_argument("--out", required=True)
    args = p.parse_args()

    ids = parse_generated_ids(ROOT / "cpp/include/sts2/core/generated_ids.hpp")
    b0 = json.load(open(f"{args.base_dir}/{args.char}_0ply.json"))["arms"]["0ply"]
    bm = json.load(open(f"{args.base_dir}/{args.char}_mcts_8x16.json"))["arms"]["mcts_8x16"]
    w0 = b0["per_ep_won"]
    wm = bm["per_ep_won"]

    lose_eps = [i for i in range(len(wm)) if not wm[i]]
    print(f"[{args.char}] Replaying {len(lose_eps)} mcts_8x16 losses (regs vs 0ply = {sum(1 for i in lose_eps if w0[i])})", flush=True)

    device = torch.device("cuda" if torch.cuda.is_available() else "cpu")
    ev = SearchEvaluatorV3(ckpt_path=args.ckpt, device=device, use_ema=True, use_bf16=True)
    lib = ev.lib
    n_envs = 128

    spec = SearchSpecV3(
        name="mcts_8x16",
        trigger="sel", p_thresh=0.85, n_worlds=8, sims_per_world=16,
        leaf_value="v_win", leaf_priv=1, c_puct=1.0, fpu_reduction=0.03,
        prior_temp=1.25, gamma_turn=0.9995, select_mode=5, select_param=0.008,
        use_tt=1, use_lethal=0, use_loop_ff=1,
        hp_tb_band=0.008, hp_tb_margin=0.010, hp_tb_min_v=0.75,
    )

    vec = lib.s3_vec_create(n_envs, args.seed_base, 10)
    if ev.allow_cross_class:
        lib.s3_vec_set_allow_cross_class(vec, 1)
    if args.char != "ironclad":
        lib.s3_vec_set_character(vec, CHARACTER_MODE_MAP[args.char])
    if ev.map_dag_v32:
        lib.s3_vec_set_map_dag_v32(vec, 1)

    lib.s3_search_configure(
        vec, spec.n_worlds, spec.sims_per_world, spec.c_puct, spec.fpu_reduction,
        spec.fpu_root_reduction, spec.q_scale_floor, spec.use_q_norm, spec.prior_temp,
        spec.w_mile, spec.eff_w_hp, spec.gamma_turn, spec.select_mode, spec.select_param,
    )
    lib.s3_search_configure_hybrid(vec, spec.use_tt, spec.use_lethal, spec.use_loop_ff, 0.0, 0, 384, 8)
    lib.s3_search_configure_hp_tiebreak(vec, spec.hp_tb_band, spec.hp_tb_margin, spec.hp_tb_min_v)
    lib.s3_search_configure_v4(vec, 0, 0, 0, 0, 0.0)
    lib.s3_search_set_auto_chain(vec, 0)
    lib.s3_search_set_potion_floor(vec, 0.0)
    lib.s3_search_set_boss_budget(vec, 0, 0)

    main_buf = ObsBuffersV3(n_envs, ev.dims, device, with_priv=False)
    max_leaf = n_envs * spec.n_worlds
    leaf_buf = ObsBuffersV3(max_leaf, ev.dims, device, with_priv=True)
    max_cands = ev.dims["max_cands"]

    i32_p = ctypes.POINTER(ctypes.c_int32)
    i16_p = ctypes.POINTER(ctypes.c_int16)
    f32_p = ctypes.POINTER(ctypes.c_float)
    u8_p = ctypes.POINTER(ctypes.c_uint8)

    env_ids_t = torch.zeros(n_envs, dtype=torch.int32)
    nleg_t = torch.zeros(n_envs, dtype=torch.uint8)
    act_t = torch.zeros(n_envs, dtype=torch.uint8)
    rk_t = torch.zeros(n_envs, dtype=torch.uint8)
    bs_t = torch.zeros(n_envs, dtype=torch.uint8)
    hp_t = torch.zeros(n_envs, dtype=torch.int16)
    mhp_t = torch.zeros(n_envs, dtype=torch.int16)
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

    s_ids_t = torch.zeros(n_envs, dtype=torch.int32)
    s_acts_t = torch.zeros(n_envs, dtype=torch.int32)
    s_q_t = torch.zeros(n_envs, dtype=torch.float32)
    s_flip_t = torch.zeros(n_envs, dtype=torch.uint8)
    r_logits = torch.zeros((n_envs, max_cands), dtype=torch.float32)
    r_vals = torch.zeros((n_envs,), dtype=torch.float32)
    l_logits = torch.zeros((max_leaf, max_cands), dtype=torch.float32)
    l_vals = torch.zeros((max_leaf,), dtype=torch.float32)
    l_ahp = torch.zeros((max_leaf,), dtype=torch.float32)
    l_cend = torch.zeros((max_leaf,), dtype=torch.uint8)
    l_hp = torch.zeros((max_leaf,), dtype=torch.float32)

    base_seed = args.seed_base + ALL_CHARS.index(args.char) * 10_000_000
    records = []

    for wave in range(2):
        wave_targets = [ep - wave * 128 for ep in lose_eps if wave * 128 <= ep < (wave + 1) * 128]
        if not wave_targets:
            continue
        wave_seed = base_seed + wave * 100003
        lib.s3_vec_reset_all(vec, ctypes.c_uint64(wave_seed))

        active = np.array(wave_targets, dtype=np.int32)
        ep_last_cbt: dict[int, list[dict[str, Any]]] = {int(i): [] for i in wave_targets}
        ep_cbt_start: dict[int, tuple[int, int, list[str]]] = {}
        ep_in_cbt: dict[int, bool] = {int(i): False for i in wave_targets}
        ep_flips: dict[int, int] = {int(i): 0 for i in wave_targets}

        step_idx = 0
        while active.size > 0 and step_idx < 5000:
            step_idx += 1
            n_act = int(active.size)
            env_ids_t[:n_act].copy_(torch.from_numpy(active))
            lib.s3_vec_get_obs_subset(
                vec, ctypes.cast(env_ids_t.data_ptr(), i32_p), n_act,
                *main_buf.pub_ptrs,
                ctypes.cast(nleg_t.data_ptr(), u8_p),
                ctypes.cast(act_t.data_ptr(), u8_p),
                ctypes.cast(rk_t.data_ptr(), u8_p),
                ctypes.cast(bs_t.data_ptr(), u8_p),
                ctypes.cast(hp_t.data_ptr(), i16_p),
                ctypes.cast(mhp_t.data_ptr(), i16_p),
            )
            logits_b, v_win_b = ev.forward_obs(main_buf, n_act, "v_win")
            probs_b = torch.softmax(logits_b, dim=-1)
            greedy = torch.argmax(logits_b, dim=-1).cpu().numpy().astype(np.int32)
            top1_p = probs_b.max(dim=-1).values.cpu().numpy()
            v_win_np = v_win_b.cpu().numpy()

            is_m = main_buf.cpu["is_macro"][:n_act].numpy()
            rk_arr = rk_t[:n_act].numpy()
            nleg_arr = nleg_t[:n_act].numpy()
            hp_arr = hp_t[:n_act].numpy()
            mhp_arr = mhp_t[:n_act].numpy()

            s_mask = (is_m == 0) & (nleg_arr > 1) & ((rk_arr == 2) | (top1_p < spec.p_thresh))
            s_locs = np.flatnonzero(s_mask)
            chosen = greedy.copy()
            flipped = np.zeros(n_act, dtype=np.uint8)
            if s_locs.size > 0:
                ns = int(s_locs.size)
                s_ids_t[:ns].copy_(torch.from_numpy(active[s_locs]))
                idx_gpu = torch.from_numpy(s_locs).to(device)
                r_logits[:ns].copy_(logits_b[idx_gpu].float().cpu())
                r_vals[:ns].copy_(v_win_b[idx_gpu].float().cpu())
                s_seed = 424242 + wave * 1000003 + step_idx * 97
                lib.s3_search_init_roots(
                    vec, ctypes.cast(s_ids_t.data_ptr(), i32_p), ns,
                    ctypes.cast(r_logits.data_ptr(), f32_p),
                    ctypes.cast(r_vals.data_ptr(), f32_p),
                    ctypes.c_uint64(s_seed),
                )
                for _ in range(spec.sims_per_world):
                    bc = lib.s3_search_select_leaves(
                        vec, 1, *leaf_buf.pub_ptrs, *leaf_buf.priv_ptrs,
                        ctypes.cast(l_cend.data_ptr(), u8_p),
                        ctypes.cast(l_hp.data_ptr(), f32_p),
                    )
                    if bc < 0:
                        break
                    if bc > 0:
                        ll, lv, lahp = ev.forward_obs_with_hp(
                            leaf_buf, bc, "v_win", 0.0, 0.0, True, l_cend, l_hp
                        )
                        l_logits[:bc].copy_(ll.cpu())
                        l_vals[:bc].copy_(lv.cpu())
                        l_ahp[:bc].copy_(lahp.cpu())
                        lib.s3_search_expand_and_backprop_hp(
                            vec, bc,
                            ctypes.cast(l_logits.data_ptr(), f32_p),
                            ctypes.cast(l_vals.data_ptr(), f32_p),
                            ctypes.cast(l_ahp.data_ptr(), f32_p),
                        )
                lib.s3_search_get_actions(
                    vec,
                    ctypes.cast(s_acts_t.data_ptr(), i32_p),
                    ctypes.cast(s_q_t.data_ptr(), f32_p),
                    ctypes.cast(s_flip_t.data_ptr(), u8_p),
                )
                chosen[s_locs] = s_acts_t[:ns].numpy()
                flipped[s_locs] = s_flip_t[:ns].numpy()

            for loc in range(n_act):
                eid = int(active[loc])
                if is_m[loc] == 0:
                    st = decode_state(main_buf.cpu, loc, ids, int(hp_arr[loc]), int(mhp_arr[loc]))
                    if not ep_in_cbt[eid]:
                        ep_in_cbt[eid] = True
                        ep_cbt_start[eid] = (st["hp"], st["max_hp"], [x[0] for x in st["pots"] if x[1]])
                        ep_last_cbt[eid] = []
                        ep_flips[eid] = 0
                    if flipped[loc]:
                        ep_flips[eid] += 1
                    st["act"] = describe_cand(main_buf.cpu, loc, int(chosen[loc]), ids)
                    st["greedy"] = describe_cand(main_buf.cpu, loc, int(greedy[loc]), ids)
                    st["flipped"] = int(flipped[loc])
                    st["v_win"] = round(float(v_win_np[loc]), 3)
                    st["p1"] = round(float(top1_p[loc]), 3)
                    ep_last_cbt[eid].append(st)
                    if len(ep_last_cbt[eid]) > 35:
                        ep_last_cbt[eid].pop(0)
                else:
                    ep_in_cbt[eid] = False

            acts_t[:n_act].copy_(torch.from_numpy(chosen))
            lib.s3_vec_step_subset(
                vec, ctypes.cast(env_ids_t.data_ptr(), i32_p),
                ctypes.cast(acts_t.data_ptr(), i32_p), n_act,
                ctypes.cast(out_done.data_ptr(), u8_p),
                ctypes.cast(out_won.data_ptr(), u8_p),
                ctypes.cast(out_cend.data_ptr(), u8_p),
                ctypes.cast(out_cwon.data_ptr(), u8_p),
                ctypes.cast(out_ep_act.data_ptr(), u8_p),
                ctypes.cast(out_ep_floor.data_ptr(), u8_p),
                ctypes.cast(out_bs.data_ptr(), u8_p),
                ctypes.cast(out_rk.data_ptr(), u8_p),
                ctypes.cast(out_hp.data_ptr(), i16_p),
            )
            still = []
            for loc in range(n_act):
                eid = int(active[loc])
                if out_done[loc].item():
                    ep_global = wave * 128 + eid
                    hist = ep_last_cbt[eid]
                    last_st = hist[-1] if hist else {}
                    usable_pots = [x[0] for x in last_st.get("pots", []) if x[1]]
                    records.append(dict(
                        ep=ep_global,
                        won_repro=int(out_won[loc].item()),
                        zero_ply_won=int(w0[ep_global]),
                        act=int(out_ep_act[loc].item()),
                        floor=int(out_ep_floor[loc].item()),
                        boss_stage=int(out_bs[loc].item()),
                        room_kind=int(out_rk[loc].item()),
                        cbt_start_hp=ep_cbt_start.get(eid, (0, 0, []))[0],
                        cbt_start_max_hp=ep_cbt_start.get(eid, (0, 0, []))[1],
                        cbt_start_pots=ep_cbt_start.get(eid, (0, 0, []))[2],
                        cbt_flips=ep_flips[eid],
                        death_enemies=last_st.get("enemies", []),
                        death_hp=last_st.get("hp", 0),
                        death_blk=last_st.get("blk", 0),
                        death_energy=last_st.get("energy", 0),
                        death_inc=last_st.get("tot_inc", 0),
                        death_ehp=last_st.get("tot_ehp", 0),
                        death_act=last_st.get("act", ""),
                        death_greedy=last_st.get("greedy", ""),
                        death_v_win=last_st.get("v_win", 0.0),
                        death_usable_pots=usable_pots,
                        death_playable_cards=last_st.get("playable_card_cands", 0),
                        death_hand=last_st.get("hand", []),
                        tail_steps=hist[-6:],
                    ))
                else:
                    if out_cend[loc].item():
                        ep_in_cbt[eid] = False
                    still.append(eid)
            active = np.array(still, dtype=np.int32)

    lib.s3_vec_destroy(vec)
    out_path = Path(args.out)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    with open(out_path, "w") as f:
        json.dump(records, f, indent=2)

    losses = [r for r in records if not r["won_repro"]]
    n_loss = len(losses)
    n_pot = sum(1 for r in losses if len(r["death_usable_pots"]) > 0)
    n_pot_boss = sum(1 for r in losses if len(r["death_usable_pots"]) > 0 and r["floor"] >= 45)
    n_boss = sum(1 for r in losses if r["floor"] >= 45)
    n_et_cards = sum(1 for r in losses if r["death_act"] == "END_TURN" and r["death_playable_cards"] > 0)
    n_reg = sum(1 for r in losses if r["zero_ply_won"])
    n_close_ehp = sum(1 for r in losses if 0 < r["death_ehp"] <= 40)
    n_low_hp_start = sum(1 for r in losses if r["cbt_start_max_hp"] > 0 and r["cbt_start_hp"] / r["cbt_start_max_hp"] < 0.5)
    enc_cnt = collections.Counter()
    for r in losses:
        enames = "+".join(sorted(x.split("(")[0] for x in r["death_enemies"]))
        enc_cnt[(r["floor"], enames)] += 1
    print(f"[{args.char:11s}] losses={n_loss:2d} (regs={n_reg:2d}, F45-46={n_boss:2d}) | pot_at_death={n_pot:2d}/{n_loss:2d} ({100*n_pot/max(1,n_loss):4.1f}%, F45-46={n_pot_boss:2d}/{n_boss:2d}) | ET_w_cards={n_et_cards:2d} | ehp<=40={n_close_ehp:2d} | start_hp<50%={n_low_hp_start:2d}")
    print(f"   TOP ENCOUNTERS: {enc_cnt.most_common(6)}", flush=True)


if __name__ == "__main__":
    main()
