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
///   1. Combat: executes STSN-2P joint decisions (play card, use potion, end turn) with human-readable pacing.
///   2. Rewards: automatically collects gold/relics/good potions/card rewards and skips unwanted leftovers.
///   3. Map voting: Follow Host (default) or AI Autonomous mode (live-toggleable in HUD).
///   4. Events: Shared events (Follow Host or Autonomous) + Independent events (AI neural scoring).
///   5. Rest Site: Rest / Smith / Mend (heals human Host when low!) / Dig / Lift / Recall + safe skip.
///   6. Merchant: buys best cards/relics/potions/removal then sends ExitingMerchantRoomMessage.
///   7. Treasure Room: Follow Host (politely takes the OTHER relic so Host is guaranteed their pick!) or Autonomous.
/// </summary>
public static class AiTeammateDriver
{
    static long _lastCombatActMs;
    static long _lastMacroActMs;
    static long _lastShopActMs;
    static int _lastCombatFloor = -1;
    static int _lastCombatRound = -1;

    // Room-scoped bookkeeping (reset automatically whenever RunLocation changes)
    static RunLocation _lastLoc;
    static bool _merchantDoneInRoom;
    static int _merchantPurchasesInRoom;
    static bool _restDoneInRoom;
    static int _lastEventPageVoted = -1;
    static int _lastEventStepCount;
    static long _lastEventStepMs;
    static int _lastTreasureRoundVoted = -1;
    static MapVote? _lastBotMapVote;
    static int _lastMapGenCount = -1;
    static MapLocation _lastMapSource;
    static int _activeRewardSetId = -1;
    static int _activeRewardStepIdx;
    static long _lastRewardStepMs;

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
        _lastCombatFloor = -1;
        _lastCombatRound = -1;
        _lastLoc = default;
        ResetRoomState();
    }

    static void ResetRoomState()
    {
        _merchantDoneInRoom = false;
        _merchantPurchasesInRoom = 0;
        _restDoneInRoom = false;
        _lastEventPageVoted = -1;
        _lastEventStepCount = 0;
        _lastEventStepMs = 0;
        _lastTreasureRoundVoted = -1;
        _activeRewardSetId = -1;
        _activeRewardStepIdx = 0;
        _lastRewardStepMs = 0;
    }

    /// <summary>
    /// Called every frame from CoopCoordinator.Tick() on Godot main thread when BotNetId is in the active 2P run.
    /// </summary>
    public static void Tick()
    {
        var rm = RunManager.Instance;
        var rs = rm?.DebugOnlyGetState();
        if (rm == null || rs == null || rs.Players.Count != 2) return;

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
                if (botEv != null && !botEv.IsFinished) botStillBusyInRoom = true;
            }
            catch { }
        }
        else if (room is RestSiteRoom)
        {
            if (nowMs - _lastMacroActMs >= 200)
                TickRestSite(rm, rs, bot, host, botSlot, curLoc, nowMs);
            if (!_restDoneInRoom) botStillBusyInRoom = true;
        }
        else if (room is MerchantRoom)
        {
            if (nowMs - _lastMacroActMs >= 200)
                TickMerchant(rm, rs, bot, curLoc, nowMs);
            if (!_merchantDoneInRoom) botStillBusyInRoom = true;
        }
        else if (room is TreasureRoom)
        {
            if (nowMs - _lastMacroActMs >= 200)
                TickTreasure(rm, rs, bot, host, nowMs);
            if (rm.TreasureRoomRelicSynchronizer?.CurrentRelics is { Count: > 0 } &&
                rm.TreasureRoomRelicSynchronizer.GetPlayerVote(bot)?.voteReceived != true)
                botStillBusyInRoom = true;
        }

        // 4. Map Voting (runs as soon as Bot finishes its room activity!)
        if (!botStillBusyInRoom)
            TickMapVote(rm, rs, bot, host, nowMs);
    }

    // ==================== 1. COMBAT DRIVER (STSN-2P) ====================

    static void TickCombat(RunManager rm, RunState rs, Player bot, Player host, int botSlot, long nowMs)
    {
        var cm = CombatManager.Instance;
        if (cm == null || !cm.IsInProgress || cm.IsEnemyTurnStarted) return;
        if (bot.Creature.IsDead || cm.IsPlayerReadyToEndTurn(bot)) return;

        var cs = (rs.CurrentRoom as CombatRoom)?.CombatState ?? cm.DebugOnlyGetState();
        if (cs == null || cs.CurrentSide != CombatSide.Player) return;

        if (rs.TotalFloor != _lastCombatFloor || cs.RoundNumber != _lastCombatRound)
        {
            _lastCombatFloor = rs.TotalFloor;
            _lastCombatRound = cs.RoundNumber;
            // Small natural pause at start of turn so draw animations finish cleanly
            _lastCombatActMs = nowMs + 200;
            return;
        }

        // Wait until ActionExecutor is completely idle (no card animation or choice mid-flight)
        if (rm.ActionExecutor != null && (rm.ActionExecutor.IsRunning || rm.ActionExecutor.CurrentlyRunningAction != null))
            return;

        int paceMs = Math.Clamp(CoopCoordinator.Config.AiPaceMs, 80, 1500);
        if (nowMs - _lastCombatActMs < paceMs) return;

        var dec = CoopCoordinator.GetLatestDecision();
        if (dec == null || dec.ActionKind == "wait" || dec.ActionKind == "error")
            return;

        // Wait politely when STSN-2P says the human Host should act first (unless Host already ended turn or is downed!)
        bool hostDone = host.Creature.IsDead || cm.IsPlayerReadyToEndTurn(host);
        if (dec.TargetSlot != botSlot && !hostDone)
            return;

        // Build candidate priority list for Bot: primary decision first (if botSlot), then Slot1/Slot0 pool!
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

        foreach (var cand in candidates)
        {
            if (TryExecuteBotCombatOption(rs, bot, liveEnemies, cand))
            {
                _lastCombatActMs = nowMs;
                return;
            }
        }

        // Fallback: if Host is already done and no valid bot play succeeded, end bot's turn cleanly so combat never stalls
        if (hostDone && candidates.Count > 0)
        {
            int turnNum = bot.PlayerCombatState?.TurnNumber ?? cs.RoundNumber;
            if (VirtualAiPeer.EnqueueBotAction(new EndPlayerTurnAction(bot, turnNum)))
                _lastCombatActMs = nowMs;
        }
    }

    static bool TryExecuteBotCombatOption(RunState rs, Player bot, List<Creature> liveEnemies, CoopOptionSnap opt)
    {
        if (opt.ActionKind == "end_turn" || opt.LocalActionId == 0)
        {
            int turnNum = bot.PlayerCombatState?.TurnNumber ?? 1;
            return VirtualAiPeer.EnqueueBotAction(new EndPlayerTurnAction(bot, turnNum));
        }

        Creature? ResolveTarget(int tIdx)
        {
            if (tIdx >= 0 && tIdx < liveEnemies.Count)
            {
                var en = liveEnemies[tIdx];
                return en.IsAlive ? en : liveEnemies.FirstOrDefault(e => e.IsAlive);
            }
            if (tIdx >= 100 && tIdx < 100 + rs.Players.Count)
                return rs.Players[tIdx - 100].Creature;
            return null;
        }

        if (opt.ActionKind == "play_card" || opt.ActionKind == "play_card_ally")
        {
            var hand = bot.PlayerCombatState?.Hand?.Cards;
            if (hand == null || opt.HandIndex < 0 || opt.HandIndex >= hand.Count) return false;
            var card = hand[opt.HandIndex];

            // Verify card identity matches snapshot (prevents stale shifted plays)
            int actualCid = !string.IsNullOrEmpty(card.Id?.Entry) && E2Ev3Ids.Cards.TryGetValue(card.Id.Entry, out int mc) ? mc : 0;
            if (opt.CardId > 0 && actualCid != opt.CardId) return false;

            if (!card.CanPlay(out _, out _)) return false;

            Creature? target = null;
            if (card.TargetType == TargetType.AnyEnemy)
            {
                target = ResolveTarget(opt.TargetIndex);
                if (target == null || !target.IsAlive) target = liveEnemies.FirstOrDefault(e => e.IsAlive);
                if (target == null) return false;
            }
            else if (card.TargetType == TargetType.AnyAlly || card.TargetType == TargetType.AnyPlayer)
            {
                target = ResolveTarget(opt.TargetIndex);
                if (target == null)
                    target = VirtualAiPeer.GetHostPlayer(rs)?.Creature ?? bot.Creature;
            }

            return VirtualAiPeer.EnqueueBotAction(new PlayCardAction(card, target));
        }

        if (opt.ActionKind == "use_potion" || opt.ActionKind == "use_potion_ally")
        {
            int pSlot = -1;
            int aid = opt.LocalActionId;
            if (aid >= 61 && aid <= 78) pSlot = (aid - 61) / 6;
            else if (aid >= 100 && aid <= 111) pSlot = 3 + (aid - 100) / 6;
            else if (aid >= 420 && aid <= 449) pSlot = 5 + (aid - 420) / 6;
            else if (aid >= 480 && aid <= 489) pSlot = aid - 480;
            if (pSlot < 0 || pSlot >= bot.PotionSlots.Count) return false;

            var pot = bot.PotionSlots[pSlot];
            if (pot == null) return false;

            Creature? target = null;
            if (pot.TargetType == TargetType.AnyEnemy)
            {
                target = ResolveTarget(opt.TargetIndex) ?? liveEnemies.FirstOrDefault(e => e.IsAlive);
                if (target == null) return false;
            }
            else if (pot.TargetType == TargetType.AnyAlly || pot.TargetType == TargetType.AnyPlayer)
            {
                target = ResolveTarget(opt.TargetIndex) ?? bot.Creature;
            }

            return VirtualAiPeer.EnqueueBotAction(new UsePotionAction(pot, target, isCombatInProgress: true));
        }

        return false;
    }

    // ==================== 2. REWARDS DRIVER ====================

    static bool TickRewards(RunManager rm, RunState rs, Player bot, int botSlot, RunLocation curLoc, long nowMs)
    {
        try
        {
            var rSync = rm.RewardsSetSynchronizer;
            if (rSync == null || FRewardStates?.GetValue(rSync) is not IList states || botSlot >= states.Count)
                return false;

            object? botState = states[botSlot];
            if (botState == null) return false;
            var stackField = botState.GetType().GetField("rewardsStack", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
            if (stackField?.GetValue(botState) is not IList stack || stack.Count == 0)
            {
                _activeRewardSetId = -1;
                return false;
            }

            object? topState = stack[stack.Count - 1];
            if (topState == null) return false;
            var setField = topState.GetType().GetField("set", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
            var tcsField = topState.GetType().GetField("completionSource", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
            var tcs = tcsField?.GetValue(topState) as TaskCompletionSource;
            if (tcs != null && tcs.Task.IsCompleted) return false;

            if (setField?.GetValue(topState) is not RewardsSet rset) return false;

            if (nowMs - _lastRewardStepMs < 250) return true;
            _lastRewardStepMs = nowMs;

            if (_activeRewardSetId != rset.Id)
            {
                _activeRewardSetId = rset.Id;
                _activeRewardStepIdx = 0;
            }

            var rewards = rset.Rewards;
            while (_activeRewardStepIdx < rewards.Count)
            {
                int rIdx = _activeRewardStepIdx++;
                var rw = rewards[rIdx];
                if (rw == null) continue;

                bool shouldTake = rw switch
                {
                    GoldReward => true,
                    RelicReward => true,
                    CardReward => true, // AiTeammateChoiceResponder decides pick vs skip!
                    PotionReward => bot.HasOpenPotionSlots,
                    _ => true,
                };

                if (shouldTake)
                {
                    VirtualAiPeer.InjectFromBotActive(new RewardSelectedMessage
                    {
                        location = curLoc,
                        setId = rset.Id,
                        rewardIndex = rIdx,
                    });
                    return true;
                }
            }

            // All wanted rewards selected -> skip any remaining unwanted rewards (e.g. potion when slots full)
            VirtualAiPeer.InjectFromBotActive(new RewardSetSkippedMessage
            {
                location = curLoc,
                setId = rset.Id,
            });
            _activeRewardSetId = -1;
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
            }

            var hostVote = mapSync.GetVote(host);
            var curBotVote = mapSync.GetVote(bot);

            if (CoopCoordinator.Config.AiFollowHost)
            {
                // Follow Host mode: mirror Host's exact map vote (or withdrawal)!
                if (hostVote.HasValue)
                {
                    if (!_lastBotMapVote.HasValue || !_lastBotMapVote.Value.coord.Equals(hostVote.Value.coord) || _lastBotMapVote.Value.mapGenerationCount != gen)
                    {
                        var vote = new MapVote
                        {
                            coord = hostVote.Value.coord,
                            mapGenerationCount = gen,
                        };
                        if (VirtualAiPeer.EnqueueBotAction(new VoteForMapCoordAction(bot, source, vote)))
                        {
                            _lastBotMapVote = vote;
                            _lastMacroActMs = nowMs;
                        }
                    }
                }
                else if (curBotVote.HasValue || _lastBotMapVote.HasValue)
                {
                    // Host withdrew their vote -> bot also withdraws
                    if (VirtualAiPeer.EnqueueBotAction(new VoteForMapCoordAction(bot, source, null)))
                    {
                        _lastBotMapVote = null;
                        _lastMacroActMs = nowMs;
                    }
                }
            }
            else
            {
                // AI Autonomous mode: once map is travelable (or Host has voted), vote using AI model!
                bool mapOpenForTravel = NMapScreen.Instance is { IsOpen: true, IsTravelEnabled: true };
                if (!mapOpenForTravel && !hostVote.HasValue) return;
                if (curBotVote.HasValue && curBotVote.Value.mapGenerationCount == gen) return;
                if (_lastBotMapVote.HasValue && _lastBotMapVote.Value.mapGenerationCount == gen) return;

                MapCoord? bestCoord = null;
                if (E2Ev3ModAdvisor.IsReadyFor2P)
                {
                    try
                    {
                        var adv = E2Ev3ModAdvisor.EvaluateMap(rs, bot);
                        bestCoord = adv.Options.FirstOrDefault(o => o.MapPoint != null)?.MapPoint?.coord;
                    }
                    catch { }
                }
                if (!bestCoord.HasValue && hostVote.HasValue)
                    bestCoord = hostVote.Value.coord;
                if (!bestCoord.HasValue)
                {
                    var curPt = rs.CurrentMapPoint;
                    if (curPt != null && curPt.Children.Count > 0)
                        bestCoord = curPt.Children.First().coord;
                    else if (rs.Map?.StartingMapPoint != null)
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

    static void TickEvent(RunManager rm, RunState rs, Player bot, Player host, int botSlot, RunLocation curLoc, long nowMs)
    {
        try
        {
            var evSync = rm.EventSynchronizer;
            if (evSync == null) return;
            EventModel? botEv = null;
            try { botEv = evSync.GetEventForPlayer(bot); } catch { return; }
            if (botEv == null || botEv.IsFinished) return;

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

                if (chosenOpt.HasValue && chosenOpt.Value < (uint)opts.Count)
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
                // Independent event: wait if previous bot option task is still running
                if (FEventPlayerEvents?.GetValue(evSync) is IList peList && botSlot < peList.Count)
                {
                    var pe = peList[botSlot];
                    var taskField = pe?.GetType().GetField("lastOptionTask", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
                    if (taskField?.GetValue(pe) is Task prevTask && !prevTask.IsCompleted)
                        return;
                }

                // Special guard for FakeMerchant custom event (uses shop inventory before proceed)
                if (botEv is FakeMerchant fm && !fm.StartedFight && fm.Inventory != null)
                {
                    if (!_merchantDoneInRoom && TickShopInventory(rs, bot, fm.Inventory, curLoc, nowMs))
                        return;
                }

                // Avoid runaway loops on events with repeated pages
                if (_lastEventStepCount >= 16 || nowMs - _lastEventStepMs < 350) return;

                int bestIdx = PickBestEventOptionIndex(rs, bot, opts);
                if (bestIdx < 0 || bestIdx >= opts.Count) return;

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
                        if (!opts[i].IsLocked && ReferenceEquals(opts[i], o.EventOption))
                            return i;
                    }
                }
            }
            catch { }
        }
        for (int i = 0; i < opts.Count; i++)
            if (!opts[i].IsLocked) return i;
        return 0;
    }

    // ==================== 5. REST SITE DRIVER (WITH CARING MEND!) ====================

    static void TickRestSite(RunManager rm, RunState rs, Player bot, Player host, int botSlot, RunLocation curLoc, long nowMs)
    {
        if (_restDoneInRoom) return;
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

            // Caring Co-op AI: if human Host is injured (<55% HP) and Bot is healthy (>65% HP), prefer Mend!
            int bestIdx = -1;
            float hostHpRatio = host.Creature.MaxHp > 0 ? (float)host.Creature.CurrentHp / host.Creature.MaxHp : 1f;
            float botHpRatio = bot.Creature.MaxHp > 0 ? (float)bot.Creature.CurrentHp / bot.Creature.MaxHp : 1f;
            if (hostHpRatio < 0.55f && botHpRatio > 0.65f)
            {
                foreach (int idx in enabledIdx)
                {
                    if (options[idx] is MendRestSiteOption)
                    {
                        bestIdx = idx;
                        break;
                    }
                }
            }

            if (bestIdx < 0 && E2Ev3ModAdvisor.IsReadyFor2P)
            {
                try
                {
                    var adv = E2Ev3ModAdvisor.EvaluateRestSite(rs, bot, options, hasLeaveOverride: false);
                    if (adv != null)
                    {
                        foreach (var o in adv.Options)
                        {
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

            if (bestIdx < 0) bestIdx = enabledIdx[0];

            VirtualAiPeer.InjectFromBotActive(new OptionIndexChosenMessage
            {
                type = OptionIndexType.RestSite,
                optionIndex = (uint)bestIdx,
                location = curLoc,
            });
            _restDoneInRoom = true;
            _lastMacroActMs = nowMs;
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

    // ==================== 6. MERCHANT DRIVER ====================

    static void TickMerchant(RunManager rm, RunState rs, Player bot, RunLocation curLoc, long nowMs)
    {
        if (_merchantDoneInRoom) return;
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

    /// <summary>Returns true if bot is still shopping (bought an item or pacing), false when done shopping.</summary>
    static bool TickShopInventory(RunState rs, Player bot, MerchantInventory inv, RunLocation curLoc, long nowMs)
    {
        if (_merchantPurchasesInRoom >= 6) return false;
        if (nowMs - _lastShopActMs < 380) return true;

        MerchantEntry? chosen = null;
        if (E2Ev3ModAdvisor.IsReadyFor2P)
        {
            try
            {
                var adv = rs.CurrentRoom is MerchantRoom
                    ? E2Ev3ModAdvisor.EvaluateShop(rs, bot)
                    : E2Ev3ModAdvisor.EvaluateFakeShop(rs, bot, inv);
                var top = adv.Options.FirstOrDefault();
                if (top != null && !top.IsSkipOrDone && top.ShopEntry != null &&
                    top.ShopEntry.IsStocked && top.ShopEntry.EnoughGold && top.ShopEntry.Id.HasValue)
                {
                    chosen = top.ShopEntry;
                }
            }
            catch { }
        }

        if (chosen == null)
            return false;

        VirtualAiPeer.InjectFromBotActive(new MerchantEntryPurchasedMessage
        {
            id = chosen.Id!.Value,
            Location = curLoc,
        });
        _merchantPurchasesInRoom++;
        _lastShopActMs = nowMs;
        _lastMacroActMs = nowMs;
        return true;
    }

    public static void EnsureBotExitedMerchant()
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
                // Polite Follow-Host mode: wait for Host to choose their relic, then pick the OTHER relic
                // so Host wins their desired relic 100% of the time without losing rock-paper-scissors!
                var hostVote = trSync.GetPlayerVote(host);
                if (hostVote == null || !hostVote.voteReceived) return;

                if (trSync.CurrentRelics.Count >= 2 && hostVote.index.HasValue)
                {
                    // Pick best remaining relic other than Host's choice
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
                            var topRel = adv.Options.FirstOrDefault(o => o.Relic != null)?.Relic;
                            if (topRel != null)
                            {
                                for (int k = 0; k < others.Count; k++)
                                    if (ReferenceEquals(others[k], topRel)) { chosenIdx = otherIndices[k]; break; }
                            }
                        }
                        catch { }
                    }
                }
                else
                {
                    chosenIdx = 0;
                }
            }
            else
            {
                // AI Autonomous mode: pick best relic for Bot independently
                chosenIdx = 0;
                if (E2Ev3ModAdvisor.IsReadyFor2P)
                {
                    try
                    {
                        var adv = E2Ev3ModAdvisor.EvaluateRelicChoice(rs, bot, trSync.CurrentRelics, "AI Treasure");
                        var topRel = adv.Options.FirstOrDefault(o => o.Relic != null)?.Relic;
                        if (topRel != null)
                        {
                            for (int i = 0; i < trSync.CurrentRelics.Count; i++)
                                if (ReferenceEquals(trSync.CurrentRelics[i], topRel)) { chosenIdx = i; break; }
                        }
                    }
                    catch { }
                }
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
}
