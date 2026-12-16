#include <cstdint>
#include "sts2/env/coop_vec_env.hpp"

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

STS2_API void coop_env_set_bppo_config(
    sts2::CoopVecEnv* env,
    float hard_seed_prob,
    int32_t probe_retries,
    int32_t boundary_retries,
    float boundary_pick_prob)
{
    if (!env) return;
    env->set_bppo_config(hard_seed_prob, probe_retries, boundary_retries, boundary_pick_prob);
}

STS2_API void coop_env_set_pair_weights(sts2::CoopVecEnv* env, const float* weights_21) {
    if (!env) return;
    env->set_pair_weights(weights_21);
}

STS2_API void coop_env_get_last_step_meta(
    const sts2::CoopVecEnv* env,
    uint8_t* out_tiers,
    uint8_t* out_pairs)
{
    if (!env) return;
    if (out_tiers) std::memcpy(out_tiers, env->last_step_tier.data(), static_cast<size_t>(env->num_envs));
    if (out_pairs) std::memcpy(out_pairs, env->last_step_pair.data(), static_cast<size_t>(env->num_envs));
}

STS2_API void coop_env_get_bppo_stats(const sts2::CoopVecEnv* env, int64_t* out_8) {
    // [0]=probe_pool_total, [1]=bnd_pool_total, [2]=fresh_w, [3]=fresh_l,
    // [4]=probe_w, [5]=probe_l, [6]=bnd_w, [7]=bnd_l
    if (!env || !out_8) return;
    int64_t p_tot = 0, b_tot = 0;
    for (int p = 0; p < sts2::kNumCoopCharPairs; ++p) {
        p_tot += static_cast<int64_t>(env->probe_seeds[p].size());
        b_tot += static_cast<int64_t>(env->boundary_seeds[p].size());
    }
    out_8[0] = p_tot;
    out_8[1] = b_tot;
    out_8[2] = static_cast<int64_t>(env->hs_fresh_wins);
    out_8[3] = static_cast<int64_t>(env->hs_fresh_losses);
    out_8[4] = static_cast<int64_t>(env->hs_probe_wins);
    out_8[5] = static_cast<int64_t>(env->hs_probe_losses);
    out_8[6] = static_cast<int64_t>(env->hs_bnd_wins);
    out_8[7] = static_cast<int64_t>(env->hs_bnd_losses);
}

// ============================================================================
// Zero-Skew Live 2P Combat Observation Encoder (called by coop_live_server.py)
// Constructs an exact CoopRunState from a live Host snapshot and delegates to
// the exact same C++ `encode_coop_obs(...)` used in RL training!
// ============================================================================
struct LiveCoopPlayerSnap {
    uint8_t char_id;
    uint8_t is_downed;
    uint8_t ready_to_end_turn;
    uint8_t potion_slots;
    int16_t hp;
    int16_t max_hp;
    int16_t block;
    int16_t gold;
    int16_t energy;
    int16_t max_energy;
    int16_t stars;
    int16_t osty_hp;
    int16_t osty_max_hp;
    uint8_t hand_count;
    uint8_t draw_count;
    uint8_t discard_count;
    uint8_t deck_count;
    uint8_t relic_count;
    uint8_t power_count;
    uint8_t osty_alive;
    uint8_t arrow_slots_total;
    uint8_t arrow_slots_avail;
    uint8_t orb_slot_count;
    uint8_t orb_count;
    uint8_t exhaust_count;
    int16_t hand_ids[10];
    uint8_t hand_upg[10];
    int8_t  hand_cost[10];
    int8_t  hand_star[10];
    uint8_t hand_playable[10];
    int16_t draw_ids[64];
    uint8_t draw_upg[64];
    int16_t discard_ids[64];
    uint8_t discard_upg[64];
    int16_t exhaust_ids[64];
    uint8_t exhaust_upg[64];
    int16_t deck_ids[80];
    uint8_t deck_upg[80];
    int16_t relic_ids[40];
    int16_t potion_ids[10];
    int16_t power_ids[20];
    int16_t power_amts[20];
    uint8_t orb_types[10];
    int16_t orb_charges[10];
};

struct LiveCoopEnemySnap {
    int16_t monster_id;
    int16_t hp;
    int16_t max_hp;
    int16_t block;
    int16_t intent_dmg;
    uint8_t alive;
    uint8_t intent_type;
    uint8_t intent_hits;
    uint8_t power_count;
    int16_t power_ids[20];
    int16_t power_amts[20];
};

struct LiveCoopCombatSnap {
    uint8_t ascension;
    uint8_t act;
    uint8_t floor;
    uint8_t turn;
    uint8_t num_enemies;
    uint8_t room_type;       // 0=Monster, 1=Elite, 2=Boss
    uint8_t biome;           // 0..3
    uint8_t act_boss_idx[2]; // Current act boss indices
    uint8_t _pad1;
    LiveCoopPlayerSnap players[2];
    LiveCoopEnemySnap  enemies[6];
};

STS2_API void coop_live_snap_sizes(int32_t* out_player_sz, int32_t* out_enemy_sz, int32_t* out_combat_sz) {
    if (out_player_sz) *out_player_sz = static_cast<int32_t>(sizeof(LiveCoopPlayerSnap));
    if (out_enemy_sz)  *out_enemy_sz  = static_cast<int32_t>(sizeof(LiveCoopEnemySnap));
    if (out_combat_sz) *out_combat_sz = static_cast<int32_t>(sizeof(LiveCoopCombatSnap));
}

static inline void apply_live_relic_masks(sts2::RunState& r, const int16_t* rids, uint8_t n_rel) noexcept {
    r.num_relics = 0;
    r.has_burning_blood = 0;
    r.combat_relic_lo = 0;
    r.combat_relic_hi = 0;
    r.macro_relic_mask = 0;
    r.silent_relic_mask = 0;
    r.owned_silent_catalog_bits = 0;
    r.fool_relic_mask = 0;
    r.owned_fool_catalog_bits = 0;
    r.necro_relic_mask = 0;
    r.owned_necro_catalog_bits = 0;
    r.regent_relic_mask = 0;
    r.owned_regent_catalog_bits = 0;
    r.defect_relic_mask = 0;
    r.owned_defect_catalog_bits = 0;
    std::memset(r.owned_catalog_bits, 0, sizeof(r.owned_catalog_bits));

    const int nr = std::min<int>(n_rel, std::min<int>(40, sts2::MAX_RUN_RELICS));
    for (int i = 0; i < nr; ++i) {
        if (rids[i] <= 0 || rids[i] >= static_cast<int16_t>(sts2::NUM_RELICS)) continue;
        const auto rid = static_cast<sts2::RelicId>(rids[i]);
        r.relic_ids[r.num_relics++] = rid;
        bool found = false;
        for (uint16_t c = 0; c < sts2::kNumRelicCatalog; ++c) {
            if (sts2::kRelicCatalog[c].id == rid) {
                r.owned_catalog_bits[c >> 3] |= static_cast<uint8_t>(1u << (c & 7));
                r.combat_relic_lo |= sts2::kRelicCatalog[c].combat_lo;
                r.combat_relic_hi |= sts2::kRelicCatalog[c].combat_hi;
                r.macro_relic_mask |= sts2::kRelicCatalog[c].macro_bits;
                found = true;
                break;
            }
        }
        if (!found) {
            for (uint16_t k = 0; k < sts2::kNumSilentRelics; ++k) {
                if (sts2::kSilentRelicCatalog[k].id == rid) {
                    r.owned_silent_catalog_bits |= static_cast<uint16_t>(1u << k);
                    r.silent_relic_mask |= sts2::kSilentRelicCatalog[k].silent_flag;
                    found = true;
                    break;
                }
            }
        }
        if (!found) {
            for (uint16_t k = 0; k < sts2::kNumFoolRelics; ++k) {
                if (sts2::kFoolRelicCatalog[k].id == rid) {
                    r.owned_fool_catalog_bits |= static_cast<uint16_t>(1u << k);
                    r.fool_relic_mask |= sts2::kFoolRelicCatalog[k].fool_flag;
                    found = true;
                    break;
                }
            }
        }
        if (!found) {
            for (uint16_t k = 0; k < sts2::kNumNecroRelics; ++k) {
                if (sts2::kNecroRelicCatalog[k].id == rid) {
                    r.owned_necro_catalog_bits |= static_cast<uint16_t>(1u << k);
                    r.necro_relic_mask |= sts2::kNecroRelicCatalog[k].necro_flag;
                    found = true;
                    break;
                }
            }
        }
        if (!found) {
            for (uint16_t k = 0; k < sts2::kNumRegentRelics; ++k) {
                if (sts2::kRegentRelicCatalog[k].id == rid) {
                    r.owned_regent_catalog_bits |= static_cast<uint16_t>(1u << k);
                    r.regent_relic_mask |= sts2::kRegentRelicCatalog[k].regent_flag;
                    found = true;
                    break;
                }
            }
        }
        if (!found) {
            for (uint16_t k = 0; k < sts2::kNumDefectRelics; ++k) {
                if (sts2::kDefectRelicCatalog[k].id == rid) {
                    r.owned_defect_catalog_bits |= static_cast<uint16_t>(1u << k);
                    r.defect_relic_mask |= sts2::kDefectRelicCatalog[k].defect_flag;
                    found = true;
                    break;
                }
            }
        }
        if (rid == sts2::RelicId::BURNING_BLOOD) r.has_burning_blood = 1;
    }
}

STS2_API void coop_encode_live_combat_obs(
    const LiveCoopCombatSnap* snap,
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
    cr.coop_phase = sts2::PHASE_COMBAT;
    cr.done = 0;
    cr.won = 0;

    sts2::CombatState& cs = cr.p[0].combat;
    cs.num_players = 2;
    cs.actor_slot = 0;
    cs.active_turn_mask = 3;
    cs.round_num = std::max<uint8_t>(1, snap->turn);
    cs.floor_num = snap->floor;
    cs.ascension = snap->ascension;
    cs.potions_enabled = 1;
    cs.done = 0;

    auto make_live_card = [](int16_t raw_id, bool upg) noexcept -> sts2::CardInstance {
        sts2::CardInstance ci{};
        ci.id = static_cast<sts2::CardId>(raw_id);
        const sts2::CardMeta cm = sts2::get_card_meta(ci.id);
        uint8_t fl = 0;
        if ((cm.meta_flags & sts2::CMF_EXHAUST) && !(upg && (cm.meta_flags & sts2::CMF_UPG_NO_EXHAUST))) fl |= sts2::CF_EXHAUST;
        if ((cm.meta_flags & sts2::CMF_ETHEREAL) && !(upg && (cm.meta_flags & sts2::CMF_UPG_NO_ETHEREAL))) fl |= sts2::CF_ETHEREAL;
        if (cm.meta_flags & sts2::CMF_INNATE) fl |= sts2::CF_INNATE;
        if (cm.meta_flags & sts2::CMF_RETAIN) fl |= sts2::CF_RETAIN;
        if (upg) {
            fl |= sts2::CF_UPGRADED;
            if (cm.meta_flags & sts2::CMF_UPG_INNATE) fl |= sts2::CF_INNATE;
            if (cm.meta_flags & sts2::CMF_UPG_RETAIN) fl |= sts2::CF_RETAIN;
        }
        ci.flags = fl;
        return ci;
    };

    for (int k = 0; k < 2; ++k) {
        const LiveCoopPlayerSnap& lp = snap->players[k];
        sts2::RunState& r = cr.p[k];
        r.is_multiplayer = 1;
        r.character = std::min<uint8_t>(5, lp.char_id);
        r.ascension = snap->ascension;
        r.act = std::clamp<uint8_t>(snap->act, 1, 3);
        r.floor = snap->floor;
        r.biome = std::min<uint8_t>(snap->biome, 3);
        r.act_boss_idx[0] = snap->act_boss_idx[0];
        r.act_boss_idx[1] = snap->act_boss_idx[1];
        r.current_room_type = (snap->room_type == 1)
            ? static_cast<uint8_t>(sts2::MPT_ELITE)
            : ((snap->room_type == 2) ? static_cast<uint8_t>(sts2::MPT_BOSS) : static_cast<uint8_t>(sts2::MPT_MONSTER));
        r.hp = std::max<int16_t>(0, lp.hp);
        r.max_hp = std::max<int16_t>(1, lp.max_hp);
        r.gold = std::max<int16_t>(0, lp.gold);
        r.base_max_energy = static_cast<uint8_t>(std::clamp<int16_t>(lp.max_energy, 1, 10));
        r.potion_slots = std::clamp<uint8_t>(lp.potion_slots, 1, sts2::MAX_POTIONS);
        r.potions_held = 0;
        for (int ps = 0; ps < r.potion_slots; ++ps) {
            int16_t pid = lp.potion_ids[ps];
            if (pid > 0 && pid < static_cast<int16_t>(sts2::NUM_POTIONS)) {
                r.potions[ps] = static_cast<sts2::PotionId>(pid);
                r.potions_held++;
            } else {
                r.potions[ps] = sts2::PotionId::NONE;
            }
        }
        r.deck_count = 0;
        const int nd = std::min<int>(lp.deck_count, std::min<int>(80, sts2::MAX_MASTER_DECK));
        for (int i = 0; i < nd; ++i) {
            if (lp.deck_ids[i] <= 0 || lp.deck_ids[i] >= static_cast<int16_t>(sts2::NUM_CARDS)) continue;
            sts2::MasterCard mc{};
            mc.id = static_cast<sts2::CardId>(lp.deck_ids[i]);
            mc.upgraded = lp.deck_upg[i] ? 1 : 0;
            r.deck[r.deck_count++] = mc;
        }
        apply_live_relic_masks(r, lp.relic_ids, lp.relic_count);

        sts2::PlayerState& cp = (k == 0) ? cs.player : cs.ally;
        cp.character = r.character;
        cp.hp = r.hp;
        cp.max_hp = r.max_hp;
        cp.block = std::max<int16_t>(0, lp.block);
        // P2 FIX: Clamp energy/max_energy explicitly to int8_t-safe range [0, 99] / [1, 99]!
        cp.energy = static_cast<int8_t>(std::clamp<int16_t>(lp.energy, 0, 99));
        cp.max_energy = static_cast<int8_t>(std::clamp<int16_t>(lp.max_energy, 1, 99));
        cp.stars = static_cast<uint8_t>(std::clamp<int16_t>(lp.stars, 0, 255));
        cp.osty_alive = lp.osty_alive ? 1 : 0;
        cp.osty_hp = std::max<int16_t>(0, lp.osty_hp);
        cp.osty_max_hp = std::max<int16_t>(0, lp.osty_max_hp);
        // R3 L4 P1-2: Populate Fool Arrow slots & Defect Orb Queue for 6/6 zero-skew parity!
        cp.arrow_slots_total = std::min<uint8_t>(lp.arrow_slots_total, 20);
        cp.arrow_slots_avail = std::min<uint8_t>(lp.arrow_slots_avail, cp.arrow_slots_total);
        cp.orb_slot_count = std::min<uint8_t>(lp.orb_slot_count, sts2::MAX_ORBS);
        const int noc = std::min<int>(lp.orb_count, std::min<int>(10, sts2::MAX_ORBS));
        cp.orb_count = static_cast<uint8_t>(noc);
        for (int oi = 0; oi < noc; ++oi) {
            cp.orbs[oi].type = (lp.orb_types[oi] <= 5) ? lp.orb_types[oi] : sts2::ORB_NONE;
            cp.orbs[oi].charge = std::max<int16_t>(0, lp.orb_charges[oi]);
        }
        cp.is_downed = (lp.is_downed || cp.hp <= 0) ? 1 : 0;
        cp.ready_to_end_turn = lp.ready_to_end_turn ? 1 : 0;
        cp.potion_slots = r.potion_slots;
        cp.potions_held_count = r.potions_held;
        for (int ps = 0; ps < sts2::MAX_POTIONS; ++ps) cp.potions[ps] = r.potions[ps];
        cp.relic_mask = r.combat_relic_lo;
        cp.relic_mask2 = r.combat_relic_hi;
        cp.relic_flags = 0;
        if (snap->room_type == 1) cp.relic_flags |= sts2::RRF_IS_ELITE_ROOM;
        if (snap->room_type == 2) cp.relic_flags |= sts2::RRF_IS_BOSS_ROOM;
        cp.silent_relic_mask = r.silent_relic_mask;
        cp.fool_relic_mask = r.fool_relic_mask;
        cp.necro_relic_mask = r.necro_relic_mask;
        cp.regent_relic_mask = r.regent_relic_mask;
        cp.defect_relic_mask = r.defect_relic_mask;
        // R3 L4 P1-1 FIX: Compute event_relic_mask BEFORE setting r.phase = PHASE_COMBAT so it reads r.owned_catalog_bits!
        cp.event_relic_mask = sts2::run_compute_event_relic_mask(r);
        r.phase = sts2::PHASE_COMBAT;

        cp.powers.clear();
        const int np = std::min<int>(lp.power_count, 20);
        for (int i = 0; i < np; ++i) {
            if (lp.power_ids[i] > 0 && lp.power_ids[i] < static_cast<int16_t>(sts2::NUM_POWERS) && lp.power_amts[i] != 0) {
                cp.powers.set(static_cast<sts2::PowerId>(lp.power_ids[i]), lp.power_amts[i]);
            }
        }

        cp.hand.count = 0;
        const int nh = std::min<int>(lp.hand_count, sts2::MAX_HAND);
        for (int i = 0; i < nh; ++i) {
            // R2 L4 P0-1 FIX: NEVER skip invalid/unmapped hand_ids (preserves 1-to-1 hand index alignment with live STS2!)
            if (lp.hand_ids[i] <= 0 || lp.hand_ids[i] >= static_cast<int16_t>(sts2::NUM_CARDS)) {
                sts2::CardInstance ph{};
                ph.id = sts2::CardId::NONE;
                ph.cost_override = 99;
                cp.hand.push_back(ph);
                continue;
            }
            sts2::CardInstance ci = make_live_card(lp.hand_ids[i], lp.hand_upg[i] != 0);
            const sts2::CardMeta cm = sts2::get_card_meta(ci.id);
            const bool is_u = (ci.flags & sts2::CF_UPGRADED) != 0;
            const int8_t base_c = static_cast<int8_t>(cm.cost - ((is_u && (cm.meta_flags & sts2::CMF_UPG_COST1)) ? 1 : 0) - ((is_u && (cm.meta_flags & sts2::CMF_UPG_COST2)) ? 2 : 0));
            // P1-11 & P2 FIX: Propagate unplayable sentinel (-2) AND live hand_playable[i] == 0 so C++ dedup
            // never selects an unplayable duplicate copy over a playable copy at a higher hand index!
            if (lp.hand_cost[i] == -2 || lp.hand_playable[i] == 0) {
                ci.cost_override = 99;
            } else if (lp.hand_cost[i] >= 0 && lp.hand_cost[i] != base_c && !(cm.meta_flags & sts2::CMF_XCOST)) {
                ci.cost_override = lp.hand_cost[i];
            }
            // R2 L4 P1-4 & P1-11 FIX: Support BOTH 0-star free AND non-zero Regent star cost overrides cleanly!
            if (lp.hand_star[i] >= 0 && !(cm.meta_flags & sts2::CMF_XSTAR)) {
                if (cm.star_cost > 0 && lp.hand_star[i] == 0) {
                    ci.star_free_flags |= sts2::SFF_FREE_TURN;
                } else if (lp.hand_star[i] != cm.star_cost) {
                    ci.star_free_flags = static_cast<uint8_t>((ci.star_free_flags & 0x03u) |
                        (static_cast<uint8_t>(std::clamp<int>(lp.hand_star[i], 0, 62) + 1) << 2));
                }
            }
            cp.hand.push_back(ci);
        }

        cp.draw.count = 0;
        const int ndr = std::min<int>(lp.draw_count, std::min<int>(64, sts2::MAX_PILE));
        for (int i = 0; i < ndr; ++i) {
            if (lp.draw_ids[i] <= 0 || lp.draw_ids[i] >= static_cast<int16_t>(sts2::NUM_CARDS)) continue;
            cp.draw.push_back(make_live_card(lp.draw_ids[i], lp.draw_upg[i] != 0));
        }

        cp.discard.count = 0;
        const int ndi = std::min<int>(lp.discard_count, std::min<int>(64, sts2::MAX_PILE));
        for (int i = 0; i < ndi; ++i) {
            if (lp.discard_ids[i] <= 0 || lp.discard_ids[i] >= static_cast<int16_t>(sts2::NUM_CARDS)) continue;
            cp.discard.push_back(make_live_card(lp.discard_ids[i], lp.discard_upg[i] != 0));
        }

        cp.exhaust.count = 0;
        const int nex = std::min<int>(lp.exhaust_count, std::min<int>(64, sts2::MAX_PILE));
        for (int i = 0; i < nex; ++i) {
            if (lp.exhaust_ids[i] <= 0 || lp.exhaust_ids[i] >= static_cast<int16_t>(sts2::NUM_CARDS)) continue;
            cp.exhaust.push_back(make_live_card(lp.exhaust_ids[i], lp.exhaust_upg[i] != 0));
        }
    }

    cs.num_enemies = std::min<uint8_t>(snap->num_enemies, sts2::MAX_ENEMIES);
    for (int ei = 0; ei < cs.num_enemies; ++ei) {
        const LiveCoopEnemySnap& le = snap->enemies[ei];
        sts2::EnemyState& e = cs.enemies[ei];
        e.id = (le.monster_id > 0 && le.monster_id < static_cast<int16_t>(sts2::NUM_MONSTERS))
            ? static_cast<sts2::MonsterId>(le.monster_id) : sts2::MonsterId::NONE;
        e.hp = std::max<int16_t>(0, le.hp);
        e.max_hp = std::max<int16_t>(1, le.max_hp);
        e.block = std::max<int16_t>(0, le.block);
        e.alive = (le.alive && e.hp > 0) ? 1 : 0;
        e.intent_type = (le.intent_type <= static_cast<uint8_t>(sts2::INTENT_UNKNOWN))
            ? static_cast<sts2::IntentType>(le.intent_type) : sts2::INTENT_UNKNOWN;
        e.intent_dmg = std::max<int16_t>(0, le.intent_dmg);
        e.intent_hits = le.intent_hits;
        e.powers.clear();
        const int ep = std::min<int>(le.power_count, 20);
        for (int j = 0; j < ep; ++j) {
            if (le.power_ids[j] > 0 && le.power_ids[j] < static_cast<int16_t>(sts2::NUM_POWERS) && le.power_amts[j] != 0) {
                e.powers.set(static_cast<sts2::PowerId>(le.power_ids[j]), le.power_amts[j]);
            }
        }
    }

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
