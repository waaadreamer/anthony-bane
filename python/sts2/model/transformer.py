"""
E2E v3 Native T=48 Avg-Pooled Entity Transformer for STS2 v0.114.0 (Ironclad A10, Strict No-S/L).

Key Architectural Features & Controlled Ablation Switches:
  1. Native T=48 Sequence (2 Global + 5 Avg-Pooled Bags [Draw, Discard, Exhaust, FullDeck, Relics] + 41 Active):
     - Zero runtime compaction / scatter_add pointer remapping (C++ emits native [0..47] indices!)
     - Scales cleanly across d=256 (6x256, 4h), d=384 (6x384, 6h), d=512 (6x512, 8h) — all head_dim=64!
  2. Full 304 PowerId Power-Entity Attachment (`use_power_attach`):
     - Sums learned FiLM-modulated (power_id, signed_amount) embeddings directly onto Player (g0) and all
       alive Enemy active tokens with ZERO extra sequence length and strict permutation equivariance!
  3. 1-Bit Privileged Critic (`use_priv_critic`):
     - Single value heads conditioned on `[h_pub, has_priv * priv_vec, has_priv]` with 50% Priv-Dropout.
     - Reuses backbone `entity_emb` inside `PrivSummaryEncoder` to prevent overfitting.
     - Policy NEVER sees privileged state; Eval/MCTS always sets `has_priv=0` -> 100% Strict No-S/L!
  4. Post-Combat HP Fraction Auxiliary Head (`use_aux_hp`):
     - Predicts exact post-combat `hp / max_hp` (0 on death) from combat states via BCEWithLogitsLoss.
  5. Controlled Feature Switches for Scientific Ablations:
     - `use_boss_preview`: toggles visibility of Current-Act Boss Preview token(s)
     - `use_pile_split`: toggles Draw / Discard / Exhaust split slots + globals[104:116] vs FullDeck-only bag
     - `use_conseq_1ply`: toggles 1-ply combat consequence features on candidates
     - `use_pos_equivariant`: toggles strict zero-PE equivariance vs learned slot positional embeddings
"""
from __future__ import annotations

import math
from dataclasses import dataclass
from pathlib import Path
from typing import Any

import torch
import torch.nn as nn
import torch.nn.functional as F

from sts2.env.schema import TOK_BOSS_PREVIEW
from sts2.model.layers import (
    CandidateJointDecoderBlock,
    MultiQueryCrossAttnPool,
    PointerScorerMLP,
    RMSNormPreLNBlock,
    twohot_ce_loss,
)


@dataclass
class E2Ev3ModelConfig:
    global_f: int = 160
    global_tokens: int = 2
    pooled_slots: int = 5
    max_active: int = 41
    token_f: int = 24
    relic_bits: int = 208
    max_deck_bag: int = 48
    max_relic_bag: int = 40
    max_powers: int = 20
    max_enemies: int = 6
    power_vocab: int = 320
    max_cands: int = 64
    cand_f: int = 16
    entity_vocab: int = 1408
    token_type_vocab: int = 16
    cand_sem_vocab: int = 36
    priv_global_f: int = 32
    priv_max_tokens: int = 16
    priv_tok_f: int = 12
    priv_type_vocab: int = 8

    d_model: int = 256
    n_layers: int = 6
    n_heads: int = 4
    d_ff: int = 576
    d_sem: int = 64
    d_priv: int = 128
    dropout: float = 0.0

    # TwoHot distributional value head supports
    mile_bins: int = 41
    mile_min: float = -1.0
    mile_max: float = 8.0
    combat_bins: int = 41
    combat_min: float = -2.0
    combat_max: float = 2.0

    # Controlled architectural ablation switches (all True = Full Enhanced v3)
    use_priv_critic: bool = True
    use_power_attach: bool = True
    use_aux_hp: bool = True
    use_boss_preview: bool = True
    use_pile_split: bool = True
    use_conseq_1ply: bool = True
    use_pos_equivariant: bool = True

    # E2E v4.0 Foundation Model switches (default False/0 -> 100% bit-exact v3 checkpoint compatibility!)
    use_full_entity_seq: bool = False  # True -> T=136 (append 48 individual deck tokens + 40 individual relic tokens!)
    cand_decoder_layers: int = 0       # >0 -> Joint Candidate Self-Attn + Cross-Attn Decoder replacing shallow MLP!
    qk_norm: bool = False              # True -> RMSNorm on Q & K per head for deep 15L-20L training stability!

    @classmethod
    def from_preset(cls, preset: str) -> "E2Ev3ModelConfig":
        p = preset.lower().strip()
        if p in ("tiny", "smoke"):
            return cls(d_model=128, n_layers=2, n_heads=4, d_ff=288, d_sem=32, d_priv=64)
        if p in ("v3_d256", "d256", "full_d256"):
            # 6 x 256, 4 heads (head_dim=64), ~6.5M params
            return cls(d_model=256, n_layers=6, n_heads=4, d_ff=576, d_sem=64, d_priv=128)
        if p in ("v3_d384", "d384", "full_d384"):
            # 6 x 384, 6 heads (head_dim=64), ~14.0M params
            return cls(d_model=384, n_layers=6, n_heads=6, d_ff=864, d_sem=64, d_priv=192)
        if p in ("v3_d512", "d512", "full_d512"):
            # 6 x 512, 8 heads (head_dim=64), ~24.2M params
            return cls(d_model=512, n_layers=6, n_heads=8, d_ff=1152, d_sem=64, d_priv=192)
        if p in ("v4_tiny", "v4_smoke"):
            return cls(
                d_model=128, n_layers=2, n_heads=4, d_ff=288, d_sem=32, d_priv=64,
                use_full_entity_seq=True, cand_decoder_layers=1, qk_norm=True,
            )
        if p in ("v4_135m", "v4_large", "v4"):
            # 15L x 768D (H=12, head_dim=64, d_ff=2048) + 2L Joint Candidate Decoder, T=136 -> ~135M params!
            return cls(
                d_model=768, n_layers=15, n_heads=12, d_ff=2048, d_sem=96, d_priv=256,
                use_full_entity_seq=True, cand_decoder_layers=2, qk_norm=True,
            )
        if p in ("v4_280m", "v4_xl"):
            # 20L x 1024D (H=16, head_dim=64, d_ff=2730) + 3L Joint Candidate Decoder, T=136 -> ~280M params!
            return cls(
                d_model=1024, n_layers=20, n_heads=16, d_ff=2730, d_sem=128, d_priv=256,
                use_full_entity_seq=True, cand_decoder_layers=3, qk_norm=True,
            )
        if p in ("baseline_ad256", "baseline"):
            # AlphaDefect-style baseline: T=48 avgpool + 1-bit priv critic, WITHOUT our extra v2/v3 advantages
            return cls(
                d_model=256, n_layers=6, n_heads=4, d_ff=576, d_sem=64, d_priv=128,
                use_priv_critic=True,
                use_power_attach=False,
                use_aux_hp=False,
                use_boss_preview=False,
                use_pile_split=False,
                use_conseq_1ply=False,
                use_pos_equivariant=False,
            )
        if p in ("v2ad_priv256", "v2_priv256"):
            # Intermediate control: avgpool + 1-bit priv critic + v2 advantages (boss/piles/1ply/equiv), NO v3 power/aux_hp
            return cls(
                d_model=256, n_layers=6, n_heads=4, d_ff=576, d_sem=64, d_priv=128,
                use_priv_critic=True,
                use_power_attach=False,
                use_aux_hp=False,
                use_boss_preview=True,
                use_pile_split=True,
                use_conseq_1ply=True,
                use_pos_equivariant=True,
            )
        raise ValueError(f"Unknown E2E v3 preset: {preset!r}")


class PowerAttachmentEncoder(nn.Module):
    """
    Full 304-PowerId permutation-invariant entity attachment encoder.
    Embeds each (power_id, signed_amount) via FiLM-modulated entity vector and sums over active slots.
    Zero extra sequence length; strictly invariant to PowerMap slot ordering!
    """

    def __init__(self, power_vocab: int, d_model: int) -> None:
        super().__init__()
        self.power_id_emb = nn.Embedding(power_vocab, d_model, padding_idx=0)
        self.power_amt_proj = nn.Linear(3, 2 * d_model, bias=True)
        nn.init.normal_(self.power_id_emb.weight, std=0.02)
        with torch.no_grad():
            self.power_id_emb.weight[0].zero_()
        nn.init.normal_(self.power_amt_proj.weight, std=0.02)
        nn.init.zeros_(self.power_amt_proj.bias)

    def forward(self, pwr_ids: torch.Tensor, pwr_amts: torch.Tensor, dtype: torch.dtype) -> torch.Tensor:
        # pwr_ids, pwr_amts: (..., P)
        ids = pwr_ids.to(torch.int32).clamp(0, self.power_id_emb.num_embeddings - 1)
        valid = ids.ne(0).unsqueeze(-1).to(dtype)
        amt_f = pwr_amts.to(dtype)
        amt_feat = torch.stack(
            [torch.sign(amt_f), torch.log1p(amt_f.abs()), (amt_f / 10.0).clamp(-5.0, 5.0)],
            dim=-1,
        )
        p_emb = self.power_id_emb(ids).to(dtype)
        gate, shift = self.power_amt_proj(amt_feat).chunk(2, dim=-1)
        p_vec = (p_emb * (1.0 + torch.tanh(gate)) + shift) * valid
        return p_vec.sum(dim=-2).to(dtype)  # (..., d_model)


class SharedEmbPrivSummaryEncoder(nn.Module):
    """
    Lightweight 1-bit Privileged State Encoder that REUSES the backbone's `entity_emb`
    (preventing entity-ID overfitting observed in the 5-way privileged critic ablation).
    """

    def __init__(
        self,
        d_model: int,
        d_priv: int = 128,
        priv_global_f: int = 32,
        priv_tok_f: int = 12,
        priv_type_vocab: int = 8,
    ) -> None:
        super().__init__()
        self.d_priv = d_priv
        self.eid_proj = nn.Linear(d_model, d_priv // 2, bias=False)
        self.ptype_emb = nn.Embedding(priv_type_vocab, 16, padding_idx=0)
        self.tok_mlp = nn.Sequential(
            nn.Linear(d_priv // 2 + 16 + priv_tok_f, d_priv),
            nn.SiLU(),
            nn.Linear(d_priv, d_priv),
        )
        self.q_proj = nn.Linear(d_model, d_priv, bias=False)
        self.k_proj = nn.Linear(d_priv, d_priv, bias=False)
        self.v_proj = nn.Linear(d_priv, d_priv, bias=False)
        self.g_mlp = nn.Sequential(
            nn.Linear(priv_global_f + d_priv, d_priv),
            nn.RMSNorm(d_priv, eps=1e-6),
            nn.SiLU(),
            nn.Linear(d_priv, d_priv),
        )
        nn.init.normal_(self.ptype_emb.weight, std=0.02)
        with torch.no_grad():
            self.ptype_emb.weight[0].zero_()

    def forward(
        self,
        entity_emb: nn.Embedding,
        h_pub: torch.Tensor,          # (B, d_model)
        priv_globals: torch.Tensor,   # (B, 32)
        priv_types: torch.Tensor,     # (B, 16)
        priv_eids: torch.Tensor,      # (B, 16)
        priv_feats: torch.Tensor,     # (B, 16, 12)
    ) -> torch.Tensor:
        dtype = h_pub.dtype
        valid = priv_types.ne(0)  # (B, 16)
        te_full = entity_emb(priv_eids.to(torch.int32).clamp(0, entity_emb.num_embeddings - 1)).to(dtype)
        te = self.eid_proj(te_full)
        tt = self.ptype_emb(priv_types.to(torch.int32).clamp(0, self.ptype_emb.num_embeddings - 1)).to(dtype)
        tk = self.tok_mlp(torch.cat([te, tt, priv_feats.to(dtype)], dim=-1))  # (B, 16, d_priv)

        q = self.q_proj(h_pub).unsqueeze(1)  # (B, 1, d_priv)
        k = self.k_proj(tk)
        v = self.v_proj(tk)
        scores = torch.bmm(q, k.transpose(1, 2)) * (1.0 / math.sqrt(float(self.d_priv)))
        scores = scores.masked_fill(~valid.unsqueeze(1), -1e4)
        attn = F.softmax(scores.float(), dim=-1).to(dtype)
        has_any = valid.any(dim=-1, keepdim=True).unsqueeze(1)
        attn = torch.where(has_any, attn, torch.zeros_like(attn))
        pooled = torch.bmm(attn, v).squeeze(1)  # (B, d_priv)
        return self.g_mlp(torch.cat([priv_globals.to(dtype), pooled], dim=-1))


class E2Ev3EntityTransformer(nn.Module):
    def __init__(self, cfg: E2Ev3ModelConfig) -> None:
        super().__init__()
        self.cfg = cfg
        d = cfg.d_model
        seq_len = cfg.global_tokens + cfg.pooled_slots + cfg.max_active

        # 1. Global + 192-bit Relic stem -> 2 global tokens (seq 0=Self/Player, 1=Context)
        self.global_enc = nn.Sequential(
            nn.Linear(cfg.global_f + cfg.relic_bits, d * 2),
            nn.RMSNorm(d * 2, eps=1e-6),
            nn.SiLU(),
            nn.Linear(d * 2, d * cfg.global_tokens),
        )
        self.global_norm = nn.RMSNorm(d, eps=1e-6)

        # 2. Shared Entity / Type / Active Feature embeddings
        self.entity_emb = nn.Embedding(cfg.entity_vocab, d, padding_idx=0)
        self.type_emb = nn.Embedding(cfg.token_type_vocab, d, padding_idx=0)
        self.feat_enc = nn.Sequential(
            nn.Linear(cfg.token_f, d),
            nn.RMSNorm(d, eps=1e-6),
            nn.SiLU(),
            nn.Linear(d, d),
        )
        self.token_norm = nn.RMSNorm(d, eps=1e-6)

        # 3. 5 AlphaDefect Mean-Pooled Bag Slots: [0=Draw, 1=Discard, 2=Exhaust, 3=FullDeck, 4=Relics]
        self.deck_upg_emb = nn.Embedding(2, d)
        self.deck_ench_emb = nn.Embedding(24, d, padding_idx=0)
        self.pool_slot_emb = nn.Embedding(cfg.pooled_slots, d)
        self.pool_count_proj = nn.Linear(1, d)
        self.pool_norm = nn.RMSNorm(d, eps=1e-6)

        # 3b. v4.0 Lossless Individual Deck (48) + Relic (40) Entity Tokenizers
        if cfg.use_full_entity_seq:
            self.deck_pile_proj = nn.Linear(6, d, bias=False)
            self.deck_tok_emb = nn.Parameter(torch.randn(1, 1, d) * 0.02)
            self.deck_tok_norm = nn.RMSNorm(d, eps=1e-6)
            self.relic_tok_emb = nn.Parameter(torch.randn(1, 1, d) * 0.02)
            self.relic_tok_norm = nn.RMSNorm(d, eps=1e-6)
        else:
            self.deck_pile_proj = None
            self.deck_tok_emb = None
            self.deck_tok_norm = None
            self.relic_tok_emb = None
            self.relic_tok_norm = None

        # 4. Full 304 PowerId Power-Entity Attachment (Player g0 + all alive Enemy active tokens)
        self.power_enc = PowerAttachmentEncoder(cfg.power_vocab, d) if cfg.use_power_attach else None

        # Optional non-equivariant positional embeddings (ONLY when use_pos_equivariant=False for Baseline ablation!)
        if not cfg.use_pos_equivariant:
            self.seq_pos_emb = nn.Parameter(torch.randn(1, seq_len, d) * 0.02)
            self.cand_pos_emb = nn.Parameter(torch.randn(1, cfg.max_cands, cfg.d_sem) * 0.02)
        else:
            self.seq_pos_emb = None
            self.cand_pos_emb = None

        # 5. Entity Transformer Backbone (T=48 in v3, T=136 in v4)
        self.blocks = nn.ModuleList(
            [RMSNormPreLNBlock(d, cfg.n_heads, cfg.d_ff, cfg.dropout, qk_norm=cfg.qk_norm) for _ in range(cfg.n_layers)]
        )
        self.final_norm = nn.RMSNorm(d, eps=1e-6)

        # 6. Multi-Query Cross-Attention Pooling (5 queries: Q_combat, Q_macro, Q_val_win, Q_val_mile, Q_val_combat)
        self.mq_pool = MultiQueryCrossAttnPool(n_queries=5, d_model=d, n_heads=cfg.n_heads)

        # 7. Separate Combat vs Macro Candidate Scorers (v3 MLP or v4 Joint Candidate Decoder)
        self.cand_sem_emb = nn.Embedding(cfg.cand_sem_vocab, cfg.d_sem, padding_idx=0)
        if cfg.cand_decoder_layers > 0:
            self.combat_scorer = None
            self.macro_scorer = None
            self.cand_in_g = nn.Linear(d, d, bias=False)
            self.cand_in_s = nn.Linear(d, d, bias=False)
            self.cand_in_d = nn.Linear(d, d, bias=False)
            self.cand_in_t = nn.Linear(cfg.d_sem + cfg.cand_f, d)
            self.cand_in_norm = nn.RMSNorm(d, eps=1e-6)
            self.cand_blocks = nn.ModuleList(
                [
                    CandidateJointDecoderBlock(d, cfg.n_heads, cfg.d_ff, cfg.dropout, qk_norm=cfg.qk_norm)
                    for _ in range(cfg.cand_decoder_layers)
                ]
            )
            self.cand_out_norm = nn.RMSNorm(d, eps=1e-6)
            self.cand_combat_out = nn.Linear(d, 1)
            self.cand_macro_out = nn.Linear(d, 1)
        else:
            scorer_in = 3 * d + cfg.d_sem + cfg.cand_f
            self.combat_scorer = PointerScorerMLP(scorer_in, d)
            self.macro_scorer = PointerScorerMLP(scorer_in, d)
            self.cand_in_g = None
            self.cand_in_s = None
            self.cand_in_d = None
            self.cand_in_t = None
            self.cand_in_norm = None
            self.cand_blocks = None
            self.cand_out_norm = None
            self.cand_combat_out = None
            self.cand_macro_out = None

        # 8. 1-Bit Privileged Critic Encoder + 3 Decoupled Value Heads + Post-Combat HP Aux Head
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

        self.v_win_head = nn.Sequential(
            nn.Linear(v_in, d),
            nn.RMSNorm(d, eps=1e-6),
            nn.SiLU(),
            nn.Linear(d, 1),
        )
        self.v_mile_head = nn.Sequential(
            nn.Linear(v_in, d),
            nn.RMSNorm(d, eps=1e-6),
            nn.SiLU(),
            nn.Linear(d, cfg.mile_bins),
        )
        self.v_combat_head = nn.Sequential(
            nn.Linear(v_in, d),
            nn.RMSNorm(d, eps=1e-6),
            nn.SiLU(),
            nn.Linear(d, cfg.combat_bins),
        )
        self.aux_hp_head = (
            nn.Sequential(
                nn.Linear(v_in, d // 2),
                nn.RMSNorm(d // 2, eps=1e-6),
                nn.SiLU(),
                nn.Linear(d // 2, 1),
            )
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
        if self.combat_scorer is not None and self.macro_scorer is not None:
            nn.init.orthogonal_(self.combat_scorer.out.weight, gain=0.01)
            nn.init.zeros_(self.combat_scorer.out.bias)
            nn.init.orthogonal_(self.macro_scorer.out.weight, gain=0.01)
            nn.init.zeros_(self.macro_scorer.out.bias)
        if self.cand_combat_out is not None and self.cand_macro_out is not None:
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

    def forward(
        self,
        globals_: torch.Tensor,
        relics: torch.Tensor,
        act_types: torch.Tensor,
        act_eids: torch.Tensor,
        act_feats: torch.Tensor,
        deck_eids: torch.Tensor,
        deck_counts: torch.Tensor,
        deck_meta: torch.Tensor,
        relic_eids: torch.Tensor,
        p_pwr_ids: torch.Tensor,
        p_pwr_amts: torch.Tensor,
        e_pwr_tok: torch.Tensor,
        e_pwr_ids: torch.Tensor,
        e_pwr_amts: torch.Tensor,
        cand_mask: torch.Tensor,
        cand_src: torch.Tensor,
        cand_dst: torch.Tensor,
        cand_sem: torch.Tensor,
        cand_feats: torch.Tensor,
        is_macro: torch.Tensor,
        priv_globals: torch.Tensor | None = None,
        priv_tok_types: torch.Tensor | None = None,
        priv_tok_eids: torch.Tensor | None = None,
        priv_tok_feats: torch.Tensor | None = None,
        has_priv: torch.Tensor | None = None,
    ) -> tuple[torch.Tensor, torch.Tensor, torch.Tensor, torch.Tensor, torch.Tensor]:
        B = globals_.shape[0]
        d = self.cfg.d_model
        M = cand_src.shape[1]
        cfg = self.cfg

        # 1. Global tokens (ablate combat-only globals[104:116] draw/discard summary if use_pile_split=False;
        #    MUST preserve macro globals[114:116] which encode deck_sel_enchant_id/amt in PHASE_DECK_SELECT!)
        if not cfg.use_pile_split:
            g_clean = globals_.clone()
            g_clean[:, 104:116] = g_clean[:, 104:116] * is_macro.ne(0).to(g_clean.dtype).unsqueeze(-1)
        else:
            g_clean = globals_
        g_in = torch.cat([g_clean, relics.to(globals_.dtype)], dim=-1)
        g_tokens = self.global_enc(g_in).view(B, cfg.global_tokens, d)
        dtype = g_tokens.dtype

        # 2. Full 304 Power-Entity Attachment (Player -> g0; Enemies -> exact active enemy tokens)
        if self.power_enc is not None:
            all_pwr_ids = torch.cat([p_pwr_ids.unsqueeze(1), e_pwr_ids], dim=1)     # (B, 1 + max_enemies, P)
            all_pwr_amts = torch.cat([p_pwr_amts.unsqueeze(1), e_pwr_amts], dim=1)
            all_pwr_vec = self.power_enc(all_pwr_ids, all_pwr_amts, dtype)          # (B, 1 + max_enemies, d)
            p_pwr_vec = all_pwr_vec[:, 0]                                           # (B, d)
            e_pwr_vec = all_pwr_vec[:, 1:]                                          # (B, 6, d)
            g0_new = self.global_norm(g_tokens[:, 0] + p_pwr_vec)
            g1_new = self.global_norm(g_tokens[:, 1])
            g_tokens = torch.stack([g0_new, g1_new], dim=1)

            e_valid = e_pwr_tok.lt(cfg.max_active).unsqueeze(-1).to(dtype)  # (B, 6, 1)
            e_slot = e_pwr_tok.long().clamp(0, cfg.max_active - 1)  # (B, 6)
            act_pwr_add = torch.zeros((B, cfg.max_active, d), dtype=dtype, device=g_tokens.device)
            act_pwr_add.scatter_add_(1, e_slot.unsqueeze(-1).expand(-1, -1, d), (e_pwr_vec * e_valid).to(dtype))
        else:
            g_tokens = self.global_norm(g_tokens)
            act_pwr_add = None

        # Coalesced shared entity embedding lookup for deck + relics + active tokens (1 kernel instead of 3)
        n_deck = deck_eids.shape[1]
        n_rel = relic_eids.shape[1]
        n_act = act_eids.shape[1]
        all_eids = torch.cat([deck_eids, relic_eids, act_eids], dim=1).to(torch.int32).clamp(0, cfg.entity_vocab - 1)
        d_ent, r_ent, act_ent = self.entity_emb(all_eids).to(dtype).split((n_deck, n_rel, n_act), dim=1)

        # 3. 5 Mean-Pooled Bag Slots: [Draw, Discard, Exhaust, FullDeck, Relics]
        d_upg = self.deck_upg_emb(deck_meta[:, :, 0].to(torch.int32).clamp(0, 1)).to(dtype)
        d_enc = self.deck_ench_emb(deck_meta[:, :, 1].to(torch.int32).clamp(0, 23)).to(dtype)
        d_tok = d_ent + d_upg + d_enc  # (B, 48, d)

        c0 = deck_counts[:, :, 0].float()
        c1 = deck_counts[:, :, 1].float()
        c2 = deck_counts[:, :, 2].float()
        in_cbt_f = is_macro.eq(0).float().unsqueeze(-1)  # (B, 1)
        if cfg.use_pile_split:
            w_draw = c0 * in_cbt_f
            w_disc = c1 * in_cbt_f
            w_exh = c2 * in_cbt_f
        else:
            z = torch.zeros_like(c0)
            w_draw, w_disc, w_exh = z, z, z
        w_full = c0 + c1 + c2

        w_deck = torch.stack([w_draw, w_disc, w_exh, w_full], dim=1)  # (B, 4, 48)
        w_deck_sum = w_deck.sum(dim=-1, keepdim=True)  # (B, 4, 1)
        deck_pooled = torch.bmm((w_deck / w_deck_sum.clamp(min=1e-6)).to(dtype), d_tok)  # (B, 4, d)

        r_valid = relic_eids.ne(0).float()  # (B, 40)
        r_sum = r_valid.sum(dim=-1, keepdim=True)  # (B, 1)
        relic_pooled = torch.bmm((r_valid / r_sum.clamp(min=1e-6)).unsqueeze(1).to(dtype), r_ent)  # (B, 1, d)

        pooled = torch.cat([deck_pooled, relic_pooled], dim=1)  # (B, 5, d)
        w_sum_all = torch.cat([w_deck_sum, r_sum.unsqueeze(-1)], dim=1)  # (B, 5, 1)
        slot_emb = self.pool_slot_emb.weight.to(dtype).unsqueeze(0)
        cnt_emb = self.pool_count_proj(torch.log1p(w_sum_all).to(dtype))
        pool_tokens = self.pool_norm(pooled + slot_emb + cnt_emb)
        pool_valid = w_sum_all.squeeze(-1).gt(0.5)  # (B, 5)

        # 4. 41 Active Entity Tokens
        tt_i32 = act_types.to(torch.int32)
        act_typ = self.type_emb(tt_i32.clamp(0, cfg.token_type_vocab - 1)).to(dtype)
        act_ft = self.feat_enc(act_feats.to(dtype))
        act_sum = act_ent + act_typ + act_ft
        if act_pwr_add is not None:
            act_sum = act_sum + act_pwr_add
        act_tokens = self.token_norm(act_sum)
        act_valid = tt_i32.ne(0)
        if not cfg.use_boss_preview:
            act_valid = act_valid & tt_i32.ne(TOK_BOSS_PREVIEW)

        # 5. Entity Transformer Forward (T=48 in v3; T=136 with full lossless deck+relic tokens in v4!)
        valid_g = torch.ones((B, cfg.global_tokens), dtype=torch.bool, device=g_tokens.device)
        if cfg.use_full_entity_seq and self.deck_pile_proj is not None and self.deck_tok_norm is not None and self.relic_tok_norm is not None:
            assert self.deck_tok_emb is not None and self.relic_tok_emb is not None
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
            ).to(dtype)  # (B, 48, 6)
            deck_tokens = self.deck_tok_norm(d_tok + self.deck_pile_proj(d_pile_f) + self.deck_tok_emb.to(dtype))
            deck_valid = w_full.gt(0.5)  # (B, 48)
            relic_tokens = self.relic_tok_norm(r_ent + self.relic_tok_emb.to(dtype))
            relic_valid = relic_eids.ne(0)  # (B, 40)
            x = torch.cat([g_tokens, pool_tokens, act_tokens, deck_tokens, relic_tokens], dim=1)  # (B, 136, d)
            valid = torch.cat([valid_g, pool_valid, act_valid, deck_valid, relic_valid], dim=1)  # (B, 136)
        else:
            x = torch.cat([g_tokens, pool_tokens, act_tokens], dim=1)  # (B, 48, d)
            if self.seq_pos_emb is not None:
                x = x + self.seq_pos_emb.to(dtype)
            valid = torch.cat([valid_g, pool_valid, act_valid], dim=1)  # (B, 48)
        attn_mask = valid[:, None, None, :]

        for blk in self.blocks:
            x = blk(x, attn_mask=attn_mask)
        x = self.final_norm(x)

        # 6. Multi-Query Cross-Attention Pooling (5 learned queries)
        q_out = self.mq_pool(x, attn_mask)  # (B, 5, d)
        q_combat = q_out[:, 0]
        q_macro = q_out[:, 1]
        q_val_win = q_out[:, 2]
        q_val_mile = q_out[:, 3]
        q_val_combat = q_out[:, 4]

        # 7. Entity-Conditioned Candidate Scoring (STRICTLY Public!)
        # Note: C++ cand_src/cand_dst index [0..47] = [g_tokens(2), pool_tokens(5), act_tokens(41)] in BOTH v3 and v4!
        base_seq_len = cfg.global_tokens + cfg.pooled_slots + cfg.max_active
        x_base = x[:, :base_seq_len]
        seq_max = base_seq_len - 1
        src_idx = cand_src.long().clamp(0, seq_max).unsqueeze(-1).expand(-1, -1, d)
        dst_idx = cand_dst.long().clamp(0, seq_max).unsqueeze(-1).expand(-1, -1, d)
        e_sem = self.cand_sem_emb(cand_sem.to(torch.int32).clamp(0, cfg.cand_sem_vocab - 1)).to(dtype)
        if self.cand_pos_emb is not None:
            e_sem = e_sem + self.cand_pos_emb.to(dtype)

        macro_bool = is_macro.ne(0)  # (B,)
        g_pol = torch.where(macro_bool.unsqueeze(-1), q_macro, q_combat)

        cf_in = cand_feats.to(dtype)
        if not cfg.use_conseq_1ply:
            # Zero out 1-ply combat consequence features while preserving macro candidate features
            cf_in = cf_in * macro_bool.to(dtype).view(B, 1, 1)

        ptr_tail = torch.cat([e_sem, cf_in], dim=-1)
        if self.cand_blocks is not None and self.cand_combat_out is not None and self.cand_macro_out is not None:
            assert (
                self.cand_in_g is not None
                and self.cand_in_s is not None
                and self.cand_in_d is not None
                and self.cand_in_t is not None
                and self.cand_in_norm is not None
                and self.cand_out_norm is not None
            )
            c_h = self.cand_in_norm(
                self.cand_in_g(g_pol).unsqueeze(1)
                + self.cand_in_s(x_base).gather(1, src_idx)
                + self.cand_in_d(x_base).gather(1, dst_idx)
                + self.cand_in_t(ptr_tail)
            )
            cm_b = cand_mask.ne(0)  # (B, M)
            cm_safe = cm_b | (~cm_b.any(dim=-1, keepdim=True))
            cand_key_mask = cm_safe[:, None, None, :]
            cand_valid_f = cm_b.to(dtype).unsqueeze(-1)
            c_h = c_h * cand_valid_f
            for cblk in self.cand_blocks:
                c_h = cblk(c_h, x, cand_key_mask, attn_mask, cand_valid_f)
            c_h = self.cand_out_norm(c_h)
            logits_c = self.cand_combat_out(c_h).squeeze(-1)
            logits_m = self.cand_macro_out(c_h).squeeze(-1)
        else:
            assert self.combat_scorer is not None and self.macro_scorer is not None
            logits_c = self.combat_scorer.forward_factored(g_pol, x_base, src_idx, dst_idx, ptr_tail)
            logits_m = self.macro_scorer.forward_factored(g_pol, x_base, src_idx, dst_idx, ptr_tail)
        logits = torch.where(macro_bool.unsqueeze(-1), logits_m, logits_c)
        logits = logits.masked_fill(cand_mask == 0, -1e9)

        # 8. 1-Bit Privileged Critic + Post-Combat HP Aux Head
        g0 = x[:, 0]
        g1 = x[:, 1]
        if self.priv_enc is not None:
            if (
                priv_globals is not None
                and priv_tok_types is not None
                and priv_tok_eids is not None
                and priv_tok_feats is not None
                and has_priv is not None
            ):
                pv = self.priv_enc(
                    self.entity_emb, q_val_win, priv_globals, priv_tok_types, priv_tok_eids, priv_tok_feats
                )
                hp_bit = has_priv.to(dtype).unsqueeze(-1)
                pv_masked = pv * hp_bit
            else:
                pv_masked = torch.zeros((B, cfg.d_priv), dtype=dtype, device=x.device)
                hp_bit = torch.zeros((B, 1), dtype=dtype, device=x.device)
            vw_in = torch.cat([q_val_win, g0, pv_masked, hp_bit], dim=-1)
            vm_in = torch.cat([q_val_mile, g0, pv_masked, hp_bit], dim=-1)
            vc_in = torch.cat([q_val_combat, g1, pv_masked, hp_bit], dim=-1)
        else:
            vw_in = torch.cat([q_val_win, g0], dim=-1)
            vm_in = torch.cat([q_val_mile, g0], dim=-1)
            vc_in = torch.cat([q_val_combat, g1], dim=-1)

        v_win_logit = self.v_win_head(vw_in).squeeze(-1)
        v_mile_logits = self.v_mile_head(vm_in)
        v_combat_logits = self.v_combat_head(vc_in)
        if self.aux_hp_head is not None:
            aux_hp_logit = self.aux_hp_head(vc_in).squeeze(-1)
        else:
            aux_hp_logit = torch.zeros((B,), dtype=v_win_logit.dtype, device=x.device)

        return logits, v_win_logit, v_mile_logits, v_combat_logits, aux_hp_logit

    def expected_values(
        self,
        v_win_logit: torch.Tensor,
        v_mile_logits: torch.Tensor,
        v_combat_logits: torch.Tensor,
    ) -> tuple[torch.Tensor, torch.Tensor, torch.Tensor]:
        v_win = torch.sigmoid(v_win_logit.float())
        v_mile = (F.softmax(v_mile_logits.float(), dim=-1) * self.mile_support).sum(dim=-1)
        v_combat = (F.softmax(v_combat_logits.float(), dim=-1) * self.combat_support).sum(dim=-1)
        return v_win, v_mile, v_combat

    @torch.no_grad()
    def eval_values_from_obs(
        self,
        obs: dict[str, torch.Tensor],
        device: torch.device,
        amp_dtype: torch.dtype | None = None,
    ) -> tuple[torch.Tensor, torch.Tensor, torch.Tensor]:
        # Strict No-S/L public value evaluation (has_priv=0, priv_*=None)
        args = (
            obs["globals"].to(device, non_blocking=True),
            obs["relics"].to(device, non_blocking=True),
            obs["act_types"].to(device, non_blocking=True),
            obs["act_eids"].to(device, non_blocking=True),
            obs["act_feats"].to(device, non_blocking=True),
            obs["deck_eids"].to(device, non_blocking=True),
            obs["deck_counts"].to(device, non_blocking=True),
            obs["deck_meta"].to(device, non_blocking=True),
            obs["relic_eids"].to(device, non_blocking=True),
            obs["p_pwr_ids"].to(device, non_blocking=True),
            obs["p_pwr_amts"].to(device, non_blocking=True),
            obs["e_pwr_tok"].to(device, non_blocking=True),
            obs["e_pwr_ids"].to(device, non_blocking=True),
            obs["e_pwr_amts"].to(device, non_blocking=True),
            obs["cand_mask"].to(device, non_blocking=True),
            obs["cand_src"].to(device, non_blocking=True),
            obs["cand_dst"].to(device, non_blocking=True),
            obs["cand_sem"].to(device, non_blocking=True),
            obs["cand_feats"].to(device, non_blocking=True),
            obs["is_macro"].to(device, non_blocking=True),
        )
        if amp_dtype is not None and device.type == "cuda":
            with torch.autocast(device_type="cuda", dtype=amp_dtype):
                _, vw_l, vm_l, vc_l, _ = self(*args)
        else:
            _, vw_l, vm_l, vc_l, _ = self(*args)
        return self.expected_values(vw_l, vm_l, vc_l)


@torch.no_grad()
def act_v3_from_tensors(
    forward_fn: nn.Module,
    mile_support: torch.Tensor,
    combat_support: torch.Tensor,
    g: torch.Tensor,
    rl: torch.Tensor,
    at: torch.Tensor,
    ae: torch.Tensor,
    af: torch.Tensor,
    de: torch.Tensor,
    dc: torch.Tensor,
    dm: torch.Tensor,
    re: torch.Tensor,
    ppi: torch.Tensor,
    ppa: torch.Tensor,
    ept: torch.Tensor,
    epi: torch.Tensor,
    epa: torch.Tensor,
    cm: torch.Tensor,
    cs: torch.Tensor,
    cd: torch.Tensor,
    csem: torch.Tensor,
    cf: torch.Tensor,
    im: torch.Tensor,
    pg: torch.Tensor | None = None,
    ptt: torch.Tensor | None = None,
    pte: torch.Tensor | None = None,
    ptf: torch.Tensor | None = None,
    has_priv: torch.Tensor | None = None,
    deterministic: bool = False,
    amp_dtype: torch.dtype | None = None,
) -> tuple[torch.Tensor, torch.Tensor, torch.Tensor, torch.Tensor, torch.Tensor]:
    if amp_dtype is not None and g.device.type == "cuda":
        with torch.autocast(device_type="cuda", dtype=amp_dtype):
            logits, vw_l, vm_l, vc_l, _ = forward_fn(
                g, rl, at, ae, af, de, dc, dm, re, ppi, ppa, ept, epi, epa,
                cm, cs, cd, csem, cf, im, pg, ptt, pte, ptf, has_priv,
            )
    else:
        logits, vw_l, vm_l, vc_l, _ = forward_fn(
            g, rl, at, ae, af, de, dc, dm, re, ppi, ppa, ept, epi, epa,
            cm, cs, cd, csem, cf, im, pg, ptt, pte, ptf, has_priv,
        )

    logits_f = logits.float()
    v_win = torch.sigmoid(vw_l.float())
    v_mile = (F.softmax(vm_l.float(), dim=-1) * mile_support).sum(dim=-1)
    v_combat = (F.softmax(vc_l.float(), dim=-1) * combat_support).sum(dim=-1)

    if deterministic:
        actions = logits_f.argmax(dim=-1)
        logp = F.log_softmax(logits_f, dim=-1).gather(-1, actions.unsqueeze(-1)).squeeze(-1)
    else:
        log_probs = F.log_softmax(logits_f, dim=-1)
        probs = log_probs.exp()
        actions = torch.multinomial(probs, num_samples=1).squeeze(-1)
        logp = log_probs.gather(-1, actions.unsqueeze(-1)).squeeze(-1)
    return actions.to(torch.int32), logp, v_win, v_mile, v_combat


def strip_state_dict_prefix(sd: dict[str, torch.Tensor]) -> dict[str, torch.Tensor]:
    """Strip stacked `_orig_mod.` and `module.` prefixes from torch.compile / DDP state dicts."""
    out: dict[str, torch.Tensor] = {}
    for k, v in sd.items():
        while True:
            if k.startswith("_orig_mod."):
                k = k[len("_orig_mod."):]
            elif k.startswith("module."):
                k = k[len("module."):]
            else:
                break
        out[k] = v
    return out


def load_v3_checkpoint(
    ckpt_path: str | Path,
    device: torch.device,
    use_ema: bool = False,
) -> tuple[E2Ev3EntityTransformer, dict[str, Any]]:
    """Load an E2Ev3EntityTransformer checkpoint cleanly onto `device` in eval mode."""
    ckpt = torch.load(ckpt_path, map_location="cpu", weights_only=False)
    cfg_dict = ckpt.get("cfg") or ckpt.get("model_cfg") or {}
    cfg = E2Ev3ModelConfig(**cfg_dict)
    model = E2Ev3EntityTransformer(cfg).to(device)
    sd = ckpt["ema_model"] if (use_ema and "ema_model" in ckpt and isinstance(ckpt["ema_model"], dict)) else ckpt["model"]
    model.load_state_dict(strip_state_dict_prefix(sd), strict=True)
    model.eval()
    return model, ckpt


__all__ = [
    "E2Ev3ModelConfig",
    "E2Ev3EntityTransformer",
    "PowerAttachmentEncoder",
    "SharedEmbPrivSummaryEncoder",
    "act_v3_from_tensors",
    "load_v3_checkpoint",
    "strip_state_dict_prefix",
    "twohot_ce_loss",
]
