#!/usr/bin/env python3
"""
Sharded 6-Character 1:1 Paired Benchmark for MCTS v4 Optimizations.
Exact bit-for-bit seed pairing with `/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/tf_bench_v33_256/`:
  base_seed = seed_base + ALL_CHARS.index(char) * 10_000_000
  wave_seed = base_seed + w * 100003   (for w in [wave_start, wave_start + wave_count))
"""
from __future__ import annotations

import argparse
import json
import math
import sys
from pathlib import Path
from typing import Any

import numpy as np
import torch

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT / "python") not in sys.path:
    sys.path.insert(0, str(ROOT / "python"))

from sts2.eval.search_eval import SearchEvaluatorV3, SearchSpecV3

ALL_CHARS = ("defect", "ironclad", "silent", "regent", "necrobinder", "fool")


def build_spec(arm: str) -> SearchSpecV3:
    if arm == "0ply":
        return SearchSpecV3(name="0ply", trigger="none", n_worlds=0, sims_per_world=0)
    if arm == "0ply_guard":
        return SearchSpecV3(name="0ply_guard", trigger="none", n_worlds=0, sims_per_world=0, use_dom_prune=1)

    # Default champion L4_hptb008 base config
    kw: dict[str, Any] = dict(
        name=arm,
        trigger="sel",
        p_thresh=0.85,
        n_worlds=8,
        sims_per_world=16,
        leaf_value="v_win",
        leaf_priv=1,
        c_puct=1.0,
        fpu_reduction=0.03,
        prior_temp=1.25,
        gamma_turn=0.9995,
        select_mode=5,
        select_param=0.008,
        use_tt=1,
        use_lethal=0,
        use_loop_ff=1,
        hp_tb_band=0.008,
        hp_tb_margin=0.010,
        hp_tb_min_v=0.75,
        use_dom_prune=0,
        use_tree_reuse=0,
        early_stop_min_sims=0,
        ext_sims_per_world=0,
        relic_scale=0.0,
    )

    # Presets
    if arm == "mcts_8x16":
        return SearchSpecV3(**kw)
    if arm == "v4_fast_8x16":
        kw.update(use_dom_prune=1, use_tree_reuse=1, early_stop_min_sims=6, ext_sims_per_world=0, relic_scale=0.0)
        return SearchSpecV3(**kw)
    if arm == "v4_adapt_8x12e24":
        kw.update(sims_per_world=12, use_dom_prune=1, use_tree_reuse=1, early_stop_min_sims=6, ext_sims_per_world=24, relic_scale=1.0)
        return SearchSpecV3(**kw)
    if arm == "v4_deep_8x16e32":
        kw.update(sims_per_world=16, use_dom_prune=1, use_tree_reuse=1, early_stop_min_sims=6, ext_sims_per_world=32, relic_scale=1.0)
        return SearchSpecV3(**kw)
    if arm == "v4_cpu_6x12e24":
        kw.update(n_worlds=6, sims_per_world=12, use_dom_prune=1, use_tree_reuse=1, early_stop_min_sims=6, ext_sims_per_world=24, relic_scale=1.0)
        return SearchSpecV3(**kw)
    if arm == "v5_clean_8x16_pub":
        kw.update(leaf_priv=0, use_auto_chain=1, use_dom_prune=1, use_tree_reuse=1, early_stop_min_sims=9, ext_sims_per_world=0, relic_scale=0.0)
        return SearchSpecV3(**kw)
    if arm == "v5_deep_8x16e32_pub":
        kw.update(leaf_priv=0, sims_per_world=16, use_auto_chain=1, use_dom_prune=1, use_tree_reuse=1, early_stop_min_sims=9, ext_sims_per_world=32, relic_scale=1.0)
        return SearchSpecV3(**kw)
    if arm == "v5_danger_8x16e32_pub":
        kw.update(trigger="sel_danger", leaf_priv=0, sims_per_world=16, use_auto_chain=1, use_dom_prune=1, use_tree_reuse=1, early_stop_min_sims=9, ext_sims_per_world=32, relic_scale=1.0, danger_v_thresh=0.72)
        return SearchSpecV3(**kw)
    if arm == "v6_antireg_8x24e48_pub":
        kw.update(
            leaf_priv=0, n_worlds=8, sims_per_world=24, ext_sims_per_world=48,
            use_auto_chain=1, use_dom_prune=1, use_tree_reuse=1, early_stop_min_sims=12,
            relic_scale=1.0, potion_prior_floor=0.06,
            select_mode=6, select_param=0.006, hp_tb_band=0.006, hp_tb_margin=0.010, hp_tb_min_v=0.85,
        )
        return SearchSpecV3(**kw)
    if arm == "v6_wide_12x16e32_pub":
        kw.update(
            leaf_priv=0, n_worlds=12, sims_per_world=16, ext_sims_per_world=32,
            use_auto_chain=1, use_dom_prune=1, use_tree_reuse=1, early_stop_min_sims=10,
            relic_scale=1.0, potion_prior_floor=0.06,
            select_mode=6, select_param=0.006, hp_tb_band=0.006, hp_tb_margin=0.010, hp_tb_min_v=0.85,
        )
        return SearchSpecV3(**kw)
    if arm == "v6_fast_8x16e32_pub":
        kw.update(
            leaf_priv=0, n_worlds=8, sims_per_world=16, ext_sims_per_world=32,
            use_auto_chain=1, use_dom_prune=1, use_tree_reuse=1, early_stop_min_sims=10,
            relic_scale=1.0, potion_prior_floor=0.06,
            select_mode=6, select_param=0.006, hp_tb_band=0.006, hp_tb_margin=0.010, hp_tb_min_v=0.85,
        )
        return SearchSpecV3(**kw)
    if arm == "v7_bossdeep_8x12e24_b32e64_pub":
        # MCTS v7 Balanced-Fast Champion: fast hallways (12->24), 4x deep Bosses (32->64),
        # Final-Boss hp_tb OFF, sel_danger, proven select_mode=5, auto_chain + reuse + laser_dom + relic_priming + macro_1ply!
        kw.update(
            trigger="sel_danger", danger_v_thresh=0.72,
            leaf_priv=0, n_worlds=8, sims_per_world=12, ext_sims_per_world=24,
            boss_base_sims=32, boss_ext_sims=64,
            use_auto_chain=1, use_dom_prune=1, use_tree_reuse=1, early_stop_min_sims=0,
            relic_scale=1.0, potion_prior_floor=0.05,
            select_mode=5, select_param=0.008, hp_tb_band=0.008, hp_tb_margin=0.010, hp_tb_min_v=0.80,
            macro_1ply_kl=0.012,
        )
        return SearchSpecV3(**kw)
    if arm == "v7_bossdeep_nomac_8x12e24_b32e64_pub":
        # Exact same as v7_bossdeep WITHOUT macro_1ply (clean ablation!)
        kw.update(
            trigger="sel_danger", danger_v_thresh=0.72,
            leaf_priv=0, n_worlds=8, sims_per_world=12, ext_sims_per_world=24,
            boss_base_sims=32, boss_ext_sims=64,
            use_auto_chain=1, use_dom_prune=1, use_tree_reuse=1, early_stop_min_sims=0,
            relic_scale=1.0, potion_prior_floor=0.05,
            select_mode=5, select_param=0.008, hp_tb_band=0.008, hp_tb_margin=0.010, hp_tb_min_v=0.80,
            macro_1ply_kl=0.0,
        )
        return SearchSpecV3(**kw)
    if arm == "v7_ultra_12x16e32_b32e64_pub":
        # Ultra-Strong 12-World Deep Champion: 12 worlds x (16->32 hallways, 32->64 Bosses) + macro_1ply + sel_danger!
        kw.update(
            trigger="sel_danger", danger_v_thresh=0.72,
            leaf_priv=0, n_worlds=12, sims_per_world=16, ext_sims_per_world=32,
            boss_base_sims=32, boss_ext_sims=64,
            use_auto_chain=1, use_dom_prune=1, use_tree_reuse=1, early_stop_min_sims=0,
            relic_scale=1.0, potion_prior_floor=0.05,
            select_mode=5, select_param=0.008, hp_tb_band=0.008, hp_tb_margin=0.010, hp_tb_min_v=0.80,
            macro_1ply_kl=0.012,
        )
        return SearchSpecV3(**kw)
    if arm == "v7_wide_12x16e32_b32e64_nomac_pub":
        kw.update(
            trigger="sel_danger", danger_v_thresh=0.72,
            leaf_priv=0, n_worlds=12, sims_per_world=16, ext_sims_per_world=32,
            boss_base_sims=32, boss_ext_sims=64,
            use_auto_chain=1, use_dom_prune=1, use_tree_reuse=1, early_stop_min_sims=0,
            relic_scale=1.0, potion_prior_floor=0.05,
            select_mode=5, select_param=0.008, hp_tb_band=0.008, hp_tb_margin=0.010, hp_tb_min_v=0.80,
            macro_1ply_kl=0.0,
        )
        return SearchSpecV3(**kw)
    if arm == "v7_clean_12x16e32_b32e64_norel_pub":
        # Pure deep+wide MCTS ablation (no dom_prune, no relic_scale, no potion_floor -> exact controlled comparison vs R4-2!)
        kw.update(
            trigger="sel_danger", danger_v_thresh=0.72,
            leaf_priv=0, n_worlds=12, sims_per_world=16, ext_sims_per_world=32,
            boss_base_sims=32, boss_ext_sims=64,
            use_auto_chain=1, use_dom_prune=0, use_tree_reuse=1, early_stop_min_sims=0,
            relic_scale=0.0, potion_prior_floor=0.0,
            select_mode=5, select_param=0.008, hp_tb_band=0.008, hp_tb_margin=0.010, hp_tb_min_v=0.80,
            macro_1ply_kl=0.0,
        )
        return SearchSpecV3(**kw)
    if arm == "v8_fast_8x12e24_b24e40_es10_pub":
        kw.update(
            trigger="sel_danger", danger_v_thresh=0.72,
            leaf_priv=0, leaf_value="v_win", w_hp=0.0,
            n_worlds=8, sims_per_world=12, ext_sims_per_world=24,
            boss_base_sims=24, boss_ext_sims=40,
            use_auto_chain=1, use_dom_prune=1, use_tree_reuse=1, early_stop_min_sims=10,
            relic_scale=1.0, potion_prior_floor=0.0,
            select_mode=5, select_param=0.008, hp_tb_band=0.008, hp_tb_margin=0.010, hp_tb_min_v=0.75,
        )
        return SearchSpecV3(**kw)
    if arm == "v8_whp03_8x12e24_b24e40_es10_pub":
        # HP-Guided PUCT (leaf_value="v_win_hp", w_hp=0.03): fixes saturated V_win flatness INSIDE PUCT!
        kw.update(
            trigger="sel_danger", danger_v_thresh=0.72,
            leaf_priv=0, leaf_value="v_win_hp", w_hp=0.03,
            n_worlds=8, sims_per_world=12, ext_sims_per_world=24,
            boss_base_sims=24, boss_ext_sims=40,
            use_auto_chain=1, use_dom_prune=1, use_tree_reuse=1, early_stop_min_sims=10,
            relic_scale=1.0, potion_prior_floor=0.0,
            select_mode=5, select_param=0.008, hp_tb_band=0.008, hp_tb_margin=0.010, hp_tb_min_v=0.75,
        )
        return SearchSpecV3(**kw)
    if arm == "v8_whp03_12x16e32_b24e48_es12_pub":
        # Heavyweight 12-World HP-Guided PUCT Champion!
        kw.update(
            trigger="sel_danger", danger_v_thresh=0.72,
            leaf_priv=0, leaf_value="v_win_hp", w_hp=0.03,
            n_worlds=12, sims_per_world=16, ext_sims_per_world=32,
            boss_base_sims=24, boss_ext_sims=48,
            use_auto_chain=1, use_dom_prune=1, use_tree_reuse=1, early_stop_min_sims=12,
            relic_scale=1.0, potion_prior_floor=0.0,
            select_mode=5, select_param=0.008, hp_tb_band=0.008, hp_tb_margin=0.010, hp_tb_min_v=0.75,
        )
        return SearchSpecV3(**kw)
    if arm == "v9_guard_only_0ply":
        # Pure 0ply + 0%-FP Zero-Death Survival Guard + Final-Boss Lethal + Skill Guard + Post-Lethal Relic Upgrader (0 extra NN calls!)
        return SearchSpecV3(
            name=arm, trigger="none", n_worlds=0, sims_per_world=0,
            use_dom_prune=1, use_zero_death=1, use_final_lethal=1, use_lethal_upgrade=1,
        )
    if arm == "v9_clean_8x16_pub":
        # Clean 8x16 public + auto_chain + equal-world tree_reuse + Zero-Death + Final-Boss Lethal + Lethal Upgrader (NO sel_danger!)
        kw.update(
            trigger="sel", p_thresh=0.85,
            leaf_priv=0, n_worlds=8, sims_per_world=16, ext_sims_per_world=0,
            use_auto_chain=1, use_dom_prune=1, use_tree_reuse=1, early_stop_min_sims=0,
            relic_scale=1.0,
            use_zero_death=1, use_final_lethal=1, use_lethal_upgrade=1,
            select_mode=5, select_param=0.008, hp_tb_band=0.008, hp_tb_margin=0.010, hp_tb_min_v=0.75,
        )
        return SearchSpecV3(**kw)
    if arm == "v9_clean_8x16e32_b24e48_pub":
        # Balanced CPU INT8 Champion (~80-90% NN/ep of 8x16!): Equal-World tree_reuse + auto_chain + Zero-Death + Final-Boss Lethal + Boss 24->48 (NO dom, NO lu!)
        kw.update(
            trigger="sel", p_thresh=0.85,
            leaf_priv=0, n_worlds=8, sims_per_world=16, ext_sims_per_world=32,
            boss_base_sims=24, boss_ext_sims=48,
            use_auto_chain=1, use_dom_prune=0, use_tree_reuse=1, early_stop_min_sims=10,
            relic_scale=1.0,
            use_zero_death=1, use_final_lethal=1, use_lethal_upgrade=0,
            select_mode=5, select_param=0.008, hp_tb_band=0.008, hp_tb_margin=0.010, hp_tb_min_v=0.75,
        )
        return SearchSpecV3(**kw)
    if arm == "v9_ultra_12x16e32_b32e64_pub":
        # Heavyweight 12-World Champion: sel_danger(0.65) + 12x(16->32, Boss 32->64) + Equal-World reuse + auto_chain + Zero-Death + Final-Boss Lethal (NO es, NO dom, NO lu!)
        kw.update(
            trigger="sel_danger", danger_v_thresh=0.65, p_thresh=0.85,
            leaf_priv=0, n_worlds=12, sims_per_world=16, ext_sims_per_world=32,
            boss_base_sims=32, boss_ext_sims=64,
            use_auto_chain=1, use_dom_prune=0, use_tree_reuse=1, early_stop_min_sims=0,
            relic_scale=1.0,
            use_zero_death=1, use_final_lethal=1, use_lethal_upgrade=0,
            select_mode=5, select_param=0.008, hp_tb_band=0.008, hp_tb_margin=0.010, hp_tb_min_v=0.75,
        )
        return SearchSpecV3(**kw)
    if arm == "v9_fast_8x12e24_b16e32_pub":
        # Ultra-Fast CPU INT8 Champion (~55% NN/ep of 8x16!): sel + 8x(12->24, Boss 16->32) + Equal-World reuse + auto_chain + Zero-Death + Final-Boss Lethal!
        kw.update(
            trigger="sel", p_thresh=0.85,
            leaf_priv=0, n_worlds=8, sims_per_world=12, ext_sims_per_world=24,
            boss_base_sims=16, boss_ext_sims=32,
            use_auto_chain=1, use_dom_prune=0, use_tree_reuse=1, early_stop_min_sims=8,
            relic_scale=1.0,
            use_zero_death=1, use_final_lethal=1, use_lethal_upgrade=0,
            select_mode=5, select_param=0.008, hp_tb_band=0.008, hp_tb_margin=0.010, hp_tb_min_v=0.75,
        )
        return SearchSpecV3(**kw)
    if arm == "v10_fast_8x16_eot1_pub":
        # MCTS v10 4x-Faster Breakthrough (~25% NN/ep of 8x16!): Anti-Clairvoyance max_eot_depth=1 + ac + Equal-World reuse + zd + fl!
        kw.update(
            trigger="sel", p_thresh=0.85,
            leaf_priv=0, n_worlds=8, sims_per_world=16, ext_sims_per_world=0,
            max_eot_depth=1,
            use_auto_chain=1, use_dom_prune=0, use_tree_reuse=1, early_stop_min_sims=0,
            relic_scale=0.0,
            use_zero_death=1, use_final_lethal=1, use_lethal_upgrade=0,
            select_mode=5, select_param=0.008, hp_tb_band=0.008, hp_tb_margin=0.010, hp_tb_min_v=0.75,
        )
        return SearchSpecV3(**kw)
    if arm == "v10_wide_16x24_eot1_pub":
        # MCTS v10 Wide-PIMC + Anti-Clairvoyance + Anti-OOD Prior (~55% NN/ep of 8x16!): 16x24 + eot1 + pt=1.00 + cp=0.8 + ac + reuse + zd + fl + relic_scale=1.0!
        kw.update(
            trigger="sel", p_thresh=0.85,
            leaf_priv=0, n_worlds=16, sims_per_world=24, ext_sims_per_world=0,
            max_eot_depth=1, prior_temp=1.00, c_puct=0.8,
            use_auto_chain=1, use_dom_prune=0, use_tree_reuse=1, early_stop_min_sims=0,
            relic_scale=1.0,
            use_zero_death=1, use_final_lethal=1, use_lethal_upgrade=0,
            select_mode=5, select_param=0.008, hp_tb_band=0.008, hp_tb_margin=0.010, hp_tb_min_v=0.75,
        )
        return SearchSpecV3(**kw)
    if arm == "v10_champ_16x24_b32_eot1_danger_pub":
        # MCTS v10 Heavyweight 6-Char Champion (~70% NN/ep of 8x16!): sel_danger(0.68) + 16x(24, Boss 32) + eot1 + pt=1.00 + cp=0.8 + ac + reuse + zd + fl + relic_scale=1.0!
        kw.update(
            trigger="sel_danger", danger_v_thresh=0.68, p_thresh=0.85,
            leaf_priv=0, n_worlds=16, sims_per_world=24, ext_sims_per_world=0,
            boss_base_sims=32, boss_ext_sims=0,
            max_eot_depth=1, prior_temp=1.00, c_puct=0.8,
            use_auto_chain=1, use_dom_prune=0, use_tree_reuse=1, early_stop_min_sims=0,
            relic_scale=1.0,
            use_zero_death=1, use_final_lethal=1, use_lethal_upgrade=0,
            select_mode=5, select_param=0.008, hp_tb_band=0.008, hp_tb_margin=0.010, hp_tb_min_v=0.75,
        )
        return SearchSpecV3(**kw)
    if arm == "v10_hybrid_16x16_eot1_beot0_pub":
        # MCTS v10 Hybrid-Horizon Champion (~60-70% NN/ep of 8x16!):
        #   Hallways/Elites: 16x16 + Anti-Clairvoyance eot1 (2x wider, 3x faster, zero hallway clairvoyance!)
        #   Bosses:          16x16 + unlimited horizon (beot0, capped at S=16 to prevent deep-tree OOD regressions!)
        #   + ac + Equal-World tree_reuse + Zero-Death + Final-Boss Lethal + relic_scale=1.0 + select_mode=5 + hp_tb!
        kw.update(
            trigger="sel", p_thresh=0.85,
            leaf_priv=0, n_worlds=16, sims_per_world=16, ext_sims_per_world=0,
            boss_base_sims=16, boss_ext_sims=0,
            max_eot_depth=1, boss_max_eot_depth=0,
            use_auto_chain=1, use_dom_prune=0, use_tree_reuse=1, early_stop_min_sims=0,
            relic_scale=1.0,
            use_zero_death=1, use_final_lethal=1, use_lethal_upgrade=0,
            select_mode=5, select_param=0.008, hp_tb_band=0.008, hp_tb_margin=0.010, hp_tb_min_v=0.75,
        )
        return SearchSpecV3(**kw)
    if arm == "v10_hybrid_16x16_b24_eot1_beot2_pub":
        # MCTS v10 Hybrid-Horizon 2-Turn Boss Champion (~55-65% NN/ep of 8x16!):
        #   Hallways/Elites: 16x16 + eot1
        #   Bosses:          16x24 + beot2 (2-turn Boss setup horizon, zero Turn 3+ clairvoyance!)
        #   + sel_danger(0.65) + ac + Equal-World tree_reuse + Zero-Death + Final-Boss Lethal + relic_scale=1.0!
        kw.update(
            trigger="sel_danger", danger_v_thresh=0.65, p_thresh=0.85,
            leaf_priv=0, n_worlds=16, sims_per_world=16, ext_sims_per_world=0,
            boss_base_sims=24, boss_ext_sims=0,
            max_eot_depth=1, boss_max_eot_depth=2,
            use_auto_chain=1, use_dom_prune=0, use_tree_reuse=1, early_stop_min_sims=0,
            relic_scale=1.0,
            use_zero_death=1, use_final_lethal=1, use_lethal_upgrade=0,
            select_mode=5, select_param=0.008, hp_tb_band=0.008, hp_tb_margin=0.010, hp_tb_min_v=0.75,
        )
        return SearchSpecV3(**kw)
    if arm == "v10_wide_16x16_eot1_pub":
        # MCTS v10 Pure-eot1 Wide 16x16 (~45% NN/ep of 8x16 = 2.2x FASTER!): 2x wider PIMC + eot1 everywhere + ac + reuse + zd + fl + relic_scale=1.0!
        kw.update(
            trigger="sel", p_thresh=0.85,
            leaf_priv=0, n_worlds=16, sims_per_world=16, ext_sims_per_world=0,
            max_eot_depth=1, boss_max_eot_depth=1,
            use_auto_chain=1, use_dom_prune=0, use_tree_reuse=1, early_stop_min_sims=0,
            relic_scale=1.0,
            use_zero_death=1, use_final_lethal=1, use_lethal_upgrade=0,
            select_mode=5, select_param=0.008, hp_tb_band=0.008, hp_tb_margin=0.010, hp_tb_min_v=0.75,
        )
        return SearchSpecV3(**kw)
    if arm == "v11_0ply_base":
        return SearchSpecV3(
            name=arm, trigger="none", n_worlds=0, sims_per_world=0,
            use_dom_prune=0, use_zero_death=1, use_final_lethal=1, use_lethal_upgrade=0,
        )
    if arm == "v11_0ply":
        return SearchSpecV3(
            name=arm, trigger="none", n_worlds=0, sims_per_world=0,
            use_dom_prune=2, use_zero_death=1, use_final_lethal=1, use_lethal_upgrade=1,
        )
    if arm == "v11_0ply_nolu":
        return SearchSpecV3(
            name=arm, trigger="none", n_worlds=0, sims_per_world=0,
            use_dom_prune=2, use_zero_death=1, use_final_lethal=1, use_lethal_upgrade=0,
        )
    if arm == "v11_fast_mcts_base":
        # Ultra-fast ~60s MCTS arm for rapid <3min GPU iterations (4w x 8 sims, Boss 4w x 16, sm7, hp_tb)
        kw.update(
            trigger="sel", p_thresh=0.85,
            leaf_priv=0, n_worlds=4, sims_per_world=8, ext_sims_per_world=12,
            boss_base_sims=12, boss_ext_sims=20,
            max_eot_depth=1, boss_max_eot_depth=0,
            use_auto_chain=1, use_dom_prune=0, use_tree_reuse=1, early_stop_min_sims=4,
            relic_scale=1.0,
            use_zero_death=1, use_final_lethal=1, use_lethal_upgrade=0,
            select_mode=7, select_param=0.008, hp_tb_band=0.008, hp_tb_margin=0.010, hp_tb_min_v=0.75,
        )
        return SearchSpecV3(**kw)
    if arm == "v11_fast_mcts":
        kw.update(
            trigger="sel", p_thresh=0.85,
            leaf_priv=0, n_worlds=4, sims_per_world=8, ext_sims_per_world=12,
            boss_base_sims=12, boss_ext_sims=20,
            max_eot_depth=1, boss_max_eot_depth=0,
            use_auto_chain=1, use_dom_prune=2, use_tree_reuse=1, early_stop_min_sims=4,
            relic_scale=1.0,
            use_zero_death=1, use_final_lethal=1, use_lethal_upgrade=0,
            select_mode=7, select_param=0.008, hp_tb_band=0.008, hp_tb_margin=0.010, hp_tb_min_v=0.75,
        )
        return SearchSpecV3(**kw)
    if arm == "v11_live_p0_base":
        # Exact Live MOD Profile 0 baseline WITHOUT v11.1 tactical guards (controlled A/B base)
        kw.update(
            trigger="sel", p_thresh=0.85,
            leaf_priv=0, n_worlds=12, sims_per_world=16, ext_sims_per_world=24,
            boss_base_sims=24, boss_ext_sims=48,
            max_eot_depth=1, boss_max_eot_depth=0,
            use_auto_chain=1, use_dom_prune=0, use_tree_reuse=1, early_stop_min_sims=8,
            relic_scale=1.0,
            use_zero_death=1, use_final_lethal=1, use_lethal_upgrade=0,
            select_mode=7, select_param=0.008, hp_tb_band=0.008, hp_tb_margin=0.010, hp_tb_min_v=0.75,
        )
        return SearchSpecV3(**kw)
    if arm == "v11_live_p0":
        # Exact Live MOD Profile 0 WITH v12.2 tactical guards (use_dom_prune=2, lu=0!)
        kw.update(
            trigger="sel", p_thresh=0.85,
            leaf_priv=0, n_worlds=12, sims_per_world=16, ext_sims_per_world=24,
            boss_base_sims=24, boss_ext_sims=48,
            max_eot_depth=1, boss_max_eot_depth=0,
            use_auto_chain=1, use_dom_prune=2, use_tree_reuse=1, early_stop_min_sims=8,
            relic_scale=1.0,
            use_zero_death=1, use_final_lethal=1, use_lethal_upgrade=0,
            select_mode=7, select_param=0.008, hp_tb_band=0.008, hp_tb_margin=0.010, hp_tb_min_v=0.75,
        )
        return SearchSpecV3(**kw)
    if arm == "v12_live_p0_boss":
        # Iso-compute Hallway/Elite (16x12->20 = 192->320) + Boss-Boosted 16x(32->64 = 512->1024, +78% Boss budget!)
        kw.update(
            trigger="sel", p_thresh=0.85,
            leaf_priv=0, n_worlds=16, sims_per_world=12, ext_sims_per_world=20,
            boss_base_sims=32, boss_ext_sims=64,
            max_eot_depth=1, boss_max_eot_depth=0,
            use_auto_chain=1, use_dom_prune=2, use_tree_reuse=1, early_stop_min_sims=8,
            relic_scale=1.0,
            use_zero_death=1, use_final_lethal=1, use_lethal_upgrade=0,
            select_mode=7, select_param=0.008, hp_tb_band=0.008, hp_tb_margin=0.010, hp_tb_min_v=0.75,
        )
        return SearchSpecV3(**kw)
    if arm == "v12_live_p0_danger":
        # Live MOD Profile 0 + v12.0 tactical guards + danger-gated MCTS (V_win < 0.65 forces search even when p>=0.85!)
        kw.update(
            trigger="sel_danger", danger_v_thresh=0.65, p_thresh=0.85,
            leaf_priv=0, n_worlds=12, sims_per_world=16, ext_sims_per_world=24,
            boss_base_sims=24, boss_ext_sims=48,
            max_eot_depth=1, boss_max_eot_depth=0,
            use_auto_chain=1, use_dom_prune=2, use_tree_reuse=1, early_stop_min_sims=8,
            relic_scale=1.0,
            use_zero_death=1, use_final_lethal=1, use_lethal_upgrade=0,
            select_mode=7, select_param=0.008, hp_tb_band=0.008, hp_tb_margin=0.010, hp_tb_min_v=0.75,
        )
        return SearchSpecV3(**kw)
    if arm == "v11_ultra_hybrid_12w_pub":
        # MCTS v11 Champion Candidate (~100-115% NN/ep of 8x16 — HALF of v9_ultra!):
        #   Hallways/Elites: 12x(16->24) + Anti-Clairvoyance eot1 (3x faster, zero hallway clairvoyance!)
        #   Bosses:          12x(32->64) + beot0 (exact v9_ultra Boss powerhouse: Regent 96.1%, Necro 93.0%, Defect 94.1% +1.82 dHP!)
        #   + sel_danger(0.65) + ac + Equal-World tree_reuse + Zero-Death + Final-Boss Lethal + relic_scale=1.0!
        kw.update(
            trigger="sel_danger", danger_v_thresh=0.65, p_thresh=0.85,
            leaf_priv=0, n_worlds=12, sims_per_world=16, ext_sims_per_world=24,
            boss_base_sims=32, boss_ext_sims=64,
            max_eot_depth=1, boss_max_eot_depth=0,
            use_auto_chain=1, use_dom_prune=0, use_tree_reuse=1, early_stop_min_sims=0,
            relic_scale=1.0,
            use_zero_death=1, use_final_lethal=1, use_lethal_upgrade=0,
            select_mode=5, select_param=0.008, hp_tb_band=0.008, hp_tb_margin=0.010, hp_tb_min_v=0.75,
        )
        return SearchSpecV3(**kw)
    if arm == "v11_wide_hybrid_16w_pub":
        # MCTS v11 16-World Iso-Compute Hybrid Champion (exact same total sims as v11_ultra_hybrid_12w, 33% wider, 25% shallower!):
        #   Hallways/Elites: 16x(12->20) + Anti-Clairvoyance eot1 (B=16 optimal CPU INT8 batch, 3x faster!)
        #   Bosses:          16x(24->48) + beot0 (384->768 total sims, lower draw variance & less S=64 OOD!)
        #   + sel_danger(0.65) + ac + Equal-World tree_reuse + Zero-Death + Final-Boss Lethal + relic_scale=1.0!
        kw.update(
            trigger="sel_danger", danger_v_thresh=0.65, p_thresh=0.85,
            leaf_priv=0, n_worlds=16, sims_per_world=12, ext_sims_per_world=20,
            boss_base_sims=24, boss_ext_sims=48,
            max_eot_depth=1, boss_max_eot_depth=0,
            use_auto_chain=1, use_dom_prune=0, use_tree_reuse=1, early_stop_min_sims=0,
            relic_scale=1.0,
            use_zero_death=1, use_final_lethal=1, use_lethal_upgrade=0,
            select_mode=5, select_param=0.008, hp_tb_band=0.008, hp_tb_margin=0.010, hp_tb_min_v=0.75,
        )
        return SearchSpecV3(**kw)
    if arm == "v11_sm7_hybrid_12w_pub":
        # MCTS v11 + select_mode=7 Anti-Noise Hysteresis Flip Guard!
        kw.update(
            trigger="sel_danger", danger_v_thresh=0.65, p_thresh=0.85,
            leaf_priv=0, n_worlds=12, sims_per_world=16, ext_sims_per_world=24,
            boss_base_sims=32, boss_ext_sims=64,
            max_eot_depth=1, boss_max_eot_depth=0,
            use_auto_chain=1, use_dom_prune=0, use_tree_reuse=1, early_stop_min_sims=0,
            relic_scale=1.0,
            use_zero_death=1, use_final_lethal=1, use_lethal_upgrade=0,
            select_mode=7, select_param=0.008, hp_tb_band=0.008, hp_tb_margin=0.010, hp_tb_min_v=0.75,
        )
        return SearchSpecV3(**kw)
    if arm == "v12_fast_hybrid_8x16_sm7_pub":
        # MCTS v12 Fast Hybrid-Horizon Champion (~55-65% NN/ep of 8x16 = ~1.7x FASTER than 8x16!):
        #   Hallways/Elites: 8x16 + Anti-Clairvoyance eot1 (3x faster!)
        #   Bosses:          8x(16->32) + full horizon beot0 (eliminates Defect/Fool Boss drops!)
        #   + ac + Equal-World reuse + Zero-Death + Final-Boss Lethal + relic_scale=1.0 + select_mode=7 + hp_tb!
        kw.update(
            trigger="sel", p_thresh=0.85,
            leaf_priv=0, n_worlds=8, sims_per_world=16, ext_sims_per_world=0,
            boss_base_sims=16, boss_ext_sims=32,
            max_eot_depth=1, boss_max_eot_depth=0,
            use_auto_chain=1, use_dom_prune=0, use_tree_reuse=1, early_stop_min_sims=8,
            relic_scale=1.0,
            use_zero_death=1, use_final_lethal=1, use_lethal_upgrade=0,
            select_mode=7, select_param=0.008, hp_tb_band=0.008, hp_tb_margin=0.010, hp_tb_min_v=0.75,
        )
        return SearchSpecV3(**kw)
    if arm == "v13_sweetspot_12w_b16e32_sm5_pub":
        # MCTS v13 Iso-Compute Sweet-Spot Champion (~95% NN/ep of 8x16, 2x faster on CPU INT8!):
        #   Synthesis of Rounds 1-9:
        #   - trigger="sel" (NO sel_danger -> zero Silent/Ironclad high-conf overrides!)
        #   - Hallways/Elites: 12x16 + Anti-Clairvoyance eot1 (zero hallway clairvoyance, 3x faster!)
        #   - Bosses:          12x(16->32) + beot0 (capped at 32 -> zero S=64 OOD Critic max-bias!)
        #   - select_mode=5 + hp_tb + Equal-World reuse + ac + Zero-Death + Final-Boss Lethal + relic_scale=1.0 + pub!
        kw.update(
            trigger="sel", p_thresh=0.85,
            leaf_priv=0, n_worlds=12, sims_per_world=16, ext_sims_per_world=0,
            boss_base_sims=16, boss_ext_sims=32,
            max_eot_depth=1, boss_max_eot_depth=0,
            use_auto_chain=1, use_dom_prune=0, use_tree_reuse=1, early_stop_min_sims=0,
            relic_scale=1.0,
            use_zero_death=1, use_final_lethal=1, use_lethal_upgrade=0,
            select_mode=5, select_param=0.008, hp_tb_band=0.008, hp_tb_margin=0.010, hp_tb_min_v=0.75,
        )
        return SearchSpecV3(**kw)
    if arm == "mcts_8x16_pub":
        # Exact mcts_8x16 baseline with pure public CPU INT8 leaf_priv=0 (apples-to-apples public control!)
        return SearchSpecV3(
            name="mcts_8x16_pub", trigger="sel", p_thresh=0.85,
            n_worlds=8, sims_per_world=16, leaf_priv=0,
            select_mode=5, select_param=0.008,
            hp_tb_band=0.008, hp_tb_margin=0.010, hp_tb_min_v=0.75,
        )
    if arm == "0ply_mac1ply":
        return SearchSpecV3(name="0ply_mac1ply", trigger="none", n_worlds=0, sims_per_world=0, macro_1ply_kl=0.012)
    if arm == "v4_cpu_4x12e24":
        kw.update(n_worlds=4, sims_per_world=12, use_dom_prune=1, use_tree_reuse=1, early_stop_min_sims=6, ext_sims_per_world=24, relic_scale=1.0)
        return SearchSpecV3(**kw)

    # Generic token parser: e.g. mcts_w8_s12_e24_es6_dom_reuse_rel25_p90_ac_danger
    for tok in arm.split("_"):
        if tok.startswith("w") and tok[1:].isdigit():
            kw["n_worlds"] = int(tok[1:])
        elif tok.startswith("s") and tok[1:].isdigit():
            kw["sims_per_world"] = int(tok[1:])
        elif tok.startswith("e") and tok[1:].isdigit():
            kw["ext_sims_per_world"] = int(tok[1:])
        elif tok.startswith("es") and tok[2:].isdigit():
            kw["early_stop_min_sims"] = int(tok[2:])
        elif tok.startswith("bb") and tok[2:].isdigit():
            kw["boss_base_sims"] = int(tok[2:])
        elif tok.startswith("be") and tok[2:].isdigit():
            kw["boss_ext_sims"] = int(tok[2:])
        elif tok.startswith("cp") and tok[2:].isdigit():
            kw["c_puct"] = int(tok[2:]) / 10.0
        elif tok.startswith("pt") and tok[2:].isdigit():
            kw["prior_temp"] = int(tok[2:]) / 100.0
        elif tok == "dom":
            kw["use_dom_prune"] = 1
        elif tok == "reuse":
            kw["use_tree_reuse"] = 1
        elif tok == "ac":
            kw["use_auto_chain"] = 1
        elif tok == "zd":
            kw["use_zero_death"] = 1
        elif tok == "fl":
            kw["use_final_lethal"] = 1
        elif tok == "lu":
            kw["use_lethal_upgrade"] = 1
        elif tok.startswith("eot") and tok[3:].isdigit():
            kw["max_eot_depth"] = int(tok[3:])
        elif tok.startswith("beot") and tok[4:].isdigit():
            kw["boss_max_eot_depth"] = int(tok[4:])
        elif tok == "sm7":
            kw["select_mode"] = 7
        elif tok == "danger":
            kw["trigger"] = "sel_danger"
        elif tok.startswith("rel") and tok[3:].isdigit():
            kw["relic_scale"] = int(tok[3:]) / 100.0
        elif tok.startswith("p") and tok[1:].isdigit():
            kw["p_thresh"] = int(tok[1:]) / 100.0
        elif tok == "pub":
            kw["leaf_priv"] = 0
        elif tok == "all":
            kw["trigger"] = "all"
    return SearchSpecV3(**kw)


def main() -> None:
    p = argparse.ArgumentParser()
    p.add_argument(
        "--ckpt",
        type=str,
        default="/mnt/vepfs/base2/wangzeyuan/sts2_sim/logs/e2e_v41_stage8_v115_eval/fine_alpha/emb_soup_v41_s8final_a055.pt",
    )
    p.add_argument("--char", type=str, required=True, choices=ALL_CHARS)
    p.add_argument("--arm", type=str, required=True)
    p.add_argument("--n-envs", type=int, default=128)
    p.add_argument("--wave-start", type=int, default=0)
    p.add_argument("--wave-count", type=int, default=2)
    p.add_argument("--seed-base", type=int, default=12_100_001)
    p.add_argument("--out-json", type=str, required=True)
    p.add_argument("--audit-json", type=str, default="")
    args = p.parse_args()

    device = torch.device("cuda:0" if torch.cuda.is_available() else "cpu")
    ev = SearchEvaluatorV3(Path(args.ckpt), device=device, use_ema=True, use_bf16=True)

    c_idx = ALL_CHARS.index(args.char)
    base_seed = args.seed_base + c_idx * 10_000_000
    wave_seeds = [base_seed + w * 100003 for w in range(args.wave_start, args.wave_start + args.wave_count)]

    spec = build_spec(args.arm)
    r = ev.run_multi_seed(
        spec,
        seeds=wave_seeds,
        eps_per_seed=args.n_envs,
        n_envs=args.n_envs,
        ascension=10,
        character=args.char,
        audit_json_path=args.audit_json or None,
    )

    wons = np.asarray(r["episode_won"], dtype=np.int32)
    hps = np.asarray(r["episode_end_hp"], dtype=np.int32)
    floors = np.asarray(r["episode_floor"], dtype=np.int32)
    out = {
        "char": args.char,
        "arm": args.arm,
        "wave_start": args.wave_start,
        "wave_count": args.wave_count,
        "n_envs": args.n_envs,
        "wave_seeds": wave_seeds,
        "n": int(wons.size),
        "wins": int(wons.sum()),
        "wr": round(float(wons.mean() * 100.0), 4),
        "floor": round(float(floors.mean()), 3),
        "elapsed": round(float(r["elapsed_sec"]), 2),
        "combat_decisions": int(r["combat_decisions"]),
        "searched_decisions": int(r["searched_decisions"]),
        "flipped_decisions": int(r["flipped_decisions"]),
        "total_nn_evals": int(r["total_nn_evals"]),
        "search_nn_evals": int(r["search_nn_evals"]),
        "nn_evals_per_ep": round(float(r["total_nn_evals"]) / max(1, wons.size), 1),
        "nn_evals_per_cbt": round(float(r["total_nn_evals"]) / max(1, int(r["combat_decisions"])), 2),
        "tt_hits": int(r["tt_hits"]),
        "tt_lookups": int(r["tt_lookups"]),
        "hp_tiebreak_flips": int(r["hp_tiebreak_flips"]),
        "v4_stats": r.get("v4_stats", {}),
        "per_ep_won": wons.tolist(),
        "per_ep_hp": hps.tolist(),
        "per_ep_floor": floors.tolist(),
    }

    out_p = Path(args.out_json)
    out_p.parent.mkdir(parents=True, exist_ok=True)
    out_p.write_text(json.dumps(out, indent=2), encoding="utf-8")
    print(
        f"[{args.char} | {args.arm} | w={args.wave_start}+{args.wave_count}] "
        f"WR={out['wr']:.2f}% ({out['wins']}/{out['n']}) F={out['floor']:.2f} "
        f"NN/ep={out['nn_evals_per_ep']:.0f} NN/cbt={out['nn_evals_per_cbt']:.2f} "
        f"t={out['elapsed']:.1f}s v4={out['v4_stats']}",
        flush=True,
    )


if __name__ == "__main__":
    main()
