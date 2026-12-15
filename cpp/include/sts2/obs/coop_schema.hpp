#pragma once
#include <cstdint>
#include "sts2/obs/schema.hpp"
#include "sts2/sim/coop_run_engine.hpp"

namespace sts2 {

// ============================================================================
// STSN-2P Unified Single-Model Centralized 2-Player Observation Schema
// ============================================================================
// Transformer sequence layout (T = 256 = 16 * 16, Tensor-Core aligned):
//   [0]        : P0 Self token (global_enc(g_p0, rel_p0)[0] + power_enc(p0) + p2p_ctx[0])  [owner=0]
//   [1]        : P1 Self token (global_enc(g_p1, rel_p1)[0] + power_enc(p1) + p2p_ctx[1])  [owner=1]
//   [2]        : Shared Context token (0.5*(g1_p0+g1_p1) + ctx_2p_proj(shared_ctx))        [owner=2]
//   [3..7]     : P0 5 Mean-Pooled Bag Slots [Draw, Discard, Exhaust, FullDeck, Relics]     [owner=0]
//   [8..12]    : P1 5 Mean-Pooled Bag Slots [Draw, Discard, Exhaust, FullDeck, Relics]     [owner=1]
//   [13..79]   : 67 Active Entity tokens (Enemies + P0/P1 Hands + Potions + Offers/Map)    [owner in {0,1,2}]
//                -> base_seq_len = 80 = 5 * 16 (cand_src / cand_dst index directly in [0..79]!)
//   [80..127]  : P0 48 Lossless Individual Deck tokens                                     [owner=0]
//   [128..167] : P0 40 Lossless Individual Relic tokens                                    [owner=0]
//   [168..215] : P1 48 Lossless Individual Deck tokens                                     [owner=1]
//   [216..255] : P1 40 Lossless Individual Relic tokens                                    [owner=1]
//
// Strictly P0 <-> P1 permutation-equivariant when paired with Relative Owner Attention Bias!

constexpr int COOP_NUM_PLAYERS     = 2;
constexpr int COOP_GLOBAL_TOKENS   = 3;   // 0=P0, 1=P1, 2=SharedCtx
constexpr int COOP_POOLED_SLOTS    = 10;  // 5 for P0 + 5 for P1
constexpr int COOP_MAX_ACTIVE      = 67;  // Zero truncation for 6 enemies + 2x10 hand + 2x5 potions + 31 offers/map
constexpr int COOP_BASE_SEQ_LEN    = COOP_GLOBAL_TOKENS + COOP_POOLED_SLOTS + COOP_MAX_ACTIVE; // 80
constexpr int COOP_FULL_SEQ_LEN    = COOP_BASE_SEQ_LEN + 2 * (OBS_MAX_DECK_BAG + OBS_MAX_RELIC_BAG); // 256
constexpr int COOP_MAX_CANDS       = 128; // Union of P0 + P1 legal candidates (interleaved combat & joint rest!)
constexpr int COOP_CAND_F          = 32;  // 0..15 legacy 1P cand_feats + 16..24 exact 2P per-slot enemy debuff/multiplier/hit-count ownership
constexpr int COOP_PLAYER_CTX_F    = 8;   // Per-player 2P status features (symmetrically attached to tok[0]/tok[1])
constexpr int COOP_SHARED_CTX_F    = 8;   // Strictly P0<->P1 symmetric shared 2P context features (attached to tok[2])
constexpr int COOP_CAND_SEM_VOCAB  = 44;  // 0..35 legacy + 36..40 2P semantics (padded to 44)
constexpr int COOP_PRIV_MAX_TOKENS = 32;  // 16 per player / shared upcoming encounters

enum CoopOwnerId : uint8_t {
    COOP_OWNER_P0     = 0,
    COOP_OWNER_P1     = 1,
    COOP_OWNER_SHARED = 2,
};

enum CoopCandSemExt : int32_t {
    CSEM_PLAY_CARD_ALLY    = 36, // Play AnyAlly card targeting partner (cand_dst = tok[ally])
    CSEM_USE_POTION_ALLY   = 37, // Use AnyPlayer potion targeting partner (cand_dst = tok[ally])
    CSEM_REST_MEND         = 38, // Rest Site Mend targeting partner (cand_dst = tok[ally])
    CSEM_TREASURE_2P_ALLOC = 39, // 2P Treasure 2-relic joint allocation
    CSEM_SHARED_EVENT_OPT  = 40, // 2P Shared Event unanimous option
};

} // namespace sts2
