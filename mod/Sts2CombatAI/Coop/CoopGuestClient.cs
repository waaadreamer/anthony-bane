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
/// Guest-side thin TCP client for 2-Player Co-op AI.
/// Architecture (User Spec #4):
///   - Never loads or executes any neural network locally.
///   - Sends lightweight ~100B `CoopGuestInfoMsg` UI/modal heartbeats to Host Server.
///   - Receives centralized `CoopActionCmdMsg` decisions from Host Server for HUD display / execution.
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
    long _lastErrLogMs;
    string _lastSentJson = "";
    volatile bool _disposed;

    public bool IsConnected { get { lock (_sendLock) { return _writer != null; } } }
    public CoopActionCmdMsg? LatestHostCommand { get; private set; }

    public CoopGuestClient(CoopConfig cfg)
    {
        _cfg = cfg;
    }

    public void Start()
    {
        if (_cts != null || _disposed) return;
        _cts = new CancellationTokenSource();
        _ = Task.Run(() => ConnectionLoopAsync(_cts.Token));
        GD.Print($"[Sts2CombatAI.Coop] Guest client targeting Host {_cfg.HostAddress}:{_cfg.Port}");
    }

    async Task ConnectionLoopAsync(CancellationToken ct)
    {
        while (!ct.IsCancellationRequested && !_disposed)
        {
            // R2 L4 P0-2 FIX: Declare stream/reader/writer OUTSIDE `try` so they are disposed in `finally`
            // strictly AFTER acquiring _writeSem and nulling _writer (preventing concurrent disposal during write)!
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
                }

                while (!ct.IsCancellationRequested)
                {
                    string? line = await reader.ReadLineAsync(ct).ConfigureAwait(false);
                    if (line == null) break;
                    if (string.IsNullOrWhiteSpace(line)) continue;
                    var cmd = JsonSerializer.Deserialize<CoopActionCmdMsg>(line, CoopJson.Options);
                    if (cmd != null)
                    {
                        // Clear HUD cleanly on Host "wait" command (enemy turn / macro phases)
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
                // Synchronize teardown with _writeSem BEFORE disposing writer/stream, and clear stale LatestHostCommand!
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
        StreamWriter? w;
        lock (_sendLock) { w = _writer; }
        if (w == null) return;

        var rm = RunManager.Instance;
        var rs = rm?.DebugOnlyGetState();
        if (rs == null || rs.Players.Count != 2) return;

        var me = LocalContext.GetMe(rs);
        var sel = E2Ev3ScreenHooks.CurrentSelect;
        var msg = new CoopGuestInfoMsg
        {
            PlayerNetId = me?.NetId ?? 0,
            StateSeq = Interlocked.Increment(ref _seq),
            Phase = sel != null ? "modal_select" : (rs.CurrentRoom?.GetType().Name ?? "unknown"),
            ModalMethod = sel?.Method,
            ModalPromptKey = sel?.PromptKey,
            ModalCancelable = sel?.Cancelable ?? false,
            ReadyForCommand = true,
        };

        string json = JsonSerializer.Serialize(msg, CoopJson.Options);
        string dedupKey = $"{msg.Phase}|{msg.ModalMethod}|{msg.ModalPromptKey}|{msg.ModalCancelable}";
        lock (_sendLock)
        {
            if (dedupKey == _lastSentJson) return;
            _lastSentJson = dedupKey;
        }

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

    public void Dispose()
    {
        if (_disposed) return;
        _disposed = true;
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
