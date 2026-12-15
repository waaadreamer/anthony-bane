using System;
using System.Collections;
using System.Collections.Generic;
using System.Linq;
using System.Reflection;
using Godot;
using MegaCrit.Sts2.Core.CardSelection;
using MegaCrit.Sts2.Core.Combat;
using MegaCrit.Sts2.Core.Entities.Cards;
using MegaCrit.Sts2.Core.Entities.Creatures;
using MegaCrit.Sts2.Core.Entities.Merchant;
using MegaCrit.Sts2.Core.Entities.Players;
using MegaCrit.Sts2.Core.GameActions;
using MegaCrit.Sts2.Core.Map;
using MegaCrit.Sts2.Core.Models;
using MegaCrit.Sts2.Core.Nodes;
using MegaCrit.Sts2.Core.Nodes.Cards;
using MegaCrit.Sts2.Core.Nodes.Cards.Holders;
using MegaCrit.Sts2.Core.Nodes.Combat;
using MegaCrit.Sts2.Core.Nodes.CommonUi;
using MegaCrit.Sts2.Core.Nodes.Events;
using MegaCrit.Sts2.Core.Nodes.Events.Custom;
using MegaCrit.Sts2.Core.Nodes.Events.Custom.CrystalSphere;
using MegaCrit.Sts2.Core.Nodes.GodotExtensions;
using MegaCrit.Sts2.Core.Nodes.Relics;
using MegaCrit.Sts2.Core.Nodes.RestSite;
using MegaCrit.Sts2.Core.Nodes.Rewards;
using MegaCrit.Sts2.Core.Nodes.Rooms;
using MegaCrit.Sts2.Core.Nodes.Screens;
using MegaCrit.Sts2.Core.Nodes.Screens.CardSelection;
using MegaCrit.Sts2.Core.Nodes.Screens.CharacterSelect;
using MegaCrit.Sts2.Core.Nodes.Screens.GameOverScreen;
using MegaCrit.Sts2.Core.Nodes.Screens.MainMenu;
using MegaCrit.Sts2.Core.Nodes.Screens.Map;
using MegaCrit.Sts2.Core.Nodes.Screens.Shops;
using MegaCrit.Sts2.Core.Nodes.Screens.Timeline;
using MegaCrit.Sts2.Core.Nodes.Screens.TreasureRoomRelic;
using MegaCrit.Sts2.Core.Rooms;
using MegaCrit.Sts2.Core.Runs;

namespace Sts2CombatAI;

public enum AutoPlayMode
{
    Idle = 0,
    SingleStep = 1,
    CombatAuto = 2,
    GlobalAuto = 3,
}

/// <summary>Action category used by the absolute-ms auto-play pacing (settings panel speed section).</summary>
public enum DelayKind
{
    Combat = 0,     // play a card / use a potion
    EndTurn = 1,    // end the turn
    Select = 2,     // card / reward / relic / deck picks
    Macro = 3,      // shop / event / rest / chest actions
    Proceed = 4,    // proceed / continue / leave buttons
    Map = 5,        // map node travel
    Menu = 6,       // loop menu: mode / character / back
    MenuStart = 7,  // auto new-run wait (Embark)
    GameOver = 8,   // game over summary & continue
}

/// <summary>
/// Full-run auto-executor (Combat + ALL Macro screens) built directly on top of E2Ev3ModAdvisor (Ironclad &amp; The Silent).
/// Executes combat actions (cards, potions, end turn, in-combat selections) AND all macro decisions
/// (map routing, card rewards, events/ancients, rest site, shop/fake shop, rewards, treasure, relic select,
/// bundles, deck upgrade/remove/transform/duplicate/enchant, crystal sphere) via STS2's native UI &amp; ActionQueue.
/// </summary>
public sealed class CombatAutoPlayer
{
    const BindingFlags BF = BindingFlags.Instance | BindingFlags.Static | BindingFlags.NonPublic | BindingFlags.Public;

    // NPlayerHand selection
    static readonly MethodInfo? MHandHolderPressed = typeof(NPlayerHand).GetMethod("OnHolderPressed", BF);
    static readonly MethodInfo? MHandConfirm = typeof(NPlayerHand).GetMethod("OnSelectModeConfirmButtonPressed", BF);
    static readonly FieldInfo? FHandConfirmBtn = typeof(NPlayerHand).GetField("_selectModeConfirmButton", BF);
    static readonly FieldInfo? FHandSelected = typeof(NPlayerHand).GetField("_selectedCards", BF);
    static readonly FieldInfo? FHandPrefs = typeof(NPlayerHand).GetField("_prefs", BF);
    static readonly FieldInfo? FHandIsDisabled = typeof(NPlayerHand).GetField("_isDisabled", BF);
    static readonly PropertyInfo? PEndTurnCanEnd = typeof(NEndTurnButton).GetProperty("CanTurnBeEnded", BF);

    // NChooseACardSelectionScreen
    static readonly FieldInfo? FChooseCardRow = typeof(NChooseACardSelectionScreen).GetField("_cardRow", BF);
    static readonly FieldInfo? FChooseSkipBtn = typeof(NChooseACardSelectionScreen).GetField("_skipButton", BF);
    static readonly FieldInfo? FChooseSelected = typeof(NChooseACardSelectionScreen).GetField("_cardSelected", BF);
    static readonly FieldInfo? FChooseOpenedTicks = typeof(NChooseACardSelectionScreen).GetField("_openedTicks", BF);
    static readonly FieldInfo? FChooseNoSelMs = typeof(NChooseACardSelectionScreen).GetField("_noSelectionTimeMsec", BF);
    static readonly MethodInfo? MChooseSelectHolder = typeof(NChooseACardSelectionScreen).GetMethod("SelectHolder", BF);
    static readonly MethodInfo? MChooseSkip = typeof(NChooseACardSelectionScreen).GetMethod("OnSkipButtonReleased", BF);

    // NCombatPileCardSelectScreen
    static readonly FieldInfo? FPileSelected = typeof(NCombatPileCardSelectScreen).GetField("_selectedCards", BF);
    static readonly FieldInfo? FPilePrefs = typeof(NCombatPileCardSelectScreen).GetField("_prefs", BF);
    static readonly MethodInfo? MPileCardClicked = typeof(NCombatPileCardSelectScreen).GetMethod("OnCardClicked", BF);
    static readonly MethodInfo? MPileComplete = typeof(NCombatPileCardSelectScreen).GetMethod("CompleteSelection", BF);

    // NSimpleCardSelectScreen
    static readonly FieldInfo? FSimpleSelected = typeof(NSimpleCardSelectScreen).GetField("_selectedCards", BF);
    static readonly FieldInfo? FSimplePrefs = typeof(NSimpleCardSelectScreen).GetField("_prefs", BF);
    static readonly MethodInfo? MSimpleCardClicked = typeof(NSimpleCardSelectScreen).GetMethod("OnCardClicked", BF);
    static readonly MethodInfo? MSimpleComplete = typeof(NSimpleCardSelectScreen).GetMethod("CompleteSelection", BF);

    // NCardRewardSelectionScreen
    static readonly FieldInfo? FCardRewAltContainer = typeof(NCardRewardSelectionScreen).GetField("_rewardAlternativesContainer", BF);
    static readonly FieldInfo? FCardRewNoSelMs = typeof(NCardRewardSelectionScreen).GetField("_noSelectionTimeMsec", BF);
    static readonly MethodInfo? MCardRewSelectCard = typeof(NCardRewardSelectionScreen).GetMethod("SelectCard", BF);

    // NChooseABundleSelectionScreen
    static readonly FieldInfo? FBundleRow = typeof(NChooseABundleSelectionScreen).GetField("_bundleRow", BF);
    static readonly FieldInfo? FBundleSelected = typeof(NChooseABundleSelectionScreen).GetField("_selectedBundle", BF);
    static readonly FieldInfo? FBundlePreviewConfirm = typeof(NChooseABundleSelectionScreen).GetField("_previewConfirmButton", BF);
    static readonly FieldInfo? FBundleSkip = typeof(NChooseABundleSelectionScreen).GetField("_skipButton", BF);
    static readonly MethodInfo? MBundleClicked = typeof(NChooseABundleSelectionScreen).GetMethod("OnBundleClicked", BF);

    // Deck select screens (Upgrade, Transform, Enchant, Generic)
    static readonly MethodInfo? MDeckCardClicked = typeof(NDeckCardSelectScreen).GetMethod("OnCardClicked", BF);
    static readonly FieldInfo? FDeckSelected = typeof(NDeckCardSelectScreen).GetField("_selectedCards", BF);
    static readonly FieldInfo? FDeckPrefs = typeof(NDeckCardSelectScreen).GetField("_prefs", BF);
    static readonly FieldInfo? FDeckPreviewCont = typeof(NDeckCardSelectScreen).GetField("_previewContainer", BF);
    static readonly FieldInfo? FDeckPreviewConfirm = typeof(NDeckCardSelectScreen).GetField("_previewConfirmButton", BF);
    static readonly FieldInfo? FDeckConfirm = typeof(NDeckCardSelectScreen).GetField("_confirmButton", BF);
    static readonly FieldInfo? FDeckClose = typeof(NDeckCardSelectScreen).GetField("_closeButton", BF);

    static readonly MethodInfo? MDeckUpgClicked = typeof(NDeckUpgradeSelectScreen).GetMethod("OnCardClicked", BF);
    static readonly FieldInfo? FDeckUpgSelected = typeof(NDeckUpgradeSelectScreen).GetField("_selectedCards", BF);
    static readonly FieldInfo? FDeckUpgSingleCont = typeof(NDeckUpgradeSelectScreen).GetField("_upgradeSinglePreviewContainer", BF);
    static readonly FieldInfo? FDeckUpgMultiCont = typeof(NDeckUpgradeSelectScreen).GetField("_upgradeMultiPreviewContainer", BF);
    static readonly FieldInfo? FDeckUpgSingleConfirm = typeof(NDeckUpgradeSelectScreen).GetField("_singlePreviewConfirmButton", BF);
    static readonly FieldInfo? FDeckUpgMultiConfirm = typeof(NDeckUpgradeSelectScreen).GetField("_multiPreviewConfirmButton", BF);
    static readonly FieldInfo? FDeckUpgClose = typeof(NDeckUpgradeSelectScreen).GetField("_closeButton", BF);

    static readonly MethodInfo? MDeckTrClicked = typeof(NDeckTransformSelectScreen).GetMethod("OnCardClicked", BF);
    static readonly FieldInfo? FDeckTrSelected = typeof(NDeckTransformSelectScreen).GetField("_selectedCards", BF);
    static readonly FieldInfo? FDeckTrPrefs = typeof(NDeckTransformSelectScreen).GetField("_prefs", BF);
    static readonly FieldInfo? FDeckTrPreviewCont = typeof(NDeckTransformSelectScreen).GetField("_previewContainer", BF);
    static readonly FieldInfo? FDeckTrPreviewConfirm = typeof(NDeckTransformSelectScreen).GetField("_previewConfirmButton", BF);
    static readonly FieldInfo? FDeckTrConfirm = typeof(NDeckTransformSelectScreen).GetField("_confirmButton", BF);
    static readonly FieldInfo? FDeckTrClose = typeof(NDeckTransformSelectScreen).GetField("_closeButton", BF);

    static readonly MethodInfo? MDeckEnchClicked = typeof(NDeckEnchantSelectScreen).GetMethod("OnCardClicked", BF);
    static readonly FieldInfo? FDeckEnchSelected = typeof(NDeckEnchantSelectScreen).GetField("_selectedCards", BF);
    static readonly FieldInfo? FDeckEnchPrefs = typeof(NDeckEnchantSelectScreen).GetField("_prefs", BF);
    static readonly FieldInfo? FDeckEnchSingleCont = typeof(NDeckEnchantSelectScreen).GetField("_enchantSinglePreviewContainer", BF);
    static readonly FieldInfo? FDeckEnchMultiCont = typeof(NDeckEnchantSelectScreen).GetField("_enchantMultiPreviewContainer", BF);
    static readonly FieldInfo? FDeckEnchSingleConfirm = typeof(NDeckEnchantSelectScreen).GetField("_singlePreviewConfirmButton", BF);
    static readonly FieldInfo? FDeckEnchMultiConfirm = typeof(NDeckEnchantSelectScreen).GetField("_multiPreviewConfirmButton", BF);
    static readonly FieldInfo? FDeckEnchConfirm = typeof(NDeckEnchantSelectScreen).GetField("_confirmButton", BF);
    static readonly FieldInfo? FDeckEnchClose = typeof(NDeckEnchantSelectScreen).GetField("_closeButton", BF);

    // Rewards, Relic Select, Treasure, Crystal Sphere, Shop, Fake Shop, Map, Event
    static readonly FieldInfo? FRewButtons = typeof(NRewardsScreen).GetField("_rewardButtons", BF);
    static readonly FieldInfo? FRewSkippedButtons = typeof(NRewardsScreen).GetField("_skippedRewardButtons", BF);
    static readonly FieldInfo? FRewProceed = typeof(NRewardsScreen).GetField("_proceedButton", BF);

    static readonly FieldInfo? FChooseRelicRow = typeof(NChooseARelicSelection).GetField("_relicRow", BF);
    static readonly FieldInfo? FChooseRelicSkip = typeof(NChooseARelicSelection).GetField("_skipButton", BF);
    static readonly FieldInfo? FChooseRelicSelected = typeof(NChooseARelicSelection).GetField("_relicSelected", BF);
    static readonly MethodInfo? MChooseRelicSelect = typeof(NChooseARelicSelection).GetMethod("SelectHolder", BF);

    static readonly FieldInfo? FTreasureChestBtn = typeof(NTreasureRoom).GetField("_chestButton", BF);
    static readonly FieldInfo? FTreasureRelicCol = typeof(NTreasureRoom).GetField("_relicCollection", BF);
    static readonly MethodInfo? MTreasureChestReleased = typeof(NTreasureRoom).GetMethod("OnChestButtonReleased", BF);

    static readonly FieldInfo? FCrystalCells = typeof(NCrystalSphereScreen).GetField("_cellContainer", BF);
    static readonly FieldInfo? FCrystalProceed = typeof(NCrystalSphereScreen).GetField("_proceedButton", BF);

    static readonly FieldInfo? FInvBackBtn = typeof(NMerchantInventory).GetField("_backButton", BF);
    static readonly FieldInfo? FFakeMerchProceed = typeof(NFakeMerchant).GetField("_proceedButton", BF);
    static readonly MethodInfo? MMerchantSlotSelected = typeof(NMerchantSlot).GetMethod("OnSelected", BF);

    static readonly FieldInfo? FMapPointsDict = typeof(NMapScreen).GetField("_mapPointDictionary", BF);
    static readonly FieldInfo? FMapStartNode = typeof(NMapScreen).GetField("_startingPointNode", BF);
    static readonly FieldInfo? FAncientDialogueHitbox = typeof(NAncientEventLayout).GetField("_dialogueHitbox", BF);
    static readonly PropertyInfo? PEventBtnIndex = typeof(NEventOptionButton).GetProperty("Index", BF);
    static readonly FieldInfo? FActionQueues = typeof(MegaCrit.Sts2.Core.GameActions.Multiplayer.ActionQueueSet).GetField("_actionQueues", BF);
    static FieldInfo? _fAqOwnerId;
    static FieldInfo? _fAqActions;
    static FieldInfo? _fAqPaused;

    // Continuous auto-restart loop (GameOver -> Timeline -> MainMenu -> CharacterSelect -> Embark)
    static readonly FieldInfo? FGameOverContinue = typeof(NGameOverScreen).GetField("_continueButton", BF);
    static readonly FieldInfo? FGameOverMainMenu = typeof(NGameOverScreen).GetField("_mainMenuButton", BF);
    static readonly FieldInfo? FGameOverHistory = typeof(NGameOverScreen).GetField("_history", BF);
    static readonly FieldInfo? FTimelineBack = typeof(NTimelineScreen).GetField("_backButton", BF);
    static readonly FieldInfo? FSingleplayerStdBtn = typeof(NSingleplayerSubmenu).GetField("_standardButton", BF);
    static readonly FieldInfo? FCharBtnContainer = typeof(NCharacterSelectScreen).GetField("_charButtonContainer", BF);
    static readonly FieldInfo? FCharAscPanel = typeof(NCharacterSelectScreen).GetField("_ascensionPanel", BF);
    static readonly FieldInfo? FCharEmbarkBtn = typeof(NCharacterSelectScreen).GetField("_embarkButton", BF);

    public AutoPlayMode Mode { get; private set; } = AutoPlayMode.Idle;
    public bool ContinuousLoop { get; private set; }
    public int LoopWins { get; private set; }
    public int LoopLosses { get; private set; }
    public string LoopCharEntry { get; private set; } = "SILENT";
    public int LoopAscension { get; private set; } = -1;
    public string StatusText { get; private set; } = "";

    // --- Absolute auto-play action delays (ms), SpireAdvisor style; defaults match the upstream timings ---
    public int DelayCombatCardMs { get; set; } = 300;      // play a card / use a potion
    public int DelayCombatEndTurnMs { get; set; } = 900;   // end the turn
    public int DelayCardSelectMs { get; set; } = 350;      // card / reward / relic / deck picks
    public int DelayMacroMs { get; set; } = 550;           // shop / event / rest / chest actions
    public int DelayProceedMs { get; set; } = 650;         // proceed / continue / leave buttons
    public int DelayMapMs { get; set; } = 1050;            // map node travel
    public int DelayMenuMs { get; set; } = 700;            // loop menu: mode / character / back
    public int DelayMenuStartMs { get; set; } = 2200;      // auto new-run wait (Embark)
    public int DelayGameOverMs { get; set; } = 1200;       // game over summary & continue

    /// <summary>Configured delay for an action category, in seconds.</summary>
    public double KindSeconds(DelayKind kind) => Math.Max(0, kind switch
    {
        DelayKind.EndTurn => DelayCombatEndTurnMs,
        DelayKind.Select => DelayCardSelectMs,
        DelayKind.Macro => DelayMacroMs,
        DelayKind.Proceed => DelayProceedMs,
        DelayKind.Map => DelayMapMs,
        DelayKind.Menu => DelayMenuMs,
        DelayKind.MenuStart => DelayMenuStartMs,
        DelayKind.GameOver => DelayGameOverMs,
        _ => DelayCombatCardMs,
    }) / 1000.0;

    /// <summary>"AUTO" = follow the current run's character; otherwise an explicit character Id from the settings panel.</summary>
    public string LoopCharacterPreference { get; set; } = "AUTO";

    /// <summary>-1 = follow the current run's ascension; 0..10 = explicit ascension from the settings panel.</summary>
    public int LoopAscensionPreference { get; set; } = -1;

    /// <summary>Reflects explicit settings-panel loop choices so the HUD loop summary shows the real target.</summary>
    public void SyncLoopTargetPreferences()
    {
        if (!IsAutoLoopCharacter())
            LoopCharEntry = LoopCharacterPreference.Trim().ToUpperInvariant();
        if (LoopAscensionPreference >= 0)
            LoopAscension = LoopAscensionPreference;
    }

    double _cooldown;
    int _consecutiveFailures;
    int _actionsThisTurn;
    int _lastRound = -1;
    object? _lastCombatId;
    ulong _lastDiagMs;
    bool _countedCurrentRun;

    void LogWaitDiag(string reason)
    {
        ulong now = Time.GetTicksMsec();
        if (now - _lastDiagMs < 2000) return;
        _lastDiagMs = now;
        GD.Print($"[Sts2CombatAI] AutoWait ({Mode}): {reason}");
    }

    public void RequestSingleStep()
    {
        Mode = AutoPlayMode.SingleStep;
        _cooldown = 0.0;
        _consecutiveFailures = 0;
        _lastDiagMs = 0;
        StatusText = E2Ev3Loc.T("AI 单步执行中...", "AI executing 1 step...");
        GD.Print("[Sts2CombatAI] AutoPlayMode -> SingleStep");
    }

    public void SetMode(AutoPlayMode mode)
    {
        if (mode == AutoPlayMode.Idle)
        {
            Stop("");
            return;
        }
        if (mode != AutoPlayMode.GlobalAuto)
            ContinuousLoop = false;
        Mode = mode;
        _cooldown = 0.0;
        _consecutiveFailures = 0;
        _lastDiagMs = 0;
        StatusText = mode switch
        {
            AutoPlayMode.CombatAuto => E2Ev3Loc.T("仅接管战斗 (Esc 停止)", "Combat Auto ON (Esc stop)"),
            AutoPlayMode.GlobalAuto => ContinuousLoop
                ? FormatLoopStatus(E2Ev3Loc.T("连续自动开局已开启 (Esc 急停)", "Continuous Loop ON (Esc stop)"))
                : E2Ev3Loc.T("全局接管已开启 (Esc 急停)", "Global Auto ON (Esc stop)"),
            _ => "",
        };
        GD.Print($"[Sts2CombatAI] AutoPlayMode -> {mode} (loop={ContinuousLoop})");
    }

    public void ToggleContinuousLoop()
    {
        ContinuousLoop = !ContinuousLoop;
        if (ContinuousLoop)
        {
            Mode = AutoPlayMode.GlobalAuto;
            _cooldown = 0.0;
            _consecutiveFailures = 0;
            _lastDiagMs = 0;
            StatusText = FormatLoopStatus(E2Ev3Loc.T("连打已开启 (局终自动重开)", "Loop ON (auto-restart)"));
            GD.Print($"[Sts2CombatAI] ContinuousLoop -> ON (char={LoopCharEntry}, asc={LoopAscension})");
        }
        else
        {
            StatusText = Mode == AutoPlayMode.GlobalAuto
                ? E2Ev3Loc.T("已关闭连打 (本局结束后停止)", "Loop OFF (stops after this run)")
                : "";
            GD.Print("[Sts2CombatAI] ContinuousLoop -> OFF");
        }
    }

    public void CycleMode()
    {
        var next = Mode switch
        {
            AutoPlayMode.Idle => AutoPlayMode.CombatAuto,
            AutoPlayMode.CombatAuto => AutoPlayMode.GlobalAuto,
            _ => AutoPlayMode.Idle,
        };
        SetMode(next);
    }

    public void Stop(string reason = "")
    {
        if (Mode != AutoPlayMode.Idle || ContinuousLoop)
            GD.Print($"[Sts2CombatAI] AutoPlayMode -> Idle ({reason})");
        Mode = AutoPlayMode.Idle;
        ContinuousLoop = false;
        _cooldown = 0.0;
        _consecutiveFailures = 0;
        StatusText = reason;
    }

    public string FormatLoopSummary()
    {
        int tot = LoopWins + LoopLosses;
        string charNm = LoopCharEntry.ToUpperInvariant() switch
        {
            "IRONCLAD" => E2Ev3Loc.T("铁甲战士", "Ironclad"),
            "FOOL" => E2Ev3Loc.T("愚者", "Fool"),
            "NECROBINDER" => E2Ev3Loc.T("亡灵契约师", "Necrobinder"),
            "REGENT" => E2Ev3Loc.T("储君", "Regent"),
            "DEFECT" => E2Ev3Loc.T("故障机器人", "Defect"),
            _ => E2Ev3Loc.T("静默猎手", "Silent"),
        };
        string ascTag = LoopAscension >= 0 ? $" A{LoopAscension}" : "";
        if (tot == 0)
            return E2Ev3Loc.T($"连打目标: {charNm}{ascTag}", $"Loop: {charNm}{ascTag}");
        return E2Ev3Loc.T(
            $"连打战绩: {LoopWins}胜 {LoopLosses}负 ({(double)LoopWins / tot:P0}) · {charNm}{ascTag}",
            $"Loop: {LoopWins}W {LoopLosses}L ({(double)LoopWins / tot:P0}) · {charNm}{ascTag}");
    }

    string FormatLoopStatus(string detail)
    {
        int tot = LoopWins + LoopLosses;
        return tot > 0 ? $"[{LoopWins}W-{LoopLosses}L] {detail}" : detail;
    }

    static bool IsMacroOverlay(Control? topOverlay) =>
        topOverlay is NRewardsScreen
            or NCardRewardSelectionScreen
            or NChooseARelicSelection
            or NChooseABundleSelectionScreen
            or NDeckUpgradeSelectScreen
            or NDeckTransformSelectScreen
            or NDeckEnchantSelectScreen
            or NDeckCardSelectScreen
            or NCrystalSphereScreen;

    /// <summary>
    /// Called every frame from AdvisorOverlay.OnProcessFrame. Returns true when an action was executed
    /// so the HUD can immediately force a state refresh.
    /// </summary>
    public bool Update(double delta, RunState s, Player me, Control? topOverlay, NPlayerHand? hand, int mctsSims)
    {
        // Remember active run's character & ascension so ContinuousLoop restarts the exact same character & A-level
        // (unless the settings panel pinned an explicit loop character / ascension).
        string curChar = me.Character?.Id.Entry ?? "";
        if (!string.IsNullOrEmpty(curChar))
            LoopCharEntry = IsAutoLoopCharacter() ? curChar.ToUpperInvariant() : LoopCharacterPreference.Trim().ToUpperInvariant();
        if (LoopAscensionPreference >= 0)
            LoopAscension = LoopAscensionPreference;
        else if (s.AscensionLevel >= 0)
            LoopAscension = s.AscensionLevel;

        if (Mode == AutoPlayMode.Idle) return false;

        // Handle Game Over / Victory screen: stop normally, or auto-continue & restart if ContinuousLoop is ON (singleplayer only)!
        if (topOverlay is NGameOverScreen goScr)
        {
            if (!ContinuousLoop || s.Players.Count > 1)
            {
                Stop(E2Ev3Loc.T("对局结束，已停止托管", "Run ended, auto-play stopped"));
                return false;
            }
            return UpdateGameOverLoop(delta, s, me, goScr);
        }

        _countedCurrentRun = false;

        if (_cooldown > 0.0)
        {
            _cooldown -= delta;
            return false;
        }

        // CRITICAL: Never act while STS2 is changing rooms / transitioning between Acts!
        // Acting on NMapScreen during Act 1 -> Act 2 transition hijacks the map vote and skips Act 2's Ancient room!
        if (RunManager.Instance?.IsChangingRooms == true || s.CurrentRoom == null)
        {
            LogWaitDiag("RunManager.IsChangingRooms or CurrentRoom==null");
            _cooldown = 0.25;
            return false;
        }

        // Ignore overlays that are hidden/covered underneath NMapScreen (e.g. NRewardsScreen stays on NOverlayStack after Proceed!)
        if (topOverlay != null && (!GodotObject.IsInstanceValid(topOverlay) || !topOverlay.IsVisibleInTree() || E2Ev3ModAdvisor.IsOverlayStackCovered()))
            topOverlay = null;

        var cm = CombatManager.Instance;
        bool mapOpen = (topOverlay == null || topOverlay is NRewardsScreen || E2Ev3ModAdvisor.IsCrystalSphereFinished(topOverlay))
                       && IsMapReadyToTravel(s);
        if (mapOpen) topOverlay = null;
        bool isMacroOv = !mapOpen && IsMacroOverlay(topOverlay);
        bool inCombat = !isMacroOv && !mapOpen && cm != null && cm.IsInProgress && !cm.IsOverOrEnding && !cm.IsEnding;

        // CombatAuto mode stays armed outside combat without touching any macro screens!
        if (Mode == AutoPlayMode.CombatAuto && !inCombat)
            return false;

        // Macro overlays (Rewards, CardReward, DeckSelect, RelicSelect, Bundle, CrystalSphere) and open Map
        // MUST execute even if CombatManager.IsOverOrEnding is still true right after combat!
        if (isMacroOv || mapOpen)
            return ExecuteMacroStep(s, me, topOverlay, hand, mctsSims);

        // Wait while combat is actively transitioning (starting/ending) with no macro overlay open
        if (cm != null && cm.IsInProgress && (cm.IsStarting || cm.IsEnding || cm.IsOverOrEnding))
        {
            LogWaitDiag($"combat transitioning (starting={cm.IsStarting}, ending={cm.IsEnding}, over={cm.IsOverOrEnding})");
            return false;
        }

        // --- A. Active Combat Path ---
        if (inCombat)
        {
            CombatState? cs = (s.CurrentRoom as CombatRoom)?.CombatState;
            if (cs == null && s.CurrentRoom is EventRoom && NEventRoom.Instance?.EmbeddedCombatRoom != null)
                cs = cm!.DebugOnlyGetState();
            if (cs == null)
            {
                LogWaitDiag("combat state null");
                return false;
            }

            object? cid = cm!.CurrentCombatId;
            if (!Equals(cid, _lastCombatId))
            {
                _lastCombatId = cid;
                _lastRound = -1;
                _actionsThisTurn = 0;
            }

            // A1. In-combat selection overlays MUST run even during Enemy Turn!
            // (e.g. Knowledge Demon's Curse of Knowledge opens NChooseACardSelectionScreen during Enemy Turn!)
            if (topOverlay != null)
            {
                if (topOverlay is NChooseACardSelectionScreen ||
                    topOverlay is NCombatPileCardSelectScreen ||
                    topOverlay is NSimpleCardSelectScreen)
                {
                    return ExecuteInCombatOverlaySelection(s, me, topOverlay, hand, mctsSims);
                }
                LogWaitDiag($"combat blocked by overlay {topOverlay.GetType().Name}");
                return false;
            }

            // A2. In-combat hand selection (Survivor, Acrobatics, Prepared, Armaments, True Grit+, Gambling Chip, enemy-turn discard)
            if (hand != null && hand.IsInCardSelection)
                return ExecuteHandSelectionStep(s, me, hand, mctsSims);

            int curTurn = me.PlayerCombatState?.TurnNumber ?? cs.RoundNumber;
            if (curTurn != _lastRound)
            {
                _lastRound = curTurn;
                _actionsThisTurn = 0;
                // Wait briefly on brand-new turn/combat so start-of-turn relics & opening hand draw finish cleanly
                _cooldown = 0.35;
                return false;
            }

            if (me.Creature.IsDead || cm.IsEnemyTurnStarted || cm.EndingPlayerTurnPhaseOne || cm.EndingPlayerTurnPhaseTwo || cm.IsPlayerReadyToEndTurn(me))
                return false;
            if (cs.CurrentSide != CombatSide.Player)
                return false;

            // A3. Normal combat play
            if (cm.PlayerActionsDisabled) { LogWaitDiag("cm.PlayerActionsDisabled"); return false; }
            var aqs = RunManager.Instance?.ActionQueueSet;
            if (IsLocalActionQueueBusy(aqs, s, me)) { LogWaitDiag("local ActionQueue busy"); return false; }
            if (hand != null && (FHandIsDisabled?.GetValue(hand) is true || hand.InCardPlay))
            {
                LogWaitDiag("hand disabled or in card play");
                return false;
            }
            // CRITICAL: Never act or enqueue EndPlayerTurnAction before STS2 enables EndTurnButton and finishes drawing hand holders!
            var combatUi = (NCombatRoom.Instance ?? NEventRoom.Instance?.EmbeddedCombatRoom)?.Ui;
            if (combatUi?.EndTurnButton is { } etb &&
                (!etb.IsEnabled || (PEndTurnCanEnd?.GetValue(etb) is bool canEnd && !canEnd)))
            {
                LogWaitDiag("EndTurnButton not ready (turn starting/drawing)");
                return false;
            }
            if (hand != null && me.PlayerCombatState != null &&
                hand.ActiveHolders.Count < me.PlayerCombatState.Hand.Cards.Count)
            {
                LogWaitDiag($"waiting for hand draw animation ({hand.ActiveHolders.Count}/{me.PlayerCombatState.Hand.Cards.Count})");
                return false;
            }

            if (_actionsThisTurn >= 80)
            {
                Stop(E2Ev3Loc.T("单回合动作过多已自动暂停", "Paused: too many actions in 1 turn"));
                return false;
            }

            if (mctsSims > 0 && !E2Ev3ModAdvisor.EnsureCombatMctsReadyOrStart(s, me, cs, mctsSims))
            {
                // Non-blocking wait while background MCTS finishes (zero main-thread NN contention, 60 FPS!)
                return false;
            }
            var res = E2Ev3ModAdvisor.EvaluateCurrent(s, me, null, hand, mctsSims);
            if (mctsSims > 0 && E2Ev3ModAdvisor.IsMctsComputingFor(s, me, cs, mctsSims))
            {
                return false;
            }
            if (res == null || res.Options.Count == 0)
            {
                _consecutiveFailures++;
                _cooldown = 0.25;
                if (_consecutiveFailures >= 8) Stop(E2Ev3Loc.T("无可执行动作", "No executable action"));
                return false;
            }

            foreach (var opt in res.Options)
            {
                if (TryExecuteCombatOption(me, cs, hand, opt, out bool endedTurn))
                {
                    _consecutiveFailures = 0;
                    _actionsThisTurn++;
                    StatusText = E2Ev3Loc.T($"执行: {opt.Label}", $"Play: {opt.Label}");
                    GD.Print($"[Sts2CombatAI] AutoPlay T{curTurn}: {opt.Label} (V={res.VWin:P1})");

                    if (Mode == AutoPlayMode.SingleStep)
                        Mode = AutoPlayMode.Idle;

                    _cooldown = KindSeconds(endedTurn ? DelayKind.EndTurn : DelayKind.Combat);
                    return true;
                }
            }

            _consecutiveFailures++;
            _cooldown = 0.25;
            if (_consecutiveFailures >= 6)
                Stop(E2Ev3Loc.T("动作无法执行，已暂停", "Paused: action failed"));
            return false;
        }

        // --- B. Macro (Out-of-Combat) Global Auto-Play Path ---
        return ExecuteMacroStep(s, me, topOverlay, hand, mctsSims);
    }

    // =========================================================================
    // Combat Execution Helpers
    // =========================================================================
    bool TryExecuteCombatOption(Player me, CombatState cs, NPlayerHand? hand, RankedOption opt, out bool endedTurn)
    {
        endedTurn = false;
        int act = opt.EnvActId;

        if (act == 0 || opt.IsSkipOrDone)
        {
            var sync = RunManager.Instance?.ActionQueueSynchronizer;
            if (sync == null) return false;
            int turnNum = me.PlayerCombatState?.TurnNumber ?? cs.RoundNumber;
            sync.RequestEnqueue(new EndPlayerTurnAction(me, turnNum));
            endedTurn = true;
            return true;
        }

        if (act >= 1 && act <= 60 && opt.Card != null)
        {
            if (hand != null && hand.GetCardHolder(opt.Card) == null)
                return false;
            Creature? tgt = opt.Card.TargetType switch
            {
                TargetType.AnyEnemy => opt.Target,
                TargetType.AnyAlly => E2Ev3ModAdvisor.GetAliveAllyTarget(me, cs),
                _ => null,
            };
            if (opt.Card.TargetType is TargetType.AnyEnemy or TargetType.AnyAlly && (tgt == null || !tgt.IsAlive))
                return false;
            return opt.Card.TryManualPlay(tgt);
        }

        if ((act >= 61 && act <= 78) || (act >= 100 && act <= 111))
        {
            if (RunManager.Instance?.IsPotionUseLocked == true) return false;
            int pSlot = act <= 78 ? (act - 61) / 6 : 3 + (act - 100) / 6;
            if (pSlot < 0 || pSlot >= me.PotionSlots.Count) return false;
            PotionModel? pot = me.PotionSlots[pSlot];
            if (pot == null || pot.IsQueued || pot.HasBeenRemovedFromState || !pot.PassesCustomUsabilityCheck)
                return false;
            Creature? tgt = pot.TargetType switch
            {
                TargetType.AnyEnemy => opt.Target,
                TargetType.AnyAlly => E2Ev3ModAdvisor.GetAliveAllyTarget(me, cs),
                TargetType.Self or TargetType.AnyPlayer or TargetType.AllAllies => me.Creature,
                _ => null,
            };
            if (pot.TargetType is TargetType.AnyEnemy or TargetType.AnyAlly && (tgt == null || !tgt.IsAlive))
                return false;
            if (!pot.IsValidTarget(tgt))
            {
                // Fallback: try me.Creature or null if STS2 expects the opposite for a self/untargeted potion
                if (tgt != me.Creature && pot.IsValidTarget(me.Creature)) tgt = me.Creature;
                else if (tgt != null && pot.IsValidTarget(null)) tgt = null;
                else return false;
            }
            pot.EnqueueManualUse(tgt);
            return true;
        }

        return false;
    }

    bool ExecuteHandSelectionStep(RunState s, Player me, NPlayerHand hand, int mctsSims)
    {
        var selectedList = FHandSelected?.GetValue(hand) as IReadOnlyList<CardModel>;
        var selSet = selectedList != null
            ? new HashSet<CardModel>(selectedList, ReferenceEqualityComparer.Instance)
            : new HashSet<CardModel>(ReferenceEqualityComparer.Instance);
        var prefs = FHandPrefs?.GetValue(hand) is CardSelectorPrefs hp ? hp : default;

        if (prefs.MaxSelect > 0 && selSet.Count >= prefs.MaxSelect)
        {
            if (MHandConfirm != null && FHandConfirmBtn?.GetValue(hand) is NButton cBtn && cBtn.IsEnabled)
            {
                MHandConfirm.Invoke(hand, new object[] { cBtn });
                FinishStep(E2Ev3Loc.T("确认提交", "Confirm"), DelayKind.Select);
                return true;
            }
            _cooldown = 0.15;
            return false;
        }

        var res = E2Ev3ModAdvisor.EvaluateCurrent(s, me, null, hand, mctsSims);
        if (res == null || res.Options.Count == 0) { _cooldown = 0.20; return false; }

        foreach (var opt in res.Options)
        {
            if (opt.IsSkipOrDone)
            {
                if (MHandConfirm != null && FHandConfirmBtn?.GetValue(hand) is NButton btn && btn.IsEnabled)
                {
                    MHandConfirm.Invoke(hand, new object[] { btn });
                    FinishStep(opt.Label, DelayKind.Select);
                    return true;
                }
            }
            else if (opt.Card != null && !selSet.Contains(opt.Card) && MHandHolderPressed != null)
            {
                var holder = hand.GetCardHolder(opt.Card);
                if (holder != null)
                {
                    MHandHolderPressed.Invoke(hand, new object[] { holder });
                    FinishStep(opt.Label, DelayKind.Select);
                    return true;
                }
            }
        }

        _cooldown = 0.20;
        return false;
    }

    bool ExecuteInCombatOverlaySelection(RunState s, Player me, Control topOverlay, NPlayerHand? hand, int mctsSims)
    {
        if (topOverlay is NChooseACardSelectionScreen chooseScr)
        {
            if (!IsChooseCardReady(chooseScr)) { _cooldown = 0.15; return false; }
        }
        else if (topOverlay is NCombatPileCardSelectScreen pileCheck)
        {
            if (CountSelected(FPileSelected?.GetValue(pileCheck)) is int selCnt &&
                FPilePrefs?.GetValue(pileCheck) is CardSelectorPrefs pp && pp.MaxSelect > 0 && selCnt >= pp.MaxSelect &&
                MPileComplete != null)
            {
                MPileComplete.Invoke(pileCheck, null);
                FinishStep(E2Ev3Loc.T("确认牌堆选择", "Confirm Pile"), DelayKind.Select);
                return true;
            }
        }
        else if (topOverlay is NSimpleCardSelectScreen simpleCheck)
        {
            if (CountSelected(FSimpleSelected?.GetValue(simpleCheck)) is int selCnt &&
                FSimplePrefs?.GetValue(simpleCheck) is CardSelectorPrefs sp && sp.MaxSelect > 0 && selCnt >= sp.MaxSelect &&
                MSimpleComplete != null)
            {
                MSimpleComplete.Invoke(simpleCheck, null);
                FinishStep(E2Ev3Loc.T("确认选牌", "Confirm"), DelayKind.Select);
                return true;
            }
        }

        var res = E2Ev3ModAdvisor.EvaluateCurrent(s, me, topOverlay, hand, mctsSims);
        if (res == null || res.Options.Count == 0) { _cooldown = 0.20; return false; }

        foreach (var opt in res.Options)
        {
            if (TryExecuteCardSelectOverlay(topOverlay, opt))
                return true;
        }

        _cooldown = 0.20;
        return false;
    }

    // =========================================================================
    // Macro (Out-of-Combat) Execution
    // =========================================================================
    bool ExecuteMacroStep(RunState s, Player me, Control? topOverlay, NPlayerHand? hand, int mctsSims)
    {
        // NOTE: Do NOT gate macro screens on RunManager.ActionQueueSet.IsEmpty!
        // In STS2, Events, Rewards, Card Rewards, and Deck Selections pause an action in ActionQueueSet
        // (PauseActionForPlayerChoice) while waiting for the player to click a UI button.

        // 1. Check 2-step preview confirmation buttons on deck/bundle selection overlays BEFORE re-evaluating!
        if (topOverlay != null && TryClickPendingOverlayConfirm(topOverlay))
            return true;

        // 2. Check Crystal Sphere completion proceed button (only while finished & map is not yet open)
        if (topOverlay is NCrystalSphereScreen csCheck && E2Ev3ModAdvisor.IsCrystalSphereFinished(csCheck))
        {
            if (NMapScreen.Instance?.IsOpen != true &&
                TryClickButton(FCrystalProceed?.GetValue(csCheck) as NClickableControl, E2Ev3Loc.T("离开水晶球", "Leave Crystal Sphere"), DelayKind.Proceed))
                return true;
        }

        var res = E2Ev3ModAdvisor.EvaluateCurrent(s, me, topOverlay, hand, mctsSims);

        // Handle finished rooms whose Proceed button is ready (CombatRoom after Rewards close, Event single Proceed, RestSite/Shop/Treasure Proceed)
        if ((res == null || res.Options.Count == 0) && topOverlay == null)
        {
            if (TryClickRoomProceed(s))
                return true;
        }

        if (res == null || res.Options.Count == 0)
        {
            LogWaitDiag($"macro no options (ov={topOverlay?.GetType().Name ?? "null"}, room={s.CurrentRoom?.GetType().Name ?? "null"}, mapOpen={NMapScreen.Instance?.IsOpen})");
            _cooldown = 0.30;
            return false;
        }

        // A. Active Overlays
        if (topOverlay != null)
        {
            // A1. Card Reward screen
            if (topOverlay is NCardRewardSelectionScreen rewCardScr)
            {
                if (!IsCardRewardReady(rewCardScr)) { _cooldown = 0.15; return false; }
                bool topWantsAlt = res.Options[0].IsReroll || res.Options[0].IsSkipOrDone;
                foreach (var opt in res.Options)
                {
                    if (opt.Card != null && MCardRewSelectCard != null)
                    {
                        var holder = FindCardHolderInTree(rewCardScr, opt.Card);
                        if (holder != null)
                        {
                            MCardRewSelectCard.Invoke(rewCardScr, new object[] { holder });
                            FinishStep(opt.Label, DelayKind.Select);
                            return true;
                        }
                        if (!topWantsAlt) break; // Never fall through to Skip while card holders are still animating in!
                    }
                    else if (topWantsAlt && (opt.IsReroll || opt.IsSkipOrDone))
                    {
                        Node altRoot = (FCardRewAltContainer?.GetValue(rewCardScr) as Node) ?? rewCardScr;
                        var altBtns = new List<NCardRewardAlternativeButton>();
                        CollectDescendants(altRoot, altBtns);
                        NCardRewardAlternativeButton? picked = null;
                        for (int bi = 0; bi < altBtns.Count; bi++)
                        {
                            var ab = altBtns[bi];
                            if (!ab.IsVisibleInTree() || !ab.IsEnabled) continue;
                            bool isRerollBtn = E2Ev3ModAdvisor.IsRerollAltButton(rewCardScr, ab, bi);
                            if (opt.IsReroll && isRerollBtn) { picked = ab; break; }
                            if (!opt.IsReroll && !isRerollBtn) { picked = ab; break; }
                        }
                        if (TryClickButton(picked, opt.Label, DelayKind.Select))
                            return true;
                    }
                }
                _cooldown = 0.25;
                return false;
            }

            // A2. ChooseACard / SimpleCardSelect / CombatPile overlays
            if (topOverlay is NChooseACardSelectionScreen ||
                topOverlay is NSimpleCardSelectScreen ||
                topOverlay is NCombatPileCardSelectScreen)
            {
                if (topOverlay is NChooseACardSelectionScreen cc && !IsChooseCardReady(cc))
                {
                    _cooldown = 0.15;
                    return false;
                }
                foreach (var opt in res.Options)
                {
                    if (TryExecuteCardSelectOverlay(topOverlay, opt))
                        return true;
                }
                _cooldown = 0.25;
                return false;
            }

            // A3. Bundle Selection (ScrollBoxes)
            if (topOverlay is NChooseABundleSelectionScreen bundleScr)
            {
                foreach (var opt in res.Options)
                {
                    if (opt.IsSkipOrDone)
                    {
                        if (TryClickButton(FBundleSkip?.GetValue(bundleScr) as NClickableControl, opt.Label, DelayKind.Select))
                            return true;
                    }
                    else if (opt.BundleIndex >= 0 && MBundleClicked != null)
                    {
                        Node searchRoot = (FBundleRow?.GetValue(bundleScr) as Node) ?? bundleScr;
                        var bundles = new List<NCardBundle>();
                        CollectDescendants(searchRoot, bundles);
                        if (opt.BundleIndex < bundles.Count)
                        {
                            MBundleClicked.Invoke(bundleScr, new object[] { bundles[opt.BundleIndex] });
                            FinishStep(opt.Label, DelayKind.Select);
                            return true;
                        }
                    }
                }
                _cooldown = 0.25;
                return false;
            }

            // A4. Deck Selection screens (Upgrade / Transform / Enchant / Generic Remove/Duplicate)
            if (topOverlay is NDeckUpgradeSelectScreen ||
                topOverlay is NDeckTransformSelectScreen ||
                topOverlay is NDeckEnchantSelectScreen ||
                topOverlay is NDeckCardSelectScreen)
            {
                foreach (var opt in res.Options)
                {
                    if (TryExecuteDeckSelectOverlay(topOverlay, opt))
                        return true;
                }
                _cooldown = 0.25;
                return false;
            }

            // A5. Rewards Screen
            if (topOverlay is NRewardsScreen rewScr)
            {
                var skippedSet = new HashSet<object>(ReferenceEqualityComparer.Instance);
                if (FRewSkippedButtons?.GetValue(rewScr) is IEnumerable skipList)
                    foreach (var sk in skipList) if (sk != null) skippedSet.Add(sk);

                var rBtns = new List<NRewardButton>();
                if (FRewButtons?.GetValue(rewScr) is IEnumerable list)
                {
                    foreach (var item in list)
                    {
                        if (item == null || skippedSet.Contains(item)) continue;
                        if (item is NRewardButton rb && GodotObject.IsInstanceValid(rb))
                            rBtns.Add(rb);
                        else if (item is Node linkedNode && GodotObject.IsInstanceValid(linkedNode))
                            CollectDescendants(linkedNode, rBtns);
                    }
                }
                if (rBtns.Count == 0) CollectDescendants(rewScr, rBtns);

                foreach (var opt in res.Options)
                {
                    if (opt.EnvActId >= 400 && opt.EnvActId <= 404 && opt.PotionSlot >= 0)
                    {
                        if (TryUsePotionOoc(me, opt.PotionSlot, opt.Label))
                            return true;
                    }
                    else if (opt.EnvActId >= 405 && opt.EnvActId <= 409 && opt.PotionSlot >= 0)
                    {
                        if (TryDiscardPotionOoc(me, opt.PotionSlot, opt.Label))
                            return true;
                    }
                    else if (opt.IsSkipOrDone && opt.Reward == null)
                    {
                        if (TryClickButton(FRewProceed?.GetValue(rewScr) as NClickableControl, opt.Label, DelayKind.Proceed))
                            return true;
                    }
                    else if (opt.Reward != null && !opt.IsSkipOrDone)
                    {
                        var match = rBtns.FirstOrDefault(b => b.IsVisibleInTree() && b.IsEnabled && !skippedSet.Contains(b) && ReferenceEquals(b.Reward, opt.Reward))
                            ?? rBtns.FirstOrDefault(b => b.IsVisibleInTree() && b.IsEnabled && !skippedSet.Contains(b) && b.Reward?.GetType() == opt.Reward.GetType());
                        if (TryClickButton(match, opt.Label, DelayKind.Select))
                            return true;
                    }
                }
                // All remaining rewards are recommended to skip -> click Proceed
                if (TryClickButton(FRewProceed?.GetValue(rewScr) as NClickableControl, E2Ev3Loc.T("跳过剩余奖励", "Proceed Rewards"), DelayKind.Proceed))
                    return true;
                LogWaitDiag($"NRewardsScreen unable to click (btns={rBtns.Count}, top={res.Options[0].Label})");
                _cooldown = 0.30;
                return false;
            }

            // A6. Multi-Relic Selection
            if (topOverlay is NChooseARelicSelection relScr)
            {
                if (FChooseRelicSelected?.GetValue(relScr) is true) { _cooldown = 0.20; return false; }
                foreach (var opt in res.Options)
                {
                    if (opt.IsSkipOrDone)
                    {
                        if (TryClickButton(FChooseRelicSkip?.GetValue(relScr) as NClickableControl, opt.Label, DelayKind.Select))
                            return true;
                    }
                    else if (opt.Relic != null && MChooseRelicSelect != null)
                    {
                        Node rowRoot = (FChooseRelicRow?.GetValue(relScr) as Node) ?? relScr;
                        var holder = FindDescendant<NRelicBasicHolder>(rowRoot, h =>
                            h.IsVisibleInTree() && (ReferenceEquals(h.Relic?.Model, opt.Relic) || h.Relic?.Model?.Id.Entry == opt.Relic.Id.Entry));
                        if (holder != null)
                        {
                            MChooseRelicSelect.Invoke(relScr, new object[] { holder });
                            FinishStep(opt.Label, DelayKind.Select);
                            return true;
                        }
                    }
                }
                _cooldown = 0.25;
                return false;
            }

            // A7. Crystal Sphere
            if (topOverlay is NCrystalSphereScreen csScr)
            {
                bool csFinished = E2Ev3ModAdvisor.IsCrystalSphereFinished(csScr);
                foreach (var opt in res.Options)
                {
                    if (opt.IsSkipOrDone)
                    {
                        if (TryClickButton(FCrystalProceed?.GetValue(csScr) as NClickableControl, opt.Label, DelayKind.Proceed))
                            return true;
                    }
                    else if (!csFinished && opt.GridX >= 0 && opt.GridY >= 0)
                    {
                        Node cellRoot = (FCrystalCells?.GetValue(csScr) as Node) ?? csScr;
                        var cell = FindDescendant<NCrystalSphereCell>(cellRoot, c =>
                            c.IsVisibleInTree() && c.Entity != null && c.Entity.X == opt.GridX && c.Entity.Y == opt.GridY);
                        if (TryClickButton(cell, opt.Label, DelayKind.Select))
                            return true;
                    }
                }
                _cooldown = 0.30;
                return false;
            }

            // Unknown modal overlay (e.g. Pause/Settings/DeckView) -> wait cleanly
            _cooldown = 0.30;
            return false;
        }

        // B. Map Screen (STRICTLY guarded: never travel during room/Act transitions or unfinished Ancient/Event rooms!)
        if (IsMapReadyToTravel(s) && NMapScreen.Instance is { } mapScr)
        {
            // In co-op, once the local player has voted for a map node, wait cleanly for teammates instead of re-clicking!
            if (s.Players.Count > 1 && RunManager.Instance?.MapSelectionSynchronizer?.GetVote(me).HasValue == true)
            {
                StatusText = E2Ev3Loc.T("已投票选路，等待队友...", "Map vote cast, waiting for teammate...");
                _cooldown = 0.40;
                return false;
            }
            foreach (var opt in res.Options)
            {
                if (opt.EnvActId >= 400 && opt.EnvActId <= 404 && opt.PotionSlot >= 0)
                {
                    if (TryUsePotionOoc(me, opt.PotionSlot, opt.Label)) return true;
                }
                else if (opt.EnvActId >= 405 && opt.EnvActId <= 409 && opt.PotionSlot >= 0)
                {
                    if (TryDiscardPotionOoc(me, opt.PotionSlot, opt.Label)) return true;
                }
                else if (opt.MapPoint != null)
                {
                    var mpNode = FindMapPointNode(mapScr, opt.MapPoint);
                    if (mpNode != null && GodotObject.IsInstanceValid(mpNode) &&
                        mpNode.IsVisibleInTree() && mpNode.State == MapPointState.Travelable && mpNode.IsEnabled)
                    {
                        mpNode.ForceClick();
                        FinishStep(opt.Label, DelayKind.Map);
                        return true;
                    }
                }
            }
            LogWaitDiag($"MapScreen waiting for travelable node (top={res.Options[0].Label})");
            _cooldown = 0.30;
            return false;
        }

        // C. Regular Shop (NMerchantRoom)
        if (s.CurrentRoom is MerchantRoom && NMerchantRoom.Instance is { } shopRoom &&
            GodotObject.IsInstanceValid(shopRoom) && shopRoom.IsVisibleInTree())
        {
            var inv = shopRoom.Inventory;
            bool invOpen = inv != null && GodotObject.IsInstanceValid(inv) && inv.IsOpen;
            var topShopOpt = res.Options[0];
            bool topWantsLeave = topShopOpt.EnvActId == 141 || topShopOpt.IsSkipOrDone;

            // Never fall through from a desired purchase/potion action to Leave Shop while MerchantButton/slots are animating in!
            if (topWantsLeave)
            {
                if (invOpen && inv != null)
                {
                    if (TryClickButton(FInvBackBtn?.GetValue(inv) as NClickableControl, E2Ev3Loc.T("关闭货架", "Close Shop"), DelayKind.Macro))
                        return true;
                }
                else if (TryClickButton(shopRoom.ProceedButton, topShopOpt.Label, DelayKind.Proceed))
                    return true;
                _cooldown = 0.25;
                return false;
            }

            foreach (var opt in res.Options)
            {
                if (opt.EnvActId == 141 || opt.IsSkipOrDone)
                    break; // Top recommendation is NOT Leave — wait for UI instead of walking out!
                if (opt.EnvActId >= 400 && opt.EnvActId <= 404 && opt.PotionSlot >= 0)
                {
                    if (TryUsePotionOoc(me, opt.PotionSlot, opt.Label)) return true;
                }
                else if (opt.EnvActId >= 405 && opt.EnvActId <= 409 && opt.PotionSlot >= 0)
                {
                    if (TryDiscardPotionOoc(me, opt.PotionSlot, opt.Label)) return true;
                }
                else if (opt.ShopEntry != null)
                {
                    if (!invOpen)
                    {
                        if (TryClickButton(shopRoom.MerchantButton, E2Ev3Loc.T("打开商店", "Open Shop"), DelayKind.Macro))
                            return true;
                        break; // MerchantButton still animating in -> wait next tick!
                    }
                    else if (inv != null && MMerchantSlotSelected != null)
                    {
                        var slot = FindDescendant<NMerchantSlot>(inv, sl =>
                            sl.IsVisibleInTree() && ReferenceEquals(sl.Entry, opt.ShopEntry) &&
                            sl.Entry != null && sl.Entry.IsStocked && sl.Entry.EnoughGold);
                        if (slot != null)
                        {
                            MMerchantSlotSelected.Invoke(slot, null);
                            FinishStep(opt.Label, DelayKind.Macro);
                            return true;
                        }
                    }
                }
            }
            _cooldown = 0.25;
            return false;
        }

        // D. Fake Shop (NFakeMerchant)
        if (NEventRoom.Instance?.CustomEventNode is NFakeMerchant fmRoom &&
            GodotObject.IsInstanceValid(fmRoom) && fmRoom.IsVisibleInTree())
        {
            var inv = fmRoom.Inventory;
            bool invOpen = inv != null && GodotObject.IsInstanceValid(inv) && inv.IsOpen;
            var topFakeOpt = res.Options[0];
            bool topWantsLeave = topFakeOpt.EnvActId == 141 || topFakeOpt.IsSkipOrDone;

            if (topWantsLeave)
            {
                if (invOpen && inv != null)
                {
                    if (TryClickButton(FInvBackBtn?.GetValue(inv) as NClickableControl, E2Ev3Loc.T("关闭假商店", "Close Fake Shop"), DelayKind.Macro))
                        return true;
                }
                else if (TryClickButton(FFakeMerchProceed?.GetValue(fmRoom) as NClickableControl, topFakeOpt.Label, DelayKind.Proceed))
                    return true;
                _cooldown = 0.25;
                return false;
            }

            foreach (var opt in res.Options)
            {
                if (opt.EnvActId == 141 || opt.IsSkipOrDone)
                    break;
                if (opt.EnvActId >= 400 && opt.EnvActId <= 404 && opt.PotionSlot >= 0)
                {
                    if (TryUsePotionOoc(me, opt.PotionSlot, opt.Label)) return true;
                }
                else if (opt.ShopEntry != null)
                {
                    if (!invOpen)
                    {
                        if (TryClickButton(fmRoom.MerchantButton, E2Ev3Loc.T("打开假商店", "Open Fake Shop"), DelayKind.Macro))
                            return true;
                        break;
                    }
                    else if (inv != null && MMerchantSlotSelected != null)
                    {
                        var slot = FindDescendant<NMerchantSlot>(inv, sl =>
                            sl.IsVisibleInTree() && ReferenceEquals(sl.Entry, opt.ShopEntry) &&
                            sl.Entry != null && sl.Entry.IsStocked && sl.Entry.EnoughGold);
                        if (slot != null)
                        {
                            MMerchantSlotSelected.Invoke(slot, null);
                            FinishStep(opt.Label, DelayKind.Macro);
                            return true;
                        }
                    }
                }
            }
            _cooldown = 0.25;
            return false;
        }

        // E. Rest Site (NRestSiteRoom)
        if (s.CurrentRoom is RestSiteRoom && NRestSiteRoom.Instance is { } restRoom &&
            GodotObject.IsInstanceValid(restRoom) && restRoom.IsVisibleInTree())
        {
            var topRestOpt = res.Options[0];
            bool topWantsLeave = topRestOpt.EnvActId == 124 || topRestOpt.IsSkipOrDone;
            if (topWantsLeave)
            {
                if (TryClickButton(restRoom.ProceedButton, topRestOpt.Label, DelayKind.Proceed))
                    return true;
                _cooldown = 0.25;
                return false;
            }

            foreach (var opt in res.Options)
            {
                if (opt.EnvActId == 124 || opt.IsSkipOrDone)
                    break; // Never fall through from Heal/Smith to Leave Rest Site!
                if (opt.RestOption != null)
                {
                    var btn = FindDescendant<NRestSiteButton>(restRoom, b =>
                        b.IsVisibleInTree() && b.IsEnabled &&
                        (ReferenceEquals(b.Option, opt.RestOption) || b.Option?.GetType() == opt.RestOption.GetType()));
                    if (TryClickButton(btn, opt.Label, DelayKind.Macro))
                        return true;
                }
            }
            _cooldown = 0.25;
            return false;
        }

        // F. Event / Ancient Room (NEventRoom)
        if (s.CurrentRoom is EventRoom && NEventRoom.Instance is { } evRoom &&
            GodotObject.IsInstanceValid(evRoom) && evRoom.IsVisibleInTree())
        {
            // In co-op shared events, once local player has cast a vote for this page, wait cleanly for teammates!
            if (s.Players.Count > 1 && RunManager.Instance?.EventSynchronizer is { } evSync)
            {
                bool alreadyVoted = false;
                try { alreadyVoted = evSync.IsShared && evSync.GetPlayerVote(me).HasValue; } catch { }
                if (alreadyVoted)
                {
                    StatusText = E2Ev3Loc.T("已投票事件，等待队友...", "Event vote cast, waiting for teammate...");
                    _cooldown = 0.40;
                    return false;
                }
            }

            // Ancient rooms show a dialogue box before the 3 relic option buttons appear — advance dialogue automatically!
            if (evRoom.Layout is NAncientEventLayout ancLayout &&
                FAncientDialogueHitbox?.GetValue(ancLayout) is NClickableControl dlgBox &&
                GodotObject.IsInstanceValid(dlgBox) && dlgBox.IsVisibleInTree() && dlgBox.IsEnabled)
            {
                if (TryClickButton(dlgBox, E2Ev3Loc.T("继续先古对话", "Advance Ancient Dialogue"), DelayKind.Macro))
                    return true;
            }

            var btns = GetVisibleEventButtons(evRoom);
            foreach (var opt in res.Options)
            {
                NEventOptionButton? matched = null;
                if (opt.EventOption != null)
                {
                    matched = btns.FirstOrDefault(b => ReferenceEquals(b.Option, opt.EventOption))
                        ?? btns.FirstOrDefault(b => !string.IsNullOrEmpty(opt.EventOption.TextKey) && b.Option?.TextKey == opt.EventOption.TextKey);
                }
                if (matched == null && opt.EnvActId >= 119)
                {
                    int idx = opt.EnvActId - 119;
                    matched = btns.FirstOrDefault(b => PEventBtnIndex?.GetValue(b) is int bi && bi == idx)
                        ?? (idx >= 0 && idx < btns.Count ? btns[idx] : null);
                }
                if (TryClickButton(matched, opt.Label, DelayKind.Macro))
                    return true;
            }
            _cooldown = 0.30;
            return false;
        }

        // G. Treasure Room (NTreasureRoom)
        if (s.CurrentRoom is TreasureRoom)
        {
            // In co-op shared treasure rooms, once local player has voted for a relic (or skip), wait cleanly for teammates!
            if (s.Players.Count > 1 && RunManager.Instance?.TreasureRoomRelicSynchronizer is { CurrentRelics.Count: > 0 } trSync)
            {
                bool alreadyVoted = false;
                try { alreadyVoted = trSync.GetPlayerVote(me)?.voteReceived == true; } catch { }
                if (alreadyVoted)
                {
                    StatusText = E2Ev3Loc.T("已选择遗物，等待队友...", "Relic vote cast, waiting for teammate...");
                    _cooldown = 0.40;
                    return false;
                }
            }

            var trRoom = NRun.Instance?.TreasureRoom;
            if (trRoom == null || !GodotObject.IsInstanceValid(trRoom) || !trRoom.IsVisibleInTree())
                trRoom = NGame.Instance != null ? FindDescendant<NTreasureRoom>(NGame.Instance, t => t.IsVisibleInTree()) : null;
            if (trRoom != null && GodotObject.IsInstanceValid(trRoom))
            {
                foreach (var opt in res.Options)
                {
                    if (opt.IsChestOpen)
                    {
                        var chestBtn = FTreasureChestBtn?.GetValue(trRoom) as NClickableControl;
                        if (chestBtn != null && GodotObject.IsInstanceValid(chestBtn) && chestBtn.IsVisibleInTree() && chestBtn.IsEnabled)
                        {
                            chestBtn.ForceClick();
                            // If ForceClick's Released signal wasn't enough to trigger OnChestButtonReleased, invoke directly
                            if (chestBtn.IsEnabled && MTreasureChestReleased != null)
                                MTreasureChestReleased.Invoke(trRoom, new object[] { chestBtn });
                            FinishStep(opt.Label, DelayKind.Macro);
                            return true;
                        }
                    }
                    else if (opt.IsSkipOrDone)
                    {
                        if (TryClickButton(trRoom.ProceedButton, opt.Label, DelayKind.Proceed))
                            return true;
                    }
                    else if (opt.Relic != null)
                    {
                        var relCol = FTreasureRelicCol?.GetValue(trRoom) as NTreasureRoomRelicCollection;
                        var holder = relCol?.HoldersInUse?.FirstOrDefault(h =>
                            GodotObject.IsInstanceValid(h) && h.IsVisibleInTree() && h.IsEnabled &&
                            (ReferenceEquals(h.Relic?.Model, opt.Relic) || h.Relic?.Model?.Id.Entry == opt.Relic.Id.Entry));
                        if (TryClickButton(holder, opt.Label, DelayKind.Select))
                            return true;
                    }
                }
                // Fallback: if chest is already opened and Proceed is enabled, leave Treasure Room
                if (TryClickButton(trRoom.ProceedButton, E2Ev3Loc.T("离开宝箱房", "Leave Treasure Room"), DelayKind.Proceed))
                    return true;
                LogWaitDiag($"TreasureRoom waiting (top={res.Options[0].Label}, procEn={trRoom.ProceedButton?.IsEnabled})");
            }
            _cooldown = 0.30;
            return false;
        }

        // H. Finished Combat Room (Proceed button visible after Rewards screen closes)
        if (s.CurrentRoom is CombatRoom && CombatManager.Instance?.IsInProgress != true)
        {
            if (TryClickButton(NCombatRoom.Instance?.ProceedButton, E2Ev3Loc.T("继续 / 打开地图", "Proceed / Open Map"), DelayKind.Proceed))
                return true;
        }

        _cooldown = 0.30;
        return false;
    }

    // =========================================================================
    // Continuous Loop: GameOver -> Timeline -> MainMenu -> CharacterSelect -> Embark
    // =========================================================================
    bool UpdateGameOverLoop(double delta, RunState s, Player me, NGameOverScreen goScr)
    {
        if (!_countedCurrentRun)
        {
            _countedCurrentRun = true;
            bool won = false;
            try
            {
                if (FGameOverHistory?.GetValue(goScr) is RunHistory hist)
                    won = hist.Win;
                else
                    won = s.CurrentRoom?.IsVictoryRoom == true || (s.CurrentActIndex >= 2 && me.Creature.IsAlive);
            }
            catch { }
            if (won) LoopWins++; else LoopLosses++;
            GD.Print($"[Sts2CombatAI] ContinuousLoop Run Finished: {(won ? "WIN" : "LOSS")} (Score={LoopWins}W-{LoopLosses}L, next={LoopCharEntry} A{LoopAscension})");
            StatusText = FormatLoopStatus(won
                ? E2Ev3Loc.T("本局胜利! 准备自动重开...", "Victory! Restarting...")
                : E2Ev3Loc.T("本局结束，准备自动重开...", "Run over, restarting..."));
            _cooldown = KindSeconds(DelayKind.GameOver);
            return true;
        }

        if (_cooldown > 0.0)
        {
            _cooldown -= delta;
            return false;
        }

        // Step 1: Click Continue button (transitions from death/victory banner to score summary)
        if (TryClickButton(FGameOverContinue?.GetValue(goScr) as NClickableControl, E2Ev3Loc.T("结算继续", "GameOver Continue"), DelayKind.GameOver))
            return true;

        // Step 2: Click Return to Main Menu button
        if (TryClickButton(FGameOverMainMenu?.GetValue(goScr) as NClickableControl, E2Ev3Loc.T("返回主菜单重开", "Return to Main Menu"), DelayKind.GameOver))
            return true;

        _cooldown = 0.35;
        return false;
    }

    /// <summary>
    /// Called every frame from AdvisorOverlay.OnProcessFrame when NOT inside an active run and ContinuousLoop is ON.
    /// Drives Timeline (if unlocked) -> MainMenu -> Singleplayer -> Standard -> Character Select (Silent/last char + same Ascension) -> Embark!
    /// </summary>
    bool IsAutoLoopCharacter() =>
        string.IsNullOrWhiteSpace(LoopCharacterPreference) ||
        string.Equals(LoopCharacterPreference.Trim(), "AUTO", StringComparison.OrdinalIgnoreCase);

    public bool UpdateMenuLoop(double delta)
    {
        if (!ContinuousLoop || Mode != AutoPlayMode.GlobalAuto)
            return false;

        if (_cooldown > 0.0)
        {
            _cooldown -= delta;
            return false;
        }

        // Handle post-run Timeline unlock screen if STS2 opened it automatically
        if (NTimelineScreen.Instance is { } tl && GodotObject.IsInstanceValid(tl) && tl.IsVisibleInTree())
        {
            if (TryClickButton(FTimelineBack?.GetValue(tl) as NClickableControl, E2Ev3Loc.T("跳过时间线返回主菜单", "Leave Timeline"), DelayKind.Menu))
                return true;
            _cooldown = 0.35;
            return false;
        }

        var mm = NGame.Instance?.MainMenu;
        if (mm == null || !GodotObject.IsInstanceValid(mm) || !mm.IsVisibleInTree())
        {
            _cooldown = 0.35;
            return false;
        }

        var topSub = mm.SubmenuStack?.Peek();

        // 1. Root Main Menu -> open Singleplayer submenu
        if (topSub == null)
        {
            mm.OpenSingleplayerSubmenu();
            FinishStep(E2Ev3Loc.T("进入单人模式", "Open Singleplayer"), DelayKind.Menu);
            return true;
        }

        // 2. Timeline submenu inside Main Menu -> Back
        if (topSub is NTimelineScreen tlSub)
        {
            if (TryClickButton(FTimelineBack?.GetValue(tlSub) as NClickableControl, E2Ev3Loc.T("退出时间线", "Back from Timeline"), DelayKind.Menu))
                return true;
            _cooldown = 0.35;
            return false;
        }

        // 3. Singleplayer submenu -> click Standard mode
        if (topSub is NSingleplayerSubmenu spMenu)
        {
            if (TryClickButton(FSingleplayerStdBtn?.GetValue(spMenu) as NClickableControl, E2Ev3Loc.T("选择标准模式", "Open Standard Run"), DelayKind.Menu))
                return true;
            _cooldown = 0.35;
            return false;
        }

        // 4. Character Select screen -> pick LoopCharEntry (default SILENT), restore Ascension, click Embark!
        if (topSub is NCharacterSelectScreen charScr)
        {
            Node btnRoot = (FCharBtnContainer?.GetValue(charScr) as Node) ?? charScr;
            var charBtns = new List<NCharacterSelectButton>();
            CollectDescendants(btnRoot, charBtns);
            string targetChar = IsAutoLoopCharacter()
                ? (string.IsNullOrEmpty(LoopCharEntry) ? "SILENT" : LoopCharEntry)
                : LoopCharacterPreference.Trim().ToUpperInvariant();
            var targetBtn = charBtns.FirstOrDefault(b =>
                GodotObject.IsInstanceValid(b) && !b.IsLocked &&
                string.Equals(b.Character?.Id.Entry, targetChar, StringComparison.OrdinalIgnoreCase))
                ?? charBtns.FirstOrDefault(b =>
                    GodotObject.IsInstanceValid(b) && !b.IsLocked &&
                    string.Equals(b.Character?.Id.Entry, "SILENT", StringComparison.OrdinalIgnoreCase));

            if (targetBtn != null && !targetBtn.IsSelected && targetBtn.IsEnabled)
            {
                targetBtn.ForceClick();
                FinishStep(E2Ev3Loc.T($"选择角色: {targetChar}", $"Select {targetChar}"), DelayKind.Menu);
                return true;
            }

            int targetAsc = LoopAscensionPreference >= 0 ? LoopAscensionPreference : LoopAscension;
            if (targetAsc >= 0 && FCharAscPanel?.GetValue(charScr) is NAscensionPanel ascPanel &&
                GodotObject.IsInstanceValid(ascPanel) && ascPanel.Ascension != targetAsc)
            {
                ascPanel.SetAscensionLevel(targetAsc);
                FinishStep(E2Ev3Loc.T($"设置进阶: A{targetAsc}", $"Set Ascension A{targetAsc}"), DelayKind.Menu);
                return true;
            }

            if (TryClickButton(FCharEmbarkBtn?.GetValue(charScr) as NClickableControl, E2Ev3Loc.T("自动出发新对局!", "Embark New Run!"), DelayKind.MenuStart))
                return true;

            _cooldown = 0.35;
            return false;
        }

        _cooldown = 0.40;
        return false;
    }

    // =========================================================================
    // Low-Level UI Helpers
    // =========================================================================
    static bool IsContainerVisible(object? obj) =>
        obj is Control c && GodotObject.IsInstanceValid(c) && c.IsVisibleInTree();

    static bool HasSelectedEnough(object? selectedObj, object? prefsObj)
    {
        int cnt = CountSelected(selectedObj);
        if (cnt <= 0) return false;
        if (prefsObj is CardSelectorPrefs p)
        {
            int target = p.MaxSelect > 0 ? p.MaxSelect : Math.Max(1, p.MinSelect);
            return cnt >= target;
        }
        return true;
    }

    bool TryClickPendingOverlayConfirm(Control topOverlay)
    {
        if (topOverlay is NChooseABundleSelectionScreen bScr && FBundleSelected?.GetValue(bScr) != null)
        {
            if (TryClickButton(FBundlePreviewConfirm?.GetValue(bScr) as NClickableControl, E2Ev3Loc.T("确认卡包", "Confirm Bundle"), DelayKind.Select))
                return true;
        }
        else if (topOverlay is NDeckUpgradeSelectScreen du)
        {
            int sel = CountSelected(FDeckUpgSelected?.GetValue(du));
            if (sel > 0 && IsContainerVisible(FDeckUpgSingleCont?.GetValue(du)) &&
                TryClickButton(FDeckUpgSingleConfirm?.GetValue(du) as NClickableControl, E2Ev3Loc.T("确认升级", "Confirm Upgrade"), DelayKind.Select)) return true;
            if (sel > 0 && IsContainerVisible(FDeckUpgMultiCont?.GetValue(du)) &&
                TryClickButton(FDeckUpgMultiConfirm?.GetValue(du) as NClickableControl, E2Ev3Loc.T("确认升级", "Confirm Upgrade"), DelayKind.Select)) return true;
        }
        else if (topOverlay is NDeckTransformSelectScreen dt)
        {
            var selObj = FDeckTrSelected?.GetValue(dt);
            if (CountSelected(selObj) > 0 && IsContainerVisible(FDeckTrPreviewCont?.GetValue(dt)) &&
                TryClickButton(FDeckTrPreviewConfirm?.GetValue(dt) as NClickableControl, E2Ev3Loc.T("确认变化", "Confirm Transform"), DelayKind.Select)) return true;
            if (HasSelectedEnough(selObj, FDeckTrPrefs?.GetValue(dt)) &&
                TryClickButton(FDeckTrConfirm?.GetValue(dt) as NClickableControl, E2Ev3Loc.T("确认变化", "Confirm Transform"), DelayKind.Select)) return true;
        }
        else if (topOverlay is NDeckEnchantSelectScreen de)
        {
            var selObj = FDeckEnchSelected?.GetValue(de);
            if (CountSelected(selObj) > 0 && IsContainerVisible(FDeckEnchSingleCont?.GetValue(de)) &&
                TryClickButton(FDeckEnchSingleConfirm?.GetValue(de) as NClickableControl, E2Ev3Loc.T("确认附魔", "Confirm Enchant"), DelayKind.Select)) return true;
            if (CountSelected(selObj) > 0 && IsContainerVisible(FDeckEnchMultiCont?.GetValue(de)) &&
                TryClickButton(FDeckEnchMultiConfirm?.GetValue(de) as NClickableControl, E2Ev3Loc.T("确认附魔", "Confirm Enchant"), DelayKind.Select)) return true;
            if (HasSelectedEnough(selObj, FDeckEnchPrefs?.GetValue(de)) &&
                TryClickButton(FDeckEnchConfirm?.GetValue(de) as NClickableControl, E2Ev3Loc.T("确认附魔", "Confirm Enchant"), DelayKind.Select)) return true;
        }
        else if (topOverlay is NDeckCardSelectScreen dc)
        {
            var selObj = FDeckSelected?.GetValue(dc);
            if (CountSelected(selObj) > 0 && IsContainerVisible(FDeckPreviewCont?.GetValue(dc)) &&
                TryClickButton(FDeckPreviewConfirm?.GetValue(dc) as NClickableControl, E2Ev3Loc.T("确认选择", "Confirm"), DelayKind.Select)) return true;
            if (HasSelectedEnough(selObj, FDeckPrefs?.GetValue(dc)) &&
                TryClickButton(FDeckConfirm?.GetValue(dc) as NClickableControl, E2Ev3Loc.T("确认选择", "Confirm"), DelayKind.Select)) return true;
        }
        return false;
    }

    bool TryExecuteCardSelectOverlay(Control topOverlay, RankedOption opt)
    {
        if (topOverlay is NChooseACardSelectionScreen choose)
        {
            if (opt.IsSkipOrDone)
            {
                if (MChooseSkip != null && FChooseSkipBtn?.GetValue(choose) is NButton skipBtn && skipBtn.IsEnabled)
                {
                    MChooseSkip.Invoke(choose, new object[] { skipBtn });
                    FinishStep(opt.Label, DelayKind.Select);
                    return true;
                }
            }
            else if (opt.Card != null && MChooseSelectHolder != null && FChooseCardRow?.GetValue(choose) is Control row)
            {
                foreach (Node child in row.GetChildren())
                {
                    if (child is NCardHolder holder && ReferenceEquals(holder.CardModel, opt.Card))
                    {
                        MChooseSelectHolder.Invoke(choose, new object[] { holder });
                        FinishStep(opt.Label, DelayKind.Select);
                        return true;
                    }
                }
            }
        }
        else if (topOverlay is NCombatPileCardSelectScreen pileScr)
        {
            if (opt.IsSkipOrDone && MPileComplete != null)
            {
                MPileComplete.Invoke(pileScr, null);
                FinishStep(opt.Label, DelayKind.Select);
                return true;
            }
            if (opt.Card != null && MPileCardClicked != null)
            {
                MPileCardClicked.Invoke(pileScr, new object[] { opt.Card });
                FinishStep(opt.Label, DelayKind.Select);
                return true;
            }
        }
        else if (topOverlay is NSimpleCardSelectScreen simpleScr)
        {
            if (opt.IsSkipOrDone && MSimpleComplete != null)
            {
                MSimpleComplete.Invoke(simpleScr, null);
                FinishStep(opt.Label, DelayKind.Select);
                return true;
            }
            if (opt.Card != null && MSimpleCardClicked != null)
            {
                MSimpleCardClicked.Invoke(simpleScr, new object[] { opt.Card });
                FinishStep(opt.Label, DelayKind.Select);
                return true;
            }
        }
        return false;
    }

    bool TryExecuteDeckSelectOverlay(Control topOverlay, RankedOption opt)
    {
        if (opt.IsSkipOrDone)
        {
            static NClickableControl? PickActive(object? a, object? b)
            {
                if (a is NClickableControl ca && GodotObject.IsInstanceValid(ca) && ca.IsVisibleInTree() && ca.IsEnabled) return ca;
                if (b is NClickableControl cb && GodotObject.IsInstanceValid(cb) && cb.IsVisibleInTree() && cb.IsEnabled) return cb;
                return (a as NClickableControl) ?? (b as NClickableControl);
            }
            NClickableControl? btn = topOverlay switch
            {
                NDeckCardSelectScreen dc => PickActive(FDeckConfirm?.GetValue(dc), FDeckClose?.GetValue(dc)),
                NDeckTransformSelectScreen dt => PickActive(FDeckTrConfirm?.GetValue(dt), FDeckTrClose?.GetValue(dt)),
                NDeckEnchantSelectScreen de => PickActive(FDeckEnchConfirm?.GetValue(de), FDeckEnchClose?.GetValue(de)),
                NDeckUpgradeSelectScreen du => FDeckUpgClose?.GetValue(du) as NClickableControl,
                _ => null,
            };
            return TryClickButton(btn, opt.Label, DelayKind.Select);
        }

        if (opt.Card == null) return false;

        MethodInfo? clickMethod = topOverlay switch
        {
            NDeckUpgradeSelectScreen => MDeckUpgClicked,
            NDeckTransformSelectScreen => MDeckTrClicked,
            NDeckEnchantSelectScreen => MDeckEnchClicked,
            NDeckCardSelectScreen => MDeckCardClicked,
            _ => null,
        };
        if (clickMethod == null) return false;
        clickMethod.Invoke(topOverlay, new object[] { opt.Card });
        FinishStep(opt.Label, DelayKind.Select);
        return true;
    }

    bool TryUsePotionOoc(Player me, int slot, string label)
    {
        if (RunManager.Instance?.IsPotionUseLocked == true) return false;
        if (slot < 0 || slot >= me.PotionSlots.Count) return false;
        PotionModel? pot = me.PotionSlots[slot];
        if (pot == null || pot.IsQueued || pot.HasBeenRemovedFromState || !pot.PassesCustomUsabilityCheck)
            return false;
        Creature? tgt = pot.TargetType is TargetType.Self or TargetType.AnyPlayer or TargetType.AllAllies
            ? me.Creature
            : null;
        if (!pot.IsValidTarget(tgt))
        {
            if (tgt != me.Creature && pot.IsValidTarget(me.Creature)) tgt = me.Creature;
            else if (tgt != null && pot.IsValidTarget(null)) tgt = null;
            else return false;
        }
        pot.EnqueueManualUse(tgt);
        FinishStep(label, DelayKind.Macro);
        return true;
    }

    bool TryDiscardPotionOoc(Player me, int slot, string label)
    {
        if (slot < 0 || slot >= me.PotionSlots.Count || me.PotionSlots[slot] == null) return false;
        var sync = RunManager.Instance?.ActionQueueSynchronizer;
        if (sync == null) return false;
        sync.RequestEnqueue(new DiscardPotionGameAction(me, (uint)slot, false));
        FinishStep(label, DelayKind.Macro);
        return true;
    }

    static bool IsLocalActionQueueBusy(MegaCrit.Sts2.Core.GameActions.Multiplayer.ActionQueueSet? aqs, RunState s, Player me)
    {
        if (aqs == null || aqs.IsEmpty) return false;
        if (s.Players.Count <= 1) return true;
        try
        {
            if (aqs.ActionQueueIsPaused(me.NetId)) return true;
            if (FActionQueues?.GetValue(aqs) is IEnumerable list)
            {
                foreach (var q in list)
                {
                    if (q == null) continue;
                    var qt = q.GetType();
                    _fAqOwnerId ??= qt.GetField("ownerId", BF);
                    _fAqActions ??= qt.GetField("actions", BF);
                    _fAqPaused ??= qt.GetField("isPaused", BF);
                    if (_fAqOwnerId?.GetValue(q) is ulong oid && oid == me.NetId)
                    {
                        bool paused = _fAqPaused?.GetValue(q) is true;
                        int cnt = (_fAqActions?.GetValue(q) as ICollection)?.Count ?? 0;
                        return paused || cnt > 0;
                    }
                }
            }
        }
        catch { }
        return !aqs.IsEmpty;
    }

    static bool IsMapReadyToTravel(RunState s)
    {
        if (RunManager.Instance?.IsChangingRooms == true || s.CurrentRoom == null)
            return false;
        var mapScr = NMapScreen.Instance;
        if (mapScr == null || !GodotObject.IsInstanceValid(mapScr) ||
            !mapScr.IsOpen || !mapScr.IsTravelEnabled || mapScr.IsTraveling || !mapScr.IsVisibleInTree())
            return false;

        // Never travel off an unfinished Ancient/Event room!
        // (During Act 1 -> Act 2 transition, NMapScreen can momentarily have IsOpen && IsTravelEnabled before Ancient loads.)
        // In co-op, evRoom.IsPreFinished waits for ALL players to finish Ancient, so also check localEv.IsFinished!
        if (s.CurrentRoom is EventRoom evRoom && !evRoom.IsPreFinished)
        {
            var localEv = RunManager.Instance?.EventSynchronizer?.GetLocalEvent() ?? evRoom.LocalMutableEvent;
            if (localEv?.IsFinished != true &&
                (evRoom.CanonicalEvent is MegaCrit.Sts2.Core.Models.AncientEventModel ||
                 (localEv?.CurrentOptions != null && localEv.CurrentOptions.Any(o => !o.IsProceed && !o.IsLocked))))
                return false;
        }
        return true;
    }

    bool TryClickRoomProceed(RunState s)
    {
        if (RunManager.Instance?.IsChangingRooms == true) return false;

        if (s.CurrentRoom is EventRoom)
            return TryClickSingleEventProceed();

        if (s.CurrentRoom is CombatRoom && CombatManager.Instance?.IsInProgress != true)
            return TryClickButton(NCombatRoom.Instance?.ProceedButton, E2Ev3Loc.T("继续 / 打开地图", "Proceed / Open Map"), DelayKind.Proceed);

        if (s.CurrentRoom is RestSiteRoom && NRestSiteRoom.Instance is { } restRoom &&
            GodotObject.IsInstanceValid(restRoom) && restRoom.IsVisibleInTree())
            return TryClickButton(restRoom.ProceedButton, E2Ev3Loc.T("离开篝火", "Leave Rest Site"), DelayKind.Proceed);

        if (s.CurrentRoom is MerchantRoom && NMerchantRoom.Instance is { } merchRoom &&
            GodotObject.IsInstanceValid(merchRoom) && merchRoom.IsVisibleInTree() &&
            merchRoom.Inventory?.IsOpen != true)
            return TryClickButton(merchRoom.ProceedButton, E2Ev3Loc.T("离开商店", "Leave Shop"), DelayKind.Proceed);

        if (s.CurrentRoom is TreasureRoom)
        {
            var trRoom = NRun.Instance?.TreasureRoom;
            if (trRoom == null || !GodotObject.IsInstanceValid(trRoom) || !trRoom.IsVisibleInTree())
                trRoom = NGame.Instance != null ? FindDescendant<NTreasureRoom>(NGame.Instance, t => t.IsVisibleInTree()) : null;
            if (trRoom != null)
                return TryClickButton(trRoom.ProceedButton, E2Ev3Loc.T("离开宝箱房", "Leave Treasure Room"), DelayKind.Proceed);
        }

        return false;
    }

    bool TryClickSingleEventProceed()
    {
        if (NEventRoom.Instance is not { } evRoom || !GodotObject.IsInstanceValid(evRoom) || !evRoom.IsVisibleInTree())
            return false;
        if (evRoom.Layout is NAncientEventLayout ancLayout &&
            FAncientDialogueHitbox?.GetValue(ancLayout) is NClickableControl dlgBox &&
            GodotObject.IsInstanceValid(dlgBox) && dlgBox.IsVisibleInTree() && dlgBox.IsEnabled)
            return TryClickButton(dlgBox, E2Ev3Loc.T("继续先古对话", "Advance Ancient Dialogue"), DelayKind.Proceed);
        var btns = GetVisibleEventButtons(evRoom);
        if (btns.Count == 1 && btns[0].Option?.IsProceed == true)
            return TryClickButton(btns[0], E2Ev3Loc.T("继续事件", "Proceed Event"), DelayKind.Proceed);
        return false;
    }

    bool TryClickButton(NClickableControl? btn, string label, DelayKind kind)
    {
        if (btn == null || !GodotObject.IsInstanceValid(btn) || !btn.IsVisibleInTree() || !btn.IsEnabled)
            return false;
        btn.ForceClick();
        FinishStep(label, kind);
        return true;
    }

    void FinishStep(string label, DelayKind kind)
    {
        _consecutiveFailures = 0;
        StatusText = E2Ev3Loc.T($"执行: {label}", $"Auto: {label}");
        GD.Print($"[Sts2CombatAI] AutoStep: {label}");
        if (Mode == AutoPlayMode.SingleStep)
            Mode = AutoPlayMode.Idle;
        _cooldown = KindSeconds(kind);
    }

    static bool IsChooseCardReady(NChooseACardSelectionScreen scr)
    {
        if (FChooseSelected?.GetValue(scr) is true) return false;
        if (FChooseOpenedTicks?.GetValue(scr) is ulong opened &&
            FChooseNoSelMs?.GetValue(scr) is ulong delay &&
            Time.GetTicksMsec() - opened < delay + 60)
            return false;
        return true;
    }

    static bool IsCardRewardReady(NCardRewardSelectionScreen scr)
    {
        if (FCardRewNoSelMs?.GetValue(scr) is ulong noSelTicks &&
            noSelTicks > 0 &&
            Time.GetTicksMsec() < noSelTicks + 60)
            return false;
        return true;
    }

    static int CountSelected(object? obj)
    {
        if (obj is ICollection col) return col.Count;
        if (obj is IEnumerable en)
        {
            int c = 0;
            foreach (var _ in en) c++;
            return c;
        }
        return 0;
    }

    static List<NEventOptionButton> GetVisibleEventButtons(NEventRoom evRoom)
    {
        var btns = new List<NEventOptionButton>();
        try
        {
            if (evRoom.Layout?.OptionButtons != null)
            {
                foreach (var b in evRoom.Layout.OptionButtons)
                    if (b != null && GodotObject.IsInstanceValid(b) && b.IsVisibleInTree() && b.IsEnabled)
                        btns.Add(b);
            }
        }
        catch { }
        if (btns.Count == 0)
        {
            CollectDescendants(evRoom, btns);
            btns = btns.Where(b => GodotObject.IsInstanceValid(b) && b.IsVisibleInTree() && b.IsEnabled).ToList();
        }
        return btns;
    }

    static NMapPoint? FindMapPointNode(NMapScreen mapScr, MapPoint target)
    {
        try
        {
            if (FMapStartNode?.GetValue(mapScr) is NMapPoint spNode && GodotObject.IsInstanceValid(spNode) &&
                (ReferenceEquals(spNode.Point, target) || (spNode.Point != null && spNode.Point.coord == target.coord)))
                return spNode;
            if (FMapPointsDict?.GetValue(mapScr) is IDictionary dict)
            {
                foreach (DictionaryEntry de in dict)
                {
                    if (de.Value is NMapPoint nmp && GodotObject.IsInstanceValid(nmp) &&
                        (ReferenceEquals(nmp.Point, target) || (nmp.Point != null && nmp.Point.coord == target.coord)))
                        return nmp;
                }
            }
        }
        catch { }
        return FindDescendant<NMapPoint>(mapScr, nmp =>
            nmp.IsVisibleInTree() && (ReferenceEquals(nmp.Point, target) || (nmp.Point != null && nmp.Point.coord == target.coord)));
    }

    static NCardHolder? FindCardHolderInTree(Node root, CardModel card)
    {
        return FindDescendant<NCardHolder>(root, h => h.IsVisibleInTree() && ReferenceEquals(h.CardModel, card))
            ?? FindDescendant<NCardHolder>(root, h => h.IsVisibleInTree() && h.CardModel?.Id.Entry == card.Id.Entry && h.CardModel?.IsUpgraded == card.IsUpgraded);
    }

    static T? FindDescendant<T>(Node root, Func<T, bool> pred) where T : Node
    {
        if (root is T matched && pred(matched)) return matched;
        foreach (Node child in root.GetChildren())
        {
            var found = FindDescendant(child, pred);
            if (found != null) return found;
        }
        return null;
    }

    static void CollectDescendants<T>(Node root, List<T> results) where T : Node
    {
        if (root is T matched) results.Add(matched);
        foreach (Node child in root.GetChildren())
            CollectDescendants(child, results);
    }
}
