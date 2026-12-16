using System;
using System.Collections.Generic;
using System.Linq;
using System.Threading.Tasks;
using Godot;
using MegaCrit.Sts2.Core.Combat;
using MegaCrit.Sts2.Core.Entities.Multiplayer;
using MegaCrit.Sts2.Core.Entities.Players;
using MegaCrit.Sts2.Core.Helpers;
using MegaCrit.Sts2.Core.Models;
using MegaCrit.Sts2.Core.Multiplayer;
using MegaCrit.Sts2.Core.Multiplayer.Game;
using MegaCrit.Sts2.Core.Multiplayer.Game.Lobby;
using MegaCrit.Sts2.Core.Nodes;
using MegaCrit.Sts2.Core.Nodes.Audio;
using MegaCrit.Sts2.Core.Nodes.Screens;
using MegaCrit.Sts2.Core.Nodes.Screens.GameOverScreen;
using MegaCrit.Sts2.Core.Nodes.Screens.Map;
using MegaCrit.Sts2.Core.Nodes.Screens.Overlays;
using MegaCrit.Sts2.Core.Platform;
using MegaCrit.Sts2.Core.Rooms;
using MegaCrit.Sts2.Core.Runs;
using MegaCrit.Sts2.Core.Saves;
using MegaCrit.Sts2.Core.Saves.Runs;

namespace Sts2CombatAI.Coop;

/// <summary>
/// Seamless mid-run seat/character swap between the local Human Host and the local Virtual AI Teammate
/// (`VirtualAiPeer.BotNetId`).
///
/// Uses STS2's native multiplayer save/reload pipeline (`SerializableRun` + `RunManager.SetUpSavedMultiplayer`
/// + `NGame.LoadRun`) in-process without visiting the main menu or lobby screen, ensuring 100% of Godot UI nodes
/// (`NTopBar`, `NCombatUi`, `NPlayerHand`, orbs/stars/energy, deck/relics/potions) and all multiplayer
/// synchronizers rebuild cleanly for the new local player.
///
/// Smart room-awareness:
/// - In active combat: 2-click confirmation (4s window) to prevent accidental mid-fight restart; on confirm,
///   reloads the room-entry checkpoint from Turn 1 with swapped roles.
/// - On a clean room entry / start-of-act Map / fresh Rewards / unacted Shop, Rest, Event, or Treasure:
///   swaps immediately (~0.8s smooth fade) right into the same room as the other character.
/// - After the player has already acted in the current room (e.g. claimed rewards, shopped, rested, finished event,
///   or opened the Map to pick the next node): queues a lossless "Next Room Swap" so entering the next room
///   automatically swaps seats right after STS2 writes the new room's save — zero lost progress!
/// </summary>
public static class AiRoleSwapper
{
    public enum SwapUiState
    {
        Idle,
        ConfirmCombatRestart,
        QueuedNextRoom,
        Swapping,
    }

    sealed class HeadlessLoadLobbyListener : ILoadRunLobbyListener
    {
        public void PlayerConnected(LoadRunLobbyPlayer player) { }
        public void RemotePlayerDisconnected(ulong playerId) { }
        public Task<bool> ShouldAllowRunToBegin() => Task.FromResult(true);
        public void BeginRun() { }
        public void PlayerReadyChanged(ulong playerId) { }
        public void LocalPlayerDisconnected(NetErrorInfo info) { }
    }

    static bool _isSwapping;
    static bool _pendingNextRoomSwap;
    static int _pendingFromAct = -1;
    static int _pendingFromFloor = -1;
    static int _pendingFromCoordCount = -1;
    static ulong _combatConfirmUntilMs;
    static int _swapEpoch;

    // Room-entry baseline to detect whether either player already mutated gold/deck/relics/potions/HP in this room.
    static int _baseAct = -1;
    static int _baseFloor = -1;
    static int _baseCoordCount = -1;
    static string _baseRoomType = "";
    static bool _baseRoomPreFinished;
    static long _basePlayersHash;
    static ulong _swapNoticeUntilMs;
    static string _swapNoticeText = "";

    public static bool IsSwapping => _isSwapping;
    public static bool PendingNextRoomSwap => _pendingNextRoomSwap;
    public static int SwapEpoch => _swapEpoch;

    /// <summary>
    /// True while swapping OR when a queued next-room swap has just landed on the new room and is about to trigger
    /// (prevents AI Teammate from playing cards on the new floor before seats swap).
    /// </summary>
    public static bool ShouldPauseBot
    {
        get
        {
            if (_isSwapping) return true;
            if (!_pendingNextRoomSwap) return false;
            var rs = RunManager.Instance?.DebugOnlyGetState();
            if (rs == null) return false;
            return HasAdvancedFromPendingRoom(rs);
        }
    }

    public static string ActiveNoticeText
    {
        get
        {
            if (_swapNoticeUntilMs == 0) return "";
            if (Time.GetTicksMsec() >= _swapNoticeUntilMs)
            {
                _swapNoticeUntilMs = 0;
                _swapNoticeText = "";
                return "";
            }
            return _swapNoticeText;
        }
    }

    public static SwapUiState GetUiState()
    {
        if (_isSwapping) return SwapUiState.Swapping;
        if (_pendingNextRoomSwap) return SwapUiState.QueuedNextRoom;
        if (_combatConfirmUntilMs > 0)
        {
            if (Time.GetTicksMsec() < _combatConfirmUntilMs && CombatManager.Instance?.IsInProgress == true)
                return SwapUiState.ConfirmCombatRestart;
            _combatConfirmUntilMs = 0;
        }
        return SwapUiState.Idle;
    }

    public static bool CanSwapNow
    {
        get
        {
            if (_isSwapping) return false;
            var rm = RunManager.Instance;
            var rs = rm?.DebugOnlyGetState();
            if (rm == null || rs == null || rs.Players.Count != 2 || !VirtualAiPeer.IsBotInRun(rs))
                return false;
            if (rm.NetService is not NetHostGameService { IsConnected: true })
                return false;
            if (rm.IsChangingRooms || rm.HasRunEnded || rm.IsAbandoned || rs.IsGameOver)
                return false;
            if (CombatManager.Instance?.IsStarting == true)
                return false;
            var room = rs.CurrentRoom;
            if (room == null || room.IsVictoryRoom)
                return false;
            if (room is EventRoom ev && string.Equals(ev.CanonicalEvent?.Id?.Entry, "THE_ARCHITECT", StringComparison.OrdinalIgnoreCase))
                return false;
            try
            {
                if (NOverlayStack.Instance?.Peek() is NGameOverScreen)
                    return false;
            }
            catch { }
            return true;
        }
    }

    public static void Reset(bool preserveInFlightSwap = false)
    {
        if (!preserveInFlightSwap)
            _isSwapping = false;
        _pendingNextRoomSwap = false;
        _pendingFromAct = -1;
        _pendingFromFloor = -1;
        _pendingFromCoordCount = -1;
        _combatConfirmUntilMs = 0;
        ResetRoomBaseline();
    }

    static void ResetRoomBaseline()
    {
        _baseAct = -1;
        _baseFloor = -1;
        _baseCoordCount = -1;
        _baseRoomType = "";
        _baseRoomPreFinished = false;
        _basePlayersHash = 0;
    }

    static void SetNotice(string zh, string en, ulong durationMs = 4000)
    {
        _swapNoticeText = E2Ev3Loc.T(zh, en);
        _swapNoticeUntilMs = Time.GetTicksMsec() + durationMs;
    }

    static bool HasAdvancedFromPendingRoom(RunState rs)
    {
        return rs.CurrentActIndex != _pendingFromAct
            || rs.TotalFloor != _pendingFromFloor
            || rs.VisitedMapCoords.Count != _pendingFromCoordCount;
    }

    static long ComputePlayersStateHash(RunState rs)
    {
        var hc = new HashCode();
        for (int i = 0; i < rs.Players.Count; i++)
        {
            var p = rs.Players[i];
            hc.Add(p.Gold);
            hc.Add(p.Creature?.CurrentHp ?? 0);
            hc.Add(p.Creature?.MaxHp ?? 0);
            hc.Add(p.Deck?.Cards?.Count ?? 0);
            hc.Add(p.Relics?.Count ?? 0);
            hc.Add(p.Potions?.Count(pt => pt != null) ?? 0);
            if (p.Deck?.Cards != null)
            {
                int upg = 0;
                foreach (var c in p.Deck.Cards)
                    if (c.IsUpgraded) upg++;
                hc.Add(upg);
            }
        }
        return hc.ToHashCode();
    }

    static void TrackRoomBaseline(RunState rs)
    {
        if (RunManager.Instance?.IsChangingRooms == true) return;
        string rType = rs.CurrentRoom?.GetType().Name ?? "";
        bool preFin = (rs.CurrentRoom is CombatRoom cr && cr.IsPreFinished)
                   || (rs.CurrentRoom is EventRoom er && er.IsPreFinished);

        if (rs.CurrentActIndex != _baseAct ||
            rs.TotalFloor != _baseFloor ||
            rs.VisitedMapCoords.Count != _baseCoordCount ||
            rType != _baseRoomType ||
            preFin != _baseRoomPreFinished)
        {
            _baseAct = rs.CurrentActIndex;
            _baseFloor = rs.TotalFloor;
            _baseCoordCount = rs.VisitedMapCoords.Count;
            _baseRoomType = rType;
            _baseRoomPreFinished = preFin;
            _basePlayersHash = ComputePlayersStateHash(rs);
        }
    }

    static bool ShouldQueueForNextRoom(RunState rs)
    {
        // Act-start empty MapRoom (VisitedMapCoords.Count == 0): immediate swap via ToSave(null) is 100% lossless!
        if (rs.VisitedMapCoords.Count == 0 && rs.CurrentRoom is MapRoom)
            return false;

        // Combat in progress uses explicit 2-click immediate restart confirmation (handled before this check).
        if (CombatManager.Instance?.IsInProgress == true)
            return false;

        try
        {
            // If the player already opened the Map to pick the next floor, queue swap for next room so no progress is lost!
            if (NMapScreen.Instance?.IsOpen == true)
                return true;
        }
        catch { }

        // Post-combat room where Rewards screen has already been closed -> queue for next room
        if (rs.CurrentRoom is CombatRoom cr && cr.IsPreFinished)
        {
            try
            {
                if (NOverlayStack.Instance?.Peek() is not NRewardsScreen)
                    return true;
            }
            catch { }
        }

        // Finished EventRoom -> queue for next room
        if (rs.CurrentRoom is EventRoom ev && ev.IsPreFinished)
            return true;

        // RestSiteRoom where local player already rested/smithed/mended -> queue for next room
        if (rs.CurrentRoom is RestSiteRoom)
        {
            try
            {
                var me = MegaCrit.Sts2.Core.Context.LocalContext.GetMe(rs);
                var opts = me != null ? RunManager.Instance?.RestSiteSynchronizer?.GetOptionsForPlayer(me) : null;
                if (opts != null && opts.Count == 0)
                    return true;
            }
            catch { }
        }

        // Any room where players already spent gold / gained or upgraded cards / took relics or potions / healed -> preserve progress!
        if (_baseFloor == rs.TotalFloor && _baseAct == rs.CurrentActIndex && ComputePlayersStateHash(rs) != _basePlayersHash)
            return true;

        return false;
    }

    public static void OnSwapButtonPressed()
    {
        if (!CanSwapNow) return;
        var rs = RunManager.Instance?.DebugOnlyGetState();
        if (rs == null) return;

        TrackRoomBaseline(rs);

        // Toggle off queued next-room swap if already armed
        if (_pendingNextRoomSwap)
        {
            _pendingNextRoomSwap = false;
            _pendingFromAct = -1;
            _pendingFromFloor = -1;
            _pendingFromCoordCount = -1;
            SetNotice("已取消下房换角", "Cancelled queued role swap", 2500);
            return;
        }

        ulong now = Time.GetTicksMsec();

        // Active combat: 2-click confirmation (4s window) so the player never accidentally restarts a fight
        if (CombatManager.Instance?.IsInProgress == true)
        {
            if (_combatConfirmUntilMs == 0 || now >= _combatConfirmUntilMs)
            {
                _combatConfirmUntilMs = now + 4000;
                SetNotice("再点一次确认换角色（将重开本场战斗）", "Click again to swap (restarts current combat)", 4000);
                return;
            }
            _combatConfirmUntilMs = 0;
            TaskHelper.RunSafely(ExecuteSwapNowAsync());
            return;
        }

        // Room already acted on or Map open -> lossless auto-swap on entering the next room
        if (ShouldQueueForNextRoom(rs))
        {
            _pendingNextRoomSwap = true;
            _pendingFromAct = rs.CurrentActIndex;
            _pendingFromFloor = rs.TotalFloor;
            _pendingFromCoordCount = rs.VisitedMapCoords.Count;
            SetNotice("已预约：进入下个房间自动互换角色（保留本层进度）", "Queued: auto-swap on entering next room (progress preserved)", 5000);
            return;
        }

        // Clean room entry / Start-of-Act Map / Fresh Rewards / Unacted Shop, Rest, Event, Treasure -> swap immediately!
        TaskHelper.RunSafely(ExecuteSwapNowAsync());
    }

    public static void Tick()
    {
        if (_isSwapping) return;

        var rm = RunManager.Instance;
        var rs = rm?.DebugOnlyGetState();
        if (rm == null || rs == null || rs.Players.Count != 2 || !VirtualAiPeer.IsBotInRun(rs))
            return;

        TrackRoomBaseline(rs);

        if (_combatConfirmUntilMs > 0 && Time.GetTicksMsec() >= _combatConfirmUntilMs)
            _combatConfirmUntilMs = 0;

        if (!_pendingNextRoomSwap) return;
        if (!HasAdvancedFromPendingRoom(rs)) return;

        // Wait until room transition, combat setup, and room-entry save are 100% complete!
        if (rm.IsChangingRooms || CombatManager.Instance?.IsStarting == true)
            return;
        if (SaveManager.Instance?.CurrentRunSaveTask != null)
            return;
        if (!CanSwapNow)
            return;

        _pendingNextRoomSwap = false;
        _pendingFromAct = -1;
        _pendingFromFloor = -1;
        _pendingFromCoordCount = -1;
        TaskHelper.RunSafely(ExecuteSwapNowAsync());
    }

    static async Task ExecuteSwapNowAsync()
    {
        if (_isSwapping) return;
        _isSwapping = true;
        _pendingNextRoomSwap = false;
        _combatConfirmUntilMs = 0;

        try
        {
            var game = NGame.Instance;
            var rm = RunManager.Instance;
            var rs = rm?.DebugOnlyGetState();
            if (game == null || rm == null || rs == null || rs.Players.Count != 2 || !VirtualAiPeer.IsBotInRun(rs))
                return;
            if (rm.NetService is not NetHostGameService oldHostSvc || !oldHostSvc.IsConnected)
                return;

            ulong hostNetId = oldHostSvc.NetId;
            PlatformType platform = oldHostSvc.Platform;
            bool isActStartMapRoom = rs.VisitedMapCoords.Count == 0 && rs.CurrentRoom is MapRoom;

            // Ensure any in-flight save has fully flushed to disk before reading
            if (SaveManager.Instance.CurrentRunSaveTask != null)
                await SaveManager.Instance.CurrentRunSaveTask;

            SerializableRun? save = null;
            if (isActStartMapRoom)
            {
                save = rm.ToSave(null);
            }
            else
            {
                var loaded = SaveManager.Instance.LoadAndCanonicalizeMultiplayerRunSave(hostNetId);
                if (loaded != null && loaded.Success && loaded.SaveData != null)
                {
                    save = loaded.SaveData;
                }
                else
                {
                    GD.PrintErr($"[Sts2CombatAI.Swap] Failed to load multiplayer run save (status={loaded?.Status}); aborting swap safely.");
                    SetNotice("换角失败：未找到有效存档", "Swap failed: valid save not found", 3500);
                    return;
                }
            }

            if (save.Players == null || save.Players.Count != 2 ||
                !save.Players.Any(p => p.NetId == hostNetId) ||
                !save.Players.Any(p => p.NetId == VirtualAiPeer.BotNetId))
            {
                GD.PrintErr("[Sts2CombatAI.Swap] Save players do not match Host + BotNetId; aborting swap safely.");
                SetNotice("换角失败：玩家信息不匹配", "Swap failed: player mismatch", 3500);
                return;
            }

            // Swap hostNetId <-> BotNetId across all NetId-bearing structures (preserving Players[] slot order!)
            SwapNetIdsInSave(save, hostNetId, VirtualAiPeer.BotNetId);

            // SetUpSavedMultiplayer will call IncrementNumReloads(+1), so compensate here to keep NumReloads accurate
            if (save.NumReloads > 0)
                save.NumReloads--;

            var newLocalPlayer = save.Players.First(p => p.NetId == hostNetId);
            string newCharEntry = newLocalPlayer.CharacterId?.Entry ?? "?";

            // Smooth character transition fade-out
            try
            {
                var newChar = newLocalPlayer.CharacterId != null
                    ? ModelDb.GetById<CharacterModel>(newLocalPlayer.CharacterId)
                    : null;
                if (newChar != null)
                    await game.Transition.FadeOut(0.45f, newChar.CharacterSelectTransitionPath);
                else
                    await game.Transition.FadeOut(0.45f);
            }
            catch
            {
                await game.Transition.FadeOut(0.45f);
            }

            // Clean up current run (also triggers CoopCoordinator.Shutdown via RunManagerCleanUpPostfix)
            NAudioManager.Instance?.StopMusic();
            rm.CleanUp(graceful: true);

            // Start fresh local HostGameService on matching platform so NetId matches hostNetId
            var newHostSvc = new NetHostGameService(PeerVersionInfo.LocalDefault());
            NetErrorInfo? startErr;
            if (platform == PlatformType.Steam)
            {
                startErr = await newHostSvc.StartSteamHost(4);
            }
            else
            {
                startErr = newHostSvc.StartENetHost(33771, 4);
                if (startErr.HasValue)
                    startErr = newHostSvc.StartENetHost(33772, 4);
                if (startErr.HasValue)
                    startErr = newHostSvc.StartENetHost(0, 4);
            }

            if (startErr.HasValue || !newHostSvc.IsConnected)
            {
                GD.PrintErr($"[Sts2CombatAI.Swap] Failed to restart host service ({platform}): {startErr}; persisting swapped save and returning to main menu.");
                try { await SaveManager.Instance.IncrementNumReloads(save, NetGameType.Host); } catch { }
                await game.ReturnToMainMenu();
                return;
            }

            try { newHostSvc.NetHost?.SetHostIsClosed(true); } catch { }

            // Create temporary headless LoadRunLobby and join Host + Virtual AI Teammate
            var loadLobby = new LoadRunLobby(newHostSvc, new HeadlessLoadLobbyListener(), save);
            loadLobby.AddLocalHostPlayer();
            VirtualAiPeer.AutoRejoinLoadLobby(loadLobby);

            // Rebuild RunState, all multiplayer Synchronizers, and full NRun UI via vanilla LoadRun!
            RunState runState = RunState.FromSerializable(save);
            await rm.SetUpSavedMultiplayer(runState, loadLobby);
            await game.LoadRun(runState, save.PreFinishedRoom);
            loadLobby.CleanUp(disconnectSession: false);

            ResetRoomBaseline();
            _swapEpoch++;
            SetNotice($"已切换操控：{CharDisplayName(newCharEntry)}", $"Now controlling: {CharDisplayName(newCharEntry)}", 3500);

            await game.Transition.FadeIn(0.45f);
            GD.Print($"[Sts2CombatAI.Swap] Role swap succeeded! Local player is now {newCharEntry} (slot {runState.GetPlayerSlotIndex(hostNetId)}).");
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Swap] Role swap failed: {ex}");
            try
            {
                if (NGame.Instance != null)
                    await NGame.Instance.Transition.FadeIn(0.3f);
            }
            catch { }
        }
        finally
        {
            _isSwapping = false;
        }
    }

    /// <summary>
    /// Swaps `idA` and `idB` across every NetId/PlayerId-bearing structure in `SerializableRun`,
    /// preserving the `Players[]` list order so combat slots, turn order, and RNG remain 100% intact.
    /// </summary>
    static void SwapNetIdsInSave(SerializableRun save, ulong idA, ulong idB)
    {
        ulong Swap(ulong id) => id == idA ? idB : (id == idB ? idA : id);

        if (save.Players != null)
        {
            for (int i = 0; i < save.Players.Count; i++)
                save.Players[i].NetId = Swap(save.Players[i].NetId);
        }

        if (save.MapPointHistory != null)
        {
            for (int a = 0; a < save.MapPointHistory.Count; a++)
            {
                var actHist = save.MapPointHistory[a];
                if (actHist == null) continue;
                for (int f = 0; f < actHist.Count; f++)
                {
                    var stats = actHist[f]?.PlayerStats;
                    if (stats == null) continue;
                    for (int s = 0; s < stats.Count; s++)
                        stats[s].PlayerId = Swap(stats[s].PlayerId);
                }
            }
        }

        if (save.PreFinishedRoom?.ExtraRewards is { Count: > 0 } extra)
        {
            var swapped = new Dictionary<ulong, List<SerializableReward>>(extra.Count);
            foreach (var kv in extra)
                swapped[Swap(kv.Key)] = kv.Value;
            save.PreFinishedRoom.ExtraRewards = swapped;
        }

        if (save.MapDrawings?.drawings != null)
        {
            for (int i = 0; i < save.MapDrawings.drawings.Count; i++)
            {
                var d = save.MapDrawings.drawings[i];
                if (d != null)
                    d.playerId = Swap(d.playerId);
            }
        }
    }

    static string CharDisplayName(string? entry)
    {
        string u = (entry ?? "").ToUpperInvariant();
        if (u.Contains("IRONCLAD")) return E2Ev3Loc.T("战士", "Ironclad");
        if (u.Contains("SILENT")) return E2Ev3Loc.T("猎手", "Silent");
        if (u.Contains("DEFECT")) return E2Ev3Loc.T("鸡煲", "Defect");
        if (u.Contains("REGENT")) return E2Ev3Loc.T("储君", "Regent");
        if (u.Contains("NECRO")) return E2Ev3Loc.T("死灵", "Necro");
        if (u.Contains("FOOL") || u.Contains("JESTER") || u.Contains("WATCHER")) return E2Ev3Loc.T("愚者", "Fool");
        return entry ?? "?";
    }
}
