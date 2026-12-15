#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
#include <immintrin.h>
#endif
#include <vector>

#include "sts2/infer/net_infer.hpp"
#include "sts2/obs/coop_schema.hpp"

namespace sts2 {

// Max compacted 2P sequence length:
// 3 global + 2*5 pooled + 67 active + 2*(48 deck + 40 relic) = 256.
static constexpr int32_t MAX_COOP_INFER_SEQ_LEN = 256;

struct E2Ev4CoopConfig {
    int32_t version = 27;
    int32_t d_model = 768;
    int32_t n_heads = 12;
    int32_t n_layers = 15;
    int32_t d_ff = 2048;
    int32_t d_sem = 96;
    int32_t cand_decoder_layers = 2;

    int32_t global_f = OBS_GLOBAL_F;
    int32_t relic_bits = OBS_RELIC_BITS;
    int32_t player_ctx_f = COOP_PLAYER_CTX_F;
    int32_t shared_ctx_f = COOP_SHARED_CTX_F;
    int32_t global_tokens = COOP_GLOBAL_TOKENS;
    int32_t pooled_slots_per_player = OBS_POOLED_SLOTS;
    int32_t max_active = COOP_MAX_ACTIVE;
    int32_t token_f = OBS_TOKEN_F;
    int32_t max_deck_bag = OBS_MAX_DECK_BAG;
    int32_t max_relic_bag = OBS_MAX_RELIC_BAG;
    int32_t max_powers = OBS_MAX_POWERS;
    int32_t max_enemies = OBS_MAX_ENEMIES;
    int32_t power_vocab = OBS_POWER_VOCAB;
    int32_t max_cands = COOP_MAX_CANDS;
    int32_t cand_f = COOP_CAND_F;
    int32_t entity_vocab = OBS_ENTITY_VOCAB;
    int32_t token_type_vocab = OBS_TOKEN_TYPE_VOCAB;
    int32_t cand_sem_vocab = COOP_CAND_SEM_VOCAB;
    int32_t mile_bins = 41;
    int32_t combat_bins = 41;
    uint32_t flags = 0;

    float mile_min = -1.0f;
    float mile_max = 8.0f;
    float combat_min = -2.0f;
    float combat_max = 2.0f;

    bool use_power_attach() const noexcept     { return (flags & (1u << 0)) != 0; }
    bool use_qk_norm() const noexcept          { return (flags & (1u << 1)) != 0; }
    bool has_packed_i8_blocks() const noexcept { return (flags & (1u << 2)) != 0; }
    bool has_aux_hp_head() const noexcept      { return (flags & (1u << 3)) != 0; }
};

struct E2Ev4CoopNetScratch {
    int32_t max_batch = 0;
    int32_t cap_toks = 0;
    int32_t cap_cands = 0;
    int32_t cap_deck = 0;
    int32_t cap_q_rows = 0;
    int32_t cap_d = 0;
    int32_t cap_dff = 0;
    int32_t cap_dsem = 0;
    int32_t cap_bins = 0;

    AlignedFloatBuf g_in, g_mid, g_out;          // [2*B, G_IN], [2*B, 2*D], [2*B, 2*D]
    AlignedFloatBuf p2p_proj_out, s2p_proj_out;  // [2*B, D], [B, D]
    AlignedFloatBuf feat_in, feat_mid, feat_out; // [total_a_toks, token_f/D/D]
    AlignedFloatBuf seq, norm_buf, qkv, attn_out, ff_gu, ff_act;
    AlignedU8Buf    q_u8;
    AlignedFloatBuf q_scale, q_min;

    AlignedFloatBuf mq_kv, mq_y, mq_proj, mq_out;
    AlignedFloatBuf v_in, v_mid, v_out;

    AlignedFloatBuf deck_f_in, deck_f_out;
    std::vector<int32_t> deck_b, deck_p, deck_i, deck_pos;

    AlignedFloatBuf cand_g_in, cand_g_proj;
    AlignedFloatBuf cand_own_in, cand_own_proj; // [3*B, D]
    AlignedFloatBuf cand_s_in, cand_d_in, cand_t_in;
    AlignedFloatBuf cand_h, cand_norm, cand_qkv, cand_attn;
    AlignedFloatBuf cand_ca_q, cand_ca_kv, cand_ff_gu, cand_ff_act;
    std::vector<int32_t> leaf_cand_off, leaf_cand_cnt;
    std::vector<int32_t> cand_all_b, cand_all_c;
    std::vector<uint8_t> cand_owners_comp;

    AlignedFloatBuf pwr_tmp;     // [B * max_active * D]
    AlignedFloatBuf p_pwr_tmp;   // [2 * D]
    AlignedFloatBuf pool_accum;  // [5 * D]

    std::vector<int32_t> leaf_tok_off, leaf_tok_cnt;
    std::vector<int32_t> orig_to_comp; // [B * base_seq_len] (base_seq_len = 80)
    std::vector<uint8_t> seq_owners;   // [total_toks] in {0, 1, 2}
    std::vector<int32_t> active_e_b, active_e_t;

    void ensure(
        int32_t B,
        int32_t total_toks,
        int32_t total_cands,
        int32_t total_deck_toks,
        const E2Ev4CoopConfig& cfg)
    {
        const int32_t D = cfg.d_model;
        const int32_t DFF = cfg.d_ff;
        const int32_t DSEM = cfg.d_sem;
        const int32_t base_seq_len = cfg.global_tokens + 2 * cfg.pooled_slots_per_player + cfg.max_active;
        const int32_t g_in_dim = cfg.global_f + cfg.relic_bits;
        const int32_t max_bins = std::max(cfg.mile_bins, cfg.combat_bins);
        const bool dims_changed = (D != cap_d || DFF != cap_dff || DSEM != cap_dsem || max_bins != cap_bins);

        if (B > max_batch || dims_changed) {
            max_batch = std::max(max_batch, B);
            g_in.resize(static_cast<size_t>(max_batch) * 2 * g_in_dim);
            g_mid.resize(static_cast<size_t>(max_batch) * 2 * 2 * D);
            g_out.resize(static_cast<size_t>(max_batch) * 2 * 2 * D);
            p2p_proj_out.resize(static_cast<size_t>(max_batch) * 2 * D);
            s2p_proj_out.resize(static_cast<size_t>(max_batch) * D);

            mq_y.resize(static_cast<size_t>(max_batch) * 5 * D);
            mq_proj.resize(static_cast<size_t>(max_batch) * 5 * D);
            mq_out.resize(static_cast<size_t>(max_batch) * 5 * D);

            // v_in holds up to 2*B rows (for per-player aux_hp_head: P0 and P1)
            v_in.resize(static_cast<size_t>(max_batch) * 2 * 2 * D);
            v_mid.resize(static_cast<size_t>(max_batch) * 2 * D);
            v_out.resize(static_cast<size_t>(max_batch) * std::max<int32_t>(max_bins, 2));

            pwr_tmp.resize(static_cast<size_t>(max_batch) * cfg.max_active * D);
            p_pwr_tmp.resize(static_cast<size_t>(2) * D);
            pool_accum.resize(static_cast<size_t>(cfg.pooled_slots_per_player) * D);

            leaf_tok_off.resize(static_cast<size_t>(max_batch) + 1);
            leaf_tok_cnt.resize(static_cast<size_t>(max_batch));
            orig_to_comp.resize(static_cast<size_t>(max_batch) * base_seq_len);

            cand_g_in.resize(static_cast<size_t>(max_batch) * D);
            cand_g_proj.resize(static_cast<size_t>(max_batch) * D);
            cand_own_in.resize(static_cast<size_t>(max_batch) * 3 * D);
            cand_own_proj.resize(static_cast<size_t>(max_batch) * 3 * D);
            leaf_cand_off.resize(static_cast<size_t>(max_batch) + 1);
            leaf_cand_cnt.resize(static_cast<size_t>(max_batch));
        }

        const int32_t need_toks = std::max(total_toks, 1);
        if (need_toks > cap_toks || dims_changed) {
            cap_toks = std::max(cap_toks, need_toks);
            feat_in.resize(static_cast<size_t>(cap_toks) * cfg.token_f);
            feat_mid.resize(static_cast<size_t>(cap_toks) * D);
            feat_out.resize(static_cast<size_t>(cap_toks) * D);

            seq.resize(static_cast<size_t>(cap_toks) * D);
            norm_buf.resize(static_cast<size_t>(cap_toks) * D);
            qkv.resize(static_cast<size_t>(cap_toks) * 3 * D);
            attn_out.resize(static_cast<size_t>(cap_toks) * D);
            ff_gu.resize(static_cast<size_t>(cap_toks) * 2 * DFF);
            ff_act.resize(static_cast<size_t>(cap_toks) * DFF);
            mq_kv.resize(static_cast<size_t>(cap_toks) * 2 * D);
            cand_ca_kv.resize(static_cast<size_t>(cap_toks) * 2 * D);

            seq_owners.resize(static_cast<size_t>(cap_toks));
            active_e_b.resize(static_cast<size_t>(cap_toks));
            active_e_t.resize(static_cast<size_t>(cap_toks));
        }

        const int32_t need_deck = std::max(total_deck_toks, 1);
        if (need_deck > cap_deck || dims_changed) {
            cap_deck = std::max(cap_deck, need_deck);
            deck_f_in.resize(static_cast<size_t>(cap_deck) * 6);
            deck_f_out.resize(static_cast<size_t>(cap_deck) * D);
            deck_b.resize(static_cast<size_t>(cap_deck));
            deck_p.resize(static_cast<size_t>(cap_deck));
            deck_i.resize(static_cast<size_t>(cap_deck));
            deck_pos.resize(static_cast<size_t>(cap_deck));
        }

        const int32_t need_cands = std::max(total_cands, 1);
        if (need_cands > cap_cands || dims_changed) {
            cap_cands = std::max(cap_cands, need_cands);
            cand_s_in.resize(static_cast<size_t>(cap_cands) * D);
            cand_d_in.resize(static_cast<size_t>(cap_cands) * D);
            cand_t_in.resize(static_cast<size_t>(cap_cands) * (DSEM + cfg.cand_f));
            cand_h.resize(static_cast<size_t>(cap_cands) * D);
            cand_norm.resize(static_cast<size_t>(cap_cands) * D);
            cand_qkv.resize(static_cast<size_t>(cap_cands) * 3 * D);
            cand_attn.resize(static_cast<size_t>(cap_cands) * D);
            cand_ca_q.resize(static_cast<size_t>(cap_cands) * D);
            cand_ff_gu.resize(static_cast<size_t>(cap_cands) * 2 * DFF);
            cand_ff_act.resize(static_cast<size_t>(cap_cands) * DFF);
            cand_all_b.resize(static_cast<size_t>(cap_cands));
            cand_all_c.resize(static_cast<size_t>(cap_cands));
            cand_owners_comp.resize(static_cast<size_t>(cap_cands));
        }

        const int32_t need_q_rows = std::max(need_toks, need_cands);
        if (need_q_rows > cap_q_rows || dims_changed) {
            cap_q_rows = std::max(cap_q_rows, need_q_rows);
            const int32_t max_k = std::max(D, DFF);
            q_u8.resize(static_cast<size_t>(cap_q_rows) * max_k);
            q_scale.resize(static_cast<size_t>(cap_q_rows));
            q_min.resize(static_cast<size_t>(cap_q_rows));
        }

        cap_d = D;
        cap_dff = DFF;
        cap_dsem = DSEM;
        cap_bins = max_bins;
    }
};

// Native C++20 AVX2/AVX-VNNI/AVX-512-VNNI Inference Engine for STSN-2P (E2Ev4CoopTransformer, STSN v27).
// Zero Python / Zero GPU dependency, exact P0 <-> P1 permutation equivariance & relative owner bias!
struct E2Ev4CoopNet {
    E2Ev4CoopConfig cfg;
    int32_t head_dim = 64;
    bool use_int8 = false;
    bool loaded = false;

    // 1. Global stem + 2P projections
    PackedLinearF32 global_fc0;
    std::vector<float> global_norm1_w;
    PackedLinearF32 global_fc3;
    std::vector<float> global_norm_w;
    PackedLinearF32 player_2p_proj;
    PackedLinearF32 shared_2p_proj;

    // 2. Active Entity stem
    std::vector<float> entity_emb;
    std::vector<float> type_emb;
    PackedLinearF32 feat_fc0;
    std::vector<float> feat_norm1_w;
    PackedLinearF32 feat_fc3;
    std::vector<float> token_norm_w;

    // 3. Pooled Bag + Lossless Deck/Relic tokenizers
    std::vector<float> deck_upg_emb;
    std::vector<float> deck_ench_emb;
    std::vector<float> pool_slot_emb;
    std::vector<float> pool_count_w;
    std::vector<float> pool_count_b;
    std::vector<float> pool_norm_w;
    PackedLinearF32 deck_pile_proj;
    std::vector<float> deck_tok_emb;
    std::vector<float> deck_tok_norm_w;
    std::vector<float> relic_tok_emb;
    std::vector<float> relic_tok_norm_w;

    // 4. PowerAttachmentEncoder
    std::vector<float> power_id_emb;
    std::vector<float> power_amt_w;
    std::vector<float> power_amt_b;

    // 5. Backbone + relative owner bias [n_layers * n_heads * 3]
    std::vector<float> backbone_rel_bias;
    std::vector<E2Ev2Block> blocks;
    std::vector<float> final_norm_w;

    // 6. Multi-Query Cross-Attention Pooling
    std::vector<float> mq_queries;
    std::vector<float> mq_q_precomp;
    PackedLinearF32 mq_kv_proj;
    PackedLinearF32 mq_out_proj;
    std::vector<float> mq_norm_w;

    // 7. Joint Candidate Action Decoder + owner projection + relative owner biases
    std::vector<float> cand_sem_emb;
    PackedLinearF32 cand_in_g;
    PackedLinearF32 cand_in_s;
    PackedLinearF32 cand_in_d;
    PackedLinearF32 cand_in_owner;
    PackedLinearF32 cand_in_t;
    std::vector<float> cand_in_norm_w;
    std::vector<float> cand_sa_rel_bias;
    std::vector<float> cand_ca_rel_bias;
    std::vector<E2Ev4CandDecoderBlock> cand_blocks;
    std::vector<float> cand_out_norm_w;
    std::vector<float> cand_combat_out_w;
    float cand_combat_out_b = 0.0f;
    std::vector<float> cand_macro_out_w;
    float cand_macro_out_b = 0.0f;

    // 8. 3 Symmetric Value Heads + optional equivariant aux_hp_head
    E2Ev2ValueHead v_win_head;
    E2Ev2ValueHead v_mile_head;
    E2Ev2ValueHead v_combat_head;
    E2Ev2ValueHead aux_hp_head;
    std::vector<float> mile_support;
    std::vector<float> combat_support;

    static inline void fill_rel_bias_3x3(const float* b3, float rb[3][3]) noexcept {
        const float b0 = b3[0];
        const float b1 = b3[1];
        const float b2 = b3[2];
        rb[0][0] = b0; rb[0][1] = b1; rb[0][2] = b2;
        rb[1][0] = b1; rb[1][1] = b0; rb[1][2] = b2;
        rb[2][0] = b2; rb[2][1] = b2; rb[2][2] = b2;
    }

    inline void accum_power_attachment(
        const int16_t* ids, const int16_t* amts, int32_t P, float* dst) const noexcept
    {
        const int32_t D = cfg.d_model;
        const float* pw = power_amt_w.data();
        const float* pb = power_amt_b.data();
        for (int32_t pi = 0; pi < P; ++pi) {
            int32_t id = std::clamp<int32_t>(ids[pi], 0, cfg.power_vocab - 1);
            if (id == 0) continue;
            float af = static_cast<float>(amts[pi]);
            float f0 = (af > 0.0f) ? 1.0f : ((af < 0.0f) ? -1.0f : 0.0f);
            float f1 = std::log1p(std::fabs(af));
            float f2 = std::clamp(af * 0.1f, -5.0f, 5.0f);
            const float* pe = power_id_emb.data() + static_cast<size_t>(id) * D;
            for (int32_t j = 0; j < D; ++j) {
                const float* wg = pw + static_cast<size_t>(j) * 3;
                const float* ws = pw + static_cast<size_t>(D + j) * 3;
                float gate = wg[0] * f0 + wg[1] * f1 + wg[2] * f2 + pb[j];
                float shift = ws[0] * f0 + ws[1] * f1 + ws[2] * f2 + pb[D + j];
                dst[j] += pe[j] * (1.0f + std::tanh(gate)) + shift;
            }
        }
    }

    bool load_from_file(const char* path, bool quantize_blocks_int8 = true) {
        loaded = false;
        if (!path) return false;
        FILE* fp = fopen_utf8(path, "rb");
        if (!fp) return false;

        auto fail = [&]() -> bool {
            std::fclose(fp);
            loaded = false;
            return false;
        };

        char magic[4] = {};
        if (std::fread(magic, 1, 4, fp) != 4 || std::memcmp(magic, "STSN", 4) != 0) return fail();

        uint32_t hdr_u32[28] = {};
        float hdr_f32[4] = {};
        if (std::fread(hdr_u32, sizeof(uint32_t), 28, fp) != 28) return fail();
        if (std::fread(hdr_f32, sizeof(float), 4, fp) != 4) return fail();

        cfg.version                 = static_cast<int32_t>(hdr_u32[0]);
        cfg.d_model                 = static_cast<int32_t>(hdr_u32[1]);
        cfg.n_heads                 = static_cast<int32_t>(hdr_u32[2]);
        cfg.n_layers                = static_cast<int32_t>(hdr_u32[3]);
        cfg.d_ff                    = static_cast<int32_t>(hdr_u32[4]);
        cfg.d_sem                   = static_cast<int32_t>(hdr_u32[5]);
        cfg.cand_decoder_layers     = static_cast<int32_t>(hdr_u32[6]);
        cfg.global_f                = static_cast<int32_t>(hdr_u32[7]);
        cfg.relic_bits              = static_cast<int32_t>(hdr_u32[8]);
        cfg.player_ctx_f            = static_cast<int32_t>(hdr_u32[9]);
        cfg.shared_ctx_f            = static_cast<int32_t>(hdr_u32[10]);
        cfg.global_tokens           = static_cast<int32_t>(hdr_u32[11]);
        cfg.pooled_slots_per_player = static_cast<int32_t>(hdr_u32[12]);
        cfg.max_active              = static_cast<int32_t>(hdr_u32[13]);
        cfg.token_f                 = static_cast<int32_t>(hdr_u32[14]);
        cfg.max_deck_bag            = static_cast<int32_t>(hdr_u32[15]);
        cfg.max_relic_bag           = static_cast<int32_t>(hdr_u32[16]);
        cfg.max_powers              = static_cast<int32_t>(hdr_u32[17]);
        cfg.max_enemies             = static_cast<int32_t>(hdr_u32[18]);
        cfg.power_vocab             = static_cast<int32_t>(hdr_u32[19]);
        cfg.max_cands               = static_cast<int32_t>(hdr_u32[20]);
        cfg.cand_f                  = static_cast<int32_t>(hdr_u32[21]);
        cfg.entity_vocab            = static_cast<int32_t>(hdr_u32[22]);
        cfg.token_type_vocab        = static_cast<int32_t>(hdr_u32[23]);
        cfg.cand_sem_vocab          = static_cast<int32_t>(hdr_u32[24]);
        cfg.mile_bins               = static_cast<int32_t>(hdr_u32[25]);
        cfg.combat_bins             = static_cast<int32_t>(hdr_u32[26]);
        cfg.flags                   = hdr_u32[27];
        cfg.mile_min                = hdr_f32[0];
        cfg.mile_max                = hdr_f32[1];
        cfg.combat_min              = hdr_f32[2];
        cfg.combat_max              = hdr_f32[3];

        if (cfg.version != 27) return fail();
        const int32_t full_seq_len = cfg.global_tokens + 2 * cfg.pooled_slots_per_player +
            cfg.max_active + 2 * (cfg.max_deck_bag + cfg.max_relic_bag);
        if (cfg.d_model <= 0 || (cfg.d_model % 2) != 0 ||
            cfg.n_heads <= 0 || (cfg.d_model % cfg.n_heads) != 0 || cfg.n_layers <= 0 ||
            cfg.cand_decoder_layers <= 0 || cfg.cand_decoder_layers > 16 ||
            cfg.global_f != OBS_GLOBAL_F || cfg.relic_bits != OBS_RELIC_BITS ||
            cfg.player_ctx_f != COOP_PLAYER_CTX_F || cfg.shared_ctx_f != COOP_SHARED_CTX_F ||
            cfg.global_tokens != COOP_GLOBAL_TOKENS ||
            cfg.pooled_slots_per_player != OBS_POOLED_SLOTS ||
            cfg.max_active != COOP_MAX_ACTIVE || cfg.token_f != OBS_TOKEN_F ||
            cfg.max_deck_bag != OBS_MAX_DECK_BAG || cfg.max_relic_bag != OBS_MAX_RELIC_BAG ||
            cfg.max_powers != OBS_MAX_POWERS || cfg.max_enemies != OBS_MAX_ENEMIES ||
            cfg.max_cands != COOP_MAX_CANDS || cfg.cand_f != COOP_CAND_F ||
            full_seq_len > MAX_COOP_INFER_SEQ_LEN ||
            cfg.mile_bins <= 0 || cfg.combat_bins <= 0) {
            return fail();
        }
        head_dim = cfg.d_model / cfg.n_heads;

        const bool can_i8 = ((cfg.d_model % 32) == 0) && ((cfg.d_ff % 32) == 0);
        if (cfg.has_packed_i8_blocks() && !can_i8) return fail();
        use_int8 = (cfg.has_packed_i8_blocks() || quantize_blocks_int8) && can_i8;
        const bool file_i8 = cfg.has_packed_i8_blocks();

        const int32_t D = cfg.d_model;
        const int32_t DFF = cfg.d_ff;
        const int32_t DSEM = cfg.d_sem;
        const int32_t HD = head_dim;
        const int32_t G_IN = cfg.global_f + cfg.relic_bits;

        std::vector<float> w, b, tmp_sc;
        std::vector<int8_t> tmp_q;

        auto load_f32 = [&](PackedLinearF32& lin, int32_t k_in, int32_t n_out, bool has_bias) -> bool {
            if (!E2Ev3Net::read_tensor_exact(fp, w, static_cast<size_t>(n_out) * k_in)) return false;
            if (has_bias) {
                if (!E2Ev3Net::read_tensor_exact(fp, b, static_cast<size_t>(n_out))) return false;
                lin.build(w.data(), b.data(), k_in, n_out);
            } else {
                lin.build(w.data(), nullptr, k_in, n_out);
            }
            return true;
        };

        auto load_block_lin = [&](PackedLinearF32& lin_f32, PackedLinearI8& lin_i8, int32_t k_in, int32_t n_out) -> bool {
            if (file_i8) {
                return E2Ev3Net::read_linear_i8_exact(fp, lin_i8, k_in, n_out, tmp_sc, tmp_q);
            }
            if (!E2Ev3Net::read_tensor_exact(fp, w, static_cast<size_t>(n_out) * k_in)) return false;
            if (use_int8) lin_i8.build(w.data(), nullptr, k_in, n_out);
            else lin_f32.build(w.data(), nullptr, k_in, n_out);
            return true;
        };

        // 1. Global stem + 2P projections
        if (!load_f32(global_fc0, G_IN, 2 * D, true)) return fail();
        if (!E2Ev3Net::read_tensor_exact(fp, global_norm1_w, static_cast<size_t>(2 * D))) return fail();
        if (!load_f32(global_fc3, 2 * D, 2 * D, true)) return fail();
        if (!E2Ev3Net::read_tensor_exact(fp, global_norm_w, static_cast<size_t>(D))) return fail();
        if (!load_f32(player_2p_proj, cfg.player_ctx_f, D, true)) return fail();
        if (!load_f32(shared_2p_proj, cfg.shared_ctx_f, D, true)) return fail();

        // 2. Active Entity stem
        if (!E2Ev3Net::read_tensor_exact(fp, entity_emb, static_cast<size_t>(cfg.entity_vocab) * D)) return fail();
        if (!E2Ev3Net::read_tensor_exact(fp, type_emb, static_cast<size_t>(cfg.token_type_vocab) * D)) return fail();
        if (!load_f32(feat_fc0, cfg.token_f, D, true)) return fail();
        if (!E2Ev3Net::read_tensor_exact(fp, feat_norm1_w, static_cast<size_t>(D))) return fail();
        if (!load_f32(feat_fc3, D, D, true)) return fail();
        if (!E2Ev3Net::read_tensor_exact(fp, token_norm_w, static_cast<size_t>(D))) return fail();

        // 3. Pooled Bag + Lossless Deck & Relic Tokenizers
        if (!E2Ev3Net::read_tensor_exact(fp, deck_upg_emb, static_cast<size_t>(2) * D)) return fail();
        if (!E2Ev3Net::read_tensor_exact(fp, deck_ench_emb, static_cast<size_t>(24) * D)) return fail();
        if (!E2Ev3Net::read_tensor_exact(fp, pool_slot_emb, static_cast<size_t>(cfg.pooled_slots_per_player) * D)) return fail();
        if (!E2Ev3Net::read_tensor_exact(fp, pool_count_w, static_cast<size_t>(D))) return fail();
        if (!E2Ev3Net::read_tensor_exact(fp, pool_count_b, static_cast<size_t>(D))) return fail();
        if (!E2Ev3Net::read_tensor_exact(fp, pool_norm_w, static_cast<size_t>(D))) return fail();
        if (!load_f32(deck_pile_proj, 6, D, false)) return fail();
        if (!E2Ev3Net::read_tensor_exact(fp, deck_tok_emb, static_cast<size_t>(D))) return fail();
        if (!E2Ev3Net::read_tensor_exact(fp, deck_tok_norm_w, static_cast<size_t>(D))) return fail();
        if (!E2Ev3Net::read_tensor_exact(fp, relic_tok_emb, static_cast<size_t>(D))) return fail();
        if (!E2Ev3Net::read_tensor_exact(fp, relic_tok_norm_w, static_cast<size_t>(D))) return fail();

        // 4. PowerAttachmentEncoder
        if (cfg.use_power_attach()) {
            if (!E2Ev3Net::read_tensor_exact(fp, power_id_emb, static_cast<size_t>(cfg.power_vocab) * D)) return fail();
            if (!E2Ev3Net::read_tensor_exact(fp, power_amt_w, static_cast<size_t>(2 * D) * 3)) return fail();
            if (!E2Ev3Net::read_tensor_exact(fp, power_amt_b, static_cast<size_t>(2 * D))) return fail();
        } else {
            power_id_emb.clear();
            power_amt_w.clear();
            power_amt_b.clear();
        }

        // 5. Backbone relative owner bias + 15L Transformer blocks + final norm
        if (!E2Ev3Net::read_tensor_exact(fp, backbone_rel_bias, static_cast<size_t>(cfg.n_layers) * cfg.n_heads * 3)) return fail();
        blocks.clear();
        blocks.resize(static_cast<size_t>(cfg.n_layers));
        for (int32_t l = 0; l < cfg.n_layers; ++l) {
            auto& blk = blocks[static_cast<size_t>(l)];
            if (!E2Ev3Net::read_tensor_exact(fp, blk.norm1_w, static_cast<size_t>(D))) return fail();
            if (!load_block_lin(blk.qkv_f32, blk.qkv_i8, D, 3 * D)) return fail();
            if (cfg.use_qk_norm()) {
                if (!E2Ev3Net::read_tensor_exact(fp, blk.q_norm_w, static_cast<size_t>(HD))) return fail();
                if (!E2Ev3Net::read_tensor_exact(fp, blk.k_norm_w, static_cast<size_t>(HD))) return fail();
            }
            if (!load_block_lin(blk.proj_f32, blk.proj_i8, D, D)) return fail();
            if (!E2Ev3Net::read_tensor_exact(fp, blk.norm2_w, static_cast<size_t>(D))) return fail();
            if (!load_block_lin(blk.gate_up_f32, blk.gate_up_i8, D, 2 * DFF)) return fail();
            if (!load_block_lin(blk.down_f32, blk.down_i8, DFF, D)) return fail();
        }
        if (!E2Ev3Net::read_tensor_exact(fp, final_norm_w, static_cast<size_t>(D))) return fail();

        // 6. Multi-Query Cross-Attention Pooling (precompute q_proj(queries) once)
        if (!E2Ev3Net::read_tensor_exact(fp, mq_queries, static_cast<size_t>(5) * D)) return fail();
        PackedLinearF32 mq_q_proj;
        if (!load_f32(mq_q_proj, D, D, false)) return fail();
        mq_q_precomp.resize(static_cast<size_t>(5) * D);
        run_linear_f32_mt<false, false>(mq_queries.data(), 5, mq_q_proj, mq_q_precomp.data(), D, false);
        if (!load_f32(mq_kv_proj, D, 2 * D, false)) return fail();
        if (!load_f32(mq_out_proj, D, D, false)) return fail();
        if (!E2Ev3Net::read_tensor_exact(fp, mq_norm_w, static_cast<size_t>(D))) return fail();

        // 7. Joint Candidate Action Decoder + owner projection + rel biases
        if (!E2Ev3Net::read_tensor_exact(fp, cand_sem_emb, static_cast<size_t>(cfg.cand_sem_vocab) * DSEM)) return fail();
        if (!load_f32(cand_in_g, D, D, false)) return fail();
        if (!load_f32(cand_in_s, D, D, false)) return fail();
        if (!load_f32(cand_in_d, D, D, false)) return fail();
        if (!load_f32(cand_in_owner, D, D, false)) return fail();
        if (!load_f32(cand_in_t, DSEM + cfg.cand_f, D, true)) return fail();
        if (!E2Ev3Net::read_tensor_exact(fp, cand_in_norm_w, static_cast<size_t>(D))) return fail();
        if (!E2Ev3Net::read_tensor_exact(fp, cand_sa_rel_bias, static_cast<size_t>(cfg.cand_decoder_layers) * cfg.n_heads * 3)) return fail();
        if (!E2Ev3Net::read_tensor_exact(fp, cand_ca_rel_bias, static_cast<size_t>(cfg.cand_decoder_layers) * cfg.n_heads * 3)) return fail();

        cand_blocks.clear();
        cand_blocks.resize(static_cast<size_t>(cfg.cand_decoder_layers));
        for (int32_t l = 0; l < cfg.cand_decoder_layers; ++l) {
            auto& cb = cand_blocks[static_cast<size_t>(l)];
            if (!E2Ev3Net::read_tensor_exact(fp, cb.sa_norm_w, static_cast<size_t>(D))) return fail();
            if (!load_block_lin(cb.sa_qkv_f32, cb.sa_qkv_i8, D, 3 * D)) return fail();
            if (cfg.use_qk_norm()) {
                if (!E2Ev3Net::read_tensor_exact(fp, cb.sa_q_norm_w, static_cast<size_t>(HD))) return fail();
                if (!E2Ev3Net::read_tensor_exact(fp, cb.sa_k_norm_w, static_cast<size_t>(HD))) return fail();
            }
            if (!load_block_lin(cb.sa_proj_f32, cb.sa_proj_i8, D, D)) return fail();
            if (!E2Ev3Net::read_tensor_exact(fp, cb.ca_q_norm_in_w, static_cast<size_t>(D))) return fail();
            if (!load_block_lin(cb.ca_q_proj_f32, cb.ca_q_proj_i8, D, D)) return fail();
            if (!load_block_lin(cb.ca_kv_proj_f32, cb.ca_kv_proj_i8, D, 2 * D)) return fail();
            if (cfg.use_qk_norm()) {
                if (!E2Ev3Net::read_tensor_exact(fp, cb.ca_q_norm_w, static_cast<size_t>(HD))) return fail();
                if (!E2Ev3Net::read_tensor_exact(fp, cb.ca_k_norm_w, static_cast<size_t>(HD))) return fail();
            }
            if (!load_block_lin(cb.ca_proj_f32, cb.ca_proj_i8, D, D)) return fail();
            if (!E2Ev3Net::read_tensor_exact(fp, cb.ffn_norm_w, static_cast<size_t>(D))) return fail();
            if (!load_block_lin(cb.gate_up_f32, cb.gate_up_i8, D, 2 * DFF)) return fail();
            if (!load_block_lin(cb.down_f32, cb.down_i8, DFF, D)) return fail();
        }
        if (!E2Ev3Net::read_tensor_exact(fp, cand_out_norm_w, static_cast<size_t>(D))) return fail();
        if (!E2Ev3Net::read_tensor_exact(fp, cand_combat_out_w, static_cast<size_t>(D))) return fail();
        if (!E2Ev3Net::read_tensor_exact(fp, b, 1)) return fail();
        cand_combat_out_b = b[0];
        if (!E2Ev3Net::read_tensor_exact(fp, cand_macro_out_w, static_cast<size_t>(D))) return fail();
        if (!E2Ev3Net::read_tensor_exact(fp, b, 1)) return fail();
        cand_macro_out_b = b[0];

        // 8. 3 Decoupled Symmetric Value Heads (sliced fc0 [d, 2*d])
        auto load_vhead = [&](E2Ev2ValueHead& vh, int32_t d_hid, int32_t out_dim) -> bool {
            if (!load_f32(vh.fc0, 2 * D, d_hid, true)) return false;
            if (!E2Ev3Net::read_tensor_exact(fp, vh.norm1_w, static_cast<size_t>(d_hid))) return false;
            if (!load_f32(vh.fc3, d_hid, out_dim, true)) return false;
            return true;
        };
        if (!load_vhead(v_win_head, D, 1)) return fail();
        if (!load_vhead(v_mile_head, D, cfg.mile_bins)) return fail();
        if (!load_vhead(v_combat_head, D, cfg.combat_bins)) return fail();
        if (cfg.has_aux_hp_head()) {
            if (!load_vhead(aux_hp_head, D / 2, 1)) return fail();
        }

        std::fclose(fp);

        mile_support.resize(static_cast<size_t>(cfg.mile_bins));
        for (int32_t i = 0; i < cfg.mile_bins; ++i) {
            float t = (cfg.mile_bins > 1) ? static_cast<float>(i) / static_cast<float>(cfg.mile_bins - 1) : 0.0f;
            mile_support[static_cast<size_t>(i)] = cfg.mile_min + t * (cfg.mile_max - cfg.mile_min);
        }
        combat_support.resize(static_cast<size_t>(cfg.combat_bins));
        for (int32_t i = 0; i < cfg.combat_bins; ++i) {
            float t = (cfg.combat_bins > 1) ? static_cast<float>(i) / static_cast<float>(cfg.combat_bins - 1) : 0.0f;
            combat_support[static_cast<size_t>(i)] = cfg.combat_min + t * (cfg.combat_max - cfg.combat_min);
        }

        loaded = true;
        return true;
    }

    void forward_batch(
        int32_t B,
        const float* globals_2p,        // [B, 2, 160]
        const float* relic_bits_2p,     // [B, 2, 208]
        const float* player_2p_ctx,     // [B, 2, 8]
        const float* shared_2p_ctx,     // [B, 8]
        const int32_t* act_types,       // [B, 67]
        const int32_t* act_eids,        // [B, 67]
        const float* act_feats,         // [B, 67, 24]
        const uint8_t* act_owners,      // [B, 67]
        const int32_t* deck_eids_2p,    // [B, 2, 48]
        const uint8_t* deck_counts_2p,  // [B, 2, 48, 3]
        const uint8_t* deck_meta_2p,    // [B, 2, 48, 2]
        const int32_t* relic_eids_2p,   // [B, 2, 40]
        const int16_t* p_pwr_ids_2p,    // [B, 2, 20]
        const int16_t* p_pwr_amts_2p,   // [B, 2, 20]
        const uint8_t* e_pwr_tok,       // [B, 6]
        const int16_t* e_pwr_ids,       // [B, 6, 20]
        const int16_t* e_pwr_amts,      // [B, 6, 20]
        const uint8_t* cand_mask,       // [B, 128]
        const int16_t* cand_src_tok,    // [B, 128]
        const int16_t* cand_dst_tok,    // [B, 128]
        const int16_t* cand_sem_type,   // [B, 128]
        const float* cand_feats,        // [B, 128, 32]
        const uint8_t* cand_owners,     // [B, 128]
        const uint8_t* is_macro,        // [B]
        float* out_logits,              // [B, 128]
        float* out_v_win,               // [B] (sigmoid prob)
        float* out_v_mile,              // [B] (optional)
        float* out_v_combat,            // [B] (optional)
        E2Ev4CoopNetScratch& sc,
        bool use_mt = true,
        float* out_aux_hp0 = nullptr,   // [B] (optional sigmoid)
        float* out_aux_hp1 = nullptr) const
    {
        if (!loaded || B <= 0) return;

        const int32_t D = cfg.d_model;
        const int32_t H = cfg.n_heads;
        const int32_t HD = head_dim;
        const int32_t DFF = cfg.d_ff;
        const int32_t DSEM = cfg.d_sem;
        const int32_t G_TOK = cfg.global_tokens;            // 3
        const int32_t P_PER = cfg.pooled_slots_per_player;  // 5
        const int32_t A_MAX = cfg.max_active;               // 67
        const int32_t BASE_SEQ = G_TOK + 2 * P_PER + A_MAX; // 80
        const int32_t N_D = cfg.max_deck_bag;               // 48
        const int32_t N_R = cfg.max_relic_bag;              // 40
        const int32_t M_CAND = cfg.max_cands;               // 128
        const int32_t G_IN = cfg.global_f + cfg.relic_bits; // 368
        const float attn_scale = 1.0f / std::sqrt(static_cast<float>(HD));
        const bool use_pwr = cfg.use_power_attach();
        const bool use_qkn = cfg.use_qk_norm();

        // 1. Count compacted active tokens & legal candidates
        int32_t total_toks = 0;
        int32_t total_a_toks = 0;
        int32_t total_deck_toks = 0;
        int32_t total_cands = 0;
        for (int32_t b = 0; b < B; ++b) {
            total_toks += G_TOK; // 0=P0, 1=P1, 2=Shared
            const bool macro = (is_macro[b] != 0);
            for (int32_t p = 0; p < 2; ++p) {
                float w_sum[5] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
                const uint8_t* dc = deck_counts_2p + (static_cast<size_t>(b) * 2 + p) * N_D * 3;
                for (int32_t i = 0; i < N_D; ++i) {
                    float c0 = static_cast<float>(dc[i * 3 + 0]);
                    float c1 = static_cast<float>(dc[i * 3 + 1]);
                    float c2 = static_cast<float>(dc[i * 3 + 2]);
                    float wf = c0 + c1 + c2;
                    if (!macro) {
                        w_sum[0] += c0;
                        w_sum[1] += c1;
                        w_sum[2] += c2;
                    }
                    w_sum[3] += wf;
                    if (wf > 0.5f) {
                        total_toks++;
                        total_deck_toks++;
                    }
                }
                const int32_t* re = relic_eids_2p + (static_cast<size_t>(b) * 2 + p) * N_R;
                for (int32_t i = 0; i < N_R; ++i) {
                    if (re[i] != 0) {
                        w_sum[4] += 1.0f;
                        total_toks++;
                    }
                }
                for (int32_t s = 0; s < P_PER; ++s) {
                    if (w_sum[s] > 0.5f) total_toks++;
                }
            }
            const int32_t* at_b = act_types + static_cast<size_t>(b) * A_MAX;
            for (int32_t t = 0; t < A_MAX; ++t) {
                if (at_b[t] != 0) {
                    total_toks++;
                    total_a_toks++;
                }
            }
            const uint8_t* cm = cand_mask + static_cast<size_t>(b) * M_CAND;
            for (int32_t c = 0; c < M_CAND; ++c) {
                if (cm[c] != 0) total_cands++;
            }
        }
        sc.ensure(B, total_toks, total_cands, total_deck_toks, cfg);

        // 2. Build Global + 2P Context Stems
        for (int32_t b = 0; b < B; ++b) {
            for (int32_t p = 0; p < 2; ++p) {
                float* dst = sc.g_in.data() + (static_cast<size_t>(b) * 2 + p) * G_IN;
                std::memcpy(dst, globals_2p + (static_cast<size_t>(b) * 2 + p) * cfg.global_f, sizeof(float) * cfg.global_f);
                std::memcpy(dst + cfg.global_f, relic_bits_2p + (static_cast<size_t>(b) * 2 + p) * cfg.relic_bits, sizeof(float) * cfg.relic_bits);
            }
        }
        run_linear_f32_mt<false, false>(sc.g_in.data(), 2 * B, global_fc0, sc.g_mid.data(), 2 * D, use_mt);
        rmsnorm_batch(sc.g_mid.data(), 2 * B, 2 * D, global_norm1_w.data(), sc.g_mid.data());
        silu_inplace(sc.g_mid.data(), 2 * B * 2 * D);
        run_linear_f32_mt<false, false>(sc.g_mid.data(), 2 * B, global_fc3, sc.g_out.data(), 2 * D, use_mt);
        run_linear_f32_mt<false, false>(player_2p_ctx, 2 * B, player_2p_proj, sc.p2p_proj_out.data(), D, false);
        run_linear_f32_mt<false, false>(shared_2p_ctx, B, shared_2p_proj, sc.s2p_proj_out.data(), D, false);

        // 3. Compact token layout + owner map + collect active features & deck pile features
        int32_t cur_tok = 0;
        int32_t a_cur = 0;
        int32_t deck_cur = 0;
        for (int32_t b = 0; b < B; ++b) {
            sc.leaf_tok_off[b] = cur_tok;
            int32_t* o2c = sc.orig_to_comp.data() + static_cast<size_t>(b) * BASE_SEQ;
            std::memset(o2c, 0, sizeof(int32_t) * BASE_SEQ);

            int32_t local = 0;
            // [0]=P0, [1]=P1, [2]=Shared
            o2c[0] = 0; sc.seq_owners[static_cast<size_t>(cur_tok + 0)] = 0;
            o2c[1] = 1; sc.seq_owners[static_cast<size_t>(cur_tok + 1)] = 1;
            o2c[2] = 2; sc.seq_owners[static_cast<size_t>(cur_tok + 2)] = 2;
            local = 3;

            const bool macro = (is_macro[b] != 0);
            // Pooled slots [3..7]=P0, [8..12]=P1
            for (int32_t p = 0; p < 2; ++p) {
                float w_sum[5] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
                const uint8_t* dc = deck_counts_2p + (static_cast<size_t>(b) * 2 + p) * N_D * 3;
                for (int32_t i = 0; i < N_D; ++i) {
                    float c0 = static_cast<float>(dc[i * 3 + 0]);
                    float c1 = static_cast<float>(dc[i * 3 + 1]);
                    float c2 = static_cast<float>(dc[i * 3 + 2]);
                    if (!macro) { w_sum[0] += c0; w_sum[1] += c1; w_sum[2] += c2; }
                    w_sum[3] += c0 + c1 + c2;
                }
                const int32_t* re = relic_eids_2p + (static_cast<size_t>(b) * 2 + p) * N_R;
                for (int32_t i = 0; i < N_R; ++i) if (re[i] != 0) w_sum[4] += 1.0f;
                for (int32_t s = 0; s < P_PER; ++s) {
                    if (w_sum[s] > 0.5f) {
                        o2c[G_TOK + p * P_PER + s] = local;
                        sc.seq_owners[static_cast<size_t>(cur_tok + local)] = static_cast<uint8_t>(p);
                        local++;
                    }
                }
            }

            // Active tokens [13..79]
            const int32_t* at_b = act_types + static_cast<size_t>(b) * A_MAX;
            const uint8_t* ao_b = act_owners + static_cast<size_t>(b) * A_MAX;
            const float* af_b = act_feats + static_cast<size_t>(b) * A_MAX * cfg.token_f;
            for (int32_t t = 0; t < A_MAX; ++t) {
                if (at_b[t] != 0) {
                    o2c[G_TOK + 2 * P_PER + t] = local;
                    sc.seq_owners[static_cast<size_t>(cur_tok + local)] = std::min<uint8_t>(ao_b[t], 2);
                    sc.active_e_b[static_cast<size_t>(a_cur)] = b;
                    sc.active_e_t[static_cast<size_t>(a_cur)] = t;
                    std::memcpy(sc.feat_in.data() + static_cast<size_t>(a_cur) * cfg.token_f,
                                af_b + static_cast<size_t>(t) * cfg.token_f,
                                sizeof(float) * cfg.token_f);
                    a_cur++;
                    local++;
                }
            }

            // Lossless Deck + Relic tokens for P0 then P1
            for (int32_t p = 0; p < 2; ++p) {
                const uint8_t* dc = deck_counts_2p + (static_cast<size_t>(b) * 2 + p) * N_D * 3;
                const float in_cbt_f = macro ? 0.0f : 1.0f;
                for (int32_t i = 0; i < N_D; ++i) {
                    float c0 = static_cast<float>(dc[i * 3 + 0]);
                    float c1 = static_cast<float>(dc[i * 3 + 1]);
                    float c2 = static_cast<float>(dc[i * 3 + 2]);
                    float wf = c0 + c1 + c2;
                    if (wf > 0.5f) {
                        float wd = c0 * in_cbt_f;
                        float wi = c1 * in_cbt_f;
                        float we = c2 * in_cbt_f;
                        float* df = sc.deck_f_in.data() + static_cast<size_t>(deck_cur) * 6;
                        df[0] = std::log1p(wd);
                        df[1] = std::log1p(wi);
                        df[2] = std::log1p(we);
                        df[3] = std::log1p(wf);
                        df[4] = wd / (wf + 1e-4f);
                        df[5] = in_cbt_f;
                        sc.deck_b[static_cast<size_t>(deck_cur)] = b;
                        sc.deck_p[static_cast<size_t>(deck_cur)] = p;
                        sc.deck_i[static_cast<size_t>(deck_cur)] = i;
                        sc.deck_pos[static_cast<size_t>(deck_cur)] = cur_tok + local;
                        sc.seq_owners[static_cast<size_t>(cur_tok + local)] = static_cast<uint8_t>(p);
                        deck_cur++;
                        local++;
                    }
                }
                const int32_t* re = relic_eids_2p + (static_cast<size_t>(b) * 2 + p) * N_R;
                for (int32_t i = 0; i < N_R; ++i) {
                    if (re[i] != 0) {
                        sc.seq_owners[static_cast<size_t>(cur_tok + local)] = static_cast<uint8_t>(p);
                        local++;
                    }
                }
            }

            sc.leaf_tok_cnt[b] = local;
            cur_tok += local;
        }
        sc.leaf_tok_off[B] = cur_tok;

        // 4. Batched Active Feature Encoder + Deck Pile Projection
        if (total_a_toks > 0) {
            run_linear_f32_mt<false, false>(sc.feat_in.data(), total_a_toks, feat_fc0, sc.feat_mid.data(), D, use_mt);
            rmsnorm_batch_mt(sc.feat_mid.data(), total_a_toks, D, feat_norm1_w.data(), sc.feat_mid.data(), use_mt);
            silu_inplace(sc.feat_mid.data(), total_a_toks * D);
            run_linear_f32_mt<false, false>(sc.feat_mid.data(), total_a_toks, feat_fc3, sc.feat_out.data(), D, use_mt);
        }
        if (total_deck_toks > 0) {
            run_linear_f32_mt<false, false>(sc.deck_f_in.data(), total_deck_toks, deck_pile_proj, sc.deck_f_out.data(), D, use_mt);
        }

        // 5. Assemble Global + Pooled + Active + Lossless Deck/Relic Tokens
        if (use_pwr) {
            std::memset(sc.pwr_tmp.data(), 0, sizeof(float) * static_cast<size_t>(B) * A_MAX * D);
        }
        for (int32_t b = 0; b < B; ++b) {
            const int32_t off = sc.leaf_tok_off[b];
            const int32_t* o2c = sc.orig_to_comp.data() + static_cast<size_t>(b) * BASE_SEQ;
            const bool macro = (is_macro[b] != 0);

            // 5a. Global tokens [0=P0, 1=P1, 2=Shared]
            const float* gp0 = sc.g_out.data() + static_cast<size_t>(b * 2 + 0) * (2 * D);
            const float* gp1 = sc.g_out.data() + static_cast<size_t>(b * 2 + 1) * (2 * D);
            const float* p2p0 = sc.p2p_proj_out.data() + static_cast<size_t>(b * 2 + 0) * D;
            const float* p2p1 = sc.p2p_proj_out.data() + static_cast<size_t>(b * 2 + 1) * D;
            const float* s2p  = sc.s2p_proj_out.data() + static_cast<size_t>(b) * D;

            float* t0 = sc.seq.data() + static_cast<size_t>(off + 0) * D;
            float* t1 = sc.seq.data() + static_cast<size_t>(off + 1) * D;
            float* t2 = sc.seq.data() + static_cast<size_t>(off + 2) * D;
            for (int32_t j = 0; j < D; ++j) {
                t0[j] = gp0[j] + p2p0[j];
                t1[j] = gp1[j] + p2p1[j];
                t2[j] = 0.5f * (gp0[D + j] + gp1[D + j]) + s2p[j];
            }
            if (use_pwr) {
                accum_power_attachment(
                    p_pwr_ids_2p + static_cast<size_t>(b * 2 + 0) * cfg.max_powers,
                    p_pwr_amts_2p + static_cast<size_t>(b * 2 + 0) * cfg.max_powers,
                    cfg.max_powers, t0);
                accum_power_attachment(
                    p_pwr_ids_2p + static_cast<size_t>(b * 2 + 1) * cfg.max_powers,
                    p_pwr_amts_2p + static_cast<size_t>(b * 2 + 1) * cfg.max_powers,
                    cfg.max_powers, t1);

                const uint8_t* etok = e_pwr_tok + static_cast<size_t>(b) * cfg.max_enemies;
                for (int32_t ei = 0; ei < cfg.max_enemies; ++ei) {
                    if (etok[ei] < static_cast<uint8_t>(A_MAX)) {
                        float* ep_dst = sc.pwr_tmp.data() + (static_cast<size_t>(b) * A_MAX + etok[ei]) * D;
                        accum_power_attachment(
                            e_pwr_ids + (static_cast<size_t>(b) * cfg.max_enemies + ei) * cfg.max_powers,
                            e_pwr_amts + (static_cast<size_t>(b) * cfg.max_enemies + ei) * cfg.max_powers,
                            cfg.max_powers, ep_dst);
                    }
                }
            }
            rmsnorm_batch(t0, 3, D, global_norm_w.data(), t0);

            // 5b. Per-player 5 Pooled Bag Slots + Individual Relic Tokens
            // Compute start position of P0/P1 lossless deck+relic block directly
            int32_t n_p0_deck = 0, n_p0_rel = 0, n_p1_deck = 0, n_p1_rel = 0;
            for (int32_t p = 0; p < 2; ++p) {
                float* pa = sc.pool_accum.data();
                std::memset(pa, 0, sizeof(float) * static_cast<size_t>(P_PER) * D);
                float w_sum[5] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f};

                const int32_t* de = deck_eids_2p + (static_cast<size_t>(b) * 2 + p) * N_D;
                const uint8_t* dc = deck_counts_2p + (static_cast<size_t>(b) * 2 + p) * N_D * 3;
                const uint8_t* dm = deck_meta_2p + (static_cast<size_t>(b) * 2 + p) * N_D * 2;
                int32_t nd_p = 0;
                for (int32_t i = 0; i < N_D; ++i) {
                    float c0 = static_cast<float>(dc[i * 3 + 0]);
                    float c1 = static_cast<float>(dc[i * 3 + 1]);
                    float c2 = static_cast<float>(dc[i * 3 + 2]);
                    float wf = c0 + c1 + c2;
                    if (wf == 0.0f) continue;
                    if (wf > 0.5f) nd_p++;

                    int32_t eid = std::clamp<int32_t>(de[i], 0, cfg.entity_vocab - 1);
                    int32_t upg = std::clamp<int32_t>(dm[i * 2 + 0], 0, 1);
                    int32_t enc = std::clamp<int32_t>(dm[i * 2 + 1], 0, 23);
                    const float* ee = entity_emb.data() + static_cast<size_t>(eid) * D;
                    const float* ue = deck_upg_emb.data() + static_cast<size_t>(upg) * D;
                    const float* ce = deck_ench_emb.data() + static_cast<size_t>(enc) * D;

                    w_sum[3] += wf;
                    float* p3 = pa + 3 * D;
                    if (!macro) {
                        w_sum[0] += c0; w_sum[1] += c1; w_sum[2] += c2;
                        float* p0 = pa + 0 * D;
                        float* p1 = pa + 1 * D;
                        float* p2 = pa + 2 * D;
                        for (int32_t j = 0; j < D; ++j) {
                            float v = ee[j] + ue[j] + ce[j];
                            if (c0 > 0.0f) p0[j] += c0 * v;
                            if (c1 > 0.0f) p1[j] += c1 * v;
                            if (c2 > 0.0f) p2[j] += c2 * v;
                            p3[j] += wf * v;
                        }
                    } else {
                        for (int32_t j = 0; j < D; ++j) p3[j] += wf * (ee[j] + ue[j] + ce[j]);
                    }
                }

                const int32_t* re = relic_eids_2p + (static_cast<size_t>(b) * 2 + p) * N_R;
                float* p4 = pa + 4 * D;
                int32_t nr_p = 0;
                for (int32_t i = 0; i < N_R; ++i) {
                    if (re[i] == 0) continue;
                    int32_t eid = std::clamp<int32_t>(re[i], 0, cfg.entity_vocab - 1);
                    const float* ee = entity_emb.data() + static_cast<size_t>(eid) * D;
                    w_sum[4] += 1.0f;
                    nr_p++;
                    for (int32_t j = 0; j < D; ++j) p4[j] += ee[j];
                }

                for (int32_t s = 0; s < P_PER; ++s) {
                    if (w_sum[s] <= 0.5f) continue;
                    const int32_t local_pos = o2c[G_TOK + p * P_PER + s];
                    float* dst = sc.seq.data() + static_cast<size_t>(off + local_pos) * D;
                    const float* src_p = pa + static_cast<size_t>(s) * D;
                    const float inv_w = 1.0f / std::max(w_sum[s], 1e-6f);
                    const float lcnt = std::log1p(w_sum[s]);
                    const float* se = pool_slot_emb.data() + static_cast<size_t>(s) * D;
                    for (int32_t j = 0; j < D; ++j) {
                        dst[j] = src_p[j] * inv_w + se[j] + (pool_count_w[j] * lcnt + pool_count_b[j]);
                    }
                    rmsnorm_batch(dst, 1, D, pool_norm_w.data(), dst);
                }

                if (p == 0) { n_p0_deck = nd_p; n_p0_rel = nr_p; }
                else        { n_p1_deck = nd_p; n_p1_rel = nr_p; }
            }

            // Write individual relic tokens for P0 and P1 at their exact compacted positions
            const int32_t p0_rel_start = off + sc.leaf_tok_cnt[b] - n_p1_rel - n_p1_deck - n_p0_rel;
            const int32_t p1_rel_start = off + sc.leaf_tok_cnt[b] - n_p1_rel;
            const float* rt_emb = relic_tok_emb.data();
            for (int32_t p = 0; p < 2; ++p) {
                int32_t rpos = (p == 0) ? p0_rel_start : p1_rel_start;
                const int32_t* re = relic_eids_2p + (static_cast<size_t>(b) * 2 + p) * N_R;
                for (int32_t i = 0; i < N_R; ++i) {
                    if (re[i] == 0) continue;
                    int32_t eid = std::clamp<int32_t>(re[i], 0, cfg.entity_vocab - 1);
                    const float* ee = entity_emb.data() + static_cast<size_t>(eid) * D;
                    float* dst = sc.seq.data() + static_cast<size_t>(rpos++) * D;
                    for (int32_t j = 0; j < D; ++j) dst[j] = ee[j] + rt_emb[j];
                    rmsnorm_batch(dst, 1, D, relic_tok_norm_w.data(), dst);
                }
            }
        }

        // 5c. Active entity tokens
        for (int32_t idx = 0; idx < total_a_toks; ++idx) {
            const int32_t b = sc.active_e_b[static_cast<size_t>(idx)];
            const int32_t t = sc.active_e_t[static_cast<size_t>(idx)];
            const int32_t eid = std::clamp<int32_t>(act_eids[static_cast<size_t>(b) * A_MAX + t], 0, cfg.entity_vocab - 1);
            const int32_t tid = std::clamp<int32_t>(act_types[static_cast<size_t>(b) * A_MAX + t], 0, cfg.token_type_vocab - 1);
            const int32_t local_pos = sc.orig_to_comp[static_cast<size_t>(b) * BASE_SEQ + G_TOK + 2 * P_PER + t];
            float* dst = sc.seq.data() + static_cast<size_t>(sc.leaf_tok_off[b] + local_pos) * D;
            const float* ee = entity_emb.data() + static_cast<size_t>(eid) * D;
            const float* te = type_emb.data() + static_cast<size_t>(tid) * D;
            const float* fe = sc.feat_out.data() + static_cast<size_t>(idx) * D;
            if (use_pwr) {
                const float* ep = sc.pwr_tmp.data() + (static_cast<size_t>(b) * A_MAX + t) * D;
                for (int32_t j = 0; j < D; ++j) dst[j] = ee[j] + te[j] + fe[j] + ep[j];
            } else {
                for (int32_t j = 0; j < D; ++j) dst[j] = ee[j] + te[j] + fe[j];
            }
            rmsnorm_batch(dst, 1, D, token_norm_w.data(), dst);
        }

        // 5d. Lossless individual deck tokens
        if (total_deck_toks > 0) {
            const float* dt_emb = deck_tok_emb.data();
            for (int32_t idx = 0; idx < total_deck_toks; ++idx) {
                const int32_t b = sc.deck_b[static_cast<size_t>(idx)];
                const int32_t p = sc.deck_p[static_cast<size_t>(idx)];
                const int32_t i = sc.deck_i[static_cast<size_t>(idx)];
                const int32_t pos = sc.deck_pos[static_cast<size_t>(idx)];
                const int32_t eid = std::clamp<int32_t>(deck_eids_2p[(static_cast<size_t>(b) * 2 + p) * N_D + i], 0, cfg.entity_vocab - 1);
                const uint8_t* dm = deck_meta_2p + ((static_cast<size_t>(b) * 2 + p) * N_D + i) * 2;
                const int32_t upg = std::clamp<int32_t>(dm[0], 0, 1);
                const int32_t enc = std::clamp<int32_t>(dm[1], 0, 23);
                const float* ee = entity_emb.data() + static_cast<size_t>(eid) * D;
                const float* ue = deck_upg_emb.data() + static_cast<size_t>(upg) * D;
                const float* ce = deck_ench_emb.data() + static_cast<size_t>(enc) * D;
                const float* dp = sc.deck_f_out.data() + static_cast<size_t>(idx) * D;
                float* dst = sc.seq.data() + static_cast<size_t>(pos) * D;
                for (int32_t j = 0; j < D; ++j) dst[j] = ee[j] + ue[j] + ce[j] + dp[j] + dt_emb[j];
                rmsnorm_batch(dst, 1, D, deck_tok_norm_w.data(), dst);
            }
        }

        // 6. 15L Transformer Backbone with Exact Relative Owner Attention Bias
        for (int32_t l = 0; l < cfg.n_layers; ++l) {
            const auto& blk = blocks[static_cast<size_t>(l)];
            if (use_int8) {
                rmsnorm_quant_u8_mt(sc.seq.data(), total_toks, D, blk.norm1_w.data(), sc.q_u8.data(), sc.q_scale.data(), sc.q_min.data(), use_mt);
                run_linear_i8_mt<false, false>(sc.q_u8.data(), sc.q_scale.data(), sc.q_min.data(), total_toks, blk.qkv_i8, sc.qkv.data(), 3 * D, use_mt);
            } else {
                rmsnorm_batch_mt(sc.seq.data(), total_toks, D, blk.norm1_w.data(), sc.norm_buf.data(), use_mt);
                run_linear_f32_mt<false, false>(sc.norm_buf.data(), total_toks, blk.qkv_f32, sc.qkv.data(), 3 * D, use_mt);
            }

            const bool fuse_qkn_in_sdpa = (HD == 64);
            if (use_qkn && !fuse_qkn_in_sdpa) {
                rmsnorm_heads_strided_inplace_mt(sc.qkv.data(), total_toks, 3 * D, 0, H, HD, blk.q_norm_w.data(), use_mt);
                rmsnorm_heads_strided_inplace_mt(sc.qkv.data(), total_toks, 3 * D, D, H, HD, blk.k_norm_w.data(), use_mt);
            }

            auto run_attn_bh = [&](int32_t b, int32_t h) {
                const int32_t off = sc.leaf_tok_off[b];
                const int32_t cnt = sc.leaf_tok_cnt[b];
                const float* qkv_b = sc.qkv.data() + static_cast<size_t>(off) * (3 * D);
                float* ao_b = sc.attn_out.data() + static_cast<size_t>(off) * D;
                const uint8_t* own_b = sc.seq_owners.data() + off;
                const int32_t h_off = h * HD;

                float rb[3][3];
                fill_rel_bias_3x3(backbone_rel_bias.data() + (static_cast<size_t>(l) * H + h) * 3, rb);

                if (fuse_qkn_in_sdpa && cnt <= MAX_COOP_INFER_SEQ_LEN) {
                    alignas(64) float Qh[MAX_COOP_INFER_SEQ_LEN * 64];
                    alignas(64) float Kh[MAX_COOP_INFER_SEQ_LEN * 64];
                    alignas(64) float Vh[MAX_COOP_INFER_SEQ_LEN * 64];
                    const float* qw = use_qkn ? blk.q_norm_w.data() : nullptr;
                    const float* kw = use_qkn ? blk.k_norm_w.data() : nullptr;
                    for (int32_t t = 0; t < cnt; ++t) {
                        const float* row = qkv_b + static_cast<size_t>(t) * (3 * D) + h_off;
                        float* qd = Qh + static_cast<size_t>(t) * 64;
                        float* kd = Kh + static_cast<size_t>(t) * 64;
                        float* vd = Vh + static_cast<size_t>(t) * 64;
                        if (use_qkn) {
                            rmsnorm_batch(row, 1, 64, qw, qd);
                            rmsnorm_batch(row + D, 1, 64, kw, kd);
                        } else {
                            std::memcpy(qd, row, sizeof(float) * 64);
                            std::memcpy(kd, row + D, sizeof(float) * 64);
                        }
                        std::memcpy(vd, row + 2 * D, sizeof(float) * 64);
                    }

                    alignas(32) float s0[MAX_COOP_INFER_SEQ_LEN], s1[MAX_COOP_INFER_SEQ_LEN];
                    alignas(32) float s2[MAX_COOP_INFER_SEQ_LEN], s3[MAX_COOP_INFER_SEQ_LEN];
                    int32_t i = 0;
                    for (; i + 3 < cnt; i += 4) {
                        const float* q0 = Qh + static_cast<size_t>(i + 0) * 64;
                        const float* q1 = Qh + static_cast<size_t>(i + 1) * 64;
                        const float* q2 = Qh + static_cast<size_t>(i + 2) * 64;
                        const float* q3 = Qh + static_cast<size_t>(i + 3) * 64;
                        const float* rb0 = rb[own_b[i + 0]];
                        const float* rb1 = rb[own_b[i + 1]];
                        const float* rb2 = rb[own_b[i + 2]];
                        const float* rb3 = rb[own_b[i + 3]];
                        float m0 = -1e30f, m1 = -1e30f, m2 = -1e30f, m3 = -1e30f;
                        for (int32_t j = 0; j < cnt; ++j) {
                            const float* kj = Kh + static_cast<size_t>(j) * 64;
                            const uint8_t ok = own_b[j];
#if defined(__AVX512F__)
                            __m512 k0 = _mm512_load_ps(kj + 0),  k1 = _mm512_load_ps(kj + 16);
                            __m512 k2 = _mm512_load_ps(kj + 32), k3 = _mm512_load_ps(kj + 48);
                            auto dot4_z = [&](const float* q) -> float {
                                __m512 a = _mm512_mul_ps(_mm512_load_ps(q + 0), k0);
                                a = _mm512_fmadd_ps(_mm512_load_ps(q + 16), k1, a);
                                a = _mm512_fmadd_ps(_mm512_load_ps(q + 32), k2, a);
                                a = _mm512_fmadd_ps(_mm512_load_ps(q + 48), k3, a);
                                return _mm512_reduce_add_ps(a) * attn_scale;
                            };
                            float d0 = dot4_z(q0) + rb0[ok];
                            float d1 = dot4_z(q1) + rb1[ok];
                            float d2 = dot4_z(q2) + rb2[ok];
                            float d3 = dot4_z(q3) + rb3[ok];
#else
                            float d0 = E2Ev3Net::dot_hd(q0, kj, 64) * attn_scale + rb0[ok];
                            float d1 = E2Ev3Net::dot_hd(q1, kj, 64) * attn_scale + rb1[ok];
                            float d2 = E2Ev3Net::dot_hd(q2, kj, 64) * attn_scale + rb2[ok];
                            float d3 = E2Ev3Net::dot_hd(q3, kj, 64) * attn_scale + rb3[ok];
#endif
                            s0[j] = d0; if (d0 > m0) m0 = d0;
                            s1[j] = d1; if (d1 > m1) m1 = d1;
                            s2[j] = d2; if (d2 > m2) m2 = d2;
                            s3[j] = d3; if (d3 > m3) m3 = d3;
                        }
#if defined(__AVX2__)
                        softmax_inplace_avx2(s0, cnt, m0);
                        softmax_inplace_avx2(s1, cnt, m1);
                        softmax_inplace_avx2(s2, cnt, m2);
                        softmax_inplace_avx2(s3, cnt, m3);
#else
                        auto sm_sc = [&](float* sc_arr, float mv) {
                            float se = 0.0f;
                            for (int32_t j = 0; j < cnt; ++j) { sc_arr[j] = std::exp(sc_arr[j] - mv); se += sc_arr[j]; }
                            const float ie = 1.0f / se;
                            for (int32_t j = 0; j < cnt; ++j) sc_arr[j] *= ie;
                        };
                        sm_sc(s0, m0); sm_sc(s1, m1); sm_sc(s2, m2); sm_sc(s3, m3);
#endif
                        float* o0 = ao_b + static_cast<size_t>(i + 0) * D + h_off;
                        float* o1 = ao_b + static_cast<size_t>(i + 1) * D + h_off;
                        float* o2 = ao_b + static_cast<size_t>(i + 2) * D + h_off;
                        float* o3 = ao_b + static_cast<size_t>(i + 3) * D + h_off;
#if defined(__AVX512F__)
                        __m512 a00 = _mm512_setzero_ps(), a01 = _mm512_setzero_ps(), a02 = _mm512_setzero_ps(), a03 = _mm512_setzero_ps();
                        __m512 a10 = _mm512_setzero_ps(), a11 = _mm512_setzero_ps(), a12 = _mm512_setzero_ps(), a13 = _mm512_setzero_ps();
                        __m512 a20 = _mm512_setzero_ps(), a21 = _mm512_setzero_ps(), a22 = _mm512_setzero_ps(), a23 = _mm512_setzero_ps();
                        __m512 a30 = _mm512_setzero_ps(), a31 = _mm512_setzero_ps(), a32 = _mm512_setzero_ps(), a33 = _mm512_setzero_ps();
                        for (int32_t j = 0; j < cnt; ++j) {
                            const float* vj = Vh + static_cast<size_t>(j) * 64;
                            __m512 v0 = _mm512_load_ps(vj + 0),  v1 = _mm512_load_ps(vj + 16);
                            __m512 v2 = _mm512_load_ps(vj + 32), v3 = _mm512_load_ps(vj + 48);
                            __m512 w0 = _mm512_set1_ps(s0[j]);
                            a00 = _mm512_fmadd_ps(w0, v0, a00); a01 = _mm512_fmadd_ps(w0, v1, a01);
                            a02 = _mm512_fmadd_ps(w0, v2, a02); a03 = _mm512_fmadd_ps(w0, v3, a03);
                            __m512 w1 = _mm512_set1_ps(s1[j]);
                            a10 = _mm512_fmadd_ps(w1, v0, a10); a11 = _mm512_fmadd_ps(w1, v1, a11);
                            a12 = _mm512_fmadd_ps(w1, v2, a12); a13 = _mm512_fmadd_ps(w1, v3, a13);
                            __m512 w2 = _mm512_set1_ps(s2[j]);
                            a20 = _mm512_fmadd_ps(w2, v0, a20); a21 = _mm512_fmadd_ps(w2, v1, a21);
                            a22 = _mm512_fmadd_ps(w2, v2, a22); a23 = _mm512_fmadd_ps(w2, v3, a23);
                            __m512 w3 = _mm512_set1_ps(s3[j]);
                            a30 = _mm512_fmadd_ps(w3, v0, a30); a31 = _mm512_fmadd_ps(w3, v1, a31);
                            a32 = _mm512_fmadd_ps(w3, v2, a32); a33 = _mm512_fmadd_ps(w3, v3, a33);
                        }
                        _mm512_storeu_ps(o0 + 0, a00); _mm512_storeu_ps(o0 + 16, a01); _mm512_storeu_ps(o0 + 32, a02); _mm512_storeu_ps(o0 + 48, a03);
                        _mm512_storeu_ps(o1 + 0, a10); _mm512_storeu_ps(o1 + 16, a11); _mm512_storeu_ps(o1 + 32, a12); _mm512_storeu_ps(o1 + 48, a13);
                        _mm512_storeu_ps(o2 + 0, a20); _mm512_storeu_ps(o2 + 16, a21); _mm512_storeu_ps(o2 + 32, a22); _mm512_storeu_ps(o2 + 48, a23);
                        _mm512_storeu_ps(o3 + 0, a30); _mm512_storeu_ps(o3 + 16, a31); _mm512_storeu_ps(o3 + 32, a32); _mm512_storeu_ps(o3 + 48, a33);
#else
                        std::memset(o0, 0, sizeof(float) * 64);
                        std::memset(o1, 0, sizeof(float) * 64);
                        std::memset(o2, 0, sizeof(float) * 64);
                        std::memset(o3, 0, sizeof(float) * 64);
                        for (int32_t j = 0; j < cnt; ++j) {
                            const float* vj = Vh + static_cast<size_t>(j) * 64;
                            E2Ev3Net::axpy_hd(o0, s0[j], vj, 64);
                            E2Ev3Net::axpy_hd(o1, s1[j], vj, 64);
                            E2Ev3Net::axpy_hd(o2, s2[j], vj, 64);
                            E2Ev3Net::axpy_hd(o3, s3[j], vj, 64);
                        }
#endif
                    }
                    for (; i < cnt; ++i) {
                        const float* qi = Qh + static_cast<size_t>(i) * 64;
                        const float* rbi = rb[own_b[i]];
                        float max_s = -1e30f;
                        for (int32_t j = 0; j < cnt; ++j) {
                            float s = E2Ev3Net::dot_hd(qi, Kh + static_cast<size_t>(j) * 64, 64) * attn_scale + rbi[own_b[j]];
                            s0[j] = s;
                            if (s > max_s) max_s = s;
                        }
#if defined(__AVX2__)
                        softmax_inplace_avx2(s0, cnt, max_s);
#else
                        float sum_e = 0.0f;
                        for (int32_t j = 0; j < cnt; ++j) { s0[j] = std::exp(s0[j] - max_s); sum_e += s0[j]; }
                        const float inv_e = 1.0f / sum_e;
                        for (int32_t j = 0; j < cnt; ++j) s0[j] *= inv_e;
#endif
                        float* out_i = ao_b + static_cast<size_t>(i) * D + h_off;
                        std::memset(out_i, 0, sizeof(float) * 64);
                        for (int32_t j = 0; j < cnt; ++j) {
                            E2Ev3Net::axpy_hd(out_i, s0[j], Vh + static_cast<size_t>(j) * 64, 64);
                        }
                    }
                    return;
                }

                alignas(32) float scores[MAX_COOP_INFER_SEQ_LEN];
                for (int32_t i = 0; i < cnt; ++i) {
                    const float* qi = qkv_b + static_cast<size_t>(i) * (3 * D) + h_off;
                    const float* rbi = rb[own_b[i]];
                    float max_s = -1e30f;
                    for (int32_t j = 0; j < cnt; ++j) {
                        const float* kj = qkv_b + static_cast<size_t>(j) * (3 * D) + D + h_off;
                        float s = E2Ev3Net::dot_hd(qi, kj, HD) * attn_scale + rbi[own_b[j]];
                        scores[j] = s;
                        if (s > max_s) max_s = s;
                    }
#if defined(__AVX2__)
                    softmax_inplace_avx2(scores, cnt, max_s);
#else
                    float sum_e = 0.0f;
                    for (int32_t j = 0; j < cnt; ++j) { scores[j] = std::exp(scores[j] - max_s); sum_e += scores[j]; }
                    const float inv_e = 1.0f / sum_e;
                    for (int32_t j = 0; j < cnt; ++j) scores[j] *= inv_e;
#endif
                    float* out_i = ao_b + static_cast<size_t>(i) * D + h_off;
                    std::memset(out_i, 0, sizeof(float) * HD);
                    for (int32_t j = 0; j < cnt; ++j) {
                        const float* vj = qkv_b + static_cast<size_t>(j) * (3 * D) + 2 * D + h_off;
                        E2Ev3Net::axpy_hd(out_i, scores[j], vj, HD);
                    }
                }
            };

            if (use_mt && (B * H >= 8 || total_toks >= 32)) {
                get_gemm_pool().run(B * H, [&](int32_t bh) {
                    run_attn_bh(bh / H, bh % H);
                });
            } else {
                for (int32_t b = 0; b < B; ++b)
                    for (int32_t h = 0; h < H; ++h)
                        run_attn_bh(b, h);
            }

            if (use_int8) {
                quantize_rows_u8_avx2_mt(sc.attn_out.data(), total_toks, D, sc.q_u8.data(), sc.q_scale.data(), sc.q_min.data(), use_mt);
                run_linear_i8_mt<true, false>(sc.q_u8.data(), sc.q_scale.data(), sc.q_min.data(), total_toks, blk.proj_i8, sc.seq.data(), D, use_mt);
                rmsnorm_quant_u8_mt(sc.seq.data(), total_toks, D, blk.norm2_w.data(), sc.q_u8.data(), sc.q_scale.data(), sc.q_min.data(), use_mt);
                run_linear_i8_mt<false, false>(sc.q_u8.data(), sc.q_scale.data(), sc.q_min.data(), total_toks, blk.gate_up_i8, sc.ff_gu.data(), 2 * DFF, use_mt);
                swiglu_quant_u8_mt(sc.ff_gu.data(), total_toks, DFF, sc.q_u8.data(), sc.q_scale.data(), sc.q_min.data(), use_mt);
                run_linear_i8_mt<true, false>(sc.q_u8.data(), sc.q_scale.data(), sc.q_min.data(), total_toks, blk.down_i8, sc.seq.data(), D, use_mt);
            } else {
                run_linear_f32_mt<true, false>(sc.attn_out.data(), total_toks, blk.proj_f32, sc.seq.data(), D, use_mt);
                rmsnorm_batch_mt(sc.seq.data(), total_toks, D, blk.norm2_w.data(), sc.norm_buf.data(), use_mt);
                run_linear_f32_mt<false, false>(sc.norm_buf.data(), total_toks, blk.gate_up_f32, sc.ff_gu.data(), 2 * DFF, use_mt);
                swiglu_batch_mt(sc.ff_gu.data(), total_toks, DFF, sc.ff_act.data(), use_mt);
                run_linear_f32_mt<true, false>(sc.ff_act.data(), total_toks, blk.down_f32, sc.seq.data(), D, use_mt);
            }
        }

        // 7. Final RMSNorm
        rmsnorm_batch_mt(sc.seq.data(), total_toks, D, final_norm_w.data(), sc.seq.data(), use_mt);

        // 8. Multi-Query Cross-Attention Pooling (5 learned queries)
        run_linear_f32_mt<false, false>(sc.seq.data(), total_toks, mq_kv_proj, sc.mq_kv.data(), 2 * D, use_mt);
        auto run_mq_bh = [&](int32_t b, int32_t h) {
            const int32_t off = sc.leaf_tok_off[b];
            const int32_t cnt = sc.leaf_tok_cnt[b];
            const float* kv_b = sc.mq_kv.data() + static_cast<size_t>(off) * (2 * D);
            float* y_b = sc.mq_y.data() + static_cast<size_t>(b) * (5 * D);
            const int32_t h_off = h * HD;

            alignas(32) float scores[MAX_COOP_INFER_SEQ_LEN];
            for (int32_t qi_idx = 0; qi_idx < 5; ++qi_idx) {
                const float* qi = mq_q_precomp.data() + static_cast<size_t>(qi_idx) * D + h_off;
                float max_s = -1e30f;
                for (int32_t j = 0; j < cnt; ++j) {
                    const float* kj = kv_b + static_cast<size_t>(j) * (2 * D) + h_off;
                    float s = E2Ev3Net::dot_hd(qi, kj, HD) * attn_scale;
                    scores[j] = s;
                    if (s > max_s) max_s = s;
                }
#if defined(__AVX2__)
                softmax_inplace_avx2(scores, cnt, max_s);
#else
                float sum_e = 0.0f;
                for (int32_t j = 0; j < cnt; ++j) { scores[j] = std::exp(scores[j] - max_s); sum_e += scores[j]; }
                const float inv_e = 1.0f / sum_e;
                for (int32_t j = 0; j < cnt; ++j) scores[j] *= inv_e;
#endif
                float* out_q = y_b + static_cast<size_t>(qi_idx) * D + h_off;
                std::memset(out_q, 0, sizeof(float) * HD);
                for (int32_t j = 0; j < cnt; ++j) {
                    const float* vj = kv_b + static_cast<size_t>(j) * (2 * D) + D + h_off;
                    E2Ev3Net::axpy_hd(out_q, scores[j], vj, HD);
                }
            }
        };
        if (use_mt && B * H >= 8) {
            get_gemm_pool().run(B * H, [&](int32_t bh) { run_mq_bh(bh / H, bh % H); });
        } else {
            for (int32_t b = 0; b < B; ++b)
                for (int32_t h = 0; h < H; ++h)
                    run_mq_bh(b, h);
        }
        run_linear_f32_mt<false, false>(sc.mq_y.data(), B * 5, mq_out_proj, sc.mq_proj.data(), D, use_mt);
        for (int32_t b = 0; b < B; ++b) {
            float* dst = sc.mq_proj.data() + static_cast<size_t>(b) * (5 * D);
            for (int32_t k = 0; k < 5 * D; ++k) dst[k] += mq_queries[static_cast<size_t>(k)];
        }
        rmsnorm_batch(sc.mq_proj.data(), B * 5, D, mq_norm_w.data(), sc.mq_out.data());

        // 9. Unified Joint Candidate Action Decoder (M <= 128, P0 U P1 interleaved)
        for (int32_t i = 0; i < B * M_CAND; ++i) out_logits[i] = -1e9f;

        if (total_cands > 0) {
            const int32_t TAIL_DIM = DSEM + cfg.cand_f;
            int32_t cand_cur = 0;
            for (int32_t b = 0; b < B; ++b) {
                const bool macro = (is_macro[b] != 0);
                const float* g_pol = sc.mq_out.data() + static_cast<size_t>(b * 5 + (macro ? 1 : 0)) * D;
                std::memcpy(sc.cand_g_in.data() + static_cast<size_t>(b) * D, g_pol, sizeof(float) * D);

                // Copy x[0..2] (P0, P1, Shared) for cand_in_owner projection
                const int32_t off = sc.leaf_tok_off[b];
                std::memcpy(sc.cand_own_in.data() + static_cast<size_t>(b * 3) * D,
                            sc.seq.data() + static_cast<size_t>(off) * D,
                            sizeof(float) * static_cast<size_t>(3) * D);

                sc.leaf_cand_off[b] = cand_cur;
                const int32_t* o2c = sc.orig_to_comp.data() + static_cast<size_t>(b) * BASE_SEQ;
                const uint8_t* cm = cand_mask + static_cast<size_t>(b) * M_CAND;
                const int16_t* cs = cand_src_tok + static_cast<size_t>(b) * M_CAND;
                const int16_t* cd = cand_dst_tok + static_cast<size_t>(b) * M_CAND;
                const int16_t* csem = cand_sem_type + static_cast<size_t>(b) * M_CAND;
                const float* cf_b = cand_feats + static_cast<size_t>(b) * M_CAND * cfg.cand_f;
                const uint8_t* co_b = cand_owners + static_cast<size_t>(b) * M_CAND;

                int32_t local_c = 0;
                for (int32_t c = 0; c < M_CAND; ++c) {
                    if (cm[c] == 0) continue;
                    const int32_t s_orig = std::clamp<int32_t>(cs[c], 0, BASE_SEQ - 1);
                    const int32_t d_orig = std::clamp<int32_t>(cd[c], 0, BASE_SEQ - 1);
                    const int32_t s_comp = o2c[s_orig];
                    const int32_t d_comp = o2c[d_orig];
                    const int32_t sem_id = std::clamp<int32_t>(csem[c], 0, cfg.cand_sem_vocab - 1);

                    std::memcpy(sc.cand_s_in.data() + static_cast<size_t>(cand_cur) * D,
                                sc.seq.data() + static_cast<size_t>(off + s_comp) * D, sizeof(float) * D);
                    std::memcpy(sc.cand_d_in.data() + static_cast<size_t>(cand_cur) * D,
                                sc.seq.data() + static_cast<size_t>(off + d_comp) * D, sizeof(float) * D);

                    float* t_dst = sc.cand_t_in.data() + static_cast<size_t>(cand_cur) * TAIL_DIM;
                    std::memcpy(t_dst, cand_sem_emb.data() + static_cast<size_t>(sem_id) * DSEM, sizeof(float) * DSEM);
                    std::memcpy(t_dst + DSEM, cf_b + static_cast<size_t>(c) * cfg.cand_f, sizeof(float) * cfg.cand_f);

                    sc.cand_all_b[static_cast<size_t>(cand_cur)] = b;
                    sc.cand_all_c[static_cast<size_t>(cand_cur)] = c;
                    sc.cand_owners_comp[static_cast<size_t>(cand_cur)] = std::min<uint8_t>(co_b[c], 2);
                    cand_cur++;
                    local_c++;
                }
                sc.leaf_cand_cnt[b] = local_c;
            }
            sc.leaf_cand_off[B] = cand_cur;

            if (cand_cur > 0) {
                run_linear_f32_mt<false, false>(sc.cand_g_in.data(), B, cand_in_g, sc.cand_g_proj.data(), D, use_mt);
                run_linear_f32_mt<false, false>(sc.cand_own_in.data(), 3 * B, cand_in_owner, sc.cand_own_proj.data(), D, use_mt);
                run_linear_f32_mt<false, false>(sc.cand_s_in.data(), cand_cur, cand_in_s, sc.cand_h.data(), D, use_mt);
                run_linear_f32_mt<true, false>(sc.cand_d_in.data(), cand_cur, cand_in_d, sc.cand_h.data(), D, use_mt);
                run_linear_f32_mt<true, false>(sc.cand_t_in.data(), cand_cur, cand_in_t, sc.cand_h.data(), D, use_mt);
                for (int32_t idx = 0; idx < cand_cur; ++idx) {
                    const int32_t b = sc.cand_all_b[static_cast<size_t>(idx)];
                    const uint8_t own = sc.cand_owners_comp[static_cast<size_t>(idx)];
                    const float* gp = sc.cand_g_proj.data() + static_cast<size_t>(b) * D;
                    const float* op = sc.cand_own_proj.data() + static_cast<size_t>(b * 3 + own) * D;
                    float* ch = sc.cand_h.data() + static_cast<size_t>(idx) * D;
                    for (int32_t j = 0; j < D; ++j) ch[j] += gp[j] + op[j];
                }
                rmsnorm_batch_mt(sc.cand_h.data(), cand_cur, D, cand_in_norm_w.data(), sc.cand_h.data(), use_mt);

                for (int32_t l = 0; l < cfg.cand_decoder_layers; ++l) {
                    const auto& cb = cand_blocks[static_cast<size_t>(l)];

                    // 1. Masked Candidate Self-Attention (with cand_sa_rel_bias)
                    if (use_int8) {
                        rmsnorm_quant_u8_mt(sc.cand_h.data(), cand_cur, D, cb.sa_norm_w.data(), sc.q_u8.data(), sc.q_scale.data(), sc.q_min.data(), use_mt);
                        run_linear_i8_mt<false, false>(sc.q_u8.data(), sc.q_scale.data(), sc.q_min.data(), cand_cur, cb.sa_qkv_i8, sc.cand_qkv.data(), 3 * D, use_mt);
                    } else {
                        rmsnorm_batch_mt(sc.cand_h.data(), cand_cur, D, cb.sa_norm_w.data(), sc.cand_norm.data(), use_mt);
                        run_linear_f32_mt<false, false>(sc.cand_norm.data(), cand_cur, cb.sa_qkv_f32, sc.cand_qkv.data(), 3 * D, use_mt);
                    }
                    if (use_qkn) {
                        rmsnorm_heads_strided_inplace_mt(sc.cand_qkv.data(), cand_cur, 3 * D, 0, H, HD, cb.sa_q_norm_w.data(), use_mt);
                        rmsnorm_heads_strided_inplace_mt(sc.cand_qkv.data(), cand_cur, 3 * D, D, H, HD, cb.sa_k_norm_w.data(), use_mt);
                    }

                    auto run_sa_bh = [&](int32_t b, int32_t h) {
                        const int32_t coff = sc.leaf_cand_off[b];
                        const int32_t ccnt = sc.leaf_cand_cnt[b];
                        if (ccnt <= 0) return;
                        const float* qkv_b = sc.cand_qkv.data() + static_cast<size_t>(coff) * (3 * D);
                        float* ao_b = sc.cand_attn.data() + static_cast<size_t>(coff) * D;
                        const uint8_t* cown = sc.cand_owners_comp.data() + coff;
                        const int32_t h_off = h * HD;

                        float rb[3][3];
                        fill_rel_bias_3x3(cand_sa_rel_bias.data() + (static_cast<size_t>(l) * H + h) * 3, rb);

                        alignas(32) float scores[COOP_MAX_CANDS];
                        for (int32_t i = 0; i < ccnt; ++i) {
                            const float* qi = qkv_b + static_cast<size_t>(i) * (3 * D) + h_off;
                            const float* rbi = rb[cown[i]];
                            float max_s = -1e30f;
                            for (int32_t j = 0; j < ccnt; ++j) {
                                const float* kj = qkv_b + static_cast<size_t>(j) * (3 * D) + D + h_off;
                                float s = E2Ev3Net::dot_hd(qi, kj, HD) * attn_scale + rbi[cown[j]];
                                scores[j] = s;
                                if (s > max_s) max_s = s;
                            }
#if defined(__AVX2__)
                            softmax_inplace_avx2(scores, ccnt, max_s);
#else
                            float sum_e = 0.0f;
                            for (int32_t j = 0; j < ccnt; ++j) { scores[j] = std::exp(scores[j] - max_s); sum_e += scores[j]; }
                            const float inv_e = 1.0f / sum_e;
                            for (int32_t j = 0; j < ccnt; ++j) scores[j] *= inv_e;
#endif
                            float* out_i = ao_b + static_cast<size_t>(i) * D + h_off;
                            std::memset(out_i, 0, sizeof(float) * HD);
                            for (int32_t j = 0; j < ccnt; ++j) {
                                const float* vj = qkv_b + static_cast<size_t>(j) * (3 * D) + 2 * D + h_off;
                                E2Ev3Net::axpy_hd(out_i, scores[j], vj, HD);
                            }
                        }
                    };
                    if (use_mt && B * H >= 8) {
                        get_gemm_pool().run(B * H, [&](int32_t bh) { run_sa_bh(bh / H, bh % H); });
                    } else {
                        for (int32_t b = 0; b < B; ++b)
                            for (int32_t h = 0; h < H; ++h)
                                run_sa_bh(b, h);
                    }

                    if (use_int8) {
                        quantize_rows_u8_avx2_mt(sc.cand_attn.data(), cand_cur, D, sc.q_u8.data(), sc.q_scale.data(), sc.q_min.data(), use_mt);
                        run_linear_i8_mt<true, false>(sc.q_u8.data(), sc.q_scale.data(), sc.q_min.data(), cand_cur, cb.sa_proj_i8, sc.cand_h.data(), D, use_mt);
                    } else {
                        run_linear_f32_mt<true, false>(sc.cand_attn.data(), cand_cur, cb.sa_proj_f32, sc.cand_h.data(), D, use_mt);
                    }

                    // 2. Candidate -> Full-Board Cross-Attention (with cand_ca_rel_bias)
                    if (use_int8) {
                        rmsnorm_quant_u8_mt(sc.cand_h.data(), cand_cur, D, cb.ca_q_norm_in_w.data(), sc.q_u8.data(), sc.q_scale.data(), sc.q_min.data(), use_mt);
                        run_linear_i8_mt<false, false>(sc.q_u8.data(), sc.q_scale.data(), sc.q_min.data(), cand_cur, cb.ca_q_proj_i8, sc.cand_ca_q.data(), D, use_mt);
                        quantize_rows_u8_avx2_mt(sc.seq.data(), total_toks, D, sc.q_u8.data(), sc.q_scale.data(), sc.q_min.data(), use_mt);
                        run_linear_i8_mt<false, false>(sc.q_u8.data(), sc.q_scale.data(), sc.q_min.data(), total_toks, cb.ca_kv_proj_i8, sc.cand_ca_kv.data(), 2 * D, use_mt);
                    } else {
                        rmsnorm_batch_mt(sc.cand_h.data(), cand_cur, D, cb.ca_q_norm_in_w.data(), sc.cand_norm.data(), use_mt);
                        run_linear_f32_mt<false, false>(sc.cand_norm.data(), cand_cur, cb.ca_q_proj_f32, sc.cand_ca_q.data(), D, use_mt);
                        run_linear_f32_mt<false, false>(sc.seq.data(), total_toks, cb.ca_kv_proj_f32, sc.cand_ca_kv.data(), 2 * D, use_mt);
                    }
                    if (use_qkn) {
                        rmsnorm_heads_strided_inplace_mt(sc.cand_ca_q.data(), cand_cur, D, 0, H, HD, cb.ca_q_norm_w.data(), use_mt);
                        rmsnorm_heads_strided_inplace_mt(sc.cand_ca_kv.data(), total_toks, 2 * D, 0, H, HD, cb.ca_k_norm_w.data(), use_mt);
                    }

                    auto run_ca_bh = [&](int32_t b, int32_t h) {
                        const int32_t coff = sc.leaf_cand_off[b];
                        const int32_t ccnt = sc.leaf_cand_cnt[b];
                        if (ccnt <= 0) return;
                        const int32_t toff = sc.leaf_tok_off[b];
                        const int32_t tcnt = sc.leaf_tok_cnt[b];
                        const float* q_b = sc.cand_ca_q.data() + static_cast<size_t>(coff) * D;
                        const float* kv_b = sc.cand_ca_kv.data() + static_cast<size_t>(toff) * (2 * D);
                        float* ao_b = sc.cand_attn.data() + static_cast<size_t>(coff) * D;
                        const uint8_t* cown = sc.cand_owners_comp.data() + coff;
                        const uint8_t* town = sc.seq_owners.data() + toff;
                        const int32_t h_off = h * HD;

                        float rb[3][3];
                        fill_rel_bias_3x3(cand_ca_rel_bias.data() + (static_cast<size_t>(l) * H + h) * 3, rb);

                        alignas(32) float scores[MAX_COOP_INFER_SEQ_LEN];
                        for (int32_t i = 0; i < ccnt; ++i) {
                            const float* qi = q_b + static_cast<size_t>(i) * D + h_off;
                            const float* rbi = rb[cown[i]];
                            float max_s = -1e30f;
                            for (int32_t j = 0; j < tcnt; ++j) {
                                const float* kj = kv_b + static_cast<size_t>(j) * (2 * D) + h_off;
                                float s = E2Ev3Net::dot_hd(qi, kj, HD) * attn_scale + rbi[town[j]];
                                scores[j] = s;
                                if (s > max_s) max_s = s;
                            }
#if defined(__AVX2__)
                            softmax_inplace_avx2(scores, tcnt, max_s);
#else
                            float sum_e = 0.0f;
                            for (int32_t j = 0; j < tcnt; ++j) { scores[j] = std::exp(scores[j] - max_s); sum_e += scores[j]; }
                            const float inv_e = 1.0f / sum_e;
                            for (int32_t j = 0; j < tcnt; ++j) scores[j] *= inv_e;
#endif
                            float* out_i = ao_b + static_cast<size_t>(i) * D + h_off;
                            std::memset(out_i, 0, sizeof(float) * HD);
                            for (int32_t j = 0; j < tcnt; ++j) {
                                const float* vj = kv_b + static_cast<size_t>(j) * (2 * D) + D + h_off;
                                E2Ev3Net::axpy_hd(out_i, scores[j], vj, HD);
                            }
                        }
                    };
                    if (use_mt && (B * H >= 8 || total_toks >= 32)) {
                        get_gemm_pool().run(B * H, [&](int32_t bh) { run_ca_bh(bh / H, bh % H); });
                    } else {
                        for (int32_t b = 0; b < B; ++b)
                            for (int32_t h = 0; h < H; ++h)
                                run_ca_bh(b, h);
                    }

                    if (use_int8) {
                        quantize_rows_u8_avx2_mt(sc.cand_attn.data(), cand_cur, D, sc.q_u8.data(), sc.q_scale.data(), sc.q_min.data(), use_mt);
                        run_linear_i8_mt<true, false>(sc.q_u8.data(), sc.q_scale.data(), sc.q_min.data(), cand_cur, cb.ca_proj_i8, sc.cand_h.data(), D, use_mt);
                        rmsnorm_quant_u8_mt(sc.cand_h.data(), cand_cur, D, cb.ffn_norm_w.data(), sc.q_u8.data(), sc.q_scale.data(), sc.q_min.data(), use_mt);
                        run_linear_i8_mt<false, false>(sc.q_u8.data(), sc.q_scale.data(), sc.q_min.data(), cand_cur, cb.gate_up_i8, sc.cand_ff_gu.data(), 2 * DFF, use_mt);
                        swiglu_quant_u8_mt(sc.cand_ff_gu.data(), cand_cur, DFF, sc.q_u8.data(), sc.q_scale.data(), sc.q_min.data(), use_mt);
                        run_linear_i8_mt<true, false>(sc.q_u8.data(), sc.q_scale.data(), sc.q_min.data(), cand_cur, cb.down_i8, sc.cand_h.data(), D, use_mt);
                    } else {
                        run_linear_f32_mt<true, false>(sc.cand_attn.data(), cand_cur, cb.ca_proj_f32, sc.cand_h.data(), D, use_mt);
                        rmsnorm_batch_mt(sc.cand_h.data(), cand_cur, D, cb.ffn_norm_w.data(), sc.cand_norm.data(), use_mt);
                        run_linear_f32_mt<false, false>(sc.cand_norm.data(), cand_cur, cb.gate_up_f32, sc.cand_ff_gu.data(), 2 * DFF, use_mt);
                        swiglu_batch_mt(sc.cand_ff_gu.data(), cand_cur, DFF, sc.cand_ff_act.data(), use_mt);
                        run_linear_f32_mt<true, false>(sc.cand_ff_act.data(), cand_cur, cb.down_f32, sc.cand_h.data(), D, use_mt);
                    }
                }

                rmsnorm_batch_mt(sc.cand_h.data(), cand_cur, D, cand_out_norm_w.data(), sc.cand_h.data(), use_mt);
                for (int32_t idx = 0; idx < cand_cur; ++idx) {
                    const int32_t b = sc.cand_all_b[static_cast<size_t>(idx)];
                    const int32_t c = sc.cand_all_c[static_cast<size_t>(idx)];
                    const bool macro = (is_macro[b] != 0);
                    const float* w_out = macro ? cand_macro_out_w.data() : cand_combat_out_w.data();
                    const float b_out = macro ? cand_macro_out_b : cand_combat_out_b;
                    const float* ch = sc.cand_h.data() + static_cast<size_t>(idx) * D;
                    out_logits[static_cast<size_t>(b) * M_CAND + c] = E2Ev3Net::dot_hd(ch, w_out, D) + b_out;
                }
            }
        }

        // 10. 3 Symmetric Value Heads (team_self = 0.5 * (x[0] + x[1]), exact has_priv=0)
        auto fill_v_in_team = [&](int32_t q_idx) {
            for (int32_t b = 0; b < B; ++b) {
                float* dst = sc.v_in.data() + static_cast<size_t>(b) * (2 * D);
                std::memcpy(dst, sc.mq_out.data() + static_cast<size_t>(b * 5 + q_idx) * D, sizeof(float) * D);
                const float* x0 = sc.seq.data() + static_cast<size_t>(sc.leaf_tok_off[b] + 0) * D;
                const float* x1 = sc.seq.data() + static_cast<size_t>(sc.leaf_tok_off[b] + 1) * D;
                for (int32_t j = 0; j < D; ++j) dst[D + j] = 0.5f * (x0[j] + x1[j]);
            }
        };

        if (out_v_win) {
            fill_v_in_team(2);
            run_linear_f32_mt<false, false>(sc.v_in.data(), B, v_win_head.fc0, sc.v_mid.data(), D, use_mt);
            rmsnorm_batch(sc.v_mid.data(), B, D, v_win_head.norm1_w.data(), sc.v_mid.data());
            silu_inplace(sc.v_mid.data(), B * D);
            run_linear_f32_mt<false, false>(sc.v_mid.data(), B, v_win_head.fc3, sc.v_out.data(), 1, false);
            for (int32_t b = 0; b < B; ++b) {
                out_v_win[b] = 1.0f / (1.0f + std::exp(-sc.v_out.data()[b]));
            }
        }

        auto eval_twohot_team = [&](const E2Ev2ValueHead& vh, int32_t q_idx,
                                    int32_t n_bins, const float* support, float* out_val) {
            if (!out_val) return;
            fill_v_in_team(q_idx);
            run_linear_f32_mt<false, false>(sc.v_in.data(), B, vh.fc0, sc.v_mid.data(), D, use_mt);
            rmsnorm_batch(sc.v_mid.data(), B, D, vh.norm1_w.data(), sc.v_mid.data());
            silu_inplace(sc.v_mid.data(), B * D);
            run_linear_f32_mt<false, false>(sc.v_mid.data(), B, vh.fc3, sc.v_out.data(), n_bins, false);
            for (int32_t b = 0; b < B; ++b) {
                const float* row = sc.v_out.data() + static_cast<size_t>(b) * n_bins;
                float max_v = row[0];
                for (int32_t k = 1; k < n_bins; ++k) if (row[k] > max_v) max_v = row[k];
                float sum_e = 0.0f;
                float exp_val = 0.0f;
                for (int32_t k = 0; k < n_bins; ++k) {
                    float e = std::exp(row[k] - max_v);
                    sum_e += e;
                    exp_val += e * support[k];
                }
                out_val[b] = exp_val / sum_e;
            }
        };

        eval_twohot_team(v_mile_head, 3, cfg.mile_bins, mile_support.data(), out_v_mile);
        eval_twohot_team(v_combat_head, 4, cfg.combat_bins, combat_support.data(), out_v_combat);

        // 11. Optional equivariant per-player aux_hp_head ([q_val_combat, x[0]] and [q_val_combat, x[1]])
        if (out_aux_hp0 || out_aux_hp1) {
            if (cfg.has_aux_hp_head()) {
                const int32_t d_hp = D / 2;
                for (int32_t b = 0; b < B; ++b) {
                    const float* qvc = sc.mq_out.data() + static_cast<size_t>(b * 5 + 4) * D;
                    const float* x0 = sc.seq.data() + static_cast<size_t>(sc.leaf_tok_off[b] + 0) * D;
                    const float* x1 = sc.seq.data() + static_cast<size_t>(sc.leaf_tok_off[b] + 1) * D;
                    float* d0 = sc.v_in.data() + static_cast<size_t>(b * 2 + 0) * (2 * D);
                    float* d1 = sc.v_in.data() + static_cast<size_t>(b * 2 + 1) * (2 * D);
                    std::memcpy(d0, qvc, sizeof(float) * D);
                    std::memcpy(d0 + D, x0, sizeof(float) * D);
                    std::memcpy(d1, qvc, sizeof(float) * D);
                    std::memcpy(d1 + D, x1, sizeof(float) * D);
                }
                run_linear_f32_mt<false, false>(sc.v_in.data(), 2 * B, aux_hp_head.fc0, sc.v_mid.data(), d_hp, use_mt);
                rmsnorm_batch(sc.v_mid.data(), 2 * B, d_hp, aux_hp_head.norm1_w.data(), sc.v_mid.data());
                silu_inplace(sc.v_mid.data(), 2 * B * d_hp);
                run_linear_f32_mt<false, false>(sc.v_mid.data(), 2 * B, aux_hp_head.fc3, sc.v_out.data(), 1, false);
                for (int32_t b = 0; b < B; ++b) {
                    if (out_aux_hp0) out_aux_hp0[b] = 1.0f / (1.0f + std::exp(-sc.v_out.data()[b * 2 + 0]));
                    if (out_aux_hp1) out_aux_hp1[b] = 1.0f / (1.0f + std::exp(-sc.v_out.data()[b * 2 + 1]));
                }
            } else {
                for (int32_t b = 0; b < B; ++b) {
                    if (out_aux_hp0) out_aux_hp0[b] = 0.5f;
                    if (out_aux_hp1) out_aux_hp1[b] = 0.5f;
                }
            }
        }
    }
};

} // namespace sts2
