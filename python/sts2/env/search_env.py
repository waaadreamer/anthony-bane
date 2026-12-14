"""Zero-copy C++20 <-> PyTorch bridge and observation buffers for `libsts2_search.so`."""
from __future__ import annotations

import ctypes
import os
import platform
from pathlib import Path
from typing import Any

import torch

ROOT = Path(__file__).resolve().parents[3]


def default_search_lib_path(root: str | Path | None = None) -> str:
    env_p = os.environ.get("STS2_SEARCH_LIB", "").strip()
    if env_p and os.path.exists(env_p):
        return env_p
    base = Path(root) if root else ROOT
    name = "sts2_search.dll" if platform.system() == "Windows" else "libsts2_search.so"
    return str(base / "build" / name)


def load_search_v3_lib(lib_path: str | None = None) -> ctypes.CDLL:
    path = lib_path or default_search_lib_path()
    lib = ctypes.CDLL(path)

    vp = ctypes.c_void_p
    i32 = ctypes.c_int32
    u64 = ctypes.c_uint64
    f32 = ctypes.c_float
    i32_p = ctypes.POINTER(ctypes.c_int32)
    i16_p = ctypes.POINTER(ctypes.c_int16)
    f32_p = ctypes.POINTER(ctypes.c_float)
    u8_p = ctypes.POINTER(ctypes.c_uint8)

    lib.s3_sizeof_run_state.argtypes = []
    lib.s3_sizeof_run_state.restype = i32

    lib.s3_get_schema_dims.argtypes = [i32_p]
    lib.s3_get_schema_dims.restype = None

    lib.s3_vec_create.argtypes = [i32, u64, i32]
    lib.s3_vec_create.restype = vp

    lib.s3_vec_destroy.argtypes = [vp]
    lib.s3_vec_destroy.restype = None

    lib.s3_vec_reset_all.argtypes = [vp, u64]
    lib.s3_vec_reset_all.restype = None

    if hasattr(lib, "s3_vec_set_character"):
        lib.s3_vec_set_character.argtypes = [vp, i32]
        lib.s3_vec_set_character.restype = None

    lib.s3_vec_set_fail_harvest.argtypes = [vp, i32]
    lib.s3_vec_set_fail_harvest.restype = None

    if hasattr(lib, "s3_vec_set_map_dag_v32"):
        lib.s3_vec_set_map_dag_v32.argtypes = [vp, i32]
        lib.s3_vec_set_map_dag_v32.restype = None

    if hasattr(lib, "s3_vec_set_allow_cross_class"):
        lib.s3_vec_set_allow_cross_class.argtypes = [vp, i32]
        lib.s3_vec_set_allow_cross_class.restype = None

    obs_args = [
        f32_p, f32_p,                      # globals, relic_bits
        i32_p, i32_p, f32_p,               # act_types, act_eids, act_feats
        i32_p, u8_p, u8_p,                 # deck_eids, deck_counts, deck_meta
        i32_p,                             # relic_eids
        i16_p, i16_p,                      # p_pwr_ids, p_pwr_amts
        u8_p, i16_p, i16_p,                # e_pwr_tok, e_pwr_ids, e_pwr_amts
        u8_p, i16_p, i16_p, i16_p, f32_p,  # cand_mask, cand_src, cand_dst, cand_sem, cand_feats
        u8_p,                              # is_macro
    ]
    priv_args = [f32_p, i32_p, i32_p, f32_p]

    lib.s3_vec_get_obs_subset.argtypes = [vp, i32_p, i32] + obs_args + [
        u8_p, u8_p, u8_p, u8_p, i16_p, i16_p,
    ]
    lib.s3_vec_get_obs_subset.restype = None

    lib.s3_vec_step_subset.argtypes = [
        vp, i32_p, i32_p, i32,
        u8_p, u8_p, u8_p, u8_p, u8_p, u8_p, u8_p, u8_p, i16_p,
    ]
    lib.s3_vec_step_subset.restype = None

    lib.s3_vec_get_fail_count.argtypes = [vp]
    lib.s3_vec_get_fail_count.restype = i32

    lib.s3_vec_get_fail_meta.argtypes = [vp, i32_p, u8_p, u8_p, u8_p, u8_p, u8_p]
    lib.s3_vec_get_fail_meta.restype = None

    lib.s3_vec_load_fails_into.argtypes = [vp, vp, i32_p, i32, u64]
    lib.s3_vec_load_fails_into.restype = None

    lib.s3_search_configure.argtypes = [
        vp, i32, i32, f32, f32, f32, f32, i32, f32, f32, f32, f32, i32, f32,
    ]
    lib.s3_search_configure.restype = None

    u64_p = ctypes.POINTER(ctypes.c_uint64)
    lib.s3_search_configure_hybrid.argtypes = [vp, i32, i32, i32, f32, i32, i32, i32]
    lib.s3_search_configure_hybrid.restype = None

    lib.s3_search_configure_hp_tiebreak.argtypes = [vp, f32, f32, f32]
    lib.s3_search_configure_hp_tiebreak.restype = None

    if hasattr(lib, "s3_search_configure_v4"):
        lib.s3_search_configure_v4.argtypes = [vp, i32, i32, i32, i32, f32]
        lib.s3_search_configure_v4.restype = None

    if hasattr(lib, "s3_search_set_auto_chain"):
        lib.s3_search_set_auto_chain.argtypes = [vp, i32]
        lib.s3_search_set_auto_chain.restype = None

    if hasattr(lib, "s3_search_set_potion_floor"):
        lib.s3_search_set_potion_floor.argtypes = [vp, f32]
        lib.s3_search_set_potion_floor.restype = None

    if hasattr(lib, "s3_search_set_boss_budget"):
        lib.s3_search_set_boss_budget.argtypes = [vp, i32, i32]
        lib.s3_search_set_boss_budget.restype = None

    if hasattr(lib, "s3_macro_1ply_select"):
        lib.s3_macro_1ply_select.argtypes = [vp, i32_p, i32, i32] + obs_args
        lib.s3_macro_1ply_select.restype = i32
        lib.s3_macro_1ply_choose.argtypes = [vp, i32, f32_p, f32_p, f32, u8_p, i32_p]
        lib.s3_macro_1ply_choose.restype = None

    if hasattr(lib, "s3_search_get_v4_stats"):
        lib.s3_search_get_v4_stats.argtypes = [vp, u64_p]
        lib.s3_search_get_v4_stats.restype = None

    if hasattr(lib, "s3_search_root_blunder_guard"):
        lib.s3_search_root_blunder_guard.argtypes = [vp, i32_p, i32_p, i32, u8_p, i32_p, u8_p]
        lib.s3_search_root_blunder_guard.restype = i32

    lib.s3_search_reset_stats.argtypes = [vp]
    lib.s3_search_reset_stats.restype = None

    lib.s3_search_get_stats.argtypes = [vp, u64_p]
    lib.s3_search_get_stats.restype = None

    lib.s3_solve_lethal_subset.argtypes = [vp, i32_p, i32, i32_p, u8_p]
    lib.s3_solve_lethal_subset.restype = i32

    lib.s3_turn_beam_select_leaves.argtypes = (
        [vp, i32_p, i32, i32_p, u64, i32, i32] + obs_args + priv_args + [u8_p, f32_p, u8_p]
    )
    lib.s3_turn_beam_select_leaves.restype = i32

    lib.s3_turn_beam_get_actions.argtypes = [vp, i32, f32_p, i32_p, f32_p, u8_p]
    lib.s3_turn_beam_get_actions.restype = None

    lib.s3_search_init_roots.argtypes = [vp, i32_p, i32, f32_p, f32_p, u64]
    lib.s3_search_init_roots.restype = None

    if hasattr(lib, "s3_search_init_roots_from_env"):
        lib.s3_search_init_roots_from_env.argtypes = [vp, vp, i32_p, i32, f32_p, f32_p, u64]
        lib.s3_search_init_roots_from_env.restype = None

    lib.s3_search_select_leaves.argtypes = [vp, i32] + obs_args + priv_args + [u8_p, f32_p]
    lib.s3_search_select_leaves.restype = i32

    lib.s3_search_expand_and_backprop.argtypes = [vp, i32, f32_p, f32_p]
    lib.s3_search_expand_and_backprop.restype = None

    lib.s3_search_expand_and_backprop_hp.argtypes = [vp, i32, f32_p, f32_p, f32_p]
    lib.s3_search_expand_and_backprop_hp.restype = None

    lib.s3_search_get_actions.argtypes = [vp, i32_p, f32_p, u8_p]
    lib.s3_search_get_actions.restype = None

    lib.s3_search_get_actions_and_policy.argtypes = [vp, i32_p, f32_p, u8_p, f32_p, f32]
    lib.s3_search_get_actions_and_policy.restype = None

    if hasattr(lib, "s3_search_configure_v9"):
        lib.s3_search_configure_v9.argtypes = [vp, i32, i32, i32]
        lib.s3_search_configure_v9.restype = None
    if hasattr(lib, "s3_search_set_max_eot_depth"):
        lib.s3_search_set_max_eot_depth.argtypes = [vp, i32]
        lib.s3_search_set_max_eot_depth.restype = None
    if hasattr(lib, "s3_search_set_boss_max_eot_depth"):
        lib.s3_search_set_boss_max_eot_depth.argtypes = [vp, i32]
        lib.s3_search_set_boss_max_eot_depth.restype = None
    if hasattr(lib, "s3_search_get_v9_stats"):
        lib.s3_search_get_v9_stats.argtypes = [vp, ctypes.POINTER(ctypes.c_uint64)]
        lib.s3_search_get_v9_stats.restype = None
    if hasattr(lib, "s3_search_post_lethal_upgrade"):
        lib.s3_search_post_lethal_upgrade.argtypes = [vp, i32_p, i32_p, i32]
        lib.s3_search_post_lethal_upgrade.restype = i32
    if hasattr(lib, "s3_audit_enable"):
        lib.s3_audit_enable.argtypes = [vp, i32]
        lib.s3_audit_enable.restype = None
    if hasattr(lib, "s3_audit_record_step"):
        lib.s3_audit_record_step.argtypes = [vp, i32_p, i32_p, u8_p, i32]
        lib.s3_audit_record_step.restype = None
    if hasattr(lib, "s3_audit_dump_json"):
        lib.s3_audit_dump_json.argtypes = [vp, ctypes.c_char_p]
        lib.s3_audit_dump_json.restype = i32

    if hasattr(lib, "s3_tf_configure"):
        lib.s3_tf_configure.argtypes = [
            vp, i32, i32, i32, i32, i32, i32, i32, i32, i32, i32, i32, i32,
            f32, f32, f32, f32, f32, f32, f32, f32, i32, i32,
        ]
        lib.s3_tf_configure.restype = None
        lib.s3_tf_get_stats.argtypes = [vp, ctypes.POINTER(ctypes.c_uint64)]
        lib.s3_tf_get_stats.restype = None
        lib.s3_tf_check_cache_subset.argtypes = [vp, i32_p, i32, u8_p, i32_p]
        lib.s3_tf_check_cache_subset.restype = i32
        lib.s3_tf_select_leaves.argtypes = (
            [vp, i32_p, i32, f32_p, i32_p, u64, i32, i32] + obs_args + priv_args + [u8_p, f32_p, u8_p]
        )
        lib.s3_tf_select_leaves.restype = i32
        lib.s3_tf_get_actions.argtypes = [vp, i32, f32_p, f32_p, i32_p, f32_p, u8_p]
        lib.s3_tf_get_actions.restype = None
    return lib


class ObsBuffersV3:
    """Reusable pinned CPU + pre-allocated GPU observation buffers for zero-alloc C++ <-> GPU transfers."""

    def __init__(self, cap: int, dims: dict[str, int], device: torch.device, with_priv: bool = False) -> None:
        self.cap = cap
        self.dims = dims
        self.device = device
        self.with_priv = with_priv
        pin = device.type == "cuda"

        def alloc_cpu(shape: tuple[int, ...], dtype: torch.dtype) -> torch.Tensor:
            t = torch.zeros(shape, dtype=dtype)
            return t.pin_memory() if pin else t

        def alloc_dev(shape: tuple[int, ...], dtype: torch.dtype) -> torch.Tensor:
            return torch.empty(shape, dtype=dtype, device=device)

        pub_specs: list[tuple[str, tuple[int, ...], torch.dtype, Any]] = [
            ("globals", (cap, dims["global_f"]), torch.float32, ctypes.POINTER(ctypes.c_float)),
            ("relics", (cap, dims["relic_bits"]), torch.float32, ctypes.POINTER(ctypes.c_float)),
            ("act_types", (cap, dims["max_active"]), torch.int32, ctypes.POINTER(ctypes.c_int32)),
            ("act_eids", (cap, dims["max_active"]), torch.int32, ctypes.POINTER(ctypes.c_int32)),
            ("act_feats", (cap, dims["max_active"], dims["token_f"]), torch.float32, ctypes.POINTER(ctypes.c_float)),
            ("deck_eids", (cap, dims["max_deck_bag"]), torch.int32, ctypes.POINTER(ctypes.c_int32)),
            ("deck_counts", (cap, dims["max_deck_bag"], 3), torch.uint8, ctypes.POINTER(ctypes.c_uint8)),
            ("deck_meta", (cap, dims["max_deck_bag"], 2), torch.uint8, ctypes.POINTER(ctypes.c_uint8)),
            ("relic_eids", (cap, dims["max_relic_bag"]), torch.int32, ctypes.POINTER(ctypes.c_int32)),
            ("p_pwr_ids", (cap, dims["max_powers"]), torch.int16, ctypes.POINTER(ctypes.c_int16)),
            ("p_pwr_amts", (cap, dims["max_powers"]), torch.int16, ctypes.POINTER(ctypes.c_int16)),
            ("e_pwr_tok", (cap, dims["max_enemies"]), torch.uint8, ctypes.POINTER(ctypes.c_uint8)),
            ("e_pwr_ids", (cap, dims["max_enemies"], dims["max_powers"]), torch.int16, ctypes.POINTER(ctypes.c_int16)),
            ("e_pwr_amts", (cap, dims["max_enemies"], dims["max_powers"]), torch.int16, ctypes.POINTER(ctypes.c_int16)),
            ("cand_mask", (cap, dims["max_cands"]), torch.uint8, ctypes.POINTER(ctypes.c_uint8)),
            ("cand_src", (cap, dims["max_cands"]), torch.int16, ctypes.POINTER(ctypes.c_int16)),
            ("cand_dst", (cap, dims["max_cands"]), torch.int16, ctypes.POINTER(ctypes.c_int16)),
            ("cand_sem", (cap, dims["max_cands"]), torch.int16, ctypes.POINTER(ctypes.c_int16)),
            ("cand_feats", (cap, dims["max_cands"], dims["cand_f"]), torch.float32, ctypes.POINTER(ctypes.c_float)),
            ("is_macro", (cap,), torch.uint8, ctypes.POINTER(ctypes.c_uint8)),
        ]
        priv_specs: list[tuple[str, tuple[int, ...], torch.dtype, Any]] = [
            ("priv_globals", (cap, dims["priv_global_f"]), torch.float32, ctypes.POINTER(ctypes.c_float)),
            ("priv_tok_types", (cap, dims["priv_max_tokens"]), torch.int32, ctypes.POINTER(ctypes.c_int32)),
            ("priv_tok_eids", (cap, dims["priv_max_tokens"]), torch.int32, ctypes.POINTER(ctypes.c_int32)),
            ("priv_tok_feats", (cap, dims["priv_max_tokens"], dims["priv_tok_f"]), torch.float32, ctypes.POINTER(ctypes.c_float)),
        ]

        self.cpu: dict[str, torch.Tensor] = {}
        self.gpu: dict[str, torch.Tensor] = {}
        self._pub_names: list[str] = []
        self._priv_names: list[str] = []
        pub_ptrs = []
        for name, shape, dtype, ptype in pub_specs:
            t_cpu = alloc_cpu(shape, dtype)
            self.cpu[name] = t_cpu
            self.gpu[name] = alloc_dev(shape, dtype) if pin else t_cpu
            self._pub_names.append(name)
            pub_ptrs.append(ctypes.cast(t_cpu.data_ptr(), ptype))
        self.pub_ptrs = tuple(pub_ptrs)

        if with_priv:
            priv_ptrs = []
            for name, shape, dtype, ptype in priv_specs:
                t_cpu = alloc_cpu(shape, dtype)
                self.cpu[name] = t_cpu
                self.gpu[name] = alloc_dev(shape, dtype) if pin else t_cpu
                self._priv_names.append(name)
                priv_ptrs.append(ctypes.cast(t_cpu.data_ptr(), ptype))
            self.priv_ptrs = tuple(priv_ptrs)
            self.has_priv_cpu = alloc_cpu((cap,), torch.float32)
            self.has_priv_gpu = alloc_dev((cap,), torch.float32) if pin else self.has_priv_cpu
        else:
            self.priv_ptrs = (None, None, None, None)
            self.has_priv_cpu = None
            self.has_priv_gpu = None

    def to_device_args(self, n: int, use_priv: bool = False, has_priv_mask: torch.Tensor | None = None) -> tuple[Any, ...]:
        if self.device.type == "cuda":
            pub_t = []
            for k in self._pub_names:
                g = self.gpu[k][:n]
                g.copy_(self.cpu[k][:n], non_blocking=True)
                pub_t.append(g)
            if use_priv and self.with_priv:
                priv_t = []
                for k in self._priv_names:
                    g = self.gpu[k][:n]
                    g.copy_(self.cpu[k][:n], non_blocking=True)
                    priv_t.append(g)
                assert self.has_priv_gpu is not None and self.has_priv_cpu is not None
                if has_priv_mask is not None:
                    self.has_priv_cpu[:n].copy_(has_priv_mask[:n])
                else:
                    self.has_priv_cpu[:n].fill_(1.0)
                hp = self.has_priv_gpu[:n]
                hp.copy_(self.has_priv_cpu[:n], non_blocking=True)
                return tuple(pub_t) + tuple(priv_t) + (hp,)
            return tuple(pub_t)
        else:
            pub_t = [self.cpu[k][:n] for k in self._pub_names]
            if use_priv and self.with_priv:
                priv_t = [self.cpu[k][:n] for k in self._priv_names]
                hp = has_priv_mask[:n] if has_priv_mask is not None else torch.ones((n,), dtype=torch.float32)
                return tuple(pub_t) + tuple(priv_t) + (hp,)
            return tuple(pub_t)
