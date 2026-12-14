#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include "sts2/search/determinize.hpp"
#include "sts2/search/lethal_solver.hpp"

namespace sts2::search {

// ============================================================================
// Shared Zero-FP Combat Tactics Helpers:
//   - Public combat hash (draw-order & hidden-RNG invariant, Strict No-S/L)
//   - Carry-over relic setup scoring & priming detection
//   - End-of-turn (EOT) state summary & strict dominance comparison
//   - Meta-card (Feed / Hand of Greed / The Hunt / Alchemize) protection checks
// ============================================================================

// Public state hash independent of hidden draw order & hidden RNG streams (for TurnPlanCache validation)
inline uint64_t tf_public_combat_hash(const CombatState& s) noexcept {
    uint64_t h = hash_lethal_state(s);
    hash_combine(h, hash_pile_ordered(s.player.hand.cards, s.player.hand.count));
    hash_combine(h, static_cast<uint64_t>(s.round_num) | (static_cast<uint64_t>(s.player.turn_num) << 8) |
                    (static_cast<uint64_t>(s.choice.mode) << 16) | (static_cast<uint64_t>(s.player.potions_used_combat) << 24));
    return h;
}

inline int tf_find_cand(const uint8_t* mask64, const int32_t* env_acts64, int32_t env_act) noexcept {
    for (int c = 0; c < OBS_MAX_CANDS; ++c) {
        if (mask64[c] && env_acts64[c] == env_act) return c;
    }
    return -1;
}


inline bool tf_is_final_boss(const RunState& r) noexcept {
    return r.act >= 3 && r.current_room_type == MPT_BOSS && (!r.map.has_second_boss || r.boss_stage >= 1);
}

inline float tf_relic_setup_bonus_hp(const RunState& r) noexcept {
    if (r.done || tf_is_final_boss(r)) return 0.0f;
    const uint64_t rlo = r.combat_relic_lo;
    const uint64_t rhi = r.combat_relic_hi;
    const uint16_t rgm = r.regent_relic_mask;
    float b = 0.0f;
    if (rlo & RF_HAPPY_FLOWER) {
        if (r.happy_flower_ctr == 2) b += 0.025f;
        else if (r.happy_flower_ctr == 1) b += 0.008f;
    }
    if (rlo & RF_PENDULUM) {
        if (r.pendulum_ctr == 2) b += 0.020f;
        else if (r.pendulum_ctr == 1) b += 0.006f;
    }
    if (rhi & RF2_POLLINOUS_CORE) {
        if (r.pollinous_core_ctr == 3) b += 0.022f;
        else if (r.pollinous_core_ctr == 2) b += 0.007f;
    }
    if (rlo & RF_PEN_NIB) {
        if (r.pen_nib_ctr == 9) b += 0.025f;
        else if (r.pen_nib_ctr == 8) b += 0.008f;
    }
    if (rlo & RF_NUNCHAKU) {
        if (r.nunchaku_ctr == 9) b += 0.020f;
        else if (r.nunchaku_ctr == 8) b += 0.006f;
    }
    if (rlo & RF_TUNING_FORK) {
        if (r.tuning_fork_ctr == 9) b += 0.015f;
    }
    if (rhi & RF2_IRON_CLUB) {
        if (r.iron_club_ctr == 3) b += 0.015f;
    }
    if (rgm & RGF_GALACTIC_DUST) {
        if (r.galactic_dust_ctr == 9) b += 0.015f;
    }
    if (rhi & RF2_FAKE_HAPPY_FLOWER) {
        if (r.fake_happy_flower_ctr == 4) b += 0.015f;
    }
    if (r.joss_paper_ctr == 4) {
        b += 0.015f;
    }
    return b;
}

inline bool tf_orbs_equal(const PlayerState& a, const PlayerState& b) noexcept {
    if (a.orb_count != b.orb_count || a.orb_slot_count != b.orb_slot_count) return false;
    for (int i = 0; i < a.orb_count && i < MAX_ORBS; ++i) {
        if (a.orbs[i].type != b.orbs[i].type || a.orbs[i].charge != b.orbs[i].charge) return false;
    }
    return true;
}

// 100%-sound tri-state power monotonicity for Pareto dominance:
//   +1 = strictly monotone beneficial (higher is always >= as good)
//   -1 = strictly monotone harmful (lower is always >= as good)
//    0 = unknown / special / conditional -> REQUIRE EXACT EQUALITY (vb == va)!
// NEVER guess the sign of an unlisted STS2 power (e.g. SANDPIT_POWER, PLOW_POWER, TIME_WARP, etc.)!
inline int tf_player_power_sign(PowerId pid) noexcept {
    switch (pid) {
        case PowerId::STRENGTH_POWER:
        case PowerId::DEXTERITY_POWER:
        case PowerId::FOCUS_POWER:
        case PowerId::PLATING_POWER:
        case PowerId::BUFFER_POWER:
        case PowerId::ARTIFACT_POWER:
        case PowerId::THORNS_POWER:
        case PowerId::VIGOR_POWER:
        case PowerId::REGEN_POWER:
        case PowerId::BLUR_POWER:
        case PowerId::RITUAL_POWER:
        case PowerId::INTANGIBLE_POWER:
        case PowerId::BARRICADE_POWER:
        case PowerId::DEMON_FORM_POWER:
        case PowerId::ECHO_FORM_POWER:
        case PowerId::AFTERIMAGE_POWER:
        case PowerId::FEEL_NO_PAIN_POWER:
        case PowerId::DARK_EMBRACE_POWER:
        case PowerId::JUGGERNAUT_POWER:
        case PowerId::NOXIOUS_FUMES_POWER:
        case PowerId::ACCURACY_POWER:
        case PowerId::INFINITE_BLADES_POWER:
        case PowerId::WELL_LAID_PLANS_POWER:
        case PowerId::EXTRA_TURN_POWER:
            return +1;
        case PowerId::WEAK_POWER:
        case PowerId::FRAIL_POWER:
        case PowerId::VULNERABLE_POWER:
        case PowerId::NO_DRAW_POWER:
        case PowerId::NO_BLOCK_POWER:
        case PowerId::HEX_POWER:
        case PowerId::CONSTRICT_POWER:
        case PowerId::DOOM_POWER:
        case PowerId::POISON_POWER:
            return -1;
        default:
            return 0; // Conservative exact equality for all other 200+ STS2 powers!
    }
}

// Conservative player power dominance:
//   sign == +1: vb >= va (strict if vb > va)
//   sign == -1: vb <= va (strict if vb < va)
//   sign ==  0: MUST be exact equal (vb == va)
inline bool tf_player_powers_geq(const PowerMap& b, const PowerMap& a, bool& strict_better) noexcept {
    for (int i = 0; i < a.count; ++i) {
        const PowerId pid = a.slots[i].id;
        const int16_t va = a.slots[i].amount;
        if (pid == PowerId::NONE || va == 0) continue;
        const int16_t vb = b.get(pid);
        const int sg = tf_player_power_sign(pid);
        if (sg > 0) {
            if (vb < va) return false;
            if (vb > va) strict_better = true;
        } else if (sg < 0) {
            if (vb > va) return false;
            if (vb < va) strict_better = true;
        } else {
            if (vb != va) return false;
        }
    }
    for (int i = 0; i < b.count; ++i) {
        const PowerId pid = b.slots[i].id;
        const int16_t vb = b.slots[i].amount;
        if (pid == PowerId::NONE || vb == 0) continue;
        const int16_t va = a.get(pid);
        if (va != 0) continue; // Already checked above
        const int sg = tf_player_power_sign(pid);
        if (sg > 0) {
            if (vb < 0) return false;
            if (vb > 0) strict_better = true;
        } else if (sg < 0) {
            if (vb > 0) return false;
            if (vb < 0) strict_better = true;
        } else {
            return false; // B gained a new unwhitelisted power (e.g. Corruption/WraithForm/special) -> incomparable!
        }
    }
    return true;
}

// 100%-sound tri-state enemy power monotonicity (from PLAYER's perspective!):
//   +1 = strictly player-favorable (higher on enemy is better for player, e.g. Poison/Vuln/Weak/Sandpit countdown!)
//   -1 = strictly enemy-favorable (lower on enemy is better for player, e.g. Strength/Plating/Artifact/Ritual)
//    0 = unknown / special boss mechanic -> REQUIRE EXACT EQUALITY (vb == va)!
inline int tf_enemy_power_player_sign(PowerId pid) noexcept {
    switch (pid) {
        case PowerId::POISON_POWER:
        case PowerId::DOOM_POWER:
        case PowerId::VULNERABLE_POWER:
        case PowerId::WEAK_POWER:
        case PowerId::STRANGLE_POWER:
        case PowerId::SLOW_POWER:
        case PowerId::SANDPIT_POWER: // Higher Sandpit = MORE turns before The Insatiable devours player!
            return +1;
        case PowerId::STRENGTH_POWER:
        case PowerId::PLATING_POWER:
        case PowerId::ARTIFACT_POWER:
        case PowerId::THORNS_POWER:
        case PowerId::RITUAL_POWER:
        case PowerId::REGEN_POWER:
        case PowerId::BARRICADE_POWER:
        case PowerId::BLUR_POWER:
        case PowerId::INTANGIBLE_POWER:
            return -1;
        default:
            return 0; // Conservative exact equality for all other enemy powers!
    }
}

inline bool tf_enemies_dominate(const CombatState& b, const CombatState& a, bool& strict_better) noexcept {
    if (b.num_enemies > a.num_enemies) return false;
    const int ne = std::min<int>(a.num_enemies, MAX_ENEMIES);
    for (int i = 0; i < ne; ++i) {
        const EnemyState& ea = a.enemies[i];
        const EnemyState& eb = (i < b.num_enemies) ? b.enemies[i] : EnemyState{};
        if (!ea.alive && eb.alive) return false;
        if (ea.alive && !eb.alive) {
            strict_better = true;
            continue;
        }
        if (!ea.alive && !eb.alive) continue;
        if (eb.flags != ea.flags) return false;
        if (eb.hp > ea.hp) return false;
        if (eb.hp < ea.hp) strict_better = true;
        if (eb.block > ea.block) return false;
        if (eb.block < ea.block) strict_better = true;
        // Enemy powers: strict whitelist + exact equality on all unknown powers
        for (int pi = 0; pi < ea.powers.count; ++pi) {
            const PowerId pid = ea.powers.slots[pi].id;
            const int16_t va = ea.powers.slots[pi].amount;
            if (pid == PowerId::NONE || va == 0) continue;
            const int16_t vb = eb.powers.get(pid);
            const int sg = tf_enemy_power_player_sign(pid);
            if (sg > 0) {
                if (vb < va) return false;
                if (vb > va) strict_better = true;
            } else if (sg < 0) {
                if (vb > va) return false;
                if (vb < va) strict_better = true;
            } else {
                if (vb != va) return false;
            }
        }
        for (int pi = 0; pi < eb.powers.count; ++pi) {
            const PowerId pid = eb.powers.slots[pi].id;
            const int16_t vb = eb.powers.slots[pi].amount;
            if (pid == PowerId::NONE || vb == 0) continue;
            if (ea.powers.get(pid) != 0) continue;
            const int sg = tf_enemy_power_player_sign(pid);
            if (sg > 0) {
                if (vb < 0) return false;
                if (vb > 0) strict_better = true;
            } else if (sg < 0) {
                if (vb > 0) return false;
                if (vb < 0) strict_better = true;
            } else {
                return false;
            }
        }
    }
    return true;
}

inline int32_t tf_count_nonstatus_exhaust(const CardPile<MAX_PILE>& ex) noexcept {
    int32_t c = 0;
    for (int i = 0; i < ex.count; ++i) {
        const CardType ct = get_effective_card_type(ex.cards[i], get_card_meta(ex.cards[i].id));
        if (ct != CT_STATUS && ct != CT_CURSE) c++;
    }
    return c;
}

inline int32_t tf_count_retained_hand(const CardPile<MAX_HAND>& h) noexcept {
    int32_t c = 0;
    for (int i = 0; i < h.count; ++i) {
        if (h.cards[i].flags & CF_RETAIN) c++;
    }
    return c;
}

inline bool tf_relic_counters_equal(const PlayerState& b, const PlayerState& a) noexcept {
    if ((b.relic_mask & RF_PEN_NIB) && b.pen_nib_ctr != a.pen_nib_ctr) return false;
    if ((b.relic_mask & RF_NUNCHAKU) && b.nunchaku_ctr != a.nunchaku_ctr) return false;
    if ((b.relic_mask & RF_TUNING_FORK) && b.tuning_fork_ctr != a.tuning_fork_ctr) return false;
    if ((b.relic_mask2 & RF2_IRON_CLUB) && b.iron_club_ctr != a.iron_club_ctr) return false;
    if ((b.regent_relic_mask & RGF_GALACTIC_DUST) && b.galactic_dust_ctr != a.galactic_dust_ctr) return false;
    if ((b.relic_mask & RF_HAPPY_FLOWER) && b.happy_flower_ctr != a.happy_flower_ctr) return false;
    if ((b.relic_mask & RF_PENDULUM) && b.pendulum_ctr != a.pendulum_ctr) return false;
    if ((b.relic_mask2 & RF2_POLLINOUS_CORE) && b.pollinous_core_ctr != a.pollinous_core_ctr) return false;
    if (b.joss_paper_ctr != a.joss_paper_ctr) return false;
    return true;
}

inline uint8_t tf_primed_relic_mask(const PlayerState& p) noexcept {
    uint8_t m = 0;
    if ((p.relic_mask & RF_PEN_NIB) && p.pen_nib_ctr == 9) m |= (1u << 0);
    if ((p.relic_mask & RF_NUNCHAKU) && p.nunchaku_ctr == 9) m |= (1u << 1);
    if ((p.relic_mask & RF_TUNING_FORK) && p.tuning_fork_ctr == 9) m |= (1u << 2);
    if ((p.relic_mask2 & RF2_IRON_CLUB) && p.iron_club_ctr == 3) m |= (1u << 3);
    if ((p.regent_relic_mask & RGF_GALACTIC_DUST) && p.galactic_dust_ctr == 9) m |= (1u << 4);
    return m;
}

inline int32_t tf_count_upgraded_deck(const CombatState& s) noexcept {
    int32_t c = 0;
    auto acc = [&](const auto& pile) {
        for (int i = 0; i < pile.count; ++i) {
            if (pile.cards[i].flags & CF_UPGRADED) c++;
        }
    };
    acc(s.player.hand); acc(s.player.draw); acc(s.player.discard);
    return c;
}

inline int32_t tf_count_status_curse_deck(const CombatState& s) noexcept {
    int32_t c = 0;
    auto acc = [&](const auto& pile) {
        for (int i = 0; i < pile.count; ++i) {
            const CardType ct = get_effective_card_type(pile.cards[i], get_card_meta(pile.cards[i].id));
            if (ct == CT_STATUS || ct == CT_CURSE) c++;
        }
    };
    acc(s.player.hand); acc(s.player.draw); acc(s.player.discard);
    return c;
}

// Compute scaling / future-turn value score of an EOT state (for beam diversity ONLY, never for pruning!)
inline int32_t tf_eot_scale_score(const CombatState& eot, int32_t root_ehp) noexcept {
    const PlayerState& p = eot.player;
    int32_t sc = 0;
    sc += static_cast<int32_t>(p.powers.get(PowerId::STRENGTH_POWER)) * 12;
    sc += static_cast<int32_t>(p.powers.get(PowerId::DEXTERITY_POWER)) * 12;
    sc += static_cast<int32_t>(p.powers.get(PowerId::FOCUS_POWER)) * 14;
    sc += static_cast<int32_t>(p.powers.get(PowerId::PLATING_POWER)) * 6;
    sc += static_cast<int32_t>(p.powers.get(PowerId::ECHO_FORM_POWER)) * 35;
    sc += static_cast<int32_t>(p.powers.get(PowerId::BUFFER_POWER)) * 22;
    sc += static_cast<int32_t>(p.powers.get(PowerId::DEMON_FORM_POWER)) * 30;
    sc += static_cast<int32_t>(p.powers.get(PowerId::BARRICADE_POWER)) * 25;
    sc += static_cast<int32_t>(p.powers.get(PowerId::AFTERIMAGE_POWER)) * 20;
    sc += static_cast<int32_t>(p.powers.get(PowerId::NOXIOUS_FUMES_POWER)) * 18;
    sc += static_cast<int32_t>(p.powers.get(PowerId::FEEL_NO_PAIN_POWER)) * 18;
    sc += static_cast<int32_t>(p.powers.get(PowerId::DARK_EMBRACE_POWER)) * 18;
    sc += static_cast<int32_t>(p.powers.get(PowerId::JUGGERNAUT_POWER)) * 16;
    sc += static_cast<int32_t>(p.powers.get(PowerId::BLACK_HOLE_POWER)) * 20;
    sc += static_cast<int32_t>(p.powers.get(PowerId::EXTRA_TURN_POWER)) * 80;
    sc += static_cast<int32_t>(p.powers.count) * 4;
    sc += static_cast<int32_t>(p.stars) * 6;
    sc += static_cast<int32_t>(p.energy) * 10;
    sc += static_cast<int32_t>(p.hand.count) * 8; // Pocketwatch / next-turn draw
    sc += static_cast<int32_t>(p.block) * 2;      // Retained block only (Barricade/Blur/Calipers)
    sc += static_cast<int32_t>(std::min<uint16_t>(200, p.forge_total_combat)) * 2;
    sc += (p.osty_alive ? static_cast<int32_t>(p.osty_hp) * 3 : 0);
    sc += static_cast<int32_t>(p.wuppy_hp) * 3;
    if (p.character == CHAR_DEFECT) {
        const int32_t foc = static_cast<int32_t>(p.powers.get(PowerId::FOCUS_POWER));
        sc += static_cast<int32_t>(p.orb_slot_count) * 6;
        for (int oi = 0; oi < p.orb_count && oi < MAX_ORBS; ++oi) {
            const OrbSlot& o = p.orbs[oi];
            if (o.type == ORB_FROST) sc += std::max<int32_t>(0, 2 + foc) * 3;
            else if (o.type == ORB_LIGHTNING) sc += std::max<int32_t>(0, 3 + foc) * 3;
            else if (o.type == ORB_DARK) sc += std::max<int32_t>(0, static_cast<int32_t>(o.charge)) * 3;
            else if (o.type == ORB_PLASMA) sc += 18;
            else if (o.type == ORB_GLASS) sc += std::max<int32_t>(0, static_cast<int32_t>(o.charge) + foc) * 3;
        }
    }
    // Enemy debuffs (Poison, Doom, Weak, Vuln, -Strength)
    for (int i = 0; i < eot.num_enemies && i < MAX_ENEMIES; ++i) {
        if (!eot.enemies[i].alive) continue;
        const auto& ep = eot.enemies[i].powers;
        sc += std::max<int32_t>(0, static_cast<int32_t>(ep.get(PowerId::POISON_POWER))) * 5;
        sc += std::max<int32_t>(0, static_cast<int32_t>(ep.get(PowerId::DOOM_POWER))) * 4;
        sc += std::min<int32_t>(4, static_cast<int32_t>(ep.get(PowerId::VULNERABLE_POWER))) * 6;
        sc += std::min<int32_t>(4, static_cast<int32_t>(ep.get(PowerId::WEAK_POWER))) * 6;
        const int16_t estr = ep.get(PowerId::STRENGTH_POWER);
        if (estr < 0) sc += std::min<int32_t>(10, static_cast<int32_t>(-estr)) * 5;
    }
    (void)root_ehp;
    return sc;
}

struct TfEotSummary {
    int32_t node_idx       = -1;
    CombatState eot;
    uint8_t won            = 0;
    uint8_t dead           = 0;
    uint8_t et_det         = 0;
    uint8_t dominated      = 0;
    int32_t hp_eot         = 0;
    int32_t osty_hp_eot    = 0;
    uint8_t osty_alive     = 0;
    int32_t wuppy_hp_eot   = 0;
    int32_t buf_eot        = 0;
    int32_t blk_ret        = 0;
    int32_t stars_eot      = 0;
    int32_t energy_next    = 0;
    int32_t next_hand_cnt  = 0;
    int32_t ehp_eot        = 0;
    int32_t alive_cnt_eot  = 0;
    int32_t dmg_dealt      = 0;
    int32_t scale_score    = 0;
    int32_t meta_misc_sum  = 0;
    int32_t nonstatus_exh  = 0;
    int32_t retained_cnt   = 0;
    int32_t upg_deck_cnt   = 0;
    int32_t status_cnt     = 0;
    uint8_t cards_gen_cbt  = 0;
    uint8_t primed_mask    = 0;
    uint8_t potions_used   = 0;
    uint8_t lizard_used    = 0;
    uint16_t times_damaged = 0;
    uint16_t forge_total   = 0;
    uint8_t ethereal_play  = 0;
    uint8_t arrow_avail    = 0;
    uint8_t melody_sum     = 0;
    uint8_t depth          = 0;
    int32_t dom_by         = -1;
};

// Exact, 100%-sound conservative Pareto dominance check: returns true ONLY if B strictly dominates A.
inline bool tf_eot_dominates(const TfEotSummary& b, const TfEotSummary& a) noexcept {
    if (!b.et_det || !a.et_det) return false;
    if (a.won && !b.won) return false;
    if (b.won && !a.won) {
        return (b.hp_eot >= a.hp_eot && b.potions_used <= a.potions_used && b.lizard_used <= a.lizard_used &&
                b.meta_misc_sum >= a.meta_misc_sum);
    }
    if (a.dead && !b.dead) return true;
    if (b.dead) return false;

    bool strict = false;
    if (b.potions_used > a.potions_used) return false;
    if (b.potions_used < a.potions_used) strict = true;
    if (b.lizard_used > a.lizard_used) return false;
    if (b.lizard_used < a.lizard_used) strict = true;
    if (b.hp_eot < a.hp_eot) return false;
    if (b.hp_eot > a.hp_eot) strict = true;
    if (b.osty_alive < a.osty_alive || b.osty_hp_eot < a.osty_hp_eot) return false;
    if (b.osty_hp_eot > a.osty_hp_eot) strict = true;
    if (b.wuppy_hp_eot < a.wuppy_hp_eot) return false;
    if (b.wuppy_hp_eot > a.wuppy_hp_eot) strict = true;
    if (b.buf_eot < a.buf_eot) return false;
    if (b.buf_eot > a.buf_eot) strict = true;
    if (b.blk_ret < a.blk_ret) return false;
    if (b.blk_ret > a.blk_ret) strict = true;
    if (b.stars_eot < a.stars_eot) return false;
    if (b.stars_eot > a.stars_eot) strict = true;
    if (b.energy_next < a.energy_next) return false;
    if (b.energy_next > a.energy_next) strict = true;
    if (b.next_hand_cnt < a.next_hand_cnt) return false;
    if (b.next_hand_cnt > a.next_hand_cnt) strict = true;
    if (b.ehp_eot > a.ehp_eot || b.alive_cnt_eot > a.alive_cnt_eot) return false;
    if (b.ehp_eot < a.ehp_eot || b.alive_cnt_eot < a.alive_cnt_eot) strict = true;
    if (b.times_damaged > a.times_damaged) return false;
    if (b.times_damaged < a.times_damaged) strict = true;
    if (b.forge_total < a.forge_total) return false;
    if (b.forge_total > a.forge_total) strict = true;
    if (b.meta_misc_sum < a.meta_misc_sum) return false;
    if (b.meta_misc_sum > a.meta_misc_sum) strict = true;
    if (b.ethereal_play < a.ethereal_play) return false;
    if (b.ethereal_play > a.ethereal_play) strict = true;
    if (b.arrow_avail < a.arrow_avail) return false;
    if (b.arrow_avail > a.arrow_avail) strict = true;
    if (b.melody_sum < a.melody_sum) return false;
    if (b.nonstatus_exh != a.nonstatus_exh) return false;
    if (b.retained_cnt != a.retained_cnt) return false;
    if (b.upg_deck_cnt < a.upg_deck_cnt) return false;
    if (b.upg_deck_cnt > a.upg_deck_cnt) strict = true;
    if (b.status_cnt > a.status_cnt) return false;
    if (b.status_cnt < a.status_cnt) strict = true;
    if (b.cards_gen_cbt != a.cards_gen_cbt) return false;
    if ((b.primed_mask & a.primed_mask) != a.primed_mask) return false;
    if (b.primed_mask != a.primed_mask) strict = true;
    if (!tf_relic_counters_equal(b.eot.player, a.eot.player)) return false;
    if (!tf_orbs_equal(b.eot.player, a.eot.player)) return false;
    if (!tf_player_powers_geq(b.eot.player.powers, a.eot.player.powers, strict)) return false;
    if (!tf_enemies_dominate(b.eot, a.eot, strict)) return false;

    // Zero-false-positive invariant: NEVER prune unless strictly better on a real verified state dimension!
    return strict;
}


inline bool tf_has_playable_alchemize(const RunState& r) noexcept {
    if (tf_is_final_boss(r)) return false;
    const PlayerState& p = r.combat.player;
    if (p.relic_mask2 & RF2_SOZU) return false;
    if (p.potions_held_count >= p.potion_slots) return false;
    for (int i = 0; i < p.hand.count; ++i) {
        if (p.hand.cards[i].id == CardId::ALCHEMIZE && can_play_card_untargeted(r.combat, i)) {
            return true;
        }
    }
    return false;
}

inline bool tf_has_meta_card_in_deck_piles(const CombatState& cs) noexcept {
    auto check_pile = [](const CardPile<MAX_PILE>& pile) -> bool {
        for (int i = 0; i < pile.count; ++i) {
            const CardId id = pile.cards[i].id;
            if (id == CardId::FEED || id == CardId::THE_HUNT || id == CardId::HAND_OF_GREED ||
                id == CardId::FORBIDDEN_GRIMOIRE || id == CardId::ALCHEMIZE) {
                return true;
            }
        }
        return false;
    };
    return check_pile(cs.player.draw) || check_pile(cs.player.discard);
}


} // namespace sts2::search
