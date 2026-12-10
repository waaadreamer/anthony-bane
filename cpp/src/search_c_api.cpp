#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
#include "sts2/env/vec_env.hpp"
#include "sts2/search/mcts_tree.hpp"

#ifdef _WIN32
  #define STS2_API __declspec(dllexport)
#else
  #define STS2_API __attribute__((visibility("default")))
#endif

using namespace sts2;
using namespace sts2::search;

namespace {
inline uint8_t resolve_s3_character(uint8_t mode, uint64_t sd) noexcept {
    if (mode == 1) return CHAR_SILENT;
    if (mode == 2) return (sd & 1ULL) ? CHAR_SILENT : CHAR_IRONCLAD;
    if (mode == 3) return CHAR_FOOL;
    if (mode == 4) return static_cast<uint8_t>(sd % 6ULL);
    if (mode == 5) return CHAR_NECROBINDER;
    if (mode == 6) return CHAR_REGENT;
    if (mode == 7) return CHAR_DEFECT;
    return CHAR_IRONCLAD;
}
} // namespace

extern "C" {

STS2_API int32_t s3_sizeof_run_state() {
    return static_cast<int32_t>(sizeof(RunState));
}

STS2_API void s3_get_schema_dims(int32_t* out20) {
    if (!out20) return;
    out20[0]  = OBS_GLOBAL_F;
    out20[1]  = OBS_GLOBAL_TOKENS;
    out20[2]  = OBS_POOLED_SLOTS;
    out20[3]  = OBS_MAX_ACTIVE;
    out20[4]  = OBS_SEQ_LEN;
    out20[5]  = OBS_TOKEN_F;
    out20[6]  = OBS_RELIC_BITS;
    out20[7]  = OBS_MAX_DECK_BAG;
    out20[8]  = OBS_MAX_RELIC_BAG;
    out20[9]  = OBS_MAX_POWERS;
    out20[10] = OBS_MAX_ENEMIES;
    out20[11] = OBS_POWER_VOCAB;
    out20[12] = OBS_MAX_CANDS;
    out20[13] = OBS_CAND_F;
    out20[14] = OBS_ENTITY_VOCAB;
    out20[15] = OBS_TOKEN_TYPE_VOCAB;
    out20[16] = OBS_CAND_SEM_VOCAB;
    out20[17] = PRIV_GLOBAL_F;
    out20[18] = PRIV_MAX_TOKENS;
    out20[19] = PRIV_TOK_F;
}

STS2_API SearchVecEnvV3* s3_vec_create(int32_t n_envs, uint64_t base_seed, int32_t ascension) {
    auto* v = new SearchVecEnvV3();
    const size_t n = static_cast<size_t>(std::max<int32_t>(1, n_envs));
    v->envs.resize(n);
    v->seeds.resize(n);
    v->cur_cand_env_acts.assign(n * OBS_MAX_CANDS, 0);
    v->cur_cand_masks.assign(n * OBS_MAX_CANDS, 0);
    v->cur_num_legal.assign(n, 0);
    v->combat_start_snaps.resize(n);
    v->combat_start_valid.assign(n, 0);
    v->combat_start_act.assign(n, 1);
    v->combat_start_rk.assign(n, 0);
    v->combat_start_bs.assign(n, 0);
    v->combat_start_enc.assign(n, 0);
    v->combat_start_floor.assign(n, 0);
    v->fail_staged.assign(n, 0);
    v->ascension = static_cast<uint8_t>(std::clamp(ascension, 0, 10));

    uint64_t s = base_seed;
    for (int i = 0; i < n_envs; ++i) v->seeds[i] = Rng::splitmix64(s);

    get_search_v3_pool().parallel_for(n_envs, 32, [&](int s0, int e0) {
        for (int i = s0; i < e0; ++i) {
            run_reset(v->envs[i], Rng::splitmix64(v->seeds[i]), v->ascension, 0.0f);
            v->combat_start_valid[i] = 0;
            v->fail_staged[i] = 0;
        }
    });
    return v;
}

STS2_API void s3_vec_destroy(SearchVecEnvV3* v) {
    delete v;
}

STS2_API void s3_vec_reset_all(SearchVecEnvV3* v, uint64_t base_seed) {
    if (!v) return;
    const int n = static_cast<int>(v->envs.size());
    v->failed_combats.clear();
    uint64_t s = base_seed;
    for (int i = 0; i < n; ++i) v->seeds[i] = Rng::splitmix64(s);
    get_search_v3_pool().parallel_for(n, 32, [&](int s0, int e0) {
        for (int i = s0; i < e0; ++i) {
            const uint64_t rseed = Rng::splitmix64(v->seeds[i]);
            run_reset(v->envs[i], rseed, v->ascension, 0.0f, resolve_s3_character(v->character_mode, rseed), v->allow_cross_class != 0);
            v->combat_start_valid[i] = 0;
            v->fail_staged[i] = 0;
        }
    });
}

STS2_API void s3_vec_set_character(SearchVecEnvV3* v, int32_t character_mode) {
    if (!v) return;
    v->character_mode = static_cast<uint8_t>(std::clamp(character_mode, 0, 7));
    const int n = static_cast<int>(v->envs.size());
    v->failed_combats.clear();
    get_search_v3_pool().parallel_for(n, 32, [&](int s0, int e0) {
        for (int i = s0; i < e0; ++i) {
            const uint64_t rseed = Rng::splitmix64(v->seeds[i]);
            run_reset(v->envs[i], rseed, v->ascension, 0.0f, resolve_s3_character(v->character_mode, rseed), v->allow_cross_class != 0);
            v->combat_start_valid[i] = 0;
            v->fail_staged[i] = 0;
        }
    });
}

STS2_API void s3_vec_set_fail_harvest(SearchVecEnvV3* v, int32_t enable) {
    if (!v) return;
    v->enable_fail_harvest = enable ? 1 : 0;
    if (enable) v->failed_combats.clear();
}

STS2_API void s3_vec_set_map_dag_v32(SearchVecEnvV3* v, int32_t enable) {
    if (!v) return;
    v->map_dag_v32 = enable ? 1 : 0;
}

STS2_API void s3_vec_set_allow_cross_class(SearchVecEnvV3* v, int32_t enable) {
    if (!v) return;
    v->allow_cross_class = enable ? 1 : 0;
}

// Strict No-S/L public root observation encoding (NEVER emits priv_* for true world!)
STS2_API void s3_vec_get_obs_subset(
    SearchVecEnvV3* v,
    const int32_t* env_ids,
    int32_t count,
    float* globals, float* relic_bits,
    int32_t* act_types, int32_t* act_eids, float* act_feats,
    int32_t* deck_eids, uint8_t* deck_counts, uint8_t* deck_meta,
    int32_t* relic_eids,
    int16_t* p_pwr_ids, int16_t* p_pwr_amts,
    uint8_t* e_pwr_tok, int16_t* e_pwr_ids, int16_t* e_pwr_amts,
    uint8_t* cand_mask, int16_t* cand_src, int16_t* cand_dst, int16_t* cand_sem, float* cand_feats,
    uint8_t* is_macro,
    uint8_t* out_num_legal,
    uint8_t* out_act,
    uint8_t* out_room_kind,
    uint8_t* out_boss_stage,
    int16_t* out_hp,
    int16_t* out_max_hp)
{
    if (!v || count <= 0) return;
    get_search_v3_pool().parallel_for(count, 32, [&](int s0, int e0) {
        for (int k = s0; k < e0; ++k) {
            const int i = env_ids ? env_ids[k] : k;
            const RunState& r = v->envs[i];
            const size_t sk = static_cast<size_t>(k);
            const size_t base_c_out = sk * OBS_MAX_CANDS;
            const size_t base_c_env = static_cast<size_t>(i) * OBS_MAX_CANDS;

            uint8_t* cm_ptr = cand_mask + base_c_out;
            int32_t* env_act_ptr = v->cur_cand_env_acts.data() + base_c_env;
            encode_obs(
                r,
                globals     + sk * OBS_GLOBAL_F,
                relic_bits  + sk * OBS_RELIC_BITS,
                act_types   + sk * OBS_MAX_ACTIVE,
                act_eids    + sk * OBS_MAX_ACTIVE,
                act_feats   + sk * OBS_MAX_ACTIVE * OBS_TOKEN_F,
                deck_eids   + sk * OBS_MAX_DECK_BAG,
                deck_counts + sk * OBS_MAX_DECK_BAG * 3,
                deck_meta   + sk * OBS_MAX_DECK_BAG * 2,
                relic_eids  + sk * OBS_MAX_RELIC_BAG,
                p_pwr_ids   + sk * OBS_MAX_POWERS,
                p_pwr_amts  + sk * OBS_MAX_POWERS,
                e_pwr_tok   + sk * OBS_MAX_ENEMIES,
                e_pwr_ids   + sk * OBS_MAX_ENEMIES * OBS_MAX_POWERS,
                e_pwr_amts  + sk * OBS_MAX_ENEMIES * OBS_MAX_POWERS,
                cm_ptr,
                cand_src    + base_c_out,
                cand_dst    + base_c_out,
                cand_sem    + base_c_out,
                cand_feats  + base_c_out * OBS_CAND_F,
                env_act_ptr,
                is_macro    + sk,
                nullptr, nullptr, nullptr, nullptr,
                v->map_dag_v32 != 0
            );

            std::memcpy(v->cur_cand_masks.data() + base_c_env, cm_ptr, OBS_MAX_CANDS);
            uint8_t nleg = 0;
            for (int c = 0; c < OBS_MAX_CANDS; ++c) nleg += cm_ptr[c] ? 1 : 0;
            v->cur_num_legal[i] = nleg;
            if (out_num_legal)  out_num_legal[k]  = nleg;
            if (out_act)        out_act[k]        = r.act;
            if (out_room_kind)  out_room_kind[k]  = room_kind_of(r);
            if (out_boss_stage) out_boss_stage[k] = r.boss_stage;
            if (out_hp)         out_hp[k]         = (r.phase == PHASE_COMBAT) ? r.combat.player.hp : r.hp;
            if (out_max_hp)     out_max_hp[k]     = (r.phase == PHASE_COMBAT) ? r.combat.player.max_hp : r.max_hp;
        }
    });
}

STS2_API void s3_vec_step_subset(
    SearchVecEnvV3* v,
    const int32_t* env_ids,
    const int32_t* cand_indices,
    int32_t count,
    uint8_t* out_done,
    uint8_t* out_won,
    uint8_t* out_combat_ended,
    uint8_t* out_combat_won,
    uint8_t* out_ep_act,
    uint8_t* out_ep_floor,
    uint8_t* out_boss_stage,
    uint8_t* out_room_kind,
    int16_t* out_hp)
{
    if (!v || count <= 0) return;

    get_search_v3_pool().parallel_for(count, 32, [&](int s0, int e0) {
        for (int k = s0; k < e0; ++k) {
            const int i = env_ids ? env_ids[k] : k;
            RunState& r = v->envs[i];
            v->fail_staged[i] = 0;

            if (r.done) {
                if (out_done)         out_done[k]         = r.done;
                if (out_won)          out_won[k]          = r.won;
                if (out_combat_ended) out_combat_ended[k] = 0;
                if (out_combat_won)   out_combat_won[k]   = 0;
                if (out_ep_act)       out_ep_act[k]       = r.max_act_reached;
                if (out_ep_floor)     out_ep_floor[k]     = r.floor;
                if (out_boss_stage)   out_boss_stage[k]   = r.boss_stage;
                if (out_room_kind)    out_room_kind[k]    = room_kind_of(r);
                if (out_hp)           out_hp[k]           = r.hp;
                continue;
            }

            const size_t base_c = static_cast<size_t>(i) * OBS_MAX_CANDS;
            int c = std::clamp(cand_indices[k], 0, OBS_MAX_CANDS - 1);
            if (!v->cur_cand_masks[base_c + c]) {
                c = 0;
                for (int j = 0; j < OBS_MAX_CANDS; ++j) {
                    if (v->cur_cand_masks[base_c + j]) { c = j; break; }
                }
            }
            const int32_t env_act = v->cur_cand_env_acts[base_c + c];

            const uint8_t prev_phase = r.phase;
            const uint8_t prev_bs = r.boss_stage;

            const StepResult sres = run_step_ext(r, env_act);

            if (v->enable_fail_harvest && !r.done && r.phase == PHASE_COMBAT) {
                const bool entered_new_combat =
                    (prev_phase != PHASE_COMBAT) ||
                    (sres.combat_ended && r.boss_stage != prev_bs);
                if (entered_new_combat) {
                    v->combat_start_snaps[i] = r;
                    v->combat_start_valid[i] = 1;
                    v->combat_start_act[i]   = r.act;
                    v->combat_start_rk[i]    = room_kind_of(r);
                    v->combat_start_bs[i]    = r.boss_stage;
                    v->combat_start_enc[i]   = r.combat.extracted_enc_idx;
                    v->combat_start_floor[i] = r.floor;
                }
            }

            if (v->enable_fail_harvest && r.done && !r.won && prev_phase == PHASE_COMBAT && v->combat_start_valid[i]) {
                v->fail_staged[i] = 1;
            }

            if (out_done)         out_done[k]         = r.done;
            if (out_won)          out_won[k]          = r.won;
            if (out_combat_ended) out_combat_ended[k] = sres.combat_ended;
            if (out_combat_won)   out_combat_won[k]   = sres.combat_won;
            if (out_ep_act)       out_ep_act[k]       = r.max_act_reached;
            if (out_ep_floor)     out_ep_floor[k]     = r.floor;
            if (out_boss_stage)   out_boss_stage[k]   = r.boss_stage;
            if (out_room_kind)    out_room_kind[k]    = room_kind_of(r);
            if (out_hp)           out_hp[k]           = (r.phase == PHASE_COMBAT) ? r.combat.player.hp : r.hp;
        }
    });

    if (v->enable_fail_harvest) {
        for (int k = 0; k < count; ++k) {
            const int i = env_ids ? env_ids[k] : k;
            if (v->fail_staged[i]) {
                FailedCombatSnapV3 snap{};
                snap.state = v->combat_start_snaps[i];
                snap.orig_env_idx = i;
                snap.act = v->combat_start_act[i];
                snap.room_kind = v->combat_start_rk[i];
                snap.boss_stage = v->combat_start_bs[i];
                snap.enc_idx = v->combat_start_enc[i];
                snap.floor = v->combat_start_floor[i];
                v->failed_combats.push_back(snap);
                v->fail_staged[i] = 0;
            }
        }
    }
}

STS2_API int32_t s3_vec_get_fail_count(SearchVecEnvV3* v) {
    return v ? static_cast<int32_t>(v->failed_combats.size()) : 0;
}

STS2_API void s3_vec_get_fail_meta(
    SearchVecEnvV3* v,
    int32_t* out_orig_env,
    uint8_t* out_act,
    uint8_t* out_rk,
    uint8_t* out_bs,
    uint8_t* out_enc,
    uint8_t* out_floor)
{
    if (!v) return;
    const int n = static_cast<int>(v->failed_combats.size());
    for (int i = 0; i < n; ++i) {
        const auto& f = v->failed_combats[i];
        if (out_orig_env) out_orig_env[i] = f.orig_env_idx;
        if (out_act)      out_act[i]      = f.act;
        if (out_rk)       out_rk[i]       = f.room_kind;
        if (out_bs)       out_bs[i]       = f.boss_stage;
        if (out_enc)      out_enc[i]      = f.enc_idx;
        if (out_floor)    out_floor[i]    = f.floor;
    }
}

STS2_API void s3_vec_load_fails_into(
    SearchVecEnvV3* src_v,
    SearchVecEnvV3* dst_v,
    const int32_t* fail_indices,
    int32_t count,
    uint64_t reseed_offset)
{
    if (!src_v || !dst_v || count <= 0) return;
    const int n_fails = static_cast<int>(src_v->failed_combats.size());
    const int n_dst = static_cast<int>(dst_v->envs.size());
    const int k_max = std::min(count, n_dst);
    for (int k = 0; k < k_max; ++k) {
        int fi = fail_indices ? fail_indices[k] : k;
        if (fi < 0 || fi >= n_fails) continue;
        const RunState& snap = src_v->failed_combats[fi].state;
        if (reseed_offset == 0) {
            std::memcpy(&dst_v->envs[k], &snap, sizeof(RunState));
        } else {
            uint64_t sd = reseed_offset ^ (static_cast<uint64_t>(fi + 1) * 0x9E3779B97F4A7C15ULL);
            run_clone_determinized_strict_v3(snap, dst_v->envs[k], sd);
        }
        dst_v->combat_start_valid[k] = 0;
        dst_v->fail_staged[k] = 0;
    }
}

// ============================================================================
// Batched C++20 Hybrid PIMC-MCTS + Zobrist DAG TT + Lethal + LoopFF + TurnBeam API (E2E v3)
// ============================================================================

STS2_API void s3_search_configure(
    SearchVecEnvV3* v,
    int32_t n_worlds,
    int32_t max_sims_per_world,
    float   c_puct,
    float   fpu_reduction,
    float   fpu_root_reduction,
    float   q_scale_floor,
    int32_t use_q_norm,
    float   prior_temp,
    float   w_mile,
    float   w_hp,
    float   gamma_turn,
    int32_t select_mode,
    float   select_param)
{
    if (!v) return;
    v->scfg.n_worlds           = std::clamp<int32_t>(n_worlds, 1, 64);
    v->scfg.max_sims_per_world = std::clamp<int32_t>(max_sims_per_world, 1, 256);
    v->scfg.c_puct             = std::max<float>(0.01f, c_puct);
    v->scfg.fpu_reduction      = std::max<float>(0.0f, fpu_reduction);
    v->scfg.fpu_root_reduction = std::max<float>(0.0f, fpu_root_reduction);
    v->scfg.q_scale_floor      = std::max<float>(1e-4f, q_scale_floor);
    v->scfg.use_q_norm         = use_q_norm ? 1 : 0;
    v->scfg.prior_temp         = std::max<float>(0.05f, prior_temp);
    v->scfg.w_mile             = w_mile;
    v->scfg.w_hp               = w_hp;
    v->scfg.gamma_turn         = std::clamp<float>(gamma_turn, 0.9f, 1.0f);
    v->scfg.select_mode        = select_mode;
    v->scfg.select_param       = select_param;
}

STS2_API void s3_search_configure_hybrid(
    SearchVecEnvV3* v,
    int32_t use_tt,
    int32_t use_lethal,
    int32_t use_loop_ff,
    float   micro_tiebreak,
    int32_t use_turn_beam,
    int32_t lethal_max_nodes,
    int32_t turn_beam_width)
{
    if (!v) return;
    v->scfg.use_tt           = use_tt ? 1 : 0;
    v->scfg.use_lethal       = use_lethal ? 1 : 0;
    v->scfg.use_loop_ff      = use_loop_ff ? 1 : 0;
    v->scfg.micro_tiebreak   = std::max<float>(0.0f, micro_tiebreak);
    v->scfg.use_turn_beam    = use_turn_beam ? 1 : 0;
    v->scfg.lethal_max_nodes = std::clamp<int32_t>(lethal_max_nodes > 0 ? lethal_max_nodes : 384, 32, 2048);
    v->scfg.turn_beam_width  = std::clamp<int32_t>(turn_beam_width > 0 ? turn_beam_width : 8, 2, TurnBeamEnvSlotV3::MAX_TB_CANDS);
}

STS2_API void s3_search_configure_hp_tiebreak(
    SearchVecEnvV3* v,
    float hp_tiebreak_band,
    float hp_tiebreak_margin,
    float hp_tiebreak_min_v)
{
    if (!v) return;
    v->scfg.hp_tiebreak_band   = std::max<float>(0.0f, hp_tiebreak_band);
    v->scfg.hp_tiebreak_margin = std::max<float>(0.0f, hp_tiebreak_margin);
    v->scfg.hp_tiebreak_min_v  = std::clamp<float>(hp_tiebreak_min_v, 0.0f, 1.0f);
}

STS2_API void s3_search_reset_stats(SearchVecEnvV3* v) {
    if (!v) return;
    v->stat_tt_lookups = 0;
    v->stat_tt_hits = 0;
    v->stat_lethal_calls = 0;
    v->stat_lethal_hits = 0;
    v->stat_loop_ff_hits = 0;
    v->stat_turn_beam_calls = 0;
    v->stat_turn_beam_hits = 0;
    v->stat_hp_tiebreak_flips = 0;
}

STS2_API void s3_search_get_stats(SearchVecEnvV3* v, uint64_t* out8) {
    if (!v || !out8) return;
    out8[0] = v->stat_tt_lookups;
    out8[1] = v->stat_tt_hits;
    out8[2] = v->stat_lethal_calls;
    out8[3] = v->stat_lethal_hits;
    out8[4] = v->stat_loop_ff_hits;
    out8[5] = v->stat_turn_beam_calls;
    out8[6] = v->stat_turn_beam_hits;
    out8[7] = v->stat_hp_tiebreak_flips;
}

// Fast parallel Heal-Preserving Deterministic 1-Turn Exact Lethal Solver pre-pass (Strict No-S/L!)
STS2_API int32_t s3_solve_lethal_subset(
    SearchVecEnvV3* v,
    const int32_t* env_ids,
    int32_t count,
    int32_t* out_cand_indices,
    uint8_t* out_found)
{
    if (!v || count <= 0) return 0;
    const int32_t max_nodes = v->scfg.lethal_max_nodes;

    get_search_v3_pool().parallel_for(count, 16, [&](int s0, int e0) {
        for (int k = s0; k < e0; ++k) {
            const int env_i = env_ids ? env_ids[k] : k;
            const RunState& r = v->envs[env_i];
            int32_t chosen_c = -1;
            uint8_t found = 0;
            if (!r.done && r.phase == PHASE_COMBAT && !r.combat.done && r.combat.choice.mode == CHOICE_NONE) {
                const int32_t best_act = solve_deterministic_lethal_1turn(r, max_nodes, 12);
                if (best_act >= 1 && best_act <= 60) {
                    const size_t base_c = static_cast<size_t>(env_i) * OBS_MAX_CANDS;
                    const int c = find_cand_for_env_act(
                        v->cur_cand_masks.data() + base_c,
                        v->cur_cand_env_acts.data() + base_c,
                        best_act);
                    if (c >= 0) {
                        chosen_c = c;
                        found = 1;
                    }
                }
            }
            if (out_cand_indices) out_cand_indices[k] = chosen_c;
            if (out_found)        out_found[k]        = found;
        }
    });

    int32_t n_hits = 0;
    for (int k = 0; k < count; ++k) {
        if (out_found && out_found[k]) n_hits++;
    }
    v->stat_lethal_calls += static_cast<uint64_t>(count);
    v->stat_lethal_hits  += static_cast<uint64_t>(n_hits);
    return n_hits;
}

// Phase 1 of Bounded 1-Turn Zobrist Deterministic Beam Search (Strict No-S/L!)
STS2_API int32_t s3_turn_beam_select_leaves(
    SearchVecEnvV3* v,
    const int32_t* env_ids,
    int32_t count,
    const int32_t* greedy_cands,
    uint64_t step_seed,
    int32_t emit_leaf_priv,
    int32_t max_leaves,
    float* globals, float* relic_bits,
    int32_t* act_types, int32_t* act_eids, float* act_feats,
    int32_t* deck_eids, uint8_t* deck_counts, uint8_t* deck_meta,
    int32_t* relic_eids,
    int16_t* p_pwr_ids, int16_t* p_pwr_amts,
    uint8_t* e_pwr_tok, int16_t* e_pwr_ids, int16_t* e_pwr_amts,
    uint8_t* cand_mask, int16_t* cand_src, int16_t* cand_dst, int16_t* cand_sem, float* cand_feats,
    uint8_t* is_macro,
    float* priv_globals, int32_t* priv_tok_types, int32_t* priv_tok_eids, float* priv_tok_feats,
    uint8_t* out_is_combat_end,
    float* out_leaf_hp_frac,
    uint8_t* out_eligible)
{
    if (!v || count <= 0 || max_leaves <= 0) {
        if (v) v->active_n_tb = 0;
        return 0;
    }
    v->active_n_tb = count;
    v->ensure_tb_buffers(count, max_leaves);

    const int32_t w_beam = std::min<int32_t>(std::max<int32_t>(1, v->scfg.n_worlds), TurnBeamEnvSlotV3::MAX_TB_WORLDS);
    const int32_t bw = v->scfg.turn_beam_width;

    get_search_v3_pool().parallel_for(count, 16, [&](int s0, int e0) {
        for (int e = s0; e < e0; ++e) {
            const int32_t env_i = env_ids[e];
            const size_t base_c = static_cast<size_t>(env_i) * OBS_MAX_CANDS;
            build_turn_beam_for_env(
                v->envs[env_i],
                v->cur_cand_masks.data() + base_c,
                v->cur_cand_env_acts.data() + base_c,
                greedy_cands ? greedy_cands[e] : 0,
                bw,
                w_beam,
                step_seed,
                env_i,
                v->scfg,
                v->tb_slots[e]);
        }
    });

    // Serial deterministic leaf compaction with buffer cap enforcement
    int32_t batch_cnt = 0;
    int32_t n_elig = 0;
    for (int e = 0; e < count; ++e) {
        TurnBeamEnvSlotV3& sl = v->tb_slots[e];
        if (!sl.eligible) {
            if (out_eligible) out_eligible[e] = 0;
            continue;
        }
        int needed = 0;
        const int tot_cw = static_cast<int>(sl.num_cands) * static_cast<int>(sl.n_worlds);
        for (int cw = 0; cw < tot_cw; ++cw) needed += sl.eot_needs_nn[cw] ? 1 : 0;
        if (batch_cnt + needed > max_leaves) {
            sl.eligible = 0;
            if (out_eligible) out_eligible[e] = 0;
            continue;
        }
        if (out_eligible) out_eligible[e] = 1;
        n_elig++;
        for (int cw = 0; cw < tot_cw; ++cw) {
            if (sl.eot_needs_nn[cw]) {
                v->tb_leaf_slot[batch_cnt] = e;
                v->tb_leaf_cw[batch_cnt]   = cw;
                batch_cnt++;
            }
        }
    }
    v->stat_turn_beam_calls += static_cast<uint64_t>(count);
    v->stat_turn_beam_hits  += static_cast<uint64_t>(n_elig);

    const bool has_priv_ptrs = (emit_leaf_priv != 0 && priv_globals && priv_tok_types && priv_tok_eids && priv_tok_feats);
    if (batch_cnt > 0) {
        get_search_v3_pool().parallel_for(batch_cnt, 32, [&](int s0, int e0) {
            int32_t dummy_env_acts[OBS_MAX_CANDS];
            for (int b = s0; b < e0; ++b) {
                const TurnBeamEnvSlotV3& sl = v->tb_slots[v->tb_leaf_slot[b]];
                const int cw = v->tb_leaf_cw[b];
                const RunState& st = sl.eot_states[cw];
                const uint8_t is_ce = sl.eot_combat_end[cw];

                const size_t sb = static_cast<size_t>(b);
                const size_t base_c = sb * OBS_MAX_CANDS;
                const bool emit_p = has_priv_ptrs && (is_ce == 0);
                if (has_priv_ptrs && !emit_p) {
                    std::memset(priv_globals   + sb * PRIV_GLOBAL_F, 0, sizeof(float) * PRIV_GLOBAL_F);
                    std::memset(priv_tok_types + sb * PRIV_MAX_TOKENS, 0, sizeof(int32_t) * PRIV_MAX_TOKENS);
                    std::memset(priv_tok_eids  + sb * PRIV_MAX_TOKENS, 0, sizeof(int32_t) * PRIV_MAX_TOKENS);
                    std::memset(priv_tok_feats + sb * PRIV_MAX_TOKENS * PRIV_TOK_F, 0,
                                sizeof(float) * PRIV_MAX_TOKENS * PRIV_TOK_F);
                }
                encode_obs(
                    st,
                    globals     + sb * OBS_GLOBAL_F,
                    relic_bits  + sb * OBS_RELIC_BITS,
                    act_types   + sb * OBS_MAX_ACTIVE,
                    act_eids    + sb * OBS_MAX_ACTIVE,
                    act_feats   + sb * OBS_MAX_ACTIVE * OBS_TOKEN_F,
                    deck_eids   + sb * OBS_MAX_DECK_BAG,
                    deck_counts + sb * OBS_MAX_DECK_BAG * 3,
                    deck_meta   + sb * OBS_MAX_DECK_BAG * 2,
                    relic_eids  + sb * OBS_MAX_RELIC_BAG,
                    p_pwr_ids   + sb * OBS_MAX_POWERS,
                    p_pwr_amts  + sb * OBS_MAX_POWERS,
                    e_pwr_tok   + sb * OBS_MAX_ENEMIES,
                    e_pwr_ids   + sb * OBS_MAX_ENEMIES * OBS_MAX_POWERS,
                    e_pwr_amts  + sb * OBS_MAX_ENEMIES * OBS_MAX_POWERS,
                    cand_mask   + base_c,
                    cand_src    + base_c,
                    cand_dst    + base_c,
                    cand_sem    + base_c,
                    cand_feats  + base_c * OBS_CAND_F,
                    dummy_env_acts,
                    is_macro    + sb,
                    emit_p ? (priv_globals   + sb * PRIV_GLOBAL_F) : nullptr,
                    emit_p ? (priv_tok_types + sb * PRIV_MAX_TOKENS) : nullptr,
                    emit_p ? (priv_tok_eids  + sb * PRIV_MAX_TOKENS) : nullptr,
                    emit_p ? (priv_tok_feats + sb * PRIV_MAX_TOKENS * PRIV_TOK_F) : nullptr
                );
                if (out_is_combat_end) out_is_combat_end[b] = is_ce;
                if (out_leaf_hp_frac)  out_leaf_hp_frac[b]  = state_hp_frac(st);
            }
        });
    }
    return batch_cnt;
}

// Phase 2 of Bounded 1-Turn Zobrist Deterministic Beam Search
STS2_API void s3_turn_beam_get_actions(
    SearchVecEnvV3* v,
    int32_t batch_cnt,
    const float* leaf_values,
    int32_t* out_cand_indices,
    float* out_best_q,
    uint8_t* out_flipped)
{
    if (!v || v->active_n_tb <= 0) return;

    const float gamma = v->scfg.gamma_turn;
    for (int b = 0; b < batch_cnt; ++b) {
        TurnBeamEnvSlotV3& sl = v->tb_slots[v->tb_leaf_slot[b]];
        const int cw = v->tb_leaf_cw[b];
        const int ci = cw / static_cast<int>(sl.n_worlds);
        const float val = sl.eot_step_rew[cw] + gamma * leaf_values[b];
        sl.cands[ci].val_sum += val;
        sl.cands[ci].val_cnt++;
    }

    for (int e = 0; e < v->active_n_tb; ++e) {
        const TurnBeamEnvSlotV3& sl = v->tb_slots[e];
        if (!sl.eligible || sl.num_cands == 0) {
            if (out_cand_indices) out_cand_indices[e] = sl.greedy_cand;
            if (out_best_q)       out_best_q[e]       = 0.0f;
            if (out_flipped)      out_flipped[e]      = 0;
            continue;
        }
        int best_ci = 0;
        float best_v = -1e30f;
        for (int ci = 0; ci < sl.num_cands; ++ci) {
            const TurnBeamCandV3& tc = sl.cands[ci];
            const float mv = (tc.val_cnt > 0) ? (tc.val_sum / static_cast<float>(tc.val_cnt)) : -1e30f;
            bool better = false;
            if (mv > best_v + 1e-5f) {
                better = true;
            } else if (std::fabs(mv - best_v) <= 1e-5f) {
                const TurnBeamCandV3& bc = sl.cands[best_ci];
                if (tc.enemy_dmg != bc.enemy_dmg) better = (tc.enemy_dmg > bc.enemy_dmg);
                else if (tc.player_hp != bc.player_hp) better = (tc.player_hp > bc.player_hp);
                else if (tc.player_blk != bc.player_blk) better = (tc.player_blk > bc.player_blk);
            }
            if (better) {
                best_v = mv;
                best_ci = ci;
            }
        }
        const int32_t chosen = sl.cands[best_ci].first_cand_idx;
        if (out_cand_indices) out_cand_indices[e] = chosen;
        if (out_best_q)       out_best_q[e]       = best_v;
        if (out_flipped)      out_flipped[e]      = (chosen != sl.greedy_cand) ? 1 : 0;
    }
}

static void s3_search_init_roots_impl(
    SearchVecEnvV3* v,
    const RunState* src_envs,
    const uint8_t* src_cand_masks,
    const int32_t* src_cand_env_acts,
    const int32_t* search_env_ids,
    int32_t n_search,
    const float* root_logits,
    const float* root_values,
    uint64_t step_seed)
{
    if (!v || !src_envs || !src_cand_masks || !src_cand_env_acts || n_search <= 0) {
        if (v) v->active_n_search = 0;
        return;
    }
    v->active_n_search = n_search;
    v->ensure_search_buffers(n_search);
    std::memcpy(v->search_env_ids.data(), search_env_ids, static_cast<size_t>(n_search) * sizeof(int32_t));

    const int32_t W = v->scfg.n_worlds;
    const int32_t total_trees = n_search * W;
    const bool use_tt = (v->scfg.use_tt != 0);
    const bool use_micro = (v->scfg.micro_tiebreak > 0.0f);

    for (int e = 0; e < n_search; ++e) {
        const int env_i = search_env_ids[e];
        const size_t base_c = static_cast<size_t>(env_i) * OBS_MAX_CANDS;
        const uint8_t* mk = src_cand_masks + base_c;
        const int32_t* ea_arr = src_cand_env_acts + base_c;
        const float* lg = root_logits + static_cast<size_t>(e) * OBS_MAX_CANDS;
        float* rp_out = v->search_raw_probs.data() + static_cast<size_t>(e) * OBS_MAX_CANDS;
        std::memset(rp_out, 0, sizeof(float) * OBS_MAX_CANDS);

        int best_c = 0;
        float best_l = -1e30f;
        int legal_cnt = 0;
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (mk[c]) {
                legal_cnt++;
                if (lg[c] > best_l) {
                    best_l = lg[c];
                    best_c = c;
                }
            }
        }
        v->search_greedy_cands[e] = static_cast<uint8_t>(best_c);

        // Compute untempered (T=1.0) softmax raw probabilities and mirror canonical duplicate-card summing
        if (legal_cnt > 0) {
            float raw_p[OBS_MAX_CANDS] = {};
            float sum_exp = 0.0f;
            for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                if (mk[c]) {
                    raw_p[c] = std::exp(lg[c] - best_l);
                    sum_exp += raw_p[c];
                }
            }
            const float inv_sum = (sum_exp > 1e-12f) ? (1.0f / sum_exp) : (1.0f / static_cast<float>(legal_cnt));
            const RunState& r_env = src_envs[env_i];
            const bool can_dedup = (r_env.phase == PHASE_COMBAT && r_env.combat.choice.mode == CHOICE_NONE);
            const bool can_dedup_hc = (r_env.phase == PHASE_COMBAT && r_env.combat.choice.mode != CHOICE_NONE &&
                                       is_hand_choice_mode(r_env.combat.choice.mode));
            const auto& hand = r_env.combat.player.hand;

            int8_t grp_h[OBS_MAX_CANDS];
            int8_t grp_t[OBS_MAX_CANDS];
            uint8_t grp_best_c[OBS_MAX_CANDS];
            float grp_best_l[OBS_MAX_CANDS];
            float grp_psum[OBS_MAX_CANDS];
            int n_grp = 0;

            for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                if (!mk[c]) continue;
                const float pc = raw_p[c] * inv_sum;
                const int32_t ea = ea_arr[c];
                int dh = -1, dt = -1;
                if (can_dedup && ea >= 1 && ea <= 60) {
                    const int h = (ea - 1) / 6;
                    const int t = (ea - 1) % 6;
                    if (h >= 0 && h < hand.count) { dh = h; dt = t; }
                } else if (can_dedup_hc && ea >= ACT_EXT_CHOICE_START && ea < ACT_EXT_CHOICE_START + MAX_HAND) {
                    const int h = ea - ACT_EXT_CHOICE_START;
                    if (h >= 0 && h < hand.count) { dh = h; dt = 127; }
                }
                if (dh >= 0) {
                    bool merged = false;
                    for (int g = 0; g < n_grp; ++g) {
                        if (grp_t[g] == dt && card_canonical_eq(hand.cards[grp_h[g]], hand.cards[dh])) {
                            grp_psum[g] += pc;
                            if (lg[c] > grp_best_l[g]) {
                                grp_best_l[g] = lg[c];
                                grp_best_c[g] = static_cast<uint8_t>(c);
                                grp_h[g] = static_cast<int8_t>(dh);
                            }
                            merged = true;
                            break;
                        }
                    }
                    if (!merged) {
                        grp_h[n_grp] = static_cast<int8_t>(dh);
                        grp_t[n_grp] = static_cast<int8_t>(dt);
                        grp_best_c[n_grp] = static_cast<uint8_t>(c);
                        grp_best_l[n_grp] = lg[c];
                        grp_psum[n_grp] = pc;
                        n_grp++;
                    }
                    continue;
                }
                rp_out[c] = pc;
            }
            for (int g = 0; g < n_grp; ++g) {
                rp_out[grp_best_c[g]] = grp_psum[g];
            }
        }

        if (use_micro) {
            compute_root_micro_scores(
                src_envs[env_i],
                mk,
                ea_arr,
                v->search_micro_scores.data() + static_cast<size_t>(e) * OBS_MAX_CANDS);
        }
    }

    get_search_v3_pool().parallel_for(total_trees, 32, [&](int s0, int e0) {
        for (int idx = s0; idx < e0; ++idx) {
            const int e_local = idx / W;
            const int w = idx % W;
            const int env_i = v->search_env_ids[e_local];
            const RunState& src = src_envs[env_i];

            WorldTreeV3& tr = v->trees[idx];
            tr.nodes.clear();
            tr.edges.clear();
            tr.pending_leaf = -1;
            tr.q_min = 1e30f;
            tr.q_max = -1e30f;
            tr.path_len = 0;
            tr.path_nodes[0] = 0;
            tr.tt_lookups = 0;
            tr.tt_hits = 0;
            tr.loop_ff_hits = 0;
            if (use_tt) tr.tt_clear();

            uint64_t det_seed = step_seed
                ^ (static_cast<uint64_t>(env_i + 1) * 0x9E3779B97F4A7C15ULL)
                ^ (static_cast<uint64_t>(w + 1) * 0xBF58476D1CE4E5B9ULL);
            det_seed = Rng::splitmix64(det_seed);

            SearchNodeV3 root{};
            root.parent = -1;
            root.parent_edge = -1;
            run_clone_determinized_strict_v3(src, root.state, det_seed);
            if (root.state.done) {
                root.terminal = 1;
                root.terminal_val = root.state.won
                    ? (1.0f + 4.0f * v->scfg.w_mile + v->scfg.w_hp * state_hp_frac(root.state))
                    : 0.0f;
            } else {
                if (v->scfg.use_loop_ff) root.loop_sig = make_loop_sig(root.state);
                if (use_tt && root.state.phase == PHASE_COMBAT && root.state.combat.choice.mode == CHOICE_NONE) {
                    root.state_hash = hash_combat_state_full(root.state);
                }
            }
            tr.nodes.push_back(root);
            if (use_tt && tr.nodes[0].state_hash != 0) {
                tr.tt_insert(tr.nodes[0].state_hash, 0);
            }

            if (!tr.nodes[0].terminal) {
                const size_t base_c = static_cast<size_t>(env_i) * OBS_MAX_CANDS;
                expand_node_edges_v3(
                    tr,
                    0,
                    root_logits + static_cast<size_t>(e_local) * OBS_MAX_CANDS,
                    root_values[e_local],
                    src_cand_masks + base_c,
                    src_cand_env_acts + base_c,
                    v->scfg);
            }
        }
    });
}

STS2_API void s3_search_init_roots(
    SearchVecEnvV3* v,
    const int32_t* search_env_ids,
    int32_t n_search,
    const float* root_logits,
    const float* root_values,
    uint64_t step_seed)
{
    if (!v) return;
    s3_search_init_roots_impl(
        v, v->envs.data(), v->cur_cand_masks.data(), v->cur_cand_env_acts.data(),
        search_env_ids, n_search, root_logits, root_values, step_seed);
}

STS2_API void s3_search_init_roots_from_env(
    SearchVecEnvV3* v,
    const E2Ev3VectorEnv* ev,
    const int32_t* search_env_ids,
    int32_t n_search,
    const float* root_logits,
    const float* root_values,
    uint64_t step_seed)
{
    if (!v || !ev) {
        if (v) v->active_n_search = 0;
        return;
    }
    s3_search_init_roots_impl(
        v, ev->envs.data(), ev->cur_cand_masks.data(), ev->cur_cand_env_acts.data(),
        search_env_ids, n_search, root_logits, root_values, step_seed);
}

// Run 1 PUCT selection step across all `active_n_search * n_worlds` trees in parallel.
// Packs all non-terminal unexpanded leaves deterministically (ascending tree index) into [0 .. return_val - 1].
// Optional `emit_leaf_priv`: when non-zero (and priv_* pointers non-null), encodes privileged state
// strictly from the DETERMINIZED world's leaf state (zeroed on `combat_end_leaf`!).
STS2_API int32_t s3_search_select_leaves(
    SearchVecEnvV3* v,
    int32_t emit_leaf_priv,
    float* globals, float* relic_bits,
    int32_t* act_types, int32_t* act_eids, float* act_feats,
    int32_t* deck_eids, uint8_t* deck_counts, uint8_t* deck_meta,
    int32_t* relic_eids,
    int16_t* p_pwr_ids, int16_t* p_pwr_amts,
    uint8_t* e_pwr_tok, int16_t* e_pwr_ids, int16_t* e_pwr_amts,
    uint8_t* cand_mask, int16_t* cand_src, int16_t* cand_dst, int16_t* cand_sem, float* cand_feats,
    uint8_t* is_macro,
    float* priv_globals, int32_t* priv_tok_types, int32_t* priv_tok_eids, float* priv_tok_feats,
    uint8_t* out_is_combat_end,
    float* out_leaf_hp_frac)
{
    if (!v || v->active_n_search <= 0) return 0;
    const int32_t W = v->scfg.n_worlds;
    const int32_t total_trees = v->active_n_search * W;
    const bool use_tt = (v->scfg.use_tt != 0);
    const bool use_loop_ff = (v->scfg.use_loop_ff != 0);
    const bool use_micro = (v->scfg.micro_tiebreak > 0.0f);

    // Phase 1: Parallel tree/DAG descent & terminal backprop across all trees
    get_search_v3_pool().parallel_for(total_trees, 32, [&](int s0, int e0) {
        for (int idx = s0; idx < e0; ++idx) {
            WorldTreeV3& tr = v->trees[idx];
            tr.pending_leaf = -1;
            if (tr.nodes.empty()) continue;

            const int e_local = idx / W;
            const float* root_micro = use_micro
                ? (v->search_micro_scores.data() + static_cast<size_t>(e_local) * OBS_MAX_CANDS)
                : nullptr;

            int32_t cur = 0;
            tr.path_nodes[0] = 0;
            tr.path_len = 0;
            int depth_guard = 0;

            while (tr.nodes[cur].expanded && !tr.nodes[cur].terminal &&
                   depth_guard++ < 80 && tr.path_len < WorldTreeV3::MAX_SEARCH_PATH - 1)
            {
                const SearchNodeV3& nd = tr.nodes[cur];
                if (nd.num_edges == 0) break;

                const int32_t best_e = pick_puct_edge_v3(tr, cur, v->scfg, root_micro);
                if (tr.edges[best_e].child < 0) {
                    SearchNodeV3 child{};
                    child.parent = cur;
                    child.parent_edge = best_e;
                    std::memcpy(&child.state, &tr.nodes[cur].state, sizeof(RunState));

                    const int32_t env_act = tr.edges[best_e].env_act;
                    const StepResult sres = run_step_ext(child.state, env_act);

                    // Exact step reward along edge: rew_win (1.0 on Act 3 Boss 2 run win) + optional w_mile * rew_mile
                    float sr = sres.rew_win + v->scfg.w_mile * sres.rew_mile;
                    if (child.state.done && child.state.won && v->scfg.w_hp != 0.0f) {
                        sr += v->scfg.w_hp * state_hp_frac(child.state);
                    }
                    tr.edges[best_e].step_reward = sr;

                    if (child.state.done) {
                        // Run finished (won or died): step_reward ALREADY holds exact terminal reward (1.0 win / 0.0 loss)
                        child.terminal = 1;
                        child.terminal_val = 0.0f;
                        child.terminal_hp = child.state.won ? state_hp_frac(child.state) : 0.0f;
                    } else if (sres.combat_ended || child.state.phase != PHASE_COMBAT) {
                        // Won this combat (moved to rewards/map or Act 3 Boss 2):
                        // Evaluate V_win(s_post_combat) ONCE via NN (public!), then cache as terminal leaf!
                        child.combat_end_leaf = 1;
                    } else {
                        // 1) Within-World Productive Infinite-Loop / Cycle Fast-Forward Detector
                        if (use_loop_ff && child.state.combat.choice.mode == CHOICE_NONE) {
                            child.loop_sig = make_loop_sig(child.state);
                            if (child.loop_sig.valid && !has_anti_infinite_mechanic(child.state.combat)) {
                                for (int d = 0; d <= tr.path_len; ++d) {
                                    const LoopSigV3& prev = tr.nodes[tr.path_nodes[d]].loop_sig;
                                    if (is_verified_productive_loop(prev, child.loop_sig, child.state.combat))
                                    {
                                        tr.loop_ff_hits++;
                                        child.loop_ff_win = 1;
                                        const float ff_sr = fast_forward_loop_combat_win(child.state, v->scfg.w_mile, v->scfg.w_hp);
                                        tr.edges[best_e].step_reward = ff_sr;
                                        if (child.state.done) {
                                            child.terminal = 1;
                                            child.terminal_val = 0.0f;
                                            child.terminal_hp = child.state.won ? state_hp_frac(child.state) : 0.0f;
                                        } else {
                                            child.combat_end_leaf = 1;
                                        }
                                        break;
                                    }
                                }
                            }
                        }

                        // 2) Within-World Zobrist DAG Transposition Table Lookup & Merge
                        if (use_tt && !child.terminal && !child.combat_end_leaf && !child.loop_ff_win &&
                            child.state.phase == PHASE_COMBAT && child.state.combat.choice.mode == CHOICE_NONE)
                        {
                            child.state_hash = hash_combat_state_full(child.state);
                            tr.tt_lookups++;
                            const int32_t existing = tr.tt_find(child.state_hash, child.state);
                            if (existing >= 0 && !tr.is_node_on_path(existing)) {
                                tr.tt_hits++;
                                tr.edges[best_e].child = existing;
                                tr.path_edges[tr.path_len] = best_e;
                                tr.path_len++;
                                tr.path_nodes[tr.path_len] = existing;
                                cur = existing;
                                continue; // Reuse existing DAG node & continue descending!
                            }
                        }
                    }

                    const int32_t child_idx = static_cast<int32_t>(tr.nodes.size());
                    tr.nodes.push_back(child);
                    if (use_tt && child.state_hash != 0 && !child.terminal && !child.combat_end_leaf && !child.loop_ff_win) {
                        tr.tt_insert(child.state_hash, child_idx);
                    }
                    tr.edges[best_e].child = child_idx;
                    tr.path_edges[tr.path_len] = best_e;
                    tr.path_len++;
                    tr.path_nodes[tr.path_len] = child_idx;
                    cur = child_idx;
                    break;
                } else {
                    const int32_t nxt = tr.edges[best_e].child;
                    if (tr.is_node_on_path(nxt)) break; // Cycle-safe defense-in-depth
                    tr.path_edges[tr.path_len] = best_e;
                    tr.path_len++;
                    tr.path_nodes[tr.path_len] = nxt;
                    cur = nxt;
                }
            }

            if (tr.nodes[cur].terminal) {
                tr.backprop_path(tr.nodes[cur].terminal_val, v->scfg.gamma_turn, use_tt, tr.nodes[cur].terminal_hp);
                continue;
            }

            if (!tr.nodes[cur].expanded) {
                tr.pending_leaf = cur;
            } else {
                const float v_fallback = (use_tt && tr.nodes[cur].visits > 0)
                    ? (tr.nodes[cur].value_sum / static_cast<float>(tr.nodes[cur].visits))
                    : tr.nodes[cur].init_v;
                const float hp_fallback = (use_tt && tr.nodes[cur].visits > 0)
                    ? (tr.nodes[cur].hp_sum / static_cast<float>(tr.nodes[cur].visits))
                    : tr.nodes[cur].init_hp;
                tr.backprop_path(v_fallback, v->scfg.gamma_turn, use_tt, hp_fallback);
            }
        }
    });

    // Serial deterministic compaction: strictly ascending tree index order
    int32_t batch_cnt = 0;
    for (int32_t idx = 0; idx < total_trees; ++idx) {
        if (v->trees[idx].pending_leaf >= 0) {
            v->leaf_tree_idx[batch_cnt++] = idx;
        }
    }

    // Phase 2: Parallel v3 observation encoding directly into deterministic packed slots [0..batch_cnt-1]
    const bool has_priv_ptrs = (emit_leaf_priv != 0 && priv_globals && priv_tok_types && priv_tok_eids && priv_tok_feats);
    if (batch_cnt > 0) {
        get_search_v3_pool().parallel_for(batch_cnt, 32, [&](int s0, int e0) {
            for (int b = s0; b < e0; ++b) {
                const int32_t idx = v->leaf_tree_idx[b];
                const WorldTreeV3& tr = v->trees[idx];
                const int32_t cur = tr.pending_leaf;
                const SearchNodeV3& leaf_nd = tr.nodes[cur];

                const size_t sb = static_cast<size_t>(b);
                const size_t base_c = sb * OBS_MAX_CANDS;
                uint8_t* cm_ptr = cand_mask + base_c;
                int32_t* ea_ptr = v->leaf_cand_env_acts.data() + base_c;

                // Never emit priv_* on post-combat boundary leaves (evaluate post-combat publicly!)
                const bool emit_p = has_priv_ptrs && (leaf_nd.combat_end_leaf == 0);
                if (has_priv_ptrs && !emit_p) {
                    std::memset(priv_globals   + sb * PRIV_GLOBAL_F, 0, sizeof(float) * PRIV_GLOBAL_F);
                    std::memset(priv_tok_types + sb * PRIV_MAX_TOKENS, 0, sizeof(int32_t) * PRIV_MAX_TOKENS);
                    std::memset(priv_tok_eids  + sb * PRIV_MAX_TOKENS, 0, sizeof(int32_t) * PRIV_MAX_TOKENS);
                    std::memset(priv_tok_feats + sb * PRIV_MAX_TOKENS * PRIV_TOK_F, 0,
                                sizeof(float) * PRIV_MAX_TOKENS * PRIV_TOK_F);
                }

                encode_obs(
                    leaf_nd.state,
                    globals     + sb * OBS_GLOBAL_F,
                    relic_bits  + sb * OBS_RELIC_BITS,
                    act_types   + sb * OBS_MAX_ACTIVE,
                    act_eids    + sb * OBS_MAX_ACTIVE,
                    act_feats   + sb * OBS_MAX_ACTIVE * OBS_TOKEN_F,
                    deck_eids   + sb * OBS_MAX_DECK_BAG,
                    deck_counts + sb * OBS_MAX_DECK_BAG * 3,
                    deck_meta   + sb * OBS_MAX_DECK_BAG * 2,
                    relic_eids  + sb * OBS_MAX_RELIC_BAG,
                    p_pwr_ids   + sb * OBS_MAX_POWERS,
                    p_pwr_amts  + sb * OBS_MAX_POWERS,
                    e_pwr_tok   + sb * OBS_MAX_ENEMIES,
                    e_pwr_ids   + sb * OBS_MAX_ENEMIES * OBS_MAX_POWERS,
                    e_pwr_amts  + sb * OBS_MAX_ENEMIES * OBS_MAX_POWERS,
                    cm_ptr,
                    cand_src    + base_c,
                    cand_dst    + base_c,
                    cand_sem    + base_c,
                    cand_feats  + base_c * OBS_CAND_F,
                    ea_ptr,
                    is_macro    + sb,
                    emit_p ? (priv_globals   + sb * PRIV_GLOBAL_F) : nullptr,
                    emit_p ? (priv_tok_types + sb * PRIV_MAX_TOKENS) : nullptr,
                    emit_p ? (priv_tok_eids  + sb * PRIV_MAX_TOKENS) : nullptr,
                    emit_p ? (priv_tok_feats + sb * PRIV_MAX_TOKENS * PRIV_TOK_F) : nullptr
                );

                std::memcpy(v->leaf_cand_masks.data() + base_c, cm_ptr, OBS_MAX_CANDS);
                if (out_is_combat_end) out_is_combat_end[b] = leaf_nd.combat_end_leaf;
                if (out_leaf_hp_frac)  out_leaf_hp_frac[b]  = state_hp_frac(leaf_nd.state);
            }
        });
    }

    return batch_cnt;
}

STS2_API void s3_search_expand_and_backprop_hp(
    SearchVecEnvV3* v,
    int32_t batch_cnt,
    const float* leaf_logits,
    const float* leaf_values,
    const float* leaf_hps)
{
    if (!v || batch_cnt <= 0) return;

    get_search_v3_pool().parallel_for(batch_cnt, 32, [&](int s0, int e0) {
        for (int b = s0; b < e0; ++b) {
            const int32_t tidx = v->leaf_tree_idx[b];
            WorldTreeV3& tr = v->trees[tidx];
            const int32_t leaf_idx = tr.pending_leaf;
            tr.pending_leaf = -1;
            if (leaf_idx < 0 || leaf_idx >= static_cast<int32_t>(tr.nodes.size())) continue;

            const size_t base_c = static_cast<size_t>(b) * OBS_MAX_CANDS;
            expand_node_edges_v3(
                tr,
                leaf_idx,
                leaf_logits + base_c,
                leaf_values[b],
                v->leaf_cand_masks.data() + base_c,
                v->leaf_cand_env_acts.data() + base_c,
                v->scfg,
                leaf_hps ? leaf_hps[b] : 0.0f);
        }
    });
}

STS2_API void s3_search_expand_and_backprop(
    SearchVecEnvV3* v,
    int32_t batch_cnt,
    const float* leaf_logits,
    const float* leaf_values)
{
    s3_search_expand_and_backprop_hp(v, batch_cnt, leaf_logits, leaf_values, nullptr);
}

static void s3_search_get_actions_impl(
    SearchVecEnvV3* v,
    int32_t* out_cand_indices,
    float* out_best_q,
    uint8_t* out_flipped,
    float* out_pi_mcts,
    float sharp_alpha)
{
    if (!v || v->active_n_search <= 0) return;
    const int32_t n_search = v->active_n_search;
    const int32_t W = v->scfg.n_worlds;
    const bool use_tt = (v->scfg.use_tt != 0);
    const float micro_tb = v->scfg.micro_tiebreak;
    const float hp_tb_band = v->scfg.hp_tiebreak_band;
    const float hp_tb_margin = v->scfg.hp_tiebreak_margin;
    const float hp_tb_min_v = v->scfg.hp_tiebreak_min_v;

    // Aggregate per-tree telemetry serially (zero contention, bit-exact)
    const int32_t total_trees = n_search * W;
    for (int32_t t = 0; t < total_trees; ++t) {
        v->stat_tt_lookups  += v->trees[t].tt_lookups;
        v->stat_tt_hits     += v->trees[t].tt_hits;
        v->stat_loop_ff_hits += v->trees[t].loop_ff_hits;
    }

    get_search_v3_pool().parallel_for(n_search, 32, [&](int s0, int e0) {
        for (int e = s0; e < e0; ++e) {
            float visits[OBS_MAX_CANDS]     = {};
            float adv_sum[OBS_MAX_CANDS]    = {};
            float hp_adv_sum[OBS_MAX_CANDS] = {};
            float priors[OBS_MAX_CANDS]     = {};
            int32_t world_hits[OBS_MAX_CANDS] = {};
            uint8_t legal[OBS_MAX_CANDS] = {};
            float v_root_sum = 0.0f;
            int root_cnt = 0;
            float v_all_sum = 0.0f;
            float hp_all_sum = 0.0f;
            int active_worlds = 0;
            if (static_cast<size_t>(e) < v->search_hp_tb_flipped.size()) {
                v->search_hp_tb_flipped[e] = 0;
            }

            // Within-world baseline-centered aggregation (eliminates Simpson's Paradox across heterogeneous worlds!)
            for (int w = 0; w < W; ++w) {
                const WorldTreeV3& tr = v->trees[e * W + w];
                if (tr.nodes.empty() || !tr.nodes[0].expanded) continue;
                const SearchNodeV3& root = tr.nodes[0];
                v_root_sum += root.init_v;
                root_cnt++;

                float w_vis = 0.0f;
                float w_q_sum = 0.0f;
                float w_hp_sum = 0.0f;
                float edge_q[OBS_MAX_CANDS];
                float edge_hp[OBS_MAX_CANDS];
                for (int k = 0; k < root.num_edges; ++k) {
                    const SearchEdgeV3& ed = tr.edges[root.edge_offset + k];
                    const int c = static_cast<int>(ed.cand_idx);
                    if (c < OBS_MAX_CANDS) {
                        legal[c] = 1;
                        priors[c] = ed.prior;
                    }
                    if (ed.visits > 0) {
                        float qk = 0.0f;
                        float hpk = 0.0f;
                        if (use_tt && ed.child >= 0 && tr.nodes[ed.child].visits > 0) {
                            const float g = ed.is_end_turn ? v->scfg.gamma_turn : 1.0f;
                            const float g_hp = ed.is_end_turn ? 0.999f : 1.0f;
                            qk = ed.step_reward +
                                g * (tr.nodes[ed.child].value_sum / static_cast<float>(tr.nodes[ed.child].visits));
                            hpk = g_hp * (tr.nodes[ed.child].hp_sum / static_cast<float>(tr.nodes[ed.child].visits));
                        } else {
                            qk = ed.value_sum / static_cast<float>(ed.visits);
                            hpk = ed.hp_sum / static_cast<float>(ed.visits);
                        }
                        edge_q[k] = qk;
                        edge_hp[k] = hpk;
                        w_vis += static_cast<float>(ed.visits);
                        w_q_sum += static_cast<float>(ed.visits) * qk;
                        w_hp_sum += static_cast<float>(ed.visits) * hpk;
                    } else {
                        edge_q[k] = 0.0f;
                        edge_hp[k] = 0.0f;
                    }
                }
                if (w_vis > 0.0f) {
                    const float v_w = w_q_sum / w_vis;
                    const float hp_w = w_hp_sum / w_vis;
                    v_all_sum += v_w;
                    hp_all_sum += hp_w;
                    active_worlds++;
                    for (int k = 0; k < root.num_edges; ++k) {
                        const SearchEdgeV3& ed = tr.edges[root.edge_offset + k];
                        const int c = static_cast<int>(ed.cand_idx);
                        if (c < OBS_MAX_CANDS && ed.visits > 0) {
                            const float ev = static_cast<float>(ed.visits);
                            visits[c] += ev;
                            adv_sum[c] += ev * (edge_q[k] - v_w);
                            hp_adv_sum[c] += ev * (edge_hp[k] - hp_w);
                            world_hits[c] += 1;
                        }
                    }
                }
            }

            const float v_all = (active_worlds > 0)
                ? (v_all_sum / static_cast<float>(active_worlds))
                : ((root_cnt > 0) ? (v_root_sum / static_cast<float>(root_cnt)) : 0.0f);
            const float hp_all = (active_worlds > 0)
                ? (hp_all_sum / static_cast<float>(active_worlds))
                : 0.0f;
            const float shrink_tau = 0.5f * static_cast<float>(std::max<int32_t>(1, active_worlds));

            float q_centered[OBS_MAX_CANDS] = {};
            float q_shrunk[OBS_MAX_CANDS] = {};
            float q_hp_shrunk[OBS_MAX_CANDS] = {};
            float total_vis = 0.0f;
            float q_min = 1e30f, q_max = -1e30f;
            for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                total_vis += visits[c];
                if (visits[c] > 0.0f) {
                    q_centered[c]  = v_all + (adv_sum[c] / visits[c]);
                    q_shrunk[c]    = v_all + (adv_sum[c] / (visits[c] + shrink_tau));
                    q_hp_shrunk[c] = hp_all + (hp_adv_sum[c] / (visits[c] + shrink_tau));
                    if (q_centered[c] < q_min) q_min = q_centered[c];
                    if (q_centered[c] > q_max) q_max = q_centered[c];
                }
            }

            const int greedy_c = static_cast<int>(v->search_greedy_cands[e]);
            const int32_t min_wh = std::max<int32_t>(1, (active_worlds + 1) / 2);
            const float* raw_p = (static_cast<size_t>(e + 1) * OBS_MAX_CANDS <= v->search_raw_probs.size())
                ? (v->search_raw_probs.data() + static_cast<size_t>(e) * OBS_MAX_CANDS)
                : nullptr;

            int best_c = greedy_c;
            float best_q = v_all;

            if (total_vis > 0.0f) {
                if (v->scfg.select_mode == 1) {
                    const float min_vis = std::max<float>(1.0f, v->scfg.select_param * total_vis);
                    float bq = -1e30f;
                    float bv = -1.0f;
                    for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                        if (visits[c] >= min_vis && world_hits[c] >= min_wh) {
                            const float qc = q_centered[c];
                            if (qc > bq + 1e-6f || (std::fabs(qc - bq) <= 1e-6f && visits[c] > bv)) {
                                bq = qc;
                                bv = visits[c];
                                best_c = c;
                            }
                        }
                    }
                    if (bq > -1e20f) best_q = bq;
                } else if (v->scfg.select_mode == 3) {
                    const float q_scale = std::max<float>(v->scfg.q_scale_floor, (q_max > q_min) ? (q_max - q_min) : 0.0f);
                    const float c_q = (v->scfg.select_param > 0.0f) ? v->scfg.select_param : 2.0f;
                    float best_sc = -1e30f;
                    for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                        if (!legal[c]) continue;
                        const float qc = (visits[c] > 0.0f) ? q_shrunk[c] : v_all;
                        const float pc = (raw_p && raw_p[c] > 0.0f) ? raw_p[c] : priors[c];
                        const float lp = std::log(std::max<float>(1e-7f, pc));
                        const float sc = lp + c_q * ((qc - v_all) / q_scale);
                        if (sc > best_sc) {
                            best_sc = sc;
                            best_c = c;
                            best_q = (visits[c] > 0.0f) ? q_centered[c] : v_all;
                        }
                    }
                } else if (v->scfg.select_mode == 4) {
                    // World-Centered Shrunk Advantage + KL Prior Regularization (select_param = lambda_kl, default 0.008)
                    const float lambda_kl = (v->scfg.select_param > 0.0f) ? v->scfg.select_param : 0.008f;
                    const float min_vis = std::max<float>(
                        static_cast<float>(std::max<int32_t>(2, active_worlds / 2)),
                        0.12f * total_vis);
                    float best_sc = -1e30f;
                    float best_v = -1.0f;
                    bool found_any = false;
                    for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                        if (visits[c] <= 0.0f) continue;
                        if (c != greedy_c && (visits[c] < min_vis || world_hits[c] < min_wh)) continue;
                        const float pc = (raw_p && raw_p[c] > 0.0f) ? raw_p[c] : priors[c];
                        const float sc = q_shrunk[c] + lambda_kl * std::log(std::max<float>(1e-6f, pc));
                        if (!found_any || sc > best_sc + 1e-6f ||
                            (std::fabs(sc - best_sc) <= 1e-6f && visits[c] > best_v)) {
                            found_any = true;
                            best_sc = sc;
                            best_v = visits[c];
                            best_c = c;
                            best_q = q_centered[c];
                        }
                    }
                    if (!found_any) {
                        float bv = -1.0f;
                        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                            if (visits[c] > bv) {
                                bv = visits[c];
                                best_c = c;
                                best_q = q_centered[c];
                            }
                        }
                    }
                } else {
                    float bv = -1.0f;
                    float bq = -1e30f;
                    for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                        if (visits[c] > 0.0f) {
                            const float qc = q_centered[c];
                            if (visits[c] > bv || (visits[c] == bv && qc > bq)) {
                                bv = visits[c];
                                bq = qc;
                                best_c = c;
                            }
                        }
                    }
                    best_q = bq;
                    if (v->scfg.select_mode == 2) {
                        const float min_vis = std::max<float>(static_cast<float>(std::max<int32_t>(2, active_worlds / 2)), 0.15f * total_vis);
                        const float margin = (v->scfg.select_param > 0.0f) ? v->scfg.select_param : 0.005f;
                        int alt_c = -1;
                        float alt_q = -1e30f;
                        float alt_v = -1.0f;
                        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                            if (visits[c] >= min_vis && world_hits[c] >= min_wh) {
                                const float qc = q_centered[c];
                                if (qc > alt_q + 1e-6f || (std::fabs(qc - alt_q) <= 1e-6f && visits[c] > alt_v)) {
                                    alt_q = qc;
                                    alt_v = visits[c];
                                    alt_c = c;
                                }
                            }
                        }
                        if (alt_c >= 0 && alt_q > bq + margin) {
                            best_q = alt_q;
                            best_c = alt_c;
                        }
                    } else if (v->scfg.select_mode == 5) {
                        // Visit-Argmax + Prior-Aware Shrunk-Q Consensus Override:
                        //   - Never suppresses genuine rescues that already won Visit Argmax!
                        //   - Blocks shallow lower-visit horizon-delay overrides on high-prior moves unless
                        //     the Q gain exceeds `0.005 + lambda_kl * max(0, log(p_best / p_alt))`!
                        const float lambda_kl = (v->scfg.select_param > 0.0f) ? v->scfg.select_param : 0.008f;
                        const float min_vis = std::max<float>(
                            static_cast<float>(std::max<int32_t>(2, active_worlds / 2)),
                            0.20f * total_vis);
                        const float p_best = std::max<float>(1e-6f, (raw_p && raw_p[best_c] > 0.0f) ? raw_p[best_c] : priors[best_c]);
                        const float q_best_s = q_shrunk[best_c];
                        int alt_c = -1;
                        float best_gain = 0.0f;
                        float alt_v = -1.0f;
                        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                            if (c == best_c) continue;
                            if (visits[c] < min_vis || world_hits[c] < min_wh) continue;
                            const float p_alt = std::max<float>(1e-6f, (raw_p && raw_p[c] > 0.0f) ? raw_p[c] : priors[c]);
                            const float prior_pen = lambda_kl * std::max<float>(0.0f, std::log(p_best / p_alt));
                            const float req_margin = 0.005f + prior_pen;
                            const float gain = (q_shrunk[c] - q_best_s) - req_margin;
                            if (gain > best_gain + 1e-6f || (gain > 0.0f && std::fabs(gain - best_gain) <= 1e-6f && visits[c] > alt_v)) {
                                best_gain = gain;
                                alt_v = visits[c];
                                alt_c = c;
                            }
                        }
                        if (alt_c >= 0) {
                            best_c = alt_c;
                            best_q = q_centered[alt_c];
                        }
                    }
                }

                // Pure-NN Secondary aux_hp Tie-Break (lexicographic within primary Q noise band, zero WR trade-off!)
                if (hp_tb_band > 0.0f && v_all >= hp_tb_min_v) {
                    const float min_vis_hp = std::max<float>(
                        static_cast<float>(std::max<int32_t>(2, active_worlds / 2)),
                        0.15f * total_vis);
                    const float base_hp = (visits[best_c] > 0.0f) ? q_hp_shrunk[best_c] : hp_all;
                    int tb_c = best_c;
                    float tb_hp = base_hp;
                    for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                        if (c == best_c) continue;
                        if (visits[c] < min_vis_hp || world_hits[c] < min_wh) continue;
                        if (q_centered[c] >= best_q - hp_tb_band) {
                            if (q_hp_shrunk[c] > tb_hp + 1e-6f) {
                                tb_hp = q_hp_shrunk[c];
                                tb_c = c;
                            }
                        }
                    }
                    if (tb_c != best_c && tb_hp > base_hp + hp_tb_margin) {
                        best_c = tb_c;
                        best_q = q_centered[tb_c];
                        if (static_cast<size_t>(e) < v->search_hp_tb_flipped.size()) {
                            v->search_hp_tb_flipped[e] = 1;
                        }
                    }
                }

                // Pure tie-breaking micro-bonus pass: ONLY among well-visited actions within `micro_tiebreak` of `best_q`!
                if (micro_tb > 0.0f) {
                    const float min_vis_tb = std::max<float>(static_cast<float>(std::max<int32_t>(2, active_worlds / 2)), 0.12f * total_vis);
                    const float* ms = v->search_micro_scores.data() + static_cast<size_t>(e) * OBS_MAX_CANDS;
                    float best_tb_sc = best_q + micro_tb * ms[best_c];
                    int tb_c = best_c;
                    float tb_q = best_q;
                    for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                        if (visits[c] >= min_vis_tb && world_hits[c] >= min_wh) {
                            const float qc = q_centered[c];
                            if (qc >= best_q - micro_tb) {
                                const float sc = qc + micro_tb * ms[c];
                                if (sc > best_tb_sc + 1e-7f) {
                                    best_tb_sc = sc;
                                    tb_c = c;
                                    tb_q = qc;
                                }
                            }
                        }
                    }
                    best_c = tb_c;
                    best_q = tb_q;
                }
            }

            if (out_cand_indices) out_cand_indices[e] = best_c;
            if (out_best_q)       out_best_q[e]       = best_q;
            if (out_flipped)      out_flipped[e]      = (best_c != greedy_c) ? 1 : 0;
            if (out_pi_mcts) {
                float* pi_dst = out_pi_mcts + static_cast<size_t>(e) * OBS_MAX_CANDS;
                std::memset(pi_dst, 0, sizeof(float) * OBS_MAX_CANDS);
                const float alpha = std::clamp(sharp_alpha, 0.0f, 1.0f);
                if (total_vis > 0.0f && alpha < 1.0f) {
                    const float inv_tv = (1.0f - alpha) / total_vis;
                    for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                        if (visits[c] > 0.0f) pi_dst[c] = visits[c] * inv_tv;
                    }
                    if (best_c >= 0 && best_c < OBS_MAX_CANDS) pi_dst[best_c] += alpha;
                } else if (best_c >= 0 && best_c < OBS_MAX_CANDS) {
                    pi_dst[best_c] = 1.0f;
                }
            }
        }
    });

    if (hp_tb_band > 0.0f) {
        const int32_t lim = std::min<int32_t>(n_search, static_cast<int32_t>(v->search_hp_tb_flipped.size()));
        for (int32_t e = 0; e < lim; ++e) {
            v->stat_hp_tiebreak_flips += v->search_hp_tb_flipped[e];
        }
    }
}

STS2_API void s3_search_get_actions(
    SearchVecEnvV3* v,
    int32_t* out_cand_indices,
    float* out_best_q,
    uint8_t* out_flipped)
{
    s3_search_get_actions_impl(v, out_cand_indices, out_best_q, out_flipped, nullptr, 0.0f);
}

STS2_API void s3_search_get_actions_and_policy(
    SearchVecEnvV3* v,
    int32_t* out_cand_indices,
    float* out_best_q,
    uint8_t* out_flipped,
    float* out_pi_mcts,
    float sharp_alpha)
{
    s3_search_get_actions_impl(v, out_cand_indices, out_best_q, out_flipped, out_pi_mcts, sharp_alpha);
}


} // extern "C"
