using System;
using System.Collections.Generic;
using System.Linq;
using System.Reflection;
using System.Text.RegularExpressions;
using System.Threading.Tasks;
using Godot;
using MegaCrit.Sts2.Core.Combat;
using MegaCrit.Sts2.Core.Entities.Cards;
using MegaCrit.Sts2.Core.Entities.Creatures;
using MegaCrit.Sts2.Core.Entities.Merchant;
using MegaCrit.Sts2.Core.Entities.Players;
using MegaCrit.Sts2.Core.Entities.RestSite;
using MegaCrit.Sts2.Core.Events;
using MegaCrit.Sts2.Core.Events.Custom.CrystalSphereEvent;
using MegaCrit.Sts2.Core.Map;
using MegaCrit.Sts2.Core.Models;
using MegaCrit.Sts2.Core.Models.Events;
using MegaCrit.Sts2.Core.Models.Potions;
using MegaCrit.Sts2.Core.Nodes.Combat;
using MegaCrit.Sts2.Core.Nodes.Events.Custom.CrystalSphere;
using MegaCrit.Sts2.Core.Nodes.Rooms;
using MegaCrit.Sts2.Core.Nodes.Screens;
using MegaCrit.Sts2.Core.Nodes.Screens.Map;
using MegaCrit.Sts2.Core.Rewards;
using MegaCrit.Sts2.Core.Rooms;
using MegaCrit.Sts2.Core.Runs;

namespace Sts2CombatAI;

/// <summary>
/// Complete Room-Level Bridge Advisor (100% parity with verified 75.33% real-game E2Ev3Eval.cs).
/// Covers Combat (+ optional PIMC-MCTS), Map, Shop (+ FoulPotion rule), FakeShop, Event/Ancient,
/// RestSite, Rewards, Treasure, CrystalSphere, and delegates all card-selection overlays to E2Ev3SelectionAdvisor.
/// </summary>
public static unsafe partial class E2Ev3ModAdvisor
{
    static IntPtr _mctsPool = IntPtr.Zero;
    static int _mctsPoolProfile = 0;
    static IntPtr _mctsStagePtr = IntPtr.Zero;
    static IntPtr _mctsWorkPtr = IntPtr.Zero;
    static readonly object _mctsLock = new();
    static readonly float[] _mctsVisits = new float[112];
    static readonly float[] _mctsQ = new float[112];
    static readonly float[] _mctsBgVisits = new float[112];
    static readonly float[] _mctsBgQ = new float[112];
    static ulong _mctsSeedCtr = 1;

    static long _mctsReadyFp = long.MinValue;
    static int _mctsReadySims;
    static int _mctsReadyBestAct;
    static int _mctsReadySimsRun;
    static float _mctsReadyRootVw;
    static bool _mctsWorkerBusy;
    static long _mctsActiveFp = long.MinValue;
    static int _mctsActiveSims;
    static bool _mctsHasPending;
    static long _mctsPendingFp;
    static int _mctsPendingSims;
    static int _mctsPendingProfile;
    static ulong _mctsPendingSeed;
    static IntPtr _mctsPendingNet;
    static volatile bool _mctsFreshFlag;

    // 1-entry cache for 0-ply combat eval so HUD + AutoPlay never re-run the 135M net on the same combat state
    static long _lastCbtEvalFp = long.MinValue;
    static IntPtr _lastCbtEvalNet = IntPtr.Zero;
    static int _lastCbtEvalNc;
    static float _lastCbtEvalVWin;

    static readonly FieldInfo? FRewardsSet = typeof(NRewardsScreen).GetField("_rewardsSet", BF);
    static readonly FieldInfo? FRewardsButtons = typeof(NRewardsScreen).GetField("_rewardButtons", BF);
    static readonly FieldInfo? FRewardsSkippedButtons = typeof(NRewardsScreen).GetField("_skippedRewardButtons", BF);
    static readonly FieldInfo? FCrystalEntity = typeof(NCrystalSphereScreen).GetField("_entity", BF);
    static readonly FieldInfo? FCrystalProceedAdv = typeof(NCrystalSphereScreen).GetField("_proceedButton", BF);
    static readonly FieldInfo? FChooseRelics = typeof(NChooseARelicSelection).GetField("_relics", BF);
    static readonly FieldInfo? FTreasureChestBtnAdv = typeof(NTreasureRoom).GetField("_chestButton", BF);
    static readonly FieldInfo? FTreasureRelicOpenAdv = typeof(NTreasureRoom).GetField("_isRelicCollectionOpen", BF);
    static readonly FieldInfo? FMapStartPointNodeAdv = typeof(NMapScreen).GetField("_startingPointNode", BF);
    static readonly PropertyInfo? POverlayStackCovered = typeof(MegaCrit.Sts2.Core.Nodes.Screens.Overlays.NOverlayStack).GetProperty("StackIsCovered", ALL_BF);

    public static bool IsTreasureChestUnopened(NTreasureRoom? trRoom) =>
        trRoom != null && GodotObject.IsInstanceValid(trRoom) &&
        FTreasureChestBtnAdv?.GetValue(trRoom) is MegaCrit.Sts2.Core.Nodes.GodotExtensions.NClickableControl cb &&
        GodotObject.IsInstanceValid(cb) && cb.IsVisibleInTree() && cb.IsEnabled;

    public static bool IsCrystalSphereFinished(Control? ov) =>
        ov is NCrystalSphereScreen cs &&
        GodotObject.IsInstanceValid(cs) &&
        FCrystalEntity?.GetValue(cs) is CrystalSphereMinigame mg &&
        (mg.IsFinished || mg.DivinationCount <= 0);

    public static bool IsOverlayStackCovered()
    {
        var st = MegaCrit.Sts2.Core.Nodes.Screens.Overlays.NOverlayStack.Instance;
        return st != null && POverlayStackCovered?.GetValue(st) is true;
    }

    public static Control? GetVisibleTopOverlay()
    {
        var st = MegaCrit.Sts2.Core.Nodes.Screens.Overlays.NOverlayStack.Instance;
        if (st == null || IsOverlayStackCovered()) return null;
        if (st.Peek() is Control c && GodotObject.IsInstanceValid(c) && c.IsVisibleInTree())
            return c;
        return null;
    }

    // Read-only English LocTable lookup so Event regex parsing works identically on Chinese/non-English Steam clients!
    const BindingFlags ALL_BF = BindingFlags.Instance | BindingFlags.Static | BindingFlags.NonPublic | BindingFlags.Public;
    static readonly FieldInfo? FLocEngTables = typeof(MegaCrit.Sts2.Core.Localization.LocManager).GetField("_engTables", ALL_BF);
    static readonly FieldInfo? FLocTableFallback = typeof(MegaCrit.Sts2.Core.Localization.LocTable).GetField("_fallback", ALL_BF);
    static readonly MethodInfo? MLoadTablesFromPath = typeof(MegaCrit.Sts2.Core.Localization.LocManager).GetMethod("LoadTablesFromPath", ALL_BF);
    static readonly FieldInfo? FLocSmartFmt = typeof(MegaCrit.Sts2.Core.Localization.LocManager).GetField("_smartFormatter", ALL_BF);
    static readonly FieldInfo? FLocEngCulture = typeof(MegaCrit.Sts2.Core.Localization.LocManager).GetField("_englishCultureInfo", ALL_BF);
    static readonly MethodInfo? MSmartFormat = FLocSmartFmt?.FieldType.GetMethod(
        "Format",
        BindingFlags.Instance | BindingFlags.Public,
        null,
        new[] { typeof(IFormatProvider), typeof(string), typeof(object[]) },
        null);
    static Dictionary<string, MegaCrit.Sts2.Core.Localization.LocTable>? _cachedEngTables;
    static bool _engLoadAttempted;
    static bool _engLocDiagLogged;

    static string SubstituteLocVars(string raw, IReadOnlyDictionary<string, object>? vars)
    {
        if (string.IsNullOrEmpty(raw) || vars == null || vars.Count == 0 || !raw.Contains('{')) return raw;
        return Regex.Replace(raw, @"\{([A-Za-z0-9_]+)(?::[^}]*)?\}", m =>
        {
            string key = m.Groups[1].Value;
            if (vars.TryGetValue(key, out object? v) && v != null)
            {
                if (v is MegaCrit.Sts2.Core.Localization.DynamicVars.DynamicVar dv) return dv.IntValue.ToString();
                return v.ToString() ?? m.Value;
            }
            return m.Value;
        });
    }

    static MegaCrit.Sts2.Core.Localization.LocTable? FindEnglishTable(MegaCrit.Sts2.Core.Localization.LocManager lm, string tableName)
    {
        // 1. Check LocManager._engTables (populated if English override was ever toggled)
        if (FLocEngTables?.GetValue(lm) is Dictionary<string, MegaCrit.Sts2.Core.Localization.LocTable> engTables &&
            engTables.TryGetValue(tableName, out var t1))
            return t1;

        // 2. Check current LocTable._fallback (sts2.dll attaches the English LocTable as _fallback on non-English locales!)
        var curTbl = lm.GetTable(tableName);
        if (curTbl != null && FLocTableFallback?.GetValue(curTbl) is MegaCrit.Sts2.Core.Localization.LocTable fb)
            return fb;

        // 3. Lazy-load English tables directly via LocManager.LoadTablesFromPath("eng", false) once
        if (!_engLoadAttempted && MLoadTablesFromPath != null)
        {
            _engLoadAttempted = true;
            try
            {
                object? tup = MLoadTablesFromPath.Invoke(lm, new object[] { "eng", false });
                if (tup != null)
                {
                    var item1 = tup.GetType().GetField("Item1")?.GetValue(tup);
                    _cachedEngTables = item1 as Dictionary<string, MegaCrit.Sts2.Core.Localization.LocTable>;
                }
            }
            catch { }
        }
        if (_cachedEngTables != null && _cachedEngTables.TryGetValue(tableName, out var t3))
            return t3;
        return null;
    }

    static string FormatEnglishText(MegaCrit.Sts2.Core.Localization.LocString? ls)
    {
        if (ls == null) return "";
        try
        {
            var lm = MegaCrit.Sts2.Core.Localization.LocManager.Instance;
            if (lm != null && !string.Equals(lm.Language, "eng", StringComparison.OrdinalIgnoreCase))
            {
                var engTbl = FindEnglishTable(lm, ls.LocTable);
                if (!_engLocDiagLogged)
                {
                    _engLocDiagLogged = true;
                    GD.Print($"[Sts2CombatAI] FormatEnglishText lang={lm.Language} table={ls.LocTable} engTbl={(engTbl != null ? "OK" : "NULL")}");
                }
                if (engTbl != null && engTbl.HasEntry(ls.LocEntryKey))
                {
                    string raw = engTbl.GetRawText(ls.LocEntryKey);
                    try
                    {
                        object? fmt = FLocSmartFmt?.GetValue(null);
                        object? cult = FLocEngCulture?.GetValue(null);
                        if (fmt != null && MSmartFormat != null)
                        {
                            var formatted = MSmartFormat.Invoke(fmt, new object?[] { cult, raw, new object[] { ls.Variables } }) as string;
                            if (!string.IsNullOrEmpty(formatted) && !formatted.Contains('{')) return formatted;
                        }
                    }
                    catch { }
                    return SubstituteLocVars(raw, ls.Variables);
                }
            }
            return ls.GetFormattedText() ?? "";
        }
        catch
        {
            try { return ls.GetFormattedText() ?? ""; } catch { return ""; }
        }
    }

    // Think tiers (mctsLevel):
    //   0 = Off    (0-ply + Guard 11)
    //   1 = Low    (Profile 2 Ultra-Fast:    12w, Hallway 16 eot1 / Boss 16 eot1 — ~18ms Boss, laptop-friendly)
    //   2 = Medium (Profile 1 Fast Hybrid:   12w, Hallway 16 eot1 / Boss 16->32 eot0 — balanced)
    //   3 = High   (Profile 0 v12.2 SOTA:    12w, Hallway 16->24 eot1 / Boss 24->48 eot0 — 92.84% certified!)
    static int SelectMctsProfile(int mctsLevel) => mctsLevel switch
    {
        1 => 2,
        2 => 1,
        _ => 0,
    };

    static int SelectNativeSims(int mctsLevel) => mctsLevel > 0 ? 16 : 0;

    static string FormatThinkLevel(int mctsLevel) => mctsLevel switch
    {
        <= 0 => "Off",
        1 => "Low",
        2 => "Medium",
        _ => "High",
    };

    public static void EnsureMctsPool(int numWorlds = 12, int profile = 0)
    {
        // v12.2 Certified PIMC-MCTS: 12 worlds, c_puct=1.0 (MuZero Q-norm), gamma_turn=0.9995 (EndTurn only)
        if (_mctsPool == IntPtr.Zero)
        {
            _mctsPool = mcts_create(numWorlds, 1.0f, 0.9995f, profile);
            _mctsPoolProfile = profile;
        }
        if (_mctsStagePtr == IntPtr.Zero)
            _mctsStagePtr = e2e_v2_run_state_create();
        if (_mctsWorkPtr == IntPtr.Zero)
            _mctsWorkPtr = e2e_v2_run_state_create();
    }

    public static void DestroyMctsPool()
    {
        lock (_mctsLock)
        {
            _mctsHasPending = false;
            _mctsReadyFp = long.MinValue;
            if (!_mctsWorkerBusy)
            {
                if (_mctsPool != IntPtr.Zero) { mcts_destroy(_mctsPool); _mctsPool = IntPtr.Zero; }
                if (_mctsStagePtr != IntPtr.Zero) { e2e_v2_run_state_destroy(_mctsStagePtr); _mctsStagePtr = IntPtr.Zero; }
                if (_mctsWorkPtr != IntPtr.Zero) { e2e_v2_run_state_destroy(_mctsWorkPtr); _mctsWorkPtr = IntPtr.Zero; }
            }
        }
    }

    public static bool ConsumeFreshMctsFlag()
    {
        if (!_mctsFreshFlag) return false;
        _mctsFreshFlag = false;
        return true;
    }

    static long ComputeCombatMctsFingerprint(RunState s, Player me, CombatState cs)
    {
        var hc = new HashCode();
        hc.Add(me.Character?.Id.Entry ?? "");
        hc.Add(s.TotalFloor);
        hc.Add(cs.RoundNumber);
        hc.Add(me.PlayerCombatState?.TurnNumber ?? cs.RoundNumber);
        hc.Add(me.Creature.CurrentHp);
        hc.Add(me.Creature.Block);
        try
        {
            if (PlayerOstyProp?.GetValue(me) is Creature osty)
            {
                hc.Add(osty.IsAlive);
                hc.Add(osty.CurrentHp);
                hc.Add(osty.MaxHp);
            }
        }
        catch { }
        hc.Add(me.PlayerCombatState?.Energy ?? -1);
        hc.Add(me.PlayerCombatState?.Stars ?? 0);
        hc.Add(CombatManager.Instance?.History?.Entries?.Count() ?? 0);
        foreach (var pw in me.Creature.Powers)
        {
            hc.Add(pw.Id.Entry);
            hc.Add(pw.Amount);
        }
        foreach (var rel in me.Relics)
        {
            if (rel.IsMelted) continue;
            if (rel is MegaCrit.Sts2.Core.Models.Relics.EmotionChip ec) hc.Add((int)ec.Status);
            else if (rel is MegaCrit.Sts2.Core.Models.Relics.Metronome mt) hc.Add(mt.DisplayAmount);
        }
        for (int i = 0; i < me.PotionSlots.Count; i++)
            hc.Add(me.PotionSlots[i]?.Id.Entry ?? "");
        if (me.PlayerCombatState != null)
        {
            var hand = me.PlayerCombatState.Hand.Cards;
            hc.Add(hand.Count);
            for (int i = 0; i < hand.Count; i++)
            {
                hc.Add(hand[i].Id.Entry);
                hc.Add(hand[i].IsUpgraded);
                hc.Add(hand[i].EnergyCost.GetWithModifiers(CostModifiers.All));
                hc.Add(hand[i].GetStarCostWithModifiers());
                if (hand[i].Id.Entry == "SOVEREIGN_BLADE" && hand[i].DynamicVars.TryGetValue("Damage", out var sbDmg))
                    hc.Add((int)Math.Round(sbDmg.BaseValue));
                if (hand[i].Id.Entry == "CLAW" || hand[i].Id.Entry == "GENETIC_ALGORITHM")
                    hc.Add(CardMiscOf(hand[i]));
            }
            hc.Add(me.PlayerCombatState.DrawPile.Cards.Count);
            hc.Add(me.PlayerCombatState.DiscardPile.Cards.Count);
            if (me.PlayerCombatState.OrbQueue != null)
            {
                hc.Add(me.PlayerCombatState.OrbQueue.Capacity);
                hc.Add(me.PlayerCombatState.OrbQueue.Orbs.Count);
                foreach (var orb in me.PlayerCombatState.OrbQueue.Orbs)
                {
                    hc.Add(orb.Id.Entry);
                    if (orb is MegaCrit.Sts2.Core.Models.Orbs.DarkOrb dorb)
                        hc.Add((int)Math.Round(dorb.EvokeVal));
                    else if (orb is MegaCrit.Sts2.Core.Models.Orbs.GlassOrb gorb)
                        hc.Add((int)Math.Round(gorb.PassiveVal));
                }
            }
        }
        foreach (var en in cs.Enemies)
        {
            hc.Add(en.IsAlive);
            hc.Add(en.CurrentHp);
            hc.Add(en.Block);
            hc.Add(PowAmt(en, "DOOM_POWER"));
            hc.Add(en.Monster?.NextMove?.StateId ?? "");
        }
        return hc.ToHashCode();
    }

    public static bool IsMctsComputingFor(RunState s, Player me, CombatState cs, int mctsSims)
    {
        if (mctsSims <= 0) return false;
        long fp = ComputeCombatMctsFingerprint(s, me, cs);
        lock (_mctsLock)
        {
            if (_mctsReadyFp == fp && _mctsReadySims == mctsSims && _mctsReadySimsRun > 0)
                return false;
            return (_mctsWorkerBusy && _mctsActiveFp == fp && _mctsActiveSims == mctsSims)
                || (_mctsHasPending && _mctsPendingFp == fp && _mctsPendingSims == mctsSims);
        }
    }

    /// <summary>
    /// Fast, zero-NN-cost check for CombatAutoPlayer: returns true iff background MCTS is already
    /// finished for the current combat state; otherwise enqueues the background search ONCE and
    /// returns false immediately without running a 135M forward pass on the Godot main thread!
    /// </summary>
    public static bool EnsureCombatMctsReadyOrStart(RunState s, Player me, CombatState cs, int mctsSims)
    {
        if (!IsReady || mctsSims <= 0) return true;
        if (!SelectActiveNet(me, out _)) return true;

        long combatFp = ComputeCombatMctsFingerprint(s, me, cs);
        lock (_mctsLock)
        {
            if (_mctsReadyFp == combatFp && _mctsReadySims == mctsSims && _mctsReadySimsRun > 0)
                return true;

            bool alreadyActive = _mctsWorkerBusy && _mctsActiveFp == combatFp && _mctsActiveSims == mctsSims;
            bool alreadyPending = _mctsHasPending && _mctsPendingFp == combatFp && _mctsPendingSims == mctsSims;
            if (!alreadyActive && !alreadyPending)
            {
                int prof = SelectMctsProfile(mctsSims);
                EnsureMctsPool(12, prof);
                SyncCombatIntoRun(s, me, cs, _mctsStagePtr);
                _mctsPendingFp = combatFp;
                _mctsPendingSims = mctsSims;
                _mctsPendingProfile = prof;
                _mctsPendingSeed = (ulong)s.TotalFloor * 1315423911UL + (ulong)cs.RoundNumber * 2654435761UL + (_mctsSeedCtr++);
                _mctsPendingNet = _net;
                _mctsHasPending = true;
                if (!_mctsWorkerBusy)
                {
                    _mctsWorkerBusy = true;
                    _ = Task.Run(MctsWorkerLoop);
                }
            }
            return false;
        }
    }

    static void MctsWorkerLoop()
    {
        while (true)
        {
            long fp;
            int sims;
            int prof;
            ulong seed;
            IntPtr net;
            IntPtr workPtr;
            IntPtr poolPtr;

            lock (_mctsLock)
            {
                if (!_mctsHasPending || _mctsPool == IntPtr.Zero || _mctsStagePtr == IntPtr.Zero || _mctsWorkPtr == IntPtr.Zero)
                {
                    _mctsWorkerBusy = false;
                    _mctsActiveFp = long.MinValue;
                    return;
                }
                // Double-buffer swap: main thread can immediately stage newer states into _mctsStagePtr without blocking!
                (_mctsWorkPtr, _mctsStagePtr) = (_mctsStagePtr, _mctsWorkPtr);
                workPtr = _mctsWorkPtr;
                poolPtr = _mctsPool;
                fp = _mctsPendingFp;
                sims = _mctsPendingSims;
                prof = _mctsPendingProfile;
                seed = _mctsPendingSeed;
                net = _mctsPendingNet;
                _mctsActiveFp = fp;
                _mctsActiveSims = sims;
                _mctsHasPending = false;
            }

            if (prof != _mctsPoolProfile)
            {
                mcts_set_profile(poolPtr, prof);
                _mctsPoolProfile = prof;
            }

            Array.Clear(_mctsBgVisits);
            Array.Clear(_mctsBgQ);
            int bestAct = 0;
            int simsRun = 0;
            float rootVw = -1f;
            try
            {
                bestAct = e2e_v2_combat_search_mcts(
                    poolPtr, workPtr, net, SelectNativeSims(sims), seed, 1,
                    _mctsBgVisits, _mctsBgQ, out simsRun, out rootVw, out _);
            }
            catch (Exception ex)
            {
                GD.Print($"[Sts2CombatAI] Background MCTS exception: {ex.Message}");
                simsRun = 0;
            }

            lock (_mctsLock)
            {
                if (simsRun > 0 && !_mctsHasPending)
                {
                    _mctsReadyFp = fp;
                    _mctsReadySims = sims;
                    _mctsReadyBestAct = bestAct;
                    _mctsReadySimsRun = simsRun;
                    _mctsReadyRootVw = rootVw;
                    Array.Copy(_mctsBgVisits, _mctsVisits, 112);
                    Array.Copy(_mctsBgQ, _mctsQ, 112);
                    _mctsFreshFlag = true;
                }
            }
        }
    }

    /// <summary>
    /// ONE unified entry point for the Windows MOD UI.
    /// Automatically detects the active screen/room and produces recommendations with 100% parity to our 75.33% real-game benchmark.
    /// </summary>
    public static AdviceResult? EvaluateCurrent(
        RunState s, Player me, Control? topOverlay, NPlayerHand? hand, int mctsSims = 0)
    {
        if (!(s.Players.Count == 2 ? IsReadyFor2P : IsReady)) return null;

        // 0. Ignore hidden/covered overlays (e.g. NRewardsScreen stays on NOverlayStack underneath NMapScreen!)
        if (topOverlay != null && (!GodotObject.IsInstanceValid(topOverlay) || !topOverlay.IsVisibleInTree() || IsOverlayStackCovered()))
            topOverlay = null;

        // 0a. Ignore GameOver screen
        if (topOverlay is MegaCrit.Sts2.Core.Nodes.Screens.GameOverScreen.NGameOverScreen) return null;

        // 0b. Select character-specific STSN v25 weights (Ironclad vs Silent)
        if (!SelectActiveNet(me, out string? missingReason))
            return new AdviceResult(E2Ev3Loc.T("缺少权重", "Missing Weights"), -1f, missingReason ?? E2Ev3Loc.T("未加载对应角色模型", "Character weights not loaded"), new List<RankedOption>());

        // 1. All Card Selection overlays & In-Combat Hand selection (Toolbox, Headbutt, ChoicesParadox, 5-pick-1, 8-pick-2, ScrollBoxes, DeckSelect)
        var selRes = TryEvaluateActiveSelection(s, me, topOverlay, hand);
        if (selRes != null) return selRes;

        // 1b. Multi-Relic Selection overlay (NChooseARelicSelection: pick 1 of N relics)
        if (topOverlay is NChooseARelicSelection relSel && FChooseRelics?.GetValue(relSel) is IReadOnlyList<RelicModel> offeredRels && offeredRels.Count > 0)
            return EvaluateRelicChoice(s, me, offeredRels, E2Ev3Loc.T("遗物选择", "Relic Select"));

        // 2. Map screen takes priority over a completed/covered NRewardsScreen or finished NCrystalSphereScreen when visibly open & travelable
        EventModel? localEvChk = null;
        if (s.CurrentRoom is EventRoom evChk0)
        {
            try { localEvChk = RunManager.Instance?.EventSynchronizer?.GetEventForPlayer(me) ?? RunManager.Instance?.EventSynchronizer?.GetLocalEvent(); } catch { }
            localEvChk ??= evChk0.LocalMutableEvent;
        }
        bool waitingOnLocalAncient = s.CurrentRoom is EventRoom evChk && !evChk.IsPreFinished &&
            evChk.CanonicalEvent is AncientEventModel &&
            localEvChk?.IsFinished != true;
        bool mapVisiblyTravelable =
            RunManager.Instance?.IsChangingRooms != true &&
            s.CurrentRoom != null &&
            NMapScreen.Instance is { IsOpen: true, IsTravelEnabled: true, IsTraveling: false } mapOpenScr &&
            mapOpenScr.IsVisibleInTree() &&
            !waitingOnLocalAncient;

        if (mapVisiblyTravelable && (topOverlay == null || topOverlay is NRewardsScreen || IsCrystalSphereFinished(topOverlay)))
            return EvaluateMap(s, me);

        // 3. CrystalSphere minigame overlay (active divinations OR finished Proceed button)
        if (topOverlay is NCrystalSphereScreen csScr && FCrystalEntity?.GetValue(csScr) is CrystalSphereMinigame mg)
            return EvaluateCrystalSphere(csScr, mg);

        // 4. Rewards screen overlay (when visibly active on top)
        if (topOverlay is NRewardsScreen rewScr)
            return EvaluateRewards(s, me, FRewardsSet?.GetValue(rewScr) as RewardsSet, rewScreen: rewScr);

        // 5. Active Combat (normal CombatRoom or EventRoom embedded combat)
        if (CombatManager.Instance.IsInProgress)
        {
            CombatState? cs = (s.CurrentRoom as CombatRoom)?.CombatState;
            if (cs == null && s.CurrentRoom is EventRoom && NEventRoom.Instance?.EmbeddedCombatRoom != null)
                cs = CombatManager.Instance.DebugOnlyGetState();
            if (cs != null)
                return EvaluateCombatPlay(s, me, cs, mctsSims);
        }

        // 5b. Finished CombatRoom with Proceed button visible (after Rewards close)
        if (s.CurrentRoom is CombatRoom && NCombatRoom.Instance?.ProceedButton is { IsEnabled: true } cbProceed && cbProceed.IsVisibleInTree())
        {
            return new AdviceResult(
                E2Ev3Loc.T("战斗结束", "Combat Complete"),
                -1f,
                E2Ev3Loc.T("点击继续打开地图", "Click Proceed to open map"),
                new List<RankedOption> { new(E2Ev3Loc.T("继续 / 打开地图", "Proceed / Open Map"), 1f, 1.0f, EnvActId: 1002, IsSkipOrDone: true) });
        }

        // 6. Regular Shop (MerchantRoom)
        if (s.CurrentRoom is MerchantRoom)
        {
            var foul = TryCheckShopFoulPotion(s, me);
            if (foul != null) return foul;
            return EvaluateShop(s, me);
        }

        // 7. FakeMerchant Event (6-relic fake shop vs FoulPotion fight)
        if (s.CurrentRoom is EventRoom evRmFake)
        {
            EventModel? localEv = null;
            try { localEv = RunManager.Instance?.EventSynchronizer?.GetEventForPlayer(me) ?? RunManager.Instance?.EventSynchronizer?.GetLocalEvent(); } catch { }
            localEv ??= evRmFake.LocalMutableEvent;
            if (localEv is FakeMerchant || evRmFake.CanonicalEvent is FakeMerchant)
            {
                var fmObj = localEv as FakeMerchant;
                bool startedFight = fmObj?.StartedFight == true;
                var fInv = fmObj?.Inventory ?? RunManager.Instance?.MerchantSynchronizer?.GetInventoryFor(me) ?? RunManager.Instance?.MerchantSynchronizer?.GetLocalInventory();
                if (!startedFight && fInv != null)
                    return EvaluateFakeShop(s, me, fInv);
                if (!startedFight)
                    return new AdviceResult(E2Ev3Loc.T("假商店", "Fake Shop"), -1f, E2Ev3Loc.T("正在加载假商店商品...", "Loading Fake Shop..."), new List<RankedOption>());
            }
        }

        // 8. Event / Ancient Room
        if (s.CurrentRoom is EventRoom)
            return EvaluateEvent(s, me);

        // 9. Rest Site Room
        if (s.CurrentRoom is RestSiteRoom)
            return EvaluateRestSite(s, me);

        // 10. Treasure Room
        if (s.CurrentRoom is TreasureRoom)
            return EvaluateTreasure(s, me);

        return null;
    }

    // -------------------------------------------------------------------------
    // Combat Play (+ Non-Blocking Async Background PIMC-MCTS Search)
    // -------------------------------------------------------------------------
    public static AdviceResult EvaluateCombatPlay(RunState s, Player me, CombatState cs, int mctsSims = 0)
    {
        SyncCombatIntoRun(s, me, cs);
        long combatFp = ComputeCombatMctsFingerprint(s, me, cs);

        bool hitReady = false;
        int bestAct = 0;
        int simsRun = 0;
        float rootVw = 0.5f;
        float[]? snapVisits = null;
        float[]? snapQ = null;

        if (mctsSims > 0)
        {
            lock (_mctsLock)
            {
                if (_mctsReadyFp == combatFp && _mctsReadySims == mctsSims && _mctsReadySimsRun > 0)
                {
                    hitReady = true;
                    bestAct = _mctsReadyBestAct;
                    simsRun = _mctsReadySimsRun;
                    rootVw = _mctsReadyRootVw;
                    snapVisits = (float[])_mctsVisits.Clone();
                    snapQ = (float[])_mctsQ.Clone();
                }
            }
        }

        int nc = 0;
        float vWin = rootVw;
        bool hasCached0Ply = (_lastCbtEvalFp == combatFp && _lastCbtEvalNet == _net);
        if (hitReady)
        {
            if (hasCached0Ply)
            {
                nc = _lastCbtEvalNc;
                vWin = rootVw >= 0f ? rootVw : _lastCbtEvalVWin;
            }
        }
        else if (hasCached0Ply)
        {
            nc = _lastCbtEvalNc;
            vWin = _lastCbtEvalVWin;
        }
        else
        {
            e2e_v2_eval_run_state(_rsPtr, _net, out _, out _, out nc, _candActs, _candSem, _candProbs, _candLogits, out vWin, out _, out _);
            _lastCbtEvalFp = combatFp;
            _lastCbtEvalNet = _net;
            _lastCbtEvalNc = nc;
            _lastCbtEvalVWin = vWin;
            hasCached0Ply = true;
        }

        var ranked = new List<RankedOption>();
        string modeTag = E2Ev3Loc.T("战斗", "Combat");

        float mctsQ = -1f;
        int mctsSimsDone = 0;
        bool isLethalShortcut = false;
        // Live combat: when MCTS is enabled and there are >= 2 legal actions (or MCTS already produced a result), ALWAYS use MCTS
        // (no confidence early-stop gate — real gameplay prioritizes search accuracy over training throughput).
        bool mctsShouldRun = mctsSims > 0 && (hitReady || nc > 1);
        if (mctsShouldRun)
        {
            if (!hitReady)
            {
                lock (_mctsLock)
                {
                    if (_mctsReadyFp == combatFp && _mctsReadySims == mctsSims && _mctsReadySimsRun > 0)
                    {
                        hitReady = true;
                        bestAct = _mctsReadyBestAct;
                        simsRun = _mctsReadySimsRun;
                        rootVw = _mctsReadyRootVw;
                        snapVisits = (float[])_mctsVisits.Clone();
                        snapQ = (float[])_mctsQ.Clone();
                    }
                    else
                    {
                        bool alreadyActive = _mctsWorkerBusy && _mctsActiveFp == combatFp && _mctsActiveSims == mctsSims;
                        bool alreadyPending = _mctsHasPending && _mctsPendingFp == combatFp && _mctsPendingSims == mctsSims;
                        if (!alreadyActive && !alreadyPending)
                        {
                            int prof = SelectMctsProfile(mctsSims);
                            EnsureMctsPool(12, prof);
                            SyncCombatIntoRun(s, me, cs, _mctsStagePtr);
                            _mctsPendingFp = combatFp;
                            _mctsPendingSims = mctsSims;
                            _mctsPendingProfile = prof;
                            _mctsPendingSeed = (ulong)s.TotalFloor * 1315423911UL + (ulong)cs.RoundNumber * 2654435761UL + (_mctsSeedCtr++);
                            _mctsPendingNet = _net;
                            _mctsHasPending = true;
                            if (!_mctsWorkerBusy)
                            {
                                _mctsWorkerBusy = true;
                                _ = Task.Run(MctsWorkerLoop);
                            }
                        }
                    }
                }
            }

            if (hitReady && snapVisits != null && snapQ != null)
            {
                if (rootVw >= 0f) vWin = rootVw;
                mctsSimsDone = simsRun;
                // v12.2: simsRun == 1 covers Final-Boss Exact Lethal / Guard 1 Safe Lethal (visits=2, q=1.0),
                // Zero-Death / Guards 2..12 unique override (visits=2, q=rootVw), and Root Confidence Gate / 1-legal-action (visits=1).
                bool isImmediateShortcut = simsRun <= 1;
                bool isGuardOrLethal = isImmediateShortcut && bestAct >= 0 && bestAct < 112 && snapVisits[bestAct] > 1.5f;
                isLethalShortcut = isGuardOrLethal && snapQ[bestAct] >= 0.9999f;
                bool IsLiveCardActionPlayable(int actId, CardModel? cRef, Creature? tRef)
                {
                    if (actId < 1 || actId > 60) return true;
                    if (cRef == null) return false;
                    try
                    {
                        if (!cRef.CanPlay()) return false;
                        if (cRef.TargetType == TargetType.AnyEnemy && (tRef == null || !tRef.IsAlive || !cRef.CanPlayTargeting(tRef)))
                            return false;
                        if (cRef.TargetType == TargetType.AnyAlly)
                        {
                            var ally = GetAliveAllyTarget(me, cs);
                            if (ally == null || !cRef.CanPlayTargeting(ally)) return false;
                        }
                    }
                    catch { return false; }
                    return true;
                }

                if (isImmediateShortcut)
                {
                    int top0PlyAct = -1;
                    if (hasCached0Ply && nc > 0)
                    {
                        float bestL = float.NegativeInfinity;
                        for (int k = 0; k < Math.Min(nc, 64); k++)
                            if (_candLogits[k] > bestL) { bestL = _candLogits[k]; top0PlyAct = _candActs[k]; }
                    }
                    bool isGuardOverride = !isLethalShortcut && (isGuardOrLethal || (hasCached0Ply && nc > 1 && bestAct != top0PlyAct));
                    if (isLethalShortcut) mctsQ = 1.0f;
                    modeTag = isLethalShortcut
                        ? E2Ev3Loc.T("战斗 · 必杀解", "Combat · Lethal")
                        : isGuardOverride
                            ? E2Ev3Loc.T("战斗 · 战术护卫", "Combat · Guard")
                            : E2Ev3Loc.T("战斗 · 策略直出", "Combat · Policy");

                    var seenActs = new HashSet<int>();
                    if (bestAct >= 0 && bestAct < 112)
                    {
                        string lbl = DescribeCombatAct(bestAct, me, out CardModel? cRef, out Creature? tRef, out int pSlot);
                        if (IsLiveCardActionPlayable(bestAct, cRef, tRef))
                        {
                            string tag = isLethalShortcut
                                ? E2Ev3Loc.T(" [必杀解]", " [Lethal]")
                                : isGuardOverride
                                    ? E2Ev3Loc.T(" [战术护卫]", " [Guard]")
                                    : "";
                            seenActs.Add(bestAct);
                            ranked.Add(new RankedOption($"{lbl}{tag}", 1e6f, 1.0f, Card: cRef, Target: tRef, EnvActId: bestAct, IsSkipOrDone: bestAct == 0, PotionSlot: pSlot));
                        }
                    }
                    if (hasCached0Ply)
                    {
                        for (int k = 0; k < Math.Min(nc, 64); k++)
                        {
                            int act = _candActs[k];
                            if (seenActs.Contains(act)) continue;
                            string lbl = DescribeCombatAct(act, me, out CardModel? cRef, out Creature? tRef, out int pSlot);
                            if (!IsLiveCardActionPlayable(act, cRef, tRef)) continue;
                            seenActs.Add(act);
                            ranked.Add(new RankedOption(lbl, -1000f + _candLogits[k], _candProbs[k], Card: cRef, Target: tRef, EnvActId: act, IsSkipOrDone: act == 0, PotionSlot: pSlot));
                        }
                    }
                    if (!seenActs.Contains(0))
                    {
                        string endLbl = DescribeCombatAct(0, me, out _, out _, out _);
                        ranked.Add(new RankedOption(endLbl, -2000f, 0.001f, EnvActId: 0, IsSkipOrDone: true));
                    }
                }
                else
                {
                    if (bestAct >= 0 && bestAct < 112 && snapVisits[bestAct] > 0f)
                        mctsQ = snapQ[bestAct];
                    else
                    {
                        float bv = 0f;
                        for (int a = 0; a < 112; a++)
                            if (snapVisits[a] > bv) { bv = snapVisits[a]; mctsQ = snapQ[a]; }
                    }
                    string lvl = FormatThinkLevel(mctsSims);
                    modeTag = E2Ev3Loc.T($"战斗 · 思考({lvl})", $"Combat · Think({lvl})");

                    float totV = 0f;
                    for (int a = 0; a < 112; a++) totV += snapVisits[a];
                    var seenActs = new HashSet<int>();
                    for (int a = 0; a < 112; a++)
                    {
                        if (snapVisits[a] <= 0f && a != bestAct) continue;
                        string lbl = DescribeCombatAct(a, me, out CardModel? cRef, out Creature? tRef, out int pSlot);
                        if (!IsLiveCardActionPlayable(a, cRef, tRef)) continue;
                        seenActs.Add(a);
                        float vis = snapVisits[a] > 0f ? snapVisits[a] : 1f;
                        ranked.Add(new RankedOption(
                            $"{lbl} [Q={snapQ[a]:P1}, N={(int)vis}]",
                            vis + (a == bestAct ? 1e6f : 0f),
                            totV > 0 ? vis / totV : (a == bestAct ? 1.0f : 0f),
                            Card: cRef, Target: tRef, EnvActId: a, IsSkipOrDone: a == 0, PotionSlot: pSlot));
                    }
                    // Ensure Post-MCTS Guard 4b (Adjacent PV Swap) or Guard 1b (Lethal Rescue) action is ALWAYS top-1 even if 0 direct visits!
                    if (bestAct >= 0 && bestAct < 112 && !seenActs.Contains(bestAct))
                    {
                        string lbl = DescribeCombatAct(bestAct, me, out CardModel? cRef, out Creature? tRef, out int pSlot);
                        if (IsLiveCardActionPlayable(bestAct, cRef, tRef))
                        {
                            seenActs.Add(bestAct);
                            ranked.Add(new RankedOption(
                                $"{lbl} [{E2Ev3Loc.T("战术优化", "Tactical")}]",
                                1e6f, 1.0f, Card: cRef, Target: tRef, EnvActId: bestAct, IsSkipOrDone: bestAct == 0, PotionSlot: pSlot));
                        }
                    }
                    // Append any unvisited live-legal policy candidates (including End Turn) as safety fallback so AutoPlay never stalls
                    if (hasCached0Ply)
                    {
                        for (int k = 0; k < Math.Min(nc, 64); k++)
                        {
                            int act = _candActs[k];
                            if (seenActs.Contains(act)) continue;
                            string lbl = DescribeCombatAct(act, me, out CardModel? cRef, out Creature? tRef, out int pSlot);
                            if (!IsLiveCardActionPlayable(act, cRef, tRef)) continue;
                            seenActs.Add(act);
                            ranked.Add(new RankedOption(lbl, -1000f + _candLogits[k], 0.001f, Card: cRef, Target: tRef, EnvActId: act, IsSkipOrDone: act == 0, PotionSlot: pSlot));
                        }
                    }
                    if (!seenActs.Contains(0))
                    {
                        string endLbl = DescribeCombatAct(0, me, out _, out _, out _);
                        ranked.Add(new RankedOption(endLbl, -2000f, 0.001f, EnvActId: 0, IsSkipOrDone: true));
                    }
                }
            }
            else
            {
                string lvl = FormatThinkLevel(mctsSims);
                modeTag = E2Ev3Loc.T($"战斗 · 思考中({lvl})", $"Combat · Thinking({lvl})...");
            }
        }

        if (ranked.Count == 0 && !hasCached0Ply)
        {
            e2e_v2_eval_run_state(_rsPtr, _net, out _, out _, out nc, _candActs, _candSem, _candProbs, _candLogits, out vWin, out _, out _);
            _lastCbtEvalFp = combatFp;
            _lastCbtEvalNet = _net;
            _lastCbtEvalNc = nc;
            _lastCbtEvalVWin = vWin;
        }

        if (ranked.Count == 0)
        {
            for (int k = 0; k < Math.Min(nc, 64); k++)
            {
                int act = _candActs[k];
                string lbl = DescribeCombatAct(act, me, out CardModel? cRef, out Creature? tRef, out int pSlot);
                if (act >= 1 && act <= 60)
                {
                    if (cRef == null) continue;
                    try
                    {
                        if (!cRef.CanPlay()) continue;
                        if (cRef.TargetType == TargetType.AnyEnemy && (tRef == null || !tRef.IsAlive || !cRef.CanPlayTargeting(tRef)))
                            continue;
                        if (cRef.TargetType == TargetType.AnyAlly)
                        {
                            var ally = GetAliveAllyTarget(me, cs);
                            if (ally == null || !cRef.CanPlayTargeting(ally)) continue;
                        }
                    }
                    catch { continue; }
                }
                ranked.Add(new RankedOption(lbl, _candLogits[k], _candProbs[k], Card: cRef, Target: tRef, EnvActId: act, IsSkipOrDone: act == 0, PotionSlot: pSlot));
            }
        }

        ranked.Sort((a, b) => b.Score.CompareTo(a.Score));
        string topDesc = ranked.Count > 0 ? $"{ranked[0].Label} ({ranked[0].Prob:P0})" : E2Ev3Loc.T("结束回合", "End Turn");
        float shownWin = mctsQ >= 0f ? mctsQ : vWin;
        return new AdviceResult(
            modeTag, vWin,
            $"{E2Ev3Loc.T("推荐", "Best")}: {topDesc} | {E2Ev3Loc.T("胜率", "Win")}={shownWin:P1}",
            ranked, MctsQ: mctsQ, MctsSimsRun: mctsSimsDone, IsLethalShortcut: isLethalShortcut);
    }

    static string FormatEnemyTarget(Creature targetRef, int eIdx)
    {
        string mname = E2Ev3Loc.MonsterName(targetRef, eIdx);
        int sameNameCount = 0;
        int sameNameOrdinal = 0;
        for (int i = 0; i < _enemyList.Count; i++)
        {
            var e = _enemyList[i];
            if (!e.IsAlive) continue;
            if (E2Ev3Loc.MonsterName(e, i) == mname)
            {
                sameNameCount++;
                if (i == eIdx) sameNameOrdinal = sameNameCount;
            }
        }
        string posSuffix = sameNameCount > 1 ? E2Ev3Loc.T($"#{sameNameOrdinal}", $" #{sameNameOrdinal}") : "";
        return $"{mname}{posSuffix} ({targetRef.CurrentHp}HP)";
    }

    static string DescribeCombatAct(int act, Player me, out CardModel? cardRef, out Creature? targetRef, out int potionSlot)
    {
        cardRef = null;
        targetRef = null;
        potionSlot = -1;
        if (act == 0) return E2Ev3Loc.T("结束回合", "End Turn");
        if (act >= 1 && act <= 60)
        {
            int hIdx = (act - 1) / 6;
            int eIdx = (act - 1) % 6;
            if (hIdx < _handList.Count)
            {
                cardRef = _handList[hIdx];
                string cname = CardLabel(cardRef);
                if (eIdx < _enemyList.Count && cardRef.TargetType == TargetType.AnyEnemy)
                {
                    targetRef = _enemyList[eIdx];
                    return E2Ev3Loc.T($"打出 {cname} → {FormatEnemyTarget(targetRef, eIdx)}", $"Play {cname} → {FormatEnemyTarget(targetRef, eIdx)}");
                }
                return E2Ev3Loc.T($"打出 {cname}", $"Play {cname}");
            }
        }
        if ((act >= 61 && act <= 78) || (act >= 100 && act <= 111))
        {
            int pSlot = act <= 78 ? (act - 61) / 6 : 3 + (act - 100) / 6;
            int eIdx = act <= 78 ? (act - 61) % 6 : (act - 100) % 6;
            potionSlot = pSlot;
            var pot = pSlot < me.PotionSlots.Count ? me.PotionSlots[pSlot] : null;
            string pname = E2Ev3Loc.PotionName(pot, pSlot);
            if (eIdx < _enemyList.Count && pot?.TargetType == TargetType.AnyEnemy)
            {
                targetRef = _enemyList[eIdx];
                return E2Ev3Loc.T($"使用药水 {pname} → {FormatEnemyTarget(targetRef, eIdx)}", $"Use {pname} → {FormatEnemyTarget(targetRef, eIdx)}");
            }
            return E2Ev3Loc.T($"使用药水 {pname}", $"Use {pname}");
        }
        return E2Ev3Loc.T($"动作#{act}", $"Action #{act}");
    }

    // -------------------------------------------------------------------------
    // Map Room
    // -------------------------------------------------------------------------
    public static AdviceResult EvaluateMap(RunState s, Player me)
    {
        // At the start of Act 2 / Act 3, STS2 opens the map with StartingMapPoint (row 0 Ancient) as the ONLY travelable node!
        // Only inspect Host's NMapScreen._startingPointNode when evaluating the local player; for Guest use RunState directly.
        bool isLocal = s.Players.Count <= 1 || MegaCrit.Sts2.Core.Context.LocalContext.IsMe(me);
        if (isLocal &&
            NMapScreen.Instance is { } mapInst &&
            FMapStartPointNodeAdv?.GetValue(mapInst) is NMapPoint startNode &&
            GodotObject.IsInstanceValid(startNode) &&
            startNode.State == MapPointState.Travelable &&
            startNode.Point != null)
        {
            string startName = E2Ev3Loc.MapPointName(startNode.Point.PointType);
            return new AdviceResult(
                E2Ev3Loc.T("地图选路", "Map"), -1f,
                E2Ev3Loc.T($"前往 {startName}", $"Go to {startName}"),
                new List<RankedOption> { new(E2Ev3Loc.T($"前往 {startName}", $"Go to {startName}"), 100f, 1.0f, MapPoint: startNode.Point) });
        }
        if (!isLocal && s.CurrentMapCoord == null && s.Map?.StartingMapPoint != null)
        {
            var sp = s.Map.StartingMapPoint;
            string startName = E2Ev3Loc.MapPointName(sp.PointType);
            return new AdviceResult(
                E2Ev3Loc.T("双人 · 共同选路", "2P · Shared Map"), -1f,
                E2Ev3Loc.T($"前往 {startName}", $"Go to {startName}"),
                new List<RankedOption> { new(E2Ev3Loc.T($"前往 {startName}", $"Go to {startName}"), 100f, 1.0f, MapPoint: sp) });
        }

        // Route BOTH 1P and 2P Map through SyncLiveRun + EvalMacroRunState(phase=1)!
        // In 2P, EvalMacroRunState syncs BOTH P0 & P1 with FULL LiveRunV31Extra (FurCoat, GoldenCompass, WingedBoots,
        // BoneTea/EmberTea, PaelsWing, deck enchants) into native STSN-2P INT8 -> 100% symmetric team route + per-player OOC potions!
        bool is2pMap = s.Players.Count == 2 && Coop.CoopNativeCore.IsLoaded;
        LiveRunSyncState r = default;
        FillRunBase(s, me, ref r, 1); // PHASE_MAP = 1
        SyncLiveRun(_rsPtr, s, me, ref r, IntPtr.Zero, IntPtr.Zero);
        EvalMacroRunState(s, me, 1, out _, out int nc, out float vWin);

        var curPt = s.CurrentMapPoint;
        var childPts = (curPt != null
            ? curPt.Children.ToList()
            : (s.Map?.StartingMapPoint?.Children.ToList() ?? new List<MapPoint>()))
            .OrderBy(p => p.coord.col)
            .ToList();
        int nextRow = r.map_cur_row + 1;
        var rowPts = (s.Map?.GetAllMapPoints()
            .Where(p => p.coord.row == nextRow)
            .OrderBy(p => p.coord.col)
            .ToList()) ?? childPts;
        if (rowPts.Count == 0 && s.Map?.BossMapPoint != null && s.Map.BossMapPoint.coord.row == nextRow)
            rowPts = new List<MapPoint> { s.Map.BossMapPoint };
        else if (rowPts.Count == 0 && s.Map?.SecondBossMapPoint != null && s.Map.SecondBossMapPoint.coord.row == nextRow)
            rowPts = new List<MapPoint> { s.Map.SecondBossMapPoint };

        static string FormatPosTag(List<MapPoint> pts, MapPoint target)
        {
            int ord = pts.IndexOf(target);
            if (ord < 0 || pts.Count <= 1) return "";
            if (pts.Count == 2) return ord == 0 ? E2Ev3Loc.T("左", "Left") : E2Ev3Loc.T("右", "Right");
            if (ord == 0) return E2Ev3Loc.T("最左", "Far Left");
            if (ord == pts.Count - 1) return E2Ev3Loc.T("最右", "Far Right");
            return E2Ev3Loc.T($"左{ord + 1}", $"#{ord + 1}");
        }

        var ranked = new List<RankedOption>();
        for (int k = 0; k < Math.Min(nc, 64); k++)
        {
            int act = _candActs[k];
            if (act >= 112 && act <= 118)
            {
                int col = act - 112;
                var mp = childPts.FirstOrDefault(p => p.coord.col == col);
                bool isWingJump = false;
                if (mp == null)
                {
                    mp = rowPts.FirstOrDefault(p => p.coord.col == col)
                         ?? s.Map?.GetPoint(col, nextRow)
                         ?? (rowPts.Count == 1 ? rowPts[0] : null);
                    if (mp != null && !childPts.Contains(mp))
                        isWingJump = true;
                }

                string tname;
                if (mp != null)
                {
                    var refList = isWingJump ? rowPts : childPts;
                    string posTag = FormatPosTag(refList, mp);
                    string roomName = E2Ev3Loc.MapPointName(mp.PointType);
                    string core = string.IsNullOrEmpty(posTag) ? roomName : $"{posTag} · {roomName}";
                    tname = isWingJump
                        ? E2Ev3Loc.T($"飞鞋 · {core}", $"Wing Boots · {core}")
                        : core;
                }
                else
                {
                    tname = E2Ev3Loc.T($"列 {col + 1}", $"Col {col + 1}");
                }
                ranked.Add(new RankedOption(E2Ev3Loc.T($"前往 {tname}", $"Go to {tname}"), _candLogits[k], _candProbs[k], EnvActId: act, MapPoint: mp));
            }
            else if (act >= 400 && act <= 409)
            {
                int sl = act - 400;
                string pn = E2Ev3Loc.PotionName(sl < me.PotionSlots.Count ? me.PotionSlots[sl] : null, sl);
                ranked.Add(new RankedOption(E2Ev3Loc.T($"局外喝药: {pn}", $"Use Potion: {pn}"), _candLogits[k], _candProbs[k], EnvActId: act, PotionSlot: sl));
            }
            else if (act >= 450 && act <= 459)
            {
                int sl = act - 450;
                string pn = E2Ev3Loc.PotionName(sl < me.PotionSlots.Count ? me.PotionSlots[sl] : null, sl);
                ranked.Add(new RankedOption(E2Ev3Loc.T($"丢弃药水: {pn}", $"Discard Potion: {pn}"), _candLogits[k], _candProbs[k], EnvActId: act, PotionSlot: sl));
            }
        }
        ranked.Sort((a, b) => b.Score.CompareTo(a.Score));
        string topDesc = ranked.Count > 0 ? $"{ranked[0].Label} ({ranked[0].Prob:P0})" : E2Ev3Loc.T("选路", "Path");
        string mapPhase = is2pMap ? E2Ev3Loc.T("双人 · 共同选路", "2P · Shared Map") : E2Ev3Loc.T("地图选路", "Map");
        string mapPref = is2pMap ? E2Ev3Loc.T("共同推荐", "Team Best") : E2Ev3Loc.T("推荐", "Best");
        return new AdviceResult(mapPhase, vWin, $"{mapPref}: {topDesc} | {E2Ev3Loc.T("胜率", "Win")}={vWin:P1}", ranked);
    }

    // -------------------------------------------------------------------------
    // Regular Shop (MerchantRoom)
    // -------------------------------------------------------------------------
    public static AdviceResult EvaluateShop(RunState s, Player me)
    {
        LiveRunSyncState r = default;
        FillRunBase(s, me, ref r, 4);
        var actLabels = new Dictionary<int, (string label, CardModel? card, MerchantEntry? entry)>();
        bool isLocalShop = s.Players.Count <= 1 || MegaCrit.Sts2.Core.Context.LocalContext.IsMe(me);
        var inv = RunManager.Instance.MerchantSynchronizer?.GetInventoryFor(me)
            ?? (isLocalShop ? RunManager.Instance.MerchantSynchronizer?.GetLocalInventory() : null);
        int clsSlot = 0, clessSlot = 5, relSlot = 0, potSlot = 0;

        if (inv != null)
        {
            foreach (var entry in inv.AllEntries)
            {
                if (!entry.IsStocked) continue;
                int price = entry.Cost;
                if (entry is MerchantCardEntry mce && mce.CreationResult?.Card is CardModel cm)
                {
                    bool isColorless = cm.Pool?.Id.Entry?.Contains("COLORLESS", StringComparison.OrdinalIgnoreCase) == true;
                    int slot = isColorless
                        ? (clessSlot < 7 ? clessSlot++ : (clsSlot < 5 ? clsSlot++ : -1))
                        : (clsSlot < 5 ? clsSlot++ : -1);
                    if (slot >= 0)
                    {
                        r.shop_card_ids[slot] = CardIdOf(cm);
                        r.shop_card_upg[slot] = (byte)(cm.IsUpgraded ? 1 : 0);
                        r.shop_card_ench_id[slot] = EnchantIdOf(cm);
                        r.shop_card_ench_amt[slot] = EnchantAmtOf(cm);
                        r.shop_card_rarity[slot] = CardRarityByte(cm);
                        r.shop_card_colorless[slot] = (byte)(isColorless ? 1 : 0);
                        r.shop_card_on_sale[slot] = (byte)(mce.IsOnSale ? 1 : 0);
                        r.shop_card_price[slot] = price;
                        actLabels[127 + slot] = (E2Ev3Loc.T($"买牌: {CardLabel(cm)} ({price}金{(mce.IsOnSale ? " 折" : "")})", $"Buy Card: {CardLabel(cm)} ({price}g{(mce.IsOnSale ? " Sale" : "")})"), cm, entry);
                    }
                }
                else if (entry is MerchantRelicEntry mre && mre.Model is RelicModel rm && relSlot < 3)
                {
                    r.shop_relic_ids[relSlot] = RelicIdOf(rm);
                    r.shop_relic_price[relSlot] = price;
                    actLabels[134 + relSlot] = (E2Ev3Loc.T($"买遗物: {E2Ev3Loc.RelicName(rm)} ({price}金)", $"Buy Relic: {E2Ev3Loc.RelicName(rm)} ({price}g)"), null, entry);
                    relSlot++;
                }
                else if (entry is MerchantPotionEntry mpe && mpe.Model is PotionModel pm && potSlot < 3)
                {
                    r.shop_potion_ids[potSlot] = PotionIdOf(pm);
                    r.shop_potion_rarity[potSlot] = PotionRarityByte(pm);
                    r.shop_potion_price[potSlot] = price;
                    actLabels[137 + potSlot] = (E2Ev3Loc.T($"买药水: {E2Ev3Loc.PotionName(pm)} ({price}金)", $"Buy Potion: {E2Ev3Loc.PotionName(pm)} ({price}g)"), null, entry);
                    potSlot++;
                }
                else if (entry is MerchantCardRemovalEntry)
                {
                    r.shop_remove_price = price <= 0 ? -2 : price;
                    actLabels[140] = (E2Ev3Loc.T($"删牌服务 ({price}金)", $"Card Removal ({price}g)"), null, entry);
                }
            }
        }
        for (int j = clsSlot; j < 5; j++) r.shop_card_sold[j] = 1;
        for (int j = clessSlot; j < 7; j++) r.shop_card_sold[j] = 1;
        for (int j = relSlot; j < 3; j++) r.shop_relic_sold[j] = 1;
        for (int j = potSlot; j < 3; j++) r.shop_potion_sold[j] = 1;
        if (r.shop_remove_price == 0) r.shop_remove_used_here = 1;
        actLabels[141] = (E2Ev3Loc.T("离开商店", "Leave Shop"), null, null);

        SyncLiveRun(_rsPtr, s, me, ref r, IntPtr.Zero, IntPtr.Zero);
        EvalMacroRunState(s, me, 4, out _, out int nc, out float vWin);

        var ranked = new List<RankedOption>();
        for (int k = 0; k < Math.Min(nc, 64); k++)
        {
            int act = _candActs[k];
            if (actLabels.TryGetValue(act, out var info))
                ranked.Add(new RankedOption(info.label, _candLogits[k], _candProbs[k], Card: info.card, EnvActId: act, IsSkipOrDone: act == 141, ShopEntry: info.entry));
            else if ((act >= 400 && act <= 409) || (act >= 450 && act <= 459))
            {
                bool isDisc = act >= 450;
                int sl = isDisc ? (act - 450) : (act - 400);
                string pn = E2Ev3Loc.PotionName(sl < me.PotionSlots.Count ? me.PotionSlots[sl] : null, sl);
                string verb = isDisc ? E2Ev3Loc.T("丢弃药水", "Discard Potion") : E2Ev3Loc.T("使用药水", "Use Potion");
                ranked.Add(new RankedOption($"{verb}: {pn}", _candLogits[k], _candProbs[k], EnvActId: act, PotionSlot: sl));
            }
        }
        ranked.Sort((a, b) => b.Score.CompareTo(a.Score));
        string topDesc = ranked.Count > 0 ? $"{ranked[0].Label} ({ranked[0].Prob:P0})" : E2Ev3Loc.T("离开商店", "Leave Shop");
        return new AdviceResult(E2Ev3Loc.T("商店", "Shop"), vWin, $"{E2Ev3Loc.T("推荐", "Best")}: {topDesc} | {E2Ev3Loc.T("胜率", "Win")}={vWin:P1}", ranked);
    }

    // -------------------------------------------------------------------------
    // FakeMerchant 6-Relic Shop (+ FoulPotion Fight vs Browse)
    // -------------------------------------------------------------------------
    public static AdviceResult EvaluateFakeShop(RunState s, Player me, MerchantInventory inv)
    {
        var fakeRelIds = new int[6];
        var fakePrices = new int[6];
        var fakeSold = new byte[6] { 1, 1, 1, 1, 1, 1 };
        var actLabels = new Dictionary<int, (string label, MerchantEntry? entry)> { [141] = (E2Ev3Loc.T("离开假商店", "Leave Fake Shop"), null) };
        int slot = 0;
        foreach (var entry in inv.AllEntries)
        {
            if (entry is MerchantRelicEntry mre && mre.IsStocked && mre.Model is RelicModel rm && slot < 6)
            {
                fakeRelIds[slot] = RelicIdOf(rm);
                fakePrices[slot] = mre.Cost;
                fakeSold[slot] = 0;
                actLabels[127 + slot] = (E2Ev3Loc.T($"买假遗物: {E2Ev3Loc.RelicName(rm)} ({mre.Cost}金)", $"Buy Relic: {E2Ev3Loc.RelicName(rm)} ({mre.Cost}g)"), entry);
                slot++;
            }
        }

        // Exact v0.115.0 FakeMerchant: ALWAYS evaluate inside PHASE_SHOP (in_fake_shop=1);
        // when holding FoulPotion, obs_encoder emits ACT_EXT_FAKE_MERCHANT_FIGHT (414) directly alongside Fake Relic purchases!
        int foulSlot = -1;
        PotionModel? foulPot = null;
        for (int sl = 0; sl < me.PotionSlots.Count; sl++)
            if (me.PotionSlots[sl] is FoulPotion fp) { foulSlot = sl; foulPot = fp; break; }
        if (foulSlot >= 0)
        {
            string fpName = E2Ev3Loc.PotionName(foulPot, foulSlot);
            actLabels[414] = (E2Ev3Loc.T($"扔 {fpName} 开战 (槽{foulSlot + 1})", $"Throw {fpName} to Fight (Slot {foulSlot + 1})"), null);
        }

        LiveRunSyncState r = default;
        FillRunBase(s, me, ref r, 4);
        SyncLiveRun(_rsPtr, s, me, ref r, IntPtr.Zero, IntPtr.Zero);
        e2e_v2_set_fake_shop(_rsPtr, 1, fakeRelIds, fakePrices, fakeSold);
        EvalMacroRunState(s, me, 4, out _, out int nc, out float vWin);

        var ranked = new List<RankedOption>();
        for (int k = 0; k < Math.Min(nc, 64); k++)
        {
            int act = _candActs[k];
            if (actLabels.TryGetValue(act, out var info))
            {
                if (act == 414 && foulSlot >= 0)
                    ranked.Add(new RankedOption(info.label, _candLogits[k], _candProbs[k], EnvActId: 400 + foulSlot, PotionSlot: foulSlot));
                else
                    ranked.Add(new RankedOption(info.label, _candLogits[k], _candProbs[k], EnvActId: act, IsSkipOrDone: act == 141, ShopEntry: info.entry));
            }
        }
        ranked.Sort((a, b) => b.Score.CompareTo(a.Score));
        string topDesc = ranked.Count > 0 ? $"{ranked[0].Label} ({ranked[0].Prob:P0})" : E2Ev3Loc.T("离开假商店", "Leave Fake Shop");
        return new AdviceResult(E2Ev3Loc.T("假商店", "Fake Shop"), vWin, $"{E2Ev3Loc.T("推荐", "Best")}: {topDesc} | {E2Ev3Loc.T("胜率", "Win")}={vWin:P1}", ranked);
    }

    // -------------------------------------------------------------------------
    // Rest Site Room
    // -------------------------------------------------------------------------
    static void ApplyRestUsedMask(Player me, IReadOnlyList<RestSiteOption>? opts, bool proceedEnabled, ref LiveRunSyncState r)
    {
        if (opts == null || opts.Count == 0) return;
        bool hasHeal = false, hasSmith = false, hasLift = false, hasDig = false, hasCook = false;
        bool hasKindle = false, hasClone = false, hasHatch = false, hasRestore = false, hasMend = false;
        foreach (var opt in opts)
        {
            if (!opt.IsEnabled) continue;
            string nm = opt.GetType().Name.ToUpperInvariant();
            if (nm.Contains("HEAL")) hasHeal = true;
            else if (nm.Contains("SMITH")) hasSmith = true;
            else if (nm.Contains("LIFT")) hasLift = true;
            else if (nm.Contains("DIG")) hasDig = true;
            else if (nm.Contains("COOK")) hasCook = true;
            else if (nm.Contains("KINDLE")) hasKindle = true;
            else if (nm.Contains("CLONE")) hasClone = true;
            else if (nm.Contains("HATCH")) hasHatch = true;
            else if (nm.Contains("RESTORE")) hasRestore = true;
            else if (nm.Contains("MEND")) hasMend = true;
        }
        bool hasMiniatureTent = me.Relics.Any(rl => !rl.IsMelted && rl.Id.Entry == "MINIATURE_TENT");
        // Only infer usedMask after an action was actually taken (proceedEnabled, or MiniatureTent after Heal/Smith vanished)!
        // Previously checking `proceedEnabled || hasMiniatureTent` marked unowned relics (Girya/Shovel/etc.) as "used"
        // BEFORE the player's first action, causing C++ to emit premature CSEM_REST_LEAVE (124)!
        bool actionTaken = proceedEnabled || (hasMiniatureTent && (
            (!hasHeal && !me.Relics.Any(rl => !rl.IsMelted && rl.Id.Entry == "COFFEE_DRIPPER")) ||
            (!hasSmith && !me.Relics.Any(rl => !rl.IsMelted && rl.Id.Entry == "FUSION_HAMMER") && me.Deck.Cards.Any(c => c.IsUpgradable))
        ));
        if (!actionTaken) return;

        int usedMask = 0;
        if (!hasHeal) usedMask |= 1;
        if (!hasSmith) usedMask |= 2;
        if (!hasLift) usedMask |= 4;
        if (!hasDig) usedMask |= 8;
        if (!hasCook) usedMask |= 16;
        if (!hasKindle) usedMask |= 32;
        if (!hasClone) usedMask |= 64;
        if (!hasHatch) usedMask |= 128;
        if (!hasMend) r.rest_used_mask |= unchecked((int)0x80000000); // bit31 -> C++ 512 (zero collision with pumpkin_candle_left!)
        if (!hasRestore) r.rest_used_mask |= 0x4000; // bit14 = Restore Wuppy used
        if (proceedEnabled && usedMask == 0) usedMask = 32;
        if (usedMask != 0) r.rest_used_mask = (r.rest_used_mask & ~0xFF) | (usedMask & 0xFF);
    }

    public static AdviceResult? EvaluateRestSite(RunState s, Player me, IReadOnlyList<RestSiteOption>? optionsOverride = null, bool hasLeaveOverride = false, int restDoneMaskOverride = 0)
    {
        LiveRunSyncState r = default;
        FillRunBase(s, me, ref r, 5);
        var actLabels = new Dictionary<int, (string label, RestSiteOption? opt)>();
        // RestSiteRoom.EnterInternal populates RestSiteRoom.Options BEFORE NRestSiteRoom.Instance finishes async preload!
        bool isLocalRest = s.Players.Count <= 1 || MegaCrit.Sts2.Core.Context.LocalContext.IsMe(me);
        var opts = optionsOverride
            ?? RunManager.Instance?.RestSiteSynchronizer?.GetOptionsForPlayer(me)
            ?? (isLocalRest ? ((s.CurrentRoom as RestSiteRoom)?.Options ?? NRestSiteRoom.Instance?.Options) : null);
        bool proceedEnabled = hasLeaveOverride || (isLocalRest && NRestSiteRoom.Instance?.ProceedButton?.IsEnabled == true);

        if ((opts == null || opts.Count == 0) && !proceedEnabled)
            return null;

        if (opts != null)
        {
            foreach (var opt in opts)
            {
                if (!opt.IsEnabled) continue;
                string nm = opt.GetType().Name.ToUpperInvariant();
                if (nm.Contains("HEAL")) actLabels[119] = (E2Ev3Loc.RestOptionName(opt, "休息回血", "Rest (Heal)"), opt);
                else if (nm.Contains("SMITH")) actLabels[120] = (E2Ev3Loc.RestOptionName(opt, "锻造升级", "Smith (Upgrade)"), opt);
                else if (nm.Contains("LIFT")) actLabels[121] = (E2Ev3Loc.RestOptionName(opt, "举重 (+1 力量)", "Lift (+1 Str)"), opt);
                else if (nm.Contains("DIG")) actLabels[122] = (E2Ev3Loc.RestOptionName(opt, "挖掘遗物", "Dig"), opt);
                else if (nm.Contains("COOK")) actLabels[123] = (E2Ev3Loc.RestOptionName(opt, "烹饪", "Cook"), opt);
                else if (nm.Contains("KINDLE")) actLabels[125] = (E2Ev3Loc.RestOptionName(opt, "点亮南瓜灯", "Kindle"), opt);
                else if (nm.Contains("CLONE")) actLabels[126] = (E2Ev3Loc.RestOptionName(opt, "克隆卡牌", "Clone"), opt);
                else if (nm.Contains("HATCH")) actLabels[410] = (E2Ev3Loc.RestOptionName(opt, "孵化鸟蛋", "Hatch"), opt);
                else if (nm.Contains("RESTORE")) actLabels[413] = (E2Ev3Loc.RestOptionName(opt, "恢复 Wuppy", "Restore Wuppy"), opt);
                else if (nm.Contains("MEND")) actLabels[415] = (E2Ev3Loc.RestOptionName(opt, "治疗队友", "Mend Ally"), opt);
            }
        }
        bool hasEnabledAction = actLabels.Count > 0;
        if (proceedEnabled || !hasEnabledAction)
            actLabels[124] = (E2Ev3Loc.T("离开篝火", "Leave Rest Site"), null);

        ApplyRestUsedMask(me, opts, proceedEnabled, ref r);

        SyncLiveRun(_rsPtr, s, me, ref r, IntPtr.Zero, IntPtr.Zero);
        EvalMacroRunState(s, me, 5, out _, out int nc, out float vWin, restDoneMask: restDoneMaskOverride);

        var ranked = new List<RankedOption>();
        for (int k = 0; k < Math.Min(nc, 64); k++)
        {
            int act = _candActs[k];
            if (actLabels.TryGetValue(act, out var info))
                ranked.Add(new RankedOption(info.label, _candLogits[k], _candProbs[k], EnvActId: act, IsSkipOrDone: act == 124, RestOption: info.opt));
        }
        ranked.Sort((a, b) => b.Score.CompareTo(a.Score));
        string topDesc = ranked.Count > 0 ? $"{ranked[0].Label} ({ranked[0].Prob:P0})" : E2Ev3Loc.T("离开篝火", "Leave");
        return new AdviceResult(E2Ev3Loc.T("篝火", "Rest Site"), vWin, $"{E2Ev3Loc.T("推荐", "Best")}: {topDesc} | {E2Ev3Loc.T("胜率", "Win")}={vWin:P1}", ranked);
    }

    // -------------------------------------------------------------------------
    // Event / Ancient Room (100% parity with E2Ev3Eval.cs DynamicVars/HoverTips/Special overrides!)
    // -------------------------------------------------------------------------
    public static AdviceResult EvaluateEvent(RunState s, Player me)
    {
        var evRoom = (EventRoom)s.CurrentRoom!;
        EventModel? localEv = null;
        try { localEv = RunManager.Instance?.EventSynchronizer?.GetEventForPlayer(me); } catch { }
        // Only fall back to Host's local event when evaluating Host itself (never leak Host's Neow/Event options to Guest!)
        if (localEv == null && (s.Players.Count <= 1 || MegaCrit.Sts2.Core.Context.LocalContext.IsMe(me)))
        {
            try { localEv = RunManager.Instance?.EventSynchronizer?.GetEventForPlayer(me) ?? RunManager.Instance?.EventSynchronizer?.GetLocalEvent(); } catch { }
            localEv ??= evRoom.LocalMutableEvent;
        }
        bool isAncient = (localEv ?? evRoom.CanonicalEvent) is AncientEventModel;

        LiveRunSyncState r = default;
        FillRunBase(s, me, ref r, isAncient ? 2 : 6); // PHASE_ANCIENT = 2, PHASE_EVENT = 6
        string evEntry = (evRoom.CanonicalEvent?.Id.Entry ?? "").ToUpperInvariant();
        if (EventIds.TryGetValue(evEntry, out int evId)) r.cur_event_id = evId;

        var optList = (localEv?.CurrentOptions ?? Array.Empty<EventOption>()).Take(6).ToList();
        int nopt = optList.Count;
        if (nopt == 0) return new AdviceResult(E2Ev3Loc.T("事件", "Event"), -1f, E2Ev3Loc.T("等待事件选项", "Waiting for event options"), new List<RankedOption>());

        // COLORFUL_PHILOSOPHERS: legacy single-character v3.1 models avoid off-class traps by forcing own-class pool;
        // v4.0+ unified 6-character models AND STSN-2P evaluate all 3 offered character pools natively via cur_event_id=62!
        if (!(HasUnifiedModel || Coop.CoopNativeCore.IsLoaded) && evEntry.Equals("COLORFUL_PHILOSOPHERS", StringComparison.OrdinalIgnoreCase))
        {
            string activeCharKey = (me.Character?.Id.Entry ?? "IRONCLAD").ToUpperInvariant();
            string evTitleCp = E2Ev3Loc.EventName(evRoom.CanonicalEvent);
            string evTagCp = string.IsNullOrEmpty(evTitleCp) ? E2Ev3Loc.T("事件", "Event") : E2Ev3Loc.T($"事件: {evTitleCp}", $"Event: {evTitleCp}");
            for (int i = 0; i < nopt; i++)
            {
                if (!optList[i].IsLocked && (optList[i].TextKey ?? "").ToUpperInvariant().Contains(activeCharKey))
                {
                    string lbl = "";
                    try { lbl = Regex.Replace(optList[i].Title?.GetFormattedText() ?? "", @"\[[^\]]+\]", "").Trim(); } catch { }
                    if (string.IsNullOrEmpty(lbl)) lbl = E2Ev3Loc.T($"选项 {i + 1}", $"Option {i + 1}");
                    return new AdviceResult(evTagCp, -1f, E2Ev3Loc.T($"推荐本职业牌池: [{i + 1}] {lbl}", $"Pick own class: [{i + 1}] {lbl}"),
                        new List<RankedOption> { new(E2Ev3Loc.T($"[{i + 1}] {lbl} (本职业)", $"[{i + 1}] {lbl} (Own Class)"), 100f, 1.0f, EnvActId: 119 + i, EventOption: optList[i]) });
                }
            }
        }
        // TRIAL (id=35) pre-verdict pages (INITIAL: Accept vs Reject; REJECT: Accept vs fatal DoubleDown):
        // Reject leads nowhere except Accept or instant-death DoubleDown, and C++ sim only models the final Guilty/Innocent verdict page!
        if (r.cur_event_id == 35)
        {
            bool hasVerdict = optList.Any(o =>
            {
                string k = (o.TextKey ?? "").ToUpperInvariant();
                return k.Contains(".GUILTY") || k.Contains(".INNOCENT");
            });
            if (!hasVerdict)
            {
                for (int i = 0; i < nopt; i++)
                {
                    if (optList[i].IsLocked) continue;
                    string k = (optList[i].TextKey ?? "").ToUpperInvariant();
                    if (k.EndsWith(".ACCEPT", StringComparison.Ordinal) || k.Contains(".OPTIONS.ACCEPT"))
                    {
                        string evTitleTr = E2Ev3Loc.EventName(evRoom.CanonicalEvent);
                        string evTagTr = string.IsNullOrEmpty(evTitleTr) ? E2Ev3Loc.T("事件", "Event") : E2Ev3Loc.T($"事件: {evTitleTr}", $"Event: {evTitleTr}");
                        string lbl = "";
                        try { lbl = Regex.Replace(optList[i].Title?.GetFormattedText() ?? "", @"\[[^\]]+\]", "").Trim(); } catch { }
                        if (string.IsNullOrEmpty(lbl)) lbl = E2Ev3Loc.T($"选项 {i + 1}", $"Option {i + 1}");
                        return new AdviceResult(evTagTr, -1f, E2Ev3Loc.T($"推荐: [{i + 1}] {lbl}", $"Pick: [{i + 1}] {lbl}"),
                            new List<RankedOption> { new($"[{i + 1}] {lbl}", 100f, 1.0f, EnvActId: 119 + i, EventOption: optList[i]) });
                    }
                }
            }
        }
        // COLOSSAL_FLOWER (id=24): C++ sim trains all 4 cumulative depths simultaneously (35g / -5HP+75g / -11HP+135g / -18HP+PollinousCore),
        // while live sts2.dll is a 3-page 2-choice dig (Extract now vs Reach Deeper). Evaluate remaining cumulative depths and aggregate deeper probs!
        if (r.cur_event_id == 24 && nopt == 2 && !optList[0].IsProceed && !optList[1].IsProceed)
        {
            int digs = (localEv is ColossalFlower cfEv && ColossalFlowerDigsField?.GetValue(cfEv) is int dVal) ? Math.Clamp(dVal, 0, 2) : 0;
            if (digs == 0)
            {
                string tk0 = (optList[0].TextKey ?? "").ToUpperInvariant();
                if (tk0.Contains("REACH_DEEPER_2") || tk0.Contains("EXTRACT_INSTEAD")) digs = 2;
                else if (tk0.Contains("REACH_DEEPER_1") || tk0.Contains("PRIZE_1")) digs = 1;
            }
            int[] cumDmg = { 0, 5, 11, 18 };
            int[] prizeGold = { 35, 75, 135, 0 };
            int curBaseDmg = cumDmg[digs];
            int nRem = 4 - digs;
            r.num_event_opts = nRem;
            int pollRid = E2Ev3Ids.Relics.GetValueOrDefault("POLLINOUS_CORE", 0);
            for (int k = 0; k < nRem; k++)
            {
                int depth = digs + k;
                int hpCost = -(cumDmg[depth] - curBaseDmg);
                bool lethal = k > 0 && -hpCost >= me.Creature.CurrentHp;
                r.ev_enabled[k] = lethal ? (byte)0 : (byte)1;
                r.ev_hp_delta[k] = hpCost;
                if (depth < 3)
                {
                    r.ev_effect_kind[k] = 1;
                    r.ev_gold_delta[k] = prizeGold[depth];
                }
                else
                {
                    r.ev_effect_kind[k] = 2;
                    r.ev_relic_ids[k] = pollRid;
                }
            }
            SyncLiveRun(_rsPtr, s, me, ref r, IntPtr.Zero, IntPtr.Zero);
            EvalMacroRunState(s, me, 6, out _, out int ncCf, out float vWinCf);

            float pExtract = 0f, pDeeper = 0f;
            float lExtract = -1e9f, lDeeper = -1e9f;
            for (int k = 0; k < Math.Min(ncCf, 64); k++)
            {
                int idx = _candActs[k] - 119;
                if (idx == 0) { pExtract += _candProbs[k]; if (_candLogits[k] > lExtract) lExtract = _candLogits[k]; }
                else if (idx > 0 && idx < nRem) { pDeeper += _candProbs[k]; if (_candLogits[k] > lDeeper) lDeeper = _candLogits[k]; }
            }
            int extractOpt = (optList[0].TextKey ?? "").ToUpperInvariant().Contains("EXTRACT") ? 0 : 1;
            int deeperOpt = 1 - extractOpt;
            bool deeperKills = false;
            try { deeperKills = (optList[deeperOpt].WillKillPlayer is { } wkCf && wkCf(me)) || (cumDmg[digs + 1] - curBaseDmg) >= me.Creature.CurrentHp; } catch { }
            if (deeperKills) { pDeeper = 0f; lDeeper = -1e6f; pExtract = 1f; }

            var rankedCf = new List<RankedOption>();
            for (int i = 0; i < 2; i++)
            {
                string lbl = "";
                try { lbl = Regex.Replace(optList[i].Title?.GetFormattedText() ?? "", @"\[[^\]]+\]", "").Trim(); } catch { }
                if (string.IsNullOrEmpty(lbl)) lbl = E2Ev3Loc.T($"选项 {i + 1}", $"Option {i + 1}");
                lbl = $"[{i + 1}] {lbl}";
                if (i == deeperOpt && deeperKills) lbl += E2Ev3Loc.T(" (致命)", " (Fatal)");
                float prob = i == extractOpt ? pExtract : pDeeper;
                float score = i == extractOpt ? pExtract : (deeperKills ? -1e6f : pDeeper);
                rankedCf.Add(new RankedOption(lbl, score, prob, EnvActId: 119 + i, EventOption: optList[i]));
            }
            rankedCf.Sort((a, b) => b.Score.CompareTo(a.Score));
            string evTitleCf = E2Ev3Loc.EventName(evRoom.CanonicalEvent);
            string evTagCf = string.IsNullOrEmpty(evTitleCf) ? E2Ev3Loc.T("事件", "Event") : E2Ev3Loc.T($"事件: {evTitleCf}", $"Event: {evTitleCf}");
            string topCf = $"{rankedCf[0].Label} ({rankedCf[0].Prob:P0})";
            return new AdviceResult(evTagCf, vWinCf, $"{E2Ev3Loc.T("推荐", "Best")}: {topCf} | {E2Ev3Loc.T("胜率", "Win")}={vWinCf:P1}", rankedCf);
        }
        FillEventOptions(s, me, evRoom, isAncient, ref r, out var evGiveRelics, out var optLabels, out var willKill, out optList);
        nopt = optList.Count;
        if (nopt == 0) return new AdviceResult(E2Ev3Loc.T("事件", "Event"), -1f, E2Ev3Loc.T("等待事件选项", "Waiting for event options"), new List<RankedOption>());

        SyncLiveRun(_rsPtr, s, me, ref r, IntPtr.Zero, IntPtr.Zero, evGiveRelicIds: evGiveRelics);
        if (r.cur_event_id == 54)
        {
            var nonNull = new List<int>();
            for (int sl = 0; sl < Math.Min(5, me.PotionSlots.Count); sl++) if (me.PotionSlots[sl] != null) nonNull.Add(sl);
            var fSlots = new int[3]; var fTypes = new int[3]; var used = new HashSet<int>();
            int fCnt = Math.Min(nopt, 3);
            for (int i = 0; i < fCnt; i++)
            {
                int matched = -1;
                try
                {
                    if (optList[i].HoverTips != null)
                        foreach (var tip in optList[i].HoverTips)
                            if (tip is MegaCrit.Sts2.Core.HoverTips.HoverTip ht && ht.CanonicalModel is PotionModel pm)
                            {
                                for (int sl = 0; sl < Math.Min(5, me.PotionSlots.Count); sl++)
                                    if (!used.Contains(sl) && me.PotionSlots[sl]?.Id.Entry == pm.Id.Entry) { matched = sl; break; }
                                if (matched >= 0) break;
                            }
                }
                catch { }
                if (matched < 0) matched = i < nonNull.Count ? nonNull[i] : 0;
                used.Add(matched);
                fSlots[i] = matched;
                string dUp = "";
                try { dUp = FormatEnglishText(optList[i].Description).ToUpperInvariant(); } catch { }
                int oi = dUp.IndexOf("OBTAIN", StringComparison.Ordinal);
                string rhs = oi >= 0 ? dUp.Substring(oi) : dUp;
                fTypes[i] = rhs.Contains("POWER") ? 3 : (rhs.Contains("SKILL") ? 2 : 1);
            }
            e2e_v2_set_future_pot_opts(_rsPtr, fSlots, fTypes, fCnt);
        }

        bool isSharedEv = false;
        if (s.Players.Count == 2 && !isAncient)
        {
            try { isSharedEv = RunManager.Instance?.EventSynchronizer?.IsShared == true; } catch { }
        }
        EvalMacroRunState(s, me, isAncient ? 2 : 6, out _, out int nc, out float vWin, isSharedEvent: isSharedEv);
        bool anySafeRanked = false;
        for (int k = 0; k < Math.Min(nc, 64); k++)
        {
            int act = _candActs[k];
            if (act >= 119 && act < 119 + nopt && !willKill[act - 119])
            {
                anySafeRanked = true;
                break;
            }
        }
        var ranked = new List<RankedOption>();
        float safeProbSum = 0f;
        for (int k = 0; k < Math.Min(nc, 64); k++)
        {
            int act = _candActs[k];
            if (act >= 119 && act < 119 + nopt)
            {
                int idx = act - 119;
                bool fatalDemote = anySafeRanked && willKill[idx];
                float sc = fatalDemote ? -1e6f : _candLogits[k];
                float pr = fatalDemote ? 0f : _candProbs[k];
                if (!fatalDemote) safeProbSum += pr;
                ranked.Add(new RankedOption(optLabels[idx], sc, pr, EnvActId: act, EventOption: optList[idx]));
            }
        }
        if (anySafeRanked && safeProbSum > 1e-6f && safeProbSum < 0.999f)
        {
            for (int j = 0; j < ranked.Count; j++)
            {
                if (ranked[j].Prob > 0f)
                    ranked[j] = ranked[j] with { Prob = ranked[j].Prob / safeProbSum };
            }
        }
        ranked.Sort((a, b) => b.Score.CompareTo(a.Score));
        string topDesc = ranked.Count > 0 ? $"{ranked[0].Label} ({ranked[0].Prob:P0})" : E2Ev3Loc.T("事件", "Event");
        string evTitle = E2Ev3Loc.EventName(evRoom.CanonicalEvent);
        string evTag = isAncient
            ? (string.IsNullOrEmpty(evTitle) ? E2Ev3Loc.T("先古之民", "Ancient") : E2Ev3Loc.T($"先古之民: {evTitle}", $"Ancient: {evTitle}"))
            : (string.IsNullOrEmpty(evTitle) ? E2Ev3Loc.T("事件", "Event") : E2Ev3Loc.T($"事件: {evTitle}", $"Event: {evTitle}"));
        return new AdviceResult(evTag, vWin, $"{E2Ev3Loc.T("推荐", "Best")}: {topDesc} | {E2Ev3Loc.T("胜率", "Win")}={vWin:P1}", ranked);
    }

    static void FillEventOptions(
        RunState s, Player me, EventRoom evRoom, bool isAncient, ref LiveRunSyncState r,
        out int[] evGiveRelics, out string[] optLabels, out bool[] willKill, out List<EventOption> optList)
    {
        EventModel? localEv = null;
        try { localEv = RunManager.Instance?.EventSynchronizer?.GetEventForPlayer(me); } catch { }
        if (localEv == null && (s.Players.Count <= 1 || MegaCrit.Sts2.Core.Context.LocalContext.IsMe(me)))
        {
            try { localEv = RunManager.Instance?.EventSynchronizer?.GetEventForPlayer(me) ?? RunManager.Instance?.EventSynchronizer?.GetLocalEvent(); } catch { }
            localEv ??= evRoom.LocalMutableEvent;
        }
        string evEntry = (evRoom.CanonicalEvent?.Id.Entry ?? "").ToUpperInvariant();
        if (EventIds.TryGetValue(evEntry, out int evId)) r.cur_event_id = evId;

        optList = (localEv?.CurrentOptions ?? Array.Empty<EventOption>()).Take(6).ToList();
        int nopt = optList.Count;
        r.num_event_opts = nopt;

        evGiveRelics = new int[3];
        if (r.cur_event_id == 49 && localEv is RelicTrader rtEv &&
            RelicTraderOwnedField?.GetValue(rtEv) is IReadOnlyList<RelicModel> rtOwned)
        {
            for (int ri = 0; ri < 3 && ri < rtOwned.Count; ri++) evGiveRelics[ri] = RelicIdOf(rtOwned[ri]);
        }

        optLabels = new string[nopt];
        willKill = new bool[nopt];
        for (int i = 0; i < nopt; i++)
        {
            var ev = optList[i];
            r.ev_enabled[i] = !ev.IsLocked ? (byte)1 : (byte)0;
            r.ev_effect_kind[i] = 1;
            try { willKill[i] = ev.WillKillPlayer != null && ev.WillKillPlayer(me); } catch { }

            string titlePlain = "";
            try { titlePlain = Regex.Replace(ev.Title?.GetFormattedText() ?? "", @"\[[^\]]+\]", "").Trim(); } catch { }
            optLabels[i] = string.IsNullOrEmpty(titlePlain) ? E2Ev3Loc.T($"选项 {i + 1}", $"Option {i + 1}") : $"[{i + 1}] {titlePlain}";

            if (ev.IsProceed) { r.ev_effect_kind[i] = 0; continue; }

            int rid = RelicIdOf(ev.Relic);
            if (rid == 0)
            {
                string? fallbackRel = ev.TextKey switch
                {
                    "THERMAE_NONUPEIPE.pages.INITIAL.options.THERMAL_BATHS" => "BATH_TOWEL",
                    "THERMAE_NONUPEIPE.pages.INITIAL.options.PRIVATE_OASIS" => "BATH_ROBES",
                    _ => null,
                };
                if (fallbackRel != null && E2Ev3Ids.Relics.TryGetValue(fallbackRel, out int frid)) rid = frid;
            }
            if (rid > 0)
            {
                r.ev_relic_ids[i] = rid;
                r.ev_effect_kind[i] = 2;
                // Orobas SeaGlass: encode the rolled character pool ID into ev_param[i] BEFORE skipping Ancient parsing!
                if (ev.Relic is MegaCrit.Sts2.Core.Models.Relics.SeaGlass sgRel && sgRel.CharacterId?.Entry is string sgChar)
                {
                    string uChar = sgChar.ToUpperInvariant();
                    r.ev_param[i] = (byte)(uChar.Contains("SILENT") ? 1 : uChar.Contains("FOOL") ? 2 : uChar.Contains("NECRO") ? 3 : uChar.Contains("REGENT") ? 4 : uChar.Contains("DEFECT") ? 5 : 0);
                }
                if (isAncient) continue;
            }

            try
            {
                if (ev.HoverTips != null)
                {
                    int lastHoverRid = 0;
                    foreach (var tip in ev.HoverTips)
                    {
                        if (tip is MegaCrit.Sts2.Core.HoverTips.CardHoverTip ct && ct.Card is CardModel ccm)
                        {
                            int hcid = CardIdOf(ccm);
                            if (ccm.Type == CardType.Curse) r.ev_curse_ids[i] = hcid;
                            else if (r.ev_card_ids[i] == 0) r.ev_card_ids[i] = hcid;
                        }
                        else if (tip is MegaCrit.Sts2.Core.HoverTips.HoverTip ht)
                        {
                            if (ht.CanonicalModel is RelicModel rm)
                            {
                                int hrid = RelicIdOf(rm);
                                if (hrid > 0)
                                {
                                    if ((r.cur_event_id == 39 || r.cur_event_id == 49) && i < 3 && evGiveRelics[i] == 0)
                                        evGiveRelics[i] = hrid;
                                    lastHoverRid = hrid;
                                    if (r.cur_event_id != 39 && r.cur_event_id != 49 && r.ev_relic_ids[i] == 0)
                                    { r.ev_relic_ids[i] = hrid; r.ev_effect_kind[i] = 2; }
                                }
                            }
                            else if (ht.CanonicalModel is CardModel cm)
                            {
                                int hcid = CardIdOf(cm);
                                if (cm.Type == CardType.Curse) r.ev_curse_ids[i] = hcid;
                                else if (r.ev_card_ids[i] == 0) r.ev_card_ids[i] = hcid;
                            }
                            else if (ht.CanonicalModel is EnchantmentModel em && r.ev_ench_id[i] == 0 &&
                                     E2Ev3Ids.Enchants.TryGetValue(em.Id.Entry, out int heid))
                            {
                                r.ev_ench_id[i] = (byte)heid;
                                r.ev_ench_amt[i] = (byte)Math.Clamp(Math.Max(1, em.Amount), 1, 255);
                                if (r.ev_relic_ids[i] == 0) r.ev_effect_kind[i] = 7;
                            }
                        }
                    }
                    if (r.cur_event_id == 49 && lastHoverRid > 0 && r.ev_relic_ids[i] == 0)
                    { r.ev_relic_ids[i] = lastHoverRid; r.ev_effect_kind[i] = 2; }
                }

                string tk = (ev.TextKey ?? "").ToUpperInvariant();
                var origVarKeys = new HashSet<string>(ev.Description.Variables.Keys);
                string plain = "";
                string engTitlePlain = titlePlain;
                try
                {
                    if (localEv != null)
                    {
                        localEv.DynamicVars.AddTo(ev.Description);
                        if (ev.Title != null) localEv.DynamicVars.AddTo(ev.Title);
                    }
                    // Always parse English text (even on Chinese Steam clients!) so regexes match 100%,
                    // while keeping optLabels[i] in the player's local display language.
                    plain = Regex.Replace(FormatEnglishText(ev.Description), @"\[[^\]]+\]", "");
                    if (ev.Title != null)
                    {
                        engTitlePlain = Regex.Replace(FormatEnglishText(ev.Title), @"\[[^\]]+\]", "").Trim();
                        string locTitle = Regex.Replace(ev.Title.GetFormattedText() ?? "", @"\[[^\]]+\]", "").Trim();
                        if (!string.IsNullOrEmpty(locTitle)) optLabels[i] = $"[{i + 1}] {locTitle}";
                    }
                }
                catch { }
                string fullPlain = string.IsNullOrWhiteSpace(engTitlePlain) ? plain : $"{engTitlePlain}. {plain}";
                string plainUp = fullPlain.ToUpperInvariant();

                var mMaxGain = Regex.Match(fullPlain, @"(?:Gain|Increase|Raise)[^.\n]*?(\d+)\s+Max\s+HP", RegexOptions.IgnoreCase);
                if (mMaxGain.Success) r.ev_max_hp_delta[i] = int.Parse(mMaxGain.Groups[1].Value);
                var mMaxLose = Regex.Match(fullPlain, @"(?:Lose|Decrease)[^.\n]*?(\d+)\s+Max\s+HP", RegexOptions.IgnoreCase);
                if (mMaxLose.Success) r.ev_max_hp_delta[i] = -int.Parse(mMaxLose.Groups[1].Value);
                var mHeal = Regex.Match(fullPlain, @"Heal\s+(\d+)\s+HP", RegexOptions.IgnoreCase);
                if (mHeal.Success) r.ev_hp_delta[i] = int.Parse(mHeal.Groups[1].Value);
                else if (plainUp.Contains("HEAL TO FULL") || plainUp.Contains("HEAL ALL")) r.ev_hp_delta[i] = me.Creature.MaxHp - me.Creature.CurrentHp;
                var mHpLose = Regex.Match(fullPlain, @"(?:Lose|Take)\s+(\d+)\s+(?:HP|damage)", RegexOptions.IgnoreCase);
                if (mHpLose.Success) r.ev_hp_delta[i] = -int.Parse(mHpLose.Groups[1].Value);
                var mGoldGain = Regex.Match(fullPlain, @"(?:Gain|Obtain)\s+(\d+)\s+Gold", RegexOptions.IgnoreCase);
                if (mGoldGain.Success) r.ev_gold_delta[i] = int.Parse(mGoldGain.Groups[1].Value);
                var mGoldLose = Regex.Match(fullPlain, @"(?:Lose|Pay|Spend|Give)\s+(\d+)\s+Gold", RegexOptions.IgnoreCase);
                if (mGoldLose.Success) r.ev_gold_delta[i] = -int.Parse(mGoldLose.Groups[1].Value);
                else if (Regex.IsMatch(fullPlain, @"Lose\s+ALL\s+(?:of\s+)?(?:your\s+)?Gold", RegexOptions.IgnoreCase)) r.ev_gold_delta[i] = -me.Gold;

                bool hasAnyStatDelta = r.ev_hp_delta[i] != 0 || r.ev_max_hp_delta[i] != 0 || r.ev_gold_delta[i] != 0;
                bool hasAnyRewardObj = r.ev_card_ids[i] > 0 || r.ev_relic_ids[i] > 0 || r.ev_curse_ids[i] > 0 || r.ev_ench_id[i] > 0;
                bool handledSpecialEv = false;

                if (r.cur_event_id == 8)
                {
                    // Exact sts2.dll TabletOfTruth (id=8): Decipher (-3/-6/-12/-24/-(MaxHP-1) MaxHP + random/all upgrade) vs Smash (+20 HP) / Give Up (Leave)
                    if (tk.Contains("GIVE_UP") || tk.Contains("LEAVE") || ev.IsProceed)
                    {
                        r.ev_effect_kind[i] = 0; // EVFX_LEAVE
                        r.ev_hp_delta[i] = 0;
                        r.ev_max_hp_delta[i] = 0;
                        r.ev_param[i] = 0;
                    }
                    else if (tk.Contains("SMASH"))
                    {
                        r.ev_effect_kind[i] = 1; // EVFX_STAT_TRADE
                        r.ev_hp_delta[i] = r.ev_hp_delta[i] > 0 ? r.ev_hp_delta[i] : 20;
                        r.ev_max_hp_delta[i] = 0;
                        r.ev_param[i] = 0;
                    }
                    else
                    {
                        int dc = (localEv is TabletOfTruth totEv && TabletOfTruthDecipherField?.GetValue(totEv) is int dVal) ? dVal : 0;
                        int loss = dc switch
                        {
                            0 => -3,
                            1 => -6,
                            2 => -12,
                            3 => -24,
                            _ => -Math.Max(1, me.Creature.MaxHp - 1),
                        };
                        r.ev_effect_kind[i] = 11; // EVFX_UPGRADE_RAND2
                        r.ev_hp_delta[i] = 0;
                        r.ev_max_hp_delta[i] = loss;
                        r.ev_param[i] = (byte)(dc >= 4 ? 64 : 1);
                    }
                    handledSpecialEv = true;
                }
                else if (r.cur_event_id == 22 && (r.ev_card_ids[i] > 0 || plainUp.Contains("STRIKE") || plainUp.Contains("DEFEND")))
                { r.ev_effect_kind[i] = 12; r.ev_param[i] = (byte)i; handledSpecialEv = true; }
                else if (r.cur_event_id == 31)
                { r.ev_effect_kind[i] = 13; r.ev_param[i] = (byte)(r.ev_curse_ids[i] > 0 || tk.Contains("SHATTER") ? 1 : 0); handledSpecialEv = true; }
                else if (r.cur_event_id == 12 && r.ev_card_ids[i] > 0)
                { r.ev_effect_kind[i] = 15; r.ev_param[i] = 1; handledSpecialEv = true; }
                else if (r.cur_event_id == 26)
                { r.ev_effect_kind[i] = 8; r.ev_param[i] = 0; handledSpecialEv = true; }
                else if (r.cur_event_id == 32)
                { r.ev_effect_kind[i] = 2; r.ev_param[i] = (byte)(r.ev_relic_ids[i] > 0 ? 0 : 1); handledSpecialEv = true; }
                else if (r.cur_event_id == 35)
                {
                    // Exact parity with run_engine.hpp case 35 (Trial verdicts, 100% language-independent via TextKey!)
                    if (tk.Contains("MERCHANT") && tk.Contains("GUILTY"))
                    { r.ev_effect_kind[i] = 2; r.ev_param[i] = 2; r.ev_curse_ids[i] = 500; handledSpecialEv = true; }
                    else if (tk.Contains("MERCHANT") && tk.Contains("INNOCENT"))
                    { r.ev_effect_kind[i] = 3; r.ev_param[i] = 2; r.ev_curse_ids[i] = 540; handledSpecialEv = true; }
                    else if (tk.Contains("NOBLE") && tk.Contains("GUILTY"))
                    { r.ev_effect_kind[i] = 1; r.ev_gold_delta[i] = 300; r.ev_curse_ids[i] = 500; handledSpecialEv = true; }
                    else if (tk.Contains("NOBLE") && tk.Contains("INNOCENT"))
                    { r.ev_effect_kind[i] = 1; r.ev_hp_delta[i] = 10; r.ev_curse_ids[i] = 0; handledSpecialEv = true; }
                    else if (tk.Contains("NONDESCRIPT") && tk.Contains("GUILTY"))
                    { r.ev_effect_kind[i] = 8; r.ev_param[i] = 2; r.ev_curse_ids[i] = 196; handledSpecialEv = true; }
                    else if (tk.Contains("NONDESCRIPT") && tk.Contains("INNOCENT"))
                    { r.ev_effect_kind[i] = 5; r.ev_param[i] = 2; r.ev_curse_ids[i] = 196; handledSpecialEv = true; }
                }
                else if (r.cur_event_id == 37)
                {
                    if (r.ev_relic_ids[i] > 0) { r.ev_effect_kind[i] = 2; r.ev_param[i] = 0; }
                    else if (tk.Contains("RANDOM")) { r.ev_effect_kind[i] = 2; r.ev_param[i] = 1; }
                    else if (tk.Contains("TAKE_SOME_TIME") || r.ev_hp_delta[i] == -5) { r.ev_effect_kind[i] = 1; r.ev_param[i] = 2; }
                    else if (tk.Contains("EXAMINE") || r.ev_hp_delta[i] == -15) { r.ev_effect_kind[i] = 1; r.ev_param[i] = 3; }
                    handledSpecialEv = true;
                }
                else if (r.cur_event_id == 38 && (r.ev_relic_ids[i] > 0 || tk.Contains("TAKE")))
                { r.ev_effect_kind[i] = 2; r.ev_curse_ids[i] = 0; r.ev_param[i] = 1; handledSpecialEv = true; }
                else if (r.cur_event_id == 39 && tk.Contains("POTION"))
                { r.ev_effect_kind[i] = 14; r.ev_param[i] = 1; handledSpecialEv = true; }
                else if (r.cur_event_id == 40)
                { if (r.ev_relic_ids[i] > 0 || tk.Contains("SEARCH")) { r.ev_effect_kind[i] = 2; r.ev_param[i] = 0; } else { r.ev_effect_kind[i] = 8; r.ev_param[i] = 2; } handledSpecialEv = true; }
                else if (r.cur_event_id == 13)
                {
                    if (tk.Contains("EXIT") || tk.Contains("LEAVE") || ev.IsProceed)
                    {
                        r.ev_effect_kind[i] = 0;
                        r.ev_param[i] = 0;
                    }
                    else if (r.ev_max_hp_delta[i] > 0 || tk.Contains("IMMERSE") || tk.Contains("LINGER"))
                    {
                        r.ev_effect_kind[i] = 1;
                        r.ev_param[i] = 1;
                        if (r.ev_max_hp_delta[i] == 0) r.ev_max_hp_delta[i] = 2;
                        if (r.ev_hp_delta[i] == 0 && localEv is AbyssalBaths abEv && AbyssalBathsLingerField?.GetValue(abEv) is int nLing)
                            r.ev_hp_delta[i] = -(3 + Math.Max(0, nLing));
                    }
                    else
                    {
                        r.ev_effect_kind[i] = 1;
                        r.ev_param[i] = 0;
                        if (r.ev_hp_delta[i] == 0) r.ev_hp_delta[i] = 10;
                    }
                    handledSpecialEv = true;
                }
                else if (r.cur_event_id == 42)
                {
                    // Exact parity with run_engine.hpp case 42 (SlipperyBridge):
                    // opt 0 (Overcome): effect_kind=1, card_id=loseCard, param=deck index `pick` (CRITICAL: param=0 biases policy toward Starter Strike!)
                    // opt 1 (HoldOn):   effect_kind=1, hp_delta=-CurrentHpLoss, card_id=0, param=1
                    r.ev_effect_kind[i] = 1;
                    var sbEv = localEv as SlipperyBridge;
                    if (tk.Contains("HOLD_ON") || r.ev_hp_delta[i] < 0)
                    {
                        r.ev_card_ids[i] = 0;
                        r.ev_param[i] = 1;
                        if (sbEv != null && SlipperyBridgeHpLossProp?.GetValue(sbEv) is int sbLoss && sbLoss > 0)
                            r.ev_hp_delta[i] = -sbLoss;
                        else if (r.ev_hp_delta[i] == 0)
                            r.ev_hp_delta[i] = -3;
                    }
                    else
                    {
                        var loseCard = sbEv != null ? SlipperyBridgeCardField?.GetValue(sbEv) as CardModel : null;
                        if (loseCard != null)
                        {
                            int lcid = CardIdOf(loseCard);
                            if (lcid > 0) r.ev_card_ids[i] = lcid;
                        }
                        int targetCid = r.ev_card_ids[i];
                        int pick = -1;
                        var deckCards = me.Deck.Cards;
                        int dLim = Math.Min(64, deckCards.Count);
                        if (loseCard != null)
                        {
                            for (int dk = 0; dk < dLim; dk++)
                                if (ReferenceEquals(deckCards[dk], loseCard)) { pick = dk; break; }
                        }
                        if (pick < 0 && targetCid > 0)
                        {
                            for (int dk = dLim - 1; dk >= 0; dk--)
                                if (CardIdOf(deckCards[dk]) == targetCid) { pick = dk; break; }
                        }
                        if (pick >= 0) r.ev_param[i] = (byte)Math.Clamp(pick, 0, 63);
                    }
                    handledSpecialEv = true;
                }
                else if (r.cur_event_id == 43)
                { if (tk.Contains("LIFT") || r.ev_max_hp_delta[i] > 0) { r.ev_effect_kind[i] = 14; r.ev_param[i] = 0; } else { r.ev_effect_kind[i] = 7; r.ev_ench_id[i] = 22; r.ev_ench_amt[i] = 8; r.ev_param[i] = 1; } handledSpecialEv = true; }
                else if (r.cur_event_id == 45)
                {
                    r.ev_card_ids[i] = 0;
                    if (tk.Contains("BONE_TEA") || r.ev_gold_delta[i] == -50) { r.ev_effect_kind[i] = 2; r.ev_relic_ids[i] = 28; r.ev_param[i] = 0; }
                    else if (tk.Contains("EMBER_TEA") || r.ev_gold_delta[i] == -150) { r.ev_effect_kind[i] = 2; r.ev_relic_ids[i] = 79; r.ev_param[i] = 0; }
                    else { r.ev_effect_kind[i] = 1; r.ev_relic_ids[i] = 0; r.ev_param[i] = 1; }
                    handledSpecialEv = true;
                }
                else if (r.cur_event_id == 46)
                { if (r.ev_card_ids[i] > 0 || tk.Contains("NAB")) { r.ev_effect_kind[i] = 8; r.ev_param[i] = 0; } else { r.ev_effect_kind[i] = 9; r.ev_param[i] = 1; } handledSpecialEv = true; }
                else if (r.cur_event_id == 48 && (tk.Contains("LEAVE") || r.ev_gold_delta[i] == -300))
                { r.ev_effect_kind[i] = 1; r.ev_relic_ids[i] = 0; r.ev_param[i] = (byte)(r.ev_gold_delta[i] == -300 ? 3 : 1); handledSpecialEv = true; }
                else if (r.cur_event_id == 50 && r.ev_relic_ids[i] > 0)
                { r.ev_effect_kind[i] = 2; r.ev_hp_delta[i] = 0; r.ev_max_hp_delta[i] = 0; r.ev_param[i] = 0; handledSpecialEv = true; }
                else if (r.cur_event_id == 52 && (tk.Contains("TAKE_THEM") || tk.Contains("FIGHT") || plainUp.Contains("FIGHT")))
                { r.ev_effect_kind[i] = 10; r.ev_param[i] = 2; handledSpecialEv = true; }
                else if (r.cur_event_id == 54)
                {
                    r.ev_effect_kind[i] = 8;
                    int oi = plainUp.IndexOf("OBTAIN", StringComparison.Ordinal);
                    string rhs = oi >= 0 ? plainUp.Substring(oi) : plainUp;
                    r.ev_param[i] = (byte)(rhs.Contains("RARE") ? 4 : (rhs.Contains("UNCOMMON") ? 3 : 2));
                    handledSpecialEv = true;
                }
                else if (r.cur_event_id == 55)
                {
                    r.ev_effect_kind[i] = 10;
                    if (tk.Contains("SETTING_1") || plainUp.Contains("75 HP")) r.ev_param[i] = 3;
                    else if (tk.Contains("SETTING_2") || plainUp.Contains("150 HP")) r.ev_param[i] = 4;
                    else if (tk.Contains("SETTING_3") || plainUp.Contains("300 HP")) r.ev_param[i] = 5;
                    else r.ev_param[i] = (byte)(3 + Math.Clamp(i, 0, 2));
                    handledSpecialEv = true;
                }
                else if (r.cur_event_id == 2)
                {
                    // Exact parity with run_engine.hpp case 2 (DenseVegetation): TrudgeOn (-8 HP + gold) vs Rest (RestHeal + Monster combat!)
                    if (tk.Contains(".REST") || tk.Contains("FIGHT"))
                    {
                        r.ev_effect_kind[i] = 10; // EVFX_EVENT_COMBAT
                        r.ev_param[i] = 1;
                        if (r.ev_hp_delta[i] == 0 && tk.Contains(".REST"))
                        {
                            int restH = (int)Math.Floor(me.Creature.MaxHp * 0.30);
                            if (me.Relics.Any(rl => !rl.IsMelted && rl.Id.Entry == "REGAL_PILLOW")) restH += 15;
                            r.ev_hp_delta[i] = restH;
                        }
                    }
                    else
                    {
                        r.ev_effect_kind[i] = 1;
                        r.ev_param[i] = 0;
                    }
                    handledSpecialEv = true;
                }
                else if (r.cur_event_id == 15)
                {
                    // Exact parity with run_engine.hpp case 15 (EndlessConveyor): read live _currentDish.id directly!
                    if (tk.Contains("LEAVE") || ev.IsProceed)
                    {
                        r.ev_effect_kind[i] = 0;
                        r.ev_param[i] = 0;
                    }
                    else if (tk.Contains("OBSERVE_CHEF"))
                    {
                        r.ev_effect_kind[i] = 11; // EVFX_UPGRADE_RAND2
                        r.ev_param[i] = 1;
                    }
                    else
                    {
                        string dishId = "";
                        try
                        {
                            if (localEv is EndlessConveyor ecEv && EndlessConveyorDishField?.GetValue(ecEv) is object dishObj)
                                dishId = (dishObj.GetType().GetProperty("id", ALL_BF)?.GetValue(dishObj) as string ?? "").ToUpperInvariant();
                        }
                        catch { }
                        switch (dishId)
                        {
                            case "CAVIAR": r.ev_effect_kind[i] = 1; r.ev_max_hp_delta[i] = 4; r.ev_gold_delta[i] = -40; r.ev_param[i] = 1; break;
                            case "SPICY_SNAPPY": r.ev_effect_kind[i] = 11; r.ev_gold_delta[i] = -40; r.ev_param[i] = 1; break;
                            case "JELLY_LIVER": r.ev_effect_kind[i] = 5; r.ev_gold_delta[i] = -40; r.ev_param[i] = 1; break;
                            case "FRIED_EEL": r.ev_effect_kind[i] = 8; r.ev_card_ids[i] = 0; r.ev_gold_delta[i] = -40; r.ev_param[i] = 1; break;
                            case "SUSPICIOUS_CONDIMENT": r.ev_effect_kind[i] = 9; r.ev_gold_delta[i] = -40; r.ev_param[i] = 1; break;
                            case "CLAM_ROLL": r.ev_effect_kind[i] = 1; r.ev_hp_delta[i] = 10; r.ev_gold_delta[i] = -40; r.ev_param[i] = 6; break;
                            case "GOLDEN_FYSH": r.ev_effect_kind[i] = 1; r.ev_gold_delta[i] = 75; r.ev_param[i] = 7; break;
                            case "SEAPUNK_SALAD": r.ev_effect_kind[i] = 8; r.ev_card_ids[i] = E2Ev3Ids.Cards.GetValueOrDefault("FEEDING_FRENZY", 0); r.ev_gold_delta[i] = -40; r.ev_param[i] = 1; break;
                            default: r.ev_effect_kind[i] = 1; r.ev_max_hp_delta[i] = 4; r.ev_gold_delta[i] = -40; r.ev_param[i] = 1; break;
                        }
                    }
                    handledSpecialEv = true;
                }
                else if (r.cur_event_id == 21)
                {
                    // Exact parity with run_engine.hpp case 21 (v0.115.0 WuppyInTrouble): HelpImmediately (Wuppy 60HP + Injury) vs BeCautious (-5% HP + Wuppy 30HP) vs Ignore (OOC potion)
                    if (tk.Contains("HELP_IMMEDIATELY"))
                    {
                        r.ev_effect_kind[i] = 2; // EVFX_GAIN_RELIC
                        r.ev_relic_ids[i] = E2Ev3Ids.Relics.GetValueOrDefault("WUPPY", 315);
                        r.ev_hp_delta[i] = 0;
                        r.ev_max_hp_delta[i] = 0;
                        r.ev_curse_ids[i] = E2Ev3Ids.Cards.GetValueOrDefault("INJURY", 334);
                        r.ev_param[i] = 60;
                    }
                    else if (tk.Contains("BE_CAUTIOUS"))
                    {
                        r.ev_effect_kind[i] = 2; // EVFX_GAIN_RELIC
                        r.ev_relic_ids[i] = E2Ev3Ids.Relics.GetValueOrDefault("WUPPY", 315);
                        r.ev_hp_delta[i] = -(me.Creature.CurrentHp / 20);
                        r.ev_max_hp_delta[i] = 0;
                        r.ev_curse_ids[i] = 0;
                        r.ev_param[i] = 30;
                    }
                    else
                    {
                        r.ev_effect_kind[i] = 9; // EVFX_GAIN_POTION
                        r.ev_relic_ids[i] = 0;
                        r.ev_hp_delta[i] = 0;
                        r.ev_max_hp_delta[i] = 0;
                        r.ev_param[i] = 1;
                    }
                    handledSpecialEv = true;
                }
                else if (r.cur_event_id == 34)
                {
                    // Exact parity with run_engine.hpp case 34 (TinkerTime): EVFX_TINKER_STEP (16), card=MAD_SCIENCE, param=type(1..3), ench_amt->sub_param=rider(0 or 1..9)
                    int msCid = E2Ev3Ids.Cards.GetValueOrDefault("MAD_SCIENCE", 0);
                    r.ev_effect_kind[i] = 16;
                    r.ev_card_ids[i] = msCid;
                    r.ev_ench_id[i] = 0;
                    r.ev_ench_amt[i] = 0;
                    if (tk.EndsWith(".ATTACK", StringComparison.Ordinal)) r.ev_param[i] = 1;
                    else if (tk.EndsWith(".SKILL", StringComparison.Ordinal)) r.ev_param[i] = 2;
                    else if (tk.EndsWith(".POWER", StringComparison.Ordinal)) r.ev_param[i] = 3;
                    else
                    {
                        int mtype = 0, rider = 0;
                        if (ev.HoverTips != null)
                        {
                            foreach (var tip in ev.HoverTips)
                            {
                                if (tip is MegaCrit.Sts2.Core.HoverTips.CardHoverTip ct && ct.Card is MegaCrit.Sts2.Core.Models.Cards.MadScience ms)
                                {
                                    mtype = ms.TinkerTimeType switch { CardType.Attack => 1, CardType.Skill => 2, CardType.Power => 3, _ => 1 };
                                    rider = ms.TinkerTimeRider switch
                                    {
                                        MegaCrit.Sts2.Core.Models.Events.TinkerTime.RiderEffect.Sapping => 1,
                                        MegaCrit.Sts2.Core.Models.Events.TinkerTime.RiderEffect.Violence => 2,
                                        MegaCrit.Sts2.Core.Models.Events.TinkerTime.RiderEffect.Choking => 3,
                                        MegaCrit.Sts2.Core.Models.Events.TinkerTime.RiderEffect.Energized => 4,
                                        MegaCrit.Sts2.Core.Models.Events.TinkerTime.RiderEffect.Wisdom => 5,
                                        MegaCrit.Sts2.Core.Models.Events.TinkerTime.RiderEffect.Chaos => 6,
                                        MegaCrit.Sts2.Core.Models.Events.TinkerTime.RiderEffect.Expertise => 7,
                                        MegaCrit.Sts2.Core.Models.Events.TinkerTime.RiderEffect.Curious => 8,
                                        MegaCrit.Sts2.Core.Models.Events.TinkerTime.RiderEffect.Improvement => 9,
                                        _ => 0,
                                    };
                                    break;
                                }
                            }
                        }
                        if (mtype == 0 && localEv is MegaCrit.Sts2.Core.Models.Events.TinkerTime ttEv && TinkerTimeTypeField?.GetValue(ttEv) is CardType ct2)
                            mtype = ct2 switch { CardType.Attack => 1, CardType.Skill => 2, CardType.Power => 3, _ => 1 };
                        if (rider == 0)
                        {
                            if (tk.Contains("SAPPING")) rider = 1;
                            else if (tk.Contains("VIOLENCE")) rider = 2;
                            else if (tk.Contains("CHOKING")) rider = 3;
                            else if (tk.Contains("ENERGIZED")) rider = 4;
                            else if (tk.Contains("WISDOM")) rider = 5;
                            else if (tk.Contains("CHAOS")) rider = 6;
                            else if (tk.Contains("EXPERTISE")) rider = 7;
                            else if (tk.Contains("CURIOUS")) rider = 8;
                            else if (tk.Contains("IMPROVEMENT")) rider = 9;
                        }
                        r.ev_param[i] = (byte)Math.Clamp(mtype > 0 ? mtype : 1, 1, 3);
                        r.ev_ench_amt[i] = (byte)Math.Clamp(rider, 0, 9); // decoded to sub_param in live_sync_c_api.cpp
                    }
                    handledSpecialEv = true;
                }
                else if (r.cur_event_id == 53)
                {
                    // Exact parity with run_engine.hpp case 53 (WaterfallOfObviousSecrets)
                    if (tk.Contains("BE_NICE"))
                    { r.ev_effect_kind[i] = 8; r.ev_card_ids[i] = E2Ev3Ids.Cards.GetValueOrDefault("DINGY_DAGGER", 0); r.ev_param[i] = 0; handledSpecialEv = true; }
                    else if (tk.Contains("BEAT_UP"))
                    { r.ev_effect_kind[i] = 2; r.ev_relic_ids[i] = 0; r.ev_curse_ids[i] = E2Ev3Ids.Cards.GetValueOrDefault("GUILTY", 0); r.ev_param[i] = 1; handledSpecialEv = true; }
                    else if (tk.Contains("NEGOTIATE"))
                    { r.ev_effect_kind[i] = 8; r.ev_card_ids[i] = 0; if (r.ev_gold_delta[i] == 0) r.ev_gold_delta[i] = -70; r.ev_param[i] = 1; handledSpecialEv = true; }
                }
                else if (r.cur_event_id == 56)
                {
                    r.ev_effect_kind[i] = 1;
                    if (r.ev_curse_ids[i] > 0 || tk.Contains("DEBT") || plainUp.Contains("DEBT")) { r.ev_curse_ids[i] = 164; r.ev_param[i] = 6; }
                    else r.ev_param[i] = 3;
                    handledSpecialEv = true;
                }
                else if (r.cur_event_id == 58)
                {
                    // Exact parity with run_engine.hpp case 58 (TheLanternKey): Return (+100g) vs Keep (Fight MysteriousKnight -> LanternKey)
                    if (tk.Contains("RETURN"))
                    { r.ev_effect_kind[i] = 1; r.ev_gold_delta[i] = 100; r.ev_card_ids[i] = 0; r.ev_param[i] = 0; }
                    else
                    { r.ev_effect_kind[i] = 10; r.ev_card_ids[i] = E2Ev3Ids.Cards.GetValueOrDefault("LANTERN_KEY", 0); r.ev_param[i] = 7; }
                    handledSpecialEv = true;
                }
                else if (r.cur_event_id == 59)
                {
                    // Exact parity with run_engine.hpp case 59 (WarHistorianRepy): Cage (HistoryCourse) vs Chest (2 Potions + 2 Relics, param=2, sub_param=10)
                    if (tk.Contains("CAGE"))
                    { r.ev_effect_kind[i] = 2; r.ev_relic_ids[i] = E2Ev3Ids.Relics.GetValueOrDefault("HISTORY_COURSE", 0); r.ev_param[i] = 0; }
                    else
                    { r.ev_effect_kind[i] = 1; r.ev_relic_ids[i] = 0; r.ev_param[i] = 2; }
                    handledSpecialEv = true;
                }
                else if (r.cur_event_id == 60)
                {
                    // Exact parity with run_engine.hpp case 60 (ThermaeNonupeipe)
                    r.ev_effect_kind[i] = 2;
                    r.ev_param[i] = 0;
                    if (tk.Contains("THERMAL_BATHS"))
                    { r.ev_relic_ids[i] = E2Ev3Ids.Relics.GetValueOrDefault("BATH_TOWEL", 0); if (r.ev_gold_delta[i] == 0) r.ev_gold_delta[i] = -88; }
                    else if (tk.Contains("PRIVATE_OASIS"))
                    { r.ev_relic_ids[i] = E2Ev3Ids.Relics.GetValueOrDefault("BATH_ROBES", 0); r.ev_gold_delta[i] = -me.Gold; }
                    else if (tk.Contains("DRINK"))
                    {
                        if (r.ev_relic_ids[i] == 0 && localEv is MegaCrit.Sts2.Core.Models.Events.ThermaeNonupeipe tnEv && ThermaeDrinkRelicProp?.GetValue(tnEv) is RelicModel dr)
                            r.ev_relic_ids[i] = RelicIdOf(dr);
                        if (r.ev_hp_delta[i] == 0) r.ev_hp_delta[i] = -31;
                        r.ev_curse_ids[i] = E2Ev3Ids.Cards.GetValueOrDefault("GUILTY", 0);
                    }
                    handledSpecialEv = true;
                }
                else if (r.cur_event_id == 62)
                {
                    // Exact parity with run_engine.hpp case 62 & obs_encoder.hpp is_colorful_phil (v0.115.0 ColorfulPhilosophers):
                    // effect_kind=EVFX_STAT_TRADE(1), param=char_id(0..5), sub_param=11 (inferred in live_sync_c_api.cpp).
                    // sts2.dll TextKey = "COLORFUL_PHILOSOPHERS.pages.INITIAL.options." + CardPoolModel.EnergyColorName.ToUpperInvariant()
                    int cpChar = -1;
                    if (tk.Contains("IRONCLAD") || plainUp.Contains("IRONCLAD")) cpChar = 0;
                    else if (tk.Contains("SILENT") || plainUp.Contains("SILENT")) cpChar = 1;
                    else if (tk.Contains("FOOL") || plainUp.Contains("FOOL")) cpChar = 2;
                    else if (tk.Contains("NECRO") || plainUp.Contains("NECRO")) cpChar = 3;
                    else if (tk.Contains("REGENT") || plainUp.Contains("REGENT")) cpChar = 4;
                    else if (tk.Contains("DEFECT") || plainUp.Contains("DEFECT")) cpChar = 5;
                    if (cpChar < 0) cpChar = Math.Clamp(i, 0, 5);
                    r.ev_effect_kind[i] = 1;
                    r.ev_hp_delta[i] = 0;
                    r.ev_max_hp_delta[i] = 0;
                    r.ev_gold_delta[i] = 0;
                    r.ev_relic_ids[i] = 0;
                    r.ev_card_ids[i] = 0;
                    r.ev_curse_ids[i] = 0;
                    r.ev_param[i] = (byte)cpChar;
                    handledSpecialEv = true;
                }

                if (!handledSpecialEv)
                {
                    if ((tk.Contains("LEAVE") || tk.Contains("GIVE_UP") || tk.Contains("IGNORE") || tk.Contains("SKIP") || tk.Contains("PASS") || tk.Contains("NOTHING") || tk.Contains("REFUSE") || plainUp.Contains("NOTHING HAPPENS") || plainUp.Contains("AND LEAVE")) && !hasAnyStatDelta && !hasAnyRewardObj)
                        r.ev_effect_kind[i] = 0;
                    else if (tk.Contains("FIGHT") || tk.Contains("BATTLE") || tk.Contains("SETTING_") || plainUp.Contains("FIGHT")) r.ev_effect_kind[i] = 10;
                    else if (Regex.IsMatch(fullPlain, @"(?:Obtain|Gain)\s+(?:a|\d+)\s+random\s+(?:\w+\s+)?Relic", RegexOptions.IgnoreCase)) r.ev_effect_kind[i] = 2;
                    else if (plainUp.Contains("UPGRADE ALL OF YOUR CARDS")) { r.ev_effect_kind[i] = 11; r.ev_param[i] = 20; }
                    else if (plainUp.Contains("UPGRADE A RANDOM") || plainUp.Contains("UPGRADE 2 RANDOM")) r.ev_effect_kind[i] = 11;
                    else if (tk.Contains("UPGRADE") || tk.Contains("SMITH") || Regex.IsMatch(plain, @"\bUpgrade\b", RegexOptions.IgnoreCase)) r.ev_effect_kind[i] = 3;
                    else if (tk.Contains("REMOVE") || tk.Contains("PURGE") || Regex.IsMatch(plain, @"\bRemove\b", RegexOptions.IgnoreCase)) r.ev_effect_kind[i] = 4;
                    else if (tk.Contains("TRANSFORM") || Regex.IsMatch(plain, @"\bTransform\b", RegexOptions.IgnoreCase)) r.ev_effect_kind[i] = 5;
                    else if (tk.Contains("DUPLICATE") || tk.Contains("CLONE") || Regex.IsMatch(plain, @"\bDuplicate\b", RegexOptions.IgnoreCase)) r.ev_effect_kind[i] = 6;
                    else if (tk.Contains("ENCHANT") || Regex.IsMatch(plain, @"\bEnchant\b", RegexOptions.IgnoreCase)) r.ev_effect_kind[i] = 7;
                    else if (Regex.IsMatch(fullPlain, @"\b(?:Lose|Discard|Offer|Give)\b[^.\n]*\bPotion\b", RegexOptions.IgnoreCase)) r.ev_effect_kind[i] = 14;
                    else if (tk.Contains("POTION") || plainUp.Contains("POTION")) r.ev_effect_kind[i] = 9;
                    else if (r.ev_card_ids[i] > 0 && r.ev_relic_ids[i] == 0) r.ev_effect_kind[i] = 8;
                    else if (r.ev_relic_ids[i] == 0 && (plainUp.Contains("CARD") || plainUp.Contains("POWER") || plainUp.Contains("ATTACK") || plainUp.Contains("SKILL")) && (plainUp.Contains("ADD") || plainUp.Contains("CHOOSE") || plainUp.Contains("OBTAIN") || plainUp.Contains("GAIN") || plainUp.Contains("DISCOVER")))
                        r.ev_effect_kind[i] = 8;
                }
                if (!handledSpecialEv && r.ev_param[i] == 0)
                {
                    bool isSpecificObj = (r.ev_effect_kind[i] == 2 && r.ev_relic_ids[i] > 0 && r.cur_event_id != 48 && r.cur_event_id != 49)
                                      || (r.ev_effect_kind[i] == 8 && r.ev_card_ids[i] > 0);
                    if (!isSpecificObj)
                    {
                        var mCnt = Regex.Match(plain, @"(?:Upgrade|Remove|Transform|Duplicate|Enchant|Obtain|Gain|Procure)\s+(?:up to\s+)?(\d+)\s+(?!Gold\b|Max\s+HP\b|HP\b|damage\b)", RegexOptions.IgnoreCase);
                        if (mCnt.Success) r.ev_param[i] = (byte)Math.Clamp(int.Parse(mCnt.Groups[1].Value), 1, 20);
                        else if (r.ev_effect_kind[i] >= 2 && r.ev_effect_kind[i] <= 11) r.ev_param[i] = 1;
                    }
                }
                if (r.ev_effect_kind[i] == 7 && r.ev_ench_id[i] == 0)
                {
                    foreach (var ekv in E2Ev3Ids.Enchants)
                    {
                        string nice = ekv.Key.Replace("_", " ");
                        if (plainUp.Contains(nice))
                        {
                            r.ev_ench_id[i] = (byte)ekv.Value;
                            var mEa = Regex.Match(plain, Regex.Escape(nice) + @"\s+(\d+)", RegexOptions.IgnoreCase);
                            r.ev_ench_amt[i] = (byte)(mEa.Success ? Math.Clamp(int.Parse(mEa.Groups[1].Value), 1, 255) : 1);
                            break;
                        }
                    }
                }
                if (!handledSpecialEv && r.ev_effect_kind[i] != 0 && !hasAnyStatDelta)
                {
                    foreach (var kv in ev.Description.Variables)
                    {
                        if (!origVarKeys.Contains(kv.Key)) continue;
                        string vn = kv.Key.ToUpperInvariant();
                        int val = kv.Value switch
                        {
                            MegaCrit.Sts2.Core.Localization.DynamicVars.DynamicVar dv => dv.IntValue,
                            decimal m => (int)Math.Round((double)m),
                            int iv => iv,
                            _ => 0,
                        };
                        if (val == 0) continue;
                        if (vn.Contains("MAXHP") || vn.Contains("MAX_HP")) r.ev_max_hp_delta[i] = (vn.Contains("LOSS") || vn.Contains("LOSE") || plainUp.Contains("LOSE")) ? -Math.Abs(val) : val;
                        else if (vn.Contains("HEAL")) r.ev_hp_delta[i] = Math.Abs(val);
                        else if (vn.Contains("DAMAGE") || vn.Contains("HPLOSS") || vn.Contains("HP_LOSS") || vn.Contains("LOSEHP")) r.ev_hp_delta[i] = -Math.Abs(val);
                        else if (vn.Contains("GOLD") || vn.Contains("COST")) r.ev_gold_delta[i] = (vn.Contains("COST") || vn.Contains("LOSS") || vn.Contains("PAY") || vn.Contains("SPEND")) ? -Math.Abs(val) : val;
                    }
                }
                if ((r.cur_event_id == 39 || r.cur_event_id == 43) && r.ev_effect_kind[i] == 14)
                {
                    int sacSlot = -1;
                    if (ev.HoverTips != null)
                    {
                        foreach (var tip in ev.HoverTips)
                        {
                            if (tip is MegaCrit.Sts2.Core.HoverTips.HoverTip ht && ht.CanonicalModel is PotionModel pm)
                            {
                                for (int sl = 0; sl < Math.Min(10, me.PotionSlots.Count); sl++)
                                    if (me.PotionSlots[sl]?.Id.Entry == pm.Id.Entry) { sacSlot = sl; break; }
                                if (sacSlot >= 0) break;
                            }
                        }
                    }
                    if (sacSlot < 0)
                    {
                        for (int sl = 0; sl < Math.Min(10, me.PotionSlots.Count); sl++)
                            if (me.PotionSlots[sl] != null) { sacSlot = sl; break; }
                    }
                    if (sacSlot >= 0) r.ev_ench_amt[i] = (byte)sacSlot;
                }
                if (willKill[i])
                {
                    r.ev_hp_delta[i] = -Math.Max(999, me.Creature.CurrentHp);
                    optLabels[i] += E2Ev3Loc.T(" (致命)", " (Fatal)");
                }
            }
            catch { }
        }
    }

    // -------------------------------------------------------------------------
    // Rewards Screen / Treasure Room / CrystalSphere
    // -------------------------------------------------------------------------
    static void AppendActiveRewards(Reward rw, List<Reward> dest)
    {
        if (rw is LinkedRewardSet lrs)
        {
            foreach (var sub in lrs.Rewards)
                AppendActiveRewards(sub, dest);
        }
        else if (!rw.SuccessfullySelected)
        {
            dest.Add(rw);
        }
    }

    static List<Reward> ExtractRemainingRewards(RewardsSet? rset, IReadOnlyList<Reward>? rewardsOverride, NRewardsScreen? rewScreen)
    {
        var list = new List<Reward>();
        if (rewardsOverride != null)
        {
            foreach (var rw in rewardsOverride) AppendActiveRewards(rw, list);
            return list;
        }
        if (rewScreen != null && FRewardsButtons?.GetValue(rewScreen) is System.Collections.IEnumerable btnList)
        {
            var skipped = new HashSet<object>(ReferenceEqualityComparer.Instance);
            if (FRewardsSkippedButtons?.GetValue(rewScreen) is System.Collections.IEnumerable skList)
                foreach (var sk in skList) if (sk != null) skipped.Add(sk);

            bool foundAnyControl = false;
            foreach (var item in btnList)
            {
                if (item == null || skipped.Contains(item)) continue;
                foundAnyControl = true;
                if (item is MegaCrit.Sts2.Core.Nodes.Rewards.NRewardButton rb && rb.Reward != null)
                    AppendActiveRewards(rb.Reward, list);
                else if (item is MegaCrit.Sts2.Core.Nodes.Rewards.NLinkedRewardSet nls && nls.LinkedRewardSet != null)
                    AppendActiveRewards(nls.LinkedRewardSet, list);
            }
            if (foundAnyControl || list.Count > 0)
                return list;
        }
        if (rset?.Rewards != null)
        {
            foreach (var rw in rset.Rewards) AppendActiveRewards(rw, list);
        }
        return list;
    }

    public static AdviceResult EvaluateRewards(
        RunState s, Player me, RewardsSet? rset,
        IReadOnlyList<Reward>? rewardsOverride = null,
        NRewardsScreen? rewScreen = null)
    {
        var rewards = ExtractRemainingRewards(rset, rewardsOverride, rewScreen);
        var ranked = new List<RankedOption>();
        float vWinOut = -1f;
        bool beltFull = !me.HasOpenPotionSlots;
        bool onlyPotionLeft = rewards.Count == 1 && rewards[0] is PotionReward;

        foreach (var rew in rewards)
        {
            if (rew is GoldReward gr)
            {
                ranked.Add(new RankedOption(E2Ev3Loc.T($"领取金币 (+{gr.Amount}金)", $"Take Gold (+{gr.Amount}g)"), 100f, 1.0f, EnvActId: 1000, Reward: rew));
            }
            else if (rew is RelicReward rr && rr.Relic != null)
            {
                LiveRunSyncState r = default;
                FillRunBase(s, me, ref r, 10);
                r.offered_relic_id = RelicIdOf(rr.Relic);
                SyncLiveRun(_rsPtr, s, me, ref r, IntPtr.Zero, IntPtr.Zero);
                EvalMacroRunState(s, me, 10, out int bestAct, out int nc, out float vw);
                vWinOut = vw;
                float takeL = 0f, skipL = 0f;
                for (int k = 0; k < Math.Min(nc, 64); k++)
                {
                    if (_candActs[k] == 119) takeL = _candLogits[k];
                    else if (_candActs[k] == 120) skipL = _candLogits[k];
                }
                bool want = bestAct == 119;
                string verb = want ? E2Ev3Loc.T("领取遗物", "Take Relic") : E2Ev3Loc.T("建议跳过遗物", "Skip Relic");
                ranked.Add(new RankedOption($"{verb}: {E2Ev3Loc.RelicName(rr.Relic)} (Δ={takeL - skipL:+0.00;-0.00})", want ? 50f + (takeL - skipL) : -10f, want ? 0.9f : 0.1f, EnvActId: want ? 119 : 120, IsSkipOrDone: !want, Reward: rew));
            }
            else if (rew is CardReward or SpecialCardReward)
            {
                ranked.Add(new RankedOption(E2Ev3Loc.T("打开选牌奖励", "Open Card Reward"), 40f, 0.8f, EnvActId: 1001, Reward: rew));
            }
            else if (rew.GetType().Name == "CardRemovalReward")
            {
                LiveRunSyncState rRem = default;
                FillRunBase(s, me, ref rRem, 9);
                rRem.deck_sel_purpose = 12; // DSEL_REMOVE_OPT (ForbiddenGrimoire skippable removal)
                rRem.deck_sel_remaining = 1;
                SyncLiveRun(_rsPtr, s, me, ref rRem, IntPtr.Zero, IntPtr.Zero);
                EvalMacroRunState(s, me, 9, out int bestRemAct, out int ncRem, out float vwRem);
                vWinOut = vwRem;
                bool wantRem = bestRemAct != 412;
                float bestRemL = -1e9f, skipRemL = -1e9f;
                for (int k = 0; k < Math.Min(ncRem, 64); k++)
                {
                    if (_candActs[k] == 412) skipRemL = _candLogits[k];
                    else if (_candActs[k] >= 200 && _candActs[k] <= 259 && _candLogits[k] > bestRemL) bestRemL = _candLogits[k];
                }
                float remDelta = (bestRemL > -1e8f && skipRemL > -1e8f) ? (bestRemL - skipRemL) : 0f;
                string remLbl = wantRem
                    ? E2Ev3Loc.T("打开删牌奖励", "Open Card Removal")
                    : E2Ev3Loc.T("跳过删牌奖励", "Skip Card Removal");
                ranked.Add(new RankedOption($"{remLbl} (Δ={remDelta:+0.00;-0.00})", wantRem ? 38f + remDelta : -10f, wantRem ? 0.78f : 0.1f, EnvActId: wantRem ? 1003 : 412, IsSkipOrDone: !wantRem, Reward: rew));
            }
            else if (rew is PotionReward pr && pr.Potion != null)
            {
                LiveRunSyncState r = default;
                FillRunBase(s, me, ref r, 8);
                r.offered_potion_id = PotionIdOf(pr.Potion);
                SyncLiveRun(_rsPtr, s, me, ref r, IntPtr.Zero, IntPtr.Zero);
                EvalMacroRunState(s, me, 8, out int bestAct, out int ncP, out float vw);
                vWinOut = vw;
                string potName = E2Ev3Loc.PotionName(pr.Potion);

                var potCands = new List<(int act, float prob, float logit)>();
                float skipProb = 0f;
                for (int k = 0; k < Math.Min(ncP, 64); k++)
                {
                    int act = _candActs[k];
                    float p = _candProbs[k];
                    float lg = _candLogits[k];
                    if (act == 142) skipProb = p;
                    potCands.Add((act, p, lg));
                }
                potCands.Sort((a, b) => b.prob.CompareTo(a.prob));

                if (beltFull)
                {
                    bool bestIsSkip = bestAct == 142;
                    int shownAlts = 0;
                    for (int ci = 0; ci < potCands.Count; ci++)
                    {
                        var (act, prob, _) = potCands[ci];
                        bool isTop = act == bestAct;
                        bool isDrink = act >= 400 && act <= 404;
                        int repSlot = (act >= 143 && act <= 147) ? (act - 143)
                                    : ((act >= 460 && act <= 469) ? (act - 460) : -1);

                        if (act == 142)
                        {
                            if (isTop)
                            {
                                if (onlyPotionLeft)
                                {
                                    ranked.Add(new RankedOption(
                                        E2Ev3Loc.T($"跳过药水: {potName} (保留现有 · 继续)", $"Skip Potion: {potName} (Keep Current · Proceed)"),
                                        1f + prob, prob, EnvActId: 1002, IsSkipOrDone: true, Reward: null));
                                }
                                else
                                {
                                    ranked.Add(new RankedOption(
                                        E2Ev3Loc.T($"跳过药水: {potName} (药水栏已满)", $"Skip Potion: {potName} (Belt Full)"),
                                        -5f + prob, prob, EnvActId: 142, IsSkipOrDone: true, Reward: rew));
                                }
                            }
                            else if (onlyPotionLeft || prob >= 0.05f)
                            {
                                ranked.Add(new RankedOption(
                                    E2Ev3Loc.T($"跳过药水: {potName}", $"Skip Potion: {potName}"),
                                    -6f + prob, prob, EnvActId: 142, IsSkipOrDone: true, Reward: rew));
                            }
                        }
                        else if (isDrink)
                        {
                            int sl = act - 400;
                            var oldPot = sl < me.PotionSlots.Count ? me.PotionSlots[sl] : null;
                            string oldName = E2Ev3Loc.PotionName(oldPot, sl);
                            if (isTop)
                            {
                                ranked.Add(new RankedOption(
                                    E2Ev3Loc.T($"先喝 槽{sl + 1}({oldName}) → 换取 {potName}", $"Drink Slot {sl + 1} ({oldName}) → Take {potName}"),
                                    35f + prob, prob, EnvActId: 400 + sl, PotionSlot: sl, Reward: rew));
                            }
                            else if (onlyPotionLeft || (prob >= 0.05f && shownAlts < 2))
                            {
                                shownAlts++;
                                ranked.Add(new RankedOption(
                                    E2Ev3Loc.T($"先喝 槽{sl + 1}({oldName}) → 换取 {potName}", $"Drink Slot {sl + 1} ({oldName}) → Take {potName}"),
                                    (bestIsSkip ? -7f : -2f) + prob, prob, EnvActId: 400 + sl, PotionSlot: sl, Reward: rew));
                            }
                        }
                        else if (repSlot >= 0)
                        {
                            var oldPot = repSlot < me.PotionSlots.Count ? me.PotionSlots[repSlot] : null;
                            string oldName = E2Ev3Loc.PotionName(oldPot, repSlot);
                            if (isTop)
                            {
                                ranked.Add(new RankedOption(
                                    E2Ev3Loc.T($"丢弃 槽{repSlot + 1}({oldName}) → 换取 {potName}", $"Drop Slot {repSlot + 1} ({oldName}) → Take {potName}"),
                                    32f + prob, prob, EnvActId: 405 + repSlot, PotionSlot: repSlot, Reward: rew));
                            }
                            else if (onlyPotionLeft || (prob >= 0.05f && shownAlts < 2))
                            {
                                shownAlts++;
                                ranked.Add(new RankedOption(
                                    E2Ev3Loc.T($"丢弃 槽{repSlot + 1}({oldName}) → 换取 {potName}", $"Drop Slot {repSlot + 1} ({oldName}) → Take {potName}"),
                                    (bestIsSkip ? -7f : -2f) + prob, prob, EnvActId: 405 + repSlot, PotionSlot: repSlot, Reward: rew));
                            }
                        }
                    }
                }
                else
                {
                    float bestProb = potCands.FirstOrDefault(c => c.act == bestAct).prob;
                    if (bestProb <= 0f) bestProb = 0.85f;
                    int repSlot = (bestAct >= 143 && bestAct <= 147) ? (bestAct - 143)
                                : ((bestAct >= 460 && bestAct <= 469) ? (bestAct - 460) : -1);
                    if (repSlot >= 0)
                    {
                        ranked.Add(new RankedOption(
                            E2Ev3Loc.T($"领取药水: {potName}", $"Take Potion: {potName}"),
                            30f + bestProb, bestProb, EnvActId: bestAct, Reward: rew));
                    }
                    else
                    {
                        ranked.Add(new RankedOption(
                            E2Ev3Loc.T($"跳过药水: {potName}", $"Skip Potion: {potName}"),
                            -5f, skipProb > 0f ? skipProb : bestProb, EnvActId: 142, IsSkipOrDone: true, Reward: rew));
                    }
                }
            }
        }
        ranked.Sort((a, b) => b.Score.CompareTo(a.Score));
        if (ranked.Count == 0 || (ranked[0].IsSkipOrDone && ranked[0].Reward != null))
            ranked.Insert(0, new RankedOption(E2Ev3Loc.T("继续 / 跳过剩余战利品", "Proceed / Skip Remaining"), 1f, 0.9f, EnvActId: 1002, IsSkipOrDone: true));
        string topDesc = ranked[0].Label;
        string rewSum = vWinOut >= 0f
            ? $"{E2Ev3Loc.T("推荐", "Best")}: {topDesc} | {E2Ev3Loc.T("胜率", "Win")}={vWinOut:P1}"
            : $"{E2Ev3Loc.T("推荐", "Best")}: {topDesc}";
        return new AdviceResult(E2Ev3Loc.T("战利品", "Rewards"), vWinOut, rewSum, ranked);
    }

    public static AdviceResult EvaluateTreasure(RunState s, Player me)
    {
        var trRoom = MegaCrit.Sts2.Core.Nodes.NRun.Instance?.TreasureRoom;
        bool chestEnabled = IsTreasureChestUnopened(trRoom);
        bool relicPanelOpen = trRoom != null && GodotObject.IsInstanceValid(trRoom) &&
            FTreasureRelicOpenAdv?.GetValue(trRoom) is true;
        bool proceedEnabled = trRoom != null && GodotObject.IsInstanceValid(trRoom) &&
            trRoom.ProceedButton is { IsEnabled: true } pb && pb.IsVisibleInTree();

        // 1. MUST check unopened chest FIRST! STS2 pre-populates TreasureRoomRelicSynchronizer.CurrentRelics
        //    as soon as you enter TreasureRoom (BEFORE the chest is opened!).
        if (chestEnabled && !relicPanelOpen)
        {
            return new AdviceResult(
                E2Ev3Loc.T("宝箱", "Treasure"), -1f, E2Ev3Loc.T("打开宝箱", "Open Chest"),
                new List<RankedOption> { new(E2Ev3Loc.T("点击宝箱", "Open Chest"), 10f, 1.0f, IsChestOpen: true) });
        }

        // 2. Chest is open and relics are available to pick
        var rels = RunManager.Instance?.TreasureRoomRelicSynchronizer?.CurrentRelics;
        if (rels != null && rels.Count > 0 && (relicPanelOpen || !chestEnabled))
            return EvaluateRelicChoice(s, me, rels, E2Ev3Loc.T("宝箱", "Treasure"));

        // 3. Chest already opened & relic taken -> Proceed button enabled
        if (proceedEnabled)
        {
            return new AdviceResult(
                E2Ev3Loc.T("宝箱", "Treasure"), -1f, E2Ev3Loc.T("离开宝箱房", "Leave Treasure Room"),
                new List<RankedOption> { new(E2Ev3Loc.T("离开宝箱房 / 继续", "Leave Treasure Room / Proceed"), 1f, 1.0f, EnvActId: 1002, IsSkipOrDone: true) });
        }

        return new AdviceResult(E2Ev3Loc.T("宝箱", "Treasure"), -1f, E2Ev3Loc.T("等待宝箱动画...", "Opening chest..."), new List<RankedOption>());
    }

    public static AdviceResult EvaluateRelicChoice(RunState s, Player me, IReadOnlyList<RelicModel> rels, string tag)
    {
        var ranked = new List<RankedOption>();
        float vWinOut = -1f;

        // Native 2P Joint 2-Relic Treasure Drafting via STSN-2P (evaluates BOTH relics simultaneously with teammate build!)
        if (s.Players.Count == 2 && Coop.CoopNativeCore.IsLoaded && rels.Count == 2)
        {
            LiveRunSyncState r2 = default;
            FillRunBase(s, me, ref r2, 7);
            int id0 = RelicIdOf(rels[0]);
            int id1 = RelicIdOf(rels[1]);
            r2.offered_relic_id = id0;
            SyncLiveRun(_rsPtr, s, me, ref r2, IntPtr.Zero, IntPtr.Zero);
            EvalMacroRunState(s, me, 7, out _, out int nc2, out float vw2, treasureRelicId0: id0, treasureRelicId1: id1);
            vWinOut = vw2;
            float l0 = 0f, l1 = 0f, p0 = 0.5f, p1 = 0.5f;
            bool got0 = false, got1 = false;
            for (int k = 0; k < Math.Min(nc2, 64); k++)
            {
                if (_candActs[k] == 490) { l0 = _candLogits[k]; p0 = _candProbs[k]; got0 = true; }
                else if (_candActs[k] == 491) { l1 = _candLogits[k]; p1 = _candProbs[k]; got1 = true; }
            }
            if (got0 && got1)
            {
                float sumP = Math.Max(1e-6f, p0 + p1);
                ranked.Add(new RankedOption($"{E2Ev3Loc.T("抢选", "Bid")}: {E2Ev3Loc.RelicName(rels[0])}", l0, p0 / sumP, EnvActId: 490, IsSkipOrDone: false, Relic: rels[0]));
                ranked.Add(new RankedOption($"{E2Ev3Loc.T("抢选", "Bid")}: {E2Ev3Loc.RelicName(rels[1])}", l1, p1 / sumP, EnvActId: 491, IsSkipOrDone: false, Relic: rels[1]));
                ranked.Sort((a, b) => b.Score.CompareTo(a.Score));
                return new AdviceResult(tag, vWinOut, $"{E2Ev3Loc.T("推荐", "Best")}: {ranked[0].Label} | {E2Ev3Loc.T("胜率", "Win")}={vWinOut:P1}", ranked);
            }
        }

        foreach (var rm in rels)
        {
            LiveRunSyncState r = default;
            FillRunBase(s, me, ref r, 7); // PHASE_TREASURE = 7
            int rid = RelicIdOf(rm);
            r.offered_relic_id = rid;
            SyncLiveRun(_rsPtr, s, me, ref r, IntPtr.Zero, IntPtr.Zero);
            EvalMacroRunState(s, me, 7, out int bestAct, out int nc, out float vw, treasureRelicId0: rid, treasureRelicId1: 0);
            vWinOut = vw;
            float takeL = 0f, skipL = 0f;
            for (int k = 0; k < Math.Min(nc, 64); k++)
            {
                if (_candActs[k] == 119) takeL = _candLogits[k];
                else if (_candActs[k] == 120) skipL = _candLogits[k];
            }
            bool isTreasure2p = s.Players.Count == 2 && s.CurrentRoom is TreasureRoom;
            string verb = (isTreasure2p || bestAct == 119) ? E2Ev3Loc.T("领取", "Take") : E2Ev3Loc.T("跳过", "Skip");
            ranked.Add(new RankedOption($"{verb}: {E2Ev3Loc.RelicName(rm)} (Δ={takeL - skipL:+0.00;-0.00})", takeL - skipL, (isTreasure2p || bestAct == 119) ? 0.9f : 0.1f, IsSkipOrDone: !isTreasure2p && bestAct != 119, Relic: rm));
        }
        ranked.Sort((a, b) => b.Score.CompareTo(a.Score));
        return new AdviceResult(tag, vWinOut, $"{E2Ev3Loc.T("推荐", "Best")}: {ranked[0].Label} | {E2Ev3Loc.T("胜率", "Win")}={vWinOut:P1}", ranked);
    }

    public static AdviceResult EvaluateCrystalSphere(NCrystalSphereScreen csScr, CrystalSphereMinigame mg)
    {
        if (mg.IsFinished || mg.DivinationCount <= 0)
        {
            if (FCrystalProceedAdv?.GetValue(csScr) is MegaCrit.Sts2.Core.Nodes.GodotExtensions.NClickableControl pb &&
                GodotObject.IsInstanceValid(pb) && pb.IsVisibleInTree() && pb.IsEnabled)
            {
                return new AdviceResult(
                    E2Ev3Loc.T("水晶球占卜", "Crystal Sphere"), -1f,
                    E2Ev3Loc.T("占卜完成，点击继续", "Divination complete, proceed"),
                    new List<RankedOption> { new(E2Ev3Loc.T("离开水晶球", "Leave Crystal Sphere"), 1f, 1.0f, EnvActId: 1002, IsSkipOrDone: true) });
            }
            return new AdviceResult(
                E2Ev3Loc.T("水晶球占卜", "Crystal Sphere"), -1f,
                E2Ev3Loc.T("等待占卜结算...", "Finishing divination..."),
                new List<RankedOption>());
        }

        var hidden = new HashSet<(int x, int y)>();
        for (int x = 0; x < mg.GridSize.X; x++)
            for (int y = 0; y < mg.GridSize.Y; y++)
                if (mg.cells[x, y].IsHidden) hidden.Add((x, y));

        if (hidden.Count == 0)
        {
            return new AdviceResult(
                E2Ev3Loc.T("水晶球占卜", "Crystal Sphere"), -1f,
                E2Ev3Loc.T("等待占卜结算...", "Finishing divination..."),
                new List<RankedOption>());
        }

        int bestX = mg.GridSize.X / 2, bestY = mg.GridSize.Y / 2;
        double bestScore = -1e9;
        double cx = (mg.GridSize.X - 1) * 0.5, cy = (mg.GridSize.Y - 1) * 0.5;
        for (int x = 0; x < mg.GridSize.X; x++)
        {
            for (int y = 0; y < mg.GridSize.Y; y++)
            {
                int cover = 0;
                for (int dx = -1; dx <= 1; dx++)
                    for (int dy = -1; dy <= 1; dy++)
                        if (hidden.Contains((x + dx, y + dy))) cover++;
                if (cover == 0) continue;
                double sc = cover * 10.0 - (Math.Abs(x - cx) + Math.Abs(y - cy)) * 0.1;
                if (sc > bestScore) { bestScore = sc; bestX = x; bestY = y; }
            }
        }
        return new AdviceResult(E2Ev3Loc.T("水晶球占卜", "Crystal Sphere"), -1f, E2Ev3Loc.T($"大范围占卜推荐坐标: ({bestX + 1}, {bestY + 1})", $"Best 3x3 divination: ({bestX + 1}, {bestY + 1})"),
            new List<RankedOption> { new(E2Ev3Loc.T($"3x3 占卜 ({bestX + 1}, {bestY + 1})", $"3x3 Divination ({bestX + 1}, {bestY + 1})"), (float)bestScore, 1.0f, GridX: bestX, GridY: bestY) });
    }
}
