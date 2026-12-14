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
    v->tf_caches.assign(n, TurnPlanCacheV3{});
    v->last_step_env_act.assign(n, -1);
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
    if (v->last_step_env_act.size() < v->envs.size()) v->last_step_env_act.assign(v->envs.size(), -1);
    for (auto& tr : v->trees) tr.reuse_valid = 0;
    uint64_t s = base_seed;
    for (int i = 0; i < n; ++i) { v->seeds[i] = Rng::splitmix64(s); v->last_step_env_act[i] = -1; }
    get_search_v3_pool().parallel_for(n, 32, [&](int s0, int e0) {
        for (int i = s0; i < e0; ++i) {
            const uint64_t rseed = Rng::splitmix64(v->seeds[i]);
            run_reset(v->envs[i], rseed, v->ascension, 0.0f, resolve_s3_character(v->character_mode, rseed), v->allow_cross_class != 0);
            v->combat_start_valid[i] = 0;
            v->fail_staged[i] = 0;
            if (static_cast<size_t>(i) < v->tf_caches.size()) v->tf_caches[i].clear();
        }
    });
}

STS2_API void s3_vec_set_character(SearchVecEnvV3* v, int32_t character_mode) {
    if (!v) return;
    v->character_mode = static_cast<uint8_t>(std::clamp(character_mode, 0, 7));
    const int n = static_cast<int>(v->envs.size());
    v->failed_combats.clear();
    if (v->last_step_env_act.size() < v->envs.size()) v->last_step_env_act.assign(v->envs.size(), -1);
    for (auto& tr : v->trees) tr.reuse_valid = 0;
    for (int i = 0; i < n; ++i) v->last_step_env_act[i] = -1;
    get_search_v3_pool().parallel_for(n, 32, [&](int s0, int e0) {
        for (int i = s0; i < e0; ++i) {
            const uint64_t rseed = Rng::splitmix64(v->seeds[i]);
            run_reset(v->envs[i], rseed, v->ascension, 0.0f, resolve_s3_character(v->character_mode, rseed), v->allow_cross_class != 0);
            v->combat_start_valid[i] = 0;
            v->fail_staged[i] = 0;
            if (static_cast<size_t>(i) < v->tf_caches.size()) v->tf_caches[i].clear();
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
                if (static_cast<size_t>(i) < v->last_step_env_act.size()) v->last_step_env_act[i] = -1;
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

            if (static_cast<size_t>(i) < v->last_step_env_act.size()) {
                v->last_step_env_act[i] = (!r.done && !sres.combat_ended && r.phase == PHASE_COMBAT &&
                                           !r.combat.done && r.combat.choice.mode == CHOICE_NONE)
                    ? env_act : -1;
            }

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
        if (static_cast<size_t>(k) < dst_v->last_step_env_act.size()) dst_v->last_step_env_act[k] = -1;
    }
    for (auto& tr : dst_v->trees) tr.reuse_valid = 0;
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
    const int32_t new_w = std::clamp<int32_t>(n_worlds, 1, 64);
    if (v->scfg.n_worlds != new_w) {
        for (auto& tr : v->trees) tr.reuse_valid = 0;
    }
    v->scfg.n_worlds           = new_w;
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

STS2_API void s3_search_configure_v4(
    SearchVecEnvV3* v,
    int32_t use_dom_prune,
    int32_t use_tree_reuse,
    int32_t early_stop_min_sims,
    int32_t ext_sims_per_world,
    float   relic_scale)
{
    if (!v) return;
    v->scfg.use_dom_prune       = std::clamp<int32_t>(use_dom_prune, 0, 4);
    v->scfg.use_tree_reuse      = use_tree_reuse ? 1 : 0;
    v->scfg.early_stop_min_sims = std::clamp<int32_t>(early_stop_min_sims, 0, 256);
    v->scfg.ext_sims_per_world  = std::clamp<int32_t>(ext_sims_per_world, 0, 256);
    v->scfg.relic_scale         = std::max<float>(0.0f, relic_scale);
    for (auto& tr : v->trees) tr.reuse_valid = 0;
}

STS2_API void s3_search_set_auto_chain(SearchVecEnvV3* v, int32_t enable) {
    if (!v) return;
    v->scfg.use_auto_chain = enable ? 1 : 0;
    for (auto& tr : v->trees) tr.reuse_valid = 0;
}

STS2_API void s3_search_set_potion_floor(SearchVecEnvV3* v, float floor_p) {
    if (!v) return;
    v->scfg.potion_prior_floor = std::clamp<float>(floor_p, 0.0f, 0.25f);
    for (auto& tr : v->trees) tr.reuse_valid = 0;
}

STS2_API void s3_search_set_boss_budget(SearchVecEnvV3* v, int32_t boss_base_sims, int32_t boss_ext_sims) {
    if (!v) return;
    v->scfg.boss_base_sims = std::clamp<int32_t>(boss_base_sims, 0, 256);
    v->scfg.boss_ext_sims  = std::clamp<int32_t>(boss_ext_sims, 0, 256);
    for (auto& tr : v->trees) tr.reuse_valid = 0;
}

STS2_API void s3_search_configure_v9(
    SearchVecEnvV3* v,
    int32_t use_zero_death,
    int32_t use_final_lethal,
    int32_t use_lethal_upgrade)
{
    if (!v) return;
    v->scfg.use_zero_death     = use_zero_death ? 1 : 0;
    v->scfg.use_final_lethal   = use_final_lethal ? 1 : 0;
    v->scfg.use_lethal_upgrade = use_lethal_upgrade ? 1 : 0;
    for (auto& tr : v->trees) tr.reuse_valid = 0;
}

STS2_API void s3_search_set_max_eot_depth(SearchVecEnvV3* v, int32_t max_eot_depth) {
    if (!v) return;
    v->scfg.max_eot_depth = std::clamp<int32_t>(max_eot_depth, 0, 16);
    for (auto& tr : v->trees) tr.reuse_valid = 0;
}

STS2_API void s3_search_set_boss_max_eot_depth(SearchVecEnvV3* v, int32_t boss_max_eot_depth) {
    if (!v) return;
    v->scfg.boss_max_eot_depth = std::clamp<int32_t>(boss_max_eot_depth, -1, 16);
    for (auto& tr : v->trees) tr.reuse_valid = 0;
}

STS2_API void s3_search_get_v9_stats(SearchVecEnvV3* v, uint64_t* out4) {
    if (!v || !out4) return;
    out4[0] = v->stat_zd_triggers;
    out4[1] = v->stat_zd_pruned;
    out4[2] = v->stat_final_lethal_hits;
    out4[3] = v->stat_lethal_upgrade_hits;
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
    v->stat_dom_pruned_edges = 0;
    v->stat_dom_guard_hits = 0;
    v->stat_tree_reuse_hits = 0;
    v->stat_tree_reuse_visits = 0;
    v->stat_early_stop_envs = 0;
    v->stat_ext_sims_envs = 0;
    v->stat_zd_triggers = 0;
    v->stat_zd_pruned = 0;
    v->stat_final_lethal_hits = 0;
    v->stat_lethal_upgrade_hits = 0;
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

STS2_API void s3_search_get_v4_stats(SearchVecEnvV3* v, uint64_t* out6) {
    if (!v || !out6) return;
    out6[0] = v->stat_dom_pruned_edges;
    out6[1] = v->stat_dom_guard_hits;
    out6[2] = v->stat_tree_reuse_hits;
    out6[3] = v->stat_tree_reuse_visits;
    out6[4] = v->stat_early_stop_envs;
    out6[5] = v->stat_ext_sims_envs;
}

// Zero-FP Root Pareto Blunder Guard (runs on ALL combat steps, even top1_p >= 0.85, 0 NN calls!):
//   - If only 1 undominated action survives -> sets out_override_mask[k]=1, out_override_cands[k]=unique_cand (0 NN calls!)
//   - If greedy_cands[k] is strictly dominated & >=2 undominated actions survive -> sets out_force_search[k]=1
//     (forces MCTS even on p=0.99 blunder turns) and writes dom_target into out_override_cands[k] as fallback.
STS2_API int32_t s3_search_root_blunder_guard(
    SearchVecEnvV3* v,
    const int32_t* env_ids,
    const int32_t* greedy_cands,
    int32_t count,
    uint8_t* out_override_mask,
    int32_t* out_override_cands,
    uint8_t* out_force_search)
{
    if (!v || count <= 0) return 0;
    std::vector<uint8_t> guard_hits(static_cast<size_t>(count), 0);
    std::vector<uint8_t> fl_hits(static_cast<size_t>(count), 0);
    std::vector<uint8_t> zd_trigs(static_cast<size_t>(count), 0);
    std::vector<uint8_t> zd_prns(static_cast<size_t>(count), 0);

    const bool use_dom = (v->scfg.use_dom_prune != 0);
    const bool use_zd  = (v->scfg.use_zero_death != 0);
    const bool use_fl  = (v->scfg.use_final_lethal != 0);

    get_search_v3_pool().parallel_for(count, 16, [&](int s0, int e0) {
        for (int k = s0; k < e0; ++k) {
            const int env_i = env_ids ? env_ids[k] : k;
            const int32_t g = greedy_cands ? greedy_cands[k] : 0;
            uint8_t ov_m = 0;
            int32_t ov_c = g;
            uint8_t fs = 0;
            uint8_t hit = 0;

            if (env_i >= 0 && static_cast<size_t>(env_i) < v->envs.size()) {
                const RunState& r = v->envs[env_i];
                if (!r.done && r.phase == PHASE_COMBAT && !r.combat.done && v->cur_num_legal[env_i] > 1)
                {
                    const bool is_choice = (r.combat.choice.mode != CHOICE_NONE);
                    const size_t base_c = static_cast<size_t>(env_i) * OBS_MAX_CANDS;
                    const uint8_t* mk = v->cur_cand_masks.data() + base_c;
                    const int32_t* ea = v->cur_cand_env_acts.data() + base_c;

                    // 1) Final-Boss Exact 1-Turn Lethal (incl. potions -> 100% Guaranteed Run Win, 0 NN calls!)
                    if (!is_choice && use_fl && tf_is_final_boss(r)) {
                        const int32_t la = solve_final_boss_lethal_v9(r, 384);
                        if (la >= 0) {
                            const int lc = tf_find_cand(mk, ea, la);
                            if (lc >= 0) {
                                ov_m = 1;
                                ov_c = lc;
                                fs = 0;
                                fl_hits[k] = 1;
                            }
                        }
                    }

                    // 1b) Zero-FP Safe 0-Potion Instant Lethal when use_dom_prune >= 2 (v11.9: Pass 2 only rescues END_TURN/Potion/Power!)
                    if (!is_choice && ov_m == 0 && v->scfg.use_dom_prune >= 2 && (get_guard_mask_v11() & 1u)) {
                        bool any_win = false;
                        const int32_t g_ea = (g >= 0 && g < OBS_MAX_CANDS && mk[g]) ? ea[g] : -1;
                        const bool allow_mc = ((get_guard_mask_v11() & 128u) != 0);
                        const int32_t safe_wc = find_safe_1card_lethal_v10(r, mk, ea, nullptr, any_win, g_ea, allow_mc);
                        if (safe_wc >= 0 && safe_wc < OBS_MAX_CANDS && mk[safe_wc]) {
                            ov_m = 1;
                            ov_c = safe_wc;
                            fs = 0;
                            if (safe_wc != g) hit = 1;
                        } else if (any_win && g >= 0 && g < OBS_MAX_CANDS && mk[g]) {
                            bool g_blunder = (ea[g] == 0 || is_combat_potion_action_v4(ea[g]));
                            if (!g_blunder && ea[g] >= 1 && ea[g] <= 60) {
                                const int gh = (ea[g] - 1) / 6;
                                if (gh < r.combat.player.hand.count &&
                                    get_effective_card_type(r.combat.player.hand.cards[gh],
                                                            get_card_meta(r.combat.player.hand.cards[gh].id)) == CT_POWER)
                                {
                                    g_blunder = true;
                                }
                            }
                            if (g_blunder) fs = 1;
                        }
                    }

                    // 2) Mathematically 0%-FP Zero-Death Lethal-Incoming Survival Guard
                    if (!is_choice && ov_m == 0 && use_zd) {
                        ZeroDeathMaskV9 zd{};
                        compute_zero_death_mask_v9(r, mk, ea, zd, 256);
                        if (zd.is_lethal_incoming) {
                            zd_trigs[k] = 1;
                            if (zd.pruned_cnt > 0) zd_prns[k] = static_cast<uint8_t>(std::min<int32_t>(255, zd.pruned_cnt));
                            if (zd.unique_cand >= 0) {
                                ov_m = 1;
                                ov_c = zd.unique_cand;
                                fs = 0;
                                if (zd.unique_cand != g) hit = 1;
                            } else if (zd.force_search) {
                                fs = 1;
                                if (g >= 0 && g < OBS_MAX_CANDS && !zd.keep[g]) {
                                    // Fallback to first kept surviving action in case search is disabled (0ply!)
                                    for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                                        if (zd.keep[c] && (zd.card_surv[c] || zd.pot_surv[c])) { ov_c = c; break; }
                                    }
                                    if (ov_c == g) {
                                        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                                            if (zd.keep[c]) { ov_c = c; break; }
                                        }
                                    }
                                    hit = 1;
                                }
                            }
                        }
                    }

                    // 3) Laser-Surgical Zero-FP Tactical Blunder Guards (use_dom==1: v4 skill guard; use_dom>=2: v11.1 full guards!)
                    if (ov_m == 0 && use_dom && v->scfg.use_dom_prune >= 2 && fs == 0) {
                        RootParetoMaskV4 pm{};
                        bool tac_fs = false;
                        compute_root_tactical_guards_v10(r, mk, ea, g, pm, tac_fs, nullptr, nullptr);
                        if (tac_fs) fs = 1;
                        if (pm.pruned_cnt > 0 && pm.kept_cnt > 0) {
                            if (pm.unique_cand >= 0) {
                                ov_m = 1;
                                ov_c = pm.unique_cand;
                                fs = 0;
                                if (pm.unique_cand != g) hit = 1;
                            } else if (g >= 0 && g < OBS_MAX_CANDS && !pm.keep[g]) {
                                ov_m = 0;
                                ov_c = (pm.dom_target[g] >= 0 && pm.keep[pm.dom_target[g]]) ? pm.dom_target[g] : g;
                                fs = 1;
                                hit = 1;
                            }
                        }
                    } else if (ov_m == 0 && use_dom && v->scfg.use_dom_prune == 1) {
                        RootParetoMaskV4 pm{};
                        compute_root_pareto_mask_v4(r, mk, ea, pm);
                        if (pm.pruned_cnt > 0) {
                            if (pm.unique_cand >= 0) {
                                ov_m = 1;
                                ov_c = pm.unique_cand;
                                fs = 0;
                                if (pm.unique_cand != g) hit = 1;
                            } else if (g >= 0 && g < OBS_MAX_CANDS && !pm.keep[g]) {
                                ov_m = 0;
                                ov_c = (pm.dom_target[g] >= 0) ? pm.dom_target[g] : g;
                                fs = 1;
                                hit = 1;
                            }
                        }
                    }

                    // 4) Carry-over relic priming trigger on non-Final-Boss lethal turns
                    if (!is_choice && ov_m == 0 && fs == 0 && v->scfg.relic_scale > 0.0f &&
                        g >= 0 && g < OBS_MAX_CANDS && mk[g] &&
                        has_unprimed_carryover_relic_v4(r) &&
                        action_ends_combat_win_v4(r, ea[g]))
                    {
                        fs = 1;
                    }
                } else if (!r.done && r.phase == PHASE_COMBAT && !r.combat.done &&
                           r.combat.choice.mode != CHOICE_NONE && v->cur_num_legal[env_i] > 1 &&
                           use_dom && v->scfg.use_dom_prune >= 2)
                {
                    // Guard 11 (v12.0): Zero-FP Hand-Choice Tactical Guard (Discard/Exhaust/Upgrade pure junk!)
                    const size_t base_c = static_cast<size_t>(env_i) * OBS_MAX_CANDS;
                    const uint8_t* mk = v->cur_cand_masks.data() + base_c;
                    const int32_t* ea = v->cur_cand_env_acts.data() + base_c;
                    RootParetoMaskV4 pm{};
                    compute_choice_tactical_guards_v12(r, mk, ea, pm);
                    if (pm.pruned_cnt > 0 && pm.kept_cnt > 0) {
                        if (pm.unique_cand >= 0) {
                            ov_m = 1;
                            ov_c = pm.unique_cand;
                            fs = 0;
                            if (pm.unique_cand != g) hit = 1;
                        } else if (g >= 0 && g < OBS_MAX_CANDS && !pm.keep[g]) {
                            ov_m = 0;
                            ov_c = g;
                            for (int c = 0; c < OBS_MAX_CANDS; ++c) { if (pm.keep[c]) { ov_c = c; break; } }
                            fs = 1;
                            hit = 1;
                        }
                    }
                }
            }
            if (out_override_mask)  out_override_mask[k]  = ov_m;
            if (out_override_cands) out_override_cands[k] = ov_c;
            if (out_force_search)   out_force_search[k]   = fs;
            guard_hits[k] = hit;
        }
    });

    int32_t n_hits = 0;
    for (int k = 0; k < count; ++k) {
        n_hits += guard_hits[k];
        v->stat_final_lethal_hits += fl_hits[k];
        v->stat_zd_triggers += zd_trigs[k];
        v->stat_zd_pruned += zd_prns[k];
    }
    v->stat_dom_guard_hits += static_cast<uint64_t>(n_hits);
    return n_hits;
}

// Post-Decision Zero-HP-Loss Carry-Over Relic & Meta-Card Lethal Upgrader (Strict No-S/L, 0 NN calls, 0% FP!):
//   Runs ONLY when the already-chosen action deterministically wins a non-Final-Boss combat RIGHT NOW.
//   Upgrades to a strictly higher (final_hp, meta_gain, carry_over_relic_score) 0-potion deterministic lethal!
STS2_API int32_t s3_search_post_lethal_upgrade(
    SearchVecEnvV3* v,
    const int32_t* env_ids,
    int32_t* inout_cands,
    int32_t count)
{
    if (!v || !inout_cands || count <= 0 || v->scfg.use_lethal_upgrade == 0) return 0;
    std::vector<uint8_t> upg_hits(static_cast<size_t>(count), 0);

    get_search_v3_pool().parallel_for(count, 16, [&](int s0, int e0) {
        for (int k = s0; k < e0; ++k) {
            const int env_i = env_ids ? env_ids[k] : k;
            if (env_i < 0 || static_cast<size_t>(env_i) >= v->envs.size()) continue;
            const RunState& r = v->envs[env_i];
            if (r.done || r.phase != PHASE_COMBAT || r.combat.done || r.combat.choice.mode != CHOICE_NONE) continue;
            if (tf_is_final_boss(r)) continue;
            const int32_t c = inout_cands[k];
            if (c < 0 || c >= OBS_MAX_CANDS) continue;
            const size_t base_c = static_cast<size_t>(env_i) * OBS_MAX_CANDS;
            const uint8_t* mk = v->cur_cand_masks.data() + base_c;
            const int32_t* ea = v->cur_cand_env_acts.data() + base_c;
            if (!mk[c]) continue;
            const int32_t upg_ea = upgrade_lethal_action_v9(r, ea[c], 256);
            if (upg_ea >= 0) {
                const int uc = tf_find_cand(mk, ea, upg_ea);
                if (uc >= 0 && uc != c) {
                    inout_cands[k] = uc;
                    upg_hits[k] = 1;
                }
            }
        }
    });

    int32_t total = 0;
    for (int k = 0; k < count; ++k) total += upg_hits[k];
    v->stat_lethal_upgrade_hits += static_cast<uint64_t>(total);
    return total;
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
                    emit_p ? (priv_tok_feats + sb * PRIV_MAX_TOKENS * PRIV_TOK_F) : nullptr,
                    v->map_dag_v32 != 0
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
    int32_t max_env_id = 0;
    for (int e = 0; e < n_search; ++e) {
        if (search_env_ids[e] > max_env_id) max_env_id = search_env_ids[e];
    }
    v->active_n_search = n_search;
    v->ensure_search_buffers(n_search, max_env_id);
    std::memcpy(v->search_env_ids.data(), search_env_ids, static_cast<size_t>(n_search) * sizeof(int32_t));

    const int32_t W = v->scfg.n_worlds;
    const int32_t total_trees = n_search * W;
    const bool use_tt = (v->scfg.use_tt != 0);
    const bool use_micro = (v->scfg.micro_tiebreak > 0.0f);
    const bool use_dom = (v->scfg.use_dom_prune != 0);
    const bool use_zd  = (v->scfg.use_zero_death != 0);
    const bool use_reuse = (v->scfg.use_tree_reuse != 0 && src_envs == v->envs.data());

    // Compute Zero-FP Root Pareto masks, v11.1 Tactical Prior Floors & Zero-Death survival masks in parallel
    std::fill(v->search_root_has_tac_pfloor.begin(), v->search_root_has_tac_pfloor.begin() + n_search, 0);
    if (use_dom || use_zd) {
        get_search_v3_pool().parallel_for(n_search, 16, [&](int s0, int e0) {
            for (int e = s0; e < e0; ++e) {
                const int env_i = search_env_ids[e];
                const size_t base_c = static_cast<size_t>(env_i) * OBS_MAX_CANDS;
                const uint8_t* mk = src_cand_masks + base_c;
                const int32_t* ea = src_cand_env_acts + base_c;
                const float* lg = root_logits + static_cast<size_t>(e) * OBS_MAX_CANDS;
                int raw_g = 0;
                float raw_gl = -1e30f;
                for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                    if (mk[c] && lg[c] > raw_gl) { raw_gl = lg[c]; raw_g = c; }
                }
                if (use_zd) {
                    compute_zero_death_mask_v9(src_envs[env_i], mk, ea, v->search_root_zd[e], 256);
                } else {
                    v->search_root_zd[e].is_lethal_incoming = 0;
                }
                const bool is_zd_lethal = (use_zd && v->search_root_zd[e].is_lethal_incoming != 0);
                if (use_dom && v->scfg.use_dom_prune >= 2 && !is_zd_lethal) {
                    bool dummy_fs = false;
                    bool has_pf = false;
                    float* pf_ptr = v->search_root_tac_pfloor.data() + static_cast<size_t>(e) * OBS_MAX_CANDS;
                    std::memset(pf_ptr, 0, sizeof(float) * OBS_MAX_CANDS);
                    compute_root_tactical_guards_v10(
                        src_envs[env_i], mk, ea, raw_g, v->search_root_pm[e], dummy_fs, pf_ptr, &has_pf);
                    v->search_root_has_tac_pfloor[e] = has_pf ? 1 : 0;
                } else if (use_dom && v->scfg.use_dom_prune == 1) {
                    compute_root_pareto_mask_v4(src_envs[env_i], mk, ea, v->search_root_pm[e]);
                } else {
                    RootParetoMaskV4& pm = v->search_root_pm[e];
                    pm = RootParetoMaskV4{};
                    for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                        pm.keep[c] = mk[c] ? 1 : 0;
                        pm.dom_target[c] = -1;
                        if (mk[c]) pm.kept_cnt++;
                    }
                }
                if (is_zd_lethal) {
                    ZeroDeathMaskV9& zd = v->search_root_zd[e];
                    if (zd.pruned_cnt > 0) {
                        RootParetoMaskV4& pm = v->search_root_pm[e];
                        int new_kept = 0;
                        int new_uniq = -1;
                        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                            if (mk[c] && pm.keep[c] && !zd.keep[c]) {
                                pm.keep[c] = 0;
                                pm.dom_target[c] = -1; // Renormalize over surviving moves!
                                pm.pruned_cnt++;
                            }
                            if (mk[c] && pm.keep[c]) { new_kept++; new_uniq = c; }
                        }
                        if (new_kept > 0) {
                            pm.kept_cnt = new_kept;
                            pm.unique_cand = (new_kept == 1) ? new_uniq : -1;
                        } else {
                            pm.pruned_cnt = 0;
                            pm.kept_cnt = 0;
                            pm.unique_cand = -1;
                            for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                                pm.keep[c] = (mk[c] && zd.keep[c]) ? 1 : 0;
                                pm.dom_target[c] = -1;
                                if (mk[c] && !pm.keep[c]) pm.pruned_cnt++;
                                if (pm.keep[c]) { pm.kept_cnt++; pm.unique_cand = c; }
                            }
                            if (pm.kept_cnt != 1) pm.unique_cand = -1;
                        }
                    }
                }
            }
        });
        for (int e = 0; e < n_search; ++e) {
            v->stat_dom_pruned_edges += static_cast<uint64_t>(v->search_root_pm[e].pruned_cnt);
        }
    }

    for (int e = 0; e < n_search; ++e) {
        const int env_i = search_env_ids[e];
        const size_t base_c = static_cast<size_t>(env_i) * OBS_MAX_CANDS;
        const uint8_t* mk = src_cand_masks + base_c;
        const int32_t* ea_arr = src_cand_env_acts + base_c;
        const float* lg = root_logits + static_cast<size_t>(e) * OBS_MAX_CANDS;
        float* rp_out = v->search_raw_probs.data() + static_cast<size_t>(e) * OBS_MAX_CANDS;
        std::memset(rp_out, 0, sizeof(float) * OBS_MAX_CANDS);

        const RootParetoMaskV4* rpm = ((use_dom || use_zd) && v->search_root_pm[e].pruned_cnt > 0) ? &v->search_root_pm[e] : nullptr;

        int best_c = 0;
        float best_l = -1e30f;
        int best_kept_c = -1;
        float best_kept_l = -1e30f;
        int legal_cnt = 0;
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (mk[c]) {
                legal_cnt++;
                if (lg[c] > best_l) {
                    best_l = lg[c];
                    best_c = c;
                }
                if ((!rpm || rpm->keep[c]) && lg[c] > best_kept_l) {
                    best_kept_l = lg[c];
                    best_kept_c = c;
                }
            }
        }
        v->search_greedy_cands[e] = static_cast<uint8_t>((best_kept_c >= 0) ? best_kept_c : best_c);
        v->search_env_done[e] = 0;
        const uint8_t is_b = (room_kind_of(src_envs[env_i]) == 2) ? 1 : 0;
        v->search_env_is_boss[e] = is_b;
        v->search_env_is_final_boss[e] = tf_is_final_boss(src_envs[env_i]) ? 1 : 0;
        v->search_env_budget[e] = (is_b && v->scfg.boss_base_sims > 0)
            ? v->scfg.boss_base_sims
            : v->scfg.max_sims_per_world;
        v->search_env_sims_run[e] = 0;

        // Compute untempered (T=1.0) softmax raw probabilities (+ root Pareto prior transfer & canonical dedup)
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
            float eff_raw_p[OBS_MAX_CANDS] = {};
            for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                if (!mk[c]) continue;
                const float pc = raw_p[c] * inv_sum;
                if (rpm && !rpm->keep[c]) {
                    const int8_t dt = rpm->dom_target[c];
                    if (dt >= 0 && dt < OBS_MAX_CANDS && rpm->keep[dt]) {
                        eff_raw_p[dt] += pc;
                    }
                } else {
                    eff_raw_p[c] += pc;
                }
            }
            if (rpm) {
                renormalize_rpm_priors_v12(mk, ea_arr, *rpm, eff_raw_p);
                // Recompute search_greedy_cands from post-renorm eff_raw_p so tiny-prior potions NEVER become greedy!
                int best_ep_c = -1;
                float best_ep_v = -1.0f;
                for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                    if (mk[c] && rpm->keep[c] && eff_raw_p[c] > best_ep_v) {
                        best_ep_v = eff_raw_p[c];
                        best_ep_c = c;
                    }
                }
                if (best_ep_c >= 0) v->search_greedy_cands[e] = static_cast<uint8_t>(best_ep_c);
            }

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
                if (rpm && !rpm->keep[c]) continue;
                const float pc = eff_raw_p[c];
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
            if (v->search_root_has_tac_pfloor[e]) {
                const float* pf_ptr = v->search_root_tac_pfloor.data() + static_cast<size_t>(e) * OBS_MAX_CANDS;
                for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                    if (pf_ptr[c] > rp_out[c]) rp_out[c] = pf_ptr[c];
                }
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
            const int tidx = env_i * W + w;
            const RunState& src = src_envs[env_i];
            const size_t base_c = static_cast<size_t>(env_i) * OBS_MAX_CANDS;
            const RootParetoMaskV4* rpm = ((use_dom || use_zd) && v->search_root_pm[e_local].pruned_cnt > 0)
                ? &v->search_root_pm[e_local] : nullptr;
            const bool zd_lethal_root = (use_zd && v->search_root_zd[e_local].is_lethal_incoming != 0);
            const bool tac_pf_root = (!zd_lethal_root && v->search_root_has_tac_pfloor[e_local] != 0);
            const float* zd_pfloor = zd_lethal_root
                ? v->search_root_zd[e_local].prior_floor
                : (tac_pf_root ? (v->search_root_tac_pfloor.data() + static_cast<size_t>(e_local) * OBS_MAX_CANDS) : nullptr);

            WorldTreeV3& tr = v->trees[tidx];
            tr.reuse_hit_last = 0;
            tr.reuse_vis_last = 0;

            // Attempt Strict No-S/L Same-Turn Subtree Reuse (disabled on lethal-incoming or tactical-floor turns!)
            bool reused = false;
            if (use_reuse && !zd_lethal_root && !tac_pf_root && tr.reuse_valid && !tr.nodes.empty() &&
                static_cast<size_t>(env_i) < v->last_step_env_act.size())
            {
                const int32_t last_act = v->last_step_env_act[env_i];
                if (last_act >= 1 && !src.done && src.phase == PHASE_COMBAT && !src.combat.done &&
                    src.combat.choice.mode == CHOICE_NONE &&
                    tr.reuse_act == src.act && tr.reuse_floor == src.floor &&
                    tr.reuse_round == src.combat.round_num && tr.reuse_turn == src.combat.player.turn_num)
                {
                    const SearchNodeV3& prev_root = tr.nodes[0];
                    int32_t matched_child = -1;
                    for (int k = 0; k < prev_root.num_edges; ++k) {
                        const SearchEdgeV3& oe = tr.edges[prev_root.edge_offset + k];
                        if (oe.env_act == last_act && oe.child > 0) {
                            matched_child = oe.child;
                            break;
                        }
                    }
                    // Also check canonical duplicate card match on previous root hand
                    if (matched_child < 0 && last_act >= 1 && last_act <= 60) {
                        const int lh = (last_act - 1) / 6;
                        const int lt = (last_act - 1) % 6;
                        if (lh >= 0 && lh < prev_root.state.combat.player.hand.count) {
                            const CardInstance& lcard = prev_root.state.combat.player.hand.cards[lh];
                            for (int k = 0; k < prev_root.num_edges; ++k) {
                                const SearchEdgeV3& oe = tr.edges[prev_root.edge_offset + k];
                                if (oe.child > 0 && oe.env_act >= 1 && oe.env_act <= 60 && ((oe.env_act - 1) % 6) == lt) {
                                    const int oh = (oe.env_act - 1) / 6;
                                    if (oh >= 0 && oh < prev_root.state.combat.player.hand.count &&
                                        card_canonical_eq(lcard, prev_root.state.combat.player.hand.cards[oh]))
                                    {
                                        matched_child = oe.child;
                                        break;
                                    }
                                }
                            }
                        }
                    }
                    if (matched_child > 0) {
                        const int32_t rv = tr.reroot_subtree_v4(
                            matched_child,
                            src,
                            src_cand_masks + base_c,
                            src_cand_env_acts + base_c,
                            rpm,
                            use_tt);
                        if (rv > 0) {
                            reused = true;
                            tr.reuse_hit_last = 1;
                            tr.reuse_vis_last = tr.root_edge_visits();
                        }
                    }
                }
            }

            if (!reused) {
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
                    expand_node_edges_v3(
                        tr,
                        0,
                        root_logits + static_cast<size_t>(e_local) * OBS_MAX_CANDS,
                        root_values[e_local],
                        src_cand_masks + base_c,
                        src_cand_env_acts + base_c,
                        v->scfg,
                        0.0f,
                        rpm,
                        zd_pfloor);
                }
            }

            // Record Strict No-S/L reuse metadata for the next step
            if (!tr.nodes.empty() && tr.nodes[0].expanded && !tr.nodes[0].terminal &&
                tr.nodes[0].state.phase == PHASE_COMBAT && !tr.nodes[0].state.combat.done &&
                tr.nodes[0].state.combat.choice.mode == CHOICE_NONE)
            {
                tr.reuse_valid = 1;
                tr.reuse_act   = src.act;
                tr.reuse_floor = src.floor;
                tr.reuse_round = src.combat.round_num;
                tr.reuse_turn  = src.combat.player.turn_num;
            } else {
                tr.reuse_valid = 0;
            }
        }
    });

    if (use_reuse) {
        for (int e = 0; e < n_search; ++e) {
            const int env_i = v->search_env_ids[e];
            for (int w = 0; w < W; ++w) {
                const WorldTreeV3& tr = v->trees[env_i * W + w];
                if (tr.reuse_hit_last) {
                    v->stat_tree_reuse_hits++;
                    v->stat_tree_reuse_visits += static_cast<uint64_t>(std::max<int32_t>(0, tr.reuse_vis_last));
                }
            }
        }
    }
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
    const int32_t n_search = v->active_n_search;
    const int32_t W = v->scfg.n_worlds;
    const int32_t total_trees = n_search * W;
    const bool use_tt = (v->scfg.use_tt != 0);
    const bool use_loop_ff = (v->scfg.use_loop_ff != 0);
    const bool use_micro = (v->scfg.micro_tiebreak > 0.0f);
    const bool use_auto_chain = (v->scfg.use_auto_chain != 0);
    const int32_t es_min = v->scfg.early_stop_min_sims;
    const int32_t ext_max = v->scfg.ext_sims_per_world;
    const int32_t base_max = v->scfg.max_sims_per_world;
    const float hp_tb_band = v->scfg.hp_tiebreak_band;
    const float hp_tb_min_v = v->scfg.hp_tiebreak_min_v;

    // Phase 0: Check per-env adaptive extension, exact visit/Q/HP-lock early-stop, and budget completion
    int32_t any_active = 0;
    for (int e = 0; e < n_search; ++e) {
        if (v->search_env_done[e]) continue;
        const int env_i = v->search_env_ids[e];
        // Compute per-world target budget: fresh worlds use cur_budget; reused worlds always get >=4 fresh sims, capped at bgt+4!
        const int32_t cur_budget_pre = v->search_env_budget[e];
        auto world_target = [&](const WorldTreeV3& tr, int32_t bgt) noexcept -> int32_t {
            if (tr.reuse_hit_last) {
                const int32_t min_f = std::min<int32_t>(4, bgt);
                return std::max<int32_t>(bgt, std::min<int32_t>(tr.reuse_vis_last, bgt) + min_f);
            }
            return bgt;
        };

        int32_t min_w_vis = 1000000;
        int32_t max_edges = 0;
        float visits[OBS_MAX_CANDS] = {};
        float adv_sum[OBS_MAX_CANDS] = {};
        float hp_adv_sum[OBS_MAX_CANDS] = {};
        float v_all_sum = 0.0f;
        float hp_all_sum = 0.0f;
        int32_t active_worlds = 0;
        int32_t w_best_c[64];
        int32_t w_vis_arr[64];
        int32_t w_tgt_arr[64];

        for (int w = 0; w < W; ++w) {
            const WorldTreeV3& tr = v->trees[env_i * W + w];
            w_tgt_arr[w] = world_target(tr, cur_budget_pre);
            if (tr.nodes.empty() || !tr.nodes[0].expanded || tr.nodes[0].terminal) {
                w_vis_arr[w] = w_tgt_arr[w];
                w_best_c[w] = -1;
                continue;
            }
            const SearchNodeV3& root = tr.nodes[0];
            if (root.num_edges > max_edges) max_edges = root.num_edges;
            int32_t wv = 0;
            float w_q_sum = 0.0f;
            float w_hp_sum = 0.0f;
            float edge_q[OBS_MAX_CANDS];
            float edge_hp[OBS_MAX_CANDS];
            int32_t best_wk = -1;
            int32_t best_wv = -1;
            for (int k = 0; k < root.num_edges; ++k) {
                const SearchEdgeV3& ed = tr.edges[root.edge_offset + k];
                if (ed.visits > 0) {
                    float qk = 0.0f, hpk = 0.0f;
                    if (use_tt && ed.child >= 0 && tr.nodes[ed.child].visits > 0) {
                        const float g = ed.is_end_turn ? v->scfg.gamma_turn : 1.0f;
                        const float g_hp = ed.is_end_turn ? 0.999f : 1.0f;
                        qk = ed.step_reward + g * (tr.nodes[ed.child].value_sum / static_cast<float>(tr.nodes[ed.child].visits));
                        hpk = g_hp * (tr.nodes[ed.child].hp_sum / static_cast<float>(tr.nodes[ed.child].visits));
                    } else {
                        qk = ed.value_sum / static_cast<float>(ed.visits);
                        hpk = ed.hp_sum / static_cast<float>(ed.visits);
                    }
                    edge_q[k] = qk;
                    edge_hp[k] = hpk;
                    wv += ed.visits;
                    w_q_sum += static_cast<float>(ed.visits) * qk;
                    w_hp_sum += static_cast<float>(ed.visits) * hpk;
                    if (ed.visits > best_wv) { best_wv = ed.visits; best_wk = ed.cand_idx; }
                } else {
                    edge_q[k] = 0.0f;
                    edge_hp[k] = 0.0f;
                }
            }
            w_vis_arr[w] = wv;
            w_best_c[w] = best_wk;
            if (wv < min_w_vis) min_w_vis = wv;
            if (wv > 0) {
                const float v_w = w_q_sum / static_cast<float>(wv);
                const float hp_w = w_hp_sum / static_cast<float>(wv);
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
                    }
                }
            }
        }
        if (max_edges <= 1 || min_w_vis == 1000000) {
            v->search_env_done[e] = 1;
            continue;
        }

        // Compute top-2 visits and world-centered shrunk Q / HP
        int32_t c1 = -1, c2 = -1;
        float v1 = 0.0f, v2 = 0.0f, total_vis = 0.0f;
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            total_vis += visits[c];
            if (visits[c] > v1) { v2 = v1; c2 = c1; v1 = visits[c]; c1 = c; }
            else if (visits[c] > v2) { v2 = visits[c]; c2 = c; }
        }
        const float v_all = (active_worlds > 0) ? (v_all_sum / static_cast<float>(active_worlds)) : 0.0f;
        const float hp_all = (active_worlds > 0) ? (hp_all_sum / static_cast<float>(active_worlds)) : 0.0f;
        const float shrink_tau = 0.5f * static_cast<float>(std::max<int32_t>(1, active_worlds));

        auto get_qc = [&](int c) noexcept -> float { return v_all + (adv_sum[c] / std::max<float>(1.0f, visits[c])); };
        auto get_qs = [&](int c) noexcept -> float { return v_all + (adv_sum[c] / (visits[c] + shrink_tau)); };
        auto get_hps = [&](int c) noexcept -> float { return hp_all + (hp_adv_sum[c] / (visits[c] + shrink_tau)); };

        // 1) Adaptive Extension Check: when reaching env_base on contested / Boss / tough turns, extend to env_ext!
        const int32_t env_base = (v->search_env_is_boss[e] && v->scfg.boss_base_sims > 0)
            ? v->scfg.boss_base_sims : base_max;
        const int32_t env_ext  = (v->search_env_is_boss[e] && v->scfg.boss_ext_sims > 0)
            ? v->scfg.boss_ext_sims : ext_max;
        if (env_ext > env_base && v->search_env_budget[e] == env_base && min_w_vis >= env_base && total_vis > 0.0f && c1 >= 0) {
            bool need_ext = false;
            const float split_thr = v->search_env_is_boss[e] ? 0.25f : 0.30f;
            if (v2 >= split_thr * total_vis) need_ext = true;
            if (!need_ext && (v->search_env_is_boss[e] || v_all < 0.72f) && v1 < 0.80f * total_vis) need_ext = true;
            if (!need_ext) {
                const float qs1 = get_qs(c1);
                for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                    if (c != c1 && visits[c] >= 0.15f * total_vis && get_qs(c) > qs1 - 0.005f) {
                        need_ext = true;
                        break;
                    }
                }
            }
            if (need_ext) {
                v->search_env_budget[e] = env_ext;
                v->stat_ext_sims_envs++;
                for (int w = 0; w < W; ++w) {
                    w_tgt_arr[w] = world_target(v->trees[env_i * W + w], env_ext);
                }
            }
        }

        // 2) Budget completion check (per-world target accounts for min_fresh=4 on reused subtrees!)
        int32_t rem_tot = 0;
        for (int w = 0; w < W; ++w) {
            if (w_vis_arr[w] < w_tgt_arr[w]) rem_tot += (w_tgt_arr[w] - w_vis_arr[w]);
        }
        if (rem_tot <= 0) {
            v->search_env_done[e] = 1;
            continue;
        }

        // 3) Strict Exact Mathematical Early-Stop for select_mode=5/6 + hp_tb (ZERO premature cutoffs!):
        //    Any challenger c != c1 can flip via consensus Q override (20%) or hp_tb (15%) if visits[c] + rem_tot >= 0.15 * final_tot.
        //    Only stop when v1 > v2 + rem_tot AND no challenger can reach 15% (unless already crushed by >0.025 Q across >=W visits!).
        if (es_min > 0 && v->search_env_sims_run[e] >= 4 && min_w_vis >= es_min && total_vis > 0.0f && c1 >= 0) {
            const float final_tot = total_vis + static_cast<float>(rem_tot);
            const float thresh_15 = 0.15f * final_tot;
            const float qs1 = get_qs(c1);
            bool locked = (v1 > v2 + static_cast<float>(rem_tot));
            if (locked) {
                for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                    if (c == c1) continue;
                    if (visits[c] + static_cast<float>(rem_tot) >= thresh_15) {
                        // Could still reach 15% visits! Only allow stop if already well-sampled & clearly crushed in Q!
                        if (visits[c] < static_cast<float>(W) || get_qs(c) >= qs1 - 0.025f) {
                            locked = false;
                            break;
                        }
                    }
                }
            }
            if (locked) {
                v->search_env_done[e] = 1;
                v->stat_early_stop_envs++;
                continue;
            }
        }
        v->search_env_sims_run[e]++;
        any_active++;
    }
    if (any_active == 0) return -1;

    // Phase 1: Parallel tree/DAG descent & terminal backprop across active trees
    get_search_v3_pool().parallel_for(total_trees, 32, [&](int s0, int e0) {
        for (int idx = s0; idx < e0; ++idx) {
            const int e_local = idx / W;
            const int w = idx % W;
            const int env_i = v->search_env_ids[e_local];
            WorldTreeV3& tr = v->trees[env_i * W + w];
            tr.pending_leaf = -1;
            if (v->search_env_done[e_local] || tr.nodes.empty()) continue;
            const int32_t bgt = v->search_env_budget[e_local];
            const int32_t w_tgt = tr.reuse_hit_last
                ? std::max<int32_t>(bgt, std::min<int32_t>(tr.reuse_vis_last, bgt) + std::min<int32_t>(4, bgt))
                : bgt;
            if (tr.root_edge_visits() >= w_tgt) continue;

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
                    StepResult sres = run_step_ext(child.state, env_act);

                    // Exact step reward along edge: rew_win (1.0 on Act 3 Boss 2 run win) + optional w_mile * rew_mile
                    float sr = sres.rew_win + v->scfg.w_mile * sres.rew_mile;
                    bool combat_ended_step = (sres.combat_ended != 0);

                    // 100%-Lossless Forced-END_TURN Auto-Chaining (0 NN calls, +1 full turn horizon!):
                    // Whenever playing a card leaves ZERO playable cards & ZERO usable potions (only END_TURN legal),
                    // immediately resolve END_TURN in C++ so Poison/Orb/Doom lethal, Orichalcum, Enemy damage, and
                    // Turn t+1 hand are seen immediately without burning a wasted NN evaluation on a 1-action node!
                    if (use_auto_chain) {
                        for (int ch_it = 0; ch_it < 2; ++ch_it) {
                            if (child.state.done || combat_ended_step || child.state.phase != PHASE_COMBAT) break;
                            if (!is_forced_end_turn(child.state.combat)) break;
                            const StepResult sres_et = run_step_ext(child.state, 0);
                            sr += sres_et.rew_win + v->scfg.w_mile * sres_et.rew_mile;
                            tr.edges[best_e].is_end_turn = 1;
                            if (sres_et.combat_ended) combat_ended_step = true;
                        }
                    }

                    if (child.state.done && child.state.won && v->scfg.w_hp != 0.0f) {
                        sr += v->scfg.w_hp * state_hp_frac(child.state);
                    }
                    tr.edges[best_e].step_reward = sr;

                    if (child.state.done) {
                        // Run finished (won or died): step_reward ALREADY holds exact terminal reward (1.0 win / 0.0 loss)
                        child.terminal = 1;
                        child.terminal_val = 0.0f;
                        child.terminal_hp = child.state.won ? state_hp_frac(child.state) : 0.0f;
                    } else if (combat_ended_step || child.state.phase != PHASE_COMBAT) {
                        // Won this combat (moved to rewards/map or Act 3 Boss 2):
                        // Evaluate V_win(s_post_combat) ONCE via NN (public!), then cache as terminal leaf!
                        child.combat_end_leaf = 1;
                    } else if ([&]() noexcept -> bool {
                                   const int32_t eff_eot = (v->search_env_is_boss[e_local] && v->scfg.boss_max_eot_depth >= 0)
                                       ? v->scfg.boss_max_eot_depth
                                       : v->scfg.max_eot_depth;
                                   return eff_eot > 0 &&
                                          tr.nodes[0].state.phase == PHASE_COMBAT &&
                                          (static_cast<int32_t>(child.state.combat.player.turn_num) -
                                           static_cast<int32_t>(tr.nodes[0].state.combat.player.turn_num)) >= eff_eot;
                               }()) {
                        // Anti-Clairvoyance Cross-Turn Horizon Cap: stop expanding at Turn t + eff_eot!
                        child.horizon_leaf = 1;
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

    // Serial deterministic compaction: strictly ascending (e_local, w) order
    int32_t batch_cnt = 0;
    for (int32_t e_local = 0; e_local < n_search; ++e_local) {
        if (v->search_env_done[e_local]) continue;
        const int32_t env_i = v->search_env_ids[e_local];
        for (int32_t w = 0; w < W; ++w) {
            const int32_t tidx = env_i * W + w;
            if (v->trees[tidx].pending_leaf >= 0) {
                v->leaf_tree_idx[batch_cnt++] = tidx;
            }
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
                    emit_p ? (priv_tok_feats + sb * PRIV_MAX_TOKENS * PRIV_TOK_F) : nullptr,
                    v->map_dag_v32 != 0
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
    for (int32_t e = 0; e < n_search; ++e) {
        const int32_t env_i = v->search_env_ids[e];
        for (int32_t w = 0; w < W; ++w) {
            const int32_t tidx = env_i * W + w;
            v->stat_tt_lookups   += v->trees[tidx].tt_lookups;
            v->stat_tt_hits      += v->trees[tidx].tt_hits;
            v->stat_loop_ff_hits += v->trees[tidx].loop_ff_hits;
        }
    }

    get_search_v3_pool().parallel_for(n_search, 32, [&](int s0, int e0) {
        for (int e = s0; e < e0; ++e) {
            const int env_i = v->search_env_ids[e];
            float visits[OBS_MAX_CANDS]     = {};
            float adv_sum[OBS_MAX_CANDS]    = {};
            float adv_win_sum[OBS_MAX_CANDS] = {};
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

            // Within-world baseline-centered EQUAL-WORLD aggregation (eliminates Simpson's Paradox AND tree-reuse cross-world vote bias!)
            float sum_w_vis = 0.0f;
            for (int w = 0; w < W; ++w) {
                const WorldTreeV3& tr = v->trees[env_i * W + w];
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
                    const float inv_wv = 1.0f / w_vis;
                    v_all_sum += v_w;
                    hp_all_sum += hp_w;
                    sum_w_vis += w_vis;
                    active_worlds++;
                    for (int k = 0; k < root.num_edges; ++k) {
                        const SearchEdgeV3& ed = tr.edges[root.edge_offset + k];
                        const int c = static_cast<int>(ed.cand_idx);
                        if (c < OBS_MAX_CANDS && ed.visits > 0) {
                            const float wf = static_cast<float>(ed.visits) * inv_wv;
                            const float raw_adv = edge_q[k] - v_w;
                            visits[c] += wf;
                            adv_sum[c] += wf * raw_adv;
                            adv_win_sum[c] += wf * std::clamp<float>(raw_adv, -0.15f, 0.15f);
                            hp_adv_sum[c] += wf * (edge_hp[k] - hp_w);
                            world_hits[c] += 1;
                        }
                    }
                }
            }
            if (active_worlds > 0) {
                const float mean_wv = sum_w_vis / static_cast<float>(active_worlds);
                for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                    if (visits[c] > 0.0f) {
                        visits[c] *= mean_wv;
                        adv_sum[c] *= mean_wv;
                        adv_win_sum[c] *= mean_wv;
                        hp_adv_sum[c] *= mean_wv;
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
            float q_shrunk_win[OBS_MAX_CANDS] = {};
            float q_hp_shrunk[OBS_MAX_CANDS] = {};
            float total_vis = 0.0f;
            float q_min = 1e30f, q_max = -1e30f;
            for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                total_vis += visits[c];
                if (visits[c] > 0.0f) {
                    q_centered[c]   = v_all + (adv_sum[c] / visits[c]);
                    q_shrunk[c]     = v_all + (adv_sum[c] / (visits[c] + shrink_tau));
                    q_shrunk_win[c] = v_all + (adv_win_sum[c] / (visits[c] + shrink_tau));
                    q_hp_shrunk[c]  = hp_all + (hp_adv_sum[c] / (visits[c] + shrink_tau));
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
                    } else if (v->scfg.select_mode == 6) {
                        // Anti-Regression Winsorized-World Shrunk-Q + Prior-KL Anchor with High-Visit Rescue Bypass:
                        //   - Eliminates noisy 55/45 visit-split regressions against the 90%-WR policy!
                        //   - Clips single-world outlier Q swings to [-0.15, +0.15].
                        //   - Preserves genuine high-confidence MCTS rescues (e.g. life-saving potion/block) via >=65% visit bypass!
                        const float lambda_kl = (v->scfg.select_param > 0.0f) ? v->scfg.select_param : 0.008f;
                        const float min_vis = std::max<float>(
                            static_cast<float>(std::max<int32_t>(2, active_worlds / 2)),
                            0.15f * total_vis);
                        const int32_t rescue_wh = std::max<int32_t>(min_wh, (3 * active_worlds + 3) / 4);
                        const int v_best = best_c; // current visit-argmax from above

                        // Rescue Bypass: overwhelming visit & world consensus with strictly positive shrunk Q beats greedy cleanly
                        if (v_best != greedy_c &&
                            visits[v_best] >= 0.65f * total_vis &&
                            world_hits[v_best] >= rescue_wh &&
                            (visits[greedy_c] <= 0.0f || q_shrunk_win[v_best] > q_shrunk_win[greedy_c] + 0.002f))
                        {
                            best_c = v_best;
                            best_q = q_centered[v_best];
                        } else {
                            float best_sc = -1e30f;
                            float best_v = -1.0f;
                            bool found_any = false;
                            for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                                if (visits[c] <= 0.0f) continue;
                                if (c != greedy_c && (visits[c] < min_vis || world_hits[c] < min_wh)) continue;
                                const float pc = (raw_p && raw_p[c] > 0.0f) ? raw_p[c] : priors[c];
                                const float sc = q_shrunk_win[c] + lambda_kl * std::log(std::max<float>(1e-6f, pc));
                                if (!found_any || sc > best_sc + 1e-6f ||
                                    (std::fabs(sc - best_sc) <= 1e-6f && visits[c] > best_v))
                                {
                                    found_any = true;
                                    best_sc = sc;
                                    best_v = visits[c];
                                    best_c = c;
                                    best_q = q_centered[c];
                                }
                            }
                        }
                    } else if (v->scfg.select_mode == 5 || v->scfg.select_mode == 7) {
                        // Visit-Argmax + Prior-Aware Shrunk-Q Consensus Override:
                        //   - Never suppresses genuine rescues that already won Visit Argmax!
                        //   - Blocks shallow lower-visit horizon-delay overrides on high-prior moves unless
                        //     the Q gain exceeds `0.005 + lambda_kl * max(0, log(p_best / p_alt))`!
                        //   - Mode 7 adds Anti-Noise Hysteresis Flip Guard: prevents noisy 51/49 visit coin-flips
                        //     away from the 90%-WR greedy policy when neither visit consensus (>=1.5x) nor shrunk Q (+0.004) confirms!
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
                        if (v->scfg.select_mode == 7 && best_c != greedy_c &&
                            greedy_c >= 0 && greedy_c < OBS_MAX_CANDS && visits[greedy_c] > 0.0f && legal[greedy_c])
                        {
                            const bool has_tpf = (static_cast<size_t>(e) < v->search_root_has_tac_pfloor.size() &&
                                                  v->search_root_has_tac_pfloor[e] != 0);
                            const float* tpf = has_tpf ? (v->search_root_tac_pfloor.data() + static_cast<size_t>(e) * OBS_MAX_CANDS) : nullptr;
                            const bool tac_ok     = (tpf && tpf[best_c] > 0.0f && q_shrunk[best_c] >= q_shrunk[greedy_c]);
                            const bool strong_vis = (visits[best_c] >= 1.50f * visits[greedy_c]);
                            const bool clear_q    = (q_shrunk[best_c] >= q_shrunk[greedy_c] + 0.004f);
                            if (!tac_ok && !strong_vis && !clear_q) {
                                best_c = greedy_c;
                                best_q = q_centered[greedy_c];
                            }
                        }
                    }
                }

                // Pure-NN Secondary aux_hp Tie-Break (lexicographic within primary Q noise band — ESSENTIAL on Floor 46 too because aux_hp has 3.5x higher SNR than saturated V_win!)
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

            // Guard 4b (v11.8): Strict Adjacent-Only (step == 0) High-Consensus Post-MCTS PV Pairwise Swap
            //   Only swaps A -> B when MCTS itself plans to play B IMMEDIATELY NEXT after A (zero intermediate cards!),
            //   with >=2 visits per world and >=67% world consensus across >=W/2 worlds (eliminates 5-step combo breakage!).
            if (v->scfg.use_dom_prune >= 2 && (get_guard_mask_v11() & 64u) && active_worlds > 0 &&
                best_c >= 0 && best_c < OBS_MAX_CANDS &&
                env_i >= 0 && static_cast<size_t>(env_i) < v->envs.size())
            {
                const RunState& r_cur = v->envs[env_i];
                const size_t base_c = static_cast<size_t>(env_i) * OBS_MAX_CANDS;
                const uint8_t* r_cm = v->cur_cand_masks.data() + base_c;
                const int32_t* r_cea = v->cur_cand_env_acts.data() + base_c;
                const int32_t chosen_act = r_cm[best_c] ? r_cea[best_c] : -1;
                if (r_cur.phase == PHASE_COMBAT && !r_cur.combat.done && r_cur.combat.choice.mode == CHOICE_NONE &&
                    chosen_act >= 1 && chosen_act <= 60)
                {
                    const int hA = (chosen_act - 1) / 6;
                    const bool chosen_is_bt = (hA >= 0 && hA < r_cur.combat.player.hand.count &&
                                               r_cur.combat.player.hand.cards[hA].id == CardId::BATTLE_TRANCE);
                    const auto root_turn = r_cur.combat.player.turn_num;
                    int32_t pv_act_votes[64] = {};
                    int32_t bt_deep_votes[64] = {};
                    int32_t child_worlds = 0;
                    for (int w = 0; w < W; ++w) {
                        const WorldTreeV3& tr = v->trees[env_i * W + w];
                        if (tr.nodes.empty() || !tr.nodes[0].expanded) continue;
                        const SearchNodeV3& root = tr.nodes[0];
                        int32_t cur = -1;
                        for (int k = 0; k < root.num_edges; ++k) {
                            const SearchEdgeV3& ed = tr.edges[root.edge_offset + k];
                            if (ed.env_act == chosen_act && ed.child >= 0 && tr.nodes[ed.child].expanded) {
                                cur = ed.child; break;
                            }
                        }
                        if (cur < 0) continue;
                        child_worlds++;
                        const int max_pv_steps = chosen_is_bt ? 3 : 1;
                        uint8_t voted_bt[64] = {};
                        for (int st = 0; st < max_pv_steps && cur >= 0; ++st) {
                            const SearchNodeV3& nd = tr.nodes[cur];
                            if (!nd.expanded || nd.state.done || nd.state.phase != PHASE_COMBAT || nd.state.combat.player.turn_num != root_turn) break;
                            int32_t top_b = -1, top_bv = 0, top_ch = -1;
                            for (int j = 0; j < nd.num_edges; ++j) {
                                const SearchEdgeV3& ced = tr.edges[nd.edge_offset + j];
                                if (ced.visits > top_bv) { top_bv = ced.visits; top_b = ced.env_act; top_ch = ced.child; }
                            }
                            if (top_b < 1 || top_b > 60 || top_bv < (st == 0 ? 2 : 1)) break;
                            const int hb_cur = (top_b - 1) / 6, tb_cur = (top_b - 1) % 6;
                            if (hb_cur >= 0 && hb_cur < nd.state.combat.player.hand.count) {
                                const CardInstance& pv_card = nd.state.combat.player.hand.cards[hb_cur];
                                for (int hr = 0; hr < r_cur.combat.player.hand.count; ++hr) {
                                    if (hr == hA) continue;
                                    if (card_canonical_eq(r_cur.combat.player.hand.cards[hr], pv_card)) {
                                        const int32_t ab_root = 1 + hr * 6 + tb_cur;
                                        if (ab_root >= 1 && ab_root <= 60 && tf_find_cand(r_cm, r_cea, ab_root) >= 0) {
                                            if (st == 0) pv_act_votes[ab_root]++;
                                            if (chosen_is_bt && !voted_bt[ab_root]) { bt_deep_votes[ab_root]++; voted_bt[ab_root] = 1; }
                                        }
                                        break;
                                    }
                                }
                            }
                            cur = top_ch;
                        }
                    }
                    if (child_worlds >= std::max<int32_t>(2, (W + 1) / 2)) {
                        const RootParetoMaskV4* rpm = (v->search_root_pm[e].pruned_cnt > 0) ? &v->search_root_pm[e] : nullptr;
                        CombatState root_det = r_cur.combat;
                        sanitize_combat_for_strict_det(root_det);
                        const int alive_root = count_targetable_alive_enemies(root_det);
                        const int32_t root_ehp = sum_alive_enemy_hp(root_det);
                        int32_t best_swap_c = -1, best_sv = 0;
                        for (int a = 1; a <= 60; ++a) {
                            const int32_t cb = tf_find_cand(r_cm, r_cea, a);
                            if (cb < 0 || (rpm && !rpm->keep[cb])) continue;
                            if (pv_act_votes[a] * 3 >= child_worlds * 2 && pv_act_votes[a] > best_sv &&
                                pair_order_strictly_better_v10(root_det, alive_root, root_ehp, chosen_act, a))
                            {
                                best_sv = pv_act_votes[a];
                                best_swap_c = cb;
                            } else if (chosen_is_bt && bt_deep_votes[a] * 3 >= child_worlds * 2 && bt_deep_votes[a] > best_sv &&
                                       is_draw_before_battle_trance_strictly_better_v11(root_det, chosen_act, a))
                            {
                                best_sv = bt_deep_votes[a];
                                best_swap_c = cb;
                            }
                        }
                        if (best_swap_c >= 0) best_c = best_swap_c;
                    }
                }
            }

            // Guard 1b (v11.10): Post-MCTS Lethal Rescue — if MCTS itself chose END_TURN, a Potion, or a Power
            // when a 0-potion, 0-HP-loss deterministic lethal (depth <= 4) exists, rescue it cleanly (0% hijacking!)
            if (v->scfg.use_dom_prune >= 2 && (get_guard_mask_v11() & 1u) && (get_guard_mask_v11() & 128u) &&
                best_c >= 0 && best_c < OBS_MAX_CANDS &&
                env_i >= 0 && static_cast<size_t>(env_i) < v->envs.size())
            {
                const RunState& r_cur = v->envs[env_i];
                const size_t base_c = static_cast<size_t>(env_i) * OBS_MAX_CANDS;
                const uint8_t* r_cm = v->cur_cand_masks.data() + base_c;
                const int32_t* r_cea = v->cur_cand_env_acts.data() + base_c;
                if (r_cur.phase == PHASE_COMBAT && !r_cur.combat.done && r_cur.combat.choice.mode == CHOICE_NONE && r_cm[best_c]) {
                    const int32_t ca = r_cea[best_c];
                    bool need_rescue = (ca == 0) || is_combat_potion_action_v4(ca);
                    if (!need_rescue && ca >= 1 && ca <= 60) {
                        const int ch_i = (ca - 1) / 6;
                        if (ch_i < r_cur.combat.player.hand.count) {
                            const auto& hc_r = r_cur.combat.player.hand.cards[ch_i];
                            const auto cm_r = get_card_meta(hc_r.id);
                            if (get_effective_card_type(hc_r, cm_r) == CT_POWER) {
                                need_rescue = true;
                            }
                        }
                    }
                    if (need_rescue) {
                        bool any_w = false;
                        const int32_t lc = find_safe_1card_lethal_v10(r_cur, r_cm, r_cea, nullptr, any_w, ca, true);
                        if (lc >= 0 && lc < OBS_MAX_CANDS && r_cm[lc]) best_c = lc;
                    }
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

// ============================================================================
// Pure-C++20 Turn-Frontier + Single-Batch Critic + TurnPlanCache C API
// ============================================================================
STS2_API void s3_tf_configure(
    SearchVecEnvV3* v,
    int32_t enabled,
    int32_t max_bfs_nodes,
    int32_t level_beam,
    int32_t max_depth,
    int32_t max_prefix_depth,
    int32_t max_cands,
    int32_t n_worlds,
    int32_t include_nd_prefixes,
    int32_t include_potions,
    int32_t eval_choices,
    int32_t lethal_shortcircuit,
    int32_t use_plan_cache,
    float   gamma_turn,
    float   combat_exit_bonus,
    float   hp_tb_band,
    float   hp_tb_margin,
    float   hp_tb_min_v,
    float   relic_scale,
    float   prior_bonus,
    float   p_thresh,
    int32_t always_search_rk,
    int32_t frontier_mode)
{
    if (!v) return;
    v->tf_cfg.enabled             = enabled ? 1 : 0;
    v->tf_cfg.max_bfs_nodes       = std::clamp<int32_t>(max_bfs_nodes > 0 ? max_bfs_nodes : 512, 32, 1024);
    v->tf_cfg.level_beam          = std::clamp<int32_t>(level_beam > 0 ? level_beam : 32, 12, 128);
    v->tf_cfg.max_depth           = std::clamp<int32_t>(max_depth > 0 ? max_depth : 8, 1, TF_MAX_SEQ - 1);
    v->tf_cfg.max_prefix_depth    = std::clamp<int32_t>(max_prefix_depth, 0, 4);
    v->tf_cfg.max_cands           = std::clamp<int32_t>(max_cands > 0 ? max_cands : 12, 2, TF_MAX_CANDS);
    v->tf_cfg.n_worlds            = std::clamp<int32_t>(n_worlds > 0 ? n_worlds : 4, 1, TF_MAX_WORLDS);
    v->tf_cfg.include_nd_prefixes = include_nd_prefixes ? 1 : 0;
    v->tf_cfg.include_potions     = include_potions ? 1 : 0;
    v->tf_cfg.eval_choices        = eval_choices ? 1 : 0;
    v->tf_cfg.lethal_shortcircuit = lethal_shortcircuit ? 1 : 0;
    v->tf_cfg.use_plan_cache      = use_plan_cache ? 1 : 0;
    v->tf_cfg.gamma_turn          = std::clamp<float>(gamma_turn, 0.90f, 1.0f);
    v->tf_cfg.combat_exit_bonus   = combat_exit_bonus;
    v->tf_cfg.hp_tb_band          = std::max<float>(0.0f, hp_tb_band);
    v->tf_cfg.hp_tb_margin        = std::max<float>(0.0f, hp_tb_margin);
    v->tf_cfg.hp_tb_min_v         = std::clamp<float>(hp_tb_min_v, 0.0f, 1.0f);
    v->tf_cfg.relic_scale         = std::max<float>(0.0f, relic_scale);
    v->tf_cfg.prior_bonus         = std::max<float>(0.0f, prior_bonus);
    v->tf_cfg.p_thresh            = std::clamp<float>(p_thresh, 0.0f, 1.0f);
    v->tf_cfg.always_search_rk    = std::clamp<int32_t>(always_search_rk, 0, 3);
    v->tf_cfg.frontier_mode       = std::clamp<int32_t>(frontier_mode, 0, 3);
    v->stat_tf_calls = 0;
    v->stat_tf_cache_hits = 0;
    v->stat_tf_imm_lethal = 0;
    v->stat_tf_imm_pareto = 0;
    v->stat_tf_batched_solves = 0;
    v->stat_tf_choice_solves = 0;
    v->stat_tf_hp_tb_flips = 0;
    v->stat_tf_total_leaves = 0;
    for (auto& c : v->tf_caches) c.clear();
}

STS2_API void s3_tf_get_stats(const SearchVecEnvV3* v, uint64_t* out8) {
    if (!v || !out8) return;
    out8[0] = v->stat_tf_calls;
    out8[1] = v->stat_tf_cache_hits;
    out8[2] = v->stat_tf_imm_lethal;
    out8[3] = v->stat_tf_imm_pareto;
    out8[4] = v->stat_tf_batched_solves;
    out8[5] = v->stat_tf_choice_solves;
    out8[6] = v->stat_tf_hp_tb_flips;
    out8[7] = v->stat_tf_total_leaves;
}

// Fast pre-obs TurnPlanCache check: cache hits skip BOTH obs encoding AND GPU root forward!
// For each hit env `i`, writes `cur_cand_masks[i*64 + 0] = 1, cur_cand_env_acts[i*64 + 0] = cached_act`
// and sets `out_hit_mask[k] = 1, out_cands[k] = 0` so s3_vec_step_subset works transparently!
STS2_API int32_t s3_tf_check_cache_subset(
    SearchVecEnvV3* v,
    const int32_t* env_ids,
    int32_t count,
    uint8_t* out_hit_mask,
    int32_t* out_cands)
{
    if (!v || count <= 0 || !v->tf_cfg.use_plan_cache) {
        if (out_hit_mask && count > 0) std::memset(out_hit_mask, 0, static_cast<size_t>(count));
        return 0;
    }
    if (v->tf_caches.size() < v->envs.size()) v->tf_caches.resize(v->envs.size());

    int32_t hits = 0;
    for (int32_t k = 0; k < count; ++k) {
        const int32_t i = env_ids ? env_ids[k] : k;
        TurnPlanCacheV3& cache = v->tf_caches[i];
        const RunState& r = v->envs[i];
        bool hit = false;
        int32_t cached_act = 0;

        if (cache.valid && cache.cursor < cache.len &&
            !r.done && r.phase == PHASE_COMBAT && !r.combat.done && r.combat.choice.mode == CHOICE_NONE &&
            r.act == cache.act && r.floor == cache.floor &&
            r.combat.round_num == cache.round_num && r.combat.player.turn_num == cache.turn_num)
        {
            if (tf_public_combat_hash(r.combat) == cache.exp_hashes[cache.cursor]) {
                cached_act = cache.env_acts[cache.cursor];
                bool legal = false;
                if (cached_act == 0) {
                    legal = true;
                } else if (cached_act >= 1 && cached_act <= 60) {
                    const int h = (cached_act - 1) / 6;
                    const int t = (cached_act - 1) % 6;
                    if (h >= 0 && h < r.combat.player.hand.count && can_play_card_untargeted(r.combat, h)) {
                        const TargetType tt = get_combat_card_target(r.combat, r.combat.player.hand.cards[h], get_card_meta(r.combat.player.hand.cards[h].id));
                        if (tt != TT_ANY_ENEMY) {
                            legal = (t == 0);
                        } else {
                            legal = (t >= 0 && t < r.combat.num_enemies && r.combat.enemies[t].alive && !(r.combat.enemies[t].flags & EF_REVIVING));
                        }
                    }
                }
                if (legal) {
                    hit = true;
                    cache.cursor++;
                    if (cache.cursor >= cache.len) cache.valid = 0;
                }
            }
        }

        if (hit) {
            const size_t base_c = static_cast<size_t>(i) * OBS_MAX_CANDS;
            v->cur_cand_masks[base_c] = 1;
            v->cur_cand_env_acts[base_c] = cached_act;
            if (out_hit_mask) out_hit_mask[k] = 1;
            if (out_cands) out_cands[k] = 0;
            hits++;
        } else {
            cache.clear();
            if (out_hit_mask) out_hit_mask[k] = 0;
            if (out_cands) out_cands[k] = 0;
        }
    }
    v->stat_tf_cache_hits += static_cast<uint64_t>(hits);
    return hits;
}

// Phase 1 of Turn-Frontier: Build Pareto frontier + encode all Critic leaf states into 1 single batch
STS2_API int32_t s3_tf_select_leaves(
    SearchVecEnvV3* v,
    const int32_t* env_ids,
    int32_t count,
    const float* root_logits_n64, // Optional [count, 64]
    const int32_t* greedy_cands,
    uint64_t step_seed,
    int32_t emit_leaf_priv,
    int32_t max_leaves,
    float*   globals,
    float*   relic_bits,
    int32_t* act_types,
    int32_t* act_eids,
    float*   act_feats,
    int32_t* deck_eids,
    uint8_t* deck_counts,
    uint8_t* deck_meta,
    int32_t* relic_eids,
    int16_t* p_pwr_ids,
    int16_t* p_pwr_amts,
    uint8_t* e_pwr_tok,
    int16_t* e_pwr_ids,
    int16_t* e_pwr_amts,
    uint8_t* cand_mask,
    int16_t* cand_src,
    int16_t* cand_dst,
    int16_t* cand_sem,
    float*   cand_feats,
    uint8_t* is_macro,
    float*   priv_globals,
    int32_t* priv_tok_types,
    int32_t* priv_tok_eids,
    float*   priv_tok_feats,
    uint8_t* out_is_combat_end,
    float*   out_leaf_hp_frac,
    uint8_t* out_handled)
{
    if (!v || count <= 0 || max_leaves <= 0) {
        if (v) v->active_n_tf = 0;
        return 0;
    }
    v->active_n_tf = count;
    v->ensure_tf_buffers(count, max_leaves);

    get_search_v3_pool().parallel_for(count, 16, [&](int s0, int e0) {
        for (int e = s0; e < e0; ++e) {
            const int32_t env_i = env_ids[e];
            const size_t base_c = static_cast<size_t>(env_i) * OBS_MAX_CANDS;
            const float* rlg = root_logits_n64 ? (root_logits_n64 + static_cast<size_t>(e) * OBS_MAX_CANDS) : nullptr;
            build_turn_frontier_for_env(
                v->envs[env_i],
                v->cur_cand_masks.data() + base_c,
                v->cur_cand_env_acts.data() + base_c,
                rlg,
                greedy_cands ? greedy_cands[e] : 0,
                v->tf_cfg,
                step_seed,
                env_i,
                v->tf_slots[e]);
        }
    });

    // Serial deterministic leaf compaction
    int32_t batch_cnt = 0;
    for (int e = 0; e < count; ++e) {
        TurnFrontierSlotV3& sl = v->tf_slots[e];
        if (sl.immediate_cand >= 0) {
            if (out_handled) out_handled[e] = 1;
            if (sl.solved_lethal) v->stat_tf_imm_lethal++;
            else v->stat_tf_imm_pareto++;
            continue;
        }
        if (!sl.eligible) {
            if (out_handled) out_handled[e] = 0;
            continue;
        }
        int needed = 0;
        const int tot_cw = static_cast<int>(sl.num_cands) * static_cast<int>(sl.n_worlds);
        for (int cw = 0; cw < tot_cw; ++cw) needed += sl.leaf_needs_nn[cw] ? 1 : 0;
        if (batch_cnt + needed > max_leaves) {
            sl.eligible = 0;
            if (out_handled) out_handled[e] = 0;
            continue;
        }
        if (out_handled) out_handled[e] = 1;
        if (sl.solved_choice) v->stat_tf_choice_solves++;
        else v->stat_tf_batched_solves++;
        for (int cw = 0; cw < tot_cw; ++cw) {
            if (sl.leaf_needs_nn[cw]) {
                v->tf_leaf_slot[batch_cnt] = e;
                v->tf_leaf_cw[batch_cnt]   = cw;
                batch_cnt++;
            }
        }
    }
    v->stat_tf_calls += static_cast<uint64_t>(count);
    v->stat_tf_total_leaves += static_cast<uint64_t>(batch_cnt);

    const bool has_priv_ptrs = (emit_leaf_priv != 0 && priv_globals && priv_tok_types && priv_tok_eids && priv_tok_feats);
    if (batch_cnt > 0) {
        get_search_v3_pool().parallel_for(batch_cnt, 32, [&](int s0, int e0) {
            int32_t dummy_env_acts[OBS_MAX_CANDS];
            for (int b = s0; b < e0; ++b) {
                const TurnFrontierSlotV3& sl = v->tf_slots[v->tf_leaf_slot[b]];
                const int cw = v->tf_leaf_cw[b];
                const RunState& st = sl.leaf_states[cw];
                const uint8_t is_ce = sl.leaf_combat_end[cw];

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
                    emit_p ? (priv_tok_feats + sb * PRIV_MAX_TOKENS * PRIV_TOK_F) : nullptr,
                    v->map_dag_v32 != 0
                );
                if (out_is_combat_end) out_is_combat_end[b] = is_ce;
                if (out_leaf_hp_frac)  out_leaf_hp_frac[b]  = state_hp_frac(st);
            }
        });
    }
    return batch_cnt;
}

// Phase 2 of Turn-Frontier: Aggregate (V_win, aux_hp), apply L4_hptb008, populate TurnPlanCache
STS2_API void s3_tf_get_actions(
    SearchVecEnvV3* v,
    int32_t batch_cnt,
    const float* leaf_values,
    const float* leaf_hps,
    int32_t* out_cand_indices,
    float* out_best_q,
    uint8_t* out_flipped)
{
    if (!v || v->active_n_tf <= 0) return;

    const float exit_bonus = v->tf_cfg.combat_exit_bonus;
    const float rel_scale  = v->tf_cfg.relic_scale;

    for (int b = 0; b < batch_cnt; ++b) {
        TurnFrontierSlotV3& sl = v->tf_slots[v->tf_leaf_slot[b]];
        const int cw = v->tf_leaf_cw[b];
        const int ci = cw / static_cast<int>(sl.n_worlds);
        const int wi = cw % static_cast<int>(sl.n_worlds);
        const float lv = leaf_values ? leaf_values[b] : 0.0f;
        const float lhp = leaf_hps ? leaf_hps[b] : state_hp_frac(sl.leaf_states[cw]);
        const float ce_off = (sl.leaf_combat_end[cw] && !sl.leaf_states[cw].done) ? exit_bonus : 0.0f;
        const float val = sl.leaf_step_rew[cw] + sl.leaf_gamma[cw] * lv + ce_off;
        const float hpv = sl.leaf_hp_gamma[cw] * lhp + ((rel_scale > 0.0f) ? (rel_scale * sl.leaf_relic_bonus[cw]) : 0.0f);
        sl.cands[ci].v_w[wi] = val;
        sl.cands[ci].hp_w[wi] = hpv;
        sl.cands[ci].w_ok[wi] = 1;
        sl.cands[ci].v_sum += val;
        sl.cands[ci].hp_sum += hpv;
        sl.cands[ci].eval_cnt++;
    }

    for (int e = 0; e < v->active_n_tf; ++e) {
        TurnFrontierSlotV3& sl = v->tf_slots[e];
        const int32_t env_i = sl.env_idx;
        TurnPlanCacheV3* cp = (env_i >= 0 && static_cast<size_t>(env_i) < v->tf_caches.size()) ? &v->tf_caches[env_i] : nullptr;
        uint8_t hp_fl = 0;
        const int32_t chosen = finalize_turn_frontier_slot(
            v->envs[env_i],
            sl,
            v->tf_cfg,
            cp,
            out_best_q ? &out_best_q[e] : nullptr,
            out_flipped ? &out_flipped[e] : nullptr,
            &hp_fl
        );
        if (out_cand_indices) out_cand_indices[e] = chosen;
        v->stat_tf_hp_tb_flips += hp_fl;
    }
}

// ============================================================================
// Strict No-S/L 1-Ply Deterministic Macro Critic Lookahead (CardReward / Rest / Shop / DeckSel / BossRelic)
//   Enforces ALL 6 RunState RNG counters strictly unchanged + child.phase != PHASE_COMBAT!
// ============================================================================
STS2_API int32_t s3_macro_1ply_select(
    SearchVecEnvV3* v,
    const int32_t* env_ids,
    int32_t count,
    int32_t max_leaves,
    float*   globals, float* relic_bits,
    int32_t* act_types, int32_t* act_eids, float* act_feats,
    int32_t* deck_eids, uint8_t* deck_counts, uint8_t* deck_meta,
    int32_t* relic_eids,
    int16_t* p_pwr_ids, int16_t* p_pwr_amts,
    uint8_t* e_pwr_tok, int16_t* e_pwr_ids, int16_t* e_pwr_amts,
    uint8_t* cand_mask, int16_t* cand_src, int16_t* cand_dst, int16_t* cand_sem, float* cand_feats,
    uint8_t* is_macro)
{
    if (!v || count <= 0 || max_leaves <= 0) {
        if (v) v->active_n_macro = 0;
        return 0;
    }
    v->active_n_macro = count;
    if (static_cast<int32_t>(v->macro_slots.size()) < count) v->macro_slots.resize(static_cast<size_t>(count));
    if (static_cast<int32_t>(v->macro_leaf_slot.size()) < max_leaves) {
        v->macro_leaf_slot.resize(static_cast<size_t>(max_leaves));
        v->macro_leaf_ci.resize(static_cast<size_t>(max_leaves));
    }

    get_search_v3_pool().parallel_for(count, 16, [&](int s0, int e0) {
        for (int e = s0; e < e0; ++e) {
            auto& sl = v->macro_slots[e];
            const int32_t env_i = env_ids[e];
            sl.env_idx = env_i;
            sl.eligible = 0;
            sl.num_cands = 0;

            const RunState& r = v->envs[env_i];
            if (r.done || r.phase == PHASE_COMBAT || r.phase == PHASE_MAP || r.phase == PHASE_DONE) continue;
            const size_t base_c = static_cast<size_t>(env_i) * OBS_MAX_CANDS;
            const uint8_t* mk = v->cur_cand_masks.data() + base_c;
            const int32_t* ea = v->cur_cand_env_acts.data() + base_c;

            int nleg = 0;
            uint8_t leg_c[SearchVecEnvV3::MAX_MACRO_1PLY_CANDS];
            for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                if (mk[c]) {
                    if (nleg >= SearchVecEnvV3::MAX_MACRO_1PLY_CANDS) { nleg = 999; break; }
                    leg_c[nleg++] = static_cast<uint8_t>(c);
                }
            }
            if (nleg <= 1 || nleg > SearchVecEnvV3::MAX_MACRO_1PLY_CANDS) continue;

            bool all_det = true;
            for (int k = 0; k < nleg; ++k) {
                RunState ch = r;
                run_step_ext(ch, ea[leg_c[k]]);
                const bool rng_same =
                    (ch.map_rng.counter == r.map_rng.counter) &&
                    (ch.encounter_rng.counter == r.encounter_rng.counter) &&
                    (ch.reward_rng.counter == r.reward_rng.counter) &&
                    (ch.shop_rng.counter == r.shop_rng.counter) &&
                    (ch.event_rng.counter == r.event_rng.counter) &&
                    (ch.combat_seed_rng.counter == r.combat_seed_rng.counter);
                if (!rng_same || ch.done || ch.phase == PHASE_COMBAT) {
                    all_det = false;
                    break;
                }
                sl.cands[k] = leg_c[k];
                sl.children[k] = ch;
            }
            if (all_det) {
                sl.eligible = 1;
                sl.num_cands = static_cast<uint8_t>(nleg);
            }
        }
    });

    int32_t batch_cnt = 0;
    for (int e = 0; e < count; ++e) {
        auto& sl = v->macro_slots[e];
        if (!sl.eligible) continue;
        if (batch_cnt + static_cast<int32_t>(sl.num_cands) > max_leaves) {
            sl.eligible = 0;
            continue;
        }
        v->stat_macro_1ply_calls++;
        for (int k = 0; k < sl.num_cands; ++k) {
            v->macro_leaf_slot[batch_cnt] = e;
            v->macro_leaf_ci[batch_cnt]   = k;
            batch_cnt++;
        }
    }

    if (batch_cnt > 0) {
        get_search_v3_pool().parallel_for(batch_cnt, 32, [&](int s0, int e0) {
            int32_t dummy_ea[OBS_MAX_CANDS];
            for (int b = s0; b < e0; ++b) {
                const auto& sl = v->macro_slots[v->macro_leaf_slot[b]];
                const RunState& st = sl.children[v->macro_leaf_ci[b]];
                const size_t sb = static_cast<size_t>(b);
                const size_t base_c = sb * OBS_MAX_CANDS;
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
                    dummy_ea,
                    is_macro    + sb,
                    nullptr, nullptr, nullptr, nullptr,
                    v->map_dag_v32 != 0
                );
            }
        });
    }
    return batch_cnt;
}

STS2_API void s3_macro_1ply_choose(
    SearchVecEnvV3* v,
    int32_t batch_cnt,
    const float* leaf_values,
    const float* root_logits_n64,
    float lambda_kl,
    uint8_t* out_applied,
    int32_t* out_cands)
{
    if (!v || v->active_n_macro <= 0) return;
    for (int b = 0; b < batch_cnt; ++b) {
        v->macro_slots[v->macro_leaf_slot[b]].child_vals[v->macro_leaf_ci[b]] = leaf_values[b];
    }
    for (int e = 0; e < v->active_n_macro; ++e) {
        const auto& sl = v->macro_slots[e];
        if (!sl.eligible || sl.num_cands == 0) {
            if (out_applied) out_applied[e] = 0;
            continue;
        }
        const float* lg = root_logits_n64 + static_cast<size_t>(e) * OBS_MAX_CANDS;
        float max_l = -1e30f;
        int greedy_k = 0;
        for (int k = 0; k < sl.num_cands; ++k) {
            if (lg[sl.cands[k]] > max_l) { max_l = lg[sl.cands[k]]; greedy_k = k; }
        }
        float probs[SearchVecEnvV3::MAX_MACRO_1PLY_CANDS];
        float sum_e = 0.0f;
        for (int k = 0; k < sl.num_cands; ++k) {
            probs[k] = std::exp(lg[sl.cands[k]] - max_l);
            sum_e += probs[k];
        }
        const float inv_s = (sum_e > 1e-12f) ? (1.0f / sum_e) : (1.0f / static_cast<float>(sl.num_cands));
        int best_k = greedy_k;
        float best_sc = -1e30f;
        for (int k = 0; k < sl.num_cands; ++k) {
            const float pk = std::max<float>(1e-6f, probs[k] * inv_s);
            const float sc = sl.child_vals[k] + lambda_kl * std::log(pk);
            if (sc > best_sc + 1e-6f) {
                best_sc = sc;
                best_k = k;
            }
        }
        if (out_applied) out_applied[e] = 1;
        if (out_cands) out_cands[e] = static_cast<int32_t>(sl.cands[best_k]);
        if (best_k != greedy_k) v->stat_macro_1ply_flips++;
    }
}

// ============================================================================
// Zero-Overhead Parallel C++ Blunder Auditor API (for sub-2-min GPU iterations!)
// ============================================================================
STS2_API void s3_audit_enable(SearchVecEnvV3* v, int32_t enable) {
    if (!v) return;
    v->auditor.init(v->envs.size(), enable != 0);
}

STS2_API void s3_audit_record_step(
    SearchVecEnvV3* v,
    const int32_t* env_ids,
    const int32_t* chosen_cands,
    const uint8_t* was_searched,
    int32_t count)
{
    if (!v || !v->auditor.enabled || count <= 0) return;
    get_search_v3_pool().parallel_for(count, 16, [&](int s0, int e0) {
        for (int k = s0; k < e0; ++k) {
            const int i = env_ids ? env_ids[k] : k;
            if (i < 0 || static_cast<size_t>(i) >= v->envs.size()) continue;
            const size_t base_c = static_cast<size_t>(i) * OBS_MAX_CANDS;
            v->auditor.audit_step(
                static_cast<size_t>(i),
                v->envs[i],
                v->cur_cand_masks.data() + base_c,
                v->cur_cand_env_acts.data() + base_c,
                chosen_cands[k],
                was_searched ? (was_searched[k] != 0) : false);
        }
    });
}

STS2_API int32_t s3_audit_dump_json(SearchVecEnvV3* v, const char* path) {
    if (!v || !path) return 0;
    return v->auditor.dump_json(path) ? 1 : 0;
}

} // extern "C"
