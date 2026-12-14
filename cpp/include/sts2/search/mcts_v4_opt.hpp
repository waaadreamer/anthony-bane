#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
#include "sts2/search/turn_frontier.hpp"

namespace sts2::search {

// ============================================================================
// MCTS v4 Optimizations (Pure C++20, Strict No-S/L, CPU INT8 First!)
//   1. Zero-FP Root & Edge Pareto Dominance Mask (fixes Orichalcum / ParticleWall /
//      Bash->Strike / PenNib=9 blunders even on p=0.99 turns, 0 NN calls!)
//   2. Strict No-S/L Same-Turn MCTS Subtree Reuse (reroot_world_tree_v4)
//   3. Exact Mathematical Visit-Lock Early Stopping + Adaptive Depth Budget
//   4. Carry-Over Relic Setup Bonus inside secondary aux_hp tie-break
// ============================================================================

struct RootParetoMaskV4 {
    uint8_t keep[OBS_MAX_CANDS]       = {}; // 1 = undominated / kept, 0 = strictly dominated & pruned
    int8_t  dom_target[OBS_MAX_CANDS] = {}; // If pruned (keep==0), >=0 cand_idx to transfer prior mass to
    int32_t pruned_cnt                = 0;
    int32_t kept_cnt                  = 0;
    int32_t unique_cand               = -1; // >=0 if only 1 legal candidate survives
    uint8_t is_pure_det               = 0;
};

// Check if an env_act is a combat potion action
inline bool is_combat_potion_action_v4(int32_t ea) noexcept {
    return (ea >= 61 && ea <= 78) || (ea >= 100 && ea <= 111) ||
           (ea >= ACT_EXT_COMBAT_POT_START && ea < ACT_EXT_COMBAT_POT_START + (MAX_POTIONS - 5) * 6);
}

// v11.12: Renormalize surviving root priors after RootParetoMaskV4 pruning WITHOUT inflating combat-potion priors!
// When a high-prob non-potion blunder (e.g. p=0.999 DEFEND or END_TURN) is pruned, its mass redistributes ONLY
// across surviving non-potion actions; surviving potions retain their exact un-inflated raw probability.
inline void renormalize_rpm_priors_v12(
    const uint8_t* mask64,
    const int32_t* env_acts64,
    const RootParetoMaskV4& rpm,
    float* eff_p64) noexcept
{
    float p_nonpot = 0.0f;
    float p_pot = 0.0f;
    int n_nonpot = 0;
    for (int c = 0; c < OBS_MAX_CANDS; ++c) {
        if (!mask64[c] || !rpm.keep[c]) {
            eff_p64[c] = 0.0f;
            continue;
        }
        if (is_combat_potion_action_v4(env_acts64[c])) {
            p_pot += eff_p64[c];
        } else {
            p_nonpot += eff_p64[c];
            n_nonpot++;
        }
    }
    if (n_nonpot > 0 && p_nonpot > 1e-12f && p_pot < 0.999f) {
        const float scale = std::max<float>(0.0f, 1.0f - p_pot) / p_nonpot;
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (mask64[c] && rpm.keep[c] && !is_combat_potion_action_v4(env_acts64[c])) {
                eff_p64[c] *= scale;
            }
        }
    } else {
        const float p_tot = p_nonpot + p_pot;
        if (p_tot > 1e-12f) {
            const float inv = 1.0f / p_tot;
            for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                if (mask64[c] && rpm.keep[c]) eff_p64[c] *= inv;
            }
        }
    }
}

// Carry-over relic setup score directly on CombatState::player (for same-turn pre-lethal relic priming!)
inline int32_t tf_relic_setup_score_cbt(const PlayerState& p) noexcept {
    const uint64_t rlo = p.relic_mask;
    const uint64_t rhi = p.relic_mask2;
    const uint16_t rgm = p.regent_relic_mask;
    int32_t sc = 0;
    if (rlo & RF_PEN_NIB) {
        if (p.pen_nib_ctr == 9) sc += 250;
        else if (p.pen_nib_ctr == 8) sc += 80;
    }
    if (rlo & RF_NUNCHAKU) {
        if (p.nunchaku_ctr == 9) sc += 200;
        else if (p.nunchaku_ctr == 8) sc += 60;
    }
    if (rlo & RF_TUNING_FORK) {
        if (p.tuning_fork_ctr == 9) sc += 150;
        else if (p.tuning_fork_ctr == 8) sc += 40;
    }
    if (rhi & RF2_IRON_CLUB) {
        if (p.iron_club_ctr == 3) sc += 150;
        else if (p.iron_club_ctr == 2) sc += 40;
    }
    if (rgm & RGF_GALACTIC_DUST) {
        if (p.galactic_dust_ctr == 9) sc += 150;
        else if (p.galactic_dust_ctr == 8) sc += 40;
    }
    if (p.joss_paper_ctr == 4) sc += 150;
    else if (p.joss_paper_ctr == 3) sc += 40;
    return sc;
}

// Check if player holds ANY unprimed carry-over relic counter (for non-Final-Boss lethal-turn MCTS trigger!)
inline bool has_unprimed_carryover_relic_v4(const RunState& r) noexcept {
    if (r.done || tf_is_final_boss(r)) return false;
    const PlayerState& p = r.combat.player;
    const uint64_t rlo = p.relic_mask;
    const uint64_t rhi = p.relic_mask2;
    const uint16_t rgm = p.regent_relic_mask;
    if ((rlo & RF_HAPPY_FLOWER) && p.happy_flower_ctr != 2) return true;
    if ((rlo & RF_PENDULUM) && p.pendulum_ctr != 2) return true;
    if ((rhi & RF2_POLLINOUS_CORE) && p.pollinous_core_ctr != 3) return true;
    if ((rhi & RF2_FAKE_HAPPY_FLOWER) && p.fake_happy_flower_ctr != 4) return true;
    if ((rlo & RF_PEN_NIB) && p.pen_nib_ctr != 9) return true;
    if ((rlo & RF_NUNCHAKU) && p.nunchaku_ctr != 9) return true;
    if ((rlo & RF_TUNING_FORK) && p.tuning_fork_ctr != 9) return true;
    if ((rhi & RF2_IRON_CLUB) && p.iron_club_ctr != 3) return true;
    if ((rgm & RGF_GALACTIC_DUST) && p.galactic_dust_ctr != 9) return true;
    return false;
}

// Check if playing `env_act` deterministically ends & wins combat on this step!
inline bool action_ends_combat_win_v4(const RunState& r, int32_t env_act) noexcept {
    if (r.done || r.phase != PHASE_COMBAT || r.combat.done || r.combat.choice.mode != CHOICE_NONE) return false;
    CombatState cs = r.combat;
    sanitize_combat_for_strict_det(cs);
    if (!step_action(cs, env_act)) return false;
    return (cs.done && cs.won);
}

// Exact check that ALL class-specific mechanics (Fool melody/arrows, Necro Osty, Regent forge/orbit/monologue,
// Defect orbs/flags, player powers exact values, next_turn_block, hand card flags/costs) are completely unchanged!
inline bool tf_full_player_state_unchanged_v11(const CombatState& pre, const CombatState& post) noexcept {
    const auto& p0 = pre.player;
    const auto& p1 = post.player;
    if (p1.powers.count != p0.powers.count) return false;
    for (int i = 0; i < p0.powers.count; ++i) {
        if (p1.powers.get(p0.powers.slots[i].id) != p0.powers.slots[i].amount) return false;
    }
    if (p1.next_turn_block != p0.next_turn_block) return false;
    if (p1.soldiers_stew_stacks != p0.soldiers_stew_stacks) return false;
    if (p1.relic_flags != p0.relic_flags || p1.relic_flags2 != p0.relic_flags2) return false;
    // Fool
    if (p1.arrow_slots_avail != p0.arrow_slots_avail || p1.fool_turn_flags != p0.fool_turn_flags ||
        p1.wah_started_turn != p0.wah_started_turn || p1.cho_started_turn != p0.cho_started_turn ||
        p1.ki_started_turn != p0.ki_started_turn || p1.lullaby_paid_mask != p0.lullaby_paid_mask ||
        p1.baton_paid_mask != p0.baton_paid_mask) return false;
    // Necrobinder
    if (p1.osty_alive != p0.osty_alive || p1.osty_hp != p0.osty_hp ||
        p1.osty_max_hp != p0.osty_max_hp || p1.wuppy_hp != p0.wuppy_hp ||
        p1.necro_turn_flags != p0.necro_turn_flags) return false;
    // Regent
    if (p1.regent_turn_flags != p0.regent_turn_flags || p1.galactic_dust_ctr != p0.galactic_dust_ctr ||
        p1.void_form_played_turn != p0.void_form_played_turn || p1.stars_gained_turn != p0.stars_gained_turn ||
        p1.orbit_inst_cnt != p0.orbit_inst_cnt || p1.monologue_inst_cnt != p0.monologue_inst_cnt ||
        p1.forge_total_combat != p0.forge_total_combat) return false;
    // Defect
    if (p1.defect_turn_flags != p0.defect_turn_flags || p1.metronome_orbs_channeled != p0.metronome_orbs_channeled ||
        p1.orb_slot_count != p0.orb_slot_count || !tf_orbs_equal(p0, p1)) return false;
    // Check enemies impaled arrows
    for (int ei = 0; ei < pre.num_enemies && ei < MAX_ENEMIES; ++ei) {
        if (!pre.enemies[ei].alive) continue;
        if (post.enemies[ei].impaled_arrows != pre.enemies[ei].impaled_arrows ||
            post.enemies[ei].impaled_hit_ctr != pre.enemies[ei].impaled_hit_ctr) return false;
    }
    // Check remaining hand cards did not get upgraded / cost-reduced / buffed
    if (p1.hand.count > p0.hand.count - 1) return false;
    for (int i = 0; i < p1.hand.count; ++i) {
        const auto& c1 = p1.hand.cards[i];
        bool matched = false;
        for (int j = 0; j < p0.hand.count; ++j) {
            if (card_canonical_eq(c1, p0.hand.cards[j])) { matched = true; break; }
        }
        if (!matched) return false;
    }
    return true;
}

// Build a 100%-sound Laser-Surgical Zero-FP Blunder Mask at a combat root state (`< 0.05 ms`).
//   ONLY prunes 100%-provably wasteful pure defensive/star-spend Skills strictly dominated by END_TURN
//   (e.g. Orichalcum 1-card Defend when no 2nd block card is playable, Regent Particle Wall wasting Stars
//    when already over-blocked, or zero-value Defend with 0 incoming damage and no block-retention/scaling!).
//   NEVER prunes attacks, powers, potions, exhaust/deck-thinning, draw, or combo cards -> 0.0% false positives!
inline void compute_root_pareto_mask_v4(
    const RunState& r,
    const uint8_t* mask64,
    const int32_t* env_acts64,
    RootParetoMaskV4& out) noexcept
{
    out = RootParetoMaskV4{};
    for (int c = 0; c < OBS_MAX_CANDS; ++c) {
        out.keep[c] = mask64[c] ? 1 : 0;
        out.dom_target[c] = -1;
        if (mask64[c]) out.kept_cnt++;
    }
    if (out.kept_cnt <= 1) {
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (out.keep[c]) { out.unique_cand = c; break; }
        }
        return;
    }
    if (r.done || r.phase != PHASE_COMBAT || r.combat.done || r.combat.choice.mode != CHOICE_NONE) return;

    CombatState root_det = r.combat;
    sanitize_combat_for_strict_det(root_det);
    const int alive_root = count_targetable_alive_enemies(root_det);
    if (alive_root <= 0) return;

    const int end_turn_cand = tf_find_cand(mask64, env_acts64, 0);
    if (end_turn_cand < 0) return;

    const int32_t root_ehp = sum_alive_enemy_hp(root_det);
    const auto& rh = root_det.player.hand;

    auto make_eot_summary = [&](const CombatState& ucs, int32_t node_idx, uint8_t depth, TfEotSummary& es) noexcept -> bool {
        CombatState eot = ucs;
        if (!step_action(eot, 0)) return false;
        es = TfEotSummary{};
        es.node_idx = node_idx;
        es.eot = eot;
        es.won = (eot.done && eot.won) ? 1 : 0;
        es.dead = (eot.done && !eot.won) ? 1 : 0;
        es.et_det = (eot.target_rng.counter == ucs.target_rng.counter &&
                     eot.combat_rng.counter == ucs.combat_rng.counter) ? 1 : 0;
        es.hp_eot = static_cast<int32_t>(eot.player.hp);
        es.osty_hp_eot = eot.player.osty_alive ? static_cast<int32_t>(eot.player.osty_hp) : 0;
        es.osty_alive = eot.player.osty_alive;
        es.wuppy_hp_eot = static_cast<int32_t>(eot.player.wuppy_hp);
        es.buf_eot = static_cast<int32_t>(eot.player.powers.get(PowerId::BUFFER_POWER));
        es.blk_ret = static_cast<int32_t>(eot.player.block);
        es.stars_eot = static_cast<int32_t>(eot.player.stars);
        es.energy_next = static_cast<int32_t>(eot.player.energy);
        es.next_hand_cnt = static_cast<int32_t>(eot.player.hand.count);
        es.ehp_eot = sum_alive_enemy_hp(eot);
        es.alive_cnt_eot = count_targetable_alive_enemies(eot);
        es.dmg_dealt = root_ehp - es.ehp_eot;
        es.scale_score = tf_eot_scale_score(eot, root_ehp);
        es.meta_misc_sum = sum_showoff_misc(eot) + sum_goopy_amt(eot);
        es.nonstatus_exh = tf_count_nonstatus_exhaust(eot.player.exhaust);
        es.retained_cnt = tf_count_retained_hand(ucs.player.hand);
        es.upg_deck_cnt = tf_count_upgraded_deck(eot);
        es.status_cnt = tf_count_status_curse_deck(eot);
        es.cards_gen_cbt = eot.player.cards_generated_combat;
        es.primed_mask = tf_primed_relic_mask(eot.player);
        es.potions_used = eot.player.potions_used_combat;
        es.lizard_used = (eot.player.relic_flags & RRF_LIZARD_TAIL_USD) ? 1 : 0;
        es.times_damaged = eot.player.times_damaged_combat;
        es.forge_total = eot.player.forge_total_combat;
        es.ethereal_play = eot.player.ethereal_played_combat;
        es.arrow_avail = eot.player.arrow_slots_avail;
        es.melody_sum = static_cast<uint8_t>(std::min<int>(255, ucs.player.wah_started_turn + ucs.player.cho_started_turn + ucs.player.ki_started_turn));
        es.depth = depth;
        return true;
    };

    TfEotSummary eot0{};
    if (!make_eot_summary(root_det, 0, 0, eot0) || !eot0.et_det || eot0.won || eot0.dead) return;

    // Count playable block-granting cards at root (protects Orichalcum 2x Defend vs 10 dmg!)
    int playable_blk_cards = 0;
    for (int h = 0; h < rh.count; ++h) {
        if (!can_play_card_untargeted(root_det, h)) continue;
        const CardMeta cm = get_card_meta(rh.cards[h].id);
        const int32_t bb = (rh.cards[h].flags & CF_UPGRADED) ? cm.upg_blk : cm.base_blk;
        if (bb > 0) playable_blk_cards++;
    }
    const bool ori_multi_blk = (((root_det.player.relic_mask & RF_ORICHALCUM) != 0 ||
                                 (root_det.player.event_relic_mask & ERF_FAKE_ORICHALCUM) != 0) &&
                                root_det.player.block == 0 && playable_blk_cards >= 2);
    // Guard against block-retention / block-scaling / skill-count synergies & enemy SlowPower!
    if ((root_det.player.relic_mask & (RF_PARRYING_SHIELD | RF_STURDY_CLAMP)) != 0 ||
        (root_det.player.relic_mask2 & RF2_SCREAMING_FLAGON) != 0 ||
        root_det.player.powers.get(PowerId::BARRICADE_POWER) > 0 ||
        root_det.player.powers.get(PowerId::BLUR_POWER) > 0 ||
        root_det.player.powers.get(PowerId::CONSTRICT_POWER) > 0) return;
    for (int ei = 0; ei < root_det.num_enemies && ei < MAX_ENEMIES; ++ei) {
        if (root_det.enemies[ei].alive && root_det.enemies[ei].powers.get(PowerId::SLOW_POWER) > 0) return;
    }
    bool has_block_synergy_in_hand = false;
    for (int h = 0; h < rh.count; ++h) {
        const CardId cid = rh.cards[h].id;
        if (cid == CardId::BODY_SLAM || cid == CardId::ENTRENCH || cid == CardId::BARRICADE ||
            cid == CardId::PROLONG || cid == CardId::PINPOINT || cid == CardId::LUNAR_BLAST ||
            cid == CardId::MAKE_IT_SO || cid == CardId::NORMALITY) {
            has_block_synergy_in_hand = true;
            break;
        }
    }
    if (has_block_synergy_in_hand) return;

    for (int c = 0; c < OBS_MAX_CANDS; ++c) {
        if (!mask64[c]) continue;
        const int32_t ea = env_acts64[c];
        if (ea < 1 || ea > 60) continue;
        const int h = (ea - 1) / 6;
        if (h < 0 || h >= rh.count) continue;
        const CardInstance& hc = rh.cards[h];
        const CardMeta cm = get_card_meta(hc.id);
        const CardType ct = get_effective_card_type(hc, cm);
        if (ct != CT_SKILL) continue; // Laser-surgical: ONLY check pure Skills!
        // Require the skill to actually spend Energy or Stars (never prune 0-cost free utility!)
        CombatState nxt = root_det;
        if (!step_action(nxt, ea)) continue;
        const bool spent_res = (nxt.player.energy < root_det.player.energy) || (nxt.player.stars < root_det.player.stars);
        if (!spent_res) continue;

        const bool ended_imm = (nxt.round_num != root_det.round_num) || (nxt.player.turn_num != root_det.player.turn_num) || ((nxt.end_turn_flags & 4u) != 0);
        const bool rng_used = step_used_nondet_rng(root_det, nxt, alive_root);
        const bool allow_st = (hc.id == CardId::FLAK_CANNON);
        const bool draw_ok = (root_det.player.draw.count <= 1 || nxt.player.cards_drawn_combat == root_det.player.cards_drawn_combat) &&
                             draw_pile_untouched(root_det.player.draw, nxt.player.draw, allow_st);
        if (nxt.done || ended_imm || nxt.choice.mode != CHOICE_NONE || rng_used || !draw_ok) continue;

        // Hard Zero-FP guards: never prune if card touched exhaust, generated cards, changed player powers/class state,
        // gained energy/stars, changed orbs, changed forge, changed enemy HP/powers, or triggered any card-play counter!
        if (nxt.player.energy > root_det.player.energy || nxt.player.stars > root_det.player.stars) continue;
        if (nxt.player.exhaust.count != root_det.player.exhaust.count) continue;
        if (nxt.player.cards_generated_combat != root_det.player.cards_generated_combat) continue;
        if (!tf_full_player_state_unchanged_v11(root_det, nxt)) continue;
        if (sum_alive_enemy_hp(nxt) != root_ehp) continue;
        if (!tf_relic_counters_equal(root_det.player, nxt.player)) continue;
        bool enemy_changed = false;
        for (int ei = 0; ei < root_det.num_enemies && ei < MAX_ENEMIES; ++ei) {
            if (!root_det.enemies[ei].alive) continue;
            if (nxt.enemies[ei].block != root_det.enemies[ei].block ||
                nxt.enemies[ei].powers.count != root_det.enemies[ei].powers.count) { enemy_changed = true; break; }
            for (int pk = 0; pk < root_det.enemies[ei].powers.count; ++pk) {
                if (nxt.enemies[ei].powers.get(root_det.enemies[ei].powers.slots[pk].id) !=
                    root_det.enemies[ei].powers.slots[pk].amount) { enemy_changed = true; break; }
            }
            if (enemy_changed) break;
        }
        if (enemy_changed) continue;
        // Guard Orichalcum multi-block combo
        if (ori_multi_blk && nxt.player.energy > 0) continue;
        // Guard skills-played / cards-played-count relics & powers
        if ((root_det.player.relic_mask & (RF_LETTER_OPENER | RF_POCKETWATCH | RF_UNCEASING_TOP)) ||
            (root_det.player.relic_mask2 & RF2_BRILLIANT_SCARF)) continue;
        if (root_det.player.powers.get(PowerId::JUGGERNAUT_POWER) > 0 ||
            root_det.player.powers.get(PowerId::AFTERIMAGE_POWER) > 0 ||
            root_det.player.powers.get(PowerId::PANACHE_POWER) > 0) continue;

        TfEotSummary eot_c{};
        if (!make_eot_summary(nxt, 1, 1, eot_c) || !eot_c.et_det) continue;
        const bool strict_dom = tf_eot_dominates(eot0, eot_c);
        // Laser-surgical zero-value basic Defend prune (d==0 or already over-blocked on non-Boss, no-Thorns, no-self-dmg turns!):
        // Checks BOTH live intent_dmg AND simulated EOT hp so Live MOD intent/move mismatches can NEVER falsely prune Defend!
        int32_t total_intent_dmg = 0;
        for (int ei = 0; ei < root_det.num_enemies && ei < MAX_ENEMIES; ++ei) {
            if (!root_det.enemies[ei].alive || (root_det.enemies[ei].flags & EF_REVIVING)) continue;
            if (root_det.enemies[ei].intent_hits > 0 && root_det.enemies[ei].intent_dmg > 0) {
                total_intent_dmg += static_cast<int32_t>(root_det.enemies[ei].intent_dmg) *
                                    static_cast<int32_t>(root_det.enemies[ei].intent_hits);
            }
        }
        bool allow_zgew = ((cm.meta_flags & CMF_DEFEND) != 0) &&
                          (room_kind_of(r) != 2) &&
                          (total_intent_dmg == 0 || static_cast<int32_t>(root_det.player.block) >= total_intent_dmg) &&
                          !eot_c.won && (nxt.player.energy < root_det.player.energy);
        if (allow_zgew) {
            for (int ei = 0; ei < root_det.num_enemies && ei < MAX_ENEMIES; ++ei) {
                if (!root_det.enemies[ei].alive) continue;
                if (root_det.enemies[ei].powers.get(PowerId::THORNS_POWER) > 0 ||
                    root_det.enemies[ei].powers.get(PowerId::PAINFUL_STABS_POWER) > 0) {
                    allow_zgew = false; break;
                }
            }
        }
        if (allow_zgew) {
            for (int hh = 0; hh < rh.count; ++hh) {
                const CardId cid_h = rh.cards[hh].id;
                if (cid_h == CardId::OFFERING || cid_h == CardId::BLOODLETTING || cid_h == CardId::HEMOKINESIS ||
                    cid_h == CardId::BURN || cid_h == CardId::DECAY || cid_h == CardId::REGRET) {
                    allow_zgew = false; break;
                }
            }
        }
        const bool zero_gain_energy_waste = allow_zgew &&
            eot0.hp_eot >= eot_c.hp_eot && eot0.dmg_dealt >= eot_c.dmg_dealt &&
            eot0.scale_score >= eot_c.scale_score && eot0.blk_ret >= eot_c.blk_ret &&
            eot0.stars_eot >= eot_c.stars_eot && eot0.energy_next >= eot_c.energy_next &&
            eot0.osty_hp_eot >= eot_c.osty_hp_eot && eot0.buf_eot >= eot_c.buf_eot &&
            eot0.primed_mask >= eot_c.primed_mask && eot0.next_hand_cnt >= eot_c.next_hand_cnt;
        if (strict_dom || zero_gain_energy_waste) {
            out.keep[c] = 0;
            // v11.11: ALWAYS cleanly renormalize (-1) over surviving moves — NEVER dump Defend's prior onto END_TURN!
            out.dom_target[c] = -1;
            out.pruned_cnt++;
        }
    }

    out.kept_cnt = 0;
    out.unique_cand = -1;
    for (int c = 0; c < OBS_MAX_CANDS; ++c) {
        if (out.keep[c]) { out.kept_cnt++; out.unique_cand = c; }
    }
    if (out.kept_cnt == 0) {
        for (int c = 0; c < OBS_MAX_CANDS; ++c) { out.keep[c] = mask64[c] ? 1 : 0; out.dom_target[c] = -1; }
        out.pruned_cnt = 0;
        out.unique_cand = -1;
    } else if (out.kept_cnt != 1) {
        out.unique_cand = -1;
    }
}

// ============================================================================
// MCTS v9: Mathematically 0%-FP Exact Zero-Death Lethal-Incoming Survival Solver
//   Triggers ONLY when pressing END_TURN right now is a 100%-deterministic
//   instant run loss (eot0.done && !eot0.won with zero RNG consumed).
//   - Hard-prunes END_TURN and any exhaustively-proven deterministic dead-end
//     root actions whenever ANY surviving or draw/RNG-escape line exists!
//   - Guarantees MCTS root prior floor on verified deterministic card-survival
//     (and potion-survival if no card-only survival exists!) so MCTS NEVER dies
//     holding a life-saving potion or missing a 3-card block/lethal sequence!
//   - Always forces MCTS search on lethal-incoming turns (even when p_max>=0.85).
// ============================================================================
struct ZeroDeathMaskV9 {
    uint8_t is_lethal_incoming       = 0;
    uint8_t force_search             = 0;
    uint8_t any_card_surv            = 0;
    uint8_t any_pot_surv             = 0;
    uint8_t any_nondet               = 0;
    int32_t pruned_cnt               = 0;
    int32_t kept_cnt                 = 0;
    int32_t unique_cand              = -1;
    uint8_t keep[OBS_MAX_CANDS]      = {};
    uint8_t card_surv[OBS_MAX_CANDS] = {};
    uint8_t pot_surv[OBS_MAX_CANDS]  = {};
    uint8_t nondet_esc[OBS_MAX_CANDS]= {};
    float   prior_floor[OBS_MAX_CANDS] = {};
};

inline bool zd_check_eot_survives(const CombatState& st, bool& out_nondet) noexcept {
    CombatState eot = st;
    if (!step_action(eot, 0)) return false;
    const bool rng_used = (eot.target_rng.counter != st.target_rng.counter ||
                           eot.combat_rng.counter != st.combat_rng.counter);
    if (eot.done) {
        if (eot.won) {
            if (rng_used) { out_nondet = true; return false; }
            return true;
        }
        if (rng_used) out_nondet = true;
        return false;
    }
    if (eot.player.hp > 0) {
        if (rng_used) { out_nondet = true; return false; }
        return true;
    }
    return false;
}

inline void compute_zero_death_mask_v9(
    const RunState& r,
    const uint8_t* mask64,
    const int32_t* env_acts64,
    ZeroDeathMaskV9& out,
    int32_t max_exp_per_pass = 256) noexcept
{
    out = ZeroDeathMaskV9{};
    for (int c = 0; c < OBS_MAX_CANDS; ++c) {
        out.keep[c] = mask64[c] ? 1 : 0;
        if (mask64[c]) out.kept_cnt++;
    }
    if (out.kept_cnt <= 1) {
        for (int c = 0; c < OBS_MAX_CANDS; ++c) { if (out.keep[c]) { out.unique_cand = c; break; } }
        return;
    }
    if (r.done || r.phase != PHASE_COMBAT || r.combat.done || r.combat.choice.mode != CHOICE_NONE) return;

    const int end_turn_cand = tf_find_cand(mask64, env_acts64, 0);
    if (end_turn_cand < 0) return;

    CombatState root_det = r.combat;
    sanitize_combat_for_strict_det(root_det);
    const int alive_root = count_targetable_alive_enemies(root_det);
    if (alive_root <= 0) return;

    // Fast check: does pressing END_TURN right now deterministically kill us?
    CombatState eot0 = root_det;
    if (!step_action(eot0, 0)) return;
    if (!(eot0.done && !eot0.won)) return;
    if (eot0.target_rng.counter != root_det.target_rng.counter ||
        eot0.combat_rng.counter != root_det.combat_rng.counter) return;

    out.is_lethal_incoming = 1;
    uint8_t truncated[OBS_MAX_CANDS] = {};

    // Helper: collect playable moves from an interior combat state
    auto collect_moves = [](const CombatState& cur, bool allow_pot, int32_t* out_acts, int32_t* out_prios, int max_m) noexcept -> int {
        int nm = 0;
        for (int h = 0; h < cur.player.hand.count && nm < max_m; ++h) {
            if (!can_play_card_untargeted(cur, h)) continue;
            bool dup = false;
            for (int j = 0; j < h; ++j) {
                if (card_canonical_eq(cur.player.hand.cards[j], cur.player.hand.cards[h])) { dup = true; break; }
            }
            if (dup) continue;
            const CardInstance& hc = cur.player.hand.cards[h];
            const CardMeta cm = get_card_meta(hc.id);
            const TargetType tt = get_combat_card_target(cur, hc, cm);
            const int32_t bb = (hc.flags & CF_UPGRADED) ? cm.upg_blk : cm.base_blk;
            int pr = (bb > 0) ? 90 : lethal_move_priority(cur, h);
            if (tt == TT_ANY_ENEMY) {
                for (int t = 0; t < cur.num_enemies && t < MAX_ENEMIES && nm < max_m; ++t) {
                    if (cur.enemies[t].alive && !(cur.enemies[t].flags & EF_REVIVING)) {
                        out_acts[nm] = 1 + h * 6 + t;
                        out_prios[nm] = pr + ((cur.enemies[t].hp <= 20) ? 10 : 0);
                        nm++;
                    }
                }
            } else {
                out_acts[nm] = 1 + h * 6;
                out_prios[nm] = pr;
                nm++;
            }
        }
        if (allow_pot) {
            const int n_slots = std::min<int>(cur.player.potion_slots, MAX_POTIONS);
            for (int sl = 0; sl < n_slots && nm < max_m; ++sl) {
                const PotionId pid = cur.player.potions[sl];
                if (pid == PotionId::NONE) continue;
                const PotionMeta pm = get_potion_meta(pid);
                if (!pm.usable_in_combat) continue;
                auto pot_act = [&](int t) noexcept -> int32_t {
                    if (sl < 3) return 61 + sl * 6 + t;
                    if (sl < 5) return 100 + (sl - 3) * 6 + t;
                    return ACT_EXT_COMBAT_POT_START + (sl - 5) * 6 + t;
                };
                if (pm.target == TT_ANY_ENEMY) {
                    for (int t = 0; t < cur.num_enemies && t < MAX_ENEMIES && nm < max_m; ++t) {
                        if (cur.enemies[t].alive && !(cur.enemies[t].flags & EF_REVIVING)) {
                            out_acts[nm] = pot_act(t);
                            out_prios[nm] = 95;
                            nm++;
                        }
                    }
                } else {
                    out_acts[nm] = pot_act(0);
                    out_prios[nm] = 95;
                    nm++;
                }
            }
        }
        // Simple insertion sort descending by priority
        for (int i = 1; i < nm; ++i) {
            int32_t a = out_acts[i], p = out_prios[i];
            int j = i - 1;
            while (j >= 0 && out_prios[j] < p) { out_acts[j + 1] = out_acts[j]; out_prios[j + 1] = out_prios[j]; j--; }
            out_acts[j + 1] = a; out_prios[j + 1] = p;
        }
        return nm;
    };

    const uint8_t root_pots_used = root_det.player.potions_used_combat;

    auto explore_root_cand = [&](int root_c, int32_t root_ea, bool allow_pot, int32_t budget) noexcept {
        if (!allow_pot && is_combat_potion_action_v4(root_ea)) return;
        static constexpr int VIS_CAP = 512;
        static constexpr int VIS_MASK = VIS_CAP - 1;
        uint64_t vis_keys[VIS_CAP];
        std::memset(vis_keys, 0, sizeof(vis_keys));
        auto mark_vis = [&](uint64_t k) noexcept -> bool {
            if (k == 0) k = 1;
            uint32_t idx = static_cast<uint32_t>(k) & VIS_MASK;
            for (int p = 0; p < 16; ++p) {
                uint32_t sl = (idx + static_cast<uint32_t>(p)) & VIS_MASK;
                if (vis_keys[sl] == 0) { vis_keys[sl] = k; return true; }
                if (vis_keys[sl] == k) return false;
            }
            return true;
        };

        int32_t exp_cnt = 0;
        bool found_surv = false;
        bool found_nd = false;
        bool hit_limit = false;

        auto dfs = [&](auto& self, const CombatState& cur, int depth, int32_t ea_first) -> void {
            if (found_surv) return;
            if (exp_cnt >= budget || depth >= 7) { hit_limit = true; return; }
            exp_cnt++;

            const int alive_b = count_targetable_alive_enemies(cur);
            if (alive_b <= 0) return;

            int32_t acts[80];
            int32_t prios[80];
            int nm = 0;
            if (depth == 0) {
                acts[0] = ea_first;
                prios[0] = 100;
                nm = 1;
            } else {
                nm = collect_moves(cur, allow_pot, acts, prios, 80);
            }

            for (int i = 0; i < nm && !found_surv; ++i) {
                const int32_t ea = acts[i];
                CombatState nxt = cur;
                if (!step_action(nxt, ea)) continue;
                if (nxt.done && !nxt.won) continue; // Died immediately (e.g. self-dmg/thorns)
                const bool rng_bad = step_used_nondet_rng(cur, nxt, alive_b);
                bool allow_st = false;
                if (ea >= 1 && ea <= 60) {
                    const int h = (ea - 1) / 6;
                    if (h >= 0 && h < cur.player.hand.count && cur.player.hand.cards[h].id == CardId::FLAK_CANNON) allow_st = true;
                }
                const bool draw_ok = (cur.player.draw.count <= 1 || nxt.player.cards_drawn_combat == cur.player.cards_drawn_combat) &&
                                     draw_pile_untouched(cur.player.draw, nxt.player.draw, allow_st);
                if (nxt.done && nxt.won) {
                    if (!rng_bad) {
                        found_surv = true;
                        return;
                    }
                    found_nd = true;
                    continue;
                }
                if (nxt.player.hp <= 0) continue;
                if (rng_bad || !draw_ok || nxt.choice.mode != CHOICE_NONE) {
                    found_nd = true;
                    continue;
                }
                const bool ended_turn = (nxt.round_num != cur.round_num) ||
                                        (nxt.player.turn_num != cur.player.turn_num) ||
                                        ((nxt.end_turn_flags & 4u) != 0);
                if (ended_turn) {
                    // Ended turn cleanly without dying!
                    found_surv = true;
                    return;
                }
                bool eot_nd = false;
                if (zd_check_eot_survives(nxt, eot_nd)) {
                    found_surv = true;
                    return;
                }
                if (eot_nd) found_nd = true;

                uint64_t hk = hash_lethal_state(nxt) ^ (static_cast<uint64_t>(nxt.player.potions_used_combat) * 0x9e3779b97f4a7c15ULL);
                if (!mark_vis(hk)) continue;
                self(self, nxt, depth + 1, ea_first);
            }
        };

        dfs(dfs, root_det, 0, root_ea);
        if (found_surv) {
            if (!allow_pot) out.card_surv[root_c] = 1;
            else out.pot_surv[root_c] = 1;
        }
        if (found_nd) out.nondet_esc[root_c] = 1;
        if (hit_limit && !found_surv && !found_nd) truncated[root_c] = 1;
    };

    // Count legal non-END_TURN candidates to allocate per-candidate DFS budget cleanly
    int n_non_et = 0;
    for (int c = 0; c < OBS_MAX_CANDS; ++c) {
        if (mask64[c] && env_acts64[c] != 0) n_non_et++;
    }
    const int32_t per_cand_bgt = std::max<int32_t>(32, max_exp_per_pass / std::max<int>(1, n_non_et));

    // Pass 1: Card-only survival check (0 potions!)
    for (int c = 0; c < OBS_MAX_CANDS; ++c) {
        if (!mask64[c] || env_acts64[c] == 0) continue;
        if (is_combat_potion_action_v4(env_acts64[c])) continue;
        explore_root_cand(c, env_acts64[c], false, per_cand_bgt);
        if (out.card_surv[c]) out.any_card_surv = 1;
        if (out.nondet_esc[c]) out.any_nondet = 1;
    }

    // Pass 2: Potion-allowed survival check (checks all potion root actions, and card actions when !any_card_surv!)
    if (has_usable_combat_potion(root_det)) {
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (!mask64[c] || env_acts64[c] == 0) continue;
            if (out.card_surv[c]) continue; // Already survives without potions!
            if (!is_combat_potion_action_v4(env_acts64[c]) && out.any_card_surv) continue;
            explore_root_cand(c, env_acts64[c], true, per_cand_bgt);
            if (out.pot_surv[c]) out.any_pot_surv = 1;
            if (out.nondet_esc[c]) out.any_nondet = 1;
        }
    }

    // Also keep any truncated candidates (0% FP guarantee: never prune an unexhausted subtree!)
    bool any_viable = (out.any_card_surv || out.any_pot_surv || out.any_nondet);
    if (!any_viable) {
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (mask64[c] && env_acts64[c] != 0 && truncated[c]) { any_viable = true; break; }
        }
    }

    if (any_viable) {
        out.kept_cnt = 0;
        out.pruned_cnt = 0;
        out.unique_cand = -1;
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (!mask64[c]) continue;
            if (env_acts64[c] == 0) {
                // END_TURN is 100%-proven instant death while a viable alternative exists!
                out.keep[c] = 0;
                out.pruned_cnt++;
            } else if (!out.card_surv[c] && !out.pot_surv[c] && !out.nondet_esc[c] && !truncated[c]) {
                // Exhaustively proven 0-survival, 0-escape deterministic dead-end!
                out.keep[c] = 0;
                out.pruned_cnt++;
            } else {
                out.keep[c] = 1;
                out.kept_cnt++;
                out.unique_cand = c;
            }
        }
        if (out.kept_cnt == 0) {
            for (int c = 0; c < OBS_MAX_CANDS; ++c) out.keep[c] = mask64[c] ? 1 : 0;
            out.pruned_cnt = 0;
            out.kept_cnt = n_non_et + 1;
            out.unique_cand = -1;
        } else if (out.kept_cnt != 1) {
            out.unique_cand = -1;
            out.force_search = 1;
        }
    }

    // Assign guaranteed MCTS exploration prior floors for verified survival lines!
    if (out.any_card_surv) {
        int ncs = 0;
        for (int c = 0; c < OBS_MAX_CANDS; ++c) if (out.keep[c] && out.card_surv[c]) ncs++;
        if (ncs > 0) {
            const float fl = std::min<float>(0.10f, 0.25f / static_cast<float>(ncs));
            for (int c = 0; c < OBS_MAX_CANDS; ++c) if (out.keep[c] && out.card_surv[c]) out.prior_floor[c] = fl;
        }
    } else if (out.any_pot_surv) {
        int nps = 0;
        for (int c = 0; c < OBS_MAX_CANDS; ++c) if (out.keep[c] && out.pot_surv[c]) nps++;
        if (nps > 0) {
            const float fl = std::min<float>(0.20f, 0.40f / static_cast<float>(nps));
            for (int c = 0; c < OBS_MAX_CANDS; ++c) if (out.keep[c] && out.pot_surv[c]) out.prior_floor[c] = fl;
        }
    }
    (void)root_pots_used;
}

// ============================================================================
// MCTS v9: Final-Boss Exact 1-Turn Lethal (incl. Potions! 100% Guaranteed Run Win!)
// ============================================================================
inline int32_t solve_final_boss_lethal_v9(const RunState& r, int32_t max_exp = 384) noexcept {
    if (!tf_is_final_boss(r) || r.done || r.phase != PHASE_COMBAT || r.combat.done || r.combat.choice.mode != CHOICE_NONE) return -1;
    // 1. Try fast card-only exact lethal first
    int32_t card_act = solve_deterministic_lethal_1turn(r, max_exp, 12);
    if (card_act >= 0) return card_act;
    // 2. If holding usable combat potions on Final Boss, try 1-turn lethal WITH potions (potions have 0 future value after Floor 46!)
    if (!has_usable_combat_potion(r.combat)) return -1;
    CombatState root = r.combat;
    sanitize_combat_for_strict_det(root);
    static constexpr int VIS_CAP = 512;
    static constexpr int VIS_MASK = VIS_CAP - 1;
    uint64_t vis_keys[VIS_CAP];
    std::memset(vis_keys, 0, sizeof(vis_keys));
    auto mark_vis = [&](uint64_t k) noexcept -> bool {
        if (k == 0) k = 1;
        uint32_t idx = static_cast<uint32_t>(k) & VIS_MASK;
        for (int p = 0; p < 16; ++p) {
            uint32_t sl = (idx + static_cast<uint32_t>(p)) & VIS_MASK;
            if (vis_keys[sl] == 0) { vis_keys[sl] = k; return true; }
            if (vis_keys[sl] == k) return false;
        }
        return true;
    };
    int32_t exp_cnt = 0;
    int32_t win_first_act = -1;
    auto dfs = [&](auto& self, const CombatState& cur, int depth, int32_t fa) -> void {
        if (win_first_act >= 0 || exp_cnt >= max_exp || depth >= 10) return;
        exp_cnt++;
        const int alive_b = count_targetable_alive_enemies(cur);
        if (alive_b <= 0) return;
        int32_t acts[80];
        int nm = 0;
        const int n_slots = std::min<int>(cur.player.potion_slots, MAX_POTIONS);
        for (int sl = 0; sl < n_slots && nm < 80; ++sl) {
            const PotionId pid = cur.player.potions[sl];
            if (pid == PotionId::NONE) continue;
            const PotionMeta pm = get_potion_meta(pid);
            if (!pm.usable_in_combat) continue;
            auto pa = [&](int t) noexcept -> int32_t {
                if (sl < 3) return 61 + sl * 6 + t;
                if (sl < 5) return 100 + (sl - 3) * 6 + t;
                return ACT_EXT_COMBAT_POT_START + (sl - 5) * 6 + t;
            };
            if (pm.target == TT_ANY_ENEMY) {
                for (int t = 0; t < cur.num_enemies && t < MAX_ENEMIES && nm < 80; ++t)
                    if (cur.enemies[t].alive && !(cur.enemies[t].flags & EF_REVIVING)) acts[nm++] = pa(t);
            } else {
                acts[nm++] = pa(0);
            }
        }
        for (int h = 0; h < cur.player.hand.count && nm < 80; ++h) {
            if (!can_play_card_untargeted(cur, h)) continue;
            bool dup = false;
            for (int j = 0; j < h; ++j) if (card_canonical_eq(cur.player.hand.cards[j], cur.player.hand.cards[h])) { dup = true; break; }
            if (dup) continue;
            const CardInstance& hc = cur.player.hand.cards[h];
            const TargetType tt = get_combat_card_target(cur, hc, get_card_meta(hc.id));
            if (tt == TT_ANY_ENEMY) {
                for (int t = 0; t < cur.num_enemies && t < MAX_ENEMIES && nm < 80; ++t)
                    if (cur.enemies[t].alive && !(cur.enemies[t].flags & EF_REVIVING)) acts[nm++] = 1 + h * 6 + t;
            } else {
                acts[nm++] = 1 + h * 6;
            }
        }
        for (int i = 0; i < nm && win_first_act < 0; ++i) {
            const int32_t ea = acts[i];
            CombatState nxt = cur;
            if (!step_action(nxt, ea)) continue;
            if (nxt.round_num != cur.round_num || nxt.player.turn_num != cur.player.turn_num || (nxt.end_turn_flags & 4u)) continue;
            if (nxt.player.hp <= 0) continue;
            if (step_used_nondet_rng(cur, nxt, alive_b)) continue;
            bool allow_st = false;
            if (ea >= 1 && ea <= 60) {
                const int h = (ea - 1) / 6;
                if (h >= 0 && h < cur.player.hand.count && cur.player.hand.cards[h].id == CardId::FLAK_CANNON) allow_st = true;
            }
            const bool draw_ok = (cur.player.draw.count <= 1 || nxt.player.cards_drawn_combat == cur.player.cards_drawn_combat) &&
                                 draw_pile_untouched(cur.player.draw, nxt.player.draw, allow_st);
            if (nxt.done) {
                if (nxt.won && draw_ok) {
                    win_first_act = (depth == 0) ? ea : fa;
                    return;
                }
                continue;
            }
            if (!draw_ok || nxt.choice.mode != CHOICE_NONE) continue;
            uint64_t hk = hash_lethal_state(nxt) ^ (static_cast<uint64_t>(nxt.player.potions_used_combat) * 0x9e3779b97f4a7c15ULL);
            if (!mark_vis(hk)) continue;
            self(self, nxt, depth + 1, (depth == 0) ? ea : fa);
        }
    };
    dfs(dfs, root, 0, -1);
    return win_first_act;
}

// ============================================================================
// MCTS v9: Post-Decision Zero-HP-Loss Carry-Over Relic & Meta-Card Lethal Upgrader
//   ONLY runs when the policy/MCTS's ALREADY-CHOSEN action deterministically wins
//   combat RIGHT NOW (so NEVER prematurely ends a fight the policy wanted to stall!).
//   Searches for a 0-potion deterministic lethal sequence with:
//     final_hp >= base_hp  AND  meta_gain >= base_meta
//     AND strictly better (final_hp, meta_gain, carry_over_relic_score)!
//   Solves PenNib=9 / Nunchaku=9 / TuningFork=9 / IronClub=3 / GalacticDust=9 /
//   JossPaper=4 priming & preservation + Thorns/Feed/HandOfGreed optimization (0% FP)!
// ============================================================================
inline int32_t upgrade_lethal_action_v9(
    const RunState& r,
    int32_t chosen_env_act,
    int32_t max_exp = 256) noexcept
{
    if (r.done || r.phase != PHASE_COMBAT || r.combat.done || r.combat.choice.mode != CHOICE_NONE) return -1;
    if (tf_is_final_boss(r)) return -1;
    if (is_combat_potion_action_v4(chosen_env_act) || chosen_env_act <= 0) return -1;

    CombatState root = r.combat;
    sanitize_combat_for_strict_det(root);
    const int alive_root = count_targetable_alive_enemies(root);
    if (alive_root <= 0) return -1;

    CombatState base_end = root;
    if (!step_action(base_end, chosen_env_act)) return -1;
    if (!base_end.done || !base_end.won || base_end.player.hp <= 0) return -1;
    if (step_used_nondet_rng(root, base_end, alive_root)) return -1;

    const uint8_t root_pots = root.player.potions_used_combat;
    const uint16_t root_lt = root.player.relic_flags & RRF_LIZARD_TAIL_USD;
    if (base_end.player.potions_used_combat != root_pots) return -1;
    if ((base_end.player.relic_flags & RRF_LIZARD_TAIL_USD) != root_lt) return -1;

    const int32_t root_mhp = root.player.max_hp;
    const int32_t root_hunt = root.player.powers.get(PowerId::THE_HUNT_POWER);
    const int32_t root_fg = root.player.powers.get(PowerId::FORBIDDEN_GRIMOIRE_POWER);
    const int32_t root_roy = root.player.powers.get(PowerId::ROYALTIES_POWER);
    const int32_t root_hog = static_cast<int32_t>(root.hand_of_greed_gold);
    const int32_t root_so = sum_showoff_misc(root);
    const int32_t root_gp = sum_goopy_amt(root);
    const bool grimoire_useful = run_has_removable_card(r);

    auto score_end = [&](const CombatState& st, int32_t& out_hp, int32_t& out_meta, int32_t& out_rel) noexcept {
        out_hp = static_cast<int32_t>(st.player.hp);
        const int32_t mhp_g = std::max<int32_t>(0, static_cast<int32_t>(st.player.max_hp) - root_mhp);
        const int32_t hunt_g = std::max<int32_t>(0, static_cast<int32_t>(st.player.powers.get(PowerId::THE_HUNT_POWER)) - root_hunt);
        const int32_t fg_g = grimoire_useful ? std::max<int32_t>(0, static_cast<int32_t>(st.player.powers.get(PowerId::FORBIDDEN_GRIMOIRE_POWER)) - root_fg) : 0;
        const int32_t roy_g = std::max<int32_t>(0, static_cast<int32_t>(st.player.powers.get(PowerId::ROYALTIES_POWER)) - root_roy);
        const int32_t hog_g = std::max<int32_t>(0, static_cast<int32_t>(st.hand_of_greed_gold) - root_hog);
        const int32_t so_g = std::max<int32_t>(0, sum_showoff_misc(st) - root_so);
        const int32_t gp_g = std::max<int32_t>(0, sum_goopy_amt(st) - root_gp);
        out_meta = 3 * mhp_g + 15 * hunt_g + 12 * fg_g + 5 * so_g + ((hog_g + roy_g) / 2) + 4 * gp_g;
        out_rel = tf_relic_setup_score_cbt(st.player);
    };

    int32_t base_hp = 0, base_meta = 0, base_rel = 0;
    score_end(base_end, base_hp, base_meta, base_rel);

    int32_t best_hp = base_hp, best_meta = base_meta, best_rel = base_rel;
    int32_t best_fa = -1;

    static constexpr int VIS_CAP = 512;
    static constexpr int VIS_MASK = VIS_CAP - 1;
    uint64_t vis_keys[VIS_CAP];
    std::memset(vis_keys, 0, sizeof(vis_keys));
    auto mark_vis = [&](uint64_t k) noexcept -> bool {
        if (k == 0) k = 1;
        uint32_t idx = static_cast<uint32_t>(k) & VIS_MASK;
        for (int p = 0; p < 16; ++p) {
            uint32_t sl = (idx + static_cast<uint32_t>(p)) & VIS_MASK;
            if (vis_keys[sl] == 0) { vis_keys[sl] = k; return true; }
            if (vis_keys[sl] == k) return false;
        }
        return true;
    };

    int32_t exp_cnt = 0;
    auto dfs = [&](auto& self, const CombatState& cur, int depth, int32_t fa) -> void {
        if (exp_cnt >= max_exp || depth >= 5) return;
        exp_cnt++;
        const int alive_b = count_targetable_alive_enemies(cur);
        if (alive_b <= 0) return;
        for (int h = 0; h < cur.player.hand.count && exp_cnt < max_exp; ++h) {
            if (!can_play_card_untargeted(cur, h)) continue;
            bool dup = false;
            for (int j = 0; j < h; ++j) if (card_canonical_eq(cur.player.hand.cards[j], cur.player.hand.cards[h])) { dup = true; break; }
            if (dup) continue;
            const CardInstance& hc = cur.player.hand.cards[h];
            const TargetType tt = get_combat_card_target(cur, hc, get_card_meta(hc.id));
            int targets[MAX_ENEMIES];
            int nt = 0;
            if (tt == TT_ANY_ENEMY) {
                for (int t = 0; t < cur.num_enemies && t < MAX_ENEMIES; ++t)
                    if (cur.enemies[t].alive && !(cur.enemies[t].flags & EF_REVIVING)) targets[nt++] = t;
            } else {
                targets[nt++] = 0;
            }
            for (int ti = 0; ti < nt && exp_cnt < max_exp; ++ti) {
                const int32_t ea = 1 + h * 6 + targets[ti];
                CombatState nxt = cur;
                if (!step_action(nxt, ea)) continue;
                if (nxt.round_num != cur.round_num || nxt.player.turn_num != cur.player.turn_num || (nxt.end_turn_flags & 4u)) continue;
                if (nxt.player.hp <= 0) continue;
                if (nxt.player.potions_used_combat != root_pots) continue;
                if ((nxt.player.relic_flags & RRF_LIZARD_TAIL_USD) != root_lt) continue;
                if (step_used_nondet_rng(cur, nxt, alive_b)) continue;
                const bool allow_st = (hc.id == CardId::FLAK_CANNON);
                const bool draw_ok = (cur.player.draw.count <= 1 || nxt.player.cards_drawn_combat == cur.player.cards_drawn_combat) &&
                                     draw_pile_untouched(cur.player.draw, nxt.player.draw, allow_st);
                if (nxt.done) {
                    if (!nxt.won || !draw_ok) continue;
                    int32_t chp = 0, cmeta = 0, crel = 0;
                    score_end(nxt, chp, cmeta, crel);
                    // Strict dominance over baseline chosen lethal: NEVER lose HP or meta!
                    if (chp >= base_hp && cmeta >= base_meta) {
                        bool better = (chp > best_hp) ||
                                      (chp == best_hp && cmeta > best_meta) ||
                                      (chp == best_hp && cmeta == best_meta && crel > best_rel);
                        if (better) {
                            best_hp = chp; best_meta = cmeta; best_rel = crel;
                            best_fa = (depth == 0) ? ea : fa;
                        }
                    }
                    continue;
                }
                if (!draw_ok || nxt.choice.mode != CHOICE_NONE) continue;
                uint64_t hk = hash_lethal_state(nxt) ^ (static_cast<uint64_t>(tf_relic_setup_score_cbt(nxt.player)) * 0x517cc1b727220a95ULL);
                if (!mark_vis(hk)) continue;
                self(self, nxt, depth + 1, (depth == 0) ? ea : fa);
            }
        }
    };
    dfs(dfs, root, 0, -1);
    return (best_fa >= 0 && best_fa != chosen_env_act) ? best_fa : -1;
}

// ============================================================================
// MCTS v10: Zero-FP Tactical Blunder Guards (All 6 Characters, < 0.15 ms)
//   Eliminates provable tactical blunders without ever degrading win rate:
//   1. Safe 1-Card Instant Lethal (protects carryover relics, Alchemize, Feed,
//      HandOfGreed, TheHunt, ForbiddenGrimoire, and any heal/meta-scaling card!)
//   2. RootParetoMaskV4 + Orichalcum Multi-Block Trigger + Zero-Effect Play Prune
//   3. No-Waste End-Turn Guard (prevents leaving free/strictly-better cards unplayed)
//   4. Pairwise Order Guard (Stage A: force MCTS on bad greedy order; Stage B:
//      exact A->B to B->A swap when MCTS itself plans to play B right after A!)
// ============================================================================

inline bool make_eot_summary_v10(const CombatState& ucs, int32_t root_ehp, TfEotSummary& es) noexcept {
    CombatState eot = ucs;
    if (!step_action(eot, 0)) return false;
    es = TfEotSummary{};
    es.eot = eot;
    es.won = (eot.done && eot.won) ? 1 : 0;
    es.dead = (eot.done && !eot.won) ? 1 : 0;
    es.et_det = (eot.target_rng.counter == ucs.target_rng.counter &&
                 eot.combat_rng.counter == ucs.combat_rng.counter) ? 1 : 0;
    es.hp_eot = static_cast<int32_t>(eot.player.hp);
    es.osty_hp_eot = eot.player.osty_alive ? static_cast<int32_t>(eot.player.osty_hp) : 0;
    es.osty_alive = eot.player.osty_alive;
    es.wuppy_hp_eot = static_cast<int32_t>(eot.player.wuppy_hp);
    es.buf_eot = static_cast<int32_t>(eot.player.powers.get(PowerId::BUFFER_POWER));
    es.blk_ret = static_cast<int32_t>(eot.player.block);
    es.stars_eot = static_cast<int32_t>(eot.player.stars);
    es.energy_next = static_cast<int32_t>(eot.player.energy);
    es.next_hand_cnt = static_cast<int32_t>(eot.player.hand.count);
    es.ehp_eot = sum_alive_enemy_hp(eot);
    es.alive_cnt_eot = count_targetable_alive_enemies(eot);
    es.dmg_dealt = root_ehp - es.ehp_eot;
    es.scale_score = tf_eot_scale_score(eot, root_ehp);
    es.meta_misc_sum = sum_showoff_misc(eot) + sum_goopy_amt(eot);
    es.nonstatus_exh = tf_count_nonstatus_exhaust(eot.player.exhaust);
    es.retained_cnt = tf_count_retained_hand(ucs.player.hand);
    es.upg_deck_cnt = tf_count_upgraded_deck(eot);
    es.status_cnt = tf_count_status_curse_deck(eot);
    es.cards_gen_cbt = eot.player.cards_generated_combat;
    es.primed_mask = tf_primed_relic_mask(eot.player);
    es.potions_used = eot.player.potions_used_combat;
    es.lizard_used = (eot.player.relic_flags & RRF_LIZARD_TAIL_USD) ? 1 : 0;
    es.times_damaged = eot.player.times_damaged_combat;
    es.forge_total = eot.player.forge_total_combat;
    es.ethereal_play = eot.player.ethereal_played_combat;
    es.arrow_avail = eot.player.arrow_slots_avail;
    es.melody_sum = static_cast<uint8_t>(std::min<int>(255, ucs.player.wah_started_turn + ucs.player.cho_started_turn + ucs.player.ki_started_turn));
    return true;
}

// Conservative check: did any alive enemy gain any power stack (e.g. Curiosity, TimeWarp, Angry, Malleable, Strength)?
inline bool any_enemy_gained_power_v10(const CombatState& before, const CombatState& after) noexcept {
    const int n = std::min<int>(before.num_enemies, after.num_enemies);
    for (int i = 0; i < n && i < MAX_ENEMIES; ++i) {
        if (!after.enemies[i].alive) continue;
        const auto& pa = after.enemies[i].powers;
        const auto& pb = before.enemies[i].powers;
        for (int k = 0; k < pa.count; ++k) {
            const PowerId pid = pa.slots[k].id;
            const int16_t va = pa.slots[k].amount;
            const int16_t vb = pb.get(pid);
            // Ignore strictly negative debuffs (Weak/Vuln/Poison/Doom) increasing; guard all other enemy powers!
            if (pid == PowerId::WEAK_POWER || pid == PowerId::VULNERABLE_POWER ||
                pid == PowerId::POISON_POWER || pid == PowerId::DOOM_POWER) continue;
            if (va > vb) return true;
        }
    }
    return false;
}

inline int32_t sum_alive_enemy_block_v10(const CombatState& cs) noexcept {
    int32_t s = 0;
    for (int i = 0; i < cs.num_enemies && i < MAX_ENEMIES; ++i) {
        if (cs.enemies[i].alive) s += static_cast<int32_t>(cs.enemies[i].block);
    }
    return s;
}

// Guard 1 (v11.9): Zero-FP Safe Lethal Guard (<0.15ms):
//   - Pass 1 (1-card instant win): Always returns winning 0-potion, 0-HP-loss 1-card lethal (unless stalling for meta/heal/carryover!).
//   - Pass 2 (2..4-card lethal): ONLY activates when greedy_env_act is END_TURN, a Potion, or a Power card (NEVER hijacks
//     an Attack/Skill combo sequence the policy already chose, fixing Fool's -9.4% regression while still eliminating N1a/N1b/N5a/R3g!).
inline int32_t find_safe_1card_lethal_v10(
    const RunState& r,
    const uint8_t* mask64,
    const int32_t* env_acts64,
    const float* root_logits64,
    bool& out_any_1card_win_exists,
    int32_t greedy_env_act = -1,
    bool allow_multicard = true) noexcept
{
    out_any_1card_win_exists = false;
    if (r.done || r.phase != PHASE_COMBAT || r.combat.done || r.combat.choice.mode != CHOICE_NONE) return -1;

    CombatState root = r.combat;
    sanitize_combat_for_strict_det(root);
    const int alive_root = count_targetable_alive_enemies(root);
    if (alive_root <= 0) return -1;

    const uint8_t root_pots = root.player.potions_used_combat;
    const uint16_t root_lt  = root.player.relic_flags & RRF_LIZARD_TAIL_USD;
    const int32_t root_hp   = static_cast<int32_t>(root.player.hp);

    // Pass 1: Fast 1-card scan (also tracks out_any_1card_win_exists)
    int32_t best_c = -1;
    int32_t best_hp = -1;
    int32_t best_rel = -1000000;
    int32_t best_depth = 99;
    float best_lg = -1e30f;

    for (int c = 0; c < OBS_MAX_CANDS; ++c) {
        if (!mask64[c]) continue;
        const int32_t ea = env_acts64[c];
        if (ea < 1 || ea > 60) continue;
        CombatState nxt = root;
        if (!step_action(nxt, ea)) continue;
        if (!nxt.done || !nxt.won) continue;
        if (step_used_nondet_rng(root, nxt, alive_root)) continue;
        if (nxt.player.potions_used_combat != root_pots) continue;
        if ((nxt.player.relic_flags & RRF_LIZARD_TAIL_USD) != root_lt) continue;
        out_any_1card_win_exists = true;
        if (static_cast<int32_t>(nxt.player.hp) < root_hp) continue;

        const int32_t chp = static_cast<int32_t>(nxt.player.hp);
        const int32_t crel = tf_relic_setup_score_cbt(nxt.player);
        const float lg = root_logits64 ? root_logits64[c] : 0.0f;
        if (best_c < 0 || chp > best_hp ||
            (chp == best_hp && crel > best_rel) ||
            (chp == best_hp && crel == best_rel && lg > best_lg))
        {
            best_c = c; best_hp = chp; best_rel = crel; best_depth = 1; best_lg = lg;
        }
    }

    // Check meta/carryover/heal protection BEFORE running multi-card DFS (fast exit when stalling may be desirable!)
    bool allow_auto_lethal = true;
    if (!tf_is_final_boss(r)) {
        if (has_unprimed_carryover_relic_v4(r) ||
            tf_has_playable_alchemize(r) ||
            tf_has_meta_card_in_deck_piles(root))
        {
            allow_auto_lethal = false;
        }
        if (allow_auto_lethal) {
            auto pile_has_meta = [](const auto& pile) noexcept -> bool {
                for (int i = 0; i < pile.count; ++i) {
                    const CardId cid = pile.cards[i].id;
                    if (cid == CardId::FEED || cid == CardId::THE_HUNT || cid == CardId::HAND_OF_GREED ||
                        cid == CardId::FORBIDDEN_GRIMOIRE || cid == CardId::ALCHEMIZE) return true;
                }
                return false;
            };
            if (pile_has_meta(root.player.hand) || pile_has_meta(root.player.draw) || pile_has_meta(root.player.discard)) {
                allow_auto_lethal = false;
            }
        }
        if (allow_auto_lethal) {
            const int32_t root_mhp = static_cast<int32_t>(root.player.max_hp);
            const int32_t root_hog = static_cast<int32_t>(root.hand_of_greed_gold);
            const int32_t root_meta = sum_showoff_misc(root) + sum_goopy_amt(root);
            for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                if (!mask64[c]) continue;
                const int32_t ea = env_acts64[c];
                if (ea < 1 || ea > 60) continue;
                CombatState nxt = root;
                if (!step_action(nxt, ea)) continue;
                if (static_cast<int32_t>(nxt.player.hp) > root_hp ||
                    static_cast<int32_t>(nxt.player.max_hp) > root_mhp ||
                    static_cast<int32_t>(nxt.hand_of_greed_gold) > root_hog ||
                    nxt.player.potions_held_count > root.player.potions_held_count ||
                    (sum_showoff_misc(nxt) + sum_goopy_amt(nxt)) > root_meta)
                {
                    allow_auto_lethal = false;
                    break;
                }
            }
        }
    }

    if (best_c >= 0) return allow_auto_lethal ? best_c : -1;
    if (!allow_auto_lethal || !allow_multicard) return -1;

    // Pass 2 (v11.9+v12.2): Only trigger multi-card lethal rescue when greedy was about to END_TURN, drink a Potion,
    // or play a Power (NEVER hijacks Attack/Skill/Defend sequences — 768-pair A/B proved Defend hijack hurt 5 chars +2/-8!).
    if (greedy_env_act >= 0) {
        bool greedy_is_blunder_on_lethal = (greedy_env_act == 0) || is_combat_potion_action_v4(greedy_env_act);
        if (!greedy_is_blunder_on_lethal && greedy_env_act >= 1 && greedy_env_act <= 60) {
            const int gh = (greedy_env_act - 1) / 6;
            if (gh < root.player.hand.count) {
                const auto& gc = root.player.hand.cards[gh];
                const auto gcm = get_card_meta(gc.id);
                if (get_effective_card_type(gc, gcm) == CT_POWER) {
                    greedy_is_blunder_on_lethal = true;
                }
            }
        }
        if (!greedy_is_blunder_on_lethal) return -1;
    }

    // Pass 2: Fast bounded 2..4-card 0-potion, 0-HP-loss deterministic lethal DFS (<=128 nodes, <0.15ms!)
    // Quick upper-bound skip: don't even search if total enemy HP > 120 and energy+stars small (saves time on Boss T1!)
    const int32_t total_ehp = sum_alive_enemy_hp(root);
    if (total_ehp > 180 && root.player.energy + root.player.stars <= 4 && root.player.powers.get(PowerId::STRENGTH_POWER) < 6) {
        return -1;
    }

    static constexpr int VIS_CAP = 256;
    uint64_t vis[VIS_CAP] = {};
    auto mark = [&](uint64_t k) noexcept -> bool {
        if (!k) k = 1;
        uint32_t idx = static_cast<uint32_t>(k) & (VIS_CAP - 1);
        for (int p = 0; p < 12; ++p) {
            uint32_t sl = (idx + static_cast<uint32_t>(p)) & (VIS_CAP - 1);
            if (vis[sl] == 0) { vis[sl] = k; return true; }
            if (vis[sl] == k) return false;
        }
        return true;
    };

    int exp_cnt = 0;
    auto dfs = [&](auto& self, const CombatState& cur, int depth, int32_t first_c) -> void {
        if (exp_cnt >= 128 || depth >= 4) return;
        if (best_c >= 0 && depth >= best_depth) return;
        exp_cnt++;
        const int ab = count_targetable_alive_enemies(cur);
        if (ab <= 0) return;

        for (int h = 0; h < cur.player.hand.count && exp_cnt < 128; ++h) {
            if (!can_play_card_untargeted(cur, h)) continue;
            bool dup = false;
            for (int j = 0; j < h; ++j) if (card_canonical_eq(cur.player.hand.cards[j], cur.player.hand.cards[h])) { dup = true; break; }
            if (dup) continue;
            const CardInstance& hc = cur.player.hand.cards[h];
            const TargetType tt = get_combat_card_target(cur, hc, get_card_meta(hc.id));
            int targets[MAX_ENEMIES], nt = 0;
            if (tt == TT_ANY_ENEMY) {
                for (int t = 0; t < cur.num_enemies && t < MAX_ENEMIES; ++t)
                    if (cur.enemies[t].alive && !(cur.enemies[t].flags & EF_REVIVING)) targets[nt++] = t;
            } else {
                targets[nt++] = 0;
            }
            for (int ti = 0; ti < nt && exp_cnt < 128; ++ti) {
                const int32_t ea = 1 + h * 6 + targets[ti];
                int32_t fc = first_c;
                if (depth == 0) {
                    fc = tf_find_cand(mask64, env_acts64, ea);
                    if (fc < 0) continue;
                }
                CombatState nxt = cur;
                if (!step_action(nxt, ea)) continue;
                if (nxt.round_num != cur.round_num || nxt.player.turn_num != cur.player.turn_num || (nxt.end_turn_flags & 4u)) continue;
                if (static_cast<int32_t>(nxt.player.hp) < root_hp) continue;
                if (nxt.player.potions_used_combat != root_pots) continue;
                if ((nxt.player.relic_flags & RRF_LIZARD_TAIL_USD) != root_lt) continue;
                if (step_used_nondet_rng(cur, nxt, ab)) continue;
                if (nxt.player.cards_drawn_combat != cur.player.cards_drawn_combat) continue;
                if (!draw_pile_untouched(cur.player.draw, nxt.player.draw, false)) continue;

                if (nxt.done) {
                    if (nxt.won) {
                        out_any_1card_win_exists = true;
                        const int32_t chp = static_cast<int32_t>(nxt.player.hp);
                        const int32_t crel = tf_relic_setup_score_cbt(nxt.player);
                        const int32_t cdep = depth + 1;
                        const float lg = root_logits64 ? root_logits64[fc] : 0.0f;
                        if (best_c < 0 || chp > best_hp ||
                            (chp == best_hp && cdep < best_depth) ||
                            (chp == best_hp && cdep == best_depth && crel > best_rel) ||
                            (chp == best_hp && cdep == best_depth && crel == best_rel && lg > best_lg))
                        {
                            best_c = fc; best_hp = chp; best_rel = crel; best_depth = cdep; best_lg = lg;
                        }
                    }
                    continue;
                }
                if (nxt.choice.mode != CHOICE_NONE) continue;
                uint64_t hk = hash_lethal_state(nxt);
                if (!mark(hk)) continue;
                self(self, nxt, depth + 1, fc);
            }
        }
    };
    dfs(dfs, root, 0, -1);
    return best_c;
}

// Helper: test whether deterministic pair order (B -> A) strictly dominates (A -> B)
inline bool pair_order_strictly_better_v10(
    const CombatState& root_det,
    int32_t alive_root,
    int32_t root_ehp,
    int32_t actA,
    int32_t actB) noexcept
{
    if (actA < 1 || actA > 60 || actB < 1 || actB > 60) return false;
    const int hA = (actA - 1) / 6, tA = (actA - 1) % 6;
    const int hB = (actB - 1) / 6, tB = (actB - 1) % 6;
    if (hA == hB || hA < 0 || hA >= root_det.player.hand.count || hB < 0 || hB >= root_det.player.hand.count) return false;

    // 1. Simulate A -> B
    CombatState sA = root_det;
    if (!step_action(sA, actA) || sA.done || sA.choice.mode != CHOICE_NONE) return false;
    if (sA.round_num != root_det.round_num || sA.player.turn_num != root_det.player.turn_num || (sA.end_turn_flags & 4u)) return false;
    if (step_used_nondet_rng(root_det, sA, alive_root)) return false;
    if (sA.player.cards_drawn_combat != root_det.player.cards_drawn_combat) return false;
    if (!draw_pile_untouched(root_det.player.draw, sA.player.draw, false)) return false;
    if (sA.player.hand.count != root_det.player.hand.count - 1) return false;

    const int hB_in_sA = (hB > hA) ? (hB - 1) : hB;
    if (hB_in_sA < 0 || hB_in_sA >= sA.player.hand.count) return false;
    if (!card_canonical_eq(sA.player.hand.cards[hB_in_sA], root_det.player.hand.cards[hB])) return false;

    CombatState sAB = sA;
    if (!step_action(sAB, 1 + hB_in_sA * 6 + tB) || sAB.done || sAB.choice.mode != CHOICE_NONE) return false;
    if (sAB.round_num != root_det.round_num || sAB.player.turn_num != root_det.player.turn_num || (sAB.end_turn_flags & 4u)) return false;
    if (step_used_nondet_rng(sA, sAB, alive_root)) return false;
    if (sAB.player.cards_drawn_combat != root_det.player.cards_drawn_combat) return false;
    if (!draw_pile_untouched(root_det.player.draw, sAB.player.draw, false)) return false;

    // 2. Simulate B -> A
    CombatState sB = root_det;
    if (!step_action(sB, actB) || sB.done || sB.choice.mode != CHOICE_NONE) return false;
    if (sB.round_num != root_det.round_num || sB.player.turn_num != root_det.player.turn_num || (sB.end_turn_flags & 4u)) return false;
    if (step_used_nondet_rng(root_det, sB, alive_root)) return false;
    if (sB.player.cards_drawn_combat != root_det.player.cards_drawn_combat) return false;
    if (!draw_pile_untouched(root_det.player.draw, sB.player.draw, false)) return false;
    if (sB.player.hand.count != root_det.player.hand.count - 1) return false;

    const int hA_in_sB = (hA > hB) ? (hA - 1) : hA;
    if (hA_in_sB < 0 || hA_in_sB >= sB.player.hand.count) return false;
    if (!card_canonical_eq(sB.player.hand.cards[hA_in_sB], root_det.player.hand.cards[hA])) return false;

    CombatState sBA = sB;
    if (!step_action(sBA, 1 + hA_in_sB * 6 + tA) || sBA.choice.mode != CHOICE_NONE) return false;
    if (step_used_nondet_rng(sB, sBA, alive_root)) return false;
    if (sBA.player.cards_drawn_combat != root_det.player.cards_drawn_combat) return false;
    if (!draw_pile_untouched(root_det.player.draw, sBA.player.draw, false)) return false;

    // If B -> A immediately wins with >= HP and no Lizard Tail, strictly better than non-winning A -> B!
    if (sBA.done) {
        return (sBA.won && sBA.player.hp >= sAB.player.hp &&
                (sBA.player.relic_flags & RRF_LIZARD_TAIL_USD) <= (sAB.player.relic_flags & RRF_LIZARD_TAIL_USD));
    }
    if (sBA.round_num != root_det.round_num || sBA.player.turn_num != root_det.player.turn_num || (sBA.end_turn_flags & 4u)) return false;
    if (sBA.player.energy < sAB.player.energy || sBA.player.stars < sAB.player.stars) return false;
    if (sBA.player.exhaust.count > sAB.player.exhaust.count) return false;
    if (any_enemy_gained_power_v10(sAB, sBA)) return false;

    TfEotSummary eAB{}, eBA{};
    if (!make_eot_summary_v10(sAB, root_ehp, eAB) || !eAB.et_det) return false;
    if (!make_eot_summary_v10(sBA, root_ehp, eBA) || !eBA.et_det) return false;
    return tf_eot_dominates(eBA, eAB);
}

inline uint32_t get_guard_mask_v11() noexcept {
    static uint32_t m = []() noexcept -> uint32_t {
        const char* s = std::getenv("STS2_GUARD_MASK");
        return (s && s[0]) ? static_cast<uint32_t>(std::strtoul(s, nullptr, 0)) : 0xFFFFu;
    }();
    return m;
}

// v12.0: Exact Zero-FP pure non-ethereal junk predicate (excludes Ethereal, Fool Sadness/Joy, and playable utility statuses!)
inline bool is_pure_noneth_junk_v12(const CardInstance& c) noexcept {
    const CardMeta cm = get_card_meta(c.id);
    const CardType ct = get_effective_card_type(c, cm);
    if (ct != CT_CURSE && ct != CT_STATUS) return false;
    if (is_card_ethereal(c, cm)) return false;
    if (c.id == CardId::SADNESS || c.id == CardId::JOY ||
        c.id == CardId::FRANTIC_ESCAPE || c.id == CardId::BECKON) return false;
    if (cm.target != TT_NONE && c.id != CardId::SLIMED) return false;
    return true;
}

// Guard 11 (v12.0): Zero-FP Hand-Choice Tactical Guard (CHOICE_DISCARD_HAND, CHOICE_EXHAUST_HAND, CHOICE_UPGRADE/TOUCH/NIGHTMARE)
inline void compute_choice_tactical_guards_v12(
    const RunState& r,
    const uint8_t* mask64,
    const int32_t* env_acts64,
    RootParetoMaskV4& out_rpm) noexcept
{
    out_rpm = RootParetoMaskV4{};
    for (int c = 0; c < OBS_MAX_CANDS; ++c) {
        out_rpm.keep[c] = mask64[c] ? 1 : 0;
        out_rpm.dom_target[c] = -1;
        if (mask64[c]) out_rpm.kept_cnt++;
    }
    if (out_rpm.kept_cnt <= 1 || r.done || r.phase != PHASE_COMBAT || r.combat.done) return;
    if (!(get_guard_mask_v11() & 256u)) return;

    const ChoiceMode cmode = static_cast<ChoiceMode>(r.combat.choice.mode);
    const auto& ch = r.combat.choice;
    const auto& p = r.combat.player;
    const bool is_disc = (cmode == CHOICE_DISCARD_HAND);
    const bool is_exh  = (cmode == CHOICE_EXHAUST_HAND);
    const bool is_buff = (cmode == CHOICE_UPGRADE_HAND || cmode == CHOICE_TOUCH_OF_INSANITY || cmode == CHOICE_NIGHTMARE_HAND);
    if (!is_disc && !is_exh && !is_buff) return;

    // Never prune Exhaust choice when BurningSticks unused (exhausting a Skill clones it!)
    if (is_exh && (p.relic_mask2 & RF2_BURNING_STICKS) && !(p.relic_flags2 & RRF2_BURNING_STICKS_USD)) return;

    auto decode_hand_slot = [&](int32_t ea) noexcept -> int {
        int ci = -1;
        if (ea >= 79 && ea <= 88) ci = ea - 79;
        else if (ea >= ACT_EXT_CHOICE_START && ea < ACT_EXT_CHOICE_START + MAX_HAND) ci = ea - ACT_EXT_CHOICE_START;
        if (ci < 0 || ci >= ch.num_candidates) return -1;
        const int hs = static_cast<int>(ch.candidates[ci]);
        return (hs >= 0 && hs < p.hand.count) ? hs : -1;
    };

    bool has_pure_junk = false;
    bool has_real_card = false;
    for (int c = 0; c < OBS_MAX_CANDS; ++c) {
        if (!mask64[c]) continue;
        const int hs = decode_hand_slot(env_acts64[c]);
        if (hs < 0) continue;
        const auto& hc = p.hand.cards[hs];
        if (is_pure_noneth_junk_v12(hc)) has_pure_junk = true;
        const CardType ct = get_effective_card_type(hc, get_card_meta(hc.id));
        if (ct != CT_CURSE && ct != CT_STATUS) has_real_card = true;
    }

    if ((is_disc || is_exh) && has_pure_junk) {
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (!out_rpm.keep[c]) continue;
            const int hs = decode_hand_slot(env_acts64[c]);
            if (hs < 0) continue;
            const auto& hc = p.hand.cards[hs];
            const CardType ct = get_effective_card_type(hc, get_card_meta(hc.id));
            if (ct == CT_CURSE || ct == CT_STATUS) continue; // Keep all curses/statuses (incl. Burn/Ethereal)
            if (is_disc && (is_card_sly(hc) || hc.id == CardId::REFLEX || hc.id == CardId::TACTICIAN)) continue;
            if (is_exh && hc.id == CardId::DRUM_OF_BATTLE) continue;
            out_rpm.keep[c] = 0;
            out_rpm.dom_target[c] = -1;
            out_rpm.pruned_cnt++;
        }
    } else if (is_buff && has_real_card) {
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (!out_rpm.keep[c]) continue;
            const int hs = decode_hand_slot(env_acts64[c]);
            if (hs < 0) continue;
            const auto& hc = p.hand.cards[hs];
            const CardType ct = get_effective_card_type(hc, get_card_meta(hc.id));
            if (ct == CT_CURSE || ct == CT_STATUS) {
                out_rpm.keep[c] = 0;
                out_rpm.dom_target[c] = -1;
                out_rpm.pruned_cnt++;
            }
        }
    }

    out_rpm.kept_cnt = 0;
    out_rpm.unique_cand = -1;
    for (int c = 0; c < OBS_MAX_CANDS; ++c) {
        if (out_rpm.keep[c]) { out_rpm.kept_cnt++; out_rpm.unique_cand = c; }
    }
    if (out_rpm.kept_cnt == 0) {
        for (int c = 0; c < OBS_MAX_CANDS; ++c) { out_rpm.keep[c] = mask64[c] ? 1 : 0; out_rpm.dom_target[c] = -1; }
        out_rpm.pruned_cnt = 0;
        out_rpm.kept_cnt = 0;
        for (int c = 0; c < OBS_MAX_CANDS; ++c) if (out_rpm.keep[c]) { out_rpm.kept_cnt++; out_rpm.unique_cand = c; }
    }
    if (out_rpm.kept_cnt != 1) out_rpm.unique_cand = -1;
}

// Guards 2 + 3 + 4a + 5 + 7 + 8 + 9 (v11.4): Root Tactical Mask, Direct Strict Prunes & MCTS Prior-Floor Boost (< 0.15 ms, 0% FP)
inline void compute_root_tactical_guards_v10(
    const RunState& r,
    const uint8_t* mask64,
    const int32_t* env_acts64,
    int32_t greedy_cand,
    RootParetoMaskV4& out_rpm,
    bool& out_force_search,
    float* out_prior_floor64 = nullptr,
    bool* out_has_pfloor = nullptr) noexcept
{
    if (out_prior_floor64) std::memset(out_prior_floor64, 0, sizeof(float) * OBS_MAX_CANDS);
    if (out_has_pfloor) *out_has_pfloor = false;
    const uint32_t gmask = get_guard_mask_v11();
    if (gmask & 2u) {
        compute_root_pareto_mask_v4(r, mask64, env_acts64, out_rpm);
    } else {
        out_rpm = RootParetoMaskV4{};
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            out_rpm.keep[c] = mask64[c] ? 1 : 0;
            out_rpm.dom_target[c] = -1;
            if (mask64[c]) out_rpm.kept_cnt++;
        }
    }
    if (r.done || r.phase != PHASE_COMBAT || r.combat.done) return;
    if (r.combat.choice.mode != CHOICE_NONE) {
        compute_choice_tactical_guards_v12(r, mask64, env_acts64, out_rpm);
        return;
    }

    CombatState root_det = r.combat;
    sanitize_combat_for_strict_det(root_det);
    const int alive_root = count_targetable_alive_enemies(root_det);
    if (alive_root <= 0) return;

    const int32_t root_ehp = sum_alive_enemy_hp(root_det);
    const int32_t root_eblk = sum_alive_enemy_block_v10(root_det);
    const int end_turn_cand = tf_find_cand(mask64, env_acts64, 0);

    TfEotSummary eot0{};
    const bool has_eot0 = (end_turn_cand >= 0) && make_eot_summary_v10(root_det, root_ehp, eot0) && eot0.et_det;

    // Guard 2b: Orichalcum Multi-Block Greedy Trap (e.g. 2 Defends in hand -> force clean MCTS if greedy picks Defend, NO prior corruption!)
    if ((gmask & 2u) && has_eot0 && !eot0.won && !eot0.dead &&
        (root_det.player.relic_mask & RF_ORICHALCUM) != 0 && root_det.player.block == 0 &&
        greedy_cand >= 0 && greedy_cand < OBS_MAX_CANDS && out_rpm.keep[greedy_cand])
    {
        const int32_t gea = env_acts64[greedy_cand];
        if (gea >= 1 && gea <= 60) {
            CombatState gnxt = root_det;
            if (step_action(gnxt, gea) && !gnxt.done && gnxt.player.block > 0 && gnxt.player.block < 6) {
                TfEotSummary geot{};
                if (make_eot_summary_v10(gnxt, root_ehp, geot) && geot.et_det && geot.hp_eot < eot0.hp_eot) {
                    out_force_search = true;
                }
            }
        }
    }

    // (Guard 2c removed: 24-GPU ablation proved generic 0-effect card prune hurts Fool/IC by -3.65% via card-play counters & hand cycling!)

    // Guard 3: No-Waste End-Turn Guard (prune END_TURN if a deterministic non-exhaust/non-retain/non-star/non-harm card strictly dominates it!)
    bool g3_has_normality = false;
    for (int hh = 0; hh < root_det.player.hand.count; ++hh) {
        if (root_det.player.hand.cards[hh].id == CardId::NORMALITY) { g3_has_normality = true; break; }
    }
    bool g3_any_asleep = false;
    for (int ei = 0; ei < root_det.num_enemies && ei < MAX_ENEMIES; ++ei) {
        if (!root_det.enemies[ei].alive) continue;
        if (root_det.enemies[ei].powers.get(PowerId::ASLEEP_POWER) > 0 ||
            root_det.enemies[ei].powers.get(PowerId::SLUMBER_POWER) > 0) {
            g3_any_asleep = true; break;
        }
    }
    if ((gmask & 8u) && has_eot0 && !eot0.won && !eot0.dead && end_turn_cand >= 0 && out_rpm.keep[end_turn_cand] &&
        !g3_has_normality && !g3_any_asleep &&
        !(root_det.player.relic_mask & (RF_POCKETWATCH | RF_ART_OF_WAR | RF_RUNIC_PYRAMID | RF_RIPPLE_BASIN)) &&
        !(root_det.player.relic_mask2 & (RF2_VELVET_CHOKER | RF2_PAELS_EYE | RF2_HISTORY_COURSE | RF2_DIAMOND_DIADEM)) &&
        root_det.player.powers.get(PowerId::WELL_LAID_PLANS_POWER) == 0 &&
        root_det.player.powers.get(PowerId::SLOTH_POWER) == 0 &&
        root_det.player.powers.get(PowerId::ENCORE_POWER) == 0 &&
        root_det.player.powers.get(PowerId::RINGING_POWER) == 0 &&
        root_det.player.powers.get(PowerId::GIGANTIFICATION_POWER) == 0 &&
        root_det.player.powers.get(PowerId::VIGOR_POWER) == 0)
    {
        int32_t dom_et_c = -1;
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (!out_rpm.keep[c] || c == end_turn_cand) continue;
            const int32_t ea = env_acts64[c];
            if (ea < 1 || ea > 60) continue;
            const int hc_i = (ea - 1) / 6;
            if (hc_i >= root_det.player.hand.count) continue;
            const auto& hcard = root_det.player.hand.cards[hc_i];
            const auto hcm = get_card_meta(hcard.id);
            if ((hcard.flags & CF_RETAIN) || (hcm.meta_flags & CMF_RETAIN)) continue;
            CombatState nxt = root_det;
            if (!step_action(nxt, ea)) continue;
            const bool ended_imm = (nxt.round_num != root_det.round_num) || (nxt.player.turn_num != root_det.player.turn_num) || ((nxt.end_turn_flags & 4u) != 0);
            if (nxt.done || ended_imm || nxt.choice.mode != CHOICE_NONE) continue;
            if (step_used_nondet_rng(root_det, nxt, alive_root)) continue;
            if (nxt.player.cards_drawn_combat != root_det.player.cards_drawn_combat) continue;
            if (!draw_pile_untouched(root_det.player.draw, nxt.player.draw, false)) continue;
            if (nxt.player.exhaust.count != root_det.player.exhaust.count) continue;
            if (nxt.player.stars < root_det.player.stars) continue;
            if (nxt.player.hp < root_det.player.hp) continue;
            if (any_enemy_gained_power_v10(root_det, nxt)) continue;

            TfEotSummary eot_c{};
            if (!make_eot_summary_v10(nxt, root_ehp, eot_c) || !eot_c.et_det) continue;
            if (tf_eot_dominates(eot_c, eot0)) {
                dom_et_c = c;
                break;
            }
        }
        if (dom_et_c >= 0) {
            out_rpm.keep[end_turn_cand] = 0;
            // v11.11: ALWAYS cleanly renormalize (-1) over surviving moves — NEVER dump END_TURN's prior onto hand[0/1]!
            out_rpm.dom_target[end_turn_cand] = -1;
            out_rpm.pruned_cnt++;
            if (greedy_cand == end_turn_cand) out_force_search = true;
        }
    }

    // Guard 8 (v11): Prune strictly useless FlexPotion (0 playable attacks) / SpeedPotion (0 playable block cards or 0 unblocked dmg)
    if ((gmask & 16u) && has_eot0 && !eot0.won && !eot0.dead) {
        bool any_playable_atk = false, any_playable_blk = false;
        for (int h = 0; h < root_det.player.hand.count; ++h) {
            if (!can_play_card_untargeted(root_det, h)) continue;
            const auto& hc = root_det.player.hand.cards[h];
            const auto cm_h = get_card_meta(hc.id);
            if (get_effective_card_type(hc, cm_h) == CT_ATTACK) any_playable_atk = true;
            if (((hc.flags & CF_UPGRADED) ? cm_h.upg_blk : cm_h.base_blk) > 0) any_playable_blk = true;
        }
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (!out_rpm.keep[c]) continue;
            const int32_t ea = env_acts64[c];
            int sl = -1;
            if (ea >= 61 && ea <= 78) sl = (ea - 61) / 6;
            else if (ea >= 100 && ea <= 111) sl = 3 + (ea - 100) / 6;
            else if (ea >= ACT_EXT_COMBAT_POT_START && ea < ACT_EXT_COMBAT_POT_START + 60) sl = 5 + (ea - ACT_EXT_COMBAT_POT_START) / 6;
            if (sl < 0 || sl >= MAX_POTIONS) continue;
            const PotionId pid = root_det.player.potions[sl];
            if (pid == PotionId::FLEX_POTION && !any_playable_atk) {
                out_rpm.keep[c] = 0;
                out_rpm.pruned_cnt++;
            } else if (pid == PotionId::SPEED_POTION && (!any_playable_blk || eot0.hp_eot >= static_cast<int32_t>(root_det.player.hp))) {
                out_rpm.keep[c] = 0;
                out_rpm.pruned_cnt++;
            }
        }
    }

    // Guard 5a (v11.4): Direct 0%-FP Prune for strictly dominated same-card targets on multi-enemy boards:
    //   - N10: Overkilling an enemy already guaranteed dead from Poison (poison >= hp) or non-attacking Doom (doom >= hp, d == 0)
    //   - N3:  Pure-Weak card (no Vuln/Poison/Doom applied) targeting a non-attacking enemy while an attacking enemy is strictly better
    //   - N2:  Single-target attack chipping a surviving enemy when targeting another enemy IMMEDIATELY KILLS an attacker & saves >= 3 HP!
    if ((gmask & 16u) && alive_root >= 2) {
        bool hand_has_kill_meta = false;
        for (int hh = 0; hh < root_det.player.hand.count; ++hh) {
            const CardId cid = root_det.player.hand.cards[hh].id;
            if (cid == CardId::FEED || cid == CardId::HAND_OF_GREED || cid == CardId::THE_HUNT) {
                hand_has_kill_meta = true; break;
            }
        }
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (!out_rpm.keep[c]) continue;
            const int32_t act1 = env_acts64[c];
            if (act1 < 1 || act1 > 60) continue;
            const int h = (act1 - 1) / 6, t1 = (act1 - 1) % 6;
            if (h >= root_det.player.hand.count || t1 >= root_det.num_enemies || !root_det.enemies[t1].alive) continue;
            const auto& hc = root_det.player.hand.cards[h];
            const auto cmeta = get_card_meta(hc.id);
            if (get_combat_card_target(root_det, hc, cmeta) != TT_ANY_ENEMY) continue;
            const CardType ct = get_effective_card_type(hc, cmeta);

            const auto& en1 = root_det.enemies[t1];
            const int pois1 = en1.powers.get(PowerId::POISON_POWER);
            const int doom1 = en1.powers.get(PowerId::DOOM_POWER);
            const bool t1_atk = (en1.intent_hits > 0 && en1.intent_dmg > 0);
            const bool t1_already_dead = (en1.hp > 0) && ((pois1 >= en1.hp) || (doom1 >= en1.hp && !t1_atk));
            const bool t1_non_atk = !t1_atk;

            CombatState s1 = root_det;
            if (!step_action(s1, act1) || s1.done || s1.choice.mode != CHOICE_NONE ||
                step_used_nondet_rng(root_det, s1, alive_root)) continue;
            const bool t1_survived = (s1.enemies[t1].alive && !(s1.enemies[t1].flags & EF_REVIVING));
            TfEotSummary e1{};
            if (!make_eot_summary_v10(s1, root_ehp, e1) || !e1.et_det) continue;

            const bool applied_weak_only = t1_non_atk &&
                (s1.enemies[t1].powers.get(PowerId::WEAK_POWER) > en1.powers.get(PowerId::WEAK_POWER)) &&
                (s1.enemies[t1].powers.get(PowerId::VULNERABLE_POWER) == en1.powers.get(PowerId::VULNERABLE_POWER)) &&
                (s1.enemies[t1].powers.get(PowerId::POISON_POWER) == pois1) &&
                (s1.enemies[t1].powers.get(PowerId::DOOM_POWER) == doom1);

            const bool check_n2 = (ct == CT_ATTACK && t1_survived && !hand_has_kill_meta &&
                                   s1.player.cards_drawn_combat == root_det.player.cards_drawn_combat);
            if (!t1_already_dead && !applied_weak_only && !check_n2) continue;

            for (int t2 = 0; t2 < root_det.num_enemies && t2 < MAX_ENEMIES; ++t2) {
                if (t2 == t1 || !root_det.enemies[t2].alive || (root_det.enemies[t2].flags & EF_REVIVING)) continue;
                const auto& en2 = root_det.enemies[t2];
                const bool t2_atk = (en2.intent_hits > 0 && en2.intent_dmg > 0);
                const int32_t act2 = 1 + h * 6 + t2;
                const int32_t c2 = tf_find_cand(mask64, env_acts64, act2);
                if (c2 < 0 || !out_rpm.keep[c2]) continue;
                CombatState s2 = root_det;
                if (!step_action(s2, act2) || s2.done || s2.choice.mode != CHOICE_NONE ||
                    step_used_nondet_rng(root_det, s2, alive_root)) continue;
                TfEotSummary e2{};
                if (!make_eot_summary_v10(s2, root_ehp, e2) || !e2.et_det) continue;

                const bool dominates_poison_doom = t1_already_dead &&
                    (e2.hp_eot >= e1.hp_eot && s2.player.hp >= s1.player.hp && e2.scale_score >= e1.scale_score &&
                     (e2.dmg_dealt > e1.dmg_dealt ||
                      (sum_alive_enemy_hp(s2) < sum_alive_enemy_hp(s1) && (t2_atk || e2.hp_eot > e1.hp_eot))));
                const bool dominates_weak = applied_weak_only && t2_atk &&
                    (e2.hp_eot > e1.hp_eot) && (e2.dmg_dealt >= e1.dmg_dealt) &&
                    (e2.scale_score >= e1.scale_score) && (s2.player.hp >= s1.player.hp) &&
                    !any_enemy_gained_power_v10(s1, s2);
                const bool t2_killed = (!s2.enemies[t2].alive || (s2.enemies[t2].flags & EF_REVIVING));
                bool can_still_kill_t2_after_s1 = false;
                if (check_n2 && t2_killed && t2_atk) {
                    // Never prune smart anti-overkill sequencing (e.g. Heavy Attack -> t0, then Strike -> 5 HP t2)!
                    for (int h_rem = 0; h_rem < s1.player.hand.count; ++h_rem) {
                        if (!can_play_card(s1, h_rem, t2)) continue;
                        const auto& crem = s1.player.hand.cards[h_rem];
                        const auto mrem = get_card_meta(crem.id);
                        const auto ttrem = get_combat_card_target(s1, crem, mrem);
                        const int32_t ea_rem = 1 + h_rem * 6 + ((ttrem == TT_ANY_ENEMY) ? t2 : 0);
                        CombatState s1_k = s1;
                        if (step_action(s1_k, ea_rem) && (!s1_k.enemies[t2].alive || (s1_k.enemies[t2].flags & EF_REVIVING))) {
                            can_still_kill_t2_after_s1 = true;
                            break;
                        }
                    }
                }
                const bool t2_safe_kill = t2_killed && t2_atk && !can_still_kill_t2_after_s1 &&
                    en2.powers.get(PowerId::REATTACH_POWER) == 0 &&
                    en2.powers.get(PowerId::ADAPTABLE_POWER) == 0 &&
                    en2.powers.get(PowerId::ILLUSION_POWER) == 0 &&
                    !any_enemy_gained_power_v10(root_det, s2) &&
                    s2.player.powers.get(PowerId::VULNERABLE_POWER) <= s1.player.powers.get(PowerId::VULNERABLE_POWER) &&
                    s2.player.powers.get(PowerId::WEAK_POWER) <= s1.player.powers.get(PowerId::WEAK_POWER) &&
                    s2.player.powers.get(PowerId::FRAIL_POWER) <= s1.player.powers.get(PowerId::FRAIL_POWER);
                const bool dominates_n2 = check_n2 && (room_kind_of(r) != 2) && t2_safe_kill &&
                    (e2.hp_eot >= e1.hp_eot + 5) && (e2.scale_score >= e1.scale_score) &&
                    (s2.player.hp >= s1.player.hp);

                if (dominates_poison_doom || dominates_weak || dominates_n2) {
                    out_rpm.keep[c] = 0;
                    out_rpm.dom_target[c] = static_cast<int8_t>(c2);
                    out_rpm.pruned_cnt++;
                    break;
                }
            }
        }
    }

    // Guard 7a (v11.4): Direct 0%-FP Prune for Pen Nib == 9 wasted on weak non-killing attack when >=2x & >=+10 dmg attack exists!
    if ((gmask & 16u) && (root_det.player.relic_mask & RF_PEN_NIB) && root_det.player.pen_nib_ctr == 9) {
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (!out_rpm.keep[c]) continue;
            const int32_t act1 = env_acts64[c];
            if (act1 < 1 || act1 > 60) continue;
            const int h1 = (act1 - 1) / 6;
            if (h1 >= root_det.player.hand.count) continue;
            const auto& hc1 = root_det.player.hand.cards[h1];
            if (get_effective_card_type(hc1, get_card_meta(hc1.id)) != CT_ATTACK) continue;
            CombatState s1 = root_det;
            if (!step_action(s1, act1) || s1.done || s1.choice.mode != CHOICE_NONE ||
                step_used_nondet_rng(root_det, s1, alive_root)) continue;
            if (count_targetable_alive_enemies(s1) < alive_root) continue; // Don't prune if weak attack kills!
            if (s1.player.cards_drawn_combat != root_det.player.cards_drawn_combat) continue;
            const int32_t dmg1 = root_ehp - sum_alive_enemy_hp(s1);
            if (dmg1 <= 0) continue;
            TfEotSummary e1{};
            if (!make_eot_summary_v10(s1, root_ehp, e1) || !e1.et_det) continue;

            for (int c2 = 0; c2 < OBS_MAX_CANDS; ++c2) {
                if (!out_rpm.keep[c2] || c2 == c) continue;
                const int32_t act2 = env_acts64[c2];
                if (act2 < 1 || act2 > 60) continue;
                const int h2 = (act2 - 1) / 6;
                if (h2 == h1 || h2 >= root_det.player.hand.count) continue;
                const auto& hc2 = root_det.player.hand.cards[h2];
                if (get_effective_card_type(hc2, get_card_meta(hc2.id)) != CT_ATTACK) continue;
                CombatState s2 = root_det;
                if (!step_action(s2, act2) || s2.choice.mode != CHOICE_NONE ||
                    step_used_nondet_rng(root_det, s2, alive_root)) continue;
                const int32_t dmg2 = root_ehp - sum_alive_enemy_hp(s2);
                if (dmg2 < dmg1 * 2 || dmg2 < dmg1 + 10) continue;
                if (s2.done) {
                    if (s2.won && s2.player.hp >= s1.player.hp) {
                        out_rpm.keep[c] = 0; out_rpm.dom_target[c] = static_cast<int8_t>(c2); out_rpm.pruned_cnt++; break;
                    }
                    continue;
                }
                TfEotSummary e2{};
                if (!make_eot_summary_v10(s2, root_ehp, e2) || !e2.et_det) continue;
                if (e2.hp_eot >= e1.hp_eot && e2.scale_score >= e1.scale_score &&
                    s2.player.hp >= s1.player.hp && !any_enemy_gained_power_v10(s1, s2))
                {
                    out_rpm.keep[c] = 0;
                    out_rpm.dom_target[c] = static_cast<int8_t>(c2);
                    out_rpm.pruned_cnt++;
                    break;
                }
            }
        }
    }

    // Guard 9 (v11.5+v12.0): Direct 0%-FP Prune for SOVEREIGN_BLADE played BEFORE a playable affordable FORGE card (incl. cross-class!)
    // Covers BOTH non-draw Forge (Refine Blade, Wrought in War, The Smith) AND draw Forge (Spoils of Battle) when no hand overflow!
    if ((gmask & 16u)) {
        const bool pn9 = ((root_det.player.relic_mask & RF_PEN_NIB) != 0 && root_det.player.pen_nib_ctr == 9);
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (!out_rpm.keep[c]) continue;
            const int32_t act1 = env_acts64[c];
            if (act1 < 1 || act1 > 60) continue;
            const int h1 = (act1 - 1) / 6, t1 = (act1 - 1) % 6;
            if (h1 >= root_det.player.hand.count) continue;
            if (root_det.player.hand.cards[h1].id != CardId::SOVEREIGN_BLADE) continue;
            CombatState s1 = root_det;
            if (!step_action(s1, act1) || s1.done || s1.choice.mode != CHOICE_NONE ||
                step_used_nondet_rng(root_det, s1, alive_root)) continue;

            for (int c2 = 0; c2 < OBS_MAX_CANDS; ++c2) {
                if (!out_rpm.keep[c2] || c2 == c) continue;
                const int32_t act2 = env_acts64[c2];
                if (act2 < 1 || act2 > 60) continue;
                const int h2 = (act2 - 1) / 6;
                if (h2 == h1 || h2 >= root_det.player.hand.count) continue;
                const auto& hc2 = root_det.player.hand.cards[h2];
                // Never waste Pen Nib=9 on a Forge Attack before Sovereign Blade!
                if (pn9 && get_effective_card_type(hc2, get_card_meta(hc2.id)) == CT_ATTACK) continue;
                CombatState s2 = root_det;
                if (!step_action(s2, act2) || s2.done || s2.choice.mode != CHOICE_NONE) continue;
                if (s2.player.forge_total_combat <= root_det.player.forge_total_combat) continue;
                if (s2.player.hp < root_det.player.hp) continue;
                if (any_enemy_gained_power_v10(root_det, s2)) continue;
                const int drawn = static_cast<int>(s2.player.cards_drawn_combat) - static_cast<int>(root_det.player.cards_drawn_combat);
                // Guard against hand overflow when Forge card draws (e.g. Spoils of Battle draws 2)
                if (drawn > 0 && static_cast<int>(root_det.player.hand.count) - 1 + drawn > MAX_HAND) continue;
                // Find SOVEREIGN_BLADE in s2 hand & verify it is still playable on t1!
                int h_sb2 = -1;
                for (int hh = 0; hh < s2.player.hand.count; ++hh) {
                    if (s2.player.hand.cards[hh].id == CardId::SOVEREIGN_BLADE && can_play_card(s2, hh, t1)) {
                        h_sb2 = hh; break;
                    }
                }
                if (h_sb2 < 0) continue;
                if (drawn > 0) {
                    // Forge + Draw (e.g. Spoils of Battle) before Sovereign Blade strictly adds Forge dmg AND card info!
                    out_rpm.keep[c] = 0;
                    out_rpm.dom_target[c] = static_cast<int8_t>(c2);
                    out_rpm.pruned_cnt++;
                    break;
                }
                if (step_used_nondet_rng(root_det, s2, alive_root)) continue;
                if (!draw_pile_untouched(root_det.player.draw, s2.player.draw, false)) continue;
                CombatState s21 = s2;
                if (!step_action(s21, 1 + h_sb2 * 6 + t1) || s21.choice.mode != CHOICE_NONE ||
                    step_used_nondet_rng(s2, s21, count_targetable_alive_enemies(s2))) continue;
                const int h2_in_s1 = (h2 > h1) ? (h2 - 1) : h2;
                if (h2_in_s1 < 0 || h2_in_s1 >= s1.player.hand.count) continue;
                CombatState s12 = s1;
                if (!step_action(s12, 1 + h2_in_s1 * 6 + ((act2 - 1) % 6)) || s12.done || s12.choice.mode != CHOICE_NONE) continue;
                if (s21.done) {
                    if (s21.won && s21.player.hp >= s12.player.hp) {
                        out_rpm.keep[c] = 0; out_rpm.dom_target[c] = static_cast<int8_t>(c2); out_rpm.pruned_cnt++; break;
                    }
                    continue;
                }
                if (s21.player.energy < s12.player.energy || s21.player.stars < s12.player.stars) continue;
                TfEotSummary e12{}, e21{};
                if (make_eot_summary_v10(s12, root_ehp, e12) && e12.et_det &&
                    make_eot_summary_v10(s21, root_ehp, e21) && e21.et_det &&
                    tf_eot_dominates(e21, e12))
                {
                    out_rpm.keep[c] = 0;
                    out_rpm.dom_target[c] = static_cast<int8_t>(c2);
                    out_rpm.pruned_cnt++;
                    break;
                }
            }
        }
    }

    // Guard 10 (v12.0+v12.1): Direct 0%-FP Prune for BATTLE_TRANCE when a safe draw card B is playable right now
    // AND either B costs 0 energy/stars OR remaining energy after B >= max public card cost in draw (so zero energy lock!).
    if ((gmask & 512u) && root_det.player.hand.count < MAX_HAND &&
        (root_det.player.draw.count > 0 || root_det.player.discard.count > 0) &&
        root_det.player.powers.get(PowerId::RINGING_POWER) <= 0 &&
        root_det.player.powers.get(PowerId::SLOTH_POWER) <= 0 &&
        root_det.player.powers.get(PowerId::NO_DRAW_POWER) <= 0)
    {
        const bool pn9_bt = ((root_det.player.relic_mask & RF_PEN_NIB) != 0 && root_det.player.pen_nib_ctr == 9);
        const bool atk_buff_bt = (pn9_bt ||
                                  root_det.player.powers.get(PowerId::VIGOR_POWER) > 0 ||
                                  root_det.player.powers.get(PowerId::GIGANTIFICATION_POWER) > 0 ||
                                  root_det.player.powers.get(PowerId::DOUBLE_DAMAGE_POWER) > 0);
        const bool has_snecko_bt = (root_det.player.powers.get(PowerId::CONFUSED_POWER) > 0);
        auto max_pile_cost = [](const CombatState& cs, const auto& pile) noexcept -> int {
            int mx = 0;
            for (int i = 0; i < pile.count; ++i) {
                const auto& cc = pile.cards[i];
                const auto ccm = get_card_meta(cc.id);
                if (ccm.type == CT_CURSE || ccm.type == CT_STATUS) continue;
                if (ccm.meta_flags & CMF_XCOST) return 99;
                int co = get_card_local_energy_cost(cs, cc, ccm);
                if (co > mx) mx = co;
            }
            return mx;
        };
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (!out_rpm.keep[c]) continue;
            const int32_t actA = env_acts64[c];
            if (actA < 1 || actA > 60) continue;
            const int hA = (actA - 1) / 6;
            if (hA >= root_det.player.hand.count || root_det.player.hand.cards[hA].id != CardId::BATTLE_TRANCE) continue;
            const int bt_draw = (root_det.player.hand.cards[hA].flags & CF_UPGRADED) ? 4 : 3;
            int max_draw_c = has_snecko_bt ? 3 : max_pile_cost(root_det, root_det.player.draw);
            if (!has_snecko_bt && root_det.player.draw.count < bt_draw) {
                max_draw_c = std::max(max_draw_c, max_pile_cost(root_det, root_det.player.discard));
            }
            for (int c2 = 0; c2 < OBS_MAX_CANDS; ++c2) {
                if (!out_rpm.keep[c2] || c2 == c) continue;
                const int32_t actB = env_acts64[c2];
                if (actB < 1 || actB > 60) continue;
                const int hB = (actB - 1) / 6;
                if (hB == hA || hB >= root_det.player.hand.count) continue;
                const auto& hcB = root_det.player.hand.cards[hB];
                if (hcB.id == CardId::BATTLE_TRANCE || hcB.id == CardId::BULLET_TIME) continue;
                const auto b_type = get_effective_card_type(hcB, get_card_meta(hcB.id));
                if (atk_buff_bt && b_type == CT_ATTACK) continue;
                if (b_type == CT_ATTACK) {
                    const int tB = (actB - 1) % 6;
                    if (tB < root_det.num_enemies && root_det.enemies[tB].alive &&
                        (root_det.enemies[tB].powers.get(PowerId::ASLEEP_POWER) > 0 ||
                         root_det.enemies[tB].powers.get(PowerId::SLUMBER_POWER) > 0)) continue;
                }
                CombatState sB = root_det;
                if (!step_action(sB, actB) || sB.done || sB.choice.mode != CHOICE_NONE) continue;
                if (sB.round_num != root_det.round_num || sB.player.turn_num != root_det.player.turn_num) continue;
                if (sB.player.stars < root_det.player.stars) continue;
                const bool zero_cost_b = (sB.player.energy >= root_det.player.energy);
                const bool safe_paid_b = (!zero_cost_b && sB.player.energy >= max_draw_c &&
                                          (hcB.id == CardId::SHRUG_IT_OFF || hcB.id == CardId::POMMEL_STRIKE ||
                                           hcB.id == CardId::BACKFLIP || hcB.id == CardId::COOLHEADED ||
                                           hcB.id == CardId::SKIM));
                if (!zero_cost_b && !safe_paid_b) continue;
                if (sB.player.hp < root_det.player.hp) continue;
                if (any_enemy_gained_power_v10(root_det, sB)) continue;
                const int drawnB = static_cast<int>(sB.player.cards_drawn_combat) - static_cast<int>(root_det.player.cards_drawn_combat);
                if (drawnB <= 0) continue;
                // Ensure zero hand overflow after playing B then BATTLE_TRANCE!
                if (static_cast<int>(sB.player.hand.count) - 1 + bt_draw > MAX_HAND) continue;
                out_rpm.keep[c] = 0;
                out_rpm.dom_target[c] = -1;
                out_rpm.pruned_cnt++;
                break;
            }
        }
    }

    // Guard 12 (v12.0): Direct 0%-FP Prune for single-target kill strictly dominated by a same-or-cheaper AoE kill (R3d)!
    if ((gmask & 1024u) && alive_root >= 2 && room_kind_of(r) != 2) {
        const bool pn9_aoe = ((root_det.player.relic_mask & RF_PEN_NIB) != 0 && root_det.player.pen_nib_ctr == 9);
        bool has_kill_meta_aoe = false;
        for (int hh = 0; hh < root_det.player.hand.count; ++hh) {
            const CardId cid = root_det.player.hand.cards[hh].id;
            if (cid == CardId::FEED || cid == CardId::HAND_OF_GREED || cid == CardId::THE_HUNT) {
                has_kill_meta_aoe = true; break;
            }
        }
        if (!has_kill_meta_aoe && !pn9_aoe) {
            for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                if (!out_rpm.keep[c]) continue;
                const int32_t act1 = env_acts64[c];
                if (act1 < 1 || act1 > 60) continue;
                const int h1 = (act1 - 1) / 6, t1 = (act1 - 1) % 6;
                if (h1 >= root_det.player.hand.count || t1 >= root_det.num_enemies || !root_det.enemies[t1].alive) continue;
                const auto& hc1 = root_det.player.hand.cards[h1];
                const auto cm1 = get_card_meta(hc1.id);
                if (get_effective_card_type(hc1, cm1) != CT_ATTACK || get_combat_card_target(root_det, hc1, cm1) != TT_ANY_ENEMY) continue;
                CombatState s1 = root_det;
                if (!step_action(s1, act1) || s1.done || s1.choice.mode != CHOICE_NONE ||
                    step_used_nondet_rng(root_det, s1, alive_root)) continue;
                if (s1.enemies[t1].alive && !(s1.enemies[t1].flags & EF_REVIVING)) continue; // Must kill t1
                if (s1.player.cards_drawn_combat != root_det.player.cards_drawn_combat) continue;
                if (s1.player.block > root_det.player.block || s1.player.powers.count > root_det.player.powers.count) continue;
                if (s1.player.orb_slot_count > root_det.player.orb_slot_count || !tf_orbs_equal(root_det.player, s1.player)) continue;
                const int32_t ehp1 = sum_alive_enemy_hp(s1);
                TfEotSummary e1{};
                if (!make_eot_summary_v10(s1, root_ehp, e1) || !e1.et_det) continue;

                for (int c2 = 0; c2 < OBS_MAX_CANDS; ++c2) {
                    if (!out_rpm.keep[c2] || c2 == c) continue;
                    const int32_t act2 = env_acts64[c2];
                    if (act2 < 1 || act2 > 60) continue;
                    const int h2 = (act2 - 1) / 6;
                    if (h2 == h1 || h2 >= root_det.player.hand.count) continue;
                    const auto& hc2 = root_det.player.hand.cards[h2];
                    const auto cm2 = get_card_meta(hc2.id);
                    if (get_effective_card_type(hc2, cm2) != CT_ATTACK || get_combat_card_target(root_det, hc2, cm2) != TT_ALL_ENEMY) continue;
                    CombatState s2 = root_det;
                    if (!step_action(s2, act2) || s2.choice.mode != CHOICE_NONE) continue;
                    if (s2.done) {
                        if (s2.won && s2.player.hp >= s1.player.hp) {
                            out_rpm.keep[c] = 0; out_rpm.dom_target[c] = -1; out_rpm.pruned_cnt++; break;
                        }
                        continue;
                    }
                    if (s2.enemies[t1].alive && !(s2.enemies[t1].flags & EF_REVIVING)) continue; // AoE must also kill t1
                    if (s2.player.energy < s1.player.energy || s2.player.stars < s1.player.stars) continue; // Same or cheaper!
                    if (s2.player.hp < s1.player.hp || s2.player.exhaust.count > s1.player.exhaust.count) continue;
                    if (any_enemy_gained_power_v10(s1, s2)) continue;
                    if (tf_count_status_curse_deck(s2) > tf_count_status_curse_deck(s1)) continue;
                    if (sum_alive_enemy_hp(s2) >= ehp1) continue; // Must deal strictly more total damage!
                    const int drawn2 = static_cast<int>(s2.player.cards_drawn_combat) - static_cast<int>(root_det.player.cards_drawn_combat);
                    if (drawn2 > 0 && static_cast<int>(root_det.player.hand.count) - 1 + drawn2 > MAX_HAND) continue;
                    if (drawn2 == 0) {
                        if (step_used_nondet_rng(root_det, s2, alive_root)) continue;
                        TfEotSummary e2{};
                        if (!make_eot_summary_v10(s2, root_ehp, e2) || !e2.et_det) continue;
                        if (e2.hp_eot < e1.hp_eot || e2.scale_score < e1.scale_score) continue;
                    }
                    out_rpm.keep[c] = 0;
                    out_rpm.dom_target[c] = -1;
                    out_rpm.pruned_cnt++;
                    break;
                }
            }
        }
    }

    // Recompute kept_cnt & unique_cand cleanly
    out_rpm.kept_cnt = 0;
    out_rpm.unique_cand = -1;
    for (int c = 0; c < OBS_MAX_CANDS; ++c) {
        if (out_rpm.keep[c]) { out_rpm.kept_cnt++; out_rpm.unique_cand = c; }
    }
    if (out_rpm.kept_cnt == 0) {
        for (int c = 0; c < OBS_MAX_CANDS; ++c) { out_rpm.keep[c] = mask64[c] ? 1 : 0; out_rpm.dom_target[c] = -1; }
        out_rpm.pruned_cnt = 0;
        out_rpm.kept_cnt = 0;
        for (int c = 0; c < OBS_MAX_CANDS; ++c) if (out_rpm.keep[c]) { out_rpm.kept_cnt++; out_rpm.unique_cand = c; }
    }
    if (out_rpm.kept_cnt != 1) out_rpm.unique_cand = -1;

    // Guard 4a (v11.7): Clean force_search trigger ONLY (ZERO prior_floor corruption! 24-GPU forensics proved
    // artificial 0.35-0.40 prior floors + KL bypass caused -3% to -15% noisy flips on Fool/Silent/IC!).
    // Direct 0%-FP prunes (Guards 1/2a/3/5a/7a/8/9) + Post-MCTS PV Swap (Guard 4b) handle blunders with 0% policy distortion!
    if ((gmask & 32u) && greedy_cand >= 0 && greedy_cand < OBS_MAX_CANDS && out_rpm.keep[greedy_cand]) {
        const int32_t actA = env_acts64[greedy_cand];
        if (actA >= 1 && actA <= 60) {
            const int hA = (actA - 1) / 6;
            for (int cB = 0; cB < OBS_MAX_CANDS; ++cB) {
                if (!out_rpm.keep[cB] || cB == greedy_cand) continue;
                const int32_t actB = env_acts64[cB];
                if (actB < 1 || actB > 60) continue;
                if (pair_order_strictly_better_v10(root_det, alive_root, root_ehp, actA, actB)) {
                    out_force_search = true;
                    break;
                }
                if (hA < root_det.player.hand.count &&
                    root_det.player.hand.cards[hA].id == CardId::BATTLE_TRANCE &&
                    root_det.player.hand.count < MAX_HAND &&
                    (root_det.player.draw.count > 0 || root_det.player.discard.count > 0))
                {
                    const int hB = (actB - 1) / 6;
                    if (hB != hA && hB < root_det.player.hand.count &&
                        root_det.player.hand.cards[hB].id != CardId::BATTLE_TRANCE &&
                        root_det.player.hand.cards[hB].id != CardId::BULLET_TIME)
                    {
                        CombatState sB = root_det;
                        if (step_action(sB, actB) && !sB.done && sB.choice.mode == CHOICE_NONE &&
                            sB.player.cards_drawn_combat > root_det.player.cards_drawn_combat &&
                            sB.player.hand.count < MAX_HAND)
                        {
                            out_force_search = true;
                            break;
                        }
                    }
                }
            }
        }
    }
    (void)out_prior_floor64;
    (void)out_has_pfloor;
}

// Helper for Guard 6b: Post-MCTS Battle Trance -> DrawCard exact swap!
// When MCTS chose BATTLE_TRANCE (0-cost, applies NO_DRAW) AND its own same-turn PV plays a draw card B right after it,
// playing B BEFORE BATTLE_TRANCE strictly draws more cards (since BATTLE_TRANCE would have blocked B's draw!).
inline bool is_draw_before_battle_trance_strictly_better_v11(
    const CombatState& root_det,
    int32_t actA,
    int32_t actB) noexcept
{
    if (actA < 1 || actA > 60 || actB < 1 || actB > 60) return false;
    const int hA = (actA - 1) / 6, hB = (actB - 1) / 6;
    if (hA == hB || hA >= root_det.player.hand.count || hB >= root_det.player.hand.count) return false;
    if (root_det.player.hand.cards[hA].id != CardId::BATTLE_TRANCE) return false;
    if (root_det.player.hand.cards[hB].id == CardId::BATTLE_TRANCE ||
        root_det.player.hand.cards[hB].id == CardId::BULLET_TIME) return false;
    if (root_det.player.hand.count >= MAX_HAND) return false;
    if (root_det.player.draw.count == 0 && root_det.player.discard.count == 0) return false;
    CombatState sB = root_det;
    if (!step_action(sB, actB) || sB.done || sB.choice.mode != CHOICE_NONE) return false;
    if (sB.round_num != root_det.round_num || sB.player.turn_num != root_det.player.turn_num) return false;
    // B actually draws at least 1 card AND leaves hand space so BATTLE_TRANCE is still playable!
    return (sB.player.cards_drawn_combat > root_det.player.cards_drawn_combat &&
            sB.player.hand.count < MAX_HAND);
}

// Guard 4b: Post-MCTS Zero-Disruption Exact Pairwise Swap
//   When MCTS chose card A AND its own planned next action under A is card B,
//   if B -> A strictly dominates A -> B in all dimensions, swap to B first!
inline int32_t check_strict_pair_order_swap_v10(
    const RunState& r,
    int32_t chosen_actA,
    int32_t planned_actB_in_child,
    const uint8_t* mask64,
    const int32_t* env_acts64) noexcept
{
    if (r.done || r.phase != PHASE_COMBAT || r.combat.done || r.combat.choice.mode != CHOICE_NONE) return -1;
    if (chosen_actA < 1 || chosen_actA > 60 || planned_actB_in_child < 1 || planned_actB_in_child > 60) return -1;

    CombatState root_det = r.combat;
    sanitize_combat_for_strict_det(root_det);
    const int alive_root = count_targetable_alive_enemies(root_det);
    if (alive_root <= 0) return -1;

    const int hA = (chosen_actA - 1) / 6;
    const int hB_child = (planned_actB_in_child - 1) / 6;
    const int tB = (planned_actB_in_child - 1) % 6;
    if (hA < 0 || hA >= root_det.player.hand.count) return -1;

    // Map child hand index hB_child back to root hand index (assuming playing A removed hA)
    const int hB_root = (hB_child >= hA) ? (hB_child + 1) : hB_child;
    if (hB_root < 0 || hB_root >= root_det.player.hand.count || hB_root == hA) return -1;

    const int32_t actB_root = 1 + hB_root * 6 + tB;
    // Verify actB_root is legal in root mask64
    if (tf_find_cand(mask64, env_acts64, actB_root) < 0) return -1;

    const int32_t root_ehp = sum_alive_enemy_hp(root_det);
    if (pair_order_strictly_better_v10(root_det, alive_root, root_ehp, chosen_actA, actB_root)) {
        return actB_root;
    }
    return -1;
}

} // namespace sts2::search
