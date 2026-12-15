using System;
using MegaCrit.Sts2.Core.Context;
using MegaCrit.Sts2.Core.Runs;

namespace Sts2CombatAI.Coop;

/// <summary>
/// Unified entry point managing Host-Server / Guest-Client mode in 2-Player Co-op runs.
/// In 1P runs (Players.Count == 1), stays completely idle so 1P HUD/AutoPlay has zero overhead.
/// </summary>
public static class CoopCoordinator
{
    static CoopConfig _cfg = new();
    static CoopHostServer? _hostServer;
    static CoopGuestClient? _guestClient;
    static long _lastTickMs;

    public static bool IsActive2P
    {
        get
        {
            var rs = RunManager.Instance?.DebugOnlyGetState();
            return _cfg.Enabled && rs != null && rs.Players.Count == 2;
        }
    }

    public static bool IsHostRole { get; private set; }
    public static int LocalSlot { get; private set; }
    public static string ConfiguredRole => (_cfg.Role ?? "auto").Trim().ToLowerInvariant();
    public static bool HasRunningSession => _hostServer != null || _guestClient != null;

    public static void Initialize(string modDir)
    {
        _cfg = CoopConfig.Load(modDir);
    }

    /// <summary>
    /// Called periodically from Godot main thread (AdvisorOverlay._Process).
    /// Automatically starts HostServer or GuestClient, detects role via NetService,
    /// and tears down cleanly when switching roles or exiting a 2P run.
    /// </summary>
    public static void Tick()
    {
        if (!_cfg.Enabled) return;
        long nowMs = Environment.TickCount64;
        if (nowMs - _lastTickMs < _cfg.PollIntervalMs) return;
        _lastTickMs = nowMs;

        var rs = RunManager.Instance?.DebugOnlyGetState();
        if (rs == null || rs.Players.Count != 2)
        {
            if (HasRunningSession) Shutdown();
            return;
        }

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
        if (IsHostRole)
        {
            string g = (_hostServer?.GuestConnected ?? false) ? "Guest Connected" : "Waiting Guest";
            var dec = _hostServer?.LatestDecision;
            if (dec == null) return $"[2P HOST (P{LocalSlot}) | {g}] Waiting for legal actions...";
            if (dec.ActionKind == "error")
                return $"[2P HOST | {g}] Inference Error: {dec.StatusText ?? "unknown"}";
            string turnTag = dec.TargetSlot == LocalSlot ? "YOUR TURN: " : $"P{dec.TargetSlot} ACTS: ";
            return $"[2P HOST | {g}] Win {dec.WinProb * 100f:F1}% | {turnTag}{dec.DisplayLabel}";
        }
        else
        {
            string h = (_guestClient?.IsConnected ?? false) ? "Connected to Host" : "Connecting Host...";
            var dec = _guestClient?.LatestHostCommand;
            if (dec == null) return $"[2P GUEST (P{LocalSlot}) | {h}]";
            if (dec.ActionKind == "error")
                return $"[2P GUEST | {h}] Host Error: {dec.StatusText ?? "unknown"}";
            string turnTag = dec.TargetSlot == LocalSlot ? "YOUR TURN: " : $"WAIT P{dec.TargetSlot}: ";
            return $"[2P GUEST | {h}] Win {dec.WinProb * 100f:F1}% | {turnTag}{dec.DisplayLabel}";
        }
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
            string? netType = RunManager.Instance?.NetService?.Type.ToString();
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
