# Anthony's Bane — Slay the Spire 2 RL + Hybrid Search AI (1P & 2P Co-op)

End-to-end **Entity Transformer RL + Pure CPU INT8 PIMC-DAG-MCTS + Tactical Blunder Guards + Windows Steam MOD** for **Slay the Spire 2 (`v0.115.0`, Ascension 10, Strict No-S/L)** covering:

- **1-Player (All 6 Characters)**: One unified **135M (`171 MB` INT8)** model running natively on CPU (no GPU required) with 4 in-game Think tiers (`Off` / `Low` / `Medium` / `High`) and tactical blunder guards.
- **2-Player Co-op (All 21 Character Pairs)**: One unified **140M (`173 MB` INT8)** centralized co-op model achieving **`93.94%`** A10 win rate across all 21 pairs — supports both real 2P P2P co-op and **Solo + Local AI Teammate** natively on CPU.

---

## Pretrained Releases

| Release | Mode | Model | Headline Win Rate (A10) | Assets |
| :--- | :--- | :--- | :--- | :--- |
| [`v4.2-coop-2p-v3-bppo-soup-140m-a10`](https://github.com/waaadreamer/anthony-bane/releases/tag/v4.2-coop-2p-v3-bppo-soup-140m-a10) | **2-Player Co-op** (21 pairs) | 140M `STSN-2P` (`main`) | **93.94%** *(5,376 runs)* | CPU INT8 `.bin` (`173 MB`) + `.pt` |
| [`v4.1-v115-soup-135m-a10`](https://github.com/waaadreamer/anthony-bane/releases/tag/v4.1-v115-soup-135m-a10) | **1-Player** (All 6 chars) | 135M Unified (`main`) | **89.38%** Off / **90.43%** Med *(3,072 paired)* | CPU INT8 `.bin` (`169 MB`) + `.pt` |
| [`v3.2-legacy-1p-sota-6char-a10`](https://github.com/waaadreamer/anthony-bane/releases/tag/v3.2-legacy-1p-sota-6char-a10) | **Legacy 1P Archive** (Per-char) | 6× 19M `STSN v25` | 73.8%–91.6% per-char | 6× `.bin` (`53 MB` each) |

---

## 1-Player Performance (STS2 `v0.115.0`, Ascension 10, Strict No-S/L)

Unified model: `all_6char_a10_e2e_v40_stsn26.bin` (`139.8M` params, pre-quantized INT8, `169 MB`).

### In-Game Think Tiers (`Off` / `Low` / `Medium` / `High` + Tactical Blunder Guards)

All four tiers evaluated head-to-head on the **exact same 3,072 paired runs (`512` runs/character × 6 characters)**, pure public observation (Strict No-S/L):

| Character | **Off (No-Think)** *(0-ply)* | **Low** *(12w×16 `eot1` + Guards)* | **Medium** *(12w×16 / Boss 16→32 + Guards)* | **High** *(12w×16→24 / Boss 24→48 + Guards)* |
| :--- | ---: | ---: | ---: | ---: |
| **The Defect** | 91.80% | 93.16% | **93.75%** | **93.75%** |
| **The Regent** | 91.60% | 91.99% | **92.19%** | **92.19%** |
| **The Silent** | 90.43% | 91.99% | 91.80% | **92.19%** |
| **The Necrobinder** | 91.21% | 90.04% | **91.80%** | 91.60% |
| **Ironclad** | 85.35% | **88.28%** | 87.89% | 88.09% |
| **The Fool** | 83.01% | 84.77% | **85.16%** | 84.38% |
| **6-Char Macro Avg** *(3,072 runs)* | **88.90%** *(2,731/3,072)* | **90.04%** *(+1.14 pp)* | **90.43%** *(+1.53 pp)* | **90.36%** *(+1.46 pp)* |
| **5 Standard Chars Avg** *(excl. Fool)* | 90.08% | 91.09% | 91.48% | **91.56%** |
| **Tactical Blunders / 1k decs** | 23.87 | **13.20** *(-45%)* | **13.32** *(-44%)* | **13.26** *(-44%)* |
| **Compute (NN evals / run)** | 867 *(1×)* | 20.0K *(laptop-friendly)* | 37.9K *(balanced)* | 51.8K *(max budget)* |

> **Full-scale 0-ply unbiased benchmark (`24,576` runs = `4,096/char`)**: **89.38%** 6-char macro avg (`5 standard chars: 91.02%`) — Regent `92.85%`, Defect `92.58%`, Silent `91.43%`, Necrobinder `89.21%`, Ironclad `89.04%`, Fool `81.15%`.

### Pure CPU INT8 Speed & Tactical Guards
- **No GPU Required**: Pure C++20 INT8 inference (`AVX2+FMA`, auto-enables **AVX-VNNI / AVX-512 VNNI** on modern Intel/AMD CPUs) with bit-exact 128-bit `SharedPublicEvalCache` shared across HUD, MCTS root, and MCTS leaves (`14%–34%` cache hit rate, `max_diff = 0.00e+00`).
- **Typical Latency (16 CPU threads)**: `Off` ~`3 ms/dec` (`~11 ms/turn`); `Low / Medium / High` **`~7.3–7.9 ms/dec`** (`p50 ~5.5 ms`, `~27–29 ms/turn`, `~49–58 ms` on searched turns).
- **Zero-FP Tactical Blunder Guards (`Guards 1..12`)**: Synced 1:1 between offline search and Live MOD (`live_sync_c_api.cpp`), cutting combat blunders by **44%–45%** (missed lethal, potion wasted on lethal, Zero-Death survival, Orichalcum/Defend waste, Pen Nib=9, Sovereign Blade before Forge, Battle Trance draw lock, junk-card discard choice, and adjacent pair-order swaps).

---

## 2-Player Co-op Performance (STS2 `v0.115.0`, Ascension 10, 43-Floor)

Unified model: `coop_2p_a10_v3_43f_bppo_sota_140m_stsn27.bin` (`173 MB` CPU INT8, exported from `coop_2p_a10_v3_43f_bppo_sota_140m_ema.pt`, `140.4M` params, release [`v4.2-coop-2p-v3-bppo-soup-140m-a10`](https://github.com/waaadreamer/anthony-bane/releases/tag/v4.2-coop-2p-v3-bppo-soup-140m-a10)).

Evaluated on **5,376 stratified runs (`256` runs × all `21` character pairs, true 43-floor multiplayer map, `seed=2100001`)**:
- **21-Pair Macro Win Rate**: **`93.94%`** (`5,050 / 5,376`) · **Avg Floor**: **`42.52 / 43`** · **Act 2+**: **`99.0%`** · **Act 3**: **`98.0%`** · **Pair Range**: **`80.9% – 98.8%`** (14/21 pairs `≥ 94.9%`).

| Pair | A10 WR *(n=256)* | Pair | A10 WR *(n=256)* | Pair | A10 WR *(n=256)* |
| :--- | ---: | :--- | ---: | :--- | ---: |
| `Silent + Silent` | **98.8%** | `Ironclad + Defect` | **96.1%** | `Fool + Necrobinder` | **92.6%** |
| `Ironclad + Regent` | **98.4%** | `Ironclad + Ironclad` | **95.7%** | `Fool + Regent` | **91.0%** |
| `Necrobinder + Regent` | **98.4%** | `Ironclad + Silent` | **95.7%** | `Defect + Defect` | **90.2%** |
| `Necrobinder + Defect` | **97.7%** | `Silent + Defect` | **95.7%** | `Fool + Defect` | **88.3%** |
| `Ironclad + Necrobinder` | **97.3%** | `Silent + Regent` | **95.7%** | `Ironclad + Fool` | **87.5%** |
| `Silent + Necrobinder` | **97.3%** | `Regent + Defect` | **94.9%** | `Silent + Fool` | **87.1%** |
| `Necrobinder + Necrobinder` | **96.9%** | | | `Fool + Fool` | **80.9%** |
| `Regent + Regent` | **96.5%** | | | | |

---

## One-Line Steam MOD Install (Windows, 1-Player)

### Option A — One-Sentence Prompt for AI Coding Agents (Claude Code / Codex / Antigravity / Cursor)

直接把下面这句话发给你的本地 AI 编程助手即可自动拉代码、下权重、编译并安装到 Steam：

> 请帮我克隆 `https://github.com/waaadreamer/anthony-bane` 的 `main` 分支，从 GitHub Releases (`v4.1-v115-soup-135m-a10`) 下载 6 角色统一 INT8 权重 `all_6char_a10_e2e_v40_stsn26.bin` 放到 `checkpoints/`，自动找到我本机 Steam 的 `Slay the Spire 2` 安装路径，然后运行 `python mod/deploy/deploy_mod.py --unified-bin checkpoints/all_6char_a10_e2e_v40_stsn26.bin --game-dir <游戏data_sts2_windows_x86_64路径> --mod-dir <游戏mods/Sts2CombatAI路径>` 完成 C++ `sts2_mcts.dll` 与 C# MOD 的编译、自检与部署。

### Option B — Manual PowerShell Command

Prerequisites: WinLibs MinGW-w64 `g++` (`winget install BrechtSanders.WinLibs.POSIX.UCRT`), `.NET 9 SDK`, Python 3 (stdlib only, no PyTorch needed), and `all_6char_a10_e2e_v40_stsn26.bin` from [GitHub Releases](https://github.com/waaadreamer/anthony-bane/releases/tag/v4.1-v115-soup-135m-a10).

```powershell
git clone https://github.com/waaadreamer/anthony-bane.git && cd anthony-bane
# Download all_6char_a10_e2e_v40_stsn26.bin into checkpoints\, then:
python mod\deploy\deploy_mod.py `
    --unified-bin checkpoints\all_6char_a10_e2e_v40_stsn26.bin `
    --game-dir "D:\Program Files (x86)\Steam\steamapps\common\Slay the Spire 2\data_sts2_windows_x86_64" `
    --mod-dir  "D:\Program Files (x86)\Steam\steamapps\common\Slay the Spire 2\mods\Sts2CombatAI"
```

### In-Game Controls
- **Think Tier (`F9`)**: Cycle **`思考:关 (Off)`** → **`Low`** → **`Medium`** → **`High`** (default `High`; laptops can use `Low` or `Medium`).
- **`F7`**: Toggle in-scene visual card/target/map highlights · **`F8`**: Show/hide HUD · **`F10`**: Force refresh.
- **Auto-Play Bar**: `不接管 (Off)` / `仅接管战斗 (Combat)` / `全局接管 (Global)` / `连打 (Loop)`.

### 2-Player Co-op & Solo + AI Teammate (Native CPU INT8)
Download `coop_2p_a10_v3_43f_bppo_sota_140m_stsn27.bin` (`173 MB`) from release [`v4.2-coop-2p-v3-bppo-soup-140m-a10`](https://github.com/waaadreamer/anthony-bane/releases/tag/v4.2-coop-2p-v3-bppo-soup-140m-a10) and place it in your `mods\Sts2CombatAI\` folder — the MOD auto-loads `coop_2p*.bin` for both 2-player Steam P2P co-op and Solo + local AI teammate mode (no Python or GPU needed).

---

## Repository Structure

```text
.
├── Makefile                           # Build C++20 libs (env / search / infer / live) & run unit tests
├── cpp/
│   ├── include/sts2/
│   │   ├── core/                      # State structs, card/relic/monster/power IDs, RNG
│   │   ├── sim/                       # Full 6-char STS2 v0.115.0 combat & macro simulator
│   │   ├── obs/                       # Unified E2E v4 observation encoder & action candidates
│   │   ├── env/                       # Vectorized full-run & B-PPO hard-seed RL environment
│   │   ├── infer/                     # Standalone C++20 STSN v25/v26 FP32 & AVX2/VNNI INT8 engine
│   │   └── search/                    # PIMC-DAG-MCTS, LethalSolver, Zero-FP Guards 1..12, Blunder Audit
│   ├── src/                           # C APIs: env_c_api.cpp, search_c_api.cpp, infer_c_api.cpp
│   └── tests/                         # 13 C++ unit test binaries + bench_cpu_int8_mcts.cpp
├── python/sts2/
│   ├── env/                           # ctypes bindings for vectorized env & batched search
│   ├── model/                         # 135M E2Ev3EntityTransformer, STSN v26 INT8 exporter
│   ├── train/                         # DDP PPO, B-PPO, distill_v4, Muon, CUDA Graph accel
│   └── eval/                          # Deterministic eval & batched GPU MCTS evaluator
├── scripts/                           # DDP training recipes, selection, and paired MCTS certification
├── tests/                             # Python E2E, schema, v4 stack, and STSN INT8 parity tests
└── mod/                               # Windows Steam MOD (C# .NET 9 + Godot HUD + native C++20 DLL)
```

---

## Reproducing Build, Tests & Benchmark

```bash
# Build all C++20 libraries & run all 13 C++ unit test suites
make -j16 all && make -j16 test

# Run Python integration & STSN v25/v26 INT8 bit-parity tests
PYTHONPATH=python pytest tests/test_native_infer.py tests/test_v4_stack.py

# Benchmark pure CPU INT8 live latency (profile: 2=Low, 1=Medium, 0=High)
make build/bench_cpu_int8_mcts
STS2_GEMM_THREADS=16 ./build/bench_cpu_int8_mcts checkpoints/all_6char_a10_e2e_v40_stsn26.bin 12 16 0 1

# Export a PyTorch EMA checkpoint to pre-quantized STSN v26 INT8 .bin
PYTHONPATH=python python3 python/sts2/model/export_bin.py \
    --ckpt checkpoints/all_6char_a10_e2e_v41_v115_soup_135m_ema.pt \
    --out checkpoints/all_6char_a10_e2e_v40_stsn26.bin --int8
```

---

## Notes
- Proprietary game assemblies (`sts2.dll`, `0Harmony.dll`, `GodotSharp.dll`) and large checkpoints (`*.pt`, `*.bin`) are excluded via `.gitignore`.
- Legacy v3.1 / v3.2 per-character small-model code is archived on branch [`archive/v3-per-char-models`](https://github.com/waaadreamer/anthony-bane/tree/archive/v3-per-char-models).
- See [mod/README.md](mod/README.md) for Windows MOD architecture and deployment details.
