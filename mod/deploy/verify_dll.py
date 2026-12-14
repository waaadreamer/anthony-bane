"""
Zero-dependency native DLL + STSN v25 (E2E v3.1) smoke & ABI verifier.
Works on Windows (sts2_mcts.dll), macOS (libsts2_mcts.dylib), and Linux (libsts2_mcts.so).

Usage:
    python mod/deploy/verify_dll.py --dll mod/native/build/sts2_mcts.dll --bin checkpoints/ironclad_a10_e2e_v31_stsn25.bin
"""
import argparse
import ctypes
import os
import sys
import time


EXPECTED_ABIS = {
    "mcts_live_sync_size": 2128,
    "mcts_live_sync_ext_size": 464,
    "e2e_v2_live_run_sync_size": 1640,
    "e2e_v2_live_choice_sync_size": 92,
    "e2e_v3_live_v31_extra_size": 132,
    "e2e_v3_live_silent_extra_size": 552,
    "e2e_v3_live_fool_extra_size": 216,
    "e2e_v3_live_necro_extra_size": 540,
    "e2e_v3_live_regent_extra_size": 44,
    "e2e_v3_live_defect_extra_size": 16,
}

REQUIRED_EXPORTS = [
    "e2e_v3_net_load",
    "mcts_net_load",
    "mcts_net_destroy",
    "mcts_net_version",
    "e2e_v3_net_get_config",
    "e2e_v2_run_state_create",
    "e2e_v2_run_state_destroy",
    "e2e_v2_sync_live_run",
    "e2e_v2_sync_live_choice",
    "e2e_v2_set_run_odds",
    "e2e_v2_set_future_pot_opts",
    "e2e_v2_set_fake_shop",
    "e2e_v2_set_combat_extra",
    "e2e_v3_set_v31_extra",
    "e2e_v3_set_silent_extra",
    "e2e_v3_set_fool_extra",
    "e2e_v3_set_necro_extra",
    "e2e_v3_set_regent_extra",
    "e2e_v3_set_defect_extra",
    "e2e_v2_get_deck_group",
    "e2e_v2_eval_run_state",
    "e2e_v2_combat_search_mcts",
    "mcts_create",
    "mcts_destroy",
]


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--dll", required=True, help="Path to sts2_mcts.dll / libsts2_mcts.dylib")
    ap.add_argument("--bin", required=True, help="Path to STSN v25 .bin checkpoint")
    ap.add_argument("--int8", type=int, default=0, help="0=FP32 (default), 1=Hybrid INT8")
    args = ap.parse_args()

    dll_path = os.path.abspath(args.dll)
    bin_path = os.path.abspath(args.bin)
    if not os.path.isfile(dll_path):
        raise FileNotFoundError(f"Native library not found: {dll_path}")
    if not os.path.isfile(bin_path):
        raise FileNotFoundError(f"Checkpoint .bin not found: {bin_path}")

    if hasattr(os, "add_dll_directory"):
        os.add_dll_directory(os.path.dirname(dll_path))
    lib = ctypes.CDLL(dll_path)

    # 1. Verify all required C API exports exist
    missing = [fn for fn in REQUIRED_EXPORTS if not hasattr(lib, fn)]
    if missing:
        raise RuntimeError(f"Missing required exports in {dll_path}: {missing}")
    print(f"[OK] All {len(REQUIRED_EXPORTS)} required C API exports present.")

    # 2. Verify all 10 ABI struct sizes
    for fn, exp in EXPECTED_ABIS.items():
        f = getattr(lib, fn)
        f.argtypes = []
        f.restype = ctypes.c_int32
        got = int(f())
        if got != exp:
            raise RuntimeError(f"ABI mismatch for {fn}(): expected {exp}, got {got}")
    print("[OK] All 10 ABI struct sizes verified (2128/464/1640/92/132/552/216/540/44/16).")

    # 3. Load STSN v25 checkpoint
    lib.e2e_v3_net_load.argtypes = [ctypes.c_char_p, ctypes.c_int32]
    lib.e2e_v3_net_load.restype = ctypes.c_void_p
    lib.mcts_net_destroy.argtypes = [ctypes.c_void_p]
    lib.mcts_net_destroy.restype = None
    lib.mcts_net_version.argtypes = [ctypes.c_void_p]
    lib.mcts_net_version.restype = ctypes.c_int32

    t0 = time.perf_counter()
    net = lib.e2e_v3_net_load(bin_path.encode("utf-8"), int(args.int8))
    dt_load = (time.perf_counter() - t0) * 1000.0
    if not net:
        raise RuntimeError(f"e2e_v3_net_load FAILED for {bin_path}")

    try:
        ver = int(lib.mcts_net_version(net))
        if ver not in (25, 26):
            raise RuntimeError(f"Expected STSN v25 or v26, got v{ver}")

        # 4. Run a dummy forward pass on a fresh RunState
        lib.e2e_v2_run_state_create.argtypes = []
        lib.e2e_v2_run_state_create.restype = ctypes.c_void_p
        lib.e2e_v2_run_state_destroy.argtypes = [ctypes.c_void_p]
        lib.e2e_v2_run_state_destroy.restype = None
        lib.e2e_v2_eval_run_state.argtypes = [
            ctypes.c_void_p, ctypes.c_void_p,
            ctypes.POINTER(ctypes.c_int32), ctypes.POINTER(ctypes.c_int32), ctypes.POINTER(ctypes.c_int32),
            ctypes.POINTER(ctypes.c_int32), ctypes.POINTER(ctypes.c_int32),
            ctypes.POINTER(ctypes.c_float), ctypes.POINTER(ctypes.c_float),
            ctypes.POINTER(ctypes.c_float), ctypes.POINTER(ctypes.c_float), ctypes.POINTER(ctypes.c_float),
        ]
        lib.e2e_v2_eval_run_state.restype = ctypes.c_int32

        rs = lib.e2e_v2_run_state_create()
        try:
            best_act = ctypes.c_int32()
            best_sem = ctypes.c_int32()
            n_cands = ctypes.c_int32()
            c_acts = (ctypes.c_int32 * 64)()
            c_sems = (ctypes.c_int32 * 64)()
            c_probs = (ctypes.c_float * 64)()
            c_logits = (ctypes.c_float * 64)()
            v_win = ctypes.c_float()
            v_mile = ctypes.c_float()
            v_comb = ctypes.c_float()

            # Cold uncached forward pass + cached repeat timing (SharedPublicEvalCache)
            t_cold0 = time.perf_counter()
            lib.e2e_v2_eval_run_state(
                rs, net, ctypes.byref(best_act), ctypes.byref(best_sem), ctypes.byref(n_cands),
                c_acts, c_sems, c_probs, c_logits,
                ctypes.byref(v_win), ctypes.byref(v_mile), ctypes.byref(v_comb)
            )
            cold_ms = (time.perf_counter() - t_cold0) * 1000.0
            t1 = time.perf_counter()
            N_IT = 5
            for _ in range(N_IT):
                lib.e2e_v2_eval_run_state(
                    rs, net, ctypes.byref(best_act), ctypes.byref(best_sem), ctypes.byref(n_cands),
                    c_acts, c_sems, c_probs, c_logits,
                    ctypes.byref(v_win), ctypes.byref(v_mile), ctypes.byref(v_comb)
                )
            cached_ms = (time.perf_counter() - t1) * 1000.0 / N_IT
            print(
                f"[OK] Loaded STSN v{ver} (int8={args.int8}) in {dt_load:.1f} ms | "
                f"Forward pass: cold={cold_ms:.2f} ms, cached={cached_ms:.2f} ms "
                f"(cands={n_cands.value}, best_act={best_act.value}, V_win={v_win.value:.4f})"
            )
        finally:
            lib.e2e_v2_run_state_destroy(rs)
    finally:
        lib.mcts_net_destroy(net)

    return 0


if __name__ == "__main__":
    sys.exit(main())
