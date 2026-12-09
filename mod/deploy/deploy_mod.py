"""
One-Click Windows Steam MOD Builder, Verifier & Deployer for STS2 E2E v3.1 (STSN v25).

Usage:
    # Full build (C++ sts2_mcts.dll + C# Sts2CombatAI.dll) + 10-ABI verify + deploy to Steam MOD:
    python mod/deploy/deploy_mod.py --bin checkpoints/ironclad_a10_e2e_v31_stsn25.bin --game-dir "D:\\Program Files (x86)\\Steam\\steamapps\\common\\Slay the Spire 2\\data_sts2_windows_x86_64" --mod-dir "D:\\Program Files (x86)\\Steam\\steamapps\\common\\Slay the Spire 2\\mods\\Sts2CombatAI"

    # Quick re-deploy after only updating a .bin checkpoint:
    python mod/deploy/deploy_mod.py --bin checkpoints/ironclad_a10_e2e_v31_stsn25.bin --skip-build --mod-dir "..."
"""
import argparse
import hashlib
import os
import shutil
import subprocess
import sys
import time

DEPLOY_DIR = os.path.dirname(os.path.abspath(__file__))
MOD_ROOT = os.path.dirname(DEPLOY_DIR)
REPO_ROOT = os.path.dirname(MOD_ROOT)
DEFAULT_GAME_DIR = r"D:\Program Files (x86)\Steam\steamapps\common\Slay the Spire 2\data_sts2_windows_x86_64"
DEFAULT_MOD_DIR = r"D:\Program Files (x86)\Steam\steamapps\common\Slay the Spire 2\mods\Sts2CombatAI"
DEFAULT_BIN = os.path.join(REPO_ROOT, "checkpoints", "ironclad_a10_e2e_v31_stsn25.bin")
DEFAULT_SILENT_BIN = os.path.join(REPO_ROOT, "checkpoints", "silent_a10_e2e_v31_stsn25.bin")
DEFAULT_FOOL_BIN = os.path.join(REPO_ROOT, "checkpoints", "fool_a10_e2e_v31_stsn25.bin")
DEFAULT_NECRO_BIN = os.path.join(REPO_ROOT, "checkpoints", "necrobinder_a10_e2e_v31_stsn25.bin")
DEFAULT_REGENT_BIN = os.path.join(REPO_ROOT, "checkpoints", "regent_a10_e2e_v31_stsn25.bin")
DEFAULT_DEFECT_BIN = os.path.join(REPO_ROOT, "checkpoints", "defect_a10_e2e_v31_stsn25.bin")
DEFAULT_UNIFIED_BIN = os.path.join(REPO_ROOT, "checkpoints", "all_6char_a10_e2e_v40_stsn26.bin")
MCTS_DLL = os.path.join(MOD_ROOT, "native", "build", "sts2_mcts.dll")
MOD_CSPROJ = os.path.join(MOD_ROOT, "Sts2CombatAI", "Sts2CombatAI.csproj")
MOD_DLL = os.path.join(MOD_ROOT, "Sts2CombatAI", "bin", "Release", "net9.0", "Sts2CombatAI.dll")
MOD_MANIFEST = os.path.join(MOD_ROOT, "Sts2CombatAI", "mod_manifest.json")


def sha256_file(path: str) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def copy_if_changed(src: str, dst: str) -> bool:
    if not os.path.exists(src):
        raise FileNotFoundError(f"Missing artifact: {src}")
    os.makedirs(os.path.dirname(os.path.abspath(dst)), exist_ok=True)
    if os.path.exists(dst) and sha256_file(src) == sha256_file(dst):
        return False
    tmp = dst + ".tmp"
    shutil.copy2(src, tmp)
    os.replace(tmp, dst)
    return True


def find_dotnet() -> str:
    home_dotnet = os.path.join(os.path.expanduser("~"), ".dotnet", "dotnet.exe")
    if os.path.isfile(home_dotnet):
        return home_dotnet
    found = shutil.which("dotnet")
    if not found:
        raise RuntimeError("dotnet SDK 9.0 not found in PATH or ~/.dotnet")
    return found


def main() -> None:
    t0 = time.perf_counter()
    ap = argparse.ArgumentParser(description="One-Click Windows Steam MOD Deployer (STS2 E2E v3.1 Ironclad + Silent + Fool + Necrobinder + Regent + Defect)")
    ap.add_argument("--bin", default=DEFAULT_BIN, help="Path to Ironclad STSN v25 .bin checkpoint (optional)")
    ap.add_argument("--silent-bin", default=DEFAULT_SILENT_BIN, help="Path to Silent STSN v25 .bin checkpoint (auto-deployed if present)")
    ap.add_argument("--fool-bin", default=DEFAULT_FOOL_BIN, help="Path to The Fool STSN v25 .bin checkpoint (auto-deployed if present)")
    ap.add_argument("--necro-bin", default=DEFAULT_NECRO_BIN, help="Path to Necrobinder STSN v25 .bin checkpoint (auto-deployed if present)")
    ap.add_argument("--regent-bin", default=DEFAULT_REGENT_BIN, help="Path to Regent STSN v25 .bin checkpoint (auto-deployed if present)")
    ap.add_argument("--defect-bin", default=DEFAULT_DEFECT_BIN, help="Path to Defect STSN v25 .bin checkpoint (auto-deployed if present)")
    ap.add_argument("--unified-bin", default=DEFAULT_UNIFIED_BIN, help="Path to v4.0 Unified 6-Char STSN v26 .bin checkpoint (auto-deployed if present, takes priority over per-char v3.1 bins)")
    ap.add_argument("--game-dir", default=DEFAULT_GAME_DIR, help="Path containing sts2.dll / 0Harmony.dll / GodotSharp.dll")
    ap.add_argument("--mod-dir", default=DEFAULT_MOD_DIR, help="Steam mods/Sts2CombatAI destination directory")
    ap.add_argument("--skip-build", action="store_true", help="Skip building C++ & C# DLLs")
    ap.add_argument("--skip-cpp", action="store_true", help="Skip rebuilding sts2_mcts.dll")
    ap.add_argument("--skip-cs", action="store_true", help="Skip rebuilding Sts2CombatAI.dll")
    ap.add_argument("--no-verify", action="store_true", help="Skip 10-ABI + forward-pass check")
    args = ap.parse_args()

    has_uni = bool(args.unified_bin) and os.path.isfile(args.unified_bin)
    has_ic = bool(args.bin) and os.path.isfile(args.bin)
    has_si = bool(args.silent_bin) and os.path.isfile(args.silent_bin)
    has_fl = bool(args.fool_bin) and os.path.isfile(args.fool_bin)
    has_nc = bool(args.necro_bin) and os.path.isfile(args.necro_bin)
    has_rg = bool(args.regent_bin) and os.path.isfile(args.regent_bin)
    has_df = bool(args.defect_bin) and os.path.isfile(args.defect_bin)
    if not has_uni and not has_ic and not has_si and not has_fl and not has_nc and not has_rg and not has_df:
        raise FileNotFoundError(
            f"No checkpoint .bin found (checked Unified={args.unified_bin}, Ironclad={args.bin}, Silent={args.silent_bin}, Fool={args.fool_bin}, Necro={args.necro_bin}, Regent={args.regent_bin}, Defect={args.defect_bin}). "
            "Download a STSN v26 unified .bin or STSN v25 per-character .bin from GitHub Releases."
        )

    if not args.skip_build and not args.skip_cpp:
        print("[1/4] Building native C++20 hexa-character live engine -> sts2_mcts.dll...", flush=True)
        subprocess.run(
            ["powershell", "-ExecutionPolicy", "Bypass", "-File", os.path.join(DEPLOY_DIR, "build_mcts_win.ps1")],
            check=True,
        )

    if not args.no_verify:
        verify_bin = args.unified_bin if has_uni else (args.bin if has_ic else (args.silent_bin if has_si else (args.fool_bin if has_fl else (args.necro_bin if has_nc else (args.regent_bin if has_rg else args.defect_bin)))))
        verify_i8 = "1" if has_uni else "0"
        print("[2/4] Verifying 24 C API exports, 10 ABI structs (2128/464/1640/92/132/552/216/540/44/16), and STSN v25/v26 forward pass...", flush=True)
        subprocess.run(
            [sys.executable, os.path.join(DEPLOY_DIR, "verify_dll.py"), "--dll", MCTS_DLL, "--bin", verify_bin, "--int8", verify_i8],
            check=True,
        )

    if not args.skip_build and not args.skip_cs:
        print("[3/4] Building C# Steam MOD -> Sts2CombatAI.dll...", flush=True)
        dotnet = find_dotnet()
        subprocess.run(
            [dotnet, "build", MOD_CSPROJ, "-c", "Release", f"-p:Sts2GameDir={args.game_dir}"],
            check=True,
        )

    print(f"[4/4] Deploying to {args.mod_dir}...", flush=True)
    os.makedirs(args.mod_dir, exist_ok=True)
    files = [
        (MCTS_DLL, "sts2_mcts.dll"),
        (MOD_DLL, "Sts2CombatAI.dll"),
        (MOD_MANIFEST, "mod_manifest.json"),
    ]
    if has_uni:
        files.append((args.unified_bin, "all_6char_a10_e2e_v40_stsn26.bin"))
    if has_ic:
        files.append((args.bin, "ironclad_a10_e2e_v31_stsn25.bin"))
    if has_si:
        files.append((args.silent_bin, "silent_a10_e2e_v31_stsn25.bin"))
    if has_fl:
        files.append((args.fool_bin, "fool_a10_e2e_v31_stsn25.bin"))
    if has_nc:
        files.append((args.necro_bin, "necrobinder_a10_e2e_v31_stsn25.bin"))
    if has_rg:
        files.append((args.regent_bin, "regent_a10_e2e_v31_stsn25.bin"))
    if has_df:
        files.append((args.defect_bin, "defect_a10_e2e_v31_stsn25.bin"))
    for src, name in files:
        changed = copy_if_changed(src, os.path.join(args.mod_dir, name))
        print(f"  {name:<34} : {'updated' if changed else 'up-to-date'}")

    print(f"\n[DEPLOY OK] Completed in {time.perf_counter() - t0:.2f}s -> {args.mod_dir}")


if __name__ == "__main__":
    main()
