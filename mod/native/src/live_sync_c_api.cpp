// Clean Ironclad + Silent Live-Sync & STSN v25 Native Inference C API
// Built directly on top of sts2_clean (`sts2-rl-ai/cpp/include/sts2/`) for 100% bitwise obs/sim parity!
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>

#include "sts2/core/state.hpp"
#include "sts2/sim/run_engine.hpp"
#include "sts2/obs/obs_encoder.hpp"
#include "sts2/obs/coop_live_snap.hpp"
#include "sts2/infer/net_infer.hpp"
#include "sts2/infer/coop_net_infer.hpp"
#include "sts2/search/mcts_tree.hpp"
#include "sts2/search/mcts_v4_opt.hpp"

#ifdef _WIN32
  #define STS2_API __declspec(dllexport)
#else
  #define STS2_API __attribute__((visibility("default")))
#endif

using namespace sts2;

static constexpr int LIVE_SYNC_WIRE_PILE = 80;
static constexpr int LIVE_SYNC_WIRE_POTIONS = 5;

static inline uint16_t find_relic_catalog_idx_by_id(RelicId rid) noexcept {
    for (uint16_t i = 0; i < kNumRelicCatalog; ++i) {
        if (kRelicCatalog[i].id == rid) return i;
    }
    for (uint16_t i = 0; i < kNumSilentRelics; ++i) {
        if (kSilentRelicCatalog[i].id == rid) return static_cast<uint16_t>(kSilentRelicCatBase + i);
    }
    for (uint16_t i = 0; i < kNumFoolRelics; ++i) {
        if (kFoolRelicCatalog[i].id == rid) return static_cast<uint16_t>(kFoolRelicCatBase + i);
    }
    for (uint16_t i = 0; i < kNumNecroRelics; ++i) {
        if (kNecroRelicCatalog[i].id == rid) return static_cast<uint16_t>(kNecroRelicCatBase + i);
    }
    for (uint16_t i = 0; i < kNumRegentRelics; ++i) {
        if (kRegentRelicCatalog[i].id == rid) return static_cast<uint16_t>(kRegentRelicCatBase + i);
    }
    for (uint16_t i = 0; i < kNumDefectRelics; ++i) {
        if (kDefectRelicCatalog[i].id == rid) return static_cast<uint16_t>(kDefectRelicCatBase + i);
    }
    return 0xFFFF;
}

static constexpr size_t LIVE_EVAL_CACHE_SIZE = 4096;
static constexpr size_t LIVE_EVAL_CACHE_MASK = LIVE_EVAL_CACHE_SIZE - 1;

struct PublicEvalCacheEntry {
    uint64_t h1 = 0;
    uint64_t h2 = 0;
    uint32_t gen = 0;
    uint8_t  has_policy = 0;
    uint8_t  has_extra_vals = 0;
    float    v_win = 0.5f;
    float    v_mile = 0.0f;
    float    v_combat = 0.5f;
    float    aux_hp = 0.5f;
    float    logits[OBS_MAX_CANDS] = {};
};

static inline void hash_obs_bytes_128(const void* data, size_t n_bytes, uint64_t& h1, uint64_t& h2) noexcept {
    const uint8_t* p = static_cast<const uint8_t*>(data);
    size_t i = 0;
    for (; i + 8 <= n_bytes; i += 8) {
        uint64_t v = 0;
        std::memcpy(&v, p + i, 8);
        h1 ^= v + 0x9E3779B97F4A7C15ULL + (h1 << 6) + (h1 >> 2);
        h1 *= 0xBF58476D1CE4E5B9ULL;
        h2 ^= (v * 0x94D049BB133111EBULL) ^ (h2 >> 13);
        h2 *= 0x517CC1B727220A95ULL;
    }
    if (i < n_bytes) {
        uint64_t v = 0;
        std::memcpy(&v, p + i, n_bytes - i);
        h1 ^= v + 0x9E3779B97F4A7C15ULL + (h1 << 6) + (h1 >> 2);
        h1 *= 0xBF58476D1CE4E5B9ULL;
        h2 ^= (v * 0x94D049BB133111EBULL) ^ (h2 >> 13);
        h2 *= 0x517CC1B727220A95ULL;
    }
}

static inline void hash_obs_arrays_128(
    uintptr_t net_id,
    const float* globals, const float* relics,
    const int32_t* act_types, const int32_t* act_eids, const float* act_feats,
    const int32_t* deck_eids, const uint8_t* deck_counts, const uint8_t* deck_meta,
    const int32_t* relic_eids,
    const int16_t* p_pwr_ids, const int16_t* p_pwr_amts,
    const uint8_t* e_pwr_tok, const int16_t* e_pwr_ids, const int16_t* e_pwr_amts,
    const uint8_t* cm, const int16_t* cand_src, const int16_t* cand_dst,
    const int16_t* csem, const float* cand_feats, const uint8_t* is_macro,
    uint64_t& h1, uint64_t& h2) noexcept
{
    h1 = 0x243F6A8885A308D3ULL ^ static_cast<uint64_t>(net_id);
    h2 = 0x13198A2E03707344ULL ^ (static_cast<uint64_t>(net_id) * 0x9E3779B97F4A7C15ULL);
    hash_obs_bytes_128(globals,     sizeof(float)   * OBS_GLOBAL_F, h1, h2);
    hash_obs_bytes_128(relics,      sizeof(float)   * OBS_RELIC_BITS, h1, h2);
    hash_obs_bytes_128(act_types,   sizeof(int32_t) * OBS_MAX_ACTIVE, h1, h2);
    hash_obs_bytes_128(act_eids,    sizeof(int32_t) * OBS_MAX_ACTIVE, h1, h2);
    hash_obs_bytes_128(act_feats,   sizeof(float)   * OBS_MAX_ACTIVE * OBS_TOKEN_F, h1, h2);
    hash_obs_bytes_128(deck_eids,   sizeof(int32_t) * OBS_MAX_DECK_BAG, h1, h2);
    hash_obs_bytes_128(deck_counts, sizeof(uint8_t) * OBS_MAX_DECK_BAG * 3, h1, h2);
    hash_obs_bytes_128(deck_meta,   sizeof(uint8_t) * OBS_MAX_DECK_BAG * 2, h1, h2);
    hash_obs_bytes_128(relic_eids,  sizeof(int32_t) * OBS_MAX_RELIC_BAG, h1, h2);
    hash_obs_bytes_128(p_pwr_ids,   sizeof(int16_t) * OBS_MAX_POWERS, h1, h2);
    hash_obs_bytes_128(p_pwr_amts,  sizeof(int16_t) * OBS_MAX_POWERS, h1, h2);
    hash_obs_bytes_128(e_pwr_tok,   sizeof(uint8_t) * OBS_MAX_ENEMIES, h1, h2);
    hash_obs_bytes_128(e_pwr_ids,   sizeof(int16_t) * OBS_MAX_ENEMIES * OBS_MAX_POWERS, h1, h2);
    hash_obs_bytes_128(e_pwr_amts,  sizeof(int16_t) * OBS_MAX_ENEMIES * OBS_MAX_POWERS, h1, h2);
    hash_obs_bytes_128(cm,          sizeof(uint8_t) * OBS_MAX_CANDS, h1, h2);
    hash_obs_bytes_128(cand_src,    sizeof(int16_t) * OBS_MAX_CANDS, h1, h2);
    hash_obs_bytes_128(cand_dst,    sizeof(int16_t) * OBS_MAX_CANDS, h1, h2);
    hash_obs_bytes_128(csem,        sizeof(int16_t) * OBS_MAX_CANDS, h1, h2);
    hash_obs_bytes_128(cand_feats,  sizeof(float)   * OBS_MAX_CANDS * OBS_CAND_F, h1, h2);
    hash_obs_bytes_128(is_macro,    sizeof(uint8_t), h1, h2);
}

struct SharedPublicEvalCache {
    std::vector<PublicEvalCacheEntry> entries;
    std::mutex mu;
    uint32_t gen = 1;
    uint32_t count = 0;
    int32_t  scope_act = -1;
    int32_t  scope_floor = -1;
    uint64_t hits = 0;
    uint64_t misses = 0;

    SharedPublicEvalCache() : entries(LIVE_EVAL_CACHE_SIZE) {}

    inline void ensure_scope_unlocked(int32_t act, int32_t floor) noexcept {
        if (act != scope_act || floor != scope_floor || count > 3072) {
            gen++;
            if (gen == 0) {
                for (auto& e : entries) e.gen = 0;
                gen = 1;
            }
            count = 0;
            scope_act = act;
            scope_floor = floor;
        }
    }

    inline const PublicEvalCacheEntry* find_unlocked(
        uint64_t h1, uint64_t h2, uint8_t need_policy, uint8_t need_extra_vals) noexcept
    {
        size_t idx = static_cast<size_t>(h1) & LIVE_EVAL_CACHE_MASK;
        for (int p = 0; p < 16; ++p) {
            const PublicEvalCacheEntry& e = entries[idx];
            if (e.gen != gen) return nullptr;
            if (e.h1 == h1 && e.h2 == h2) {
                if ((!need_policy || e.has_policy) && (!need_extra_vals || e.has_extra_vals)) {
                    hits++;
                    return &e;
                }
                return nullptr;
            }
            idx = (idx + 1) & LIVE_EVAL_CACHE_MASK;
        }
        return nullptr;
    }

    inline void insert_unlocked(
        uint64_t h1, uint64_t h2, uint8_t has_policy, uint8_t has_extra_vals,
        float vw, float vm, float vc, float ahp, const float* lg64) noexcept
    {
        size_t idx = static_cast<size_t>(h1) & LIVE_EVAL_CACHE_MASK;
        for (int p = 0; p < 16; ++p) {
            PublicEvalCacheEntry& e = entries[idx];
            if (e.gen != gen || (e.h1 == h1 && e.h2 == h2)) {
                const bool is_new = (e.gen != gen);
                if (is_new) count++;
                e.h1 = h1;
                e.h2 = h2;
                e.gen = gen;
                e.v_win = vw;
                e.aux_hp = ahp;
                if (has_extra_vals) {
                    e.has_extra_vals = 1;
                    e.v_mile = vm;
                    e.v_combat = vc;
                } else if (is_new) {
                    e.has_extra_vals = 0;
                    e.v_mile = 0.0f;
                    e.v_combat = 0.5f;
                }
                if (has_policy && lg64) {
                    e.has_policy = 1;
                    std::memcpy(e.logits, lg64, sizeof(float) * OBS_MAX_CANDS);
                } else if (is_new) {
                    e.has_policy = 0;
                }
                return;
            }
            idx = (idx + 1) & LIVE_EVAL_CACHE_MASK;
        }
        PublicEvalCacheEntry& e = entries[static_cast<size_t>(h1) & LIVE_EVAL_CACHE_MASK];
        e.h1 = h1; e.h2 = h2; e.gen = gen;
        e.has_policy = (has_policy && lg64) ? 1 : 0;
        e.has_extra_vals = has_extra_vals ? 1 : 0;
        e.v_win = vw; e.v_mile = vm; e.v_combat = vc; e.aux_hp = ahp;
        if (has_policy && lg64) std::memcpy(e.logits, lg64, sizeof(float) * OBS_MAX_CANDS);
    }
};

struct NativeCombatNetHandle {
    E2Ev3Net net;
    E2Ev3NetScratch scratch;
    std::mutex infer_mu;
    SharedPublicEvalCache eval_cache;
};

struct LiveSyncState {
    int16_t  player_hp;
    int16_t  player_max_hp;
    int16_t  player_block;
    int8_t   player_energy;
    int8_t   player_max_energy;
    uint8_t  round_num;
    uint8_t  has_burning_blood;
    uint8_t  exhausted_this_turn;
    uint8_t  lost_hp_this_turn;
    uint16_t cards_played_turn;
    uint16_t attacks_played_turn;
    uint16_t times_damaged_combat;

    int16_t  p_str, p_dex, p_vuln, p_weak, p_frail, p_art;
    int16_t  p_barricade, p_corruption, p_demon_form, p_feel_no_pain, p_dark_embrace;
    int16_t  p_juggernaut, p_rage, p_one_two_punch, p_flame_barrier, p_plating;
    int16_t  p_rupture, p_cruelty, p_colossus, p_no_draw, p_free_attack;
    int16_t  p_vicious, p_unmovable, p_pyre, p_crimson, p_inferno;
    int16_t  p_aggression, p_hellraiser, p_juggling, p_stampede, p_setup_str;

    uint8_t  hand_count;
    uint16_t hand_ids[MAX_HAND];
    uint8_t  hand_flags[MAX_HAND];
    int8_t   hand_cost_override[MAX_HAND];
    int16_t  hand_misc[MAX_HAND];

    uint8_t  draw_count;
    uint16_t draw_ids[LIVE_SYNC_WIRE_PILE];
    uint8_t  draw_flags[LIVE_SYNC_WIRE_PILE];

    uint8_t  discard_count;
    uint16_t discard_ids[LIVE_SYNC_WIRE_PILE];
    uint8_t  discard_flags[LIVE_SYNC_WIRE_PILE];

    uint8_t  exhaust_count;
    uint16_t exhaust_ids[LIVE_SYNC_WIRE_PILE];
    uint8_t  exhaust_flags[LIVE_SYNC_WIRE_PILE];

    uint8_t  num_enemies;
    uint8_t  enemy_alive[MAX_ENEMIES];
    uint16_t enemy_ids[MAX_ENEMIES];
    int16_t  enemy_hp[MAX_ENEMIES];
    int16_t  enemy_max_hp[MAX_ENEMIES];
    int16_t  enemy_block[MAX_ENEMIES];
    uint8_t  enemy_intent_type[MAX_ENEMIES];
    int16_t  enemy_intent_dmg[MAX_ENEMIES];
    uint8_t  enemy_intent_hits[MAX_ENEMIES];
    int16_t  enemy_str[MAX_ENEMIES];
    int16_t  enemy_vuln[MAX_ENEMIES];
    int16_t  enemy_weak[MAX_ENEMIES];
    int16_t  enemy_art[MAX_ENEMIES];
    int16_t  enemy_ritual[MAX_ENEMIES];
    int16_t  enemy_thorns[MAX_ENEMIES];
    int16_t  enemy_plating[MAX_ENEMIES];
    int16_t  enemy_mangle[MAX_ENEMIES];
    int16_t  enemy_intangible[MAX_ENEMIES];

    uint16_t extra_p_pow_ids[8];
    int16_t  extra_p_pow_amts[8];
    uint16_t extra_e_pow_ids[MAX_ENEMIES * 4];
    int16_t  extra_e_pow_amts[MAX_ENEMIES * 4];
    uint8_t  aeonglass_intensity;
    uint8_t  skills_played_turn;
    uint8_t  bound_played_turn;
    uint8_t  hand_afflictions[MAX_HAND];
    uint8_t  enemy_special_flags[MAX_ENEMIES];
    uint8_t  nunchaku_ctr;
    uint8_t  pen_nib_ctr;
    uint8_t  happy_flower_ctr;
    uint32_t relic_mask;

    int8_t   draw_cost[LIVE_SYNC_WIRE_PILE];
    int8_t   discard_cost[LIVE_SYNC_WIRE_PILE];
    int16_t  draw_misc[LIVE_SYNC_WIRE_PILE];
    int16_t  discard_misc[LIVE_SYNC_WIRE_PILE];
    int8_t   facing_enemy;
    uint8_t  block_cards_this_turn;
    uint8_t  juggling_attacks;
    uint8_t  withering_counter;
    uint8_t  enemy_counter[MAX_ENEMIES];
    uint8_t  enemy_hit_this_turn[MAX_ENEMIES];
    int16_t  enemy_hp_lost_this_turn[MAX_ENEMIES];
    int16_t  enemy_stolen_stat[MAX_ENEMIES];

    uint16_t relic_flags;
    uint16_t hp_lost_dmg_turn;
    uint32_t relic_mask_mid;
    uint32_t relic_mask2_lo;
    uint32_t relic_mask2_hi;
    uint8_t  pendulum_ctr;
    uint8_t  tuning_fork_ctr;
    uint8_t  iron_club_ctr;
    uint8_t  kusarigama_ctr;
    uint8_t  rainbow_mask_turn;
    uint8_t  potions_held_count;
    uint8_t  art_of_war_ready;
    uint8_t  pocketwatch_ready;

    uint16_t hand_enchant[MAX_HAND];
    uint16_t draw_enchant[LIVE_SYNC_WIRE_PILE];
    uint16_t discard_enchant[LIVE_SYNC_WIRE_PILE];

    uint16_t potions[LIVE_SYNC_WIRE_POTIONS];
    uint8_t  potion_slots;
    uint8_t  potions_enabled;
    float    potion_costs[LIVE_SYNC_WIRE_POTIONS];
};
static_assert(sizeof(LiveSyncState) == 2128, "LiveSyncState ABI size must be 2128 bytes");

struct LiveSyncStateExt {
    uint8_t  draw_afflictions[LIVE_SYNC_WIRE_PILE];
    uint8_t  discard_afflictions[LIVE_SYNC_WIRE_PILE];
    int8_t   hand_cost_delta[MAX_HAND];
    int8_t   draw_cost_delta[LIVE_SYNC_WIRE_PILE];
    int8_t   discard_cost_delta[LIVE_SYNC_WIRE_PILE];
    uint8_t  soldiers_stew_stacks;
    uint8_t  bound_cards_remaining;
    int8_t   tender_lost_turn;
    uint8_t  next_turn_block;
    uint8_t  crimson_self_dmg;
    uint8_t  inferno_self_dmg;
    uint8_t  relic_flags2;
    uint8_t  joss_paper_ctr;
    uint8_t  enemy_move_state[MAX_ENEMIES];
    uint8_t  enemy_move_log_len[MAX_ENEMIES];
    uint8_t  enemy_move_log[MAX_ENEMIES * 16];
    uint16_t enemy_stolen_card_id[MAX_ENEMIES];
    uint8_t  enemy_stolen_card_flags[MAX_ENEMIES];
};
static_assert(sizeof(LiveSyncStateExt) == 464, "LiveSyncStateExt ABI size must be 464 bytes");

struct LiveRunSyncState {
    int32_t  phase, return_phase, act, biome, ascension, floor, current_room_type;
    int32_t  hp, max_hp, gold, base_max_energy, removals_used, potion_slots;
    int32_t  potions[5];

    uint64_t combat_relic_lo, combat_relic_hi, macro_relic_mask;
    int32_t  has_burning_blood, has_lizard_tail_used, girya_lifts, winged_boots_charges;
    int32_t  silver_crucible_left, maw_bank_active, tea_set_ready, elites_killed, combats_won_act;
    int32_t  num_relics;
    int32_t  relic_ids[48];

    int32_t  act_boss_idx[2];
    int32_t  boss_stage;

    int32_t  deck_count;
    int32_t  deck_ids[64];
    uint8_t  deck_upg[64];
    uint8_t  deck_ench_id[64];
    uint8_t  deck_ench_amt[64];

    int32_t  num_card_offers;
    int32_t  offer_card_ids[4];
    uint8_t  offer_card_upg[4];
    uint8_t  offer_card_ench_id[4];
    uint8_t  offer_card_ench_amt[4];
    uint8_t  offer_card_rarity[4];

    int32_t  shop_card_ids[7];
    uint8_t  shop_card_upg[7];
    uint8_t  shop_card_ench_id[7];
    uint8_t  shop_card_ench_amt[7];
    uint8_t  shop_card_rarity[7];
    uint8_t  shop_card_colorless[7];
    uint8_t  shop_card_on_sale[7];
    uint8_t  shop_card_sold[7];
    int32_t  shop_card_price[7];

    int32_t  shop_relic_ids[3];
    uint8_t  shop_relic_sold[3];
    int32_t  shop_relic_price[3];

    int32_t  shop_potion_ids[3];
    uint8_t  shop_potion_rarity[3];
    uint8_t  shop_potion_sold[3];
    int32_t  shop_potion_price[3];

    int32_t  shop_remove_price, shop_remove_used_here;
    int32_t  rest_used_mask;

    int32_t  cur_event_id, num_event_opts;
    uint8_t  ev_enabled[6];
    uint8_t  ev_effect_kind[6];
    int32_t  ev_hp_delta[6];
    int32_t  ev_max_hp_delta[6];
    int32_t  ev_gold_delta[6];
    int32_t  ev_relic_ids[6];
    int32_t  ev_card_ids[6];
    int32_t  ev_curse_ids[6];
    uint8_t  ev_ench_id[6];
    uint8_t  ev_ench_amt[6];
    uint8_t  ev_param[6];

    int32_t  offered_relic_id, offered_potion_id;
    int32_t  deck_sel_purpose, deck_sel_remaining, deck_sel_ench_id, deck_sel_ench_amt;

    int32_t  map_num_rooms, map_length, map_has_second_boss, map_cur_row, map_cur_col;
    uint8_t  map_exists[133];
    uint8_t  map_point_type[133];
    uint8_t  map_child_mask[133];
};
static_assert(sizeof(LiveRunSyncState) == 1640, "LiveRunSyncState ABI size must be 1640 bytes");

struct LiveCombatChoiceSync {
    int32_t mode;
    int32_t pending_draw;
    int32_t pending_str;
    int32_t pending_exhaust;
    int32_t pending_rupture_str;
    int32_t pending_enemy_idx;
    int32_t pending_curse_rank;
    int32_t num_candidates;
    uint8_t candidates[48];
    int32_t discover_ids[3];
};
static_assert(sizeof(LiveCombatChoiceSync) == 92, "LiveCombatChoiceSync ABI size must be 92 bytes");

struct LiveRunV31Extra {
    int32_t  bone_tea_left;
    int32_t  ember_tea_left;
    int32_t  tea_discourtesy_left;
    int32_t  fur_coat_act;
    uint8_t  fur_coat_marked[19];
    uint8_t  _pad0;
    int32_t  sword_of_stone_elites;
    int32_t  paels_wing_sacrifices;
    int32_t  glass_eye_left;
    int32_t  paels_tooth_count;
    int32_t  wongo_ticket_combats_left;
    int32_t  toy_box_wax_count;
    int32_t  toy_box_wax_melted;
    int32_t  toy_box_combats_seen;
    int32_t  golden_compass_act;
    int32_t  event_page_step;
    int32_t  endless_conveyor_grabs;
    int32_t  event_combat_tag;
    int32_t  fake_tea_set_ready;
    int32_t  pollinous_core_ctr;
    int32_t  fake_happy_flower_ctr;
    int32_t  card_reward_can_reroll;
    int32_t  event_give_relic_ids[3];
    int32_t  debt_gold_lost;
    int32_t  pending_spec_relic_cnt;
    int32_t  pending_spec_pot_cnt;
    int32_t  pending_spec_card_cnt;
    uint32_t extra_rrf2;
};
static_assert(sizeof(LiveRunV31Extra) == 132, "LiveRunV31Extra ABI size must be 132 bytes");

// New Silent & extended powers sync struct (zero break to existing 5 ABIs!)
struct LiveSilentExtra {
    int32_t  character;                 // 0=Ironclad, 1=Silent
    uint16_t cards_drawn_combat;
    uint8_t  shivs_played_turn;
    uint8_t  discards_this_turn;
    uint8_t  sly_triggered_turn;
    uint8_t  nightmare_count;
    uint8_t  _pad0[2];
    uint32_t sly_hand_mask;             // bit i = hand[i] has dynamic Sly
    uint32_t sly_combat_hand_mask;      // bit i = hand[i] has combat-long Sly (MasterPlanner)
    uint64_t sly_draw_mask;
    uint64_t sly_disc_mask;
    int32_t  extra_p_pow_count;         // 0..32
    uint16_t extra_p_pow_ids[32];
    int16_t  extra_p_pow_amts[32];
    int32_t  extra_e_pow_count[6];      // 0..12 per enemy
    uint16_t extra_e_pow_ids[72];       // 6 * 12
    int16_t  extra_e_pow_amts[72];      // 6 * 12
    uint16_t nightmare_ids[8];
    uint8_t  nightmare_flags[8];
    uint16_t nightmare_ench[8];
    int16_t  nightmare_misc[8];
    uint8_t  nightmare_copies[8];
};
static_assert(sizeof(LiveSilentExtra) == 552, "LiveSilentExtra ABI size must be 552 bytes");

// Fool combat/run state sync struct (7th ABI, zero break to Ironclad/Silent!)
struct LiveFoolExtra {
    uint8_t  arrow_slots_total;
    uint8_t  arrow_slots_avail;
    uint8_t  wah_started_turn;
    uint8_t  cho_started_turn;
    uint8_t  ki_started_turn;
    uint8_t  fool_turn_flags;
    uint8_t  encore_played_since;
    uint8_t  ennui_sadness_amt;
    uint8_t  orb_slot_count;
    uint8_t  orb_count;
    uint8_t  enemy_impaled_arrows[6];
    uint8_t  enemy_impaled_hit_ctr[6];
    uint8_t  orb_types[10];
    int16_t  orb_charges[10];
    int16_t  deck_misc[80];
    uint8_t  sadness_generated_combat;
    uint8_t  toric_turns;
    uint8_t  automation_cards_left;
    uint8_t  _pad0;
};
static_assert(sizeof(LiveFoolExtra) == 216, "LiveFoolExtra ABI size must be 216 bytes");

// Necrobinder combat/run state sync struct (8th ABI, zero break to Ironclad/Silent/Fool!)
struct LiveNecroExtra {
    int16_t  osty_hp;
    int16_t  osty_max_hp;
    uint8_t  osty_alive;
    uint8_t  osty_ever_summoned;
    uint8_t  osty_attacks_turn;
    uint8_t  necro_turn_flags;
    uint8_t  ethereal_played_combat;
    uint8_t  non_initial_draws_turn;
    uint8_t  attacks_started_turn;
    uint8_t  _pad0;
    int8_t   hand_cost_delta_combat[10];
    int8_t   _pad1[2];
    uint32_t hand_played_turn_mask;
    int8_t   draw_cost_delta_combat[80];
    int8_t   disc_cost_delta_combat[80];
    int8_t   exh_cost_delta_combat[80];
    uint8_t  hand_replay_count[10];
    uint8_t  _pad2[2];
    uint8_t  draw_replay_count[80];
    uint8_t  disc_replay_count[80];
    uint8_t  exh_replay_count[80];
    uint8_t  draw_played_turn_mask[10];
    uint8_t  disc_played_turn_mask[10];
};
static_assert(sizeof(LiveNecroExtra) == 540, "LiveNecroExtra ABI size must be 540 bytes");

// Regent combat/run state sync struct (9th ABI, zero break to Ironclad/Silent/Fool/Necro!)
struct LiveRegentExtra {
    uint8_t  stars;
    uint8_t  stars_gained_turn;
    uint8_t  stars_spent_turn;
    uint8_t  cards_generated_combat;
    uint8_t  galactic_dust_ctr;
    uint8_t  regent_turn_flags;
    uint8_t  void_form_played_turn;
    uint8_t  orbit_inst_cnt;
    uint8_t  orbit_inst_spent[4];
    uint8_t  monologue_inst_cnt;
    uint8_t  _pad0;
    uint16_t forge_total_combat;
    int16_t  monologue_inst_applied[4];
    uint8_t  enemy_atk_hits_turn[6];
    uint8_t  _pad1[2];
    int8_t   hand_star_cost_ov[10];
    uint8_t  _pad2[2];
};
static_assert(sizeof(LiveRegentExtra) == 44, "LiveRegentExtra ABI size must be 44 bytes");

// Defect combat/run state sync struct (10th ABI, zero break to chars 0..4!)
struct LiveDefectExtra {
    uint8_t  defect_turn_flags;
    uint8_t  metronome_orbs_channeled;
    uint8_t  lightning_channeled_combat;
    uint8_t  energy_spent_turn;
    uint8_t  first_in_series_plays_turn;
    uint8_t  feral_zero_atks_turn;
    uint8_t  status_drawn_turn;
    uint8_t  _pad0;
    uint16_t orbs_channeled_combat;
    uint16_t _reserved0;
    uint32_t _reserved1;
};
static_assert(sizeof(LiveDefectExtra) == 16, "LiveDefectExtra ABI size must be 16 bytes");

struct LockStepCombatOut {
    int32_t ok, done, choice_mode;
    int32_t p_hp, p_blk, p_en;
    int32_t p_str, p_dex, p_vuln, p_weak, p_frail;
    int32_t hand_cnt, draw_cnt, disc_cnt, exh_cnt;
    int32_t num_enemies;
    int32_t e_hp[6], e_blk[6], e_alive[6], e_str[6], e_vuln[6], e_weak[6];
};

static void sync_combat_impl(
    CombatState* s,
    const LiveSyncState* d,
    const LiveSyncStateExt* ext,
    int32_t asc_override,
    int32_t act_override,
    int32_t potion_slots_override)
{
    *s = CombatState{};
    s->combat_rng.seed(0xA0761D6478BD642FULL);
    s->round_num = std::max<uint8_t>(1, d->round_num);
    s->start_hp  = d->player_hp;
    s->next_sort_key = 200;
    s->act_num = (act_override >= 1 && act_override <= 3) ? static_cast<uint8_t>(act_override) : 1;

    auto& p = s->player;
    p.hp = d->player_hp;
    p.max_hp = std::max<int16_t>(1, d->player_max_hp);
    p.block = d->player_block;
    p.energy = d->player_energy;
    p.max_energy = std::max<int8_t>(1, d->player_max_energy);
    p.turn_num = s->round_num;
    p.is_player_turn = 1;
    p.facing_enemy = d->facing_enemy;
    p.exhausted_this_turn = d->exhausted_this_turn;
    p.lost_hp_this_turn = d->lost_hp_this_turn;
    p.block_cards_this_turn = d->block_cards_this_turn;
    p.juggling_attacks = d->juggling_attacks;
    p.withering_counter = d->withering_counter;
    p.cards_played_turn = d->cards_played_turn;
    p.manual_cards_played_turn = static_cast<uint8_t>(std::min<uint16_t>(255, d->cards_played_turn));
    p.attacks_played_turn = d->attacks_played_turn;
    p.skills_played_turn = d->skills_played_turn;
    p.bound_played_turn = d->bound_played_turn;
    p.times_damaged_combat = d->times_damaged_combat;
    p.aeonglass_intensity = d->aeonglass_intensity;
    p.relic_mask  = static_cast<uint64_t>(d->relic_mask) | (static_cast<uint64_t>(d->relic_mask_mid) << 32);
    p.relic_mask2 = static_cast<uint64_t>(d->relic_mask2_lo) | (static_cast<uint64_t>(d->relic_mask2_hi) << 32);
    p.relic_flags = d->relic_flags;
    p.hp_lost_dmg_turn = d->hp_lost_dmg_turn;
    p.nunchaku_ctr = static_cast<uint8_t>(d->nunchaku_ctr % 10);
    p.pen_nib_ctr = static_cast<uint8_t>(d->pen_nib_ctr % 10);
    p.happy_flower_ctr = static_cast<uint8_t>(d->happy_flower_ctr % 3);
    p.pendulum_ctr = static_cast<uint8_t>(d->pendulum_ctr % 3);
    p.tuning_fork_ctr = static_cast<uint8_t>(d->tuning_fork_ctr % 10);
    p.iron_club_ctr = static_cast<uint8_t>(d->iron_club_ctr % 4);
    p.kusarigama_ctr = static_cast<uint8_t>(d->kusarigama_ctr % 3);
    p.paels_legion_cd = ((p.relic_mask2 & RF2_PAELS_LEGION) && p.block_cards_this_turn > 0) ? 2 : 0;
    p.rainbow_mask_turn = d->rainbow_mask_turn;
    p.art_of_war_ready = d->art_of_war_ready;
    p.pocketwatch_ready = d->pocketwatch_ready;
    s->potions_enabled = (d->potions_enabled & 1u) ? 1 : 0;
    s->ascension = (asc_override >= 0) ? static_cast<uint8_t>(std::min<int32_t>(20, asc_override))
                                       : static_cast<uint8_t>(std::min<unsigned>(10u, (d->potions_enabled >> 4) & 0xFu));

    int max_occ = -1;
    for (int i = 0; i < LIVE_SYNC_WIRE_POTIONS; ++i) if (d->potions[i] != 0) max_occ = i;
    int pslots_i = (d->potion_slots >= 1 && d->potion_slots <= MAX_POTIONS) ? d->potion_slots
                 : (potion_slots_override >= 1 && potion_slots_override <= MAX_POTIONS) ? potion_slots_override
                 : (((s->ascension >= 4) ? 2 : 3) + ((p.relic_mask2 & RF2_POTION_BELT) ? 2 : 0));
    if (potion_slots_override > pslots_i && potion_slots_override <= MAX_POTIONS) pslots_i = potion_slots_override;
    if (max_occ + 1 > pslots_i) pslots_i = max_occ + 1;
    const uint8_t pslots = static_cast<uint8_t>(std::clamp<int>(pslots_i, 1, MAX_POTIONS));
    p.potion_slots = pslots;
    uint8_t held_from_belt = 0;
    for (int i = 0; i < MAX_POTIONS; ++i) {
        if (i < pslots && i < LIVE_SYNC_WIRE_POTIONS && d->potions[i] != 0) {
            p.potions[i] = static_cast<PotionId>(d->potions[i]);
            float raw_c = (d->potion_costs[i] < 0.0f) ? get_potion_meta(p.potions[i]).default_cost : d->potion_costs[i];
            p.potion_costs[i] = std::clamp(raw_c, 0.0f, MAX_POTION_COST);
            held_from_belt++;
        } else {
            p.potions[i] = PotionId::NONE;
            p.potion_costs[i] = 0.0f;
        }
    }
    p.potions_held_count = (held_from_belt > 0) ? held_from_belt : d->potions_held_count;
    p.potion_count = p.potions_held_count;
    if ((p.relic_mask & RF_RED_SKULL) && p.hp > 0 && p.hp <= (p.max_hp / 2)) p.relic_flags |= RRF_RED_SKULL_ACTIVE;
    if ((p.relic_mask2 & RF2_BELT_BUCKLE) && p.potions_held_count == 0) p.relic_flags |= RRF_BELT_BUCKLE_ACT;
    if (d->has_burning_blood) { p.relics[0] = RelicId::BURNING_BLOOD; p.relic_count = 1; }

    auto setp = [&](PowerId pid, int16_t v) { if (v != 0) p.powers.set(pid, v); };
    setp(PowerId::STRENGTH_POWER, d->p_str);
    setp(PowerId::DEXTERITY_POWER, d->p_dex);
    setp(PowerId::VULNERABLE_POWER, d->p_vuln);
    setp(PowerId::WEAK_POWER, d->p_weak);
    setp(PowerId::FRAIL_POWER, d->p_frail);
    setp(PowerId::ARTIFACT_POWER, d->p_art);
    setp(PowerId::BARRICADE_POWER, d->p_barricade ? 1 : 0);
    setp(PowerId::CORRUPTION_POWER, d->p_corruption ? 1 : 0);
    setp(PowerId::DEMON_FORM_POWER, d->p_demon_form);
    setp(PowerId::FEEL_NO_PAIN_POWER, d->p_feel_no_pain);
    setp(PowerId::DARK_EMBRACE_POWER, d->p_dark_embrace);
    setp(PowerId::JUGGERNAUT_POWER, d->p_juggernaut);
    setp(PowerId::RAGE_POWER, d->p_rage);
    setp(PowerId::ONE_TWO_PUNCH_POWER, d->p_one_two_punch);
    setp(PowerId::FLAME_BARRIER_POWER, d->p_flame_barrier);
    setp(PowerId::PLATING_POWER, d->p_plating);
    setp(PowerId::RUPTURE_POWER, d->p_rupture);
    setp(PowerId::CRUELTY_POWER, d->p_cruelty);
    setp(PowerId::COLOSSUS_POWER, d->p_colossus);
    setp(PowerId::NO_DRAW_POWER, d->p_no_draw ? 1 : 0);
    setp(PowerId::FREE_ATTACK_POWER, d->p_free_attack);
    setp(PowerId::VICIOUS_POWER, d->p_vicious);
    setp(PowerId::UNMOVABLE_POWER, d->p_unmovable);
    setp(PowerId::PYRE_POWER, d->p_pyre);
    setp(PowerId::CRIMSON_MANTLE_POWER, d->p_crimson);
    setp(PowerId::INFERNO_POWER, d->p_inferno);
    setp(PowerId::AGGRESSION_POWER, d->p_aggression);
    setp(PowerId::HELLRAISER_POWER, d->p_hellraiser ? 1 : 0);
    setp(PowerId::JUGGLING_POWER, d->p_juggling);
    setp(PowerId::STAMPEDE_POWER, d->p_stampede);
    setp(PowerId::SETUP_STRIKE_POWER, d->p_setup_str);
    if (d->p_crimson > 0) p.crimson_self_dmg = 1;
    if (d->p_inferno > 0) p.inferno_self_dmg = 1;
    for (int k = 0; k < 8; ++k) {
        if (d->extra_p_pow_ids[k] > 0 && d->extra_p_pow_amts[k] != 0) {
            p.powers.set(static_cast<PowerId>(d->extra_p_pow_ids[k]), d->extra_p_pow_amts[k]);
        }
    }

    auto apply_canonical_flags = [](CardInstance& ci) noexcept {
        const CardMeta cm = get_card_meta(ci.id);
        const bool is_upg = (ci.flags & CF_UPGRADED) != 0;
        if ((cm.meta_flags & CMF_EXHAUST) && !(is_upg && (cm.meta_flags & CMF_UPG_NO_EXHAUST))) ci.flags |= CF_EXHAUST;
        if ((cm.meta_flags & CMF_ETHEREAL) && !(is_upg && (cm.meta_flags & CMF_UPG_NO_ETHEREAL))) ci.flags |= CF_ETHEREAL;
        if ((cm.meta_flags & CMF_RETAIN) || (is_upg && (cm.meta_flags & CMF_UPG_RETAIN))) ci.flags |= CF_RETAIN;
        if ((cm.meta_flags & CMF_INNATE) || (is_upg && (cm.meta_flags & CMF_UPG_INNATE))) ci.flags |= CF_INNATE;
    };

    uint16_t sk = 1;
    for (int i = 0; i < d->hand_count && i < MAX_HAND; ++i) {
        CardInstance ci{};
        ci.id = static_cast<CardId>(d->hand_ids[i]);
        ci.sort_key = sk++;
        ci.cost_override = d->hand_cost_override[i];
        ci.flags = d->hand_flags[i];
        ci.afflictions = d->hand_afflictions[i];
        ci.misc = d->hand_misc[i];
        apply_canonical_flags(ci);
        if (d->hand_enchant[i] != 0) unpack_card_enchant(ci, d->hand_enchant[i]);
        p.hand.push_back(ci);
    }
    auto copy_pile = [&](auto& dst_pile, uint8_t cnt, const uint16_t* ids, const uint8_t* flgs,
                         const int8_t* costs, const int16_t* miscs, const uint16_t* enchs) {
        const int lim = std::min<int>(LIVE_SYNC_WIRE_PILE, MAX_PILE);
        for (int i = 0; i < cnt && i < lim; ++i) {
            CardInstance ci{};
            ci.id = static_cast<CardId>(ids[i]);
            ci.sort_key = sk++;
            ci.cost_override = costs ? costs[i] : static_cast<int8_t>(-1);
            ci.flags = flgs[i];
            ci.misc = miscs ? miscs[i] : static_cast<int16_t>(0);
            apply_canonical_flags(ci);
            if (enchs && enchs[i] != 0) unpack_card_enchant(ci, enchs[i]);
            dst_pile.push_back(ci);
        }
    };
    copy_pile(p.draw, d->draw_count, d->draw_ids, d->draw_flags, d->draw_cost, d->draw_misc, d->draw_enchant);
    copy_pile(p.discard, d->discard_count, d->discard_ids, d->discard_flags, d->discard_cost, d->discard_misc, d->discard_enchant);
    copy_pile(p.exhaust, d->exhaust_count, d->exhaust_ids, d->exhaust_flags, nullptr, nullptr, nullptr);

    s->use_extracted_enc = 1;
    s->extracted_enc_idx = 0;
    s->num_enemies = std::min<uint8_t>(MAX_ENEMIES, d->num_enemies);
    bool any_enemy_alive = false;
    for (int i = 0; i < s->num_enemies; ++i) if (d->enemy_alive[i]) { any_enemy_alive = true; break; }
    int32_t tot_ehp = 0;
    for (int i = 0; i < s->num_enemies; ++i) {
        EnemyState& e = s->enemies[i];
        e.alive = d->enemy_alive[i];
        e.id = static_cast<MonsterId>(d->enemy_ids[i]);
        e.slot_idx = static_cast<uint8_t>(i);
        e.turn_order = default_enemy_turn_order(e.id, i);
        e.hp = d->enemy_hp[i];
        e.max_hp = std::max<int16_t>(1, d->enemy_max_hp[i]);
        e.block = d->enemy_block[i];
        e.intent_type = d->enemy_intent_type[i];
        e.intent_dmg  = d->enemy_intent_dmg[i];
        e.intent_hits = d->enemy_intent_hits[i];
        e.stunned     = (e.alive && (d->enemy_special_flags[i] & 16)) ? 1 : 0;
        e.counter           = d->enemy_counter[i];
        e.hit_this_turn     = d->enemy_hit_this_turn[i];
        e.hp_lost_this_turn = d->enemy_hp_lost_this_turn[i];
        e.stolen_stat       = d->enemy_stolen_stat[i];
        if (d->enemy_str[i] != 0) e.powers.set(PowerId::STRENGTH_POWER, d->enemy_str[i]);
        if (d->enemy_vuln[i] > 0) e.powers.set(PowerId::VULNERABLE_POWER, d->enemy_vuln[i]);
        if (d->enemy_weak[i] > 0) e.powers.set(PowerId::WEAK_POWER, d->enemy_weak[i]);
        if (d->enemy_art[i] > 0)  e.powers.set(PowerId::ARTIFACT_POWER, d->enemy_art[i]);
        if (d->enemy_ritual[i] > 0) e.powers.set(PowerId::RITUAL_POWER, d->enemy_ritual[i]);
        if (d->enemy_thorns[i] > 0) e.powers.set(PowerId::THORNS_POWER, d->enemy_thorns[i]);
        if (d->enemy_plating[i] > 0) e.powers.set(PowerId::PLATING_POWER, d->enemy_plating[i]);
        if (d->enemy_mangle[i] > 0) e.powers.set(PowerId::MANGLE_POWER, d->enemy_mangle[i]);
        if (d->enemy_intangible[i] > 0) e.powers.set(PowerId::INTANGIBLE_POWER, d->enemy_intangible[i]);
        for (int k = 0; k < 4; ++k) {
            uint16_t pid = d->extra_e_pow_ids[i * 4 + k];
            int16_t pamt = d->extra_e_pow_amts[i * 4 + k];
            if (pid > 0 && pamt != 0) e.powers.set(static_cast<PowerId>(pid), pamt);
        }

        const ExactMonsterDef* md = get_exact_monster_def(e.id, s->ascension);
        const uint8_t sf = d->enemy_special_flags[i];
        if (md) {
            uint8_t best_m = 0;
            int best_diff = 999999;
            for (uint8_t m = 0; m < md->num_moves; ++m) {
                int diff = std::abs(md->moves[m].dmg - e.intent_dmg) * 3 +
                           std::abs(md->moves[m].hits - e.intent_hits) * 10 +
                           ((md->moves[m].intent_type == e.intent_type) ? 0 : 15);
                if (diff < best_diff) { best_diff = diff; best_m = m; }
            }
            if (e.id == MonsterId::KIN_PRIEST && (best_m == 0 || best_m == 1) && e.intent_hits == 1) {
                best_m = ((s->round_num % 4) == 2) ? 1 : 0;
            } else if (e.id == MonsterId::WATERFALL_GIANT && !(e.hp >= 9000 || (sf & (1 | 2))) && e.intent_hits == 1) {
                const int base_pg = (s->ascension >= 9) ? 23 : 20;
                if (e.intent_dmg >= base_pg) {
                    int pg_mv = find_move_by_special(*md, MS_WATERFALL_PRESSURE_GUN);
                    if (pg_mv >= 0) {
                        best_m = static_cast<uint8_t>(pg_mv);
                        e.counter = static_cast<uint8_t>(std::clamp<int>((e.intent_dmg - base_pg + 2) / 5, 0, 20));
                    }
                }
            } else if (e.id == MonsterId::QUEEN) {
                bool amalgam_alive = false;
                for (int j = 0; j < s->num_enemies; ++j)
                    if (d->enemy_alive[j] && static_cast<MonsterId>(d->enemy_ids[j]) == MonsterId::TORCH_HEAD_AMALGAM) amalgam_alive = true;
                if (!amalgam_alive) e.flags2 |= EF2_AMALGAM_DIED;
                if (e.intent_dmg == 0 && e.intent_hits == 0) {
                    if (e.intent_type == INTENT_DEFEND) {
                        int bb_mv = find_move_by_special(*md, MS_QUEEN_BURN_BRIGHT);
                        if (bb_mv >= 0) best_m = static_cast<uint8_t>(bb_mv);
                    } else if (e.intent_type == INTENT_BUFF) {
                        int bb_mv = find_move_by_special(*md, MS_QUEEN_BURN_BRIGHT);
                        best_m = (amalgam_alive && bb_mv >= 0) ? static_cast<uint8_t>(bb_mv) : 6;
                    } else if (e.intent_type == INTENT_DEBUFF) {
                        best_m = (s->round_num <= 1) ? 0 : 1;
                    }
                }
            }
            e.move_state = best_m;
            e.move_log[0] = best_m;
            e.move_log_len = 1;
            e.flags |= EF_PERFORMED_FIRST;
        }
        if (e.id == MonsterId::TEST_SUBJECT) {
            e.phase = (e.max_hp <= 130) ? 0 : ((e.max_hp <= 230) ? 1 : 2);
            if (!e.alive && e.phase < 2 && (e.powers.get(PowerId::ADAPTABLE_POWER) > 0 || (sf & 8))) {
                e.flags |= EF_REVIVING;
                e.powers.set(PowerId::ADAPTABLE_POWER, 1);
                if (md) {
                    int resp_mv = find_move_by_special(*md, MS_TEST_SUBJECT_RESPAWN);
                    if (resp_mv >= 0) e.move_state = static_cast<uint8_t>(resp_mv);
                }
            }
            if (e.alive && e.powers.get(PowerId::NEMESIS_POWER) > 0 && e.powers.get(PowerId::INTANGIBLE_POWER) > 0)
                e.flags |= EF_NEMESIS_TOGGLE;
        }
        const bool is_decim_seg = (e.id == MonsterId::DECIMILLIPEDE_SEGMENT_FRONT ||
                                   e.id == MonsterId::DECIMILLIPEDE_SEGMENT_MIDDLE ||
                                   e.id == MonsterId::DECIMILLIPEDE_SEGMENT_BACK);
        if (!e.alive && any_enemy_alive && (is_decim_seg || e.powers.get(PowerId::REATTACH_POWER) > 0)) {
            if (is_decim_seg && e.powers.get(PowerId::REATTACH_POWER) <= 0) e.powers.set(PowerId::REATTACH_POWER, 25);
            e.flags2 |= EF2_DEAD_SEGMENT;
            if ((sf & 4) || e.intent_type == INTENT_BUFF) { e.revive_timer = 1; e.move_state = 4; }
            else { e.revive_timer = 2; e.move_state = 3; }
        }
        if (!e.alive && e.powers.get(PowerId::ILLUSION_POWER) > 0 && any_enemy_alive) e.flags |= EF_REVIVING;
        if (e.id == MonsterId::WATERFALL_GIANT && (e.hp >= 9000 || (sf & (1 | 2)))) {
            e.flags |= EF_ABOUT_TO_BLOW;
            int16_t steam_p = e.powers.get(PowerId::STEAM_ERUPTION_POWER);
            e.saved_steam_dmg = (e.intent_dmg > 0) ? e.intent_dmg : (steam_p > 0 ? steam_p : 15);
            if (md) {
                int spec = (sf & 2) ? MS_WATERFALL_EXPLODE : MS_WATERFALL_ABOUT_TO_BLOW;
                int mv = find_move_by_special(*md, spec);
                if (mv >= 0) e.move_state = static_cast<uint8_t>(mv);
            }
        }
        tot_ehp += e.max_hp;
    }
    s->enemy_total_max_hp = static_cast<int16_t>(std::min<int32_t>(30000, tot_ehp));

    if (ext) {
        p.soldiers_stew_stacks = ext->soldiers_stew_stacks;
        p.bound_cards_remaining = ext->bound_cards_remaining;
        p.tender_lost_turn = ext->tender_lost_turn;
        p.next_turn_block = ext->next_turn_block;
        if (ext->crimson_self_dmg > 0) p.crimson_self_dmg = ext->crimson_self_dmg;
        if (ext->inferno_self_dmg > 0) p.inferno_self_dmg = ext->inferno_self_dmg;
        p.relic_flags2 = ext->relic_flags2;
        p.joss_paper_ctr = static_cast<uint8_t>(ext->joss_paper_ctr % 5);
        if (p.relic_mask2 & RF2_PAELS_LEGION) {
            if (ext->relic_flags2 & RRF2_PAELS_LEGION_SLEEP) p.paels_legion_cd = (p.block_cards_this_turn > 0) ? 2 : 1;
            else p.paels_legion_cd = (p.block_cards_this_turn > 0) ? 2 : 0;
        }
        const int wire_lim = std::min<int>(LIVE_SYNC_WIRE_PILE, MAX_PILE);
        for (int i = 0; i < p.hand.count && i < MAX_HAND; ++i) p.hand.cards[i].cost_delta_until_played = ext->hand_cost_delta[i];
        for (int i = 0; i < p.draw.count && i < wire_lim; ++i) {
            p.draw.cards[i].afflictions = ext->draw_afflictions[i];
            p.draw.cards[i].cost_delta_until_played = ext->draw_cost_delta[i];
        }
        for (int i = 0; i < p.discard.count && i < wire_lim; ++i) {
            p.discard.cards[i].afflictions = ext->discard_afflictions[i];
            p.discard.cards[i].cost_delta_until_played = ext->discard_cost_delta[i];
        }
        for (int i = 0; i < s->num_enemies && i < MAX_ENEMIES; ++i) {
            EnemyState& e = s->enemies[i];
            if (ext->enemy_move_state[i] != 0xFF && ext->enemy_move_state[i] != 0xFE) {
                const ExactMonsterDef* md_ext = get_exact_monster_def(e.id, s->ascension);
                if (!md_ext || ext->enemy_move_state[i] < md_ext->num_moves) e.move_state = ext->enemy_move_state[i];
                e.stunned = 0;
            } else if (ext->enemy_move_state[i] == 0xFE && e.alive) {
                e.stunned = 1;
                if (e.id == MonsterId::LAGAVULIN_MATRIARCH) e.move_state = 1;
                else if (e.id == MonsterId::TUNNELER) e.move_state = 0;
                else if (e.id == MonsterId::BOWLBUG_ROCK) e.move_state = 1;
                else if (e.id == MonsterId::CEREMONIAL_BEAST) e.move_state = 3;
                else if (e.id == MonsterId::TERROR_EEL) e.move_state = 3;
            }
            if (ext->enemy_move_log_len[i] > 0) {
                uint8_t len = std::min<uint8_t>(16, ext->enemy_move_log_len[i]);
                e.move_log_len = len;
                for (uint8_t k = 0; k < len; ++k) e.move_log[k] = ext->enemy_move_log[i * 16 + k];
            }
            if (ext->enemy_stolen_card_id[i] != 0) {
                e.stolen_card = CardInstance{};
                e.stolen_card.id = static_cast<CardId>(ext->enemy_stolen_card_id[i]);
                e.stolen_card.flags = ext->enemy_stolen_card_flags[i];
                e.stolen_card.cost_override = -1;
                e.stolen_card.sort_key = s->next_sort_key++;
            }
        }
    }
}

static void eval_single_run_state(
    NativeCombatNetHandle* h,
    const RunState& r,
    uint8_t* cm,
    int32_t* cea,
    int16_t* csem,
    float* lg,
    float* vw,
    float* vm,
    float* vc,
    float* out_globals = nullptr,
    float* out_relics = nullptr,
    E2Ev3NetScratch* custom_scratch = nullptr,
    float* out_aux_hp = nullptr)
{
    float   globals[OBS_GLOBAL_F];
    float   relics[OBS_RELIC_BITS];
    int32_t act_types[OBS_MAX_ACTIVE];
    int32_t act_eids[OBS_MAX_ACTIVE];
    float   act_feats[OBS_MAX_ACTIVE * OBS_TOKEN_F];
    int32_t deck_eids[OBS_MAX_DECK_BAG];
    uint8_t deck_counts[OBS_MAX_DECK_BAG * 3];
    uint8_t deck_meta[OBS_MAX_DECK_BAG * 2];
    int32_t relic_eids[OBS_MAX_RELIC_BAG];
    int16_t p_pwr_ids[OBS_MAX_POWERS];
    int16_t p_pwr_amts[OBS_MAX_POWERS];
    uint8_t e_pwr_tok[OBS_MAX_ENEMIES];
    int16_t e_pwr_ids[OBS_MAX_ENEMIES * OBS_MAX_POWERS];
    int16_t e_pwr_amts[OBS_MAX_ENEMIES * OBS_MAX_POWERS];
    int16_t cand_src[OBS_MAX_CANDS];
    int16_t cand_dst[OBS_MAX_CANDS];
    float   cand_feats[OBS_MAX_CANDS * OBS_CAND_F];
    uint8_t is_macro[1];

    encode_obs(
        r, globals, relics,
        act_types, act_eids, act_feats,
        deck_eids, deck_counts, deck_meta,
        relic_eids,
        p_pwr_ids, p_pwr_amts,
        e_pwr_tok, e_pwr_ids, e_pwr_amts,
        cm, cand_src, cand_dst, csem, cand_feats,
        cea, is_macro,
        nullptr, nullptr, nullptr, nullptr,
        /*map_dag_v32=*/h->net.cfg.use_map_dag_v32());

    if (out_globals) std::memcpy(out_globals, globals, sizeof(globals));
    if (out_relics)  std::memcpy(out_relics, relics, sizeof(relics));

    // 100%-Bit-Exact Shared Public Obs Eval Cache (shared across UI eval, MCTS root, and MCTS leaves!)
    uint64_t h1 = 0, h2 = 0;
    const uintptr_t net_id = reinterpret_cast<uintptr_t>(h);
    hash_obs_arrays_128(
        net_id, globals, relics,
        act_types, act_eids, act_feats,
        deck_eids, deck_counts, deck_meta,
        relic_eids,
        p_pwr_ids, p_pwr_amts,
        e_pwr_tok, e_pwr_ids, e_pwr_amts,
        cm, cand_src, cand_dst, csem, cand_feats, is_macro,
        h1, h2);
    const uint8_t need_extra = (vm != nullptr || vc != nullptr) ? 1 : 0;
    {
        std::lock_guard<std::mutex> clk(h->eval_cache.mu);
        h->eval_cache.ensure_scope_unlocked(r.act, r.floor);
        if (const PublicEvalCacheEntry* ce = h->eval_cache.find_unlocked(h1, h2, /*need_policy=*/1, need_extra)) {
            if (lg)         std::memcpy(lg, ce->logits, sizeof(float) * OBS_MAX_CANDS);
            if (vw)         *vw = ce->v_win;
            if (vm)         *vm = ce->v_mile;
            if (vc)         *vc = ce->v_combat;
            if (out_aux_hp) *out_aux_hp = ce->aux_hp;
            return;
        }
        h->eval_cache.misses++;
    }

    float vw_tmp = 0.5f, vm_tmp = 0.0f, vc_tmp = 0.5f, ahp_tmp = 0.5f;
    const bool has_ahp = h->net.cfg.has_aux_hp_head();
    if (custom_scratch) {
        h->net.forward_batch(
            1,
            globals, relics,
            act_types, act_eids, act_feats,
            deck_eids, deck_counts, deck_meta,
            relic_eids,
            p_pwr_ids, p_pwr_amts,
            e_pwr_tok, e_pwr_ids, e_pwr_amts,
            cm, cand_src, cand_dst, csem, cand_feats,
            is_macro,
            lg, &vw_tmp, &vm_tmp, &vc_tmp,
            *custom_scratch, /*use_mt=*/false, nullptr, has_ahp ? &ahp_tmp : nullptr);
    } else {
        std::lock_guard<std::mutex> lock(h->infer_mu);
        const bool use_mt_live = (h->net.cfg.d_model >= 512);
        h->net.forward_batch(
            1,
            globals, relics,
            act_types, act_eids, act_feats,
            deck_eids, deck_counts, deck_meta,
            relic_eids,
            p_pwr_ids, p_pwr_amts,
            e_pwr_tok, e_pwr_ids, e_pwr_amts,
            cm, cand_src, cand_dst, csem, cand_feats,
            is_macro,
            lg, &vw_tmp, &vm_tmp, &vc_tmp,
            h->scratch, /*use_mt=*/use_mt_live, nullptr, has_ahp ? &ahp_tmp : nullptr);
    }
    if (vw)         *vw = vw_tmp;
    if (vm)         *vm = vm_tmp;
    if (vc)         *vc = vc_tmp;
    if (out_aux_hp) *out_aux_hp = has_ahp ? ahp_tmp : sts2::search::state_hp_frac(r);
    {
        std::lock_guard<std::mutex> clk(h->eval_cache.mu);
        h->eval_cache.ensure_scope_unlocked(r.act, r.floor);
        h->eval_cache.insert_unlocked(
            h1, h2, /*has_policy=*/1, /*has_extra_vals=*/1,
            vw_tmp, vm_tmp, vc_tmp, has_ahp ? ahp_tmp : sts2::search::state_hp_frac(r), lg);
    }
}

extern "C" {

STS2_API NativeCombatNetHandle* e2e_v3_net_load(const char* bin_path, int32_t use_int8) {
    if (!bin_path) return nullptr;
    auto* h = new NativeCombatNetHandle();
    if (!h->net.load_from_file(bin_path, use_int8 != 0)) {
        delete h;
        return nullptr;
    }
    return h;
}

STS2_API NativeCombatNetHandle* mcts_net_load(const char* bin_path) {
    return e2e_v3_net_load(bin_path, 0);
}

STS2_API void e2e_v3_net_cache_stats(NativeCombatNetHandle* h, uint64_t* out_hits, uint64_t* out_misses) {
    if (!h) {
        if (out_hits) *out_hits = 0;
        if (out_misses) *out_misses = 0;
        return;
    }
    std::lock_guard<std::mutex> lk(h->eval_cache.mu);
    if (out_hits) *out_hits = h->eval_cache.hits;
    if (out_misses) *out_misses = h->eval_cache.misses;
}

STS2_API void mcts_net_destroy(NativeCombatNetHandle* h) { delete h; }
STS2_API int32_t mcts_net_version(const NativeCombatNetHandle* h) { return h ? h->net.cfg.version : 0; }
STS2_API int32_t e2e_v3_net_get_config(const NativeCombatNetHandle* h, int32_t* out8) {
    if (!h || !h->net.loaded) return 0;
    if (out8) {
        out8[0] = h->net.cfg.version;
        out8[1] = h->net.cfg.d_model;
        out8[2] = h->net.cfg.n_heads;
        out8[3] = h->net.cfg.n_layers;
        out8[4] = h->net.cfg.d_ff;
        out8[5] = OBS_GLOBAL_F;
        out8[6] = h->net.cfg.max_cands;
        out8[7] = OBS_CAND_F;
    }
    return 1;
}

STS2_API int32_t mcts_live_sync_size() { return static_cast<int32_t>(sizeof(LiveSyncState)); }
STS2_API int32_t mcts_live_sync_ext_size() { return static_cast<int32_t>(sizeof(LiveSyncStateExt)); }
STS2_API int32_t e2e_v2_live_run_sync_size() { return static_cast<int32_t>(sizeof(LiveRunSyncState)); }
STS2_API int32_t e2e_v2_live_choice_sync_size() { return static_cast<int32_t>(sizeof(LiveCombatChoiceSync)); }
STS2_API int32_t e2e_v3_live_v31_extra_size() { return static_cast<int32_t>(sizeof(LiveRunV31Extra)); }
STS2_API int32_t e2e_v3_live_silent_extra_size() { return static_cast<int32_t>(sizeof(LiveSilentExtra)); }
STS2_API int32_t e2e_v3_live_fool_extra_size() { return static_cast<int32_t>(sizeof(LiveFoolExtra)); }
STS2_API int32_t e2e_v3_live_necro_extra_size() { return static_cast<int32_t>(sizeof(LiveNecroExtra)); }
STS2_API int32_t e2e_v3_live_regent_extra_size() { return static_cast<int32_t>(sizeof(LiveRegentExtra)); }
STS2_API int32_t e2e_v3_live_defect_extra_size() { return static_cast<int32_t>(sizeof(LiveDefectExtra)); }

STS2_API RunState* e2e_v2_run_state_create() { return new RunState(); }
STS2_API void e2e_v2_run_state_destroy(RunState* r) { delete r; }

STS2_API void e2e_v2_sync_live_run(
    RunState* r,
    const LiveRunSyncState* d,
    const LiveSyncState* combat_opt,
    const LiveSyncStateExt* combat_ext_opt)
{
    if (!r || !d) return;
    *r = RunState{};

    r->phase = static_cast<uint8_t>(std::clamp<int32_t>(d->phase, 0, PHASE_DONE));
    r->return_phase = static_cast<uint8_t>(std::clamp<int32_t>(d->return_phase, 0, PHASE_DONE));
    r->act = static_cast<uint8_t>(std::clamp<int32_t>(d->act, 1, 3));
    r->biome = static_cast<uint8_t>(std::clamp<int32_t>(d->biome, 0, 3));
    r->ascension = static_cast<uint8_t>(std::clamp<int32_t>(d->ascension, 0, 20));
    r->floor = static_cast<uint8_t>(std::clamp<int32_t>(d->floor, 0, 255));
    r->current_room_type = static_cast<uint8_t>(std::clamp<int32_t>(d->current_room_type, 0, 8));
    r->hp = static_cast<int16_t>(std::max<int32_t>(0, d->hp));
    r->max_hp = static_cast<int16_t>(std::max<int32_t>(1, d->max_hp));
    r->gold = static_cast<int16_t>(std::max<int32_t>(0, d->gold));
    r->base_max_energy = static_cast<int8_t>(std::clamp<int32_t>(d->base_max_energy, 1, 10));
    r->removals_used = static_cast<uint8_t>(std::clamp<int32_t>(d->removals_used, 0, 255));
    r->potion_slots = static_cast<uint8_t>(std::clamp<int32_t>(d->potion_slots, 0, MAX_POTIONS));
    r->potions_held = 0;
    int max_occ_slot = -1;
    for (int i = 0; i < MAX_POTIONS; ++i) {
        int32_t pid = (i < LIVE_SYNC_WIRE_POTIONS) ? d->potions[i] : 0;
        if (pid > 0 && pid <= NUM_POTIONS) {
            r->potions[i] = static_cast<PotionId>(pid);
            r->potions_held++;
            max_occ_slot = i;
        } else {
            r->potions[i] = PotionId::NONE;
        }
    }

    r->combat_relic_lo = d->combat_relic_lo;
    r->combat_relic_hi = d->combat_relic_hi;
    r->macro_relic_mask = d->macro_relic_mask;
    r->has_burning_blood = d->has_burning_blood ? 1 : 0;
    r->has_lizard_tail_used = d->has_lizard_tail_used ? 1 : 0;
    r->girya_lifts = static_cast<uint8_t>(std::clamp<int32_t>(d->girya_lifts, 0, 3));
    r->winged_boots_charges = static_cast<uint8_t>(std::clamp<int32_t>(d->winged_boots_charges, 0, 10));
    r->silver_crucible_left = static_cast<uint8_t>(std::clamp<int32_t>(d->silver_crucible_left, 0, 10));
    r->maw_bank_active = d->maw_bank_active ? 1 : 0;
    r->tea_set_ready = d->tea_set_ready ? 1 : 0;
    r->elites_killed = static_cast<uint8_t>(std::clamp<int32_t>(d->elites_killed, 0, 255));
    r->combats_won_act = static_cast<uint8_t>(std::clamp<int32_t>(d->combats_won_act, 0, 255));

    // Sync relics — handles kRelicCatalog, kSilentRelicCatalog, kFoolRelicCatalog, kNecroRelicCatalog, kRegentRelicCatalog, AND kDefectRelicCatalog cleanly!
    r->num_relics = 0;
    bool detected_silent = false;
    bool detected_fool = false;
    bool detected_necro = false;
    bool detected_regent = false;
    bool detected_defect = false;
    const int n_rel = std::clamp<int32_t>(d->num_relics, 0, MAX_RUN_RELICS);
    for (int i = 0; i < n_rel; ++i) {
        int32_t raw_id = d->relic_ids[i];
        if (raw_id <= 0 || raw_id > NUM_RELICS) continue;
        RelicId rid = static_cast<RelicId>(raw_id);
        r->relic_ids[r->num_relics++] = rid;
        uint16_t cat = find_relic_catalog_idx_by_id(rid);
        if (cat < kNumRelicCatalog) {
            run_mark_catalog_relic(*r, cat);
            r->combat_relic_lo |= kRelicCatalog[cat].combat_lo;
            r->combat_relic_hi |= kRelicCatalog[cat].combat_hi;
            r->macro_relic_mask |= kRelicCatalog[cat].macro_bits;
        } else if (cat < kFoolRelicCatBase) {
            run_mark_catalog_relic(*r, cat);
            r->silent_relic_mask |= kSilentRelicCatalog[cat - kSilentRelicCatBase].silent_flag;
            detected_silent = true;
        } else if (cat < kNecroRelicCatBase) {
            run_mark_catalog_relic(*r, cat);
            r->fool_relic_mask |= kFoolRelicCatalog[cat - kFoolRelicCatBase].fool_flag;
            detected_fool = true;
        } else if (cat < kRegentRelicCatBase) {
            run_mark_catalog_relic(*r, cat);
            r->necro_relic_mask |= kNecroRelicCatalog[cat - kNecroRelicCatBase].necro_flag;
            detected_necro = true;
        } else if (cat < kDefectRelicCatBase) {
            run_mark_catalog_relic(*r, cat);
            r->regent_relic_mask |= kRegentRelicCatalog[cat - kRegentRelicCatBase].regent_flag;
            detected_regent = true;
        } else if (cat < kNumAllRelicCatalog) {
            run_mark_catalog_relic(*r, cat);
            r->defect_relic_mask |= kDefectRelicCatalog[cat - kDefectRelicCatBase].defect_flag;
            detected_defect = true;
        }
        if (rid == RelicId::BURNING_BLOOD) r->has_burning_blood = 1;
        if (rid == RelicId::RING_OF_THE_SNAKE || rid == RelicId::RING_OF_THE_DRAKE) detected_silent = true;
        if (rid == RelicId::SONG_BOW || rid == RelicId::STORYTELLER) detected_fool = true;
        if (rid == RelicId::BOUND_PHYLACTERY || rid == RelicId::PHYLACTERY_UNBOUND) detected_necro = true;
        if (rid == RelicId::DIVINE_RIGHT || rid == RelicId::DIVINE_DESTINY) detected_regent = true;
        if (rid == RelicId::CRACKED_CORE || rid == RelicId::INFUSED_CORE) detected_defect = true;
    }

    if (r->potion_slots == 0) {
        int base_slots = (r->ascension >= 4) ? 2 : 3;
        if (r->combat_relic_hi & RF2_POTION_BELT) base_slots += 2;
        if (max_occ_slot + 1 > base_slots) base_slots = max_occ_slot + 1;
        r->potion_slots = static_cast<uint8_t>(std::min<int>(MAX_POTIONS, base_slots));
    }

    r->act_boss_idx[0] = static_cast<uint8_t>(std::clamp<int32_t>(d->act_boss_idx[0], 0, 15));
    r->act_boss_idx[1] = static_cast<uint8_t>(std::clamp<int32_t>(d->act_boss_idx[1], 0, 15));
    r->boss_stage = static_cast<uint8_t>(std::clamp<int32_t>(d->boss_stage, 0, 1));

    r->deck_count = 0;
    const int n_deck = std::clamp<int32_t>(d->deck_count, 0, std::min<int32_t>(64, MAX_MASTER_DECK));
    for (int i = 0; i < n_deck; ++i) {
        int32_t cid = d->deck_ids[i];
        if (cid <= 0 || cid > NUM_CARDS) continue;
        CardId c = static_cast<CardId>(cid);
        if (c == CardId::STRIKE_SILENT || c == CardId::DEFEND_SILENT || c == CardId::NEUTRALIZE || c == CardId::SURVIVOR) {
            detected_silent = true;
        }
        if (c == CardId::STRIKE_FOOL || c == CardId::DEFEND_FOOL || c == CardId::FOOLISH_SHOT) {
            detected_fool = true;
        }
        if (c == CardId::STRIKE_NECROBINDER || c == CardId::DEFEND_NECROBINDER || c == CardId::BODYGUARD || c == CardId::UNLEASH) {
            detected_necro = true;
        }
        if (c == CardId::STRIKE_REGENT || c == CardId::DEFEND_REGENT || c == CardId::FALLING_STAR || c == CardId::VENERATE) {
            detected_regent = true;
        }
        if (c == CardId::STRIKE_DEFECT || c == CardId::DEFEND_DEFECT || c == CardId::ZAP || c == CardId::DUALCAST) {
            detected_defect = true;
        }
        r->deck[r->deck_count++] = {
            c,
            d->deck_upg[i] ? uint8_t(1) : uint8_t(0),
            d->deck_ench_id[i],
            d->deck_ench_amt[i],
            0
        };
    }
    if (detected_defect) r->character = CHAR_DEFECT;
    else if (detected_regent) r->character = CHAR_REGENT;
    else if (detected_necro) r->character = CHAR_NECROBINDER;
    else if (detected_fool) r->character = CHAR_FOOL;
    else if (detected_silent) r->character = CHAR_SILENT;

    r->num_card_offers = static_cast<uint8_t>(std::clamp<int32_t>(d->num_card_offers, 0, MAX_CARD_REWARD_OPTS));
    for (int i = 0; i < r->num_card_offers; ++i) {
        int32_t cid = d->offer_card_ids[i];
        r->card_offers[i] = {
            (cid > 0 && cid <= NUM_CARDS) ? static_cast<CardId>(cid) : CardId::NONE,
            d->offer_card_upg[i] ? uint8_t(1) : uint8_t(0),
            d->offer_card_ench_id[i],
            d->offer_card_ench_amt[i],
            d->offer_card_rarity[i] ? d->offer_card_rarity[i] : uint8_t(2)
        };
    }

    for (int i = 0; i < 7; ++i) {
        int32_t cid = d->shop_card_ids[i];
        const bool valid_card = (cid > 0 && cid <= NUM_CARDS);
        r->shop.cards[i] = {
            valid_card ? static_cast<CardId>(cid) : CardId::NONE,
            d->shop_card_upg[i] ? uint8_t(1) : uint8_t(0),
            d->shop_card_ench_id[i],
            d->shop_card_ench_amt[i],
            d->shop_card_rarity[i] ? d->shop_card_rarity[i] : uint8_t(2),
            d->shop_card_colorless[i] ? uint8_t(1) : uint8_t(0),
            d->shop_card_on_sale[i] ? uint8_t(1) : uint8_t(0),
            (d->shop_card_sold[i] || !valid_card) ? uint8_t(1) : uint8_t(0),
            static_cast<int16_t>(d->shop_card_price[i]),
            static_cast<int16_t>(d->shop_card_price[i])
        };
    }
    for (int i = 0; i < 3; ++i) {
        int32_t rid = d->shop_relic_ids[i];
        uint16_t cat = (rid > 0 && rid <= NUM_RELICS) ? find_relic_catalog_idx_by_id(static_cast<RelicId>(rid)) : uint16_t(0xFFFF);
        r->shop.relics[i] = {
            cat,
            (d->shop_relic_sold[i] || cat == 0xFFFF) ? uint8_t(1) : uint8_t(0),
            0,
            static_cast<int16_t>(d->shop_relic_price[i]),
            static_cast<int16_t>(d->shop_relic_price[i])
        };
    }
    for (int i = 0; i < 3; ++i) {
        int32_t pid = d->shop_potion_ids[i];
        r->shop.potions[i] = {
            (pid > 0 && pid <= NUM_POTIONS) ? static_cast<PotionId>(pid) : PotionId::NONE,
            d->shop_potion_rarity[i] ? d->shop_potion_rarity[i] : uint8_t(2),
            (d->shop_potion_sold[i] || pid <= 0 || pid > NUM_POTIONS) ? uint8_t(1) : uint8_t(0),
            static_cast<int16_t>(d->shop_potion_price[i]),
            static_cast<int16_t>(d->shop_potion_price[i])
        };
    }
    if (d->shop_remove_price > 0) {
        r->shop.remove_base_price = static_cast<int16_t>(d->shop_remove_price);
        r->shop.remove_price = static_cast<int16_t>(d->shop_remove_price);
    } else if (d->shop_remove_price == -2) {
        r->shop.remove_base_price = 0;
        r->shop.remove_price = 0;
    } else if (r->phase == PHASE_SHOP) {
        const int32_t rem_base = (r->ascension >= 6) ? Sts2MacroConstants::kRemoveBaseA6 : Sts2MacroConstants::kRemoveBaseA0;
        const int32_t rem_inc  = (r->ascension >= 6) ? Sts2MacroConstants::kRemoveIncA6  : Sts2MacroConstants::kRemoveIncA0;
        r->shop.remove_base_price = static_cast<int16_t>(rem_base + rem_inc * static_cast<int32_t>(r->removals_used));
        r->shop.remove_price = apply_shop_discount(*r, r->shop.remove_base_price);
    } else {
        r->shop.remove_base_price = 0;
        r->shop.remove_price = 0;
    }
    r->shop.remove_used_here = d->shop_remove_used_here ? 1 : 0;

    r->rest_used_mask = static_cast<uint16_t>(d->rest_used_mask & 0xFF);
    if (d->rest_used_mask & 0x100) r->pumpkin_candle_left = static_cast<uint8_t>((d->rest_used_mask >> 9) & 0x1F);
    if (d->rest_used_mask & 0x4000) r->rest_used_mask |= 256u; // Restore Wuppy used
    if (static_cast<uint32_t>(d->rest_used_mask) & 0x80000000u) r->rest_used_mask |= 512u; // 2P Mend Ally used (bit31 -> zero collision with pumpkin_candle_left!)
    r->wuppy_hp = static_cast<int16_t>((d->rest_used_mask >> 15) & 0xFF);
    r->wuppy_max_hp = static_cast<int16_t>((d->rest_used_mask >> 23) & 0xFF);
    r->combat.player.wuppy_hp = r->wuppy_hp;
    r->combat.player.wuppy_max_hp = r->wuppy_max_hp;
    r->orobas_sea_glass_char = 255;
    r->event_give_pot_slot = 255;

    r->cur_event_id = static_cast<uint8_t>(std::clamp<int32_t>(d->cur_event_id, 0, 255));
    r->num_event_opts = static_cast<uint8_t>(std::clamp<int32_t>(d->num_event_opts, 0, MAX_EVENT_OPTS));
    auto infer_ev_sub_param = [&](uint8_t ev_id, int opt_i, uint8_t fx, uint16_t rcat, CardId cid, int16_t gold_d, int16_t hp_d, uint8_t ench_amt) noexcept -> uint8_t {
        switch (ev_id) {
            case 8:  return (opt_i == 0 && fx == EVFX_UPGRADE_RAND2) ? 1 : 0;
            case 14: return (fx == EVFX_GAIN_POTION) ? 3 : 0;
            case 15: return (opt_i == 0) ? ((fx == EVFX_GAIN_CARD && cid == CardId::NONE) ? static_cast<uint8_t>(EVRC_COLORLESS_SINGLE) : 6) : 0;
            case 19: if (fx == EVFX_GAIN_RELIC) return 6; if (fx == EVFX_GAIN_CARD && cid == CardId::NONE) return static_cast<uint8_t>(EVRC_TRASH_HEAP_CARD); return 0;
            case 26: return (fx == EVFX_GAIN_CARD && cid == CardId::NONE) ? ((opt_i == 0) ? static_cast<uint8_t>(EVRC_IC_POWER) : static_cast<uint8_t>(EVRC_IC_ZERO_COST)) : 0;
            case 34: return (fx == EVFX_TINKER_STEP) ? ench_amt : 0;
            case 35: return (fx == EVFX_GAIN_CARD && cid == CardId::NONE) ? static_cast<uint8_t>(EVRC_CARD_REWARD) : 0;
            case 36: return (fx == EVFX_GAIN_CARD && cid == CardId::NONE) ? ((hp_d < 0) ? static_cast<uint8_t>(EVRC_COLORLESS_REWARD) : static_cast<uint8_t>(EVRC_CARD_REWARD_4)) : 0;
            case 37: if (fx == EVFX_GAIN_RELIC && rcat == 0xFFFF) return 7; if (fx == EVFX_STAT_TRADE) return 3; return 0;
            case 38: return (opt_i == 0 && fx == EVFX_GAIN_RELIC) ? 12 : 0; // MuseumOfTorture unknown random curse
            case 40: return (fx == EVFX_GAIN_CARD && cid == CardId::NONE) ? static_cast<uint8_t>(EVRC_COMMON_REWARD) : 0;
            case 42: return (fx == EVFX_STAT_TRADE) ? 2 : 0;
            case 45: return (fx == EVFX_STAT_TRADE && gold_d == 0) ? 4 : 0;
            case 48:
                if (fx == EVFX_GAIN_RELIC && gold_d == -100) return 2;
                if (fx == EVFX_GAIN_RELIC && gold_d == -200) return 4;
                if (fx == EVFX_STAT_TRADE && gold_d == -300) return 7;
                if (fx == EVFX_STAT_TRADE && gold_d == 0) return 5;
                return 0;
            case 51: return (fx == EVFX_GAIN_POTION) ? ((opt_i == 0) ? 1 : 2) : 0;
            case 53: return (fx == EVFX_GAIN_CARD && cid == CardId::NONE) ? static_cast<uint8_t>(EVRC_RARE_REWARD) : 0;
            case 56: return (fx == EVFX_STAT_TRADE) ? 8 : 0;
            case 59: return (fx == EVFX_STAT_TRADE) ? 10 : 0;
            case 62: return (fx == EVFX_STAT_TRADE) ? 11 : 0; // ColorfulPhilosophers -> obs_encoder is_colorful_phil
            default: return 0;
        }
    };
    for (int i = 0; i < r->num_event_opts; ++i) {
        int32_t rid = d->ev_relic_ids[i];
        int32_t cid = d->ev_card_ids[i];
        int32_t cur = d->ev_curse_ids[i];
        uint16_t rcat = (rid > 0 && rid <= NUM_RELICS) ? find_relic_catalog_idx_by_id(static_cast<RelicId>(rid)) : uint16_t(0xFFFF);
        CardId c_id = (cid > 0 && cid <= NUM_CARDS) ? static_cast<CardId>(cid) : CardId::NONE;
        CardId cur_id = (cur > 0 && cur <= NUM_CARDS) ? static_cast<CardId>(cur) : CardId::NONE;
        int16_t hp_d = static_cast<int16_t>(d->ev_hp_delta[i]);
        int16_t g_d  = static_cast<int16_t>(d->ev_gold_delta[i]);
        uint8_t sp   = infer_ev_sub_param(r->cur_event_id, i, d->ev_effect_kind[i], rcat, c_id, g_d, hp_d, d->ev_ench_amt[i]);
        uint8_t eff_ench_amt = (d->ev_effect_kind[i] == EVFX_TINKER_STEP) ? uint8_t(0) : d->ev_ench_amt[i];
        r->event_opts[i] = {
            d->ev_enabled[i] ? uint8_t(1) : uint8_t(0),
            d->ev_effect_kind[i], hp_d, static_cast<int16_t>(d->ev_max_hp_delta[i]), g_d,
            rcat, c_id, cur_id, d->ev_ench_id[i], eff_ench_amt, d->ev_param[i], sp
        };
        // Sync Orobas pre-rolled SeaGlass off-class char & Ranwid/StoneOfAllTime sacrificed potion slot for v0.115.0 obs parity!
        if (r->phase == PHASE_ANCIENT && r->cur_event_id == 101 && rcat == kCatIdx_SEA_GLASS && d->ev_param[i] < 6) {
            r->allow_cross_class = 1;
            r->orobas_sea_glass_char = d->ev_param[i];
        }
        if (r->phase == PHASE_EVENT && (r->cur_event_id == 39 || r->cur_event_id == 43) &&
            d->ev_effect_kind[i] == EVFX_LIFT_POTION && d->ev_ench_amt[i] < MAX_POTIONS &&
            r->potions[d->ev_ench_amt[i]] != PotionId::NONE) {
            r->event_give_pot_slot = d->ev_ench_amt[i];
        }
    }

    r->offered_relic_cat = (d->offered_relic_id > 0 && d->offered_relic_id <= NUM_RELICS)
        ? find_relic_catalog_idx_by_id(static_cast<RelicId>(d->offered_relic_id)) : uint16_t(0xFFFF);
    r->offered_potion = (d->offered_potion_id > 0 && d->offered_potion_id <= NUM_POTIONS)
        ? static_cast<PotionId>(d->offered_potion_id) : PotionId::NONE;

    r->deck_sel_purpose = static_cast<uint8_t>(std::clamp<int32_t>(d->deck_sel_purpose, 0, DSEL_REMOVE_OPT));
    r->deck_sel_remaining = static_cast<uint8_t>(std::clamp<int32_t>(d->deck_sel_remaining, 0, 16));
    r->deck_sel_enchant_id = static_cast<uint8_t>(std::clamp<int32_t>(d->deck_sel_ench_id, 0, 22));
    r->deck_sel_enchant_amt = static_cast<uint8_t>(std::clamp<int32_t>(d->deck_sel_ench_amt, 0, 255));
    if (r->phase == PHASE_DECK_SELECT && r->deck_sel_purpose != DSEL_NONE) {
        build_deck_select_groups(*r, r->deck_sel_purpose, r->deck_sel_enchant_id);
    }

    r->map = ActMapState{};
    r->map.biome = r->biome;
    const int def_rooms = std::max<int>(1, static_cast<int>(kActMapSpecs[r->biome].base_rooms) - (r->is_multiplayer ? 1 : 0));
    r->map.num_rooms = static_cast<uint8_t>(d->map_num_rooms > 0 ? d->map_num_rooms : def_rooms);
    r->map.map_length = static_cast<uint8_t>(d->map_length > 0 ? d->map_length : (r->map.num_rooms + 1));
    r->map.has_second_boss = d->map_has_second_boss ? 1 : 0;
    r->map.cur_row = static_cast<int8_t>(std::clamp<int32_t>(d->map_cur_row, 0, MAX_MAP_ROWS - 1));
    r->map.cur_col = static_cast<int8_t>(std::clamp<int32_t>(d->map_cur_col, 0, MAP_WIDTH - 1));
    for (int row = 0; row < MAX_MAP_ROWS; ++row) {
        for (int col = 0; col < MAP_WIDTH; ++col) {
            int idx = row * MAP_WIDTH + col;
            r->map.exists[row][col] = d->map_exists[idx] ? 1 : 0;
            r->map.point_type[row][col] = d->map_point_type[idx];
            r->map.child_mask[row][col] = d->map_child_mask[idx];
            if (row + 1 < MAX_MAP_ROWS) {
                for (int nc = 0; nc < MAP_WIDTH; ++nc)
                    if (d->map_child_mask[idx] & (1u << nc))
                        r->map.parent_mask[row + 1][nc] |= static_cast<uint8_t>(1u << col);
            }
        }
    }
    {
        bool any_row0_edge = false, any_row1_node = false;
        for (int col = 0; col < MAP_WIDTH; ++col) {
            if (r->map.child_mask[0][col] != 0) any_row0_edge = true;
            if (r->map.exists[1][col]) any_row1_node = true;
        }
        if (!any_row0_edge && any_row1_node) {
            r->map.exists[0][3] = 1;
            if (r->map.point_type[0][3] == MPT_UNASSIGNED) r->map.point_type[0][3] = MPT_ANCIENT;
            for (int col = 0; col < MAP_WIDTH; ++col) if (r->map.exists[1][col]) r->map.add_edge(0, 3, col);
            if (r->map.cur_row == 0 && r->map.child_mask[0][r->map.cur_col] == 0) r->map.cur_col = 3;
        }
        const int br = r->map.boss_row();
        if (br >= 2 && br < MAX_MAP_ROWS) {
            bool any_prev_row = false;
            for (int col = 0; col < MAP_WIDTH; ++col) if (r->map.exists[br - 1][col]) any_prev_row = true;
            if (any_prev_row) {
                r->map.exists[br][3] = 1;
                if (r->map.point_type[br][3] == MPT_UNASSIGNED) r->map.point_type[br][3] = MPT_BOSS;
                for (int col = 0; col < MAP_WIDTH; ++col)
                    if (r->map.exists[br - 1][col] && r->map.child_mask[br - 1][col] == 0) r->map.add_edge(br - 1, col, 3);
                if (r->map.has_second_boss && br + 1 < MAX_MAP_ROWS) {
                    r->map.exists[br + 1][3] = 1;
                    if (r->map.point_type[br + 1][3] == MPT_UNASSIGNED) r->map.point_type[br + 1][3] = MPT_BOSS;
                    if (r->map.child_mask[br][3] == 0) r->map.add_edge(br, 3, 3);
                }
            }
        }
    }
    r->map.compute_lookahead();

    if (combat_opt) {
        sync_combat_impl(&r->combat, combat_opt, combat_ext_opt, r->ascension, r->act, r->potion_slots);
        r->combat.floor_num = r->floor;
        if (combat_ext_opt) r->joss_paper_ctr = r->combat.player.joss_paper_ctr;
        else r->combat.player.joss_paper_ctr = r->joss_paper_ctr;

        auto& cp = r->combat.player;
        cp.character = r->character;
        cp.silent_relic_mask = r->silent_relic_mask;
        cp.fool_relic_mask = r->fool_relic_mask;
        cp.relic_mask  |= r->combat_relic_lo;
        cp.relic_mask2 |= r->combat_relic_hi;
        r->combat_relic_lo = cp.relic_mask;
        r->combat_relic_hi = cp.relic_mask2;
        if (cp.relic_mask2 & RF2_PAELS_LEGION) {
            if (combat_ext_opt && (combat_ext_opt->relic_flags2 & RRF2_PAELS_LEGION_SLEEP))
                cp.paels_legion_cd = (cp.block_cards_this_turn > 0) ? 2 : 1;
            else
                cp.paels_legion_cd = (cp.block_cards_this_turn > 0) ? 2 : 0;
        }
        {
            uint16_t erf = cp.event_relic_mask;
            if (run_has_catalog_relic(*r, kCatIdx_OBSIDIAN_VICE))        erf |= ERF_OBSIDIAN_VICE;
            if (run_has_catalog_relic(*r, kCatIdx_THUMBSCREW))           erf |= ERF_THUMBSCREW;
            if (run_has_catalog_relic(*r, kCatIdx_TORMENTOUS_COLLAR))    erf |= ERF_TORMENTOUS_COLLAR;
            if (run_has_catalog_relic(*r, kCatIdx_DAUGHTER_OF_THE_WIND)) erf |= ERF_DAUGHTER_OF_THE_WIND;
            if (run_has_catalog_relic(*r, kCatIdx_MR_STRUGGLES))         erf |= ERF_MR_STRUGGLES;
            if (run_has_catalog_relic(*r, kCatIdx_LOST_WISP))            erf |= ERF_LOST_WISP;
            if (run_has_catalog_relic(*r, kCatIdx_FORGOTTEN_SOUL))       erf |= ERF_FORGOTTEN_SOUL;
            if (run_has_catalog_relic(*r, kCatIdx_MIGHTY_WINGS))         erf |= ERF_MIGHTY_WINGS;
            if (run_has_catalog_relic(*r, kCatIdx_FAKE_ANCHOR))          erf |= ERF_FAKE_ANCHOR;
            if (run_has_catalog_relic(*r, kCatIdx_FAKE_BLOOD_VIAL))      erf |= ERF_FAKE_BLOOD_VIAL;
            if (run_has_catalog_relic(*r, kCatIdx_FAKE_ORICHALCUM))      erf |= ERF_FAKE_ORICHALCUM;
            if (run_has_catalog_relic(*r, kCatIdx_FAKE_SNECKO_EYE))      erf |= ERF_FAKE_SNECKO_EYE;
            if (run_has_catalog_relic(*r, kCatIdx_FAKE_STRIKE_DUMMY))    erf |= ERF_FAKE_STRIKE_DUMMY;
            cp.event_relic_mask = erf;
        }
        {
            int16_t ms_miscs[8]; int ms_n = 0;
            auto collect_ms = [&](const auto& pile) {
                for (int k = 0; k < pile.count && ms_n < 8; ++k)
                    if (pile.cards[k].id == CardId::MAD_SCIENCE && (pile.cards[k].misc & 0x4000)) ms_miscs[ms_n++] = pile.cards[k].misc;
            };
            collect_ms(cp.hand); collect_ms(cp.draw); collect_ms(cp.discard); collect_ms(cp.exhaust);
            int ms_i = 0;
            for (int k = 0; k < r->deck_count && ms_i < ms_n; ++k)
                if (r->deck[k].id == CardId::MAD_SCIENCE && r->deck[k].misc == 0) r->deck[k].misc = ms_miscs[ms_i++];
        }
        cp.necro_relic_mask = r->necro_relic_mask;
        cp.regent_relic_mask = r->regent_relic_mask;
        cp.defect_relic_mask = r->defect_relic_mask;
        if (r->character == CHAR_DEFECT && cp.orb_slot_count == 0) {
            cp.orb_slot_count = (cp.defect_relic_mask & DRF_RUNIC_CAPACITOR) ? 6 : 3;
        }
        cp.galactic_dust_ctr = r->galactic_dust_ctr;
        if (r->has_burning_blood && !cp.has_relic(RelicId::BURNING_BLOOD)) {
            cp.relics[0] = RelicId::BURNING_BLOOD; cp.relic_count = 1;
        } else if (cp.has_relic(RelicId::BURNING_BLOOD)) {
            r->has_burning_blood = 1;
        }
        if (cp.potion_slots < r->potion_slots) cp.potion_slots = r->potion_slots;
        else if (r->potion_slots < cp.potion_slots) r->potion_slots = cp.potion_slots;

        bool combat_belt_empty = true;
        for (int i = 0; i < LIVE_SYNC_WIRE_POTIONS; ++i) if (combat_opt->potions[i] != 0) { combat_belt_empty = false; break; }
        if (combat_belt_empty && !(combat_opt->potions_enabled & 1u) && r->potions_held > 0) {
            uint8_t held = 0;
            for (int i = 0; i < cp.potion_slots && i < MAX_POTIONS; ++i) {
                cp.potions[i] = r->potions[i]; cp.potion_costs[i] = 0.0f;
                if (cp.potions[i] != PotionId::NONE) held++;
            }
            cp.potions_held_count = held; cp.potion_count = held;
        } else {
            uint8_t held = 0;
            for (int i = 0; i < MAX_POTIONS; ++i) {
                r->potions[i] = (i < cp.potion_slots) ? cp.potions[i] : PotionId::NONE;
                if (r->potions[i] != PotionId::NONE) held++;
            }
            r->potions_held = held; cp.potions_held_count = held; cp.potion_count = held;
        }
        r->combat.potions_enabled = 1;
        const uint8_t seal_ch = static_cast<uint8_t>(std::min<int32_t>(255, std::max<int32_t>(0, static_cast<int32_t>(r->gold)) / 3));
        cp.seal_gold_charges = seal_ch;
        if (r->current_room_type == MPT_BOSS)  cp.relic_flags |= RRF_IS_BOSS_ROOM;
        if (r->current_room_type == MPT_ELITE) cp.relic_flags |= RRF_IS_ELITE_ROOM;
        if (r->has_lizard_tail_used)           cp.relic_flags |= RRF_LIZARD_TAIL_USD;
        if (r->tea_set_ready)                  cp.relic_flags |= RRF_TEA_SET_RDY;
        if ((cp.relic_mask2 & RF2_PUMPKIN_CANDLE) && (!combat_opt || (combat_opt->relic_flags & RRF_PUMPKIN_LIT))) {
            cp.relic_flags |= RRF_PUMPKIN_LIT;
            if (r->pumpkin_candle_left == 0) r->pumpkin_candle_left = 1;
        } else if (cp.relic_mask2 & RF2_PUMPKIN_CANDLE) {
            r->pumpkin_candle_left = 0;
        }
        if (cp.relic_mask2 & RF2_BREAD) cp.relic_flags |= RRF_BREAD_ACTIVE;
        if (seal_ch > 0) cp.relic_flags |= RRF_SEAL_HAS_GOLD;
        if ((cp.relic_mask & RF_RED_SKULL) && cp.hp > 0 && cp.hp <= (cp.max_hp / 2)) cp.relic_flags |= RRF_RED_SKULL_ACTIVE;
        if ((cp.relic_mask2 & RF2_BELT_BUCKLE) && cp.potions_held_count == 0) cp.relic_flags |= RRF_BELT_BUCKLE_ACT;
        else cp.relic_flags &= static_cast<uint16_t>(~RRF_BELT_BUCKLE_ACT);
    }
}

STS2_API void e2e_v2_sync_live_choice(RunState* r, const LiveCombatChoiceSync* ch) {
    if (!r || !ch) return;
    auto& dst = r->combat.choice;
    dst = ChoiceState{};
    dst.mode = static_cast<uint8_t>(std::clamp<int32_t>(ch->mode, 0, NUM_CHOICE_MODES - 1));
    dst.pending_draw = static_cast<uint8_t>(std::clamp<int32_t>(ch->pending_draw, 0, 255));
    dst.pending_str = static_cast<uint8_t>(std::clamp<int32_t>(ch->pending_str, 0, 255));
    dst.pending_exhaust = static_cast<uint8_t>(ch->pending_exhaust & 0xFF);
    dst.pending_rupture_str = static_cast<int16_t>(ch->pending_rupture_str);
    dst.pending_enemy_idx = static_cast<int8_t>(std::clamp<int32_t>(ch->pending_enemy_idx, -1, MAX_ENEMIES - 1));
    dst.pending_curse_rank = static_cast<uint8_t>(std::clamp<int32_t>(ch->pending_curse_rank, 0, 10));
    const int nc = std::clamp<int32_t>(ch->num_candidates, 0, std::min<int32_t>(48, MAX_CHOICE_CANDS));
    dst.num_candidates = static_cast<uint8_t>(nc);
    for (int i = 0; i < nc; ++i) dst.candidates[i] = ch->candidates[i];
    for (int i = 0; i < 3; ++i) {
        int32_t cid = ch->discover_ids[i];
        dst.discover_ids[i] = (cid > 0 && cid <= NUM_CARDS) ? static_cast<CardId>(cid) : CardId::NONE;
    }
}

STS2_API void e2e_v2_set_run_odds(
    RunState* r, float card_rare_offset, float unk_monster_odds, float unk_treasure_odds,
    float unk_shop_odds, float potion_drop_odds, int32_t joss_paper_ctr)
{
    if (!r) return;
    r->card_rare_offset = card_rare_offset;
    r->unk_monster_odds = unk_monster_odds;
    r->unk_treasure_odds = unk_treasure_odds;
    r->unk_shop_odds = unk_shop_odds;
    r->potion_drop_odds = potion_drop_odds;
    if (joss_paper_ctr >= 0) r->joss_paper_ctr = static_cast<uint8_t>(joss_paper_ctr % 5);
}

STS2_API void e2e_v2_set_future_pot_opts(RunState* r, const int32_t* pot_slots, const int32_t* card_types, int32_t n) {
    if (!r || !pot_slots || !card_types) return;
    int cnt = std::clamp<int32_t>(n, 0, 3);
    for (int i = 0; i < cnt; ++i) {
        r->future_pot_slot[i] = static_cast<uint8_t>(std::clamp<int32_t>(pot_slots[i], 0, MAX_POTIONS - 1));
        r->future_pot_rar[i] = r->event_opts[i].param;
        r->future_pot_type[i] = static_cast<uint8_t>(std::clamp<int32_t>(card_types[i], 0, 3));
        r->event_opts[i].sub_param = r->future_pot_type[i];
    }
}

STS2_API void e2e_v2_set_fake_shop(RunState* r, int32_t in_fake_shop, const int32_t* relic_ids, const int32_t* prices, const uint8_t* sold) {
    if (!r) return;
    r->in_fake_shop = in_fake_shop ? 1 : 0;
    if (!in_fake_shop) return;
    for (int i = 0; i < 6; ++i) {
        int32_t rid = relic_ids ? relic_ids[i] : 0;
        uint16_t cat = (rid > 0 && rid <= NUM_RELICS) ? find_relic_catalog_idx_by_id(static_cast<RelicId>(rid)) : uint16_t(0xFFFF);
        r->fake_shop_cats[i] = cat;
        r->fake_shop_prices[i] = prices ? static_cast<int16_t>(prices[i]) : 50;
        r->fake_shop_sold[i] = (sold && sold[i]) || cat == 0xFFFF ? 1 : 0;
    }
}

STS2_API void e2e_v2_set_combat_extra(
    RunState* r, uint16_t history_last_atk_packed, int32_t manual_cards_played_turn, int32_t paels_legion_cd,
    int32_t fake_happy_flower_ctr, int32_t fake_tea_set_ready, int32_t pollinous_core_ctr,
    uint32_t dampened_hand_mask, uint64_t dampened_draw_mask, uint64_t dampened_disc_mask)
{
    if (!r) return;
    PlayerState& p = r->combat.player;
    p.history_last_atk_packed = history_last_atk_packed;
    if (manual_cards_played_turn >= 0) p.manual_cards_played_turn = static_cast<uint8_t>(std::clamp<int32_t>(manual_cards_played_turn, 0, 255));
    if (paels_legion_cd >= 0) p.paels_legion_cd = static_cast<uint8_t>(std::clamp<int32_t>(paels_legion_cd, 0, 2));
    if (fake_happy_flower_ctr >= 0) { uint8_t v = static_cast<uint8_t>(fake_happy_flower_ctr % 5); p.fake_happy_flower_ctr = v; r->fake_happy_flower_ctr = v; }
    if (fake_tea_set_ready >= 0) { uint8_t v = fake_tea_set_ready ? 1 : 0; p.fake_tea_set_ready = v; r->fake_tea_set_ready = v; }
    if (pollinous_core_ctr >= 0) { uint8_t v = static_cast<uint8_t>(pollinous_core_ctr % 4); p.pollinous_core_ctr = v; r->pollinous_core_ctr = v; }
    if (dampened_hand_mask) for (int i = 0; i < p.hand.count && i < 32; ++i) if (dampened_hand_mask & (1u << i)) p.hand.cards[i].enchant_flags |= CEF_DAMPENED_UPG;
    if (dampened_draw_mask) for (int i = 0; i < p.draw.count && i < 64; ++i) if (dampened_draw_mask & (1ULL << i)) p.draw.cards[i].enchant_flags |= CEF_DAMPENED_UPG;
    if (dampened_disc_mask) for (int i = 0; i < p.discard.count && i < 64; ++i) if (dampened_disc_mask & (1ULL << i)) p.discard.cards[i].enchant_flags |= CEF_DAMPENED_UPG;
}

STS2_API void e2e_v3_set_v31_extra(RunState* r, const LiveRunV31Extra* x) {
    if (!r || !x) return;
    r->bone_tea_left             = static_cast<uint8_t>(std::clamp<int32_t>(x->bone_tea_left, 0, 10));
    r->ember_tea_left            = static_cast<uint8_t>(std::clamp<int32_t>(x->ember_tea_left, 0, 10));
    r->tea_discourtesy_left      = static_cast<uint8_t>(std::clamp<int32_t>(x->tea_discourtesy_left, 0, 10));
    r->fur_coat_act              = (x->fur_coat_act >= 0 && x->fur_coat_act <= 2) ? static_cast<uint8_t>(x->fur_coat_act + 1) : uint8_t(0xFF);
    for (int i = 0; i < 19; ++i) r->fur_coat_marked[i] = x->fur_coat_marked[i];
    r->sword_of_stone_elites     = static_cast<uint8_t>(std::clamp<int32_t>(x->sword_of_stone_elites, 0, 10));
    r->paels_wing_sacrifices     = static_cast<uint8_t>(std::clamp<int32_t>(x->paels_wing_sacrifices, 0, 10));
    r->glass_eye_left            = static_cast<uint8_t>(std::clamp<int32_t>(x->glass_eye_left, 0, 10));
    r->paels_tooth_count         = static_cast<uint8_t>(std::clamp<int32_t>(x->paels_tooth_count, 0, 10));
    r->wongo_ticket_combats_left = static_cast<uint8_t>(std::clamp<int32_t>(x->wongo_ticket_combats_left, 0, 10));
    r->toy_box_wax_count         = static_cast<uint8_t>(std::clamp<int32_t>(x->toy_box_wax_count, 0, 10));
    r->toy_box_wax_melted        = static_cast<uint8_t>(std::clamp<int32_t>(x->toy_box_wax_melted, 0, 10));
    r->toy_box_combats_seen      = static_cast<uint8_t>(std::clamp<int32_t>(x->toy_box_combats_seen, 0, 30));
    r->golden_compass_act        = (x->golden_compass_act >= 0 && x->golden_compass_act <= 2) ? static_cast<uint8_t>(x->golden_compass_act + 1) : uint8_t(0xFF);
    r->event_page_step           = static_cast<uint8_t>(std::clamp<int32_t>(x->event_page_step, 0, 20));
    r->endless_conveyor_grabs    = static_cast<uint8_t>(std::clamp<int32_t>(x->endless_conveyor_grabs, 0, 20));
    r->event_combat_tag          = static_cast<uint8_t>(std::clamp<int32_t>(x->event_combat_tag, 0, 15));
    if (x->fake_tea_set_ready >= 0) { r->fake_tea_set_ready = x->fake_tea_set_ready ? 1 : 0; r->combat.player.fake_tea_set_ready = r->fake_tea_set_ready; }
    if (x->pollinous_core_ctr >= 0) { r->pollinous_core_ctr = static_cast<uint8_t>(x->pollinous_core_ctr % 4); r->combat.player.pollinous_core_ctr = r->pollinous_core_ctr; }
    if (x->fake_happy_flower_ctr >= 0) { r->fake_happy_flower_ctr = static_cast<uint8_t>(x->fake_happy_flower_ctr % 5); r->combat.player.fake_happy_flower_ctr = r->fake_happy_flower_ctr; }
    r->card_reward_can_reroll = x->card_reward_can_reroll ? 1 : 0;
    for (int i = 0; i < 3; ++i) {
        int32_t rid = x->event_give_relic_ids[i];
        r->event_give_relic_cat[i] = (rid > 0 && rid <= NUM_RELICS) ? find_relic_catalog_idx_by_id(static_cast<RelicId>(rid)) : uint16_t(0xFFFF);
    }
    r->combat.debt_gold_lost = static_cast<int16_t>(std::clamp<int32_t>(x->debt_gold_lost, 0, 30000));
    r->pending_spec_relic_cnt = static_cast<uint8_t>(std::clamp<int32_t>(x->pending_spec_relic_cnt, 0, 10));
    r->pending_spec_pot_cnt   = static_cast<uint8_t>(std::clamp<int32_t>(x->pending_spec_pot_cnt, 0, 10));
    r->pending_spec_card_cnt  = static_cast<uint8_t>(std::clamp<int32_t>(x->pending_spec_card_cnt, 0, 10));
    if (r->phase == PHASE_COMBAT) {
        uint16_t& erf = r->combat.player.event_relic_mask;
        if (r->bone_tea_left > 0)        erf |= ERF_BONE_TEA_ACTIVE;
        if (r->ember_tea_left > 0)       erf |= ERF_EMBER_TEA_ACTIVE;
        if (r->tea_discourtesy_left > 0) erf |= ERF_TEA_DISCOURTESY;
        r->combat.player.relic_flags2 |= static_cast<uint8_t>(x->extra_rrf2 & 0xFFu);
    }
}

STS2_API void e2e_v3_set_silent_extra(RunState* r, const LiveSilentExtra* s) {
    if (!r || !s) return;
    const uint8_t ch = (s->character == CHAR_DEFECT) ? CHAR_DEFECT :
                       (s->character == CHAR_REGENT) ? CHAR_REGENT :
                       (s->character == CHAR_NECROBINDER) ? CHAR_NECROBINDER :
                       (s->character == CHAR_FOOL) ? CHAR_FOOL :
                       (s->character == CHAR_SILENT) ? CHAR_SILENT : CHAR_IRONCLAD;
    r->character = ch;
    PlayerState& p = r->combat.player;
    p.character = ch;
    p.silent_relic_mask = r->silent_relic_mask;
    p.fool_relic_mask = r->fool_relic_mask;
    p.necro_relic_mask = r->necro_relic_mask;
    p.regent_relic_mask = r->regent_relic_mask;
    p.defect_relic_mask = r->defect_relic_mask;
    p.cards_drawn_combat = s->cards_drawn_combat;
    p.shivs_played_turn = s->shivs_played_turn;
    p.discards_this_turn = s->discards_this_turn;
    p.sly_triggered_turn = s->sly_triggered_turn;

    if (s->sly_hand_mask) {
        for (int i = 0; i < p.hand.count && i < 32; ++i)
            if (s->sly_hand_mask & (1u << i)) p.hand.cards[i].enchant_flags |= CEF_SLY_TURN;
    }
    if (s->sly_combat_hand_mask) {
        for (int i = 0; i < p.hand.count && i < 32; ++i)
            if (s->sly_combat_hand_mask & (1u << i)) p.hand.cards[i].enchant_flags |= CEF_SLY_COMBAT;
    }
    if (s->sly_draw_mask) {
        for (int i = 0; i < p.draw.count && i < 64; ++i)
            if (s->sly_draw_mask & (1ULL << i)) p.draw.cards[i].enchant_flags |= CEF_SLY_COMBAT;
    }
    if (s->sly_disc_mask) {
        for (int i = 0; i < p.discard.count && i < 64; ++i)
            if (s->sly_disc_mask & (1ULL << i)) p.discard.cards[i].enchant_flags |= CEF_SLY_COMBAT;
    }

    const int np = std::clamp<int32_t>(s->extra_p_pow_count, 0, 32);
    for (int i = 0; i < np; ++i) {
        if (s->extra_p_pow_ids[i] > 0 && s->extra_p_pow_amts[i] != 0)
            p.powers.set(static_cast<PowerId>(s->extra_p_pow_ids[i]), s->extra_p_pow_amts[i]);
    }
    for (int ei = 0; ei < r->combat.num_enemies && ei < MAX_ENEMIES; ++ei) {
        const int ne = std::clamp<int32_t>(s->extra_e_pow_count[ei], 0, 12);
        for (int k = 0; k < ne; ++k) {
            uint16_t pid = s->extra_e_pow_ids[ei * 12 + k];
            int16_t pamt = s->extra_e_pow_amts[ei * 12 + k];
            if (pid > 0 && pamt != 0)
                r->combat.enemies[ei].powers.set(static_cast<PowerId>(pid), pamt);
        }
    }

    const int nm = std::clamp<int>(s->nightmare_count, 0, MAX_NIGHTMARE_SLOTS);
    p.nightmare_count = static_cast<uint8_t>(nm);
    for (int i = 0; i < nm; ++i) {
        CardInstance ci{};
        ci.id = static_cast<CardId>(s->nightmare_ids[i]);
        ci.flags = s->nightmare_flags[i];
        ci.misc = s->nightmare_misc[i];
        ci.cost_override = -1;
        if (s->nightmare_ench[i] != 0) unpack_card_enchant(ci, s->nightmare_ench[i]);
        p.nightmare_slots[i].card = ci;
        p.nightmare_slots[i].copies = s->nightmare_copies[i] ? s->nightmare_copies[i] : uint8_t(3);
    }
}

STS2_API void e2e_v3_set_fool_extra(RunState* r, const LiveFoolExtra* f) {
    if (!r || !f) return;
    PlayerState& p = r->combat.player;
    p.fool_relic_mask     = r->fool_relic_mask;
    p.arrow_slots_total   = f->arrow_slots_total;
    p.arrow_slots_avail   = f->arrow_slots_avail;
    p.wah_started_turn    = f->wah_started_turn;
    p.cho_started_turn    = f->cho_started_turn;
    p.ki_started_turn     = f->ki_started_turn;
    p.melody_reset_epoch  = 0;
    p.lullaby_paid_mask   = (f->fool_turn_flags & FTF_LULLABY_PROCCD) ? uint16_t(1u) : uint16_t(0u);
    p.baton_paid_mask     = (f->fool_turn_flags & FTF_BATON_PROCCD)   ? uint16_t(1u) : uint16_t(0u);
    p.in_arrow_shot_attack = 0;
    // v0.115.0: ShowOffPower persists across turns -> reconstruct fallback ShowOffSlot(s) when synced active!
    {
        const int16_t so_amt = p.powers.get(PowerId::SHOW_OFF_POWER);
        if (so_amt > 0 && p.showoff_count == 0) {
            auto scan_pile = [&](const auto& pile) {
                for (int i = 0; i < pile.count && p.showoff_count < MAX_SHOWOFF_SLOTS; ++i) {
                    if (pile.cards[i].id == CardId::SHOW_OFF) {
                        const uint8_t inc = (pile.cards[i].flags & CF_UPGRADED) ? uint8_t(4) : uint8_t(3);
                        p.showoff_slots[p.showoff_count++] = ShowOffSlot{pile.cards[i].sort_key, pile.cards[i].deck_slot, inc};
                        return true;
                    }
                }
                return false;
            };
            if (!scan_pile(p.exhaust) && !scan_pile(p.discard) && !scan_pile(p.hand)) {
                scan_pile(p.draw);
            }
            if (p.showoff_count == 0) {
                p.showoff_slots[p.showoff_count++] = ShowOffSlot{0, 0xFF, static_cast<uint8_t>(std::clamp<int>(so_amt, 1, 255))};
            }
        }
    }
    p.first_wah_ordinal   = (f->wah_started_turn > 0) ? uint16_t(0xFFFF) : uint16_t(0);
    p.first_cho_ordinal   = (f->cho_started_turn > 0) ? uint16_t(0xFFFF) : uint16_t(0);
    p.first_ki_ordinal    = (f->ki_started_turn  > 0) ? uint16_t(0xFFFF) : uint16_t(0);
    p.fool_turn_flags     = f->fool_turn_flags;
    p.encore_played_since = f->encore_played_since;
    p.ennui_sadness_amt   = f->ennui_sadness_amt;
    p.sadness_generated_combat = f->sadness_generated_combat;
    p.orb_slot_count      = std::min<uint8_t>(f->orb_slot_count, static_cast<uint8_t>(MAX_ORBS));
    p.orb_count           = std::min<uint8_t>(f->orb_count, static_cast<uint8_t>(MAX_ORBS));
    for (int oi = 0; oi < MAX_ORBS; ++oi) {
        if (oi < p.orb_count) {
            p.orbs[oi].type   = f->orb_types[oi];
            p.orbs[oi].charge = f->orb_charges[oi];
        } else {
            p.orbs[oi] = OrbSlot{};
        }
    }
    for (int ei = 0; ei < MAX_ENEMIES; ++ei) {
        r->combat.enemies[ei].impaled_arrows  = f->enemy_impaled_arrows[ei];
        r->combat.enemies[ei].impaled_hit_ctr = f->enemy_impaled_hit_ctr[ei];
        sync_enemy_impaled_power(r->combat.enemies[ei]);
    }
    bool any_misc = false;
    for (int di = 0; di < r->deck_count && di < 80; ++di) {
        if (f->deck_misc[di] != 0) {
            r->deck[di].misc = f->deck_misc[di];
            any_misc = true;
        }
    }
    if (any_misc && r->phase == PHASE_DECK_SELECT && r->deck_sel_purpose != DSEL_NONE) {
        build_deck_select_groups(*r, r->deck_sel_purpose, r->deck_sel_enchant_id);
    }
    if (f->toric_turns > 0 || f->automation_cards_left > 0) {
        for (int pk = 0; pk < p.powers.count; ++pk) {
            if (f->toric_turns > 0 && p.powers.slots[pk].id == PowerId::TORIC_TOUGHNESS_POWER)
                p.powers.slots[pk].skip_next_tick = f->toric_turns;
            else if (f->automation_cards_left > 0 && p.powers.slots[pk].id == PowerId::AUTOMATION_POWER)
                p.powers.slots[pk].skip_next_tick = f->automation_cards_left;
        }
    }
}

STS2_API void e2e_v3_set_necro_extra(RunState* r, const LiveNecroExtra* n) {
    if (!r || !n) return;
    PlayerState& p = r->combat.player;
    p.necro_relic_mask       = r->necro_relic_mask;
    p.osty_hp                = std::max<int16_t>(0, n->osty_hp);
    p.osty_max_hp            = std::max<int16_t>(0, n->osty_max_hp);
    p.osty_alive             = (n->osty_alive && p.osty_hp > 0) ? 1 : 0;
    p.osty_ever_summoned     = (n->osty_ever_summoned || p.osty_alive || p.osty_max_hp > 0) ? 1 : 0;
    p.osty_attacks_turn      = n->osty_attacks_turn;
    p.necro_turn_flags       = n->necro_turn_flags;
    p.ethereal_played_combat = n->ethereal_played_combat;
    p.non_initial_draws_turn = n->non_initial_draws_turn;
    p.attacks_started_turn   = n->attacks_started_turn;
    auto apply_replay = [&](CardInstance& card, uint8_t raw_r) noexcept {
        // Subtract uniform SoldiersStew Strike replay stacks so we NEVER double-count with p.soldiers_stew_stacks!
        int eff_r = static_cast<int>(raw_r);
        if (p.soldiers_stew_stacks > 0 && is_strike_card(card.id)) {
            eff_r = std::max(0, eff_r - static_cast<int>(p.soldiers_stew_stacks));
        }
        uint8_t clamped = static_cast<uint8_t>(std::clamp(eff_r, 0, 7));
        card.enchant_flags = static_cast<uint8_t>((card.enchant_flags & ~CEF_REPLAY_MASK) | (clamped << CEF_REPLAY_SHIFT));
    };
    for (int i = 0; i < p.hand.count && i < 10; ++i) {
        p.hand.cards[i].cost_delta_combat = n->hand_cost_delta_combat[i];
        apply_replay(p.hand.cards[i], n->hand_replay_count[i]);
        if (n->hand_played_turn_mask & (1u << i)) p.hand.cards[i].enchant_flags |= CEF_PLAYED_TURN;
    }
    for (int i = 0; i < p.draw.count && i < 80; ++i) {
        p.draw.cards[i].cost_delta_combat = n->draw_cost_delta_combat[i];
        apply_replay(p.draw.cards[i], n->draw_replay_count[i]);
        if (n->draw_played_turn_mask[i >> 3] & (1u << (i & 7))) p.draw.cards[i].enchant_flags |= CEF_PLAYED_TURN;
    }
    for (int i = 0; i < p.discard.count && i < 80; ++i) {
        p.discard.cards[i].cost_delta_combat = n->disc_cost_delta_combat[i];
        apply_replay(p.discard.cards[i], n->disc_replay_count[i]);
        if (n->disc_played_turn_mask[i >> 3] & (1u << (i & 7))) p.discard.cards[i].enchant_flags |= CEF_PLAYED_TURN;
    }
    for (int i = 0; i < p.exhaust.count && i < 80; ++i) {
        p.exhaust.cards[i].cost_delta_combat = n->exh_cost_delta_combat[i];
        apply_replay(p.exhaust.cards[i], n->exh_replay_count[i]);
    }
}

STS2_API void e2e_v3_set_regent_extra(RunState* r, const LiveRegentExtra* reg) {
    if (!r || !reg) return;
    PlayerState& p = r->combat.player;
    p.regent_relic_mask      = r->regent_relic_mask;
    r->galactic_dust_ctr     = static_cast<uint8_t>(reg->galactic_dust_ctr % 10);
    p.galactic_dust_ctr      = r->galactic_dust_ctr;
    p.stars                  = reg->stars;
    p.stars_gained_turn      = reg->stars_gained_turn;
    p.stars_spent_turn       = reg->stars_spent_turn;
    p.cards_generated_combat = reg->cards_generated_combat;
    p.regent_turn_flags      = reg->regent_turn_flags;
    p.void_form_played_turn  = reg->void_form_played_turn;
    p.forge_total_combat     = reg->forge_total_combat;
    p.orbit_inst_cnt         = std::min<uint8_t>(reg->orbit_inst_cnt, 4);
    for (int i = 0; i < 4; ++i) {
        p.orbit_inst_spent[i] = (i < p.orbit_inst_cnt) ? static_cast<uint8_t>(reg->orbit_inst_spent[i] % 4) : uint8_t(0);
    }
    p.monologue_inst_cnt = std::min<uint8_t>(reg->monologue_inst_cnt, 4);
    for (int i = 0; i < 4; ++i) {
        p.monologue_inst_applied[i] = (i < p.monologue_inst_cnt)
            ? static_cast<uint8_t>(std::clamp<int16_t>(reg->monologue_inst_applied[i], 0, 255))
            : uint8_t(0);
    }
    for (int ei = 0; ei < MAX_ENEMIES; ++ei) {
        r->combat.enemies[ei].atk_hits_taken_turn = reg->enemy_atk_hits_turn[ei];
    }
    if (reg->forge_total_combat > 0) {
        const int16_t blade_misc = static_cast<int16_t>(std::min<uint16_t>(9999, reg->forge_total_combat));
        for (int i = 0; i < p.exhaust.count && i < MAX_PILE; ++i) {
            if (p.exhaust.cards[i].id == CardId::SOVEREIGN_BLADE) {
                p.exhaust.cards[i].misc = blade_misc;
            }
        }
    }
    for (int i = 0; i < p.hand.count && i < 10; ++i) {
        if (reg->hand_star_cost_ov[i] == 0) {
            const CardMeta cm = get_card_meta(p.hand.cards[i].id);
            if (cm.star_cost > 0 && !(cm.meta_flags & CMF_XSTAR) &&
                get_card_star_cost_in_combat(r->combat, p.hand.cards[i], cm) > 0) {
                // Independent star_free_flags never clobbers energy cost (even under Snecko/Transfigure)!
                p.hand.cards[i].star_free_flags |= SFF_FREE_TURN;
            }
        }
    }
}

STS2_API void e2e_v3_set_defect_extra(RunState* r, const LiveDefectExtra* df) {
    if (!r || !df) return;
    PlayerState& p = r->combat.player;
    p.defect_relic_mask          = r->defect_relic_mask;
    p.defect_turn_flags          = df->defect_turn_flags;
    p.metronome_orbs_channeled   = df->metronome_orbs_channeled;
    p.lightning_channeled_combat = df->lightning_channeled_combat;
    p.energy_spent_turn          = df->energy_spent_turn;
    p.first_in_series_plays_turn = df->first_in_series_plays_turn;
    p.feral_zero_atks_turn       = df->feral_zero_atks_turn;
    p.status_drawn_turn          = df->status_drawn_turn;
    p.orbs_channeled_combat      = df->orbs_channeled_combat;
}

STS2_API int32_t e2e_v2_get_deck_group(
    const RunState* r, int32_t group_idx, int32_t* out_card_id, int32_t* out_upgraded,
    int32_t* out_ench_id, int32_t* out_ench_amt, int32_t* out_count, int32_t* out_first_deck_idx)
{
    if (!r || group_idx < 0 || group_idx >= r->num_deck_groups || group_idx >= MAX_DECK_GROUPS) return 0;
    const DeckGroupEntry& g = r->deck_groups[group_idx];
    if (out_card_id)        *out_card_id        = static_cast<int32_t>(g.id);
    if (out_upgraded)       *out_upgraded       = static_cast<int32_t>(g.upgraded);
    if (out_ench_id)        *out_ench_id        = static_cast<int32_t>(g.enchant_id);
    if (out_ench_amt)       *out_ench_amt       = static_cast<int32_t>(g.enchant_amt);
    if (out_count)          *out_count          = static_cast<int32_t>(g.count);
    if (out_first_deck_idx) *out_first_deck_idx = static_cast<int32_t>(g.first_deck_idx);
    return 1;
}

STS2_API int32_t e2e_v2_eval_run_state(
    const RunState* r, NativeCombatNetHandle* net_h,
    int32_t* out_best_env_act, int32_t* out_best_sem_type, int32_t* out_num_cands,
    int32_t* out_cand_env_acts_64, int32_t* out_cand_sem_types_64,
    float* out_cand_probs_64, float* out_cand_logits_64,
    float* out_v_win, float* out_v_mile, float* out_v_combat)
{
    if (!r || !net_h || !net_h->net.loaded) return -1;

    uint8_t cm[OBS_MAX_CANDS];
    int32_t cea[OBS_MAX_CANDS];
    int16_t csem[OBS_MAX_CANDS];
    float   lg[OBS_MAX_CANDS];
    float   vw = 0.0f, vm = 0.0f, vc = 0.0f;

    eval_single_run_state(net_h, *r, cm, cea, csem, lg, &vw, &vm, &vc);

    const bool allow_xclass = net_h->net.cfg.allow_cross_class();
    auto is_supported = [&](CardId cid) noexcept -> bool {
        if (allow_xclass) {
            return cid == CardId::SPLASH ||
                   is_ironclad_supported_card(cid) || is_silent_supported_card(cid) ||
                   is_fool_supported_card(cid) || is_necrobinder_supported_card(cid) ||
                   is_regent_supported_card(cid) || is_defect_supported_card(cid);
        }
        if (r->character == CHAR_DEFECT) return is_defect_supported_card(cid);
        if (r->character == CHAR_REGENT) return is_regent_supported_card(cid);
        if (r->character == CHAR_NECROBINDER) return is_necrobinder_supported_card(cid);
        if (r->character == CHAR_FOOL) return is_fool_supported_card(cid);
        if (r->character == CHAR_SILENT) return is_silent_supported_card(cid);
        return is_ironclad_supported_card(cid);
    };
    auto is_banned_relic_live = [&](uint16_t rcat) noexcept -> bool {
        return allow_xclass ? false : is_banned_cross_class_relic_cat(rcat);
    };
    {
        auto is_banned_live_cand = [&](int32_t act) noexcept -> bool {
            switch (r->phase) {
                case PHASE_ANCIENT:
                case PHASE_EVENT:
                    if (act >= E2E_ACT_OPT_START && act < E2E_ACT_OPT_START + r->num_event_opts) {
                        const auto& opt = r->event_opts[act - E2E_ACT_OPT_START];
                        if (is_banned_relic_live(opt.relic_cat_idx)) return true;
                        if ((opt.effect_kind == EVFX_GAIN_CARD || opt.effect_kind == EVFX_TRANSFORM_BASIC_TO) &&
                            opt.card_id != CardId::NONE && !is_supported(opt.card_id)) return true;
                    }
                    return false;
                case PHASE_CARD_REWARD:
                    if (act >= E2E_ACT_OPT_START && act < E2E_ACT_OPT_START + std::min<int>(4, r->num_card_offers))
                        return !is_supported(r->card_offers[act - E2E_ACT_OPT_START].id);
                    if (act >= ACT_EXT_CARD_TAKE_START && act < ACT_EXT_CARD_TAKE_START + r->num_card_offers)
                        return !is_supported(r->card_offers[act - ACT_EXT_CARD_TAKE_START].id);
                    return false;
                case PHASE_SHOP:
                    if (r->in_fake_shop) {
                        if (act >= E2E_ACT_SHOP_START && act < E2E_ACT_SHOP_START + 6)
                            return is_banned_relic_live(r->fake_shop_cats[act - E2E_ACT_SHOP_START]);
                        return false;
                    }
                    if (act >= E2E_ACT_SHOP_START && act < E2E_ACT_SHOP_START + 7)
                        return !is_supported(r->shop.cards[act - E2E_ACT_SHOP_START].id);
                    if (act >= E2E_ACT_SHOP_START + 7 && act < E2E_ACT_SHOP_START + 10)
                        return is_banned_relic_live(r->shop.relics[act - E2E_ACT_SHOP_START - 7].catalog_idx);
                    return false;
                case PHASE_TREASURE:
                case PHASE_RELIC_REWARD:
                    if (act == E2E_ACT_OPT_START + 0 && is_banned_relic_live(r->offered_relic_cat)) return true;
                    return false;
                default:
                    return false;
            }
        };
        int unbanned = 0;
        for (int c = 0; c < OBS_MAX_CANDS; ++c) if (cm[c] && !is_banned_live_cand(cea[c])) unbanned++;
        if (unbanned > 0) {
            for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                if (cm[c] && is_banned_live_cand(cea[c])) { cm[c] = 0; lg[c] = -1e9f; }
            }
        }
    }

    int32_t out_cea[OBS_MAX_CANDS] = {};
    int32_t out_csem[OBS_MAX_CANDS] = {};
    float   out_lg[OBS_MAX_CANDS];
    for (int c = 0; c < OBS_MAX_CANDS; ++c) out_lg[c] = -1e9f;
    int32_t best_c = -1;
    float max_l = -1e30f;
    int32_t n_cands = 0;
    for (int c = 0; c < OBS_MAX_CANDS; ++c) {
        if (cm[c]) {
            out_cea[n_cands]  = cea[c];
            out_csem[n_cands] = static_cast<int32_t>(csem[c]);
            out_lg[n_cands]   = lg[c];
            if (lg[c] > max_l) { max_l = lg[c]; best_c = n_cands; }
            n_cands++;
        }
    }
    if (best_c < 0) best_c = 0;

    float probs[OBS_MAX_CANDS] = {};
    float sum_e = 0.0f;
    for (int c = 0; c < n_cands; ++c) { probs[c] = std::exp(out_lg[c] - max_l); sum_e += probs[c]; }
    if (sum_e > 0.0f) { const float inv = 1.0f / sum_e; for (int c = 0; c < n_cands; ++c) probs[c] *= inv; }

    if (out_best_env_act)  *out_best_env_act  = out_cea[best_c];
    if (out_best_sem_type) *out_best_sem_type = out_csem[best_c];
    if (out_num_cands)     *out_num_cands     = n_cands;
    if (out_cand_env_acts_64)  std::memcpy(out_cand_env_acts_64, out_cea, sizeof(int32_t) * OBS_MAX_CANDS);
    if (out_cand_sem_types_64) std::memcpy(out_cand_sem_types_64, out_csem, sizeof(int32_t) * OBS_MAX_CANDS);
    if (out_cand_probs_64)  std::memcpy(out_cand_probs_64, probs, sizeof(float) * OBS_MAX_CANDS);
    if (out_cand_logits_64) std::memcpy(out_cand_logits_64, out_lg, sizeof(float) * OBS_MAX_CANDS);
    if (out_v_win)    *out_v_win    = vw;
    if (out_v_mile)   *out_v_mile   = vm;
    if (out_v_combat) *out_v_combat = vc;
    return best_c;
}

STS2_API void e2e_v2_lockstep_combat_step_v2(RunState* r, int32_t env_act, LockStepCombatOut* out) {
    if (!out) return;
    std::memset(out, 0, sizeof(LockStepCombatOut));
    if (!r) return;
    CombatState& s = r->combat;
    bool ok = step_action(s, env_act);
    out->ok = ok ? 1 : 0;
    out->done = s.done ? 1 : 0;
    out->choice_mode = static_cast<int32_t>(s.choice.mode);
    out->p_hp = s.player.hp;
    out->p_blk = s.player.block;
    out->p_en = s.player.energy;
    out->p_str = s.player.powers.get(PowerId::STRENGTH_POWER);
    out->p_dex = s.player.powers.get(PowerId::DEXTERITY_POWER);
    out->p_vuln = s.player.powers.get(PowerId::VULNERABLE_POWER);
    out->p_weak = s.player.powers.get(PowerId::WEAK_POWER);
    out->p_frail = s.player.powers.get(PowerId::FRAIL_POWER);
    out->hand_cnt = s.player.hand.count;
    out->draw_cnt = s.player.draw.count;
    out->disc_cnt = s.player.discard.count;
    out->exh_cnt = s.player.exhaust.count;
    out->num_enemies = s.num_enemies;
    for (int i = 0; i < 6 && i < s.num_enemies; ++i) {
        out->e_hp[i] = s.enemies[i].hp;
        out->e_blk[i] = s.enemies[i].block;
        out->e_alive[i] = s.enemies[i].alive ? 1 : 0;
        out->e_str[i] = s.enemies[i].powers.get(PowerId::STRENGTH_POWER);
        out->e_vuln[i] = s.enemies[i].powers.get(PowerId::VULNERABLE_POWER);
        out->e_weak[i] = s.enemies[i].powers.get(PowerId::WEAK_POWER);
    }
}

STS2_API int32_t e2e_v2_compare_obs_pair(
    const RunState* sim_r, const RunState* live_r, NativeCombatNetHandle* net_h,
    int32_t* out_glob_diffs, int32_t* out_rel_diffs, int32_t* out_act_same,
    int32_t* out_first_glob_idx, float* out_first_glob_sim, float* out_first_glob_live,
    int32_t* out_first_rel_idx, float* out_max_logit_diff)
{
    if (!sim_r || !live_r || !net_h) return 0;
    uint8_t cm1[OBS_MAX_CANDS], cm2[OBS_MAX_CANDS];
    int32_t cea1[OBS_MAX_CANDS], cea2[OBS_MAX_CANDS];
    int16_t cs1[OBS_MAX_CANDS], cs2[OBS_MAX_CANDS];
    float lg1[OBS_MAX_CANDS], lg2[OBS_MAX_CANDS];
    float g1[OBS_GLOBAL_F], g2[OBS_GLOBAL_F], rel1[OBS_RELIC_BITS], rel2[OBS_RELIC_BITS];
    float vw1, vm1, vc1, vw2, vm2, vc2;
    eval_single_run_state(net_h, *sim_r, cm1, cea1, cs1, lg1, &vw1, &vm1, &vc1, g1, rel1);
    eval_single_run_state(net_h, *live_r, cm2, cea2, cs2, lg2, &vw2, &vm2, &vc2, g2, rel2);

    int gd = 0, fg = -1;
    for (int i = 0; i < OBS_GLOBAL_F; ++i) {
        if (std::fabs(g1[i] - g2[i]) > 1e-4f) { if (fg < 0) fg = i; gd++; }
    }
    int rd = 0, fr = -1;
    for (int i = 0; i < OBS_RELIC_BITS; ++i) {
        if (std::fabs(rel1[i] - rel2[i]) > 1e-4f) { if (fr < 0) fr = i; rd++; }
    }
    int b1 = 0, b2 = 0; float m1 = -1e30f, m2 = -1e30f, max_ld = 0.0f;
    for (int i = 0; i < OBS_MAX_CANDS; ++i) {
        if (cm1[i] && lg1[i] > m1) { m1 = lg1[i]; b1 = i; }
        if (cm2[i] && lg2[i] > m2) { m2 = lg2[i]; b2 = i; }
        if (cm1[i] && cm2[i] && cea1[i] == cea2[i]) max_ld = std::max(max_ld, std::fabs(lg1[i] - lg2[i]));
    }
    if (out_glob_diffs) *out_glob_diffs = gd;
    if (out_rel_diffs) *out_rel_diffs = rd;
    if (out_act_same) *out_act_same = (cea1[b1] == cea2[b2]) ? 1 : 0;
    if (out_first_glob_idx) *out_first_glob_idx = fg;
    if (out_first_glob_sim) *out_first_glob_sim = (fg >= 0) ? g1[fg] : 0.0f;
    if (out_first_glob_live) *out_first_glob_live = (fg >= 0) ? g2[fg] : 0.0f;
    if (out_first_rel_idx) *out_first_rel_idx = fr;
    if (out_max_logit_diff) *out_max_logit_diff = max_ld;
    return 1;
}

// 6-Character Strict No-S/L Pure CPU INT8 PIMC-DAG-MCTS (`v11` Champion & `v10_fast` Ultra-Fast CPU Parity!)
// Full parity with search_c_api.cpp:
//   - Zero-NN Exact Final-Boss 1-Turn Lethal (incl. potions, 0% FP)
//   - Mathematically 0%-FP Zero-Death Lethal-Incoming Survival Solver (hard-prunes dead ends, injects survival prior)
//   - Carry-Over Relic Priming (Happy Flower, Pendulum, Pollinous Core, Pen Nib, Nunchaku, Tuning Fork, etc.)
//   - 100%-Lossless Forced-END_TURN Auto-Chaining (`use_auto_chain=1`)
//   - Anti-Clairvoyance Hybrid Horizon (`max_eot_depth=1` Hallways/Elites, `boss_max_eot_depth=0` Bosses)
//   - Zero-ABI Strict No-S/L Same-Turn Subtree Reuse (`use_tree_reuse=1`) + Equal-World Normalized Aggregation
//   - Adaptive Contested/Boss Extension + Exact Mathematical Visit/Q-Lock Early-Stop
//   - Anti-Noise Hysteresis Flip Guard (`select_mode=7`) + Pure-NN Secondary `aux_hp` Tie-Break (`v26` `.bin`!)
static constexpr int32_t MAX_LIVE_WORLDS = 32;

struct LiveMctsPool {
    sts2::search::SearchConfigV3 scfg;
    std::vector<sts2::search::WorldTreeV3> trees;
    E2Ev3NetScratch batch_scratch;
    int32_t last_chosen_act = -1;
    int32_t profile = 0; // 0 = Hybrid Champion, 1 = Fast Hybrid, 2 = Ultra-Fast, 3 = Max-WR Heavyweight

    // Preallocated per-world parallel staging obs buffers [W]
    std::vector<float>   s_globals;
    std::vector<float>   s_relics;
    std::vector<int32_t> s_act_types;
    std::vector<int32_t> s_act_eids;
    std::vector<float>   s_act_feats;
    std::vector<int32_t> s_deck_eids;
    std::vector<uint8_t> s_deck_counts;
    std::vector<uint8_t> s_deck_meta;
    std::vector<int32_t> s_relic_eids;
    std::vector<int16_t> s_p_pwr_ids;
    std::vector<int16_t> s_p_pwr_amts;
    std::vector<uint8_t> s_e_pwr_tok;
    std::vector<int16_t> s_e_pwr_ids;
    std::vector<int16_t> s_e_pwr_amts;
    std::vector<uint8_t> s_cm;
    std::vector<int16_t> s_cand_src;
    std::vector<int16_t> s_cand_dst;
    std::vector<int16_t> s_csem;
    std::vector<float>   s_cand_feats;
    std::vector<int32_t> s_cea;
    std::vector<uint8_t> s_is_macro;

    // Preallocated flat compacted unique-leaf batch buffers (zero per-search heap allocs!)
    std::vector<float>   b_globals;
    std::vector<float>   b_relics;
    std::vector<int32_t> b_act_types;
    std::vector<int32_t> b_act_eids;
    std::vector<float>   b_act_feats;
    std::vector<int32_t> b_deck_eids;
    std::vector<uint8_t> b_deck_counts;
    std::vector<uint8_t> b_deck_meta;
    std::vector<int32_t> b_relic_eids;
    std::vector<int16_t> b_p_pwr_ids;
    std::vector<int16_t> b_p_pwr_amts;
    std::vector<uint8_t> b_e_pwr_tok;
    std::vector<int16_t> b_e_pwr_ids;
    std::vector<int16_t> b_e_pwr_amts;
    std::vector<uint8_t> b_cm;
    std::vector<int16_t> b_cand_src;
    std::vector<int16_t> b_cand_dst;
    std::vector<int16_t> b_csem;
    std::vector<float>   b_cand_feats;
    std::vector<int32_t> b_cea;
    std::vector<uint8_t> b_is_macro;
    std::vector<uint8_t> b_skip_pol;
    std::vector<float>   b_lg;
    std::vector<float>   b_vw;
    std::vector<float>   b_vm;
    std::vector<float>   b_vc;
    std::vector<float>   b_ahp;

    inline void hash_staging_slot(int32_t w, uintptr_t net_id, uint64_t& h1, uint64_t& h2) const noexcept {
        const size_t sw = static_cast<size_t>(w);
        hash_obs_arrays_128(
            net_id,
            s_globals.data()     + sw * OBS_GLOBAL_F,
            s_relics.data()      + sw * OBS_RELIC_BITS,
            s_act_types.data()   + sw * OBS_MAX_ACTIVE,
            s_act_eids.data()    + sw * OBS_MAX_ACTIVE,
            s_act_feats.data()   + sw * OBS_MAX_ACTIVE * OBS_TOKEN_F,
            s_deck_eids.data()   + sw * OBS_MAX_DECK_BAG,
            s_deck_counts.data() + sw * OBS_MAX_DECK_BAG * 3,
            s_deck_meta.data()   + sw * OBS_MAX_DECK_BAG * 2,
            s_relic_eids.data()  + sw * OBS_MAX_RELIC_BAG,
            s_p_pwr_ids.data()   + sw * OBS_MAX_POWERS,
            s_p_pwr_amts.data()  + sw * OBS_MAX_POWERS,
            s_e_pwr_tok.data()   + sw * OBS_MAX_ENEMIES,
            s_e_pwr_ids.data()   + sw * OBS_MAX_ENEMIES * OBS_MAX_POWERS,
            s_e_pwr_amts.data()  + sw * OBS_MAX_ENEMIES * OBS_MAX_POWERS,
            s_cm.data()          + sw * OBS_MAX_CANDS,
            s_cand_src.data()    + sw * OBS_MAX_CANDS,
            s_cand_dst.data()    + sw * OBS_MAX_CANDS,
            s_csem.data()        + sw * OBS_MAX_CANDS,
            s_cand_feats.data()  + sw * OBS_MAX_CANDS * OBS_CAND_F,
            s_is_macro.data()    + sw,
            h1, h2);
    }

    inline void copy_staging_to_batch(int32_t w, int32_t u) noexcept {
        const size_t sw = static_cast<size_t>(w);
        const size_t su = static_cast<size_t>(u);
        std::memcpy(b_globals.data()     + su * OBS_GLOBAL_F, s_globals.data() + sw * OBS_GLOBAL_F, sizeof(float) * OBS_GLOBAL_F);
        std::memcpy(b_relics.data()      + su * OBS_RELIC_BITS, s_relics.data() + sw * OBS_RELIC_BITS, sizeof(float) * OBS_RELIC_BITS);
        std::memcpy(b_act_types.data()   + su * OBS_MAX_ACTIVE, s_act_types.data() + sw * OBS_MAX_ACTIVE, sizeof(int32_t) * OBS_MAX_ACTIVE);
        std::memcpy(b_act_eids.data()    + su * OBS_MAX_ACTIVE, s_act_eids.data() + sw * OBS_MAX_ACTIVE, sizeof(int32_t) * OBS_MAX_ACTIVE);
        std::memcpy(b_act_feats.data()   + su * OBS_MAX_ACTIVE * OBS_TOKEN_F, s_act_feats.data() + sw * OBS_MAX_ACTIVE * OBS_TOKEN_F, sizeof(float) * OBS_MAX_ACTIVE * OBS_TOKEN_F);
        std::memcpy(b_deck_eids.data()   + su * OBS_MAX_DECK_BAG, s_deck_eids.data() + sw * OBS_MAX_DECK_BAG, sizeof(int32_t) * OBS_MAX_DECK_BAG);
        std::memcpy(b_deck_counts.data() + su * OBS_MAX_DECK_BAG * 3, s_deck_counts.data() + sw * OBS_MAX_DECK_BAG * 3, sizeof(uint8_t) * OBS_MAX_DECK_BAG * 3);
        std::memcpy(b_deck_meta.data()   + su * OBS_MAX_DECK_BAG * 2, s_deck_meta.data() + sw * OBS_MAX_DECK_BAG * 2, sizeof(uint8_t) * OBS_MAX_DECK_BAG * 2);
        std::memcpy(b_relic_eids.data()  + su * OBS_MAX_RELIC_BAG, s_relic_eids.data() + sw * OBS_MAX_RELIC_BAG, sizeof(int32_t) * OBS_MAX_RELIC_BAG);
        std::memcpy(b_p_pwr_ids.data()   + su * OBS_MAX_POWERS, s_p_pwr_ids.data() + sw * OBS_MAX_POWERS, sizeof(int16_t) * OBS_MAX_POWERS);
        std::memcpy(b_p_pwr_amts.data()  + su * OBS_MAX_POWERS, s_p_pwr_amts.data() + sw * OBS_MAX_POWERS, sizeof(int16_t) * OBS_MAX_POWERS);
        std::memcpy(b_e_pwr_tok.data()   + su * OBS_MAX_ENEMIES, s_e_pwr_tok.data() + sw * OBS_MAX_ENEMIES, sizeof(uint8_t) * OBS_MAX_ENEMIES);
        std::memcpy(b_e_pwr_ids.data()   + su * OBS_MAX_ENEMIES * OBS_MAX_POWERS, s_e_pwr_ids.data() + sw * OBS_MAX_ENEMIES * OBS_MAX_POWERS, sizeof(int16_t) * OBS_MAX_ENEMIES * OBS_MAX_POWERS);
        std::memcpy(b_e_pwr_amts.data()  + su * OBS_MAX_ENEMIES * OBS_MAX_POWERS, s_e_pwr_amts.data() + sw * OBS_MAX_ENEMIES * OBS_MAX_POWERS, sizeof(int16_t) * OBS_MAX_ENEMIES * OBS_MAX_POWERS);
        std::memcpy(b_cm.data()          + su * OBS_MAX_CANDS, s_cm.data() + sw * OBS_MAX_CANDS, sizeof(uint8_t) * OBS_MAX_CANDS);
        std::memcpy(b_cand_src.data()    + su * OBS_MAX_CANDS, s_cand_src.data() + sw * OBS_MAX_CANDS, sizeof(int16_t) * OBS_MAX_CANDS);
        std::memcpy(b_cand_dst.data()    + su * OBS_MAX_CANDS, s_cand_dst.data() + sw * OBS_MAX_CANDS, sizeof(int16_t) * OBS_MAX_CANDS);
        std::memcpy(b_csem.data()        + su * OBS_MAX_CANDS, s_csem.data() + sw * OBS_MAX_CANDS, sizeof(int16_t) * OBS_MAX_CANDS);
        std::memcpy(b_cand_feats.data()  + su * OBS_MAX_CANDS * OBS_CAND_F, s_cand_feats.data() + sw * OBS_MAX_CANDS * OBS_CAND_F, sizeof(float) * OBS_MAX_CANDS * OBS_CAND_F);
        std::memcpy(b_cea.data()         + su * OBS_MAX_CANDS, s_cea.data() + sw * OBS_MAX_CANDS, sizeof(int32_t) * OBS_MAX_CANDS);
        b_is_macro[su] = s_is_macro[sw];
    }

    void apply_profile(int32_t prof) noexcept {
        profile = prof;
        if (prof == 1) {
            // Profile 1: Fast Hybrid (`v12_fast_hybrid_8x16_sm7_pub`, 3,072-ep: 90.98% > 8x16 at 72.3% NN/ep!)
            scfg.max_eot_depth       = 1;
            scfg.boss_max_eot_depth  = 0;
            scfg.early_stop_min_sims = 8;
            scfg.ext_sims_per_world  = 0;
            scfg.boss_base_sims      = 16;
            scfg.boss_ext_sims       = 32;
            scfg.select_mode         = 7;
        } else if (prof == 2) {
            // Profile 2: Ultra-Fast CPU INT8 (`v10_fast_8x16_eot1_pub`, 3,072-ep: 90.53% at 38.3% NN/ep = 2.61x less NN!)
            scfg.max_eot_depth       = 1;
            scfg.boss_max_eot_depth  = 1;
            scfg.early_stop_min_sims = 8;
            scfg.ext_sims_per_world  = 0;
            scfg.boss_base_sims      = 0;
            scfg.boss_ext_sims       = 0;
            scfg.select_mode         = 5;
        } else if (prof == 3) {
            // Profile 3: Max-WR Heavyweight (`v9_ultra_12x16e32_b32e64_pub`, 3,072-ep: 91.50%, held-out 91.67%!)
            scfg.max_eot_depth       = 0;
            scfg.boss_max_eot_depth  = 0;
            scfg.early_stop_min_sims = 0;
            scfg.ext_sims_per_world  = 32;
            scfg.boss_base_sims      = 32;
            scfg.boss_ext_sims       = 64;
            scfg.select_mode         = 5;
        } else {
            // Profile 0 (Default): Certified v12.2 Hybrid Champion (768-pair: 92.84%, 12w x 16->24 / Boss 24->48, ~4 ms/dec!)
            scfg.max_eot_depth       = 1;
            scfg.boss_max_eot_depth  = 0;
            scfg.early_stop_min_sims = 8;
            scfg.ext_sims_per_world  = 24;
            scfg.boss_base_sims      = 24;
            scfg.boss_ext_sims       = 48;
            scfg.select_mode         = 7;
        }
        for (auto& tr : trees) tr.reuse_valid = 0;
    }

    LiveMctsPool(int32_t nw, float cp, float gm, int32_t prof = 0)
        : trees(static_cast<size_t>(std::clamp<int32_t>(nw, 1, MAX_LIVE_WORLDS)))
    {
        const int32_t W = std::clamp<int32_t>(nw, 1, MAX_LIVE_WORLDS);
        scfg.n_worlds           = W;
        scfg.max_sims_per_world = 16;
        scfg.c_puct             = (cp > 0.0f) ? cp : 1.0f;
        scfg.fpu_reduction      = 0.03f;
        scfg.fpu_root_reduction = 0.0f;
        scfg.q_scale_floor      = 0.05f;
        scfg.use_q_norm         = 1;
        scfg.prior_temp         = 1.25f;
        scfg.w_mile             = 0.0f;
        scfg.w_hp               = 0.0f;
        scfg.gamma_turn         = (gm > 0.0f && gm <= 1.0f) ? gm : 0.9995f;
        scfg.select_mode        = 7;
        scfg.select_param       = 0.008f;
        scfg.use_tt             = 1;
        scfg.use_lethal         = 0;
        scfg.use_loop_ff        = 1;
        scfg.micro_tiebreak     = 0.0f;
        scfg.use_turn_beam      = 0;
        scfg.hp_tiebreak_band   = 0.008f;
        scfg.hp_tiebreak_margin = 0.010f;
        scfg.hp_tiebreak_min_v  = 0.75f;
        scfg.use_dom_prune      = 0;
        scfg.use_tree_reuse     = 1;
        scfg.use_auto_chain     = 1;
        scfg.use_zero_death     = 1;
        scfg.use_final_lethal   = 1;
        scfg.relic_scale        = 1.0f;
        apply_profile(prof);

        const size_t ws = static_cast<size_t>(W);
        s_globals.resize(ws * OBS_GLOBAL_F);
        s_relics.resize(ws * OBS_RELIC_BITS);
        s_act_types.resize(ws * OBS_MAX_ACTIVE);
        s_act_eids.resize(ws * OBS_MAX_ACTIVE);
        s_act_feats.resize(ws * OBS_MAX_ACTIVE * OBS_TOKEN_F);
        s_deck_eids.resize(ws * OBS_MAX_DECK_BAG);
        s_deck_counts.resize(ws * OBS_MAX_DECK_BAG * 3);
        s_deck_meta.resize(ws * OBS_MAX_DECK_BAG * 2);
        s_relic_eids.resize(ws * OBS_MAX_RELIC_BAG);
        s_p_pwr_ids.resize(ws * OBS_MAX_POWERS);
        s_p_pwr_amts.resize(ws * OBS_MAX_POWERS);
        s_e_pwr_tok.resize(ws * OBS_MAX_ENEMIES);
        s_e_pwr_ids.resize(ws * OBS_MAX_ENEMIES * OBS_MAX_POWERS);
        s_e_pwr_amts.resize(ws * OBS_MAX_ENEMIES * OBS_MAX_POWERS);
        s_cm.resize(ws * OBS_MAX_CANDS);
        s_cand_src.resize(ws * OBS_MAX_CANDS);
        s_cand_dst.resize(ws * OBS_MAX_CANDS);
        s_csem.resize(ws * OBS_MAX_CANDS);
        s_cand_feats.resize(ws * OBS_MAX_CANDS * OBS_CAND_F);
        s_cea.resize(ws * OBS_MAX_CANDS);
        s_is_macro.resize(ws);

        b_globals.resize(ws * OBS_GLOBAL_F);
        b_relics.resize(ws * OBS_RELIC_BITS);
        b_act_types.resize(ws * OBS_MAX_ACTIVE);
        b_act_eids.resize(ws * OBS_MAX_ACTIVE);
        b_act_feats.resize(ws * OBS_MAX_ACTIVE * OBS_TOKEN_F);
        b_deck_eids.resize(ws * OBS_MAX_DECK_BAG);
        b_deck_counts.resize(ws * OBS_MAX_DECK_BAG * 3);
        b_deck_meta.resize(ws * OBS_MAX_DECK_BAG * 2);
        b_relic_eids.resize(ws * OBS_MAX_RELIC_BAG);
        b_p_pwr_ids.resize(ws * OBS_MAX_POWERS);
        b_p_pwr_amts.resize(ws * OBS_MAX_POWERS);
        b_e_pwr_tok.resize(ws * OBS_MAX_ENEMIES);
        b_e_pwr_ids.resize(ws * OBS_MAX_ENEMIES * OBS_MAX_POWERS);
        b_e_pwr_amts.resize(ws * OBS_MAX_ENEMIES * OBS_MAX_POWERS);
        b_cm.resize(ws * OBS_MAX_CANDS);
        b_cand_src.resize(ws * OBS_MAX_CANDS);
        b_cand_dst.resize(ws * OBS_MAX_CANDS);
        b_csem.resize(ws * OBS_MAX_CANDS);
        b_cand_feats.resize(ws * OBS_MAX_CANDS * OBS_CAND_F);
        b_cea.resize(ws * OBS_MAX_CANDS);
        b_is_macro.resize(ws);
        b_skip_pol.resize(ws);
        b_lg.resize(ws * OBS_MAX_CANDS);
        b_vw.resize(ws);
        b_vm.resize(ws);
        b_vc.resize(ws);
        b_ahp.resize(ws);
    }
};

STS2_API void* mcts_create(int32_t num_worlds, float c_puct, float gamma, int32_t profile) {
    return new LiveMctsPool(num_worlds, c_puct, gamma, profile);
}

STS2_API void mcts_destroy(void* ptr) {
    delete static_cast<LiveMctsPool*>(ptr);
}

STS2_API void mcts_set_profile(void* ptr, int32_t profile) {
    if (!ptr) return;
    static_cast<LiveMctsPool*>(ptr)->apply_profile(profile);
}

STS2_API void mcts_configure_v11(
    void* ptr,
    int32_t select_mode,
    int32_t max_eot_depth,
    int32_t boss_max_eot_depth,
    int32_t use_tree_reuse,
    int32_t use_auto_chain,
    int32_t use_zero_death,
    int32_t use_final_lethal,
    float relic_scale)
{
    if (!ptr) return;
    auto* mp = static_cast<LiveMctsPool*>(ptr);
    mp->scfg.select_mode        = std::clamp<int32_t>(select_mode, 0, 7);
    mp->scfg.max_eot_depth      = std::clamp<int32_t>(max_eot_depth, 0, 16);
    mp->scfg.boss_max_eot_depth = std::clamp<int32_t>(boss_max_eot_depth, -1, 16);
    mp->scfg.use_tree_reuse     = use_tree_reuse ? 1 : 0;
    mp->scfg.use_auto_chain     = use_auto_chain ? 1 : 0;
    mp->scfg.use_zero_death     = use_zero_death ? 1 : 0;
    mp->scfg.use_final_lethal   = use_final_lethal ? 1 : 0;
    mp->scfg.relic_scale        = std::max<float>(0.0f, relic_scale);
    for (auto& tr : mp->trees) tr.reuse_valid = 0;
}

STS2_API int32_t e2e_v2_apply_choice_guard(
    const RunState* r,
    int32_t num_cands,
    const int32_t* cand_acts,
    uint8_t* out_keep)
{
    if (!out_keep || num_cands <= 0) return 0;
    const int n = std::min<int>(num_cands, OBS_MAX_CANDS);
    for (int i = 0; i < num_cands; ++i) out_keep[i] = 1;
    if (!r || !cand_acts || r->phase != PHASE_COMBAT || r->combat.done || r->combat.choice.mode == CHOICE_NONE) return 0;
    uint8_t mask64[OBS_MAX_CANDS] = {};
    int32_t ea64[OBS_MAX_CANDS] = {};
    for (int i = 0; i < n; ++i) {
        mask64[i] = 1;
        ea64[i] = cand_acts[i];
    }
    sts2::search::RootParetoMaskV4 rpm{};
    sts2::search::compute_choice_tactical_guards_v12(*r, mask64, ea64, rpm);
    if (rpm.pruned_cnt > 0 && rpm.kept_cnt > 0) {
        for (int i = 0; i < n; ++i) out_keep[i] = rpm.keep[i];
        return rpm.pruned_cnt;
    }
    return 0;
}

STS2_API int32_t e2e_v2_combat_search_mcts(
    void* pool_ptr,
    const RunState* r,
    NativeCombatNetHandle* net_h,
    int32_t sims_per_world,
    uint64_t seed,
    int32_t enable_early_stop,
    float* out_visits_112,
    float* out_q_112,
    int32_t* out_sims_run,
    float* out_root_v_win,
    float* out_root_v_combat)
{
    if (out_visits_112) std::memset(out_visits_112, 0, sizeof(float) * 112);
    if (out_q_112)      std::memset(out_q_112, 0, sizeof(float) * 112);
    if (out_sims_run)   *out_sims_run = 0;
    if (out_root_v_win) *out_root_v_win = 0.5f;
    if (out_root_v_combat) *out_root_v_combat = 0.5f;
    if (!pool_ptr || !r || !net_h || !net_h->net.loaded || r->phase != PHASE_COMBAT || r->combat.done) return 0;

    auto* mp = static_cast<LiveMctsPool*>(pool_ptr);
    const int n_worlds = mp->scfg.n_worlds;
    const int n_sims   = std::clamp<int32_t>(sims_per_world, 2, 256);
    mp->scfg.max_sims_per_world = n_sims;
    const sts2::search::SearchConfigV3 scfg = mp->scfg;
    const bool use_tt         = (scfg.use_tt != 0);
    const bool use_loop_ff    = (scfg.use_loop_ff != 0);
    const bool use_auto_chain = (scfg.use_auto_chain != 0);
    const bool use_reuse      = (scfg.use_tree_reuse != 0);
    const bool has_ahp        = net_h->net.cfg.has_aux_hp_head();

    auto invalidate_reuse = [&]() noexcept {
        for (auto& tr : mp->trees) tr.reuse_valid = 0;
    };

    // 0. Zero-NN Exact 1-Turn Final-Boss Lethal (incl. potions -> 100% Guaranteed Run Win!)
    if (scfg.use_final_lethal && !r->done && r->combat.choice.mode == CHOICE_NONE && sts2::search::tf_is_final_boss(*r)) {
        const int32_t la = sts2::search::solve_final_boss_lethal_v9(*r, 384);
        if (la >= 0) {
            invalidate_reuse();
            mp->last_chosen_act = la;
            if (out_visits_112 && la < 112) out_visits_112[la] = 2.0f;
            if (out_q_112 && la < 112)      out_q_112[la] = 1.0f;
            if (out_sims_run)               *out_sims_run = 1;
            if (out_root_v_win)             *out_root_v_win = 1.0f;
            if (out_root_v_combat)          *out_root_v_combat = 1.0f;
            return la;
        }
    }

    // 1. Evaluate root once (strictly public, zero privileged leak, + pure-NN aux_hp when v26 head present)
    uint8_t root_cm[OBS_MAX_CANDS];
    int32_t root_cea[OBS_MAX_CANDS];
    int16_t root_csem[OBS_MAX_CANDS];
    float   root_lg[OBS_MAX_CANDS];
    float   root_vw = 0.5f, root_vc = 0.5f, root_ahp = sts2::search::state_hp_frac(*r);
    eval_single_run_state(
        net_h, *r, root_cm, root_cea, root_csem, root_lg,
        &root_vw, nullptr, out_root_v_combat ? &root_vc : nullptr,
        nullptr, nullptr, nullptr, has_ahp ? &root_ahp : nullptr);
    if (out_root_v_win)    *out_root_v_win = root_vw;
    if (out_root_v_combat) *out_root_v_combat = root_vc;

    int root_legal_cnt = 0;
    int root_first_act = 0;
    int root_greedy_cand = 0;
    int root_greedy_act = 0;
    float root_max_l = -1e30f;
    for (int c = 0; c < OBS_MAX_CANDS; ++c) {
        if (!root_cm[c]) continue;
        if (root_legal_cnt == 0) root_first_act = root_cea[c];
        root_legal_cnt++;
        if (root_lg[c] > root_max_l) {
            root_max_l = root_lg[c];
            root_greedy_cand = c;
            root_greedy_act = root_cea[c];
        }
    }
    if (root_legal_cnt <= 1) {
        invalidate_reuse();
        mp->last_chosen_act = root_first_act;
        if (out_visits_112 && root_first_act >= 0 && root_first_act < 112) out_visits_112[root_first_act] = 1.0f;
        if (out_q_112 && root_first_act >= 0 && root_first_act < 112) out_q_112[root_first_act] = root_vw;
        if (out_sims_run) *out_sims_run = 1;
        return root_first_act;
    }

    // 2. Mathematically 0%-FP Tactical Blunder Guards + Zero-Death Survival Guard + Carry-Over Relic Priming
    bool force_search = false;
    sts2::search::ZeroDeathMaskV9 zd{};
    sts2::search::RootParetoMaskV4 rpm{};
    const sts2::search::RootParetoMaskV4* rpm_ptr = nullptr;
    const float* zd_pfloor = nullptr;

    if (r->combat.choice.mode == CHOICE_NONE) {
        // Guard 1 (v11.9): Zero-FP Safe Lethal (1-card always; multi-card rescue ONLY on END_TURN/Potion/Power!)
        bool any_1card_win = false;
        const int32_t safe_win_c = sts2::search::find_safe_1card_lethal_v10(
            *r, root_cm, root_cea, root_lg, any_1card_win, root_greedy_act, true);
        if (safe_win_c >= 0 && safe_win_c < OBS_MAX_CANDS && root_cm[safe_win_c]) {
            const int32_t wa = root_cea[safe_win_c];
            invalidate_reuse();
            mp->last_chosen_act = wa;
            if (out_visits_112 && wa >= 0 && wa < 112) out_visits_112[wa] = 2.0f;
            if (out_q_112 && wa >= 0 && wa < 112)      out_q_112[wa] = 1.0f;
            if (out_sims_run) *out_sims_run = 1;
            return wa;
        }
        if (any_1card_win) {
            bool g_bl = (root_greedy_act == 0 || sts2::search::is_combat_potion_action_v4(root_greedy_act));
            if (!g_bl && root_greedy_act >= 1 && root_greedy_act <= 60) {
                const int gh = (root_greedy_act - 1) / 6;
                if (gh < r->combat.player.hand.count &&
                    get_effective_card_type(r->combat.player.hand.cards[gh],
                                            get_card_meta(r->combat.player.hand.cards[gh].id)) == CT_POWER)
                {
                    g_bl = true;
                }
            }
            if (g_bl) force_search = true;
        }
    }

    if (scfg.use_zero_death && r->combat.choice.mode == CHOICE_NONE) {
        sts2::search::compute_zero_death_mask_v9(*r, root_cm, root_cea, zd, 256);
        if (zd.is_lethal_incoming) {
            if (zd.unique_cand >= 0 && zd.unique_cand < OBS_MAX_CANDS && root_cm[zd.unique_cand]) {
                const int32_t ua = root_cea[zd.unique_cand];
                invalidate_reuse();
                mp->last_chosen_act = ua;
                if (out_visits_112 && ua >= 0 && ua < 112) out_visits_112[ua] = 2.0f;
                if (out_q_112 && ua >= 0 && ua < 112)      out_q_112[ua] = root_vw;
                if (out_sims_run) *out_sims_run = 1;
                return ua;
            }
            if (zd.force_search) force_search = true;
            if (zd.pruned_cnt > 0) {
                rpm.pruned_cnt = 0;
                rpm.kept_cnt = 0;
                rpm.unique_cand = -1;
                for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                    rpm.keep[c] = (root_cm[c] && zd.keep[c]) ? 1 : 0;
                    rpm.dom_target[c] = -1;
                    if (root_cm[c] && !rpm.keep[c]) rpm.pruned_cnt++;
                    if (rpm.keep[c]) { rpm.kept_cnt++; rpm.unique_cand = c; }
                }
                if (rpm.kept_cnt != 1) rpm.unique_cand = -1;
                if (rpm.pruned_cnt > 0 && rpm.kept_cnt > 0) rpm_ptr = &rpm;
            }
            zd_pfloor = zd.prior_floor;
        }
    }

    // Guards 2..12 (v12.0): Orichalcum / ParticleWall / Choice-Junk / BattleTrance / N10 / N3 / N5c / AoE-R3d / No-Waste EndTurn
    float tac_pfloor[OBS_MAX_CANDS] = {};
    bool has_tac_pfloor = false;
    if (!zd.is_lethal_incoming) {
        sts2::search::RootParetoMaskV4 tac_rpm{};
        sts2::search::compute_root_tactical_guards_v10(
            *r, root_cm, root_cea, root_greedy_cand, tac_rpm, force_search, tac_pfloor, &has_tac_pfloor);
        if (has_tac_pfloor) zd_pfloor = tac_pfloor;
        if (tac_rpm.pruned_cnt > 0 && tac_rpm.kept_cnt > 0) {
            rpm = tac_rpm;
            rpm_ptr = &rpm;
            if (rpm.unique_cand >= 0 && rpm.unique_cand < OBS_MAX_CANDS && root_cm[rpm.unique_cand]) {
                const int32_t ua = root_cea[rpm.unique_cand];
                invalidate_reuse();
                mp->last_chosen_act = ua;
                if (out_visits_112 && ua >= 0 && ua < 112) out_visits_112[ua] = 2.0f;
                if (out_q_112 && ua >= 0 && ua < 112)      out_q_112[ua] = root_vw;
                if (out_sims_run) *out_sims_run = 1;
                return ua;
            }
        }
    }

    if (!force_search && scfg.relic_scale > 0.0f && r->combat.choice.mode == CHOICE_NONE &&
        sts2::search::has_unprimed_carryover_relic_v4(*r) &&
        sts2::search::action_ends_combat_win_v4(*r, root_greedy_act))
    {
        force_search = true;
    }

    // Update greedy candidate to highest-logit kept NON-POTION action (fallback any kept) if Guard pruned root_greedy_cand
    if (rpm_ptr && !rpm_ptr->keep[root_greedy_cand]) {
        float best_kl = -1e30f;
        int best_kc = -1;
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (root_cm[c] && rpm_ptr->keep[c] && !sts2::search::is_combat_potion_action_v4(root_cea[c]) && root_lg[c] > best_kl) {
                best_kl = root_lg[c];
                best_kc = c;
            }
        }
        if (best_kc < 0) {
            for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                if (root_cm[c] && rpm_ptr->keep[c] && root_lg[c] > best_kl) {
                    best_kl = root_lg[c];
                    best_kc = c;
                }
            }
        }
        if (best_kc >= 0) {
            root_greedy_cand = best_kc;
            root_greedy_act = root_cea[best_kc];
        }
        if (rpm_ptr->kept_cnt >= 2) force_search = true;
    }

    // 3. Root Confidence Gate (`trigger="sel"`, p_thresh=0.85 normal/elite, 0.995 Boss) when enable_early_stop != 0
    const uint8_t rk = sts2::search::room_kind_of(*r);
    const bool is_boss = (rk == 2);
    if (enable_early_stop != 0 && !force_search) {
        float sum_e = 0.0f;
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (root_cm[c]) sum_e += std::exp(root_lg[c] - root_max_l);
        }
        const float top1_prob = (sum_e > 1e-12f) ? (1.0f / sum_e) : 0.0f;
        const float p_lim = is_boss ? 0.995f : 0.85f;
        if (top1_prob >= p_lim) {
            const int32_t ga = root_greedy_act;
            invalidate_reuse();
            mp->last_chosen_act = ga;
            if (out_visits_112 && ga >= 0 && ga < 112) out_visits_112[ga] = 1.0f;
            if (out_q_112 && ga >= 0 && ga < 112) out_q_112[ga] = root_vw;
            if (out_sims_run) *out_sims_run = 1;
            return ga;
        }
    }

    // 4. Compute untempered (T=1.0) canonical raw probabilities for select_mode=5/7 prior regularization
    float raw_p_canon[OBS_MAX_CANDS] = {};
    {
        float raw_p[OBS_MAX_CANDS] = {};
        float sum_exp = 0.0f;
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (root_cm[c]) {
                raw_p[c] = std::exp(root_lg[c] - root_max_l);
                sum_exp += raw_p[c];
            }
        }
        const float inv_sum = (sum_exp > 1e-12f) ? (1.0f / sum_exp) : (1.0f / static_cast<float>(root_legal_cnt));
        float eff_raw_p[OBS_MAX_CANDS] = {};
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (!root_cm[c]) continue;
            if (rpm_ptr && !rpm_ptr->keep[c]) continue;
            eff_raw_p[c] = raw_p[c] * inv_sum;
        }
        if (rpm_ptr) {
            sts2::search::renormalize_rpm_priors_v12(root_cm, root_cea, *rpm_ptr, eff_raw_p);
            int best_ep_c = -1;
            float best_ep_v = -1.0f;
            for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                if (root_cm[c] && rpm_ptr->keep[c] && eff_raw_p[c] > best_ep_v) {
                    best_ep_v = eff_raw_p[c];
                    best_ep_c = c;
                }
            }
            if (best_ep_c >= 0) {
                root_greedy_cand = best_ep_c;
                root_greedy_act = root_cea[best_ep_c];
            }
        }
        const bool can_dedup = (r->combat.choice.mode == CHOICE_NONE);
        const bool can_dedup_hc = (r->combat.choice.mode != CHOICE_NONE && sts2::is_hand_choice_mode(r->combat.choice.mode));
        const auto& hand = r->combat.player.hand;
        int8_t grp_h[OBS_MAX_CANDS], grp_t[OBS_MAX_CANDS];
        uint8_t grp_best_c[OBS_MAX_CANDS];
        float grp_best_l[OBS_MAX_CANDS], grp_psum[OBS_MAX_CANDS];
        int n_grp = 0;
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (!root_cm[c] || (rpm_ptr && !rpm_ptr->keep[c])) continue;
            const float pc = eff_raw_p[c];
            const int32_t ea = root_cea[c];
            int dh = -1, dt = -1;
            if (can_dedup && ea >= 1 && ea <= 60) {
                const int h = (ea - 1) / 6;
                const int t = (ea - 1) % 6;
                if (h >= 0 && h < hand.count) { dh = h; dt = t; }
            } else if (can_dedup_hc && ea >= ACT_EXT_CHOICE_START && ea < ACT_EXT_CHOICE_START + MAX_HAND) {
                const int h = ea - ACT_EXT_CHOICE_START;
                if (h >= 0 && h < hand.count) { dh = h; dt = 127; }
            }
            if (dh >= 0) {
                bool merged = false;
                for (int g = 0; g < n_grp; ++g) {
                    if (grp_t[g] == dt && sts2::search::card_canonical_eq(hand.cards[grp_h[g]], hand.cards[dh])) {
                        grp_psum[g] += pc;
                        if (root_lg[c] > grp_best_l[g]) {
                            grp_best_l[g] = root_lg[c];
                            grp_best_c[g] = static_cast<uint8_t>(c);
                            grp_h[g] = static_cast<int8_t>(dh);
                        }
                        merged = true;
                        break;
                    }
                }
                if (!merged) {
                    grp_h[n_grp] = static_cast<int8_t>(dh);
                    grp_t[n_grp] = static_cast<int8_t>(dt);
                    grp_best_c[n_grp] = static_cast<uint8_t>(c);
                    grp_best_l[n_grp] = root_lg[c];
                    grp_psum[n_grp] = pc;
                    n_grp++;
                }
                continue;
            }
            raw_p_canon[c] = pc;
        }
        for (int g = 0; g < n_grp; ++g) raw_p_canon[grp_best_c[g]] = grp_psum[g];
        if (has_tac_pfloor) {
            for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                if (tac_pfloor[c] > raw_p_canon[c]) raw_p_canon[c] = tac_pfloor[c];
            }
        }
    }

    // 5. Initialize or Zero-ABI Reuse W Strict No-S/L World Trees
    const int32_t env_base = (is_boss && scfg.boss_base_sims > 0 && n_sims <= scfg.boss_base_sims)
        ? scfg.boss_base_sims : n_sims;
    const int32_t env_ext  = is_boss
        ? ((scfg.boss_ext_sims > env_base) ? scfg.boss_ext_sims : env_base)
        : ((scfg.ext_sims_per_world > env_base) ? scfg.ext_sims_per_world : env_base);
    int32_t cur_budget = env_base;
    const int32_t eff_eot = (is_boss && scfg.boss_max_eot_depth >= 0) ? scfg.boss_max_eot_depth : scfg.max_eot_depth;
    const int max_nodes = std::max<int>(8, env_ext + 16);
    const bool map_dag_v32 = net_h->net.cfg.use_map_dag_v32();
    const bool zd_lethal_root = (zd.is_lethal_incoming != 0);
    const uint64_t cur_pub_hash = (r->combat.choice.mode == CHOICE_NONE)
        ? sts2::search::tf_public_combat_hash(r->combat) : 0ULL;

    for (int w = 0; w < n_worlds; ++w) {
        sts2::search::WorldTreeV3& tr = mp->trees[w];
        tr.ensure_capacity(max_nodes);
        tr.reuse_hit_last = 0;
        tr.reuse_vis_last = 0;

        bool reused = false;
        if (use_reuse && !zd_lethal_root && !has_tac_pfloor && tr.reuse_valid && !tr.nodes.empty() &&
            r->combat.choice.mode == CHOICE_NONE &&
            tr.reuse_act == r->act && tr.reuse_floor == r->floor &&
            tr.reuse_round == r->combat.round_num && tr.reuse_turn == r->combat.player.turn_num)
        {
            const sts2::search::SearchNodeV3& prev_root = tr.nodes[0];
            auto child_matches_cur = [&](int32_t cid) noexcept -> bool {
                if (cid <= 0 || cid >= static_cast<int32_t>(tr.nodes.size())) return false;
                const sts2::search::SearchNodeV3& ch = tr.nodes[cid];
                return ch.expanded && !ch.terminal && !ch.combat_end_leaf &&
                       ch.state.phase == PHASE_COMBAT && !ch.state.combat.done &&
                       ch.state.combat.choice.mode == CHOICE_NONE &&
                       ch.state.combat.player.cards_played_turn == r->combat.player.cards_played_turn &&
                       (cur_pub_hash == 0ULL || sts2::search::tf_public_combat_hash(ch.state.combat) == cur_pub_hash);
            };
            int32_t matched_child = -1;
            const int32_t last_act = mp->last_chosen_act;
            if (last_act >= 1) {
                for (int k = 0; k < prev_root.num_edges; ++k) {
                    const sts2::search::SearchEdgeV3& oe = tr.edges[prev_root.edge_offset + k];
                    if (oe.env_act == last_act && child_matches_cur(oe.child)) { matched_child = oe.child; break; }
                }
                if (matched_child < 0 && last_act <= 60) {
                    const int lh = (last_act - 1) / 6;
                    const int lt = (last_act - 1) % 6;
                    if (lh >= 0 && lh < prev_root.state.combat.player.hand.count) {
                        const CardInstance& lcard = prev_root.state.combat.player.hand.cards[lh];
                        for (int k = 0; k < prev_root.num_edges; ++k) {
                            const sts2::search::SearchEdgeV3& oe = tr.edges[prev_root.edge_offset + k];
                            if (oe.env_act >= 1 && oe.env_act <= 60 && ((oe.env_act - 1) % 6) == lt && child_matches_cur(oe.child)) {
                                const int oh = (oe.env_act - 1) / 6;
                                if (oh >= 0 && oh < prev_root.state.combat.player.hand.count &&
                                    sts2::search::card_canonical_eq(lcard, prev_root.state.combat.player.hand.cards[oh]))
                                {
                                    matched_child = oe.child;
                                    break;
                                }
                            }
                        }
                    }
                }
            }
            // Fallback: scan ALL expanded deterministic children by exact public combat hash (handles manual user overrides too!)
            if (matched_child < 0 && cur_pub_hash != 0ULL) {
                for (int k = 0; k < prev_root.num_edges; ++k) {
                    const sts2::search::SearchEdgeV3& oe = tr.edges[prev_root.edge_offset + k];
                    if (child_matches_cur(oe.child)) {
                        matched_child = oe.child;
                        break;
                    }
                }
            }
            if (matched_child > 0) {
                const int32_t rv = tr.reroot_subtree_v4(matched_child, *r, root_cm, root_cea, rpm_ptr, use_tt);
                if (rv > 0) {
                    reused = true;
                    tr.reuse_hit_last = 1;
                    tr.reuse_vis_last = tr.root_edge_visits();
                }
            }
        }

        if (!reused) {
            tr.nodes.clear();
            tr.edges.clear();
            tr.pending_leaf = -1;
            tr.q_min = 1e30f;
            tr.q_max = -1e30f;
            tr.path_len = 0;
            tr.path_nodes[0] = 0;
            tr.tt_lookups = 0;
            tr.tt_hits = 0;
            tr.loop_ff_hits = 0;
            if (use_tt) tr.tt_clear();

            uint64_t det_tmp = seed
                ^ (1ULL * 0x9E3779B97F4A7C15ULL)
                ^ (static_cast<uint64_t>(w + 1) * 0xBF58476D1CE4E5B9ULL);
            uint64_t det_seed = Rng::splitmix64(det_tmp);

            sts2::search::SearchNodeV3 root{};
            root.parent = -1;
            root.parent_edge = -1;
            sts2::search::run_clone_determinized_strict_v3(*r, root.state, det_seed);
            root.state.allow_cross_class = net_h->net.cfg.allow_cross_class() ? 1 : 0;
            if (root.state.done) {
                root.terminal = 1;
                root.terminal_val = root.state.won ? 1.0f : 0.0f;
            } else {
                if (use_loop_ff) root.loop_sig = sts2::search::make_loop_sig(root.state);
                if (use_tt && root.state.phase == PHASE_COMBAT && root.state.combat.choice.mode == CHOICE_NONE) {
                    root.state_hash = sts2::search::hash_combat_state_full(root.state);
                }
            }
            tr.nodes.push_back(root);
            if (use_tt && tr.nodes[0].state_hash != 0) {
                tr.tt_insert(tr.nodes[0].state_hash, 0);
            }
            if (!tr.nodes[0].terminal) {
                sts2::search::expand_node_edges_v3(
                    tr, 0, root_lg, root_vw, root_cm, root_cea, scfg, root_ahp, rpm_ptr, zd_pfloor);
            }
        }

        if (!tr.nodes.empty() && tr.nodes[0].expanded && !tr.nodes[0].terminal &&
            tr.nodes[0].state.phase == PHASE_COMBAT && !tr.nodes[0].state.combat.done &&
            tr.nodes[0].state.combat.choice.mode == CHOICE_NONE)
        {
            tr.reuse_valid = 1;
            tr.reuse_act   = r->act;
            tr.reuse_floor = r->floor;
            tr.reuse_round = r->combat.round_num;
            tr.reuse_turn  = r->combat.player.turn_num;
        } else {
            tr.reuse_valid = 0;
        }
    }

    // 6. Lockstep Cross-World Batched PUCT Search with:
    //    - Parallel W-world tree descent & obs encoding
    //    - 100% Bit-Exact 128-bit Cross-World / Cross-Sim Public NN Eval Cache
    //    - Within-Batch Public Leaf Dedup + value-only skip_policy on horizon/combat-end leaves!
    const uintptr_t net_id = reinterpret_cast<uintptr_t>(net_h);
    {
        std::lock_guard<std::mutex> clk(net_h->eval_cache.mu);
        net_h->eval_cache.ensure_scope_unlocked(r->act, r->floor);
    }

    auto world_target = [](const sts2::search::WorldTreeV3& tr, int32_t bgt) noexcept -> int32_t {
        if (tr.reuse_hit_last) {
            const int32_t min_f = std::min<int32_t>(4, bgt);
            return std::max<int32_t>(bgt, std::min<int32_t>(tr.reuse_vis_last, bgt) + min_f);
        }
        return bgt;
    };

    int32_t w_sims[MAX_LIVE_WORLDS] = {};
    const int32_t max_iters = env_ext + 8;

    for (int sim_iter = 0; sim_iter < max_iters; ++sim_iter) {
        // Phase 0: Check adaptive extension, budget completion, and exact mathematical visit/Q-lock early-stop
        int32_t min_w_vis = 1000000;
        int32_t max_edges = 0;
        float chk_vis[OBS_MAX_CANDS] = {};
        float chk_adv[OBS_MAX_CANDS] = {};
        float chk_v_sum = 0.0f;
        int32_t chk_aw = 0;
        int32_t w_vis_arr[MAX_LIVE_WORLDS] = {};
        int32_t w_tgt_arr[MAX_LIVE_WORLDS] = {};

        for (int w = 0; w < n_worlds; ++w) {
            const sts2::search::WorldTreeV3& tr = mp->trees[w];
            w_tgt_arr[w] = world_target(tr, cur_budget);
            if (tr.nodes.empty() || !tr.nodes[0].expanded || tr.nodes[0].terminal) {
                w_vis_arr[w] = w_tgt_arr[w];
                continue;
            }
            const sts2::search::SearchNodeV3& root = tr.nodes[0];
            if (root.num_edges > max_edges) max_edges = root.num_edges;
            int32_t wv = 0;
            float w_q_sum = 0.0f;
            float edge_q[OBS_MAX_CANDS] = {};
            for (int k = 0; k < root.num_edges; ++k) {
                const sts2::search::SearchEdgeV3& ed = tr.edges[root.edge_offset + k];
                if (ed.visits > 0) {
                    float qk = 0.0f;
                    if (use_tt && ed.child >= 0 && tr.nodes[ed.child].visits > 0) {
                        const float g = ed.is_end_turn ? scfg.gamma_turn : 1.0f;
                        qk = ed.step_reward + g * (tr.nodes[ed.child].value_sum / static_cast<float>(tr.nodes[ed.child].visits));
                    } else {
                        qk = ed.value_sum / static_cast<float>(ed.visits);
                    }
                    edge_q[k] = qk;
                    wv += ed.visits;
                    w_q_sum += static_cast<float>(ed.visits) * qk;
                }
            }
            w_vis_arr[w] = wv;
            if (wv < min_w_vis) min_w_vis = wv;
            if (wv > 0) {
                const float v_w = w_q_sum / static_cast<float>(wv);
                chk_v_sum += v_w;
                chk_aw++;
                for (int k = 0; k < root.num_edges; ++k) {
                    const sts2::search::SearchEdgeV3& ed = tr.edges[root.edge_offset + k];
                    const int c = static_cast<int>(ed.cand_idx);
                    if (c < OBS_MAX_CANDS && ed.visits > 0) {
                        const float ev = static_cast<float>(ed.visits);
                        chk_vis[c] += ev;
                        chk_adv[c] += ev * (edge_q[k] - v_w);
                    }
                }
            }
        }
        if (max_edges <= 1 || min_w_vis == 1000000) break;

        int32_t c1 = -1;
        float v1 = 0.0f, v2 = 0.0f, tot_v = 0.0f;
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            tot_v += chk_vis[c];
            if (chk_vis[c] > v1) { v2 = v1; v1 = chk_vis[c]; c1 = c; }
            else if (chk_vis[c] > v2) { v2 = chk_vis[c]; }
        }
        const float chk_v_all = (chk_aw > 0) ? (chk_v_sum / static_cast<float>(chk_aw)) : 0.0f;
        const float chk_tau   = 0.5f * static_cast<float>(std::max<int32_t>(1, chk_aw));
        auto get_qs = [&](int c) noexcept -> float { return chk_v_all + (chk_adv[c] / (chk_vis[c] + chk_tau)); };

        if (env_ext > env_base && cur_budget == env_base && min_w_vis >= env_base && tot_v > 0.0f && c1 >= 0) {
            bool need_ext = false;
            const float split_thr = is_boss ? 0.25f : 0.30f;
            if (v2 >= split_thr * tot_v) need_ext = true;
            if (!need_ext && (is_boss || chk_v_all < 0.72f) && v1 < 0.80f * tot_v) need_ext = true;
            if (!need_ext) {
                const float qs1 = get_qs(c1);
                for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                    if (c != c1 && chk_vis[c] >= 0.15f * tot_v && get_qs(c) > qs1 - 0.005f) {
                        need_ext = true;
                        break;
                    }
                }
            }
            if (need_ext) {
                cur_budget = env_ext;
                for (int w = 0; w < n_worlds; ++w) w_tgt_arr[w] = world_target(mp->trees[w], cur_budget);
            }
        }

        int32_t rem_tot = 0;
        for (int w = 0; w < n_worlds; ++w) {
            if (w_vis_arr[w] < w_tgt_arr[w]) rem_tot += (w_tgt_arr[w] - w_vis_arr[w]);
        }
        if (rem_tot <= 0) break;

        if (scfg.early_stop_min_sims > 0 && sim_iter >= 4 && min_w_vis >= scfg.early_stop_min_sims && tot_v > 0.0f && c1 >= 0) {
            const float final_tot = tot_v + static_cast<float>(rem_tot);
            const float thresh_15 = 0.15f * final_tot;
            const float qs1 = get_qs(c1);
            bool locked = (v1 > v2 + static_cast<float>(rem_tot));
            if (locked) {
                for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                    if (c == c1) continue;
                    if (chk_vis[c] + static_cast<float>(rem_tot) >= thresh_15) {
                        if (chk_vis[c] < static_cast<float>(n_worlds) || get_qs(c) >= qs1 - 0.025f) {
                            locked = false;
                            break;
                        }
                    }
                }
            }
            if (locked) break;
        } else if (scfg.early_stop_min_sims == 0 && sim_iter >= 4 && tot_v > 0.0f && c1 >= 0) {
            // Mathematically 100%-lossless exact visit-lock (for Profile 3 / early_stop_min_sims == 0):
            // When all worlds have identical visits & targets and v1 > 0.85 * final_tot, every challenger c != c1
            // is strictly bounded below 0.15 * final_tot, so neither argmax(visits), select_mode=5/7 (>=0.20),
            // hp_tiebreak (>=0.15), nor budget extension (v1<0.80 / v2>=0.25 / c>=0.15) can ever trigger!
            bool eq_wt = true;
            for (int w = 1; w < n_worlds; ++w) {
                if (w_tgt_arr[w] != w_tgt_arr[0] || w_vis_arr[w] != w_vis_arr[0]) { eq_wt = false; break; }
            }
            if (eq_wt) {
                const float final_tot = tot_v + static_cast<float>(rem_tot);
                if (v1 > 0.85f * final_tot + 1e-4f) break;
            }
        }

        // Phase 1: Parallel descent + obs encoding + 128-bit public hash across all active worlds
        int32_t  w_leaf_node[MAX_LIVE_WORLDS];
        uint8_t  w_need_pol[MAX_LIVE_WORLDS];
        uint64_t w_h1[MAX_LIVE_WORLDS];
        uint64_t w_h2[MAX_LIVE_WORLDS];
        for (int w = 0; w < n_worlds; ++w) {
            w_leaf_node[w] = -1;
            w_need_pol[w] = 1;
            w_h1[w] = 0;
            w_h2[w] = 0;
        }

        auto descend_world = [&](int w) {
            sts2::search::WorldTreeV3& tr = mp->trees[w];
            if (tr.nodes.empty() || w_vis_arr[w] >= w_tgt_arr[w]) return;

            int32_t cur = 0;
            tr.path_nodes[0] = 0;
            tr.path_len = 0;
            int depth_guard = 0;

            while (tr.nodes[cur].expanded && !tr.nodes[cur].terminal &&
                   depth_guard++ < 80 && tr.path_len < sts2::search::WorldTreeV3::MAX_SEARCH_PATH - 1)
            {
                const sts2::search::SearchNodeV3& nd = tr.nodes[cur];
                if (nd.num_edges == 0) break;

                const int32_t best_e = sts2::search::pick_puct_edge_v3(tr, cur, scfg, nullptr);
                if (tr.edges[best_e].child < 0) {
                    sts2::search::SearchNodeV3 child{};
                    child.parent = cur;
                    child.parent_edge = best_e;
                    std::memcpy(&child.state, &tr.nodes[cur].state, sizeof(RunState));

                    const int32_t env_act = tr.edges[best_e].env_act;
                    StepResult sres = run_step_ext(child.state, env_act);
                    float sr = sres.rew_win + scfg.w_mile * sres.rew_mile;
                    bool combat_ended_step = (sres.combat_ended != 0);

                    if (use_auto_chain) {
                        for (int ch_it = 0; ch_it < 2; ++ch_it) {
                            if (child.state.done || combat_ended_step || child.state.phase != PHASE_COMBAT) break;
                            if (!sts2::search::is_forced_end_turn(child.state.combat)) break;
                            const StepResult sres_et = run_step_ext(child.state, 0);
                            sr += sres_et.rew_win + scfg.w_mile * sres_et.rew_mile;
                            tr.edges[best_e].is_end_turn = 1;
                            if (sres_et.combat_ended) combat_ended_step = true;
                        }
                    }

                    tr.edges[best_e].step_reward = sr;

                    if (child.state.done) {
                        child.terminal = 1;
                        child.terminal_val = 0.0f;
                        child.terminal_hp = child.state.won ? sts2::search::state_hp_frac(child.state) : 0.0f;
                    } else if (combat_ended_step || child.state.phase != PHASE_COMBAT) {
                        child.combat_end_leaf = 1;
                    } else if (eff_eot > 0 && tr.nodes[0].state.phase == PHASE_COMBAT &&
                               (static_cast<int32_t>(child.state.combat.player.turn_num) -
                                static_cast<int32_t>(tr.nodes[0].state.combat.player.turn_num)) >= eff_eot)
                    {
                        child.horizon_leaf = 1;
                    } else {
                        if (use_loop_ff && child.state.combat.choice.mode == CHOICE_NONE) {
                            child.loop_sig = sts2::search::make_loop_sig(child.state);
                            if (child.loop_sig.valid && !sts2::search::has_anti_infinite_mechanic(child.state.combat)) {
                                for (int d = 0; d <= tr.path_len; ++d) {
                                    const sts2::search::LoopSigV3& prev = tr.nodes[tr.path_nodes[d]].loop_sig;
                                    if (sts2::search::is_verified_productive_loop(prev, child.loop_sig, child.state.combat)) {
                                        tr.loop_ff_hits++;
                                        child.loop_ff_win = 1;
                                        const float ff_sr = sts2::search::fast_forward_loop_combat_win(child.state, scfg.w_mile, scfg.w_hp);
                                        tr.edges[best_e].step_reward = ff_sr;
                                        if (child.state.done) {
                                            child.terminal = 1;
                                            child.terminal_val = 0.0f;
                                            child.terminal_hp = child.state.won ? sts2::search::state_hp_frac(child.state) : 0.0f;
                                        } else {
                                            child.combat_end_leaf = 1;
                                        }
                                        break;
                                    }
                                }
                            }
                        }

                        if (use_tt && !child.terminal && !child.combat_end_leaf && !child.loop_ff_win &&
                            child.state.phase == PHASE_COMBAT && child.state.combat.choice.mode == CHOICE_NONE)
                        {
                            child.state_hash = sts2::search::hash_combat_state_full(child.state);
                            tr.tt_lookups++;
                            const int32_t existing = tr.tt_find(child.state_hash, child.state);
                            if (existing >= 0 && !tr.is_node_on_path(existing)) {
                                tr.tt_hits++;
                                tr.edges[best_e].child = existing;
                                tr.path_edges[tr.path_len] = best_e;
                                tr.path_len++;
                                tr.path_nodes[tr.path_len] = existing;
                                cur = existing;
                                continue;
                            }
                        }
                    }

                    const int32_t child_idx = static_cast<int32_t>(tr.nodes.size());
                    tr.nodes.push_back(child);
                    if (use_tt && child.state_hash != 0 && !child.terminal && !child.combat_end_leaf && !child.loop_ff_win) {
                        tr.tt_insert(child.state_hash, child_idx);
                    }
                    tr.edges[best_e].child = child_idx;
                    tr.path_edges[tr.path_len] = best_e;
                    tr.path_len++;
                    tr.path_nodes[tr.path_len] = child_idx;
                    cur = child_idx;
                    break;
                } else {
                    const int32_t nxt = tr.edges[best_e].child;
                    if (tr.is_node_on_path(nxt)) break;
                    tr.path_edges[tr.path_len] = best_e;
                    tr.path_len++;
                    tr.path_nodes[tr.path_len] = nxt;
                    cur = nxt;
                }
            }

            if (tr.nodes[cur].terminal) {
                tr.backprop_path(tr.nodes[cur].terminal_val, scfg.gamma_turn, use_tt, tr.nodes[cur].terminal_hp);
                w_sims[w]++;
            } else if (!tr.nodes[cur].expanded) {
                const size_t sw = static_cast<size_t>(w);
                w_leaf_node[w] = cur;
                w_need_pol[w]  = (!tr.nodes[cur].combat_end_leaf && !tr.nodes[cur].horizon_leaf) ? 1 : 0;
                encode_obs(
                    tr.nodes[cur].state,
                    mp->s_globals.data()     + sw * OBS_GLOBAL_F,
                    mp->s_relics.data()      + sw * OBS_RELIC_BITS,
                    mp->s_act_types.data()   + sw * OBS_MAX_ACTIVE,
                    mp->s_act_eids.data()    + sw * OBS_MAX_ACTIVE,
                    mp->s_act_feats.data()   + sw * OBS_MAX_ACTIVE * OBS_TOKEN_F,
                    mp->s_deck_eids.data()   + sw * OBS_MAX_DECK_BAG,
                    mp->s_deck_counts.data() + sw * OBS_MAX_DECK_BAG * 3,
                    mp->s_deck_meta.data()   + sw * OBS_MAX_DECK_BAG * 2,
                    mp->s_relic_eids.data()  + sw * OBS_MAX_RELIC_BAG,
                    mp->s_p_pwr_ids.data()   + sw * OBS_MAX_POWERS,
                    mp->s_p_pwr_amts.data()  + sw * OBS_MAX_POWERS,
                    mp->s_e_pwr_tok.data()   + sw * OBS_MAX_ENEMIES,
                    mp->s_e_pwr_ids.data()   + sw * OBS_MAX_ENEMIES * OBS_MAX_POWERS,
                    mp->s_e_pwr_amts.data()  + sw * OBS_MAX_ENEMIES * OBS_MAX_POWERS,
                    mp->s_cm.data()          + sw * OBS_MAX_CANDS,
                    mp->s_cand_src.data()    + sw * OBS_MAX_CANDS,
                    mp->s_cand_dst.data()    + sw * OBS_MAX_CANDS,
                    mp->s_csem.data()        + sw * OBS_MAX_CANDS,
                    mp->s_cand_feats.data()  + sw * OBS_MAX_CANDS * OBS_CAND_F,
                    mp->s_cea.data()         + sw * OBS_MAX_CANDS,
                    mp->s_is_macro.data()    + sw,
                    nullptr, nullptr, nullptr, nullptr,
                    map_dag_v32);
                mp->hash_staging_slot(w, net_id, w_h1[w], w_h2[w]);
            } else {
                const float v_fallback = (use_tt && tr.nodes[cur].visits > 0)
                    ? (tr.nodes[cur].value_sum / static_cast<float>(tr.nodes[cur].visits))
                    : tr.nodes[cur].init_v;
                const float hp_fallback = (use_tt && tr.nodes[cur].visits > 0)
                    ? (tr.nodes[cur].hp_sum / static_cast<float>(tr.nodes[cur].visits))
                    : tr.nodes[cur].init_hp;
                tr.backprop_path(v_fallback, scfg.gamma_turn, use_tt, hp_fallback);
                w_sims[w]++;
            }
        };

        if (n_worlds >= 4) {
            get_gemm_pool().run(n_worlds, descend_world);
        } else {
            for (int w = 0; w < n_worlds; ++w) descend_world(w);
        }

        // Phase 2: Shared Cross-World / Cross-Step Public Eval Cache Lookup + Within-Batch Public Leaf Dedup
        int32_t  world_to_uniq[MAX_LIVE_WORLDS];
        uint64_t uniq_h1[MAX_LIVE_WORLDS];
        uint64_t uniq_h2[MAX_LIVE_WORLDS];
        int32_t  n_unique = 0;

        {
            std::lock_guard<std::mutex> clk(net_h->eval_cache.mu);
            net_h->eval_cache.ensure_scope_unlocked(r->act, r->floor);
            for (int w = 0; w < n_worlds; ++w) {
                world_to_uniq[w] = -1;
                const int32_t cur = w_leaf_node[w];
                if (cur < 0) continue;

                // 1) Shared Cross-World / Cross-Step Public Cache Hit? (0 NN calls!)
                if (const PublicEvalCacheEntry* ce = net_h->eval_cache.find_unlocked(w_h1[w], w_h2[w], w_need_pol[w], /*need_extra=*/0)) {
                    sts2::search::WorldTreeV3& tr = mp->trees[w];
                    const size_t off_w = static_cast<size_t>(w) * OBS_MAX_CANDS;
                    const float l_hp = (has_ahp && !tr.nodes[cur].combat_end_leaf)
                        ? ce->aux_hp
                        : sts2::search::state_hp_frac(tr.nodes[cur].state);
                    sts2::search::expand_node_edges_v3(
                        tr, cur, ce->logits, ce->v_win,
                        mp->s_cm.data() + off_w, mp->s_cea.data() + off_w,
                        scfg, l_hp);
                    w_sims[w]++;
                    continue;
                }

                // 2) Duplicate of an earlier cache miss in this exact same batch?
                int32_t found_u = -1;
                for (int32_t u = 0; u < n_unique; ++u) {
                    if (uniq_h1[u] == w_h1[w] && uniq_h2[u] == w_h2[w]) {
                        found_u = u;
                        break;
                    }
                }
                if (found_u >= 0) {
                    world_to_uniq[w] = found_u;
                    if (w_need_pol[w]) mp->b_skip_pol[static_cast<size_t>(found_u)] = 0;
                } else {
                    const int32_t u = n_unique++;
                    world_to_uniq[w] = u;
                    uniq_h1[u] = w_h1[w];
                    uniq_h2[u] = w_h2[w];
                    mp->b_skip_pol[static_cast<size_t>(u)] = w_need_pol[w] ? 0 : 1;
                    mp->copy_staging_to_batch(w, u);
                }
            }
            net_h->eval_cache.misses += static_cast<uint64_t>(n_unique);
        }

        // Phase 3: Single Compacted INT8 forward_batch on ONLY unique cache-missed public leaves!
        if (n_unique > 0) {
            net_h->net.forward_batch(
                n_unique,
                mp->b_globals.data(), mp->b_relics.data(),
                mp->b_act_types.data(), mp->b_act_eids.data(), mp->b_act_feats.data(),
                mp->b_deck_eids.data(), mp->b_deck_counts.data(), mp->b_deck_meta.data(),
                mp->b_relic_eids.data(),
                mp->b_p_pwr_ids.data(), mp->b_p_pwr_amts.data(),
                mp->b_e_pwr_tok.data(), mp->b_e_pwr_ids.data(), mp->b_e_pwr_amts.data(),
                mp->b_cm.data(), mp->b_cand_src.data(), mp->b_cand_dst.data(),
                mp->b_csem.data(), mp->b_cand_feats.data(),
                mp->b_is_macro.data(),
                mp->b_lg.data(), mp->b_vw.data(), mp->b_vm.data(), mp->b_vc.data(),
                mp->batch_scratch, /*use_mt=*/true, nullptr,
                has_ahp ? mp->b_ahp.data() : nullptr,
                mp->b_skip_pol.data());

            {
                std::lock_guard<std::mutex> clk(net_h->eval_cache.mu);
                net_h->eval_cache.ensure_scope_unlocked(r->act, r->floor);
                for (int32_t u = 0; u < n_unique; ++u) {
                    const size_t su = static_cast<size_t>(u);
                    net_h->eval_cache.insert_unlocked(
                        uniq_h1[u], uniq_h2[u],
                        mp->b_skip_pol[su] == 0 ? 1 : 0,
                        /*has_extra_vals=*/1,
                        mp->b_vw[su],
                        mp->b_vm[su],
                        mp->b_vc[su],
                        has_ahp ? mp->b_ahp[su] : 0.5f,
                        mp->b_lg.data() + su * OBS_MAX_CANDS);
                }
            }

            for (int w = 0; w < n_worlds; ++w) {
                const int32_t u = world_to_uniq[w];
                if (u < 0) continue;
                const int32_t cur = w_leaf_node[w];
                sts2::search::WorldTreeV3& tr = mp->trees[w];
                const size_t su = static_cast<size_t>(u);
                const size_t off_w = static_cast<size_t>(w) * OBS_MAX_CANDS;
                const float l_hp = (has_ahp && !tr.nodes[cur].combat_end_leaf)
                    ? mp->b_ahp[su]
                    : sts2::search::state_hp_frac(tr.nodes[cur].state);
                sts2::search::expand_node_edges_v3(
                    tr, cur,
                    mp->b_lg.data() + su * OBS_MAX_CANDS,
                    mp->b_vw[su],
                    mp->s_cm.data() + off_w,
                    mp->s_cea.data() + off_w,
                    scfg,
                    l_hp);
                w_sims[w]++;
            }
        }
    }

    // 7. Equal-World Normalized Baseline-Centered Aggregation + select_mode=5/7 + Pure-NN Secondary aux_hp Tie-Break
    float visits[OBS_MAX_CANDS]     = {};
    float adv_sum[OBS_MAX_CANDS]    = {};
    float hp_adv_sum[OBS_MAX_CANDS] = {};
    float priors[OBS_MAX_CANDS]     = {};
    int32_t world_hits[OBS_MAX_CANDS] = {};
    uint8_t legal[OBS_MAX_CANDS]    = {};
    float v_root_sum = 0.0f;
    int root_cnt = 0;
    float v_all_sum = 0.0f;
    float hp_all_sum = 0.0f;
    float sum_w_vis = 0.0f;
    int active_worlds = 0;
    int32_t total_sims = 0;

    for (int w = 0; w < n_worlds; ++w) {
        total_sims += w_sims[w];
        const sts2::search::WorldTreeV3& tr = mp->trees[w];
        if (tr.nodes.empty() || !tr.nodes[0].expanded) continue;
        const sts2::search::SearchNodeV3& root = tr.nodes[0];
        v_root_sum += root.init_v;
        root_cnt++;

        float w_vis = 0.0f;
        float w_q_sum = 0.0f;
        float w_hp_sum = 0.0f;
        float edge_q[OBS_MAX_CANDS] = {};
        float edge_hp[OBS_MAX_CANDS] = {};
        for (int k = 0; k < root.num_edges; ++k) {
            const sts2::search::SearchEdgeV3& ed = tr.edges[root.edge_offset + k];
            const int c = static_cast<int>(ed.cand_idx);
            if (c < OBS_MAX_CANDS) {
                legal[c] = 1;
                priors[c] = ed.prior;
            }
            if (ed.visits > 0) {
                float qk = 0.0f, hpk = 0.0f;
                if (use_tt && ed.child >= 0 && tr.nodes[ed.child].visits > 0) {
                    const float g = ed.is_end_turn ? scfg.gamma_turn : 1.0f;
                    const float g_hp = ed.is_end_turn ? 0.999f : 1.0f;
                    qk = ed.step_reward + g * (tr.nodes[ed.child].value_sum / static_cast<float>(tr.nodes[ed.child].visits));
                    hpk = g_hp * (tr.nodes[ed.child].hp_sum / static_cast<float>(tr.nodes[ed.child].visits));
                } else {
                    qk = ed.value_sum / static_cast<float>(ed.visits);
                    hpk = ed.hp_sum / static_cast<float>(ed.visits);
                }
                edge_q[k] = qk;
                edge_hp[k] = hpk;
                w_vis += static_cast<float>(ed.visits);
                w_q_sum += static_cast<float>(ed.visits) * qk;
                w_hp_sum += static_cast<float>(ed.visits) * hpk;
            }
        }
        if (w_vis > 0.0f) {
            const float v_w = w_q_sum / w_vis;
            const float hp_w = w_hp_sum / w_vis;
            const float inv_wv = 1.0f / w_vis;
            v_all_sum += v_w;
            hp_all_sum += hp_w;
            sum_w_vis += w_vis;
            active_worlds++;
            for (int k = 0; k < root.num_edges; ++k) {
                const sts2::search::SearchEdgeV3& ed = tr.edges[root.edge_offset + k];
                const int c = static_cast<int>(ed.cand_idx);
                if (c < OBS_MAX_CANDS && ed.visits > 0) {
                    const float wf = static_cast<float>(ed.visits) * inv_wv;
                    visits[c] += wf;
                    adv_sum[c] += wf * (edge_q[k] - v_w);
                    hp_adv_sum[c] += wf * (edge_hp[k] - hp_w);
                    world_hits[c] += 1;
                }
            }
        }
    }
    if (active_worlds > 0) {
        const float mean_wv = sum_w_vis / static_cast<float>(active_worlds);
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (visits[c] > 0.0f) {
                visits[c] *= mean_wv;
                adv_sum[c] *= mean_wv;
                hp_adv_sum[c] *= mean_wv;
            }
        }
    }

    const float v_all = (active_worlds > 0)
        ? (v_all_sum / static_cast<float>(active_worlds))
        : ((root_cnt > 0) ? (v_root_sum / static_cast<float>(root_cnt)) : root_vw);
    const float hp_all = (active_worlds > 0)
        ? (hp_all_sum / static_cast<float>(active_worlds)) : root_ahp;
    const float shrink_tau = 0.5f * static_cast<float>(std::max<int32_t>(1, active_worlds));

    float q_centered[OBS_MAX_CANDS]  = {};
    float q_shrunk[OBS_MAX_CANDS]    = {};
    float q_hp_shrunk[OBS_MAX_CANDS] = {};
    float total_vis = 0.0f;
    for (int c = 0; c < OBS_MAX_CANDS; ++c) {
        total_vis += visits[c];
        if (visits[c] > 0.0f) {
            q_centered[c]  = v_all + (adv_sum[c] / visits[c]);
            q_shrunk[c]    = v_all + (adv_sum[c] / (visits[c] + shrink_tau));
            q_hp_shrunk[c] = hp_all + (hp_adv_sum[c] / (visits[c] + shrink_tau));
        }
    }

    int best_c = root_greedy_cand;
    float best_q = v_all;
    if (total_vis > 0.0f) {
        const int32_t min_wh = std::max<int32_t>(1, (active_worlds + 1) / 2);
        float bv = -1.0f;
        float bq = -1e30f;
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (visits[c] > 0.0f) {
                const float qc = q_centered[c];
                if (visits[c] > bv || (visits[c] == bv && qc > bq)) {
                    bv = visits[c];
                    bq = qc;
                    best_c = c;
                }
            }
        }
        best_q = bq;

        if (scfg.select_mode == 2) {
            const float min_vis = std::max<float>(static_cast<float>(std::max<int32_t>(2, active_worlds / 2)), 0.15f * total_vis);
            const float margin = (scfg.select_param > 0.0f) ? scfg.select_param : 0.005f;
            int alt_c = -1;
            float alt_q = -1e30f;
            float alt_v = -1.0f;
            for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                if (visits[c] >= min_vis && world_hits[c] >= min_wh) {
                    const float qc = q_centered[c];
                    if (qc > alt_q + 1e-6f || (std::fabs(qc - alt_q) <= 1e-6f && visits[c] > alt_v)) {
                        alt_q = qc; alt_v = visits[c]; alt_c = c;
                    }
                }
            }
            if (alt_c >= 0 && alt_q > bq + margin) { best_c = alt_c; best_q = alt_q; }
        } else if (scfg.select_mode == 5 || scfg.select_mode == 7) {
            const float lambda_kl = (scfg.select_param > 0.0f) ? scfg.select_param : 0.008f;
            const float min_vis = std::max<float>(static_cast<float>(std::max<int32_t>(2, active_worlds / 2)), 0.20f * total_vis);
            const float p_best = std::max<float>(1e-6f, (raw_p_canon[best_c] > 0.0f) ? raw_p_canon[best_c] : priors[best_c]);
            const float q_best_s = q_shrunk[best_c];
            int alt_c = -1;
            float best_gain = 0.0f;
            float alt_v = -1.0f;
            for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                if (c == best_c) continue;
                if (visits[c] < min_vis || world_hits[c] < min_wh) continue;
                const float p_alt = std::max<float>(1e-6f, (raw_p_canon[c] > 0.0f) ? raw_p_canon[c] : priors[c]);
                const float req_margin = 0.005f + lambda_kl * std::max<float>(0.0f, std::log(p_best / p_alt));
                const float gain = (q_shrunk[c] - q_best_s) - req_margin;
                if (gain > best_gain + 1e-6f || (gain > 0.0f && std::fabs(gain - best_gain) <= 1e-6f && visits[c] > alt_v)) {
                    best_gain = gain; alt_v = visits[c]; alt_c = c;
                }
            }
            if (alt_c >= 0) { best_c = alt_c; best_q = q_centered[alt_c]; }
            if (scfg.select_mode == 7 && best_c != root_greedy_cand &&
                root_greedy_cand >= 0 && root_greedy_cand < OBS_MAX_CANDS &&
                visits[root_greedy_cand] > 0.0f && legal[root_greedy_cand])
            {
                const bool tac_ok     = (has_tac_pfloor && tac_pfloor[best_c] > 0.0f &&
                                         q_shrunk[best_c] >= q_shrunk[root_greedy_cand]);
                const bool strong_vis = (visits[best_c] >= 1.50f * visits[root_greedy_cand]);
                const bool clear_q    = (q_shrunk[best_c] >= q_shrunk[root_greedy_cand] + 0.004f);
                if (!tac_ok && !strong_vis && !clear_q) {
                    best_c = root_greedy_cand;
                    best_q = q_centered[root_greedy_cand];
                }
            }
        }

        // Pure-NN Secondary aux_hp Tie-Break (lexicographic within primary Q noise band)
        if (scfg.hp_tiebreak_band > 0.0f && v_all >= scfg.hp_tiebreak_min_v) {
            const float min_vis_hp = std::max<float>(static_cast<float>(std::max<int32_t>(2, active_worlds / 2)), 0.15f * total_vis);
            const float base_hp = (visits[best_c] > 0.0f) ? q_hp_shrunk[best_c] : hp_all;
            int tb_c = best_c;
            float tb_hp = base_hp;
            for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                if (c == best_c) continue;
                if (visits[c] < min_vis_hp || world_hits[c] < min_wh) continue;
                if (q_centered[c] >= best_q - scfg.hp_tiebreak_band && q_hp_shrunk[c] > tb_hp + 1e-6f) {
                    tb_hp = q_hp_shrunk[c];
                    tb_c = c;
                }
            }
            if (tb_c != best_c && tb_hp > base_hp + scfg.hp_tiebreak_margin) {
                best_c = tb_c;
                best_q = q_centered[tb_c];
            }
        }
    }

    for (int c = 0; c < OBS_MAX_CANDS; ++c) {
        if (!root_cm[c] || visits[c] <= 0.0f) continue;
        const int a = root_cea[c];
        if (a >= 0 && a < 112) {
            if (out_visits_112) out_visits_112[a] = visits[c];
            if (out_q_112)      out_q_112[a] = std::clamp(q_centered[c], 0.0f, 1.0f);
        }
    }

    int32_t chosen_act = (best_c >= 0 && best_c < OBS_MAX_CANDS && root_cm[best_c]) ? root_cea[best_c] : root_greedy_act;

    // Guard 4b (v11.9): Strict Adjacent-Only (step == 0) High-Consensus Post-MCTS PV Pairwise Swap
    if (r->combat.choice.mode == CHOICE_NONE && chosen_act >= 1 && chosen_act <= 60 && active_worlds > 0) {
        const int hA = (chosen_act - 1) / 6;
        const auto root_turn = r->combat.player.turn_num;
        const bool chosen_is_bt = (hA >= 0 && hA < r->combat.player.hand.count &&
                                   r->combat.player.hand.cards[hA].id == CardId::BATTLE_TRANCE);
        int32_t pv_act_votes[64] = {};
        int32_t bt_deep_votes[64] = {};
        int32_t child_worlds = 0;

        for (int w = 0; w < n_worlds; ++w) {
            const sts2::search::WorldTreeV3& tr = mp->trees[w];
            if (tr.nodes.empty() || !tr.nodes[0].expanded) continue;
            const sts2::search::SearchNodeV3& root = tr.nodes[0];
            int32_t cur = -1;
            for (int k = 0; k < root.num_edges; ++k) {
                const sts2::search::SearchEdgeV3& ed = tr.edges[root.edge_offset + k];
                if (ed.env_act == chosen_act && ed.child >= 0 && tr.nodes[ed.child].expanded) {
                    cur = ed.child;
                    break;
                }
            }
            if (cur < 0) continue;
            child_worlds++;
            const int max_pv_steps = chosen_is_bt ? 3 : 1;
            uint8_t voted_bt[64] = {};
            for (int st = 0; st < max_pv_steps && cur >= 0; ++st) {
                const sts2::search::SearchNodeV3& nd = tr.nodes[cur];
                if (!nd.expanded || nd.state.done || nd.state.phase != PHASE_COMBAT || nd.state.combat.player.turn_num != root_turn) break;
                int32_t top_b = -1, top_bv = 0, top_ch = -1;
                for (int j = 0; j < nd.num_edges; ++j) {
                    const sts2::search::SearchEdgeV3& ced = tr.edges[nd.edge_offset + j];
                    if (ced.visits > top_bv) {
                        top_bv = ced.visits;
                        top_b = ced.env_act;
                        top_ch = ced.child;
                    }
                }
                if (top_b < 1 || top_b > 60 || top_bv < (st == 0 ? 2 : 1)) break;
                const int hb_cur = (top_b - 1) / 6;
                const int tb_cur = (top_b - 1) % 6;
                if (hb_cur >= 0 && hb_cur < nd.state.combat.player.hand.count) {
                    const CardInstance& pv_card = nd.state.combat.player.hand.cards[hb_cur];
                    for (int hr = 0; hr < r->combat.player.hand.count; ++hr) {
                        if (hr == hA) continue;
                        if (sts2::search::card_canonical_eq(r->combat.player.hand.cards[hr], pv_card)) {
                            const int32_t ab_root = 1 + hr * 6 + tb_cur;
                            if (ab_root >= 1 && ab_root <= 60 &&
                                sts2::search::tf_find_cand(root_cm, root_cea, ab_root) >= 0)
                            {
                                if (st == 0) pv_act_votes[ab_root]++;
                                if (chosen_is_bt && !voted_bt[ab_root]) { bt_deep_votes[ab_root]++; voted_bt[ab_root] = 1; }
                            }
                            break;
                        }
                    }
                }
                cur = top_ch;
            }
        }

        if (child_worlds >= std::max<int32_t>(2, (n_worlds + 1) / 2)) {
            CombatState root_det = r->combat;
            sts2::search::sanitize_combat_for_strict_det(root_det);
            const int alive_root = sts2::search::count_targetable_alive_enemies(root_det);
            const int32_t root_ehp = sts2::search::sum_alive_enemy_hp(root_det);
            int32_t best_swap = -1;
            int32_t best_sv = 0;
            for (int a = 1; a <= 60; ++a) {
                const int32_t cb = sts2::search::tf_find_cand(root_cm, root_cea, a);
                if (cb < 0 || (rpm_ptr && !rpm_ptr->keep[cb])) continue;
                if (pv_act_votes[a] * 3 >= child_worlds * 2 && pv_act_votes[a] > best_sv &&
                    sts2::search::pair_order_strictly_better_v10(root_det, alive_root, root_ehp, chosen_act, a))
                {
                    best_sv = pv_act_votes[a];
                    best_swap = a;
                } else if (chosen_is_bt && bt_deep_votes[a] * 3 >= child_worlds * 2 && bt_deep_votes[a] > best_sv &&
                           sts2::search::is_draw_before_battle_trance_strictly_better_v11(root_det, chosen_act, a))
                {
                    best_sv = bt_deep_votes[a];
                    best_swap = a;
                }
            }
            if (best_swap >= 1) {
                chosen_act = best_swap;
                if (out_visits_112 && chosen_act < 112 && out_visits_112[chosen_act] < 1.0f) out_visits_112[chosen_act] = 1.0f;
                if (out_q_112 && chosen_act < 112 && out_q_112[chosen_act] <= 0.0f) out_q_112[chosen_act] = std::clamp(root_vw, 0.0f, 1.0f);
            }
        }
    }

    // Guard 1b (v11.10): Post-MCTS Lethal Rescue — if MCTS itself chose END_TURN, a Potion, or a Power
    // when a 0-potion, 0-HP-loss deterministic lethal (depth <= 4) exists, rescue it cleanly (0% hijacking!)
    if (r->combat.choice.mode == CHOICE_NONE) {
        bool need_rescue = (chosen_act == 0) || sts2::search::is_combat_potion_action_v4(chosen_act);
        if (!need_rescue && chosen_act >= 1 && chosen_act <= 60) {
            const int ch_i = (chosen_act - 1) / 6;
            if (ch_i < r->combat.player.hand.count) {
                const auto& hc_r = r->combat.player.hand.cards[ch_i];
                const auto cm_r = get_card_meta(hc_r.id);
                if (get_effective_card_type(hc_r, cm_r) == CT_POWER) {
                    need_rescue = true;
                }
            }
        }
        if (need_rescue) {
            bool any_w = false;
            const int32_t lc = sts2::search::find_safe_1card_lethal_v10(*r, root_cm, root_cea, root_lg, any_w, chosen_act, true);
            if (lc >= 0 && lc < OBS_MAX_CANDS && root_cm[lc]) {
                chosen_act = root_cea[lc];
                if (out_visits_112 && chosen_act >= 0 && chosen_act < 112 && out_visits_112[chosen_act] < 1.0f) out_visits_112[chosen_act] = 1.0f;
                if (out_q_112 && chosen_act >= 0 && chosen_act < 112) out_q_112[chosen_act] = 1.0f;
            }
        }
    }

    mp->last_chosen_act = chosen_act;
    if (out_sims_run) *out_sims_run = std::max<int32_t>(1, total_sims);
    return chosen_act;
}

STS2_API int32_t e2e_v2_lockstep_combat_step(RunState*, int32_t, int32_t*, int32_t*, int32_t*, int32_t*, int32_t*, int32_t*, int32_t*, int32_t*, int32_t*, int32_t*, int32_t*) { return 0; }
STS2_API void e2e_v2_sim_rollout_combat(const RunState*, NativeCombatNetHandle*, int32_t, uint64_t, float*, float*, float*, float*, float*) {}
STS2_API int32_t e2e_v2_sim_replay_combat_exact(const RunState*, NativeCombatNetHandle*, uint64_t, int32_t*, int32_t*) { return 0; }

// ============================================================================
// Native C++20 INT8 STSN-2P (Version 27) Inference API (Zero Python / Zero GPU!)
// ============================================================================
struct CoopEvalCacheEntry {
    uint64_t h1 = 0;
    uint64_t h2 = 0;
    uint8_t  valid = 0;
    int32_t  num_cands = 0;
    int32_t  joint_ids[COOP_MAX_CANDS] = {};
    float    logits[COOP_MAX_CANDS] = {};
    float    v_win = 0.5f;
    float    v_mile = 0.0f;
    float    v_combat = 0.0f;
    float    aux_hp0 = 0.5f;
    float    aux_hp1 = 0.5f;
};

struct CoopNativeNetHandle {
    E2Ev4CoopNet net;
    E2Ev4CoopNetScratch scratch;
    std::mutex eval_mtx;
    static constexpr size_t CACHE_SIZE = 256;
    static constexpr size_t CACHE_MASK = CACHE_SIZE - 1;
    CoopEvalCacheEntry cache[CACHE_SIZE];

    // Pre-allocated single-eval observation buffers (zero heap churn during live polling!)
    float   globals_2p[2 * OBS_GLOBAL_F];
    float   relic_bits_2p[2 * OBS_RELIC_BITS];
    float   player_2p_ctx[2 * COOP_PLAYER_CTX_F];
    float   shared_2p_ctx[COOP_SHARED_CTX_F];
    int32_t act_types[COOP_MAX_ACTIVE];
    int32_t act_eids[COOP_MAX_ACTIVE];
    float   act_feats[COOP_MAX_ACTIVE * OBS_TOKEN_F];
    uint8_t act_owners[COOP_MAX_ACTIVE];
    int32_t deck_eids_2p[2 * OBS_MAX_DECK_BAG];
    uint8_t deck_counts_2p[2 * OBS_MAX_DECK_BAG * 3];
    uint8_t deck_meta_2p[2 * OBS_MAX_DECK_BAG * 2];
    int32_t relic_eids_2p[2 * OBS_MAX_RELIC_BAG];
    int16_t p_pwr_ids_2p[2 * OBS_MAX_POWERS];
    int16_t p_pwr_amts_2p[2 * OBS_MAX_POWERS];
    uint8_t e_pwr_tok[OBS_MAX_ENEMIES];
    int16_t e_pwr_ids[OBS_MAX_ENEMIES * OBS_MAX_POWERS];
    int16_t e_pwr_amts[OBS_MAX_ENEMIES * OBS_MAX_POWERS];
    uint8_t cand_mask[COOP_MAX_CANDS];
    int16_t cand_src_tok[COOP_MAX_CANDS];
    int16_t cand_dst_tok[COOP_MAX_CANDS];
    int16_t cand_sem_type[COOP_MAX_CANDS];
    float   cand_feats[COOP_MAX_CANDS * COOP_CAND_F];
    int32_t cand_env_act_id[COOP_MAX_CANDS];
    uint8_t cand_owners[COOP_MAX_CANDS];
    uint8_t is_macro[1];
    float   raw_logits[COOP_MAX_CANDS];
};

STS2_API void coop_live_snap_sizes(int32_t* out_player_sz, int32_t* out_enemy_sz, int32_t* out_combat_sz) {
    if (out_player_sz) *out_player_sz = static_cast<int32_t>(sizeof(LiveCoopPlayerSnap));
    if (out_enemy_sz)  *out_enemy_sz  = static_cast<int32_t>(sizeof(LiveCoopEnemySnap));
    if (out_combat_sz) *out_combat_sz = static_cast<int32_t>(sizeof(LiveCoopCombatSnap));
}

STS2_API CoopNativeNetHandle* coop_net_load(const char* bin_path, int32_t use_int8) {
    if (!bin_path) return nullptr;
    auto* h = new CoopNativeNetHandle();
    if (!h->net.load_from_file(bin_path, use_int8 != 0)) {
        delete h;
        return nullptr;
    }
    return h;
}

STS2_API void coop_net_destroy(CoopNativeNetHandle* h) {
    delete h;
}

STS2_API int32_t coop_net_version(const CoopNativeNetHandle* h) {
    return (h && h->net.loaded) ? h->net.cfg.version : 0;
}

STS2_API void coop_net_predict_batch(
    CoopNativeNetHandle* h,
    int32_t B,
    const float* globals_2p,
    const float* relic_bits_2p,
    const float* player_2p_ctx,
    const float* shared_2p_ctx,
    const int32_t* act_types,
    const int32_t* act_eids,
    const float* act_feats,
    const uint8_t* act_owners,
    const int32_t* deck_eids_2p,
    const uint8_t* deck_counts_2p,
    const uint8_t* deck_meta_2p,
    const int32_t* relic_eids_2p,
    const int16_t* p_pwr_ids_2p,
    const int16_t* p_pwr_amts_2p,
    const uint8_t* e_pwr_tok,
    const int16_t* e_pwr_ids,
    const int16_t* e_pwr_amts,
    const uint8_t* cand_mask,
    const int16_t* cand_src_tok,
    const int16_t* cand_dst_tok,
    const int16_t* cand_sem_type,
    const float* cand_feats,
    const uint8_t* cand_owners,
    const uint8_t* is_macro,
    float* out_logits,
    float* out_v_win,
    float* out_v_mile,
    float* out_v_combat,
    float* out_aux_hp0,
    float* out_aux_hp1,
    int32_t use_mt)
{
    if (!h || !h->net.loaded || B <= 0) return;
    std::lock_guard<std::mutex> lk(h->eval_mtx);
    h->net.forward_batch(
        B,
        globals_2p, relic_bits_2p, player_2p_ctx, shared_2p_ctx,
        act_types, act_eids, act_feats, act_owners,
        deck_eids_2p, deck_counts_2p, deck_meta_2p, relic_eids_2p,
        p_pwr_ids_2p, p_pwr_amts_2p, e_pwr_tok, e_pwr_ids, e_pwr_amts,
        cand_mask, cand_src_tok, cand_dst_tok, cand_sem_type, cand_feats, cand_owners,
        is_macro,
        out_logits, out_v_win, out_v_mile, out_v_combat,
        h->scratch, use_mt != 0,
        out_aux_hp0, out_aux_hp1);
}

static int32_t coop_eval_state_cached_locked(
    CoopNativeNetHandle* h,
    const CoopRunState& cr,
    int32_t* out_num_cands,
    int32_t* out_cand_joint_ids,
    float* out_cand_logits,
    float* out_v_win,
    float* out_v_mile,
    float* out_v_combat,
    float* out_aux_hp0,
    float* out_aux_hp1,
    int32_t use_mt)
{
    encode_coop_obs(
        cr,
        h->globals_2p, h->relic_bits_2p, h->player_2p_ctx, h->shared_2p_ctx,
        h->act_types, h->act_eids, h->act_feats, h->act_owners,
        h->deck_eids_2p, h->deck_counts_2p, h->deck_meta_2p, h->relic_eids_2p,
        h->p_pwr_ids_2p, h->p_pwr_amts_2p, h->e_pwr_tok, h->e_pwr_ids, h->e_pwr_amts,
        h->cand_mask, h->cand_src_tok, h->cand_dst_tok, h->cand_sem_type,
        h->cand_feats, h->cand_env_act_id, h->cand_owners, h->is_macro,
        nullptr, nullptr, nullptr, nullptr);

    // 128-bit hash of the COMPLETE encoded 2P observation (including all candidate pointers & features!)
    uint64_t h1 = 0xCBF29CE484222325ULL;
    uint64_t h2 = 0x9E3779B97F4A7C15ULL;
    hash_obs_bytes_128(h->globals_2p, sizeof(h->globals_2p), h1, h2);
    hash_obs_bytes_128(h->relic_bits_2p, sizeof(h->relic_bits_2p), h1, h2);
    hash_obs_bytes_128(h->player_2p_ctx, sizeof(h->player_2p_ctx), h1, h2);
    hash_obs_bytes_128(h->shared_2p_ctx, sizeof(h->shared_2p_ctx), h1, h2);
    hash_obs_bytes_128(h->act_types, sizeof(h->act_types), h1, h2);
    hash_obs_bytes_128(h->act_eids, sizeof(h->act_eids), h1, h2);
    hash_obs_bytes_128(h->act_feats, sizeof(h->act_feats), h1, h2);
    hash_obs_bytes_128(h->act_owners, sizeof(h->act_owners), h1, h2);
    hash_obs_bytes_128(h->deck_eids_2p, sizeof(h->deck_eids_2p), h1, h2);
    hash_obs_bytes_128(h->deck_counts_2p, sizeof(h->deck_counts_2p), h1, h2);
    hash_obs_bytes_128(h->deck_meta_2p, sizeof(h->deck_meta_2p), h1, h2);
    hash_obs_bytes_128(h->relic_eids_2p, sizeof(h->relic_eids_2p), h1, h2);
    hash_obs_bytes_128(h->p_pwr_ids_2p, sizeof(h->p_pwr_ids_2p), h1, h2);
    hash_obs_bytes_128(h->p_pwr_amts_2p, sizeof(h->p_pwr_amts_2p), h1, h2);
    hash_obs_bytes_128(h->e_pwr_tok, sizeof(h->e_pwr_tok), h1, h2);
    hash_obs_bytes_128(h->e_pwr_ids, sizeof(h->e_pwr_ids), h1, h2);
    hash_obs_bytes_128(h->e_pwr_amts, sizeof(h->e_pwr_amts), h1, h2);
    hash_obs_bytes_128(h->cand_mask, sizeof(h->cand_mask), h1, h2);
    hash_obs_bytes_128(h->cand_src_tok, sizeof(h->cand_src_tok), h1, h2);
    hash_obs_bytes_128(h->cand_dst_tok, sizeof(h->cand_dst_tok), h1, h2);
    hash_obs_bytes_128(h->cand_sem_type, sizeof(h->cand_sem_type), h1, h2);
    hash_obs_bytes_128(h->cand_feats, sizeof(h->cand_feats), h1, h2);
    hash_obs_bytes_128(h->cand_env_act_id, sizeof(h->cand_env_act_id), h1, h2);
    hash_obs_bytes_128(h->cand_owners, sizeof(h->cand_owners), h1, h2);
    hash_obs_bytes_128(h->is_macro, sizeof(h->is_macro), h1, h2);

    auto& ce = h->cache[static_cast<size_t>(h1 & CoopNativeNetHandle::CACHE_MASK)];
    if (ce.valid && ce.h1 == h1 && ce.h2 == h2) {
        *out_num_cands = ce.num_cands;
        if (ce.num_cands > 0) {
            std::memcpy(out_cand_joint_ids, ce.joint_ids, sizeof(int32_t) * static_cast<size_t>(ce.num_cands));
            std::memcpy(out_cand_logits, ce.logits, sizeof(float) * static_cast<size_t>(ce.num_cands));
        }
        if (out_v_win) *out_v_win = ce.v_win;
        if (out_v_mile) *out_v_mile = ce.v_mile;
        if (out_v_combat) *out_v_combat = ce.v_combat;
        if (out_aux_hp0) *out_aux_hp0 = ce.aux_hp0;
        if (out_aux_hp1) *out_aux_hp1 = ce.aux_hp1;
        return 1;
    }

    float vw = 0.5f, vm = 0.0f, vc = 0.0f, hp0 = 0.5f, hp1 = 0.5f;
    h->net.forward_batch(
        1,
        h->globals_2p, h->relic_bits_2p, h->player_2p_ctx, h->shared_2p_ctx,
        h->act_types, h->act_eids, h->act_feats, h->act_owners,
        h->deck_eids_2p, h->deck_counts_2p, h->deck_meta_2p, h->relic_eids_2p,
        h->p_pwr_ids_2p, h->p_pwr_amts_2p, h->e_pwr_tok, h->e_pwr_ids, h->e_pwr_amts,
        h->cand_mask, h->cand_src_tok, h->cand_dst_tok, h->cand_sem_type, h->cand_feats, h->cand_owners,
        h->is_macro,
        h->raw_logits, &vw, &vm, &vc,
        h->scratch, use_mt != 0,
        &hp0, &hp1);

    int32_t n = 0;
    for (int32_t c = 0; c < COOP_MAX_CANDS; ++c) {
        if (h->cand_mask[c] == 0) continue;
        ce.joint_ids[n] = h->cand_env_act_id[c];
        ce.logits[n] = h->raw_logits[c];
        n++;
    }
    ce.h1 = h1;
    ce.h2 = h2;
    ce.valid = 1;
    ce.num_cands = n;
    ce.v_win = vw;
    ce.v_mile = vm;
    ce.v_combat = vc;
    ce.aux_hp0 = hp0;
    ce.aux_hp1 = hp1;

    *out_num_cands = n;
    if (n > 0) {
        std::memcpy(out_cand_joint_ids, ce.joint_ids, sizeof(int32_t) * static_cast<size_t>(n));
        std::memcpy(out_cand_logits, ce.logits, sizeof(float) * static_cast<size_t>(n));
    }
    if (out_v_win) *out_v_win = vw;
    if (out_v_mile) *out_v_mile = vm;
    if (out_v_combat) *out_v_combat = vc;
    if (out_aux_hp0) *out_aux_hp0 = hp0;
    if (out_aux_hp1) *out_aux_hp1 = hp1;
    return 1;
}

STS2_API void coop_live_ext_sizes(
    int32_t* out_player_ext_sz,
    int32_t* out_enemy_ext_sz,
    int32_t* out_combat_ext_sz,
    int32_t* out_card_rew_sz,
    int32_t* out_map_eval_sz)
{
    if (out_player_ext_sz) *out_player_ext_sz = static_cast<int32_t>(sizeof(LiveCoopPlayerExtra));
    if (out_enemy_ext_sz)  *out_enemy_ext_sz  = static_cast<int32_t>(sizeof(LiveCoopEnemyExtra));
    if (out_combat_ext_sz) *out_combat_ext_sz = static_cast<int32_t>(sizeof(LiveCoopCombatExtra));
    if (out_card_rew_sz)   *out_card_rew_sz   = static_cast<int32_t>(sizeof(LiveCoopCardRewardSnap));
    if (out_map_eval_sz)   *out_map_eval_sz   = static_cast<int32_t>(sizeof(LiveCoopMapEvalSnap));
}

STS2_API int32_t coop_net_eval_live_combat_ext(
    CoopNativeNetHandle* h,
    const LiveCoopCombatSnap* snap,
    const LiveCoopCombatExtra* ext,
    int32_t* out_num_cands,
    int32_t* out_cand_joint_ids,
    float* out_cand_logits,
    float* out_v_win,
    float* out_v_mile,
    float* out_v_combat,
    float* out_aux_hp0,
    float* out_aux_hp1,
    int32_t use_mt)
{
    if (!h || !h->net.loaded || !snap || !out_num_cands || !out_cand_joint_ids || !out_cand_logits) return 0;
    std::lock_guard<std::mutex> lk(h->eval_mtx);

    CoopRunState cr{};
    build_coop_run_state_from_live_snap(*snap, cr);
    if (ext) apply_live_coop_combat_extra(*snap, *ext, cr);
    return coop_eval_state_cached_locked(
        h, cr, out_num_cands, out_cand_joint_ids, out_cand_logits,
        out_v_win, out_v_mile, out_v_combat, out_aux_hp0, out_aux_hp1, use_mt);
}

STS2_API int32_t coop_net_eval_live_combat(
    CoopNativeNetHandle* h,
    const LiveCoopCombatSnap* snap,
    int32_t* out_num_cands,
    int32_t* out_cand_joint_ids,
    float* out_cand_logits,
    float* out_v_win,
    float* out_v_mile,
    float* out_v_combat,
    float* out_aux_hp0,
    float* out_aux_hp1,
    int32_t use_mt)
{
    return coop_net_eval_live_combat_ext(
        h, snap, nullptr, out_num_cands, out_cand_joint_ids, out_cand_logits,
        out_v_win, out_v_mile, out_v_combat, out_aux_hp0, out_aux_hp1, use_mt);
}

STS2_API int32_t coop_net_eval_live_card_reward(
    CoopNativeNetHandle* h,
    const LiveCoopCardRewardSnap* snap,
    int32_t* out_num_cands,
    int32_t* out_cand_joint_ids,
    float* out_cand_logits,
    float* out_v_win,
    float* out_v_mile,
    float* out_v_combat,
    int32_t use_mt)
{
    if (!h || !h->net.loaded || !snap || !out_num_cands || !out_cand_joint_ids || !out_cand_logits) return 0;
    std::lock_guard<std::mutex> lk(h->eval_mtx);

    CoopRunState cr{};
    build_coop_card_reward_from_live_snap(*snap, cr);
    return coop_eval_state_cached_locked(
        h, cr, out_num_cands, out_cand_joint_ids, out_cand_logits,
        out_v_win, out_v_mile, out_v_combat, nullptr, nullptr, use_mt);
}

STS2_API int32_t coop_net_eval_live_map(
    CoopNativeNetHandle* h,
    const LiveCoopMapEvalSnap* snap,
    int32_t* out_num_cands,
    int32_t* out_cand_joint_ids,
    float* out_cand_logits,
    float* out_v_win,
    float* out_v_mile,
    float* out_v_combat,
    int32_t use_mt)
{
    if (!h || !h->net.loaded || !snap || !out_num_cands || !out_cand_joint_ids || !out_cand_logits) return 0;
    std::lock_guard<std::mutex> lk(h->eval_mtx);

    CoopRunState cr{};
    build_coop_map_from_live_snap(*snap, cr);
    return coop_eval_state_cached_locked(
        h, cr, out_num_cands, out_cand_joint_ids, out_cand_logits,
        out_v_win, out_v_mile, out_v_combat, nullptr, nullptr, use_mt);
}

// ============================================================================
// Unified 2P Macro Evaluator: runs EVERY non-combat 2P phase (Map, Ancient/Neow,
// CardReward, Shop, FakeShop, RestSite+Mend, Shared & Independent Events,
// Treasure 2-Relic Drafting, PotionReward, DeckSelect, RelicReward) natively
// through STSN-2P INT8 with BOTH players' full synced RunStates!
// ============================================================================
STS2_API int32_t coop_net_eval_live_run_pair(
    CoopNativeNetHandle* h,
    const RunState* p0_rs,
    const RunState* p1_rs,
    int32_t coop_phase,
    int32_t actor_slot,
    int32_t is_shared_event,
    int32_t rest_done_mask,
    int32_t treasure_done_mask,
    int32_t treasure_relic_id_0,
    int32_t treasure_relic_id_1,
    int32_t* out_best_act,
    int32_t* out_num_cands,
    int32_t* out_cand_acts,
    float* out_cand_probs,
    float* out_cand_logits,
    float* out_v_win,
    int32_t use_mt)
{
    if (!h || !h->net.loaded || !p0_rs || !p1_rs || !out_num_cands || !out_cand_acts || !out_cand_probs || !out_cand_logits)
        return 0;
    std::lock_guard<std::mutex> lk(h->eval_mtx);

    const int slot = actor_slot & 1;
    CoopRunState cr{};
    cr.p[0] = *p0_rs;
    cr.p[1] = *p1_rs;
    cr.p[0].is_multiplayer = 1;
    cr.p[1].is_multiplayer = 1;
    cr.coop_phase = static_cast<uint8_t>(coop_phase);
    cr.macro_actor = static_cast<uint8_t>(slot);
    cr.is_shared_event = is_shared_event ? 1 : 0;
    cr.rest_done_mask = static_cast<uint8_t>(rest_done_mask & 3);
    cr.treasure_done_mask = static_cast<uint8_t>(treasure_done_mask & 3);
    cr.treasure_taken_mask = 0;
    cr.done = 0;
    cr.won = 0;

    if (cr.coop_phase == PHASE_EVENT && cr.is_shared_event) {
        const int other = slot ^ 1;
        cr.p[other].phase = PHASE_EVENT;
        cr.p[other].cur_event_id = cr.p[slot].cur_event_id;
        // Preserve per-player event_opts when caller synced both P0 & P1 independently (exact 0.5*(p0+p1) averaging!);
        // only fall back to memcpy if other player had no options synced.
        if (cr.p[other].num_event_opts == 0) {
            cr.p[other].num_event_opts = cr.p[slot].num_event_opts;
            std::memcpy(cr.p[other].event_opts, cr.p[slot].event_opts, sizeof(cr.p[slot].event_opts));
        }
    }

    if (cr.coop_phase == PHASE_TREASURE) {
        cr.treasure_relics[0] = (treasure_relic_id_0 > 0 && treasure_relic_id_0 <= static_cast<int32_t>(NUM_RELICS))
            ? find_relic_catalog_idx_by_id(static_cast<RelicId>(treasure_relic_id_0)) : uint16_t(0xFFFF);
        cr.treasure_relics[1] = (treasure_relic_id_1 > 0 && treasure_relic_id_1 <= static_cast<int32_t>(NUM_RELICS))
            ? find_relic_catalog_idx_by_id(static_cast<RelicId>(treasure_relic_id_1)) : uint16_t(0xFFFF);
        if (cr.treasure_relics[0] == 0xFFFF && cr.p[slot].offered_relic_cat != 0xFFFF)
            cr.treasure_relics[0] = cr.p[slot].offered_relic_cat;
    }

    int32_t raw_nc = 0;
    int32_t raw_jids[COOP_MAX_CANDS];
    float   raw_logits[COOP_MAX_CANDS];
    float   vw = 0.5f, vm = 0.0f, vc = 0.0f;
    if (!coop_eval_state_cached_locked(
            h, cr, &raw_nc, raw_jids, raw_logits, &vw, &vm, &vc, nullptr, nullptr, use_mt)) {
        return 0;
    }

    const int32_t stride = slot * COOP_ACT_PLAYER_STRIDE;
    const bool single_treasure_compat = (cr.coop_phase == PHASE_TREASURE && treasure_relic_id_1 <= 0);
    int32_t n = 0;
    float max_lg = -1e30f;
    for (int32_t i = 0; i < raw_nc && n < 64; ++i) {
        const int32_t jid = raw_jids[i];
        int32_t lact = -1;
        if (cr.coop_phase == PHASE_MAP) {
            if (jid >= E2E_ACT_MAP_START && jid < E2E_ACT_MAP_START + 7) {
                lact = jid;
            } else if (jid >= stride + ACT_EXT_OOC_DRINK_START && jid < stride + ACT_EXT_OOC_DRINK_START + MAX_POTIONS) {
                lact = jid - stride;
            } else if (jid >= stride + ACT_EXT_OOC_DISCARD_START && jid < stride + ACT_EXT_OOC_DISCARD_START + MAX_POTIONS) {
                lact = jid - stride;
            }
        } else if (cr.coop_phase == PHASE_EVENT && cr.is_shared_event) {
            if (jid >= E2E_ACT_OPT_START && jid < E2E_ACT_OPT_START + 6) lact = jid;
        } else {
            if (jid >= stride && jid < stride + COOP_ACT_PLAYER_STRIDE) {
                lact = jid - stride;
                if (single_treasure_compat) {
                    if (lact == ACT_EXT_TREASURE_2P_BASE) lact = E2E_ACT_OPT_START;
                    else if (lact == ACT_EXT_TREASURE_2P_BASE + 2) lact = E2E_ACT_OPT_START + 1;
                    else continue;
                }
            }
        }
        if (lact < 0) continue;
        out_cand_acts[n] = lact;
        out_cand_logits[n] = raw_logits[i];
        if (raw_logits[i] > max_lg) max_lg = raw_logits[i];
        n++;
    }

    double sum_e = 0.0;
    int32_t best_act = (n > 0) ? out_cand_acts[0] : -1;
    float best_lg = -1e30f;
    for (int32_t i = 0; i < n; ++i) {
        double e = std::exp(static_cast<double>(out_cand_logits[i] - max_lg));
        out_cand_probs[i] = static_cast<float>(e);
        sum_e += e;
        if (out_cand_logits[i] > best_lg) {
            best_lg = out_cand_logits[i];
            best_act = out_cand_acts[i];
        }
    }
    const float inv = (sum_e > 0.0) ? static_cast<float>(1.0 / sum_e) : (n > 0 ? 1.0f / n : 0.0f);
    for (int32_t i = 0; i < n; ++i) out_cand_probs[i] *= inv;

    *out_num_cands = n;
    if (out_best_act) *out_best_act = best_act;
    if (out_v_win) *out_v_win = vw;
    return n > 0 ? 1 : 0;
}

// ============================================================================
// Packed Zero-Copy 2P Obs Flat Export (for RTX 4090 PyTorch BF16 GPU Server!)
// Exact bit-identical encoding to coop_net_eval_live_combat_ext / run_pair!
// ============================================================================
struct CoopObsFlat {
    float   globals_2p[2 * 160];
    float   relic_bits_2p[2 * 208];
    float   player_2p_ctx[2 * COOP_PLAYER_CTX_F];
    float   shared_2p_ctx[COOP_SHARED_CTX_F];
    int32_t act_types[COOP_MAX_ACTIVE];
    int32_t act_eids[COOP_MAX_ACTIVE];
    float   act_feats[COOP_MAX_ACTIVE * 24];
    int32_t deck_eids_2p[2 * 48];
    int32_t relic_eids_2p[2 * 40];
    float   cand_feats[COOP_MAX_CANDS * COOP_CAND_F];
    int32_t cand_env_act_id[COOP_MAX_CANDS];
    int16_t p_pwr_ids_2p[2 * 20];
    int16_t p_pwr_amts_2p[2 * 20];
    int16_t e_pwr_ids[6 * 20];
    int16_t e_pwr_amts[6 * 20];
    int16_t cand_src_tok[COOP_MAX_CANDS];
    int16_t cand_dst_tok[COOP_MAX_CANDS];
    int16_t cand_sem_type[COOP_MAX_CANDS];
    uint8_t act_owners[COOP_MAX_ACTIVE];
    uint8_t deck_counts_2p[2 * 48 * 3];
    uint8_t deck_meta_2p[2 * 48 * 2];
    uint8_t e_pwr_tok[6];
    uint8_t cand_mask[COOP_MAX_CANDS];
    uint8_t cand_owners[COOP_MAX_CANDS];
    uint8_t is_macro;
    uint8_t _pad[2];
};

static inline void encode_coop_state_to_flat(const CoopRunState& cr, CoopObsFlat* out) noexcept {
    std::memset(out, 0, sizeof(CoopObsFlat));
    std::memset(out->e_pwr_tok, 255, sizeof(out->e_pwr_tok));
    encode_coop_obs(
        cr,
        out->globals_2p, out->relic_bits_2p, out->player_2p_ctx, out->shared_2p_ctx,
        out->act_types, out->act_eids, out->act_feats, out->act_owners,
        out->deck_eids_2p, out->deck_counts_2p, out->deck_meta_2p, out->relic_eids_2p,
        out->p_pwr_ids_2p, out->p_pwr_amts_2p, out->e_pwr_tok, out->e_pwr_ids, out->e_pwr_amts,
        out->cand_mask, out->cand_src_tok, out->cand_dst_tok, out->cand_sem_type,
        out->cand_feats, out->cand_env_act_id, out->cand_owners, &out->is_macro,
        nullptr, nullptr, nullptr, nullptr);
}

STS2_API int32_t coop_obs_flat_size() {
    return static_cast<int32_t>(sizeof(CoopObsFlat));
}

STS2_API int32_t coop_encode_live_combat_ext_flat(
    const LiveCoopCombatSnap* snap,
    const LiveCoopCombatExtra* ext,
    CoopObsFlat* out)
{
    if (!snap || !out) return 0;
    CoopRunState cr{};
    build_coop_run_state_from_live_snap(*snap, cr);
    if (ext) apply_live_coop_combat_extra(*snap, *ext, cr);
    encode_coop_state_to_flat(cr, out);
    return 1;
}

STS2_API int32_t coop_encode_live_card_reward_flat(
    const LiveCoopCardRewardSnap* snap,
    CoopObsFlat* out)
{
    if (!snap || !out) return 0;
    CoopRunState cr{};
    build_coop_card_reward_from_live_snap(*snap, cr);
    encode_coop_state_to_flat(cr, out);
    return 1;
}

STS2_API int32_t coop_encode_live_run_pair_flat(
    const RunState* p0_rs,
    const RunState* p1_rs,
    int32_t coop_phase,
    int32_t actor_slot,
    int32_t is_shared_event,
    int32_t rest_done_mask,
    int32_t treasure_done_mask,
    int32_t treasure_relic_id_0,
    int32_t treasure_relic_id_1,
    CoopObsFlat* out)
{
    if (!p0_rs || !p1_rs || !out) return 0;
    const int slot = actor_slot & 1;
    CoopRunState cr{};
    cr.p[0] = *p0_rs;
    cr.p[1] = *p1_rs;
    cr.p[0].is_multiplayer = 1;
    cr.p[1].is_multiplayer = 1;
    cr.coop_phase = static_cast<uint8_t>(coop_phase);
    cr.macro_actor = static_cast<uint8_t>(slot);
    cr.is_shared_event = is_shared_event ? 1 : 0;
    cr.rest_done_mask = static_cast<uint8_t>(rest_done_mask & 3);
    cr.treasure_done_mask = static_cast<uint8_t>(treasure_done_mask & 3);
    cr.treasure_taken_mask = 0;
    cr.done = 0;
    cr.won = 0;
    if (cr.coop_phase == PHASE_EVENT && cr.is_shared_event) {
        const int other = slot ^ 1;
        cr.p[other].phase = PHASE_EVENT;
        cr.p[other].cur_event_id = cr.p[slot].cur_event_id;
        // Preserve per-player event_opts when caller synced both P0 & P1 independently (exact 0.5*(p0+p1) averaging!);
        // only fall back to memcpy if other player had no options synced.
        if (cr.p[other].num_event_opts == 0) {
            cr.p[other].num_event_opts = cr.p[slot].num_event_opts;
            std::memcpy(cr.p[other].event_opts, cr.p[slot].event_opts, sizeof(cr.p[slot].event_opts));
        }
    }
    if (cr.coop_phase == PHASE_TREASURE) {
        cr.treasure_relics[0] = (treasure_relic_id_0 > 0 && treasure_relic_id_0 <= static_cast<int32_t>(NUM_RELICS))
            ? find_relic_catalog_idx_by_id(static_cast<RelicId>(treasure_relic_id_0)) : uint16_t(0xFFFF);
        cr.treasure_relics[1] = (treasure_relic_id_1 > 0 && treasure_relic_id_1 <= static_cast<int32_t>(NUM_RELICS))
            ? find_relic_catalog_idx_by_id(static_cast<RelicId>(treasure_relic_id_1)) : uint16_t(0xFFFF);
        if (cr.treasure_relics[0] == 0xFFFF && cr.p[slot].offered_relic_cat != 0xFFFF)
            cr.treasure_relics[0] = cr.p[slot].offered_relic_cat;
    }
    encode_coop_state_to_flat(cr, out);
    return 1;
}

// Helper: populate cr.p[0].combat.choice & choice_actor_slot for 2P in-combat modals (Hand/Pile/Discover/Tutor!)
static inline void apply_live_combat_choice_to_coop(
    CoopRunState& cr, int32_t actor_slot, const LiveCombatChoiceSync& ch) noexcept
{
    CombatState& cs = cr.p[0].combat;
    cs.choice_actor_slot = static_cast<uint8_t>(actor_slot & 1);
    auto& dst = cs.choice;
    dst = ChoiceState{};
    dst.mode = static_cast<uint8_t>(std::clamp<int32_t>(ch.mode, 0, NUM_CHOICE_MODES - 1));
    dst.pending_draw = static_cast<uint8_t>(std::clamp<int32_t>(ch.pending_draw, 0, 255));
    dst.pending_str = static_cast<uint8_t>(std::clamp<int32_t>(ch.pending_str, 0, 255));
    dst.pending_exhaust = static_cast<uint8_t>(ch.pending_exhaust & 0xFF);
    dst.pending_rupture_str = static_cast<int16_t>(ch.pending_rupture_str);
    dst.pending_enemy_idx = static_cast<int8_t>(std::clamp<int32_t>(ch.pending_enemy_idx, -1, MAX_ENEMIES - 1));
    dst.pending_curse_rank = static_cast<uint8_t>(std::clamp<int32_t>(ch.pending_curse_rank, 0, 10));
    const int nc = std::clamp<int32_t>(ch.num_candidates, 0, std::min<int32_t>(48, MAX_CHOICE_CANDS));
    dst.num_candidates = static_cast<uint8_t>(nc);
    for (int i = 0; i < nc; ++i) dst.candidates[i] = ch.candidates[i];
    for (int i = 0; i < 3; ++i) {
        int32_t cid = ch.discover_ids[i];
        dst.discover_ids[i] = (cid > 0 && cid <= NUM_CARDS) ? static_cast<CardId>(cid) : CardId::NONE;
    }
}

STS2_API int32_t coop_encode_live_combat_choice_flat(
    const LiveCoopCombatSnap* snap,
    const LiveCoopCombatExtra* ext,
    int32_t actor_slot,
    const LiveCombatChoiceSync* ch,
    CoopObsFlat* out)
{
    if (!snap || !ch || !out) return 0;
    CoopRunState cr{};
    build_coop_run_state_from_live_snap(*snap, cr);
    if (ext) apply_live_coop_combat_extra(*snap, *ext, cr);
    apply_live_combat_choice_to_coop(cr, actor_slot, *ch);
    encode_coop_state_to_flat(cr, out);
    return 1;
}

STS2_API int32_t coop_net_eval_live_combat_choice(
    CoopNativeNetHandle* h,
    const LiveCoopCombatSnap* snap,
    const LiveCoopCombatExtra* ext,
    int32_t actor_slot,
    const LiveCombatChoiceSync* ch,
    int32_t* out_best_act,
    int32_t* out_num_cands,
    int32_t* out_cand_acts,
    float* out_cand_probs,
    float* out_cand_logits,
    float* out_v_win,
    int32_t use_mt)
{
    if (!h || !h->net.loaded || !snap || !ch || !out_num_cands || !out_cand_acts || !out_cand_probs || !out_cand_logits)
        return 0;
    std::lock_guard<std::mutex> lk(h->eval_mtx);

    const int slot = actor_slot & 1;
    CoopRunState cr{};
    build_coop_run_state_from_live_snap(*snap, cr);
    if (ext) apply_live_coop_combat_extra(*snap, *ext, cr);
    apply_live_combat_choice_to_coop(cr, slot, *ch);

    int32_t raw_nc = 0;
    int32_t raw_jids[COOP_MAX_CANDS];
    float   raw_logits[COOP_MAX_CANDS];
    float   vw = 0.5f, vm = 0.0f, vc = 0.0f;
    if (!coop_eval_state_cached_locked(
            h, cr, &raw_nc, raw_jids, raw_logits, &vw, &vm, &vc, nullptr, nullptr, use_mt)) {
        return 0;
    }

    const int32_t stride = slot * COOP_ACT_PLAYER_STRIDE;
    int32_t n = 0;
    float max_lg = -1e30f;
    for (int32_t i = 0; i < raw_nc && n < 64; ++i) {
        const int32_t jid = raw_jids[i];
        if (jid < stride || jid >= stride + COOP_ACT_PLAYER_STRIDE) continue;
        out_cand_acts[n] = jid - stride;
        out_cand_logits[n] = raw_logits[i];
        if (raw_logits[i] > max_lg) max_lg = raw_logits[i];
        n++;
    }
    double sum_e = 0.0;
    int32_t best_act = (n > 0) ? out_cand_acts[0] : -1;
    float best_lg = -1e30f;
    for (int32_t i = 0; i < n; ++i) {
        double e = std::exp(static_cast<double>(out_cand_logits[i] - max_lg));
        out_cand_probs[i] = static_cast<float>(e);
        sum_e += e;
        if (out_cand_logits[i] > best_lg) {
            best_lg = out_cand_logits[i];
            best_act = out_cand_acts[i];
        }
    }
    const float inv = (sum_e > 0.0) ? static_cast<float>(1.0 / sum_e) : (n > 0 ? 1.0f / n : 0.0f);
    for (int32_t i = 0; i < n; ++i) out_cand_probs[i] *= inv;

    *out_num_cands = n;
    if (out_best_act) *out_best_act = best_act;
    if (out_v_win) *out_v_win = vw;
    return n > 0 ? 1 : 0;
}

} // extern "C"
