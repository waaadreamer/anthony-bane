#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "sts2/search/mcts_v4_opt.hpp"

namespace sts2::search {

struct AuditEnvTurnState {
    int32_t prev_floor = -1;
    int32_t prev_turn = -1;
    bool turn_had_0pot_lethal = false;
    int32_t turn_lethal_depth = 0;
    int32_t turn_lethal_fa = -1;
    bool turn_started_ori_zero = false;
    int32_t turn_attacks_played = 0;
    int32_t turn_blocks_played = 0;
    bool turn_drank_flex = false;
    bool turn_drank_speed = false;
    bool turn_drank_energy = false;
    bool turn_played_btrance = false;
    uint16_t btrance_pre_draw_ids[MAX_HAND] = {};
    int btrance_pre_draw_cnt = 0;
    bool prev_act_valid = false;
    int32_t prev_act = -1;
    CombatState prev_state{};
};

struct AuditCatStat {
    uint64_t total = 0;
    uint64_t greedy = 0;
    uint64_t searched = 0;
    std::vector<std::string> examples;
};

struct BlunderAuditorV1 {
    bool enabled = false;
    std::vector<AuditEnvTurnState> env_ts;
    std::mutex mu;
    uint64_t total_combat_decs = 0;
    uint64_t total_searched_decs = 0;
    std::map<std::string, AuditCatStat> cats;

    void init(size_t n_envs, bool en) {
        enabled = en;
        env_ts.assign(n_envs, AuditEnvTurnState{});
        std::lock_guard<std::mutex> lk(mu);
        total_combat_decs = 0;
        total_searched_decs = 0;
        cats.clear();
    }

    void reset_env(size_t i) {
        if (i < env_ts.size()) env_ts[i] = AuditEnvTurnState{};
    }

    static int potion_slot_of(int32_t act) noexcept {
        if (act >= 61 && act <= 78) return (act - 61) / 6;
        if (act >= 100 && act <= 111) return 3 + (act - 100) / 6;
        if (act >= ACT_EXT_COMBAT_POT_START && act < ACT_EXT_COMBAT_POT_START + (MAX_POTIONS - 5) * 6)
            return 5 + (act - ACT_EXT_COMBAT_POT_START) / 6;
        return -1;
    }

    static std::string describe_act(const CombatState& cs, int32_t act) {
        char buf[128];
        if (act == 0) return "END_TURN";
        if (act >= 1 && act <= 60) {
            int h = (act - 1) / 6, t = (act - 1) % 6;
            if (h < cs.player.hand.count) {
                const auto& c = cs.player.hand.cards[h];
                std::snprintf(buf, sizeof(buf), "PLAY[h=%d cid=%d%s->t%d]",
                              h, (int)c.id, (c.flags & CF_UPGRADED) ? "+" : "", t);
                return buf;
            }
        }
        if (is_combat_potion_action_v4(act)) {
            int sl = potion_slot_of(act);
            int pid = (sl >= 0 && sl < MAX_POTIONS) ? (int)cs.player.potions[sl] : -1;
            std::snprintf(buf, sizeof(buf), "POT[sl=%d pid=%d a=%d]", sl, pid, act);
            return buf;
        }
        std::snprintf(buf, sizeof(buf), "ACT[%d]", act);
        return buf;
    }

    static std::string describe_state(const RunState& r) {
        const auto& cs = r.combat;
        const auto& p = cs.player;
        char buf[512];
        int pos = std::snprintf(buf, sizeof(buf), "ch=%d A%dF%d T%d HP=%d/%d B=%d E=%d S=%d",
                                (int)r.character, (int)r.act, (int)r.floor, (int)p.turn_num,
                                (int)p.hp, (int)p.max_hp, (int)p.block, (int)p.energy, (int)p.stars);
        if (p.relic_mask & RF_ORICHALCUM) pos += std::snprintf(buf + pos, sizeof(buf) - pos, " Ori");
        if (p.relic_mask & RF_PEN_NIB) pos += std::snprintf(buf + pos, sizeof(buf) - pos, " PN=%d", (int)p.pen_nib_ctr);
        pos += std::snprintf(buf + pos, sizeof(buf) - pos, " En=[");
        for (int i = 0; i < cs.num_enemies && pos < (int)sizeof(buf) - 80; ++i) {
            const auto& e = cs.enemies[i];
            if (!e.alive || (e.flags & EF_REVIVING)) continue;
            const int d = (e.intent_hits > 0 && e.intent_dmg > 0) ? (int)e.intent_dmg * (int)e.intent_hits : 0;
            const int ps = (int)e.powers.get(PowerId::POISON_POWER);
            const int dm = (int)e.powers.get(PowerId::DOOM_POWER);
            pos += std::snprintf(buf + pos, sizeof(buf) - pos, "t%d(hp=%d,d=%d", i, (int)e.hp, d);
            if (ps > 0) pos += std::snprintf(buf + pos, sizeof(buf) - pos, ",p=%d", ps);
            if (dm > 0) pos += std::snprintf(buf + pos, sizeof(buf) - pos, ",dm=%d", dm);
            pos += std::snprintf(buf + pos, sizeof(buf) - pos, ") ");
        }
        pos += std::snprintf(buf + pos, sizeof(buf) - pos, "] H=[");
        for (int h = 0; h < p.hand.count && pos < (int)sizeof(buf) - 24; ++h) {
            const auto& c = p.hand.cards[h];
            pos += std::snprintf(buf + pos, sizeof(buf) - pos, "%d%s,", (int)c.id, (c.flags & CF_UPGRADED) ? "+" : "");
        }
        if (pos < (int)sizeof(buf) - 2) std::snprintf(buf + pos, sizeof(buf) - pos, "]");
        return buf;
    }

    void record(const char* key, bool was_srch, const std::string& ex) {
        std::lock_guard<std::mutex> lk(mu);
        auto& st = cats[key];
        st.total++;
        if (was_srch) st.searched++; else st.greedy++;
        if (st.examples.size() < 4) st.examples.push_back(ex);
    }

    static bool card_draws_when_no_nodraw(const CombatState& cs, int32_t act) noexcept {
        CombatState tmp = cs;
        sanitize_combat_for_strict_det(tmp);
        tmp.player.powers.set(PowerId::NO_DRAW_POWER, 0);
        const auto d0 = tmp.player.cards_drawn_combat;
        if (!step_action(tmp, act)) return false;
        return tmp.player.cards_drawn_combat > d0;
    }

    static bool is_forge_card(CardId id) noexcept {
        switch (id) {
            case CardId::BEAT_INTO_SHAPE:
            case CardId::CONQUEROR:
            case CardId::FURNACE:
            case CardId::GLOW:
            case CardId::HAMMER_TIME:
            case CardId::HEAVENLY_DRILL:
            case CardId::KINGLY_KICK:
            case CardId::KINGLY_PUNCH:
            case CardId::MONARCHS_GAZE:
            case CardId::REFINE_BLADE:
            case CardId::SOLAR_STRIKE:
            case CardId::SUMMON_FORTH:
            case CardId::SUPERMASSIVE:
                return true;
            default:
                return false;
        }
    }

    static bool is_pure_draw_or_block_or_buff_zero_effect(const CombatState& pre, const CombatState& post) noexcept {
        if (post.done || post.choice.mode != CHOICE_NONE) return false;
        const auto& p0 = pre.player;
        const auto& p1 = post.player;
        if (p1.hp != p0.hp || p1.block != p0.block) return false;
        if (p1.energy > p0.energy || p1.stars > p0.stars) return false;
        if (p1.cards_drawn_combat != p0.cards_drawn_combat) return false;
        if (p1.draw.count != p0.draw.count || p1.exhaust.count != p0.exhaust.count) return false;
        if (p1.cards_generated_combat != p0.cards_generated_combat) return false;
        if (!tf_full_player_state_unchanged_v11(pre, post)) return false;
        if (sum_alive_enemy_hp(post) != sum_alive_enemy_hp(pre)) return false;
        for (int i = 0; i < pre.num_enemies; ++i) {
            if (!pre.enemies[i].alive) continue;
            if (pre.enemies[i].block != post.enemies[i].block) return false;
            if (pre.enemies[i].powers.count != post.enemies[i].powers.count) return false;
            for (int k = 0; k < pre.enemies[i].powers.count; ++k) {
                if (post.enemies[i].powers.get(pre.enemies[i].powers.slots[k].id) != pre.enemies[i].powers.slots[k].amount)
                    return false;
            }
        }
        return true;
    }

    void audit_step(
        size_t env_i,
        const RunState& rs,
        const uint8_t* cm,
        const int32_t* cea,
        int32_t chosen_cand,
        bool was_srch)
    {
        if (!enabled || env_i >= env_ts.size()) return;
        if (rs.done || rs.phase != PHASE_COMBAT || rs.combat.done) {
            env_ts[env_i].prev_floor = -1;
            env_ts[env_i].prev_turn = -1;
            env_ts[env_i].prev_act_valid = false;
            return;
        }
        if (chosen_cand < 0 || chosen_cand >= OBS_MAX_CANDS || !cm[chosen_cand]) return;
        const int32_t act = cea[chosen_cand];
        {
            std::lock_guard<std::mutex> lk(mu);
            total_combat_decs++;
            if (was_srch) total_searched_decs++;
        }

        auto& ts = env_ts[env_i];
        const auto& cs = rs.combat;
        const auto& p = cs.player;

        if (cs.choice.mode == CHOICE_NONE) {
            if (rs.floor != ts.prev_floor || p.turn_num != ts.prev_turn) {
                ts.prev_floor = rs.floor;
                ts.prev_turn = p.turn_num;
                ts.turn_started_ori_zero = ((p.relic_mask & RF_ORICHALCUM) != 0 && p.block == 0);
                ts.turn_attacks_played = 0;
                ts.turn_blocks_played = 0;
                ts.turn_drank_flex = false;
                ts.turn_drank_speed = false;
                ts.turn_drank_energy = false;
                ts.turn_played_btrance = false;
                ts.btrance_pre_draw_cnt = 0;
                ts.prev_act_valid = false;
                ts.turn_had_0pot_lethal = false;
                ts.turn_lethal_depth = 0;
                ts.turn_lethal_fa = -1;
                // Check multi-card 0-potion lethal at turn start if no meta/carryover/heal protection
                if (!has_unprimed_carryover_relic_v4(rs) &&
                    !tf_has_playable_alchemize(rs) &&
                    !tf_has_meta_card_in_deck_piles(cs))
                {
                    bool has_heal = false;
                    for (int h = 0; h < p.hand.count; ++h) {
                        const CardId cid = p.hand.cards[h].id;
                        if (cid == CardId::FEED || cid == CardId::ALCHEMIZE || cid == CardId::HAND_OF_GREED) {
                            has_heal = true; break;
                        }
                    }
                    if (!has_heal) {
                        bool any_w = false;
                        int32_t wc = find_safe_1card_lethal_v10(rs, cm, cea, nullptr, any_w);
                        if (wc >= 0) {
                            ts.turn_had_0pot_lethal = true;
                            ts.turn_lethal_fa = cea[wc];
                        }
                    }
                }
            }

            CombatState root_det = cs;
            sanitize_combat_for_strict_det(root_det);
            const int alive_root = count_targetable_alive_enemies(root_det);
            const int32_t root_ehp = sum_alive_enemy_hp(root_det);
            TfEotSummary eot0{};
            const bool has_eot0 = make_eot_summary_v10(root_det, root_ehp, eot0) && eot0.et_det;
            const char* tag = was_srch ? "[SRCH] " : "[GRDY] ";

            // Check back-to-back pairwise order mistake (R3a): agent ACTUALLY played prev_act then act!
            if (ts.prev_act_valid && ts.prev_act >= 1 && ts.prev_act <= 60 && act >= 1 && act <= 60) {
                // Map `act` back to `ts.prev_state` hand slot (excluding prev_act's slot)
                const int h_cur = (act - 1) / 6;
                const int t_cur = (act - 1) % 6;
                const int h_prev = (ts.prev_act - 1) / 6;
                if (h_cur < p.hand.count) {
                    const CardInstance& cur_c = p.hand.cards[h_cur];
                    for (int hp = 0; hp < ts.prev_state.player.hand.count; ++hp) {
                        if (hp == h_prev) continue;
                        if (card_canonical_eq(ts.prev_state.player.hand.cards[hp], cur_c)) {
                            const int32_t act_in_prev = 1 + hp * 6 + t_cur;
                            const int prev_alive = count_targetable_alive_enemies(ts.prev_state);
                            const int32_t prev_ehp = sum_alive_enemy_hp(ts.prev_state);
                            if (pair_order_strictly_better_v10(ts.prev_state, prev_alive, prev_ehp, ts.prev_act, act_in_prev)) {
                                record("R3a_PAIR_ORDER_BLUNDER_ACTUAL", was_srch,
                                       std::string(tag) + describe_act(ts.prev_state, ts.prev_act) +
                                       " THEN " + describe_act(ts.prev_state, act_in_prev) +
                                       " (reversing strictly better!) | " + describe_state(rs));
                            }
                            break;
                        }
                    }
                }
            }

            // Track N4a (REAL battle_trance draw-block: ACTUALLY played a draw card AFTER Battle Trance!)
            if (act >= 1 && act <= 60) {
                const int h = (act - 1) / 6;
                if (h < p.hand.count) {
                    const auto& hc = p.hand.cards[h];
                    const auto m = get_card_meta(hc.id);
                    const auto ct = get_effective_card_type(hc, m);
                    if (ts.turn_played_btrance && p.powers.get(PowerId::NO_DRAW_POWER) > 0 &&
                        card_draws_when_no_nodraw(cs, act))
                    {
                        bool was_in_hand_before = false;
                        for (int k = 0; k < ts.btrance_pre_draw_cnt; ++k) {
                            if (ts.btrance_pre_draw_ids[k] == static_cast<uint16_t>(hc.id)) {
                                was_in_hand_before = true;
                                ts.btrance_pre_draw_ids[k] = 0xFFFFu;
                                break;
                            }
                        }
                        if (was_in_hand_before) {
                            record("N4a_DRAW_CARD_WASTED_BY_NO_DRAW", was_srch,
                                   std::string(tag) + describe_act(cs, act) + " under NO_DRAW (was in hand before BT!) | " + describe_state(rs));
                        }
                    }
                    if (hc.id == CardId::BATTLE_TRANCE) {
                        ts.turn_played_btrance = true;
                        ts.btrance_pre_draw_cnt = 0;
                        for (int hh = 0; hh < p.hand.count && ts.btrance_pre_draw_cnt < MAX_HAND; ++hh) {
                            if (hh == h) continue;
                            if (can_play_card_untargeted(cs, hh)) {
                                ts.btrance_pre_draw_ids[ts.btrance_pre_draw_cnt++] = static_cast<uint16_t>(p.hand.cards[hh].id);
                            }
                        }
                    }
                    if (ct == CT_ATTACK) ts.turn_attacks_played++;
                    if (((hc.flags & CF_UPGRADED) ? m.upg_blk : m.base_blk) > 0) ts.turn_blocks_played++;
                }
            } else if (is_combat_potion_action_v4(act)) {
                int sl = potion_slot_of(act);
                if (sl >= 0 && sl < MAX_POTIONS) {
                    PotionId pid = p.potions[sl];
                    if (pid == PotionId::FLEX_POTION) ts.turn_drank_flex = true;
                    if (pid == PotionId::SPEED_POTION) ts.turn_drank_speed = true;
                    if (pid == PotionId::ENERGY_POTION) ts.turn_drank_energy = true;
                }
            }

            // N1: Missed 0-pot lethal at END_TURN
            if (act == 0 && ts.turn_had_0pot_lethal && has_eot0 && !eot0.won) {
                const int hp_lost = std::max(0, (int)p.hp - eot0.hp_eot);
                record(hp_lost > 0 ? "N1a_MISSED_LETHAL_TOOK_DMG" : "N1b_MISSED_LETHAL_NO_DMG", was_srch,
                       std::string(tag) + "END_TURN missed lethal (hp_lost=" + std::to_string(hp_lost) +
                       ") | " + describe_state(rs));
            }

            // N9a: Orichalcum actually destroyed
            if (act == 0 && ts.turn_started_ori_zero && p.block > 0 && p.block < 6 && has_eot0 && eot0.hp_eot < p.hp) {
                record("N9a_ORICHALCUM_DESTROYED", was_srch,
                       std::string(tag) + "Ended with Ori Blk=" + std::to_string((int)p.block) +
                       " | " + describe_state(rs));
            }

            // N5c: Wasted Flex/Speed/Energy potion at END_TURN
            if (act == 0 && ((ts.turn_drank_flex && ts.turn_attacks_played == 0) ||
                             (ts.turn_drank_speed && ts.turn_blocks_played == 0) ||
                             (ts.turn_drank_energy && p.energy >= 2)))
            {
                record("N5c_POTION_WASTED_ENDTURN", was_srch,
                       std::string(tag) + "flex=" + std::to_string(ts.turn_drank_flex) +
                       " spd=" + std::to_string(ts.turn_drank_speed) +
                       " eng=" + std::to_string(ts.turn_drank_energy) + " | " + describe_state(rs));
            }

            // B2: END_TURN with playable strictly-better card (not blocked by Velvet Choker / Pocketwatch)
            if (act == 0 && has_eot0 && !eot0.won && !has_unprimed_carryover_relic_v4(rs)) {
                const bool has_time_limit = ((p.relic_mask2 & RF2_VELVET_CHOKER) != 0) ||
                                            ((p.relic_mask & RF_POCKETWATCH) != 0 && p.cards_played_turn == 3);
                if (!has_time_limit) {
                    for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                        if (!cm[c]) continue;
                        const int32_t ea = cea[c];
                        if (ea < 1 || ea > 60) continue;
                        CombatState sc = root_det;
                        if (!step_action(sc, ea)) continue;
                        if (sc.choice.mode != CHOICE_NONE || step_used_nondet_rng(root_det, sc, alive_root)) continue;
                        TfEotSummary eotc{};
                        if (make_eot_summary_v10(sc, root_ehp, eotc) && eotc.et_det && tf_eot_dominates(eotc, eot0)) {
                            record("B2_ENDTURN_WASTED_PLAYABLE", was_srch,
                                   std::string(tag) + "END_TURN skipped " + describe_act(cs, ea) +
                                   " (hp " + std::to_string(eot0.hp_eot) + "->" + std::to_string(eotc.hp_eot) +
                                   ", dmg " + std::to_string(eot0.dmg_dealt) + "->" + std::to_string(eotc.dmg_dealt) +
                                   ") | " + describe_state(rs));
                            break;
                        }
                    }
                }
            }

            // N5a: Drinking potion when 0-pot lethal ALREADY exists
            if (is_combat_potion_action_v4(act) && !has_unprimed_carryover_relic_v4(rs) &&
                !tf_has_playable_alchemize(rs) && !tf_has_meta_card_in_deck_piles(cs))
            {
                bool any_w = false;
                if (find_safe_1card_lethal_v10(rs, cm, cea, nullptr, any_w) >= 0) {
                    record("N5a_POTION_WHEN_0POT_LETHAL", was_srch,
                           std::string(tag) + describe_act(cs, act) + " | " + describe_state(rs));
                }
            }

            // Card-play audits (act in 1..60)
            if (act >= 1 && act <= 60) {
                const int h = (act - 1) / 6;
                const int t_ch = (act - 1) % 6;
                if (h < p.hand.count) {
                    const auto& hc = p.hand.cards[h];
                    const auto m = get_card_meta(hc.id);
                    const auto ct = get_effective_card_type(hc, m);
                    const auto tt = get_combat_card_target(root_det, hc, m);

                    // R3e: Zero-effect card play (spent energy/card with literally 0 state improvement)
                    CombatState s1 = root_det;
                    const bool s1_ok = step_action(s1, act) && !s1.done && s1.choice.mode == CHOICE_NONE &&
                                       !step_used_nondet_rng(root_det, s1, alive_root);
                    if (s1_ok && is_pure_draw_or_block_or_buff_zero_effect(root_det, s1)) {
                        // Exclude cards that intentionally exhaust/trigger relics like Ink Bottle/Letter Opener/Nunchaku
                        const bool has_play_trigger =
                            ((p.relic_mask & (RF_LETTER_OPENER | RF_ORNAMENTAL_FAN |
                                              RF_KUNAI | RF_SHURIKEN | RF_NUNCHAKU | RF_PEN_NIB)) != 0) ||
                            (p.powers.get(PowerId::AFTERIMAGE_POWER) > 0) ||
                            (p.powers.get(PowerId::FEEL_NO_PAIN_POWER) > 0) ||
                            (p.powers.get(PowerId::DARK_EMBRACE_POWER) > 0);
                        if (!has_play_trigger) {
                            record("R3e_ZERO_EFFECT_CARD", was_srch,
                                   std::string(tag) + describe_act(cs, act) + " | " + describe_state(rs));
                        }
                    }

                    // B1: Pure defensive skill waste (EOT dominated by END_TURN)
                    if (s1_ok && has_eot0 && ct == CT_SKILL) {
                        TfEotSummary e1{};
                        if (make_eot_summary_v10(s1, root_ehp, e1) && e1.et_det) {
                            const bool no_gain = (e1.hp_eot <= eot0.hp_eot && e1.dmg_dealt <= eot0.dmg_dealt &&
                                                  e1.scale_score <= eot0.scale_score &&
                                                  s1.player.hand.count <= root_det.player.hand.count - 1 &&
                                                  s1.player.draw.count == root_det.player.draw.count &&
                                                  s1.player.energy <= root_det.player.energy &&
                                                  s1.player.stars <= root_det.player.stars &&
                                                  s1.player.orb_count == root_det.player.orb_count);
                            const bool spent_res = (s1.player.energy < root_det.player.energy ||
                                                    s1.player.stars < root_det.player.stars ||
                                                    e1.hp_eot < eot0.hp_eot);
                            if (no_gain && spent_res && !has_unprimed_carryover_relic_v4(rs)) {
                                record("B1_DEF_SKILL_WASTE", was_srch,
                                       std::string(tag) + describe_act(cs, act) +
                                       " (eot_hp " + std::to_string(eot0.hp_eot) + "->" + std::to_string(e1.hp_eot) +
                                       ") | " + describe_state(rs));
                            }
                        }
                    }

                    // N2 / N3 / N10: Single-target targeting blunders
                    if (s1_ok && alive_root >= 2 && tt == TT_ANY_ENEMY && t_ch < root_det.num_enemies) {
                        const auto& ech = root_det.enemies[t_ch];
                        const bool ch_killed = (!s1.enemies[t_ch].alive || (s1.enemies[t_ch].flags & EF_REVIVING));
                        const int ch_dmg = (ech.intent_hits > 0 && ech.intent_dmg > 0) ? (int)ech.intent_dmg * (int)ech.intent_hits : 0;
                        const int ch_psn = (int)ech.powers.get(PowerId::POISON_POWER);
                        const int ch_doom = (int)ech.powers.get(PowerId::DOOM_POWER);
                        const bool ch_already_dead_dot = (ct == CT_ATTACK) &&
                            ((ch_psn >= ech.hp && ech.hp > 0) || (ch_doom >= ech.hp && ech.hp > 0 && ch_dmg == 0));

                        TfEotSummary e1{};
                        const bool has_e1 = make_eot_summary_v10(s1, root_ehp, e1) && e1.et_det;
                        bool flagged_n10 = false, flagged_n2 = false, flagged_n3 = false;

                        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                            if (!cm[c]) continue;
                            const int32_t ea2 = cea[c];
                            if (ea2 < 1 || ea2 > 60 || ea2 == act) continue;
                            if ((ea2 - 1) / 6 != h) continue;
                            const int t2 = (ea2 - 1) % 6;
                            if (t2 == t_ch || t2 >= root_det.num_enemies) continue;
                            const auto& e2_pre = root_det.enemies[t2];
                            if (!e2_pre.alive || (e2_pre.flags & EF_REVIVING)) continue;
                            CombatState s2 = root_det;
                            if (!step_action(s2, ea2) || s2.choice.mode != CHOICE_NONE ||
                                step_used_nondet_rng(root_det, s2, alive_root)) continue;
                            const bool t2_killed = (!s2.enemies[t2].alive || (s2.enemies[t2].flags & EF_REVIVING));
                            const int t2_dmg = (e2_pre.intent_hits > 0 && e2_pre.intent_dmg > 0) ? (int)e2_pre.intent_dmg * (int)e2_pre.intent_hits : 0;
                            const int t2_psn = (int)e2_pre.powers.get(PowerId::POISON_POWER);
                            const int t2_doom = (int)e2_pre.powers.get(PowerId::DOOM_POWER);
                            const bool t2_dead_dot = ((t2_psn >= e2_pre.hp) || (t2_doom >= e2_pre.hp && t2_dmg == 0));

                            if (!flagged_n10 && ch_already_dead_dot && !t2_dead_dot) {
                                flagged_n10 = true;
                                record("N10_OVERKILL_POISON_DOOM", was_srch,
                                       std::string(tag) + describe_act(cs, act) + " vs t" + std::to_string(t2) +
                                       " | " + describe_state(rs));
                            }
                            if (!flagged_n2 && ct == CT_ATTACK && !ch_killed && t2_killed && t2_dmg > 0 && has_e1) {
                                bool can_still_kill_t2 = false;
                                for (int h_rem = 0; h_rem < s1.player.hand.count; ++h_rem) {
                                    if (!can_play_card(s1, h_rem, t2)) continue;
                                    const auto& crem = s1.player.hand.cards[h_rem];
                                    const auto ttrem = get_combat_card_target(s1, crem, get_card_meta(crem.id));
                                    CombatState sk = s1;
                                    if (step_action(sk, 1 + h_rem * 6 + ((ttrem == TT_ANY_ENEMY) ? t2 : 0)) &&
                                        (!sk.enemies[t2].alive || (sk.enemies[t2].flags & EF_REVIVING))) {
                                        can_still_kill_t2 = true; break;
                                    }
                                }
                                TfEotSummary e2{};
                                if (!can_still_kill_t2 && make_eot_summary_v10(s2, root_ehp, e2) && e2.et_det && e2.hp_eot >= e1.hp_eot + 3) {
                                    flagged_n2 = true;
                                    record("N2_MISSED_ATTACKER_KILL_TARGET", was_srch,
                                           std::string(tag) + describe_act(cs, act) + " missed kill t" + std::to_string(t2) +
                                           " (save " + std::to_string(e2.hp_eot - e1.hp_eot) + " HP) | " + describe_state(rs));
                                }
                            }
                            if (!flagged_n3 && ch_dmg == 0 && t2_dmg > 0 && has_e1) {
                                const int w_ch_delta = (int)s1.enemies[t_ch].powers.get(PowerId::WEAK_POWER) - (int)ech.powers.get(PowerId::WEAK_POWER);
                                const int w_t2_delta = (int)s2.enemies[t2].powers.get(PowerId::WEAK_POWER) - (int)e2_pre.powers.get(PowerId::WEAK_POWER);
                                const bool pure_weak_only =
                                    (s1.enemies[t_ch].powers.get(PowerId::VULNERABLE_POWER) == ech.powers.get(PowerId::VULNERABLE_POWER)) &&
                                    (s1.enemies[t_ch].powers.get(PowerId::POISON_POWER) == ech.powers.get(PowerId::POISON_POWER)) &&
                                    (s1.enemies[t_ch].powers.get(PowerId::DOOM_POWER) == ech.powers.get(PowerId::DOOM_POWER));
                                if (w_ch_delta > 0 && w_t2_delta > 0 && pure_weak_only) {
                                    TfEotSummary e2{};
                                    if (make_eot_summary_v10(s2, root_ehp, e2) && e2.et_det && e2.hp_eot > e1.hp_eot) {
                                        flagged_n3 = true;
                                        record("N3_WEAK_NON_ATTACKER", was_srch,
                                               std::string(tag) + describe_act(cs, act) + " vs attacking t" + std::to_string(t2) +
                                               " (save " + std::to_string(e2.hp_eot - e1.hp_eot) + " HP) | " + describe_state(rs));
                                    }
                                }
                            }
                        }
                    }

                    // N6: Pen Nib=9 waste on weak attack (only when stronger attack doesn't lose EOT HP!)
                    if (s1_ok && ct == CT_ATTACK && (p.relic_mask & RF_PEN_NIB) && p.pen_nib_ctr == 9) {
                        const int32_t d_ch = root_ehp - sum_alive_enemy_hp(s1);
                        const bool ch_killed = (count_targetable_alive_enemies(s1) < alive_root);
                        TfEotSummary e1_pn{};
                        const bool has_e1_pn = make_eot_summary_v10(s1, root_ehp, e1_pn) && e1_pn.et_det;
                        if (!ch_killed && d_ch > 0 && has_e1_pn) {
                            for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                                if (!cm[c]) continue;
                                const int32_t ea2 = cea[c];
                                if (ea2 < 1 || ea2 > 60 || ea2 == act) continue;
                                const int h2 = (ea2 - 1) / 6;
                                if (h2 == h || h2 >= p.hand.count) continue;
                                const auto& c2 = p.hand.cards[h2];
                                if (get_effective_card_type(c2, get_card_meta(c2.id)) != CT_ATTACK) continue;
                                CombatState s2 = root_det;
                                if (!step_action(s2, ea2) || s2.choice.mode != CHOICE_NONE ||
                                    step_used_nondet_rng(root_det, s2, alive_root)) continue;
                                const int32_t d2 = root_ehp - sum_alive_enemy_hp(s2);
                                if (d2 >= d_ch * 2 && d2 >= d_ch + 10) {
                                    TfEotSummary e2_pn{};
                                    if (s2.done || (make_eot_summary_v10(s2, root_ehp, e2_pn) && e2_pn.et_det && e2_pn.hp_eot >= e1_pn.hp_eot)) {
                                        record("N6_PEN_NIB_WASTE", was_srch,
                                               std::string(tag) + describe_act(cs, act) + " (dmg=" + std::to_string(d_ch) +
                                               ") vs " + describe_act(cs, ea2) + " (dmg=" + std::to_string(d2) +
                                               ") | " + describe_state(rs));
                                        break;
                                    }
                                }
                            }
                        }
                    }

                    // R3b: Regent plays SOVEREIGN_BLADE while playable real FORGE card is in hand & affordable together (skip on lethal turns!)
                    if (hc.id == CardId::SOVEREIGN_BLADE && !s1.done && !ts.turn_had_0pot_lethal) {
                        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                            if (!cm[c]) continue;
                            const int32_t ea2 = cea[c];
                            if (ea2 < 1 || ea2 > 60) continue;
                            const int h2 = (ea2 - 1) / 6;
                            if (h2 == h || h2 >= p.hand.count) continue;
                            CombatState sf = root_det;
                            if (step_action(sf, ea2) && !sf.done && sf.choice.mode == CHOICE_NONE &&
                                sf.player.forge_total_combat > root_det.player.forge_total_combat)
                            {
                                bool sb_still_playable = false;
                                for (int hh = 0; hh < sf.player.hand.count; ++hh) {
                                    if (sf.player.hand.cards[hh].id == CardId::SOVEREIGN_BLADE &&
                                        can_play_card(sf, hh, t_ch)) { sb_still_playable = true; break; }
                                }
                                if (sb_still_playable) {
                                    record("R3b_SOV_BLADE_BEFORE_FORGE", was_srch,
                                           std::string(tag) + describe_act(cs, act) + " before " + describe_act(cs, ea2) +
                                           " | " + describe_state(rs));
                                    break;
                                }
                            }
                        }
                    }

                    // R3c: Silent Shiv overflow (playing Blade Dance when hand.count >= 8 and cheaper playable cards exist)
                    if ((hc.id == CardId::BLADE_DANCE || hc.id == CardId::CLOAK_AND_DAGGER) && p.hand.count >= 8) {
                        int shivs = (hc.id == CardId::BLADE_DANCE) ? ((hc.flags & CF_UPGRADED) ? 4 : 3)
                                                                   : ((hc.flags & CF_UPGRADED) ? 2 : 1);
                        if (p.hand.count - 1 + shivs > MAX_HAND) {
                            bool other_playable = false;
                            for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                                if (!cm[c] || cea[c] < 1 || cea[c] > 60) continue;
                                const int h2 = (cea[c] - 1) / 6;
                                if (h2 != h && h2 < p.hand.count &&
                                    p.hand.cards[h2].id != CardId::BLADE_DANCE &&
                                    p.hand.cards[h2].id != CardId::CLOAK_AND_DAGGER)
                                {
                                    other_playable = true; break;
                                }
                            }
                            if (other_playable) {
                                record("R3c_SHIV_HAND_OVERFLOW", was_srch,
                                       std::string(tag) + describe_act(cs, act) + " hand=" + std::to_string((int)p.hand.count) +
                                       " | " + describe_state(rs));
                            }
                        }
                    }

                    // R3d: Single-target attack kills enemy when a playable AoE ALSO kills that enemy & hits others
                    if (s1_ok && ct == CT_ATTACK && tt == TT_ANY_ENEMY && alive_root >= 2 &&
                        t_ch < root_det.num_enemies && (!s1.enemies[t_ch].alive || (s1.enemies[t_ch].flags & EF_REVIVING)))
                    {
                        const int32_t d1 = root_ehp - sum_alive_enemy_hp(s1);
                        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                            if (!cm[c] || cea[c] < 1 || cea[c] > 60 || cea[c] == act) continue;
                            const int h2 = (cea[c] - 1) / 6;
                            if (h2 == h || h2 >= p.hand.count) continue;
                            const auto& c2 = p.hand.cards[h2];
                            const auto m2 = get_card_meta(c2.id);
                            if (get_effective_card_type(c2, m2) != CT_ATTACK) continue;
                            if (get_combat_card_target(root_det, c2, m2) != TT_ALL_ENEMY) continue;
                            CombatState s2 = root_det;
                            if (!step_action(s2, cea[c]) || s2.choice.mode != CHOICE_NONE ||
                                step_used_nondet_rng(root_det, s2, alive_root)) continue;
                            const bool aoe_kills_t = (!s2.enemies[t_ch].alive || (s2.enemies[t_ch].flags & EF_REVIVING));
                            const int32_t d2 = root_ehp - sum_alive_enemy_hp(s2);
                            if (aoe_kills_t && d2 > d1 && s2.player.energy >= s1.player.energy && s2.player.block >= s1.player.block) {
                                record("R3d_SINGLE_KILL_WHEN_AOE_KILLS", was_srch,
                                       std::string(tag) + describe_act(cs, act) + " vs AoE " + describe_act(cs, cea[c]) +
                                       " (dmg " + std::to_string(d1) + "->" + std::to_string(d2) + ") | " + describe_state(rs));
                                break;
                            }
                        }
                    }

                    // R3g: Playing Power card when 0-pot lethal exists
                    if (ct == CT_POWER && ts.turn_had_0pot_lethal && !has_unprimed_carryover_relic_v4(rs)) {
                        record("R3g_POWER_ON_LETHAL_TURN", was_srch,
                               std::string(tag) + describe_act(cs, act) + " | " + describe_state(rs));
                    }
                }
            }

            // Save prev_state for R3a back-to-back pairwise check
            if (act >= 1 && act <= 60) {
                ts.prev_act_valid = true;
                ts.prev_act = act;
                ts.prev_state = root_det;
            } else {
                ts.prev_act_valid = false;
            }
        } else {
            ts.prev_act_valid = false;
            // R3f: Choice-mode blunders (NON-Ethereal junk!)
            const ChoiceMode cmode = static_cast<ChoiceMode>(cs.choice.mode);
            int chosen_h = -1;
            if (act >= 79 && act <= 88) chosen_h = act - 79;
            else if (act >= ACT_EXT_CHOICE_START && act < ACT_EXT_CHOICE_START + MAX_HAND) chosen_h = act - ACT_EXT_CHOICE_START;
            if (chosen_h >= 0 && chosen_h < p.hand.count &&
                (cmode == CHOICE_DISCARD_HAND || cmode == CHOICE_EXHAUST_HAND || cmode == CHOICE_UPGRADE_HAND ||
                 cmode == CHOICE_TOUCH_OF_INSANITY || cmode == CHOICE_NIGHTMARE_HAND))
            {
                const auto& hc = p.hand.cards[chosen_h];
                const auto m = get_card_meta(hc.id);
                const auto ct = get_effective_card_type(hc, m);
                const bool is_junk = (ct == CT_CURSE || ct == CT_STATUS);
                bool has_non_eth_junk = false;
                bool has_good = false;
                int junk_cid = -1;
                for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                    if (!cm[c]) continue;
                    int hh = -1;
                    if (cea[c] >= 79 && cea[c] <= 88) hh = cea[c] - 79;
                    else if (cea[c] >= ACT_EXT_CHOICE_START && cea[c] < ACT_EXT_CHOICE_START + MAX_HAND) hh = cea[c] - ACT_EXT_CHOICE_START;
                    if (hh < 0 || hh >= p.hand.count) continue;
                    const auto& cc = p.hand.cards[hh];
                    const auto cm2 = get_card_meta(cc.id);
                    const auto cct = get_effective_card_type(cc, cm2);
                    const bool eth = is_card_ethereal(cc, cm2);
                    if ((cct == CT_CURSE || cct == CT_STATUS) && !eth && cc.id != CardId::BURN) {
                        has_non_eth_junk = true;
                        junk_cid = (int)cc.id;
                    } else if (cct != CT_CURSE && cct != CT_STATUS) {
                        has_good = true;
                    }
                }
                const char* tag = was_srch ? "[SRCH] " : "[GRDY] ";
                if ((cmode == CHOICE_DISCARD_HAND || cmode == CHOICE_EXHAUST_HAND) && !is_junk && has_non_eth_junk) {
                    const bool is_sly = ((m.meta_flags & CMF_SLY) != 0);
                    // On Discard, if player has 0 energy and chosen card isn't playable right now (e.g. Survivor at E=0), discarding either card at EOT is equivalent!
                    const bool discard_irrelevant = (cmode == CHOICE_DISCARD_HAND && p.energy == 0 &&
                        !can_play_card_untargeted(cs, chosen_h));
                    if (!discard_irrelevant && !is_sly && hc.id != CardId::TACTICIAN && hc.id != CardId::REFLEX) {
                        record(cmode == CHOICE_DISCARD_HAND ? "R3f_DISCARD_GOOD_OVER_NONETH_JUNK" : "R3f_EXHAUST_GOOD_OVER_NONETH_JUNK",
                               was_srch,
                               std::string(tag) + "picked cid=" + std::to_string((int)hc.id) +
                               " over non-eth junk cid=" + std::to_string(junk_cid) + " | " + describe_state(rs));
                    }
                }
                if ((cmode == CHOICE_UPGRADE_HAND || cmode == CHOICE_TOUCH_OF_INSANITY || cmode == CHOICE_NIGHTMARE_HAND) &&
                    is_junk && has_good)
                {
                    record("R3f_BUFF_CHOICE_JUNK", was_srch,
                           std::string(tag) + "cm=" + std::to_string((int)cmode) + " picked junk cid=" +
                           std::to_string((int)hc.id) + " | " + describe_state(rs));
                }
            }
        }
    }

    static std::string json_escape(const std::string& s) {
        std::string out;
        out.reserve(s.size() + 8);
        for (char c : s) {
            if (c == '"') out += "\\\"";
            else if (c == '\\') out += "\\\\";
            else if (c == '\n') out += "\\n";
            else if (c == '\r') out += "\\r";
            else if ((unsigned char)c >= 0x20) out += c;
        }
        return out;
    }

    bool dump_json(const char* path) {
        std::lock_guard<std::mutex> lk(mu);
        FILE* f = std::fopen(path, "w");
        if (!f) return false;
        std::fprintf(f, "{\n  \"total_combat_decs\": %llu,\n  \"total_searched_decs\": %llu,\n  \"categories\": {\n",
                     (unsigned long long)total_combat_decs, (unsigned long long)total_searched_decs);
        size_t idx = 0;
        for (const auto& [k, st] : cats) {
            std::fprintf(f, "    \"%s\": {\"total\": %llu, \"greedy\": %llu, \"searched\": %llu, \"examples\": [",
                         json_escape(k).c_str(),
                         (unsigned long long)st.total,
                         (unsigned long long)st.greedy,
                         (unsigned long long)st.searched);
            for (size_t i = 0; i < st.examples.size(); ++i) {
                std::fprintf(f, "\"%s\"%s", json_escape(st.examples[i]).c_str(),
                             (i + 1 < st.examples.size()) ? ", " : "");
            }
            std::fprintf(f, "]}%s\n", (++idx < cats.size()) ? "," : "");
        }
        std::fprintf(f, "  }\n}\n");
        std::fclose(f);
        return true;
    }
};

} // namespace sts2::search
