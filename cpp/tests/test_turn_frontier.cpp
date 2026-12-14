#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "sts2/obs/obs_encoder.hpp"
#include "sts2/search/turn_frontier.hpp"

using namespace sts2;
using namespace sts2::search;

static int g_pass = 0, g_fail = 0;
#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; std::fprintf(stderr, "FAIL: %s (line %d)\n", msg, __LINE__); } \
} while (0)

struct EncCands {
    uint8_t cm[OBS_MAX_CANDS] = {};
    int32_t cea[OBS_MAX_CANDS] = {};
    float   lg[OBS_MAX_CANDS] = {};
};

static EncCands encode_cands(const RunState& r) {
    EncCands out;
    std::vector<float> g(OBS_GLOBAL_F), rb(OBS_RELIC_BITS), af(OBS_MAX_ACTIVE * OBS_TOKEN_F), cf(OBS_MAX_CANDS * OBS_CAND_F);
    std::vector<int32_t> at(OBS_MAX_ACTIVE), ae(OBS_MAX_ACTIVE), de(OBS_MAX_DECK_BAG), re(OBS_MAX_RELIC_BAG);
    std::vector<uint8_t> dc(OBS_MAX_DECK_BAG * 3), dm(OBS_MAX_DECK_BAG * 2), ept(OBS_MAX_ENEMIES);
    std::vector<int16_t> ppi(OBS_MAX_POWERS), ppa(OBS_MAX_POWERS), epi(OBS_MAX_ENEMIES * OBS_MAX_POWERS), epa(OBS_MAX_ENEMIES * OBS_MAX_POWERS);
    std::vector<int16_t> cs(OBS_MAX_CANDS), cd(OBS_MAX_CANDS), csem(OBS_MAX_CANDS);
    uint8_t ism = 0;
    encode_obs(
        r, g.data(), rb.data(), at.data(), ae.data(), af.data(),
        de.data(), dc.data(), dm.data(), re.data(),
        ppi.data(), ppa.data(), ept.data(), epi.data(), epa.data(),
        out.cm, cs.data(), cd.data(), csem.data(), cf.data(), out.cea, &ism,
        nullptr, nullptr, nullptr, nullptr, true
    );
    for (int i = 0; i < OBS_MAX_CANDS; ++i) out.lg[i] = -5.0f;
    return out;
}

static int find_act(const EncCands& ec, int32_t ea) {
    for (int i = 0; i < OBS_MAX_CANDS; ++i) {
        if (ec.cm[i] && ec.cea[i] == ea) return i;
    }
    return -1;
}

static RunState make_combat(uint8_t ch, int hp, int energy, int stars, int blk, int enemy_hp, int enemy_dmg) {
    RunState r{};
    run_reset(r, 42, 10, 0.0f, ch, true);
    r.phase = PHASE_COMBAT;
    r.done = 0;
    r.hp = static_cast<int16_t>(hp);
    r.max_hp = 80;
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
    s.player.hp = static_cast<int16_t>(hp);
    s.player.max_hp = 80;
    s.player.energy = static_cast<int8_t>(energy);
    s.player.max_energy = 3;
    s.player.stars = static_cast<uint8_t>(stars);
    s.player.block = static_cast<int16_t>(blk);
    s.player.is_player_turn = 1;
    s.num_enemies = 1;
    EnemyState& e = s.enemies[0];
    e.alive = 1;
    e.id = MonsterId::GREMLIN_MERC;
    e.hp = static_cast<int16_t>(enemy_hp);
    e.max_hp = static_cast<int16_t>(enemy_hp);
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
    s.shuffle_rng.seed(123);
    s.combat_rng.seed(124);
    s.monster_ai_rng.seed(125);
    s.target_rng.seed(126);
    s.card_select_rng.seed(127);
    e.ai_rng.seed(128);
    for (int i = 0; i < 6; ++i) {
        CardInstance d{};
        d.id = (ch == CHAR_REGENT) ? CardId::STRIKE_REGENT : CardId::STRIKE_IRONCLAD;
        s.player.draw.push_back(d);
    }
    return r;
}

int main() {
    TurnFrontierConfig cfg{};
    cfg.enabled = 1;
    cfg.max_cands = 12;
    cfg.n_worlds = 2;

    // T1: Orichalcum + single 5-block Defend vs 6 dmg -> Pareto leaves ONLY EndTurn (0 NN calls!)
    {
        RunState r = make_combat(CHAR_IRONCLAD, 60, 1, 0, 0, 30, 6);
        r.combat.player.relic_mask |= RF_ORICHALCUM;
        CardInstance def{}; def.id = CardId::DEFEND_IRONCLAD;
        r.combat.player.hand.push_back(def);
        auto ec = encode_cands(r);
        int c_et = find_act(ec, 0), c_def = find_act(ec, 1);
        TurnFrontierSlotV3 sl{};
        build_turn_frontier_for_env(r, ec.cm, ec.cea, ec.lg, c_def, cfg, 999, 0, sl);
        CHECK(sl.immediate_cand == c_et && sl.eligible == 0, "T1 Orichalcum + 1x Defend vs 6 dmg -> immediate EndTurn (0 NN)");
    }

    // T2: Orichalcum + 2x Defend vs 10 dmg -> MUST keep 2x Defend (hp=60) alongside EndTurn (hp=56) -> 2x Defend dominates!
    {
        RunState r = make_combat(CHAR_IRONCLAD, 60, 2, 0, 0, 30, 10);
        r.combat.player.relic_mask |= RF_ORICHALCUM;
        CardInstance def{}; def.id = CardId::DEFEND_IRONCLAD;
        r.combat.player.hand.push_back(def);
        r.combat.player.hand.push_back(def);
        auto ec = encode_cands(r);
        int c_def = find_act(ec, 1);
        TurnFrontierSlotV3 sl{};
        build_turn_frontier_for_env(r, ec.cm, ec.cea, ec.lg, c_def, cfg, 999, 0, sl);
        // 2x Defend takes 0 dmg (hp=60) vs EndTurn (hp=56) vs 1x Defend (hp=55) -> 2x Defend STRICTLY DOMINATES BOTH!
        CHECK(sl.immediate_cand == c_def && sl.imm_seq_len == 3, "T2 Orichalcum + 2x Defend vs 10 dmg -> immediate 2x Defend + EndTurn (0 NN)");
    }

    // T3: Regent PARTICLE_WALL at stars=6, block=20 vs 9 dmg -> Pareto prunes Particle Wall -> immediate EndTurn!
    {
        RunState r = make_combat(CHAR_REGENT, 60, 0, 6, 20, 30, 9);
        CardInstance pw{}; pw.id = CardId::PARTICLE_WALL;
        r.combat.player.hand.push_back(pw);
        auto ec = encode_cands(r);
        int c_et = find_act(ec, 0), c_pw = find_act(ec, 1);
        TurnFrontierSlotV3 sl{};
        build_turn_frontier_for_env(r, ec.cm, ec.cea, ec.lg, c_pw, cfg, 999, 0, sl);
        CHECK(sl.immediate_cand == c_et && sl.eligible == 0, "T3 Regent over-blocked Particle Wall -> immediate EndTurn (keeps 6 stars!)");
    }

    // T4: Bash (2E, 8 dmg + 2 Vuln) + Strike (1E, 6 dmg -> 9 w/ Vuln) with 3E -> Pareto leaves ONLY Bash -> Strike -> EndTurn!
    {
        RunState r = make_combat(CHAR_IRONCLAD, 60, 3, 0, 0, 40, 0);
        CardInstance stk{}; stk.id = CardId::STRIKE_IRONCLAD;
        CardInstance bsh{}; bsh.id = CardId::BASH;
        r.combat.player.hand.push_back(stk); // hand 0
        r.combat.player.hand.push_back(bsh); // hand 1
        auto ec = encode_cands(r);
        int c_stk = find_act(ec, 1), c_bsh = find_act(ec, 7);
        CHECK(c_stk >= 0 && c_bsh >= 0, "T4 cands valid");
        TurnFrontierSlotV3 sl{};
        build_turn_frontier_for_env(r, ec.cm, ec.cea, ec.lg, c_stk, cfg, 999, 0, sl);
        // Bash(8) + Strike(9) = 17 dmg + Vuln STRICTLY dominates Strike(6) + Bash(8) = 14 dmg + Vuln!
        CHECK(sl.immediate_cand == c_bsh && sl.imm_seq_len == 3, "T4 Bash before Strike strictly dominates Strike before Bash (0 NN!)");
        // Verify TurnPlanCache executes the remaining [Strike, EndTurn] steps cleanly!
        TurnPlanCacheV3 cache{};
        int32_t act0 = finalize_turn_frontier_slot(r, sl, cfg, &cache);
        CHECK(act0 == c_bsh && cache.valid == 1, "T4b TurnPlanCache populated");
        step_action(r.combat, ec.cea[act0]); // Play Bash
        auto ec2 = encode_cands(r);
        int32_t act1 = -1;
        CHECK(tf_try_pop_cache(cache, r, ec2.cm, ec2.cea, act1) && ec2.cea[act1] == 1, "T4c TurnPlanCache pops Strike with 0 NN");
        step_action(r.combat, ec2.cea[act1]); // Play Strike
        auto ec3 = encode_cands(r);
        int32_t act2 = -1;
        CHECK(tf_try_pop_cache(cache, r, ec3.cm, ec3.cea, act2) && ec3.cea[act2] == 0, "T4d TurnPlanCache pops EndTurn with 0 NN");
        CHECK(r.combat.enemies[0].hp == 40 - 8 - 9, "T4e Exact enemy HP == 23 (Bash+Vuln Strike)");
    }

    // T5: Pen Nib=9 + Strike (6) + Bludgeon (32) with 4E -> MUST play Bludgeon FIRST (64 + 6 = 70 > 12 + 32 = 44)!
    {
        RunState r = make_combat(CHAR_IRONCLAD, 60, 4, 0, 0, 80, 0);
        r.combat.player.relic_mask |= RF_PEN_NIB;
        r.combat.player.pen_nib_ctr = 9;
        CardInstance stk{}; stk.id = CardId::STRIKE_IRONCLAD;
        CardInstance hvb{}; hvb.id = CardId::BLUDGEON;
        r.combat.player.hand.push_back(stk); // hand 0
        r.combat.player.hand.push_back(hvb); // hand 1
        auto ec = encode_cands(r);
        int c_stk = find_act(ec, 1), c_car = find_act(ec, 7);
        CHECK(c_stk >= 0 && c_car >= 0, "T5 cands valid");
        TurnFrontierSlotV3 sl{};
        build_turn_frontier_for_env(r, ec.cm, ec.cea, ec.lg, c_stk, cfg, 999, 0, sl);
        // Bludgeon->Strike (70 dmg) MUST dominate Strike->Bludgeon (44 dmg), while EndTurn (keeps Pen Nib=9) stays!
        bool has_blud = false, has_stk_first = false;
        for (int i = 0; i < sl.num_cands; ++i) {
            if (sl.cands[i].first_cand_idx == c_car) has_blud = true;
            if (sl.cands[i].first_cand_idx == c_stk) has_stk_first = true;
        }
        CHECK(sl.eligible == 1 && has_blud && !has_stk_first, "T5 Pen Nib=9 prunes Strike->Bludgeon and keeps Bludgeon->Strike + Save-PenNib!");
    }

    // T6: Regent idle EndTurn with Venerate (+2 Stars) -> Pareto prunes EndTurn -> plays Venerate!
    {
        RunState r = make_combat(CHAR_REGENT, 60, 1, 1, 13, 25, 8);
        CardInstance ven{}; ven.id = CardId::VENERATE;
        r.combat.player.hand.push_back(ven);
        auto ec = encode_cands(r);
        int c_et = find_act(ec, 0), c_ven = find_act(ec, 1);
        TurnFrontierSlotV3 sl{};
        build_turn_frontier_for_env(r, ec.cm, ec.cea, ec.lg, c_et, cfg, 999, 0, sl);
        CHECK(sl.immediate_cand == c_ven, "T6 Venerate strictly dominates idle EndTurn");
    }

    // T7: Exact 2-card Zero-Potion Lethal preserving FEED (Strike 6 + Feed 10 vs 15 HP -> MUST play Strike then Feed!)
    {
        RunState r = make_combat(CHAR_IRONCLAD, 60, 2, 0, 0, 15, 10);
        CardInstance fd{}; fd.id = CardId::FEED;
        CardInstance stk{}; stk.id = CardId::STRIKE_IRONCLAD;
        r.combat.player.hand.push_back(fd);  // hand 0
        r.combat.player.hand.push_back(stk); // hand 1
        auto ec = encode_cands(r);
        int c_fd = find_act(ec, 1), c_stk = find_act(ec, 7);
        TurnFrontierSlotV3 sl{};
        build_turn_frontier_for_env(r, ec.cm, ec.cea, ec.lg, c_fd, cfg, 999, 0, sl);
        CHECK(sl.solved_lethal == 1 && sl.immediate_cand == c_stk && sl.imm_seq_len == 2, "T7 Lethal plays Strike(6) then Feed(10) to gain +3 MaxHP!");
    }

    // T8: Necrobinder Osty protecting player (hp=60, osty_hp=15, dmg=10, Strike + Defend, 1E) -> MUST keep BOTH Strike and Defend for Critic!
    {
        RunState r = make_combat(CHAR_NECROBINDER, 60, 1, 0, 0, 30, 10);
        r.combat.player.osty_alive = 1;
        r.combat.player.osty_hp = 15;
        r.combat.player.osty_max_hp = 15;
        CardInstance def{}; def.id = CardId::DEFEND_NECROBINDER;
        CardInstance stk{}; stk.id = CardId::STRIKE_NECROBINDER;
        r.combat.player.hand.push_back(def);
        r.combat.player.hand.push_back(stk);
        auto ec = encode_cands(r);
        int c_def = find_act(ec, 1), c_stk = find_act(ec, 7);
        TurnFrontierSlotV3 sl{};
        build_turn_frontier_for_env(r, ec.cm, ec.cea, ec.lg, c_stk, cfg, 999, 0, sl);
        bool has_def = false, has_stk = false;
        for (int i = 0; i < sl.num_cands; ++i) {
            if (sl.cands[i].first_cand_idx == c_def) has_def = true;
            if (sl.cands[i].first_cand_idx == c_stk) has_stk = true;
        }
        CHECK(sl.eligible == 1 && has_def && has_stk, "T8 Necrobinder keeps BOTH Osty-saving Defend and Strike on Pareto frontier");
    }

    // T9: Mixed hand with Draw card (Shrug It Off + Strike + Defend, 2E) -> MUST NOT abort! Emits BOTH EOTs and Shrug prefix leaf!
    {
        RunState r = make_combat(CHAR_IRONCLAD, 60, 2, 0, 0, 30, 10);
        CardInstance shrg{}; shrg.id = CardId::SHRUG_IT_OFF;
        CardInstance stk{}; stk.id = CardId::STRIKE_IRONCLAD;
        CardInstance def{}; def.id = CardId::DEFEND_IRONCLAD;
        r.combat.player.hand.push_back(shrg); // hand 0 (draws 1!)
        r.combat.player.hand.push_back(stk);  // hand 1
        r.combat.player.hand.push_back(def);  // hand 2
        auto ec = encode_cands(r);
        int c_shrg = find_act(ec, 1);
        TurnFrontierSlotV3 sl{};
        build_turn_frontier_for_env(r, ec.cm, ec.cea, ec.lg, c_shrg, cfg, 999, 0, sl);
        bool has_eot = false, has_prefix = false;
        for (int i = 0; i < sl.num_cands; ++i) {
            if (sl.cands[i].is_eot) has_eot = true;
            if (sl.cands[i].is_prefix_nd && sl.cands[i].first_cand_idx == c_shrg) has_prefix = true;
        }
        CHECK(sl.eligible == 1 && has_eot && has_prefix, "T9 Mixed draw hand emits BOTH deterministic EOT plans AND Shrug prefix leaf");
    }

    // T10: Potion HP-tiebreak guard -> MUST NEVER flip from 0-potion EOT to Potion via aux_hp tie-break!
    {
        RunState r = make_combat(CHAR_IRONCLAD, 60, 1, 0, 0, 30, 10);
        TurnFrontierSlotV3 sl{};
        sl.eligible = 1;
        sl.num_cands = 2;
        sl.n_worlds = 1;
        sl.greedy_cand = 0;
        sl.cands[0].first_cand_idx = 0; sl.cands[0].is_potion = 0; sl.cands[0].v_sum = 0.900f; sl.cands[0].hp_sum = 0.70f; sl.cands[0].eval_cnt = 1;
        sl.cands[0].v_w[0] = 0.900f; sl.cands[0].hp_w[0] = 0.70f; sl.cands[0].w_ok[0] = 1;
        sl.cands[1].first_cand_idx = 1; sl.cands[1].is_potion = 1; sl.cands[1].v_sum = 0.898f; sl.cands[1].hp_sum = 0.95f; sl.cands[1].eval_cnt = 1;
        sl.cands[1].v_w[0] = 0.898f; sl.cands[1].hp_w[0] = 0.95f; sl.cands[1].w_ok[0] = 1;
        int32_t chosen = finalize_turn_frontier_slot(r, sl, cfg, nullptr);
        CHECK(chosen == 0, "T10 HP tie-break NEVER flips from 0-potion plan to potion plan");
        // Whereas if 2nd non-potion plan has same V_win (within 0.008) and +0.25 aux_hp -> MUST flip!
        sl.cands[1].is_potion = 0;
        chosen = finalize_turn_frontier_slot(r, sl, cfg, nullptr);
        CHECK(chosen == 1, "T10b HP tie-break DOES flip between non-potion plans within 0.008 band");
    }

    // T11: The Insatiable (SANDPIT_POWER on enemy) + FRANTIC_ESCAPE -> MUST NEVER prune FRANTIC_ESCAPE in favor of END_TURN!
    {
        RunState r = make_combat(CHAR_IRONCLAD, 60, 1, 0, 0, 100, 0);
        r.combat.enemies[0].powers.set(PowerId::SANDPIT_POWER, 2);
        CardInstance fe{}; fe.id = CardId::FRANTIC_ESCAPE;
        r.combat.player.hand.push_back(fe);
        auto ec = encode_cands(r);
        int c_fe = find_act(ec, 1);
        int c_end = find_act(ec, 0);
        TurnFrontierSlotV3 sl{};
        build_turn_frontier_for_env(r, ec.cm, ec.cea, ec.lg, c_end, cfg, 999, 0, sl);
        bool fe_survived = (sl.immediate_cand == c_fe);
        for (int i = 0; i < sl.num_cands; ++i) {
            if (sl.cands[i].first_cand_idx == c_fe) fe_survived = true;
        }
        CHECK(fe_survived && sl.immediate_cand != c_end, "T11 FRANTIC_ESCAPE survives (and dominates END_TURN) against SANDPIT_POWER");
    }

    // T12: Potion in Slot 3 (env_act = 100, outside 61..78!) -> MUST be included in frontier and NEVER dropped!
    {
        RunState r = make_combat(CHAR_IRONCLAD, 12, 1, 0, 0, 100, 30);
        r.potion_slots = 5;
        r.combat.player.potion_slots = 5;
        r.combat.potions_enabled = true;
        r.combat.player.potions[3] = PotionId::BLOCK_POTION;
        r.combat.player.potions_held_count = 1;
        CardInstance def{}; def.id = CardId::DEFEND_IRONCLAD;
        r.combat.player.hand.push_back(def);
        auto ec = encode_cands(r);
        int c_pot = find_act(ec, 100);
        CHECK(c_pot >= 0, "T12a Slot-3 Block Potion encoded with env_act=100");
        TurnFrontierSlotV3 sl{};
        build_turn_frontier_for_env(r, ec.cm, ec.cea, ec.lg, c_pot, cfg, 999, 0, sl);
        bool has_pot = false;
        for (int i = 0; i < sl.num_cands; ++i) {
            if (sl.cands[i].first_cand_idx == c_pot && sl.cands[i].is_potion) has_pot = true;
        }
        CHECK(sl.eligible == 1 && has_pot, "T12b Slot-3 Potion (ea=100) preserved in frontier candidates");
    }

    std::printf("test_turn_frontier: %d/%d passed (fail=%d)\n", g_pass, g_pass + g_fail, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
