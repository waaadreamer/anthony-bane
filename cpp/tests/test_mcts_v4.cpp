#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>
#include "sts2/obs/obs_encoder.hpp"
#include "sts2/env/vec_env.hpp"
#include "sts2/search/mcts_tree.hpp"
#include "sts2/search/mcts_v4_opt.hpp"

using namespace sts2;
using namespace sts2::search;

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg)                                                       \
    do {                                                                       \
        if (cond) {                                                            \
            g_pass++;                                                          \
            std::printf("[PASS] %s\n", msg);                                   \
        } else {                                                               \
            g_fail++;                                                          \
            std::printf("[FAIL] %s (line %d)\n", msg, __LINE__);               \
        }                                                                      \
    } while (0)

static RunState make_base_combat(uint8_t ch = CHAR_IRONCLAD, int enemy_dmg = 10) {
    RunState r{};
    run_reset(r, 12345ULL, 10, 0.0f, ch, true);
    r.phase = PHASE_COMBAT;
    r.done = 0;
    r.won = 0;
    r.act = 1;
    r.floor = 5;
    r.hp = 60;
    r.max_hp = 80;
    r.current_room_type = MPT_MONSTER;
    CombatState& s = r.combat;
    s = CombatState{};
    s.use_extracted_enc = 1;
    s.round_num = 2;
    s.act_num = 1;
    s.floor_num = 5;
    s.ascension = 10;
    s.next_sort_key = 10;
    s.player.turn_num = 2;
    s.player.character = ch;
    s.player.hp = 60;
    s.player.max_hp = 80;
    s.player.energy = 3;
    s.player.max_energy = 3;
    s.player.block = 0;
    s.player.is_player_turn = 1;
    s.choice.mode = CHOICE_NONE;
    s.num_enemies = 1;
    EnemyState& e = s.enemies[0];
    e.alive = 1;
    e.id = MonsterId::GREMLIN_MERC;
    e.hp = 100;
    e.max_hp = 100;
    if (enemy_dmg > 0) {
        const auto* em = get_exact_monster_def(e.id, 10);
        int atk_ms = 0, base_d = 0;
        if (em) {
            for (int mi = 0; mi < em->num_moves; ++mi) {
                if (em->moves[mi].dmg > 0 && em->moves[mi].hits == 1) {
                    atk_ms = mi; base_d = em->moves[mi].dmg; break;
                }
            }
        }
        e.move_state = static_cast<uint8_t>(atk_ms);
        e.intent_type = INTENT_ATTACK;
        e.intent_dmg = static_cast<int16_t>(enemy_dmg);
        e.intent_hits = 1;
        if (base_d > 0 && enemy_dmg != base_d) {
            e.powers.set(PowerId::STRENGTH_POWER, static_cast<int16_t>(enemy_dmg - base_d));
        }
    } else {
        e.intent_type = INTENT_BUFF;
        e.intent_dmg = 0;
        e.intent_hits = 0;
    }
    return r;
}

static void encode_masks(const RunState& r, uint8_t mask64[OBS_MAX_CANDS], int32_t env_acts64[OBS_MAX_CANDS]) {
    float g[OBS_GLOBAL_F], rb[OBS_RELIC_BITS], af[OBS_MAX_ACTIVE * OBS_TOKEN_F], cf[OBS_MAX_CANDS * OBS_CAND_F];
    int32_t at[OBS_MAX_ACTIVE], ae[OBS_MAX_ACTIVE], de[OBS_MAX_DECK_BAG], re[OBS_MAX_RELIC_BAG];
    uint8_t dc[OBS_MAX_DECK_BAG * 3], dm[OBS_MAX_DECK_BAG * 2], ept[OBS_MAX_ENEMIES], im = 0;
    int16_t ppi[OBS_MAX_POWERS], ppa[OBS_MAX_POWERS], epi[OBS_MAX_ENEMIES * OBS_MAX_POWERS], epa[OBS_MAX_ENEMIES * OBS_MAX_POWERS];
    int16_t cs[OBS_MAX_CANDS], cd[OBS_MAX_CANDS], csem[OBS_MAX_CANDS];
    encode_obs(r, g, rb, at, ae, af, de, dc, dm, re, ppi, ppa, ept, epi, epa,
               mask64, cs, cd, csem, cf, env_acts64, &im, nullptr, nullptr, nullptr, nullptr, false);
}

static void add_hand_card(RunState& r, CardId cid, int8_t cost_ovr = -1) {
    CardInstance c{};
    c.id = cid;
    c.cost_override = cost_ovr;
    r.combat.player.hand.cards[r.combat.player.hand.count++] = c;
}

static void add_draw_card(RunState& r, CardId cid) {
    CardInstance c{};
    c.id = cid;
    r.combat.player.draw.cards[r.combat.player.draw.count++] = c;
}

static void test_orichalcum_1defend_pruned() {
    RunState r = make_base_combat(CHAR_IRONCLAD);
    r.combat.player.relic_mask |= RF_ORICHALCUM;
    r.combat.player.energy = 1;
    add_hand_card(r, CardId::DEFEND_IRONCLAD);
    uint8_t mk[OBS_MAX_CANDS];
    int32_t ea[OBS_MAX_CANDS];
    encode_masks(r, mk, ea);

    RootParetoMaskV4 pm{};
    compute_root_pareto_mask_v4(r, mk, ea, pm);
    const int c_et = tf_find_cand(mk, ea, 0);
    const int c_def = tf_find_cand(mk, ea, 1);
    CHECK(c_et >= 0 && c_def >= 0 && pm.keep[c_def] == 0 && pm.dom_target[c_def] == c_et && pm.unique_cand == c_et,
          "T1: Orichalcum 1x Defend (5 blk < 6 Ori) pruned -> END_TURN");
}

static void test_orichalcum_2defend_preserved() {
    // Pure-det version
    RunState r = make_base_combat(CHAR_IRONCLAD);
    r.combat.player.relic_mask |= RF_ORICHALCUM;
    r.combat.player.energy = 2;
    add_hand_card(r, CardId::DEFEND_IRONCLAD);
    add_hand_card(r, CardId::DEFEND_IRONCLAD);
    uint8_t mk[OBS_MAX_CANDS];
    int32_t ea[OBS_MAX_CANDS];
    encode_masks(r, mk, ea);

    RootParetoMaskV4 pm{};
    compute_root_pareto_mask_v4(r, mk, ea, pm);
    const int c_def0 = tf_find_cand(mk, ea, 1);
    CHECK(c_def0 >= 0 && pm.keep[c_def0] == 1,
          "T2a: Orichalcum 2x Defend (10 blk > 6 Ori) pure-det preserved");

    // Mixed-turn version (with Pommel Strike draw card!)
    add_hand_card(r, CardId::POMMEL_STRIKE);
    add_draw_card(r, CardId::STRIKE_IRONCLAD);
    add_draw_card(r, CardId::DEFEND_IRONCLAD);
    encode_masks(r, mk, ea);
    compute_root_pareto_mask_v4(r, mk, ea, pm);
    const int c_def0_m = tf_find_cand(mk, ea, 1);
    CHECK(c_def0_m >= 0 && pm.keep[c_def0_m] == 1,
          "T2b: Orichalcum 2x Defend mixed-turn preserved");
}

static void test_regent_particle_wall_pruned() {
    RunState r = make_base_combat(CHAR_REGENT);
    r.combat.player.stars = 4;
    r.combat.player.block = 20; // Already covers 10 incoming dmg!
    r.combat.player.energy = 2;
    add_hand_card(r, CardId::PARTICLE_WALL);
    uint8_t mk[OBS_MAX_CANDS];
    int32_t ea[OBS_MAX_CANDS];
    encode_masks(r, mk, ea);

    RootParetoMaskV4 pm{};
    compute_root_pareto_mask_v4(r, mk, ea, pm);
    const int c_et = tf_find_cand(mk, ea, 0);
    const int c_pw = tf_find_cand(mk, ea, 1);
    CHECK(c_et >= 0 && c_pw >= 0 && pm.keep[c_pw] == 0 && pm.dom_target[c_pw] == c_et && pm.unique_cand == c_et,
          "T3a: Regent Particle Wall when over-blocked (pure-det) pruned -> END_TURN");

    // Also on mixed hand (with a true draw card!)
    add_hand_card(r, CardId::POMMEL_STRIKE);
    add_draw_card(r, CardId::STRIKE_REGENT);
    add_draw_card(r, CardId::DEFEND_REGENT);
    encode_masks(r, mk, ea);
    compute_root_pareto_mask_v4(r, mk, ea, pm);
    const int c_pw_m = tf_find_cand(mk, ea, 1);
    const int c_et_m = tf_find_cand(mk, ea, 0);
    CHECK(c_pw_m >= 0 && c_et_m >= 0 && pm.is_pure_det == 0 && pm.keep[c_pw_m] == 0 && pm.dom_target[c_pw_m] == c_et_m,
          "T3b: Regent Particle Wall when over-blocked (mixed-turn) pruned -> END_TURN");
}

static void test_bash_before_strike_pruned() {
    // Laser-surgical blunder guard: NEVER prunes attacks (preserves Bash & Strike both for MCTS!),
    // AND detects unprimed carry-over relics on lethal blow!
    RunState r = make_base_combat(CHAR_IRONCLAD, 0);
    r.combat.player.energy = 3;
    r.combat.enemies[0].hp = 6;
    r.combat.player.relic_mask |= RF_HAPPY_FLOWER;
    r.combat.player.happy_flower_ctr = 1; // Unprimed!
    add_hand_card(r, CardId::BASH);            // slot 0 -> act 1
    add_hand_card(r, CardId::STRIKE_IRONCLAD); // slot 1 -> act 7
    uint8_t mk[OBS_MAX_CANDS];
    int32_t ea[OBS_MAX_CANDS];
    encode_masks(r, mk, ea);

    RootParetoMaskV4 pm{};
    compute_root_pareto_mask_v4(r, mk, ea, pm);
    const int c_bash = tf_find_cand(mk, ea, 1);
    const int c_strk = tf_find_cand(mk, ea, 7);
    CHECK(c_bash >= 0 && c_strk >= 0 && pm.keep[c_bash] == 1 && pm.keep[c_strk] == 1 &&
          has_unprimed_carryover_relic_v4(r) && action_ends_combat_win_v4(r, 7),
          "T4: Attacks preserved (0 FP) + unprimed HappyFlower detected on lethal blow");
}

static void test_sandpit_frantic_escape_preserved() {
    RunState r = make_base_combat(CHAR_IRONCLAD);
    r.combat.player.energy = 1;
    r.combat.enemies[0].powers.add(PowerId::SANDPIT_POWER, 3);
    add_hand_card(r, CardId::FRANTIC_ESCAPE);
    uint8_t mk[OBS_MAX_CANDS];
    int32_t ea[OBS_MAX_CANDS];
    encode_masks(r, mk, ea);

    RootParetoMaskV4 pm{};
    compute_root_pareto_mask_v4(r, mk, ea, pm);
    const int c_fe = tf_find_cand(mk, ea, 1);
    CHECK(c_fe >= 0 && pm.keep[c_fe] == 1,
          "T5: Frantic Escape vs Sandpit enemy is strictly preserved");
}

static void test_subtree_reuse_and_invalidation() {
    RunState r = make_base_combat(CHAR_IRONCLAD);
    r.combat.player.energy = 3;
    add_hand_card(r, CardId::BASH);            // slot 0 -> act 1
    add_hand_card(r, CardId::STRIKE_IRONCLAD); // slot 1 -> act 7
    add_hand_card(r, CardId::POMMEL_STRIKE);   // slot 2 -> act 13 (draws 1)
    add_draw_card(r, CardId::DEFEND_IRONCLAD);
    add_draw_card(r, CardId::DEFEND_IRONCLAD);
    add_draw_card(r, CardId::STRIKE_IRONCLAD);

    uint8_t mk[OBS_MAX_CANDS];
    int32_t ea[OBS_MAX_CANDS];
    encode_masks(r, mk, ea);

    SearchConfigV3 cfg{};
    cfg.n_worlds = 1;
    cfg.max_sims_per_world = 8;
    cfg.use_tt = 1;
    cfg.prior_temp = 1.0f;

    WorldTreeV3 tr{};
    tr.ensure_capacity(64);
    SearchNodeV3 root{};
    root.state = r;
    tr.nodes.push_back(root);
    float lg[OBS_MAX_CANDS] = {};
    expand_node_edges_v3(tr, 0, lg, 0.75f, mk, ea, cfg);

    // Manually expand Bash child (act=1) and run 3 rollouts under it
    int32_t bash_e = -1;
    int32_t pommel_e = -1;
    for (int k = 0; k < tr.nodes[0].num_edges; ++k) {
        const int ei = tr.nodes[0].edge_offset + k;
        if (tr.edges[ei].env_act == 1) bash_e = ei;
        if (tr.edges[ei].env_act == 13) pommel_e = ei;
    }
    CHECK(bash_e >= 0 && pommel_e >= 0, "T6a: Root contains Bash and Pommel Strike edges");

    // Step Bash in tree
    SearchNodeV3 ch{};
    ch.state = tr.nodes[0].state;
    run_step_ext(ch.state, 1);
    const int32_t ch_idx = static_cast<int32_t>(tr.nodes.size());
    tr.nodes.push_back(ch);
    tr.edges[bash_e].child = ch_idx;
    tr.path_nodes[0] = 0;
    tr.path_edges[0] = bash_e;
    tr.path_nodes[1] = ch_idx;
    tr.path_len = 1;

    uint8_t mk2[OBS_MAX_CANDS];
    int32_t ea2[OBS_MAX_CANDS];
    encode_masks(ch.state, mk2, ea2);
    expand_node_edges_v3(tr, ch_idx, lg, 0.80f, mk2, ea2, cfg);

    // Add 2 child visits under ch_idx
    const int32_t sub_e = tr.nodes[ch_idx].edge_offset;
    SearchNodeV3 gch{};
    gch.state = tr.nodes[ch_idx].state;
    run_step_ext(gch.state, tr.edges[sub_e].env_act);
    const int32_t gch_idx = static_cast<int32_t>(tr.nodes.size());
    tr.nodes.push_back(gch);
    tr.edges[sub_e].child = gch_idx;
    tr.path_nodes[0] = 0; tr.path_edges[0] = bash_e;
    tr.path_nodes[1] = ch_idx; tr.path_edges[1] = sub_e;
    tr.path_nodes[2] = gch_idx; tr.path_len = 2;
    tr.backprop_path(0.82f, 0.9995f, true, 0.9f);
    tr.backprop_path(0.84f, 0.9995f, true, 0.9f);

    // Also attach Pommel Strike child (draw card!)
    SearchNodeV3 pch{};
    pch.state = tr.nodes[0].state;
    run_step_ext(pch.state, 13);
    const int32_t pch_idx = static_cast<int32_t>(tr.nodes.size());
    tr.nodes.push_back(pch);
    tr.edges[pommel_e].child = pch_idx;
    tr.path_nodes[0] = 0; tr.path_edges[0] = pommel_e; tr.path_nodes[1] = pch_idx; tr.path_len = 1;
    uint8_t mkp[OBS_MAX_CANDS];
    int32_t eap[OBS_MAX_CANDS];
    encode_masks(pch.state, mkp, eap);
    expand_node_edges_v3(tr, pch_idx, lg, 0.78f, mkp, eap, cfg);

    // Test 1: Strict No-S/L invalidation on draw card (Pommel Strike)
    WorldTreeV3 tr_draw = tr;
    RunState real_p = r;
    run_step_ext(real_p, 13);
    const int32_t rv_draw = tr_draw.reroot_subtree_v4(pch_idx, real_p, mkp, eap, nullptr, true);
    CHECK(rv_draw == 0, "T6b: Subtree reuse strictly invalidated when card draws (No-S/L)");

    // Test 2: Exact deterministic reuse on Bash
    RunState real_b = r;
    run_step_ext(real_b, 1);
    const int32_t rv_ok = tr.reroot_subtree_v4(ch_idx, real_b, mk2, ea2, nullptr, true);
    CHECK(rv_ok > 0 && tr.root_edge_visits() == 2 && tr.nodes[0].num_edges > 0,
          "T6c: Subtree reuse succeeds on deterministic Bash and preserves 2 child rollouts");
}

static void test_relic_scale_secondary_only() {
    RunState r = make_base_combat(CHAR_IRONCLAD);
    r.combat_relic_lo |= RF_HAPPY_FLOWER;
    r.happy_flower_ctr = 2; // Synced post-combat carry-over counter primed for Turn-1 energy next combat!
    r.combat.player.relic_mask |= RF_HAPPY_FLOWER;
    r.combat.player.happy_flower_ctr = 2;
    r.combat.done = 1;
    r.combat.won = 1;
    r.phase = PHASE_CARD_REWARD;

    SearchConfigV3 cfg{};
    cfg.relic_scale = 0.25f;
    cfg.use_tt = 1;

    WorldTreeV3 tr{};
    tr.ensure_capacity(16);
    SearchNodeV3 root{};
    root.state = r;
    root.combat_end_leaf = 1;
    tr.nodes.push_back(root);
    tr.path_nodes[0] = 0;
    tr.path_len = 0;

    uint8_t mk[OBS_MAX_CANDS] = {};
    int32_t ea[OBS_MAX_CANDS] = {};
    float lg[OBS_MAX_CANDS] = {};
    expand_node_edges_v3(tr, 0, lg, 0.88f, mk, ea, cfg, 0.75f);

    const float expected_bonus = 0.25f * tf_relic_setup_bonus_hp(r);
    const float expected_hp = state_hp_frac(r) + expected_bonus;
    CHECK(expected_bonus > 0.005f &&
          std::fabs(tr.nodes[0].terminal_val - 0.88f) < 1e-6f &&
          std::fabs(tr.nodes[0].terminal_hp - expected_hp) < 1e-5f,
          "T7: relic_scale adds setup bonus strictly to terminal_hp (zero shift to terminal_val)");

    // T8: is_forced_end_turn exact check (0 playable cards & 0 potions -> true; with potion or playable card -> false)
    RunState rf = make_base_combat(CHAR_IRONCLAD, 10);
    rf.combat.player.energy = 0;
    add_hand_card(rf, CardId::STRIKE_IRONCLAD); // costs 1 -> unplayable!
    CHECK(is_forced_end_turn(rf.combat), "T8a: 0 energy + 1-cost card + 0 potions -> forced END_TURN");
    rf.combat.player.energy = 1;
    CHECK(!is_forced_end_turn(rf.combat), "T8b: 1 energy + playable Strike -> NOT forced END_TURN");
    rf.combat.player.energy = 0;
    rf.combat.potions_enabled = 1;
    rf.combat.player.potion_slots = 2;
    rf.combat.player.potions[0] = PotionId::FIRE_POTION;
    CHECK(!is_forced_end_turn(rf.combat), "T8c: 0 energy + usable Fire Potion -> NOT forced END_TURN");
}

static void test_v9_zero_death_and_lethal_upgrader() {
    // T9: Zero-Death Card-Only Survival: Player at 8 HP, enemy deals 10 dmg, hand has Defend (5 blk -> survives at 3 HP) + Strike (doesn't kill 50 HP enemy).
    //     END_TURN and Strike MUST be pruned; Defend MUST be the unique surviving action!
    {
        RunState r = make_base_combat(CHAR_IRONCLAD, 10);
        r.combat.player.hp = 8;
        r.combat.enemies[0].hp = 50;
        r.combat.enemies[0].max_hp = 50;
        r.combat.player.energy = 1;
        add_hand_card(r, CardId::DEFEND_IRONCLAD);
        add_hand_card(r, CardId::STRIKE_IRONCLAD);

        uint8_t mk[OBS_MAX_CANDS] = {};
        int32_t ea[OBS_MAX_CANDS] = {};
        mk[0] = 1; ea[0] = 0;         // END_TURN
        mk[1] = 1; ea[1] = 1 + 0 * 6; // DEFEND
        mk[2] = 1; ea[2] = 1 + 1 * 6; // STRIKE -> target 0

        ZeroDeathMaskV9 zd{};
        compute_zero_death_mask_v9(r, mk, ea, zd, 256);
        CHECK(zd.is_lethal_incoming == 1 && zd.any_card_surv == 1 &&
              zd.keep[0] == 0 && zd.keep[1] == 1 && zd.keep[2] == 0 && zd.unique_cand == 1,
              "T9: Zero-Death prunes END_TURN & dead-end Strike, forces surviving Defend");
    }

    // T10: Zero-Death Potion-Only Survival: Player at 8 HP, enemy deals 15 dmg, 0 energy (no playable cards), holds BLOCK_POTION (12 blk -> survives at 5 HP!).
    //      END_TURN MUST be pruned; BLOCK_POTION MUST be the unique surviving action!
    {
        RunState r = make_base_combat(CHAR_IRONCLAD, 15);
        r.combat.player.hp = 8;
        r.combat.enemies[0].hp = 50;
        r.combat.player.energy = 0;
        r.combat.potions_enabled = 1;
        r.combat.player.potion_slots = 2;
        r.combat.player.potions[0] = PotionId::BLOCK_POTION;

        uint8_t mk[OBS_MAX_CANDS] = {};
        int32_t ea[OBS_MAX_CANDS] = {};
        mk[0] = 1; ea[0] = 0;  // END_TURN
        mk[1] = 1; ea[1] = 61; // BLOCK_POTION slot 0

        ZeroDeathMaskV9 zd{};
        compute_zero_death_mask_v9(r, mk, ea, zd, 256);
        CHECK(zd.is_lethal_incoming == 1 && zd.any_card_surv == 0 && zd.any_pot_surv == 1 &&
              zd.keep[0] == 0 && zd.keep[1] == 1 && zd.unique_cand == 1,
              "T10: Zero-Death prunes END_TURN and forces life-saving Block Potion when 0 cards survive");
    }

    // T11: Final-Boss Potion-Assisted Exact 1-Turn Lethal: Act 3 Boss 2, enemy at 24 HP, hand has Strike (6 dmg), holds FIRE_POTION (20 dmg) -> instant guaranteed RUN WIN!
    {
        RunState r = make_base_combat(CHAR_IRONCLAD, 40);
        r.act = 3;
        r.current_room_type = MPT_BOSS;
        r.map.has_second_boss = 1;
        r.boss_stage = 1;
        r.combat.enemies[0].hp = 24;
        r.combat.enemies[0].max_hp = 200;
        r.combat.player.energy = 1;
        r.combat.potions_enabled = 1;
        r.combat.player.potion_slots = 2;
        r.combat.player.potions[0] = PotionId::FIRE_POTION;
        add_hand_card(r, CardId::STRIKE_IRONCLAD);

        int32_t la = solve_final_boss_lethal_v9(r, 256);
        CHECK(la == 61 || la == 1, "T11: Final-Boss exact lethal finds Fire Potion + Strike guaranteed run win");
    }

    // T12: Post-Decision Carry-Over Relic Lethal Upgrade: Pen Nib=8, enemy at 4 HP, hand has 2 Strikes (6 dmg each) + Bash/Defend -> wait:
    //      Even cleaner: Pen Nib=9 (already primed!), enemy at 5 HP, hand has Strike (6 dmg, WASTES Pen Nib to 0!) AND Zap / neutral skill or
    //      Pen Nib=8, enemy at 8 HP, hand has 0-cost Anger (6 dmg -> Pen Nib=9!) + Strike (6 dmg -> kills with Pen Nib=0) vs Strike kills alone if enemy HP=5!
    //      Best clean test: Pen Nib=8, enemy at 10 HP, hand has 0-cost Slice? Or 2 Strikes (6+6=12) vs Heavy Blade (14 dmg):
    //      Chosen = Heavy Blade (kills in 1 attack -> Pen Nib=9!); wait reverse:
    //      Pen Nib=7, enemy at 10 HP, hand has Heavy Blade (14 dmg -> kills -> Pen Nib=8, score=80) vs 2 Strikes (6+6=12 -> kills -> Pen Nib=9, score=250!)!
    {
        RunState r = make_base_combat(CHAR_IRONCLAD, 10);
        r.act = 1;
        r.current_room_type = MPT_MONSTER;
        r.combat.player.relic_mask |= RF_PEN_NIB;
        r.combat.player.pen_nib_ctr = 7;
        r.combat.enemies[0].hp = 8;
        r.combat.enemies[0].max_hp = 50;
        r.combat.player.energy = 2;
        add_hand_card(r, CardId::BASH);            // h=0: 8 dmg -> kills in 1 attack -> pen_nib=8
        add_hand_card(r, CardId::STRIKE_IRONCLAD); // h=1: 6 dmg
        add_hand_card(r, CardId::STRIKE_IRONCLAD); // h=2: 6 dmg -> 2 Strikes kill -> pen_nib=9!

        int32_t upg = upgrade_lethal_action_v9(r, 1 + 0 * 6, 256); // Chosen = Bash
        CHECK(upg == (1 + 1 * 6) || upg == (1 + 2 * 6),
              "T12: Post-decision lethal upgrader switches Bash (PenNib=8) -> 2x Strike (PenNib=9!) at 0 HP loss");
    }
}

int main() {
    test_orichalcum_1defend_pruned();
    test_orichalcum_2defend_preserved();
    test_regent_particle_wall_pruned();
    test_bash_before_strike_pruned();
    test_sandpit_frantic_escape_preserved();
    test_subtree_reuse_and_invalidation();
    test_relic_scale_secondary_only();
    test_v9_zero_death_and_lethal_upgrader();
    std::printf("\n=== test_mcts_v4 summary: pass=%d fail=%d ===\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
