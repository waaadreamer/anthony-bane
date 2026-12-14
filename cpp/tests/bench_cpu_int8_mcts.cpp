#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "sts2/core/state.hpp"
#include "sts2/sim/run_engine.hpp"

extern "C" {
struct NativeCombatNetHandle;
NativeCombatNetHandle* e2e_v3_net_load(const char* bin_path, int32_t use_int8);
void mcts_net_destroy(NativeCombatNetHandle* h);
void e2e_v3_net_cache_stats(NativeCombatNetHandle* h, uint64_t* out_hits, uint64_t* out_misses);
void* mcts_create(int32_t num_worlds, float c_puct, float gamma, int32_t profile);
void mcts_set_profile(void* ptr, int32_t profile);
void mcts_destroy(void* ptr);
int32_t e2e_v2_eval_run_state(
    const sts2::RunState* r, NativeCombatNetHandle* net_h,
    int32_t* out_best_env_act, int32_t* out_best_sem_type, int32_t* out_num_cands,
    int32_t* out_cand_env_acts_64, int32_t* out_cand_sem_types_64,
    float* out_cand_probs_64, float* out_cand_logits_64,
    float* out_v_win, float* out_v_mile, float* out_v_combat);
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

int main(int argc, char** argv) {
    const char* bin_path = (argc > 1)
        ? argv[1]
        : "/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/e2e_v41_stage8_v115_eval/release/all_6char_a10_e2e_v41_soup_a055_stsn26.bin";
    const int n_worlds = (argc > 2) ? std::atoi(argv[2]) : 8;
    const int n_sims   = (argc > 3) ? std::atoi(argv[3]) : 16;
    const int profile  = (argc > 4) ? std::atoi(argv[4]) : 0;
    const int early_st = (argc > 5) ? std::atoi(argv[5]) : 1;

    auto* net = e2e_v3_net_load(bin_path, /*use_int8=*/1);
    if (!net) {
        std::fprintf(stderr, "Failed to load INT8 bin: %s\n", bin_path);
        return 1;
    }
    void* pool = mcts_create(n_worlds, 1.0f, 0.9995f, profile);

    const sts2::CharacterId chars[6] = {
        sts2::CHAR_IRONCLAD, sts2::CHAR_SILENT, sts2::CHAR_FOOL,
        sts2::CHAR_NECROBINDER, sts2::CHAR_REGENT, sts2::CHAR_DEFECT
    };

    int total_cbt_decs = 0;
    int total_searched = 0;
    int total_turns = 0;
    int64_t total_sims = 0;
    std::vector<double> dec_ms;
    std::vector<double> srch_ms;
    double sum_ms = 0.0;

    // Play 6 real combats (1 per character, advancing through macro to combat #1 + combat #2 -> ~12 combats total!)
    for (int ci = 0; ci < 6; ++ci) {
        sts2::RunState r{};
        sts2::run_reset(r, 12100001ULL + static_cast<uint64_t>(ci) * 1000003ULL, 10, 0.0f, chars[ci], true);
        int combats_done = 0;
        int steps = 0;
        uint8_t prev_turn = 255;
        while (!r.done && combats_done < 2 && steps++ < 200) {
            if (r.phase == sts2::PHASE_COMBAT && !r.combat.done) {
                if (r.combat.player.turn_num != prev_turn) {
                    total_turns++;
                    prev_turn = r.combat.player.turn_num;
                }
                int32_t sims_run = 0;
                float vw = 0.5f, vc = 0.5f;
                auto t0 = std::chrono::steady_clock::now();
                int32_t act = e2e_v2_combat_search_mcts(
                    pool, &r, net, n_sims, 424242ULL + static_cast<uint64_t>(steps * 97 + ci * 1009),
                    /*enable_early_stop=*/early_st, nullptr, nullptr, &sims_run, &vw, &vc);
                auto t1 = std::chrono::steady_clock::now();
                double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
                total_cbt_decs++;
                total_sims += sims_run;
                dec_ms.push_back(ms);
                sum_ms += ms;
                if (sims_run > 1) {
                    total_searched++;
                    srch_ms.push_back(ms);
                }
                auto sres = sts2::run_step_ext(r, act);
                if (sres.combat_ended) {
                    combats_done++;
                    prev_turn = 255;
                }
            } else {
                int32_t best_act = 0, sem = 0, nc = 0;
                e2e_v2_eval_run_state(&r, net, &best_act, &sem, &nc, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
                sts2::run_step_ext(r, best_act);
            }
        }
    }

    std::sort(dec_ms.begin(), dec_ms.end());
    std::sort(srch_ms.begin(), srch_ms.end());
    auto pct = [](const std::vector<double>& v, double p) -> double {
        if (v.empty()) return 0.0;
        size_t i = static_cast<size_t>(p * static_cast<double>(v.size() - 1));
        return v[i];
    };
    double srch_sum = 0.0;
    for (double x : srch_ms) srch_sum += x;

    uint64_t c_hits = 0, c_misses = 0;
    e2e_v3_net_cache_stats(net, &c_hits, &c_misses);
    std::printf(
        "[CPU INT8 LIVE BENCH | W=%d S=%d prof=%d es=%d] combats=12 turns=%d decs=%d searched=%d (%.1f%%) | "
        "avg_ms/dec=%.1f p50=%.1f p95=%.1f | avg_ms/searched=%.1f p95=%.1f | avg_ms/turn=%.1f | avg_sims/dec=%.1f | "
        "cache=%llu/%llu (%.1f%% hit)\n",
        n_worlds, n_sims, profile, early_st, total_turns, total_cbt_decs, total_searched,
        100.0 * total_searched / std::max(1, total_cbt_decs),
        sum_ms / std::max(1, total_cbt_decs), pct(dec_ms, 0.50), pct(dec_ms, 0.95),
        srch_ms.empty() ? 0.0 : (srch_sum / srch_ms.size()), pct(srch_ms, 0.95),
        sum_ms / std::max(1, total_turns),
        static_cast<double>(total_sims) / std::max(1, total_cbt_decs),
        (unsigned long long)c_hits, (unsigned long long)(c_hits + c_misses),
        (c_hits + c_misses) ? (100.0 * static_cast<double>(c_hits) / static_cast<double>(c_hits + c_misses)) : 0.0);

    mcts_destroy(pool);
    mcts_net_destroy(net);
    return 0;
}
