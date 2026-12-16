using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Reflection;
using System.Text;
using Godot;
using HarmonyLib;
using MegaCrit.Sts2.Core.Multiplayer;
using MegaCrit.Sts2.Core.Multiplayer.Transport;
using MegaCrit.Sts2.Core.Runs;

namespace Sts2CombatAI.Coop;

/// <summary>
/// Zero-config, zero-IP, zero-firewall native STS2 P2P transport!
/// Piggybacks directly on STS2's active Steam P2P / Valve SDR Relay (or ENet LAN) connection
/// via `NetHost.SendMessageToClient` / `NetClient.SendMessageToHost`, and intercepts our unique
/// 8-byte magic header (`\xFF S2AI2P \x01`) in `OnPacketReceived` BEFORE `NetMessageBus`.
///
/// Vanilla-peer safety:
///   - Host checks `PeerVersionInfo.otherMods` / `gameplayAffectingMods` for `Sts2CombatAI`
///     before sending a single byte, so vanilla friends without this MOD NEVER receive custom packets.
///   - Guest waits for Host's `coop_hello` / `action_cmd` before sending `guest_info` back,
///     so vanilla Hosts NEVER receive custom packets either.
/// </summary>
public static class CoopSts2Transport
{
    // MagicV2 frames packets as [8B MagicV2][4B big-endian uint32 payloadLen][UTF-8 JSON],
    // making decoding 100% immune to trailing bytes appended by other mods (e.g. RitsuLib's 36-byte trailer!).
    static readonly byte[] MagicV2 = { 0xFF, (byte)'S', (byte)'2', (byte)'A', (byte)'I', (byte)'2', (byte)'P', 0x02 };
    static readonly byte[] MagicV1 = { 0xFF, (byte)'S', (byte)'2', (byte)'A', (byte)'I', (byte)'2', (byte)'P', 0x01 };
    const string HelloPayload = "{\"type\":\"coop_hello\"}";

    static bool _hooksInstalled;
    static readonly ConcurrentQueue<string> _hostOutQueue = new();
    static readonly ConcurrentQueue<string> _guestOutQueue = new();
    static readonly ConcurrentDictionary<ulong, byte> _confirmedGuestPeers = new();
    static readonly ConcurrentDictionary<ulong, byte> _loggedPeers = new();

    static Action<ulong, string>? _onHostRecv;
    static Action<ulong, string>? _onGuestRecv;
    static long _lastHelloMs;
    static long _lastGuestActivityMs;
    static long _lastHostActivityMs;
    static volatile bool _hostVerifiedGuestMod;
    static volatile bool _guestReceivedFromHost;

    public static bool IsInstalled => _hooksInstalled;
    public static bool IsHostGuestLinkAlive =>
        _hostVerifiedGuestMod && (System.Environment.TickCount64 - _lastGuestActivityMs) < 15000;
    public static bool IsGuestHostLinkAlive =>
        _guestReceivedFromHost && (System.Environment.TickCount64 - _lastHostActivityMs) < 15000;

    public static void InstallHooks(Harmony harmony)
    {
        if (_hooksInstalled || harmony == null) return;
        try
        {
            var bf = BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance;
            var hostRecv = typeof(NetHostGameService).GetMethod("OnPacketReceived", bf);
            var clientRecv = typeof(NetClientGameService).GetMethod("OnPacketReceived", bf);
            var hostPre = typeof(CoopSts2Transport).GetMethod(nameof(HostOnPacketReceivedPrefix), BindingFlags.Static | BindingFlags.NonPublic);
            var clientPre = typeof(CoopSts2Transport).GetMethod(nameof(ClientOnPacketReceivedPrefix), BindingFlags.Static | BindingFlags.NonPublic);

            int patched = 0;
            if (hostRecv != null && hostPre != null)
            {
                harmony.Patch(hostRecv, prefix: new HarmonyMethod(hostPre));
                patched++;
            }
            if (clientRecv != null && clientPre != null)
            {
                harmony.Patch(clientRecv, prefix: new HarmonyMethod(clientPre));
                patched++;
            }
            _hooksInstalled = patched == 2;
            GD.Print($"[Sts2CombatAI.Coop] Native STS2 P2P transport hooks installed ({patched}/2).");
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Coop] Failed to install STS2 P2P hooks: {ex.Message}");
        }
    }

    public static void RegisterHostHandler(Action<ulong, string>? handler)
    {
        _onHostRecv = handler;
        if (handler == null)
        {
            while (_hostOutQueue.TryDequeue(out _)) { }
            _confirmedGuestPeers.Clear();
            _loggedPeers.Clear();
            _hostVerifiedGuestMod = false;
            _lastGuestActivityMs = 0;
            _lastHelloMs = 0;
        }
    }

    public static void RegisterGuestHandler(Action<ulong, string>? handler)
    {
        _onGuestRecv = handler;
        if (handler == null)
        {
            while (_guestOutQueue.TryDequeue(out _)) { }
            _guestReceivedFromHost = false;
            _lastHostActivityMs = 0;
        }
    }

    public static void EnqueueHostToGuest(string json)
    {
        if (string.IsNullOrEmpty(json)) return;
        // Keep queue bounded so stale commands never pile up
        while (_hostOutQueue.Count >= 8) _hostOutQueue.TryDequeue(out _);
        _hostOutQueue.Enqueue(json);
    }

    public static void EnqueueGuestToHost(string json)
    {
        if (string.IsNullOrEmpty(json)) return;
        while (_guestOutQueue.Count >= 4) _guestOutQueue.TryDequeue(out _);
        _guestOutQueue.Enqueue(json);
    }

    /// <summary>
    /// Must be called on Godot main thread (e.g. AdvisorOverlay._Process / CoopCoordinator.Tick).
    /// Handles safe peer-mod detection, Host hello pings, and flushing outbound JSON packets
    /// over STS2's active Steam P2P / ENet transport!
    /// </summary>
    public static void FlushOnMainThread()
    {
        if (!_hooksInstalled) return;
        var netSvc = RunManager.Instance?.NetService;
        if (netSvc == null || !netSvc.IsConnected) return;

        if (netSvc is NetHostGameService hostSvc)
        {
            FlushHost(hostSvc);
        }
        else if (netSvc is NetClientGameService clientSvc)
        {
            FlushGuest(clientSvc);
        }
    }

    static bool PeerHasCoopMod(NetHostGameService hostSvc, ulong peerId)
    {
        if (_confirmedGuestPeers.ContainsKey(peerId)) return true;
        try
        {
            var vi = hostSvc.GetVersionInfoForPeer(peerId);
            if (vi.HasValue)
            {
                bool found = HasModInList(vi.Value.otherMods) || HasModInList(vi.Value.gameplayAffectingMods);
                if (_loggedPeers.TryAdd(peerId, 1))
                {
                    string mods = string.Join(", ", vi.Value.otherMods ?? new List<string>());
                    GD.Print($"[Sts2CombatAI.Coop] STS2 peer {peerId} mods=[{mods}] -> hasCoopMod={found}");
                }
                if (found)
                {
                    _confirmedGuestPeers.TryAdd(peerId, 1);
                    _hostVerifiedGuestMod = true;
                    return true;
                }
                return false;
            }
        }
        catch { }
        return false;
    }

    static bool HasModInList(List<string>? list)
    {
        if (list == null) return false;
        foreach (var item in list)
        {
            if (string.IsNullOrEmpty(item)) continue;
            if (item.Contains("Sts2CombatAI", StringComparison.OrdinalIgnoreCase) ||
                item.Contains("Anthony's Bane", StringComparison.OrdinalIgnoreCase))
                return true;
        }
        return false;
    }

    static void FlushHost(NetHostGameService hostSvc)
    {
        var netHost = hostSvc.NetHost;
        if (netHost == null || !netHost.IsConnected) return;

        var peers = netHost.ConnectedPeerIds;
        if (peers == null) return;

        ulong targetPeer = 0;
        foreach (ulong pid in peers)
        {
            if (pid == hostSvc.NetId || VirtualAiPeer.IsBotId(pid)) continue;
            if (PeerHasCoopMod(hostSvc, pid))
            {
                targetPeer = pid;
                break;
            }
        }
        if (targetPeer == 0)
        {
            // Drain queue so stale messages don't accumulate when playing with vanilla friend
            while (_hostOutQueue.TryDequeue(out _)) { }
            return;
        }

        // Send periodic lightweight hello/keepalive so Guest confirms Host has Sts2CombatAI
        // and keeps link indicator green even during macro/enemy turns!
        long now = System.Environment.TickCount64;
        if (now - _lastHelloMs >= 1500)
        {
            _lastHelloMs = now;
            SendRawToClient(netHost, targetPeer, HelloPayload);
        }

        while (_hostOutQueue.TryDequeue(out string? json))
        {
            if (!string.IsNullOrEmpty(json))
                SendRawToClient(netHost, targetPeer, json);
        }
    }

    static void FlushGuest(NetClientGameService clientSvc)
    {
        var netClient = clientSvc.NetClient;
        if (netClient == null || !netClient.IsConnected) return;

        // Only send back AFTER Host has greeted us over STS2 channel (100% vanilla-Host safe!)
        if (!_guestReceivedFromHost)
        {
            while (_guestOutQueue.TryDequeue(out _)) { }
            return;
        }

        while (_guestOutQueue.TryDequeue(out string? json))
        {
            if (!string.IsNullOrEmpty(json))
                SendRawToHost(netClient, json);
        }
    }

    static byte[] EncodePacket(string json)
    {
        int jsonLen = Encoding.UTF8.GetByteCount(json);
        var buf = new byte[MagicV2.Length + 4 + jsonLen];
        Buffer.BlockCopy(MagicV2, 0, buf, 0, MagicV2.Length);
        uint ulen = (uint)jsonLen;
        buf[8] = (byte)(ulen >> 24);
        buf[9] = (byte)(ulen >> 16);
        buf[10] = (byte)(ulen >> 8);
        buf[11] = (byte)(ulen & 0xFF);
        Encoding.UTF8.GetBytes(json, 0, json.Length, buf, MagicV2.Length + 4);
        return buf;
    }

    static void SendRawToClient(NetHost netHost, ulong peerId, string json)
    {
        try
        {
            byte[] pkt = EncodePacket(json);
            netHost.SendMessageToClient(peerId, pkt, pkt.Length, NetTransferMode.Reliable, 0);
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Coop] STS2 SendMessageToClient err: {ex.Message}");
        }
    }

    static void SendRawToHost(NetClient netClient, string json)
    {
        try
        {
            byte[] pkt = EncodePacket(json);
            netClient.SendMessageToHost(pkt, pkt.Length, NetTransferMode.Reliable, 0);
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Coop] STS2 SendMessageToHost err: {ex.Message}");
        }
    }

    static int MatchMagicVersion(byte[]? bytes)
    {
        if (bytes == null || bytes.Length <= 8) return 0;
        for (int i = 0; i < 7; i++)
            if (bytes[i] != MagicV2[i]) return 0;
        if (bytes[7] == MagicV2[7]) return 2;
        if (bytes[7] == MagicV1[7]) return 1;
        return 0;
    }

    static bool TryDecodePacket(byte[] bytes, int ver, out string json)
    {
        json = "";
        if (ver == 2)
        {
            if (bytes.Length < 12) return false;
            int len = (bytes[8] << 24) | (bytes[9] << 16) | (bytes[10] << 8) | bytes[11];
            if (len <= 0 || 12 + len > bytes.Length) return false;
            json = Encoding.UTF8.GetString(bytes, 12, len);
            return true;
        }
        if (ver == 1)
        {
            // Backwards compatibility with V1 peers even when RitsuLib appends a 36-byte binary trailer:
            // slice cleanly at the last JSON closing brace '}'!
            int endIdx = -1;
            for (int i = bytes.Length - 1; i >= 8; i--)
            {
                if (bytes[i] == (byte)'}') { endIdx = i; break; }
            }
            if (endIdx < 8) return false;
            json = Encoding.UTF8.GetString(bytes, 8, endIdx - 8 + 1);
            return true;
        }
        return false;
    }

    static bool HostOnPacketReceivedPrefix(ulong senderId, byte[] packetBytes)
    {
        int ver = MatchMagicVersion(packetBytes);
        if (ver == 0) return true;
        try
        {
            if (!TryDecodePacket(packetBytes, ver, out string json))
            {
                GD.PrintErr($"[Sts2CombatAI.Coop] STS2 Host recv truncated/corrupt v{ver} packet (len={packetBytes?.Length ?? 0})");
                return false;
            }
            _confirmedGuestPeers.TryAdd(senderId, 1);
            _hostVerifiedGuestMod = true;
            _lastGuestActivityMs = System.Environment.TickCount64;
            _onHostRecv?.Invoke(senderId, json);
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Coop] STS2 Host recv err: {ex.Message}");
        }
        return false; // Swallow completely before STS2 NetMessageBus!
    }

    static bool ClientOnPacketReceivedPrefix(ulong senderId, byte[] packetBytes)
    {
        int ver = MatchMagicVersion(packetBytes);
        if (ver == 0) return true;
        try
        {
            if (!TryDecodePacket(packetBytes, ver, out string json))
            {
                GD.PrintErr($"[Sts2CombatAI.Coop] STS2 Client recv truncated/corrupt v{ver} packet (len={packetBytes?.Length ?? 0})");
                return false;
            }
            bool firstContact = !_guestReceivedFromHost;
            _guestReceivedFromHost = true;
            _lastHostActivityMs = System.Environment.TickCount64;
            if (firstContact)
                GD.Print($"[Sts2CombatAI.Coop] Guest linked to Host {senderId} via native STS2 P2P channel (v{ver})!");
            _onGuestRecv?.Invoke(senderId, json);
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Coop] STS2 Client recv err: {ex.Message}");
        }
        return false; // Swallow completely before STS2 NetMessageBus!
    }
}
