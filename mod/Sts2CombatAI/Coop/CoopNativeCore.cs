using System;
using System.Collections.Generic;
using System.IO;
using System.Runtime.InteropServices;
using Godot;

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

    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern void coop_live_snap_sizes(out int playerSz, out int enemySz, out int combatSz);

    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl, CharSet = CharSet.Ansi)]
    static extern IntPtr coop_net_load([MarshalAs(UnmanagedType.LPUTF8Str)] string binPath, int useInt8);

    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern void coop_net_destroy(IntPtr handle);

    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern int coop_net_version(IntPtr handle);

    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern int coop_net_eval_live_combat(
        IntPtr handle,
        LiveCoopCombatSnap* snap,
        out int outNumCands,
        int* outCandJointIds,
        float* outCandLogits,
        out float outVWin,
        out float outVMile,
        out float outVCombat,
        out float outAuxHp0,
        out float outAuxHp1,
        int useMt);

    static readonly object _lock = new();
    static IntPtr _netHandle = IntPtr.Zero;
    static string _loadedPath = "";

    public static bool IsLoaded => _netHandle != IntPtr.Zero;
    public static string LoadedPath => _loadedPath;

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

    public static CoopActionCmdMsg? EvalLiveCombat(CoopHostSnapshot snap)
    {
        IntPtr handle = _netHandle;
        if (handle == IntPtr.Zero || snap == null) return null;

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

        LiveCoopCombatSnap cs = default;
        cs.ascension = (byte)Math.Clamp(snap.Ascension, 0, 20);
        cs.act = (byte)Math.Clamp(snap.Act, 1, 3);
        cs.floor = (byte)Math.Clamp(snap.Floor, 0, 60);
        cs.turn = (byte)Math.Clamp(snap.Turn, 1, 255);
        cs.room_type = (byte)Math.Clamp(snap.RoomType, 0, 2);
        cs.biome = (byte)Math.Clamp(snap.Biome, 0, 3);
        if (snap.ActBossIdx != null && snap.ActBossIdx.Length > 0) cs.act_boss_idx[0] = (byte)Math.Clamp(snap.ActBossIdx[0], 0, 255);
        if (snap.ActBossIdx != null && snap.ActBossIdx.Length > 1) cs.act_boss_idx[1] = (byte)Math.Clamp(snap.ActBossIdx[1], 0, 255);

        if (snap.Players != null)
        {
            if (snap.Players.Length > 0) FillPlayer(ref cs.player0, snap.Players[0]);
            if (snap.Players.Length > 1) FillPlayer(ref cs.player1, snap.Players[1]);
        }

        int ne = snap.Enemies != null ? Math.Min(6, snap.Enemies.Length) : 0;
        cs.num_enemies = (byte)ne;
        if (ne > 0) FillEnemy(ref cs.enemy0, snap.Enemies![0]);
        if (ne > 1) FillEnemy(ref cs.enemy1, snap.Enemies![1]);
        if (ne > 2) FillEnemy(ref cs.enemy2, snap.Enemies![2]);
        if (ne > 3) FillEnemy(ref cs.enemy3, snap.Enemies![3]);
        if (ne > 4) FillEnemy(ref cs.enemy4, snap.Enemies![4]);
        if (ne > 5) FillEnemy(ref cs.enemy5, snap.Enemies![5]);

        int* cJointIds = stackalloc int[MaxCoopCands];
        float* cLogits = stackalloc float[MaxCoopCands];

        int ok;
        int nEncCands;
        float vWin, vMile, vCombat, auxHp0, auxHp1;
        lock (_lock)
        {
            if (_netHandle == IntPtr.Zero) return null;
            ok = coop_net_eval_live_combat(
                _netHandle, &cs,
                out nEncCands, cJointIds, cLogits,
                out vWin, out vMile, out vCombat, out auxHp0, out auxHp1,
                useMt: 1);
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
        foreach (var lc in liveCands)
        {
            if (logitByJoint.TryGetValue(lc.JointActionId, out float lg))
                matched.Add((lc, lg));
        }

        if (matched.Count == 0)
        {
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
        Array.Sort(order, (a, b) => probs[b].CompareTo(probs[a]));

        static CoopOptionSnap ToOptSnap(CoopLegalCandidateSnap c, float p) => new()
        {
            TargetSlot = c.Slot,
            JointActionId = c.JointActionId,
            LocalActionId = c.LocalActionId,
            ActionKind = c.ActionKind,
            HandIndex = c.HandIndex,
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

        // Per-slot ranked lists (top-3 strictly for Host slot 0 and top-3 strictly for Guest slot 1)
        CoopOptionSnap[] BuildSlotOptions(int slot)
        {
            var slotIdx = new List<int>(4);
            double slotProbSum = 0.0;
            for (int k = 0; k < order.Length; k++)
            {
                int idx = order[k];
                if (matched[idx].Cand.Slot == slot)
                {
                    slotProbSum += probs[idx];
                    if (slotIdx.Count < 3) slotIdx.Add(idx);
                }
            }
            if (slotIdx.Count == 0) return Array.Empty<CoopOptionSnap>();
            float norm = slotProbSum > 1e-6 ? (float)(1.0 / slotProbSum) : 1f;
            var res = new CoopOptionSnap[slotIdx.Count];
            for (int i = 0; i < slotIdx.Count; i++)
            {
                int idx = slotIdx[i];
                res[i] = ToOptSnap(matched[idx].Cand, Math.Clamp(probs[idx] * norm, 0f, 1f));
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
}
