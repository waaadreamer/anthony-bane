using System;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection;
using Godot;
using MegaCrit.Sts2.Core.Combat;
using MegaCrit.Sts2.Core.Entities.Players;
using MegaCrit.Sts2.Core.Nodes.Combat;
using MegaCrit.Sts2.Core.Nodes.Rooms;
using MegaCrit.Sts2.Core.Nodes.Screens.Map;
using MegaCrit.Sts2.Core.Nodes.Screens.Overlays;
using MegaCrit.Sts2.Core.Rooms;
using MegaCrit.Sts2.Core.Runs;

namespace Sts2CombatAI;

/// <summary>
/// Upgraded Godot HUD + in-scene visual highlighter controller (zero Godot.NET.Sdk source-generator dependency).
/// - Default concise Top-3 view filtering out <2% noise, with one-click expand to Top-6.
/// - Draggable header bar (position saved across sessions) + clickable Highlight / MCTS / Expand pills.
/// - Real-time 60 FPS in-scene highlighting of cards, enemy targets + arrow, map nodes, events, rest, shop.
/// - Hotkeys: F8 = toggle HUD, F7 = toggle scene highlights, F9 = toggle Think (MCTS On/Off), F10 = refresh.
/// </summary>
public sealed class AdvisorOverlay
{
    sealed class OptionRowUi
    {
        public PanelContainer Box = null!;
        public StyleBoxFlat Style = null!;
        public Label TextLbl = null!;
        public Label ProbLbl = null!;
        public ColorRect BarFill = null!;
    }

    const int MaxRows = 6;
    const int CompactMaxRows = 3;
    const float CompactMinProb = 0.02f;

    CanvasLayer? _layer;
    Control? _root;
    PanelContainer? _panel;
    PanelContainer? _headerBar;
    Label? _titleLbl;
    Button? _hlBtn;
    Button? _mctsBtn;
    Button? _coopRoleBtn;
    Button? _expandBtn;
    HBoxContainer? _autoBar;
    Button? _autoOffBtn;
    Button? _autoCombatBtn;
    Button? _autoGlobalBtn;
    Button? _autoLoopBtn;
    HBoxContainer? _aiMateBar;
    Button? _aiVoteBtn;
    Button? _aiPaceBtn;
    Button? _aiSwapBtn;
    int _lastSwapEpoch;
    Label? _autoStatusLbl;
    Label? _statusLbl;
    readonly OptionRowUi[] _rows = new OptionRowUi[MaxRows];

    readonly WinRateChart _winChart = new();
    readonly SceneHighlighter _highlighter = new();
    readonly CombatAutoPlayer _autoPlayer = new();
    SceneTree? _tree;
    bool _subscribed;

    ulong _lastFrameMs;
    ulong _lastPollMs;
    ulong _lastEvalMs;
    bool _visible = true;
    bool _expanded = false;
    int _mctsSims = 3; // 0=Off, 1=Low (P2), 2=Medium (P1), 3=High (P0 v12.2 SOTA 12w 16->24 / Boss 24->48)
    long _lastFingerprint = long.MinValue;
    long _last2pMacroFp = long.MinValue;
    long _last2pCombatHudFp = long.MinValue;
    AdviceResult? _cached2pMacroRes;
    float _last2pWinProb = -1f;
    ulong _last2pCombatNullMs;
    bool _wasActive2P;
    int _lastBtnStyleHash = int.MinValue;
    bool _forceRefresh = true;

    bool _dragging;
    Vector2 _dragOffset;
    Vector2 _savedPos = new(-1f, 92f);
    bool _hasCustomPos;
    bool _defaultRightPositioned;
    string _posFilePath = "";

    bool _prevF4;
    bool _prevF5;
    bool _prevF6;
    bool _prevEsc;
    bool _prevF7;
    bool _prevF8;
    bool _prevF9;
    bool _prevF10;

    static readonly FieldInfo? FHandSelected = typeof(NPlayerHand).GetField("_selectedCards", BindingFlags.Instance | BindingFlags.NonPublic | BindingFlags.Public);

    public bool IsAttached => _layer != null && GodotObject.IsInstanceValid(_layer);

    public void Attach(Node host)
    {
        if (IsAttached) return;

        try
        {
            string modDir = Path.GetDirectoryName(Assembly.GetExecutingAssembly().Location) ?? ".";
            _posFilePath = Path.Combine(modDir, "hud_pos.txt");
            LoadSavedPosition();
        }
        catch { }

        _highlighter.Attach(host);

        _layer = new CanvasLayer
        {
            Name = "Sts2AiCanvasLayer",
            Layer = 120,
        };

        _root = new Control
        {
            Name = "Sts2AiHudRoot",
            MouseFilter = Control.MouseFilterEnum.Ignore,
        };
        _root.SetAnchorsPreset(Control.LayoutPreset.FullRect);
        _layer.AddChild(_root);

        _panel = new PanelContainer
        {
            MouseFilter = Control.MouseFilterEnum.Ignore,
            Position = _hasCustomPos ? _savedPos : new Vector2(1500, 92),
            CustomMinimumSize = new Vector2(360, 0),
            Visible = false,
        };
        var panelStyle = new StyleBoxFlat
        {
            BgColor = new Color(0.055f, 0.070f, 0.110f, 0.88f),
            BorderColor = new Color(0.32f, 0.72f, 0.96f, 0.72f),
            BorderWidthLeft = 2,
            BorderWidthRight = 2,
            BorderWidthTop = 2,
            BorderWidthBottom = 2,
            CornerRadiusTopLeft = 10,
            CornerRadiusTopRight = 10,
            CornerRadiusBottomLeft = 10,
            CornerRadiusBottomRight = 10,
            ContentMarginLeft = 10,
            ContentMarginRight = 10,
            ContentMarginTop = 8,
            ContentMarginBottom = 8,
        };
        _panel.AddThemeStyleboxOverride("panel", panelStyle);
        _root.AddChild(_panel);

        var mainVbox = new VBoxContainer { MouseFilter = Control.MouseFilterEnum.Ignore };
        mainVbox.AddThemeConstantOverride("separation", 5);
        _panel.AddChild(mainVbox);

        // --- Header Bar (draggable) ---
        _headerBar = new PanelContainer
        {
            MouseFilter = Control.MouseFilterEnum.Stop,
            MouseDefaultCursorShape = Control.CursorShape.Move,
        };
        var headerStyle = new StyleBoxFlat
        {
            BgColor = new Color(0.10f, 0.14f, 0.22f, 0.80f),
            CornerRadiusTopLeft = 6,
            CornerRadiusTopRight = 6,
            CornerRadiusBottomLeft = 6,
            CornerRadiusBottomRight = 6,
            ContentMarginLeft = 8,
            ContentMarginRight = 6,
            ContentMarginTop = 4,
            ContentMarginBottom = 4,
        };
        _headerBar.AddThemeStyleboxOverride("panel", headerStyle);
        _headerBar.GuiInput += OnHeaderGuiInput;
        mainVbox.AddChild(_headerBar);

        var headerHbox = new HBoxContainer { MouseFilter = Control.MouseFilterEnum.Ignore };
        headerHbox.AddThemeConstantOverride("separation", 6);
        _headerBar.AddChild(headerHbox);

        _titleLbl = new Label
        {
            Text = "AI",
            MouseFilter = Control.MouseFilterEnum.Ignore,
            SizeFlagsHorizontal = Control.SizeFlags.ExpandFill,
            ClipText = true,
        };
        _titleLbl.AddThemeColorOverride("font_color", new Color(0.62f, 0.90f, 1.0f));
        _titleLbl.AddThemeFontSizeOverride("font_size", 14);
        headerHbox.AddChild(_titleLbl);

        _hlBtn = CreatePillButton("高亮", OnToggleHighlight);
        headerHbox.AddChild(_hlBtn);

        _mctsBtn = CreatePillButton(E2Ev3Loc.T("思考:High", "Think:High"), OnToggleMcts);
        headerHbox.AddChild(_mctsBtn);

        _coopRoleBtn = CreatePillButton(E2Ev3Loc.T("自动:房主", "Auto:Host"), OnCycleCoopRole);
        _coopRoleBtn.Visible = false;
        headerHbox.AddChild(_coopRoleBtn);

        _expandBtn = CreatePillButton("+全部", OnToggleExpand);
        headerHbox.AddChild(_expandBtn);

        // --- Auto-Play Mode Selector (Off / Combat Only / Global Auto / Continuous Loop) ---
        _autoBar = new HBoxContainer
        {
            MouseFilter = Control.MouseFilterEnum.Ignore,
            Visible = true,
        };
        _autoBar.AddThemeConstantOverride("separation", 5);
        _autoOffBtn = CreatePillButton("不接管", () => OnSelectAutoMode(AutoPlayMode.Idle));
        _autoCombatBtn = CreatePillButton("仅接管战斗", () => OnSelectAutoMode(AutoPlayMode.CombatAuto));
        _autoGlobalBtn = CreatePillButton("全局接管", () => OnSelectAutoMode(AutoPlayMode.GlobalAuto));
        _autoLoopBtn = CreatePillButton("连打:关", OnToggleContinuousLoop);
        _autoOffBtn.SizeFlagsHorizontal = Control.SizeFlags.ExpandFill;
        _autoCombatBtn.SizeFlagsHorizontal = Control.SizeFlags.ExpandFill;
        _autoGlobalBtn.SizeFlagsHorizontal = Control.SizeFlags.ExpandFill;
        _autoLoopBtn.SizeFlagsHorizontal = Control.SizeFlags.ExpandFill;
        _autoBar.AddChild(_autoOffBtn);
        _autoBar.AddChild(_autoCombatBtn);
        _autoBar.AddChild(_autoGlobalBtn);
        _autoBar.AddChild(_autoLoopBtn);
        mainVbox.AddChild(_autoBar);

        // --- Solo + AI Teammate Control Bar (Vote Mode: Follow Host / AI Auto + Play Pacing + Role Swap) ---
        _aiMateBar = new HBoxContainer
        {
            MouseFilter = Control.MouseFilterEnum.Ignore,
            Visible = false,
        };
        _aiMateBar.AddThemeConstantOverride("separation", 5);
        _aiVoteBtn = CreatePillButton(E2Ev3Loc.T("投票:跟随房主", "Vote:Follow"), OnToggleAiFollowHost);
        _aiPaceBtn = CreatePillButton(E2Ev3Loc.T("节奏:正常", "Pace:Norm"), OnCycleAiPace);
        _aiSwapBtn = CreatePillButton(E2Ev3Loc.T("⇄ 换角色", "⇄ Swap"), OnSwapAiRole);
        _aiVoteBtn.SizeFlagsHorizontal = Control.SizeFlags.ExpandFill;
        _aiPaceBtn.SizeFlagsHorizontal = Control.SizeFlags.ExpandFill;
        _aiSwapBtn.SizeFlagsHorizontal = Control.SizeFlags.ExpandFill;
        _aiMateBar.AddChild(_aiVoteBtn);
        _aiMateBar.AddChild(_aiPaceBtn);
        _aiMateBar.AddChild(_aiSwapBtn);
        mainVbox.AddChild(_aiMateBar);

        // Fixed-position win-rate curve directly under the static header + mode bar (never shifts!)
        _winChart.Attach(mainVbox, _root);

        _autoStatusLbl = new Label
        {
            Text = "",
            MouseFilter = Control.MouseFilterEnum.Ignore,
            ClipText = true,
            Visible = false,
        };
        _autoStatusLbl.AddThemeColorOverride("font_color", new Color(0.98f, 0.85f, 0.42f));
        _autoStatusLbl.AddThemeFontSizeOverride("font_size", 12);
        mainVbox.AddChild(_autoStatusLbl);

        // --- Status / Message Label (used for enemy turn / waiting / errors) ---
        _statusLbl = new Label
        {
            Text = E2Ev3Loc.T("等待进入对局...", "Waiting for run..."),
            MouseFilter = Control.MouseFilterEnum.Ignore,
            AutowrapMode = TextServer.AutowrapMode.WordSmart,
            Visible = false,
        };
        _statusLbl.AddThemeColorOverride("font_color", new Color(0.84f, 0.88f, 0.94f));
        _statusLbl.AddThemeFontSizeOverride("font_size", 14);
        mainVbox.AddChild(_statusLbl);

        // --- Option Rows (Top-6 reusable pool) ---
        for (int i = 0; i < MaxRows; i++)
        {
            bool isTop = i == 0;
            var style = new StyleBoxFlat
            {
                BgColor = isTop ? new Color(0.24f, 0.19f, 0.06f, 0.65f) : new Color(0.10f, 0.13f, 0.19f, 0.42f),
                BorderColor = isTop ? new Color(1.0f, 0.84f, 0.30f, 0.85f) : new Color(0.25f, 0.32f, 0.44f, 0.35f),
                BorderWidthLeft = isTop ? 3 : 1,
                BorderWidthRight = isTop ? 1 : 0,
                BorderWidthTop = isTop ? 1 : 0,
                BorderWidthBottom = isTop ? 1 : 0,
                CornerRadiusTopLeft = 5,
                CornerRadiusTopRight = 5,
                CornerRadiusBottomLeft = 5,
                CornerRadiusBottomRight = 5,
                ContentMarginLeft = 8,
                ContentMarginRight = 8,
                ContentMarginTop = isTop ? 5 : 3,
                ContentMarginBottom = isTop ? 5 : 3,
            };
            var box = new PanelContainer
            {
                MouseFilter = Control.MouseFilterEnum.Ignore,
                Visible = false,
            };
            box.AddThemeStyleboxOverride("panel", style);
            mainVbox.AddChild(box);

            var rVbox = new VBoxContainer { MouseFilter = Control.MouseFilterEnum.Ignore };
            rVbox.AddThemeConstantOverride("separation", 2);
            box.AddChild(rVbox);

            var rHbox = new HBoxContainer { MouseFilter = Control.MouseFilterEnum.Ignore };
            rHbox.AddThemeConstantOverride("separation", 6);
            rVbox.AddChild(rHbox);

            var txt = new Label
            {
                MouseFilter = Control.MouseFilterEnum.Ignore,
                SizeFlagsHorizontal = Control.SizeFlags.ExpandFill,
                AutowrapMode = TextServer.AutowrapMode.WordSmart,
            };
            txt.AddThemeColorOverride("font_color", isTop ? new Color(1.0f, 0.94f, 0.62f) : new Color(0.88f, 0.92f, 0.97f));
            txt.AddThemeFontSizeOverride("font_size", isTop ? 15 : 13);
            rHbox.AddChild(txt);

            var prob = new Label
            {
                MouseFilter = Control.MouseFilterEnum.Ignore,
                HorizontalAlignment = HorizontalAlignment.Right,
            };
            prob.AddThemeColorOverride("font_color", isTop ? new Color(1.0f, 0.86f, 0.35f) : new Color(0.60f, 0.82f, 0.95f));
            prob.AddThemeFontSizeOverride("font_size", isTop ? 14 : 12);
            rHbox.AddChild(prob);

            var barTrack = new ColorRect
            {
                Color = new Color(0.14f, 0.17f, 0.24f, 0.70f),
                CustomMinimumSize = new Vector2(0, isTop ? 3 : 2),
                MouseFilter = Control.MouseFilterEnum.Ignore,
            };
            rVbox.AddChild(barTrack);

            var barFill = new ColorRect
            {
                Color = isTop ? new Color(1.0f, 0.82f, 0.28f, 0.92f) : new Color(0.38f, 0.74f, 0.96f, 0.75f),
                AnchorLeft = 0f,
                AnchorTop = 0f,
                AnchorBottom = 1f,
                AnchorRight = 0f,
                MouseFilter = Control.MouseFilterEnum.Ignore,
            };
            barTrack.AddChild(barFill);

            _rows[i] = new OptionRowUi
            {
                Box = box,
                Style = style,
                TextLbl = txt,
                ProbLbl = prob,
                BarFill = barFill,
            };
        }

        host.CallDeferred(Node.MethodName.AddChild, _layer);

        var tree = host.GetTree();
        if (tree != null && !_subscribed)
        {
            _tree = tree;
            _tree.ProcessFrame += OnProcessFrame;
            _subscribed = true;
        }

        _forceRefresh = true;
        _lastPollMs = 0;
        RefreshButtonLabels();
        GD.Print($"[Sts2CombatAI] AdvisorOverlay attached to {host.Name} (treeSubscribed={_subscribed})");
    }

    static Button CreatePillButton(string text, Action onPressed)
    {
        var btn = new Button
        {
            Text = text,
            FocusMode = Control.FocusModeEnum.None,
            MouseFilter = Control.MouseFilterEnum.Stop,
            MouseDefaultCursorShape = Control.CursorShape.PointingHand,
        };
        var normal = new StyleBoxFlat
        {
            BgColor = new Color(0.16f, 0.22f, 0.34f, 0.90f),
            BorderColor = new Color(0.35f, 0.62f, 0.88f, 0.55f),
            BorderWidthLeft = 1,
            BorderWidthRight = 1,
            BorderWidthTop = 1,
            BorderWidthBottom = 1,
            CornerRadiusTopLeft = 4,
            CornerRadiusTopRight = 4,
            CornerRadiusBottomLeft = 4,
            CornerRadiusBottomRight = 4,
            ContentMarginLeft = 6,
            ContentMarginRight = 6,
            ContentMarginTop = 2,
            ContentMarginBottom = 2,
        };
        var hover = (StyleBoxFlat)normal.Duplicate();
        hover.BgColor = new Color(0.24f, 0.34f, 0.50f, 0.95f);
        btn.AddThemeStyleboxOverride("normal", normal);
        btn.AddThemeStyleboxOverride("hover", hover);
        btn.AddThemeStyleboxOverride("pressed", hover);
        btn.AddThemeColorOverride("font_color", new Color(0.88f, 0.94f, 1.0f));
        btn.AddThemeFontSizeOverride("font_size", 11);
        btn.Pressed += onPressed;
        return btn;
    }

    void OnToggleHighlight()
    {
        _highlighter.Enabled = !_highlighter.Enabled;
        if (!_highlighter.Enabled) _highlighter.Clear();
        _forceRefresh = true;
        _lastPollMs = 0;
        RefreshButtonLabels();
    }

    void OnToggleMcts()
    {
        _mctsSims = _mctsSims switch
        {
            0 => 1,
            1 => 2,
            2 => 3,
            _ => 0,
        };
        _forceRefresh = true;
        _lastPollMs = 0;
        RefreshButtonLabels();
    }

    void OnCycleCoopRole()
    {
        Coop.CoopCoordinator.CycleRole();
        _forceRefresh = true;
        _lastPollMs = 0;
        RefreshButtonLabels();
    }

    void OnToggleAiFollowHost()
    {
        Coop.CoopCoordinator.ToggleAiFollowHost();
        _forceRefresh = true;
        _lastPollMs = 0;
        RefreshButtonLabels();
    }

    void OnCycleAiPace()
    {
        Coop.CoopCoordinator.CycleAiPace();
        _forceRefresh = true;
        _lastPollMs = 0;
        RefreshButtonLabels();
    }

    void OnSwapAiRole()
    {
        Coop.AiRoleSwapper.OnSwapButtonPressed();
        _forceRefresh = true;
        _lastPollMs = 0;
        RefreshButtonLabels();
    }

    void OnToggleExpand()
    {
        _expanded = !_expanded;
        _forceRefresh = true;
        _lastPollMs = 0;
        RefreshButtonLabels();
    }

    void OnSelectAutoMode(AutoPlayMode mode)
    {
        _autoPlayer.SetMode(mode);
        RefreshButtonLabels();
    }

    void OnToggleContinuousLoop()
    {
        _autoPlayer.ToggleContinuousLoop();
        RefreshButtonLabels();
    }

    void OnAutoSingleStep()
    {
        _autoPlayer.RequestSingleStep();
        RefreshButtonLabels();
    }

    void OnCycleAutoMode()
    {
        _autoPlayer.CycleMode();
        RefreshButtonLabels();
    }

    static void ApplyModePillStyle(Button btn, bool active, Color activeBg, Color activeBorder, Color activeText)
    {
        var sb = new StyleBoxFlat
        {
            BgColor = active ? activeBg : new Color(0.14f, 0.18f, 0.27f, 0.85f),
            BorderColor = active ? activeBorder : new Color(0.30f, 0.42f, 0.58f, 0.45f),
            BorderWidthLeft = active ? 2 : 1,
            BorderWidthRight = active ? 2 : 1,
            BorderWidthTop = active ? 2 : 1,
            BorderWidthBottom = active ? 2 : 1,
            CornerRadiusTopLeft = 4,
            CornerRadiusTopRight = 4,
            CornerRadiusBottomLeft = 4,
            CornerRadiusBottomRight = 4,
            ContentMarginLeft = 6,
            ContentMarginRight = 6,
            ContentMarginTop = 3,
            ContentMarginBottom = 3,
        };
        var hover = (StyleBoxFlat)sb.Duplicate();
        hover.BgColor = active ? activeBg.Lightened(0.08f) : new Color(0.22f, 0.30f, 0.44f, 0.92f);
        btn.AddThemeStyleboxOverride("normal", sb);
        btn.AddThemeStyleboxOverride("hover", hover);
        btn.AddThemeStyleboxOverride("pressed", hover);
        btn.AddThemeColorOverride("font_color", active ? activeText : new Color(0.72f, 0.78f, 0.86f));
    }

    void RefreshButtonLabels()
    {
        var swapUiState = Coop.AiRoleSwapper.GetUiState();
        bool canSwapNow = Coop.AiRoleSwapper.CanSwapNow;
        int styleHash = HashCode.Combine(
            E2Ev3Loc.CurrentLanguage,
            _highlighter.Enabled,
            _mctsSims,
            _expanded,
            Coop.CoopCoordinator.ConfiguredRole,
            Coop.CoopCoordinator.IsHostRole,
            Coop.CoopCoordinator.Config.AiFollowHost,
            HashCode.Combine(Coop.CoopCoordinator.Config.AiPaceMs, _autoPlayer.Mode, _autoPlayer.ContinuousLoop, swapUiState, canSwapNow));

        if (_autoStatusLbl != null && GodotObject.IsInstanceValid(_autoStatusLbl))
        {
            string stTxt = Coop.VirtualAiPeer.IsBotInActiveRun
                ? Coop.AiRoleSwapper.ActiveNoticeText
                : (_autoPlayer.ContinuousLoop ? _autoPlayer.FormatLoopSummary() : "");
            bool showSt = !string.IsNullOrEmpty(stTxt);
            _autoStatusLbl.Visible = showSt;
            if (showSt) _autoStatusLbl.Text = stTxt;
        }

        if (styleHash == _lastBtnStyleHash) return;
        _lastBtnStyleHash = styleHash;

        if (_hlBtn != null)
        {
            _hlBtn.Text = _highlighter.Enabled ? E2Ev3Loc.T("高亮:开", "HL:On") : E2Ev3Loc.T("高亮:关", "HL:Off");
            ApplyModePillStyle(_hlBtn, _highlighter.Enabled,
                new Color(0.14f, 0.28f, 0.40f, 0.95f),
                new Color(0.42f, 0.84f, 1.0f, 0.92f),
                new Color(0.82f, 0.96f, 1.0f));
        }
        if (_aiVoteBtn != null && GodotObject.IsInstanceValid(_aiVoteBtn))
        {
            bool follow = Coop.CoopCoordinator.Config.AiFollowHost;
            _aiVoteBtn.Text = Coop.CoopCoordinator.GetAiVoteBadgeText();
            ApplyModePillStyle(_aiVoteBtn, true,
                follow ? new Color(0.12f, 0.30f, 0.44f, 0.95f) : new Color(0.36f, 0.25f, 0.08f, 0.95f),
                follow ? new Color(0.38f, 0.82f, 1.0f, 0.95f) : new Color(1.0f, 0.78f, 0.28f, 0.95f),
                follow ? new Color(0.75f, 0.96f, 1.0f) : new Color(1.0f, 0.92f, 0.56f));
        }
        if (_aiPaceBtn != null && GodotObject.IsInstanceValid(_aiPaceBtn))
        {
            _aiPaceBtn.Text = Coop.CoopCoordinator.GetAiPaceBadgeText();
            ApplyModePillStyle(_aiPaceBtn, false,
                new Color(0.16f, 0.22f, 0.34f, 0.90f),
                new Color(0.35f, 0.62f, 0.88f, 0.55f),
                new Color(0.88f, 0.94f, 1.0f));
        }
        if (_aiSwapBtn != null && GodotObject.IsInstanceValid(_aiSwapBtn))
        {
            _aiSwapBtn.Disabled = !canSwapNow && swapUiState != Coop.AiRoleSwapper.SwapUiState.QueuedNextRoom;
            switch (swapUiState)
            {
                case Coop.AiRoleSwapper.SwapUiState.Swapping:
                    _aiSwapBtn.Text = E2Ev3Loc.T("切换中...", "Swapping...");
                    ApplyModePillStyle(_aiSwapBtn, true,
                        new Color(0.24f, 0.22f, 0.36f, 0.92f),
                        new Color(0.65f, 0.60f, 0.95f, 0.85f),
                        new Color(0.88f, 0.86f, 1.0f));
                    break;
                case Coop.AiRoleSwapper.SwapUiState.ConfirmCombatRestart:
                    _aiSwapBtn.Text = E2Ev3Loc.T("确认?(重开本战)", "Confirm?(Restart)");
                    ApplyModePillStyle(_aiSwapBtn, true,
                        new Color(0.45f, 0.20f, 0.10f, 0.96f),
                        new Color(1.0f, 0.56f, 0.24f, 0.98f),
                        new Color(1.0f, 0.92f, 0.72f));
                    break;
                case Coop.AiRoleSwapper.SwapUiState.QueuedNextRoom:
                    _aiSwapBtn.Text = E2Ev3Loc.T("下房换角 ✓", "Next Room ✓");
                    ApplyModePillStyle(_aiSwapBtn, true,
                        new Color(0.12f, 0.34f, 0.26f, 0.96f),
                        new Color(0.40f, 0.95f, 0.68f, 0.95f),
                        new Color(0.82f, 1.0f, 0.90f));
                    break;
                default:
                    _aiSwapBtn.Text = E2Ev3Loc.T("⇄ 换角色", "⇄ Swap");
                    ApplyModePillStyle(_aiSwapBtn, false,
                        new Color(0.22f, 0.18f, 0.36f, 0.92f),
                        new Color(0.68f, 0.54f, 0.98f, 0.72f),
                        new Color(0.92f, 0.88f, 1.0f));
                    break;
            }
        }
        if (_mctsBtn != null)
            _mctsBtn.Text = _mctsSims switch
            {
                1 => E2Ev3Loc.T("思考:Low", "Think:Low"),
                2 => E2Ev3Loc.T("思考:Medium", "Think:Med"),
                >= 3 => E2Ev3Loc.T("思考:High", "Think:High"),
                _ => E2Ev3Loc.T("思考:关", "Think:Off"),
            };
        if (_coopRoleBtn != null && GodotObject.IsInstanceValid(_coopRoleBtn))
            _coopRoleBtn.Text = Coop.CoopCoordinator.GetRoleBadgeText();
        if (_expandBtn != null)
            _expandBtn.Text = _expanded ? E2Ev3Loc.T("-精简", "-Top3") : E2Ev3Loc.T("+全部", "+All");

        var mode = _autoPlayer.Mode;
        if (_autoOffBtn != null)
        {
            _autoOffBtn.Text = E2Ev3Loc.T("不接管", "Off");
            ApplyModePillStyle(_autoOffBtn, mode == AutoPlayMode.Idle,
                new Color(0.24f, 0.28f, 0.36f, 0.95f),
                new Color(0.62f, 0.72f, 0.86f, 0.90f),
                new Color(0.95f, 0.97f, 1.0f));
        }
        if (_autoCombatBtn != null)
        {
            _autoCombatBtn.Text = E2Ev3Loc.T("仅接管战斗", "Combat");
            ApplyModePillStyle(_autoCombatBtn, mode == AutoPlayMode.CombatAuto,
                new Color(0.12f, 0.30f, 0.44f, 0.95f),
                new Color(0.38f, 0.82f, 1.0f, 0.95f),
                new Color(0.65f, 0.95f, 1.0f));
        }
        if (_autoGlobalBtn != null)
        {
            _autoGlobalBtn.Text = E2Ev3Loc.T("全局接管", "Global");
            ApplyModePillStyle(_autoGlobalBtn, mode == AutoPlayMode.GlobalAuto,
                new Color(0.12f, 0.34f, 0.22f, 0.95f),
                new Color(0.42f, 0.95f, 0.58f, 0.95f),
                new Color(0.55f, 1.0f, 0.70f));
        }
        if (_autoLoopBtn != null)
        {
            bool loopOn = _autoPlayer.ContinuousLoop;
            _autoLoopBtn.Text = loopOn ? E2Ev3Loc.T("连打:开", "Loop:ON") : E2Ev3Loc.T("连打:关", "Loop:OFF");
            ApplyModePillStyle(_autoLoopBtn, loopOn,
                new Color(0.38f, 0.26f, 0.08f, 0.95f),
                new Color(1.0f, 0.78f, 0.26f, 0.95f),
                new Color(1.0f, 0.90f, 0.45f));
        }
        if (_autoStatusLbl != null && GodotObject.IsInstanceValid(_autoStatusLbl))
        {
            string stTxt = Coop.VirtualAiPeer.IsBotInActiveRun
                ? Coop.AiRoleSwapper.ActiveNoticeText
                : (_autoPlayer.ContinuousLoop ? _autoPlayer.FormatLoopSummary() : "");
            bool showSt = !string.IsNullOrEmpty(stTxt);
            _autoStatusLbl.Visible = showSt;
            if (showSt) _autoStatusLbl.Text = stTxt;
        }
    }

    void OnHeaderGuiInput(InputEvent @event)
    {
        if (_panel == null || _root == null) return;
        if (@event is InputEventMouseButton mb && mb.ButtonIndex == MouseButton.Left)
        {
            if (mb.Pressed)
            {
                _dragging = true;
                _dragOffset = _root.GetViewport().GetMousePosition() - _panel.Position;
            }
            else if (_dragging)
            {
                _dragging = false;
                _hasCustomPos = true;
                SaveCurrentPosition();
            }
        }
        else if (@event is InputEventMouseMotion && _dragging)
        {
            Vector2 vp = _root.GetViewportRect().Size;
            Vector2 pSize = _panel.Size;
            Vector2 next = _root.GetViewport().GetMousePosition() - _dragOffset;
            next.X = Math.Clamp(next.X, 4f, Math.Max(4f, vp.X - Math.Max(180f, pSize.X) - 4f));
            next.Y = Math.Clamp(next.Y, 4f, Math.Max(4f, vp.Y - 60f));
            _panel.Position = next;
            _savedPos = next;
            _hasCustomPos = true;
        }
    }

    void EnsureDefaultRightPosition()
    {
        if (_hasCustomPos || _defaultRightPositioned || _panel == null || _root == null) return;
        Vector2 vp = _root.GetViewportRect().Size;
        if (vp.X < 400f) return;
        float w = Math.Max(360f, _panel.Size.X);
        _savedPos = new Vector2(Math.Max(18f, vp.X - w - 18f), 92f);
        _panel.Position = _savedPos;
        _defaultRightPositioned = true;
    }

    void LoadSavedPosition()
    {
        if (string.IsNullOrEmpty(_posFilePath) || !File.Exists(_posFilePath)) return;
        string[] parts = File.ReadAllText(_posFilePath).Trim().Split(',');
        if (parts.Length == 2 &&
            float.TryParse(parts[0], NumberStyles.Float, CultureInfo.InvariantCulture, out float x) &&
            float.TryParse(parts[1], NumberStyles.Float, CultureInfo.InvariantCulture, out float y))
        {
            _savedPos = new Vector2(Math.Max(4f, x), Math.Max(4f, y));
            _hasCustomPos = true;
        }
    }

    void SaveCurrentPosition()
    {
        try
        {
            if (string.IsNullOrEmpty(_posFilePath)) return;
            File.WriteAllText(_posFilePath,
                $"{_savedPos.X.ToString("F0", CultureInfo.InvariantCulture)},{_savedPos.Y.ToString("F0", CultureInfo.InvariantCulture)}");
        }
        catch { }
    }

    void PollHotkeys()
    {
        bool f4 = Input.IsKeyPressed(Key.F4);
        bool f5 = Input.IsKeyPressed(Key.F5);
        bool f6 = Input.IsKeyPressed(Key.F6);
        bool esc = Input.IsKeyPressed(Key.Escape);
        bool f7 = Input.IsKeyPressed(Key.F7);
        bool f8 = Input.IsKeyPressed(Key.F8);
        bool f9 = Input.IsKeyPressed(Key.F9);
        bool f10 = Input.IsKeyPressed(Key.F10);

        bool is2P = Coop.CoopCoordinator.IsActive2P;
        if (!is2P)
        {
            if (f4 && !_prevF4)
                OnCycleAutoMode();
            if (f5 && !_prevF5)
                OnAutoSingleStep();
            if (f6 && !_prevF6)
                OnSelectAutoMode(_autoPlayer.Mode == AutoPlayMode.CombatAuto ? AutoPlayMode.Idle : AutoPlayMode.CombatAuto);
            if (esc && !_prevEsc && _autoPlayer.Mode != AutoPlayMode.Idle)
            {
                _autoPlayer.Stop(E2Ev3Loc.T("已按 Esc 切回不接管", "Auto-play OFF (Esc)"));
                RefreshButtonLabels();
            }
        }

        if (f7 && !_prevF7)
            OnToggleHighlight();

        if (f8 && !_prevF8)
        {
            _visible = !_visible;
            if (!_visible)
            {
                if (_panel != null && GodotObject.IsInstanceValid(_panel)) _panel.Visible = false;
                _winChart.HideTooltip();
                _highlighter.Clear();
            }
            else
            {
                _forceRefresh = true;
                _lastPollMs = 0;
            }
        }
        if (!is2P && f9 && !_prevF9)
            OnToggleMcts();

        if (f10 && !_prevF10)
        {
            _forceRefresh = true;
            _lastPollMs = 0;
        }

        _prevF4 = f4;
        _prevF5 = f5;
        _prevF6 = f6;
        _prevEsc = esc;
        _prevF7 = f7;
        _prevF8 = f8;
        _prevF9 = f9;
        _prevF10 = f10;
    }

    static bool IsCombatPlayPhase(RunState s, Player me)
    {
        if (!CombatManager.Instance.IsInProgress) return true;
        try
        {
            if (me.Creature.IsDead) return false;
            if (CombatManager.Instance.IsEnemyTurnStarted || CombatManager.Instance.IsPlayerReadyToEndTurn(me)) return false;
            var cs = (s.CurrentRoom as CombatRoom)?.CombatState ?? CombatManager.Instance.DebugOnlyGetState();
            if (cs != null && cs.CurrentSide != CombatSide.Player) return false;
            return true;
        }
        catch { return true; }
    }

    static long ComputeStateFingerprint(RunState s, Player me, Control? topOverlay, NPlayerHand? hand, int mctsSims, bool expanded, bool isPlayPhase)
    {
        var hc = new HashCode();
        hc.Add(E2Ev3Loc.CurrentLanguage);
        hc.Add(mctsSims);
        hc.Add(expanded);
        hc.Add(isPlayPhase);
        hc.Add(me.Character?.Id.Entry ?? "");
        hc.Add(s.CurrentActIndex);
        hc.Add(s.TotalFloor);
        hc.Add(s.CurrentRoom?.GetType().Name ?? "");
        hc.Add(topOverlay?.GetType().Name ?? "");
        hc.Add(topOverlay != null ? topOverlay.GetInstanceId() : 0UL);
        hc.Add(E2Ev3ModAdvisor.GetOverlaySelectionFingerprint(topOverlay));
        hc.Add(NMapScreen.Instance is { IsOpen: true, IsTravelEnabled: true });
        if (s.Players.Count > 1)
        {
            try
            {
                var mv = RunManager.Instance?.MapSelectionSynchronizer?.GetVote(me);
                hc.Add(mv.HasValue);
                if (mv.HasValue) { hc.Add(mv.Value.coord.row); hc.Add(mv.Value.coord.col); }
            }
            catch { }
        }
        hc.Add(me.Creature.CurrentHp);
        hc.Add(me.Creature.MaxHp);
        hc.Add(me.Creature.Block);
        hc.Add(me.Gold);
        hc.Add(me.Deck.Cards.Count);
        hc.Add(me.Relics.Count);
        for (int i = 0; i < me.PotionSlots.Count; i++)
            hc.Add(me.PotionSlots[i]?.Id.Entry ?? "");
        if (CombatManager.Instance.IsInProgress)
        {
            var cs = (s.CurrentRoom as CombatRoom)?.CombatState ?? CombatManager.Instance.DebugOnlyGetState();
            if (cs != null)
            {
                hc.Add(cs.RoundNumber);
                hc.Add(me.PlayerCombatState?.TurnNumber ?? cs.RoundNumber);
                hc.Add(me.PlayerCombatState?.Energy ?? -1);
                hc.Add(me.PlayerCombatState?.Stars ?? 0);
                try
                {
                    if (me.Osty is { } osty)
                    {
                        hc.Add(osty.IsAlive);
                        hc.Add(osty.CurrentHp);
                        hc.Add(osty.MaxHp);
                    }
                }
                catch { }
                hc.Add(CombatManager.Instance.History.Entries.Count());
                foreach (var pw in me.Creature.Powers)
                {
                    hc.Add(pw.Id.Entry);
                    hc.Add(pw.Amount);
                }
                if (me.PlayerCombatState != null)
                {
                    var hCards = me.PlayerCombatState.Hand.Cards;
                    hc.Add(hCards.Count);
                    for (int i = 0; i < hCards.Count; i++)
                    {
                        hc.Add(hCards[i].Id.Entry);
                        hc.Add(hCards[i].IsUpgraded);
                        hc.Add(hCards[i].EnergyCost.GetWithModifiers(MegaCrit.Sts2.Core.Entities.Cards.CostModifiers.All));
                        hc.Add(hCards[i].GetStarCostWithModifiers());
                        if (hCards[i].Id.Entry == "SOVEREIGN_BLADE" && hCards[i].DynamicVars.TryGetValue("Damage", out var sbDmg))
                            hc.Add((int)Math.Round(sbDmg.BaseValue));
                        if (hCards[i].Id.Entry == "CLAW" && hCards[i].DynamicVars.TryGetValue("Damage", out var clDmg))
                            hc.Add((int)Math.Round(clDmg.BaseValue));
                        if (hCards[i].Id.Entry == "GENETIC_ALGORITHM" && hCards[i].DynamicVars.TryGetValue("Block", out var gaBlk))
                            hc.Add((int)Math.Round(gaBlk.BaseValue));
                    }
                    hc.Add(me.PlayerCombatState.DrawPile.Cards.Count);
                    hc.Add(me.PlayerCombatState.DiscardPile.Cards.Count);
                    hc.Add(me.PlayerCombatState.Arrows.Count);
                    hc.Add(me.PlayerCombatState.AvailableArrowCount);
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
                    hc.Add(en.Monster?.NextMove?.StateId ?? "");
                    foreach (var pw in en.Powers)
                    {
                        hc.Add(pw.Id.Entry);
                        hc.Add(pw.Amount);
                        if (pw is MegaCrit.Sts2.Core.Models.Powers.ImpaledPower ip)
                        {
                            hc.Add(ip.Arrows.Count);
                            hc.Add(ip.HitCounter);
                        }
                    }
                }
            }
            if (hand != null)
            {
                hc.Add(hand.IsInCardSelection);
                hc.Add((int)hand.CurrentMode);
                if (hand.IsInCardSelection && FHandSelected?.GetValue(hand) is System.Collections.ICollection selCol)
                    hc.Add(selCol.Count);
            }
        }
        else if (s.CurrentRoom is RestSiteRoom rsr)
        {
            var rOpts = rsr.Options ?? NRestSiteRoom.Instance?.Options;
            hc.Add(rOpts?.Count ?? -1);
            if (rOpts != null)
            {
                foreach (var o in rOpts)
                {
                    hc.Add(o.GetType().Name);
                    hc.Add(o.IsEnabled);
                }
            }
            hc.Add(NRestSiteRoom.Instance != null);
            hc.Add(NRestSiteRoom.Instance?.ProceedButton?.IsEnabled == true);
        }
        else if (s.CurrentRoom is EventRoom evRoom)
        {
            var evSync = RunManager.Instance?.EventSynchronizer;
            MegaCrit.Sts2.Core.Models.EventModel? localEv = null;
            try { localEv = evSync?.GetLocalEvent(); } catch { }
            localEv ??= evRoom.LocalMutableEvent;
            hc.Add(localEv?.GetType().Name ?? "");
            hc.Add(localEv?.IsFinished == true);
            if (s.Players.Count > 1 && evSync != null)
            {
                try
                {
                    if (evSync.IsShared)
                        hc.Add(evSync.GetPlayerVote(me));
                }
                catch { }
            }
            if (localEv?.CurrentOptions != null)
            {
                hc.Add(localEv.CurrentOptions.Count);
                foreach (var o in localEv.CurrentOptions) { hc.Add(o.TextKey); hc.Add(o.IsLocked); }
            }
            if (localEv is MegaCrit.Sts2.Core.Models.Events.FakeMerchant fmEv)
            {
                hc.Add(fmEv.StartedFight);
                var finv = fmEv.Inventory ?? RunManager.Instance?.MerchantSynchronizer?.GetLocalInventory();
                hc.Add(finv != null);
                if (finv != null)
                {
                    hc.Add(finv.AllEntries.Count);
                    foreach (var e in finv.AllEntries) hc.Add(e.IsStocked);
                }
            }
            try
            {
                var evNode = NEventRoom.Instance;
                int visBtns = 0;
                if (evNode?.Layout?.OptionButtons != null)
                    foreach (var b in evNode.Layout.OptionButtons)
                        if (b != null && GodotObject.IsInstanceValid(b) && b.IsVisibleInTree()) visBtns++;
                hc.Add(visBtns);
                if (evNode?.CustomEventNode is MegaCrit.Sts2.Core.Nodes.Events.Custom.NFakeMerchant fm)
                    hc.Add(fm.Inventory?.IsOpen == true);
            }
            catch { }
        }
        else if (s.CurrentRoom is MerchantRoom)
        {
            hc.Add(NMerchantRoom.Instance?.Inventory?.IsOpen == true);
            var inv = RunManager.Instance?.MerchantSynchronizer?.GetLocalInventory();
            hc.Add(inv != null);
            if (inv != null)
            {
                hc.Add(inv.AllEntries.Count);
                foreach (var e in inv.AllEntries) hc.Add(e.IsStocked);
            }
        }
        else if (s.CurrentRoom is TreasureRoom)
        {
            var trSync = RunManager.Instance?.TreasureRoomRelicSynchronizer;
            hc.Add(trSync?.CurrentRelics?.Count ?? 0);
            if (s.Players.Count > 1 && trSync?.CurrentRelics is { Count: > 0 })
            {
                try
                {
                    var tv = trSync.GetPlayerVote(me);
                    hc.Add(tv?.voteReceived == true);
                    hc.Add(tv?.index);
                }
                catch { }
            }
            var trNode = MegaCrit.Sts2.Core.Nodes.NRun.Instance?.TreasureRoom;
            hc.Add(trNode != null);
            hc.Add(E2Ev3ModAdvisor.IsTreasureChestUnopened(trNode));
            hc.Add(trNode?.ProceedButton?.IsEnabled == true);
        }
        return hc.ToHashCode();
    }

    void HideAllRows()
    {
        for (int i = 0; i < MaxRows; i++) _rows[i].Box.Visible = false;
    }

    static Control? GetVisibleTopOverlay() => E2Ev3ModAdvisor.GetVisibleTopOverlay();

    void OnProcessFrame()
    {
        if (!IsAttached || _panel == null || _titleLbl == null || _statusLbl == null)
        {
            if (_tree != null && _subscribed && GodotObject.IsInstanceValid(_tree))
                _tree.ProcessFrame -= OnProcessFrame;
            _subscribed = false;
            return;
        }

        PollHotkeys();
        if (Coop.AiRoleSwapper.IsSwapping)
        {
            _highlighter.Clear();
            RefreshButtonLabels();
            return;
        }
        if (Coop.AiRoleSwapper.SwapEpoch != _lastSwapEpoch)
        {
            _lastSwapEpoch = Coop.AiRoleSwapper.SwapEpoch;
            _cached2pMacroRes = null;
            _last2pMacroFp = long.MinValue;
            _last2pCombatHudFp = long.MinValue;
            _lastPollMs = 0;
            _forceRefresh = true;
            _highlighter.Clear();
        }
        if (Coop.CoopCoordinator.IsActive2P)
        {
            _wasActive2P = true;
            if (_autoPlayer.Mode != AutoPlayMode.Idle)
            {
                _autoPlayer.Stop("");
                RefreshButtonLabels();
            }
            Coop.CoopCoordinator.Tick();
            if (Coop.AiRoleSwapper.IsSwapping)
            {
                _highlighter.Clear();
                RefreshButtonLabels();
                return;
            }
            if (!_visible)
            {
                if (_panel != null && GodotObject.IsInstanceValid(_panel)) _panel.Visible = false;
                _winChart.HideTooltip();
                _highlighter.Clear();
                return;
            }

            _highlighter.UpdateFrame();
            EnsureDefaultRightPosition();
            bool isAiMate2p = Coop.VirtualAiPeer.IsBotInActiveRun;
            if (_autoBar != null && GodotObject.IsInstanceValid(_autoBar)) _autoBar.Visible = false;
            if (_aiMateBar != null && GodotObject.IsInstanceValid(_aiMateBar)) _aiMateBar.Visible = isAiMate2p;
            if (_autoStatusLbl != null && GodotObject.IsInstanceValid(_autoStatusLbl))
            {
                string swapNotice = isAiMate2p ? Coop.AiRoleSwapper.ActiveNoticeText : "";
                bool showNotice = !string.IsNullOrEmpty(swapNotice);
                _autoStatusLbl.Visible = showNotice;
                if (showNotice) _autoStatusLbl.Text = swapNotice;
            }
            if (_hlBtn != null && GodotObject.IsInstanceValid(_hlBtn)) _hlBtn.Visible = true;
            if (_mctsBtn != null && GodotObject.IsInstanceValid(_mctsBtn)) _mctsBtn.Visible = false;
            if (_coopRoleBtn != null && GodotObject.IsInstanceValid(_coopRoleBtn)) _coopRoleBtn.Visible = !isAiMate2p;
            if (_expandBtn != null && GodotObject.IsInstanceValid(_expandBtn)) _expandBtn.Visible = true;
            if (_panel != null && GodotObject.IsInstanceValid(_panel)) _panel.Visible = true;

            ulong now2p = Time.GetTicksMsec();
            // P0 FIX: Fast 0-alloc local combat + decision fingerprint check to bypass 140ms HUD throttle immediately!
            long cur2pHudFp = Compute2pCombatHudFingerprint();
            if (cur2pHudFp == _last2pCombatHudFp && _lastPollMs != 0 && now2p - _lastPollMs < 140) return;
            _last2pCombatHudFp = cur2pHudFp;
            _lastPollMs = now2p;
            RefreshButtonLabels();

            if (_titleLbl != null && GodotObject.IsInstanceValid(_titleLbl))
            {
                _titleLbl.Text = isAiMate2p
                    ? E2Ev3Loc.T("AI 联机 · 本地 2P", "AI Co-op · Local 2P")
                    : Coop.CoopCoordinator.IsHostRole
                        ? E2Ev3Loc.T($"双人AI · 房主(P{Coop.CoopCoordinator.LocalSlot})", $"2P AI · Host(P{Coop.CoopCoordinator.LocalSlot})")
                        : E2Ev3Loc.T($"双人AI · 房客(P{Coop.CoopCoordinator.LocalSlot})", $"2P AI · Guest(P{Coop.CoopCoordinator.LocalSlot})");
            }

            string coopSummary = Coop.CoopCoordinator.GetStatusSummary();
            if (_statusLbl != null && GodotObject.IsInstanceValid(_statusLbl))
            {
                _statusLbl.Visible = true;
                if (!string.IsNullOrEmpty(coopSummary)) _statusLbl.Text = coopSummary;
            }

            var rs2p = RunManager.Instance?.DebugOnlyGetState();
            var me2p = rs2p != null ? E2Ev3ModAdvisor.GetLocalPlayer(rs2p) : null;
            Control? topOv2p = GetVisibleTopOverlay();
            if (topOv2p is MegaCrit.Sts2.Core.Nodes.Screens.GameOverScreen.NGameOverScreen)
            {
                if (_panel != null && GodotObject.IsInstanceValid(_panel)) _panel.Visible = false;
                _winChart.HideTooltip();
                _highlighter.Clear();
                return;
            }
            NPlayerHand? hand2p = (NCombatRoom.Instance ?? NEventRoom.Instance?.EmbeddedCombatRoom)?.Ui?.Hand;
            bool inCombat2p = CombatManager.Instance?.IsInProgress == true;
            CombatState? cs2p = inCombat2p
                ? ((rs2p?.CurrentRoom as CombatRoom)?.CombatState ?? CombatManager.Instance?.DebugOnlyGetState())
                : null;
            bool isPlay2p = rs2p != null && me2p != null && IsCombatPlayPhase(rs2p, me2p);
            bool isEnemyTurn2p = inCombat2p && (CombatManager.Instance?.IsEnemyTurnStarted == true || (cs2p != null && cs2p.CurrentSide != CombatSide.Player));

            // Suppress highlights after local player has already voted in a Shared Event or 2P Treasure Room!
            bool alreadyVoted2p = false;
            if (rs2p != null && me2p != null && topOv2p == null && !inCombat2p)
            {
                try
                {
                    if (rs2p.CurrentRoom is EventRoom &&
                        RunManager.Instance?.EventSynchronizer is { IsShared: true } evSync2p &&
                        evSync2p.GetPlayerVote(me2p).HasValue)
                        alreadyVoted2p = true;
                    else if (rs2p.CurrentRoom is TreasureRoom &&
                        RunManager.Instance?.TreasureRoomRelicSynchronizer is { CurrentRelics.Count: > 0 } trSync2p &&
                        trSync2p.GetPlayerVote(me2p)?.voteReceived == true)
                        alreadyVoted2p = true;
                }
                catch { }
            }

            var latestDec2p = Coop.CoopCoordinator.GetLatestDecision();
            bool isGuestMacro2p = !Coop.CoopCoordinator.IsHostRole &&
                latestDec2p?.Phase != null &&
                latestDec2p.Phase.StartsWith("guest_macro:", StringComparison.Ordinal);

            // Guest-local pure-math Crystal Sphere minigame (zero neural net, 0ms latency!)
            AdviceResult? guestLocalCs = (!Coop.CoopCoordinator.IsHostRole && topOv2p != null)
                ? E2Ev3ModAdvisor.TryEvaluateGuestLocalCrystalSphere(topOv2p)
                : null;

            AdviceResult? coopRes = guestLocalCs
                ?? ((rs2p != null && me2p != null && (isGuestMacro2p || (inCombat2p && !isEnemyTurn2p && topOv2p == null && hand2p?.IsInCardSelection != true)))
                    ? Coop.CoopCoordinator.BuildLocalAdviceResult(rs2p, me2p, cs2p)
                    : null);

            if (coopRes != null && coopRes.Options.Count > 0)
            {
                _last2pCombatNullMs = 0;
                if (coopRes.VWin >= 0f) _last2pWinProb = coopRes.VWin;
                if (_winChart.RootControl != null && GodotObject.IsInstanceValid(_winChart.RootControl))
                    _winChart.RootControl.Visible = true;
                if (rs2p != null && me2p != null) _winChart.Record(rs2p, me2p, coopRes);
                RenderOptionRows(coopRes, isRewardsScreen: topOv2p is MegaCrit.Sts2.Core.Nodes.Screens.NRewardsScreen);
                if (alreadyVoted2p)
                    _highlighter.Clear();
                else
                    _highlighter.UpdateTargets(coopRes, topOv2p, hand2p, isPlay2p);
            }
            else if (Coop.CoopCoordinator.IsHostRole &&
                     (!inCombat2p || topOv2p != null || (hand2p?.IsInCardSelection == true)) &&
                     rs2p != null && me2p != null && E2Ev3ModAdvisor.IsReadyFor2P)
            {
                _last2pCombatNullMs = 0;
                // Host: evaluate macro/modal screens ONLY when fingerprint changes (eliminates idle 7 FPS CPU burn!)
                long fp2p = ComputeStateFingerprint(rs2p, me2p, topOv2p, hand2p, 0, _expanded, isPlay2p);
                if (rs2p.Players.Count == 2)
                {
                    var ally2p = rs2p.Players[0].NetId == me2p.NetId ? rs2p.Players[1] : rs2p.Players[0];
                    int allyRestOpts = rs2p.CurrentRoom is RestSiteRoom
                        ? (RunManager.Instance?.RestSiteSynchronizer?.GetOptionsForPlayer(ally2p)?.Count ?? -1)
                        : -1;
                    fp2p = HashCode.Combine(fp2p, ally2p.Creature?.CurrentHp ?? 0, ally2p.Gold, ally2p.Deck?.Cards?.Count ?? 0, ally2p.Relics?.Count ?? 0, allyRestOpts);
                }
                AdviceResult? macroRes = _cached2pMacroRes;
                if (fp2p != _last2pMacroFp || macroRes == null)
                {
                    _last2pMacroFp = fp2p;
                    try { macroRes = E2Ev3ModAdvisor.EvaluateCurrent(rs2p, me2p, topOv2p, hand2p, 0); }
                    catch (Exception ex2p)
                    {
                        GD.PrintErr($"[Sts2CombatAI] 2P macro eval error: {ex2p.Message}");
                        macroRes = null;
                    }
                    _cached2pMacroRes = macroRes;
                }
                if (macroRes != null && macroRes.VWin >= 0f)
                {
                    _last2pWinProb = macroRes.VWin;
                    if (_statusLbl != null && GodotObject.IsInstanceValid(_statusLbl))
                    {
                        string winPart = $"{E2Ev3Loc.T("胜率", "Win")} {macroRes.VWin * 100f:F1}%";
                        _statusLbl.Text = string.IsNullOrEmpty(coopSummary) ? winPart : $"{coopSummary} | {winPart}";
                    }
                }
                if (macroRes != null && macroRes.Options.Count > 0)
                {
                    if (_winChart.RootControl != null && GodotObject.IsInstanceValid(_winChart.RootControl))
                        _winChart.RootControl.Visible = true;
                    _winChart.Record(rs2p, me2p, macroRes);
                    RenderOptionRows(macroRes, topOv2p is MegaCrit.Sts2.Core.Nodes.Screens.NRewardsScreen);
                    if (alreadyVoted2p)
                        _highlighter.Clear();
                    else
                        _highlighter.UpdateTargets(macroRes, topOv2p, hand2p, isPlay2p);
                }
                else
                {
                    HideAllRows();
                    _highlighter.Clear();
                }
            }
            else
            {
                if (_winChart.RootControl != null && GodotObject.IsInstanceValid(_winChart.RootControl))
                    _winChart.RootControl.Visible = true;
                if (rs2p != null && me2p != null) _winChart.Record(rs2p, me2p, null);
                // Always clear in-scene highlights immediately when decision is null (never show stale highlight!).
                // Keep HUD rows & Win Rate steady for a brief 180ms grace window during mid-combat re-eval to eliminate flicker!
                _highlighter.Clear();
                if (_last2pWinProb >= 0f && _statusLbl != null && GodotObject.IsInstanceValid(_statusLbl) &&
                    !string.IsNullOrEmpty(coopSummary) && !coopSummary.Contains("%"))
                {
                    _statusLbl.Text = $"{coopSummary} | {E2Ev3Loc.T("胜率", "Win")} {_last2pWinProb * 100f:F1}%";
                }
                bool briefCombatReeval = inCombat2p && !isEnemyTurn2p && topOv2p == null;
                if (briefCombatReeval)
                {
                    if (_last2pCombatNullMs == 0) _last2pCombatNullMs = now2p;
                    if (now2p - _last2pCombatNullMs >= 180)
                        HideAllRows();
                }
                else
                {
                    _last2pCombatNullMs = 0;
                    HideAllRows();
                }
            }
            return;
        }
        else if (Coop.CoopCoordinator.HasRunningSession || _wasActive2P)
        {
            // A4 P1-1: Tear down HostServer / GuestClient & AI teammate tracking immediately upon leaving a 2P run!
            _wasActive2P = false;
            _last2pWinProb = -1f;
            _last2pCombatNullMs = 0;
            Coop.CoopCoordinator.Shutdown();
            _last2pMacroFp = long.MinValue;
            _cached2pMacroRes = null;
        }

        ulong nowMs = Time.GetTicksMsec();
        double dt = _lastFrameMs == 0 ? 0.016 : Math.Clamp((nowMs - _lastFrameMs) / 1000.0, 0.0, 0.25);
        _lastFrameMs = nowMs;

        // Tick global auto-player every frame (Combat + ALL Macro screens + Continuous Loop menu restart!)
        try
        {
            var runForAuto = RunManager.Instance?.DebugOnlyGetState();
            bool inRunNow = runForAuto?.Players is { Count: > 0 };
            if (_autoBar != null && GodotObject.IsInstanceValid(_autoBar))
                _autoBar.Visible = inRunNow || _autoPlayer.ContinuousLoop;

            if (inRunNow && E2Ev3ModAdvisor.IsReady && E2Ev3ModAdvisor.GetLocalPlayer(runForAuto) is { } meAuto)
            {
                Control? topOvAuto = GetVisibleTopOverlay();
                NPlayerHand? handAuto = (NCombatRoom.Instance ?? NEventRoom.Instance?.EmbeddedCombatRoom)?.Ui?.Hand;
                if (_autoPlayer.Update(dt, runForAuto!, meAuto, topOvAuto, handAuto, _mctsSims))
                {
                    _forceRefresh = true;
                    _lastPollMs = 0;
                    RefreshButtonLabels();
                }
            }
            else if (_autoPlayer.ContinuousLoop)
            {
                if (_autoPlayer.UpdateMenuLoop(dt))
                    RefreshButtonLabels();
            }
            else if (_autoPlayer.Mode != AutoPlayMode.Idle)
            {
                _autoPlayer.Stop("");
                RefreshButtonLabels();
            }
        }
        catch (Exception exAuto)
        {
            GD.Print($"[Sts2CombatAI] AutoPlay exception: {exAuto}");
            _autoPlayer.Stop(E2Ev3Loc.T($"托管异常: {exAuto.Message}", $"Auto-play error: {exAuto.Message}"));
            RefreshButtonLabels();
        }

        if (!_visible)
        {
            if (_panel.Visible) _panel.Visible = false;
            _winChart.HideTooltip();
            _highlighter.Clear();
            return;
        }

        // Smooth 60 FPS tracking for active in-scene highlights
        _highlighter.UpdateFrame();

        // Immediately refresh HUD on the exact frame a background MCTS search completes!
        if (E2Ev3ModAdvisor.ConsumeFreshMctsFlag())
        {
            _forceRefresh = true;
            _lastPollMs = 0;
        }

        if (_lastPollMs != 0 && nowMs - _lastPollMs < 180) return;
        _lastPollMs = nowMs;

        try
        {
            // Restore 1P header buttons if returning from a 2P run
            if (_aiMateBar != null && GodotObject.IsInstanceValid(_aiMateBar)) _aiMateBar.Visible = false;
            if (_hlBtn != null && GodotObject.IsInstanceValid(_hlBtn)) _hlBtn.Visible = true;
            if (_mctsBtn != null && GodotObject.IsInstanceValid(_mctsBtn)) _mctsBtn.Visible = true;
            if (_coopRoleBtn != null && GodotObject.IsInstanceValid(_coopRoleBtn)) _coopRoleBtn.Visible = false;
            if (_expandBtn != null && GodotObject.IsInstanceValid(_expandBtn)) _expandBtn.Visible = true;
            RefreshButtonLabels();

            if (!E2Ev3ModAdvisor.IsReady)
            {
                // R2 L4 P2-1: Thin 2P Guest intentionally skips local 1P weights; also stay hidden on Main Menu!
                var sChk = RunManager.Instance?.DebugOnlyGetState();
                if (Coop.CoopCoordinator.ConfiguredRole == "guest" || sChk == null || sChk.Players == null || sChk.Players.Count == 0)
                {
                    _panel.Visible = false;
                    _winChart.HideTooltip();
                    _highlighter.Clear();
                    return;
                }
                EnsureDefaultRightPosition();
                _panel.Visible = true;
                _winChart.RootControl.Visible = false;
                _winChart.HideTooltip();
                HideAllRows();
                _statusLbl.Visible = true;
                _statusLbl.Text = E2Ev3Loc.T("模型未加载 (检查 sts2_mcts.dll 与 .bin 权重)", "Model not loaded (check sts2_mcts.dll & .bin)");
                _highlighter.Clear();
                return;
            }

            var s = RunManager.Instance?.DebugOnlyGetState();
            if (s == null || s.Players == null || s.Players.Count == 0)
            {
                _winChart.Clear();
                _winChart.RootControl.Visible = false;
                if (_autoPlayer.ContinuousLoop)
                {
                    _panel.Visible = true;
                    EnsureDefaultRightPosition();
                    _titleLbl.Text = "AI";
                    HideAllRows();
                    _statusLbl.Visible = true;
                    _statusLbl.Text = E2Ev3Loc.T("自动开新局中...", "Restarting run...");
                }
                else
                {
                    _panel.Visible = false;
                }
                _lastFingerprint = long.MinValue;
                _highlighter.Clear();
                return;
            }

            _panel.Visible = true;
            _winChart.RootControl.Visible = true;
            EnsureDefaultRightPosition();
            var me = E2Ev3ModAdvisor.GetLocalPlayer(s);
            if (me == null) return;
            Control? topOverlay = GetVisibleTopOverlay();
            NPlayerHand? hand = (NCombatRoom.Instance ?? NEventRoom.Instance?.EmbeddedCombatRoom)?.Ui?.Hand;
            bool isPlayPhase = IsCombatPlayPhase(s, me);

            long fp = ComputeStateFingerprint(s, me, topOverlay, hand, _mctsSims, _expanded, isPlayPhase);
            bool overlayMultiSelect = topOverlay != null;
            double sinceEvalSec = _lastEvalMs == 0 ? 999.0 : (nowMs - _lastEvalMs) / 1000.0;
            if (!_forceRefresh && fp == _lastFingerprint && (_mctsSims > 0 || !overlayMultiSelect || sinceEvalSec < 0.5))
                return;
            _lastFingerprint = fp;
            _forceRefresh = false;
            _lastEvalMs = nowMs;

            string charStr = E2Ev3ModAdvisor.GetCharacterLabel(me);
            if (_titleLbl.Text != charStr) _titleLbl.Text = charStr;

            // Quiet mode during enemy turn or while waiting for co-op teammate (keep chart steady, never jump!)
            if (CombatManager.Instance?.IsInProgress == true && topOverlay == null && !isPlayPhase)
            {
                _winChart.Record(s, me, null);
                HideAllRows();
                if (s.Players.Count > 1 && me.Creature.IsDead)
                {
                    _statusLbl.Visible = true;
                    _statusLbl.Text = E2Ev3Loc.T("已阵亡，等待队友...", "Downed, waiting for teammate...");
                }
                else if (s.Players.Count > 1 && CombatManager.Instance.IsPlayerReadyToEndTurn(me) && !CombatManager.Instance.IsEnemyTurnStarted)
                {
                    _statusLbl.Visible = true;
                    _statusLbl.Text = E2Ev3Loc.T("已结束回合，等待队友...", "Turn ended, waiting for teammate...");
                }
                else
                {
                    _statusLbl.Visible = false;
                }
                _highlighter.Clear();
                return;
            }

            var res = E2Ev3ModAdvisor.EvaluateCurrent(s, me, topOverlay, hand, _mctsSims);
            _winChart.Record(s, me, res);
            if (res == null)
            {
                HideAllRows();
                _statusLbl.Visible = false;
                _highlighter.Clear();
                return;
            }

            // Update in-scene highlights
            _highlighter.UpdateTargets(res, topOverlay, hand, isPlayPhase);

            if (res.Options.Count == 0)
            {
                HideAllRows();
                _statusLbl.Visible = false;
                return;
            }

            _statusLbl.Visible = false;
            bool isRewardsScreen = topOverlay is MegaCrit.Sts2.Core.Nodes.Screens.NRewardsScreen;
            RenderOptionRows(res, isRewardsScreen);
        }
        catch (Exception ex)
        {
            HideAllRows();
            _statusLbl.Visible = true;
            _statusLbl.Text = E2Ev3Loc.T($"[AI 桥接异常] {ex.Message}", $"[AI Bridge Error] {ex.Message}");
            _highlighter.Clear();
        }
    }

    static long Compute2pCombatHudFingerprint()
    {
        unchecked
        {
            long h = 1469598103934665603L;
            var dec = Coop.CoopCoordinator.GetLatestDecision();
            h = (h ^ (dec?.CommandId ?? -1L)) * 1099511628211L;
            h = (h ^ (dec?.StateSeq ?? -1L)) * 1099511628211L;
            h = (h ^ (dec?.TargetSlot ?? -9)) * 1099511628211L;
            var cm = CombatManager.Instance;
            bool inC = cm?.IsInProgress == true;
            h = (h ^ (inC ? 1 : 0)) * 1099511628211L;
            if (!inC) return h;
            var rs = RunManager.Instance?.DebugOnlyGetState();
            if (rs == null || rs.Players.Count != 2) return h;
            for (int i = 0; i < 2; i++)
            {
                var p = rs.Players[i];
                var pcs = p.PlayerCombatState;
                h = (h ^ (pcs?.Energy ?? -1)) * 1099511628211L;
                h = (h ^ (pcs?.Stars ?? -1)) * 1099511628211L;
                h = (h ^ (cm!.IsPlayerReadyToEndTurn(p) ? 1 : 0)) * 1099511628211L;
                var hand = pcs?.Hand?.Cards;
                int nh = hand?.Count ?? 0;
                h = (h ^ nh) * 1099511628211L;
                if (hand != null)
                {
                    for (int k = 0; k < nh; k++)
                        h = (h ^ (hand[k].Id?.Entry?.GetHashCode() ?? 0)) * 1099511628211L;
                }
            }
            return h;
        }
    }

    void RenderOptionRows(AdviceResult res, bool isRewardsScreen)
    {
        int totalOpts = Math.Min(MaxRows, res.Options.Count);
        int limit = (_expanded || isRewardsScreen) ? totalOpts : Math.Min(CompactMaxRows, totalOpts);
        bool waitingForMate = totalOpts > 0 && res.Options[0].EnvActId == -1 && res.Options[0].Card == null &&
            res.Options[0].MapPoint == null && res.Options[0].EventOption == null && res.Options[0].RestOption == null &&
            res.Options[0].ShopEntry == null && res.Options[0].Reward == null && res.Options[0].Relic == null &&
            !res.Options[0].IsSkipOrDone && !res.Options[0].IsReroll && !res.Options[0].IsChestOpen &&
            res.Options[0].PotionSlot < 0 && res.Options[0].BundleIndex < 0 && res.Options[0].GridX < 0;

        for (int i = 0; i < MaxRows; i++)
        {
            var row = _rows[i];
            if (i < limit)
            {
                var o = res.Options[i];
                // In compact mode, hide low-probability (<2%) noise for non-primary rows
                // (never hide on Rewards screen, and never hide Row 2 when Row 1 is a 2P teammate-first banner!)
                bool isFirstLocalUnderMateBanner = i == 1 && waitingForMate;
                if (!_expanded && !isRewardsScreen && !isFirstLocalUnderMateBanner && i > 0 && o.Prob > 0f && o.Prob < CompactMinProb)
                {
                    row.Box.Visible = false;
                    continue;
                }
                row.Box.Visible = true;
                string prefix = i == 0 ? (waitingForMate ? "" : "★ ") : $"{i + 1}. ";
                row.TextLbl.Text = prefix + o.Label;
                row.ProbLbl.Text = o.Prob > 0f ? $"{o.Prob:P0}" : "";
                row.BarFill.AnchorRight = Math.Clamp(o.Prob, 0f, 1f);

                if (i == 0)
                {
                    if (waitingForMate)
                    {
                        // Distinct cool cyan waiting banner so player immediately knows to WAIT for teammate!
                        row.Style.BgColor = new Color(0.06f, 0.16f, 0.26f, 0.78f);
                        row.Style.BorderColor = new Color(0.35f, 0.80f, 1.0f, 0.90f);
                        row.TextLbl.AddThemeColorOverride("font_color", new Color(0.76f, 0.94f, 1.0f));
                        row.ProbLbl.AddThemeColorOverride("font_color", new Color(0.55f, 0.86f, 1.0f));
                        row.BarFill.Color = new Color(0.35f, 0.80f, 1.0f, 0.78f);
                    }
                    else
                    {
                        // Bright golden action banner when it is YOUR turn to act!
                        row.Style.BgColor = new Color(0.24f, 0.19f, 0.06f, 0.65f);
                        row.Style.BorderColor = new Color(1.0f, 0.84f, 0.30f, 0.85f);
                        row.TextLbl.AddThemeColorOverride("font_color", new Color(1.0f, 0.94f, 0.62f));
                        row.ProbLbl.AddThemeColorOverride("font_color", new Color(1.0f, 0.86f, 0.35f));
                        row.BarFill.Color = new Color(1.0f, 0.82f, 0.28f, 0.92f);
                    }
                }
                else
                {
                    bool isDim = waitingForMate || (o.Prob > 0f && o.Prob < 0.08f);
                    row.TextLbl.AddThemeColorOverride("font_color",
                        isDim ? new Color(0.58f, 0.64f, 0.72f) : new Color(0.88f, 0.93f, 0.98f));
                    row.ProbLbl.AddThemeColorOverride("font_color",
                        isDim ? new Color(0.50f, 0.56f, 0.64f) : new Color(0.60f, 0.85f, 0.98f));
                }
            }
            else
            {
                row.Box.Visible = false;
            }
        }
    }
}
