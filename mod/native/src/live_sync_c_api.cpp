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
#include "sts2/infer/net_infer.hpp"
#include "sts2/search/mcts_tree.hpp"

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

struct NativeCombatNetHandle {
    E2Ev3Net net;
    E2Ev3NetScratch scratch;
    std::mutex infer_mu;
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
    E2Ev3NetScratch* custom_scratch = nullptr)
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
            lg, vw, vm, vc,
            *custom_scratch, /*use_mt=*/false);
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
            lg, vw, vm, vc,
            h->scratch, /*use_mt=*/use_mt_live);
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
    r->map.num_rooms = static_cast<uint8_t>(d->map_num_rooms > 0 ? d->map_num_rooms : kActMapSpecs[r->biome].base_rooms);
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
    r->fur_coat_act              = (x->fur_coat_act >= 0 && x->fur_coat_act <= 2) ? static_cast<uint8_t>(x->fur_coat_act) : uint8_t(0xFF);
    for (int i = 0; i < 19; ++i) r->fur_coat_marked[i] = x->fur_coat_marked[i];
    r->sword_of_stone_elites     = static_cast<uint8_t>(std::clamp<int32_t>(x->sword_of_stone_elites, 0, 10));
    r->paels_wing_sacrifices     = static_cast<uint8_t>(std::clamp<int32_t>(x->paels_wing_sacrifices, 0, 10));
    r->glass_eye_left            = static_cast<uint8_t>(std::clamp<int32_t>(x->glass_eye_left, 0, 10));
    r->paels_tooth_count         = static_cast<uint8_t>(std::clamp<int32_t>(x->paels_tooth_count, 0, 10));
    r->wongo_ticket_combats_left = static_cast<uint8_t>(std::clamp<int32_t>(x->wongo_ticket_combats_left, 0, 10));
    r->toy_box_wax_count         = static_cast<uint8_t>(std::clamp<int32_t>(x->toy_box_wax_count, 0, 10));
    r->toy_box_wax_melted        = static_cast<uint8_t>(std::clamp<int32_t>(x->toy_box_wax_melted, 0, 10));
    r->toy_box_combats_seen      = static_cast<uint8_t>(std::clamp<int32_t>(x->toy_box_combats_seen, 0, 30));
    r->golden_compass_act        = (x->golden_compass_act >= 0 && x->golden_compass_act <= 2) ? static_cast<uint8_t>(x->golden_compass_act) : uint8_t(0xFF);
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

// Quad-character Strict No-S/L PIMC-DAG-MCTS (`L4_vwin_noleth` parity with mcts_tree.hpp & search_c_api.cpp)
// Uses exact WorldTreeV3, SearchConfigV3, MuZero Q-norm, KataGo world-calibrated FPU, canonical duplicate-card
// edge merging, Zobrist DAG TT, productive loop fast-forward, per-turn-only gamma_turn=0.9995, sel_tiered gating,
// and within-world baseline-centered select_mode=2 (visits + Q override).
struct LiveMctsPool {
    sts2::search::SearchConfigV3 scfg;
    std::vector<sts2::search::WorldTreeV3> trees;
    E2Ev3NetScratch batch_scratch;

    // Preallocated flat cross-world batch buffers (zero per-search heap allocs!)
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
    std::vector<float>   b_lg;
    std::vector<float>   b_vw;

    LiveMctsPool(int32_t nw, float cp, float gm)
        : trees(static_cast<size_t>(std::clamp<int32_t>(nw, 1, 16)))
    {
        const int32_t W = std::clamp<int32_t>(nw, 1, 16);
        scfg.n_worlds           = W;
        scfg.max_sims_per_world = 16;
        scfg.c_puct             = (cp > 0.0f) ? cp : 1.0f;
        scfg.fpu_reduction      = 0.15f;
        scfg.fpu_root_reduction = 0.20f;
        scfg.q_scale_floor      = 0.05f;
        scfg.use_q_norm         = 1;
        scfg.prior_temp         = 1.25f;
        scfg.w_mile             = 0.0f;
        scfg.w_hp               = 0.0f;
        scfg.gamma_turn         = (gm > 0.0f && gm <= 1.0f) ? gm : 0.9995f;
        scfg.select_mode        = 2;
        scfg.select_param       = 0.005f;
        scfg.use_tt             = 1;
        scfg.use_lethal         = 0;
        scfg.use_loop_ff        = 1;
        scfg.micro_tiebreak     = 0.0f;
        scfg.use_turn_beam      = 0;
        scfg.hp_tiebreak_band   = 0.0f;

        const size_t ws = static_cast<size_t>(W);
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
        b_lg.resize(ws * OBS_MAX_CANDS);
        b_vw.resize(ws);
    }
};

STS2_API void* mcts_create(int32_t num_worlds, float c_puct, float gamma, int32_t) {
    return new LiveMctsPool(num_worlds, c_puct, gamma);
}

STS2_API void mcts_destroy(void* ptr) {
    delete static_cast<LiveMctsPool*>(ptr);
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
    const bool use_tt = (scfg.use_tt != 0);
    const bool use_loop_ff = (scfg.use_loop_ff != 0);

    // 1. Evaluate root once (strictly public, zero privileged leak; skip unused v_mile/v_combat heads)
    uint8_t root_cm[OBS_MAX_CANDS];
    int32_t root_cea[OBS_MAX_CANDS];
    int16_t root_csem[OBS_MAX_CANDS];
    float   root_lg[OBS_MAX_CANDS];
    float   root_vw = 0.5f, root_vc = 0.5f;
    eval_single_run_state(
        net_h, *r, root_cm, root_cea, root_csem, root_lg,
        &root_vw, nullptr, out_root_v_combat ? &root_vc : nullptr);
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
        if (out_visits_112 && root_first_act >= 0 && root_first_act < 112) out_visits_112[root_first_act] = 1.0f;
        if (out_q_112 && root_first_act >= 0 && root_first_act < 112) out_q_112[root_first_act] = root_vw;
        if (out_sims_run) *out_sims_run = 1;
        return root_first_act;
    }

    // 2. Exact L4_vwin_noleth `sel_tiered` confidence gate when enable_early_stop != 0:
    //    - Normal (rk==0): search iff top1_prob < 0.80
    //    - Elite  (rk==1): search iff top1_prob < 0.90
    //    - Boss   (rk==2): search iff top1_prob < 0.995
    //    (Pass enable_early_stop == 0 to force unconditional search for diagnostics/benchmarks.)
    if (enable_early_stop != 0) {
        float sum_e = 0.0f;
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (root_cm[c]) sum_e += std::exp(root_lg[c] - root_max_l);
        }
        const float top1_prob = (sum_e > 1e-12f) ? (1.0f / sum_e) : 0.0f;
        const uint8_t rk = sts2::search::room_kind_of(*r);
        const float p_lim = (rk == 2) ? 0.995f : ((rk == 1) ? 0.90f : 0.80f);
        if (top1_prob >= p_lim) {
            if (out_visits_112 && root_greedy_act >= 0 && root_greedy_act < 112) out_visits_112[root_greedy_act] = 1.0f;
            if (out_q_112 && root_greedy_act >= 0 && root_greedy_act < 112) out_q_112[root_greedy_act] = root_vw;
            if (out_sims_run) *out_sims_run = 1;
            return root_greedy_act;
        }
    }

    // 3. Multi-World Strict No-S/L PIMC-DAG-MCTS with Lockstep Cross-World B=n_worlds Batching!
    // Exact mathematical parity with per-world search: all W trees are mutually independent,
    // so stepping them in lockstep and evaluating all W leaves in ONE forward_batch(B=n_eval, use_mt=true)
    // streams the 168 MB INT8 weights from DRAM ONCE per sim instead of W times (~2-4x faster!).
    const int max_nodes = std::max<int>(4, n_sims + 8);
    const bool map_dag_v32 = net_h->net.cfg.use_map_dag_v32();
    for (int w = 0; w < n_worlds; ++w) {
        sts2::search::WorldTreeV3& tr = mp->trees[w];
        tr.ensure_capacity(max_nodes);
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
            sts2::search::expand_node_edges_v3(tr, 0, root_lg, root_vw, root_cm, root_cea, scfg);
        }
    }

    int32_t w_sims[16] = {};
    int32_t eval_world[16] = {};
    int32_t eval_node[16] = {};

    for (int sim = 0; sim < n_sims; ++sim) {
        int32_t n_eval = 0;

        for (int w = 0; w < n_worlds; ++w) {
            sts2::search::WorldTreeV3& tr = mp->trees[w];
            if (tr.nodes.empty()) continue;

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
                    const StepResult sres = run_step_ext(child.state, env_act);

                    // Exact step reward (zero double-counting: when child.state.done, terminal_val = 0.0f!)
                    tr.edges[best_e].step_reward = sres.rew_win;

                    if (child.state.done) {
                        child.terminal = 1;
                        child.terminal_val = 0.0f;
                        child.terminal_hp = child.state.won ? sts2::search::state_hp_frac(child.state) : 0.0f;
                    } else if (sres.combat_ended || child.state.phase != PHASE_COMBAT) {
                        // Won combat (moved to rewards/map or Boss 1 -> Boss 2): evaluate V_win(s_post_combat) ONCE, then cache terminal!
                        child.combat_end_leaf = 1;
                    } else {
                        // 1) Within-World Productive Infinite-Loop Fast-Forward Detector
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

                        // 2) Within-World Zobrist DAG Transposition Table Lookup & Merge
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
                const size_t b = static_cast<size_t>(n_eval);
                eval_world[n_eval] = w;
                eval_node[n_eval] = cur;
                encode_obs(
                    tr.nodes[cur].state,
                    mp->b_globals.data()     + b * OBS_GLOBAL_F,
                    mp->b_relics.data()      + b * OBS_RELIC_BITS,
                    mp->b_act_types.data()   + b * OBS_MAX_ACTIVE,
                    mp->b_act_eids.data()    + b * OBS_MAX_ACTIVE,
                    mp->b_act_feats.data()   + b * OBS_MAX_ACTIVE * OBS_TOKEN_F,
                    mp->b_deck_eids.data()   + b * OBS_MAX_DECK_BAG,
                    mp->b_deck_counts.data() + b * OBS_MAX_DECK_BAG * 3,
                    mp->b_deck_meta.data()   + b * OBS_MAX_DECK_BAG * 2,
                    mp->b_relic_eids.data()  + b * OBS_MAX_RELIC_BAG,
                    mp->b_p_pwr_ids.data()   + b * OBS_MAX_POWERS,
                    mp->b_p_pwr_amts.data()  + b * OBS_MAX_POWERS,
                    mp->b_e_pwr_tok.data()   + b * OBS_MAX_ENEMIES,
                    mp->b_e_pwr_ids.data()   + b * OBS_MAX_ENEMIES * OBS_MAX_POWERS,
                    mp->b_e_pwr_amts.data()  + b * OBS_MAX_ENEMIES * OBS_MAX_POWERS,
                    mp->b_cm.data()          + b * OBS_MAX_CANDS,
                    mp->b_cand_src.data()    + b * OBS_MAX_CANDS,
                    mp->b_cand_dst.data()    + b * OBS_MAX_CANDS,
                    mp->b_csem.data()        + b * OBS_MAX_CANDS,
                    mp->b_cand_feats.data()  + b * OBS_MAX_CANDS * OBS_CAND_F,
                    mp->b_cea.data()         + b * OBS_MAX_CANDS,
                    mp->b_is_macro.data()    + b,
                    nullptr, nullptr, nullptr, nullptr,
                    map_dag_v32);
                n_eval++;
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
        }

        if (n_eval > 0) {
            net_h->net.forward_batch(
                n_eval,
                mp->b_globals.data(), mp->b_relics.data(),
                mp->b_act_types.data(), mp->b_act_eids.data(), mp->b_act_feats.data(),
                mp->b_deck_eids.data(), mp->b_deck_counts.data(), mp->b_deck_meta.data(),
                mp->b_relic_eids.data(),
                mp->b_p_pwr_ids.data(), mp->b_p_pwr_amts.data(),
                mp->b_e_pwr_tok.data(), mp->b_e_pwr_ids.data(), mp->b_e_pwr_amts.data(),
                mp->b_cm.data(), mp->b_cand_src.data(), mp->b_cand_dst.data(),
                mp->b_csem.data(), mp->b_cand_feats.data(),
                mp->b_is_macro.data(),
                mp->b_lg.data(), mp->b_vw.data(), nullptr, nullptr,
                mp->batch_scratch, /*use_mt=*/true);

            for (int32_t b = 0; b < n_eval; ++b) {
                const int w = eval_world[b];
                const int32_t cur = eval_node[b];
                sts2::search::WorldTreeV3& tr = mp->trees[w];
                const size_t off = static_cast<size_t>(b) * OBS_MAX_CANDS;
                sts2::search::expand_node_edges_v3(
                    tr, cur,
                    mp->b_lg.data() + off,
                    mp->b_vw[static_cast<size_t>(b)],
                    mp->b_cm.data() + off,
                    mp->b_cea.data() + off,
                    scfg);
                w_sims[w]++;
            }
        }
    }

    // 4. Within-World Baseline-Centered Aggregation + exact `select_mode == 2` (matches search_c_api.cpp!)
    float visits[OBS_MAX_CANDS] = {};
    float adv_sum[OBS_MAX_CANDS] = {};
    int32_t world_hits[OBS_MAX_CANDS] = {};
    float v_root_sum = 0.0f;
    int root_cnt = 0;
    float v_all_sum = 0.0f;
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
        float edge_q[OBS_MAX_CANDS] = {};
        for (int k = 0; k < root.num_edges; ++k) {
            const sts2::search::SearchEdgeV3& ed = tr.edges[root.edge_offset + k];
            if (ed.visits > 0) {
                float qk = 0.0f;
                if (use_tt && ed.child >= 0 && tr.nodes[ed.child].visits > 0) {
                    const float g = ed.is_end_turn ? scfg.gamma_turn : 1.0f;
                    qk = ed.step_reward +
                        g * (tr.nodes[ed.child].value_sum / static_cast<float>(tr.nodes[ed.child].visits));
                } else {
                    qk = ed.value_sum / static_cast<float>(ed.visits);
                }
                edge_q[k] = qk;
                w_vis += static_cast<float>(ed.visits);
                w_q_sum += static_cast<float>(ed.visits) * qk;
            }
        }
        if (w_vis > 0.0f) {
            const float v_w = w_q_sum / w_vis;
            v_all_sum += v_w;
            active_worlds++;
            for (int k = 0; k < root.num_edges; ++k) {
                const sts2::search::SearchEdgeV3& ed = tr.edges[root.edge_offset + k];
                const int c = static_cast<int>(ed.cand_idx);
                if (c < OBS_MAX_CANDS && ed.visits > 0) {
                    const float ev = static_cast<float>(ed.visits);
                    visits[c] += ev;
                    adv_sum[c] += ev * (edge_q[k] - v_w);
                    world_hits[c] += 1;
                }
            }
        }
    }

    const float v_all = (active_worlds > 0)
        ? (v_all_sum / static_cast<float>(active_worlds))
        : ((root_cnt > 0) ? (v_root_sum / static_cast<float>(root_cnt)) : root_vw);

    float q_centered[OBS_MAX_CANDS] = {};
    float total_vis = 0.0f;
    for (int c = 0; c < OBS_MAX_CANDS; ++c) {
        total_vis += visits[c];
        if (visits[c] > 0.0f) {
            q_centered[c] = v_all + (adv_sum[c] / visits[c]);
        }
    }

    int best_c = root_greedy_cand;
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
        // select_mode == 2: hybrid visit-argmax + Q consensus override (select_param = 0.005)
        const float min_vis = std::max<float>(
            static_cast<float>(std::max<int32_t>(2, active_worlds / 2)),
            0.15f * total_vis);
        const float margin = (scfg.select_param > 0.0f) ? scfg.select_param : 0.005f;
        int alt_c = -1;
        float alt_q = -1e30f;
        float alt_v = -1.0f;
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (visits[c] >= min_vis && world_hits[c] >= min_wh) {
                const float qc = q_centered[c];
                if (qc > alt_q + 1e-6f || (std::fabs(qc - alt_q) <= 1e-6f && visits[c] > alt_v)) {
                    alt_q = qc;
                    alt_v = visits[c];
                    alt_c = c;
                }
            }
        }
        if (alt_c >= 0 && alt_q > bq + margin) {
            best_c = alt_c;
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

    if (out_sims_run) *out_sims_run = total_sims;
    return (best_c >= 0 && best_c < OBS_MAX_CANDS && root_cm[best_c]) ? root_cea[best_c] : root_greedy_act;
}

STS2_API int32_t e2e_v2_lockstep_combat_step(RunState*, int32_t, int32_t*, int32_t*, int32_t*, int32_t*, int32_t*, int32_t*, int32_t*, int32_t*, int32_t*, int32_t*, int32_t*) { return 0; }
STS2_API void e2e_v2_sim_rollout_combat(const RunState*, NativeCombatNetHandle*, int32_t, uint64_t, float*, float*, float*, float*, float*) {}
STS2_API int32_t e2e_v2_sim_replay_combat_exact(const RunState*, NativeCombatNetHandle*, uint64_t, int32_t*, int32_t*) { return 0; }

} // extern "C"
