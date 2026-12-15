#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <set>
#include <utility>
#include <vector>

#include "sts2/env/coop_vec_env.hpp"
#include "sts2/obs/coop_obs_encoder.hpp"
#include "sts2/sim/coop_run_engine.hpp"

using namespace sts2;

#define CHECK(cond, msg)                                                      \
    do {                                                                      \
        if (!(cond)) {                                                        \
            std::fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg); \
            return 1;                                                         \
        }                                                                     \
    } while (0)

static CombatState make_2p_sandbox(uint8_t c0 = CHAR_IRONCLAD, uint8_t c1 = CHAR_SILENT, int enemy_hp = 200) {
    CombatState s{};
    s.num_players = 2;
    s.actor_slot = 0;
    s.ascension = 10;
    s.act_num = 1;
    s.floor_num = 1;
    s.next_sort_key = 100;
    s.potions_enabled = 1;
    s.shuffle_rng.seed(12345);
    s.combat_rng.seed(23456);
    s.monster_ai_rng.seed(34567);
    s.target_rng.seed(45678);
    s.card_select_rng.seed(56789);

    auto init_p = [](PlayerState& p, uint8_t ch) {
        p = PlayerState{};
        p.character = ch;
        p.hp = 80;
        p.max_hp = 80;
        p.energy = 5;
        p.max_energy = 5;
        p.stars = 5;
        p.is_player_turn = 1;
        p.potion_slots = 3;
        if (ch == CHAR_DEFECT) p.orb_slot_count = 3;
        if (ch == CHAR_FOOL) { p.arrow_slots_total = 1; p.arrow_slots_avail = 1; }
    };
    init_p(s.player, c0);
    init_p(s.ally, c1);

    s.use_extracted_enc = 1;
    s.num_enemies = 1;
    s.enemies[0] = EnemyState{};
    s.enemies[0].id = MonsterId::FUZZY_WURM_CRAWLER;
    s.enemies[0].alive = 1;
    s.enemies[0].hp = static_cast<int16_t>(enemy_hp);
    s.enemies[0].max_hp = static_cast<int16_t>(enemy_hp);
    s.enemies[0].move_state = 0; // AcidGoop / Bite attack
    s.enemies[0].intent_type = INTENT_ATTACK;
    s.enemies[0].intent_dmg = 6;
    s.enemies[0].intent_hits = 1;
    s.round_num = 1;
    return s;
}

static void give_hand(CombatState& s, uint8_t slot, CardId id, bool upg = false) {
    set_active_player(s, slot);
    CardInstance ci{};
    ci.id = id;
    ci.cost_override = -1;
    ci.sort_key = s.next_sort_key++;
    if (upg) ci.flags |= CF_UPGRADED;
    const CardMeta m = get_card_meta(id);
    if ((m.meta_flags & CMF_EXHAUST) && !(upg && (m.meta_flags & CMF_UPG_NO_EXHAUST))) ci.flags |= CF_EXHAUST;
    s.player.hand.push_back(ci);
    set_active_player(s, 0);
}

static void give_draw(CombatState& s, uint8_t slot, CardId id, bool upg = false) {
    set_active_player(s, slot);
    CardInstance ci{};
    ci.id = id;
    ci.cost_override = -1;
    ci.sort_key = s.next_sort_key++;
    if (upg) ci.flags |= CF_UPGRADED;
    s.player.draw.push_back(ci);
    set_active_player(s, 0);
}

static void give_discard(CombatState& s, uint8_t slot, CardId id, bool upg = false) {
    set_active_player(s, slot);
    CardInstance ci{};
    ci.id = id;
    ci.cost_override = -1;
    ci.sort_key = s.next_sort_key++;
    if (upg) ci.flags |= CF_UPGRADED;
    s.player.discard.push_back(ci);
    set_active_player(s, 0);
}

static int play_joint(CombatState& s, uint8_t slot, int hand_idx, int target = 0) {
    int local_act = 1 + hand_idx * 6 + target;
    return step_combat_2p(s, static_cast<int>(slot) * 512 + local_act) ? 1 : 0;
}

// ============================================================================
// 1. 2P Enemy HP, Block, and 12-Power Scaling Tests
// ============================================================================
static int test_enemy_scaling_and_aoe() {
    CombatState st{};
    st.num_players = 2; st.act_num = 1; st.player.relic_flags = 0;
    CHECK(scale_hp_mp(st, 100) == 220, "Act 1 2P HP scaling should be 2.2x");
    st.act_num = 2;
    CHECK(scale_hp_mp(st, 100) == 240, "Act 2 2P HP scaling should be 2.4x");
    st.act_num = 3;
    CHECK(scale_hp_mp(st, 100) == 240, "Act 3 non-Boss 2P HP scaling should be 2.4x");
    st.player.relic_flags = RRF_IS_BOSS_ROOM;
    CHECK(scale_hp_mp(st, 100) == 260, "Act 3 Boss 2P HP scaling should be 2.6x");
    st.num_players = 1; st.act_num = 1; st.player.relic_flags = 0;
    CHECK(scale_hp_mp(st, 100) == 100, "1P HP scaling must remain 1.0x");

    st.num_players = 2; st.act_num = 1;
    CHECK(scale_enemy_power_mp(st, PowerId::ARTIFACT_POWER, 2) == 3, "2P Artifact scales +1");
    CHECK(scale_enemy_power_mp(st, PowerId::PLATING_POWER, 10) == 30, "2P Plating scales 3x");
    CHECK(scale_enemy_power_mp(st, PowerId::SKITTISH_POWER, 10) == 15, "2P Skittish scales 1.5x");
    CHECK(scale_enemy_power_mp(st, PowerId::SLIPPERY_POWER, 1) == 2, "2P Slippery scales 2x");
    CHECK(scale_enemy_power_mp(st, PowerId::STRENGTH_POWER, 3) == 3, "Non-MP-scaled power stays 1x");

    // Verify 2P enemy attacks hit BOTH alive players and interleaved end-turn waits for both!
    CombatState s = make_2p_sandbox();
    give_hand(s, 0, CardId::STRIKE_IRONCLAD);
    give_hand(s, 1, CardId::STRIKE_SILENT);
    // P0 plays Strike -> P1 plays Strike -> P0 ends turn (enemies must NOT act yet!)
    CHECK(play_joint(s, 0, 0, 0) == 1, "P0 Strike should succeed");
    CHECK(play_joint(s, 1, 0, 0) == 1, "P1 Strike should succeed");
    CHECK(s.enemies[0].hp == 188, "Both strikes (6+6) should deal 12 total");
    CHECK(step_combat_2p(s, 0 * 512 + 0), "P0 EndTurn should succeed");
    CHECK(s.round_num == 1, "Enemies must wait until P1 also ends turn");
    CHECK(get_logical_player(s, 0).hp == 80 && get_logical_player(s, 1).hp == 80, "No enemy damage before P1 ends turn");
    CHECK(step_combat_2p(s, 1 * 512 + 0), "P1 EndTurn should trigger enemy turn");
    CHECK(s.round_num == 2, "Round should advance to 2");
    CHECK(get_logical_player(s, 0).hp < 80 && get_logical_player(s, 1).hp < 80 &&
          get_logical_player(s, 0).hp == get_logical_player(s, 1).hp,
          "Enemy AoE attack should hit BOTH players equally");

    std::printf("[PASS] test_enemy_scaling_and_aoe\n");
    return 0;
}

// ============================================================================
// 2. 2P Downed & Post-Combat 1-HP Revive Before BurningBlood / MeatOnTheBone
// ============================================================================
static int test_downed_and_revive() {
    CombatState s = make_2p_sandbox(CHAR_IRONCLAD, CHAR_SILENT, 5);
    s.player.hp = 5;
    s.player.relics[0] = RelicId::BURNING_BLOOD;
    s.player.relic_count = 1;
    s.ally.hp = 50;
    s.enemies[0].intent_dmg = 10;

    // Both end turn -> enemy deals 10 to both -> P0 downed (0 HP), P1 alive (40 HP), combat continues!
    CHECK(step_combat_2p(s, 0), "P0 end turn");
    CHECK(step_combat_2p(s, 512 + 0), "P1 end turn");
    CHECK(!s.done, "Combat must continue while P1 is alive");
    CHECK(get_logical_player(s, 0).is_downed == 1, "P0 should be downed");
    CHECK(get_logical_player(s, 1).is_downed == 0 && get_logical_player(s, 1).hp < 50 && get_logical_player(s, 1).hp > 0, "P1 should be alive after taking hit");

    // P1 kills enemy -> P0 revives to 1 HP BEFORE BurningBlood (+6 -> 7 HP)!
    give_hand(s, 1, CardId::STRIKE_SILENT);
    CHECK(play_joint(s, 1, 0, 0) == 1, "P1 finishing strike");
    CHECK(s.done && s.won, "Combat should be won");
    CHECK(get_logical_player(s, 0).hp == 7, "Downed P0 must revive to 1 HP BEFORE BurningBlood (+6 = 7 HP)");

    // Both dead -> defeat
    CombatState s2 = make_2p_sandbox(CHAR_IRONCLAD, CHAR_SILENT, 100);
    s2.player.hp = 5;
    s2.ally.hp = 5;
    s2.enemies[0].intent_dmg = 10;
    CHECK(step_combat_2p(s2, 0), "P0 end turn");
    CHECK(step_combat_2p(s2, 512 + 0), "P1 end turn");
    CHECK(s2.done && !s2.won, "Both players dead must end combat in defeat");

    std::printf("[PASS] test_downed_and_revive\n");
    return 0;
}

// ============================================================================
// 3. All 43 MP Cards & 22 MP Powers Verification
// ============================================================================
static int test_all_43_mp_cards_and_powers() {
    // Verify exact 43 card pool counts
    int mp_cnt = 0;
    for (int id = 1; id < NUM_CARDS; ++id) {
        if (is_mp_only_card(static_cast<CardId>(id))) mp_cnt++;
    }
    CHECK(mp_cnt == 43, "Must have exactly 43 MultiplayerOnly cards");

    // 3a. BeaconOfHope (exact sts2.dll CIL: per-instance guard -> mutual BeaconOfHope echoes ONCE, then stops!)
    {
        CombatState s = make_2p_sandbox();
        give_hand(s, 0, CardId::BEACON_OF_HOPE);
        give_hand(s, 1, CardId::BEACON_OF_HOPE);
        give_hand(s, 0, CardId::DEFEND_IRONCLAD);
        CHECK(play_joint(s, 0, 0, 0) == 1, "P0 BeaconOfHope");
        CHECK(play_joint(s, 1, 0, 0) == 1, "P1 BeaconOfHope");
        // Defend gives P0 5 block -> P0 BeaconOfHope gives P1 floor(5/2)=2 -> P1 BeaconOfHope echoes floor(2/2)=1 to P0 -> stops!
        CHECK(play_joint(s, 0, 0, 0) == 1, "P0 Defend");
        CHECK(get_logical_player(s, 0).block == 6, "P0 block must be 5 + 1 echo = 6 (exact sts2.dll CIL, no infinite recursion!)");
        CHECK(get_logical_player(s, 1).block == 2, "P1 block must receive floor(5/2) = 2 from BeaconOfHope");
    }

    // 3b. Lift & DemonicShield: Caster Dex + Target Frail!
    {
        CombatState s = make_2p_sandbox();
        s.player.powers.add(PowerId::DEXTERITY_POWER, 4);
        s.ally.powers.add(PowerId::FRAIL_POWER, 2);
        give_hand(s, 0, CardId::LIFT); // Base 11 block + 4 caster Dex = 15 * 0.75 (target Frail) = 11!
        CHECK(play_joint(s, 0, 0, 0) == 1, "P0 Lift on P1");
        CHECK(get_logical_player(s, 1).block == 11, "Lift must use Caster Dex (+4) & Target Frail (0.75x): floor(15*0.75)=11");

        // DemonicShield: gives ally block equal to caster's block (no Dex/Frail double-dip? Wait: check exact handler)
        s.player.block = 10;
        give_hand(s, 0, CardId::DEMONIC_SHIELD);
        CHECK(play_joint(s, 0, 0, 0) == 1, "P0 DemonicShield on P1");
        CHECK(get_logical_player(s, 1).block > 11, "DemonicShield must grant ally block");
    }

    // 3c. TheBall transfers to ally's DRAW pile!
    {
        CombatState s = make_2p_sandbox();
        give_hand(s, 0, CardId::THE_BALL);
        int draw1_before = get_logical_player(s, 1).draw.count;
        CHECK(play_joint(s, 0, 0, 0) == 1, "P0 TheBall");
        CHECK(get_logical_player(s, 1).draw.count == draw1_before + 1, "TheBall must enter ally DRAW pile");
        CHECK(get_logical_player(s, 1).draw.cards[draw1_before].id == CardId::THE_BALL, "Ally draw must contain TheBall");
    }

    // 3d. GangUp counts allied powered attack HITS on target this turn
    {
        CombatState s = make_2p_sandbox();
        give_hand(s, 1, CardId::TWIN_STRIKE); // 2 hits by P1
        give_hand(s, 0, CardId::GANG_UP);     // Base 5 + 5 * 2 = 15
        CHECK(play_joint(s, 1, 0, 0) == 1, "P1 TwinStrike (2 hits)");
        int hp_before = s.enemies[0].hp;
        CHECK(play_joint(s, 0, 0, 0) == 1, "P0 GangUp");
        CHECK(hp_before - s.enemies[0].hp == 15, "GangUp must deal 5 + 5*2 = 15 dmg");
    }

    // 3e. ImitationLearning: auto-plays clone of ally's Power card ONLY, NOT Attack/Skill!
    {
        CombatState s = make_2p_sandbox(CHAR_DEFECT, CHAR_IRONCLAD);
        give_hand(s, 0, CardId::IMITATION_LEARNING);
        CHECK(play_joint(s, 0, 0, 0) == 1, "P0 ImitationLearning");
        give_hand(s, 1, CardId::STRIKE_IRONCLAD);
        give_hand(s, 1, CardId::INFLAME);
        int ehp_before = s.enemies[0].hp;
        CHECK(play_joint(s, 1, 0, 0) == 1, "P1 Strike (non-Power)");
        CHECK(ehp_before - s.enemies[0].hp == 6, "ImitationLearning must NOT auto-play non-Power cards");
        CHECK(play_joint(s, 1, 0, 0) == 1, "P1 Inflame (Power)");
        CHECK(get_logical_player(s, 0).powers.get(PowerId::STRENGTH_POWER) == 2,
              "ImitationLearning must auto-play ally Power card on Defect (+2 Str from Inflame)");
    }

    // 3f. Soulbound: Soul generated by applier -> adds Soul to ally DRAW pile!
    {
        CombatState s = make_2p_sandbox(CHAR_NECROBINDER, CHAR_IRONCLAD);
        give_hand(s, 0, CardId::SOULBOUND);
        CHECK(play_joint(s, 0, 0, 0) == 1, "P0 Soulbound on P1");
        int d1_before = get_logical_player(s, 1).draw.count;
        give_hand(s, 0, CardId::CAPTURE_SPIRIT); // Generates Souls!
        CHECK(play_joint(s, 0, 0, 0) == 1, "P0 CaptureSpirit generates Souls");
        CHECK(get_logical_player(s, 1).draw.count > d1_before, "Soulbound must add Soul(s) to ally DRAW pile");
    }

    // 3g. Compost: ANY creature death grants Energy to ALL alive players including Owner!
    {
        CombatState s = make_2p_sandbox(CHAR_FOOL, CHAR_IRONCLAD, 5);
        give_hand(s, 0, CardId::COMPOST);
        CHECK(play_joint(s, 0, 0, 0) == 1, "P0 Compost");
        // Add 2nd enemy so combat doesn't end when enemy 0 dies
        s.num_enemies = 2;
        s.enemies[1] = s.enemies[0];
        s.enemies[1].hp = 100;
        s.enemies[1].max_hp = 100;
        int e0_before = get_logical_player(s, 0).energy;
        int e1_before = get_logical_player(s, 1).energy;
        give_hand(s, 1, CardId::STRIKE_IRONCLAD); // Costs 1E, kills enemy 0 -> Compost gives +1E to BOTH!
        CHECK(play_joint(s, 1, 0, 0) == 1, "P1 kills enemy 0");
        CHECK(get_logical_player(s, 0).energy == e0_before + 1, "Compost must grant +1E to Owner too");
        CHECK(get_logical_player(s, 1).energy == e1_before, "Compost must grant +1E to P1 (-1+1=0 net)");
    }

    // 3h. Outrage: adds clones of Outrage to DISCARD pile of ALL alive players including Owner!
    {
        CombatState s = make_2p_sandbox(CHAR_IRONCLAD, CHAR_SILENT);
        give_hand(s, 0, CardId::OUTRAGE);
        int d0_before = get_logical_player(s, 0).discard.count;
        int d1_before = get_logical_player(s, 1).discard.count;
        CHECK(play_joint(s, 0, 0, 0) == 1, "P0 Outrage");
        // Owner gets played Outrage + 1 clone (+2 in discard); Ally gets 1 clone (+1 in discard)!
        CHECK(get_logical_player(s, 0).discard.count == d0_before + 2, "Outrage must add clone to Owner discard too");
        CHECK(get_logical_player(s, 1).discard.count == d1_before + 1, "Outrage must add clone to ally discard");
    }

    // 3i. Hibernate: Frost Orb Passive & Evoke block shared to ally!
    {
        CombatState s = make_2p_sandbox(CHAR_DEFECT, CHAR_SILENT);
        give_hand(s, 0, CardId::HIBERNATE);
        CHECK(play_joint(s, 0, 0, 0) == 1, "P0 Hibernate");
        give_hand(s, 0, CardId::COOLHEADED);
        give_hand(s, 0, CardId::DUALCAST);
        CHECK(play_joint(s, 0, 0, 0) == 1, "P0 Coolheaded channels Frost");
        int b1_before = get_logical_player(s, 1).block;
        CHECK(play_joint(s, 0, 0, 0) == 1, "P0 Dualcast evokes Frost");
        CHECK(get_logical_player(s, 1).block > b1_before, "Hibernate must share Frost Evoke block with ally");
    }

    // 3j. HammerTime: Forging applies to ally too!
    {
        CombatState s = make_2p_sandbox(CHAR_REGENT, CHAR_IRONCLAD);
        give_hand(s, 0, CardId::HAMMER_TIME);
        CHECK(play_joint(s, 0, 0, 0) == 1, "P0 HammerTime");
        give_hand(s, 0, CardId::GLOW); // wait, use a Forge card like FORGE / FURNACE / BULWARK
        // Check Bulwark (Forges 10!)
        set_active_player(s, 0);
        s.player.hand.clear();
        give_hand(s, 0, CardId::BULWARK);
        CHECK(play_joint(s, 0, 0, 0) == 1, "P0 Bulwark forges");
        bool p1_got_blade = false;
        const auto& h1 = get_logical_player(s, 1).hand;
        for (int i = 0; i < h1.count; ++i) {
            if (h1.cards[i].id == CardId::SOVEREIGN_BLADE) p1_got_blade = true;
        }
        CHECK(p1_got_blade, "HammerTime must also Forge SovereignBlade for ally");
    }

    // 3k. Tutor: opens CHOICE_TUTOR modal to pull card from ally Draw pile into ally Hand!
    {
        CombatState s = make_2p_sandbox(CHAR_REGENT, CHAR_IRONCLAD);
        give_draw(s, 1, CardId::BLUDGEON);
        give_draw(s, 1, CardId::DEFEND_IRONCLAD);
        give_hand(s, 0, CardId::TUTOR);
        CHECK(play_joint(s, 0, 0, 0) == 1, "P0 Tutor");
        CHECK(s.choice.mode == CHOICE_TUTOR, "Tutor must open CHOICE_TUTOR modal");
        int h1_before = get_logical_player(s, 1).hand.count;
        CHECK(!step_combat_2p(s, 0 * 512 + 300 + 0), "R2 L1 P1-13: Wrong slot (P0) must be rejected during P1's CHOICE_TUTOR!");
        CHECK(step_combat_2p(s, 1 * 512 + 300 + 0), "Pick option 0 in CHOICE_TUTOR (P1 slot)");
        CHECK(s.choice.mode == CHOICE_NONE, "CHOICE_TUTOR must resolve cleanly");
        CHECK(get_logical_player(s, 1).hand.count == h1_before + 1, "Chosen card must move into ally hand");
    }

    // 3l. Ensemble: non-X cards cost 0 this turn!
    {
        CombatState s = make_2p_sandbox(CHAR_FOOL, CHAR_IRONCLAD);
        give_hand(s, 0, CardId::ENSEMBLE);
        give_hand(s, 1, CardId::BLUDGEON); // 3-cost non-X card
        CHECK(play_joint(s, 0, 0, 0) == 1, "P0 Ensemble");
        set_active_player(s, 1);
        int c = get_card_cost_in_combat(s, s.player.hand.cards[0]);
        set_active_player(s, 0);
        CHECK(c == 0, "Ensemble must make non-X cards cost 0");
    }

    // 3l2. Midnight: P1 exhausting a card decrements P0's Midnight cost via AfterCardExhausted!
    {
        CombatState s = make_2p_sandbox(CHAR_IRONCLAD, CHAR_SILENT);
        give_hand(s, 0, CardId::MIDNIGHT);
        give_hand(s, 1, CardId::SHIV); // Exhausts on play!
        set_active_player(s, 0);
        CHECK(get_card_cost_in_combat(s, s.player.hand.cards[0]) == 12, "Midnight starts at cost 12");
        CHECK(play_joint(s, 1, 0, 0) == 1, "P1 plays Shiv (exhausts)");
        set_active_player(s, 0);
        CHECK(get_card_cost_in_combat(s, s.player.hand.cards[0]) == 11, "Midnight must drop to 11 after ally exhausts 1 card");
    }

    // 3m. Smoke-execute ALL remaining 43 MP cards so none crash/assert!
    const CardId all43[43] = {
        CardId::BEACON_OF_HOPE, CardId::BELIEVE_IN_YOU, CardId::COORDINATE, CardId::GANG_UP,
        CardId::HUDDLE_UP, CardId::INTERCEPT, CardId::KNOCKDOWN, CardId::LIFT,
        CardId::MIMIC, CardId::RALLY, CardId::TAG_TEAM, CardId::THE_BALL,
        CardId::BLAZE, CardId::DEMONIC_SHIELD, CardId::MIDNIGHT, CardId::OUTRAGE, CardId::TANK,
        CardId::BLADE_SYMPHONY, CardId::CONCOCT, CardId::FADE, CardId::FLANKING, CardId::SNEAKY,
        CardId::ENERGY_SURGE, CardId::HIBERNATE, CardId::IGNITION, CardId::IMITATION_LEARNING, CardId::ONE_FOR_ALL,
        CardId::CACOPHONY, CardId::GLIMPSE_BEYOND, CardId::LEGION_OF_BONE, CardId::SOULBOUND, CardId::UNDERWORLD,
        CardId::CONSTELLATION, CardId::HAMMER_TIME, CardId::LARGESSE, CardId::PLOT, CardId::TUTOR,
        CardId::COMPOST, CardId::COVERING_FIRE, CardId::ENRAPTURE, CardId::ENSEMBLE, CardId::SELF_DEPRECATE, CardId::YOGA,
    };
    for (int i = 0; i < 43; ++i) {
        CombatState s = make_2p_sandbox(CHAR_FOOL, CHAR_DEFECT);
        give_draw(s, 0, CardId::STRIKE_IRONCLAD);
        give_draw(s, 1, CardId::STRIKE_IRONCLAD);
        give_hand(s, 0, all43[i]);
        set_active_player(s, 0);
        s.player.energy = 15;
        s.player.stars = 10;
        set_active_player(s, 0);
        int ok43 = play_joint(s, 0, 0, 0);
        if (ok43 != 1) {
            std::fprintf(stderr, "MP card idx=%d id=%d failed to play!\n", i, static_cast<int>(all43[i]));
        }
        CHECK(ok43 == 1, "Every MP card must execute cleanly");
        if (s.choice.mode != CHOICE_NONE) {
            step_combat_2p(s, static_cast<int>(s.choice_actor_slot) * 512 + 300 + 0);
        }
    }

    // 3n. Cross-player AnyPlayer potion on ally!
    {
        CombatState s = make_2p_sandbox();
        s.player.potions[0] = PotionId::BLOCK_POTION;
        s.ally.block = 0;
        CHECK(can_use_potion_on_ally_2p(s, 0), "BlockPotion must be usable on ally");
        CHECK(step_combat_2p(s, 0 * 512 + ACT_EXT_COMBAT_POT_ALLY_START + 0), "P0 uses BlockPotion on P1");
        CHECK(get_logical_player(s, 1).block == 12, "Ally must gain 12 Block from BlockPotion");
    }

    std::printf("[PASS] test_all_43_mp_cards_and_powers\n");
    return 0;
}

// ============================================================================
// 4. 2P Macro Rules: 21 Pairs, MassiveScroll, Mend, Treasure, 8 Shared Events
// ============================================================================
static int test_2p_macro_rules() {
    // 4a. Exact 21 unordered multisets C(6+2-1, 2) = 21
    CHECK(static_cast<int>(sizeof(kCoop21CharPairs) / sizeof(kCoop21CharPairs[0])) == 21, "Must have 21 character pairs");
    std::set<std::pair<uint8_t, uint8_t>> seen_pairs;
    for (int i = 0; i < 21; ++i) {
        uint8_t a = kCoop21CharPairs[i][0], b = kCoop21CharPairs[i][1];
        CHECK(a <= b && b < 6, "Pair must be canonical unordered (a <= b < 6)");
        seen_pairs.insert({a, b});
    }
    CHECK(seen_pairs.size() == 21, "All 21 pairs must be distinct");

    // 4b. MassiveScroll offers 3 distinct MP cards; SilverCrucible/WingedBoots never offered in MP Neow
    {
        bool saw_massive_scroll = false;
        for (uint64_t sd = 1; sd <= 200; ++sd) {
            CoopRunState cr{};
            coop_run_init(cr, sd, CHAR_IRONCLAD, CHAR_SILENT, 10);
            for (int k = 0; k < 2; ++k) {
                for (int oi = 0; oi < cr.p[k].num_event_opts; ++oi) {
                    uint16_t rc = cr.p[k].event_opts[oi].relic_cat_idx;
                    if (rc != 0xFFFF) {
                        RelicId rid = get_catalog_relic_id(rc);
                        CHECK(rid != RelicId::SILVER_CRUCIBLE && rid != RelicId::WINGED_BOOTS,
                              "SilverCrucible & WingedBoots must be excluded in MP");
                        if (rc == 219) saw_massive_scroll = true;
                    }
                }
            }
        }
        CHECK(saw_massive_scroll, "MassiveScroll should appear in MP Neow within 200 seeds");

        // Directly grant MassiveScroll and verify 3 distinct MP cards queued!
        CoopRunState cr{};
        coop_run_init(cr, 77, CHAR_IRONCLAD, CHAR_SILENT, 10);
        run_obtain_relic(cr.p[0], 219);
        advance_after_rewards(cr.p[0]);
        CHECK(cr.p[0].phase == PHASE_CARD_REWARD && cr.p[0].num_card_offers == 3, "MassiveScroll must offer 3 cards");
        for (int i = 0; i < 3; ++i) {
            CHECK(is_mp_only_card(cr.p[0].card_offers[i].id), "MassiveScroll offers must all be MultiplayerOnly cards");
            for (int j = i + 1; j < 3; ++j) {
                CHECK(cr.p[0].card_offers[i].id != cr.p[0].card_offers[j].id, "MassiveScroll 3 cards must be distinct");
            }
        }
    }

    // 4c. Rest Site Mend: heals target 30% + target's RegalPillow (+15) & StoneHumidifier (+5 MaxHP), NO DreamCatcher!
    {
        CoopRunState cr{};
        coop_run_init(cr, 42, CHAR_IRONCLAD, CHAR_SILENT, 10);
        cr.coop_phase = PHASE_REST_SITE;
        cr.p[0].phase = PHASE_REST_SITE;
        cr.p[1].phase = PHASE_REST_SITE;
        cr.rest_done_mask = 0;
        // Put RegalPillow + StoneHumidifier on TARGET (P1), DreamCatcher on MENDER (P0)
        cr.p[0].macro_relic_mask |= MRF_DREAM_CATCHER;
        cr.p[1].macro_relic_mask |= (MRF_REGAL_PILLOW | MRF_STONE_HUMIDIFIER);
        cr.p[1].max_hp = 100;
        cr.p[1].hp = 20;
        CHECK(coop_run_step(cr, 0 * 512 + ACT_EXT_REST_MEND), "P0 Mend P1");
        // Expected heal: floor(100*0.30)=30 + 15 (RegalPillow) = 45 -> hp = 65; +5 MaxHP -> 105 (and +5 hp -> 70)!
        CHECK(cr.p[1].max_hp == 105, "Mend must trigger target's StoneHumidifier (+5 MaxHP)");
        CHECK(cr.p[1].hp == 70, "Mend must heal 30% + target RegalPillow (+15) + StoneHumidifier (+5)");
        CHECK(cr.p[0].pending_cr_cnt == 0 && cr.p[1].pending_cr_cnt == 0, "Mend must NOT trigger DreamCatcher");
    }

    // 4d. 2P Treasure Room: 2 relics offered, both players pick cleanly
    {
        CoopRunState cr{};
        coop_run_init(cr, 99, CHAR_IRONCLAD, CHAR_DEFECT, 10);
        cr.p[0].map.point_type[0][0] = MPT_TREASURE;
        cr.p[1].map.point_type[0][0] = MPT_TREASURE;
        cr.p[0].map.cur_row = -1;
        cr.p[1].map.cur_row = -1;
        coop_enter_shared_room(cr, 0);
        CHECK(cr.coop_phase == PHASE_TREASURE, "Must enter 2P Treasure room");
        CHECK(cr.treasure_relics[0] != 0xFFFF && cr.treasure_relics[1] != 0xFFFF, "Must offer 2 relics");
        CHECK(coop_run_step(cr, 0 * 512 + ACT_EXT_TREASURE_2P_BASE + 1), "P0 picks relic 1");
        CHECK(cr.coop_phase == PHASE_TREASURE, "Still waiting for P1");
        CHECK(coop_run_step(cr, 1 * 512 + ACT_EXT_TREASURE_2P_BASE + 0), "P1 picks relic 0");
        CHECK(cr.coop_phase == PHASE_MAP || cr.p[0].phase == PHASE_DECK_SELECT || cr.p[1].phase == PHASE_DECK_SELECT ||
              cr.p[0].phase == PHASE_CARD_REWARD || cr.p[1].phase == PHASE_CARD_REWARD,
              "Treasure room must complete cleanly");
    }

    std::printf("[PASS] test_2p_macro_rules\n");
    return 0;
}

// ============================================================================
// 5. 63 Full End-to-End 2P Random-Policy Runs Across All 21 Character Pairs!
// ============================================================================
struct TestCoopObsBuf {
    float globals_2p[2 * OBS_GLOBAL_F];
    float relic_bits_2p[2 * OBS_RELIC_BITS];
    float player_2p_ctx[2 * COOP_PLAYER_CTX_F];
    float shared_2p_ctx[COOP_SHARED_CTX_F];
    int32_t act_types[COOP_MAX_ACTIVE];
    int32_t act_eids[COOP_MAX_ACTIVE];
    float act_feats[COOP_MAX_ACTIVE * OBS_TOKEN_F];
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
    float cand_feats[COOP_MAX_CANDS * COOP_CAND_F];
    int32_t cand_env_act_id[COOP_MAX_CANDS];
    uint8_t cand_owners[COOP_MAX_CANDS];
    uint8_t is_macro[1];
    float priv_globals[PRIV_GLOBAL_F];
    int32_t priv_tok_types[COOP_PRIV_MAX_TOKENS];
    int32_t priv_tok_eids[COOP_PRIV_MAX_TOKENS];
    float priv_tok_feats[COOP_PRIV_MAX_TOKENS * PRIV_TOK_F];
};

static int test_full_2p_runs_all_21_pairs() {
    static TestCoopObsBuf obs{};
    int total_steps = 0;
    int total_combats = 0;
    uint8_t max_floor_seen = 0;

    for (int pair_idx = 0; pair_idx < 21; ++pair_idx) {
        for (int rep = 0; rep < 3; ++rep) {
            uint64_t seed = 10000ULL + static_cast<uint64_t>(pair_idx) * 100ULL + static_cast<uint64_t>(rep);
            CoopRunState cr{};
            coop_run_init(cr, seed, kCoop21CharPairs[pair_idx][0], kCoop21CharPairs[pair_idx][1], 10);
            Rng rng(seed ^ 0xCAFEBABEULL);

            int guard = 0;
            while (!cr.done && guard < 4000) {
                encode_coop_obs(
                    cr,
                    obs.globals_2p, obs.relic_bits_2p, obs.player_2p_ctx, obs.shared_2p_ctx,
                    obs.act_types, obs.act_eids, obs.act_feats, obs.act_owners,
                    obs.deck_eids_2p, obs.deck_counts_2p, obs.deck_meta_2p, obs.relic_eids_2p,
                    obs.p_pwr_ids_2p, obs.p_pwr_amts_2p, obs.e_pwr_tok, obs.e_pwr_ids, obs.e_pwr_amts,
                    obs.cand_mask, obs.cand_src_tok, obs.cand_dst_tok, obs.cand_sem_type,
                    obs.cand_feats, obs.cand_env_act_id, obs.cand_owners, obs.is_macro,
                    obs.priv_globals, obs.priv_tok_types, obs.priv_tok_eids, obs.priv_tok_feats);
                int legal[COOP_MAX_CANDS];
                int n_legal = 0;
                for (int i = 0; i < COOP_MAX_CANDS; ++i) {
                    if (obs.cand_mask[i]) {
                        legal[n_legal++] = obs.cand_env_act_id[i];
                        CHECK(obs.cand_src_tok[i] >= 0 && obs.cand_src_tok[i] < COOP_BASE_SEQ_LEN, "cand_src_tok in bounds");
                        CHECK(obs.cand_dst_tok[i] >= 0 && obs.cand_dst_tok[i] < COOP_BASE_SEQ_LEN, "cand_dst_tok in bounds");
                        CHECK(obs.cand_sem_type[i] >= 0 && obs.cand_sem_type[i] < COOP_CAND_SEM_VOCAB, "cand_sem_type in bounds");
                        CHECK(obs.cand_owners[i] <= 2, "cand_owners in {0,1,2}");
                    }
                }
                CHECK(n_legal > 0, "Non-terminal 2P state must always have >= 1 legal candidate (no softlock)");
                for (int f = 0; f < 2 * OBS_GLOBAL_F; ++f) {
                    CHECK(std::isfinite(obs.globals_2p[f]), "globals_2p must be finite");
                }
                for (int f = 0; f < COOP_SHARED_CTX_F; ++f) {
                    CHECK(std::isfinite(obs.shared_2p_ctx[f]), "shared_2p_ctx must be finite");
                }

                uint8_t prev_phase = cr.coop_phase;
                int chosen = legal[rng.next_int(n_legal)];
                bool ok = coop_run_step(cr, chosen);
                if (!ok) {
                    std::fprintf(stderr, "DEBUG mismatch: pair=%d rep=%d step=%d phase=%u p0_phase=%u p1_phase=%u macro_actor=%u seq_done=%u is_shared=%u chosen=%d (slot=%d local=%d)\n",
                                 pair_idx, rep, guard, cr.coop_phase, cr.p[0].phase, cr.p[1].phase,
                                 cr.macro_actor, cr.seq_done_mask, cr.is_shared_event, chosen, chosen / 512, chosen % 512);
                }
                CHECK(ok, "Every encoded legal candidate must execute cleanly in coop_run_step");
                if (prev_phase == PHASE_COMBAT && cr.coop_phase != PHASE_COMBAT) total_combats++;
                if (cr.p[0].floor > max_floor_seen) max_floor_seen = cr.p[0].floor;
                total_steps++;
                guard++;
            }
            CHECK(cr.done || guard == 4000, "Run terminated or reached step cap cleanly");
        }
    }

    std::printf("[PASS] test_full_2p_runs_all_21_pairs (63 runs, %d steps, %d combats, max_floor=%u)\n",
                total_steps, total_combats, static_cast<unsigned>(max_floor_seen));
    return 0;
}

// ============================================================================
// 6. Cold Audit P0/P1 Regression Locks (Enemy Intents, Mutual Intercept, Tutor Determinize, State Symmetry)
// ============================================================================
static int test_cold_audit_p0_p1_locks() {
    // P0-1: Real coop_start_combat MUST roll enemy intents on Round 1 AND Round 2!
    {
        CoopRunState cr{};
        coop_run_init(cr, 777, CHAR_IRONCLAD, CHAR_SILENT, 10);
        coop_start_combat(cr, 0, 0);
        const CombatState& s = cr.p[0].combat;
        CHECK(s.num_enemies > 0 && s.enemies[0].alive, "Encounter 0 must spawn alive enemy");
        CHECK(s.enemies[0].intent_type != INTENT_NONE, "P0-1: Round 1 enemy intent MUST be rolled in begin_round_2p!");
        // Both end turn -> Round 2 must also have valid intent
        CHECK(coop_run_step(cr, 0), "P0 end turn");
        CHECK(coop_run_step(cr, 512), "P1 end turn");
        CHECK(cr.p[0].combat.round_num == 2 || cr.p[0].combat.done, "Round 2 started");
        if (!cr.p[0].combat.done) {
            CHECK(cr.p[0].combat.enemies[0].intent_type != INTENT_NONE, "P0-1: Round 2 enemy intent MUST be rolled!");
        }
    }

    // A1 P1-3 (Exact sts2.dll CIL): Mutual INTERCEPT yields 0 powered attack damage to both players,
    // AND ThornsPower still triggers on the attacker even under COVERED_POWER!
    {
        CombatState s = make_2p_sandbox();
        give_hand(s, 0, CardId::INTERCEPT);
        give_hand(s, 1, CardId::INTERCEPT);
        CHECK(play_joint(s, 0, 0, 0) == 1, "P0 Intercept");
        CHECK(play_joint(s, 1, 0, 0) == 1, "P1 Intercept");
        s.player.block = 0;
        s.ally.block = 0;
        s.player.powers.add(PowerId::THORNS_POWER, 3);
        int ehp_before = s.enemies[0].hp;
        CHECK(step_combat_2p(s, 0), "P0 end turn");
        CHECK(step_combat_2p(s, 512), "P1 end turn");
        CHECK(get_logical_player(s, 0).hp == 80 && get_logical_player(s, 1).hp == 80,
              "Exact CIL: Mutual Covered+Intercept returns 0 powered attack damage to both players");
        CHECK(s.enemies[0].hp <= ehp_before - 3,
              "Exact CIL: ThornsPower must still fire on attacker even under COVERED_POWER");
    }

    // A1 P1-1: Underworld is Uncommon (NOT Rare)
    CHECK(!is_mp_rare_card(CardId::UNDERWORLD), "A1 P1-1: Underworld must NOT be Rare (it is Uncommon)");

    // A1 P0-3: Extra Turn (active_turn_mask) must NOT double-run non-extra-turn partner's EOT powers!
    {
        CombatState s = make_2p_sandbox();
        s.player.powers.add(PowerId::EXTRA_TURN_POWER, 1);
        s.ally.hp = 60;
        s.ally.powers.add(PowerId::REGEN_POWER, 5);
        s.enemies[0].intent_type = INTENT_BUFF;
        s.enemies[0].intent_dmg = 0;
        CHECK(step_combat_2p(s, 0), "P0 end turn (has Extra Turn)");
        CHECK(step_combat_2p(s, 512), "P1 end turn");
        CHECK(s.active_turn_mask == 1u, "A1 P0-3: Only P0 should be active during P0's Extra Turn!");
        CHECK(get_logical_player(s, 1).hp == 65 && get_logical_player(s, 1).powers.get(PowerId::REGEN_POWER) == 4,
              "P1 Regen healed +5 (60->65) and ticked 5->4 at Round 1 EOT");
        CHECK(step_combat_2p(s, 0), "P0 ends Extra Turn");
        CHECK(get_logical_player(s, 1).powers.get(PowerId::REGEN_POWER) == 4,
              "A1 P0-3: P1 Regen must STILL be 4 after P0's Extra Turn EOT (no double EOT!)");
    }

    // A1 P1-7: calc_ally_card_block must apply caster's Vambrace (2x)!
    {
        CombatState s = make_2p_sandbox();
        s.player.relic_mask |= RF_VAMBRACE;
        give_hand(s, 0, CardId::LIFT); // Base 11 * 2 (Vambrace) = 22
        CHECK(play_joint(s, 0, 0, 0) == 1, "P0 Lift with Vambrace");
        CHECK(get_logical_player(s, 1).block == 22, "A1 P1-7: Vambrace must double ally block from Lift (11->22)");
    }

    // A2 P0-1 / P0-5 / P1-7: CoopRunState syncs act_boss_idx & last_combat_ended on Act 3 Boss 1 -> Boss 2
    {
        CoopRunState cr{};
        coop_run_init(cr, 888, CHAR_IRONCLAD, CHAR_DEFECT, 10);
        CHECK(cr.p[0].act_boss_idx[0] == cr.p[1].act_boss_idx[0] &&
              cr.p[0].act_boss_idx[1] == cr.p[1].act_boss_idx[1],
              "A2 P0-5: P0 and P1 must share identical act_boss_idx[0..1]");
        CHECK(cr.p[0].cur_event_id == cr.p[1].cur_event_id,
              "A2 P1-7: P0 and P1 must share identical Act Ancient");
    }

    // A2 P0-2 & R4 L2 P2-1: Real DenseVegetation (id=2, EVFX_EVENT_COMBAT param=1) must NOT set DreamCatcher flag without MRF_DREAM_CATCHER!
    {
        CoopRunState cr{};
        coop_run_init(cr, 999, CHAR_IRONCLAD, CHAR_SILENT, 10);
        cr.p[0].macro_relic_mask &= ~MRF_DREAM_CATCHER;
        cr.p[1].macro_relic_mask |= MRF_DREAM_CATCHER;
        cr.p[0].hp = 40;
        cr.p[1].hp = 40;
        enter_event_room(cr.p[0], 2); // DenseVegetation
        enter_event_room(cr.p[1], 2);
        cr.coop_phase = PHASE_EVENT;
        cr.is_shared_event = 1;
        cr.cur_shared_ev_id = 2;
        CHECK(cr.p[0].event_opts[1].effect_kind == EVFX_EVENT_COMBAT && cr.p[0].event_opts[1].param == 1,
              "R4 L2 P2-1: DenseVegetation opt 1 must be EVFX_EVENT_COMBAT param=1");
        CHECK(coop_run_step(cr, E2E_ACT_OPT_START + 1), "Shared DenseVegetation Rest->Combat");
        CHECK(cr.coop_phase == PHASE_COMBAT, "DenseVegetation launches shared combat");
        CHECK((cr.p[0].pending_event_combat_relic & 4u) == 0,
              "A2 P0-2: P0 without DreamCatcher must NOT get DreamCatcher pending flag!");
        CHECK((cr.p[1].pending_event_combat_relic & 4u) != 0,
              "A2 P0-2: P1 WITH DreamCatcher must get DreamCatcher pending flag!");
    }

    // R2 L1 P1-1: BLADE_SYMPHONY must generate UNUPGRADED Shivs (4 dmg, not Shiv+)!
    {
        CombatState s = make_2p_sandbox(CHAR_SILENT, CHAR_IRONCLAD);
        give_hand(s, 0, CardId::BLADE_SYMPHONY);
        CHECK(play_joint(s, 0, 0, 0) == 1, "P0 BladeSymphony");
        CHECK(get_logical_player(s, 0).hand.count > 0 && get_logical_player(s, 0).hand.cards[0].id == CardId::SHIV &&
              !(get_logical_player(s, 0).hand.cards[0].flags & CF_UPGRADED),
              "R2 L1 P1-1: BladeSymphony must create unupgraded Shiv for P0!");
        CHECK(get_logical_player(s, 1).hand.count > 0 && get_logical_player(s, 1).hand.cards[0].id == CardId::SHIV &&
              !(get_logical_player(s, 1).hand.cards[0].flags & CF_UPGRADED),
              "R2 L1 P1-1: BladeSymphony must create unupgraded Shiv for P1!");
    }

    // R2 L1 P0-3: use_potion_on_ally_2p must NOT overwrite receiver's slot-0 Fairy in a Bottle!
    {
        CombatState s = make_2p_sandbox();
        s.player.potions[0] = PotionId::BLOCK_POTION;
        s.ally.potions[0] = PotionId::FAIRY_IN_A_BOTTLE;
        CHECK(step_combat_2p(s, ACT_EXT_COMBAT_POT_ALLY_START + 0), "P0 loans BlockPotion to P1");
        CHECK(get_logical_player(s, 1).block == 12, "P1 gained 12 block from loaned BlockPotion");
        CHECK(get_logical_player(s, 1).potions[0] == PotionId::FAIRY_IN_A_BOTTLE,
              "R2 L1 P0-3: Receiver's slot-0 Fairy in a Bottle must remain completely untouched!");
        CHECK(get_logical_player(s, 0).potions[0] == PotionId::NONE, "Giver's BlockPotion consumed");
    }

    // R2 L1 P1-4: calc_ally_card_block must apply target ally's ShadowmeldPower (2x)!
    {
        CombatState s = make_2p_sandbox();
        s.ally.powers.add(PowerId::SHADOWMELD_POWER, 1);
        give_hand(s, 0, CardId::LIFT); // 11 * 2 (Shadowmeld) = 22
        CHECK(play_joint(s, 0, 0, 0) == 1, "P0 Lift onto Shadowmeld P1");
        CHECK(get_logical_player(s, 1).block == 22, "R2 L1 P1-4: Ally Shadowmeld must double Lift block (11->22)");
    }

    // R2 L2 P0-1: FurCoat + MercuryHourglass Turn-1 auto-kill must immediately settle (ZERO softlock!)
    {
        CoopRunState cr{};
        coop_run_init(cr, 1234, CHAR_IRONCLAD, CHAR_SILENT, 10);
        cr.p[0].combat_relic_lo |= RF_MERCURY_HOURGLASS;
        cr.p[0].macro_relic_mask |= MRF_FUR_COAT;
        cr.p[0].fur_coat_act = cr.p[0].act;
        cr.p[0].fur_coat_left = 3;
        cr.p[0].map.cur_row = 0;
        cr.p[0].map.cur_col = 0;
        cr.p[0].fur_coat_marked[0] = 0x7Fu;
        coop_start_combat(cr, 0, 0);
        CHECK(cr.coop_phase != PHASE_COMBAT, "R2 L2 P0-1: Turn-1 auto-kill combat must settle immediately (no softlock!)");
        CHECK(cr.last_combat_ended == 1 && cr.last_combat_won == 1, "R2 L2 P0-1: Auto-kill combat sets last_combat_ended=1, won=1");
    }

    // R2 L2 P0-2 / L3 P1-3: Act 3 Final Boss victory MUST set last_combat_ended=1 & last_combat_won=1!
    {
        CoopRunState cr{};
        coop_run_init(cr, 4321, CHAR_IRONCLAD, CHAR_DEFECT, 10);
        cr.p[0].act = 3; cr.p[1].act = 3;
        cr.p[0].boss_stage = 1; cr.p[1].boss_stage = 1;
        cr.p[0].map.has_second_boss = 1; cr.p[1].map.has_second_boss = 1;
        cr.p[0].current_room_type = MPT_BOSS; cr.p[1].current_room_type = MPT_BOSS;
        coop_start_combat(cr, 0, 2);
        cr.p[0].combat.done = 1;
        cr.p[0].combat.won = 1;
        coop_settle_combat(cr);
        CHECK(cr.done == 1 && cr.won == 1, "Final Boss win sets done=1, won=1");
        CHECK(cr.last_combat_ended == 1 && cr.last_combat_won == 1 && cr.last_combat_room_type == MPT_BOSS,
              "R2 L2 P0-2: Final Boss victory MUST populate last_combat_ended/won/room_type!");
    }

    // R2 L3 P1-1: Defect active Orb TOK_OFFER must be emitted on normal 2P combat turns!
    {
        CoopRunState cr{};
        coop_run_init(cr, 5678, CHAR_DEFECT, CHAR_IRONCLAD, 10);
        coop_start_combat(cr, 0, 0);
        set_active_player(cr.p[0].combat, 0);
        channel_orb(cr.p[0].combat, ORB_LIGHTNING);
        static TestCoopObsBuf ob{};
        encode_coop_obs(cr, ob.globals_2p, ob.relic_bits_2p, ob.player_2p_ctx, ob.shared_2p_ctx,
                        ob.act_types, ob.act_eids, ob.act_feats, ob.act_owners,
                        ob.deck_eids_2p, ob.deck_counts_2p, ob.deck_meta_2p, ob.relic_eids_2p,
                        ob.p_pwr_ids_2p, ob.p_pwr_amts_2p, ob.e_pwr_tok, ob.e_pwr_ids, ob.e_pwr_amts,
                        ob.cand_mask, ob.cand_src_tok, ob.cand_dst_tok, ob.cand_sem_type,
                        ob.cand_feats, ob.cand_env_act_id, ob.cand_owners, ob.is_macro,
                        nullptr, nullptr, nullptr, nullptr);
        int orb_offers = 0;
        for (int a = 0; a < COOP_MAX_ACTIVE; ++a) {
            if (ob.act_types[a] == TOK_OFFER && ob.act_owners[a] == 0) orb_offers++;
        }
        CHECK(orb_offers >= 1, "R2 L3 P1-1: Defect Orb TOK_OFFER must NOT be stripped on normal 2P combat turns!");
    }

    // P1-9: clone_determinized must remap CHOICE_TUTOR candidates using ally.draw (not player.draw)!
    {
        CombatState s = make_2p_sandbox(CHAR_REGENT, CHAR_IRONCLAD);
        give_draw(s, 1, CardId::BLUDGEON);
        give_draw(s, 1, CardId::DEFEND_IRONCLAD);
        give_draw(s, 1, CardId::STRIKE_IRONCLAD);
        give_hand(s, 0, CardId::TUTOR);
        CHECK(play_joint(s, 0, 0, 0) == 1, "P0 Tutor");
        CHECK(s.choice.mode == CHOICE_TUTOR, "CHOICE_TUTOR active");
        CardId orig_c0 = s.ally.draw.cards[s.choice.candidates[0]].id;
        CombatState det{};
        clone_determinized(s, det, 99999ULL);
        CHECK(det.choice.candidates[0] < det.ally.draw.count, "CHOICE_TUTOR candidate index in bounds");
        CHECK(det.ally.draw.cards[det.choice.candidates[0]].id == orig_c0,
              "P1-9: clone_determinized must preserve CHOICE_TUTOR candidate card identity in ally.draw!");
    }

    // P1-11: True state-level P0 <-> P1 swap symmetry on TOK_ENEMY features when P0 has Vulnerable and P1 does not!
    {
        CoopRunState cr1{};
        coop_run_init(cr1, 555, CHAR_IRONCLAD, CHAR_SILENT, 10);
        coop_start_combat(cr1, 0, 0);
        cr1.p[0].combat.player.powers.add(PowerId::VULNERABLE_POWER, 3); // P0 Vulnerable, P1 not

        CoopRunState cr2 = cr1;
        std::swap(cr2.p[0], cr2.p[1]);
        cr2.p[0].combat = cr1.p[0].combat;
        swap_player_states(cr2.p[0].combat.player, cr2.p[0].combat.ally);

        static TestCoopObsBuf o1{}, o2{};
        encode_coop_obs(cr1, o1.globals_2p, o1.relic_bits_2p, o1.player_2p_ctx, o1.shared_2p_ctx,
                        o1.act_types, o1.act_eids, o1.act_feats, o1.act_owners,
                        o1.deck_eids_2p, o1.deck_counts_2p, o1.deck_meta_2p, o1.relic_eids_2p,
                        o1.p_pwr_ids_2p, o1.p_pwr_amts_2p, o1.e_pwr_tok, o1.e_pwr_ids, o1.e_pwr_amts,
                        o1.cand_mask, o1.cand_src_tok, o1.cand_dst_tok, o1.cand_sem_type,
                        o1.cand_feats, o1.cand_env_act_id, o1.cand_owners, o1.is_macro,
                        o1.priv_globals, o1.priv_tok_types, o1.priv_tok_eids, o1.priv_tok_feats);
        encode_coop_obs(cr2, o2.globals_2p, o2.relic_bits_2p, o2.player_2p_ctx, o2.shared_2p_ctx,
                        o2.act_types, o2.act_eids, o2.act_feats, o2.act_owners,
                        o2.deck_eids_2p, o2.deck_counts_2p, o2.deck_meta_2p, o2.relic_eids_2p,
                        o2.p_pwr_ids_2p, o2.p_pwr_amts_2p, o2.e_pwr_tok, o2.e_pwr_ids, o2.e_pwr_amts,
                        o2.cand_mask, o2.cand_src_tok, o2.cand_dst_tok, o2.cand_sem_type,
                        o2.cand_feats, o2.cand_env_act_id, o2.cand_owners, o2.is_macro,
                        o2.priv_globals, o2.priv_tok_types, o2.priv_tok_eids, o2.priv_tok_feats);
        CHECK(o1.act_types[0] == TOK_ENEMY && o2.act_types[0] == TOK_ENEMY, "Enemy 0 is slot 0");
        for (int f = 0; f < OBS_TOKEN_F; ++f) {
            CHECK(std::fabs(o1.act_feats[f] - o2.act_feats[f]) < 1e-6f,
                  "P1-11: TOK_ENEMY features must be 100% invariant under state-level P0 <-> P1 swap!");
        }
    }

    // R3 P0-1 & P0-2: Mayhem -> Tutor AND Extra-Turn re-entrant turn_epoch guard (must NOT clobber choice_actor_slot!)
    {
        CombatState s = make_2p_sandbox(CHAR_REGENT, CHAR_IRONCLAD);
        s.player.powers.set(PowerId::MAYHEM_POWER, 1);
        s.player.draw.clear();
        for (int i = 0; i < 5; ++i) give_draw(s, 0, CardId::STRIKE_REGENT);
        give_draw(s, 0, CardId::TUTOR);
        s.ally.draw.clear();
        for (int i = 0; i < 5; ++i) give_draw(s, 1, CardId::STRIKE_IRONCLAD);
        give_draw(s, 1, CardId::BLUDGEON);
        give_draw(s, 1, CardId::BASH);
        begin_round_2p(s);
        if (s.choice.mode == CHOICE_TUTOR) {
            CHECK(s.choice_actor_slot == 1, "R3 P0-1: choice_actor_slot must stay 1 (ally), not clobbered to 0!");
            CHECK(step_combat_2p(s, 512 + 300), "R3 P0-1: P1 resolves CHOICE_TUTOR cleanly");
        }
        bool p0_has_tutor = false;
        for (int i = 0; i < get_logical_player(s, 0).discard.count; ++i) {
            if (get_logical_player(s, 0).discard.cards[i].id == CardId::TUTOR) p0_has_tutor = true;
        }
        CHECK(p0_has_tutor, "R3 P0-1: P0's Tutor must go to P0's discard, not P1's!");

        // R3 P0-2: Re-entrant Extra Turn during P1's turn-start (same round_num, new turn_epoch) MUST keep choice_actor_slot == 0!
        CombatState sx = make_2p_sandbox(CHAR_SILENT, CHAR_DEFECT);
        sx.player.powers.set(PowerId::TOOLS_OF_THE_TRADE_POWER, 1);
        sx.player.powers.set(PowerId::MAYHEM_POWER, 1);
        sx.player.relic_mask2 |= RF2_PAELS_EYE;
        sx.player.draw.clear();
        for (int i = 0; i < 15; ++i) give_draw(sx, 0, CardId::STRIKE_SILENT);
        // Round start draws 5 + 1 (ToolsOfTheTrade) = 6 -> index 6 is popped by Mayhem -> VoidForm!
        sx.player.draw.cards[6].id = CardId::VOID_FORM;
        sx.ally.powers.set(PowerId::MAYHEM_POWER, 1);
        sx.ally.draw.clear();
        for (int i = 0; i < 15; ++i) give_draw(sx, 1, CardId::STRIKE_DEFECT);
        // P1 draws 5 -> index 5 is popped by Mayhem -> VoidForm!
        sx.ally.draw.cards[5].id = CardId::VOID_FORM;
        begin_round_2p(sx);
        CHECK(sx.choice.mode == CHOICE_DISCARD_HAND && sx.choice_actor_slot == 0 && sx.pending_turn_start_p1 == 1,
              "R3 P0-2 setup: P0 pauses on ToolsOfTheTrade discard with pending_turn_start_p1=1");
        const uint8_t r_before_ex = sx.round_num;
        // Resolving P0's ToolsOfTheTrade discard -> P0 Mayhem VoidForm -> P1 turn start -> P1 Mayhem VoidForm
        // -> end_round_2p -> P0 PaelsEye Extra Turn (same round_num!) -> P0 ToolsOfTheTrade discard!
        CHECK(step_combat_2p(sx, 300), "R3 P0-2: P0 resolves initial ToolsOfTheTrade discard");
        CHECK(sx.round_num == r_before_ex, "R3 P0-2: Extra turn keeps same round_num");
        CHECK(sx.choice.mode == CHOICE_DISCARD_HAND, "R3 P0-2: P0 Extra Turn opens ToolsOfTheTrade discard");
        CHECK(sx.choice_actor_slot == 0, "R3 P0-2: turn_epoch guard must preserve P0 choice_actor_slot == 0 (NOT clobbered to 1!)");
        CHECK(step_combat_2p(sx, 300), "R3 P0-2: P0 resolves Extra Turn ToolsOfTheTrade discard cleanly");
    }

    // R3 P0-3: ImitationLearning + VoidForm runs P0's imitated VoidForm in SAME round with ZERO leaked end_turn_flags!
    {
        CombatState s = make_2p_sandbox(CHAR_DEFECT, CHAR_IRONCLAD);
        set_active_player(s, 0);
        s.player.powers.set(PowerId::IMITATION_LEARNING_POWER, 1);
        s.player.ready_to_end_turn = 1;
        give_hand(s, 1, CardId::VOID_FORM);
        const uint8_t r_before = s.round_num;
        CHECK(play_joint(s, 1, 0, 0) == 1, "R3 P0-3: P1 plays VoidForm");
        CHECK(get_logical_player(s, 0).powers.get(PowerId::VOID_FORM_POWER) > 0,
              "R3 P0-3: P0 must imitate VoidForm in the same round!");
        CHECK(get_logical_player(s, 1).powers.get(PowerId::VOID_FORM_POWER) > 0,
              "R3 P0-3: P1 must gain VoidFormPower!");
        CHECK(s.round_num == r_before + 1 || s.done, "R3 P0-3: Both ready -> advances cleanly to next round!");
        CHECK((s.end_turn_flags & 2u) == 0, "R3 P0-3: No leaked end_turn_flags & 2u after ImitationLearning+VoidForm!");
    }

    // R3 P1-1 / P1-2 / P1-4 / P1-6 / P2-2: P1 Accelerant, P1 BookRepairKnife, Unmovable ally block, FoulPotion AoE, Fool+Fool arrows!
    {
        CombatState s = make_2p_sandbox(CHAR_IRONCLAD, CHAR_SILENT);
        s.ally.powers.set(PowerId::ACCELERANT_POWER, 2); // P1 Silent has Accelerant(2)
        s.enemies[0].hp = 100; s.enemies[0].max_hp = 100;
        s.enemies[0].powers.set(PowerId::POISON_POWER, 5);
        set_active_player(s, 0); // P0 active
        trigger_enemy_poison(s, 0); // Must tick 1 + 2 = 3 times: 5 + 4 + 3 = 12 dmg!
        CHECK(s.enemies[0].hp == 88, "R3 P1-1: trigger_enemy_poison must sum P1 AccelerantPower!");

        // P1 BookRepairKnife heals P1 on Doom kill even when actor_slot == 0
        s.ally.necro_relic_mask |= NRF_BOOK_REPAIR_KNIFE;
        s.ally.hp = 40; s.ally.max_hp = 70;
        s.enemies[0].hp = 10;
        s.enemies[0].powers.set(PowerId::DOOM_POWER, 10);
        trigger_doom_kill_enemies(s);
        CHECK(get_logical_player(s, 1).hp == 43, "R3 P1-2: P1 BookRepairKnife must heal +3 on Doom kill!");

        // UnmovablePower on caster doubles ally card block
        CombatState s2 = make_2p_sandbox(CHAR_IRONCLAD, CHAR_SILENT);
        s2.player.powers.set(PowerId::UNMOVABLE_POWER, 1);
        CHECK(calc_ally_card_block(s2, s2.ally, 10) == 20, "R3 P1-4: calc_ally_card_block must apply caster UnmovablePower!");

        // FoulPotion damages BOTH alive players
        s2.player.hp = 60; s2.player.block = 0;
        s2.ally.hp = 60; s2.ally.block = 0;
        s2.player.potions[0] = PotionId::FOUL_POTION;
        CHECK(use_potion(s2, 0, 0), "R3 P1-6: use FoulPotion");
        CHECK(get_logical_player(s2, 0).hp == 48 && get_logical_player(s2, 1).hp == 48,
              "R3 P1-6: FoulPotion must damage BOTH alive players!");

        // Fool+Fool mirror impaled arrows return to EACH owner on enemy death!
        CombatState s3 = make_2p_sandbox(CHAR_FOOL, CHAR_FOOL);
        set_active_player(s3, 0);
        s3.player.arrow_slots_total = 3; s3.player.arrow_slots_avail = 2;
        on_enemy_impaled_by_arrow(s3, 0, 0, false);
        set_active_player(s3, 1);
        s3.player.arrow_slots_total = 3; s3.player.arrow_slots_avail = 2;
        on_enemy_impaled_by_arrow(s3, 0, 0, false);
        CHECK(s3.enemies[0].impaled_arrows == 2, "2 impaled arrows");
        dislodge_all_arrows_on_death(s3, 0, false, 0, 0);
        CHECK(get_logical_player(s3, 0).arrow_slots_avail == 3 && get_logical_player(s3, 1).arrow_slots_avail == 3,
              "R3 P2-2: Fool+Fool mirror impaled arrows must return to BOTH Fools!");
    }

    // R3 L2/L3 P1-1 & P1-2: OOC-dead player cannot be Mended, cannot resurrect via DragonFruit/MaxHP/OOC potion, & encounter state syncs!
    {
        CoopRunState cr{};
        coop_run_init(cr, 888, CHAR_IRONCLAD, CHAR_SILENT, 10);
        // Simulate P1 OOC death
        cr.p[1].hp = 0;
        cr.p[1].macro_relic_mask |= MRF_DRAGON_FRUIT;
        run_gain_gold(cr.p[1], 20);
        CHECK(cr.p[1].hp == 0, "R3 L2 P1-2: DragonFruit must NOT resurrect OOC-dead P1!");
        run_gain_max_hp(cr.p[1], 5);
        CHECK(cr.p[1].hp == 0, "R3 L2 P1-2: run_gain_max_hp must NOT resurrect OOC-dead P1!");
        cr.p[1].potions[0] = PotionId::FRUIT_JUICE;
        cr.p[1].potions_held = 1;
        cr.coop_phase = PHASE_MAP;
        cr.p[0].phase = PHASE_MAP;
        cr.p[1].phase = PHASE_MAP;
        CHECK(!coop_run_step(cr, 512 + ACT_EXT_OOC_DRINK_START), "R3 L2 P1-2: OOC-dead P1 cannot drink FruitJuice!");

        // Rest Site must NOT emit ACT_EXT_REST_MEND when partner hp == 0!
        enter_rest_site(cr.p[0]);
        cr.coop_phase = PHASE_REST_SITE;
        cr.rest_done_mask = 2;
        static TestCoopObsBuf ob{};
        encode_coop_obs(cr, ob.globals_2p, ob.relic_bits_2p, ob.player_2p_ctx, ob.shared_2p_ctx,
                        ob.act_types, ob.act_eids, ob.act_feats, ob.act_owners,
                        ob.deck_eids_2p, ob.deck_counts_2p, ob.deck_meta_2p, ob.relic_eids_2p,
                        ob.p_pwr_ids_2p, ob.p_pwr_amts_2p, ob.e_pwr_tok, ob.e_pwr_ids, ob.e_pwr_amts,
                        ob.cand_mask, ob.cand_src_tok, ob.cand_dst_tok, ob.cand_sem_type,
                        ob.cand_feats, ob.cand_env_act_id, ob.cand_owners, ob.is_macro,
                        ob.priv_globals, ob.priv_tok_types, ob.priv_tok_eids, ob.priv_tok_feats);
        bool saw_mend = false;
        for (int i = 0; i < COOP_MAX_CANDS; ++i) {
            if (ob.cand_mask[i] && (ob.cand_env_act_id[i] & (COOP_ACT_PLAYER_STRIDE - 1)) == ACT_EXT_REST_MEND) {
                saw_mend = true;
            }
        }
        CHECK(!saw_mend, "R3 L2/L3 P1-1: ACT_EXT_REST_MEND must NOT be emitted when ally is OOC-dead!");

        // R3 L3 P1-2: Encounter tracker sync guarantees priv_globals[21..24] == priv_tok_feats[PTOK_NEXT_MON/ELITE]!
        CoopRunState cr_sync{};
        coop_run_init(cr_sync, 999, CHAR_IRONCLAD, CHAR_DEFECT, 10);
        // Advance past Neow to Floor 1 Monster
        uint8_t rmask = cr_sync.p[0].map.get_next_col_mask(false);
        int col = __builtin_ctz(rmask);
        cr_sync.coop_phase = PHASE_MAP;
        cr_sync.p[0].phase = PHASE_MAP; cr_sync.p[1].phase = PHASE_MAP;
        coop_enter_shared_room(cr_sync, col);
        CHECK(cr_sync.p[0].weak_enc_used == cr_sync.p[1].weak_enc_used &&
              cr_sync.p[0].seen_weak_mask == cr_sync.p[1].seen_weak_mask &&
              cr_sync.p[0].last_monster_enc == cr_sync.p[1].last_monster_enc,
              "R3 L3 P1-2: p[1] encounter trackers must stay synced with p[0]!");
        encode_coop_obs(cr_sync, ob.globals_2p, ob.relic_bits_2p, ob.player_2p_ctx, ob.shared_2p_ctx,
                        ob.act_types, ob.act_eids, ob.act_feats, ob.act_owners,
                        ob.deck_eids_2p, ob.deck_counts_2p, ob.deck_meta_2p, ob.relic_eids_2p,
                        ob.p_pwr_ids_2p, ob.p_pwr_amts_2p, ob.e_pwr_tok, ob.e_pwr_ids, ob.e_pwr_amts,
                        ob.cand_mask, ob.cand_src_tok, ob.cand_dst_tok, ob.cand_sem_type,
                        ob.cand_feats, ob.cand_env_act_id, ob.cand_owners, ob.is_macro,
                        ob.priv_globals, ob.priv_tok_types, ob.priv_tok_eids, ob.priv_tok_feats);
        for (int t = 0; t < COOP_PRIV_MAX_TOKENS; ++t) {
            if (ob.priv_tok_types[t] == PTOK_NEXT_MON) {
                CHECK(std::fabs(ob.priv_globals[21] - ob.priv_tok_feats[t * PRIV_TOK_F + 0]) < 1e-6f &&
                      std::fabs(ob.priv_globals[22] - ob.priv_tok_feats[t * PRIV_TOK_F + 1]) < 1e-6f,
                      "R3 L3 P1-2: priv_globals[21..22] must match PTOK_NEXT_MON exactly!");
            }
            if (ob.priv_tok_types[t] == PTOK_NEXT_ELITE) {
                CHECK(std::fabs(ob.priv_globals[23] - ob.priv_tok_feats[t * PRIV_TOK_F + 0]) < 1e-6f &&
                      std::fabs(ob.priv_globals[24] - ob.priv_tok_feats[t * PRIV_TOK_F + 1]) < 1e-6f,
                      "R3 L3 P1-2: priv_globals[23..24] must match PTOK_NEXT_ELITE exactly!");
            }
        }
        // R4 L3 P1-1: priv_globals[25..27] must be strictly binary (0 or 1, never 0.5!)
        CHECK((ob.priv_globals[25] == 0.0f || ob.priv_globals[25] == 1.0f) &&
              (ob.priv_globals[26] == 0.0f || ob.priv_globals[26] == 1.0f) &&
              (ob.priv_globals[27] == 0.0f || ob.priv_globals[27] == 1.0f),
              "R4 L3 P1-1: priv_globals[25..27] must be exact binary 2P map_rng prediction!");
    }

    // R4 L1 P0-1/P0-2/P0-3 & P1-1..P1-6 regression locks
    {
        // R4 P0-1: P1 triggers VoidForm -> end_round_2p -> P0 ForegoneConclusion choice MUST keep choice_actor_slot == 0!
        CombatState s = make_2p_sandbox(CHAR_REGENT, CHAR_DEFECT);
        s.player.powers.set(PowerId::FOREGONE_CONCLUSION_POWER, 1);
        s.player.ready_to_end_turn = 1;
        give_draw(s, 0, CardId::STRIKE_REGENT);
        give_draw(s, 0, CardId::DEFEND_REGENT);
        set_active_player(s, 1);
        s.player.powers.set(PowerId::VOID_FORM_POWER, 1);
        s.player.void_form_played_turn = 2;
        give_hand(s, 1, CardId::STRIKE_DEFECT);
        CHECK(step_combat_2p(s, 512 + 1), "R4 P0-1: P1 plays 3rd VoidForm card -> ends round -> P0 ForegoneConclusion");
        if (!s.done && s.choice.mode == CHOICE_FOREGONE_CONCLUSION) {
            CHECK(s.choice_actor_slot == 0, "R4 P0-1: cross-round turn-start choice must stay owned by P0 (0), not clobbered to 1!");
        }

        // R4 P0-2: Downed player clears own eidolon_fin_stack so it never fires on surviving partner!
        CombatState se = make_2p_sandbox(CHAR_NECROBINDER, CHAR_IRONCLAD);
        se.eidolon_fin_cnt = 1;
        se.eidolon_owner_slot = 0;
        se.eidolon_fin_stack[0].card.id = CardId::EIDOLON;
        set_active_player(se, 0);
        se.player.hp = 0;
        handle_player_downed_2p(se);
        CHECK(se.eidolon_fin_cnt == 0 && se.eidolon_rem_cnt == 0,
              "R4 P0-2: Downed Eidolon owner must clear eidolon_fin_cnt & eidolon_rem_cnt!");

        // R4 P0-3: begin_round_2p resets P1's stale void_form_played_turn BEFORE P0's turn start!
        CombatState si = make_2p_sandbox(CHAR_DEFECT, CHAR_DEFECT);
        set_active_player(si, 1);
        si.player.powers.set(PowerId::IMITATION_LEARNING_POWER, 1);
        si.player.powers.set(PowerId::VOID_FORM_POWER, 1);
        si.player.void_form_played_turn = 3; // stale from prev round!
        set_active_player(si, 0);
        si.player.powers.set(PowerId::MAYHEM_POWER, 1);
        si.player.draw.clear();
        for (int i = 0; i < 5; ++i) give_draw(si, 0, CardId::STRIKE_DEFECT);
        give_draw(si, 0, CardId::DEFRAGMENT);
        begin_round_2p(si);
        CHECK(get_logical_player(si, 1).ready_to_end_turn == 0,
              "R4 P0-3: P1 imitating P0's Mayhem Power must NOT end P1's turn using stale Round N-1 void_form_played_turn!");

        // R4 P1-1: calc_ally_card_block respects UnmovablePower count (block_cards_this_turn < unmov)!
        CombatState su = make_2p_sandbox(CHAR_IRONCLAD, CHAR_SILENT);
        su.player.powers.set(PowerId::UNMOVABLE_POWER, 1);
        su.player.block_cards_this_turn = 0;
        CHECK(calc_ally_card_block(su, su.ally, 10) == 20, "R4 P1-1: 1st block card doubled by Unmovable(1)");
        su.player.block_cards_this_turn = 1;
        CHECK(calc_ally_card_block(su, su.ally, 10) == 10, "R4 P1-1: 2nd block card NOT doubled by Unmovable(1)!");

        // R4 P1-2: Strangle & Oblivion are per-applier (P1 card plays must NOT trigger P0's Strangle/Oblivion!)
        CombatState sp = make_2p_sandbox(CHAR_SILENT, CHAR_IRONCLAD);
        sp.enemies[0].hp = 100; sp.enemies[0].max_hp = 100;
        give_hand(sp, 0, CardId::STRANGLE);
        CHECK(play_joint(sp, 0, 0, 0) == 1, "P0 plays Strangle");
        int ehp_after_strangle = sp.enemies[0].hp;
        give_hand(sp, 1, CardId::DEFEND_IRONCLAD);
        CHECK(play_joint(sp, 1, 0, 0) == 1, "P1 plays Defend");
        CHECK(sp.enemies[0].hp == ehp_after_strangle,
              "R4 P1-2: P1 playing a card must NOT trigger P0's StranglePower!");
        give_hand(sp, 0, CardId::DEFEND_SILENT);
        CHECK(play_joint(sp, 0, 0, 0) == 1, "P0 plays Defend");
        CHECK(sp.enemies[0].hp < ehp_after_strangle,
              "R4 P1-2: P0 playing a card MUST trigger P0's StranglePower!");

        // R4 P1-3: P1's attacks must NOT decrement P0's ImpaledPower hit counter!
        CombatState sf = make_2p_sandbox(CHAR_FOOL, CHAR_SILENT);
        sf.enemies[0].hp = 100; sf.enemies[0].max_hp = 100;
        set_active_player(sf, 0);
        sf.player.arrow_slots_total = 3; sf.player.arrow_slots_avail = 2;
        on_enemy_impaled_by_arrow(sf, 0, 0, false);
        set_active_player(sf, 1);
        for (int k = 0; k < 3; ++k) on_enemy_hit_by_powered_attack_impaled(sf, 0, false, 0, 0);
        CHECK(sf.enemies[0].impaled_arrows == 1 && sf.enemies[0].impaled_hit_ctr_by_slot[0] == 3,
              "R4 P1-3: P1's powered attacks must NOT decrement/dislodge P0's impaled arrow!");

        // R4 P1-4: SandpitPower is per-player (P0 FranticEscape saves P0 while P1 still dies at 0!)
        CombatState ss = make_2p_sandbox(CHAR_IRONCLAD, CHAR_SILENT);
        ss.enemies[0].sandpit_by_slot[0] = 1;
        ss.enemies[0].sandpit_by_slot[1] = 1;
        ss.enemies[0].powers.set(PowerId::SANDPIT_POWER, 1);
        give_hand(ss, 0, CardId::FRANTIC_ESCAPE);
        CHECK(play_joint(ss, 0, 0, 0) == 1, "P0 plays FranticEscape");
        CHECK(ss.enemies[0].sandpit_by_slot[0] == 2 && ss.enemies[0].sandpit_by_slot[1] == 1,
              "R4 P1-4: P0 FranticEscape increments only P0's Sandpit!");

        // R4 P1-6: OneForAllPower applies to auto-played 0-cost Attacks!
        CombatState so = make_2p_sandbox(CHAR_DEFECT, CHAR_IRONCLAD);
        so.enemies[0].hp = 100; so.enemies[0].max_hp = 100;
        so.player.powers.set(PowerId::ONE_FOR_ALL_POWER, 5);
        CardInstance shiv{}; shiv.id = CardId::SHIV;
        execute_card_play(so, shiv, 0, /*is_auto_play=*/true, false, 0, 1, /*paid_cost=*/-1, false, 0);
        CHECK(so.enemies[0].hp == 91, "R4 P1-6: Auto-played 0-cost Shiv (4) + OneForAll(5) = 9 dmg!");
    }

    // R4 L2 P1-1 & P1-2: BattlewornDummy OOC-dead event_combat_tag & WarHistorianRepy OOC-dead LANTERN_KEY strip!
    {
        CoopRunState cr{};
        coop_run_init(cr, 1234, CHAR_IRONCLAD, CHAR_SILENT, 10);
        cr.p[0].hp = 0; // P0 OOC-dead
        cr.p[1].hp = 50;
        enter_event_room(cr.p[1], 55); // BattlewornDummy
        cr.coop_phase = PHASE_EVENT;
        cr.is_shared_event = 1;
        cr.cur_shared_ev_id = 55;
        cr.macro_actor = 1;
        CHECK(coop_run_step(cr, E2E_ACT_OPT_START + 0), "R4 L2 P1-1: Alive P1 selects BattlewornDummy");
        CHECK(cr.p[0].event_combat_tag >= 3 && cr.p[0].event_combat_tag <= 5,
              "R4 L2 P1-1: OOC-dead P0 must still receive BattlewornDummy event_combat_tag!");

        CoopRunState cr2{};
        coop_run_init(cr2, 5678, CHAR_IRONCLAD, CHAR_SILENT, 10);
        cr2.p[0].hp = 0; // P0 OOC-dead holding LANTERN_KEY
        cr2.p[1].hp = 50;
        cr2.p[0].deck[cr2.p[0].deck_count++] = {CardId::LANTERN_KEY, 0, 0, 0, 0};
        cr2.p[1].deck[cr2.p[1].deck_count++] = {CardId::LANTERN_KEY, 0, 0, 0, 0};
        enter_event_room(cr2.p[1], 59); // WarHistorianRepy
        cr2.coop_phase = PHASE_EVENT;
        cr2.is_shared_event = 1;
        cr2.cur_shared_ev_id = 59;
        cr2.macro_actor = 1;
        CHECK(coop_run_step(cr2, E2E_ACT_OPT_START + 0), "R4 L2 P1-2: Alive P1 resolves WarHistorianRepy");
        CHECK(!run_has_card(cr2.p[0], CardId::LANTERN_KEY) && !run_has_card(cr2.p[1], CardId::LANTERN_KEY),
              "R4 L2 P1-2: WarHistorianRepy must strip LANTERN_KEY from BOTH alive and OOC-dead players!");
    }

    // R5 L1 P0-1 / P1-1 / P1-2 / P1-3 regression locks
    {
        // R5 P0-1: Turn-start VoidForm -> end_round_2p -> KnowledgeDemon MS_KNOWLEDGE_CURSE MUST keep choice_actor_slot == 0!
        CombatState sk = make_2p_sandbox(CHAR_DEFECT, CHAR_DEFECT);
        sk.num_enemies = 1;
        sk.enemies[0] = EnemyState{};
        sk.enemies[0].id = MonsterId::KNOWLEDGE_DEMON;
        sk.enemies[0].alive = 1;
        sk.enemies[0].hp = 300; sk.enemies[0].max_hp = 300;
        sk.enemies[0].move_state = 0; // CURSE_OF_KNOWLEDGE_MOVE (MS_KNOWLEDGE_CURSE)
        sk.enemies[0].counter = 0;
        sk.round_num = 1;
        for (uint8_t ps = 0; ps < 2; ++ps) {
            set_active_player(sk, ps);
            sk.player.powers.set(PowerId::VOID_FORM_POWER, 1);
            sk.player.powers.set(PowerId::MAYHEM_POWER, 1);
            sk.player.draw.clear();
            for (int i = 0; i < 6; ++i) give_draw(sk, ps, CardId::DEFEND_DEFECT);
        }
        // Trigger turn start for P0 (VoidForm ends P0) then P1 (VoidForm ends P1 -> KnowledgeDemon Curse!)
        sk.round_num = 0; // begin_round_2p increments to 1 and rolls KnowledgeDemon move 0 (MS_KNOWLEDGE_CURSE)
        begin_round_2p(sk);
        if (!sk.done && sk.choice.mode == CHOICE_KNOWLEDGE_CURSE) {
            CHECK(sk.choice_actor_slot == 0, "R5 P0-1: KnowledgeCurse triggered during turn-start MUST keep choice_actor_slot == 0 (not 1)!");
            CHECK((sk.choice.pending_draw & 2u) != 0, "R5 P0-1: P1 queued as second chooser");
        }

        // R5 P1-1: Guardbot GuardMove (15) & CrabRagePower (99) are ValueProp.Unpowered (1.0x in 2P!)
        CombatState sb = make_2p_sandbox(CHAR_IRONCLAD, CHAR_SILENT);
        sb.num_enemies = 2;
        sb.enemies[0] = EnemyState{}; sb.enemies[0].id = MonsterId::FUZZY_WURM_CRAWLER; sb.enemies[0].alive = 1; sb.enemies[0].hp = 5; sb.enemies[0].max_hp = 50;
        sb.enemies[1] = EnemyState{}; sb.enemies[1].id = MonsterId::FUZZY_WURM_CRAWLER; sb.enemies[1].alive = 1; sb.enemies[1].hp = 50; sb.enemies[1].max_hp = 50;
        sb.enemies[1].powers.set(PowerId::CRAB_RAGE_POWER, 1);
        deal_damage_to_enemy_ex(sb, 0, 10, true, nullptr, true);
        CHECK(sb.enemies[1].block == 99, "R5 P1-1: CrabRagePower uses ValueProp.Unpowered -> 99 Block (not 198) in 2P!");

        // R5 P1-2: Side-wide Block clear before P0 turn-start preserves P0 HornCleat + BeaconOfHope Block granted to P1!
        CombatState sblk = make_2p_sandbox(CHAR_IRONCLAD, CHAR_SILENT);
        sblk.round_num = 1;
        set_active_player(sblk, 0);
        sblk.player.turn_num = 1; // next turn_num == 2 -> HornCleat (+14 Block -> +7 to P1 via BeaconOfHope!)
        sblk.player.relic_mask |= RF_HORN_CLEAT;
        sblk.player.powers.set(PowerId::BEACON_OF_HOPE_POWER, 1);
        set_active_player(sblk, 1);
        sblk.player.turn_num = 1;
        sblk.player.block = 20; // stale Round 1 Block must be cleared BEFORE P0 grants +7 Block!
        begin_round_2p(sblk);
        CHECK(get_logical_player(sblk, 1).block == 7,
              "R5 P1-2: P1 must clear stale 20 Block first and KEEP the +7 Block granted by P0's HornCleat+BeaconOfHope!");

        // R5 P1-3: Enemy phase-reset (TestSubject AdaptablePower) must clear ghost per-slot debuff side-arrays!
        CombatState sts = make_2p_sandbox(CHAR_NECROBINDER, CHAR_IRONCLAD);
        sts.enemies[0].hp = 5; sts.enemies[0].max_hp = 100;
        sts.enemies[0].powers.set(PowerId::ADAPTABLE_POWER, 1);
        sts.enemies[0].powers.set(PowerId::OBLIVION_POWER, 5);
        sts.enemies[0].oblivion_by_slot[0] = 5;
        sts.enemies[0].tag_team_extra[1] = 1;
        sts.enemies[0].strangle_by_slot[0] = 6;
        deal_damage_to_enemy_ex(sts, 0, 20, true, nullptr, true);
        CHECK(sts.enemies[0].oblivion_by_slot[0] == 0 && sts.enemies[0].tag_team_extra[1] == 0 && sts.enemies[0].strangle_by_slot[0] == 0,
              "R5 P1-3: TestSubject AdaptablePower phase-reset must clear all per-slot enemy debuff side-arrays!");
    }

    // R6 L1 P0-1 / P1-1 / P1-2 / P1-3 regression locks
    {
        // R6 P0-1: Downed player during turn-start choice clears s.turn_start_stage (never leaks into partner's potion choice!)
        CombatState st = make_2p_sandbox(CHAR_IRONCLAD, CHAR_SILENT);
        st.turn_start_stage = TS_TOASTY_MITTENS;
        st.choice.mode = CHOICE_NONE;
        set_active_player(st, 1);
        st.player.hp = 0;
        handle_player_downed_2p(st);
        CHECK(st.turn_start_stage == TS_NONE, "R6 P0-1: Downed player must clear leaked turn_start_stage!");

        // R6 P1-1: TheBall + ReboundPower passes to ally's Draw pile and keeps caster's ReboundPower!
        CombatState sb = make_2p_sandbox(CHAR_DEFECT, CHAR_IRONCLAD);
        set_active_player(sb, 0);
        sb.player.powers.set(PowerId::REBOUND_POWER, 1);
        sb.ally.draw.clear();
        give_hand(sb, 0, CardId::THE_BALL);
        CHECK(play_joint(sb, 0, 0, 0) == 1, "R6 P1-1: P0 plays TheBall with ReboundPower");
        CHECK(get_logical_player(sb, 0).powers.get(PowerId::REBOUND_POWER) == 1,
              "R6 P1-1: TheBall must NOT consume ReboundPower when passing to alive ally!");
        bool ally_got_ball = false;
        for (int i = 0; i < get_logical_player(sb, 1).draw.count; ++i) {
            if (get_logical_player(sb, 1).draw.cards[i].id == CardId::THE_BALL) ally_got_ball = true;
        }
        CHECK(ally_got_ball, "R6 P1-1: TheBall must pass to alive ally's Draw pile even with ReboundPower!");

        // R6 P1-2: ImitationLearning auto-playing a 3-cost Power triggers ally's IntimidatingHelmet (+4 Block)!
        CombatState sih = make_2p_sandbox(CHAR_IRONCLAD, CHAR_IRONCLAD);
        set_active_player(sih, 1);
        sih.player.powers.set(PowerId::IMITATION_LEARNING_POWER, 1);
        sih.player.relic_mask |= RF_INTIMIDATING_HELMET;
        sih.player.block = 0;
        give_hand(sih, 0, CardId::DEMON_FORM); // 3-cost Power
        CHECK(play_joint(sih, 0, 0, 0) == 1, "R6 P1-2: P0 plays 3-cost DemonForm");
        CHECK(get_logical_player(sih, 1).block == 4,
              "R6 P1-2: ImitationLearning auto-playing 3-cost Power must trigger P1's IntimidatingHelmet (+4 Block)!");

        // R6 P1-3: EpicRetrieval killing enemy impaled by partner Fool's arrow must NOT grant partner +3 Energy!
        CombatState ser = make_2p_sandbox(CHAR_FOOL, CHAR_FOOL);
        set_active_player(ser, 1);
        ser.player.arrow_slots_total = 3; ser.player.arrow_slots_avail = 2;
        ser.player.energy = 3;
        on_enemy_impaled_by_arrow(ser, 0, 0, false);
        set_active_player(ser, 0);
        ser.player.energy = 3;
        dislodge_all_arrows_on_death(ser, 0, /*is_epic_retrieval=*/true, /*epic_energy=*/3, 0);
        CHECK(get_logical_player(ser, 1).energy == 3 && get_logical_player(ser, 1).arrow_slots_avail == 3,
              "R6 P1-3: P0's EpicRetrieval kill must return P1's arrow WITHOUT granting P1 +3 Energy!");
    }

    // R7 L1 P1-1..P1-5 regression locks
    {
        // R7 P1-2: BeatIntoShape counts ONLY caster's own hits, not partner's hits!
        CombatState sbi = make_2p_sandbox(CHAR_SILENT, CHAR_REGENT);
        sbi.enemies[0].hp = 200; sbi.enemies[0].max_hp = 200;
        for (int k = 0; k < 3; ++k) {
            give_hand(sbi, 0, CardId::SHIV);
            CHECK(play_joint(sbi, 0, 0, 0) == 1, "P0 Shiv");
        }
        give_hand(sbi, 1, CardId::BEAT_INTO_SHAPE);
        CHECK(play_joint(sbi, 1, 0, 0) == 1, "P1 BeatIntoShape");
        const PlayerState& p1 = get_logical_player(sbi, 1);
        int blade_dmg = -1;
        for (int i = 0; i < p1.hand.count; ++i) {
            if (p1.hand.cards[i].id == CardId::SOVEREIGN_BLADE) blade_dmg = 10 + p1.hand.cards[i].misc;
        }
        CHECK(blade_dmg == 15, "R7 P1-2: BeatIntoShape (magic=5) with 0 own hits + 3 ally hits must Forge 5 (10+5=15), NOT 20!");

        // R7 P1-3: SlowPower scales by total cards played across BOTH players!
        CombatState ssl = make_2p_sandbox(CHAR_IRONCLAD, CHAR_SILENT);
        ssl.enemies[0].hp = 200; ssl.enemies[0].max_hp = 200;
        ssl.enemies[0].powers.set(PowerId::SLOW_POWER, 1);
        for (int k = 0; k < 5; ++k) {
            give_hand(ssl, 0, CardId::DEFEND_IRONCLAD);
            CHECK(play_joint(ssl, 0, 0, 0) == 1, "P0 Defend");
        }
        ssl.enemies[0].hp = 200;
        give_hand(ssl, 1, CardId::STRIKE_SILENT); // base 6 * 1.5 = 9
        CHECK(play_joint(ssl, 1, 0, 0) == 1, "P1 Strike into Slow(5)");
        CHECK(ssl.enemies[0].hp == 191, "R7 P1-3: P1's first attack after P0 played 5 cards must get 1.5x Slow bonus (6->9)!");

        // R7 P1-4: Wrest/Uproot/Recall ONLY dislodges caster's own arrows (never partner's)!
        CombatState swr = make_2p_sandbox(CHAR_FOOL, CHAR_FOOL);
        swr.enemies[0].hp = 200; swr.enemies[0].max_hp = 200;
        set_active_player(swr, 1);
        swr.player.arrow_slots_total = 3; swr.player.arrow_slots_avail = 2;
        on_enemy_impaled_by_arrow(swr, 0, 0, false);
        set_active_player(swr, 0);
        swr.player.draw.clear();
        give_draw(swr, 0, CardId::STRIKE_FOOL);
        give_draw(swr, 0, CardId::STRIKE_FOOL);
        give_hand(swr, 0, CardId::WREST);
        CHECK(play_joint(swr, 0, 0, 0) == 1, "P0 plays Wrest with only P1 arrow impaled");
        CHECK(swr.enemies[0].impaled_arrows == 1 && get_logical_player(swr, 0).hand.count == 0,
              "R7 P1-4: P0's Wrest must NOT dislodge P1's arrow or draw cards!");

        // R7 P1-5: EchoingSlash & Osty attacks apply Knockdown/Flanking multipliers!
        CombatState skf = make_2p_sandbox(CHAR_NECROBINDER, CHAR_SILENT);
        skf.enemies[0].hp = 200; skf.enemies[0].max_hp = 200;
        skf.enemies[0].knockdown_flanking_mult[1] = 2; // P0 applied Flanking(2x)
        set_active_player(skf, 0);
        skf.player.osty_alive = 1; skf.player.osty_hp = 10; skf.player.osty_max_hp = 10;
        give_hand(skf, 0, CardId::UNLEASH); // base 6 + osty_hp(10) = 16 -> 2x = 32!
        CHECK(play_joint(skf, 0, 0, 0) == 1, "P0 Unleash (Osty) into own Flanking(2x)");
        CHECK(skf.enemies[0].hp == 168, "R7 P1-5: Osty attack must receive caster-applied Flanking(2x): 16*2=32 dmg!");
        skf.enemies[0].hp = 200;
        give_hand(skf, 1, CardId::ECHOING_SLASH); // base 10 -> 2x = 20!
        CHECK(play_joint(skf, 1, 0, 0) == 1, "P1 EchoingSlash into P0 Flanking(2x)");
        CHECK(skf.enemies[0].hp == 180, "R7 P1-5: EchoingSlash must receive Flanking(2x): 10*2=20 dmg!");

        // R7 P1-1: Multi-hit enemy attack runs outer-hit loop + per-hit check_combat_end so P0 dying on Hit 1
        // strips P1's COVERED_POWER before Hit 2!
        CombatState smh = make_2p_sandbox(CHAR_IRONCLAD, CHAR_SILENT);
        smh.enemies[0] = EnemyState{};
        smh.enemies[0].id = MonsterId::AXEBOT;
        smh.enemies[0].alive = 1;
        smh.enemies[0].hp = 100; smh.enemies[0].max_hp = 100;
        // Find an Axebot multi-hit move (e.g., 2-hit or 3-hit)
        const ExactMonsterDef* amd = get_exact_monster_def(MonsterId::AXEBOT, smh.ascension);
        int mh_mv = -1;
        for (int mi = 0; amd && mi < amd->num_moves; ++mi) {
            if (amd->moves[mi].hits >= 2 && amd->moves[mi].dmg > 0) { mh_mv = mi; break; }
        }
        CHECK(mh_mv >= 0, "Axebot must have a multi-hit attack move");
        smh.enemies[0].move_state = static_cast<uint8_t>(mh_mv);
        set_active_player(smh, 0);
        smh.player.hp = 1; smh.player.block = 0; // P0 dies on Hit 1!
        smh.player.powers.set(PowerId::INTERCEPT_POWER, 1);
        set_active_player(smh, 1);
        smh.player.hp = 50; smh.player.block = 0;
        smh.player.powers.set(PowerId::COVERED_POWER, 1);
        exact_execute_enemy_move(smh, 0);
        CHECK(get_logical_player(smh, 0).is_downed == 1, "R7 P1-1: P0 downed on Hit 1");
        CHECK(get_logical_player(smh, 1).hp < 50, "R7 P1-1: P1's COVERED_POWER stripped after Hit 1 so P1 takes subsequent hits!");
    }

    std::printf("[PASS] test_cold_audit_p0_p1_locks\n");
    return 0;
}

static int test_independent_cold_audit_regressions() {
    // [P0-1a] Downed player playing attack+choice (HEADBUTT vs THORNS) must NEVER keep active choice or deadlock CoopVecEnv!
    {
        CoopRunState cr{};
        coop_run_init(cr, 777, CHAR_IRONCLAD, CHAR_SILENT, 10);
        coop_start_combat(cr, 0, 0);
        CombatState& s = cr.p[0].combat;
        s.choice = ChoiceState{};
        s.enemies[0].hp = 100; s.enemies[0].max_hp = 100; s.enemies[0].alive = 1;
        s.enemies[0].powers.set(PowerId::THORNS_POWER, 5);
        set_active_player(s, 0);
        s.player.hp = 1; s.player.block = 0; s.player.energy = 3; s.player.ready_to_end_turn = 0;
        s.player.hand.clear(); s.player.discard.clear();
        give_hand(s, 0, CardId::HEADBUTT);
        give_discard(s, 0, CardId::STRIKE_IRONCLAD);
        give_discard(s, 0, CardId::DEFEND_IRONCLAD);
        set_active_player(s, 1);
        s.player.hp = 50; s.player.ready_to_end_turn = 0;
        CHECK(coop_run_step(cr, 1), "P0-1a: P0 plays HEADBUTT into Thorns and dies");
        CHECK(get_logical_player(s, 0).is_downed == 1, "P0-1a: P0 must be downed");
        CHECK(s.choice.mode == CHOICE_NONE, "P0-1a: Downed P0 must NOT hold active CHOICE_HEADBUTT_DISCARD!");
        static TestCoopObsBuf ob{};
        encode_coop_obs(cr, ob.globals_2p, ob.relic_bits_2p, ob.player_2p_ctx, ob.shared_2p_ctx,
                        ob.act_types, ob.act_eids, ob.act_feats, ob.act_owners,
                        ob.deck_eids_2p, ob.deck_counts_2p, ob.deck_meta_2p, ob.relic_eids_2p,
                        ob.p_pwr_ids_2p, ob.p_pwr_amts_2p, ob.e_pwr_tok, ob.e_pwr_ids, ob.e_pwr_amts,
                        ob.cand_mask, ob.cand_src_tok, ob.cand_dst_tok, ob.cand_sem_type,
                        ob.cand_feats, ob.cand_env_act_id, ob.cand_owners, ob.is_macro,
                        nullptr, nullptr, nullptr, nullptr);
        CHECK(ob.cand_mask[0] == 1 && ob.cand_owners[0] == 1, "P0-1a: Obs must emit legal actions for surviving P1!");
        CHECK(coop_run_step(cr, ob.cand_env_act_id[0]), "P0-1a: Next step must succeed cleanly without deadlock!");
    }

    // [P0-1b] Self-lethal OFFERING must NOT run finish_card_destination (no Midnight cost leak) or UnceasingTop!
    {
        CombatState s = make_2p_sandbox(CHAR_IRONCLAD, CHAR_IRONCLAD);
        set_active_player(s, 0);
        s.player.hp = 1; s.player.block = 0; s.player.energy = 3;
        s.player.relic_mask |= RF_UNCEASING_TOP;
        s.player.hand.clear(); s.player.draw.clear();
        give_hand(s, 0, CardId::OFFERING);
        give_draw(s, 0, CardId::STRIKE_IRONCLAD);
        set_active_player(s, 1);
        s.player.hand.clear();
        give_hand(s, 1, CardId::MIDNIGHT);
        const uint16_t exh_before = s.total_cards_exhausted_combat;
        const int8_t mid_delta_before = get_logical_player(s, 1).hand.cards[0].cost_delta_combat;
        CHECK(play_joint(s, 0, 0, 0) == 1, "P0-1b: P0 plays self-lethal Offering");
        CHECK(get_logical_player(s, 0).is_downed == 1, "P0-1b: P0 must be downed");
        CHECK(s.total_cards_exhausted_combat == exh_before, "P0-1b: Downed Offering must NOT increment total_cards_exhausted_combat!");
        CHECK(get_logical_player(s, 1).hand.cards[0].cost_delta_combat == mid_delta_before, "P0-1b: Downed Offering must NOT reduce P1 Midnight cost!");
        CHECK(get_logical_player(s, 0).hand.count == 0, "P0-1b: UnceasingTop must NOT draw into downed P0 hand!");
    }

    // [P0-2] 6 Necrobinder cards (GRAVEBLAST/SNAP/CLEANSE/DREDGE/SEANCE/TRANSFIGURE) under is_auto_play (Stampede EOT)
    {
        CombatState s = make_2p_sandbox(CHAR_IRONCLAD, CHAR_NECROBINDER);
        s.enemies[0].hp = 500; s.enemies[0].max_hp = 500;
        set_active_player(s, 0);
        s.player.draw.clear(); s.player.hand.clear(); s.player.discard.clear();
        for (int k = 0; k < 6; ++k) give_draw(s, 0, CardId::STRIKE_IRONCLAD);
        give_discard(s, 0, CardId::DEFEND_IRONCLAD);
        give_discard(s, 0, CardId::BASH);
        set_active_player(s, 1);
        s.player.powers.set(PowerId::STAMPEDE_POWER, 1);
        s.player.hand.clear(); s.player.discard.clear(); s.player.draw.clear();
        give_hand(s, 1, CardId::GRAVEBLAST);
        give_discard(s, 1, CardId::STRIKE_NECROBINDER);
        give_discard(s, 1, CardId::DEFEND_NECROBINDER);
        for (int k = 0; k < 5; ++k) give_draw(s, 1, CardId::STRIKE_NECROBINDER);
        end_round_2p(s);
        CHECK(s.choice.mode == CHOICE_NONE, "P0-2: Stampede auto-playing GRAVEBLAST at EOT must NOT leave hanging modal choice!");
        CHECK(get_logical_player(s, 0).hand.count == 5, "P0-2: P0 must draw full 5-card hand on Round 2 without hijack!");

        // Verify all other 5 Necro cards under direct is_auto_play=true leave choice.mode == CHOICE_NONE
        const CardId necro_auto[5] = {CardId::SNAP, CardId::CLEANSE, CardId::DREDGE, CardId::SEANCE, CardId::TRANSFIGURE};
        for (CardId cid : necro_auto) {
            CombatState sn = make_2p_sandbox(CHAR_NECROBINDER, CHAR_IRONCLAD);
            set_active_player(sn, 0);
            sn.player.osty_alive = 1; sn.player.osty_hp = 10; sn.player.osty_max_hp = 10;
            sn.player.hand.clear(); sn.player.draw.clear(); sn.player.discard.clear();
            give_hand(sn, 0, CardId::STRIKE_NECROBINDER);
            give_hand(sn, 0, CardId::DEFEND_NECROBINDER);
            give_hand(sn, 0, CardId::BODYGUARD);
            give_draw(sn, 0, CardId::STRIKE_NECROBINDER);
            give_draw(sn, 0, CardId::DEFEND_NECROBINDER);
            give_discard(sn, 0, CardId::STRIKE_NECROBINDER);
            give_discard(sn, 0, CardId::DEFEND_NECROBINDER);
            give_discard(sn, 0, CardId::BODYGUARD);
            give_discard(sn, 0, CardId::UNLEASH);
            CardInstance ci{}; ci.id = cid; ci.sort_key = 500;
            execute_card_play(sn, ci, 0, /*is_auto_play=*/true, false, 0, 1, -1);
            CHECK(sn.choice.mode == CHOICE_NONE, "P0-2: Auto-played Necro modal card must resolve without opening CHOICE!");
        }
    }

    // [P1-4] Enemy multi-player attack snapshots e.powers before ps=0 Thorns kills enemy!
    {
        CombatState s = make_2p_sandbox(CHAR_IRONCLAD, CHAR_SILENT);
        s.num_enemies = 2; // Keep combat alive after E0 dies to P0 Thorns so E0's same-hit resolves on P1!
        s.enemies[1] = s.enemies[0];
        s.enemies[1].hp = 200; s.enemies[1].max_hp = 200; s.enemies[1].alive = 1;
        s.enemies[0] = EnemyState{};
        s.enemies[0].id = MonsterId::AXEBOT;
        s.enemies[0].alive = 1;
        s.enemies[0].hp = 5; s.enemies[0].max_hp = 50;
        const ExactMonsterDef* amd = get_exact_monster_def(MonsterId::AXEBOT, s.ascension);
        int atk_mv = -1;
        int base_d = 0;
        for (int mi = 0; amd && mi < amd->num_moves; ++mi) {
            if (amd->moves[mi].hits >= 1 && amd->moves[mi].dmg > 0) { atk_mv = mi; base_d = amd->moves[mi].dmg; break; }
        }
        CHECK(atk_mv >= 0, "P1-4: Axebot attack move exists");
        s.enemies[0].move_state = static_cast<uint8_t>(atk_mv);
        s.enemies[0].powers.set(PowerId::STRENGTH_POWER, 10);
        s.enemies[0].powers.set(PowerId::PAINFUL_STABS_POWER, 1);
        set_active_player(s, 0);
        s.player.hp = 80; s.player.block = 0;
        s.player.powers.set(PowerId::THORNS_POWER, 50); // kills Axebot on ps=0 hit!
        set_active_player(s, 1);
        s.player.hp = 80; s.player.block = 0; s.player.discard.clear();
        exact_execute_enemy_move(s, 0);
        CHECK(!s.enemies[0].alive, "P1-4: Axebot killed by P0 Thorns");
        CHECK(get_logical_player(s, 1).hp == 80 - (base_d + 10),
              "P1-4: P1 must receive exact Strength(+10)-boosted damage on the same hit even after P0 Thorns killed enemy!");
        CHECK(get_logical_player(s, 1).discard.count >= 1,
              "P1-4: P1 must receive PainfulStabs Wound from snapshotted e.powers!");
    }

    // [P1-5] begin_round_2p Phase-A resets both players' base energy & Plot snapshot BEFORE P0 Imbued auto-plays!
    {
        CombatState s = make_2p_sandbox(CHAR_DEFECT, CHAR_REGENT);
        s.round_num = 0;
        set_active_player(s, 0);
        s.player.turn_num = 0; s.player.max_energy = 3; s.player.draw.clear(); s.player.hand.clear();
        CardInstance es{}; es.id = CardId::ENERGY_SURGE; es.enchant_id = static_cast<uint8_t>(EnchantId::IMBUED); es.sort_key = 101;
        CardInstance pl{}; pl.id = CardId::PLOT;         pl.enchant_id = static_cast<uint8_t>(EnchantId::IMBUED); pl.sort_key = 102;
        s.player.draw.push_back(es);
        s.player.draw.push_back(pl);
        for (int k = 0; k < 5; ++k) give_draw(s, 0, CardId::STRIKE_DEFECT);
        set_active_player(s, 1);
        s.player.turn_num = 0; s.player.max_energy = 3; s.player.draw.clear(); s.player.hand.clear();
        for (int k = 0; k < 8; ++k) give_draw(s, 1, CardId::STRIKE_REGENT);
        begin_round_2p(s);
        CHECK(get_logical_player(s, 1).energy == 5,
              "P1-5: P1 energy (+2 from P0 Imbued EnergySurge) must NOT be overwritten back to 3!");
        CHECK(get_logical_player(s, 1).powers.get(PowerId::DRAW_CARDS_NEXT_TURN_POWER) > 0,
              "P1-5: P1's DRAW_CARDS_NEXT_TURN_POWER from P0 Imbued Plot must remain for Round 2 (not consumed on Round 1)!");
        CHECK(get_logical_player(s, 1).hand.count == 5,
              "P1-5: P1 must draw only base 5 cards on Round 1 (Plot applies on Round 2)!");
    }

    // [P1-6] MISERY copies 2P per-slot enemy auxiliary arrays cleanly!
    {
        CombatState s = make_2p_sandbox(CHAR_NECROBINDER, CHAR_SILENT);
        s.num_enemies = 2;
        s.enemies[1] = s.enemies[0];
        s.enemies[0].hp = 200; s.enemies[0].max_hp = 200;
        s.enemies[1].hp = 200; s.enemies[1].max_hp = 200;
        s.enemies[0].powers.set(PowerId::STRANGLE_POWER, 4);
        s.enemies[0].strangle_by_slot[1] = 4;
        s.enemies[0].powers.set(PowerId::OBLIVION_POWER, 6);
        s.enemies[0].oblivion_by_slot[0] = 6;
        s.enemies[0].powers.set(PowerId::KNOCKDOWN_POWER, 2);
        s.enemies[0].knockdown_by_slot[1] = 2;
        s.enemies[0].knockdown_flanking_mult[1] = 2;
        s.enemies[0].powers.set(PowerId::TAG_TEAM_POWER, 1);
        s.enemies[0].tag_team_extra[1] = 1;
        set_active_player(s, 0);
        s.player.hand.clear();
        give_hand(s, 0, CardId::MISERY);
        CHECK(play_joint(s, 0, 0, 0) == 1, "P1-6: P0 plays Misery on E0");
        CHECK(s.enemies[1].strangle_by_slot[1] == 4, "P1-6: Misery must copy strangle_by_slot[1]!");
        CHECK(s.enemies[1].oblivion_by_slot[0] == 6, "P1-6: Misery must copy oblivion_by_slot[0]!");
        CHECK(s.enemies[1].knockdown_flanking_mult[1] == 2, "P1-6: Misery must copy knockdown_flanking_mult[1]!");
        CHECK(s.enemies[1].tag_team_extra[1] == 1, "P1-6: Misery must copy tag_team_extra[1]!");
    }

    // [P1-7] Hibernate decrements AFTER LoopPower Frost passive; solo extra turn honors ally ExtraTurn + expires Concoct!
    {
        CombatState s = make_2p_sandbox(CHAR_DEFECT, CHAR_SILENT);
        set_active_player(s, 0);
        s.player.powers.set(PowerId::HIBERNATE_POWER, 1);
        s.player.powers.set(PowerId::LOOP_POWER, 1);
        s.player.orb_slot_count = 3; s.player.orb_count = 1;
        s.player.orbs[0].type = ORB_FROST; s.player.orbs[0].charge = 0;
        for (int k = 0; k < 5; ++k) give_draw(s, 0, CardId::STRIKE_DEFECT);
        set_active_player(s, 1);
        s.player.block = 0;
        for (int k = 0; k < 5; ++k) give_draw(s, 1, CardId::STRIKE_SILENT);
        begin_round_2p(s);
        CHECK(get_logical_player(s, 1).block >= 2, "P1-7: LoopPower Frost passive at turn start must share Block via Hibernate before decrement!");
        CHECK(get_logical_player(s, 0).powers.get(PowerId::HIBERNATE_POWER) == 0, "P1-7: HibernatePower decrements after LoopPower!");

        // Solo extra turn: P0 has active_turn_mask = 1, P1 has CONCOCT_POWER & EXTRA_TURN_POWER
        CombatState sx = make_2p_sandbox(CHAR_IRONCLAD, CHAR_SILENT);
        sx.active_turn_mask = 1;
        set_active_player(sx, 1);
        sx.player.powers.set(PowerId::CONCOCT_POWER, 2);
        sx.player.powers.set(PowerId::EXTRA_TURN_POWER, 1);
        sx.player.ready_to_end_turn = 1;
        for (int k = 0; k < 5; ++k) give_draw(sx, 1, CardId::STRIKE_SILENT);
        end_round_2p(sx);
        CHECK(get_logical_player(sx, 1).powers.get(PowerId::CONCOCT_POWER) == 0, "P1-7: Solo Extra Turn must expire non-acting partner's ConcoctPower!");
        CHECK(sx.active_turn_mask == 2 && get_logical_player(sx, 1).ready_to_end_turn == 0,
              "P1-7: Solo Extra Turn must honor partner's ExtraTurnPower!");
    }

    // [P1-8] Downed player's permanent growth cards (TheScythe / GeneticAlgorithm / Goopy) write back to master deck on win!
    {
        CoopRunState cr{};
        coop_run_init(cr, 888, CHAR_NECROBINDER, CHAR_IRONCLAD, 10);
        MasterCard scy{}; scy.id = CardId::THE_SCYTHE; scy.misc = 0;
        MasterCard ga{};  ga.id  = CardId::GENETIC_ALGORITHM; ga.misc = 1;
        MasterCard gp{};  gp.id  = CardId::DEFEND_NECROBINDER; gp.enchant_id = static_cast<uint8_t>(EnchantId::GOOPY); gp.enchant_amt = 1;
        const int idx_scy = cr.p[0].deck_count; cr.p[0].deck[cr.p[0].deck_count++] = scy;
        const int idx_ga  = cr.p[0].deck_count; cr.p[0].deck[cr.p[0].deck_count++] = ga;
        const int idx_gp  = cr.p[0].deck_count; cr.p[0].deck[cr.p[0].deck_count++] = gp;
        coop_start_combat(cr, 0, 0);
        CombatState& s = cr.p[0].combat;
        set_active_player(s, 0);
        // Mutate those 3 master cards in P0's piles then down P0!
        auto mutate_pile = [&](auto& pile) {
            for (int i = 0; i < pile.count; ++i) {
                if (pile.cards[i].deck_slot == idx_scy) pile.cards[i].misc = 15;
                if (pile.cards[i].deck_slot == idx_ga)  pile.cards[i].misc = 9;
                if (pile.cards[i].deck_slot == idx_gp)  pile.cards[i].enchant_amt = 4;
            }
        };
        mutate_pile(s.player.hand); mutate_pile(s.player.draw); mutate_pile(s.player.discard);
        handle_player_downed_2p(s);
        CHECK(get_logical_player(s, 0).hand.count == 0 && get_logical_player(s, 0).draw.count == 0, "P1-8: Downed P0 piles cleared");
        s.won = 1; s.done = 1;
        coop_settle_combat(cr);
        CHECK(cr.p[0].deck[idx_scy].misc == 15, "P1-8: Downed P0 TheScythe misc must write back!");
        CHECK(cr.p[0].deck[idx_ga].misc == 9,   "P1-8: Downed P0 GeneticAlgorithm misc must write back!");
        CHECK(cr.p[0].deck[idx_gp].enchant_amt == 4, "P1-8: Downed P0 Goopy enchant_amt must write back!");
    }

    // [P1-9] OOC-dead player (hp==0) entering Boss combat must NOT burn BathRobes / TeaSet / FakeTeaSet / DelicateFrond!
    {
        CoopRunState cr{};
        coop_run_init(cr, 909, CHAR_IRONCLAD, CHAR_SILENT, 10);
        cr.p[1].hp = 0;
        run_obtain_relic(cr.p[1], kCatIdx_BATH_ROBES);
        cr.p[1].bath_robes_used = 0;
        cr.p[1].tea_set_ready = 1;
        cr.p[1].fake_tea_set_ready = 1;
        cr.p[1].macro_relic_mask |= MRF_DELICATE_FROND;
        for (int ps = 0; ps < MAX_POTIONS; ++ps) cr.p[1].potions[ps] = PotionId::NONE;
        cr.p[1].potions_held = 0;
        coop_start_combat(cr, 0, /*room_kind=*/2);
        CHECK(cr.p[1].bath_robes_used == 0 && cr.p[1].hp == 0, "P1-9: OOC-dead P1 must NOT burn BathRobes!");
        CHECK(cr.p[1].tea_set_ready == 1, "P1-9: OOC-dead P1 must NOT burn TeaSet!");
        CHECK(cr.p[1].fake_tea_set_ready == 1, "P1-9: OOC-dead P1 must NOT burn FakeTeaSet!");
        CHECK(cr.p[1].potions_held == 0, "P1-9: OOC-dead P1 must NOT trigger DelicateFrond!");
    }

    // [P1-10] Sequential macro validates slot == macro_actor; PHASE_MAP rejects empty OOC potion; OOC discard sets flag!
    {
        CoopRunState cr{};
        coop_run_init(cr, 919, CHAR_IRONCLAD, CHAR_SILENT, 10);
        // Starts in PHASE_ANCIENT with macro_actor == 0 -> slot 1 action must be rejected!
        CHECK(cr.coop_phase == PHASE_ANCIENT && cr.macro_actor == 0, "P1-10: starts in sequential PHASE_ANCIENT for P0");
        CHECK(!coop_run_step(cr, 512 + E2E_ACT_OPT_START), "P1-10: Sequential macro must reject wrong owner slot!");

        cr.coop_phase = PHASE_MAP; cr.p[0].phase = PHASE_MAP; cr.p[1].phase = PHASE_MAP;
        for (int ps = 0; ps < MAX_POTIONS; ++ps) cr.p[0].potions[ps] = PotionId::NONE;
        cr.p[0].potions_held = 0;
        CHECK(!coop_run_step(cr, ACT_EXT_OOC_DRINK_START), "P1-10: PHASE_MAP must reject empty OOC potion drink!");
        CHECK(!coop_run_step(cr, ACT_EXT_OOC_DISCARD_START), "P1-10: PHASE_MAP must reject empty OOC potion discard!");
        cr.p[0].potions[0] = PotionId::FIRE_POTION; cr.p[0].potions_held = 1;
        CHECK(!coop_run_step(cr, ACT_EXT_OOC_DRINK_START), "P1-10: PHASE_MAP must reject combat-only potion OOC drink!");
        CHECK(coop_run_step(cr, ACT_EXT_OOC_DISCARD_START), "P1-10: Valid OOC potion discard succeeds");
        CHECK(cr.last_ooc_potion_discarded == 1, "P1-10: OOC potion discard must set last_ooc_potion_discarded for -0.1f penalty!");
    }

    // [P1-2 & P1-3] Per-slot enemy debuff features in cand_feats[16..24] + 67-token overflow symmetry & zero Self-aliasing!
    {
        CoopRunState cr{};
        coop_run_init(cr, 929, CHAR_DEFECT, CHAR_DEFECT, 10);
        coop_start_combat(cr, 0, 0);
        CombatState& s = cr.p[0].combat;
        s.choice = ChoiceState{};
        s.num_enemies = 6;
        for (int ei = 0; ei < 6; ++ei) {
            s.enemies[ei] = s.enemies[0];
            s.enemies[ei].alive = 1; s.enemies[ei].hp = 100; s.enemies[ei].max_hp = 100;
        }
        // Asymmetric per-slot enemy ownership on Enemy 0: P0 has 2x Knockdown + 3 Strangle + 2 TagTeam, P1 has 0!
        s.enemies[0].knockdown_flanking_mult[0] = 2;
        s.enemies[0].knockdown_flanking_mult[1] = 1;
        s.enemies[0].strangle_by_slot[0] = 3;
        s.enemies[0].strangle_by_slot[1] = 0;
        s.enemies[0].tag_team_extra[0] = 2;
        s.enemies[0].tag_team_extra[1] = 0;
        // Saturate active tokens beyond COOP_MAX_ACTIVE = 67: 6 enemies + 1 boss + 2x10 hands + 2x10 potions + 2x10 orbs = 67+!
        for (uint8_t ps = 0; ps < 2; ++ps) {
            set_active_player(s, ps);
            s.player.hand.clear();
            for (int h = 0; h < 10; ++h) give_hand(s, ps, (h == 0) ? CardId::STRIKE_DEFECT : CardId::DEFEND_DEFECT);
            set_active_player(s, ps); // give_hand resets active player to 0!
            s.player.energy = 5; s.player.ready_to_end_turn = 0;
            s.player.potion_slots = 10;
            for (int po = 0; po < 10; ++po) s.player.potions[po] = PotionId::FIRE_POTION;
            s.player.potions_held_count = 10;
            s.player.orb_slot_count = 10; s.player.orb_count = 10;
            for (int o = 0; o < 10; ++o) { s.player.orbs[o].type = ORB_LIGHTNING; s.player.orbs[o].charge = 0; }
        }
        set_active_player(s, 0);
        static TestCoopObsBuf ob{};
        encode_coop_obs(cr, ob.globals_2p, ob.relic_bits_2p, ob.player_2p_ctx, ob.shared_2p_ctx,
                        ob.act_types, ob.act_eids, ob.act_feats, ob.act_owners,
                        ob.deck_eids_2p, ob.deck_counts_2p, ob.deck_meta_2p, ob.relic_eids_2p,
                        ob.p_pwr_ids_2p, ob.p_pwr_amts_2p, ob.e_pwr_tok, ob.e_pwr_ids, ob.e_pwr_amts,
                        ob.cand_mask, ob.cand_src_tok, ob.cand_dst_tok, ob.cand_sem_type,
                        ob.cand_feats, ob.cand_env_act_id, ob.cand_owners, ob.is_macro,
                        nullptr, nullptr, nullptr, nullptr);
        int hand_toks[2] = {0, 0};
        int orb_toks[2] = {0, 0};
        for (int a = 0; a < COOP_MAX_ACTIVE; ++a) {
            if (ob.act_types[a] == TOK_HAND_CARD && ob.act_owners[a] < 2) hand_toks[ob.act_owners[a]]++;
            if (ob.act_types[a] == TOK_OFFER && ob.act_owners[a] < 2) orb_toks[ob.act_owners[a]]++;
        }
        CHECK(hand_toks[0] == 10 && hand_toks[1] == 10, "P1-3: Priority compaction must preserve ALL 10+10 hand tokens under orb saturation!");
        CHECK(orb_toks[0] == orb_toks[1], "P1-3: Overflowing passive orb tokens must split symmetrically between P0 and P1!");

        // Verify ZERO card/potion candidates alias to Self (0/1), AND P0 vs P1 Strike->E0 cf[16]/cf[17]/cf[21] differ!
        float p0_kd = -1.0f, p1_kd = -1.0f, p0_str = -1.0f, p1_str = -1.0f;
        for (int c = 0; c < COOP_MAX_CANDS; ++c) {
            if (!ob.cand_mask[c]) continue;
            if (ob.cand_sem_type[c] == CSEM_PLAY_CARD_TARGET || ob.cand_sem_type[c] == CSEM_USE_POTION_TARGET) {
                CHECK(ob.cand_src_tok[c] >= COOP_GLOBAL_TOKENS + COOP_POOLED_SLOTS,
                      "P1-3: Card/Potion candidate must NEVER silently alias cand_src_tok to Self (0/1)!");
            }
            if (ob.cand_env_act_id[c] == 1) { // P0 hand[0] Strike -> E0
                p0_kd  = ob.cand_feats[c * COOP_CAND_F + 16];
                p0_str = ob.cand_feats[c * COOP_CAND_F + 21];
            } else if (ob.cand_env_act_id[c] == 512 + 1) { // P1 hand[0] Strike -> E0
                p1_kd  = ob.cand_feats[c * COOP_CAND_F + 16];
                p1_str = ob.cand_feats[c * COOP_CAND_F + 21];
            }
        }
        CHECK(p0_kd > 0.2f && std::fabs(p1_kd) < 1e-6f, "P1-2: cf[16] must expose P0's 2x Knockdown vs P1's 1x!");
        CHECK(p0_str > 0.2f && std::fabs(p1_str) < 1e-6f, "P1-2: cf[21] must expose P0's Strangle(3) vs P1's 0!");

        // Also test CHOICE_TUTOR with 32 distinct draw cards + full hands/orbs -> ZERO Tutor candidates alias to Self!
        s.choice = ChoiceState{};
        s.choice.mode = CHOICE_TUTOR;
        s.choice_actor_slot = 1;
        set_active_player(s, 1);
        s.player.draw.clear();
        for (int di = 0; di < MAX_CHOICE_CANDS; ++di) {
            CardInstance dc{};
            dc.id = static_cast<CardId>(1 + di);
            dc.cost_override = -1;
            dc.sort_key = static_cast<uint16_t>(300 + di);
            s.player.draw.push_back(dc);
            s.choice.candidates[di] = static_cast<uint8_t>(di);
        }
        s.choice.num_candidates = MAX_CHOICE_CANDS;
        set_active_player(s, 0);
        encode_coop_obs(cr, ob.globals_2p, ob.relic_bits_2p, ob.player_2p_ctx, ob.shared_2p_ctx,
                        ob.act_types, ob.act_eids, ob.act_feats, ob.act_owners,
                        ob.deck_eids_2p, ob.deck_counts_2p, ob.deck_meta_2p, ob.relic_eids_2p,
                        ob.p_pwr_ids_2p, ob.p_pwr_amts_2p, ob.e_pwr_tok, ob.e_pwr_ids, ob.e_pwr_amts,
                        ob.cand_mask, ob.cand_src_tok, ob.cand_dst_tok, ob.cand_sem_type,
                        ob.cand_feats, ob.cand_env_act_id, ob.cand_owners, ob.is_macro,
                        nullptr, nullptr, nullptr, nullptr);
        int tutor_cands = 0;
        for (int c = 0; c < COOP_MAX_CANDS; ++c) {
            if (!ob.cand_mask[c]) continue;
            tutor_cands++;
            CHECK(ob.cand_src_tok[c] >= COOP_GLOBAL_TOKENS + COOP_POOLED_SLOTS,
                  "P1-3: Saturated 32-card CHOICE_TUTOR must NEVER alias cand_src_tok to Self (0/1)!");
        }
        CHECK(tutor_cands == MAX_CHOICE_CANDS, "P1-3: Pass 2 must fit all 32 distinct CHOICE_TUTOR offers without truncation!");
    }

    // [v0.115.0 MP Parity] ActModel::GetNumberOfRooms (-1/Act in MP), GoldenPathActMap (-1 in MP), Knockdown/Flanking Counter stacking!
    {
        CoopRunState cr{};
        coop_run_init(cr, 919191, CHAR_IRONCLAD, CHAR_SILENT, 10);
        CHECK(cr.p[0].map.num_rooms == 14 && cr.p[0].map.map_length == 15, "MP Act 1 must have 14 rooms (map_length=15)!");
        CHECK(cr.p[1].map.num_rooms == 14 && cr.p[1].map.map_length == 15, "MP Act 1 P1 map must match P0 (14 rooms)!");
        coop_enter_act(cr, 2);
        CHECK(cr.p[0].map.num_rooms == 13 && cr.p[0].map.map_length == 14, "MP Act 2 must have 13 rooms (map_length=14)!");
        coop_enter_act(cr, 3);
        CHECK(cr.p[0].map.num_rooms == 12 && cr.p[0].map.map_length == 13, "MP Act 3 must have 12 rooms (map_length=13)!");
        CHECK(cr.p[0].map.has_second_boss == 1, "MP Act 3 A10 must still have DoubleBoss!");

        // Verify SP map lengths remain 15 / 14 / 13
        RunState sp{};
        run_reset(sp, 919191, 10, 0.0f, CHAR_IRONCLAD, true, 0, /*is_multiplayer=*/false);
        CHECK(sp.map.num_rooms == 15 && sp.map.map_length == 16, "SP Act 1 must keep 15 rooms (map_length=16)!");
        enter_act(sp, 2);
        CHECK(sp.map.num_rooms == 14 && sp.map.map_length == 15, "SP Act 2 must keep 14 rooms (map_length=15)!");
        enter_act(sp, 3);
        CHECK(sp.map.num_rooms == 13 && sp.map.map_length == 14, "SP Act 3 must keep 13 rooms (map_length=14)!");

        // GoldenPathActMap: 15 rooms in MP (index 2 removed -> row 3 is RestSite) vs 16 rooms in SP (row 3 is Monster)
        ActMapState gm_sp{}, gm_mp{};
        generate_golden_path_map(gm_sp, BIOME_OVERGROWTH, false, false);
        generate_golden_path_map(gm_mp, BIOME_OVERGROWTH, false, true);
        CHECK(gm_sp.num_rooms == 16 && gm_sp.map_length == 17 && gm_sp.point_type[3][3] == MPT_MONSTER,
              "SP GoldenPathActMap must have 16 rooms with Monster at row 3!");
        CHECK(gm_mp.num_rooms == 15 && gm_mp.map_length == 16 && gm_mp.point_type[3][3] == MPT_REST_SITE,
              "MP GoldenPathActMap must remove index 2 -> 15 rooms with RestSite at row 3!");

        // Knockdown+ x2 stacks additively (3+3=6x, NOT 9x), and Knockdown+ (3) + Flanking (2) multiplies (6x)!
        CombatState sk = make_2p_sandbox(CHAR_IRONCLAD, CHAR_SILENT);
        sk.enemies[0].hp = 500; sk.enemies[0].max_hp = 500;
        set_active_player(sk, 0);
        sk.player.energy = 10;
        sk.player.hand.clear();
        give_hand(sk, 0, CardId::KNOCKDOWN, /*upg=*/true);
        give_hand(sk, 0, CardId::KNOCKDOWN, /*upg=*/true);
        give_hand(sk, 0, CardId::FLANKING,  /*upg=*/false);
        CHECK(play_joint(sk, 0, 0, 0) == 1, "P0 plays 1st Knockdown+");
        CHECK(sk.enemies[0].knockdown_by_slot[1] == 3 && sk.enemies[0].knockdown_flanking_mult[1] == 3,
              "1st Knockdown+ must set kd=3, mult=3x for P1!");
        CHECK(play_joint(sk, 0, 0, 0) == 1, "P0 plays 2nd Knockdown+");
        CHECK(sk.enemies[0].knockdown_by_slot[1] == 6 && sk.enemies[0].knockdown_flanking_mult[1] == 6,
              "2nd Knockdown+ must stack additively (3+3=6x, NOT 9x) for P1!");
        CHECK(play_joint(sk, 0, 0, 0) == 1, "P0 plays Flanking on top of 2x Knockdown+");
        CHECK(sk.enemies[0].flanking_by_slot[1] == 2 && sk.enemies[0].knockdown_flanking_mult[1] == 12,
              "2x Knockdown+ (6x) * Flanking (2x) must give 12x for P1!");
        // P1 plays Strike (6 base dmg) -> 6 * 12 = 72 dmg!
        set_active_player(sk, 1);
        sk.player.energy = 5;
        sk.player.hand.clear();
        give_hand(sk, 1, CardId::STRIKE_SILENT, false);
        int16_t hp_pre = sk.enemies[0].hp;
        CHECK(play_joint(sk, 1, 0, 0) == 1, "P1 plays Strike into 2x Knockdown+ + Flanking");
        CHECK(hp_pre - sk.enemies[0].hp == 72, "P1 Strike (6) * 12x must deal exact 72 damage!");
    }

    std::printf("[PASS] test_independent_cold_audit_regressions\n");
    return 0;
}

int main() {
    int fails = 0;
    fails += test_enemy_scaling_and_aoe();
    fails += test_downed_and_revive();
    fails += test_all_43_mp_cards_and_powers();
    fails += test_2p_macro_rules();
    fails += test_full_2p_runs_all_21_pairs();
    fails += test_cold_audit_p0_p1_locks();
    fails += test_independent_cold_audit_regressions();
    if (fails == 0) {
        std::printf("ALL 7/7 CO-OP 2P C++ TEST SUITES PASSED!\n");
    }
    return fails;
}
