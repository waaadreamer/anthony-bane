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
///   - Combat hand/pile/discover/upgrade/discard/exhaust selections
///   - Deck upgrade/remove/transform/enchant/generic selections
///   - Combat & event CardReward selections (including multi-pick & reroll loops)
///   - RelicSelectCmd selections
///   - Card bundle selections
///   - Campfire Mend teammate target selection (heals the human Host!)
///
/// Works by recording the exact legal choice context when STS2 enters the selection command
/// for BotNetId, then answering synchronously right before `WaitForRemoteChoice` awaits —
/// guaranteeing 100% legal choices, zero race conditions, and zero deadlocks.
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
    static readonly List<BotChoiceDescriptor> _activeStack = new();

    static readonly MethodInfo? MToNetResult =
        typeof(PlayerChoiceResult).GetMethod("ToNetResult", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
    static readonly PropertyInfo? PRestOptOwner =
        typeof(RestSiteOption).GetProperty("Owner", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);

    public static void Reset() => _activeStack.Clear();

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
                    harmony.Patch(m, prefix: H(nameof(OnCardSelectCmdPrefix)), postfix: H(nameof(OnChoiceTaskPostfix)));
                }
            }

            // 2. CardReward.OnSelect
            var crSelect = typeof(CardReward).GetMethod("OnSelect", bfInst);
            if (crSelect != null)
                harmony.Patch(crSelect, prefix: H(nameof(OnCardRewardSelectPrefix)), postfix: H(nameof(OnChoiceTaskPostfix)));

            // 3. RelicSelectCmd.FromChooseARelicScreen
            var relSel = typeof(RelicSelectCmd).GetMethod(nameof(RelicSelectCmd.FromChooseARelicScreen), bfStat);
            if (relSel != null)
                harmony.Patch(relSel, prefix: H(nameof(OnRelicSelectPrefix)), postfix: H(nameof(OnChoiceTaskPostfix)));

            // 4. MendRestSiteOption.OnSelect
            var mendSel = typeof(MendRestSiteOption).GetMethod("OnSelect", bfInst);
            if (mendSel != null)
                harmony.Patch(mendSel, prefix: H(nameof(OnMendSelectPrefix)), postfix: H(nameof(OnChoiceTaskPostfix)));

            // 5. PlayerChoiceSynchronizer.WaitForRemoteChoice -> answers BotNetId synchronously!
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

    static void OnCardSelectCmdPrefix(object[] __args, MethodBase __originalMethod, ref BotChoiceDescriptor? __state)
    {
        __state = null;
        if (!TryFindBotPlayer(__args, out _)) return;

        string mn = __originalMethod.Name;
        var ps = __originalMethod.GetParameters();
        var desc = new BotChoiceDescriptor { MethodName = mn };

        desc.Kind = mn switch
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
        };

        for (int i = 0; i < ps.Length && i < __args.Length; i++)
        {
            object? val = __args[i];
            if (val == null) continue;
            string pname = ps[i].Name ?? "";
            if (val is CardSelectorPrefs pr) desc.Prefs = pr;
            else if (val is List<CardCreationResult> ccr) desc.CreationResults = ccr;
            else if (val is IReadOnlyList<IReadOnlyList<CardModel>> bnd) desc.Bundles = bnd;
            else if (val is IReadOnlyList<CardModel> cmList) desc.Cards = cmList;
            else if (val is CardPile pile) desc.Pile = pile;
            else if (val is Func<CardModel, bool> f) desc.Filter = f;
            else if (val is Func<CardModel?, bool> nf) desc.NullableFilter = nf;
            else if (val is EnchantmentModel em) desc.Enchantment = em;
            else if (val is AbstractModel am && pname == "source") desc.Source = am;
            else if (val is int iv && pname == "amount") desc.EnchantmentAmount = iv;
            else if (val is bool bv && pname == "canSkip") desc.CanSkip = bv;
        }

        _activeStack.Add(desc);
        __state = desc;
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
        _activeStack.Add(desc);
        __state = desc;
    }

    static void OnRelicSelectPrefix(Player player, IReadOnlyList<RelicModel> relics, ref BotChoiceDescriptor? __state)
    {
        __state = null;
        if (player == null || !VirtualAiPeer.IsBotId(player.NetId)) return;
        var desc = new BotChoiceDescriptor
        {
            Kind = ChoiceKind.ChooseRelic,
            MethodName = nameof(RelicSelectCmd.FromChooseARelicScreen),
            Relics = relics,
        };
        _activeStack.Add(desc);
        __state = desc;
    }

    static void OnMendSelectPrefix(MendRestSiteOption __instance, ref BotChoiceDescriptor? __state)
    {
        __state = null;
        var owner = __instance != null ? PRestOptOwner?.GetValue(__instance) as Player : null;
        if (owner == null || !VirtualAiPeer.IsBotId(owner.NetId)) return;
        var desc = new BotChoiceDescriptor
        {
            Kind = ChoiceKind.MendPlayer,
            MethodName = "MendRestSiteOption.OnSelect",
        };
        _activeStack.Add(desc);
        __state = desc;
    }

    static void OnChoiceTaskPostfix(object? __result, BotChoiceDescriptor? __state)
    {
        if (__state == null) return;
        if (__result is Task t)
            _ = RemoveWhenDoneAsync(t, __state);
        else
            _activeStack.Remove(__state);
    }

    static async Task RemoveWhenDoneAsync(Task t, BotChoiceDescriptor desc)
    {
        try { await t; }
        catch { }
        finally { _activeStack.Remove(desc); }
    }

    static void WaitForRemoteChoicePrefix(Player player, uint choiceId)
    {
        if (player == null || !VirtualAiPeer.IsBotId(player.NetId)) return;

        try
        {
            var rs = RunManager.Instance?.DebugOnlyGetState();
            if (rs == null) return;

            BotChoiceDescriptor? desc = _activeStack.Count > 0 ? _activeStack[_activeStack.Count - 1] : null;
            if (desc != null && !desc.PersistentUntilTaskComplete)
                _activeStack.RemoveAt(_activeStack.Count - 1);

            PlayerChoiceResult choiceRes = EvaluateBotChoice(rs, player, desc);
            if (MToNetResult?.Invoke(choiceRes, null) is NetPlayerChoiceResult netRes)
            {
                VirtualAiPeer.InjectFromBotActive(new PlayerChoiceMessage
                {
                    choiceId = choiceId,
                    result = netRes,
                });
            }
            else
            {
                GD.PrintErr($"[Sts2CombatAI.Bot] PlayerChoiceResult.ToNetResult missing! choiceId={choiceId}");
            }
        }
        catch (Exception ex)
        {
            GD.PrintErr($"[Sts2CombatAI.Bot] WaitForRemoteChoicePrefix failed (choiceId={choiceId}): {ex}");
            // Safe fallback to prevent soft-lock
            try
            {
                var fb = PlayerChoiceResult.FromIndex(0);
                if (MToNetResult?.Invoke(fb, null) is NetPlayerChoiceResult netFb)
                    VirtualAiPeer.InjectFromBotActive(new PlayerChoiceMessage { choiceId = choiceId, result = netFb });
            }
            catch { }
        }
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
        var ctx = new ActiveSelectContext(
            desc.Prefs.Prompt?.LocTable,
            desc.Prefs.Prompt?.LocEntryKey,
            desc.MethodName,
            desc.Enchantment,
            desc.Source,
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
                        var topRel = adv.Options.FirstOrDefault(o => o.Relic != null)?.Relic;
                        if (topRel != null)
                        {
                            int found = IndexOfRef(rels, topRel);
                            if (found >= 0) bestIdx = found;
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

                int? chosenIdx = null;
                if (E2Ev3ModAdvisor.IsReadyFor2P)
                {
                    try
                    {
                        var adv = E2Ev3ModAdvisor.EvaluateCardOffersAnyCount(
                            rs, bot, cards, desc.CardRewardAlreadyPicked,
                            canSkip: cr!.CanSkip, canReroll: false, remainingPicks: 1, tag: "AI CardReward");
                        var top = adv.Options.FirstOrDefault();
                        if (top != null)
                        {
                            if (top.IsSkipOrDone && cr.CanSkip)
                            {
                                chosenIdx = null;
                            }
                            else if (top.Card != null)
                            {
                                int idx = cards.IndexOf(top.Card);
                                if (idx >= 0 && !desc.CardRewardAlreadyPicked.Contains(top.Card))
                                {
                                    chosenIdx = idx;
                                    desc.CardRewardAlreadyPicked.Add(top.Card);
                                }
                            }
                        }
                    }
                    catch { }
                }
                // If not skippable and nothing matched, pick first unpicked card
                if (!chosenIdx.HasValue && !(cr?.CanSkip ?? true))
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
                        var top = adv.Options.FirstOrDefault();
                        if (top != null)
                        {
                            if (top.IsSkipOrDone && desc.CanSkip) bestIdx = -1;
                            else if (top.Card != null)
                            {
                                int idx = IndexOfRef(cards, top.Card);
                                if (idx >= 0) bestIdx = idx;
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
                        var top = adv.Options.FirstOrDefault();
                        if (top != null)
                        {
                            if (top.IsSkipOrDone && desc.CanSkip) bestIdx = -1;
                            else if (top.BundleIndex >= 0 && top.BundleIndex < bundles.Count) bestIdx = top.BundleIndex;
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

                for (int step = 0; step < maxSel; step++)
                {
                    bool canStopNow = picked.Count >= minSel;
                    int nextIdx = -1;
                    if (E2Ev3ModAdvisor.IsReadyFor2P)
                    {
                        try
                        {
                            var adv = inCombat
                                ? E2Ev3ModAdvisor.EvaluateCombatDiscover(rs, bot, cs!, cards, picked, canStopNow, ctx)
                                : E2Ev3ModAdvisor.EvaluateCardOffersAnyCount(rs, bot, cards, picked, canStopNow, false, maxSel - picked.Count, "AI Grid");
                            var top = adv.Options.FirstOrDefault();
                            if (top != null)
                            {
                                if (top.IsSkipOrDone && canStopNow) break;
                                if (top.Card != null)
                                {
                                    int idx = cards.IndexOf(top.Card);
                                    if (idx >= 0 && !pickedIdx.Contains(idx)) nextIdx = idx;
                                }
                            }
                        }
                        catch { }
                    }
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
                    if (inCombat && E2Ev3ModAdvisor.IsReadyFor2P)
                    {
                        try
                        {
                            var adv = E2Ev3ModAdvisor.EvaluateCombatHandSelect(rs, bot, cs!, picked, desc.Filter, desc.Prefs, ctx);
                            var top = adv.Options.FirstOrDefault();
                            if (top != null)
                            {
                                if (top.IsSkipOrDone && canStopNow) break;
                                if (top.Card != null && eligible.Contains(top.Card) && !picked.Contains(top.Card))
                                    nextCard = top.Card;
                            }
                        }
                        catch { }
                    }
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
                        var adv = E2Ev3ModAdvisor.EvaluateCombatHandSelect(rs, bot, cs!, Array.Empty<CardModel>(), c => c.IsUpgradable, prefs, ctx);
                        var top = adv.Options.FirstOrDefault(o => o.Card != null && eligible.Contains(o.Card));
                        if (top?.Card != null) best = top.Card;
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
                    if (inCombat && E2Ev3ModAdvisor.IsReadyFor2P)
                    {
                        try
                        {
                            var adv = E2Ev3ModAdvisor.EvaluateCombatPileSelect(rs, bot, cs!, eligible, desc.Pile, picked, desc.Prefs, ctx);
                            var top = adv.Options.FirstOrDefault();
                            if (top != null)
                            {
                                if (top.IsSkipOrDone && canStopNow) break;
                                if (top.Card != null && eligible.Contains(top.Card) && !picked.Contains(top.Card))
                                    nextCard = top.Card;
                            }
                        }
                        catch { }
                    }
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
                        ChoiceKind.DeckTransform => c.IsTransformable,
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

                int purposeOverride = desc.Kind switch
                {
                    ChoiceKind.DeckUpgrade => 0,
                    ChoiceKind.DeckRemoval => 1,
                    ChoiceKind.DeckTransform => 2,
                    ChoiceKind.DeckEnchant => 4,
                    _ => -1,
                };

                int minSel = Math.Clamp(desc.Prefs.MinSelect, 0, eligible.Count);
                int maxSel = Math.Clamp(Math.Max(minSel, desc.Prefs.MaxSelect), minSel, eligible.Count);
                var picked = new List<CardModel>(maxSel);

                for (int step = 0; step < maxSel; step++)
                {
                    bool canStopNow = picked.Count >= minSel;
                    CardModel? nextCard = null;
                    if (E2Ev3ModAdvisor.IsReadyFor2P)
                    {
                        try
                        {
                            var adv = E2Ev3ModAdvisor.EvaluateDeckSelect(
                                rs, bot, eligible, picked, purposeOverride,
                                desc.Enchantment, desc.EnchantmentAmount, desc.Prefs, ctx);
                            var top = adv.Options.FirstOrDefault();
                            if (top != null)
                            {
                                if (top.IsSkipOrDone && canStopNow) break;
                                if (top.Card != null && eligible.Contains(top.Card) && !picked.Contains(top.Card))
                                    nextCard = top.Card;
                            }
                        }
                        catch { }
                    }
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
