"""
High-throughput GPU rollout & GAE acceleration primitives for E2E v3 PPO:
  1. Fused Triton kernel for Semi-MDP Dual-Timescale GAE + Post-Combat HP Aux targets
     (eliminates 128-step Python CPU loops and D2H/H2D round-trips; runs in ~0.03 ms on GPU).
  2. PostCombatSlabCollector: zero-clone, zero-torch.cat chunked pinned public-obs slab pool
     written directly by C++ `e2e_v3_vec_get_post_combat_obs`.
  3. CUDAGraphRolloutEngine: captures compiled rollout step (per env half), s_T bootstrap,
     and compiled EMA post-combat public value bootstrap into CUDA Graphs sharing a single
     CUDA graph memory pool (eliminates per-step 55-arg Dynamo guards, 29 Python slice allocs,
     and small-batch kernel launch overhead).
"""
from __future__ import annotations

from dataclasses import dataclass
from typing import Any

import numpy as np
import torch
import torch.nn as nn
import torch.nn.functional as F

try:
    import triton
    import triton.language as tl

    HAS_TRITON = True
except Exception:  # pragma: no cover - CPU-only / no-triton fallback
    triton = None  # type: ignore[assignment]
    tl = None  # type: ignore[assignment]
    HAS_TRITON = False


if HAS_TRITON:

    @triton.jit
    def _semimdp_dual_gae_aux_hp_kernel(
        # Inputs (may have arbitrary stride_h, stride_t; unit stride along env dim)
        is_macro_ptr, s_im_h, s_im_t,
        was_prac_ptr, s_wp_h, s_wp_t,
        dones_ptr, s_dn_h, s_dn_t,
        cend_ptr, s_ce_h, s_ce_t,
        cend_hp_ptr, s_chp_h, s_chp_t,
        rew_win_ptr, s_rw_h, s_rw_t,
        rew_mile_ptr, s_rm_h, s_rm_t,
        rew_combat_ptr, s_rc_h, s_rc_t,
        v_win_ptr, s_vw_h, s_vw_t,
        v_mile_ptr, s_vm_h, s_vm_t,
        v_combat_ptr, s_vc_h, s_vc_t,
        # Bootstrap values at s_T: shape (n_halves, half_n) contiguous
        boot_vw_ptr, boot_vm_ptr, boot_vc_ptr,
        # Contiguous outputs: shape (n_halves, T, half_n)
        out_adv_win_ptr,
        out_adv_mile_ptr,
        out_adv_prac_ptr,
        out_ret_win_ptr,
        out_ret_mile_ptr,
        out_ret_combat_ptr,
        out_hp_tgt_ptr,
        out_hp_mask_ptr,
        out_is_prac_ptr,
        out_raw_adv_full_ptr,
        out_block_stats_ptr,
        # Dimensions & hyperparameters
        T: tl.constexpr,
        half_n: tl.constexpr,
        n_nblocks: tl.constexpr,
        gamma_macro,
        lam_macro,
        lam_combat,
        alpha_mile,
        mile_min,
        mile_max,
        combat_min,
        combat_max,
        BLOCK_N: tl.constexpr,
    ):
        pid_h = tl.program_id(0)
        pid_n = tl.program_id(1)
        e_offs = pid_n * BLOCK_N + tl.arange(0, BLOCK_N)
        mask = e_offs < half_n

        boot_off = pid_h * half_n + e_offs
        next_vw = tl.load(boot_vw_ptr + boot_off, mask=mask, other=0.0).to(tl.float32)
        next_vm = tl.load(boot_vm_ptr + boot_off, mask=mask, other=0.0).to(tl.float32)
        next_vc = tl.load(boot_vc_ptr + boot_off, mask=mask, other=0.0).to(tl.float32)

        # Macro clock backward accumulators
        next_m_vwin = next_vw
        next_m_vmile = next_vm
        m_nonterm = tl.full((BLOCK_N,), 1.0, dtype=tl.float32)
        gae_m_win = tl.zeros((BLOCK_N,), dtype=tl.float32)
        gae_m_mile = tl.zeros((BLOCK_N,), dtype=tl.float32)
        cum_r_win = tl.zeros((BLOCK_N,), dtype=tl.float32)
        cum_r_mile = tl.zeros((BLOCK_N,), dtype=tl.float32)

        # Full-run combat clock backward accumulators
        gae_c_win = tl.zeros((BLOCK_N,), dtype=tl.float32)
        gae_c_mile = tl.zeros((BLOCK_N,), dtype=tl.float32)

        # Practice combat clock backward accumulator
        gae_p = tl.zeros((BLOCK_N,), dtype=tl.float32)

        # Post-combat HP aux target backward accumulators
        cur_hp_tgt = tl.zeros((BLOCK_N,), dtype=tl.float32)
        has_hp_tgt = tl.zeros((BLOCK_N,), dtype=tl.int1)

        # Per-lane fp64 advantage normalization accumulators (zero extra GPU passes!)
        acc_s1_f = tl.zeros((BLOCK_N,), dtype=tl.float64)
        acc_s2_f = tl.zeros((BLOCK_N,), dtype=tl.float64)
        acc_cnt_f = tl.zeros((BLOCK_N,), dtype=tl.float64)
        acc_s1_p = tl.zeros((BLOCK_N,), dtype=tl.float64)
        acc_s2_p = tl.zeros((BLOCK_N,), dtype=tl.float64)
        acc_cnt_p = tl.zeros((BLOCK_N,), dtype=tl.float64)

        out_stride_h = T * half_n
        base_out_h = pid_h * out_stride_h + e_offs

        base_im_h = pid_h * s_im_h + e_offs
        base_wp_h = pid_h * s_wp_h + e_offs
        base_dn_h = pid_h * s_dn_h + e_offs
        base_ce_h = pid_h * s_ce_h + e_offs
        base_chp_h = pid_h * s_chp_h + e_offs
        base_rw_h = pid_h * s_rw_h + e_offs
        base_rm_h = pid_h * s_rm_h + e_offs
        base_rc_h = pid_h * s_rc_h + e_offs
        base_vw_h = pid_h * s_vw_h + e_offs
        base_vm_h = pid_h * s_vm_h + e_offs
        base_vc_h = pid_h * s_vc_h + e_offs

        for rev_i in range(T):
            t = T - 1 - rev_i

            wp_u8 = tl.load(was_prac_ptr + base_wp_h + t * s_wp_t, mask=mask, other=0)
            im_u8 = tl.load(is_macro_ptr + base_im_h + t * s_im_t, mask=mask, other=0)
            dn_u8 = tl.load(dones_ptr + base_dn_h + t * s_dn_t, mask=mask, other=0)
            ce_u8 = tl.load(cend_ptr + base_ce_h + t * s_ce_t, mask=mask, other=0)
            chp_f = tl.load(cend_hp_ptr + base_chp_h + t * s_chp_t, mask=mask, other=-1.0).to(tl.float32)
            rw = tl.load(rew_win_ptr + base_rw_h + t * s_rw_t, mask=mask, other=0.0).to(tl.float32)
            rm = tl.load(rew_mile_ptr + base_rm_h + t * s_rm_t, mask=mask, other=0.0).to(tl.float32)
            rc = tl.load(rew_combat_ptr + base_rc_h + t * s_rc_t, mask=mask, other=0.0).to(tl.float32)
            vw = tl.load(v_win_ptr + base_vw_h + t * s_vw_t, mask=mask, other=0.0).to(tl.float32)
            vm = tl.load(v_mile_ptr + base_vm_h + t * s_vm_t, mask=mask, other=0.0).to(tl.float32)
            vc = tl.load(v_combat_ptr + base_vc_h + t * s_vc_t, mask=mask, other=0.0).to(tl.float32)

            is_prac = wp_u8 != 0
            is_full = ~is_prac
            is_mac = im_u8 != 0
            is_cbt = ~is_mac
            is_full_mac = is_full & is_mac
            is_full_cmb = is_full & is_cbt

            done_b = dn_u8 != 0
            nonterm = tl.where(done_b, 0.0, 1.0)
            cend_b = ce_u8 != 0

            # Episode boundary reset
            m_nonterm = tl.where(done_b, 0.0, m_nonterm)
            gae_m_win = tl.where(done_b, 0.0, gae_m_win)
            gae_m_mile = tl.where(done_b, 0.0, gae_m_mile)
            cum_r_win = tl.where(done_b, 0.0, cum_r_win)
            cum_r_mile = tl.where(done_b, 0.0, cum_r_mile)
            next_m_vwin = tl.where(done_b, 0.0, next_m_vwin)
            next_m_vmile = tl.where(done_b, 0.0, next_m_vmile)
            gae_c_win = tl.where(done_b, 0.0, gae_c_win)
            gae_c_mile = tl.where(done_b, 0.0, gae_c_mile)
            gae_p = tl.where(done_b, 0.0, gae_p)

            # A. Full-run Macro step
            d_mw = (rw + cum_r_win) + gamma_macro * next_m_vwin * m_nonterm - vw
            d_mm = (rm + cum_r_mile) + gamma_macro * next_m_vmile * m_nonterm - vm
            new_gae_mw = d_mw + gamma_macro * lam_macro * m_nonterm * gae_m_win
            new_gae_mm = d_mm + gamma_macro * lam_macro * m_nonterm * gae_m_mile

            # B. Full-run Combat step
            carry_c = tl.where((~done_b) & (~cend_b), 1.0, 0.0)
            d_cw = rw + next_vw * nonterm - vw
            d_cm = rm + next_vm * nonterm - vm
            new_gae_cw = d_cw + lam_combat * carry_c * gae_c_win
            new_gae_cm = d_cm + lam_combat * carry_c * gae_c_mile

            # C. Practice Combat step
            d_p = rc + next_vc * nonterm - vc
            new_gae_p = d_p + lam_combat * nonterm * gae_p

            # Select outputs (is_full_mac, is_full_cmb, is_prac are mutually exclusive)
            out_aw = tl.where(is_full_mac, new_gae_mw, tl.where(is_full_cmb, new_gae_cw, 0.0))
            out_am = tl.where(is_full_mac, new_gae_mm, tl.where(is_full_cmb, new_gae_cm, 0.0))
            out_ap = tl.where(is_prac, new_gae_p, 0.0)

            ret_mw = tl.minimum(tl.maximum(new_gae_mw + vw, 0.0), 1.0)
            ret_cw = tl.minimum(tl.maximum(new_gae_cw + vw, 0.0), 1.0)
            out_rw = tl.where(is_full_mac, ret_mw, tl.where(is_full_cmb, ret_cw, 0.0))

            ret_mm = tl.minimum(tl.maximum(new_gae_mm + vm, mile_min), mile_max)
            ret_cm = tl.minimum(tl.maximum(new_gae_cm + vm, mile_min), mile_max)
            out_rm = tl.where(is_full_mac, ret_mm, tl.where(is_full_cmb, ret_cm, 0.0))

            ret_pc = tl.minimum(tl.maximum(new_gae_p + vc, combat_min), combat_max)
            out_rc = tl.where(is_prac, ret_pc, 0.0)

            # Update accumulators
            gae_m_win = tl.where(is_full_mac, new_gae_mw, gae_m_win)
            gae_m_mile = tl.where(is_full_mac, new_gae_mm, gae_m_mile)
            next_m_vwin = tl.where(is_full_mac, vw, next_m_vwin)
            next_m_vmile = tl.where(is_full_mac, vm, next_m_vmile)
            m_nonterm = tl.where(is_full_mac, 1.0, m_nonterm)

            cum_r_win = tl.where(is_full_mac, 0.0, tl.where(is_full_cmb, cum_r_win + rw, cum_r_win))
            cum_r_mile = tl.where(is_full_mac, 0.0, tl.where(is_full_cmb, cum_r_mile + rm, cum_r_mile))

            gae_c_win = tl.where(is_full_mac, 0.0, tl.where(is_full_cmb, new_gae_cw, gae_c_win))
            gae_c_mile = tl.where(is_full_mac, 0.0, tl.where(is_full_cmb, new_gae_cm, gae_c_mile))

            gae_p = tl.where(is_prac, new_gae_p, gae_p)

            next_vw = vw
            next_vm = vm
            next_vc = vc

            # Post-combat HP aux target exact backward propagation
            has_hp_tgt = has_hp_tgt & (~done_b)
            valid_hp = cend_b & (chp_f >= 0.0)
            clamped_hp = tl.minimum(tl.maximum(chp_f, 0.0), 1.0)
            cur_hp_tgt = tl.where(valid_hp, clamped_hp, cur_hp_tgt)
            has_hp_tgt = has_hp_tgt | valid_hp
            assign_m = is_cbt & has_hp_tgt
            out_hpt = tl.where(assign_m, cur_hp_tgt, 0.0)
            out_hpm = tl.where(assign_m, 1.0, 0.0)
            has_hp_tgt = has_hp_tgt & (~is_mac)

            out_off = base_out_h + t * half_n
            raw_af = out_aw + alpha_mile * out_am
            tl.store(out_adv_win_ptr + out_off, out_aw, mask=mask)
            tl.store(out_adv_mile_ptr + out_off, out_am, mask=mask)
            tl.store(out_adv_prac_ptr + out_off, out_ap, mask=mask)
            tl.store(out_ret_win_ptr + out_off, out_rw, mask=mask)
            tl.store(out_ret_mile_ptr + out_off, out_rm, mask=mask)
            tl.store(out_ret_combat_ptr + out_off, out_rc, mask=mask)
            tl.store(out_hp_tgt_ptr + out_off, out_hpt, mask=mask)
            tl.store(out_hp_mask_ptr + out_off, out_hpm, mask=mask)
            tl.store(out_is_prac_ptr + out_off, wp_u8, mask=mask)
            tl.store(out_raw_adv_full_ptr + out_off, raw_af, mask=mask)

            m_f = is_full & mask
            m_p = is_prac & mask
            af_d = raw_af.to(tl.float64)
            ap_d = out_ap.to(tl.float64)
            acc_s1_f += tl.where(m_f, af_d, 0.0)
            acc_s2_f += tl.where(m_f, af_d * af_d, 0.0)
            acc_cnt_f += tl.where(m_f, 1.0, 0.0)
            acc_s1_p += tl.where(m_p, ap_d, 0.0)
            acc_s2_p += tl.where(m_p, ap_d * ap_d, 0.0)
            acc_cnt_p += tl.where(m_p, 1.0, 0.0)

        blk_idx = (pid_h * n_nblocks + pid_n) * 6
        tl.store(out_block_stats_ptr + blk_idx + 0, tl.sum(acc_s1_f, axis=0))
        tl.store(out_block_stats_ptr + blk_idx + 1, tl.sum(acc_s2_f, axis=0))
        tl.store(out_block_stats_ptr + blk_idx + 2, tl.sum(acc_cnt_f, axis=0))
        tl.store(out_block_stats_ptr + blk_idx + 3, tl.sum(acc_s1_p, axis=0))
        tl.store(out_block_stats_ptr + blk_idx + 4, tl.sum(acc_s2_p, axis=0))
        tl.store(out_block_stats_ptr + blk_idx + 5, tl.sum(acc_cnt_p, axis=0))


def semimdp_dual_gae_and_aux_hp_gpu(
    is_macro: torch.Tensor,          # (H, T, half_n) uint8 (stride(-1)==1)
    was_practice: torch.Tensor,      # (H, T, half_n) uint8
    dones: torch.Tensor,             # (H, T, half_n) uint8
    combat_ended: torch.Tensor,      # (H, T, half_n) uint8
    combat_end_hp_frac: torch.Tensor,# (H, T, half_n) float32
    rew_win: torch.Tensor,           # (H, T, half_n) float32
    rew_mile: torch.Tensor,          # (H, T, half_n) float32
    rew_combat: torch.Tensor,        # (H, T, half_n) float32
    v_win: torch.Tensor,             # (H, T, half_n) float32
    v_mile: torch.Tensor,            # (H, T, half_n) float32
    v_combat: torch.Tensor,          # (H, T, half_n) float32
    boot_v_win: torch.Tensor,        # (H, half_n) float32 contiguous
    boot_v_mile: torch.Tensor,       # (H, half_n) float32 contiguous
    boot_v_combat: torch.Tensor,     # (H, half_n) float32 contiguous
    *,
    gamma_macro: float = 1.0,
    lam_macro: float = 0.98,
    lam_combat: float = 0.95,
    alpha_mile: float = 0.0,
    mile_min: float = -1.0,
    mile_max: float = 8.0,
    combat_min: float = -2.0,
    combat_max: float = 2.0,
    out_bufs: dict[str, torch.Tensor] | None = None,
) -> dict[str, torch.Tensor]:
    """
    Fused Triton GPU implementation of `compute_semimdp_dual_gae` + `compute_combat_end_hp_targets`
    + fp64 masked advantage normalization partial sums (single kernel launch, ~0.03 ms!).
    Accepts `(H, T, half_n)` tensors (last dim contiguous; arbitrary H/T strides allowed so zero-copy
    views into `gpu_info_slabs` work directly without extra copies).
    """
    assert HAS_TRITON and is_macro.is_cuda, "Triton GPU GAE requires CUDA + triton"
    H, T, half_n = is_macro.shape
    dev = is_macro.device
    boot_v_win = boot_v_win.contiguous()
    boot_v_mile = boot_v_mile.contiguous()
    boot_v_combat = boot_v_combat.contiguous()
    block_n = 128 if half_n <= 128 else 256
    n_nblocks = triton.cdiv(half_n, block_n)

    if out_bufs is None:
        out_bufs = {
            "adv_win": torch.empty((H, T, half_n), dtype=torch.float32, device=dev),
            "adv_mile": torch.empty((H, T, half_n), dtype=torch.float32, device=dev),
            "adv_prac": torch.empty((H, T, half_n), dtype=torch.float32, device=dev),
            "ret_win": torch.empty((H, T, half_n), dtype=torch.float32, device=dev),
            "ret_mile": torch.empty((H, T, half_n), dtype=torch.float32, device=dev),
            "ret_combat": torch.empty((H, T, half_n), dtype=torch.float32, device=dev),
            "hp_tgt": torch.empty((H, T, half_n), dtype=torch.float32, device=dev),
            "hp_mask": torch.empty((H, T, half_n), dtype=torch.float32, device=dev),
            "is_prac": torch.empty((H, T, half_n), dtype=torch.uint8, device=dev),
            "raw_adv_full": torch.empty((H, T, half_n), dtype=torch.float32, device=dev),
            "block_stats": torch.empty((H * n_nblocks, 6), dtype=torch.float64, device=dev),
        }

    grid = (H, n_nblocks)
    _semimdp_dual_gae_aux_hp_kernel[grid](
        is_macro, is_macro.stride(0), is_macro.stride(1),
        was_practice, was_practice.stride(0), was_practice.stride(1),
        dones, dones.stride(0), dones.stride(1),
        combat_ended, combat_ended.stride(0), combat_ended.stride(1),
        combat_end_hp_frac, combat_end_hp_frac.stride(0), combat_end_hp_frac.stride(1),
        rew_win, rew_win.stride(0), rew_win.stride(1),
        rew_mile, rew_mile.stride(0), rew_mile.stride(1),
        rew_combat, rew_combat.stride(0), rew_combat.stride(1),
        v_win, v_win.stride(0), v_win.stride(1),
        v_mile, v_mile.stride(0), v_mile.stride(1),
        v_combat, v_combat.stride(0), v_combat.stride(1),
        boot_v_win, boot_v_mile, boot_v_combat,
        out_bufs["adv_win"],
        out_bufs["adv_mile"],
        out_bufs["adv_prac"],
        out_bufs["ret_win"],
        out_bufs["ret_mile"],
        out_bufs["ret_combat"],
        out_bufs["hp_tgt"],
        out_bufs["hp_mask"],
        out_bufs["is_prac"],
        out_bufs["raw_adv_full"],
        out_bufs["block_stats"],
        T=T,
        half_n=half_n,
        n_nblocks=n_nblocks,
        gamma_macro=float(gamma_macro),
        lam_macro=float(lam_macro),
        lam_combat=float(lam_combat),
        alpha_mile=float(alpha_mile),
        mile_min=float(mile_min),
        mile_max=float(mile_max),
        combat_min=float(combat_min),
        combat_max=float(combat_max),
        BLOCK_N=block_n,
    )
    return out_bufs


if HAS_TRITON:

    @triton.jit
    def _rew_combat_base_kernel(
        dones_ptr, s_dn_h, s_dn_t,
        was_prac_ptr, s_wp_h, s_wp_t,
        wons_ptr, s_wn_h, s_wn_t,
        pool_id_ptr, s_pp_h, s_pp_t,
        hp_d_ptr, s_hd_h, s_hd_t,
        estrip_ptr, s_es_h, s_es_t,
        db_win_ptr, s_db_h, s_db_t,
        pool_blends_ptr,
        out_rc_ptr,
        out_rshaped_ptr,
        out_blends_ptr,
        T: tl.constexpr,
        half_n: tl.constexpr,
        BLOCK_N: tl.constexpr,
    ):
        pid_h = tl.program_id(0)
        pid_t = tl.program_id(1)
        pid_n = tl.program_id(2)
        e_offs = pid_n * BLOCK_N + tl.arange(0, BLOCK_N)
        mask = e_offs < half_n

        dn = tl.load(dones_ptr + pid_h * s_dn_h + pid_t * s_dn_t + e_offs, mask=mask, other=0)
        wp = tl.load(was_prac_ptr + pid_h * s_wp_h + pid_t * s_wp_t + e_offs, mask=mask, other=0)
        wn = tl.load(wons_ptr + pid_h * s_wn_h + pid_t * s_wn_t + e_offs, mask=mask, other=0).to(tl.float32)
        pp = tl.load(pool_id_ptr + pid_h * s_pp_h + pid_t * s_pp_t + e_offs, mask=mask, other=0).to(tl.int32)
        pp = tl.minimum(tl.maximum(pp, 0), 3)
        hd = tl.load(hp_d_ptr + pid_h * s_hd_h + pid_t * s_hd_t + e_offs, mask=mask, other=0.0).to(tl.float32)
        es = tl.load(estrip_ptr + pid_h * s_es_h + pid_t * s_es_t + e_offs, mask=mask, other=0.0).to(tl.float32)
        db = tl.load(db_win_ptr + pid_h * s_db_h + pid_t * s_db_t + e_offs, mask=mask, other=0)
        bl = tl.load(pool_blends_ptr + pp, mask=mask, other=0.0).to(tl.float32)

        prac_done = (dn == 1) & (wp == 1)
        r_shaped = tl.where(wn > 0.5, 1.0 + 0.5 * hd, -1.0 + 0.5 * hd + 0.5 * es)
        r_boot = tl.where(db != 0, 1.0, 0.0)
        r_prac = (1.0 - bl) * r_shaped + bl * r_boot
        rc = tl.where(prac_done, r_prac, 0.0)

        out_off = pid_h * (T * half_n) + pid_t * half_n + e_offs
        tl.store(out_rc_ptr + out_off, rc, mask=mask)
        tl.store(out_rshaped_ptr + out_off, r_shaped, mask=mask)
        tl.store(out_blends_ptr + out_off, bl, mask=mask)

    @triton.jit
    def _finalize_adv_kernel(
        raw_full_ptr, raw_prac_ptr, is_prac_ptr, out_adv_ptr,
        mean_f, inv_std_f, valid_f,
        mean_p, inv_std_p, valid_p,
        n_elem,
        BLOCK: tl.constexpr,
    ):
        offs = tl.program_id(0) * BLOCK + tl.arange(0, BLOCK)
        mask = offs < n_elem
        ip = tl.load(is_prac_ptr + offs, mask=mask, other=0) != 0
        rf = tl.load(raw_full_ptr + offs, mask=mask, other=0.0).to(tl.float32)
        rp = tl.load(raw_prac_ptr + offs, mask=mask, other=0.0).to(tl.float32)
        nf = tl.where(valid_f != 0, (rf - mean_f) * inv_std_f, 0.0)
        np_ = tl.where(valid_p != 0, (rp - mean_p) * inv_std_p, 0.0)
        tl.store(out_adv_ptr + offs, tl.where(ip, np_, nf), mask=mask)

    @triton.jit
    def _apply_ema_boot_rew_kernel(
        pc_idx_ptr,
        ema_vw_ptr,
        ema_vm_ptr,
        blends_flat_ptr,
        rshaped_flat_ptr,
        rew_combat_flat_ptr,
        alpha_mile,
        prac_hp_bonus,
        n_pc,
        BLOCK: tl.constexpr,
    ):
        offs = tl.program_id(0) * BLOCK + tl.arange(0, BLOCK)
        mask = offs < n_pc
        idx = tl.load(pc_idx_ptr + offs, mask=mask, other=0).to(tl.int64)
        vw = tl.load(ema_vw_ptr + offs, mask=mask, other=0.0).to(tl.float32)
        vm = tl.load(ema_vm_ptr + offs, mask=mask, other=0.0).to(tl.float32)
        bl = tl.load(blends_flat_ptr + idx, mask=mask, other=0.0).to(tl.float32)
        rs = tl.load(rshaped_flat_ptr + idx, mask=mask, other=0.0).to(tl.float32)
        # On practice wins, r_shaped = 1.0 + 0.5 * prac_hp_delta_frac => hd = 2.0 * (rs - 1.0)
        # Match CPU two-step clamp exactly: clamp(v_macro) first, then add hp_b and clamp again!
        v_base = tl.minimum(tl.maximum(vw + alpha_mile * (vm * 0.25), 0.01), 1.50)
        hd = 2.0 * (rs - 1.0)
        hp_b = prac_hp_bonus * tl.minimum(tl.maximum(hd, -1.0), 0.5)
        v_mac = tl.minimum(tl.maximum(v_base + hp_b, 0.01), 1.50)
        r_final = (1.0 - bl) * rs + bl * v_mac
        tl.store(rew_combat_flat_ptr + idx, r_final, mask=mask)


def compute_rew_combat_base_gpu(
    info_views_gpu: dict[str, torch.Tensor],
    pool_blends_gpu: torch.Tensor,
    out_rc: torch.Tensor,
    out_rshaped: torch.Tensor,
    out_blends: torch.Tensor,
) -> None:
    """Single-kernel Triton computation of base `b_rew_combat_gpu`, `r_shaped`, and `blends`."""
    dn = info_views_gpu["dones"]
    wp = info_views_gpu["was_practice"]
    wn = info_views_gpu["wons"]
    pp = info_views_gpu["prac_pool_id"]
    hd = info_views_gpu["prac_hp_delta_frac"]
    es = info_views_gpu["prac_enemy_stripped"]
    db = info_views_gpu["prac_double_boss_win"]
    H, T, half_n = dn.shape
    block_n = 128 if half_n <= 128 else 256
    grid = (H, T, triton.cdiv(half_n, block_n))
    _rew_combat_base_kernel[grid](
        dn, dn.stride(0), dn.stride(1),
        wp, wp.stride(0), wp.stride(1),
        wn, wn.stride(0), wn.stride(1),
        pp, pp.stride(0), pp.stride(1),
        hd, hd.stride(0), hd.stride(1),
        es, es.stride(0), es.stride(1),
        db, db.stride(0), db.stride(1),
        pool_blends_gpu,
        out_rc, out_rshaped, out_blends,
        T=T, half_n=half_n, BLOCK_N=block_n,
    )


def finalize_normalized_adv_gpu(
    raw_adv_full: torch.Tensor,
    raw_adv_prac: torch.Tensor,
    is_prac_u8: torch.Tensor,
    out_adv: torch.Tensor,
    mean_f: float,
    inv_std_f: float,
    valid_f: bool,
    mean_p: float,
    inv_std_p: float,
    valid_p: bool,
) -> torch.Tensor:
    """Single-kernel Triton advantage normalization & full/practice merge."""
    n_elem = int(out_adv.numel())
    block = 1024
    _finalize_adv_kernel[(triton.cdiv(n_elem, block),)](
        raw_adv_full, raw_adv_prac, is_prac_u8, out_adv,
        float(mean_f), float(inv_std_f), 1 if valid_f else 0,
        float(mean_p), float(inv_std_p), 1 if valid_p else 0,
        n_elem, BLOCK=block,
    )
    return out_adv


def apply_ema_boot_rew_gpu(
    pc_idx_gpu: torch.Tensor,
    ema_vw: torch.Tensor,
    ema_vm: torch.Tensor,
    blends_flat: torch.Tensor,
    rshaped_flat: torch.Tensor,
    rew_combat_flat: torch.Tensor,
    alpha_mile: float,
    prac_hp_bonus: float = 0.0,
) -> None:
    """Single-kernel Triton scatter of blended EMA post-combat bootstrap rewards."""
    n_pc = int(pc_idx_gpu.numel())
    if n_pc <= 0:
        return
    block = 256
    _apply_ema_boot_rew_kernel[(triton.cdiv(n_pc, block),)](
        pc_idx_gpu, ema_vw, ema_vm, blends_flat, rshaped_flat, rew_combat_flat,
        float(alpha_mile), float(prac_hp_bonus), n_pc, BLOCK=block,
    )


@dataclass
class _PCChunk:
    slab: torch.Tensor
    views: dict[str, torch.Tensor]
    base_ptrs: tuple[int, ...]
    row_bytes: tuple[int, ...]


class PostCombatSlabCollector:
    """
    Zero-clone, zero-torch.cat chunked pinned public-obs slab collector for practice combat wins.
    Each chunk holds `chunk_sz` public-only observations in a single 64B-aligned pinned slab so
    C++ writes directly into the chunk and GPU transfers each chunk with ONE coalesced H2D DMA.
    """

    def __init__(
        self,
        proto_env: Any,
        chunk_sz: int,
        pin_memory: bool = True,
        init_chunks: int = 2,
    ) -> None:
        self._proto_env = proto_env
        self.chunk_sz = int(chunk_sz)
        self.pin_memory = bool(pin_memory)
        self.chunks: list[_PCChunk] = []
        self.count = 0
        self._idx_cap = max(1024, self.chunk_sz * max(2, init_chunks))
        self._flat_idx_t = torch.empty((self._idx_cap,), dtype=torch.int64)
        if self.pin_memory and torch.cuda.is_available():
            self._flat_idx_t = self._flat_idx_t.pin_memory()
        self._flat_idx_np = self._flat_idx_t.numpy()
        for _ in range(max(1, init_chunks)):
            self._add_chunk()

    def _add_chunk(self) -> _PCChunk:
        slab, views, bps, rbs = self._proto_env.alloc_pub_obs_slab(
            self.chunk_sz, device="cpu", pin_memory=self.pin_memory
        )
        # Ensure even unused padding rows in partial chunks carry a valid candidate bit
        views["cand_mask"][:, 0] = 1
        ch = _PCChunk(slab=slab, views=views, base_ptrs=bps, row_bytes=rbs)
        self.chunks.append(ch)
        return ch

    def reset(self) -> None:
        self.count = 0

    def _ensure_idx_cap(self, needed: int) -> None:
        if needed <= self._idx_cap:
            return
        new_cap = max(needed, self._idx_cap * 2)
        new_t = torch.empty((new_cap,), dtype=torch.int64)
        if self.pin_memory and torch.cuda.is_available():
            new_t = new_t.pin_memory()
        new_t[: self.count].copy_(self._flat_idx_t[: self.count])
        self._flat_idx_t = new_t
        self._flat_idx_np = new_t.numpy()
        self._idx_cap = new_cap

    def capture_step_if_needed(
        self,
        eh: Any,
        h: int,
        t_step: int,
        pool_blends_np: np.ndarray,
        stride_h: int,
        stride_t: int,
    ) -> None:
        """Fast ~2us NumPy check; only calls C++ snapshot writer when a blended practice combat wins."""
        m = (
            (eh._np_dones == 1)
            & (eh._np_was_practice == 1)
            & (eh._np_wons == 1)
            & (eh._np_prac_double_boss_win == 0)
        )
        if not m.any():
            return
        cand_idx = np.flatnonzero(m)
        pools = np.clip(eh._np_prac_pool_id[cand_idx], 0, 3)
        bl = pool_blends_np[pools]
        m2 = bl > 0.0
        if not m2.any():
            return
        nb_env_idx = cand_idx[m2].astype(np.int32, copy=False)
        n_add = int(nb_env_idx.size)
        self._ensure_idx_cap(self.count + n_add)
        base_flat = h * stride_h + t_step * stride_t
        self._flat_idx_np[self.count : self.count + n_add] = base_flat + nb_env_idx.astype(np.int64)

        rem = n_add
        src_off = 0
        while rem > 0:
            cid = self.count // self.chunk_sz
            in_off = self.count % self.chunk_sz
            while cid >= len(self.chunks):
                self._add_chunk()
            take = min(rem, self.chunk_sz - in_off)
            ch = self.chunks[cid]
            eh.fill_post_combat_obs_into_slab(
                nb_env_idx[src_off : src_off + take],
                ch.base_ptrs,
                ch.row_bytes,
                in_off,
            )
            self.count += take
            src_off += take
            rem -= take

    def flat_indices_tensor(self) -> torch.Tensor:
        return self._flat_idx_t[: self.count]

    def num_used_chunks(self) -> int:
        if self.count <= 0:
            return 0
        return (self.count + self.chunk_sz - 1) // self.chunk_sz


class CUDAGraphRolloutEngine:
    """
    Manages CUDA-Graph-captured:
      - `rollout_step` (per env half `h`, writes directly into `(H, T, half_n, ...)` GPU rollout buffers
        using an in-graph GPU step counter `t_idx`, samples actions, and executes pinned async D2H)
      - `boot_sT` (per env half `h`, value-only forward writing directly into `(H, half_n)` GPU tensors)
      - `ema_boot` (public-only `ema_model` value forward at fixed `ema_chunk_sz`, zero recompilations!)

    All graphs share one `torch.cuda.graph_pool_handle()` because they execute sequentially on the
    default CUDA stream, minimizing extra scratch VRAM (~50-80 MB total).
    """

    def __init__(
        self,
        *,
        orig_model: nn.Module,
        ema_model: nn.Module,
        mile_support: torch.Tensor,
        combat_support: torch.Tensor,
        env_halves: list[Any],
        gpu_slabs_h: list[tuple[torch.Tensor, dict[str, torch.Tensor]]],
        acts_cpu_h: list[torch.Tensor],
        ones_priv_h: list[torch.Tensor],
        bufs: dict[str, torch.Tensor | None],
        boot_vwin_gpu: torch.Tensor,
        boot_vmile_gpu: torch.Tensor,
        boot_vcombat_gpu: torch.Tensor,
        emit_priv_train: bool,
        feat_dtype: torch.dtype,
        amp_dtype: torch.dtype | None,
        use_compile: bool,
        use_cudagraph: bool,
        use_async_h2d_stream: bool,
        ema_chunk_sz: int,
        device: torch.device,
        capture_mcts_root: bool = False,
        ev_explore_eps_t: torch.Tensor | None = None,
    ) -> None:
        self.orig_model = orig_model
        self.ema_model = ema_model
        self.mile_support = mile_support
        self.combat_support = combat_support
        self.env_halves = env_halves
        self.n_halves = len(env_halves)
        self.gpu_slabs_h = gpu_slabs_h
        self.acts_cpu_h = acts_cpu_h
        self.ones_priv_h = ones_priv_h
        self.bufs = bufs
        self.boot_vwin_gpu = boot_vwin_gpu
        self.boot_vmile_gpu = boot_vmile_gpu
        self.boot_vcombat_gpu = boot_vcombat_gpu
        self.emit_priv_train = bool(emit_priv_train)
        self.feat_dtype = feat_dtype
        self.amp_dtype = amp_dtype
        self.use_compile = bool(use_compile)
        self.use_cudagraph = bool(use_cudagraph)
        self.use_async_h2d_stream = bool(use_async_h2d_stream and self.n_halves == 2)
        self.ema_chunk_sz = int(ema_chunk_sz)
        self.device = device
        self.capture_mcts_root = bool(capture_mcts_root)
        self.ev_explore_eps_t = ev_explore_eps_t

        half_n = int(env_halves[0].n_envs)
        max_cands = int(env_halves[0].max_cands)
        self.t_idx_h = [torch.zeros((1,), dtype=torch.int64, device=device) for _ in range(self.n_halves)]
        self.out_acts_gpu_h = [torch.empty((half_n,), dtype=torch.int32, device=device) for _ in range(self.n_halves)]
        if self.capture_mcts_root:
            self.out_logits_gpu_h: list[torch.Tensor | None] = [
                torch.empty((half_n, max_cands), dtype=torch.float32, device=device) for _ in range(self.n_halves)
            ]
            self.out_top1_gpu_h: list[torch.Tensor | None] = [
                torch.empty((half_n,), dtype=torch.float32, device=device) for _ in range(self.n_halves)
            ]
            self.out_vw_gpu_h: list[torch.Tensor | None] = [
                torch.empty((half_n,), dtype=torch.float32, device=device) for _ in range(self.n_halves)
            ]
            self.top1_cpu_h: list[torch.Tensor | None] = [
                torch.empty((half_n,), dtype=torch.float32).pin_memory() for _ in range(self.n_halves)
            ]
        else:
            self.out_logits_gpu_h = [None] * self.n_halves
            self.out_top1_gpu_h = [None] * self.n_halves
            self.out_vw_gpu_h = [None] * self.n_halves
            self.top1_cpu_h = [None] * self.n_halves

        # Overlap H2D obs_slab on dedicated copy stream when using 2-half ping-pong
        self.h2d_stream = torch.cuda.Stream(device=device) if self.use_async_h2d_stream else None
        self.h2d_events = [torch.cuda.Event() for _ in range(self.n_halves)] if self.use_async_h2d_stream else None

        # Pre-allocated fixed-size GPU public-obs slab & outputs for EMA post-combat bootstrap
        self.ema_gpu_slab, self.ema_gpu_views, _, _ = env_halves[0].alloc_pub_obs_slab(
            self.ema_chunk_sz, device=device, pin_memory=False
        )
        self.ema_gpu_views["cand_mask"][:, 0] = 1
        self.ema_vw_buf = torch.empty((self.ema_chunk_sz,), dtype=torch.float32, device=device)
        self.ema_vm_buf = torch.empty((self.ema_chunk_sz,), dtype=torch.float32, device=device)
        self._ema_out_cap = self.ema_chunk_sz * 2
        self._ema_vw_all = torch.empty((self._ema_out_cap,), dtype=torch.float32, device=device)
        self._ema_vm_all = torch.empty((self._ema_out_cap,), dtype=torch.float32, device=device)

        # Build inner compiled (or eager) functions — single compiled artifact shared across all halves!
        compile_opts = {"triton.cudagraphs": False}

        def _rollout_core(
            raw_g: torch.Tensor, raw_rl: torch.Tensor, raw_at: torch.Tensor, raw_ae: torch.Tensor, raw_af: torch.Tensor,
            raw_de: torch.Tensor, raw_dc: torch.Tensor, raw_dm: torch.Tensor, raw_re: torch.Tensor,
            raw_ppi: torch.Tensor, raw_ppa: torch.Tensor, raw_ept: torch.Tensor, raw_epi: torch.Tensor, raw_epa: torch.Tensor,
            raw_cm: torch.Tensor, raw_cs: torch.Tensor, raw_cd: torch.Tensor, raw_csem: torch.Tensor, raw_cf: torch.Tensor,
            raw_im: torch.Tensor,
            raw_pg: torch.Tensor | None, raw_ptt: torch.Tensor | None, raw_pte: torch.Tensor | None, raw_ptf: torch.Tensor | None,
            has_priv: torch.Tensor | None,
            dst_g: torch.Tensor, dst_rl: torch.Tensor, dst_at: torch.Tensor, dst_ae: torch.Tensor, dst_af: torch.Tensor,
            dst_de: torch.Tensor, dst_dc: torch.Tensor, dst_dm: torch.Tensor, dst_re: torch.Tensor,
            dst_ppi: torch.Tensor, dst_ppa: torch.Tensor, dst_ept: torch.Tensor, dst_epi: torch.Tensor, dst_epa: torch.Tensor,
            dst_cm: torch.Tensor, dst_cs: torch.Tensor, dst_cd: torch.Tensor, dst_csem: torch.Tensor, dst_cf: torch.Tensor,
            dst_im: torch.Tensor,
            dst_pg: torch.Tensor | None, dst_ptt: torch.Tensor | None, dst_pte: torch.Tensor | None, dst_ptf: torch.Tensor | None,
            dst_act: torch.Tensor, dst_lp: torch.Tensor, dst_vw: torch.Tensor, dst_vm: torch.Tensor, dst_vc: torch.Tensor,
            out_act: torch.Tensor, t_idx: torch.Tensor,
            out_logits: torch.Tensor | None, out_top1: torch.Tensor | None, out_vw: torch.Tensor | None,
            ev_explore_eps: torch.Tensor | None,
        ) -> None:
            g = raw_g.to(feat_dtype)
            rl = raw_rl.to(torch.uint8)
            at = raw_at.to(torch.uint8)
            ae = raw_ae.to(torch.int16)
            af = raw_af.to(feat_dtype)
            de = raw_de.to(torch.int16)
            re = raw_re.to(torch.int16)
            cs = raw_cs.to(torch.uint8)
            cd = raw_cd.to(torch.uint8)
            csem = raw_csem.to(torch.uint8)
            cf = raw_cf.to(feat_dtype)

            dst_g.index_copy_(0, t_idx, g.unsqueeze(0))
            dst_rl.index_copy_(0, t_idx, rl.unsqueeze(0))
            dst_at.index_copy_(0, t_idx, at.unsqueeze(0))
            dst_ae.index_copy_(0, t_idx, ae.unsqueeze(0))
            dst_af.index_copy_(0, t_idx, af.unsqueeze(0))
            dst_de.index_copy_(0, t_idx, de.unsqueeze(0))
            dst_dc.index_copy_(0, t_idx, raw_dc.unsqueeze(0))
            dst_dm.index_copy_(0, t_idx, raw_dm.unsqueeze(0))
            dst_re.index_copy_(0, t_idx, re.unsqueeze(0))
            dst_ppi.index_copy_(0, t_idx, raw_ppi.unsqueeze(0))
            dst_ppa.index_copy_(0, t_idx, raw_ppa.unsqueeze(0))
            dst_ept.index_copy_(0, t_idx, raw_ept.unsqueeze(0))
            dst_epi.index_copy_(0, t_idx, raw_epi.unsqueeze(0))
            dst_epa.index_copy_(0, t_idx, raw_epa.unsqueeze(0))
            dst_cm.index_copy_(0, t_idx, raw_cm.unsqueeze(0))
            dst_cs.index_copy_(0, t_idx, cs.unsqueeze(0))
            dst_cd.index_copy_(0, t_idx, cd.unsqueeze(0))
            dst_csem.index_copy_(0, t_idx, csem.unsqueeze(0))
            dst_cf.index_copy_(0, t_idx, cf.unsqueeze(0))
            dst_im.index_copy_(0, t_idx, raw_im.unsqueeze(0))

            if raw_pg is not None and raw_ptt is not None and raw_pte is not None and raw_ptf is not None:
                pg = raw_pg.to(feat_dtype)
                ptt = raw_ptt.to(torch.uint8)
                pte = raw_pte.to(torch.int16)
                ptf = raw_ptf.to(feat_dtype)
                assert dst_pg is not None and dst_ptt is not None and dst_pte is not None and dst_ptf is not None
                dst_pg.index_copy_(0, t_idx, pg.unsqueeze(0))
                dst_ptt.index_copy_(0, t_idx, ptt.unsqueeze(0))
                dst_pte.index_copy_(0, t_idx, pte.unsqueeze(0))
                dst_ptf.index_copy_(0, t_idx, ptf.unsqueeze(0))
            else:
                pg = ptt = pte = ptf = None

            with torch.no_grad():
                if amp_dtype is not None:
                    with torch.autocast(device_type="cuda", dtype=amp_dtype):
                        logits, vw_l, vm_l, vc_l, _ = orig_model(
                            g, rl, at, ae, af, de, raw_dc, raw_dm, re,
                            raw_ppi, raw_ppa, raw_ept, raw_epi, raw_epa,
                            raw_cm, cs, cd, csem, cf, raw_im,
                            pg, ptt, pte, ptf, has_priv,
                        )
                else:
                    logits, vw_l, vm_l, vc_l, _ = orig_model(
                        g, rl, at, ae, af, de, raw_dc, raw_dm, re,
                        raw_ppi, raw_ppa, raw_ept, raw_epi, raw_epa,
                        raw_cm, cs, cd, csem, cf, raw_im,
                        pg, ptt, pte, ptf, has_priv,
                    )
                logits_f = logits.float()
                v_win = torch.sigmoid(vw_l.float())
                v_mile = (F.softmax(vm_l.float(), dim=-1) * mile_support).sum(dim=-1)
                v_combat = (F.softmax(vc_l.float(), dim=-1) * combat_support).sum(dim=-1)
                log_probs = F.log_softmax(logits_f, dim=-1)
                probs = log_probs.exp()
                if ev_explore_eps is not None:
                    # Targeted deadlock-breaker ONLY for WuppyInTrouble (ent_event(21)=1301)
                    # and FakeShop holding FoulPotion (ent_event(120)=1400 with legal CSEM_EVENT_OPT=9).
                    is_ev_ctx = raw_at.eq(11)
                    is_wuppy = (is_ev_ctx & raw_ae.eq(1301)).any(dim=-1)
                    is_fake_fight = (is_ev_ctx & raw_ae.eq(1400)).any(dim=-1) & (raw_cm.ne(0) & raw_csem.eq(9)).any(dim=-1)
                    eps_m = (is_wuppy | is_fake_fight).unsqueeze(-1).float() * ev_explore_eps
                    legal_f = raw_cm.ne(0).float()
                    unif = legal_f / legal_f.sum(dim=-1, keepdim=True).clamp_min(1.0)
                    probs_sample = probs * (1.0 - eps_m) + unif * eps_m
                else:
                    probs_sample = probs
                actions = torch.multinomial(probs_sample, num_samples=1).squeeze(-1)
                logp = log_probs.gather(-1, actions.unsqueeze(-1)).squeeze(-1)
                actions_i32 = actions.to(torch.int32)
                dst_act.index_copy_(0, t_idx, actions_i32.unsqueeze(0))
                dst_lp.index_copy_(0, t_idx, logp.unsqueeze(0))
                dst_vw.index_copy_(0, t_idx, v_win.unsqueeze(0))
                dst_vm.index_copy_(0, t_idx, v_mile.unsqueeze(0))
                dst_vc.index_copy_(0, t_idx, v_combat.unsqueeze(0))
                out_act.copy_(actions_i32)
                if out_logits is not None and out_top1 is not None and out_vw is not None:
                    out_logits.copy_(logits_f)
                    out_top1.copy_(probs.max(dim=-1).values)
                    out_vw.copy_(v_win)
                t_idx.add_(1)

        def _boot_core(
            raw_g: torch.Tensor, raw_rl: torch.Tensor, raw_at: torch.Tensor, raw_ae: torch.Tensor, raw_af: torch.Tensor,
            raw_de: torch.Tensor, raw_dc: torch.Tensor, raw_dm: torch.Tensor, raw_re: torch.Tensor,
            raw_ppi: torch.Tensor, raw_ppa: torch.Tensor, raw_ept: torch.Tensor, raw_epi: torch.Tensor, raw_epa: torch.Tensor,
            raw_cm: torch.Tensor, raw_cs: torch.Tensor, raw_cd: torch.Tensor, raw_csem: torch.Tensor, raw_cf: torch.Tensor,
            raw_im: torch.Tensor,
            raw_pg: torch.Tensor | None, raw_ptt: torch.Tensor | None, raw_pte: torch.Tensor | None, raw_ptf: torch.Tensor | None,
            has_priv: torch.Tensor | None,
            out_vw: torch.Tensor, out_vm: torch.Tensor, out_vc: torch.Tensor,
        ) -> None:
            g = raw_g.to(feat_dtype)
            rl = raw_rl.to(torch.uint8)
            at = raw_at.to(torch.uint8)
            ae = raw_ae.to(torch.int16)
            af = raw_af.to(feat_dtype)
            de = raw_de.to(torch.int16)
            re = raw_re.to(torch.int16)
            cs = raw_cs.to(torch.uint8)
            cd = raw_cd.to(torch.uint8)
            csem = raw_csem.to(torch.uint8)
            cf = raw_cf.to(feat_dtype)
            if raw_pg is not None and raw_ptt is not None and raw_pte is not None and raw_ptf is not None:
                pg = raw_pg.to(feat_dtype)
                ptt = raw_ptt.to(torch.uint8)
                pte = raw_pte.to(torch.int16)
                ptf = raw_ptf.to(feat_dtype)
            else:
                pg = ptt = pte = ptf = None

            with torch.no_grad():
                if amp_dtype is not None:
                    with torch.autocast(device_type="cuda", dtype=amp_dtype):
                        _, vw_l, vm_l, vc_l, _ = orig_model(
                            g, rl, at, ae, af, de, raw_dc, raw_dm, re,
                            raw_ppi, raw_ppa, raw_ept, raw_epi, raw_epa,
                            raw_cm, cs, cd, csem, cf, raw_im,
                            pg, ptt, pte, ptf, has_priv,
                        )
                else:
                    _, vw_l, vm_l, vc_l, _ = orig_model(
                        g, rl, at, ae, af, de, raw_dc, raw_dm, re,
                        raw_ppi, raw_ppa, raw_ept, raw_epi, raw_epa,
                        raw_cm, cs, cd, csem, cf, raw_im,
                        pg, ptt, pte, ptf, has_priv,
                    )
                out_vw.copy_(torch.sigmoid(vw_l.float()))
                out_vm.copy_((F.softmax(vm_l.float(), dim=-1) * mile_support).sum(dim=-1))
                out_vc.copy_((F.softmax(vc_l.float(), dim=-1) * combat_support).sum(dim=-1))

        def _ema_core(
            raw_g: torch.Tensor, raw_rl: torch.Tensor, raw_at: torch.Tensor, raw_ae: torch.Tensor, raw_af: torch.Tensor,
            raw_de: torch.Tensor, raw_dc: torch.Tensor, raw_dm: torch.Tensor, raw_re: torch.Tensor,
            raw_ppi: torch.Tensor, raw_ppa: torch.Tensor, raw_ept: torch.Tensor, raw_epi: torch.Tensor, raw_epa: torch.Tensor,
            raw_cm: torch.Tensor, raw_cs: torch.Tensor, raw_cd: torch.Tensor, raw_csem: torch.Tensor, raw_cf: torch.Tensor,
            raw_im: torch.Tensor,
            out_vw: torch.Tensor, out_vm: torch.Tensor,
        ) -> None:
            # Strict No-S/L public value evaluation: priv_* = None, has_priv = None!
            with torch.no_grad():
                if amp_dtype is not None:
                    with torch.autocast(device_type="cuda", dtype=amp_dtype):
                        _, vw_l, vm_l, _, _ = ema_model(
                            raw_g, raw_rl, raw_at, raw_ae, raw_af, raw_de, raw_dc, raw_dm, raw_re,
                            raw_ppi, raw_ppa, raw_ept, raw_epi, raw_epa,
                            raw_cm, raw_cs, raw_cd, raw_csem, raw_cf, raw_im,
                            None, None, None, None, None,
                        )
                else:
                    _, vw_l, vm_l, _, _ = ema_model(
                        raw_g, raw_rl, raw_at, raw_ae, raw_af, raw_de, raw_dc, raw_dm, raw_re,
                        raw_ppi, raw_ppa, raw_ept, raw_epi, raw_epa,
                        raw_cm, raw_cs, raw_cd, raw_csem, raw_cf, raw_im,
                        None, None, None, None, None,
                    )
                out_vw.copy_(torch.sigmoid(vw_l.float()))
                out_vm.copy_((F.softmax(vm_l.float(), dim=-1) * mile_support).sum(dim=-1))

        if self.use_compile:
            self._rollout_fn = torch.compile(_rollout_core, options=compile_opts)
            self._boot_fn = torch.compile(_boot_core, options=compile_opts)
            self._ema_fn = torch.compile(_ema_core, options=compile_opts)
        else:
            self._rollout_fn = _rollout_core
            self._boot_fn = _boot_core
            self._ema_fn = _ema_core

        self._captured = False
        self._graph_pool: Any = None
        self._rollout_graphs: list[torch.cuda.CUDAGraph] = []
        self._boot_graphs: list[torch.cuda.CUDAGraph] = []
        self._ema_graph: torch.cuda.CUDAGraph | None = None
        self._ema_small_sz = 64 if self.ema_chunk_sz > 64 else 0
        self._ema_graph_small: torch.cuda.CUDAGraph | None = None
        if self._ema_small_sz > 0 and self.use_compile:
            self._ema_fn_small = torch.compile(_ema_core, options=compile_opts)
        else:
            self._ema_fn_small = _ema_core

    def _rollout_args(self, h: int) -> tuple[Any, ...]:
        gv = self.gpu_slabs_h[h][1]
        b = self.bufs
        ep = self.emit_priv_train
        b_pg = b["pg"]
        b_ptt = b["ptt"]
        b_pte = b["pte"]
        b_ptf = b["ptf"]
        return (
            gv["globals"], gv["relics"], gv["act_types"], gv["act_eids"], gv["act_feats"],
            gv["deck_eids"], gv["deck_counts"], gv["deck_meta"], gv["relic_eids"],
            gv["p_pwr_ids"], gv["p_pwr_amts"], gv["e_pwr_tok"], gv["e_pwr_ids"], gv["e_pwr_amts"],
            gv["cand_mask"], gv["cand_src"], gv["cand_dst"], gv["cand_sem"], gv["cand_feats"],
            gv["is_macro"],
            gv["priv_globals"] if ep else None,
            gv["priv_tok_types"] if ep else None,
            gv["priv_tok_eids"] if ep else None,
            gv["priv_tok_feats"] if ep else None,
            self.ones_priv_h[h] if ep else None,
            b["globals"][h], b["relics"][h], b["at"][h], b["ae"][h], b["af"][h],
            b["de"][h], b["dc"][h], b["dm"][h], b["re"][h],
            b["ppi"][h], b["ppa"][h], b["ept"][h], b["epi"][h], b["epa"][h],
            b["cmask"][h], b["csrc"][h], b["cdst"][h], b["csem"][h], b["cfeats"][h],
            b["is_macro"][h],
            b_pg[h] if (ep and b_pg is not None) else None,
            b_ptt[h] if (ep and b_ptt is not None) else None,
            b_pte[h] if (ep and b_pte is not None) else None,
            b_ptf[h] if (ep and b_ptf is not None) else None,
            b["actions"][h], b["logp"][h], b["vwin"][h], b["vmile"][h], b["vcombat"][h],
            self.out_acts_gpu_h[h], self.t_idx_h[h],
            self.out_logits_gpu_h[h], self.out_top1_gpu_h[h], self.out_vw_gpu_h[h],
            self.ev_explore_eps_t,
        )

    def _boot_args(self, h: int) -> tuple[Any, ...]:
        gv = self.gpu_slabs_h[h][1]
        ep = self.emit_priv_train
        return (
            gv["globals"], gv["relics"], gv["act_types"], gv["act_eids"], gv["act_feats"],
            gv["deck_eids"], gv["deck_counts"], gv["deck_meta"], gv["relic_eids"],
            gv["p_pwr_ids"], gv["p_pwr_amts"], gv["e_pwr_tok"], gv["e_pwr_ids"], gv["e_pwr_amts"],
            gv["cand_mask"], gv["cand_src"], gv["cand_dst"], gv["cand_sem"], gv["cand_feats"],
            gv["is_macro"],
            gv["priv_globals"] if ep else None,
            gv["priv_tok_types"] if ep else None,
            gv["priv_tok_eids"] if ep else None,
            gv["priv_tok_feats"] if ep else None,
            self.ones_priv_h[h] if ep else None,
            self.boot_vwin_gpu[h], self.boot_vmile_gpu[h], self.boot_vcombat_gpu[h],
        )

    def _ema_args(self, limit: int = 0) -> tuple[Any, ...]:
        ev = self.ema_gpu_views
        if limit > 0:
            return (
                ev["globals"][:limit], ev["relics"][:limit], ev["act_types"][:limit], ev["act_eids"][:limit], ev["act_feats"][:limit],
                ev["deck_eids"][:limit], ev["deck_counts"][:limit], ev["deck_meta"][:limit], ev["relic_eids"][:limit],
                ev["p_pwr_ids"][:limit], ev["p_pwr_amts"][:limit], ev["e_pwr_tok"][:limit], ev["e_pwr_ids"][:limit], ev["e_pwr_amts"][:limit],
                ev["cand_mask"][:limit], ev["cand_src"][:limit], ev["cand_dst"][:limit], ev["cand_sem"][:limit], ev["cand_feats"][:limit],
                ev["is_macro"][:limit],
                self.ema_vw_buf[:limit], self.ema_vm_buf[:limit],
            )
        return (
            ev["globals"], ev["relics"], ev["act_types"], ev["act_eids"], ev["act_feats"],
            ev["deck_eids"], ev["deck_counts"], ev["deck_meta"], ev["relic_eids"],
            ev["p_pwr_ids"], ev["p_pwr_amts"], ev["e_pwr_tok"], ev["e_pwr_ids"], ev["e_pwr_amts"],
            ev["cand_mask"], ev["cand_src"], ev["cand_dst"], ev["cand_sem"], ev["cand_feats"],
            ev["is_macro"],
            self.ema_vw_buf, self.ema_vm_buf,
        )

    def ensure_captured(self) -> None:
        if not self.use_cudagraph or self._captured:
            return
        self.orig_model.eval()
        self.ema_model.eval()

        # Copy valid initial obs into GPU slabs before warmup/capture
        for h in range(self.n_halves):
            self.gpu_slabs_h[h][0].copy_(self.env_halves[h].obs_slab, non_blocking=False)

        # Warmup on a side stream as recommended by PyTorch CUDAGraph docs
        s_warm = torch.cuda.Stream(device=self.device)
        s_warm.wait_stream(torch.cuda.current_stream(self.device))
        with torch.cuda.stream(s_warm):
            for _ in range(3):
                for h in range(self.n_halves):
                    self.t_idx_h[h].zero_()
                    self._rollout_fn(*self._rollout_args(h))
                    self.acts_cpu_h[h].copy_(self.out_acts_gpu_h[h], non_blocking=True)
                    self._boot_fn(*self._boot_args(h))
                self._ema_fn(*self._ema_args())
                if self._ema_small_sz > 0:
                    self._ema_fn_small(*self._ema_args(self._ema_small_sz))
        torch.cuda.current_stream(self.device).wait_stream(s_warm)
        torch.cuda.synchronize(self.device)

        self._graph_pool = torch.cuda.graph_pool_handle()
        self._rollout_graphs = []
        self._boot_graphs = []

        # Capture pure device-compute rollout & s_T bootstrap graphs (per half, sharing _graph_pool).
        # Keeping Host<->Device DMA copies OUTSIDE the CUDA Graph avoids CUDA cross-engine
        # compute<->copy graph barriers (+0.65ms..+2.0ms/step overhead).
        for h in range(self.n_halves):
            self.t_idx_h[h].zero_()
            g_roll = torch.cuda.CUDAGraph()
            r_args = self._rollout_args(h)
            with torch.cuda.graph(g_roll, pool=self._graph_pool):
                self._rollout_fn(*r_args)
            self._rollout_graphs.append(g_roll)

            g_boot = torch.cuda.CUDAGraph()
            b_args = self._boot_args(h)
            with torch.cuda.graph(g_boot, pool=self._graph_pool):
                self._boot_fn(*b_args)
            self._boot_graphs.append(g_boot)

        g_ema = torch.cuda.CUDAGraph()
        e_args = self._ema_args()
        with torch.cuda.graph(g_ema, pool=self._graph_pool):
            self._ema_fn(*e_args)
        self._ema_graph = g_ema

        if self._ema_small_sz > 0:
            g_ema_s = torch.cuda.CUDAGraph()
            es_args = self._ema_args(self._ema_small_sz)
            with torch.cuda.graph(g_ema_s, pool=self._graph_pool):
                self._ema_fn_small(*es_args)
            self._ema_graph_small = g_ema_s

        torch.cuda.synchronize(self.device)
        self._captured = True

    def reset_rollout_counters(self) -> None:
        if self.h2d_stream is not None:
            # Ensure h2d_stream does not overwrite gpu_slabs_h before prior default-stream work (e.g. boot_sT) finishes
            self.h2d_stream.wait_stream(torch.cuda.current_stream(self.device))
        for h in range(self.n_halves):
            self.t_idx_h[h].zero_()

    def run_rollout_step(self, h: int, sync_d2h: bool = False) -> None:
        """Execute one rollout step for env half `h` (H2D -> forward/sample/store -> D2H)."""
        if self.use_async_h2d_stream:
            assert self.h2d_stream is not None and self.h2d_events is not None
            with torch.cuda.stream(self.h2d_stream):
                self.gpu_slabs_h[h][0].copy_(self.env_halves[h].obs_slab, non_blocking=True)
                self.h2d_events[h].record()
            torch.cuda.current_stream(self.device).wait_event(self.h2d_events[h])
        else:
            self.gpu_slabs_h[h][0].copy_(self.env_halves[h].obs_slab, non_blocking=True)

        if self.use_cudagraph:
            self._rollout_graphs[h].replay()
        else:
            self._rollout_fn(*self._rollout_args(h))

        if self.capture_mcts_root:
            top1_cpu = self.top1_cpu_h[h]
            top1_gpu = self.out_top1_gpu_h[h]
            assert top1_cpu is not None and top1_gpu is not None
            top1_cpu.copy_(top1_gpu, non_blocking=True)
        self.acts_cpu_h[h].copy_(self.out_acts_gpu_h[h], non_blocking=not sync_d2h)

    def run_boot_sT(self) -> None:
        """Launch s_T bootstrap value evaluation for all halves asynchronously on GPU."""
        if self.use_async_h2d_stream and self.n_halves == 2:
            assert self.h2d_stream is not None and self.h2d_events is not None
            cur_stream = torch.cuda.current_stream(self.device)
            self.h2d_stream.wait_stream(cur_stream)
            with torch.cuda.stream(self.h2d_stream):
                for h in range(self.n_halves):
                    self.gpu_slabs_h[h][0].copy_(self.env_halves[h].obs_slab, non_blocking=True)
                    self.h2d_events[h].record()
            for h in range(self.n_halves):
                cur_stream.wait_event(self.h2d_events[h])
                if self.use_cudagraph:
                    self._boot_graphs[h].replay()
                else:
                    self._boot_fn(*self._boot_args(h))
            return

        for h in range(self.n_halves):
            self.gpu_slabs_h[h][0].copy_(self.env_halves[h].obs_slab, non_blocking=True)
            if self.use_cudagraph:
                self._boot_graphs[h].replay()
            else:
                self._boot_fn(*self._boot_args(h))

    def eval_ema_chunks_gpu(self, collector: PostCombatSlabCollector) -> tuple[torch.Tensor, torch.Tensor]:
        """
        Evaluate `ema_model` public values (Strict No-S/L has_priv=0) over all collected post-combat
        chunks directly on GPU, returning `(v_win_all, v_mile_all)` of shape `(collector.count,)`.
        """
        if collector.chunk_sz != self.ema_chunk_sz:
            raise ValueError(
                f"PostCombatSlabCollector.chunk_sz ({collector.chunk_sz}) != ema_chunk_sz ({self.ema_chunk_sz})"
            )
        total = collector.count
        if total <= 0:
            empty = torch.empty((0,), dtype=torch.float32, device=self.device)
            return empty, empty
        if total > self._ema_out_cap:
            self._ema_out_cap = max(total, self._ema_out_cap * 2)
            self._ema_vw_all = torch.empty((self._ema_out_cap,), dtype=torch.float32, device=self.device)
            self._ema_vm_all = torch.empty((self._ema_out_cap,), dtype=torch.float32, device=self.device)

        n_chunks = collector.num_used_chunks()
        csz = collector.chunk_sz
        small_sz = self._ema_small_sz
        for cid in range(n_chunks):
            off = cid * csz
            valid_k = min(csz, total - off)
            self.ema_gpu_slab.copy_(collector.chunks[cid].slab, non_blocking=True)
            use_small = small_sz > 0 and valid_k <= small_sz
            if self.use_cudagraph:
                if use_small:
                    assert self._ema_graph_small is not None
                    self._ema_graph_small.replay()
                else:
                    assert self._ema_graph is not None
                    self._ema_graph.replay()
            else:
                if use_small:
                    self._ema_fn_small(*self._ema_args(small_sz))
                else:
                    self._ema_fn(*self._ema_args())
            self._ema_vw_all[off : off + valid_k].copy_(self.ema_vw_buf[:valid_k])
            self._ema_vm_all[off : off + valid_k].copy_(self.ema_vm_buf[:valid_k])
        return self._ema_vw_all[:total], self._ema_vm_all[:total]


__all__ = [
    "HAS_TRITON",
    "PostCombatSlabCollector",
    "CUDAGraphRolloutEngine",
    "apply_ema_boot_rew_gpu",
    "compute_rew_combat_base_gpu",
    "finalize_normalized_adv_gpu",
    "semimdp_dual_gae_and_aux_hp_gpu",
]
