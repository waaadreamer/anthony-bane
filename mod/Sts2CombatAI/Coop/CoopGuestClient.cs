using System;
using System.IO;
using System.Net.Sockets;
using System.Text;
using System.Text.Json;
using System.Threading;
using System.Threading.Tasks;
using Godot;
using MegaCrit.Sts2.Core.Context;
using MegaCrit.Sts2.Core.Runs;

namespace Sts2CombatAI.Coop;

/// <summary>
/// Guest-side zero-model thin client for 2-Player Co-op AI.
/// Supports:
///   - Native STS2 P2P channel (`transport: "sts2"`, default): rides directly on STS2's active
///     Steam P2P / Valve SDR Relay (or ENet) connection -> ZERO IP, ZERO firewall, ZERO config!
///   - Optional direct TCP fallback (`transport: "tcp"`).
/// Never loads or executes any neural network locally.
/// </summary>
public sealed class CoopGuestClient : IDisposable
{
    readonly CoopConfig _cfg;
    readonly object _sendLock = new();
    readonly SemaphoreSlim _writeSem = new(1, 1);
    TcpClient? _client;
    StreamWriter? _writer;
    CancellationTokenSource? _cts;
    long _seq;
    long _lastCmdId;
    long _lastErrLogMs;
    long _lastSts2SentMs;
    string _lastSentJson = "";
    bool _sentOnce;
    volatile bool _disposed;

    bool UseSts2Transport => !string.Equals((_cfg.Transport ?? "sts2").Trim(), "tcp", StringComparison.OrdinalIgnoreCase);
    bool UseTcpTransport => string.Equals((_cfg.Transport ?? "sts2").Trim(), "tcp", StringComparison.OrdinalIgnoreCase)
                         || string.Equals((_cfg.Transport ?? "sts2").Trim(), "both", StringComparison.OrdinalIgnoreCase);

    public bool IsConnected
    {
        get
        {
            if (UseSts2Transport && CoopSts2Transport.IsGuestHostLinkAlive) return true;
            lock (_sendLock) { return _writer != null; }
        }
    }

    public CoopActionCmdMsg? LatestHostCommand { get; private set; }

    public CoopGuestClient(CoopConfig cfg)
    {
        _cfg = cfg;
    }

    public void Start()
    {
        if (_cts != null || _disposed) return;
        _cts = new CancellationTokenSource();
        if (UseSts2Transport)
        {
            CoopSts2Transport.RegisterGuestHandler(OnSts2HostMessage);
            GD.Print("[Sts2CombatAI.Coop] Guest thin client active on native STS2 P2P channel (zero IP/firewall).");
        }
        if (UseTcpTransport)
        {
            _ = Task.Run(() => ConnectionLoopAsync(_cts.Token));
            GD.Print($"[Sts2CombatAI.Coop] Guest TCP client targeting Host {_cfg.HostAddress}:{_cfg.Port}");
        }
    }

    void OnSts2HostMessage(ulong hostId, string json)
    {
        if (_disposed || string.IsNullOrWhiteSpace(json)) return;
        try
        {
            if (json.Contains("\"coop_hello\"", StringComparison.Ordinal))
            {
                // Force immediate guest_info reply only on first contact (never spam on repeated hellos).
                lock (_sendLock)
                {
                    if (!_sentOnce)
                    {
                        _lastSentJson = "";
                        _lastSts2SentMs = 0;
                    }
                }
                return;
            }
            var cmd = JsonSerializer.Deserialize<CoopActionCmdMsg>(json, CoopJson.Options);
            if (cmd != null)
            {
                if (cmd.CommandId > 0)
                {
                    long prev = Interlocked.Read(ref _lastCmdId);
                    if (cmd.CommandId < prev) return;
                    Interlocked.Exchange(ref _lastCmdId, cmd.CommandId);
                }
                LatestHostCommand = cmd.ActionKind == "wait" ? null : cmd;
            }
        }
        catch (Exception ex)
        {
            long now = System.Environment.TickCount64;
            if (now - _lastErrLogMs >= 5000)
            {
                _lastErrLogMs = now;
                GD.PrintErr($"[Sts2CombatAI.Coop] Guest recv parse err: {ex.Message}");
            }
        }
    }

    async Task ConnectionLoopAsync(CancellationToken ct)
    {
        while (!ct.IsCancellationRequested && !_disposed)
        {
            TcpClient? cli = null;
            NetworkStream? stream = null;
            StreamReader? reader = null;
            StreamWriter? writer = null;
            try
            {
                cli = new TcpClient { NoDelay = true };
                await cli.ConnectAsync(_cfg.HostAddress, _cfg.Port, ct).ConfigureAwait(false);
                GD.Print($"[Sts2CombatAI.Coop] Guest connected to Host {_cfg.HostAddress}:{_cfg.Port}");

                stream = cli.GetStream();
                reader = new StreamReader(stream, Encoding.UTF8);
                writer = new StreamWriter(stream, new UTF8Encoding(false)) { AutoFlush = true };
                lock (_sendLock)
                {
                    _client = cli;
                    _writer = writer;
                    _lastSentJson = "";
                    _sentOnce = false;
                }
                Interlocked.Exchange(ref _lastCmdId, 0);

                while (!ct.IsCancellationRequested)
                {
                    string? line = await reader.ReadLineAsync(ct).ConfigureAwait(false);
                    if (line == null) break;
                    if (string.IsNullOrWhiteSpace(line)) continue;
                    var cmd = JsonSerializer.Deserialize<CoopActionCmdMsg>(line, CoopJson.Options);
                    if (cmd != null)
                    {
                        if (cmd.CommandId > 0)
                        {
                            long prev = Interlocked.Read(ref _lastCmdId);
                            if (cmd.CommandId < prev) continue;
                            Interlocked.Exchange(ref _lastCmdId, cmd.CommandId);
                        }
                        LatestHostCommand = cmd.ActionKind == "wait" ? null : cmd;
                    }
                }
            }
            catch (OperationCanceledException)
            {
                break;
            }
            catch (Exception ex)
            {
                long now = System.Environment.TickCount64;
                if (now - _lastErrLogMs >= 5000)
                {
                    _lastErrLogMs = now;
                    GD.PrintErr($"[Sts2CombatAI.Coop] Guest reconnect ({_cfg.HostAddress}:{_cfg.Port}): {ex.Message}");
                }
            }
            finally
            {
                bool semHeld = false;
                try
                {
                    await _writeSem.WaitAsync().ConfigureAwait(false);
                    semHeld = true;
                    lock (_sendLock)
                    {
                        if (writer == null || ReferenceEquals(_writer, writer)) _writer = null;
                        if (ReferenceEquals(_client, cli)) _client = null;
                        _lastSentJson = "";
                    }
                    if (!UseSts2Transport || !CoopSts2Transport.IsGuestHostLinkAlive)
                        LatestHostCommand = null;
                }
                catch (ObjectDisposedException) { }
                finally
                {
                    if (semHeld) { try { _writeSem.Release(); } catch { } }
                }
                try { writer?.Dispose(); } catch { }
                try { reader?.Dispose(); } catch { }
                try { stream?.Dispose(); } catch { }
                try { cli?.Close(); } catch { }
            }
            try { await Task.Delay(1000, ct).ConfigureAwait(false); } catch { break; }
        }
    }

    public void TickOnMainThread()
    {
        if (_disposed) return;

        bool sts2Link = UseSts2Transport && CoopSts2Transport.IsGuestHostLinkAlive;
        StreamWriter? w;
        lock (_sendLock) { w = _writer; }
        if (!sts2Link && w == null) return;

        var rm = RunManager.Instance;
        var rs = rm?.DebugOnlyGetState();
        if (rs == null || rs.Players.Count != 2) return;

        var me = LocalContext.GetMe(rs);
        if (me == null) return;

        long seq = Interlocked.Increment(ref _seq);
        CoopGuestInfoMsg msg;
        try
        {
            msg = E2Ev3ModAdvisor.ExtractGuestScreenSnapshot(rs, me, seq);
        }
        catch (Exception ex)
        {
            long nowErr = System.Environment.TickCount64;
            if (nowErr - _lastErrLogMs >= 5000)
            {
                _lastErrLogMs = nowErr;
                GD.PrintErr($"[Sts2CombatAI.Coop] Guest snapshot err: {ex.Message}");
            }
            msg = new CoopGuestInfoMsg
            {
                PlayerNetId = me.NetId,
                StateSeq = seq,
                Phase = rs.CurrentRoom?.GetType().Name ?? "unknown",
                ScreenKind = "none",
                ReadyForCommand = true,
            };
        }

        string json = JsonSerializer.Serialize(msg, CoopJson.Options);
        var sb = new StringBuilder(128);
        sb.Append(msg.ScreenKind).Append('|').Append(msg.Phase).Append('|')
          .Append(msg.ModalMethod).Append('|').Append(msg.ModalPromptKey).Append('|')
          .Append(msg.CanSkip).Append('|').Append(msg.CanReroll).Append('|')
          .Append(msg.HasProceed).Append('|').Append(msg.DeckSelectPurpose).Append('|')
          .Append(msg.RemainingPicks).Append('|').Append(me.Creature?.CurrentHp ?? 0).Append('|')
          .Append(me.Gold).Append('|').Append(me.Deck?.Cards?.Count ?? 0);
        if (msg.Offers != null)
        {
            foreach (var o in msg.Offers)
                sb.Append(';').Append(o.Index).Append(':').Append(o.Kind).Append(':').Append(o.EntryKey).Append(':').Append(o.Id).Append(':').Append(o.Upgraded ? 1 : 0).Append(':').Append(o.EnchantId).Append(':').Append(o.Price);
        }
        string dedupKey = sb.ToString();
        long now = System.Environment.TickCount64;
        bool shouldSend;
        lock (_sendLock)
        {
            bool changed = dedupKey != _lastSentJson;
            bool keepaliveDue = sts2Link && (now - _lastSts2SentMs >= 3000);
            shouldSend = changed || keepaliveDue;
            if (shouldSend)
            {
                _lastSentJson = dedupKey;
                _sentOnce = true;
                if (sts2Link) _lastSts2SentMs = now;
            }
        }
        if (!shouldSend) return;

        if (sts2Link)
        {
            CoopSts2Transport.EnqueueGuestToHost(json);
        }

        if (w != null)
        {
            _ = Task.Run(async () =>
            {
                if (_disposed) return;
                bool semHeld = false;
                StreamWriter? curW = null;
                try
                {
                    using var sendCts = CancellationTokenSource.CreateLinkedTokenSource(_cts?.Token ?? CancellationToken.None);
                    sendCts.CancelAfter(TimeSpan.FromMilliseconds(500));
                    await _writeSem.WaitAsync(sendCts.Token).ConfigureAwait(false);
                    semHeld = true;
                    lock (_sendLock) { curW = _writer; }
                    if (curW == null) return;
                    await curW.WriteLineAsync(json.AsMemory(), sendCts.Token).ConfigureAwait(false);
                }
                catch
                {
                    lock (_sendLock)
                    {
                        if (curW != null && ReferenceEquals(_writer, curW)) _writer = null;
                        _lastSentJson = "";
                    }
                }
                finally
                {
                    if (semHeld) { try { _writeSem.Release(); } catch { } }
                }
            });
        }
    }

    public void Dispose()
    {
        if (_disposed) return;
        _disposed = true;
        if (UseSts2Transport) CoopSts2Transport.RegisterGuestHandler(null);
        try { _cts?.Cancel(); } catch { }
        TcpClient? c;
        lock (_sendLock)
        {
            c = _client;
            _client = null;
            _writer = null;
            _lastSentJson = "";
        }
        LatestHostCommand = null;
        try { c?.Close(); } catch { }
        try { _cts?.Dispose(); } catch { }
        _cts = null;
    }
}
