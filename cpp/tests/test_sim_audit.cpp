#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <set>
#include <vector>

#include "sts2/obs/obs_encoder.hpp"

// Include v2 and v3 C API internals via helper test wrappers by testing headers directly + C APIs
using namespace sts2;

static int g_passed = 0;
static int g_failed = 0;

static void check(bool cond, const char* name) {
    if (cond) {
        g_passed++;
        std::printf("[PASS] %s\n", name);
    } else {
        g_failed++;
        std::printf("[FAIL] %s\n", name);
    }
}

static uint16_t find_cat_idx(RelicId rid) {
    for (uint16_t i = 0; i < kNumRelicCatalog; ++i) {
        if (kRelicCatalog[i].id == rid) return i;
    }
    return 0xFFFF;
}

static void init_combat(CombatState& s, uint64_t seed) {
    RunState r;
    run_reset(r, seed, 10, 0.0f);
    start_run_combat(r, 9, 0);
    s = r.combat;
}

// ============================================================================
// Test 1 (P0): Event No-S/L — unknown relics/cards/curses MUST NOT pre-roll!
// ============================================================================
static void test_bug1_event_no_sl() {
    // Unknown-relic events & which option index grants an unknown relic
    struct EvRelicCase { uint8_t biome; uint8_t eid; int opt; uint8_t expected_rar; int expected_extra_pending; };
    const EvRelicCase relic_cases[] = {
        {BIOME_OVERGROWTH,  4, 0, 0, 0}, // LuminousChoir
        {BIOME_OVERGROWTH,  9, 1, 0, 0}, // UnrestSite
        {BIOME_UNDERDOCKS, 19, 0, 6, 0}, // TrashHeap (Forgotten Relic pool)
        {BIOME_GLORY,      32, 1, 0, 0}, // RoundTeaParty
        {BIOME_OVERGROWTH, 37, 0, 7, 0}, // DollRoom (Random Doll relic)
        {BIOME_OVERGROWTH, 39, 0, 0, 0}, // RanwidTheElder (100g -> unknown relic)
        {BIOME_OVERGROWTH, 39, 2, 0, 0}, // RanwidTheElder (trade 1 relic -> 2 direct mandatory unknown relics per sts2.dll)
        {BIOME_OVERGROWTH, 47, 1, 0, 0}, // ThisOrThat
        {BIOME_OVERGROWTH, 48, 0, 2, 0}, // WelcomeToWongos (100g -> unknown Common relic)
    };

    bool ok_unknown_relics = true;
    for (const auto& tc : relic_cases) {
        RunState r;
        run_reset(r, 1000 + tc.eid, 10, 0.0f);
        r.act = 2;
        r.biome = tc.biome;
        r.gold = 500;
        r.hp = 50; r.max_hp = 80;
        r.potions[0] = PotionId::FIRE_POTION;
        run_recount_potions(r);
        run_obtain_relic(r, find_cat_idx(RelicId::ANCHOR));
        r.seen_events_mask = ~(1ULL << tc.eid);
        enter_event_room(r);
        if (r.cur_event_id != tc.eid) { ok_unknown_relics = false; continue; }
        const EventOptionDef& o = r.event_opts[tc.opt];
        if (o.effect_kind != EVFX_GAIN_RELIC || o.relic_cat_idx != 0xFFFF || o.sub_param != tc.expected_rar) {
            ok_unknown_relics = false;
            std::printf("  relic event %d opt %d leaked or wrong rar (cat=%u sub=%u)\n", tc.eid, tc.opt, o.relic_cat_idx, o.sub_param);
            continue;
        }
        // Check v2 & v3 obs do NOT emit a specific relic entity ID for this offer!
        float g[OBS_BASE_GLOBAL_F], tf[OBS_RAW_MAX_TOKENS * OBS_TOKEN_F], rb[OBS_BASE_RELIC_BITS], cf[OBS_MAX_CANDS * OBS_CAND_F];
        int32_t tt[OBS_RAW_MAX_TOKENS], te[OBS_RAW_MAX_TOKENS], cea[OBS_MAX_CANDS];
        uint8_t cm[OBS_MAX_CANDS], im = 0;
        int16_t cs[OBS_MAX_CANDS], cd[OBS_MAX_CANDS], csem[OBS_MAX_CANDS];
        detail::encode_raw_active_obs(r, g, tt, te, tf, rb, cm, cs, cd, csem, cf, cea, &im);
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (cm[c] && cea[c] == E2E_ACT_OPT_START + tc.opt) {
                int tok_i = cs[c] - OBS_GLOBAL_TOKENS;
                if (tok_i < 0 || te[tok_i] != ENT_OFF_FX + EVFX_GAIN_RELIC) {
                    ok_unknown_relics = false;
                    std::printf("  obs leaked relic eid=%d for event %d opt %d\n", te[tok_i], tc.eid, tc.opt);
                }
            }
        }
        // Strict No-S/L: cloning with different seeds MUST produce different relics!
        std::set<uint16_t> seen_rids;
        for (uint64_t sd = 1; sd <= 32; ++sd) {
            RunState cl;
            run_clone_reseed(r, cl, 77777ULL * sd + tc.eid);
            int prev_nrel = cl.num_relics;
            run_step(cl, E2E_ACT_OPT_START + tc.opt);
            const int min_nrel = (tc.eid == 39 && tc.opt == 2) ? prev_nrel : (prev_nrel + 1);
            if (cl.num_relics < min_nrel) {
                ok_unknown_relics = false;
                std::printf("  event %d opt %d failed to grant relic!\n", tc.eid, tc.opt);
                break;
            }
            seen_rids.insert(static_cast<uint16_t>(cl.relic_ids[cl.num_relics - 1]));
            if (tc.expected_extra_pending > 0 && cl.phase != PHASE_RELIC_REWARD) {
                ok_unknown_relics = false;
            }
        }
        if (seen_rids.size() < 2) {
            ok_unknown_relics = false;
            std::printf("  event %d opt %d did not vary across reseeded clones!\n", tc.eid, tc.opt);
        }
    }
    check(ok_unknown_relics, "1a. All unknown-relic event options delay roll & never leak relic ID");

    // Unknown-card events (TrashHeap opt 1, InfestedAutomaton opt 0 & 1, BrainLeech opt 1)
    struct EvCardCase { uint8_t biome; uint8_t eid; int opt; uint8_t expected_pool; };
    const EvCardCase card_cases[] = {
        {BIOME_UNDERDOCKS, 19, 1, EVRC_TRASH_HEAP_CARD},
        {BIOME_HIVE,       26, 0, EVRC_IC_POWER},
        {BIOME_HIVE,       26, 1, EVRC_IC_ZERO_COST},
        {BIOME_OVERGROWTH, 36, 1, EVRC_COLORLESS_REWARD},
    };
    bool ok_unknown_cards = true;
    for (const auto& tc : card_cases) {
        RunState r;
        run_reset(r, 2000 + tc.eid, 10, 0.0f);
        r.biome = tc.biome;
        r.seen_events_mask = ~(1ULL << tc.eid);
        enter_event_room(r);
        const EventOptionDef& o = r.event_opts[tc.opt];
        if (o.effect_kind != EVFX_GAIN_CARD || o.card_id != CardId::NONE || o.sub_param != tc.expected_pool) {
            ok_unknown_cards = false;
            std::printf("  card event %d opt %d leaked card_id=%u\n", tc.eid, tc.opt, static_cast<unsigned>(o.card_id));
            continue;
        }
        std::set<uint16_t> seen_cids;
        for (uint64_t sd = 1; sd <= 32; ++sd) {
            RunState cl;
            run_clone_reseed(r, cl, 88888ULL * sd + tc.eid);
            int prev_dc = cl.deck_count;
            run_step(cl, E2E_ACT_OPT_START + tc.opt);
            if (tc.expected_pool == EVRC_COLORLESS_REWARD) {
                if (cl.phase != PHASE_CARD_REWARD || cl.num_card_offers < 1) { ok_unknown_cards = false; break; }
                seen_cids.insert(static_cast<uint16_t>(cl.card_offers[0].id));
            } else {
                if (cl.deck_count != prev_dc + 1) { ok_unknown_cards = false; break; }
                CardId added = cl.deck[prev_dc].id;
                seen_cids.insert(static_cast<uint16_t>(added));
                if (tc.expected_pool == EVRC_IC_POWER && get_card_meta(added).type != CT_POWER) ok_unknown_cards = false;
            }
        }
        if (seen_cids.size() < 2) ok_unknown_cards = false;
    }
    check(ok_unknown_cards, "1b. All unknown-card event options delay roll & vary across reseeded clones");

    // MuseumOfTorture (38): curse rolled after choice
    {
        RunState r;
        run_reset(r, 3038, 10, 0.0f);
        r.act = 2;
        r.biome = BIOME_OVERGROWTH;
        r.seen_events_mask = ~(1ULL << 38);
        enter_event_room(r);
        std::set<uint16_t> seen_curses;
        for (uint64_t sd = 1; sd <= 32; ++sd) {
            RunState cl;
            run_clone_reseed(r, cl, 99991ULL * sd);
            int prev_dc = cl.deck_count;
            run_step(cl, E2E_ACT_OPT_START + 0);
            if (cl.deck_count >= prev_dc + 1) seen_curses.insert(static_cast<uint16_t>(cl.deck[prev_dc].id));
        }
        check(seen_curses.size() >= 2, "1c. MuseumOfTorture rolls random curse AFTER choice (No-S/L)");
    }

    // Known relics/cards MUST remain visible before choosing!
    {
        RunState r_db;
        run_reset(r_db, 4014, 10, 0.0f);
        r_db.biome = BIOME_UNDERDOCKS;
        r_db.seen_events_mask = ~(1ULL << 14);
        enter_event_room(r_db);
        bool ok_db = (r_db.event_opts[0].relic_cat_idx == kCatIdx_FRESNEL_LENS);

        RunState r_anc;
        run_reset(r_anc, 4100, 10, 0.0f); // Act 1 Neow
        bool ok_anc = (r_anc.phase == PHASE_ANCIENT &&
                       r_anc.event_opts[0].relic_cat_idx < kNumRelicCatalog &&
                       r_anc.event_opts[1].relic_cat_idx < kNumRelicCatalog &&
                       r_anc.event_opts[2].relic_cat_idx < kNumRelicCatalog);

        RunState r_bs;
        run_reset(r_bs, 4023, 10, 0.0f);
        r_bs.biome = BIOME_HIVE;
        r_bs.seen_events_mask = ~(1ULL << 23);
        enter_event_room(r_bs);
        bool ok_bs = (r_bs.event_opts[0].card_id == CardId::EXTERMINATE && r_bs.event_opts[1].card_id == CardId::SQUASH);
        check(ok_db && ok_anc && ok_bs, "1d. Known relics (DrowningBeacon, Ancients) & known cards (Bugslayer) stay visible");
    }
}

// ============================================================================
// Test 2 (P1): start_run_combat init order (PetrifiedToad, BeltBuckle, PhialHolster, Girya, JossPaper, BlackBlood, Fairy)
// ============================================================================
static void test_bug2_start_run_combat_init_order() {
    // 2a: PetrifiedToad procures Potion-Shaped Rock on Turn 1 & toggles BeltBuckle cleanly
    {
        RunState r;
        run_reset(r, 2001, 10, 0.0f);
        r.combat_relic_hi |= RF2_PETRIFIED_TOAD | RF2_BELT_BUCKLE;
        start_run_combat(r, 9, 0);
        bool has_rock = (r.combat.player.potions[0] == PotionId::POTION_SHAPED_ROCK);
        bool buckle_off = !(r.combat.player.relic_flags & RRF_BELT_BUCKLE_ACT) && (r.combat.player.powers.get(PowerId::DEXTERITY_POWER) == 0);
        check(has_rock && buckle_off, "2a. PetrifiedToad procures Rock on T1 & BeltBuckle deactivates cleanly");
    }
    // 2b: BeltBuckle with 0 potions active on T1; with 1 potion inactive on T1
    {
        RunState r0, r1;
        run_reset(r0, 2002, 10, 0.0f);
        r0.combat_relic_hi |= RF2_BELT_BUCKLE;
        start_run_combat(r0, 9, 0);
        bool ok0 = ((r0.combat.player.relic_flags & RRF_BELT_BUCKLE_ACT) != 0 &&
                    r0.combat.player.powers.get(PowerId::DEXTERITY_POWER) == 2);

        run_reset(r1, 2002, 10, 0.0f);
        r1.combat_relic_hi |= RF2_BELT_BUCKLE;
        r1.potions[0] = PotionId::FIRE_POTION;
        run_recount_potions(r1);
        start_run_combat(r1, 9, 0);
        bool ok1 = ((r1.combat.player.relic_flags & RRF_BELT_BUCKLE_ACT) == 0 &&
                    r1.combat.player.powers.get(PowerId::DEXTERITY_POWER) == 0);
        check(ok0 && ok1, "2b. BeltBuckle Turn 1 active w/ 0 potions and inactive w/ 1 potion");
    }
    // 2c: AlchemicalCoffer (+4 slots -> 6 slots on A10, 4 distinct potions) preserved into combat
    {
        RunState r;
        run_reset(r, 2003, 10, 0.0f);
        run_obtain_relic(r, find_cat_idx(RelicId::ALCHEMICAL_COFFER)); // 2 + 4 -> 6 slots on A10!
        r.potions[5] = PotionId::FIRE_POTION;
        run_recount_potions(r);
        start_run_combat(r, 9, 0);
        check(r.combat.player.potion_slots == 6 && r.combat.player.potions[5] == PotionId::FIRE_POTION,
              "2c. AlchemicalCoffer 6 potion slots preserved on A10 Turn 1");
    }
    // 2d: Girya Strength active during Turn 1 Imbued auto-play + JossPaper counter preserved
    {
        RunState r;
        run_reset(r, 2004, 10, 0.0f);
        r.deck_count = 0;
        // 1 Imbued Bash/Strike? Use Imbued Anger/SeeingRed or Imbued Strike with Girya=3
        r.deck[r.deck_count++] = {CardId::STRIKE_IRONCLAD, 0, static_cast<uint8_t>(EnchantId::IMBUED), 1, 0, 0};
        for (int i = 0; i < 5; ++i) r.deck[r.deck_count++] = {CardId::DEFEND_IRONCLAD, 0, 0, 0, 0, 0};
        r.girya_lifts = 3;
        r.combat_relic_hi |= RF2_GIRYA;
        start_run_combat(r, 9, 0); // Single enemy encounter
        int dmg_dealt = r.combat.enemies[0].max_hp - r.combat.enemies[0].hp;
        check(dmg_dealt == 9 && r.combat.player.powers.get(PowerId::STRENGTH_POWER) == 3,
              "2d. Girya +3 Strength active before Turn 1 Imbued auto-play (6+3=9 dmg)");
    }
    // 2e: Fairy in a Bottle saves player from Turn 1 Imbued Offering lethal self-damage
    {
        RunState r;
        run_reset(r, 2005, 10, 0.0f);
        r.hp = 5; r.max_hp = 80;
        r.deck_count = 0;
        r.deck[r.deck_count++] = {CardId::OFFERING, 0, static_cast<uint8_t>(EnchantId::IMBUED), 1, 0, 0};
        for (int i = 0; i < 6; ++i) r.deck[r.deck_count++] = {CardId::DEFEND_IRONCLAD, 0, 0, 0, 0, 0};
        r.potions[0] = PotionId::FAIRY_IN_A_BOTTLE;
        run_recount_potions(r);
        start_run_combat(r, 9, 0);
        check(!r.combat.done && r.combat.player.hp == 24 && r.combat.player.potions[0] == PotionId::NONE,
              "2e. Fairy in a Bottle revives player during Turn 1 Imbued Offering self-lethal");
    }
    // 2f: JossPaper counter=4 + Turn 1 Imbued Exhaust card triggers draw & resets to 0 (not overwritten to 4)
    {
        RunState r;
        run_reset(r, 2006, 10, 0.0f);
        r.combat_relic_hi |= RF2_JOSS_PAPER;
        r.joss_paper_ctr = 4;
        r.deck_count = 0;
        r.deck[r.deck_count++] = {CardId::IMPERVIOUS, 0, static_cast<uint8_t>(EnchantId::IMBUED), 1, 0, 0};
        for (int i = 0; i < 8; ++i) r.deck[r.deck_count++] = {CardId::DEFEND_IRONCLAD, 0, 0, 0, 0, 0};
        start_run_combat(r, 9, 0);
        check(r.combat.player.joss_paper_ctr == 0 && r.combat.player.hand.count == 6,
              "2f. JossPaper counter=4 synced before Turn 1 Imbued exhaust -> draws 1 & resets to 0");
    }
}

// ============================================================================
// Test 3 (P1): SANDPIT_POWER revive no softlock!
// ============================================================================
static void test_bug3_sandpit_revive() {
    // 3a: With Fairy in a Bottle -> revives and returns to player turn cleanly!
    {
        CombatState s;
        init_combat(s, 3001);
        s.potions_enabled = 1;
        s.player.potion_slots = 2;
        s.player.potions[0] = PotionId::FAIRY_IN_A_BOTTLE;
        s.player.potions_held_count = 1;
        s.enemies[0].powers.set(PowerId::SANDPIT_POWER, 1);
        s.enemies[0].intent_type = INTENT_DEFEND;
        s.enemies[0].intent_dmg = 0;
        s.enemies[0].intent_hits = 0;
        int prev_turn = s.player.turn_num;
        end_player_turn(s);
        check(!s.done && s.player.hp > 0 && s.player.is_player_turn == 1 && s.player.turn_num == prev_turn + 1,
              "3a. SANDPIT_POWER reaching 0 with Fairy revives & enters next player turn (NO softlock)");
    }
    // 3b: With Lizard Tail -> revives and returns to player turn cleanly!
    {
        CombatState s;
        init_combat(s, 3002);
        s.player.relic_mask |= RF_LIZARD_TAIL;
        s.enemies[0].powers.set(PowerId::SANDPIT_POWER, 1);
        s.enemies[0].intent_type = INTENT_DEFEND;
        s.enemies[0].intent_dmg = 0;
        s.enemies[0].intent_hits = 0;
        int prev_turn = s.player.turn_num;
        end_player_turn(s);
        check(!s.done && s.player.hp > 0 && s.player.is_player_turn == 1 && s.player.turn_num == prev_turn + 1,
              "3b. SANDPIT_POWER reaching 0 with LizardTail revives & enters next player turn");
    }
    // 3c: Without revive -> player dies cleanly!
    {
        CombatState s;
        init_combat(s, 3003);
        s.enemies[0].powers.set(PowerId::SANDPIT_POWER, 1);
        end_player_turn(s);
        check(s.done == 1 && s.won == 0 && s.player.hp == 0,
              "3c. SANDPIT_POWER reaching 0 without revive kills player cleanly");
    }
}

// ============================================================================
// Test 4 (P1): End-of-turn Ethereal exhaust triggers check_combat_end before Disintegration/Constrict
// ============================================================================
static void test_bug4_ethereal_eot_combat_end() {
    // 4a: Charon's Ashes kills last enemy on Ethereal exhaust -> avoids lethal Disintegration!
    {
        CombatState s;
        init_combat(s, 4001);
        s.player.hp = 10;
        s.player.relic_count = 0; // Disable BurningBlood so HP check is exact
        s.player.relic_mask |= RF_CHARONS_ASHES;
        s.player.powers.set(PowerId::DISINTEGRATION_POWER, 50);
        for (int i = 0; i < s.num_enemies; ++i) {
            if (i == 0) { s.enemies[i].hp = 2; s.enemies[i].block = 0; }
            else { s.enemies[i].hp = 0; s.enemies[i].alive = 0; }
        }
        s.player.hand.count = 0;
        CardInstance ab{}; ab.id = CardId::ASCENDERS_BANE; ab.flags = CF_ETHEREAL; ab.cost_override = -1;
        s.player.hand.push_back(ab);
        end_player_turn(s);
        check(s.done == 1 && s.won == 1 && s.player.hp == 10,
              "4a. Ethereal exhaust + Charon's Ashes wins combat BEFORE Disintegration damage");
    }
    // 4b: Feel No Pain + Juggernaut kills last enemy on Ethereal exhaust -> avoids lethal Constrict!
    {
        CombatState s;
        init_combat(s, 4002);
        s.player.hp = 10;
        s.player.relic_count = 0;
        s.player.powers.set(PowerId::FEEL_NO_PAIN_POWER, 3);
        s.player.powers.set(PowerId::JUGGERNAUT_POWER, 5);
        s.player.powers.set(PowerId::CONSTRICT_POWER, 50);
        for (int i = 0; i < s.num_enemies; ++i) {
            if (i == 0) { s.enemies[i].hp = 4; s.enemies[i].block = 0; }
            else { s.enemies[i].hp = 0; s.enemies[i].alive = 0; }
        }
        s.player.hand.count = 0;
        CardInstance ab{}; ab.id = CardId::ASCENDERS_BANE; ab.flags = CF_ETHEREAL; ab.cost_override = -1;
        s.player.hand.push_back(ab);
        end_player_turn(s);
        check(s.done == 1 && s.won == 1 && s.player.hp == 10,
              "4b. Ethereal exhaust + FeelNoPain+Juggernaut wins combat BEFORE Constrict damage");
    }
}

// ============================================================================
// Test 5 (P1): Event combat relic drop NOT counted as Elite!
// ============================================================================
static void test_bug5_event_combat_not_elite() {
    RunState r;
    run_reset(r, 5001, 10, 0.0f);
    r.macro_relic_mask |= MRF_WHITE_STAR | MRF_BLACK_STAR | MRF_WAR_HAMMER;
    r.current_room_type = MPT_UNKNOWN;
    r.pending_event_combat_relic = 1;
    start_run_combat(r, 9, 0);
    // Win combat
    for (int i = 0; i < r.combat.num_enemies; ++i) { r.combat.enemies[i].hp = 0; r.combat.enemies[i].alive = 0; }
    r.combat.done = 1; r.combat.won = 1;
    int upg_before = 0;
    for (int i = 0; i < r.deck_count; ++i) if (r.deck[i].upgraded) upg_before++;
    settle_finished_combat(r);
    int upg_after = 0;
    for (int i = 0; i < r.deck_count; ++i) if (r.deck[i].upgraded) upg_after++;
    bool ok_ev = (r.elites_killed == 0 && r.extra_rare_card_rewards == 0 &&
                  r.phase == PHASE_RELIC_REWARD && r.pending_relic_rewards == 0 && // 1 relic opened immediately, 0 extra left
                  upg_after == upg_before);
    check(ok_ev, "5a. Event combat relic drop does NOT increment elites_killed or trigger WhiteStar/BlackStar/WarHammer");

    // True Elite room DOES trigger all of them!
    RunState re;
    run_reset(re, 5002, 10, 0.0f);
    re.macro_relic_mask |= MRF_WHITE_STAR | MRF_BLACK_STAR | MRF_WAR_HAMMER;
    re.current_room_type = MPT_ELITE;
    start_run_combat(re, 10, 1);
    for (int i = 0; i < re.combat.num_enemies; ++i) { re.combat.enemies[i].hp = 0; re.combat.enemies[i].alive = 0; }
    re.combat.done = 1; re.combat.won = 1;
    settle_finished_combat(re);
    int upg_e = 0;
    for (int i = 0; i < re.deck_count; ++i) if (re.deck[i].upgraded) upg_e++;
    bool ok_el = (re.elites_killed == 1 && re.extra_rare_card_rewards == 1 &&
                  re.phase == PHASE_RELIC_REWARD && re.pending_relic_rewards == 1 && // 1 opened + 1 remaining = 2 (BlackStar)
                  upg_e == 4);
    check(ok_el, "5b. True MPT_ELITE victory increments elites_killed & triggers WhiteStar/BlackStar/WarHammer");
}

// ============================================================================
// Test 6 (P1): clone_determinized under CHOICE_DROPLET_PRECOG remaps candidates
// ============================================================================
static void test_bug6_clone_determinized_droplet() {
    CombatState src;
    init_combat(src, 6001);
    src.player.draw.count = 0;
    for (int i = 0; i < 16; ++i) {
        CardInstance ci{};
        ci.id = kDraftIcUncommon[i];
        ci.sort_key = static_cast<uint16_t>(10 + i);
        ci.cost_override = -1;
        src.player.draw.push_back(ci);
    }
    src.choice = ChoiceState{};
    src.choice.mode = CHOICE_DROPLET_PRECOG;
    src.choice.num_candidates = 16;
    for (uint8_t k = 0; k < 16; ++k) src.choice.candidates[k] = k;

    bool all_ok = true;
    int total_moved = 0;
    for (uint64_t sd = 1; sd <= 32; ++sd) {
        CombatState dst;
        clone_determinized(src, dst, 60000ULL + sd * 997ULL);
        for (int k = 0; k < 16; ++k) {
            uint8_t ni = dst.choice.candidates[k];
            if (ni >= dst.player.draw.count) { all_ok = false; break; }
            if (dst.player.draw.cards[ni].id != src.player.draw.cards[k].id) { all_ok = false; break; }
            if (ni != k) total_moved++;
        }
    }
    check(all_ok && total_moved > 200, "6. clone_determinized remaps CHOICE_DROPLET_PRECOG candidate indices accurately");
}

// ============================================================================
// Test 7 (P1): combat_was_lava_intact cleared after combat rewards (no leak to Orrery/DreamCatcher/Event)
// ============================================================================
static void test_bug7_lava_lamp_clear() {
    RunState r;
    run_reset(r, 7001, 10, 0.0f);
    r.act = 1; // Act 1 -> roll_card_upgrade chance is 0%!
    r.combat_relic_hi |= RF2_LAVA_LAMP;
    r.macro_relic_mask |= MRF_PRAYER_WHEEL | MRF_DREAM_CATCHER;
    r.current_room_type = MPT_MONSTER;
    start_run_combat(r, 9, 0);
    // Win without taking unblocked damage -> lava intact
    for (int i = 0; i < r.combat.num_enemies; ++i) { r.combat.enemies[i].hp = 0; r.combat.enemies[i].alive = 0; }
    r.combat.done = 1; r.combat.won = 1;
    settle_finished_combat(r);

    // Reward 1 (combat): all upgraded!
    bool ok_r1 = (r.phase == PHASE_CARD_REWARD && r.num_card_offers == 3);
    for (int i = 0; i < r.num_card_offers; ++i) ok_r1 &= (r.card_offers[i].upgraded == 1);
    run_step(r, E2E_ACT_OPT_START + 4); // Skip reward 1 -> Reward 2 (PrayerWheel)
    bool ok_r2 = (r.phase == PHASE_CARD_REWARD && r.num_card_offers == 3);
    for (int i = 0; i < r.num_card_offers; ++i) ok_r2 &= (r.card_offers[i].upgraded == 1);
    run_step(r, E2E_ACT_OPT_START + 4); // Skip reward 2 -> finishes combat rewards
    if (r.phase == PHASE_POTION_REWARD) run_step(r, E2E_ACT_POT_REW_START + 0);
    bool cleared = (r.combat_was_lava_intact == 0);

    // Now buy Orrery in shop -> cards must NOT be upgraded (Act 1 base upgrade chance = 0%)!
    r.current_room_type = MPT_SHOP;
    enter_shop_room(r);
    run_obtain_relic(r, find_cat_idx(RelicId::ORRERY));
    r.reward_return_phase = PHASE_SHOP;
    advance_after_rewards(r);
    bool ok_orrery = (r.phase == PHASE_CARD_REWARD);
    for (int i = 0; i < r.num_card_offers; ++i) ok_orrery &= (r.card_offers[i].upgraded == 0);

    // Event ByrdonisNest rare card reward -> must NOT be upgraded!
    r.biome = BIOME_OVERGROWTH;
    r.seen_events_mask = ~(1ULL << 1);
    enter_event_room(r);
    run_step(r, E2E_ACT_OPT_START + 1);
    bool ok_ev = (r.phase == PHASE_CARD_REWARD);
    for (int i = 0; i < r.num_card_offers; ++i) ok_ev &= (r.card_offers[i].upgraded == 0);

    check(ok_r1 && ok_r2 && cleared && ok_orrery && ok_ev,
          "7. combat_was_lava_intact upgrades PrayerWheel combat rewards & clears before Orrery/Event");
}

// ============================================================================
// Test 8 (P1): MAD_SCIENCE forged attributes persisted in MasterCard::misc
// ============================================================================
static void test_bug8_mad_science_misc() {
    RunState r;
    run_reset(r, 8001, 10, 0.0f);
    r.biome = BIOME_GLORY;
    r.seen_events_mask = ~(1ULL << 34); // TinkerTime
    enter_event_room(r);
    int prev_dc = r.deck_count;
    run_step(r, E2E_ACT_OPT_START + 0); // Step 1: pick card type (Attack/Skill/Power)
    bool step1_ok = (r.phase == PHASE_EVENT && r.event_page_step == 1 && r.num_event_opts == 2 && r.deck_count == prev_dc);
    run_step(r, E2E_ACT_OPT_START + 0); // Step 2: pick rider -> crafts MadScience!
    bool crafted = (step1_ok &&
                    r.deck_count == prev_dc + 1 &&
                    r.deck[prev_dc].id == CardId::MAD_SCIENCE &&
                    (r.deck[prev_dc].misc & 0x4000) != 0);
    int16_t forged_misc = r.deck[prev_dc].misc;

    // Duplicate via DSEL_DUPLICATE -> preserves misc!
    enter_deck_select(r, DSEL_DUPLICATE, 1, PHASE_MAP);
    int ms_g = -1;
    for (int g = 0; g < r.num_deck_groups; ++g) {
        if (r.deck_groups[g].id == CardId::MAD_SCIENCE) { ms_g = g; break; }
    }
    bool dup_ok = false;
    if (ms_g >= 0) {
        int dc2 = r.deck_count;
        run_step_ext(r, ACT_EXT_DECK_START + ms_g);
        dup_ok = (r.deck_count == dc2 + 1 && r.deck[dc2].id == CardId::MAD_SCIENCE && r.deck[dc2].misc == forged_misc);
    }

    // Start combat -> MAD_SCIENCE instances carry forged_misc!
    start_run_combat(r, 9, 0);
    int found_combat_ms = 0;
    for (int i = 0; i < r.combat.player.hand.count; ++i) {
        if (r.combat.player.hand.cards[i].id == CardId::MAD_SCIENCE && r.combat.player.hand.cards[i].misc == forged_misc) found_combat_ms++;
    }
    for (int i = 0; i < r.combat.player.draw.count; ++i) {
        if (r.combat.player.draw.cards[i].id == CardId::MAD_SCIENCE && r.combat.player.draw.cards[i].misc == forged_misc) found_combat_ms++;
    }
    check(crafted && dup_ok && found_combat_ms == 2,
          "8. MAD_SCIENCE forged misc persisted across MasterCard, DSEL_DUPLICATE, & start_run_combat");
}

// ============================================================================
// Test 11 (P1): E2E v3 Privileged Critic respects MRF_JUZU_BRACELET
// ============================================================================
static void test_bug11_priv_juzu_bracelet() {
    bool all_match = true;
    int juzu_mon_pred = 0;
    for (uint64_t sd = 1; sd <= 500; ++sd) {
        for (int with_juzu = 0; with_juzu <= 1; ++with_juzu) {
            RunState r;
            run_reset(r, 11000ULL + sd * 17ULL, 10, 0.0f);
            if (with_juzu) r.macro_relic_mask |= MRF_JUZU_BRACELET;
            r.unk_monster_odds = 0.40f;
            r.unk_treasure_odds = 0.20f;
            r.unk_shop_odds = 0.15f;

            float pg[PRIV_GLOBAL_F], ptf[PRIV_MAX_TOKENS * PRIV_TOK_F];
            int32_t ptt[PRIV_MAX_TOKENS], pte[PRIV_MAX_TOKENS];
            encode_privileged_state(r, pg, ptt, pte, ptf);
            if (with_juzu && pg[25] != 0.0f) juzu_mon_pred++;

            // Simulate exact ? room roll in run_step!
            r.phase = PHASE_MAP;
            int next_r = r.map.cur_row + 1;
            uint8_t cm = r.map.get_next_col_mask(false);
            int col = __builtin_ctz(cm);
            r.map.point_type[next_r][col] = MPT_UNKNOWN;
            run_step(r, E2E_ACT_MAP_START + col);

            bool pred_mon = (pg[25] > 0.5f);
            bool pred_trs = (pg[26] > 0.5f);
            bool pred_shp = (pg[27] > 0.5f);
            bool act_mon  = (r.current_room_type == MPT_MONSTER);
            bool act_trs  = (r.current_room_type == MPT_TREASURE);
            bool act_shp  = (r.current_room_type == MPT_SHOP);
            if (pred_mon != act_mon || pred_trs != act_trs || pred_shp != act_shp) {
                all_match = false;
                break;
            }
        }
        if (!all_match) break;
    }
    check(all_match && juzu_mon_pred == 0,
          "11. E2E v3 Privileged Critic ?-room prediction matches run_step 1000/1000 with & without JuzuBracelet");
}

// ============================================================================
// Test 12 (P2): pull_relic_from_pool > 64 ancient relics
// ============================================================================
static void test_bug12_ancient_pool_truncation() {
    RunState r;
    run_reset(r, 12001, 10, 0.0f);
    // Mark first 64 ancient relics owned
    for (int i = 0; i < 64 && i < kNum_kRelicPoolAncient; ++i) {
        run_mark_catalog_relic(r, kRelicPoolAncient[i]);
    }
    Rng rng; rng.seed(12345);
    uint16_t picked = pull_relic_from_pool(r, kRelicPoolAncient, kNum_kRelicPoolAncient, rng, false);
    bool in_tail = false;
    for (int i = 64; i < kNum_kRelicPoolAncient; ++i) {
        if (kRelicPoolAncient[i] == picked) { in_tail = true; break; }
    }
    check(kNum_kRelicPoolAncient == 98 && picked != 0xFFFF && in_tail,
          "12. pull_relic_from_pool accesses all 98 ancient relics without 64-cap truncation");
}

// ============================================================================
// Test 13 (P2): CHOICE_DISCOVER_CARD Toolbox cost & Bellows upgrade in unified_obs_v2
// ============================================================================
static void test_bug13_toolbox_discover_cost() {
    auto get_discover_tok_feat = [](uint8_t pending_draw, uint8_t pending_exhaust, CardId cid, float& out_upg, float& out_cost) {
        RunState r;
        run_reset(r, 13001, 10, 0.0f);
        start_run_combat(r, 9, 0);
        r.combat.choice = ChoiceState{};
        r.combat.choice.mode = CHOICE_DISCOVER_CARD;
        r.combat.choice.pending_draw = pending_draw;
        r.combat.choice.pending_exhaust = pending_exhaust;
        r.combat.choice.num_candidates = 3;
        r.combat.choice.discover_ids[0] = cid;
        r.combat.choice.discover_ids[1] = CardId::FLASH_OF_STEEL;
        r.combat.choice.discover_ids[2] = CardId::FINESSE;
        for (uint8_t k = 0; k < 3; ++k) r.combat.choice.candidates[k] = k;

        float g[OBS_BASE_GLOBAL_F], tf[OBS_RAW_MAX_TOKENS * OBS_TOKEN_F], rb[OBS_BASE_RELIC_BITS], cf[OBS_MAX_CANDS * OBS_CAND_F];
        int32_t tt[OBS_RAW_MAX_TOKENS], te[OBS_RAW_MAX_TOKENS], cea[OBS_MAX_CANDS];
        uint8_t cm[OBS_MAX_CANDS], im = 0;
        int16_t cs[OBS_MAX_CANDS], cd[OBS_MAX_CANDS], csem[OBS_MAX_CANDS];
        detail::encode_raw_active_obs(r, g, tt, te, tf, rb, cm, cs, cd, csem, cf, cea, &im);
        out_upg = -1.0f; out_cost = -1.0f;
        for (int k = 0; k < OBS_RAW_MAX_TOKENS; ++k) {
            if (tt[k] == TOK_OFFER && te[k] == ent_card(cid)) {
                out_upg  = tf[k * OBS_TOKEN_F + 2];
                out_cost = tf[k * OBS_TOKEN_F + 3];
                break;
            }
        }
    };

    float u_pot, c_pot, u_tb, c_tb, u_tbb, c_tbb;
    // APOTHEOSIS costs 2 normally, 1 upgraded (CMF_UPG_COST1)!
    get_discover_tok_feat(0, 0, CardId::APOTHEOSIS, u_pot, c_pot);
    get_discover_tok_feat(1, 0, CardId::APOTHEOSIS, u_tb, c_tb);
    get_discover_tok_feat(1, 1, CardId::APOTHEOSIS, u_tbb, c_tbb);
    bool ok = (std::fabs(c_pot - 0.0f) < 1e-4f && std::fabs(u_pot - 0.0f) < 1e-4f &&
               std::fabs(c_tb  - 2.0f / 5.0f) < 1e-4f && std::fabs(u_tb  - 0.0f) < 1e-4f &&
               std::fabs(c_tbb - 1.0f / 5.0f) < 1e-4f && std::fabs(u_tbb - 1.0f) < 1e-4f);
    check(ok, "13. CHOICE_DISCOVER_CARD labels Potion=0-cost, Toolbox=normal cost, Toolbox+Bellows=upgraded cost");
}

// ============================================================================
// Test 14 (P2): Auto-play Chemical X + Mad Science effective type + WHIRLWIND/VOLLEY 1-ply Chemical X
// ============================================================================
static void test_bug14_autoplay_chemx_madscience() {
    // 14a: Mayhem auto-playing WHIRLWIND with RF_CHEMICAL_X and 2 energy hits 4 times (4 * 5 = 20 dmg)!
    {
        CombatState s;
        init_combat(s, 14001);
        s.player.relic_mask |= RF_CHEMICAL_X;
        s.player.max_energy = 2;
        s.player.powers.set(PowerId::MAYHEM_POWER, 1);
        s.enemies[0].hp = 100; s.enemies[0].max_hp = 100; s.enemies[0].block = 0;
        for (int i = 1; i < s.num_enemies; ++i) { s.enemies[i].hp = 0; s.enemies[i].alive = 0; }
        s.player.draw.count = 0;
        s.player.discard.count = 0;
        for (int i = 0; i < 5; ++i) { CardInstance d{}; d.id = CardId::DEFEND_IRONCLAD; d.cost_override = -1; s.player.draw.push_back(d); }
        CardInstance ww{}; ww.id = CardId::WHIRLWIND; ww.cost_override = -1;
        s.player.draw.push_back(ww); // 6th card -> top of draw after 5-card hand draw!
        begin_player_turn(s);
        int dmg = 100 - s.enemies[0].hp;
        check(dmg == 20, "14a. Mayhem auto-playing WHIRLWIND w/ Chemical X (2E+2) deals 4x5=20 dmg");
    }
    // 14b: Stampede skips Skill-forged MAD_SCIENCE and applies Chemical X to WHIRLWIND!
    {
        CombatState s;
        init_combat(s, 14002);
        s.player.relic_mask |= RF_CHEMICAL_X;
        s.player.energy = 2;
        s.player.powers.set(PowerId::STAMPEDE_POWER, 1);
        s.enemies[0].hp = 100; s.enemies[0].max_hp = 100; s.enemies[0].block = 0;
        s.enemies[0].intent_type = INTENT_DEFEND; s.enemies[0].intent_dmg = 0; s.enemies[0].intent_hits = 0;
        for (int i = 1; i < s.num_enemies; ++i) { s.enemies[i].hp = 0; s.enemies[i].alive = 0; }
        s.player.hand.count = 0;
        // Forged Skill MAD_SCIENCE (mtype=2, val=8, rider=4)
        CardInstance ms_skl{}; ms_skl.id = CardId::MAD_SCIENCE; ms_skl.cost_override = -1;
        ms_skl.misc = static_cast<int16_t>(0x4000 | (4 << 10) | (2 << 8) | 8);
        s.player.hand.push_back(ms_skl);
        // Only Attack in hand is WHIRLWIND!
        CardInstance ww{}; ww.id = CardId::WHIRLWIND; ww.cost_override = -1;
        s.player.hand.push_back(ww);
        end_player_turn(s);
        int dmg = 100 - s.enemies[0].hp;
        check(dmg == 20, "14b. Stampede ignores Skill-forged MAD_SCIENCE & triggers Chemical X on WHIRLWIND");
    }
    // 14c: unified_obs_v2 WHIRLWIND 1-ply features include Chemical X (+2 hits)
    {
        RunState r;
        run_reset(r, 14003, 10, 0.0f);
        r.combat_relic_lo |= RF_CHEMICAL_X;
        start_run_combat(r, 9, 0);
        r.combat.player.energy = 2;
        r.combat.player.hand.count = 0;
        CardInstance ww{}; ww.id = CardId::WHIRLWIND; ww.cost_override = -1;
        r.combat.player.hand.push_back(ww);
        r.combat.enemies[0].hp = 100; r.combat.enemies[0].max_hp = 100; r.combat.enemies[0].block = 0;
        for (int i = 1; i < r.combat.num_enemies; ++i) { r.combat.enemies[i].hp = 0; r.combat.enemies[i].alive = 0; }

        float g[OBS_BASE_GLOBAL_F], tf[OBS_RAW_MAX_TOKENS * OBS_TOKEN_F], rb[OBS_BASE_RELIC_BITS], cf[OBS_MAX_CANDS * OBS_CAND_F];
        int32_t tt[OBS_RAW_MAX_TOKENS], te[OBS_RAW_MAX_TOKENS], cea[OBS_MAX_CANDS];
        uint8_t cm[OBS_MAX_CANDS], im = 0;
        int16_t cs[OBS_MAX_CANDS], cd[OBS_MAX_CANDS], csem[OBS_MAX_CANDS];
        detail::encode_raw_active_obs(r, g, tt, te, tf, rb, cm, cs, cd, csem, cf, cea, &im);
        float ww_dmg = 0.0f;
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (cm[c] && cea[c] == 1) { ww_dmg = cf[c * OBS_CAND_F + 0] * 30.0f; break; }
        }
        check(std::fabs(ww_dmg - 20.0f) < 1e-3f, "14c. unified_obs_v2 WHIRLWIND 1-ply dmg includes Chemical X (20 dmg)");
    }
}

// ============================================================================
// Test 15 (P2): Shop remove, Seal of Gold mid-combat tracking, DSEL_TRANSFORM via run_add_card
// ============================================================================
static void test_bug15_edge_cases() {
    // 15a: Shop remove blocked when deck has 2 cards, both non-removable Eternal curses!
    {
        RunState r;
        run_reset(r, 15001, 10, 0.0f);
        r.deck_count = 0;
        r.deck[r.deck_count++] = {CardId::ASCENDERS_BANE, 0, 0, 0, 0, 0};
        r.deck[r.deck_count++] = {CardId::GREED, 0, 0, 0, 0, 0};
        r.gold = 500;
        enter_shop_room(r);
        uint8_t mask[E2E_MAX_ACTIONS];
        compute_e2e_action_mask(r, mask);
        bool masked_off_v1 = (mask[E2E_ACT_SHOP_START + 13] == 0);

        float g[OBS_BASE_GLOBAL_F], tf[OBS_RAW_MAX_TOKENS * OBS_TOKEN_F], rb[OBS_BASE_RELIC_BITS], cf[OBS_MAX_CANDS * OBS_CAND_F];
        int32_t tt[OBS_RAW_MAX_TOKENS], te[OBS_RAW_MAX_TOKENS], cea[OBS_MAX_CANDS];
        uint8_t cm[OBS_MAX_CANDS], im = 0;
        int16_t cs[OBS_MAX_CANDS], cd[OBS_MAX_CANDS], csem[OBS_MAX_CANDS];
        detail::encode_raw_active_obs(r, g, tt, te, tf, rb, cm, cs, cd, csem, cf, cea, &im);
        bool masked_off_v2 = true;
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (cm[c] && cea[c] == E2E_ACT_SHOP_START + 13) masked_off_v2 = false;
        }
        // Even forcing action 13 must NOT spend gold!
        run_step(r, E2E_ACT_SHOP_START + 13);
        check(masked_off_v1 && masked_off_v2 && r.gold == 500 && r.removals_used == 0,
              "15a. Shop remove disabled & no-op when deck has >1 cards but 0 removable cards");
    }
    // 15b: Seal of Gold mid-combat gold >= 3 tracking (5 gold -> T1 4E, T2 3E, T3 3E, post-combat gold == 2!)
    {
        RunState r;
        run_reset(r, 15002, 10, 0.0f);
        r.combat_relic_hi |= RF2_SEAL_OF_GOLD;
        r.gold = 5;
        r.base_max_energy = 3;
        start_run_combat(r, 9, 0);
        int e_t1 = r.combat.player.energy;
        r.combat.enemies[0].hp = 500; r.combat.enemies[0].max_hp = 500;
        r.combat.enemies[0].intent_type = INTENT_DEFEND; r.combat.enemies[0].intent_dmg = 0; r.combat.enemies[0].intent_hits = 0;
        end_player_turn(r.combat);
        int e_t2 = r.combat.player.energy;
        r.combat.enemies[0].intent_type = INTENT_DEFEND; r.combat.enemies[0].intent_dmg = 0; r.combat.enemies[0].intent_hits = 0;
        end_player_turn(r.combat);
        int e_t3 = r.combat.player.energy;
        r.combat.enemies[0].hp = 0; r.combat.enemies[0].alive = 0;
        r.combat.done = 1; r.combat.won = 1;
        r.is_combat_practice = 1; // avoid post-combat gold reward obscuring drain check
        settle_finished_combat(r);
        check(e_t1 == 4 && e_t2 == 3 && e_t3 == 3 && r.gold == 2,
              "15b. Seal of Gold with 5g gives +1E ONLY on T1 (4E->3E->3E) and drains 3g (5g->2g)");
    }
    // 15c: DSEL_TRANSFORM triggers Eggs + LuckyFysh + BookOfFiveRings in both run_step & run_step_ext!
    {
        RunState r1;
        run_reset(r1, 15003, 10, 0.0f);
        r1.macro_relic_mask |= MRF_MOLTEN_EGG | MRF_TOXIC_EGG | MRF_FROZEN_EGG | MRF_LUCKY_FYSH | MRF_BOOK_OF_FIVE_RINGS;
        r1.gold = 100;
        r1.book_five_rings_ctr = 4;
        r1.hp = 50; r1.max_hp = 80;
        enter_deck_select(r1, DSEL_TRANSFORM, 1, PHASE_MAP);
        run_step(r1, E2E_ACT_DECK_START + 0);
        bool ok1 = (r1.gold == 115 && r1.book_five_rings_ctr == 0 && r1.hp == 70 && r1.deck[r1.deck_count - 1].upgraded == 1);

        RunState r2;
        run_reset(r2, 15003, 10, 0.0f);
        r2.macro_relic_mask |= MRF_MOLTEN_EGG | MRF_TOXIC_EGG | MRF_FROZEN_EGG | MRF_LUCKY_FYSH | MRF_BOOK_OF_FIVE_RINGS;
        r2.gold = 100;
        r2.book_five_rings_ctr = 4;
        r2.hp = 50; r2.max_hp = 80;
        enter_deck_select(r2, DSEL_TRANSFORM, 1, PHASE_MAP);
        run_step_ext(r2, ACT_EXT_DECK_START + 0);
        bool ok2 = (r2.gold == 115 && r2.book_five_rings_ctr == 0 && r2.hp == 70 && r2.deck[r2.deck_count - 1].upgraded == 1);
        check(ok1 && ok2, "15c. DSEL_TRANSFORM routes through run_add_card (Eggs, LuckyFysh, BookOfFiveRings) in v1 & v2");
    }
}

static void test_review_round2_fixes() {
    // R2-1: THRASH exhausting Attack-forged MAD_SCIENCE adds 12 (NOT 12+0x450C=17688!),
    //       and THRASH / SECOND_WIND / PRIMAL_FORCE / EXPECT_A_FIGHT / AGGRESSION respect Skill-forged MAD_SCIENCE!
    {
        CombatState s;
        const int16_t atk_ms = static_cast<int16_t>(0x4000 | (1 << 10) | (1 << 8) | 12); // Attack, val=12
        const int16_t skl_ms = static_cast<int16_t>(0x4000 | (4 << 10) | (2 << 8) | 8);  // Skill, val=8
        int32_t ids[2] = {static_cast<int32_t>(CardId::THRASH), static_cast<int32_t>(CardId::MAD_SCIENCE)};
        uint8_t upgs[2] = {0, 0};
        int16_t miscs[2] = {0, atk_ms};
        init_custom_deck_combat_ex(s, 16001, 9, 80, 80, 3, ids, upgs, 2, 0, 0, 0, 0, nullptr, 0, miscs, false);
        s.enemies[0].hp = 200; s.enemies[0].max_hp = 200;
        begin_player_turn(s);
        int thr_i = -1;
        for (int i = 0; i < s.player.hand.count; ++i) if (s.player.hand.cards[i].id == CardId::THRASH) thr_i = i;
        bool ok_atk = false;
        if (thr_i >= 0) {
            step_action(s, 1 + thr_i * 6 + 0);
            // Thrash should be in discard with misc == 12 (exact forged attack dmg, NOT 17688!)
            for (int i = 0; i < s.player.discard.count; ++i) {
                if (s.player.discard.cards[i].id == CardId::THRASH) {
                    ok_atk = (s.player.discard.cards[i].misc == 12);
                }
            }
        }
        // Skill-forged MAD_SCIENCE: THRASH must NOT exhaust it, SECOND_WIND MUST exhaust it,
        // PRIMAL_FORCE must NOT turn it into Giant Rock, EXPECT_A_FIGHT must NOT discount it, AGGRESSION must NOT pull it!
        int16_t miscs2[2] = {0, skl_ms};
        init_custom_deck_combat_ex(s, 16002, 9, 80, 80, 3, ids, upgs, 2, 0, 0, 0, 0, nullptr, 0, miscs2, false);
        s.enemies[0].hp = 200; s.enemies[0].max_hp = 200;
        begin_player_turn(s);
        thr_i = -1;
        for (int i = 0; i < s.player.hand.count; ++i) if (s.player.hand.cards[i].id == CardId::THRASH) thr_i = i;
        if (thr_i >= 0) step_action(s, 1 + thr_i * 6 + 0);
        bool ok_skl_thrash = (s.player.exhaust.count == 0 && s.player.hand.count == 1 &&
                              s.player.hand.cards[0].id == CardId::MAD_SCIENCE);

        int32_t ids_sw[2] = {static_cast<int32_t>(CardId::SECOND_WIND), static_cast<int32_t>(CardId::MAD_SCIENCE)};
        init_custom_deck_combat_ex(s, 16003, 9, 80, 80, 3, ids_sw, upgs, 2, 0, 0, 0, 0, nullptr, 0, miscs2, false);
        s.enemies[0].hp = 200; s.enemies[0].max_hp = 200;
        begin_player_turn(s);
        int sw_i = -1;
        for (int i = 0; i < s.player.hand.count; ++i) if (s.player.hand.cards[i].id == CardId::SECOND_WIND) sw_i = i;
        if (sw_i >= 0) step_action(s, 1 + sw_i * 6);
        bool ok_sw = (s.player.exhaust.count == 1 && s.player.exhaust.cards[0].id == CardId::MAD_SCIENCE && s.player.block == 5);

        int32_t ids_pf[2] = {static_cast<int32_t>(CardId::PRIMAL_FORCE), static_cast<int32_t>(CardId::MAD_SCIENCE)};
        init_custom_deck_combat_ex(s, 16004, 9, 80, 80, 3, ids_pf, upgs, 2, 0, 0, 0, 0, nullptr, 0, miscs2, false);
        s.enemies[0].hp = 200; s.enemies[0].max_hp = 200;
        begin_player_turn(s);
        int pf_i = -1;
        for (int i = 0; i < s.player.hand.count; ++i) if (s.player.hand.cards[i].id == CardId::PRIMAL_FORCE) pf_i = i;
        if (pf_i >= 0) step_action(s, 1 + pf_i * 6);
        bool ok_pf = (s.player.hand.count == 1 && s.player.hand.cards[0].id == CardId::MAD_SCIENCE);

        int32_t ids_ef[2] = {static_cast<int32_t>(CardId::EXPECT_A_FIGHT), static_cast<int32_t>(CardId::MAD_SCIENCE)};
        init_custom_deck_combat_ex(s, 16005, 9, 80, 80, 3, ids_ef, upgs, 2, 0, 0, 0, 0, nullptr, 0, miscs2, false);
        s.enemies[0].hp = 200; s.enemies[0].max_hp = 200;
        begin_player_turn(s);
        int ef_i = -1;
        for (int i = 0; i < s.player.hand.count; ++i) if (s.player.hand.cards[i].id == CardId::EXPECT_A_FIGHT) ef_i = i;
        if (ef_i >= 0) step_action(s, 1 + ef_i * 6);
        bool ok_ef = (s.player.hand.count == 1 && s.player.hand.cards[0].cost_delta_until_played == 0);

        // AGGRESSION_POWER must NOT pull/upgrade Skill-forged MAD_SCIENCE from discard
        s.player.powers.set(PowerId::AGGRESSION_POWER, 1);
        CardInstance dms = s.player.hand.remove_at(0);
        s.player.discard.clear();
        s.player.discard.push_back(dms);
        s.player.draw.clear();
        begin_player_turn(s);
        bool ok_agg = (s.player.hand.count == 1 && s.player.hand.cards[0].id == CardId::MAD_SCIENCE &&
                       (s.player.hand.cards[0].flags & CF_UPGRADED) == 0);

        check(ok_atk && ok_skl_thrash && ok_sw && ok_pf && ok_ef && ok_agg,
              "R2-1. THRASH/SECOND_WIND/PRIMAL_FORCE/EXPECT_A_FIGHT/AGGRESSION handle forged MAD_SCIENCE cleanly");
    }

    // R2-2: RF2_PETRIFIED_TOAD respects RF2_SOZU (no Rock procured, BeltBuckle stays active!)
    {
        RunState r;
        run_reset(r, 16010, 10, 0.0f);
        r.combat_relic_hi |= RF2_PETRIFIED_TOAD | RF2_SOZU | RF2_BELT_BUCKLE;
        start_run_combat(r, 9, 0);
        bool ok = (r.combat.player.potions_held_count == 0 &&
                   r.combat.player.potions[0] == PotionId::NONE &&
                   r.combat.player.powers.get(PowerId::DEXTERITY_POWER) == 2);
        check(ok, "R2-2. RF2_PETRIFIED_TOAD respects RF2_SOZU and keeps BeltBuckle active");
    }

    // R2-3: CRIMSON_MANTLE_POWER + JUGGERNAUT_POWER lethal ends combat BEFORE INFERNO_POWER self-dmg
    {
        CombatState s;
        int32_t ids[5] = {static_cast<int32_t>(CardId::STRIKE_IRONCLAD), static_cast<int32_t>(CardId::STRIKE_IRONCLAD),
                          static_cast<int32_t>(CardId::STRIKE_IRONCLAD), static_cast<int32_t>(CardId::STRIKE_IRONCLAD),
                          static_cast<int32_t>(CardId::STRIKE_IRONCLAD)};
        uint8_t upgs[5] = {};
        init_custom_deck_combat_ex(s, 16011, 9, 10, 80, 3, ids, upgs, 5, 0, 0, 0, 0, nullptr, 0, nullptr, true);
        s.player.relic_count = 0; // Remove Burning Blood so exact HP is preserved on win
        for (int i = 1; i < s.num_enemies; ++i) { s.enemies[i].hp = 0; s.enemies[i].alive = 0; }
        s.enemies[0].hp = 4; s.enemies[0].block = 0;
        s.player.hp = 5;
        s.player.powers.set(PowerId::CRIMSON_MANTLE_POWER, 8);
        s.player.crimson_self_dmg = 0;
        s.player.powers.set(PowerId::JUGGERNAUT_POWER, 5);
        s.player.powers.set(PowerId::INFERNO_POWER, 5);
        s.player.inferno_self_dmg = 10;
        begin_player_turn(s);
        check(s.done == 1 && s.won == 1 && s.player.hp == 5,
              "R2-3. CRIMSON_MANTLE+JUGGERNAUT lethal ends combat BEFORE INFERNO self-dmg");
    }

    // R2-4: obs_encoder.hpp & unified_obs.hpp CHOICE_DISCOVER_CARD (Potion 0-cost & Toolbox+Bellows upgrade)
    {
        RunState r;
        run_reset(r, 16012, 10, 0.0f);
        r.combat_relic_hi |= RF2_TOOLBOX | RF2_BELLOWS;
        start_run_combat(r, 9, 0);
        r.combat.choice.discover_ids[0] = CardId::METAMORPHOSIS; // 2-cost base, 1-cost upgraded
        float g[OBS_GLOBAL_F], rb[OBS_RELIC_BITS], af[OBS_MAX_ACTIVE * OBS_TOKEN_F], cf[OBS_MAX_CANDS * OBS_CAND_F];
        int32_t at[OBS_MAX_ACTIVE], ae[OBS_MAX_ACTIVE], de[OBS_MAX_DECK_BAG], re[OBS_MAX_RELIC_BAG], ca[OBS_MAX_CANDS];
        uint8_t dc[OBS_MAX_DECK_BAG * 3], dm[OBS_MAX_DECK_BAG * 2], ept[OBS_MAX_ENEMIES], cm[OBS_MAX_CANDS], im = 0;
        int16_t ppi[OBS_MAX_POWERS], ppa[OBS_MAX_POWERS], epi[OBS_MAX_ENEMIES * OBS_MAX_POWERS], epa[OBS_MAX_ENEMIES * OBS_MAX_POWERS];
        int16_t cs[OBS_MAX_CANDS], cd[OBS_MAX_CANDS], csem[OBS_MAX_CANDS];
        encode_obs(r, g, rb, at, ae, af, de, dc, dm, re, ppi, ppa, ept, epi, epa, cm, cs, cd, csem, cf, ca, &im,
                   nullptr, nullptr, nullptr, nullptr);
        bool found_tb = false;
        for (int t = 0; t < OBS_MAX_ACTIVE; ++t) {
            if (at[t] == TOK_OFFER && ae[t] == ent_card(CardId::METAMORPHOSIS)) {
                found_tb = (af[t * OBS_TOKEN_F + 2] > 0.5f &&
                            std::fabs(af[t * OBS_TOKEN_F + 3] - (2.0f / 5.0f)) < 1e-4f);
                break;
            }
        }
        r.combat.choice.pending_draw = 0;
        r.combat.choice.pending_exhaust = 0;
        encode_obs(r, g, rb, at, ae, af, de, dc, dm, re, ppi, ppa, ept, epi, epa, cm, cs, cd, csem, cf, ca, &im,
                   nullptr, nullptr, nullptr, nullptr);
        bool found_pot = false;
        for (int t = 0; t < OBS_MAX_ACTIVE; ++t) {
            if (at[t] == TOK_OFFER && ae[t] == ent_card(CardId::METAMORPHOSIS)) {
                found_pot = (af[t * OBS_TOKEN_F + 2] < 0.5f &&
                             std::fabs(af[t * OBS_TOKEN_F + 3] - 0.0f) < 1e-4f);
                break;
            }
        }
        check(found_tb && found_pot,
              "R2-4. v3.1 obs_encoder CHOICE_DISCOVER_CARD handles Toolbox+Bellows & Potion 0-cost");
    }

    // R2-5: unified_obs_v2 & unified_obs_v3 encode forged Skill MAD_SCIENCE accurately outside hand (Deck/Choice/Priv)
    {
        RunState r;
        run_reset(r, 16013, 10, 0.0f);
        r.deck_count = 0;
        const int16_t skl_ms = static_cast<int16_t>(0x4000 | (4 << 10) | (2 << 8) | 8);
        run_add_card(r, CardId::MAD_SCIENCE, 0, 0, 0, skl_ms);
        enter_deck_select(r, DSEL_UPGRADE, 1, PHASE_MAP);

        float g[OBS_BASE_GLOBAL_F], tf[OBS_RAW_MAX_TOKENS * OBS_TOKEN_F], rb[OBS_BASE_RELIC_BITS], cf[OBS_MAX_CANDS * OBS_CAND_F];
        int32_t tt[OBS_RAW_MAX_TOKENS], te[OBS_RAW_MAX_TOKENS], ca[OBS_MAX_CANDS];
        uint8_t cm[OBS_MAX_CANDS], im = 0;
        int16_t cs[OBS_MAX_CANDS], cd[OBS_MAX_CANDS], csem[OBS_MAX_CANDS];
        detail::encode_raw_active_obs(r, g, tt, te, tf, rb, cm, cs, cd, csem, cf, ca, &im);
        // Master deck aggregate globals[48]=atk_frac==0, globals[49]=skl_frac==1
        bool ok_glob = (std::fabs(g[48] - 0.0f) < 1e-4f && std::fabs(g[49] - 1.0f) < 1e-4f);
        bool ok_dsel = false;
        for (int t = 0; t < OBS_RAW_MAX_TOKENS; ++t) {
            if (tt[t] == TOK_DECK_SELECT && te[t] == ent_card(CardId::MAD_SCIENCE)) {
                const float* f = tf + t * OBS_TOKEN_F;
                ok_dsel = (std::fabs(f[5] - 0.0f) < 1e-4f && std::fabs(f[6] - 8.0f / 30.0f) < 1e-4f &&
                           f[12] < 0.5f && f[13] > 0.5f);
                break;
            }
        }
        // Combat draw preview in v3 privileged critic: Skill MAD_SCIENCE has dmg=0, blk=8, ct=SKILL!
        start_run_combat(r, 9, 0);
        r.combat.player.draw.clear();
        CardInstance dms{};
        dms.id = CardId::MAD_SCIENCE; dms.misc = skl_ms; dms.cost_override = -1;
        r.combat.player.draw.push_back(dms);
        float pg[PRIV_GLOBAL_F], ptf[PRIV_MAX_TOKENS * PRIV_TOK_F];
        int32_t ptt[PRIV_MAX_TOKENS], pte[PRIV_MAX_TOKENS];
        encode_privileged_state(r, pg, ptt, pte, ptf);
        bool ok_priv = (ptt[0] == PTOK_DRAW_NEXT && pte[0] == ent_card(CardId::MAD_SCIENCE) &&
                        ptf[5] < 0.5f && ptf[6] > 0.5f &&
                        std::fabs(ptf[9] - 0.0f) < 1e-4f && std::fabs(ptf[10] - 8.0f / 25.0f) < 1e-4f);
        check(ok_glob && ok_dsel && ok_priv,
              "R2-5. v2 DeckSelect/globals & v3 Privileged Critic accurately encode forged Skill MAD_SCIENCE");
    }
}

int main() {
    test_bug1_event_no_sl();
    test_bug2_start_run_combat_init_order();
    test_bug3_sandpit_revive();
    test_bug4_ethereal_eot_combat_end();
    test_bug5_event_combat_not_elite();
    test_bug6_clone_determinized_droplet();
    test_bug7_lava_lamp_clear();
    test_bug8_mad_science_misc();
    test_bug11_priv_juzu_bracelet();
    test_bug12_ancient_pool_truncation();
    test_bug13_toolbox_discover_cost();
    test_bug14_autoplay_chemx_madscience();
    test_bug15_edge_cases();
    test_review_round2_fixes();
    std::printf("\n=== SUMMARY: %d passed, %d failed ===\n", g_passed, g_failed);
    return (g_failed == 0) ? 0 : 1;
}
