# STS2 v4.1 135M + MCTS v12.2 Windows Steam MOD

Standalone hexa-character Windows Steam MOD (`.NET 9` + Godot HUD + read-only Harmony hooks + static-linked C++20 `sts2_mcts.dll`) supporting **all 6 STS2 v0.115.0 characters** (**Ironclad**, **The Silent**, **The Fool**, **The Necrobinder**, **The Regent**, **The Defect**) from a single pre-quantized INT8 `.bin` model (`171 MB`).

- **Certified Win Rate (A10, Strict No-S/L)**: **92.84%** 6-char macro avg with `思考:开` (`MCTS v12.2`: `12w × 16→24` Hallway/Elite, `12w × 24→48` Boss, Zero-FP tactical guards).
- **Pure CPU INT8 Latency (16 threads)**: **`4.8 ms / decision`** (`p50 2.9 ms`, `p95 3.6 ms`, `17.8 ms / turn`), with bit-exact 128-bit `SharedPublicEvalCache` across HUD + MCTS root + MCTS leaves (`34.2%` hit rate / `0.3 ms` p50 on full-search Boss turns). Auto-enables **AVX-VNNI** / **AVX-512 VNNI** when supported by the local CPU.

---

## Directory Layout

```text
mod/
├── deploy/
│   ├── build_mcts_win.ps1           # Static-links live_sync_c_api.cpp -> sts2_mcts.dll (AVX2/FMA + auto VNNI)
│   ├── verify_dll.py                # Zero-dependency ctypes ABI + STSN v25/v26 forward-pass verifier
│   └── deploy_mod.py                # One-click build C++ -> verify -> build C# -> deploy to Steam mods/Sts2CombatAI/
├── native/src/
│   └── live_sync_c_api.cpp          # C++20 live-sync, STSN v26 INT8 infer, SharedPublicEvalCache, MCTS v12.2
└── Sts2CombatAI/                    # C# .NET 9 Steam MOD project
    ├── Sts2CombatAI.csproj
    ├── mod_manifest.json
    ├── Bridge/                      # Game-state -> recommendation bridge (6-char IDs, Harmony hooks, MCTS pool)
    └── UI/                          # Godot HUD overlay, scene highlighter, win-rate curve, auto-player
```

---

## Build & Deploy on Windows

### Prerequisites
- WinLibs MinGW-w64 `g++` (`winget install BrechtSanders.WinLibs.POSIX.UCRT`)
- `.NET 9 SDK`
- Python 3 (standard library only; no PyTorch required)
- Unified STSN v26 INT8 `.bin` from [GitHub Releases](https://github.com/waaadreamer/anthony-bane/releases) (`v4.1-v115-soup-135m-a10`) saved as `checkpoints\all_6char_a10_e2e_v40_stsn26.bin`.

### One-Click Deploy
```powershell
python mod\deploy\deploy_mod.py `
    --unified-bin checkpoints\all_6char_a10_e2e_v40_stsn26.bin `
    --game-dir "D:\Program Files (x86)\Steam\steamapps\common\Slay the Spire 2\data_sts2_windows_x86_64" `
    --mod-dir  "D:\Program Files (x86)\Steam\steamapps\common\Slay the Spire 2\mods\Sts2CombatAI"
```

*(Pass `--skip-build` to re-deploy only an updated `.bin` weight; pass `-Portable` to `build_mcts_win.ps1` for a generic AVX2-only DLL.)*

### In-Game Controls
- **`思考:开` / `思考:关` (`F9`)**: Toggle MCTS v12.2 (`12w × 16→24 / Boss 24→48`, default ON) vs Pure Policy (`0-ply`).
- **`F7`**: Toggle in-scene highlights · **`F8`**: Show/hide HUD · **`F10`**: Force refresh.
- **Auto-Play Bar**: `不接管 (Off)` · `仅接管战斗 (Combat)` · `全局接管 (Global)` · `连打 (Loop)`.
