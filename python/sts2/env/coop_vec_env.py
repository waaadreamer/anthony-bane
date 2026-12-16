"""Vectorized C++20 2-Player Co-op STS2 v0.115.0 Environment (STSN-2P T=256, M=128)."""
from __future__ import annotations

import ctypes
from pathlib import Path
from typing import Any

import numpy as np
import torch

COOP_NUM_PLAYERS = 2
COOP_GLOBAL_F = 160
COOP_RELIC_BITS = 208
COOP_PLAYER_CTX_F = 8
COOP_SHARED_CTX_F = 8
COOP_GLOBAL_TOKENS = 3
COOP_POOLED_SLOTS = 10
COOP_MAX_ACTIVE = 67
COOP_BASE_SEQ_LEN = 80
COOP_FULL_SEQ_LEN = 256
COOP_TOKEN_F = 24
COOP_MAX_DECK_BAG = 48
COOP_MAX_RELIC_BAG = 40
COOP_MAX_POWERS = 20
COOP_MAX_ENEMIES = 6
COOP_MAX_CANDS = 128
COOP_CAND_F = 32
COOP_CAND_SEM_VOCAB = 44
COOP_PRIV_GLOBAL_F = 32
COOP_PRIV_MAX_TOKENS = 32
COOP_PRIV_TOK_F = 12
COOP_NUM_CHAR_PAIRS = 21

COOP_CHAR_PAIRS: list[tuple[int, int]] = [
    (i, j) for i in range(6) for j in range(i, 6)
]
assert len(COOP_CHAR_PAIRS) == COOP_NUM_CHAR_PAIRS

_DEFAULT_LIB_PATH = Path(__file__).resolve().parents[3] / "build" / "libsts2_coop_env.so"


def _ptr(arr: np.ndarray | None, ctype: Any) -> Any:
    if arr is None:
        return None
    return arr.ctypes.data_as(ctypes.POINTER(ctype))


class CoopVecEnv:
    """High-throughput multithreaded 2P Co-op STS2 vectorized environment."""

    def __init__(
        self,
        num_envs: int,
        seed: int = 1,
        ascension: int = 10,
        fixed_pair_idx: int = -1,
        include_priv: bool = True,
        lib_path: str | Path | None = None,
    ) -> None:
        self.num_envs = int(num_envs)
        self.ascension = int(ascension)
        self.fixed_pair_idx = int(fixed_pair_idx)
        self.include_priv = bool(include_priv)

        lp = Path(lib_path) if lib_path is not None else _DEFAULT_LIB_PATH
        if not lp.exists():
            raise FileNotFoundError(f"libsts2_coop_env.so not found at {lp}; run `make build/libsts2_coop_env.so`.")
        self._lib = ctypes.CDLL(str(lp))
        self._bind()
        self._handle = self._lib.coop_env_create(
            self.num_envs,
            ctypes.c_uint64(seed),
            ctypes.c_uint8(self.ascension),
            ctypes.c_int8(self.fixed_pair_idx),
        )
        if not self._handle:
            raise RuntimeError("coop_env_create returned NULL")

        N = self.num_envs
        self.globals_2p = np.zeros((N, 2, COOP_GLOBAL_F), dtype=np.float32)
        self.relic_bits_2p = np.zeros((N, 2, COOP_RELIC_BITS), dtype=np.float32)
        self.player_2p_ctx = np.zeros((N, 2, COOP_PLAYER_CTX_F), dtype=np.float32)
        self.shared_2p_ctx = np.zeros((N, COOP_SHARED_CTX_F), dtype=np.float32)
        self.act_types = np.zeros((N, COOP_MAX_ACTIVE), dtype=np.int32)
        self.act_eids = np.zeros((N, COOP_MAX_ACTIVE), dtype=np.int32)
        self.act_feats = np.zeros((N, COOP_MAX_ACTIVE, COOP_TOKEN_F), dtype=np.float32)
        self.act_owners = np.zeros((N, COOP_MAX_ACTIVE), dtype=np.uint8)
        self.deck_eids_2p = np.zeros((N, 2, COOP_MAX_DECK_BAG), dtype=np.int32)
        self.deck_counts_2p = np.zeros((N, 2, COOP_MAX_DECK_BAG, 3), dtype=np.uint8)
        self.deck_meta_2p = np.zeros((N, 2, COOP_MAX_DECK_BAG, 2), dtype=np.uint8)
        self.relic_eids_2p = np.zeros((N, 2, COOP_MAX_RELIC_BAG), dtype=np.int32)
        self.p_pwr_ids_2p = np.zeros((N, 2, COOP_MAX_POWERS), dtype=np.int16)
        self.p_pwr_amts_2p = np.zeros((N, 2, COOP_MAX_POWERS), dtype=np.int16)
        self.e_pwr_tok = np.zeros((N, COOP_MAX_ENEMIES), dtype=np.uint8)
        self.e_pwr_ids = np.zeros((N, COOP_MAX_ENEMIES, COOP_MAX_POWERS), dtype=np.int16)
        self.e_pwr_amts = np.zeros((N, COOP_MAX_ENEMIES, COOP_MAX_POWERS), dtype=np.int16)
        self.cand_mask = np.zeros((N, COOP_MAX_CANDS), dtype=np.uint8)
        self.cand_src_tok = np.zeros((N, COOP_MAX_CANDS), dtype=np.int16)
        self.cand_dst_tok = np.zeros((N, COOP_MAX_CANDS), dtype=np.int16)
        self.cand_sem_type = np.zeros((N, COOP_MAX_CANDS), dtype=np.int16)
        self.cand_feats = np.zeros((N, COOP_MAX_CANDS, COOP_CAND_F), dtype=np.float32)
        self.cand_env_act_id = np.zeros((N, COOP_MAX_CANDS), dtype=np.int32)
        self.cand_owners = np.zeros((N, COOP_MAX_CANDS), dtype=np.uint8)
        self.is_macro = np.zeros((N,), dtype=np.uint8)

        if self.include_priv:
            self.priv_globals: np.ndarray | None = np.zeros((N, COOP_PRIV_GLOBAL_F), dtype=np.float32)
            self.priv_tok_types: np.ndarray | None = np.zeros((N, COOP_PRIV_MAX_TOKENS), dtype=np.int32)
            self.priv_tok_eids: np.ndarray | None = np.zeros((N, COOP_PRIV_MAX_TOKENS), dtype=np.int32)
            self.priv_tok_feats: np.ndarray | None = np.zeros((N, COOP_PRIV_MAX_TOKENS, COOP_PRIV_TOK_F), dtype=np.float32)
        else:
            self.priv_globals = None
            self.priv_tok_types = None
            self.priv_tok_eids = None
            self.priv_tok_feats = None

        self.rew_win = np.zeros((N,), dtype=np.float32)
        self.rew_mile = np.zeros((N,), dtype=np.float32)
        self.rew_combat = np.zeros((N,), dtype=np.float32)
        self.done = np.zeros((N,), dtype=np.uint8)
        self.won = np.zeros((N,), dtype=np.uint8)
        self.combat_ended = np.zeros((N,), dtype=np.uint8)
        self.post_hp0 = np.zeros((N,), dtype=np.float32)
        self.post_hp1 = np.zeros((N,), dtype=np.float32)
        self.floor = np.zeros((N,), dtype=np.uint8)
        self.act = np.zeros((N,), dtype=np.uint8)
        self.last_step_tier = np.zeros((N,), dtype=np.uint8)
        self.last_step_pair = np.zeros((N,), dtype=np.uint8)
        self._pair_buf = np.zeros((N,), dtype=np.uint8)
        self._bppo_stats_buf = np.zeros((8,), dtype=np.int64)

    def _bind(self) -> None:
        c_f = ctypes.POINTER(ctypes.c_float)
        c_i32 = ctypes.POINTER(ctypes.c_int32)
        c_i16 = ctypes.POINTER(ctypes.c_int16)
        c_u8 = ctypes.POINTER(ctypes.c_uint8)
        obs_args = [
            c_f, c_f, c_f, c_f,
            c_i32, c_i32, c_f, c_u8,
            c_i32, c_u8, c_u8, c_i32,
            c_i16, c_i16, c_u8, c_i16, c_i16,
            c_u8, c_i16, c_i16, c_i16, c_f, c_i32, c_u8, c_u8,
            c_f, c_i32, c_i32, c_f,
        ]
        self._lib.coop_env_create.argtypes = [ctypes.c_int32, ctypes.c_uint64, ctypes.c_uint8, ctypes.c_int8]
        self._lib.coop_env_create.restype = ctypes.c_void_p
        self._lib.coop_env_destroy.argtypes = [ctypes.c_void_p]
        self._lib.coop_env_destroy.restype = None
        self._lib.coop_env_reset.argtypes = [ctypes.c_void_p] + obs_args
        self._lib.coop_env_reset.restype = None
        self._lib.coop_env_step.argtypes = (
            [ctypes.c_void_p, c_i32, c_f, c_f, c_f, c_u8, c_u8, c_u8, c_f, c_f, c_u8, c_u8]
            + obs_args
            + [ctypes.c_int32]
        )
        self._lib.coop_env_step.restype = None
        self._lib.coop_env_get_pair_indices.argtypes = [ctypes.c_void_p, c_u8]
        self._lib.coop_env_get_pair_indices.restype = None
        self._has_bppo_api = hasattr(self._lib, "coop_env_set_bppo_config")
        if self._has_bppo_api:
            self._lib.coop_env_set_bppo_config.argtypes = [
                ctypes.c_void_p, ctypes.c_float, ctypes.c_int32, ctypes.c_int32, ctypes.c_float
            ]
            self._lib.coop_env_set_bppo_config.restype = None
            self._lib.coop_env_set_pair_weights.argtypes = [ctypes.c_void_p, c_f]
            self._lib.coop_env_set_pair_weights.restype = None
            self._lib.coop_env_get_last_step_meta.argtypes = [ctypes.c_void_p, c_u8, c_u8]
            self._lib.coop_env_get_last_step_meta.restype = None
            self._lib.coop_env_get_bppo_stats.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_int64)]
            self._lib.coop_env_get_bppo_stats.restype = None

    def _obs_cargs(self) -> list[Any]:
        return [
            _ptr(self.globals_2p, ctypes.c_float),
            _ptr(self.relic_bits_2p, ctypes.c_float),
            _ptr(self.player_2p_ctx, ctypes.c_float),
            _ptr(self.shared_2p_ctx, ctypes.c_float),
            _ptr(self.act_types, ctypes.c_int32),
            _ptr(self.act_eids, ctypes.c_int32),
            _ptr(self.act_feats, ctypes.c_float),
            _ptr(self.act_owners, ctypes.c_uint8),
            _ptr(self.deck_eids_2p, ctypes.c_int32),
            _ptr(self.deck_counts_2p, ctypes.c_uint8),
            _ptr(self.deck_meta_2p, ctypes.c_uint8),
            _ptr(self.relic_eids_2p, ctypes.c_int32),
            _ptr(self.p_pwr_ids_2p, ctypes.c_int16),
            _ptr(self.p_pwr_amts_2p, ctypes.c_int16),
            _ptr(self.e_pwr_tok, ctypes.c_uint8),
            _ptr(self.e_pwr_ids, ctypes.c_int16),
            _ptr(self.e_pwr_amts, ctypes.c_int16),
            _ptr(self.cand_mask, ctypes.c_uint8),
            _ptr(self.cand_src_tok, ctypes.c_int16),
            _ptr(self.cand_dst_tok, ctypes.c_int16),
            _ptr(self.cand_sem_type, ctypes.c_int16),
            _ptr(self.cand_feats, ctypes.c_float),
            _ptr(self.cand_env_act_id, ctypes.c_int32),
            _ptr(self.cand_owners, ctypes.c_uint8),
            _ptr(self.is_macro, ctypes.c_uint8),
            _ptr(self.priv_globals, ctypes.c_float),
            _ptr(self.priv_tok_types, ctypes.c_int32),
            _ptr(self.priv_tok_eids, ctypes.c_int32),
            _ptr(self.priv_tok_feats, ctypes.c_float),
        ]

    def reset(self) -> dict[str, np.ndarray]:
        self._lib.coop_env_reset(self._handle, *self._obs_cargs())
        return self.obs_dict()

    def step_cand_indices(self, cand_indices: np.ndarray, auto_reset: bool = True) -> tuple[dict[str, np.ndarray], dict[str, np.ndarray]]:
        idx = np.asarray(cand_indices, dtype=np.int64)
        env_acts = self.cand_env_act_id[np.arange(self.num_envs), idx].astype(np.int32, copy=False)
        return self.step_env_actions(env_acts, auto_reset=auto_reset)

    def step(self, cand_indices: np.ndarray, auto_reset: bool = True) -> tuple[dict[str, np.ndarray], dict[str, np.ndarray]]:
        return self.step_cand_indices(cand_indices, auto_reset=auto_reset)

    def step_env_actions(self, joint_actions: np.ndarray, auto_reset: bool = True) -> tuple[dict[str, np.ndarray], dict[str, np.ndarray]]:
        acts = np.ascontiguousarray(joint_actions, dtype=np.int32)
        if acts.shape != (self.num_envs,):
            raise ValueError(f"Expected joint_actions shape ({self.num_envs},), got {acts.shape}")
        self._lib.coop_env_step(
            self._handle,
            _ptr(acts, ctypes.c_int32),
            _ptr(self.rew_win, ctypes.c_float),
            _ptr(self.rew_mile, ctypes.c_float),
            _ptr(self.rew_combat, ctypes.c_float),
            _ptr(self.done, ctypes.c_uint8),
            _ptr(self.won, ctypes.c_uint8),
            _ptr(self.combat_ended, ctypes.c_uint8),
            _ptr(self.post_hp0, ctypes.c_float),
            _ptr(self.post_hp1, ctypes.c_float),
            _ptr(self.floor, ctypes.c_uint8),
            _ptr(self.act, ctypes.c_uint8),
            *self._obs_cargs(),
            ctypes.c_int32(1 if auto_reset else 0),
        )
        if self._has_bppo_api:
            self._lib.coop_env_get_last_step_meta(
                self._handle,
                _ptr(self.last_step_tier, ctypes.c_uint8),
                _ptr(self.last_step_pair, ctypes.c_uint8),
            )
        else:
            self.last_step_tier.fill(0)
            self._lib.coop_env_get_pair_indices(self._handle, _ptr(self.last_step_pair, ctypes.c_uint8))
        info = {
            "rew_win": self.rew_win,
            "rew_mile": self.rew_mile,
            "rew_combat": self.rew_combat,
            "done": self.done,
            "won": self.won,
            "combat_ended": self.combat_ended,
            "post_hp0": self.post_hp0,
            "post_hp1": self.post_hp1,
            "floor": self.floor,
            "act": self.act,
            "seed_tier": self.last_step_tier,
            "pair_id": self.last_step_pair,
        }
        return self.obs_dict(), info

    def set_bppo_config(
        self,
        hard_seed_prob: float,
        probe_retries: int = 2,
        boundary_retries: int = 6,
        boundary_pick_prob: float = 0.65,
    ) -> None:
        if not self._has_bppo_api:
            raise RuntimeError("libsts2_coop_env.so missing coop_env_set_bppo_config; rebuild lib.")
        self._lib.coop_env_set_bppo_config(
            self._handle,
            ctypes.c_float(hard_seed_prob),
            ctypes.c_int32(probe_retries),
            ctypes.c_int32(boundary_retries),
            ctypes.c_float(boundary_pick_prob),
        )

    def set_pair_weights(self, weights: np.ndarray | list[float] | None) -> None:
        if not self._has_bppo_api:
            if weights is not None:
                raise RuntimeError("libsts2_coop_env.so missing coop_env_set_pair_weights; rebuild lib.")
            return
        if weights is None:
            self._lib.coop_env_set_pair_weights(self._handle, None)
            return
        arr = np.ascontiguousarray(weights, dtype=np.float32)
        if arr.shape != (COOP_NUM_CHAR_PAIRS,):
            raise ValueError(f"Expected pair weights shape ({COOP_NUM_CHAR_PAIRS},), got {arr.shape}")
        self._lib.coop_env_set_pair_weights(self._handle, _ptr(arr, ctypes.c_float))

    def get_bppo_stats(self) -> dict[str, int]:
        if not self._has_bppo_api:
            return {
                "probe_pool": 0, "bnd_pool": 0,
                "fresh_wins": 0, "fresh_losses": 0,
                "probe_wins": 0, "probe_losses": 0,
                "bnd_wins": 0, "bnd_losses": 0,
            }
        self._lib.coop_env_get_bppo_stats(self._handle, _ptr(self._bppo_stats_buf, ctypes.c_int64))
        b = self._bppo_stats_buf
        return {
            "probe_pool": int(b[0]),
            "bnd_pool": int(b[1]),
            "fresh_wins": int(b[2]),
            "fresh_losses": int(b[3]),
            "probe_wins": int(b[4]),
            "probe_losses": int(b[5]),
            "bnd_wins": int(b[6]),
            "bnd_losses": int(b[7]),
        }

    def get_pair_indices(self) -> np.ndarray:
        self._lib.coop_env_get_pair_indices(self._handle, _ptr(self._pair_buf, ctypes.c_uint8))
        return self._pair_buf.copy()

    def obs_dict(self) -> dict[str, np.ndarray]:
        d: dict[str, np.ndarray] = {
            "globals_2p": self.globals_2p,
            "relic_bits_2p": self.relic_bits_2p,
            "player_2p_ctx": self.player_2p_ctx,
            "shared_2p_ctx": self.shared_2p_ctx,
            "act_types": self.act_types,
            "act_eids": self.act_eids,
            "act_feats": self.act_feats,
            "act_owners": self.act_owners,
            "deck_eids_2p": self.deck_eids_2p,
            "deck_counts_2p": self.deck_counts_2p,
            "deck_meta_2p": self.deck_meta_2p,
            "relic_eids_2p": self.relic_eids_2p,
            "p_pwr_ids_2p": self.p_pwr_ids_2p,
            "p_pwr_amts_2p": self.p_pwr_amts_2p,
            "e_pwr_tok": self.e_pwr_tok,
            "e_pwr_ids": self.e_pwr_ids,
            "e_pwr_amts": self.e_pwr_amts,
            "cand_mask": self.cand_mask,
            "cand_src_tok": self.cand_src_tok,
            "cand_dst_tok": self.cand_dst_tok,
            "cand_sem_type": self.cand_sem_type,
            "cand_feats": self.cand_feats,
            "cand_env_act_id": self.cand_env_act_id,
            "cand_owners": self.cand_owners,
            "is_macro": self.is_macro,
        }
        if self.include_priv and self.priv_globals is not None:
            d["priv_globals"] = self.priv_globals
            d["priv_tok_types"] = self.priv_tok_types  # type: ignore[assignment]
            d["priv_tok_eids"] = self.priv_tok_eids  # type: ignore[assignment]
            d["priv_tok_feats"] = self.priv_tok_feats  # type: ignore[assignment]
        return d

    def obs_tensors(self, device: torch.device | str) -> dict[str, torch.Tensor]:
        return {k: torch.from_numpy(v).to(device, non_blocking=True) for k, v in self.obs_dict().items()}

    def close(self) -> None:
        if getattr(self, "_handle", None):
            self._lib.coop_env_destroy(self._handle)
            self._handle = None

    def __del__(self) -> None:
        self.close()
