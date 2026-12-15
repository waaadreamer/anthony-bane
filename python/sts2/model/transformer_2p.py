"""
STSN-2P: Unified Single-Model Centralized 2-Player Co-op Transformer (T=256, M=128).

Key Architectural Properties:
  1. Single Centralized Policy Controlling BOTH Players with Arbitrary Interleaving:
     - Scores the joint candidate union (P0 legal acts U P1 legal acts) in ONE softmax.
     - No `Yield` action needed; 2L Joint Candidate Self-Attention reasons over cross-player turn order.
  2. Exact Mathematical P0 <-> P1 Permutation Equivariance:
     - Zero positional embeddings; both players share `global_enc`, `power_enc`, `pool_*`, `deck_*`, `relic_*`.
     - Relative Owner Attention Bias `B[layer, head, rel in {SAME, OTHER, SHARED}]` is strictly invariant to
       swapping P0 <-> P1.
     - Per-player `aux_hp_head` predicts `(hp0/max0, hp1/max1)` symmetrically from `[q_val_combat, x_tok[k], priv]`.
  3. 100% Lossless Warm-Start from 1P SOTA STSN v26 (135M) Weights:
     - Loads all 15L backbone + 2L candidate decoder + embedding/power/value weights verbatim.
     - Gentle isolation init (Option 2.A): early backbone layers init `OTHER_PLAYER = -3.0` (late `0.0`),
       candidate CA layer 0 init `OTHER_PLAYER = -2.0`, new 2P residual projections zero-initialized.
"""
from __future__ import annotations

import math
from dataclasses import dataclass
from pathlib import Path
from typing import Any

import torch
import torch.nn as nn
import torch.nn.functional as F
import torch.utils.checkpoint as _ckpt

from sts2.model.layers import (
    CandidateJointDecoderBlock,
    MultiQueryCrossAttnPool,
    RMSNormPreLNBlock,
    build_rel_owner_k_tail,
)
from sts2.model.transformer import PowerAttachmentEncoder, SharedEmbPrivSummaryEncoder


@dataclass
class E2Ev4CoopModelConfig:
    global_f: int = 160
    relic_bits: int = 208
    player_ctx_f: int = 8
    shared_ctx_f: int = 8
    global_tokens: int = 3       # 0=P0, 1=P1, 2=SharedCtx
    pooled_slots_per_player: int = 5
    max_active: int = 67
    token_f: int = 24
    max_deck_bag: int = 48
    max_relic_bag: int = 40
    max_powers: int = 20
    max_enemies: int = 6
    power_vocab: int = 320
    max_cands: int = 128
    cand_f: int = 32
    entity_vocab: int = 1408
    token_type_vocab: int = 16
    cand_sem_vocab: int = 44     # 0..35 legacy + 36..40 2P semantics
    priv_global_f: int = 32
    priv_max_tokens: int = 32
    priv_tok_f: int = 12
    priv_type_vocab: int = 8

    d_model: int = 768
    n_layers: int = 15
    n_heads: int = 12
    d_ff: int = 2048
    d_sem: int = 96
    d_priv: int = 256
    cand_decoder_layers: int = 2
    dropout: float = 0.0
    qk_norm: bool = True

    mile_bins: int = 41
    mile_min: float = -1.0
    mile_max: float = 8.0
    combat_bins: int = 41
    combat_min: float = -2.0
    combat_max: float = 2.0

    use_priv_critic: bool = True
    use_power_attach: bool = True
    use_aux_hp: bool = True

    # Option 2.A: gentle early-layer cross-player isolation for smooth warm-start from 1P SOTA
    other_player_init_bias_early: float = -3.0
    other_player_init_bias_cand_ca0: float = -2.0
    grad_ckpt: bool = False

    @classmethod
    def from_preset(cls, preset: str) -> "E2Ev4CoopModelConfig":
        p = preset.lower().strip()
        if p in ("coop_tiny", "tiny", "smoke"):
            return cls(d_model=128, n_layers=2, n_heads=4, d_ff=288, d_sem=32, d_priv=64, cand_decoder_layers=1)
        if p in ("coop_d256", "d256"):
            return cls(d_model=256, n_layers=6, n_heads=4, d_ff=576, d_sem=64, d_priv=128, cand_decoder_layers=2)
        if p in ("coop_135m", "v4_135m", "v4_large", "v4"):
            return cls(d_model=768, n_layers=15, n_heads=12, d_ff=2048, d_sem=96, d_priv=256, cand_decoder_layers=2)
        if p in ("coop_280m", "v4_280m"):
            return cls(d_model=1024, n_layers=20, n_heads=16, d_ff=2730, d_sem=128, d_priv=256, cand_decoder_layers=3)
        raise ValueError(f"Unknown STSN-2P preset: {preset!r}")


def _build_rel_owner_matrix(q_owners: torch.Tensor, k_owners: torch.Tensor) -> torch.Tensor:
    """
    Compute exact P0 <-> P1 permutation-invariant relation IDs in {0=SAME_PLAYER, 1=OTHER_PLAYER, 2=WITH_SHARED}:
      q_owners: (B, Q) int64 in {0, 1, 2}
      k_owners: (B, K) int64 in {0, 1, 2}
    Returns (B, Q, K) int64.
    """
    q = q_owners.unsqueeze(-1)  # (B, Q, 1)
    k = k_owners.unsqueeze(-2)  # (B, 1, K)
    is_shared = q.eq(2) | k.eq(2)
    same_p = q.eq(k)
    rel = torch.where(is_shared, torch.full_like(q.expand(-1, -1, k.shape[-1]), 2), torch.where(same_p, 0, 1))
    return rel


def _build_additive_attn_mask(
    key_valid: torch.Tensor,         # (B, K) bool
    rel_idx: torch.Tensor,           # (B, Q, K) int64 in {0, 1, 2}
    rel_bias_h3: torch.Tensor,       # (H, 3) float
    dtype: torch.dtype,
) -> torch.Tensor:
    """Combine boolean key mask + per-head relative-owner bias into (B, H, Q, K) float SDPA mask."""
    # Gather per-head bias: rel_bias_h3.T is (3, H) -> index by rel_idx (B, Q, K) -> (B, Q, K, H) -> permute (B, H, Q, K)
    bias = F.embedding(rel_idx, rel_bias_h3.transpose(0, 1).to(dtype)).permute(0, 3, 1, 2)
    neg_inf = torch.tensor(-1e4, dtype=dtype, device=bias.device)
    return bias.masked_fill(~key_valid[:, None, None, :], neg_inf)


class E2Ev4CoopTransformer(nn.Module):
    def __init__(self, cfg: E2Ev4CoopModelConfig) -> None:
        super().__init__()
        self.cfg = cfg
        d = cfg.d_model

        # 1. Shared 1P-compatible Global + Relic Stem (applied identically to P0 and P1!)
        self.global_enc = nn.Sequential(
            nn.Linear(cfg.global_f + cfg.relic_bits, d * 2),
            nn.RMSNorm(d * 2, eps=1e-6),
            nn.SiLU(),
            nn.Linear(d * 2, d * 2),  # emits (g0_self, g1_ctx) matching 1P v4 checkpoint shape!
        )
        self.global_norm = nn.RMSNorm(d, eps=1e-6)
        # Zero-init 2P context residual projections (strictly equivariant!)
        self.player_2p_proj = nn.Linear(cfg.player_ctx_f, d)
        self.shared_2p_proj = nn.Linear(cfg.shared_ctx_f, d)

        # 2. Shared Entity / Type / Active Feature embeddings (100% shape-identical to 1P v4!)
        self.entity_emb = nn.Embedding(cfg.entity_vocab, d, padding_idx=0)
        self.type_emb = nn.Embedding(cfg.token_type_vocab, d, padding_idx=0)
        self.feat_enc = nn.Sequential(
            nn.Linear(cfg.token_f, d),
            nn.RMSNorm(d, eps=1e-6),
            nn.SiLU(),
            nn.Linear(d, d),
        )
        self.token_norm = nn.RMSNorm(d, eps=1e-6)

        # 3. Shared Pooled Bag + Lossless Individual Deck/Relic Tokenizers (applied identically to P0 and P1!)
        self.deck_upg_emb = nn.Embedding(2, d)
        self.deck_ench_emb = nn.Embedding(24, d, padding_idx=0)
        self.pool_slot_emb = nn.Embedding(cfg.pooled_slots_per_player, d)
        self.pool_count_proj = nn.Linear(1, d)
        self.pool_norm = nn.RMSNorm(d, eps=1e-6)

        self.deck_pile_proj = nn.Linear(6, d, bias=False)
        self.deck_tok_emb = nn.Parameter(torch.randn(1, 1, d) * 0.02)
        self.deck_tok_norm = nn.RMSNorm(d, eps=1e-6)
        self.relic_tok_emb = nn.Parameter(torch.randn(1, 1, d) * 0.02)
        self.relic_tok_norm = nn.RMSNorm(d, eps=1e-6)

        # 4. Shared 304 PowerId Attachment Encoder
        self.power_enc = PowerAttachmentEncoder(cfg.power_vocab, d) if cfg.use_power_attach else None

        # 5. 15L Entity Transformer Backbone (100% weight-compatible w/ 1P v4!) + Relative Owner Attention Bias
        self.blocks = nn.ModuleList(
            [RMSNormPreLNBlock(d, cfg.n_heads, cfg.d_ff, cfg.dropout, qk_norm=cfg.qk_norm) for _ in range(cfg.n_layers)]
        )
        self.backbone_rel_bias = nn.Parameter(torch.zeros(cfg.n_layers, cfg.n_heads, 3))
        self.final_norm = nn.RMSNorm(d, eps=1e-6)

        # 6. Multi-Query Cross-Attention Pooling (5 learned queries)
        self.mq_pool = MultiQueryCrossAttnPool(n_queries=5, d_model=d, n_heads=cfg.n_heads)

        # 7. Joint Candidate Action Decoder (100% weight-compatible w/ 1P v4 + zero-init owner projection + rel bias!)
        self.cand_sem_emb = nn.Embedding(cfg.cand_sem_vocab, cfg.d_sem, padding_idx=0)
        self.cand_in_g = nn.Linear(d, d, bias=False)
        self.cand_in_s = nn.Linear(d, d, bias=False)
        self.cand_in_d = nn.Linear(d, d, bias=False)
        self.cand_in_t = nn.Linear(cfg.d_sem + cfg.cand_f, d)
        self.cand_in_owner = nn.Linear(d, d, bias=False)  # zero-init: tells candidate which player owns it
        self.cand_in_norm = nn.RMSNorm(d, eps=1e-6)
        self.cand_blocks = nn.ModuleList(
            [
                CandidateJointDecoderBlock(d, cfg.n_heads, cfg.d_ff, cfg.dropout, qk_norm=cfg.qk_norm)
                for _ in range(cfg.cand_decoder_layers)
            ]
        )
        self.cand_sa_rel_bias = nn.Parameter(torch.zeros(cfg.cand_decoder_layers, cfg.n_heads, 3))
        self.cand_ca_rel_bias = nn.Parameter(torch.zeros(cfg.cand_decoder_layers, cfg.n_heads, 3))
        self.cand_out_norm = nn.RMSNorm(d, eps=1e-6)
        self.cand_combat_out = nn.Linear(d, 1)
        self.cand_macro_out = nn.Linear(d, 1)

        # 8. 1-Bit Privileged Critic + Value Heads + Symmetric Per-Player Aux HP Head
        if cfg.use_priv_critic:
            self.priv_enc = SharedEmbPrivSummaryEncoder(
                d_model=d,
                d_priv=cfg.d_priv,
                priv_global_f=cfg.priv_global_f,
                priv_tok_f=cfg.priv_tok_f,
                priv_type_vocab=cfg.priv_type_vocab,
            )
            v_in = 2 * d + cfg.d_priv + 1
        else:
            self.priv_enc = None
            v_in = 2 * d

        self.v_win_head = nn.Sequential(nn.Linear(v_in, d), nn.RMSNorm(d, eps=1e-6), nn.SiLU(), nn.Linear(d, 1))
        self.v_mile_head = nn.Sequential(nn.Linear(v_in, d), nn.RMSNorm(d, eps=1e-6), nn.SiLU(), nn.Linear(d, cfg.mile_bins))
        self.v_combat_head = nn.Sequential(nn.Linear(v_in, d), nn.RMSNorm(d, eps=1e-6), nn.SiLU(), nn.Linear(d, cfg.combat_bins))
        # Equivariant per-player aux HP head: applied identically to tok[0] (P0) and tok[1] (P1)
        self.aux_hp_head = (
            nn.Sequential(nn.Linear(v_in, d // 2), nn.RMSNorm(d // 2, eps=1e-6), nn.SiLU(), nn.Linear(d // 2, 1))
            if cfg.use_aux_hp
            else None
        )

        self.register_buffer("mile_support", torch.linspace(cfg.mile_min, cfg.mile_max, cfg.mile_bins), persistent=False)
        self.register_buffer("combat_support", torch.linspace(cfg.combat_min, cfg.combat_max, cfg.combat_bins), persistent=False)
        self._init_weights()

    def _init_weights(self) -> None:
        nn.init.normal_(self.entity_emb.weight, std=0.02)
        nn.init.normal_(self.type_emb.weight, std=0.02)
        nn.init.normal_(self.cand_sem_emb.weight, std=0.02)
        nn.init.normal_(self.deck_upg_emb.weight, std=0.02)
        nn.init.normal_(self.deck_ench_emb.weight, std=0.02)
        nn.init.normal_(self.pool_slot_emb.weight, std=0.02)
        with torch.no_grad():
            self.entity_emb.weight[0].zero_()
            self.type_emb.weight[0].zero_()
            self.cand_sem_emb.weight[0].zero_()
            self.deck_ench_emb.weight[0].zero_()
        # Zero-init all 2P residual adapters so warm-start begins smoothly
        nn.init.zeros_(self.player_2p_proj.weight)
        nn.init.zeros_(self.player_2p_proj.bias)
        nn.init.zeros_(self.shared_2p_proj.weight)
        nn.init.zeros_(self.shared_2p_proj.bias)
        nn.init.zeros_(self.cand_in_owner.weight)
        # Option 2.A: gentle early-layer isolation for OTHER_PLAYER attention (rel == 1)
        with torch.no_grad():
            self.backbone_rel_bias.zero_()
            early_n = max(1, self.cfg.n_layers // 2)
            self.backbone_rel_bias[:early_n, :, 1] = float(self.cfg.other_player_init_bias_early)
            self.cand_sa_rel_bias.zero_()
            self.cand_ca_rel_bias.zero_()
            if self.cfg.cand_decoder_layers > 0:
                self.cand_ca_rel_bias[0, :, 1] = float(self.cfg.other_player_init_bias_cand_ca0)
        nn.init.orthogonal_(self.cand_combat_out.weight, gain=0.01)
        nn.init.zeros_(self.cand_combat_out.bias)
        nn.init.orthogonal_(self.cand_macro_out.weight, gain=0.01)
        nn.init.zeros_(self.cand_macro_out.bias)
        nn.init.orthogonal_(self.v_win_head[-1].weight, gain=0.1)
        nn.init.zeros_(self.v_win_head[-1].bias)
        nn.init.orthogonal_(self.v_mile_head[-1].weight, gain=0.05)
        nn.init.zeros_(self.v_mile_head[-1].bias)
        nn.init.orthogonal_(self.v_combat_head[-1].weight, gain=0.05)
        nn.init.zeros_(self.v_combat_head[-1].bias)
        if self.aux_hp_head is not None:
            nn.init.orthogonal_(self.aux_hp_head[-1].weight, gain=0.1)
            nn.init.zeros_(self.aux_hp_head[-1].bias)

    def load_from_1p_sota(self, ckpt_path: str | Path) -> dict[str, Any]:
        """
        100% lossless warm-start from any 1P E2Ev3/v4 (`v4_135m` / STSN v26) PyTorch checkpoint!
        Preserves all 135M backbone/embedding/decoder/value weights and leaves 2P adapters at Option 2.A init.
        """
        raw = torch.load(str(ckpt_path), map_location="cpu", weights_only=False)
        src_sd = raw.get("model", raw.get("state_dict", raw)) if isinstance(raw, dict) else raw
        # Strip torch.compile / DDP prefixes cleanly
        clean_src: dict[str, torch.Tensor] = {}
        for k, v in src_sd.items():
            ck = k.replace("_orig_mod.", "").replace("module.", "")
            clean_src[ck] = v

        dst_sd = self.state_dict()
        loaded: list[str] = []
        partial: list[str] = []
        skipped: list[str] = []
        with torch.no_grad():
            for k, dst_t in dst_sd.items():
                if k not in clean_src:
                    skipped.append(k)
                    continue
                src_t = clean_src[k]
                if src_t.shape == dst_t.shape:
                    dst_t.copy_(src_t.to(dst_t.dtype))
                    loaded.append(k)
                elif k == "cand_sem_emb.weight" and src_t.shape[1] == dst_t.shape[1] and src_t.shape[0] <= dst_t.shape[0]:
                    dst_t[: src_t.shape[0]].copy_(src_t.to(dst_t.dtype))
                    dst_t[src_t.shape[0] :].zero_()
                    partial.append(f"{k}:{tuple(src_t.shape)}->{tuple(dst_t.shape)}")
                elif k == "cand_in_t.weight" and src_t.shape[0] == dst_t.shape[0] and src_t.shape[1] <= dst_t.shape[1]:
                    dst_t[:, : src_t.shape[1]].copy_(src_t.to(dst_t.dtype))
                    dst_t[:, src_t.shape[1] :].zero_()
                    partial.append(f"{k}:{tuple(src_t.shape)}->{tuple(dst_t.shape)}")
                else:
                    skipped.append(f"{k}(shape {tuple(src_t.shape)}!={tuple(dst_t.shape)})")
        return {"loaded": len(loaded), "partial": partial, "new_2p_params": skipped}

    def get_2p_adapter_parameters(self, include_heads: bool = True) -> list[nn.Parameter]:
        """Return newly-added 2P adapter parameters (and optionally policy/value heads) for Stage-0 warmup."""
        adapter_names = {
            "player_2p_proj.weight", "player_2p_proj.bias",
            "shared_2p_proj.weight", "shared_2p_proj.bias",
            "cand_in_owner.weight",
            "cand_in_t.weight", "cand_in_t.bias",
            "backbone_rel_bias", "cand_sa_rel_bias", "cand_ca_rel_bias",
            "cand_sem_emb.weight",
        }
        head_prefixes = ("cand_combat_out.", "cand_macro_out.", "v_win_head.", "v_mile_head.", "v_combat_head.", "aux_hp_head.")
        out: list[nn.Parameter] = []
        for n, p in self.named_parameters():
            cn = n.replace("_orig_mod.", "").replace("module.", "")
            if cn in adapter_names or (include_heads and cn.startswith(head_prefixes)):
                out.append(p)
        return out

    def forward(
        self,
        globals_2p: torch.Tensor,        # (B, 2, 160)
        relic_bits_2p: torch.Tensor,     # (B, 2, 208)
        player_2p_ctx: torch.Tensor,     # (B, 2, 8)
        shared_2p_ctx: torch.Tensor,     # (B, 8)
        act_types: torch.Tensor,         # (B, 67)
        act_eids: torch.Tensor,          # (B, 67)
        act_feats: torch.Tensor,         # (B, 67, 24)
        act_owners: torch.Tensor,        # (B, 67) in {0, 1, 2}
        deck_eids_2p: torch.Tensor,      # (B, 2, 48)
        deck_counts_2p: torch.Tensor,    # (B, 2, 48, 3)
        deck_meta_2p: torch.Tensor,      # (B, 2, 48, 2)
        relic_eids_2p: torch.Tensor,     # (B, 2, 40)
        p_pwr_ids_2p: torch.Tensor,      # (B, 2, 20)
        p_pwr_amts_2p: torch.Tensor,     # (B, 2, 20)
        e_pwr_tok: torch.Tensor,         # (B, 6)
        e_pwr_ids: torch.Tensor,         # (B, 6, 20)
        e_pwr_amts: torch.Tensor,        # (B, 6, 20)
        cand_mask: torch.Tensor,         # (B, 128)
        cand_src_tok: torch.Tensor,      # (B, 128) in [0..79]
        cand_dst_tok: torch.Tensor,      # (B, 128) in [0..79]
        cand_sem_type: torch.Tensor,     # (B, 128) in [0..43]
        cand_feats: torch.Tensor,        # (B, 128, 32)
        cand_owners: torch.Tensor,       # (B, 128) in {0, 1, 2}
        is_macro: torch.Tensor,          # (B,)
        priv_globals: torch.Tensor | None = None,
        priv_tok_types: torch.Tensor | None = None,
        priv_tok_eids: torch.Tensor | None = None,
        priv_tok_feats: torch.Tensor | None = None,
        has_priv: torch.Tensor | None = None,
    ) -> tuple[torch.Tensor, torch.Tensor, torch.Tensor, torch.Tensor, torch.Tensor]:
        B = globals_2p.shape[0]
        d = self.cfg.d_model
        cfg = self.cfg
        dev = globals_2p.device

        # 1. Shared Global + Relic Stem applied identically to P0 & P1 -> (B, 3, d): [tok_P0, tok_P1, tok_SharedCtx]
        g_in = torch.cat([globals_2p, relic_bits_2p.to(globals_2p.dtype)], dim=-1)  # (B, 2, 368)
        g_pair = self.global_enc(g_in).view(B, 2, 2, d)  # (B, 2, [g0, g1], d)
        dtype = g_pair.dtype
        g0_pair = g_pair[:, :, 0, :] + self.player_2p_proj(player_2p_ctx.to(dtype))  # (B, 2, d)
        g1_shared = 0.5 * (g_pair[:, 0, 1, :] + g_pair[:, 1, 1, :]) + self.shared_2p_proj(shared_2p_ctx.to(dtype))

        # 2. Full 304 PowerId Attachment (P0 -> tok[0], P1 -> tok[1], Enemies -> active enemy tokens)
        if self.power_enc is not None:
            all_pwr_ids = torch.cat([p_pwr_ids_2p, e_pwr_ids], dim=1)    # (B, 2 + 6, 20)
            all_pwr_amts = torch.cat([p_pwr_amts_2p, e_pwr_amts], dim=1)
            all_pwr_vec = self.power_enc(all_pwr_ids, all_pwr_amts, dtype)
            p_pwr_vec = all_pwr_vec[:, :2]                                # (B, 2, d)
            e_pwr_vec = all_pwr_vec[:, 2:]                                # (B, 6, d)
            g0_normed = self.global_norm(g0_pair + p_pwr_vec)
            g1_normed = self.global_norm(g1_shared).unsqueeze(1)
            g_tokens = torch.cat([g0_normed, g1_normed], dim=1)           # (B, 3, d)

            e_valid = e_pwr_tok.lt(cfg.max_active).unsqueeze(-1).to(dtype)
            e_slot = e_pwr_tok.long().clamp(0, cfg.max_active - 1)
            act_pwr_add = torch.zeros((B, cfg.max_active, d), dtype=dtype, device=dev)
            act_pwr_add.scatter_add_(1, e_slot.unsqueeze(-1).expand(-1, -1, d), (e_pwr_vec * e_valid).to(dtype))
        else:
            g_tokens = torch.cat([self.global_norm(g0_pair), self.global_norm(g1_shared).unsqueeze(1)], dim=1)
            act_pwr_add = None

        # 3. Coalesced Shared Entity Embedding Lookup for P0/P1 Decks + Relics + 67 Active Entities
        n_d = cfg.max_deck_bag
        n_r = cfg.max_relic_bag
        n_a = cfg.max_active
        flat_d_eids = deck_eids_2p.reshape(B, 2 * n_d)
        flat_r_eids = relic_eids_2p.reshape(B, 2 * n_r)
        all_eids = torch.cat([flat_d_eids, flat_r_eids, act_eids], dim=1).to(torch.int32).clamp(0, cfg.entity_vocab - 1)
        d_ent_flat, r_ent_flat, act_ent = self.entity_emb(all_eids).to(dtype).split((2 * n_d, 2 * n_r, n_a), dim=1)

        # 4. Per-player Pooled Bag Slots (2 x 5 = 10) + Lossless Deck (2 x 48) + Lossless Relic (2 x 40)
        d_ent = d_ent_flat.view(B, 2, n_d, d)
        r_ent = r_ent_flat.view(B, 2, n_r, d)
        d_upg = self.deck_upg_emb(deck_meta_2p[:, :, :, 0].to(torch.int32).clamp(0, 1)).to(dtype)
        d_enc = self.deck_ench_emb(deck_meta_2p[:, :, :, 1].to(torch.int32).clamp(0, 23)).to(dtype)
        d_tok = d_ent + d_upg + d_enc  # (B, 2, 48, d)

        in_cbt_f = is_macro.eq(0).float().view(B, 1, 1)
        c0 = deck_counts_2p[:, :, :, 0].float()
        c1 = deck_counts_2p[:, :, :, 1].float()
        c2 = deck_counts_2p[:, :, :, 2].float()
        w_draw = c0 * in_cbt_f
        w_disc = c1 * in_cbt_f
        w_exh = c2 * in_cbt_f
        w_full = c0 + c1 + c2  # (B, 2, 48)

        w_deck = torch.stack([w_draw, w_disc, w_exh, w_full], dim=2)  # (B, 2, 4, 48)
        w_deck_sum = w_deck.sum(dim=-1, keepdim=True)                  # (B, 2, 4, 1)
        deck_pooled = torch.matmul((w_deck / w_deck_sum.clamp(min=1e-6)).to(dtype), d_tok)  # (B, 2, 4, d)

        r_valid = relic_eids_2p.ne(0).float()                          # (B, 2, 40)
        r_sum = r_valid.sum(dim=-1, keepdim=True)                      # (B, 2, 1)
        relic_pooled = torch.matmul((r_valid / r_sum.clamp(min=1e-6)).unsqueeze(2).to(dtype), r_ent)  # (B, 2, 1, d)

        pooled = torch.cat([deck_pooled, relic_pooled], dim=2)         # (B, 2, 5, d)
        w_sum_all = torch.cat([w_deck_sum, r_sum.unsqueeze(-1)], dim=2)
        slot_emb = self.pool_slot_emb.weight.to(dtype).view(1, 1, 5, d)
        cnt_emb = self.pool_count_proj(torch.log1p(w_sum_all).to(dtype))
        pool_tokens = self.pool_norm(pooled + slot_emb + cnt_emb).reshape(B, 10, d)
        pool_valid = w_sum_all.squeeze(-1).gt(0.5).reshape(B, 10)

        d_pile_f = torch.stack(
            [
                torch.log1p(w_draw),
                torch.log1p(w_disc),
                torch.log1p(w_exh),
                torch.log1p(w_full),
                w_draw / (w_full + 1e-4),
                in_cbt_f.expand_as(w_full),
            ],
            dim=-1,
        ).to(dtype)  # (B, 2, 48, 6)
        deck_tokens = self.deck_tok_norm(d_tok + self.deck_pile_proj(d_pile_f) + self.deck_tok_emb.to(dtype).unsqueeze(1))
        deck_valid = w_full.gt(0.5)  # (B, 2, 48)
        relic_tokens = self.relic_tok_norm(r_ent + self.relic_tok_emb.to(dtype).unsqueeze(1))
        relic_valid = relic_eids_2p.ne(0)  # (B, 2, 40)

        # 5. 67 Active Entity Tokens
        tt_i32 = act_types.to(torch.int32)
        act_typ = self.type_emb(tt_i32.clamp(0, cfg.token_type_vocab - 1)).to(dtype)
        act_ft = self.feat_enc(act_feats.to(dtype))
        act_sum = act_ent + act_typ + act_ft
        if act_pwr_add is not None:
            act_sum = act_sum + act_pwr_add
        act_tokens = self.token_norm(act_sum)
        act_valid = tt_i32.ne(0)

        # Assemble Full T=256 Sequence + Exact Owner Map (B, 256) in {0, 1, 2}
        # [0=P0, 1=P1, 2=Shared] + [3..7=P0_pool, 8..12=P1_pool] + [13..79=Active] +
        # [80..127=P0_deck, 128..167=P0_relic] + [168..215=P1_deck, 216..255=P1_relic]
        x = torch.cat(
            [
                g_tokens,
                pool_tokens,
                act_tokens,
                deck_tokens[:, 0],
                relic_tokens[:, 0],
                deck_tokens[:, 1],
                relic_tokens[:, 1],
            ],
            dim=1,
        )  # (B, 256, d)
        valid_g = torch.ones((B, 3), dtype=torch.bool, device=dev)
        valid = torch.cat(
            [
                valid_g,
                pool_valid,
                act_valid,
                deck_valid[:, 0],
                relic_valid[:, 0],
                deck_valid[:, 1],
                relic_valid[:, 1],
            ],
            dim=1,
        )  # (B, 256)

        o0 = torch.zeros((B, 1), dtype=torch.long, device=dev)
        o1 = torch.ones((B, 1), dtype=torch.long, device=dev)
        o2 = torch.full((B, 1), 2, dtype=torch.long, device=dev)
        seq_owners = torch.cat(
            [
                o0, o1, o2,
                o0.expand(B, 5), o1.expand(B, 5),
                act_owners.long().clamp(0, 2),
                o0.expand(B, n_d + n_r),
                o1.expand(B, n_d + n_r),
            ],
            dim=1,
        )  # (B, 256)

        # 6. 15L Entity Transformer Backbone with FlashAttention-native Relative Owner SDPA (ZERO float attn_mask!)
        seq_k_tail = build_rel_owner_k_tail(seq_owners, valid, dtype)  # (B, 1, 256, 8)
        use_ckpt = bool(self.cfg.grad_ckpt and self.training and x.requires_grad)
        for li, blk in enumerate(self.blocks):
            rel_ctx = (seq_owners, seq_k_tail, self.backbone_rel_bias[li])
            if use_ckpt:
                x = _ckpt.checkpoint(blk, x, None, rel_ctx, use_reentrant=False)
            else:
                x = blk(x, rel_owner_ctx=rel_ctx)
        x = self.final_norm(x)

        # 7. Multi-Query Cross-Attention Pooling (strictly permutation-invariant across P0 <-> P1!)
        bool_valid_mask = valid[:, None, None, :]
        q_out = self.mq_pool(x, bool_valid_mask)  # (B, 5, d)
        q_combat, q_macro, q_val_win, q_val_mile, q_val_combat = q_out.unbind(dim=1)

        # 8. Unified Joint Candidate Action Decoder (M = 128, P0 U P1 interleaved!)
        base_seq_len = cfg.global_tokens + 2 * cfg.pooled_slots_per_player + cfg.max_active  # 80
        x_base = x[:, :base_seq_len]
        src_idx = cand_src_tok.long().clamp(0, base_seq_len - 1).unsqueeze(-1).expand(-1, -1, d)
        dst_idx = cand_dst_tok.long().clamp(0, base_seq_len - 1).unsqueeze(-1).expand(-1, -1, d)
        own_idx = cand_owners.long().clamp(0, 2).unsqueeze(-1).expand(-1, -1, d)  # 0->tok[0], 1->tok[1], 2->tok[2]

        e_sem = self.cand_sem_emb(cand_sem_type.to(torch.int32).clamp(0, cfg.cand_sem_vocab - 1)).to(dtype)
        macro_bool = is_macro.ne(0)
        g_pol = torch.where(macro_bool.unsqueeze(-1), q_macro, q_combat)
        ptr_tail = torch.cat([e_sem, cand_feats.to(dtype)], dim=-1)

        c_h = self.cand_in_norm(
            self.cand_in_g(g_pol).unsqueeze(1)
            + self.cand_in_s(x_base).gather(1, src_idx)
            + self.cand_in_d(x_base).gather(1, dst_idx)
            + self.cand_in_owner(x_base[:, :3]).gather(1, own_idx)
            + self.cand_in_t(ptr_tail)
        )

        cm_bool = cand_mask.ne(0)
        any_c = cm_bool.any(dim=-1, keepdim=True)
        safe_cm = cm_bool.clone()
        safe_cm[:, 0] = safe_cm[:, 0] | (~any_c.squeeze(-1))
        c_valid_f = cm_bool.unsqueeze(-1).to(dtype)
        c_h = c_h * c_valid_f

        c_owners_l = cand_owners.long().clamp(0, 2)
        cand_k_tail = build_rel_owner_k_tail(c_owners_l, safe_cm, dtype)  # (B, 1, 128, 8)
        for cli, cblk in enumerate(self.cand_blocks):
            sa_ctx = (c_owners_l, cand_k_tail, self.cand_sa_rel_bias[cli])
            ca_ctx = (c_owners_l, seq_k_tail, self.cand_ca_rel_bias[cli])
            c_h = cblk(c_h, x, None, None, c_valid_f, sa_rel_ctx=sa_ctx, ca_rel_ctx=ca_ctx)

        c_out = self.cand_out_norm(c_h)
        logits_cbt = self.cand_combat_out(c_out).squeeze(-1)
        logits_mac = self.cand_macro_out(c_out).squeeze(-1)
        logits = torch.where(macro_bool.unsqueeze(-1), logits_mac, logits_cbt).float()
        logits = logits.masked_fill(~cm_bool, -1e9)

        # 9. Symmetric Value Heads & Equivariant Per-Player Aux HP Head
        # Symmetric team summary token = 0.5*(tok[0] + tok[1]) -> 100% invariant to P0 <-> P1 swap!
        team_self = 0.5 * (x[:, 0] + x[:, 1])
        if self.priv_enc is not None:
            if priv_globals is not None and priv_tok_types is not None and priv_tok_eids is not None and priv_tok_feats is not None:
                h_pub = 0.5 * (q_val_win + q_val_combat)
                p_vec = self.priv_enc(self.entity_emb, h_pub, priv_globals, priv_tok_types, priv_tok_eids, priv_tok_feats)
                # Strict No-S/L default (matches 1P transformer.py:648): default hp_flag=0 when has_priv is None!
                hp_flag = (
                    has_priv.to(dtype).view(B, 1)
                    if has_priv is not None
                    else torch.zeros((B, 1), dtype=dtype, device=dev)
                )
                p_vec = p_vec * hp_flag
            else:
                p_vec = torch.zeros((B, cfg.d_priv), dtype=dtype, device=dev)
                hp_flag = torch.zeros((B, 1), dtype=dtype, device=dev)
            v_win_in = torch.cat([q_val_win, team_self, p_vec, hp_flag], dim=-1)
            v_mile_in = torch.cat([q_val_mile, team_self, p_vec, hp_flag], dim=-1)
            v_cbt_in = torch.cat([q_val_combat, team_self, p_vec, hp_flag], dim=-1)
            # Per-player aux HP inputs: strictly equivariant (tok[0] for P0, tok[1] for P1)
            aux_in_0 = torch.cat([q_val_combat, x[:, 0], p_vec, hp_flag], dim=-1)
            aux_in_1 = torch.cat([q_val_combat, x[:, 1], p_vec, hp_flag], dim=-1)
        else:
            v_win_in = torch.cat([q_val_win, team_self], dim=-1)
            v_mile_in = torch.cat([q_val_mile, team_self], dim=-1)
            v_cbt_in = torch.cat([q_val_combat, team_self], dim=-1)
            aux_in_0 = torch.cat([q_val_combat, x[:, 0]], dim=-1)
            aux_in_1 = torch.cat([q_val_combat, x[:, 1]], dim=-1)

        v_win_logit = self.v_win_head(v_win_in).squeeze(-1).float()
        v_mile_logits = self.v_mile_head(v_mile_in).float()
        v_combat_logits = self.v_combat_head(v_cbt_in).float()
        if self.aux_hp_head is not None:
            aux_hp_logits = torch.cat(
                [self.aux_hp_head(aux_in_0).float(), self.aux_hp_head(aux_in_1).float()], dim=-1
            )  # (B, 2) -> [hp0_logit, hp1_logit]
        else:
            aux_hp_logits = torch.zeros((B, 2), dtype=torch.float32, device=dev)

        return logits, v_win_logit, v_mile_logits, v_combat_logits, aux_hp_logits

    def predict_values(
        self,
        v_win_logit: torch.Tensor,
        v_mile_logits: torch.Tensor,
        v_combat_logits: torch.Tensor,
    ) -> tuple[torch.Tensor, torch.Tensor, torch.Tensor]:
        v_win = torch.sigmoid(v_win_logit.float())
        v_mile = (F.softmax(v_mile_logits.float(), dim=-1) * self.mile_support).sum(dim=-1)
        v_combat = (F.softmax(v_combat_logits.float(), dim=-1) * self.combat_support).sum(dim=-1)
        return v_win, v_mile, v_combat
