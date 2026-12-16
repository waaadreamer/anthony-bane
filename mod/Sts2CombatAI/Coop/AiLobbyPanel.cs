using System;
using System.Collections.Generic;
using Godot;
using MegaCrit.Sts2.Core.Entities.Multiplayer;
using MegaCrit.Sts2.Core.Multiplayer;
using MegaCrit.Sts2.Core.Multiplayer.Game.Lobby;
using MegaCrit.Sts2.Core.Nodes.Screens.CharacterSelect;

namespace Sts2CombatAI.Coop;

/// <summary>
/// Clean, lightweight Godot panel anchored in the top-right safe zone of STS2's Multiplayer Host
/// `NCharacterSelectScreen` (clear of left `_infoPanel`, top-left `_remotePlayerContainer`,
/// bottom-center character buttons, and bottom-right Embark button).
/// Subscribes live to lobby PlayerConnected/PlayerDisconnected events and detaches immediately on BeginRun / CleanUp.
/// </summary>
public static class AiLobbyPanel
{
    static readonly (string Key, string Zh, string En)[] CharChoices =
    {
        ("RANDOM", "随机", "Random"),
        ("IRONCLAD", "战士", "Ironclad"),
        ("SILENT", "猎手", "Silent"),
        ("DEFECT", "鸡煲", "Defect"),
        ("REGENT", "储君", "Regent"),
        ("NECROBINDER", "死灵", "Necro"),
        ("FOOL", "愚者", "Fool"),
    };

    sealed class AttachedUi
    {
        public NCharacterSelectScreen Screen = null!;
        public StartRunLobby Lobby = null!;
        public PanelContainer Panel = null!;
        public Button InviteBtn = null!;
        public Button RerollBtn = null!;
        public Label StatusLbl = null!;
        public Action<StartRunLobbyPlayer>? OnConnectedHandler;
        public Action<StartRunLobbyPlayer>? OnDisconnectedHandler;
        public readonly List<(string Key, Button Btn)> CharBtns = new();
    }

    static AttachedUi? _current;

    public static void AttachToScreen(NCharacterSelectScreen screen)
    {
        if (screen == null || !GodotObject.IsInstanceValid(screen)) return;
        var lobby = screen.Lobby;
        if (lobby?.NetService is not NetHostGameService) return;

        // Unconditionally detach any stale instance (even across ReturnToMainMenu screen recreation)
        DetachFromScreen(null);

        var ui = new AttachedUi { Screen = screen, Lobby = lobby };

        var panel = new PanelContainer
        {
            Name = "Sts2AiLobbyPanel",
            MouseFilter = Control.MouseFilterEnum.Stop,
            CustomMinimumSize = new Vector2(292, 0),
            ZIndex = 50,
            AnchorLeft = 1f,
            AnchorRight = 1f,
            AnchorTop = 0f,
            AnchorBottom = 0f,
            OffsetLeft = -316f,
            OffsetRight = -24f,
            OffsetTop = 96f,
            OffsetBottom = 96f,
        };
        var sb = new StyleBoxFlat
        {
            BgColor = new Color(0.055f, 0.075f, 0.125f, 0.92f),
            BorderColor = new Color(0.36f, 0.78f, 1.0f, 0.80f),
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
        panel.AddThemeStyleboxOverride("panel", sb);
        ui.Panel = panel;

        var vbox = new VBoxContainer { MouseFilter = Control.MouseFilterEnum.Ignore };
        vbox.AddThemeConstantOverride("separation", 7);
        panel.AddChild(vbox);

        var titleLbl = new Label
        {
            Text = E2Ev3Loc.T("AI 队友联机 (本地 2P)", "AI Teammate Co-op (Local 2P)"),
            MouseFilter = Control.MouseFilterEnum.Ignore,
        };
        titleLbl.AddThemeColorOverride("font_color", new Color(0.65f, 0.92f, 1.0f));
        titleLbl.AddThemeFontSizeOverride("font_size", 15);
        vbox.AddChild(titleLbl);

        var actionRow = new HBoxContainer { MouseFilter = Control.MouseFilterEnum.Ignore };
        actionRow.AddThemeConstantOverride("separation", 6);
        vbox.AddChild(actionRow);

        ui.InviteBtn = CreateButton(E2Ev3Loc.T("+ 邀请 AI 队友", "+ Invite AI"), 14, () => OnInviteToggle(ui));
        ui.InviteBtn.SizeFlagsHorizontal = Control.SizeFlags.ExpandFill;
        actionRow.AddChild(ui.InviteBtn);

        ui.RerollBtn = CreateButton(E2Ev3Loc.T("换角色", "Reroll"), 13, () => OnRerollPressed(ui));
        ui.RerollBtn.Visible = false;
        actionRow.AddChild(ui.RerollBtn);

        var charTitle = new Label
        {
            Text = E2Ev3Loc.T("AI 角色（默认随机）:", "AI Character (Default: Random):"),
            MouseFilter = Control.MouseFilterEnum.Ignore,
        };
        charTitle.AddThemeColorOverride("font_color", new Color(0.78f, 0.85f, 0.93f));
        charTitle.AddThemeFontSizeOverride("font_size", 12);
        vbox.AddChild(charTitle);

        var row1 = new HBoxContainer { MouseFilter = Control.MouseFilterEnum.Ignore };
        row1.AddThemeConstantOverride("separation", 4);
        vbox.AddChild(row1);

        var row2 = new HBoxContainer { MouseFilter = Control.MouseFilterEnum.Ignore };
        row2.AddThemeConstantOverride("separation", 4);
        vbox.AddChild(row2);

        for (int i = 0; i < CharChoices.Length; i++)
        {
            var (key, zh, en) = CharChoices[i];
            var btn = CreateButton(E2Ev3Loc.T(zh, en), 12, () => OnSelectCharacter(ui, key));
            btn.SizeFlagsHorizontal = Control.SizeFlags.ExpandFill;
            (i < 4 ? row1 : row2).AddChild(btn);
            ui.CharBtns.Add((key, btn));
        }

        ui.StatusLbl = new Label
        {
            Text = "",
            MouseFilter = Control.MouseFilterEnum.Ignore,
            AutowrapMode = TextServer.AutowrapMode.WordSmart,
        };
        ui.StatusLbl.AddThemeColorOverride("font_color", new Color(0.95f, 0.88f, 0.56f));
        ui.StatusLbl.AddThemeFontSizeOverride("font_size", 12);
        vbox.AddChild(ui.StatusLbl);

        // Live refresh when any player joins or leaves the lobby
        ui.OnConnectedHandler = _ => RefreshUi(ui);
        ui.OnDisconnectedHandler = _ => RefreshUi(ui);
        try
        {
            lobby.PlayerConnected += ui.OnConnectedHandler;
            lobby.PlayerDisconnected += ui.OnDisconnectedHandler;
        }
        catch { }

        screen.AddChild(panel);
        _current = ui;
        RefreshUi(ui);
    }

    public static void DetachFromScreen(NCharacterSelectScreen? screen)
    {
        if (_current == null) return;
        if (screen != null && _current.Screen != screen) return;
        try
        {
            if (_current.Lobby != null)
            {
                if (_current.OnConnectedHandler != null) _current.Lobby.PlayerConnected -= _current.OnConnectedHandler;
                if (_current.OnDisconnectedHandler != null) _current.Lobby.PlayerDisconnected -= _current.OnDisconnectedHandler;
            }
        }
        catch { }
        try
        {
            if (_current.Panel != null && GodotObject.IsInstanceValid(_current.Panel))
                _current.Panel.QueueFree();
        }
        catch { }
        _current = null;
    }

    static void OnInviteToggle(AttachedUi ui)
    {
        var lobby = ui.Screen?.Lobby;
        if (lobby == null || VirtualAiPeer.IsLobbyBeginningRun(lobby)) return;

        if (VirtualAiPeer.IsBotInLobby(lobby))
            VirtualAiPeer.RemoveFromStartLobby(lobby);
        else
            VirtualAiPeer.InviteToStartLobby(lobby, CoopCoordinator.Config.AiCharacter);
        RefreshUi(ui);
    }

    static void OnRerollPressed(AttachedUi ui)
    {
        var lobby = ui.Screen?.Lobby;
        if (lobby == null || !VirtualAiPeer.IsBotInLobby(lobby) || VirtualAiPeer.IsLobbyBeginningRun(lobby)) return;
        VirtualAiPeer.ChangeLobbyCharacter(lobby, "RANDOM");
        RefreshUi(ui);
    }

    static void OnSelectCharacter(AttachedUi ui, string key)
    {
        CoopCoordinator.SetAiCharacter(key);
        var lobby = ui.Screen?.Lobby;
        if (lobby != null && VirtualAiPeer.IsBotInLobby(lobby) && !VirtualAiPeer.IsLobbyBeginningRun(lobby))
            VirtualAiPeer.ChangeLobbyCharacter(lobby, key);
        RefreshUi(ui);
    }

    static void RefreshUi(AttachedUi ui)
    {
        if (ui.Panel == null || !GodotObject.IsInstanceValid(ui.Panel)) return;
        var lobby = ui.Screen?.Lobby;
        bool inLobby = VirtualAiPeer.IsBotInLobby(lobby);
        string prefKey = (CoopCoordinator.Config.AiCharacter ?? "RANDOM").Trim().ToUpperInvariant();

        if (inLobby)
        {
            ui.InviteBtn.Disabled = false;
            ui.InviteBtn.Text = E2Ev3Loc.T("✕ 移出 AI 队友", "✕ Remove AI");
            ApplyStyle(ui.InviteBtn, true,
                new Color(0.42f, 0.14f, 0.16f, 0.95f),
                new Color(0.95f, 0.42f, 0.44f, 0.95f),
                new Color(1.0f, 0.88f, 0.88f));
            ui.RerollBtn.Visible = prefKey == "RANDOM";
            ApplyStyle(ui.RerollBtn, false,
                new Color(0.16f, 0.24f, 0.36f, 0.92f),
                new Color(0.42f, 0.72f, 0.95f, 0.75f),
                new Color(0.88f, 0.95f, 1.0f));

            var botLp = VirtualAiPeer.GetBotLobbyPlayer(lobby);
            string curChar = CharDisplayName(botLp?.character?.Id?.Entry);
            ui.StatusLbl.Text = E2Ev3Loc.T(
                $"AI 已就绪 · 当前角色: {curChar}（直接点出发即可）",
                $"AI Ready · Character: {curChar} (Click Embark!)");
            ui.StatusLbl.AddThemeColorOverride("font_color", new Color(0.55f, 0.98f, 0.68f));
        }
        else
        {
            ui.InviteBtn.Text = E2Ev3Loc.T("+ 邀请 AI 队友", "+ Invite AI Teammate");
            ApplyStyle(ui.InviteBtn, true,
                new Color(0.10f, 0.30f, 0.42f, 0.96f),
                new Color(0.40f, 0.88f, 1.0f, 0.95f),
                new Color(0.85f, 0.98f, 1.0f));
            ui.RerollBtn.Visible = false;

            bool full = (lobby?.Players?.Count ?? 0) >= 2;
            ui.InviteBtn.Disabled = full;
            ui.StatusLbl.Text = full
                ? E2Ev3Loc.T("房间已有 2 名玩家", "Lobby already has 2 players")
                : E2Ev3Loc.T("单人离线也可直接和本地 STSN-2P AI 联机", "Play 2P Co-op solo with local STSN-2P AI");
            ui.StatusLbl.AddThemeColorOverride("font_color", new Color(0.86f, 0.90f, 0.96f));
        }

        foreach (var (key, btn) in ui.CharBtns)
        {
            bool active = string.Equals(prefKey, key, StringComparison.OrdinalIgnoreCase);
            ApplyStyle(btn, active,
                new Color(0.32f, 0.25f, 0.08f, 0.95f),
                new Color(1.0f, 0.82f, 0.28f, 0.95f),
                new Color(1.0f, 0.94f, 0.64f));
        }
    }

    static string CharDisplayName(string? entry)
    {
        string u = (entry ?? "").ToUpperInvariant();
        foreach (var (key, zh, en) in CharChoices)
            if (key != "RANDOM" && u.Contains(key))
                return E2Ev3Loc.T(zh, en);
        return entry ?? "?";
    }

    static Button CreateButton(string text, int fontSize, Action onPressed)
    {
        var btn = new Button
        {
            Text = text,
            FocusMode = Control.FocusModeEnum.None,
            MouseFilter = Control.MouseFilterEnum.Stop,
            MouseDefaultCursorShape = Control.CursorShape.PointingHand,
        };
        btn.AddThemeFontSizeOverride("font_size", fontSize);
        btn.Pressed += onPressed;
        return btn;
    }

    static void ApplyStyle(Button btn, bool active, Color activeBg, Color activeBorder, Color activeText)
    {
        var sb = new StyleBoxFlat
        {
            BgColor = active ? activeBg : new Color(0.13f, 0.17f, 0.26f, 0.88f),
            BorderColor = active ? activeBorder : new Color(0.30f, 0.42f, 0.58f, 0.50f),
            BorderWidthLeft = active ? 2 : 1,
            BorderWidthRight = active ? 2 : 1,
            BorderWidthTop = active ? 2 : 1,
            BorderWidthBottom = active ? 2 : 1,
            CornerRadiusTopLeft = 5,
            CornerRadiusTopRight = 5,
            CornerRadiusBottomLeft = 5,
            CornerRadiusBottomRight = 5,
            ContentMarginLeft = 6,
            ContentMarginRight = 6,
            ContentMarginTop = 4,
            ContentMarginBottom = 4,
        };
        var hover = (StyleBoxFlat)sb.Duplicate();
        hover.BgColor = sb.BgColor.Lightened(0.10f);
        btn.AddThemeStyleboxOverride("normal", sb);
        btn.AddThemeStyleboxOverride("hover", hover);
        btn.AddThemeStyleboxOverride("pressed", hover);
        btn.AddThemeColorOverride("font_color", active ? activeText : new Color(0.76f, 0.82f, 0.90f));
    }
}
