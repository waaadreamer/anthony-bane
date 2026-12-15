#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
#include "sts2/core/thread_pool.hpp"
#include "sts2/obs/coop_obs_encoder.hpp"

namespace sts2 {

struct CoopObsBatchPtrs {
    float*   globals_2p;        // (N, 2, 160)
    float*   relic_bits_2p;     // (N, 2, 208)
    float*   player_2p_ctx;     // (N, 2, 8)
    float*   shared_2p_ctx;     // (N, 8)
    int32_t* act_types;         // (N, 67)
    int32_t* act_eids;          // (N, 67)
    float*   act_feats;         // (N, 67, 24)
    uint8_t* act_owners;        // (N, 67)
    int32_t* deck_eids_2p;      // (N, 2, 48)
    uint8_t* deck_counts_2p;    // (N, 2, 48, 3)
    uint8_t* deck_meta_2p;      // (N, 2, 48, 2)
    int32_t* relic_eids_2p;     // (N, 2, 40)
    int16_t* p_pwr_ids_2p;      // (N, 2, 20)
    int16_t* p_pwr_amts_2p;     // (N, 2, 20)
    uint8_t* e_pwr_tok;         // (N, 6)
    int16_t* e_pwr_ids;         // (N, 6, 20)
    int16_t* e_pwr_amts;        // (N, 6, 20)
    uint8_t* cand_mask;         // (N, 128)
    int16_t* cand_src_tok;      // (N, 128)
    int16_t* cand_dst_tok;      // (N, 128)
    int16_t* cand_sem_type;     // (N, 128)
    float*   cand_feats;        // (N, 128, 32)
    int32_t* cand_env_act_id;   // (N, 128)
    uint8_t* cand_owners;       // (N, 128)
    uint8_t* is_macro;          // (N,)
    float*   priv_globals;      // (N, 32) or nullptr
    int32_t* priv_tok_types;    // (N, 32) or nullptr
    int32_t* priv_tok_eids;     // (N, 32) or nullptr
    float*   priv_tok_feats;    // (N, 32, 12) or nullptr
};

struct CoopVecEnv {
    int num_envs = 0;
    uint8_t ascension = 10;
    int8_t  fixed_pair_idx = -1; // -1 = sample uniformly across all 21 unordered pairs C(7,5)=21; 0..20 = fixed pair
    uint64_t next_seed = 1;
    std::vector<CoopRunState> runs;
    std::vector<uint8_t> pair_indices;
    std::vector<uint64_t> reset_seeds_buf;

    CoopVecEnv(int n, uint64_t base_seed, uint8_t asc = 10, int8_t pair_idx = -1)
        : num_envs(std::max(1, n)), ascension(asc), fixed_pair_idx(pair_idx),
          next_seed(base_seed ? base_seed : 1ULL),
          runs(static_cast<size_t>(std::max(1, n))),
          pair_indices(static_cast<size_t>(std::max(1, n)), 0),
          reset_seeds_buf(static_cast<size_t>(std::max(1, n)), 0)
    {}

    inline void reset_one(int i, uint64_t seed) noexcept {
        uint8_t pidx = (fixed_pair_idx >= 0 && fixed_pair_idx < kNumCoopCharPairs)
            ? static_cast<uint8_t>(fixed_pair_idx)
            : static_cast<uint8_t>(seed % kNumCoopCharPairs);
        pair_indices[static_cast<size_t>(i)] = pidx;
        uint8_t c0 = kCoop21CharPairs[pidx][0];
        uint8_t c1 = kCoop21CharPairs[pidx][1];
        // Randomize P0/P1 slot assignment for non-mirror pairs (even though STSN-2P is strictly equivariant!)
        if (c0 != c1 && ((seed >> 17) & 1ULL)) std::swap(c0, c1);
        coop_run_init(runs[static_cast<size_t>(i)], seed, c0, c1, ascension);
    }

    inline void encode_one(int i, const CoopObsBatchPtrs& o) const noexcept {
        const size_t idx = static_cast<size_t>(i);
        encode_coop_obs(
            runs[idx],
            o.globals_2p + idx * 2 * OBS_GLOBAL_F,
            o.relic_bits_2p + idx * 2 * OBS_RELIC_BITS,
            o.player_2p_ctx + idx * 2 * COOP_PLAYER_CTX_F,
            o.shared_2p_ctx + idx * COOP_SHARED_CTX_F,
            o.act_types + idx * COOP_MAX_ACTIVE,
            o.act_eids + idx * COOP_MAX_ACTIVE,
            o.act_feats + idx * COOP_MAX_ACTIVE * OBS_TOKEN_F,
            o.act_owners + idx * COOP_MAX_ACTIVE,
            o.deck_eids_2p + idx * 2 * OBS_MAX_DECK_BAG,
            o.deck_counts_2p + idx * 2 * OBS_MAX_DECK_BAG * 3,
            o.deck_meta_2p + idx * 2 * OBS_MAX_DECK_BAG * 2,
            o.relic_eids_2p + idx * 2 * OBS_MAX_RELIC_BAG,
            o.p_pwr_ids_2p + idx * 2 * OBS_MAX_POWERS,
            o.p_pwr_amts_2p + idx * 2 * OBS_MAX_POWERS,
            o.e_pwr_tok + idx * OBS_MAX_ENEMIES,
            o.e_pwr_ids + idx * OBS_MAX_ENEMIES * OBS_MAX_POWERS,
            o.e_pwr_amts + idx * OBS_MAX_ENEMIES * OBS_MAX_POWERS,
            o.cand_mask + idx * COOP_MAX_CANDS,
            o.cand_src_tok + idx * COOP_MAX_CANDS,
            o.cand_dst_tok + idx * COOP_MAX_CANDS,
            o.cand_sem_type + idx * COOP_MAX_CANDS,
            o.cand_feats + idx * COOP_MAX_CANDS * COOP_CAND_F,
            o.cand_env_act_id + idx * COOP_MAX_CANDS,
            o.cand_owners + idx * COOP_MAX_CANDS,
            o.is_macro + idx,
            o.priv_globals ? (o.priv_globals + idx * PRIV_GLOBAL_F) : nullptr,
            o.priv_tok_types ? (o.priv_tok_types + idx * COOP_PRIV_MAX_TOKENS) : nullptr,
            o.priv_tok_eids ? (o.priv_tok_eids + idx * COOP_PRIV_MAX_TOKENS) : nullptr,
            o.priv_tok_feats ? (o.priv_tok_feats + idx * COOP_PRIV_MAX_TOKENS * PRIV_TOK_F) : nullptr
        );
    }

    inline void reset_all(FastThreadPool& pool, const CoopObsBatchPtrs& o) noexcept {
        std::vector<uint64_t> seeds(static_cast<size_t>(num_envs));
        for (int i = 0; i < num_envs; ++i) {
            seeds[static_cast<size_t>(i)] = next_seed;
            next_seed = next_seed * 6364136223846793005ULL + 1442695040888963407ULL;
        }
        pool.parallel_for(num_envs, 1, [&](int s, int e) {
            for (int i = s; i < e; ++i) {
                reset_one(i, seeds[static_cast<size_t>(i)]);
                encode_one(i, o);
            }
        });
    }

    inline void step_all(
        FastThreadPool& pool,
        const int32_t* joint_actions,
        float* out_rew_win,
        float* out_rew_mile,
        float* out_rew_combat,
        uint8_t* out_done,
        uint8_t* out_won,
        uint8_t* out_combat_ended,
        float* out_post_hp0,
        float* out_post_hp1,
        uint8_t* out_floor,
        uint8_t* out_act,
        const CoopObsBatchPtrs& o,
        bool auto_reset = true) noexcept
    {
        for (int i = 0; i < num_envs; ++i) {
            reset_seeds_buf[static_cast<size_t>(i)] = next_seed;
            next_seed = next_seed * 6364136223846793005ULL + 1442695040888963407ULL;
        }
        pool.parallel_for(num_envs, 1, [&](int s, int e) {
            for (int i = s; i < e; ++i) {
            const size_t idx = static_cast<size_t>(i);
            CoopRunState& cr = runs[idx];
            const bool prev_done = (cr.done != 0);
            if (prev_done) {
                // P0-6 FIX: already-finished env with auto_reset==false emits 0 rewards without re-stepping!
                if (auto_reset) {
                    reset_one(i, reset_seeds_buf[idx]);
                }
                out_rew_win[i] = 0.0f;
                out_rew_mile[i] = 0.0f;
                out_rew_combat[i] = 0.0f;
                out_done[i] = cr.done;
                out_won[i] = cr.won;
                out_combat_ended[i] = 0;
                out_post_hp0[i] = std::clamp(static_cast<float>(cr.p[0].hp) / static_cast<float>(std::max<int16_t>(1, cr.p[0].max_hp)), 0.0f, 1.0f);
                out_post_hp1[i] = std::clamp(static_cast<float>(cr.p[1].hp) / static_cast<float>(std::max<int16_t>(1, cr.p[1].max_hp)), 0.0f, 1.0f);
                out_floor[i] = cr.p[0].floor;
                out_act[i] = cr.p[0].act;
                encode_one(i, o);
                continue;
            }

            const uint8_t prev_floor = cr.p[0].floor;
            const uint8_t prev_act = cr.p[0].act;
            const float prev_hp_mean = 0.5f * (
                static_cast<float>(cr.p[0].hp) / static_cast<float>(std::max<int16_t>(1, cr.p[0].max_hp)) +
                static_cast<float>(cr.p[1].hp) / static_cast<float>(std::max<int16_t>(1, cr.p[1].max_hp)));

            bool ok = coop_run_step(cr, joint_actions[i]);
            if (!ok && !cr.done) {
                // P0-6 FIX: encode current state directly into `o` before reading fallback legal action (safe for double-buffered `o`)!
                encode_one(i, o);
                int32_t fallback_act = o.cand_env_act_id[idx * COOP_MAX_CANDS];
                coop_run_step(cr, fallback_act);
            }

            float r_win = 0.0f;
            float r_mile = 0.0f;
            float r_cbt = 0.0f;
            uint8_t cbt_ended = cr.last_combat_ended;
            float hp0_f = std::clamp(static_cast<float>(cr.p[0].hp) / static_cast<float>(std::max<int16_t>(1, cr.p[0].max_hp)), 0.0f, 1.0f);
            float hp1_f = std::clamp(static_cast<float>(cr.p[1].hp) / static_cast<float>(std::max<int16_t>(1, cr.p[1].max_hp)), 0.0f, 1.0f);

            // P0-1 & P1-10 FIX: drive combat boundary, rewards & post-combat HP from explicit cr.last_combat_ended
            // (handles Act 3 Boss 1 -> Boss 2 even when Boss 2 auto-terminates on Turn 1 in the same step!)
            if (cr.last_combat_extra_boss_won) {
                r_mile += 0.55f;
            }
            if (cbt_ended) {
                if (!cr.last_combat_won) {
                    r_cbt = -1.0f;
                    hp0_f = 0.0f;
                    hp1_f = 0.0f;
                } else {
                    hp0_f = std::clamp(static_cast<float>(cr.last_combat_end_hp[0]) / static_cast<float>(std::max<int16_t>(1, cr.last_combat_end_max_hp[0])), 0.0f, 1.0f);
                    hp1_f = std::clamp(static_cast<float>(cr.last_combat_end_hp[1]) / static_cast<float>(std::max<int16_t>(1, cr.last_combat_end_max_hp[1])), 0.0f, 1.0f);
                    const float new_hp_mean = 0.5f * (hp0_f + hp1_f);
                    const bool dummy_timeout = (cr.p[0].combat.fled == 2);
                    r_cbt = dummy_timeout ? (0.5f * (new_hp_mean - prev_hp_mean)) : (0.5f + 0.5f * (new_hp_mean - prev_hp_mean));
                    // R2 P1-6 FIX: Scaled so even a 12-Elite A10 DoubleBoss win stays strictly below TwoHot mile_max = 8.0!
                    if (!dummy_timeout) {
                        if (cr.last_combat_room_type == MPT_ELITE) r_mile += 0.18f;
                        else if (cr.last_combat_room_type == MPT_BOSS) r_mile += 0.55f;
                        else r_mile += 0.05f;
                    }
                }
            }
            // P1-10 FIX: Match 1P vec_env.hpp -0.1f wasteful OOC potion discard penalty on V_mile!
            if (cr.last_ooc_potion_discarded) {
                r_mile -= 0.1f;
            }
            if (cr.p[0].floor > prev_floor) {
                r_mile += 0.020f * static_cast<float>(cr.p[0].floor - prev_floor);
            }
            if (cr.p[0].act > prev_act) {
                r_mile += 0.25f;
            }
            if (cr.done) {
                // Exact Bernoulli {0.0, 1.0} target matching V_win = sigmoid(logit) & 1P run_engine.hpp!
                r_win = cr.won ? 1.0f : 0.0f;
                if (cr.won) r_mile += 0.85f;
                else r_mile -= 0.5f;
            }

            out_rew_win[i] = r_win;
            out_rew_mile[i] = r_mile;
            out_rew_combat[i] = r_cbt;
            out_done[i] = cr.done;
            out_won[i] = cr.won;
            out_combat_ended[i] = cbt_ended;
            out_post_hp0[i] = hp0_f;
            out_post_hp1[i] = hp1_f;
            out_floor[i] = cr.p[0].floor;
            out_act[i] = cr.p[0].act;

            if (cr.done && auto_reset) {
                reset_one(i, reset_seeds_buf[idx]);
            }
            encode_one(i, o);
            }
        });
    }
};

} // namespace sts2
