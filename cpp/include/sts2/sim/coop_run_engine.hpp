#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include "sts2/sim/run_engine.hpp"

namespace sts2 {

// Exact C(2 + 6 - 1, 6 - 1) = C(7, 5) = 21 unordered character multisets (6 mirrors + 15 cross-class pairs)
static constexpr uint8_t kCoop21CharPairs[21][2] = {
    {0, 0}, {0, 1}, {0, 2}, {0, 3}, {0, 4}, {0, 5},
    {1, 1}, {1, 2}, {1, 3}, {1, 4}, {1, 5},
    {2, 2}, {2, 3}, {2, 4}, {2, 5},
    {3, 3}, {3, 4}, {3, 5},
    {4, 4}, {4, 5},
    {5, 5},
};
static constexpr int kNumCoopCharPairs = 21;

inline constexpr bool is_shared_event_id_2p(uint8_t eid) noexcept {
    return eid == 2  || // DenseVegetation
           eid == 3  || // JungleMazeAdventure
           eid == 5  || // MorphicGrove
           eid == 21 || // WuppyInTrouble
           eid == 52 || // PunchOff
           eid == 55 || // BattlewornDummy
           eid == 58 || // TheLanternKey
           eid == 59;   // WarHistorianRepy
}

// ============================================================================
// POD 2-Player Co-op RunState (~32 KB, trivially copyable for MCTS Clone!)
//   - p[0] & p[1] own independent decks, relics, gold, potions, shops, rewards,
//     non-shared events & ancients; p[0].combat holds the shared 2P CombatState.
//   - Combat, Map, Rest Site (w/ Mend), Treasure (2 relics), & 8 Shared Events
//     are joint decisions; CardReward/Shop/Potion/Relic/Non-Shared Event/Ancient
//     resolve sequentially P0 -> P1 while BOTH players remain visible in obs.
// ============================================================================
struct CoopRunState {
    CoopRunState() noexcept {}
    RunState p[2];
    uint8_t  coop_phase = PHASE_ANCIENT;
    uint8_t  macro_actor = 0;         // 0 or 1 for sequential independent macro phases
    uint8_t  seq_done_mask = 0;       // bit0=P0 finished current room, bit1=P1 finished
    uint8_t  rest_done_mask = 0;      // bit0=P0 finished joint Rest Site, bit1=P1 finished
    uint8_t  treasure_done_mask = 0;  // bit0=P0 picked/skipped Treasure relic, bit1=P1 picked/skipped
    uint8_t  treasure_taken_mask = 0; // bit0=treasure_relics[0] taken, bit1=treasure_relics[1] taken
    uint8_t  rest_return_active = 0;  // 1 if PHASE_DECK_SELECT returns to joint PHASE_REST_SITE
    uint8_t  is_shared_event = 0;     // 1 if currently in one of the 8 Shared Events
    uint8_t  cur_shared_ev_id = 0;
    uint8_t  pending_next_act = 0;    // 1 if advancing to act+1 after both players finish Boss rewards
    uint8_t  pending_boss2 = 0;       // 1 if A10 Act 3 DoubleBoss 2nd boss starts next
    uint8_t  done = 0;
    uint8_t  won = 0;
    uint8_t  last_step_was_macro = 1;
    uint8_t  ascension = 10;
    uint8_t  last_combat_ended = 0;   // 1 if the most recent coop_run_step settled a combat (incl. Act 3 Boss 1 -> Boss 2!)
    uint8_t  last_combat_won = 0;
    uint8_t  last_combat_room_type = 0;
    uint8_t  last_combat_extra_boss_won = 0; // 1 if Boss 1 won AND Boss 2 also auto-terminated on Turn 1 in the same step
    uint8_t  last_ooc_potion_discarded = 0;  // 1 if an OOC potion was discarded on this step (-0.1f V_mile penalty)
    uint8_t  prev_room_type = MPT_ANCIENT; // Tracks previous room type for no-consecutive-shop rule on ? nodes
    int16_t  last_combat_end_hp[2] = {};
    int16_t  last_combat_end_max_hp[2] = {1, 1};
    uint16_t treasure_relics[2] = {0xFFFF, 0xFFFF};
    uint32_t total_steps = 0;
    uint16_t macro_steps = 0;
    uint16_t combat_steps = 0;
};
static_assert(std::is_trivially_copyable_v<CoopRunState>, "CoopRunState MUST be trivially copyable POD!");

inline void coop_settle_combat(CoopRunState& cr) noexcept;

// Keep shared relic grab-bag depletion (shared + mirror-pair class bags) & GoldenCompass map synchronized across both players
inline void coop_sync_seen_relics(CoopRunState& cr) noexcept {
    constexpr int nbytes = (kNumRelicCatalog + 7) / 8;
    for (int i = 0; i < nbytes; ++i) {
        uint8_t merged = static_cast<uint8_t>(cr.p[0].seen_catalog_bits[i] | cr.p[1].seen_catalog_bits[i]);
        cr.p[0].seen_catalog_bits[i] = merged;
        cr.p[1].seen_catalog_bits[i] = merged;
    }
    if (cr.p[0].character == cr.p[1].character) {
        auto sync16 = [](uint16_t& a, uint16_t& b) { uint16_t m = static_cast<uint16_t>(a | b); a = m; b = m; };
        sync16(cr.p[0].seen_silent_catalog_bits, cr.p[1].seen_silent_catalog_bits);
        sync16(cr.p[0].seen_fool_catalog_bits, cr.p[1].seen_fool_catalog_bits);
        sync16(cr.p[0].seen_necro_catalog_bits, cr.p[1].seen_necro_catalog_bits);
        sync16(cr.p[0].seen_regent_catalog_bits, cr.p[1].seen_regent_catalog_bits);
        sync16(cr.p[0].seen_defect_catalog_bits, cr.p[1].seen_defect_catalog_bits);
    }
    // P0-4 FIX: if either player just activated GoldenCompass on current act, sync regenerated map & golden_compass_act to BOTH!
    if (cr.p[0].golden_compass_act == cr.p[0].act && cr.p[1].golden_compass_act != cr.p[1].act) {
        cr.p[1].golden_compass_act = cr.p[0].golden_compass_act;
        cr.p[1].map = cr.p[0].map;
    } else if (cr.p[1].golden_compass_act == cr.p[1].act && cr.p[0].golden_compass_act != cr.p[0].act) {
        cr.p[0].golden_compass_act = cr.p[1].golden_compass_act;
        cr.p[0].map = cr.p[1].map;
    }
}

// Populate a single PlayerState inside a 2P CombatState from RunState r (exact parity w/ start_run_combat!)
inline void coop_populate_player_from_run(RunState& r, CombatState& s, PlayerState& p, uint8_t room_kind) noexcept {
    p = PlayerState{};
    p.character = r.character;
    p.max_hp = static_cast<int16_t>(std::max<int16_t>(1, r.max_hp));
    p.hp = static_cast<int16_t>(std::clamp<int16_t>(r.hp, 0, p.max_hp));
    p.is_downed = (p.hp <= 0) ? 1 : 0;
    p.ready_to_end_turn = p.is_downed;
    p.max_energy = static_cast<int8_t>(std::clamp<int8_t>(r.base_max_energy, 1, 10));
    p.relic_mask = r.combat_relic_lo;
    p.relic_mask2 = r.combat_relic_hi;

    uint16_t init_rf = 0;
    if (room_kind == 1) init_rf |= RRF_IS_ELITE_ROOM;
    if (room_kind == 2) init_rf |= RRF_IS_BOSS_ROOM;
    // P1-9 FIX: OOC-dead (r.hp <= 0) players never consume TeaSet / FakeTeaSet!
    if (r.hp > 0 && r.tea_set_ready) { init_rf |= RRF_TEA_SET_RDY; r.tea_set_ready = 0; }
    if (r.has_lizard_tail_used) init_rf |= RRF_LIZARD_TAIL_USD;
    const uint8_t seal_charges = static_cast<uint8_t>(std::min<int32_t>(255, std::max<int32_t>(0, r.gold) / 3));
    if (seal_charges > 0) init_rf |= RRF_SEAL_HAS_GOLD;
    if ((r.combat_relic_hi & RF2_PUMPKIN_CANDLE) && r.pumpkin_candle_left > 0) init_rf |= RRF_PUMPKIN_LIT;
    if (r.combat_relic_hi & RF2_BREAD) init_rf |= RRF_BREAD_ACTIVE;
    p.relic_flags = init_rf;

    p.potion_slots = r.potion_slots;
    p.potions_held_count = r.potions_held;
    for (int i = 0; i < MAX_POTIONS; ++i) p.potions[i] = r.potions[i];

    if (r.has_burning_blood && !(r.combat_relic_lo & RF_BLACK_BLOOD)) {
        p.relics[0] = RelicId::BURNING_BLOOD;
        p.relic_count = 1;
    } else {
        p.relics[0] = RelicId::NONE;
        p.relic_count = 0;
    }

    p.silent_relic_mask = r.silent_relic_mask;
    p.fool_relic_mask = r.fool_relic_mask;
    p.necro_relic_mask = r.necro_relic_mask;
    p.regent_relic_mask = r.regent_relic_mask;
    p.defect_relic_mask = r.defect_relic_mask;
    p.galactic_dust_ctr = r.galactic_dust_ctr;
    p.wuppy_hp = r.wuppy_hp;
    p.wuppy_max_hp = r.wuppy_max_hp;
    p.joss_paper_ctr = r.joss_paper_ctr;
    p.happy_flower_ctr = r.happy_flower_ctr;
    p.fake_happy_flower_ctr = r.fake_happy_flower_ctr;
    if (r.hp > 0) {
        p.fake_tea_set_ready = r.fake_tea_set_ready;
        r.fake_tea_set_ready = 0;
    } else {
        p.fake_tea_set_ready = 0;
    }
    p.nunchaku_ctr = r.nunchaku_ctr;
    p.pen_nib_ctr = r.pen_nib_ctr;
    p.tuning_fork_ctr = r.tuning_fork_ctr;
    p.pendulum_ctr = r.pendulum_ctr;
    p.pollinous_core_ctr = r.pollinous_core_ctr;
    p.iron_club_ctr = r.iron_club_ctr;
    p.seal_gold_charges = seal_charges;
    p.coop_start_hp = p.hp;
    p.coop_hp_lost_raw = 0;
    p.coop_gold = r.gold;
    p.coop_stolen_deck_slot = 0xFF;
    p.coop_stolen_card_escaped = 0;
    p.coop_stolen_gold_lost = 0;
    p.coop_seal_gold_spent = 0;
    p.coop_debt_gold_lost = 0;
    p.coop_hand_of_greed_gold = 0;

    if ((r.combat_relic_hi & RF2_GIRYA) && r.girya_lifts > 0) {
        p.powers.add(PowerId::STRENGTH_POWER, static_cast<int16_t>(r.girya_lifts));
    }

    // Event combat relics
    uint16_t erf = 0;
    if (run_has_catalog_relic(r, kCatIdx_OBSIDIAN_VICE))        erf |= ERF_OBSIDIAN_VICE;
    if (run_has_catalog_relic(r, kCatIdx_THUMBSCREW))           erf |= ERF_THUMBSCREW;
    if (run_has_catalog_relic(r, kCatIdx_TORMENTOUS_COLLAR))    erf |= ERF_TORMENTOUS_COLLAR;
    if (run_has_catalog_relic(r, kCatIdx_DAUGHTER_OF_THE_WIND)) erf |= ERF_DAUGHTER_OF_THE_WIND;
    if (run_has_catalog_relic(r, kCatIdx_MR_STRUGGLES))         erf |= ERF_MR_STRUGGLES;
    if (run_has_catalog_relic(r, kCatIdx_LOST_WISP))            erf |= ERF_LOST_WISP;
    if (run_has_catalog_relic(r, kCatIdx_FORGOTTEN_SOUL))       erf |= ERF_FORGOTTEN_SOUL;
    if (run_has_catalog_relic(r, kCatIdx_MIGHTY_WINGS))         erf |= ERF_MIGHTY_WINGS;
    if (r.bone_tea_left > 0)                                    erf |= ERF_BONE_TEA_ACTIVE;
    if (r.ember_tea_left > 0)                                   erf |= ERF_EMBER_TEA_ACTIVE;
    if (r.tea_discourtesy_left > 0)                             erf |= ERF_TEA_DISCOURTESY;
    p.event_relic_mask = erf;

    // Master deck -> draw pile
    const int lim = std::min<int>(static_cast<int>(r.deck_count), MAX_PILE);
    for (int i = 0; i < lim; ++i) {
        const MasterCard& mc = r.deck[i];
        CardInstance ci{};
        ci.id = mc.id;
        ci.sort_key = s.next_sort_key++;
        ci.cost_override = -1;
        ci.deck_slot = static_cast<uint8_t>(i < 255 ? i : 255);
        const CardMeta m = get_card_meta(mc.id);
        const bool upg = (mc.upgraded != 0);
        if ((m.meta_flags & CMF_EXHAUST) && !(upg && (m.meta_flags & CMF_UPG_NO_EXHAUST))) ci.flags |= CF_EXHAUST;
        if ((m.meta_flags & CMF_ETHEREAL) && !(upg && (m.meta_flags & CMF_UPG_NO_ETHEREAL))) ci.flags |= CF_ETHEREAL;
        if (m.meta_flags & CMF_INNATE) ci.flags |= CF_INNATE;
        if (m.meta_flags & CMF_RETAIN) ci.flags |= CF_RETAIN;
        if (upg) {
            ci.flags |= CF_UPGRADED;
            if (m.meta_flags & CMF_UPG_INNATE) ci.flags |= CF_INNATE;
            if (m.meta_flags & CMF_UPG_RETAIN) ci.flags |= CF_RETAIN;
        }
        if (mc.enchant_id != 0) {
            uint16_t packed = static_cast<uint16_t>((static_cast<uint16_t>(mc.enchant_id & 0x1Fu) << 8) | mc.enchant_amt);
            unpack_card_enchant(ci, packed);
        }
        ci.misc = mc.misc;
        if (is_shoot_card(mc.id) && p.arrow_slots_total == 0) {
            p.arrow_slots_total = 1;
            p.arrow_slots_avail = 1;
        }
        p.draw.push_back(ci);
    }
    if (p.character == CHAR_FOOL && p.arrow_slots_total == 0) {
        p.arrow_slots_total = 1;
        p.arrow_slots_avail = 1;
    }
    if (p.character == CHAR_DEFECT && p.orb_slot_count == 0) {
        p.orb_slot_count = 3;
    }
    s.shuffle_rng.unstable_shuffle(p.draw.cards, p.draw.count);
    std::stable_partition(p.draw.cards, p.draw.cards + p.draw.count,
                          [](const CardInstance& c) { return (c.flags & CF_INNATE) != 0; });
}

inline void coop_start_combat(
    CoopRunState& cr,
    int enc_idx,
    uint8_t room_kind /*0=Monster,1=Elite,2=Boss*/,
    uint8_t event_combat_mode = 0) noexcept
{
    for (int k = 0; k < 2; ++k) {
        // P1-9 FIX: OOC-dead (hp <= 0) players never burn BathRobes or trigger DelicateFrond!
        if (cr.p[k].hp <= 0) continue;
        if (room_kind == 2 && !cr.p[k].bath_robes_used && run_has_catalog_relic(cr.p[k], kCatIdx_BATH_ROBES)) {
            cr.p[k].bath_robes_used = 1;
            run_heal(cr.p[k], std::max<int32_t>(0, static_cast<int32_t>(cr.p[k].max_hp) - static_cast<int32_t>(cr.p[k].hp)));
        }
        // P1-2 FIX: DelicateFrond fills empty potion slots at start of combat for BOTH alive players!
        if ((cr.p[k].macro_relic_mask & MRF_DELICATE_FROND) && !(cr.p[k].combat_relic_hi & RF2_SOZU)) {
            for (int ps = 0; ps < cr.p[k].potion_slots && ps < MAX_POTIONS; ++ps) {
                if (cr.p[k].potions[ps] == PotionId::NONE) {
                    cr.p[k].potions[ps] = roll_ooc_potion_rng(cr.p[k].reward_rng, cr.p[k].character);
                }
            }
            run_recount_potions(cr.p[k]);
        }
    }

    CombatState& s = cr.p[0].combat;
    s = CombatState{};
    s.num_players = 2;
    s.actor_slot = 0;
    s.ascension = std::min<uint8_t>(10, cr.ascension);
    s.next_sort_key = 100;
    s.potions_enabled = 1;
    s.floor_num = cr.p[0].floor;
    s.event_combat_mode = event_combat_mode;

    uint64_t cseed = cr.p[0].combat_seed_rng.next_ulong();
    s.shuffle_rng.seed(cseed);
    s.combat_rng.seed(cseed ^ 0xA0761D6478BD642FULL);
    s.monster_ai_rng.seed(cseed ^ 0xE7037ED1A0B428DBULL);
    s.target_rng.seed(cseed ^ 0x8EBC6AF09C88C6E3ULL);
    s.card_select_rng.seed(cseed ^ 0x589965CC75374CC3ULL);

    enc_idx = std::clamp(enc_idx, 0, kNumExactEncounters - 1);
    const ExactEncounterDef& ee = kExactEncounters[enc_idx];
    s.use_extracted_enc = 1;
    s.extracted_enc_idx = static_cast<uint8_t>(enc_idx);
    s.act_num = cr.p[0].act;
    s.encounter_type = static_cast<uint8_t>(std::max<int>(0, static_cast<int>(cr.p[0].act) - 1));
    (void)ee;

    // Populate BOTH players BEFORE spawning enemies so RRF_IS_BOSS_ROOM & RF2_PHILOSOPHERS_STONE are visible!
    coop_populate_player_from_run(cr.p[0], s, s.player, room_kind);
    coop_populate_player_from_run(cr.p[1], s, s.ally, room_kind);
    sync_combat_actor_scalars_in(s);

    // FurCoat check on either player (P1-2 FIX: gate on MRF_FUR_COAT ownership + fur_coat_left > 0 & decrement!)
    s.fur_coat_active = 0;
    for (int k = 0; k < 2; ++k) {
        if (event_combat_mode == 0 && (room_kind == 0 || room_kind == 1) &&
            (cr.p[k].macro_relic_mask & MRF_FUR_COAT) && cr.p[k].fur_coat_left > 0 &&
            cr.p[k].fur_coat_act == cr.p[k].act && cr.p[k].map.cur_row >= 0 && cr.p[k].map.cur_row < MAX_MAP_ROWS &&
            cr.p[k].map.cur_col >= 0 && cr.p[k].map.cur_col < 7 &&
            (cr.p[k].fur_coat_marked[cr.p[k].map.cur_row] & (1u << cr.p[k].map.cur_col))) {
            s.fur_coat_active = 1;
            cr.p[k].fur_coat_left--;
        }
    }

    // Spawn enemies with exact 2P HP & power scaling!
    if (event_combat_mode == 1) {
        s.num_enemies = 0;
        for (uint8_t k = 0; k < 4; ++k) spawn_exact_enemy(s, MonsterId::WRIGGLER, k, -1, -1, false, false, false);
    } else if (event_combat_mode == 2) {
        s.num_enemies = 0;
        for (uint8_t k = 0; k < 2; ++k) {
            int ei = spawn_exact_enemy(s, MonsterId::PUNCH_CONSTRUCT, (k == 0) ? 10 : 1, -1, -1, false, false, false);
            if (ei >= 0) {
                int red = s.combat_rng.next_int(2, 10);
                s.enemies[ei].hp = static_cast<int16_t>(std::max<int>(1, s.enemies[ei].hp - red));
            }
        }
    } else if (event_combat_mode >= 3 && event_combat_mode <= 7) {
        s.num_enemies = 0;
        MonsterId ev_mid = MonsterId::BATTLE_FRIEND_V1;
        if (event_combat_mode == 4) ev_mid = MonsterId::BATTLE_FRIEND_V2;
        else if (event_combat_mode == 5) ev_mid = MonsterId::BATTLE_FRIEND_V3;
        else if (event_combat_mode == 6) ev_mid = MonsterId::FAKE_MERCHANT_MONSTER;
        else if (event_combat_mode == 7) ev_mid = MonsterId::MYSTERIOUS_KNIGHT;
        spawn_exact_enemy(s, ev_mid, 0, -1, -1, false, false, (event_combat_mode == 7));
    } else {
        spawn_exact_encounter(s, enc_idx);
    }

    int16_t tot_ehp = 0;
    for (int i = 0; i < s.num_enemies; ++i) {
        tot_ehp = static_cast<int16_t>(std::min<int32_t>(30000, static_cast<int32_t>(tot_ehp) + s.enemies[i].max_hp));
    }
    s.enemy_total_max_hp = tot_ehp;

    // Apply start-of-combat BeltBuckle & start Round 1 for BOTH players!
    for (uint8_t ps = 0; ps < 2; ++ps) {
        set_active_player(s, ps);
        sync_potions_held_and_belt_buckle(s, true);
    }
    set_active_player(s, 0);
    begin_round_2p(s);

    cr.coop_phase = PHASE_COMBAT;
    cr.p[0].phase = PHASE_COMBAT;
    cr.p[1].phase = PHASE_COMBAT;
    // R2 P0-1 & P1-10 FIX: If Turn-1 auto-play/relics immediately ended combat, settle now,
    // preserving Boss 1 victory flag if Boss 2 auto-terminated inside the same step!
    if (s.done) {
        if (cr.last_combat_ended && cr.last_combat_won && cr.last_combat_room_type == MPT_BOSS) {
            cr.last_combat_extra_boss_won = 1;
        }
        if (!s.won) {
            cr.last_combat_ended = 1;
            cr.last_combat_won = 0;
            cr.last_combat_room_type = cr.p[0].current_room_type;
            cr.last_combat_end_hp[0] = 0;
            cr.last_combat_end_hp[1] = 0;
            cr.last_combat_end_max_hp[0] = std::max<int16_t>(1, cr.p[0].max_hp);
            cr.last_combat_end_max_hp[1] = std::max<int16_t>(1, cr.p[1].max_hp);
        }
        coop_settle_combat(cr);
    }
}

inline void coop_sync_encounter_state(CoopRunState& cr) noexcept {
    cr.p[1].encounter_rng    = cr.p[0].encounter_rng;
    cr.p[1].weak_enc_used    = cr.p[0].weak_enc_used;
    cr.p[1].seen_weak_mask   = cr.p[0].seen_weak_mask;
    cr.p[1].seen_normal_mask = cr.p[0].seen_normal_mask;
    cr.p[1].seen_elite_mask  = cr.p[0].seen_elite_mask;
    cr.p[1].last_monster_enc = cr.p[0].last_monster_enc;
}

inline void coop_enter_act(CoopRunState& cr, uint8_t act) noexcept {
    enter_act(cr.p[0], act);
    // Sync exact shared Act map, biome, act, floor, boss indices, unknown odds, and Ancient identity to p[1]!
    cr.p[1].act = cr.p[0].act;
    cr.p[1].biome = cr.p[0].biome;
    cr.p[1].floor = cr.p[0].floor;
    cr.p[1].map = cr.p[0].map;
    cr.p[1].act_boss_idx[0] = cr.p[0].act_boss_idx[0];
    cr.p[1].act_boss_idx[1] = cr.p[0].act_boss_idx[1];
    cr.p[1].unk_monster_odds = cr.p[0].unk_monster_odds;
    cr.p[1].unk_treasure_odds = cr.p[0].unk_treasure_odds;
    cr.p[1].unk_shop_odds = cr.p[0].unk_shop_odds;
    // Sync shared encounter/map RNG & encounter history so Privileged Critic predictions are strictly P0 <-> P1 invariant!
    coop_sync_encounter_state(cr);
    cr.p[1].map_rng = cr.p[0].map_rng;
    cr.p[1].boss_stage = 0;
    cr.p[1].combats_won_act = 0;
    cr.p[1].current_room_type = MPT_ANCIENT;
    cr.prev_room_type = MPT_ANCIENT;
    // Exact sts2.dll AncientEventModel.<BeforeEventStarted>: match enter_act(p[0], act) bit-for-bit on p[1]!
    if (act > 1) {
        if (cr.p[1].maw_bank_active) run_gain_gold(cr.p[1], 12);
        int32_t missing = cr.p[1].max_hp - cr.p[1].hp;
        if (missing > 0) {
            int32_t heal_amt = (cr.p[1].ascension >= 2)
                ? static_cast<int32_t>(static_cast<double>(missing) * Sts2MacroConstants::kWearyHealFrac)
                : missing;
            run_heal(cr.p[1], heal_amt);
        }
    }
    if (act > cr.p[1].max_act_reached) cr.p[1].max_act_reached = act;
    // P1-7 FIX: force SAME Act 2/3 Ancient as p[0] & sync Ancient flags!
    enter_ancient_room(cr.p[1], cr.p[0].cur_event_id);
    cr.p[1].darv_seen = cr.p[0].darv_seen;
    cr.p[1].act3_ancient_is_tanx = cr.p[0].act3_ancient_is_tanx;
    cr.p[1].act3_ancient_is_nonupeipe = cr.p[0].act3_ancient_is_nonupeipe;
    coop_sync_seen_relics(cr);
    cr.coop_phase = PHASE_ANCIENT;
    cr.macro_actor = 0;
    cr.seq_done_mask = 0;
    cr.pending_next_act = 0;
}

inline void coop_run_init(
    CoopRunState& cr,
    uint64_t seed,
    uint8_t char0,
    uint8_t char1,
    uint8_t ascension = 10) noexcept
{
    cr = CoopRunState{};
    cr.ascension = std::min<uint8_t>(10, ascension);

    run_reset(cr.p[0], seed, cr.ascension, 0.0f, char0, /*allow_cross_class=*/true, /*event_curric_bucket=*/0, /*is_multiplayer=*/true);
    run_reset(cr.p[1], seed ^ 0x9E3779B97F4A7C15ULL, cr.ascension, 0.0f, char1, /*allow_cross_class=*/true, /*event_curric_bucket=*/0, /*is_multiplayer=*/true);

    // Sync shared Act 1 map, biome, boss indices & unknown odds from p[0] -> p[1] (P0-5 & P1-5 FIX!)
    cr.p[1].act = cr.p[0].act;
    cr.p[1].biome = cr.p[0].biome;
    cr.p[1].floor = cr.p[0].floor;
    cr.p[1].map = cr.p[0].map;
    cr.p[1].act_boss_idx[0] = cr.p[0].act_boss_idx[0];
    cr.p[1].act_boss_idx[1] = cr.p[0].act_boss_idx[1];
    cr.p[1].unk_monster_odds = cr.p[0].unk_monster_odds;
    cr.p[1].unk_treasure_odds = cr.p[0].unk_treasure_odds;
    cr.p[1].unk_shop_odds = cr.p[0].unk_shop_odds;
    // Sync shared encounter/map RNG & encounter history so Privileged Critic predictions are strictly P0 <-> P1 invariant!
    coop_sync_encounter_state(cr);
    cr.p[1].map_rng = cr.p[0].map_rng;
    cr.prev_room_type = MPT_ANCIENT;
    coop_sync_seen_relics(cr);

    cr.coop_phase = PHASE_ANCIENT;
    cr.macro_actor = 0;
    cr.seq_done_mask = 0;
    cr.rest_done_mask = 0;
    cr.is_shared_event = 0;
    cr.done = 0;
    cr.won = 0;
    cr.last_step_was_macro = 1;
}

inline bool coop_check_ooc_death(CoopRunState& cr) noexcept {
    if (cr.p[0].hp <= 0 && cr.p[1].hp <= 0) {
        cr.done = 1;
        cr.won = 0;
        cr.coop_phase = PHASE_DONE;
        cr.p[0].done = 1; cr.p[0].won = 0; cr.p[0].phase = PHASE_DONE;
        cr.p[1].done = 1; cr.p[1].won = 0; cr.p[1].phase = PHASE_DONE;
        return true;
    }
    for (int k = 0; k < 2; ++k) {
        if ((cr.p[k].done && !cr.p[k].won) || cr.p[k].hp <= 0) {
            // Surviving partner keeps the 2P run alive; clear per-player `done` so shared Map/Obs stay valid.
            cr.p[k].done = 0;
            cr.p[k].hp = 0;
            cr.p[k].phase = PHASE_MAP;
        }
    }
    return false;
}

inline void coop_advance_after_seq_actor(CoopRunState& cr) noexcept {
    if (coop_check_ooc_death(cr)) return;
    RunState& cur = cr.p[cr.macro_actor];
    // P0-3 FIX: MiniatureTent returns from Smith/Cook PHASE_DECK_SELECT directly to PHASE_REST_SITE!
    if (cr.rest_return_active && cur.phase == PHASE_REST_SITE) {
        cr.rest_return_active = 0;
        cr.coop_phase = PHASE_REST_SITE;
        return;
    }
    // Check if current macro_actor finished their room (returned to PHASE_MAP or PHASE_DONE)
    if (cur.phase == PHASE_MAP || cur.phase == PHASE_DONE) {
        if (cr.rest_return_active) {
            // Returning from Rest Site Smith/Clone PHASE_DECK_SELECT -> back to joint PHASE_REST_SITE!
            cr.rest_return_active = 0;
            cr.rest_done_mask |= static_cast<uint8_t>(1u << cr.macro_actor);
            if (cr.rest_done_mask == 0x3u) {
                cr.coop_phase = PHASE_MAP;
                cr.p[0].phase = PHASE_MAP;
                cr.p[1].phase = PHASE_MAP;
            } else {
                cr.coop_phase = PHASE_REST_SITE;
            }
            return;
        }
        cr.seq_done_mask |= static_cast<uint8_t>(1u << cr.macro_actor);
        if (cr.seq_done_mask == 0x3u) {
            if (cr.pending_boss2) {
                cr.pending_boss2 = 0;
                cr.p[0].boss_stage = 1;
                cr.p[1].boss_stage = 1;
                cr.p[0].map.cur_row = static_cast<int8_t>(cr.p[0].map.second_boss_row());
                cr.p[1].map.cur_row = cr.p[0].map.cur_row;
                cr.p[0].floor++;
                cr.p[1].floor = cr.p[0].floor;
                for (int k = 0; k < 2; ++k) if (cr.p[k].maw_bank_active) run_gain_gold(cr.p[k], 12);
                int enc2 = pick_act_encounter(cr.p[0], 2);
                coop_start_combat(cr, enc2, 2);
                return;
            }
            if (cr.pending_next_act) {
                uint8_t next_a = static_cast<uint8_t>(cr.p[0].act + 1);
                if (next_a > 3) {
                    cr.done = 1;
                    cr.won = 1;
                    cr.coop_phase = PHASE_DONE;
                    return;
                }
                coop_enter_act(cr, next_a);
                return;
            }
            cr.coop_phase = PHASE_MAP;
            cr.p[0].phase = PHASE_MAP;
            cr.p[1].phase = PHASE_MAP;
        } else {
            cr.macro_actor ^= 1u;
            RunState& nxt = cr.p[cr.macro_actor];
            if (nxt.phase == PHASE_MAP || nxt.phase == PHASE_DONE) {
                cr.seq_done_mask |= static_cast<uint8_t>(1u << cr.macro_actor);
                coop_advance_after_seq_actor(cr);
            } else {
                cr.coop_phase = nxt.phase;
            }
        }
    } else {
        cr.coop_phase = cur.phase;
    }
}

inline void coop_settle_combat(CoopRunState& cr) noexcept {
    CombatState& s = cr.p[0].combat;
    set_active_player(s, 0);
    sync_combat_actor_scalars_out(s);

    if (!s.won) {
        cr.done = 1;
        cr.won = 0;
        cr.coop_phase = PHASE_DONE;
        cr.p[0].done = 1; cr.p[0].won = 0; cr.p[0].phase = PHASE_DONE;
        cr.p[1].done = 1; cr.p[1].won = 0; cr.p[1].phase = PHASE_DONE;
        return;
    }

    const bool is_boss = (cr.p[0].current_room_type == MPT_BOSS);
    const bool is_act3_boss1 = is_boss && (cr.p[0].act >= 3) && cr.p[0].map.has_second_boss && (cr.p[0].boss_stage == 0);
    const bool is_final_win = is_boss && (cr.p[0].act >= 3) && (!cr.p[0].map.has_second_boss || cr.p[0].boss_stage >= 1);

    // Sync slot 1's combat state into p[1].combat so settle_finished_combat works identically on BOTH players!
    set_active_player(s, 1);
    cr.p[1].combat.won = 1;
    cr.p[1].combat.done = 1;
    cr.p[1].combat.fled = s.fled;
    cr.p[1].combat.player = s.player;
    cr.p[1].combat.seal_gold_spent = s.seal_gold_spent;
    cr.p[1].combat.debt_gold_lost = s.debt_gold_lost;
    cr.p[1].combat.hand_of_greed_gold = s.hand_of_greed_gold;
    cr.p[1].combat.stolen_gold_lost = s.stolen_gold_lost;
    cr.p[1].combat.stolen_deck_slot = s.stolen_deck_slot;
    cr.p[1].combat.stolen_card_escaped = s.stolen_card_escaped;
    set_active_player(s, 0);

    // Temporarily mask current_room_type on Boss so settle_finished_combat queues rewards WITHOUT auto-advancing acts independently!
    const uint8_t saved_rt0 = cr.p[0].current_room_type;
    const uint8_t saved_rt1 = cr.p[1].current_room_type;
    if (is_boss) {
        if (is_final_win) {
            sync_combat_to_run_counters(cr.p[0]);
            sync_combat_to_run_counters(cr.p[1]);
            // R2 P0-2 / L3 P1-3 FIX: Record exact post-combat state on Final Boss victory so VecEnv & PPO supervise it!
            cr.last_combat_ended = 1;
            cr.last_combat_won = 1;
            cr.last_combat_room_type = saved_rt0;
            cr.last_combat_end_hp[0] = cr.p[0].hp;
            cr.last_combat_end_hp[1] = cr.p[1].hp;
            cr.last_combat_end_max_hp[0] = std::max<int16_t>(1, cr.p[0].max_hp);
            cr.last_combat_end_max_hp[1] = std::max<int16_t>(1, cr.p[1].max_hp);
            cr.done = 1;
            cr.won = 1;
            cr.coop_phase = PHASE_DONE;
            cr.p[0].done = 1; cr.p[0].won = 1; cr.p[0].phase = PHASE_DONE;
            cr.p[1].done = 1; cr.p[1].won = 1; cr.p[1].phase = PHASE_DONE;
            return;
        }
        // Act 1/2 Boss or Act 3 Boss 1: let settle_finished_combat generate Boss rewards, then advance act/boss2 together!
        cr.pending_boss2 = is_act3_boss1 ? 1 : 0;
        cr.pending_next_act = (!is_act3_boss1 && cr.p[0].act < 3) ? 1 : 0;
        // Keep current_room_type = MPT_BOSS during settle_finished_combat, but prevent auto-enter_act by checking afterwards
    }

    const uint8_t cur_act = cr.p[0].act;
    // P1-1 FIX: run full settle_finished_combat on Act 3 Boss 1 too (ChosenCheese, PaelsTooth, Improvement, Guilty, ToyBox, TheHunt, Grimoire, Royalties!)
    settle_finished_combat(cr.p[0]);
    coop_sync_seen_relics(cr);
    settle_finished_combat(cr.p[1]);
    coop_sync_seen_relics(cr);

    // P0-1 FIX: record exact post-combat HP/win/room_type BEFORE Boss 2 starts so VecEnv never misses Boss 1!
    cr.last_combat_ended = 1;
    cr.last_combat_won = 1;
    cr.last_combat_room_type = saved_rt0;
    cr.last_combat_end_hp[0] = cr.p[0].hp;
    cr.last_combat_end_hp[1] = cr.p[1].hp;
    cr.last_combat_end_max_hp[0] = std::max<int16_t>(1, cr.p[0].max_hp);
    cr.last_combat_end_max_hp[1] = std::max<int16_t>(1, cr.p[1].max_hp);

    // If settle_finished_combat jumped act (defensive) restore cur_act until both players finish Boss rewards
    for (int k = 0; k < 2; ++k) {
        if (is_boss && !is_act3_boss1 && cr.p[k].act > cur_act) {
            cr.p[k].act = cur_act;
            cr.p[k].phase = PHASE_MAP;
        }
        cr.p[k].current_room_type = (k == 0) ? saved_rt0 : saved_rt1;
    }

    cr.seq_done_mask = 0;
    cr.macro_actor = 0;
    if (cr.p[0].phase == PHASE_MAP) {
        cr.seq_done_mask |= 1u;
        cr.macro_actor = 1;
    }
    if (cr.p[1].phase == PHASE_MAP) {
        cr.seq_done_mask |= 2u;
    }
    if (cr.seq_done_mask == 0x3u) {
        coop_advance_after_seq_actor(cr);
    } else {
        cr.coop_phase = cr.p[cr.macro_actor].phase;
    }
}

// Joint Rest Site Mend action (Exact CIL: MendRestSiteOption heals alive target 30% MaxHP + target's RegalPillow & StoneHumidifier, NO DreamCatcher!)
inline bool coop_exec_rest_mend(CoopRunState& cr, uint8_t mender_slot) noexcept {
    RunState& mender = cr.p[mender_slot];
    if (mender.hp <= 0 || (mender.rest_used_mask & 512u)) return false; // P0-3 FIX: reject dead mender or double-Mend under MiniatureTent!
    const uint8_t target_slot = static_cast<uint8_t>(mender_slot ^ 1u);
    RunState& target = cr.p[target_slot];
    if (target.hp <= 0) return false; // R2 P1-3: Never resurrect an OOC-dead (0 HP) partner via Mend!
    int32_t heal_amt = static_cast<int32_t>(std::floor(static_cast<double>(target.max_hp) * Sts2MacroConstants::kRestHealFrac));
    if (target.macro_relic_mask & MRF_REGAL_PILLOW) heal_amt += 15;
    run_heal(target, heal_amt);
    if (target.macro_relic_mask & MRF_STONE_HUMIDIFIER) {
        run_gain_max_hp(target, 5);
    }
    mender.rest_used_mask |= 512u;
    // P0-3 FIX: respect MiniatureTent (stay in PHASE_REST_SITE) and flush any queued rewards otherwise!
    if (mender.macro_relic_mask & MRF_MINIATURE_TENT) {
        return true;
    }
    advance_after_rewards(mender);
    if (mender.phase != PHASE_MAP && mender.phase != PHASE_REST_SITE) {
        cr.macro_actor = mender_slot;
        cr.rest_return_active = 1;
        cr.coop_phase = mender.phase;
        return true;
    }
    cr.rest_done_mask |= static_cast<uint8_t>(1u << mender_slot);
    if (cr.rest_done_mask == 0x3u) {
        cr.rest_return_active = 0;
        cr.coop_phase = PHASE_MAP;
        cr.p[0].phase = PHASE_MAP;
        cr.p[1].phase = PHASE_MAP;
    }
    return true;
}

inline void coop_enter_shared_room(CoopRunState& cr, int col) noexcept {
    // Advance shared map on p[0] and mirror coords onto p[1]
    const int next_row = static_cast<int>(cr.p[0].map.cur_row) + 1;
    cr.p[0].map.cur_row = static_cast<int8_t>(next_row);
    cr.p[0].map.cur_col = static_cast<int8_t>(col);
    cr.p[1].map.cur_row = static_cast<int8_t>(next_row);
    cr.p[1].map.cur_col = static_cast<int8_t>(col);
    cr.p[0].floor++;
    cr.p[1].floor = cr.p[0].floor;
    for (int k = 0; k < 2; ++k) {
        if (cr.p[k].maw_bank_active) run_gain_gold(cr.p[k], 12);
    }

    uint8_t rtype = (next_row >= cr.p[0].map.map_length)
        ? MPT_BOSS
        : cr.p[0].map.point_type[next_row][col];

    if (rtype == MPT_UNKNOWN) {
        // R2 P1-1 FIX: Planisphere (+5 HP on ?) & exact 1P Dowsing progression (misc counts UP 0->1->2->3->4, suppresses MPT_MONSTER at >=3, transforms via run_transform_deck_idx at >=4!)
        bool dowsing_completing = false;
        for (int k = 0; k < 2; ++k) {
            if (cr.p[k].hp > 0 && (cr.p[k].macro_relic_mask & MRF_PLANISPHERE)) run_heal(cr.p[k], 5);
            for (int di = cr.p[k].deck_count - 1; di >= 0; --di) {
                if (cr.p[k].deck[di].id == CardId::DOWSING) {
                    if (cr.p[k].deck[di].misc >= 3) dowsing_completing = true;
                    cr.p[k].deck[di].misc++;
                    if (cr.p[k].deck[di].misc >= 4) {
                        run_transform_deck_idx(cr.p[k], di, CardId::ABUNDANCE, 0);
                    }
                }
            }
        }
        // Resolve ? room type jointly (shared room!)
        const bool golden_compass_active =
            ((cr.p[0].macro_relic_mask & MRF_GOLDEN_COMPASS) && cr.p[0].golden_compass_act == cr.p[0].act) ||
            ((cr.p[1].macro_relic_mask & MRF_GOLDEN_COMPASS) && cr.p[1].golden_compass_act == cr.p[1].act);
        if (golden_compass_active ||
            (cr.p[0].act == 3 && (run_has_card(cr.p[0], CardId::LANTERN_KEY) || run_has_card(cr.p[1], CardId::LANTERN_KEY)))) {
            rtype = MPT_UNKNOWN; // GoldenCompass or WarHistorianRepy forces Event!
        } else {
            // Exact sts2.dll UnknownMapPointOdds: increment ONLY eligible unrolled categories & respect allow_shop & dowsing_completing!
            const bool juzu = ((cr.p[0].macro_relic_mask | cr.p[1].macro_relic_mask) & MRF_JUZU_BRACELET) != 0;
            const bool allow_mon = !juzu && !dowsing_completing;
            const bool allow_shop = (cr.prev_room_type != MPT_SHOP);
            float u = cr.p[0].map_rng.next_float();
            float p_mon = allow_mon ? cr.p[0].unk_monster_odds : 0.0f;
            float p_shop = allow_shop ? cr.p[0].unk_shop_odds : 0.0f;
            float p_treas = cr.p[0].unk_treasure_odds;
            // P2 FIX: Align exact 1P '?' branch order (Monster -> Treasure -> Shop)!
            if (u < p_mon) {
                cr.p[0].unk_monster_odds = Sts2MacroConstants::kUnkMonster;
                if (allow_shop) cr.p[0].unk_shop_odds += Sts2MacroConstants::kUnkShop;
                cr.p[0].unk_treasure_odds += Sts2MacroConstants::kUnkTreasure;
                rtype = MPT_MONSTER;
            } else if (u < p_mon + p_treas) {
                cr.p[0].unk_treasure_odds = Sts2MacroConstants::kUnkTreasure;
                if (allow_mon) cr.p[0].unk_monster_odds += Sts2MacroConstants::kUnkMonster;
                if (allow_shop) cr.p[0].unk_shop_odds += Sts2MacroConstants::kUnkShop;
                rtype = MPT_TREASURE;
            } else if (u < p_mon + p_treas + p_shop) {
                cr.p[0].unk_shop_odds = Sts2MacroConstants::kUnkShop;
                if (allow_mon) cr.p[0].unk_monster_odds += Sts2MacroConstants::kUnkMonster;
                cr.p[0].unk_treasure_odds += Sts2MacroConstants::kUnkTreasure;
                rtype = MPT_SHOP;
            } else {
                if (allow_mon) cr.p[0].unk_monster_odds += Sts2MacroConstants::kUnkMonster;
                if (allow_shop) cr.p[0].unk_shop_odds += Sts2MacroConstants::kUnkShop;
                cr.p[0].unk_treasure_odds += Sts2MacroConstants::kUnkTreasure;
                rtype = MPT_UNKNOWN;
            }
            cr.p[1].unk_monster_odds = cr.p[0].unk_monster_odds;
            cr.p[1].unk_shop_odds = cr.p[0].unk_shop_odds;
            cr.p[1].unk_treasure_odds = cr.p[0].unk_treasure_odds;
            cr.p[1].map_rng = cr.p[0].map_rng;
        }
    }

    cr.prev_room_type = rtype;
    cr.p[0].current_room_type = rtype;
    cr.p[1].current_room_type = rtype;
    cr.is_shared_event = 0;
    cr.seq_done_mask = 0;
    cr.rest_done_mask = 0;
    cr.rest_return_active = 0;

    if (rtype == MPT_MONSTER) {
        int enc = pick_act_encounter(cr.p[0], 0);
        coop_sync_encounter_state(cr);
        coop_start_combat(cr, enc, 0);
    } else if (rtype == MPT_ELITE) {
        int enc = pick_act_encounter(cr.p[0], 1);
        coop_sync_encounter_state(cr);
        coop_start_combat(cr, enc, 1);
    } else if (rtype == MPT_BOSS) {
        int enc = pick_act_encounter(cr.p[0], 2);
        coop_sync_encounter_state(cr);
        coop_start_combat(cr, enc, 2);
    } else if (rtype == MPT_REST_SITE) {
        // R2 P1-3: Only alive players enter Rest Site (prevents EternalFeather/etc. from resurrecting 0-HP OOC-dead player)!
        for (int k = 0; k < 2; ++k) {
            if (cr.p[k].hp > 0) enter_rest_site(cr.p[k]);
            else cr.rest_done_mask |= static_cast<uint8_t>(1u << k);
        }
        cr.coop_phase = PHASE_REST_SITE;
        if (cr.rest_done_mask == 0x3u) {
            cr.coop_phase = PHASE_MAP;
            cr.p[0].phase = PHASE_MAP;
            cr.p[1].phase = PHASE_MAP;
        }
    } else if (rtype == MPT_TREASURE) {
        // Independent Treasure Gold + Act 2 SpoilsMap for BOTH players, plus 2 Relics from shared grab bag!
        for (int k = 0; k < 2; ++k) {
            RunState& pr = cr.p[k];
            pr.combat_was_lava_intact = 0;
            if (pr.hp <= 0) continue;
            if (pr.act == 2 && pr.map.cur_row == pr.map.map_length - 7) {
                for (int i = pr.deck_count - 1; i >= 0; --i) {
                    if (pr.deck[i].id == CardId::SPOILS_MAP) {
                        run_remove_deck_idx(pr, i);
                        run_gain_gold(pr, 600);
                    }
                }
            }
            int32_t raw_gold = pr.reward_rng.next_int(Sts2MacroConstants::kTreasureGoldMin, Sts2MacroConstants::kTreasureGoldMaxExc);
            if (pr.ascension >= 3) raw_gold = static_cast<int32_t>(static_cast<float>(raw_gold) * Sts2MacroConstants::kPovertyMult);
            run_gain_gold(pr, raw_gold);
        }
        coop_sync_seen_relics(cr);
        cr.treasure_relics[0] = roll_relic_from_bag(cr.p[0], cr.p[0].reward_rng, 0, false, true);
        coop_sync_seen_relics(cr);
        cr.treasure_relics[1] = roll_relic_from_bag(cr.p[1], cr.p[1].reward_rng, 0, false, true);
        coop_sync_seen_relics(cr);
        if (cr.treasure_relics[0] == 0xFFFF && cr.treasure_relics[1] == 0xFFFF) {
            cr.coop_phase = PHASE_MAP;
            cr.p[0].phase = PHASE_MAP;
            cr.p[1].phase = PHASE_MAP;
        } else {
            cr.coop_phase = PHASE_TREASURE;
            cr.treasure_done_mask = 0;
            for (int k = 0; k < 2; ++k) if (cr.p[k].hp <= 0) cr.treasure_done_mask |= static_cast<uint8_t>(1u << k);
            cr.treasure_taken_mask = 0;
            cr.p[0].phase = (cr.p[0].hp > 0) ? PHASE_TREASURE : PHASE_MAP;
            cr.p[1].phase = (cr.p[1].hp > 0) ? PHASE_TREASURE : PHASE_MAP;
            cr.p[0].offered_relic_cat = cr.treasure_relics[0];
            cr.p[1].offered_relic_cat = cr.treasure_relics[1];
            if (cr.treasure_done_mask == 0x3u) {
                cr.coop_phase = PHASE_MAP;
                cr.p[0].phase = PHASE_MAP;
                cr.p[1].phase = PHASE_MAP;
            }
        }
    } else if (rtype == MPT_SHOP) {
        // R2 P1-3: Skip OOC-dead (hp <= 0) player in sequential Shop so they never enter/corrupt mid-Shop!
        for (int k = 0; k < 2; ++k) {
            if (cr.p[k].hp > 0) {
                enter_shop_room(cr.p[k]);
                coop_sync_seen_relics(cr);
            } else {
                cr.p[k].phase = PHASE_MAP;
                cr.seq_done_mask |= static_cast<uint8_t>(1u << k);
            }
        }
        if (cr.seq_done_mask == 0x3u) {
            cr.coop_phase = PHASE_MAP;
        } else {
            cr.macro_actor = (cr.seq_done_mask & 1u) ? 1 : 0;
            cr.coop_phase = cr.p[cr.macro_actor].phase;
        }
    } else {
        // Event room: roll 1 shared event ID enforcing alive players' IsAllowed gates BEFORE rolling & BEFORE marking seen_events_mask!
        // R3 P1-2 & P2-3: Never run enter_event_room on an OOC-dead (hp <= 0) player (prevents relic bag depletion & state corruption)!
        uint8_t forced = (cr.p[0].act == 3 && (run_has_card(cr.p[0], CardId::LANTERN_KEY) || run_has_card(cr.p[1], CardId::LANTERN_KEY)))
            ? 59 : 255;
        const bool alive0 = (cr.p[0].hp > 0);
        const bool alive1 = (cr.p[1].hp > 0);
        if (!alive0 && !alive1) {
            cr.coop_phase = PHASE_MAP;
            return;
        }
        const int lead = alive0 ? 0 : 1;
        const int other = lead ^ 1;
        enter_event_room(cr.p[lead], forced, (alive0 && alive1) ? &cr.p[other] : nullptr);
        coop_sync_seen_relics(cr);
        uint8_t chosen_eid = cr.p[lead].cur_event_id;
        if (alive0 && alive1) {
            enter_event_room(cr.p[other], chosen_eid);
            coop_sync_seen_relics(cr);
        } else {
            cr.p[other].phase = PHASE_MAP;
        }
        cr.p[0].seen_events_mask |= cr.p[1].seen_events_mask;
        cr.p[1].seen_events_mask = cr.p[0].seen_events_mask;

        if (is_shared_event_id_2p(chosen_eid)) {
            cr.is_shared_event = 1;
            cr.cur_shared_ev_id = chosen_eid;
            cr.coop_phase = PHASE_EVENT;
            cr.macro_actor = static_cast<uint8_t>(lead);
        } else {
            cr.is_shared_event = 0;
            for (int k = 0; k < 2; ++k) {
                if (cr.p[k].hp <= 0) {
                    cr.p[k].phase = PHASE_MAP;
                    cr.seq_done_mask |= static_cast<uint8_t>(1u << k);
                }
            }
            if (cr.seq_done_mask == 0x3u) {
                cr.coop_phase = PHASE_MAP;
            } else {
                cr.macro_actor = (cr.seq_done_mask & 1u) ? 1 : 0;
                cr.coop_phase = cr.p[cr.macro_actor].phase;
            }
        }
    }
}

inline bool coop_is_valid_ooc_potion_act(const RunState& r, int32_t local_act) noexcept {
    if (r.hp <= 0) return false;
    if (local_act >= ACT_EXT_OOC_DRINK_START && local_act < ACT_EXT_OOC_DRINK_START + MAX_POTIONS) {
        int sl = local_act - ACT_EXT_OOC_DRINK_START;
        if (sl < 0 || sl >= r.potion_slots || sl >= MAX_POTIONS) return false;
        return r.potions[sl] != PotionId::NONE && is_potion_usable_ooc(r.potions[sl], r);
    }
    if (local_act >= ACT_EXT_OOC_DISCARD_START && local_act < ACT_EXT_OOC_DISCARD_START + MAX_POTIONS) {
        int sl = local_act - ACT_EXT_OOC_DISCARD_START;
        if (sl < 0 || sl >= r.potion_slots || sl >= MAX_POTIONS) return false;
        return r.potions[sl] != PotionId::NONE;
    }
    return false;
}

inline bool coop_run_step(CoopRunState& cr, int32_t joint_act) noexcept {
    cr.last_combat_ended = 0;
    cr.last_combat_won = 0;
    cr.last_combat_extra_boss_won = 0;
    cr.last_ooc_potion_discarded = 0;
    if (cr.done) return false;
    if (cr.total_steps >= 25000u) {
        if (cr.coop_phase == PHASE_COMBAT) {
            cr.last_combat_ended = 1;
            cr.last_combat_won = 0;
            cr.last_combat_room_type = cr.p[0].current_room_type;
            cr.last_combat_end_hp[0] = 0;
            cr.last_combat_end_hp[1] = 0;
            cr.last_combat_end_max_hp[0] = std::max<int16_t>(1, cr.p[0].max_hp);
            cr.last_combat_end_max_hp[1] = std::max<int16_t>(1, cr.p[1].max_hp);
        }
        cr.done = 1;
        cr.won = 0;
        cr.coop_phase = PHASE_DONE;
        cr.p[0].done = 1; cr.p[0].won = 0; cr.p[0].phase = PHASE_DONE;
        cr.p[1].done = 1; cr.p[1].won = 0; cr.p[1].phase = PHASE_DONE;
        return true;
    }

    if (cr.coop_phase == PHASE_COMBAT) {
        CombatState& s = cr.p[0].combat;
        // R2 P0-1 defensive guard: never freeze if CombatState is already done!
        if (!s.done) {
            bool ok = step_combat_2p(s, joint_act);
            if (!ok) return false;
        }
        cr.total_steps++;
        cr.last_step_was_macro = 0;
        cr.combat_steps++;
        if (s.done) {
            if (!s.won) {
                cr.last_combat_ended = 1;
                cr.last_combat_won = 0;
                cr.last_combat_room_type = cr.p[0].current_room_type;
                cr.last_combat_end_hp[0] = 0;
                cr.last_combat_end_hp[1] = 0;
                cr.last_combat_end_max_hp[0] = std::max<int16_t>(1, cr.p[0].max_hp);
                cr.last_combat_end_max_hp[1] = std::max<int16_t>(1, cr.p[1].max_hp);
            }
            coop_settle_combat(cr);
        }
        return true;
    }

    if (cr.coop_phase == PHASE_MAP) {
        uint8_t slot = static_cast<uint8_t>((joint_act >= COOP_ACT_PLAYER_STRIDE) ? 1 : 0);
        int32_t local_act = joint_act & (COOP_ACT_PLAYER_STRIDE - 1);
        const bool is_ooc_pot =
            (local_act >= ACT_EXT_OOC_DRINK_START && local_act < ACT_EXT_OOC_DRINK_START + MAX_POTIONS) ||
            (local_act >= ACT_EXT_OOC_DISCARD_START && local_act < ACT_EXT_OOC_DISCARD_START + MAX_POTIONS);
        if (is_ooc_pot) {
            // P1-10 FIX: Validate non-empty usable potion slot before accepting PHASE_MAP OOC potion action!
            if (!coop_is_valid_ooc_potion_act(cr.p[slot], local_act)) return false;
            const bool is_disc = (local_act >= ACT_EXT_OOC_DISCARD_START && local_act < ACT_EXT_OOC_DISCARD_START + MAX_POTIONS);
            cr.total_steps++; cr.last_step_was_macro = 1; cr.macro_steps++;
            run_step_ext(cr.p[slot], local_act);
            if (is_disc) cr.last_ooc_potion_discarded = 1;
            coop_sync_seen_relics(cr);
            if (cr.p[slot].phase != PHASE_MAP) {
                cr.macro_actor = slot;
                cr.seq_done_mask = static_cast<uint8_t>(1u << (slot ^ 1u));
                cr.coop_phase = cr.p[slot].phase;
            }
            return true;
        }
        int col = local_act - E2E_ACT_MAP_START;
        if (col < 0 || col >= 7) return false;
        uint8_t rmask = cr.p[0].map.get_next_col_mask(false);
        if (!(rmask & (1u << col))) return false;
        cr.total_steps++; cr.last_step_was_macro = 1; cr.macro_steps++;
        coop_enter_shared_room(cr, col);
        return true;
    }

    if (cr.coop_phase == PHASE_TREASURE) {
        // Joint P0<->P1 equivariant 2-step Treasure drafting:
        //   joint_act = slot * 512 + (ACT_EXT_TREASURE_2P_BASE + idx) where idx in {0=take R0, 1=take R1, 2=skip}
        uint8_t slot = static_cast<uint8_t>((joint_act >= COOP_ACT_PLAYER_STRIDE) ? 1 : 0);
        int32_t local_act = joint_act & (COOP_ACT_PLAYER_STRIDE - 1);
        int choice = local_act - ACT_EXT_TREASURE_2P_BASE;
        if (cr.treasure_done_mask & (1u << slot)) return false;
        if (choice < 0 || choice > 2) return false;
        if (choice == 0 || choice == 1) {
            if ((cr.treasure_taken_mask & (1u << choice)) || cr.treasure_relics[choice] == 0xFFFF) return false;
            cr.treasure_taken_mask |= static_cast<uint8_t>(1u << choice);
            run_obtain_relic(cr.p[slot], cr.treasure_relics[choice]);
            coop_sync_seen_relics(cr);
        }
        cr.total_steps++; cr.last_step_was_macro = 1; cr.macro_steps++;
        cr.treasure_done_mask |= static_cast<uint8_t>(1u << slot);
        if (cr.treasure_done_mask == 0x3u) {
            // P1-10 FIX: preserve PHASE_DECK_SELECT opened by Astrolabe/EmptyCage/DollysMirror/Bottled*!
            // P2 FIX: Clear offered_relic_cat & treasure_relics cleanly on Treasure exit!
            cr.treasure_relics[0] = 0xFFFF;
            cr.treasure_relics[1] = 0xFFFF;
            for (int k = 0; k < 2; ++k) {
                cr.p[k].offered_relic_cat = 0xFFFF;
                cr.p[k].return_phase = PHASE_MAP;
                if (cr.p[k].phase != PHASE_DECK_SELECT) {
                    cr.p[k].phase = PHASE_MAP;
                    advance_after_rewards(cr.p[k]);
                }
            }
            cr.seq_done_mask = 0;
            cr.macro_actor = 0;
            if (cr.p[0].phase == PHASE_MAP) { cr.seq_done_mask |= 1u; cr.macro_actor = 1; }
            if (cr.p[1].phase == PHASE_MAP) { cr.seq_done_mask |= 2u; }
            if (cr.seq_done_mask == 0x3u) cr.coop_phase = PHASE_MAP;
            else cr.coop_phase = cr.p[cr.macro_actor].phase;
        }
        return true;
    }

    if (cr.coop_phase == PHASE_REST_SITE) {
        uint8_t slot = static_cast<uint8_t>((joint_act >= COOP_ACT_PLAYER_STRIDE) ? 1 : 0);
        int32_t local_act = joint_act & (COOP_ACT_PLAYER_STRIDE - 1);
        if (cr.rest_done_mask & (1u << slot)) return false;
        if (local_act == ACT_EXT_REST_MEND) {
            bool ok = coop_exec_rest_mend(cr, slot);
            if (ok) { cr.total_steps++; cr.last_step_was_macro = 1; cr.macro_steps++; }
            return ok;
        }
        RunState& pr = cr.p[slot];
        const bool is_rest_ooc_pot =
            (local_act >= ACT_EXT_OOC_DRINK_START && local_act < ACT_EXT_OOC_DRINK_START + MAX_POTIONS) ||
            (local_act >= ACT_EXT_OOC_DISCARD_START && local_act < ACT_EXT_OOC_DISCARD_START + MAX_POTIONS);
        if (is_rest_ooc_pot && !coop_is_valid_ooc_potion_act(pr, local_act)) return false;
        const bool is_disc = (local_act >= ACT_EXT_OOC_DISCARD_START && local_act < ACT_EXT_OOC_DISCARD_START + MAX_POTIONS);
        cr.total_steps++; cr.last_step_was_macro = 1; cr.macro_steps++;
        pr.phase = PHASE_REST_SITE;
        run_step_ext(pr, local_act);
        if (is_disc) cr.last_ooc_potion_discarded = 1;
        coop_sync_seen_relics(cr);
        if (pr.phase == PHASE_MAP) {
            cr.rest_return_active = 0;
            cr.rest_done_mask |= static_cast<uint8_t>(1u << slot);
            if (cr.rest_done_mask == 0x3u) {
                cr.coop_phase = PHASE_MAP;
                cr.p[0].phase = PHASE_MAP;
                cr.p[1].phase = PHASE_MAP;
            }
        } else if (pr.phase != PHASE_REST_SITE) {
            // Smith/Clone/Dig/DreamCatcher entered DeckSelect/CardReward/RelicReward -> resolve on slot then return to joint Rest!
            cr.macro_actor = slot;
            cr.rest_return_active = 1;
            cr.coop_phase = pr.phase;
        }
        return true;
    }

    if (cr.coop_phase == PHASE_EVENT && cr.is_shared_event) {
        const int lead = (cr.p[0].hp > 0) ? 0 : 1;
        int32_t local_act = joint_act & (COOP_ACT_PLAYER_STRIDE - 1);
        int opt_idx = local_act - E2E_ACT_OPT_START;
        if (opt_idx < 0 || opt_idx >= cr.p[lead].num_event_opts || !cr.p[lead].event_opts[opt_idx].enabled) return false;
        cr.total_steps++; cr.last_step_was_macro = 1; cr.macro_steps++;
        const EventOptionDef opt0 = cr.p[lead].event_opts[opt_idx];

        // Check if this shared option launches a shared 2P Event Combat!
        if (opt0.effect_kind == EVFX_EVENT_COMBAT) {
            // P0-2, R3 P1-2 & R4 L2 P1-1 FIX:
            // Shared combat-room reward tags apply to BOTH players (incl. OOC-dead partner who revives to 1 HP post-combat!),
            // while pre-combat DenseVegetation rest effects remain gated on cr.p[k].hp > 0!
            for (int k = 0; k < 2; ++k) {
                cr.p[k].pending_event_combat_relic = 0;
                cr.p[k].event_combat_tag = 0;
                if (opt0.param == 2) {
                    cr.p[k].pending_event_combat_relic = 3; // PunchOff Relic+Potion
                } else if (opt0.param >= 3 && opt0.param <= 7) {
                    cr.p[k].event_combat_tag = opt0.param;
                }
                if (cr.p[k].hp <= 0) continue;
                const EventOptionDef& ok_opt = cr.p[k].event_opts[opt_idx];
                if (ok_opt.hp_delta > 0) run_heal(cr.p[k], ok_opt.hp_delta);
                if (ok_opt.param == 1) {
                    if (cr.p[k].macro_relic_mask & MRF_STONE_HUMIDIFIER) run_gain_max_hp(cr.p[k], 5);
                    if (cr.p[k].macro_relic_mask & MRF_DREAM_CATCHER) cr.p[k].pending_event_combat_relic |= 4u;
                    if ((cr.p[k].macro_relic_mask & MRF_TINY_MAILBOX) && !(cr.p[k].combat_relic_hi & RF2_SOZU)) {
                        // R2 P1-5 FIX: Match 1P DenseVegetation TinyMailbox — grant 2 potions into empty belt slots immediately before combat!
                        for (int mp = 0; mp < 2; ++mp) {
                            PotionId np = roll_ooc_potion_rng(cr.p[k].reward_rng, cr.p[k].character);
                            if (!run_add_potion_if_space(cr.p[k], np)) {
                                push_spec_potion(cr.p[k], np);
                            }
                        }
                    }
                }
            }
            cr.is_shared_event = 0;
            int enc = (opt0.param == 1) ? 9 : ((opt0.param == 2) ? 35 : ((opt0.param >= 3 && opt0.param <= 5) ? 70 : 48));
            coop_start_combat(cr, enc, /*room_kind=*/0, /*event_combat_mode=*/opt0.param);
            return true;
        }

        // Non-combat shared event option: apply ONLY to alive players (R3 P1-2 & R4 L2 P1-2: skip OOC-dead hp<=0 players,
        // and strip LANTERN_KEY from any skipped OOC-dead player on WarHistorianRepy so Act 3 '?' cannot infinite-farm!)
        for (int k = 0; k < 2; ++k) {
            if (cr.p[k].hp > 0 && opt_idx < cr.p[k].num_event_opts && cr.p[k].event_opts[opt_idx].enabled) {
                run_step_ext(cr.p[k], local_act);
                coop_sync_seen_relics(cr);
            } else {
                if (cr.cur_shared_ev_id == 59) {
                    for (int di = cr.p[k].deck_count - 1; di >= 0; --di) {
                        if (cr.p[k].deck[di].id == CardId::LANTERN_KEY) {
                            run_remove_deck_idx(cr.p[k], di);
                        }
                    }
                }
                cr.p[k].phase = PHASE_MAP;
            }
        }

        if (coop_check_ooc_death(cr)) return true;

        const bool a0 = (cr.p[0].hp > 0);
        const bool a1 = (cr.p[1].hp > 0);
        const bool stay_shared =
            (a0 && a1 && cr.p[0].phase == PHASE_EVENT && cr.p[1].phase == PHASE_EVENT &&
             cr.p[0].cur_event_id == cr.p[1].cur_event_id && is_shared_event_id_2p(cr.p[0].cur_event_id)) ||
            (a0 && !a1 && cr.p[0].phase == PHASE_EVENT && is_shared_event_id_2p(cr.p[0].cur_event_id)) ||
            (!a0 && a1 && cr.p[1].phase == PHASE_EVENT && is_shared_event_id_2p(cr.p[1].cur_event_id));
        if (stay_shared) {
            cr.is_shared_event = 1;
            cr.coop_phase = PHASE_EVENT;
            cr.macro_actor = a0 ? 0 : 1;
            return true;
        }
        cr.is_shared_event = 0;

        cr.seq_done_mask = 0;
        cr.macro_actor = 0;
        if (cr.p[0].hp <= 0 || cr.p[0].phase == PHASE_MAP) { cr.p[0].phase = PHASE_MAP; cr.seq_done_mask |= 1u; cr.macro_actor = 1; }
        if (cr.p[1].hp <= 0 || cr.p[1].phase == PHASE_MAP) { cr.p[1].phase = PHASE_MAP; cr.seq_done_mask |= 2u; }
        if (cr.seq_done_mask == 0x3u) cr.coop_phase = PHASE_MAP;
        else cr.coop_phase = cr.p[cr.macro_actor].phase;
        return true;
    }

    // Sequential independent macro phases (Ancient, CardReward, Shop, PotionReward, RelicReward, DeckSelect, Non-Shared Event)
    // P1-10 FIX: Strictly validate action owner slot == cr.macro_actor & valid OOC potion slots!
    uint8_t slot = static_cast<uint8_t>((joint_act >= COOP_ACT_PLAYER_STRIDE) ? 1 : 0);
    if (slot != (cr.macro_actor & 1u)) return false;
    int32_t local_act = joint_act & (COOP_ACT_PLAYER_STRIDE - 1);
    RunState& cur = cr.p[cr.macro_actor];
    const bool is_seq_ooc_pot =
        (local_act >= ACT_EXT_OOC_DRINK_START && local_act < ACT_EXT_OOC_DRINK_START + MAX_POTIONS) ||
        (local_act >= ACT_EXT_OOC_DISCARD_START && local_act < ACT_EXT_OOC_DISCARD_START + MAX_POTIONS);
    if (is_seq_ooc_pot && (!phase_allows_ooc_potion(cur.phase) || !coop_is_valid_ooc_potion_act(cur, local_act))) return false;
    const bool is_disc = (local_act >= ACT_EXT_OOC_DISCARD_START && local_act < ACT_EXT_OOC_DISCARD_START + MAX_POTIONS);
    cr.total_steps++; cr.last_step_was_macro = 1; cr.macro_steps++;
    const uint8_t act_before = cur.act;
    run_step_ext(cur, local_act);
    if (is_disc) cr.last_ooc_potion_discarded = 1;
    coop_sync_seen_relics(cr);
    // Prevent single player from jumping to act+1 ahead of partner on Boss rewards
    if (cur.act > act_before) {
        cur.act = act_before;
        cur.phase = PHASE_MAP;
    }
    // If an independent event triggered a solo-event combat (rare), run it as 2P combat!
    if (cur.phase == PHASE_COMBAT) {
        int enc = static_cast<int>(cur.combat.extracted_enc_idx);
        uint8_t evm = cur.combat.event_combat_mode;
        coop_start_combat(cr, enc, 0, evm);
        return true;
    }
    coop_advance_after_seq_actor(cr);
    return true;
}

} // namespace sts2
