using System;
using System.IO;
using System.Net;
using System.Net.Sockets;
using System.Text;
using System.Text.Json;
using System.Threading;
using System.Threading.Tasks;
using Godot;

namespace Sts2CombatAI.Coop;

/// <summary>
/// Host-side TCP server for 2-Player Co-op AI.
/// Architecture (User Spec #4):
///   - Host computes ALL centralized decisions for BOTH players via STSN-2P (`coop_live_server.py`).
///   - Maintains a persistent TCP connection to the local STSN-2P inference server (auto-reconnecting).
///   - Guest connects over TCP, sends lightweight ~100B `CoopGuestInfoMsg` UI/modal heartbeats,
///     and receives `CoopActionCmdMsg` commands asynchronously (bounded timeout, never blocking Host AI).
/// </summary>
public sealed class CoopHostServer : IDisposable
{
    readonly CoopConfig _cfg;
    readonly object _guestLock = new();
    readonly SemaphoreSlim _writeSem = new(1, 1);
    readonly SemaphoreSlim _inferSem = new(1, 1);
    TcpListener? _listener;
    TcpClient? _guestClient;
    StreamWriter? _guestWriter;
    TcpClient? _inferClient;
    StreamReader? _inferReader;
    StreamWriter? _inferWriter;
    CancellationTokenSource? _cts;

    long _stateSeq;
    long _cmdSeq;
    long _lastDispatchedSeq;
    long _lastInferErrMs;
    long _lastCombatFp = long.MinValue;
    long _combatEpoch;
    bool _pendingReeval;
    string _lastGuestMacroKey = "";
    bool _sentWaitToGuest;
    volatile bool _evalBusy;
    volatile bool _disposed;

    bool UseSts2Transport => !string.Equals((_cfg.Transport ?? "sts2").Trim(), "tcp", StringComparison.OrdinalIgnoreCase);
    bool UseTcpTransport => string.Equals((_cfg.Transport ?? "sts2").Trim(), "tcp", StringComparison.OrdinalIgnoreCase)
                         || string.Equals((_cfg.Transport ?? "sts2").Trim(), "both", StringComparison.OrdinalIgnoreCase);

    public CoopGuestInfoMsg? LatestGuestInfo { get; private set; }
    public CoopActionCmdMsg? LatestDecision { get; private set; }
    public bool GuestConnected
    {
        get
        {
            if (UseSts2Transport && CoopSts2Transport.IsHostGuestLinkAlive) return true;
            lock (_guestLock) { return _guestWriter != null; }
        }
    }

    public CoopHostServer(CoopConfig cfg)
    {
        _cfg = cfg;
    }

    public void Start()
    {
        if (_cts != null || _disposed) return;
        var cts = new CancellationTokenSource();
        _cts = cts;

        if (UseSts2Transport)
        {
            CoopSts2Transport.RegisterHostHandler(OnSts2GuestMessage);
            GD.Print("[Sts2CombatAI.Coop] Host server active on native STS2 P2P channel (zero IP/firewall).");
        }

        if (UseTcpTransport)
        {
            try
            {
                _listener = new TcpListener(IPAddress.Any, _cfg.Port);
                _listener.Start();
                _ = Task.Run(() => AcceptLoopAsync(cts.Token));
                GD.Print($"[Sts2CombatAI.Coop] Host TCP server listening on port {_cfg.Port}");
            }
            catch (Exception ex)
            {
                _listener = null;
                GD.PrintErr($"[Sts2CombatAI.Coop] Failed to bind Host TCP port {_cfg.Port}: {ex.Message}");
            }
        }
    }

    void OnSts2GuestMessage(ulong peerId, string json)
    {
        if (_disposed || string.IsNullOrWhiteSpace(json)) return;
        try
        {
            bool firstInfo = LatestGuestInfo == null;
            var msg = JsonSerializer.Deserialize<CoopGuestInfoMsg>(json, CoopJson.Options);
            if (msg != null)
            {
                LatestGuestInfo = msg;
                if (firstInfo)
                {
                    GD.Print($"[Sts2CombatAI.Coop] Guest {peerId} linked via native STS2 P2P channel!");
                    var dec = LatestDecision;
                    if (dec != null)
                    {
                        string line = JsonSerializer.Serialize(dec, CoopJson.Options);
                        CoopSts2Transport.EnqueueHostToGuest(line);
                    }
                }
            }
        }
        catch (Exception ex)
        {
            LogInferErrorRateLimited($"Host STS2 guest_info parse err: {ex.Message}");
        }
    }

    async Task AcceptLoopAsync(CancellationToken ct)
    {
        while (!ct.IsCancellationRequested && _listener != null)
        {
            try
            {
                var client = await _listener.AcceptTcpClientAsync(ct).ConfigureAwait(false);
                client.NoDelay = true;
                TcpClient? prevClient;
                lock (_guestLock)
                {
                    prevClient = _guestClient;
                    _guestClient = client;
                    _guestWriter = null;
                    _sentWaitToGuest = false;
                }
                if (prevClient != null)
                {
                    try { prevClient.Close(); } catch { }
                }
                GD.Print("[Sts2CombatAI.Coop] Guest connected to Host server.");
                _ = Task.Run(() => HandleGuestAsync(client, ct), ct);
            }
            catch (OperationCanceledException)
            {
                break;
            }
            catch (Exception ex)
            {
                GD.PrintErr($"[Sts2CombatAI.Coop] Accept error: {ex.Message}");
                try { await Task.Delay(500, ct).ConfigureAwait(false); } catch { break; }
            }
        }
    }

    async Task HandleGuestAsync(TcpClient client, CancellationToken ct)
    {
        NetworkStream? stream = null;
        StreamReader? reader = null;
        StreamWriter? writer = null;
        try
        {
            stream = client.GetStream();
            reader = new StreamReader(stream, Encoding.UTF8);
            writer = new StreamWriter(stream, new UTF8Encoding(false)) { AutoFlush = true };
            // R2 L4 P1-6 FIX: Only publish _guestWriter if this client is still the active guest!
            lock (_guestLock)
            {
                if (!ReferenceEquals(_guestClient, client)) return;
                _guestWriter = writer;
            }
            while (!ct.IsCancellationRequested)
            {
                string? line = await reader.ReadLineAsync(ct).ConfigureAwait(false);
                if (line == null) break;
                if (string.IsNullOrWhiteSpace(line)) continue;
                var msg = JsonSerializer.Deserialize<CoopGuestInfoMsg>(line, CoopJson.Options);
                if (msg != null) LatestGuestInfo = msg;
            }
        }
        catch (OperationCanceledException) { }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Coop] Guest stream closed: {ex.Message}");
        }
        finally
        {
            bool semHeld = false;
            try
            {
                await _writeSem.WaitAsync().ConfigureAwait(false);
                semHeld = true;
                lock (_guestLock)
                {
                    if (writer != null && ReferenceEquals(_guestWriter, writer)) _guestWriter = null;
                    if (ReferenceEquals(_guestClient, client)) _guestClient = null;
                }
            }
            catch (ObjectDisposedException) { }
            finally
            {
                if (semHeld) { try { _writeSem.Release(); } catch { } }
            }
            try { writer?.Dispose(); } catch { }
            try { reader?.Dispose(); } catch { }
            try { stream?.Dispose(); } catch { }
            try { client.Close(); } catch { }
        }
    }

    /// <summary>
    /// Fast 0-alloc 60 FPS combat state fingerprint check on Host main thread.
    /// Immediately clears stale LatestDecision when either player plays a card / uses a potion / draws / ends turn,
    /// and signals CoopCoordinator.Tick() to bypass PollIntervalMs and re-evaluate immediately.
    /// </summary>
    public bool CheckCombatStateChanged()
    {
        if (_disposed) return false;
        var cm = MegaCrit.Sts2.Core.Combat.CombatManager.Instance;
        var rs = MegaCrit.Sts2.Core.Runs.RunManager.Instance?.DebugOnlyGetState();
        if (cm == null || !cm.IsInProgress || rs == null || rs.Players.Count != 2)
        {
            if (_lastCombatFp != long.MinValue)
            {
                _lastCombatFp = long.MinValue;
                _pendingReeval = false;
                Interlocked.Increment(ref _combatEpoch);
                LatestDecision = null;
            }
            return false;
        }
        var cs = (rs.CurrentRoom as MegaCrit.Sts2.Core.Rooms.CombatRoom)?.CombatState ?? cm.DebugOnlyGetState();
        if (cs == null) return false;

        unchecked
        {
            long h = 1469598103934665603L;
            h = (h ^ rs.TotalFloor) * 1099511628211L;
            h = (h ^ cs.RoundNumber) * 1099511628211L;
            h = (h ^ (int)cs.CurrentSide) * 1099511628211L;
            h = (h ^ (cm.IsEnemyTurnStarted ? 1 : 0)) * 1099511628211L;
            try
            {
                int histCnt = 0;
                foreach (var _ in cm.History.Entries) histCnt++;
                h = (h ^ histCnt) * 1099511628211L;
            }
            catch { }
            for (int i = 0; i < 2; i++)
            {
                var p = rs.Players[i];
                var pcs = p.PlayerCombatState;
                h = (h ^ (p.Creature?.CurrentHp ?? 0)) * 1099511628211L;
                h = (h ^ (p.Creature?.Block ?? 0)) * 1099511628211L;
                h = (h ^ (pcs?.Energy ?? 0)) * 1099511628211L;
                h = (h ^ (pcs?.Stars ?? 0)) * 1099511628211L;
                h = (h ^ (cm.IsPlayerReadyToEndTurn(p) ? 1 : 0)) * 1099511628211L;
                h = (h ^ (pcs?.DrawPile?.Cards?.Count ?? 0)) * 1099511628211L;
                h = (h ^ (pcs?.DiscardPile?.Cards?.Count ?? 0)) * 1099511628211L;
                h = (h ^ (pcs?.OrbQueue?.Orbs?.Count ?? 0)) * 1099511628211L;
                h = (h ^ (pcs?.AvailableArrowCount ?? 0)) * 1099511628211L;
                if (p.Osty is { } osty)
                {
                    h = (h ^ (osty.IsAlive ? 1 : 0)) * 1099511628211L;
                    h = (h ^ osty.CurrentHp) * 1099511628211L;
                }
                if (p.Creature?.Powers != null)
                {
                    foreach (var pw in p.Creature.Powers)
                    {
                        h = (h ^ (pw.Id?.Entry?.GetHashCode() ?? 0)) * 1099511628211L;
                        h = (h ^ pw.Amount) * 1099511628211L;
                    }
                }
                var hand = pcs?.Hand?.Cards;
                int nh = hand?.Count ?? 0;
                h = (h ^ nh) * 1099511628211L;
                if (hand != null)
                {
                    for (int k = 0; k < nh; k++)
                    {
                        var c = hand[k];
                        h = (h ^ (c.Id?.Entry?.GetHashCode() ?? 0)) * 1099511628211L;
                        h = (h ^ (c.IsUpgraded ? 1 : 0)) * 1099511628211L;
                        h = (h ^ (c.EnergyCost?.GetWithModifiers(MegaCrit.Sts2.Core.Entities.Cards.CostModifiers.All) ?? -9)) * 1099511628211L;
                    }
                }
                int np = p.PotionSlots.Count;
                for (int k = 0; k < np; k++)
                {
                    var pot = p.PotionSlots[k];
                    h = (h ^ (pot?.Id?.Entry?.GetHashCode() ?? 0)) * 1099511628211L;
                }
            }
            var enemies = cs.Enemies;
            int ne = enemies.Count;
            h = (h ^ ne) * 1099511628211L;
            for (int i = 0; i < ne && i < 8; i++)
            {
                var e = enemies[i];
                h = (h ^ (e.IsAlive ? 1 : 0)) * 1099511628211L;
                h = (h ^ e.CurrentHp) * 1099511628211L;
                h = (h ^ e.Block) * 1099511628211L;
                if (e.Powers != null)
                {
                    foreach (var pw in e.Powers)
                    {
                        h = (h ^ (pw.Id?.Entry?.GetHashCode() ?? 0)) * 1099511628211L;
                        h = (h ^ pw.Amount) * 1099511628211L;
                    }
                }
            }

            if (h != _lastCombatFp)
            {
                _lastCombatFp = h;
                Interlocked.Increment(ref _combatEpoch);
                LatestDecision = null;
                if (_evalBusy)
                {
                    _pendingReeval = true;
                    return false;
                }
                _pendingReeval = false;
                return true;
            }
            if (_pendingReeval && !_evalBusy)
            {
                _pendingReeval = false;
                return true;
            }
        }
        return false;
    }

    public void TickOnMainThread()
    {
        if (_evalBusy || _disposed) return;

        // 1. Whenever Guest is on a non-combat screen or modal (Neow/Events/Map/Rewards/CardPick/Shop/Rest/Treasure/DeckSelect),
        //    evaluate Guest's screen directly on Host's CPU using Guest's lockstep Player + Host's 1P Unified model!
        var gInfo = LatestGuestInfo;
        string gKind = (gInfo?.ScreenKind ?? "none").Trim().ToLowerInvariant();
        bool guestNeedsMacro = gInfo != null && gKind != "none" && gKind != "combat";
        if (guestNeedsMacro && E2Ev3ModAdvisor.IsReadyFor2P)
        {
            var rs = MegaCrit.Sts2.Core.Runs.RunManager.Instance?.DebugOnlyGetState();
            if (rs != null && rs.Players.Count == 2)
            {
                var guestPlayer = rs.Players[1];
                if (gInfo!.PlayerNetId != 0)
                {
                    foreach (var p in rs.Players)
                        if (p.NetId == gInfo.PlayerNetId) { guestPlayer = p; break; }
                }
                var mk = new StringBuilder(192);
                mk.Append(gKind).Append('|').Append(rs.TotalFloor).Append('|').Append(rs.CurrentRoom?.GetType().Name)
                  .Append('|').Append(rs.Players[0].Creature?.CurrentHp ?? 0).Append('/').Append(rs.Players[0].Creature?.MaxHp ?? 0)
                  .Append('|').Append(guestPlayer.Creature?.CurrentHp ?? 0).Append('/').Append(guestPlayer.Creature?.MaxHp ?? 0)
                  .Append('|').Append(guestPlayer.Gold)
                  .Append('|').Append(guestPlayer.Deck?.Cards?.Count ?? 0)
                  .Append('|').Append(gInfo.HasProceed ? 1 : 0).Append('|').Append(gInfo.CanSkip ? 1 : 0)
                  .Append('|').Append(gInfo.CanReroll ? 1 : 0).Append('|').Append(gInfo.RemainingPicks)
                  .Append('|').Append(gInfo.DeckSelectPurpose).Append('|').Append(gInfo.DeckSelectEnchantId)
                  .Append('|').Append(gInfo.ModalPromptKey);
                if (gInfo.Offers != null)
                {
                    foreach (var o in gInfo.Offers)
                        mk.Append(';').Append(o.Index).Append(':').Append(o.Kind).Append(':').Append(o.EntryKey)
                          .Append(':').Append(o.Id).Append(':').Append(o.Upgraded ? 1 : 0)
                          .Append(':').Append(o.EnchantId).Append(':').Append(o.Price);
                }
                string mKey = mk.ToString();
                if (mKey != _lastGuestMacroKey)
                {
                    long mSeq = Interlocked.Increment(ref _stateSeq);
                    try
                    {
                        var macroCmd = E2Ev3ModAdvisor.EvaluateGuestMacroOnHost(rs, guestPlayer, gInfo, mSeq);
                        _lastGuestMacroKey = mKey;
                        if (macroCmd != null)
                        {
                            macroCmd.CommandId = Interlocked.Increment(ref _cmdSeq);
                            lock (_guestLock) { _sentWaitToGuest = false; }
                            _ = SendToGuestAsync(macroCmd);
                        }
                        else
                        {
                            // Guest finished their macro choice (e.g. waiting for Host on Event/Rest/Treasure):
                            // send "wait" immediately to clear Guest's stale macro overlay!
                            var clearCmd = new CoopActionCmdMsg
                            {
                                CommandId = Interlocked.Increment(ref _cmdSeq),
                                StateSeq = mSeq,
                                TargetSlot = -1,
                                Phase = gKind,
                                ActionKind = "wait",
                                WinProb = 0.5f,
                                DisplayLabel = "Waiting...",
                            };
                            lock (_guestLock) { _sentWaitToGuest = true; }
                            _ = SendToGuestAsync(clearCmd);
                        }
                    }
                    catch (Exception ex)
                    {
                        LogInferErrorRateLimited($"Guest macro eval error ({gKind}): {ex.Message}");
                    }
                }
            }
        }
        else if (!guestNeedsMacro)
        {
            _lastGuestMacroKey = "";
        }

        long seq = Interlocked.Increment(ref _stateSeq);
        if (!CoopStateExtractor.TryExtractSnapshot(seq, LatestGuestInfo, out var snap) ||
            snap.LegalCandidates.Length == 0)
        {
            LatestDecision = null;
            // Only send "wait" to Guest when Guest is NOT currently viewing a macro advice screen!
            if (!guestNeedsMacro)
            {
                bool shouldNotifyWait = false;
                lock (_guestLock)
                {
                    bool anyGuest = _guestWriter != null || (UseSts2Transport && CoopSts2Transport.IsHostGuestLinkAlive);
                    if (anyGuest && !_sentWaitToGuest)
                    {
                        _sentWaitToGuest = true;
                        shouldNotifyWait = true;
                    }
                }
                if (shouldNotifyWait)
                {
                    var waitCmd = new CoopActionCmdMsg
                    {
                        CommandId = Interlocked.Increment(ref _cmdSeq),
                        StateSeq = seq,
                        TargetSlot = -1,
                        Phase = snap?.Phase ?? "wait",
                        ActionKind = "wait",
                        WinProb = 0.5f,
                        DisplayLabel = "Waiting for player turn...",
                    };
                    _ = SendToGuestAsync(waitCmd);
                }
            }
            return;
        }

        _evalBusy = true;
        bool suppressGuestCombatSend = guestNeedsMacro;
        long evalEpoch = Volatile.Read(ref _combatEpoch);
        _ = Task.Run(() => QueryInferenceAndDispatchAsync(snap, suppressGuestCombatSend, evalEpoch));
    }

    void CloseInferenceLocked()
    {
        try { _inferWriter?.Dispose(); } catch { }
        try { _inferReader?.Dispose(); } catch { }
        try { _inferClient?.Close(); } catch { }
        _inferWriter = null;
        _inferReader = null;
        _inferClient = null;
    }

    async Task EnsureInferenceConnectedLocked(CancellationToken ct)
    {
        if (_inferClient != null && _inferClient.Connected && _inferWriter != null && _inferReader != null)
            return;
        CloseInferenceLocked();
        var cli = new TcpClient { NoDelay = true };
        try
        {
            await cli.ConnectAsync(_cfg.InferenceHost, _cfg.InferencePort, ct).ConfigureAwait(false);
            if (_disposed)
            {
                cli.Close();
                return;
            }
            var stream = cli.GetStream();
            _inferClient = cli;
            _inferReader = new StreamReader(stream, Encoding.UTF8);
            _inferWriter = new StreamWriter(stream, new UTF8Encoding(false)) { AutoFlush = true };
        }
        catch
        {
            try { cli.Close(); } catch { }
            throw;
        }
    }

    async Task QueryInferenceAndDispatchAsync(CoopHostSnapshot snap, bool suppressGuestCombatSend, long evalEpoch)
    {
        CoopActionCmdMsg? cmdToSend = null;
        bool semHeld = false;
        try
        {
            var hostToken = _cts?.Token ?? CancellationToken.None;
            await _inferSem.WaitAsync(hostToken).ConfigureAwait(false);
            semHeld = true;
            if (_disposed) return;

            string backend = (_cfg.InferenceBackend ?? "auto").Trim().ToLowerInvariant();
            if (backend != "tcp" && CoopNativeCore.IsLoaded)
            {
                // Native in-process C++20 INT8 STSN-2P (zero Python, zero GPU, zero localhost TCP!)
                var nativeCmd = CoopNativeCore.EvalLiveCombat(snap);
                if (nativeCmd != null && !_disposed && Volatile.Read(ref _combatEpoch) == evalEpoch)
                {
                    nativeCmd.CommandId = Interlocked.Increment(ref _cmdSeq);
                    nativeCmd.StateSeq = snap.StateSeq;
                    LatestDecision = nativeCmd;
                    if (nativeCmd.ActionKind == "error")
                        LogInferErrorRateLimited($"Native 2P inference error: {nativeCmd.StatusText}");
                    cmdToSend = nativeCmd;
                }
            }
            else if (backend == "native")
            {
                if (!_disposed)
                {
                    var missCmd = new CoopActionCmdMsg
                    {
                        CommandId = Interlocked.Increment(ref _cmdSeq),
                        StateSeq = snap.StateSeq,
                        TargetSlot = -1,
                        Phase = snap.Phase,
                        ActionKind = "error",
                        WinProb = 0.5f,
                        DisplayLabel = "Missing coop_2p*.bin",
                        StatusText = "Native 2P STSN v27 weights not loaded",
                    };
                    LatestDecision = missCmd;
                    cmdToSend = missCmd;
                }
            }
            else
            {
                // Optional TCP inference backend (e.g. external GPU coop_live_server.py)
                using var timeoutCts = CancellationTokenSource.CreateLinkedTokenSource(hostToken);
                timeoutCts.CancelAfter(TimeSpan.FromMilliseconds(1500));
                string payload = JsonSerializer.Serialize(snap, CoopJson.Options);
                string? respLine = null;
                for (int attempt = 0; attempt < 2; attempt++)
                {
                    await EnsureInferenceConnectedLocked(timeoutCts.Token).ConfigureAwait(false);
                    if (_disposed || _inferWriter == null || _inferReader == null) return;
                    await _inferWriter.WriteLineAsync(payload.AsMemory(), timeoutCts.Token).ConfigureAwait(false);
                    respLine = await _inferReader.ReadLineAsync(timeoutCts.Token).ConfigureAwait(false);
                    if (!string.IsNullOrWhiteSpace(respLine)) break;
                    CloseInferenceLocked();
                }

                if (string.IsNullOrWhiteSpace(respLine))
                {
                    if (!_disposed)
                    {
                        var eofCmd = new CoopActionCmdMsg
                        {
                            CommandId = Interlocked.Increment(ref _cmdSeq),
                            StateSeq = snap.StateSeq,
                            TargetSlot = -1,
                            Phase = snap.Phase,
                            ActionKind = "error",
                            WinProb = 0.5f,
                            DisplayLabel = "AI server disconnected",
                            StatusText = "Empty response from inference server",
                        };
                        LatestDecision = eofCmd;
                        cmdToSend = eofCmd;
                    }
                }
                else
                {
                    var cmd = JsonSerializer.Deserialize<CoopActionCmdMsg>(respLine, CoopJson.Options);
                    if (cmd != null && !_disposed && Volatile.Read(ref _combatEpoch) == evalEpoch)
                    {
                        cmd.CommandId = Interlocked.Increment(ref _cmdSeq);
                        cmd.StateSeq = snap.StateSeq;
                        LatestDecision = cmd;

                        if (cmd.ActionKind == "error")
                        {
                            LogInferErrorRateLimited($"Inference returned error: {cmd.StatusText}");
                        }
                        cmdToSend = cmd;
                    }
                }
            }
        }
        catch (OperationCanceledException)
        {
            if (semHeld) CloseInferenceLocked();
            if (!_disposed)
            {
                var errCmd = new CoopActionCmdMsg
                {
                    CommandId = Interlocked.Increment(ref _cmdSeq),
                    StateSeq = snap.StateSeq,
                    TargetSlot = -1,
                    Phase = snap.Phase,
                    ActionKind = "error",
                    WinProb = 0.5f,
                    DisplayLabel = "AI server timeout",
                    StatusText = "Inference request timed out",
                };
                LatestDecision = errCmd;
                cmdToSend = errCmd;
            }
        }
        catch (Exception ex)
        {
            if (semHeld) CloseInferenceLocked();
            LogInferErrorRateLimited($"Inference connection error ({_cfg.InferenceHost}:{_cfg.InferencePort}): {ex.Message}");
            if (!_disposed)
            {
                var errCmd = new CoopActionCmdMsg
                {
                    CommandId = Interlocked.Increment(ref _cmdSeq),
                    StateSeq = snap.StateSeq,
                    TargetSlot = -1,
                    Phase = snap.Phase,
                    ActionKind = "error",
                    WinProb = 0.5f,
                    DisplayLabel = "AI server offline",
                    StatusText = ex.Message,
                };
                LatestDecision = errCmd;
                cmdToSend = errCmd;
            }
        }
        finally
        {
            if (semHeld) { try { _inferSem.Release(); } catch { } }
            _evalBusy = false;
        }

        // R2 L4 P1-2 FIX: Dispatch to Guest AFTER releasing _inferSem & _evalBusy so a stalled Guest NEVER freezes Host AI!
        // Never overwrite Guest's active macro/modal advice with a combat action_cmd!
        // Skip wasteful JSON serialization & outbound queueing in local AI Teammate mode (zero remote Guest!)
        if (cmdToSend != null && !suppressGuestCombatSend && !_disposed && !VirtualAiPeer.IsBotInActiveRun)
        {
            lock (_guestLock) { _sentWaitToGuest = false; }
            _ = SendToGuestAsync(cmdToSend);
        }
    }

    void LogInferErrorRateLimited(string msg)
    {
        long now = System.Environment.TickCount64;
        if (now - _lastInferErrMs >= 5000)
        {
            _lastInferErrMs = now;
            GD.PrintErr($"[Sts2CombatAI.Coop] {msg}");
        }
    }

    async Task SendToGuestAsync(CoopActionCmdMsg cmd)
    {
        if (_disposed) return;
        string line = JsonSerializer.Serialize(cmd, CoopJson.Options);
        bool semHeld = false;
        StreamWriter? w = null;
        TcpClient? gc = null;
        try
        {
            using var sendCts = CancellationTokenSource.CreateLinkedTokenSource(_cts?.Token ?? CancellationToken.None);
            sendCts.CancelAfter(TimeSpan.FromMilliseconds(500));
            await _writeSem.WaitAsync(sendCts.Token).ConfigureAwait(false);
            semHeld = true;
            // R3 L4 P2-1 FIX: Drop out-of-order commands so an older combat decision never overwrites a newer wait/decision!
            if (cmd.StateSeq > 0 && cmd.StateSeq < _lastDispatchedSeq) return;
            if (cmd.StateSeq > _lastDispatchedSeq) _lastDispatchedSeq = cmd.StateSeq;

            // Primary path: native STS2 Steam P2P / ENet channel (zero IP / zero firewall!)
            if (UseSts2Transport)
            {
                CoopSts2Transport.EnqueueHostToGuest(line);
            }

            lock (_guestLock)
            {
                w = _guestWriter;
                gc = _guestClient;
            }
            if (w == null) return;
            await w.WriteLineAsync(line.AsMemory(), sendCts.Token).ConfigureAwait(false);
        }
        catch
        {
            lock (_guestLock)
            {
                if (w != null && ReferenceEquals(_guestWriter, w)) _guestWriter = null;
                if (gc != null && ReferenceEquals(_guestClient, gc)) _guestClient = null;
            }
            try { gc?.Close(); } catch { }
        }
        finally
        {
            if (semHeld) { try { _writeSem.Release(); } catch { } }
        }
    }

    public void Dispose()
    {
        if (_disposed) return;
        _disposed = true;
        if (UseSts2Transport) CoopSts2Transport.RegisterHostHandler(null);
        try { _cts?.Cancel(); } catch { }
        try { _listener?.Stop(); } catch { }
        TcpClient? gc;
        lock (_guestLock)
        {
            gc = _guestClient;
            _guestClient = null;
            _guestWriter = null;
        }
        try { gc?.Close(); } catch { }
        // R2 L4 P1-6: Serialize inference teardown under _inferSem so Dispose never races QueryInferenceAndDispatchAsync!
        bool gotInfer = false;
        try
        {
            gotInfer = _inferSem.Wait(200);
            CloseInferenceLocked();
        }
        catch { }
        finally
        {
            if (gotInfer) { try { _inferSem.Release(); } catch { } }
        }
        try { _cts?.Dispose(); } catch { }
        _cts = null;
    }
}
