#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include "sts2/obs/obs_encoder.hpp"

namespace sts2::search {

inline bool card_instance_less(const CardInstance& a, const CardInstance& b) noexcept {
    if (a.id != b.id) return static_cast<uint16_t>(a.id) < static_cast<uint16_t>(b.id);
    if (a.sort_key != b.sort_key) return a.sort_key < b.sort_key;
    if (a.flags != b.flags) return a.flags < b.flags;
    if (a.cost_override != b.cost_override) return a.cost_override < b.cost_override;
    if (a.cost_override_base_cnt != b.cost_override_base_cnt) return a.cost_override_base_cnt < b.cost_override_base_cnt;
    if (a.cost_delta_turn != b.cost_delta_turn) return a.cost_delta_turn < b.cost_delta_turn;
    if (a.cost_delta_until_played != b.cost_delta_until_played) return a.cost_delta_until_played < b.cost_delta_until_played;
    if (a.cost_delta_combat != b.cost_delta_combat) return a.cost_delta_combat < b.cost_delta_combat;
    if (a.enchant_id != b.enchant_id) return a.enchant_id < b.enchant_id;
    if (a.enchant_amt != b.enchant_amt) return a.enchant_amt < b.enchant_amt;
    if (a.enchant_flags != b.enchant_flags) return a.enchant_flags < b.enchant_flags;
    if (a.afflictions != b.afflictions) return a.afflictions < b.afflictions;
    if (a.misc != b.misc) return a.misc < b.misc;
    return a.enchant_extra < b.enchant_extra;
}

// ============================================================================
// Strict No-S/L Determinized RunState Clone
//   - Copies full RunState via POD memcpy
//   - Replaces ALL 17 RNG streams (6 macro + 5 combat + MAX_ENEMIES=6 enemy ai_rng)
//   - Canonical-sorts draw pile BEFORE shuffling with determinized shuffle_rng so
//     output is BIT-EXACTLY invariant to any hidden draw order or hidden RNG state!
//   - Safely remaps CHOICE_DROPLET_PRECOG draw-pile candidate indices if active
// ============================================================================
inline void run_clone_determinized_strict_v3(const RunState& src, RunState& dst, uint64_t new_seed) noexcept {
    std::memcpy(&dst, &src, sizeof(RunState));
    uint64_t s = new_seed;
    dst.map_rng.seed(Rng::splitmix64(s));
    dst.encounter_rng.seed(Rng::splitmix64(s));
    dst.reward_rng.seed(Rng::splitmix64(s));
    dst.shop_rng.seed(Rng::splitmix64(s));
    dst.event_rng.seed(Rng::splitmix64(s));
    dst.combat_seed_rng.seed(Rng::splitmix64(s));

    if (dst.phase == PHASE_COMBAT) {
        const uint64_t cs = Rng::splitmix64(s);
        dst.combat.shuffle_rng.seed(cs);
        dst.combat.combat_rng.seed(cs ^ 0x9E3779B97F4A7C15ULL);
        dst.combat.monster_ai_rng.seed(cs ^ 0xBF58476D1CE4E5B9ULL);
        dst.combat.target_rng.seed(cs ^ 0x94D049BB133111EBULL);
        dst.combat.card_select_rng.seed(cs ^ 0xD6E8FEB86659FD93ULL);
        for (int e = 0; e < MAX_ENEMIES; ++e) {
            dst.combat.enemies[e].ai_rng.seed(Rng::splitmix64(s));
        }

        auto& draw = dst.combat.player.draw;
        const int n = static_cast<int>(draw.count);
        if (n > 1) {
            if (dst.combat.choice.mode == CHOICE_DROPLET_PRECOG || dst.combat.choice.mode == CHOICE_LOCKED_IN ||
                dst.combat.choice.mode == CHOICE_CLEANSE || dst.combat.choice.mode == CHOICE_SEANCE ||
                dst.combat.choice.mode == CHOICE_CHARGE || dst.combat.choice.mode == CHOICE_FOREGONE_CONCLUSION) {
                uint8_t order[MAX_PILE];
                uint8_t inv_perm[MAX_PILE];
                for (int i = 0; i < n; ++i) order[i] = static_cast<uint8_t>(i);
                std::sort(order, order + n, [&](uint8_t a, uint8_t b) {
                    return card_instance_less(draw.cards[a], draw.cards[b]);
                });
                dst.combat.shuffle_rng.unstable_shuffle(order, n);
                CardInstance tmp[MAX_PILE];
                for (int i = 0; i < n; ++i) {
                    tmp[i] = draw.cards[order[i]];
                    inv_perm[order[i]] = static_cast<uint8_t>(i);
                }
                std::memcpy(draw.cards, tmp, static_cast<size_t>(n) * sizeof(CardInstance));
                for (int k = 0; k < dst.combat.choice.num_candidates && k < MAX_CHOICE_CANDS; ++k) {
                    uint8_t old_idx = dst.combat.choice.candidates[k];
                    if (old_idx < n) {
                        dst.combat.choice.candidates[k] = inv_perm[old_idx];
                    }
                }
            } else if (dst.combat.choice.mode == CHOICE_KICHANT) {
                // Top k = min(n, pending_draw) cards are already revealed to the player; only shuffle hidden [k..n-1]!
                const int k_rev = std::min<int>(n, static_cast<int>(dst.combat.choice.pending_draw));
                if (n - k_rev > 1) {
                    std::sort(draw.cards + k_rev, draw.cards + n, card_instance_less);
                    dst.combat.shuffle_rng.unstable_shuffle(draw.cards + k_rev, n - k_rev);
                }
            } else {
                std::sort(draw.cards, draw.cards + n, card_instance_less);
                dst.combat.shuffle_rng.unstable_shuffle(draw.cards, n);
            }
        }
        // Zero unused tail slots so memcmp / determinized state never depends on stale tail bytes
        if (n < MAX_PILE) {
            std::memset(draw.cards + n, 0, static_cast<size_t>(MAX_PILE - n) * sizeof(CardInstance));
        }
    }
}

inline float state_hp_frac(const RunState& r) noexcept {
    const int16_t hp = (r.phase == PHASE_COMBAT && !r.done) ? r.combat.player.hp : r.hp;
    const int16_t mhp = std::max<int16_t>(1, (r.phase == PHASE_COMBAT && !r.done) ? r.combat.player.max_hp : r.max_hp);
    return std::clamp(static_cast<float>(hp) / static_cast<float>(mhp), 0.0f, 1.0f);
}

inline uint8_t room_kind_of(const RunState& r) noexcept {
    if (r.current_room_type == MPT_BOSS) return 2;
    if (r.current_room_type == MPT_ELITE) return 1;
    return 0;
}

struct FailedCombatSnapV3 {
    RunState state;          // Exact RunState at Turn 1 of the failed combat
    int32_t  orig_env_idx = 0;
    uint8_t  act = 1;
    uint8_t  room_kind = 0;  // 0=Monster, 1=Elite, 2=Boss
    uint8_t  boss_stage = 0; // 0=Boss 1 (or non-boss), 1=Act 3 Boss 2
    uint8_t  enc_idx = 0;
    uint8_t  floor = 0;
    uint8_t  _pad[3] = {};
};

// ============================================================================
// Canonical 64-bit Zobrist / SplitMix64 Hashing (Within-World TT, Lethal, Loop FF)
// ============================================================================
inline uint64_t smix64(uint64_t x) noexcept {
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
    return x ^ (x >> 31);
}

inline void hash_combine(uint64_t& h, uint64_t v) noexcept {
    h = smix64(h ^ smix64(v));
}

// Canonical card hash ignoring `sort_key` (which only breaks StableShuffle ties).
inline uint64_t hash_card_canonical(const CardInstance& c) noexcept {
    const uint64_t w0 =
        (static_cast<uint64_t>(static_cast<uint16_t>(c.id))) |
        (static_cast<uint64_t>(static_cast<uint8_t>(c.cost_override)) << 16) |
        (static_cast<uint64_t>(static_cast<uint8_t>(c.cost_delta_turn)) << 24) |
        (static_cast<uint64_t>(static_cast<uint8_t>(c.cost_delta_until_played)) << 32) |
        (static_cast<uint64_t>(c.flags) << 40) |
        (static_cast<uint64_t>(c.enchant_id) << 48) |
        (static_cast<uint64_t>(c.enchant_amt) << 56);
    const uint64_t w1 =
        (static_cast<uint64_t>(c.enchant_flags)) |
        (static_cast<uint64_t>(c.afflictions) << 8) |
        (static_cast<uint64_t>(static_cast<uint16_t>(c.misc)) << 16) |
        (static_cast<uint64_t>(static_cast<uint16_t>(c.enchant_extra)) << 32) |
        (static_cast<uint64_t>(c.cost_override_base_cnt) << 48) |
        (static_cast<uint64_t>(static_cast<uint8_t>(c.cost_delta_combat)) << 56);
    const uint64_t w2 = static_cast<uint64_t>(c.star_free_flags);
    return smix64(w0 ^ smix64(w1 ^ 0x517CC1B727220A95ULL) ^ smix64(w2 ^ 0x9E3779B97F4A7C15ULL));
}

inline bool card_canonical_eq(const CardInstance& a, const CardInstance& b) noexcept {
    return a.id == b.id &&
           a.cost_override == b.cost_override &&
           a.cost_override_base_cnt == b.cost_override_base_cnt &&
           a.cost_delta_turn == b.cost_delta_turn &&
           a.cost_delta_until_played == b.cost_delta_until_played &&
           a.cost_delta_combat == b.cost_delta_combat &&
           a.flags == b.flags &&
           a.star_free_flags == b.star_free_flags &&
           a.enchant_id == b.enchant_id &&
           a.enchant_amt == b.enchant_amt &&
           a.enchant_flags == b.enchant_flags &&
           a.afflictions == b.afflictions &&
           a.misc == b.misc &&
           a.enchant_extra == b.enchant_extra;
}

// Order-independent multiset hash (both sum and xor of mixed item hashes -> duplicate-safe!).
inline uint64_t hash_pile_multiset(const CardInstance* cards, uint8_t count) noexcept {
    uint64_t sum_acc = 0;
    uint64_t xor_acc = 0;
    for (int i = 0; i < count; ++i) {
        const uint64_t ch = hash_card_canonical(cards[i]);
        sum_acc += ch;
        xor_acc ^= smix64(ch ^ 0xD6E8FEB86659FD93ULL);
    }
    return smix64((static_cast<uint64_t>(count) << 48) ^ sum_acc ^ smix64(xor_acc));
}

// Order-sensitive sequence hash (used for `draw` pile within a determinized world).
inline uint64_t hash_pile_ordered(const CardInstance* cards, uint8_t count) noexcept {
    uint64_t h = smix64(static_cast<uint64_t>(count) ^ 0xA0761D6478BD642FULL);
    for (int i = 0; i < count; ++i) {
        h = smix64(h ^ hash_card_canonical(cards[i]) ^ (static_cast<uint64_t>(i + 1) * 0x9E3779B97F4A7C15ULL));
    }
    return h;
}

// Order-independent hash of PowerMap (PowerMap::slots order can differ between equivalent paths).
inline uint64_t hash_power_map(const PowerMap& pm) noexcept {
    uint64_t sum_acc = 0;
    uint64_t xor_acc = 0;
    uint32_t nz = 0;
    for (int i = 0; i < pm.count; ++i) {
        const PowerSlot& ps = pm.slots[i];
        if (ps.id == PowerId::NONE || ps.amount == 0) continue;
        nz++;
        const uint64_t w =
            static_cast<uint64_t>(static_cast<uint16_t>(ps.id)) |
            (static_cast<uint64_t>(static_cast<uint16_t>(ps.amount)) << 16) |
            (static_cast<uint64_t>(ps.skip_next_tick) << 32);
        const uint64_t ph = smix64(w ^ 0xE7037ED1A0B428DBULL);
        sum_acc += ph;
        xor_acc ^= smix64(ph ^ 0x8EBC6AF09C88C6E3ULL);
    }
    return smix64((static_cast<uint64_t>(nz) << 48) ^ sum_acc ^ smix64(xor_acc));
}

inline int32_t sum_alive_enemy_hp(const CombatState& s) noexcept {
    int32_t tot = 0;
    for (int i = 0; i < s.num_enemies && i < MAX_ENEMIES; ++i) {
        if (s.enemies[i].alive) tot += static_cast<int32_t>(s.enemies[i].hp);
    }
    return tot;
}

inline int32_t sum_alive_enemy_hp_and_block(const CombatState& s) noexcept {
    int32_t tot = 0;
    for (int i = 0; i < s.num_enemies && i < MAX_ENEMIES; ++i) {
        if (s.enemies[i].alive) {
            tot += static_cast<int32_t>(s.enemies[i].hp) + static_cast<int32_t>(s.enemies[i].block);
        }
    }
    return tot;
}

inline int count_targetable_alive_enemies(const CombatState& s) noexcept {
    int c = 0;
    for (int i = 0; i < s.num_enemies && i < MAX_ENEMIES; ++i) {
        if (s.enemies[i].alive && !(s.enemies[i].flags & EF_REVIVING)) c++;
    }
    return c;
}

inline uint64_t hash_combat_enemies(const CombatState& s) noexcept {
    uint64_t h = smix64(static_cast<uint64_t>(s.num_enemies) ^ 0x589965CC75374CC3ULL);
    for (int i = 0; i < s.num_enemies && i < MAX_ENEMIES; ++i) {
        const EnemyState& e = s.enemies[i];
        const uint64_t e0 =
            static_cast<uint64_t>(static_cast<uint16_t>(e.id)) |
            (static_cast<uint64_t>(e.alive) << 16) |
            (static_cast<uint64_t>(e.move_state) << 24) |
            (static_cast<uint64_t>(e.intent_type) << 32) |
            (static_cast<uint64_t>(e.stunned) << 40) |
            (static_cast<uint64_t>(e.hit_this_turn) << 48) |
            (static_cast<uint64_t>(e.phase) << 56);
        const uint64_t e1 =
            static_cast<uint64_t>(static_cast<uint16_t>(e.hp)) |
            (static_cast<uint64_t>(static_cast<uint16_t>(e.max_hp)) << 16) |
            (static_cast<uint64_t>(static_cast<uint16_t>(e.block)) << 32) |
            (static_cast<uint64_t>(static_cast<uint16_t>(e.intent_dmg)) << 48);
        const uint64_t e2 =
            static_cast<uint64_t>(e.flags) |
            (static_cast<uint64_t>(e.flags2) << 8) |
            (static_cast<uint64_t>(e.counter) << 16) |
            (static_cast<uint64_t>(e.revive_timer) << 24) |
            (static_cast<uint64_t>(e.intent_hits) << 32) |
            (static_cast<uint64_t>(static_cast<uint16_t>(e.hp_lost_this_turn)) << 40) |
            (static_cast<uint64_t>(e.turn_order) << 56);
        const uint64_t e3 =
            static_cast<uint64_t>(static_cast<uint16_t>(e.saved_steam_dmg)) |
            (static_cast<uint64_t>(static_cast<uint16_t>(e.stolen_stat)) << 16) |
            (static_cast<uint64_t>(e.slot_idx) << 32) |
            (static_cast<uint64_t>(e.impaled_arrows) << 40) |
            (static_cast<uint64_t>(e.impaled_hit_ctr) << 48) |
            (static_cast<uint64_t>(e.atk_hits_taken_turn) << 56);
        hash_combine(h, e0);
        hash_combine(h, e1);
        hash_combine(h, e2);
        hash_combine(h, e3);
        if (e.alive || (e.flags & (EF_REVIVING | EF_ABOUT_TO_BLOW))) {
            hash_combine(h, hash_power_map(e.powers));
            if (e.stolen_card.id != CardId::NONE) {
                hash_combine(h, hash_card_canonical(e.stolen_card));
            }
        }
    }
    return h;
}

// Full canonical within-world combat state hash (for Zobrist DAG TT & TurnBeam).
// Includes round_num, cards_played_turn, potions_used_combat -> monotone DAG rank!
inline uint64_t hash_combat_state_full(const RunState& r) noexcept {
    const CombatState& s = r.combat;
    const PlayerState& p = s.player;
    uint64_t h = 0x243F6A8885A308D3ULL;

    const uint64_t meta_w =
        static_cast<uint64_t>(r.phase) |
        (static_cast<uint64_t>(r.done) << 8) |
        (static_cast<uint64_t>(r.won) << 16) |
        (static_cast<uint64_t>(r.act) << 24) |
        (static_cast<uint64_t>(r.boss_stage) << 32) |
        (static_cast<uint64_t>(s.round_num) << 40) |
        (static_cast<uint64_t>(static_cast<uint16_t>(r.gold)) << 48);
    hash_combine(h, meta_w);

    const uint64_t p0 =
        static_cast<uint64_t>(static_cast<uint16_t>(p.hp)) |
        (static_cast<uint64_t>(static_cast<uint16_t>(p.max_hp)) << 16) |
        (static_cast<uint64_t>(static_cast<uint16_t>(p.block)) << 32) |
        (static_cast<uint64_t>(static_cast<uint8_t>(p.energy)) << 48) |
        (static_cast<uint64_t>(static_cast<uint8_t>(p.max_energy)) << 56);
    const uint64_t p1 =
        static_cast<uint64_t>(p.cards_played_turn) |
        (static_cast<uint64_t>(p.attacks_played_turn) << 16) |
        (static_cast<uint64_t>(p.times_damaged_combat) << 32) |
        (static_cast<uint64_t>(p.hp_lost_dmg_turn) << 48);
    const uint64_t p2 =
        static_cast<uint64_t>(p.exhausted_this_turn) |
        (static_cast<uint64_t>(p.lost_hp_this_turn) << 8) |
        (static_cast<uint64_t>(p.block_cards_this_turn) << 16) |
        (static_cast<uint64_t>(p.juggling_attacks) << 24) |
        (static_cast<uint64_t>(p.bound_played_turn) << 32) |
        (static_cast<uint64_t>(p.bound_cards_remaining) << 40) |
        (static_cast<uint64_t>(p.skills_played_turn) << 48) |
        (static_cast<uint64_t>(p.withering_counter) << 56);
    const uint64_t p3 =
        static_cast<uint64_t>(p.relic_flags) |
        (static_cast<uint64_t>(p.relic_flags2) << 16) |
        (static_cast<uint64_t>(p.nunchaku_ctr) << 24) |
        (static_cast<uint64_t>(p.pen_nib_ctr) << 32) |
        (static_cast<uint64_t>(p.happy_flower_ctr) << 40) |
        (static_cast<uint64_t>(p.tuning_fork_ctr) << 48) |
        (static_cast<uint64_t>(p.iron_club_ctr) << 56);
    const uint64_t p4 =
        static_cast<uint64_t>(p.kusarigama_ctr) |
        (static_cast<uint64_t>(p.rainbow_mask_turn) << 8) |
        (static_cast<uint64_t>(p.joss_paper_ctr) << 16) |
        (static_cast<uint64_t>(p.potions_used_combat) << 24) |
        (static_cast<uint64_t>(p.potions_held_count) << 32) |
        (static_cast<uint64_t>(p.soldiers_stew_stacks) << 40) |
        (static_cast<uint64_t>(p.next_turn_block) << 48) |
        (static_cast<uint64_t>(static_cast<uint8_t>(p.facing_enemy)) << 56);
    const uint64_t p5 =
        static_cast<uint64_t>(p.art_of_war_ready) |
        (static_cast<uint64_t>(p.pocketwatch_ready) << 8) |
        (static_cast<uint64_t>(p.pendulum_ctr) << 16) |
        (static_cast<uint64_t>(static_cast<uint8_t>(p.tender_lost_turn)) << 24) |
        (static_cast<uint64_t>(p.aeonglass_intensity) << 32) |
        (static_cast<uint64_t>(p.stars) << 40) |
        (static_cast<uint64_t>(s.seal_gold_spent) << 48) |
        (static_cast<uint64_t>(s.choice.mode) << 56);
    const uint64_t p6 =
        static_cast<uint64_t>(p.paels_legion_cd) |
        (static_cast<uint64_t>(p.pollinous_core_ctr) << 8) |
        (static_cast<uint64_t>(s.debt_gold_lost) << 16) |
        (static_cast<uint64_t>(p.fake_happy_flower_ctr) << 32) |
        (static_cast<uint64_t>(p.manual_cards_played_turn) << 40) |
        (static_cast<uint64_t>(p.cards_played_combat) << 48) |
        (static_cast<uint64_t>(s.turn_start_stage) << 56);
    const uint64_t p7 =
        static_cast<uint64_t>(p.history_last_atk_packed) |
        (static_cast<uint64_t>(s.hand_of_greed_gold) << 16) |
        (static_cast<uint64_t>(p.crimson_self_dmg) << 32) |
        (static_cast<uint64_t>(p.inferno_self_dmg) << 40) |
        (static_cast<uint64_t>(s.turn_start_extra_turn) << 48) |
        (static_cast<uint64_t>(s.turn_start_tot_draw) << 56);
    hash_combine(h, p0);
    hash_combine(h, p1);
    hash_combine(h, p6);
    hash_combine(h, p7);
    hash_combine(h, p2);
    hash_combine(h, p3);
    hash_combine(h, p4);
    hash_combine(h, p5);

    uint64_t pot_w = 0;
    for (int i = 0; i < MAX_POTIONS; ++i) {
        pot_w = smix64(pot_w ^ (static_cast<uint64_t>(static_cast<uint16_t>(p.potions[i])) + static_cast<uint64_t>(i) * 131ULL));
    }
    hash_combine(h, pot_w);
    hash_combine(h, hash_power_map(p.powers));
    hash_combine(h, hash_pile_multiset(p.hand.cards, p.hand.count));
    hash_combine(h, hash_pile_ordered(p.draw.cards, p.draw.count));
    hash_combine(h, hash_pile_multiset(p.discard.cards, p.discard.count));
    hash_combine(h, hash_pile_multiset(p.exhaust.cards, p.exhaust.count));
    hash_combine(h, hash_combat_enemies(s));
    if (p.character == CHAR_SILENT || p.nightmare_count > 0 || p.shivs_played_turn > 0 || p.cards_drawn_combat > 0) {
        const uint64_t psil =
            static_cast<uint64_t>(p.silent_relic_mask) |
            (static_cast<uint64_t>(p.cards_drawn_combat) << 16) |
            (static_cast<uint64_t>(p.shivs_played_turn) << 32) |
            (static_cast<uint64_t>(p.discards_this_turn) << 40) |
            (static_cast<uint64_t>(p.sly_triggered_turn) << 48) |
            (static_cast<uint64_t>(p.nightmare_count) << 56);
        hash_combine(h, psil);
        for (int ni = 0; ni < p.nightmare_count && ni < MAX_NIGHTMARE_SLOTS; ++ni) {
            hash_combine(h, hash_card_canonical(p.nightmare_slots[ni].card) ^ (static_cast<uint64_t>(p.nightmare_slots[ni].copies) << 56));
        }
    }
    if (p.character == CHAR_FOOL || p.arrow_slots_total > 0 || p.orb_slot_count > 0 || p.showoff_count > 0) {
        // At normal decision points (CHOICE_NONE), only melody presence (wah>0, cho>0, ki>0) affects future plays;
        // omit raw first_*_ordinal so transposed melody orders merge cleanly in the TT!
        const uint16_t ep_bit = static_cast<uint16_t>(1u << std::min<uint8_t>(15, p.melody_reset_epoch));
        const uint8_t mel_bits = static_cast<uint8_t>(
            (p.wah_started_turn > 0 ? 1u : 0u) |
            (p.cho_started_turn > 0 ? 2u : 0u) |
            (p.ki_started_turn > 0 ? 4u : 0u) |
            ((p.lullaby_paid_mask & ep_bit) ? 8u : 0u) |
            ((p.baton_paid_mask & ep_bit) ? 16u : 0u));
        const uint64_t pf0 =
            static_cast<uint64_t>(p.fool_relic_mask) |
            (static_cast<uint64_t>(p.arrow_slots_total) << 16) |
            (static_cast<uint64_t>(p.arrow_slots_avail) << 24) |
            (static_cast<uint64_t>(p.sadness_generated_combat) << 32) |
            (static_cast<uint64_t>(mel_bits) << 48) |
            (static_cast<uint64_t>(p.ennui_sadness_amt) << 56);
        const uint64_t pf1 =
            static_cast<uint64_t>(p.fool_turn_flags) |
            (static_cast<uint64_t>(p.encore_played_since) << 8) |
            (static_cast<uint64_t>(p.showoff_count) << 16) |
            (static_cast<uint64_t>(p.orb_slot_count) << 24) |
            (static_cast<uint64_t>(p.orb_count) << 32);
        hash_combine(h, pf0);
        hash_combine(h, pf1);
        if (s.choice.mode != CHOICE_NONE) {
            const uint64_t pf_ch =
                static_cast<uint64_t>(p.melody_play_ordinal) |
                (static_cast<uint64_t>(p.first_wah_ordinal) << 16) |
                (static_cast<uint64_t>(p.first_cho_ordinal) << 32) |
                (static_cast<uint64_t>(p.first_ki_ordinal) << 48);
            hash_combine(h, pf_ch ^ (static_cast<uint64_t>(s.choice.pending_melody_snap) << 56));
        }
        for (int si = 0; si < p.showoff_count && si < MAX_SHOWOFF_SLOTS; ++si) {
            const uint64_t sw = static_cast<uint64_t>(p.showoff_slots[si].deck_slot) |
                                (static_cast<uint64_t>(p.showoff_slots[si].aim_inc) << 8) |
                                (static_cast<uint64_t>(p.showoff_slots[si].card_sort_key) << 16);
            hash_combine(h, sw ^ 0x3C6EF372FE94F82BULL);
        }
        for (int oi = 0; oi < p.orb_count && oi < MAX_ORBS; ++oi) {
            const uint64_t ow = static_cast<uint64_t>(p.orbs[oi].type) |
                                (static_cast<uint64_t>(static_cast<uint16_t>(p.orbs[oi].charge)) << 8);
            hash_combine(h, ow ^ (static_cast<uint64_t>(oi + 1) * 0x517CC1B727220A95ULL));
        }
    }
    if (p.wuppy_max_hp > 0 || p.wuppy_hp > 0) {
        const uint64_t pw = static_cast<uint64_t>(static_cast<uint16_t>(p.wuppy_hp)) |
                           (static_cast<uint64_t>(static_cast<uint16_t>(p.wuppy_max_hp)) << 16);
        hash_combine(h, pw ^ 0xA54FF53A5F1D36F1ULL);
    }
    if (p.character == CHAR_NECROBINDER || p.osty_ever_summoned || p.osty_alive || p.necro_relic_mask != 0 ||
        p.necro_turn_flags != 0 || p.ethereal_played_combat > 0 || p.osty_attacks_turn > 0 ||
        s.eidolon_rem_cnt > 0 || s.eidolon_fin_cnt > 0 || p.powers.get(PowerId::LETHALITY_POWER) > 0) {
        const uint64_t pn0 =
            static_cast<uint64_t>(p.necro_relic_mask) |
            (static_cast<uint64_t>(static_cast<uint16_t>(p.osty_hp)) << 16) |
            (static_cast<uint64_t>(static_cast<uint16_t>(p.osty_max_hp)) << 32) |
            (static_cast<uint64_t>(p.osty_alive) << 48) |
            (static_cast<uint64_t>(p.osty_ever_summoned) << 56);
        const uint64_t pn1 =
            static_cast<uint64_t>(p.osty_attacks_turn) |
            (static_cast<uint64_t>(p.necro_turn_flags) << 8) |
            (static_cast<uint64_t>(p.ethereal_played_combat) << 16) |
            (static_cast<uint64_t>(p.non_initial_draws_turn) << 24) |
            (static_cast<uint64_t>(p.attacks_started_turn) << 32) |
            (static_cast<uint64_t>(s.eidolon_rem_cnt) << 40) |
            (static_cast<uint64_t>(s.eidolon_fin_cnt) << 48);
        hash_combine(h, pn0 ^ 0x6A09E667F3BCC908ULL);
        hash_combine(h, pn1 ^ 0xBB67AE8584CAA73BULL);
        for (int fi = 0; fi < s.eidolon_fin_cnt && fi < 4; ++fi) {
            const auto& ef = s.eidolon_fin_stack[fi];
            const uint64_t fw = hash_card_canonical(ef.card) ^
                                (static_cast<uint64_t>(ef.rem_cnt) << 48) ^
                                (static_cast<uint64_t>(ef.replays_left) << 56);
            hash_combine(h, fw ^ (static_cast<uint64_t>(fi + 1) * 0x3C6EF372FE94F82BULL));
        }
        for (int ek = 0; ek < s.eidolon_rem_cnt && ek < MAX_PILE; ++ek) {
            const uint64_t ew = static_cast<uint64_t>(s.eidolon_rem_keys[ek]) |
                                (static_cast<uint64_t>(static_cast<uint16_t>(s.eidolon_rem_ids[ek])) << 16);
            hash_combine(h, ew ^ (static_cast<uint64_t>(ek + 1) * 0x9E3779B97F4A7C15ULL));
        }
    }
    if (p.character == CHAR_REGENT || p.regent_relic_mask != 0 || p.stars > 0 ||
        p.stars_gained_turn > 0 || p.stars_spent_turn > 0 || p.cards_generated_combat > 0 ||
        p.regent_turn_flags != 0 || p.void_form_played_turn > 0 ||
        p.orbit_inst_cnt > 0 || p.monologue_inst_cnt > 0) {
        const uint64_t pr0 =
            static_cast<uint64_t>(p.regent_relic_mask) |
            (static_cast<uint64_t>(p.galactic_dust_ctr) << 16) |
            (static_cast<uint64_t>(p.stars_gained_turn) << 24) |
            (static_cast<uint64_t>(p.stars_spent_turn) << 32) |
            (static_cast<uint64_t>(p.cards_generated_combat) << 40) |
            (static_cast<uint64_t>(p.regent_turn_flags) << 48) |
            (static_cast<uint64_t>(p.void_form_played_turn) << 56);
        const uint64_t pr1 =
            static_cast<uint64_t>(p.orbit_inst_cnt) |
            (static_cast<uint64_t>(p.orbit_inst_spent[0]) << 8) |
            (static_cast<uint64_t>(p.orbit_inst_spent[1]) << 16) |
            (static_cast<uint64_t>(p.orbit_inst_spent[2]) << 24) |
            (static_cast<uint64_t>(p.orbit_inst_spent[3]) << 32) |
            (static_cast<uint64_t>(p.monologue_inst_cnt) << 40) |
            (static_cast<uint64_t>(p.monologue_inst_applied[0]) << 48) |
            (static_cast<uint64_t>(p.monologue_inst_applied[1]) << 56);
        const uint64_t pr2 =
            static_cast<uint64_t>(p.monologue_inst_applied[2]) |
            (static_cast<uint64_t>(p.monologue_inst_applied[3]) << 8) |
            (static_cast<uint64_t>(p.forge_total_combat) << 16) |
            (static_cast<uint64_t>(s.turn_start_draw_n) << 32);
        hash_combine(h, pr0 ^ 0x510E527FADE682D1ULL);
        hash_combine(h, pr1 ^ 0x9B05688C2B3E6C1FULL);
        hash_combine(h, pr2 ^ 0x1F83D9ABFB41BD6BULL);
    }
    if (p.character == CHAR_DEFECT || p.defect_relic_mask != 0 || p.defect_turn_flags != 0 ||
        p.metronome_orbs_channeled > 0 || p.lightning_channeled_combat > 0 ||
        p.energy_spent_turn > 0 || p.first_in_series_plays_turn > 0 ||
        p.feral_zero_atks_turn > 0 || p.status_drawn_turn > 0 || p.orbs_channeled_combat > 0) {
        const uint64_t pd0 =
            static_cast<uint64_t>(p.defect_relic_mask) |
            (static_cast<uint64_t>(p.defect_turn_flags) << 16) |
            (static_cast<uint64_t>(p.metronome_orbs_channeled) << 24) |
            (static_cast<uint64_t>(p.lightning_channeled_combat) << 32) |
            (static_cast<uint64_t>(p.energy_spent_turn) << 40) |
            (static_cast<uint64_t>(p.first_in_series_plays_turn) << 48) |
            (static_cast<uint64_t>(p.feral_zero_atks_turn) << 56);
        const uint64_t pd1 =
            static_cast<uint64_t>(p.status_drawn_turn) |
            (static_cast<uint64_t>(p.orbs_channeled_combat) << 8);
        hash_combine(h, pd0 ^ 0x5BE0CD19137E2179ULL);
        hash_combine(h, pd1 ^ 0xA54FF53A5F1D36F1ULL);
    }
    return h;
}

// Canonical (hand_multiset, ordered_draw, discard_multiset) hash for Infinite-Loop Detector.
// Draw pile MUST be ordered so a cycle that relies on a specific top-of-draw order is genuinely repeatable!
inline uint64_t hash_loop_piles(const CombatState& s) noexcept {
    uint64_t h = hash_pile_multiset(s.player.hand.cards, s.player.hand.count);
    hash_combine(h, hash_pile_ordered(s.player.draw.cards, s.player.draw.count));
    hash_combine(h, hash_pile_multiset(s.player.discard.cards, s.player.discard.count));
    return h;
}

// Fast canonical hash for 1-Turn Deterministic Lethal Solver (draw never changes in lethal DFS).
inline uint64_t hash_lethal_state(const CombatState& s) noexcept {
    const PlayerState& p = s.player;
    uint64_t h = 0x13198A2E03707344ULL;
    const uint64_t p0 =
        static_cast<uint64_t>(static_cast<uint16_t>(p.hp)) |
        (static_cast<uint64_t>(static_cast<uint16_t>(p.max_hp)) << 16) |
        (static_cast<uint64_t>(static_cast<uint16_t>(p.block)) << 32) |
        (static_cast<uint64_t>(static_cast<uint8_t>(p.energy)) << 48) |
        (static_cast<uint64_t>(p.cards_played_turn & 0xFFu) << 56);
    const uint64_t p1 =
        static_cast<uint64_t>(p.attacks_played_turn & 0xFFu) |
        (static_cast<uint64_t>(p.skills_played_turn) << 8) |
        (static_cast<uint64_t>(p.bound_played_turn) << 16) |
        (static_cast<uint64_t>(p.juggling_attacks) << 24) |
        (static_cast<uint64_t>(p.lost_hp_this_turn) << 32) |
        (static_cast<uint64_t>(p.exhausted_this_turn) << 40) |
        (static_cast<uint64_t>(p.nunchaku_ctr) << 48) |
        (static_cast<uint64_t>(p.pen_nib_ctr) << 56);
    const uint64_t p2 =
        static_cast<uint64_t>(p.relic_flags) |
        (static_cast<uint64_t>(p.relic_flags2) << 16) |
        (static_cast<uint64_t>(p.tuning_fork_ctr) << 24) |
        (static_cast<uint64_t>(p.iron_club_ctr) << 32) |
        (static_cast<uint64_t>(p.kusarigama_ctr) << 40) |
        (static_cast<uint64_t>(p.rainbow_mask_turn) << 48) |
        (static_cast<uint64_t>(p.withering_counter) << 56);
    const uint64_t p3 =
        static_cast<uint64_t>(p.paels_legion_cd) |
        (static_cast<uint64_t>(p.manual_cards_played_turn) << 8) |
        (static_cast<uint64_t>(static_cast<uint8_t>(p.facing_enemy)) << 16) |
        (static_cast<uint64_t>(p.draw.count) << 24) |
        (static_cast<uint64_t>(p.stars) << 32);
    hash_combine(h, p0);
    hash_combine(h, p1);
    hash_combine(h, p2);
    hash_combine(h, p3);
    hash_combine(h, hash_power_map(p.powers));
    hash_combine(h, hash_pile_multiset(p.hand.cards, p.hand.count));
    hash_combine(h, hash_pile_multiset(p.discard.cards, p.discard.count));
    hash_combine(h, hash_pile_multiset(p.exhaust.cards, p.exhaust.count));
    hash_combine(h, hash_combat_enemies(s));
    if (p.character == CHAR_SILENT || p.nightmare_count > 0 || p.shivs_played_turn > 0 || p.cards_drawn_combat > 0) {
        const uint64_t psil =
            static_cast<uint64_t>(p.silent_relic_mask) |
            (static_cast<uint64_t>(p.cards_drawn_combat) << 16) |
            (static_cast<uint64_t>(p.shivs_played_turn) << 32) |
            (static_cast<uint64_t>(p.discards_this_turn) << 40) |
            (static_cast<uint64_t>(p.sly_triggered_turn) << 48) |
            (static_cast<uint64_t>(p.nightmare_count) << 56);
        hash_combine(h, psil);
        for (int ni = 0; ni < p.nightmare_count && ni < MAX_NIGHTMARE_SLOTS; ++ni) {
            hash_combine(h, hash_card_canonical(p.nightmare_slots[ni].card) ^ (static_cast<uint64_t>(p.nightmare_slots[ni].copies) << 56));
        }
    }
    if (p.character == CHAR_FOOL || p.arrow_slots_total > 0 || p.orb_slot_count > 0 || p.showoff_count > 0) {
        // At normal decision points (CHOICE_NONE), only melody presence (wah>0, cho>0, ki>0) affects future plays;
        // omit raw first_*_ordinal so transposed melody orders merge cleanly in the TT!
        const uint16_t ep_bit = static_cast<uint16_t>(1u << std::min<uint8_t>(15, p.melody_reset_epoch));
        const uint8_t mel_bits = static_cast<uint8_t>(
            (p.wah_started_turn > 0 ? 1u : 0u) |
            (p.cho_started_turn > 0 ? 2u : 0u) |
            (p.ki_started_turn > 0 ? 4u : 0u) |
            ((p.lullaby_paid_mask & ep_bit) ? 8u : 0u) |
            ((p.baton_paid_mask & ep_bit) ? 16u : 0u));
        const uint64_t pf0 =
            static_cast<uint64_t>(p.fool_relic_mask) |
            (static_cast<uint64_t>(p.arrow_slots_total) << 16) |
            (static_cast<uint64_t>(p.arrow_slots_avail) << 24) |
            (static_cast<uint64_t>(p.sadness_generated_combat) << 32) |
            (static_cast<uint64_t>(mel_bits) << 48) |
            (static_cast<uint64_t>(p.ennui_sadness_amt) << 56);
        const uint64_t pf1 =
            static_cast<uint64_t>(p.fool_turn_flags) |
            (static_cast<uint64_t>(p.encore_played_since) << 8) |
            (static_cast<uint64_t>(p.showoff_count) << 16) |
            (static_cast<uint64_t>(p.orb_slot_count) << 24) |
            (static_cast<uint64_t>(p.orb_count) << 32);
        hash_combine(h, pf0);
        hash_combine(h, pf1);
        if (s.choice.mode != CHOICE_NONE) {
            const uint64_t pf_ch =
                static_cast<uint64_t>(p.melody_play_ordinal) |
                (static_cast<uint64_t>(p.first_wah_ordinal) << 16) |
                (static_cast<uint64_t>(p.first_cho_ordinal) << 32) |
                (static_cast<uint64_t>(p.first_ki_ordinal) << 48);
            hash_combine(h, pf_ch ^ (static_cast<uint64_t>(s.choice.pending_melody_snap) << 56));
        }
        for (int si = 0; si < p.showoff_count && si < MAX_SHOWOFF_SLOTS; ++si) {
            const uint64_t sw = static_cast<uint64_t>(p.showoff_slots[si].deck_slot) |
                                (static_cast<uint64_t>(p.showoff_slots[si].aim_inc) << 8) |
                                (static_cast<uint64_t>(p.showoff_slots[si].card_sort_key) << 16);
            hash_combine(h, sw ^ 0x3C6EF372FE94F82BULL);
        }
        for (int oi = 0; oi < p.orb_count && oi < MAX_ORBS; ++oi) {
            const uint64_t ow = static_cast<uint64_t>(p.orbs[oi].type) |
                                (static_cast<uint64_t>(static_cast<uint16_t>(p.orbs[oi].charge)) << 8);
            hash_combine(h, ow ^ (static_cast<uint64_t>(oi + 1) * 0x517CC1B727220A95ULL));
        }
    }
    if (p.wuppy_max_hp > 0 || p.wuppy_hp > 0) {
        const uint64_t pw = static_cast<uint64_t>(static_cast<uint16_t>(p.wuppy_hp)) |
                           (static_cast<uint64_t>(static_cast<uint16_t>(p.wuppy_max_hp)) << 16);
        hash_combine(h, pw ^ 0xA54FF53A5F1D36F1ULL);
    }
    if (p.character == CHAR_NECROBINDER || p.osty_ever_summoned || p.osty_alive || p.necro_relic_mask != 0 ||
        p.necro_turn_flags != 0 || p.ethereal_played_combat > 0 || p.osty_attacks_turn > 0 ||
        s.eidolon_rem_cnt > 0 || s.eidolon_fin_cnt > 0 || p.powers.get(PowerId::LETHALITY_POWER) > 0) {
        const uint64_t pn0 =
            static_cast<uint64_t>(p.necro_relic_mask) |
            (static_cast<uint64_t>(static_cast<uint16_t>(p.osty_hp)) << 16) |
            (static_cast<uint64_t>(static_cast<uint16_t>(p.osty_max_hp)) << 32) |
            (static_cast<uint64_t>(p.osty_alive) << 48) |
            (static_cast<uint64_t>(p.osty_ever_summoned) << 56);
        const uint64_t pn1 =
            static_cast<uint64_t>(p.osty_attacks_turn) |
            (static_cast<uint64_t>(p.necro_turn_flags) << 8) |
            (static_cast<uint64_t>(p.ethereal_played_combat) << 16) |
            (static_cast<uint64_t>(p.non_initial_draws_turn) << 24) |
            (static_cast<uint64_t>(p.attacks_started_turn) << 32) |
            (static_cast<uint64_t>(s.eidolon_rem_cnt) << 40) |
            (static_cast<uint64_t>(s.eidolon_fin_cnt) << 48);
        hash_combine(h, pn0 ^ 0x6A09E667F3BCC908ULL);
        hash_combine(h, pn1 ^ 0xBB67AE8584CAA73BULL);
        for (int fi = 0; fi < s.eidolon_fin_cnt && fi < 4; ++fi) {
            const auto& ef = s.eidolon_fin_stack[fi];
            const uint64_t fw = hash_card_canonical(ef.card) ^
                                (static_cast<uint64_t>(ef.rem_cnt) << 48) ^
                                (static_cast<uint64_t>(ef.replays_left) << 56);
            hash_combine(h, fw ^ (static_cast<uint64_t>(fi + 1) * 0x3C6EF372FE94F82BULL));
        }
        for (int ek = 0; ek < s.eidolon_rem_cnt && ek < MAX_PILE; ++ek) {
            const uint64_t ew = static_cast<uint64_t>(s.eidolon_rem_keys[ek]) |
                                (static_cast<uint64_t>(static_cast<uint16_t>(s.eidolon_rem_ids[ek])) << 16);
            hash_combine(h, ew ^ (static_cast<uint64_t>(ek + 1) * 0x9E3779B97F4A7C15ULL));
        }
    }
    if (p.character == CHAR_REGENT || p.regent_relic_mask != 0 || p.stars > 0 ||
        p.stars_gained_turn > 0 || p.stars_spent_turn > 0 || p.cards_generated_combat > 0 ||
        p.regent_turn_flags != 0 || p.void_form_played_turn > 0 ||
        p.orbit_inst_cnt > 0 || p.monologue_inst_cnt > 0) {
        const uint64_t pr0 =
            static_cast<uint64_t>(p.regent_relic_mask) |
            (static_cast<uint64_t>(p.galactic_dust_ctr) << 16) |
            (static_cast<uint64_t>(p.stars_gained_turn) << 24) |
            (static_cast<uint64_t>(p.stars_spent_turn) << 32) |
            (static_cast<uint64_t>(p.cards_generated_combat) << 40) |
            (static_cast<uint64_t>(p.regent_turn_flags) << 48) |
            (static_cast<uint64_t>(p.void_form_played_turn) << 56);
        const uint64_t pr1 =
            static_cast<uint64_t>(p.orbit_inst_cnt) |
            (static_cast<uint64_t>(p.orbit_inst_spent[0]) << 8) |
            (static_cast<uint64_t>(p.orbit_inst_spent[1]) << 16) |
            (static_cast<uint64_t>(p.orbit_inst_spent[2]) << 24) |
            (static_cast<uint64_t>(p.orbit_inst_spent[3]) << 32) |
            (static_cast<uint64_t>(p.monologue_inst_cnt) << 40) |
            (static_cast<uint64_t>(p.monologue_inst_applied[0]) << 48) |
            (static_cast<uint64_t>(p.monologue_inst_applied[1]) << 56);
        const uint64_t pr2 =
            static_cast<uint64_t>(p.monologue_inst_applied[2]) |
            (static_cast<uint64_t>(p.monologue_inst_applied[3]) << 8) |
            (static_cast<uint64_t>(p.forge_total_combat) << 16) |
            (static_cast<uint64_t>(s.turn_start_draw_n) << 32);
        hash_combine(h, pr0 ^ 0x510E527FADE682D1ULL);
        hash_combine(h, pr1 ^ 0x9B05688C2B3E6C1FULL);
        hash_combine(h, pr2 ^ 0x1F83D9ABFB41BD6BULL);
    }
    if (p.character == CHAR_DEFECT || p.defect_relic_mask != 0 || p.defect_turn_flags != 0 ||
        p.metronome_orbs_channeled > 0 || p.lightning_channeled_combat > 0 ||
        p.energy_spent_turn > 0 || p.first_in_series_plays_turn > 0 ||
        p.feral_zero_atks_turn > 0 || p.status_drawn_turn > 0 || p.orbs_channeled_combat > 0) {
        const uint64_t pd0 =
            static_cast<uint64_t>(p.defect_relic_mask) |
            (static_cast<uint64_t>(p.defect_turn_flags) << 16) |
            (static_cast<uint64_t>(p.metronome_orbs_channeled) << 24) |
            (static_cast<uint64_t>(p.lightning_channeled_combat) << 32) |
            (static_cast<uint64_t>(p.energy_spent_turn) << 40) |
            (static_cast<uint64_t>(p.first_in_series_plays_turn) << 48) |
            (static_cast<uint64_t>(p.feral_zero_atks_turn) << 56);
        const uint64_t pd1 =
            static_cast<uint64_t>(p.status_drawn_turn) |
            (static_cast<uint64_t>(p.orbs_channeled_combat) << 8);
        hash_combine(h, pd0 ^ 0x5BE0CD19137E2179ULL);
        hash_combine(h, pd1 ^ 0xA54FF53A5F1D36F1ULL);
    }
    return h;
}

// ============================================================================
// Anti-Infinite Mechanic Detector (STS2 v0.114.0 exact powers & relics)
// ============================================================================
inline bool has_anti_infinite_mechanic(const CombatState& s) noexcept {
    const PlayerState& p = s.player;
    // Card-play caps / draw blocks / random costs on player
    if (p.relic_mask2 & (RF2_VELVET_CHOKER | RF2_FIDDLE)) return true;

    for (int pi = 0; pi < p.powers.count; ++pi) {
        const PowerSlot& ps = p.powers.slots[pi];
        if (ps.amount <= 0) continue;
        switch (ps.id) {
            case PowerId::RINGING_POWER:
            case PowerId::SLOTH_POWER:
            case PowerId::SMOGGY_POWER:
            case PowerId::CHAINS_OF_BINDING_POWER:
            case PowerId::TENDER_POWER:
            case PowerId::CONFUSED_POWER:
            case PowerId::NO_DRAW_POWER:
            case PowerId::HEX_POWER:
            case PowerId::TANGLED_POWER:
            case PowerId::ENCORE_POWER:
            case PowerId::BORROWED_TIME_POWER:
                return true;
            default:
                break;
        }
    }

    // Normality curse or Slither enchantment in hand/draw/discard blocks safe infinite
    auto pile_has_blocker = [](const CardInstance* cards, uint8_t n) noexcept -> bool {
        for (int i = 0; i < n; ++i) {
            if (cards[i].id == CardId::NORMALITY ||
                cards[i].id == CardId::ENTHRALLED ||
                cards[i].enchant_id == static_cast<uint8_t>(EnchantId::SLITHER)) {
                return true;
            }
        }
        return false;
    };
    if (pile_has_blocker(p.hand.cards, p.hand.count) ||
        pile_has_blocker(p.draw.cards, p.draw.count) ||
        pile_has_blocker(p.discard.cards, p.discard.count)) {
        return true;
    }

    // Enemy thorns, per-turn damage cap, card-play punishments, or multi-phase revives
    for (int i = 0; i < s.num_enemies && i < MAX_ENEMIES; ++i) {
        const EnemyState& e = s.enemies[i];
        if (e.flags & (EF_REVIVING | EF_ABOUT_TO_BLOW)) return true;
        if (!e.alive) continue;
        for (int pi = 0; pi < e.powers.count; ++pi) {
            const PowerSlot& ps = e.powers.slots[pi];
            if (ps.amount <= 0) continue;
            switch (ps.id) {
                case PowerId::THORNS_POWER:
                case PowerId::WITHERING_PRESENCE_POWER:
                case PowerId::HARDENED_SHELL_POWER:
                case PowerId::PAINFUL_STABS_POWER:
                case PowerId::PERSONAL_HIVE_POWER:
                case PowerId::VITAL_SPARK_POWER:
                case PowerId::GALVANIC_POWER:
                case PowerId::ADAPTABLE_POWER:
                case PowerId::REATTACH_POWER:
                case PowerId::ILLUSION_POWER:
                case PowerId::STEAM_ERUPTION_POWER:
                case PowerId::SLIPPERY_POWER:
                case PowerId::STOCK_POWER:
                case PowerId::INFESTED_POWER:
                case PowerId::SURPRISE_POWER:
                    return true;
                default:
                    break;
            }
        }
    }
    return false;
}

// ============================================================================
// Exact Strict No-S/L Deterministic Non-Draw / Non-Random Step Verification
// ============================================================================
inline bool draw_pile_untouched(const CardPile<MAX_PILE>& prev, const CardPile<MAX_PILE>& next, bool allow_status_pull = false) noexcept {
    if (prev.count == 0) return true;
    // Strict No-S/L invariant: allow (1) identical per-slot (id, sort_key) with optional prepended/appended
    // cards (in-place Forge/SwordSage/Apotheosis/Melancholy updates), AND (2) strictly order-independent
    // full-ID extractions (SummonForth pulling ALL SovereignBlades, MakeItSo pulling ALL MakeItSos on 3rd Skill,
    // and FlakCannon when allow_status_pull=true pulling ALL true CT_STATUS cards)
    // where zero copies of the extracted class remain in `next` and remaining cards stay in exact order!
    auto match_at = [&](int off) noexcept -> bool {
        for (int i = 0; i < prev.count; ++i) {
            if (prev.cards[i].id != next.cards[i + off].id ||
                prev.cards[i].sort_key != next.cards[i + off].sort_key) return false;
        }
        return true;
    };
    if (next.count == prev.count) {
        if (match_at(0)) return true;
    } else if (next.count > prev.count) {
        const int delta = static_cast<int>(next.count) - static_cast<int>(prev.count);
        if (match_at(delta) || match_at(0)) return true;
    }
    // Check order-independent full-ID/type extraction (SOVEREIGN_BLADE, MAKE_IT_SO, or FlakCannon true CT_STATUS):
    auto is_true_status = [](const CardInstance& sc) noexcept -> bool {
        if (sc.id == CardId::DOWSING || sc.id == CardId::SPOILS_MAP ||
            sc.id == CardId::BYRDONIS_EGG || sc.id == CardId::LANTERN_KEY) return false;
        return get_effective_card_type(sc, get_card_meta(sc.id)) == CT_STATUS;
    };
    auto check_subseq_with_pull = [&](int next_off, int rem_len) noexcept -> bool {
        if (rem_len < 0 || next_off < 0 || next_off + rem_len > static_cast<int>(next.count)) return false;
        bool pulled_sb = false, pulled_mis = false, pulled_st = false;
        int j = 0;
        for (int i = 0; i < prev.count; ++i) {
            if (j < rem_len &&
                prev.cards[i].id == next.cards[next_off + j].id &&
                prev.cards[i].sort_key == next.cards[next_off + j].sort_key) {
                ++j;
            } else if (prev.cards[i].id == CardId::SOVEREIGN_BLADE) {
                pulled_sb = true;
            } else if (prev.cards[i].id == CardId::MAKE_IT_SO) {
                pulled_mis = true;
            } else if (allow_status_pull && is_true_status(prev.cards[i])) {
                pulled_st = true;
            } else {
                return false;
            }
        }
        if (j != rem_len || (!pulled_sb && !pulled_mis && !pulled_st)) return false;
        // Order-independence holds ONLY if ALL copies of each pulled class left the draw pile!
        for (int k = 0; k < next.count; ++k) {
            if (pulled_sb && next.cards[k].id == CardId::SOVEREIGN_BLADE) return false;
            if (pulled_mis && next.cards[k].id == CardId::MAKE_IT_SO) return false;
            if (pulled_st && is_true_status(next.cards[k])) return false;
        }
        return true;
    };
    int sb_cnt = 0, mis_cnt = 0, st_cnt = 0;
    for (int i = 0; i < prev.count; ++i) {
        if (prev.cards[i].id == CardId::SOVEREIGN_BLADE) sb_cnt++;
        else if (prev.cards[i].id == CardId::MAKE_IT_SO) mis_cnt++;
        else if (allow_status_pull && is_true_status(prev.cards[i])) st_cnt++;
    }
    if (sb_cnt == 0 && mis_cnt == 0 && st_cnt == 0) return false;
    for (int mask = 1; mask < 8; ++mask) {
        if ((mask & 1) && sb_cnt == 0) continue;
        if ((mask & 2) && mis_cnt == 0) continue;
        if ((mask & 4) && st_cnt == 0) continue;
        const int rem_len = static_cast<int>(prev.count) - ((mask & 1) ? sb_cnt : 0) - ((mask & 2) ? mis_cnt : 0) - ((mask & 4) ? st_cnt : 0);
        if (rem_len < 0 || static_cast<int>(next.count) < rem_len) continue;
        const int extra = static_cast<int>(next.count) - rem_len;
        if (check_subseq_with_pull(0, rem_len) || (extra > 0 && check_subseq_with_pull(extra, rem_len))) {
            return true;
        }
    }
    return false;
}

inline bool step_used_nondet_rng(const CombatState& prev, const CombatState& next, int alive_before) noexcept {
    if (prev.shuffle_rng.counter != next.shuffle_rng.counter) return true;
    if (prev.combat_rng.counter != next.combat_rng.counter) return true;
    if (prev.monster_ai_rng.counter != next.monster_ai_rng.counter) return true;
    if (prev.card_select_rng.counter != next.card_select_rng.counter) return true;
    if (prev.target_rng.counter != next.target_rng.counter) {
        const int alive_after = count_targetable_alive_enemies(next);
        if (alive_before > 1 || alive_after > 1 || next.num_enemies != prev.num_enemies) return true;
    }
    for (int e = 0; e < MAX_ENEMIES; ++e) {
        if (prev.enemies[e].ai_rng.counter != next.enemies[e].ai_rng.counter) return true;
    }
    return false;
}

inline void sanitize_combat_for_strict_det(CombatState& s) noexcept {
    // Destroy ALL hidden RNG state and hidden draw-pile ordering before any deterministic solver runs!
    s.shuffle_rng.seed(0x5A5A5A5A5A5A5A5AULL);
    s.combat_rng.seed(0x5A5A5A5A5A5A5A5BULL);
    s.monster_ai_rng.seed(0x5A5A5A5A5A5A5A5CULL);
    s.target_rng.seed(0x5A5A5A5A5A5A5A5DULL);
    s.card_select_rng.seed(0x5A5A5A5A5A5A5A5EULL);
    for (int e = 0; e < MAX_ENEMIES; ++e) {
        s.enemies[e].ai_rng.seed(0x5A5A5A5A5A5A5A60ULL + static_cast<uint64_t>(e));
    }
    auto& draw = s.player.draw;
    if (draw.count > 1) {
        std::sort(draw.cards, draw.cards + draw.count, card_instance_less);
    }
    if (draw.count < MAX_PILE) {
        std::memset(draw.cards + draw.count, 0, static_cast<size_t>(MAX_PILE - draw.count) * sizeof(CardInstance));
    }
}

inline bool has_usable_combat_potion(const CombatState& s) noexcept {
    if (!s.potions_enabled || s.done || s.choice.mode != CHOICE_NONE) return false;
    const int lim = std::min<int>(s.player.potion_slots, MAX_POTIONS);
    for (int sl = 0; sl < lim; ++sl) {
        const PotionId pid = s.player.potions[sl];
        if (pid == PotionId::NONE) continue;
        const PotionMeta pm = get_potion_meta(pid);
        if (pm.usable_in_combat) return true;
    }
    return false;
}


} // namespace sts2::search
