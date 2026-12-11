// Comprehensive C++20 verification suite for The Fool (STS2 v0.114.0)
// Covers: starter kit, Ancients, pools, Arrow/Impaled/Dislodge lifecycle, Aim/Quietus/Honing/Serrated,
// Wah/Cho/Ki melody system, Stretch/Bounce/Sadness/Joy, 4 Fool modal choices + determinization,
// ShowOff cross-combat persistence, MythicForm + 22 Tarots + Doom + Orbs, 9 Fool relics, 3 Fool potions,
// Obs 1-ply preview, TT hashing, LoopSigV3, and Lethal solver.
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

static void setup_fool_combat(
    CombatState& s,
    const std::vector<CardInstance>& hand_cards,
    const std::vector<CardInstance>& draw_cards = {},
    int num_enemies = 1,
    int16_t enemy_hp = 100,
    uint16_t fool_relic_mask = 0,
    int8_t energy = 10,
    uint8_t arrow_slots = 1)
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
    p.character = CHAR_FOOL;
    p.is_player_turn = 1;
    p.fool_relic_mask = fool_relic_mask;
    p.hp = 77;
    p.max_hp = 77;
    p.energy = energy;
    p.max_energy = energy;
    p.potion_slots = 3;
    p.arrow_slots_total = arrow_slots;
    p.arrow_slots_avail = arrow_slots;
    for (int i = 0; i < MAX_POTIONS; ++i) p.potions[i] = PotionId::NONE;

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
    run_reset(r0, 1001ULL, 0, 0.0f, CHAR_FOOL);
    run_reset(r10, 1001ULL, 10, 0.0f, CHAR_FOOL);

    CHECK(r0.character == CHAR_FOOL, "r0.character == CHAR_FOOL");
    CHECK(r0.max_hp == 77 && r0.hp == 77, "A0 Fool starts at 77/77 HP");
    CHECK(r10.max_hp == 77 && r10.hp == 61, "A10 Fool starts at 61/77 HP (truncated 77*0.8=61.6)");
    // Basic card / Spiral enchant / Potion rarity / Ancient colorless transform checks
    MasterCard mc_sf{CardId::STRIKE_FOOL}, mc_df{CardId::DEFEND_FOOL}, mc_fs{CardId::FOOLISH_SHOT};
    CHECK(is_card_basic_master(mc_sf) && is_card_basic_master(mc_df) && is_card_basic_master(mc_fs),
          "All 3 Fool basic cards recognized by is_card_basic_master");
    CHECK(is_card_enchantable_with(mc_sf, EnchantId::SPIRAL) && is_card_enchantable_with(mc_df, EnchantId::SPIRAL) &&
          !is_card_enchantable_with(mc_fs, EnchantId::SPIRAL),
          "Spiral enchant allowed on StrikeFool/DefendFool only");
    CHECK(get_potion_rarity_code(PotionId::PRECISION_POTION) == 2 &&
          get_potion_rarity_code(PotionId::BOTTLED_SONG) == 3 &&
          get_potion_rarity_code(PotionId::CRYSTALLINE_EUPHORIA) == 4,
          "Fool potion rarities (Common/Uncommon/Rare) exact");
    CHECK(is_transform_colorless_source(CardId::DIVINE_SHOT) && is_transform_colorless_source(CardId::LOST_LUTE),
          "Fool Ancient cards transform to Colorless");
    CHECK(r0.gold == 99 && r0.base_max_energy == 3 && r0.potion_slots == 3, "Starter gold/energy/potions");
    CHECK(r0.deck_count == 10, "A0 Fool starts with 10 cards");
    CHECK(r10.deck_count == 11, "A10 Fool starts with 11 cards (incl. AscendersBane)");
    CHECK(r0.num_relics == 1 && r0.relic_ids[0] == RelicId::SONG_BOW, "Starts with SongBow");
    CHECK((r0.fool_relic_mask & FRF_SONG_BOW) != 0, "FRF_SONG_BOW set");
    CHECK(r0.has_burning_blood == 0 && r0.silent_relic_mask == 0, "No IC/Silent starter relics");

    int ns = 0, nd = 0, nfs = 0;
    for (int i = 0; i < r0.deck_count; ++i) {
        if (r0.deck[i].id == CardId::STRIKE_FOOL) ns++;
        else if (r0.deck[i].id == CardId::DEFEND_FOOL) nd++;
        else if (r0.deck[i].id == CardId::FOOLISH_SHOT) nfs++;
    }
    CHECK(ns == 5 && nd == 4 && nfs == 1, "Starter deck: 5 StrikeFool, 4 DefendFool, 1 FoolishShot");

    // TouchOfOrobas: SongBow -> Storyteller
    run_obtain_relic(r0, kCatIdx_TOUCH_OF_OROBAS);
    CHECK((r0.fool_relic_mask & FRF_STORYTELLER) != 0, "TouchOfOrobas grants FRF_STORYTELLER");
    CHECK((r0.fool_relic_mask & FRF_SONG_BOW) == 0, "TouchOfOrobas replaces FRF_SONG_BOW");
    bool has_st = false, has_sb = false;
    for (int i = 0; i < r0.num_relics; ++i) {
        if (r0.relic_ids[i] == RelicId::STORYTELLER) has_st = true;
        if (r0.relic_ids[i] == RelicId::SONG_BOW) has_sb = true;
    }
    CHECK(has_st && !has_sb, "Storyteller replaces SongBow in relic_ids");

    // ArchaicTooth: FoolishShot -> DivineShot
    run_obtain_relic(r0, kCatIdx_ARCHAIC_TOOTH);
    bool has_divine = false, has_fshot = false;
    for (int i = 0; i < r0.deck_count; ++i) {
        if (r0.deck[i].id == CardId::DIVINE_SHOT) has_divine = true;
        if (r0.deck[i].id == CardId::FOOLISH_SHOT) has_fshot = true;
    }
    CHECK(has_divine && !has_fshot, "ArchaicTooth transforms FoolishShot -> DivineShot");

    // DustyTome: LostLute+
    RunState r_dt{};
    run_reset(r_dt, 2002ULL, 10, 0.0f, CHAR_FOOL);
    run_obtain_relic(r_dt, kCatIdx_DUSTY_TOME);
    bool has_lute_upg = false;
    for (int i = 0; i < r_dt.deck_count; ++i) {
        if (r_dt.deck[i].id == CardId::LOST_LUTE && r_dt.deck[i].upgraded) has_lute_upg = true;
    }
    CHECK(has_lute_upg, "DustyTome grants upgraded LostLute+");

    // Pool isolation: Fool rewards never drop IC/Silent class cards or relics
    RunState r_pool{};
    run_reset(r_pool, 3003ULL, 10, 0.0f, CHAR_FOOL);
    Rng rng;
    rng.seed(999ULL);
    for (int k = 0; k < 200; ++k) {
        CardId c0 = roll_class_card_by_rarity(rng, 2, CHAR_FOOL);
        CardId c1 = roll_class_card_by_rarity(rng, 3, CHAR_FOOL);
        CardId c2 = roll_class_card_by_rarity(rng, 4, CHAR_FOOL);
        CHECK(is_fool_supported_card(c0) && !is_silent_supported_card(c0), "Fool Common pool isolated");
        CHECK(is_fool_supported_card(c1) && !is_silent_supported_card(c1), "Fool Uncommon pool isolated");
        CHECK(is_fool_supported_card(c2) && !is_silent_supported_card(c2), "Fool Rare pool isolated");
    }
    bool saw_fool_pot = false;
    for (int k = 0; k < 400; ++k) {
        PotionId pid = roll_random_potion(rng, nullptr, CHAR_FOOL);
        CHECK(pid != PotionId::BLOOD_POTION && pid != PotionId::POISON_POTION && pid != PotionId::GHOST_IN_A_JAR,
              "Fool potion pool excludes IC/Silent class potions");
        if (pid == PotionId::PRECISION_POTION || pid == PotionId::BOTTLED_SONG || pid == PotionId::CRYSTALLINE_EUPHORIA) {
            saw_fool_pot = true;
        }
    }
    CHECK(saw_fool_pot, "Fool potion pool drops Fool class potions");

    // Relic catalog pool: pulls Fool class relics, never IC/Silent class relics
    bool saw_fool_rel = false;
    for (int k = 0; k < 200; ++k) {
        uint16_t cat = roll_relic_from_bag(r_pool, rng, 0, false);
        if (is_valid_relic_cat(cat)) {
            RelicId rid = get_catalog_relic_id(cat);
            CHECK(!is_silent_class_relic(rid), "Fool relic pool excludes Silent relics");
            if (is_fool_class_relic(rid)) saw_fool_rel = true;
        }
    }
    CHECK(saw_fool_rel, "Fool relic pool includes Fool class relics");

    return true;
}

static bool test_2_arrows_impaled_dislodge_and_quiver() {
    CombatState s{};
    setup_fool_combat(
        s,
        {
            mk_card(CardId::FOOLISH_SHOT),
            mk_card(CardId::FOOLISH_SHOT),
            mk_card(CardId::STRIKE_FOOL),
            mk_card(CardId::STRIKE_FOOL),
            mk_card(CardId::STRIKE_FOOL),
        },
        {},
        1, 100, FRF_TWINE, 10, 1);

    // 1st FoolishShot: deals 15 dmg, impales 1 arrow (hit_ctr = 3), avail = 0
    CHECK(step_action(s, 1 + 0 * 6 + 0), "Play 1st FoolishShot");
    CHECK(s.enemies[0].hp == 85, "FoolishShot deals 15 dmg");
    CHECK(s.player.arrow_slots_avail == 0, "1 arrow consumed");
    CHECK(s.enemies[0].impaled_arrows == 1 && s.enemies[0].impaled_hit_ctr == 3, "Enemy impaled with 1 arrow, hit_ctr=3");
    CHECK(s.enemies[0].powers.get(PowerId::IMPALED_POWER) == 3, "IMPALED_POWER synced to 3");

    // 2nd FoolishShot with 0 arrows: fizzles (0 dmg, still 1 impaled)
    CHECK(step_action(s, 1 + 0 * 6 + 0), "Play 2nd FoolishShot with 0 arrows");
    CHECK(s.enemies[0].hp == 85, "0-arrow Shoot deals 0 dmg");
    CHECK(s.enemies[0].impaled_arrows == 1, "0-arrow Shoot does not impale");

    // 3 powered StrikeFool hits tick hit_ctr 3 -> 2 -> 1 -> 0 and dislodge arrow (+4 Block from Twine!)
    CHECK(step_action(s, 1 + 0 * 6 + 0), "1st StrikeFool");
    CHECK(s.enemies[0].impaled_hit_ctr == 2 && s.player.arrow_slots_avail == 0, "hit_ctr=2");
    CHECK(step_action(s, 1 + 0 * 6 + 0), "2nd StrikeFool");
    CHECK(s.enemies[0].impaled_hit_ctr == 1 && s.player.arrow_slots_avail == 0, "hit_ctr=1");
    CHECK(step_action(s, 1 + 0 * 6 + 0), "3rd StrikeFool dislodges");
    CHECK(s.enemies[0].impaled_arrows == 0 && s.enemies[0].impaled_hit_ctr == 0, "Arrow dislodged after 3rd hit");
    CHECK(s.enemies[0].powers.get(PowerId::IMPALED_POWER) == 0, "IMPALED_POWER removed");
    CHECK(s.player.arrow_slots_avail == 1, "Arrow returned to player");
    CHECK(s.player.block == 4, "FRF_TWINE grants +4 Block on arrow dislodge");

    // Quiver + ExplosiveArrows + 2 Shots + EpicRetrieval on kill
    CombatState s2{};
    setup_fool_combat(
        s2,
        {
            mk_card(CardId::QUIVER),
            mk_card(CardId::EXPLOSIVE_ARROWS),
            mk_card(CardId::TWIN_SHOT),
            mk_card(CardId::FOOLISH_SHOT),
            mk_card(CardId::EPIC_RETRIEVAL),
        },
        {},
        2, 60, 0, 10, 1);

    CHECK(step_action(s2, 1 + 0 * 6), "Play Quiver");
    CHECK(s2.player.arrow_slots_total == 2 && s2.player.arrow_slots_avail == 2, "Quiver adds +1 slot (2/2)");
    CHECK(step_action(s2, 1 + 0 * 6), "Play ExplosiveArrows");
    CHECK(s2.player.powers.get(PowerId::EXPLOSIVE_ARROWS_POWER) > 0, "ExplosiveArrows power active");

    int16_t e1_hp_before = s2.enemies[1].hp;
    CHECK(step_action(s2, 1 + 0 * 6 + 0), "Play TwinShot on enemy 0 (1 arrow, 2 hits)");
    CHECK(s2.player.arrow_slots_avail == 1 && s2.enemies[0].impaled_arrows == 1, "TwinShot fires 1 arrow hitting twice");
    CHECK(s2.enemies[1].hp < e1_hp_before, "ExplosiveArrows dealt AoE damage to enemy 1 on impale");
    CHECK(step_action(s2, 1 + 0 * 6 + 0), "Play FoolishShot on enemy 0 (2nd arrow)");
    CHECK(s2.player.arrow_slots_avail == 0 && s2.enemies[0].impaled_arrows == 2, "Enemy 0 has 2 impaled arrows");

    // Lower enemy 0 HP so EpicRetrieval kills it and dislodges BOTH arrows (+6 Energy!)
    s2.enemies[0].hp = 5;
    int8_t e_before = s2.player.energy;
    CHECK(step_action(s2, 1 + 0 * 6 + 0), "Play EpicRetrieval killing enemy 0");
    CHECK(!s2.enemies[0].alive, "Enemy 0 killed");
    CHECK(s2.player.arrow_slots_avail == 2, "Both impaled arrows returned on enemy death");
    // EpicRetrieval costs 2, returns 2 arrows * 3 energy = +6 -> net +4
    CHECK(s2.player.energy == e_before - 2 + 6, "EpicRetrieval grants +3 Energy per dislodged arrow on kill");

    // Recall dislodges all arrows across enemies
    CombatState s3{};
    setup_fool_combat(
        s3,
        {mk_card(CardId::FOOLISH_SHOT), mk_card(CardId::RECALL)},
        {},
        1, 100, 0, 10, 1);
    CHECK(step_action(s3, 1 + 0 * 6 + 0), "Shoot enemy 0");
    CHECK(s3.player.arrow_slots_avail == 0 && s3.enemies[0].impaled_arrows == 1, "Impaled");
    CHECK(step_action(s3, 1 + 0 * 6), "Play Recall");
    CHECK(s3.player.arrow_slots_avail == 1 && s3.enemies[0].impaled_arrows == 0, "Recall retrieves arrow");

    return true;
}

static bool test_3_aim_heavyshot_wahhammer_nail_rainshot() {
    // Aim applies to Shoot (HeavyShot 3x / 4x), NOT melee StrikeFool; WahHammer 2x on impaled
    CombatState s{};
    setup_fool_combat(
        s,
        {
            mk_card(CardId::STRIKE_FOOL),
            mk_card(CardId::HEAVY_SHOT),       // base 14 + 3*Aim
            mk_card(CardId::HEAVY_SHOT, true), // upg 14 + 4*Aim (wait: verify exact upg_dmg!)
            mk_card(CardId::WAH_HAMMER),       // 2x when target impaled
            mk_card(CardId::NAIL),             // only hits impaled, applies Weak+Vuln
        },
        {},
        1, 200, 0, 10, 3);
    s.player.powers.add(PowerId::AIM_POWER, 5);

    // StrikeFool: melee -> ignores Aim (6 dmg)
    CHECK(step_action(s, 1 + 0 * 6 + 0), "StrikeFool");
    CHECK(s.enemies[0].hp == 194, "StrikeFool ignores Aim (6 dmg)");

    // HeavyShot (unupg): base 16 + 3*5 = 31 dmg (impales 1 arrow, consumes Aim!)
    const CardMeta hsm = get_card_meta(CardId::HEAVY_SHOT);
    int16_t hp_before = s.enemies[0].hp;
    CHECK(step_action(s, 1 + 0 * 6 + 0), "HeavyShot");
    CHECK(hp_before - s.enemies[0].hp == hsm.base_dmg + 3 * 5, "HeavyShot applies 3x Aim");
    CHECK(s.player.powers.get(PowerId::AIM_POWER) == 0, "AimPower consumed after arrow shot");
    CHECK(s.enemies[0].impaled_arrows == 1, "Enemy 0 impaled");

    // Re-apply Aim=5 then HeavyShot+ (upg): upg_dmg + 4*5
    s.player.powers.add(PowerId::AIM_POWER, 5);
    hp_before = s.enemies[0].hp;
    CHECK(step_action(s, 1 + 0 * 6 + 0), "HeavyShot+");
    CHECK(hp_before - s.enemies[0].hp == hsm.upg_dmg + 4 * 5, "HeavyShot+ applies 4x Aim");

    // WahHammer on impaled enemy: 2x base_dmg
    const CardMeta whm = get_card_meta(CardId::WAH_HAMMER);
    hp_before = s.enemies[0].hp;
    CHECK(step_action(s, 1 + 0 * 6 + 0), "WahHammer on impaled");
    CHECK(hp_before - s.enemies[0].hp == whm.base_dmg * 2, "WahHammer deals 2x on impaled target");

    // Nail on impaled enemy: hits + applies Weak & Vuln
    hp_before = s.enemies[0].hp;
    CHECK(step_action(s, 1 + 0 * 6 + 0), "Nail on impaled");
    CHECK(s.enemies[0].hp < hp_before, "Nail damages impaled enemy");
    CHECK(s.enemies[0].powers.get(PowerId::WEAK_POWER) > 0 && s.enemies[0].powers.get(PowerId::VULNERABLE_POWER) > 0,
          "Nail applies Weak + Vulnerable");

    // Nail on non-impaled enemy: deals 0 damage and applies 0 debuffs
    CombatState s_ni{};
    setup_fool_combat(s_ni, {mk_card(CardId::NAIL)}, {}, 1, 100, 0, 10, 1);
    CHECK(step_action(s_ni, 1 + 0 * 6 + 0), "Nail on non-impaled");
    CHECK(s_ni.enemies[0].hp == 100 && s_ni.enemies[0].powers.get(PowerId::VULNERABLE_POWER) == 0,
          "Nail does nothing on non-impaled target");

    // RainShot splash to other enemies
    CombatState s_rs{};
    setup_fool_combat(s_rs, {mk_card(CardId::RAIN_SHOT)}, {}, 2, 100, 0, 10, 1);
    s_rs.player.powers.add(PowerId::AIM_POWER, 4);
    CHECK(step_action(s_rs, 1 + 0 * 6 + 0), "RainShot on enemy 0");
    CHECK(s_rs.enemies[0].hp < 100 && s_rs.enemies[1].hp < 100, "RainShot damages primary and splashes secondary");
    CHECK(s_rs.enemies[0].impaled_arrows == 1 && s_rs.enemies[1].impaled_arrows == 0, "RainShot only impales primary target");

    return true;
}

static bool test_4_melody_wah_cho_ki_and_kiverse_encore() {
    CombatState s{};
    setup_fool_combat(
        s,
        {
            mk_card(CardId::WAH_TOUCH),    // Wah
            mk_card(CardId::CHO_LIMBS),    // Cho (cost -2 when Wah or Ki started!)
            mk_card(CardId::KI_VERSE),     // Ki (replays Wah/Cho cards!)
            mk_card(CardId::CODA),         // cost -2 * melodies_this_turn
            mk_card(CardId::WAH_TOUCH),    // should be replayed by KiVerse!
        },
        {},
        1, 200, FRF_CONDUCTORS_BATON, 10, 1);

    // Before Wah: ChoLimbs costs 2
    CHECK(get_card_cost_in_combat(s, s.player.hand.cards[1]) == 2, "ChoLimbs base cost 2");
    CHECK(step_action(s, 1 + 0 * 6 + 0), "Play WahTouch");
    CHECK(s.player.wah_started_turn == 1 && melodies_this_turn(s.player) == 1, "Wah started = 1");

    // After Wah: ChoLimbs costs 0 (-2)!
    CHECK(get_card_cost_in_combat(s, s.player.hand.cards[0]) == 0, "ChoLimbs costs 0 after Wah");
    CHECK(step_action(s, 1 + 0 * 6), "Play ChoLimbs");
    CHECK(s.player.cho_started_turn == 1 && melodies_this_turn(s.player) == 2, "Melodies = 2");

    // Play KiVerse -> melodies = 3 -> ConductorsBaton triggers ConductorsBatonPower(1)!
    CHECK(step_action(s, 1 + 0 * 6), "Play KiVerse");
    CHECK(melodies_this_turn(s.player) == 3, "Melodies = 3");
    CHECK(s.player.powers.get(PowerId::CONDUCTORS_BATON_POWER) == 1, "ConductorsBaton procs at 3 melodies");

    // Coda cost reduced by 2*3 = 6 -> 0!
    CHECK(get_card_cost_in_combat(s, s.player.hand.cards[0]) == 0, "Coda costs 0 at 3 melodies");
    CHECK(step_action(s, 1 + 0 * 6 + 0), "Play Coda");

    // Next WahTouch should replay via KiVerse (deals 2x hits!)
    int16_t hp_before = s.enemies[0].hp;
    const CardMeta wtm = get_card_meta(CardId::WAH_TOUCH);
    CHECK(step_action(s, 1 + 0 * 6 + 0), "Play WahTouch with KiVerse active");
    // Enemy is Vulnerable from 1st WahTouch (+50% dmg) and WahTouch replays twice!
    int32_t single_vuln = static_cast<int32_t>(std::floor(wtm.base_dmg * 1.5));
    CHECK(hp_before - s.enemies[0].hp == single_vuln * 2, "KiVerse replays Wah card");

    // Lullaby applied AFTER 3 melodies must NOT retroactively proc on next card play!
    CombatState s_lul{};
    setup_fool_combat(
        s_lul,
        {mk_card(CardId::WAH_CHO_KI), mk_card(CardId::LULLABY), mk_card(CardId::STRIKE_FOOL)},
        {},
        1, 200, 0, 10, 1);
    CHECK(step_action(s_lul, 1 + 0 * 6), "Play WahChoKi (3 melodies)");
    CHECK(melodies_this_turn(s_lul.player) == 3, "WahChoKi gives all 3 melodies");
    CHECK(step_action(s_lul, 1 + 0 * 6), "Play Lullaby after 3 melodies");
    CHECK((s_lul.player.lullaby_paid_mask & 1u) != 0, "Lullaby AfterApplied marks current epoch paid when melodies>=3");

    // EncorePower caps remaining plays
    CombatState s_enc{};
    setup_fool_combat(
        s_enc,
        {mk_card(CardId::STRIKE_FOOL), mk_card(CardId::STRIKE_FOOL), mk_card(CardId::STRIKE_FOOL)},
        {},
        1, 100, 0, 10, 1);
    s_enc.player.powers.add(PowerId::ENCORE_POWER, 2);
    CHECK(can_play_card_untargeted(s_enc, 0), "Encore 0/2 playable");
    CHECK(step_action(s_enc, 1 + 0 * 6 + 0), "Play 1st card under Encore");
    CHECK(step_action(s_enc, 1 + 0 * 6 + 0), "Play 2nd card under Encore");
    CHECK(!can_play_card_untargeted(s_enc, 0), "Encore 2/2 blocks 3rd card play");

    return true;
}

static bool test_5_stretch_bounce_sadness_joy_mourning() {
    // Stretch snapshot + ChoFirm double block + Stretch consumed
    CombatState s{};
    setup_fool_combat(
        s,
        {mk_card(CardId::CHO_FIRM), mk_card(CardId::DEFEND_FOOL)},
        {},
        1, 100, 0, 10, 1);
    s.player.powers.add(PowerId::STRETCH_POWER, 6);
    const CardMeta cfm = get_card_meta(CardId::CHO_FIRM);
    CHECK(step_action(s, 1 + 0 * 6), "Play ChoFirm with 1 arrow and Stretch 6");
    // ChoFirm gains block TWICE when arrow available, both benefiting from snapshot Stretch=6!
    CHECK(s.player.block == (cfm.base_blk + 6) * 2, "ChoFirm doubles block with Stretch snapshot");
    CHECK(s.player.powers.get(PowerId::STRETCH_POWER) == 0, "Stretch consumed after ChoFirm");
    CHECK(step_action(s, 1 + 0 * 6), "Play DefendFool after Stretch consumed");
    CHECK(s.player.block == (cfm.base_blk + 6) * 2 + 5, "DefendFool gets base 5 block");

    // MourningBlow calls CombatState.CreateCard<Sadness>() -> bumps sadness_generated_combat & triggers Fertilizer!
    CombatState s_mb{};
    setup_fool_combat(
        s_mb,
        {mk_card(CardId::MOURNING_BLOW)},
        {},
        1, 100, FRF_FERTILIZER, 10, 1);
    CHECK(step_action(s_mb, 1 + 0 * 6 + 0), "Play MourningBlow");
    CHECK(s_mb.player.sadness_generated_combat == 1, "MourningBlow CreateCard<Sadness> bumps sadness_generated_combat");
    CHECK(s_mb.player.powers.get(PowerId::STRENGTH_POWER) == 1, "MourningBlow triggers Fertilizer (+1 Str)");
    bool has_sad_in_hand = false;
    for (int i = 0; i < s_mb.player.hand.count; ++i) {
        if (s_mb.player.hand.cards[i].id == CardId::SADNESS) has_sad_in_hand = true;
    }
    CHECK(has_sad_in_hand, "MourningBlow puts Sadness into Hand");

    // Real Sadness generation bumps sadness_generated_combat + Fertilizer (+1 Str) + Anguish scaling
    CombatState s_sad{};
    setup_fool_combat(
        s_sad,
        {mk_card(CardId::ANGUISH)},
        {},
        1, 100, FRF_FERTILIZER, 10, 1);
    generate_sadness_into_hand(s_sad, 2);
    CHECK(s_sad.player.sadness_generated_combat == 2, "sadness_generated_combat == 2");
    CHECK(s_sad.player.powers.get(PowerId::STRENGTH_POWER) == 2, "FRF_FERTILIZER grants +1 Str per Sadness");
    const CardMeta angm = get_card_meta(CardId::ANGUISH);
    CHECK(step_action(s_sad, 1 + 0 * 6 + 0), "Play Anguish");
    // base_dmg + 2 * magic + 2 Strength
    CHECK(100 - s_sad.enemies[0].hp == angm.base_dmg + 2 * angm.base_magic + 2, "Anguish scales with sadness_generated_combat");

    // Joy gives +1/+2 Energy
    CombatState s_joy{};
    setup_fool_combat(s_joy, {mk_card(CardId::JOY), mk_card(CardId::JOY, true)}, {}, 1, 100, 0, 1, 1);
    CHECK(step_action(s_joy, 1 + 0 * 6), "Play Joy");
    CHECK(s_joy.player.energy == 2, "Joy grants +1 Energy");
    CHECK(step_action(s_joy, 1 + 0 * 6), "Play Joy+");
    CHECK(s_joy.player.energy == 4, "Joy+ grants +2 Energy");

    return true;
}

static bool test_6_modal_choices_determinize_and_showoff() {
    // 1. Florescence -> transforms chosen hand card into TheShot (2 other cards so modal opens!)
    CombatState s_fl{};
    setup_fool_combat(
        s_fl,
        {mk_card(CardId::FLORESCENCE, true), mk_card(CardId::DEFEND_FOOL), mk_card(CardId::STRIKE_FOOL)},
        {},
        1, 100, 0, 10, 1);
    CHECK(step_action(s_fl, 1 + 0 * 6), "Play Florescence+");
    CHECK(s_fl.choice.mode == CHOICE_FLORESCENCE, "Entered CHOICE_FLORESCENCE");
    CHECK(step_combat_env_action(s_fl, ACT_EXT_CHOICE_START + 0), "Choose DefendFool for Florescence+");
    CHECK(s_fl.choice.mode == CHOICE_NONE, "Exited CHOICE_FLORESCENCE");
    CHECK(s_fl.player.hand.count == 2 && s_fl.player.hand.cards[0].id == CardId::THE_SHOT &&
          (s_fl.player.hand.cards[0].flags & CF_UPGRADED) != 0,
          "Florescence+ transformed DefendFool into TheShot+");

    // 2. KiChant -> determinized clone preserves revealed top-k cards & shuffles hidden tail!
    RunState r_kc{};
    run_reset(r_kc, 4040ULL, 10, 0.0f, CHAR_FOOL);
    r_kc.phase = PHASE_COMBAT;
    setup_fool_combat(
        r_kc.combat,
        {mk_card(CardId::KI_CHANT)},
        {
            mk_card(CardId::THE_SHOT),
            mk_card(CardId::WAH_HAMMER),
            mk_card(CardId::CHO_FIRM),
            mk_card(CardId::STRIKE_FOOL),
            mk_card(CardId::DEFEND_FOOL),
            mk_card(CardId::HEAVY_SHOT),
        },
        1, 100, 0, 10, 1);
    CHECK(step_action(r_kc.combat, 1 + 0 * 6), "Play KiChant");
    CHECK(r_kc.combat.choice.mode == CHOICE_KICHANT && r_kc.combat.choice.num_candidates == 3,
          "Entered CHOICE_KICHANT with 3 revealed candidates");
    RunState det_kc{};
    search::run_clone_determinized_strict_v3(r_kc, det_kc, 99999ULL);
    CHECK(det_kc.combat.player.draw.cards[0].id == CardId::THE_SHOT &&
          det_kc.combat.player.draw.cards[1].id == CardId::WAH_HAMMER &&
          det_kc.combat.player.draw.cards[2].id == CardId::CHO_FIRM,
          "Determinized clone preserves top-3 revealed KiChant cards");
    CHECK(step_combat_env_action(det_kc.combat, ACT_EXT_CHOICE_START + 1), "Pick WahHammer from KiChant");
    CHECK(det_kc.combat.player.hand.count == 1 && det_kc.combat.player.hand.cards[0].id == CardId::WAH_HAMMER,
          "KiChant puts chosen card in hand");
    CHECK(det_kc.combat.player.discard.count >= 2, "KiChant discards remaining revealed cards");

    // 3. LockedIn -> determinized clone remaps Shoot candidate indices cleanly!
    RunState r_li{};
    run_reset(r_li, 5050ULL, 10, 0.0f, CHAR_FOOL);
    r_li.phase = PHASE_COMBAT;
    setup_fool_combat(
        r_li.combat,
        {mk_card(CardId::LOCKED_IN)},
        {
            mk_card(CardId::STRIKE_FOOL),
            mk_card(CardId::DEFEND_FOOL),
            mk_card(CardId::HEAVY_SHOT),
            mk_card(CardId::DEFEND_FOOL),
            mk_card(CardId::TWIN_SHOT),
        },
        1, 100, 0, 10, 1);
    CHECK(step_action(r_li.combat, 1 + 0 * 6), "Play LockedIn");
    CHECK(r_li.combat.choice.mode == CHOICE_LOCKED_IN && r_li.combat.choice.num_candidates == 2,
          "Entered CHOICE_LOCKED_IN with 2 Shoot candidates");
    RunState det_li{};
    search::run_clone_determinized_strict_v3(r_li, det_li, 77777ULL);
    for (int k = 0; k < det_li.combat.choice.num_candidates; ++k) {
        uint8_t idx = det_li.combat.choice.candidates[k];
        CHECK(idx < det_li.combat.player.draw.count && is_shoot_card(det_li.combat.player.draw.cards[idx].id),
              "Determinized LockedIn candidate index still points to Shoot card");
    }
    CHECK(step_combat_env_action(det_li.combat, ACT_EXT_CHOICE_START + 0), "Pick Shoot card from LockedIn");
    CHECK(det_li.combat.player.hand.count == 1 && is_shoot_card(det_li.combat.player.hand.cards[0].id),
          "LockedIn tutors Shoot card to hand");

    // 4. ShowOff permanent Aim persistence across combats via deck_slot!
    RunState r_so{};
    run_reset(r_so, 6060ULL, 10, 0.0f, CHAR_FOOL);
    int so_slot = r_so.deck_count;
    MasterCard mc{};
    mc.id = CardId::SHOW_OFF;
    mc.upgraded = 0;
    mc.misc = 0;
    r_so.deck[r_so.deck_count++] = mc;

    r_so.phase = PHASE_COMBAT;
    CardInstance so_ci = mk_card(CardId::SHOW_OFF);
    so_ci.deck_slot = static_cast<uint8_t>(so_slot);
    setup_fool_combat(r_so.combat, {so_ci, mk_card(CardId::FOOLISH_SHOT)}, {}, 1, 15, 0, 10, 1);
    CHECK(step_action(r_so.combat, 1 + 0 * 6), "Play ShowOff");
    CHECK(r_so.combat.player.showoff_count == 1, "ShowOff slot registered");
    CHECK(step_action(r_so.combat, 1 + 0 * 6 + 0), "Kill enemy with FoolishShot");
    CHECK(r_so.combat.done && r_so.combat.won, "Combat won via Shot kill");
    sync_combat_to_run_counters(r_so);
    CHECK(r_so.deck[so_slot].misc == 3, "ShowOff permanent Aim (+3 in v0.115.0) synced to master deck!");

    return true;
}

static bool test_7_mythic_form_tarots_doom_and_orbs() {
    // 1. Death applies DoomPower -> kills enemy at Enemy EOT when doom >= hp!
    CombatState s_dm{};
    setup_fool_combat(s_dm, {mk_card(CardId::DEATH)}, {}, 1, 20, 0, 10, 1);
    CHECK(step_action(s_dm, 1 + 0 * 6 + 0), "Play Death Tarot");
    CHECK(s_dm.enemies[0].powers.get(PowerId::DOOM_POWER) >= 20, "Death applied >=20 DoomPower");
    CHECK(s_dm.enemies[0].alive, "Enemy still alive during player turn");
    CHECK(step_action(s_dm, 0), "End Turn -> Enemy EOT Doom kill");
    CHECK(!s_dm.enemies[0].alive && s_dm.done && s_dm.won, "DoomPower killed enemy at Enemy EOT");

    // 2. Judgement executes enemy <= 30 HP, ignores enemy > 30 HP
    CombatState s_jd{};
    setup_fool_combat(s_jd, {mk_card(CardId::JUDGEMENT), mk_card(CardId::JUDGEMENT)}, {}, 2, 50, 0, 10, 1);
    s_jd.enemies[0].hp = 30;
    s_jd.enemies[1].hp = 31;
    CHECK(step_action(s_jd, 1 + 0 * 6 + 0), "Judgement on 30 HP enemy");
    CHECK(!s_jd.enemies[0].alive, "Judgement executed 30 HP enemy");
    CHECK(step_action(s_jd, 1 + 0 * 6 + 1), "Judgement on 31 HP enemy");
    CHECK(s_jd.enemies[1].alive && s_jd.enemies[1].hp == 31, "Judgement spared 31 HP enemy");

    // 3. TheMagician channels Orbs + passive EOT + FIFO Evoke
    CombatState s_mag{};
    setup_fool_combat(s_mag, {mk_card(CardId::THE_MAGICIAN)}, {}, 1, 100, 0, 10, 1);
    CHECK(step_action(s_mag, 1 + 0 * 6), "Play TheMagician");
    CHECK(s_mag.player.orb_slot_count >= 3 && s_mag.player.orb_count >= 1, "TheMagician added orb slots and channeled orb");
    // Channel Frost until slots full + 1 more to test FIFO Evoke!
    while (s_mag.player.orb_count < s_mag.player.orb_slot_count) {
        channel_orb(s_mag, ORB_FROST);
    }
    int16_t blk_before = s_mag.player.block;
    uint8_t oldest_type = s_mag.player.orbs[0].type;
    channel_orb(s_mag, ORB_FROST); // Evokes oldest orb!
    CHECK(s_mag.player.orb_count == s_mag.player.orb_slot_count, "Orb count stays at slot cap after Evoke");
    if (oldest_type == ORB_FROST) CHECK(s_mag.player.block >= blk_before + 5, "Frost Evoke granted +5 Block");

    // GlassOrb passive EOT AoE + decrement + Evoke 2x AoE
    CombatState s_gl{};
    setup_fool_combat(s_gl, {}, {}, 2, 100, 0, 10, 1);
    s_gl.player.orb_slot_count = 1;
    channel_orb(s_gl, ORB_GLASS);
    CHECK(s_gl.player.orb_count == 1 && s_gl.player.orbs[0].type == ORB_GLASS && s_gl.player.orbs[0].charge == 4,
          "GlassOrb starts with charge 4");
    trigger_orbs_turn_end(s_gl);
    CHECK(s_gl.enemies[0].hp == 96 && s_gl.enemies[1].hp == 96 && s_gl.player.orbs[0].charge == 3,
          "GlassOrb EOT deals 4 AoE and decrements charge to 3");
    evoke_oldest_orb(s_gl);
    CHECK(s_gl.enemies[0].hp == 90 && s_gl.enemies[1].hp == 90 && s_gl.player.orb_count == 0,
          "GlassOrb Evoke deals 2*3=6 AoE");

    // 4. TheHermit modal: Curse -> Exhaust, non-Curse -> Discard + Draw (2 other cards so modal opens!)
    CombatState s_hm{};
    setup_fool_combat(
        s_hm,
        {mk_card(CardId::THE_HERMIT), mk_card(CardId::INJURY), mk_card(CardId::DEFEND_FOOL)},
        {mk_card(CardId::STRIKE_FOOL), mk_card(CardId::DEFEND_FOOL), mk_card(CardId::WAH_TOUCH)},
        1, 100, 0, 10, 1);
    CHECK(step_action(s_hm, 1 + 0 * 6), "Play TheHermit");
    CHECK(s_hm.choice.mode == CHOICE_HERMIT_HAND, "Entered CHOICE_HERMIT_HAND");
    CHECK(step_combat_env_action(s_hm, ACT_EXT_CHOICE_START + 0), "Choose Injury curse");
    CHECK(s_hm.player.exhaust.count == 2 && s_hm.player.exhaust.cards[0].id == CardId::INJURY &&
          s_hm.player.exhaust.cards[1].id == CardId::THE_HERMIT,
          "TheHermit exhausted Curse and itself");
    CHECK(s_hm.player.hand.count == 4, "TheHermit kept DefendFool and drew 3 cards");

    // 5. TheTower scales with combat.floor_num
    CombatState s_tw{};
    setup_fool_combat(s_tw, {mk_card(CardId::THE_TOWER)}, {}, 1, 200, 0, 10, 1);
    s_tw.floor_num = 15;
    const CardMeta twm = get_card_meta(CardId::THE_TOWER);
    CHECK(step_action(s_tw, 1 + 0 * 6 + 0), "Play TheTower on floor 15");
    CHECK(200 - s_tw.enemies[0].hp == 15 * twm.base_magic, "TheTower dealt floor * magic damage");

    return true;
}

static bool test_8_relics_potions_obs_search_and_lethal() {
    // 1. WhittlingKnife grants +5 Aim on shuffle
    CombatState s_wk{};
    setup_fool_combat(s_wk, {}, {}, 1, 100, FRF_WHITTLING_KNIFE, 10, 1);
    s_wk.player.discard.push_back(mk_card(CardId::STRIKE_FOOL));
    shuffle_discard_into_draw(s_wk);
    CHECK(s_wk.player.powers.get(PowerId::AIM_POWER) == 5, "FRF_WHITTLING_KNIFE grants +5 Aim on shuffle");

    // 2. Fool Potions: PrecisionPotion, BottledSong, CrystallineEuphoria
    CombatState s_pot{};
    setup_fool_combat(s_pot, {mk_card(CardId::STRIKE_FOOL)}, {}, 1, 100, 0, 3, 1);
    s_pot.player.potions[0] = PotionId::PRECISION_POTION;
    s_pot.player.potions[1] = PotionId::BOTTLED_SONG;
    s_pot.player.potions[2] = PotionId::CRYSTALLINE_EUPHORIA;
    s_pot.player.potions_held_count = 3;
    CHECK(step_action(s_pot, 61 + 0 * 6), "Drink PrecisionPotion");
    CHECK(s_pot.player.powers.get(PowerId::AIM_POWER) > 0, "PrecisionPotion grants AimPower");
    int hand_before = s_pot.player.hand.count;
    CHECK(step_action(s_pot, 61 + 1 * 6), "Drink BottledSong");
    CHECK(s_pot.player.hand.count > hand_before, "BottledSong generates melody card(s)");
    CHECK(step_action(s_pot, 61 + 2 * 6), "Drink CrystallineEuphoria");
    bool saw_joy = false;
    for (int i = 0; i < s_pot.player.hand.count; ++i) {
        if (s_pot.player.hand.cards[i].id == CardId::JOY) saw_joy = true;
    }
    CHECK(saw_joy, "CrystallineEuphoria generates Joy into hand");

    // 3. Obs Encoder: Fool globals, 9 relic_bits, enemy impaled_arrows, and 1-ply preview (1 vs 0 arrows!)
    RunState r_obs{};
    run_reset(r_obs, 8080ULL, 10, 0.0f, CHAR_FOOL);
    r_obs.fool_relic_mask = (1u << 9) - 1u; // all 9 Fool relics
    r_obs.phase = PHASE_COMBAT;
    setup_fool_combat(
        r_obs.combat,
        {mk_card(CardId::FOOLISH_SHOT), mk_card(CardId::JUDGEMENT)},
        {},
        1, 25, r_obs.fool_relic_mask, 5, 1);
    r_obs.combat.enemies[0].impaled_arrows = 2;
    r_obs.combat.enemies[0].impaled_hit_ctr = 2;
    sync_enemy_impaled_power(r_obs.combat.enemies[0]);

    float globals[OBS_GLOBAL_F], relic_bits[OBS_RELIC_BITS], act_feats[OBS_MAX_ACTIVE * OBS_TOKEN_F], cand_feats[OBS_MAX_CANDS * OBS_CAND_F];
    int32_t act_types[OBS_MAX_ACTIVE], act_eids[OBS_MAX_ACTIVE], deck_eids[OBS_MAX_DECK_BAG], relic_eids[OBS_MAX_RELIC_BAG], cand_act[OBS_MAX_CANDS];
    uint8_t deck_counts[OBS_MAX_DECK_BAG * 3], deck_meta[OBS_MAX_DECK_BAG * 2], e_pwr_tok[OBS_MAX_ENEMIES], cand_mask[OBS_MAX_CANDS], is_macro = 0;
    int16_t p_pids[OBS_MAX_POWERS], p_pamts[OBS_MAX_POWERS], e_pids[OBS_MAX_ENEMIES * OBS_MAX_POWERS], e_pamts[OBS_MAX_ENEMIES * OBS_MAX_POWERS];
    int16_t cand_src[OBS_MAX_CANDS], cand_dst[OBS_MAX_CANDS], cand_sem[OBS_MAX_CANDS];

    encode_obs(r_obs, globals, relic_bits, act_types, act_eids, act_feats, deck_eids, deck_counts, deck_meta,
               relic_eids, p_pids, p_pamts, e_pwr_tok, e_pids, e_pamts, cand_mask, cand_src, cand_dst, cand_sem,
               cand_feats, cand_act, &is_macro, nullptr, nullptr, nullptr, nullptr);

    CHECK(globals[79] == -1.0f, "Fool globals[79] == -1.0f");
    static constexpr int kFoolRelicBitSlots[9] = {12, 13, 23, 24, 25, 26, 27, 28, 189};
    for (int b = 0; b < 9; ++b) {
        CHECK(relic_bits[kFoolRelicBitSlots[b]] == 1.0f, "All 9 Fool relic_bits mapped cleanly");
    }
    bool saw_impaled_cnt = false;
    for (int pi = 0; pi < OBS_MAX_POWERS; ++pi) {
        if (e_pids[pi] == static_cast<int16_t>(PowerId::AIM_POWER) && e_pamts[pi] == 2) saw_impaled_cnt = true;
    }
    CHECK(saw_impaled_cnt, "Enemy impaled_arrows=2 attached via zero-collision AIM_POWER slot");

    // Check 1-ply preview: FoolishShot has >0 dmg with 1 arrow, Judgement shows kills_target=1.0 on 25 HP!
    bool fshot_pos = false, judge_kills = false;
    for (int c = 0; c < OBS_MAX_CANDS; ++c) {
        if (!cand_mask[c]) continue;
        if (cand_act[c] == 1 + 0 * 6 + 0 && cand_feats[c * OBS_CAND_F + 0] > 0.2f) fshot_pos = true;
        if (cand_act[c] == 1 + 1 * 6 + 0 && cand_feats[c * OBS_CAND_F + 2] == 1.0f) judge_kills = true;
    }
    CHECK(fshot_pos, "1-ply preview shows FoolishShot damage with 1 arrow");
    CHECK(judge_kills, "1-ply preview shows Judgement execute kill on 25 HP enemy");

    // Now set arrow_slots_avail = 0 -> FoolishShot 1-ply preview must show 0 dmg!
    r_obs.combat.player.arrow_slots_avail = 0;
    encode_obs(r_obs, globals, relic_bits, act_types, act_eids, act_feats, deck_eids, deck_counts, deck_meta,
               relic_eids, p_pids, p_pamts, e_pwr_tok, e_pids, e_pamts, cand_mask, cand_src, cand_dst, cand_sem,
               cand_feats, cand_act, &is_macro, nullptr, nullptr, nullptr, nullptr);
    for (int c = 0; c < OBS_MAX_CANDS; ++c) {
        if (cand_mask[c] && cand_act[c] == 1 + 0 * 6 + 0) {
            CHECK(cand_feats[c * OBS_CAND_F + 0] == 0.0f, "1-ply preview shows 0 dmg for Shoot when 0 arrows");
        }
    }

    // 4. TT hash distinguishes Fool arrow count & melody state
    uint64_t h0 = search::hash_combat_state_full(r_obs);
    r_obs.combat.player.arrow_slots_avail = 1;
    uint64_t h1 = search::hash_combat_state_full(r_obs);
    CHECK(h0 != h1, "TT hash distinguishes arrow_slots_avail");
    r_obs.combat.player.wah_started_turn = 1;
    uint64_t h2 = search::hash_combat_state_full(r_obs);
    CHECK(h1 != h2, "TT hash distinguishes wah_started_turn");

    // 5. LoopSigV3 rejects arrow consumption, finite arrow dislodging, AND KiVerse->Aim cross-buff masking!
    search::LoopSigV3 ls_prev = search::make_loop_sig(r_obs);
    r_obs.combat.player.cards_played_turn++;
    r_obs.combat.enemies[0].hp -= 5;
    r_obs.combat.player.arrow_slots_avail = 0;
    search::LoopSigV3 ls_cur = search::make_loop_sig(r_obs);
    CHECK(!search::is_verified_productive_loop(ls_prev, ls_cur, r_obs.combat),
          "LoopSigV3 rejects cycle that consumes arrow slot");
    // Now simulate dislodging an impaled arrow (arrow_slots_avail increases, enemy impaled decreases)
    r_obs.combat.player.arrow_slots_avail = 2;
    r_obs.combat.enemies[0].impaled_arrows = 1;
    search::LoopSigV3 ls_dislodge = search::make_loop_sig(r_obs);
    CHECK(!search::is_verified_productive_loop(ls_prev, ls_dislodge, r_obs.combat),
          "LoopSigV3 rejects finite arrow-dislodge cycle");
    // Cross-buff substitution: consuming 1 KiVerse while gaining +5 Aim (WhittlingKnife) must STILL be rejected!
    r_obs.combat.player.arrow_slots_avail = 1;
    r_obs.combat.enemies[0].impaled_arrows = 2;
    r_obs.combat.player.powers.set(PowerId::KI_VERSE_POWER, 1);
    r_obs.combat.player.powers.set(PowerId::AIM_POWER, 0);
    search::LoopSigV3 ls_kv_prev = search::make_loop_sig(r_obs);
    r_obs.combat.player.cards_played_turn++;
    r_obs.combat.enemies[0].hp -= 5;
    r_obs.combat.player.powers.set(PowerId::KI_VERSE_POWER, 0);
    r_obs.combat.player.powers.set(PowerId::AIM_POWER, 5);
    search::LoopSigV3 ls_kv_cur = search::make_loop_sig(r_obs);
    CHECK(!search::is_verified_productive_loop(ls_kv_prev, ls_kv_cur, r_obs.combat),
          "LoopSigV3 rejects KiVerse consumption masked by WhittlingKnife +5 Aim");

    // Impaled hit-counter wrap (1 -> 0 -> 3 -> 2): must NOT falsely pass LoopSigV3!
    r_obs.combat.player.powers.set(PowerId::KI_VERSE_POWER, 0);
    r_obs.combat.player.powers.set(PowerId::AIM_POWER, 0);
    r_obs.combat.enemies[0].impaled_arrows = 1;
    r_obs.combat.enemies[0].impaled_hit_ctr = 1;
    search::LoopSigV3 ls_imp_prev = search::make_loop_sig(r_obs);
    r_obs.combat.player.cards_played_turn++;
    r_obs.combat.enemies[0].hp -= 5;
    r_obs.combat.enemies[0].impaled_hit_ctr = 2;
    search::LoopSigV3 ls_imp_cur = search::make_loop_sig(r_obs);
    CHECK(!search::is_verified_productive_loop(ls_imp_prev, ls_imp_cur, r_obs.combat),
          "LoopSigV3 rejects Impaled hit_ctr wrap (1 -> 2)");

    // Arrow conservation on fatal shot with Quiver (arrow_slots_total=2, 1 arrow impaled in enemy 1, shoot-kill enemy 0 -> avail must stay 1, NOT 2!)
    CombatState s_ac{};
    setup_fool_combat(s_ac, {mk_card(CardId::FOOLISH_SHOT)}, {}, 2, 100, 0, 5, 2);
    s_ac.enemies[0].hp = 10;
    s_ac.enemies[1].impaled_arrows = 1;
    s_ac.enemies[1].impaled_hit_ctr = 3;
    s_ac.player.arrow_slots_avail = 1;
    CHECK(step_action(s_ac, 1 + 0 * 6 + 0), "Shoot-kill enemy 0 while enemy 1 has 1 impaled arrow");
    CHECK(!s_ac.enemies[0].alive && s_ac.player.arrow_slots_avail == 1 && s_ac.enemies[1].impaled_arrows == 1,
          "Arrow conservation exact on fatal shot (no double-increment in on_enemy_impaled_by_arrow)");

    // 5b. KiChant discarding Sly card from draw pile must NOT auto-play Sly!
    CombatState s_kcs{};
    setup_fool_combat(
        s_kcs,
        {mk_card(CardId::KI_CHANT)},
        {mk_card(CardId::DEFEND_FOOL), mk_card(CardId::REFLEX), mk_card(CardId::TACTICIAN)},
        1, 100, 0, 3, 1);
    // Give Tactician/Defend Sly flag via CEF_SLY_COMBAT
    s_kcs.player.draw.cards[1].enchant_flags |= CEF_SLY_COMBAT;
    CHECK(step_action(s_kcs, 1 + 0 * 6), "Play KiChant with Sly card in top-3 draw");
    CHECK(step_combat_env_action(s_kcs, ACT_EXT_CHOICE_START + 0), "Pick DefendFool, discard Sly Reflex from draw");
    CHECK(s_kcs.player.sly_triggered_turn == 0, "KiChant draw-pile discard must NOT trigger Sly");

    // 5c. GhostSeed grants Ethereal to StrikeFool & DefendFool
    RunState r_gs{};
    run_reset(r_gs, 7171ULL, 10, 0.0f, CHAR_FOOL);
    r_gs.combat_relic_hi |= RF2_GHOST_SEED;
    start_run_combat(r_gs, 0, 0);
    bool all_fool_basics_eth = true;
    auto chk_gs = [&](const auto& pile) {
        for (int i = 0; i < pile.count; ++i) {
            if ((pile.cards[i].id == CardId::STRIKE_FOOL || pile.cards[i].id == CardId::DEFEND_FOOL) &&
                !(pile.cards[i].flags & CF_ETHEREAL)) {
                all_fool_basics_eth = false;
            }
        }
    };
    chk_gs(r_gs.combat.player.hand); chk_gs(r_gs.combat.player.draw); chk_gs(r_gs.combat.player.discard);
    CHECK(all_fool_basics_eth, "GhostSeed makes StrikeFool & DefendFool Ethereal");

    // 6. Lethal Solver finds Fool lethal using Joy + HeavyShot AND preserves 0-cost ShowOff before lethal!
    RunState r_leth{};
    run_reset(r_leth, 9090ULL, 10, 0.0f, CHAR_FOOL);
    r_leth.phase = PHASE_COMBAT;
    setup_fool_combat(
        r_leth.combat,
        {mk_card(CardId::DEFEND_FOOL), mk_card(CardId::JOY), mk_card(CardId::HEAVY_SHOT)},
        {},
        1, 28, 0, 1, 1); // Only 1 energy -> must play Joy (+1E) then HeavyShot (cost 2)!
    r_leth.combat.player.powers.add(PowerId::AIM_POWER, 5);
    int32_t leth_act = search::solve_deterministic_lethal_1turn(r_leth);
    CHECK(leth_act == 1 + 1 * 6 + 0, "Lethal solver finds Joy -> HeavyShot 1-turn lethal");

    RunState r_so_leth{};
    run_reset(r_so_leth, 9091ULL, 10, 0.0f, CHAR_FOOL);
    r_so_leth.phase = PHASE_COMBAT;
    setup_fool_combat(
        r_so_leth.combat,
        {mk_card(CardId::FOOLISH_SHOT), mk_card(CardId::SHOW_OFF)},
        {},
        1, 15, 0, 3, 1); // FoolishShot alone kills, but playing ShowOff first earns permanent +3 Aim!
    int32_t so_leth_act = search::solve_deterministic_lethal_1turn(r_so_leth);
    CHECK(so_leth_act == 1 + 1 * 6 + 0, "Lethal solver preserves 0-cost ShowOff before Shot kill");

    return true;
}

static bool test_9_round2_audit_regressions() {
    // 1. WaterfallGiant EF_ABOUT_TO_BLOW arrow semantics (WaterfallGiant.cs:131 + ArrowCmd.cs:116):
    //    - Existing impaled arrow dislodges on transition to ABOUT_TO_BLOW
    //    - Killing Shoot arrow AND subsequent Shoot arrows while ABOUT_TO_BLOW impale onto WaterfallGiant (CurrentHp=999999999, IsDead=false)!
    CombatState s_wf{};
    setup_fool_combat(s_wf, {mk_card(CardId::FOOLISH_SHOT), mk_card(CardId::FOOLISH_SHOT)}, {}, 1, 10, 0, 5, 3);
    s_wf.enemies[0].powers.set(PowerId::STEAM_ERUPTION_POWER, 20);
    s_wf.enemies[0].impaled_arrows = 1;
    s_wf.enemies[0].impaled_hit_ctr = 3;
    s_wf.player.arrow_slots_avail = 2; // 3 total - 1 already impaled
    CHECK(step_action(s_wf, 1 + 0 * 6 + 0), "Shoot triggers WaterfallGiant ABOUT_TO_BLOW");
    CHECK((s_wf.enemies[0].flags & EF_ABOUT_TO_BLOW) != 0, "WaterfallGiant entered EF_ABOUT_TO_BLOW");
    // Old arrow dislodged (+1), transition shot impaled (-1) => avail=2, impaled=1!
    CHECK(s_wf.enemies[0].impaled_arrows == 1 && s_wf.player.arrow_slots_avail == 2,
          "Transition shot dislodges old arrow and impales new arrow onto ABOUT_TO_BLOW WaterfallGiant");
    CHECK(step_action(s_wf, 1 + 0 * 6 + 0), "Subsequent Shoot onto ABOUT_TO_BLOW WaterfallGiant");
    CHECK(s_wf.enemies[0].impaled_arrows == 2 && s_wf.player.arrow_slots_avail == 1,
          "Subsequent Shoot impales onto ABOUT_TO_BLOW WaterfallGiant (no free instant dislodge)");

    // 2. LoopSigV3 cross-buff spoofing & Orb queue degradation rejection!
    RunState r_lp{};
    run_reset(r_lp, 9191ULL, 10, 0.0f, CHAR_FOOL);
    r_lp.phase = PHASE_COMBAT;
    setup_fool_combat(r_lp.combat, {mk_card(CardId::STRIKE_FOOL)}, {}, 1, 100, 0, 3, 1);
    r_lp.combat.player.powers.set(PowerId::FREE_ATTACK_POWER, 1);
    search::LoopSigV3 lp1 = search::make_loop_sig(r_lp);
    r_lp.combat.player.cards_played_turn++;
    r_lp.combat.enemies[0].hp -= 6;
    r_lp.combat.player.powers.set(PowerId::FREE_ATTACK_POWER, 0);
    r_lp.combat.player.powers.set(PowerId::KI_VERSE_POWER, 2);
    search::LoopSigV3 lp2 = search::make_loop_sig(r_lp);
    CHECK(!search::is_verified_productive_loop(lp1, lp2, r_lp.combat),
          "LoopSigV3 rejects FREE_ATTACK consumption masked by KI_VERSE gain");

    r_lp.combat.player.powers.set(PowerId::KI_VERSE_POWER, 0);
    r_lp.combat.player.powers.set(PowerId::VIGOR_POWER, 5);
    lp1 = search::make_loop_sig(r_lp);
    r_lp.combat.player.cards_played_turn++;
    r_lp.combat.enemies[0].hp -= 6;
    r_lp.combat.player.powers.set(PowerId::VIGOR_POWER, 0);
    r_lp.combat.player.powers.set(PowerId::QUIETUS_POWER, 5);
    lp2 = search::make_loop_sig(r_lp);
    CHECK(!search::is_verified_productive_loop(lp1, lp2, r_lp.combat),
          "LoopSigV3 rejects VIGOR consumption masked by QUIETUS gain");

    r_lp.combat.player.powers.set(PowerId::QUIETUS_POWER, 0);
    r_lp.combat.player.orb_slot_count = 3;
    r_lp.combat.player.orb_count = 1;
    r_lp.combat.player.orbs[0] = OrbSlot{ORB_GLASS, 4};
    lp1 = search::make_loop_sig(r_lp);
    r_lp.combat.player.cards_played_turn++;
    r_lp.combat.enemies[0].hp -= 6;
    r_lp.combat.player.orbs[0] = OrbSlot{ORB_GLASS, 3};
    lp2 = search::make_loop_sig(r_lp);
    CHECK(!search::is_verified_productive_loop(lp1, lp2, r_lp.combat),
          "LoopSigV3 rejects GlassOrb charge degradation");

    // 3. MourningBlow + should_exhaust transforms into Sadness in Exhaust pile!
    CombatState s_mb{};
    CardInstance mb = mk_card(CardId::MOURNING_BLOW);
    mb.flags |= CF_EXHAUST;
    setup_fool_combat(s_mb, {mb}, {}, 1, 100, 0, 3, 1);
    CHECK(step_action(s_mb, 1 + 0 * 6 + 0), "Play exhausting MourningBlow");
    CHECK(s_mb.player.exhaust.count == 1 && s_mb.player.exhaust.cards[0].id == CardId::SADNESS,
          "Exhausting MourningBlow transforms into Sadness before entering Exhaust pile");

    // 4. FocusPower scales GlassOrb, LightningOrb, FrostOrb, DarkOrb (and ignores PlasmaOrb)
    CombatState s_orb{};
    setup_fool_combat(s_orb, {}, {}, 1, 100, 0, 3, 1);
    s_orb.player.orb_slot_count = 4;
    s_orb.player.powers.set(PowerId::FOCUS_POWER, 2);
    channel_orb(s_orb, ORB_GLASS);     // charge=4 -> passive=6, evoke=12
    channel_orb(s_orb, ORB_FROST);     // passive=4, evoke=7
    channel_orb(s_orb, ORB_DARK);      // init=6, passive=+8 -> 14
    trigger_orbs_turn_end(s_orb);
    CHECK(100 - s_orb.enemies[0].hp == 6, "GlassOrb passive scales with +2 Focus (4+2=6)");
    CHECK(s_orb.player.orbs[0].charge == 3, "GlassOrb raw charge decrements 4 -> 3");
    CHECK(s_orb.player.block == 4, "FrostOrb passive scales with +2 Focus (2+2=4)");
    CHECK(s_orb.player.orbs[2].charge == 14, "DarkOrb passive scales with +2 Focus (6+8=14)");
    evoke_oldest_orb(s_orb); // GlassOrb charge=3 + Focus=2 -> PassiveVal=5 -> EvokeVal=10
    CHECK(100 - s_orb.enemies[0].hp == 16, "GlassOrb evoke scales with +2 Focus ((3+2)*2=10)");

    // 5. PHASE_DECK_SELECT keeps distinct SHOW_OFF misc groups & encodes them + Fool obs fields
    RunState r_ds{};
    run_reset(r_ds, 9292ULL, 10, 0.0f, CHAR_FOOL);
    MasterCard so1{}; so1.id = CardId::SHOW_OFF; so1.misc = 2;
    MasterCard so2{}; so2.id = CardId::SHOW_OFF; so2.misc = 8;
    r_ds.deck[r_ds.deck_count++] = so1;
    r_ds.deck[r_ds.deck_count++] = so2;
    enter_deck_select(r_ds, DSEL_REMOVE, 1, PHASE_MAP);
    int so_groups = 0;
    for (int g = 0; g < r_ds.num_deck_groups; ++g) {
        if (r_ds.deck_groups[g].id == CardId::SHOW_OFF) so_groups++;
    }
    CHECK(so_groups == 2, "PHASE_DECK_SELECT separates SHOW_OFF cards with distinct misc");

    // Fool combat obs: p_encore + FTF_LULLABY_PROCCD + FTF_YAH_PROCCD + ennui_sadness_amt + CHOICE_FLORESCENCE pending_str
    RunState r_fo{};
    run_reset(r_fo, 9393ULL, 10, 0.0f, CHAR_FOOL);
    r_fo.phase = PHASE_COMBAT;
    setup_fool_combat(r_fo.combat, {mk_card(CardId::FLORESCENCE, true), mk_card(CardId::DEFEND_FOOL), mk_card(CardId::STRIKE_FOOL)}, {}, 1, 100, 0, 5, 1);
    r_fo.combat.player.powers.set(PowerId::ENCORE_POWER, 6);
    r_fo.combat.player.encore_played_since = 2;
    r_fo.combat.player.powers.set(PowerId::LULLABY_POWER, 16);
    r_fo.combat.player.powers.set(PowerId::YAH_POWER, 1);
    r_fo.combat.player.lullaby_paid_mask |= 1u;
    r_fo.combat.player.ennui_sadness_amt = 2;
    CHECK(step_action(r_fo.combat, 1 + 0 * 6), "Play Florescence+ for obs check");
    float g_fo[OBS_GLOBAL_F] = {};
    float rb_fo[OBS_RELIC_BITS] = {};
    int32_t at_fo[OBS_MAX_ACTIVE] = {}, ae_fo[OBS_MAX_ACTIVE] = {};
    float af_fo[OBS_MAX_ACTIVE * OBS_TOKEN_F] = {};
    int16_t ppid_fo[OBS_MAX_POWERS] = {}, ppamt_fo[OBS_MAX_POWERS] = {};
    uint8_t ept_fo[OBS_MAX_ENEMIES] = {};
    int16_t epid_fo[OBS_MAX_ENEMIES * OBS_MAX_POWERS] = {}, epamt_fo[OBS_MAX_ENEMIES * OBS_MAX_POWERS] = {};
    int32_t reid_fo[OBS_MAX_RELIC_BAG] = {}, deid_fo[OBS_MAX_DECK_BAG] = {};
    uint8_t dcnt_fo[OBS_MAX_DECK_BAG * 3] = {}, dmeta_fo[OBS_MAX_DECK_BAG * 2] = {};
    uint8_t cm_fo[OBS_MAX_CANDS] = {};
    int16_t cs_fo[OBS_MAX_CANDS] = {}, cd_fo[OBS_MAX_CANDS] = {}, csem_fo[OBS_MAX_CANDS] = {};
    float cf_fo[OBS_MAX_CANDS * OBS_CAND_F] = {};
    int32_t cea_fo[OBS_MAX_CANDS] = {};
    uint8_t is_macro_fo = 0;
    encode_obs(r_fo, g_fo, rb_fo, at_fo, ae_fo, af_fo, deid_fo, dcnt_fo, dmeta_fo,
               reid_fo, ppid_fo, ppamt_fo, ept_fo, epid_fo, epamt_fo,
               cm_fo, cs_fo, cd_fo, csem_fo, cf_fo, cea_fo, &is_macro_fo,
               nullptr, nullptr, nullptr, nullptr);
    CHECK(g_fo[97] > 0.4f && g_fo[116] > 0.35f, "Obs encodes p_encore remaining (g[97]) and ennui_sadness_amt (g[116]) without collision");
    bool saw_neg_lullaby = false, saw_pos_yah = false;
    for (int pi = 0; pi < OBS_MAX_POWERS; ++pi) {
        if (ppid_fo[pi] == static_cast<int16_t>(PowerId::LULLABY_POWER) && ppamt_fo[pi] == -16) saw_neg_lullaby = true;
        if (ppid_fo[pi] == static_cast<int16_t>(PowerId::YAH_POWER) && ppamt_fo[pi] == 1) saw_pos_yah = true;
    }
    CHECK(saw_neg_lullaby && saw_pos_yah, "Obs encodes Lullaby current-epoch paid (-amt) and uncapped YahPower (+amt)");
    CHECK(cm_fo[0] && cf_fo[0 * OBS_CAND_F + 4] > 0.5f, "CHOICE_FLORESCENCE encodes upgraded pending_str in cf[4]");

    // 6. clone_determinized canonical pre-sort invariance across permuted draw piles!
    CombatState s_d1{}, s_d2{}, out_d1{}, out_d2{};
    setup_fool_combat(s_d1, {}, {mk_card(CardId::THE_SHOT), mk_card(CardId::WAH_HAMMER), mk_card(CardId::CHO_FIRM)}, 1, 100, 0, 3, 1);
    setup_fool_combat(s_d2, {}, {mk_card(CardId::CHO_FIRM), mk_card(CardId::THE_SHOT), mk_card(CardId::WAH_HAMMER)}, 1, 100, 0, 3, 1);
    // Keep same sort_keys per card ID so the multisets are identical
    for (int i = 0; i < 3; ++i) {
        s_d1.player.draw.cards[i].sort_key = static_cast<uint16_t>(s_d1.player.draw.cards[i].id);
        s_d2.player.draw.cards[i].sort_key = static_cast<uint16_t>(s_d2.player.draw.cards[i].id);
    }
    clone_determinized(s_d1, out_d1, 123456ULL);
    clone_determinized(s_d2, out_d2, 123456ULL);
    CHECK(std::memcmp(out_d1.player.draw.cards, out_d2.player.draw.cards, MAX_PILE * sizeof(CardInstance)) == 0,
          "clone_determinized is bit-identical across initial draw-pile permutations");

    return true;
}

static bool test_10_v0115_updates() {
    // 1. SteadyCadence rework: 0-cost Skill, draws MelodyCount, LoseAll Melodies, Exhaust (upg removes Exhaust),
    //    AND all 7 Melody listeners re-trigger in the new epoch on the same turn!
    {
        CombatState s{};
        setup_fool_combat(
            s,
            {mk_card(CardId::WAH_CHO_KI), mk_card(CardId::STEADY_CADENCE), mk_card(CardId::WAH_CHO_KI)},
            {mk_card(CardId::STRIKE_FOOL), mk_card(CardId::STRIKE_FOOL), mk_card(CardId::STRIKE_FOOL)},
            2, 200, 0, 10, 1);
        s.player.powers.set(PowerId::SONG_PATH_POWER, 4);
        s.player.powers.set(PowerId::VIOLENT_CHORD_POWER, 7);
        s.player.powers.set(PowerId::TUNE_POWER, 8);
        s.player.powers.set(PowerId::LULLABY_POWER, 16);
        s.player.fool_relic_mask |= FRF_CONDUCTORS_BATON;
        CHECK(step_action(s, 1 + 0 * 6 + 0), "Play 1st WahChoKi (epoch 0)");
        // Epoch 0: SongPath(+4) + WahChoKi(+8) + Lullaby(+16) = 28 blk; Tune(+8 Aim); ViolentChord(7 to ONE random enemy, NOT AoE!)
        CHECK(s.player.block == 28, "Epoch 0 block = WahChoKi(8) + SongPath(4) + Lullaby(16) = 28");
        CHECK(s.player.powers.get(PowerId::AIM_POWER) == 8, "TunePower grants +8 Aim on 1st Ki");
        CHECK(s.player.powers.get(PowerId::CONDUCTORS_BATON_POWER) == 1, "ConductorsBaton procs in epoch 0");
        int32_t vc_tot_dmg = (200 - s.enemies[0].hp) + (200 - s.enemies[1].hp) - 8; // minus WahChoKi 8 dmg
        CHECK(vc_tot_dmg == 7, "ViolentChord deals 7 to ONE random enemy (not 14 AoE!)");

        // Play SteadyCadence (0-cost Skill, now at hand idx 0): draws 3 (melodies=3), LoseAll, Exhausts!
        CHECK(step_action(s, 1 + 0 * 6), "Play SteadyCadence");
        CHECK(melodies_this_turn(s.player) == 0 && s.player.melody_reset_epoch == 1,
              "SteadyCadence clears held Melodies and advances epoch 0 -> 1");
        CHECK(s.player.exhaust.count == 1 && s.player.exhaust.cards[0].id == CardId::STEADY_CADENCE,
              "Unupgraded SteadyCadence exhausts");
        // Clear single-stack ConductorsBatonPower before epoch 1 to verify epoch 1 re-applies it!
        s.player.powers.set(PowerId::CONDUCTORS_BATON_POWER, 0);
        // Play 2nd WahChoKi (epoch 1) -> ALL listeners re-trigger!
        int wc_idx = -1;
        for (int i = 0; i < s.player.hand.count; ++i)
            if (s.player.hand.cards[i].id == CardId::WAH_CHO_KI) { wc_idx = i; break; }
        CHECK(wc_idx >= 0 && step_action(s, 1 + wc_idx * 6 + 0), "Play 2nd WahChoKi (epoch 1)");
        CHECK(s.player.block == 28 + 28, "Epoch 1 re-triggers SongPath + Lullaby (+28 blk)");
        CHECK(s.player.powers.get(PowerId::AIM_POWER) == 16, "Epoch 1 re-triggers TunePower (+8 Aim -> 16)");
        CHECK(s.player.powers.get(PowerId::CONDUCTORS_BATON_POWER) == 1 && s.player.baton_paid_mask == 3u,
              "Epoch 1 re-triggers ConductorsBaton (paid_mask=0b11, single-stack power re-applied)");

        // SteadyCadence+ does NOT exhaust!
        CombatState s2{};
        setup_fool_combat(s2, {mk_card(CardId::STEADY_CADENCE, true)}, {}, 1, 50, 0, 3, 1);
        CHECK(step_action(s2, 1 + 0 * 6), "Play SteadyCadence+");
        CHECK(s2.player.exhaust.count == 0 && s2.player.discard.count == 1, "SteadyCadence+ does not exhaust");
    }

    // 2. HarmonicShield v0.115.0: 5(7) base block, separate GainBlock per held Melody (Stretch applies to EACH!) + Obs match
    {
        RunState r{};
        run_reset(r, 11501ULL, 10, 0.0f, CHAR_FOOL);
        r.phase = PHASE_COMBAT;
        setup_fool_combat(r.combat, {mk_card(CardId::WAH_CHO_KI), mk_card(CardId::HARMONIC_SHIELD)}, {}, 1, 100, 0, 5, 1);
        CHECK(step_action(r.combat, 1 + 0 * 6 + 0), "Play WahChoKi -> 3 melodies");
        r.combat.player.block = 0;
        r.combat.player.powers.set(PowerId::STRETCH_POWER, 4);
        // Check obs 1-ply block prediction: (5 + 4) * (1 + 3) = 36!
        float g[OBS_GLOBAL_F] = {}, rb[OBS_RELIC_BITS] = {}, af[OBS_MAX_ACTIVE * OBS_TOKEN_F] = {}, cf[OBS_MAX_CANDS * OBS_CAND_F] = {};
        int32_t at[OBS_MAX_ACTIVE] = {}, ae[OBS_MAX_ACTIVE] = {}, reid[OBS_MAX_RELIC_BAG] = {}, deid[OBS_MAX_DECK_BAG] = {}, cea[OBS_MAX_CANDS] = {};
        int16_t ppid[OBS_MAX_POWERS] = {}, ppamt[OBS_MAX_POWERS] = {}, epid[OBS_MAX_ENEMIES * OBS_MAX_POWERS] = {}, epamt[OBS_MAX_ENEMIES * OBS_MAX_POWERS] = {};
        int16_t cs[OBS_MAX_CANDS] = {}, cd[OBS_MAX_CANDS] = {}, csem[OBS_MAX_CANDS] = {};
        uint8_t dcnt[OBS_MAX_DECK_BAG * 3] = {}, dmeta[OBS_MAX_DECK_BAG * 2] = {}, ept[OBS_MAX_ENEMIES] = {}, cm[OBS_MAX_CANDS] = {}, is_m = 0;
        encode_obs(r, g, rb, at, ae, af, deid, dcnt, dmeta, reid, ppid, ppamt, ept, epid, epamt, cm, cs, cd, csem, cf, cea, &is_m, nullptr, nullptr, nullptr, nullptr);
        bool obs_ok = false;
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (cm[c] && cea[c] == 1) {
                obs_ok = std::fabs(cf[c * OBS_CAND_F + 11] - (36.0f / 30.0f)) < 1e-4f;
            }
        }
        CHECK(obs_ok, "Obs predicts HarmonicShield + Stretch(4) + 3 melodies = 36 Block");
        CHECK(step_action(r.combat, 1 + 0 * 6), "Play HarmonicShield");
        CHECK(r.combat.player.block == 36, "HarmonicShield gains (5+4)*4 = 36 Block with Stretch(4)!");
    }

    // 3. ShowOffPower v0.115.0: persists across turns, 0-arrow Shot doesn't consume, non-Shot kill doesn't trigger,
    //    Shot non-kill consumes, Shot kill on Minion DOES trigger (+3/+4), Illusion does NOT trigger!
    {
        CombatState s{};
        setup_fool_combat(s, {mk_card(CardId::SHOW_OFF, true), mk_card(CardId::STRIKE_FOOL)},
                          {mk_card(CardId::FOOLISH_SHOT), mk_card(CardId::DEFEND_FOOL), mk_card(CardId::DEFEND_FOOL), mk_card(CardId::DEFEND_FOOL), mk_card(CardId::DEFEND_FOOL)},
                          3, 200, 0, 5, 1);
        s.enemies[0].hp = 6; // killed by StrikeFool (non-Shot)
        s.enemies[1].hp = 15;
        s.enemies[1].powers.set(PowerId::MINION_POWER, 1);
        // Enemy 2 stays alive (200 HP leader) so killing Enemy 0 does not cascade-kill Minion 1 or end combat!
        CHECK(step_action(s, 1 + 0 * 6), "Play ShowOff+ (+4 inc)");
        CHECK(step_action(s, 1 + 0 * 6 + 0), "Kill enemy 0 with StrikeFool (non-Shot)");
        CHECK(s.player.showoff_count == 1 && s.player.exhaust.cards[0].misc == 0,
              "Non-Shot kill does NOT trigger or consume ShowOffPower");
        CHECK(step_action(s, 0), "End Turn -> ShowOffPower persists to Turn 2!");
        CHECK(s.player.showoff_count == 1 && s.player.powers.get(PowerId::SHOW_OFF_POWER) == 4,
              "ShowOffPower persists across turns");
        // Kill Minion enemy 1 with FoolishShot -> triggers ShowOff+ (+4)!
        int fs_idx = -1;
        for (int i = 0; i < s.player.hand.count; ++i)
            if (s.player.hand.cards[i].id == CardId::FOOLISH_SHOT) { fs_idx = i; break; }
        CHECK(fs_idx >= 0 && step_action(s, 1 + fs_idx * 6 + 1), "Kill Minion with FoolishShot");
        CHECK(s.player.exhaust.cards[0].misc == 4, "Shot kill on Minion triggers ShowOff+ (+4 Aim)");

        // Non-kill Shot consumes ShowOffPower without bumping misc
        CombatState s_nk{};
        setup_fool_combat(s_nk, {mk_card(CardId::SHOW_OFF), mk_card(CardId::FOOLISH_SHOT)}, {}, 1, 100, 0, 5, 1);
        CHECK(step_action(s_nk, 1 + 0 * 6), "Play ShowOff");
        CHECK(step_action(s_nk, 1 + 0 * 6 + 0), "Play FoolishShot (non-kill)");
        CHECK(s_nk.player.showoff_count == 0 && s_nk.player.powers.get(PowerId::SHOW_OFF_POWER) == 0 &&
              s_nk.player.exhaust.cards[0].misc == 0,
              "Non-kill Shot consumes ShowOffPower without increasing Aim");

        // 0-arrow Shot play does NOT consume ShowOffPower!
        CombatState s_0a{};
        setup_fool_combat(s_0a, {mk_card(CardId::SHOW_OFF), mk_card(CardId::FOOLISH_SHOT)}, {}, 1, 100, 0, 5, 1);
        s_0a.player.arrow_slots_avail = 0;
        CHECK(step_action(s_0a, 1 + 0 * 6), "Play ShowOff");
        CHECK(step_action(s_0a, 1 + 0 * 6 + 0), "Play FoolishShot with 0 arrows");
        CHECK(s_0a.player.showoff_count == 1 && s_0a.player.powers.get(PowerId::SHOW_OFF_POWER) == 3,
              "0-arrow Shot does NOT consume ShowOffPower");
    }

    // 4. DislikeYouPower & KiVersePower persist across turns; DislikeYou consumed after Shot (before RainShot splash!)
    {
        CombatState s{};
        setup_fool_combat(s, {mk_card(CardId::DISLIKE_YOU), mk_card(CardId::KI_VERSE)},
                          {mk_card(CardId::RAIN_SHOT), mk_card(CardId::DEFEND_FOOL), mk_card(CardId::DEFEND_FOOL), mk_card(CardId::DEFEND_FOOL), mk_card(CardId::DEFEND_FOOL)},
                          2, 100, 0, 5, 1);
        CHECK(step_action(s, 1 + 0 * 6 + 0), "Play DislikeYou on enemy 0");
        CHECK(step_action(s, 1 + 0 * 6), "Play KiVerse");
        CHECK(step_action(s, 0), "End Turn");
        CHECK(s.enemies[0].powers.get(PowerId::DISLIKE_YOU_POWER) == 50, "DislikeYouPower persists across turns");
        CHECK(s.player.powers.get(PowerId::KI_VERSE_POWER) == 1, "KiVersePower persists across turns");
        int rs_idx = -1;
        for (int i = 0; i < s.player.hand.count; ++i)
            if (s.player.hand.cards[i].id == CardId::RAIN_SHOT) { rs_idx = i; break; }
        CHECK(rs_idx >= 0 && step_action(s, 1 + rs_idx * 6 + 0), "Play RainShot on enemy 0");
        CHECK(s.enemies[0].powers.get(PowerId::DISLIKE_YOU_POWER) == 0, "DislikeYouPower removed after RainShot primary hit");
    }

    // 5. YahPower uncapped Energy on multiple dislodges + Yah+ costs 0; Optimism non-exhaust & 2x draw+; LockedIn 0-cost Exhaust
    {
        CombatState s{};
        setup_fool_combat(s, {mk_card(CardId::YAH, true), mk_card(CardId::RECALL)}, {}, 1, 100, 0, 0, 3);
        s.enemies[0].impaled_arrows = 2;
        s.enemies[0].impaled_hit_ctr = 3;
        s.player.arrow_slots_avail = 1;
        CHECK(get_card_cost_in_combat(s, s.player.hand.cards[0]) == 0, "Yah+ costs 0 in v0.115.0");
        CHECK(step_action(s, 1 + 0 * 6), "Play Yah+ for 0E");
        CHECK(step_action(s, 1 + 0 * 6 + 0), "Play Recall dislodging 2 arrows");
        CHECK(s.player.energy == 2, "YahPower grants +1E per arrow dislodged with NO per-turn cap (2 arrows -> 2E)");

        CombatState s_opt{};
        setup_fool_combat(s_opt, {mk_card(CardId::OPTIMISM, true), mk_card(CardId::SADNESS), mk_card(CardId::SADNESS)},
                          {mk_card(CardId::STRIKE_FOOL), mk_card(CardId::STRIKE_FOOL), mk_card(CardId::STRIKE_FOOL), mk_card(CardId::STRIKE_FOOL)},
                          1, 100, 0, 3, 1);
        CHECK(step_action(s_opt, 1 + 0 * 6), "Play Optimism+ with 2 Sadness");
        CHECK(s_opt.player.hand.count == 4 && s_opt.player.discard.count == 1 && s_opt.player.discard.cards[0].id == CardId::OPTIMISM,
              "Optimism+ draws 2x2=4 cards and does NOT exhaust");

        CardMeta li_m = get_card_meta(CardId::LOCKED_IN);
        CHECK(li_m.cost == 0 && (li_m.meta_flags & CMF_EXHAUST) && (li_m.meta_flags & CMF_UPG_NO_EXHAUST),
              "LockedIn is 0-cost Exhaust and upgrade removes Exhaust");
        CHECK(get_card_meta(CardId::SIMPLETON).cost == 1 && get_card_meta(CardId::VIOLENT_CHORD).cost == 0 &&
              get_card_meta(CardId::CHO_CHORUS).cost == 2 && get_card_meta(CardId::TUNE).cost == 2 &&
              get_card_meta(CardId::CODA).base_dmg == 45 && get_card_meta(CardId::NAIL).base_dmg == 25,
              "v0.115.0 Fool cost/numeric metadata updated");
    }

    // 6. Cross-turn ShowOffPower in LethalSolver: when ShowOff is already exhausted (Turn 2+) with showoff_count>0,
    //    LethalSolver prefers Shot lethal (slot 1: FoolishShot) over non-Shot lethal (slot 0: StrikeFool) to earn +3 Aim!
    {
        RunState r_ct{};
        run_reset(r_ct, 11506ULL, 10, 0.0f, CHAR_FOOL);
        r_ct.phase = PHASE_COMBAT;
        setup_fool_combat(r_ct.combat, {mk_card(CardId::STRIKE_FOOL), mk_card(CardId::FOOLISH_SHOT)}, {}, 1, 6, 0, 3, 1);
        CardInstance ex_so = mk_card(CardId::SHOW_OFF);
        ex_so.sort_key = 777;
        r_ct.combat.player.exhaust.push_back(ex_so);
        r_ct.combat.player.showoff_slots[0] = ShowOffSlot{777, 0xFF, 3};
        r_ct.combat.player.showoff_count = 1;
        r_ct.combat.player.powers.set(PowerId::SHOW_OFF_POWER, 3);
        int32_t act = search::solve_deterministic_lethal_1turn(r_ct);
        CHECK(act == 1 + 1 * 6 + 0, "LethalSolver prefers FoolishShot over StrikeFool when cross-turn ShowOffPower is active");
    }

    return true;
}

int main() {
    run_test("1. Fool starter kit, Ancients (Orobas/ArchaicTooth/DustyTome) & pool isolation", test_1_starter_ancients_and_pools);
    run_test("2. Arrow lifecycle, 3-hit Impaled FIFO dislodge, Quiver, ExplosiveArrows, EpicRetrieval, Recall", test_2_arrows_impaled_dislodge_and_quiver);
    run_test("3. Aim, HeavyShot 3x/4x, WahHammer 2x, Nail impaled-only, RainShot splash", test_3_aim_heavyshot_wahhammer_nail_rainshot);
    run_test("4. Wah/Cho/Ki melodies, ChoLimbs/Coda costs, ConductorsBaton, KiVerse replay, Lullaby, Encore", test_4_melody_wah_cho_ki_and_kiverse_encore);
    run_test("5. Stretch snapshot, ChoFirm 2x block, MourningBlow, Sadness/Fertilizer/Anguish, Joy", test_5_stretch_bounce_sadness_joy_mourning);
    run_test("6. Florescence, KiChant & LockedIn determinization, ShowOff cross-combat persistence", test_6_modal_choices_determinize_and_showoff);
    run_test("7. Death DoomPower EOT kill, Judgement execute, TheMagician Orbs, TheHermit, TheTower", test_7_mythic_form_tarots_doom_and_orbs);
    run_test("8. WhittlingKnife, 3 Fool potions, Obs 1-ply preview, TT hash, LoopSigV3 & Lethal solver", test_8_relics_potions_obs_search_and_lethal);
    run_test("9. Round-2 audit regressions (WaterfallGiant, LoopSigV3, MourningBlow, Orbs Focus, Obs, Determinize)", test_9_round2_audit_regressions);
    run_test("10. STS2 v0.115.0 updates (Melody LoseAll epochs, 5 Power reworks, 23 Fool cards)", test_10_v0115_updates);

    std::printf("\n=== Fool Test Suite: %d passed, %d failed ===\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
