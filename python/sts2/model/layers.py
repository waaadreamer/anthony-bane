"""Core neural network layers, TwoHot distributional loss, and EMA helper."""
from __future__ import annotations

import math
import torch
import torch.nn as nn
import torch.nn.functional as F


def build_rel_owner_k_tail(
    k_owners: torch.Tensor,   # (B, K) int64 in {0, 1, 2}
    key_valid: torch.Tensor,  # (B, K) bool
    dtype: torch.dtype,
) -> torch.Tensor:
    """
    Precompute (B, 1, K, 8) key augmentation tail for FlashAttention-native relative-owner SDPA:
      ch[0..2]: one-hot k_owner masked by key_valid
      ch[3]   : +32.0 on invalid keys, 0.0 on valid keys (pairs w/ -32*sqrt(D) on Q -> -1024 score!)
      ch[4..7]: 0.0 padding (keeps D+8 a multiple of 8 for Tensor-Core FlashAttention-2 / cuDNN SDPA)
    """
    B, K = k_owners.shape
    kv_f = key_valid.to(dtype)[:, None, :, None]
    psi_k = F.one_hot(k_owners, 3).to(dtype)[:, None, :, :] * kv_f
    k_mask_ch = (~key_valid).to(dtype)[:, None, :, None] * 32.0
    pad4 = torch.zeros((B, 1, K, 4), dtype=dtype, device=k_owners.device)
    return torch.cat([psi_k, k_mask_ch, pad4], dim=-1)


def sdpa_with_rel_owner_bias(
    q: torch.Tensor,            # (B, H, Q, D)
    k: torch.Tensor,            # (B, H, K, D)
    v: torch.Tensor,            # (B, H, K, D)
    q_owners: torch.Tensor,     # (B, Q) int64 in {0, 1, 2}
    k_aug_tail: torch.Tensor,   # (B, 1, K, 8) from build_rel_owner_k_tail
    rel_bias_h3: torch.Tensor,  # (H, 3) float
    dropout_p: float = 0.0,
) -> torch.Tensor:
    """
    Exact relative-owner attention bias + key validity masking via rank-4 Q/K head-dim augmentation
    (D -> D + 8, attn_mask=None). Mathematically identical to float additive attn_mask while
    dispatching directly to fused FlashAttention-2 / cuDNN / Efficient SDPA (ZERO MATH fallback!).
    """
    B, H, Q, D = q.shape
    K = k.shape[2]
    dtype = q.dtype
    dev = q.device
    sqrt_d = math.sqrt(D)
    scale = 1.0 / sqrt_d

    rb = rel_bias_h3.to(dtype)
    b0, b1, b2 = rb[:, 0], rb[:, 1], rb[:, 2]
    B_tbl = torch.stack(
        [
            torch.stack([b0, b1, b2], dim=-1),
            torch.stack([b1, b0, b2], dim=-1),
            torch.stack([b2, b2, b2], dim=-1),
        ],
        dim=0,
    )  # (3, H, 3)
    phi_q = B_tbl[q_owners].permute(0, 2, 1, 3) * sqrt_d  # (B, H, Q, 3)
    q_mask_ch = torch.full((B, H, Q, 1), -32.0 * sqrt_d, dtype=dtype, device=dev)
    pad4_q = torch.zeros((B, H, Q, 4), dtype=dtype, device=dev)

    q_aug = torch.cat([q, phi_q, q_mask_ch, pad4_q], dim=-1)
    k_aug = torch.cat([k, k_aug_tail.expand(B, H, K, 8)], dim=-1)
    v_aug = F.pad(v, (0, 8))
    y_aug = F.scaled_dot_product_attention(
        q_aug, k_aug, v_aug, attn_mask=None, dropout_p=dropout_p, scale=scale
    )
    return y_aug[..., :D]


def twohot_encode(targets: torch.Tensor, v_min: float, v_max: float, num_bins: int) -> torch.Tensor:
    """Exact unbiased TwoHot distributional target encoding with exact linear expectation."""
    t = targets.float().clamp(v_min, v_max)
    scale = (num_bins - 1) / (v_max - v_min)
    pos = (t - v_min) * scale
    lo = pos.floor().long().clamp(0, num_bins - 1)
    hi = (lo + 1).clamp(0, num_bins - 1)
    frac = (pos - lo.float()).clamp(0.0, 1.0)
    probs = torch.zeros((*t.shape, num_bins), dtype=torch.float32, device=t.device)
    probs.scatter_add_(-1, lo.unsqueeze(-1), (1.0 - frac).unsqueeze(-1))
    probs.scatter_add_(-1, hi.unsqueeze(-1), frac.unsqueeze(-1))
    return probs


def twohot_ce_loss(logits: torch.Tensor, targets: torch.Tensor, v_min: float, v_max: float, num_bins: int) -> torch.Tensor:
    """Per-element TwoHot cross-entropy loss (unreduced, shape matches targets)."""
    target_probs = twohot_encode(targets, v_min, v_max, num_bins)
    log_probs = F.log_softmax(logits.float(), dim=-1)
    return -(target_probs * log_probs).sum(dim=-1)


class SwiGLU(nn.Module):
    def __init__(self, d_model: int, d_ff: int) -> None:
        super().__init__()
        self.gate_up = nn.Linear(d_model, 2 * d_ff, bias=False)
        self.down = nn.Linear(d_ff, d_model, bias=False)

    def forward(self, x: torch.Tensor) -> torch.Tensor:
        gate, up = self.gate_up(x).chunk(2, dim=-1)
        return self.down(F.silu(gate) * up)


class RMSNormPreLNBlock(nn.Module):
    def __init__(self, d_model: int, n_heads: int, d_ff: int, dropout: float = 0.0, qk_norm: bool = False) -> None:
        super().__init__()
        self.d_model = d_model
        self.n_heads = n_heads
        self.head_dim = d_model // n_heads
        self.norm1 = nn.RMSNorm(d_model, eps=1e-6)
        self.qkv = nn.Linear(d_model, 3 * d_model, bias=False)
        self.q_norm = nn.RMSNorm(self.head_dim, eps=1e-6) if qk_norm else None
        self.k_norm = nn.RMSNorm(self.head_dim, eps=1e-6) if qk_norm else None
        self.proj = nn.Linear(d_model, d_model, bias=False)
        self.norm2 = nn.RMSNorm(d_model, eps=1e-6)
        self.ffn = SwiGLU(d_model, d_ff)
        self.dropout = dropout

    def forward(
        self,
        x: torch.Tensor,
        attn_mask: torch.Tensor | None = None,
        rel_owner_ctx: tuple[torch.Tensor, torch.Tensor, torch.Tensor] | None = None,
    ) -> torch.Tensor:
        B, T, C = x.shape
        h = self.norm1(x)
        qkv = self.qkv(h).view(B, T, 3, self.n_heads, self.head_dim)
        q, k, v = qkv.unbind(dim=2)
        q = q.transpose(1, 2)  # (B, H, T, D)
        k = k.transpose(1, 2)
        v = v.transpose(1, 2)
        if self.q_norm is not None and self.k_norm is not None:
            q = self.q_norm(q)
            k = self.k_norm(k)
        dp = self.dropout if self.training else 0.0
        if rel_owner_ctx is not None:
            q_owners, k_aug_tail, rel_bias_h3 = rel_owner_ctx
            y = sdpa_with_rel_owner_bias(q, k, v, q_owners, k_aug_tail, rel_bias_h3, dropout_p=dp)
        else:
            y = F.scaled_dot_product_attention(q, k, v, attn_mask=attn_mask, dropout_p=dp)
        y = y.transpose(1, 2).contiguous().view(B, T, C)
        x = x + self.proj(y)
        x = x + self.ffn(self.norm2(x))
        return x


class CandidateJointDecoderBlock(nn.Module):
    """
    v4.0 Joint-Reasoning Candidate Action Decoder Block:
      1. Masked Candidate Self-Attention (legal candidates attend to each other to resolve multi-card turn order!)
      2. Candidate -> Full-Board Cross-Attention (each candidate queries all 136 board + deck + relic tokens!)
      3. SwiGLU FFN
    """

    def __init__(self, d_model: int, n_heads: int, d_ff: int, dropout: float = 0.0, qk_norm: bool = True) -> None:
        super().__init__()
        self.d_model = d_model
        self.n_heads = n_heads
        self.head_dim = d_model // n_heads
        self.dropout = dropout

        # 1. Masked Candidate Self-Attention
        self.sa_norm = nn.RMSNorm(d_model, eps=1e-6)
        self.sa_qkv = nn.Linear(d_model, 3 * d_model, bias=False)
        self.sa_q_norm = nn.RMSNorm(self.head_dim, eps=1e-6) if qk_norm else None
        self.sa_k_norm = nn.RMSNorm(self.head_dim, eps=1e-6) if qk_norm else None
        self.sa_proj = nn.Linear(d_model, d_model, bias=False)

        # 2. Candidate -> Board Cross-Attention
        self.ca_q_norm_in = nn.RMSNorm(d_model, eps=1e-6)
        self.ca_q_proj = nn.Linear(d_model, d_model, bias=False)
        self.ca_kv_proj = nn.Linear(d_model, 2 * d_model, bias=False)
        self.ca_q_norm = nn.RMSNorm(self.head_dim, eps=1e-6) if qk_norm else None
        self.ca_k_norm = nn.RMSNorm(self.head_dim, eps=1e-6) if qk_norm else None
        self.ca_proj = nn.Linear(d_model, d_model, bias=False)

        # 3. SwiGLU FFN
        self.ffn_norm = nn.RMSNorm(d_model, eps=1e-6)
        self.ffn = SwiGLU(d_model, d_ff)

    def forward(
        self,
        c: torch.Tensor,              # (B, M, d)
        board: torch.Tensor,          # (B, S, d)
        cand_key_mask: torch.Tensor | None,  # (B, 1, 1, M) bool (guaranteed >=1 True per row)
        board_key_mask: torch.Tensor | None, # (B, 1, 1, S) bool
        cand_valid_f: torch.Tensor,   # (B, M, 1) dtype
        sa_rel_ctx: tuple[torch.Tensor, torch.Tensor, torch.Tensor] | None = None,
        ca_rel_ctx: tuple[torch.Tensor, torch.Tensor, torch.Tensor] | None = None,
    ) -> torch.Tensor:
        B, M, C = c.shape
        S = board.shape[1]
        dp = self.dropout if self.training else 0.0

        # 1. Masked Candidate Self-Attention
        h = self.sa_norm(c)
        qkv = self.sa_qkv(h).view(B, M, 3, self.n_heads, self.head_dim)
        q, k, v = qkv.unbind(dim=2)
        q, k, v = q.transpose(1, 2), k.transpose(1, 2), v.transpose(1, 2)
        if self.sa_q_norm is not None and self.sa_k_norm is not None:
            q, k = self.sa_q_norm(q), self.sa_k_norm(k)
        if sa_rel_ctx is not None:
            y_sa = sdpa_with_rel_owner_bias(q, k, v, sa_rel_ctx[0], sa_rel_ctx[1], sa_rel_ctx[2], dropout_p=dp)
        else:
            y_sa = F.scaled_dot_product_attention(q, k, v, attn_mask=cand_key_mask, dropout_p=dp)
        c = c + self.sa_proj(y_sa.transpose(1, 2).contiguous().view(B, M, C))

        # 2. Candidate -> Board Cross-Attention
        hq = self.ca_q_norm_in(c)
        qc = self.ca_q_proj(hq).view(B, M, self.n_heads, self.head_dim).transpose(1, 2)
        kv = self.ca_kv_proj(board).view(B, S, 2, self.n_heads, self.head_dim)
        kb, vb = kv.unbind(dim=2)
        kb, vb = kb.transpose(1, 2), vb.transpose(1, 2)
        if self.ca_q_norm is not None and self.ca_k_norm is not None:
            qc, kb = self.ca_q_norm(qc), self.ca_k_norm(kb)
        if ca_rel_ctx is not None:
            y_ca = sdpa_with_rel_owner_bias(qc, kb, vb, ca_rel_ctx[0], ca_rel_ctx[1], ca_rel_ctx[2], dropout_p=dp)
        else:
            y_ca = F.scaled_dot_product_attention(qc, kb, vb, attn_mask=board_key_mask, dropout_p=dp)
        c = c + self.ca_proj(y_ca.transpose(1, 2).contiguous().view(B, M, C))

        # 3. SwiGLU FFN + zero invalid candidate slots cleanly
        c = c + self.ffn(self.ffn_norm(c))
        return c * cand_valid_f


class MultiQueryCrossAttnPool(nn.Module):
    """
    Strictly permutation-invariant Multi-Query Cross-Attention Pooling.
    5 learned queries: [Q_combat, Q_macro, Q_val_win, Q_val_mile, Q_val_combat].
    """

    def __init__(self, n_queries: int, d_model: int, n_heads: int) -> None:
        super().__init__()
        self.n_queries = n_queries
        self.d_model = d_model
        self.n_heads = n_heads
        self.head_dim = d_model // n_heads
        self.queries = nn.Parameter(torch.randn(1, n_queries, d_model) * 0.02)
        self.q_proj = nn.Linear(d_model, d_model, bias=False)
        self.kv_proj = nn.Linear(d_model, 2 * d_model, bias=False)
        self.out_proj = nn.Linear(d_model, d_model, bias=False)
        self.norm = nn.RMSNorm(d_model, eps=1e-6)

    def forward(self, x: torch.Tensor, key_valid_mask: torch.Tensor) -> torch.Tensor:
        # x: (B, S, d), key_valid_mask: (B, 1, 1, S) bool
        B, S, C = x.shape
        q = self.q_proj(self.queries).expand(B, -1, -1).view(B, self.n_queries, self.n_heads, self.head_dim).transpose(1, 2)
        kv = self.kv_proj(x).view(B, S, 2, self.n_heads, self.head_dim)
        k, v = kv.unbind(dim=2)
        k = k.transpose(1, 2)
        v = v.transpose(1, 2)
        y = F.scaled_dot_product_attention(q, k, v, attn_mask=key_valid_mask)
        y = y.transpose(1, 2).contiguous().view(B, self.n_queries, C)
        return self.norm(self.queries + self.out_proj(y))


class PointerScorerMLP(nn.Module):
    def __init__(self, in_dim: int, d_hidden: int) -> None:
        super().__init__()
        self.fc1 = nn.Linear(in_dim, d_hidden)
        self.norm1 = nn.RMSNorm(d_hidden, eps=1e-6)
        self.fc2 = nn.Linear(d_hidden, d_hidden // 2)
        self.out = nn.Linear(d_hidden // 2, 1)

    def forward(self, x: torch.Tensor) -> torch.Tensor:
        h = F.silu(self.norm1(self.fc1(x)))
        h = F.silu(self.fc2(h))
        return self.out(h).squeeze(-1)

    def forward_factored(
        self,
        g_pol: torch.Tensor,
        x_seq: torch.Tensor,
        src_idx: torch.Tensor,
        dst_idx: torch.Tensor,
        tail: torch.Tensor,
    ) -> torch.Tensor:
        """
        Mathematically identical to `forward(cat([g_pol_exp, h_src, h_dst, tail], -1))`
        using the exact same `fc1.weight`, but projects `g_pol` once (1 vs M=64) and
        projects `x_seq` before gather (S=48 vs 2*M=128), eliminating the large
        (B, M, 3*d + d_sem + cand_f) intermediate concat tensor and ~48% of fc1 FLOPs.
        """
        d = g_pol.shape[-1]
        w = self.fc1.weight
        w_g = w[:, :d]
        w_s = w[:, d : 2 * d]
        w_d = w[:, 2 * d : 3 * d]
        w_t = w[:, 3 * d :]

        h_g = F.linear(g_pol, w_g, self.fc1.bias).unsqueeze(1)  # (B, 1, d_h)
        h_s = F.linear(x_seq, w_s).gather(1, src_idx)           # (B, M, d_h)
        h_d = F.linear(x_seq, w_d).gather(1, dst_idx)           # (B, M, d_h)
        h_t = F.linear(tail, w_t)                               # (B, M, d_h)
        h = F.silu(self.norm1(h_g + h_s + h_d + h_t))
        h = F.silu(self.fc2(h))
        return self.out(h).squeeze(-1)



def update_ema(ema_model: nn.Module, online_model: nn.Module, decay: float = 0.995) -> None:
    src = online_model.module if hasattr(online_model, "module") else online_model
    src = src._orig_mod if hasattr(src, "_orig_mod") else src
    ema_params = [p.data for p in ema_model.parameters()]
    src_params = [p.data for p in src.parameters()]
    if ema_params and ema_params[0].device.type == "cuda":
        torch._foreach_lerp_(ema_params, src_params, 1.0 - decay)
    else:
        for p_ema, p_on in zip(ema_params, src_params):
            p_ema.lerp_(p_on, 1.0 - decay)
