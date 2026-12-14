#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
#include "sts2/search/determinize.hpp"
#include "sts2/search/lethal_solver.hpp"

namespace sts2::search {

// ============================================================================
// Pure-C++20 Whole-Turn Pareto Frontier Solver + Single-Batch Critic Engine
//   - Replaces expensive sequential PIMC-MCTS (8x16 = ~350-500 NN evals/turn)
//     with exact bounded Level-Beam Zobrist BFS + Exact Post-EOT Safe Pareto
//     Pruning + 1 Batched CRN Critic Evaluation (~20-32 NN evals/turn) +
//     Hash-Validated Multi-Step TurnPlanCache (0 NN evals on remaining turn steps).
//   - Strict No-S/L: BFS & Pareto run strictly on sanitized state; leaf Critic
//     evaluation runs strictly on independent CRN determinized worlds.
// ============================================================================

static constexpr int TF_MAX_SEQ    = 12;
static constexpr int TF_MAX_CANDS  = 16;
static constexpr int TF_MAX_WORLDS = 8;

struct TurnFrontierConfig {
    int32_t enabled             = 0;      // 1 = use Turn-Frontier instead of MCTS
    int32_t max_bfs_nodes       = 512;    // Bounded Zobrist-deduplicated deterministic nodes per turn
    int32_t level_beam          = 32;     // Max deterministic states expanded per depth level
    int32_t max_depth           = 8;      // Max deterministic card plays per turn
    int32_t max_prefix_depth    = 1;      // Max deterministic prefix depth before a draw/RNG/choice card
    int32_t max_cands           = 12;     // Max frontier candidates evaluated by Critic in 1 batch (<= TF_MAX_CANDS)
    int32_t n_worlds            = 4;      // CRN determinized worlds per frontier leaf (<= TF_MAX_WORLDS)
    int32_t include_nd_prefixes = 1;      // 1 = include draw/RNG/choice cards as prefix frontier leaves
    int32_t include_potions     = 1;      // 1 = include usable potions at root as prefix frontier leaves
    int32_t eval_choices        = 1;      // 1 = evaluate multi-option CHOICE_* screens with 1-batch Critic
    int32_t lethal_shortcircuit = 1;      // 1 = immediately execute exact zero-potion lethal (0 NN calls)
    int32_t use_plan_cache      = 1;      // 1 = cache winning deterministic sequence on pure-det / lethal turns
    float   gamma_turn          = 0.9995f;// Discount on EOT leaves (next turn) vs mid-turn leaves (1.0)
    float   combat_exit_bonus   = 0.0f;   // Match MCTS L4_hptb008 (0.0 avoids artificial premature-exit bias)
    float   hp_tb_band          = 0.008f; // L4_hptb008 primary V_win tie-break band
    float   hp_tb_margin        = 0.010f; // L4_hptb008 minimum aux_hp gain to flip tie
    float   hp_tb_min_v         = 0.75f;  // L4_hptb008 minimum V_win to enable HP tie-break
    float   relic_scale         = 0.0f;   // Optional post-combat carry-over relic setup bonus scale
    float   prior_bonus         = 0.008f; // Anti-Goodhart KL prior margin scale (matching MCTS select_mode=5!)
    float   p_thresh            = 0.0f;   // Pareto-aware selective gate (0.0=always; e.g. 0.85 skips confident undominated non-boss turns!)
    int32_t always_search_rk    = 2;      // Room kind threshold always searched (2=Boss, 1=Elite+Boss, 0=All)
    int32_t frontier_mode       = 0;      // 0=mixed EOT+prefix, 1=same-horizon (pure-det EOT + mixed 1-ply), 2=pure 1-ply+lethal, 3=no-pareto diag
};

// Per-env validated multi-step deterministic plan cache (executes remaining turn with 0 NN calls)
struct TurnPlanCacheV3 {
    uint8_t  valid     = 0;
    uint8_t  act       = 0;
    uint8_t  floor     = 0;
    uint8_t  round_num = 0;
    uint8_t  turn_num  = 0;
    uint8_t  len       = 0;
    uint8_t  cursor    = 0;
    uint8_t  _pad      = 0;
    int32_t  env_acts[TF_MAX_SEQ]   = {};
    uint64_t exp_hashes[TF_MAX_SEQ] = {};

    inline void clear() noexcept {
        valid = 0;
        len = 0;
        cursor = 0;
    }
};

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

inline bool tf_try_pop_cache(
    TurnPlanCacheV3& cache,
    const RunState& r,
    const uint8_t* mask64,
    const int32_t* env_acts64,
    int32_t& out_cand) noexcept
{
    if (!cache.valid || cache.cursor >= cache.len) {
        cache.clear();
        return false;
    }
    if (r.done || r.phase != PHASE_COMBAT || r.combat.done || r.combat.choice.mode != CHOICE_NONE) {
        cache.clear();
        return false;
    }
    if (r.act != cache.act || r.floor != cache.floor ||
        r.combat.round_num != cache.round_num || r.combat.player.turn_num != cache.turn_num) {
        cache.clear();
        return false;
    }
    const uint64_t cur_h = tf_public_combat_hash(r.combat);
    if (cur_h != cache.exp_hashes[cache.cursor]) {
        cache.clear();
        return false;
    }
    const int32_t act = cache.env_acts[cache.cursor];
    const int c = tf_find_cand(mask64, env_acts64, act);
    if (c < 0) {
        cache.clear();
        return false;
    }
    out_cand = c;
    cache.cursor++;
    if (cache.cursor >= cache.len) cache.valid = 0;
    return true;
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

struct TurnFrontierCandV3 {
    uint8_t seq_len        = 0;
    uint8_t is_eot         = 0; // 1 = deterministic full-turn ending with END_TURN (0)
    uint8_t is_lethal      = 0; // 1 = immediate combat win (won == 1)
    uint8_t is_prefix_nd   = 0; // 1 = stops at draw/RNG/choice/potion card
    uint8_t is_potion      = 0; // 1 = uses a potion (NEVER flipped to by HP tie-break!)
    uint8_t first_cand_idx = 0;
    uint8_t is_dom_anchor  = 0; // 1 = undominated Pareto dominator inheriting a pruned greedy_cand's prior!
    uint8_t _pad           = 0;
    int32_t seq_acts[TF_MAX_SEQ] = {};
    float   root_logp      = 0.0f;
    int32_t tie_hp         = 0;
    int32_t tie_dmg        = 0;
    // Per-world Critic outputs for exact CRN paired consensus + aggregated sums
    float   v_w[TF_MAX_WORLDS]  = {};
    float   hp_w[TF_MAX_WORLDS] = {};
    uint8_t w_ok[TF_MAX_WORLDS] = {};
    float   v_sum          = 0.0f;
    float   hp_sum         = 0.0f;
    int32_t eval_cnt       = 0;
};

struct TurnFrontierSlotV3 {
    int32_t env_idx        = -1;
    int32_t greedy_cand    = 0;
    int32_t immediate_cand = -1; // >=0 if solved immediately without NN (cache hit or exact zero-potion lethal!)
    uint8_t eligible       = 0;
    uint8_t is_final_boss  = 0;
    uint8_t num_cands      = 0;
    uint8_t n_worlds       = 0;
    uint8_t solved_lethal  = 0;
    uint8_t solved_choice  = 0;
    uint8_t safe_to_cache  = 0;  // 1 ONLY when pure deterministic turn (no prefixes) and not BFS-truncated!
    uint8_t _pad           = 0;
    // Full sequence of immediate lethal (so caller can populate TurnPlanCache too!)
    uint8_t imm_seq_len    = 0;
    int32_t imm_seq_acts[TF_MAX_SEQ] = {};
    uint64_t imm_exp_hashes[TF_MAX_SEQ] = {};

    TurnFrontierCandV3 cands[TF_MAX_CANDS];
    RunState leaf_states[TF_MAX_CANDS * TF_MAX_WORLDS];
    uint8_t  leaf_needs_nn[TF_MAX_CANDS * TF_MAX_WORLDS];
    uint8_t  leaf_combat_end[TF_MAX_CANDS * TF_MAX_WORLDS];
    float    leaf_step_rew[TF_MAX_CANDS * TF_MAX_WORLDS];
    float    leaf_gamma[TF_MAX_CANDS * TF_MAX_WORLDS];
    float    leaf_hp_gamma[TF_MAX_CANDS * TF_MAX_WORLDS];
    float    leaf_relic_bonus[TF_MAX_CANDS * TF_MAX_WORLDS];
};

// Score a lethal CombatState with exact meta-preserving priority (matching LethalScoreV3)
inline LethalScoreV3 tf_score_lethal(
    const CombatState& root,
    const CombatState& nxt,
    int32_t root_goopy,
    int32_t root_showoff,
    int32_t depth,
    int32_t self_dmg_cnt) noexcept
{
    LethalScoreV3 sc{};
    const int32_t final_hp = static_cast<int32_t>(nxt.player.hp);
    const int32_t max_hp_gain = std::max<int32_t>(0, static_cast<int32_t>(nxt.player.max_hp) - static_cast<int32_t>(root.player.max_hp));
    const int32_t the_hunt_gain = std::max<int32_t>(0, static_cast<int32_t>(nxt.player.powers.get(PowerId::THE_HUNT_POWER)) - static_cast<int32_t>(root.player.powers.get(PowerId::THE_HUNT_POWER)));
    const int32_t showoff_gain = std::max<int32_t>(0, sum_showoff_misc(nxt) - root_showoff);
    const int32_t roy_gain = std::max<int32_t>(0, static_cast<int32_t>(nxt.player.powers.get(PowerId::ROYALTIES_POWER)) - static_cast<int32_t>(root.player.powers.get(PowerId::ROYALTIES_POWER)));
    const int32_t hog_gain = std::max<int32_t>(0, static_cast<int32_t>(nxt.hand_of_greed_gold) - static_cast<int32_t>(root.hand_of_greed_gold));
    const int32_t gold_gain = hog_gain + roy_gain;
    const int32_t goopy_gain = std::max<int32_t>(0, sum_goopy_amt(nxt) - root_goopy);
    const int32_t grimoire_gain = std::max<int32_t>(0, static_cast<int32_t>(nxt.player.powers.get(PowerId::FORBIDDEN_GRIMOIRE_POWER)) - static_cast<int32_t>(root.player.powers.get(PowerId::FORBIDDEN_GRIMOIRE_POWER)));

    sc.final_hp = final_hp;
    sc.max_hp_gain = max_hp_gain;
    sc.the_hunt_gain = the_hunt_gain;
    sc.showoff_gain = showoff_gain;
    sc.gold_gain = gold_gain;
    sc.goopy_gain = goopy_gain;
    sc.grimoire_gain = grimoire_gain;
    sc.neg_self_dmg = -self_dmg_cnt;
    sc.neg_depth = -depth;
    sc.value = final_hp + 3 * max_hp_gain + 15 * the_hunt_gain + 5 * showoff_gain + (gold_gain / 2) + 4 * goopy_gain + 12 * grimoire_gain;
    return sc;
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

// ============================================================================
// Phase 1: Build Whole-Turn Pareto Frontier + CRN World Leaf States for 1 Env
// ============================================================================
inline void build_turn_frontier_for_env(
    const RunState& r,
    const uint8_t* mask64,
    const int32_t* env_acts64,
    const float* root_logits64, // Optional (may be nullptr)
    int32_t greedy_cand,
    const TurnFrontierConfig& cfg,
    uint64_t step_seed,
    int32_t env_idx,
    TurnFrontierSlotV3& slot) noexcept
{
    slot.env_idx = env_idx;
    slot.greedy_cand = greedy_cand;
    slot.immediate_cand = -1;
    slot.eligible = 0;
    slot.is_final_boss = tf_is_final_boss(r) ? 1 : 0;
    slot.num_cands = 0;
    slot.n_worlds = static_cast<uint8_t>(std::clamp<int32_t>(cfg.n_worlds, 1, TF_MAX_WORLDS));
    slot.solved_lethal = 0;
    slot.solved_choice = 0;
    slot.safe_to_cache = 0;
    slot.imm_seq_len = 0;

    if (r.done || r.phase != PHASE_COMBAT || r.combat.done) return;

    // Count legal candidates
    int num_legal = 0;
    int only_legal = -1;
    for (int c = 0; c < OBS_MAX_CANDS; ++c) {
        if (mask64[c]) {
            num_legal++;
            only_legal = c;
        }
    }
    if (num_legal <= 1) {
        slot.immediate_cand = (only_legal >= 0) ? only_legal : greedy_cand;
        return;
    }

    // Compute normalized log-probs at root (for tie-breaking / prioritizing prefix leaves)
    float logp64[OBS_MAX_CANDS] = {};
    if (root_logits64) {
        float max_l = -1e30f;
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (mask64[c] && root_logits64[c] > max_l) max_l = root_logits64[c];
        }
        float sum_e = 0.0f;
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (mask64[c]) sum_e += std::exp(std::max<float>(-30.0f, root_logits64[c] - max_l));
        }
        const float log_z = max_l + std::log(std::max<float>(1e-12f, sum_e));
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            logp64[c] = mask64[c] ? (root_logits64[c] - log_z) : -30.0f;
        }
    }

    const int K_cap = std::clamp<int>(cfg.max_cands, 2, TF_MAX_CANDS);
    const int W = static_cast<int>(slot.n_worlds);

    // ------------------------------------------------------------------------
    // Special Case: Mid-turn CHOICE_* screen (Headbutt / Well-Laid Plans / Seek / Discard / Armaments)
    //   Evaluate all distinct legal choice actions directly in 1 batch!
    // ------------------------------------------------------------------------
    if (r.combat.choice.mode != CHOICE_NONE) {
        if (!cfg.eval_choices) return;
        // Respect selective confidence gate on CHOICE_* screens too!
        if (cfg.p_thresh > 0.0f && static_cast<int32_t>(room_kind_of(r)) < cfg.always_search_rk) {
            if (std::exp(logp64[greedy_cand]) >= cfg.p_thresh) return;
        }
        // Collect top K_cap deduplicated choice actions (always including greedy_cand)
        int c_list[OBS_MAX_CANDS];
        int c_cnt = 0;
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (!mask64[c]) continue;
            c_list[c_cnt++] = c;
        }
        std::sort(c_list, c_list + c_cnt, [&](int a, int b) {
            if (a == greedy_cand) return true;
            if (b == greedy_cand) return false;
            return logp64[a] > logp64[b];
        });
        const int take = std::min<int>(c_cnt, K_cap);
        if (take < 2) return;

        // Pre-clone W CRN determinized worlds
        RunState w_roots[TF_MAX_WORLDS];
        for (int w = 0; w < W; ++w) {
            const uint64_t ws = smix64(step_seed ^ (static_cast<uint64_t>(env_idx) * 0x9E3779B97F4A7C15ULL)
                                                 ^ (static_cast<uint64_t>(w + 1) * 0xBF58476D1CE4E5B9ULL));
            run_clone_determinized_strict_v3(r, w_roots[w], ws);
        }

        slot.num_cands = static_cast<uint8_t>(take);
        slot.solved_choice = 1;
        slot.eligible = 1;
        for (int ci = 0; ci < take; ++ci) {
            const int c_idx = c_list[ci];
            const int32_t ea = env_acts64[c_idx];
            TurnFrontierCandV3& tc = slot.cands[ci];
            tc = TurnFrontierCandV3{};
            tc.seq_len = 1;
            tc.seq_acts[0] = ea;
            tc.first_cand_idx = static_cast<uint8_t>(c_idx);
            tc.is_prefix_nd = 1;
            tc.root_logp = logp64[c_idx];

            for (int w = 0; w < W; ++w) {
                const int cw = ci * W + w;
                RunState st = w_roots[w];
                const StepResult sres = run_step_ext(st, ea);
                slot.leaf_states[cw] = st;
                slot.leaf_step_rew[cw] = sres.rew_win;
                slot.leaf_combat_end[cw] = (st.done || st.phase != PHASE_COMBAT) ? 1 : 0;
                slot.leaf_needs_nn[cw] = st.done ? 0 : 1;
                slot.leaf_gamma[cw] = 1.0f;
                slot.leaf_hp_gamma[cw] = 1.0f;
                slot.leaf_relic_bonus[cw] = (slot.leaf_combat_end[cw] && !st.done) ? tf_relic_setup_bonus_hp(st) : 0.0f;
                if (st.done) {
                    const float tv = st.won ? 1.0f : 0.0f;
                    const float thp = state_hp_frac(st);
                    tc.v_w[w] = tv;
                    tc.hp_w[w] = thp;
                    tc.w_ok[w] = 1;
                    tc.v_sum += tv;
                    tc.hp_sum += thp;
                    tc.eval_cnt++;
                }
            }
        }
        return;
    }

    // ------------------------------------------------------------------------
    // Main Case: Normal Combat Turn (choice.mode == CHOICE_NONE)
    //   1. Level-Beam Zobrist BFS over deterministic card plays
    //   2. Collect Exact Zero-Potion Lethal + Non-Det / Potion Prefix Leaves
    //   3. Exact Post-EOT Safe Pareto Dominance Filtering
    //   4. Select Top K Diverse Frontier Candidates + Replay on W CRN Worlds
    // ------------------------------------------------------------------------
    CombatState root_det = r.combat;
    sanitize_combat_for_strict_det(root_det);
    const int alive_root = count_targetable_alive_enemies(root_det);
    if (alive_root <= 0) return;

    const int32_t root_ehp = sum_alive_enemy_hp(root_det);
    const int32_t root_goopy = sum_goopy_amt(root_det);
    const int32_t root_showoff = sum_showoff_misc(root_det);
    const int end_turn_cand = tf_find_cand(mask64, env_acts64, 0);

    struct BfsNode {
        CombatState cs;
        int16_t parent;
        int32_t via_act;
        uint8_t first_cand;
        uint8_t depth;
        uint8_t self_dmg_cnt;
        uint8_t is_greedy_path;
        int32_t prio_score;
    };

    struct PrefixLeaf {
        int16_t parent_node;
        int32_t via_act;
        uint8_t first_cand;
        uint8_t is_potion;
        uint8_t depth;
        float   score;
    };

    const int max_nodes = std::clamp<int>(cfg.max_bfs_nodes, 32, 512);
    const int lvl_beam  = std::clamp<int>(cfg.level_beam, 12, 128);
    const int max_depth = std::clamp<int>(cfg.max_depth, 1, TF_MAX_SEQ - 1);

    thread_local std::vector<BfsNode> nodes;
    thread_local std::vector<int32_t> cur_level;
    thread_local std::vector<int32_t> next_level;
    thread_local std::vector<PrefixLeaf> prefixes;
    thread_local std::vector<TfEotSummary> eots;
    nodes.clear();
    cur_level.clear();
    next_level.clear();
    prefixes.clear();
    eots.clear();
    nodes.reserve(static_cast<size_t>(max_nodes));

    // Open-addressing Zobrist visited set (1024 slots)
    static constexpr int VIS_CAP = 1024;
    static constexpr int VIS_MASK = VIS_CAP - 1;
    uint64_t vis_keys[VIS_CAP];
    std::memset(vis_keys, 0, sizeof(vis_keys));
    auto vis_add = [&](uint64_t k) noexcept -> bool {
        if (k == 0) k = 1;
        uint32_t idx = static_cast<uint32_t>(k) & VIS_MASK;
        for (uint32_t p = 0; p < 32; ++p) {
            uint32_t sl = (idx + p) & VIS_MASK;
            if (vis_keys[sl] == 0) { vis_keys[sl] = k; return true; }
            if (vis_keys[sl] == k) return false;
        }
        return false;
    };

    // Push root node 0
    {
        BfsNode rn{};
        rn.cs = root_det;
        rn.parent = -1;
        rn.via_act = 0;
        rn.first_cand = static_cast<uint8_t>((end_turn_cand >= 0) ? end_turn_cand : greedy_cand);
        rn.depth = 0;
        rn.self_dmg_cnt = 0;
        rn.is_greedy_path = (greedy_cand == end_turn_cand) ? 1 : 0;
        rn.prio_score = 0;
        nodes.push_back(rn);
        cur_level.push_back(0);
        vis_add(hash_lethal_state(root_det));
    }

    // Track best exact zero-potion lethal
    bool found_lethal = false;
    LethalScoreV3 best_lethal_sc{};
    int32_t best_lethal_seq[TF_MAX_SEQ] = {};
    int32_t best_lethal_len = 0;
    uint8_t best_lethal_fc = 0;

    auto reconstruct_seq = [&](int16_t node_i, int32_t* out_seq) noexcept -> int32_t {
        int32_t rev[TF_MAX_SEQ];
        int32_t n = 0;
        int16_t cur = node_i;
        while (cur > 0 && n < TF_MAX_SEQ) {
            rev[n++] = nodes[cur].via_act;
            cur = nodes[cur].parent;
        }
        for (int32_t i = 0; i < n; ++i) out_seq[i] = rev[n - 1 - i];
        return n;
    };

    // Root usable potions & any other non-card combat actions (slots 0..2: 61..78, slots 3..4: 100..111, slots 5..9: 420..449!)
    auto tf_is_potion_act = [](int32_t ea) noexcept -> bool {
        return (ea >= 61 && ea <= 78) || (ea >= 100 && ea <= 111) || (ea >= 420 && ea <= 449);
    };
    if (cfg.include_potions) {
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (!mask64[c]) continue;
            const int32_t ea = env_acts64[c];
            if (ea != 0 && !(ea >= 1 && ea <= 60)) {
                PrefixLeaf pl{};
                pl.parent_node = 0;
                pl.via_act = ea;
                pl.first_cand = static_cast<uint8_t>(c);
                pl.is_potion = tf_is_potion_act(ea) ? 1 : 0;
                pl.depth = 1;
                pl.score = logp64[c] + ((c == greedy_cand) ? 10.0f : 0.0f);
                prefixes.push_back(pl);
            }
        }
    }

    // Group duplicate canonical hand cards at root: sum probabilities across identical copies
    // AND make sure greedy_cand is the representative slot when present!
    float eff_logp64[OBS_MAX_CANDS];
    std::memcpy(eff_logp64, logp64, sizeof(eff_logp64));
    uint8_t root_skip_hand[MAX_HAND] = {};
    {
        const auto& rh = root_det.player.hand;
        for (int h = 0; h < rh.count; ++h) {
            if (root_skip_hand[h] || !can_play_card_untargeted(root_det, h)) continue;
            const TargetType tt = get_combat_card_target(root_det, rh.cards[h], get_card_meta(rh.cards[h].id));
            const int t_end = (tt == TT_ANY_ENEMY) ? std::min<int>(root_det.num_enemies, MAX_ENEMIES) : 1;
            int rep_h = h;
            for (int j = h + 1; j < rh.count; ++j) {
                if (!can_play_card_untargeted(root_det, j)) continue;
                if (card_canonical_eq(rh.cards[h], rh.cards[j])) {
                    // If greedy_cand targets slot j, promote j to representative!
                    for (int t = 0; t < t_end; ++t) {
                        if (tf_find_cand(mask64, env_acts64, 1 + j * 6 + t) == greedy_cand) {
                            rep_h = j;
                        }
                    }
                }
            }
            // Mark all other copies of this card as skipped, summing probs into rep_h's candidates
            for (int t = 0; t < t_end; ++t) {
                const int c_rep = tf_find_cand(mask64, env_acts64, 1 + rep_h * 6 + t);
                if (c_rep < 0) continue;
                float p_sum = 0.0f;
                for (int j = h; j < rh.count; ++j) {
                    if (j != h && !card_canonical_eq(rh.cards[h], rh.cards[j])) continue;
                    const int cj = tf_find_cand(mask64, env_acts64, 1 + j * 6 + t);
                    if (cj >= 0) p_sum += std::exp(logp64[cj]);
                }
                eff_logp64[c_rep] = std::log(std::max<float>(1e-12f, p_sum));
            }
            for (int j = h; j < rh.count; ++j) {
                if (j != rep_h && card_canonical_eq(rh.cards[h], rh.cards[j])) {
                    root_skip_hand[j] = 1;
                }
            }
        }
    }

    // Level-Beam Zobrist BFS (expanding is_greedy_path FIRST at every depth so commutative sets preserve greedy_cand!)
    const int32_t greedy_ea = (greedy_cand >= 0 && greedy_cand < OBS_MAX_CANDS && mask64[greedy_cand]) ? env_acts64[greedy_cand] : -1;
    const int greedy_h0 = (greedy_ea >= 1 && greedy_ea <= 60) ? ((greedy_ea - 1) / 6) : -1;
    const int greedy_t0 = (greedy_ea >= 1 && greedy_ea <= 60) ? ((greedy_ea - 1) % 6) : -1;

    bool bfs_truncated = false;
    for (int d = 0; d < max_depth && !cur_level.empty() && static_cast<int>(nodes.size()) < max_nodes; ++d) {
        // Always expand greedy-rooted states BEFORE non-greedy states at every depth!
        if (d > 0 && cur_level.size() > 1) {
            std::stable_sort(cur_level.begin(), cur_level.end(), [&](int32_t a, int32_t b) {
                return nodes[a].is_greedy_path > nodes[b].is_greedy_path;
            });
        }
        next_level.clear();
        for (int32_t ui : cur_level) {
            if (static_cast<int>(nodes.size()) >= max_nodes) { bfs_truncated = true; break; }
            const CombatState cs = nodes[ui].cs; // Copy before `nodes` may reallocate
            const int alive_u = count_targetable_alive_enemies(cs);
            const uint8_t u_fc = nodes[ui].first_cand;
            const uint8_t u_sd = nodes[ui].self_dmg_cnt;
            const uint8_t u_gp = nodes[ui].is_greedy_path;

            // Collect canonical deduplicated playable hand slots ordered by priority (greedy_h0 FIRST at d==0!)
            struct HandOpt { int h; int prio; };
            HandOpt hopts[MAX_HAND];
            int nh = 0;
            for (int h = 0; h < cs.player.hand.count; ++h) {
                if (!can_play_card_untargeted(cs, h)) continue;
                if (d == 0) {
                    if (root_skip_hand[h]) continue;
                } else {
                    bool dup = false;
                    for (int j = 0; j < h; ++j) {
                        if (card_canonical_eq(cs.player.hand.cards[j], cs.player.hand.cards[h])) { dup = true; break; }
                    }
                    if (dup) continue;
                }
                int pr = lethal_move_priority(cs, h);
                if (d == 0 && h == greedy_h0) pr += 10000;
                hopts[nh++] = {h, pr};
            }
            std::sort(hopts, hopts + nh, [](const HandOpt& a, const HandOpt& b) { return a.prio > b.prio; });

            for (int hi = 0; hi < nh && static_cast<int>(nodes.size()) < max_nodes; ++hi) {
                const int h = hopts[hi].h;
                const CardInstance& hc = cs.player.hand.cards[h];
                const TargetType tt = get_combat_card_target(cs, hc, get_card_meta(hc.id));
                const int t_end = (tt == TT_ANY_ENEMY) ? std::min<int>(cs.num_enemies, MAX_ENEMIES) : 1;

                // Order targets so greedy_t0 is expanded FIRST at d==0!
                int t_ord[MAX_ENEMIES];
                int nt = 0;
                if (d == 0 && h == greedy_h0 && greedy_t0 >= 0 && greedy_t0 < t_end) {
                    t_ord[nt++] = greedy_t0;
                }
                for (int t = 0; t < t_end; ++t) {
                    if (d == 0 && h == greedy_h0 && t == greedy_t0) continue;
                    t_ord[nt++] = t;
                }

                for (int ti_k = 0; ti_k < nt && static_cast<int>(nodes.size()) < max_nodes; ++ti_k) {
                    const int t = t_ord[ti_k];
                    if (tt == TT_ANY_ENEMY && (!cs.enemies[t].alive || (cs.enemies[t].flags & EF_REVIVING))) continue;
                    const int32_t act = 1 + h * 6 + t;
                    int32_t fc = u_fc;
                    uint8_t is_gp = u_gp;
                    if (d == 0) {
                        fc = tf_find_cand(mask64, env_acts64, act);
                        if (fc < 0) continue;
                        is_gp = (fc == greedy_cand) ? 1 : 0;
                    }

                    CombatState nxt = cs;
                    if (!step_action(nxt, act)) continue;

                    // Compute strict No-S/L determinism flags BEFORE terminal lethal check!
                    const bool ended_turn_imm =
                        (nxt.round_num != cs.round_num) ||
                        (nxt.player.turn_num != cs.player.turn_num) ||
                        ((nxt.end_turn_flags & 4u) != 0);
                    const bool rng_used = step_used_nondet_rng(cs, nxt, alive_u);
                    const bool allow_st_pull = (hc.id == CardId::FLAK_CANNON);
                    const bool draw_ok =
                        (cs.player.draw.count <= 1 || nxt.player.cards_drawn_combat == cs.player.cards_drawn_combat) &&
                        draw_pile_untouched(cs.player.draw, nxt.player.draw, allow_st_pull);

                    // 1) Terminal check (100% deterministic Zero-Potion Lethal ONLY! Never accept RNG-lucky kills!)
                    if (nxt.done) {
                        if (nxt.won && !ended_turn_imm && !rng_used && nxt.player.hp > 0 &&
                            nxt.player.potions_used_combat == root_det.player.potions_used_combat &&
                            (nxt.player.relic_flags & RRF_LIZARD_TAIL_USD) == (root_det.player.relic_flags & RRF_LIZARD_TAIL_USD))
                        {
                            bool det_kill_ok = draw_ok;
                            CombatState kill_st = nxt;
                            if (!det_kill_ok) {
                                // Prove via NO_DRAW_POWER that kill occurred strictly BEFORE any draw (e.g. PommelStrike / DarkEmbrace)
                                CombatState nodraw = cs;
                                nodraw.player.powers.add(PowerId::NO_DRAW_POWER, 1);
                                if (step_action(nodraw, act) && nodraw.done && nodraw.won && nodraw.player.hp > 0 &&
                                    nodraw.round_num == cs.round_num && nodraw.player.turn_num == cs.player.turn_num &&
                                    !(nodraw.end_turn_flags & 4u) &&
                                    nodraw.player.potions_used_combat == root_det.player.potions_used_combat &&
                                    (nodraw.player.relic_flags & RRF_LIZARD_TAIL_USD) == (root_det.player.relic_flags & RRF_LIZARD_TAIL_USD) &&
                                    !step_used_nondet_rng(cs, nodraw, alive_u) &&
                                    (cs.player.draw.count <= 1 || nodraw.player.cards_drawn_combat == cs.player.cards_drawn_combat) &&
                                    draw_pile_untouched(cs.player.draw, nodraw.player.draw, allow_st_pull))
                                {
                                    det_kill_ok = true;
                                    kill_st = nodraw;
                                }
                            }
                            if (det_kill_ok) {
                                const int32_t sd_new = static_cast<int32_t>(u_sd) + (is_self_dmg_card(hc.id) ? 1 : 0);
                                const LethalScoreV3 lsc = tf_score_lethal(root_det, kill_st, root_goopy, root_showoff, d + 1, sd_new);
                                if (!found_lethal || lsc.better_than(best_lethal_sc)) {
                                    found_lethal = true;
                                    best_lethal_sc = lsc;
                                    int32_t n_pre = reconstruct_seq(static_cast<int16_t>(ui), best_lethal_seq);
                                    if (n_pre < TF_MAX_SEQ) {
                                        best_lethal_seq[n_pre++] = act;
                                        best_lethal_len = n_pre;
                                        best_lethal_fc = static_cast<uint8_t>(fc);
                                    }
                                }
                            }
                        }
                        // If a non-det card (RNG/draw) happened to kill in sanitized sim, STILL offer it as a non-det prefix leaf!
                        if ((rng_used || !draw_ok || ended_turn_imm) && cfg.include_nd_prefixes && d <= cfg.max_prefix_depth) {
                            PrefixLeaf pl{};
                            pl.parent_node = static_cast<int16_t>(ui);
                            pl.via_act = act;
                            pl.first_cand = static_cast<uint8_t>(fc);
                            pl.is_potion = 0;
                            pl.depth = static_cast<uint8_t>(d + 1);
                            pl.score = eff_logp64[fc] - 0.15f * static_cast<float>(d) + (is_gp ? 5.0f : 0.0f);
                            prefixes.push_back(pl);
                        }
                        continue;
                    }

                    // 2) Detect non-deterministic / draw / choice / RNG / immediate-end-turn step
                    const bool is_nondet =
                        ended_turn_imm ||
                        (nxt.choice.mode != CHOICE_NONE) ||
                        rng_used ||
                        !draw_ok;

                    if (is_nondet) {
                        if (cfg.include_nd_prefixes && d <= cfg.max_prefix_depth) {
                            PrefixLeaf pl{};
                            pl.parent_node = static_cast<int16_t>(ui);
                            pl.via_act = act;
                            pl.first_cand = static_cast<uint8_t>(fc);
                            pl.is_potion = 0;
                            pl.depth = static_cast<uint8_t>(d + 1);
                            pl.score = eff_logp64[fc] - 0.15f * static_cast<float>(d) + (is_gp ? 5.0f : 0.0f);
                            prefixes.push_back(pl);
                        }
                        continue;
                    }

                    // 3) Clean deterministic transition -> Zobrist dedup
                    const uint64_t hk = hash_lethal_state(nxt);
                    if (!vis_add(hk)) continue;

                    BfsNode nb{};
                    nb.cs = nxt;
                    nb.parent = static_cast<int16_t>(ui);
                    nb.via_act = act;
                    nb.first_cand = static_cast<uint8_t>(fc);
                    nb.depth = static_cast<uint8_t>(d + 1);
                    nb.self_dmg_cnt = static_cast<uint8_t>(u_sd + (is_self_dmg_card(hc.id) ? 1 : 0));
                    nb.is_greedy_path = is_gp;
                    const int32_t ed = root_ehp - sum_alive_enemy_hp(nxt);
                    const int32_t hp_d = static_cast<int32_t>(nxt.player.hp) - static_cast<int32_t>(root_det.player.hp);
                    nb.prio_score = ed * 3 + static_cast<int32_t>(nxt.player.block) * 2 +
                                    static_cast<int32_t>(nxt.player.powers.count) * 14 +
                                    static_cast<int32_t>(nxt.player.energy) * 8 +
                                    static_cast<int32_t>(nxt.player.stars) * 4 + hp_d * 5 +
                                    (is_gp ? 25 : 0);
                    const int32_t new_idx = static_cast<int32_t>(nodes.size());
                    nodes.push_back(nb);
                    next_level.push_back(new_idx);
                }
            }
        }
        if (static_cast<int>(next_level.size()) > lvl_beam) {
            bfs_truncated = true;
            std::partial_sort(next_level.begin(), next_level.begin() + lvl_beam, next_level.end(),
                [&](int32_t a, int32_t b) {
                    if (nodes[a].is_greedy_path != nodes[b].is_greedy_path) return nodes[a].is_greedy_path > nodes[b].is_greedy_path;
                    return nodes[a].prio_score > nodes[b].prio_score;
                });
            next_level.resize(static_cast<size_t>(lvl_beam));
        }
        cur_level.swap(next_level);
    }
    if (static_cast<int>(nodes.size()) >= max_nodes) bfs_truncated = true;
    slot.safe_to_cache = (!bfs_truncated && prefixes.empty()) ? 1 : 0;

    // ------------------------------------------------------------------------
    // 2. Exact Post-EOT Simulation for ALL Deterministic Nodes (including Root!)
    // ------------------------------------------------------------------------
    eots.reserve(nodes.size());
    bool any_zero_dmg_stall = false;
    for (int32_t i = 0; i < static_cast<int32_t>(nodes.size()); ++i) {
        const CombatState& ucs = nodes[i].cs;
        CombatState eot = ucs;
        if (!step_action(eot, 0)) continue;

        TfEotSummary es{};
        es.node_idx = i;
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
        es.depth = nodes[i].depth;

        // Deterministic EOT kill (e.g. Poison/Doom/Thorns kills last enemy on EndTurn!)
        if (es.won && es.et_det && es.hp_eot > 0 &&
            es.potions_used == root_det.player.potions_used_combat &&
            es.lizard_used == ((root_det.player.relic_flags & RRF_LIZARD_TAIL_USD) ? 1 : 0))
        {
            const LethalScoreV3 lsc = tf_score_lethal(root_det, eot, root_goopy, root_showoff, nodes[i].depth + 1, nodes[i].self_dmg_cnt);
            if (!found_lethal || lsc.better_than(best_lethal_sc)) {
                found_lethal = true;
                best_lethal_sc = lsc;
                int32_t n_pre = reconstruct_seq(static_cast<int16_t>(i), best_lethal_seq);
                if (n_pre < TF_MAX_SEQ) {
                    best_lethal_seq[n_pre++] = 0; // END_TURN triggers kill
                    best_lethal_len = n_pre;
                    best_lethal_fc = (n_pre == 1 && end_turn_cand >= 0) ? static_cast<uint8_t>(end_turn_cand) : nodes[i].first_cand;
                }
            }
        }
        if (!es.won && !es.dead && es.et_det && es.hp_eot >= static_cast<int32_t>(root_det.player.hp) &&
            es.osty_hp_eot >= (root_det.player.osty_alive ? root_det.player.osty_hp : 0) &&
            es.buf_eot >= root_det.player.powers.get(PowerId::BUFFER_POWER))
        {
            any_zero_dmg_stall = true;
        }
        eots.push_back(es);
    }

    // ------------------------------------------------------------------------
    // 3. Exact Zero-Potion Lethal Short-Circuit (0 NN Calls!)
    // ------------------------------------------------------------------------
    if (found_lethal && cfg.lethal_shortcircuit && best_lethal_len > 0) {
        const bool defer_for_alchemize = tf_has_playable_alchemize(r);
        const bool defer_for_meta_stall = any_zero_dmg_stall && !slot.is_final_boss && tf_has_meta_card_in_deck_piles(root_det);
        const bool defer_for_relic_stall = (cfg.relic_scale > 0.0f && any_zero_dmg_stall && !slot.is_final_boss &&
            (((r.combat_relic_lo & RF_HAPPY_FLOWER) && r.happy_flower_ctr == 1) ||
             ((r.combat_relic_lo & RF_PENDULUM) && r.pendulum_ctr == 1) ||
             ((r.combat_relic_hi & RF2_POLLINOUS_CORE) && r.pollinous_core_ctr == 2)));
        if (!defer_for_alchemize && !defer_for_meta_stall && !defer_for_relic_stall) {
            slot.immediate_cand = static_cast<int32_t>(best_lethal_fc);
            slot.solved_lethal = 1;
            // Populate multi-step sequence + expected public hashes for TurnPlanCache!
            CombatState sim = root_det;
            slot.imm_seq_len = static_cast<uint8_t>(std::min<int32_t>(best_lethal_len, TF_MAX_SEQ));
            for (int k = 0; k < slot.imm_seq_len; ++k) {
                slot.imm_seq_acts[k] = best_lethal_seq[k];
                slot.imm_exp_hashes[k] = tf_public_combat_hash(sim);
                step_action(sim, best_lethal_seq[k]);
            }
            return;
        }
    }

    // ------------------------------------------------------------------------
    // 4. Exact Safe Pareto Dominance Filtering on EOT Summaries (O(M^2), M <= 256 -> ~15 us!)
    // ------------------------------------------------------------------------
    const int M = static_cast<int>(eots.size());
    if (cfg.frontier_mode != 3) {
        for (int i = 0; i < M; ++i) {
            if (eots[i].dominated) continue;
            for (int j = 0; j < M; ++j) {
                if (i == j || eots[j].dominated) continue;
                if (tf_eot_dominates(eots[j], eots[i])) {
                    eots[i].dominated = 1;
                    eots[i].dom_by = j;
                    break;
                }
            }
        }
    }

    // Check if any non-potion non-det card prefix exists at root (mixed turn!)
    bool has_card_nd_prefix = false;
    for (const auto& pl : prefixes) {
        if (!pl.is_potion) { has_card_nd_prefix = true; break; }
    }
    const bool use_same_horizon_1ply =
        (cfg.frontier_mode == 2) ||
        (cfg.frontier_mode == 1 && has_card_nd_prefix);

    // ------------------------------------------------------------------------
    // 5. Select Top K Diverse Undominated Frontier Candidates
    // ------------------------------------------------------------------------
    thread_local std::vector<TurnFrontierCandV3> selected;
    selected.clear();
    selected.reserve(static_cast<size_t>(K_cap));

    auto add_cand = [&](const TurnFrontierCandV3& tc) noexcept -> bool {
        // Exact sequence dedup (merge is_dom_anchor & max root_logp if already present!)
        for (auto& ex : selected) {
            if (ex.seq_len == tc.seq_len && ex.is_eot == tc.is_eot && ex.is_lethal == tc.is_lethal &&
                ex.is_prefix_nd == tc.is_prefix_nd) {
                bool eq = true;
                for (int k = 0; k < tc.seq_len; ++k) {
                    if (ex.seq_acts[k] != tc.seq_acts[k]) { eq = false; break; }
                }
                if (eq) {
                    if (tc.is_dom_anchor) {
                        ex.is_dom_anchor = 1;
                        if (tc.root_logp > ex.root_logp) ex.root_logp = tc.root_logp;
                    }
                    return false;
                }
            }
        }
        if (static_cast<int>(selected.size()) >= K_cap) return false;
        selected.push_back(tc);
        return true;
    };

    if (use_same_horizon_1ply) {
        // Same-Horizon 1-Ply Batched Critic (zero Turn-t vs Turn-t+1 apples-to-oranges bias on mixed turns!):
        //   - Still checks if greedy_cand is strictly Pareto-dominated by END_TURN (e.g. Orichalcum Defend / Particle Wall),
        //     in which case END_TURN becomes dom_anchor!
        //   - Evaluates top K_cap deduplicated root legal actions 1 step deep on W CRN worlds!
        bool greedy_dom_by_et = false;
        if (cfg.frontier_mode == 1 && end_turn_cand >= 0 && greedy_cand != end_turn_cand && greedy_ea >= 1 && greedy_ea <= 60) {
            bool any_g_undom = false;
            bool any_g_dom = false;
            for (int i = 0; i < M; ++i) {
                if (eots[i].node_idx == 0) continue;
                if (static_cast<int32_t>(nodes[eots[i].node_idx].first_cand) == greedy_cand) {
                    if (!eots[i].dominated) any_g_undom = true;
                    else any_g_dom = true;
                }
            }
            bool g_in_pref = false;
            for (const auto& pl : prefixes) {
                if (static_cast<int32_t>(pl.first_cand) == greedy_cand) { g_in_pref = true; break; }
            }
            if (!any_g_undom && any_g_dom && !g_in_pref && M > 0 && !eots[0].dominated) {
                // Verify eots[0] (END_TURN) actually dominates greedy_cand's 1-card node
                for (int i = 1; i < M; ++i) {
                    if (nodes[eots[i].node_idx].depth == 1 && static_cast<int32_t>(nodes[eots[i].node_idx].first_cand) == greedy_cand) {
                        if (tf_eot_dominates(eots[0], eots[i])) greedy_dom_by_et = true;
                        break;
                    }
                }
            }
        }

        // Fast-path selective gate on mixed turns (when greedy_cand is NOT dominated AND no missed lethal!)
        if (!greedy_dom_by_et && !found_lethal && cfg.p_thresh > 0.0f && static_cast<int32_t>(room_kind_of(r)) < cfg.always_search_rk) {
            if (std::exp(eff_logp64[greedy_cand]) >= cfg.p_thresh) {
                slot.immediate_cand = -1;
                slot.eligible = 0;
                return;
            }
        }

        // Critic-verified exact zero-potion lethal (when lethal_shortcircuit == 0, let Critic verify lethal vs Alchemize/Feed/Heal!)
        if (found_lethal && best_lethal_len > 0) {
            TurnFrontierCandV3 ltc{};
            ltc.seq_len = static_cast<uint8_t>(std::min<int32_t>(best_lethal_len, TF_MAX_SEQ));
            for (int k = 0; k < ltc.seq_len; ++k) ltc.seq_acts[k] = best_lethal_seq[k];
            ltc.is_lethal = 1;
            ltc.is_eot = (ltc.seq_acts[ltc.seq_len - 1] == 0) ? 1 : 0;
            ltc.first_cand_idx = best_lethal_fc;
            ltc.root_logp = eff_logp64[best_lethal_fc];
            ltc.tie_hp = best_lethal_sc.final_hp;
            ltc.tie_dmg = root_ehp;
            add_cand(ltc);
        }

        // Collect canonical deduplicated root actions ordered by eff_logp64 (greedy_cand / dom_anchor FIRST!)
        int c_list[OBS_MAX_CANDS];
        int c_cnt = 0;
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (!mask64[c]) continue;
            const int32_t ea = env_acts64[c];
            if (ea >= 1 && ea <= 60) {
                const int h = (ea - 1) / 6;
                if (h >= 0 && h < MAX_HAND && root_skip_hand[h]) continue;
                if (greedy_dom_by_et && c == greedy_cand) continue; // Prune dominated blunder!
            }
            if (!cfg.include_potions && tf_is_potion_act(ea) && c != greedy_cand) continue;
            c_list[c_cnt++] = c;
        }
        const int anchor_root_c = (greedy_dom_by_et && end_turn_cand >= 0) ? end_turn_cand : greedy_cand;
        std::sort(c_list, c_list + c_cnt, [&](int a, int b) {
            if (a == anchor_root_c) return true;
            if (b == anchor_root_c) return false;
            return eff_logp64[a] > eff_logp64[b];
        });
        const int take = std::min<int>(c_cnt, K_cap);
        for (int i = 0; i < take; ++i) {
            const int c = c_list[i];
            const int32_t ea = env_acts64[c];
            TurnFrontierCandV3 tc{};
            tc.seq_len = 1;
            tc.seq_acts[0] = ea;
            tc.is_eot = (ea == 0) ? 1 : 0;
            tc.is_prefix_nd = (ea == 0) ? 0 : 1;
            tc.is_potion = tf_is_potion_act(ea) ? 1 : 0;
            tc.first_cand_idx = static_cast<uint8_t>(c);
            tc.is_dom_anchor = (greedy_dom_by_et && c == end_turn_cand) ? 1 : 0;
            tc.root_logp = tc.is_dom_anchor ? std::max<float>(eff_logp64[c], eff_logp64[greedy_cand]) : eff_logp64[c];
            add_cand(tc);
        }
        slot.safe_to_cache = 0; // Never cache 1-ply mixed turn
    } else {

    auto make_eot_cand = [&](int ei) noexcept -> TurnFrontierCandV3 {
        TurnFrontierCandV3 tc{};
        const TfEotSummary& es = eots[ei];
        int32_t n_pre = reconstruct_seq(static_cast<int16_t>(es.node_idx), tc.seq_acts);
        if (n_pre < TF_MAX_SEQ) tc.seq_acts[n_pre++] = 0; // END_TURN
        tc.seq_len = static_cast<uint8_t>(n_pre);
        tc.is_eot = 1;
        tc.is_lethal = es.won;
        tc.first_cand_idx = (n_pre == 1 && end_turn_cand >= 0) ? static_cast<uint8_t>(end_turn_cand) : nodes[es.node_idx].first_cand;
        tc.root_logp = eff_logp64[tc.first_cand_idx];
        tc.tie_hp = es.hp_eot;
        tc.tie_dmg = es.dmg_dealt;
        return tc;
    };

    // Guaranteed Slot 0: If greedy_cand is a prefix (draw / RNG / choice / potion), ALWAYS insert it FIRST so K_cap can never evict it!
    if (!prefixes.empty()) {
        std::sort(prefixes.begin(), prefixes.end(), [](const PrefixLeaf& a, const PrefixLeaf& b) {
            return a.score > b.score;
        });
        for (const auto& pl : prefixes) {
            if (static_cast<int32_t>(pl.first_cand) == greedy_cand) {
                TurnFrontierCandV3 tc{};
                int32_t n_pre = reconstruct_seq(pl.parent_node, tc.seq_acts);
                if (n_pre < TF_MAX_SEQ) {
                    tc.seq_acts[n_pre++] = pl.via_act;
                    tc.seq_len = static_cast<uint8_t>(n_pre);
                    tc.is_prefix_nd = 1;
                    tc.is_potion = pl.is_potion;
                    tc.first_cand_idx = pl.first_cand;
                    tc.root_logp = eff_logp64[pl.first_cand];
                    add_cand(tc);
                }
                break;
            }
        }
    }

    // Guaranteed Slot 1: Best exact zero-potion lethal (if deferred to Critic)
    if (found_lethal && best_lethal_len > 0) {
        TurnFrontierCandV3 tc{};
        tc.seq_len = static_cast<uint8_t>(std::min<int32_t>(best_lethal_len, TF_MAX_SEQ));
        for (int k = 0; k < tc.seq_len; ++k) tc.seq_acts[k] = best_lethal_seq[k];
        tc.is_lethal = 1;
        tc.is_eot = (tc.seq_acts[tc.seq_len - 1] == 0) ? 1 : 0;
        tc.first_cand_idx = best_lethal_fc;
        tc.root_logp = eff_logp64[best_lethal_fc];
        tc.tie_hp = best_lethal_sc.final_hp;
        tc.tie_dmg = root_ehp;
        add_cand(tc);
    }

    // Collect indices of undominated EOTs
    thread_local std::vector<int> pareto_idx;
    pareto_idx.clear();
    for (int i = 0; i < M; ++i) {
        if (!eots[i].dominated) pareto_idx.push_back(i);
    }

    auto pick_best_pareto = [&](auto score_fn) noexcept -> int {
        int best_i = -1;
        int64_t best_sc = -1000000000000LL;
        for (int ei : pareto_idx) {
            const int64_t sc = score_fn(eots[ei]);
            if (sc > best_sc) {
                best_sc = sc;
                best_i = ei;
            }
        }
        return best_i;
    };

    // Guaranteed Slot 2: Highest-HP defensive EOT plan
    if (!pareto_idx.empty()) {
        int best_hp = pick_best_pareto([](const TfEotSummary& e) -> int64_t {
            return (e.dead ? -1000000LL : 0LL) + static_cast<int64_t>(e.hp_eot) * 10000LL +
                   static_cast<int64_t>(e.osty_hp_eot) * 2000LL + static_cast<int64_t>(e.buf_eot) * 5000LL +
                   static_cast<int64_t>(e.dmg_dealt) * 100LL + static_cast<int64_t>(e.scale_score);
        });
        if (best_hp >= 0) add_cand(make_eot_cand(best_hp));

        // Guaranteed Slot 3: Highest-Damage aggressive EOT plan
        int best_dmg = pick_best_pareto([](const TfEotSummary& e) -> int64_t {
            return (e.dead ? -1000000LL : 0LL) + static_cast<int64_t>(e.dmg_dealt) * 10000LL -
                   static_cast<int64_t>(e.alive_cnt_eot) * 40000LL + static_cast<int64_t>(e.hp_eot) * 200LL +
                   static_cast<int64_t>(e.scale_score);
        });
        if (best_dmg >= 0) add_cand(make_eot_cand(best_dmg));

        // Guaranteed Slot 4: Highest-Scaling EOT plan (Powers / Orbs / Focus / Stars / Forge / Pocketwatch)
        int best_sc = pick_best_pareto([](const TfEotSummary& e) -> int64_t {
            return (e.dead ? -1000000LL : 0LL) + static_cast<int64_t>(e.scale_score) * 10000LL +
                   static_cast<int64_t>(e.hp_eot) * 400LL + static_cast<int64_t>(e.dmg_dealt) * 100LL;
        });
        if (best_sc >= 0) add_cand(make_eot_cand(best_sc));

        // Guaranteed Slot 5: Up to 3 diverse undominated EOT completions starting with NN's greedy_cand
        // (fair multi-completion evaluation of greedy_cand!), OR if greedy_cand was strictly Pareto-dominated,
        // appoint its best undominated Pareto dominator as `is_dom_anchor` inheriting greedy_cand's KL prior
        // (so Orichalcum/excess-Defend/ParticleWall get fixed with 0 resistance WITHOUT letting p=0.00 potions hijack!)
        int best_g_bal = -1, best_g_dmg = -1, best_g_scl = -1;
        int64_t sc_g_bal = -1000000000000LL, sc_g_dmg = -1000000000000LL, sc_g_scl = -1000000000000LL;
        for (int ei : pareto_idx) {
            const TfEotSummary& e = eots[ei];
            const uint8_t fc = (e.node_idx == 0 && end_turn_cand >= 0) ? static_cast<uint8_t>(end_turn_cand) : nodes[e.node_idx].first_cand;
            if (static_cast<int32_t>(fc) == greedy_cand) {
                const int64_t s_bal = (e.dead ? -1000000LL : 0LL) + static_cast<int64_t>(e.hp_eot) * 500LL +
                                      static_cast<int64_t>(e.dmg_dealt) * 200LL + static_cast<int64_t>(e.scale_score) * 50LL;
                const int64_t s_dmg = (e.dead ? -1000000LL : 0LL) + static_cast<int64_t>(e.dmg_dealt) * 1000LL -
                                      static_cast<int64_t>(e.alive_cnt_eot) * 4000LL + static_cast<int64_t>(e.hp_eot) * 200LL +
                                      static_cast<int64_t>(e.scale_score) * 20LL;
                const int64_t s_scl = (e.dead ? -1000000LL : 0LL) + static_cast<int64_t>(e.scale_score) * 1000LL +
                                      static_cast<int64_t>(e.hp_eot) * 400LL + static_cast<int64_t>(e.dmg_dealt) * 100LL;
                if (s_bal > sc_g_bal) { sc_g_bal = s_bal; best_g_bal = ei; }
                if (s_dmg > sc_g_dmg) { sc_g_dmg = s_dmg; best_g_dmg = ei; }
                if (s_scl > sc_g_scl) { sc_g_scl = s_scl; best_g_scl = ei; }
            }
        }
        if (best_g_bal >= 0) {
            add_cand(make_eot_cand(best_g_bal));
            if (best_g_dmg >= 0 && best_g_dmg != best_g_bal) add_cand(make_eot_cand(best_g_dmg));
            if (best_g_scl >= 0 && best_g_scl != best_g_bal && best_g_scl != best_g_dmg) add_cand(make_eot_cand(best_g_scl));
        } else {
            bool greedy_in_pref = false;
            for (const auto& pl : prefixes) {
                if (static_cast<int32_t>(pl.first_cand) == greedy_cand) { greedy_in_pref = true; break; }
            }
            if (!greedy_in_pref) {
                int best_dom = -1;
                int64_t best_dsc = -1000000000000LL;
                for (int i = 0; i < M; ++i) {
                    if (!eots[i].dominated || eots[i].dom_by < 0) continue;
                    const uint8_t fc = (eots[i].node_idx == 0 && end_turn_cand >= 0) ? static_cast<uint8_t>(end_turn_cand) : nodes[eots[i].node_idx].first_cand;
                    if (static_cast<int32_t>(fc) != greedy_cand) continue;
                    int cur = eots[i].dom_by;
                    for (int hops = 0; hops < 16 && cur >= 0 && eots[cur].dominated && eots[cur].dom_by >= 0; ++hops) {
                        cur = eots[cur].dom_by;
                    }
                    if (cur >= 0 && !eots[cur].dominated) {
                        const TfEotSummary& de = eots[cur];
                        const int64_t dsc = (de.dead ? -1000000LL : 0LL) + static_cast<int64_t>(de.hp_eot) * 500LL +
                                            static_cast<int64_t>(de.dmg_dealt) * 200LL + static_cast<int64_t>(de.scale_score) * 50LL;
                        if (dsc > best_dsc) { best_dsc = dsc; best_dom = cur; }
                    }
                }
                if (best_dom >= 0) {
                    TurnFrontierCandV3 dc = make_eot_cand(best_dom);
                    dc.is_dom_anchor = 1;
                    if (eff_logp64[greedy_cand] > dc.root_logp) dc.root_logp = eff_logp64[greedy_cand];
                    add_cand(dc);
                }
            }
        }
    }

    // Guaranteed Slot 6: Deduplicated Top Prefix Leaves (Draw / Choice / RNG / Potions)
    if (!prefixes.empty()) {
        // Reserve up to half of K_cap (at least 4 slots) for distinct prefix actions
        const int max_pref = std::max<int>(4, K_cap / 2);
        int pref_added = 0;
        uint8_t seen_pref_fc[OBS_MAX_CANDS] = {};
        for (const auto& ex : selected) {
            if (ex.is_prefix_nd) { seen_pref_fc[ex.first_cand_idx] = 1; pref_added++; }
        }
        for (const auto& pl : prefixes) {
            if (pref_added >= max_pref || static_cast<int>(selected.size()) >= K_cap) break;
            if (seen_pref_fc[pl.first_cand]) continue;
            seen_pref_fc[pl.first_cand] = 1;
            TurnFrontierCandV3 tc{};
            int32_t n_pre = reconstruct_seq(pl.parent_node, tc.seq_acts);
            if (n_pre >= TF_MAX_SEQ) continue;
            tc.seq_acts[n_pre++] = pl.via_act;
            tc.seq_len = static_cast<uint8_t>(n_pre);
            tc.is_prefix_nd = 1;
            tc.is_potion = pl.is_potion;
            tc.first_cand_idx = pl.first_cand;
            tc.root_logp = eff_logp64[pl.first_cand];
            if (add_cand(tc)) pref_added++;
        }
    }

    // Fill remaining slots up to K_cap by sweeping diverse HP / Damage / Scaling scalarizations on Pareto frontier
    if (!pareto_idx.empty() && static_cast<int>(selected.size()) < K_cap) {
        static constexpr int W_TABLE[][3] = {
            {6, 3, 2}, {3, 6, 2}, {5, 2, 5}, {2, 5, 5}, {8, 1, 3}, {1, 8, 2}, {4, 4, 4}, {10, 2, 1}
        };
        for (const auto& wt : W_TABLE) {
            if (static_cast<int>(selected.size()) >= K_cap) break;
            int best_i = pick_best_pareto([&](const TfEotSummary& e) -> int64_t {
                return (e.dead ? -1000000LL : 0LL) +
                       static_cast<int64_t>(e.hp_eot) * wt[0] * 100LL +
                       static_cast<int64_t>(e.dmg_dealt) * wt[1] * 80LL +
                       static_cast<int64_t>(e.scale_score) * wt[2] * 30LL;
            });
            if (best_i >= 0) add_cand(make_eot_cand(best_i));
        }
        // Any remaining slots: sort undominated EOTs by balanced score + root prior
        if (static_cast<int>(selected.size()) < K_cap) {
            std::sort(pareto_idx.begin(), pareto_idx.end(), [&](int a, int b) {
                const auto& ea = eots[a];
                const auto& eb = eots[b];
                if (ea.dead != eb.dead) return ea.dead < eb.dead;
                const int64_t sa = static_cast<int64_t>(ea.hp_eot) * 5 + static_cast<int64_t>(ea.dmg_dealt) * 3 + ea.scale_score;
                const int64_t sb = static_cast<int64_t>(eb.hp_eot) * 5 + static_cast<int64_t>(eb.dmg_dealt) * 3 + eb.scale_score;
                return sa > sb;
            });
            for (int ei : pareto_idx) {
                if (static_cast<int>(selected.size()) >= K_cap) break;
                add_cand(make_eot_cand(ei));
            }
        }
    }
    } // end else (!use_same_horizon_1ply)

    if (selected.empty()) return;

    // Hard Safety Invariant: greedy_cand can ONLY be absent from `selected` if it has an undominated Pareto dominator
    // (`is_dom_anchor == 1`). If it was somehow missed (e.g. BFS truncation / unknown action ID), inject it as a 1-step leaf!
    if (greedy_cand >= 0 && greedy_cand < OBS_MAX_CANDS && mask64[greedy_cand]) {
        bool has_anchor = false;
        for (const auto& ex : selected) {
            if (static_cast<int32_t>(ex.first_cand_idx) == greedy_cand || ex.is_dom_anchor) {
                has_anchor = true;
                break;
            }
        }
        if (!has_anchor) {
            TurnFrontierCandV3 fallback{};
            fallback.seq_len = 1;
            fallback.seq_acts[0] = env_acts64[greedy_cand];
            fallback.is_eot = (env_acts64[greedy_cand] == 0) ? 1 : 0;
            fallback.is_prefix_nd = (env_acts64[greedy_cand] == 0) ? 0 : 1;
            fallback.is_potion = tf_is_potion_act(env_acts64[greedy_cand]) ? 1 : 0;
            fallback.first_cand_idx = static_cast<uint8_t>(greedy_cand);
            fallback.root_logp = eff_logp64[greedy_cand];
            if (static_cast<int>(selected.size()) >= K_cap) selected.back() = fallback;
            else selected.push_back(fallback);
        }
    }

    // Fast path 1: if ONLY ONE unique undominated plan survived Pareto pruning (e.g. Orichalcum pruned Defend leaving only EndTurn,
    // or Particle Wall pruned leaving only EndTurn, or Bash->Strike dominated Strike->Bash!), execute IMMEDIATELY with 0 NN calls!
    if (selected.size() == 1) {
        const TurnFrontierCandV3& only = selected[0];
        slot.immediate_cand = static_cast<int32_t>(only.first_cand_idx);
        if (only.is_lethal || (only.is_eot && slot.safe_to_cache)) {
            CombatState sim = root_det;
            slot.imm_seq_len = only.seq_len;
            for (int k = 0; k < only.seq_len; ++k) {
                slot.imm_seq_acts[k] = only.seq_acts[k];
                slot.imm_exp_hashes[k] = tf_public_combat_hash(sim);
                step_action(sim, only.seq_acts[k]);
            }
        }
        return;
    }

    // Fast path 2 (Pareto-Aware Selective Gate):
    //   If greedy_cand SURVIVED exact Pareto pruning (NOT a dominated blunder!), AND top1_prob >= p_thresh,
    //   AND room_kind < always_search_rk (e.g. non-Boss hallway fight), skip Batched Critic with 0 extra NN evals!
    if (cfg.p_thresh > 0.0f && static_cast<int32_t>(room_kind_of(r)) < cfg.always_search_rk) {
        bool greedy_in_frontier = false;
        for (const auto& tc : selected) {
            if (static_cast<int32_t>(tc.first_cand_idx) == greedy_cand) {
                greedy_in_frontier = true;
                break;
            }
        }
        const float top1_p = std::exp(eff_logp64[greedy_cand]);
        if (greedy_in_frontier && top1_p >= cfg.p_thresh) {
            slot.immediate_cand = -1;
            slot.eligible = 0;
            return;
        }
    }

    // ------------------------------------------------------------------------
    // 6. Replay Selected Frontier Candidates on W CRN Determinized Worlds!
    // ------------------------------------------------------------------------
    RunState w_roots[TF_MAX_WORLDS];
    for (int w = 0; w < W; ++w) {
        const uint64_t ws = smix64(step_seed ^ (static_cast<uint64_t>(env_idx) * 0x9E3779B97F4A7C15ULL)
                                             ^ (static_cast<uint64_t>(w + 1) * 0xBF58476D1CE4E5B9ULL));
        run_clone_determinized_strict_v3(r, w_roots[w], ws);
    }

    slot.num_cands = static_cast<uint8_t>(selected.size());
    slot.eligible = 1;

    for (int ci = 0; ci < static_cast<int>(selected.size()); ++ci) {
        slot.cands[ci] = selected[ci];
        TurnFrontierCandV3& tc = slot.cands[ci];

        for (int w = 0; w < W; ++w) {
            const int cw = ci * W + w;
            RunState st = w_roots[w];
            float tot_rew = 0.0f;
            for (int k = 0; k < tc.seq_len; ++k) {
                if (st.done || st.phase != PHASE_COMBAT) break;
                const StepResult sres = run_step_ext(st, tc.seq_acts[k]);
                tot_rew += sres.rew_win;
            }
            slot.leaf_states[cw] = st;
            slot.leaf_step_rew[cw] = tot_rew;
            const bool is_ce = (st.done || st.phase != PHASE_COMBAT);
            slot.leaf_combat_end[cw] = is_ce ? 1 : 0;
            slot.leaf_needs_nn[cw] = st.done ? 0 : 1;
            slot.leaf_gamma[cw] = (tc.is_eot && !is_ce) ? cfg.gamma_turn : 1.0f;
            slot.leaf_hp_gamma[cw] = (tc.is_eot && !is_ce) ? 0.999f : 1.0f;
            slot.leaf_relic_bonus[cw] = (is_ce && !st.done) ? tf_relic_setup_bonus_hp(st) : 0.0f;
            if (st.done) {
                const float tv = st.won ? 1.0f : 0.0f;
                const float thp = state_hp_frac(st);
                tc.v_w[w] = tv;
                tc.hp_w[w] = thp;
                tc.w_ok[w] = 1;
                tc.v_sum += tv;
                tc.hp_sum += thp;
                tc.eval_cnt++;
            }
        }
    }
}

// ============================================================================
// Phase 2: Select Winning Frontier Action + Populate TurnPlanCache
// ============================================================================
inline int32_t finalize_turn_frontier_slot(
    const RunState& r,
    TurnFrontierSlotV3& sl,
    const TurnFrontierConfig& cfg,
    TurnPlanCacheV3* cache_out,
    float* out_best_q = nullptr,
    uint8_t* out_flipped = nullptr,
    uint8_t* out_hp_tb_flipped = nullptr) noexcept
{
    if (out_hp_tb_flipped) *out_hp_tb_flipped = 0;

    // Immediate solution (zero-potion lethal OR unique Pareto survivor!)
    if (sl.immediate_cand >= 0) {
        if (cache_out) {
            cache_out->clear();
            if (cfg.use_plan_cache && sl.imm_seq_len > 1 && r.phase == PHASE_COMBAT && !r.combat.done) {
                cache_out->valid = 1;
                cache_out->act = r.act;
                cache_out->floor = r.floor;
                cache_out->round_num = r.combat.round_num;
                cache_out->turn_num = r.combat.player.turn_num;
                cache_out->len = sl.imm_seq_len;
                cache_out->cursor = 1; // Step 0 is returned right now!
                for (int k = 0; k < sl.imm_seq_len; ++k) {
                    cache_out->env_acts[k] = sl.imm_seq_acts[k];
                    cache_out->exp_hashes[k] = sl.imm_exp_hashes[k];
                }
            }
        }
        if (out_best_q) *out_best_q = 1.0f;
        if (out_flipped) *out_flipped = (sl.immediate_cand != sl.greedy_cand) ? 1 : 0;
        return sl.immediate_cand;
    }

    if (!sl.eligible || sl.num_cands == 0) {
        if (cache_out) cache_out->clear();
        if (out_best_q) *out_best_q = 0.0f;
        if (out_flipped) *out_flipped = 0;
        return sl.greedy_cand;
    }

    float mv[TF_MAX_CANDS];
    float mhp[TF_MAX_CANDS];
    float v_max_raw = -1e30f;
    const int W = static_cast<int>(sl.n_worlds);
    // Strict supermajority agreement across CRN worlds (W=4 -> 3/4, W=8 -> 5/8; eliminates 2-2 coin-flip ties!)
    const int min_w_agree = (W / 2) + 1;

    // Locate best undominated anchor candidate matching greedy_cand (or Pareto dominator inheriting greedy_cand's prior!)
    int anchor_ci = -1;
    int dom_anchor_ci = -1;
    for (int ci = 0; ci < sl.num_cands; ++ci) {
        const TurnFrontierCandV3& tc = sl.cands[ci];
        mv[ci]  = (tc.eval_cnt > 0) ? (tc.v_sum / static_cast<float>(tc.eval_cnt)) : -1e30f;
        mhp[ci] = (tc.eval_cnt > 0) ? (tc.hp_sum / static_cast<float>(tc.eval_cnt)) : 0.0f;
        if (mv[ci] > v_max_raw) v_max_raw = mv[ci];
        if (static_cast<int32_t>(tc.first_cand_idx) == sl.greedy_cand) {
            if (anchor_ci < 0 || mv[ci] > mv[anchor_ci]) anchor_ci = ci;
        }
        if (tc.is_dom_anchor) {
            if (dom_anchor_ci < 0 || mv[ci] > mv[dom_anchor_ci]) dom_anchor_ci = ci;
        }
    }
    if (anchor_ci < 0 && dom_anchor_ci >= 0) anchor_ci = dom_anchor_ci;

    auto paired_lcb_v = [&](int a, int b, float z_lcb, int& out_wins) noexcept -> float {
        float diffs[TF_MAX_WORLDS];
        int n = 0;
        int wins = 0;
        float sum = 0.0f;
        for (int w = 0; w < W; ++w) {
            if (sl.cands[a].w_ok[w] && sl.cands[b].w_ok[w]) {
                const float d = sl.cands[a].v_w[w] - sl.cands[b].v_w[w];
                diffs[n++] = d;
                sum += d;
                if (d > 1e-6f) wins++;
            }
        }
        out_wins = wins;
        if (n <= 0) return -1e30f;
        const float mean = sum / static_cast<float>(n);
        if (n < 2 || z_lcb <= 0.0f) return mean;
        float sq = 0.0f;
        for (int i = 0; i < n; ++i) {
            const float r0 = diffs[i] - mean;
            sq += r0 * r0;
        }
        const float se = std::sqrt(sq / static_cast<float>(n * (n - 1)));
        return mean - z_lcb * se;
    };
    auto paired_lcb_hp = [&](int a, int b, float z_lcb, int& out_wins) noexcept -> float {
        float diffs[TF_MAX_WORLDS];
        int n = 0;
        int wins = 0;
        float sum = 0.0f;
        for (int w = 0; w < W; ++w) {
            if (sl.cands[a].w_ok[w] && sl.cands[b].w_ok[w]) {
                const float d = sl.cands[a].hp_w[w] - sl.cands[b].hp_w[w];
                diffs[n++] = d;
                sum += d;
                if (d > 1e-6f) wins++;
            }
        }
        out_wins = wins;
        if (n <= 0) return -1e30f;
        const float mean = sum / static_cast<float>(n);
        if (n < 2 || z_lcb <= 0.0f) return mean;
        float sq = 0.0f;
        for (int i = 0; i < n; ++i) {
            const float r0 = diffs[i] - mean;
            sq += r0 * r0;
        }
        const float se = std::sqrt(sq / static_cast<float>(n * (n - 1)));
        return mean - z_lcb * se;
    };

    int best_ci = 0;
    float best_v = -1e30f;

    if (anchor_ci >= 0 && cfg.prior_bonus > 0.0f) {
        // Anti-Goodhart Paired CRN LCB + KL-Consensus Selection:
        //   - Rejects noisy single-world OOD Critic spikes via paired empirical SE (mean_d - 1.0*se_d > 0.005 + kl_pen)
        //   - Preserves 100% of consistent multi-world wins (se_d ~ 0.001) and zero-resistance Pareto dominator anchors!
        best_ci = anchor_ci;
        best_v = mv[anchor_ci];
        const float lp_g = sl.cands[anchor_ci].root_logp;
        float best_excess = 0.0f;
        for (int ci = 0; ci < sl.num_cands; ++ci) {
            if (ci == anchor_ci) continue;
            int w_wins = 0;
            const float lcb_d = paired_lcb_v(ci, anchor_ci, 1.0f, w_wins);
            const float kl_pen = cfg.prior_bonus * std::max<float>(0.0f, lp_g - sl.cands[ci].root_logp);
            const float req_margin = 0.005f + kl_pen;
            const float excess = lcb_d - req_margin;
            if (excess > best_excess + 1e-6f && w_wins >= min_w_agree) {
                best_excess = excess;
                best_ci = ci;
                best_v = mv[ci];
            }
        }
    } else {
        // Free Critic pick (when prior_bonus == 0 OR greedy_cand was strictly Pareto-dominated!)
        float best_sc = -1e30f;
        for (int ci = 0; ci < sl.num_cands; ++ci) {
            const TurnFrontierCandV3& tc = sl.cands[ci];
            const float sc_i = mv[ci];
            bool better = false;
            if (sc_i > best_sc + 1e-5f) {
                better = true;
            } else if (std::fabs(sc_i - best_sc) <= 1e-5f) {
                const TurnFrontierCandV3& bc = sl.cands[best_ci];
                if (tc.tie_hp != bc.tie_hp) better = (tc.tie_hp > bc.tie_hp);
                else if (tc.tie_dmg != bc.tie_dmg) better = (tc.tie_dmg > bc.tie_dmg);
            }
            if (better) {
                best_sc = sc_i;
                best_v = mv[ci];
                best_ci = ci;
            }
        }
    }

    // Prior-Guarded L4_hptb008 Secondary aux_hp Tie-Break with Paired CRN LCB:
    //   - Disabled on Final Boss; NEVER flips from 0-potion to potion;
    //   - Requires plausible Actor prior (logp >= logp_orig - 1.5, preventing passive 0-dmg turtling flips!)
    //   - Requires CRN supermajority + positive paired HP LCB gain!
    if (cfg.hp_tb_band > 0.0f && !sl.is_final_boss && v_max_raw >= cfg.hp_tb_min_v) {
        const int orig_ci = best_ci;
        const bool orig_uses_pot = (sl.cands[orig_ci].is_potion != 0);
        const float orig_lp = sl.cands[orig_ci].root_logp;
        int tb_ci = orig_ci;
        float best_hp_lcb = cfg.hp_tb_margin;
        for (int ci = 0; ci < sl.num_cands; ++ci) {
            if (ci == orig_ci) continue;
            if (!orig_uses_pot && sl.cands[ci].is_potion) continue; // HARD GUARD: never burn potion for HP tie-break!
            if (sl.cands[ci].root_logp < orig_lp - 1.5f) continue; // HARD GUARD: never flip to low-prior turtle line!
            if (mv[ci] >= mv[orig_ci] - cfg.hp_tb_band) {
                int hp_wins = 0;
                const float hp_lcb = paired_lcb_hp(ci, orig_ci, 0.5f, hp_wins);
                if (hp_lcb > best_hp_lcb + 1e-6f && hp_wins >= min_w_agree) {
                    best_hp_lcb = hp_lcb;
                    tb_ci = ci;
                }
            }
        }
        if (tb_ci != orig_ci) {
            best_ci = tb_ci;
            best_v = mv[tb_ci];
            if (out_hp_tb_flipped) *out_hp_tb_flipped = 1;
        }
    }

    const TurnFrontierCandV3& win = sl.cands[best_ci];
    const int32_t chosen = static_cast<int32_t>(win.first_cand_idx);

    // Safe TurnPlanCache:
    //   ONLY cache multi-step sequence when exact lethal OR Critic actively selected a full pure-det EOT plan (NOT heuristic anchor_ci default!)
    if (cache_out) {
        cache_out->clear();
        const bool critic_selected_eot = (win.is_eot && sl.safe_to_cache && (best_ci != anchor_ci || cfg.prior_bonus <= 0.0f));
        const bool can_cache = cfg.use_plan_cache && !sl.solved_choice && win.seq_len > 1 &&
                               (win.is_lethal || critic_selected_eot);
        if (can_cache && r.phase == PHASE_COMBAT && !r.combat.done) {
            CombatState sim = r.combat;
            sanitize_combat_for_strict_det(sim);
            bool ok = true;
            uint64_t hashes[TF_MAX_SEQ];
            for (int k = 0; k < win.seq_len; ++k) {
                hashes[k] = tf_public_combat_hash(sim);
                if (k + 1 < win.seq_len) {
                    if (!step_action(sim, win.seq_acts[k])) { ok = false; break; }
                    if (sim.done || sim.choice.mode != CHOICE_NONE) { ok = false; break; }
                }
            }
            if (ok) {
                cache_out->valid = 1;
                cache_out->act = r.act;
                cache_out->floor = r.floor;
                cache_out->round_num = r.combat.round_num;
                cache_out->turn_num = r.combat.player.turn_num;
                cache_out->len = win.seq_len;
                cache_out->cursor = 1; // Return step 0 right now; next step pops cursor=1
                for (int k = 0; k < win.seq_len; ++k) {
                    cache_out->env_acts[k] = win.seq_acts[k];
                    cache_out->exp_hashes[k] = hashes[k];
                }
            }
        }
    }

    if (out_best_q) *out_best_q = best_v;
    if (out_flipped) *out_flipped = (chosen != sl.greedy_cand) ? 1 : 0;
    return chosen;
}

} // namespace sts2::search
