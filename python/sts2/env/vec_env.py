"""
Zero-copy C++20 <-> PyTorch bridge for `libsts2_env.so` (E2E v3:
Native T=48 Avg-Pooled Entity Transformer + Full 304 Power-Entity Attachment +
Training-Only Privileged Critic State + Post-Combat HP Aux Target).
"""
from __future__ import annotations

import ctypes
import os
import platform
from pathlib import Path

import numpy as np
import torch

ROOT = Path(__file__).resolve().parents[3]


def default_env_lib_path(root: str | Path | None = None) -> str:
    env_p = os.environ.get("STS2_ENV_LIB", "").strip()
    if env_p and os.path.exists(env_p):
        return env_p
    base = Path(root) if root else ROOT
    name = "sts2_env.dll" if platform.system() == "Windows" else "libsts2_env.so"
    return str(base / "build" / name)


def bind_e2e_v3_api(lib: ctypes.CDLL) -> None:
    vp = ctypes.c_void_p
    i32 = ctypes.c_int32
    u64 = ctypes.c_uint64
    f32 = ctypes.c_float
    i32_p = ctypes.POINTER(ctypes.c_int32)
    i16_p = ctypes.POINTER(ctypes.c_int16)
    i8_p = ctypes.POINTER(ctypes.c_int8)
    f32_p = ctypes.POINTER(ctypes.c_float)
    u8_p = ctypes.POINTER(ctypes.c_uint8)

    lib.e2e_v3_get_schema_dims.argtypes = [i32_p]
    lib.e2e_v3_get_schema_dims.restype = None

    lib.e2e_v3_vec_create.argtypes = [i32, u64, i32, i32, i32]
    lib.e2e_v3_vec_create.restype = vp

    lib.e2e_v3_vec_destroy.argtypes = [vp]
    lib.e2e_v3_vec_destroy.restype = None

    lib.e2e_v3_vec_set_curriculum.argtypes = [vp, f32, f32, i32]
    lib.e2e_v3_vec_set_curriculum.restype = None

    if hasattr(lib, "e2e_v3_vec_set_character"):
        lib.e2e_v3_vec_set_character.argtypes = [vp, i32]
        lib.e2e_v3_vec_set_character.restype = None

    if hasattr(lib, "e2e_v3_vec_set_lethal"):
        lib.e2e_v3_vec_set_lethal.argtypes = [vp, f32, i32]
        lib.e2e_v3_vec_set_lethal.restype = None

    if hasattr(lib, "e2e_v3_vec_get_last_lethal_flags"):
        lib.e2e_v3_vec_get_last_lethal_flags.argtypes = [vp, u8_p, u8_p]
        lib.e2e_v3_vec_get_last_lethal_flags.restype = None

    if hasattr(lib, "e2e_v3_vec_set_dense_reward"):
        lib.e2e_v3_vec_set_dense_reward.argtypes = [vp, i32]
        lib.e2e_v3_vec_set_dense_reward.restype = None

    if hasattr(lib, "e2e_v3_vec_set_card_ban"):
        lib.e2e_v3_vec_set_card_ban.argtypes = [vp, f32, i32_p, i32]
        lib.e2e_v3_vec_set_card_ban.restype = None

    if hasattr(lib, "e2e_v3_vec_set_card_ban_groups"):
        lib.e2e_v3_vec_set_card_ban_groups.argtypes = [vp, f32, i32_p, i32_p, i32]
        lib.e2e_v3_vec_set_card_ban_groups.restype = None

    u16_p = ctypes.POINTER(ctypes.c_uint16)
    u64_p = ctypes.POINTER(ctypes.c_uint64)
    if hasattr(lib, "e2e_v3_vec_set_map_dag_v32"):
        lib.e2e_v3_vec_set_map_dag_v32.argtypes = [vp, i32]
        lib.e2e_v3_vec_set_map_dag_v32.restype = None
    if hasattr(lib, "e2e_v3_vec_set_allow_cross_class"):
        lib.e2e_v3_vec_set_allow_cross_class.argtypes = [vp, i32]
        lib.e2e_v3_vec_set_allow_cross_class.restype = None
    if hasattr(lib, "e2e_v3_vec_set_domino"):
        lib.e2e_v3_vec_set_domino.argtypes = [vp, f32_p, i32, f32, i32_p, i32]
        lib.e2e_v3_vec_set_domino.restype = None
    if hasattr(lib, "e2e_v3_vec_get_env_z"):
        lib.e2e_v3_vec_get_env_z.argtypes = [vp, u8_p]
        lib.e2e_v3_vec_get_env_z.restype = None
    if hasattr(lib, "e2e_v3_vec_set_auto_ban"):
        lib.e2e_v3_vec_set_auto_ban.argtypes = [vp, f32, i32_p, f32_p, i32, i32]
        lib.e2e_v3_vec_set_auto_ban.restype = None
    if hasattr(lib, "e2e_v3_vec_set_combo_packs"):
        lib.e2e_v3_vec_set_combo_packs.argtypes = [vp, f32, i32_p, i32_p, i32, i32_p, i32]
        lib.e2e_v3_vec_set_combo_packs.restype = None
    if hasattr(lib, "e2e_v3_vec_set_hard_seed"):
        lib.e2e_v3_vec_set_hard_seed.argtypes = [vp, f32, i32]
        lib.e2e_v3_vec_set_hard_seed.restype = None
    if hasattr(lib, "e2e_v3_vec_set_hard_seed_v4"):
        lib.e2e_v3_vec_set_hard_seed_v4.argtypes = [vp, f32, i32, i32]
        lib.e2e_v3_vec_set_hard_seed_v4.restype = None
    if hasattr(lib, "e2e_v3_vec_get_last_hard_seed_flags"):
        lib.e2e_v3_vec_get_last_hard_seed_flags.argtypes = [vp, u8_p]
        lib.e2e_v3_vec_get_last_hard_seed_flags.restype = None
    if hasattr(lib, "e2e_v3_vec_set_event_curric"):
        lib.e2e_v3_vec_set_event_curric.argtypes = [vp, f32]
        lib.e2e_v3_vec_set_event_curric.restype = None
    if hasattr(lib, "e2e_v3_vec_get_last_event_curric_flags"):
        lib.e2e_v3_vec_get_last_event_curric_flags.argtypes = [vp, u8_p]
        lib.e2e_v3_vec_get_last_event_curric_flags.restype = None
    if hasattr(lib, "e2e_v3_vec_get_hard_seed_stats"):
        lib.e2e_v3_vec_get_hard_seed_stats.argtypes = [vp, ctypes.POINTER(ctypes.c_int64)]
        lib.e2e_v3_vec_get_hard_seed_stats.restype = None
    if hasattr(lib, "e2e_v3_vec_drain_completed_runs"):
        lib.e2e_v3_vec_drain_completed_runs.argtypes = [vp, i32_p, u8_p, u8_p, u8_p, u16_p, i32]
        lib.e2e_v3_vec_drain_completed_runs.restype = i32
    if hasattr(lib, "e2e_v3_vec_drain_pick_stats"):
        lib.e2e_v3_vec_drain_pick_stats.argtypes = [vp, u64_p, u64_p, i32]
        lib.e2e_v3_vec_drain_pick_stats.restype = None

    lib.e2e_v3_vec_reset_all.argtypes = [vp, u64]
    lib.e2e_v3_vec_reset_all.restype = None

    obs_args = [
        f32_p, f32_p,                # globals, relic_bits
        i32_p, i32_p, f32_p,         # act_types, act_eids, act_feats
        i32_p, u8_p, u8_p,           # deck_eids, deck_counts, deck_meta
        i32_p,                       # relic_eids
        i16_p, i16_p,                # p_pwr_ids, p_pwr_amts
        u8_p, i16_p, i16_p,          # e_pwr_tok, e_pwr_ids, e_pwr_amts
        u8_p, i16_p, i16_p, i16_p, f32_p,  # cand_mask, cand_src, cand_dst, cand_sem, cand_feats
        u8_p,                        # is_macro
    ]
    priv_args = [f32_p, i32_p, i32_p, f32_p]  # priv_globals, priv_tok_types, priv_tok_eids, priv_tok_feats

    lib.e2e_v3_vec_get_obs.argtypes = [vp] + obs_args + priv_args
    lib.e2e_v3_vec_get_obs.restype = None

    step_info_args = [
        f32_p, f32_p,                # rewards_win, rewards_mile
        u8_p, u8_p, u8_p, i8_p,      # dones, wons, was_practice, prac_pool_id
        u8_p, f32_p,                 # combat_ended, combat_end_hp_frac
        u8_p, u8_p, i16_p,           # ep_act, ep_floor, ep_hp
        f32_p, f32_p, u8_p,          # prac_hp_delta_frac, prac_enemy_stripped, prac_double_boss_win
    ]
    lib.e2e_v3_vec_step_batch.argtypes = [vp, i32_p] + obs_args + priv_args + step_info_args
    lib.e2e_v3_vec_step_batch.restype = None

    lib.e2e_v3_vec_get_post_combat_obs.argtypes = [vp, i32_p, i32] + obs_args
    lib.e2e_v3_vec_get_post_combat_obs.restype = None

    lib.e2e_v3_get_pool_stats.argtypes = [vp, i32_p, i32_p]
    lib.e2e_v3_get_pool_stats.restype = None

    if hasattr(lib, "e2e_v3_vec_get_mcts_meta"):
        lib.e2e_v3_vec_get_mcts_meta.argtypes = [vp, u8_p, u8_p, u8_p, u8_p]
        lib.e2e_v3_vec_get_mcts_meta.restype = None

    lib.e2e_v3_test_setup_combat_with_powers.argtypes = [vp, i32, i32]
    lib.e2e_v3_test_reverse_hand.argtypes = [vp, i32]
    lib.e2e_v3_test_reverse_enemies.argtypes = [vp, i32]
    lib.e2e_v3_test_reverse_powers.argtypes = [vp, i32]
    lib.e2e_v3_test_reverse_relics_and_shuffle_piles.argtypes = [vp, i32, u64]
    lib.e2e_v3_test_setup_card_reward.argtypes = [vp, i32]
    lib.e2e_v3_test_reverse_offers.argtypes = [vp, i32]



def load_e2e_v3_lib(root: str | Path | None = None, lib_path: str | None = None) -> ctypes.CDLL:
    path = lib_path or default_env_lib_path(root)
    lib = ctypes.CDLL(path)
    bind_e2e_v3_api(lib)
    return lib


CHARACTER_MODE_MAP: dict[str, int] = {
    "ironclad": 0,
    "silent": 1,
    "mixed": 2,
    "fool": 3,
    "mixed_all": 4,
    "necrobinder": 5,
    "regent": 6,
    "defect": 7,
}

CHARACTER_MEMBER_SETS: dict[str, frozenset[str]] = {
    "ironclad": frozenset({"ironclad"}),
    "silent": frozenset({"silent"}),
    "mixed": frozenset({"ironclad", "silent"}),
    "fool": frozenset({"fool"}),
    "necrobinder": frozenset({"necrobinder"}),
    "regent": frozenset({"regent"}),
    "defect": frozenset({"defect"}),
    "mixed_all": frozenset({"ironclad", "silent", "fool", "necrobinder", "regent", "defect"}),
}


def validate_ckpt_character(
    ckpt: object,
    requested_character: str,
    ckpt_label: str = "checkpoint",
    allow_subset: bool = True,
) -> str | None:
    """Validate checkpoint character tag (with args['character'] fallback) against requested_character."""
    if not isinstance(ckpt, dict):
        return None
    ckpt_char = ckpt.get("character")
    if ckpt_char is None and isinstance(ckpt.get("args"), dict):
        ckpt_char = ckpt["args"].get("character")
    if ckpt_char is None:
        return None
    ckpt_char_s = str(ckpt_char)
    if ckpt_char_s == requested_character:
        return ckpt_char_s
    if allow_subset:
        ckpt_set = CHARACTER_MEMBER_SETS.get(ckpt_char_s)
        req_set = CHARACTER_MEMBER_SETS.get(requested_character)
        if ckpt_set is not None and req_set is not None and req_set.issubset(ckpt_set):
            return ckpt_char_s
    raise ValueError(
        f"Character mismatch: {ckpt_label} has character={ckpt_char_s!r}, "
        f"but --character={requested_character!r} was requested."
    )


class E2Ev3VectorEnv:
    """Zero-copy vectorized C++20 E2E v3 STS2 Environment."""

    def __init__(
        self,
        n_envs: int,
        seed: int = 42,
        ascension: int = 10,
        auto_reset: bool = True,
        emit_priv: bool = True,
        pin_memory: bool = False,
        lib: ctypes.CDLL | None = None,
        character: str = "ironclad",
    ) -> None:
        self.lib = lib or load_e2e_v3_lib()
        self.n_envs = int(n_envs)
        self.ascension = int(ascension)
        self.emit_priv = bool(emit_priv)
        if character not in CHARACTER_MODE_MAP:
            raise ValueError(f"Unknown character {character!r}; expected one of {tuple(CHARACTER_MODE_MAP)}")
        self.character = character

        dims = (ctypes.c_int32 * 20)()
        self.lib.e2e_v3_get_schema_dims(dims)
        (
            self.global_f,
            self.global_tokens,
            self.pooled_slots,
            self.max_active,
            self.seq_len,
            self.token_f,
            self.relic_bits,
            self.max_deck_bag,
            self.max_relic_bag,
            self.max_powers,
            self.max_enemies,
            self.power_vocab,
            self.max_cands,
            self.cand_f,
            self.entity_vocab,
            self.token_type_vocab,
            self.cand_sem_vocab,
            self.priv_global_f,
            self.priv_max_tokens,
            self.priv_tok_f,
        ) = (int(dims[k]) for k in range(20))

        self._vec = self.lib.e2e_v3_vec_create(
            self.n_envs, int(seed), self.ascension, 1 if auto_reset else 0, 1 if emit_priv else 0
        )
        if self.character != "ironclad":
            self.set_character(self.character)

        def alloc(shape: tuple[int, ...], dtype: torch.dtype) -> torch.Tensor:
            t = torch.zeros(shape, dtype=dtype)
            return t.pin_memory() if (pin_memory and torch.cuda.is_available()) else t

        # Allocate all active observation buffers as 64-byte-aligned views inside one
        # contiguous (optionally pinned) flat byte slab so H2D transfer is a SINGLE DMA.
        obs_field_defs: list[tuple[str, tuple[int, ...], torch.dtype]] = [
            ("globals", (self.n_envs, self.global_f), torch.float32),
            ("relics", (self.n_envs, self.relic_bits), torch.float32),
            ("act_types", (self.n_envs, self.max_active), torch.int32),
            ("act_eids", (self.n_envs, self.max_active), torch.int32),
            ("act_feats", (self.n_envs, self.max_active, self.token_f), torch.float32),
            ("deck_eids", (self.n_envs, self.max_deck_bag), torch.int32),
            ("deck_counts", (self.n_envs, self.max_deck_bag, 3), torch.uint8),
            ("deck_meta", (self.n_envs, self.max_deck_bag, 2), torch.uint8),
            ("relic_eids", (self.n_envs, self.max_relic_bag), torch.int32),
            ("p_pwr_ids", (self.n_envs, self.max_powers), torch.int16),
            ("p_pwr_amts", (self.n_envs, self.max_powers), torch.int16),
            ("e_pwr_tok", (self.n_envs, self.max_enemies), torch.uint8),
            ("e_pwr_ids", (self.n_envs, self.max_enemies, self.max_powers), torch.int16),
            ("e_pwr_amts", (self.n_envs, self.max_enemies, self.max_powers), torch.int16),
            ("cand_mask", (self.n_envs, self.max_cands), torch.uint8),
            ("cand_src", (self.n_envs, self.max_cands), torch.int16),
            ("cand_dst", (self.n_envs, self.max_cands), torch.int16),
            ("cand_sem", (self.n_envs, self.max_cands), torch.int16),
            ("cand_feats", (self.n_envs, self.max_cands, self.cand_f), torch.float32),
            ("is_macro", (self.n_envs,), torch.uint8),
        ]
        if self.emit_priv:
            obs_field_defs.extend(
                [
                    ("priv_globals", (self.n_envs, self.priv_global_f), torch.float32),
                    ("priv_tok_types", (self.n_envs, self.priv_max_tokens), torch.int32),
                    ("priv_tok_eids", (self.n_envs, self.priv_max_tokens), torch.int32),
                    ("priv_tok_feats", (self.n_envs, self.priv_max_tokens, self.priv_tok_f), torch.float32),
                ]
            )

        self._obs_slab_specs: list[tuple[str, int, int, tuple[int, ...], torch.dtype]] = []
        byte_off = 0
        for name, shape, dtype in obs_field_defs:
            byte_off = (byte_off + 63) & ~63
            numel = 1
            for dim in shape:
                numel *= dim
            nbytes = numel * torch.empty((), dtype=dtype).element_size()
            self._obs_slab_specs.append((name, byte_off, nbytes, shape, dtype))
            byte_off += nbytes
        slab_i64_len = (byte_off + 63) // 8
        self._obs_slab_storage = alloc((slab_i64_len,), torch.int64)
        self.obs_slab = self._obs_slab_storage.view(torch.uint8)
        slab_views = self.view_obs_slab(self.obs_slab)

        # Public observation buffers (aligned zero-copy views into self.obs_slab)
        self.globals = slab_views["globals"]
        self.relics = slab_views["relics"]
        self.act_types = slab_views["act_types"]
        self.act_eids = slab_views["act_eids"]
        self.act_feats = slab_views["act_feats"]
        self.deck_eids = slab_views["deck_eids"]
        self.deck_counts = slab_views["deck_counts"]
        self.deck_meta = slab_views["deck_meta"]
        self.relic_eids = slab_views["relic_eids"]
        self.p_pwr_ids = slab_views["p_pwr_ids"]
        self.p_pwr_amts = slab_views["p_pwr_amts"]
        self.e_pwr_tok = slab_views["e_pwr_tok"]
        self.e_pwr_ids = slab_views["e_pwr_ids"]
        self.e_pwr_amts = slab_views["e_pwr_amts"]
        self.cand_mask = slab_views["cand_mask"]
        self.cand_src = slab_views["cand_src"]
        self.cand_dst = slab_views["cand_dst"]
        self.cand_sem = slab_views["cand_sem"]
        self.cand_feats = slab_views["cand_feats"]
        self.is_macro = slab_views["is_macro"]

        # Training-only privileged state buffers (always 0 when emit_priv=False!)
        if self.emit_priv:
            self.priv_globals = slab_views["priv_globals"]
            self.priv_tok_types = slab_views["priv_tok_types"]
            self.priv_tok_eids = slab_views["priv_tok_eids"]
            self.priv_tok_feats = slab_views["priv_tok_feats"]
        else:
            self.priv_globals = alloc((self.n_envs, self.priv_global_f), torch.float32)
            self.priv_tok_types = alloc((self.n_envs, self.priv_max_tokens), torch.int32)
            self.priv_tok_eids = alloc((self.n_envs, self.priv_max_tokens), torch.int32)
            self.priv_tok_feats = alloc((self.n_envs, self.priv_max_tokens, self.priv_tok_f), torch.float32)

        # Step outputs: pack all 14 step-info buffers into one 64-byte-aligned contiguous
        # (optionally pinned) flat byte slab for single-memcpy capture & single-DMA H2D.
        self.actions_buf = alloc((self.n_envs,), torch.int32)
        info_field_defs: list[tuple[str, tuple[int, ...], torch.dtype]] = [
            ("rewards_win", (self.n_envs,), torch.float32),
            ("rewards_mile", (self.n_envs,), torch.float32),
            ("dones", (self.n_envs,), torch.uint8),
            ("wons", (self.n_envs,), torch.uint8),
            ("was_practice", (self.n_envs,), torch.uint8),
            ("prac_pool_id", (self.n_envs,), torch.int8),
            ("combat_ended", (self.n_envs,), torch.uint8),
            ("combat_end_hp_frac", (self.n_envs,), torch.float32),
            ("ep_act", (self.n_envs,), torch.uint8),
            ("ep_floor", (self.n_envs,), torch.uint8),
            ("ep_hp", (self.n_envs,), torch.int16),
            ("prac_hp_delta_frac", (self.n_envs,), torch.float32),
            ("prac_enemy_stripped", (self.n_envs,), torch.float32),
            ("prac_double_boss_win", (self.n_envs,), torch.uint8),
            ("lethal_overridden", (self.n_envs,), torch.uint8),
            ("lethal_found", (self.n_envs,), torch.uint8),
            ("was_hard_seed", (self.n_envs,), torch.uint8),
            ("was_event_curric", (self.n_envs,), torch.uint8),
        ]
        self._info_slab_specs: list[tuple[str, int, int, tuple[int, ...], torch.dtype]] = []
        info_byte_off = 0
        for name, shape, dtype in info_field_defs:
            info_byte_off = (info_byte_off + 63) & ~63
            numel = 1
            for dim in shape:
                numel *= dim
            nbytes = numel * torch.empty((), dtype=dtype).element_size()
            self._info_slab_specs.append((name, info_byte_off, nbytes, shape, dtype))
            info_byte_off += nbytes
        # Round total info slab byte size up to a 64-byte boundary so stacked (H, T, bytes) rows stay 64B-aligned
        info_slab_i64_len = ((info_byte_off + 63) // 64) * 8
        self._info_slab_storage = alloc((info_slab_i64_len,), torch.int64)
        self.info_slab = self._info_slab_storage.view(torch.uint8)
        self.info_slab_bytes = int(self.info_slab.numel())
        info_views = self.view_info_slab(self.info_slab)

        self.rewards_win = info_views["rewards_win"]
        self.rewards_mile = info_views["rewards_mile"]
        self.dones = info_views["dones"]
        self.wons = info_views["wons"]
        self.was_practice = info_views["was_practice"]
        self.prac_pool_id = info_views["prac_pool_id"]
        self.combat_ended = info_views["combat_ended"]
        self.combat_end_hp_frac = info_views["combat_end_hp_frac"]
        self.ep_act = info_views["ep_act"]
        self.ep_floor = info_views["ep_floor"]
        self.ep_hp = info_views["ep_hp"]
        self.prac_hp_delta_frac = info_views["prac_hp_delta_frac"]
        self.prac_enemy_stripped = info_views["prac_enemy_stripped"]
        self.prac_double_boss_win = info_views["prac_double_boss_win"]
        self.lethal_overridden = info_views["lethal_overridden"]
        self.lethal_found = info_views["lethal_found"]
        self.was_hard_seed = info_views["was_hard_seed"]
        self.was_event_curric = info_views["was_event_curric"]
        self._lethal_enabled = False
        self._hard_seed_ever_enabled = False
        self._event_curric_ever_enabled = False

        # Zero-copy NumPy views for fast hot-loop checks & single-memcpy info capture
        self.info_slab_np = self.info_slab.numpy()
        self._np_dones = self.dones.numpy()
        self._np_wons = self.wons.numpy()
        self._np_was_practice = self.was_practice.numpy()
        self._np_prac_pool_id = self.prac_pool_id.numpy()
        self._np_prac_double_boss_win = self.prac_double_boss_win.numpy()

        # Public-only observation layout (20 fields) for zero-copy coalesced post-combat slabs
        self._pub_obs_tail_defs: list[tuple[str, tuple[int, ...], torch.dtype, object]] = [
            ("globals", (self.global_f,), torch.float32, ctypes.POINTER(ctypes.c_float)),
            ("relics", (self.relic_bits,), torch.float32, ctypes.POINTER(ctypes.c_float)),
            ("act_types", (self.max_active,), torch.int32, ctypes.POINTER(ctypes.c_int32)),
            ("act_eids", (self.max_active,), torch.int32, ctypes.POINTER(ctypes.c_int32)),
            ("act_feats", (self.max_active, self.token_f), torch.float32, ctypes.POINTER(ctypes.c_float)),
            ("deck_eids", (self.max_deck_bag,), torch.int32, ctypes.POINTER(ctypes.c_int32)),
            ("deck_counts", (self.max_deck_bag, 3), torch.uint8, ctypes.POINTER(ctypes.c_uint8)),
            ("deck_meta", (self.max_deck_bag, 2), torch.uint8, ctypes.POINTER(ctypes.c_uint8)),
            ("relic_eids", (self.max_relic_bag,), torch.int32, ctypes.POINTER(ctypes.c_int32)),
            ("p_pwr_ids", (self.max_powers,), torch.int16, ctypes.POINTER(ctypes.c_int16)),
            ("p_pwr_amts", (self.max_powers,), torch.int16, ctypes.POINTER(ctypes.c_int16)),
            ("e_pwr_tok", (self.max_enemies,), torch.uint8, ctypes.POINTER(ctypes.c_uint8)),
            ("e_pwr_ids", (self.max_enemies, self.max_powers), torch.int16, ctypes.POINTER(ctypes.c_int16)),
            ("e_pwr_amts", (self.max_enemies, self.max_powers), torch.int16, ctypes.POINTER(ctypes.c_int16)),
            ("cand_mask", (self.max_cands,), torch.uint8, ctypes.POINTER(ctypes.c_uint8)),
            ("cand_src", (self.max_cands,), torch.int16, ctypes.POINTER(ctypes.c_int16)),
            ("cand_dst", (self.max_cands,), torch.int16, ctypes.POINTER(ctypes.c_int16)),
            ("cand_sem", (self.max_cands,), torch.int16, ctypes.POINTER(ctypes.c_int16)),
            ("cand_feats", (self.max_cands, self.cand_f), torch.float32, ctypes.POINTER(ctypes.c_float)),
            ("is_macro", (), torch.uint8, ctypes.POINTER(ctypes.c_uint8)),
        ]

        # Post-combat scratch buffers (public only, strict No-S/L)
        self._pc_indices = alloc((self.n_envs,), torch.int32)
        self._pc_indices_np = self._pc_indices.numpy()
        self._pc_globals = alloc((self.n_envs, self.global_f), torch.float32)
        self._pc_relics = alloc((self.n_envs, self.relic_bits), torch.float32)
        self._pc_act_types = alloc((self.n_envs, self.max_active), torch.int32)
        self._pc_act_eids = alloc((self.n_envs, self.max_active), torch.int32)
        self._pc_act_feats = alloc((self.n_envs, self.max_active, self.token_f), torch.float32)
        self._pc_deck_eids = alloc((self.n_envs, self.max_deck_bag), torch.int32)
        self._pc_deck_counts = alloc((self.n_envs, self.max_deck_bag, 3), torch.uint8)
        self._pc_deck_meta = alloc((self.n_envs, self.max_deck_bag, 2), torch.uint8)
        self._pc_relic_eids = alloc((self.n_envs, self.max_relic_bag), torch.int32)
        self._pc_p_pwr_ids = alloc((self.n_envs, self.max_powers), torch.int16)
        self._pc_p_pwr_amts = alloc((self.n_envs, self.max_powers), torch.int16)
        self._pc_e_pwr_tok = alloc((self.n_envs, self.max_enemies), torch.uint8)
        self._pc_e_pwr_ids = alloc((self.n_envs, self.max_enemies, self.max_powers), torch.int16)
        self._pc_e_pwr_amts = alloc((self.n_envs, self.max_enemies, self.max_powers), torch.int16)
        self._pc_cmask = alloc((self.n_envs, self.max_cands), torch.uint8)
        self._pc_csrc = alloc((self.n_envs, self.max_cands), torch.int16)
        self._pc_cdst = alloc((self.n_envs, self.max_cands), torch.int16)
        self._pc_csem = alloc((self.n_envs, self.max_cands), torch.int16)
        self._pc_cfeats = alloc((self.n_envs, self.max_cands, self.cand_f), torch.float32)
        self._pc_macro = alloc((self.n_envs,), torch.uint8)

        f32_p = ctypes.POINTER(ctypes.c_float)
        i32_p = ctypes.POINTER(ctypes.c_int32)
        i16_p = ctypes.POINTER(ctypes.c_int16)
        i8_p = ctypes.POINTER(ctypes.c_int8)
        u8_p = ctypes.POINTER(ctypes.c_uint8)

        def ptr(t: torch.Tensor, pt_):
            return ctypes.cast(t.data_ptr(), pt_)

        self._obs_ptrs = (
            ptr(self.globals, f32_p), ptr(self.relics, f32_p),
            ptr(self.act_types, i32_p), ptr(self.act_eids, i32_p), ptr(self.act_feats, f32_p),
            ptr(self.deck_eids, i32_p), ptr(self.deck_counts, u8_p), ptr(self.deck_meta, u8_p),
            ptr(self.relic_eids, i32_p),
            ptr(self.p_pwr_ids, i16_p), ptr(self.p_pwr_amts, i16_p),
            ptr(self.e_pwr_tok, u8_p), ptr(self.e_pwr_ids, i16_p), ptr(self.e_pwr_amts, i16_p),
            ptr(self.cand_mask, u8_p), ptr(self.cand_src, i16_p), ptr(self.cand_dst, i16_p),
            ptr(self.cand_sem, i16_p), ptr(self.cand_feats, f32_p),
            ptr(self.is_macro, u8_p),
        )
        if self.emit_priv:
            self._priv_ptrs = (
                ptr(self.priv_globals, f32_p), ptr(self.priv_tok_types, i32_p),
                ptr(self.priv_tok_eids, i32_p), ptr(self.priv_tok_feats, f32_p),
            )
        else:
            self._priv_ptrs = (None, None, None, None)

        self._p_acts = ptr(self.actions_buf, i32_p)
        self._info_ptrs = (
            ptr(self.rewards_win, f32_p), ptr(self.rewards_mile, f32_p),
            ptr(self.dones, u8_p), ptr(self.wons, u8_p), ptr(self.was_practice, u8_p), ptr(self.prac_pool_id, i8_p),
            ptr(self.combat_ended, u8_p), ptr(self.combat_end_hp_frac, f32_p),
            ptr(self.ep_act, u8_p), ptr(self.ep_floor, u8_p), ptr(self.ep_hp, i16_p),
            ptr(self.prac_hp_delta_frac, f32_p), ptr(self.prac_enemy_stripped, f32_p),
            ptr(self.prac_double_boss_win, u8_p),
        )
        self._p_l_ovr = ptr(self.lethal_overridden, u8_p)
        self._p_l_fnd = ptr(self.lethal_found, u8_p)
        self._p_was_hard = ptr(self.was_hard_seed, u8_p)
        self._p_was_evc = ptr(self.was_event_curric, u8_p)
        self.env_z = alloc((self.n_envs,), torch.uint8)
        self.env_z_np = self.env_z.numpy()
        self._p_env_z = ptr(self.env_z, u8_p)
        self._domino_enabled = False
        self._dr_max = 1024
        self._dr_env_idx = np.zeros((self._dr_max,), dtype=np.int32)
        self._dr_z = np.zeros((self._dr_max,), dtype=np.uint8)
        self._dr_won = np.zeros((self._dr_max,), dtype=np.uint8)
        self._dr_dlen = np.zeros((self._dr_max,), dtype=np.uint8)
        self._dr_cards = np.zeros((self._dr_max, 64), dtype=np.uint16)
        self._p_pc_idx = ptr(self._pc_indices, i32_p)
        self._pc_obs_ptrs = (
            ptr(self._pc_globals, f32_p), ptr(self._pc_relics, f32_p),
            ptr(self._pc_act_types, i32_p), ptr(self._pc_act_eids, i32_p), ptr(self._pc_act_feats, f32_p),
            ptr(self._pc_deck_eids, i32_p), ptr(self._pc_deck_counts, u8_p), ptr(self._pc_deck_meta, u8_p),
            ptr(self._pc_relic_eids, i32_p),
            ptr(self._pc_p_pwr_ids, i16_p), ptr(self._pc_p_pwr_amts, i16_p),
            ptr(self._pc_e_pwr_tok, u8_p), ptr(self._pc_e_pwr_ids, i16_p), ptr(self._pc_e_pwr_amts, i16_p),
            ptr(self._pc_cmask, u8_p), ptr(self._pc_csrc, i16_p), ptr(self._pc_cdst, i16_p),
            ptr(self._pc_csem, i16_p), ptr(self._pc_cfeats, f32_p),
            ptr(self._pc_macro, u8_p),
        )
        self.refresh_obs()

    def view_obs_slab(self, slab_u8: torch.Tensor) -> dict[str, torch.Tensor]:
        """Build typed tensor views into a contiguous uint8 observation slab."""
        views: dict[str, torch.Tensor] = {}
        for name, off, nbytes, shape, dtype in self._obs_slab_specs:
            views[name] = slab_u8[off : off + nbytes].view(dtype).view(shape)
        return views

    def alloc_gpu_obs_slab(self, device: torch.device) -> tuple[torch.Tensor, dict[str, torch.Tensor]]:
        """Allocate a matching device byte slab and typed views for single-DMA H2D transfer."""
        storage = torch.empty(self._obs_slab_storage.shape, dtype=torch.int64, device=device)
        slab_u8 = storage.view(torch.uint8)
        return slab_u8, self.view_obs_slab(slab_u8)

    def view_info_slab(self, slab_u8: torch.Tensor) -> dict[str, torch.Tensor]:
        """Build typed tensor views into a single-step contiguous uint8 step-info slab."""
        views: dict[str, torch.Tensor] = {}
        for name, off, nbytes, shape, dtype in self._info_slab_specs:
            views[name] = slab_u8[off : off + nbytes].view(dtype).view(shape)
        return views

    def view_info_slab_batch(self, slabs_u8: torch.Tensor) -> dict[str, torch.Tensor]:
        """Build zero-copy typed views into a stacked `(..., info_slab_bytes)` uint8 tensor (CPU or CUDA)."""
        views: dict[str, torch.Tensor] = {}
        for name, off, nbytes, _, dtype in self._info_slab_specs:
            views[name] = slabs_u8[..., off : off + nbytes].view(dtype)
        return views

    def alloc_pub_obs_slab(
        self,
        batch_size: int,
        device: torch.device | str = "cpu",
        pin_memory: bool = False,
    ) -> tuple[torch.Tensor, dict[str, torch.Tensor], tuple[int, ...], tuple[int, ...]]:
        """
        Allocate a single 64-byte-aligned contiguous byte slab holding `batch_size` public-only
        observations (strict No-S/L: 20 public fields, zero priv_*).
        Returns `(slab_u8, views_dict, base_ptrs, row_bytes)` for direct zero-copy C++ writing
        and single-DMA H2D transfer.
        """
        B = int(batch_size)
        dev = torch.device(device)
        specs: list[tuple[str, int, int, tuple[int, ...], torch.dtype, int]] = []
        byte_off = 0
        for name, tail_shape, dtype, _ in self._pub_obs_tail_defs:
            byte_off = (byte_off + 63) & ~63
            shape = (B,) + tail_shape
            tail_numel = 1
            for dim in tail_shape:
                tail_numel *= dim
            elem_sz = torch.empty((), dtype=dtype).element_size()
            row_b = tail_numel * elem_sz
            nbytes = B * row_b
            specs.append((name, byte_off, nbytes, shape, dtype, row_b))
            byte_off += nbytes
        slab_i64_len = ((byte_off + 63) // 64) * 8
        storage = torch.zeros((slab_i64_len,), dtype=torch.int64, device=dev)
        if pin_memory and dev.type == "cpu" and torch.cuda.is_available():
            storage = storage.pin_memory()
        slab_u8 = storage.view(torch.uint8)
        views: dict[str, torch.Tensor] = {}
        base_ptrs: list[int] = []
        row_bytes: list[int] = []
        for name, off, nbytes, shape, dtype, row_b in specs:
            v = slab_u8[off : off + nbytes].view(dtype).view(shape)
            views[name] = v
            base_ptrs.append(int(v.data_ptr()))
            row_bytes.append(row_b)
        return slab_u8, views, tuple(base_ptrs), tuple(row_bytes)

    def fill_post_combat_obs_into_slab(
        self,
        env_indices_i32: np.ndarray,
        dst_base_ptrs: tuple[int, ...],
        dst_row_bytes: tuple[int, ...],
        dst_offset: int,
    ) -> None:
        """Write C++ post-combat public snapshots directly into a pre-allocated slab at `dst_offset`."""
        cnt = int(env_indices_i32.size)
        if cnt <= 0:
            return
        self._pc_indices_np[:cnt] = env_indices_i32
        off = int(dst_offset)
        ptrs = [
            ctypes.cast(bp + off * rb, ptype)
            for bp, rb, (_, _, _, ptype) in zip(dst_base_ptrs, dst_row_bytes, self._pub_obs_tail_defs)
        ]
        self.lib.e2e_v3_vec_get_post_combat_obs(self._vec, self._p_pc_idx, cnt, *ptrs)

    def step_inplace(self) -> None:
        """Zero-overhead C++ step reading directly from `self.actions_buf` with no Python dict allocations."""
        self.lib.e2e_v3_vec_step_batch(
            self._vec, self._p_acts, *self._obs_ptrs, *self._priv_ptrs, *self._info_ptrs
        )
        if self._lethal_enabled:
            self.lib.e2e_v3_vec_get_last_lethal_flags(self._vec, self._p_l_ovr, self._p_l_fnd)
        if self._hard_seed_ever_enabled and hasattr(self.lib, "e2e_v3_vec_get_last_hard_seed_flags"):
            self.lib.e2e_v3_vec_get_last_hard_seed_flags(self._vec, self._p_was_hard)
        if self._event_curric_ever_enabled and hasattr(self.lib, "e2e_v3_vec_get_last_event_curric_flags"):
            self.lib.e2e_v3_vec_get_last_event_curric_flags(self._vec, self._p_was_evc)
        if self._domino_enabled and hasattr(self.lib, "e2e_v3_vec_get_env_z"):
            self.lib.e2e_v3_vec_get_env_z(self._vec, self._p_env_z)

    def set_lethal(self, prob: float = 0.0, max_expansions: int = 128) -> None:
        p = float(prob)
        self._lethal_enabled = p > 0.0
        if not hasattr(self.lib, "e2e_v3_vec_set_lethal"):
            if p > 0.0:
                raise RuntimeError("Loaded libsts2_env does not export e2e_v3_vec_set_lethal")
            return
        self.lib.e2e_v3_vec_set_lethal(self._vec, p, int(max_expansions))
        self.lethal_overridden.zero_()
        self.lethal_found.zero_()

    def set_dense_reward(self, enabled: bool) -> None:
        if not hasattr(self.lib, "e2e_v3_vec_set_dense_reward"):
            if enabled:
                raise RuntimeError("Loaded libsts2_env does not export e2e_v3_vec_set_dense_reward")
            return
        self.lib.e2e_v3_vec_set_dense_reward(self._vec, 1 if enabled else 0)

    def set_card_ban(self, prob: float, card_ids: list[int] | tuple[int, ...] = ()) -> None:
        if not hasattr(self.lib, "e2e_v3_vec_set_card_ban"):
            if prob > 0.0:
                raise RuntimeError("Loaded libsts2_env does not export e2e_v3_vec_set_card_ban")
            return
        if card_ids:
            arr = (ctypes.c_int32 * len(card_ids))(*[int(x) for x in card_ids])
            self.lib.e2e_v3_vec_set_card_ban(self._vec, float(prob), arr, len(card_ids))
        else:
            self.lib.e2e_v3_vec_set_card_ban(self._vec, float(prob), None, 0)

    def set_card_ban_groups(self, prob: float, groups: list[list[int]] | tuple[list[int], ...] = ()) -> None:
        if not hasattr(self.lib, "e2e_v3_vec_set_card_ban_groups"):
            if prob > 0.0:
                raise RuntimeError("Loaded libsts2_env does not export e2e_v3_vec_set_card_ban_groups")
            return
        non_empty = [g for g in groups if g]
        if non_empty:
            flat = [int(x) for g in non_empty for x in g]
            sizes = [len(g) for g in non_empty]
            f_arr = (ctypes.c_int32 * len(flat))(*flat)
            s_arr = (ctypes.c_int32 * len(sizes))(*sizes)
            self.lib.e2e_v3_vec_set_card_ban_groups(self._vec, float(prob), f_arr, s_arr, len(sizes))
        else:
            self.lib.e2e_v3_vec_set_card_ban_groups(self._vec, float(prob), None, None, 0)

    def set_map_dag_v32(self, enabled: bool) -> None:
        if not hasattr(self.lib, "e2e_v3_vec_set_map_dag_v32"):
            if enabled:
                raise RuntimeError("Loaded libsts2_env does not export e2e_v3_vec_set_map_dag_v32")
            return
        self.lib.e2e_v3_vec_set_map_dag_v32(self._vec, 1 if enabled else 0)
        if hasattr(self, "_obs_ptrs"):
            self.refresh_obs()

    def set_allow_cross_class(self, enabled: bool) -> None:
        if not hasattr(self.lib, "e2e_v3_vec_set_allow_cross_class"):
            if enabled:
                raise RuntimeError("Loaded libsts2_env does not export e2e_v3_vec_set_allow_cross_class")
            return
        self.lib.e2e_v3_vec_set_allow_cross_class(self._vec, 1 if enabled else 0)

    def set_domino(
        self,
        z_probs: list[float] | tuple[float, ...],
        sym_drop_prob: float = 0.0,
        sym_drop_pool: list[int] | tuple[int, ...] = (),
    ) -> None:
        if not hasattr(self.lib, "e2e_v3_vec_set_domino"):
            if len(z_probs) > 1:
                raise RuntimeError("Loaded libsts2_env does not export e2e_v3_vec_set_domino")
            return
        k = max(1, len(z_probs))
        self._domino_enabled = k > 1
        p_arr = (ctypes.c_float * k)(*[float(x) for x in z_probs])
        if sym_drop_pool:
            c_arr = (ctypes.c_int32 * len(sym_drop_pool))(*[int(x) for x in sym_drop_pool])
            self.lib.e2e_v3_vec_set_domino(self._vec, p_arr, k, float(sym_drop_prob), c_arr, len(sym_drop_pool))
        else:
            self.lib.e2e_v3_vec_set_domino(self._vec, p_arr, k, float(sym_drop_prob), None, 0)

    def sync_env_z(self) -> None:
        if hasattr(self.lib, "e2e_v3_vec_get_env_z"):
            self.lib.e2e_v3_vec_get_env_z(self._vec, self._p_env_z)

    def set_auto_ban(
        self,
        prob: float,
        card_ids: list[int] | tuple[int, ...] = (),
        weights: list[float] | tuple[float, ...] = (),
        ban_k: int = 10,
    ) -> None:
        if not hasattr(self.lib, "e2e_v3_vec_set_auto_ban"):
            if prob > 0.0:
                raise RuntimeError("Loaded libsts2_env does not export e2e_v3_vec_set_auto_ban")
            return
        n = min(len(card_ids), len(weights))
        if n > 0:
            c_arr = (ctypes.c_int32 * n)(*[int(x) for x in card_ids[:n]])
            w_arr = (ctypes.c_float * n)(*[float(x) for x in weights[:n]])
            self.lib.e2e_v3_vec_set_auto_ban(self._vec, float(prob), c_arr, w_arr, n, int(ban_k))
        else:
            self.lib.e2e_v3_vec_set_auto_ban(self._vec, float(prob), None, None, 0, int(ban_k))

    def set_combo_packs(
        self,
        prob: float,
        packs: list[list[int]] | tuple[list[int], ...] = (),
        crutch_ids: list[int] | tuple[int, ...] = (),
    ) -> None:
        if not hasattr(self.lib, "e2e_v3_vec_set_combo_packs"):
            if prob > 0.0:
                raise RuntimeError("Loaded libsts2_env does not export e2e_v3_vec_set_combo_packs")
            return
        non_empty = [p for p in packs if p]
        flat = [int(x) for p in non_empty for x in p]
        sizes = [len(p) for p in non_empty]
        f_arr = (ctypes.c_int32 * len(flat))(*flat) if flat else None
        s_arr = (ctypes.c_int32 * len(sizes))(*sizes) if sizes else None
        c_arr = (ctypes.c_int32 * len(crutch_ids))(*[int(x) for x in crutch_ids]) if crutch_ids else None
        self.lib.e2e_v3_vec_set_combo_packs(
            self._vec, float(prob), f_arr, s_arr, len(sizes), c_arr, len(crutch_ids)
        )

    def set_hard_seed(self, prob: float, max_retries: int = 2, boundary_retries: int | None = None) -> None:
        if prob > 0.0:
            self._hard_seed_ever_enabled = True
        if boundary_retries is not None and hasattr(self.lib, "e2e_v3_vec_set_hard_seed_v4"):
            self.lib.e2e_v3_vec_set_hard_seed_v4(self._vec, float(prob), int(max_retries), int(boundary_retries))
            return
        if not hasattr(self.lib, "e2e_v3_vec_set_hard_seed"):
            if prob > 0.0:
                raise RuntimeError("Loaded libsts2_env does not export e2e_v3_vec_set_hard_seed")
            return
        self.lib.e2e_v3_vec_set_hard_seed(self._vec, float(prob), int(max_retries))

    def set_event_curric(self, prob: float) -> None:
        p = float(prob)
        if p > 0.0:
            self._event_curric_ever_enabled = True
        if not hasattr(self.lib, "e2e_v3_vec_set_event_curric"):
            if p > 0.0:
                raise RuntimeError("Loaded libsts2_env does not export e2e_v3_vec_set_event_curric")
            return
        self.lib.e2e_v3_vec_set_event_curric(self._vec, p)

    def get_hard_seed_stats(self) -> dict[str, int]:
        arr = np.zeros((8,), dtype=np.int64)
        if hasattr(self.lib, "e2e_v3_vec_get_hard_seed_stats"):
            self.lib.e2e_v3_vec_get_hard_seed_stats(self._vec, arr.ctypes.data_as(ctypes.POINTER(ctypes.c_int64)))
        return {
            "probe_pool": int(arr[0]),
            "bnd_pool": int(arr[1]),
            "fresh_wins": int(arr[2]),
            "fresh_losses": int(arr[3]),
            "probe_wins": int(arr[4]),
            "probe_losses": int(arr[5]),
            "bnd_wins": int(arr[6]),
            "bnd_losses": int(arr[7]),
        }

    def drain_completed_runs(self) -> tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
        if not hasattr(self.lib, "e2e_v3_vec_drain_completed_runs"):
            z0 = np.empty((0,), dtype=np.int32)
            u0 = np.empty((0,), dtype=np.uint8)
            return z0, u0, u0, u0, np.empty((0, 64), dtype=np.uint16)
        cnt = int(
            self.lib.e2e_v3_vec_drain_completed_runs(
                self._vec,
                self._dr_env_idx.ctypes.data_as(ctypes.POINTER(ctypes.c_int32)),
                self._dr_z.ctypes.data_as(ctypes.POINTER(ctypes.c_uint8)),
                self._dr_won.ctypes.data_as(ctypes.POINTER(ctypes.c_uint8)),
                self._dr_dlen.ctypes.data_as(ctypes.POINTER(ctypes.c_uint8)),
                self._dr_cards.ctypes.data_as(ctypes.POINTER(ctypes.c_uint16)),
                self._dr_max,
            )
        )
        if cnt <= 0:
            z0 = np.empty((0,), dtype=np.int32)
            u0 = np.empty((0,), dtype=np.uint8)
            return z0, u0, u0, u0, np.empty((0, 64), dtype=np.uint16)
        return (
            self._dr_env_idx[:cnt].copy(),
            self._dr_z[:cnt].copy(),
            self._dr_won[:cnt].copy(),
            self._dr_dlen[:cnt].copy(),
            self._dr_cards[:cnt].copy(),
        )

    def drain_pick_stats(self, vocab_sz: int = 719) -> tuple[np.ndarray, np.ndarray]:
        off = np.zeros((vocab_sz,), dtype=np.uint64)
        pck = np.zeros((vocab_sz,), dtype=np.uint64)
        if hasattr(self.lib, "e2e_v3_vec_drain_pick_stats"):
            self.lib.e2e_v3_vec_drain_pick_stats(
                self._vec,
                off.ctypes.data_as(ctypes.POINTER(ctypes.c_uint64)),
                pck.ctypes.data_as(ctypes.POINTER(ctypes.c_uint64)),
                int(vocab_sz),
            )
        return off, pck

    def set_character(self, character: str) -> None:
        if character not in CHARACTER_MODE_MAP:
            raise ValueError(f"Unknown character {character!r}; expected one of {tuple(CHARACTER_MODE_MAP)}")
        self.character = character
        if not hasattr(self.lib, "e2e_v3_vec_set_character"):
            if character != "ironclad":
                raise RuntimeError("Loaded libsts2_env does not export e2e_v3_vec_set_character")
            return
        self.lib.e2e_v3_vec_set_character(self._vec, CHARACTER_MODE_MAP[character])
        if hasattr(self, "_obs_ptrs"):
            self.refresh_obs()

    def set_curriculum(
        self,
        warmup_inject_prob: float = 0.0,
        combat_practice_prob: float = 0.50,
        ascension: int = -1,
    ) -> None:
        self.lib.e2e_v3_vec_set_curriculum(
            self._vec, float(warmup_inject_prob), float(combat_practice_prob), int(ascension)
        )

    def reset_all(self, seed: int) -> None:
        self.lib.e2e_v3_vec_reset_all(self._vec, int(seed))
        self.sync_env_z()
        self.refresh_obs()

    def refresh_obs(self) -> dict[str, torch.Tensor]:
        self.lib.e2e_v3_vec_get_obs(self._vec, *self._obs_ptrs, *self._priv_ptrs)
        return self.obs_dict()

    def obs_dict(self) -> dict[str, torch.Tensor]:
        d = {
            "globals": self.globals,
            "relics": self.relics,
            "act_types": self.act_types,
            "act_eids": self.act_eids,
            "act_feats": self.act_feats,
            "deck_eids": self.deck_eids,
            "deck_counts": self.deck_counts,
            "deck_meta": self.deck_meta,
            "relic_eids": self.relic_eids,
            "p_pwr_ids": self.p_pwr_ids,
            "p_pwr_amts": self.p_pwr_amts,
            "e_pwr_tok": self.e_pwr_tok,
            "e_pwr_ids": self.e_pwr_ids,
            "e_pwr_amts": self.e_pwr_amts,
            "cand_mask": self.cand_mask,
            "cand_src": self.cand_src,
            "cand_dst": self.cand_dst,
            "cand_sem": self.cand_sem,
            "cand_feats": self.cand_feats,
            "is_macro": self.is_macro,
        }
        if self.emit_priv:
            d["priv_globals"] = self.priv_globals
            d["priv_tok_types"] = self.priv_tok_types
            d["priv_tok_eids"] = self.priv_tok_eids
            d["priv_tok_feats"] = self.priv_tok_feats
        return d

    def step(self, cand_indices: torch.Tensor | np.ndarray) -> tuple[dict[str, torch.Tensor], dict[str, torch.Tensor]]:
        if isinstance(cand_indices, torch.Tensor):
            if (
                cand_indices.device.type != "cpu"
                or cand_indices.dtype != torch.int32
                or cand_indices.shape != self.actions_buf.shape
                or not cand_indices.is_contiguous()
                or cand_indices.data_ptr() != self.actions_buf.data_ptr()
            ):
                self.actions_buf.copy_(cand_indices, non_blocking=False)
        else:
            self.actions_buf.copy_(torch.from_numpy(np.asarray(cand_indices, dtype=np.int32)))

        self.lib.e2e_v3_vec_step_batch(
            self._vec, self._p_acts, *self._obs_ptrs, *self._priv_ptrs, *self._info_ptrs
        )
        if self._lethal_enabled:
            self.lib.e2e_v3_vec_get_last_lethal_flags(self._vec, self._p_l_ovr, self._p_l_fnd)
        if self._hard_seed_ever_enabled and hasattr(self.lib, "e2e_v3_vec_get_last_hard_seed_flags"):
            self.lib.e2e_v3_vec_get_last_hard_seed_flags(self._vec, self._p_was_hard)
        if self._event_curric_ever_enabled and hasattr(self.lib, "e2e_v3_vec_get_last_event_curric_flags"):
            self.lib.e2e_v3_vec_get_last_event_curric_flags(self._vec, self._p_was_evc)
        if self._domino_enabled and hasattr(self.lib, "e2e_v3_vec_get_env_z"):
            self.lib.e2e_v3_vec_get_env_z(self._vec, self._p_env_z)
        info = {
            "rewards_win": self.rewards_win,
            "rewards_mile": self.rewards_mile,
            "dones": self.dones,
            "wons": self.wons,
            "was_practice": self.was_practice,
            "prac_pool_id": self.prac_pool_id,
            "combat_ended": self.combat_ended,
            "combat_end_hp_frac": self.combat_end_hp_frac,
            "ep_act": self.ep_act,
            "ep_floor": self.ep_floor,
            "ep_hp": self.ep_hp,
            "prac_hp_delta_frac": self.prac_hp_delta_frac,
            "prac_enemy_stripped": self.prac_enemy_stripped,
            "prac_double_boss_win": self.prac_double_boss_win,
            "lethal_overridden": self.lethal_overridden,
            "lethal_found": self.lethal_found,
            "was_hard_seed": self.was_hard_seed,
            "was_event_curric": self.was_event_curric,
        }
        return self.obs_dict(), info

    def get_post_combat_obs(self, env_indices: torch.Tensor | np.ndarray) -> dict[str, torch.Tensor]:
        idx_t = env_indices if isinstance(env_indices, torch.Tensor) else torch.as_tensor(env_indices, dtype=torch.int32)
        idx_t = idx_t.to(dtype=torch.int32, device="cpu").contiguous()
        cnt = int(idx_t.numel())
        self._pc_indices[:cnt].copy_(idx_t)
        self.lib.e2e_v3_vec_get_post_combat_obs(self._vec, self._p_pc_idx, cnt, *self._pc_obs_ptrs)
        return {
            "globals": self._pc_globals[:cnt],
            "relics": self._pc_relics[:cnt],
            "act_types": self._pc_act_types[:cnt],
            "act_eids": self._pc_act_eids[:cnt],
            "act_feats": self._pc_act_feats[:cnt],
            "deck_eids": self._pc_deck_eids[:cnt],
            "deck_counts": self._pc_deck_counts[:cnt],
            "deck_meta": self._pc_deck_meta[:cnt],
            "relic_eids": self._pc_relic_eids[:cnt],
            "p_pwr_ids": self._pc_p_pwr_ids[:cnt],
            "p_pwr_amts": self._pc_p_pwr_amts[:cnt],
            "e_pwr_tok": self._pc_e_pwr_tok[:cnt],
            "e_pwr_ids": self._pc_e_pwr_ids[:cnt],
            "e_pwr_amts": self._pc_e_pwr_amts[:cnt],
            "cand_mask": self._pc_cmask[:cnt],
            "cand_src": self._pc_csrc[:cnt],
            "cand_dst": self._pc_cdst[:cnt],
            "cand_sem": self._pc_csem[:cnt],
            "cand_feats": self._pc_cfeats[:cnt],
            "is_macro": self._pc_macro[:cnt],
        }

    def get_pool_stats(self) -> tuple[list[int], list[int]]:
        c4 = (ctypes.c_int32 * 4)()
        f4 = (ctypes.c_int32 * 4)()
        self.lib.e2e_v3_get_pool_stats(self._vec, c4, f4)
        return [int(c4[i]) for i in range(4)], [int(f4[i]) for i in range(4)]

    def get_mcts_meta(self) -> tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
        if not hasattr(self, "_mcts_is_fc"):
            u8_p = ctypes.POINTER(ctypes.c_uint8)
            self._mcts_is_fc = np.zeros(self.n_envs, dtype=np.uint8)
            self._mcts_nleg = np.zeros(self.n_envs, dtype=np.uint8)
            self._mcts_act = np.zeros(self.n_envs, dtype=np.uint8)
            self._mcts_rk = np.zeros(self.n_envs, dtype=np.uint8)
            self._p_mcts_meta = (
                self._mcts_is_fc.ctypes.data_as(u8_p),
                self._mcts_nleg.ctypes.data_as(u8_p),
                self._mcts_act.ctypes.data_as(u8_p),
                self._mcts_rk.ctypes.data_as(u8_p),
            )
        self.lib.e2e_v3_vec_get_mcts_meta(self._vec, *self._p_mcts_meta)
        return self._mcts_is_fc, self._mcts_nleg, self._mcts_act, self._mcts_rk

    def close(self) -> None:
        if getattr(self, "_vec", None):
            self.lib.e2e_v3_vec_destroy(self._vec)
            self._vec = None

    def __del__(self) -> None:
        self.close()
