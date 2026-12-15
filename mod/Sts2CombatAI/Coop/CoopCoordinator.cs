using System;
using System.Collections.Generic;
using System.Net;
using System.Net.NetworkInformation;
using System.Net.Sockets;
using MegaCrit.Sts2.Core.Combat;
using MegaCrit.Sts2.Core.Context;
using MegaCrit.Sts2.Core.Entities.Creatures;
using MegaCrit.Sts2.Core.Entities.Players;
using MegaCrit.Sts2.Core.Models;
using MegaCrit.Sts2.Core.Runs;

namespace Sts2CombatAI.Coop;

/// <summary>
/// Unified entry point managing Host-Server / Guest-Client mode in 2-Player Co-op runs.
/// In 1P runs (Players.Count == 1), stays completely idle so 1P HUD/AutoPlay has zero overhead.
/// </summary>
public static class CoopCoordinator
{
    static CoopConfig _cfg = new();
    static string _modDir = "";
    static CoopHostServer? _hostServer;
    static CoopGuestClient? _guestClient;
    static long _lastTickMs;
    static string? _cachedLanIp;

    public static bool IsActive2P
    {
        get
        {
            var rs = RunManager.Instance?.DebugOnlyGetState();
            return _cfg.Enabled && rs != null && rs.Players.Count == 2;
        }
    }

    public static CoopConfig Config => _cfg;
    public static bool IsHostRole { get; private set; }
    public static int LocalSlot { get; private set; }
    public static string ConfiguredRole => (_cfg.Role ?? "auto").Trim().ToLowerInvariant();
    public static bool HasRunningSession => _hostServer != null || _guestClient != null;
    public static bool IsHostGuestConnected => _hostServer?.GuestConnected ?? false;
    public static bool IsGuestConnectedToHost => _guestClient?.IsConnected ?? false;

    public static void Initialize(string modDir)
    {
        _modDir = modDir ?? "";
        _cfg = CoopConfig.Load(_modDir);
    }

    /// <summary>
    /// Cycles configured role (auto -> host -> guest -> auto), persists to coop_config.json,
    /// and tears down the active session so the next Tick binds the new role cleanly.
    /// </summary>
    public static void CycleRole()
    {
        _cfg.Role = ConfiguredRole switch
        {
            "auto" => "host",
            "host" => "guest",
            _ => "auto",
        };
        _cfg.Save(_modDir);
        Shutdown();
        _lastTickMs = 0;
    }

    public static string GetRoleBadgeText()
    {
        string roleWord = IsHostRole ? E2Ev3Loc.T("房主", "Host") : E2Ev3Loc.T("房客", "Guest");
        return ConfiguredRole switch
        {
            "host" => E2Ev3Loc.T("模式:房主", "Role:Host"),
            "guest" => E2Ev3Loc.T("模式:房客", "Role:Guest"),
            _ => E2Ev3Loc.T($"自动:{roleWord}", $"Auto:{roleWord}"),
        };
    }

    public static string GetLocalLanIpHint()
    {
        if (_cachedLanIp != null) return _cachedLanIp;
        try
        {
            foreach (var ni in NetworkInterface.GetAllNetworkInterfaces())
            {
                if (ni.OperationalStatus != OperationalStatus.Up) continue;
                if (ni.NetworkInterfaceType == NetworkInterfaceType.Loopback) continue;
                foreach (var ua in ni.GetIPProperties().UnicastAddresses)
                {
                    if (ua.Address.AddressFamily != AddressFamily.InterNetwork) continue;
                    string ip = ua.Address.ToString();
                    if (ip.StartsWith("127.") || ip.StartsWith("169.254.") || ip.StartsWith("198.18.")) continue;
                    _cachedLanIp = ip;
                    return ip;
                }
            }
        }
        catch { }
        _cachedLanIp = "127.0.0.1";
        return _cachedLanIp;
    }

    /// <summary>
    /// Called periodically from Godot main thread (AdvisorOverlay._Process).
    /// Automatically starts HostServer or GuestClient, detects role via NetService,
    /// and tears down cleanly when switching roles or exiting a 2P run.
    /// </summary>
    public static void Tick()
    {
        if (!_cfg.Enabled) return;
        // Flush STS2 P2P outbound queue on every call (60 FPS from AdvisorOverlay) for ~1-frame latency!
        CoopSts2Transport.FlushOnMainThread();

        long nowMs = Environment.TickCount64;
        if (nowMs - _lastTickMs < _cfg.PollIntervalMs) return;
        _lastTickMs = nowMs;

        var rs = RunManager.Instance?.DebugOnlyGetState();
        if (rs == null || rs.Players.Count != 2)
        {
            if (HasRunningSession) Shutdown();
            return;
        }

        // Wait until NetService is initialized in auto mode so Host never briefly starts as Guest during load!
        if (ConfiguredRole == "auto" && RunManager.Instance?.NetService == null)
            return;

        // R2 L4 P2-3: Resolve IsHostRole BEFORE LocalSlot so fallback uses up-to-date role!
        bool isHost = ResolveIsHost(rs);
        IsHostRole = isHost;
        LocalSlot = ResolveLocalSlot(rs);

        if (isHost)
        {
            if (_guestClient != null)
            {
                _guestClient.Dispose();
                _guestClient = null;
            }
            if (_hostServer == null)
            {
                _hostServer = new CoopHostServer(_cfg);
                _hostServer.Start();
            }
            _hostServer.TickOnMainThread();
        }
        else
        {
            if (_hostServer != null)
            {
                _hostServer.Dispose();
                _hostServer = null;
            }
            if (_guestClient == null)
            {
                _guestClient = new CoopGuestClient(_cfg);
                _guestClient.Start();
            }
            _guestClient.TickOnMainThread();
        }
    }

    public static CoopActionCmdMsg? GetLatestDecision() =>
        IsHostRole ? _hostServer?.LatestDecision : _guestClient?.LatestHostCommand;

    public static string GetStatusSummary()
    {
        if (!IsActive2P) return "";
        bool isSts2 = !string.Equals((_cfg.Transport ?? "sts2").Trim(), "tcp", StringComparison.OrdinalIgnoreCase);
        if (IsHostRole)
        {
            string g = IsHostGuestConnected
                ? E2Ev3Loc.T(isSts2 ? "房客已连(STS2)" : "房客已连", isSts2 ? "Guest OK (STS2)" : "Guest OK")
                : (isSts2
                    ? E2Ev3Loc.T("待房客同步(STS2)", "Wait Guest (STS2)")
                    : E2Ev3Loc.T($"待房客 {GetLocalLanIpHint()}:{_cfg.Port}", $"Wait Guest {GetLocalLanIpHint()}:{_cfg.Port}"));
            var dec = _hostServer?.LatestDecision;
            if (dec == null)
                return E2Ev3Loc.T($"房主(P{LocalSlot}) · {g} | 等待战斗回合", $"Host(P{LocalSlot}) · {g} | Waiting turn");
            if (dec.ActionKind == "error")
            {
                if (!CoopNativeCore.IsLoaded && (_cfg.InferenceBackend ?? "auto").Trim().ToLowerInvariant() != "tcp")
                    return E2Ev3Loc.T(
                        $"房主 · {g} | 缺少 coop_2p_a10_v1_stsn27_int8.bin",
                        $"Host · {g} | Missing coop_2p_a10_v1_stsn27_int8.bin");
                return E2Ev3Loc.T(
                    $"房主 · {g} | 未连推理服 ({_cfg.InferenceHost}:{_cfg.InferencePort})",
                    $"Host · {g} | Inference offline ({_cfg.InferenceHost}:{_cfg.InferencePort})");
            }
            string turnTag = dec.TargetSlot == LocalSlot
                ? E2Ev3Loc.T("轮到你: ", "YOUR TURN: ")
                : E2Ev3Loc.T($"队友P{dec.TargetSlot}: ", $"P{dec.TargetSlot} ACTS: ");
            return $"P{LocalSlot} · {g} | {E2Ev3Loc.T("胜率", "Win")} {dec.WinProb * 100f:F1}% | {turnTag}{dec.DisplayLabel}";
        }
        else
        {
            string h = IsGuestConnectedToHost
                ? E2Ev3Loc.T(isSts2 ? "已连房主(STS2)" : "已连房主", isSts2 ? "Host OK (STS2)" : "Host OK")
                : (isSts2
                    ? E2Ev3Loc.T("等待房主同步(STS2)...", "Waiting Host (STS2)...")
                    : E2Ev3Loc.T($"连接房主 {_cfg.HostAddress}:{_cfg.Port}...", $"Connecting {_cfg.HostAddress}:{_cfg.Port}..."));
            var dec = _guestClient?.LatestHostCommand;
            if (dec == null)
                return E2Ev3Loc.T($"房客(P{LocalSlot}) · {h} | 等待指令", $"Guest(P{LocalSlot}) · {h} | Waiting");
            if (dec.ActionKind == "error")
                return E2Ev3Loc.T($"房客 · {h} | 房主推理服异常", $"Guest · {h} | Host inference error");
            if (dec.Phase != null && dec.Phase.StartsWith("guest_macro:", StringComparison.Ordinal))
            {
                string winPart = dec.WinProb >= 0f ? $" | {E2Ev3Loc.T("胜率", "Win")} {dec.WinProb * 100f:F1}%" : "";
                return $"P{LocalSlot} · {h}{winPart} | {E2Ev3Loc.T("推荐: ", "Best: ")}{dec.DisplayLabel}";
            }
            string turnTag = dec.TargetSlot == LocalSlot
                ? E2Ev3Loc.T("轮到你: ", "YOUR TURN: ")
                : E2Ev3Loc.T($"等待队友P{dec.TargetSlot}: ", $"WAIT P{dec.TargetSlot}: ");
            return $"P{LocalSlot} · {h} | {E2Ev3Loc.T("胜率", "Win")} {dec.WinProb * 100f:F1}% | {turnTag}{dec.DisplayLabel}";
        }
    }

    /// <summary>
    /// Converts the Host-computed centralized STSN-2P decision into a local AdviceResult
    /// with live CardModel / Creature / PotionSlot bindings so BOTH Host and Guest get
    /// ranked HUD rows and 60 FPS in-scene golden highlights when it is their turn to act!
    /// </summary>
    public static AdviceResult? BuildLocalAdviceResult(RunState rs, Player me, CombatState? cs)
    {
        var dec = GetLatestDecision();
        if (dec == null || dec.ActionKind == "wait" || dec.ActionKind == "error")
            return null;

        // Thin Guest non-combat / modal advice computed on Host CPU and bound live to Guest UI!
        if (!IsHostRole && dec.Phase != null && dec.Phase.StartsWith("guest_macro:", StringComparison.Ordinal))
            return E2Ev3ModAdvisor.BindGuestMacroAdvice(rs, me, dec);

        var liveEnemies = new List<Creature>(6);
        if (cs != null)
        {
            bool filterDead = cs.Enemies.Count > 6;
            foreach (var cr in cs.Enemies)
            {
                if (liveEnemies.Count >= 6) break;
                if (filterDead && !cr.IsAlive &&
                    cr.Monster is not MegaCrit.Sts2.Core.Models.Monsters.TestSubject &&
                    cr.Monster is not MegaCrit.Sts2.Core.Models.Monsters.DecimillipedeSegment)
                    continue;
                liveEnemies.Add(cr);
            }
        }

        var handCards = me.PlayerCombatState?.Hand?.Cards;

        RankedOption ToRanked(int targetSlot, string actionKind, int handIdx, int targetIdx, int localActId, float prob, string rawLabel)
        {
            bool isMyAction = targetSlot == LocalSlot;
            CardModel? cRef = null;
            Creature? tRef = null;
            int pSlot = -1;
            bool isEndTurn = actionKind == "end_turn" || localActId == 0;

            if (isMyAction)
            {
                if ((actionKind == "play_card" || actionKind == "play_card_ally") &&
                    handCards != null && handIdx >= 0 && handIdx < handCards.Count)
                {
                    cRef = handCards[handIdx];
                }
                if (targetIdx >= 0 && targetIdx < liveEnemies.Count)
                {
                    tRef = liveEnemies[targetIdx];
                }
                else if (targetIdx >= 100 && targetIdx < 100 + rs.Players.Count)
                {
                    tRef = rs.Players[targetIdx - 100].Creature;
                }
                if (actionKind == "use_potion")
                {
                    if (localActId >= 61 && localActId <= 78) pSlot = (localActId - 61) / 6;
                    else if (localActId >= 100 && localActId <= 111) pSlot = 3 + (localActId - 100) / 6;
                    else if (localActId >= 420 && localActId <= 449) pSlot = 5 + (localActId - 420) / 6;
                }
            }

            string whoTag = isMyAction
                ? E2Ev3Loc.T("[你] ", "[YOU] ")
                : E2Ev3Loc.T($"[队友P{targetSlot}] ", $"[P{targetSlot}] ");
            string cleanLabel = rawLabel;
            if (cleanLabel.StartsWith($"P{targetSlot}: "))
                cleanLabel = cleanLabel.Substring(4);
            if (cRef != null)
            {
                string locCard = E2Ev3Loc.CardName(cRef);
                if (tRef != null && targetIdx >= 0 && targetIdx < liveEnemies.Count)
                    cleanLabel = $"{locCard} → {E2Ev3Loc.MonsterName(tRef, targetIdx)}";
                else if (targetIdx >= 100)
                    cleanLabel = $"{locCard} → {E2Ev3Loc.T($"队友P{targetIdx - 100}", $"P{targetIdx - 100}")}";
                else
                    cleanLabel = locCard;
            }
            else if (isEndTurn)
            {
                cleanLabel = E2Ev3Loc.T("结束回合", "End Turn");
            }

            return new RankedOption(
                whoTag + cleanLabel,
                prob,
                prob,
                Card: isMyAction ? cRef : null,
                Target: isMyAction ? tRef : null,
                EnvActId: isMyAction ? localActId : -1,
                IsSkipOrDone: isMyAction && isEndTurn,
                PotionSlot: isMyAction ? pSlot : -1);
        }

        var opts = new List<RankedOption>();
        if (dec.TopOptions is { Length: > 0 })
        {
            foreach (var o in dec.TopOptions)
                opts.Add(ToRanked(o.TargetSlot, o.ActionKind, o.HandIndex, o.TargetIndex, o.LocalActionId, o.ActionProb, o.DisplayLabel));
        }
        else
        {
            opts.Add(ToRanked(dec.TargetSlot, dec.ActionKind, dec.HandIndex, dec.TargetIndex, dec.LocalActionId, dec.ActionProb, dec.DisplayLabel));
        }

        string tag = IsHostRole ? E2Ev3Loc.T("双人 · 房主", "2P · Host") : E2Ev3Loc.T("双人 · 房客", "2P · Guest");
        return new AdviceResult(tag, dec.WinProb, GetStatusSummary(), opts);
    }

    static int ResolveLocalSlot(IRunState rs)
    {
        var me = LocalContext.GetMe(rs);
        if (me != null)
        {
            for (int i = 0; i < rs.Players.Count; i++)
                if (rs.Players[i].NetId == me.NetId) return i;
        }
        return IsHostRole ? 0 : 1;
    }

    static bool ResolveIsHost(IRunState rs)
    {
        string r = ConfiguredRole;
        if (r == "host") return true;
        if (r == "guest") return false;
        // A4 P1-1: Prefer authoritative STS2 NetService host detection; fall back to Players[0] check.
        try
        {
            var netSvc = RunManager.Instance?.NetService;
            if (netSvc is MegaCrit.Sts2.Core.Multiplayer.NetHostGameService) return true;
            if (netSvc is MegaCrit.Sts2.Core.Multiplayer.NetClientGameService) return false;
            string? netType = netSvc?.Type.ToString();
            if (string.Equals(netType, "Host", StringComparison.OrdinalIgnoreCase)) return true;
            if (string.Equals(netType, "Client", StringComparison.OrdinalIgnoreCase)) return false;
        }
        catch { }
        var me = LocalContext.GetMe(rs);
        return me != null && rs.Players.Count > 0 && me.NetId == rs.Players[0].NetId;
    }

    public static void Shutdown()
    {
        _hostServer?.Dispose();
        _hostServer = null;
        _guestClient?.Dispose();
        _guestClient = null;
    }
}
