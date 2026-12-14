"""Strict No-S/L Batched Hybrid PIMC-DAG-MCTS Combat Planner Evaluator for STS2 v3.1."""
from __future__ import annotations

import argparse
import collections
import ctypes
import json
import math
import os
import sys
import time
from dataclasses import asdict, dataclass
from pathlib import Path
from typing import Any

import numpy as np
import torch
import torch.nn.functional as F

ROOT = Path(__file__).resolve().parents[3]
if str(ROOT / "python") not in sys.path:
    sys.path.insert(0, str(ROOT / "python"))

from sts2.env.schema import (
    CSEM_END_TURN,
    CSEM_PLAY_CARD_SELF,
    CSEM_PLAY_CARD_TARGET,
    ENT_OFF_MONSTER,
    OBS_PREFIX_TOKENS,
    TOK_ENEMY,
    TOK_HAND_CARD,
)
from sts2.env.search_env import ObsBuffersV3, load_search_v3_lib
from sts2.env.vec_env import CHARACTER_MODE_MAP, validate_ckpt_character
from sts2.eval.autopsy import parse_generated_ids
from sts2.model.transformer import load_v3_checkpoint


@dataclass
class SearchSpecV3:
    name: str
    trigger: str = "none"         # "none", "boss", "sel", "all", "boss_elite", "act3_or_boss", "uncertain", "sel_tiered"
    p_thresh: float = 0.85
    boss_p_cap: float = 1.0       # >=1.0 means uncapped Boss search; <1.0 caps Boss search at top1_prob < boss_p_cap
    elite_p_thresh: float = 0.0   # Used by "sel_tiered": search rk==1 Elites when top1_prob < max(p_thresh, elite_p_thresh)
    n_worlds: int = 0             # 0 = 0-ply greedy
    sims_per_world: int = 0
    leaf_value: str = "v_win"     # "v_win", "v_combat", "blend", "v_win_hp"
    leaf_priv: int = 0            # 0 = public leaf critic, 1 = determinized-world leaf critic (Strict No-S/L!)
    c_puct: float = 1.0
    fpu_reduction: float = 0.03
    fpu_root_reduction: float = 0.0
    q_scale_floor: float = 0.05
    use_q_norm: int = 1
    prior_temp: float = 1.25
    w_mile: float = 0.0
    w_hp: float = 0.0             # Automatically 0.05 when leaf_value == "v_win_hp" if left 0.0
    gamma_turn: float = 0.9995
    select_mode: int = 2
    select_param: float = 0.005
    # Hybrid C++20 Planner toggles (all independently ablatable!)
    use_tt: int = 0
    use_lethal: int = 0
    use_loop_ff: int = 0
    micro_tiebreak: float = 0.0
    use_turn_beam: int = 0
    lethal_max_nodes: int = 384
    turn_beam_width: int = 8
    # Pure-NN Secondary aux_hp Tie-Break (lexicographic within primary Q band)
    hp_tb_band: float = 0.0
    hp_tb_margin: float = 0.015
    hp_tb_min_v: float = 0.60
    # MCTS v4/v5 Pruning, Reuse, Early-Stop, Auto-Chain & Better-Eval toggles (all independently ablatable!)
    use_dom_prune: int = 0
    use_tree_reuse: int = 0
    early_stop_min_sims: int = 0
    ext_sims_per_world: int = 0
    relic_scale: float = 0.0
    use_auto_chain: int = 0
    danger_v_thresh: float = 0.72
    potion_prior_floor: float = 0.0
    boss_base_sims: int = 0
    boss_ext_sims: int = 0
    macro_1ply_kl: float = 0.0      # >0 enables Strict No-S/L 1-Ply Deterministic Macro Critic Lookahead!
    use_zero_death: int = 0         # MCTS v9: 0%-FP Exact Zero-Death Lethal-Incoming Survival Guard
    use_final_lethal: int = 0       # MCTS v9: Exact 1-turn Final-Boss Lethal Solver (incl. potions!)
    use_lethal_upgrade: int = 0     # MCTS v9: Post-Decision 0-HP-Loss Carry-Over Relic & Meta Lethal Upgrader
    max_eot_depth: int = 0          # MCTS v10: Anti-Clairvoyance Cross-Turn Horizon Cap (0=unlimited, 1=Turn t+1 leaf)
    boss_max_eot_depth: int = -1    # MCTS v10: Separate Boss horizon cap (-1=inherit, 0=unlimited, 1/2=cap)

    @property
    def total_sims(self) -> int:
        return 0 if self.trigger == "none" else (self.n_worlds * self.sims_per_world)

    @property
    def eff_w_hp(self) -> float:
        if self.leaf_value == "v_win_hp":
            return self.w_hp if self.w_hp != 0.0 else 0.05
        return self.w_hp


class MicroPlayTracker:
    """Fast, exact combat micro-play & 4-Boss death diagnostic tracker matching autopsy_v3.py."""

    def __init__(self) -> None:
        ids = parse_generated_ids(ROOT / "cpp/include/sts2/core/generated_ids.hpp")
        self.card_names = ids["CardId"]
        self.mon_names = ids["MonsterId"]
        self.pwr_names = ids["PowerId"]
        name_to_card = {v: k for k, v in self.card_names.items()}
        name_to_pwr = {v: k for k, v in self.pwr_names.items()}

        self.SLOW_PWR = name_to_pwr.get("SLOW_POWER", -1)
        self.RAGE_CID = name_to_card.get("RAGE", -1)
        self.JUGG_CID = name_to_card.get("JUGGERNAUT", -1)
        self.VULN_CIDS = {
            name_to_card.get(x, -1)
            for x in (
                "BASH", "SHOCKWAVE", "UPPERCUT", "THUNDERCLAP", "TREMBLE", "DOMINATE",
                "ASSASSINATE", "EXPOSE",
                "WAH_TOUCH", "HOBBLING_SHOT", "UPROOT", "NAIL", "THE_EMPRESS",
                "FEAR", "HIGH_FIVE", "PUTREFY",
                "FALLING_STAR", "KNOW_THY_PLACE", "METEOR_SHOWER", "COMET",
                "BEAM_CELL",
            )
        }
        self.VULN_CIDS.discard(-1)
        self.KEY_POWERS = {
            name_to_card.get(x, -1)
            for x in (
                "JUGGERNAUT", "FEEL_NO_PAIN", "DARK_EMBRACE", "BARRICADE", "DEMON_FORM",
                "INFLAME", "CORRUPTION", "CRIMSON_MANTLE", "METALLICIZE", "EVOLVE", "FIRE_BREATHING",
                "ACCURACY", "AFTERIMAGE", "ENVENOM", "FAN_OF_KNIVES", "FOOTWORK", "NOXIOUS_FUMES",
                "PHANTOM_BLADES", "ACCELERANT", "TOOLS_OF_THE_TRADE", "WELL_LAID_PLANS", "WRAITH_FORM",
                "QUIVER", "ARCHERY", "HONING", "SERRATED_ARROWS", "EXPLOSIVE_ARROWS",
                "ECSTASY", "SIMPLETON",
                "HIDDEN_ROOTS", "ALL_IS_WELL", "MYTHIC_FORM", "SONG_PATH", "VIOLENT_CHORD", "TUNE",
                "MOTIF", "LOST_LUTE", "LULLABY", "YAH",
                "CALCIFY", "CALL_OF_THE_VOID", "COUNTDOWN", "DANSE_MACABRE", "DEMESNE",
                "DEVOUR_LIFE", "HAUNT", "LETHALITY", "NECRO_MASTERY",
                "NEUROSURGE", "PAGESTORM", "REAPER_FORM", "SENTRY_MODE", "SHROUD",
                "SLEIGHT_OF_FLESH", "SPIRIT_OF_ASH", "FORBIDDEN_GRIMOIRE",
                "ARSENAL", "BLACK_HOLE", "CHILD_OF_THE_STARS", "FURNACE", "GENESIS",
                "MONARCHS_GAZE", "NEUTRON_AEGIS", "ORBIT", "PALE_BLUE_DOT", "PARRY",
                "PILLAR_OF_CREATION", "ROYALTIES", "SEEKING_EDGE", "SPECTRUM_SHIFT",
                "SWORD_SAGE", "THE_SEALED_THRONE", "TYRANNY", "VOID_FORM",
                "BIASED_COGNITION", "BUFFER", "BULK_UP", "CAPACITOR", "CONSUMING_SHADOW", "COOLANT",
                "CREATIVE_AI", "DEFRAGMENT", "ECHO_FORM", "FERAL", "HAILSTORM", "ITERATION",
                "LOOP", "MACHINE_LEARNING", "SMOKESTACK", "SPINNER", "STORM", "SUBROUTINE",
                "THUNDER", "TRASH_TO_TREASURE",
            )
        }
        self.KEY_POWERS.discard(-1)

        # Fast LUT for entity IDs in [0..1279]
        self.lut = np.zeros(1280, dtype=np.uint8)
        if 0 <= self.RAGE_CID < 1280:
            self.lut[self.RAGE_CID] |= 1
        if 0 <= self.JUGG_CID < 1280:
            self.lut[self.JUGG_CID] |= 2
        for c in self.VULN_CIDS:
            if 0 <= c < 1280:
                self.lut[c] |= 4
        for c in self.KEY_POWERS:
            if 0 <= c < 1280:
                self.lut[c] |= 8

        self.reset()

    def reset(self) -> None:
        self.total_combat_turns = 0
        self.end_turn_with_0cost = 0
        self.end_turn_with_0cost_clean = 0
        self.slow_opp_turns = 0
        self.slow_atk_before_skill = 0
        self.jugg_rage_opp = 0
        self.rage_before_jugg = 0
        self.atk_before_jugg_opp = 0
        self.atk_before_jugg = 0
        self.atk_before_power_opp = 0
        self.atk_before_power = 0
        self.atk_before_vuln_opp = 0
        self.atk_before_vuln = 0

        self.death_by_act: collections.Counter[int] = collections.Counter()
        self.death_by_encounter: collections.Counter[str] = collections.Counter()
        self.boss4_deaths: dict[str, int] = {
            "QUEEN": 0,
            "AEONGLASS": 0,
            "THE_KIN": 0,
            "TEST_SUBJECT": 0,
        }

    def record_step_batch(self, obs_cpu: dict[str, torch.Tensor], acts_np: np.ndarray, n_act: int) -> None:
        """Exact fast vectorized filter + targeted inspection of combat micro-play decisions."""
        is_m = obs_cpu["is_macro"][:n_act].numpy()
        cbt_locs = np.flatnonzero(is_m == 0)
        if cbt_locs.size == 0:
            return

        csem = obs_cpu["cand_sem"][:n_act].numpy()
        chosen_sems = csem[cbt_locs, acts_np[cbt_locs]]

        end_mask = chosen_sems == CSEM_END_TURN
        play_mask = (chosen_sems == CSEM_PLAY_CARD_SELF) | (chosen_sems == CSEM_PLAY_CARD_TARGET)

        if not (end_mask.any() or play_mask.any()):
            return

        cm = obs_cpu["cand_mask"][:n_act].numpy()
        csrc = obs_cpu["cand_src"][:n_act].numpy()
        at = obs_cpu["act_types"][:n_act].numpy()
        ae = obs_cpu["act_eids"][:n_act].numpy()
        af = obs_cpu["act_feats"][:n_act].numpy()
        epwr = obs_cpu["e_pwr_ids"][:n_act].numpy()
        epwra = obs_cpu["e_pwr_amts"][:n_act].numpy()
        glob = obs_cpu["globals"][:n_act].numpy()

        # 1. EndTurn with 0-cost playable
        if end_mask.any():
            end_rows = cbt_locs[end_mask]
            self.total_combat_turns += int(end_rows.size)
            for i in end_rows:
                valid_c = np.flatnonzero(cm[i] > 0)
                has_0cost = False
                for k in valid_c:
                    sk = int(csem[i, k])
                    if sk in (CSEM_PLAY_CARD_SELF, CSEM_PLAY_CARD_TARGET):
                        sidx = int(csrc[i, k]) - OBS_PREFIX_TOKENS
                        if 0 <= sidx < at.shape[1] and at[i, sidx] == TOK_HAND_CARD:
                            cost = float(af[i, sidx, 3]) * 5.0
                            is_sc = af[i, sidx, 10] > 0.5
                            costs_stars_or_x = (af[i, sidx, 22] < -0.01) or (af[i, sidx, 23] < -0.5) or (af[i, sidx, 23] > 0.5)
                            if cost <= 0.01 and not is_sc and not costs_stars_or_x:
                                has_0cost = True
                                break
                if has_0cost:
                    self.end_turn_with_0cost += 1
                    has_slow = bool(np.any((epwr[i] == self.SLOW_PWR) & (epwra[i] > 0)))
                    pw_warn = bool(glob[i, 124] > 0.5)
                    if not has_slow and not pw_warn:
                        self.end_turn_with_0cost_clean += 1

        # 2. Card-play ordering checks (only inspect rows that have SLOW or any watched card in active tokens!)
        if play_mask.any():
            play_rows = cbt_locs[play_mask]
            # Vectorized pre-filter: rows with SLOW enemy OR any hand token with LUT != 0
            ae_p = np.clip(ae[play_rows], 0, 1279)
            hand_m = at[play_rows] == TOK_HAND_CARD
            has_watched = (self.lut[ae_p] * hand_m).any(axis=1)
            has_slow_arr = ((epwr[play_rows] == self.SLOW_PWR) & (epwra[play_rows] > 0)).any(axis=(1, 2))
            cand_rows = play_rows[has_watched | has_slow_arr]

            for i in cand_rows:
                c = int(acts_np[i])
                valid_c = np.flatnonzero(cm[i] > 0)
                playable_cards: dict[int, tuple[int, bool, bool, bool]] = {}
                for k in valid_c:
                    sk = int(csem[i, k])
                    if sk in (CSEM_PLAY_CARD_SELF, CSEM_PLAY_CARD_TARGET):
                        sidx = int(csrc[i, k]) - OBS_PREFIX_TOKENS
                        if 0 <= sidx < at.shape[1] and at[i, sidx] == TOK_HAND_CARD:
                            cid = int(ae[i, sidx])
                            is_atk = af[i, sidx, 7] > 0.5
                            is_skl = af[i, sidx, 8] > 0.5
                            is_pwr = af[i, sidx, 9] > 0.5
                            playable_cards[sidx] = (cid, is_atk, is_skl, is_pwr)

                chosen_sidx = int(csrc[i, c]) - OBS_PREFIX_TOKENS
                if chosen_sidx not in playable_cards:
                    continue
                ch_cid, ch_atk, _, _ = playable_cards[chosen_sidx]
                has_slow = bool(np.any((epwr[i] == self.SLOW_PWR) & (epwra[i] > 0)))

                if has_slow:
                    if any(v[1] for v in playable_cards.values()) and any(v[2] for v in playable_cards.values()):
                        self.slow_opp_turns += 1
                        if ch_atk:
                            self.slow_atk_before_skill += 1

                p_cids = {v[0] for v in playable_cards.values()}
                if self.RAGE_CID in p_cids and self.JUGG_CID in p_cids:
                    self.jugg_rage_opp += 1
                    if ch_cid == self.RAGE_CID:
                        self.rage_before_jugg += 1

                if self.JUGG_CID in p_cids and any(v[1] for v in playable_cards.values()):
                    self.atk_before_jugg_opp += 1
                    if ch_atk:
                        self.atk_before_jugg += 1

                if (p_cids & self.KEY_POWERS) and any(v[1] for v in playable_cards.values()):
                    self.atk_before_power_opp += 1
                    if ch_atk:
                        self.atk_before_power += 1

                if (p_cids & self.VULN_CIDS) and any(v[1] and (v[0] not in self.VULN_CIDS) for v in playable_cards.values()):
                    self.atk_before_vuln_opp += 1
                    if ch_atk and (ch_cid not in self.VULN_CIDS):
                        self.atk_before_vuln += 1

    def record_death(self, pre_at_row: np.ndarray, pre_ae_row: np.ndarray, act_r: int) -> None:
        self.death_by_act[int(act_r)] += 1
        en_slots = np.flatnonzero(pre_at_row == TOK_ENEMY)
        en_names = sorted(
            self.mon_names.get(int(pre_ae_row[s]) - ENT_OFF_MONSTER, f"M{pre_ae_row[s]}")
            for s in en_slots
        )
        enc_key = " + ".join(en_names) if en_names else "NON_COMBAT_OR_EVENT"
        self.death_by_encounter[enc_key] += 1

        en_set = set(en_names)
        if en_set & {"QUEEN", "TORCH_HEAD_AMALGAM"}:
            self.boss4_deaths["QUEEN"] += 1
        elif "AEONGLASS" in en_set:
            self.boss4_deaths["AEONGLASS"] += 1
        elif en_set & {"KIN_FOLLOWER", "KIN_PRIEST"}:
            self.boss4_deaths["THE_KIN"] += 1
        elif "TEST_SUBJECT" in en_set:
            self.boss4_deaths["TEST_SUBJECT"] += 1

    def summary(self) -> dict[str, Any]:
        return {
            "death_by_act": {str(k): int(v) for k, v in sorted(self.death_by_act.items())},
            "boss4_deaths": dict(self.boss4_deaths),
            "boss4_total": int(sum(self.boss4_deaths.values())),
            "death_top_encounters": self.death_by_encounter.most_common(15),
            "total_combat_turns": int(self.total_combat_turns),
            "end_turn_with_0cost": int(self.end_turn_with_0cost),
            "end_turn_with_0cost_rate": self.end_turn_with_0cost / max(1, self.total_combat_turns),
            "end_turn_with_0cost_clean": int(self.end_turn_with_0cost_clean),
            "end_turn_with_0cost_clean_rate": self.end_turn_with_0cost_clean / max(1, self.total_combat_turns),
            "slow_opp_turns": int(self.slow_opp_turns),
            "slow_atk_before_skill": int(self.slow_atk_before_skill),
            "slow_atk_before_skill_rate": self.slow_atk_before_skill / max(1, self.slow_opp_turns),
            "jugg_rage_opp": int(self.jugg_rage_opp),
            "rage_before_jugg": int(self.rage_before_jugg),
            "rage_before_jugg_rate": self.rage_before_jugg / max(1, self.jugg_rage_opp),
            "atk_before_jugg_opp": int(self.atk_before_jugg_opp),
            "atk_before_jugg": int(self.atk_before_jugg),
            "atk_before_jugg_rate": self.atk_before_jugg / max(1, self.atk_before_jugg_opp),
            "atk_before_power_opp": int(self.atk_before_power_opp),
            "atk_before_power": int(self.atk_before_power),
            "atk_before_power_rate": self.atk_before_power / max(1, self.atk_before_power_opp),
            "atk_before_vuln_opp": int(self.atk_before_vuln_opp),
            "atk_before_vuln": int(self.atk_before_vuln),
            "atk_before_vuln_rate": self.atk_before_vuln / max(1, self.atk_before_vuln_opp),
        }


class SearchEvaluatorV3:
    def __init__(
        self,
        ckpt_path: str | Path,
        device: torch.device,
        use_ema: bool = False,
        use_bf16: bool = True,
        lib_path: str | None = None,
    ) -> None:
        self.device = device
        self.amp_dtype = torch.bfloat16 if (use_bf16 and device.type == "cuda") else None
        self.lib = load_search_v3_lib(lib_path)

        dims_c = (ctypes.c_int32 * 20)()
        self.lib.s3_get_schema_dims(dims_c)
        keys = [
            "global_f", "global_tokens", "pooled_slots", "max_active", "seq_len",
            "token_f", "relic_bits", "max_deck_bag", "max_relic_bag", "max_powers",
            "max_enemies", "power_vocab", "max_cands", "cand_f", "entity_vocab",
            "token_type_vocab", "cand_sem_vocab", "priv_global_f", "priv_max_tokens", "priv_tok_f",
        ]
        self.dims = {k: int(dims_c[i]) for i, k in enumerate(keys)}

        self.model, self.ckpt = load_v3_checkpoint(Path(ckpt_path), device, use_ema=use_ema)
        self.use_ema = use_ema
        self.weight_key = "ema_model" if (use_ema and "ema_model" in self.ckpt) else "model"
        ckpt_args = self.ckpt.get("args") or {}
        is_v4_arch = bool(getattr(self.model.cfg, "use_full_entity_seq", False))
        self.map_dag_v32 = bool(ckpt_args.get("map_dag_v32", is_v4_arch))
        self.allow_cross_class = bool(ckpt_args.get("allow_cross_class", is_v4_arch))

    @torch.no_grad()
    def _forward_obs_impl(
        self,
        buf: ObsBuffersV3,
        n: int,
        leaf_value: str,
        w_mile: float = 0.0,
        w_hp: float = 0.0,
        use_priv: bool = False,
        is_combat_end: torch.Tensor | None = None,
        leaf_hp_frac: torch.Tensor | None = None,
        return_hp: bool = False,
    ) -> tuple[torch.Tensor, torch.Tensor, torch.Tensor | None]:
        """
        Single batched GPU forward pass on `buf[:n]` with zero-scale-mismatch value alignment:
          - For `is_combat_end == 1` (post-combat macro or Boss 1 -> Boss 2 transition):
            ALWAYS uses public `v_win(s_post_combat)` (has_priv=0) + optional `w_mile * v_mile` + `w_hp * realized_hp_frac`!
          - For in-combat states (`is_combat_end == 0` or None):
            * `v_win`:    `v_win`
            * `v_combat`: `v_combat` (whose late-training target is exact `V_win(post_combat)` on win, `0.0` on loss!)
            * `blend`:    `0.5 * v_win + 0.5 * v_combat`
            * `v_win_hp`: `v_win + w_hp * sigmoid(aux_hp_logit)`
        """
        if use_priv and buf.with_priv:
            hp_mask = (is_combat_end[:n] == 0).to(torch.float32) if is_combat_end is not None else None
            args = buf.to_device_args(n, use_priv=True, has_priv_mask=hp_mask)
        else:
            args = buf.to_device_args(n, use_priv=False)

        if self.amp_dtype is not None:
            with torch.autocast(device_type="cuda", dtype=self.amp_dtype):
                logits, vw_l, vm_l, vc_l, ahp_l = self.model(*args)
        else:
            logits, vw_l, vm_l, vc_l, ahp_l = self.model(*args)

        logits_f = logits.float()
        v_win = torch.sigmoid(vw_l.float())
        aux_hp = torch.sigmoid(ahp_l.float()) if (return_hp or leaf_value == "v_win_hp") else None

        if leaf_value == "v_win":
            val_cbt = v_win
        elif leaf_value == "v_combat":
            val_cbt = (F.softmax(vc_l.float(), dim=-1) * self.model.combat_support).sum(dim=-1)
        elif leaf_value == "blend":
            v_cmb = (F.softmax(vc_l.float(), dim=-1) * self.model.combat_support).sum(dim=-1)
            val_cbt = 0.5 * v_win + 0.5 * v_cmb
        elif leaf_value == "v_win_hp":
            assert aux_hp is not None
            val_cbt = v_win + float(w_hp) * aux_hp
        else:
            raise ValueError(f"Unknown leaf_value: {leaf_value!r}")

        if is_combat_end is not None:
            ce_gpu = is_combat_end[:n].to(self.device, non_blocking=True).ne(0)
            if ce_gpu.any():
                val_ce = v_win
                if w_hp != 0.0 and leaf_hp_frac is not None:
                    val_ce = val_ce + float(w_hp) * leaf_hp_frac[:n].to(self.device, non_blocking=True)
                val = torch.where(ce_gpu, val_ce, val_cbt)
                if return_hp and aux_hp is not None and leaf_hp_frac is not None:
                    aux_hp = torch.where(ce_gpu, leaf_hp_frac[:n].to(self.device, non_blocking=True), aux_hp)
            else:
                val = val_cbt
        else:
            val = val_cbt

        if w_mile != 0.0:
            v_mile = (F.softmax(vm_l.float(), dim=-1) * self.model.mile_support).sum(dim=-1)
            val = val + float(w_mile) * v_mile

        return logits_f, val, aux_hp

    @torch.no_grad()
    def forward_obs(
        self,
        buf: ObsBuffersV3,
        n: int,
        leaf_value: str,
        w_mile: float = 0.0,
        w_hp: float = 0.0,
        use_priv: bool = False,
        is_combat_end: torch.Tensor | None = None,
        leaf_hp_frac: torch.Tensor | None = None,
    ) -> tuple[torch.Tensor, torch.Tensor]:
        logits_f, val, _ = self._forward_obs_impl(
            buf, n, leaf_value, w_mile, w_hp, use_priv, is_combat_end, leaf_hp_frac, return_hp=False
        )
        return logits_f, val

    @torch.no_grad()
    def forward_obs_with_hp(
        self,
        buf: ObsBuffersV3,
        n: int,
        leaf_value: str,
        w_mile: float = 0.0,
        w_hp: float = 0.0,
        use_priv: bool = False,
        is_combat_end: torch.Tensor | None = None,
        leaf_hp_frac: torch.Tensor | None = None,
    ) -> tuple[torch.Tensor, torch.Tensor, torch.Tensor]:
        logits_f, val, aux_hp = self._forward_obs_impl(
            buf, n, leaf_value, w_mile, w_hp, use_priv, is_combat_end, leaf_hp_frac, return_hp=True
        )
        assert aux_hp is not None
        return logits_f, val, aux_hp

    def _select_search_mask(
        self,
        spec: SearchSpecV3,
        is_macro: np.ndarray,
        num_legal: np.ndarray,
        act: np.ndarray,
        room_kind: np.ndarray,
        top1_prob: np.ndarray,
        root_v: np.ndarray | None = None,
    ) -> np.ndarray:
        if spec.trigger == "none" or spec.n_worlds <= 0 or spec.sims_per_world <= 0:
            return np.zeros_like(is_macro, dtype=bool)
        base = (is_macro == 0) & (num_legal > 1)
        tr = spec.trigger
        if tr == "all":
            return base
        if tr == "boss":
            if spec.boss_p_cap < 1.0:
                return base & (room_kind == 2) & (top1_prob < spec.boss_p_cap)
            return base & (room_kind == 2)
        if tr == "boss_elite":
            return base & (room_kind >= 1)
        if tr == "act3_or_boss":
            return base & ((act == 3) | (room_kind == 2))
        if tr == "uncertain":
            return base & (top1_prob < spec.p_thresh)
        if tr == "sel":
            b_mask = (room_kind == 2) if spec.boss_p_cap >= 1.0 else ((room_kind == 2) & (top1_prob < spec.boss_p_cap))
            return base & ((top1_prob < spec.p_thresh) | b_mask)
        if tr == "sel_tiered":
            m0 = (room_kind == 0) & (top1_prob < spec.p_thresh)
            e_th = max(spec.p_thresh, spec.elite_p_thresh)
            m1 = (room_kind == 1) & (top1_prob < e_th)
            m2 = (room_kind == 2) if spec.boss_p_cap >= 1.0 else ((room_kind == 2) & (top1_prob < spec.boss_p_cap))
            return base & (m0 | m1 | m2)
        if tr == "sel_danger":
            dv = float(spec.danger_v_thresh)
            rv_low = (root_v < dv) if root_v is not None else np.zeros_like(is_macro, dtype=bool)
            rv_elite_low = (root_v < min(0.88, dv + 0.13)) if root_v is not None else np.zeros_like(is_macro, dtype=bool)
            m0 = (room_kind == 0) & ((top1_prob < spec.p_thresh) | rv_low)
            e_th = max(spec.p_thresh, spec.elite_p_thresh if spec.elite_p_thresh > 0.0 else 0.94)
            m1 = (room_kind == 1) & ((top1_prob < e_th) | rv_elite_low)
            m2 = (room_kind == 2) if spec.boss_p_cap >= 1.0 else ((room_kind == 2) & (top1_prob < spec.boss_p_cap))
            return base & (m0 | m1 | m2)
        raise ValueError(f"Unknown trigger: {tr!r}")

    def run_multi_seed(
        self,
        spec: SearchSpecV3,
        seeds: list[int],
        eps_per_seed: int = 512,
        n_envs: int = 256,
        ascension: int = 10,
        max_steps: int = 6000,
        search_seed_base: int = 424242,
        compact_active: bool = True,
        warmup: bool = True,
        character: str = "ironclad",
        audit_json_path: str | None = None,
    ) -> dict[str, Any]:
        """
        Run exact multi-seed evaluation matching `autopsy_v3.py` wave seeding:
          For each `base_seed` in `seeds`, wave `w` resets with `base_seed + w * 100003`.
        """
        lib = self.lib
        pin = self.device.type == "cuda"
        validate_ckpt_character(self.ckpt, character, ckpt_label="SearchEvaluatorV3 checkpoint", allow_subset=True)
        do_search = (spec.trigger != "none" and spec.n_worlds > 0 and spec.sims_per_world > 0)
        eff_w_hp = spec.eff_w_hp

        vec = lib.s3_vec_create(n_envs, seeds[0], ascension)
        if self.allow_cross_class and hasattr(lib, "s3_vec_set_allow_cross_class"):
            lib.s3_vec_set_allow_cross_class(vec, 1)
        if character != "ironclad":
            if character not in CHARACTER_MODE_MAP:
                raise ValueError(f"Unknown character {character!r}; expected one of {tuple(CHARACTER_MODE_MAP)}")
            lib.s3_vec_set_character(vec, CHARACTER_MODE_MAP[character])
        if self.map_dag_v32 and hasattr(lib, "s3_vec_set_map_dag_v32"):
            lib.s3_vec_set_map_dag_v32(vec, 1)
        main_buf = ObsBuffersV3(n_envs, self.dims, self.device, with_priv=False)
        tb_leaf_need = (n_envs * max(2, int(spec.turn_beam_width)) * min(4, max(1, int(spec.n_worlds)))) if (do_search and spec.use_turn_beam) else 1
        mac_leaf_need = (n_envs * 16) if spec.macro_1ply_kl > 0.0 else 1
        max_leaf_cap = max(1, n_envs * max(1, spec.n_worlds), tb_leaf_need, mac_leaf_need)
        leaf_buf = (
            ObsBuffersV3(max_leaf_cap, self.dims, self.device, with_priv=(spec.leaf_priv != 0))
            if (do_search or spec.macro_1ply_kl > 0.0)
            else None
        )

        if do_search:
            lib.s3_search_configure(
                vec,
                int(spec.n_worlds),
                int(spec.sims_per_world),
                float(spec.c_puct),
                float(spec.fpu_reduction),
                float(spec.fpu_root_reduction),
                float(spec.q_scale_floor),
                int(spec.use_q_norm),
                float(spec.prior_temp),
                float(spec.w_mile),
                float(eff_w_hp),
                float(spec.gamma_turn),
                int(spec.select_mode),
                float(spec.select_param),
            )
        lib.s3_search_configure_hybrid(
            vec,
            int(spec.use_tt),
            int(spec.use_lethal),
            int(spec.use_loop_ff),
            float(spec.micro_tiebreak),
            int(spec.use_turn_beam),
            int(spec.lethal_max_nodes),
            int(spec.turn_beam_width),
        )
        lib.s3_search_configure_hp_tiebreak(
            vec,
            float(spec.hp_tb_band),
            float(spec.hp_tb_margin),
            float(spec.hp_tb_min_v),
        )
        if hasattr(lib, "s3_search_configure_v4"):
            lib.s3_search_configure_v4(
                vec,
                int(spec.use_dom_prune),
                int(spec.use_tree_reuse),
                int(spec.early_stop_min_sims),
                int(spec.ext_sims_per_world),
                float(spec.relic_scale),
            )
        if hasattr(lib, "s3_search_set_auto_chain"):
            lib.s3_search_set_auto_chain(vec, int(spec.use_auto_chain))
        if hasattr(lib, "s3_search_set_potion_floor"):
            lib.s3_search_set_potion_floor(vec, float(spec.potion_prior_floor))
        if hasattr(lib, "s3_search_set_boss_budget"):
            lib.s3_search_set_boss_budget(vec, int(spec.boss_base_sims), int(spec.boss_ext_sims))
        if hasattr(lib, "s3_search_configure_v9"):
            lib.s3_search_configure_v9(vec, int(spec.use_zero_death), int(spec.use_final_lethal), int(spec.use_lethal_upgrade))
        if hasattr(lib, "s3_search_set_max_eot_depth"):
            lib.s3_search_set_max_eot_depth(vec, int(spec.max_eot_depth))
        if hasattr(lib, "s3_search_set_boss_max_eot_depth"):
            lib.s3_search_set_boss_max_eot_depth(vec, int(spec.boss_max_eot_depth))
        lib.s3_search_reset_stats(vec)
        do_audit = bool(audit_json_path) and hasattr(lib, "s3_audit_enable")
        if do_audit:
            lib.s3_audit_enable(vec, 1)
        audit_srch_t = torch.zeros(n_envs, dtype=torch.uint8)
        p_audit_srch = ctypes.cast(audit_srch_t.data_ptr(), ctypes.POINTER(ctypes.c_uint8))

        # Reusable buffers
        env_ids_t = torch.arange(n_envs, dtype=torch.int32)
        num_legal_t = torch.zeros(n_envs, dtype=torch.uint8)
        act_t = torch.zeros(n_envs, dtype=torch.uint8)
        rk_t = torch.zeros(n_envs, dtype=torch.uint8)
        bs_t = torch.zeros(n_envs, dtype=torch.uint8)
        hp_t = torch.zeros(n_envs, dtype=torch.int16)
        max_hp_t = torch.zeros(n_envs, dtype=torch.int16)

        acts_t = torch.zeros(n_envs, dtype=torch.int32)
        out_done = torch.zeros(n_envs, dtype=torch.uint8)
        out_won = torch.zeros(n_envs, dtype=torch.uint8)
        out_cend = torch.zeros(n_envs, dtype=torch.uint8)
        out_cwon = torch.zeros(n_envs, dtype=torch.uint8)
        out_ep_act = torch.zeros(n_envs, dtype=torch.uint8)
        out_ep_floor = torch.zeros(n_envs, dtype=torch.uint8)
        out_bs = torch.zeros(n_envs, dtype=torch.uint8)
        out_rk = torch.zeros(n_envs, dtype=torch.uint8)
        out_hp = torch.zeros(n_envs, dtype=torch.int16)

        search_ids_t = torch.zeros(n_envs, dtype=torch.int32)
        search_acts_t = torch.zeros(n_envs, dtype=torch.int32)
        search_q_t = torch.zeros(n_envs, dtype=torch.float32)
        search_flip_t = torch.zeros(n_envs, dtype=torch.uint8)

        lethal_ids_t = torch.zeros(n_envs, dtype=torch.int32)
        lethal_cands_t = torch.zeros(n_envs, dtype=torch.int32)
        lethal_found_t = torch.zeros(n_envs, dtype=torch.uint8)

        guard_ids_t = torch.zeros(n_envs, dtype=torch.int32)
        guard_greedy_t = torch.zeros(n_envs, dtype=torch.int32)
        guard_ov_mask_t = torch.zeros(n_envs, dtype=torch.uint8)
        guard_ov_cands_t = torch.zeros(n_envs, dtype=torch.int32)
        guard_force_s_t = torch.zeros(n_envs, dtype=torch.uint8)
        mac_ids_t = torch.zeros(n_envs, dtype=torch.int32)
        mac_app_t = torch.zeros(n_envs, dtype=torch.uint8)
        mac_cands_t = torch.zeros(n_envs, dtype=torch.int32)

        tb_ids_t = torch.zeros(n_envs, dtype=torch.int32)
        tb_greedy_t = torch.zeros(n_envs, dtype=torch.int32)
        tb_elig_t = torch.zeros(n_envs, dtype=torch.uint8)
        tb_acts_t = torch.zeros(n_envs, dtype=torch.int32)
        tb_q_t = torch.zeros(n_envs, dtype=torch.float32)
        tb_flip_t = torch.zeros(n_envs, dtype=torch.uint8)

        max_cands = self.dims["max_cands"]
        if do_search or spec.macro_1ply_kl > 0.0:
            root_logits_buf = torch.zeros((n_envs, max_cands), dtype=torch.float32)
            root_vals_buf = torch.zeros((n_envs,), dtype=torch.float32)
            leaf_logits_buf = torch.zeros((max_leaf_cap, max_cands), dtype=torch.float32)
            leaf_vals_buf = torch.zeros((max_leaf_cap,), dtype=torch.float32)
            leaf_aux_hp_buf = torch.zeros((max_leaf_cap,), dtype=torch.float32)
            leaf_cend_buf = torch.zeros((max_leaf_cap,), dtype=torch.uint8)
            leaf_hp_buf = torch.zeros((max_leaf_cap,), dtype=torch.float32)
            if pin:
                root_logits_buf = root_logits_buf.pin_memory()
                root_vals_buf = root_vals_buf.pin_memory()
                leaf_logits_buf = leaf_logits_buf.pin_memory()
                leaf_vals_buf = leaf_vals_buf.pin_memory()
                leaf_aux_hp_buf = leaf_aux_hp_buf.pin_memory()
                leaf_cend_buf = leaf_cend_buf.pin_memory()
                leaf_hp_buf = leaf_hp_buf.pin_memory()
        else:
            root_logits_buf = root_vals_buf = leaf_logits_buf = leaf_vals_buf = leaf_aux_hp_buf = None
            leaf_cend_buf = leaf_hp_buf = None

        i32_p = ctypes.POINTER(ctypes.c_int32)
        i16_p = ctypes.POINTER(ctypes.c_int16)
        f32_p = ctypes.POINTER(ctypes.c_float)
        u8_p = ctypes.POINTER(ctypes.c_uint8)
        u64_p = ctypes.POINTER(ctypes.c_uint64)

        p_env_ids = ctypes.cast(env_ids_t.data_ptr(), i32_p)
        p_nleg = ctypes.cast(num_legal_t.data_ptr(), u8_p)
        p_act = ctypes.cast(act_t.data_ptr(), u8_p)
        p_rk = ctypes.cast(rk_t.data_ptr(), u8_p)
        p_bs = ctypes.cast(bs_t.data_ptr(), u8_p)
        p_hp = ctypes.cast(hp_t.data_ptr(), i16_p)
        p_mhp = ctypes.cast(max_hp_t.data_ptr(), i16_p)

        p_acts = ctypes.cast(acts_t.data_ptr(), i32_p)
        p_done = ctypes.cast(out_done.data_ptr(), u8_p)
        p_won = ctypes.cast(out_won.data_ptr(), u8_p)
        p_cend = ctypes.cast(out_cend.data_ptr(), u8_p)
        p_cwon = ctypes.cast(out_cwon.data_ptr(), u8_p)
        p_ep_act = ctypes.cast(out_ep_act.data_ptr(), u8_p)
        p_ep_floor = ctypes.cast(out_ep_floor.data_ptr(), u8_p)
        p_out_bs = ctypes.cast(out_bs.data_ptr(), u8_p)
        p_out_rk = ctypes.cast(out_rk.data_ptr(), u8_p)
        p_out_hp = ctypes.cast(out_hp.data_ptr(), i16_p)

        p_s_ids = ctypes.cast(search_ids_t.data_ptr(), i32_p)
        p_s_acts = ctypes.cast(search_acts_t.data_ptr(), i32_p)
        p_s_q = ctypes.cast(search_q_t.data_ptr(), f32_p)
        p_s_flip = ctypes.cast(search_flip_t.data_ptr(), u8_p)
        p_l_ids = ctypes.cast(lethal_ids_t.data_ptr(), i32_p)
        p_l_cands = ctypes.cast(lethal_cands_t.data_ptr(), i32_p)
        p_l_found = ctypes.cast(lethal_found_t.data_ptr(), u8_p)
        p_g_ids = ctypes.cast(guard_ids_t.data_ptr(), i32_p)
        p_g_greedy = ctypes.cast(guard_greedy_t.data_ptr(), i32_p)
        p_g_ov_m = ctypes.cast(guard_ov_mask_t.data_ptr(), u8_p)
        p_g_ov_c = ctypes.cast(guard_ov_cands_t.data_ptr(), i32_p)
        p_g_fs = ctypes.cast(guard_force_s_t.data_ptr(), u8_p)
        p_mac_ids = ctypes.cast(mac_ids_t.data_ptr(), i32_p)
        p_mac_app = ctypes.cast(mac_app_t.data_ptr(), u8_p)
        p_mac_cands = ctypes.cast(mac_cands_t.data_ptr(), i32_p)
        p_tb_ids = ctypes.cast(tb_ids_t.data_ptr(), i32_p)
        p_tb_greedy = ctypes.cast(tb_greedy_t.data_ptr(), i32_p)
        p_tb_elig = ctypes.cast(tb_elig_t.data_ptr(), u8_p)
        p_tb_acts = ctypes.cast(tb_acts_t.data_ptr(), i32_p)
        p_tb_q = ctypes.cast(tb_q_t.data_ptr(), f32_p)
        p_tb_flip = ctypes.cast(tb_flip_t.data_ptr(), u8_p)
        p_l_cend = ctypes.cast(leaf_cend_buf.data_ptr(), u8_p) if leaf_cend_buf is not None else None
        p_l_hp = ctypes.cast(leaf_hp_buf.data_ptr(), f32_p) if leaf_hp_buf is not None else None

        # Warmup CUDA kernels so timing is clean
        if warmup:
            lib.s3_vec_reset_all(vec, seeds[0])
            w_n = min(32, n_envs)
            env_ids_t[:w_n].copy_(torch.arange(w_n, dtype=torch.int32))
            lib.s3_vec_get_obs_subset(
                vec, p_env_ids, w_n, *main_buf.pub_ptrs,
                p_nleg, p_act, p_rk, p_bs, p_hp, p_mhp,
            )
            _ = self.forward_obs(main_buf, w_n, spec.leaf_value, spec.w_mile, eff_w_hp, use_priv=False)
            if self.device.type == "cuda":
                torch.cuda.synchronize(self.device)

        tracker = MicroPlayTracker()
        all_won: list[int] = []
        all_act: list[int] = []
        all_floor: list[int] = []
        all_boss1_pass: list[int] = []
        all_end_hp: list[int] = []
        per_seed_summary: dict[str, dict[str, Any]] = {}

        total_decisions = 0
        combat_decisions = 0
        nontrivial_combat_decisions = 0
        searched_decisions = 0
        flipped_decisions = 0
        total_nn_evals = 0
        search_nn_evals = 0
        search_elapsed_sec = 0.0

        if self.device.type == "cuda":
            torch.cuda.synchronize(self.device)
        t0 = time.perf_counter()

        for base_seed in seeds:
            seed_won: list[int] = []
            seed_act: list[int] = []
            seed_b1: list[int] = []
            waves = math.ceil(eps_per_seed / n_envs)

            for w in range(waves):
                wave_sz = min(n_envs, eps_per_seed - w * n_envs)
                wave_seed = base_seed + w * 100003
                lib.s3_vec_reset_all(vec, wave_seed)

                done_mask = np.zeros(n_envs, dtype=bool)
                if wave_sz < n_envs:
                    done_mask[wave_sz:] = True

                w_won = np.zeros(wave_sz, dtype=np.int32)
                w_act = np.zeros(wave_sz, dtype=np.int32)
                w_floor = np.zeros(wave_sz, dtype=np.int32)
                w_b1 = np.zeros(wave_sz, dtype=np.int32)
                w_hp = np.zeros(wave_sz, dtype=np.int32)

                for step in range(max_steps):
                    if done_mask.all():
                        break
                    if compact_active:
                        active_idx = np.flatnonzero(~done_mask)
                        n_act = int(active_idx.size)
                        env_ids_t[:n_act].copy_(torch.from_numpy(active_idx.astype(np.int32)))
                    else:
                        active_idx = np.arange(n_envs, dtype=np.int64)
                        n_act = n_envs
                        env_ids_t[:n_act].copy_(torch.arange(n_envs, dtype=torch.int32))

                    lib.s3_vec_get_obs_subset(
                        vec, p_env_ids, n_act, *main_buf.pub_ptrs,
                        p_nleg, p_act, p_rk, p_bs, p_hp, p_mhp,
                    )

                    # Strict No-S/L: root forward ALWAYS uses use_priv=False!
                    logits_gpu, vals_gpu = self.forward_obs(
                        main_buf, n_act, spec.leaf_value, spec.w_mile, eff_w_hp, use_priv=False
                    )
                    greedy_acts_gpu = logits_gpu.argmax(dim=-1).to(torch.int32)
                    total_nn_evals += n_act

                    is_mac_np = main_buf.cpu["is_macro"][:n_act].numpy()
                    nleg_np = num_legal_t[:n_act].numpy()
                    act_np = act_t[:n_act].numpy()
                    rk_np = rk_t[:n_act].numpy()
                    bs_np = bs_t[:n_act].numpy()

                    if compact_active:
                        live_local = np.ones(n_act, dtype=bool)
                        total_decisions += n_act
                    else:
                        live_local = ~done_mask[:n_act]
                        total_decisions += int(live_local.sum())

                    cmb_mask = (is_mac_np == 0) & live_local
                    combat_decisions += int(cmb_mask.sum())
                    nontrivial_combat_decisions += int((cmb_mask & (nleg_np > 1)).sum())

                    b2_reached = live_local & (act_np == 3) & (rk_np == 2) & (bs_np == 1)
                    if b2_reached.any():
                        for g_i in active_idx[b2_reached]:
                            if g_i < wave_sz:
                                w_b1[g_i] = 1

                    acts_cpu = greedy_acts_gpu.cpu()

                    # Step A0: Optional Strict No-S/L 1-Ply Deterministic Macro Critic Lookahead (CardReward / Rest / Shop / DeckSel / BossRelic)
                    if spec.macro_1ply_kl > 0.0 and hasattr(lib, "s3_macro_1ply_select") and leaf_buf is not None:
                        m_local = np.flatnonzero((is_mac_np != 0) & live_local & (nleg_np > 1))
                        n_m = int(m_local.size)
                        if n_m > 0:
                            assert root_logits_buf is not None and leaf_vals_buf is not None
                            m_env_ids = active_idx[m_local].astype(np.int32)
                            mac_ids_t[:n_m].copy_(torch.from_numpy(m_env_ids))
                            m_bc = int(lib.s3_macro_1ply_select(
                                vec, p_mac_ids, n_m, int(max_leaf_cap), *leaf_buf.pub_ptrs
                            ))
                            if m_bc > 0:
                                _, m_vals_gpu = self.forward_obs(
                                    leaf_buf, m_bc, "v_win", 0.0, 0.0, use_priv=False
                                )
                                leaf_vals_buf[:m_bc].copy_(m_vals_gpu, non_blocking=False)
                                m_local_t = torch.from_numpy(m_local).to(self.device)
                                root_logits_buf[:n_m].copy_(logits_gpu.index_select(0, m_local_t), non_blocking=False)
                                lib.s3_macro_1ply_choose(
                                    vec, m_bc,
                                    ctypes.cast(leaf_vals_buf.data_ptr(), f32_p),
                                    ctypes.cast(root_logits_buf.data_ptr(), f32_p),
                                    float(spec.macro_1ply_kl),
                                    p_mac_app,
                                    p_mac_cands,
                                )
                                total_nn_evals += m_bc
                                app_np = mac_app_t[:n_m].numpy() != 0
                                if app_np.any():
                                    sub = np.flatnonzero(app_np)
                                    locs = m_local[sub]
                                    acts_cpu[torch.from_numpy(locs)] = mac_cands_t[:n_m][torch.from_numpy(sub)]

                    # Step A: Heal-Preserving Deterministic 1-Turn Exact Lethal Solver pre-pass (Strict No-S/L!)
                    lethal_solved_mask = np.zeros(n_act, dtype=bool)
                    if spec.use_lethal != 0:
                        l_local = np.flatnonzero(cmb_mask & (nleg_np > 1))
                        n_l = int(l_local.size)
                        if n_l > 0:
                            l_env_ids = active_idx[l_local].astype(np.int32)
                            lethal_ids_t[:n_l].copy_(torch.from_numpy(l_env_ids))
                            n_hits = int(lib.s3_solve_lethal_subset(vec, p_l_ids, n_l, p_l_cands, p_l_found))
                            if n_hits > 0:
                                lf_np = lethal_found_t[:n_l].numpy() != 0
                                hit_sub = np.flatnonzero(lf_np)
                                hit_locs = l_local[hit_sub]
                                lethal_solved_mask[hit_locs] = True
                                acts_cpu[torch.from_numpy(hit_locs)] = lethal_cands_t[:n_l][torch.from_numpy(hit_sub)]

                    # Step A2: Zero-FP Root Guard (Final-Boss Lethal + Zero-Death Survival + Skill Blunder + Carry-Over Relic Trigger)
                    guard_solved_mask = np.zeros(n_act, dtype=bool)
                    guard_force_search = np.zeros(n_act, dtype=bool)
                    if (
                        spec.use_dom_prune != 0
                        or spec.use_zero_death != 0
                        or spec.use_final_lethal != 0
                        or spec.relic_scale > 0.0
                    ) and hasattr(lib, "s3_search_root_blunder_guard"):
                        g_local = np.flatnonzero(cmb_mask & (nleg_np > 1) & (~lethal_solved_mask))
                        n_g = int(g_local.size)
                        if n_g > 0:
                            g_env_ids = active_idx[g_local].astype(np.int32)
                            guard_ids_t[:n_g].copy_(torch.from_numpy(g_env_ids))
                            guard_greedy_t[:n_g].copy_(acts_cpu[torch.from_numpy(g_local)])
                            lib.s3_search_root_blunder_guard(
                                vec, p_g_ids, p_g_greedy, n_g, p_g_ov_m, p_g_ov_c, p_g_fs
                            )
                            ov_m_np = guard_ov_mask_t[:n_g].numpy() != 0
                            fs_np = guard_force_s_t[:n_g].numpy() != 0
                            if ov_m_np.any():
                                sub = np.flatnonzero(ov_m_np)
                                locs = g_local[sub]
                                guard_solved_mask[locs] = True
                                acts_cpu[torch.from_numpy(locs)] = guard_ov_cands_t[:n_g][torch.from_numpy(sub)]
                            if fs_np.any():
                                sub = np.flatnonzero(fs_np)
                                locs = g_local[sub]
                                if do_search:
                                    guard_force_search[locs] = True
                                else:
                                    acts_cpu[torch.from_numpy(locs)] = guard_ov_cands_t[:n_g][torch.from_numpy(sub)]

                    s_local_srch = None
                    if do_search:
                        if spec.trigger in ("sel", "uncertain", "sel_tiered", "sel_danger") or (spec.trigger == "boss" and spec.boss_p_cap < 1.0):
                            probs_gpu = F.softmax(logits_gpu, dim=-1)
                            top1_np = probs_gpu.max(dim=-1).values.cpu().numpy()
                        else:
                            top1_np = np.zeros(n_act, dtype=np.float32)

                        root_v_np = vals_gpu.cpu().numpy() if spec.trigger == "sel_danger" else None
                        base_s_mask = self._select_search_mask(spec, is_mac_np, nleg_np, act_np, rk_np, top1_np, root_v=root_v_np)
                        s_mask = live_local & (~lethal_solved_mask) & (~guard_solved_mask) & (base_s_mask | guard_force_search)
                        s_local = np.flatnonzero(s_mask)
                        s_local_srch = s_local
                        n_search = int(s_local.size)
                        if n_search > 0:
                            t_s0 = time.perf_counter()
                            searched_decisions += n_search

                            step_search_seed = (
                                search_seed_base
                                ^ (wave_seed * 0x9E3779B97F4A7C15 & 0xFFFFFFFFFFFFFFFF)
                                ^ (step * 1000003)
                            ) & 0xFFFFFFFFFFFFFFFF

                            assert root_logits_buf is not None and root_vals_buf is not None
                            assert leaf_logits_buf is not None and leaf_vals_buf is not None
                            assert leaf_buf is not None and leaf_cend_buf is not None and leaf_hp_buf is not None

                            # Step B: Optional Bounded 1-Turn Zobrist Deterministic Beam Refiner on no-draw hands
                            if spec.use_turn_beam != 0 and n_search > 0:
                                tb_env_ids = active_idx[s_local].astype(np.int32)
                                tb_ids_t[:n_search].copy_(torch.from_numpy(tb_env_ids))
                                tb_greedy_t[:n_search].copy_(acts_cpu[torch.from_numpy(s_local)])
                                tb_bc = int(lib.s3_turn_beam_select_leaves(
                                    vec,
                                    p_tb_ids,
                                    n_search,
                                    p_tb_greedy,
                                    int(step_search_seed),
                                    int(spec.leaf_priv),
                                    int(max_leaf_cap),
                                    *leaf_buf.pub_ptrs,
                                    *leaf_buf.priv_ptrs,
                                    p_l_cend,
                                    p_l_hp,
                                    p_tb_elig,
                                ))
                                elig_np = tb_elig_t[:n_search].numpy() != 0
                                if elig_np.any():
                                    if tb_bc > 0:
                                        _, tb_vals_gpu = self.forward_obs(
                                            leaf_buf,
                                            tb_bc,
                                            spec.leaf_value,
                                            spec.w_mile,
                                            eff_w_hp,
                                            use_priv=(spec.leaf_priv != 0),
                                            is_combat_end=leaf_cend_buf,
                                            leaf_hp_frac=leaf_hp_buf,
                                        )
                                        leaf_vals_buf[:tb_bc].copy_(tb_vals_gpu, non_blocking=False)
                                        total_nn_evals += tb_bc
                                        search_nn_evals += tb_bc
                                    lib.s3_turn_beam_get_actions(
                                        vec,
                                        tb_bc,
                                        ctypes.cast(leaf_vals_buf.data_ptr(), f32_p),
                                        p_tb_acts,
                                        p_tb_q,
                                        p_tb_flip,
                                    )
                                    elig_sub = np.flatnonzero(elig_np)
                                    elig_locs = s_local[elig_sub]
                                    acts_cpu[torch.from_numpy(elig_locs)] = tb_acts_t[:n_search][torch.from_numpy(elig_sub)]
                                    flipped_decisions += int(tb_flip_t[:n_search][torch.from_numpy(elig_sub)].sum().item())
                                    s_local = s_local[~elig_np]
                                    n_search = int(s_local.size)

                            # Step C: Batched PIMC-MCTS (with optional Zobrist DAG TT, Loop FF, Micro-TieBreak)
                            if n_search > 0:
                                s_env_ids = active_idx[s_local].astype(np.int32)
                                search_ids_t[:n_search].copy_(torch.from_numpy(s_env_ids))
                                s_local_t = torch.from_numpy(s_local).to(self.device)
                                root_logits_buf[:n_search].copy_(logits_gpu.index_select(0, s_local_t), non_blocking=False)
                                root_vals_buf[:n_search].copy_(vals_gpu.index_select(0, s_local_t), non_blocking=False)

                                lib.s3_search_init_roots(
                                    vec,
                                    p_s_ids,
                                    n_search,
                                    ctypes.cast(root_logits_buf.data_ptr(), f32_p),
                                    ctypes.cast(root_vals_buf.data_ptr(), f32_p),
                                    int(step_search_seed),
                                )

                                max_sim_iters = max(
                                    int(spec.sims_per_world),
                                    int(spec.ext_sims_per_world),
                                    int(spec.boss_base_sims),
                                    int(spec.boss_ext_sims),
                                )
                                for _ in range(max_sim_iters):
                                    bc = int(lib.s3_search_select_leaves(
                                        vec,
                                        int(spec.leaf_priv),
                                        *leaf_buf.pub_ptrs,
                                        *leaf_buf.priv_ptrs,
                                        p_l_cend,
                                        p_l_hp,
                                    ))
                                    if bc < 0:
                                        break
                                    if bc > 0:
                                        if spec.hp_tb_band > 0.0:
                                            l_logits_gpu, l_vals_gpu, l_hp_gpu = self.forward_obs_with_hp(
                                                leaf_buf,
                                                bc,
                                                spec.leaf_value,
                                                spec.w_mile,
                                                eff_w_hp,
                                                use_priv=(spec.leaf_priv != 0),
                                                is_combat_end=leaf_cend_buf,
                                                leaf_hp_frac=leaf_hp_buf,
                                            )
                                            leaf_logits_buf[:bc].copy_(l_logits_gpu, non_blocking=False)
                                            leaf_vals_buf[:bc].copy_(l_vals_gpu, non_blocking=False)
                                            leaf_aux_hp_buf[:bc].copy_(l_hp_gpu, non_blocking=False)
                                            lib.s3_search_expand_and_backprop_hp(
                                                vec,
                                                bc,
                                                ctypes.cast(leaf_logits_buf.data_ptr(), f32_p),
                                                ctypes.cast(leaf_vals_buf.data_ptr(), f32_p),
                                                ctypes.cast(leaf_aux_hp_buf.data_ptr(), f32_p),
                                            )
                                        else:
                                            l_logits_gpu, l_vals_gpu = self.forward_obs(
                                                leaf_buf,
                                                bc,
                                                spec.leaf_value,
                                                spec.w_mile,
                                                eff_w_hp,
                                                use_priv=(spec.leaf_priv != 0),
                                                is_combat_end=leaf_cend_buf,
                                                leaf_hp_frac=leaf_hp_buf,
                                            )
                                            leaf_logits_buf[:bc].copy_(l_logits_gpu, non_blocking=False)
                                            leaf_vals_buf[:bc].copy_(l_vals_gpu, non_blocking=False)
                                            lib.s3_search_expand_and_backprop(
                                                vec,
                                                bc,
                                                ctypes.cast(leaf_logits_buf.data_ptr(), f32_p),
                                                ctypes.cast(leaf_vals_buf.data_ptr(), f32_p),
                                            )
                                        total_nn_evals += bc
                                        search_nn_evals += bc

                                lib.s3_search_get_actions(vec, p_s_acts, p_s_q, p_s_flip)
                                acts_cpu[torch.from_numpy(s_local)] = search_acts_t[:n_search]
                                flipped_decisions += int(search_flip_t[:n_search].sum().item())

                            search_elapsed_sec += time.perf_counter() - t_s0

                    acts_t[:n_act].copy_(acts_cpu)
                    if spec.use_lethal_upgrade != 0 and hasattr(lib, "s3_search_post_lethal_upgrade"):
                        lib.s3_search_post_lethal_upgrade(vec, p_env_ids, p_acts, n_act)
                        acts_cpu.copy_(acts_t[:n_act])

                    # Record micro-play diagnostics for FINAL selected actions (after search + lethal upgrade!)
                    acts_np = acts_cpu.numpy()
                    if compact_active:
                        tracker.record_step_batch(main_buf.cpu, acts_np, n_act)
                    else:
                        # Mask out done envs in is_macro view only for tracker? Safer: only pass live!
                        live_idx = np.flatnonzero(live_local)
                        if live_idx.size > 0:
                            # Temporarily mark done envs as macro=1 for tracker
                            saved_im = main_buf.cpu["is_macro"][:n_act].clone()
                            main_buf.cpu["is_macro"][:n_act][torch.from_numpy(~live_local)] = 1
                            tracker.record_step_batch(main_buf.cpu, acts_np, n_act)
                            main_buf.cpu["is_macro"][:n_act].copy_(saved_im)

                    if do_audit:
                        audit_srch_t[:n_act].zero_()
                        if do_search and s_local_srch is not None and s_local_srch.size > 0:
                            audit_srch_t[torch.from_numpy(s_local_srch)] = 1
                        lib.s3_audit_record_step(vec, p_env_ids, p_acts, p_audit_srch, n_act)

                    lib.s3_vec_step_subset(
                        vec, p_env_ids, p_acts, n_act,
                        p_done, p_won, p_cend, p_cwon, p_ep_act, p_ep_floor, p_out_bs, p_out_rk, p_out_hp,
                    )

                    d_np = out_done[:n_act].numpy() == 1
                    w_np = out_won[:n_act].numpy()
                    ea_np = out_ep_act[:n_act].numpy()
                    ef_np = out_ep_floor[:n_act].numpy()
                    obs_np = out_bs[:n_act].numpy()
                    ork_np = out_rk[:n_act].numpy()
                    ohp_np = out_hp[:n_act].numpy()

                    b1_pass_now = live_local & (ea_np == 3) & (((ork_np == 2) & (obs_np == 1)) | (w_np == 1))
                    if b1_pass_now.any():
                        for g_i in active_idx[b1_pass_now]:
                            if g_i < wave_sz:
                                w_b1[g_i] = 1

                    newly_done = live_local & d_np
                    if newly_done.any():
                        pre_at_np = main_buf.cpu["act_types"][:n_act].numpy()
                        pre_ae_np = main_buf.cpu["act_eids"][:n_act].numpy()
                        for loc in np.flatnonzero(newly_done):
                            g_i = int(active_idx[loc])
                            done_mask[g_i] = True
                            if g_i < wave_sz:
                                w_won[g_i] = int(w_np[loc])
                                w_act[g_i] = int(ea_np[loc])
                                w_floor[g_i] = int(ef_np[loc])
                                w_hp[g_i] = int(ohp_np[loc])
                                if w_np[loc] == 1:
                                    w_b1[g_i] = 1
                                else:
                                    tracker.record_death(pre_at_np[loc], pre_ae_np[loc], int(ea_np[loc]))

                # Record any timed-out episodes at their actual (act, floor, hp) instead of 0/0!
                if not done_mask[:wave_sz].all():
                    rem_idx = np.flatnonzero(~done_mask[:wave_sz])
                    n_rem = int(rem_idx.size)
                    env_ids_t[:n_rem].copy_(torch.from_numpy(rem_idx.astype(np.int32)))
                    lib.s3_vec_get_obs_subset(
                        vec, p_env_ids, n_rem, *main_buf.pub_ptrs,
                        p_nleg, p_act, p_rk, p_bs, p_hp, p_mhp,
                    )
                    rem_act = act_t[:n_rem].numpy()
                    rem_hp = hp_t[:n_rem].numpy()
                    rem_glob = main_buf.cpu["globals"][:n_rem].numpy()
                    for loc, g_i in enumerate(rem_idx):
                        w_won[g_i] = 0
                        w_act[g_i] = int(rem_act[loc])
                        w_floor[g_i] = int(round(float(rem_glob[loc, 17]) * 50.0))
                        w_hp[g_i] = int(rem_hp[loc])

                seed_won.extend(w_won.tolist())
                seed_act.extend(w_act.tolist())
                seed_b1.extend(w_b1.tolist())
                all_won.extend(w_won.tolist())
                all_act.extend(w_act.tolist())
                all_floor.extend(w_floor.tolist())
                all_boss1_pass.extend(w_b1.tolist())
                all_end_hp.extend(w_hp.tolist())

            sw = np.array(seed_won, dtype=np.int32)
            sa = np.array(seed_act, dtype=np.int32)
            sb1 = np.array(seed_b1, dtype=np.int32)
            per_seed_summary[str(base_seed)] = {
                "n_eps": int(sw.size),
                "wins": int(sw.sum()),
                "wr": float(sw.mean()),
                "act1_pass": float((sa >= 2).mean()),
                "act2_pass": float((sa >= 3).mean()),
                "act3_boss1_pass": float(sb1.mean()),
            }

        if self.device.type == "cuda":
            torch.cuda.synchronize(self.device)
        elapsed_sec = time.perf_counter() - t0
        stats8 = (ctypes.c_uint64 * 8)()
        lib.s3_search_get_stats(vec, stats8)
        tt_lookups = int(stats8[0])
        tt_hits = int(stats8[1])
        lethal_calls = int(stats8[2])
        lethal_hits = int(stats8[3])
        loop_ff_hits = int(stats8[4])
        turn_beam_calls = int(stats8[5])
        turn_beam_hits = int(stats8[6])
        hp_tiebreak_flips = int(stats8[7])
        v4_stats6 = (ctypes.c_uint64 * 6)()
        if hasattr(lib, "s3_search_get_v4_stats"):
            lib.s3_search_get_v4_stats(vec, v4_stats6)
        v9_stats4 = (ctypes.c_uint64 * 4)()
        if hasattr(lib, "s3_search_get_v9_stats"):
            lib.s3_search_get_v9_stats(vec, v9_stats4)
        dom_pruned_edges = int(v4_stats6[0])
        dom_guard_hits = int(v4_stats6[1])
        tree_reuse_hits = int(v4_stats6[2])
        tree_reuse_visits = int(v4_stats6[3])
        early_stop_envs = int(v4_stats6[4])
        ext_sims_envs = int(v4_stats6[5])
        if do_audit and audit_json_path:
            Path(audit_json_path).parent.mkdir(parents=True, exist_ok=True)
            lib.s3_audit_dump_json(vec, str(audit_json_path).encode("utf-8"))
        lib.s3_vec_destroy(vec)

        won_arr = np.array(all_won, dtype=np.int32)
        act_arr = np.array(all_act, dtype=np.int32)
        floor_arr = np.array(all_floor, dtype=np.int32)
        b1_arr = np.array(all_boss1_pass, dtype=np.int32)
        hp_arr = np.array(all_end_hp, dtype=np.int32)

        n_total = int(won_arr.size)
        wr = float(won_arr.mean()) if n_total > 0 else 0.0
        ci95 = 1.96 * math.sqrt(wr * (1.0 - wr) / max(1, n_total))

        return {
            "spec": asdict(spec),
            "name": spec.name,
            "total_sims": spec.total_sims,
            "n_eps": n_total,
            "seeds": seeds,
            "eps_per_seed": eps_per_seed,
            "wins": int(won_arr.sum()),
            "losses": int(n_total - won_arr.sum()),
            "wr": wr,
            "wr_pct": wr * 100.0,
            "ci95": ci95,
            "ci95_pct": ci95 * 100.0,
            "act1_pass_pct": float((act_arr >= 2).mean()) * 100.0,
            "act2_pass_pct": float((act_arr >= 3).mean()) * 100.0,
            "act3_boss1_pass_pct": float(b1_arr.mean()) * 100.0,
            "act3_boss2_win_pct": wr * 100.0,
            "avg_floor": float(floor_arr.mean()),
            "avg_end_hp": float(hp_arr.mean()),
            "per_seed": per_seed_summary,
            "elapsed_sec": float(elapsed_sec),
            "sec_per_512": float(elapsed_sec * 512.0 / max(1, n_total)),
            "search_elapsed_sec": float(search_elapsed_sec),
            "total_decisions": int(total_decisions),
            "combat_decisions": int(combat_decisions),
            "nontrivial_combat_decisions": int(nontrivial_combat_decisions),
            "searched_decisions": int(searched_decisions),
            "flipped_decisions": int(flipped_decisions),
            "total_nn_evals": int(total_nn_evals),
            "search_nn_evals": int(search_nn_evals),
            "ms_per_decision": float(elapsed_sec * 1000.0 / max(1, total_decisions)),
            "ms_per_combat_decision": float(elapsed_sec * 1000.0 / max(1, combat_decisions)),
            "ms_per_searched_decision": float(search_elapsed_sec * 1000.0 / max(1, searched_decisions)) if searched_decisions > 0 else 0.0,
            "total_ms_per_searched_decision": float(elapsed_sec * 1000.0 / max(1, searched_decisions)) if searched_decisions > 0 else 0.0,
            "searched_pct_of_combat": float(searched_decisions * 100.0 / max(1, combat_decisions)),
            "flip_pct": float(flipped_decisions * 100.0 / max(1, searched_decisions)) if searched_decisions > 0 else 0.0,
            "tt_lookups": tt_lookups,
            "tt_hits": tt_hits,
            "tt_hit_rate_pct": float(tt_hits * 100.0 / max(1, tt_lookups)) if tt_lookups > 0 else 0.0,
            "lethal_calls": lethal_calls,
            "lethal_hits": lethal_hits,
            "lethal_trigger_pct": float(lethal_hits * 100.0 / max(1, combat_decisions)),
            "loop_ff_hits": loop_ff_hits,
            "turn_beam_calls": turn_beam_calls,
            "turn_beam_hits": turn_beam_hits,
            "turn_beam_hit_pct": float(turn_beam_hits * 100.0 / max(1, turn_beam_calls)) if turn_beam_calls > 0 else 0.0,
            "hp_tiebreak_flips": hp_tiebreak_flips,
            "v4_stats": {
                "dom_pruned_edges": dom_pruned_edges,
                "dom_guard_hits": dom_guard_hits,
                "tree_reuse_hits": tree_reuse_hits,
                "tree_reuse_visits": tree_reuse_visits,
                "early_stop_envs": early_stop_envs,
                "ext_sims_envs": ext_sims_envs,
                "zd_triggers": int(v9_stats4[0]),
                "zd_pruned": int(v9_stats4[1]),
                "final_lethal_hits": int(v9_stats4[2]),
                "lethal_upgrade_hits": int(v9_stats4[3]),
            },
            "diagnostics": tracker.summary(),
            "episode_won": won_arr.tolist(),
            "episode_act": act_arr.tolist(),
            "episode_floor": floor_arr.tolist(),
            "episode_end_hp": hp_arr.tolist(),
        }


def mcnemar_stats(base_won: list[int], cur_won: list[int]) -> dict[str, Any]:
    """Exact two-sided McNemar test + paired 95% CI on ΔWR."""
    b_arr = np.asarray(base_won, dtype=np.int32)
    c_arr = np.asarray(cur_won, dtype=np.int32)
    n = int(b_arr.size)
    rescued = int(((b_arr == 0) & (c_arr == 1)).sum())
    regressed = int(((b_arr == 1) & (c_arr == 0)).sum())
    diff = c_arr - b_arr
    mean_d = float(diff.mean()) if n > 0 else 0.0
    se_d = float(diff.std(ddof=1) / math.sqrt(max(1, n))) if n > 1 else 0.0
    ci95_d = 1.96 * se_d

    m = rescued + regressed
    if m == 0:
        p_exact = 1.0
        chi2_cc = 0.0
    else:
        k = min(rescued, regressed)
        # Exact binomial tail 2 * P(Bin(m, 0.5) <= k)
        tail = sum(math.comb(m, i) for i in range(k + 1)) * (0.5 ** m)
        p_exact = min(1.0, 2.0 * tail)
        chi2_cc = ((abs(rescued - regressed) - 1.0) ** 2) / m if abs(rescued - regressed) >= 1 else 0.0

    return {
        "rescued": rescued,
        "regressed": regressed,
        "net_gain": rescued - regressed,
        "delta_wr_pct": mean_d * 100.0,
        "delta_ci95_pct": ci95_d * 100.0,
        "mcnemar_p_exact": float(p_exact),
        "mcnemar_chi2_cc": float(chi2_cc),
    }


def print_summary_table(rows: list[dict[str, Any]], base_won: list[int], base_sec: float) -> None:
    print("\n" + "=" * 204, flush=True)
    print(
        f"{'Config':34s} | {'WR%':6s} | {'dWR% (95% CI)':15s} | {'+R/-L (p_McN)':15s} | "
        f"{'A1%':5s} {'A2%':5s} {'B1%':5s} | {'4B(Q/A/K/T)':13s} | "
        f"{'Slow':5s} {'R<J':5s} {'A<V':5s} {'0cET':5s} | "
        f"{'TT%':5s} {'Leth%':5s} {'Lp':3s} {'TB%':4s} | "
        f"{'s/512':5s} {'ms/d':5s} {'ms/s':5s} {'Srch%':5s} {'Flip%':5s}",
        flush=True,
    )
    print("-" * 204, flush=True)

    for r in rows:
        mc = mcnemar_stats(base_won, r["episode_won"])
        r["paired_vs_greedy"] = mc
        r["slowdown_x"] = r["elapsed_sec"] / max(1e-6, base_sec)
        d = r["diagnostics"]
        b4 = d["boss4_deaths"]
        b4_str = f"{d['boss4_total']:2d}({b4['QUEEN']}/{b4['AEONGLASS']}/{b4['THE_KIN']}/{b4['TEST_SUBJECT']})"
        if mc["rescued"] == 0 and mc["regressed"] == 0:
            dwr_str = "  baseline     "
            mcn_str = "   +0/-0  (-)  "
        else:
            dwr_str = f"{mc['delta_wr_pct']:+5.2f}±{mc['delta_ci95_pct']:4.2f}%"
            p_str = f"{mc['mcnemar_p_exact']:.1e}" if mc["mcnemar_p_exact"] < 0.001 else f"{mc['mcnemar_p_exact']:.3f}"
            mcn_str = f"+{mc['rescued']:2d}/-{mc['regressed']:2d}({p_str:>6s})"
        tt_pct = float(r.get("tt_hit_rate_pct", 0.0))
        leth_pct = float(r.get("lethal_trigger_pct", 0.0))
        lp_hits = int(r.get("loop_ff_hits", 0))
        tb_pct = float(r.get("turn_beam_hit_pct", 0.0))
        print(
            f"{r['name'][:34]:34s} | {r['wr_pct']:5.2f}% | {dwr_str:15s} | {mcn_str:15s} | "
            f"{r['act1_pass_pct']:5.1f} {r['act2_pass_pct']:5.1f} {r['act3_boss1_pass_pct']:5.1f} | {b4_str:13s} | "
            f"{d['slow_atk_before_skill_rate']*100:4.1f}% {d['rage_before_jugg_rate']*100:4.1f}% "
            f"{d['atk_before_vuln_rate']*100:4.1f}% {d['end_turn_with_0cost_clean_rate']*100:4.2f} | "
            f"{tt_pct:4.1f}% {leth_pct:4.1f}% {lp_hits:3d} {tb_pct:3.0f}% | "
            f"{r['sec_per_512']:5.1f} {r['ms_per_decision']:5.3f} {r['ms_per_searched_decision']:5.2f} "
            f"{r['searched_pct_of_combat']:5.1f} {r['flip_pct']:5.1f}",
            flush=True,
        )
    print("=" * 204, flush=True)


def main() -> None:
    p = argparse.ArgumentParser(description="Strict No-S/L C++20 Hybrid PIMC-MCTS Combat Planner Evaluator for STS2 v3.1")
    p.add_argument("--ckpt", required=True)
    p.add_argument("--ema", action="store_true", default=False)
    p.add_argument("--seeds", default="99999,990001")
    p.add_argument("--eps-per-seed", type=int, default=512)
    p.add_argument("--n-envs", type=int, default=256)
    p.add_argument("--ascension", type=int, default=10)
    p.add_argument("--character", choices=["ironclad", "silent", "mixed", "fool", "necrobinder", "regent", "defect", "mixed_all"], default="ironclad")
    p.add_argument("--device", default="cuda:0")
    p.add_argument("--out-json", default="")
    p.add_argument("--name", default="")
    p.add_argument("--trigger", choices=["none", "boss", "sel", "all", "boss_elite", "act3_or_boss", "uncertain", "sel_tiered"], default="sel_tiered")
    p.add_argument("--p-thresh", type=float, default=0.85)
    p.add_argument("--boss-p-cap", type=float, default=1.0)
    p.add_argument("--elite-p-thresh", type=float, default=0.0)
    p.add_argument("--worlds", type=int, default=8)
    p.add_argument("--sims-per-world", type=int, default=16)
    p.add_argument("--leaf-value", choices=["v_win", "v_combat", "blend", "v_win_hp"], default="v_win")
    p.add_argument("--leaf-priv", type=int, choices=[0, 1], default=0)
    p.add_argument("--c-puct", type=float, default=1.0)
    p.add_argument("--prior-temp", type=float, default=1.25)
    p.add_argument("--fpu-red", type=float, default=0.03)
    p.add_argument("--fpu-root-red", type=float, default=0.0)
    p.add_argument("--q-scale-floor", type=float, default=0.05)
    p.add_argument("--use-q-norm", type=int, default=1)
    p.add_argument("--w-mile", type=float, default=0.0)
    p.add_argument("--w-hp", type=float, default=0.0)
    p.add_argument("--gamma-turn", type=float, default=0.9995)
    p.add_argument("--select-mode", type=int, default=2)
    p.add_argument("--select-param", type=float, default=0.005)
    p.add_argument("--use-tt", type=int, choices=[0, 1], default=1)
    p.add_argument("--use-lethal", type=int, choices=[0, 1], default=1)
    p.add_argument("--use-loop-ff", type=int, choices=[0, 1], default=1)
    p.add_argument("--micro-tiebreak", type=float, default=0.0)
    p.add_argument("--use-turn-beam", type=int, choices=[0, 1], default=0)
    p.add_argument("--lethal-max-nodes", type=int, default=384)
    p.add_argument("--turn-beam-width", type=int, default=8)
    p.add_argument("--no-compact-active", action="store_true", default=False)
    args = p.parse_args()

    device = torch.device(args.device if torch.cuda.is_available() else "cpu")
    if device.type == "cuda":
        torch.backends.cuda.matmul.allow_tf32 = True
        torch.backends.cudnn.allow_tf32 = True

    ev = SearchEvaluatorV3(ckpt_path=args.ckpt, device=device, use_ema=args.ema, use_bf16=True)
    seeds = [int(x) for x in args.seeds.split(",") if x.strip()]
    spec_name = args.name or (
        "0-ply Greedy"
        if args.trigger == "none"
        else f"S{args.worlds*args.sims_per_world} {args.trigger} W{args.worlds}xK{args.sims_per_world} [{args.leaf_value}, p{args.leaf_priv}]"
    )
    spec = SearchSpecV3(
        name=spec_name,
        trigger=args.trigger,
        p_thresh=args.p_thresh,
        boss_p_cap=args.boss_p_cap,
        elite_p_thresh=args.elite_p_thresh,
        n_worlds=0 if args.trigger == "none" else args.worlds,
        sims_per_world=0 if args.trigger == "none" else args.sims_per_world,
        leaf_value=args.leaf_value,
        leaf_priv=args.leaf_priv,
        c_puct=args.c_puct,
        fpu_reduction=args.fpu_red,
        fpu_root_reduction=args.fpu_root_red,
        q_scale_floor=args.q_scale_floor,
        use_q_norm=args.use_q_norm,
        prior_temp=args.prior_temp,
        w_mile=args.w_mile,
        w_hp=args.w_hp,
        gamma_turn=args.gamma_turn,
        select_mode=args.select_mode,
        select_param=args.select_param,
        use_tt=args.use_tt,
        use_lethal=args.use_lethal,
        use_loop_ff=args.use_loop_ff,
        micro_tiebreak=args.micro_tiebreak,
        use_turn_beam=args.use_turn_beam,
        lethal_max_nodes=args.lethal_max_nodes,
        turn_beam_width=args.turn_beam_width,
    )

    res = ev.run_multi_seed(
        spec=spec,
        seeds=seeds,
        eps_per_seed=args.eps_per_seed,
        n_envs=args.n_envs,
        ascension=args.ascension,
        compact_active=not args.no_compact_active,
        character=args.character,
    )

    d = res["diagnostics"]
    b4 = d["boss4_deaths"]
    print(
        f"[{res['name']}] WR={res['wr_pct']:.2f}% +- {res['ci95_pct']:.2f}% ({res['wins']}/{res['n_eps']}) | "
        f"Act1={res['act1_pass_pct']:.2f}% Act2={res['act2_pass_pct']:.2f}% Act3B1={res['act3_boss1_pass_pct']:.2f}% | "
        f"4Boss={d['boss4_total']} (Q={b4['QUEEN']} A={b4['AEONGLASS']} K={b4['THE_KIN']} T={b4['TEST_SUBJECT']}) | "
        f"Slow={d['slow_atk_before_skill_rate']*100:.1f}% R<J={d['rage_before_jugg_rate']*100:.1f}% "
        f"A<V={d['atk_before_vuln_rate']*100:.1f}% 0cET={d['end_turn_with_0cost_clean_rate']*100:.2f}% | "
        f"TT={res['tt_hit_rate_pct']:.1f}% ({res['tt_hits']}/{res['tt_lookups']}) "
        f"Leth={res['lethal_trigger_pct']:.2f}% ({res['lethal_hits']}) Lp={res['loop_ff_hits']} TB={res['turn_beam_hit_pct']:.1f}% | "
        f"Time={res['elapsed_sec']:.2f}s ({res['sec_per_512']:.2f}s/512) {res['ms_per_decision']:.3f}ms/d "
        f"{res['ms_per_searched_decision']:.2f}ms/s Srch={res['searched_pct_of_combat']:.1f}% Flip={res['flip_pct']:.1f}%",
        flush=True,
    )

    if args.out_json:
        out_p = Path(args.out_json)
        out_p.parent.mkdir(parents=True, exist_ok=True)
        tmp_p = out_p.with_suffix(".json.tmp")
        tmp_p.write_text(json.dumps(res, indent=2), encoding="utf-8")
        os.replace(tmp_p, out_p)


if __name__ == "__main__":
    main()
