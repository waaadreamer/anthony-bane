# Anthony's Bane — Slay the Spire 2 RL + Hybrid Search AI (v4.1 135M + MCTS v12.2)

End-to-end **135M Unified 6-Character Entity Transformer** + **Pure CPU INT8 PIMC-DAG-MCTS v12.2** + **Zero-FP Tactical Guards** + **Live Windows Steam MOD** for **Slay the Spire 2 (`v0.115.0`, Ascension 10, Strict No-S/L)** covering all 6 characters (**Ironclad**, **The Silent**, **The Fool**, **The Necrobinder**, **The Regent**, **The Defect**) in **one single 171 MB INT8 model**.

> **Legacy v3.1 / v3.2 per-character small models** have been archived on branch [`archive/v3-per-char-models`](https://github.com/waaadreamer/anthony-bane/tree/archive/v3-per-char-models).

---

## Performance Summary (Ascension 10, Strict No-S/L)

Single unified checkpoint: `all_6char_a10_e2e_v40_stsn26.bin` (exported from `emb_soup_v41_s8final_a055.pt`, `139.8M` params, STSN v26 pre-quantized INT8, `171 MB`, release tag [`v4.1-v115-soup-135m-a10`](https://github.com/waaadreamer/anthony-bane/releases/tag/v4.1-v115-soup-135m-a10)).

| Character | **135M 0-Ply Pure Policy** *(24,576 runs, 4,096/char)* | Legacy `MCTS 8×16` *(6,144 runs, 1,024/char)* | **+ `MCTS v12.2` + Tactical Guards** *(Profile 0, pure public CPU INT8)* |
| :--- | ---: | ---: | ---: |
| **The Regent** | 92.85% *(3803/4096)* | 93.07% | **95.31%** *(122/128)* |
| **The Defect** | 92.58% *(3792/4096)* | 92.97% | **94.53%** *(121/128)* |
| **The Silent** | 91.43% *(3745/4096)* | 92.19% | **93.75%** *(120/128)* |
| **The Necrobinder** | 89.21% *(3654/4096)* | 91.02% | **92.97%** *(119/128)* |
| **Ironclad** | 89.04% *(3647/4096)* | 89.55% | **91.67%** *(352/384)* / 91.41% *(117/128)* |
| **The Fool** | 81.15% *(3324/4096)* | 82.03% | **89.06%** *(114/128)* |
| **6-Char Macro Avg** | **89.38%** *(5 main chars: 91.02%)* | **90.14%** | **92.84%** *(+0.13 pp vs unguarded P0 `92.71%`)* |

### What Search (`MCTS v12.2`) + Tactical Guards Add
- **Hybrid Horizon PIMC-DAG-MCTS** (`12w × 16→24` on Hallways/Elites with 1-turn horizon `eot1` preventing clairvoyance; `12w × 24→48` on Bosses with unlimited horizon `beot0`; Zobrist transposition DAG, loop fast-forwarding, adaptive contested extension, lossless visit-lock early-stop, `select_mode=7` anti-noise hysteresis, secondary `aux_hp` tie-break, and carry-over relic priming).
- **100% Bit-Exact Shared Reuse (`max_diff = 0.00e+00`)**: 128-bit public observation `SharedPublicEvalCache` shared across C# HUD eval, MCTS root, and MCTS leaves (`15.5%` hit rate in normal play, **`34.2%`** hit rate on full-search/Boss fights) + same-turn deterministic subtree `reroot` (including manual user overrides).
- **Zero-FP Tactical Blunder Guards** (synced 1:1 between offline `search_c_api.cpp` and live `live_sync_c_api.cpp`, with potion-safe root renormalization):
  - `N5a` potion wasted on 0-potion lethal **-100%** · `R3f` discard good card over junk **-89.6%** · `N3` Weak on non-attacker **-84.0%** · `R3a` adjacent card pair-order blunder **-83.2%** · `R3g` Power on lethal turn **-69.3%** · `N1b` missed lethal **-67.0%** · `N10` overkill Poison/Doom **-57.6%** · `R3b` Sovereign Blade before Forge **-57.1%** · `B2` wasted playable card on End Turn **-52.7%** · `B1` zero-value Defend/Skill waste **-38.4%** · `N4a` Battle Trance draw lock **-29.7%** · `N6` Pen Nib=9 waste **-29.7%**.

### Pure CPU INT8 Inference Speed (No GPU Required)
Measured on 16 CPU threads (`-O3`, AVX2+FMA; Windows build auto-enables **AVX-VNNI** / **AVX-512 VNNI** for an extra `1.5×–3×` speedup on Intel 12th–14th gen / AMD Zen 4+):

| Mode (In-Game Toggle) | Budget | Avg / Decision | Median (`p50`) | `p95` | Avg / Turn |
| :--- | :--- | ---: | ---: | ---: | ---: |
| **思考:关** *(Think:Off / Pure Policy)* | 0-ply INT8 | ~3.0 ms | ~2.9 ms | ~3.5 ms | ~11 ms |
| **思考:开** *(Think:On / MCTS v12.2)* | `12w × (16→24)` / Boss `12w × (24→48)` | **4.8 ms** | **2.9 ms** | **3.6 ms** | **17.8 ms** |
| **Full-Search / Boss Turns** *(100% searched)* | `12w × (16→48)` + `34.2%` cache hit | **9.2 ms** | **0.3 ms** | **31.8 ms** | **34.3 ms** |

---

## One-Line Steam MOD Install (Windows)

### Option A — One-Sentence Prompt for AI Coding Agents (Claude Code / Codex / Antigravity / Cursor)

直接把下面这句话发给你的本地 AI 编程助手即可自动拉代码、下权重、编译并安装到 Steam：

> 请帮我克隆 `https://github.com/waaadreamer/anthony-bane` 的 `main` 分支，从 GitHub Releases (`v4.1-v115-soup-135m-a10`) 下载 6 角色统一 INT8 权重 `all_6char_a10_e2e_v40_stsn26.bin` 放到 `checkpoints/`，自动找到我本机 Steam 的 `Slay the Spire 2` 安装路径，然后运行 `python mod/deploy/deploy_mod.py --unified-bin checkpoints/all_6char_a10_e2e_v40_stsn26.bin --game-dir <游戏data_sts2_windows_x86_64路径> --mod-dir <游戏mods/Sts2CombatAI路径>` 完成 C++ `sts2_mcts.dll` 与 C# MOD 的编译、自检与部署。

### Option B — Manual PowerShell Command

Prerequisites: WinLibs MinGW-w64 `g++` (`winget install BrechtSanders.WinLibs.POSIX.UCRT`), `.NET 9 SDK`, Python 3 (stdlib only, no PyTorch needed), and the unified STSN v26 `.bin` weight from [GitHub Releases](https://github.com/waaadreamer/anthony-bane/releases).

```powershell
git clone https://github.com/waaadreamer/anthony-bane.git && cd anthony-bane
# Download unified 135M INT8 .bin from GitHub Releases into checkpoints\all_6char_a10_e2e_v40_stsn26.bin, then:
python mod\deploy\deploy_mod.py `
    --unified-bin checkpoints\all_6char_a10_e2e_v40_stsn26.bin `
    --game-dir "D:\Program Files (x86)\Steam\steamapps\common\Slay the Spire 2\data_sts2_windows_x86_64" `
    --mod-dir  "D:\Program Files (x86)\Steam\steamapps\common\Slay the Spire 2\mods\Sts2CombatAI"
```

### In-Game Controls
- **`思考:开` / `思考:关` (Hotkey `F9`)**: Cycle MCTS v12.2 tiers (`Off` / `Low` / `Medium` / `High`, default High) vs Pure Policy (`0-ply`).
- **`F7`**: Toggle in-scene visual card/target/map highlights · **`F8`**: Show/hide HUD · **`F10`**: Force refresh · **`F11`**: Settings panel.
- **Auto-Play Bar**: `不接管 (Off)` / `仅接管战斗 (Combat)` / `全局接管 (Global)` / `连打 (Loop)`.
- **`F11` Settings Panel** (SpireAdvisor-style, runtime-built Godot UI, persisted to `ai_config.json` next to the DLL; deliberately avoids duplicating the HUD pills): UI language (`auto` / `zh` / `en`), display toggles (HUD / win chart / runner-up highlight + threshold), advice list & HUD (compact rows, noise cutoff, refresh interval, HUD scale, position reset), per-scene absolute auto-play speed in milliseconds (combat card, end turn, picks, rooms, proceed, map, loop menu, embark wait, game over) with ms presets, loop target (character & ascension) and rebindable hotkeys. Auto-play is never persisted as enabled. See [mod/README.md](mod/README.md) for the full option table.

---

## Repository Structure

```text
.
├── Makefile                           # Build C++20 libs (env / search / infer / live) & run all unit tests
├── cpp/
│   ├── include/sts2/
│   │   ├── core/                      # State structs, card/relic/monster/power IDs, RNG
│   │   ├── sim/                       # Full 6-char STS2 v0.115.0 combat & macro simulator
│   │   ├── obs/                       # Unified E2E v4 observation encoder & action candidate generator
│   │   ├── env/                       # Vectorized full-run & combat-practice RL environment
│   │   ├── infer/                     # Standalone C++20 STSN v25/v26 FP32 & AVX2/VNNI INT8 engine
│   │   └── search/
│   │       ├── determinize.hpp        #   Strict No-S/L PIMC determinization
│   │       ├── lethal_solver.hpp      #   Meta-preserving 1-turn deterministic lethal primitives
│   │       ├── combat_tactics_common.hpp # Shared EOT summary, dominance & carry-over relic scoring
│   │       ├── mcts_v4_opt.hpp        #   Zero-FP tactical blunder guards (Guards 1..12) & Zero-Death
│   │       ├── mcts_tree.hpp          #   Batched PIMC-DAG-MCTS (Zobrist TT, loop-FF, subtree reuse)
│   │       └── blunder_audit.hpp      #   19-category C++ tactical blunder auditor
│   ├── src/                           # C APIs: env_c_api.cpp, search_c_api.cpp, infer_c_api.cpp
│   └── tests/                         # 13 C++ unit test binaries + bench_cpu_int8_mcts.cpp
├── python/sts2/
│   ├── env/                           # ctypes bindings for vectorized env & batched search
│   ├── model/                         # 135M E2Ev3EntityTransformer, layers, STSN v26 INT8 exporter
│   ├── train/                         # DDP PPO, B-PPO, distill_v4, Muon, adaptive scheduler, CUDA Graph accel
│   └── eval/                          # Deterministic eval & batched GPU MCTS evaluator
├── scripts/
│   ├── launch_v4_stage1_ddp.sh .. stage8_v115_event_cal_ddp.sh  # Full 135M Stage 1–8 training recipes
│   ├── select_best_v4_6char.py        # Unbiased 6-char 24,576-episode checkpoint selector
│   ├── bench_mcts_v4.py               # Paired 6-char MCTS benchmark & blunder audit runner
│   ├── run_cert_32gpu_768.py          # 32-GPU 1:1 paired 768-run Profile-0 certification harness
│   └── run_fast_gpu_audit.py          # Rapid 6-char tactical blunder audit runner
├── tests/                             # Python E2E, schema, v4 stack, and STSN v25/v26 INT8 parity tests
└── mod/                               # Windows Steam MOD (C# .NET 9 + Godot HUD + native C++20 DLL)
```

---

## Reproducing Build, Tests, Benchmark & Training

### 1. Build C++20 Libraries & Run All Tests
```bash
# Build libsts2_env, libsts2_search, libsts2_infer, libsts2_mcts_live
make -j16 all

# Run all 13 C++ mechanics, MCTS v12.2, and Live MOD bit-exact cache tests
make -j16 test

# Run Python integration & STSN v25/v26 INT8 bit-parity tests
PYTHONPATH=python pytest tests/test_native_infer.py tests/test_v4_stack.py
```

### 2. Benchmark Pure CPU INT8 Live Latency
```bash
make build/bench_cpu_int8_mcts
STS2_GEMM_THREADS=16 ./build/bench_cpu_int8_mcts checkpoints/all_6char_a10_e2e_v40_stsn26.bin 12 16 0
```

### 3. Evaluate MCTS v12.2 & Tactical Blunder Audit (GPU)
```bash
# Single character paired eval + 19-category blunder audit
PYTHONPATH=python python3 scripts/bench_mcts_v4.py \
    --ckpt checkpoints/all_6char_a10_e2e_v41_v115_soup_135m_ema.pt \
    --char defect --arm v12_p0 --n-envs 64 --wave-start 0 --wave-count 2 \
    --out-json logs/defect_v12_p0.json --audit-json logs/defect_v12_p0_audit.json

# Export a PyTorch .pt checkpoint (EMA) to pre-quantized STSN v26 INT8 .bin
PYTHONPATH=python python3 python/sts2/model/export_bin.py \
    --ckpt checkpoints/all_6char_a10_e2e_v41_v115_soup_135m_ema.pt \
    --out checkpoints/all_6char_a10_e2e_v40_stsn26.bin --int8
```

### 4. Reproducing the 135M Unified Model (Stages 1–8)
All multi-node `torchrun` DDP scripts are preserved cleanly under `scripts/launch_v4_stage1_ddp.sh` through `scripts/launch_v4_stage8_v115_event_cal_ddp.sh` (multi-teacher distillation → 6-char PPO → self-MCTS distillation → multi-round B-PPO on STS2 v0.115.0 → event-curriculum calibration & model soup selection via `scripts/select_best_v4_6char.py`).

---

## Notes
- Proprietary game assemblies (`sts2.dll`, `0Harmony.dll`, `GodotSharp.dll`) and large checkpoints (`*.pt`, `*.bin`) are excluded via `.gitignore`.
- See [mod/README.md](mod/README.md) for Windows MOD architecture and deployment details.
