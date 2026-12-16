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

    uint16_t next_sort_key = 1;
    auto make_live_card = [&next_sort_key](int16_t raw_id, bool upg) noexcept -> CardInstance {
        CardInstance ci{};
        ci.id = static_cast<CardId>(raw_id);
        ci.sort_key = next_sort_key++;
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
            // CRITICAL FIX: NEVER set cost_override=99 when hand_playable==0 (energy<cost) or hand_cost==-2!
            // In training, unaffordable cards retain their real cost (can_play_card_untargeted sets playable=0),
            // and unplayable Status/Curse cards retain cost_override=-1 so get_card_local_energy_cost uses cm.cost (-2).
            // Live action legality is strictly masked by CardModel.CanPlay() in CoopNativeCore.
            if (lp.hand_cost[i] >= 0 && lp.hand_cost[i] != base_c && !(cm.meta_flags & CMF_XCOST)) {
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

// ============================================================================
// Shared 2D Act Map Snapshot (408 bytes) — restores exact globals[18..19, 40..47]
// and TOK_MAP_PREVIEW tokens so STSN-2P Combat, CardReward, and Shared Map Routing
// match training 100% with ZERO v_win collapse!
// ============================================================================
struct LiveCoopMapSnap {
    uint8_t cur_row;
    uint8_t cur_col;
    uint8_t map_length;
    uint8_t num_rooms;
    uint8_t has_second_boss;
    uint8_t boss_stage;
    uint8_t valid;
    uint8_t _pad0;
    uint8_t exists[19 * 7];
    uint8_t point_type[19 * 7];
    uint8_t child_mask[19 * 7];
    uint8_t _pad1;
};

static inline void apply_live_coop_map(const LiveCoopMapSnap& ms, RunState& r) noexcept {
    r.boss_stage = std::min<uint8_t>(ms.boss_stage, 1);
    if (!ms.valid || ms.map_length < 2) return;
    ActMapState& m = r.map;
    m = ActMapState{};
    m.biome = r.biome;
    m.map_length = std::clamp<uint8_t>(ms.map_length, 2, 17);
    m.num_rooms = (ms.num_rooms > 0) ? std::clamp<uint8_t>(ms.num_rooms, 1, 16)
                                     : static_cast<uint8_t>(std::max<int>(1, static_cast<int>(m.map_length) - 1));
    m.has_second_boss = ms.has_second_boss ? 1 : 0;
    m.cur_row = static_cast<int8_t>(std::min<uint8_t>(ms.cur_row, 18));
    m.cur_col = static_cast<int8_t>(std::min<uint8_t>(ms.cur_col, 6));
    for (int row = 0; row < MAX_MAP_ROWS && row < 19; ++row) {
        for (int col = 0; col < MAP_WIDTH && col < 7; ++col) {
            const int idx = row * 7 + col;
            m.exists[row][col] = ms.exists[idx] ? 1 : 0;
            m.point_type[row][col] = ms.point_type[idx];
            uint8_t cm = ms.child_mask[idx];
            m.child_mask[row][col] = cm;
            if (cm && row + 1 < MAX_MAP_ROWS) {
                for (int nc = 0; nc < MAP_WIDTH; ++nc) {
                    if (cm & (1u << nc)) m.parent_mask[row + 1][nc] |= static_cast<uint8_t>(1u << col);
                }
            }
        }
    }
    m.compute_lookahead();
}

// ============================================================================
// Extended Zero-Skew 2P Combat Snapshot (appends enchants, misc, turn counters,
// relic counters, enemy flags/move_state, 2P Knockdown/Flanking/TagTeam/GangUp,
// and FULL 2D Map lookahead WITHOUT altering LiveCoopCombatSnap ABI 1120/94/2814!)
// ============================================================================
struct LiveCoopPlayerExtra {
    uint8_t  hand_ench_id[10];
    uint8_t  hand_ench_amt[10];
    uint8_t  hand_afflictions[10];
    uint8_t  hand_extra_flags[10]; // bit0=EXH, bit1=ETH, bit2=RET, bit3=INN, bit4=FREE_TURN, bit5=FREE_COMBAT, bit6=SLY_TURN, bit7=SLY_COMBAT
    int16_t  hand_misc[10];
    uint8_t  deck_ench_id[80];
    uint8_t  deck_ench_amt[80];
    uint8_t  cards_played_turn;
    uint8_t  attacks_played_turn;
    uint8_t  skills_played_turn;
    uint8_t  manual_cards_played_turn;
    uint8_t  bound_played_turn;
    uint8_t  discards_this_turn;
    uint8_t  shivs_played_turn;
    uint8_t  exhausted_this_turn;
    uint8_t  lost_hp_this_turn;
    uint8_t  pen_nib_ctr;
    uint8_t  nunchaku_ctr;
    uint8_t  happy_flower_ctr;
    uint8_t  pendulum_ctr;
    uint8_t  tuning_fork_ctr;
    uint8_t  iron_club_ctr;
    uint8_t  kusarigama_ctr;
    uint8_t  relic_flags2;
    uint8_t  removals_used;
    uint8_t  elites_killed;
    uint8_t  winged_boots_charges;
    uint16_t relic_flags;
    uint16_t cards_drawn_combat;
    uint16_t times_damaged_combat;
    // Full 6-character + pile + facing parity fields (zero-skew with obs_encoder.hpp!)
    int8_t   facing_enemy;
    uint8_t  first_in_series_plays_turn;  // Defect Echo Form!
    uint8_t  lightning_channeled_combat;  // Defect Voltaic
    uint8_t  energy_spent_turn;           // Defect Helix Drill
    uint8_t  metronome_orbs_channeled;    // Defect Metronome
    uint8_t  feral_zero_atks_turn;        // Defect Feral
    uint8_t  status_drawn_turn;           // Defect Iteration
    uint8_t  defect_turn_flags;           // Defect EmotionChip / status_drawn
    uint8_t  stars_gained_turn;           // Regent Radiate
    uint8_t  stars_spent_turn;            // Regent
    uint8_t  cards_generated_combat;      // Regent Supermassive
    uint8_t  galactic_dust_ctr;           // Regent GalacticDust
    uint8_t  void_form_played_turn;       // Regent VoidForm
    uint8_t  regent_turn_flags;           // Regent MiniRegent/Regalite/PaleBlueDot
    uint8_t  orbit_inst_cnt;              // Regent Orbit
    uint8_t  orbit_inst_spent[4];
    uint8_t  monologue_inst_cnt;          // Regent Monologue
    uint8_t  monologue_inst_applied[4];
    uint8_t  osty_attacks_turn;           // Necro Rattle
    uint8_t  ethereal_played_combat;      // Necro PullFromBelow
    uint8_t  non_initial_draws_turn;      // Necro DeathMarch
    uint8_t  necro_turn_flags;            // Necro Doom/Osty
    uint8_t  wah_started_turn;            // Fool Melody
    uint8_t  ki_started_turn;             // Fool Melody
    uint8_t  encore_played_since;         // Fool Encore
    uint8_t  ennui_sadness_amt;           // Fool Ennui
    uint16_t orbs_channeled_combat;       // Defect
    uint16_t forge_total_combat;          // Regent
    int8_t   hand_cost_delta_until_played[10];
    int8_t   hand_cost_delta_combat[10];
    uint8_t  hand_replay_count[10];
    int8_t   draw_cost[64];               // -1 = use canonical cost
    uint8_t  draw_ench_id[64];
    uint8_t  draw_ench_amt[64];
    int8_t   discard_cost[64];            // -1 = use canonical cost
    uint8_t  discard_ench_id[64];
    uint8_t  discard_ench_amt[64];
    int16_t  draw_misc[64];
    int16_t  discard_misc[64];
    uint8_t  cho_started_turn;            // Fool Melody Cho
    uint8_t  attacks_started_turn;        // Necro LethalityPower first-attack check
    uint8_t  block_cards_this_turn;       // UnmovablePower
    uint8_t  paels_legion_cd;             // PaelsLegion cooldown (0..2)
    uint8_t  sly_triggered_turn;          // Sly auto-played this turn
    uint8_t  aeonglass_intensity;         // Aeonglass WitherUpgradeCount (reuses 1B pad -> zero ABI size change!)
    int16_t  wuppy_hp;                    // Wuppy HP
    int16_t  wuppy_max_hp;                // Wuppy Max HP
    uint16_t hand_cef_used_mask;          // bit i = CEF_USED (Glam/Sown/Swift/Vigorous disabled)
    int16_t  hand_enchant_extra[10];      // Momentum accumulated ExtraDamage per hand slot
    // v2 Sim-to-Real parity fields (eliminates ~25 zeroed globals_2p channels + Sadness/Nightmare/Lullaby/Exhaust!)
    float    card_rare_offset;
    float    unk_monster_odds;
    float    unk_treasure_odds;
    float    unk_shop_odds;
    float    potion_drop_odds;
    uint16_t debt_gold_lost;
    int16_t  nightmare_ids[3];
    int16_t  exhaust_misc[64];
    uint8_t  exhaust_ench_id[64];
    uint8_t  exhaust_ench_amt[64];
    uint8_t  nightmare_upg[3];
    uint8_t  nightmare_count;
    uint8_t  sadness_generated_combat;
    uint8_t  lullaby_paid;
    uint8_t  girya_lifts;
    uint8_t  joss_paper_ctr;
    uint8_t  pollinous_core_ctr;
    uint8_t  fake_happy_flower_ctr;
    uint8_t  fake_tea_set_ready;
    uint8_t  fur_coat_act;
    uint8_t  golden_compass_act;
    uint8_t  sword_of_stone_elites;
    uint8_t  pumpkin_candle_left;
    uint8_t  bone_tea_left;
    uint8_t  ember_tea_left;
    uint8_t  tea_discourtesy_left;
    uint8_t  paels_wing_sacrifices;
    uint8_t  glass_eye_left;
    uint8_t  paels_tooth_count;
    uint8_t  wongo_ticket_combats_left;
    uint8_t  toy_box_wax_count;
    uint8_t  toy_box_wax_melted;
    uint8_t  toy_box_combats_seen;
    uint8_t  event_combat_tag;
    uint8_t  _pad_v2[2];
};

struct LiveCoopEnemyExtra {
    uint8_t special_flags; // bit0=EF_ABOUT_TO_BLOW, bit2=Decimillipede reviving, bit3=TestSubject reviving, bit4=stunned
    uint8_t move_state;
    uint8_t knockdown_flanking_mult[2];
    uint8_t tag_team_extra[2];
    uint8_t atk_hits_taken_by_slot[2];
    uint8_t impaled_arrows_by_slot[2];
    uint8_t strangle_by_slot[2];
    uint8_t oblivion_by_slot[2];
    uint8_t sic_em_by_slot[2];
    uint8_t sandpit_by_slot[2];
    uint8_t osty_atk_hits_turn;
    uint8_t hit_this_turn;
    int16_t hp_lost_this_turn; // Hardened Shell remaining cap!
    uint8_t impaled_hit_ctr_by_slot[2]; // Per-applier ImpaledPower HitCounter (Fool)
};

struct LiveCoopCombatExtra {
    uint16_t total_cards_exhausted_combat;
    uint16_t slow_cards_played_since_enemy;
    LiveCoopMapSnap map;
    LiveCoopPlayerExtra players[2];
    LiveCoopEnemyExtra  enemies[6];
};

static inline void apply_live_coop_combat_extra(const LiveCoopCombatSnap& base_snap, const LiveCoopCombatExtra& ext, CoopRunState& cr) noexcept {
    CombatState& cs = cr.p[0].combat;
    cs.total_cards_exhausted_combat = ext.total_cards_exhausted_combat;
    cs.slow_cards_played_since_enemy = ext.slow_cards_played_since_enemy;

    for (int k = 0; k < 2; ++k) {
        RunState& r = cr.p[k];
        apply_live_coop_map(ext.map, r);

        const LiveCoopPlayerSnap& lp = base_snap.players[k];
        const LiveCoopPlayerExtra& pe = ext.players[k];
        r.removals_used = pe.removals_used;
        r.elites_killed = pe.elites_killed;
        r.winged_boots_charges = pe.winged_boots_charges;

        // Lockstep index with build_coop_run_state_from_live_snap (skipping invalid id<=0 cleanly!)
        const int nd_src = std::min<int>(lp.deck_count, std::min<int>(80, MAX_MASTER_DECK));
        int dst_d = 0;
        for (int i = 0; i < nd_src && dst_d < r.deck_count; ++i) {
            if (lp.deck_ids[i] <= 0 || lp.deck_ids[i] >= static_cast<int16_t>(NUM_CARDS)) continue;
            r.deck[dst_d].enchant_id = pe.deck_ench_id[i];
            r.deck[dst_d].enchant_amt = pe.deck_ench_amt[i];
            dst_d++;
        }

        PlayerState& cp = (k == 0) ? cs.player : cs.ally;
        cp.cards_played_turn = pe.cards_played_turn;
        cp.attacks_played_turn = pe.attacks_played_turn;
        cp.skills_played_turn = pe.skills_played_turn;
        cp.manual_cards_played_turn = pe.manual_cards_played_turn;
        cp.bound_played_turn = pe.bound_played_turn;
        cp.discards_this_turn = pe.discards_this_turn;
        cp.shivs_played_turn = pe.shivs_played_turn;
        cp.exhausted_this_turn = pe.exhausted_this_turn ? 1 : 0;
        cp.lost_hp_this_turn = pe.lost_hp_this_turn ? 1 : 0;
        cp.pen_nib_ctr = std::min<uint8_t>(pe.pen_nib_ctr, 10);
        cp.nunchaku_ctr = std::min<uint8_t>(pe.nunchaku_ctr, 10);
        cp.happy_flower_ctr = std::min<uint8_t>(pe.happy_flower_ctr, 3);
        cp.pendulum_ctr = std::min<uint8_t>(pe.pendulum_ctr, 3);
        cp.tuning_fork_ctr = std::min<uint8_t>(pe.tuning_fork_ctr, 10);
        cp.iron_club_ctr = std::min<uint8_t>(pe.iron_club_ctr, 4);
        cp.kusarigama_ctr = std::min<uint8_t>(pe.kusarigama_ctr, 3);
        cp.relic_flags |= pe.relic_flags;
        cp.relic_flags2 |= pe.relic_flags2;
        cp.cards_drawn_combat = pe.cards_drawn_combat;
        cp.times_damaged_combat = pe.times_damaged_combat;
        cp.facing_enemy = pe.facing_enemy;
        // Full 6-character combat counters (Defect Echo Form, Regent Radiate/VoidForm/Orbit, Necro Pull/Rattle/Doom, Fool Melody/Encore!)
        cp.first_in_series_plays_turn = pe.first_in_series_plays_turn;
        cp.lightning_channeled_combat = pe.lightning_channeled_combat;
        cp.energy_spent_turn = pe.energy_spent_turn;
        cp.metronome_orbs_channeled = pe.metronome_orbs_channeled;
        cp.feral_zero_atks_turn = pe.feral_zero_atks_turn;
        cp.status_drawn_turn = pe.status_drawn_turn;
        cp.defect_turn_flags = pe.defect_turn_flags;
        cp.orbs_channeled_combat = pe.orbs_channeled_combat;
        cp.stars_gained_turn = pe.stars_gained_turn;
        cp.stars_spent_turn = pe.stars_spent_turn;
        cp.cards_generated_combat = pe.cards_generated_combat;
        cp.galactic_dust_ctr = std::min<uint8_t>(pe.galactic_dust_ctr, 9);
        cp.void_form_played_turn = pe.void_form_played_turn;
        cp.regent_turn_flags = pe.regent_turn_flags;
        cp.orbit_inst_cnt = std::min<uint8_t>(pe.orbit_inst_cnt, 4);
        for (int oi = 0; oi < 4; ++oi) cp.orbit_inst_spent[oi] = pe.orbit_inst_spent[oi];
        cp.monologue_inst_cnt = std::min<uint8_t>(pe.monologue_inst_cnt, 4);
        for (int mi = 0; mi < 4; ++mi) cp.monologue_inst_applied[mi] = pe.monologue_inst_applied[mi];
        cp.forge_total_combat = pe.forge_total_combat;
        cp.osty_attacks_turn = pe.osty_attacks_turn;
        cp.ethereal_played_combat = pe.ethereal_played_combat;
        cp.non_initial_draws_turn = pe.non_initial_draws_turn;
        cp.necro_turn_flags = pe.necro_turn_flags;
        cp.wah_started_turn = pe.wah_started_turn;
        cp.cho_started_turn = pe.cho_started_turn;
        cp.ki_started_turn = pe.ki_started_turn;
        cp.encore_played_since = pe.encore_played_since;
        cp.ennui_sadness_amt = pe.ennui_sadness_amt;
        cp.attacks_started_turn = pe.attacks_started_turn;
        cp.block_cards_this_turn = pe.block_cards_this_turn;
        cp.paels_legion_cd = std::min<uint8_t>(pe.paels_legion_cd, 2);
        cp.sly_triggered_turn = pe.sly_triggered_turn;
        cp.aeonglass_intensity = std::min<uint8_t>(pe.aeonglass_intensity, 20);
        cp.wuppy_hp = std::max<int16_t>(0, pe.wuppy_hp);
        cp.wuppy_max_hp = std::max<int16_t>(0, pe.wuppy_max_hp);

        // v2 Sim-to-Real parity fields (RunState odds/relic counters + Sadness/Nightmare/Lullaby/Tea/Exhaust!)
        r.card_rare_offset = pe.card_rare_offset;
        r.unk_monster_odds = pe.unk_monster_odds;
        r.unk_treasure_odds = pe.unk_treasure_odds;
        r.unk_shop_odds = pe.unk_shop_odds;
        r.potion_drop_odds = pe.potion_drop_odds;
        r.girya_lifts = std::min<uint8_t>(pe.girya_lifts, 3);
        r.joss_paper_ctr = pe.joss_paper_ctr % 5;
        cp.joss_paper_ctr = pe.joss_paper_ctr % 5;
        r.pollinous_core_ctr = pe.pollinous_core_ctr % 4;
        cp.pollinous_core_ctr = pe.pollinous_core_ctr % 4;
        r.fake_happy_flower_ctr = pe.fake_happy_flower_ctr % 5;
        cp.fake_happy_flower_ctr = pe.fake_happy_flower_ctr % 5;
        r.fake_tea_set_ready = pe.fake_tea_set_ready ? 1 : 0;
        cp.fake_tea_set_ready = pe.fake_tea_set_ready ? 1 : 0;
        cp.coop_debt_gold_lost = pe.debt_gold_lost;
        if (k == 0) cs.debt_gold_lost = pe.debt_gold_lost;
        r.fur_coat_act = pe.fur_coat_act;
        r.golden_compass_act = pe.golden_compass_act;
        r.sword_of_stone_elites = pe.sword_of_stone_elites;
        r.pumpkin_candle_left = pe.pumpkin_candle_left;
        r.bone_tea_left = pe.bone_tea_left;
        r.ember_tea_left = pe.ember_tea_left;
        r.tea_discourtesy_left = pe.tea_discourtesy_left;
        r.paels_wing_sacrifices = pe.paels_wing_sacrifices;
        r.glass_eye_left = pe.glass_eye_left;
        r.paels_tooth_count = pe.paels_tooth_count;
        r.wongo_ticket_combats_left = pe.wongo_ticket_combats_left;
        r.toy_box_wax_count = pe.toy_box_wax_count;
        r.toy_box_wax_melted = pe.toy_box_wax_melted;
        r.toy_box_combats_seen = pe.toy_box_combats_seen;
        r.event_combat_tag = pe.event_combat_tag;
        // Recompute event_relic_mask now that bone_tea/ember_tea/tea_discourtesy are populated!
        cp.event_relic_mask = run_compute_event_relic_mask(r);

        cp.sadness_generated_combat = pe.sadness_generated_combat;
        if (pe.lullaby_paid) {
            cp.fool_turn_flags |= FTF_LULLABY_PROCCD;
            cp.lullaby_paid_mask |= static_cast<uint16_t>(1u << (cp.melody_reset_epoch & 15u));
        }
        cp.nightmare_count = 0;
        const int nm_cnt = std::min<int>(pe.nightmare_count, 3);
        for (int ni = 0; ni < nm_cnt; ++ni) {
            if (pe.nightmare_ids[ni] > 0 && pe.nightmare_ids[ni] < static_cast<int16_t>(NUM_CARDS)) {
                NightmareSlot& nms = cp.nightmare_slots[cp.nightmare_count++];
                CardInstance nmc{};
                nmc.id = static_cast<CardId>(pe.nightmare_ids[ni]);
                if (pe.nightmare_upg[ni] != 0) nmc.flags |= CF_UPGRADED;
                nmc.cost_override = -1;
                nms.card = nmc;
                nms.copies = 3;
            }
        }

        const int nh = std::min<int>(cp.hand.count, 10);
        for (int i = 0; i < nh; ++i) {
            CardInstance& ci = cp.hand.cards[i];
            ci.enchant_id = pe.hand_ench_id[i];
            ci.enchant_amt = pe.hand_ench_amt[i];
            ci.enchant_extra = pe.hand_enchant_extra[i];
            if (pe.hand_cef_used_mask & static_cast<uint16_t>(1u << i)) ci.enchant_flags |= CEF_USED;
            ci.afflictions = pe.hand_afflictions[i];
            ci.misc = pe.hand_misc[i];
            ci.cost_delta_until_played = pe.hand_cost_delta_until_played[i];
            ci.cost_delta_combat = pe.hand_cost_delta_combat[i];
            uint8_t rep = std::min<uint8_t>(pe.hand_replay_count[i], 7);
            if (rep > 0) {
                ci.enchant_flags = static_cast<uint8_t>((ci.enchant_flags & ~CEF_REPLAY_MASK) | (rep << CEF_REPLAY_SHIFT));
            }
            const uint8_t xf = pe.hand_extra_flags[i];
            if (xf & 0x01u) ci.flags |= CF_EXHAUST;
            if (xf & 0x02u) ci.flags |= CF_ETHEREAL;
            if (xf & 0x04u) ci.flags |= CF_RETAIN;
            if (xf & 0x08u) ci.flags |= CF_INNATE;
            if (xf & 0x10u) ci.flags |= CF_FREE_TURN;
            if (xf & 0x20u) ci.flags |= CF_FREE_COMBAT;
            // Only mark dynamically granted Sly (HandTrick / MasterPlanner), NOT natural CMF_SLY cards!
            const bool natural_sly = (get_card_meta(ci.id).meta_flags & CMF_SLY) != 0;
            if (!natural_sly) {
                if (xf & 0x40u) ci.enchant_flags |= CEF_SLY_TURN;
                if (xf & 0x80u) ci.enchant_flags |= CEF_SLY_COMBAT;
            }
            // Note: FillCardCostAndFlags already outputs pre-discount permBase for STOMP/PINPOINT,
            // so cost_override_base_cnt stays 0 (never overwrite with attacks/skills_played_turn!).
            if ((ci.id == CardId::FRANTIC_ESCAPE || ci.id == CardId::UP_MY_SLEEVE) && ci.misc != 0) {
                if (ci.cost_override == 0 && !(ci.flags & (CF_FREE_TURN | CF_FREE_COMBAT))) {
                    ci.flags |= CF_FREE_TURN;
                }
                ci.cost_override = -1;
            }
        }

        // Lockstep draw/discard/exhaust pile costs, enchants & misc
        const int ndr_src = std::min<int>(lp.draw_count, std::min<int>(64, MAX_PILE));
        int dst_dr = 0;
        for (int i = 0; i < ndr_src && dst_dr < cp.draw.count; ++i) {
            if (lp.draw_ids[i] <= 0 || lp.draw_ids[i] >= static_cast<int16_t>(NUM_CARDS)) continue;
            CardInstance& dc = cp.draw.cards[dst_dr++];
            if (pe.draw_cost[i] >= 0) dc.cost_override = pe.draw_cost[i];
            dc.enchant_id = pe.draw_ench_id[i];
            dc.enchant_amt = pe.draw_ench_amt[i];
            dc.misc = pe.draw_misc[i];
        }
        const int ndi_src = std::min<int>(lp.discard_count, std::min<int>(64, MAX_PILE));
        int dst_di = 0;
        for (int i = 0; i < ndi_src && dst_di < cp.discard.count; ++i) {
            if (lp.discard_ids[i] <= 0 || lp.discard_ids[i] >= static_cast<int16_t>(NUM_CARDS)) continue;
            CardInstance& dc = cp.discard.cards[dst_di++];
            if (pe.discard_cost[i] >= 0) dc.cost_override = pe.discard_cost[i];
            dc.enchant_id = pe.discard_ench_id[i];
            dc.enchant_amt = pe.discard_ench_amt[i];
            dc.misc = pe.discard_misc[i];
        }
        const int nex_src = std::min<int>(lp.exhaust_count, std::min<int>(64, MAX_PILE));
        int dst_ex = 0;
        for (int i = 0; i < nex_src && dst_ex < cp.exhaust.count; ++i) {
            if (lp.exhaust_ids[i] <= 0 || lp.exhaust_ids[i] >= static_cast<int16_t>(NUM_CARDS)) continue;
            CardInstance& ec = cp.exhaust.cards[dst_ex++];
            ec.enchant_id = pe.exhaust_ench_id[i];
            ec.enchant_amt = pe.exhaust_ench_amt[i];
            ec.misc = pe.exhaust_misc[i];
        }
    }

    const int ne = std::min<int>(cs.num_enemies, MAX_ENEMIES);
    bool any_enemy_alive = false;
    for (int ei = 0; ei < ne; ++ei) {
        if (cs.enemies[ei].alive) { any_enemy_alive = true; break; }
    }
    const uint8_t max_ag_int = std::min<uint8_t>(20, std::max(ext.players[0].aeonglass_intensity, ext.players[1].aeonglass_intensity));
    for (int ei = 0; ei < ne; ++ei) {
        const LiveCoopEnemyExtra& ee = ext.enemies[ei];
        EnemyState& e = cs.enemies[ei];
        if (ee.special_flags & 0x03u) e.flags |= EF_ABOUT_TO_BLOW;
        if (ee.special_flags & 0x0Cu) e.flags |= EF_REVIVING; // bit2=Decimillipede reviving, bit3=TestSubject reviving
        if (ee.special_flags & 0x10u) e.stunned = 1;
        e.move_state = ee.move_state;
        e.osty_atk_hits_turn = ee.osty_atk_hits_turn;
        e.hit_this_turn = ee.hit_this_turn;
        e.hp_lost_this_turn = std::max<int16_t>(0, ee.hp_lost_this_turn);

        // Full 1P-parity special boss/elite restoration (Aeonglass, TestSubject, Decimillipede, Illusion, WaterfallGiant)
        if (e.id == MonsterId::AEONGLASS) {
            e.counter = max_ag_int;
        } else if (e.id == MonsterId::TEST_SUBJECT) {
            // 2P TestSubject HP phases: A0=[260,520,780], A10=[288,520,780] (2.6x MP scaling)
            e.phase = (e.max_hp <= 360) ? 0 : ((e.max_hp <= 620) ? 1 : 2);
            if (!e.alive && e.phase < 2 && (e.powers.get(PowerId::ADAPTABLE_POWER) > 0 || (ee.special_flags & 8))) {
                e.flags |= EF_REVIVING;
                e.powers.set(PowerId::ADAPTABLE_POWER, 1);
                const ExactMonsterDef* md = get_exact_monster_def(e.id, cs.ascension);
                if (md) {
                    int resp_mv = find_move_by_special(*md, MS_TEST_SUBJECT_RESPAWN);
                    if (resp_mv >= 0) e.move_state = static_cast<uint8_t>(resp_mv);
                }
            }
            if (e.alive && e.powers.get(PowerId::NEMESIS_POWER) > 0 && e.powers.get(PowerId::INTANGIBLE_POWER) > 0) {
                e.flags |= EF_NEMESIS_TOGGLE;
            }
        }
        const bool is_decim_seg = (e.id == MonsterId::DECIMILLIPEDE_SEGMENT_FRONT ||
                                   e.id == MonsterId::DECIMILLIPEDE_SEGMENT_MIDDLE ||
                                   e.id == MonsterId::DECIMILLIPEDE_SEGMENT_BACK);
        if (!e.alive && any_enemy_alive && (is_decim_seg || e.powers.get(PowerId::REATTACH_POWER) > 0)) {
            if (is_decim_seg && e.powers.get(PowerId::REATTACH_POWER) <= 0) e.powers.set(PowerId::REATTACH_POWER, 25);
            e.flags2 |= EF2_DEAD_SEGMENT;
            if ((ee.special_flags & 4) || e.intent_type == INTENT_BUFF) { e.revive_timer = 1; e.move_state = 4; }
            else { e.revive_timer = 2; e.move_state = 3; }
        }
        if (!e.alive && e.powers.get(PowerId::ILLUSION_POWER) > 0 && any_enemy_alive) {
            e.flags |= EF_REVIVING;
        }
        if (e.id == MonsterId::WATERFALL_GIANT && (e.hp >= 9000 || (ee.special_flags & 0x03u))) {
            e.flags |= EF_ABOUT_TO_BLOW;
        }
        uint8_t total_imp = 0;
        for (int s = 0; s < 2; ++s) {
            e.knockdown_flanking_mult[s] = std::max<uint8_t>(1, ee.knockdown_flanking_mult[s]);
            e.tag_team_extra[s] = ee.tag_team_extra[s];
            e.atk_hits_taken_by_slot[s] = ee.atk_hits_taken_by_slot[s];
            e.impaled_arrows_by_slot[s] = ee.impaled_arrows_by_slot[s];
            e.impaled_hit_ctr_by_slot[s] = ee.impaled_hit_ctr_by_slot[s];
            total_imp = static_cast<uint8_t>(std::min<int>(255, static_cast<int>(total_imp) + ee.impaled_arrows_by_slot[s]));
            e.strangle_by_slot[s] = ee.strangle_by_slot[s];
            e.oblivion_by_slot[s] = ee.oblivion_by_slot[s];
            e.sic_em_by_slot[s] = ee.sic_em_by_slot[s];
            e.sandpit_by_slot[s] = ee.sandpit_by_slot[s];
        }
        e.impaled_arrows = total_imp;
        e.impaled_hit_ctr = std::max(ee.impaled_hit_ctr_by_slot[0], ee.impaled_hit_ctr_by_slot[1]);
    }
}

// ============================================================================
// Native 2P Card Reward Snapshot (with full 2D Map + ALL 43 MP cards + synergy!)
// ============================================================================
struct LiveCoopCardRewardSnap {
    uint8_t ascension;
    uint8_t act;
    uint8_t floor;
    uint8_t biome;
    uint8_t actor_slot;          // 0=Host (P0), 1=Guest (P1)
    uint8_t num_offers;          // 1..8
    uint8_t can_reroll;          // 1 if Driftwood reroll available
    uint8_t is_select;           // 1 if skip NOT allowed (mandatory pick)
    uint8_t picks_left;          // remaining picks (1..4)
    uint8_t act_boss_idx[2];
    uint8_t elites_killed;
    uint8_t removals_used[2];
    uint8_t winged_boots_charges[2];
    int16_t offer_ids[8];
    uint8_t offer_upg[8];
    uint8_t offer_ench_id[8];
    uint8_t offer_ench_amt[8];
    uint8_t offer_rarity[8];
    LiveCoopMapSnap map;
    LiveCoopPlayerSnap players[2];
    uint8_t deck_ench_id[2][80];
    uint8_t deck_ench_amt[2][80];
};

static inline void populate_coop_macro_players(
    const LiveCoopPlayerSnap players[2],
    const uint8_t deck_ench_id[2][80],
    const uint8_t deck_ench_amt[2][80],
    const LiveCoopMapSnap& map_snap,
    uint8_t ascension, uint8_t act, uint8_t floor, uint8_t biome,
    const uint8_t act_boss_idx[2], uint8_t elites_killed,
    const uint8_t removals_used[2], const uint8_t winged_boots_charges[2],
    uint8_t p0_phase, uint8_t p1_phase,
    CoopRunState& cr) noexcept
{
    for (int k = 0; k < 2; ++k) {
        const LiveCoopPlayerSnap& lp = players[k];
        RunState& r = cr.p[k];
        r.is_multiplayer = 1;
        r.character = std::min<uint8_t>(5, lp.char_id);
        r.ascension = ascension;
        r.act = std::clamp<uint8_t>(act, 1, 3);
        r.floor = floor;
        r.biome = std::min<uint8_t>(biome, 3);
        r.act_boss_idx[0] = act_boss_idx[0];
        r.act_boss_idx[1] = act_boss_idx[1];
        r.elites_killed = elites_killed;
        r.removals_used = removals_used[k];
        r.winged_boots_charges = winged_boots_charges[k];
        r.current_room_type = static_cast<uint8_t>(MPT_MONSTER);
        apply_live_coop_map(map_snap, r);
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
            mc.enchant_id = deck_ench_id[k][i];
            mc.enchant_amt = deck_ench_amt[k][i];
            r.deck[r.deck_count++] = mc;
        }
        apply_live_coop_relic_masks(r, lp.relic_ids, lp.relic_count);
        r.phase = (k == 0) ? p0_phase : p1_phase;
    }
}

static inline void build_coop_card_reward_from_live_snap(const LiveCoopCardRewardSnap& snap, CoopRunState& cr) noexcept {
    cr = CoopRunState{};
    cr.coop_phase = PHASE_CARD_REWARD;
    cr.macro_actor = snap.actor_slot & 1u;
    cr.done = 0;
    cr.won = 0;
    cr.is_shared_event = 0;

    populate_coop_macro_players(
        snap.players, snap.deck_ench_id, snap.deck_ench_amt, snap.map,
        snap.ascension, snap.act, snap.floor, snap.biome,
        snap.act_boss_idx, snap.elites_killed, snap.removals_used, snap.winged_boots_charges,
        (cr.macro_actor == 0) ? PHASE_CARD_REWARD : PHASE_MAP,
        (cr.macro_actor == 1) ? PHASE_CARD_REWARD : PHASE_MAP,
        cr);

    RunState& act_r = cr.p[cr.macro_actor];
    act_r.phase = PHASE_CARD_REWARD;
    act_r.card_reward_can_reroll = snap.can_reroll ? 1 : 0;
    act_r.card_reward_is_select = snap.is_select ? 1 : 0;
    act_r.card_reward_picks_left = std::clamp<uint8_t>(snap.picks_left, 1, 4);
    const int noff = std::min<int>(snap.num_offers, MAX_CARD_REWARD_OPTS);
    act_r.num_card_offers = static_cast<uint8_t>(noff);
    for (int i = 0; i < noff; ++i) {
        int16_t cid = snap.offer_ids[i];
        CardOffer co{};
        co.id = (cid > 0 && cid < static_cast<int16_t>(NUM_CARDS)) ? static_cast<CardId>(cid) : CardId::NONE;
        co.upgraded = snap.offer_upg[i] ? 1 : 0;
        co.enchant_id = snap.offer_ench_id[i];
        co.enchant_amt = snap.offer_ench_amt[i];
        co.rarity = snap.offer_rarity[i] ? snap.offer_rarity[i] : 2;
        act_r.card_offers[i] = co;
    }
}

// ============================================================================
// Shared 2P Team Map Routing Snapshot (ONE identical route for Host & Guest!)
// ============================================================================
struct LiveCoopMapEvalSnap {
    uint8_t ascension;
    uint8_t act;
    uint8_t floor;
    uint8_t biome;
    uint8_t act_boss_idx[2];
    uint8_t elites_killed;
    uint8_t _pad0;
    uint8_t removals_used[2];
    uint8_t winged_boots_charges[2];
    LiveCoopMapSnap map;
    LiveCoopPlayerSnap players[2];
    uint8_t deck_ench_id[2][80];
    uint8_t deck_ench_amt[2][80];
};

static inline void build_coop_map_from_live_snap(const LiveCoopMapEvalSnap& snap, CoopRunState& cr) noexcept {
    cr = CoopRunState{};
    cr.coop_phase = PHASE_MAP;
    cr.macro_actor = 0;
    cr.done = 0;
    cr.won = 0;
    cr.is_shared_event = 0;

    populate_coop_macro_players(
        snap.players, snap.deck_ench_id, snap.deck_ench_amt, snap.map,
        snap.ascension, snap.act, snap.floor, snap.biome,
        snap.act_boss_idx, snap.elites_killed, snap.removals_used, snap.winged_boots_charges,
        PHASE_MAP, PHASE_MAP,
        cr);
}

} // namespace sts2
