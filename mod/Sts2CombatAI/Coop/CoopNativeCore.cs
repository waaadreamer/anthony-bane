using System;
using System.Collections.Generic;
using System.IO;
using System.Runtime.InteropServices;
using Godot;
using MegaCrit.Sts2.Core.Runs;

namespace Sts2CombatAI.Coop;

/// <summary>
/// In-process native C++20 INT8 STSN-2P (version 27) inference bridge inside `sts2_mcts.dll`.
/// Runs 100% on Host CPU (AVX2 / AVX-VNNI / AVX-512-VNNI) with zero Python, zero GPU,
/// and zero local TCP overhead. Guest PCs never call Init() and never load any weights.
/// </summary>
public static unsafe class CoopNativeCore
{
    const string LibPath = "sts2_mcts.dll";
    const int MaxCoopCands = 128;

    [StructLayout(LayoutKind.Sequential)]
    struct LiveCoopPlayerSnap
    {
        public byte char_id;
        public byte is_downed;
        public byte ready_to_end_turn;
        public byte potion_slots;
        public short hp;
        public short max_hp;
        public short block;
        public short gold;
        public short energy;
        public short max_energy;
        public short stars;
        public short osty_hp;
        public short osty_max_hp;
        public byte hand_count;
        public byte draw_count;
        public byte discard_count;
        public byte deck_count;
        public byte relic_count;
        public byte power_count;
        public byte osty_alive;
        public byte arrow_slots_total;
        public byte arrow_slots_avail;
        public byte orb_slot_count;
        public byte orb_count;
        public byte exhaust_count;
        public fixed short hand_ids[10];
        public fixed byte hand_upg[10];
        public fixed sbyte hand_cost[10];
        public fixed sbyte hand_star[10];
        public fixed byte hand_playable[10];
        public fixed short draw_ids[64];
        public fixed byte draw_upg[64];
        public fixed short discard_ids[64];
        public fixed byte discard_upg[64];
        public fixed short exhaust_ids[64];
        public fixed byte exhaust_upg[64];
        public fixed short deck_ids[80];
        public fixed byte deck_upg[80];
        public fixed short relic_ids[40];
        public fixed short potion_ids[10];
        public fixed short power_ids[20];
        public fixed short power_amts[20];
        public fixed byte orb_types[10];
        public fixed short orb_charges[10];
    }

    [StructLayout(LayoutKind.Sequential)]
    struct LiveCoopEnemySnap
    {
        public short monster_id;
        public short hp;
        public short max_hp;
        public short block;
        public short intent_dmg;
        public byte alive;
        public byte intent_type;
        public byte intent_hits;
        public byte power_count;
        public fixed short power_ids[20];
        public fixed short power_amts[20];
    }

    [StructLayout(LayoutKind.Sequential)]
    struct LiveCoopCombatSnap
    {
        public byte ascension;
        public byte act;
        public byte floor;
        public byte turn;
        public byte num_enemies;
        public byte room_type;
        public byte biome;
        public fixed byte act_boss_idx[2];
        public byte _pad1;
        public LiveCoopPlayerSnap player0;
        public LiveCoopPlayerSnap player1;
        public LiveCoopEnemySnap enemy0;
        public LiveCoopEnemySnap enemy1;
        public LiveCoopEnemySnap enemy2;
        public LiveCoopEnemySnap enemy3;
        public LiveCoopEnemySnap enemy4;
        public LiveCoopEnemySnap enemy5;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct LiveCoopMapSnap
    {
        public byte cur_row;
        public byte cur_col;
        public byte map_length;
        public byte num_rooms;
        public byte has_second_boss;
        public byte boss_stage;
        public byte valid;
        public byte _pad0;
        public fixed byte exists[133];
        public fixed byte point_type[133];
        public fixed byte child_mask[133];
        public byte _pad1;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct LiveCoopPlayerExtra
    {
        public fixed byte hand_ench_id[10];
        public fixed byte hand_ench_amt[10];
        public fixed byte hand_afflictions[10];
        public fixed byte hand_extra_flags[10];
        public fixed short hand_misc[10];
        public fixed byte deck_ench_id[80];
        public fixed byte deck_ench_amt[80];
        public byte cards_played_turn;
        public byte attacks_played_turn;
        public byte skills_played_turn;
        public byte manual_cards_played_turn;
        public byte bound_played_turn;
        public byte discards_this_turn;
        public byte shivs_played_turn;
        public byte exhausted_this_turn;
        public byte lost_hp_this_turn;
        public byte pen_nib_ctr;
        public byte nunchaku_ctr;
        public byte happy_flower_ctr;
        public byte pendulum_ctr;
        public byte tuning_fork_ctr;
        public byte iron_club_ctr;
        public byte kusarigama_ctr;
        public byte relic_flags2;
        public byte removals_used;
        public byte elites_killed;
        public byte winged_boots_charges;
        public ushort relic_flags;
        public ushort cards_drawn_combat;
        public ushort times_damaged_combat;
        public sbyte facing_enemy;
        public byte first_in_series_plays_turn;
        public byte lightning_channeled_combat;
        public byte energy_spent_turn;
        public byte metronome_orbs_channeled;
        public byte feral_zero_atks_turn;
        public byte status_drawn_turn;
        public byte defect_turn_flags;
        public byte stars_gained_turn;
        public byte stars_spent_turn;
        public byte cards_generated_combat;
        public byte galactic_dust_ctr;
        public byte void_form_played_turn;
        public byte regent_turn_flags;
        public byte orbit_inst_cnt;
        public fixed byte orbit_inst_spent[4];
        public byte monologue_inst_cnt;
        public fixed byte monologue_inst_applied[4];
        public byte osty_attacks_turn;
        public byte ethereal_played_combat;
        public byte non_initial_draws_turn;
        public byte necro_turn_flags;
        public byte wah_started_turn;
        public byte ki_started_turn;
        public byte encore_played_since;
        public byte ennui_sadness_amt;
        public ushort orbs_channeled_combat;
        public ushort forge_total_combat;
        public fixed sbyte hand_cost_delta_until_played[10];
        public fixed sbyte hand_cost_delta_combat[10];
        public fixed byte hand_replay_count[10];
        public fixed sbyte draw_cost[64];
        public fixed byte draw_ench_id[64];
        public fixed byte draw_ench_amt[64];
        public fixed sbyte discard_cost[64];
        public fixed byte discard_ench_id[64];
        public fixed byte discard_ench_amt[64];
        public fixed short draw_misc[64];
        public fixed short discard_misc[64];
        public byte cho_started_turn;
        public byte attacks_started_turn;
        public byte block_cards_this_turn;
        public byte paels_legion_cd;
        public byte sly_triggered_turn;
        public byte aeonglass_intensity;
        public short wuppy_hp;
        public short wuppy_max_hp;
        public ushort hand_cef_used_mask;
        public fixed short hand_enchant_extra[10];
        // v2 Sim-to-Real parity fields (exact 1:1 ABI match with coop_live_snap.hpp)
        public float card_rare_offset;
        public float unk_monster_odds;
        public float unk_treasure_odds;
        public float unk_shop_odds;
        public float potion_drop_odds;
        public ushort debt_gold_lost;
        public fixed short nightmare_ids[3];
        public fixed short exhaust_misc[64];
        public fixed byte exhaust_ench_id[64];
        public fixed byte exhaust_ench_amt[64];
        public fixed byte nightmare_upg[3];
        public byte nightmare_count;
        public byte sadness_generated_combat;
        public byte lullaby_paid;
        public byte girya_lifts;
        public byte joss_paper_ctr;
        public byte pollinous_core_ctr;
        public byte fake_happy_flower_ctr;
        public byte fake_tea_set_ready;
        public byte fur_coat_act;
        public byte golden_compass_act;
        public byte sword_of_stone_elites;
        public byte pumpkin_candle_left;
        public byte bone_tea_left;
        public byte ember_tea_left;
        public byte tea_discourtesy_left;
        public byte paels_wing_sacrifices;
        public byte glass_eye_left;
        public byte paels_tooth_count;
        public byte wongo_ticket_combats_left;
        public byte toy_box_wax_count;
        public byte toy_box_wax_melted;
        public byte toy_box_combats_seen;
        public byte event_combat_tag;
        public fixed byte _pad_v2[2];
    }

    [StructLayout(LayoutKind.Sequential)]
    struct LiveCoopEnemyExtra
    {
        public byte special_flags;
        public byte move_state;
        public fixed byte knockdown_flanking_mult[2];
        public fixed byte tag_team_extra[2];
        public fixed byte atk_hits_taken_by_slot[2];
        public fixed byte impaled_arrows_by_slot[2];
        public fixed byte strangle_by_slot[2];
        public fixed byte oblivion_by_slot[2];
        public fixed byte sic_em_by_slot[2];
        public fixed byte sandpit_by_slot[2];
        public byte osty_atk_hits_turn;
        public byte hit_this_turn;
        public short hp_lost_this_turn;
        public fixed byte impaled_hit_ctr_by_slot[2];
    }

    [StructLayout(LayoutKind.Sequential)]
    struct LiveCoopCombatExtra
    {
        public ushort total_cards_exhausted_combat;
        public ushort slow_cards_played_since_enemy;
        public LiveCoopMapSnap map;
        public LiveCoopPlayerExtra player0;
        public LiveCoopPlayerExtra player1;
        public LiveCoopEnemyExtra enemy0;
        public LiveCoopEnemyExtra enemy1;
        public LiveCoopEnemyExtra enemy2;
        public LiveCoopEnemyExtra enemy3;
        public LiveCoopEnemyExtra enemy4;
        public LiveCoopEnemyExtra enemy5;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct LiveCoopCardRewardSnap
    {
        public byte ascension;
        public byte act;
        public byte floor;
        public byte biome;
        public byte actor_slot;
        public byte num_offers;
        public byte can_reroll;
        public byte is_select;
        public byte picks_left;
        public fixed byte act_boss_idx[2];
        public byte elites_killed;
        public fixed byte removals_used[2];
        public fixed byte winged_boots_charges[2];
        public fixed short offer_ids[8];
        public fixed byte offer_upg[8];
        public fixed byte offer_ench_id[8];
        public fixed byte offer_ench_amt[8];
        public fixed byte offer_rarity[8];
        public LiveCoopMapSnap map;
        public LiveCoopPlayerSnap player0;
        public LiveCoopPlayerSnap player1;
        public fixed byte deck_ench_id_0[80];
        public fixed byte deck_ench_id_1[80];
        public fixed byte deck_ench_amt_0[80];
        public fixed byte deck_ench_amt_1[80];
    }

    [StructLayout(LayoutKind.Sequential)]
    struct LiveCoopMapEvalSnap
    {
        public byte ascension;
        public byte act;
        public byte floor;
        public byte biome;
        public fixed byte act_boss_idx[2];
        public byte elites_killed;
        public byte _pad0;
        public fixed byte removals_used[2];
        public fixed byte winged_boots_charges[2];
        public LiveCoopMapSnap map;
        public LiveCoopPlayerSnap player0;
        public LiveCoopPlayerSnap player1;
        public fixed byte deck_ench_id_0[80];
        public fixed byte deck_ench_id_1[80];
        public fixed byte deck_ench_amt_0[80];
        public fixed byte deck_ench_amt_1[80];
    }

    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern void coop_live_snap_sizes(out int playerSz, out int enemySz, out int combatSz);

    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern void coop_live_ext_sizes(out int playerExtSz, out int enemyExtSz, out int combatExtSz, out int cardRewSz, out int mapEvalSz);

    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl, CharSet = CharSet.Ansi)]
    static extern IntPtr coop_net_load([MarshalAs(UnmanagedType.LPUTF8Str)] string binPath, int useInt8);

    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern void coop_net_destroy(IntPtr handle);

    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern int coop_net_version(IntPtr handle);

    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern int coop_net_eval_live_combat_ext(
        IntPtr handle,
        LiveCoopCombatSnap* snap,
        LiveCoopCombatExtra* ext,
        out int outNumCands,
        int* outCandJointIds,
        float* outCandLogits,
        out float outVWin,
        out float outVMile,
        out float outVCombat,
        out float outAuxHp0,
        out float outAuxHp1,
        int useMt);

    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern int coop_net_eval_live_card_reward(
        IntPtr handle,
        LiveCoopCardRewardSnap* snap,
        out int outNumCands,
        int* outCandJointIds,
        float* outCandLogits,
        out float outVWin,
        out float outVMile,
        out float outVCombat,
        int useMt);

    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern int coop_net_eval_live_map(
        IntPtr handle,
        LiveCoopMapEvalSnap* snap,
        out int outNumCands,
        int* outCandJointIds,
        float* outCandLogits,
        out float outVWin,
        out float outVMile,
        out float outVCombat,
        int useMt);

    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern int coop_net_eval_live_run_pair(
        IntPtr handle,
        IntPtr p0RunState,
        IntPtr p1RunState,
        int coopPhase,
        int actorSlot,
        int isSharedEvent,
        int restDoneMask,
        int treasureDoneMask,
        int treasureRelicId0,
        int treasureRelicId1,
        out int outBestAct,
        out int outNumCands,
        [Out] int[] outCandActs64,
        [Out] float[] outCandProbs64,
        [Out] float[] outCandLogits64,
        out float outVWin,
        int useMt);

    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern int coop_obs_flat_size();

    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern int coop_encode_live_combat_ext_flat(
        LiveCoopCombatSnap* snap,
        LiveCoopCombatExtra* ext,
        byte* outFlat);

    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern int coop_encode_live_card_reward_flat(
        LiveCoopCardRewardSnap* snap,
        byte* outFlat);

    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern int coop_encode_live_run_pair_flat(
        IntPtr p0RunState,
        IntPtr p1RunState,
        int coopPhase,
        int actorSlot,
        int isSharedEvent,
        int restDoneMask,
        int treasureDoneMask,
        int treasureRelicId0,
        int treasureRelicId1,
        byte* outFlat);

    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern int coop_encode_live_combat_choice_flat(
        LiveCoopCombatSnap* snap,
        LiveCoopCombatExtra* ext,
        int actorSlot,
        E2Ev3ModAdvisor.LiveCombatChoiceSync* ch,
        byte* outFlat);

    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern int coop_net_eval_live_combat_choice(
        IntPtr handle,
        LiveCoopCombatSnap* snap,
        LiveCoopCombatExtra* ext,
        int actorSlot,
        E2Ev3ModAdvisor.LiveCombatChoiceSync* ch,
        out int outBestAct,
        out int outNumCands,
        [Out] int[] outCandActs64,
        [Out] float[] outCandProbs64,
        [Out] float[] outCandLogits64,
        out float outVWin,
        int useMt);

    static readonly object _lock = new();
    static IntPtr _netHandle = IntPtr.Zero;
    static string _loadedPath = "";
    static long _lastMismatchLogMs;

    // Optional RTX 4090 PyTorch BF16 binary GPU server client (100% same C++ CoopObsFlat encoding!)
    static System.Net.Sockets.TcpClient? _gpuClient;
    static System.Net.Sockets.NetworkStream? _gpuStream;
    static byte[]? _gpuReqBuf;
    static byte[]? _gpuRespBuf;
    static int _gpuFlatSize;

    // Live bridge parity telemetry (for real-game sim-to-real auditing!)
    public static long DiagCombatEvals;
    public static long DiagCombatUnmatchedEvals;
    public static long DiagCombatTotalUnmatched;
    public static long DiagCombatFallbackZeroMatch;
    public static Action<string>? DiagMismatchCallback;

    public readonly record struct CardRewardOfferInput(int CardId, bool Upgraded, byte EnchId, byte EnchAmt, byte Rarity);
    public readonly record struct CardRewardScoredItem(int OfferIdx, bool IsSkip, bool IsReroll, int LocalActId, float Logit, float Prob);
    public readonly record struct MapScoredItem(int Col, int PotionSlot, bool IsDiscard, int LocalActId, float Logit, float Prob);

    public static bool IsGpuServerConnected => _gpuStream != null;
    public static bool IsLoaded => _netHandle != IntPtr.Zero || _gpuStream != null;
    public static string LoadedPath => _gpuStream != null ? "RTX4090_BF16_GPU" : _loadedPath;

    public static bool ConnectGpuServer(string host = "127.0.0.1", int port = 28767)
    {
        lock (_lock)
        {
            DisconnectGpuServerLocked();
            try
            {
                coop_live_snap_sizes(out int pSz, out int eSz, out int cSz);
                if (pSz != sizeof(LiveCoopPlayerSnap) || eSz != sizeof(LiveCoopEnemySnap) || cSz != sizeof(LiveCoopCombatSnap))
                {
                    Console.Error.WriteLine($"[Sts2CombatAI.Coop] GPU ABI mismatch! C++=({pSz},{eSz},{cSz}) vs C#=({sizeof(LiveCoopPlayerSnap)},{sizeof(LiveCoopEnemySnap)},{sizeof(LiveCoopCombatSnap)})");
                    return false;
                }
                coop_live_ext_sizes(out int pExtSz, out int eExtSz, out int cExtSz, out int crSz, out int mapEvalSz);
                if (pExtSz != sizeof(LiveCoopPlayerExtra) || eExtSz != sizeof(LiveCoopEnemyExtra) || cExtSz != sizeof(LiveCoopCombatExtra) || crSz != sizeof(LiveCoopCardRewardSnap) || mapEvalSz != sizeof(LiveCoopMapEvalSnap))
                {
                    Console.Error.WriteLine($"[Sts2CombatAI.Coop] GPU Ext ABI mismatch! C++=({pExtSz},{eExtSz},{cExtSz},{crSz},{mapEvalSz}) vs C#=({sizeof(LiveCoopPlayerExtra)},{sizeof(LiveCoopEnemyExtra)},{sizeof(LiveCoopCombatExtra)},{sizeof(LiveCoopCardRewardSnap)},{sizeof(LiveCoopMapEvalSnap)})");
                    return false;
                }
                int flatSz = coop_obs_flat_size();
                if (flatSz <= 0) return false;
                var cli = new System.Net.Sockets.TcpClient { NoDelay = true };
                cli.Connect(host, port);
                _gpuClient = cli;
                _gpuStream = cli.GetStream();
                _gpuFlatSize = flatSz;
                _gpuReqBuf = new byte[4 + flatSz];
                _gpuReqBuf[0] = 1; // B = 1 (little-endian uint32)
                _gpuRespBuf = new byte[133 * 4];
                return true;
            }
            catch
            {
                DisconnectGpuServerLocked();
                return false;
            }
        }
    }

    public static void DisconnectGpuServer()
    {
        lock (_lock) { DisconnectGpuServerLocked(); }
    }

    static void DisconnectGpuServerLocked()
    {
        try { _gpuStream?.Dispose(); } catch { }
        try { _gpuClient?.Close(); } catch { }
        _gpuStream = null;
        _gpuClient = null;
    }

    static bool EvalFlatOnGpuLocked(
        out int outNumCands,
        int* outCandJointIds,
        float* outCandLogits,
        out float outVWin,
        out float outVMile,
        out float outVCombat,
        out float outAuxHp0,
        out float outAuxHp1)
    {
        outNumCands = 0;
        outVWin = 0.5f; outVMile = 0f; outVCombat = 0f; outAuxHp0 = 0.5f; outAuxHp1 = 0.5f;
        if (_gpuStream == null || _gpuReqBuf == null || _gpuRespBuf == null) return false;
        try
        {
            _gpuStream.Write(_gpuReqBuf, 0, _gpuReqBuf.Length);
            int got = 0;
            while (got < _gpuRespBuf.Length)
            {
                int r = _gpuStream.Read(_gpuRespBuf, got, _gpuRespBuf.Length - got);
                if (r <= 0) { DisconnectGpuServerLocked(); return false; }
                got += r;
            }
            // Extract cand_mask (offset: flatSz - 3 - 128 - 128) and cand_env_act_id (offset in CoopObsFlat)
            // Exact byte offsets in CoopObsFlat:
            //   globals_2p: 1280, relic_bits: 1664, p_ctx: 64, s_ctx: 32 -> 3040
            //   act_types: 268, act_eids: 268, act_feats: 6432 -> 10008
            //   deck_eids: 384, relic_eids: 320, cand_feats: 16384 -> 27096
            //   cand_env_act_id[128]: offset 27096 (512 B)
            //   cand_mask[128]: offset _gpuFlatSize - 259 (128 B)
            const int offEnvActId = 27096;
            int offCandMask = _gpuFlatSize - 3 - 128 - 128;
            fixed (byte* reqPtr = _gpuReqBuf)
            fixed (byte* respPtr = _gpuRespBuf)
            {
                byte* flatPtr = reqPtr + 4;
                int* envIds = (int*)(flatPtr + offEnvActId);
                byte* maskPtr = flatPtr + offCandMask;
                float* respF = (float*)respPtr;
                int n = 0;
                for (int i = 0; i < 128; i++)
                {
                    if (maskPtr[i] != 0)
                    {
                        outCandJointIds[n] = envIds[i];
                        outCandLogits[n] = respF[i];
                        n++;
                    }
                }
                outNumCands = n;
                outVWin = respF[128];
                outVMile = respF[129];
                outVCombat = respF[130];
                outAuxHp0 = respF[131];
                outAuxHp1 = respF[132];
            }
            return outNumCands > 0;
        }
        catch
        {
            DisconnectGpuServerLocked();
            return false;
        }
    }

    public static bool Init(string binPath, int useInt8 = 1)
    {
        lock (_lock)
        {
            if (_netHandle != IntPtr.Zero) return true;
            if (string.IsNullOrWhiteSpace(binPath) || !File.Exists(binPath)) return false;

            try
            {
                coop_live_snap_sizes(out int pSz, out int eSz, out int cSz);
                int csP = sizeof(LiveCoopPlayerSnap);
                int csE = sizeof(LiveCoopEnemySnap);
                int csC = sizeof(LiveCoopCombatSnap);
                if (pSz != csP || eSz != csE || cSz != csC)
                {
                    GD.PrintErr($"[Sts2CombatAI.Coop] Native ABI mismatch! C++=({pSz},{eSz},{cSz}) vs C#=({csP},{csE},{csC})");
                    return false;
                }
                coop_live_ext_sizes(out int pExtSz, out int eExtSz, out int cExtSz, out int crSz, out int mapEvalSz);
                int csPExt = sizeof(LiveCoopPlayerExtra);
                int csEExt = sizeof(LiveCoopEnemyExtra);
                int csCExt = sizeof(LiveCoopCombatExtra);
                int csCr = sizeof(LiveCoopCardRewardSnap);
                int csMapEval = sizeof(LiveCoopMapEvalSnap);
                if (pExtSz != csPExt || eExtSz != csEExt || cExtSz != csCExt || crSz != csCr || mapEvalSz != csMapEval)
                {
                    GD.PrintErr($"[Sts2CombatAI.Coop] Native Ext ABI mismatch! C++=({pExtSz},{eExtSz},{cExtSz},{crSz},{mapEvalSz}) vs C#=({csPExt},{csEExt},{csCExt},{csCr},{csMapEval})");
                    return false;
                }

                IntPtr h = coop_net_load(binPath, useInt8);
                if (h == IntPtr.Zero)
                {
                    GD.PrintErr($"[Sts2CombatAI.Coop] coop_net_load failed for: {binPath}");
                    return false;
                }
                int ver = coop_net_version(h);
                if (ver != 27)
                {
                    GD.PrintErr($"[Sts2CombatAI.Coop] Unexpected STSN-2P version {ver} (expected 27) for: {binPath}");
                    coop_net_destroy(h);
                    return false;
                }
                _netHandle = h;
                _loadedPath = binPath;
                GD.Print($"[Sts2CombatAI.Coop] Loaded native C++ INT8 STSN-2P (v{ver}): {binPath}");
                return true;
            }
            catch (Exception ex)
            {
                GD.PrintErr($"[Sts2CombatAI.Coop] Failed to initialize native C++ STSN-2P: {ex.Message}");
                return false;
            }
        }
    }

    public static void Shutdown()
    {
        lock (_lock)
        {
            if (_netHandle != IntPtr.Zero)
            {
                try { coop_net_destroy(_netHandle); } catch { }
                _netHandle = IntPtr.Zero;
                _loadedPath = "";
            }
        }
    }

    static void FillPlayer(ref LiveCoopPlayerSnap dst, CoopPlayerSnap src)
    {
        dst.char_id = (byte)Math.Clamp(src.CharId, 0, 5);
        dst.is_downed = (byte)(src.IsDowned ? 1 : 0);
        dst.ready_to_end_turn = (byte)(src.ReadyToEndTurn ? 1 : 0);
        int pSlots = (src.PotionIds != null && src.PotionIds.Length > 0) ? Math.Clamp(src.PotionIds.Length, 1, 10) : 3;
        dst.potion_slots = (byte)pSlots;
        dst.hp = (short)Math.Clamp(src.Hp, 0, 30000);
        dst.max_hp = (short)Math.Clamp(src.MaxHp, 1, 30000);
        dst.block = (short)Math.Clamp(src.Block, 0, 30000);
        dst.gold = (short)Math.Clamp(src.Gold, 0, 30000);
        dst.energy = (short)Math.Clamp(src.Energy, 0, 99);
        dst.max_energy = (short)Math.Clamp(src.MaxEnergy, 1, 99);
        dst.stars = (short)Math.Clamp(src.Stars, 0, 255);
        dst.osty_alive = (byte)(src.OstyAlive ? 1 : 0);
        dst.osty_hp = (short)Math.Clamp(src.OstyHp, 0, 30000);
        dst.osty_max_hp = (short)Math.Clamp(src.OstyMaxHp, 0, 30000);
        dst.arrow_slots_total = (byte)Math.Clamp(src.ArrowSlotsTotal, 0, 20);
        dst.arrow_slots_avail = (byte)Math.Clamp(src.ArrowSlotsAvail, 0, dst.arrow_slots_total);
        dst.orb_slot_count = (byte)Math.Clamp(src.OrbSlotCount, 0, 10);

        int noc = src.OrbTypes != null ? Math.Min(10, src.OrbTypes.Length) : 0;
        dst.orb_count = (byte)noc;
        for (int i = 0; i < noc; i++)
        {
            dst.orb_types[i] = (byte)Math.Clamp(src.OrbTypes![i], 0, 5);
            dst.orb_charges[i] = (src.OrbCharges != null && i < src.OrbCharges.Length)
                ? (short)Math.Clamp(src.OrbCharges[i], 0, 30000)
                : (short)0;
        }

        int nh = src.HandCardIds != null ? Math.Min(10, src.HandCardIds.Length) : 0;
        dst.hand_count = (byte)nh;
        for (int i = 0; i < nh; i++)
        {
            dst.hand_ids[i] = (short)src.HandCardIds![i];
            dst.hand_upg[i] = (byte)((src.HandUpgraded != null && i < src.HandUpgraded.Length && src.HandUpgraded[i]) ? 1 : 0);
            dst.hand_cost[i] = (src.HandCosts != null && i < src.HandCosts.Length)
                ? (sbyte)Math.Clamp(src.HandCosts[i], -2, 99)
                : (sbyte)-1;
            dst.hand_star[i] = (src.HandStarCosts != null && i < src.HandStarCosts.Length)
                ? (sbyte)Math.Clamp(src.HandStarCosts[i], -1, 99)
                : (sbyte)-1;
            dst.hand_playable[i] = (byte)((src.HandPlayable == null || i >= src.HandPlayable.Length || src.HandPlayable[i]) ? 1 : 0);
        }

        int ndr = src.DrawCardIds != null ? Math.Min(64, src.DrawCardIds.Length) : 0;
        dst.draw_count = (byte)ndr;
        for (int i = 0; i < ndr; i++)
        {
            dst.draw_ids[i] = (short)src.DrawCardIds![i];
            dst.draw_upg[i] = (byte)((src.DrawUpgraded != null && i < src.DrawUpgraded.Length && src.DrawUpgraded[i]) ? 1 : 0);
        }

        int ndi = src.DiscardCardIds != null ? Math.Min(64, src.DiscardCardIds.Length) : 0;
        dst.discard_count = (byte)ndi;
        for (int i = 0; i < ndi; i++)
        {
            dst.discard_ids[i] = (short)src.DiscardCardIds![i];
            dst.discard_upg[i] = (byte)((src.DiscardUpgraded != null && i < src.DiscardUpgraded.Length && src.DiscardUpgraded[i]) ? 1 : 0);
        }

        int nex = src.ExhaustCardIds != null ? Math.Min(64, src.ExhaustCardIds.Length) : 0;
        dst.exhaust_count = (byte)nex;
        for (int i = 0; i < nex; i++)
        {
            dst.exhaust_ids[i] = (short)src.ExhaustCardIds![i];
            dst.exhaust_upg[i] = (byte)((src.ExhaustUpgraded != null && i < src.ExhaustUpgraded.Length && src.ExhaustUpgraded[i]) ? 1 : 0);
        }

        int ndk = src.DeckCardIds != null ? Math.Min(80, src.DeckCardIds.Length) : 0;
        dst.deck_count = (byte)ndk;
        for (int i = 0; i < ndk; i++)
        {
            dst.deck_ids[i] = (short)src.DeckCardIds![i];
            dst.deck_upg[i] = (byte)((src.DeckUpgraded != null && i < src.DeckUpgraded.Length && src.DeckUpgraded[i]) ? 1 : 0);
        }

        int nr = src.RelicIds != null ? Math.Min(40, src.RelicIds.Length) : 0;
        dst.relic_count = (byte)nr;
        for (int i = 0; i < nr; i++) dst.relic_ids[i] = (short)src.RelicIds![i];

        if (src.PotionIds != null)
        {
            int npot = Math.Min(10, src.PotionIds.Length);
            for (int i = 0; i < npot; i++) dst.potion_ids[i] = (short)src.PotionIds[i];
        }

        int npw = (src.PowerIds != null && src.PowerAmounts != null)
            ? Math.Min(20, Math.Min(src.PowerIds.Length, src.PowerAmounts.Length))
            : 0;
        dst.power_count = (byte)npw;
        for (int i = 0; i < npw; i++)
        {
            dst.power_ids[i] = (short)src.PowerIds![i];
            dst.power_amts[i] = (short)Math.Clamp(src.PowerAmounts![i], -32000, 32000);
        }
    }

    static void FillEnemy(ref LiveCoopEnemySnap dst, CoopEnemySnap src)
    {
        dst.monster_id = (short)src.MonsterId;
        dst.hp = (short)Math.Clamp(src.Hp, 0, 30000);
        dst.max_hp = (short)Math.Clamp(src.MaxHp, 1, 30000);
        dst.block = (short)Math.Clamp(src.Block, 0, 30000);
        dst.alive = (byte)(src.Alive ? 1 : 0);
        dst.intent_dmg = (short)Math.Clamp(src.IntentDamage, 0, 30000);
        dst.intent_hits = (byte)Math.Clamp(src.IntentHits, 0, 255);
        int defaultIt = dst.intent_dmg > 0 ? 1 : 9;
        dst.intent_type = (byte)Math.Clamp(src.IntentType >= 0 ? src.IntentType : defaultIt, 0, 9);

        int epw = (src.PowerIds != null && src.PowerAmounts != null)
            ? Math.Min(20, Math.Min(src.PowerIds.Length, src.PowerAmounts.Length))
            : 0;
        dst.power_count = (byte)epw;
        for (int i = 0; i < epw; i++)
        {
            dst.power_ids[i] = (short)src.PowerIds![i];
            dst.power_amts[i] = (short)Math.Clamp(src.PowerAmounts![i], -32000, 32000);
        }
    }

    static void FillMapSnap(ref LiveCoopMapSnap dst, CoopMapSnap? src)
    {
        if (src == null || !src.Valid) return;
        dst.cur_row = src.CurRow;
        dst.cur_col = src.CurCol;
        dst.map_length = src.MapLength;
        dst.num_rooms = src.NumRooms;
        dst.has_second_boss = (byte)(src.HasSecondBoss ? 1 : 0);
        dst.boss_stage = src.BossStage;
        dst.valid = 1;
        if (src.Exists != null)
        {
            int n = Math.Min(133, src.Exists.Length);
            for (int i = 0; i < n; i++) dst.exists[i] = src.Exists[i];
        }
        if (src.PointType != null)
        {
            int n = Math.Min(133, src.PointType.Length);
            for (int i = 0; i < n; i++) dst.point_type[i] = src.PointType[i];
        }
        if (src.ChildMask != null)
        {
            int n = Math.Min(133, src.ChildMask.Length);
            for (int i = 0; i < n; i++) dst.child_mask[i] = src.ChildMask[i];
        }
    }

    static void FillPlayerExtra(ref LiveCoopPlayerExtra dst, CoopPlayerSnap src, int elitesKilled)
    {
        int nh = src.HandCardIds != null ? Math.Min(10, src.HandCardIds.Length) : 0;
        for (int i = 0; i < nh; i++)
        {
            if (src.HandEnchIds != null && i < src.HandEnchIds.Length) dst.hand_ench_id[i] = src.HandEnchIds[i];
            if (src.HandEnchAmts != null && i < src.HandEnchAmts.Length) dst.hand_ench_amt[i] = src.HandEnchAmts[i];
            if (src.HandAfflictions != null && i < src.HandAfflictions.Length) dst.hand_afflictions[i] = src.HandAfflictions[i];
            if (src.HandExtraFlags != null && i < src.HandExtraFlags.Length) dst.hand_extra_flags[i] = src.HandExtraFlags[i];
            if (src.HandMisc != null && i < src.HandMisc.Length) dst.hand_misc[i] = src.HandMisc[i];
        }
        int ndk = src.DeckCardIds != null ? Math.Min(80, src.DeckCardIds.Length) : 0;
        for (int i = 0; i < ndk; i++)
        {
            if (src.DeckEnchIds != null && i < src.DeckEnchIds.Length) dst.deck_ench_id[i] = src.DeckEnchIds[i];
            if (src.DeckEnchAmts != null && i < src.DeckEnchAmts.Length) dst.deck_ench_amt[i] = src.DeckEnchAmts[i];
        }
        dst.cards_played_turn = (byte)Math.Clamp(src.CardsPlayedTurn, 0, 255);
        dst.attacks_played_turn = (byte)Math.Clamp(src.AttacksPlayedTurn, 0, 255);
        dst.skills_played_turn = (byte)Math.Clamp(src.SkillsPlayedTurn, 0, 255);
        dst.manual_cards_played_turn = (byte)Math.Clamp(src.ManualCardsPlayedTurn, 0, 255);
        dst.bound_played_turn = (byte)Math.Clamp(src.BoundPlayedTurn, 0, 255);
        dst.discards_this_turn = (byte)Math.Clamp(src.DiscardsThisTurn, 0, 255);
        dst.shivs_played_turn = (byte)Math.Clamp(src.ShivsPlayedTurn, 0, 255);
        dst.exhausted_this_turn = (byte)(src.ExhaustedThisTurn ? 1 : 0);
        dst.lost_hp_this_turn = (byte)(src.LostHpThisTurn ? 1 : 0);
        dst.pen_nib_ctr = (byte)Math.Clamp(src.PenNibCtr, 0, 10);
        dst.nunchaku_ctr = (byte)Math.Clamp(src.NunchakuCtr, 0, 10);
        dst.happy_flower_ctr = (byte)Math.Clamp(src.HappyFlowerCtr, 0, 3);
        dst.pendulum_ctr = (byte)Math.Clamp(src.PendulumCtr, 0, 3);
        dst.tuning_fork_ctr = (byte)Math.Clamp(src.TuningForkCtr, 0, 10);
        dst.iron_club_ctr = (byte)Math.Clamp(src.IronClubCtr, 0, 4);
        dst.kusarigama_ctr = (byte)Math.Clamp(src.KusarigamaCtr, 0, 3);
        dst.relic_flags = src.RelicFlags;
        dst.relic_flags2 = src.RelicFlags2;
        dst.removals_used = (byte)Math.Clamp(src.RemovalsUsed, 0, 255);
        dst.elites_killed = (byte)Math.Clamp(elitesKilled, 0, 255);
        dst.winged_boots_charges = (byte)Math.Clamp(src.WingedBootsCharges, 0, 10);
        dst.cards_drawn_combat = (ushort)Math.Clamp(src.CardsDrawnCombat, 0, 65000);
        dst.times_damaged_combat = (ushort)Math.Clamp(src.TimesDamagedCombat, 0, 65000);
        dst.facing_enemy = src.FacingEnemy;
        dst.first_in_series_plays_turn = (byte)Math.Clamp(src.FirstInSeriesPlaysTurn, 0, 255);
        dst.lightning_channeled_combat = (byte)Math.Clamp(src.LightningChanneledCombat, 0, 255);
        dst.energy_spent_turn = (byte)Math.Clamp(src.EnergySpentTurn, 0, 255);
        dst.metronome_orbs_channeled = (byte)Math.Clamp(src.MetronomeOrbsChanneled, 0, 255);
        dst.feral_zero_atks_turn = (byte)Math.Clamp(src.FeralZeroAtksTurn, 0, 255);
        dst.status_drawn_turn = (byte)Math.Clamp(src.StatusDrawnTurn, 0, 255);
        dst.defect_turn_flags = src.DefectTurnFlags;
        dst.orbs_channeled_combat = (ushort)Math.Clamp(src.OrbsChanneledCombat, 0, 65000);
        dst.stars_gained_turn = (byte)Math.Clamp(src.StarsGainedTurn, 0, 255);
        dst.stars_spent_turn = (byte)Math.Clamp(src.StarsSpentTurn, 0, 255);
        dst.cards_generated_combat = (byte)Math.Clamp(src.CardsGeneratedCombat, 0, 255);
        dst.galactic_dust_ctr = (byte)Math.Clamp(src.GalacticDustCtr, 0, 9);
        dst.void_form_played_turn = (byte)Math.Clamp(src.VoidFormPlayedTurn, 0, 255);
        dst.regent_turn_flags = src.RegentTurnFlags;
        dst.orbit_inst_cnt = (byte)Math.Clamp((int)src.OrbitInstCnt, 0, 4);
        if (src.OrbitInstSpent != null)
            for (int i = 0; i < 4 && i < src.OrbitInstSpent.Length; i++) dst.orbit_inst_spent[i] = src.OrbitInstSpent[i];
        dst.monologue_inst_cnt = (byte)Math.Clamp((int)src.MonologueInstCnt, 0, 4);
        if (src.MonologueInstApplied != null)
            for (int i = 0; i < 4 && i < src.MonologueInstApplied.Length; i++) dst.monologue_inst_applied[i] = src.MonologueInstApplied[i];
        dst.forge_total_combat = (ushort)Math.Clamp(src.ForgeTotalCombat, 0, 65000);
        dst.osty_attacks_turn = (byte)Math.Clamp(src.OstyAttacksTurn, 0, 255);
        dst.ethereal_played_combat = (byte)Math.Clamp(src.EtherealPlayedCombat, 0, 255);
        dst.non_initial_draws_turn = (byte)Math.Clamp(src.NonInitialDrawsTurn, 0, 255);
        dst.necro_turn_flags = src.NecroTurnFlags;
        dst.wah_started_turn = (byte)Math.Clamp(src.WahStartedTurn, 0, 255);
        dst.cho_started_turn = (byte)Math.Clamp(src.ChoStartedTurn, 0, 255);
        dst.ki_started_turn = (byte)Math.Clamp(src.KiStartedTurn, 0, 255);
        dst.encore_played_since = (byte)Math.Clamp(src.EncorePlayedSince, 0, 255);
        dst.ennui_sadness_amt = (byte)Math.Clamp(src.EnnuiSadnessAmt, 0, 255);
        dst.attacks_started_turn = (byte)Math.Clamp(src.AttacksStartedTurn, 0, 255);
        dst.block_cards_this_turn = (byte)Math.Clamp(src.BlockCardsThisTurn, 0, 255);
        dst.paels_legion_cd = (byte)Math.Clamp(src.PaelsLegionCd, 0, 2);
        dst.sly_triggered_turn = (byte)Math.Clamp(src.SlyTriggeredTurn, 0, 255);
        dst.aeonglass_intensity = (byte)Math.Clamp((int)src.AeonglassIntensity, 0, 20);
        dst.wuppy_hp = (short)Math.Clamp(src.WuppyHp, 0, 30000);
        dst.wuppy_max_hp = (short)Math.Clamp(src.WuppyMaxHp, 0, 30000);
        dst.hand_cef_used_mask = src.HandCefUsedMask;
        for (int i = 0; i < nh; i++)
        {
            if (src.HandCostDeltaUntilPlayed != null && i < src.HandCostDeltaUntilPlayed.Length) dst.hand_cost_delta_until_played[i] = src.HandCostDeltaUntilPlayed[i];
            if (src.HandCostDeltaCombat != null && i < src.HandCostDeltaCombat.Length) dst.hand_cost_delta_combat[i] = src.HandCostDeltaCombat[i];
            if (src.HandReplayCount != null && i < src.HandReplayCount.Length) dst.hand_replay_count[i] = src.HandReplayCount[i];
            if (src.HandEnchantExtra != null && i < src.HandEnchantExtra.Length) dst.hand_enchant_extra[i] = src.HandEnchantExtra[i];
        }
        for (int i = 0; i < 64; i++) { dst.draw_cost[i] = -1; dst.discard_cost[i] = -1; }
        int ndr = src.DrawCardIds != null ? Math.Min(64, src.DrawCardIds.Length) : 0;
        for (int i = 0; i < ndr; i++)
        {
            if (src.DrawCosts != null && i < src.DrawCosts.Length) dst.draw_cost[i] = src.DrawCosts[i];
            if (src.DrawEnchIds != null && i < src.DrawEnchIds.Length) dst.draw_ench_id[i] = src.DrawEnchIds[i];
            if (src.DrawEnchAmts != null && i < src.DrawEnchAmts.Length) dst.draw_ench_amt[i] = src.DrawEnchAmts[i];
            if (src.DrawMisc != null && i < src.DrawMisc.Length) dst.draw_misc[i] = src.DrawMisc[i];
        }
        int ndi = src.DiscardCardIds != null ? Math.Min(64, src.DiscardCardIds.Length) : 0;
        for (int i = 0; i < ndi; i++)
        {
            if (src.DiscardCosts != null && i < src.DiscardCosts.Length) dst.discard_cost[i] = src.DiscardCosts[i];
            if (src.DiscardEnchIds != null && i < src.DiscardEnchIds.Length) dst.discard_ench_id[i] = src.DiscardEnchIds[i];
            if (src.DiscardEnchAmts != null && i < src.DiscardEnchAmts.Length) dst.discard_ench_amt[i] = src.DiscardEnchAmts[i];
            if (src.DiscardMisc != null && i < src.DiscardMisc.Length) dst.discard_misc[i] = src.DiscardMisc[i];
        }
        int nex = src.ExhaustCardIds != null ? Math.Min(64, src.ExhaustCardIds.Length) : 0;
        for (int i = 0; i < nex; i++)
        {
            if (src.ExhaustMisc != null && i < src.ExhaustMisc.Length) dst.exhaust_misc[i] = src.ExhaustMisc[i];
            if (src.ExhaustEnchIds != null && i < src.ExhaustEnchIds.Length) dst.exhaust_ench_id[i] = src.ExhaustEnchIds[i];
            if (src.ExhaustEnchAmts != null && i < src.ExhaustEnchAmts.Length) dst.exhaust_ench_amt[i] = src.ExhaustEnchAmts[i];
        }
        // v2 Sim-to-Real parity fields
        dst.card_rare_offset = src.CardRareOffset;
        dst.unk_monster_odds = src.UnkMonsterOdds;
        dst.unk_treasure_odds = src.UnkTreasureOdds;
        dst.unk_shop_odds = src.UnkShopOdds;
        dst.potion_drop_odds = src.PotionDropOdds;
        dst.debt_gold_lost = src.DebtGoldLost;
        int nmc = src.NightmareIds != null ? Math.Min(3, src.NightmareIds.Length) : 0;
        dst.nightmare_count = (byte)nmc;
        for (int i = 0; i < nmc; i++)
        {
            dst.nightmare_ids[i] = (short)src.NightmareIds![i];
            dst.nightmare_upg[i] = (byte)((src.NightmareUpgraded != null && i < src.NightmareUpgraded.Length && src.NightmareUpgraded[i]) ? 1 : 0);
        }
        dst.sadness_generated_combat = src.SadnessGeneratedCombat;
        dst.lullaby_paid = (byte)(src.LullabyPaid ? 1 : 0);
        dst.girya_lifts = src.GiryaLifts;
        dst.joss_paper_ctr = src.JossPaperCtr;
        dst.pollinous_core_ctr = src.PollinousCoreCtr;
        dst.fake_happy_flower_ctr = src.FakeHappyFlowerCtr;
        dst.fake_tea_set_ready = (byte)(src.FakeTeaSetReady ? 1 : 0);
        dst.fur_coat_act = src.FurCoatAct;
        dst.golden_compass_act = src.GoldenCompassAct;
        dst.sword_of_stone_elites = src.SwordOfStoneElites;
        dst.pumpkin_candle_left = src.PumpkinCandleLeft;
        dst.bone_tea_left = src.BoneTeaLeft;
        dst.ember_tea_left = src.EmberTeaLeft;
        dst.tea_discourtesy_left = src.TeaDiscourtesyLeft;
        dst.paels_wing_sacrifices = src.PaelsWingSacrifices;
        dst.glass_eye_left = src.GlassEyeLeft;
        dst.paels_tooth_count = src.PaelsToothCount;
        dst.wongo_ticket_combats_left = src.WongoTicketCombatsLeft;
        dst.toy_box_wax_count = src.ToyBoxWaxCount;
        dst.toy_box_wax_melted = src.ToyBoxWaxMelted;
        dst.toy_box_combats_seen = src.ToyBoxCombatsSeen;
        dst.event_combat_tag = src.EventCombatTag;
    }

    static void FillEnemyExtra(ref LiveCoopEnemyExtra dst, CoopEnemySnap src)
    {
        dst.special_flags = src.SpecialFlags;
        dst.move_state = src.MoveState;
        dst.osty_atk_hits_turn = src.OstyAtkHitsTurn;
        dst.hit_this_turn = src.HitThisTurn;
        dst.hp_lost_this_turn = src.HpLostThisTurn;
        for (int s = 0; s < 2; s++)
        {
            dst.knockdown_flanking_mult[s] = (src.KnockdownFlankingMult != null && s < src.KnockdownFlankingMult.Length) ? Math.Max((byte)1, src.KnockdownFlankingMult[s]) : (byte)1;
            dst.tag_team_extra[s] = (src.TagTeamExtra != null && s < src.TagTeamExtra.Length) ? src.TagTeamExtra[s] : (byte)0;
            dst.atk_hits_taken_by_slot[s] = (src.AtkHitsBySlot != null && s < src.AtkHitsBySlot.Length) ? src.AtkHitsBySlot[s] : (byte)0;
            dst.impaled_arrows_by_slot[s] = (src.ImpaledArrowsBySlot != null && s < src.ImpaledArrowsBySlot.Length) ? src.ImpaledArrowsBySlot[s] : (byte)0;
            dst.impaled_hit_ctr_by_slot[s] = (src.ImpaledHitCtrBySlot != null && s < src.ImpaledHitCtrBySlot.Length) ? src.ImpaledHitCtrBySlot[s] : (byte)0;
            dst.strangle_by_slot[s] = (src.StrangleBySlot != null && s < src.StrangleBySlot.Length) ? src.StrangleBySlot[s] : (byte)0;
            dst.oblivion_by_slot[s] = (src.OblivionBySlot != null && s < src.OblivionBySlot.Length) ? src.OblivionBySlot[s] : (byte)0;
            dst.sic_em_by_slot[s] = (src.SicEmBySlot != null && s < src.SicEmBySlot.Length) ? src.SicEmBySlot[s] : (byte)0;
            dst.sandpit_by_slot[s] = (src.SandpitBySlot != null && s < src.SandpitBySlot.Length) ? src.SandpitBySlot[s] : (byte)0;
        }
    }

    static void BuildCombatSnapAndExtra(CoopHostSnapshot snap, out LiveCoopCombatSnap cs, out LiveCoopCombatExtra ext)
    {
        cs = default;
        ext = default;
        cs.ascension = (byte)Math.Clamp(snap.Ascension, 0, 20);
        cs.act = (byte)Math.Clamp(snap.Act, 1, 3);
        cs.floor = (byte)Math.Clamp(snap.Floor, 0, 60);
        cs.turn = (byte)Math.Clamp(snap.Turn, 1, 255);
        cs.room_type = (byte)Math.Clamp(snap.RoomType, 0, 2);
        cs.biome = (byte)Math.Clamp(snap.Biome, 0, 3);
        if (snap.ActBossIdx != null && snap.ActBossIdx.Length > 0) cs.act_boss_idx[0] = (byte)Math.Clamp(snap.ActBossIdx[0], 0, 255);
        if (snap.ActBossIdx != null && snap.ActBossIdx.Length > 1) cs.act_boss_idx[1] = (byte)Math.Clamp(snap.ActBossIdx[1], 0, 255);

        ext.total_cards_exhausted_combat = (ushort)Math.Clamp(snap.TotalCardsExhaustedCombat, 0, 65000);
        ext.slow_cards_played_since_enemy = (ushort)Math.Clamp(snap.SlowCardsPlayedSinceEnemy, 0, 65000);
        FillMapSnap(ref ext.map, snap.Map);

        if (snap.Players != null)
        {
            if (snap.Players.Length > 0) { FillPlayer(ref cs.player0, snap.Players[0]); FillPlayerExtra(ref ext.player0, snap.Players[0], snap.ElitesKilled); }
            if (snap.Players.Length > 1) { FillPlayer(ref cs.player1, snap.Players[1]); FillPlayerExtra(ref ext.player1, snap.Players[1], snap.ElitesKilled); }
        }

        int ne = snap.Enemies != null ? Math.Min(6, snap.Enemies.Length) : 0;
        cs.num_enemies = (byte)ne;
        if (ne > 0) { FillEnemy(ref cs.enemy0, snap.Enemies![0]); FillEnemyExtra(ref ext.enemy0, snap.Enemies![0]); }
        if (ne > 1) { FillEnemy(ref cs.enemy1, snap.Enemies![1]); FillEnemyExtra(ref ext.enemy1, snap.Enemies![1]); }
        if (ne > 2) { FillEnemy(ref cs.enemy2, snap.Enemies![2]); FillEnemyExtra(ref ext.enemy2, snap.Enemies![2]); }
        if (ne > 3) { FillEnemy(ref cs.enemy3, snap.Enemies![3]); FillEnemyExtra(ref ext.enemy3, snap.Enemies![3]); }
        if (ne > 4) { FillEnemy(ref cs.enemy4, snap.Enemies![4]); FillEnemyExtra(ref ext.enemy4, snap.Enemies![4]); }
        if (ne > 5) { FillEnemy(ref cs.enemy5, snap.Enemies![5]); FillEnemyExtra(ref ext.enemy5, snap.Enemies![5]); }
    }

    internal static bool EvalLiveCombatChoice(
        CoopHostSnapshot snap,
        int actorSlot,
        ref E2Ev3ModAdvisor.LiveCombatChoiceSync ch,
        out int bestAct,
        out int numCands,
        int[] candActs64,
        float[] candProbs64,
        float[] candLogits64,
        out float vWin)
    {
        bestAct = -1;
        numCands = 0;
        vWin = -1f;
        if (!IsLoaded || snap == null) return false;

        BuildCombatSnapAndExtra(snap, out var cs, out var ext);
        int slot = actorSlot & 1;
        int stride = slot * 512;

        lock (_lock)
        {
            if (_gpuStream != null && _gpuReqBuf != null)
            {
                int* rawJids = stackalloc int[MaxCoopCands];
                float* rawLgs = stackalloc float[MaxCoopCands];
                int rawNc = 0;
                float vw = 0.5f;
                bool gpuOk = false;
                fixed (byte* reqPtr = _gpuReqBuf)
                fixed (E2Ev3ModAdvisor.LiveCombatChoiceSync* chPtr = &ch)
                {
                    if (coop_encode_live_combat_choice_flat(&cs, &ext, slot, chPtr, reqPtr + 4) != 0 &&
                        EvalFlatOnGpuLocked(out rawNc, rawJids, rawLgs, out vw, out _, out _, out _, out _))
                    {
                        gpuOk = true;
                    }
                }
                if (gpuOk && rawNc > 0)
                {
                    int n = 0;
                    float maxLg = -1e30f;
                    for (int i = 0; i < rawNc && n < 64; i++)
                    {
                        int jid = rawJids[i];
                        if (jid < stride || jid >= stride + 512) continue;
                        candActs64[n] = jid - stride;
                        candLogits64[n] = rawLgs[i];
                        if (rawLgs[i] > maxLg) maxLg = rawLgs[i];
                        n++;
                    }
                    if (n > 0)
                    {
                        double sumE = 0.0;
                        int bAct = candActs64[0];
                        float bLg = -1e30f;
                        for (int i = 0; i < n; i++)
                        {
                            double e = Math.Exp(candLogits64[i] - maxLg);
                            candProbs64[i] = (float)e;
                            sumE += e;
                            if (candLogits64[i] > bLg) { bLg = candLogits64[i]; bAct = candActs64[i]; }
                        }
                        float inv = sumE > 0.0 ? (float)(1.0 / sumE) : 1f / n;
                        for (int i = 0; i < n; i++) candProbs64[i] *= inv;
                        bestAct = bAct;
                        numCands = n;
                        vWin = vw;
                        return true;
                    }
                }
            }
            if (_netHandle == IntPtr.Zero) return false;
            fixed (E2Ev3ModAdvisor.LiveCombatChoiceSync* chPtr = &ch)
            {
                int ok = coop_net_eval_live_combat_choice(
                    _netHandle, &cs, &ext, slot, chPtr,
                    out bestAct, out numCands, candActs64, candProbs64, candLogits64, out vWin, useMt: 1);
                return ok != 0 && numCands > 0;
            }
        }
    }

    public static CoopActionCmdMsg? EvalLiveCombat(CoopHostSnapshot snap)
    {
        if (!IsLoaded || snap == null) return null;

        var liveCands = snap.LegalCandidates;
        if (liveCands == null || liveCands.Length == 0)
        {
            return new CoopActionCmdMsg
            {
                Type = "action_cmd",
                StateSeq = snap.StateSeq,
                TargetSlot = -1,
                Phase = snap.Phase,
                ActionKind = "wait",
                WinProb = 0.5f,
                DisplayLabel = "Waiting for legal actions...",
            };
        }

        if (snap.Phase != "combat")
        {
            var c0 = liveCands[0];
            return new CoopActionCmdMsg
            {
                Type = "action_cmd",
                StateSeq = snap.StateSeq,
                TargetSlot = c0.Slot,
                Phase = snap.Phase,
                JointActionId = c0.JointActionId,
                LocalActionId = c0.LocalActionId,
                ActionKind = c0.ActionKind,
                HandIndex = c0.HandIndex,
                TargetIndex = c0.TargetIndex,
                OptionIndex = c0.OptionIndex,
                WinProb = 0.5f,
                ActionProb = 1.0f,
                DisplayLabel = c0.Label,
            };
        }

        BuildCombatSnapAndExtra(snap, out var cs, out var ext);

        int* cJointIds = stackalloc int[MaxCoopCands];
        float* cLogits = stackalloc float[MaxCoopCands];

        int ok = 0;
        int nEncCands = 0;
        float vWin = 0.5f, vMile = 0f, vCombat = 0f, auxHp0 = 0.5f, auxHp1 = 0.5f;
        lock (_lock)
        {
            if (_gpuStream != null && _gpuReqBuf != null)
            {
                fixed (byte* reqPtr = _gpuReqBuf)
                {
                    if (coop_encode_live_combat_ext_flat(&cs, &ext, reqPtr + 4) != 0 &&
                        EvalFlatOnGpuLocked(out nEncCands, cJointIds, cLogits, out vWin, out vMile, out vCombat, out auxHp0, out auxHp1))
                    {
                        ok = 1;
                    }
                }
            }
            if (ok == 0 && _netHandle != IntPtr.Zero)
            {
                ok = coop_net_eval_live_combat_ext(
                    _netHandle, &cs, &ext,
                    out nEncCands, cJointIds, cLogits,
                    out vWin, out vMile, out vCombat, out auxHp0, out auxHp1,
                    useMt: 1);
            }
        }

        if (ok == 0)
        {
            return new CoopActionCmdMsg
            {
                Type = "action_cmd",
                StateSeq = snap.StateSeq,
                TargetSlot = -1,
                Phase = snap.Phase,
                ActionKind = "error",
                WinProb = 0.5f,
                DisplayLabel = "Native 2P eval failed",
                StatusText = "coop_net_eval_live_combat returned 0",
            };
        }

        // Strict live-legal candidate masking via exact joint_action_id matching (identical to coop_live_server.py!)
        var logitByJoint = new Dictionary<int, float>(nEncCands);
        for (int i = 0; i < nEncCands && i < MaxCoopCands; i++)
        {
            int jid = cJointIds[i];
            float lg = cLogits[i];
            if (!logitByJoint.TryGetValue(jid, out float prev) || lg > prev)
                logitByJoint[jid] = lg;
        }

        var matched = new List<(CoopLegalCandidateSnap Cand, float Logit)>(liveCands.Length);
        int unmatchedNonDup = 0;
        var seenCardGroup = new HashSet<(int slot, int cardId, bool upg, int cost, int star, int tgt)>();
        var seenPotionGroup = new HashSet<(int slot, int potId, string kind, int tgt)>();
        foreach (var lc in liveCands)
        {
            bool lcUpg = false;
            int lcPotId = 0;
            if (snap.Players != null && lc.Slot >= 0 && lc.Slot < snap.Players.Length)
            {
                var psCur = snap.Players[lc.Slot];
                if (lc.HandIndex >= 0 && psCur.HandUpgraded != null && lc.HandIndex < psCur.HandUpgraded.Length)
                    lcUpg = psCur.HandUpgraded[lc.HandIndex];
                if ((lc.ActionKind == "use_potion" || lc.ActionKind == "use_potion_ally") &&
                    lc.OptionIndex >= 0 && psCur.PotionIds != null && lc.OptionIndex < psCur.PotionIds.Length)
                    lcPotId = psCur.PotionIds[lc.OptionIndex];
            }
            var groupKey = (lc.Slot, lc.CardId, lcUpg, lc.EnergyCost, lc.StarCost, lc.TargetIndex);
            var potKey = (lc.Slot, lcPotId, lc.ActionKind, lc.TargetIndex);
            if (logitByJoint.TryGetValue(lc.JointActionId, out float lg))
            {
                matched.Add((lc, lg));
                if (lc.CardId > 0) seenCardGroup.Add(groupKey);
                if (lcPotId > 0) seenPotionGroup.Add(potKey);
            }
            else if ((lc.ActionKind == "play_card" || lc.ActionKind == "play_card_ally") &&
                     lc.HandIndex > 0 && snap.Players != null && lc.Slot >= 0 && lc.Slot < snap.Players.Length)
            {
                // Duplicate hand card fallback: if C++ encoder deduplicated hand[i] into an earlier identical copy hand[j]
                // (e.g. when hand[0] is unplayable or already deduped), borrow the earlier copy's logit so live-legal hand[i] is never dropped!
                var ps = snap.Players[lc.Slot];
                bool foundDup = false;
                if (ps.HandCardIds != null && lc.HandIndex < ps.HandCardIds.Length)
                {
                    int hi = lc.HandIndex;
                    int ovHi = (ps.HandCosts != null && hi < ps.HandCosts.Length) ? ps.HandCosts[hi] : -1;
                    sbyte dupHi = (ps.HandCostDeltaUntilPlayed != null && hi < ps.HandCostDeltaUntilPlayed.Length) ? ps.HandCostDeltaUntilPlayed[hi] : (sbyte)0;
                    sbyte dcHi = (ps.HandCostDeltaCombat != null && hi < ps.HandCostDeltaCombat.Length) ? ps.HandCostDeltaCombat[hi] : (sbyte)0;
                    int freeHi = (ps.HandExtraFlags != null && hi < ps.HandExtraFlags.Length) ? (ps.HandExtraFlags[hi] & 0x30) : 0;
                    for (int j = 0; j < hi; j++)
                    {
                        if (ps.HandCardIds[j] != lc.CardId) continue;
                        bool upgJ = ps.HandUpgraded != null && j < ps.HandUpgraded.Length && ps.HandUpgraded[j];
                        int ovJ = (ps.HandCosts != null && j < ps.HandCosts.Length) ? ps.HandCosts[j] : -1;
                        sbyte dupJ = (ps.HandCostDeltaUntilPlayed != null && j < ps.HandCostDeltaUntilPlayed.Length) ? ps.HandCostDeltaUntilPlayed[j] : (sbyte)0;
                        sbyte dcJ = (ps.HandCostDeltaCombat != null && j < ps.HandCostDeltaCombat.Length) ? ps.HandCostDeltaCombat[j] : (sbyte)0;
                        int freeJ = (ps.HandExtraFlags != null && j < ps.HandExtraFlags.Length) ? (ps.HandExtraFlags[j] & 0x30) : 0;
                        int starJ = (ps.HandStarCosts != null && j < ps.HandStarCosts.Length) ? ps.HandStarCosts[j] : lc.StarCost;
                        if (upgJ != lcUpg || ovJ != ovHi || dupJ != dupHi || dcJ != dcHi || freeJ != freeHi || starJ != lc.StarCost) continue;
                        int altTarget = (lc.TargetIndex >= 0 && lc.TargetIndex < 6) ? lc.TargetIndex : 0;
                        int altLocal = 1 + j * 6 + altTarget;
                        int altJoint = lc.Slot * 512 + altLocal;
                        if (logitByJoint.TryGetValue(altJoint, out float dupLg))
                        {
                            if (!seenCardGroup.Contains(groupKey))
                            {
                                matched.Add((lc, dupLg));
                                seenCardGroup.Add(groupKey);
                            }
                            foundDup = true;
                            break;
                        }
                    }
                }
                if (!foundDup && (lc.CardId == 0 || !seenCardGroup.Contains(groupKey)))
                {
                    unmatchedNonDup++;
                }
            }
            else if ((lc.ActionKind == "use_potion" || lc.ActionKind == "use_potion_ally") &&
                     lcPotId > 0 && lc.OptionIndex > 0 && snap.Players != null && lc.Slot >= 0 && lc.Slot < snap.Players.Length)
            {
                // P1 FIX: Duplicate potion fallback (C++ deduplicates identical potions in later slots!)
                var ps = snap.Players[lc.Slot];
                bool foundDup = false;
                if (ps.PotionIds != null && lc.OptionIndex < ps.PotionIds.Length)
                {
                    for (int j = 0; j < lc.OptionIndex; j++)
                    {
                        if (ps.PotionIds[j] != lcPotId) continue;
                        int altLocal;
                        if (lc.ActionKind == "use_potion_ally")
                        {
                            altLocal = 480 + j;
                        }
                        else
                        {
                            int t = (lc.TargetIndex >= 0 && lc.TargetIndex < 6) ? lc.TargetIndex : 0;
                            altLocal = j < 3 ? (61 + j * 6 + t) : j < 5 ? (100 + (j - 3) * 6 + t) : (420 + (j - 5) * 6 + t);
                        }
                        int altJoint = lc.Slot * 512 + altLocal;
                        if (logitByJoint.TryGetValue(altJoint, out float dupLg))
                        {
                            if (!seenPotionGroup.Contains(potKey))
                            {
                                matched.Add((lc, dupLg));
                                seenPotionGroup.Add(potKey);
                            }
                            foundDup = true;
                            break;
                        }
                    }
                }
                if (!foundDup && !seenPotionGroup.Contains(potKey))
                {
                    unmatchedNonDup++;
                }
            }
            else if ((lc.CardId == 0 || !seenCardGroup.Contains(groupKey)) &&
                     (lcPotId == 0 || !seenPotionGroup.Contains(potKey)))
            {
                unmatchedNonDup++;
            }
        }
        System.Threading.Interlocked.Increment(ref DiagCombatEvals);
        if (unmatchedNonDup > 0)
        {
            System.Threading.Interlocked.Increment(ref DiagCombatUnmatchedEvals);
            System.Threading.Interlocked.Add(ref DiagCombatTotalUnmatched, unmatchedNonDup);
            if (DiagMismatchCallback != null)
            {
                var missing = new List<string>();
                foreach (var lc in liveCands)
                {
                    if (!logitByJoint.ContainsKey(lc.JointActionId))
                        missing.Add($"P{lc.Slot}:{lc.ActionKind}(j={lc.JointActionId},l={lc.LocalActionId},cid={lc.CardId},h={lc.HandIndex},t={lc.TargetIndex},e={lc.EnergyCost},lbl={lc.Label})");
                }
                DiagMismatchCallback($"act={snap.Act} f={snap.Floor} t={snap.Turn} matched={matched.Count}/{liveCands.Length} enc={nEncCands} unmatched={unmatchedNonDup} | {string.Join(", ", missing.Take(5))}");
            }
            long nowMs = System.Environment.TickCount64;
            if (nowMs - _lastMismatchLogMs >= 4000)
            {
                _lastMismatchLogMs = nowMs;
                GD.Print($"[Sts2CombatAI.Coop] Combat cand diff: matched={matched.Count}/{liveCands.Length} enc={nEncCands} unmatchedNonDup={unmatchedNonDup}");
            }
        }

        if (matched.Count == 0)
        {
            System.Threading.Interlocked.Increment(ref DiagCombatFallbackZeroMatch);
            var fb = liveCands[0];
            return new CoopActionCmdMsg
            {
                Type = "action_cmd",
                StateSeq = snap.StateSeq,
                TargetSlot = fb.Slot,
                Phase = snap.Phase,
                JointActionId = fb.JointActionId,
                LocalActionId = fb.LocalActionId,
                ActionKind = fb.ActionKind,
                HandIndex = fb.HandIndex,
                CardId = fb.CardId,
                TargetIndex = fb.TargetIndex,
                OptionIndex = fb.OptionIndex,
                WinProb = Math.Clamp(vWin, 0f, 1f),
                ActionProb = 1.0f,
                DisplayLabel = fb.Label,
                TopOptions = new[]
                {
                    new CoopOptionSnap
                    {
                        TargetSlot = fb.Slot,
                        JointActionId = fb.JointActionId,
                        LocalActionId = fb.LocalActionId,
                        ActionKind = fb.ActionKind,
                        HandIndex = fb.HandIndex,
                        CardId = fb.CardId,
                        TargetIndex = fb.TargetIndex,
                        OptionIndex = fb.OptionIndex,
                        ActionProb = 1.0f,
                        DisplayLabel = fb.Label,
                    }
                },
            };
        }

        // Numerically stable softmax over matched live-legal candidates
        float maxLg = matched[0].Logit;
        for (int i = 1; i < matched.Count; i++)
            if (matched[i].Logit > maxLg) maxLg = matched[i].Logit;

        double sumExp = 0.0;
        var probs = new float[matched.Count];
        for (int i = 0; i < matched.Count; i++)
        {
            double e = Math.Exp(matched[i].Logit - maxLg);
            probs[i] = (float)e;
            sumExp += e;
        }
        float invSum = sumExp > 0.0 ? (float)(1.0 / sumExp) : 1.0f / matched.Count;
        for (int i = 0; i < matched.Count; i++) probs[i] *= invSum;

        var order = new int[matched.Count];
        for (int i = 0; i < matched.Count; i++) order[i] = i;
        Array.Sort(order, (a, b) => matched[b].Logit.CompareTo(matched[a].Logit));

        static CoopOptionSnap ToOptSnap(CoopLegalCandidateSnap c, float p) => new()
        {
            TargetSlot = c.Slot,
            JointActionId = c.JointActionId,
            LocalActionId = c.LocalActionId,
            ActionKind = c.ActionKind,
            HandIndex = c.HandIndex,
            CardId = c.CardId,
            TargetIndex = c.TargetIndex,
            OptionIndex = c.OptionIndex,
            ActionProb = p,
            DisplayLabel = c.Label,
        };

        int topN = Math.Min(4, order.Length);
        var topOpts = new CoopOptionSnap[topN];
        for (int k = 0; k < topN; k++)
        {
            int idx = order[k];
            topOpts[k] = ToOptSnap(matched[idx].Cand, probs[idx]);
        }

        // P1 FIX: Per-slot ranked lists via numerically stable logit softmax over that slot's candidates
        // (never underflows to 0% even when teammate holds 99.9999% of global joint probability!)
        CoopOptionSnap[] BuildSlotOptions(int slot)
        {
            var slotAll = new List<int>(8);
            for (int k = 0; k < order.Length; k++)
            {
                int idx = order[k];
                if (matched[idx].Cand.Slot == slot)
                    slotAll.Add(idx);
            }
            if (slotAll.Count == 0) return Array.Empty<CoopOptionSnap>();
            float maxSlotLg = matched[slotAll[0]].Logit;
            double sumSlotExp = 0.0;
            for (int i = 0; i < slotAll.Count; i++)
                sumSlotExp += Math.Exp(matched[slotAll[i]].Logit - maxSlotLg);
            int take = Math.Min(3, slotAll.Count);
            var res = new CoopOptionSnap[take];
            for (int i = 0; i < take; i++)
            {
                int idx = slotAll[i];
                float sp = sumSlotExp > 0.0 ? (float)(Math.Exp(matched[idx].Logit - maxSlotLg) / sumSlotExp) : 1.0f / slotAll.Count;
                res[i] = ToOptSnap(matched[idx].Cand, Math.Clamp(sp, 0f, 1f));
            }
            return res;
        }

        var slot0Opts = BuildSlotOptions(0);
        var slot1Opts = BuildSlotOptions(1);

        var best = matched[order[0]].Cand;
        float bestProb = probs[order[0]];
        return new CoopActionCmdMsg
        {
            Type = "action_cmd",
            StateSeq = snap.StateSeq,
            TargetSlot = best.Slot,
            Phase = snap.Phase,
            JointActionId = best.JointActionId,
            LocalActionId = best.LocalActionId,
            ActionKind = best.ActionKind,
            HandIndex = best.HandIndex,
            CardId = best.CardId,
            TargetIndex = best.TargetIndex,
            OptionIndex = best.OptionIndex,
            WinProb = Math.Clamp(vWin, 0f, 1f),
            ActionProb = bestProb,
            DisplayLabel = best.Label,
            TopOptions = topOpts,
            Slot0Options = slot0Opts,
            Slot1Options = slot1Opts,
        };
    }

    /// <summary>
    /// Evaluates 2P Card Rewards (3/4/5/8-pick-1 + Driftwood Reroll + Skip) directly using STSN-2P INT8!
    /// Knows ALL 43 MultiplayerOnly cards, both players' full decks/relics/HP/characters, and 2P boss/biome scaling.
    /// </summary>
    public static bool EvalLiveCardReward(
        RunState rs,
        int actorSlot,
        IReadOnlyList<CardRewardOfferInput> offers,
        bool canSkip,
        bool canReroll,
        int remainingPicks,
        out float vWin,
        out List<CardRewardScoredItem> results)
    {
        vWin = -1f;
        results = new List<CardRewardScoredItem>();
        if (!IsLoaded || rs == null || rs.Players.Count != 2 || offers == null || offers.Count == 0)
            return false;

        int slot = (actorSlot == 1) ? 1 : 0;
        var macroPlayers = CoopStateExtractor.ExtractMacroPlayers(rs);
        var mapSnap = CoopStateExtractor.ExtractMapSnap(rs, isMapPhase: false);
        int elitesKilled = CoopStateExtractor.ExtractElitesKilled(rs);

        LiveCoopCardRewardSnap baseSnap = default;
        baseSnap.ascension = (byte)Math.Clamp(rs.AscensionLevel, 0, 20);
        baseSnap.act = (byte)Math.Clamp(rs.CurrentActIndex + 1, 1, 3);
        baseSnap.floor = (byte)Math.Clamp(rs.TotalFloor - (rs.CurrentActIndex + 1), 0, 60);
        baseSnap.biome = (byte)Math.Clamp(E2Ev3ModAdvisor.BiomeOf(rs), 0, 3);
        baseSnap.actor_slot = (byte)slot;
        baseSnap.can_reroll = (byte)(canReroll ? 1 : 0);
        baseSnap.is_select = (byte)(canSkip ? 0 : 1);
        baseSnap.picks_left = (byte)Math.Clamp(remainingPicks, 1, 4);
        baseSnap.act_boss_idx[0] = (byte)Math.Clamp(E2Ev3ModAdvisor.BossIdxOf(rs.Act?.BossEncounter), 0, 255);
        baseSnap.act_boss_idx[1] = (byte)Math.Clamp(E2Ev3ModAdvisor.BossIdxOf(rs.Act?.SecondBossEncounter), 0, 255);
        baseSnap.elites_killed = (byte)Math.Clamp(elitesKilled, 0, 255);
        baseSnap.removals_used[0] = (byte)Math.Clamp(macroPlayers[0].RemovalsUsed, 0, 255);
        baseSnap.removals_used[1] = (byte)Math.Clamp(macroPlayers[1].RemovalsUsed, 0, 255);
        baseSnap.winged_boots_charges[0] = (byte)Math.Clamp(macroPlayers[0].WingedBootsCharges, 0, 10);
        baseSnap.winged_boots_charges[1] = (byte)Math.Clamp(macroPlayers[1].WingedBootsCharges, 0, 10);
        FillMapSnap(ref baseSnap.map, mapSnap);

        FillPlayer(ref baseSnap.player0, macroPlayers[0]);
        FillPlayer(ref baseSnap.player1, macroPlayers[1]);
        if (macroPlayers[0].DeckEnchIds != null)
        {
            int n0 = Math.Min(80, macroPlayers[0].DeckEnchIds.Length);
            for (int i = 0; i < n0; i++)
            {
                baseSnap.deck_ench_id_0[i] = macroPlayers[0].DeckEnchIds[i];
                if (macroPlayers[0].DeckEnchAmts != null && i < macroPlayers[0].DeckEnchAmts.Length)
                    baseSnap.deck_ench_amt_0[i] = macroPlayers[0].DeckEnchAmts[i];
            }
        }
        if (macroPlayers[1].DeckEnchIds != null)
        {
            int n1 = Math.Min(80, macroPlayers[1].DeckEnchIds.Length);
            for (int i = 0; i < n1; i++)
            {
                baseSnap.deck_ench_id_1[i] = macroPlayers[1].DeckEnchIds[i];
                if (macroPlayers[1].DeckEnchAmts != null && i < macroPlayers[1].DeckEnchAmts.Length)
                    baseSnap.deck_ench_amt_1[i] = macroPlayers[1].DeckEnchAmts[i];
            }
        }

        int* cJointIds = stackalloc int[MaxCoopCands];
        float* cLogits = stackalloc float[MaxCoopCands];

        var raw = new List<(int offerIdx, bool isSkip, bool isReroll, int localAct, float score)>(offers.Count + 2);
        if (offers.Count <= 8)
        {
            LiveCoopCardRewardSnap snap = baseSnap;
            snap.num_offers = (byte)offers.Count;
            for (int j = 0; j < offers.Count; j++)
            {
                var o = offers[j];
                snap.offer_ids[j] = (short)o.CardId;
                snap.offer_upg[j] = (byte)(o.Upgraded ? 1 : 0);
                snap.offer_ench_id[j] = o.EnchId;
                snap.offer_ench_amt[j] = o.EnchAmt;
                snap.offer_rarity[j] = o.Rarity > 0 ? o.Rarity : (byte)2;
            }

            int ok = 0;
            int nc = 0;
            float vw = 0.5f;
            lock (_lock)
            {
                if (_gpuStream != null && _gpuReqBuf != null)
                {
                    fixed (byte* reqPtr = _gpuReqBuf)
                    {
                        if (coop_encode_live_card_reward_flat(&snap, reqPtr + 4) != 0 &&
                            EvalFlatOnGpuLocked(out nc, cJointIds, cLogits, out vw, out _, out _, out _, out _))
                            ok = 1;
                    }
                }
                if (ok == 0 && _netHandle != IntPtr.Zero)
                    ok = coop_net_eval_live_card_reward(_netHandle, &snap, out nc, cJointIds, cLogits, out vw, out _, out _, useMt: 1);
            }
            if (ok == 0 || nc <= 0) return false;
            vWin = Math.Clamp(vw, 0f, 1f);

            int stride = slot * 512;
            for (int k = 0; k < nc && k < MaxCoopCands; k++)
            {
                int jid = cJointIds[k];
                if (jid < stride || jid >= stride + 512) continue;
                int lact = jid - stride;
                if (lact >= 119 && lact < 119 + Math.Min(4, offers.Count))
                    raw.Add((lact - 119, false, false, lact, cLogits[k]));
                else if (lact >= 470 && lact < 470 + offers.Count && (lact - 470) >= 4)
                    raw.Add((lact - 470, false, false, lact, cLogits[k]));
                else if (lact == 411 && canReroll)
                    raw.Add((-1, false, true, lact, cLogits[k]));
                else if (lact == 123 && canSkip)
                    raw.Add((-1, true, false, lact, cLogits[k]));
            }
        }
        else
        {
            // >8 offers: evaluate in 4-card slices calibrated against Skip (localAct==123)
            for (int off = 0; off < offers.Count; off += 4)
            {
                LiveCoopCardRewardSnap snap = baseSnap;
                int cnt = Math.Min(4, offers.Count - off);
                snap.num_offers = (byte)cnt;
                snap.is_select = 0; // force Skip anchor in each slice
                for (int j = 0; j < cnt; j++)
                {
                    var o = offers[off + j];
                    snap.offer_ids[j] = (short)o.CardId;
                    snap.offer_upg[j] = (byte)(o.Upgraded ? 1 : 0);
                    snap.offer_ench_id[j] = o.EnchId;
                    snap.offer_ench_amt[j] = o.EnchAmt;
                    snap.offer_rarity[j] = o.Rarity > 0 ? o.Rarity : (byte)2;
                }
                int ok = 0;
                int nc = 0;
                float vw = 0.5f;
                lock (_lock)
                {
                    if (_gpuStream != null && _gpuReqBuf != null)
                    {
                        fixed (byte* reqPtr = _gpuReqBuf)
                        {
                            if (coop_encode_live_card_reward_flat(&snap, reqPtr + 4) != 0 &&
                                EvalFlatOnGpuLocked(out nc, cJointIds, cLogits, out vw, out _, out _, out _, out _))
                                ok = 1;
                        }
                    }
                    if (ok == 0 && _netHandle != IntPtr.Zero)
                        ok = coop_net_eval_live_card_reward(_netHandle, &snap, out nc, cJointIds, cLogits, out vw, out _, out _, useMt: 1);
                }
                if (ok == 0 || nc <= 0) return false;
                vWin = Math.Clamp(vw, 0f, 1f);
                int stride = slot * 512;
                float skipL = 0f;
                for (int k = 0; k < nc && k < MaxCoopCands; k++)
                    if (cJointIds[k] == stride + 123) { skipL = cLogits[k]; break; }
                for (int k = 0; k < nc && k < MaxCoopCands; k++)
                {
                    int lact = cJointIds[k] - stride;
                    if (lact >= 119 && lact < 119 + cnt)
                        raw.Add((off + (lact - 119), false, false, lact, cLogits[k] - skipL));
                }
            }
            if (canSkip) raw.Add((-1, true, false, 123, 0f));
        }

        if (raw.Count == 0) return false;
        float maxS = raw[0].score;
        for (int i = 1; i < raw.Count; i++) if (raw[i].score > maxS) maxS = raw[i].score;
        double sumE = 0.0;
        var exps = new double[raw.Count];
        for (int i = 0; i < raw.Count; i++) { exps[i] = Math.Exp(raw[i].score - maxS); sumE += exps[i]; }
        float inv = sumE > 0.0 ? (float)(1.0 / sumE) : 1f / raw.Count;
        for (int i = 0; i < raw.Count; i++)
        {
            var r0 = raw[i];
            results.Add(new CardRewardScoredItem(r0.offerIdx, r0.isSkip, r0.isReroll, r0.localAct, r0.score, (float)exps[i] * inv));
        }
        return true;
    }

    /// <summary>
    /// Evaluates Shared 2P Team Map Routing directly using STSN-2P INT8!
    /// Symmetric across both players so Host and Guest ALWAYS receive the 100% IDENTICAL
    /// recommended map node, probabilities, and team WinProb!
    /// </summary>
    public static bool EvalLiveMap(
        RunState rs,
        int actorSlot,
        out float vWin,
        out List<MapScoredItem> results)
    {
        vWin = -1f;
        results = new List<MapScoredItem>();
        if (_netHandle == IntPtr.Zero || rs == null || rs.Players.Count != 2)
            return false;

        int slot = (actorSlot == 1) ? 1 : 0;
        var mapSnap = CoopStateExtractor.ExtractMapSnap(rs, isMapPhase: true);
        if (!mapSnap.Valid) return false;

        var macroPlayers = CoopStateExtractor.ExtractMacroPlayers(rs);
        int elitesKilled = CoopStateExtractor.ExtractElitesKilled(rs);

        LiveCoopMapEvalSnap snap = default;
        snap.ascension = (byte)Math.Clamp(rs.AscensionLevel, 0, 20);
        snap.act = (byte)Math.Clamp(rs.CurrentActIndex + 1, 1, 3);
        snap.floor = (byte)Math.Clamp(rs.TotalFloor - (rs.CurrentActIndex + 1), 0, 60);
        snap.biome = (byte)Math.Clamp(E2Ev3ModAdvisor.BiomeOf(rs), 0, 3);
        snap.act_boss_idx[0] = (byte)Math.Clamp(E2Ev3ModAdvisor.BossIdxOf(rs.Act?.BossEncounter), 0, 255);
        snap.act_boss_idx[1] = (byte)Math.Clamp(E2Ev3ModAdvisor.BossIdxOf(rs.Act?.SecondBossEncounter), 0, 255);
        snap.elites_killed = (byte)Math.Clamp(elitesKilled, 0, 255);
        snap.removals_used[0] = (byte)Math.Clamp(macroPlayers[0].RemovalsUsed, 0, 255);
        snap.removals_used[1] = (byte)Math.Clamp(macroPlayers[1].RemovalsUsed, 0, 255);
        snap.winged_boots_charges[0] = (byte)Math.Clamp(macroPlayers[0].WingedBootsCharges, 0, 10);
        snap.winged_boots_charges[1] = (byte)Math.Clamp(macroPlayers[1].WingedBootsCharges, 0, 10);
        FillMapSnap(ref snap.map, mapSnap);

        FillPlayer(ref snap.player0, macroPlayers[0]);
        FillPlayer(ref snap.player1, macroPlayers[1]);
        if (macroPlayers[0].DeckEnchIds != null)
        {
            int n0 = Math.Min(80, macroPlayers[0].DeckEnchIds.Length);
            for (int i = 0; i < n0; i++)
            {
                snap.deck_ench_id_0[i] = macroPlayers[0].DeckEnchIds[i];
                if (macroPlayers[0].DeckEnchAmts != null && i < macroPlayers[0].DeckEnchAmts.Length)
                    snap.deck_ench_amt_0[i] = macroPlayers[0].DeckEnchAmts[i];
            }
        }
        if (macroPlayers[1].DeckEnchIds != null)
        {
            int n1 = Math.Min(80, macroPlayers[1].DeckEnchIds.Length);
            for (int i = 0; i < n1; i++)
            {
                snap.deck_ench_id_1[i] = macroPlayers[1].DeckEnchIds[i];
                if (macroPlayers[1].DeckEnchAmts != null && i < macroPlayers[1].DeckEnchAmts.Length)
                    snap.deck_ench_amt_1[i] = macroPlayers[1].DeckEnchAmts[i];
            }
        }

        int* cJointIds = stackalloc int[MaxCoopCands];
        float* cLogits = stackalloc float[MaxCoopCands];
        int ok;
        int nc;
        float vw;
        lock (_lock)
        {
            if (_netHandle == IntPtr.Zero) return false;
            ok = coop_net_eval_live_map(_netHandle, &snap, out nc, cJointIds, cLogits, out vw, out _, out _, useMt: 1);
        }
        if (ok == 0 || nc <= 0) return false;
        vWin = Math.Clamp(vw, 0f, 1f);

        // Shared map columns [112..118] + this player's OOC potion drink [400..409] & discard [450..459]
        int stride = slot * 512;
        var raw = new List<(int col, int pSlot, bool isDisc, int lact, float lg)>(16);
        for (int k = 0; k < nc && k < MaxCoopCands; k++)
        {
            int jid = cJointIds[k];
            if (jid >= 112 && jid <= 118)
                raw.Add((jid - 112, -1, false, jid, cLogits[k]));
            else if (jid >= stride + 400 && jid <= stride + 409)
                raw.Add((-1, jid - stride - 400, false, jid - stride, cLogits[k]));
            else if (jid >= stride + 450 && jid <= stride + 459)
                raw.Add((-1, jid - stride - 450, true, jid - stride, cLogits[k]));
        }
        if (raw.Count == 0) return false;

        float maxS = raw[0].lg;
        for (int i = 1; i < raw.Count; i++) if (raw[i].lg > maxS) maxS = raw[i].lg;
        double sumE = 0.0;
        var exps = new double[raw.Count];
        for (int i = 0; i < raw.Count; i++) { exps[i] = Math.Exp(raw[i].lg - maxS); sumE += exps[i]; }
        float inv = sumE > 0.0 ? (float)(1.0 / sumE) : 1f / raw.Count;
        for (int i = 0; i < raw.Count; i++)
            results.Add(new MapScoredItem(raw[i].col, raw[i].pSlot, raw[i].isDisc, raw[i].lact, raw[i].lg, (float)exps[i] * inv));
        return true;
    }

    /// <summary>
    /// Evaluates ANY 2P macro phase (Map, Ancient/Neow, CardReward, Shop, FakeShop, RestSite+Mend,
    /// Shared &amp; Independent Events, Treasure 2-Relic Drafting, PotionReward, DeckSelect, RelicReward)
    /// natively on STSN-2P INT8 using BOTH players' synced RunState handles!
    /// </summary>
    public static bool EvalLiveRunPair(
        IntPtr p0RunState,
        IntPtr p1RunState,
        int coopPhase,
        int actorSlot,
        bool isSharedEvent,
        int restDoneMask,
        int treasureDoneMask,
        int treasureRelicId0,
        int treasureRelicId1,
        out int bestAct,
        out int numCands,
        int[] candActs64,
        float[] candProbs64,
        float[] candLogits64,
        out float vWin)
    {
        bestAct = -1;
        numCands = 0;
        vWin = -1f;
        if (!IsLoaded || p0RunState == IntPtr.Zero || p1RunState == IntPtr.Zero)
            return false;
        lock (_lock)
        {
            if (_gpuStream != null && _gpuReqBuf != null)
            {
                int* rawJids = stackalloc int[MaxCoopCands];
                float* rawLgs = stackalloc float[MaxCoopCands];
                int rawNc = 0;
                float vw = 0.5f;
                bool gpuOk = false;
                fixed (byte* reqPtr = _gpuReqBuf)
                {
                    if (coop_encode_live_run_pair_flat(
                            p0RunState, p1RunState,
                            coopPhase, actorSlot, isSharedEvent ? 1 : 0,
                            restDoneMask, treasureDoneMask, treasureRelicId0, treasureRelicId1,
                            reqPtr + 4) != 0 &&
                        EvalFlatOnGpuLocked(out rawNc, rawJids, rawLgs, out vw, out _, out _, out _, out _))
                    {
                        gpuOk = true;
                    }
                }
                if (gpuOk && rawNc > 0)
                {
                    int slot = actorSlot & 1;
                    int stride = slot * 512;
                    bool singleTreasCompat = (coopPhase == 7 && treasureRelicId1 <= 0);
                    int n = 0;
                    float maxLg = -1e30f;
                    for (int i = 0; i < rawNc && n < 64; i++)
                    {
                        int jid = rawJids[i];
                        int lact = -1;
                        if (coopPhase == 1)
                        {
                            if (jid >= 112 && jid <= 118) lact = jid;
                            else if (jid >= stride + 400 && jid <= stride + 409) lact = jid - stride;
                            else if (jid >= stride + 450 && jid <= stride + 459) lact = jid - stride;
                        }
                        else if (coopPhase == 6 && isSharedEvent)
                        {
                            if (jid >= 119 && jid <= 124) lact = jid;
                        }
                        else
                        {
                            if (jid >= stride && jid < stride + 512)
                            {
                                lact = jid - stride;
                                if (singleTreasCompat)
                                {
                                    if (lact == 490) lact = 119;
                                    else if (lact == 492) lact = 120;
                                    else continue;
                                }
                            }
                        }
                        if (lact < 0) continue;
                        candActs64[n] = lact;
                        candLogits64[n] = rawLgs[i];
                        if (rawLgs[i] > maxLg) maxLg = rawLgs[i];
                        n++;
                    }
                    if (n > 0)
                    {
                        double sumE = 0.0;
                        int bAct = candActs64[0];
                        float bLg = -1e30f;
                        for (int i = 0; i < n; i++)
                        {
                            double e = Math.Exp(candLogits64[i] - maxLg);
                            candProbs64[i] = (float)e;
                            sumE += e;
                            if (candLogits64[i] > bLg) { bLg = candLogits64[i]; bAct = candActs64[i]; }
                        }
                        float inv = sumE > 0.0 ? (float)(1.0 / sumE) : 1f / n;
                        for (int i = 0; i < n; i++) candProbs64[i] *= inv;
                        bestAct = bAct;
                        numCands = n;
                        vWin = vw;
                        return true;
                    }
                }
            }
            if (_netHandle == IntPtr.Zero) return false;
            int ok = coop_net_eval_live_run_pair(
                _netHandle, p0RunState, p1RunState,
                coopPhase, actorSlot, isSharedEvent ? 1 : 0,
                restDoneMask, treasureDoneMask, treasureRelicId0, treasureRelicId1,
                out bestAct, out numCands, candActs64, candProbs64, candLogits64, out vWin, useMt: 1);
            return ok != 0 && numCands > 0;
        }
    }
}
