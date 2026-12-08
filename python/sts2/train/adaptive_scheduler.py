"""
Event-Driven Adaptive Phase FSM & SAC-style Target Entropy Controller for STS2 E2E v4.0.

Replaces brittle fixed-step milestones with:
  1. Dual-metric 4-window sliding plateau detection (eval_wr + eval_avg_floor / pWR[Act3Boss])
     so single-eval 512/1024-seed noise never triggers false plateaus.
  2. Macro Phase FSM:
       P0_WARMUP -> P1_EXPLORE (batch doubling -> LR halving) ->
       P2_CLEAN_CONSOLIDATE (100% clean unbanned distribution at moderate LR) ->
       P3_POLISH_LADDER (adaptive LR halving down to min_lr, holding at EVERY rung including
                         min_lr until truly saturated, with hard_seed=0 on final rung!) ->
       STOP (automatic early stop after 2 consecutive saturated rungs).
  3. SAC-style Dual-Ascent Target Entropy Controller (character-invariant combat/macro entropy).
  4. KL Safety Brake (temporary 0.7x LR dampener on sustained KL/clip spikes).
"""
from __future__ import annotations

import math
from collections import deque
from dataclasses import dataclass
from typing import Any


@dataclass
class PhaseConfig:
    # Plateau detector parameters
    window_size: int = 4
    patience: int = 6
    min_delta_wr: float = 0.004       # +0.4pp window-mean WR improvement
    min_delta_floor: float = 0.15     # +0.15 floor improvement
    min_delta_boss: float = 0.010     # +1.0pp Act3Boss pWR improvement
    min_dwell_steps: int = 400_000_000
    consolidate_min_dwell_steps: int = 500_000_000
    polish_min_dwell_steps: int = 350_000_000
    stop_min_delta_wr: float = 0.003  # <+0.3pp across 2 consecutive polish rungs -> auto-stop

    # Batch & LR ladders
    batch_stages: tuple[int, ...] = (32768, 65536, 131072)
    explore_lrs: tuple[float, ...] = (1e-4, 5e-5, 2.5e-5)
    consolidate_lr: float = 1e-5
    polish_lrs: tuple[float, ...] = (5e-6, 2.5e-6, 1e-6)
    lr_warmup_updates: int = 20

    # Target entropy per phase (combat / macro)
    ent_target_combat: tuple[float, float, float, float] = (0.20, 0.16, 0.06, 0.03)
    ent_target_macro: tuple[float, float, float, float] = (0.22, 0.18, 0.08, 0.04)
    ent_c_init: float = 0.002
    ent_m_init: float = 0.012
    ent_c_bounds: tuple[float, float] = (2e-5, 0.015)
    ent_m_bounds: tuple[float, float] = (5e-4, 0.050)
    ent_dual_lr: float = 0.03

    # Warmup / hard-seed / KL brake thresholds
    warmup_exit_wr: float = 0.40
    hard_seed_unlock_wr: float = 0.65
    hard_seed_prob: float = 0.30
    auto_ban_prob_explore: float = 0.20
    kl_brake_thresh: float = 0.020
    clip_brake_thresh: float = 0.12


class AdaptivePhaseScheduler:
    """Drop-in event-driven scheduler with full checkpoint state_dict persistence."""

    PHASES = ("P0_WARMUP", "P1_EXPLORE", "P2_CLEAN_CONSOLIDATE", "P3_POLISH_LADDER", "DONE")

    def __init__(self, cfg: PhaseConfig | None = None, start_phase: str = "P0_WARMUP") -> None:
        self.cfg = cfg or PhaseConfig()
        assert start_phase in self.PHASES[:-1], f"Invalid start_phase: {start_phase}"
        self.phase: str = start_phase
        self.batch_idx: int = 0 if start_phase in ("P0_WARMUP", "P1_EXPLORE") else len(self.cfg.batch_stages) - 1
        self.explore_lr_idx: int = 0
        self.polish_lr_idx: int = 0

        # Stage dwell & plateau state
        self.stage_enter_steps: int = 0
        self.stage_enter_upd: int = 0
        self.stage_enter_win_wr: float = -1.0
        self.wr_hist: deque[float] = deque(maxlen=self.cfg.window_size)
        self.floor_hist: deque[float] = deque(maxlen=self.cfg.window_size)
        self.boss_hist: deque[float] = deque(maxlen=self.cfg.window_size)
        self.best_win_wr: float = -1.0
        self.best_win_floor: float = -1.0
        self.best_win_boss: float = -1.0
        self.evals_no_improve: int = 0
        self.consecutive_flat_polish_rungs: int = 0
        self.last_eval_wr: float = 0.0

        # SAC-style Target Entropy dual variables (log-space)
        self.log_ent_c: float = math.log(max(1e-7, self.cfg.ent_c_init))
        self.log_ent_m: float = math.log(max(1e-7, self.cfg.ent_m_init))

        # KL safety brake
        self.high_kl_streak: int = 0
        self.low_kl_streak: int = 0
        self.kl_brake_active: bool = False

    def _phase_idx(self) -> int:
        return min(3, self.PHASES.index(self.phase))

    def _reset_plateau(self, global_steps: int, upd: int, keep_wr_anchor: bool = False) -> None:
        cur_win_wr = (sum(self.wr_hist) / len(self.wr_hist)) if self.wr_hist else self.last_eval_wr
        self.stage_enter_steps = int(global_steps)
        self.stage_enter_upd = int(upd)
        self.stage_enter_win_wr = float(cur_win_wr)
        if not keep_wr_anchor:
            self.wr_hist.clear()
            self.floor_hist.clear()
            self.boss_hist.clear()
            self.best_win_wr = -1.0
            self.best_win_floor = -1.0
            self.best_win_boss = -1.0
        self.evals_no_improve = 0

    def get_batch_and_lr(self, upd: int, global_steps: int) -> tuple[int, float, int, int]:
        batch = self.cfg.batch_stages[min(self.batch_idx, len(self.cfg.batch_stages) - 1)]
        if self.phase == "P0_WARMUP":
            lr = self.cfg.explore_lrs[0]
            lr_idx = 0
        elif self.phase == "P1_EXPLORE":
            lr_idx = min(self.explore_lr_idx, len(self.cfg.explore_lrs) - 1)
            lr = self.cfg.explore_lrs[lr_idx]
        elif self.phase == "P2_CLEAN_CONSOLIDATE":
            lr_idx = len(self.cfg.explore_lrs)
            lr = self.cfg.consolidate_lr
        else:
            p_idx = min(self.polish_lr_idx, len(self.cfg.polish_lrs) - 1)
            lr_idx = len(self.cfg.explore_lrs) + 1 + p_idx
            lr = self.cfg.polish_lrs[p_idx]

        # Short warmup on startup or P1 -> P2 distribution shift
        since_enter = max(0, int(upd) - self.stage_enter_upd)
        if self.cfg.lr_warmup_updates > 0 and since_enter < self.cfg.lr_warmup_updates and self.phase in ("P0_WARMUP", "P2_CLEAN_CONSOLIDATE"):
            frac = (since_enter + 1) / float(self.cfg.lr_warmup_updates)
            lr = lr * (0.1 + 0.9 * frac)

        if self.kl_brake_active:
            lr *= 0.7
        return int(batch), float(lr), int(self.batch_idx), int(lr_idx)

    def get_env_controls(self) -> dict[str, float]:
        """Returns current adaptive environment & entropy knobs."""
        ent_c = math.exp(self.log_ent_c)
        ent_m = math.exp(self.log_ent_m)
        is_final_polish = (self.phase == "P3_POLISH_LADDER" and self.polish_lr_idx >= len(self.cfg.polish_lrs) - 1)
        if self.phase == "P0_WARMUP":
            auto_ban = 0.0
            hard_seed = 0.0
            warmup_inj = 0.15
        elif self.phase == "P1_EXPLORE":
            auto_ban = self.cfg.auto_ban_prob_explore
            hard_seed = self.cfg.hard_seed_prob if self.last_eval_wr >= self.cfg.hard_seed_unlock_wr else 0.0
            warmup_inj = 0.0
        elif self.phase == "P2_CLEAN_CONSOLIDATE":
            auto_ban = 0.0
            hard_seed = self.cfg.hard_seed_prob if self.last_eval_wr >= self.cfg.hard_seed_unlock_wr else 0.0
            warmup_inj = 0.0
        else:
            auto_ban = 0.0
            # Final lowest-LR rung sets hard_seed=0.0 for unbiased V_win calibration!
            hard_seed = 0.0 if is_final_polish else (0.5 * self.cfg.hard_seed_prob)
            warmup_inj = 0.0
        return {
            "ent_coef_combat": float(ent_c),
            "ent_coef_macro": float(ent_m),
            "auto_ban_prob": float(auto_ban),
            "hard_seed_prob": float(hard_seed),
            "warmup_inject_prob": float(warmup_inj),
            "should_stop": 1.0 if self.phase == "DONE" else 0.0,
        }

    def on_update_stats(self, ent_combat: float, ent_macro: float, kl: float, clip_frac: float) -> str:
        """Called every PPO update: updates SAC target entropy duals & KL safety brake."""
        p_idx = self._phase_idx()
        tc = self.cfg.ent_target_combat[p_idx]
        tm = self.cfg.ent_target_macro[p_idx]

        # Dual ascent: if observed entropy < target, raise ent_coef; if > target, lower ent_coef
        err_c = max(-0.25, min(0.25, tc - float(ent_combat)))
        err_m = max(-0.25, min(0.25, tm - float(ent_macro)))
        self.log_ent_c = max(
            math.log(self.cfg.ent_c_bounds[0]),
            min(math.log(self.cfg.ent_c_bounds[1]), self.log_ent_c + self.cfg.ent_dual_lr * err_c),
        )
        self.log_ent_m = max(
            math.log(self.cfg.ent_m_bounds[0]),
            min(math.log(self.cfg.ent_m_bounds[1]), self.log_ent_m + self.cfg.ent_dual_lr * err_m),
        )

        msg = ""
        if kl > self.cfg.kl_brake_thresh or clip_frac > self.cfg.clip_brake_thresh:
            self.high_kl_streak += 1
            self.low_kl_streak = 0
            if not self.kl_brake_active and self.high_kl_streak >= 20:
                self.kl_brake_active = True
                msg = f"KL_BRAKE ON (kl={kl:.4f}, clip={clip_frac*100:.1f}%) -> LR x0.7"
        else:
            self.high_kl_streak = 0
            self.low_kl_streak += 1
            if self.kl_brake_active and self.low_kl_streak >= 50:
                self.kl_brake_active = False
                msg = "KL_BRAKE OFF (50 stable updates)"
        return msg

    def on_eval(
        self,
        eval_wr: float,
        eval_avg_floor: float,
        boss_pwr: float,
        global_steps: int,
        upd: int,
    ) -> str:
        """Called on every periodic eval: evaluates dual-metric plateau and advances FSM."""
        self.last_eval_wr = float(eval_wr)
        self.wr_hist.append(float(eval_wr))
        self.floor_hist.append(float(eval_avg_floor))
        self.boss_hist.append(float(boss_pwr))

        if self.phase == "DONE":
            return ""

        if self.phase == "P0_WARMUP":
            if eval_wr >= self.cfg.warmup_exit_wr:
                self.phase = "P1_EXPLORE"
                self._reset_plateau(global_steps, upd)
                return f"FSM P0_WARMUP -> P1_EXPLORE (eval_wr={eval_wr*100:.2f}%)"
            return ""

        if len(self.wr_hist) < self.cfg.window_size:
            return ""

        w_wr = sum(self.wr_hist) / len(self.wr_hist)
        w_fl = sum(self.floor_hist) / len(self.floor_hist)
        w_bs = sum(self.boss_hist) / len(self.boss_hist)

        improved = False
        if w_wr >= self.best_win_wr + self.cfg.min_delta_wr:
            self.best_win_wr = w_wr
            improved = True
        if w_fl >= self.best_win_floor + self.cfg.min_delta_floor:
            self.best_win_floor = w_fl
            improved = True
        if w_bs >= self.best_win_boss + self.cfg.min_delta_boss:
            self.best_win_boss = w_bs
            improved = True

        if improved:
            self.evals_no_improve = 0
            return ""

        dwell = int(global_steps) - self.stage_enter_steps
        min_dwell = (
            self.cfg.consolidate_min_dwell_steps
            if self.phase == "P2_CLEAN_CONSOLIDATE"
            else (self.cfg.polish_min_dwell_steps if self.phase == "P3_POLISH_LADDER" else self.cfg.min_dwell_steps)
        )
        if dwell < min_dwell:
            return ""

        self.evals_no_improve += 1
        if self.evals_no_improve < self.cfg.patience:
            return ""

        # Plateau confirmed! Advance current stage cleanly.
        if self.phase == "P1_EXPLORE":
            if self.batch_idx + 1 < len(self.cfg.batch_stages):
                self.batch_idx += 1
                self._reset_plateau(global_steps, upd, keep_wr_anchor=True)
                return f"FSM P1_EXPLORE Plateau -> BatchDoubled to {self.cfg.batch_stages[self.batch_idx]}"
            if self.explore_lr_idx + 1 < len(self.cfg.explore_lrs):
                self.explore_lr_idx += 1
                self._reset_plateau(global_steps, upd, keep_wr_anchor=True)
                return f"FSM P1_EXPLORE Plateau -> LRHalved to {self.cfg.explore_lrs[self.explore_lr_idx]:.2e}"
            self.phase = "P2_CLEAN_CONSOLIDATE"
            self._reset_plateau(global_steps, upd, keep_wr_anchor=False)
            return f"FSM P1_EXPLORE -> P2_CLEAN_CONSOLIDATE (clean dist, lr={self.cfg.consolidate_lr:.2e})"

        if self.phase == "P2_CLEAN_CONSOLIDATE":
            self.phase = "P3_POLISH_LADDER"
            self.polish_lr_idx = 0
            self.consecutive_flat_polish_rungs = 0
            self._reset_plateau(global_steps, upd, keep_wr_anchor=True)
            return f"FSM P2_CLEAN_CONSOLIDATE -> P3_POLISH_LADDER (lr={self.cfg.polish_lrs[0]:.2e})"

        if self.phase == "P3_POLISH_LADDER":
            gain = self.best_win_wr - self.stage_enter_win_wr
            if gain < self.cfg.stop_min_delta_wr:
                self.consecutive_flat_polish_rungs += 1
            else:
                self.consecutive_flat_polish_rungs = 0

            if self.polish_lr_idx + 1 < len(self.cfg.polish_lrs):
                self.polish_lr_idx += 1
                self._reset_plateau(global_steps, upd, keep_wr_anchor=True)
                hs_note = " (hard_seed=0)" if self.polish_lr_idx == len(self.cfg.polish_lrs) - 1 else ""
                return f"FSM P3_POLISH Plateau (gain={gain*100:+.2f}pp) -> LR={self.cfg.polish_lrs[self.polish_lr_idx]:.2e}{hs_note}"

            if self.consecutive_flat_polish_rungs >= 2 or gain < self.cfg.stop_min_delta_wr:
                self.phase = "DONE"
                return f"FSM P3_POLISH Converged at min_lr (gain={gain*100:+.2f}pp) -> AUTO-STOP"
            # Still gaining at min_lr! Keep running another dwell window instead of prematurely stopping!
            self._reset_plateau(global_steps, upd, keep_wr_anchor=True)
            return f"FSM P3_POLISH Still improving at min_lr (gain={gain*100:+.2f}pp) -> Extending min_lr hold"

        return ""

    def state_dict(self) -> dict[str, Any]:
        return {
            "phase": self.phase,
            "batch_idx": self.batch_idx,
            "explore_lr_idx": self.explore_lr_idx,
            "polish_lr_idx": self.polish_lr_idx,
            "stage_enter_steps": self.stage_enter_steps,
            "stage_enter_upd": self.stage_enter_upd,
            "stage_enter_win_wr": self.stage_enter_win_wr,
            "wr_hist": list(self.wr_hist),
            "floor_hist": list(self.floor_hist),
            "boss_hist": list(self.boss_hist),
            "best_win_wr": self.best_win_wr,
            "best_win_floor": self.best_win_floor,
            "best_win_boss": self.best_win_boss,
            "evals_no_improve": self.evals_no_improve,
            "consecutive_flat_polish_rungs": self.consecutive_flat_polish_rungs,
            "last_eval_wr": self.last_eval_wr,
            "log_ent_c": self.log_ent_c,
            "log_ent_m": self.log_ent_m,
            "high_kl_streak": self.high_kl_streak,
            "low_kl_streak": self.low_kl_streak,
            "kl_brake_active": self.kl_brake_active,
        }

    def load_state_dict(self, sd: dict[str, Any]) -> None:
        self.phase = str(sd.get("phase", self.phase))
        self.batch_idx = int(sd.get("batch_idx", self.batch_idx))
        self.explore_lr_idx = int(sd.get("explore_lr_idx", self.explore_lr_idx))
        self.polish_lr_idx = int(sd.get("polish_lr_idx", self.polish_lr_idx))
        self.stage_enter_steps = int(sd.get("stage_enter_steps", 0))
        self.stage_enter_upd = int(sd.get("stage_enter_upd", 0))
        self.stage_enter_win_wr = float(sd.get("stage_enter_win_wr", -1.0))
        self.wr_hist = deque(sd.get("wr_hist", []), maxlen=self.cfg.window_size)
        self.floor_hist = deque(sd.get("floor_hist", []), maxlen=self.cfg.window_size)
        self.boss_hist = deque(sd.get("boss_hist", []), maxlen=self.cfg.window_size)
        self.best_win_wr = float(sd.get("best_win_wr", -1.0))
        self.best_win_floor = float(sd.get("best_win_floor", -1.0))
        self.best_win_boss = float(sd.get("best_win_boss", -1.0))
        self.evals_no_improve = int(sd.get("evals_no_improve", 0))
        self.consecutive_flat_polish_rungs = int(sd.get("consecutive_flat_polish_rungs", 0))
        self.last_eval_wr = float(sd.get("last_eval_wr", 0.0))
        self.log_ent_c = float(sd.get("log_ent_c", self.log_ent_c))
        self.log_ent_m = float(sd.get("log_ent_m", self.log_ent_m))
        self.high_kl_streak = int(sd.get("high_kl_streak", 0))
        self.low_kl_streak = int(sd.get("low_kl_streak", 0))
        self.kl_brake_active = bool(sd.get("kl_brake_active", False))
