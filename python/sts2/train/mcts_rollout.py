"""
Native Direct MCTS Rollout Helper for Main-Loop PPO Training (E2E v3.1).

Operates directly on `E2Ev3VectorEnv`'s live `RunState`s via `s3_search_init_roots_from_env`
(zero RunState copying to Python, zero side-stream staleness):
  - Triggers ONLY on Full-Run combat steps (`practice_pool_id < 0`, `phase == PHASE_COMBAT`);
    Combat Practice pools remain 100% fast 0-ply.
  - Uses exact `L4_vwin_noleth` (`V_win` leaf valuation, determinized leaf critic with strict
    `has_priv_mask = (leaf_cend == 0)`, Zobrist DAG TT, Loop FF, no lethal override).
  - High-throughput single-slot GPU pipeline:
      1. Contiguous 64-byte-aligned pinned CPU/GPU leaf slab (`cap <= 1024`) so all 24 obs
         tensors + `leaf_cend` transfer in ONE single async H2D DMA (~0.15-0.25 ms vs ~0.65-1.5 ms
         for 25 separate tensor copies).
      2. Per-bucket static-shape `torch.compile(dynamic=False)` + `torch.cuda.CUDAGraph` sharing
         one `graph_pool_handle()`, with `(leaf_cend == 0).float()` computed in-graph on GPU
         (zero Dynamo dynamic-shape fallback, zero per-sim kernel-launch overhead, <10% avg padding).
      3. Automatic fallback to full-capacity `ObsBuffersV3` if `ns * n_worlds > slab_cap`.
"""
from __future__ import annotations

import ctypes
from typing import Any

import numpy as np
import torch
import torch.nn as nn

from sts2.env.search_env import ObsBuffersV3, load_search_v3_lib


_COMPACT_BUCKETS: tuple[int, ...] = (64, 128, 192, 256, 384, 512, 768)
_FALLBACK_BUCKETS: tuple[int, ...] = (1024, 1536, 2048, 3072, 4096)


class _CompactLeafSlab:
    """Single contiguous 64-byte-aligned pinned CPU + GPU slab for 1-DMA MCTS leaf transfer."""

    def __init__(self, cap: int, dims: dict[str, int], device: torch.device) -> None:
        self.cap = int(cap)
        self.device = device
        pin = device.type == "cuda"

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
        all_specs = pub_specs + priv_specs + [
            ("leaf_cend", (cap,), torch.uint8, ctypes.POINTER(ctypes.c_uint8)),
        ]

        offsets: list[tuple[str, tuple[int, ...], torch.dtype, Any, int, int]] = []
        off = 0
        for name, shape, dtype, ptype in all_specs:
            off = (off + 63) & ~63
            nbytes = int(np.prod(shape)) * torch.empty((), dtype=dtype).element_size()
            offsets.append((name, shape, dtype, ptype, off, nbytes))
            off += nbytes
        total_bytes = (off + 63) & ~63

        cpu_slab = torch.zeros((total_bytes,), dtype=torch.uint8)
        if pin:
            cpu_slab = cpu_slab.pin_memory()
        self.cpu_slab = cpu_slab
        self.gpu_slab = torch.zeros((total_bytes,), dtype=torch.uint8, device=device) if pin else cpu_slab

        self.cpu: dict[str, torch.Tensor] = {}
        self.gpu: dict[str, torch.Tensor] = {}
        self._pub_names: list[str] = [s[0] for s in pub_specs]
        self._priv_names: list[str] = [s[0] for s in priv_specs]
        pub_ptrs = []
        priv_ptrs = []
        pub_set = set(self._pub_names)
        priv_set = set(self._priv_names)

        for name, shape, dtype, ptype, b_off, nbytes in offsets:
            c_view = self.cpu_slab[b_off : b_off + nbytes].view(dtype).view(shape)
            g_view = self.gpu_slab[b_off : b_off + nbytes].view(dtype).view(shape)
            self.cpu[name] = c_view
            self.gpu[name] = g_view
            ptr = ctypes.cast(c_view.data_ptr(), ptype)
            if name in pub_set:
                pub_ptrs.append(ptr)
            elif name in priv_set:
                priv_ptrs.append(ptr)
            elif name == "leaf_cend":
                self.p_cend = ptr

        # Ensure padding rows [bc:pad_n] always have valid cand_mask[:, 0] = 1
        self.cpu["cand_mask"][:, 0] = 1
        if pin:
            self.gpu_slab.copy_(self.cpu_slab, non_blocking=False)

        self.pub_ptrs = tuple(pub_ptrs)
        self.priv_ptrs = tuple(priv_ptrs)
        self.out_logits_gpu = torch.empty((cap, dims["max_cands"]), dtype=torch.float32, device=device)
        self.out_vals_gpu = torch.empty((cap,), dtype=torch.float32, device=device)


class DirectMctsRolloutHelper:
    """In-place MCTS action & policy override engine bound directly to `E2Ev3VectorEnv`."""

    def __init__(
        self,
        *,
        max_envs: int,
        orig_model: nn.Module,
        device: torch.device,
        amp_dtype: torch.dtype | None,
        n_worlds: int = 8,
        sims_per_world: int = 12,
        sharp_alpha: float = 0.20,
        trigger: str = "sel_tiered",
        p_thresh: float = 0.80,
        elite_p_thresh: float = 0.90,
        boss_p_cap: float = 0.995,
        env_frac: float = 1.0,
        use_lethal: int = 0,
        map_dag_v32: bool = False,
        allow_cross_class: bool = False,
        use_compile: bool = True,
        use_cudagraph: bool = True,
        use_pingpong: bool = False,
    ) -> None:
        del use_pingpong  # Kept in signature for backward compatibility; single-slot + CUDAGraph is strictly faster.
        self.lib = load_search_v3_lib()
        if not hasattr(self.lib, "s3_search_init_roots_from_env"):
            raise RuntimeError(
                "libsts2_search.so missing s3_search_init_roots_from_env; rebuild with `make ARCH_FLAGS='-mavx2 -mfma' libs`."
            )
        self.orig_model = orig_model
        self.device = device
        self.amp_dtype = amp_dtype
        self.max_envs = max(1, int(max_envs))
        self.n_worlds = max(1, int(n_worlds))
        self.sims_per_world = max(2, int(sims_per_world))
        self.sharp_alpha = float(sharp_alpha)
        self.trigger = str(trigger)
        self.p_thresh = float(p_thresh)
        self.elite_p_thresh = float(elite_p_thresh)
        self.boss_p_cap = float(boss_p_cap)
        self.env_frac = max(0.0, min(1.0, float(env_frac)))

        d20 = (ctypes.c_int32 * 20)()
        self.lib.s3_get_schema_dims(d20)
        self.dims: dict[str, int] = {
            "global_f": int(d20[0]), "global_tokens": int(d20[1]), "pooled_slots": int(d20[2]),
            "max_active": int(d20[3]), "seq_len": int(d20[4]), "token_f": int(d20[5]),
            "relic_bits": int(d20[6]), "max_deck_bag": int(d20[7]), "max_relic_bag": int(d20[8]),
            "max_powers": int(d20[9]), "max_enemies": int(d20[10]), "power_vocab": int(d20[11]),
            "max_cands": int(d20[12]), "cand_f": int(d20[13]), "entity_vocab": int(d20[14]),
            "token_type_vocab": int(d20[15]), "cand_sem_vocab": int(d20[16]),
            "priv_global_f": int(d20[17]), "priv_max_tokens": int(d20[18]), "priv_tok_f": int(d20[19]),
        }

        self.max_leaf_cap = self.max_envs * self.n_worlds
        self.sv = self.lib.s3_vec_create(1, 12345, 10)
        if map_dag_v32 and hasattr(self.lib, "s3_vec_set_map_dag_v32"):
            self.lib.s3_vec_set_map_dag_v32(self.sv, 1)
        if allow_cross_class and hasattr(self.lib, "s3_vec_set_allow_cross_class"):
            self.lib.s3_vec_set_allow_cross_class(self.sv, 1)
        # Exact L4_vwin configuration (optional LethalSolver via use_lethal)
        self.lib.s3_search_configure(
            self.sv, self.n_worlds, self.sims_per_world,
            1.0, 0.15, 0.20, 0.05, 1, 1.25, 0.0, 0.0, 0.9995, 2, 0.005,
        )
        self.lib.s3_search_configure_hybrid(self.sv, 1, int(use_lethal), 1, 0.0, 0, 384, 8)
        self.lib.s3_search_configure_hp_tiebreak(self.sv, 0.0, 0.015, 0.60)
        self.lib.s3_search_reset_stats(self.sv)

        # Fast-path compact contiguous 1-DMA slab (covers >99.99% of boss_elite & sel_tiered steps)
        self.slab_cap = min(self.max_leaf_cap, _COMPACT_BUCKETS[-1])
        self.compact_slab = _CompactLeafSlab(self.slab_cap, self.dims, device)
        self._fallback_buf: ObsBuffersV3 | None = None

        i32_p = ctypes.POINTER(ctypes.c_int32)
        f32_p = ctypes.POINTER(ctypes.c_float)
        u8_p = ctypes.POINTER(ctypes.c_uint8)
        pin = device.type == "cuda"
        mc = self.dims["max_cands"]

        def _mk(shape: tuple[int, ...], dtype: torch.dtype) -> torch.Tensor:
            t = torch.zeros(shape, dtype=dtype)
            return t.pin_memory() if pin else t

        self.search_ids_t = _mk((self.max_envs,), torch.int32)
        self.search_ids_i64_t = _mk((self.max_envs,), torch.int64)
        self.search_acts_t = _mk((self.max_envs,), torch.int32)
        self.search_q_t = torch.zeros((self.max_envs,), dtype=torch.float32)
        self.search_flip_t = torch.zeros((self.max_envs,), dtype=torch.uint8)
        self.search_pi_t = _mk((self.max_envs, mc), torch.float32)

        self.root_logits_buf = _mk((self.max_envs, mc), torch.float32)
        self.root_vals_buf = _mk((self.max_envs,), torch.float32)
        self.leaf_logits_buf = _mk((self.max_leaf_cap, mc), torch.float32)
        self.leaf_vals_buf = _mk((self.max_leaf_cap,), torch.float32)
        self.leaf_cend_fallback_buf = _mk((self.max_leaf_cap,), torch.uint8)
        self.leaf_hp_buf = _mk((self.max_leaf_cap,), torch.float32)

        self.p_s_ids = ctypes.cast(self.search_ids_t.data_ptr(), i32_p)
        self.p_s_acts = ctypes.cast(self.search_acts_t.data_ptr(), i32_p)
        self.p_s_q = ctypes.cast(self.search_q_t.data_ptr(), f32_p)
        self.p_s_flip = ctypes.cast(self.search_flip_t.data_ptr(), u8_p)
        self.p_s_pi = ctypes.cast(self.search_pi_t.data_ptr(), f32_p)
        self.p_r_lg = ctypes.cast(self.root_logits_buf.data_ptr(), f32_p)
        self.p_r_v = ctypes.cast(self.root_vals_buf.data_ptr(), f32_p)
        self.p_l_lg = ctypes.cast(self.leaf_logits_buf.data_ptr(), f32_p)
        self.p_l_v = ctypes.cast(self.leaf_vals_buf.data_ptr(), f32_p)
        self.p_l_cend_fb = ctypes.cast(self.leaf_cend_fallback_buf.data_ptr(), u8_p)
        self.p_l_hp = ctypes.cast(self.leaf_hp_buf.data_ptr(), f32_p)

        self._use_compile = bool(use_compile and device.type == "cuda")
        self._use_cudagraph = bool(use_cudagraph and device.type == "cuda")
        self._graph_pool: Any = torch.cuda.graph_pool_handle() if self._use_cudagraph else None
        # Lazy per-bucket static compiled functions & CUDA Graphs (all sharing ONE _graph_pool)
        self._bucket_graphs: dict[int, torch.cuda.CUDAGraph] = {}
        self._bucket_fns: dict[int, Any] = {}
        self._fallback_leaf_fn: Any = None

    def _select_trigger_mask(
        self,
        is_fc: np.ndarray,
        nleg: np.ndarray,
        rk: np.ndarray,
        top1: np.ndarray,
    ) -> np.ndarray:
        base = (is_fc != 0) & (nleg > 1)
        if self.env_frac < 1.0:
            n_keep = int(round(base.shape[0] * self.env_frac))
            base[n_keep:] = False
        if self.trigger == "boss_elite":
            e_th = max(self.p_thresh, self.elite_p_thresh)
            m1 = (rk == 1) & (top1 < e_th)
            m2 = (rk == 2) & (top1 < self.boss_p_cap)
            return base & (m1 | m2)
        if self.trigger == "boss":
            return base & (rk == 2) & (top1 < self.boss_p_cap)
        if self.trigger == "all":
            return base
        # Default: sel_tiered (exact match to SearchSpecV3 L4_vwin_noleth)
        m0 = (rk == 0) & (top1 < self.p_thresh)
        m1 = (rk == 1) & (top1 < max(self.p_thresh, self.elite_p_thresh))
        m2 = (rk == 2) & (top1 < self.boss_p_cap)
        return base & (m0 | m1 | m2)

    def _choose_compact_bucket(self, bc: int) -> int:
        if self.device.type != "cuda":
            return bc
        for b in _COMPACT_BUCKETS:
            if bc <= b <= self.slab_cap:
                return b
        return self.slab_cap

    def _choose_fallback_bucket(self, bc: int) -> int:
        if not self._use_compile:
            return bc
        for b in _FALLBACK_BUCKETS:
            if bc <= b <= self.max_leaf_cap:
                return b
        return self.max_leaf_cap

    def _compact_bucket_args(self, pad_n: int) -> tuple[torch.Tensor, ...]:
        s = self.compact_slab
        pub_t = [s.gpu[k][:pad_n] for k in s._pub_names]
        priv_t = [s.gpu[k][:pad_n] for k in s._priv_names]
        return tuple(pub_t) + tuple(priv_t) + (
            s.gpu["leaf_cend"][:pad_n],
            s.out_logits_gpu[:pad_n],
            s.out_vals_gpu[:pad_n],
        )

    def _get_or_build_compact_runner(self, pad_n: int) -> tuple[torch.cuda.CUDAGraph | None, Any]:
        if self._use_cudagraph:
            g = self._bucket_graphs.get(pad_n)
            if g is not None:
                return g, None

        fn = self._bucket_fns.get(pad_n)
        if fn is None:
            orig_model = self.orig_model
            amp_dtype = self.amp_dtype
            dev_type = self.device.type

            def _bucket_core(*args: torch.Tensor) -> None:
                obs_args = args[:-3]
                leaf_cend = args[-3]
                out_lg = args[-2]
                out_v = args[-1]
                has_priv = (leaf_cend == 0).to(torch.float32)
                if amp_dtype is not None and dev_type == "cuda":
                    with torch.autocast(device_type="cuda", dtype=amp_dtype):
                        lg, vw_l, _, _, _ = orig_model(*obs_args, has_priv)
                else:
                    lg, vw_l, _, _, _ = orig_model(*obs_args, has_priv)
                out_lg.copy_(lg.float())
                out_v.copy_(torch.sigmoid(vw_l.float()))

            if self._use_compile:
                fn = torch.compile(_bucket_core, dynamic=False, options={"triton.cudagraphs": False})
            else:
                fn = _bucket_core
            self._bucket_fns[pad_n] = fn

        if not self._use_cudagraph:
            return None, fn

        # Warmup on side stream, then capture pure device-compute CUDAGraph into shared _graph_pool
        args = self._compact_bucket_args(pad_n)
        cur_stream = torch.cuda.current_stream(self.device)
        s_warm = torch.cuda.Stream(device=self.device)
        s_warm.wait_stream(cur_stream)
        with torch.cuda.stream(s_warm):
            for _ in range(3):
                fn(*args)
        cur_stream.wait_stream(s_warm)
        torch.cuda.synchronize(self.device)

        g = torch.cuda.CUDAGraph()
        with torch.cuda.graph(g, pool=self._graph_pool):
            fn(*args)
        torch.cuda.synchronize(self.device)
        self._bucket_graphs[pad_n] = g
        return g, None

    def _ensure_fallback(self) -> tuple[ObsBuffersV3, Any]:
        if self._fallback_buf is None:
            fb = ObsBuffersV3(self.max_leaf_cap, self.dims, self.device, with_priv=True)
            for g_t in fb.gpu.values():
                g_t.zero_()
            fb.gpu["cand_mask"][:, 0] = 1
            if fb.has_priv_gpu is not None:
                fb.has_priv_gpu.zero_()
            self._fallback_buf = fb

            orig_model = self.orig_model
            amp_dtype = self.amp_dtype
            dev_type = self.device.type

            def _fb_core(*args: Any) -> tuple[torch.Tensor, torch.Tensor]:
                if amp_dtype is not None and dev_type == "cuda":
                    with torch.autocast(device_type="cuda", dtype=amp_dtype):
                        lg, vw_l, _, _, _ = orig_model(*args)
                else:
                    lg, vw_l, _, _, _ = orig_model(*args)
                return lg.float(), torch.sigmoid(vw_l.float())

            self._fallback_leaf_fn = (
                torch.compile(_fb_core, options={"triton.cudagraphs": False})
                if self._use_compile
                else _fb_core
            )
        return self._fallback_buf, self._fallback_leaf_fn

    @torch.no_grad()
    def _eval_compact_leaves(self, bc: int) -> None:
        if bc <= 0:
            return
        s = self.compact_slab
        pad_n = self._choose_compact_bucket(bc)
        if self.device.type == "cuda":
            # Single contiguous pinned DMA for all 24 obs fields + leaf_cend!
            s.gpu_slab.copy_(s.cpu_slab, non_blocking=True)
            g, fn = self._get_or_build_compact_runner(pad_n)
            if g is not None:
                g.replay()
            else:
                fn(*self._compact_bucket_args(pad_n))
            self.leaf_logits_buf[:bc].copy_(s.out_logits_gpu[:bc], non_blocking=True)
            self.leaf_vals_buf[:bc].copy_(s.out_vals_gpu[:bc], non_blocking=True)
            torch.cuda.current_stream(self.device).synchronize()
        else:
            _, fn = self._get_or_build_compact_runner(pad_n)
            fn(*self._compact_bucket_args(pad_n))
            self.leaf_logits_buf[:bc].copy_(s.out_logits_gpu[:bc])
            self.leaf_vals_buf[:bc].copy_(s.out_vals_gpu[:bc])

    @torch.no_grad()
    def _eval_fallback_leaves(self, bc: int) -> None:
        if bc <= 0:
            return
        fb, fb_fn = self._ensure_fallback()
        hp_mask = (self.leaf_cend_fallback_buf[:bc] == 0).to(torch.float32)
        pad_n = self._choose_fallback_bucket(bc)
        if self.device.type == "cuda":
            pub_t = []
            for k in fb._pub_names:
                fb.gpu[k][:bc].copy_(fb.cpu[k][:bc], non_blocking=True)
                pub_t.append(fb.gpu[k][:pad_n])
            priv_t = []
            for k in fb._priv_names:
                fb.gpu[k][:bc].copy_(fb.cpu[k][:bc], non_blocking=True)
                priv_t.append(fb.gpu[k][:pad_n])
            assert fb.has_priv_cpu is not None and fb.has_priv_gpu is not None
            fb.has_priv_cpu[:bc].copy_(hp_mask)
            fb.has_priv_gpu[:bc].copy_(fb.has_priv_cpu[:bc], non_blocking=True)
            args = tuple(pub_t) + tuple(priv_t) + (fb.has_priv_gpu[:pad_n],)
        else:
            args = fb.to_device_args(bc, use_priv=True, has_priv_mask=hp_mask)

        l_lg, l_v = fb_fn(*args)
        self.leaf_logits_buf[:bc].copy_(l_lg[:bc], non_blocking=True)
        self.leaf_vals_buf[:bc].copy_(l_v[:bc], non_blocking=True)
        if self.device.type == "cuda":
            torch.cuda.current_stream(self.device).synchronize()

    @torch.no_grad()
    def override_step(
        self,
        eh: Any,
        logits_gpu: torch.Tensor,
        vw_gpu: torch.Tensor,
        top1_np: np.ndarray,
        acts_cpu: torch.Tensor,
        step_seed: int,
    ) -> tuple[np.ndarray, torch.Tensor, torch.Tensor, int, int]:
        """
        Run batched MCTS directly on triggered Full-Run combat envs inside `eh`.
        Mutates `acts_cpu[s_local]` in-place and returns `(s_local, s_acts, s_pi, n_search, n_flips)`.
        """
        is_fc, nleg, _, rk = eh.get_mcts_meta()
        s_mask = self._select_trigger_mask(is_fc, nleg, rk, top1_np)
        s_local = np.flatnonzero(s_mask).astype(np.int32)
        ns = int(s_local.size)
        if ns == 0:
            return s_local, self.search_acts_t[:0], self.search_pi_t[:0], 0, 0

        s_local_t = torch.from_numpy(s_local)
        self.search_ids_t[:ns].copy_(s_local_t)
        self.search_ids_i64_t[:ns].copy_(s_local_t)
        sl_gpu = self.search_ids_i64_t[:ns].to(self.device, non_blocking=True)
        self.root_logits_buf[:ns].copy_(logits_gpu.index_select(0, sl_gpu), non_blocking=True)
        self.root_vals_buf[:ns].copy_(vw_gpu.index_select(0, sl_gpu), non_blocking=True)
        if self.device.type == "cuda":
            torch.cuda.current_stream(self.device).synchronize()

        self.lib.s3_search_init_roots_from_env(
            self.sv, eh._vec, self.p_s_ids, ns, self.p_r_lg, self.p_r_v, int(step_seed),
        )

        use_compact = (ns * self.n_worlds) <= self.slab_cap
        if use_compact:
            slab = self.compact_slab
            for _ in range(self.sims_per_world):
                bc = int(
                    self.lib.s3_search_select_leaves(
                        self.sv, 1, *slab.pub_ptrs, *slab.priv_ptrs, slab.p_cend, self.p_l_hp,
                    )
                )
                if bc > 0:
                    self._eval_compact_leaves(bc)
                    self.lib.s3_search_expand_and_backprop(self.sv, bc, self.p_l_lg, self.p_l_v)
        else:
            fb, _ = self._ensure_fallback()
            for _ in range(self.sims_per_world):
                bc = int(
                    self.lib.s3_search_select_leaves(
                        self.sv, 1, *fb.pub_ptrs, *fb.priv_ptrs, self.p_l_cend_fb, self.p_l_hp,
                    )
                )
                if bc > 0:
                    self._eval_fallback_leaves(bc)
                    self.lib.s3_search_expand_and_backprop(self.sv, bc, self.p_l_lg, self.p_l_v)

        self.lib.s3_search_get_actions_and_policy(
            self.sv, self.p_s_acts, self.p_s_q, self.p_s_flip, self.p_s_pi, self.sharp_alpha,
        )
        s_acts = self.search_acts_t[:ns]
        acts_cpu[s_local_t] = s_acts
        n_flips = int(self.search_flip_t[:ns].sum().item())
        return s_local, s_acts, self.search_pi_t[:ns], ns, n_flips

    def close(self) -> None:
        self._bucket_graphs.clear()
        self._bucket_fns.clear()
        if getattr(self, "sv", None):
            self.lib.s3_vec_destroy(self.sv)
            self.sv = None
