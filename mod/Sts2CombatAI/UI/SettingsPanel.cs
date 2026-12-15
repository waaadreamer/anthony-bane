using System;
using System.Collections.Generic;
using Godot;

namespace Sts2CombatAI;

/// <summary>
/// In-game settings panel (F11 by default), modeled after SpireAdvisor's settings menu but running fully
/// offline against the native 135M model. Runtime-built Godot UI (no .pck / no source generators):
/// UI language, feature toggles, advice tuning, HUD scale/refresh, auto-play pacing presets, loop target
/// and rebindable hotkeys. Every change applies live and is saved to ai_config.json (debounced).
/// All widget texts are refreshed from delegates so a game-language change (or the explicit UI language
/// option) never leaves stale/mixed translations behind.
/// </summary>
public sealed class SettingsPanel
{
    // Palette shared with the HUD overlay
    static readonly Color Gold = new(1.0f, 0.84f, 0.30f);
    static readonly Color GoldDim = new(0.72f, 0.62f, 0.32f);
    static readonly Color Cream = new(0.92f, 0.94f, 0.98f);
    static readonly Color Muted = new(0.58f, 0.65f, 0.75f);
    static readonly Color Good = new(0.42f, 0.95f, 0.58f);
    static readonly Color Bad = new(0.96f, 0.46f, 0.46f);

    readonly AiConfig _cfg;
    readonly string _configPath;
    readonly Action _onChanged;
    readonly Action _onResetHud;

    CanvasLayer? _layer;
    PanelContainer? _panel;
    ScrollContainer? _scroll;
    Label? _statusLbl;

    readonly List<Action> _refreshers = new();
    bool _suppress;
    bool _needsRefresh;

    bool _dragging;
    Vector2 _dragOffset;
    bool _positionedOnce;
    int _lastVpW, _lastVpH;

    bool _saveDirty;
    ulong _saveDueMs;
    ulong _toastUntilMs;

    // Hotkey capture state
    Button? _captureBtn;
    string _captureOldText = "";
    Action<Godot.Key>? _captureAssign;
    readonly Dictionary<Godot.Key, bool> _capturePrev = new();
    static readonly Godot.Key[] CaptureKeys = BuildCaptureKeys();

    public bool Visible => _layer != null && _layer.Visible;
    public bool IsCapturingKey => _captureAssign != null;
    public bool IsAttached => _layer != null && GodotObject.IsInstanceValid(_layer);

    public SettingsPanel(
        Node host,
        AiConfig cfg,
        string configPath,
        Action onChanged,
        Action onResetHud)
    {
        _cfg = cfg;
        _configPath = configPath;
        _onChanged = onChanged;
        _onResetHud = onResetHud;

        Build(host);
    }

    // ------------------------------------------------------------------ UI construction
    void Build(Node host)
    {
        _layer = new CanvasLayer
        {
            Name = "Sts2AiSettingsLayer",
            Layer = 145,
            Visible = false,
        };

        _panel = new PanelContainer
        {
            Name = "Sts2AiSettingsPanel",
            MouseFilter = Control.MouseFilterEnum.Stop,
        };
        var panelStyle = new StyleBoxFlat
        {
            BgColor = new Color(0.045f, 0.058f, 0.085f, 0.97f),
            BorderColor = new Color(Gold, 0.85f),
            BorderWidthLeft = 2,
            BorderWidthRight = 2,
            BorderWidthTop = 2,
            BorderWidthBottom = 2,
            CornerRadiusTopLeft = 10,
            CornerRadiusTopRight = 10,
            CornerRadiusBottomLeft = 10,
            CornerRadiusBottomRight = 10,
            ContentMarginLeft = 12,
            ContentMarginRight = 12,
            ContentMarginTop = 10,
            ContentMarginBottom = 10,
        };
        _panel.AddThemeStyleboxOverride("panel", panelStyle);
        _panel.GuiInput += OnPanelGuiInput;
        _layer.AddChild(_panel);

        // Deferred add, matching the HUD/highlighter layers (safe even if host is mid-notification).
        host.CallDeferred(Node.MethodName.AddChild, _layer);

        BuildContent();
    }

    void BuildContent()
    {
        if (_panel == null) return;
        var panel = _panel;

        var root = new VBoxContainer { MouseFilter = Control.MouseFilterEnum.Pass };
        root.AddThemeConstantOverride("separation", 6);
        panel.AddChild(root);

        // --- Title bar (drag handle) ---
        var titleRow = new HBoxContainer { MouseFilter = Control.MouseFilterEnum.Pass };
        titleRow.AddThemeConstantOverride("separation", 8);
        root.AddChild(titleRow);
        MakeLabel(titleRow, () => E2Ev3Loc.T("⚙ Anthony's Bane 设置与调节", "⚙ Anthony's Bane Settings"), 17, Gold, bold: true);
        var spacer = new Control { SizeFlagsHorizontal = Control.SizeFlags.ExpandFill, MouseFilter = Control.MouseFilterEnum.Ignore };
        titleRow.AddChild(spacer);
        MakeLabel(titleRow, () => E2Ev3Loc.T($"{_cfg.KeySettings} / Esc 关闭", $"{_cfg.KeySettings} / Esc to close"), 12, GoldDim);
        var closeBtn = MakeButton(titleRow, "✕", 13, new Color(Gold, 0.10f), new Color(Gold, 0.45f), Cream);
        closeBtn.CustomMinimumSize = new Vector2(28, 24);
        closeBtn.Pressed += Hide;

        AddSeparator(root);

        // --- Presets row ---
        var presetRow = new HBoxContainer { MouseFilter = Control.MouseFilterEnum.Pass };
        presetRow.AddThemeConstantOverride("separation", 6);
        root.AddChild(presetRow);
        var presetLbl = MakeLabel(presetRow, () => E2Ev3Loc.T("节奏预设:", "Pacing:"), 13, Gold, bold: true);
        presetLbl.CustomMinimumSize = new Vector2(78, 0);
        AddPresetButton(presetRow, () => E2Ev3Loc.T("极速", "Fast"), 0);
        AddPresetButton(presetRow, () => E2Ev3Loc.T("标准 (默认)", "Standard"), 1);
        AddPresetButton(presetRow, () => E2Ev3Loc.T("舒适", "Watchable"), 2);
        AddPresetButton(presetRow, () => E2Ev3Loc.T("慢速", "Slow"), 3);

        // --- Scroll body ---
        _scroll = new ScrollContainer
        {
            HorizontalScrollMode = ScrollContainer.ScrollMode.Disabled,
            VerticalScrollMode = ScrollContainer.ScrollMode.Auto,
            SizeFlagsVertical = Control.SizeFlags.ExpandFill,
            SizeFlagsHorizontal = Control.SizeFlags.ExpandFill,
            MouseFilter = Control.MouseFilterEnum.Pass,
        };
        root.AddChild(_scroll);

        var body = new VBoxContainer
        {
            SizeFlagsHorizontal = Control.SizeFlags.ExpandFill,
            MouseFilter = Control.MouseFilterEnum.Pass,
        };
        body.AddThemeConstantOverride("separation", 6);
        _scroll.AddChild(body);

        BuildDisplaySection(body);
        BuildAdviceSection(body);
        BuildSpeedSection(body);
        BuildLoopSection(body);
        BuildHotkeySection(body);

        AddSeparator(root);

        // --- Footer ---
        var footer = new HBoxContainer { MouseFilter = Control.MouseFilterEnum.Pass };
        footer.AddThemeConstantOverride("separation", 8);
        root.AddChild(footer);
        _statusLbl = MakeLabelStatic(footer, DefaultStatusText(), 12, Muted);
        _statusLbl.SizeFlagsHorizontal = Control.SizeFlags.ExpandFill;
        _statusLbl.ClipText = true;
        var resetBtn = MakeButtonDyn(footer, () => E2Ev3Loc.T("恢复默认", "Reset Defaults"), 12, new Color(Gold, 0.10f), new Color(Gold, 0.45f), Cream);
        resetBtn.CustomMinimumSize = new Vector2(96, 26);
        resetBtn.Pressed += ResetDefaults;
        var closeBtn2 = MakeButtonDyn(footer, () => E2Ev3Loc.T("关闭", "Close"), 12, new Color(Gold, 0.10f), new Color(Gold, 0.45f), Cream);
        closeBtn2.CustomMinimumSize = new Vector2(72, 26);
        closeBtn2.Pressed += Hide;
    }

    string DefaultStatusText() =>
        E2Ev3Loc.T("设置实时生效并自动保存到 ai_config.json",
                   "Settings apply live and auto-save to ai_config.json");

    void BuildDisplaySection(Control body)
    {
        AddSectionHeader(body, () => E2Ev3Loc.T("显示与界面", "Display & UI"));

        var r1 = MakeRow(body);
        AddTogglePill(r1, () => E2Ev3Loc.T("HUD 显示", "Show HUD"),
            () => _cfg.HudVisible, v => { _cfg.HudVisible = v; });
        AddTogglePill(r1, () => E2Ev3Loc.T("胜率曲线", "Win Chart"),
            () => _cfg.WinChartVisible, v => { _cfg.WinChartVisible = v; });
        AddTogglePill(r1, () => E2Ev3Loc.T("高亮次优 #2", "Highlight Runner-Up #2"),
            () => _cfg.HighlightRunnerUp, v => { _cfg.HighlightRunnerUp = v; });

        var r2 = MakeRow(body);
        AddCycleSelector(r2, () => E2Ev3Loc.T("界面语言:", "UI Language:"), 3,
            () => Math.Max(0, Array.IndexOf(LanguageIds, _cfg.Language)),
            idx =>
            {
                _cfg.Language = LanguageIds[idx];
                E2Ev3Loc.SetLanguageOverride(_cfg.Language == "auto" ? "" : _cfg.Language);
                _needsRefresh = true;
            },
            idx => idx switch
            {
                1 => "简体中文",
                2 => "English",
                _ => E2Ev3Loc.T("跟随游戏", "Follow Game"),
            });
        AddCycleSelector(r2, () => E2Ev3Loc.T("次优高亮阈值:", "Runner-Up Min:"), RunnerUpSteps.Length,
            () => ProbIndexOf(_cfg.RunnerUpMinProb, RunnerUpSteps),
            idx => { _cfg.RunnerUpMinProb = RunnerUpSteps[idx]; },
            idx => $"{RunnerUpSteps[idx]:P0}");
    }

    static readonly string[] LanguageIds = { "auto", "zh", "en" };

    static int IndexOfCharacter(string? entry)
    {
        string b = (entry ?? "AUTO").Trim();
        for (int i = 0; i < AiConfig.CharacterOptions.Length; i++)
            if (string.Equals(AiConfig.CharacterOptions[i].Id, b, StringComparison.OrdinalIgnoreCase))
                return i;
        return 0;
    }

    void BuildAdviceSection(Control body)
    {
        AddSectionHeader(body, () => E2Ev3Loc.T("建议列表与 HUD", "Advice List & HUD"));

        var r1 = MakeRow(body);
        AddCycleSelector(r1, () => E2Ev3Loc.T("精简行数:", "Compact Rows:"), 6,
            () => Math.Clamp(_cfg.CompactMaxRows, 1, 6) - 1,
            idx => { _cfg.CompactMaxRows = idx + 1; },
            idx => $"{idx + 1}");
        AddCycleSelector(r1, () => E2Ev3Loc.T("噪声阈值:", "Noise Cutoff:"), 6,
            () => ProbIndexOf(_cfg.CompactMinProb, NoiseSteps),
            idx => { _cfg.CompactMinProb = NoiseSteps[idx]; },
            idx => $"{NoiseSteps[idx]:P0}");

        AddSliderRow(body, () => E2Ev3Loc.T("刷新间隔", "Refresh Interval"), 60, 600, 20,
            () => _cfg.RefreshIntervalMs,
            v => { _cfg.RefreshIntervalMs = (int)Math.Round(v); },
            v => $"{v} ms");

        AddSliderRow(body, () => E2Ev3Loc.T("HUD 缩放", "HUD Scale"), 0.75, 1.50, 0.05,
            () => _cfg.HudScale,
            v => { _cfg.HudScale = (float)v; },
            v => $"{v:0.00}x");

        var row = MakeRow(body);
        var resetPosBtn = MakeButtonDyn(row, () => E2Ev3Loc.T("重置 HUD 位置 (回到右上角)", "Reset HUD Position (top-right)"), 12,
            new Color(1f, 1f, 1f, 0.06f), new Color(Gold, 0.35f), Cream);
        resetPosBtn.SizeFlagsHorizontal = Control.SizeFlags.ExpandFill;
        resetPosBtn.Pressed += () =>
        {
            _onResetHud?.Invoke();
            ShowToast(E2Ev3Loc.T("✓ HUD 位置已重置", "✓ HUD position reset"), Good);
        };
    }

    static readonly float[] NoiseSteps = { 0f, 0.02f, 0.05f, 0.10f, 0.15f, 0.20f };
    static readonly float[] RunnerUpSteps = { 0.10f, 0.15f, 0.18f, 0.25f, 0.35f, 0.50f };

    static int ProbIndexOf(float v, float[] steps)
    {
        int best = 0;
        float bestDiff = float.MaxValue;
        for (int i = 0; i < steps.Length; i++)
        {
            float d = Math.Abs(steps[i] - v);
            if (d < bestDiff) { bestDiff = d; best = i; }
        }
        return best;
    }

    /// <summary>SpireAdvisor-style absolute speed control in milliseconds, one slider per action scene.</summary>
    void BuildSpeedSection(Control body)
    {
        AddSectionHeader(body, () => E2Ev3Loc.T("打牌速度（毫秒）", "Auto-Play Speed (ms)"));

        AddSliderRow(body, () => E2Ev3Loc.T("战斗出牌 / 用药", "Combat Card / Potion"), 50, 3000, 25,
            () => _cfg.DelayCombatCardMs,
            v => { _cfg.DelayCombatCardMs = (int)Math.Round(v); },
            FormatMs);

        AddSliderRow(body, () => E2Ev3Loc.T("战斗结束回合", "Combat End Turn"), 50, 5000, 50,
            () => _cfg.DelayCombatEndTurnMs,
            v => { _cfg.DelayCombatEndTurnMs = (int)Math.Round(v); },
            FormatMs);

        AddSliderRow(body, () => E2Ev3Loc.T("选牌 / 奖励 / 遗物选择", "Card / Reward / Relic Pick"), 50, 3000, 25,
            () => _cfg.DelayCardSelectMs,
            v => { _cfg.DelayCardSelectMs = (int)Math.Round(v); },
            FormatMs);

        AddSliderRow(body, () => E2Ev3Loc.T("商店 / 事件 / 休息 / 宝箱", "Shop / Event / Rest / Chest"), 50, 5000, 50,
            () => _cfg.DelayMacroMs,
            v => { _cfg.DelayMacroMs = (int)Math.Round(v); },
            FormatMs);

        AddSliderRow(body, () => E2Ev3Loc.T("过房 / 继续 / 离开按钮", "Proceed / Continue / Leave"), 50, 5000, 50,
            () => _cfg.DelayProceedMs,
            v => { _cfg.DelayProceedMs = (int)Math.Round(v); },
            FormatMs);

        AddSliderRow(body, () => E2Ev3Loc.T("选地图路线", "Map Node Travel"), 50, 10000, 50,
            () => _cfg.DelayMapMs,
            v => { _cfg.DelayMapMs = (int)Math.Round(v); },
            FormatMs);

        AddSliderRow(body, () => E2Ev3Loc.T("连打菜单 (模式/选人/返回)", "Loop Menu (mode / char / back)"), 50, 5000, 50,
            () => _cfg.DelayMenuMs,
            v => { _cfg.DelayMenuMs = (int)Math.Round(v); },
            FormatMs);

        AddSliderRow(body, () => E2Ev3Loc.T("自动开新局等待 (出发)", "Auto New-Run Wait (Embark)"), 500, 10000, 100,
            () => _cfg.DelayMenuStartMs,
            v => { _cfg.DelayMenuStartMs = (int)Math.Round(v); },
            FormatMs);

        AddSliderRow(body, () => E2Ev3Loc.T("结算界面停留 / 继续", "Game Over Summary / Continue"), 500, 15000, 250,
            () => _cfg.DelayGameOverMs,
            v => { _cfg.DelayGameOverMs = (int)Math.Round(v); },
            FormatMs);
    }

    static string FormatMs(double ms)
    {
        int v = (int)Math.Round(ms);
        return v >= 1000 ? $"{v} ms ({v / 1000.0:0.##}s)" : $"{v} ms";
    }

    // Speed presets in ms, ordered like the sliders above:
    // combat card / end turn / select / macro / proceed / map / menu / menu start / game over
    static readonly int[][] SpeedPresets =
    {
        new[] { 150, 450, 180, 300, 300, 600, 350, 1200, 600 },     // 极速 Fast
        new[] { 300, 900, 350, 550, 650, 1050, 700, 2200, 1200 },   // 标准 Standard (upstream timings)
        new[] { 500, 1400, 550, 900, 1000, 1600, 1000, 2800, 2500 }, // 舒适 Watchable
        new[] { 800, 2000, 900, 1400, 1600, 2500, 1600, 3600, 4000 }, // 慢速 Slow
    };

    void BuildLoopSection(Control body)
    {
        AddSectionHeader(body, () => E2Ev3Loc.T("连打目标（连打开关在 HUD 栏）", "Loop Target (switch is on the HUD bar)"));

        var row = MakeRow(body);
        AddCycleSelector(row, () => E2Ev3Loc.T("连打角色:", "Loop Char:"), AiConfig.CharacterOptions.Length,
            () => IndexOfCharacter(_cfg.LoopCharacter),
            idx => { _cfg.LoopCharacter = AiConfig.CharacterOptions[idx].Id; },
            idx => E2Ev3Loc.IsZh ? AiConfig.CharacterOptions[idx].Zh : AiConfig.CharacterOptions[idx].En);
        AddCycleSelector(row, () => E2Ev3Loc.T("连打进阶:", "Loop Asc:"), 12,
            () => Math.Clamp(_cfg.LoopAscension, -1, 10) + 1,
            idx => { _cfg.LoopAscension = idx - 1; },
            idx => idx == 0 ? E2Ev3Loc.T("跟随上局", "Follow Last") : $"A{idx - 1}");
    }

    void BuildHotkeySection(Control body)
    {
        AddSectionHeader(body, () => E2Ev3Loc.T("快捷键 (点击后按任意键重绑)", "Hotkeys (click, then press a key)"));

        var rows = new (string Zh, string En, Func<string> Get, Action<string> Set)[]
        {
            ("HUD 显示", "Toggle HUD", () => _cfg.KeyToggleHud, v => _cfg.KeyToggleHud = v),
            ("画面高亮", "Toggle Highlights", () => _cfg.KeyHighlight, v => _cfg.KeyHighlight = v),
            ("思考等级", "Cycle Think Level", () => _cfg.KeyThink, v => _cfg.KeyThink = v),
            ("强制刷新", "Force Refresh", () => _cfg.KeyRefresh, v => _cfg.KeyRefresh = v),
            ("设置面板", "Settings Panel", () => _cfg.KeySettings, v => _cfg.KeySettings = v),
            ("循环接管模式", "Cycle Auto Mode", () => _cfg.KeyCycleAuto, v => _cfg.KeyCycleAuto = v),
            ("单步执行", "Single Step", () => _cfg.KeySingleStep, v => _cfg.KeySingleStep = v),
            ("仅接管战斗", "Toggle Combat Auto", () => _cfg.KeyCombatAuto, v => _cfg.KeyCombatAuto = v),
        };

        for (int i = 0; i < rows.Length; i++)
        {
            int selfIdx = i;
            var local = rows[i];
            var row = new HBoxContainer { MouseFilter = Control.MouseFilterEnum.Pass };
            row.AddThemeConstantOverride("separation", 6);
            body.AddChild(row);

            var lbl = MakeLabel(row, () => E2Ev3Loc.T(local.Zh, local.En), 13, Cream);
            lbl.CustomMinimumSize = new Vector2(170, 0);
            lbl.ClipText = true;

            var keyBtn = MakeButton(row, "", 12, new Color(Gold, 0.12f), new Color(Gold, 0.45f), Gold);
            keyBtn.SizeFlagsHorizontal = Control.SizeFlags.ExpandFill;
            keyBtn.CustomMinimumSize = new Vector2(0, 24);

            void Sync()
            {
                if (ReferenceEquals(_captureBtn, keyBtn)) return;
                keyBtn.Text = AiConfig.KeyName(AiConfig.ParseKey(local.Get()));
            }

            keyBtn.Pressed += () => BeginCapture(keyBtn, k => AssignHotkey(selfIdx, rows, k));

            _refreshers.Add(Sync);
            Sync();
        }
    }

    void AssignHotkey(int selfIdx, (string Zh, string En, Func<string> Get, Action<string> Set)[] all, Godot.Key key)
    {
        string oldThis = all[selfIdx].Get();
        string newName = AiConfig.KeyName(key);
        // Swap if the key is already bound elsewhere (avoids duplicate bindings)
        for (int j = 0; j < all.Length; j++)
        {
            if (j == selfIdx) continue;
            if (AiConfig.ParseKey(all[j].Get()) == key)
            {
                all[j].Set(oldThis);
                break;
            }
        }
        all[selfIdx].Set(newName);
        _cfg.Clamp();
        RefreshFromConfig();
        NotifyChanged(immediateSave: true);
    }

    void BeginCapture(Button btn, Action<Godot.Key> assign)
    {
        CancelCapture();
        _captureBtn = btn;
        _captureOldText = btn.Text;
        _captureAssign = assign;
        _capturePrev.Clear();
        foreach (var k in CaptureKeys)
            _capturePrev[k] = Input.IsKeyPressed(k);
        btn.Text = E2Ev3Loc.T("按任意键... (Esc 取消)", "Press any key... (Esc cancels)");
    }

    public void CancelCapture()
    {
        if (_captureBtn != null && GodotObject.IsInstanceValid(_captureBtn))
            _captureBtn.Text = _captureOldText;
        _captureBtn = null;
        _captureAssign = null;
        _capturePrev.Clear();
    }

    static Godot.Key[] BuildCaptureKeys()
    {
        var names = new List<string>();
        for (int i = 1; i <= 12; i++) names.Add("F" + i);
        for (char c = 'A'; c <= 'Z'; c++) names.Add(c.ToString());
        for (char c = '0'; c <= '9'; c++) names.Add(c.ToString());
        names.AddRange(new[]
        {
            "Escape", "Tab", "Backspace", "Enter", "Space", "Insert", "Delete",
            "Home", "End", "Pageup", "Pagedown", "Up", "Down", "Left", "Right",
            "Minus", "Equal", "Bracketleft", "Bracketright", "Backslash", "Semicolon", "Apostrophe",
            "Comma", "Period", "Slash", "Quoteleft",
        });
        var set = new List<Godot.Key>();
        var seen = new HashSet<Godot.Key>();
        foreach (var n in names)
        {
            var k = AiConfig.ParseKey(n);
            if (k != Godot.Key.None && seen.Add(k)) set.Add(k);
        }
        return set.ToArray();
    }

    // ------------------------------------------------------------------ widget helpers
    static HBoxContainer MakeRow(Control parent)
    {
        var row = new HBoxContainer { MouseFilter = Control.MouseFilterEnum.Pass };
        row.AddThemeConstantOverride("separation", 8);
        parent.AddChild(row);
        return row;
    }

    void AddTogglePill(Control parent, Func<string> label, Func<bool> getter, Action<bool> setter)
    {
        var b = MakeButton(parent, "", 12, new Color(1f, 1f, 1f, 0.06f), new Color(Gold, 0.35f), Cream);
        b.SizeFlagsHorizontal = Control.SizeFlags.ExpandFill;

        var onNormal = MakeStyle(new Color(Good, 0.20f), new Color(Good, 0.80f), 6, 8f, 4f);
        var onHover = MakeStyle(new Color(Good, 0.30f), Good, 6, 8f, 4f);
        var offNormal = MakeStyle(new Color(1f, 1f, 1f, 0.05f), new Color(GoldDim, 0.45f), 6, 8f, 4f);
        var offHover = MakeStyle(new Color(1f, 1f, 1f, 0.12f), new Color(Gold, 0.70f), 6, 8f, 4f);

        b.Pressed += () =>
        {
            if (_suppress) return;
            setter(!getter());
            Sync();
            NotifyChanged(immediateSave: true);
        };

        void Sync()
        {
            bool on = getter();
            b.Text = label() + (on ? E2Ev3Loc.T("  ● 开", "  ● ON") : E2Ev3Loc.T("  ○ 关", "  ○ OFF"));
            b.AddThemeColorOverride("font_color", on ? Good : Muted);
            b.AddThemeColorOverride("font_hover_color", on ? Good : Cream);
            b.AddThemeStyleboxOverride("normal", on ? onNormal : offNormal);
            b.AddThemeStyleboxOverride("hover", on ? onHover : offHover);
            b.AddThemeStyleboxOverride("pressed", on ? onHover : offHover);
        }

        _refreshers.Add(Sync);
        Sync();
    }

    void AddCycleSelector(Control parent, Func<string> label, int count, Func<int> getIndex, Action<int> setIndex, Func<int, string> formatIndex)
    {
        var row = new HBoxContainer { SizeFlagsHorizontal = Control.SizeFlags.ExpandFill, MouseFilter = Control.MouseFilterEnum.Pass };
        row.AddThemeConstantOverride("separation", 4);
        parent.AddChild(row);

        var lbl = MakeLabel(row, label, 12, Muted);
        lbl.CustomMinimumSize = new Vector2(112, 0);
        lbl.ClipText = true;

        var prev = MakeButton(row, "◀", 11, new Color(1f, 1f, 1f, 0.06f), new Color(GoldDim, 0.55f), Cream);
        prev.CustomMinimumSize = new Vector2(24, 24);
        var cur = MakeButton(row, "", 12, new Color(Gold, 0.12f), new Color(Gold, 0.50f), Gold);
        cur.SizeFlagsHorizontal = Control.SizeFlags.ExpandFill;
        cur.CustomMinimumSize = new Vector2(0, 24);
        var next = MakeButton(row, "▶", 11, new Color(1f, 1f, 1f, 0.06f), new Color(GoldDim, 0.55f), Cream);
        next.CustomMinimumSize = new Vector2(24, 24);

        prev.Pressed += () => Step(-1);
        next.Pressed += () => Step(1);
        cur.Pressed += () => Step(1);

        void Step(int d)
        {
            if (_suppress) return;
            int idx = ((getIndex() + d) % count + count) % count;
            setIndex(idx);
            _cfg.Clamp();
            if (_needsRefresh)
            {
                _needsRefresh = false;
                RefreshFromConfig();
            }
            else
            {
                Sync();
            }
            NotifyChanged(immediateSave: true);
        }

        void Sync()
        {
            int idx = (getIndex() % count + count) % count;
            cur.Text = formatIndex(idx);
            cur.AddThemeColorOverride("font_color", idx == 0 ? Good : Gold);
        }

        _refreshers.Add(Sync);
        Sync();
    }

    void AddSliderRow(Control parent, Func<string> label, double min, double max, double step, Func<double> getter, Action<double> setter, Func<double, string> format)
    {
        var row = new HBoxContainer { MouseFilter = Control.MouseFilterEnum.Pass };
        row.AddThemeConstantOverride("separation", 6);
        parent.AddChild(row);

        var lbl = MakeLabel(row, label, 13, Cream);
        lbl.CustomMinimumSize = new Vector2(200, 0);
        lbl.ClipText = true;

        var minus = MakeButton(row, "−", 13, new Color(1f, 1f, 1f, 0.06f), new Color(GoldDim, 0.55f), Cream);
        minus.CustomMinimumSize = new Vector2(26, 24);

        var slider = new HSlider
        {
            MinValue = min,
            MaxValue = max,
            Step = step,
            SizeFlagsHorizontal = Control.SizeFlags.ExpandFill,
            SizeFlagsVertical = Control.SizeFlags.ShrinkCenter,
            FocusMode = Control.FocusModeEnum.None,
            MouseFilter = Control.MouseFilterEnum.Stop,
            MouseDefaultCursorShape = Control.CursorShape.PointingHand,
        };
        var track = new StyleBoxFlat { BgColor = new Color(1f, 1f, 1f, 0.14f) };
        track.SetCornerRadiusAll(3);
        track.ContentMarginTop = 3f;
        track.ContentMarginBottom = 3f;
        var fill = new StyleBoxFlat { BgColor = new Color(Gold, 0.85f) };
        fill.SetCornerRadiusAll(3);
        fill.ContentMarginTop = 3f;
        fill.ContentMarginBottom = 3f;
        slider.AddThemeStyleboxOverride("slider", track);
        slider.AddThemeStyleboxOverride("grabber_area", fill);
        slider.AddThemeStyleboxOverride("grabber_area_highlight", fill);
        row.AddChild(slider);

        var plus = MakeButton(row, "+", 13, new Color(1f, 1f, 1f, 0.06f), new Color(GoldDim, 0.55f), Cream);
        plus.CustomMinimumSize = new Vector2(26, 24);

        var valLbl = MakeLabel(row, () => "", 13, Gold);
        valLbl.CustomMinimumSize = new Vector2(112, 0);
        valLbl.HorizontalAlignment = HorizontalAlignment.Right;
        valLbl.ClipText = true;

        slider.ValueChanged += raw =>
        {
            if (_suppress) return;
            Apply(Math.Round(raw / step) * step, immediateSave: false);
            _saveDirty = true;
            _saveDueMs = Time.GetTicksMsec() + 250;
        };
        slider.DragEnded += changed => { if (changed) FlushSaveNow(); };
        minus.Pressed += () => Apply(getter() - step, immediateSave: true);
        plus.Pressed += () => Apply(getter() + step, immediateSave: true);

        void Apply(double next, bool immediateSave)
        {
            double v = Math.Clamp(Math.Round(next / step) * step, min, max);
            setter(v);
            _cfg.Clamp();
            _suppress = true;
            try { UpdateVisual(v); }
            finally { _suppress = false; }
            _onChanged?.Invoke();
            if (immediateSave)
            {
                _saveDirty = true;
                FlushSaveNow();
            }
        }

        void UpdateVisual(double v)
        {
            if (v < slider.MinValue) slider.MinValue = v;
            if (v > slider.MaxValue) slider.MaxValue = v;
            slider.Value = v;
            valLbl.Text = format(v);
        }

        _refreshers.Add(() =>
        {
            double v = Math.Clamp(getter(), min, max);
            UpdateVisual(v);
        });
    }

    void AddPresetButton(Control parent, Func<string> label, int presetIdx)
    {
        var b = MakeButtonDyn(parent, label, 12, new Color(Gold, 0.10f), new Color(Gold, 0.45f), Cream);
        b.SizeFlagsHorizontal = Control.SizeFlags.ExpandFill;
        b.Pressed += () =>
        {
            var p = SpeedPresets[Math.Clamp(presetIdx, 0, SpeedPresets.Length - 1)];
            _cfg.DelayCombatCardMs = p[0];
            _cfg.DelayCombatEndTurnMs = p[1];
            _cfg.DelayCardSelectMs = p[2];
            _cfg.DelayMacroMs = p[3];
            _cfg.DelayProceedMs = p[4];
            _cfg.DelayMapMs = p[5];
            _cfg.DelayMenuMs = p[6];
            _cfg.DelayMenuStartMs = p[7];
            _cfg.DelayGameOverMs = p[8];
            _cfg.Clamp();
            RefreshFromConfig();
            NotifyChanged(immediateSave: true);
            ShowToast(E2Ev3Loc.T($"✓ 已切换速度预设: {label()}", $"✓ Speed preset set: {label()}"), Good);
        };
    }

    void AddSectionHeader(Control parent, Func<string> text)
    {
        var row = new HBoxContainer { MouseFilter = Control.MouseFilterEnum.Pass };
        row.AddThemeConstantOverride("separation", 8);
        parent.AddChild(row);
        var lbl = MakeLabel(row, () => "▸ " + text(), 13, Gold, bold: true);
        lbl.CustomMinimumSize = new Vector2(0, 22);
        var sep = new HSeparator
        {
            SizeFlagsHorizontal = Control.SizeFlags.ExpandFill,
            SizeFlagsVertical = Control.SizeFlags.ShrinkCenter,
            MouseFilter = Control.MouseFilterEnum.Pass,
        };
        sep.AddThemeStyleboxOverride("separator", new StyleBoxLine { Color = new Color(Gold, 0.25f), Thickness = 1 });
        row.AddChild(sep);
    }

    void AddSeparator(Control parent)
    {
        var sep = new HSeparator { MouseFilter = Control.MouseFilterEnum.Pass };
        sep.AddThemeStyleboxOverride("separator", new StyleBoxLine { Color = new Color(Gold, 0.35f), Thickness = 1 });
        parent.AddChild(sep);
    }

    /// <summary>Creates a label whose text is re-evaluated on every refresh (language-proof).</summary>
    Label MakeLabel(Control parent, Func<string> text, int size, Color color, bool bold = false)
    {
        var lbl = MakeLabelCore(parent, text(), size, color, bold);
        _refreshers.Add(() =>
        {
            if (GodotObject.IsInstanceValid(lbl)) lbl.Text = text();
        });
        return lbl;
    }

    /// <summary>Creates a label with fixed text (toasts keep control of it via SetStatus).</summary>
    Label MakeLabelStatic(Control parent, string text, int size, Color color, bool bold = false) =>
        MakeLabelCore(parent, text, size, color, bold);

    Label MakeLabelCore(Control parent, string text, int size, Color color, bool bold)
    {
        var lbl = new Label
        {
            Text = text,
            MouseFilter = Control.MouseFilterEnum.Ignore,
            VerticalAlignment = VerticalAlignment.Center,
        };
        lbl.AddThemeFontSizeOverride("font_size", Math.Max(10, size));
        lbl.AddThemeColorOverride("font_color", color);
        lbl.AddThemeColorOverride("font_outline_color", new Color(0f, 0f, 0f, 0.85f));
        lbl.AddThemeConstantOverride("outline_size", bold ? 2 : 1);
        parent.AddChild(lbl);
        return lbl;
    }

    static StyleBoxFlat MakeStyle(Color bg, Color border, int radius, float padH, float padV)
    {
        var sb = new StyleBoxFlat
        {
            BgColor = bg,
            BorderColor = border,
            BorderWidthLeft = 1,
            BorderWidthRight = 1,
            BorderWidthTop = 1,
            BorderWidthBottom = 1,
            CornerRadiusTopLeft = radius,
            CornerRadiusTopRight = radius,
            CornerRadiusBottomLeft = radius,
            CornerRadiusBottomRight = radius,
            ContentMarginLeft = padH,
            ContentMarginRight = padH,
            ContentMarginTop = padV,
            ContentMarginBottom = padV,
        };
        return sb;
    }

    /// <summary>Creates a button with static text (symbols, dynamic widgets manage their own text).</summary>
    Button MakeButton(Control parent, string text, int size, Color bg, Color border, Color textColor)
    {
        var btn = new Button
        {
            Text = text,
            FocusMode = Control.FocusModeEnum.None,
            MouseFilter = Control.MouseFilterEnum.Stop,
            MouseDefaultCursorShape = Control.CursorShape.PointingHand,
        };
        btn.AddThemeFontSizeOverride("font_size", Math.Max(10, size));
        btn.AddThemeColorOverride("font_color", textColor);
        btn.AddThemeColorOverride("font_hover_color", Cream);
        btn.AddThemeColorOverride("font_pressed_color", Gold);
        btn.AddThemeStyleboxOverride("normal", MakeStyle(bg, border, 5, 7f, 3f));
        btn.AddThemeStyleboxOverride("hover", MakeStyle(new Color(border, 0.28f), new Color(border, 0.95f), 5, 7f, 3f));
        btn.AddThemeStyleboxOverride("pressed", MakeStyle(new Color(border, 0.40f), border, 5, 7f, 3f));
        parent.AddChild(btn);
        return btn;
    }

    /// <summary>Creates a button whose text is re-evaluated on every refresh (language-proof).</summary>
    Button MakeButtonDyn(Control parent, Func<string> text, int size, Color bg, Color border, Color textColor)
    {
        var btn = MakeButton(parent, text(), size, bg, border, textColor);
        _refreshers.Add(() =>
        {
            if (GodotObject.IsInstanceValid(btn) && !ReferenceEquals(_captureBtn, btn)) btn.Text = text();
        });
        return btn;
    }

    // ------------------------------------------------------------------ lifecycle
    public void Show()
    {
        if (!IsAttached || _layer == null) return;
        RefreshFromConfig();
        FitToViewport(force: true);
        _layer.Visible = true;
        SetStatus(DefaultStatusText(), Muted);
        _toastUntilMs = 0;
    }

    public void Hide()
    {
        if (!IsAttached || _layer == null) return;
        CancelCapture();
        FlushSaveNow();
        _layer.Visible = false;
        _dragging = false;
    }

    public void Toggle()
    {
        if (Visible) Hide();
        else Show();
    }

    public void RefreshFromConfig()
    {
        _suppress = true;
        try
        {
            for (int i = 0; i < _refreshers.Count; i++) _refreshers[i]();
        }
        finally
        {
            _suppress = false;
        }
    }

    /// <summary>Per-frame tick: debounced save, toast timeout, key capture and viewport resize fitting.</summary>
    public void Tick(ulong nowMs)
    {
        if (!IsAttached) return;

        if (_captureAssign != null)
        {
            foreach (var k in CaptureKeys)
            {
                bool down = Input.IsKeyPressed(k);
                bool was = _capturePrev.TryGetValue(k, out bool p) && p;
                _capturePrev[k] = down;
                if (down && !was)
                {
                    if (k == Key.Escape)
                    {
                        CancelCapture();
                        SetStatus(E2Ev3Loc.T("已取消按键绑定", "Key binding cancelled"), Muted);
                    }
                    else
                    {
                        var assign = _captureAssign;
                        CancelCapture();
                        assign?.Invoke(k);
                        ShowToast(E2Ev3Loc.T($"✓ 已绑定按键 {AiConfig.KeyName(k)}", $"✓ Bound key {AiConfig.KeyName(k)}"), Good);
                    }
                    break;
                }
            }
        }

        if (_saveDirty && nowMs >= _saveDueMs)
            FlushSaveNow();

        if (_toastUntilMs > 0 && nowMs >= _toastUntilMs)
        {
            _toastUntilMs = 0;
            SetStatus(DefaultStatusText(), Muted);
        }

        if (_needsRefresh)
        {
            _needsRefresh = false;
            RefreshFromConfig();
        }

        if (Visible)
            FitToViewport(force: false);
    }

    void FitToViewport(bool force)
    {
        if (!IsAttached || _panel == null) return;
        var vp = _panel.GetViewportRect().Size;
        if (vp.X <= 0f || vp.Y <= 0f) vp = new Vector2(1920f, 1080f);
        int vw = (int)vp.X, vh = (int)vp.Y;
        if (!force && vw == _lastVpW && vh == _lastVpH) return;
        _lastVpW = vw; _lastVpH = vh;

        float w = Math.Clamp(vp.X * 0.42f, 520f, 760f);
        float h = Math.Clamp(vp.Y * 0.80f, 360f, 860f);
        w = Math.Min(w, Math.Max(400f, vp.X - 32f));
        h = Math.Min(h, Math.Max(280f, vp.Y - 32f));

        _panel.CustomMinimumSize = new Vector2(w, h);
        _panel.Size = new Vector2(w, h);
        if (_scroll != null)
            _scroll.CustomMinimumSize = new Vector2(Math.Max(200f, w - 28f), Math.Max(120f, h - 96f));

        if (!_positionedOnce || force)
        {
            _positionedOnce = true;
            _panel.Position = new Vector2(Math.Max(16f, (vp.X - w) * 0.5f), Math.Max(16f, (vp.Y - h) * 0.5f));
            return;
        }
        Vector2 pos = _panel.Position;
        pos.X = Math.Clamp(pos.X, 0f, Math.Max(0f, vp.X - w));
        pos.Y = Math.Clamp(pos.Y, 0f, Math.Max(0f, vp.Y - 60f));
        _panel.Position = pos;
    }

    void OnPanelGuiInput(InputEvent @event)
    {
        if (_panel == null) return;
        if (@event is InputEventMouseButton mb && mb.ButtonIndex == MouseButton.Left)
        {
            if (mb.Pressed)
            {
                _dragging = true;
                _dragOffset = _panel.GetViewport().GetMousePosition() - _panel.Position;
            }
            else if (_dragging)
            {
                _dragging = false;
            }
        }
        else if (@event is InputEventMouseMotion && _dragging)
        {
            Vector2 vp = _panel.GetViewportRect().Size;
            Vector2 next = _panel.GetViewport().GetMousePosition() - _dragOffset;
            next.X = Math.Clamp(next.X, 0f, Math.Max(0f, vp.X - _panel.Size.X));
            next.Y = Math.Clamp(next.Y, 0f, Math.Max(0f, vp.Y - 60f));
            _panel.Position = next;
        }
    }

    // ------------------------------------------------------------------ save / status
    void SetStatus(string text, Color color)
    {
        if (_statusLbl == null || !GodotObject.IsInstanceValid(_statusLbl)) return;
        _statusLbl.Text = text;
        _statusLbl.AddThemeColorOverride("font_color", color);
    }

    void ShowToast(string text, Color color)
    {
        SetStatus(text, color);
        _toastUntilMs = Time.GetTicksMsec() + 2200;
    }

    void NotifyChanged(bool immediateSave)
    {
        _onChanged?.Invoke();
        _saveDirty = true;
        if (immediateSave) FlushSaveNow();
        else _saveDueMs = Time.GetTicksMsec() + 250;
    }

    void FlushSaveNow()
    {
        if (!_saveDirty) return;
        _saveDirty = false;
        try
        {
            _cfg.Save(_configPath);
            ShowToast(E2Ev3Loc.T("✓ 设置已实时生效并保存", "✓ Settings applied & saved"), Good);
        }
        catch (Exception ex)
        {
            ShowToast(E2Ev3Loc.T("保存失败: ", "Save failed: ") + ex.Message, Bad);
        }
    }

    void ResetDefaults()
    {
        _cfg.ResetToDefaults();
        E2Ev3Loc.SetLanguageOverride(_cfg.Language == "auto" ? "" : _cfg.Language);
        RefreshFromConfig();
        _onChanged?.Invoke();
        _saveDirty = true;
        FlushSaveNow();
        ShowToast(E2Ev3Loc.T("✓ 已恢复默认设置并保存", "✓ Defaults restored & saved"), Good);
    }
}
