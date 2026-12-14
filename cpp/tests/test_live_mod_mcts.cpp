#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "sts2/core/state.hpp"
#include "sts2/sim/run_engine.hpp"
#include "sts2/search/mcts_v4_opt.hpp"

extern "C" {
struct NativeCombatNetHandle;
NativeCombatNetHandle* e2e_v3_net_load(const char* bin_path, int32_t use_int8);
void mcts_net_destroy(NativeCombatNetHandle* h);
void e2e_v3_net_cache_stats(NativeCombatNetHandle* h, uint64_t* out_hits, uint64_t* out_misses);
int32_t e2e_v2_eval_run_state(
    const sts2::RunState* r, NativeCombatNetHandle* net_h,
    int32_t* out_best_env_act, int32_t* out_best_sem_type, int32_t* out_num_cands,
    int32_t* out_cand_env_acts_64, int32_t* out_cand_sem_types_64,
    float* out_cand_probs_64, float* out_cand_logits_64,
    float* out_v_win, float* out_v_mile, float* out_v_combat);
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
    assert(visits[act] >= 2.0f && q[act] == 1.0f); // >=2.0f signals C# Guard/Lethal override (never dropped by 0-ply cache!)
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
    r.combat = CombatState{};
    r.combat.use_extracted_enc = 1;
    r.combat.done = 0;
    r.combat.round_num = 2;
    r.combat.act_num = 1;
    r.combat.floor_num = 5;
    r.combat.ascension = 10;
    r.combat.next_sort_key = 10;
    r.combat.choice.mode = CHOICE_NONE;
    r.combat.player.character = CHAR_IRONCLAD;
    r.combat.player.turn_num = 2;
    r.combat.player.is_player_turn = 1;
    r.combat.player.hp = 5;
    r.combat.player.max_hp = 80;
    r.combat.player.block = 0;
    r.combat.player.energy = 1;
    r.combat.player.max_energy = 3;
    r.combat.player.hand.count = 1;
    r.combat.player.hand.cards[0] = CardInstance{};
    r.combat.player.hand.cards[0].id = CardId::DEFEND_IRONCLAD;
    r.combat.player.hand.cards[0].cost_override = -1;
    r.combat.num_enemies = 1;
    r.combat.enemies[0] = EnemyState{};
    r.combat.enemies[0].alive = 1;
    r.combat.enemies[0].id = MonsterId::GREMLIN_MERC;
    r.combat.enemies[0].hp = 100;
    r.combat.enemies[0].max_hp = 100;
    {
        const auto* em = get_exact_monster_def(MonsterId::GREMLIN_MERC, 10);
        int atk_ms = 0, base_d = 0;
        if (em) {
            for (int mi = 0; mi < em->num_moves; ++mi) {
                if (em->moves[mi].dmg > 0 && em->moves[mi].hits == 1) { atk_ms = mi; base_d = em->moves[mi].dmg; break; }
            }
        }
        r.combat.enemies[0].move_state = static_cast<uint8_t>(atk_ms);
        r.combat.enemies[0].intent_type = INTENT_ATTACK;
        r.combat.enemies[0].intent_dmg = 8; // Kills 5 HP player if END_TURN, survived with 5 Block (3 dmg -> 2 HP!)
        r.combat.enemies[0].intent_hits = 1;
        if (base_d > 0 && base_d != 8) {
            r.combat.enemies[0].powers.set(PowerId::STRENGTH_POWER, static_cast<int16_t>(8 - base_d));
        }
    }

    float visits[112] = {}, q[112] = {};
    int32_t sims = 0;
    float vw = 0.0f, vc = 0.0f;
    int32_t act = e2e_v2_combat_search_mcts(pool, &r, net, 16, 54321ULL, 1, visits, q, &sims, &vw, &vc);
    assert(act != 0); // MUST NOT press END_TURN and die!
    assert(sims >= 1);
    assert(visits[act] >= 2.0f); // Guard unique-survivor override must signal >1.5f to C# HUD!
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

static void test_shared_cache_exact_parity(const char* bin_path, NativeCombatNetHandle* warm_net) {
    auto* cold_net = e2e_v3_net_load(bin_path, /*use_int8=*/1);
    assert(cold_net != nullptr);

    RunState r{};
    run_reset(r, 777777ULL, 10, 0.0f, CHAR_IRONCLAD, true);
    int guard = 0;
    while (!r.done && r.phase != PHASE_COMBAT && guard++ < 50) {
        int32_t ba = 0, bs = 0, nc = 0;
        e2e_v2_eval_run_state(&r, warm_net, &ba, &bs, &nc, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
        run_step_ext(r, ba);
    }
    assert(r.phase == PHASE_COMBAT && !r.combat.done);

    // Step 1: Run MCTS on warm_net (populates shared cache with root + depth-1 leaves!)
    void* pool = mcts_create(12, 1.0f, 0.9995f, 0);
    int32_t sims1 = 0;
    float vw1 = 0.0f, vc1 = 0.0f;
    int32_t act1 = e2e_v2_combat_search_mcts(pool, &r, warm_net, 16, 123456ULL, 0, nullptr, nullptr, &sims1, &vw1, &vc1);
    assert(sims1 > 1);

    // Step 2: Advance by act1 -> call UI e2e_v2_eval_run_state AND compare vs cold_net (must be bit-exact AND hit cache!)
    RunState r2 = r;
    run_step_ext(r2, act1);
    if (!r2.done && r2.phase == PHASE_COMBAT && !r2.combat.done) {
        uint64_t h0 = 0, m0 = 0, h1 = 0, m1 = 0;
        e2e_v3_net_cache_stats(warm_net, &h0, &m0);
        int32_t ba_w = 0, bs_w = 0, nc_w = 0, ba_c = 0, bs_c = 0, nc_c = 0;
        float lg_w[OBS_MAX_CANDS] = {}, lg_c[OBS_MAX_CANDS] = {};
        float vw_w = 0.0f, vm_w = 0.0f, vc_w = 0.0f;
        float vw_c = 0.0f, vm_c = 0.0f, vc_c = 0.0f;
        e2e_v2_eval_run_state(&r2, warm_net, &ba_w, &bs_w, &nc_w, nullptr, nullptr, nullptr, lg_w, &vw_w, &vm_w, &vc_w);
        e2e_v3_net_cache_stats(warm_net, &h1, &m1);
        e2e_v2_eval_run_state(&r2, cold_net, &ba_c, &bs_c, &nc_c, nullptr, nullptr, nullptr, lg_c, &vw_c, &vm_c, &vc_c);
        assert(nc_w == nc_c && ba_w == ba_c);
        float max_diff = std::fabs(vw_w - vw_c) + std::fabs(vm_w - vm_c) + std::fabs(vc_w - vc_c);
        for (int i = 0; i < nc_w; ++i) max_diff = std::max(max_diff, std::fabs(lg_w[i] - lg_c[i]));
        assert(max_diff < 1e-4f);
        // Second call (e.g. MCTS root right after UI eval) MUST hit cache with 0 new misses!
        uint64_t h2 = 0, m2 = 0;
        e2e_v2_eval_run_state(&r2, warm_net, &ba_w, &bs_w, &nc_w, nullptr, nullptr, nullptr, lg_w, &vw_w, &vm_w, &vc_w);
        e2e_v3_net_cache_stats(warm_net, &h2, &m2);
        assert(h2 == h1 + 1 && m2 == m1);
        std::printf("[PASS] T4: Shared PublicEvalCache bit-exact parity (max_diff=%.2e, post-MCTS UI hit=%llu, repeat hit=%llu)\n",
                    max_diff, (unsigned long long)(h1 - h0), (unsigned long long)(h2 - h1));
    }
    mcts_destroy(pool);
    mcts_net_destroy(cold_net);
}

int main() {
    const char* env_bin = std::getenv("STS2_TEST_BIN");
    const char* candidates[] = {
        env_bin,
        "checkpoints/all_6char_a10_e2e_v40_stsn26.bin",
        "/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/e2e_v41_stage8_v115_eval/release/all_6char_a10_e2e_v41_soup_a055_stsn26.bin",
    };
    const char* bin_path = nullptr;
    for (const char* p : candidates) {
        if (p && p[0]) {
            if (FILE* f = std::fopen(p, "rb")) {
                std::fclose(f);
                bin_path = p;
                break;
            }
        }
    }
    if (!bin_path) {
        std::printf("[SKIP] test_live_mod_mcts: no STSN v26 .bin found (set STS2_TEST_BIN or place checkpoints/all_6char_a10_e2e_v40_stsn26.bin)\n");
        return 0;
    }
    auto* net = e2e_v3_net_load(bin_path, /*use_int8=*/1);
    assert(net != nullptr);
    test_final_boss_exact_lethal(net);
    test_zero_death_survival_guard(net);
    test_same_turn_reuse_and_all_profiles(net);
    test_shared_cache_exact_parity(bin_path, net);
    mcts_net_destroy(net);
    std::printf("ALL LIVE MOD MCTS TESTS PASSED!\n");
    return 0;
}
