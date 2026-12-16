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
            return rs != null && rs.Players.Count == 2 && (_cfg.Enabled || VirtualAiPeer.IsBotInRun(rs));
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
        if (ConfiguredRole != "guest")
            ModEntry.EnsureHostModelsLoaded();
        Shutdown();
        _lastTickMs = 0;
    }

    public static void ToggleAiFollowHost()
    {
        _cfg.AiFollowHost = !_cfg.AiFollowHost;
        _cfg.Save(_modDir);
    }

    public static void CycleAiPace()
    {
        _cfg.AiPaceMs = _cfg.AiPaceMs switch
        {
            <= 200 => 450,
            <= 600 => 800,
            _ => 120,
        };
        _cfg.Save(_modDir);
    }

    public static void SetAiCharacter(string key)
    {
        _cfg.AiCharacter = string.IsNullOrWhiteSpace(key) ? "RANDOM" : key.Trim().ToUpperInvariant();
        _cfg.Save(_modDir);
    }

    public static string GetAiVoteBadgeText() =>
        _cfg.AiFollowHost
            ? E2Ev3Loc.T("投票:跟随房主", "Vote:Follow")
            : E2Ev3Loc.T("投票:AI自主", "Vote:Auto AI");

    public static string GetAiPaceBadgeText() => _cfg.AiPaceMs switch
    {
        <= 200 => E2Ev3Loc.T("节奏:极速", "Pace:Fast"),
        <= 600 => E2Ev3Loc.T("节奏:正常", "Pace:Norm"),
        _ => E2Ev3Loc.T("节奏:慢速", "Pace:Slow"),
    };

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
        if (AiRoleSwapper.IsSwapping) return;

        var rs = RunManager.Instance?.DebugOnlyGetState();
        bool botInRun = VirtualAiPeer.IsBotInRun(rs);
        if (!_cfg.Enabled && !botInRun) return;

        if (botInRun)
        {
            AiRoleSwapper.Tick();
            if (AiRoleSwapper.IsSwapping) return;
        }

        // Flush STS2 P2P outbound queue on every call (60 FPS from AdvisorOverlay) for ~1-frame latency!
        CoopSts2Transport.FlushOnMainThread();

        long nowMs = Environment.TickCount64;
        // P0 FIX: Run fast 0-alloc combat state change check BEFORE AiTeammateDriver.Tick()!
        // Immediately invalidates stale LatestDecision so Bot NEVER acts on a pre-change decision!
        bool hostStateChanged = IsHostRole && _hostServer != null && _hostServer.CheckCombatStateChanged();

        bool runPoll = hostStateChanged || (nowMs - _lastTickMs >= _cfg.PollIntervalMs);
        if (runPoll)
        {
            _lastTickMs = nowMs;

            if (rs == null || rs.Players.Count != 2)
            {
                if (HasRunningSession) Shutdown();
                return;
            }

            // Wait until NetService is initialized in auto mode so Host never briefly starts as Guest during load!
            if (!botInRun && ConfiguredRole == "auto" && RunManager.Instance?.NetService == null)
                return;

            // R2 L4 P2-3: Resolve IsHostRole BEFORE LocalSlot so fallback uses up-to-date role!
            bool isHost = ResolveIsHost(rs);
            IsHostRole = isHost;
            LocalSlot = ResolveLocalSlot(rs);

            if (isHost)
            {
                if (botInRun) ModEntry.EnsureHostModelsLoaded();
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

        // Drive local AI Teammate smoothly AFTER CheckCombatStateChanged() + HostServer tick!
        if (botInRun && !AiRoleSwapper.ShouldPauseBot)
            AiTeammateDriver.Tick();
    }

    public static CoopActionCmdMsg? GetLatestDecision() =>
        IsHostRole ? _hostServer?.LatestDecision : _guestClient?.LatestHostCommand;

    static string CharShortName(RunState? rs, int slot)
    {
        if (rs != null && slot >= 0 && slot < rs.Players.Count)
        {
            string entry = (rs.Players[slot].Character?.Id?.Entry ?? "").ToUpperInvariant();
            if (entry.Contains("IRONCLAD")) return E2Ev3Loc.T("战士", "Ironclad");
            if (entry.Contains("SILENT")) return E2Ev3Loc.T("猎手", "Silent");
            if (entry.Contains("DEFECT")) return E2Ev3Loc.T("鸡煲", "Defect");
            if (entry.Contains("REGENT")) return E2Ev3Loc.T("储君", "Regent");
            if (entry.Contains("NECRO")) return E2Ev3Loc.T("死灵", "Necro");
            if (entry.Contains("FOOL") || entry.Contains("JESTER") || entry.Contains("WATCHER")) return E2Ev3Loc.T("愚者", "Fool");
        }
        return slot == 0 ? E2Ev3Loc.T("房主", "Host") : E2Ev3Loc.T("房客", "Guest");
    }

    static string FormatLocalizedCombatAction(
        RunState rs, List<Creature> liveEnemies,
        int targetSlot, string actionKind, int handIdx, int expectedCardId, int targetIdx, int localActId, string rawLabel,
        out CardModel? cRef, out Creature? tRef, out int pSlot, out bool isEndTurn, out bool staleCardMismatch)
    {
        cRef = null;
        tRef = null;
        pSlot = -1;
        isEndTurn = actionKind == "end_turn" || localActId == 0;
        staleCardMismatch = false;

        var ownerPlayer = (targetSlot >= 0 && targetSlot < rs.Players.Count) ? rs.Players[targetSlot] : null;
        var ownerHand = ownerPlayer?.PlayerCombatState?.Hand?.Cards;
        if (actionKind == "play_card" || actionKind == "play_card_ally")
        {
            if (ownerHand == null || handIdx < 0 || handIdx >= ownerHand.Count)
            {
                staleCardMismatch = true;
            }
            else
            {
                var candCard = ownerHand[handIdx];
                int actualCid = !string.IsNullOrEmpty(candCard.Id?.Entry) &&
                                E2Ev3Ids.Cards.TryGetValue(candCard.Id.Entry, out int mappedCid)
                    ? mappedCid
                    : 0;
                if (expectedCardId > 0 && actualCid != expectedCardId)
                    staleCardMismatch = true;
                else
                    cRef = candCard;
            }
        }
        if (targetIdx >= 0 && targetIdx < liveEnemies.Count)
        {
            tRef = liveEnemies[targetIdx];
        }
        else if (targetIdx >= 100 && targetIdx < 100 + rs.Players.Count)
        {
            tRef = rs.Players[targetIdx - 100].Creature;
        }
        if (actionKind == "use_potion" || actionKind == "use_potion_ally")
        {
            if (localActId >= 61 && localActId <= 78) pSlot = (localActId - 61) / 6;
            else if (localActId >= 100 && localActId <= 111) pSlot = 3 + (localActId - 100) / 6;
            else if (localActId >= 420 && localActId <= 449) pSlot = 5 + (localActId - 420) / 6;
            else if (localActId >= 480 && localActId <= 489) pSlot = localActId - 480;
        }

        string cleanLabel = rawLabel;
        if (cleanLabel.StartsWith($"P{targetSlot}: "))
            cleanLabel = cleanLabel.Substring(4);
        if (cRef != null)
        {
            string locCard = E2Ev3Loc.CardName(cRef);
            if (tRef != null && targetIdx >= 0 && targetIdx < liveEnemies.Count)
                cleanLabel = $"{locCard} → {E2Ev3Loc.MonsterName(tRef, targetIdx)}";
            else if (targetIdx >= 100)
                cleanLabel = $"{locCard} → {CharShortName(rs, targetIdx - 100)}";
            else
                cleanLabel = locCard;
        }
        else if ((actionKind == "use_potion" || actionKind == "use_potion_ally") && ownerPlayer != null && pSlot >= 0 && pSlot < ownerPlayer.PotionSlots.Count)
        {
            string locPot = E2Ev3Loc.PotionName(ownerPlayer.PotionSlots[pSlot], pSlot);
            if (tRef != null && targetIdx >= 0 && targetIdx < liveEnemies.Count)
                cleanLabel = $"{locPot} → {E2Ev3Loc.MonsterName(tRef, targetIdx)}";
            else if (targetIdx >= 100)
                cleanLabel = $"{locPot} → {CharShortName(rs, targetIdx - 100)}";
            else
                cleanLabel = locPot;
        }
        else if (isEndTurn)
        {
            cleanLabel = E2Ev3Loc.T("结束回合", "End Turn");
        }
        return cleanLabel;
    }

    public static string GetStatusSummary()
    {
        if (!IsActive2P) return "";
        var rs = RunManager.Instance?.DebugOnlyGetState();
        string myName = CharShortName(rs, LocalSlot);
        string mateName = CharShortName(rs, LocalSlot ^ 1);
        bool isSts2 = !string.Equals((_cfg.Transport ?? "sts2").Trim(), "tcp", StringComparison.OrdinalIgnoreCase);

        if (IsHostRole)
        {
            bool isAiMate = VirtualAiPeer.IsBotInRun(rs);
            string g = isAiMate
                ? E2Ev3Loc.T($"AI队友({mateName})就绪", $"AI({mateName}) Ready")
                : IsHostGuestConnected
                    ? E2Ev3Loc.T(isSts2 ? "房客已连" : "房客已连(TCP)", isSts2 ? "Guest OK" : "Guest OK(TCP)")
                    : (isSts2
                        ? E2Ev3Loc.T("待房客同步", "Wait Guest")
                        : E2Ev3Loc.T($"待房客 {GetLocalLanIpHint()}:{_cfg.Port}", $"Wait Guest {GetLocalLanIpHint()}:{_cfg.Port}"));
            var dec = _hostServer?.LatestDecision;
            if (dec == null)
                return isAiMate
                    ? E2Ev3Loc.T($"你({myName}) + {g} | {GetAiVoteBadgeText()}", $"You({myName}) + {g} | {GetAiVoteBadgeText()}")
                    : E2Ev3Loc.T($"房主({myName}) · {g} | 等待战斗回合", $"Host({myName}) · {g} | Waiting turn");
            if (dec.ActionKind == "error")
            {
                if (!CoopNativeCore.IsLoaded && (_cfg.InferenceBackend ?? "auto").Trim().ToLowerInvariant() != "tcp")
                    return E2Ev3Loc.T(
                        $"房主 · {g} | 缺少 coop_2p*.bin 权重",
                        $"Host · {g} | Missing coop_2p*.bin");
                return E2Ev3Loc.T(
                    $"房主 · {g} | 未连推理服 ({_cfg.InferenceHost}:{_cfg.InferencePort})",
                    $"Host · {g} | Inference offline ({_cfg.InferenceHost}:{_cfg.InferencePort})");
            }
            string turnTag = dec.TargetSlot == LocalSlot
                ? E2Ev3Loc.T($"▶ 轮到你({myName})先出", $"▶ YOUR TURN ({myName})")
                : E2Ev3Loc.T($"⏳ 先等队友({mateName})出牌", $"⏳ WAIT {mateName}");
            return $"{g} | {E2Ev3Loc.T("胜率", "Win")} {dec.WinProb * 100f:F1}% | {turnTag}";
        }
        else
        {
            string h = IsGuestConnectedToHost
                ? E2Ev3Loc.T(isSts2 ? "已连房主" : "已连房主(TCP)", isSts2 ? "Host OK" : "Host OK(TCP)")
                : (isSts2
                    ? E2Ev3Loc.T("等待房主同步...", "Waiting Host...")
                    : E2Ev3Loc.T($"连接房主 {_cfg.HostAddress}:{_cfg.Port}...", $"Connecting {_cfg.HostAddress}:{_cfg.Port}..."));
            var dec = _guestClient?.LatestHostCommand;
            if (dec == null)
                return E2Ev3Loc.T($"房客({myName}) · {h} | 等待指令", $"Guest({myName}) · {h} | Waiting");
            if (dec.ActionKind == "error")
                return E2Ev3Loc.T($"房客 · {h} | 房主推理服异常", $"Guest · {h} | Host inference error");
            if (dec.Phase != null && dec.Phase.StartsWith("guest_macro:", StringComparison.Ordinal))
            {
                string winPart = dec.WinProb >= 0f ? $" | {E2Ev3Loc.T("胜率", "Win")} {dec.WinProb * 100f:F1}%" : "";
                return $"{h}{winPart} | {E2Ev3Loc.T("推荐: ", "Best: ")}{dec.DisplayLabel}";
            }
            string turnTag = dec.TargetSlot == LocalSlot
                ? E2Ev3Loc.T($"▶ 轮到你({myName})先出", $"▶ YOUR TURN ({myName})")
                : E2Ev3Loc.T($"⏳ 先等队友({mateName})出牌", $"⏳ WAIT {mateName}");
            return $"{h} | {E2Ev3Loc.T("胜率", "Win")} {dec.WinProb * 100f:F1}% | {turnTag}";
        }
    }

    /// <summary>
    /// Converts the Host-computed centralized STSN-2P decision into a clean player-scoped AdviceResult:
    ///   - Playable option rows ONLY list the LOCAL player's own cards/actions (Host sees Host's, Guest sees Guest's!).
    ///   - Teammate's recommended action is clearly marked with their character name (and placed as a wait banner
    ///     when teammate should act first, or shown as a teammate preview at the bottom when it's your turn),
    ///     so both players ALWAYS know whose turn it is AND what their partner should play without mixing lists!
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

        string myName = CharShortName(rs, LocalSlot);
        int mateSlot = LocalSlot ^ 1;
        string mateName = CharShortName(rs, mateSlot);

        bool anyStale = false;
        RankedOption ToMyRanked(CoopOptionSnap o, bool isPrimaryActNow, bool isWaitingPreview)
        {
            string cleanLabel = FormatLocalizedCombatAction(
                rs, liveEnemies, o.TargetSlot, o.ActionKind, o.HandIndex, o.CardId, o.TargetIndex, o.LocalActionId, o.DisplayLabel,
                out var cRef, out var tRef, out int pSlot, out bool isEndTurn, out bool stale);
            if (stale) anyStale = true;
            string prefix = isWaitingPreview
                ? E2Ev3Loc.T("待命 · 随后可出: ", "Standby · Next: ")
                : isPrimaryActNow
                    ? E2Ev3Loc.T($"▶ 轮到你({myName}): ", $"▶ YOUR TURN({myName}): ")
                    : E2Ev3Loc.T($"[你·{myName}] ", $"[YOU·{myName}] ");
            return new RankedOption(
                prefix + cleanLabel,
                o.ActionProb,
                o.ActionProb,
                Card: isWaitingPreview ? null : cRef,
                Target: isWaitingPreview ? null : tRef,
                EnvActId: isWaitingPreview ? -1 : o.LocalActionId,
                IsSkipOrDone: !isWaitingPreview && isEndTurn,
                PotionSlot: isWaitingPreview ? -1 : pSlot);
        }

        RankedOption ToMateBanner(CoopOptionSnap o, bool actFirst)
        {
            string cleanLabel = FormatLocalizedCombatAction(
                rs, liveEnemies, o.TargetSlot, o.ActionKind, o.HandIndex, o.CardId, o.TargetIndex, o.LocalActionId, o.DisplayLabel,
                out _, out _, out _, out _, out bool stale);
            if (stale) anyStale = true;
            string prefix = actFirst
                ? E2Ev3Loc.T($"⏳ 等队友({mateName})先出: ", $"⏳ WAIT FOR {mateName}: ")
                : E2Ev3Loc.T($"队友({mateName})随后: ", $"{mateName} next: ");
            return new RankedOption(
                prefix + cleanLabel,
                o.ActionProb,
                o.ActionProb,
                Card: null,
                Target: null,
                EnvActId: -1,
                IsSkipOrDone: false,
                PotionSlot: -1);
        }

        // Select STRICTLY this player's own options + teammate's top option for visibility!
        var myPool = LocalSlot == 0 ? dec.Slot0Options : dec.Slot1Options;
        var matePool = LocalSlot == 0 ? dec.Slot1Options : dec.Slot0Options;

        // Backwards-compatible fallback if older TCP server only populated TopOptions
        if ((myPool == null || myPool.Length == 0) && dec.TopOptions is { Length: > 0 })
        {
            var myList = new List<CoopOptionSnap>();
            var mateList = new List<CoopOptionSnap>();
            foreach (var o in dec.TopOptions)
            {
                if (o.TargetSlot == LocalSlot) myList.Add(o);
                else mateList.Add(o);
            }
            myPool = myList.ToArray();
            if (matePool == null || matePool.Length == 0) matePool = mateList.ToArray();
        }

        var opts = new List<RankedOption>(4);
        bool mateActsFirst = dec.TargetSlot != LocalSlot;

        if (mateActsFirst)
        {
            // Row 1: Clear banner telling you teammate should act first + exact localized card they should play
            CoopOptionSnap? mateTop = (matePool != null && matePool.Length > 0)
                ? matePool[0]
                : new CoopOptionSnap
                {
                    TargetSlot = dec.TargetSlot,
                    ActionKind = dec.ActionKind,
                    HandIndex = dec.HandIndex,
                    CardId = dec.CardId,
                    TargetIndex = dec.TargetIndex,
                    LocalActionId = dec.LocalActionId,
                    ActionProb = dec.ActionProb,
                    DisplayLabel = dec.DisplayLabel,
                };
            opts.Add(ToMateBanner(mateTop, actFirst: true));

            // Rows 2..3: Dimmed standby preview of your likely follow-up (NO in-scene highlight while waiting!)
            if (myPool != null)
            {
                for (int i = 0; i < Math.Min(2, myPool.Length); i++)
                    opts.Add(ToMyRanked(myPool[i], isPrimaryActNow: false, isWaitingPreview: true));
            }
        }
        else
        {
            // Your turn to act first! Rows 1..3 are strictly YOUR own top options (Row 1 gets 60 FPS golden highlight!)
            if (myPool != null && myPool.Length > 0)
            {
                for (int i = 0; i < Math.Min(3, myPool.Length); i++)
                    opts.Add(ToMyRanked(myPool[i], isPrimaryActNow: i == 0, isWaitingPreview: false));
            }
            else
            {
                opts.Add(ToMyRanked(new CoopOptionSnap
                {
                    TargetSlot = dec.TargetSlot,
                    ActionKind = dec.ActionKind,
                    HandIndex = dec.HandIndex,
                    CardId = dec.CardId,
                    TargetIndex = dec.TargetIndex,
                    LocalActionId = dec.LocalActionId,
                    ActionProb = dec.ActionProb,
                    DisplayLabel = dec.DisplayLabel,
                }, isPrimaryActNow: true, isWaitingPreview: false));
            }

            // Row 4: Show teammate's top recommended action so BOTH players see each other's plan clearly!
            if (matePool != null && matePool.Length > 0)
                opts.Add(ToMateBanner(matePool[0], actFirst: false));
        }

        // P0 FIX: If hand shifted since decision was computed, suppress stale highlight/rows cleanly until fresh eval arrives!
        if (anyStale) return null;

        string tag = IsHostRole
            ? E2Ev3Loc.T($"双人 · 房主({myName})", $"2P · Host({myName})")
            : E2Ev3Loc.T($"双人 · 房客({myName})", $"2P · Guest({myName})");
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
        // Local AI Teammate mode is ALWAYS hosted on this machine (even if user previously picked guest role)
        if (VirtualAiPeer.IsBotInRun(rs)) return true;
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
        VirtualAiPeer.ResetRunTracking();
        AiTeammateChoiceResponder.Reset();
        AiTeammateDriver.Reset();
        AiRoleSwapper.Reset(preserveInFlightSwap: true);
    }
}
