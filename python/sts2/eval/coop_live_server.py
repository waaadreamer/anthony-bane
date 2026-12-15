"""
Host-local STSN-2P TCP Inference Server for 2-Player Co-op Live MOD.

Zero Train/Serve Skew Architecture (A4 P0-1):
  - Calls `libsts2_coop_env.so::coop_encode_live_combat_obs(...)` directly via ctypes,
    so live Host combat snapshots are encoded by the EXACT same C++ `encode_coop_obs(...)`
    pipeline used during RL training!
  - Masks policy logits strictly onto the verified live legal candidates reported by STS2
    via exact `joint_action_id` matching (`cand_env_act_id`).

Speaks newline-delimited JSON protocol (`CoopProtocol.cs`) over persistent TCP connections:
  - Input:  `CoopHostSnapshot` (extracted on Host from STS2 lockstep memory + Guest UI heartbeat)
  - Output: `CoopActionCmdMsg` (centralized STSN-2P decision targeting either Host slot 0 or Guest slot 1)

Usage:
  python -m sts2.eval.coop_live_server --ckpt <stsn_2p.pt> --port 28766
"""
from __future__ import annotations

import argparse
import ctypes
import json
import socketserver
import threading
from pathlib import Path
from typing import Any

import numpy as np
import torch

from sts2.env.coop_vec_env import (
    COOP_CAND_F,
    COOP_GLOBAL_F,
    COOP_MAX_ACTIVE,
    COOP_MAX_CANDS,
    COOP_MAX_DECK_BAG,
    COOP_MAX_ENEMIES,
    COOP_MAX_POWERS,
    COOP_MAX_RELIC_BAG,
    COOP_PLAYER_CTX_F,
    COOP_RELIC_BITS,
    COOP_SHARED_CTX_F,
    COOP_TOKEN_F,
    _DEFAULT_LIB_PATH,
)
from sts2.model.transformer_2p import E2Ev4CoopModelConfig, E2Ev4CoopTransformer


# Exact ctypes mirrors of LiveCoopCombatSnap in cpp/src/coop_env_c_api.cpp!
class LiveCoopPlayerSnapC(ctypes.Structure):
    _fields_ = [
        ("char_id", ctypes.c_uint8),
        ("is_downed", ctypes.c_uint8),
        ("ready_to_end_turn", ctypes.c_uint8),
        ("potion_slots", ctypes.c_uint8),
        ("hp", ctypes.c_int16),
        ("max_hp", ctypes.c_int16),
        ("block", ctypes.c_int16),
        ("gold", ctypes.c_int16),
        ("energy", ctypes.c_int16),
        ("max_energy", ctypes.c_int16),
        ("stars", ctypes.c_int16),
        ("osty_hp", ctypes.c_int16),
        ("osty_max_hp", ctypes.c_int16),
        ("hand_count", ctypes.c_uint8),
        ("draw_count", ctypes.c_uint8),
        ("discard_count", ctypes.c_uint8),
        ("deck_count", ctypes.c_uint8),
        ("relic_count", ctypes.c_uint8),
        ("power_count", ctypes.c_uint8),
        ("osty_alive", ctypes.c_uint8),
        ("arrow_slots_total", ctypes.c_uint8),
        ("arrow_slots_avail", ctypes.c_uint8),
        ("orb_slot_count", ctypes.c_uint8),
        ("orb_count", ctypes.c_uint8),
        ("exhaust_count", ctypes.c_uint8),
        ("hand_ids", ctypes.c_int16 * 10),
        ("hand_upg", ctypes.c_uint8 * 10),
        ("hand_cost", ctypes.c_int8 * 10),
        ("hand_star", ctypes.c_int8 * 10),
        ("hand_playable", ctypes.c_uint8 * 10),
        ("draw_ids", ctypes.c_int16 * 64),
        ("draw_upg", ctypes.c_uint8 * 64),
        ("discard_ids", ctypes.c_int16 * 64),
        ("discard_upg", ctypes.c_uint8 * 64),
        ("exhaust_ids", ctypes.c_int16 * 64),
        ("exhaust_upg", ctypes.c_uint8 * 64),
        ("deck_ids", ctypes.c_int16 * 80),
        ("deck_upg", ctypes.c_uint8 * 80),
        ("relic_ids", ctypes.c_int16 * 40),
        ("potion_ids", ctypes.c_int16 * 10),
        ("power_ids", ctypes.c_int16 * 20),
        ("power_amts", ctypes.c_int16 * 20),
        ("orb_types", ctypes.c_uint8 * 10),
        ("orb_charges", ctypes.c_int16 * 10),
    ]


class LiveCoopEnemySnapC(ctypes.Structure):
    _fields_ = [
        ("monster_id", ctypes.c_int16),
        ("hp", ctypes.c_int16),
        ("max_hp", ctypes.c_int16),
        ("block", ctypes.c_int16),
        ("intent_dmg", ctypes.c_int16),
        ("alive", ctypes.c_uint8),
        ("intent_type", ctypes.c_uint8),
        ("intent_hits", ctypes.c_uint8),
        ("power_count", ctypes.c_uint8),
        ("power_ids", ctypes.c_int16 * 20),
        ("power_amts", ctypes.c_int16 * 20),
    ]


class LiveCoopCombatSnapC(ctypes.Structure):
    _fields_ = [
        ("ascension", ctypes.c_uint8),
        ("act", ctypes.c_uint8),
        ("floor", ctypes.c_uint8),
        ("turn", ctypes.c_uint8),
        ("num_enemies", ctypes.c_uint8),
        ("room_type", ctypes.c_uint8),
        ("biome", ctypes.c_uint8),
        ("act_boss_idx", ctypes.c_uint8 * 2),
        ("_pad1", ctypes.c_uint8),
        ("players", LiveCoopPlayerSnapC * 2),
        ("enemies", LiveCoopEnemySnapC * 6),
    ]


_LIVE_ENCODER_FN: Any = None


def _get_live_encoder_fn() -> Any:
    global _LIVE_ENCODER_FN
    if _LIVE_ENCODER_FN is not None:
        return _LIVE_ENCODER_FN
    if not _DEFAULT_LIB_PATH.exists():
        raise FileNotFoundError(
            f"{_DEFAULT_LIB_PATH.name} not found at {_DEFAULT_LIB_PATH}; "
            "run `make build/libsts2_coop_env.so` (Linux/macOS) or `mod/deploy/build_coop_env_win.ps1` (Windows)."
        )
    lib = ctypes.CDLL(str(_DEFAULT_LIB_PATH))
    fn = lib.coop_encode_live_combat_obs
    fn.argtypes = [
        ctypes.POINTER(LiveCoopCombatSnapC),
        ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p,
        ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p,
        ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p,
        ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p,
        ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p,
        ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p,
    ]
    fn.restype = None
    _LIVE_ENCODER_FN = fn
    return fn


def _build_live_c_snap(snap: dict[str, Any]) -> LiveCoopCombatSnapC:
    cs = LiveCoopCombatSnapC()
    cs.ascension = max(0, min(20, int(snap.get("ascension", 0))))
    cs.act = max(1, min(3, int(snap.get("act", 1))))
    cs.floor = max(0, min(60, int(snap.get("floor", 0))))
    cs.turn = max(1, min(255, int(snap.get("turn", 1))))
    cs.room_type = max(0, min(2, int(snap.get("room_type", 0))))
    cs.biome = max(0, min(3, int(snap.get("biome", 0))))
    boss_idx = snap.get("act_boss_idx", [0, 0])
    cs.act_boss_idx[0] = max(0, min(255, int(boss_idx[0]))) if len(boss_idx) > 0 else 0
    cs.act_boss_idx[1] = max(0, min(255, int(boss_idx[1]))) if len(boss_idx) > 1 else 0

    players = snap.get("players", [])
    for s in range(min(2, len(players))):
        p = players[s]
        dst = cs.players[s]
        dst.char_id = max(0, min(5, int(p.get("char_id", 0))))
        dst.is_downed = 1 if p.get("is_downed", False) else 0
        dst.ready_to_end_turn = 1 if p.get("ready_to_end_turn", False) else 0
        pots = p.get("potion_ids", [])
        dst.potion_slots = max(1, min(10, len(pots) if pots else 3))
        dst.hp = max(0, min(30000, int(p.get("hp", 0))))
        dst.max_hp = max(1, min(30000, int(p.get("max_hp", 1))))
        dst.block = max(0, min(30000, int(p.get("block", 0))))
        dst.gold = max(0, min(30000, int(p.get("gold", 0))))
        dst.energy = max(0, min(99, int(p.get("energy", 0))))
        dst.max_energy = max(1, min(99, int(p.get("max_energy", 3))))
        dst.stars = max(0, min(255, int(p.get("stars", 0))))
        dst.osty_alive = 1 if p.get("osty_alive", False) else 0
        dst.osty_hp = max(0, min(30000, int(p.get("osty_hp", 0))))
        dst.osty_max_hp = max(0, min(30000, int(p.get("osty_max_hp", 0))))
        dst.arrow_slots_total = max(0, min(20, int(p.get("arrow_slots_total", 0))))
        dst.arrow_slots_avail = max(0, min(dst.arrow_slots_total, int(p.get("arrow_slots_avail", 0))))
        dst.orb_slot_count = max(0, min(10, int(p.get("orb_slot_count", 0))))
        o_types = p.get("orb_types", [])
        o_charges = p.get("orb_charges", [])
        noc = min(10, len(o_types))
        dst.orb_count = noc
        for i in range(noc):
            dst.orb_types[i] = max(0, min(5, int(o_types[i])))
            dst.orb_charges[i] = max(0, min(30000, int(o_charges[i]))) if i < len(o_charges) else 0

        h_ids = p.get("hand_card_ids", [])
        h_upg = p.get("hand_upgraded", [])
        h_cost = p.get("hand_costs", [])
        h_star = p.get("hand_star_costs", [])
        h_play = p.get("hand_playable", None)
        nh = min(10, len(h_ids))
        dst.hand_count = nh
        for i in range(nh):
            dst.hand_ids[i] = int(h_ids[i])
            dst.hand_upg[i] = 1 if (i < len(h_upg) and h_upg[i]) else 0
            dst.hand_cost[i] = max(-2, min(99, int(h_cost[i]))) if i < len(h_cost) else -1
            dst.hand_star[i] = max(-1, min(99, int(h_star[i]))) if i < len(h_star) else -1
            dst.hand_playable[i] = (1 if h_play[i] else 0) if (h_play is not None and i < len(h_play)) else 1

        dr_ids = p.get("draw_card_ids", [])
        dr_upg = p.get("draw_upgraded", [])
        ndr = min(64, len(dr_ids))
        dst.draw_count = ndr
        for i in range(ndr):
            dst.draw_ids[i] = int(dr_ids[i])
            dst.draw_upg[i] = 1 if (i < len(dr_upg) and dr_upg[i]) else 0

        di_ids = p.get("discard_card_ids", [])
        di_upg = p.get("discard_upgraded", [])
        ndi = min(64, len(di_ids))
        dst.discard_count = ndi
        for i in range(ndi):
            dst.discard_ids[i] = int(di_ids[i])
            dst.discard_upg[i] = 1 if (i < len(di_upg) and di_upg[i]) else 0

        ex_ids = p.get("exhaust_card_ids", [])
        ex_upg = p.get("exhaust_upgraded", [])
        nex = min(64, len(ex_ids))
        dst.exhaust_count = nex
        for i in range(nex):
            dst.exhaust_ids[i] = int(ex_ids[i])
            dst.exhaust_upg[i] = 1 if (i < len(ex_upg) and ex_upg[i]) else 0

        dk_ids = p.get("deck_card_ids", [])
        dk_upg = p.get("deck_upgraded", [])
        ndk = min(80, len(dk_ids))
        dst.deck_count = ndk
        for i in range(ndk):
            dst.deck_ids[i] = int(dk_ids[i])
            dst.deck_upg[i] = 1 if (i < len(dk_upg) and dk_upg[i]) else 0

        r_ids = p.get("relic_ids", [])
        nr = min(40, len(r_ids))
        dst.relic_count = nr
        for i in range(nr):
            dst.relic_ids[i] = int(r_ids[i])

        for i in range(min(10, len(pots))):
            dst.potion_ids[i] = int(pots[i])

        p_ids = p.get("power_ids", [])
        p_amts = p.get("power_amounts", [])
        npw = min(20, len(p_ids), len(p_amts))
        dst.power_count = npw
        for i in range(npw):
            dst.power_ids[i] = int(p_ids[i])
            dst.power_amts[i] = max(-32000, min(32000, int(p_amts[i])))

    enemies = snap.get("enemies", [])
    ne = min(6, len(enemies))
    cs.num_enemies = ne
    for ei in range(ne):
        e = enemies[ei]
        edst = cs.enemies[ei]
        edst.monster_id = int(e.get("monster_id", 0))
        edst.hp = max(0, min(30000, int(e.get("hp", 0))))
        edst.max_hp = max(1, min(30000, int(e.get("max_hp", 1))))
        edst.block = max(0, min(30000, int(e.get("block", 0))))
        edst.alive = 1 if e.get("alive", True) else 0
        edst.intent_dmg = max(0, min(30000, int(e.get("intent_damage", 0))))
        edst.intent_hits = max(0, min(255, int(e.get("intent_hits", 0))))
        # Default intent_type: INTENT_ATTACK(1) if intent_dmg > 0 else INTENT_UNKNOWN(9)
        default_it = 1 if edst.intent_dmg > 0 else 9
        edst.intent_type = max(0, min(9, int(e.get("intent_type", default_it))))
        e_pids = e.get("power_ids", [])
        e_pamts = e.get("power_amounts", [])
        epw = min(20, len(e_pids), len(e_pamts))
        edst.power_count = epw
        for j in range(epw):
            edst.power_ids[j] = int(e_pids[j])
            edst.power_amts[j] = max(-32000, min(32000, int(e_pamts[j])))

    return cs


def encode_live_snapshot_to_tensors(
    snap: dict[str, Any],
    device: torch.device,
) -> tuple[dict[str, torch.Tensor], np.ndarray, list[dict[str, Any]]]:
    """Encode live Host combat JSON via EXACT C++ `encode_coop_obs` (zero train/serve skew!)."""
    fn = _get_live_encoder_fn()
    c_snap = _build_live_c_snap(snap)

    globals_2p = np.zeros((1, 2, COOP_GLOBAL_F), dtype=np.float32)
    relic_bits_2p = np.zeros((1, 2, COOP_RELIC_BITS), dtype=np.float32)
    player_2p_ctx = np.zeros((1, 2, COOP_PLAYER_CTX_F), dtype=np.float32)
    shared_2p_ctx = np.zeros((1, COOP_SHARED_CTX_F), dtype=np.float32)

    act_types = np.zeros((1, COOP_MAX_ACTIVE), dtype=np.int32)
    act_eids = np.zeros((1, COOP_MAX_ACTIVE), dtype=np.int32)
    act_feats = np.zeros((1, COOP_MAX_ACTIVE, COOP_TOKEN_F), dtype=np.float32)
    act_owners = np.zeros((1, COOP_MAX_ACTIVE), dtype=np.uint8)

    deck_eids_2p = np.zeros((1, 2, COOP_MAX_DECK_BAG), dtype=np.int32)
    deck_counts_2p = np.zeros((1, 2, COOP_MAX_DECK_BAG, 3), dtype=np.uint8)
    deck_meta_2p = np.zeros((1, 2, COOP_MAX_DECK_BAG, 2), dtype=np.uint8)
    relic_eids_2p = np.zeros((1, 2, COOP_MAX_RELIC_BAG), dtype=np.int32)

    p_pwr_ids_2p = np.zeros((1, 2, COOP_MAX_POWERS), dtype=np.int16)
    p_pwr_amts_2p = np.zeros((1, 2, COOP_MAX_POWERS), dtype=np.int16)
    e_pwr_tok = np.full((1, COOP_MAX_ENEMIES), 255, dtype=np.uint8)
    e_pwr_ids = np.zeros((1, COOP_MAX_ENEMIES, COOP_MAX_POWERS), dtype=np.int16)
    e_pwr_amts = np.zeros((1, COOP_MAX_ENEMIES, COOP_MAX_POWERS), dtype=np.int16)

    cand_mask = np.zeros((1, COOP_MAX_CANDS), dtype=np.uint8)
    cand_src_tok = np.zeros((1, COOP_MAX_CANDS), dtype=np.int16)
    cand_dst_tok = np.zeros((1, COOP_MAX_CANDS), dtype=np.int16)
    cand_sem_type = np.zeros((1, COOP_MAX_CANDS), dtype=np.int16)
    cand_feats = np.zeros((1, COOP_MAX_CANDS, COOP_CAND_F), dtype=np.float32)
    cand_env_act_id = np.zeros((1, COOP_MAX_CANDS), dtype=np.int32)
    cand_owners = np.zeros((1, COOP_MAX_CANDS), dtype=np.uint8)
    is_macro = np.zeros((1,), dtype=np.uint8)

    fn(
        ctypes.byref(c_snap),
        globals_2p.ctypes.data, relic_bits_2p.ctypes.data, player_2p_ctx.ctypes.data, shared_2p_ctx.ctypes.data,
        act_types.ctypes.data, act_eids.ctypes.data, act_feats.ctypes.data, act_owners.ctypes.data,
        deck_eids_2p.ctypes.data, deck_counts_2p.ctypes.data, deck_meta_2p.ctypes.data, relic_eids_2p.ctypes.data,
        p_pwr_ids_2p.ctypes.data, p_pwr_amts_2p.ctypes.data, e_pwr_tok.ctypes.data, e_pwr_ids.ctypes.data, e_pwr_amts.ctypes.data,
        cand_mask.ctypes.data, cand_src_tok.ctypes.data, cand_dst_tok.ctypes.data, cand_sem_type.ctypes.data,
        cand_feats.ctypes.data, cand_env_act_id.ctypes.data, cand_owners.ctypes.data, is_macro.ctypes.data,
    )

    # R2 L4 P0-3 FIX: Never truncate raw_cands to COOP_MAX_CANDS before building live_by_joint!
    raw_cands: list[dict[str, Any]] = list(snap.get("legal_candidates", []))
    batch = {
        "globals_2p": torch.from_numpy(globals_2p).to(device),
        "relic_bits_2p": torch.from_numpy(relic_bits_2p).to(device),
        "player_2p_ctx": torch.from_numpy(player_2p_ctx).to(device),
        "shared_2p_ctx": torch.from_numpy(shared_2p_ctx).to(device),
        "act_types": torch.from_numpy(act_types).to(device),
        "act_eids": torch.from_numpy(act_eids).to(device),
        "act_feats": torch.from_numpy(act_feats).to(device),
        "act_owners": torch.from_numpy(act_owners).to(device),
        "deck_eids_2p": torch.from_numpy(deck_eids_2p).to(device),
        "deck_counts_2p": torch.from_numpy(deck_counts_2p).to(device),
        "deck_meta_2p": torch.from_numpy(deck_meta_2p).to(device),
        "relic_eids_2p": torch.from_numpy(relic_eids_2p).to(device),
        "p_pwr_ids_2p": torch.from_numpy(p_pwr_ids_2p).to(device),
        "p_pwr_amts_2p": torch.from_numpy(p_pwr_amts_2p).to(device),
        "e_pwr_tok": torch.from_numpy(e_pwr_tok).to(device),
        "e_pwr_ids": torch.from_numpy(e_pwr_ids).to(device),
        "e_pwr_amts": torch.from_numpy(e_pwr_amts).to(device),
        "cand_mask": torch.from_numpy(cand_mask).to(device),
        "cand_src_tok": torch.from_numpy(cand_src_tok).to(device),
        "cand_dst_tok": torch.from_numpy(cand_dst_tok).to(device),
        "cand_sem_type": torch.from_numpy(cand_sem_type).to(device),
        "cand_feats": torch.from_numpy(cand_feats).to(device),
        "cand_owners": torch.from_numpy(cand_owners).to(device),
        "is_macro": torch.from_numpy(is_macro).to(device),
    }
    return batch, cand_env_act_id[0], raw_cands


class CoopInferenceEngine:
    """Thread-safe wrapper around E2Ev4CoopTransformer for Host-local live inference."""

    def __init__(self, model: E2Ev4CoopTransformer, device: torch.device) -> None:
        self.model = model.eval().to(device)
        self.device = device
        self._lock = threading.Lock()

    @torch.inference_mode()
    def decide(self, snap: dict[str, Any]) -> dict[str, Any]:
        with self._lock:
            return self._decide_locked(snap)

    def _decide_locked(self, snap: dict[str, Any]) -> dict[str, Any]:
        # P1-12 FIX: Suppress normal combat commands whenever either Host or Guest is in a modal selection screen!
        guest_ui = snap.get("guest_ui") or {}
        if snap.get("phase") == "modal_select" or str(guest_ui.get("phase", "")).lower() == "modal_select":
            return {
                "type": "action_cmd",
                "state_seq": int(snap.get("state_seq", 0)),
                "target_slot": 0,
                "phase": "modal_select",
                "action_kind": "wait",
                "win_prob": 0.5,
                "display_label": "Waiting for modal selection",
            }
        # R2 L4 P0-3 FIX: Never truncate raw_cands to COOP_MAX_CANDS before building live_by_joint!
        raw_cands: list[dict[str, Any]] = list(snap.get("legal_candidates", []))
        if not raw_cands:
            return {
                "type": "action_cmd",
                "state_seq": int(snap.get("state_seq", 0)),
                "target_slot": 0,
                "phase": snap.get("phase", "unknown"),
                "action_kind": "wait",
                "win_prob": 0.5,
                "display_label": "No legal candidates",
            }
        batch, cand_env_act_id, _ = encode_live_snapshot_to_tensors(snap, self.device)
        if self.device.type == "cuda":
            with torch.amp.autocast("cuda", dtype=torch.bfloat16):
                logits, vw_l, vm_l, vc_l, _ = self.model(
                    batch["globals_2p"],
                    batch["relic_bits_2p"],
                    batch["player_2p_ctx"],
                    batch["shared_2p_ctx"],
                    batch["act_types"],
                    batch["act_eids"],
                    batch["act_feats"],
                    batch["act_owners"],
                    batch["deck_eids_2p"],
                    batch["deck_counts_2p"],
                    batch["deck_meta_2p"],
                    batch["relic_eids_2p"],
                    batch["p_pwr_ids_2p"],
                    batch["p_pwr_amts_2p"],
                    batch["e_pwr_tok"],
                    batch["e_pwr_ids"],
                    batch["e_pwr_amts"],
                    batch["cand_mask"],
                    batch["cand_src_tok"],
                    batch["cand_dst_tok"],
                    batch["cand_sem_type"],
                    batch["cand_feats"],
                    batch["cand_owners"],
                    batch["is_macro"],
                )
        else:
            logits, vw_l, vm_l, vc_l, _ = self.model(
                batch["globals_2p"],
                batch["relic_bits_2p"],
                batch["player_2p_ctx"],
                batch["shared_2p_ctx"],
                batch["act_types"],
                batch["act_eids"],
                batch["act_feats"],
                batch["act_owners"],
                batch["deck_eids_2p"],
                batch["deck_counts_2p"],
                batch["deck_meta_2p"],
                batch["relic_eids_2p"],
                batch["p_pwr_ids_2p"],
                batch["p_pwr_amts_2p"],
                batch["e_pwr_tok"],
                batch["e_pwr_ids"],
                batch["e_pwr_amts"],
                batch["cand_mask"],
                batch["cand_src_tok"],
                batch["cand_dst_tok"],
                batch["cand_sem_type"],
                batch["cand_feats"],
                batch["cand_owners"],
                batch["is_macro"],
            )
        vw, _, _ = self.model.predict_values(vw_l, vm_l, vc_l)
        logits_np = logits[0].float().cpu().numpy()
        mask_np = batch["cand_mask"][0].cpu().numpy()

        # P1-11 FIX: Match live legal candidates onto exact C++ encoded candidates by joint_action_id,
        # with same-(slot, card_id, target) fallback so duplicate hand cards with shifted indices are NEVER dropped!
        live_by_joint: dict[int, dict[str, Any]] = {
            int(c.get("joint_action_id", -1)): c for c in raw_cands
        }
        players_snap = snap.get("players", [])
        used_live_jacts: set[int] = set()
        matched_scores: list[tuple[float, dict[str, Any]]] = []
        for ci in range(COOP_MAX_CANDS):
            if mask_np[ci] == 0:
                continue
            jact = int(cand_env_act_id[ci])
            lc = live_by_joint.get(jact)
            if lc is None:
                slot = 1 if jact >= 512 else 0
                lact = jact & 511
                if 1 <= lact <= 60 and slot < len(players_snap):
                    hi = (lact - 1) // 6
                    ei = (lact - 1) % 6
                    h_ids = players_snap[slot].get("hand_card_ids", [])
                    if 0 <= hi < len(h_ids):
                        cid = int(h_ids[hi])
                        for cand in raw_cands:
                            cj = int(cand.get("joint_action_id", -1))
                            if cj in used_live_jacts:
                                continue
                            if int(cand.get("slot", -1)) != slot or int(cand.get("card_id", -1)) != cid:
                                continue
                            ctgt = int(cand.get("target_index", -1))
                            if ctgt == ei or (ctgt < 0 and ei == 0) or (ctgt >= 100 and ei == 0):
                                lc = cand
                                break
            if lc is not None:
                cj = int(lc.get("joint_action_id", -1))
                if cj not in used_live_jacts:
                    used_live_jacts.add(cj)
                    matched_scores.append((float(logits_np[ci]), lc))

        top_options: list[dict[str, Any]] = []
        if matched_scores:
            score_t = torch.tensor([s for s, _ in matched_scores], dtype=torch.float32)
            probs = torch.softmax(score_t, dim=-1)
            order = torch.argsort(probs, descending=True).tolist()
            best_i = int(order[0])
            best_c = matched_scores[best_i][1]
            best_prob = float(probs[best_i].item())
            for oi in order[:4]:
                oc = matched_scores[int(oi)][1]
                top_options.append({
                    "target_slot": int(oc.get("slot", 0)),
                    "joint_action_id": int(oc.get("joint_action_id", 0)),
                    "local_action_id": int(oc.get("local_action_id", 0)),
                    "action_kind": str(oc.get("action_kind", "play_card")),
                    "hand_index": int(oc.get("hand_index", -1)),
                    "target_index": int(oc.get("target_index", -1)),
                    "option_index": int(oc.get("option_index", -1)),
                    "action_prob": float(probs[int(oi)].item()),
                    "display_label": str(oc.get("label", "")),
                })
        else:
            # Graceful fallback if live STS2 reported an exotic candidate absent from C++ encoder
            best_c = raw_cands[0]
            best_prob = 1.0 / float(len(raw_cands))
            top_options.append({
                "target_slot": int(best_c.get("slot", 0)),
                "joint_action_id": int(best_c.get("joint_action_id", 0)),
                "local_action_id": int(best_c.get("local_action_id", 0)),
                "action_kind": str(best_c.get("action_kind", "play_card")),
                "hand_index": int(best_c.get("hand_index", -1)),
                "target_index": int(best_c.get("target_index", -1)),
                "option_index": int(best_c.get("option_index", -1)),
                "action_prob": best_prob,
                "display_label": str(best_c.get("label", "")),
            })

        return {
            "type": "action_cmd",
            "state_seq": int(snap.get("state_seq", 0)),
            "target_slot": int(best_c.get("slot", 0)),
            "phase": snap.get("phase", "combat"),
            "joint_action_id": int(best_c.get("joint_action_id", 0)),
            "local_action_id": int(best_c.get("local_action_id", 0)),
            "action_kind": str(best_c.get("action_kind", "play_card")),
            "hand_index": int(best_c.get("hand_index", -1)),
            "target_index": int(best_c.get("target_index", -1)),
            "option_index": int(best_c.get("option_index", -1)),
            "win_prob": float(vw[0].item()),
            "action_prob": best_prob,
            "display_label": str(best_c.get("label", "")),
            "top_options": top_options,
        }


def load_stsn_2p_checkpoint(ckpt_path: str, preset: str) -> E2Ev4CoopTransformer:
    """Strictly load STSN-2P checkpoint (raises FileNotFoundError on missing path, strips compile/DDP prefixes)."""
    if not ckpt_path:
        return E2Ev4CoopTransformer(E2Ev4CoopModelConfig.from_preset(preset))
    p = Path(ckpt_path)
    if not p.exists():
        raise FileNotFoundError(f"STSN-2P checkpoint not found: {p}")
    raw = torch.load(p, map_location="cpu", weights_only=False)
    cfg = (
        E2Ev4CoopModelConfig(**raw["cfg"])
        if isinstance(raw, dict) and "cfg" in raw
        else E2Ev4CoopModelConfig.from_preset(preset)
    )
    model = E2Ev4CoopTransformer(cfg)
    sd_raw = raw["model"] if isinstance(raw, dict) and "model" in raw else raw

    def _strip_prefixes(key: str) -> str:
        while key.startswith(("_orig_mod.", "module.")):
            if key.startswith("_orig_mod."):
                key = key[len("_orig_mod."):]
            elif key.startswith("module."):
                key = key[len("module."):]
        return key

    sd = {_strip_prefixes(k): v for k, v in sd_raw.items()}
    model.load_state_dict(sd, strict=True)
    return model


def run_server(engine: CoopInferenceEngine, host: str, port: int) -> None:
    class Handler(socketserver.StreamRequestHandler):
        def handle(self) -> None:
            # R4 L4 P2-1: Persistent local TCP connection across >30s macro intermissions (exits cleanly on EOF).
            self.request.settimeout(None)
            while True:
                try:
                    raw = self.rfile.readline()
                except (TimeoutError, OSError):
                    break
                if not raw:
                    break
                try:
                    snap = json.loads(raw.decode("utf-8"))
                    cmd = engine.decide(snap)
                except Exception as exc:
                    cmd = {"type": "action_cmd", "action_kind": "error", "status_text": str(exc)}
                try:
                    self.wfile.write((json.dumps(cmd) + "\n").encode("utf-8"))
                    self.wfile.flush()
                except OSError:
                    break

    class ReusableServer(socketserver.ThreadingTCPServer):
        allow_reuse_address = True
        daemon_threads = True

    with ReusableServer((host, port), Handler) as srv:
        print(f"[coop_live_server] STSN-2P inference listening on {host}:{port}", flush=True)
        srv.serve_forever()


def main() -> None:
    p = argparse.ArgumentParser(description="Host-local STSN-2P Live Inference Server")
    p.add_argument("--ckpt", type=str, default="", help="Path to STSN-2P .pt checkpoint")
    p.add_argument("--preset", type=str, default="coop_135m")
    p.add_argument("--host", type=str, default="127.0.0.1")
    p.add_argument("--port", type=int, default=28766)
    p.add_argument("--device", type=str, default="auto")
    args = p.parse_args()

    device = torch.device(
        "cuda"
        if (args.device == "auto" and torch.cuda.is_available())
        else ("cpu" if args.device == "auto" else args.device)
    )
    model = load_stsn_2p_checkpoint(args.ckpt, args.preset)
    engine = CoopInferenceEngine(model, device)
    run_server(engine, args.host, args.port)


if __name__ == "__main__":
    main()
