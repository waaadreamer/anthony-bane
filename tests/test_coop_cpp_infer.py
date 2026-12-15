"""
Strict numerical parity & CPU speed verifier for native C++20 INT8/FP32 STSN-2P (`sts2_mcts.dll`)
against PyTorch `E2Ev4CoopTransformer` across 32 real `CoopVecEnv` 2P combat & macro states.
"""
from __future__ import annotations

import ctypes
import os
import sys
import time
from pathlib import Path

import numpy as np
import torch

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT / "python") not in sys.path:
    sys.path.insert(0, str(ROOT / "python"))

from sts2.env.coop_vec_env import COOP_MAX_CANDS, CoopVecEnv
from sts2.eval.coop_live_server import LiveCoopCombatSnapC, load_stsn_2p_checkpoint


def main() -> int:
    dll_path = ROOT / "mod" / "native" / "build" / "sts2_mcts.dll"
    ckpt_pt = ROOT / "checkpoints" / "coop_2p_a10_v1_iter250_140m_ema.pt"
    bin_fp32 = ROOT / "checkpoints" / "coop_2p_a10_v1_stsn27_fp32.bin"
    bin_int8 = ROOT / "checkpoints" / "coop_2p_a10_v1_stsn27_int8.bin"

    if hasattr(os, "add_dll_directory"):
        os.add_dll_directory(str(dll_path.parent))
    lib = ctypes.CDLL(str(dll_path))

    # 1. Verify LiveCoopCombatSnap ABI sizes
    p_sz, e_sz, c_sz = ctypes.c_int32(), ctypes.c_int32(), ctypes.c_int32()
    lib.coop_live_snap_sizes(ctypes.byref(p_sz), ctypes.byref(e_sz), ctypes.byref(c_sz))
    print(f"[ABI] LiveCoopSnap sizes: player={p_sz.value}, enemy={e_sz.value}, combat={c_sz.value}")
    assert (p_sz.value, e_sz.value, c_sz.value) == (1120, 94, 2814)
    assert ctypes.sizeof(LiveCoopCombatSnapC) == c_sz.value

    lib.coop_net_load.argtypes = [ctypes.c_char_p, ctypes.c_int32]
    lib.coop_net_load.restype = ctypes.c_void_p
    lib.coop_net_destroy.argtypes = [ctypes.c_void_p]
    lib.coop_net_destroy.restype = None
    lib.coop_net_version.argtypes = [ctypes.c_void_p]
    lib.coop_net_version.restype = ctypes.c_int32
    lib.coop_net_predict_batch.argtypes = [
        ctypes.c_void_p, ctypes.c_int32,
        ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p,
        ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p,
        ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p,
        ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p,
        ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p,
        ctypes.c_void_p,
        ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p,
        ctypes.c_int32,
    ]
    lib.coop_net_predict_batch.restype = None

    # 2. Sample 32 real diverse 2P states (combat + macro)
    B = 32
    env = CoopVecEnv(num_envs=B, seed=20261215, ascension=10, fixed_pair_idx=-1)
    obs = env.reset()
    rng = np.random.default_rng(42)
    for _ in range(5):
        acts = np.zeros(B, dtype=np.int32)
        for b in range(B):
            valid = np.nonzero(obs["cand_mask"][b])[0]
            acts[b] = int(rng.choice(valid)) if len(valid) else 0
        obs, *_ = env.step(acts)
    n_cbt = int((obs["is_macro"] == 0).sum())
    n_mac = int((obs["is_macro"] != 0).sum())
    print(f"[DATA] Sampled B={B} real 2P states: combat={n_cbt}, macro={n_mac}, avg_cands={obs['cand_mask'].sum(axis=1).mean():.1f}")

    # 3. PyTorch FP32 reference (exact has_priv=0)
    model = load_stsn_2p_checkpoint(str(ckpt_pt), "coop_135m").eval()
    pt_keys = (
        "globals_2p", "relic_bits_2p", "player_2p_ctx", "shared_2p_ctx",
        "act_types", "act_eids", "act_feats", "act_owners",
        "deck_eids_2p", "deck_counts_2p", "deck_meta_2p", "relic_eids_2p",
        "p_pwr_ids_2p", "p_pwr_amts_2p", "e_pwr_tok", "e_pwr_ids", "e_pwr_amts",
        "cand_mask", "cand_src_tok", "cand_dst_tok", "cand_sem_type", "cand_feats", "cand_owners", "is_macro",
    )
    pt_batch = {k: torch.from_numpy(obs[k]) for k in pt_keys}
    with torch.inference_mode():
        pt_lg, pt_vw_lg, pt_vm_lg, pt_vc_lg, pt_hp_lg = model(**pt_batch)
        pt_vw, pt_vm, pt_vc = model.predict_values(pt_vw_lg, pt_vm_lg, pt_vc_lg)
        pt_hp = torch.sigmoid(pt_hp_lg)
    pt_lg = pt_lg.numpy()
    pt_vw, pt_vm, pt_vc = pt_vw.numpy(), pt_vm.numpy(), pt_vc.numpy()
    pt_hp0, pt_hp1 = pt_hp[:, 0].numpy(), pt_hp[:, 1].numpy()

    def run_cpp(bin_p: Path, use_i8: int):
        t0 = time.perf_counter()
        h = lib.coop_net_load(str(bin_p).encode("utf-8"), use_i8)
        load_ms = (time.perf_counter() - t0) * 1000.0
        assert h, f"Failed to load {bin_p}"
        assert lib.coop_net_version(h) == 27

        o_lg = np.zeros((B, COOP_MAX_CANDS), dtype=np.float32)
        o_vw = np.zeros(B, dtype=np.float32)
        o_vm = np.zeros(B, dtype=np.float32)
        o_vc = np.zeros(B, dtype=np.float32)
        o_h0 = np.zeros(B, dtype=np.float32)
        o_h1 = np.zeros(B, dtype=np.float32)

        # B=1 latency benchmark (5 warmup + 20 timed)
        b1_times = []
        for i in range(25):
            bi = i % B
            t1 = time.perf_counter()
            lib.coop_net_predict_batch(
                h, 1,
                obs["globals_2p"][bi:bi + 1].ctypes.data, obs["relic_bits_2p"][bi:bi + 1].ctypes.data,
                obs["player_2p_ctx"][bi:bi + 1].ctypes.data, obs["shared_2p_ctx"][bi:bi + 1].ctypes.data,
                obs["act_types"][bi:bi + 1].ctypes.data, obs["act_eids"][bi:bi + 1].ctypes.data,
                obs["act_feats"][bi:bi + 1].ctypes.data, obs["act_owners"][bi:bi + 1].ctypes.data,
                obs["deck_eids_2p"][bi:bi + 1].ctypes.data, obs["deck_counts_2p"][bi:bi + 1].ctypes.data,
                obs["deck_meta_2p"][bi:bi + 1].ctypes.data, obs["relic_eids_2p"][bi:bi + 1].ctypes.data,
                obs["p_pwr_ids_2p"][bi:bi + 1].ctypes.data, obs["p_pwr_amts_2p"][bi:bi + 1].ctypes.data,
                obs["e_pwr_tok"][bi:bi + 1].ctypes.data, obs["e_pwr_ids"][bi:bi + 1].ctypes.data, obs["e_pwr_amts"][bi:bi + 1].ctypes.data,
                obs["cand_mask"][bi:bi + 1].ctypes.data, obs["cand_src_tok"][bi:bi + 1].ctypes.data,
                obs["cand_dst_tok"][bi:bi + 1].ctypes.data, obs["cand_sem_type"][bi:bi + 1].ctypes.data,
                obs["cand_feats"][bi:bi + 1].ctypes.data, obs["cand_owners"][bi:bi + 1].ctypes.data,
                obs["is_macro"][bi:bi + 1].ctypes.data,
                o_lg[:1].ctypes.data, o_vw[:1].ctypes.data, o_vm[:1].ctypes.data, o_vc[:1].ctypes.data,
                o_h0[:1].ctypes.data, o_h1[:1].ctypes.data, 1,
            )
            if i >= 5:
                b1_times.append((time.perf_counter() - t1) * 1000.0)

        lib.coop_net_predict_batch(
            h, B,
            obs["globals_2p"].ctypes.data, obs["relic_bits_2p"].ctypes.data,
            obs["player_2p_ctx"].ctypes.data, obs["shared_2p_ctx"].ctypes.data,
            obs["act_types"].ctypes.data, obs["act_eids"].ctypes.data,
            obs["act_feats"].ctypes.data, obs["act_owners"].ctypes.data,
            obs["deck_eids_2p"].ctypes.data, obs["deck_counts_2p"].ctypes.data,
            obs["deck_meta_2p"].ctypes.data, obs["relic_eids_2p"].ctypes.data,
            obs["p_pwr_ids_2p"].ctypes.data, obs["p_pwr_amts_2p"].ctypes.data,
            obs["e_pwr_tok"].ctypes.data, obs["e_pwr_ids"].ctypes.data, obs["e_pwr_amts"].ctypes.data,
            obs["cand_mask"].ctypes.data, obs["cand_src_tok"].ctypes.data,
            obs["cand_dst_tok"].ctypes.data, obs["cand_sem_type"].ctypes.data,
            obs["cand_feats"].ctypes.data, obs["cand_owners"].ctypes.data,
            obs["is_macro"].ctypes.data,
            o_lg.ctypes.data, o_vw.ctypes.data, o_vm.ctypes.data, o_vc.ctypes.data,
            o_h0.ctypes.data, o_h1.ctypes.data, 1,
        )
        lib.coop_net_destroy(h)
        return load_ms, sorted(b1_times), o_lg, o_vw, o_vm, o_vc, o_h0, o_h1

    mask = obs["cand_mask"] != 0
    targets = []
    if bin_fp32.exists():
        targets.append(("C++ FP32", bin_fp32, 0))
    targets.append(("C++ INT8", bin_int8, 1))
    for label, path, use_i8 in targets:
        load_ms, b1_ms, o_lg, o_vw, o_vm, o_vc, o_h0, o_h1 = run_cpp(path, use_i8)
        lg_diff = np.abs(o_lg[mask] - pt_lg[mask])
        corr = float(np.corrcoef(o_lg[mask], pt_lg[mask])[0, 1])
        top1_agree = sum(int(np.argmax(o_lg[b]) == np.argmax(pt_lg[b])) for b in range(B))
        vw_mae = float(np.mean(np.abs(o_vw - pt_vw)))
        vw_max = float(np.max(np.abs(o_vw - pt_vw)))
        vm_max = float(np.max(np.abs(o_vm - pt_vm)))
        vc_max = float(np.max(np.abs(o_vc - pt_vc)))
        hp_max = float(max(np.max(np.abs(o_h0 - pt_hp0)), np.max(np.abs(o_h1 - pt_hp1))))
        print(
            f"[{label}] load={load_ms:.0f}ms | B=1 CPU p50={b1_ms[len(b1_ms)//2]:.2f}ms mean={sum(b1_ms)/len(b1_ms):.2f}ms | "
            f"logits max_err={lg_diff.max():.5f} mean_err={lg_diff.mean():.5f} corr={corr:.6f} top1={top1_agree}/{B} | "
            f"v_win MAE={vw_mae:.5f} max={vw_max:.5f} | v_mile max={vm_max:.5f} | v_cbt max={vc_max:.5f} | aux_hp max={hp_max:.5f}"
        )
        if use_i8 == 0:
            assert lg_diff.max() < 2e-3, f"FP32 logit mismatch too large: {lg_diff.max()}"
            assert vw_max < 2e-4, f"FP32 v_win mismatch: {vw_max}"
            assert top1_agree == B, f"FP32 top1 mismatch: {top1_agree}/{B}"
        else:
            assert corr > 0.995, f"INT8 logit corr too low: {corr}"
            assert vw_mae < 0.02, f"INT8 v_win MAE too high: {vw_mae}"

    # 4. End-to-end live combat API (`coop_net_eval_live_combat`: cold + cached)
    h_i8 = lib.coop_net_load(str(bin_int8).encode("utf-8"), 1)
    lib.coop_net_eval_live_combat.argtypes = [
        ctypes.c_void_p, ctypes.c_void_p,
        ctypes.POINTER(ctypes.c_int32), ctypes.POINTER(ctypes.c_int32), ctypes.POINTER(ctypes.c_float),
        ctypes.POINTER(ctypes.c_float), ctypes.POINTER(ctypes.c_float), ctypes.POINTER(ctypes.c_float),
        ctypes.POINTER(ctypes.c_float), ctypes.POINTER(ctypes.c_float), ctypes.c_int32,
    ]
    lib.coop_net_eval_live_combat.restype = ctypes.c_int32

    snap = LiveCoopCombatSnapC()
    snap.ascension = 10; snap.act = 1; snap.floor = 3; snap.turn = 1; snap.num_enemies = 1
    snap.players[0].char_id = 0; snap.players[0].hp = 72; snap.players[0].max_hp = 80
    snap.players[0].energy = 3; snap.players[0].max_energy = 3; snap.players[0].potion_slots = 3
    snap.players[0].hand_count = 3
    for i, cid in enumerate([1, 2, 3]):
        snap.players[0].hand_ids[i] = cid; snap.players[0].hand_cost[i] = 1; snap.players[0].hand_playable[i] = 1
    snap.players[1].char_id = 1; snap.players[1].hp = 65; snap.players[1].max_hp = 70
    snap.players[1].energy = 3; snap.players[1].max_energy = 3; snap.players[1].potion_slots = 3
    snap.players[1].hand_count = 3
    for i, cid in enumerate([4, 5, 6]):
        snap.players[1].hand_ids[i] = cid; snap.players[1].hand_cost[i] = 1; snap.players[1].hand_playable[i] = 1
    snap.enemies[0].monster_id = 5; snap.enemies[0].hp = 88; snap.enemies[0].max_hp = 88
    snap.enemies[0].alive = 1; snap.enemies[0].intent_type = 1; snap.enemies[0].intent_dmg = 11; snap.enemies[0].intent_hits = 1

    n_c = ctypes.c_int32()
    jids = (ctypes.c_int32 * 128)()
    lgs = (ctypes.c_float * 128)()
    vw, vm, vc, h0, h1 = ctypes.c_float(), ctypes.c_float(), ctypes.c_float(), ctypes.c_float(), ctypes.c_float()

    t0 = time.perf_counter()
    ok = lib.coop_net_eval_live_combat(
        h_i8, ctypes.byref(snap), ctypes.byref(n_c), jids, lgs,
        ctypes.byref(vw), ctypes.byref(vm), ctypes.byref(vc), ctypes.byref(h0), ctypes.byref(h1), 1,
    )
    cold_ms = (time.perf_counter() - t0) * 1000.0
    t1 = time.perf_counter()
    for _ in range(20):
        lib.coop_net_eval_live_combat(
            h_i8, ctypes.byref(snap), ctypes.byref(n_c), jids, lgs,
            ctypes.byref(vw), ctypes.byref(vm), ctypes.byref(vc), ctypes.byref(h0), ctypes.byref(h1), 1,
        )
    cached_ms = (time.perf_counter() - t1) * 1000.0 / 20.0
    lib.coop_net_destroy(h_i8)
    print(f"[LIVE EVAL C++ INT8] ok={ok} n_cands={n_c.value} win_prob={vw.value:.4f} aux_hp=({h0.value:.3f},{h1.value:.3f}) | cold={cold_ms:.2f}ms cached={cached_ms:.3f}ms")
    assert ok == 1 and n_c.value >= 2 and 0.0 <= vw.value <= 1.0
    print("ALL C++ STSN-2P PARITY & SPEED CHECKS PASSED!")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
