using System;
using System.Collections.Generic;
using System.Linq;
using System.Reflection;
using System.Threading.Tasks;
using Godot;
using HarmonyLib;
using MegaCrit.Sts2.Core.CardSelection;
using MegaCrit.Sts2.Core.Combat;
using MegaCrit.Sts2.Core.Commands;
using MegaCrit.Sts2.Core.Entities.CardRewardAlternatives;
using MegaCrit.Sts2.Core.Entities.Cards;
using MegaCrit.Sts2.Core.Entities.Multiplayer;
using MegaCrit.Sts2.Core.Entities.Players;
using MegaCrit.Sts2.Core.Entities.RestSite;
using MegaCrit.Sts2.Core.GameActions;
using MegaCrit.Sts2.Core.GameActions.Multiplayer;
using MegaCrit.Sts2.Core.Models;
using MegaCrit.Sts2.Core.Multiplayer.Messages.Game;
using MegaCrit.Sts2.Core.Rewards;
using MegaCrit.Sts2.Core.Rooms;
using MegaCrit.Sts2.Core.Runs;

namespace Sts2CombatAI.Coop;

/// <summary>
/// Deterministic, neural-scored responder for EVERY `PlayerChoiceSynchronizer.WaitForRemoteChoice`
/// triggered by the virtual AI Teammate (`VirtualAiPeer.BotNetId`):
///   - Exact `choiceId`-keyed binding via `ReserveChoiceId` postfix (immune to nested `CardSelectCmd`
///     delegation double-pushes, early exits, and async `HookPlayerChoiceContext` FIFO/LIFO interleaving).
///   - Calls public `PlayerChoiceResult.ToNetData()` directly (zero fragile reflection).
///   - Exact `DeckSelPurpose` mapping (1=Upgrade, 2/12=Remove, 3/6/7=Transform/Astrolabe/Claws, 5=Enchant).
///   - Full Driftwood reroll & Pael's Wing sacrifice support on `CardReward`.
///   - Full ranked option scanning + type-safe fallback so no choice can ever crash or soft-lock.
/// </summary>
public static class AiTeammateChoiceResponder
{
    enum ChoiceKind
    {
        ChooseACard,
        SimpleGridRewards,
        SimpleGrid,
        CombatPile,
        DeckUpgrade,
        DeckTransform,
        DeckEnchant,
        DeckRemoval,
        DeckGeneric,
        Hand,
        HandDiscard,
        HandUpgrade,
        ChooseBundle,
        CardReward,
        ChooseRelic,
        MendPlayer,
    }

    sealed class BotChoiceDescriptor
    {
        public ChoiceKind Kind;
        public string MethodName = "";
        public IReadOnlyList<CardModel>? Cards;
        public List<CardCreationResult>? CreationResults;
        public CardPile? Pile;
        public Func<CardModel, bool>? Filter;
        public Func<CardModel?, bool>? NullableFilter;
        public CardSelectorPrefs Prefs;
        public EnchantmentModel? Enchantment;
        public int EnchantmentAmount;
        public AbstractModel? Source;
        public bool CanSkip;
        public IReadOnlyList<IReadOnlyList<CardModel>>? Bundles;
        public CardReward? CardRewardObj;
        public readonly HashSet<CardModel> CardRewardAlreadyPicked = new();
        public IReadOnlyList<RelicModel>? Relics;
        public bool PersistentUntilTaskComplete;
    }

    static bool _hooksInstalled;

    // Synchronous entry depth merges delegating CardSelectCmd overloads (e.g. FromDeckForRemoval -> FromDeckGeneric,
    // FromHandForDiscard -> FromHand, FromCombatPile(4) -> FromCombatPile(5), FromDeckForEnchantment overloads)
    // into ONE descriptor without losing outer Kind/MethodName!
    static int _enterDepth;
    static BotChoiceDescriptor? _enteringDesc;
    static BotChoiceDescriptor? _activeCardRewardDesc;
    static readonly Dictionary<uint, BotChoiceDescriptor> _byChoiceId = new();

    static readonly PropertyInfo? PRestOptOwner =
        typeof(RestSiteOption).GetProperty("Owner", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);

    public static void Reset()
    {
        _enterDepth = 0;
        _enteringDesc = null;
        _activeCardRewardDesc = null;
        _byChoiceId.Clear();
    }

    public static void InstallHooks(Harmony harmony)
    {
        if (_hooksInstalled || harmony == null) return;
        _hooksInstalled = true;
        var bfStat = BindingFlags.Static | BindingFlags.NonPublic | BindingFlags.Public;
        var bfInst = BindingFlags.Instance | BindingFlags.NonPublic | BindingFlags.Public;
        HarmonyMethod H(string name) => new(typeof(AiTeammateChoiceResponder).GetMethod(name, BindingFlags.Static | BindingFlags.NonPublic)!);

        try
        {
            // 1. All CardSelectCmd public static methods
            foreach (var m in typeof(CardSelectCmd).GetMethods(bfStat).Where(m => !m.ContainsGenericParameters))
            {
                if (m.Name is nameof(CardSelectCmd.FromChooseACardScreen)
                    or nameof(CardSelectCmd.FromSimpleGridForRewards)
                    or nameof(CardSelectCmd.FromSimpleGrid)
                    or nameof(CardSelectCmd.FromCombatPile)
                    or nameof(CardSelectCmd.FromDeckForUpgrade)
                    or nameof(CardSelectCmd.FromDeckForTransformation)
                    or nameof(CardSelectCmd.FromDeckForEnchantment)
                    or nameof(CardSelectCmd.FromDeckForRemoval)
                    or nameof(CardSelectCmd.FromDeckGeneric)
                    or nameof(CardSelectCmd.FromHand)
                    or nameof(CardSelectCmd.FromHandForDiscard)
                    or nameof(CardSelectCmd.FromHandForUpgrade)
                    or nameof(CardSelectCmd.FromChooseABundleScreen))
                {
                    harmony.Patch(m, prefix: H(nameof(OnCardSelectCmdPrefix)), postfix: H(nameof(OnChoiceExitPostfix)));
                }
            }

            // 2. CardReward.OnSelect (persistent across multi-pick / reroll loops until Task completes!)
            var crSelect = typeof(CardReward).GetMethod("OnSelect", bfInst);
            if (crSelect != null)
                harmony.Patch(crSelect, prefix: H(nameof(OnCardRewardSelectPrefix)), postfix: H(nameof(OnCardRewardExitPostfix)));

            // 3. RelicSelectCmd.FromChooseARelicScreen
            var relSel = typeof(RelicSelectCmd).GetMethod(nameof(RelicSelectCmd.FromChooseARelicScreen), bfStat);
            if (relSel != null)
                harmony.Patch(relSel, prefix: H(nameof(OnRelicSelectPrefix)), postfix: H(nameof(OnChoiceExitPostfix)));

            // 4. MendRestSiteOption.OnSelect
            var mendSel = typeof(MendRestSiteOption).GetMethod("OnSelect", bfInst);
            if (mendSel != null)
                harmony.Patch(mendSel, prefix: H(nameof(OnMendSelectPrefix)), postfix: H(nameof(OnChoiceExitPostfix)));

            // 5. PlayerChoiceSynchronizer.ReserveChoiceId -> binds exact choiceId synchronously before any await!
            var reserveId = typeof(PlayerChoiceSynchronizer).GetMethod(nameof(PlayerChoiceSynchronizer.ReserveChoiceId), bfInst);
            if (reserveId != null)
                harmony.Patch(reserveId, postfix: H(nameof(ReserveChoiceIdPostfix)));

            // 6. PlayerChoiceSynchronizer.WaitForRemoteChoice -> answers BotNetId via choiceId lookup!
            var waitRemote = typeof(PlayerChoiceSynchronizer).GetMethod(nameof(PlayerChoiceSynchronizer.WaitForRemoteChoice), bfInst);
            if (waitRemote != null)
                harmony.Patch(waitRemote, prefix: H(nameof(WaitForRemoteChoicePrefix)));

            GD.Print("[Sts2CombatAI.Bot] AiTeammateChoiceResponder hooks installed successfully.");
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Bot] AiTeammateChoiceResponder.InstallHooks failed: {ex}");
        }
    }

    static bool TryFindBotPlayer(object[]? args, out Player? botPlayer)
    {
        botPlayer = null;
        if (args == null) return false;
        foreach (var a in args)
        {
            if (a is Player p && VirtualAiPeer.IsBotId(p.NetId))
            {
                botPlayer = p;
                return true;
            }
            if (a is IReadOnlyList<CardModel> cards && cards.Count > 0 && cards[0]?.Owner != null && VirtualAiPeer.IsBotId(cards[0].Owner.NetId))
            {
                botPlayer = cards[0].Owner;
                return true;
            }
        }
        return false;
    }

    static void OnCardSelectCmdPrefix(object[] __args, MethodBase __originalMethod, ref bool __state)
    {
        __state = false;
        if (!TryFindBotPlayer(__args, out _)) return;
        __state = true;

        string mn = __originalMethod.Name;
        var ps = __originalMethod.GetParameters();
        bool isOuter = _enterDepth == 0 || _enteringDesc == null;
        _enterDepth++;

        BotChoiceDescriptor desc;
        if (isOuter)
        {
            desc = new BotChoiceDescriptor
            {
                MethodName = mn,
                Kind = mn switch
                {
                    nameof(CardSelectCmd.FromChooseACardScreen) => ChoiceKind.ChooseACard,
                    nameof(CardSelectCmd.FromSimpleGridForRewards) => ChoiceKind.SimpleGridRewards,
                    nameof(CardSelectCmd.FromSimpleGrid) => ChoiceKind.SimpleGrid,
                    nameof(CardSelectCmd.FromCombatPile) => ChoiceKind.CombatPile,
                    nameof(CardSelectCmd.FromDeckForUpgrade) => ChoiceKind.DeckUpgrade,
                    nameof(CardSelectCmd.FromDeckForTransformation) => ChoiceKind.DeckTransform,
                    nameof(CardSelectCmd.FromDeckForEnchantment) => ChoiceKind.DeckEnchant,
                    nameof(CardSelectCmd.FromDeckForRemoval) => ChoiceKind.DeckRemoval,
                    nameof(CardSelectCmd.FromDeckGeneric) => ChoiceKind.DeckGeneric,
                    nameof(CardSelectCmd.FromHand) => ChoiceKind.Hand,
                    nameof(CardSelectCmd.FromHandForDiscard) => ChoiceKind.HandDiscard,
                    nameof(CardSelectCmd.FromHandForUpgrade) => ChoiceKind.HandUpgrade,
                    nameof(CardSelectCmd.FromChooseABundleScreen) => ChoiceKind.ChooseBundle,
                    _ => ChoiceKind.DeckGeneric,
                },
            };
            _enteringDesc = desc;
        }
        else
        {
            // Inner delegated overload: preserve outer Kind & MethodName, only enrich missing fields!
            desc = _enteringDesc!;
        }

        for (int i = 0; i < ps.Length && i < __args.Length; i++)
        {
            object? val = __args[i];
            if (val == null) continue;
            string pname = ps[i].Name ?? "";
            if (val is CardSelectorPrefs pr && isOuter) desc.Prefs = pr;
            else if (val is List<CardCreationResult> ccr && desc.CreationResults == null) desc.CreationResults = ccr.ToList();
            else if (val is IReadOnlyList<IReadOnlyList<CardModel>> bnd && desc.Bundles == null) desc.Bundles = bnd;
            else if (val is IReadOnlyList<CardModel> cmList && desc.Cards == null) desc.Cards = cmList.ToList();
            else if (val is CardPile pile && desc.Pile == null) desc.Pile = pile;
            else if (val is Func<CardModel, bool> f && desc.Filter == null) desc.Filter = f;
            else if (val is Func<CardModel?, bool> nf && desc.NullableFilter == null) desc.NullableFilter = nf;
            else if (val is EnchantmentModel em && desc.Enchantment == null) desc.Enchantment = em;
            else if (val is AbstractModel am && pname == "source" && desc.Source == null) desc.Source = am;
            else if (val is int iv && pname == "amount" && desc.EnchantmentAmount == 0) desc.EnchantmentAmount = iv;
            else if (val is bool bv && pname == "canSkip" && isOuter) desc.CanSkip = bv;
        }
    }

    static void OnRelicSelectPrefix(Player player, IReadOnlyList<RelicModel> relics, ref bool __state)
    {
        __state = false;
        if (player == null || !VirtualAiPeer.IsBotId(player.NetId)) return;
        __state = true;
        _enterDepth++;
        if (_enterDepth == 1 || _enteringDesc == null)
        {
            _enteringDesc = new BotChoiceDescriptor
            {
                Kind = ChoiceKind.ChooseRelic,
                MethodName = nameof(RelicSelectCmd.FromChooseARelicScreen),
                Relics = relics?.ToList(),
            };
        }
    }

    static void OnMendSelectPrefix(MendRestSiteOption __instance, ref bool __state)
    {
        __state = false;
        var owner = __instance != null ? PRestOptOwner?.GetValue(__instance) as Player : null;
        if (owner == null || !VirtualAiPeer.IsBotId(owner.NetId)) return;
        __state = true;
        _enterDepth++;
        if (_enterDepth == 1 || _enteringDesc == null)
        {
            _enteringDesc = new BotChoiceDescriptor
            {
                Kind = ChoiceKind.MendPlayer,
                MethodName = "MendRestSiteOption.OnSelect",
            };
        }
    }

    static void OnChoiceExitPostfix(bool __state)
    {
        if (!__state) return;
        _enterDepth = Math.Max(0, _enterDepth - 1);
        if (_enterDepth == 0)
            _enteringDesc = null;
    }

    static void OnCardRewardSelectPrefix(CardReward __instance, ref BotChoiceDescriptor? __state)
    {
        __state = null;
        if (__instance?.Player == null || !VirtualAiPeer.IsBotId(__instance.Player.NetId)) return;
        var desc = new BotChoiceDescriptor
        {
            Kind = ChoiceKind.CardReward,
            MethodName = "CardReward.OnSelect",
            CardRewardObj = __instance,
            CanSkip = __instance.CanSkip,
            PersistentUntilTaskComplete = true,
        };
        _activeCardRewardDesc = desc;
        __state = desc;
    }

    static void OnCardRewardExitPostfix(object? __result, BotChoiceDescriptor? __state)
    {
        if (__state == null) return;
        if (__result is Task t)
            _ = ClearCardRewardWhenDoneAsync(t, __state);
        else if (ReferenceEquals(_activeCardRewardDesc, __state))
            _activeCardRewardDesc = null;
    }

    static async Task ClearCardRewardWhenDoneAsync(Task t, BotChoiceDescriptor desc)
    {
        try { await t; }
        catch { }
        finally
        {
            if (ReferenceEquals(_activeCardRewardDesc, desc))
                _activeCardRewardDesc = null;
        }
    }

    static void ReserveChoiceIdPostfix(Player player, uint __result)
    {
        if (player == null || !VirtualAiPeer.IsBotId(player.NetId)) return;
        var desc = _enteringDesc ?? _activeCardRewardDesc;
        if (desc != null)
            _byChoiceId[__result] = desc;
    }

    static void WaitForRemoteChoicePrefix(Player player, uint choiceId)
    {
        if (player == null || !VirtualAiPeer.IsBotId(player.NetId)) return;

        BotChoiceDescriptor? desc = null;
        try
        {
            var rs = RunManager.Instance?.DebugOnlyGetState();
            if (rs == null) return;

            if (!_byChoiceId.Remove(choiceId, out desc))
                desc = _activeCardRewardDesc;

            PlayerChoiceResult choiceRes = EvaluateBotChoice(rs, player, desc);
            VirtualAiPeer.InjectFromBotActive(new PlayerChoiceMessage
            {
                choiceId = choiceId,
                result = choiceRes.ToNetData(),
            });
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Bot] WaitForRemoteChoicePrefix failed (choiceId={choiceId}, kind={desc?.Kind}): {ex}");
            try
            {
                var rs = RunManager.Instance?.DebugOnlyGetState();
                var fb = BuildTypeSafeFallback(rs, player, desc);
                VirtualAiPeer.InjectFromBotActive(new PlayerChoiceMessage
                {
                    choiceId = choiceId,
                    result = fb.ToNetData(),
                });
            }
            catch { }
        }
    }

    static PlayerChoiceResult BuildTypeSafeFallback(RunState? rs, Player bot, BotChoiceDescriptor? desc)
    {
        if (desc == null) return PlayerChoiceResult.FromIndex(0);
        return desc.Kind switch
        {
            ChoiceKind.MendPlayer => PlayerChoiceResult.FromPlayerId(VirtualAiPeer.GetHostPlayer(rs)?.NetId ?? bot.NetId),
            ChoiceKind.CardReward => PlayerChoiceResult.FromIndex((int?)null),
            ChoiceKind.ChooseACard or ChoiceKind.ChooseBundle or ChoiceKind.ChooseRelic => PlayerChoiceResult.FromIndex(desc.CanSkip ? -1 : 0),
            ChoiceKind.SimpleGrid or ChoiceKind.SimpleGridRewards => PlayerChoiceResult.FromIndexes(new List<int>()),
            ChoiceKind.Hand or ChoiceKind.HandDiscard or ChoiceKind.CombatPile => PlayerChoiceResult.FromMutableCombatCards(Array.Empty<CardModel>()),
            ChoiceKind.HandUpgrade => PlayerChoiceResult.FromMutableCombatCard(null),
            ChoiceKind.DeckUpgrade or ChoiceKind.DeckTransform or ChoiceKind.DeckEnchant or ChoiceKind.DeckRemoval or ChoiceKind.DeckGeneric
                => PlayerChoiceResult.FromMutableDeckCards(Array.Empty<CardModel>()),
            _ => PlayerChoiceResult.FromIndex(0),
        };
    }

    static PlayerChoiceResult EvaluateBotChoice(RunState rs, Player bot, BotChoiceDescriptor? desc)
    {
        if (desc == null)
        {
            GD.Print("[Sts2CombatAI.Bot] Unmatched WaitForRemoteChoice -> returning safe fallback index 0.");
            return PlayerChoiceResult.FromIndex(0);
        }

        var cs = (rs.CurrentRoom as CombatRoom)?.CombatState ?? CombatManager.Instance?.DebugOnlyGetState();
        bool inCombat = CombatManager.Instance?.IsInProgress == true && cs != null;
        var resolvedSrc = desc.Source
            ?? (AbstractModel?)E2Ev3ScreenHooks.GetActiveRelic(bot)
            ?? E2Ev3ScreenHooks.GetActivePotion(bot);
        var ctx = new ActiveSelectContext(
            desc.Prefs.Prompt?.LocTable,
            desc.Prefs.Prompt?.LocEntryKey,
            desc.MethodName,
            desc.Enchantment,
            resolvedSrc,
            desc.EnchantmentAmount,
            desc.Prefs.Cancelable);

        switch (desc.Kind)
        {
            case ChoiceKind.MendPlayer:
            {
                var host = VirtualAiPeer.GetHostPlayer(rs);
                ulong targetId = host?.NetId ?? bot.NetId;
                return PlayerChoiceResult.FromPlayerId(targetId);
            }

            case ChoiceKind.ChooseRelic:
            {
                var rels = desc.Relics;
                if (rels == null || rels.Count == 0) return PlayerChoiceResult.FromIndex(-1);
                int bestIdx = 0;
                if (E2Ev3ModAdvisor.IsReadyFor2P)
                {
                    try
                    {
                        var adv = E2Ev3ModAdvisor.EvaluateRelicChoice(rs, bot, rels, "AI Relic");
                        foreach (var o in adv.Options)
                        {
                            if (o.Relic == null) continue;
                            int found = IndexOfRef(rels, o.Relic);
                            if (found >= 0) { bestIdx = found; break; }
                        }
                    }
                    catch { }
                }
                return PlayerChoiceResult.FromIndex(bestIdx);
            }

            case ChoiceKind.CardReward:
            {
                var cr = desc.CardRewardObj;
                var cards = cr?.Cards?.ToList() ?? new List<CardModel>();
                if (cards.Count == 0) return PlayerChoiceResult.FromIndex((int?)null);

                var alts = CardRewardAlternative.Generate(cr!);
                int rerollAltIdx = -1;
                int sacrificeAltIdx = -1;
                for (int ai = 0; ai < alts.Count; ai++)
                {
                    string optId = (alts[ai].OptionId ?? "").ToUpperInvariant();
                    if (optId.Contains("REROLL")) rerollAltIdx = ai;
                    else if (optId.Contains("SACRIFICE")) sacrificeAltIdx = ai;
                }
                bool canReroll = cr!.CanReroll && rerollAltIdx >= 0;

                int? chosenIdx = null;
                bool decidedSkip = false;
                if (E2Ev3ModAdvisor.IsReadyFor2P)
                {
                    try
                    {
                        var adv = E2Ev3ModAdvisor.EvaluateCardOffersAnyCount(
                            rs, bot, cards, desc.CardRewardAlreadyPicked,
                            canSkip: cr.CanSkip, canReroll: canReroll, remainingPicks: 1, tag: "AI CardReward");
                        foreach (var o in adv.Options)
                        {
                            if (o.IsReroll && canReroll)
                            {
                                return PlayerChoiceResult.FromIndex(cards.Count + rerollAltIdx);
                            }
                            if (o.IsSkipOrDone && cr.CanSkip)
                            {
                                decidedSkip = true;
                                break;
                            }
                            if (o.Card != null)
                            {
                                int idx = cards.IndexOf(o.Card);
                                if (idx >= 0 && !desc.CardRewardAlreadyPicked.Contains(o.Card))
                                {
                                    chosenIdx = idx;
                                    desc.CardRewardAlreadyPicked.Add(o.Card);
                                    break;
                                }
                            }
                        }
                    }
                    catch { }
                }

                // When skipping while holding Pael's Wing, use SACRIFICE alternative for free relics!
                if (decidedSkip && !chosenIdx.HasValue)
                {
                    if (sacrificeAltIdx >= 0)
                        return PlayerChoiceResult.FromIndex(cards.Count + sacrificeAltIdx);
                    return PlayerChoiceResult.FromIndex((int?)null);
                }

                // If not skippable and nothing matched, pick first unpicked card
                if (!chosenIdx.HasValue && !cr.CanSkip)
                {
                    for (int i = 0; i < cards.Count; i++)
                    {
                        if (!desc.CardRewardAlreadyPicked.Contains(cards[i]))
                        {
                            chosenIdx = i;
                            desc.CardRewardAlreadyPicked.Add(cards[i]);
                            break;
                        }
                    }
                }
                else if (!chosenIdx.HasValue && sacrificeAltIdx >= 0)
                {
                    return PlayerChoiceResult.FromIndex(cards.Count + sacrificeAltIdx);
                }
                return PlayerChoiceResult.FromIndex(chosenIdx);
            }

            case ChoiceKind.ChooseACard:
            {
                var cards = desc.Cards;
                if (cards == null || cards.Count == 0) return PlayerChoiceResult.FromIndex(-1);
                int bestIdx = desc.CanSkip ? -1 : 0;
                if (E2Ev3ModAdvisor.IsReadyFor2P)
                {
                    try
                    {
                        var adv = inCombat
                            ? E2Ev3ModAdvisor.EvaluateCombatDiscover(rs, bot, cs!, cards, Array.Empty<CardModel>(), desc.CanSkip, ctx)
                            : E2Ev3ModAdvisor.EvaluateCardOffersAnyCount(rs, bot, cards, Array.Empty<CardModel>(), desc.CanSkip, false, 1, "AI ChooseCard");
                        foreach (var o in adv.Options)
                        {
                            if (o.IsSkipOrDone && desc.CanSkip) { bestIdx = -1; break; }
                            if (o.Card != null)
                            {
                                int idx = IndexOfRef(cards, o.Card);
                                if (idx >= 0) { bestIdx = idx; break; }
                            }
                        }
                    }
                    catch { }
                }
                return PlayerChoiceResult.FromIndex(bestIdx);
            }

            case ChoiceKind.ChooseBundle:
            {
                var bundles = desc.Bundles;
                if (bundles == null || bundles.Count == 0) return PlayerChoiceResult.FromIndex(-1);
                int bestIdx = desc.CanSkip ? -1 : 0;
                if (E2Ev3ModAdvisor.IsReadyFor2P)
                {
                    try
                    {
                        var adv = E2Ev3ModAdvisor.EvaluateBundles(rs, bot, bundles, desc.CanSkip);
                        foreach (var o in adv.Options)
                        {
                            if (o.IsSkipOrDone && desc.CanSkip) { bestIdx = -1; break; }
                            if (o.BundleIndex >= 0 && o.BundleIndex < bundles.Count) { bestIdx = o.BundleIndex; break; }
                        }
                    }
                    catch { }
                }
                return PlayerChoiceResult.FromIndex(bestIdx);
            }

            case ChoiceKind.SimpleGridRewards:
            case ChoiceKind.SimpleGrid:
            {
                var cards = desc.Kind == ChoiceKind.SimpleGridRewards
                    ? (desc.CreationResults?.Select(r => r.Card).ToList() ?? new List<CardModel>())
                    : (desc.Cards?.ToList() ?? new List<CardModel>());
                if (cards.Count == 0) return PlayerChoiceResult.FromIndexes(new List<int>());

                int minSel = Math.Clamp(desc.Prefs.MinSelect, 0, cards.Count);
                int maxSel = Math.Clamp(Math.Max(minSel, desc.Prefs.MaxSelect), minSel, cards.Count);
                var picked = new List<CardModel>(maxSel);
                var pickedIdx = new List<int>(maxSel);

                // Route SimpleGrid accurately: deck cards -> EvaluateDeckSelect; combat pile cards -> EvaluateCombatPileSelect!
                bool allInDeck = !inCombat && cards.All(c => c.Pile?.Type == PileType.Deck);
                CardPile? combatSrcPile = inCombat ? cards[0].Pile : null;
                bool allInCombatPile = inCombat && combatSrcPile != null &&
                    (combatSrcPile.Type == PileType.Draw || combatSrcPile.Type == PileType.Discard || combatSrcPile.Type == PileType.Exhaust) &&
                    cards.All(c => c.Pile == combatSrcPile);

                for (int step = 0; step < maxSel; step++)
                {
                    bool canStopNow = picked.Count >= minSel;
                    int nextIdx = -1;
                    bool stopNow = false;
                    if (E2Ev3ModAdvisor.IsReadyFor2P)
                    {
                        try
                        {
                            AdviceResult adv;
                            if (allInDeck)
                                adv = E2Ev3ModAdvisor.EvaluateDeckSelect(rs, bot, cards, picked, 0, desc.Enchantment, desc.EnchantmentAmount, desc.Prefs, ctx);
                            else if (allInCombatPile)
                                adv = E2Ev3ModAdvisor.EvaluateCombatPileSelect(rs, bot, cs!, cards, combatSrcPile, picked, desc.Prefs, ctx);
                            else if (inCombat)
                                adv = E2Ev3ModAdvisor.EvaluateCombatDiscover(rs, bot, cs!, cards, picked, canStopNow, ctx);
                            else
                                adv = E2Ev3ModAdvisor.EvaluateCardOffersAnyCount(rs, bot, cards, picked, canStopNow, false, maxSel - picked.Count, "AI Grid");

                            foreach (var o in adv.Options)
                            {
                                if (o.IsSkipOrDone && canStopNow) { stopNow = true; break; }
                                if (o.Card != null)
                                {
                                    int idx = cards.IndexOf(o.Card);
                                    if (idx >= 0 && !pickedIdx.Contains(idx)) { nextIdx = idx; break; }
                                }
                            }
                        }
                        catch { }
                    }
                    if (stopNow) break;
                    if (nextIdx < 0)
                    {
                        if (canStopNow) break;
                        for (int i = 0; i < cards.Count; i++)
                            if (!pickedIdx.Contains(i)) { nextIdx = i; break; }
                    }
                    if (nextIdx < 0) break;
                    pickedIdx.Add(nextIdx);
                    picked.Add(cards[nextIdx]);
                }
                return PlayerChoiceResult.FromIndexes(pickedIdx);
            }

            case ChoiceKind.Hand:
            case ChoiceKind.HandDiscard:
            {
                var handCards = bot.PlayerCombatState?.Hand?.Cards;
                if (handCards == null || handCards.Count == 0)
                    return PlayerChoiceResult.FromMutableCombatCards(Array.Empty<CardModel>());

                var eligible = new List<CardModel>();
                foreach (var c in handCards)
                    if (desc.Filter == null || desc.Filter(c)) eligible.Add(c);
                if (eligible.Count == 0)
                    return PlayerChoiceResult.FromMutableCombatCards(Array.Empty<CardModel>());

                int minSel = Math.Clamp(desc.Prefs.MinSelect, 0, eligible.Count);
                int maxSel = Math.Clamp(Math.Max(minSel, desc.Prefs.MaxSelect), minSel, eligible.Count);
                var picked = new List<CardModel>(maxSel);

                for (int step = 0; step < maxSel; step++)
                {
                    bool canStopNow = picked.Count >= minSel;
                    CardModel? nextCard = null;
                    bool stopNow = false;
                    if (inCombat && E2Ev3ModAdvisor.IsReadyFor2P)
                    {
                        try
                        {
                            var adv = E2Ev3ModAdvisor.EvaluateCombatHandSelect(rs, bot, cs!, picked, desc.Filter, desc.Prefs, ctx);
                            foreach (var o in adv.Options)
                            {
                                if (o.IsSkipOrDone && canStopNow) { stopNow = true; break; }
                                if (o.Card != null && eligible.Contains(o.Card) && !picked.Contains(o.Card))
                                {
                                    nextCard = o.Card;
                                    break;
                                }
                            }
                        }
                        catch { }
                    }
                    if (stopNow) break;
                    if (nextCard == null)
                    {
                        if (canStopNow) break;
                        nextCard = eligible.FirstOrDefault(c => !picked.Contains(c));
                    }
                    if (nextCard == null) break;
                    picked.Add(nextCard);
                }
                return PlayerChoiceResult.FromMutableCombatCards(picked);
            }

            case ChoiceKind.HandUpgrade:
            {
                var handCards = bot.PlayerCombatState?.Hand?.Cards;
                var eligible = handCards?.Where(c => c.IsUpgradable).ToList() ?? new List<CardModel>();
                if (eligible.Count == 0)
                    return PlayerChoiceResult.FromMutableCombatCard(null);

                CardModel? best = eligible[0];
                if (inCombat && E2Ev3ModAdvisor.IsReadyFor2P)
                {
                    try
                    {
                        var prefs = new CardSelectorPrefs(CardSelectorPrefs.UpgradeSelectionPrompt, 1);
                        var adv = E2Ev3ModAdvisor.EvaluateCombatHandSelect(
                            rs, bot, cs!, Array.Empty<CardModel>(), c => c.IsUpgradable, prefs, ctx, forceUpgrade: true);
                        foreach (var o in adv.Options)
                        {
                            if (o.Card != null && eligible.Contains(o.Card))
                            {
                                best = o.Card;
                                break;
                            }
                        }
                    }
                    catch { }
                }
                return PlayerChoiceResult.FromMutableCombatCard(best);
            }

            case ChoiceKind.CombatPile:
            {
                var pileCards = desc.Pile?.Cards;
                if (pileCards == null || pileCards.Count == 0)
                    return PlayerChoiceResult.FromMutableCombatCards(Array.Empty<CardModel>());

                var eligible = new List<CardModel>();
                foreach (var c in pileCards)
                    if (desc.Filter == null || desc.Filter(c)) eligible.Add(c);
                if (eligible.Count == 0)
                    return PlayerChoiceResult.FromMutableCombatCards(Array.Empty<CardModel>());

                int minSel = Math.Clamp(desc.Prefs.MinSelect, 0, eligible.Count);
                int maxSel = Math.Clamp(Math.Max(minSel, desc.Prefs.MaxSelect), minSel, eligible.Count);
                var picked = new List<CardModel>(maxSel);

                for (int step = 0; step < maxSel; step++)
                {
                    bool canStopNow = picked.Count >= minSel;
                    CardModel? nextCard = null;
                    bool stopNow = false;
                    if (inCombat && E2Ev3ModAdvisor.IsReadyFor2P)
                    {
                        try
                        {
                            var adv = E2Ev3ModAdvisor.EvaluateCombatPileSelect(rs, bot, cs!, eligible, desc.Pile, picked, desc.Prefs, ctx);
                            foreach (var o in adv.Options)
                            {
                                if (o.IsSkipOrDone && canStopNow) { stopNow = true; break; }
                                if (o.Card != null && eligible.Contains(o.Card) && !picked.Contains(o.Card))
                                {
                                    nextCard = o.Card;
                                    break;
                                }
                            }
                        }
                        catch { }
                    }
                    if (stopNow) break;
                    if (nextCard == null)
                    {
                        if (canStopNow) break;
                        nextCard = eligible.FirstOrDefault(c => !picked.Contains(c));
                    }
                    if (nextCard == null) break;
                    picked.Add(nextCard);
                }
                return PlayerChoiceResult.FromMutableCombatCards(picked);
            }

            case ChoiceKind.DeckUpgrade:
            case ChoiceKind.DeckTransform:
            case ChoiceKind.DeckEnchant:
            case ChoiceKind.DeckRemoval:
            case ChoiceKind.DeckGeneric:
            {
                var deckCards = desc.Cards ?? bot.Deck?.Cards;
                if (deckCards == null || deckCards.Count == 0)
                    return PlayerChoiceResult.FromMutableDeckCards(Array.Empty<CardModel>());

                var eligible = new List<CardModel>();
                foreach (var c in deckCards)
                {
                    if (c.Pile?.Type != PileType.Deck) continue;
                    bool ok = desc.Kind switch
                    {
                        ChoiceKind.DeckUpgrade => c.IsUpgradable,
                        ChoiceKind.DeckRemoval => c.IsRemovable,
                        ChoiceKind.DeckTransform => c.Type != CardType.Quest && c.IsTransformable,
                        ChoiceKind.DeckEnchant => desc.Enchantment == null || desc.Enchantment.CanEnchant(c),
                        _ => true,
                    };
                    if (!ok) continue;
                    if (desc.Filter != null && !desc.Filter(c)) continue;
                    if (desc.NullableFilter != null && !desc.NullableFilter(c)) continue;
                    eligible.Add(c);
                }
                if (eligible.Count == 0)
                    return PlayerChoiceResult.FromMutableDeckCards(Array.Empty<CardModel>());

                // EXACT E2Ev3SelectionAdvisor DeckSelPurpose mapping:
                //   0=auto-detect, 1=Upgrade, 2=Remove, 3=Transform, 4=Duplicate, 5=Enchant, 6=Astrolabe, 7=Claws, 12=Cancelable Combat Removal
                int purposeOverride = desc.Kind switch
                {
                    ChoiceKind.DeckUpgrade => 1,
                    ChoiceKind.DeckRemoval => (desc.Prefs.Cancelable && rs.CurrentRoom is CombatRoom) ? 12 : 2,
                    ChoiceKind.DeckTransform => 0, // auto-detect cleanly distinguishes Transform(3), Astrolabe(6), Claws(7) via GetActiveRelic(bot)!
                    ChoiceKind.DeckEnchant => 5,
                    _ => 0,
                };

                int minSel = Math.Clamp(desc.Prefs.MinSelect, 0, eligible.Count);
                int maxSel = Math.Clamp(Math.Max(minSel, desc.Prefs.MaxSelect), minSel, eligible.Count);
                var picked = new List<CardModel>(maxSel);

                for (int step = 0; step < maxSel; step++)
                {
                    bool canStopNow = picked.Count >= minSel;
                    CardModel? nextCard = null;
                    bool stopNow = false;
                    if (E2Ev3ModAdvisor.IsReadyFor2P)
                    {
                        try
                        {
                            var adv = E2Ev3ModAdvisor.EvaluateDeckSelect(
                                rs, bot, eligible, picked, purposeOverride,
                                desc.Enchantment, desc.EnchantmentAmount, desc.Prefs, ctx);
                            foreach (var o in adv.Options)
                            {
                                if (o.IsSkipOrDone && canStopNow) { stopNow = true; break; }
                                if (o.Card != null && eligible.Contains(o.Card) && !picked.Contains(o.Card))
                                {
                                    nextCard = o.Card;
                                    break;
                                }
                            }
                        }
                        catch { }
                    }
                    if (stopNow) break;
                    if (nextCard == null)
                    {
                        if (canStopNow) break;
                        nextCard = eligible.FirstOrDefault(c => !picked.Contains(c));
                    }
                    if (nextCard == null) break;
                    picked.Add(nextCard);
                }
                return PlayerChoiceResult.FromMutableDeckCards(picked);
            }

            default:
                return PlayerChoiceResult.FromIndex(0);
        }
    }

    static int IndexOfRef<T>(IReadOnlyList<T> list, T item) where T : class
    {
        for (int i = 0; i < list.Count; i++)
            if (ReferenceEquals(list[i], item)) return i;
        return -1;
    }
}
