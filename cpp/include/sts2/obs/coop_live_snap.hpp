#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>

#include "sts2/obs/coop_obs_encoder.hpp"
#include "sts2/sim/coop_run_engine.hpp"

namespace sts2 {

// ============================================================================
// Zero-Skew Live 2P Combat Snapshot ABI (shared between coop_env_c_api.cpp
// and live_sync_c_api.cpp / C# CoopNativeCore P/Invoke!)
// ============================================================================
struct LiveCoopPlayerSnap {
    uint8_t char_id;
    uint8_t is_downed;
    uint8_t ready_to_end_turn;
    uint8_t potion_slots;
    int16_t hp;
    int16_t max_hp;
    int16_t block;
    int16_t gold;
    int16_t energy;
    int16_t max_energy;
    int16_t stars;
    int16_t osty_hp;
    int16_t osty_max_hp;
    uint8_t hand_count;
    uint8_t draw_count;
    uint8_t discard_count;
    uint8_t deck_count;
    uint8_t relic_count;
    uint8_t power_count;
    uint8_t osty_alive;
    uint8_t arrow_slots_total;
    uint8_t arrow_slots_avail;
    uint8_t orb_slot_count;
    uint8_t orb_count;
    uint8_t exhaust_count;
    int16_t hand_ids[10];
    uint8_t hand_upg[10];
    int8_t  hand_cost[10];
    int8_t  hand_star[10];
    uint8_t hand_playable[10];
    int16_t draw_ids[64];
    uint8_t draw_upg[64];
    int16_t discard_ids[64];
    uint8_t discard_upg[64];
    int16_t exhaust_ids[64];
    uint8_t exhaust_upg[64];
    int16_t deck_ids[80];
    uint8_t deck_upg[80];
    int16_t relic_ids[40];
    int16_t potion_ids[10];
    int16_t power_ids[20];
    int16_t power_amts[20];
    uint8_t orb_types[10];
    int16_t orb_charges[10];
};

struct LiveCoopEnemySnap {
    int16_t monster_id;
    int16_t hp;
    int16_t max_hp;
    int16_t block;
    int16_t intent_dmg;
    uint8_t alive;
    uint8_t intent_type;
    uint8_t intent_hits;
    uint8_t power_count;
    int16_t power_ids[20];
    int16_t power_amts[20];
};

struct LiveCoopCombatSnap {
    uint8_t ascension;
    uint8_t act;
    uint8_t floor;
    uint8_t turn;
    uint8_t num_enemies;
    uint8_t room_type;       // 0=Monster, 1=Elite, 2=Boss
    uint8_t biome;           // 0..3
    uint8_t act_boss_idx[2]; // Current act boss indices
    uint8_t _pad1;
    LiveCoopPlayerSnap players[2];
    LiveCoopEnemySnap  enemies[6];
};

static inline void apply_live_coop_relic_masks(RunState& r, const int16_t* rids, uint8_t n_rel) noexcept {
    r.num_relics = 0;
    r.has_burning_blood = 0;
    r.combat_relic_lo = 0;
    r.combat_relic_hi = 0;
    r.macro_relic_mask = 0;
    r.silent_relic_mask = 0;
    r.owned_silent_catalog_bits = 0;
    r.fool_relic_mask = 0;
    r.owned_fool_catalog_bits = 0;
    r.necro_relic_mask = 0;
    r.owned_necro_catalog_bits = 0;
    r.regent_relic_mask = 0;
    r.owned_regent_catalog_bits = 0;
    r.defect_relic_mask = 0;
    r.owned_defect_catalog_bits = 0;
    std::memset(r.owned_catalog_bits, 0, sizeof(r.owned_catalog_bits));

    const int nr = std::min<int>(n_rel, std::min<int>(40, MAX_RUN_RELICS));
    for (int i = 0; i < nr; ++i) {
        if (rids[i] <= 0 || rids[i] >= static_cast<int16_t>(NUM_RELICS)) continue;
        const auto rid = static_cast<RelicId>(rids[i]);
        r.relic_ids[r.num_relics++] = rid;
        bool found = false;
        for (uint16_t c = 0; c < kNumRelicCatalog; ++c) {
            if (kRelicCatalog[c].id == rid) {
                r.owned_catalog_bits[c >> 3] |= static_cast<uint8_t>(1u << (c & 7));
                r.combat_relic_lo |= kRelicCatalog[c].combat_lo;
                r.combat_relic_hi |= kRelicCatalog[c].combat_hi;
                r.macro_relic_mask |= kRelicCatalog[c].macro_bits;
                found = true;
                break;
            }
        }
        if (!found) {
            for (uint16_t k = 0; k < kNumSilentRelics; ++k) {
                if (kSilentRelicCatalog[k].id == rid) {
                    r.owned_silent_catalog_bits |= static_cast<uint16_t>(1u << k);
                    r.silent_relic_mask |= kSilentRelicCatalog[k].silent_flag;
                    found = true;
                    break;
                }
            }
        }
        if (!found) {
            for (uint16_t k = 0; k < kNumFoolRelics; ++k) {
                if (kFoolRelicCatalog[k].id == rid) {
                    r.owned_fool_catalog_bits |= static_cast<uint16_t>(1u << k);
                    r.fool_relic_mask |= kFoolRelicCatalog[k].fool_flag;
                    found = true;
                    break;
                }
            }
        }
        if (!found) {
            for (uint16_t k = 0; k < kNumNecroRelics; ++k) {
                if (kNecroRelicCatalog[k].id == rid) {
                    r.owned_necro_catalog_bits |= static_cast<uint16_t>(1u << k);
                    r.necro_relic_mask |= kNecroRelicCatalog[k].necro_flag;
                    found = true;
                    break;
                }
            }
        }
        if (!found) {
            for (uint16_t k = 0; k < kNumRegentRelics; ++k) {
                if (kRegentRelicCatalog[k].id == rid) {
                    r.owned_regent_catalog_bits |= static_cast<uint16_t>(1u << k);
                    r.regent_relic_mask |= kRegentRelicCatalog[k].regent_flag;
                    found = true;
                    break;
                }
            }
        }
        if (!found) {
            for (uint16_t k = 0; k < kNumDefectRelics; ++k) {
                if (kDefectRelicCatalog[k].id == rid) {
                    r.owned_defect_catalog_bits |= static_cast<uint16_t>(1u << k);
                    r.defect_relic_mask |= kDefectRelicCatalog[k].defect_flag;
                    found = true;
                    break;
                }
            }
        }
        if (rid == RelicId::BURNING_BLOOD) r.has_burning_blood = 1;
    }
}

static inline void build_coop_run_state_from_live_snap(const LiveCoopCombatSnap& snap, CoopRunState& cr) noexcept {
    cr = CoopRunState{};
    cr.coop_phase = PHASE_COMBAT;
    cr.done = 0;
    cr.won = 0;

    CombatState& cs = cr.p[0].combat;
    cs.num_players = 2;
    cs.actor_slot = 0;
    cs.active_turn_mask = 3;
    cs.round_num = std::max<uint8_t>(1, snap.turn);
    cs.floor_num = snap.floor;
    cs.ascension = snap.ascension;
    cs.potions_enabled = 1;
    cs.done = 0;

    auto make_live_card = [](int16_t raw_id, bool upg) noexcept -> CardInstance {
        CardInstance ci{};
        ci.id = static_cast<CardId>(raw_id);
        const CardMeta cm = get_card_meta(ci.id);
        uint8_t fl = 0;
        if ((cm.meta_flags & CMF_EXHAUST) && !(upg && (cm.meta_flags & CMF_UPG_NO_EXHAUST))) fl |= CF_EXHAUST;
        if ((cm.meta_flags & CMF_ETHEREAL) && !(upg && (cm.meta_flags & CMF_UPG_NO_ETHEREAL))) fl |= CF_ETHEREAL;
        if (cm.meta_flags & CMF_INNATE) fl |= CF_INNATE;
        if (cm.meta_flags & CMF_RETAIN) fl |= CF_RETAIN;
        if (upg) {
            fl |= CF_UPGRADED;
            if (cm.meta_flags & CMF_UPG_INNATE) fl |= CF_INNATE;
            if (cm.meta_flags & CMF_UPG_RETAIN) fl |= CF_RETAIN;
        }
        ci.flags = fl;
        return ci;
    };

    for (int k = 0; k < 2; ++k) {
        const LiveCoopPlayerSnap& lp = snap.players[k];
        RunState& r = cr.p[k];
        r.is_multiplayer = 1;
        r.character = std::min<uint8_t>(5, lp.char_id);
        r.ascension = snap.ascension;
        r.act = std::clamp<uint8_t>(snap.act, 1, 3);
        r.floor = snap.floor;
        r.biome = std::min<uint8_t>(snap.biome, 3);
        r.act_boss_idx[0] = snap.act_boss_idx[0];
        r.act_boss_idx[1] = snap.act_boss_idx[1];
        r.current_room_type = (snap.room_type == 1)
            ? static_cast<uint8_t>(MPT_ELITE)
            : ((snap.room_type == 2) ? static_cast<uint8_t>(MPT_BOSS) : static_cast<uint8_t>(MPT_MONSTER));
        r.hp = std::max<int16_t>(0, lp.hp);
        r.max_hp = std::max<int16_t>(1, lp.max_hp);
        r.gold = std::max<int16_t>(0, lp.gold);
        r.base_max_energy = static_cast<uint8_t>(std::clamp<int16_t>(lp.max_energy, 1, 10));
        r.potion_slots = std::clamp<uint8_t>(lp.potion_slots, 1, MAX_POTIONS);
        r.potions_held = 0;
        for (int ps = 0; ps < r.potion_slots; ++ps) {
            int16_t pid = lp.potion_ids[ps];
            if (pid > 0 && pid < static_cast<int16_t>(NUM_POTIONS)) {
                r.potions[ps] = static_cast<PotionId>(pid);
                r.potions_held++;
            } else {
                r.potions[ps] = PotionId::NONE;
            }
        }
        r.deck_count = 0;
        const int nd = std::min<int>(lp.deck_count, std::min<int>(80, MAX_MASTER_DECK));
        for (int i = 0; i < nd; ++i) {
            if (lp.deck_ids[i] <= 0 || lp.deck_ids[i] >= static_cast<int16_t>(NUM_CARDS)) continue;
            MasterCard mc{};
            mc.id = static_cast<CardId>(lp.deck_ids[i]);
            mc.upgraded = lp.deck_upg[i] ? 1 : 0;
            r.deck[r.deck_count++] = mc;
        }
        apply_live_coop_relic_masks(r, lp.relic_ids, lp.relic_count);

        PlayerState& cp = (k == 0) ? cs.player : cs.ally;
        cp.character = r.character;
        cp.hp = r.hp;
        cp.max_hp = r.max_hp;
        cp.block = std::max<int16_t>(0, lp.block);
        cp.energy = static_cast<int8_t>(std::clamp<int16_t>(lp.energy, 0, 99));
        cp.max_energy = static_cast<int8_t>(std::clamp<int16_t>(lp.max_energy, 1, 99));
        cp.stars = static_cast<uint8_t>(std::clamp<int16_t>(lp.stars, 0, 255));
        cp.osty_alive = lp.osty_alive ? 1 : 0;
        cp.osty_hp = std::max<int16_t>(0, lp.osty_hp);
        cp.osty_max_hp = std::max<int16_t>(0, lp.osty_max_hp);
        cp.arrow_slots_total = std::min<uint8_t>(lp.arrow_slots_total, 20);
        cp.arrow_slots_avail = std::min<uint8_t>(lp.arrow_slots_avail, cp.arrow_slots_total);
        cp.orb_slot_count = std::min<uint8_t>(lp.orb_slot_count, MAX_ORBS);
        const int noc = std::min<int>(lp.orb_count, std::min<int>(10, MAX_ORBS));
        cp.orb_count = static_cast<uint8_t>(noc);
        for (int oi = 0; oi < noc; ++oi) {
            cp.orbs[oi].type = (lp.orb_types[oi] <= 5) ? lp.orb_types[oi] : ORB_NONE;
            cp.orbs[oi].charge = std::max<int16_t>(0, lp.orb_charges[oi]);
        }
        cp.is_downed = (lp.is_downed || cp.hp <= 0) ? 1 : 0;
        cp.ready_to_end_turn = lp.ready_to_end_turn ? 1 : 0;
        cp.potion_slots = r.potion_slots;
        cp.potions_held_count = r.potions_held;
        for (int ps = 0; ps < MAX_POTIONS; ++ps) cp.potions[ps] = r.potions[ps];
        cp.relic_mask = r.combat_relic_lo;
        cp.relic_mask2 = r.combat_relic_hi;
        cp.relic_flags = 0;
        if (snap.room_type == 1) cp.relic_flags |= RRF_IS_ELITE_ROOM;
        if (snap.room_type == 2) cp.relic_flags |= RRF_IS_BOSS_ROOM;
        cp.silent_relic_mask = r.silent_relic_mask;
        cp.fool_relic_mask = r.fool_relic_mask;
        cp.necro_relic_mask = r.necro_relic_mask;
        cp.regent_relic_mask = r.regent_relic_mask;
        cp.defect_relic_mask = r.defect_relic_mask;
        cp.event_relic_mask = run_compute_event_relic_mask(r);
        r.phase = PHASE_COMBAT;

        cp.powers.clear();
        const int np = std::min<int>(lp.power_count, 20);
        for (int i = 0; i < np; ++i) {
            if (lp.power_ids[i] > 0 && lp.power_ids[i] < static_cast<int16_t>(NUM_POWERS) && lp.power_amts[i] != 0) {
                cp.powers.set(static_cast<PowerId>(lp.power_ids[i]), lp.power_amts[i]);
            }
        }

        cp.hand.count = 0;
        const int nh = std::min<int>(lp.hand_count, MAX_HAND);
        for (int i = 0; i < nh; ++i) {
            if (lp.hand_ids[i] <= 0 || lp.hand_ids[i] >= static_cast<int16_t>(NUM_CARDS)) {
                CardInstance ph{};
                ph.id = CardId::NONE;
                ph.cost_override = 99;
                cp.hand.push_back(ph);
                continue;
            }
            CardInstance ci = make_live_card(lp.hand_ids[i], lp.hand_upg[i] != 0);
            const CardMeta cm = get_card_meta(ci.id);
            const bool is_u = (ci.flags & CF_UPGRADED) != 0;
            const int8_t base_c = static_cast<int8_t>(
                cm.cost - ((is_u && (cm.meta_flags & CMF_UPG_COST1)) ? 1 : 0) -
                ((is_u && (cm.meta_flags & CMF_UPG_COST2)) ? 2 : 0));
            if (lp.hand_cost[i] == -2 || lp.hand_playable[i] == 0) {
                ci.cost_override = 99;
            } else if (lp.hand_cost[i] >= 0 && lp.hand_cost[i] != base_c && !(cm.meta_flags & CMF_XCOST)) {
                ci.cost_override = lp.hand_cost[i];
            }
            if (lp.hand_star[i] >= 0 && !(cm.meta_flags & CMF_XSTAR)) {
                if (cm.star_cost > 0 && lp.hand_star[i] == 0) {
                    ci.star_free_flags |= SFF_FREE_TURN;
                } else if (lp.hand_star[i] != cm.star_cost) {
                    ci.star_free_flags = static_cast<uint8_t>((ci.star_free_flags & 0x03u) |
                        (static_cast<uint8_t>(std::clamp<int>(lp.hand_star[i], 0, 62) + 1) << 2));
                }
            }
            cp.hand.push_back(ci);
        }

        cp.draw.count = 0;
        const int ndr = std::min<int>(lp.draw_count, std::min<int>(64, MAX_PILE));
        for (int i = 0; i < ndr; ++i) {
            if (lp.draw_ids[i] <= 0 || lp.draw_ids[i] >= static_cast<int16_t>(NUM_CARDS)) continue;
            cp.draw.push_back(make_live_card(lp.draw_ids[i], lp.draw_upg[i] != 0));
        }

        cp.discard.count = 0;
        const int ndi = std::min<int>(lp.discard_count, std::min<int>(64, MAX_PILE));
        for (int i = 0; i < ndi; ++i) {
            if (lp.discard_ids[i] <= 0 || lp.discard_ids[i] >= static_cast<int16_t>(NUM_CARDS)) continue;
            cp.discard.push_back(make_live_card(lp.discard_ids[i], lp.discard_upg[i] != 0));
        }

        cp.exhaust.count = 0;
        const int nex = std::min<int>(lp.exhaust_count, std::min<int>(64, MAX_PILE));
        for (int i = 0; i < nex; ++i) {
            if (lp.exhaust_ids[i] <= 0 || lp.exhaust_ids[i] >= static_cast<int16_t>(NUM_CARDS)) continue;
            cp.exhaust.push_back(make_live_card(lp.exhaust_ids[i], lp.exhaust_upg[i] != 0));
        }
    }

    cs.num_enemies = std::min<uint8_t>(snap.num_enemies, MAX_ENEMIES);
    for (int ei = 0; ei < cs.num_enemies; ++ei) {
        const LiveCoopEnemySnap& le = snap.enemies[ei];
        EnemyState& e = cs.enemies[ei];
        e.id = (le.monster_id > 0 && le.monster_id < static_cast<int16_t>(NUM_MONSTERS))
            ? static_cast<MonsterId>(le.monster_id) : MonsterId::NONE;
        e.hp = std::max<int16_t>(0, le.hp);
        e.max_hp = std::max<int16_t>(1, le.max_hp);
        e.block = std::max<int16_t>(0, le.block);
        e.alive = (le.alive && e.hp > 0) ? 1 : 0;
        e.intent_type = (le.intent_type <= static_cast<uint8_t>(INTENT_UNKNOWN))
            ? static_cast<IntentType>(le.intent_type) : INTENT_UNKNOWN;
        e.intent_dmg = std::max<int16_t>(0, le.intent_dmg);
        e.intent_hits = le.intent_hits;
        e.powers.clear();
        const int ep = std::min<int>(le.power_count, 20);
        for (int j = 0; j < ep; ++j) {
            if (le.power_ids[j] > 0 && le.power_ids[j] < static_cast<int16_t>(NUM_POWERS) && le.power_amts[j] != 0) {
                e.powers.set(static_cast<PowerId>(le.power_ids[j]), le.power_amts[j]);
            }
        }
    }
}

} // namespace sts2
