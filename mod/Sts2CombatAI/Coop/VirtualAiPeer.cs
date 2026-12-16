using System;
using System.Collections.Generic;
using System.Linq;
using System.Reflection;
using System.Threading.Tasks;
using Godot;
using HarmonyLib;
using MegaCrit.Sts2.Core.Entities.Actions;
using MegaCrit.Sts2.Core.Entities.Merchant;
using MegaCrit.Sts2.Core.Entities.Multiplayer;
using MegaCrit.Sts2.Core.Entities.Players;
using MegaCrit.Sts2.Core.Events.Custom.CrystalSphereEvent;
using MegaCrit.Sts2.Core.GameActions;
using MegaCrit.Sts2.Core.GameActions.Multiplayer;
using MegaCrit.Sts2.Core.Models;
using MegaCrit.Sts2.Core.Multiplayer;
using MegaCrit.Sts2.Core.Multiplayer.Game;
using MegaCrit.Sts2.Core.Multiplayer.Game.Lobby;
using MegaCrit.Sts2.Core.Multiplayer.Messages.Game;
using MegaCrit.Sts2.Core.Multiplayer.Messages.Game.Sync;
using MegaCrit.Sts2.Core.Multiplayer.Messages.Lobby;
using MegaCrit.Sts2.Core.Multiplayer.Quality;
using MegaCrit.Sts2.Core.Multiplayer.Serialization;
using MegaCrit.Sts2.Core.Multiplayer.Transport;
using MegaCrit.Sts2.Core.Multiplayer.Transport.ENet;
using MegaCrit.Sts2.Core.Multiplayer.Transport.Steam;
using MegaCrit.Sts2.Core.Nodes.Screens.CharacterSelect;
using MegaCrit.Sts2.Core.Platform;
using MegaCrit.Sts2.Core.Rewards;
using MegaCrit.Sts2.Core.Runs;
using MegaCrit.Sts2.Core.Saves;
using MegaCrit.Sts2.Core.Saves.Runs;
using MegaCrit.Sts2.Core.Unlocks;

namespace Sts2CombatAI.Coop;

/// <summary>
/// Virtual in-memory AI Teammate peer injected directly into STS2's native Multiplayer Host
/// (`NetHostGameService`). Allows solo players to host a genuine 2-player co-op session where
/// the second player is driven locally by our 2P STSN neural engine with 100% native animations,
/// card VFX, Mend campfire heals, map/treasure/event voting, and zero network desyncs.
///
/// Completely inert in singleplayer and in real 2-player human co-op sessions!
/// </summary>
public static class VirtualAiPeer
{
    // Unique deterministic synthetic NetId (never collides with SteamID64 or ENet host id 1).
    public const ulong BotNetId = 0x5354533241490001UL;

    static bool _hooksInstalled;
    static readonly System.Random _rng = new();

    // Re-entrancy trampoline for NetMessageBus.SendMessageToAllHandlers (which reuses a single _cachedPairList!).
    static int _injectDepth;
    static readonly Queue<(NetHostGameService Svc, INetMessage Msg)> _injectQueue = new();

    static readonly FieldInfo? FMessageBus =
        typeof(NetHostGameService).GetField("_messageBus", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? FNetHostHandler =
        typeof(NetHost).GetField("_handler", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? FHookPausedTcs =
        typeof(HookPlayerChoiceContext).GetField("_pausedCompletionSource", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? FLoadScreenLobby =
        typeof(NMultiplayerLoadGameScreen).GetField("_runLobby", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? FStartLobbyBeginning =
        typeof(StartRunLobby).GetField("_isBeginningRun", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? FCsRevealed =
        typeof(CrystalSphereMinigame).GetField("_revealed", BindingFlags.Instance | BindingFlags.NonPublic);

    public static bool IsBotId(ulong netId) => netId == BotNetId;

    public static bool IsBotInRun(IRunState? rs)
    {
        if (rs?.Players == null) return false;
        for (int i = 0; i < rs.Players.Count; i++)
            if (rs.Players[i].NetId == BotNetId) return true;
        return false;
    }

    public static bool IsBotInActiveRun => IsBotInRun(RunManager.Instance?.DebugOnlyGetState());

    public static Player? GetBotPlayer(IRunState? rs)
    {
        if (rs?.Players == null) return null;
        for (int i = 0; i < rs.Players.Count; i++)
            if (rs.Players[i].NetId == BotNetId) return rs.Players[i];
        return null;
    }

    public static Player? GetHostPlayer(IRunState? rs)
    {
        if (rs?.Players == null) return null;
        for (int i = 0; i < rs.Players.Count; i++)
            if (rs.Players[i].NetId != BotNetId) return rs.Players[i];
        return null;
    }

    public static int GetBotSlot(IRunState? rs)
    {
        if (rs?.Players == null) return -1;
        for (int i = 0; i < rs.Players.Count; i++)
            if (rs.Players[i].NetId == BotNetId) return i;
        return -1;
    }

    public static bool IsBotInLobby(StartRunLobby? lobby)
    {
        if (lobby?.Players == null) return false;
        for (int i = 0; i < lobby.Players.Count; i++)
            if (lobby.Players[i].id == BotNetId) return true;
        return false;
    }

    public static StartRunLobbyPlayer? GetBotLobbyPlayer(StartRunLobby? lobby)
    {
        if (lobby?.Players == null) return null;
        for (int i = 0; i < lobby.Players.Count; i++)
            if (lobby.Players[i].id == BotNetId) return lobby.Players[i];
        return null;
    }

    public static bool IsLobbyBeginningRun(StartRunLobby? lobby)
    {
        if (lobby == null) return false;
        try
        {
            if (FStartLobbyBeginning?.GetValue(lobby) is bool b && b) return true;
            if (lobby.IsAboutToBeginGame()) return true;
        }
        catch { }
        return false;
    }

    public static RunLocation GetCurrentRunLocation()
    {
        try
        {
            var rm = RunManager.Instance;
            if (rm?.RunLocationTargetedBuffer != null)
                return rm.RunLocationTargetedBuffer.CurrentLocation;
            var rs = rm?.DebugOnlyGetState();
            if (rs != null) return rs.RunLocation;
        }
        catch { }
        return default;
    }

    public static void ResetRunTracking()
    {
        _injectQueue.Clear();
    }

    /// <summary>
    /// Injects a standard INetMessage into the Host's NetMessageBus as if received from BotNetId.
    /// Uses a re-entrancy trampoline because `NetMessageBus.SendMessageToAllHandlers` reuses a single
    /// `_cachedPairList` across calls and would throw `Collection was modified` on nested dispatch.
    /// Must be called on the Godot main thread.
    /// </summary>
    public static bool InjectFromBot<T>(NetHostGameService? hostSvc, T message) where T : INetMessage
    {
        if (hostSvc == null || !hostSvc.IsConnected) return false;

        if (_injectDepth > 0)
        {
            _injectQueue.Enqueue((hostSvc, message));
            return true;
        }

        _injectDepth++;
        try
        {
            var bus = FMessageBus?.GetValue(hostSvc) as NetMessageBus;
            if (bus == null) return false;
            bus.SendMessageToAllHandlers(message, BotNetId);

            // Drain any nested messages queued during synchronous handler execution
            int safety = 0;
            while (_injectQueue.Count > 0 && safety++ < 64)
            {
                var (nextSvc, nextMsg) = _injectQueue.Dequeue();
                if (nextSvc == null || !nextSvc.IsConnected) continue;
                var nextBus = FMessageBus?.GetValue(nextSvc) as NetMessageBus;
                if (nextBus == null) continue;
                try
                {
                    nextBus.SendMessageToAllHandlers(nextMsg, BotNetId);
                }
                catch (Exception innerEx)
                {
                    GD.PrintErr($"[Sts2CombatAI.Bot] Queued InjectFromBot<{nextMsg.GetType().Name}> failed: {innerEx}");
                }
            }
            return true;
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Bot] InjectFromBot<{typeof(T).Name}> failed: {ex}");
            return false;
        }
        finally
        {
            _injectDepth--;
        }
    }

    public static bool InjectFromBotActive<T>(T message) where T : INetMessage
    {
        if (RunManager.Instance?.NetService is NetHostGameService hostSvc)
            return InjectFromBot(hostSvc, message);
        return false;
    }

    /// <summary>
    /// Enqueues any GameAction owned by BotNetId through the native ActionQueueSynchronizer host path.
    /// </summary>
    public static bool EnqueueBotAction(GameAction action)
    {
        if (RunManager.Instance?.NetService is not NetHostGameService hostSvc) return false;
        try
        {
            var msg = new RequestEnqueueActionMessage
            {
                action = action.ToNetAction(),
                location = GetCurrentRunLocation(),
            };
            return InjectFromBot(hostSvc, msg);
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Bot] EnqueueBotAction({action}) failed: {ex}");
            return false;
        }
    }

    public static CharacterModel ResolveCharacterModel(string? preferredKey)
    {
        var allChars = ModelDb.AllCharacters.ToList();
        if (allChars.Count == 0)
            throw new InvalidOperationException("ModelDb.AllCharacters is empty!");

        string key = (preferredKey ?? "RANDOM").Trim().ToUpperInvariant();
        if (key != "RANDOM" && key != "")
        {
            foreach (var ch in allChars)
            {
                string entry = (ch.Id?.Entry ?? "").ToUpperInvariant();
                if (entry == key || entry.Contains(key))
                    return ch;
            }
        }
        return allChars[_rng.Next(allChars.Count)];
    }

    /// <summary>
    /// Invites the virtual AI Teammate into a native Multiplayer Host StartRunLobby.
    /// </summary>
    public static bool InviteToStartLobby(StartRunLobby lobby, string? preferredCharKey = null)
    {
        if (lobby == null || IsLobbyBeginningRun(lobby)) return false;
        if (lobby.NetService is not NetHostGameService hostSvc || !hostSvc.IsConnected) return false;
        if (IsBotInLobby(lobby)) return true;

        try
        {
            // Ensure local 1P + 2P neural weights are loaded (even if coop_config.json previously had Role="guest"!)
            ModEntry.EnsureHostModelsLoaded();

            // Only allow 2P co-op (Host + AI) matching our 2P STSN model
            if (lobby.Players.Count >= 2)
            {
                GD.Print("[Sts2CombatAI.Bot] Lobby already has >= 2 players; skipping AI invite.");
                return false;
            }

            // Close Steam lobby to private so friends don't accidentally join and create an unsupported 3P lobby
            try { hostSvc.NetHost?.SetHostIsClosed(true); } catch { }

            // 1. Register virtual peer on HostGameService (mirrors completed handshake)
            if (!hostSvc.ConnectedPeers.Any(p => p.peerId == BotNetId))
                hostSvc.HandshakeSucceeded(BotNetId, hostSvc.LocalVersion);

            // 2. Send ClientLobbyJoinRequestMessage mirroring Host's unlocks & max ascension
            var progress = SaveManager.Instance?.Progress;
            SerializableUnlockState unlockState = progress != null
                ? new UnlockState(progress).ToSerializable()
                : new SerializableUnlockState();
            int maxStdAsc = progress?.MaxMultiplayerAscension ?? 10;
            int maxBlitzAsc = progress?.MaxBlitzAscension ?? 10;

            InjectFromBot(hostSvc, new ClientLobbyJoinRequestMessage
            {
                unlockState = unlockState,
                maxStandardAscension = maxStdAsc,
                maxBlitzAscension = maxBlitzAsc,
            });

            // 3. Pick character (default random from all 6 characters) and ready up
            var chosenChar = ResolveCharacterModel(preferredCharKey ?? CoopCoordinator.Config.AiCharacter);
            InjectFromBot(hostSvc, new LobbyPlayerChangedCharacterMessage
            {
                character = chosenChar,
                isRotatingDread = false,
            });
            InjectFromBot(hostSvc, new LobbyPlayerSetReadyMessage
            {
                ready = true,
            });

            GD.Print($"[Sts2CombatAI.Bot] Invited AI Teammate to StartRunLobby as {chosenChar.Id?.Entry ?? "?"}.");
            return true;
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Bot] InviteToStartLobby failed: {ex}");
            return false;
        }
    }

    public static bool ChangeLobbyCharacter(StartRunLobby lobby, string? preferredCharKey)
    {
        if (lobby == null || !IsBotInLobby(lobby) || IsLobbyBeginningRun(lobby)) return false;
        if (lobby.NetService is not NetHostGameService hostSvc) return false;
        try
        {
            var chosenChar = ResolveCharacterModel(preferredCharKey);
            InjectFromBot(hostSvc, new LobbyPlayerChangedCharacterMessage
            {
                character = chosenChar,
                isRotatingDread = false,
            });
            InjectFromBot(hostSvc, new LobbyPlayerSetReadyMessage { ready = true });
            GD.Print($"[Sts2CombatAI.Bot] Switched AI Teammate lobby character to {chosenChar.Id?.Entry ?? "?"}.");
            return true;
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Bot] ChangeLobbyCharacter failed: {ex}");
            return false;
        }
    }

    public static void RemoveFromStartLobby(StartRunLobby lobby)
    {
        if (lobby == null || IsLobbyBeginningRun(lobby)) return;
        if (lobby.NetService is not NetHostGameService hostSvc) return;
        try
        {
            if (hostSvc.ConnectedPeers.Any(p => p.peerId == BotNetId))
            {
                hostSvc.OnPeerDisconnected(BotNetId, new NetErrorInfo(NetError.Quit, selfInitiated: false));
                try { hostSvc.NetHost?.SetHostIsClosed(false); } catch { }
                GD.Print("[Sts2CombatAI.Bot] Removed AI Teammate from StartRunLobby.");
            }
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Bot] RemoveFromStartLobby failed: {ex}");
        }
    }

    public static void AutoRejoinLoadLobby(LoadRunLobby lobby)
    {
        if (lobby == null) return;
        if (lobby.NetService is not NetHostGameService hostSvc || !hostSvc.IsConnected) return;
        try
        {
            if (lobby.Run?.Players == null || !lobby.Run.Players.Any(p => p.NetId == BotNetId))
                return;
            if (lobby.Players.Any(p => p.id == BotNetId))
                return;

            ModEntry.EnsureHostModelsLoaded();
            try { hostSvc.NetHost?.SetHostIsClosed(true); } catch { }

            if (!hostSvc.ConnectedPeers.Any(p => p.peerId == BotNetId))
                hostSvc.HandshakeSucceeded(BotNetId, hostSvc.LocalVersion);

            InjectFromBot(hostSvc, default(ClientLoadJoinRequestMessage));
            InjectFromBot(hostSvc, new LobbyPlayerSetReadyMessage { ready = true });
            GD.Print("[Sts2CombatAI.Bot] Auto-rejoined AI Teammate into LoadRunLobby (save/resume).");
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Bot] AutoRejoinLoadLobby failed: {ex}");
        }
    }

    // ==================== Harmony Hook Installation ====================

    public static void InstallHooks(Harmony harmony)
    {
        if (_hooksInstalled || harmony == null) return;
        _hooksInstalled = true;
        var bfAll = BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance | BindingFlags.Static;
        var bfInst = BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance;
        var bfStat = BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Static;
        HarmonyMethod H(string name) => new(typeof(VirtualAiPeer).GetMethod(name, bfStat)!);

        try
        {
            // 1. Custom display name for BotNetId (avoids Steam name lookup crash/blank)
            var getNameRaw = typeof(PlatformUtil).GetMethod(nameof(PlatformUtil.GetPlayerNameRaw), bfStat);
            if (getNameRaw != null)
                harmony.Patch(getNameRaw, prefix: H(nameof(GetPlayerNameRawPrefix)));

            // 2. Swallow raw Steam/ENet outbound traffic & handle clean virtual disconnect for BotNetId
            foreach (var hostType in new[] { typeof(SteamHost), typeof(ENetHost) })
            {
                var sendM = hostType.GetMethod("SendMessageToClient", bfInst);
                if (sendM != null)
                    harmony.Patch(sendM, prefix: H(nameof(TransportSendToClientPrefix)));

                var discM = hostType.GetMethod("DisconnectClient", bfInst);
                if (discM != null)
                    harmony.Patch(discM, prefix: H(nameof(TransportDisconnectClientPrefix)));
            }

            // 3. Skip heartbeat quality tracking for virtual peer (zero overhead, no fake packet loss icon)
            var qtConn = typeof(NetQualityTracker).GetMethod("OnPeerConnected", bfInst);
            if (qtConn != null)
                harmony.Patch(qtConn, prefix: H(nameof(QualityTrackerOnPeerConnectedPrefix)));

            // 4. CombatStateSynchronizer.StartSync -> reply immediately with Bot's SyncPlayerDataMessage (respecting IsDisabled!)
            var startSync = typeof(CombatStateSynchronizer).GetMethod(nameof(CombatStateSynchronizer.StartSync), bfInst);
            if (startSync != null)
                harmony.Patch(startSync, postfix: H(nameof(CombatStartSyncPostfix)));

            // 5. ActionQueueSynchronizer.RequestEnqueue -> mirror ReadyToBeginEnemyTurnAction & defer VoteToMoveToNextActAction
            var reqEnq = typeof(ActionQueueSynchronizer).GetMethod(nameof(ActionQueueSynchronizer.RequestEnqueue), bfInst);
            if (reqEnq != null)
                harmony.Patch(reqEnq, postfix: H(nameof(ActionQueueRequestEnqueuePostfix)));

            // 6. Bot-owned mid-action / hook choices must auto-enqueue & auto-resume on Host
            var gaEnd = typeof(GameActionPlayerChoiceContext).GetMethod(nameof(GameActionPlayerChoiceContext.SignalPlayerChoiceEnded), bfInst);
            if (gaEnd != null)
                harmony.Patch(gaEnd, prefix: H(nameof(GameActionChoiceEndedPrefix)));

            var hkBegin = typeof(HookPlayerChoiceContext).GetMethod(nameof(HookPlayerChoiceContext.SignalPlayerChoiceBegun), bfInst);
            if (hkBegin != null)
                harmony.Patch(hkBegin, postfix: H(nameof(HookChoiceBegunPostfix)));

            var hkEnd = typeof(HookPlayerChoiceContext).GetMethod(nameof(HookPlayerChoiceContext.SignalPlayerChoiceEnded), bfInst);
            if (hkEnd != null)
                harmony.Patch(hkEnd, prefix: H(nameof(HookChoiceEndedPrefix)));

            // 7. Synchronized room exits, treasure chest gold, CrystalSphere, and in-flight async tracking for Bot
            var trRewards = typeof(OneOffSynchronizer).GetMethod(nameof(OneOffSynchronizer.DoLocalTreasureRoomRewards), bfInst);
            if (trRewards != null)
                harmony.Patch(trRewards, postfix: H(nameof(TreasureChestOpenedPostfix)));

            var merchExit = typeof(MerchantSynchronizer).GetMethod(nameof(MerchantSynchronizer.BeforeLocalMerchantExited), bfInst);
            if (merchExit != null)
                harmony.Patch(merchExit, postfix: H(nameof(MerchantExitedPostfix)));

            var restExit = typeof(RestSiteSynchronizer).GetMethod(nameof(RestSiteSynchronizer.BeforeLocalRestSiteExited), bfInst);
            if (restExit != null)
                harmony.Patch(restExit, postfix: H(nameof(RestSiteExitedPostfix)));

            var rwLeave = typeof(RewardsSetSynchronizer).GetMethod(nameof(RewardsSetSynchronizer.BeforeLeavingRoom), bfInst);
            if (rwLeave != null)
                harmony.Patch(rwLeave, postfix: H(nameof(RewardsBeforeLeavingRoomPostfix)));

            // In-flight task trackers so AiTeammateDriver never double-selects / double-buys / prematurely skips!
            foreach (var m in typeof(RewardsSetSynchronizer).GetMethods(bfInst))
            {
                if (m.Name == "SelectRewardForPlayer" && m.GetParameters().Length == 2 && m.GetParameters()[1].ParameterType == typeof(Reward))
                {
                    harmony.Patch(m, postfix: H(nameof(SelectRewardForPlayerPostfix)));
                    break;
                }
            }

            var restChoose = typeof(RestSiteSynchronizer).GetMethod("ChooseOption", bfInst);
            if (restChoose != null)
                harmony.Patch(restChoose, postfix: H(nameof(RestSiteChooseOptionPostfix)));

            var merchBuy = typeof(MerchantInventory).GetMethod("TryPurchaseEntryWithIdUnsynchronized", bfInst);
            if (merchBuy != null)
                harmony.Patch(merchBuy, postfix: H(nameof(MerchantTryPurchasePostfix)));

            // CrystalSphere minigame auto-divination for Bot
            var csPlay = typeof(CrystalSphereMinigame).GetMethod(nameof(CrystalSphereMinigame.PlayMinigame), bfInst);
            if (csPlay != null)
                harmony.Patch(csPlay, postfix: H(nameof(CrystalSpherePlayPostfix)));

            // 8. Lobby screens: attach/detach Invite AI UI, prevent 3P joins, auto-rejoin on LoadRun, and deterministic RunManager cleanup!
            var charInitHost = typeof(NCharacterSelectScreen).GetMethod(nameof(NCharacterSelectScreen.InitializeMultiplayerAsHost), bfInst);
            if (charInitHost != null)
                harmony.Patch(charInitHost, postfix: H(nameof(CharSelectInitHostPostfix)));

            var charInitSp = typeof(NCharacterSelectScreen).GetMethod(nameof(NCharacterSelectScreen.InitializeSingleplayer), bfInst);
            if (charInitSp != null)
                harmony.Patch(charInitSp, prefix: H(nameof(CharSelectDetachPrefix)));

            var charInitClient = typeof(NCharacterSelectScreen).GetMethod(nameof(NCharacterSelectScreen.InitializeMultiplayerAsClient), bfInst);
            if (charInitClient != null)
                harmony.Patch(charInitClient, prefix: H(nameof(CharSelectDetachPrefix)));

            var charBegin = typeof(NCharacterSelectScreen).GetMethod("BeginRun", bfAll);
            if (charBegin != null)
                harmony.Patch(charBegin, prefix: H(nameof(CharSelectDetachPrefix)));

            var charClean = typeof(NCharacterSelectScreen).GetMethod("CleanUpLobby", bfAll);
            if (charClean != null)
                harmony.Patch(charClean, prefix: H(nameof(CharSelectDetachPrefix)));

            var loadInitHost = typeof(NMultiplayerLoadGameScreen).GetMethod(nameof(NMultiplayerLoadGameScreen.InitializeAsHost), bfInst);
            if (loadInitHost != null)
                harmony.Patch(loadInitHost, postfix: H(nameof(LoadGameInitHostPostfix)));

            // 9. Guarantee Bot stays ready when Host clicks Embark (`SetReady(bool ready)` — NOT SetLocalPlayerReady!)
            var startReady = typeof(StartRunLobby).GetMethod(nameof(StartRunLobby.SetReady), bfInst);
            if (startReady != null)
                harmony.Patch(startReady, prefix: H(nameof(StartLobbySetReadyPrefix)));

            var loadReady = typeof(LoadRunLobby).GetMethod(nameof(LoadRunLobby.SetReady), bfInst);
            if (loadReady != null)
                harmony.Patch(loadReady, prefix: H(nameof(LoadLobbySetReadyPrefix)));

            // Reject accidental 3rd peer joining while Solo + AI Teammate is active
            var lobbyClientConn = typeof(StartRunLobby).GetMethod("OnConnectedToClientAsHost", bfInst);
            if (lobbyClientConn != null)
                harmony.Patch(lobbyClientConn, prefix: H(nameof(StartLobbyOnClientConnectedPrefix)));

            // 10. Deterministic cleanup when leaving any run (Victory / Defeat / Abandon / Main Menu)
            var runClean = typeof(RunManager).GetMethod(nameof(RunManager.CleanUp), bfInst);
            if (runClean != null)
                harmony.Patch(runClean, postfix: H(nameof(RunManagerCleanUpPostfix)));

            GD.Print("[Sts2CombatAI.Bot] VirtualAiPeer hooks installed successfully.");
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Bot] VirtualAiPeer.InstallHooks failed: {ex}");
        }
    }

    // ==================== Harmony Patch Callbacks ====================

    static bool GetPlayerNameRawPrefix(ulong playerId, ref string __result)
    {
        if (!IsBotId(playerId)) return true;
        __result = E2Ev3Loc.T("AI 队友", "AI Teammate");
        return false;
    }

    static bool TransportSendToClientPrefix(ulong peerId) => !IsBotId(peerId);

    static bool TransportDisconnectClientPrefix(NetHost __instance, ulong peerId, NetError reason)
    {
        if (!IsBotId(peerId)) return true;
        try
        {
            if (FNetHostHandler?.GetValue(__instance) is NetHostGameService hostSvc)
                hostSvc.OnPeerDisconnected(peerId, new NetErrorInfo(reason, selfInitiated: true));
        }
        catch { }
        return false;
    }

    static bool QualityTrackerOnPeerConnectedPrefix(ulong peerId) => !IsBotId(peerId);

    static void CombatStartSyncPostfix(CombatStateSynchronizer __instance)
    {
        try
        {
            if (__instance == null || __instance.IsDisabled) return;
            var rs = RunManager.Instance?.DebugOnlyGetState();
            var bot = GetBotPlayer(rs);
            if (bot == null) return;
            InjectFromBotActive(new SyncPlayerDataMessage
            {
                player = bot.ToSerializable(),
            });
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Bot] CombatStartSyncPostfix err: {ex.Message}");
        }
    }

    static void ActionQueueRequestEnqueuePostfix(GameAction action)
    {
        try
        {
            if (action == null || IsBotId(action.OwnerId)) return;
            var rs = RunManager.Instance?.DebugOnlyGetState();
            var bot = GetBotPlayer(rs);
            if (bot == null) return;

            if (action is ReadyToBeginEnemyTurnAction)
            {
                EnqueueBotAction(new ReadyToBeginEnemyTurnAction(bot));
            }
            else if (action is VoteToMoveToNextActAction voteAct)
            {
                // Defer if Bot is still claiming Boss Relic / Card Reward so Boss Rewards are never forfeited!
                AiTeammateDriver.OnHostVotedNextAct(voteAct.CurrentActIndex);
            }
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Bot] ActionQueueRequestEnqueuePostfix err: {ex.Message}");
        }
    }

    static void GameActionChoiceEndedPrefix(GameActionPlayerChoiceContext __instance)
    {
        try
        {
            var act = __instance?.Action;
            if (act == null || !IsBotId(act.OwnerId) || !IsBotInActiveRun) return;
            if (act.State == GameActionState.GatheringPlayerChoice && act.Id.HasValue)
            {
                RunManager.Instance?.ActionQueueSynchronizer?.RequestResumeActionAfterPlayerChoice(act);
            }
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Bot] GameActionChoiceEndedPrefix err: {ex.Message}");
        }
    }

    static void HookChoiceBegunPostfix(HookPlayerChoiceContext __instance, Player chooser)
    {
        try
        {
            if (__instance == null || !IsBotInActiveRun) return;
            bool isBot = (chooser != null && IsBotId(chooser.NetId))
                      || (__instance.GameAction != null && IsBotId(__instance.GameAction.OwnerId))
                      || (__instance.OwnerId.HasValue && IsBotId(__instance.OwnerId.Value));
            if (!isBot) return;

            var tcs = FHookPausedTcs?.GetValue(__instance) as TaskCompletionSource;
            if (tcs != null && tcs.Task.IsCompleted)
            {
                EnqueueBotHookIfNeeded(__instance);
            }
            else if (tcs != null)
            {
                _ = WaitAndEnqueueBotHookAsync(__instance, tcs.Task);
            }
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Bot] HookChoiceBegunPostfix err: {ex.Message}");
        }
    }

    static async Task WaitAndEnqueueBotHookAsync(HookPlayerChoiceContext ctx, Task pausedTask)
    {
        try
        {
            await pausedTask;
            EnqueueBotHookIfNeeded(ctx);
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Bot] WaitAndEnqueueBotHookAsync err: {ex.Message}");
        }
    }

    static void EnqueueBotHookIfNeeded(HookPlayerChoiceContext ctx)
    {
        var ga = ctx.GameAction;
        if (ga == null || !IsBotId(ga.OwnerId)) return;
        // Stateless check: ActionQueueSet.EnqueueWithoutSynchronizing assigns ga.Id synchronously.
        if (!ga.Id.HasValue)
        {
            RunManager.Instance?.ActionQueueSynchronizer?.RequestEnqueueHookAction(ga);
        }
    }

    static void HookChoiceEndedPrefix(HookPlayerChoiceContext __instance)
    {
        try
        {
            var ga = __instance?.GameAction;
            if (ga == null || !IsBotId(ga.OwnerId) || !IsBotInActiveRun) return;
            if (ga.State == GameActionState.GatheringPlayerChoice && ga.Id.HasValue)
            {
                RunManager.Instance?.ActionQueueSynchronizer?.RequestResumeActionAfterPlayerChoice(ga);
            }
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Bot] HookChoiceEndedPrefix err: {ex.Message}");
        }
    }

    static void TreasureChestOpenedPostfix()
    {
        try
        {
            if (!IsBotInActiveRun) return;
            InjectFromBotActive(new TreasureChestOpenedMessage
            {
                Location = GetCurrentRunLocation(),
            });
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Bot] TreasureChestOpenedPostfix err: {ex.Message}");
        }
    }

    static void MerchantExitedPostfix()
    {
        try
        {
            if (!IsBotInActiveRun) return;
            AiTeammateDriver.EnsureBotExitedMerchant();
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Bot] MerchantExitedPostfix err: {ex.Message}");
        }
    }

    static void RestSiteExitedPostfix()
    {
        try
        {
            if (!IsBotInActiveRun) return;
            AiTeammateDriver.EnsureBotCompletedRestSite();
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Bot] RestSiteExitedPostfix err: {ex.Message}");
        }
    }

    static void RewardsBeforeLeavingRoomPostfix()
    {
        try
        {
            if (!IsBotInActiveRun) return;
            AiTeammateDriver.SkipAllOrphanedBotRewards();
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Bot] RewardsBeforeLeavingRoomPostfix err: {ex.Message}");
        }
    }

    static void SelectRewardForPlayerPostfix(Reward reward, Task<bool> __result)
    {
        try
        {
            if (reward?.Player != null && IsBotId(reward.Player.NetId) && __result != null)
                AiTeammateDriver.TrackBotRewardTask(__result);
        }
        catch { }
    }

    static void RestSiteChooseOptionPostfix(Player player, Task<bool> __result)
    {
        try
        {
            if (player != null && IsBotId(player.NetId) && __result != null)
                AiTeammateDriver.TrackBotRestTask(__result);
        }
        catch { }
    }

    static void MerchantTryPurchasePostfix(MerchantInventory __instance, Task<bool> __result)
    {
        try
        {
            if (__instance?.Player != null && IsBotId(__instance.Player.NetId) && __result != null)
                AiTeammateDriver.TrackBotMerchantTask(__result);
        }
        catch { }
    }

    static void CrystalSpherePlayPostfix(CrystalSphereMinigame __instance, ref Task __result)
    {
        try
        {
            if (__instance?.Owner == null || !IsBotId(__instance.Owner.NetId)) return;
            __result = RunBotCrystalSphereAsync(__instance, __result);
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Bot] CrystalSpherePlayPostfix err: {ex.Message}");
        }
    }

    static async Task RunBotCrystalSphereAsync(CrystalSphereMinigame mg, Task origTask)
    {
        try
        {
            await origTask;
            mg.SetTool(CrystalSphereMinigame.CrystalSphereToolType.Big);
            int guard = 0;
            while (!mg.IsFinished && guard++ < 20)
            {
                var sz = mg.GridSize;
                CrystalSphereCell? bestCell = null;
                int bestScore = -1;
                for (int x = 0; x < sz.X; x++)
                {
                    for (int y = 0; y < sz.Y; y++)
                    {
                        var c = mg.cells[x, y];
                        if (c == null || !c.IsHidden) continue;
                        int score = 0;
                        for (int dx = -1; dx <= 1; dx++)
                        {
                            for (int dy = -1; dy <= 1; dy++)
                            {
                                int nx = x + dx, ny = y + dy;
                                if (nx >= 0 && nx < sz.X && ny >= 0 && ny < sz.Y && mg.cells[nx, ny]?.IsHidden == true)
                                    score += (dx == 0 && dy == 0) ? 2 : 1;
                            }
                        }
                        if (score > bestScore)
                        {
                            bestScore = score;
                            bestCell = c;
                        }
                    }
                }
                if (bestCell == null) break;
                mg.SetHoveredCell(bestCell);
                await mg.CellClicked(bestCell);
            }

            if (FCsRevealed?.GetValue(mg) is List<CrystalSphereItem> revealed)
            {
                var ser = revealed.Select(r => r.ToSerializable()).ToList();
                InjectFromBotActive(new CrystalSphereRewardsMessage
                {
                    Location = GetCurrentRunLocation(),
                    rewards = ser,
                });
            }
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Bot] RunBotCrystalSphereAsync err: {ex.Message}");
        }
    }

    static void CharSelectInitHostPostfix(NCharacterSelectScreen __instance)
    {
        try { AiLobbyPanel.AttachToScreen(__instance); }
        catch (Exception ex) { GD.PrintErr($"[Sts2CombatAI.Bot] CharSelectInitHostPostfix err: {ex.Message}"); }
    }

    static void CharSelectDetachPrefix(NCharacterSelectScreen __instance)
    {
        try { AiLobbyPanel.DetachFromScreen(__instance); }
        catch { }
    }

    static void LoadGameInitHostPostfix(NMultiplayerLoadGameScreen __instance)
    {
        try
        {
            if (FLoadScreenLobby?.GetValue(__instance) is LoadRunLobby lobby)
                AutoRejoinLoadLobby(lobby);
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Bot] LoadGameInitHostPostfix err: {ex.Message}");
        }
    }

    static void StartLobbySetReadyPrefix(StartRunLobby __instance, bool ready)
    {
        if (!ready) return;
        try
        {
            var botLp = GetBotLobbyPlayer(__instance);
            if (botLp.HasValue && !botLp.Value.isReady && __instance.NetService is NetHostGameService hostSvc)
                InjectFromBot(hostSvc, new LobbyPlayerSetReadyMessage { ready = true });
        }
        catch { }
    }

    static void LoadLobbySetReadyPrefix(LoadRunLobby __instance, bool ready)
    {
        if (!ready) return;
        try
        {
            if (__instance?.NetService is not NetHostGameService hostSvc) return;
            for (int i = 0; i < __instance.Players.Count; i++)
            {
                if (__instance.Players[i].id == BotNetId && !__instance.Players[i].isReady)
                {
                    InjectFromBot(hostSvc, new LobbyPlayerSetReadyMessage { ready = true });
                    break;
                }
            }
        }
        catch { }
    }

    static bool StartLobbyOnClientConnectedPrefix(StartRunLobby __instance, ulong playerId)
    {
        // If AI Teammate is already in the lobby, reject accidental 3rd real peers cleanly with LobbyFull
        // (avoids turning a 2P AI run into a frozen 3P run).
        if (!IsBotId(playerId) && IsBotInLobby(__instance) && __instance.NetService is NetHostGameService hostSvc)
        {
            try
            {
                hostSvc.SendMessage(new InitialGameInfoMessage
                {
                    connectionFailureReason = ConnectionFailureReason.LobbyFull,
                }, playerId);
                hostSvc.DisconnectClient(playerId, NetError.LobbyFull, now: false);
                GD.Print($"[Sts2CombatAI.Bot] Rejected 3rd peer {playerId} while AI Teammate is active in 2P lobby.");
                return false;
            }
            catch { }
        }
        return true;
    }

    static void RunManagerCleanUpPostfix()
    {
        try { CoopCoordinator.Shutdown(); }
        catch { }
    }
}
