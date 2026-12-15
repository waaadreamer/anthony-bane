#include <cstdint>
#include "sts2/env/coop_vec_env.hpp"
#include "sts2/obs/coop_live_snap.hpp"

#ifdef _WIN32
  #define STS2_API __declspec(dllexport)
#else
  #define STS2_API __attribute__((visibility("default")))
#endif

namespace {
sts2::FastThreadPool& get_coop_pool() {
#ifdef _WIN32
    static sts2::FastThreadPool pool(16);
#else
    static sts2::FastThreadPool pool(32);
#endif
    return pool;
}
} // namespace

extern "C" {

STS2_API sts2::CoopVecEnv* coop_env_create(int32_t num_envs, uint64_t seed, uint8_t ascension, int8_t fixed_pair_idx) {
    if (num_envs <= 0) return nullptr;
    return new sts2::CoopVecEnv(num_envs, seed, ascension, fixed_pair_idx);
}

STS2_API void coop_env_destroy(sts2::CoopVecEnv* env) {
    delete env;
}

STS2_API void coop_env_reset(
    sts2::CoopVecEnv* env,
    float* globals_2p, float* relic_bits_2p, float* player_2p_ctx, float* shared_2p_ctx,
    int32_t* act_types, int32_t* act_eids, float* act_feats, uint8_t* act_owners,
    int32_t* deck_eids_2p, uint8_t* deck_counts_2p, uint8_t* deck_meta_2p, int32_t* relic_eids_2p,
    int16_t* p_pwr_ids_2p, int16_t* p_pwr_amts_2p, uint8_t* e_pwr_tok, int16_t* e_pwr_ids, int16_t* e_pwr_amts,
    uint8_t* cand_mask, int16_t* cand_src_tok, int16_t* cand_dst_tok, int16_t* cand_sem_type,
    float* cand_feats, int32_t* cand_env_act_id, uint8_t* cand_owners, uint8_t* is_macro,
    float* priv_globals, int32_t* priv_tok_types, int32_t* priv_tok_eids, float* priv_tok_feats)
{
    if (!env || !globals_2p || !relic_bits_2p || !player_2p_ctx || !shared_2p_ctx ||
        !act_types || !act_eids || !act_feats || !act_owners ||
        !deck_eids_2p || !deck_counts_2p || !deck_meta_2p || !relic_eids_2p ||
        !p_pwr_ids_2p || !p_pwr_amts_2p || !e_pwr_tok || !e_pwr_ids || !e_pwr_amts ||
        !cand_mask || !cand_src_tok || !cand_dst_tok || !cand_sem_type ||
        !cand_feats || !cand_env_act_id || !cand_owners || !is_macro) return;
    sts2::CoopObsBatchPtrs o{
        globals_2p, relic_bits_2p, player_2p_ctx, shared_2p_ctx,
        act_types, act_eids, act_feats, act_owners,
        deck_eids_2p, deck_counts_2p, deck_meta_2p, relic_eids_2p,
        p_pwr_ids_2p, p_pwr_amts_2p, e_pwr_tok, e_pwr_ids, e_pwr_amts,
        cand_mask, cand_src_tok, cand_dst_tok, cand_sem_type,
        cand_feats, cand_env_act_id, cand_owners, is_macro,
        priv_globals, priv_tok_types, priv_tok_eids, priv_tok_feats
    };
    env->reset_all(get_coop_pool(), o);
}

STS2_API void coop_env_step(
    sts2::CoopVecEnv* env,
    const int32_t* joint_actions,
    float* out_rew_win, float* out_rew_mile, float* out_rew_combat,
    uint8_t* out_done, uint8_t* out_won, uint8_t* out_combat_ended,
    float* out_post_hp0, float* out_post_hp1, uint8_t* out_floor, uint8_t* out_act,
    float* globals_2p, float* relic_bits_2p, float* player_2p_ctx, float* shared_2p_ctx,
    int32_t* act_types, int32_t* act_eids, float* act_feats, uint8_t* act_owners,
    int32_t* deck_eids_2p, uint8_t* deck_counts_2p, uint8_t* deck_meta_2p, int32_t* relic_eids_2p,
    int16_t* p_pwr_ids_2p, int16_t* p_pwr_amts_2p, uint8_t* e_pwr_tok, int16_t* e_pwr_ids, int16_t* e_pwr_amts,
    uint8_t* cand_mask, int16_t* cand_src_tok, int16_t* cand_dst_tok, int16_t* cand_sem_type,
    float* cand_feats, int32_t* cand_env_act_id, uint8_t* cand_owners, uint8_t* is_macro,
    float* priv_globals, int32_t* priv_tok_types, int32_t* priv_tok_eids, float* priv_tok_feats,
    int32_t auto_reset)
{
    if (!env || !joint_actions || !out_rew_win || !out_rew_mile || !out_rew_combat ||
        !out_done || !out_won || !out_combat_ended || !out_post_hp0 || !out_post_hp1 ||
        !out_floor || !out_act ||
        !globals_2p || !relic_bits_2p || !player_2p_ctx || !shared_2p_ctx ||
        !act_types || !act_eids || !act_feats || !act_owners ||
        !deck_eids_2p || !deck_counts_2p || !deck_meta_2p || !relic_eids_2p ||
        !p_pwr_ids_2p || !p_pwr_amts_2p || !e_pwr_tok || !e_pwr_ids || !e_pwr_amts ||
        !cand_mask || !cand_src_tok || !cand_dst_tok || !cand_sem_type ||
        !cand_feats || !cand_env_act_id || !cand_owners || !is_macro) return;
    sts2::CoopObsBatchPtrs o{
        globals_2p, relic_bits_2p, player_2p_ctx, shared_2p_ctx,
        act_types, act_eids, act_feats, act_owners,
        deck_eids_2p, deck_counts_2p, deck_meta_2p, relic_eids_2p,
        p_pwr_ids_2p, p_pwr_amts_2p, e_pwr_tok, e_pwr_ids, e_pwr_amts,
        cand_mask, cand_src_tok, cand_dst_tok, cand_sem_type,
        cand_feats, cand_env_act_id, cand_owners, is_macro,
        priv_globals, priv_tok_types, priv_tok_eids, priv_tok_feats
    };
    env->step_all(
        get_coop_pool(), joint_actions,
        out_rew_win, out_rew_mile, out_rew_combat,
        out_done, out_won, out_combat_ended,
        out_post_hp0, out_post_hp1, out_floor, out_act,
        o, auto_reset != 0);
}

STS2_API void coop_env_get_pair_indices(const sts2::CoopVecEnv* env, uint8_t* out_pairs) {
    if (!env || !out_pairs) return;
    std::memcpy(out_pairs, env->pair_indices.data(), static_cast<size_t>(env->num_envs));
}

// ============================================================================
// Zero-Skew Live 2P Combat Observation Encoder (shared via coop_live_snap.hpp)
// ============================================================================
STS2_API void coop_live_snap_sizes(int32_t* out_player_sz, int32_t* out_enemy_sz, int32_t* out_combat_sz) {
    if (out_player_sz) *out_player_sz = static_cast<int32_t>(sizeof(sts2::LiveCoopPlayerSnap));
    if (out_enemy_sz)  *out_enemy_sz  = static_cast<int32_t>(sizeof(sts2::LiveCoopEnemySnap));
    if (out_combat_sz) *out_combat_sz = static_cast<int32_t>(sizeof(sts2::LiveCoopCombatSnap));
}

STS2_API void coop_encode_live_combat_obs(
    const sts2::LiveCoopCombatSnap* snap,
    float* globals_2p, float* relic_bits_2p, float* player_2p_ctx, float* shared_2p_ctx,
    int32_t* act_types, int32_t* act_eids, float* act_feats, uint8_t* act_owners,
    int32_t* deck_eids_2p, uint8_t* deck_counts_2p, uint8_t* deck_meta_2p, int32_t* relic_eids_2p,
    int16_t* p_pwr_ids_2p, int16_t* p_pwr_amts_2p, uint8_t* e_pwr_tok, int16_t* e_pwr_ids, int16_t* e_pwr_amts,
    uint8_t* cand_mask, int16_t* cand_src_tok, int16_t* cand_dst_tok, int16_t* cand_sem_type,
    float* cand_feats, int32_t* cand_env_act_id, uint8_t* cand_owners, uint8_t* is_macro)
{
    if (!snap || !globals_2p || !relic_bits_2p || !player_2p_ctx || !shared_2p_ctx ||
        !act_types || !act_eids || !act_feats || !act_owners ||
        !deck_eids_2p || !deck_counts_2p || !deck_meta_2p || !relic_eids_2p ||
        !p_pwr_ids_2p || !p_pwr_amts_2p || !e_pwr_tok || !e_pwr_ids || !e_pwr_amts ||
        !cand_mask || !cand_src_tok || !cand_dst_tok || !cand_sem_type ||
        !cand_feats || !cand_env_act_id || !cand_owners || !is_macro) return;

    sts2::CoopRunState cr{};
    sts2::build_coop_run_state_from_live_snap(*snap, cr);
    sts2::encode_coop_obs(
        cr,
        globals_2p, relic_bits_2p, player_2p_ctx, shared_2p_ctx,
        act_types, act_eids, act_feats, act_owners,
        deck_eids_2p, deck_counts_2p, deck_meta_2p, relic_eids_2p,
        p_pwr_ids_2p, p_pwr_amts_2p, e_pwr_tok, e_pwr_ids, e_pwr_amts,
        cand_mask, cand_src_tok, cand_dst_tok, cand_sem_type,
        cand_feats, cand_env_act_id, cand_owners, is_macro,
        nullptr, nullptr, nullptr, nullptr
    );
}

} // extern "C"
