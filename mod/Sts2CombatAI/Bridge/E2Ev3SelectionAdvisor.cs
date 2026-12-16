using System;
using System.Collections.Generic;
using System.Linq;
using System.Reflection;
using Godot;
using MegaCrit.Sts2.Core.CardSelection;
using MegaCrit.Sts2.Core.Combat;
using MegaCrit.Sts2.Core.Entities.CardRewardAlternatives;
using MegaCrit.Sts2.Core.Entities.Cards;
using MegaCrit.Sts2.Core.Entities.Creatures;
using MegaCrit.Sts2.Core.Entities.Merchant;
using MegaCrit.Sts2.Core.Entities.Players;
using MegaCrit.Sts2.Core.Entities.RestSite;
using MegaCrit.Sts2.Core.Events;
using MegaCrit.Sts2.Core.Map;
using MegaCrit.Sts2.Core.Models;
using MegaCrit.Sts2.Core.Models.Potions;
using MegaCrit.Sts2.Core.Models.Relics;
using MegaCrit.Sts2.Core.Nodes.Combat;
using MegaCrit.Sts2.Core.Nodes.Screens.CardSelection;
using MegaCrit.Sts2.Core.Rewards;
using MegaCrit.Sts2.Core.Rooms;
using MegaCrit.Sts2.Core.Runs;

namespace Sts2CombatAI;

public sealed record RankedOption(
    string Label,
    float Score,
    float Prob,
    CardModel? Card = null,
    Creature? Target = null,
    int BundleIndex = -1,
    int EnvActId = -1,
    bool IsSkipOrDone = false,
    bool IsReroll = false,
    MapPoint? MapPoint = null,
    EventOption? EventOption = null,
    RestSiteOption? RestOption = null,
    MerchantEntry? ShopEntry = null,
    int PotionSlot = -1,
    Reward? Reward = null,
    RelicModel? Relic = null,
    int GridX = -1,
    int GridY = -1,
    bool IsChestOpen = false);

public sealed record AdviceResult(
    string ScreenTag,
    float VWin,
    string Summary,
    List<RankedOption> Options,
    float MctsQ = -1f,
    int MctsSimsRun = 0,
    bool IsLethalShortcut = false);

/// <summary>
/// Full-coverage Windows Steam MOD advisor for STS2 E2E v3.1 (STSN v25).
/// Covers ALL live UI screens including:
///   - In-combat hand selects (Armaments, TrueGrit+, BurningPact, Purity, GamblingChip, ToastyMittens, Warcry, ThinkingAhead, DualWield)
///   - In-combat pile/discover selects (Headbutt, Toolbox, ChoicesParadox 5-pick-1, Discovery, Potions, Exhume, LiquidMemories, SecretTechnique/Weapon, SeekerStrike, DropletOfPrecognition)
///   - Out-of-combat card rewards &amp; multi-card events (3/4-pick-1 + Driftwood Reroll, BrainLeech 5-pick-1, RoomFullOfCheese 8-pick-2)
///   - ScrollBoxes 2-pick-1 bundles (NChooseABundleSelectionScreen)
///   - All deck selects (Smith, Remove, Transform, Astrolabe, DollysMirror, Claws + Cancel, Enchant)
///   - Normal Shop FoulPotion auto-throw recommendation (+100g rule)
/// </summary>
public static unsafe partial class E2Ev3ModAdvisor
{
    static IntPtr _net = IntPtr.Zero;
    static IntPtr _netUnified = IntPtr.Zero;
    static IntPtr _netIronclad = IntPtr.Zero;
    static IntPtr _netSilent = IntPtr.Zero;
    static IntPtr _netFool = IntPtr.Zero;
    static IntPtr _netNecro = IntPtr.Zero;
    static IntPtr _netRegent = IntPtr.Zero;
    static IntPtr _netDefect = IntPtr.Zero;
    static IntPtr _rsPtr = IntPtr.Zero;
    static IntPtr _rsPtrAlly = IntPtr.Zero;
    static readonly int[] _candActs = new int[64];
    static readonly int[] _candSem = new int[64];
    static readonly float[] _candProbs = new float[64];
    static readonly float[] _candLogits = new float[64];
    static readonly List<CardModel> _handList = new(16);
    static readonly List<Creature> _enemyList = new(8);

    // Cached reflection for sts2.dll selection screens (const BindingFlags so partial-class static init order never sees 0!)
    const BindingFlags BF = BindingFlags.Instance | BindingFlags.NonPublic | BindingFlags.Public;
    static readonly FieldInfo? FGridCards = typeof(NCardGridSelectionScreen).GetField("_cards", BF);
    static readonly FieldInfo? FChooseCards = typeof(NChooseACardSelectionScreen).GetField("_cards", BF);
    static readonly FieldInfo? FChooseCanSkip = typeof(NChooseACardSelectionScreen).GetField("_canSkip", BF);
    static readonly FieldInfo? FBundleList = typeof(NChooseABundleSelectionScreen).GetField("_bundles", BF);
    static readonly FieldInfo? FBundleCanSkip = typeof(NChooseABundleSelectionScreen).GetField("_canSkip", BF);
    static readonly FieldInfo? FRewardOpts = typeof(NCardRewardSelectionScreen).GetField("_options", BF);
    static readonly FieldInfo? FRewardExtra = typeof(NCardRewardSelectionScreen).GetField("_extraOptions", BF);
    static readonly FieldInfo? FAltBtnOptNameAdv = typeof(MegaCrit.Sts2.Core.Nodes.Screens.CardSelection.NCardRewardAlternativeButton).GetField("_optionName", BF);

    public static bool IsRerollAltButton(NCardRewardSelectionScreen rewScr, MegaCrit.Sts2.Core.Nodes.Screens.CardSelection.NCardRewardAlternativeButton btn, int btnIdx)
    {
        string rawName = (FAltBtnOptNameAdv?.GetValue(btn) as string ?? "").Trim();
        if (FRewardExtra?.GetValue(rewScr) is IReadOnlyList<CardRewardAlternative> extras && extras.Count > 0)
        {
            // 1. Match by localized Title text to its exact CardRewardAlternative.OptionId (100% language-independent!)
            if (!string.IsNullOrEmpty(rawName))
            {
                string cleanName = E2Ev3Loc.Clean(rawName);
                foreach (var ex in extras)
                {
                    string exTitle = E2Ev3Loc.FormatLoc(ex.Title);
                    if (!string.IsNullOrEmpty(exTitle) && string.Equals(exTitle, cleanName, StringComparison.OrdinalIgnoreCase))
                    {
                        string oid = (ex.OptionId ?? "").ToUpperInvariant();
                        return oid.Contains("REROLL") || oid.Contains("DRIFTWOOD");
                    }
                }
            }
            // 2. Fallback: match by button order against _extraOptions
            if (btnIdx >= 0 && btnIdx < extras.Count)
            {
                string oid = (extras[btnIdx].OptionId ?? "").ToUpperInvariant();
                return oid.Contains("REROLL") || oid.Contains("DRIFTWOOD");
            }
        }
        string up = rawName.ToUpperInvariant();
        return up.Contains("REROLL") || up.Contains("DRIFTWOOD") || rawName.Contains("重随") || rawName.Contains("重掷");
    }
    static readonly FieldInfo? FPilePile = typeof(NCombatPileCardSelectScreen).GetField("_pile", BF);
    static readonly FieldInfo? FPileFilter = typeof(NCombatPileCardSelectScreen).GetField("_filter", BF);
    static readonly FieldInfo? FPileSelected = typeof(NCombatPileCardSelectScreen).GetField("_selectedCards", BF);
    static readonly FieldInfo? FPilePrefs = typeof(NCombatPileCardSelectScreen).GetField("_prefs", BF);
    static readonly FieldInfo? FSimpleSelected = typeof(NSimpleCardSelectScreen).GetField("_selectedCards", BF);
    static readonly FieldInfo? FSimplePrefs = typeof(NSimpleCardSelectScreen).GetField("_prefs", BF);
    static readonly FieldInfo? FDeckSelected = typeof(NDeckCardSelectScreen).GetField("_selectedCards", BF);
    static readonly FieldInfo? FDeckPrefs = typeof(NDeckCardSelectScreen).GetField("_prefs", BF);
    static readonly FieldInfo? FDeckUpgSelected = typeof(NDeckUpgradeSelectScreen).GetField("_selectedCards", BF);
    static readonly FieldInfo? FDeckUpgPrefs = typeof(NDeckUpgradeSelectScreen).GetField("_prefs", BF);
    static readonly FieldInfo? FDeckTrSelected = typeof(NDeckTransformSelectScreen).GetField("_selectedCards", BF);
    static readonly FieldInfo? FDeckTrPrefs = typeof(NDeckTransformSelectScreen).GetField("_prefs", BF);
    static readonly FieldInfo? FDeckEnchSelected = typeof(NDeckEnchantSelectScreen).GetField("_selectedCards", BF);
    static readonly FieldInfo? FDeckEnchPrefs = typeof(NDeckEnchantSelectScreen).GetField("_prefs", BF);
    static readonly FieldInfo? FDeckEnchModel = typeof(NDeckEnchantSelectScreen).GetField("_enchantment", BF);
    static readonly FieldInfo? FDeckEnchAmt = typeof(NDeckEnchantSelectScreen).GetField("_enchantmentAmount", BF);
    static readonly FieldInfo? FHandSelected = typeof(NPlayerHand).GetField("_selectedCards", BF);
    static readonly FieldInfo? FHandPrefs = typeof(NPlayerHand).GetField("_prefs", BF);
    static readonly FieldInfo? FHandFilter = typeof(NPlayerHand).GetField("_currentSelectionFilter", BF);
    static readonly FieldInfo? FHandCombatState = typeof(NPlayerHand).GetField("_combatState", BF);

    public static bool IsReady => _rsPtr != IntPtr.Zero && (_netUnified != IntPtr.Zero || _netIronclad != IntPtr.Zero || _netSilent != IntPtr.Zero || _netFool != IntPtr.Zero || _netNecro != IntPtr.Zero || _netRegent != IntPtr.Zero || _netDefect != IntPtr.Zero || _net != IntPtr.Zero);
    public static bool IsReadyFor2P => IsReady || Coop.CoopNativeCore.IsLoaded;

    static void EnsureRunStatePtr()
    {
        if (_rsPtr == IntPtr.Zero) _rsPtr = e2e_v2_run_state_create();
    }
    public static bool HasUnifiedModel => _netUnified != IntPtr.Zero;
    public static bool HasIroncladModel => _netUnified != IntPtr.Zero || _netIronclad != IntPtr.Zero;
    public static bool HasSilentModel => _netUnified != IntPtr.Zero || _netSilent != IntPtr.Zero;
    public static bool HasFoolModel => _netUnified != IntPtr.Zero || _netFool != IntPtr.Zero;
    public static bool HasNecroModel => _netUnified != IntPtr.Zero || _netNecro != IntPtr.Zero;
    public static bool HasRegentModel => _netUnified != IntPtr.Zero || _netRegent != IntPtr.Zero;
    public static bool HasDefectModel => _netUnified != IntPtr.Zero || _netDefect != IntPtr.Zero;

    static bool IsSilent(Player me) =>
        string.Equals(me.Character?.Id.Entry, "SILENT", StringComparison.OrdinalIgnoreCase);

    static bool IsIronclad(Player me) =>
        string.Equals(me.Character?.Id.Entry, "IRONCLAD", StringComparison.OrdinalIgnoreCase);

    static bool IsFool(Player me) =>
        string.Equals(me.Character?.Id.Entry, "FOOL", StringComparison.OrdinalIgnoreCase);

    static bool IsNecrobinder(Player me) =>
        string.Equals(me.Character?.Id.Entry, "NECROBINDER", StringComparison.OrdinalIgnoreCase);

    static bool IsRegent(Player me) =>
        string.Equals(me.Character?.Id.Entry, "REGENT", StringComparison.OrdinalIgnoreCase);

    static bool IsDefect(Player me) =>
        string.Equals(me.Character?.Id.Entry, "DEFECT", StringComparison.OrdinalIgnoreCase);

    public static string GetCharacterLabel(Player me) => (me.Character?.Id.Entry ?? "").ToUpperInvariant() switch
    {
        "IRONCLAD" => E2Ev3Loc.T("铁甲战士", "Ironclad"),
        "SILENT" => E2Ev3Loc.T("静默猎手", "Silent"),
        "FOOL" => E2Ev3Loc.T("愚者", "Fool"),
        "NECROBINDER" => E2Ev3Loc.T("亡灵契约师", "Necrobinder"),
        "REGENT" => E2Ev3Loc.T("储君", "Regent"),
        "DEFECT" => E2Ev3Loc.T("故障机器人", "Defect"),
        var other => string.IsNullOrEmpty(other) ? E2Ev3Loc.T("未知角色", "Unknown") : other,
    };

    static bool SelectActiveNet(Player me, out string? missingReason)
    {
        missingReason = null;
        bool is2pNative = RunManager.Instance?.DebugOnlyGetState()?.Players.Count == 2 && Coop.CoopNativeCore.IsLoaded;
        if (is2pNative) EnsureRunStatePtr();

        if (_netUnified != IntPtr.Zero && (IsDefect(me) || IsRegent(me) || IsNecrobinder(me) || IsFool(me) || IsSilent(me) || IsIronclad(me)))
        {
            _net = _netUnified;
            return true;
        }
        if (IsDefect(me))
        {
            if (_netDefect != IntPtr.Zero) { _net = _netDefect; return true; }
            if (is2pNative) return true;
            missingReason = E2Ev3Loc.T("未加载故障机器人权重 (请放入 defect_a10_e2e_v31_stsn25.bin)", "Defect weights not loaded (add defect_a10_e2e_v31_stsn25.bin)");
            return false;
        }
        if (IsRegent(me))
        {
            if (_netRegent != IntPtr.Zero) { _net = _netRegent; return true; }
            if (is2pNative) return true;
            missingReason = E2Ev3Loc.T("未加载储君权重 (请放入 regent_a10_e2e_v31_stsn25.bin)", "Regent weights not loaded (add regent_a10_e2e_v31_stsn25.bin)");
            return false;
        }
        if (IsNecrobinder(me))
        {
            if (_netNecro != IntPtr.Zero) { _net = _netNecro; return true; }
            if (is2pNative) return true;
            missingReason = E2Ev3Loc.T("未加载亡灵契约师权重 (请放入 necrobinder_a10_e2e_v31_stsn25.bin)", "Necrobinder weights not loaded (add necrobinder_a10_e2e_v31_stsn25.bin)");
            return false;
        }
        if (IsFool(me))
        {
            if (_netFool != IntPtr.Zero) { _net = _netFool; return true; }
            if (is2pNative) return true;
            missingReason = E2Ev3Loc.T("未加载愚者权重 (请放入 fool_a10_e2e_v31_stsn25.bin)", "Fool weights not loaded (add fool_a10_e2e_v31_stsn25.bin)");
            return false;
        }
        if (IsSilent(me))
        {
            if (_netSilent != IntPtr.Zero) { _net = _netSilent; return true; }
            if (is2pNative) return true;
            missingReason = E2Ev3Loc.T("未加载静默猎手权重 (请放入 silent_a10_e2e_v31_stsn25.bin)", "Silent weights not loaded (add silent_a10_e2e_v31_stsn25.bin)");
            return false;
        }
        if (IsIronclad(me))
        {
            if (_netIronclad != IntPtr.Zero) { _net = _netIronclad; return true; }
            if (is2pNative) return true;
            missingReason = E2Ev3Loc.T("未加载铁甲战士权重 (请放入 ironclad_a10_e2e_v31_stsn25.bin)", "Ironclad weights not loaded (add ironclad_a10_e2e_v31_stsn25.bin)");
            return false;
        }
        if (is2pNative) return true;
        missingReason = E2Ev3Loc.T($"当前模型暂不支持角色: {me.Character?.Id.Entry ?? "Unknown"} (仅支持铁甲战士 / 静默猎手 / 愚者 / 亡灵契约师 / 储君 / 故障机器人)", $"Unsupported character: {me.Character?.Id.Entry ?? "Unknown"} (Ironclad / Silent / Fool / Necrobinder / Regent / Defect only)");
        return false;
    }

    static void VerifyNativeAbi()
    {
        if (sizeof(LiveSyncState) != mcts_live_sync_size())
            throw new Exception($"LiveSyncState ABI mismatch: C#={sizeof(LiveSyncState)} C++={mcts_live_sync_size()}");
        if (sizeof(LiveSyncStateExt) != mcts_live_sync_ext_size())
            throw new Exception($"LiveSyncStateExt ABI mismatch: C#={sizeof(LiveSyncStateExt)} C++={mcts_live_sync_ext_size()}");
        if (sizeof(LiveRunSyncState) != e2e_v2_live_run_sync_size())
            throw new Exception($"LiveRunSyncState ABI mismatch: C#={sizeof(LiveRunSyncState)} C++={e2e_v2_live_run_sync_size()}");
        if (sizeof(LiveCombatChoiceSync) != e2e_v2_live_choice_sync_size())
            throw new Exception($"LiveCombatChoiceSync ABI mismatch: C#={sizeof(LiveCombatChoiceSync)} C++={e2e_v2_live_choice_sync_size()}");
        if (sizeof(LiveRunV31Extra) != e2e_v3_live_v31_extra_size())
            throw new Exception($"LiveRunV31Extra ABI mismatch: C#={sizeof(LiveRunV31Extra)} C++={e2e_v3_live_v31_extra_size()}");
        if (sizeof(LiveSilentExtra) != e2e_v3_live_silent_extra_size())
            throw new Exception($"LiveSilentExtra ABI mismatch: C#={sizeof(LiveSilentExtra)} C++={e2e_v3_live_silent_extra_size()}");
        if (sizeof(LiveFoolExtra) != e2e_v3_live_fool_extra_size())
            throw new Exception($"LiveFoolExtra ABI mismatch: C#={sizeof(LiveFoolExtra)} C++={e2e_v3_live_fool_extra_size()}");
        if (sizeof(LiveNecroExtra) != e2e_v3_live_necro_extra_size())
            throw new Exception($"LiveNecroExtra ABI mismatch: C#={sizeof(LiveNecroExtra)} C++={e2e_v3_live_necro_extra_size()}");
        if (sizeof(LiveRegentExtra) != e2e_v3_live_regent_extra_size())
            throw new Exception($"LiveRegentExtra ABI mismatch: C#={sizeof(LiveRegentExtra)} C++={e2e_v3_live_regent_extra_size()}");
        if (sizeof(LiveDefectExtra) != e2e_v3_live_defect_extra_size())
            throw new Exception($"LiveDefectExtra ABI mismatch: C#={sizeof(LiveDefectExtra)} C++={e2e_v3_live_defect_extra_size()}");
    }

    public static void Init(string binPath, int useInt8 = 0)
    {
        InitHexa(ironcladBinPath: binPath, silentBinPath: null, foolBinPath: null, necroBinPath: null, regentBinPath: null, defectBinPath: null, useInt8: useInt8);
    }

    public static void InitDual(string? ironcladBinPath, string? silentBinPath, int useInt8 = 0)
    {
        InitHexa(ironcladBinPath: ironcladBinPath, silentBinPath: silentBinPath, foolBinPath: null, necroBinPath: null, regentBinPath: null, defectBinPath: null, useInt8: useInt8);
    }

    public static void InitTri(string? ironcladBinPath, string? silentBinPath, string? foolBinPath, int useInt8 = 0)
    {
        InitHexa(ironcladBinPath: ironcladBinPath, silentBinPath: silentBinPath, foolBinPath: foolBinPath, necroBinPath: null, regentBinPath: null, defectBinPath: null, useInt8: useInt8);
    }

    public static void InitQuad(string? ironcladBinPath, string? silentBinPath, string? foolBinPath, string? necroBinPath, int useInt8 = 0)
    {
        InitHexa(ironcladBinPath: ironcladBinPath, silentBinPath: silentBinPath, foolBinPath: foolBinPath, necroBinPath: necroBinPath, regentBinPath: null, defectBinPath: null, useInt8: useInt8);
    }

    public static void InitPenta(string? ironcladBinPath, string? silentBinPath, string? foolBinPath, string? necroBinPath, string? regentBinPath, int useInt8 = 0)
    {
        InitHexa(ironcladBinPath: ironcladBinPath, silentBinPath: silentBinPath, foolBinPath: foolBinPath, necroBinPath: necroBinPath, regentBinPath: regentBinPath, defectBinPath: null, useInt8: useInt8);
    }

    public static void InitUnified(string unifiedBinPath, int useInt8 = 1)
    {
        VerifyNativeAbi();
        Dispose();
        if (string.IsNullOrEmpty(unifiedBinPath) || !System.IO.File.Exists(unifiedBinPath))
            throw new Exception($"Unified STSN v26 checkpoint not found: {unifiedBinPath}");
        _netUnified = e2e_v3_net_load(unifiedBinPath, useInt8);
        if (_netUnified == IntPtr.Zero)
            throw new Exception($"e2e_v3_net_load failed for unified checkpoint {unifiedBinPath}");
        _net = _netUnified;
        _rsPtr = e2e_v2_run_state_create();
    }

    public static void InitHexa(string? ironcladBinPath, string? silentBinPath, string? foolBinPath, string? necroBinPath, string? regentBinPath, string? defectBinPath, int useInt8 = 0)
    {
        VerifyNativeAbi();
        Dispose();
        if (!string.IsNullOrEmpty(ironcladBinPath) && System.IO.File.Exists(ironcladBinPath))
        {
            _netIronclad = e2e_v3_net_load(ironcladBinPath, useInt8);
            if (_netIronclad == IntPtr.Zero) throw new Exception($"e2e_v3_net_load failed for {ironcladBinPath}");
        }
        if (!string.IsNullOrEmpty(silentBinPath) && System.IO.File.Exists(silentBinPath))
        {
            _netSilent = e2e_v3_net_load(silentBinPath, useInt8);
            if (_netSilent == IntPtr.Zero) throw new Exception($"e2e_v3_net_load failed for {silentBinPath}");
        }
        if (!string.IsNullOrEmpty(foolBinPath) && System.IO.File.Exists(foolBinPath))
        {
            _netFool = e2e_v3_net_load(foolBinPath, useInt8);
            if (_netFool == IntPtr.Zero) throw new Exception($"e2e_v3_net_load failed for {foolBinPath}");
        }
        if (!string.IsNullOrEmpty(necroBinPath) && System.IO.File.Exists(necroBinPath))
        {
            _netNecro = e2e_v3_net_load(necroBinPath, useInt8);
            if (_netNecro == IntPtr.Zero) throw new Exception($"e2e_v3_net_load failed for {necroBinPath}");
        }
        if (!string.IsNullOrEmpty(regentBinPath) && System.IO.File.Exists(regentBinPath))
        {
            _netRegent = e2e_v3_net_load(regentBinPath, useInt8);
            if (_netRegent == IntPtr.Zero) throw new Exception($"e2e_v3_net_load failed for {regentBinPath}");
        }
        if (!string.IsNullOrEmpty(defectBinPath) && System.IO.File.Exists(defectBinPath))
        {
            _netDefect = e2e_v3_net_load(defectBinPath, useInt8);
            if (_netDefect == IntPtr.Zero) throw new Exception($"e2e_v3_net_load failed for {defectBinPath}");
        }
        if (_netIronclad == IntPtr.Zero && _netSilent == IntPtr.Zero && _netFool == IntPtr.Zero && _netNecro == IntPtr.Zero && _netRegent == IntPtr.Zero && _netDefect == IntPtr.Zero)
            throw new Exception("No STSN v25 .bin checkpoint loaded.");
        _net = _netIronclad != IntPtr.Zero ? _netIronclad
            : (_netSilent != IntPtr.Zero ? _netSilent
            : (_netFool != IntPtr.Zero ? _netFool
            : (_netNecro != IntPtr.Zero ? _netNecro
            : (_netRegent != IntPtr.Zero ? _netRegent : _netDefect))));
        _rsPtr = e2e_v2_run_state_create();
    }

    public static void Dispose()
    {
        if (_rsPtr != IntPtr.Zero) { e2e_v2_run_state_destroy(_rsPtr); _rsPtr = IntPtr.Zero; }
        if (_rsPtrAlly != IntPtr.Zero) { e2e_v2_run_state_destroy(_rsPtrAlly); _rsPtrAlly = IntPtr.Zero; }
        if (_netUnified != IntPtr.Zero) { mcts_net_destroy(_netUnified); _netUnified = IntPtr.Zero; }
        if (_netIronclad != IntPtr.Zero) { mcts_net_destroy(_netIronclad); _netIronclad = IntPtr.Zero; }
        if (_netSilent != IntPtr.Zero) { mcts_net_destroy(_netSilent); _netSilent = IntPtr.Zero; }
        if (_netFool != IntPtr.Zero) { mcts_net_destroy(_netFool); _netFool = IntPtr.Zero; }
        if (_netNecro != IntPtr.Zero) { mcts_net_destroy(_netNecro); _netNecro = IntPtr.Zero; }
        if (_netRegent != IntPtr.Zero) { mcts_net_destroy(_netRegent); _netRegent = IntPtr.Zero; }
        if (_netDefect != IntPtr.Zero) { mcts_net_destroy(_netDefect); _netDefect = IntPtr.Zero; }
        _net = IntPtr.Zero;
    }

    public static int GetOverlaySelectionFingerprint(Control? topOverlay)
    {
        if (topOverlay == null) return 0;
        try
        {
            if (topOverlay is NCombatPileCardSelectScreen pileScr)
            {
                var pile = FPilePile?.GetValue(pileScr) as CardPile;
                int sel = (FPileSelected?.GetValue(pileScr) as IEnumerable<CardModel>)?.Count() ?? 0;
                return (pile?.Cards.Count ?? 0) * 31 + sel;
            }
            if (topOverlay is NSimpleCardSelectScreen simpleScr)
                return (FSimpleSelected?.GetValue(simpleScr) as IEnumerable<CardModel>)?.Count() ?? 0;
            if (topOverlay is NDeckUpgradeSelectScreen upgScr)
                return (FDeckUpgSelected?.GetValue(upgScr) as IEnumerable<CardModel>)?.Count() ?? 0;
            if (topOverlay is NDeckTransformSelectScreen trScr)
                return (FDeckTrSelected?.GetValue(trScr) as IEnumerable<CardModel>)?.Count() ?? 0;
            if (topOverlay is NDeckEnchantSelectScreen enchScr)
                return (FDeckEnchSelected?.GetValue(enchScr) as IEnumerable<CardModel>)?.Count() ?? 0;
            if (topOverlay is NDeckCardSelectScreen deckScr)
                return (FDeckSelected?.GetValue(deckScr) as IEnumerable<CardModel>)?.Count() ?? 0;
            if (topOverlay is MegaCrit.Sts2.Core.Nodes.Screens.NRewardsScreen rewScr &&
                FRewardsSet?.GetValue(rewScr) is MegaCrit.Sts2.Core.Rewards.RewardsSet rset && rset.Rewards != null)
            {
                int btnCnt = (FRewardsButtons?.GetValue(rewScr) as System.Collections.ICollection)?.Count ?? -1;
                int skipCnt = (FRewardsSkippedButtons?.GetValue(rewScr) as System.Collections.ICollection)?.Count ?? -1;
                int mask = rset.Rewards.Count * 97 + btnCnt * 31 + skipCnt * 7;
                int bit = 1;
                foreach (var rw in rset.Rewards)
                {
                    if (!rw.SuccessfullySelected) mask ^= bit;
                    bit <<= 1;
                }
                return mask;
            }
            if (topOverlay is MegaCrit.Sts2.Core.Nodes.Events.Custom.CrystalSphere.NCrystalSphereScreen csScr &&
                FCrystalEntity?.GetValue(csScr) is MegaCrit.Sts2.Core.Events.Custom.CrystalSphereEvent.CrystalSphereMinigame mg)
            {
                int hid = 0;
                for (int x = 0; x < mg.GridSize.X; x++)
                    for (int y = 0; y < mg.GridSize.Y; y++)
                        if (mg.cells[x, y].IsHidden) hid++;
                bool pbOn = FCrystalProceedAdv?.GetValue(csScr) is MegaCrit.Sts2.Core.Nodes.GodotExtensions.NClickableControl pb &&
                            GodotObject.IsInstanceValid(pb) && pb.IsVisibleInTree() && pb.IsEnabled;
                return (mg.DivinationCount * 1009) ^ (hid * 17) ^ (mg.IsFinished ? 1 : 0) ^ (pbOn ? 2 : 0);
            }
        }
        catch { }
        return 0;
    }

    static string CardLabel(CardModel c) => E2Ev3Loc.CardName(c);

    static void SyncCombatIntoRun(RunState s, Player me, CombatState cs, IntPtr targetRsPtr = default)
    {
        if (targetRsPtr == IntPtr.Zero) targetRsPtr = _rsPtr;
        LiveSyncState cb = default;
        LiveSyncStateExt ext = default;
        FillCombat(s, me, cs, ref cb, ref ext, _handList, _enemyList);
        LiveRunSyncState r = default;
        FillRunBase(s, me, ref r, 0); // PHASE_COMBAT = 0
        SyncLiveRun(targetRsPtr, s, me, ref r, (IntPtr)(&cb), (IntPtr)(&ext));
    }

    /// <summary>
    /// Unified auto-dispatch for ALL live card-selection overlays and in-hand combat selections!
    /// Pass the top visible screen from NOverlayStack (if any) and the active NPlayerHand (if in combat).
    /// Returns null if no card-selection screen is currently open (caller proceeds to normal Combat/Map/Shop/Event/Rest eval).
    /// </summary>
    public static AdviceResult? TryEvaluateActiveSelection(RunState s, Player me, Control? topOverlay, NPlayerHand? hand)
    {
        if (!(s.Players.Count == 2 ? IsReadyFor2P : IsReady)) return null;
        var ctx = E2Ev3ScreenHooks.CurrentSelect;
        CombatState? activeCs = CombatManager.Instance.IsInProgress
            ? ((s.CurrentRoom as CombatRoom)?.CombatState ?? CombatManager.Instance.DebugOnlyGetState())
            : null;
        bool inCombat = activeCs != null;

        // 1. In-combat hand selection (Armaments, TrueGrit+, BurningPact, Purity, GamblingChip, ToastyMittens, Warcry, ThinkingAhead, DualWield)
        if (inCombat && hand != null && hand.IsInCardSelection && topOverlay == null)
        {
            var cs = (FHandCombatState?.GetValue(hand) as CombatState) ?? activeCs;
            if (cs != null)
            {
                var prefs = FHandPrefs?.GetValue(hand) is CardSelectorPrefs hp ? hp : default;
                var selected = (FHandSelected?.GetValue(hand) as IReadOnlyList<CardModel>) ?? Array.Empty<CardModel>();
                var filter = FHandFilter?.GetValue(hand) as Func<CardModel, bool>;
                bool forceUpgrade = hand.CurrentMode == NPlayerHand.Mode.UpgradeSelect;
                return EvaluateCombatHandSelect(s, me, cs, selected, filter, prefs, ctx, forceUpgrade);
            }
        }

        if (topOverlay == null) return null;

        // 2. Combat pile selection (Headbutt, LiquidMemories, SecretTechnique, SecretWeapon, SeekerStrike, DropletOfPrecognition, Stratagem)
        if (inCombat && topOverlay is NCombatPileCardSelectScreen pileScr)
        {
            var cs = activeCs!;
            var pile = FPilePile?.GetValue(pileScr) as CardPile;
            var filter = FPileFilter?.GetValue(pileScr) as Func<CardModel, bool>;
            // NCombatPileCardSelectScreen initializes NCardGridSelectionScreen._cards = Array.Empty<CardModel>()
            // and populates its grid dynamically from _pile.Cards.Where(_filter) in UpdatePileContents()!
            var cards = (FGridCards?.GetValue(pileScr) as IReadOnlyList<CardModel>) ?? Array.Empty<CardModel>();
            if (cards.Count == 0 && pile != null)
            {
                cards = (filter != null ? pile.Cards.Where(filter) : pile.Cards).ToList();
            }
            var selected = (FPileSelected?.GetValue(pileScr) as IEnumerable<CardModel>) ?? Array.Empty<CardModel>();
            var prefs = FPilePrefs?.GetValue(pileScr) is CardSelectorPrefs pp ? pp : default;
            return EvaluateCombatPileSelect(s, me, cs, cards, pile, selected, prefs, ctx);
        }

        // 3. In-combat Discover / Grid selection (Toolbox, ChoicesParadox 5-pick-1, Discovery, Potions, Exhume)
        if (inCombat && topOverlay is NChooseACardSelectionScreen chooseScr)
        {
            var cs = activeCs!;
            var cards = (FChooseCards?.GetValue(chooseScr) as IReadOnlyList<CardModel>) ?? Array.Empty<CardModel>();
            bool canSkip = FChooseCanSkip?.GetValue(chooseScr) is true;
            return EvaluateCombatDiscover(s, me, cs, cards, Array.Empty<CardModel>(), canSkip, ctx);
        }
        if (inCombat && topOverlay is NSimpleCardSelectScreen simpleCombatScr)
        {
            var cs = activeCs!;
            var cards = (FGridCards?.GetValue(simpleCombatScr) as IReadOnlyList<CardModel>) ?? Array.Empty<CardModel>();
            var selected = (FSimpleSelected?.GetValue(simpleCombatScr) as IEnumerable<CardModel>) ?? Array.Empty<CardModel>();
            var prefs = FSimplePrefs?.GetValue(simpleCombatScr) is CardSelectorPrefs sp ? sp : default;
            return EvaluateCombatDiscover(s, me, cs, cards, selected, prefs.Cancelable || prefs.MinSelect == 0, ctx);
        }

        // 4. Out-of-combat CardReward (3/4-pick-1 + Driftwood Reroll + Skip / PaelsWing)
        if (topOverlay is NCardRewardSelectionScreen rewScr)
        {
            var opts = (FRewardOpts?.GetValue(rewScr) as IReadOnlyList<CardCreationResult>) ?? Array.Empty<CardCreationResult>();
            var extra = (FRewardExtra?.GetValue(rewScr) as IReadOnlyList<CardRewardAlternative>) ?? Array.Empty<CardRewardAlternative>();
            var cards = opts.Select(o => o.Card).Where(c => c != null).ToList();
            bool canReroll = extra.Any(a => (a.OptionId ?? "").ToUpperInvariant().Contains("REROLL"));
            bool canSkip = extra.Count > 0;
            string? altSkipLabel = null;
            foreach (var a in extra)
            {
                string oid = (a.OptionId ?? "").ToUpperInvariant();
                if (oid.Contains("REROLL") || oid.Contains("SKIP")) continue;
                string t = E2Ev3Loc.FormatLoc(a.Title);
                if (!string.IsNullOrEmpty(t))
                {
                    altSkipLabel = E2Ev3Loc.T($"跳过 / {t}", $"Skip / {t}");
                    break;
                }
            }
            return EvaluateCardOffersAnyCount(s, me, cards, Array.Empty<CardModel>(), canSkip, canReroll, 1, E2Ev3Loc.T("选牌奖励", "Card Reward"), altSkipLabel);
        }

        // 5. Out-of-combat ChooseACard / SimpleCardSelect (BrainLeech 5-pick-1, RoomFullOfCheese 8-pick-2, etc.)
        if (!inCombat && topOverlay is NChooseACardSelectionScreen oocChoose)
        {
            var cards = (FChooseCards?.GetValue(oocChoose) as IReadOnlyList<CardModel>) ?? Array.Empty<CardModel>();
            bool canSkip = FChooseCanSkip?.GetValue(oocChoose) is true;
            return EvaluateCardOffersAnyCount(s, me, cards, Array.Empty<CardModel>(), canSkip, false, 1, E2Ev3Loc.T($"事件选牌({cards.Count}选1)", $"Event Pick (1 of {cards.Count})"));
        }
        if (!inCombat && topOverlay is NSimpleCardSelectScreen oocSimple)
        {
            var cards = (FGridCards?.GetValue(oocSimple) as IReadOnlyList<CardModel>) ?? Array.Empty<CardModel>();
            var selected = (FSimpleSelected?.GetValue(oocSimple) as IEnumerable<CardModel>) ?? Array.Empty<CardModel>();
            var prefs = FSimplePrefs?.GetValue(oocSimple) is CardSelectorPrefs sp ? sp : default;
            int selCnt = selected.Count();
            int rem = Math.Max(1, prefs.MaxSelect - selCnt);
            bool canSkip = prefs.Cancelable || selCnt >= prefs.MinSelect;
            return EvaluateCardOffersAnyCount(s, me, cards, selected, canSkip, false, rem, E2Ev3Loc.T($"事件选牌({cards.Count}选{prefs.MaxSelect},剩{rem})", $"Event Pick ({prefs.MaxSelect} of {cards.Count}, {rem} left)"));
        }

        // 6. ScrollBoxes 2-pick-1 Bundle Selection
        if (topOverlay is NChooseABundleSelectionScreen bundleScr)
        {
            var bundles = (FBundleList?.GetValue(bundleScr) as IReadOnlyList<IReadOnlyList<CardModel>>) ?? Array.Empty<IReadOnlyList<CardModel>>();
            bool canSkip = FBundleCanSkip?.GetValue(bundleScr) is true;
            return EvaluateBundles(s, me, bundles, canSkip);
        }

        // 7. Out-of-combat Deck Selection (Smith, Remove, Transform, Astrolabe, DollysMirror, Claws, PaelsTooth, Enchant)
        if (topOverlay is NDeckUpgradeSelectScreen upgScr)
        {
            var cards = (FGridCards?.GetValue(upgScr) as IReadOnlyList<CardModel>) ?? Array.Empty<CardModel>();
            var sel = (FDeckUpgSelected?.GetValue(upgScr) as IEnumerable<CardModel>) ?? Array.Empty<CardModel>();
            var prefs = FDeckUpgPrefs?.GetValue(upgScr) is CardSelectorPrefs p ? p : default;
            return EvaluateDeckSelect(s, me, cards, sel, purposeOverride: 1, enchant: null, enchantAmt: 0, prefs, ctx);
        }
        if (topOverlay is NDeckTransformSelectScreen trScr)
        {
            var cards = (FGridCards?.GetValue(trScr) as IReadOnlyList<CardModel>) ?? Array.Empty<CardModel>();
            var sel = (FDeckTrSelected?.GetValue(trScr) as IEnumerable<CardModel>) ?? Array.Empty<CardModel>();
            var prefs = FDeckTrPrefs?.GetValue(trScr) is CardSelectorPrefs p ? p : default;
            int purp = E2Ev3ScreenHooks.ActiveRelic is Astrolabe ? 6 : (E2Ev3ScreenHooks.ActiveRelic is Claws ? 7 : 3);
            return EvaluateDeckSelect(s, me, cards, sel, purposeOverride: purp, enchant: null, enchantAmt: 0, prefs, ctx);
        }
        if (topOverlay is NDeckEnchantSelectScreen enchScr)
        {
            var cards = (FGridCards?.GetValue(enchScr) as IReadOnlyList<CardModel>) ?? Array.Empty<CardModel>();
            var sel = (FDeckEnchSelected?.GetValue(enchScr) as IEnumerable<CardModel>) ?? Array.Empty<CardModel>();
            var prefs = FDeckEnchPrefs?.GetValue(enchScr) is CardSelectorPrefs p ? p : default;
            var ench = FDeckEnchModel?.GetValue(enchScr) as EnchantmentModel;
            int eAmt = FDeckEnchAmt?.GetValue(enchScr) is int ea ? ea : 1;
            return EvaluateDeckSelect(s, me, cards, sel, purposeOverride: 5, enchant: ench, enchantAmt: eAmt, prefs, ctx);
        }
        if (topOverlay is NDeckCardSelectScreen deckScr)
        {
            var cards = (FGridCards?.GetValue(deckScr) as IReadOnlyList<CardModel>) ?? Array.Empty<CardModel>();
            var sel = (FDeckSelected?.GetValue(deckScr) as IEnumerable<CardModel>) ?? Array.Empty<CardModel>();
            var prefs = FDeckPrefs?.GetValue(deckScr) is CardSelectorPrefs p ? p : default;
            return EvaluateDeckSelect(s, me, cards, sel, purposeOverride: 0, enchant: null, enchantAmt: 0, prefs, ctx);
        }

        return null;
    }

    /// <summary>
    /// Intentional rule alignment: in regular MerchantRoom, always throw FoulPotion (+100g) before shopping.
    /// </summary>
    public static AdviceResult? TryCheckShopFoulPotion(RunState s, Player me)
    {
        if (s.CurrentRoom is not MerchantRoom) return null;
        for (int sl = 0; sl < me.PotionSlots.Count; sl++)
        {
            if (me.PotionSlots[sl] is FoulPotion fp)
            {
                string fpName = E2Ev3Loc.PotionName(fp, sl);
                return new AdviceResult(
                    E2Ev3Loc.T("商店", "Shop"),
                    -1f,
                    E2Ev3Loc.T($"优先向商人扔掉 槽位 {sl + 1} 的 {fpName} (+100金)", $"Throw {fpName} (Slot {sl + 1}, +100g) at Merchant first"),
                    new List<RankedOption> { new(E2Ev3Loc.T($"扔掉 {fpName} (槽{sl + 1}, +100金)", $"Throw {fpName} (Slot {sl + 1}, +100g)"), 100f, 1.0f, EnvActId: 400 + sl, PotionSlot: sl) });
            }
        }
        return null;
    }

    // -------------------------------------------------------------------------
    // 1. In-Combat Hand Select (Armaments, TrueGrit+, BurningPact, Purity, GamblingChip, ToastyMittens, Warcry, ThinkingAhead)
    // -------------------------------------------------------------------------
    public static AdviceResult EvaluateCombatHandSelect(
        RunState s, Player me, CombatState cs,
        IReadOnlyList<CardModel> alreadySelected,
        Func<CardModel, bool>? filter,
        CardSelectorPrefs prefs,
        ActiveSelectContext? ctx,
        bool forceUpgrade = false)
    {
        // If we have already selected MaxSelect cards (waiting for manual confirmation button),
        // immediately recommend Confirm so neither HUD nor auto-play swaps/ping-pongs selected cards!
        if (prefs.MaxSelect > 0 && alreadySelected.Count >= prefs.MaxSelect)
        {
            string confirmLbl = E2Ev3Loc.T("确认提交选择", "Confirm Selection");
            return new AdviceResult(E2Ev3Loc.T("手牌选择", "Hand Choice"), -1f, confirmLbl,
                new List<RankedOption> { new(confirmLbl, 100f, 1.0f, EnvActId: 310, IsSkipOrDone: true) });
        }

        bool use2pChoice = s.Players.Count == 2 && Coop.CoopNativeCore.IsLoaded;
        var selSet = new HashSet<CardModel>(alreadySelected, ReferenceEqualityComparer.Instance);
        string srcPre = (ctx?.Source?.Id.Entry ?? "").ToUpperInvariant();
        string pkPre = (ctx?.PromptKey ?? prefs.Prompt?.LocEntryKey ?? "").ToUpperInvariant();
        bool isSculptingMulti = srcPre.Contains("SCULPTING_STRIKE") || pkPre.Contains("SCULPTING_STRIKE");

        if (use2pChoice)
        {
            _handList.Clear();
            var hCards2p = me.PlayerCombatState?.Hand?.Cards;
            if (hCards2p != null)
            {
                for (int i = 0; i < hCards2p.Count && i < 10; i++) _handList.Add(hCards2p[i]);
            }
        }
        else
        {
            LiveSyncState cb = default;
            LiveSyncStateExt ext = default;
            FillCombat(s, me, cs, ref cb, ref ext, _handList, _enemyList);
            // Multi-select in-combat hand choices:
            // - For SculptingStrike+ (v0.115.0), already-selected cards STAY in hand with CF_ETHEREAL (bit 1 = 2)!
            // - For Discard/Exhaust multi-select (GamblingChip/GamblersBrew/Ashwater/Purity), remove already-selected cards!
            if (selSet.Count > 0 && _handList.Any(c => selSet.Contains(c)))
            {
                if (isSculptingMulti)
                {
                    for (int h0 = 0; h0 < _handList.Count && h0 < 10; h0++)
                    {
                        if (selSet.Contains(_handList[h0])) cb.hand_flags[h0] |= 2; // CF_ETHEREAL
                    }
                }
                else
                {
                    var newHandList = new List<CardModel>(_handList.Count);
                    int w = 0;
                    for (int h0 = 0; h0 < _handList.Count && h0 < 10; h0++)
                    {
                        if (selSet.Contains(_handList[h0])) continue;
                        newHandList.Add(_handList[h0]);
                        cb.hand_ids[w] = cb.hand_ids[h0];
                        cb.hand_flags[w] = cb.hand_flags[h0];
                        cb.hand_cost_override[w] = cb.hand_cost_override[h0];
                        ext.hand_cost_delta[w] = ext.hand_cost_delta[h0];
                        cb.hand_misc[w] = cb.hand_misc[h0];
                        cb.hand_afflictions[w] = cb.hand_afflictions[h0];
                        cb.hand_enchant[w] = cb.hand_enchant[h0];
                        w++;
                    }
                    _handList.Clear();
                    _handList.AddRange(newHandList);
                    cb.hand_count = (byte)w;
                }
            }
            LiveRunSyncState r = default;
            FillRunBase(s, me, ref r, 0); // PHASE_COMBAT = 0
            SyncLiveRun(_rsPtr, s, me, ref r, (IntPtr)(&cb), (IntPtr)(&ext), handCardsOverride: _handList);
        }

        string src = (ctx?.Source?.Id.Entry ?? "").ToUpperInvariant();
        string pk = (ctx?.PromptKey ?? prefs.Prompt?.LocEntryKey ?? "").ToUpperInvariant();
        string pm = (ctx?.Method ?? "").ToUpperInvariant();

        // Exact C++ enum ChoiceMode (state.hpp):
        // 1=EXHAUST_HAND, 2=UPGRADE_HAND, 5=ASHWATER_EXHAUST, 6=GAMBLERS_BREW, 8=TOUCH_OF_INSANITY,
        // 11=DISCARD_HAND, 12=HAND_TRICK_SLY, 13=NIGHTMARE_HAND, 14=ENTROPY_HAND,
        // 15=FLORESCENCE, 18=HERMIT_HAND, 23=SCULPTING_STRIKE, 24=SNAP_RETAIN, 25=TRANSFIGURE
        bool canFinish = prefs.Cancelable || alreadySelected.Count >= prefs.MinSelect;
        int mode;
        int pendingDraw = 0;
        int pendingStr = 0;
        int pendingCurseRank = 0;
        if (src.Contains("FLORESCENCE"))
        {
            mode = 15; // CHOICE_FLORESCENCE
            int flUpg = 0;
            foreach (var h in CombatManager.Instance.History.Entries)
            {
                if (h is MegaCrit.Sts2.Core.Combat.History.Entries.CardPlayStartedEntry cpsFl &&
                    cpsFl.CardPlay.Card.Owner == me && cpsFl.CardPlay.Card.Id.Entry == "FLORESCENCE")
                    flUpg = cpsFl.CardPlay.Card.IsUpgraded ? 1 : 0;
            }
            pendingStr = flUpg;
        }
        else if (src.Contains("THE_HERMIT") || src.Contains("HERMIT"))
            mode = 18; // CHOICE_HERMIT_HAND
        else if (src.Contains("SCULPTING_STRIKE") || pk.Contains("SCULPTING_STRIKE"))
        {
            mode = 23; // CHOICE_SCULPTING_STRIKE (add Ethereal; v0.115.0: upg selects 2 cards!)
            pendingDraw = Math.Clamp(Math.Max(1, prefs.MaxSelect - alreadySelected.Count), 1, 10);
        }
        else if (src == "SNAP" || src.Contains("SNAP") || pk.StartsWith("SNAP."))
            mode = 24; // CHOICE_SNAP_RETAIN (add Retain)
        else if (src.Contains("TRANSFIGURE") || pk.Contains("TRANSFIGURE"))
            mode = 25; // CHOICE_TRANSFIGURE (+1 combat cost & +1 BaseReplayCount)
        else if (src.Contains("BEGONE") || pk.Contains("BEGONE"))
        {
            mode = 26; // CHOICE_BEGONE (transform to MinionStrike / +)
            int bgUpg = 0;
            foreach (var h in CombatManager.Instance.History.Entries)
            {
                if (h is MegaCrit.Sts2.Core.Combat.History.Entries.CardPlayStartedEntry cpsBg &&
                    cpsBg.CardPlay.Card.Owner == me && cpsBg.CardPlay.Card.Id.Entry == "BEGONE")
                    bgUpg = cpsBg.CardPlay.Card.IsUpgraded ? 1 : 0;
            }
            pendingStr = bgUpg;
        }
        else if (src.Contains("GUARDS") || pk.Contains("GUARDS"))
        {
            mode = 28; // CHOICE_GUARDS (optional multi-transform to MinionSacrifice / +)
            int gdUpg = 0;
            foreach (var h in CombatManager.Instance.History.Entries)
            {
                if (h is MegaCrit.Sts2.Core.Combat.History.Entries.CardPlayStartedEntry cpsGd &&
                    cpsGd.CardPlay.Card.Owner == me && cpsGd.CardPlay.Card.Id.Entry == "GUARDS")
                    gdUpg = cpsGd.CardPlay.Card.IsUpgraded ? 1 : 0;
            }
            pendingStr = gdUpg;
        }
        else if (src.Contains("GLIMMER") || src.Contains("PHOTON_CUT") || pk.Contains("GLIMMER") || pk.Contains("PHOTON_CUT"))
            mode = 29; // CHOICE_PUT_ON_TOP_HAND
        else if (src.Contains("HEIRLOOM_HAMMER") || pk.Contains("HEIRLOOM_HAMMER"))
            mode = 30; // CHOICE_HEIRLOOM_HAMMER
        else if (src.Contains("DECISIONS_DECISIONS") || pk.Contains("DECISIONS_DECISIONS"))
            mode = 31; // CHOICE_DECISIONS_DECISIONS
        else if (src.Contains("SCAVENGE") || pk.Contains("SCAVENGE"))
        {
            mode = 33; // CHOICE_SCAVENGE (exhaust 1 hand card -> +2/+3 Energy next turn)
            int scUpg = 0;
            if (ctx?.Source is CardModel scSrcCard && scSrcCard.Id.Entry == "SCAVENGE")
            {
                scUpg = scSrcCard.IsUpgraded ? 1 : 0;
            }
            else
            {
                foreach (var h in CombatManager.Instance.History.Entries)
                {
                    if (h is MegaCrit.Sts2.Core.Combat.History.Entries.CardPlayStartedEntry cpsSc &&
                        cpsSc.CardPlay.Card.Owner == me && cpsSc.CardPlay.Card.Id.Entry == "SCAVENGE")
                        scUpg = cpsSc.CardPlay.Card.IsUpgraded ? 1 : 0;
                }
            }
            pendingStr = scUpg > 0 ? 3 : 2;
        }
        else if (src.Contains("TYRANNY") || pk.Contains("TYRANNY"))
        {
            mode = 1; // CHOICE_EXHAUST_HAND (Tyranny start-of-turn exact-count exhaust; C++ reads pending_curse_rank!)
            pendingCurseRank = Math.Clamp(Math.Max(1, prefs.MaxSelect - alreadySelected.Count), 1, 10);
        }
        else if (src.Contains("NIGHTMARE"))
            mode = 13; // CHOICE_NIGHTMARE_HAND
        else if (src.Contains("HAND_TRICK"))
            mode = 12; // CHOICE_HAND_TRICK_SLY
        else if (src.Contains("ENTROPY"))
            mode = 14; // CHOICE_ENTROPY_HAND
        else if (forceUpgrade || pk == "TO_UPGRADE" || pm.Contains("UPGRADE") || src.Contains("ARMAMENTS") ||
            src.Contains("DUAL_WIELD") || src.Contains("THINKING_AHEAD") || src.Contains("WARCRY") ||
            src.Contains("FORETHOUGHT") || src.Contains("SETUP"))
            mode = 2; // CHOICE_UPGRADE_HAND
        else if (pk == "TO_DISCARD" || pm.Contains("DISCARD") || src.Contains("GAMBL"))
        {
            if (src.Contains("GAMBL") || canFinish)
                mode = 6; // CHOICE_GAMBLERS_BREW (optional multi-discard: GamblersBrew & GamblingChip)
            else
            {
                mode = 11; // CHOICE_DISCARD_HAND (Silent exact-count discard: Acrobatics, Prepared, Survivor, etc.)
                pendingDraw = Math.Clamp(Math.Max(1, prefs.MaxSelect - alreadySelected.Count), 1, 10);
            }
        }
        else if (src.Contains("TOUCH_OF_INSANITY"))
            mode = 8; // CHOICE_TOUCH_OF_INSANITY
        else if (src.Contains("ASHWATER") || src.Contains("PURITY") || prefs.MaxSelect > 1)
            mode = 5; // CHOICE_ASHWATER_EXHAUST
        else
            mode = 1; // CHOICE_EXHAUST_HAND (ToastyMittens, TrueGrit+, BurningPact, etc.)

        LiveCombatChoiceSync chs = default;
        chs.mode = mode;
        chs.pending_draw = pendingDraw;
        chs.pending_str = pendingStr;
        chs.pending_curse_rank = pendingCurseRank;
        int nCand = 0;
        var candByHandIdx = new Dictionary<int, CardModel>();
        for (int hi = 0; hi < _handList.Count && hi < 10 && nCand < 47; hi++)
        {
            var hc = _handList[hi];
            if (selSet.Contains(hc)) continue;
            if (filter != null && !filter(hc)) continue;
            chs.candidates[nCand++] = (byte)hi;
            candByHandIdx[hi] = hc;
        }
        if (nCand == 0 && (canFinish || alreadySelected.Count > 0))
        {
            string confirmLbl = E2Ev3Loc.T("确认提交选择", "Confirm Selection");
            return new AdviceResult(E2Ev3Loc.HandChoiceModeTag(mode), -1f, confirmLbl,
                new List<RankedOption> { new(confirmLbl, 100f, 1.0f, EnvActId: 310, IsSkipOrDone: true) });
        }
        if (canFinish && (mode == 5 || mode == 6 || mode == 28 || prefs.MaxSelect > 1 || prefs.MinSelect == 0))
            chs.candidates[nCand++] = 0xFF;
        chs.num_candidates = nCand;
        int nc = 0;
        float vWin = -1f;
        int guardPruned = 0;
        byte[] keepGuard;
        if (use2pChoice)
        {
            if (!EvalCombatChoice2p(s, me, ref chs, out nc, out vWin, isSculptingMulti ? selSet : null))
                return new AdviceResult(E2Ev3Loc.HandChoiceModeTag(mode), -1f, "", new List<RankedOption>());
            keepGuard = new byte[Math.Max(1, Math.Min(nc, 64))];
            for (int i = 0; i < keepGuard.Length; i++) keepGuard[i] = 1;
        }
        else
        {
            EnsureRunStatePtr();
            if (!SelectActiveNet(me, out _) || _net == IntPtr.Zero || _rsPtr == IntPtr.Zero)
                return new AdviceResult(E2Ev3Loc.HandChoiceModeTag(mode), -1f, "", new List<RankedOption>());
            e2e_v2_sync_live_choice(_rsPtr, ref chs);
            e2e_v2_eval_run_state(_rsPtr, _net, out _, out _, out nc, _candActs, _candSem, _candProbs, _candLogits, out vWin, out _, out _);
            int nEvalG = Math.Min(nc, 64);
            keepGuard = new byte[Math.Max(1, nEvalG)];
            if (nEvalG > 1)
            {
                try { guardPruned = e2e_v2_apply_choice_guard(_rsPtr, nEvalG, _candActs, keepGuard); }
                catch { for (int i = 0; i < nEvalG; i++) keepGuard[i] = 1; }
            }
            else if (nEvalG == 1)
            {
                keepGuard[0] = 1;
            }
        }
        int nEval = Math.Min(nc, 64);

        var ranked = new List<RankedOption>();
        for (int k = 0; k < nEval; k++)
        {
            int act = _candActs[k];
            bool pruned = guardPruned > 0 && keepGuard[k] == 0;
            float score = pruned ? (-1000f + _candLogits[k]) : _candLogits[k];
            float prob = pruned ? 0.001f : _candProbs[k];
            if (act == 310)
            {
                ranked.Add(new RankedOption(E2Ev3Loc.T("完成确认 / 停止选择", "Confirm / Done"), score, prob, EnvActId: act, IsSkipOrDone: true));
            }
            else if (act >= 300 && act < 310 && candByHandIdx.TryGetValue(act - 300, out var hc))
            {
                string lbl = pruned ? $"{CardLabel(hc)} [{E2Ev3Loc.T("护卫剪枝", "Pruned")}]" : CardLabel(hc);
                ranked.Add(new RankedOption(lbl, score, prob, Card: hc, EnvActId: act));
            }
        }
        ranked.Sort((a, b) => b.Score.CompareTo(a.Score));
        string topDesc = ranked.Count > 0 ? $"{ranked[0].Label} ({ranked[0].Prob:P0})" : E2Ev3Loc.T("无候选", "None");
        return new AdviceResult(E2Ev3Loc.HandChoiceModeTag(mode), vWin, $"{E2Ev3Loc.T("推荐", "Best")}: {topDesc} | {E2Ev3Loc.T("胜率", "Win")}={vWin:P1}", ranked);
    }

    // -------------------------------------------------------------------------
    // 2. In-Combat Pile Select (Headbutt, LiquidMemories, SecretTechnique/Weapon, SeekerStrike, DropletOfPrecognition)
    // -------------------------------------------------------------------------
    public static AdviceResult EvaluateCombatPileSelect(
        RunState s, Player me, CombatState cs,
        IReadOnlyList<CardModel> cards, CardPile? pile,
        IEnumerable<CardModel> alreadySelected, CardSelectorPrefs prefs, ActiveSelectContext? ctx)
    {
        bool use2pChoice = s.Players.Count == 2 && Coop.CoopNativeCore.IsLoaded;
        if (!use2pChoice) SyncCombatIntoRun(s, me, cs);
        string src = (ctx?.Source?.Id.Entry ?? "").ToUpperInvariant();
        string pk = (ctx?.PromptKey ?? prefs.Prompt?.LocEntryKey ?? "").ToUpperInvariant();
        var pcs = me.PlayerCombatState!;
        var selSet = new HashSet<CardModel>(alreadySelected, ReferenceEqualityComparer.Instance);
        var avail = cards.Where(c => !selSet.Contains(c)).ToList();

        int tutorInFlight = 0;
        if (s.Players.Count == 2)
        {
            foreach (var h in CombatManager.Instance.History.Entries)
            {
                if (h is MegaCrit.Sts2.Core.Combat.History.Entries.CardPlayStartedEntry cpsT &&
                    cpsT.CardPlay.Card.Owner != me && cpsT.CardPlay.Card.Id.Entry == "TUTOR")
                    tutorInFlight++;
                else if (h is MegaCrit.Sts2.Core.Combat.History.Entries.CardPlayFinishedEntry cpfT &&
                         cpfT.CardPlay.Card.Owner != me && cpfT.CardPlay.Card.Id.Entry == "TUTOR" && tutorInFlight > 0)
                    tutorInFlight--;
            }
        }
        bool isTutor = src.Contains("TUTOR") || pk.Contains("TUTOR") || (tutorInFlight > 0 && (pile == null || pile.Type == PileType.Draw));
        bool isDraw = isTutor || pile?.Type == PileType.Draw || src.Contains("DROPLET") || src.Contains("SECRET") ||
                      src.Contains("SEEKER") || src.Contains("STRATAGEM") || src.Contains("KI_CHANT") ||
                      src.Contains("LOCKED_IN") || src.Contains("CLEANSE") || src.Contains("SEANCE") ||
                      src.Contains("CHARGE") || src.Contains("FOREGONE_CONCLUSION") ||
                      (pile == null && (pk == "TO_EXHAUST" || pk == "TO_TRANSFORM"));
        bool isLiquidMem = src.Contains("LIQUID_MEMORIES");
        // Exact C++ enum ChoiceMode (state.hpp):
        // 3=HEADBUTT_DISCARD, 7=LIQUID_MEMORIES, 9=DROPLET_PRECOG, 16=KICHANT, 17=LOCKED_IN,
        // 19=GRAVEBLAST, 20=DREDGE, 21=CLEANSE, 22=SEANCE, 27=CHARGE, 32=FOREGONE_CONCLUSION, 34=HOLOGRAM, 35=TUTOR
        int mode;
        int chargeUpg = 0;
        if (isTutor)
        {
            mode = 35; // CHOICE_TUTOR (2P: ally selects 1 card from their draw pile -> hand)
        }
        else if (isDraw)
        {
            int chargeInFlight = 0, seanceInFlight = 0;
            foreach (var h in CombatManager.Instance.History.Entries)
            {
                if (h is MegaCrit.Sts2.Core.Combat.History.Entries.CardPlayStartedEntry cpsP && cpsP.CardPlay.Card.Owner == me)
                {
                    string eid = cpsP.CardPlay.Card.Id.Entry;
                    if (eid == "CHARGE") { chargeInFlight++; chargeUpg = cpsP.CardPlay.Card.IsUpgraded ? 1 : 0; }
                    else if (eid == "SEANCE") seanceInFlight++;
                }
                else if (h is MegaCrit.Sts2.Core.Combat.History.Entries.CardPlayFinishedEntry cpfP && cpfP.CardPlay.Card.Owner == me)
                {
                    string eid = cpfP.CardPlay.Card.Id.Entry;
                    if (eid == "CHARGE" && chargeInFlight > 0) chargeInFlight--;
                    else if (eid == "SEANCE" && seanceInFlight > 0) seanceInFlight--;
                }
            }
            if (src.Contains("KI_CHANT") || pk.Contains("KI_CHANT")) mode = 16;
            else if (src.Contains("LOCKED_IN") || pk.Contains("LOCKED_IN")) mode = 17;
            else if (src.Contains("CLEANSE") || pk.Contains("EXHAUST")) mode = 21;
            else if (src.Contains("CHARGE") || pk.Contains("CHARGE") ||
                     (pk.Contains("TRANSFORM") && (chargeInFlight > 0 || (seanceInFlight == 0 && !src.Contains("SEANCE") && IsRegent(me)))))
                mode = 27;
            else if (src.Contains("FOREGONE_CONCLUSION") || pk.Contains("FOREGONE_CONCLUSION")) mode = 32;
            else if (src.Contains("SEANCE") || pk.Contains("TRANSFORM")) mode = 22;
            else mode = 9;
        }
        else
        {
            if (isLiquidMem) mode = 7;
            else if (src.Contains("GRAVEBLAST") || pk.Contains("GRAVEBLAST")) mode = 19;
            else if (src.Contains("DREDGE") || pk.Contains("DREDGE")) mode = 20;
            else if (src.Contains("HOLOGRAM") || pk.Contains("HOLOGRAM")) mode = 34;
            else mode = 3;
        }

        var refPile = isDraw ? pcs.DrawPile.Cards : pcs.DiscardPile.Cards;
        // Fallback only if UI passed empty cards list (e.g. before grid populate); never pull filtered-out cards when avail is empty!
        if (cards.Count == 0 && refPile.Count > 0)
            avail = refPile.Where(c => !selSet.Contains(c)).ToList();
        // Multi-select combat pile screen (e.g. Dredge up to 3, Charge 2, ForegoneConclusion): once MaxSelect or all displayed cards are selected, recommend Confirm!
        if ((prefs.MaxSelect > 0 && selSet.Count >= prefs.MaxSelect) || (avail.Count == 0 && selSet.Count > 0))
        {
            string confirmLbl = E2Ev3Loc.T("确认提交选择", "Confirm Selection");
            return new AdviceResult(E2Ev3Loc.PileChoiceModeTag(mode), -1f, confirmLbl,
                new List<RankedOption> { new(confirmLbl, 100f, 1.0f, EnvActId: 310, IsSkipOrDone: true) });
        }

        LiveCombatChoiceSync chs = default;
        chs.mode = mode;
        if (mode == 16)
            chs.pending_draw = Math.Clamp(avail.Count, 1, 10);
        else if (mode == 20 || mode == 27 || mode == 32)
            chs.pending_draw = Math.Clamp(Math.Max(1, prefs.MaxSelect - selSet.Count), 1, 10);
        if (mode == 27)
            chs.pending_str = chargeUpg;
        int nCand = 0;
        var matched = new List<CardModel>();
        foreach (var c in avail)
        {
            if (nCand >= 48) break;
            int pi = -1;
            for (int j = 0; j < refPile.Count; j++)
                if (ReferenceEquals(refPile[j], c)) { pi = j; break; }
            if (pi >= 0 && pi < 80)
            {
                chs.candidates[nCand++] = (byte)pi;
                matched.Add(c);
            }
        }
        chs.num_candidates = nCand;
        int nc = 0;
        float vWin = -1f;
        if (use2pChoice)
        {
            if (!EvalCombatChoice2p(s, me, ref chs, out nc, out vWin))
                return new AdviceResult(E2Ev3Loc.PileChoiceModeTag(mode), -1f, "", new List<RankedOption>());
        }
        else
        {
            EnsureRunStatePtr();
            if (!SelectActiveNet(me, out _) || _net == IntPtr.Zero || _rsPtr == IntPtr.Zero)
                return new AdviceResult(E2Ev3Loc.PileChoiceModeTag(mode), -1f, "", new List<RankedOption>());
            e2e_v2_sync_live_choice(_rsPtr, ref chs);
            e2e_v2_eval_run_state(_rsPtr, _net, out _, out _, out nc, _candActs, _candSem, _candProbs, _candLogits, out vWin, out _, out _);
        }

        var ranked = new List<RankedOption>();
        for (int k = 0; k < Math.Min(nc, 64); k++)
        {
            int act = _candActs[k];
            if (act >= 300 && act < 300 + matched.Count)
            {
                var c = matched[act - 300];
                ranked.Add(new RankedOption(CardLabel(c), _candLogits[k], _candProbs[k], Card: c, EnvActId: act));
            }
        }
        ranked.Sort((a, b) => b.Score.CompareTo(a.Score));
        string topDesc = ranked.Count > 0 ? $"{ranked[0].Label} ({ranked[0].Prob:P0})" : E2Ev3Loc.T("无候选", "None");
        return new AdviceResult(E2Ev3Loc.PileChoiceModeTag(mode), vWin, $"{E2Ev3Loc.T("推荐", "Best")}: {topDesc} | {E2Ev3Loc.T("胜率", "Win")}={vWin:P1}", ranked);
    }

    // -------------------------------------------------------------------------
    // 3. In-Combat Discover / Grid Select (Toolbox, ChoicesParadox 5-pick-1, Discovery, Potions, Exhume)
    // -------------------------------------------------------------------------
    public static AdviceResult EvaluateCombatDiscover(
        RunState s, Player me, CombatState cs,
        IReadOnlyList<CardModel> cards, IEnumerable<CardModel> alreadySelected,
        bool canSkip, ActiveSelectContext? ctx)
    {
        bool use2pChoice = s.Players.Count == 2 && Coop.CoopNativeCore.IsLoaded;
        if (!use2pChoice)
        {
            EnsureRunStatePtr();
            if (!SelectActiveNet(me, out _) || _net == IntPtr.Zero || _rsPtr == IntPtr.Zero)
                return new AdviceResult(E2Ev3Loc.T("发现选牌", "Discover"), -1f, "", new List<RankedOption>());
            SyncCombatIntoRun(s, me, cs);
        }
        string src = (ctx?.Source?.Id.Entry ?? "").ToUpperInvariant();
        string pk = (ctx?.PromptKey ?? "").ToUpperInvariant();
        var selSet = new HashSet<CardModel>(alreadySelected, ReferenceEqualityComparer.Instance);
        var avail = cards.Where(c => !selSet.Contains(c)).ToList();

        // Knowledge Demon curse choice (CHOICE_KNOWLEDGE_CURSE = 4): DISINTEGRATION vs MIND_ROT/SLOTH/WASTE_AWAY
        if (src.Contains("KNOWLEDGE") || avail.Any(c => c.Id.Entry == "DISINTEGRATION"))
        {
            LiveCombatChoiceSync chsK = default;
            chsK.mode = 4; // CHOICE_KNOWLEDGE_CURSE
            int kdRank = -1;
            foreach (var cm0 in avail)
            {
                if (cm0.Id.Entry == "MIND_ROT") { kdRank = 0; break; }
                if (cm0.Id.Entry == "SLOTH") { kdRank = 1; break; }
                if (cm0.Id.Entry == "WASTE_AWAY") { kdRank = 2; break; }
            }
            if (kdRank < 0)
            {
                kdRank = 0;
                foreach (var pw in me.Creature.Powers)
                    if (pw.Id.Entry == "DISINTEGRATION_POWER" || pw.Id.Entry == "MIND_ROT_POWER" || pw.Id.Entry == "SLOTH_POWER" || pw.Id.Entry == "WASTE_AWAY_POWER")
                        kdRank++;
            }
            chsK.pending_curse_rank = Math.Clamp(kdRank, 0, 2);
            chsK.num_candidates = 2;
            chsK.candidates[0] = 0;
            chsK.candidates[1] = 1;
            int ncK;
            float vWinK;
            if (use2pChoice)
            {
                if (!EvalCombatChoice2p(s, me, ref chsK, out ncK, out vWinK))
                    return new AdviceResult(E2Ev3Loc.T("知识恶魔诅咒", "Knowledge Curse"), -1f, "", new List<RankedOption>());
            }
            else
            {
                e2e_v2_sync_live_choice(_rsPtr, ref chsK);
                e2e_v2_eval_run_state(_rsPtr, _net, out _, out _, out ncK, _candActs, _candSem, _candProbs, _candLogits, out vWinK, out _, out _);
            }
            var rankedK = new List<RankedOption>();
            var disintCard = avail.FirstOrDefault(c => c.Id.Entry == "DISINTEGRATION");
            var otherCard = avail.FirstOrDefault(c => c.Id.Entry != "DISINTEGRATION");
            for (int k = 0; k < Math.Min(ncK, 64); k++)
            {
                int act = _candActs[k];
                var c = act == 300 ? disintCard : otherCard;
                if (c != null)
                    rankedK.Add(new RankedOption(CardLabel(c), _candLogits[k], _candProbs[k], Card: c, EnvActId: act));
            }
            rankedK.Sort((a, b) => b.Score.CompareTo(a.Score));
            string topK = rankedK.Count > 0 ? $"{rankedK[0].Label} ({rankedK[0].Prob:P0})" : E2Ev3Loc.T("无候选", "None");
            return new AdviceResult(E2Ev3Loc.T("知识恶魔诅咒", "Knowledge Curse"), vWinK, $"{E2Ev3Loc.T("推荐", "Best")}: {topK} | {E2Ev3Loc.T("胜率", "Win")}={vWinK:P1}", rankedK);
        }

        var exhPile = me.PlayerCombatState!.ExhaustPile.Cards;
        var meActiveRelic = E2Ev3ScreenHooks.GetActiveRelic(me);
        bool isExhume = src.Contains("EXHUME") || avail.Any(c => exhPile.Contains(c));
        bool isToolbox = src.Contains("TOOLBOX") || meActiveRelic is Toolbox ||
            (cs.RoundNumber == 1 && avail.Count == 3 && me.Relics.Any(r => !r.IsMelted && r is Toolbox));
        bool isParadox = src.Contains("CHOICES_PARADOX") || pk.Contains("CHOICES_PARADOX") || meActiveRelic is ChoicesParadox ||
            (cs.RoundNumber == 1 && avail.Count == 5 && me.Relics.Any(r => !r.IsMelted && r is ChoicesParadox));
        int quasarInFlight = 0;
        foreach (var h in CombatManager.Instance.History.Entries)
        {
            if (h is MegaCrit.Sts2.Core.Combat.History.Entries.CardPlayStartedEntry cpsQ &&
                cpsQ.CardPlay.Card.Owner == me && cpsQ.CardPlay.Card.Id.Entry == "QUASAR")
                quasarInFlight++;
            else if (h is MegaCrit.Sts2.Core.Combat.History.Entries.CardPlayFinishedEntry cpfQ &&
                     cpfQ.CardPlay.Card.Owner == me && cpfQ.CardPlay.Card.Id.Entry == "QUASAR" && quasarInFlight > 0)
                quasarInFlight--;
        }
        bool isQuasar = src.Contains("QUASAR") || pk.Contains("QUASAR") || quasarInFlight > 0;
        bool normalCost = isToolbox || isParadox || isExhume || isQuasar;

        var upgGrp = avail.Where(c => c.IsUpgraded).ToList();
        var baseGrp = avail.Where(c => !c.IsUpgraded).ToList();
        var ranked = new List<RankedOption>();
        float vWinOut = -1f;

        if ((upgGrp.Count == 0 && baseGrp.Count <= 3) || (baseGrp.Count == 0 && upgGrp.Count <= 3))
        {
            var grp = upgGrp.Count > 0 ? upgGrp : baseGrp;
            bool isUpg = upgGrp.Count > 0;
            LiveCombatChoiceSync chs = default;
            chs.mode = 10;
            if (isQuasar) chs.pending_draw = 2;
            else if (normalCost) chs.pending_draw = 1;
            if (isUpg) chs.pending_exhaust = 1;
            for (int j = 0; j < grp.Count; j++) { chs.discover_ids[j] = CardIdOf(grp[j]); chs.candidates[j] = (byte)j; }
            int nCandD = grp.Count;
            if (canSkip && nCandD < 48)
                chs.candidates[nCandD++] = 0xFF;
            chs.num_candidates = nCandD;
            int nc;
            if (use2pChoice)
            {
                if (!EvalCombatChoice2p(s, me, ref chs, out nc, out vWinOut)) nc = 0;
            }
            else
            {
                e2e_v2_sync_live_choice(_rsPtr, ref chs);
                e2e_v2_eval_run_state(_rsPtr, _net, out _, out _, out nc, _candActs, _candSem, _candProbs, _candLogits, out vWinOut, out _, out _);
            }
            for (int k = 0; k < Math.Min(nc, 64); k++)
            {
                int act = _candActs[k];
                if (act >= 300 && act < 300 + grp.Count)
                    ranked.Add(new RankedOption(CardLabel(grp[act - 300]), _candLogits[k], _candProbs[k], Card: grp[act - 300], EnvActId: act));
                else if (canSkip && act == 300 + grp.Count)
                    ranked.Add(new RankedOption(E2Ev3Loc.T("跳过选择", "Skip"), _candLogits[k], _candProbs[k], EnvActId: act, IsSkipOrDone: true));
            }
        }
        else
        {
            // >3 cards (e.g. ChoicesParadox 5-pick-1, multi-Exhume) or mixed upgrade state:
            // Anchor-calibrate every card against character's basic Strike in slot 0 so all N cards share ONE logit scale!
            int anchorCid = IsDefect(me) ? E2Ev3Ids.Cards["STRIKE_DEFECT"]
                : (IsRegent(me) ? E2Ev3Ids.Cards["STRIKE_REGENT"]
                : (IsNecrobinder(me) ? E2Ev3Ids.Cards["STRIKE_NECROBINDER"]
                : (IsFool(me) ? E2Ev3Ids.Cards["STRIKE_FOOL"]
                : (IsSilent(me) ? E2Ev3Ids.Cards["STRIKE_SILENT"] : E2Ev3Ids.Cards["STRIKE_IRONCLAD"]))));
            foreach (var (grp, isUpg) in new[] { (upgGrp, true), (baseGrp, false) })
            {
                for (int off = 0; off < grp.Count; off += 2)
                {
                    int cnt = Math.Min(2, grp.Count - off);
                    LiveCombatChoiceSync chs = default;
                    chs.mode = 10;
                    if (isQuasar) chs.pending_draw = 2;
                    else if (normalCost) chs.pending_draw = 1;
                    if (isUpg) chs.pending_exhaust = 1;
                    chs.discover_ids[0] = anchorCid;
                    chs.candidates[0] = 0;
                    for (int j = 0; j < cnt; j++)
                    {
                        chs.discover_ids[1 + j] = CardIdOf(grp[off + j]);
                        chs.candidates[1 + j] = (byte)(1 + j);
                    }
                    chs.num_candidates = 1 + cnt;
                    int nc;
                    float vwB;
                    if (use2pChoice)
                    {
                        if (!EvalCombatChoice2p(s, me, ref chs, out nc, out vwB)) continue;
                    }
                    else
                    {
                        e2e_v2_sync_live_choice(_rsPtr, ref chs);
                        e2e_v2_eval_run_state(_rsPtr, _net, out _, out _, out nc, _candActs, _candSem, _candProbs, _candLogits, out vwB, out _, out _);
                    }
                    vWinOut = vwB;
                    float anchorL = 0f;
                    for (int k = 0; k < Math.Min(nc, 64); k++) if (_candActs[k] == 300) anchorL = _candLogits[k];
                    for (int k = 0; k < Math.Min(nc, 64); k++)
                    {
                        int act = _candActs[k];
                        if (act >= 301 && act <= 300 + cnt)
                        {
                            var c = grp[off + (act - 301)];
                            ranked.Add(new RankedOption(CardLabel(c), _candLogits[k] - anchorL + (isUpg ? 0.25f : 0f), 0f, Card: c, EnvActId: act));
                        }
                    }
                }
            }
            NormalizeSoftmax(ranked);
        }

        ranked.Sort((a, b) => b.Score.CompareTo(a.Score));
        bool isSplash = src.Contains("SPLASH") || pk.Contains("SPLASH");
        string tag = isQuasar ? E2Ev3Loc.T("类星体(3选1)", "Quasar (1 of 3)")
            : (isSplash ? E2Ev3Loc.T("溅射(3选1)", "Splash (1 of 3)")
            : (isToolbox ? E2Ev3Loc.T("工具箱(3选1)", "Toolbox (1 of 3)")
            : (isParadox ? E2Ev3Loc.T("选择悖论(5选1)", "Choices Paradox (1 of 5)")
            : (isExhume ? E2Ev3Loc.T("发掘", "Exhume") : E2Ev3Loc.T("战斗发现", "Discover")))));
        string topDesc = ranked.Count > 0 ? $"{ranked[0].Label} ({ranked[0].Prob:P0})" : E2Ev3Loc.T("无候选", "None");
        return new AdviceResult(tag, vWinOut, $"{E2Ev3Loc.T("推荐", "Best")}: {topDesc} | {E2Ev3Loc.T("胜率", "Win")}={vWinOut:P1}", ranked);
    }

    // -------------------------------------------------------------------------
    // 4. Out-of-Combat Card Rewards & Multi-Card Event Picks (3/4-pick-1 + Driftwood, BrainLeech 5-pick-1, RoomFullOfCheese 8-pick-2)
    // -------------------------------------------------------------------------
    public static AdviceResult EvaluateCardOffersAnyCount(
        RunState s, Player me,
        IReadOnlyList<CardModel> offers, IEnumerable<CardModel> alreadySelected,
        bool canSkip, bool canReroll, int remainingPicks, string tag, string? skipLabelOverride = null)
    {
        var selSet = new HashSet<CardModel>(alreadySelected, ReferenceEqualityComparer.Instance);
        var avail = offers.Where(c => !selSet.Contains(c)).ToList();
        var ranked = new List<RankedOption>();
        float vWinOut = -1f;

        // Route BOTH 1P and 2P through full SyncLiveRun + EvalMacroRunState(phase=3) so 2P Card Rewards
        // receive 100% of LiveRunV31Extra, run odds, current_room_type, deck[].misc, and paels_wing_sacrifices!
        if (avail.Count <= 4)
        {
            LiveRunSyncState r = default;
            FillRunBase(s, me, ref r, 3);
            r.num_card_offers = avail.Count;
            for (int j = 0; j < avail.Count; j++)
            {
                var cm = avail[j];
                r.offer_card_ids[j] = CardIdOf(cm);
                r.offer_card_upg[j] = (byte)(cm.IsUpgraded ? 1 : 0);
                r.offer_card_ench_id[j] = EnchantIdOf(cm);
                r.offer_card_ench_amt[j] = EnchantAmtOf(cm);
                r.offer_card_rarity[j] = CardRarityByte(cm);
            }
            SyncLiveRun(_rsPtr, s, me, ref r, IntPtr.Zero, IntPtr.Zero, cardRewardCanReroll: canReroll ? 1 : 0);
            EvalMacroRunState(s, me, 3, out _, out int nc, out vWinOut);
            for (int k = 0; k < Math.Min(nc, 64); k++)
            {
                int act = _candActs[k];
                if (act >= 119 && act < 119 + avail.Count)
                    ranked.Add(new RankedOption(CardLabel(avail[act - 119]), _candLogits[k], _candProbs[k], Card: avail[act - 119], EnvActId: act));
                else if (act == 411 && canReroll)
                    ranked.Add(new RankedOption(E2Ev3Loc.T("重随选牌", "Reroll Cards"), _candLogits[k], _candProbs[k], EnvActId: act, IsReroll: true));
                else if (act == 123 && canSkip)
                    ranked.Add(new RankedOption(skipLabelOverride ?? E2Ev3Loc.T("跳过", "Skip"), _candLogits[k], _candProbs[k], EnvActId: act, IsSkipOrDone: true));
            }
            if (!canSkip && ranked.Count > 0) NormalizeSoftmax(ranked);
        }
        else
        {
            // >4 offers (e.g. BrainLeech 5-pick-1, RoomFullOfCheese 8-pick-2):
            // Score every 4-card slice relative to Skip (act==123) so ALL N cards share one exact logit scale!
            for (int off = 0; off < avail.Count; off += 4)
            {
                LiveRunSyncState rB = default;
                FillRunBase(s, me, ref rB, 3);
                int cnt = Math.Min(4, avail.Count - off);
                rB.num_card_offers = cnt;
                for (int j = 0; j < cnt; j++)
                {
                    var cm = avail[off + j];
                    rB.offer_card_ids[j] = CardIdOf(cm);
                    rB.offer_card_upg[j] = (byte)(cm.IsUpgraded ? 1 : 0);
                    rB.offer_card_ench_id[j] = EnchantIdOf(cm);
                    rB.offer_card_ench_amt[j] = EnchantAmtOf(cm);
                    rB.offer_card_rarity[j] = CardRarityByte(cm);
                }
                SyncLiveRun(_rsPtr, s, me, ref rB, IntPtr.Zero, IntPtr.Zero, cardRewardCanReroll: canReroll ? 1 : 0);
                EvalMacroRunState(s, me, 3, out _, out int ncB, out float vwB);
                if (ncB <= 0) break;
                vWinOut = vwB;
                float skipL = 0f;
                for (int k = 0; k < Math.Min(ncB, 64); k++) if (_candActs[k] == 123) skipL = _candLogits[k];
                for (int k = 0; k < Math.Min(ncB, 64); k++)
                {
                    int act = _candActs[k];
                    if (act >= 119 && act < 119 + cnt)
                    {
                        var c = avail[off + (act - 119)];
                        ranked.Add(new RankedOption(CardLabel(c), _candLogits[k] - skipL, 0f, Card: c, EnvActId: act));
                    }
                }
            }
            if (canSkip)
                ranked.Add(new RankedOption(skipLabelOverride ?? E2Ev3Loc.T("跳过", "Skip"), 0f, 0f, EnvActId: 123, IsSkipOrDone: true));
            NormalizeSoftmax(ranked);
        }

        ranked.Sort((a, b) => b.Score.CompareTo(a.Score));
        string topDesc = string.Join(" > ", ranked.Take(Math.Max(1, remainingPicks)).Select(o => $"{o.Label}({o.Prob:P0})"));
        return new AdviceResult(tag, vWinOut, E2Ev3Loc.T($"推荐(选{remainingPicks}): {topDesc} | 胜率={vWinOut:P1}", $"Pick {remainingPicks}: {topDesc} | Win={vWinOut:P1}"), ranked);
    }

    // -------------------------------------------------------------------------
    // 5. ScrollBoxes 2-Pick-1 Bundle Selection
    // -------------------------------------------------------------------------
    public static AdviceResult EvaluateBundles(
        RunState s, Player me,
        IReadOnlyList<IReadOnlyList<CardModel>> bundles, bool canSkip)
    {
        var ranked = new List<RankedOption>();
        float vWinOut = -1f;
        for (int bi = 0; bi < bundles.Count; bi++)
        {
            var b = bundles[bi];
            LiveRunSyncState r = default;
            FillRunBase(s, me, ref r, 3);
            int cnt = Math.Min(4, b.Count);
            r.num_card_offers = cnt;
            for (int j = 0; j < cnt; j++)
            {
                var cm = b[j];
                r.offer_card_ids[j] = CardIdOf(cm);
                r.offer_card_upg[j] = (byte)(cm.IsUpgraded ? 1 : 0);
                r.offer_card_ench_id[j] = EnchantIdOf(cm);
                r.offer_card_ench_amt[j] = EnchantAmtOf(cm);
                r.offer_card_rarity[j] = CardRarityByte(cm);
            }
            SyncLiveRun(_rsPtr, s, me, ref r, IntPtr.Zero, IntPtr.Zero);
            EvalMacroRunState(s, me, 3, out _, out int nc, out float vwB);
            vWinOut = vwB;
            float skipL = 0f;
            for (int k = 0; k < Math.Min(nc, 64); k++) if (_candActs[k] == 123) skipL = _candLogits[k];
            float sumMargin = 0f;
            for (int k = 0; k < Math.Min(nc, 64); k++)
            {
                int act = _candActs[k];
                if (act >= 119 && act < 119 + cnt) sumMargin += (_candLogits[k] - skipL);
            }
            string lbl = E2Ev3Loc.T($"组合 {bi + 1}: [{string.Join(", ", b.Select(CardLabel))}]", $"Bundle {bi + 1}: [{string.Join(", ", b.Select(CardLabel))}]");
            ranked.Add(new RankedOption(lbl, sumMargin, 0f, BundleIndex: bi));
        }
        if (canSkip) ranked.Add(new RankedOption(E2Ev3Loc.T("跳过组合", "Skip Bundle"), 0f, 0f, IsSkipOrDone: true));
        NormalizeSoftmax(ranked);
        ranked.Sort((a, b) => b.Score.CompareTo(a.Score));
        string topDesc = ranked.Count > 0 ? $"{ranked[0].Label} ({ranked[0].Prob:P0})" : E2Ev3Loc.T("无组合", "No Bundle");
        return new AdviceResult(E2Ev3Loc.T("卡牌组合选择", "Bundle Choice"), vWinOut, $"{E2Ev3Loc.T("推荐", "Best")}: {topDesc} | {E2Ev3Loc.T("胜率", "Win")}={vWinOut:P1}", ranked);
    }

    // -------------------------------------------------------------------------
    // 6. Out-of-Combat Deck Select (Smith, Remove, Transform, Astrolabe, DollysMirror, Claws, Enchant)
    // -------------------------------------------------------------------------
    public static AdviceResult EvaluateDeckSelect(
        RunState s, Player me,
        IReadOnlyList<CardModel> candidates, IEnumerable<CardModel> alreadySelected,
        int purposeOverride, EnchantmentModel? enchant, int enchantAmt,
        CardSelectorPrefs prefs, ActiveSelectContext? ctx)
    {
        var selSet = new HashSet<CardModel>(alreadySelected, ReferenceEqualityComparer.Instance);
        var avail = candidates.Where(c => !selSet.Contains(c)).ToList();

        LiveRunSyncState r = default;
        FillRunBase(s, me, ref r, 9);
        string evRoomKey = ((s.CurrentRoom as EventRoom)?.CanonicalEvent?.Id.Entry ?? "").ToUpperInvariant();
        if (evRoomKey.Length > 0 && EventIds.TryGetValue(evRoomKey, out int evDeckId))
            r.cur_event_id = evDeckId;

        if (selSet.Count > 0)
        {
            int nd2 = 0;
            foreach (var c in me.Deck.Cards)
            {
                if (nd2 >= 64) break;
                if (selSet.Contains(c)) continue;
                r.deck_ids[nd2] = CardIdOf(c);
                r.deck_upg[nd2] = (byte)(c.IsUpgraded ? 1 : 0);
                r.deck_ench_id[nd2] = EnchantIdOf(c);
                r.deck_ench_amt[nd2] = EnchantAmtOf(c);
                nd2++;
            }
            if (nd2 > 0) r.deck_count = nd2;
        }

        string src = (ctx?.Source?.Id.Entry ?? "").ToUpperInvariant();
        string pk = (ctx?.PromptKey ?? prefs.Prompt?.LocEntryKey ?? "").ToUpperInvariant();
        string pm = (ctx?.Method ?? "").ToUpperInvariant();
        var meDeckRelic = E2Ev3ScreenHooks.GetActiveRelic(me);
        int purpose = purposeOverride;
        if (purpose <= 0)
        {
            if (src.Contains("CLAWS") || meDeckRelic is Claws) purpose = 7;
            else if (src.Contains("DOLLY") || src.Contains("MIRROR") || meDeckRelic is DollysMirror || pk.Contains("DUP") || pm.Contains("DUP")) purpose = 4;
            else if (pk.Contains("COMBAT_REWARD_CARD_REMOVAL") || (prefs.Cancelable && (pk == "TO_REMOVE" || pm.Contains("REMOV")) && s.CurrentRoom is CombatRoom)) purpose = 12;
            else if (pk == "TO_REMOVE" || pm.Contains("REMOV")) purpose = 2;
            else if (pk == "TO_TRANSFORM" || pm.Contains("TRANSFORM")) purpose = (src.Contains("ASTROLABE") || meDeckRelic is Astrolabe) ? 6 : 3;
            else if (pk == "TO_ENCHANT" || pm.Contains("ENCHANT") || enchant != null || ctx?.Enchantment != null) purpose = 5;
            else if (pk == "TO_UPGRADE" || pm.Contains("UPGRADE")) purpose = 1;
            else if (evRoomKey == "WOOD_CARVINGS" || evRoomKey == "MORPHIC_GROVE") purpose = 3;
            else if (s.CurrentRoom is MerchantRoom || evRoomKey == "SPIRIT_GRAFTER" || evRoomKey == "ZEN_WEAVER" || evRoomKey == "WHISPERING_HOLLOW") purpose = 2;
            else purpose = 1;
        }
        var effEnch = enchant ?? ctx?.Enchantment;
        if (purpose == 5)
        {
            if (effEnch != null && E2Ev3Ids.Enchants.TryGetValue(effEnch.Id.Entry, out int eid))
            {
                r.deck_sel_ench_id = eid;
                int rawAmt = enchantAmt > 0 ? enchantAmt : (ctx?.EnchantmentAmount > 0 ? ctx.EnchantmentAmount : effEnch.Amount);
                r.deck_sel_ench_amt = Math.Clamp(Math.Max(1, rawAmt), 1, 255);
            }
            else if (evRoomKey == "SPIRALING_WHIRLPOOL" && E2Ev3Ids.Enchants.TryGetValue("SPIRAL", out int spId))
            {
                r.deck_sel_ench_id = spId;
                r.deck_sel_ench_amt = 1;
            }
            else if (evRoomKey == "SELF_HELP_BOOK")
            {
                var firstType = avail.FirstOrDefault()?.Type;
                string shEnch = firstType == CardType.Attack ? "SHARP" : (firstType == CardType.Power ? "SWIFT" : "NIMBLE");
                if (E2Ev3Ids.Enchants.TryGetValue(shEnch, out int shId))
                {
                    r.deck_sel_ench_id = shId;
                    r.deck_sel_ench_amt = 2;
                }
            }
        }
        r.deck_sel_purpose = purpose;
        r.deck_sel_remaining = Math.Clamp(prefs.MaxSelect - selSet.Count, 1, 16);

        SyncLiveRun(_rsPtr, s, me, ref r, IntPtr.Zero, IntPtr.Zero, skipDeckCards: selSet.Count > 0 ? selSet : null);
        EvalMacroRunState(s, me, 9, out _, out int nc, out float vWin);

        var ranked = new List<RankedOption>();
        for (int k = 0; k < Math.Min(nc, 64); k++)
        {
            int act = _candActs[k];
            if (act == 412)
            {
                string skipLbl = purpose == 12
                    ? E2Ev3Loc.T("跳过移除卡牌", "Skip Card Removal")
                    : E2Ev3Loc.T("完成 / 停止变化", "Done / Stop");
                ranked.Add(new RankedOption(skipLbl, _candLogits[k], _candProbs[k], EnvActId: act, IsSkipOrDone: true));
            }
            else if (act >= 200 && act <= 259 &&
                     e2e_v2_get_deck_group(_rsPtr, act - 200, out int cid, out int upg, out int geid, out _, out _, out _) != 0)
            {
                var match = avail.FirstOrDefault(c => CardIdOf(c) == cid && (c.IsUpgraded ? 1 : 0) == upg && EnchantIdOf(c) == geid)
                    ?? avail.FirstOrDefault(c => CardIdOf(c) == cid && (c.IsUpgraded ? 1 : 0) == upg);
                if (match != null)
                    ranked.Add(new RankedOption(CardLabel(match), _candLogits[k], _candProbs[k], Card: match, EnvActId: act));
            }
        }
        ranked.Sort((a, b) => b.Score.CompareTo(a.Score));
        string topDesc = ranked.Count > 0 ? $"{ranked[0].Label} ({ranked[0].Prob:P0})" : E2Ev3Loc.T("无候选", "None");
        return new AdviceResult(E2Ev3Loc.DeckSelectPurposeTag(purpose, r.deck_sel_remaining), vWin, $"{E2Ev3Loc.T("推荐", "Best")}: {topDesc} | {E2Ev3Loc.T("胜率", "Win")}={vWin:P1}", ranked);
    }

    static bool EvalCombatChoice2p(
        RunState s, Player me, ref LiveCombatChoiceSync chs,
        out int nc, out float vWin,
        HashSet<CardModel>? sculptingSelSet = null)
    {
        nc = 0;
        vWin = -1f;
        if (s.Players.Count != 2 || !Coop.CoopNativeCore.IsLoaded) return false;
        if (!Coop.CoopStateExtractor.TryExtractSnapshot(0, null, out var coopSnap)) return false;
        int actorSlot = (s.Players[1].NetId == me.NetId) ? 1 : 0;
        if (sculptingSelSet != null && sculptingSelSet.Count > 0 &&
            actorSlot < coopSnap.Players.Length && me.PlayerCombatState?.Hand?.Cards is { } hCards)
        {
            var pSnap = coopSnap.Players[actorSlot];
            int nh = Math.Min(hCards.Count, pSnap.HandExtraFlags?.Length ?? 0);
            for (int hi = 0; hi < nh; hi++)
            {
                if (sculptingSelSet.Contains(hCards[hi]))
                    pSnap.HandExtraFlags![hi] |= 0x02; // CF_ETHEREAL
            }
        }
        return Coop.CoopNativeCore.EvalLiveCombatChoice(
            coopSnap, actorSlot, ref chs,
            out _, out nc, _candActs, _candProbs, _candLogits, out vWin);
    }

    static void EvalMacroRunState(
        RunState s, Player me, int phase,
        out int bestAct, out int nc, out float vWin,
        bool isSharedEvent = false, int restDoneMask = 0,
        int treasureRelicId0 = 0, int treasureRelicId1 = 0)
    {
        EnsureRunStatePtr();
        if (s.Players.Count == 2 && Coop.CoopNativeCore.IsLoaded)
        {
            int actorSlot = s.Players[0].NetId == me.NetId ? 0 : 1;
            int allySlot = actorSlot ^ 1;
            var ally = s.Players[allySlot];
            if (_rsPtrAlly == IntPtr.Zero) _rsPtrAlly = e2e_v2_run_state_create();

            // Detect real ally completion masks for joint 2P RestSite rooms!
            // Keep effTreasDone = 0 during simultaneous 2P Treasure bidding (relics are awarded only AFTER both vote,
            // so marking ally done with treasure_taken_mask == 0 would mislead C++ into thinking the ally skipped!).
            int effRestDone = restDoneMask;
            int effTreasDone = 0;
            IReadOnlyList<RestSiteOption>? allyRestOpts = null;
            if (phase == 5)
            {
                if (ally.Creature == null || ally.Creature.CurrentHp <= 0) effRestDone |= (1 << allySlot);
                else
                {
                    try
                    {
                        var rsSync = RunManager.Instance?.RestSiteSynchronizer;
                        allyRestOpts = rsSync?.GetOptionsForPlayer(ally);
                        if (allyRestOpts != null && allyRestOpts.Count == 0)
                            effRestDone |= (1 << allySlot);
                    }
                    catch { }
                }
            }

            LiveRunSyncState rAlly = default;
            // Match C++ CoopRunEngine phase transition: simultaneous phases (1,5,7,shared event) keep both at `phase`;
            // sequential phases (2,3,4,6,8,10) have P1 still at `phase` while P0 acts, and P0 at `PHASE_MAP (1)` while P1 acts!
            bool allyStillInPhase = (phase == 1 || phase == 5 || phase == 7 || (phase == 6 && isSharedEvent)) ||
                                    (actorSlot == 0 && (phase == 2 || phase == 3 || phase == 4 || phase == 6 || phase == 8 || phase == 10));
            int allyPhase = allyStillInPhase ? phase : 1;
            FillRunBase(s, ally, ref rAlly, allyPhase);
            int[]? allyGiveRelics = null;
            if (phase == 5 && allyRestOpts != null && allyRestOpts.Count > 0)
            {
                ApplyRestUsedMask(ally, allyRestOpts, proceedEnabled: false, ref rAlly);
            }
            else if (phase == 6 && isSharedEvent && s.CurrentRoom is EventRoom evRoomShared)
            {
                FillEventOptions(s, ally, evRoomShared, isAncient: false, ref rAlly, out allyGiveRelics, out _, out _, out _);
            }
            SyncLiveRun(_rsPtrAlly, s, ally, ref rAlly, IntPtr.Zero, IntPtr.Zero, evGiveRelicIds: allyGiveRelics);

            IntPtr p0Ptr = actorSlot == 0 ? _rsPtr : _rsPtrAlly;
            IntPtr p1Ptr = actorSlot == 0 ? _rsPtrAlly : _rsPtr;
            if (Coop.CoopNativeCore.EvalLiveRunPair(
                    p0Ptr, p1Ptr, phase, actorSlot, isSharedEvent, effRestDone, effTreasDone,
                    treasureRelicId0, treasureRelicId1,
                    out bestAct, out nc, _candActs, _candProbs, _candLogits, out vWin))
            {
                return;
            }
        }
        if (_net == IntPtr.Zero)
        {
            bestAct = -1; nc = 0; vWin = -1f;
            return;
        }
        e2e_v2_eval_run_state(_rsPtr, _net, out bestAct, out _, out nc, _candActs, _candSem, _candProbs, _candLogits, out vWin, out _, out _);
    }

    static void NormalizeSoftmax(List<RankedOption> items)
    {
        if (items.Count == 0) return;
        float maxS = items.Max(x => x.Score);
        double sum = 0.0;
        var exps = new double[items.Count];
        for (int i = 0; i < items.Count; i++) { exps[i] = Math.Exp(items[i].Score - maxS); sum += exps[i]; }
        for (int i = 0; i < items.Count; i++)
            items[i] = items[i] with { Prob = (float)(exps[i] / Math.Max(1e-12, sum)) };
    }
}
