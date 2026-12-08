#!/usr/bin/env python3
"""Comprehensive Held-Out Autopsy (死亡体检) for E2E v3 checkpoints (Strict No-S/L)."""
from __future__ import annotations

import argparse
import collections
import json
import math
import pathlib
import re
import sys
import time
from typing import Any

import numpy as np
import torch

ROOT = pathlib.Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "python"))

from sts2.env.schema import (
    CSEM_CARD_REWARD_SKIP,
    CSEM_CARD_REWARD_TAKE,
    CSEM_END_TURN,
    CSEM_OOC_POTION_DISCARD,
    CSEM_OOC_POTION_DRINK,
    CSEM_PLAY_CARD_SELF,
    CSEM_PLAY_CARD_TARGET,
    CSEM_POT_REW_REPLACE,
    CSEM_POT_REW_SKIP,
    CSEM_POT_REW_TAKE,
    CSEM_REST_HEAL,
    CSEM_REST_SMITH,
    CSEM_SHOP_BUY_CARD,
    CSEM_SHOP_BUY_POTION,
    CSEM_SHOP_BUY_RELIC,
    CSEM_SHOP_LEAVE,
    CSEM_SHOP_REMOVE,
    CSEM_USE_POTION_SELF,
    CSEM_USE_POTION_TARGET,
    ENT_OFF_MONSTER,
    OBS_PREFIX_TOKENS,
    TOK_ENEMY,
    TOK_HAND_CARD,
    TOK_POTION,
)
from sts2.env.vec_env import E2Ev3VectorEnv
from sts2.model.transformer import load_v3_checkpoint


def parse_generated_ids(hpp_path: pathlib.Path) -> dict[str, dict[int, str]]:
    text = hpp_path.read_text()
    out: dict[str, dict[int, str]] = {}
    for enum_name in ("CardId", "MonsterId", "PowerId", "RelicId", "PotionId"):
        m = re.search(rf"enum class {enum_name}\s*:\s*uint16_t\s*\{{(.*?)\}};", text, re.S)
        mapping: dict[int, str] = {}
        if m:
            val = 0
            for line in m.group(1).splitlines():
                line = re.sub(r"//.*", "", line).strip().rstrip(",")
                if not line:
                    continue
                if "=" in line:
                    k, v = line.split("=", 1)
                    val = int(v.strip(), 0)
                    mapping[val] = k.strip()
                else:
                    mapping[val] = line
                val += 1
        out[enum_name] = mapping
    return out


@torch.no_grad()
def run_autopsy(
    ckpt_path: pathlib.Path,
    seeds: list[int],
    episodes_per_seed: int,
    n_envs: int,
    device: torch.device,
    use_ema: bool = False,
    detailed: bool = True,
    character: str = "ironclad",
) -> dict[str, Any]:
    t0 = time.perf_counter()
    ids = parse_generated_ids(ROOT / "cpp/include/sts2/core/generated_ids.hpp")
    card_names = ids["CardId"]
    mon_names = ids["MonsterId"]
    pwr_names = ids["PowerId"]
    name_to_card = {v: k for k, v in card_names.items()}
    name_to_pwr = {v: k for k, v in pwr_names.items()}

    SLOW_PWR = name_to_pwr.get("SLOW_POWER", -1)
    RAGE_CID = name_to_card.get("RAGE", -1)
    JUGG_CID = name_to_card.get("JUGGERNAUT", -1)
    VULN_CIDS = {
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
    VULN_CIDS.discard(-1)
    KEY_POWERS = {
        name_to_card.get(x, -1)
        for x in (
            "JUGGERNAUT", "FEEL_NO_PAIN", "DARK_EMBRACE", "BARRICADE", "DEMON_FORM", "INFLAME",
            "CORRUPTION", "CRIMSON_MANTLE", "METALLICIZE", "EVOLVE", "FIRE_BREATHING",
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
    KEY_POWERS.discard(-1)

    model, ckpt = load_v3_checkpoint(ckpt_path, device, use_ema=use_ema)
    from sts2.env.vec_env import validate_ckpt_character
    validate_ckpt_character(ckpt, character, ckpt_label=str(ckpt_path), allow_subset=True)
    amp_dtype = torch.bfloat16 if device.type == "cuda" else None

    env = E2Ev3VectorEnv(n_envs=n_envs, seed=seeds[0], ascension=10, auto_reset=False, emit_priv=False, character=character)
    if bool((ckpt.get("args") or {}).get("map_dag_v32", False)):
        env.set_map_dag_v32(True)
    env.set_curriculum(0.0, 0.0, 10)

    total_eps = 0
    total_wins = 0
    act1_pass = 0
    act2_pass = 0
    floors: list[int] = []
    win_deck_sizes: list[int] = []
    loss_deck_sizes: list[int] = []
    win_potions_used: list[int] = []
    loss_potions_used: list[int] = []

    death_by_act = collections.Counter()
    death_by_floor = collections.Counter()
    death_by_encounter = collections.Counter()
    death_by_enc_act = collections.defaultdict(collections.Counter)
    death_potions_held = collections.Counter()
    death_with_usable_potion_in_fight = 0
    death_with_usable_potion_on_fatal_turn = 0

    # Macro counters
    card_offered = collections.Counter()
    card_picked = collections.Counter()
    card_rew_screens = 0
    card_rew_skips = 0
    shop_visits = 0
    shop_actions = collections.Counter()
    rest_actions = collections.Counter()
    pot_rew_actions = collections.Counter()
    ooc_pot_actions = collections.Counter()

    # Combat micro counters
    total_combat_turns = 0
    end_turn_with_0cost = 0
    end_turn_with_0cost_no_slow_no_pw = 0
    skipped_0cost_cards = collections.Counter()
    slow_opp_turns = 0
    slow_atk_before_skill = 0
    jugg_rage_opp = 0
    rage_before_jugg = 0
    atk_before_jugg_opp = 0
    atk_before_jugg = 0
    atk_before_power_opp = 0
    atk_before_power = 0
    atk_before_vuln_opp = 0
    atk_before_vuln = 0

    # Track per-episode card deck presence for winrate-given-card
    ep_cards_win = collections.Counter()
    ep_cards_total = collections.Counter()

    for base_seed in seeds:
        waves = math.ceil(episodes_per_seed / n_envs)
        for w in range(waves):
            wave_sz = min(n_envs, episodes_per_seed - w * n_envs)
            env.reset_all(base_seed + w * 100003)
            obs = env.obs_dict()

            done_mask = np.zeros(n_envs, dtype=bool)
            done_mask[wave_sz:] = True
            ep_pot_used = np.zeros(n_envs, dtype=np.int32)
            ep_in_shop = np.zeros(n_envs, dtype=bool)
            ep_fight_had_usable_pot = np.zeros(n_envs, dtype=bool)
            ep_last_is_macro = np.ones(n_envs, dtype=bool)

            for step_i in range(6000):
                if done_mask.all():
                    break
                # Forward pass (strict No-S/L: priv=None, has_priv=None)
                if amp_dtype is not None:
                    with torch.autocast(device_type="cuda", dtype=amp_dtype):
                        logits, _, _, _, _ = model(
                            obs["globals"].to(device, non_blocking=True),
                            obs["relics"].to(device, non_blocking=True),
                            obs["act_types"].to(device, non_blocking=True),
                            obs["act_eids"].to(device, non_blocking=True),
                            obs["act_feats"].to(device, non_blocking=True),
                            obs["deck_eids"].to(device, non_blocking=True),
                            obs["deck_counts"].to(device, non_blocking=True),
                            obs["deck_meta"].to(device, non_blocking=True),
                            obs["relic_eids"].to(device, non_blocking=True),
                            obs["p_pwr_ids"].to(device, non_blocking=True),
                            obs["p_pwr_amts"].to(device, non_blocking=True),
                            obs["e_pwr_tok"].to(device, non_blocking=True),
                            obs["e_pwr_ids"].to(device, non_blocking=True),
                            obs["e_pwr_amts"].to(device, non_blocking=True),
                            obs["cand_mask"].to(device, non_blocking=True),
                            obs["cand_src"].to(device, non_blocking=True),
                            obs["cand_dst"].to(device, non_blocking=True),
                            obs["cand_sem"].to(device, non_blocking=True),
                            obs["cand_feats"].to(device, non_blocking=True),
                            obs["is_macro"].to(device, non_blocking=True),
                        )
                else:
                    logits, _, _, _, _ = model(
                        obs["globals"], obs["relics"], obs["act_types"], obs["act_eids"], obs["act_feats"],
                        obs["deck_eids"], obs["deck_counts"], obs["deck_meta"], obs["relic_eids"],
                        obs["p_pwr_ids"], obs["p_pwr_amts"], obs["e_pwr_tok"], obs["e_pwr_ids"], obs["e_pwr_amts"],
                        obs["cand_mask"], obs["cand_src"], obs["cand_dst"], obs["cand_sem"], obs["cand_feats"],
                        obs["is_macro"],
                    )
                acts = logits.argmax(dim=-1).to(torch.int32).cpu()

                # Pre-step snapshot for detailed diagnostics
                if detailed:
                    acts_np = acts.numpy()
                    is_m_np = obs["is_macro"].numpy()
                    cm_np = obs["cand_mask"].numpy()
                    csem_np = obs["cand_sem"].numpy()
                    csrc_np = obs["cand_src"].numpy()
                    at_np = obs["act_types"].numpy()
                    ae_np = obs["act_eids"].numpy()
                    af_np = obs["act_feats"].numpy()
                    epwr_np = obs["e_pwr_ids"].numpy()
                    epwra_np = obs["e_pwr_amts"].numpy()
                    glob_np = obs["globals"].numpy()

                    # Save pre-step info for death attribution
                    pre_act_eids = ae_np.copy()
                    pre_act_types = at_np.copy()
                    pre_cm = cm_np.copy()
                    pre_csem = csem_np.copy()
                    pre_deck_eids = obs["deck_eids"].numpy().copy()
                    pre_deck_cnts = obs["deck_counts"].numpy().copy()

                    active_idxs = np.where(~done_mask)[0]
                    for i in active_idxs:
                        c = int(acts_np[i])
                        sem = int(csem_np[i, c])
                        m_flag = bool(is_m_np[i])

                        if not m_flag:
                            # Combat step!
                            if ep_last_is_macro[i]:
                                ep_fight_had_usable_pot[i] = False
                            ep_last_is_macro[i] = False
                            ep_in_shop[i] = False

                            valid_c = np.where(cm_np[i] > 0)[0]
                            sems_v = csem_np[i, valid_c]
                            if np.any((sems_v == CSEM_USE_POTION_SELF) | (sems_v == CSEM_USE_POTION_TARGET)):
                                ep_fight_had_usable_pot[i] = True
                            if sem in (CSEM_USE_POTION_SELF, CSEM_USE_POTION_TARGET):
                                ep_pot_used[i] += 1

                            # Map playable hand cards in this state (seq_idx = OBS_PREFIX_TOKENS + slot)
                            playable_cards: dict[int, tuple[int, float, bool, bool, bool, bool]] = {}
                            for k in valid_c:
                                sk = int(csem_np[i, k])
                                if sk in (CSEM_PLAY_CARD_SELF, CSEM_PLAY_CARD_TARGET):
                                    sidx = int(csrc_np[i, k]) - OBS_PREFIX_TOKENS
                                    if 0 <= sidx < at_np.shape[1] and at_np[i, sidx] == TOK_HAND_CARD:
                                        cid = int(ae_np[i, sidx])
                                        cost = float(af_np[i, sidx, 3]) * 5.0
                                        is_atk = af_np[i, sidx, 7] > 0.5
                                        is_skl = af_np[i, sidx, 8] > 0.5
                                        is_pwr = af_np[i, sidx, 9] > 0.5
                                        is_sc = af_np[i, sidx, 10] > 0.5
                                        # Exclude Star-cost, X-Star (f[23] < -0.5), and X-Energy (f[23] > 0.5) cards from "free 0-cost"!
                                        costs_stars_or_x = (af_np[i, sidx, 22] < -0.01) or (af_np[i, sidx, 23] < -0.5) or (af_np[i, sidx, 23] > 0.5)
                                        playable_cards[sidx] = (cid, cost, is_atk, is_skl, is_pwr, is_sc or costs_stars_or_x)

                            has_slow = bool(np.any((epwr_np[i] == SLOW_PWR) & (epwra_np[i] > 0)))
                            pw_warn = bool(glob_np[i, 124] > 0.5)  # Pocketwatch <=3 cards played

                            if sem == CSEM_END_TURN:
                                total_combat_turns += 1
                                zero_c = [v[0] for v in playable_cards.values() if v[1] <= 0.01 and not v[5]]
                                if zero_c:
                                    end_turn_with_0cost += 1
                                    if not has_slow and not pw_warn:
                                        end_turn_with_0cost_no_slow_no_pw += 1
                                        for zcid in zero_c:
                                            skipped_0cost_cards[card_names.get(zcid, f"C{zcid}")] += 1
                            elif sem in (CSEM_PLAY_CARD_SELF, CSEM_PLAY_CARD_TARGET):
                                chosen_sidx = int(csrc_np[i, c]) - OBS_PREFIX_TOKENS
                                if chosen_sidx in playable_cards:
                                    ch_cid, ch_cost, ch_atk, ch_skl, ch_pwr, _ = playable_cards[chosen_sidx]
                                    # 1) Slow enemy: played Attack while playable non-status Skill existed
                                    if has_slow:
                                        has_any_atk = any(v[2] for v in playable_cards.values())
                                        has_any_skl = any(v[3] for v in playable_cards.values())
                                        if has_any_atk and has_any_skl:
                                            slow_opp_turns += 1
                                            if ch_atk:
                                                slow_atk_before_skill += 1
                                    # 2) Rage vs Juggernaut both playable
                                    p_cids = {v[0] for v in playable_cards.values()}
                                    if RAGE_CID in p_cids and JUGG_CID in p_cids:
                                        jugg_rage_opp += 1
                                        if ch_cid == RAGE_CID:
                                            rage_before_jugg += 1
                                    # 3) Attack played while Juggernaut is playable
                                    if JUGG_CID in p_cids and any(v[2] for v in playable_cards.values()):
                                        atk_before_jugg_opp += 1
                                        if ch_atk:
                                            atk_before_jugg += 1
                                    # 4) Attack played while key Power is playable
                                    if (p_cids & KEY_POWERS) and any(v[2] for v in playable_cards.values()):
                                        atk_before_power_opp += 1
                                        if ch_atk:
                                            atk_before_power += 1
                                    # 5) Non-vuln Attack played while Vuln card is playable
                                    if (p_cids & VULN_CIDS) and any(v[2] and (v[0] not in VULN_CIDS) for v in playable_cards.values()):
                                        atk_before_vuln_opp += 1
                                        if ch_atk and (ch_cid not in VULN_CIDS):
                                            atk_before_vuln += 1
                        else:
                            ep_last_is_macro[i] = True
                            valid_c = np.where(cm_np[i] > 0)[0]
                            sems_v = csem_np[i, valid_c]
                            # Card reward screen
                            if np.any(sems_v == CSEM_CARD_REWARD_TAKE):
                                card_rew_screens += 1
                                for k in valid_c:
                                    if csem_np[i, k] == CSEM_CARD_REWARD_TAKE:
                                        sidx = int(csrc_np[i, k]) - OBS_PREFIX_TOKENS
                                        if 0 <= sidx < at_np.shape[1]:
                                            card_offered[int(ae_np[i, sidx])] += 1
                                if sem == CSEM_CARD_REWARD_TAKE:
                                    sidx = int(csrc_np[i, c]) - OBS_PREFIX_TOKENS
                                    if 0 <= sidx < at_np.shape[1]:
                                        card_picked[int(ae_np[i, sidx])] += 1
                                elif sem == CSEM_CARD_REWARD_SKIP:
                                    card_rew_skips += 1
                            # Shop
                            if np.any(sems_v == CSEM_SHOP_LEAVE):
                                if not ep_in_shop[i]:
                                    shop_visits += 1
                                    ep_in_shop[i] = True
                                if sem in (CSEM_SHOP_BUY_CARD, CSEM_SHOP_BUY_RELIC, CSEM_SHOP_BUY_POTION, CSEM_SHOP_REMOVE, CSEM_SHOP_LEAVE):
                                    shop_actions[sem] += 1
                            else:
                                ep_in_shop[i] = False
                            # Rest
                            if sem in (CSEM_REST_HEAL, CSEM_REST_SMITH):
                                rest_actions[sem] += 1
                            # Potion reward
                            if sem in (CSEM_POT_REW_TAKE, CSEM_POT_REW_REPLACE, CSEM_POT_REW_SKIP):
                                pot_rew_actions[sem] += 1
                            # OOC potion
                            if sem in (CSEM_OOC_POTION_DRINK, CSEM_OOC_POTION_DISCARD):
                                ooc_pot_actions[sem] += 1
                                if sem == CSEM_OOC_POTION_DRINK:
                                    ep_pot_used[i] += 1

                obs, info = env.step(acts)
                dones_np = info["dones"].numpy() == 1
                newly_done = dones_np & (~done_mask)
                if newly_done.any():
                    wons_np = info["wons"].numpy() == 1
                    acts_ep_np = info["ep_act"].numpy()
                    flr_ep_np = info["ep_floor"].numpy()
                    for i in np.where(newly_done)[0]:
                        done_mask[i] = True
                        total_eps += 1
                        won = bool(wons_np[i])
                        act_r = int(acts_ep_np[i])
                        flr_r = int(flr_ep_np[i])
                        floors.append(flr_r)
                        if won:
                            total_wins += 1
                            act1_pass += 1
                            act2_pass += 1
                        else:
                            if act_r >= 2:
                                act1_pass += 1
                            if act_r >= 3:
                                act2_pass += 1

                        if detailed:
                            # Final deck size & unique cards
                            d_cnts = pre_deck_cnts[i].sum(axis=-1)
                            deck_sz = int(d_cnts.sum())
                            unique_cids = set(int(pre_deck_eids[i, j]) for j in range(len(d_cnts)) if d_cnts[j] > 0 and pre_deck_eids[i, j] > 0)
                            for cid in unique_cids:
                                ep_cards_total[cid] += 1
                                if won:
                                    ep_cards_win[cid] += 1

                            if won:
                                win_deck_sizes.append(deck_sz)
                                win_potions_used.append(int(ep_pot_used[i]))
                            else:
                                loss_deck_sizes.append(deck_sz)
                                loss_potions_used.append(int(ep_pot_used[i]))
                                death_by_act[act_r] += 1
                                death_by_floor[flr_r] += 1

                                # Enemies alive on death turn
                                en_slots = np.where(pre_act_types[i] == TOK_ENEMY)[0]
                                en_names = sorted(mon_names.get(int(pre_act_eids[i, s]) - ENT_OFF_MONSTER, f"M{pre_act_eids[i, s]}") for s in en_slots)
                                enc_key = " + ".join(en_names) if en_names else "NON_COMBAT_OR_EVENT"
                                death_by_encounter[enc_key] += 1
                                death_by_enc_act[act_r][enc_key] += 1

                                # Potions held on death turn
                                pot_slots = np.where(pre_act_types[i] == TOK_POTION)[0]
                                death_potions_held[len(pot_slots)] += 1
                                if ep_fight_had_usable_pot[i]:
                                    death_with_usable_potion_in_fight += 1
                                v_c = np.where(pre_cm[i] > 0)[0]
                                v_s = pre_csem[i, v_c]
                                if np.any((v_s == CSEM_USE_POTION_SELF) | (v_s == CSEM_USE_POTION_TARGET)):
                                    death_with_usable_potion_on_fatal_turn += 1

                                # Room type from globals: check boss/elite flags in globals
                                # globals[3]=is_elite, globals[4]=is_boss, globals[5]=boss_stage? Let's use floor/act + encounter!

            # Count any timed-out episodes (>=6000 steps) as losses at their actual (act, floor) (zero upward WR bias!)
            if not done_mask.all():
                acts_ep_np = info["ep_act"].numpy()
                flr_ep_np = info["ep_floor"].numpy()
                for i in np.where(~done_mask)[0]:
                    done_mask[i] = True
                    total_eps += 1
                    act_r = int(acts_ep_np[i])
                    flr_r = int(flr_ep_np[i])
                    floors.append(flr_r)
                    if act_r >= 2:
                        act1_pass += 1
                    if act_r >= 3:
                        act2_pass += 1
                    if detailed:
                        death_by_act[act_r] += 1
                        death_by_floor[flr_r] += 1
                        death_by_encounter["TIMEOUT_6000_STEPS"] += 1
                        death_by_enc_act[act_r]["TIMEOUT_6000_STEPS"] += 1

    env.close()
    dt = time.perf_counter() - t0
    wr = total_wins / max(1, total_eps)
    ci95 = 1.96 * math.sqrt(wr * (1.0 - wr) / max(1, total_eps))

    res: dict[str, Any] = {
        "ckpt": str(ckpt_path),
        "use_ema": use_ema,
        "ckpt_update": ckpt.get("update"),
        "ckpt_steps": ckpt.get("global_steps"),
        "total_eps": total_eps,
        "wins": total_wins,
        "wr": wr,
        "ci95": ci95,
        "act1_pass": act1_pass / max(1, total_eps),
        "act2_pass": act2_pass / max(1, total_eps),
        "mean_floor": float(np.mean(floors)) if floors else 0.0,
        "elapsed_s": dt,
    }
    if detailed:
        losses = total_eps - total_wins
        # Card pick rates for offered >= 30
        pick_rates = []
        for cid, off in card_offered.items():
            if off >= 30:
                pk = card_picked.get(cid, 0)
                pick_rates.append((pk / off, pk, off, card_names.get(cid, f"C{cid}")))
        pick_rates.sort(reverse=True)

        # Archetype cards of interest
        watch_cards = [
            "FEEL_NO_PAIN", "DARK_EMBRACE", "CORRUPTION", "BURNING_PACT", "SECOND_WIND", "TRUE_GRIT",
            "FEED", "OFFERING", "BARRICADE", "DEMON_FORM", "JUGGERNAUT", "RAGE", "CRIMSON_MANTLE",
            "STONE_ARMOR", "IMPERVIOUS", "SHOCKWAVE", "BODY_SLAM", "SHRUG_IT_OFF", "POMMEL_STRIKE",
            "BATTLE_TRANCE", "FIEND_FIRE", "WHIRLWIND", "REAPER", "LIMIT_BREAK", "INFLAME", "SPOT_WEAKNESS",
            "ENTRENCH", "EXHUME", "HEADBUTT", "DISARM", "FLAME_BARRIER", "UPPERCUT", "BLOODLETTING",
        ]
        watch_stats = {}
        for cn in watch_cards:
            cid = name_to_card.get(cn)
            if cid is None:
                continue
            off = card_offered.get(cid, 0)
            pk = card_picked.get(cid, 0)
            et = ep_cards_total.get(cid, 0)
            ew = ep_cards_win.get(cid, 0)
            watch_stats[cn] = {
                "offered": off,
                "picked": pk,
                "pick_rate": round(pk / off, 4) if off > 0 else None,
                "in_deck_eps": et,
                "wr_with_card": round(ew / et, 4) if et >= 5 else None,
            }

        res["detailed"] = {
            "losses": losses,
            "death_by_act": dict(sorted(death_by_act.items())),
            "death_top_encounters_all": death_by_encounter.most_common(20),
            "death_top_encounters_act1": death_by_enc_act[1].most_common(10),
            "death_top_encounters_act2": death_by_enc_act[2].most_common(10),
            "death_top_encounters_act3": death_by_enc_act[3].most_common(12),
            "potions": {
                "death_potions_held_dist": dict(sorted(death_potions_held.items())),
                "death_with_ge1_potion_pct": sum(v for k, v in death_potions_held.items() if k >= 1) / max(1, losses),
                "death_with_usable_potion_in_fight_pct": death_with_usable_potion_in_fight / max(1, losses),
                "death_with_usable_potion_on_fatal_turn_pct": death_with_usable_potion_on_fatal_turn / max(1, losses),
                "avg_potions_used_win": float(np.mean(win_potions_used)) if win_potions_used else 0.0,
                "avg_potions_used_loss": float(np.mean(loss_potions_used)) if loss_potions_used else 0.0,
                "pot_rew_take": pot_rew_actions[CSEM_POT_REW_TAKE],
                "pot_rew_replace": pot_rew_actions[CSEM_POT_REW_REPLACE],
                "pot_rew_skip": pot_rew_actions[CSEM_POT_REW_SKIP],
                "ooc_drink": ooc_pot_actions[CSEM_OOC_POTION_DRINK],
                "ooc_discard": ooc_pot_actions[CSEM_OOC_POTION_DISCARD],
            },
            "macro": {
                "avg_deck_size_win": float(np.mean(win_deck_sizes)) if win_deck_sizes else 0.0,
                "avg_deck_size_loss": float(np.mean(loss_deck_sizes)) if loss_deck_sizes else 0.0,
                "card_rew_screens": card_rew_screens,
                "card_rew_skip_rate": card_rew_skips / max(1, card_rew_screens),
                "shop_visits": shop_visits,
                "shop_remove_per_visit": shop_actions[CSEM_SHOP_REMOVE] / max(1, shop_visits),
                "shop_buy_card_per_visit": shop_actions[CSEM_SHOP_BUY_CARD] / max(1, shop_visits),
                "shop_buy_relic_per_visit": shop_actions[CSEM_SHOP_BUY_RELIC] / max(1, shop_visits),
                "shop_buy_potion_per_visit": shop_actions[CSEM_SHOP_BUY_POTION] / max(1, shop_visits),
                "rest_heal": rest_actions[CSEM_REST_HEAL],
                "rest_smith": rest_actions[CSEM_REST_SMITH],
                "rest_smith_rate": rest_actions[CSEM_REST_SMITH] / max(1, rest_actions[CSEM_REST_HEAL] + rest_actions[CSEM_REST_SMITH]),
                "top25_pick_rates": [(n, round(r * 100, 1), pk, off) for r, pk, off, n in pick_rates[:25]],
                "bottom10_pick_rates": [(n, round(r * 100, 1), pk, off) for r, pk, off, n in pick_rates[-10:]],
                "watch_cards": watch_stats,
            },
            "combat_micro": {
                "total_combat_turns": total_combat_turns,
                "end_turn_with_0cost_rate": end_turn_with_0cost / max(1, total_combat_turns),
                "end_turn_with_0cost_clean_rate": end_turn_with_0cost_no_slow_no_pw / max(1, total_combat_turns),
                "top_skipped_0cost_cards": skipped_0cost_cards.most_common(12),
                "slow_opp_turns": slow_opp_turns,
                "slow_atk_before_skill_rate": slow_atk_before_skill / max(1, slow_opp_turns),
                "jugg_rage_opp": jugg_rage_opp,
                "rage_before_jugg_rate": rage_before_jugg / max(1, jugg_rage_opp),
                "atk_before_jugg_opp": atk_before_jugg_opp,
                "atk_before_jugg_rate": atk_before_jugg / max(1, atk_before_jugg_opp),
                "atk_before_power_opp": atk_before_power_opp,
                "atk_before_power_rate": atk_before_power / max(1, atk_before_power_opp),
                "atk_before_vuln_opp": atk_before_vuln_opp,
                "atk_before_vuln_rate": atk_before_vuln / max(1, atk_before_vuln_opp),
            },
        }
    return res


def main() -> None:
    p = argparse.ArgumentParser()
    p.add_argument("--ckpt", type=str, required=True)
    p.add_argument("--ema", action="store_true")
    p.add_argument("--seeds", type=str, default="99999,990001")
    p.add_argument("--eps-per-seed", type=int, default=512)
    p.add_argument("--n-envs", type=int, default=256)
    p.add_argument("--fast", action="store_true", help="Skip detailed per-step audit")
    p.add_argument("--character", choices=["ironclad", "silent", "mixed", "fool", "necrobinder", "regent", "defect", "mixed_all"], default="ironclad")
    p.add_argument("--out", type=str, default="")
    args = p.parse_args()

    device = torch.device("cuda" if torch.cuda.is_available() else "cpu")
    seeds = [int(x) for x in args.seeds.split(",") if x.strip()]
    res = run_autopsy(
        pathlib.Path(args.ckpt),
        seeds=seeds,
        episodes_per_seed=args.eps_per_seed,
        n_envs=args.n_envs,
        device=device,
        use_ema=args.ema,
        detailed=not args.fast,
        character=args.character,
    )
    if args.out:
        out_p = pathlib.Path(args.out)
        out_p.parent.mkdir(parents=True, exist_ok=True)
        out_p.write_text(json.dumps(res, indent=2))
    print(f"=== AUTOPSY SUMMARY: {args.ckpt} (ema={args.ema}) ===")
    print(f"  Episodes={res['total_eps']} | WR={res['wr']*100:.2f}% ± {res['ci95']*100:.2f}% | Act1={res['act1_pass']*100:.2f}% | Act2={res['act2_pass']*100:.2f}% | Floor={res['mean_floor']:.2f} | Time={res['elapsed_s']:.1f}s")
    if "detailed" in res:
        d = res["detailed"]
        print(f"  Deaths ({d['losses']}): by Act = {d['death_by_act']}")
        print("  Top Act 1 Killers:", d["death_top_encounters_act1"][:6])
        print("  Top Act 2 Killers:", d["death_top_encounters_act2"][:6])
        print("  Top Act 3 Killers:", d["death_top_encounters_act3"][:8])
        pot = d["potions"]
        print(f"  Potions: held@death={pot['death_potions_held_dist']} (>=1: {pot['death_with_ge1_potion_pct']*100:.1f}%, usable_in_fight: {pot['death_with_usable_potion_in_fight_pct']*100:.1f}%, usable_on_fatal_turn: {pot['death_with_usable_potion_on_fatal_turn_pct']*100:.1f}%)")
        print(f"           used/run win={pot['avg_potions_used_win']:.2f} loss={pot['avg_potions_used_loss']:.2f} | rew take/rep/skip={pot['pot_rew_take']}/{pot['pot_rew_replace']}/{pot['pot_rew_skip']} | ooc drink/disc={pot['ooc_drink']}/{pot['ooc_discard']}")
        mac = d["macro"]
        print(f"  Macro: deck_sz win={mac['avg_deck_size_win']:.1f} loss={mac['avg_deck_size_loss']:.1f} | skip={mac['card_rew_skip_rate']*100:.1f}% | shop/visit rem={mac['shop_remove_per_visit']*100:.1f}% card={mac['shop_buy_card_per_visit']*100:.1f}% rel={mac['shop_buy_relic_per_visit']*100:.1f}% pot={mac['shop_buy_potion_per_visit']*100:.1f}% | smith={mac['rest_smith_rate']*100:.1f}%")
        print("  Top 15 Pick Rates:", mac["top25_pick_rates"][:15])
        mic = d["combat_micro"]
        print(f"  Combat Micro ({mic['total_combat_turns']} turns):")
        print(f"    EndTurn w/ 0-cost playable: {mic['end_turn_with_0cost_rate']*100:.2f}% (clean no-Slow/PW: {mic['end_turn_with_0cost_clean_rate']*100:.2f}%) | top={mic['top_skipped_0cost_cards'][:6]}")
        print(f"    Slow enemy Atk-before-Skill: {mic['slow_atk_before_skill_rate']*100:.1f}% ({mic['slow_opp_turns']} opps)")
        print(f"    Rage-before-Jugg: {mic['rage_before_jugg_rate']*100:.1f}% ({mic['jugg_rage_opp']} opps) | Atk-before-Jugg: {mic['atk_before_jugg_rate']*100:.1f}% ({mic['atk_before_jugg_opp']} opps)")
        print(f"    Atk-before-Power: {mic['atk_before_power_rate']*100:.1f}% ({mic['atk_before_power_opp']} opps) | Atk-before-Vuln: {mic['atk_before_vuln_rate']*100:.1f}% ({mic['atk_before_vuln_opp']} opps)")


if __name__ == "__main__":
    main()
