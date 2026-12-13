#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
#include "sts2/obs/obs_encoder.hpp"
#include "sts2/core/thread_pool.hpp"

namespace sts2 {

struct PracticeSnapshotV3 {
    RunState state;
    uint8_t  room_kind = 0;
    uint8_t  enc_idx = 0;
    uint8_t  is_failure = 0;
    uint8_t  event_combat_mode = 0;
};

struct SnapshotPoolV3 {
    static constexpr int kNormCap = 512;
    static constexpr int kFailCap = 512;
    std::vector<PracticeSnapshotV3> norm_items;
    std::vector<PracticeSnapshotV3> fail_items;
    int norm_cursor = 0;
    int norm_count = 0;
    int fail_cursor = 0;
    int fail_count = 0;
    int count = 0; // norm_count + fail_count

    SnapshotPoolV3() {
        norm_items.resize(kNormCap);
        fail_items.resize(kFailCap);
    }

    void clear() {
        norm_cursor = 0;
        norm_count = 0;
        fail_cursor = 0;
        fail_count = 0;
        count = 0;
    }

    void push(const RunState& st, uint8_t rk, uint8_t enc, uint8_t is_fail, uint8_t ev_mode = 0) {
        if (is_fail) {
            fail_items[fail_cursor] = {st, rk, enc, 1, ev_mode};
            fail_cursor = (fail_cursor + 1) % kFailCap;
            if (fail_count < kFailCap) fail_count++;
        } else {
            norm_items[norm_cursor] = {st, rk, enc, 0, ev_mode};
            norm_cursor = (norm_cursor + 1) % kNormCap;
            if (norm_count < kNormCap) norm_count++;
        }
        count = norm_count + fail_count;
    }

    const PracticeSnapshotV3& sample(uint64_t sd, bool prefer_fail_half) const noexcept {
        bool pick_fail = false;
        if (fail_count > 0 && norm_count == 0) {
            pick_fail = true;
        } else if (fail_count > 0 && norm_count > 0) {
            const double p_fail = prefer_fail_half
                ? std::min(0.5, static_cast<double>(fail_count) / 64.0)
                : (static_cast<double>(fail_count) / static_cast<double>(count));
            uint64_t tmp = sd ^ 0x517CC1B727220A95ULL;
            const uint64_t h = Rng::splitmix64(tmp);
            const double u = static_cast<double>(h >> 11) * (1.0 / 9007199254740992.0);
            pick_fail = (u < p_fail);
        }
        const uint64_t h2 = sd ^ 0x9E3779B97F4A7C15ULL;
        if (pick_fail) {
            return fail_items[static_cast<int>(h2 % static_cast<uint64_t>(fail_count))];
        }
        return norm_items[static_cast<int>(h2 % static_cast<uint64_t>(norm_count))];
    }
};

struct E2Ev3VectorEnv {
    std::vector<RunState> envs;
    std::vector<RunState> post_combat_states;
    std::vector<RunState> pre_combat_snaps;
    std::vector<uint8_t>  pre_combat_valid;
    std::vector<uint8_t>  pre_combat_act;
    std::vector<uint8_t>  pre_combat_rk;
    std::vector<uint8_t>  pre_combat_enc;
    std::vector<uint8_t>  pre_combat_ev_mode;

    std::vector<int32_t>  cur_cand_env_acts;
    std::vector<uint8_t>  cur_cand_masks;

    std::vector<int8_t>   practice_pool_id;
    std::vector<uint8_t>  practice_from_event;
    std::vector<int16_t>  practice_start_hp;
    std::vector<int16_t>  practice_start_max_hp;
    std::vector<int16_t>  full_combat_start_hp;
    std::vector<int16_t>  full_combat_start_max_hp;

    std::vector<int8_t>   harvest_pool;
    std::vector<uint8_t>  harvest_is_fail;

    std::vector<uint8_t>  combat_lethal_active;
    std::vector<uint8_t>  last_lethal_overridden;
    std::vector<uint8_t>  last_lethal_found;

    std::vector<uint64_t> seeds;
    uint8_t ascension = 10;
    uint8_t auto_reset = 1;
    uint8_t emit_priv = 1;
    uint8_t character_mode = 0; // 0=Ironclad, 1=Silent, 2=Mixed(IC+Sil), 3=Fool, 4=MixedAll(6-char), 5=Necrobinder, 6=Regent, 7=Defect
    uint8_t dense_reward_shaping = 0;
    float   warmup_inject_prob = 0.0f;
    float   combat_practice_prob = 0.50f;
    float   lethal_assist_prob = 0.0f;
    int32_t lethal_max_expansions = 128;

    static constexpr int MAX_BAN_GROUPS = 8;
    float   card_ban_prob = 0.0f;
    uint8_t ban_group_count = 0;
    uint8_t ban_group_sizes[MAX_BAN_GROUPS] = {};
    CardId  ban_groups[MAX_BAN_GROUPS][RunState::MAX_BANNED_CARDS] = {};

    // v3.2 Module D: Optional zero-ABI map DAG risk DP features (default OFF -> bit-exact v3.1!)
    uint8_t enable_map_dag_v32 = 0;

    // v4.0 Cross-Class Card Pool Unlock (PrismaticGem, Kaleidoscope, SeaGlass, ColorfulPhilosophers, Splash; default OFF)
    uint8_t enable_allow_cross_class = 0;

    // v3.2 Module A: DOMiNO Latent-Archetype Conditioning (z=0 Master, z=1..K-1 Archetypes)
    static constexpr int MAX_Z = 8;
    uint8_t z_count = 1;
    float   z_probs[MAX_Z] = {1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    float   z_sym_drop_prob = 0.0f;
    uint8_t z_sym_drop_count = 0;
    CardId  z_sym_drop_pool[64] = {};
    std::vector<uint8_t>  env_z;
    std::vector<uint64_t> env_run_seed;

    // v3.2 Module C1: Online Auto-PickRate Weighted Ban Sampler
    static constexpr int MAX_AUTO_BAN_POOL = 64;
    float   auto_ban_prob = 0.0f;
    uint8_t auto_ban_k = 10;
    uint8_t auto_ban_n = 0;
    CardId  auto_ban_cards[MAX_AUTO_BAN_POOL] = {};
    float   auto_ban_weights[MAX_AUTO_BAN_POOL] = {};

    // v3.2 Module B: Combat Practice Combo-Deck Perturbation Packs
    static constexpr int MAX_COMBO_PACKS = 16;
    static constexpr int MAX_PACK_CARDS = 12;
    static constexpr int MAX_CRUTCH_CARDS = 48;
    float   combo_prac_prob = 0.0f;
    uint8_t combo_pack_count = 0;
    uint8_t combo_pack_sizes[MAX_COMBO_PACKS] = {};
    CardId  combo_packs[MAX_COMBO_PACKS][MAX_PACK_CARDS] = {};
    uint8_t crutch_count = 0;
    CardId  crutch_cards[MAX_CRUTCH_CARDS] = {};

    // v4.1 B-PPO: Two-Tier Online Boundary-Seed Filter (Probe -> Boundary)
    // - Tier 0 (Fresh): authentic random seed; on LOSS, enters probe_seeds (retries = hard_seed_probe_retries).
    // - Tier 1 (Probe): on ANY WIN, promoted once to boundary_seeds (retries = hard_seed_boundary_retries);
    //   if all probe retries fail (0/3), permanently dropped (zero unwinnable-seed poison!).
    // - Tier 2 (Boundary): certified solvable boundary seed (0 < p < 1); strictly finite retries, never re-enqueued.
    struct SeedPoolEntry {
        uint64_t seed = 0;
        uint8_t  retries = 0;
    };
    static constexpr int kProbeSeedCap    = 2048;
    static constexpr int kBoundarySeedCap = 2048;
    std::vector<SeedPoolEntry> probe_seeds;
    std::vector<SeedPoolEntry> boundary_seeds;
    int     probe_seed_head = 0;
    int     bnd_seed_head   = 0;
    float   hard_seed_prob = 0.0f;
    uint8_t hard_seed_probe_retries    = 2;
    uint8_t hard_seed_boundary_retries = 6;
    std::vector<uint8_t>  env_seed_tier;       // n: 0=fresh, 1=probe, 2=boundary (active run)
    std::vector<uint8_t>  step_was_hard_seed;  // n: 1 if transition just stepped belonged to tier > 0
    std::vector<uint64_t> step_done_seed;      // n: seed of completed full-run (0 if not done/prac)
    std::vector<uint8_t>  step_done_tier;      // n: tier of completed full-run
    std::vector<uint8_t>  step_done_won;       // n: 1 if completed full-run won
    std::vector<int32_t>  step_used_probe_idx; // n: index into probe_seeds drawn on reset (-1 if none)
    std::vector<int32_t>  step_used_bnd_idx;   // n: index into boundary_seeds drawn on reset (-1 if none)
    uint64_t hs_fresh_wins = 0, hs_fresh_losses = 0;
    uint64_t hs_probe_wins = 0, hs_probe_losses = 0;
    uint64_t hs_bnd_wins   = 0, hs_bnd_losses   = 0;

    // Stage 8 training-only targeted v0.115.0 event curriculum (default 0.0f = strictly authentic!)
    float event_curric_prob = 0.0f;
    std::vector<uint8_t> env_event_curric_bucket; // n: 0=authentic, 1..4=targeted bucket
    std::vector<uint8_t> step_was_event_curric;   // n: 1 if transition just stepped belonged to bucket > 0

    // v3.2 Completed Full-Run Deck Drain & Online Card Offer/Pick Counters (lock-free staging)
    struct CompletedRunRecord {
        int32_t  env_idx = 0;
        uint8_t  z = 0;
        uint8_t  won = 0;
        uint8_t  deck_len = 0;
        uint16_t cards[64] = {};
    };
    std::vector<CompletedRunRecord> step_completed;
    std::vector<uint8_t>            step_has_completed;
    std::vector<CompletedRunRecord> completed_runs;
    std::vector<uint16_t>           step_offered_ids;   // n * 8
    std::vector<uint8_t>            step_offered_cnt;   // n
    std::vector<uint16_t>           step_picked_id;     // n
    uint64_t card_offered_total[NUM_CARDS] = {};
    uint64_t card_picked_total[NUM_CARDS]  = {};

    static constexpr double kPoolWeights[4] = {0.10, 0.25, 0.25, 0.40};
    SnapshotPoolV3 pools[4];
    int passive_cursor = 0;
};

static inline bool is_draftable_deck_card_v32(const MasterCard& c) noexcept {
    if (c.id == CardId::NONE) return false;
    const CardMeta m = get_card_meta(c.id);
    if (m.type == CT_CURSE || m.type == CT_STATUS) return false;
    if (is_card_basic_master(c)) return false;
    return true;
}

static inline uint8_t sample_domino_z_v32(const E2Ev3VectorEnv& v, uint64_t sd) noexcept {
    if (v.z_count <= 1) return 0;
    uint64_t tmp = sd ^ 0xA24BAED4963EE407ULL;
    const uint64_t h = Rng::splitmix64(tmp);
    const double u = static_cast<double>(h >> 11) * (1.0 / 9007199254740992.0);
    double acc = 0.0;
    for (uint8_t k = 0; k < v.z_count; ++k) {
        acc += static_cast<double>(v.z_probs[k]);
        if (u < acc) return k;
    }
    return static_cast<uint8_t>(v.z_count - 1);
}

static inline void maybe_apply_card_bans(const E2Ev3VectorEnv& v, RunState& r, uint64_t sd, uint8_t env_z = 0) noexcept {
    // When DOMiNO is active (z_count > 1), Master mode z=0 NEVER receives card bans!
    if (v.z_count > 1 && env_z == 0) return;

    // 1. DOMiNO Step-0 Symmetry Breaking: deterministic per-z lightweight card dropout
    if (v.z_count > 1 && env_z >= 1 && v.z_sym_drop_prob > 0.0f && v.z_sym_drop_count > 0) {
        uint8_t cnt = 0;
        for (uint8_t i = 0; i < v.z_sym_drop_count && cnt < RunState::MAX_BANNED_CARDS; ++i) {
            uint64_t hk = (static_cast<uint64_t>(env_z) * 0x9E3779B97F4A7C15ULL) ^
                          (static_cast<uint64_t>(static_cast<uint16_t>(v.z_sym_drop_pool[i])) * 0xBF58476D1CE4E5B9ULL);
            hk = Rng::splitmix64(hk);
            const double uk = static_cast<double>(hk >> 11) * (1.0 / 9007199254740992.0);
            if (uk < static_cast<double>(v.z_sym_drop_prob)) {
                r.banned_cards[cnt++] = v.z_sym_drop_pool[i];
            }
        }
        r.ban_count = cnt;
        if (cnt > 0) return;
    }

    // 2. Online Auto-PickRate Weighted Per-Episode Ban Sampler
    if (v.auto_ban_prob > 0.0f && v.auto_ban_n > 0 && v.auto_ban_k > 0) {
        uint64_t tmp = sd ^ 0x94D049BB133111EBULL;
        const uint64_t h = Rng::splitmix64(tmp);
        const double u = static_cast<double>(h >> 11) * (1.0 / 9007199254740992.0);
        if (u < static_cast<double>(v.auto_ban_prob)) {
            uint8_t used[E2Ev3VectorEnv::MAX_AUTO_BAN_POOL] = {};
            const uint8_t target_k = std::min<uint8_t>(
                std::min<uint8_t>(v.auto_ban_k, v.auto_ban_n),
                static_cast<uint8_t>(RunState::MAX_BANNED_CARDS));
            uint8_t cnt = 0;
            for (uint8_t step = 0; step < target_k; ++step) {
                double wsum = 0.0;
                for (uint8_t j = 0; j < v.auto_ban_n; ++j) {
                    if (!used[j]) wsum += static_cast<double>(v.auto_ban_weights[j]);
                }
                if (wsum <= 1e-12) break;
                const uint64_t hj = Rng::splitmix64(tmp);
                double draw = static_cast<double>(hj >> 11) * (1.0 / 9007199254740992.0) * wsum;
                uint8_t pick = 0;
                double acc = 0.0;
                for (uint8_t j = 0; j < v.auto_ban_n; ++j) {
                    if (used[j]) continue;
                    pick = j;
                    acc += static_cast<double>(v.auto_ban_weights[j]);
                    if (draw <= acc) break;
                }
                used[pick] = 1;
                r.banned_cards[cnt++] = v.auto_ban_cards[pick];
            }
            r.ban_count = cnt;
            return;
        }
    }

    // 3. Static Multi-Ban Groups (v3.1 compatible)
    if (v.card_ban_prob <= 0.0f || v.ban_group_count == 0) return;
    uint64_t tmp = sd ^ 0xD1B54A32D192ED03ULL;
    const uint64_t h = Rng::splitmix64(tmp);
    const double u = static_cast<double>(h >> 11) * (1.0 / 9007199254740992.0);
    if (u < static_cast<double>(v.card_ban_prob)) {
        const uint64_t h2 = Rng::splitmix64(tmp);
        const int g = static_cast<int>(h2 % static_cast<uint64_t>(v.ban_group_count));
        const uint8_t cnt = std::min<uint8_t>(v.ban_group_sizes[g], static_cast<uint8_t>(RunState::MAX_BANNED_CARDS));
        r.ban_count = cnt;
        for (uint8_t i = 0; i < cnt; ++i) r.banned_cards[i] = v.ban_groups[g][i];
    }
}

static inline void maybe_perturb_practice_deck_v32(
    const E2Ev3VectorEnv& v, RunState& r, int pool_id, uint64_t sd) noexcept
{
    if (pool_id < 1 || v.combo_prac_prob <= 0.0f || v.combo_pack_count == 0) return;
    uint64_t tmp = sd ^ 0x6C62272E07BB0142ULL;
    const uint64_t h = Rng::splitmix64(tmp);
    const double u = static_cast<double>(h >> 11) * (1.0 / 9007199254740992.0);
    if (u >= static_cast<double>(v.combo_prac_prob)) return;

    const int pk = static_cast<int>(Rng::splitmix64(tmp) % static_cast<uint64_t>(v.combo_pack_count));
    const uint8_t psz = v.combo_pack_sizes[pk];
    if (psz == 0) return;

    // Remove up to psz crutch/non-basic cards from cloned deck to keep deck size realistic
    int removed = 0;
    for (int pass = 0; pass < 2 && removed < static_cast<int>(psz); ++pass) {
        for (int idx = static_cast<int>(r.deck_count) - 1; idx >= 0 && removed < static_cast<int>(psz); --idx) {
            if (r.deck_count <= 10) break;
            const MasterCard& mc = r.deck[idx];
            if (!is_draftable_deck_card_v32(mc)) continue;
            bool match = (pass == 1);
            if (pass == 0 && v.crutch_count > 0) {
                for (uint8_t ci = 0; ci < v.crutch_count; ++ci) {
                    if (mc.id == v.crutch_cards[ci]) { match = true; break; }
                }
            }
            if (!match) continue;
            r.deck[idx] = r.deck[r.deck_count - 1];
            r.deck_count--;
            removed++;
        }
    }
    for (uint8_t k = 0; k < psz; ++k) {
        const uint8_t upg = (r.act >= 3 && (k & 1u)) ? 1 : 0;
        run_add_card(r, v.combo_packs[pk][k], upg);
    }
}

static inline uint8_t draw_lethal_active_bit(uint64_t seed_val, uint64_t salt, float prob) noexcept {
    if (prob <= 0.0f) return 0;
    if (prob >= 1.0f) return 1;
    uint64_t h = seed_val ^ (salt * 0x9E3779B97F4A7C15ULL);
    h = Rng::splitmix64(h);
    double u = static_cast<double>(h >> 11) * (1.0 / 9007199254740992.0);
    return (u < static_cast<double>(prob)) ? 1 : 0;
}

static inline uint8_t resolve_env_character(uint8_t mode, uint64_t sd) noexcept {
    if (mode == 1) return CHAR_SILENT;
    if (mode == 2) return (sd & 1ULL) ? CHAR_SILENT : CHAR_IRONCLAD;
    if (mode == 3) return CHAR_FOOL;
    if (mode == 4) return static_cast<uint8_t>(sd % 6ULL); // 0=IC, 1=Silent, 2=Fool, 3=Necrobinder, 4=Regent, 5=Defect
    if (mode == 5) return CHAR_NECROBINDER;
    if (mode == 6) return CHAR_REGENT;
    if (mode == 7) return CHAR_DEFECT;
    return CHAR_IRONCLAD;
}

static inline void advance_post_combat_map_node_v3(RunState& pc, uint8_t from_event) noexcept {
    if (!from_event) {
        pc.floor++;
    }
    if (pc.current_room_type == MPT_BOSS && pc.act < 3) {
        enter_act(pc, static_cast<uint8_t>(pc.act + 1));
        return;
    }
    if (!from_event && pc.map.cur_row >= 0 && pc.map.cur_row + 1 < pc.map.boss_row()) {
        const int old_row = static_cast<int>(pc.map.cur_row);
        const int old_col = std::clamp(static_cast<int>(pc.map.cur_col), 0, MAP_WIDTH - 1);
        const int next_row = old_row + 1;
        const uint8_t cm = pc.map.child_mask[old_row][old_col];
        int chosen_col = -1;
        if (cm != 0) {
            int best_dist = 99;
            for (int c = 0; c < MAP_WIDTH; ++c) {
                if (!(cm & (1u << c))) continue;
                if (pc.map.point_type[next_row][c] == pc.current_room_type) {
                    int d = std::abs(c - old_col);
                    if (d < best_dist) { best_dist = d; chosen_col = c; }
                }
            }
            if (chosen_col < 0) {
                best_dist = 99;
                for (int c = 0; c < MAP_WIDTH; ++c) {
                    if (!(cm & (1u << c))) continue;
                    int d = std::abs(c - old_col);
                    if (d < best_dist) { best_dist = d; chosen_col = c; }
                }
            }
        }
        if (chosen_col < 0) {
            int best_dist = 99;
            for (int c = 0; c < MAP_WIDTH; ++c) {
                if (!pc.map.exists[next_row][c]) continue;
                int d = std::abs(c - old_col);
                if (d < best_dist) { best_dist = d; chosen_col = c; }
            }
        }
        pc.map.cur_row = static_cast<int8_t>(next_row);
        if (chosen_col >= 0) {
            pc.map.cur_col = static_cast<int8_t>(chosen_col);
        }
    }
    pc.phase = PHASE_MAP;
}

static inline void spawn_from_pool_v3(
    E2Ev3VectorEnv& v,
    int env_idx,
    int pool_id,
    uint64_t sd) noexcept
{
    const auto& pool = v.pools[pool_id];
    if (pool.count <= 0) {
        const uint8_t z_new = sample_domino_z_v32(v, sd);
        v.env_z[env_idx] = z_new;
        v.env_run_seed[env_idx] = sd;
        run_reset(v.envs[env_idx], sd, v.ascension, v.warmup_inject_prob, resolve_env_character(v.character_mode, sd));
        maybe_apply_card_bans(v, v.envs[env_idx], sd, z_new);
        v.practice_pool_id[env_idx] = -1;
        v.practice_from_event[env_idx] = 0;
        v.pre_combat_valid[env_idx] = 0;
        return;
    }
    const PracticeSnapshotV3& ps = pool.sample(sd, /*prefer_fail_half=*/(pool_id >= 1));
    RunState& r = v.envs[env_idx];

    run_clone_reseed(ps.state, r, Rng::splitmix64(v.seeds[env_idx]));
    maybe_perturb_practice_deck_v32(v, r, pool_id, sd);
    v.env_z[env_idx] = 0; // Combat practice always uses shared z=0 combat policy!
    r.done = 0;
    r.won = 0;
    r.practice_started = 1;

    v.practice_pool_id[env_idx] = static_cast<int8_t>(pool_id);
    v.practice_from_event[env_idx] = (ps.state.phase == PHASE_EVENT) ? 1 : 0;
    v.practice_start_hp[env_idx] = r.hp;
    v.practice_start_max_hp[env_idx] = std::max<int16_t>(1, r.max_hp);
    v.pre_combat_valid[env_idx] = 0;

    if (pool_id == 3) {
        r.is_combat_practice = r.map.has_second_boss ? 2 : 1;
        r.boss_stage = 0;
        r.map.cur_row = static_cast<int8_t>(r.map.boss_row());
        r.map.cur_col = MAP_WIDTH / 2;
        r.current_room_type = MPT_BOSS;
        int enc = pick_act_encounter(r, 2);
        start_run_combat(r, enc, 2);
    } else {
        r.is_combat_practice = 1;
        uint8_t rk = ps.room_kind;
        int enc = static_cast<int>(ps.enc_idx);
        uint8_t ev_mode = ps.is_failure ? ps.event_combat_mode : 0;
        if (!ps.is_failure) {
            if (pool_id == 1) {
                const bool boss_ready = (r.map.cur_row >= r.map.boss_row() - 2);
                if (rk == 2 && !boss_ready) rk = 1;
                else if (rk != 2 && boss_ready) rk = ((sd >> 7) & 1u) ? 2 : 1;
            } else if (pool_id == 2) {
                rk = (r.map.cur_row >= 5 && ((sd >> 7) & 1u)) ? 1 : 0;
            }
            enc = pick_act_encounter(r, rk);
        }
        if (ev_mode == 0) r.event_combat_tag = 0;
        r.current_room_type = (ev_mode > 0) ? MPT_UNKNOWN
            : ((rk == 2) ? MPT_BOSS : ((rk == 1) ? MPT_ELITE : MPT_MONSTER));
        start_run_combat(r, enc, rk, ev_mode);
    }
    if (v.lethal_assist_prob > 0.0f && env_idx >= 0 && static_cast<size_t>(env_idx) < v.combat_lethal_active.size()) {
        v.combat_lethal_active[static_cast<size_t>(env_idx)] =
            draw_lethal_active_bit(sd, static_cast<uint64_t>(r.floor * 131 + pool_id * 17 + 7), v.lethal_assist_prob);
    }
}


} // namespace sts2
