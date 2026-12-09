"""
Per-Character DDP-Synchronized Dynamic Pick-Rate Auto-Ban Manager for STS2 E2E v4.0.

Tracks exact offer/pick rates per card independently for each character (0..5 + mixed_all)
via `env.drain_pick_stats(719)` and computes dynamic ban weights:
    w_c = max(0, pick_rate_c - pick_thresh) ** power_gamma
so every character automatically bans its own over-relied-on crutch cards during
exploration, forcing secondary-archetype & cross-class resilience, then cleanly resets
to 0.0 for final unbanned WSD cooldown.
"""
from __future__ import annotations

from typing import Any

import numpy as np
import torch
import torch.distributed as dist

ALL_CHARS = ("defect", "ironclad", "silent", "regent", "necrobinder", "fool")
NUM_CARDS = 719


class MultiCharAutoBanManager:
    """Tracks independent EMA offer/pick counts for all 6 characters + pooled mixed_all."""

    def __init__(
        self,
        rank_char: str,
        decay: float = 0.92,
        pick_thresh: float = 0.45,
        power_gamma: float = 1.5,
        min_offers: float = 25.0,
        vocab_sz: int = NUM_CARDS,
    ) -> None:
        self.rank_char = rank_char
        self.slot = ALL_CHARS.index(rank_char) if rank_char in ALL_CHARS else len(ALL_CHARS)
        self.n_slots = len(ALL_CHARS) + 1  # 0..5 = pure chars, 6 = mixed_all
        self.decay = float(decay)
        self.pick_thresh = float(pick_thresh)
        self.power_gamma = float(power_gamma)
        self.min_offers = float(min_offers)
        self.vocab_sz = int(vocab_sz)
        self.ema_offered = np.zeros((self.n_slots, self.vocab_sz), dtype=np.float64)
        self.ema_picked = np.zeros((self.n_slots, self.vocab_sz), dtype=np.float64)

    def sync_and_update(
        self,
        env_halves: list[Any],
        device: torch.device,
        is_dist: bool,
    ) -> None:
        off = np.zeros((self.n_slots, self.vocab_sz), dtype=np.float64)
        pck = np.zeros((self.n_slots, self.vocab_sz), dtype=np.float64)
        for eh in env_halves:
            o, p = eh.drain_pick_stats(self.vocab_sz)
            off[self.slot] += o.astype(np.float64)
            pck[self.slot] += p.astype(np.float64)
        if is_dist and dist.is_initialized():
            buf = torch.from_numpy(np.stack([off, pck], axis=0)).to(device=device, dtype=torch.float64)
            dist.all_reduce(buf, op=dist.ReduceOp.SUM)
            arr = buf.cpu().numpy()
            off, pck = arr[0], arr[1]
        self.ema_offered = self.decay * self.ema_offered + off
        self.ema_picked = self.decay * self.ema_picked + pck

    def get_ban_pool_for_rank(self, max_cards: int = 48) -> tuple[list[int], list[float]]:
        if self.slot < len(ALL_CHARS):
            o_row = self.ema_offered[self.slot]
            p_row = self.ema_picked[self.slot]
        else:
            # mixed_all ranks sample from the union of all 6 characters' over-picked cards
            o_row = self.ema_offered.sum(axis=0)
            p_row = self.ema_picked.sum(axis=0)
        valid = o_row >= self.min_offers
        if not valid.any():
            return [], []
        rates = np.zeros((self.vocab_sz,), dtype=np.float64)
        rates[valid] = np.clip(p_row[valid] / np.maximum(1.0, o_row[valid]), 0.0, 1.0)
        excess = np.maximum(0.0, rates - self.pick_thresh)
        weights = np.power(excess, self.power_gamma)
        cand_ids = np.where(weights > 1e-6)[0]
        if cand_ids.size == 0:
            return [], []
        order = cand_ids[np.argsort(-weights[cand_ids])[:max_cards]]
        return [int(c) for c in order], [float(weights[c]) for c in order]

    def summary_str(self) -> str:
        parts = []
        for idx, ch in enumerate(ALL_CHARS):
            o_row = self.ema_offered[idx]
            p_row = self.ema_picked[idx]
            valid = o_row >= self.min_offers
            if not valid.any():
                continue
            rates = np.where(valid, p_row / np.maximum(1.0, o_row), 0.0)
            n_ban = int((rates > self.pick_thresh).sum())
            parts.append(f"{ch[:3]}:{n_ban}(max={rates.max()*100:.0f}%)")
        return " ".join(parts)
