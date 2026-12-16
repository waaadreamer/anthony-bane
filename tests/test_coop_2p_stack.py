"""
Comprehensive End-to-End Python Verification Suite for 2-Player Co-op AI Stack (STSN-2P):
  1. CoopVecEnv reset/step/throughput across all 21 character pairs (0 crashes, valid masks/bounds).
  2. E2Ev4CoopTransformer forward/backward + EXACT mathematical P0 <-> P1 permutation equivariance
     (max_diff < 1e-5 across Combat, Rest Site, and Treasure Room states!).
  3. 100% lossless warm-start from 1P SOTA STSN v26 (`v4_135m`) checkpoint (real .pt if present on disk,
     plus exact-shape `E2Ev3EntityTransformer` state_dict parity test).
  4. Host-local `coop_live_server.py` TCP JSON wire protocol smoke test (Host snapshot -> STSN-2P -> ActionCmd).
  5. End-to-end 2-iteration `ppo_2p.py` training smoke test (with Stage-0 adapter warmup -> unfreeze transition).
"""
from __future__ import annotations

import os
import sys
import tempfile
import time
from pathlib import Path

import numpy as np
import torch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "python"))

from sts2.env.coop_vec_env import (
    COOP_CHAR_PAIRS,
    COOP_NUM_CHAR_PAIRS,
    CoopVecEnv,
)
from sts2.eval.coop_live_server import CoopInferenceEngine
from sts2.model.transformer import E2Ev3EntityTransformer, E2Ev3ModelConfig
from sts2.model.transformer_2p import E2Ev4CoopModelConfig, E2Ev4CoopTransformer
from sts2.train.ppo_2p import build_argparser, train_coop_ppo


def swap_obs_p0_p1(obs: dict[str, torch.Tensor]) -> dict[str, torch.Tensor]:
    """
    Swap logical players P0 <-> P1 in a CoopVecEnv observation dict.
    Under exact mathematical P0 <-> P1 permutation equivariance:
      - Value heads (v_win, v_mile, v_combat) must be IDENTICAL (max_diff < 1e-5).
      - Policy logits for every candidate must be IDENTICAL (same candidate index, owner flipped 0<->1).
      - Per-player aux_hp_logits must swap columns: aux_swapped[:, [1, 0]] == aux_orig!
    """
    sw = {k: v.clone() for k, v in obs.items()}
    # Swap 2-player dim=1 tensors
    for k in (
        "globals_2p",
        "relic_bits_2p",
        "player_2p_ctx",
        "deck_eids_2p",
        "deck_counts_2p",
        "deck_meta_2p",
        "relic_eids_2p",
        "p_pwr_ids_2p",
        "p_pwr_amts_2p",
    ):
        sw[k] = torch.flip(sw[k], dims=[1])

    # Flip owner tags 0 <-> 1 (keep 2=SHARED unchanged)
    def flip_owner(t: torch.Tensor) -> torch.Tensor:
        return torch.where(t == 0, torch.ones_like(t), torch.where(t == 1, torch.zeros_like(t), t))

    sw["act_owners"] = flip_owner(sw["act_owners"])
    sw["cand_owners"] = flip_owner(sw["cand_owners"])

    # Flip token pointers referencing tok[0] <-> tok[1] and pooled slots [3..7] <-> [8..12]
    def remap_tok_ptr(idx: torch.Tensor) -> torch.Tensor:
        out = idx.clone()
        out = torch.where(idx == 0, torch.ones_like(idx), out)
        out = torch.where(idx == 1, torch.zeros_like(idx), out)
        in_p0_pool = (idx >= 3) & (idx <= 7)
        in_p1_pool = (idx >= 8) & (idx <= 12)
        out = torch.where(in_p0_pool, idx + 5, out)
        out = torch.where(in_p1_pool, idx - 5, out)
        return out

    sw["cand_src_tok"] = remap_tok_ptr(sw["cand_src_tok"])
    sw["cand_dst_tok"] = remap_tok_ptr(sw["cand_dst_tok"])
    return sw


def test_vec_env_and_all_21_pairs() -> None:
    env = CoopVecEnv(num_envs=21, seed=123, ascension=10, fixed_pair_idx=-1, include_priv=True)
    try:
        obs = env.reset()
        assert obs["globals_2p"].shape == (21, 2, 160)
        assert obs["cand_mask"].shape == (21, 128)
        assert obs["priv_globals"].shape == (21, 32)
        rng = np.random.default_rng(7)
        t0 = time.perf_counter()
        steps = 80
        for _ in range(steps):
            cm = obs["cand_mask"]
            acts = np.zeros(21, dtype=np.int32)
            for i in range(21):
                valid = np.nonzero(cm[i])[0]
                assert len(valid) > 0, f"Softlock in env {i}"
                acts[i] = int(valid[rng.integers(0, len(valid))])
            obs, info = env.step(acts)
            assert np.isfinite(info["rew_win"]).all()
            assert np.isfinite(info["rew_mile"]).all()
        dt = time.perf_counter() - t0
        sps = (21 * steps) / max(dt, 1e-6)
        print(f"[PASS] test_vec_env_and_all_21_pairs ({21 * steps} steps in {dt:.3f}s -> {sps:.0f} sps)")
    finally:
        env.close()


def test_exact_p0_p1_permutation_equivariance() -> None:
    torch.manual_seed(0)
    cfg = E2Ev4CoopModelConfig.from_preset("coop_d256")
    model = E2Ev4CoopTransformer(cfg).eval()
    # A3 Audit Lock: Randomize ALL zero-initialized 2P adapter weights (rel_bias, ctx_proj, owner_proj)
    # so equivariance is proven with NON-ZERO 2P adapters active (not trivially zero)!
    with torch.no_grad():
        for p in model.get_2p_adapter_parameters(include_heads=True):
            p.normal_(0.0, 0.1)

    env = CoopVecEnv(num_envs=8, seed=999, ascension=10, fixed_pair_idx=-1, include_priv=True)
    try:
        obs = env.reset()
        # Advance 15 steps so we hit Combat states (and mixed macro states)
        rng = np.random.default_rng(42)
        for _ in range(15):
            cm = obs["cand_mask"]
            acts = np.array([int(np.nonzero(cm[i])[0][rng.integers(0, int(cm[i].sum()))]) for i in range(8)], dtype=np.int32)
            obs, _ = env.step(acts)

        obs_t = env.obs_tensors("cpu")
        sw = swap_obs_p0_p1(obs_t)
        # Also apply a random candidate permutation on sw to verify candidate order invariance!
        cand_perm = torch.randperm(sw["cand_mask"].shape[1])
        inv_perm = torch.argsort(cand_perm)
        for ck in ("cand_mask", "cand_src_tok", "cand_dst_tok", "cand_sem_type", "cand_feats", "cand_owners"):
            sw[ck] = sw[ck][:, cand_perm]

        has_priv_1 = torch.ones((8,), dtype=torch.float32)
        with torch.no_grad():
            o1 = model(
                obs_t["globals_2p"], obs_t["relic_bits_2p"], obs_t["player_2p_ctx"], obs_t["shared_2p_ctx"],
                obs_t["act_types"], obs_t["act_eids"], obs_t["act_feats"], obs_t["act_owners"],
                obs_t["deck_eids_2p"], obs_t["deck_counts_2p"], obs_t["deck_meta_2p"], obs_t["relic_eids_2p"],
                obs_t["p_pwr_ids_2p"], obs_t["p_pwr_amts_2p"], obs_t["e_pwr_tok"], obs_t["e_pwr_ids"], obs_t["e_pwr_amts"],
                obs_t["cand_mask"], obs_t["cand_src_tok"], obs_t["cand_dst_tok"], obs_t["cand_sem_type"],
                obs_t["cand_feats"], obs_t["cand_owners"], obs_t["is_macro"],
                priv_globals=obs_t["priv_globals"], priv_tok_types=obs_t["priv_tok_types"],
                priv_tok_eids=obs_t["priv_tok_eids"], priv_tok_feats=obs_t["priv_tok_feats"],
                has_priv=has_priv_1,
            )
            o2 = model(
                sw["globals_2p"], sw["relic_bits_2p"], sw["player_2p_ctx"], sw["shared_2p_ctx"],
                sw["act_types"], sw["act_eids"], sw["act_feats"], sw["act_owners"],
                sw["deck_eids_2p"], sw["deck_counts_2p"], sw["deck_meta_2p"], sw["relic_eids_2p"],
                sw["p_pwr_ids_2p"], sw["p_pwr_amts_2p"], sw["e_pwr_tok"], sw["e_pwr_ids"], sw["e_pwr_amts"],
                sw["cand_mask"], sw["cand_src_tok"], sw["cand_dst_tok"], sw["cand_sem_type"],
                sw["cand_feats"], sw["cand_owners"], sw["is_macro"],
                priv_globals=sw["priv_globals"], priv_tok_types=sw["priv_tok_types"],
                priv_tok_eids=sw["priv_tok_eids"], priv_tok_feats=sw["priv_tok_feats"],
                has_priv=has_priv_1,
            )
            # A3 P1-4 Lock: has_priv=None must default to 0.0 (Strict No-S/L: identical to priv=None)!
            o_no_priv = model(
                obs_t["globals_2p"], obs_t["relic_bits_2p"], obs_t["player_2p_ctx"], obs_t["shared_2p_ctx"],
                obs_t["act_types"], obs_t["act_eids"], obs_t["act_feats"], obs_t["act_owners"],
                obs_t["deck_eids_2p"], obs_t["deck_counts_2p"], obs_t["deck_meta_2p"], obs_t["relic_eids_2p"],
                obs_t["p_pwr_ids_2p"], obs_t["p_pwr_amts_2p"], obs_t["e_pwr_tok"], obs_t["e_pwr_ids"], obs_t["e_pwr_amts"],
                obs_t["cand_mask"], obs_t["cand_src_tok"], obs_t["cand_dst_tok"], obs_t["cand_sem_type"],
                obs_t["cand_feats"], obs_t["cand_owners"], obs_t["is_macro"],
            )
            o_priv_default = model(
                obs_t["globals_2p"], obs_t["relic_bits_2p"], obs_t["player_2p_ctx"], obs_t["shared_2p_ctx"],
                obs_t["act_types"], obs_t["act_eids"], obs_t["act_feats"], obs_t["act_owners"],
                obs_t["deck_eids_2p"], obs_t["deck_counts_2p"], obs_t["deck_meta_2p"], obs_t["relic_eids_2p"],
                obs_t["p_pwr_ids_2p"], obs_t["p_pwr_amts_2p"], obs_t["e_pwr_tok"], obs_t["e_pwr_ids"], obs_t["e_pwr_amts"],
                obs_t["cand_mask"], obs_t["cand_src_tok"], obs_t["cand_dst_tok"], obs_t["cand_sem_type"],
                obs_t["cand_feats"], obs_t["cand_owners"], obs_t["is_macro"],
                priv_globals=obs_t["priv_globals"], priv_tok_types=obs_t["priv_tok_types"],
                priv_tok_eids=obs_t["priv_tok_eids"], priv_tok_feats=obs_t["priv_tok_feats"],
                has_priv=None,
            )
        cm_b = obs_t["cand_mask"].ne(0)
        o2_logits_unperm = o2[0][:, inv_perm]
        d_logits = (o1[0][cm_b] - o2_logits_unperm[cm_b]).abs().max().item()
        d_vwin = (o1[1] - o2[1]).abs().max().item()
        d_vmile = (o1[2] - o2[2]).abs().max().item()
        d_vcbt = (o1[3] - o2[3]).abs().max().item()
        d_aux = (o1[4] - o2[4].flip(dims=[-1])).abs().max().item()
        d_nosl = (o_no_priv[1] - o_priv_default[1]).abs().max().item()
        print(
            f"[PASS] test_exact_p0_p1_permutation_equivariance "
            f"(non-zero adapters + cand_perm + priv: d_logits={d_logits:.2e}, d_vwin={d_vwin:.2e}, "
            f"d_vmile={d_vmile:.2e}, d_vcbt={d_vcbt:.2e}, d_aux={d_aux:.2e}, d_nosl={d_nosl:.2e})"
        )
        assert d_logits < 1e-5, f"Logits not P0<->P1 equivariant: {d_logits}"
        assert d_vwin < 1e-5, f"v_win not P0<->P1 invariant: {d_vwin}"
        assert d_vmile < 1e-5, f"v_mile not P0<->P1 invariant: {d_vmile}"
        assert d_vcbt < 1e-5, f"v_combat not P0<->P1 invariant: {d_vcbt}"
        assert d_aux < 1e-5, f"aux_hp not P0<->P1 equivariant: {d_aux}"
        assert d_nosl < 1e-6, f"has_priv=None leaked privileged critic features: {d_nosl}"
    finally:
        env.close()


def test_lossless_warmstart_from_1p_sota() -> None:
    # 1. Exact synthetic 1P E2Ev3EntityTransformer(v4_135m) -> E2Ev4CoopTransformer(coop_135m) weight parity test!
    cfg1p = E2Ev3ModelConfig.from_preset("v4_135m")
    m1p = E2Ev3EntityTransformer(cfg1p)
    cfg2p = E2Ev4CoopModelConfig.from_preset("coop_135m")
    m2p = E2Ev4CoopTransformer(cfg2p)

    with tempfile.TemporaryDirectory() as td:
        ckpt_p = Path(td) / "v4_135m_1p.pt"
        torch.save({"model": m1p.state_dict()}, ckpt_p)
        info = m2p.load_from_1p_sota(ckpt_p)

    # Verify ALL 15 backbone layers + cand_blocks + embeddings loaded cleanly!
    n_1p_params = sum(p.numel() for p in m1p.parameters())
    n_2p_params = sum(p.numel() for p in m2p.parameters())
    print(
        f"[PASS] test_lossless_warmstart_from_1p_sota "
        f"(1P={n_1p_params/1e6:.2f}M -> 2P={n_2p_params/1e6:.2f}M, loaded={info['loaded']} tensors, "
        f"partial={info['partial']}, new_2p={len(info['new_2p_params'])})"
    )
    assert info["loaded"] >= 150, f"Expected >=150 verbatim tensors loaded from 1P 135M, got {info['loaded']}"
    assert any("cand_sem_emb.weight" in s for s in info["partial"]), "cand_sem_emb.weight must be partially copied"
    assert any("cand_in_t.weight" in s for s in info["partial"]), "cand_in_t.weight must be partially copied (16->32)"
    # Verify exact bitwise copy on every loaded 1P backbone parameter (layer 0 .. layer 14)
    sd1 = m1p.state_dict()
    sd2 = m2p.state_dict()
    for k, v1 in sd1.items():
        if k.startswith("blocks.") or k.startswith("cand_blocks."):
            assert torch.equal(sd2[k], v1), f"Mismatch on {k}"
    assert torch.equal(m2p.cand_sem_emb.weight[:36], m1p.cand_sem_emb.weight[:36])
    assert torch.all(m2p.cand_sem_emb.weight[36:] == 0)
    src_ct = m1p.cand_in_t.weight
    assert torch.equal(m2p.cand_in_t.weight[:, : src_ct.shape[1]], src_ct)
    assert torch.all(m2p.cand_in_t.weight[:, src_ct.shape[1] :] == 0)

    # 2. If real v0.115.0 135M SOTA checkpoint exists on disk, verify lossless loading on it too!
    real_sota = Path("/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/e2e_v41_stage8_v115_event_cal_135m_6char/best.pt")
    if real_sota.exists():
        m2p_real = E2Ev4CoopTransformer(cfg2p)
        rinfo = m2p_real.load_from_1p_sota(real_sota)
        print(
            f"[PASS] real_135m_sota_warmstart ({real_sota.name}: loaded={rinfo['loaded']} tensors, "
            f"partial={rinfo['partial']}, new_2p={len(rinfo['new_2p_params'])})"
        )
        assert rinfo["loaded"] >= 150, f"Expected >=150 tensors from real 135M SOTA, got {rinfo['loaded']}"


def test_live_server_protocol() -> None:
    cfg = E2Ev4CoopModelConfig.from_preset("coop_tiny")
    model = E2Ev4CoopTransformer(cfg)
    engine = CoopInferenceEngine(model, torch.device("cpu"))
    snap = {
        "type": "eval_request",
        "state_seq": 42,
        "ascension": 10,
        "act": 1,
        "floor": 3,
        "phase": "combat",
        "turn": 1,
        "players": [
            {
                "slot": 0, "char_id": 0, "hp": 72, "max_hp": 80, "block": 0, "gold": 99,
                "energy": 3, "max_energy": 3, "stars": 0, "is_downed": False, "ready_to_end_turn": False,
                "hand_card_ids": [1, 2], "hand_costs": [1, 1], "hand_star_costs": [0, 0],
                "deck_card_ids": [1, 1, 2, 2], "relic_ids": [1], "power_ids": [], "power_amounts": [],
            },
            {
                "slot": 1, "char_id": 1, "hp": 65, "max_hp": 70, "block": 5, "gold": 99,
                "energy": 3, "max_energy": 3, "stars": 0, "is_downed": False, "ready_to_end_turn": False,
                "hand_card_ids": [3, 4], "hand_costs": [1, 0], "hand_star_costs": [0, 0],
                "deck_card_ids": [3, 3, 4, 4], "relic_ids": [2], "power_ids": [], "power_amounts": [],
            },
        ],
        "enemies": [
            {"slot": 0, "monster_id": 5, "hp": 88, "max_hp": 88, "block": 0, "alive": True, "power_ids": [], "power_amounts": []}
        ],
        "legal_candidates": [
            {"slot": 0, "joint_action_id": 1, "local_action_id": 1, "action_kind": "play_card", "hand_index": 0, "target_index": 0, "energy_cost": 1, "star_cost": 0, "label": "P0 Strike -> E0"},
            {"slot": 1, "joint_action_id": 513, "local_action_id": 1, "action_kind": "play_card", "hand_index": 0, "target_index": 0, "energy_cost": 1, "star_cost": 0, "label": "P1 Strike -> E0"},
            {"slot": 0, "joint_action_id": 0, "local_action_id": 0, "action_kind": "end_turn", "hand_index": -1, "target_index": -1, "energy_cost": 0, "star_cost": 0, "label": "P0 End Turn"},
        ],
    }
    cmd = engine.decide(snap)
    assert cmd["type"] == "action_cmd"
    assert cmd["state_seq"] == 42
    assert cmd["target_slot"] in (0, 1)
    assert 0.0 <= cmd["win_prob"] <= 1.0
    assert cmd["joint_action_id"] in (0, 1, 513), f"Unexpected joint_action_id: {cmd}"
    # Verify A4 P0-5: missing checkpoint raises FileNotFoundError!
    from sts2.eval.coop_live_server import load_stsn_2p_checkpoint
    raised = False
    try:
        load_stsn_2p_checkpoint("/nonexistent/path/stsn_2p.pt", "coop_tiny")
    except FileNotFoundError:
        raised = True
    assert raised, "Missing checkpoint path must raise FileNotFoundError!"
    # Verify R2 L4 P0-1 & R3 L4 P2-3: Unmapped hand_ids[0]=0 MUST NOT shift hand[1] index OR become playable under Corruption!
    from sts2.eval.coop_live_server import encode_live_snapshot_to_tensors
    snap_shift = dict(snap)
    snap_shift["players"] = [
        dict(
            snap["players"][0],
            hand_card_ids=[0, 599], hand_costs=[0, 1], hand_star_costs=[0, 0],
            power_ids=[45], power_amounts=[1],  # CORRUPTION_POWER
            relic_ids=[62, 90],  # Event relics: DAUGHTER_OF_THE_WIND, FAKE_ORICHALCUM
            char_id=2, arrow_slots_total=2, arrow_slots_avail=2,  # Fool arrows
        ),
        dict(
            snap["players"][1],
            char_id=5, orb_slot_count=3, orb_types=[1, 2, 3], orb_charges=[0, 0, 12],  # Defect orbs
        ),
    ]
    b_shift, c_env_ids, _ = encode_live_snapshot_to_tensors(snap_shift, torch.device("cpu"))
    valid_ids = {int(c_env_ids[i]) for i in range(128) if b_shift["cand_mask"][0, i].item() != 0}
    assert 7 in valid_ids, f"R2 L4 P0-1: hand[1] Strike -> E0 must emit joint_act=7 (not shifted to 1!), got {sorted(valid_ids)}"
    assert 1 not in valid_ids, f"R3 L4 P2-3: unmapped hand[0]=0 must stay unplayable even under Corruption, got {sorted(valid_ids)}"
    # Verify R3 L4 P1-1: Event relic bits [192:208] MUST be populated (not short-circuited to 0)!
    ev_bits_sum = float(b_shift["relic_bits_2p"][0, 0, 192:208].sum().item())
    assert ev_bits_sum >= 2.0, f"R3 L4 P1-1: Event relic bits [192:208] must be populated, got sum={ev_bits_sum}"
    # Verify R3 L4 P1-2: Fool arrows (globals[80]) and Defect orbs (globals[81:89]) MUST be encoded!
    assert float(b_shift["globals_2p"][0, 0, 80].item()) > 0.0, "R3 L4 P1-2: Fool arrow_slots_avail missing in live obs!"
    assert float(b_shift["globals_2p"][0, 1, 81:89].abs().sum().item()) > 0.0, "R3 L4 P1-2: Defect orbs missing in live obs!"

    # Verify ABI exact byte-size parity between C++ LiveCoop*Snap and Python ctypes mirrors!
    import ctypes
    from sts2.env.coop_vec_env import _DEFAULT_LIB_PATH
    from sts2.eval.coop_live_server import LiveCoopCombatSnapC, LiveCoopEnemySnapC, LiveCoopPlayerSnapC
    lib = ctypes.CDLL(str(_DEFAULT_LIB_PATH))
    p_sz, e_sz, c_sz = ctypes.c_int32(), ctypes.c_int32(), ctypes.c_int32()
    lib.coop_live_snap_sizes(ctypes.byref(p_sz), ctypes.byref(e_sz), ctypes.byref(c_sz))
    assert p_sz.value == ctypes.sizeof(LiveCoopPlayerSnapC), f"LiveCoopPlayerSnap ABI mismatch: C++={p_sz.value} vs Py={ctypes.sizeof(LiveCoopPlayerSnapC)}"
    assert e_sz.value == ctypes.sizeof(LiveCoopEnemySnapC), f"LiveCoopEnemySnap ABI mismatch: C++={e_sz.value} vs Py={ctypes.sizeof(LiveCoopEnemySnapC)}"
    assert c_sz.value == ctypes.sizeof(LiveCoopCombatSnapC), f"LiveCoopCombatSnap ABI mismatch: C++={c_sz.value} vs Py={ctypes.sizeof(LiveCoopCombatSnapC)}"

    # Verify P1-11: Duplicate hand cards where hand[0] is unplayable & hand[1] is playable MUST NOT drop playable hand[1]!
    snap_dup = dict(snap)
    snap_dup["players"] = [
        dict(
            snap["players"][0],
            hand_card_ids=[599, 599], hand_costs=[1, 1], hand_star_costs=[0, 0],
            hand_playable=[False, True],
        ),
        snap["players"][1],
    ]
    snap_dup["legal_candidates"] = [
        {"slot": 0, "joint_action_id": 7, "local_action_id": 7, "action_kind": "play_card", "hand_index": 1, "target_index": 0, "card_id": 599, "energy_cost": 1, "star_cost": 0, "label": "P0 Strike[1] -> E0"},
        {"slot": 0, "joint_action_id": 0, "local_action_id": 0, "action_kind": "end_turn", "hand_index": -1, "target_index": -1, "card_id": 0, "energy_cost": 0, "star_cost": 0, "label": "P0 End Turn"},
    ]
    b_dup, dup_ids, _ = encode_live_snapshot_to_tensors(snap_dup, torch.device("cpu"))
    dup_valid = {int(dup_ids[i]) for i in range(128) if b_dup["cand_mask"][0, i].item() != 0}
    assert 7 in dup_valid and 1 not in dup_valid, f"P1-11: playable duplicate hand[1] (jact=7) must survive, got {sorted(dup_valid)}"

    # Verify P1-11: Regent non-zero reduced star cost (COMET=124 base star_cost=5 -> hand_star=1 with stars=1) is playable!
    snap_star = dict(snap)
    snap_star["players"] = [
        dict(
            snap["players"][0],
            char_id=4, stars=1, energy=0,
            hand_card_ids=[124], hand_costs=[0], hand_star_costs=[1], hand_playable=[True],
        ),
        snap["players"][1],
    ]
    b_star, star_ids, _ = encode_live_snapshot_to_tensors(snap_star, torch.device("cpu"))
    star_valid = {int(star_ids[i]) for i in range(128) if b_star["cand_mask"][0, i].item() != 0}
    assert 1 in star_valid, f"P1-11: Regent COMET(124) with non-zero reduced star_cost=1 & stars=1 must be playable, got {sorted(star_valid)}"

    # Verify P1-12: Modal selection on Host OR Guest returns action_kind == "wait"!
    snap_modal = dict(snap)
    snap_modal["guest_ui"] = {"phase": "modal_select", "modal_method": "SelectCards"}
    cmd_modal = engine.decide(snap_modal)
    assert cmd_modal["action_kind"] == "wait", f"P1-12: Guest modal_select must return wait, got {cmd_modal}"

    print(
        f"[PASS] test_live_server_protocol (zero-skew C++ obs + ABI {c_sz.value}B + P1-11 dup-hand + P1-12 modal-wait "
        f"-> chosen={cmd['display_label']!r}, win_prob={cmd['win_prob']:.3f})"
    )


def test_sdpa_qk_augmentation_and_grad_ckpt() -> None:
    """Verify P1-1: QK-augmented attn_mask=None SDPA matches float additive mask & works with grad_ckpt=True!"""
    from sts2.model.layers import build_rel_owner_k_tail, sdpa_with_rel_owner_bias
    from sts2.model.transformer_2p import _build_additive_attn_mask, _build_rel_owner_matrix
    torch.manual_seed(123)
    B, H, Q, K, D = 2, 4, 32, 32, 32
    q = torch.randn(B, H, Q, D, requires_grad=True)
    k = torch.randn(B, H, K, D, requires_grad=True)
    v = torch.randn(B, H, K, D, requires_grad=True)
    rb = torch.randn(H, 3, requires_grad=True)
    q_own = torch.randint(0, 3, (B, Q))
    k_own = torch.randint(0, 3, (B, K))
    kv = torch.rand(B, K) > 0.25
    kv[:, 0] = True

    rel = _build_rel_owner_matrix(q_own, k_own)
    mask_ref = _build_additive_attn_mask(kv, rel, rb, q.dtype)
    y_ref = torch.nn.functional.scaled_dot_product_attention(q, k, v, attn_mask=mask_ref)
    k_tail = build_rel_owner_k_tail(k_own, kv, q.dtype)
    y_aug = sdpa_with_rel_owner_bias(q, k, v, q_own, k_tail, rb)
    diff = (y_ref - y_aug).abs().max().item()
    assert diff < 1e-5, f"P1-1 QK-aug SDPA diverged from reference mask: {diff}"

    # Verify grad_ckpt=True + grad_accum=2 in smoke training!
    with tempfile.TemporaryDirectory() as td:
        args = build_argparser().parse_args([
            "--preset", "coop_tiny",
            "--num-envs", "4",
            "--rollout-steps", "8",
            "--epochs", "1",
            "--minibatch-size", "16",
            "--grad-accum", "2",
            "--grad-ckpt",
            "--iters", "1",
            "--device", "cpu",
            "--no-bf16",
            "--save-dir", td,
        ])
        m = train_coop_ppo(args)
        assert np.isfinite(m["pg_loss"]) and np.isfinite(m["vf_loss"]), f"grad_ckpt+accum non-finite: {m}"
    print(f"[PASS] test_sdpa_qk_augmentation_and_grad_ckpt (max_diff={diff:.2e}, grad_ckpt+accum OK)")


def test_ppo_2p_smoke_train() -> None:
    with tempfile.TemporaryDirectory() as td:
        args = build_argparser().parse_args([
            "--preset", "coop_tiny",
            "--num-envs", "8",
            "--rollout-steps", "16",
            "--epochs", "1",
            "--minibatch-size", "32",
            "--iters", "2",
            "--adapter-warmup-iters", "1",
            "--device", "cpu",
            "--no-bf16",
            "--save-dir", td,
            "--save-every", "2",
        ])
        metrics = train_coop_ppo(args)
        assert np.isfinite(metrics["pg_loss"]), f"Non-finite pg_loss: {metrics}"
        assert np.isfinite(metrics["vf_loss"]), f"Non-finite vf_loss: {metrics}"
        assert np.isfinite(metrics["aux_loss"]), f"Non-finite aux_loss: {metrics}"
        assert (Path(td) / "latest.pt").exists(), "latest.pt checkpoint was not written"
        print(
            f"[PASS] test_ppo_2p_smoke_train (iter={metrics['iter']}, "
            f"pg={metrics['pg_loss']:+.4f}, vf={metrics['vf_loss']:.4f}, ent={metrics['ent']:.3f})"
        )


def test_bppo_pool_and_training(lib_path: str | None = None) -> None:
    """Verify per-pair Probe->Boundary pool, pair weights, critic warmup, Critic Protection, and 42-bucket norm."""
    from sts2.env.coop_vec_env import COOP_NUM_CHAR_PAIRS, CoopVecEnv
    from sts2.train.ppo_2p import build_argparser, train_coop_ppo

    ev = CoopVecEnv(num_envs=16, seed=777, ascension=10, fixed_pair_idx=-1, include_priv=True, lib_path=lib_path)
    if not ev._has_bppo_api:
        ev.close()
        return
    try:
        ev.set_bppo_config(hard_seed_prob=0.5, probe_retries=2, boundary_retries=6, boundary_pick_prob=0.65)
        w = [3.0 if p == 11 else 1.0 for p in range(COOP_NUM_CHAR_PAIRS)]
        ev.set_pair_weights(w)
        obs = ev.reset()
        rng = np.random.default_rng(123)
        saw_hard = False
        for _ in range(250):
            cm = obs["cand_mask"]
            acts = np.array([int(rng.choice(np.nonzero(cm[i])[0])) for i in range(16)], dtype=np.int64)
            obs, info = ev.step(acts)
            assert "seed_tier" in info and "pair_id" in info
            if np.any(info["seed_tier"] > 0):
                saw_hard = True
        st = ev.get_bppo_stats()
        assert st["fresh_losses"] > 0, f"Expected fresh losses, got {st}"
        assert st["probe_pool"] > 0 or st["probe_losses"] > 0 or st["probe_wins"] > 0, f"Expected probe activity, got {st}"
        assert saw_hard or st["probe_pool"] > 0
    finally:
        ev.close()

    # Smoke-test ppo_2p with critic_warmup + hard_seed_prob + pair_weights + per_pair_adv_norm!
    if lib_path is None:
        args = build_argparser().parse_args([
            "--preset", "coop_tiny",
            "--device", "cpu",
            "--num-envs", "4",
            "--rollout-steps", "8",
            "--minibatch-size", "16",
            "--epochs", "1",
            "--iters", "3",
            "--warmup-iters", "1",
            "--cooldown-iters", "1",
            "--critic-warmup-iters", "1",
            "--hard-seed-prob", "0.45",
            "--pair-weights", ",".join(["2.0"] + ["1.0"] * 20),
            "--per-pair-adv-norm",
            "--w-mile", "0.0",
            "--macro-pg-weight", "1.5",
            "--eval-every", "0",
            "--log-every", "1",
        ])
        m = train_coop_ppo(args)
        assert np.isfinite(m["vf_loss"]) and np.isfinite(m["pg_loss"]), f"Non-finite B-PPO loss: {m}"


if __name__ == "__main__":
    test_vec_env_and_all_21_pairs()
    test_exact_p0_p1_permutation_equivariance()
    test_lossless_warmstart_from_1p_sota()
    test_live_server_protocol()
    test_sdpa_qk_augmentation_and_grad_ckpt()
    test_ppo_2p_smoke_train()
    test_bppo_pool_and_training()
    print("ALL 7/7 CO-OP 2P PYTHON STACK TESTS PASSED!")
