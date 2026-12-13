"""DDP PPO Trainer for STS2 v0.114.0 (Round-9.1 / E2E v3.1, Ironclad A10, Strict No-S/L)."""
from __future__ import annotations

import argparse
import contextlib
import copy
import json
import math
import os
import queue
import shutil
import sys
import threading
import time
from concurrent.futures import Future, ThreadPoolExecutor
from pathlib import Path
from typing import Any

import numpy as np
import torch
import torch.distributed as dist
import torch.nn as nn
import torch.nn.functional as F
from torch.nn.parallel import DistributedDataParallel as DDP

ROOT = Path(__file__).resolve().parents[3]
if str(ROOT / "python") not in sys.path:
    sys.path.insert(0, str(ROOT / "python"))

from sts2.env.vec_env import E2Ev3VectorEnv
from sts2.eval.deterministic import run_deterministic_eval_v3
from sts2.model.layers import twohot_ce_loss, update_ema
from sts2.model.transformer import E2Ev3EntityTransformer, E2Ev3ModelConfig, act_v3_from_tensors
from sts2.train.adaptive_scheduler import AdaptivePhaseScheduler, PhaseConfig
from sts2.train.dist_utils import (
    append_jsonl,
    atomic_torch_save,
    init_distributed,
    resolve_resume_path,
    strip_state_dict_prefix,
)
from sts2.train.gae import (
    compute_combat_end_hp_targets,
    compute_semimdp_dual_gae,
    normalize_masked_global,
)
from sts2.train.muon import HybridMuonAdamW, split_muon_adamw_params
from sts2.train.rollout_accel import (
    HAS_TRITON,
    CUDAGraphRolloutEngine,
    PostCombatSlabCollector,
    apply_ema_boot_rew_gpu,
    compute_rew_combat_base_gpu,
    finalize_normalized_adv_gpu,
    semimdp_dual_gae_and_aux_hp_gpu,
)
from sts2.train.scheduler import StagedPlateauScheduler


def _ppo_v3_loss_impl(
    logits: torch.Tensor,
    vw_logit: torch.Tensor,
    vm_logits: torch.Tensor,
    vc_logits: torch.Tensor,
    aux_hp_logit: torch.Tensor,
    mac: torch.Tensor,
    mlp: torch.Tensor,
    madv: torch.Tensor,
    mret_w: torch.Tensor,
    mret_m: torch.Tensor,
    mret_c: torch.Tensor,
    m_hp_tgt: torch.Tensor,
    m_hp_mask: torch.Tensor,
    m_is_prac: torch.Tensor,
    mmc: torch.Tensor,
    clip_coef: float,
    vf_coef: float,
    aux_hp_coef: float,
    ent_c_t: torch.Tensor,
    ent_m_t: torch.Tensor,
    inv_accum_t: torch.Tensor,
    mile_min: float,
    mile_max: float,
    mile_bins: int,
    combat_min: float,
    combat_max: float,
    combat_bins: int,
    m_lethal_ovr: torch.Tensor | None = None,
    macro_pg_weight: float = 1.0,
    m_mcts_ovr: torch.Tensor | None = None,
    m_pi_mcts: torch.Tensor | None = None,
    mcts_kl_coef: torch.Tensor | float = 0.0,
    m_critic_mask: torch.Tensor | None = None,
) -> tuple[
    torch.Tensor, torch.Tensor, torch.Tensor, torch.Tensor, torch.Tensor, torch.Tensor,
    torch.Tensor, torch.Tensor, torch.Tensor, torch.Tensor, torch.Tensor, torch.Tensor,
    torch.Tensor,
]:
    logits_f = logits.float()
    vw_f = vw_logit.float()
    hp_f = aux_hp_logit.float()

    log_probs = F.log_softmax(logits_f, dim=-1)
    probs = log_probs.exp()
    new_logp = log_probs.gather(-1, mac.unsqueeze(-1)).squeeze(-1)
    ent_per_step = -(probs * log_probs.clamp(min=-1e4)).sum(dim=-1)

    # Mask PPO policy gradient strictly on lethal-overridden and MCTS-overridden steps
    # (never reward off-policy overrides with PPO ratio!), while keeping ALL critic heads
    # (V_win, V_mile, V_combat, aux_hp) 100% unmasked on those trajectories!
    pg_mask = torch.ones_like(mmc)
    if m_lethal_ovr is not None:
        pg_mask = pg_mask * (1.0 - m_lethal_ovr)
    if m_mcts_ovr is not None:
        pg_mask = pg_mask * (1.0 - m_mcts_ovr)
    pg_denom = pg_mask.sum().clamp(min=1.0)

    log_ratio = (new_logp - mlp).clamp(-20.0, 20.0)
    ratio = log_ratio.exp()
    pg1 = -madv * ratio
    pg2 = -madv * torch.clamp(ratio, 1.0 - clip_coef, 1.0 + clip_coef)
    if macro_pg_weight != 1.0:
        pg_w = pg_mask * (1.0 + mmc * (macro_pg_weight - 1.0))
        pg_loss = (torch.max(pg1, pg2) * pg_w).sum() / pg_w.sum().clamp(min=1.0)
    else:
        pg_loss = (torch.max(pg1, pg2) * pg_mask).sum() / pg_denom

    full_mask = 1.0 - m_is_prac
    if m_critic_mask is not None:
        vf_full_mask = full_mask * m_critic_mask
        hp_mask_eff = m_hp_mask * m_critic_mask
    else:
        vf_full_mask = full_mask
        hp_mask_eff = m_hp_mask
    full_denom = vf_full_mask.sum().clamp(min=1.0)
    prac_denom = m_is_prac.sum().clamp(min=1.0)

    v_win_bce_per = F.binary_cross_entropy_with_logits(vw_f, mret_w, reduction="none")
    v_win_loss = (v_win_bce_per * vf_full_mask).sum() / full_denom

    v_mile_ce_per = twohot_ce_loss(vm_logits, mret_m, mile_min, mile_max, mile_bins)
    v_mile_loss = (v_mile_ce_per * vf_full_mask).sum() / full_denom

    v_combat_ce_per = twohot_ce_loss(vc_logits, mret_c, combat_min, combat_max, combat_bins)
    v_combat_loss = (v_combat_ce_per * m_is_prac).sum() / prac_denom

    vf_total = v_win_loss + 0.5 * v_mile_loss + 0.5 * v_combat_loss

    # Post-combat HP fraction auxiliary head (always keeps aux_hp_head in autograd graph when enabled)
    hp_denom = hp_mask_eff.sum().clamp(min=1.0)
    aux_hp_per = F.binary_cross_entropy_with_logits(hp_f, m_hp_tgt, reduction="none")
    aux_hp_loss = (aux_hp_per * hp_mask_eff).sum() / hp_denom

    c_mask = 1.0 - mmc
    ent_weights = mmc * ent_m_t + c_mask * ent_c_t
    ent_bonus = (ent_per_step * ent_weights * pg_mask).sum() / pg_denom

    if m_mcts_ovr is not None and m_pi_mcts is not None:
        pi_t = m_pi_mcts.float()
        pi_sum = pi_t.sum(dim=-1, keepdim=True)
        pi_valid = m_mcts_ovr * pi_sum.squeeze(-1).gt(1e-6).float()
        pi_norm = pi_t / pi_sum.clamp(min=1e-8)
        ce_m = -(pi_norm * log_probs.clamp(min=-50.0)).sum(dim=-1)
        ent_pi = -(pi_norm * pi_norm.clamp(min=1e-8).log()).sum(dim=-1)
        kl_m_per = (ce_m - ent_pi).clamp(min=0.0)
        kl_m_sum = (kl_m_per * pi_valid).sum()
        # Normalize by global microbatch size B (not pi_valid.sum()) so MCTS steps do not
        # get amplified 1/f_m (~12x) relative to PPO PG and combat entropy bonus!
        mcts_kl_loss = kl_m_sum / float(pi_valid.numel())
        mcts_kl_log = kl_m_sum / pi_valid.sum().clamp(min=1.0)
    else:
        mcts_kl_loss = pg_loss.new_zeros(())
        mcts_kl_log = mcts_kl_loss

    loss = (
        pg_loss + vf_coef * vf_total + aux_hp_coef * aux_hp_loss + mcts_kl_coef * mcts_kl_loss - ent_bonus
    ) * inv_accum_t

    approx_kl = (((ratio - 1.0) - log_ratio) * pg_mask).sum() / pg_denom
    clipfrac = (((ratio - 1.0).abs() > clip_coef).float() * pg_mask).sum() / pg_denom
    ent_c_sum = (ent_per_step * c_mask).sum()
    ent_c_cnt = c_mask.sum()
    ent_m_sum = (ent_per_step * mmc).sum()
    ent_m_cnt = mmc.sum()
    return (
        loss,
        pg_loss.detach(),
        v_win_loss.detach(),
        v_mile_loss.detach(),
        v_combat_loss.detach(),
        aux_hp_loss.detach(),
        approx_kl.detach(),
        clipfrac.detach(),
        ent_c_sum.detach(),
        ent_c_cnt.detach(),
        ent_m_sum.detach(),
        ent_m_cnt.detach(),
        mcts_kl_log.detach(),
    )


def _ppo_v3_loss_with_stats(
    logits: torch.Tensor,
    vw_logit: torch.Tensor,
    vm_logits: torch.Tensor,
    vc_logits: torch.Tensor,
    aux_hp_logit: torch.Tensor,
    mac: torch.Tensor,
    mlp: torch.Tensor,
    madv: torch.Tensor,
    mret_w: torch.Tensor,
    mret_m: torch.Tensor,
    mret_c: torch.Tensor,
    m_hp_tgt: torch.Tensor,
    m_hp_mask: torch.Tensor,
    m_is_prac: torch.Tensor,
    m_lethal_ovr: torch.Tensor,
    mmc: torch.Tensor,
    clip_coef: float,
    vf_coef: float,
    aux_hp_coef: float,
    ent_c_t: torch.Tensor,
    ent_m_t: torch.Tensor,
    inv_accum_t: torch.Tensor,
    mile_min: float,
    mile_max: float,
    mile_bins: int,
    combat_min: float,
    combat_max: float,
    combat_bins: int,
    macro_pg_weight: float = 1.0,
    m_mcts_ovr: torch.Tensor | None = None,
    m_pi_mcts: torch.Tensor | None = None,
    mcts_kl_coef: torch.Tensor | float = 0.0,
    m_critic_mask: torch.Tensor | None = None,
) -> tuple[torch.Tensor, torch.Tensor]:
    """Compiled-friendly wrapper fusing all 12 detached metric scalars into one (12,) float64 vector."""
    (
        loss,
        pg_loss,
        v_win_loss,
        v_mile_loss,
        v_combat_loss,
        aux_hp_loss,
        approx_kl,
        clipfrac,
        ent_c_sum,
        ent_c_cnt,
        ent_m_sum,
        ent_m_cnt,
        mcts_kl_loss,
    ) = _ppo_v3_loss_impl(
        logits, vw_logit, vm_logits, vc_logits, aux_hp_logit,
        mac, mlp, madv, mret_w, mret_m, mret_c, m_hp_tgt, m_hp_mask, m_is_prac, mmc,
        clip_coef, vf_coef, aux_hp_coef, ent_c_t, ent_m_t, inv_accum_t,
        mile_min, mile_max, mile_bins, combat_min, combat_max, combat_bins,
        m_lethal_ovr=m_lethal_ovr,
        macro_pg_weight=macro_pg_weight,
        m_mcts_ovr=m_mcts_ovr,
        m_pi_mcts=m_pi_mcts,
        mcts_kl_coef=mcts_kl_coef,
        m_critic_mask=m_critic_mask,
    )
    stats = torch.stack(
        [
            pg_loss,
            v_win_loss,
            v_mile_loss,
            v_combat_loss,
            aux_hp_loss,
            approx_kl,
            clipfrac,
            ent_c_sum,
            ent_c_cnt,
            ent_m_sum,
            ent_m_cnt,
            mcts_kl_loss,
        ]
    ).double()
    return loss, stats


def _parse_int_list(s: str) -> list[int]:
    return [int(float(x.strip())) for x in s.split(",") if x.strip()]


def _parse_float_list(s: str) -> list[float]:
    return [float(x.strip()) for x in s.split(",") if x.strip()]


def main() -> None:
    p = argparse.ArgumentParser(description="STS2 v0.114.0 E2E v3 Native T=48 PPO Trainer")
    p.add_argument(
        "--preset",
        default="v3_d256",
        choices=["tiny", "v3_d256", "v3_d384", "v3_d512", "baseline_ad256", "v2ad_priv256", "v4_tiny", "v4_135m", "v4_280m"],
    )
    # Optional explicit ablation overrides
    p.add_argument("--no-priv-critic", action="store_true")
    p.add_argument("--no-power-attach", action="store_true")
    p.add_argument("--no-aux-hp", action="store_true")
    p.add_argument("--no-boss-preview", action="store_true")
    p.add_argument("--no-pile-split", action="store_true")
    p.add_argument("--no-conseq-1ply", action="store_true")
    p.add_argument("--no-pos-equivariant", action="store_true")
    p.add_argument("--character", choices=["ironclad", "silent", "mixed", "fool", "necrobinder", "regent", "defect", "mixed_all"], default="ironclad")

    p.add_argument("--n-envs", type=int, default=512)
    p.add_argument("--rollout-steps", type=int, default=128)
    p.add_argument("--total-steps", type=int, default=6_000_000_000)
    p.add_argument("--microbatch-size", type=int, default=512)
    p.add_argument("--ppo-epochs", type=int, default=2)
    p.add_argument("--buffer-device", default="auto", choices=["auto", "gpu", "cpu"])

    # Staged / Plateau / WSD / Adaptive-FSM Batch-Doubling + LR-Halving Schedule
    p.add_argument("--schedule-mode", default="staged", choices=["staged", "plateau", "cosine", "wsd", "adaptive"])
    p.add_argument("--adaptive-start-phase", default="P0_WARMUP", choices=["P0_WARMUP", "P1_EXPLORE", "P2_CLEAN_CONSOLIDATE", "P3_POLISH_LADDER"])
    p.add_argument("--map-dag-v32", action="store_true", help="Enable Map DAG risk DP + 6-row preview features")
    p.add_argument("--allow-cross-class", action="store_true", help="Enable v4.0 cross-class relics/events (PrismaticGem, Kaleidoscope, SeaGlass, ColorfulPhilosophers, Splash)")
    p.add_argument("--hard-seed-prob", type=float, default=0.0)
    p.add_argument("--hard-seed-unlock-wr", type=float, default=0.70)
    p.add_argument("--hard-seed-retries", type=int, default=2)
    p.add_argument("--hard-seed-boundary-retries", type=int, default=6, help="v4.1 B-PPO: finite retries for promoted solvable boundary seeds (0<p<1)")
    p.add_argument("--hard-seed-cooldown-end", type=float, default=-1.0, help="v4.1 B-PPO: if >=0 under WSD, linearly anneal hard_seed_prob to this value over cooldown_steps")
    p.add_argument("--hard-seed-protect-critic", action="store_true", help="v4.1 B-PPO: mask vf_loss & aux_hp_loss strictly to fresh (was_hard_seed==0) steps so V_win stays calibrated")
    p.add_argument("--hard-seed-separate-norm", action="store_true", help="v4.1 B-PPO: normalize fresh and hard-seed advantages separately to zero-mean/unit-std")
    p.add_argument("--event-curric-prob", type=float, default=0.0, help="Stage 8 training-only targeted v0.115.0 event curriculum prob (default 0.0 = strictly authentic)")
    p.add_argument("--event-curric-cooldown-end", type=float, default=-1.0, help="If >=0 under WSD, linearly anneal event_curric_prob to this value over cooldown_steps")
    p.add_argument("--event-curric-explore-eps", type=float, default=0.0, help="Targeted epsilon-uniform exploration on deadlocked Wuppy(21)/FakeShop-Fight(120) states (annealed to 0 in cooldown)")
    p.add_argument("--init-event62-emb", action="store_true", help="Warm-init entity_emb[1280+62] (ColorfulPhilosophers) from mean of events 0..61 after --init-ckpt")
    p.add_argument("--char-rank-counts", type=str, default="", help="Optional 6 comma-separated GPU rank counts for (defect,ironclad,silent,regent,necrobinder,fool) summing to world_size, e.g. 4,6,4,4,6,8")
    p.add_argument("--batch-stages", type=str, default="32768,65536,131072")
    p.add_argument("--batch-milestones", type=str, default="0,1500000000,3500000000")
    p.add_argument("--lr-stages", type=str, default="2e-4,1e-4,5e-5,2.5e-5,1e-5")
    p.add_argument("--lr-milestones", type=str, default="0,1500000000,3000000000,4200000000,5200000000")
    p.add_argument("--min-lr", type=float, default=1e-5)
    p.add_argument("--cooldown-steps", type=int, default=0, help="Final cosine cooldown steps for --schedule-mode wsd")
    p.add_argument("--lr-warmup-updates", type=int, default=15)
    p.add_argument(
        "--critic-warmup-updates",
        type=int,
        default=0,
        help="Freeze backbone+policy for first K updates (only update critic heads) to eliminate SFT/Distill->PPO critic shock.",
    )
    p.add_argument("--plateau-patience", type=int, default=6)
    p.add_argument("--plateau-min-delta", type=float, default=0.005)
    p.add_argument("--plateau-min-steps", type=int, default=500_000_000)

    p.add_argument("--optimizer", default="muon", choices=["adamw", "muon"])
    p.add_argument("--muon-lr-mult", type=float, default=1.0)
    p.add_argument("--gamma-macro", type=float, default=1.0)
    p.add_argument("--lam-macro", type=float, default=0.98)
    p.add_argument("--lam-combat", type=float, default=0.95)
    p.add_argument("--alpha-mile-start", type=float, default=0.50)
    p.add_argument("--alpha-mile-steps", type=int, default=2_500_000_000)
    p.add_argument("--alpha-mile-min", type=float, default=0.0, help="Permanent floor for alpha_mile (e.g. 0.20 for SpireNet-style dense shaping)")
    p.add_argument("--alpha-mile-warmup-updates", type=int, default=0, help="Hold alpha_mile=0 for W updates so V_mile adapts to new rewards, then ramp to alpha_mile_min over 2*W updates")
    p.add_argument("--dense-reward-shaping", action="store_true", help="Enable SpireNet-style permanent Elite(+0.08)/Death(-0.40)/Combat-HP dense shaping in rew_mile + Pool0-2 HP bonus")
    p.add_argument("--dense-reward-unlock-wr", type=float, default=0.0, help="Min eval_wr to permanently unlock --dense-reward-shaping (0.0=immediate; e.g. 0.25 for cold-start safety)")
    p.add_argument("--prac-hp-bonus", type=float, default=-1.0, help="HP delta bonus on Pool 0-2 practice wins (-1.0 => auto 0.10 when --dense-reward-shaping else 0.0)")
    p.add_argument("--winrate-gate-target", type=float, default=0.45)
    p.add_argument("--clip-coef", type=float, default=0.20)
    p.add_argument("--vf-coef", type=float, default=0.50)
    p.add_argument("--aux-hp-coef", type=float, default=0.25)
    p.add_argument("--priv-dropout", type=float, default=0.50)
    p.add_argument("--ent-coef-combat", type=float, default=0.003)
    p.add_argument("--ent-coef-macro", type=float, default=0.015)
    p.add_argument("--ent-min-scale", type=float, default=0.25)
    p.add_argument("--macro-pg-weight", type=float, default=1.0, help="Relative PG loss weight on macro (draft/map/shop) steps (1.0=uniform, e.g. 2.5 to boost macro learning)")
    p.add_argument("--init-macro-logit-scale", type=float, default=1.0, help="One-shot scale on macro_scorer.out.{weight,bias} when loading --init-ckpt (e.g. 0.50 to softly re-open macro entropy while preserving greedy rankings)")
    p.add_argument("--init-combat-logit-scale", type=float, default=1.0, help="One-shot scale on combat_scorer.out.{weight,bias} when loading --init-ckpt (e.g. 0.75 to softly re-open combat entropy)")
    # Native Direct MCTS Rollout in Main PPO Loop (Full-Run combat piloted by MCTS; Practice stays 0-ply!)
    p.add_argument("--mcts-rollout", action="store_true", help="Enable native Direct MCTS Rollout on Full-Run combat steps inside main PPO rollout")
    p.add_argument("--mcts-rollout-combat-mode", choices=["kl", "mask_only"], default="kl", help="'kl': mask MCTS steps from PPO PG and train combat prior via KL(pi_mcts || pi_theta); 'mask_only': mask PG only")
    p.add_argument("--mcts-rollout-trigger", choices=["sel_tiered", "boss_elite", "boss", "all"], default="sel_tiered")
    p.add_argument("--mcts-rollout-p-thresh", type=float, default=0.80)
    p.add_argument("--mcts-rollout-elite-p-thresh", type=float, default=0.90)
    p.add_argument("--mcts-rollout-boss-p-cap", type=float, default=0.995)
    p.add_argument("--mcts-rollout-env-frac", type=float, default=1.0, help="Fraction of full-run envs piloted by Direct MCTS (e.g. 0.50 keeps 50% pure 0-ply on-policy full-runs)")
    p.add_argument("--mcts-rollout-unlock-wr", type=float, default=0.0, help="Min eval_wr to permanently unlock --mcts-rollout (0.0=immediate; e.g. 0.30 for from-scratch runs)")
    p.add_argument("--mcts-unlock-max-lr", type=float, default=5e-5, help="Automatic LR cap once --mcts-rollout is active (0.0=disabled; default 5e-5 prevents MCTS-KL over-sharpening)")
    p.add_argument("--mcts-unlock-min-batch", type=int, default=131072, help="Automatic global batch floor once --mcts-rollout is active (0=disabled; default 131072)")
    # 1:1 Online Dual-Stream MCTS-in-the-Loop Side Stream (0 = disabled)
    p.add_argument("--mcts-side-envs", type=int, default=0, help="Persistent per-rank SearchVecEnvV3 count for online MCTS-PPO (0=disabled, 32=recommended)")
    p.add_argument("--mcts-budget-sec", type=float, default=0.70, help="Wall-clock budget/update for online MCTS side-stream (0.70s balances 0.33s PPO rollout -> ~1:1 roll:opt)")
    p.add_argument("--mcts-worlds", type=int, default=8, help="Determinized worlds W for online MCTS side-stream")
    p.add_argument("--mcts-sims", type=int, default=8, help="Serial PUCT sims K per world for online MCTS side-stream (W8xK8=64 sims)")
    p.add_argument("--mcts-sharp-alpha", type=float, default=0.0, help="Policy sharpening alpha for pi_mcts (default 0.0 = pure PUCT visit dist; >0 causes online self-sharpening)")
    p.add_argument("--mcts-ring-cap", type=int, default=1024, help="Per-rank sliding fresh ring buffer capacity for MCTS-solved combat states")
    p.add_argument("--mcts-kl-coef", type=float, default=0.15, help="Target per-sample weight on global-B-normalized KL(pi_mcts || pi_theta) (e.g. 0.50 late-stage)")
    p.add_argument("--mcts-kl-coef-start", type=float, default=-1.0, help="Optional starting mcts_kl_coef for linear ramp (-1.0=disabled, use constant --mcts-kl-coef)")
    p.add_argument("--mcts-kl-ramp-start-steps", type=int, default=0, help="Global step to begin ramping mcts_kl_coef from --mcts-kl-coef-start to --mcts-kl-coef")
    p.add_argument("--mcts-kl-ramp-end-steps", type=int, default=0, help="Global step where mcts_kl_coef finishes ramping to --mcts-kl-coef")
    p.add_argument("--mcts-vwin-coef", type=float, default=0.0, help="Optional weight on BCE(V_win, ep_won) for MCTS side-stream episodes (default 0.0 to keep PPO Critic strictly on-policy)")
    p.add_argument("--mcts-batch-size", type=int, default=0, help="MCTS aux microbatch size (0 = auto match --microbatch-size for zero torch.compile recompile)")
    p.add_argument("--mcts-aux-per-epoch", type=int, default=1, help="Number of optimizer steps per PPO epoch applying MCTS aux gradient (1=last chunk, <=0=every chunk)")
    p.add_argument("--mcts-stop-steps", type=int, default=0, help="Global step to stop MCTS side-stream (0=never)")
    p.add_argument("--max-grad-norm", type=float, default=1.0)
    p.add_argument("--ascension", type=int, default=10)
    p.add_argument("--warmup-inject-start", type=float, default=0.15)
    p.add_argument("--warmup-steps", type=int, default=800_000_000)
    p.add_argument("--combat-practice-prob", type=float, default=0.50)
    p.add_argument("--card-ban-prob", type=float, default=0.0, help="Prob of banning --card-ban-cards on full-run resets to force Plan-B archetype exploration")
    p.add_argument("--card-ban-cards", type=str, default="", help="Comma-separated CardId names (or ';'-separated ban groups) to ban during banned runs")
    p.add_argument("--card-ban-stop-steps", type=int, default=0, help="Global step to anneal card-pool ban prob to 0 for unbiased cooldown (0=never)")
    p.add_argument("--auto-ban-prob", type=float, default=0.0, help="Per-character dynamic pick-rate auto-ban probability")
    p.add_argument("--auto-ban-k", type=int, default=8, help="Number of cards dynamically banned per auto-ban episode")
    p.add_argument("--auto-ban-thresh", type=float, default=0.45, help="Pick-rate threshold above which cards enter auto-ban pool")
    p.add_argument("--auto-ban-stop-steps", type=int, default=0, help="Global steps after which auto-ban cleanly drops to 0.0")
    p.add_argument("--auto-ban-sync-every", type=int, default=20, help="Sync pick-rate stats and refresh C++ auto-ban pool every K updates")
    p.add_argument("--lethal-assist-prob", type=float, default=0.0, help="Per-combat prob of 1-turn exact lethal assist to strengthen Critic (0.50 recommended)")
    p.add_argument("--lethal-max-expansions", type=int, default=128, help="DFS expansion budget for training lethal assist")
    p.add_argument("--ema-decay", type=float, default=0.995)
    p.add_argument("--async-rollout", action="store_true", default=True)
    p.add_argument("--no-async-rollout", dest="async_rollout", action="store_false")
    p.add_argument("--bf16", action="store_true", default=True)
    p.add_argument("--no-bf16", dest="bf16", action="store_false")
    p.add_argument("--compile", action="store_true", default=True)
    p.add_argument("--no-compile", dest="compile", action="store_false")
    p.add_argument("--cudagraph", action="store_true", default=True)
    p.add_argument("--no-cudagraph", dest="cudagraph", action="store_false")
    p.add_argument("--seed", type=int, default=701)
    p.add_argument("--save-dir", type=str, default="logs/e2e_v3_run")
    p.add_argument("--save-every-updates", type=int, default=200)
    p.add_argument("--log-every-updates", type=int, default=5)
    p.add_argument("--eval-every-updates", type=int, default=50)
    p.add_argument("--eval-episodes", type=int, default=256)
    p.add_argument("--eval-envs", type=int, default=64)
    p.add_argument("--eval-seed", type=int, default=990001)
    p.add_argument("--eval-ema", action="store_true", help="Evaluate ema_model instead of raw_model (aligns with SpireNet EMA eval)")
    p.add_argument("--init-ckpt", type=str, default="", help="Initialize model/ema/pool_wr from an existing checkpoint into a fresh save_dir (fresh optimizer/LR schedule)")
    p.add_argument("--resume", type=str, default="auto")
    p.add_argument("--smoke-test", action="store_true")
    args = p.parse_args()

    rank, world, local_rank, device = init_distributed()
    if args.smoke_test:
        args.preset = "tiny"
        args.n_envs = 32
        args.rollout_steps = 32
        args.microbatch_size = 128
        args.batch_stages = "256,512"
        args.batch_milestones = "0,1024"
        args.lr_stages = "2e-4,1e-4"
        args.lr_milestones = "0,1024"
        args.ppo_epochs = 2
        args.compile = False
        args.cudagraph = False
        args.async_rollout = False
        args.total_steps = args.n_envs * args.rollout_steps * world * 2
        args.log_every_updates = 1
        args.save_every_updates = 2
        args.eval_every_updates = 2
        args.eval_episodes = max(8, world * 4)
        args.eval_envs = 8

    torch.manual_seed(args.seed + rank * 1009)
    np.random.seed(args.seed + rank * 1009)
    if device.type == "cuda":
        torch.backends.cuda.matmul.allow_tf32 = True
        torch.backends.cudnn.allow_tf32 = True

    amp_dtype = torch.bfloat16 if (args.bf16 and device.type == "cuda") else None
    save_dir = Path(args.save_dir)
    if rank == 0:
        save_dir.mkdir(parents=True, exist_ok=True)
    if world > 1 and dist.is_initialized():
        dist.barrier()

    cfg = E2Ev3ModelConfig.from_preset(args.preset)
    if args.no_priv_critic:
        cfg.use_priv_critic = False
    if args.no_power_attach:
        cfg.use_power_attach = False
    if args.no_aux_hp:
        cfg.use_aux_hp = False
    if args.no_boss_preview:
        cfg.use_boss_preview = False
    if args.no_pile_split:
        cfg.use_pile_split = False
    if args.no_conseq_1ply:
        cfg.use_conseq_1ply = False
    if args.no_pos_equivariant:
        cfg.use_pos_equivariant = False

    eff_aux_hp_coef = float(args.aux_hp_coef) if cfg.use_aux_hp else 0.0
    emit_priv_train = bool(cfg.use_priv_critic)

    MIXED_ALL_CHARS = ("defect", "ironclad", "silent", "regent", "necrobinder", "fool")
    per_rank_6char = bool(args.character == "mixed_all" and world >= len(MIXED_ALL_CHARS))
    eval_char_slot_idx = 0
    if per_rank_6char:
        if args.char_rank_counts.strip():
            cnts = [int(x.strip()) for x in args.char_rank_counts.split(",") if x.strip()]
            if len(cnts) != len(MIXED_ALL_CHARS) or sum(cnts) != world or any(c < 1 for c in cnts):
                raise ValueError(
                    f"--char-rank-counts={args.char_rank_counts!r} must have 6 positive integers summing to world={world}"
                )
            rank_assign: list[str] = []
            for ch, c_num in zip(MIXED_ALL_CHARS, cnts):
                rank_assign.extend([ch] * c_num)
            rank_char = rank_assign[rank]
            eval_char = rank_char
            eval_char_slot_idx = sum(1 for r_i in range(rank) if rank_assign[r_i] == eval_char)
        else:
            # Exact 1/6 (16.67%) training balance for ANY world size (e.g. 32 = 5*6 + 2):
            # First (world // 6) * 6 ranks get pure per-character envs; remainder ranks run uniform mixed_all!
            n_balanced = (world // len(MIXED_ALL_CHARS)) * len(MIXED_ALL_CHARS)
            rank_char = MIXED_ALL_CHARS[rank % len(MIXED_ALL_CHARS)] if rank < n_balanced else "mixed_all"
            # For per-character parallel eval, assign remainder ranks to highest-variance chars (necrobinder/fool)
            eval_rem_chars = ("necrobinder", "fool", "ironclad", "silent", "regent", "defect")
            eval_char = (
                MIXED_ALL_CHARS[rank % len(MIXED_ALL_CHARS)]
                if rank < n_balanced
                else eval_rem_chars[(rank - n_balanced) % len(eval_rem_chars)]
            )
            eval_char_slot_idx = rank // len(MIXED_ALL_CHARS)
    else:
        rank_char = args.character
        eval_char = args.character

    use_async_rollout = bool(args.async_rollout and args.n_envs >= 64 and (args.n_envs % 2 == 0))
    if use_async_rollout:
        half_n = args.n_envs // 2
        env_0 = E2Ev3VectorEnv(
            n_envs=half_n,
            seed=args.seed + rank * 100003,
            ascension=args.ascension,
            auto_reset=True,
            emit_priv=emit_priv_train,
            pin_memory=(device.type == "cuda"),
            character=rank_char,
        )
        env_1 = E2Ev3VectorEnv(
            n_envs=half_n,
            seed=args.seed + rank * 100003 + 50021,
            ascension=args.ascension,
            auto_reset=True,
            emit_priv=emit_priv_train,
            pin_memory=(device.type == "cuda"),
            lib=env_0.lib,
            character=rank_char,
        )
        env_halves = [env_0, env_1]
        env_slices = [(0, half_n), (half_n, args.n_envs)]
        env = env_0
        step_pool: ThreadPoolExecutor | None = ThreadPoolExecutor(max_workers=1)
    else:
        env = E2Ev3VectorEnv(
            n_envs=args.n_envs,
            seed=args.seed + rank * 100003,
            ascension=args.ascension,
            auto_reset=True,
            emit_priv=emit_priv_train,
            pin_memory=(device.type == "cuda"),
            character=rank_char,
        )
        env_halves = [env]
        env_slices = [(0, args.n_envs)]
        step_pool = None

    # Eval env ALWAYS has emit_priv=False for 100% strict No-S/L!
    eval_env: E2Ev3VectorEnv | None = None
    if args.eval_every_updates > 0:
        eval_env = E2Ev3VectorEnv(
            n_envs=max(1, args.eval_envs),
            seed=args.eval_seed + rank * 100003,
            ascension=args.ascension,
            auto_reset=True,
            emit_priv=False,
            pin_memory=(device.type == "cuda"),
            lib=env.lib,
            character=eval_char,
        )
        eval_env.set_curriculum(0.0, 0.0, args.ascension)
        if args.map_dag_v32:
            eval_env.set_map_dag_v32(True)
        if args.allow_cross_class:
            eval_env.set_allow_cross_class(True)
    for eh in env_halves:
        if args.map_dag_v32:
            eh.set_map_dag_v32(True)
        if args.allow_cross_class:
            eh.set_allow_cross_class(True)

    # Sync schema dims from C++ library
    cfg.global_f = env.global_f
    cfg.global_tokens = env.global_tokens
    cfg.pooled_slots = env.pooled_slots
    cfg.max_active = env.max_active
    cfg.token_f = env.token_f
    cfg.relic_bits = env.relic_bits
    cfg.max_deck_bag = env.max_deck_bag
    cfg.max_relic_bag = env.max_relic_bag
    cfg.max_powers = env.max_powers
    cfg.max_enemies = env.max_enemies
    cfg.power_vocab = env.power_vocab
    cfg.max_cands = env.max_cands
    cfg.cand_f = env.cand_f
    cfg.entity_vocab = env.entity_vocab
    cfg.token_type_vocab = env.token_type_vocab
    cfg.cand_sem_vocab = env.cand_sem_vocab
    cfg.priv_global_f = env.priv_global_f
    cfg.priv_max_tokens = env.priv_max_tokens
    cfg.priv_tok_f = env.priv_tok_f

    model = E2Ev3EntityTransformer(cfg).to(device)
    ema_model = copy.deepcopy(model).to(device).eval()
    for param in ema_model.parameters():
        param.requires_grad_(False)

    mile_support = model.mile_support
    combat_support = model.combat_support

    batch_stages = _parse_int_list(args.batch_stages)
    batch_milestones = _parse_int_list(args.batch_milestones)
    lr_stages = _parse_float_list(args.lr_stages)
    lr_milestones = _parse_int_list(args.lr_milestones)
    if args.schedule_mode == "adaptive":
        dwell_s = max(10_000_000, int(args.plateau_min_steps))
        p_cfg = PhaseConfig(
            patience=args.plateau_patience,
            min_delta_wr=args.plateau_min_delta,
            min_dwell_steps=dwell_s,
            consolidate_min_dwell_steps=int(dwell_s * 1.25),
            polish_min_dwell_steps=dwell_s,
            batch_stages=tuple(batch_stages),
            explore_lrs=tuple(lr_stages),
            lr_warmup_updates=args.lr_warmup_updates,
            hard_seed_prob=args.hard_seed_prob if args.hard_seed_prob > 0.0 else 0.30,
            hard_seed_unlock_wr=args.hard_seed_unlock_wr,
            ent_c_init=args.ent_coef_combat,
            ent_m_init=args.ent_coef_macro,
        )
        scheduler: Any = AdaptivePhaseScheduler(p_cfg, start_phase=args.adaptive_start_phase)
    else:
        scheduler = StagedPlateauScheduler(
            mode=args.schedule_mode,
            batch_stages=batch_stages,
            batch_milestones=batch_milestones,
            lr_stages=lr_stages,
            lr_milestones=lr_milestones,
            total_steps=args.total_steps,
            lr_warmup_updates=args.lr_warmup_updates,
            min_lr=args.min_lr,
            plateau_patience=args.plateau_patience,
            plateau_min_delta=args.plateau_min_delta,
            plateau_min_steps=args.plateau_min_steps,
            cooldown_steps=args.cooldown_steps,
        )

    resume_path = resolve_resume_path(args.resume, save_dir)
    ckpt: dict[str, Any] | None = None
    start_update = 0
    global_steps = 0
    ema_steps = 0
    best_eval_wr = -1.0
    last_eval_wr = 0.0
    dense_unlock_upd = (
        0 if (args.dense_reward_shaping and args.dense_reward_unlock_wr <= 0.0) else -1
    )
    mcts_rollout_unlocked = bool(args.mcts_rollout and args.mcts_rollout_unlock_wr <= 0.0)
    pool_wr = np.zeros(4, dtype=np.float64)
    if resume_path is not None:
        ckpt = torch.load(resume_path, map_location=device, weights_only=False)
        ckpt_char = ckpt.get("character")
        if ckpt_char is None and isinstance(ckpt.get("args"), dict):
            ckpt_char = ckpt["args"].get("character")
        if ckpt_char is not None and str(ckpt_char) != args.character:
            raise ValueError(
                f"Character mismatch on resume: checkpoint {resume_path} has character={ckpt_char!r}, "
                f"but --character={args.character!r} was requested."
            )
        if ckpt_char is None and args.character != "ironclad" and rank == 0:
            print(
                f"[WARN] Resumed checkpoint {resume_path} has no 'character' tag; proceeding with --character={args.character!r}.",
                flush=True,
            )
        model.load_state_dict(strip_state_dict_prefix(ckpt["model"]))
        ema_model.load_state_dict(strip_state_dict_prefix(ckpt.get("ema_model", ckpt["model"])))
        start_update = int(ckpt.get("update", 0))
        global_steps = int(ckpt.get("global_steps", 0))
        ema_steps = int(ckpt.get("ema_steps", start_update * 64))
        best_eval_wr = float(ckpt.get("best_eval_wr", -1.0))
        last_eval_wr = max(0.0, float(ckpt.get("last_eval_wr", best_eval_wr)))
        if args.dense_reward_shaping and "dense_unlock_upd" in ckpt:
            dense_unlock_upd = int(ckpt["dense_unlock_upd"])
        if args.mcts_rollout and "mcts_rollout_unlocked" in ckpt:
            mcts_rollout_unlocked = bool(ckpt["mcts_rollout_unlocked"])
        if "pool_wr" in ckpt:
            pool_wr = np.asarray(ckpt["pool_wr"], dtype=np.float64)
        if "scheduler" in ckpt:
            scheduler.load_state_dict(ckpt["scheduler"])
    elif args.init_ckpt:
        init_path = Path(args.init_ckpt)
        if not init_path.is_file():
            raise FileNotFoundError(f"--init-ckpt not found: {init_path}")
        ckpt = torch.load(init_path, map_location=device, weights_only=False)
        ckpt_char = ckpt.get("character")
        if ckpt_char is None and isinstance(ckpt.get("args"), dict):
            ckpt_char = ckpt["args"].get("character")
        if ckpt_char is not None and str(ckpt_char) not in (args.character, "mixed_all"):
            raise ValueError(
                f"Character mismatch on --init-ckpt: checkpoint {init_path} has character={ckpt_char!r}, "
                f"but --character={args.character!r} was requested."
            )
        if ckpt_char is None and args.character != "ironclad" and rank == 0:
            print(
                f"[WARN] --init-ckpt {init_path} has no 'character' tag; proceeding with --character={args.character!r}.",
                flush=True,
            )
        init_sd = strip_state_dict_prefix(ckpt.get("ema_model", ckpt["model"]))
        model.load_state_dict(init_sd)
        ema_model.load_state_dict(init_sd)
        if args.init_event62_emb:
            with torch.no_grad():
                ev_mean = model.entity_emb.weight[1280:1342].mean(dim=0)
                old_norm = float(model.entity_emb.weight[1342].norm().item())
                model.entity_emb.weight[1342].copy_(ev_mean)
                ema_model.entity_emb.weight[1342].copy_(ev_mean)
                if rank == 0:
                    print(
                        f"[Init-Ckpt] Warm-initialized entity_emb[1342] (ColorfulPhilosophers id=62) "
                        f"from mean(1280..1341): norm {old_norm:.4f} -> {float(ev_mean.norm().item()):.4f}",
                        flush=True,
                    )
        if args.init_macro_logit_scale != 1.0:
            s_m = float(args.init_macro_logit_scale)
            with torch.no_grad():
                m_out = model.macro_scorer.out if model.macro_scorer is not None else model.cand_macro_out
                em_out = ema_model.macro_scorer.out if ema_model.macro_scorer is not None else ema_model.cand_macro_out
                assert m_out is not None and em_out is not None
                m_out.weight.mul_(s_m)
                m_out.bias.mul_(s_m)
                em_out.weight.mul_(s_m)
                em_out.bias.mul_(s_m)
        if args.init_combat_logit_scale != 1.0:
            s_c = float(args.init_combat_logit_scale)
            with torch.no_grad():
                c_out = model.combat_scorer.out if model.combat_scorer is not None else model.cand_combat_out
                ec_out = ema_model.combat_scorer.out if ema_model.combat_scorer is not None else ema_model.cand_combat_out
                assert c_out is not None and ec_out is not None
                c_out.weight.mul_(s_c)
                c_out.bias.mul_(s_c)
                ec_out.weight.mul_(s_c)
                ec_out.bias.mul_(s_c)
        ema_steps = max(5000, int(ckpt.get("ema_steps", 5000)))
        if "pool_wr" in ckpt:
            pool_wr = np.asarray(ckpt["pool_wr"], dtype=np.float64)
        if rank == 0:
            scale_str = ""
            if args.init_macro_logit_scale != 1.0 or args.init_combat_logit_scale != 1.0:
                scale_str = f" logit_scale=(macro={args.init_macro_logit_scale:.2f}, combat={args.init_combat_logit_scale:.2f})"
            print(
                f"[Init-Ckpt] Loaded weights+EMA+pool_wr from {init_path} "
                f"(src upd={ckpt.get('update', '?')}, pool_wr={[round(float(x)*100,1) for x in pool_wr]}){scale_str}",
                flush=True,
            )

    orig_model = model
    ppo_loss_fn = (
        torch.compile(_ppo_v3_loss_with_stats)
        if (args.compile and device.type == "cuda")
        else _ppo_v3_loss_with_stats
    )
    if args.compile and device.type == "cuda":
        torch._dynamo.config.optimize_ddp = False
        model = torch.compile(model)
        ema_eval_model: nn.Module = torch.compile(ema_model)
    else:
        ema_eval_model = ema_model
    if world > 1 and device.type == "cuda":
        ddp_model: nn.Module = DDP(
            model,
            device_ids=[local_rank],
            gradient_as_bucket_view=True,
            broadcast_buffers=False,
            bucket_cap_mb=20,
        )
        if amp_dtype == torch.bfloat16:
            from torch.distributed.algorithms.ddp_comm_hooks import default_hooks as ddp_comm_hooks
            ddp_model.register_comm_hook(state=None, hook=ddp_comm_hooks.bf16_compress_hook)
    elif world > 1 and device.type == "cpu":
        ddp_model = DDP(model)
    else:
        ddp_model = model
    if world > 1 and resume_path is None and not args.init_ckpt:
        # Sync ema_model from DDP-broadcast rank-0 weights so all ranks share identical EMA state
        ema_model.load_state_dict(orig_model.state_dict())

    init_lr = lr_stages[0]
    if args.optimizer == "muon":
        muon_params, adamw_params = split_muon_adamw_params(ddp_model)
        optimizer: torch.optim.Optimizer = HybridMuonAdamW(
            muon_params=muon_params,
            adamw_params=adamw_params,
            lr=init_lr,
            muon_lr_mult=args.muon_lr_mult,
            muon_momentum=0.95,
            muon_nesterov=True,
            muon_ns_steps=5,
            weight_decay=1e-4,
            adam_eps=1e-5,
            use_fused_adamw=(device.type == "cuda"),
            compile_ns=(args.compile and device.type == "cuda"),
        )
    else:
        adamw_kwargs: dict[str, Any] = {"lr": init_lr, "eps": 1e-5, "weight_decay": 1e-4}
        if device.type == "cuda":
            adamw_kwargs["fused"] = True
        optimizer = torch.optim.AdamW(ddp_model.parameters(), **adamw_kwargs)

    if resume_path is not None and ckpt is not None and "optimizer" in ckpt:
        optimizer.load_state_dict(ckpt["optimizer"])
        if isinstance(optimizer, HybridMuonAdamW):
            optimizer.move_state_to(device)
        else:
            for state in optimizer.state.values():
                for k, v in state.items():
                    if isinstance(v, torch.Tensor):
                        state[k] = v.to(device)

    n_params = sum(param.numel() for param in model.parameters())
    T = args.rollout_steps
    N = args.n_envs
    B_flat = T * N
    steps_per_update_global = B_flat * world
    total_updates = max(1, args.total_steps // steps_per_update_global)

    # Compact GPU-resident v3 rollout buffer (~420 MB/rank in BF16 at B_flat=65,536!)
    feat_bytes = 2 if (amp_dtype == torch.bfloat16) else 4
    est_gpu_buf_bytes = B_flat * (
        env.global_f * feat_bytes
        + env.relic_bits
        + env.max_active * (3 + env.token_f * feat_bytes)
        + env.max_deck_bag * (2 + 3 + 2)
        + env.max_relic_bag * 2
        + env.max_powers * 4
        + env.max_enemies * (1 + env.max_powers * 4)
        + env.max_cands * (4 + env.cand_f * feat_bytes)
        + (env.priv_global_f * feat_bytes + env.priv_max_tokens * (3 + env.priv_tok_f * feat_bytes) if emit_priv_train else 0)
        + 48
    )
    use_gpu_buf = (
        device.type == "cuda"
        and (args.buffer_device == "gpu" or (args.buffer_device == "auto" and est_gpu_buf_bytes < 2 * 1024**3))
    )
    buf_dev = device if use_gpu_buf else torch.device("cpu")
    feat_dtype = torch.bfloat16 if (use_gpu_buf and amp_dtype == torch.bfloat16) else torch.float32
    pin_buf = (not use_gpu_buf) and (device.type == "cuda")
    n_halves = len(env_halves)
    half_n = int(env_halves[0].n_envs)
    use_gpu_fast = bool(use_gpu_buf and device.type == "cuda" and HAS_TRITON)
    use_cudagraph = bool(use_gpu_fast and args.cudagraph)

    ban_card_groups: list[list[int]] = []
    if args.card_ban_cards.strip():
        from sts2.generated_ids import CARD_NAME_TO_ID
        for raw_grp in args.card_ban_cards.split(";"):
            grp_ids: list[int] = []
            for raw_nm in raw_grp.split(","):
                nm = raw_nm.strip().upper()
                if not nm:
                    continue
                if nm not in CARD_NAME_TO_ID:
                    raise ValueError(f"Unknown card name in --card-ban-cards: {nm!r}")
                grp_ids.append(int(CARD_NAME_TO_ID[nm]))
            if len(grp_ids) > 16:
                raise ValueError(f"Each ban group in --card-ban-cards supports at most 16 cards, got {len(grp_ids)}")
            if grp_ids:
                ban_card_groups.append(grp_ids)
        if len(ban_card_groups) > 8:
            raise ValueError(f"--card-ban-cards supports at most 8 groups, got {len(ban_card_groups)}")

    init_w_frac = max(0.0, 1.0 - global_steps / max(1, args.warmup_steps))
    init_cbp = (
        0.0
        if (args.card_ban_stop_steps > 0 and global_steps >= args.card_ban_stop_steps)
        else float(args.card_ban_prob)
    )
    for h_i, eh in enumerate(env_halves):
        eh.set_curriculum(args.warmup_inject_start * init_w_frac, args.combat_practice_prob, args.ascension)
        if args.card_ban_prob > 0.0 and ban_card_groups:
            eh.set_card_ban_groups(init_cbp, ban_card_groups)
        if args.event_curric_prob > 0.0:
            eh.set_event_curric(args.event_curric_prob)
        if start_update > 0 or (init_cbp > 0.0 and ban_card_groups) or args.event_curric_prob > 0.0:
            eh.reset_all(seed=args.seed + rank * 100003 + h_i * 50021 + start_update * 7919)
        if args.lethal_assist_prob > 0.0:
            eh.set_lethal(args.lethal_assist_prob, args.lethal_max_expansions)
        if args.dense_reward_shaping and dense_unlock_upd >= 0:
            eh.set_dense_reward(True)

    if rank == 0:
        cfg_dump = {
            "version": "e2e_v3",
            "args": vars(args),
            "model_cfg": cfg.__dict__,
            "n_params": n_params,
            "world_size": world,
            "steps_per_update_global": steps_per_update_global,
            "buffer_device_actual": str(buf_dev),
            "buffer_mb_per_rank": round(est_gpu_buf_bytes / (1024**2), 1),
            "async_rollout_actual": use_async_rollout,
            "cudagraph_actual": use_cudagraph,
            "total_updates": total_updates,
            "resumed_from": str(resume_path) if resume_path else "",
            "start_update": start_update,
            "start_global_steps": global_steps,
        }
        (save_dir / "config.json").write_text(json.dumps(cfg_dump, indent=2, sort_keys=True), encoding="utf-8")
        flags_str = (
            f"char={args.character} priv={int(cfg.use_priv_critic)} pwr={int(cfg.use_power_attach)} auxHP={eff_aux_hp_coef:.2f} "
            f"boss={int(cfg.use_boss_preview)} split={int(cfg.use_pile_split)} 1ply={int(cfg.use_conseq_1ply)} "
            f"equiv={int(cfg.use_pos_equivariant)} lethal={args.lethal_assist_prob:.2f}({args.lethal_max_expansions})"
        )
        print(
            f"[STS2 E2E v3 PPO] preset={args.preset} d={cfg.d_model}x{cfg.n_layers}({cfg.n_heads}h) params={n_params:,} "
            f"world={world} device={device} rollout={steps_per_update_global:,} micro={args.microbatch_size} "
            f"sched={args.schedule_mode}({args.batch_stages} / {args.lr_stages}) "
            f"buf={buf_dev}({est_gpu_buf_bytes/(1024**2):.0f}MB) cg={int(use_cudagraph)} opt={args.optimizer} "
            f"flags=[{flags_str}]"
            + (f" | RESUMED upd={start_update} steps={global_steps:,} best_wr={best_eval_wr*100:.2f}%" if resume_path else ""),
            flush=True,
        )

    def alloc_buf(shape: tuple[int, ...], dtype: torch.dtype) -> torch.Tensor:
        t_buf = torch.zeros(shape, dtype=dtype, device=buf_dev)
        return t_buf.pin_memory() if pin_buf else t_buf

    # Compressed v3 Rollout Buffers:
    #   - Fast GPU path uses (n_halves, T, half_n, ...) so each half's (T, half_n, ...) is 100% contiguous
    #     for zero-copy CUDA Graph `index_copy_` writes and unit-stride Triton GPU GAE.
    #   - Fallback CPU/non-Triton path uses (T, N, ...).
    lead_shape = (n_halves, T, half_n) if use_gpu_fast else (T, N)
    b_globals = alloc_buf((*lead_shape, env.global_f), feat_dtype)
    b_relics = alloc_buf((*lead_shape, env.relic_bits), torch.uint8)
    b_at = alloc_buf((*lead_shape, env.max_active), torch.uint8)
    b_ae = alloc_buf((*lead_shape, env.max_active), torch.int16)
    b_af = alloc_buf((*lead_shape, env.max_active, env.token_f), feat_dtype)
    b_de = alloc_buf((*lead_shape, env.max_deck_bag), torch.int16)
    b_dc = alloc_buf((*lead_shape, env.max_deck_bag, 3), torch.uint8)
    b_dm = alloc_buf((*lead_shape, env.max_deck_bag, 2), torch.uint8)
    b_re = alloc_buf((*lead_shape, env.max_relic_bag), torch.int16)
    b_ppi = alloc_buf((*lead_shape, env.max_powers), torch.int16)
    b_ppa = alloc_buf((*lead_shape, env.max_powers), torch.int16)
    b_ept = alloc_buf((*lead_shape, env.max_enemies), torch.uint8)
    b_epi = alloc_buf((*lead_shape, env.max_enemies, env.max_powers), torch.int16)
    b_epa = alloc_buf((*lead_shape, env.max_enemies, env.max_powers), torch.int16)
    b_cmask = alloc_buf((*lead_shape, env.max_cands), torch.uint8)
    b_csrc = alloc_buf((*lead_shape, env.max_cands), torch.uint8)
    b_cdst = alloc_buf((*lead_shape, env.max_cands), torch.uint8)
    b_csem = alloc_buf((*lead_shape, env.max_cands), torch.uint8)
    b_cfeats = alloc_buf((*lead_shape, env.max_cands, env.cand_f), feat_dtype)
    b_is_macro = alloc_buf(lead_shape, torch.uint8)
    b_actions = alloc_buf(lead_shape, torch.int32)
    b_logp = alloc_buf(lead_shape, torch.float32)
    if args.mcts_rollout:
        b_mcts_ovr: torch.Tensor | None = alloc_buf(lead_shape, torch.uint8)
        b_pi_mcts: torch.Tensor | None = alloc_buf((*lead_shape, env.max_cands), feat_dtype)
    else:
        b_mcts_ovr = None
        b_pi_mcts = None

    if emit_priv_train:
        b_pg = alloc_buf((*lead_shape, env.priv_global_f), feat_dtype)
        b_ptt = alloc_buf((*lead_shape, env.priv_max_tokens), torch.uint8)
        b_pte = alloc_buf((*lead_shape, env.priv_max_tokens), torch.int16)
        b_ptf = alloc_buf((*lead_shape, env.priv_max_tokens, env.priv_tok_f), feat_dtype)
    else:
        b_pg = b_ptt = b_pte = b_ptf = None

    b_vwin_gpu = torch.zeros(lead_shape, dtype=torch.float32, device=device) if use_gpu_buf else None
    b_vmile_gpu = torch.zeros(lead_shape, dtype=torch.float32, device=device) if use_gpu_buf else None
    b_vcombat_gpu = torch.zeros(lead_shape, dtype=torch.float32, device=device) if use_gpu_buf else None

    if not use_gpu_fast:
        b_is_macro_cpu = torch.zeros((T, N), dtype=torch.uint8)
        b_was_prac_cpu = torch.zeros((T, N), dtype=torch.uint8)
        b_dones_cpu = torch.zeros((T, N), dtype=torch.uint8)
        b_cend_cpu = torch.zeros((T, N), dtype=torch.uint8)
        b_cend_hp_cpu = torch.full((T, N), -1.0, dtype=torch.float32)
        b_rew_win_cpu = torch.zeros((T, N), dtype=torch.float32)
        b_rew_mile_cpu = torch.zeros((T, N), dtype=torch.float32)
        b_rew_combat_cpu = torch.zeros((T, N), dtype=torch.float32)
        b_vwin_cpu = torch.zeros((T, N), dtype=torch.float32)
        b_vmile_cpu = torch.zeros((T, N), dtype=torch.float32)
        b_vcombat_cpu = torch.zeros((T, N), dtype=torch.float32)
        b_lethal_ovr_cpu = torch.zeros((T, N), dtype=torch.uint8)
        b_lethal_fnd_cpu = torch.zeros((T, N), dtype=torch.uint8)
        b_was_hard_cpu = torch.zeros((T, N), dtype=torch.uint8)
        b_was_evc_cpu = torch.zeros((T, N), dtype=torch.uint8)
    else:
        b_is_macro_cpu = b_was_prac_cpu = b_dones_cpu = b_cend_cpu = b_cend_hp_cpu = None  # type: ignore[assignment]
        b_rew_win_cpu = b_rew_mile_cpu = b_rew_combat_cpu = None  # type: ignore[assignment]
        b_vwin_cpu = b_vmile_cpu = b_vcombat_cpu = None  # type: ignore[assignment]
        b_lethal_ovr_cpu = b_lethal_fnd_cpu = b_was_hard_cpu = b_was_evc_cpu = None  # type: ignore[assignment]

    acts_cpu_h = [eh.actions_buf for eh in env_halves]
    ones_priv_h = [torch.ones((s1 - s0,), dtype=torch.float32, device=device) for (s0, s1) in env_slices]
    ent_c_t = torch.zeros((), dtype=torch.float32, device=device)
    ent_m_t = torch.zeros((), dtype=torch.float32, device=device)
    inv_accum_t = torch.ones((), dtype=torch.float32, device=device)
    mcts_kl_coef_t = torch.zeros((), dtype=torch.float32, device=device)
    ev_explore_eps_t = (
        torch.full((), float(args.event_curric_explore_eps), dtype=torch.float32, device=device)
        if args.event_curric_explore_eps > 0.0
        else None
    )

    # Coalesced single-DMA H2D observation slabs + CUDA-Graph Rollout / Bootstrap / Triton GAE Engine
    gpu_slabs_h = [eh.alloc_gpu_obs_slab(device) for eh in env_halves] if device.type == "cuda" else None
    d2h_events = [torch.cuda.Event() for _ in range(n_halves)] if device.type == "cuda" else None

    rollout_engine: CUDAGraphRolloutEngine | None = None
    pc_collector: PostCombatSlabCollector | None = None
    if use_gpu_fast:
        assert gpu_slabs_h is not None and b_vwin_gpu is not None and b_vmile_gpu is not None and b_vcombat_gpu is not None
        # Coalesced step-info slabs (64B-aligned pinned CPU -> 1-DMA GPU -> zero-copy typed views!)
        info_slab_i64 = env.info_slab_bytes // 8
        b_info_slabs_cpu_stor = torch.zeros((n_halves, T, info_slab_i64), dtype=torch.int64).pin_memory()
        b_info_slabs_cpu = b_info_slabs_cpu_stor.view(torch.uint8)
        b_info_slabs_np = b_info_slabs_cpu.numpy()
        info_views_cpu = env.view_info_slab_batch(b_info_slabs_cpu)
        info_np_dones = info_views_cpu["dones"].numpy()
        info_np_was_prac = info_views_cpu["was_practice"].numpy()
        info_np_wons = info_views_cpu["wons"].numpy()
        info_np_prac_pool = info_views_cpu["prac_pool_id"].numpy()
        info_np_ep_floor = info_views_cpu["ep_floor"].numpy()
        info_np_ep_act = info_views_cpu["ep_act"].numpy()
        info_np_lethal_ovr = info_views_cpu["lethal_overridden"].numpy()
        info_np_lethal_fnd = info_views_cpu["lethal_found"].numpy()
        info_np_was_hard = info_views_cpu["was_hard_seed"].numpy()
        info_np_was_evc = info_views_cpu["was_event_curric"].numpy()

        b_info_slabs_gpu_stor = torch.empty((n_halves, T, info_slab_i64), dtype=torch.int64, device=device)
        b_info_slabs_gpu = b_info_slabs_gpu_stor.view(torch.uint8)
        info_views_gpu = env.view_info_slab_batch(b_info_slabs_gpu)

        b_rew_combat_gpu = torch.zeros((n_halves, T, half_n), dtype=torch.float32, device=device)
        b_rshaped_gpu = torch.empty((n_halves, T, half_n), dtype=torch.float32, device=device)
        b_blends_gpu = torch.empty((n_halves, T, half_n), dtype=torch.float32, device=device)
        b_adv_gpu = torch.empty((B_flat,), dtype=torch.float32, device=device)
        boot_vwin_gpu = torch.zeros((n_halves, half_n), dtype=torch.float32, device=device)
        boot_vmile_gpu = torch.zeros((n_halves, half_n), dtype=torch.float32, device=device)
        boot_vcombat_gpu = torch.zeros((n_halves, half_n), dtype=torch.float32, device=device)
        pool_blends_gpu = torch.zeros((4,), dtype=torch.float32, device=device)
        pool_blends_cpu_pin = torch.zeros((4,), dtype=torch.float32).pin_memory()
        pool_blends_cpu_np = pool_blends_cpu_pin.numpy()
        p_ep_cat_cpu_pin = torch.zeros((8,), dtype=torch.float64).pin_memory()
        p_ep_cat_cpu_np = p_ep_cat_cpu_pin.numpy()
        reduce_stats_gpu = torch.zeros((14,), dtype=torch.float64, device=device)
        pc_idx_gpu = torch.empty((1024,), dtype=torch.int64, device=device)

        gae_block_n = 128 if half_n <= 128 else 256
        gae_n_nblocks = (half_n + gae_block_n - 1) // gae_block_n
        gae_out_gpu: dict[str, torch.Tensor] = {
            "adv_win": torch.empty((n_halves, T, half_n), dtype=torch.float32, device=device),
            "adv_mile": torch.empty((n_halves, T, half_n), dtype=torch.float32, device=device),
            "adv_prac": torch.empty((n_halves, T, half_n), dtype=torch.float32, device=device),
            "ret_win": torch.empty((n_halves, T, half_n), dtype=torch.float32, device=device),
            "ret_mile": torch.empty((n_halves, T, half_n), dtype=torch.float32, device=device),
            "ret_combat": torch.empty((n_halves, T, half_n), dtype=torch.float32, device=device),
            "hp_tgt": torch.empty((n_halves, T, half_n), dtype=torch.float32, device=device),
            "hp_mask": torch.empty((n_halves, T, half_n), dtype=torch.float32, device=device),
            "is_prac": torch.empty((n_halves, T, half_n), dtype=torch.uint8, device=device),
            "raw_adv_full": torch.empty((n_halves, T, half_n), dtype=torch.float32, device=device),
            "block_stats": torch.empty((n_halves * gae_n_nblocks, 6), dtype=torch.float64, device=device),
        }

        ema_chunk_sz = 256
        pc_collector = PostCombatSlabCollector(env, chunk_sz=ema_chunk_sz, pin_memory=True, init_chunks=2)
        rollout_engine = CUDAGraphRolloutEngine(
            orig_model=orig_model,
            ema_model=ema_model,
            mile_support=mile_support,
            combat_support=combat_support,
            env_halves=env_halves,
            gpu_slabs_h=gpu_slabs_h,
            acts_cpu_h=acts_cpu_h,
            ones_priv_h=ones_priv_h,
            bufs={
                "globals": b_globals, "relics": b_relics, "at": b_at, "ae": b_ae, "af": b_af,
                "de": b_de, "dc": b_dc, "dm": b_dm, "re": b_re,
                "ppi": b_ppi, "ppa": b_ppa, "ept": b_ept, "epi": b_epi, "epa": b_epa,
                "cmask": b_cmask, "csrc": b_csrc, "cdst": b_cdst, "csem": b_csem, "cfeats": b_cfeats,
                "is_macro": b_is_macro, "pg": b_pg, "ptt": b_ptt, "pte": b_pte, "ptf": b_ptf,
                "actions": b_actions, "logp": b_logp,
                "vwin": b_vwin_gpu, "vmile": b_vmile_gpu, "vcombat": b_vcombat_gpu,
            },
            boot_vwin_gpu=boot_vwin_gpu,
            boot_vmile_gpu=boot_vmile_gpu,
            boot_vcombat_gpu=boot_vcombat_gpu,
            emit_priv_train=emit_priv_train,
            feat_dtype=feat_dtype,
            amp_dtype=amp_dtype,
            use_compile=args.compile,
            use_cudagraph=use_cudagraph,
            use_async_h2d_stream=use_async_rollout,
            ema_chunk_sz=ema_chunk_sz,
            device=device,
            capture_mcts_root=args.mcts_rollout,
            ev_explore_eps_t=ev_explore_eps_t,
        )

    # Pre-allocated contiguous epoch-shuffle buffers on GPU (eliminates 3,584 scattered gathers/update!)
    use_preshuffle = bool(use_gpu_buf and est_gpu_buf_bytes < 2 * 1024**3)
    if use_preshuffle:
        s_g = torch.empty((B_flat, env.global_f), dtype=feat_dtype, device=buf_dev)
        s_rl = torch.empty((B_flat, env.relic_bits), dtype=torch.uint8, device=buf_dev)
        s_at = torch.empty((B_flat, env.max_active), dtype=torch.uint8, device=buf_dev)
        s_ae = torch.empty((B_flat, env.max_active), dtype=torch.int16, device=buf_dev)
        s_af = torch.empty((B_flat, env.max_active, env.token_f), dtype=feat_dtype, device=buf_dev)
        s_de = torch.empty((B_flat, env.max_deck_bag), dtype=torch.int16, device=buf_dev)
        s_dc = torch.empty((B_flat, env.max_deck_bag, 3), dtype=torch.uint8, device=buf_dev)
        s_dm = torch.empty((B_flat, env.max_deck_bag, 2), dtype=torch.uint8, device=buf_dev)
        s_re = torch.empty((B_flat, env.max_relic_bag), dtype=torch.int16, device=buf_dev)
        s_ppi = torch.empty((B_flat, env.max_powers), dtype=torch.int16, device=buf_dev)
        s_ppa = torch.empty((B_flat, env.max_powers), dtype=torch.int16, device=buf_dev)
        s_ept = torch.empty((B_flat, env.max_enemies), dtype=torch.uint8, device=buf_dev)
        s_epi = torch.empty((B_flat, env.max_enemies, env.max_powers), dtype=torch.int16, device=buf_dev)
        s_epa = torch.empty((B_flat, env.max_enemies, env.max_powers), dtype=torch.int16, device=buf_dev)
        s_cm = torch.empty((B_flat, env.max_cands), dtype=torch.uint8, device=buf_dev)
        s_cs = torch.empty((B_flat, env.max_cands), dtype=torch.uint8, device=buf_dev)
        s_cd = torch.empty((B_flat, env.max_cands), dtype=torch.uint8, device=buf_dev)
        s_csem = torch.empty((B_flat, env.max_cands), dtype=torch.uint8, device=buf_dev)
        s_cf = torch.empty((B_flat, env.max_cands, env.cand_f), dtype=feat_dtype, device=buf_dev)
        s_mc = torch.empty((B_flat,), dtype=torch.uint8, device=buf_dev)
        s_ac = torch.empty((B_flat,), dtype=torch.int32, device=buf_dev)
        s_lp = torch.empty((B_flat,), dtype=torch.float32, device=buf_dev)
        s_adv = torch.empty((B_flat,), dtype=torch.float32, device=buf_dev)
        s_ret_w = torch.empty((B_flat,), dtype=torch.float32, device=buf_dev)
        s_ret_m = torch.empty((B_flat,), dtype=torch.float32, device=buf_dev)
        s_ret_c = torch.empty((B_flat,), dtype=torch.float32, device=buf_dev)
        s_hp_t = torch.empty((B_flat,), dtype=torch.float32, device=buf_dev)
        s_hp_m = torch.empty((B_flat,), dtype=torch.float32, device=buf_dev)
        s_is_prac = torch.empty((B_flat,), dtype=torch.uint8, device=buf_dev)
        s_lethal_ovr = torch.empty((B_flat,), dtype=torch.uint8, device=buf_dev)
        s_critic_mask = torch.empty((B_flat,), dtype=torch.uint8, device=buf_dev)
        if emit_priv_train:
            s_pg = torch.empty((B_flat, env.priv_global_f), dtype=feat_dtype, device=buf_dev)
            s_ptt = torch.empty((B_flat, env.priv_max_tokens), dtype=torch.uint8, device=buf_dev)
            s_pte = torch.empty((B_flat, env.priv_max_tokens), dtype=torch.int16, device=buf_dev)
            s_ptf = torch.empty((B_flat, env.priv_max_tokens, env.priv_tok_f), dtype=feat_dtype, device=buf_dev)
        else:
            s_pg = s_ptt = s_pte = s_ptf = None
        s_ac_long = torch.empty((B_flat,), dtype=torch.long, device=buf_dev)
        s_mc_f = torch.empty((B_flat,), dtype=torch.float32, device=buf_dev)
        s_is_prac_f = torch.empty((B_flat,), dtype=torch.float32, device=buf_dev)
        s_lethal_ovr_f = torch.empty((B_flat,), dtype=torch.float32, device=buf_dev)
        s_critic_mask_f = torch.empty((B_flat,), dtype=torch.float32, device=buf_dev)
        if args.mcts_rollout:
            s_mcts_ovr: torch.Tensor | None = torch.empty((B_flat,), dtype=torch.uint8, device=buf_dev)
            s_mcts_ovr_f: torch.Tensor | None = torch.empty((B_flat,), dtype=torch.float32, device=buf_dev)
            s_pi_mcts: torch.Tensor | None = torch.empty((B_flat, env.max_cands), dtype=feat_dtype, device=buf_dev)
        else:
            s_mcts_ovr = s_mcts_ovr_f = s_pi_mcts = None

    obs_h = [eh.obs_dict() for eh in env_halves]
    metrics_path = save_dir / "metrics.jsonl"
    session_start_steps = global_steps
    t_start = time.perf_counter()
    ep_wins_window: list[float] = []
    ep_floors_window: list[float] = []
    ep_acts_window: list[float] = []

    raw_model = ddp_model.module if hasattr(ddp_model, "module") else ddp_model

    # Optional Native Direct MCTS Rollout Helper (runs directly on E2Ev3VectorEnv Full-Run combat states!)
    mcts_rollout_helper = None
    if args.mcts_rollout:
        from sts2.train.mcts_rollout import DirectMctsRolloutHelper

        mcts_rollout_helper = DirectMctsRolloutHelper(
            max_envs=half_n if use_gpu_fast else N,
            orig_model=orig_model,
            device=device,
            amp_dtype=amp_dtype,
            n_worlds=args.mcts_worlds,
            sims_per_world=args.mcts_sims,
            sharp_alpha=args.mcts_sharp_alpha,
            trigger=args.mcts_rollout_trigger,
            p_thresh=args.mcts_rollout_p_thresh,
            elite_p_thresh=args.mcts_rollout_elite_p_thresh,
            boss_p_cap=args.mcts_rollout_boss_p_cap,
            env_frac=args.mcts_rollout_env_frac,
            use_compile=args.compile,
            use_cudagraph=use_cudagraph,
        )
        if rank == 0:
            kl_str = (
                f"kl_c={args.mcts_kl_coef_start:.3f}->{args.mcts_kl_coef:.3f}({args.mcts_kl_ramp_start_steps/1e9:.2f}B..{args.mcts_kl_ramp_end_steps/1e9:.2f}B)"
                if args.mcts_kl_coef_start >= 0.0
                else f"kl_c={args.mcts_kl_coef:.3f}"
            )
            print(
                f"[Direct MCTS Rollout] mode={args.mcts_rollout_combat_mode} W={args.mcts_worlds}xK={args.mcts_sims} "
                f"trig={args.mcts_rollout_trigger}({args.mcts_rollout_p_thresh:.2f}/{args.mcts_rollout_elite_p_thresh:.2f}/{args.mcts_rollout_boss_p_cap:.3f}) "
                f"env_frac={args.mcts_rollout_env_frac:.2f} {kl_str} alpha={args.mcts_sharp_alpha:.2f} "
                f"unlock_wr={args.mcts_rollout_unlock_wr*100:.1f}% unlocked={int(mcts_rollout_unlocked)} stop={args.mcts_stop_steps:,}",
                flush=True,
            )

    # Optional 1:1 Online Dual-Stream MCTS Side-Stream (lazy import so standard PPO never loads libsts2_search.so)
    mcts_stream = None
    mcts_bs = args.mcts_batch_size if args.mcts_batch_size > 0 else args.microbatch_size
    mcts_dummy_pg = mcts_dummy_ptt = mcts_dummy_pte = mcts_dummy_ptf = mcts_dummy_hp = None
    if args.mcts_side_envs > 0:
        from sts2.train.mcts_side_stream import OnlineMctsSideStream

        mcts_stream = OnlineMctsSideStream(
            n_envs=args.mcts_side_envs,
            character=args.character,
            ascension=args.ascension,
            base_seed=args.seed + 777001 + rank * 100003,
            device=device,
            n_worlds=args.mcts_worlds,
            sims_per_world=args.mcts_sims,
            sharp_alpha=args.mcts_sharp_alpha,
            ring_cap=max(args.mcts_ring_cap, mcts_bs),
            feat_dtype=feat_dtype,
        )
        if emit_priv_train:
            mcts_dummy_pg = torch.zeros((mcts_bs, env.priv_global_f), dtype=feat_dtype, device=device)
            mcts_dummy_ptt = torch.zeros((mcts_bs, env.priv_max_tokens), dtype=torch.uint8, device=device)
            mcts_dummy_pte = torch.zeros((mcts_bs, env.priv_max_tokens), dtype=torch.int16, device=device)
            mcts_dummy_ptf = torch.zeros((mcts_bs, env.priv_max_tokens, env.priv_tok_f), dtype=feat_dtype, device=device)
            mcts_dummy_hp = torch.zeros((mcts_bs,), dtype=torch.float32, device=device)
        if rank == 0:
            print(
                f"[MCTS Side-Stream] envs={args.mcts_side_envs} W={args.mcts_worlds}xK={args.mcts_sims} "
                f"budget={args.mcts_budget_sec:.2f}s ring={mcts_stream.ring_cap} bs={mcts_bs} "
                f"aux/ep={args.mcts_aux_per_epoch} kl_c={args.mcts_kl_coef:.3f} vw_c={args.mcts_vwin_coef:.3f} "
                f"alpha={args.mcts_sharp_alpha:.2f} stop={args.mcts_stop_steps:,}",
                flush=True,
            )

    def unwrap_state_dict(m: nn.Module) -> dict[str, torch.Tensor]:
        base = m.module if hasattr(m, "module") else m
        base = base._orig_mod if hasattr(base, "_orig_mod") else base
        return base.state_dict()

    base_prac_hp_bonus = (
        float(args.prac_hp_bonus)
        if args.prac_hp_bonus >= 0.0
        else (0.10 if args.dense_reward_shaping else 0.0)
    )

    # Helper: run deterministic eval (supports per-rank 6-character parallel eval when mixed_all + world>=6!)
    def _run_eval(eval_mod: nn.Module) -> dict[str, Any]:
        assert eval_env is not None
        if not per_rank_6char:
            return run_deterministic_eval_v3(
                model=eval_mod,
                mile_support=mile_support,
                combat_support=combat_support,
                eval_env=eval_env,
                target_episodes_global=args.eval_episodes,
                eval_seed=args.eval_seed,
                rank=rank,
                world=world,
                device=device,
                amp_dtype=amp_dtype,
            )
        t_ev0 = time.perf_counter()
        eps_per_rank = max(1, (args.eval_episodes + world - 1) // world)
        m = run_deterministic_eval_v3(
            model=eval_mod,
            mile_support=mile_support,
            combat_support=combat_support,
            eval_env=eval_env,
            target_episodes_global=eps_per_rank,
            eval_seed=args.eval_seed + eval_char_slot_idx * 100_000,
            rank=0,
            world=1,
            device=device,
            amp_dtype=amp_dtype,
        )
        c_idx = MIXED_ALL_CHARS.index(eval_char)
        pack = torch.zeros((len(MIXED_ALL_CHARS), 6), dtype=torch.float64, device=device)
        en = float(m.get("eval_episodes", eps_per_rank))
        pack[c_idx, 0] = float(m["eval_wr"]) * en
        pack[c_idx, 1] = float(m["eval_avg_floor"]) * en
        pack[c_idx, 2] = float(m["eval_act1_pass"]) * en
        pack[c_idx, 3] = float(m["eval_act2_pass"]) * en
        pack[c_idx, 4] = float(m["eval_act3_pass"]) * en
        pack[c_idx, 5] = en
        if world > 1 and dist.is_initialized():
            dist.all_reduce(pack, op=dist.ReduceOp.SUM)
        pack_cpu = pack.cpu().tolist()
        per_char: dict[str, Any] = {}
        wrs, fls, a1s, a2s, a3s = [], [], [], [], []
        tot_eps = 0
        flat_extra: dict[str, float] = {}
        for i, ch in enumerate(MIXED_ALL_CHARS):
            cnt = max(1.0, float(pack_cpu[i][5]))
            wr = float(pack_cpu[i][0]) / cnt
            fl = float(pack_cpu[i][1]) / cnt
            a1 = float(pack_cpu[i][2]) / cnt
            a2 = float(pack_cpu[i][3]) / cnt
            a3 = float(pack_cpu[i][4]) / cnt
            wrs.append(wr); fls.append(fl); a1s.append(a1); a2s.append(a2); a3s.append(a3)
            tot_eps += int(round(pack_cpu[i][5]))
            per_char[ch] = {"wr": round(wr, 5), "floor": round(fl, 3), "a1": round(a1, 4), "a2": round(a2, 4), "eps": int(round(pack_cpu[i][5]))}
            flat_extra[f"eval_wr_{ch}"] = round(wr, 5)
        n_c = float(len(MIXED_ALL_CHARS))
        out_d: dict[str, Any] = {
            "eval_episodes": tot_eps,
            "eval_wr": sum(wrs) / n_c,
            "eval_avg_floor": sum(fls) / n_c,
            "eval_act1_pass": sum(a1s) / n_c,
            "eval_act2_pass": sum(a2s) / n_c,
            "eval_act3_pass": sum(a3s) / n_c,
            "eval_sec": time.perf_counter() - t_ev0,
            "per_char": per_char,
            **flat_extra,
        }
        return out_d

    # Background async checkpoint writer on rank 0 so VEPFS writes never stall 32 GPUs!
    _ppo_save_q: queue.Queue[tuple[Path, Path | None, dict[str, Any]] | None] | None = None
    _ppo_save_thread: threading.Thread | None = None
    if rank == 0:
        _ppo_save_q = queue.Queue(maxsize=2)
        def _ppo_ckpt_loop() -> None:
            assert _ppo_save_q is not None
            while True:
                item = _ppo_save_q.get()
                if item is None:
                    _ppo_save_q.task_done()
                    break
                dst_p, alias_p, obj_cpu = item
                try:
                    atomic_torch_save(obj_cpu, dst_p)
                    if alias_p is not None:
                        tmp_al = alias_p.with_suffix(alias_p.suffix + ".tmp")
                        if tmp_al.exists():
                            tmp_al.unlink()
                        try:
                            os.link(dst_p, tmp_al)
                        except OSError:
                            shutil.copy2(dst_p, tmp_al)
                        os.replace(tmp_al, alias_p)
                except Exception as exc:
                    print(f"[PPO WARN] Async checkpoint save failed for {dst_p}: {exc}", flush=True)
                finally:
                    _ppo_save_q.task_done()
        _ppo_save_thread = threading.Thread(target=_ppo_ckpt_loop, daemon=True)
        _ppo_save_thread.start()

    def _to_cpu_snap(obj: Any) -> Any:
        if isinstance(obj, torch.Tensor):
            return obj.detach().to("cpu", non_blocking=False)
        if isinstance(obj, dict):
            return {k: _to_cpu_snap(v) for k, v in obj.items()}
        if isinstance(obj, list):
            return [_to_cpu_snap(v) for v in obj]
        if isinstance(obj, tuple):
            return tuple(_to_cpu_snap(v) for v in obj)
        return obj

    def _enqueue_ppo_save(dst_p: Path, alias_p: Path | None, payload: dict[str, Any]) -> None:
        assert _ppo_save_q is not None
        _ppo_save_q.put((dst_p, alias_p, _to_cpu_snap(payload)))

    from sts2.train.auto_ban import MultiCharAutoBanManager
    auto_ban_mgr: MultiCharAutoBanManager | None = (
        MultiCharAutoBanManager(rank_char=rank_char, pick_thresh=args.auto_ban_thresh)
        if args.auto_ban_prob > 0.0
        else None
    )

    if eval_env is not None and start_update == 0 and args.init_ckpt:
        ev0_m = ema_eval_model if args.eval_ema else raw_model
        ev0 = _run_eval(ev0_m)
        best_eval_wr = float(ev0["eval_wr"])
        last_eval_wr = best_eval_wr
        if args.dense_reward_shaping and dense_unlock_upd < 0 and last_eval_wr >= args.dense_reward_unlock_wr:
            dense_unlock_upd = 0
            for eh in env_halves:
                eh.set_dense_reward(True)
        if args.mcts_rollout and (not mcts_rollout_unlocked) and last_eval_wr >= args.mcts_rollout_unlock_wr:
            mcts_rollout_unlocked = True
        if rank == 0:
            per_c0 = ""
            if isinstance(ev0.get("per_char"), dict):
                per_c0 = " | " + " ".join(
                    f"{ch[:3]}={ev0['per_char'][ch]['wr']*100:.1f}%" for ch in MIXED_ALL_CHARS if ch in ev0["per_char"]
                )
            print(
                f"[v3 EVAL A{args.ascension} Upd     0] ({'EMA' if args.eval_ema else 'RAW'} baseline) "
                f"eps={ev0['eval_episodes']} WR={ev0['eval_wr']*100:.2f}% | "
                f"Act1={ev0['eval_act1_pass']*100:.1f}% Act2={ev0['eval_act2_pass']*100:.1f}% "
                f"Act3={ev0['eval_act3_pass']*100:.1f}% | floor={ev0['eval_avg_floor']:.2f} ({ev0['eval_sec']:.2f}s){per_c0}",
                flush=True,
            )
            append_jsonl(
                metrics_path,
                {
                    "type": "eval", "ts": time.time(), "update": 0, "global_steps": 0,
                    "character": args.character,
                    "ascension": args.ascension, "eval_episodes": ev0["eval_episodes"],
                    "eval_wr": round(ev0["eval_wr"], 5), "best_eval_wr": round(best_eval_wr, 5),
                    "eval_act1_pass": round(ev0["eval_act1_pass"], 5),
                    "eval_act2_pass": round(ev0["eval_act2_pass"], 5),
                    "eval_act3_pass": round(ev0["eval_act3_pass"], 5),
                    "eval_avg_floor": round(ev0["eval_avg_floor"], 3),
                    "eval_sec": round(ev0["eval_sec"], 3),
                },
            )

    for upd in range(start_update + 1, total_updates + 1):
        mcts_roll_active_upd = bool(
            mcts_rollout_helper is not None
            and mcts_rollout_unlocked
            and (args.mcts_stop_steps == 0 or global_steps < args.mcts_stop_steps)
        )
        target_global_batch, lr_now, b_stage, l_stage = scheduler.get_batch_and_lr(upd, global_steps)
        if mcts_roll_active_upd:
            if args.mcts_unlock_max_lr > 0.0 and lr_now > args.mcts_unlock_max_lr:
                lr_now = float(args.mcts_unlock_max_lr)
            if args.mcts_unlock_min_batch > 0:
                min_b = min(int(args.mcts_unlock_min_batch), int(steps_per_update_global))
                if target_global_batch < min_b:
                    target_global_batch = min_b
        eff_grad_accum = max(1, target_global_batch // max(1, args.microbatch_size * world))
        eff_global_batch = args.microbatch_size * eff_grad_accum * world
        for pg_opt in optimizer.param_groups:
            pg_opt["lr"] = float(lr_now)

        frac = min(1.0, global_steps / max(1, args.total_steps))
        w_frac = max(0.0, 1.0 - global_steps / max(1, args.warmup_steps))
        warmup_now = args.warmup_inject_start * w_frac
        a_step_frac = max(0.0, 1.0 - global_steps / max(1, args.alpha_mile_steps))
        if args.winrate_gate_target > 0.0:
            wr_gate = max(0.0, min(1.0, 1.0 - max(0.0, last_eval_wr) / args.winrate_gate_target))
            a_frac = max(a_step_frac, wr_gate)
        else:
            a_frac = a_step_frac
        dense_active = bool(args.dense_reward_shaping and dense_unlock_upd >= 0)
        eff_prac_hp_bonus = base_prac_hp_bonus if dense_active else 0.0
        base_alpha_mile = max(float(args.alpha_mile_min), args.alpha_mile_start * a_frac)
        w_am = int(args.alpha_mile_warmup_updates)
        if w_am > 0 and dense_unlock_upd >= 0:
            dt_u = upd - dense_unlock_upd
            if dt_u <= w_am:
                alpha_mile_now = 0.0
            elif dt_u <= 3 * w_am:
                alpha_mile_now = base_alpha_mile * float(dt_u - w_am) / float(2 * w_am)
            else:
                alpha_mile_now = base_alpha_mile
        else:
            alpha_mile_now = base_alpha_mile

        cur_cbp = (
            0.0
            if (args.card_ban_stop_steps > 0 and global_steps >= args.card_ban_stop_steps)
            else float(args.card_ban_prob)
        )
        if auto_ban_mgr is not None and (upd == start_update + 1 or upd % max(1, args.auto_ban_sync_every) == 0):
            auto_ban_mgr.sync_and_update(env_halves, device, is_dist=(world > 1))
            cur_abp = (
                0.0
                if (args.auto_ban_stop_steps > 0 and global_steps >= args.auto_ban_stop_steps)
                else float(args.auto_ban_prob)
            )
            ab_ids, ab_wts = auto_ban_mgr.get_ban_pool_for_rank() if cur_abp > 0.0 else ([], [])
            for eh in env_halves:
                eh.set_auto_ban(cur_abp if ab_ids else 0.0, ab_ids, ab_wts, args.auto_ban_k)
            if rank == 0 and upd % max(1, args.auto_ban_sync_every * 5) == 0:
                print(
                    f"[AutoBan Upd {upd}] prob={cur_abp:.2f} k={args.auto_ban_k} | {auto_ban_mgr.summary_str()}",
                    flush=True,
                )
        hs_now = 0.0
        evc_now = 0.0
        ev_eps_now = 0.0
        if isinstance(scheduler, AdaptivePhaseScheduler):
            ctrl = scheduler.get_env_controls()
            ent_c = ctrl["ent_coef_combat"]
            ent_m = ctrl["ent_coef_macro"]
            warmup_now = ctrl["warmup_inject_prob"]
            hs_now = ctrl["hard_seed_prob"]
            for eh in env_halves:
                eh.set_curriculum(warmup_now, args.combat_practice_prob, args.ascension)
                eh.set_hard_seed(hs_now, args.hard_seed_retries, boundary_retries=args.hard_seed_boundary_retries)
        else:
            cd_start = max(0, args.total_steps - args.cooldown_steps) if (args.schedule_mode == "wsd" and args.cooldown_steps > 0) else -1
            cd_frac = (
                min(1.0, (global_steps - cd_start) / float(args.cooldown_steps))
                if (cd_start >= 0 and global_steps >= cd_start)
                else 0.0
            )
            if args.hard_seed_prob > 0.0:
                hs_now = args.hard_seed_prob if last_eval_wr >= args.hard_seed_unlock_wr else 0.0
                if cd_start >= 0 and args.hard_seed_cooldown_end >= 0.0 and hs_now > 0.0 and global_steps >= cd_start:
                    hs_now = args.hard_seed_prob + cd_frac * (args.hard_seed_cooldown_end - args.hard_seed_prob)
            if args.event_curric_prob > 0.0:
                evc_now = args.event_curric_prob
                if cd_start >= 0 and args.event_curric_cooldown_end >= 0.0 and global_steps >= cd_start:
                    evc_now = args.event_curric_prob + cd_frac * (args.event_curric_cooldown_end - args.event_curric_prob)
            if args.event_curric_explore_eps > 0.0:
                ev_eps_now = args.event_curric_explore_eps * (1.0 - cd_frac) if (cd_start >= 0 and global_steps >= cd_start) else args.event_curric_explore_eps
                if ev_explore_eps_t is not None:
                    ev_explore_eps_t.fill_(ev_eps_now)
            for eh in env_halves:
                eh.set_curriculum(warmup_now, args.combat_practice_prob, args.ascension)
                if args.hard_seed_prob > 0.0:
                    eh.set_hard_seed(hs_now, args.hard_seed_retries, boundary_retries=args.hard_seed_boundary_retries)
                if args.event_curric_prob > 0.0:
                    eh.set_event_curric(evc_now)
                if args.card_ban_prob > 0.0 and ban_card_groups:
                    eh.set_card_ban_groups(cur_cbp, ban_card_groups)
            ent_scale = args.ent_min_scale + (1.0 - args.ent_min_scale) * (1.0 - frac)
            ent_c = args.ent_coef_combat * ent_scale
            ent_m = args.ent_coef_macro * ent_scale
        ent_c_t.fill_(ent_c)
        ent_m_t.fill_(ent_m)

        pool_blends_np = np.array(
            [max(0.0, min(1.0, (pool_wr[pp] - 0.30) / 0.20)) for pp in range(4)],
            dtype=np.float32,
        )
        any_blend_active = bool((pool_blends_np > 0.0).any())

        # ------------------------------------------------------------------
        # 1. Rollout Collection + EMA Bootstrap + s_T Bootstrap + GAE/AuxHP
        # ------------------------------------------------------------------
        ddp_model.eval()
        t_roll0 = time.perf_counter()
        mcts_roll_searched = 0
        mcts_roll_flips = 0
        mcts_roll_sec = 0.0
        if b_mcts_ovr is not None:
            b_mcts_ovr.zero_()

        if use_gpu_fast:
            assert rollout_engine is not None and pc_collector is not None and d2h_events is not None
            assert b_vwin_gpu is not None and b_vmile_gpu is not None and b_vcombat_gpu is not None
            rollout_engine.ensure_captured()
            rollout_engine.reset_rollout_counters()
            pc_collector.reset()
            pool_blends_cpu_np[:] = pool_blends_np
            pool_blends_gpu.copy_(pool_blends_cpu_pin, non_blocking=True)

            stride_h = T * half_n
            pending_fut: list[Future[Any] | None] = [None] * n_halves
            use_async_d2h = bool(step_pool is not None and n_halves == 2 and (not mcts_roll_active_upd))
            pending_d2h = [False] * n_halves
            pending_d2h_t = [-1] * n_halves

            def _worker_step_and_capture(h_idx: int, t_step: int) -> None:
                eh = env_halves[h_idx]
                eh.step_inplace()
                b_info_slabs_np[h_idx, t_step] = eh.info_slab_np
                if any_blend_active:
                    pc_collector.capture_step_if_needed(
                        eh, h_idx, t_step, pool_blends_np, stride_h, half_n
                    )

            def _launch_pending_d2h(h_idx: int) -> None:
                if not pending_d2h[h_idx]:
                    return
                assert step_pool is not None
                d2h_events[h_idx].synchronize()
                pending_d2h[h_idx] = False
                pending_fut[h_idx] = step_pool.submit(_worker_step_and_capture, h_idx, pending_d2h_t[h_idx])

            def _finish_half(h_idx: int) -> None:
                fut = pending_fut[h_idx]
                if fut is not None:
                    fut.result()
                    pending_fut[h_idx] = None

            for t in range(T):
                for h in range(n_halves):
                    _finish_half(h)
                    rollout_engine.run_rollout_step(h, sync_d2h=not use_async_d2h)
                    if mcts_roll_active_upd:
                        assert mcts_rollout_helper is not None and b_mcts_ovr is not None and b_pi_mcts is not None
                        out_lg = rollout_engine.out_logits_gpu_h[h]
                        out_vw = rollout_engine.out_vw_gpu_h[h]
                        top1_cpu = rollout_engine.top1_cpu_h[h]
                        assert out_lg is not None and out_vw is not None and top1_cpu is not None
                        t_m0 = time.perf_counter()
                        step_seed = (
                            (args.seed + rank * 100003)
                            ^ (upd * 0x9E3779B97F4A7C15)
                            ^ ((t * 2 + h) * 1000003)
                        ) & 0xFFFFFFFFFFFFFFFF
                        s_loc, s_acts, s_pi, ns, nf = mcts_rollout_helper.override_step(
                            env_halves[h], out_lg, out_vw, top1_cpu.numpy(), acts_cpu_h[h], step_seed
                        )
                        mcts_roll_sec += time.perf_counter() - t_m0
                        if ns > 0:
                            sl_gpu = torch.from_numpy(s_loc).to(device=device, dtype=torch.long, non_blocking=True)
                            b_actions[h, t].index_copy_(0, sl_gpu, s_acts.to(device, non_blocking=True))
                            b_mcts_ovr[h, t].index_fill_(0, sl_gpu, 1)
                            b_pi_mcts[h, t].index_copy_(0, sl_gpu, s_pi.to(device=device, dtype=feat_dtype, non_blocking=True))
                            mcts_roll_searched += ns
                            mcts_roll_flips += nf
                    if use_async_d2h:
                        d2h_events[h].record()
                        pending_d2h[h] = True
                        pending_d2h_t[h] = t
                        _launch_pending_d2h(1 - h)
                    else:
                        _worker_step_and_capture(h, t)

            if use_async_d2h:
                for h in range(n_halves):
                    _launch_pending_d2h(h)
            for h in range(n_halves):
                _finish_half(h)

            # Queue ALL end-of-rollout GPU work asynchronously (H2D info_slabs + s_T boot + EMA + Triton GAE)
            b_info_slabs_gpu.copy_(b_info_slabs_cpu, non_blocking=True)
            rollout_engine.run_boot_sT()

            compute_rew_combat_base_gpu(
                info_views_gpu, pool_blends_gpu, b_rew_combat_gpu, b_rshaped_gpu, b_blends_gpu
            )

            if pc_collector.count > 0:
                ema_vw_all, ema_vm_all = rollout_engine.eval_ema_chunks_gpu(pc_collector)
                pc_cnt = pc_collector.count
                if pc_cnt > int(pc_idx_gpu.numel()):
                    pc_idx_gpu = torch.empty((max(pc_cnt, int(pc_idx_gpu.numel()) * 2),), dtype=torch.int64, device=device)
                pc_idx_slice = pc_idx_gpu[:pc_cnt]
                pc_idx_slice.copy_(pc_collector.flat_indices_tensor(), non_blocking=True)
                apply_ema_boot_rew_gpu(
                    pc_idx_slice,
                    ema_vw_all,
                    ema_vm_all,
                    b_blends_gpu.view(-1),
                    b_rshaped_gpu.view(-1),
                    b_rew_combat_gpu.view(-1),
                    alpha_mile_now,
                    prac_hp_bonus=eff_prac_hp_bonus,
                )

            semimdp_dual_gae_and_aux_hp_gpu(
                is_macro=b_is_macro,
                was_practice=info_views_gpu["was_practice"],
                dones=info_views_gpu["dones"],
                combat_ended=info_views_gpu["combat_ended"],
                combat_end_hp_frac=info_views_gpu["combat_end_hp_frac"],
                rew_win=info_views_gpu["rewards_win"],
                rew_mile=info_views_gpu["rewards_mile"],
                rew_combat=b_rew_combat_gpu,
                v_win=b_vwin_gpu,
                v_mile=b_vmile_gpu,
                v_combat=b_vcombat_gpu,
                boot_v_win=boot_vwin_gpu,
                boot_v_mile=boot_vmile_gpu,
                boot_v_combat=boot_vcombat_gpu,
                gamma_macro=args.gamma_macro,
                lam_macro=args.lam_macro,
                lam_combat=args.lam_combat,
                alpha_mile=alpha_mile_now,
                mile_min=cfg.mile_min,
                mile_max=cfg.mile_max,
                combat_min=cfg.combat_min,
                combat_max=cfg.combat_max,
                out_bufs=gae_out_gpu,
            )

            f_is_prac = gae_out_gpu["is_prac"].view(B_flat)
            raw_adv_full = gae_out_gpu["raw_adv_full"].view(B_flat)
            raw_adv_prac = gae_out_gpu["adv_prac"].view(B_flat)
            f_lethal_ovr = info_views_gpu["lethal_overridden"].reshape(B_flat)
            f_was_hard = info_views_gpu["was_hard_seed"].reshape(B_flat)
            f_was_evc = info_views_gpu["was_event_curric"].reshape(B_flat)
            f_non_fresh = (f_was_hard.ne(0) | f_was_evc.ne(0)).to(torch.uint8)
            f_critic_mask = (1 - f_non_fresh) if args.hard_seed_protect_critic else torch.ones_like(f_is_prac)
            f_mcts_ovr = b_mcts_ovr.view(B_flat) if b_mcts_ovr is not None else None
            use_sep_hard_norm = bool(args.hard_seed_separate_norm and (args.hard_seed_prob > 0.0 or args.event_curric_prob > 0.0))
            if args.lethal_assist_prob > 0.0 or (mcts_roll_active_upd and f_mcts_ovr is not None) or use_sep_hard_norm:
                non_ovr_b = f_lethal_ovr.eq(0)
                if mcts_roll_active_upd and f_mcts_ovr is not None:
                    non_ovr_b = non_ovr_b & f_mcts_ovr.eq(0)
                mf_b = f_is_prac.eq(0) & non_ovr_b & (f_non_fresh.eq(0) if use_sep_hard_norm else True)
                mp_b = f_is_prac.ne(0) & non_ovr_b
                mf_f = mf_b.float()
                mp_f = mp_b.float()
                rf_m = raw_adv_full * mf_f
                rp_m = raw_adv_prac * mp_f
                reduce_stats_gpu[8] = rf_m.double().sum()
                reduce_stats_gpu[9] = (rf_m * rf_m).double().sum()
                reduce_stats_gpu[10] = mf_f.double().sum()
                reduce_stats_gpu[11] = rp_m.double().sum()
                reduce_stats_gpu[12] = (rp_m * rp_m).double().sum()
                reduce_stats_gpu[13] = mp_f.double().sum()
            else:
                torch.sum(gae_out_gpu["block_stats"], dim=0, out=reduce_stats_gpu[8:14])

            # Overlapped CPU vectorized pass (runs while GPU finishes s_T boot + EMA + Triton GAE!)
            prac_dones_np = (info_np_dones == 1) & (info_np_was_prac == 1)
            if prac_dones_np.any():
                p_pools_np = np.clip(info_np_prac_pool[prac_dones_np], 0, 3).astype(np.int64)
                p_wons_np = info_np_wons[prac_dones_np].astype(np.float64)
                pool_ep_wins = np.bincount(p_pools_np, weights=p_wons_np, minlength=4)
                pool_ep_cnts = np.bincount(p_pools_np, minlength=4).astype(np.float64)
            else:
                pool_ep_wins = np.zeros(4, dtype=np.float64)
                pool_ep_cnts = np.zeros(4, dtype=np.float64)

            dones_th = info_np_dones.transpose(1, 0, 2)
            was_prac_th = info_np_was_prac.transpose(1, 0, 2)
            real_dones_th = (dones_th == 1) & (was_prac_th == 0)
            if real_dones_th.any():
                ep_wins_window.extend(info_np_wons.transpose(1, 0, 2)[real_dones_th].astype(np.float32).tolist())
                ep_floors_window.extend(info_np_ep_floor.transpose(1, 0, 2)[real_dones_th].astype(np.float32).tolist())
                ep_acts_window.extend(info_np_ep_act.transpose(1, 0, 2)[real_dones_th].astype(np.float32).tolist())
                if len(ep_wins_window) > 1000:
                    ep_wins_window = ep_wins_window[-1000:]
                    ep_floors_window = ep_floors_window[-1000:]
                    ep_acts_window = ep_acts_window[-1000:]

            # Single coalesced 14-f64 all_reduce for pool_wr + norm_adv_full + norm_adv_prac!
            # Under per_rank_6char, snapshot local per-character advantage stats BEFORE global all_reduce
            # so every character gets exact unit-variance advantages (no Fool-vs-Defect variance skew)!
            p_ep_cat_cpu_np[:4] = pool_ep_wins
            p_ep_cat_cpu_np[4:] = pool_ep_cnts
            reduce_stats_gpu[:8].copy_(p_ep_cat_cpu_pin, non_blocking=True)
            local_adv6 = reduce_stats_gpu[8:14].cpu().tolist() if per_rank_6char else None
            if world > 1 and dist.is_initialized():
                dist.all_reduce(reduce_stats_gpu, op=dist.ReduceOp.SUM)
            st14 = reduce_stats_gpu.cpu().tolist()
            for pp in range(4):
                if st14[4 + pp] > 0.0:
                    batch_wr = st14[pp] / st14[4 + pp]
                    pool_wr[pp] = 0.85 * pool_wr[pp] + 0.15 * batch_wr

            adv6 = local_adv6 if local_adv6 is not None else st14[8:14]
            s1_f, s2_f, cnt_f = adv6[0], adv6[1], adv6[2]
            valid_f = cnt_f > 1.0
            mean_f = (s1_f / cnt_f) if valid_f else 0.0
            inv_std_f = (1.0 / (math.sqrt(max(0.0, s2_f / cnt_f - mean_f * mean_f)) + 1e-8)) if valid_f else 0.0

            s1_p, s2_p, cnt_p = adv6[3], adv6[4], adv6[5]
            valid_p = cnt_p > 1.0
            mean_p = (s1_p / cnt_p) if valid_p else 0.0
            inv_std_p = (1.0 / (math.sqrt(max(0.0, s2_p / cnt_p - mean_p * mean_p)) + 1e-8)) if valid_p else 0.0

            f_adv = finalize_normalized_adv_gpu(
                raw_adv_full, raw_adv_prac, f_is_prac, b_adv_gpu,
                mean_f, inv_std_f, valid_f, mean_p, inv_std_p, valid_p,
            )
            if use_sep_hard_norm:
                non_ovr_h = f_lethal_ovr.eq(0)
                if mcts_roll_active_upd and f_mcts_ovr is not None:
                    non_ovr_h = non_ovr_h & f_mcts_ovr.eq(0)
                mh_b = f_is_prac.eq(0) & non_ovr_h & f_non_fresh.ne(0)
                mh_f = mh_b.float()
                rh_m = raw_adv_full * mh_f
                h_stats = torch.stack([rh_m.double().sum(), (rh_m * rh_m).double().sum(), mh_f.double().sum()])
                if not per_rank_6char and world > 1 and dist.is_initialized():
                    dist.all_reduce(h_stats, op=dist.ReduceOp.SUM)
                s1_h, s2_h, cnt_h = h_stats.cpu().tolist()
                if cnt_h >= 64.0:
                    mean_h = s1_h / cnt_h
                    inv_std_h = 1.0 / (math.sqrt(max(0.0, s2_h / cnt_h - mean_h * mean_h)) + 1e-8)
                    f_adv = torch.where(f_is_prac.eq(0) & f_non_fresh.ne(0), (raw_adv_full - mean_h) * inv_std_h, f_adv)
            f_ret_w = gae_out_gpu["ret_win"].view(B_flat)
            f_ret_m = gae_out_gpu["ret_mile"].view(B_flat)
            f_ret_c = gae_out_gpu["ret_combat"].view(B_flat)
            f_hp_t = gae_out_gpu["hp_tgt"].view(B_flat)
            f_hp_m = gae_out_gpu["hp_mask"].view(B_flat)
            leth_ovr_frac = float(info_np_lethal_ovr.mean()) if args.lethal_assist_prob > 0.0 else 0.0
            leth_fnd_frac = float(info_np_lethal_fnd.mean()) if args.lethal_assist_prob > 0.0 else 0.0
            hard_step_frac = float(info_np_was_hard.mean()) if args.hard_seed_prob > 0.0 else 0.0
            evc_step_frac = float(info_np_was_evc.mean()) if args.event_curric_prob > 0.0 else 0.0

            should_log = (args.log_every_updates > 0 and upd % args.log_every_updates == 0) or upd == total_updates
            if rank == 0 and should_log:
                f_full_mask = f_is_prac.eq(0)
                if int(f_full_mask.sum().item()) > 2:
                    ret_m_full = f_ret_m[f_full_mask]
                    val_m_full = b_vmile_gpu.view(B_flat)[f_full_mask]
                    var_ym = float(ret_m_full.var().item())
                    ev_mile = 1.0 - float((ret_m_full - val_m_full).var().item()) / var_ym if var_ym > 1e-8 else 0.0
                    ret_w_full = f_ret_w[f_full_mask]
                    val_w_full = b_vwin_gpu.view(B_flat)[f_full_mask]
                    var_yw = float(ret_w_full.var().item())
                    ev_win = 1.0 - float((ret_w_full - val_w_full).var().item()) / var_yw if var_yw > 1e-8 else 0.0
                else:
                    ev_mile, ev_win = 0.0, 0.0
                ev_val = ev_win if abs(ev_win) > 1e-6 else ev_mile
            else:
                ev_mile = ev_win = ev_val = 0.0

            dt_roll = time.perf_counter() - t_roll0
        else:
            pool_ep_wins = np.zeros(4, dtype=np.float64)
            pool_ep_cnts = np.zeros(4, dtype=np.float64)
            pool_blends_t = torch.from_numpy(pool_blends_np)
            pending_pc_obs: list[dict[str, torch.Tensor]] = []
            pending_pc_meta: list[tuple[int, torch.Tensor, torch.Tensor, torch.Tensor]] = []

            def process_step_info(cur_env: E2Ev3VectorEnv, t_step: int, s0: int, s1: int, info: dict[str, torch.Tensor]) -> None:
                nonlocal ep_wins_window, ep_floors_window, ep_acts_window
                b_rew_win_cpu[t_step, s0:s1].copy_(info["rewards_win"])
                b_rew_mile_cpu[t_step, s0:s1].copy_(info["rewards_mile"])
                b_rew_combat_cpu[t_step, s0:s1].zero_()
                b_dones_cpu[t_step, s0:s1].copy_(info["dones"])
                b_was_prac_cpu[t_step, s0:s1].copy_(info["was_practice"])
                b_cend_cpu[t_step, s0:s1].copy_(info["combat_ended"])
                b_cend_hp_cpu[t_step, s0:s1].copy_(info["combat_end_hp_frac"])
                b_lethal_ovr_cpu[t_step, s0:s1].copy_(info["lethal_overridden"])
                b_lethal_fnd_cpu[t_step, s0:s1].copy_(info["lethal_found"])
                b_was_hard_cpu[t_step, s0:s1].copy_(info["was_hard_seed"])
                b_was_evc_cpu[t_step, s0:s1].copy_(info["was_event_curric"])

                prac_dones = (info["dones"] == 1) & (info["was_practice"] == 1)
                if prac_dones.any():
                    p_idx = prac_dones.nonzero(as_tuple=False).squeeze(-1)
                    p_wons = info["wons"][p_idx].float()
                    p_pools = info["prac_pool_id"][p_idx].long().clamp(0, 3)
                    p_hp_d = info["prac_hp_delta_frac"][p_idx].float()
                    p_estrip = info["prac_enemy_stripped"][p_idx].float()
                    p_db_win = info["prac_double_boss_win"][p_idx].ne(0)

                    for pp in range(4):
                        m_pp = p_pools == pp
                        if m_pp.any():
                            pool_ep_wins[pp] += float(p_wons[m_pp].sum().item())
                            pool_ep_cnts[pp] += float(m_pp.sum().item())

                    r_shaped = torch.where(
                        p_wons > 0.5,
                        1.0 + 0.5 * p_hp_d,
                        -1.0 + 0.5 * p_hp_d + 0.5 * p_estrip,
                    )
                    blends = pool_blends_t[p_pools]
                    r_boot = torch.where(p_db_win, torch.ones_like(r_shaped), torch.zeros_like(r_shaped))
                    r_prac = (1.0 - blends) * r_shaped + blends * r_boot
                    b_rew_combat_cpu[t_step, s0:s1].index_copy_(0, p_idx, r_prac)

                    need_boot = (p_wons > 0.5) & (~p_db_win) & (blends > 0.0)
                    if need_boot.any():
                        nb_local = need_boot.nonzero(as_tuple=False).squeeze(-1)
                        nb_env_idx = p_idx[nb_local]
                        pc_obs = cur_env.get_post_combat_obs(nb_env_idx)
                        pending_pc_obs.append({k: v.clone() for k, v in pc_obs.items()})
                        pending_pc_meta.append((t_step, nb_env_idx + s0, blends[nb_local].clone(), r_shaped[nb_local].clone()))

                real_dones = (info["dones"] == 1) & (info["was_practice"] == 0)
                if real_dones.any():
                    idx = real_dones.nonzero(as_tuple=False).squeeze(-1)
                    ep_wins_window.extend(info["wons"][idx].float().tolist())
                    ep_floors_window.extend(info["ep_floor"][idx].float().tolist())
                    ep_acts_window.extend(info["ep_act"][idx].float().tolist())
                    if len(ep_wins_window) > 1000:
                        ep_wins_window = ep_wins_window[-1000:]
                        ep_floors_window = ep_floors_window[-1000:]
                        ep_acts_window = ep_acts_window[-1000:]

            pending_fut = [None] * n_halves
            pending_t = [-1] * n_halves

            def _finish_half_cpu(h: int) -> None:
                if pending_fut[h] is None:
                    return
                t_prev = pending_t[h]
                obs_new, info_new = pending_fut[h].result()
                pending_fut[h] = None
                obs_h[h] = obs_new
                s0, s1 = env_slices[h]
                process_step_info(env_halves[h], t_prev, s0, s1, info_new)

            for t in range(T):
                for h in range(n_halves):
                    _finish_half_cpu(h)
                    s0, s1 = env_slices[h]
                    cur_obs = obs_h[h]
                    b_is_macro_cpu[t, s0:s1].copy_(cur_obs["is_macro"])
                    b_globals[t, s0:s1].copy_(cur_obs["globals"])
                    b_relics[t, s0:s1].copy_(cur_obs["relics"])
                    b_at[t, s0:s1].copy_(cur_obs["act_types"])
                    b_ae[t, s0:s1].copy_(cur_obs["act_eids"])
                    b_af[t, s0:s1].copy_(cur_obs["act_feats"])
                    b_de[t, s0:s1].copy_(cur_obs["deck_eids"])
                    b_dc[t, s0:s1].copy_(cur_obs["deck_counts"])
                    b_dm[t, s0:s1].copy_(cur_obs["deck_meta"])
                    b_re[t, s0:s1].copy_(cur_obs["relic_eids"])
                    b_ppi[t, s0:s1].copy_(cur_obs["p_pwr_ids"])
                    b_ppa[t, s0:s1].copy_(cur_obs["p_pwr_amts"])
                    b_ept[t, s0:s1].copy_(cur_obs["e_pwr_tok"])
                    b_epi[t, s0:s1].copy_(cur_obs["e_pwr_ids"])
                    b_epa[t, s0:s1].copy_(cur_obs["e_pwr_amts"])
                    b_cmask[t, s0:s1].copy_(cur_obs["cand_mask"])
                    b_csrc[t, s0:s1].copy_(cur_obs["cand_src"])
                    b_cdst[t, s0:s1].copy_(cur_obs["cand_dst"])
                    b_csem[t, s0:s1].copy_(cur_obs["cand_sem"])
                    b_cfeats[t, s0:s1].copy_(cur_obs["cand_feats"])
                    b_is_macro[t, s0:s1].copy_(cur_obs["is_macro"])
                    if emit_priv_train:
                        assert b_pg is not None and b_ptt is not None and b_pte is not None and b_ptf is not None
                        b_pg[t, s0:s1].copy_(cur_obs["priv_globals"])
                        b_ptt[t, s0:s1].copy_(cur_obs["priv_tok_types"])
                        b_pte[t, s0:s1].copy_(cur_obs["priv_tok_eids"])
                        b_ptf[t, s0:s1].copy_(cur_obs["priv_tok_feats"])

                    if gpu_slabs_h is not None:
                        gpu_slab, gv = gpu_slabs_h[h]
                        gpu_slab.copy_(env_halves[h].obs_slab, non_blocking=True)
                        src_o = gv
                    else:
                        src_o = cur_obs
                    acts, logp, vw, vm, vc = act_v3_from_tensors(
                        raw_model, mile_support, combat_support,
                        src_o["globals"], src_o["relics"],
                        src_o["act_types"], src_o["act_eids"], src_o["act_feats"],
                        src_o["deck_eids"], src_o["deck_counts"], src_o["deck_meta"], src_o["relic_eids"],
                        src_o["p_pwr_ids"], src_o["p_pwr_amts"],
                        src_o["e_pwr_tok"], src_o["e_pwr_ids"], src_o["e_pwr_amts"],
                        src_o["cand_mask"], src_o["cand_src"], src_o["cand_dst"], src_o["cand_sem"], src_o["cand_feats"],
                        src_o["is_macro"],
                        pg=src_o["priv_globals"] if emit_priv_train else None,
                        ptt=src_o["priv_tok_types"] if emit_priv_train else None,
                        pte=src_o["priv_tok_eids"] if emit_priv_train else None,
                        ptf=src_o["priv_tok_feats"] if emit_priv_train else None,
                        has_priv=ones_priv_h[h] if emit_priv_train else None,
                        deterministic=False, amp_dtype=amp_dtype,
                    )
                    acts_cpu_h[h].copy_(acts, non_blocking=False)
                    b_actions[t, s0:s1].copy_(acts_cpu_h[h])
                    b_logp[t, s0:s1].copy_(logp.cpu())
                    b_vwin_cpu[t, s0:s1].copy_(vw.cpu())
                    b_vmile_cpu[t, s0:s1].copy_(vm.cpu())
                    b_vcombat_cpu[t, s0:s1].copy_(vc.cpu())

                    if step_pool is not None:
                        pending_t[h] = t
                        pending_fut[h] = step_pool.submit(env_halves[h].step, acts_cpu_h[h])
                    else:
                        obs_new, info_new = env_halves[h].step(acts_cpu_h[h])
                        obs_h[h] = obs_new
                        process_step_info(env_halves[h], t, s0, s1, info_new)

            for h in range(n_halves):
                _finish_half_cpu(h)

            if pending_pc_obs:
                cat_pc = {k: torch.cat([d[k] for d in pending_pc_obs], dim=0) for k in pending_pc_obs[0]}
                total_pc = int(cat_pc["globals"].shape[0])
                v_ema_w_chunks: list[torch.Tensor] = []
                v_ema_m_chunks: list[torch.Tensor] = []
                chunk_sz = max(512, args.microbatch_size)
                for off in range(0, total_pc, chunk_sz):
                    sub = {k: v[off : off + chunk_sz] for k, v in cat_pc.items()}
                    vw_e, vm_e, _ = ema_model.eval_values_from_obs(sub, device=device, amp_dtype=amp_dtype)
                    v_ema_w_chunks.append(vw_e.cpu())
                    v_ema_m_chunks.append(vm_e.cpu())
                v_ema_w_all = torch.cat(v_ema_w_chunks, dim=0)
                v_ema_m_all = torch.cat(v_ema_m_chunks, dim=0)
                v_macro_all = (v_ema_w_all + alpha_mile_now * (v_ema_m_all / 4.0)).clamp(0.01, 1.50)
                pos = 0
                for t_step, g_idx, nb_blends, nb_r_shaped in pending_pc_meta:
                    k_cnt = int(g_idx.numel())
                    r_boot_k = v_macro_all[pos : pos + k_cnt]
                    if eff_prac_hp_bonus > 0.0:
                        hd_k = (2.0 * (nb_r_shaped - 1.0)).clamp(-1.0, 0.5)
                        r_boot_k = (r_boot_k + eff_prac_hp_bonus * hd_k).clamp(0.01, 1.50)
                    pos += k_cnt
                    r_final = (1.0 - nb_blends) * nb_r_shaped + nb_blends * r_boot_k
                    b_rew_combat_cpu[t_step].index_copy_(0, g_idx, r_final)

            if world > 1 and dist.is_initialized():
                p_stats = torch.tensor(np.concatenate([pool_ep_wins, pool_ep_cnts]), dtype=torch.float64, device=device)
                dist.all_reduce(p_stats, op=dist.ReduceOp.SUM)
                p_stats_cpu = p_stats.cpu().numpy()
                pool_ep_wins = p_stats_cpu[:4]
                pool_ep_cnts = p_stats_cpu[4:]
            for pp in range(4):
                if pool_ep_cnts[pp] > 0:
                    batch_wr = pool_ep_wins[pp] / pool_ep_cnts[pp]
                    pool_wr[pp] = 0.85 * pool_wr[pp] + 0.15 * batch_wr

            boot_vw_cpu = torch.zeros((N,), dtype=torch.float32)
            boot_vm_cpu = torch.zeros((N,), dtype=torch.float32)
            boot_vc_cpu = torch.zeros((N,), dtype=torch.float32)
            for h in range(n_halves):
                s0, s1 = env_slices[h]
                if gpu_slabs_h is not None:
                    gpu_slab, gv = gpu_slabs_h[h]
                    gpu_slab.copy_(env_halves[h].obs_slab, non_blocking=True)
                    src_o = gv
                else:
                    src_o = obs_h[h]
                _, _, bvw, bvm, bvc = act_v3_from_tensors(
                    raw_model, mile_support, combat_support,
                    src_o["globals"], src_o["relics"],
                    src_o["act_types"], src_o["act_eids"], src_o["act_feats"],
                    src_o["deck_eids"], src_o["deck_counts"], src_o["deck_meta"], src_o["relic_eids"],
                    src_o["p_pwr_ids"], src_o["p_pwr_amts"],
                    src_o["e_pwr_tok"], src_o["e_pwr_ids"], src_o["e_pwr_amts"],
                    src_o["cand_mask"], src_o["cand_src"], src_o["cand_dst"], src_o["cand_sem"], src_o["cand_feats"],
                    src_o["is_macro"],
                    pg=src_o["priv_globals"] if emit_priv_train else None,
                    ptt=src_o["priv_tok_types"] if emit_priv_train else None,
                    pte=src_o["priv_tok_eids"] if emit_priv_train else None,
                    ptf=src_o["priv_tok_feats"] if emit_priv_train else None,
                    has_priv=ones_priv_h[h] if emit_priv_train else None,
                    deterministic=True, amp_dtype=amp_dtype,
                )
                boot_vw_cpu[s0:s1].copy_(bvw.cpu())
                boot_vm_cpu[s0:s1].copy_(bvm.cpu())
                boot_vc_cpu[s0:s1].copy_(bvc.cpu())
            dt_roll = time.perf_counter() - t_roll0

            gae_out = compute_semimdp_dual_gae(
                is_macro=b_is_macro_cpu,
                was_practice=b_was_prac_cpu,
                dones=b_dones_cpu,
                combat_ended=b_cend_cpu,
                rew_win=b_rew_win_cpu,
                rew_mile=b_rew_mile_cpu,
                rew_combat=b_rew_combat_cpu,
                v_win=b_vwin_cpu,
                v_mile=b_vmile_cpu,
                v_combat=b_vcombat_cpu,
                boot_v_win=boot_vw_cpu,
                boot_v_mile=boot_vm_cpu,
                boot_v_combat=boot_vc_cpu,
                gamma_macro=args.gamma_macro,
                lam_macro=args.lam_macro,
                lam_combat=args.lam_combat,
                mile_min=cfg.mile_min,
                mile_max=cfg.mile_max,
                combat_min=cfg.combat_min,
                combat_max=cfg.combat_max,
            )
            hp_tgt_cpu, hp_mask_cpu = compute_combat_end_hp_targets(
                b_is_macro_cpu, b_dones_cpu, b_cend_cpu, b_cend_hp_cpu
            )

            full_m_flat = (b_was_prac_cpu == 0).view(B_flat)
            if full_m_flat.sum() > 2:
                ret_m_full = gae_out["ret_mile"].view(B_flat)[full_m_flat]
                val_m_full = b_vmile_cpu.view(B_flat)[full_m_flat]
                var_ym = float(ret_m_full.var().item())
                ev_mile = 1.0 - float((ret_m_full - val_m_full).var().item()) / var_ym if var_ym > 1e-8 else 0.0
                ret_w_full = gae_out["ret_win"].view(B_flat)[full_m_flat]
                val_w_full = b_vwin_cpu.view(B_flat)[full_m_flat]
                var_yw = float(ret_w_full.var().item())
                ev_win = 1.0 - float((ret_w_full - val_w_full).var().item()) / var_yw if var_yw > 1e-8 else 0.0
            else:
                ev_mile, ev_win = 0.0, 0.0
            ev_val = ev_win if abs(ev_win) > 1e-6 else ev_mile

            f_prac_mask = b_was_prac_cpu.view(B_flat).ne(0)
            f_non_ovr = b_lethal_ovr_cpu.view(B_flat).eq(0)
            f_was_hard_cpu = b_was_hard_cpu.view(B_flat)
            f_was_evc_cpu = b_was_evc_cpu.view(B_flat)
            f_non_fresh_cpu = (f_was_hard_cpu.ne(0) | f_was_evc_cpu.ne(0)).to(torch.uint8)
            f_full_mask = (~f_prac_mask) & f_non_ovr
            f_prac_norm_mask = f_prac_mask & f_non_ovr
            raw_adv_full = (gae_out["adv_win"] + alpha_mile_now * gae_out["adv_mile"]).view(B_flat)
            raw_adv_prac = gae_out["adv_prac"].view(B_flat)
            if args.hard_seed_separate_norm and (args.hard_seed_prob > 0.0 or args.event_curric_prob > 0.0):
                f_fresh_m = f_full_mask & f_non_fresh_cpu.eq(0)
                f_hard_m = f_full_mask & f_non_fresh_cpu.ne(0)
                norm_adv_fresh = normalize_masked_global(raw_adv_full, f_fresh_m, world, device)
                if int(f_hard_m.sum().item()) >= 64:
                    norm_adv_hard = normalize_masked_global(raw_adv_full, f_hard_m, world, device)
                    norm_adv_full = torch.where(f_non_fresh_cpu.ne(0), norm_adv_hard, norm_adv_fresh)
                else:
                    norm_adv_full = norm_adv_fresh
            else:
                norm_adv_full = normalize_masked_global(raw_adv_full, f_full_mask, world, device)
            norm_adv_prac = normalize_masked_global(raw_adv_prac, f_prac_norm_mask, world, device)
            f_adv_cpu = torch.where(f_prac_mask, norm_adv_prac, norm_adv_full)

            f_adv = f_adv_cpu.to(buf_dev, non_blocking=use_gpu_buf)
            f_ret_w = gae_out["ret_win"].view(B_flat).to(buf_dev, non_blocking=use_gpu_buf)
            f_ret_m = gae_out["ret_mile"].view(B_flat).to(buf_dev, non_blocking=use_gpu_buf)
            f_ret_c = gae_out["ret_combat"].view(B_flat).to(buf_dev, non_blocking=use_gpu_buf)
            f_hp_t = hp_tgt_cpu.view(B_flat).to(buf_dev, non_blocking=use_gpu_buf)
            f_hp_m = hp_mask_cpu.view(B_flat).to(buf_dev, non_blocking=use_gpu_buf)
            f_is_prac = b_was_prac_cpu.view(B_flat).to(buf_dev, non_blocking=use_gpu_buf)
            f_lethal_ovr = b_lethal_ovr_cpu.view(B_flat).to(buf_dev, non_blocking=use_gpu_buf)
            f_critic_mask_cpu = (1 - f_non_fresh_cpu) if args.hard_seed_protect_critic else torch.ones_like(f_non_fresh_cpu)
            f_critic_mask = f_critic_mask_cpu.to(buf_dev, non_blocking=use_gpu_buf)
            f_mcts_ovr = b_mcts_ovr.view(B_flat) if b_mcts_ovr is not None else None
            leth_ovr_frac = float(b_lethal_ovr_cpu.float().mean().item()) if args.lethal_assist_prob > 0.0 else 0.0
            leth_fnd_frac = float(b_lethal_fnd_cpu.float().mean().item()) if args.lethal_assist_prob > 0.0 else 0.0
            hard_step_frac = float(b_was_hard_cpu.float().mean().item()) if args.hard_seed_prob > 0.0 else 0.0
            evc_step_frac = float(b_was_evc_cpu.float().mean().item()) if args.event_curric_prob > 0.0 else 0.0

        # ------------------------------------------------------------------
        # 2. Optional 1:1 Online MCTS Side-Stream Collection (wall-clock capped)
        # ------------------------------------------------------------------
        dt_mcts_roll = 0.0
        mcts_added = 0.0
        mcts_flips = 0.0
        mcts_ring_cnt = 0
        mcts_aux_ready = False
        if mcts_stream is not None and (args.mcts_stop_steps == 0 or global_steps < args.mcts_stop_steps):
            mcts_info = mcts_stream.step_budget(orig_model, args.mcts_budget_sec, amp_dtype)
            dt_mcts_roll = float(mcts_info["sec"])
            mcts_added = float(mcts_info["added"])
            mcts_flips = float(mcts_info["flips"])
            mcts_ring_cnt = int(mcts_info["ring_count"])
            dt_roll += dt_mcts_roll
            if world > 1 and dist.is_initialized():
                min_ring_t = torch.tensor([mcts_ring_cnt], dtype=torch.int64, device=device)
                dist.all_reduce(min_ring_t, op=dist.ReduceOp.MIN)
                min_ring_global = int(min_ring_t.item())
            else:
                min_ring_global = mcts_ring_cnt
            mcts_aux_ready = min_ring_global >= mcts_bs

        # ------------------------------------------------------------------
        # 3. PPO Update with 50% Priv-Dropout & Dynamic Staged Batch-Doubling
        # ------------------------------------------------------------------
        ddp_model.train()
        t_opt0 = time.perf_counter()

        f_g = b_globals.view(B_flat, env.global_f)
        f_rl = b_relics.view(B_flat, env.relic_bits)
        f_at = b_at.view(B_flat, env.max_active)
        f_ae = b_ae.view(B_flat, env.max_active)
        f_af = b_af.view(B_flat, env.max_active, env.token_f)
        f_de = b_de.view(B_flat, env.max_deck_bag)
        f_dc = b_dc.view(B_flat, env.max_deck_bag, 3)
        f_dm = b_dm.view(B_flat, env.max_deck_bag, 2)
        f_re = b_re.view(B_flat, env.max_relic_bag)
        f_ppi = b_ppi.view(B_flat, env.max_powers)
        f_ppa = b_ppa.view(B_flat, env.max_powers)
        f_ept = b_ept.view(B_flat, env.max_enemies)
        f_epi = b_epi.view(B_flat, env.max_enemies, env.max_powers)
        f_epa = b_epa.view(B_flat, env.max_enemies, env.max_powers)
        f_cm = b_cmask.view(B_flat, env.max_cands)
        f_cs = b_csrc.view(B_flat, env.max_cands)
        f_cd = b_cdst.view(B_flat, env.max_cands)
        f_csem = b_csem.view(B_flat, env.max_cands)
        f_cf = b_cfeats.view(B_flat, env.max_cands, env.cand_f)
        f_mc = b_is_macro.view(B_flat)
        f_ac = b_actions.view(B_flat)
        f_lp = b_logp.view(B_flat)
        f_pi_mcts = b_pi_mcts.view(B_flat, env.max_cands) if b_pi_mcts is not None else None

        if emit_priv_train:
            assert b_pg is not None and b_ptt is not None and b_pte is not None and b_ptf is not None
            f_pg = b_pg.view(B_flat, env.priv_global_f)
            f_ptt = b_ptt.view(B_flat, env.priv_max_tokens)
            f_pte = b_pte.view(B_flat, env.priv_max_tokens)
            f_ptf = b_ptf.view(B_flat, env.priv_max_tokens, env.priv_tok_f)
        else:
            f_pg = f_ptt = f_pte = f_ptf = None

        acc_stats = torch.zeros((12,), dtype=torch.float64, device=device)
        n_mb = 0
        mcts_kl_sum = 0.0
        mcts_vw_sum = 0.0
        mcts_aux_n = 0
        if args.mcts_rollout and args.mcts_rollout_combat_mode == "kl" and mcts_roll_active_upd:
            if args.mcts_kl_coef_start >= 0.0:
                if args.mcts_kl_ramp_end_steps > args.mcts_kl_ramp_start_steps:
                    t_kl = (global_steps - args.mcts_kl_ramp_start_steps) / float(
                        args.mcts_kl_ramp_end_steps - args.mcts_kl_ramp_start_steps
                    )
                    t_kl = max(0.0, min(1.0, t_kl))
                else:
                    t_kl = 1.0 if global_steps >= args.mcts_kl_ramp_start_steps else 0.0
                eff_mcts_roll_kl_coef = float(args.mcts_kl_coef_start) + t_kl * (
                    float(args.mcts_kl_coef) - float(args.mcts_kl_coef_start)
                )
            else:
                eff_mcts_roll_kl_coef = float(args.mcts_kl_coef)
        else:
            eff_mcts_roll_kl_coef = 0.0
        mcts_kl_coef_t.fill_(eff_mcts_roll_kl_coef)
        use_ddp_nosync = isinstance(ddp_model, DDP) and eff_grad_accum > 1

        micro_bs = args.microbatch_size
        macro_chunk = micro_bs * eff_grad_accum
        usable_B = (B_flat // macro_chunk) * macro_chunk
        if usable_B == 0:
            usable_B = B_flat
        n_chunks_epoch = max(1, (usable_B + macro_chunk - 1) // macro_chunk)

        if use_preshuffle:
            flat_all = [
                f_g, f_rl, f_at, f_ae, f_af, f_de, f_dc, f_dm, f_re,
                f_ppi, f_ppa, f_ept, f_epi, f_epa,
                f_cm, f_cs, f_cd, f_csem, f_cf, f_mc, f_ac, f_lp,
                f_adv, f_ret_w, f_ret_m, f_ret_c, f_hp_t, f_hp_m, f_is_prac, f_lethal_ovr, f_critic_mask,
            ]
            shuf_all = [
                s_g, s_rl, s_at, s_ae, s_af, s_de, s_dc, s_dm, s_re,
                s_ppi, s_ppa, s_ept, s_epi, s_epa,
                s_cm, s_cs, s_cd, s_csem, s_cf, s_mc, s_ac, s_lp,
                s_adv, s_ret_w, s_ret_m, s_ret_c, s_hp_t, s_hp_m, s_is_prac, s_lethal_ovr, s_critic_mask,
            ]
            if emit_priv_train:
                assert f_pg is not None and f_ptt is not None and f_pte is not None and f_ptf is not None
                assert s_pg is not None and s_ptt is not None and s_pte is not None and s_ptf is not None
                flat_all.extend([f_pg, f_ptt, f_pte, f_ptf])
                shuf_all.extend([s_pg, s_ptt, s_pte, s_ptf])
            if args.mcts_rollout:
                assert f_mcts_ovr is not None and f_pi_mcts is not None
                assert s_mcts_ovr is not None and s_pi_mcts is not None
                flat_all.extend([f_mcts_ovr, f_pi_mcts])
                shuf_all.extend([s_mcts_ovr, s_pi_mcts])

        for _ in range(args.ppo_epochs):
            perm = torch.randperm(B_flat, device=buf_dev)
            if use_preshuffle:
                for src_t, dst_t in zip(flat_all, shuf_all):
                    torch.index_select(src_t, 0, perm, out=dst_t)
                s_ac_long.copy_(s_ac)
                s_mc_f.copy_(s_mc)
                s_is_prac_f.copy_(s_is_prac)
                s_lethal_ovr_f.copy_(s_lethal_ovr)
                s_critic_mask_f.copy_(s_critic_mask)
                if args.mcts_rollout:
                    assert s_mcts_ovr_f is not None and s_mcts_ovr is not None
                    s_mcts_ovr_f.copy_(s_mcts_ovr)
            epoch_has_priv = (
                (torch.rand(B_flat, device=device) >= args.priv_dropout).float()
                if emit_priv_train
                else None
            )

            for chunk_idx, chunk_start in enumerate(range(0, usable_B, macro_chunk)):
                optimizer.zero_grad(set_to_none=True)
                chunk_end = min(chunk_start + macro_chunk, B_flat)
                actual_steps = max(1, math.ceil((chunk_end - chunk_start) / micro_bs))
                inv_accum_t.fill_(1.0 / float(actual_steps))

                # Optional Online MCTS-PPO Auxiliary Microbatch (folded into DDP no_sync before final PPO microbatch!)
                if mcts_aux_ready and mcts_stream is not None and (
                    args.mcts_aux_per_epoch <= 0 or chunk_idx >= n_chunks_epoch - args.mcts_aux_per_epoch
                ):
                    mb_m = mcts_stream.sample_batch(mcts_bs)
                    m_sync_ctx = ddp_model.no_sync() if isinstance(ddp_model, DDP) else contextlib.nullcontext()
                    with m_sync_ctx:
                        if amp_dtype is not None and device.type == "cuda":
                            with torch.autocast(device_type="cuda", dtype=amp_dtype):
                                m_logits, m_vw_l, _, _, _ = ddp_model(
                                    mb_m["globals"], mb_m["relics"],
                                    mb_m["act_types"], mb_m["act_eids"], mb_m["act_feats"],
                                    mb_m["deck_eids"], mb_m["deck_counts"], mb_m["deck_meta"], mb_m["relic_eids"],
                                    mb_m["p_pwr_ids"], mb_m["p_pwr_amts"],
                                    mb_m["e_pwr_tok"], mb_m["e_pwr_ids"], mb_m["e_pwr_amts"],
                                    mb_m["cand_mask"], mb_m["cand_src"], mb_m["cand_dst"], mb_m["cand_sem"],
                                    mb_m["cand_feats"], mb_m["is_macro"],
                                    mcts_dummy_pg, mcts_dummy_ptt, mcts_dummy_pte, mcts_dummy_ptf, mcts_dummy_hp,
                                )
                        else:
                            m_logits, m_vw_l, _, _, _ = ddp_model(
                                mb_m["globals"], mb_m["relics"],
                                mb_m["act_types"], mb_m["act_eids"], mb_m["act_feats"],
                                mb_m["deck_eids"], mb_m["deck_counts"], mb_m["deck_meta"], mb_m["relic_eids"],
                                mb_m["p_pwr_ids"], mb_m["p_pwr_amts"],
                                mb_m["e_pwr_tok"], mb_m["e_pwr_ids"], mb_m["e_pwr_amts"],
                                mb_m["cand_mask"], mb_m["cand_src"], mb_m["cand_dst"], mb_m["cand_sem"],
                                mb_m["cand_feats"], mb_m["is_macro"],
                                mcts_dummy_pg, mcts_dummy_ptt, mcts_dummy_pte, mcts_dummy_ptf, mcts_dummy_hp,
                            )
                        pi_t = mb_m["pi_mcts"].float()
                        pi_sum = pi_t.sum(dim=-1, keepdim=True)
                        pi_valid = pi_sum.squeeze(-1).gt(1e-6).float()
                        pi_norm = pi_t / pi_sum.clamp(min=1e-8)
                        log_p_m = F.log_softmax(m_logits.float(), dim=-1)
                        ce_m = -(pi_norm * log_p_m.clamp(min=-50.0)).sum(dim=-1)
                        ent_pi = -(pi_norm * pi_norm.clamp(min=1e-8).log()).sum(dim=-1)
                        kl_m = ((ce_m - ent_pi).clamp(min=0.0) * pi_valid).sum() / pi_valid.sum().clamp(min=1.0)
                        out_m = mb_m["has_outcome"].float()
                        out_cnt = out_m.sum()
                        if out_cnt.item() > 0.5 and args.mcts_vwin_coef > 0.0:
                            vw_m = (
                                F.binary_cross_entropy_with_logits(m_vw_l.float(), mb_m["ep_won"], reduction="none") * out_m
                            ).sum() / out_cnt.clamp(min=1.0)
                        else:
                            vw_m = m_vw_l.float().sum() * 0.0
                        mcts_loss = args.mcts_kl_coef * kl_m + args.mcts_vwin_coef * vw_m
                        mcts_loss.backward()
                    mcts_kl_sum += float(kl_m.detach().item())
                    mcts_vw_sum += float(vw_m.detach().item())
                    mcts_aux_n += 1

                for acc_i in range(actual_steps):
                    s0 = chunk_start + acc_i * micro_bs
                    s1 = min(s0 + micro_bs, chunk_end)

                    if use_preshuffle:
                        mg, mrl = s_g[s0:s1], s_rl[s0:s1]
                        mat, mae, maf = s_at[s0:s1], s_ae[s0:s1], s_af[s0:s1]
                        mde, mdc, mdm, mre = s_de[s0:s1], s_dc[s0:s1], s_dm[s0:s1], s_re[s0:s1]
                        mppi, mppa = s_ppi[s0:s1], s_ppa[s0:s1]
                        mept, mepi, mepa = s_ept[s0:s1], s_epi[s0:s1], s_epa[s0:s1]
                        mcm, mcs, mcd, mcsem, mcf = s_cm[s0:s1], s_cs[s0:s1], s_cd[s0:s1], s_csem[s0:s1], s_cf[s0:s1]
                        mmc_u8 = s_mc[s0:s1]
                        mac = s_ac_long[s0:s1]
                        mlp = s_lp[s0:s1]
                        madv = s_adv[s0:s1]
                        mrw, mrm, mrc = s_ret_w[s0:s1], s_ret_m[s0:s1], s_ret_c[s0:s1]
                        mhpt, mhpm = s_hp_t[s0:s1], s_hp_m[s0:s1]
                        mpr = s_is_prac_f[s0:s1]
                        mlo = s_lethal_ovr_f[s0:s1]
                        mcm_vf = s_critic_mask_f[s0:s1]
                        mmc = s_mc_f[s0:s1]
                        if emit_priv_train:
                            assert s_pg is not None and s_ptt is not None and s_pte is not None and s_ptf is not None
                            assert epoch_has_priv is not None
                            mpg, mptt, mpte, mptf = s_pg[s0:s1], s_ptt[s0:s1], s_pte[s0:s1], s_ptf[s0:s1]
                            m_has_priv = epoch_has_priv[s0:s1]
                        else:
                            mpg = mptt = mpte = mptf = m_has_priv = None
                        if args.mcts_rollout:
                            assert s_mcts_ovr_f is not None and s_pi_mcts is not None
                            mm_ovr = s_mcts_ovr_f[s0:s1]
                            m_pi = s_pi_mcts[s0:s1]
                        else:
                            mm_ovr = m_pi = None
                    else:
                        mb = perm[s0:s1]

                        def _get(t_arr: torch.Tensor) -> torch.Tensor:
                            return t_arr[mb] if use_gpu_buf else t_arr[mb].to(device, non_blocking=True)

                        mg, mrl = _get(f_g), _get(f_rl)
                        mat, mae, maf = _get(f_at), _get(f_ae), _get(f_af)
                        mde, mdc, mdm, mre = _get(f_de), _get(f_dc), _get(f_dm), _get(f_re)
                        mppi, mppa = _get(f_ppi), _get(f_ppa)
                        mept, mepi, mepa = _get(f_ept), _get(f_epi), _get(f_epa)
                        mcm, mcs, mcd, mcsem, mcf = _get(f_cm), _get(f_cs), _get(f_cd), _get(f_csem), _get(f_cf)
                        mmc_u8 = _get(f_mc)
                        mac = _get(f_ac).long()
                        mlp = _get(f_lp)
                        madv = _get(f_adv)
                        mrw, mrm, mrc = _get(f_ret_w), _get(f_ret_m), _get(f_ret_c)
                        mhpt, mhpm = _get(f_hp_t), _get(f_hp_m)
                        mpr = _get(f_is_prac).float()
                        mlo = _get(f_lethal_ovr).float()
                        mcm_vf = _get(f_critic_mask).float()
                        mmc = mmc_u8.float()

                        if emit_priv_train:
                            assert f_pg is not None and f_ptt is not None and f_pte is not None and f_ptf is not None
                            assert epoch_has_priv is not None
                            mpg, mptt, mpte, mptf = _get(f_pg), _get(f_ptt), _get(f_pte), _get(f_ptf)
                            m_has_priv = epoch_has_priv[s0:s1]
                        else:
                            mpg = mptt = mpte = mptf = m_has_priv = None
                        if args.mcts_rollout and f_mcts_ovr is not None and f_pi_mcts is not None:
                            mm_ovr = _get(f_mcts_ovr).float()
                            m_pi = _get(f_pi_mcts)
                        else:
                            mm_ovr = m_pi = None

                    sync_ctx = (
                        ddp_model.no_sync()
                        if (use_ddp_nosync and acc_i < actual_steps - 1)
                        else contextlib.nullcontext()
                    )
                    with sync_ctx:
                        if amp_dtype is not None and device.type == "cuda":
                            with torch.autocast(device_type="cuda", dtype=amp_dtype):
                                logits, vw_l, vm_l, vc_l, hp_l = ddp_model(
                                    mg, mrl, mat, mae, maf, mde, mdc, mdm, mre,
                                    mppi, mppa, mept, mepi, mepa,
                                    mcm, mcs, mcd, mcsem, mcf, mmc_u8,
                                    mpg, mptt, mpte, mptf, m_has_priv,
                                )
                        else:
                            logits, vw_l, vm_l, vc_l, hp_l = ddp_model(
                                mg, mrl, mat, mae, maf, mde, mdc, mdm, mre,
                                mppi, mppa, mept, mepi, mepa,
                                mcm, mcs, mcd, mcsem, mcf, mmc_u8,
                                mpg, mptt, mpte, mptf, m_has_priv,
                            )

                        loss, mb_stats = ppo_loss_fn(
                            logits, vw_l, vm_l, vc_l, hp_l,
                            mac, mlp, madv, mrw, mrm, mrc, mhpt, mhpm, mpr, mlo, mmc,
                            args.clip_coef, args.vf_coef, eff_aux_hp_coef,
                            ent_c_t, ent_m_t, inv_accum_t,
                            cfg.mile_min, cfg.mile_max, cfg.mile_bins,
                            cfg.combat_min, cfg.combat_max, cfg.combat_bins,
                            args.macro_pg_weight,
                            mm_ovr, m_pi, mcts_kl_coef_t,
                            mcm_vf,
                        )
                        loss.backward()

                    with torch.no_grad():
                        acc_stats.add_(mb_stats)
                        n_mb += 1

                is_critic_warmup = (args.critic_warmup_updates > 0 and upd <= args.critic_warmup_updates)
                if is_critic_warmup:
                    for raw_nm, prm in ddp_model.named_parameters():
                        nm = raw_nm.replace("module.", "").replace("_orig_mod.", "")
                        if not nm.startswith(("v_win_head.", "v_mile_head.", "v_combat_head.", "aux_hp_head.", "priv_enc.")):
                            prm.grad = None
                nn.utils.clip_grad_norm_(ddp_model.parameters(), args.max_grad_norm)
                optimizer.step()
                if is_critic_warmup:
                    # Keep EMA policy/backbone bit-exact while syncing warmed-up critic heads
                    with torch.no_grad():
                        src_sd = orig_model.state_dict()
                        for k_e, p_e in ema_model.named_parameters():
                            if k_e.startswith(("v_win_head.", "v_mile_head.", "v_combat_head.", "aux_hp_head.", "priv_enc.")):
                                p_e.copy_(src_sd[k_e])
                else:
                    ema_steps += 1
                    eff_ema_decay = min(args.ema_decay, float(ema_steps) / float(ema_steps + 10))
                    update_ema(ema_model, ddp_model, decay=eff_ema_decay)

        if device.type == "cuda":
            torch.cuda.synchronize()
        dt_opt = time.perf_counter() - t_opt0
        global_steps += steps_per_update_global

        if isinstance(scheduler, AdaptivePhaseScheduler):
            # Sync global mean entropy/kl/clip across all ranks so AdaptivePhaseScheduler stays 100% deterministic across DDP!
            _st_sync = torch.stack(
                [acc_stats[5] / max(1, n_mb), acc_stats[6] / max(1, n_mb), acc_stats[7], acc_stats[8], acc_stats[9], acc_stats[10]]
            ).float()
            if world > 1:
                dist.all_reduce(_st_sync, op=dist.ReduceOp.SUM)
                _st_sync[0] /= float(world)
                _st_sync[1] /= float(world)
            _kl_g = float(_st_sync[0].item())
            _cl_g = float(_st_sync[1].item())
            _ec_g = float(_st_sync[2].item()) / max(1.0, float(_st_sync[3].item()))
            _em_g = float(_st_sync[4].item()) / max(1.0, float(_st_sync[5].item()))
            brake_msg = scheduler.on_update_stats(_ec_g, _em_g, _kl_g, _cl_g)
            if brake_msg and rank == 0:
                print(f"[AdaptiveFSM Upd {upd}] {brake_msg}", flush=True)

        should_log_upd = (args.log_every_updates > 0 and upd % args.log_every_updates == 0) or upd == total_updates
        hs_str = ""
        hs_log_dict: dict[str, Any] = {}
        if should_log_upd and args.hard_seed_prob > 0.0:
            hs_vec = torch.zeros((9,), dtype=torch.float64, device=device)
            for eh in env_halves:
                hst = eh.get_hard_seed_stats()
                hs_vec[0] += float(hst["probe_pool"])
                hs_vec[1] += float(hst["bnd_pool"])
                hs_vec[2] += float(hst["fresh_wins"])
                hs_vec[3] += float(hst["fresh_losses"])
                hs_vec[4] += float(hst["probe_wins"])
                hs_vec[5] += float(hst["probe_losses"])
                hs_vec[6] += float(hst["bnd_wins"])
                hs_vec[7] += float(hst["bnd_losses"])
            hs_vec[8] = float(hard_step_frac)
            if world > 1 and dist.is_initialized():
                dist.all_reduce(hs_vec, op=dist.ReduceOp.SUM)
            hv = hs_vec.cpu().tolist()
            g_hfrac = hv[8] / float(max(1, world))
            g_fwr = hv[2] / max(1.0, hv[2] + hv[3])
            g_pwr = hv[4] / max(1.0, hv[4] + hv[5])
            g_bwr = hv[6] / max(1.0, hv[6] + hv[7])
            hs_str = (
                f" hs=(p={hs_now:.2f} frac={g_hfrac*100:.1f}% pool=P:{int(hv[0])}/B:{int(hv[1])} "
                f"fWR={g_fwr*100:.1f}% pWR={g_pwr*100:.1f}% bWR={g_bwr*100:.1f}%)"
            )
            hs_log_dict = {
                "hs_prob": round(hs_now, 4),
                "hs_step_frac": round(g_hfrac, 4),
                "hs_probe_pool": int(hv[0]),
                "hs_bnd_pool": int(hv[1]),
                "hs_fresh_wr": round(g_fwr, 5),
                "hs_probe_wr": round(g_pwr, 5),
                "hs_bnd_wr": round(g_bwr, 5),
            }
        evc_str = ""
        if should_log_upd and args.event_curric_prob > 0.0:
            evc_vec = torch.tensor([float(evc_step_frac)], dtype=torch.float64, device=device)
            if world > 1 and dist.is_initialized():
                dist.all_reduce(evc_vec, op=dist.ReduceOp.SUM)
            g_evc_frac = float(evc_vec.item()) / float(max(1, world))
            evc_str = f" evc=(p={evc_now:.2f} frac={g_evc_frac*100:.1f}% eps={ev_eps_now:.2f})"
            hs_log_dict["evc_prob"] = round(evc_now, 4)
            hs_log_dict["evc_step_frac"] = round(g_evc_frac, 4)
            hs_log_dict["evc_explore_eps"] = round(ev_eps_now, 4)

        if rank == 0 and should_log_upd:
            elapsed = time.perf_counter() - t_start
            sps = (global_steps - session_start_steps) / max(1e-6, elapsed)
            wr = float(np.mean(ep_wins_window)) if ep_wins_window else 0.0
            fl = float(np.mean(ep_floors_window)) if ep_floors_window else 0.0
            ac = float(np.mean(ep_acts_window)) if ep_acts_window else 0.0
            st = acc_stats.cpu().tolist()
            inv_n_mb = 1.0 / max(1, n_mb)
            pg_avg = float(st[0]) * inv_n_mb
            vw_avg = float(st[1]) * inv_n_mb
            vm_avg = float(st[2]) * inv_n_mb
            vc_avg = float(st[3]) * inv_n_mb
            hp_avg = float(st[4]) * inv_n_mb
            kl_avg = float(st[5]) * inv_n_mb
            clip_avg = float(st[6]) * inv_n_mb
            ent_c_avg = float(st[7]) / max(1.0, float(st[8]))
            ent_m_avg = float(st[9]) / max(1.0, float(st[10]))
            mcts_roll_kl_avg = float(st[11]) * inv_n_mb
            peak_gb = (torch.cuda.max_memory_allocated(device) / 1e9) if device.type == "cuda" else 0.0
            p_cnts = [0, 0, 0, 0]
            p_fcnts = [0, 0, 0, 0]
            for eh in env_halves:
                c_h, fc_h = eh.get_pool_stats()
                for pp in range(4):
                    p_cnts[pp] += c_h[pp]
                    p_fcnts[pp] += fc_h[pp]
            leth_str = f" leth={leth_fnd_frac*100:.1f}%/{leth_ovr_frac*100:.1f}%o" if args.lethal_assist_prob > 0.0 else ""
            mcts_kl_avg = mcts_roll_kl_avg if args.mcts_rollout else (mcts_kl_sum / max(1, mcts_aux_n))
            mcts_vw_avg = mcts_vw_sum / max(1, mcts_aux_n)
            if args.mcts_rollout:
                srch_pct_u = 100.0 * float(mcts_roll_searched) / max(1.0, float(B_flat))
                mcts_str = (
                    f" mctsR=({mcts_roll_sec:.2f}s {srch_pct_u:.1f}%/{mcts_roll_flips}f kl={mcts_roll_kl_avg:.3f}@{eff_mcts_roll_kl_coef:.2f})"
                    if mcts_roll_active_upd
                    else " mctsR=LOCKED"
                )
            elif mcts_stream is not None:
                mcts_str = f" mcts=({dt_mcts_roll:.2f}s +{int(mcts_added)}/{int(mcts_flips)}f R={mcts_ring_cnt} kl={mcts_kl_avg:.3f})"
            else:
                mcts_str = ""
            print(
                f"[v3 Upd {upd:5d}/{total_updates}] steps={global_steps:,} sps={sps:,.0f} "
                f"(roll={dt_roll:.2f}s opt={dt_opt:.2f}s vram={peak_gb:.1f}G B={eff_global_batch//1024}K) | "
                f"WR={wr*100:.2f}% floor={fl:.1f} act={ac:.2f} | "
                f"pg={pg_avg:.4f} vw={vw_avg:.4f} vm={vm_avg:.3f} vc={vc_avg:.3f} hp={hp_avg:.3f} evM={ev_mile:.3f} "
                f"kl={kl_avg:.4f} clip={clip_avg*100:.1f}% entC={ent_c_avg:.3f} entM={ent_m_avg:.3f}{leth_str}{mcts_str}{hs_str}{evc_str} "
                f"pWR={[round(float(x)*100, 1) for x in pool_wr]} lr={lr_now:.2e}",
                flush=True,
            )
            append_jsonl(
                metrics_path,
                {
                    "type": "train",
                    "character": args.character,
                    "ts": time.time(),
                    "update": upd,
                    "global_steps": global_steps,
                    "sps": round(sps, 1),
                    "dt_roll": round(dt_roll, 4),
                    "dt_opt": round(dt_opt, 4),
                    "peak_vram_gb": round(peak_gb, 2),
                    "train_wr": round(wr, 5),
                    **hs_log_dict,
                    "train_floor": round(fl, 3),
                    "train_act": round(ac, 3),
                    "pg_loss": round(pg_avg, 5),
                    "vf_bce": round(vw_avg, 5),
                    "vf_mile_ce": round(vm_avg, 5),
                    "vf_combat_ce": round(vc_avg, 5),
                    "aux_hp_bce": round(hp_avg, 5),
                    "explained_var": round(ev_val, 4),
                    "ev_win": round(ev_win, 4),
                    "ev_mile": round(ev_mile, 4),
                    "approx_kl": round(kl_avg, 5),
                    "clipfrac": round(clip_avg, 4),
                    "ent_combat": round(ent_c_avg, 5),
                    "ent_macro": round(ent_m_avg, 5),
                    "ent_c_coef": round(ent_c, 6),
                    "ent_m_coef": round(ent_m, 6),
                    "lethal_found_frac": round(leth_fnd_frac, 5),
                    "lethal_ovr_frac": round(leth_ovr_frac, 5),
                    "alpha_mile": round(alpha_mile_now, 5),
                    "dense_active": int(dense_active),
                    "card_ban_prob": round(cur_cbp, 4),
                    "warmup_prob": round(warmup_now, 5),
                    "eff_global_batch": eff_global_batch,
                    "eff_grad_accum": eff_grad_accum,
                    "batch_stage": b_stage,
                    "lr_stage": l_stage,
                    "pool_counts": p_cnts,
                    "pool_fail_counts": p_fcnts,
                    "pool_wr": [round(float(x), 4) for x in pool_wr],
                    "mcts_roll_sec": round(mcts_roll_sec if args.mcts_rollout else dt_mcts_roll, 4),
                    "mcts_added": int(mcts_roll_searched if args.mcts_rollout else mcts_added),
                    "mcts_flips": int(mcts_roll_flips if args.mcts_rollout else mcts_flips),
                    "mcts_ring": int(mcts_ring_cnt),
                    "mcts_kl": round(mcts_kl_avg, 5),
                    "mcts_vw_bce": round(mcts_vw_avg, 5),
                    "mcts_rollout_active": int(mcts_roll_active_upd),
                    "macro_pg_weight": float(args.macro_pg_weight),
                    "lr": lr_now,
                },
            )

        # ------------------------------------------------------------------
        # 4. Periodic Deterministic A10 Evaluation (100% Strict No-S/L!)
        # ------------------------------------------------------------------
        if eval_env is not None and (upd % args.eval_every_updates == 0 or upd == total_updates):
            ev = _run_eval(ema_eval_model if args.eval_ema else raw_model)
            last_eval_wr = float(ev["eval_wr"])
            if args.dense_reward_shaping and dense_unlock_upd < 0 and last_eval_wr >= args.dense_reward_unlock_wr:
                dense_unlock_upd = upd
                for eh in env_halves:
                    eh.set_dense_reward(True)
                if rank == 0:
                    print(
                        f"[Dense-Reward UNLOCKED at Upd {upd}] eval_wr={last_eval_wr*100:.2f}% >= "
                        f"{args.dense_reward_unlock_wr*100:.1f}%! Enabling SpireNet dense shaping + "
                        f"V_mile recalibration (alpha_mile=0 for {args.alpha_mile_warmup_updates} upd, "
                        f"then ramp over {2*args.alpha_mile_warmup_updates} upd).",
                        flush=True,
                    )
            if args.mcts_rollout and (not mcts_rollout_unlocked) and last_eval_wr >= args.mcts_rollout_unlock_wr:
                mcts_rollout_unlocked = True
                if rank == 0:
                    print(
                        f"[Direct-MCTS-Rollout UNLOCKED at Upd {upd}] eval_wr={last_eval_wr*100:.2f}% >= "
                        f"{args.mcts_rollout_unlock_wr*100:.1f}%! Enabling W={args.mcts_worlds}xK={args.mcts_sims} "
                        f"Direct MCTS Rollout (mode={args.mcts_rollout_combat_mode}).",
                        flush=True,
                    )
            if isinstance(scheduler, AdaptivePhaseScheduler):
                boss_pwr = float(pool_wr[3]) if len(pool_wr) > 3 else 0.0
                sched_event = scheduler.on_eval(last_eval_wr, float(ev["eval_avg_floor"]), boss_pwr, global_steps, upd)
            else:
                sched_event = scheduler.on_eval(last_eval_wr, global_steps)
            if isinstance(scheduler, AdaptivePhaseScheduler) and scheduler.phase == "DONE":
                if rank == 0:
                    print(f"[AdaptiveFSM] Converged at Upd {upd} ({global_steps:,} steps) -> early stopping cleanly!", flush=True)
                break
            is_best = ev["eval_wr"] > best_eval_wr
            if is_best:
                best_eval_wr = ev["eval_wr"]
            if rank == 0:
                per_c_str = ""
                if isinstance(ev.get("per_char"), dict):
                    per_c_str = " | " + " ".join(
                        f"{ch[:3]}={ev['per_char'][ch]['wr']*100:.1f}%" for ch in MIXED_ALL_CHARS if ch in ev["per_char"]
                    )
                print(
                    f"[v3 EVAL A{args.ascension} Upd {upd:5d}] eps={ev['eval_episodes']} "
                    f"WR={ev['eval_wr']*100:.2f}% (best={best_eval_wr*100:.2f}%) | "
                    f"Act1={ev['eval_act1_pass']*100:.1f}% Act2={ev['eval_act2_pass']*100:.1f}% "
                    f"Act3={ev['eval_act3_pass']*100:.1f}% | floor={ev['eval_avg_floor']:.2f} "
                    f"({ev['eval_sec']:.2f}s){per_c_str}"
                    + (f" | {sched_event}" if sched_event else ""),
                    flush=True,
                )
                append_jsonl(
                    metrics_path,
                    {
                        "type": "eval",
                        "character": args.character,
                        "ts": time.time(),
                        "update": upd,
                        "global_steps": global_steps,
                        "ascension": args.ascension,
                        "best_eval_wr": round(best_eval_wr, 5),
                        **ev,
                    },
                )
                if is_best:
                    _enqueue_ppo_save(
                        save_dir / "best.pt",
                        None,
                        {
                            "version": "e2e_v3",
                            "character": args.character,
                            "cfg": cfg.__dict__,
                            "model": unwrap_state_dict(ddp_model),
                            "ema_model": unwrap_state_dict(ema_model),
                            "update": upd,
                            "global_steps": global_steps,
                            "best_eval_wr": best_eval_wr,
                            "pool_wr": pool_wr.tolist(),
                            "eval": ev,
                        },
                    )

        # ------------------------------------------------------------------
        # 5. Crash-Safe Async Atomic Checkpointing
        # ------------------------------------------------------------------
        if rank == 0 and ((args.save_every_updates > 0 and upd % args.save_every_updates == 0) or upd == total_updates):
            payload = {
                "version": "e2e_v3",
                "character": args.character,
                "cfg": cfg.__dict__,
                "model": unwrap_state_dict(ddp_model),
                "ema_model": unwrap_state_dict(ema_model),
                "optimizer": optimizer.state_dict(),
                "scheduler": scheduler.state_dict(),
                "update": upd,
                "global_steps": global_steps,
                "ema_steps": ema_steps,
                "best_eval_wr": best_eval_wr,
                "last_eval_wr": last_eval_wr,
                "dense_unlock_upd": dense_unlock_upd,
                "mcts_rollout_unlocked": mcts_rollout_unlocked,
                "pool_wr": pool_wr.tolist(),
                "args": vars(args),
            }
            if (args.save_every_updates > 0 and upd % (args.save_every_updates * 5) == 0) or upd == total_updates:
                _enqueue_ppo_save(save_dir / f"ckpt_upd{upd:06d}.pt", save_dir / "latest.pt", payload)
            else:
                _enqueue_ppo_save(save_dir / "latest.pt", None, payload)

    if _ppo_save_q is not None and _ppo_save_thread is not None:
        _ppo_save_q.put(None)
        _ppo_save_thread.join()

    if mcts_rollout_helper is not None:
        mcts_rollout_helper.close()
    if mcts_stream is not None:
        mcts_stream.close()
    if step_pool is not None:
        step_pool.shutdown(wait=True)
    for eh in env_halves:
        eh.close()
    if eval_env is not None:
        eval_env.close()
    if dist.is_initialized():
        dist.destroy_process_group()


if __name__ == "__main__":
    main()
