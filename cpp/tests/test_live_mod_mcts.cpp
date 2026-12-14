#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "sts2/core/state.hpp"
#include "sts2/sim/run_engine.hpp"
#include "sts2/search/mcts_v4_opt.hpp"

extern "C" {
struct NativeCombatNetHandle;
NativeCombatNetHandle* e2e_v3_net_load(const char* bin_path, int32_t use_int8);
void mcts_net_destroy(NativeCombatNetHandle* h);
void* mcts_create(int32_t num_worlds, float c_puct, float gamma, int32_t profile);
void mcts_destroy(void* ptr);
void mcts_set_profile(void* ptr, int32_t profile);
void mcts_configure_v11(
    void* ptr,
    int32_t select_mode,
    int32_t max_eot_depth,
    int32_t boss_max_eot_depth,
    int32_t use_tree_reuse,
    int32_t use_auto_chain,
    int32_t use_zero_death,
    int32_t use_final_lethal,
    float relic_scale);
int32_t e2e_v2_combat_search_mcts(
    void* pool_ptr,
    const sts2::RunState* r,
    NativeCombatNetHandle* net_h,
    int32_t sims_per_world,
    uint64_t seed,
    int32_t enable_early_stop,
    float* out_visits_112,
    float* out_q_112,
    int32_t* out_sims_run,
    float* out_root_v_win,
    float* out_root_v_combat);
}

using namespace sts2;

static void test_final_boss_exact_lethal(NativeCombatNetHandle* net) {
    void* pool = mcts_create(8, 1.0f, 0.9995f, 0);
    RunState r{};
    run_reset(r, 7777ULL, 10, 0.0f, CHAR_IRONCLAD, true);
    r.phase = PHASE_COMBAT;
    r.act = 3;
    r.floor = 46;
    r.current_room_type = MPT_BOSS;
    r.boss_stage = 1;
    r.combat.done = 0;
    r.combat.choice.mode = CHOICE_NONE;
    r.combat.player.hp = 30;
    r.combat.player.max_hp = 80;
    r.combat.player.energy = 1;
    r.combat.player.hand.count = 1;
    r.combat.player.hand.cards[0] = CardInstance{};
    r.combat.player.hand.cards[0].id = CardId::STRIKE_IRONCLAD;
    r.combat.player.hand.cards[0].cost_override = -1;
    r.combat.num_enemies = 1;
    r.combat.enemies[0] = EnemyState{};
    r.combat.enemies[0].alive = 1;
    r.combat.enemies[0].id = MonsterId::SLIMED_BERSERKER;
    r.combat.enemies[0].hp = 5;
    r.combat.enemies[0].max_hp = 400;
    r.combat.enemies[0].intent_type = INTENT_ATTACK;
    r.combat.enemies[0].intent_dmg = 40;
    r.combat.enemies[0].intent_hits = 1;

    float visits[112] = {}, q[112] = {};
    int32_t sims = 0;
    float vw = 0.0f, vc = 0.0f;
    int32_t act = e2e_v2_combat_search_mcts(pool, &r, net, 16, 12345ULL, 0, visits, q, &sims, &vw, &vc);
    assert(act == 1); // Hand slot 0 -> Enemy 0 (Strike kills 5-HP final boss!)
    assert(sims == 1); // 0 NN calls!
    assert(vw == 1.0f);
    assert(visits[act] == 1.0f && q[act] == 1.0f);
    mcts_destroy(pool);
    std::printf("[PASS] T1: Final-Boss Exact 1-Turn Lethal (0 NN calls, act=%d)\n", act);
}

static void test_zero_death_survival_guard(NativeCombatNetHandle* net) {
    void* pool = mcts_create(8, 1.0f, 0.9995f, 0);
    RunState r{};
    run_reset(r, 8888ULL, 10, 0.0f, CHAR_IRONCLAD, true);
    r.phase = PHASE_COMBAT;
    r.act = 2;
    r.floor = 25;
    r.combat.done = 0;
    r.combat.choice.mode = CHOICE_NONE;
    r.combat.player.hp = 5;
    r.combat.player.max_hp = 80;
    r.combat.player.block = 0;
    r.combat.player.energy = 1;
    r.combat.player.hand.count = 1;
    r.combat.player.hand.cards[0] = CardInstance{};
    r.combat.player.hand.cards[0].id = CardId::DEFEND_IRONCLAD;
    r.combat.player.hand.cards[0].cost_override = -1;
    r.combat.num_enemies = 1;
    r.combat.enemies[0] = EnemyState{};
    r.combat.enemies[0].alive = 1;
    r.combat.enemies[0].id = MonsterId::SLIMED_BERSERKER;
    r.combat.enemies[0].hp = 100;
    r.combat.enemies[0].max_hp = 100;
    r.combat.enemies[0].intent_type = INTENT_ATTACK;
    r.combat.enemies[0].intent_dmg = 8; // Kills 5 HP player if END_TURN, survived with 5 Block (3 dmg -> 2 HP!)
    r.combat.enemies[0].intent_hits = 1;

    float visits[112] = {}, q[112] = {};
    int32_t sims = 0;
    float vw = 0.0f, vc = 0.0f;
    int32_t act = e2e_v2_combat_search_mcts(pool, &r, net, 16, 54321ULL, 1, visits, q, &sims, &vw, &vc);
    assert(act != 0); // MUST NOT press END_TURN and die!
    assert(sims >= 1);
    mcts_destroy(pool);
    std::printf("[PASS] T2: Zero-Death Survival Guard (prevented lethal END_TURN, act=%d)\n", act);
}

static void test_same_turn_reuse_and_all_profiles(NativeCombatNetHandle* net) {
    const CharacterId chars[6] = {
        CHAR_IRONCLAD, CHAR_SILENT, CHAR_FOOL, CHAR_NECROBINDER, CHAR_REGENT, CHAR_DEFECT
    };
    for (int prof = 0; prof <= 3; ++prof) {
        void* pool = mcts_create((prof == 0 || prof == 3) ? 12 : 8, 1.0f, 0.9995f, prof);
        for (int ci = 0; ci < 6; ++ci) {
            RunState r{};
            run_reset(r, 99991ULL + static_cast<uint64_t>(ci * 1337 + prof * 17), 10, 0.0f, chars[ci], true);
            int guard = 0;
            while (!r.done && r.phase != PHASE_COMBAT && guard++ < 50) {
                uint8_t cm[OBS_MAX_CANDS];
                int32_t cea[OBS_MAX_CANDS];
                float g[OBS_GLOBAL_F], rel[OBS_RELIC_BITS], af[OBS_MAX_ACTIVE * OBS_TOKEN_F], cf[OBS_MAX_CANDS * OBS_CAND_F];
                int32_t at[OBS_MAX_ACTIVE], ae[OBS_MAX_ACTIVE], de[OBS_MAX_DECK_BAG], re[OBS_MAX_RELIC_BAG];
                uint8_t dc[OBS_MAX_DECK_BAG * 3], dm[OBS_MAX_DECK_BAG * 2], ept[OBS_MAX_ENEMIES], im[1];
                int16_t ppi[OBS_MAX_POWERS], ppa[OBS_MAX_POWERS], epi[OBS_MAX_ENEMIES * OBS_MAX_POWERS], epa[OBS_MAX_ENEMIES * OBS_MAX_POWERS];
                int16_t cs[OBS_MAX_CANDS], cd[OBS_MAX_CANDS], csm[OBS_MAX_CANDS];
                encode_obs(r, g, rel, at, ae, af, de, dc, dm, re, ppi, ppa, ept, epi, epa, cm, cs, cd, csm, cf, cea, im, nullptr, nullptr, nullptr, nullptr, true);
                int act = 0;
                for (int c = 0; c < OBS_MAX_CANDS; ++c) if (cm[c]) { act = cea[c]; break; }
                run_step_ext(r, act);
            }
            assert(r.phase == PHASE_COMBAT && !r.combat.done);
            // Run 3 consecutive forced-search decisions on the same combat (exercises Zero-ABI same-turn reuse!)
            for (int st = 0; st < 3 && !r.done && r.phase == PHASE_COMBAT && !r.combat.done; ++st) {
                float visits[112] = {}, q[112] = {};
                int32_t sims = 0;
                float vw = 0.0f, vc = 0.0f;
                int32_t act = e2e_v2_combat_search_mcts(
                    pool, &r, net, 8, 11111ULL + static_cast<uint64_t>(st * 73 + ci * 19),
                    /*enable_early_stop=*/0, visits, q, &sims, &vw, &vc);
                assert(sims >= 1);
                assert(std::isfinite(vw) && vw >= -0.01f && vw <= 1.01f);
                if (act >= 0 && act < 112) {
                    assert(std::isfinite(visits[act]) && visits[act] >= 0.0f);
                    assert(std::isfinite(q[act]) && q[act] >= 0.0f && q[act] <= 1.0f);
                }
                run_step_ext(r, act);
            }
        }
        mcts_destroy(pool);
    }
    std::printf("[PASS] T3: All 3 profiles x 6 chars x 3 consecutive steps (Zero-ABI Subtree Reuse + INT8 aux_hp)\n");
}

int main() {
    const char* bin_path = "/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/e2e_v41_stage8_v115_eval/release/all_6char_a10_e2e_v41_soup_a055_stsn26.bin";
    auto* net = e2e_v3_net_load(bin_path, /*use_int8=*/1);
    assert(net != nullptr);
    test_final_boss_exact_lethal(net);
    test_zero_death_survival_guard(net);
    test_same_turn_reuse_and_all_profiles(net);
    mcts_net_destroy(net);
    std::printf("ALL LIVE MOD MCTS TESTS PASSED!\n");
    return 0;
}
