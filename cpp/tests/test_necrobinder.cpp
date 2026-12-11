// Comprehensive C++20 verification suite for The Necrobinder (STS2 v0.114.0)
// Covers: starter kit, Ancients, pools, Osty lifecycle/interception/overflow/attacks,
// Doom (enemy & player, Regen-before-Doom, BookRepairKnife, EndOfDays, UndyingSigil),
// Souls & Ethereal synergies, all 7 modal choices + No-S/L determinization,
// TheScythe & ForbiddenGrimoire cross-combat persistence, 9 relics, 3 potions,
// Obs encoding, TT hashing, LoopSigV3, and Lethal solver.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "sts2/obs/obs_encoder.hpp"
#include "sts2/search/lethal_solver.hpp"
#include "sts2/search/mcts_tree.hpp"

using namespace sts2;

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg)                                                   \
    do {                                                                   \
        if (!(cond)) {                                                     \
            std::printf("  [FAIL] %s (line %d)\n", msg, __LINE__);         \
            return false;                                                  \
        }                                                                  \
    } while (0)

static void run_test(const char* name, bool (*fn)()) {
    if (fn()) {
        std::printf("[PASS] %s\n", name);
        g_pass++;
    } else {
        std::printf("[FAIL] %s\n", name);
        g_fail++;
    }
}

static CardInstance mk_card(CardId id, bool upg = false, uint8_t ench_id = 0, uint8_t ench_amt = 0) {
    CardInstance c{};
    c.id = id;
    c.cost_override = -1;
    if (upg) c.flags |= CF_UPGRADED;
    c.enchant_id = ench_id;
    c.enchant_amt = ench_amt;
    return c;
}

static void setup_necro_combat(
    CombatState& s,
    const std::vector<CardInstance>& hand_cards,
    const std::vector<CardInstance>& draw_cards = {},
    int num_enemies = 1,
    int16_t enemy_hp = 100,
    uint16_t necro_relic_mask = 0,
    int8_t energy = 10,
    int16_t osty_hp = 0)
{
    std::memset(&s, 0, sizeof(CombatState));
    s.shuffle_rng.seed(12345ULL);
    s.combat_rng.seed(23456ULL);
    s.monster_ai_rng.seed(34567ULL);
    s.target_rng.seed(45678ULL);
    s.card_select_rng.seed(56789ULL);
    s.round_num = 1;
    s.floor_num = 10;
    s.potions_enabled = true;

    auto& p = s.player;
    p.character = CHAR_NECROBINDER;
    p.is_player_turn = 1;
    p.necro_relic_mask = necro_relic_mask;
    p.hp = 66;
    p.max_hp = 66;
    p.energy = energy;
    p.max_energy = energy;
    p.potion_slots = 3;
    for (int i = 0; i < MAX_POTIONS; ++i) p.potions[i] = PotionId::NONE;
    if (osty_hp > 0) {
        p.osty_hp = osty_hp;
        p.osty_max_hp = osty_hp;
        p.osty_alive = 1;
        p.osty_ever_summoned = 1;
    }

    uint16_t sk = 1;
    for (auto c : hand_cards) {
        c.sort_key = sk++;
        if (c.cost_override == 0 && !(c.flags & CF_FREE_TURN)) c.cost_override = -1;
        p.hand.push_back(c);
    }
    for (auto c : draw_cards) {
        c.sort_key = sk++;
        if (c.cost_override == 0 && !(c.flags & CF_FREE_TURN)) c.cost_override = -1;
        p.draw.push_back(c);
    }
    s.next_sort_key = sk;

    s.num_enemies = static_cast<uint8_t>(num_enemies);
    for (int i = 0; i < num_enemies; ++i) {
        auto& e = s.enemies[i];
        e.id = MonsterId::SNAPPING_JAXFRUIT;
        e.alive = 1;
        e.hp = enemy_hp;
        e.max_hp = enemy_hp;
        e.intent_type = INTENT_ATTACK;
        e.intent_dmg = 20;
        e.intent_hits = 1;
        e.slot_idx = static_cast<uint8_t>(i);
        e.ai_rng.seed(1000ULL + static_cast<uint64_t>(i));
    }
    s.enemy_total_max_hp = static_cast<int16_t>(num_enemies * enemy_hp);
}

static bool test_1_starter_ancients_and_pools() {
    RunState r0{}, r10{};
    run_reset(r0, 1001ULL, 0, 0.0f, CHAR_NECROBINDER);
    run_reset(r10, 1001ULL, 10, 0.0f, CHAR_NECROBINDER);

    CHECK(r0.character == CHAR_NECROBINDER, "r0.character == CHAR_NECROBINDER");
    CHECK(r0.max_hp == 66 && r0.hp == 66, "A0 Necrobinder starts at 66/66 HP");
    CHECK(r10.max_hp == 66 && r10.hp == 52, "A10 Necrobinder starts at 52/66 HP (truncated 66*0.8=52.8)");
    CHECK(r0.gold == 99 && r0.base_max_energy == 3 && r0.potion_slots == 3, "Starter gold/energy/potions");
    CHECK(r0.deck_count == 10, "A0 Necrobinder starts with 10 cards");
    CHECK(r10.deck_count == 11, "A10 Necrobinder starts with 11 cards (incl. AscendersBane)");
    CHECK(r0.num_relics == 1 && r0.relic_ids[0] == RelicId::BOUND_PHYLACTERY, "Starts with BoundPhylactery");
    CHECK((r0.necro_relic_mask & NRF_BOUND_PHYLACTERY) != 0, "NRF_BOUND_PHYLACTERY set");
    CHECK(r0.has_burning_blood == 0 && r0.silent_relic_mask == 0 && r0.fool_relic_mask == 0, "No other starter relics");

    int ns = 0, nd = 0, nb = 0, nu = 0;
    for (int i = 0; i < r0.deck_count; ++i) {
        if (r0.deck[i].id == CardId::STRIKE_NECROBINDER) ns++;
        else if (r0.deck[i].id == CardId::DEFEND_NECROBINDER) nd++;
        else if (r0.deck[i].id == CardId::BODYGUARD) nb++;
        else if (r0.deck[i].id == CardId::UNLEASH) nu++;
    }
    CHECK(ns == 4 && nd == 4 && nb == 1 && nu == 1, "Starter deck: 4 Strike, 4 Defend, 1 Bodyguard, 1 Unleash");

    MasterCard mc_sn{CardId::STRIKE_NECROBINDER}, mc_dn{CardId::DEFEND_NECROBINDER},
               mc_bg{CardId::BODYGUARD}, mc_ul{CardId::UNLEASH}, mc_fg{CardId::FORBIDDEN_GRIMOIRE};
    CHECK(is_card_basic_master(mc_sn) && is_card_basic_master(mc_dn) &&
          is_card_basic_master(mc_bg) && is_card_basic_master(mc_ul),
          "All 4 Necro basic cards recognized by is_card_basic_master");
    CHECK(is_card_enchantable_with(mc_sn, EnchantId::SPIRAL) && is_card_enchantable_with(mc_dn, EnchantId::SPIRAL) &&
          !is_card_enchantable_with(mc_ul, EnchantId::SPIRAL),
          "Spiral allowed on StrikeNecrobinder/DefendNecrobinder only");
    CHECK(!is_card_removable_master(mc_fg), "ForbiddenGrimoire is Eternal (non-removable)");
    CHECK(is_transform_colorless_source(CardId::PROTECTOR) && is_transform_colorless_source(CardId::FORBIDDEN_GRIMOIRE),
          "Necro Ancient cards transform to Colorless");
    CHECK(get_potion_rarity_code(PotionId::POTION_OF_DOOM) == 2 &&
          get_potion_rarity_code(PotionId::BONE_BREW) == 3 &&
          get_potion_rarity_code(PotionId::POT_OF_GHOULS) == 4,
          "Necro potion rarities exact");

    // TouchOfOrobas: BoundPhylactery -> PhylacteryUnbound (and clears owned_necro_catalog_bits bit!)
    run_obtain_relic(r0, kCatIdx_TOUCH_OF_OROBAS);
    CHECK((r0.necro_relic_mask & NRF_PHYLACTERY_UNBOUND) != 0, "TouchOfOrobas grants NRF_PHYLACTERY_UNBOUND");
    CHECK((r0.necro_relic_mask & NRF_BOUND_PHYLACTERY) == 0, "TouchOfOrobas replaces NRF_BOUND_PHYLACTERY");
    CHECK(!run_has_catalog_relic(r0, kCatIdx_BOUND_PHYLACTERY), "TouchOfOrobas clears BOUND_PHYLACTERY owned bit");

    // ArchaicTooth: Unleash -> Protector
    run_obtain_relic(r0, kCatIdx_ARCHAIC_TOOTH);
    bool has_prot = false, has_unl = false;
    for (int i = 0; i < r0.deck_count; ++i) {
        if (r0.deck[i].id == CardId::PROTECTOR) has_prot = true;
        if (r0.deck[i].id == CardId::UNLEASH) has_unl = true;
    }
    CHECK(has_prot && !has_unl, "ArchaicTooth transforms Unleash -> Protector");

    // DustyTome: ForbiddenGrimoire+
    run_obtain_relic(r0, kCatIdx_DUSTY_TOME);
    bool has_fg_upg = false;
    for (int i = 0; i < r0.deck_count; ++i) {
        if (r0.deck[i].id == CardId::FORBIDDEN_GRIMOIRE && r0.deck[i].upgraded) has_fg_upg = true;
    }
    CHECK(has_fg_upg, "DustyTome grants ForbiddenGrimoire+");

    // Pool isolation: 200 rewards + 50 shops + 100 relics -> ZERO off-class cards/relics/potions
    for (int t = 0; t < 200; ++t) {
        populate_card_reward(r10, t % 3);
        for (int i = 0; i < r10.num_card_offers; ++i) {
            CHECK(is_necrobinder_supported_card(r10.card_offers[i].id), "Card reward strictly in Necro/Neutral pool");
        }
    }
    for (int t = 0; t < 50; ++t) {
        enter_shop_room(r10);
        for (int i = 0; i < 7; ++i) {
            if (r10.shop.cards[i].id != CardId::NONE) {
                CHECK(is_necrobinder_supported_card(r10.shop.cards[i].id), "Shop card strictly in Necro/Neutral pool");
            }
        }
        uint16_t rcat = roll_relic_from_bag(r10, r10.reward_rng, 0, false, false);
        if (rcat != 0xFFFF) {
            RelicId rid = get_catalog_relic_id(rcat);
            CHECK(!is_ironclad_class_relic(rid) && !is_silent_class_relic(rid) && !is_fool_class_relic(rid),
                  "Necro relic bag never yields IC/Silent/Fool class relics");
        }
    }
    // Ironclad never sees Necro class relics
    RunState ric{};
    run_reset(ric, 5555ULL, 10, 0.0f, CHAR_IRONCLAD);
    for (int t = 0; t < 80; ++t) {
        uint16_t rcat = roll_relic_from_bag(ric, ric.reward_rng, 0, false, false);
        if (rcat != 0xFFFF) {
            CHECK(!is_necro_class_relic(get_catalog_relic_id(rcat)), "Ironclad never sees Necro class relics");
        }
    }
    return true;
}

static bool test_2_osty_lifecycle_and_interception() {
    // 2a. BoundPhylactery T1 summon 1, T2 summon +1
    RunState r{};
    run_reset(r, 2002ULL, 0, 0.0f, CHAR_NECROBINDER);
    start_run_combat(r, 0, 0, 0);
    CHECK(r.combat.player.osty_alive == 1 && r.combat.player.osty_hp == 1 && r.combat.player.osty_max_hp == 1,
          "BoundPhylactery summons Osty 1/1 on Turn 1");

    // 2b. PhylacteryUnbound T1 summon 5 + 2 = 7
    run_reset(r, 2003ULL, 0, 0.0f, CHAR_NECROBINDER);
    run_obtain_relic(r, kCatIdx_TOUCH_OF_OROBAS);
    start_run_combat(r, 0, 0, 0);
    CHECK(r.combat.player.osty_alive == 1 && r.combat.player.osty_hp == 7 && r.combat.player.osty_max_hp == 7,
          "PhylacteryUnbound summons Osty 7/7 on Turn 1 (5 BeforeCombatStart + 2 Turn1)");

    // 2c. Powered attack interception: Block -> Osty -> Overflow to Player (before Player Buffer/Intangible!)
    CombatState s{};
    setup_necro_combat(s, {mk_card(CardId::MELANCHOLY)}, {}, 1, 100, 0, 10, /*osty_hp=*/10);
    s.player.block = 5;
    s.player.powers.set(PowerId::BUFFER_POWER, 1);
    s.player.powers.set(PowerId::NECRO_MASTERY_POWER, 1);
    // Incoming 18 powered attack: 5 absorbed by Block -> 13 hits Osty (10 HP dies, NecroMastery deals 10 AoE!) -> 3 overflows to Player -> absorbed by Buffer!
    int16_t hp_before = s.player.hp;
    deal_damage_to_player(s, 18, /*unblockable=*/false, /*is_powered_attack=*/true);
    CHECK(s.player.block == 0, "Block consumed first");
    CHECK(s.player.osty_alive == 0 && s.player.osty_hp == 0, "Osty dies intercepting 13 dmg");
    CHECK(s.enemies[0].hp == 90, "NecroMastery dealt 10 AoE dmg equal to Osty HP lost");
    CHECK(s.player.hp == hp_before && s.player.powers.get(PowerId::BUFFER_POWER) == 0,
          "Overflow 3 dmg routed to player and blocked by Buffer (NOT lost to Osty)");
    CHECK(s.player.hand.cards[0].cost_delta_combat == -1, "Melancholy reduced cost by -1 when Osty died");

    // 2d. Reviving dead Osty resets osty_max_hp to summon amount (NOT old max_hp=10!)
    summon_osty(s, 4);
    CHECK(s.player.osty_alive == 1 && s.player.osty_hp == 4 && s.player.osty_max_hp == 4,
          "Reviving dead Osty resets osty_max_hp to summon amount (4)");

    // 2e. Unpowered damage bypasses Osty
    int16_t hp_before2 = s.player.hp;
    deal_damage_to_player(s, 5, /*unblockable=*/false, /*is_powered_attack=*/false);
    CHECK(s.player.osty_hp == 4 && s.player.hp == hp_before2 - 5, "Unpowered damage bypasses Osty");
    return true;
}

static bool test_3_osty_attacks_and_modifiers() {
    CombatState s{};
    setup_necro_combat(
        s,
        {mk_card(CardId::UNLEASH), mk_card(CardId::FLATTEN), mk_card(CardId::RATTLE),
         mk_card(CardId::HIGH_FIVE), mk_card(CardId::SACRIFICE)},
        {}, 2, 100, NRF_BONE_FLUTE, 10, /*osty_hp=*/10);
    // Give player Strength +5, Vigor +10, Calcify +4, Lethality +50%
    s.player.powers.set(PowerId::STRENGTH_POWER, 5);
    s.player.powers.set(PowerId::VIGOR_POWER, 10);
    s.player.powers.set(PowerId::CALCIFY_POWER, 4);
    s.player.powers.set(PowerId::LETHALITY_POWER, 50);

    // Unleash: base 6 + osty_hp 10 = 16; Osty ignores Str/Vigor, gets Calcify (+4 -> 20) & Lethality (1st attack -> 30)!
    CHECK(step_action(s, 1 + 0 * 6 + 0), "Play Unleash on enemy 0");
    CHECK(s.enemies[0].hp == 70, "Unleash dealt (6+10+4)*1.5 = 30 (ignored Str/Vigor, applied Calcify+Lethality)");
    CHECK(s.player.powers.get(PowerId::VIGOR_POWER) == 10, "Osty attack did NOT consume Vigor");
    CHECK(s.player.block == 2, "BoneFlute granted +2 Block after Osty attack");
    CHECK(s.player.osty_attacks_turn == 1, "osty_attacks_turn incremented to 1");
    // Flatten (now index 0) should cost 0 this turn!
    CHECK(get_card_cost_in_combat(s, s.player.hand.cards[0]) == 0, "Flatten reduced to 0 cost after Osty attack");

    // Rattle (now index 1): 1 + osty_attacks_turn(1) = 2 hits of (7 + Calcify 4 = 11) = 22 dmg (no Lethality on 2nd attack)
    CHECK(step_action(s, 1 + 1 * 6 + 0), "Play Rattle on enemy 0");
    CHECK(s.enemies[0].hp == 48, "Rattle dealt 2 hits * 11 = 22 dmg");
    CHECK(s.player.block == 4, "BoneFlute granted +2 Block on Rattle AttackCommand");

    // HighFive (now index 1: hand is [Flatten, HighFive, Sacrifice]): AoE Osty 11 + 4 = 15 dmg + 2 Vulnerable to all
    CHECK(step_action(s, 1 + 1 * 6 + 0), "Play HighFive");
    CHECK(s.enemies[0].hp == 33 && s.enemies[1].hp == 85, "HighFive dealt 15 AoE dmg");
    CHECK(s.enemies[0].powers.get(PowerId::VULNERABLE_POWER) == 2 && s.enemies[1].powers.get(PowerId::VULNERABLE_POWER) == 2,
          "HighFive applied 2 Vulnerable to all enemies");

    // Sacrifice (now index 1: hand is [Flatten, Sacrifice]): kills Osty (max_hp=10), gains 3*10 = 30 card block
    CHECK(step_action(s, 1 + 1 * 6 + 0), "Play Sacrifice");
    CHECK(s.player.osty_alive == 0, "Sacrifice killed Osty");
    CHECK(s.player.block == 36, "Sacrifice gained 30 Block (4 + 2 from HighFive BoneFlute + 30 = 36)");

    // HighFive unplayable without Osty!
    s.player.hand.push_back(mk_card(CardId::HIGH_FIVE));
    CHECK(!can_play_card_untargeted(s, s.player.hand.count - 1), "HighFive unplayable when Osty is dead");
    return true;
}

static bool test_4_doom_mechanics_and_relics() {
    // 4a. Regen heals BEFORE Doom kill check; BookRepairKnife heals 3 on non-minion Doom kill
    CombatState s{};
    setup_necro_combat(s, {mk_card(CardId::SCOURGE), mk_card(CardId::DEATHS_DOOR)}, {}, 2, 30,
                       NRF_BOOK_REPAIR_KNIFE | NRF_UNDYING_SIGIL, 10, 0);
    s.player.hp = 50;
    s.enemies[0].hp = 12;
    s.enemies[0].powers.set(PowerId::REGEN_POWER, 5); // 12 + 5 = 17 > 13 Doom -> survives!
    s.enemies[1].hp = 10;
    s.enemies[1].powers.set(PowerId::DOOM_POWER, 10); // 10 <= 10 Doom -> dies at enemy EOT!
    // UndyingSigil halves doomed enemy[1]'s attack damage (20 -> 10)
    int32_t d_doomed = calc_attack_damage(20, s.enemies[1].powers, s.player.powers, false, true, 0, false, false, false, false, false, true);
    CHECK(d_doomed == 10, "UndyingSigil halves incoming damage from doomed enemy");

    CHECK(step_action(s, 1 + 0 * 6 + 0), "Play Scourge on enemy 0 (+13 Doom)");
    CHECK((s.player.necro_turn_flags & NTF_DOOM_APPLIED_TURN) != 0, "NTF_DOOM_APPLIED_TURN set");
    // DeathsDoor (now index 0): 6 * 3 = 18 Block because Doom was applied this turn
    CHECK(step_action(s, 1 + 0 * 6 + 0), "Play DeathsDoor");
    CHECK(s.player.block == 18, "DeathsDoor gained 3x Block (18) when Doom applied this turn");

    // End turn -> BOTH enemy 0 (12<=13 Doom) & enemy 1 (10<=10 Doom) are doomed during attack (Flyconid move 2 = 11 + 9 Str = 20 raw)
    // -> UndyingSigil halves BOTH: 10 + 10 = 20 dmg vs 18 block -> 2 HP dmg (50->48); then enemy 0 regens +5 (12->17, survives 13 Doom),
    // enemy 1 dies to 10 Doom -> BookRepairKnife heals +3 (48->51)!
    s.enemies[0].id = MonsterId::FLYCONID; s.enemies[0].move_state = 2; s.enemies[0].powers.set(PowerId::STRENGTH_POWER, 9);
    s.enemies[1].id = MonsterId::FLYCONID; s.enemies[1].move_state = 2; s.enemies[1].powers.set(PowerId::STRENGTH_POWER, 9);
    CHECK(step_action(s, 0), "End turn");
    CHECK(s.enemies[0].alive == 1 && s.enemies[0].hp == 17, "Enemy 0 Regen healed 12->17 BEFORE Doom check and survived 13 Doom");
    CHECK(s.enemies[1].alive == 0, "Enemy 1 died to Doom at enemy EOT");
    CHECK(s.player.hp == 51, "UndyingSigil (both doomed -> 10+10 vs 18 blk = 2 dmg) + BookRepairKnife (+3) exact HP = 51");

    // 4b. EndOfDays immediately Doom-kills doomed enemies on play
    CombatState s2{};
    setup_necro_combat(s2, {mk_card(CardId::END_OF_DAYS)}, {}, 1, 25, 0, 10, 0);
    CHECK(step_action(s2, 1 + 0 * 6 + 0), "Play EndOfDays");
    CHECK(s2.done && s2.won, "EndOfDays immediately Doom-killed 25 HP enemy with 29 Doom");

    // 4c. Player-side Doom kills player at player EOT (Fairy prevents!)
    CombatState s3{};
    setup_necro_combat(s3, {}, {}, 1, 100, 0, 3, 0);
    s3.player.hp = 10;
    s3.player.powers.set(PowerId::DOOM_POWER, 10);
    s3.player.potions[0] = PotionId::FAIRY_IN_A_BOTTLE;
    s3.player.potions_held_count = 1;
    CHECK(step_action(s3, 0), "End turn with lethal Player Doom + Fairy");
    CHECK(!s3.done && s3.player.hp > 0 && s3.player.potions[0] == PotionId::NONE,
          "Player Doom triggered at player EOT and FairyInABottle saved the player");
    return true;
}

static bool test_5_souls_and_ethereal_synergies() {
    CombatState s{};
    setup_necro_combat(
        s,
        {mk_card(CardId::DEVOUR_LIFE), mk_card(CardId::HAUNT), mk_card(CardId::REAVE, /*upg=*/true),
         mk_card(CardId::DEFILE), mk_card(CardId::BANSHEES_CRY), mk_card(CardId::PULL_FROM_BELOW)},
        {}, 1, 100, NRF_IVORY_TILE, 12, 0);

    CHECK(step_action(s, 1 + 0 * 6 + 0), "Play DevourLife (1)");
    CHECK(step_action(s, 1 + 0 * 6 + 0), "Play Haunt (7)");
    // Play Reave+ -> deals 13 dmg, puts Soul+ in draw
    CHECK(step_action(s, 1 + 0 * 6 + 0), "Play Reave+");
    CHECK(s.player.draw.count == 1 && s.player.draw.cards[0].id == CardId::SOUL && (s.player.draw.cards[0].flags & CF_UPGRADED),
          "Reave+ created Soul+ in draw pile");

    // Play Defile (Ethereal): BansheesCry cost drops 9 -> 7, ethereal_played_combat == 1
    CHECK(step_action(s, 1 + 0 * 6 + 0), "Play Defile (Ethereal)");
    CHECK(s.player.ethereal_played_combat == 1, "ethereal_played_combat incremented to 1");
    CHECK(get_card_cost_in_combat(s, s.player.hand.cards[0]) == 7, "BansheesCry cost reduced 9 -> 7");

    // Play BansheesCry (cost 7 >= 3): triggers IvoryTile (+1 energy)
    int8_t e_before = s.player.energy;
    CHECK(step_action(s, 1 + 0 * 6 + 0), "Play BansheesCry");
    CHECK(s.player.energy == e_before - 7 + 1, "IvoryTile granted +1 energy on >=3-cost card");

    // Play PullFromBelow (now index 0): hits ethereal_played_combat (1) time for 5 dmg
    int16_t ehp_before = s.enemies[0].hp;
    CHECK(step_action(s, 1 + 0 * 6 + 0), "Play PullFromBelow");
    CHECK(s.enemies[0].hp == ehp_before - 5, "PullFromBelow hit 1 time for 5 dmg");

    // Move Soul+ to hand and play it -> triggers DevourLife (summon 1) & Haunt (7 unblockable dmg)
    s.enemies[0].block = 20;
    ehp_before = s.enemies[0].hp;
    s.player.hand.push_back(s.player.draw.remove_at(0));
    CHECK(step_action(s, 1 + 0 * 6 + 0), "Play Soul+");
    CHECK(s.player.osty_alive == 1 && s.player.osty_hp == 1, "Soul triggered DevourLife summon");
    CHECK(s.enemies[0].hp == ehp_before - 7 && s.enemies[0].block == 20, "Soul triggered Haunt 7 unblockable dmg");

    // Mid-combat generated BansheesCry backfills ethereal_played_combat!
    CardInstance gen_bc = make_generated_card(s, CardId::BANSHEES_CRY, false);
    CHECK(gen_bc.cost_delta_combat == -2, "Newly generated BansheesCry backfilled -2 cost from 1 prior Ethereal play");

    // Eidolon replays Ethereal cards from Exhaust pile
    s.player.exhaust.push_back(mk_card(CardId::DEFILE)); // 13 dmg
    s.player.hand.push_back(mk_card(CardId::EIDOLON));
    s.player.energy = 5;
    ehp_before = s.enemies[0].hp;
    s.enemies[0].block = 0;
    CHECK(step_action(s, 1 + (s.player.hand.count - 1) * 6 + 0), "Play Eidolon");
    CHECK(s.enemies[0].hp == ehp_before - 13, "Eidolon auto-played Defile from Exhaust pile");
    return true;
}

static bool test_6_powers_and_misery_hang() {
    CombatState s{};
    setup_necro_combat(
        s,
        {mk_card(CardId::ENFEEBLING_TOUCH), mk_card(CardId::MISERY), mk_card(CardId::HANG), mk_card(CardId::HANG)},
        {}, 2, 100, 0, 10, 0);
    // Apply EnfeeblingTouch (8 temp Str loss) to enemy 0 -> Str = -8, EnfeeblingTouchPower = 8
    CHECK(step_action(s, 1 + 0 * 6 + 0), "Play EnfeeblingTouch on enemy 0");
    CHECK(s.enemies[0].powers.get(PowerId::STRENGTH_POWER) == -8 &&
          s.enemies[0].powers.get(PowerId::ENFEEBLING_TOUCH_POWER) == 8,
          "EnfeeblingTouch lowered enemy 0 Str by 8");

    // Play Misery on enemy 0 -> copies EnfeeblingTouch to enemy 1 WITHOUT double-copying temp Str loss!
    CHECK(step_action(s, 1 + 0 * 6 + 0), "Play Misery on enemy 0");
    CHECK(s.enemies[1].powers.get(PowerId::STRENGTH_POWER) == -8 &&
          s.enemies[1].powers.get(PowerId::ENFEEBLING_TOUCH_POWER) == 8,
          "Misery copied temp Str loss cleanly without doubling (-8, NOT -16)");

    // Play Hang twice on enemy 1: 1st deals 10 & sets Hang=2; 2nd deals 10*2=20 & sets Hang=4!
    CHECK(step_action(s, 1 + 0 * 6 + 1), "Play Hang #1 on enemy 1");
    CHECK(s.enemies[1].hp == 90 && s.enemies[1].powers.get(PowerId::HANG_POWER) == 2, "Hang #1: 10 dmg, Hang=2");
    CHECK(step_action(s, 1 + 0 * 6 + 1), "Play Hang #2 on enemy 1");
    CHECK(s.enemies[1].hp == 70 && s.enemies[1].powers.get(PowerId::HANG_POWER) == 4, "Hang #2: 20 dmg, Hang=4");

    // Debilitate doubles Vulnerable (1.5 -> 2.0) and Weak (0.75 -> 0.5)
    s.enemies[0].powers.set(PowerId::VULNERABLE_POWER, 2);
    s.enemies[0].powers.set(PowerId::DEBILITATE_POWER, 2);
    int32_t d_deb = calc_attack_damage(10, s.player.powers, s.enemies[0].powers, true, false);
    CHECK(d_deb == 20, "Debilitate doubles Vulnerable bonus (10 * 2.0 = 20)");
    return true;
}

static bool test_7_seven_modal_choices_and_determinization() {
    // 7a. SculptingStrike + Snap + Transfigure (hand choices)
    CombatState s{};
    setup_necro_combat(
        s,
        {mk_card(CardId::SCULPTING_STRIKE), mk_card(CardId::SNAP), mk_card(CardId::TRANSFIGURE),
         mk_card(CardId::STRIKE_NECROBINDER), mk_card(CardId::DEFEND_NECROBINDER)},
        {}, 1, 100, 0, 10, 5);
    CHECK(step_action(s, 1 + 0 * 6 + 0), "Play SculptingStrike -> CHOICE_SCULPTING_STRIKE");
    CHECK(s.choice.mode == CHOICE_SCULPTING_STRIKE, "Entered CHOICE_SCULPTING_STRIKE");
    uint8_t pick_slot = s.choice.candidates[s.choice.num_candidates - 1];
    CHECK(step_choice_action(s, pick_slot), "Pick hand card for Ethereal");
    CHECK((s.player.hand.cards[pick_slot].flags & CF_ETHEREAL) != 0, "Selected card gained CF_ETHEREAL");

    // Snap -> CHOICE_SNAP_RETAIN
    CHECK(step_action(s, 1 + 0 * 6 + 0), "Play Snap -> CHOICE_SNAP_RETAIN");
    CHECK(s.choice.mode == CHOICE_SNAP_RETAIN, "Entered CHOICE_SNAP_RETAIN");
    pick_slot = s.choice.candidates[s.choice.num_candidates - 1];
    CHECK(step_choice_action(s, pick_slot), "Pick hand card for Retain");
    CHECK((s.player.hand.cards[pick_slot].flags & CF_RETAIN) != 0, "Selected card gained CF_RETAIN");

    // Transfigure -> CHOICE_TRANSFIGURE (+1 cost_delta_combat & +1 replay)
    CHECK(step_action(s, 1 + 0 * 6 + 0), "Play Transfigure -> CHOICE_TRANSFIGURE");
    CHECK(s.choice.mode == CHOICE_TRANSFIGURE, "Entered CHOICE_TRANSFIGURE");
    CHECK(step_choice_action(s, 0), "Pick hand slot 0 for Transfigure");
    CHECK(s.player.hand.cards[0].cost_delta_combat == 1 &&
          ((s.player.hand.cards[0].enchant_flags & CEF_REPLAY_MASK) >> CEF_REPLAY_SHIFT) == 1,
          "Transfigure incremented cost_delta_combat (+1) and BaseReplayCount (+1)");

    // 7b. Graveblast + Dredge (discard choices)
    CombatState s2{};
    setup_necro_combat(s2, {mk_card(CardId::GRAVEBLAST), mk_card(CardId::DREDGE)}, {}, 1, 100, 0, 10, 0);
    s2.player.discard.push_back(mk_card(CardId::STRIKE_NECROBINDER));
    s2.player.discard.push_back(mk_card(CardId::DEFEND_NECROBINDER));
    s2.player.discard.push_back(mk_card(CardId::BODYGUARD));
    s2.player.discard.push_back(mk_card(CardId::POKE));
    s2.player.discard.push_back(mk_card(CardId::WISP));
    CHECK(step_action(s2, 1 + 0 * 6 + 0), "Play Graveblast -> CHOICE_GRAVEBLAST");
    CHECK(s2.choice.mode == CHOICE_GRAVEBLAST, "Entered CHOICE_GRAVEBLAST");
    CHECK(step_choice_action(s2, 0), "Pick discard card 0 in Graveblast");
    CHECK(s2.choice.mode == CHOICE_NONE && s2.player.hand.count == 2, "Graveblast moved 1 card to hand");

    // Play Dredge (index 0): 4 cards left in discard, picks 3 -> interactive!
    CHECK(step_action(s2, 1 + 0 * 6 + 0), "Play Dredge -> CHOICE_DREDGE");
    CHECK(s2.choice.mode == CHOICE_DREDGE && s2.choice.pending_draw == 3, "Entered CHOICE_DREDGE with pending_draw=3");
    CHECK(step_choice_action(s2, 0), "Dredge pick 1");
    CHECK(s2.choice.mode == CHOICE_DREDGE && s2.choice.pending_draw == 2, "Dredge continues with pending_draw=2");
    CHECK(step_choice_action(s2, 0), "Dredge pick 2");
    // Now 2 left in discard and rem=1 -> still interactive for pick 3
    CHECK(s2.choice.mode == CHOICE_DREDGE && s2.choice.pending_draw == 1, "Dredge continues with pending_draw=1");
    CHECK(step_choice_action(s2, 0), "Dredge pick 3");
    CHECK(s2.choice.mode == CHOICE_NONE && s2.player.hand.count == 4, "Dredge moved 3 cards to hand");

    // 7c. Cleanse & Seance + Strict No-S/L determinization invariance!
    RunState r1{}, r2{};
    run_reset(r1, 7001ULL, 10, 0.0f, CHAR_NECROBINDER);
    r1.phase = PHASE_COMBAT;
    setup_necro_combat(
        r1.combat,
        {mk_card(CardId::CLEANSE), mk_card(CardId::SEANCE)},
        {mk_card(CardId::WISP), mk_card(CardId::POKE), mk_card(CardId::REAP)},
        1, 100, 0, 10, 0);
    r2 = r1;
    // Reverse hidden draw pile order in r2!
    std::swap(r2.combat.player.draw.cards[0], r2.combat.player.draw.cards[2]);

    CHECK(step_action(r1.combat, 1 + 0 * 6 + 0) && step_action(r2.combat, 1 + 0 * 6 + 0), "Both enter CHOICE_CLEANSE");
    CHECK(r1.combat.choice.mode == CHOICE_CLEANSE && r2.combat.choice.mode == CHOICE_CLEANSE, "CHOICE_CLEANSE active");
    // Determinize both with same seed -> MUST produce identical draw piles & identical choice candidate cards!
    RunState d1{}, d2{};
    search::run_clone_determinized_strict_v3(r1, d1, 99999ULL);
    search::run_clone_determinized_strict_v3(r2, d2, 99999ULL);
    CHECK(d1.combat.player.draw.count == 3 && d2.combat.player.draw.count == 3, "Determinized draw count == 3");
    for (int k = 0; k < 3; ++k) {
        CHECK(d1.combat.player.draw.cards[d1.combat.choice.candidates[k]].id ==
              d2.combat.player.draw.cards[d2.combat.choice.candidates[k]].id,
              "CHOICE_CLEANSE determinized candidates strictly invariant to hidden draw order");
    }
    CHECK(step_choice_action(d1.combat, 0) && d1.combat.player.exhaust.count == 1, "CHOICE_CLEANSE exhausted chosen draw card");

    // Seance transforms chosen draw card into SOUL
    CHECK(step_action(d1.combat, 1 + 0 * 6 + 0) && d1.combat.choice.mode == CHOICE_SEANCE, "Entered CHOICE_SEANCE");
    uint8_t s_slot = d1.combat.choice.candidates[0];
    CHECK(step_choice_action(d1.combat, 0), "Resolved CHOICE_SEANCE");
    CHECK(d1.combat.player.draw.cards[s_slot].id == CardId::SOUL, "CHOICE_SEANCE transformed draw card into Soul");
    return true;
}

static bool test_8_cross_combat_scythe_and_grimoire() {
    RunState r{};
    run_reset(r, 8001ULL, 0, 0.0f, CHAR_NECROBINDER);
    r.deck_count = 0;
    r.deck[r.deck_count++] = {CardId::THE_SCYTHE, 0, 0, 0, 0};
    r.deck[r.deck_count++] = {CardId::FORBIDDEN_GRIMOIRE, 1, 0, 0, 0};
    r.deck[r.deck_count++] = {CardId::STRIKE_NECROBINDER, 0, 0, 0, 0};

    start_run_combat(r, 0, 0, 0);
    // Force single weak enemy so TheScythe kills on final blow!
    r.combat.num_enemies = 1;
    r.combat.enemies[0].alive = 1;
    r.combat.enemies[0].hp = 10;
    r.combat.enemies[0].max_hp = 10;
    r.combat.enemies[0].block = 0;
    r.combat.player.energy = 10;
    // Play ForbiddenGrimoire+ first, then TheScythe to kill!
    int fg_idx = -1, sc_idx = -1;
    for (int i = 0; i < r.combat.player.hand.count; ++i) {
        if (r.combat.player.hand.cards[i].id == CardId::FORBIDDEN_GRIMOIRE) fg_idx = i;
        if (r.combat.player.hand.cards[i].id == CardId::THE_SCYTHE) sc_idx = i;
    }
    CHECK(fg_idx >= 0 && sc_idx >= 0, "ForbiddenGrimoire+ and TheScythe in Turn 1 hand");
    CHECK(step_action(r.combat, 1 + fg_idx * 6 + 0), "Play ForbiddenGrimoire+");
    CHECK(r.combat.player.powers.get(PowerId::FORBIDDEN_GRIMOIRE_POWER) == 1, "FORBIDDEN_GRIMOIRE_POWER == 1");
    sc_idx = -1;
    for (int i = 0; i < r.combat.player.hand.count; ++i) {
        if (r.combat.player.hand.cards[i].id == CardId::THE_SCYTHE) sc_idx = i;
    }
    CHECK(sc_idx >= 0 && step_action(r.combat, 1 + sc_idx * 6 + 0), "Kill enemy with TheScythe");
    CHECK(r.combat.done && r.combat.won, "Combat won by TheScythe");
    settle_finished_combat(r);
    CHECK(r.deck[0].misc == 5, "TheScythe permanent misc (+5) synced back to MasterDeck even on final killing blow");
    // Skip any card/potion rewards first -> ForbiddenGrimoire's skippable DSEL_REMOVE_OPT fires AFTER rewards!
    for (int guard = 0; guard < 10 && r.phase != PHASE_DECK_SELECT && r.phase != PHASE_MAP; ++guard) {
        if (r.phase == PHASE_CARD_REWARD) run_step_ext(r, E2E_ACT_OPT_START + 4);
        else if (r.phase == PHASE_POTION_REWARD) run_step_ext(r, E2E_ACT_POT_REW_START + 0);
        else if (r.phase == PHASE_RELIC_REWARD) run_step_ext(r, E2E_ACT_OPT_START + 1);
        else break;
    }
    CHECK(r.phase == PHASE_DECK_SELECT && r.deck_sel_purpose == DSEL_REMOVE_OPT,
          "ForbiddenGrimoirePower queued post-reward skippable DSEL_REMOVE_OPT");
    // ForbiddenGrimoire itself must NOT be in the removal groups!
    for (int g = 0; g < r.num_deck_groups; ++g) {
        CHECK(r.deck_groups[g].id != CardId::FORBIDDEN_GRIMOIRE, "ForbiddenGrimoire excluded from DSEL_REMOVE_OPT");
    }
    // Verify ACT_EXT_DECK_SKIP cancels optional removal cleanly!
    const int deck_before_skip = r.deck_count;
    run_step_ext(r, ACT_EXT_DECK_SKIP);
    CHECK(r.phase == PHASE_MAP && r.deck_count == deck_before_skip,
          "ACT_EXT_DECK_SKIP cleanly skips optional ForbiddenGrimoire card removal");
    return true;
}

static bool test_9_necro_potions() {
    CombatState s{};
    setup_necro_combat(s, {}, {}, 1, 100, 0, 3, 0);
    s.player.potions[0] = PotionId::POTION_OF_DOOM;
    s.player.potions[1] = PotionId::BONE_BREW;
    s.player.potions[2] = PotionId::POT_OF_GHOULS;
    s.player.potions_held_count = 3;

    CHECK(use_potion(s, 0, 0), "Use PotionOfDoom");
    CHECK(s.enemies[0].powers.get(PowerId::DOOM_POWER) == 33, "PotionOfDoom applied 33 Doom");
    CHECK(use_potion(s, 1, 0), "Use BoneBrew");
    CHECK(s.player.osty_alive == 1 && s.player.osty_hp == 15 && s.player.osty_max_hp == 15, "BoneBrew summoned Osty 15/15");
    CHECK(use_potion(s, 2, 0), "Use PotOfGhouls");
    CHECK(s.player.hand.count == 2 && s.player.hand.cards[0].id == CardId::SOUL && s.player.hand.cards[1].id == CardId::SOUL,
          "PotOfGhouls added 2 Souls to hand");

    // Potion pool isolation
    Rng rng{};
    rng.seed(999ULL);
    bool saw_doom = false, saw_bone = false, saw_ghouls = false;
    for (int i = 0; i < 1000; ++i) {
        PotionId pid = roll_combat_potion_rng(rng, CHAR_NECROBINDER);
        CHECK(pid != PotionId::POISON_POTION && pid != PotionId::BLOOD_POTION && pid != PotionId::PRECISION_POTION,
              "Necro combat potion pool excludes IC/Silent/Fool exclusive potions");
        if (pid == PotionId::POTION_OF_DOOM) saw_doom = true;
        if (pid == PotionId::BONE_BREW) saw_bone = true;
        if (pid == PotionId::POT_OF_GHOULS) saw_ghouls = true;
    }
    CHECK(saw_doom && saw_bone && saw_ghouls, "All 3 Necro potions appear in Necro combat potion pool");
    return true;
}

static bool test_10_obs_tt_loop_and_lethal() {
    RunState r{};
    run_reset(r, 10001ULL, 10, 0.0f, CHAR_NECROBINDER);
    r.necro_relic_mask = NRF_BOUND_PHYLACTERY | NRF_IVORY_TILE;
    r.phase = PHASE_COMBAT;
    setup_necro_combat(
        r.combat,
        {mk_card(CardId::THE_SCYTHE), mk_card(CardId::END_OF_DAYS), mk_card(CardId::STRIKE_NECROBINDER)},
        {}, 1, 20, NRF_BOUND_PHYLACTERY | NRF_IVORY_TILE, 5, 12);

    float globals[OBS_GLOBAL_F], relics[OBS_RELIC_BITS], act_feats[OBS_MAX_ACTIVE * OBS_TOKEN_F], cand_feats[OBS_MAX_CANDS * OBS_CAND_F];
    int32_t act_types[OBS_MAX_ACTIVE], act_eids[OBS_MAX_ACTIVE], deck_eids[OBS_MAX_DECK_BAG], relic_eids[OBS_MAX_RELIC_BAG], cand_env[OBS_MAX_CANDS];
    uint8_t deck_cnt[OBS_MAX_DECK_BAG * 3], deck_meta[OBS_MAX_DECK_BAG * 2], e_pwr_tok[OBS_MAX_ENEMIES], cand_mask[OBS_MAX_CANDS], is_macro = 0;
    int16_t p_pids[OBS_MAX_POWERS], p_pamts[OBS_MAX_POWERS], e_pids[OBS_MAX_ENEMIES * OBS_MAX_POWERS], e_pamts[OBS_MAX_ENEMIES * OBS_MAX_POWERS];
    int16_t cand_src[OBS_MAX_CANDS], cand_dst[OBS_MAX_CANDS], cand_sem[OBS_MAX_CANDS];
    encode_obs(r, globals, relics, act_types, act_eids, act_feats, deck_eids, deck_cnt, deck_meta,
               relic_eids, p_pids, p_pamts, e_pwr_tok, e_pids, e_pamts,
               cand_mask, cand_src, cand_dst, cand_sem, cand_feats, cand_env, &is_macro,
               nullptr, nullptr, nullptr, nullptr);

    CHECK(globals[79] == 2.0f, "Necrobinder obs globals[79] == 2.0f");
    CHECK(globals[80] == 1.0f && std::fabs(globals[81] - 12.0f / 30.0f) < 1e-5f, "Osty alive/hp encoded in globals[80..81]");
    CHECK(relics[12] == 1.0f && relics[28] == 1.0f, "NRF_BOUND_PHYLACTERY (bit0->12) and NRF_IVORY_TILE (bit7->28) multiplexed");
    for (int i = 0; i < OBS_GLOBAL_F; ++i) CHECK(std::isfinite(globals[i]), "All globals finite");

    // TT hash distinguishes Osty HP & cost_delta_combat
    RunState r_alt = r;
    r_alt.combat.player.osty_hp = 11;
    CHECK(search::hash_combat_state_full(r) != search::hash_combat_state_full(r_alt), "TT hash distinguishes Osty HP");
    r_alt = r;
    r_alt.combat.player.hand.cards[0].cost_delta_combat = 1;
    CHECK(search::hash_combat_state_full(r) != search::hash_combat_state_full(r_alt), "TT hash distinguishes cost_delta_combat");

    // LoopSigV3 rejects false infinite when Osty HP drops or Lethality consumed
    auto sig0 = search::make_loop_sig(r);
    RunState r_loop = r;
    r_loop.combat.player.cards_played_turn++;
    r_loop.combat.enemies[0].hp -= 5;
    r_loop.combat.player.osty_hp -= 1;
    auto sig1 = search::make_loop_sig(r_loop);
    CHECK(!search::is_verified_productive_loop(sig0, sig1, r_loop.combat), "LoopSigV3 rejects Osty HP loss");

    // 1-turn Deterministic Lethal Solver finds lethal AND prefers playing TheScythe (permanent scaling) before EndOfDays!
    int32_t lethal_act = search::solve_deterministic_lethal_1turn(r, 384, 8);
    CHECK(lethal_act == 1 + 0 * 6 + 0, "Lethal solver chooses TheScythe first for permanent scaling + lethal");
    return true;
}

static bool test_11_audit_p0_p1_regressions() {
    // 11a. P0-1: Osty attack triggers SicEm, respects enemy Intangible, and does NOT trigger Envenom!
    {
        CombatState s{};
        setup_necro_combat(s, {mk_card(CardId::UNLEASH)}, {}, 1, 50, 0, 5, 10);
        s.player.powers.set(PowerId::ENVENOM_POWER, 3);
        s.enemies[0].powers.set(PowerId::SIC_EM_POWER, 4);
        s.enemies[0].powers.set(PowerId::INTANGIBLE_POWER, 1);
        CHECK(step_action(s, 1 + 0 * 6 + 0), "Play Unleash vs Intangible + SicEm + Envenom");
        CHECK(s.enemies[0].hp == 49, "Osty attack respected enemy Intangible (1 dmg)");
        CHECK(s.enemies[0].powers.get(PowerId::POISON_POWER) == 0, "Osty attack did NOT trigger Envenom");
        CHECK(s.player.osty_hp == 14 && s.player.osty_max_hp == 14, "SicEm summoned +4 Osty on Osty attack");
    }

    // 11b. P0-2: Intangible caps damage BEFORE Block and BEFORE Osty interception!
    {
        CombatState s{};
        setup_necro_combat(s, {}, {}, 1, 50, 0, 3, 10);
        s.player.hp = 50;
        s.player.block = 5;
        s.player.powers.set(PowerId::INTANGIBLE_POWER, 1);
        deal_damage_to_player(s, 20, false, true, &s.enemies[0]);
        CHECK(s.player.block == 4 && s.player.hp == 50 && s.player.osty_hp == 10,
              "Intangible capped 20->1 BEFORE Block (5->4, 0 HP/Osty loss)");

        s.player.block = 0;
        s.player.powers.set(PowerId::NECRO_MASTERY_POWER, 1);
        deal_damage_to_player(s, 20, false, true, &s.enemies[0]);
        CHECK(s.player.osty_hp == 9 && s.player.hp == 50 && s.enemies[0].hp == 49,
              "Intangible capped 20->1 BEFORE Osty (Osty 10->9, NecroMastery dealt 1, 0 overflow)");
    }

    // 11c. P0-3: ReaperForm lethal hit does NOT apply Doom to dying enemy / trigger Shroud / double-die!
    {
        CombatState s{};
        setup_necro_combat(s, {mk_card(CardId::STRIKE_NECROBINDER)}, {}, 2, 5, 0, 3, 0);
        s.enemies[1].hp = 50;
        s.player.powers.set(PowerId::REAPER_FORM_POWER, 1);
        s.player.powers.set(PowerId::SHROUD_POWER, 4);
        CHECK(step_action(s, 1 + 0 * 6 + 0), "Lethal Strike with ReaperForm + Shroud");
        CHECK(s.enemies[0].alive == 0 && s.player.block == 0,
              "ReaperForm did NOT apply Doom or trigger Shroud on lethal killing blow");
    }

    // 11d. P0-4: BORROWED_TIME_POWER triggers has_anti_infinite_mechanic & LoopSigV3 rejects escalation!
    {
        RunState r{};
        run_reset(r, 11004ULL, 10, 0.0f, CHAR_NECROBINDER);
        r.phase = PHASE_COMBAT;
        setup_necro_combat(r.combat, {mk_card(CardId::BORROWED_TIME)}, {}, 1, 100, 0, 3, 0);
        auto sig0 = search::make_loop_sig(r);
        r.combat.player.powers.set(PowerId::BORROWED_TIME_POWER, 1);
        CHECK(search::has_anti_infinite_mechanic(r.combat), "has_anti_infinite_mechanic detects BORROWED_TIME_POWER");
        RunState r2 = r;
        r2.combat.player.cards_played_turn++;
        r2.combat.enemies[0].hp -= 10;
        auto sig1 = search::make_loop_sig(r2);
        CHECK(!search::is_verified_productive_loop(sig0, sig1, r2.combat),
              "LoopSigV3 rejects BorrowedTime escalation");
    }

    // 11e. P1-1 & P1-2: SleightOfFlesh triggers on EnfeeblingTouch; Osty gets DoubleDamage & Gigantification!
    {
        CombatState s{};
        setup_necro_combat(s, {mk_card(CardId::ENFEEBLING_TOUCH), mk_card(CardId::POKE)}, {}, 1, 100, 0, 5, 10);
        s.player.powers.set(PowerId::SLEIGHT_OF_FLESH_POWER, 7);
        s.player.powers.set(PowerId::DOUBLE_DAMAGE_POWER, 1);
        s.player.powers.set(PowerId::GIGANTIFICATION_POWER, 1);
        CHECK(step_action(s, 1 + 0 * 6 + 0), "Play EnfeeblingTouch with SleightOfFlesh");
        CHECK(s.enemies[0].hp == 93, "SleightOfFlesh triggered once (7 dmg) on EnfeeblingTouch");
        CHECK(step_action(s, 1 + 0 * 6 + 0), "Play Poke (6 base * 2 DoubleDamage * 3 Gigantification = 36)");
        CHECK(s.enemies[0].hp == 57, "Osty attack applied DoubleDamage & Gigantification (36 dmg)");
        CHECK(s.player.powers.get(PowerId::GIGANTIFICATION_POWER) == 0, "Osty attack consumed Gigantification");
    }

    // 11f. P1-4, P1-5, P1-6, P1-8, P1-9, P1-11, P1-12: Bookmark, BookRepairKnife+Reattach, Flatten, Eidolon+Seance, SweepingGaze, Lethal+Grimoire!
    {
        // Bookmark ignores BorrowedTimePower on retained 0-cost cards
        CombatState s{};
        CardInstance wisp = mk_card(CardId::WISP); wisp.flags |= CF_RETAIN;
        CardInstance bury = mk_card(CardId::BURY); bury.flags |= CF_RETAIN;
        setup_necro_combat(s, {wisp, bury}, {}, 1, 100, NRF_BOOKMARK, 3, 0);
        s.player.powers.set(PowerId::BORROWED_TIME_POWER, 2);
        CHECK(step_action(s, 0), "End turn with Bookmark + BorrowedTime + retained Wisp(0) & Bury(4)");
        CHECK(s.player.hand.cards[0].cost_delta_until_played == 0 && s.player.hand.cards[1].cost_delta_until_played == -1,
              "Bookmark ignored 0-cost Wisp under BorrowedTime and discounted Bury");

        // BookRepairKnife + ReattachPower: killing 1 of 2 segments does NOT heal; killing both heals +6!
        CombatState sr{};
        setup_necro_combat(sr, {}, {}, 2, 10, NRF_BOOK_REPAIR_KNIFE, 3, 0);
        sr.player.hp = 40;
        sr.enemies[0].powers.set(PowerId::REATTACH_POWER, 1);
        sr.enemies[1].powers.set(PowerId::REATTACH_POWER, 1);
        sr.enemies[0].powers.set(PowerId::DOOM_POWER, 10);
        trigger_doom_kill_enemies(sr);
        CHECK(sr.player.hp == 40, "BookRepairKnife did NOT heal on non-fatal Reattach segment Doom kill");
        sr.enemies[0].alive = 1; sr.enemies[0].hp = 10; sr.enemies[0].flags &= ~EF_REVIVING;
        sr.enemies[0].powers.set(PowerId::DOOM_POWER, 10);
        sr.enemies[1].powers.set(PowerId::DOOM_POWER, 10);
        trigger_doom_kill_enemies(sr);
        CHECK(sr.player.hp == 46, "BookRepairKnife healed +6 when BOTH final Reattach segments died to Doom");

        // Flatten stays 0-cost after playing & retrieving same turn + newly generated mid-turn
        CombatState sf{};
        setup_necro_combat(sf, {mk_card(CardId::POKE), mk_card(CardId::FLATTEN)}, {}, 1, 100, 0, 5, 10);
        CHECK(step_action(sf, 1 + 0 * 6 + 0), "Play Poke (Osty attack)");
        CHECK(step_action(sf, 1 + 0 * 6 + 0), "Play Flatten at 0 cost");
        CHECK(sf.player.discard.count >= 1 && (sf.player.discard.cards[sf.player.discard.count - 1].flags & CF_FREE_TURN) != 0,
              "Flatten retained CF_FREE_TURN in discard after play");
        CardInstance gen_fl = make_generated_card(sf, CardId::FLATTEN, false);
        CHECK((gen_fl.flags & CF_FREE_TURN) != 0, "Mid-turn generated Flatten gets CF_FREE_TURN after Osty attack");

        // Eidolon resumes remaining snapshotted Ethereal cards after Seance modal choice!
        CombatState se{};
        CardInstance s_seance = mk_card(CardId::SEANCE);
        CardInstance s_defile = mk_card(CardId::DEFILE);
        setup_necro_combat(se, {mk_card(CardId::EIDOLON)}, {mk_card(CardId::STRIKE_NECROBINDER), mk_card(CardId::DEFEND_NECROBINDER)}, 1, 100, 0, 5, 0);
        se.player.exhaust.push_back(s_seance);
        se.player.exhaust.push_back(s_defile);
        CHECK(step_action(se, 1 + 0 * 6 + 0), "Play Eidolon with Seance + Defile in Exhaust");
        CHECK(se.choice.mode == CHOICE_SEANCE && se.eidolon_rem_cnt == 1, "Eidolon paused on Seance and queued Defile");
        CHECK(step_choice_action(se, 0), "Resolve Seance choice -> resumes Defile!");
        CHECK(se.choice.mode == CHOICE_NONE && se.eidolon_rem_cnt == 0 && se.enemies[0].hp == 87,
              "Eidolon resumed Defile (13 dmg) cleanly after Seance choice");

        // SWEEPING_GAZE is TT_RANDOM (not TT_ALL_ENEMY)
        CHECK(get_card_meta(CardId::SWEEPING_GAZE).target == TT_RANDOM, "SWEEPING_GAZE target is TT_RANDOM");

        // Lethal solver preserves ForbiddenGrimoire on non-final-boss lethal!
        RunState rl{};
        run_reset(rl, 11005ULL, 10, 0.0f, CHAR_NECROBINDER);
        rl.phase = PHASE_COMBAT;
        rl.act = 1;
        rl.current_room_type = MPT_MONSTER;
        setup_necro_combat(rl.combat, {mk_card(CardId::STRIKE_NECROBINDER), mk_card(CardId::FORBIDDEN_GRIMOIRE, true)}, {}, 1, 5, 0, 3, 0);
        int32_t fg_lethal = search::solve_deterministic_lethal_1turn(rl, 384, 8);
        CHECK(fg_lethal == 1 + 1 * 6 + 0, "Lethal solver plays ForbiddenGrimoire+ before killing with Strike");

        // R2-P0-3: RightHandHand played at cost >= 2 (via BorrowedTime) must NOT self-return from discard!
        CombatState srhh{};
        setup_necro_combat(srhh, {mk_card(CardId::RIGHT_HAND_HAND)}, {}, 1, 50, 0, 5, 10);
        srhh.player.powers.set(PowerId::BORROWED_TIME_POWER, 2);
        CHECK(step_action(srhh, 1 + 0 * 6 + 0), "Play RightHandHand at cost 2");
        CHECK(srhh.player.hand.count == 0 && srhh.player.discard.count == 1 && srhh.player.discard.cards[0].id == CardId::RIGHT_HAND_HAND,
              "RightHandHand did NOT bounce itself back into hand");

        // R2-P0-1: Eidolon auto-playing a Transfigured (play_count=2) Seance still resumes queued Defile!
        CombatState se2{};
        CardInstance s_seance2 = mk_card(CardId::SEANCE);
        s_seance2.enchant_flags = static_cast<uint8_t>(1u << CEF_REPLAY_SHIFT); // play_count = 2
        CardInstance s_defile2 = mk_card(CardId::DEFILE);
        setup_necro_combat(se2, {mk_card(CardId::EIDOLON)},
                           {mk_card(CardId::STRIKE_NECROBINDER), mk_card(CardId::DEFEND_NECROBINDER), mk_card(CardId::BODYGUARD)},
                           1, 100, 0, 5, 0);
        se2.player.exhaust.push_back(s_seance2);
        se2.player.exhaust.push_back(s_defile2);
        CHECK(step_action(se2, 1 + 0 * 6 + 0), "Play Eidolon with 2x-replay Seance + Defile in Exhaust");
        CHECK(se2.choice.mode == CHOICE_SEANCE && se2.eidolon_rem_cnt == 1, "Eidolon paused on Seance replay 1");
        CHECK(step_choice_action(se2, 0), "Resolve Seance replay 1 -> enters replay 2 choice");
        CHECK(se2.choice.mode == CHOICE_SEANCE && se2.eidolon_rem_cnt == 1, "Seance replay 2 still preserves eidolon_rem_cnt");
        CHECK(step_choice_action(se2, 0), "Resolve Seance replay 2 -> resumes queued Defile!");
        CHECK(se2.choice.mode == CHOICE_NONE && se2.eidolon_rem_cnt == 0 && se2.enemies[0].hp == 87,
              "Eidolon resumed Defile cleanly after replayed Seance");

        // R2-P1-1: CaptureSpirit 1-ply preview is unblockable (kills through Block) & TT hash distinguishes eidolon_rem_*
        CombatState scs{};
        setup_necro_combat(scs, {mk_card(CardId::CAPTURE_SPIRIT)}, {}, 1, 3, 0, 3, 0);
        scs.enemies[0].block = 20;
        int32_t ein[MAX_ENEMIES] = {10};
        detail::CardConseq1Ply cq = detail::compute_card_conseq_1ply(scs, scs.player.hand.cards[0], get_card_meta(CardId::CAPTURE_SPIRIT),
                                                                     1, 0, 1, 1, 0, false, 0, ein, 10, 1, false, 10);
        CHECK(cq.hp_dmg == 3 && cq.kills_target == 1.0f, "CaptureSpirit 1-ply kills 3 HP enemy through 20 Block");
    }
    return true;
}

static bool test_12_round3_regressions() {
    // R3-P0-1a: Secondary SleightOfFlesh kill via ReaperForm must NOT grant Fatal credit to Feed!
    {
        CombatState s{};
        setup_necro_combat(s, {mk_card(CardId::FEED)}, {}, 1, 12, 0, 5, 0);
        s.player.powers.set(PowerId::REAPER_FORM_POWER, 1);
        s.player.powers.set(PowerId::SLEIGHT_OF_FLESH_POWER, 5);
        int16_t max_hp_before = s.player.max_hp;
        // Feed deals 10 dmg -> enemy drops 12 -> 2 HP (survives direct hit!), ReaperForm applies 10 Doom -> SleightOfFlesh deals 5 killing enemy!
        CHECK(step_action(s, 1 + 0 * 6 + 0), "Play Feed with ReaperForm + SleightOfFlesh");
        CHECK(!s.enemies[0].alive, "Enemy killed by secondary SleightOfFlesh");
        CHECK(s.player.max_hp == max_hp_before, "Feed must NOT gain +3 MaxHP from secondary SleightOfFlesh kill");
    }

    // R3-P0-1b: Axebot STOCK_POWER same-slot respawn killed by SleightOfFlesh propagates target_died (stops multi-hit!)
    {
        CombatState s{};
        setup_necro_combat(s, {}, {}, 1, 10, 0, 5, 0);
        s.enemies[0].id = MonsterId::AXEBOT;
        s.enemies[0].powers.set(PowerId::STOCK_POWER, 2);
        s.player.powers.set(PowerId::REAPER_FORM_POWER, 1);
        s.player.powers.set(PowerId::SLEIGHT_OF_FLESH_POWER, 10);
        bool target_died = false;
        bool fatal_ret = deal_damage_to_enemy_ex(s, 0, 5, /*is_attack=*/true, &target_died);
        CHECK(!fatal_ret && target_died, "Axebot Stock respawn via SleightOfFlesh sets target_died=true and fatal=false");
        CHECK(s.enemies[0].alive && s.enemies[0].powers.get(PowerId::STOCK_POWER) == 1, "Axebot respawned with Stock=1");
    }

    // R3-P0-2: Eidolon (with DarkEmbrace + AfterImage + Burst) auto-playing modal Seance defers Eidolon's AfterCardPlayed, Exhaust & replay!
    {
        CombatState s{};
        CardInstance s_seance = mk_card(CardId::SEANCE);
        CardInstance s_eidolon = mk_card(CardId::EIDOLON);
        setup_necro_combat(s, {s_eidolon},
                           {mk_card(CardId::STRIKE_NECROBINDER), mk_card(CardId::DEFEND_NECROBINDER), mk_card(CardId::BODYGUARD)},
                           1, 100, 0, 5, 0);
        s.player.powers.set(PowerId::DARK_EMBRACE_POWER, 1);
        s.player.powers.set(PowerId::AFTERIMAGE_POWER, 1);
        s.player.powers.set(PowerId::BURST_POWER, 1);
        s.player.exhaust.push_back(s_seance);
        CHECK(step_action(s, 1 + 0 * 6 + 0), "Play Eidolon with Burst + DarkEmbrace + AfterImage + Exhausted Seance");
        // While CHOICE_SEANCE is open: draw pile MUST still have all 3 cards untouched (DarkEmbrace NOT yet triggered!),
        // AfterImage MUST NOT have fired for Eidolon yet (block == 0), and Eidolon MUST NOT be in exhaust yet!
        CHECK(s.choice.mode == CHOICE_SEANCE && s.eidolon_fin_cnt == 1 && s.eidolon_fin_stack[0].replays_left == 1,
              "Eidolon cleanly suspended finish & replay while Seance choice is open");
        CHECK(s.player.draw.count == 3 && s.player.block == 0 && s.player.exhaust.count == 0,
              "Neither DarkEmbrace nor AfterImage nor Exhaust ran prematurely for Eidolon");
        CHECK(step_choice_action(s, 0), "Resolve Seance choice");
        // Now Seance resolved (1 AfterImage -> 1 blk), then Eidolon play 1 finished (2nd AfterImage -> 2 blk),
        // then Eidolon replay 2 ran (3rd AfterImage -> 3 blk), then Eidolon exhausted (DarkEmbrace drew 1 card)!
        CHECK(s.choice.mode == CHOICE_NONE && s.eidolon_fin_cnt == 0, "Eidolon resumed and completed cleanly");
        CHECK(s.player.block == 3, "AfterImage fired 3x (Seance + Eidolon x2)");
        CHECK(s.player.hand.count == 1 && s.player.draw.count == 2, "DarkEmbrace drew 1 card AFTER Seance finished");
        CHECK(s.player.exhaust.count == 1 && s.player.exhaust.cards[0].id == CardId::EIDOLON, "Eidolon exhausted at end");
    }

    // R3-P1-3: Snecko/Confused & Enlightenment+ clear cost_delta_combat when assigning cost_override!
    {
        CombatState s{};
        CardInstance mel = mk_card(CardId::MELANCHOLY);
        mel.cost_delta_combat = -2;
        setup_necro_combat(s, {}, {mel}, 1, 50, 0, 5, 0);
        s.player.powers.set(PowerId::CONFUSED_POWER, 1);
        draw_cards(s, 1, false, 0);
        CHECK(s.player.hand.count == 1 && s.player.hand.cards[0].cost_override >= 0 && s.player.hand.cards[0].cost_delta_combat == 0,
              "ConfusedPower draw clears prior cost_delta_combat on Melancholy");

        CardInstance bc = mk_card(CardId::BANSHEES_CRY);
        bc.cost_delta_combat = -2; // cost 6 - 2 = 4 > 1
        setup_necro_combat(s, {mk_card(CardId::ENLIGHTENMENT, true), bc}, {}, 1, 50, 0, 5, 0);
        CHECK(step_action(s, 1 + 0 * 6 + 0), "Play Enlightenment+ with discounted BansheesCry in hand");
        CHECK(s.player.hand.count == 1 && s.player.hand.cards[0].cost_override == 1 &&
              s.player.hand.cards[0].cost_delta_combat == 0 &&
              get_card_cost_in_combat(s, s.player.hand.cards[0]) == 1,
              "Enlightenment+ sets BansheesCry cost to exact 1 (clears prior cost_delta_combat)");
    }

    // R3-P1-4: compute_e2e_action_mask does NOT mask out playable discounted Melancholy behind unplayable copy!
    {
        RunState r{};
        run_reset(r, 12001ULL, 10, 0.0f, CHAR_NECROBINDER);
        r.phase = PHASE_COMBAT;
        CardInstance m_full = mk_card(CardId::MELANCHOLY); // cost 3 (unplayable at 1E)
        CardInstance m_disc = mk_card(CardId::MELANCHOLY);
        m_disc.cost_delta_combat = -2;                     // cost 1 (playable at 1E!)
        setup_necro_combat(r.combat, {m_full, m_disc}, {}, 1, 50, 0, 1, 0);
        uint8_t mask[E2E_MAX_ACTIONS] = {};
        compute_e2e_action_mask(r, mask);
        CHECK(mask[1 + 0 * 6] == 0 && mask[1 + 1 * 6] == 1,
              "compute_e2e_action_mask distinguishes cost_delta_combat in hand dedup");
    }

    // R3-P1-5: obs_encoder Osty absorption accounts for non-attack EOT (Constrict) consuming p.block before enemy attack!
    {
        RunState r{};
        run_reset(r, 12002ULL, 10, 0.0f, CHAR_NECROBINDER);
        r.phase = PHASE_COMBAT;
        setup_necro_combat(r.combat, {mk_card(CardId::DEFEND_NECROBINDER)}, {}, 1, 50, 0, 3, 10);
        r.combat.enemies[0].intent_dmg = 10;
        r.combat.player.block = 6;
        r.combat.player.powers.set(PowerId::CONSTRICT_POWER, 6);
        // 6 Constrict consumes all 6 Block -> Osty (10 HP) absorbs all 10 enemy attack -> unblocked == 0!
        float globals[OBS_BASE_GLOBAL_F] = {};
        int32_t ttypes[OBS_RAW_MAX_TOKENS] = {}, teids[OBS_RAW_MAX_TOKENS] = {};
        float tfeats[OBS_RAW_MAX_TOKENS * OBS_TOKEN_F] = {}, rbits[OBS_BASE_RELIC_BITS] = {};
        uint8_t cmask[OBS_MAX_CANDS] = {};
        int16_t csrc[OBS_MAX_CANDS] = {}, cdst[OBS_MAX_CANDS] = {}, csem[OBS_MAX_CANDS] = {};
        float cfeats[OBS_MAX_CANDS * OBS_CAND_F] = {};
        int32_t cacts[OBS_MAX_CANDS] = {};
        uint8_t is_m = 0;
        detail::encode_raw_active_obs(r, globals, ttypes, teids, tfeats, rbits, cmask, csrc, cdst, csem, cfeats, cacts, &is_m);
        CHECK(std::fabs(globals[63] - 0.0f) < 1e-5f, "obs_encoder unblocked == 0 when Constrict uses Block and Osty absorbs full attack");
    }

    // R3-P2-11: Misery preserves residual positive Strength backed by EnfeeblingTouch!
    {
        CombatState s{};
        setup_necro_combat(s, {mk_card(CardId::MISERY)}, {}, 2, 50, 0, 3, 0);
        // Enemy 0 has +3 permanent Str + EnfeeblingTouch(8) -> net current Str = -5
        s.enemies[0].powers.set(PowerId::STRENGTH_POWER, -5);
        s.enemies[0].powers.set(PowerId::ENFEEBLING_TOUCH_POWER, 8);
        CHECK(step_action(s, 1 + 0 * 6 + 0), "Play Misery on Enemy 0 (+3 perm Str, -8 EnfeeblingTouch -> -5 Str)");
        CHECK(s.enemies[1].powers.get(PowerId::STRENGTH_POWER) == -5 &&
              s.enemies[1].powers.get(PowerId::ENFEEBLING_TOUCH_POWER) == 8,
              "Enemy 1 receives net -5 Str this turn and EnfeeblingTouch(8) -> +3 permanent Str after turn end");
    }

    // R3-P2-12 & P2-15: DualWield clears CEF_PLAYED_TURN on cloned Fetch, and Melancholy self-discounts on Juggernaut kill!
    {
        CombatState s{};
        CardInstance f = mk_card(CardId::FETCH);
        f.enchant_flags |= CEF_PLAYED_TURN;
        setup_necro_combat(s, {mk_card(CardId::DUAL_WIELD), f}, {}, 1, 50, 0, 5, 10);
        CHECK(step_action(s, 1 + 0 * 6 + 0), "Play DualWield targeting Fetch with CEF_PLAYED_TURN");
        CHECK(s.player.hand.count == 2 && (s.player.hand.cards[1].enchant_flags & CEF_PLAYED_TURN) == 0,
              "DualWield clone of Fetch clears CEF_PLAYED_TURN");

        CombatState sm{};
        setup_necro_combat(sm, {mk_card(CardId::MELANCHOLY)}, {}, 2, 5, 0, 5, 0);
        sm.enemies[1].hp = 50;
        sm.player.powers.set(PowerId::JUGGERNAUT_POWER, 10);
        // Ensure enemy 0 is the only 5 HP enemy (try deterministic RNG; Juggernaut hits one of 2 enemies -> make both 5 HP so one dies for sure!)
        sm.enemies[1].hp = 5;
        CHECK(step_action(sm, 1 + 0 * 6 + 0), "Play Melancholy with Juggernaut killing an enemy while Melancholy is in Play");
        CHECK(sm.player.discard.count == 1 && sm.player.discard.cards[0].id == CardId::MELANCHOLY &&
              sm.player.discard.cards[0].cost_delta_combat == -1,
              "Melancholy in Play pile self-discounted by -1 when Juggernaut killed an enemy");
    }

    // R4-P1-2: CF_FREE_COMBAT / CF_FREE_TURN + Transfigure, ConfusedPower, SneckoOil
    {
        CombatState s{};
        CardInstance free_c = mk_card(CardId::STRIKE_NECROBINDER);
        free_c.flags |= CF_FREE_COMBAT;
        setup_necro_combat(s, {mk_card(CardId::TRANSFIGURE), free_c}, {}, 1, 50, 0, 5, 0);
        CHECK(step_action(s, 1 + 0 * 6 + 0), "Play Transfigure on CF_FREE_COMBAT Strike");
        CHECK(s.player.hand.count == 1 && get_card_cost_in_combat(s, s.player.hand.cards[0]) == 1,
              "Transfigure raises CF_FREE_COMBAT card cost from 0 to 1");

        CombatState s2{};
        CardInstance free_t = mk_card(CardId::MELANCHOLY); // base cost 3
        free_t.flags |= CF_FREE_TURN;
        setup_necro_combat(s2, {mk_card(CardId::TRANSFIGURE), free_t}, {}, 1, 50, 0, 5, 0);
        CHECK(step_action(s2, 1 + 0 * 6 + 0), "Play Transfigure on CF_FREE_TURN Melancholy");
        CHECK(s2.player.hand.count == 1 && get_card_cost_in_combat(s2, s2.player.hand.cards[0]) == 1,
              "Transfigure raises CF_FREE_TURN Melancholy from 0 to 1 this turn");
        s2.player.hand.cards[0].cost_delta_turn = 0; // simulate next turn
        CHECK(get_card_cost_in_combat(s2, s2.player.hand.cards[0]) == 4,
              "CF_FREE_TURN + Transfigure Melancholy costs 3+1=4 next turn");

        CombatState s3{};
        CardInstance free_draw = mk_card(CardId::STRIKE_NECROBINDER);
        free_draw.flags |= CF_FREE_COMBAT;
        setup_necro_combat(s3, {}, {free_draw}, 1, 50, 0, 5, 0);
        s3.player.powers.set(PowerId::CONFUSED_POWER, 1);
        draw_cards(s3, 1, false, 0);
        CHECK(s3.player.hand.count == 1 && (s3.player.hand.cards[0].flags & CF_FREE_COMBAT) == 0 &&
              s3.player.hand.cards[0].cost_override >= 0,
              "ConfusedPower draw clears CF_FREE_COMBAT");
    }

    // R4-P1-3: Nested Eidolon #1 (with Burst) -> Ethereal Eidolon #2 -> Seance + Defile LIFO stack order!
    {
        CombatState s{};
        CardInstance e1 = mk_card(CardId::EIDOLON);
        CardInstance e2 = mk_card(CardId::EIDOLON);
        e2.flags |= CF_ETHEREAL;
        CardInstance se = mk_card(CardId::SEANCE);
        CardInstance df = mk_card(CardId::DEFILE);
        setup_necro_combat(s, {e1},
                           {mk_card(CardId::STRIKE_NECROBINDER), mk_card(CardId::DEFEND_NECROBINDER)},
                           1, 100, 0, 5, 0);
        s.player.powers.set(PowerId::BURST_POWER, 1);
        s.player.powers.set(PowerId::AFTERIMAGE_POWER, 1);
        s.player.exhaust.push_back(e2);
        s.player.exhaust.push_back(se);
        s.player.exhaust.push_back(df);
        CHECK(step_action(s, 1 + 0 * 6 + 0), "Play Eidolon #1 with nested Ethereal Eidolon #2 + Seance + Defile");
        // Both Eidolon #1 and Eidolon #2 must be suspended on eidolon_fin_stack (cnt==2) while CHOICE_SEANCE is open!
        CHECK(s.choice.mode == CHOICE_SEANCE && s.eidolon_fin_cnt == 2 && s.player.block == 0 && s.player.exhaust.count == 1,
              "Nested Eidolon #1 and #2 both cleanly suspended on stack while Seance choice is open");
        CHECK(step_choice_action(s, 0), "Resolve Seance inside nested Eidolon #2");
        // After Seance resolves:
        // 1) Seance finishes (+1 blk)
        // 2) Eidolon #2 pops Defile (13 dmg, +1 blk) -> Eidolon #2 finishes (+1 blk, exhausts Eidolon #2)
        // 3) Eidolon #1 finishes play 1 (+1 blk) -> Eidolon #1 Burst replay #2 runs (plays exhausted Eidolon #2 -> +1 blk, +1 blk) -> exhausts Eidolon #1!
        CHECK(s.choice.mode == CHOICE_NONE && s.eidolon_fin_cnt == 0 && s.eidolon_rem_cnt == 0,
              "Nested Eidolon stack unwound completely with zero leaked frames");
        CHECK(s.enemies[0].hp == 87, "Defile ran exactly once (13 dmg) and did not get dropped or duplicated");
        CHECK(s.player.block >= 5, "AfterImage fired across Seance + Defile + Eidolon #2 + Eidolon #1 x2");
    }

    // R4-P2-1 & P2-2: Melancholy self-discounts on AfterCardPlayed kill (LetterOpener) & Enlightenment uses local cost under BorrowedTime!
    {
        CombatState s{};
        setup_necro_combat(s, {mk_card(CardId::MELANCHOLY)}, {}, 2, 5, 0, 5, 0);
        s.enemies[1].hp = 50;
        s.player.relic_mask |= RF_LETTER_OPENER;
        s.player.skills_played_turn = 2; // Melancholy is the 3rd Skill -> LetterOpener deals 5 AoE killing enemy 0 during AfterCardPlayed!
        CHECK(step_action(s, 1 + 0 * 6 + 0), "Play Melancholy triggering LetterOpener kill in AfterCardPlayed");
        CHECK(!s.enemies[0].alive && s.enemies[1].alive && s.player.discard.count == 1 &&
              s.player.discard.cards[0].cost_delta_combat == -1,
              "Melancholy in Play pile self-discounted by -1 from AfterCardPlayed LetterOpener kill");

        CombatState se{};
        setup_necro_combat(se, {mk_card(CardId::ENLIGHTENMENT), mk_card(CardId::STRIKE_NECROBINDER)}, {}, 1, 50, 0, 5, 0);
        se.player.powers.set(PowerId::BORROWED_TIME_POWER, 1); // Strike local=1, combat=2
        CHECK(step_action(se, 1 + 0 * 6 + 0), "Play Enlightenment under BorrowedTime");
        CHECK(se.player.hand.count == 1 && se.player.hand.cards[0].cost_delta_turn == 0 &&
              get_card_cost_in_combat(se, se.player.hand.cards[0]) == 2,
              "Enlightenment compares local cost (1 <= 1) and does NOT wrongly discount Strike under BorrowedTime");

        // R5-P1-3: Enlightenment+ with CF_FREE_TURN (preserves 0 this turn, sets 1 permanently) & 0-cost card under SneckoOil(3) (1 this turn, 0 next turn)!
        CombatState se2{};
        CardInstance free_mel = mk_card(CardId::MELANCHOLY); // base 3
        free_mel.flags |= CF_FREE_TURN;
        CardInstance sn_soul = mk_card(CardId::SOUL); // base 0
        sn_soul.cost_delta_turn = 3; // simulated SneckoOil(3)
        setup_necro_combat(se2, {mk_card(CardId::ENLIGHTENMENT, true), free_mel, sn_soul}, {}, 1, 50, 0, 5, 0);
        CHECK(step_action(se2, 1 + 0 * 6 + 0), "Play Enlightenment+ with CF_FREE_TURN Melancholy and SneckoOil(3) Soul");
        CHECK(get_card_cost_in_combat(se2, se2.player.hand.cards[0]) == 0, "CF_FREE_TURN Melancholy stays 0 this turn");
        se2.player.hand.cards[0].flags &= static_cast<uint8_t>(~CF_FREE_TURN);
        CHECK(get_card_cost_in_combat(se2, se2.player.hand.cards[0]) == 1, "CF_FREE_TURN Melancholy permanently reduced to 1 next turn");
        CHECK(get_card_cost_in_combat(se2, se2.player.hand.cards[1]) == 1, "SneckoOil(3) Soul capped to 1 this turn");
        se2.player.hand.cards[1].cost_delta_turn = 0;
        CHECK(get_card_cost_in_combat(se2, se2.player.hand.cards[1]) == 0, "SneckoOil(3) Soul reverts to 0 next turn (not raised to 1!)");

        // R5-P2-4: Melancholy unclamped (3-4=-1) + CF_FREE_TURN + Transfigure(+1) -> cost 1 this turn!
        CombatState smt{};
        CardInstance mel_neg = mk_card(CardId::MELANCHOLY);
        mel_neg.cost_delta_combat = -4;
        mel_neg.flags |= CF_FREE_TURN;
        setup_necro_combat(smt, {mk_card(CardId::TRANSFIGURE), mel_neg}, {}, 1, 50, 0, 5, 0);
        CHECK(step_action(smt, 1 + 0 * 6 + 0), "Play Transfigure on unclamped-negative CF_FREE_TURN Melancholy");
        CHECK(get_card_cost_in_combat(smt, smt.player.hand.cards[0]) == 1,
              "Melancholy (3-4=-1) + CF_FREE_TURN + Transfigure(+1) costs 1 this turn");
    }
    return true;
}

static bool test_13_v0115_updates() {
    // 1. Fear rework: Common Skill (no attack damage), Cost 1, Ethereal, 2(3) Vuln; in Skill pools NOT Attack pools!
    {
        CardMeta fm = get_card_meta(CardId::FEAR);
        CHECK(fm.type == CT_SKILL && fm.cost == 1 && fm.base_dmg == 0 && fm.base_magic == 2 && fm.upg_magic == 3 && (fm.meta_flags & CMF_ETHEREAL),
              "Fear is v0.115.0 Skill (0 dmg, 2/3 Vuln, Ethereal)");
        bool in_atk = false, in_skl = false;
        for (int i = 0; i < kNumNecroAttacks; ++i) if (kNecroAttackCards[i] == CardId::FEAR) in_atk = true;
        for (int i = 0; i < kNumNecroSkills; ++i) if (kNecroSkillCards[i] == CardId::FEAR) in_skl = true;
        CHECK(!in_atk && in_skl, "Fear migrated from kNecroAttackCards to kNecroSkillCards");

        CombatState s{};
        setup_necro_combat(s, {mk_card(CardId::FEAR, true)}, {}, 1, 50, 0, 3, 0);
        CHECK(step_action(s, 1 + 0 * 6 + 0), "Play Fear+");
        CHECK(s.enemies[0].hp == 50 && s.enemies[0].powers.get(PowerId::VULNERABLE_POWER) == 3,
              "Fear+ deals 0 dmg and applies 3 Vulnerable");
    }

    // 2. DeathMarch (0-cost, 4/6 base), BlightStrike (9/11), Sow (2-cost, 12/16 AoE)
    {
        CardMeta dm = get_card_meta(CardId::DEATH_MARCH);
        CHECK(dm.cost == 0 && dm.base_dmg == 4 && dm.upg_dmg == 6, "DeathMarch v0.115.0: cost 0, base 4/6");
        bool dm_zero = false;
        for (int i = 0; i < kNumNecroZeroCost; ++i) if (kNecroZeroCostCards[i] == CardId::DEATH_MARCH) dm_zero = true;
        CHECK(dm_zero, "DeathMarch added to kNecroZeroCostCards");
        CHECK(get_card_meta(CardId::BLIGHT_STRIKE).base_dmg == 9 && get_card_meta(CardId::BLIGHT_STRIKE).upg_dmg == 11,
              "BlightStrike v0.115.0: 9/11 dmg");
        CHECK(get_card_meta(CardId::SOW).cost == 2 && get_card_meta(CardId::SOW).base_dmg == 12 && get_card_meta(CardId::SOW).upg_dmg == 16,
              "Sow v0.115.0: cost 2, 12/16 AoE");
    }

    // 3. SculptingStrike+ selects 2 cards in hand to gain Ethereal (2-step CHOICE_SCULPTING_STRIKE)
    {
        CombatState s{};
        setup_necro_combat(s, {mk_card(CardId::SCULPTING_STRIKE, true), mk_card(CardId::STRIKE_NECROBINDER), mk_card(CardId::DEFEND_NECROBINDER), mk_card(CardId::BODYGUARD)},
                           {}, 1, 50, 0, 3, 0);
        CHECK(step_action(s, 1 + 0 * 6 + 0), "Play SculptingStrike+ with 3 non-Ethereal cards in hand");
        CHECK(s.choice.mode == CHOICE_SCULPTING_STRIKE && s.choice.pending_draw == 2 && s.choice.num_candidates == 3,
              "SculptingStrike+ opens 2-pick CHOICE_SCULPTING_STRIKE");
        CHECK(step_combat_env_action(s, ACT_EXT_CHOICE_START + 0), "Pick 1st card for Ethereal");
        CHECK(s.choice.mode == CHOICE_SCULPTING_STRIKE && s.choice.pending_draw == 1 && s.choice.num_candidates == 2,
              "SculptingStrike+ continues to 2nd pick with 2 remaining candidates");
        CHECK(step_combat_env_action(s, ACT_EXT_CHOICE_START + 1), "Pick 2nd card for Ethereal");
        CHECK(s.choice.mode == CHOICE_NONE, "SculptingStrike+ completes after 2nd pick");
        int eth_cnt = 0;
        for (int i = 0; i < s.player.hand.count; ++i)
            if (s.player.hand.cards[i].flags & CF_ETHEREAL) eth_cnt++;
        CHECK(eth_cnt == 2, "Exactly 2 hand cards gained CF_ETHEREAL");
    }

    // 4. Fossil Stalker SuckPower (v0.115.0): damage to Osty does NOT grant Strength; direct damage to Player DOES!
    {
        CombatState s{};
        setup_necro_combat(s, {}, {}, 1, 50, 0, 3, 20); // Osty HP = 20
        s.enemies[0].id = MonsterId::FOSSIL_STALKER;
        s.enemies[0].powers.set(PowerId::SUCK_POWER, 3);
        s.enemies[0].move_state = 1; // LATCH_MOVE (12x1)
        s.enemies[0].intent_type = INTENT_ATTACK;
        s.enemies[0].intent_dmg = 12;
        s.enemies[0].intent_hits = 1;
        // Simulate enemy attack via exact_execute_enemy_move: 12 dmg fully absorbed by Osty (20 -> 8), Player HP untouched!
        int16_t p_hp0 = s.player.hp;
        exact_execute_enemy_move(s, 0);
        CHECK(s.player.hp == p_hp0 && s.player.osty_hp < 20, "Osty intercepted Fossil Stalker attack");
        CHECK(s.enemies[0].powers.get(PowerId::STRENGTH_POWER) == 0,
              "SuckPower does NOT gain Strength when damaging Osty");
        // Now kill Osty and let Fossil Stalker hit Player directly -> +3 Strength!
        s.player.osty_alive = 0;
        s.player.osty_hp = 0;
        s.player.block = 0;
        s.enemies[0].move_state = 1;
        s.enemies[0].intent_dmg = 12;
        s.enemies[0].intent_hits = 1;
        exact_execute_enemy_move(s, 0);
        CHECK(s.player.hp < p_hp0 && s.enemies[0].powers.get(PowerId::STRENGTH_POWER) == 3,
              "SuckPower DOES gain +3 Strength when damaging Player directly");
    }

    // 5. TaintedPower (v0.115.0): cleared on Extra Turn (BeforeSideTurnStart)!
    {
        CombatState s{};
        setup_necro_combat(s, {}, {mk_card(CardId::STRIKE_NECROBINDER)}, 1, 50, 0, 3, 0);
        s.player.powers.set(PowerId::TAINTED_POWER, 4);
        s.player.powers.set(PowerId::EXTRA_TURN_POWER, 1);
        CHECK(step_action(s, 0), "End turn with ExtraTurnPower + TaintedPower(4)");
        CHECK(s.player.powers.get(PowerId::TAINTED_POWER) == 0,
              "TaintedPower cleared at start of Extra Turn");
    }
    return true;
}

int main() {
    std::printf("=== Necrobinder Full C++20 Verification Suite ===\n");
    run_test("1. Starter kit, Ancients, Eternal & pool isolation", test_1_starter_ancients_and_pools);
    run_test("2. Osty lifecycle, interception, overflow & revive", test_2_osty_lifecycle_and_interception);
    run_test("3. Osty attacks, Calcify, Lethality, BoneFlute & HighFive", test_3_osty_attacks_and_modifiers);
    run_test("4. Doom (Regen-before-Doom, BookRepairKnife, EndOfDays, UndyingSigil, Player Doom)", test_4_doom_mechanics_and_relics);
    run_test("5. Souls, Haunt, DevourLife, Ethereal, BansheesCry & Eidolon", test_5_souls_and_ethereal_synergies);
    run_test("6. EnfeeblingTouch, Misery, Hang & Debilitate", test_6_powers_and_misery_hang);
    run_test("7. All 7 modal choices & Cleanse/Seance No-S/L determinization", test_7_seven_modal_choices_and_determinization);
    run_test("8. Cross-combat TheScythe & ForbiddenGrimoire persistence", test_8_cross_combat_scythe_and_grimoire);
    run_test("9. All 3 Necrobinder potions & pool isolation", test_9_necro_potions);
    run_test("10. Obs encoder, TT hash, LoopSigV3 & Lethal solver", test_10_obs_tt_loop_and_lethal);
    run_test("11. Audit P0/P1 regression lock (SicEm/Intangible/ReaperForm/BorrowedTime/Osty/Eidolon/Grimoire)", test_11_audit_p0_p1_regressions);
    run_test("12. Round-3 audit regression lock (SleightOfFlesh/Axebot/Eidolon/Snecko/Mask/OstyEOT/Misery/Melancholy)", test_12_round3_regressions);
    run_test("13. STS2 v0.115.0 updates (Fear/DeathMarch/BlightStrike/Sow/SculptingStrike+/SuckPower/Tainted)", test_13_v0115_updates);
    std::printf("\nSummary: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
