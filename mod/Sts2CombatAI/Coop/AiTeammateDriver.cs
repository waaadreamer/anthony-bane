using System;
using System.Collections;
using System.Collections.Generic;
using System.Linq;
using System.Reflection;
using System.Threading.Tasks;
using Godot;
using MegaCrit.Sts2.Core.Combat;
using MegaCrit.Sts2.Core.Entities.Cards;
using MegaCrit.Sts2.Core.Entities.Creatures;
using MegaCrit.Sts2.Core.Entities.Merchant;
using MegaCrit.Sts2.Core.Entities.Multiplayer;
using MegaCrit.Sts2.Core.Entities.Players;
using MegaCrit.Sts2.Core.Entities.Potions;
using MegaCrit.Sts2.Core.Entities.RestSite;
using MegaCrit.Sts2.Core.GameActions;
using MegaCrit.Sts2.Core.Map;
using MegaCrit.Sts2.Core.Models;
using MegaCrit.Sts2.Core.Models.Events;
using MegaCrit.Sts2.Core.Multiplayer.Game;
using MegaCrit.Sts2.Core.Multiplayer.Messages.Game.Sync;
using MegaCrit.Sts2.Core.Nodes.Screens.Map;
using MegaCrit.Sts2.Core.Rewards;
using MegaCrit.Sts2.Core.Rooms;
using MegaCrit.Sts2.Core.Runs;

namespace Sts2CombatAI.Coop;

/// <summary>
/// Full-lifecycle autonomous driver for the local AI Teammate (`VirtualAiPeer.BotNetId`) inside a
/// native 2-Player Multiplayer Host run:
///   1. Combat: executes STSN-2P joint decisions (play card, use potion, end turn) with human-readable pacing,
///      exact targeting/usability parity, `PlayPhase`/`IsPaused`/`ActionQueueSet.IsEmpty` guards, and consumed `CommandId` tracking.
///   2. Rewards: neural-scored Relic/Potion/CardReward/CardRemoval selection (including full-belt potion swap),
///      per-`setId` tracking + `SuccessfullySelected` check + in-flight task guard + deferred Boss Act transition.
///   3. Map voting: Follow Host (default) or AI Autonomous mode + OOC map potions + safe retry & adjacency checks.
///   4. Events: Shared & Independent events with all-player `lastOptionTask` & `IsChangingRooms` guards,
///      `IsProceed` (WaxChoker) protection, and non-fatal fallback.
///   5. Rest Site: native STSN-2P joint scoring (including `Mend` act 415!) + `MiniatureTent` multi-action in-flight tracking.
///   6. Merchant: in-flight purchase guard (never double-buys or exits mid-CardRemoval/Orrery), `FoulPotion` (+100g), OOC potions.
///   7. Treasure Room: Follow Host (politely takes the other relic, or skips 1-relic chests!) or AI Autonomous.
/// </summary>
public static class AiTeammateDriver
{
    static long _lastCombatActMs;
    static long _lastMacroActMs;
    static long _lastShopActMs;
    static long _lastMapVoteSentMs;
    static int _lastCombatFloor = -1;
    static int _lastCombatRound = -1;
    static int _lastBotTurnNum = -1;
    static long _lastExecutedCmdId = -1;
    static long _lastFailedCmdId = -1;
    static int _consecutiveDistinctFailedCmds;
    static int _hostDoneNoDecisionTicks;

    // Room-scoped bookkeeping (reset automatically whenever RunLocation changes)
    static RunLocation _lastLoc;
    static bool _merchantDoneInRoom;
    static bool _pendingMerchantExit;
    static int _merchantPurchasesInRoom;
    static bool _restDoneInRoom;
    static int _restActionsTakenInRoom;
    static int _lastEventPageVoted = -1;
    static int _lastEventStepCount;
    static long _lastEventStepMs;
    static int _lastTreasureRoundVoted = -1;
    static MapVote? _lastBotMapVote;
    static int _lastMapGenCount = -1;
    static MapLocation _lastMapSource;
    static int _pendingNextActIndex = -1;
    static long _lastRewardStepMs;
    static readonly Dictionary<int, HashSet<int>> _attemptedRewardsBySetId = new();

    // In-flight async tasks from VirtualAiPeer Harmony postfixes
    static Task? _inFlightRewardTask;
    static Task? _inFlightRestTask;
    static Task? _inFlightMerchantTask;

    // Cached private Reflection fields on sts2.dll synchronizers
    static readonly FieldInfo? FEventPageIndex =
        typeof(EventSynchronizer).GetField("_pageIndex", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? FEventPlayerEvents =
        typeof(EventSynchronizer).GetField("_playerEvents", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? FRestSites =
        typeof(RestSiteSynchronizer).GetField("_restSites", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? FRewardStates =
        typeof(RewardsSetSynchronizer).GetField("_rewardStates", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? FTreasureCurRound =
        typeof(TreasureRoomRelicSynchronizer).GetField("_currentRound", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? FMapAcceptingSource =
        typeof(MapSelectionSynchronizer).GetField("_acceptingVotesFromSource", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? FMapVotingClosed =
        typeof(MapSelectionSynchronizer).GetField("_votingClosed", BindingFlags.Instance | BindingFlags.NonPublic);

    public static void Reset()
    {
        _lastCombatActMs = 0;
        _lastMacroActMs = 0;
        _lastShopActMs = 0;
        _lastMapVoteSentMs = 0;
        _lastCombatFloor = -1;
        _lastCombatRound = -1;
        _lastBotTurnNum = -1;
        _lastExecutedCmdId = -1;
        _lastFailedCmdId = -1;
        _consecutiveDistinctFailedCmds = 0;
        _hostDoneNoDecisionTicks = 0;
        _lastLoc = default;
        _lastBotMapVote = null;
        _lastMapGenCount = -1;
        _lastMapSource = default;
        _pendingNextActIndex = -1;
        _inFlightRewardTask = null;
        _inFlightRestTask = null;
        _inFlightMerchantTask = null;
        ResetRoomState();
    }

    static void ResetRoomState()
    {
        _merchantDoneInRoom = false;
        _pendingMerchantExit = false;
        _merchantPurchasesInRoom = 0;
        _restDoneInRoom = false;
        _restActionsTakenInRoom = 0;
        _lastEventPageVoted = -1;
        _lastEventStepCount = 0;
        _lastEventStepMs = 0;
        _lastTreasureRoundVoted = -1;
        _lastRewardStepMs = 0;
        _attemptedRewardsBySetId.Clear();
    }

    public static void TrackBotRewardTask(Task t) => _inFlightRewardTask = t;
    public static void TrackBotRestTask(Task t) => _inFlightRestTask = t;
    public static void TrackBotMerchantTask(Task t) => _inFlightMerchantTask = t;

    public static void OnHostVotedNextAct(int actIndex)
    {
        var rm = RunManager.Instance;
        var rs = rm?.DebugOnlyGetState();
        var bot = VirtualAiPeer.GetBotPlayer(rs);
        int botSlot = VirtualAiPeer.GetBotSlot(rs);
        if (rm == null || rs == null || bot == null || botSlot < 0) return;

        // If Bot has no active rewards remaining, vote immediately; otherwise defer until Boss Relic/CardReward finishes!
        if (!HasPendingBotRewards(rm, botSlot) && (_inFlightRewardTask == null || _inFlightRewardTask.IsCompleted))
        {
            _pendingNextActIndex = -1;
            VirtualAiPeer.EnqueueBotAction(new VoteToMoveToNextActAction(bot, actIndex));
        }
        else
        {
            _pendingNextActIndex = actIndex;
        }
    }

    static bool HasPendingBotRewards(RunManager rm, int botSlot)
    {
        try
        {
            var rSync = rm.RewardsSetSynchronizer;
            if (rSync == null || FRewardStates?.GetValue(rSync) is not IList states || botSlot >= states.Count)
                return false;
            object? botState = states[botSlot];
            var stackField = botState?.GetType().GetField("rewardsStack", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
            return stackField?.GetValue(botState) is IList stack && stack.Count > 0;
        }
        catch { return false; }
    }

    public static void SkipAllOrphanedBotRewards()
    {
        try
        {
            var rm = RunManager.Instance;
            var rs = rm?.DebugOnlyGetState();
            int botSlot = VirtualAiPeer.GetBotSlot(rs);
            var rSync = rm?.RewardsSetSynchronizer;
            if (rSync == null || botSlot < 0 || FRewardStates?.GetValue(rSync) is not IList states || botSlot >= states.Count)
                return;
            object? botState = states[botSlot];
            var stackField = botState?.GetType().GetField("rewardsStack", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
            if (stackField?.GetValue(botState) is not IList stack || stack.Count == 0) return;

            var curLoc = VirtualAiPeer.GetCurrentRunLocation();
            int guard = 0;
            while (stack.Count > 0 && guard++ < 8)
            {
                object? topState = stack[stack.Count - 1];
                var setField = topState?.GetType().GetField("set", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
                if (setField?.GetValue(topState) is not RewardsSet rset) break;
                VirtualAiPeer.InjectFromBotActive(new RewardSetSkippedMessage
                {
                    location = curLoc,
                    setId = rset.Id,
                });
            }
            _attemptedRewardsBySetId.Clear();
        }
        catch { }
    }

    /// <summary>
    /// Called every frame from CoopCoordinator.Tick() on Godot main thread AFTER CheckCombatStateChanged().
    /// </summary>
    public static void Tick()
    {
        var rm = RunManager.Instance;
        if (rm == null || rm.HasRunEnded || rm.IsGameOver || rm.IsAbandoned || rm.IsCleaningUp || rm.NetService?.IsConnected != true)
            return;

        var rs = rm.DebugOnlyGetState();
        if (rs == null || rs.Players.Count != 2) return;

        var bot = VirtualAiPeer.GetBotPlayer(rs);
        var host = VirtualAiPeer.GetHostPlayer(rs);
        int botSlot = VirtualAiPeer.GetBotSlot(rs);
        if (bot == null || host == null || botSlot < 0) return;

        // Detect room transitions and reset per-room state
        var curLoc = VirtualAiPeer.GetCurrentRunLocation();
        if (!curLoc.Equals(_lastLoc))
        {
            _lastLoc = curLoc;
            ResetRoomState();
        }

        // Flush deferred merchant exit as soon as any in-flight bot purchase (CardRemoval/Orrery/etc.) finishes
        if (_pendingMerchantExit && (_inFlightMerchantTask == null || _inFlightMerchantTask.IsCompleted))
        {
            _pendingMerchantExit = false;
            SendBotExitMerchantNow();
        }

        long nowMs = System.Environment.TickCount64;

        // 1. Combat driver (STSN-2P joint policy)
        if (CombatManager.Instance?.IsInProgress == true)
        {
            TickCombat(rm, rs, bot, host, botSlot, nowMs);
            return;
        }

        // 2. Always process any active Bot RewardsSet (post-combat, event, relic rewards)
        if (TickRewards(rm, rs, bot, botSlot, curLoc, nowMs))
            return;

        // Drain deferred VoteToMoveToNextActAction once Bot finishes its Boss Rewards!
        if (_pendingNextActIndex >= 0)
        {
            int actIdx = _pendingNextActIndex;
            _pendingNextActIndex = -1;
            VirtualAiPeer.EnqueueBotAction(new VoteToMoveToNextActAction(bot, actIdx));
            return;
        }

        if (rm.IsChangingRooms) return;

        // 3. Process current room actions BEFORE voting on the map so Bot never abandons Neow/Rest/Shop/Treasure!
        var room = rs.CurrentRoom;
        bool botStillBusyInRoom = false;
        if (room is EventRoom)
        {
            if (nowMs - _lastMacroActMs >= 200)
                TickEvent(rm, rs, bot, host, botSlot, curLoc, nowMs);
            try
            {
                var botEv = rm.EventSynchronizer?.GetEventForPlayer(bot);
                if (botEv != null && !IsEventEffectivelyFinished(botEv))
                    botStillBusyInRoom = true;
            }
            catch { }
        }
        else if (room is RestSiteRoom)
        {
            if (nowMs - _lastMacroActMs >= 200)
                TickRestSite(rm, rs, bot, host, botSlot, curLoc, nowMs);
            if (!_restDoneInRoom || (_inFlightRestTask != null && !_inFlightRestTask.IsCompleted))
                botStillBusyInRoom = true;
        }
        else if (room is MerchantRoom)
        {
            if (nowMs - _lastMacroActMs >= 200)
                TickMerchant(rm, rs, bot, curLoc, nowMs);
            if (!_merchantDoneInRoom || (_inFlightMerchantTask != null && !_inFlightMerchantTask.IsCompleted))
                botStillBusyInRoom = true;
        }
        else if (room is TreasureRoom)
        {
            if (nowMs - _lastMacroActMs >= 200)
                TickTreasure(rm, rs, bot, host, nowMs);
            if (rm.TreasureRoomRelicSynchronizer?.CurrentRelics is { Count: > 0 } &&
                rm.TreasureRoomRelicSynchronizer.GetPlayerVote(bot)?.voteReceived != true)
                botStillBusyInRoom = true;
        }

        // 4. Map Voting (runs once Bot finishes its room activity!)
        if (!botStillBusyInRoom)
            TickMapVote(rm, rs, bot, host, nowMs);
    }

    // ==================== 1. COMBAT DRIVER (STSN-2P) ====================

    static void TickCombat(RunManager rm, RunState rs, Player bot, Player host, int botSlot, long nowMs)
    {
        var cm = CombatManager.Instance;
        if (cm == null || !cm.IsInProgress || cm.IsEnemyTurnStarted ||
            cm.EndingPlayerTurnPhaseOne || cm.EndingPlayerTurnPhaseTwo || cm.IsOverOrEnding)
            return;
        if (bot.Creature.IsDead || cm.IsPlayerReadyToEndTurn(bot) || !cm.IsPartOfPlayerTurn(bot))
            return;

        // Only act during PlayPhase when ActionExecutor & ActionQueueSet are completely idle (no turn banner / animations / pending plays)
        if (rm.ActionQueueSynchronizer?.CombatState != ActionSynchronizerCombatState.PlayPhase)
            return;
        if (rm.ActionExecutor != null && (rm.ActionExecutor.IsPaused || rm.ActionExecutor.IsRunning || rm.ActionExecutor.CurrentlyRunningAction != null))
            return;
        if (rm.ActionQueueSet != null && !rm.ActionQueueSet.IsEmpty)
            return;

        var cs = (rs.CurrentRoom as CombatRoom)?.CombatState ?? cm.DebugOnlyGetState();
        if (cs == null || cs.CurrentSide != CombatSide.Player) return;

        int botTurn = bot.PlayerCombatState?.TurnNumber ?? cs.RoundNumber;
        if (rs.TotalFloor != _lastCombatFloor || cs.RoundNumber != _lastCombatRound || botTurn != _lastBotTurnNum)
        {
            _lastCombatFloor = rs.TotalFloor;
            _lastCombatRound = cs.RoundNumber;
            _lastBotTurnNum = botTurn;
            _lastExecutedCmdId = -1;
            _lastFailedCmdId = -1;
            _consecutiveDistinctFailedCmds = 0;
            _hostDoneNoDecisionTicks = 0;
            // Small natural pause at start of turn so draw animations finish cleanly
            _lastCombatActMs = nowMs + 200;
            return;
        }

        int paceMs = Math.Clamp(CoopCoordinator.Config.AiPaceMs, 80, 1500);
        if (nowMs - _lastCombatActMs < paceMs) return;

        bool hostDone = host.Creature.IsDead || cm.IsPlayerReadyToEndTurn(host);
        var dec = CoopCoordinator.GetLatestDecision();
        if (dec == null || dec.ActionKind == "wait" || dec.ActionKind == "error")
        {
            // Safety valve: if weights are missing/errored and Host already ended turn, don't softlock Turn 1 forever!
            if (hostDone && dec?.ActionKind == "error")
            {
                _hostDoneNoDecisionTicks++;
                if (_hostDoneNoDecisionTicks >= 10)
                {
                    _hostDoneNoDecisionTicks = 0;
                    if (VirtualAiPeer.EnqueueBotAction(new EndPlayerTurnAction(bot, botTurn)))
                        _lastCombatActMs = nowMs;
                }
            }
            return;
        }
        _hostDoneNoDecisionTicks = 0;

        // Never re-execute an already-consumed decision (wait for fresh STSN-2P evaluation!)
        if (dec.CommandId == _lastExecutedCmdId)
            return;

        // Wait politely when STSN-2P says the human Host should act first (unless Host already ended turn or is downed!)
        if (dec.TargetSlot != botSlot && !hostDone)
            return;

        // Build candidate priority list for Bot: primary decision first (if botSlot), then Bot's ranked pool
        var candidates = new List<CoopOptionSnap>(8);
        if (dec.TargetSlot == botSlot)
        {
            candidates.Add(new CoopOptionSnap
            {
                TargetSlot = dec.TargetSlot,
                ActionKind = dec.ActionKind,
                HandIndex = dec.HandIndex,
                CardId = dec.CardId,
                TargetIndex = dec.TargetIndex,
                LocalActionId = dec.LocalActionId,
                ActionProb = dec.ActionProb,
                DisplayLabel = dec.DisplayLabel,
            });
        }
        var botPool = botSlot == 0 ? dec.Slot0Options : dec.Slot1Options;
        if (botPool != null)
        {
            foreach (var o in botPool)
            {
                if (o.TargetSlot == botSlot)
                    candidates.Add(o);
            }
        }

        // Collect live enemy list matching CoopStateExtractor's exact ordering (up to 6 slots)
        var liveEnemies = new List<Creature>(6);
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

        bool anyStaleMismatch = false;
        foreach (var cand in candidates)
        {
            if (TryExecuteBotCombatOption(rs, bot, host, liveEnemies, cand, out bool stale))
            {
                _lastExecutedCmdId = dec.CommandId;
                _consecutiveDistinctFailedCmds = 0;
                _lastCombatActMs = nowMs;
                return;
            }
            if (stale) anyStaleMismatch = true;
        }

        // NEVER throw away Bot's turn on a single stale-hand tick!
        // Only fall back to EndTurn if Host is done AND >= 3 distinct fresh evaluations had zero legal Bot plays.
        if (hostDone && !anyStaleMismatch && candidates.Count > 0)
        {
            if (dec.CommandId != _lastFailedCmdId)
            {
                _lastFailedCmdId = dec.CommandId;
                _consecutiveDistinctFailedCmds++;
            }
            if (_consecutiveDistinctFailedCmds >= 3)
            {
                _consecutiveDistinctFailedCmds = 0;
                _lastExecutedCmdId = dec.CommandId;
                if (VirtualAiPeer.EnqueueBotAction(new EndPlayerTurnAction(bot, botTurn)))
                    _lastCombatActMs = nowMs;
            }
        }
    }

    static bool TryExecuteBotCombatOption(RunState rs, Player bot, Player host, List<Creature> liveEnemies, CoopOptionSnap opt, out bool staleMismatch)
    {
        staleMismatch = false;
        if (opt.ActionKind == "end_turn" || opt.LocalActionId == 0)
        {
            int turnNum = bot.PlayerCombatState?.TurnNumber ?? 1;
            return VirtualAiPeer.EnqueueBotAction(new EndPlayerTurnAction(bot, turnNum));
        }

        Creature? ResolveEnemyTarget(int tIdx)
        {
            if (tIdx >= 0 && tIdx < liveEnemies.Count)
            {
                var en = liveEnemies[tIdx];
                if (en.IsAlive && en.IsHittable) return en;
            }
            return liveEnemies.FirstOrDefault(e => e.IsAlive && e.IsHittable);
        }

        Creature? ResolvePlayerTarget(int tIdx)
        {
            if (tIdx >= 100 && tIdx < 100 + rs.Players.Count)
            {
                var cr = rs.Players[tIdx - 100].Creature;
                return cr != null && cr.IsAlive ? cr : null;
            }
            return null;
        }

        if (opt.ActionKind == "play_card" || opt.ActionKind == "play_card_ally")
        {
            var hand = bot.PlayerCombatState?.Hand?.Cards;
            if (hand == null || opt.HandIndex < 0 || opt.HandIndex >= hand.Count)
            {
                staleMismatch = true;
                return false;
            }
            var card = hand[opt.HandIndex];

            int actualCid = !string.IsNullOrEmpty(card.Id?.Entry) && E2Ev3Ids.Cards.TryGetValue(card.Id.Entry, out int mc) ? mc : 0;
            if (opt.CardId > 0 && actualCid != opt.CardId)
            {
                staleMismatch = true;
                return false;
            }

            if (!card.CanPlay(out _, out _)) return false;

            Creature? target = null;
            if (card.TargetType == TargetType.AnyEnemy)
            {
                target = ResolveEnemyTarget(opt.TargetIndex);
                if (target == null || !card.CanPlayTargeting(target))
                    target = liveEnemies.FirstOrDefault(e => e.IsAlive && e.IsHittable && card.CanPlayTargeting(e));
                if (target == null) return false;
            }
            else if (card.TargetType == TargetType.AnyAlly)
            {
                // AnyAlly MUST target an alive ally (never Bot itself!)
                target = ResolvePlayerTarget(opt.TargetIndex);
                if (target == null || ReferenceEquals(target, bot.Creature))
                    target = host.Creature != null && host.Creature.IsAlive ? host.Creature : null;
                if (target == null || !card.CanPlayTargeting(target)) return false;
            }
            else if (card.TargetType == TargetType.AnyPlayer)
            {
                // Verified against sts2.dll CardModel.IsValidTarget: AnyPlayer cards accept null target (and reject non-null!)
                if (card.CanPlayTargeting(null))
                {
                    target = null;
                }
                else
                {
                    target = ResolvePlayerTarget(opt.TargetIndex) ?? bot.Creature;
                    if (!card.CanPlayTargeting(target)) return false;
                }
            }
            else
            {
                if (!card.CanPlayTargeting(null)) return false;
            }

            return VirtualAiPeer.EnqueueBotAction(new PlayCardAction(card, target));
        }

        if (opt.ActionKind == "use_potion" || opt.ActionKind == "use_potion_ally")
        {
            if (RunManager.Instance?.IsPotionUseLocked == true || !bot.CanUseOrRemovePotions)
                return false;

            int pSlot = -1;
            int aid = opt.LocalActionId;
            if (aid >= 61 && aid <= 78) pSlot = (aid - 61) / 6;
            else if (aid >= 100 && aid <= 111) pSlot = 3 + (aid - 100) / 6;
            else if (aid >= 420 && aid <= 449) pSlot = 5 + (aid - 420) / 6;
            else if (aid >= 480 && aid <= 489) pSlot = aid - 480;
            if (pSlot < 0 || pSlot >= bot.PotionSlots.Count) return false;

            var pot = bot.PotionSlots[pSlot];
            if (pot == null || pot.IsQueued || pot.HasBeenRemovedFromState ||
                !pot.PassesCustomUsabilityCheck || pot.Usage == PotionUsage.Automatic)
                return false;

            Creature? target = null;
            if (pot.TargetType == TargetType.AnyEnemy)
            {
                target = ResolveEnemyTarget(opt.TargetIndex);
                if (target == null || !pot.IsValidTarget(target))
                    target = liveEnemies.FirstOrDefault(e => e.IsAlive && e.IsHittable && pot.IsValidTarget(e));
                if (target == null) return false;
            }
            else if (pot.TargetType == TargetType.AnyAlly)
            {
                target = ResolvePlayerTarget(opt.TargetIndex);
                if (target == null || ReferenceEquals(target, bot.Creature))
                    target = host.Creature != null && host.Creature.IsAlive ? host.Creature : null;
                if (target == null || !pot.IsValidTarget(target)) return false;
            }
            else if (pot.TargetType == TargetType.AnyPlayer)
            {
                target = opt.ActionKind == "use_potion_ally"
                    ? (ResolvePlayerTarget(opt.TargetIndex) ?? (host.Creature != null && host.Creature.IsAlive ? host.Creature : null))
                    : bot.Creature;
                if (target == null || !pot.IsValidTarget(target)) return false;
            }
            else if (pot.TargetType == TargetType.Self)
            {
                target = bot.Creature;
                if (target == null || (!pot.IsValidTarget(target) && !pot.IsValidTarget(null))) return false;
            }
            else
            {
                // AllAllies / AllEnemies / None -> null target
                if (!pot.IsValidTarget(null)) return false;
            }

            return VirtualAiPeer.EnqueueBotAction(new UsePotionAction(pot, target, isCombatInProgress: true));
        }

        return false;
    }

    // ==================== 2. REWARDS DRIVER (NEURAL-SCORED + FULL-BELT SWAP) ====================

    static bool TickRewards(RunManager rm, RunState rs, Player bot, int botSlot, RunLocation curLoc, long nowMs)
    {
        try
        {
            // Never overlap a second reward select or skip while an async reward (CardReward/Astrolabe/Orrery) is running!
            if (_inFlightRewardTask != null && !_inFlightRewardTask.IsCompleted)
                return true;

            var rSync = rm.RewardsSetSynchronizer;
            if (rSync == null || FRewardStates?.GetValue(rSync) is not IList states || botSlot >= states.Count)
                return false;

            object? botState = states[botSlot];
            if (botState == null) return false;
            var stackField = botState.GetType().GetField("rewardsStack", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
            if (stackField?.GetValue(botState) is not IList stack || stack.Count == 0)
                return false;

            object? topState = stack[stack.Count - 1];
            if (topState == null) return false;
            var setField = topState.GetType().GetField("set", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
            var tcsField = topState.GetType().GetField("completionSource", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
            var tcs = tcsField?.GetValue(topState) as TaskCompletionSource;
            if (tcs != null && tcs.Task.IsCompleted) return false;

            if (setField?.GetValue(topState) is not RewardsSet rset) return false;

            if (nowMs - _lastRewardStepMs < 240) return true;
            _lastRewardStepMs = nowMs;

            if (!_attemptedRewardsBySetId.TryGetValue(rset.Id, out var attempted))
            {
                attempted = new HashSet<int>();
                _attemptedRewardsBySetId[rset.Id] = attempted;
            }

            var rewards = rset.Rewards;
            for (int rIdx = 0; rIdx < rewards.Count; rIdx++)
            {
                var rw = rewards[rIdx];
                if (rw == null || rw.SuccessfullySelected || attempted.Contains(rIdx))
                    continue;

                // LinkedRewardSet is a UI container whose OnSelect() is a no-op; mark handled without clicking it
                if (rw is LinkedRewardSet)
                {
                    attempted.Add(rIdx);
                    continue;
                }

                // Always take Gold; CardReward delegates pick-vs-skip to AiTeammateChoiceResponder
                if (rw is GoldReward or CardReward)
                {
                    attempted.Add(rIdx);
                    VirtualAiPeer.InjectFromBotActive(new RewardSelectedMessage
                    {
                        location = curLoc,
                        setId = rset.Id,
                        rewardIndex = rIdx,
                    });
                    return true;
                }

                // Neural-score RelicReward, PotionReward (including full-belt drink/discard swap!), and CardRemovalReward
                if (E2Ev3ModAdvisor.IsReadyFor2P && (rw is RelicReward or PotionReward or CardRemovalReward))
                {
                    try
                    {
                        var adv = E2Ev3ModAdvisor.EvaluateRewards(rs, bot, rset, rewardsOverride: new[] { rw });
                        var top = adv.Options.FirstOrDefault();
                        if (top != null)
                        {
                            // Full belt potion swap: drink (400..404) or discard (405..409) weak slot, then re-visit this reward next tick!
                            if (rw is PotionReward && !bot.HasOpenPotionSlots && top.PotionSlot >= 0 && top.PotionSlot < bot.PotionSlots.Count)
                            {
                                var oldPot = bot.PotionSlots[top.PotionSlot];
                                if (oldPot != null && bot.CanUseOrRemovePotions)
                                {
                                    bool isDrink = top.EnvActId >= 400 && top.EnvActId <= 404;
                                    if (isDrink && TryEnqueueOocPotion(bot, oldPot))
                                        return true;
                                    if (VirtualAiPeer.EnqueueBotAction(new DiscardPotionGameAction(bot, (uint)top.PotionSlot, isCombatInProgress: false)))
                                        return true;
                                }
                            }

                            if (top.IsSkipOrDone)
                            {
                                attempted.Add(rIdx);
                                continue;
                            }

                            if (rw is PotionReward && !bot.HasOpenPotionSlots)
                            {
                                attempted.Add(rIdx);
                                continue;
                            }
                        }
                    }
                    catch { }
                }
                else if (rw is PotionReward && !bot.HasOpenPotionSlots)
                {
                    attempted.Add(rIdx);
                    continue;
                }

                attempted.Add(rIdx);
                VirtualAiPeer.InjectFromBotActive(new RewardSelectedMessage
                {
                    location = curLoc,
                    setId = rset.Id,
                    rewardIndex = rIdx,
                });
                return true;
            }

            // All desired rewards handled -> cleanly skip remaining skipped rewards to complete RewardsSet
            VirtualAiPeer.InjectFromBotActive(new RewardSetSkippedMessage
            {
                location = curLoc,
                setId = rset.Id,
            });
            _attemptedRewardsBySetId.Remove(rset.Id);
            return true;
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Bot] TickRewards err: {ex.Message}");
            return false;
        }
    }

    // ==================== 3. MAP VOTING DRIVER ====================

    static void TickMapVote(RunManager rm, RunState rs, Player bot, Player host, long nowMs)
    {
        try
        {
            var mapSync = rm.MapSelectionSynchronizer;
            if (mapSync == null) return;
            if (FMapVotingClosed?.GetValue(mapSync) is bool closed && closed) return;

            var source = FMapAcceptingSource?.GetValue(mapSync) is MapLocation ml ? ml : rs.MapLocation;
            int gen = mapSync.MapGenerationCount;
            if (gen != _lastMapGenCount || !source.Equals(_lastMapSource))
            {
                _lastMapGenCount = gen;
                _lastMapSource = source;
                _lastBotMapVote = null;
                _lastMapVoteSentMs = 0;
            }

            var hostVote = mapSync.GetVote(host);
            var curBotVote = mapSync.GetVote(bot);

            // Check high-value OOC map potions (e.g. Fruit Juice +5 Max HP, Blood Potion) once before voting!
            bool mapOpenForTravel = NMapScreen.Instance is { IsOpen: true, IsTravelEnabled: true };
            if ((mapOpenForTravel || hostVote.HasValue) && !curBotVote.HasValue && nowMs - _lastMacroActMs >= 350 &&
                E2Ev3ModAdvisor.IsReadyFor2P && bot.CanUseOrRemovePotions && RunManager.Instance?.IsPotionUseLocked != true)
            {
                try
                {
                    var mapAdv = E2Ev3ModAdvisor.EvaluateMap(rs, bot);
                    var topMap = mapAdv.Options.FirstOrDefault();
                    if (topMap != null && topMap.PotionSlot >= 0 && topMap.PotionSlot < bot.PotionSlots.Count &&
                        topMap.EnvActId >= 400 && topMap.EnvActId <= 409)
                    {
                        var oocPot = bot.PotionSlots[topMap.PotionSlot];
                        if (oocPot != null && TryEnqueueOocPotion(bot, oocPot))
                        {
                            _lastMacroActMs = nowMs;
                            return;
                        }
                    }
                }
                catch { }
            }

            if (CoopCoordinator.Config.AiFollowHost)
            {
                // Follow Host mode: mirror Host's exact map vote (or withdrawal), retrying if synchronizer hasn't recorded it yet!
                if (hostVote.HasValue)
                {
                    bool alreadyMatches = curBotVote.HasValue &&
                        curBotVote.Value.coord.Equals(hostVote.Value.coord) &&
                        curBotVote.Value.mapGenerationCount == gen;
                    bool recentlySentSame = _lastBotMapVote.HasValue &&
                        _lastBotMapVote.Value.coord.Equals(hostVote.Value.coord) &&
                        _lastBotMapVote.Value.mapGenerationCount == gen &&
                        (nowMs - _lastMapVoteSentMs) < 550;

                    if (!alreadyMatches && !recentlySentSame)
                    {
                        var vote = new MapVote
                        {
                            coord = hostVote.Value.coord,
                            mapGenerationCount = gen,
                        };
                        if (VirtualAiPeer.EnqueueBotAction(new VoteForMapCoordAction(bot, source, vote)))
                        {
                            _lastBotMapVote = vote;
                            _lastMapVoteSentMs = nowMs;
                            _lastMacroActMs = nowMs;
                        }
                    }
                }
                else if (curBotVote.HasValue && (nowMs - _lastMapVoteSentMs) >= 350)
                {
                    if (VirtualAiPeer.EnqueueBotAction(new VoteForMapCoordAction(bot, source, null)))
                    {
                        _lastBotMapVote = null;
                        _lastMapVoteSentMs = nowMs;
                        _lastMacroActMs = nowMs;
                    }
                }
            }
            else
            {
                // AI Autonomous mode: once map is travelable (or Host has voted), vote using AI model!
                if (!mapOpenForTravel && !hostVote.HasValue) return;
                if (curBotVote.HasValue && curBotVote.Value.mapGenerationCount == gen) return;
                if (_lastBotMapVote.HasValue && _lastBotMapVote.Value.mapGenerationCount == gen && (nowMs - _lastMapVoteSentMs) < 600)
                    return;

                var curPt = rs.CurrentMapPoint;
                MapCoord? bestCoord = null;
                if (E2Ev3ModAdvisor.IsReadyFor2P)
                {
                    try
                    {
                        var adv = E2Ev3ModAdvisor.EvaluateMap(rs, bot);
                        foreach (var o in adv.Options)
                        {
                            if (o.MapPoint == null) continue;
                            // Validate adjacency unless at StartingMapPoint (CurrentMapCoord == null)
                            if (curPt != null && curPt.Children.Count > 0 && !curPt.Children.Contains(o.MapPoint))
                                continue;
                            bestCoord = o.MapPoint.coord;
                            break;
                        }
                    }
                    catch { }
                }
                if (!bestCoord.HasValue && hostVote.HasValue)
                    bestCoord = hostVote.Value.coord;
                if (!bestCoord.HasValue)
                {
                    if (curPt != null && curPt.Children.Count > 0)
                        bestCoord = curPt.Children.First().coord;
                    else if (rs.CurrentMapCoord == null && rs.Map?.StartingMapPoint != null)
                        // ONLY fall back to StartingMapPoint when CurrentMapCoord == null (never re-vote visited Row 0!)
                        bestCoord = rs.Map.StartingMapPoint.coord;
                }

                if (bestCoord.HasValue)
                {
                    var vote = new MapVote
                    {
                        coord = bestCoord.Value,
                        mapGenerationCount = gen,
                    };
                    if (VirtualAiPeer.EnqueueBotAction(new VoteForMapCoordAction(bot, source, vote)))
                    {
                        _lastBotMapVote = vote;
                        _lastMapVoteSentMs = nowMs;
                        _lastMacroActMs = nowMs;
                    }
                }
            }
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Bot] TickMapVote err: {ex.Message}");
        }
    }

    // ==================== 4. EVENT DRIVER ====================

    static bool IsEventEffectivelyFinished(EventModel ev)
    {
        if (ev.IsFinished) return true;
        var opts = ev.CurrentOptions;
        if (opts != null && opts.Count > 0 && opts.All(o => o.IsProceed))
            return true;
        if (ev is FakeMerchant fm && !fm.StartedFight && _merchantDoneInRoom)
            return true;
        return false;
    }

    static bool AnyPlayerEventTaskRunning(EventSynchronizer evSync)
    {
        try
        {
            if (FEventPlayerEvents?.GetValue(evSync) is IList peList)
            {
                for (int i = 0; i < peList.Count; i++)
                {
                    var pe = peList[i];
                    var taskField = pe?.GetType().GetField("lastOptionTask", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
                    if (taskField?.GetValue(pe) is Task prevTask && !prevTask.IsCompleted)
                        return true;
                }
            }
        }
        catch { }
        return false;
    }

    static void TickEvent(RunManager rm, RunState rs, Player bot, Player host, int botSlot, RunLocation curLoc, long nowMs)
    {
        try
        {
            if (rm.IsChangingRooms) return;
            var evSync = rm.EventSynchronizer;
            if (evSync == null) return;
            EventModel? botEv = null;
            try { botEv = evSync.GetEventForPlayer(bot); } catch { return; }
            if (botEv == null || IsEventEffectivelyFinished(botEv)) return;

            // Wait if ANY player's previous event option task is still running (prevents shared multi-page & combat-transition races!)
            if (AnyPlayerEventTaskRunning(evSync)) return;

            // Handle FakeMerchant BEFORE `opts.Count == 0` check (FakeMerchant has empty CurrentOptions)
            if (botEv is FakeMerchant fm && !fm.StartedFight && fm.Inventory != null)
            {
                if (!_merchantDoneInRoom)
                {
                    if (!TickShopInventory(rs, bot, fm.Inventory, curLoc, nowMs))
                        _merchantDoneInRoom = true;
                }
                return;
            }

            var opts = botEv.CurrentOptions;
            if (opts == null || opts.Count == 0) return;

            if (evSync.IsShared)
            {
                uint pageIdx = FEventPageIndex?.GetValue(evSync) is uint pi ? pi : 0u;
                if (_lastEventPageVoted == (int)pageIdx) return;
                if (evSync.GetPlayerVote(bot).HasValue)
                {
                    _lastEventPageVoted = (int)pageIdx;
                    return;
                }

                uint? chosenOpt = null;
                if (CoopCoordinator.Config.AiFollowHost)
                {
                    var hv = evSync.GetPlayerVote(host);
                    if (!hv.HasValue) return; // Wait for Host to pick!
                    chosenOpt = hv.Value;
                }
                else
                {
                    chosenOpt = (uint)PickBestEventOptionIndex(rs, bot, opts);
                }

                if (chosenOpt.HasValue && chosenOpt.Value < (uint)opts.Count && !opts[(int)chosenOpt.Value].IsProceed)
                {
                    VirtualAiPeer.InjectFromBotActive(new VotedForSharedEventOptionMessage
                    {
                        optionIndex = chosenOpt.Value,
                        pageIndex = pageIdx,
                        location = curLoc,
                    });
                    _lastEventPageVoted = (int)pageIdx;
                    _lastMacroActMs = nowMs;
                }
            }
            else
            {
                if (_lastEventStepCount >= 16 || nowMs - _lastEventStepMs < 350) return;

                int bestIdx = PickBestEventOptionIndex(rs, bot, opts);
                if (bestIdx < 0 || bestIdx >= opts.Count || opts[bestIdx].IsProceed) return;

                VirtualAiPeer.InjectFromBotActive(new OptionIndexChosenMessage
                {
                    type = OptionIndexType.Event,
                    optionIndex = (uint)bestIdx,
                    location = curLoc,
                });
                _lastEventStepCount++;
                _lastEventStepMs = nowMs;
                _lastMacroActMs = nowMs;
            }
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Bot] TickEvent err: {ex.Message}");
        }
    }

    static int PickBestEventOptionIndex(RunState rs, Player bot, IReadOnlyList<MegaCrit.Sts2.Core.Events.EventOption> opts)
    {
        if (E2Ev3ModAdvisor.IsReadyFor2P)
        {
            try
            {
                var adv = E2Ev3ModAdvisor.EvaluateEvent(rs, bot);
                foreach (var o in adv.Options)
                {
                    if (o.EventOption == null) continue;
                    for (int i = 0; i < opts.Count; i++)
                    {
                        if (!opts[i].IsLocked && !opts[i].IsProceed && ReferenceEquals(opts[i], o.EventOption))
                            return i;
                    }
                }
            }
            catch { }
        }
        // Safe non-fatal fallback: never blindly pick a WillKillPlayer option if a non-fatal unlocked option exists!
        for (int i = 0; i < opts.Count; i++)
        {
            if (opts[i].IsLocked || opts[i].IsProceed) continue;
            bool fatal = false;
            try { fatal = opts[i].WillKillPlayer?.Invoke(bot) == true; } catch { }
            if (!fatal) return i;
        }
        for (int i = 0; i < opts.Count; i++)
            if (!opts[i].IsLocked && !opts[i].IsProceed) return i;
        return -1;
    }

    // ==================== 5. REST SITE DRIVER (NATIVE STSN-2P MEND + MINIATURE TENT) ====================

    static void TickRestSite(RunManager rm, RunState rs, Player bot, Player host, int botSlot, RunLocation curLoc, long nowMs)
    {
        if (_restDoneInRoom) return;
        if (_inFlightRestTask != null && !_inFlightRestTask.IsCompleted) return;

        try
        {
            var rSync = rm.RestSiteSynchronizer;
            if (rSync == null || FRestSites?.GetValue(rSync) is not IList sites || botSlot >= sites.Count)
                return;

            object? botSite = sites[botSlot];
            if (botSite == null) return;
            var optField = botSite.GetType().GetField("options", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
            var tcsField = botSite.GetType().GetField("completionTaskSource", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
            var tcs = tcsField?.GetValue(botSite) as TaskCompletionSource;
            if (tcs != null && tcs.Task.IsCompleted)
            {
                _restDoneInRoom = true;
                return;
            }

            if (optField?.GetValue(botSite) is not List<RestSiteOption> options || options.Count == 0)
            {
                _restDoneInRoom = true;
                return;
            }

            var enabledIdx = new List<int>();
            for (int i = 0; i < options.Count; i++)
                if (options[i].IsEnabled) enabledIdx.Add(i);

            if (enabledIdx.Count == 0)
            {
                EnsureBotCompletedRestSite();
                return;
            }

            // Primary: trust STSN-2P native joint policy (EvaluateRestSite maps MendRestSiteOption -> act 415!)
            int bestIdx = -1;
            bool recommendLeave = false;
            if (E2Ev3ModAdvisor.IsReadyFor2P)
            {
                try
                {
                    var adv = E2Ev3ModAdvisor.EvaluateRestSite(rs, bot, options, hasLeaveOverride: _restActionsTakenInRoom > 0);
                    if (adv != null)
                    {
                        foreach (var o in adv.Options)
                        {
                            if (o.IsSkipOrDone && _restActionsTakenInRoom > 0)
                            {
                                recommendLeave = true;
                                break;
                            }
                            if (o.RestOption == null) continue;
                            for (int i = 0; i < options.Count; i++)
                            {
                                if (options[i].IsEnabled && ReferenceEquals(options[i], o.RestOption))
                                {
                                    bestIdx = i;
                                    break;
                                }
                            }
                            if (bestIdx >= 0) break;
                        }
                    }
                }
                catch { }
            }

            if (recommendLeave)
            {
                EnsureBotCompletedRestSite();
                return;
            }

            // Fallback (only if neural model unavailable): heal injured Host via Mend if Bot is healthy
            if (bestIdx < 0)
            {
                float hostHpRatio = host.Creature.MaxHp > 0 ? (float)host.Creature.CurrentHp / host.Creature.MaxHp : 1f;
                float botHpRatio = bot.Creature.MaxHp > 0 ? (float)bot.Creature.CurrentHp / bot.Creature.MaxHp : 1f;
                if (hostHpRatio < 0.55f && botHpRatio > 0.65f && MendRestSiteOption.GetHealAmount(host) > 0)
                {
                    foreach (int idx in enabledIdx)
                    {
                        if (options[idx] is MendRestSiteOption) { bestIdx = idx; break; }
                    }
                }
            }
            if (bestIdx < 0) bestIdx = enabledIdx[0];

            VirtualAiPeer.InjectFromBotActive(new OptionIndexChosenMessage
            {
                type = OptionIndexType.RestSite,
                optionIndex = (uint)bestIdx,
                location = curLoc,
            });
            _restActionsTakenInRoom++;
            _lastMacroActMs = nowMs + 250; // Wait cleanly for ChooseOption / MiniatureTent next action!
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Bot] TickRestSite err: {ex.Message}");
        }
    }

    public static void EnsureBotCompletedRestSite()
    {
        try
        {
            var rm = RunManager.Instance;
            var rs = rm?.DebugOnlyGetState();
            int botSlot = VirtualAiPeer.GetBotSlot(rs);
            var rSync = rm?.RestSiteSynchronizer;
            if (rSync == null || botSlot < 0 || FRestSites?.GetValue(rSync) is not IList sites || botSlot >= sites.Count)
                return;

            object? botSite = sites[botSlot];
            var tcsField = botSite?.GetType().GetField("completionTaskSource", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
            if (tcsField?.GetValue(botSite) is TaskCompletionSource tcs && !tcs.Task.IsCompleted)
            {
                VirtualAiPeer.InjectFromBotActive(new RestSiteSkippedMessage
                {
                    Location = VirtualAiPeer.GetCurrentRunLocation(),
                });
            }
            _restDoneInRoom = true;
        }
        catch { }
    }

    // ==================== 6. MERCHANT DRIVER (IN-FLIGHT SAFE + FOUL POTION + OOC POTIONS) ====================

    static void TickMerchant(RunManager rm, RunState rs, Player bot, RunLocation curLoc, long nowMs)
    {
        if (_merchantDoneInRoom) return;
        if (_inFlightMerchantTask != null && !_inFlightMerchantTask.IsCompleted) return;

        try
        {
            var mSync = rm.MerchantSynchronizer;
            if (mSync == null) return;
            MerchantInventory? inv = null;
            try { inv = mSync.GetInventoryFor(bot); } catch { return; }
            if (inv == null) return;

            if (!TickShopInventory(rs, bot, inv, curLoc, nowMs))
                EnsureBotExitedMerchant();
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Bot] TickMerchant err: {ex.Message}");
            EnsureBotExitedMerchant();
        }
    }

    /// <summary>Returns true if bot is still shopping (bought an item / used OOC potion / pacing), false when done.</summary>
    static bool TickShopInventory(RunState rs, Player bot, MerchantInventory inv, RunLocation curLoc, long nowMs)
    {
        if (_inFlightMerchantTask != null && !_inFlightMerchantTask.IsCompleted) return true;
        if (_merchantPurchasesInRoom >= 12) return false;
        if (nowMs - _lastShopActMs < 350) return true;

        if (!E2Ev3ModAdvisor.IsReadyFor2P) return false;

        try
        {
            // 1. Check FoulPotion (+100 free gold in regular MerchantRoom!)
            if (rs.CurrentRoom is MerchantRoom && bot.CanUseOrRemovePotions && RunManager.Instance?.IsPotionUseLocked != true)
            {
                var fpAdv = E2Ev3ModAdvisor.TryCheckShopFoulPotion(rs, bot);
                var fpTop = fpAdv?.Options.FirstOrDefault();
                if (fpTop != null && !fpTop.IsSkipOrDone && fpTop.PotionSlot >= 0 && fpTop.PotionSlot < bot.PotionSlots.Count)
                {
                    var fpPot = bot.PotionSlots[fpTop.PotionSlot];
                    if (fpPot != null && TryEnqueueOocPotion(bot, fpPot))
                    {
                        _lastShopActMs = nowMs;
                        _lastMacroActMs = nowMs;
                        return true;
                    }
                }
            }

            var adv = rs.CurrentRoom is MerchantRoom
                ? E2Ev3ModAdvisor.EvaluateShop(rs, bot)
                : E2Ev3ModAdvisor.EvaluateFakeShop(rs, bot, inv);

            foreach (var o in adv.Options)
            {
                if (o.IsSkipOrDone)
                    return false;

                // Handle OOC potion actions ranked #1 (drink FruitJuice/BloodPotion, discard weak potion for shop slot, throw FoulPotion)
                if (o.PotionSlot >= 0 && o.PotionSlot < bot.PotionSlots.Count &&
                    bot.CanUseOrRemovePotions && RunManager.Instance?.IsPotionUseLocked != true)
                {
                    var pot = bot.PotionSlots[o.PotionSlot];
                    if (pot != null)
                    {
                        bool isDiscard = o.EnvActId >= 450 && o.EnvActId <= 459;
                        if (isDiscard)
                        {
                            if (VirtualAiPeer.EnqueueBotAction(new DiscardPotionGameAction(bot, (uint)o.PotionSlot, isCombatInProgress: false)))
                            {
                                _lastShopActMs = nowMs;
                                _lastMacroActMs = nowMs;
                                return true;
                            }
                        }
                        else if (TryEnqueueOocPotion(bot, pot))
                        {
                            _lastShopActMs = nowMs;
                            _lastMacroActMs = nowMs;
                            return true;
                        }
                    }
                    continue;
                }

                if (o.ShopEntry != null && o.ShopEntry.IsStocked && o.ShopEntry.EnoughGold && o.ShopEntry.Id.HasValue)
                {
                    // Never attempt to buy a potion when belt is full (prevents 6x retry loop!)
                    if (o.ShopEntry is MerchantPotionEntry && !bot.HasOpenPotionSlots)
                        continue;

                    VirtualAiPeer.InjectFromBotActive(new MerchantEntryPurchasedMessage
                    {
                        id = o.ShopEntry.Id.Value,
                        Location = curLoc,
                    });
                    _merchantPurchasesInRoom++;
                    _lastShopActMs = nowMs;
                    _lastMacroActMs = nowMs;
                    return true;
                }
            }
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Bot] TickShopInventory err: {ex.Message}");
        }

        return false;
    }

    public static void EnsureBotExitedMerchant()
    {
        if (_merchantDoneInRoom) return;
        // If a purchase (e.g. CardRemoval or Orrery) is still in flight, defer ExitingMerchantRoomMessage until it finishes!
        if (_inFlightMerchantTask != null && !_inFlightMerchantTask.IsCompleted)
        {
            _pendingMerchantExit = true;
            return;
        }
        SendBotExitMerchantNow();
    }

    static void SendBotExitMerchantNow()
    {
        if (_merchantDoneInRoom) return;
        _merchantDoneInRoom = true;
        try
        {
            VirtualAiPeer.InjectFromBotActive(new ExitingMerchantRoomMessage
            {
                Location = VirtualAiPeer.GetCurrentRunLocation(),
            });
        }
        catch { }
    }

    // ==================== 7. TREASURE ROOM DRIVER ====================

    static void TickTreasure(RunManager rm, RunState rs, Player bot, Player host, long nowMs)
    {
        try
        {
            var trSync = rm.TreasureRoomRelicSynchronizer;
            if (trSync?.CurrentRelics == null || trSync.CurrentRelics.Count == 0) return;

            int curRound = FTreasureCurRound?.GetValue(trSync) is int r ? r : 0;
            if (_lastTreasureRoundVoted == curRound) return;

            var botVote = trSync.GetPlayerVote(bot);
            if (botVote != null && botVote.voteReceived)
            {
                _lastTreasureRoundVoted = curRound;
                return;
            }

            int? chosenIdx = null;
            if (CoopCoordinator.Config.AiFollowHost)
            {
                var hostVote = trSync.GetPlayerVote(host);
                if (hostVote == null || !hostVote.voteReceived) return;

                if (hostVote.index.HasValue)
                {
                    if (trSync.CurrentRelics.Count == 1)
                    {
                        // Polite 1-relic skip: guarantees Host wins the single relic 100% without RPS!
                        chosenIdx = null;
                    }
                    else
                    {
                        var others = new List<RelicModel>();
                        var otherIndices = new List<int>();
                        for (int i = 0; i < trSync.CurrentRelics.Count; i++)
                        {
                            if (i == hostVote.index.Value) continue;
                            others.Add(trSync.CurrentRelics[i]);
                            otherIndices.Add(i);
                        }
                        chosenIdx = otherIndices[0];
                        if (others.Count > 1 && E2Ev3ModAdvisor.IsReadyFor2P)
                        {
                            try
                            {
                                var adv = E2Ev3ModAdvisor.EvaluateRelicChoice(rs, bot, others, "AI Treasure");
                                foreach (var o in adv.Options)
                                {
                                    if (o.Relic == null) continue;
                                    for (int k = 0; k < others.Count; k++)
                                        if (ReferenceEquals(others[k], o.Relic)) { chosenIdx = otherIndices[k]; goto Found; }
                                }
                            Found:;
                            }
                            catch { }
                        }
                    }
                }
                else
                {
                    // Host skipped -> let AI score and pick best relic!
                    chosenIdx = PickBestTreasureRelicIndex(rs, bot, trSync.CurrentRelics);
                }
            }
            else
            {
                chosenIdx = PickBestTreasureRelicIndex(rs, bot, trSync.CurrentRelics);
            }

            if (VirtualAiPeer.EnqueueBotAction(new PickRelicAction(bot, chosenIdx, curRound)))
            {
                _lastTreasureRoundVoted = curRound;
                _lastMacroActMs = nowMs;
            }
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Bot] TickTreasure err: {ex.Message}");
        }
    }

    static int PickBestTreasureRelicIndex(RunState rs, Player bot, IReadOnlyList<RelicModel> relics)
    {
        if (E2Ev3ModAdvisor.IsReadyFor2P)
        {
            try
            {
                var adv = E2Ev3ModAdvisor.EvaluateRelicChoice(rs, bot, relics, "AI Treasure");
                foreach (var o in adv.Options)
                {
                    if (o.Relic == null) continue;
                    for (int i = 0; i < relics.Count; i++)
                        if (ReferenceEquals(relics[i], o.Relic)) return i;
                }
            }
            catch { }
        }
        return 0;
    }

    // ==================== Shared OOC Potion Helper ====================

    static bool TryEnqueueOocPotion(Player bot, PotionModel pot)
    {
        if (pot == null || pot.IsQueued || pot.HasBeenRemovedFromState ||
            !pot.PassesCustomUsabilityCheck || pot.Usage != PotionUsage.AnyTime)
            return false;
        Creature? target = pot.TargetType is TargetType.Self or TargetType.AnyPlayer ? bot.Creature : null;
        if (!pot.IsValidTarget(target) && (target == null || !pot.IsValidTarget(null)))
            return false;
        return VirtualAiPeer.EnqueueBotAction(new UsePotionAction(pot, target, isCombatInProgress: false));
    }
}
