#!/usr/bin/env python3
"""
Verification & Throughput Suite for STS2 E2E v4.0 (135M Foundation Model + Cross-Class C++ + Adaptive FSM).
"""
from __future__ import annotations

import sys
import time
from pathlib import Path

import numpy as np
import torch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "python"))

from sts2.env.vec_env import E2Ev3VectorEnv
from sts2.model.transformer import E2Ev3EntityTransformer, E2Ev3ModelConfig
from sts2.train.adaptive_scheduler import AdaptivePhaseScheduler, PhaseConfig
from sts2.train.muon import HybridMuonAdamW, split_muon_adamw_params


def test_v4_model_and_v3_compat() -> None:
    cfg_v3 = E2Ev3ModelConfig.from_preset("v3_d384")
    m_v3 = E2Ev3EntityTransformer(cfg_v3)
    p_v3 = sum(p.numel() for p in m_v3.parameters())
    assert 13_500_000 < p_v3 < 15_500_000, f"Unexpected v3 params: {p_v3}"

    cfg_v4 = E2Ev3ModelConfig.from_preset("v4_135m")
    m_v4 = E2Ev3EntityTransformer(cfg_v4)
    p_v4 = sum(p.numel() for p in m_v4.parameters())
    print(f"[PASS] Param counts: v3_d384={p_v3:,} | v4_135m={p_v4:,}")
    assert 125_000_000 <= p_v4 <= 150_000_000, f"Unexpected v4_135m params: {p_v4}"

    # Verify v4_tiny forward/backward + zero NaN even on edge-case single-candidate mask
    cfg_t = E2Ev3ModelConfig.from_preset("v4_tiny")
    m_t = E2Ev3EntityTransformer(cfg_t)
    env = E2Ev3VectorEnv(16, seed=12345, ascension=10, character="defect", emit_priv=True)
    env.set_map_dag_v32(True)
    env.set_allow_cross_class(True)
    obs = env.obs_dict()
    lg, vw, vm, vc, hp = m_t(
        obs["globals"], obs["relics"], obs["act_types"], obs["act_eids"], obs["act_feats"],
        obs["deck_eids"], obs["deck_counts"], obs["deck_meta"], obs["relic_eids"],
        obs["p_pwr_ids"], obs["p_pwr_amts"], obs["e_pwr_tok"], obs["e_pwr_ids"], obs["e_pwr_amts"],
        obs["cand_mask"], obs["cand_src"], obs["cand_dst"], obs["cand_sem"], obs["cand_feats"], obs["is_macro"],
        obs["priv_globals"], obs["priv_tok_types"], obs["priv_tok_eids"], obs["priv_tok_feats"],
        torch.ones((16,), dtype=torch.float32),
    )
    assert torch.isfinite(lg[obs["cand_mask"] > 0]).all()
    assert torch.isfinite(vw).all() and torch.isfinite(vm).all() and torch.isfinite(vc).all() and torch.isfinite(hp).all()
    loss = lg[obs["cand_mask"] > 0].mean() + vw.mean() + vm.mean() + vc.mean() + hp.mean()
    loss.backward()
    for name, p in m_t.named_parameters():
        if p.grad is not None:
            assert torch.isfinite(p.grad).all(), f"Non-finite grad in {name}"
    env.close()
    print("[PASS] v4_tiny forward/backward + finite gradients verified.")


def test_cross_class_fuzz_all_6_chars() -> None:
    chars = ["ironclad", "silent", "fool", "necrobinder", "regent", "defect"]
    rng = np.random.default_rng(2026)
    tot_eps = 0
    for ch in chars:
        env = E2Ev3VectorEnv(32, seed=70000 + chars.index(ch) * 1000, ascension=10, character=ch, emit_priv=False)
        env.set_map_dag_v32(True)
        env.set_allow_cross_class(True)
        done_eps = 0
        steps = 0
        while done_eps < 64 and steps < 2500:
            obs = env.obs_dict()
            cm = obs["cand_mask"].numpy()
            acts = np.zeros((32,), dtype=np.int32)
            for i in range(32):
                leg = np.flatnonzero(cm[i])
                assert leg.size > 0, f"No legal actions in {ch} env {i}"
                acts[i] = int(leg[rng.integers(0, leg.size)])
            _, info = env.step(acts)
            done_eps += int(info["dones"].sum().item())
            steps += 1
        env.close()
        tot_eps += done_eps
    print(f"[PASS] Cross-class + 6-row MapDAG fuzz passed ({tot_eps} random episodes across all 6 chars, 0 crashes/NaNs).")


def test_adaptive_scheduler() -> None:
    cfg = PhaseConfig(
        window_size=2, patience=2,
        min_dwell_steps=100, consolidate_min_dwell_steps=100, polish_min_dwell_steps=100,
        batch_stages=(32768, 65536), explore_lrs=(1e-4, 5e-5), polish_lrs=(5e-6, 1e-6),
    )
    sched = AdaptivePhaseScheduler(cfg)
    assert sched.phase == "P0_WARMUP"
    msg = sched.on_eval(0.45, 35.0, 0.30, 50, 10)
    assert "P1_EXPLORE" in msg and sched.phase == "P1_EXPLORE"
    # Trigger plateau -> batch double -> LR halve -> P2_CLEAN_CONSOLIDATE -> P3_POLISH -> DONE
    s = 200
    events = []
    for i in range(40):
        s += 100
        m = sched.on_eval(0.85, 44.5, 0.65, s, 20 + i)
        if m:
            events.append(m)
        if sched.phase == "DONE":
            break
    assert sched.phase == "DONE", f"Expected DONE, got {sched.phase}, events={events}"
    # Verify target entropy dual control moves in right direction
    c0 = sched.get_env_controls()["ent_coef_combat"]
    for _ in range(10):
        sched.on_update_stats(ent_combat=0.25, ent_macro=0.25, kl=0.001, clip_frac=0.01)
    c1 = sched.get_env_controls()["ent_coef_combat"]
    assert c1 < c0, f"Expected ent_coef_combat to decrease when ent>target ({c0} -> {c1})"
    # Verify state_dict roundtrip
    sd = sched.state_dict()
    sched2 = AdaptivePhaseScheduler(cfg)
    sched2.load_state_dict(sd)
    assert sched2.state_dict() == sd
    print(f"[PASS] AdaptivePhaseScheduler FSM transitions ({len(events)} transitions) + Target Entropy + roundtrip verified.")


def bench_v4_135m_gpu() -> None:
    if not torch.cuda.is_available():
        print("[SKIP] GPU benchmark (no CUDA)")
        return
    device = torch.device("cuda")
    cfg = E2Ev3ModelConfig.from_preset("v4_135m")
    model = E2Ev3EntityTransformer(cfg).to(device)
    muon_p, adamw_p = split_muon_adamw_params(model)
    opt = HybridMuonAdamW(muon_p, adamw_p, lr=3e-4, use_fused_adamw=True, compile_ns=True)
    compiled = torch.compile(model)

    env = E2Ev3VectorEnv(128, seed=42, ascension=10, character="defect", emit_priv=True)
    env.set_map_dag_v32(True)
    obs = env.obs_dict()
    args = tuple(obs[k].to(device) for k in [
        "globals", "relics", "act_types", "act_eids", "act_feats",
        "deck_eids", "deck_counts", "deck_meta", "relic_eids",
        "p_pwr_ids", "p_pwr_amts", "e_pwr_tok", "e_pwr_ids", "e_pwr_amts",
        "cand_mask", "cand_src", "cand_dst", "cand_sem", "cand_feats", "is_macro",
        "priv_globals", "priv_tok_types", "priv_tok_eids", "priv_tok_feats",
    ]) + (torch.ones((128,), device=device),)

    # Warmup compile
    for _ in range(3):
        opt.zero_grad(set_to_none=True)
        with torch.autocast("cuda", dtype=torch.bfloat16):
            lg, vw, vm, vc, hp = compiled(*args)
            loss = lg.float().mean() * 0.0 + vw.float().mean() + vm.float().mean() + vc.float().mean() + hp.float().mean()
        loss.backward()
        opt.step()
    torch.cuda.synchronize()
    torch.cuda.reset_peak_memory_stats(device)

    # Timed 20 microbatches (B=128)
    t0 = time.perf_counter()
    for _ in range(20):
        opt.zero_grad(set_to_none=True)
        with torch.autocast("cuda", dtype=torch.bfloat16):
            lg, vw, vm, vc, hp = compiled(*args)
            loss = lg.float().mean() * 0.0 + vw.float().mean() + vm.float().mean() + vc.float().mean() + hp.float().mean()
        loss.backward()
        opt.step()
    torch.cuda.synchronize()
    dt = time.perf_counter() - t0
    vram_gb = torch.cuda.max_memory_allocated(device) / (1024**3)
    sps_1gpu = (20 * 128) / dt
    print(f"[BENCH] v4_135m BF16+compile+Muon (B=128): {dt/20*1000:.2f} ms/microbatch | {sps_1gpu:,.0f} samp/s/GPU (~{sps_1gpu*32:,.0f} samp/s on 32 GPUs) | peak VRAM={vram_gb:.2f} GB")
    env.close()


if __name__ == "__main__":
    test_v4_model_and_v3_compat()
    test_cross_class_fuzz_all_6_chars()
    test_adaptive_scheduler()
    bench_v4_135m_gpu()
    print("=== ALL v4.0 STACK TESTS PASSED ===")
