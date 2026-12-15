#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include "sts2/obs/coop_schema.hpp"
#include "sts2/obs/obs_encoder.hpp"

namespace sts2 {

// ============================================================================
// STSN-2P Unified Observation Encoder (T=256, base_seq_len=80, M=128)
// Reuses exact battle-tested 1P `encode_obs` per player (zero feature drift!),
// deduplicates shared entities (Enemies/Map/Boss), merges both players' active
// tokens & legal candidates into ONE joint interleaved action set, and enforces
// exact mathematical P0 <-> P1 permutation equivariance!
// ============================================================================

inline void encode_coop_obs(
    const CoopRunState& cr,
    // Per-player globals & relics (2 x 160, 2 x 208)
    float* globals_2p,           // float[2 * 160]
    float* relic_bits_2p,        // float[2 * 208]
    float* player_2p_ctx,        // float[2 * 8]
    float* shared_2p_ctx,        // float[8]
    // Active entity tokens (67 slots -> seq indices [13..79])
    int32_t* act_types,          // int32[67]
    int32_t* act_eids,           // int32[67]
    float* act_feats,            // float[67 * 24]
    uint8_t* act_owners,         // uint8[67]  (0=P0, 1=P1, 2=SHARED)
    // Per-player lossless deck & relic bags (2 x 48, 2 x 40)
    int32_t* deck_eids_2p,       // int32[2 * 48]
    uint8_t* deck_counts_2p,     // uint8[2 * 48 * 3]
    uint8_t* deck_meta_2p,       // uint8[2 * 48 * 2]
    int32_t* relic_eids_2p,      // int32[2 * 40]
    // Powers (2 players x 20, 6 shared enemies x 20)
    int16_t* p_pwr_ids_2p,       // int16[2 * 20]
    int16_t* p_pwr_amts_2p,      // int16[2 * 20]
    uint8_t* e_pwr_tok,          // uint8[6]   (active slot in [0..66], 255=empty)
    int16_t* e_pwr_ids,          // int16[6 * 20]
    int16_t* e_pwr_amts,         // int16[6 * 20]
    // Unified joint candidate actions (M = 128)
    uint8_t* cand_mask,          // uint8[128]
    int16_t* cand_src_tok,       // int16[128] (DIRECTLY in [0..79] Transformer seq space!)
    int16_t* cand_dst_tok,       // int16[128] (DIRECTLY in [0..79] Transformer seq space!)
    int16_t* cand_sem_type,      // int16[128] (0..43)
    float* cand_feats,           // float[128 * 32]
    int32_t* cand_env_act_id,    // int32[128] (joint_act passed directly to coop_run_step!)
    uint8_t* cand_owners,        // uint8[128] (0=P0, 1=P1, 2=SHARED)
    uint8_t* is_macro_out,       // uint8[1]
    // Optional privileged critic state (nullptr during eval / MCTS / Live!)
    float* priv_globals,         // float[32] or nullptr
    int32_t* priv_tok_types,     // int32[32] or nullptr
    int32_t* priv_tok_eids,      // int32[32] or nullptr
    float* priv_tok_feats        // float[32 * 12] or nullptr
) noexcept {
    // Zero all output buffers cleanly
    std::memset(globals_2p, 0, sizeof(float) * 2 * OBS_GLOBAL_F);
    std::memset(relic_bits_2p, 0, sizeof(float) * 2 * OBS_RELIC_BITS);
    std::memset(player_2p_ctx, 0, sizeof(float) * 2 * COOP_PLAYER_CTX_F);
    std::memset(shared_2p_ctx, 0, sizeof(float) * COOP_SHARED_CTX_F);
    std::memset(act_types, 0, sizeof(int32_t) * COOP_MAX_ACTIVE);
    std::memset(act_eids, 0, sizeof(int32_t) * COOP_MAX_ACTIVE);
    std::memset(act_feats, 0, sizeof(float) * COOP_MAX_ACTIVE * OBS_TOKEN_F);
    std::memset(act_owners, COOP_OWNER_SHARED, sizeof(uint8_t) * COOP_MAX_ACTIVE);
    std::memset(deck_eids_2p, 0, sizeof(int32_t) * 2 * OBS_MAX_DECK_BAG);
    std::memset(deck_counts_2p, 0, sizeof(uint8_t) * 2 * OBS_MAX_DECK_BAG * 3);
    std::memset(deck_meta_2p, 0, sizeof(uint8_t) * 2 * OBS_MAX_DECK_BAG * 2);
    std::memset(relic_eids_2p, 0, sizeof(int32_t) * 2 * OBS_MAX_RELIC_BAG);
    std::memset(p_pwr_ids_2p, 0, sizeof(int16_t) * 2 * OBS_MAX_POWERS);
    std::memset(p_pwr_amts_2p, 0, sizeof(int16_t) * 2 * OBS_MAX_POWERS);
    std::memset(e_pwr_tok, 255, sizeof(uint8_t) * OBS_MAX_ENEMIES);
    std::memset(e_pwr_ids, 0, sizeof(int16_t) * OBS_MAX_ENEMIES * OBS_MAX_POWERS);
    std::memset(e_pwr_amts, 0, sizeof(int16_t) * OBS_MAX_ENEMIES * OBS_MAX_POWERS);
    std::memset(cand_mask, 0, sizeof(uint8_t) * COOP_MAX_CANDS);
    std::memset(cand_src_tok, 0, sizeof(int16_t) * COOP_MAX_CANDS);
    std::memset(cand_dst_tok, 0, sizeof(int16_t) * COOP_MAX_CANDS);
    std::memset(cand_sem_type, 0, sizeof(int16_t) * COOP_MAX_CANDS);
    std::memset(cand_feats, 0, sizeof(float) * COOP_MAX_CANDS * COOP_CAND_F);
    std::memset(cand_env_act_id, 0, sizeof(int32_t) * COOP_MAX_CANDS);
    std::memset(cand_owners, COOP_OWNER_SHARED, sizeof(uint8_t) * COOP_MAX_CANDS);
    if (priv_globals)   std::memset(priv_globals, 0, sizeof(float) * PRIV_GLOBAL_F);
    if (priv_tok_types) std::memset(priv_tok_types, 0, sizeof(int32_t) * COOP_PRIV_MAX_TOKENS);
    if (priv_tok_eids)  std::memset(priv_tok_eids, 0, sizeof(int32_t) * COOP_PRIV_MAX_TOKENS);
    if (priv_tok_feats) std::memset(priv_tok_feats, 0, sizeof(float) * COOP_PRIV_MAX_TOKENS * PRIV_TOK_F);

    const bool in_combat = (cr.coop_phase == PHASE_COMBAT && !cr.done);
    *is_macro_out = in_combat ? 0 : 1;

    // 1. Build clean 1P RunState views for logical P0 & P1 and run battle-tested 1P `encode_obs` on each!
    //    In combat, we temporarily copy the shared CombatState with logical player k in `.player` & partner in `.ally`.
    RunState view[2];
    view[0] = cr.p[0];
    view[1] = cr.p[1];
    if (in_combat) {
        view[0].phase = PHASE_COMBAT;
        view[1].phase = PHASE_COMBAT;
        view[0].combat = cr.p[0].combat;
        set_active_player(view[0].combat, 0);
        view[1].combat = cr.p[0].combat;
        set_active_player(view[1].combat, 1);
        // A3 P0-1: Clear combat choice on non-actor view (and on BOTH views for CHOICE_TUTOR,
        // which is encoded directly below) so non-actor's encode_obs never sees a bogus choice
        // and never pollutes active tokens or drops candidates!
        if (cr.p[0].combat.choice.mode != CHOICE_NONE) {
            if (cr.p[0].combat.choice.mode == CHOICE_TUTOR) {
                view[0].combat.choice = ChoiceState{};
                view[1].combat.choice = ChoiceState{};
            } else {
                const uint8_t non_actor = (cr.p[0].combat.choice_actor_slot ^ 1u) & 1u;
                view[non_actor].combat.choice = ChoiceState{};
            }
        }
    } else {
        // Ensure non-combat views reflect coop_phase cleanly for shared phases
        if (cr.coop_phase == PHASE_MAP) {
            view[0].phase = PHASE_MAP;
            view[1].phase = PHASE_MAP;
        } else if (cr.coop_phase == PHASE_REST_SITE) {
            view[0].phase = PHASE_REST_SITE;
            view[1].phase = PHASE_REST_SITE;
        }
    }

    int32_t p_act_types[2][OBS_MAX_ACTIVE];
    int32_t p_act_eids[2][OBS_MAX_ACTIVE];
    float   p_act_feats[2][OBS_MAX_ACTIVE * OBS_TOKEN_F];
    uint8_t p_e_pwr_tok[2][OBS_MAX_ENEMIES];
    int16_t p_e_pwr_ids[2][OBS_MAX_ENEMIES * OBS_MAX_POWERS];
    int16_t p_e_pwr_amts[2][OBS_MAX_ENEMIES * OBS_MAX_POWERS];
    uint8_t p_cmask[2][OBS_MAX_CANDS];
    int16_t p_csrc[2][OBS_MAX_CANDS];
    int16_t p_cdst[2][OBS_MAX_CANDS];
    int16_t p_csem[2][OBS_MAX_CANDS];
    float   p_cfeats[2][OBS_MAX_CANDS * OBS_CAND_F];
    int32_t p_cact[2][OBS_MAX_CANDS];
    uint8_t p_ismacro[2] = {};
    float   p_priv_g[2][PRIV_GLOBAL_F];
    int32_t p_priv_t[2][PRIV_MAX_TOKENS];
    int32_t p_priv_e[2][PRIV_MAX_TOKENS];
    float   p_priv_f[2][PRIV_MAX_TOKENS * PRIV_TOK_F];

    const bool want_priv = (priv_globals != nullptr && priv_tok_types != nullptr && priv_tok_eids != nullptr && priv_tok_feats != nullptr);
    for (int k = 0; k < 2; ++k) {
        encode_obs(
            view[k],
            globals_2p + k * OBS_GLOBAL_F,
            relic_bits_2p + k * OBS_RELIC_BITS,
            p_act_types[k],
            p_act_eids[k],
            p_act_feats[k],
            deck_eids_2p + k * OBS_MAX_DECK_BAG,
            deck_counts_2p + k * OBS_MAX_DECK_BAG * 3,
            deck_meta_2p + k * OBS_MAX_DECK_BAG * 2,
            relic_eids_2p + k * OBS_MAX_RELIC_BAG,
            p_pwr_ids_2p + k * OBS_MAX_POWERS,
            p_pwr_amts_2p + k * OBS_MAX_POWERS,
            p_e_pwr_tok[k],
            p_e_pwr_ids[k],
            p_e_pwr_amts[k],
            p_cmask[k],
            p_csrc[k],
            p_cdst[k],
            p_csem[k],
            p_cfeats[k],
            p_cact[k],
            &p_ismacro[k],
            want_priv ? p_priv_g[k] : nullptr,
            want_priv ? p_priv_t[k] : nullptr,
            want_priv ? p_priv_e[k] : nullptr,
            want_priv ? p_priv_f[k] : nullptr,
            /*map_dag_v32=*/true
        );
    }

    // 2. Per-player 2P status features (symmetrically attached to tok[0] & tok[1]) + strictly symmetric shared_2p_ctx (tok[2])
    const CombatState& cs = cr.p[0].combat;
    // R2 L3 P2-1: Restore CHOICE_TUTOR mode indicator in ally's globals[70] after encode_obs (since choice was cleared before encode_obs)
    if (in_combat && cs.choice.mode == CHOICE_TUTOR) {
        globals_2p[(cs.choice_actor_slot & 1u) * OBS_GLOBAL_F + 70] = static_cast<float>(CHOICE_TUTOR) / 10.0f;
    }
    float hp_fracs[2] = {};
    for (int k = 0; k < 2; ++k) {
        const PlayerState& lp = get_logical_player(cs, static_cast<uint8_t>(k));
        const int16_t cur_hp = in_combat ? lp.hp : cr.p[k].hp;
        const int16_t cur_mhp = std::max<int16_t>(1, in_combat ? lp.max_hp : cr.p[k].max_hp);
        hp_fracs[k] = std::clamp(static_cast<float>(cur_hp) / static_cast<float>(cur_mhp), 0.0f, 1.0f);
        float* pc = player_2p_ctx + k * COOP_PLAYER_CTX_F;
        pc[0] = (in_combat && (lp.is_downed || lp.hp <= 0)) ? 1.0f : 0.0f;
        pc[1] = (in_combat && lp.ready_to_end_turn) ? 1.0f : 0.0f;
        pc[2] = (cr.coop_phase == PHASE_REST_SITE && (cr.rest_done_mask & (1u << k))) ? 1.0f : 0.0f;
        pc[3] = (!in_combat && cr.coop_phase != PHASE_MAP && cr.coop_phase != PHASE_REST_SITE &&
                 cr.coop_phase != PHASE_TREASURE && !cr.is_shared_event && cr.macro_actor == k) ? 1.0f : 0.0f;
        pc[4] = (in_combat && cs.choice.mode != CHOICE_NONE && cs.choice_actor_slot == k) ? 1.0f : 0.0f;
        pc[5] = in_combat ? std::min(1.0f, static_cast<float>(lp.powers.get(PowerId::IMITATION_LEARNING_POWER)) / 3.0f) : 0.0f;
        pc[6] = in_combat ? std::min(1.0f, static_cast<float>(lp.powers.get(PowerId::ENSEMBLE_POWER)) / 5.0f) : 0.0f;
        pc[7] = 1.0f;
    }
    shared_2p_ctx[0] = (player_2p_ctx[0] > 0.5f || player_2p_ctx[COOP_PLAYER_CTX_F] > 0.5f) ? 1.0f : 0.0f;
    shared_2p_ctx[1] = (player_2p_ctx[1] > 0.5f || player_2p_ctx[COOP_PLAYER_CTX_F + 1] > 0.5f) ? 1.0f : 0.0f;
    shared_2p_ctx[2] = cr.is_shared_event ? 1.0f : 0.0f;
    shared_2p_ctx[3] = (in_combat && cs.choice.mode != CHOICE_NONE) ? 1.0f : 0.0f;
    shared_2p_ctx[4] = in_combat ? std::min(1.0f, static_cast<float>(cs.total_cards_exhausted_combat) / 20.0f) : 0.0f;
    shared_2p_ctx[5] = 0.5f * (hp_fracs[0] + hp_fracs[1]);
    shared_2p_ctx[6] = std::min(hp_fracs[0], hp_fracs[1]);
    shared_2p_ctx[7] = 1.0f;

    // 3. Merge active entity tokens into [0..66] (seq indices [13..79]) and build per-player seq remap tables [0..47] -> [0..79]!
    int out_act = 0;
    int16_t seq_remap[2][OBS_SEQ_LEN];
    for (int k = 0; k < 2; ++k) {
        seq_remap[k][0] = static_cast<int16_t>(k); // P0 Self -> 0, P1 Self -> 1
        seq_remap[k][1] = 2;                       // Shared Context -> 2
        for (int b = 0; b < OBS_POOLED_SLOTS; ++b) {
            seq_remap[k][OBS_GLOBAL_TOKENS + b] = static_cast<int16_t>(COOP_GLOBAL_TOKENS + k * OBS_POOLED_SLOTS + b);
        }
        for (int a = 0; a < OBS_MAX_ACTIVE; ++a) {
            seq_remap[k][OBS_GLOBAL_TOKENS + OBS_POOLED_SLOTS + a] = -1; // P1-3 FIX: explicit unplaced sentinel (no silent Self alias!)
        }
    }

    auto push_active = [&](int32_t ttype, int32_t eid, const float* feats, uint8_t owner) -> int {
        if (out_act >= COOP_MAX_ACTIVE) return -1;
        int idx = out_act++;
        act_types[idx] = ttype;
        act_eids[idx] = eid;
        if (feats) std::memcpy(act_feats + idx * OBS_TOKEN_F, feats, sizeof(float) * OBS_TOKEN_F);
        act_owners[idx] = owner;
        return idx;
    };

    // 3a. Shared Enemies (taken once from P0 view; enemies are identical in combat; map enemy slot -> merged active slot!)
    if (in_combat) {
        int enemy_map_from_p0[OBS_MAX_ACTIVE];
        int enemy_map_from_p1[OBS_MAX_ACTIVE];
        for (int i = 0; i < OBS_MAX_ACTIVE; ++i) { enemy_map_from_p0[i] = -1; enemy_map_from_p1[i] = -1; }

        int e_idx_p0 = 0;
        for (int a = 0; a < OBS_MAX_ACTIVE; ++a) {
            if (p_act_types[0][a] != TOK_ENEMY) continue;
            // Find matching e_idx_p0-th enemy in P1's active array FIRST so we symmetrize defense-dependent intent channels!
            int b_match = -1;
            int seen_p1 = 0;
            for (int b = 0; b < OBS_MAX_ACTIVE; ++b) {
                if (p_act_types[1][b] != TOK_ENEMY) continue;
                if (seen_p1 == e_idx_p0) { b_match = b; break; }
                seen_p1++;
            }
            float sym_ef[OBS_TOKEN_F];
            if (b_match >= 0) {
                for (int f = 0; f < OBS_TOKEN_F; ++f) {
                    sym_ef[f] = 0.5f * (p_act_feats[0][a * OBS_TOKEN_F + f] + p_act_feats[1][b_match * OBS_TOKEN_F + f]);
                }
            } else {
                std::memcpy(sym_ef, p_act_feats[0] + a * OBS_TOKEN_F, sizeof(float) * OBS_TOKEN_F);
            }
            int dst = push_active(TOK_ENEMY, p_act_eids[0][a], sym_ef, COOP_OWNER_SHARED);
            if (dst >= 0) {
                enemy_map_from_p0[a] = dst;
                seq_remap[0][OBS_GLOBAL_TOKENS + OBS_POOLED_SLOTS + a] = static_cast<int16_t>(COOP_GLOBAL_TOKENS + COOP_POOLED_SLOTS + dst);
                if (b_match >= 0) {
                    enemy_map_from_p1[b_match] = dst;
                    seq_remap[1][OBS_GLOBAL_TOKENS + OBS_POOLED_SLOTS + b_match] = static_cast<int16_t>(COOP_GLOBAL_TOKENS + COOP_POOLED_SLOTS + dst);
                }
                // Match corresponding enemy power slot
                for (int m = 0; m < OBS_MAX_ENEMIES; ++m) {
                    if (p_e_pwr_tok[0][m] == static_cast<uint8_t>(a)) {
                        e_pwr_tok[m] = static_cast<uint8_t>(dst);
                        std::memcpy(e_pwr_ids + m * OBS_MAX_POWERS, p_e_pwr_ids[0] + m * OBS_MAX_POWERS, sizeof(int16_t) * OBS_MAX_POWERS);
                        std::memcpy(e_pwr_amts + m * OBS_MAX_POWERS, p_e_pwr_amts[0] + m * OBS_MAX_POWERS, sizeof(int16_t) * OBS_MAX_POWERS);
                        break;
                    }
                }
                e_idx_p0++;
            }
        }
    }

    // 3b. Shared Macro tokens (Boss preview, Map nodes, Map preview — strictly symmetric & overflow-proof!)
    //     3b-1: Current-Act Boss Preview emitted directly from shared map state (never lost to view[0] overflow!)
    {
        const RunState& r0 = cr.p[0];
        const int rows_left = std::max<int>(0, static_cast<int>(r0.map.boss_row()) - static_cast<int>(r0.map.cur_row));
        const int n_boss_toks = r0.map.has_second_boss ? 2 : 1;
        for (int b = 0; b < n_boss_toks; ++b) {
            MonsterId bmid = get_act_boss_monster_id(r0.biome, r0.act_boss_idx[b]);
            if (bmid == MonsterId::NONE) continue;
            float bf[OBS_TOKEN_F] = {};
            bf[0] = 1.0f;
            bf[1] = static_cast<float>(b);
            bf[2] = static_cast<float>(rows_left) / 17.0f;
            bf[3] = (r0.boss_stage == b) ? 1.0f : 0.0f;
            bf[4] = static_cast<float>(r0.act) / 3.0f;
            bf[5] = static_cast<float>(r0.ascension) / 10.0f;
            push_active(TOK_BOSS_PREVIEW, ent_monster(bmid), bf, COOP_OWNER_SHARED);
        }
    }
    //     3b-2: Shared Map Nodes ONLY in PHASE_MAP (match n-th TOK_MAP_NODE across P0 & P1, symmetrize FurCoat!)
    if (!in_combat && cr.coop_phase == PHASE_MAP) {
        int map_idx_p0 = 0;
        for (int a = 0; a < OBS_MAX_ACTIVE; ++a) {
            if (p_act_types[0][a] != TOK_MAP_NODE) continue;
            int b_match = -1, seen_p1 = 0;
            for (int b = 0; b < OBS_MAX_ACTIVE; ++b) {
                if (p_act_types[1][b] != TOK_MAP_NODE) continue;
                if (seen_p1 == map_idx_p0) { b_match = b; break; }
                seen_p1++;
            }
            float sym_mf[OBS_TOKEN_F];
            std::memcpy(sym_mf, p_act_feats[0] + a * OBS_TOKEN_F, sizeof(float) * OBS_TOKEN_F);
            if (b_match >= 0) {
                // Symmetrize FurCoat channels f[20] & f[21] via max (team-wide 1-HP marked nodes!)
                sym_mf[20] = std::max(sym_mf[20], p_act_feats[1][b_match * OBS_TOKEN_F + 20]);
                sym_mf[21] = std::max(sym_mf[21], p_act_feats[1][b_match * OBS_TOKEN_F + 21]);
            }
            int dst = push_active(TOK_MAP_NODE, p_act_eids[0][a], sym_mf, COOP_OWNER_SHARED);
            if (dst >= 0) {
                int16_t seq_i = static_cast<int16_t>(COOP_GLOBAL_TOKENS + COOP_POOLED_SLOTS + dst);
                seq_remap[0][OBS_GLOBAL_TOKENS + OBS_POOLED_SLOTS + a] = seq_i;
                if (b_match >= 0) {
                    seq_remap[1][OBS_GLOBAL_TOKENS + OBS_POOLED_SLOTS + b_match] = seq_i;
                }
            }
            map_idx_p0++;
        }
    }
    //     3b-3: Defer low-priority Shared 2D Map Lookahead Preview to Pass 5 so it NEVER crowds out Hands/Potions/Offers!
    // 3c. P1-3 FIX: Strictly symmetric priority-budget compaction for COOP_MAX_ACTIVE = 67!
    //     Pass 1: Shared Enemies + Boss Preview + Map Nodes (already above) + Shared Treasure/Event offers
    //     Pass 2: Active Modal Choice offers (CHOICE_TUTOR or choice_actor_slot) or Active Macro Offers/DeckSelect
    //     Pass 3a: Symmetric Hands (both players, exact symmetric quota cap if overflowing)
    //     Pass 3b: Symmetric Actionable Potions (both players, exact symmetric quota cap)
    //     Pass 4: Symmetric Passive Combat TOK_OFFERs (Orbs / Nightmare / Wuppy)
    //     Pass 5: Non-actionable Potions & Shared 2D Map Lookahead Previews (lowest priority)
    int potion_seq_idx[2][MAX_POTIONS];
    for (int k = 0; k < 2; ++k) for (int j = 0; j < MAX_POTIONS; ++j) potion_seq_idx[k][j] = -1;

    const int sh_lead = (cr.p[0].hp > 0) ? 0 : 1;
    const int sh_other = sh_lead ^ 1;
    const bool sh_both_alive = (cr.p[0].hp > 0 && cr.p[1].hp > 0);
    bool active_emitted[2][OBS_MAX_ACTIVE] = {};

    // Helper: map k's p_act index a into merged active buffer and track potion slot mapping
    int pot_slot_of_act[2][OBS_MAX_ACTIVE];
    for (int k = 0; k < 2; ++k) {
        for (int a = 0; a < OBS_MAX_ACTIVE; ++a) pot_slot_of_act[k][a] = -1;
        const auto& pl_pots = in_combat ? view[k].combat.player.potions : cr.p[k].potions;
        int pot_seen = 0;
        for (int a = 0; a < OBS_MAX_ACTIVE; ++a) {
            if (p_act_types[k][a] != TOK_POTION) continue;
            int non_empty = 0;
            for (int ps = 0; ps < MAX_POTIONS; ++ps) {
                if (pl_pots[ps] != PotionId::NONE) {
                    if (non_empty == pot_seen) { pot_slot_of_act[k][a] = ps; break; }
                    non_empty++;
                }
            }
            pot_seen++;
        }
    }

    auto emit_player_act = [&](int k, int a) -> bool {
        if (active_emitted[k][a]) return true;
        int32_t tt = p_act_types[k][a];
        int dst = push_active(tt, p_act_eids[k][a], p_act_feats[k] + a * OBS_TOKEN_F, static_cast<uint8_t>(k));
        if (dst < 0) return false;
        active_emitted[k][a] = true;
        int16_t seq_i = static_cast<int16_t>(COOP_GLOBAL_TOKENS + COOP_POOLED_SLOTS + dst);
        seq_remap[k][OBS_GLOBAL_TOKENS + OBS_POOLED_SLOTS + a] = seq_i;
        if (tt == TOK_POTION && pot_slot_of_act[k][a] >= 0) {
            potion_seq_idx[k][pot_slot_of_act[k][a]] = seq_i;
        }
        return true;
    };

    // Helper: emit two per-player index lists with EXACT symmetric quota under overflow (preserves P0 <-> P1 equivariance!)
    auto emit_symmetric_pass = [&](const int* list0, int n0, const int* list1, int n1) {
        const int rem = std::max<int>(0, COOP_MAX_ACTIVE - out_act);
        int cap0 = n0, cap1 = n1;
        if (n0 + n1 > rem) {
            const int half = rem / 2;
            if (n0 <= half) {
                cap0 = n0;
                cap1 = std::min<int>(n1, rem - n0);
            } else if (n1 <= half) {
                cap1 = n1;
                cap0 = std::min<int>(n0, rem - n1);
            } else {
                cap0 = half;
                cap1 = half;
            }
        }
        for (int i = 0; i < cap0; ++i) emit_player_act(0, list0[i]);
        for (int i = 0; i < cap1; ++i) emit_player_act(1, list1[i]);
    };

    // Pass 1b: Shared Treasure 2-relic offers & Shared Event TOK_OFFER/TOK_EVENT_CTX
    int16_t treas_r_seq[2] = {-1, -1};
    if (!in_combat && cr.coop_phase == PHASE_TREASURE) {
        for (int ri = 0; ri < 2; ++ri) {
            if (!(cr.treasure_taken_mask & (1u << ri)) && cr.treasure_relics[ri] != 0xFFFF && is_valid_relic_cat(cr.treasure_relics[ri])) {
                float of[OBS_TOKEN_F] = {};
                of[0] = 1.0f;
                of[4] = static_cast<float>(get_catalog_relic_rarity(cr.treasure_relics[ri])) / 7.0f;
                int dst = push_active(TOK_OFFER, ent_relic(get_catalog_relic_id(cr.treasure_relics[ri])), of, COOP_OWNER_SHARED);
                if (dst >= 0) treas_r_seq[ri] = static_cast<int16_t>(COOP_GLOBAL_TOKENS + COOP_POOLED_SLOTS + dst);
            }
        }
    } else if (!in_combat && cr.coop_phase == PHASE_EVENT && cr.is_shared_event) {
        int sh_offer_seen = 0, sh_evctx_seen = 0;
        for (int a = 0; a < OBS_MAX_ACTIVE; ++a) {
            int32_t tt = p_act_types[sh_lead][a];
            if (tt != TOK_OFFER && tt != TOK_EVENT_CTX) continue;
            float sym_f[OBS_TOKEN_F];
            const float* src_f = p_act_feats[sh_lead] + a * OBS_TOKEN_F;
            int b_match = -1;
            if (sh_both_alive) {
                const int target_occ = (tt == TOK_OFFER) ? sh_offer_seen++ : sh_evctx_seen++;
                int seen_other = 0;
                for (int b = 0; b < OBS_MAX_ACTIVE; ++b) {
                    if (p_act_types[sh_other][b] != tt) continue;
                    if (seen_other == target_occ) { b_match = b; break; }
                    seen_other++;
                }
                if (b_match >= 0) {
                    for (int f = 0; f < OBS_TOKEN_F; ++f) {
                        sym_f[f] = 0.5f * (p_act_feats[sh_lead][a * OBS_TOKEN_F + f] + p_act_feats[sh_other][b_match * OBS_TOKEN_F + f]);
                    }
                    src_f = sym_f;
                }
            }
            int dst = push_active(tt, p_act_eids[sh_lead][a], src_f, COOP_OWNER_SHARED);
            if (dst >= 0) {
                active_emitted[sh_lead][a] = true;
                int16_t seq_i = static_cast<int16_t>(COOP_GLOBAL_TOKENS + COOP_POOLED_SLOTS + dst);
                seq_remap[sh_lead][OBS_GLOBAL_TOKENS + OBS_POOLED_SLOTS + a] = seq_i;
                if (b_match >= 0) {
                    active_emitted[sh_other][b_match] = true;
                    seq_remap[sh_other][OBS_GLOBAL_TOKENS + OBS_POOLED_SLOTS + b_match] = seq_i;
                }
            }
        }
    }

    // Pass 2: Active Modal Choice offers (CHOICE_TUTOR or choice_actor_slot) & Active Macro Offers/DeckSelect
    int16_t tutor_seq[MAX_CHOICE_CANDS];
    int     tutor_ci[MAX_CHOICE_CANDS];
    float   tutor_cf[MAX_CHOICE_CANDS][COOP_CAND_F];
    int     tutor_n = 0;
    if (in_combat && cs.choice.mode == CHOICE_TUTOR) {
        const uint8_t ally_slot = cs.choice_actor_slot & 1u;
        const PlayerState& ap = get_logical_player(cs, ally_slot);
        const CombatState& ally_cs = view[ally_slot].combat;
        const bool ap_corrupt = (ap.powers.get(PowerId::CORRUPTION_POWER) > 0);
        const bool ap_free_atk = (ap.powers.get(PowerId::FREE_ATTACK_POWER) > 0);
        const bool ap_free_skl = (ap.powers.get(PowerId::FREE_SKILL_POWER) > 0);
        const bool ap_dampened = (ap.powers.get(PowerId::DAMPEN_POWER) > 0);
        const int16_t ap_tangled = ap.powers.get(PowerId::TANGLED_POWER);
        const uint8_t ally_char = cr.p[ally_slot].character;
        struct TutorSeen {
            CardId id; uint8_t flags; uint8_t eid; uint8_t eamt; uint8_t eflags; uint8_t aff;
            int8_t cov; int8_t cdt; int8_t cdp; int8_t cdc; int16_t misc; int16_t eextra;
        };
        TutorSeen seen[MAX_CHOICE_CANDS];
        int n_seen = 0;
        for (int ci = 0; ci < cs.choice.num_candidates && ci < MAX_CHOICE_CANDS; ++ci) {
            uint8_t d_idx = cs.choice.candidates[ci];
            if (d_idx >= ap.draw.count) continue;
            const CardInstance& dc = ap.draw.cards[d_idx];
            bool dup = false;
            for (int si = 0; si < n_seen; ++si) {
                if (seen[si].id == dc.id && seen[si].flags == dc.flags &&
                    seen[si].eid == dc.enchant_id && seen[si].eamt == dc.enchant_amt &&
                    seen[si].eflags == dc.enchant_flags && seen[si].aff == dc.afflictions &&
                    seen[si].cov == dc.cost_override && seen[si].cdt == dc.cost_delta_turn &&
                    seen[si].cdp == dc.cost_delta_until_played && seen[si].cdc == dc.cost_delta_combat &&
                    seen[si].misc == dc.misc && seen[si].eextra == dc.enchant_extra) {
                    dup = true;
                    break;
                }
            }
            if (dup) continue;
            if (n_seen < MAX_CHOICE_CANDS) {
                seen[n_seen++] = {dc.id, dc.flags, dc.enchant_id, dc.enchant_amt, dc.enchant_flags,
                                  dc.afflictions, dc.cost_override, dc.cost_delta_turn,
                                  dc.cost_delta_until_played, dc.cost_delta_combat, dc.misc, dc.enchant_extra};
            }
            const CardMeta dm = get_card_meta(dc.id);
            const bool upg = (dc.flags & CF_UPGRADED) != 0;
            const CardType eff_ct = get_effective_card_type(dc, dm);
            const int8_t ccost = get_card_cost_fast(ally_cs, dc, dm, eff_ct, ap_corrupt, ap_free_atk, ap_dampened, ap_tangled, ap_free_skl);
            const int32_t cdmg = (dc.id == CardId::MAD_SCIENCE && (dc.misc & 0x4000))
                ? ((eff_ct == CT_ATTACK) ? (dc.misc & 0xFF) : 0)
                : ((upg ? dm.upg_dmg : dm.base_dmg) + ((eff_ct == CT_ATTACK && dc.id != CardId::MAD_SCIENCE) ? dc.misc : 0));
            const int32_t cblk = (dc.id == CardId::MAD_SCIENCE && (dc.misc & 0x4000))
                ? ((eff_ct == CT_SKILL) ? (dc.misc & 0xFF) : 0)
                : ((upg ? dm.upg_blk : dm.base_blk) + ((dc.id == CardId::GENETIC_ALGORITHM) ? dc.misc : 0));
            float of[OBS_TOKEN_F] = {};
            of[0]  = 1.0f;
            of[2]  = upg ? 1.0f : 0.0f;
            of[3]  = static_cast<float>(ccost) / 5.0f;
            of[4]  = static_cast<float>(cdmg) / 30.0f;
            of[5]  = static_cast<float>(cblk) / 30.0f;
            of[6]  = static_cast<float>(CHOICE_TUTOR) / 10.0f;
            of[7]  = (eff_ct == CT_ATTACK) ? 1.0f : 0.0f;
            of[8]  = (eff_ct == CT_SKILL)  ? 1.0f : 0.0f;
            of[9]  = (eff_ct == CT_POWER)  ? 1.0f : 0.0f;
            of[10] = static_cast<float>(dc.enchant_id) / 22.0f;
            of[11] = static_cast<float>(dc.enchant_amt) / 10.0f;
            of[12] = (dc.id == CardId::SHOW_OFF) ? (static_cast<float>(5 + dc.misc) / 10.0f)
                   : (dc.id == CardId::THE_SCYTHE ? (static_cast<float>(dc.misc) / 20.0f) : 0.0f);
            of[13] = (dc.flags & CF_EXHAUST) ? 1.0f : 0.0f;
            of[14] = (dc.flags & CF_RETAIN) ? 1.0f : 0.0f;
            of[15] = (dc.flags & CF_ETHEREAL) ? 1.0f : 0.0f;
            of[16] = (dc.afflictions != 0) ? (static_cast<float>(dc.afflictions) / 16.0f) : 0.0f;
            of[17] = (dc.enchant_flags != 0) ? (static_cast<float>(dc.enchant_flags) / 16.0f) : 0.0f;
            of[18] = static_cast<float>(static_cast<int>(dc.cost_delta_turn) + static_cast<int>(dc.cost_delta_until_played) + static_cast<int>(dc.cost_delta_combat) + ((dc.cost_override >= 0) ? (dc.cost_override + 1) : 0)) / 5.0f;
            of[19] = (dc.enchant_extra != 0) ? (static_cast<float>(dc.enchant_extra) / 10.0f) : 0.0f;
            if (ally_char == CHAR_REGENT) {
                const bool free_star = ((dc.flags & (CF_FREE_TURN | CF_FREE_COMBAT)) != 0) ||
                                       ((dc.star_free_flags & (SFF_FREE_TURN | SFF_FREE_COMBAT)) != 0);
                of[22] = (!free_star && dm.star_cost > 0) ? (-static_cast<float>(dm.star_cost) / 7.0f) : 0.0f;
                of[23] = (dm.meta_flags & CMF_XSTAR) ? -1.0f : ((dm.meta_flags & CMF_XCOST) ? 1.0f : 0.0f);
            }
            int tok = push_active(TOK_OFFER, ent_card(dc.id), of, ally_slot);
            if (tok >= 0 && tutor_n < MAX_CHOICE_CANDS) {
                tutor_seq[tutor_n] = static_cast<int16_t>(COOP_GLOBAL_TOKENS + COOP_POOLED_SLOTS + tok);
                tutor_ci[tutor_n] = ci;
                std::memset(tutor_cf[tutor_n], 0, sizeof(float) * COOP_CAND_F);
                tutor_cf[tutor_n][0] = static_cast<float>(cdmg) / 30.0f;
                tutor_cf[tutor_n][1] = static_cast<float>(cblk) / 30.0f;
                tutor_cf[tutor_n][2] = static_cast<float>(ccost) / 5.0f;
                tutor_cf[tutor_n][3] = upg ? 1.0f : 0.0f;
                tutor_cf[tutor_n][4] = of[12];
                tutor_n++;
            }
        }
    } else if (in_combat && cs.choice.mode != CHOICE_NONE) {
        const uint8_t c_owner = cs.choice_actor_slot & 1u;
        // Emit choice owner's active choice targets (TOK_OFFER / TOK_DECK_SELECT / TOK_HAND_CARD referenced by choice) FIRST!
        for (int a = 0; a < OBS_MAX_ACTIVE; ++a) {
            int32_t tt = p_act_types[c_owner][a];
            if (tt == TOK_OFFER || tt == TOK_DECK_SELECT || tt == TOK_EVENT_CTX) {
                emit_player_act(c_owner, a);
            }
        }
    } else if (!in_combat) {
        if (cr.coop_phase == PHASE_REST_SITE) {
            int list0[OBS_MAX_ACTIVE], list1[OBS_MAX_ACTIVE];
            int n0 = 0, n1 = 0;
            for (int a = 0; a < OBS_MAX_ACTIVE; ++a) {
                if (p_act_types[0][a] == TOK_OFFER || p_act_types[0][a] == TOK_DECK_SELECT || p_act_types[0][a] == TOK_EVENT_CTX) list0[n0++] = a;
                if (p_act_types[1][a] == TOK_OFFER || p_act_types[1][a] == TOK_DECK_SELECT || p_act_types[1][a] == TOK_EVENT_CTX) list1[n1++] = a;
            }
            emit_symmetric_pass(list0, n0, list1, n1);
        } else if (cr.coop_phase != PHASE_MAP && cr.coop_phase != PHASE_TREASURE && !cr.is_shared_event) {
            const int ma = cr.macro_actor & 1;
            for (int a = 0; a < OBS_MAX_ACTIVE; ++a) {
                int32_t tt = p_act_types[ma][a];
                if (tt == TOK_OFFER || tt == TOK_DECK_SELECT || tt == TOK_EVENT_CTX) emit_player_act(ma, a);
            }
        }
    }

    // Pass 3a: Symmetric Hands (both players — NEVER starved by partner's passive Orbs/Nightmare/MapPreviews!)
    {
        int h0[OBS_MAX_ACTIVE], h1[OBS_MAX_ACTIVE];
        int nh0 = 0, nh1 = 0;
        for (int a = 0; a < OBS_MAX_ACTIVE; ++a) {
            if (!active_emitted[0][a] && p_act_types[0][a] == TOK_HAND_CARD) h0[nh0++] = a;
            if (!active_emitted[1][a] && p_act_types[1][a] == TOK_HAND_CARD) h1[nh1++] = a;
        }
        emit_symmetric_pass(h0, nh0, h1, nh1);
    }

    // Pass 3b: Symmetric Actionable Potions
    const bool pot_actionable =
        (in_combat && cs.choice.mode == CHOICE_NONE) ||
        (!in_combat && (phase_allows_ooc_potion(cr.coop_phase) || cr.coop_phase == PHASE_POTION_REWARD));
    if (pot_actionable) {
        int p0[OBS_MAX_ACTIVE], p1[OBS_MAX_ACTIVE];
        int np0 = 0, np1 = 0;
        for (int a = 0; a < OBS_MAX_ACTIVE; ++a) {
            if (!active_emitted[0][a] && p_act_types[0][a] == TOK_POTION) p0[np0++] = a;
            if (!active_emitted[1][a] && p_act_types[1][a] == TOK_POTION) p1[np1++] = a;
        }
        emit_symmetric_pass(p0, np0, p1, np1);
    }

    // Pass 4: Symmetric Passive Combat TOK_OFFERs (Defect/Fool Orbs, Nightmare, Wuppy HP)
    if (in_combat) {
        int o0[OBS_MAX_ACTIVE], o1[OBS_MAX_ACTIVE];
        int no0 = 0, no1 = 0;
        for (int a = 0; a < OBS_MAX_ACTIVE; ++a) {
            if (!active_emitted[0][a] && (p_act_types[0][a] == TOK_OFFER || p_act_types[0][a] == TOK_DECK_SELECT || p_act_types[0][a] == TOK_EVENT_CTX)) o0[no0++] = a;
            if (!active_emitted[1][a] && (p_act_types[1][a] == TOK_OFFER || p_act_types[1][a] == TOK_DECK_SELECT || p_act_types[1][a] == TOK_EVENT_CTX)) o1[no1++] = a;
        }
        emit_symmetric_pass(o0, no0, o1, no1);
    }

    // Pass 5a: Non-actionable Potions (lowest per-player priority)
    if (!pot_actionable) {
        int p0[OBS_MAX_ACTIVE], p1[OBS_MAX_ACTIVE];
        int np0 = 0, np1 = 0;
        for (int a = 0; a < OBS_MAX_ACTIVE; ++a) {
            if (!active_emitted[0][a] && p_act_types[0][a] == TOK_POTION) p0[np0++] = a;
            if (!active_emitted[1][a] && p_act_types[1][a] == TOK_POTION) p1[np1++] = a;
        }
        emit_symmetric_pass(p0, np0, p1, np1);
    }

    // Pass 5b: Shared 2D Map Lookahead Preview (skip in combat & PHASE_DECK_SELECT so deck-select tokens never truncate!)
    if (!in_combat && cr.coop_phase != PHASE_DECK_SELECT && cr.p[0].map.cur_row < cr.p[0].map.boss_row()) {
        const RunState& r0 = cr.p[0];
        const RunState& r1 = cr.p[1];
        const int max_bfs = (cr.coop_phase == PHASE_MAP) ? 6 : 3;
        const int mc = std::clamp<int>(r0.map.cur_col, 0, MAP_WIDTH - 1);
        uint8_t reach[7] = {};
        reach[0] = static_cast<uint8_t>(1u << mc);
        reach[1] = r0.map.get_next_col_mask(false);
        for (int d = 1; d < max_bfs; ++d) {
            int row_d = r0.map.cur_row + d;
            if (row_d >= r0.map.boss_row()) break;
            uint8_t next_m = 0;
            uint8_t cur_m = reach[d];
            while (cur_m) {
                int c = __builtin_ctz(cur_m);
                cur_m &= static_cast<uint8_t>(cur_m - 1);
                if (row_d + 1 == r0.map.boss_row()) {
                    next_m |= static_cast<uint8_t>(1u << (MAP_WIDTH / 2));
                } else if (row_d < MAX_MAP_ROWS) {
                    next_m |= r0.map.child_mask[row_d][c];
                }
            }
            reach[d + 1] = next_m;
        }
        const int start_d = (cr.coop_phase == PHASE_MAP) ? 2 : 1;
        const int end_d   = (cr.coop_phase == PHASE_MAP) ? max_bfs : 2;
        for (int d = start_d; d <= end_d && out_act < COOP_MAX_ACTIVE; ++d) {
            int row_d = r0.map.cur_row + d;
            if (row_d > r0.map.boss_row() || row_d >= MAX_MAP_ROWS) break;
            uint8_t m = reach[d];
            for (int c = 0; c < MAP_WIDTH && out_act < COOP_MAX_ACTIVE; ++c) {
                if (!(m & (1u << c))) continue;
                uint8_t pt = (row_d == r0.map.boss_row()) ? static_cast<uint8_t>(MPT_BOSS) : r0.map.point_type[row_d][c];
                float pf[OBS_TOKEN_F] = {};
                pf[0]  = 1.0f;
                pf[1]  = static_cast<float>(c - r0.map.cur_col) / 6.0f;
                pf[2]  = static_cast<float>(d) / 3.0f;
                pf[3]  = (pt == MPT_MONSTER) ? 1.0f : 0.0f;
                pf[4]  = (pt == MPT_ELITE) ? 1.0f : 0.0f;
                pf[5]  = (pt == MPT_REST_SITE) ? 1.0f : 0.0f;
                pf[6]  = (pt == MPT_SHOP) ? 1.0f : 0.0f;
                pf[7]  = (pt == MPT_UNKNOWN) ? 1.0f : 0.0f;
                pf[8]  = (pt == MPT_TREASURE) ? 1.0f : 0.0f;
                pf[9]  = (pt == MPT_BOSS) ? 1.0f : 0.0f;
                pf[10] = static_cast<float>(r0.map.max_elites_ahead[row_d][c]) / 6.0f;
                pf[11] = static_cast<float>(r0.map.max_rests_ahead[row_d][c]) / 6.0f;
                pf[12] = static_cast<float>(r0.map.max_shops_ahead[row_d][c]) / 3.0f;
                pf[13] = static_cast<float>(r0.map.max_unknowns_ahead[row_d][c]) / 10.0f;
                pf[14] = static_cast<float>(r0.map.dist_to_rest[row_d][c]) / 10.0f;
                pf[15] = static_cast<float>(r0.map.dist_to_shop[row_d][c]) / 10.0f;
                pf[16] = static_cast<float>(r0.map.dist_to_elite[row_d][c]) / 10.0f;
                pf[18] = static_cast<float>(__builtin_popcount(r0.map.child_mask[row_d][c])) / 4.0f;
                pf[19] = static_cast<float>(c) / 6.0f;
                const bool fc_mark =
                    (r0.fur_coat_act == r0.act && (r0.fur_coat_marked[row_d] & (1u << c))) ||
                    (r1.fur_coat_act == r1.act && (r1.fur_coat_marked[row_d] & (1u << c)));
                pf[20] = fc_mark ? 1.0f : 0.0f;
                pf[22] = static_cast<float>(r0.map.min_elites_ahead[row_d][c]) / 4.0f;
                pf[23] = static_cast<float>(r0.map.min_combats_ahead[row_d][c]) / 10.0f;
                push_active(TOK_MAP_PREVIEW, ENT_OFF_MAP_PT + pt, pf, COOP_OWNER_SHARED);
            }
        }
    }

    // 4. Emit Unified Joint Candidate Set (M <= 128) with COOP_CAND_F = 32 & zero Self-aliasing!
    int out_c = 0;
    auto push_cand = [&](int16_t src, int16_t dst, int16_t sem, const float* cf, int32_t env_act, uint8_t owner, int cf_len = COOP_CAND_F) {
        if (out_c >= COOP_MAX_CANDS) return;
        cand_mask[out_c] = 1;
        cand_src_tok[out_c] = std::clamp<int16_t>(src, 0, COOP_BASE_SEQ_LEN - 1);
        cand_dst_tok[out_c] = std::clamp<int16_t>(dst, 0, COOP_BASE_SEQ_LEN - 1);
        cand_sem_type[out_c] = std::clamp<int16_t>(sem, 0, COOP_CAND_SEM_VOCAB - 1);
        if (cf) std::memcpy(cand_feats + out_c * COOP_CAND_F, cf, sizeof(float) * std::min<int>(cf_len, COOP_CAND_F));
        cand_env_act_id[out_c] = env_act;
        cand_owners[out_c] = owner;
        out_c++;
    };

    auto remap_tok = [&](int k, int16_t raw_tok, bool& overflowed) -> int16_t {
        int16_t r = seq_remap[k][std::clamp<int16_t>(raw_tok, 0, OBS_SEQ_LEN - 1)];
        if (r < 0) {
            overflowed = true;
            return static_cast<int16_t>(k);
        }
        overflowed = false;
        return r;
    };

    // P1-2 FIX: Populate channels 16..24 of COOP_CAND_F with player k's exact per-slot enemy debuff / multiplier / hit-count ownership!
    auto fill_2p_enemy_cf = [&](float* cf, uint8_t k, int target_ei, bool is_osty_atk) {
        const uint8_t other = k ^ 1u;
        if (target_ei >= 0 && target_ei < cs.num_enemies && cs.enemies[target_ei].alive) {
            const EnemyState& e = cs.enemies[target_ei];
            const int32_t kd_m = is_osty_atk
                ? std::min<int32_t>(64, std::max<int32_t>(1, static_cast<int32_t>(e.knockdown_flanking_mult[0])) *
                                        std::max<int32_t>(1, static_cast<int32_t>(e.knockdown_flanking_mult[1])))
                : std::max<int32_t>(1, static_cast<int32_t>(e.knockdown_flanking_mult[k]));
            cf[16] = std::log2(static_cast<float>(kd_m)) / 4.0f;
            cf[17] = std::min(1.0f, static_cast<float>(e.tag_team_extra[k]) / 3.0f);
            cf[18] = std::min(1.0f, static_cast<float>(e.atk_hits_taken_by_slot[other] + e.osty_atk_hits_turn) / 6.0f);
            cf[19] = std::min(1.0f, static_cast<float>(e.atk_hits_taken_by_slot[k]) / 6.0f);
            cf[20] = std::min(1.0f, static_cast<float>(e.impaled_arrows_by_slot[k]) / 4.0f);
            cf[21] = std::min(1.0f, static_cast<float>(e.strangle_by_slot[k]) / 10.0f);
            cf[22] = std::min(1.0f, static_cast<float>(e.oblivion_by_slot[k]) / 10.0f);
            cf[23] = std::min(1.0f, static_cast<float>(e.sic_em_by_slot[k]) / 10.0f);
            cf[24] = (e.sandpit_by_slot[k] > 0) ? (1.0f / static_cast<float>(e.sandpit_by_slot[k])) : 0.0f;
        } else {
            int32_t max_kd = 1, max_tt = 0, max_ah = 0, max_oh = 0, max_imp = 0;
            int32_t sum_str = 0, sum_obl = 0, sum_sic = 0;
            float max_sp = 0.0f;
            for (int ei = 0; ei < cs.num_enemies; ++ei) {
                const EnemyState& e = cs.enemies[ei];
                if (!e.alive || (e.flags & EF_REVIVING)) continue;
                const int32_t kd_m = is_osty_atk
                    ? std::min<int32_t>(64, std::max<int32_t>(1, static_cast<int32_t>(e.knockdown_flanking_mult[0])) *
                                            std::max<int32_t>(1, static_cast<int32_t>(e.knockdown_flanking_mult[1])))
                    : std::max<int32_t>(1, static_cast<int32_t>(e.knockdown_flanking_mult[k]));
                max_kd  = std::max(max_kd, kd_m);
                max_tt  = std::max<int32_t>(max_tt, e.tag_team_extra[k]);
                max_ah  = std::max<int32_t>(max_ah, static_cast<int32_t>(e.atk_hits_taken_by_slot[other]) + static_cast<int32_t>(e.osty_atk_hits_turn));
                max_oh  = std::max<int32_t>(max_oh, e.atk_hits_taken_by_slot[k]);
                max_imp = std::max<int32_t>(max_imp, e.impaled_arrows_by_slot[k]);
                sum_str += e.strangle_by_slot[k];
                sum_obl += e.oblivion_by_slot[k];
                sum_sic += e.sic_em_by_slot[k];
                if (e.sandpit_by_slot[k] > 0) max_sp = std::max(max_sp, 1.0f / static_cast<float>(e.sandpit_by_slot[k]));
            }
            cf[16] = std::log2(static_cast<float>(max_kd)) / 4.0f;
            cf[17] = std::min(1.0f, static_cast<float>(max_tt) / 3.0f);
            cf[18] = std::min(1.0f, static_cast<float>(max_ah) / 6.0f);
            cf[19] = std::min(1.0f, static_cast<float>(max_oh) / 6.0f);
            cf[20] = std::min(1.0f, static_cast<float>(max_imp) / 4.0f);
            cf[21] = std::min(1.0f, static_cast<float>(sum_str) / 10.0f);
            cf[22] = std::min(1.0f, static_cast<float>(sum_obl) / 10.0f);
            cf[23] = std::min(1.0f, static_cast<float>(sum_sic) / 10.0f);
            cf[24] = max_sp;
        }
    };

    if (in_combat) {
        if (cs.choice.mode != CHOICE_NONE) {
            if (cs.choice.mode == CHOICE_TUTOR) {
                const uint8_t ally_slot = cs.choice_actor_slot & 1u;
                for (int ti = 0; ti < tutor_n; ++ti) {
                    push_cand(tutor_seq[ti], static_cast<int16_t>(ally_slot), CSEM_COMBAT_CHOICE, tutor_cf[ti],
                              static_cast<int32_t>(ally_slot) * COOP_ACT_PLAYER_STRIDE + 300 + tutor_ci[ti], ally_slot);
                }
            } else {
                const uint8_t c_owner = cs.choice_actor_slot & 1u;
                int non_ov = 0;
                for (int j = 0; j < OBS_MAX_CANDS; ++j) {
                    if (!p_cmask[c_owner][j]) continue;
                    bool ov_s = false, ov_d = false;
                    remap_tok(c_owner, p_csrc[c_owner][j], ov_s);
                    remap_tok(c_owner, p_cdst[c_owner][j], ov_d);
                    if (!ov_s && !ov_d) non_ov++;
                }
                for (int j = 0; j < OBS_MAX_CANDS; ++j) {
                    if (!p_cmask[c_owner][j]) continue;
                    bool ov_s = false, ov_d = false;
                    int16_t s_tok = remap_tok(c_owner, p_csrc[c_owner][j], ov_s);
                    int16_t d_tok = remap_tok(c_owner, p_cdst[c_owner][j], ov_d);
                    if ((ov_s || ov_d) && non_ov > 0) continue;
                    push_cand(s_tok, d_tok, p_csem[c_owner][j], p_cfeats[c_owner] + j * OBS_CAND_F,
                              static_cast<int32_t>(c_owner) * COOP_ACT_PLAYER_STRIDE + p_cact[c_owner][j], c_owner, OBS_CAND_F);
                }
            }
        } else {
            // Normal interleaved 2P combat: emit union of ALL legal actions for BOTH alive non-ready players!
            // A3 P1-3 & Obs P2 FIX: Symmetric cap = 64 when BOTH players can act, releasing full 128 when partner is ready/downed!
            const bool p0_can_act = !(view[0].combat.player.is_downed || view[0].combat.player.hp <= 0 || view[0].combat.player.ready_to_end_turn);
            const bool p1_can_act = !(view[1].combat.player.is_downed || view[1].combat.player.hp <= 0 || view[1].combat.player.ready_to_end_turn);
            const int max_cands_per_player = (p0_can_act && p1_can_act) ? (COOP_MAX_CANDS / 2) : COOP_MAX_CANDS;

            for (int k = 0; k < 2; ++k) {
                const PlayerState& lp = view[k].combat.player;
                const PlayerState& ap = view[k].combat.ally;
                if (lp.is_downed || lp.hp <= 0 || lp.ready_to_end_turn) continue;
                const bool ally_alive = (!ap.is_downed && ap.hp > 0);
                int k_cands = 0;

                int non_ov = 0;
                for (int j = 0; j < OBS_MAX_CANDS; ++j) {
                    if (!p_cmask[k][j]) continue;
                    bool ov_s = false, ov_d = false;
                    remap_tok(k, p_csrc[k][j], ov_s);
                    remap_tok(k, p_cdst[k][j], ov_d);
                    if (!ov_s && !ov_d) non_ov++;
                }

                for (int j = 0; j < OBS_MAX_CANDS && k_cands < max_cands_per_player; ++j) {
                    if (!p_cmask[k][j]) continue;
                    int32_t lact = p_cact[k][j];
                    bool ov_s = false, ov_d = false;
                    int16_t s_tok = remap_tok(k, p_csrc[k][j], ov_s);
                    int16_t d_tok = remap_tok(k, p_cdst[k][j], ov_d);
                    if ((ov_s || ov_d) && non_ov > 0) continue;
                    int16_t sem = p_csem[k][j];
                    int target_ei = -1;
                    bool is_osty_atk = false;
                    // Redirect AnyAlly cards' dst pointer directly to ally's global token tok[k ^ 1]!
                    if (lact >= 1 && lact <= 60) {
                        int hi = (lact - 1) / 6;
                        int ti = (lact - 1) % 6;
                        if (hi >= 0 && hi < lp.hand.count) {
                            const CardInstance& hc = lp.hand.cards[hi];
                            const CardMeta hm = get_card_meta(hc.id);
                            const TargetType tt = get_combat_card_target(view[k].combat, hc, hm);
                            is_osty_atk = is_osty_attack_card(hc.id);
                            if (tt == TT_ANY_ALLY) {
                                if (!ally_alive) continue;
                                d_tok = static_cast<int16_t>(k ^ 1);
                                sem = CSEM_PLAY_CARD_ALLY;
                            } else if (tt == TT_ANY_ENEMY) {
                                target_ei = ti;
                            }
                        }
                    } else if (lact >= 61 && lact < 79) {
                        int ti = (lact - 61) % 6;
                        if (sem == CSEM_USE_POTION_TARGET) target_ei = ti;
                    } else if (lact >= 100 && lact < 112) {
                        int ti = (lact - 100) % 6;
                        if (sem == CSEM_USE_POTION_TARGET) target_ei = ti;
                    } else if (lact >= ACT_EXT_COMBAT_POT_START && lact < ACT_EXT_COMBAT_POT_START + 30) {
                        int ti = (lact - ACT_EXT_COMBAT_POT_START) % 6;
                        if (sem == CSEM_USE_POTION_TARGET) target_ei = ti;
                    }
                    float cf[COOP_CAND_F] = {};
                    std::memcpy(cf, p_cfeats[k] + j * OBS_CAND_F, sizeof(float) * OBS_CAND_F);
                    fill_2p_enemy_cf(cf, static_cast<uint8_t>(k), target_ei, is_osty_atk);
                    push_cand(s_tok, d_tok, sem, cf,
                              k * COOP_ACT_PLAYER_STRIDE + lact, static_cast<uint8_t>(k));
                    k_cands++;
                }

                // Append AnyPlayer potions targeting alive ally (deduplicated by PotionId, skip if potion token overflowed)!
                if (ally_alive && view[k].combat.potions_enabled) {
                    for (int ps = 0; ps < lp.potion_slots && ps < MAX_POTIONS && k_cands < max_cands_per_player; ++ps) {
                        if (!can_use_potion_on_ally_2p(view[k].combat, ps)) continue;
                        if (potion_seq_idx[k][ps] < 0) continue;
                        bool dup_pot = false;
                        for (int pj = 0; pj < ps; ++pj) {
                            if (lp.potions[pj] == lp.potions[ps] && can_use_potion_on_ally_2p(view[k].combat, pj)) {
                                dup_pot = true;
                                break;
                            }
                        }
                        if (dup_pot) continue;
                        float cf[COOP_CAND_F] = {};
                        cf[0] = 1.0f;
                        cf[1] = static_cast<float>(ap.hp) / static_cast<float>(std::max<int16_t>(1, ap.max_hp));
                        cf[2] = static_cast<float>(ap.block) / 30.0f;
                        push_cand(static_cast<int16_t>(potion_seq_idx[k][ps]), static_cast<int16_t>(k ^ 1),
                                  CSEM_USE_POTION_ALLY, cf,
                                  k * COOP_ACT_PLAYER_STRIDE + ACT_EXT_COMBAT_POT_ALLY_START + ps,
                                  static_cast<uint8_t>(k));
                        k_cands++;
                    }
                }
            }
        }
    } else if (cr.coop_phase == PHASE_MAP) {
        // Shared map column choices (owner = SHARED, dst = SharedCtx tok[2] when 1P dst was 0!)
        for (int j = 0; j < OBS_MAX_CANDS; ++j) {
            if (!p_cmask[0][j]) continue;
            int32_t lact = p_cact[0][j];
            if (lact >= E2E_ACT_MAP_START && lact < E2E_ACT_MAP_START + 7) {
                bool ov_s = false, ov_d = false;
                int16_t s_tok = remap_tok(0, p_csrc[0][j], ov_s);
                int16_t d_tok = (p_cdst[0][j] == 0)
                    ? static_cast<int16_t>(COOP_OWNER_SHARED)
                    : remap_tok(0, p_cdst[0][j], ov_d);
                if (ov_s || ov_d) continue;
                float sym_cf[COOP_CAND_F] = {};
                std::memcpy(sym_cf, p_cfeats[0] + j * OBS_CAND_F, sizeof(float) * OBS_CAND_F);
                // Symmetrize FurCoat channels cf[11] & cf[12] across P0 & P1
                for (int j1 = 0; j1 < OBS_MAX_CANDS; ++j1) {
                    if (p_cmask[1][j1] && p_cact[1][j1] == lact) {
                        sym_cf[11] = std::max(sym_cf[11], p_cfeats[1][j1 * OBS_CAND_F + 11]);
                        sym_cf[12] = std::max(sym_cf[12], p_cfeats[1][j1 * OBS_CAND_F + 12]);
                        break;
                    }
                }
                push_cand(s_tok, d_tok, p_csem[0][j], sym_cf, lact, COOP_OWNER_SHARED);
            }
        }
        // Symmetric out-of-combat potion drink / discard for BOTH alive players (strictly [400..409] U [450..459])!
        for (int k = 0; k < 2; ++k) {
            if (cr.p[k].hp <= 0) continue; // R3 P1-2: OOC-dead player cannot use/discard OOC potions!
            for (int j = 0; j < OBS_MAX_CANDS; ++j) {
                if (!p_cmask[k][j]) continue;
                int32_t lact = p_cact[k][j];
                const bool is_ooc_pot =
                    (lact >= ACT_EXT_OOC_DRINK_START && lact < ACT_EXT_OOC_DRINK_START + MAX_POTIONS) ||
                    (lact >= ACT_EXT_OOC_DISCARD_START && lact < ACT_EXT_OOC_DISCARD_START + MAX_POTIONS);
                if (is_ooc_pot) {
                    bool ov_s = false, ov_d = false;
                    int16_t s_tok = remap_tok(k, p_csrc[k][j], ov_s);
                    int16_t d_tok = remap_tok(k, p_cdst[k][j], ov_d);
                    if (ov_s || ov_d) continue;
                    push_cand(s_tok, d_tok, p_csem[k][j], p_cfeats[k] + j * OBS_CAND_F,
                              k * COOP_ACT_PLAYER_STRIDE + lact, static_cast<uint8_t>(k), OBS_CAND_F);
                }
            }
        }
    } else if (cr.coop_phase == PHASE_REST_SITE) {
        // Joint simultaneous Rest Site: emit ALL options for each player not yet in rest_done_mask + Mend(ally)!
        for (int k = 0; k < 2; ++k) {
            if (cr.rest_done_mask & (1u << k)) continue;
            for (int j = 0; j < OBS_MAX_CANDS; ++j) {
                if (!p_cmask[k][j]) continue;
                bool ov_s = false, ov_d = false;
                int16_t s_tok = remap_tok(k, p_csrc[k][j], ov_s);
                int16_t d_tok = remap_tok(k, p_cdst[k][j], ov_d);
                if (ov_s || ov_d) continue;
                push_cand(s_tok, d_tok, p_csem[k][j], p_cfeats[k] + j * OBS_CAND_F,
                          k * COOP_ACT_PLAYER_STRIDE + p_cact[k][j], static_cast<uint8_t>(k), OBS_CAND_F);
            }
            // Add MendRestSiteOption (heals alive ally 30% MaxHP + ally RegalPillow + ally StoneHumidifier!)
            // Respect MiniatureTent once-per-option rest_used_mask bit 512 AND alive ally gate (R3 P1-1)!
            if (cr.p[k].hp > 0 && cr.p[k ^ 1].hp > 0 && !(cr.p[k].rest_used_mask & 512u)) {
                const RunState& ally = cr.p[k ^ 1];
                int32_t mend_heal = static_cast<int32_t>(std::floor(static_cast<double>(ally.max_hp) * Sts2MacroConstants::kRestHealFrac));
                if (ally.macro_relic_mask & MRF_REGAL_PILLOW) mend_heal += 15;
                int32_t eff_heal = std::min<int32_t>(mend_heal, std::max<int32_t>(0, ally.max_hp - ally.hp));
                float cf[COOP_CAND_F] = {};
                cf[0] = static_cast<float>(eff_heal) / static_cast<float>(std::max<int16_t>(1, ally.max_hp));
                cf[1] = static_cast<float>(ally.hp) / static_cast<float>(std::max<int16_t>(1, ally.max_hp));
                cf[2] = (ally.macro_relic_mask & MRF_STONE_HUMIDIFIER) ? 1.0f : 0.0f;
                push_cand(static_cast<int16_t>(k), static_cast<int16_t>(k ^ 1), CSEM_REST_MEND, cf,
                          k * COOP_ACT_PLAYER_STRIDE + ACT_EXT_REST_MEND, static_cast<uint8_t>(k));
            }
        }
    } else if (cr.coop_phase == PHASE_TREASURE) {
        // Strictly P0 <-> P1 permutation-equivariant 2-relic drafting (offers emitted in Pass 1b!)
        for (int k = 0; k < 2; ++k) {
            if (cr.treasure_done_mask & (1u << k)) continue;
            for (int ri = 0; ri < 2; ++ri) {
                if (treas_r_seq[ri] < 0) continue;
                float cf[COOP_CAND_F] = {};
                cf[0] = 1.0f;
                push_cand(treas_r_seq[ri], static_cast<int16_t>(k), CSEM_RELIC_TAKE, cf,
                          k * COOP_ACT_PLAYER_STRIDE + ACT_EXT_TREASURE_2P_BASE + ri, static_cast<uint8_t>(k));
            }
            float cf_skip[COOP_CAND_F] = {};
            push_cand(static_cast<int16_t>(k), static_cast<int16_t>(k), CSEM_RELIC_SKIP, cf_skip,
                      k * COOP_ACT_PLAYER_STRIDE + ACT_EXT_TREASURE_2P_BASE + 2, static_cast<uint8_t>(k));
        }
    } else if (cr.coop_phase == PHASE_EVENT && cr.is_shared_event) {
        for (int j = 0; j < OBS_MAX_CANDS; ++j) {
            if (!p_cmask[sh_lead][j]) continue;
            int32_t lact = p_cact[sh_lead][j];
            if ((lact >= ACT_EXT_OOC_DRINK_START && lact < ACT_EXT_OOC_DRINK_START + MAX_POTIONS) ||
                (lact >= ACT_EXT_OOC_DISCARD_START && lact < ACT_EXT_OOC_DISCARD_START + MAX_POTIONS)) continue;
            bool ov_s = false, ov_d = false;
            int16_t s_tok = remap_tok(sh_lead, p_csrc[sh_lead][j], ov_s);
            int16_t d_tok = (p_cdst[sh_lead][j] == 0)
                ? static_cast<int16_t>(COOP_OWNER_SHARED)
                : remap_tok(sh_lead, p_cdst[sh_lead][j], ov_d);
            if (ov_s || ov_d) continue;
            // Symmetrize shared event option candidate features across alive P0 & P1!
            float sym_cf[COOP_CAND_F] = {};
            std::memcpy(sym_cf, p_cfeats[sh_lead] + j * OBS_CAND_F, sizeof(float) * OBS_CAND_F);
            if (sh_both_alive) {
                for (int j1 = 0; j1 < OBS_MAX_CANDS; ++j1) {
                    if (p_cmask[sh_other][j1] && p_cact[sh_other][j1] == lact) {
                        for (int f = 0; f < OBS_CAND_F; ++f) {
                            sym_cf[f] = 0.5f * (sym_cf[f] + p_cfeats[sh_other][j1 * OBS_CAND_F + f]);
                        }
                        break;
                    }
                }
            }
            push_cand(s_tok, d_tok, CSEM_SHARED_EVENT_OPT, sym_cf, lact, COOP_OWNER_SHARED);
        }
    } else {
        // Sequential independent macro phase (Ancient, CardReward, Shop, PotionReward, RelicReward, DeckSelect, Non-Shared Event)
        const uint8_t k = cr.macro_actor & 1u;
        int non_ov = 0;
        for (int j = 0; j < OBS_MAX_CANDS; ++j) {
            if (!p_cmask[k][j]) continue;
            bool ov_s = false, ov_d = false;
            remap_tok(k, p_csrc[k][j], ov_s);
            remap_tok(k, p_cdst[k][j], ov_d);
            if (!ov_s && !ov_d) non_ov++;
        }
        for (int j = 0; j < OBS_MAX_CANDS; ++j) {
            if (!p_cmask[k][j]) continue;
            bool ov_s = false, ov_d = false;
            int16_t s_tok = remap_tok(k, p_csrc[k][j], ov_s);
            int16_t d_tok = remap_tok(k, p_cdst[k][j], ov_d);
            if ((ov_s || ov_d) && non_ov > 0) continue;
            push_cand(s_tok, d_tok, p_csem[k][j], p_cfeats[k] + j * OBS_CAND_F,
                      static_cast<int32_t>(k) * COOP_ACT_PLAYER_STRIDE + p_cact[k][j], k, OBS_CAND_F);
        }
    }

    // Safety fallback: never emit an all-zero cand_mask (prevents NaN softmax on terminal/degenerate states!)
    if (out_c == 0) {
        push_cand(COOP_OWNER_SHARED, COOP_OWNER_SHARED, CSEM_END_TURN, nullptr, 0, COOP_OWNER_SHARED);
    }

    // 5. Merge strictly P0 <-> P1 invariant 1-Bit Privileged Critic features (training only!)
    // Fixed symmetric budget (32): up to 4 shared encounter/boss tokens + up to 2 P0 next-relics + up to 2 P1 next-relics
    //                              + up to 12 P0 draw tokens + up to 12 P1 draw tokens = 32!
    if (want_priv) {
        for (int i = 0; i < PRIV_GLOBAL_F; ++i) {
            priv_globals[i] = 0.5f * (p_priv_g[0][i] + p_priv_g[1][i]);
        }
        // R4 L3 P1-1 FIX: Overwrite priv_globals[25..27] using exact 2P synced map_rng & coop_enter_shared_room '?' logic
        // (100% P0 <-> P1 invariant and exact match to actual next '?' room outcome!)
        {
            bool dowsing_completing = false;
            for (int k = 0; k < 2; ++k) {
                for (int di = 0; di < cr.p[k].deck_count; ++di) {
                    if (cr.p[k].deck[di].id == CardId::DOWSING && cr.p[k].deck[di].misc >= 3) {
                        dowsing_completing = true;
                        break;
                    }
                }
            }
            const bool golden_compass_active =
                ((cr.p[0].macro_relic_mask & MRF_GOLDEN_COMPASS) && cr.p[0].golden_compass_act == cr.p[0].act) ||
                ((cr.p[1].macro_relic_mask & MRF_GOLDEN_COMPASS) && cr.p[1].golden_compass_act == cr.p[1].act);
            uint8_t next_unk = MPT_UNKNOWN;
            if (!golden_compass_active &&
                !(cr.p[0].act == 3 && (run_has_card(cr.p[0], CardId::LANTERN_KEY) || run_has_card(cr.p[1], CardId::LANTERN_KEY)))) {
                const bool juzu = ((cr.p[0].macro_relic_mask | cr.p[1].macro_relic_mask) & MRF_JUZU_BRACELET) != 0;
                const bool allow_mon = !juzu && !dowsing_completing;
                const bool allow_shop = (cr.prev_room_type != MPT_SHOP);
                Rng map_rng_copy = cr.p[0].map_rng;
                const float u = map_rng_copy.next_float();
                const float p_mon = allow_mon ? cr.p[0].unk_monster_odds : 0.0f;
                const float p_shop = allow_shop ? cr.p[0].unk_shop_odds : 0.0f;
                const float p_treas = cr.p[0].unk_treasure_odds;
                if (u < p_mon) next_unk = MPT_MONSTER;
                else if (u < p_mon + p_treas) next_unk = MPT_TREASURE;
                else if (u < p_mon + p_treas + p_shop) next_unk = MPT_SHOP;
                else next_unk = MPT_UNKNOWN;
            }
            priv_globals[25] = (next_unk == MPT_MONSTER)  ? 1.0f : 0.0f;
            priv_globals[26] = (next_unk == MPT_TREASURE) ? 1.0f : 0.0f;
            priv_globals[27] = (next_unk == MPT_SHOP)     ? 1.0f : 0.0f;
        }
        int pt_out = 0;
        int shared_cnt = 0;
        for (int t = 0; t < PRIV_MAX_TOKENS && shared_cnt < 4 && pt_out < COOP_PRIV_MAX_TOKENS; ++t) {
            if (p_priv_t[0][t] == PTOK_PAD || p_priv_t[0][t] == PTOK_DRAW_NEXT || p_priv_t[0][t] == PTOK_NEXT_RELIC) continue;
            priv_tok_types[pt_out] = p_priv_t[0][t];
            priv_tok_eids[pt_out] = p_priv_e[0][t];
            std::memcpy(priv_tok_feats + pt_out * PRIV_TOK_F, p_priv_f[0] + t * PRIV_TOK_F, sizeof(float) * PRIV_TOK_F);
            pt_out++;
            shared_cnt++;
        }
        for (int k = 0; k < 2; ++k) {
            int rel_cnt = 0;
            for (int t = 0; t < PRIV_MAX_TOKENS && rel_cnt < 2 && pt_out < COOP_PRIV_MAX_TOKENS; ++t) {
                if (p_priv_t[k][t] != PTOK_NEXT_RELIC) continue;
                priv_tok_types[pt_out] = p_priv_t[k][t];
                priv_tok_eids[pt_out] = p_priv_e[k][t];
                std::memcpy(priv_tok_feats + pt_out * PRIV_TOK_F, p_priv_f[k] + t * PRIV_TOK_F, sizeof(float) * PRIV_TOK_F);
                pt_out++;
                rel_cnt++;
            }
        }
        for (int k = 0; k < 2; ++k) {
            int p_draw_cnt = 0;
            for (int t = 0; t < PRIV_MAX_TOKENS && p_draw_cnt < 12 && pt_out < COOP_PRIV_MAX_TOKENS; ++t) {
                if (p_priv_t[k][t] != PTOK_DRAW_NEXT) continue;
                priv_tok_types[pt_out] = p_priv_t[k][t];
                priv_tok_eids[pt_out] = p_priv_e[k][t];
                std::memcpy(priv_tok_feats + pt_out * PRIV_TOK_F, p_priv_f[k] + t * PRIV_TOK_F, sizeof(float) * PRIV_TOK_F);
                pt_out++;
                p_draw_cnt++;
            }
        }
    }
}

} // namespace sts2
