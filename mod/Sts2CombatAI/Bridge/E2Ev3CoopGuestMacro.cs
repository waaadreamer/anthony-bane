using System;
using System.Collections.Generic;
using System.Linq;
using Godot;
using MegaCrit.Sts2.Core.CardSelection;
using MegaCrit.Sts2.Core.Combat;
using MegaCrit.Sts2.Core.Entities.CardRewardAlternatives;
using MegaCrit.Sts2.Core.Entities.Cards;
using MegaCrit.Sts2.Core.Entities.Merchant;
using MegaCrit.Sts2.Core.Entities.Players;
using MegaCrit.Sts2.Core.Entities.RestSite;
using MegaCrit.Sts2.Core.Events;
using MegaCrit.Sts2.Core.Map;
using MegaCrit.Sts2.Core.Models;
using MegaCrit.Sts2.Core.Models.Potions;
using MegaCrit.Sts2.Core.Nodes.Combat;
using MegaCrit.Sts2.Core.Nodes.Rooms;
using MegaCrit.Sts2.Core.Nodes.Screens;
using MegaCrit.Sts2.Core.Nodes.Screens.CardSelection;
using MegaCrit.Sts2.Core.Nodes.Screens.Map;
using MegaCrit.Sts2.Core.Rewards;
using MegaCrit.Sts2.Core.Rooms;
using MegaCrit.Sts2.Core.Runs;
using Sts2CombatAI.Coop;

namespace Sts2CombatAI;

/// <summary>
/// Full-run zero-model Thin-Guest Macro &amp; Modal Advisor bridge!
///   1. Guest calls `ExtractGuestScreenSnapshot` (zero neural models!) to capture whatever screen/overlay
///      is open on Guest's PC (Neow/Events, Map, Rewards, Card Reward, Relic Choice, Shop, Rest Site,
///      Treasure, Deck Upgrade/Remove/Transform/Enchant, In-Combat Hand Select).
///   2. Host calls `EvaluateGuestMacroOnHost` using Host's lockstep `rs.Players[1]` + Host's native C++
///      INT8 Unified 6-Char Foundation model (~5 ms pure CPU) and sends back ranked Top-4 + WinProb.
///   3. Guest calls `BindGuestMacroAdvice` to re-bind every option to Guest's live Godot/STS2 controls
///      for full Chinese Top-4 HUD, WinRateChart, and 60 FPS golden highlights on EVERY screen!
/// </summary>
public static unsafe partial class E2Ev3ModAdvisor
{
    static readonly object _guestMacroLock = new();

    // =========================================================================
    // 1. GUEST-SIDE: Extract lightweight UI snapshot (zero neural models!)
    // =========================================================================
    public static CoopGuestInfoMsg ExtractGuestScreenSnapshot(RunState s, Player me, long stateSeq)
    {
        var msg = new CoopGuestInfoMsg
        {
            PlayerNetId = me.NetId,
            StateSeq = stateSeq,
            Phase = s.CurrentRoom?.GetType().Name ?? "unknown",
            ScreenKind = "none",
            ReadyForCommand = true,
        };

        Control? topOv = GetVisibleTopOverlay();
        NPlayerHand? hand = (NCombatRoom.Instance ?? NEventRoom.Instance?.EmbeddedCombatRoom)?.Ui?.Hand;
        var sel = E2Ev3ScreenHooks.CurrentSelect;
        if (sel != null)
        {
            msg.ModalMethod = sel.Method;
            msg.ModalPromptKey = sel.PromptKey;
            msg.ModalCancelable = sel.Cancelable;
        }

        // 1a. Card Reward Selection overlay (NCardRewardSelectionScreen)
        if (topOv is NCardRewardSelectionScreen rewCardScr &&
            FRewardOpts?.GetValue(rewCardScr) is IReadOnlyList<CardCreationResult> rewOpts && rewOpts.Count > 0)
        {
            var offers = new List<CoopGuestOfferSnap>(rewOpts.Count);
            for (int i = 0; i < rewOpts.Count; i++)
            {
                var cm = rewOpts[i].Card;
                if (cm == null) continue;
                offers.Add(MakeCardOffer(i, "card", cm));
            }
            bool canReroll = false;
            if (FRewardExtra?.GetValue(rewCardScr) is IReadOnlyList<CardRewardAlternative> extras)
            {
                foreach (var ex in extras)
                {
                    string oid = (ex.OptionId ?? "").ToUpperInvariant();
                    if (oid.Contains("REROLL") || oid.Contains("DRIFTWOOD")) { canReroll = true; break; }
                }
            }
            msg.ScreenKind = "card_reward";
            msg.Phase = "card_reward";
            msg.CanSkip = true;
            msg.CanReroll = canReroll;
            msg.RemainingPicks = 1;
            msg.Offers = offers.ToArray();
            return msg;
        }

        // 1b. Choose-a-Card overlay (NChooseACardSelectionScreen: events, discoveries, etc.)
        if (topOv is NChooseACardSelectionScreen chooseCardScr &&
            FChooseCards?.GetValue(chooseCardScr) is IReadOnlyList<CardModel> chooseCards && chooseCards.Count > 0)
        {
            var offers = new List<CoopGuestOfferSnap>(chooseCards.Count);
            for (int i = 0; i < chooseCards.Count; i++)
                offers.Add(MakeCardOffer(i, "card", chooseCards[i]));
            bool inCombatNow = CombatManager.Instance?.IsInProgress == true;
            msg.ScreenKind = inCombatNow ? "combat_discover" : "card_reward";
            msg.Phase = "modal_select";
            msg.CanSkip = FChooseCanSkip?.GetValue(chooseCardScr) is true;
            msg.RemainingPicks = 1;
            msg.Offers = offers.ToArray();
            return msg;
        }

        // 1c. Multi-Relic Selection overlay (NChooseARelicSelection)
        if (topOv is NChooseARelicSelection relSelScr &&
            FChooseRelics?.GetValue(relSelScr) is IReadOnlyList<RelicModel> offeredRels && offeredRels.Count > 0)
        {
            var offers = new List<CoopGuestOfferSnap>(offeredRels.Count);
            for (int i = 0; i < offeredRels.Count; i++)
            {
                var rm = offeredRels[i];
                offers.Add(new CoopGuestOfferSnap
                {
                    Index = i,
                    Kind = "relic",
                    EntryKey = rm.Id?.Entry ?? "",
                    Id = RelicIdOf(rm),
                    Label = E2Ev3Loc.RelicName(rm),
                });
            }
            msg.ScreenKind = "relic_choice";
            msg.Phase = "modal_select";
            msg.Offers = offers.ToArray();
            return msg;
        }

        // 1c2. In-Combat Pile Card Selection overlay (Headbutt, LiquidMemories, Exhume, Seek, Hologram, etc.)
        if (topOv is NCombatPileCardSelectScreen pileScr)
        {
            var pileObj = FPilePile?.GetValue(pileScr) as CardPile;
            var pileFilter = FPileFilter?.GetValue(pileScr) as Func<CardModel, bool>;
            // NCombatPileCardSelectScreen initializes _cards empty and populates dynamically from _pile.Cards.Where(_filter)!
            var pileCards = (FGridCards?.GetValue(pileScr) as IReadOnlyList<CardModel>) ?? Array.Empty<CardModel>();
            if (pileCards.Count == 0 && pileObj != null)
                pileCards = (pileFilter != null ? pileObj.Cards.Where(pileFilter) : pileObj.Cards).ToList();
            if (pileCards.Count > 0)
            {
                var alreadySelP = FPileSelected?.GetValue(pileScr) as IEnumerable<CardModel>;
                CardSelectorPrefs prefsP = FPilePrefs?.GetValue(pileScr) is CardSelectorPrefs pp ? pp : default;
                var selSetP = alreadySelP != null
                    ? new HashSet<CardModel>(alreadySelP, ReferenceEqualityComparer.Instance)
                    : new HashSet<CardModel>(ReferenceEqualityComparer.Instance);
                if (prefsP.MaxSelect > 0 && selSetP.Count >= prefsP.MaxSelect)
                {
                    msg.ScreenKind = "confirm_select";
                    msg.Phase = "modal_select";
                    msg.Offers = Array.Empty<CoopGuestOfferSnap>();
                    return msg;
                }
                string pileKind = (pileObj?.Type.ToString() ?? "discard").ToLowerInvariant();
                var offersP = new List<CoopGuestOfferSnap>(pileCards.Count);
                for (int i = 0; i < pileCards.Count; i++)
                {
                    if (selSetP.Contains(pileCards[i])) continue;
                    offersP.Add(MakeCardOffer(i, pileKind, pileCards[i]));
                }
                msg.ScreenKind = "combat_pile_select";
                msg.Phase = "modal_select";
                msg.ModalPromptKey ??= prefsP.Prompt?.LocEntryKey;
                msg.CanSkip = prefsP.Cancelable || selSetP.Count >= prefsP.MinSelect;
                msg.RemainingPicks = Math.Max(1, prefsP.MaxSelect - selSetP.Count);
                msg.Offers = offersP.ToArray();
                return msg;
            }
        }

        // 1c3. Bundle Selection overlay (ScrollBoxes / Pack selections: NChooseABundleSelectionScreen)
        if (topOv is NChooseABundleSelectionScreen bundleScr &&
            FBundleList?.GetValue(bundleScr) is IReadOnlyList<IReadOnlyList<CardModel>> bundles && bundles.Count > 0)
        {
            var offersB = new List<CoopGuestOfferSnap>();
            for (int bi = 0; bi < bundles.Count; bi++)
            {
                foreach (var cm in bundles[bi])
                    offersB.Add(MakeCardOffer(bi, $"bundle_{bi}", cm));
            }
            msg.ScreenKind = "bundle_select";
            msg.Phase = "modal_select";
            msg.CanSkip = FBundleCanSkip?.GetValue(bundleScr) is true;
            msg.Offers = offersB.ToArray();
            return msg;
        }

        // 1d. Simple Card Select (out-of-combat e.g. RoomFullOfCheese 8-pick-2 -> card_reward; in-combat -> combat_discover)
        if (topOv is NSimpleCardSelectScreen simpleScr &&
            FGridCards?.GetValue(simpleScr) is IReadOnlyList<CardModel> simpleCards && simpleCards.Count > 0)
        {
            var alreadySelS = FSimpleSelected?.GetValue(simpleScr) as IEnumerable<CardModel>;
            CardSelectorPrefs prefsS = FSimplePrefs?.GetValue(simpleScr) is CardSelectorPrefs sp ? sp : default;
            var selSetS = alreadySelS != null
                ? new HashSet<CardModel>(alreadySelS, ReferenceEqualityComparer.Instance)
                : new HashSet<CardModel>(ReferenceEqualityComparer.Instance);
            if (prefsS.MaxSelect > 0 && selSetS.Count >= prefsS.MaxSelect)
            {
                msg.ScreenKind = "confirm_select";
                msg.Phase = "modal_select";
                msg.Offers = Array.Empty<CoopGuestOfferSnap>();
                return msg;
            }
            var offersS = new List<CoopGuestOfferSnap>(simpleCards.Count);
            for (int i = 0; i < simpleCards.Count; i++)
            {
                if (selSetS.Contains(simpleCards[i])) continue;
                offersS.Add(MakeCardOffer(i, "card", simpleCards[i]));
            }
            msg.ScreenKind = CombatManager.Instance?.IsInProgress == true ? "combat_discover" : "card_reward";
            msg.Phase = "modal_select";
            msg.CanSkip = prefsS.Cancelable || selSetS.Count >= prefsS.MinSelect;
            msg.RemainingPicks = Math.Max(1, prefsS.MaxSelect - selSetS.Count);
            msg.Offers = offersS.ToArray();
            return msg;
        }

        // 1d2. Deck Selection Modals (Smith/Upgrade, Remove, Transform, Enchant)
        if (topOv is NCardGridSelectionScreen gridScr &&
            FGridCards?.GetValue(gridScr) is IReadOnlyList<CardModel> gridCards && gridCards.Count > 0)
        {
            int purpose = -1;
            int enchId = 0;
            int enchAmt = 0;
            IEnumerable<CardModel>? alreadySel = null;
            CardSelectorPrefs prefs = default;
            if (topOv is NDeckUpgradeSelectScreen)
            {
                purpose = 1; // DSEL_UPGRADE = 1 (exact run_engine.hpp enum!)
                alreadySel = FDeckUpgSelected?.GetValue(topOv) as IEnumerable<CardModel>;
                if (FDeckUpgPrefs?.GetValue(topOv) is CardSelectorPrefs p) prefs = p;
            }
            else if (topOv is NDeckTransformSelectScreen)
            {
                purpose = E2Ev3ScreenHooks.ActiveRelic is MegaCrit.Sts2.Core.Models.Relics.Astrolabe ? 6
                    : (E2Ev3ScreenHooks.ActiveRelic is MegaCrit.Sts2.Core.Models.Relics.Claws ? 7 : 3); // DSEL_TRANSFORM = 3
                alreadySel = FDeckTrSelected?.GetValue(topOv) as IEnumerable<CardModel>;
                if (FDeckTrPrefs?.GetValue(topOv) is CardSelectorPrefs p) prefs = p;
            }
            else if (topOv is NDeckEnchantSelectScreen)
            {
                purpose = 5; // DSEL_ENCHANT = 5
                alreadySel = FDeckEnchSelected?.GetValue(topOv) as IEnumerable<CardModel>;
                if (FDeckEnchPrefs?.GetValue(topOv) is CardSelectorPrefs p) prefs = p;
                var ench = FDeckEnchModel?.GetValue(topOv) as EnchantmentModel ?? sel?.Enchantment;
                if (ench != null && E2Ev3Ids.Enchants.TryGetValue(ench.Id.Entry, out int eid))
                {
                    enchId = eid;
                    int rawAmt = FDeckEnchAmt?.GetValue(topOv) is int ea && ea > 0 ? ea : (sel?.EnchantmentAmount > 0 ? sel.EnchantmentAmount : ench.Amount);
                    enchAmt = Math.Clamp(Math.Max(1, rawAmt), 1, 255);
                }
            }
            else if (topOv is NDeckCardSelectScreen)
            {
                alreadySel = FDeckSelected?.GetValue(topOv) as IEnumerable<CardModel>;
                if (FDeckPrefs?.GetValue(topOv) is CardSelectorPrefs p) prefs = p;
                purpose = InferDeckPurpose(s, prefs, sel);
            }

            if (purpose > 0)
            {
                var selSet = alreadySel != null
                    ? new HashSet<CardModel>(alreadySel, ReferenceEqualityComparer.Instance)
                    : new HashSet<CardModel>(ReferenceEqualityComparer.Instance);
                if (prefs.MaxSelect > 0 && selSet.Count >= prefs.MaxSelect)
                {
                    msg.ScreenKind = "confirm_select";
                    msg.Phase = "modal_select";
                    msg.DeckSelectPurpose = purpose;
                    msg.Offers = Array.Empty<CoopGuestOfferSnap>();
                    return msg;
                }
                var offers = new List<CoopGuestOfferSnap>(gridCards.Count);
                for (int i = 0; i < gridCards.Count; i++)
                {
                    string cKind = selSet.Contains(gridCards[i]) ? "card_selected" : "card";
                    offers.Add(MakeCardOffer(i, cKind, gridCards[i]));
                }
                msg.ScreenKind = "deck_select";
                msg.Phase = "modal_select";
                msg.DeckSelectPurpose = purpose;
                msg.DeckSelectEnchantId = enchId;
                msg.DeckSelectEnchantAmt = enchAmt;
                msg.CanSkip = prefs.Cancelable || prefs.MinSelect == 0 || (sel?.Cancelable == true);
                msg.RemainingPicks = Math.Max(1, prefs.MaxSelect - selSet.Count);
                msg.Offers = offers.ToArray();
                return msg;
            }
        }

        // 1e. In-Combat Hand Selection modal (Armaments, TrueGrit+, Survivor, Acrobatics, GamblingChip, Purity, etc.)
        if (CombatManager.Instance?.IsInProgress == true && hand is { IsInCardSelection: true })
        {
            var alreadySelH = (FHandSelected?.GetValue(hand) as IEnumerable<CardModel>) ?? Array.Empty<CardModel>();
            CardSelectorPrefs prefsH = FHandPrefs?.GetValue(hand) is CardSelectorPrefs hp ? hp : default;
            var filterH = FHandFilter?.GetValue(hand) as Func<CardModel, bool>;
            var selSetH = new HashSet<CardModel>(alreadySelH, ReferenceEqualityComparer.Instance);
            if (prefsH.MaxSelect > 0 && selSetH.Count >= prefsH.MaxSelect)
            {
                msg.ScreenKind = "hand_confirm";
                msg.Phase = "modal_select";
                msg.Offers = Array.Empty<CoopGuestOfferSnap>();
                return msg;
            }
            var offersH = new List<CoopGuestOfferSnap>(10);
            var hCards = me.PlayerCombatState?.Hand?.Cards;
            if (hCards != null)
            {
                for (int i = 0; i < hCards.Count; i++)
                {
                    var hc = hCards[i];
                    if (selSetH.Contains(hc))
                    {
                        offersH.Add(MakeCardOffer(i, "hand_selected", hc));
                        continue;
                    }
                    bool ok = true;
                    try { if (filterH != null) ok = filterH(hc); } catch { }
                    if (!ok) continue;
                    offersH.Add(MakeCardOffer(i, "hand", hc));
                }
            }
            msg.ScreenKind = "hand_select";
            msg.Phase = "modal_select";
            msg.ModalPromptKey ??= prefsH.Prompt?.LocEntryKey;
            msg.CanSkip = prefsH.Cancelable || selSetH.Count >= prefsH.MinSelect;
            msg.RemainingPicks = Math.Max(1, prefsH.MaxSelect - selSetH.Count);
            msg.Offers = offersH.ToArray();
            return msg;
        }

        // 2. Map screen when visibly open & travelable (mirrors EvaluateCurrent priority!)
        EventModel? localEvChk = null;
        if (s.CurrentRoom is EventRoom evChk)
        {
            try { localEvChk = RunManager.Instance?.EventSynchronizer?.GetLocalEvent(); } catch { }
            localEvChk ??= evChk.LocalMutableEvent;
        }
        bool waitingOnLocalAncient = s.CurrentRoom is EventRoom evChk2 && !evChk2.IsPreFinished &&
            evChk2.CanonicalEvent is AncientEventModel &&
            localEvChk?.IsFinished != true;
        bool mapVisiblyTravelable =
            RunManager.Instance?.IsChangingRooms != true &&
            s.CurrentRoom != null &&
            NMapScreen.Instance is { IsOpen: true, IsTravelEnabled: true, IsTraveling: false } mapOpenScr &&
            mapOpenScr.IsVisibleInTree() &&
            !waitingOnLocalAncient;

        if (mapVisiblyTravelable && (topOv == null || topOv is NRewardsScreen))
        {
            msg.ScreenKind = "map";
            msg.Phase = "map";
            return msg;
        }

        // 3. Rewards screen overlay (NRewardsScreen)
        if (topOv is NRewardsScreen rewScr && FRewardsSet?.GetValue(rewScr) is RewardsSet rset)
        {
            var offers = new List<CoopGuestOfferSnap>();
            var liveRewards = GetVisibleRewardsList(rset, rewScr);
            for (int i = 0; i < liveRewards.Count; i++)
            {
                var rew = liveRewards[i];
                if (rew is GoldReward gr)
                {
                    offers.Add(new CoopGuestOfferSnap { Index = i, Kind = "gold", Price = gr.Amount, Label = E2Ev3Loc.T($"领取金币 (+{gr.Amount})", $"Take Gold (+{gr.Amount})") });
                }
                else if (rew is RelicReward rr && rr.Relic != null)
                {
                    offers.Add(new CoopGuestOfferSnap { Index = i, Kind = "relic", EntryKey = rr.Relic.Id?.Entry ?? "", Id = RelicIdOf(rr.Relic), Label = E2Ev3Loc.RelicName(rr.Relic) });
                }
                else if (rew is PotionReward pr && pr.Potion != null)
                {
                    offers.Add(new CoopGuestOfferSnap { Index = i, Kind = "potion", EntryKey = pr.Potion.Id?.Entry ?? "", Id = PotionIdOf(pr.Potion), Label = E2Ev3Loc.PotionName(pr.Potion) });
                }
                else if (rew is CardReward or SpecialCardReward)
                {
                    offers.Add(new CoopGuestOfferSnap { Index = i, Kind = "card_reward", Label = E2Ev3Loc.T("打开选牌奖励", "Open Card Reward") });
                }
                else if (rew.GetType().Name == "CardRemovalReward")
                {
                    offers.Add(new CoopGuestOfferSnap { Index = i, Kind = "remove_card", Label = E2Ev3Loc.T("打开删牌奖励", "Open Card Removal") });
                }
            }
            msg.ScreenKind = "rewards";
            msg.Phase = "rewards";
            msg.Offers = offers.ToArray();
            return msg;
        }

        // 4. Active Combat (handled by STSN-2P on Host!)
        if (CombatManager.Instance?.IsInProgress == true)
        {
            msg.ScreenKind = "combat";
            msg.Phase = "combat";
            return msg;
        }

        // 5. Merchant Shop room
        if (s.CurrentRoom is MerchantRoom)
        {
            var offers = new List<CoopGuestOfferSnap>();
            var inv = RunManager.Instance?.MerchantSynchronizer?.GetLocalInventory();
            if (inv != null)
            {
                int idx = 0;
                foreach (var entry in inv.AllEntries)
                {
                    int curIdx = idx++;
                    if (!entry.IsStocked) continue;
                    if (entry is MerchantCardEntry mce && mce.CreationResult?.Card is CardModel cm)
                    {
                        var o = MakeCardOffer(curIdx, "shop_card", cm);
                        o.Price = entry.Cost;
                        o.OnSale = mce.IsOnSale;
                        o.Colorless = cm.Pool?.Id.Entry?.Contains("COLORLESS", StringComparison.OrdinalIgnoreCase) == true;
                        offers.Add(o);
                    }
                    else if (entry is MerchantRelicEntry mre && mre.Model is RelicModel rm)
                    {
                        offers.Add(new CoopGuestOfferSnap { Index = curIdx, Kind = "shop_relic", EntryKey = rm.Id?.Entry ?? "", Id = RelicIdOf(rm), Price = entry.Cost, Label = E2Ev3Loc.RelicName(rm) });
                    }
                    else if (entry is MerchantPotionEntry mpe && mpe.Model is PotionModel pm)
                    {
                        offers.Add(new CoopGuestOfferSnap { Index = curIdx, Kind = "shop_potion", EntryKey = pm.Id?.Entry ?? "", Id = PotionIdOf(pm), Rarity = PotionRarityByte(pm), Price = entry.Cost, Label = E2Ev3Loc.PotionName(pm) });
                    }
                    else if (entry is MerchantCardRemovalEntry)
                    {
                        offers.Add(new CoopGuestOfferSnap { Index = curIdx, Kind = "shop_remove", Price = entry.Cost, Label = E2Ev3Loc.T($"删牌服务 ({entry.Cost}金)", $"Card Removal ({entry.Cost}g)") });
                    }
                }
            }
            msg.ScreenKind = "shop";
            msg.Phase = "shop";
            msg.Offers = offers.ToArray();
            return msg;
        }

        // 6a. FakeMerchant Event (6-relic fake shop vs FoulPotion fight)
        if (s.CurrentRoom is EventRoom evRmFake &&
            (localEvChk is MegaCrit.Sts2.Core.Models.Events.FakeMerchant || evRmFake.CanonicalEvent is MegaCrit.Sts2.Core.Models.Events.FakeMerchant) &&
            (localEvChk as MegaCrit.Sts2.Core.Models.Events.FakeMerchant)?.StartedFight != true)
        {
            var fInv = (localEvChk as MegaCrit.Sts2.Core.Models.Events.FakeMerchant)?.Inventory
                ?? RunManager.Instance?.MerchantSynchronizer?.GetLocalInventory();
            var fOffers = new List<CoopGuestOfferSnap>();
            if (fInv != null)
            {
                int idx = 0;
                foreach (var entry in fInv.AllEntries)
                {
                    int curIdx = idx++;
                    if (entry is MerchantRelicEntry mre && mre.IsStocked && mre.Model is RelicModel rm)
                    {
                        fOffers.Add(new CoopGuestOfferSnap
                        {
                            Index = curIdx,
                            Kind = "fake_relic",
                            EntryKey = rm.Id?.Entry ?? "",
                            Id = RelicIdOf(rm),
                            Price = mre.Cost,
                            Label = E2Ev3Loc.RelicName(rm),
                        });
                    }
                }
            }
            msg.ScreenKind = "fake_shop";
            msg.Phase = "fake_shop";
            msg.Offers = fOffers.ToArray();
            return msg;
        }

        // 6. Event / Ancient Room (Neow + all events! Include current option keys so multi-page Events trigger immediate re-eval!)
        if (s.CurrentRoom is EventRoom)
        {
            var evOffers = new List<CoopGuestOfferSnap>();
            var curEvOpts = localEvChk?.CurrentOptions;
            if (curEvOpts != null)
            {
                for (int i = 0; i < curEvOpts.Count; i++)
                {
                    var eo = curEvOpts[i];
                    evOffers.Add(new CoopGuestOfferSnap
                    {
                        Index = i,
                        Kind = "event",
                        EntryKey = eo.TextKey ?? "",
                        Upgraded = eo.IsLocked,
                    });
                }
            }
            msg.ScreenKind = "event";
            msg.Phase = "event";
            msg.Offers = evOffers.ToArray();
            return msg;
        }

        // 7. Rest Site Room
        if (s.CurrentRoom is RestSiteRoom rsRoom)
        {
            var offers = new List<CoopGuestOfferSnap>();
            var opts = rsRoom.Options ?? NRestSiteRoom.Instance?.Options;
            if (opts != null)
            {
                for (int i = 0; i < opts.Count; i++)
                {
                    var opt = opts[i];
                    if (!opt.IsEnabled) continue;
                    offers.Add(new CoopGuestOfferSnap
                    {
                        Index = i,
                        Kind = "rest",
                        EntryKey = opt.GetType().Name.ToUpperInvariant(),
                        Label = E2Ev3Loc.RestOptionName(opt, opt.GetType().Name, opt.GetType().Name),
                    });
                }
            }
            msg.ScreenKind = "rest";
            msg.Phase = "rest";
            msg.HasProceed = NRestSiteRoom.Instance?.ProceedButton?.IsEnabled == true;
            msg.Offers = offers.ToArray();
            return msg;
        }

        // 8. Treasure Room
        if (s.CurrentRoom is TreasureRoom)
        {
            var offers = new List<CoopGuestOfferSnap>();
            var trRoom = MegaCrit.Sts2.Core.Nodes.NRun.Instance?.TreasureRoom;
            bool chestEnabled = IsTreasureChestUnopened(trRoom);
            bool relicOpen = trRoom != null && GodotObject.IsInstanceValid(trRoom) && FTreasureRelicOpenAdv?.GetValue(trRoom) is true;
            bool proceedEn = trRoom != null && GodotObject.IsInstanceValid(trRoom) && trRoom.ProceedButton is { IsEnabled: true } pb && pb.IsVisibleInTree();
            if (chestEnabled && !relicOpen)
            {
                offers.Add(new CoopGuestOfferSnap { Index = 0, Kind = "open_chest", Label = E2Ev3Loc.T("点击宝箱", "Open Chest") });
            }
            else
            {
                var rels = RunManager.Instance?.TreasureRoomRelicSynchronizer?.CurrentRelics;
                if (rels != null && rels.Count > 0)
                {
                    for (int i = 0; i < rels.Count; i++)
                        offers.Add(new CoopGuestOfferSnap { Index = i, Kind = "relic", EntryKey = rels[i].Id?.Entry ?? "", Id = RelicIdOf(rels[i]), Label = E2Ev3Loc.RelicName(rels[i]) });
                }
            }
            msg.ScreenKind = "treasure";
            msg.Phase = "treasure";
            msg.HasProceed = proceedEn;
            msg.Offers = offers.ToArray();
            return msg;
        }

        return msg;
    }

    static CoopGuestOfferSnap MakeCardOffer(int idx, string kind, CardModel cm) => new()
    {
        Index = idx,
        Kind = kind,
        EntryKey = cm.Id?.Entry ?? "",
        Id = CardIdOf(cm),
        Upgraded = cm.IsUpgraded,
        EnchantId = EnchantIdOf(cm),
        EnchantAmt = EnchantAmtOf(cm),
        Rarity = CardRarityByte(cm),
        Label = CardLabel(cm),
    };

    public static AdviceResult? TryEvaluateGuestLocalCrystalSphere(Control? topOv)
    {
        if (topOv is MegaCrit.Sts2.Core.Nodes.Events.Custom.CrystalSphere.NCrystalSphereScreen csScr &&
            FCrystalEntity?.GetValue(csScr) is MegaCrit.Sts2.Core.Events.Custom.CrystalSphereEvent.CrystalSphereMinigame mg)
        {
            return EvaluateCrystalSphere(csScr, mg);
        }
        return null;
    }

    static int InferDeckPurpose(RunState s, CardSelectorPrefs prefs, ActiveSelectContext? sel)
    {
        // Exact C++ DeckSelectPurpose enum (run_engine.hpp:30-43):
        // 1=UPGRADE, 2=REMOVE, 3=TRANSFORM, 4=DUPLICATE, 5=ENCHANT, 6=ASTROLABE, 7=CLAWS,
        // 8=PAELS_TOOTH, 9=WOOD_CARVING, 10=AMALGAMATE_STRIKE, 11=AMALGAMATE_DEFEND, 12=REMOVE_OPT
        string src = (sel?.Source?.Id.Entry ?? "").ToUpperInvariant();
        string pk = (sel?.PromptKey ?? prefs.Prompt?.LocEntryKey ?? "").ToUpperInvariant();
        string pm = (sel?.Method ?? "").ToUpperInvariant();
        string evKey = ((s.CurrentRoom as EventRoom)?.CanonicalEvent?.Id.Entry ?? "").ToUpperInvariant();
        if (src.Contains("PAELS_TOOTH") || E2Ev3ScreenHooks.ActiveRelic is MegaCrit.Sts2.Core.Models.Relics.PaelsTooth || pk.Contains("PAELS_TOOTH")) return 8;
        if (evKey == "WOOD_CARVINGS") return 9;
        if (evKey == "AMALGAMATOR") return (pk.Contains("DEFEND") || pk.Contains("BLOCK")) ? 11 : 10;
        if (src.Contains("CLAWS") || E2Ev3ScreenHooks.ActiveRelic is MegaCrit.Sts2.Core.Models.Relics.Claws) return 7;
        if (src.Contains("DOLLY") || src.Contains("MIRROR") || E2Ev3ScreenHooks.ActiveRelic is MegaCrit.Sts2.Core.Models.Relics.DollysMirror || pk.Contains("DUP") || pm.Contains("DUP") || pk.Contains("CLONE")) return 4;
        if (pk.Contains("COMBAT_REWARD_CARD_REMOVAL") || (prefs.Cancelable && (pk.Contains("REMOV") || pm.Contains("REMOV")) && s.CurrentRoom is CombatRoom)) return 12;
        if (pk.Contains("REMOV") || pm.Contains("REMOV") || pk.Contains("PURGE")) return prefs.Cancelable ? 12 : 2;
        if (pk.Contains("TRANSFORM") || pm.Contains("TRANSFORM")) return (src.Contains("ASTROLABE") || E2Ev3ScreenHooks.ActiveRelic is MegaCrit.Sts2.Core.Models.Relics.Astrolabe) ? 6 : 3;
        if (pk.Contains("ENCHANT") || pm.Contains("ENCHANT") || sel?.Enchantment != null) return 5;
        if (pk.Contains("UPGRADE") || pm.Contains("UPGRADE") || pk.Contains("SMITH")) return 1;
        if (evKey == "MORPHIC_GROVE") return 3;
        if (s.CurrentRoom is MerchantRoom || evKey is "SPIRIT_GRAFTER" or "ZEN_WEAVER" or "WHISPERING_HOLLOW") return 2;
        return 2; // default DSEL_REMOVE
    }

    static List<Reward> GetVisibleRewardsList(RewardsSet rset, NRewardsScreen rewScr) =>
        ExtractRemainingRewards(rset, null, rewScr);

    // =========================================================================
    // 2. HOST-SIDE: Evaluate Guest's non-combat / modal screen on Host's CPU!
    // =========================================================================
    public static CoopActionCmdMsg? EvaluateGuestMacroOnHost(RunState s, Player guest, CoopGuestInfoMsg info, long stateSeq)
    {
        if (!IsReadyFor2P || s == null || guest == null || info == null) return null;
        string kind = (info.ScreenKind ?? "none").Trim().ToLowerInvariant();
        if (kind == "none" || kind == "combat") return null;

        lock (_guestMacroLock)
        {
            if (!SelectActiveNet(guest, out _)) return null;
            int guestSlot = (s.Players.Count > 1 && s.Players[0].NetId == guest.NetId) ? 0 : 1;

            var cmd = kind switch
            {
                "map" => ConvertAdviceToGuestCmd("map", EvaluateMap(s, guest), stateSeq),
                "event" => s.CurrentRoom is EventRoom ? ConvertEventAdviceToGuestCmd(s, guest, EvaluateEvent(s, guest), stateSeq) : null,
                "rest" => EvalGuestRestOnHost(s, guest, info, stateSeq),
                "shop" => EvalGuestShopOnHost(s, guest, info, stateSeq),
                "fake_shop" => EvalGuestFakeShopOnHost(s, guest, info, stateSeq),
                "treasure" => EvalGuestTreasureOnHost(s, guest, info, stateSeq),
                "rewards" => EvalGuestRewardsOnHost(s, guest, info, stateSeq),
                "card_reward" => EvalGuestCardRewardOnHost(s, guest, info, stateSeq),
                "bundle_select" => EvalGuestBundlesOnHost(s, guest, info, stateSeq),
                "relic_choice" => EvalGuestRelicChoiceOnHost(s, guest, info, stateSeq),
                "deck_select" => EvalGuestDeckSelectOnHost(s, guest, info, stateSeq),
                "hand_select" => EvalGuestHandSelectOnHost(s, guest, info, stateSeq),
                "combat_pile_select" => EvalGuestCombatPileSelectOnHost(s, guest, info, stateSeq),
                "combat_discover" => EvalGuestCombatDiscoverOnHost(s, guest, info, stateSeq),
                "confirm_select" => BuildMacroCmd("confirm_select", -1f, new[]
                {
                    new CoopOptionSnap
                    {
                        TargetSlot = guestSlot,
                        LocalActionId = 310,
                        ActionKind = "confirm",
                        IsSkipOrDone = true,
                        ActionProb = 1f,
                        DisplayLabel = E2Ev3Loc.T("确认提交选择", "Confirm Selection"),
                    }
                }, stateSeq),
                "hand_confirm" => BuildMacroCmd("hand_confirm", -1f, new[]
                {
                    new CoopOptionSnap
                    {
                        TargetSlot = guestSlot,
                        LocalActionId = 310,
                        ActionKind = "confirm",
                        IsSkipOrDone = true,
                        ActionProb = 1f,
                        DisplayLabel = E2Ev3Loc.T("确认提交手牌选择", "Confirm Hand Choice"),
                    }
                }, stateSeq),
                _ => null,
            };
            if (cmd != null)
            {
                cmd.TargetSlot = guestSlot;
                if (cmd.TopOptions != null)
                    foreach (var o in cmd.TopOptions) o.TargetSlot = guestSlot;
            }
            return cmd;
        }
    }

    static CoopActionCmdMsg? ConvertAdviceToGuestCmd(string screenKind, AdviceResult? res, long stateSeq)
    {
        if (res == null || res.Options.Count == 0) return null;
        int n = Math.Min(4, res.Options.Count);
        var tops = new CoopOptionSnap[n];
        for (int i = 0; i < n; i++)
        {
            var o = res.Options[i];
            tops[i] = new CoopOptionSnap
            {
                TargetSlot = 1,
                LocalActionId = o.EnvActId,
                ActionKind = o.MapPoint != null ? "map_node" : (o.PotionSlot >= 0 ? "use_potion" : screenKind),
                OptionIndex = i,
                MapCol = o.MapPoint?.coord.col ?? -1,
                MapRow = o.MapPoint?.coord.row ?? -1,
                IsSkipOrDone = o.IsSkipOrDone,
                IsReroll = o.IsReroll,
                IsChestOpen = o.IsChestOpen,
                PotionSlot = o.PotionSlot,
                ActionProb = Math.Clamp(o.Prob, 0f, 1f),
                DisplayLabel = o.Label,
            };
        }
        return BuildMacroCmd(screenKind, res.VWin, tops, stateSeq);
    }

    static CoopActionCmdMsg? ConvertEventAdviceToGuestCmd(RunState s, Player guest, AdviceResult? res, long stateSeq)
    {
        if (res == null || res.Options.Count == 0) return null;
        EventModel? evModel = null;
        try { evModel = RunManager.Instance?.EventSynchronizer?.GetEventForPlayer(guest); } catch { }
        var curOpts = evModel?.CurrentOptions;
        int n = Math.Min(4, res.Options.Count);
        var tops = new CoopOptionSnap[n];
        for (int i = 0; i < n; i++)
        {
            var o = res.Options[i];
            int optIdx = -1;
            if (o.EventOption != null && curOpts != null)
            {
                for (int j = 0; j < curOpts.Count; j++)
                    if (ReferenceEquals(curOpts[j], o.EventOption)) { optIdx = j; break; }
            }
            if (optIdx < 0 && o.EnvActId >= 119 && o.EnvActId <= 124) optIdx = o.EnvActId - 119;
            tops[i] = new CoopOptionSnap
            {
                TargetSlot = 1,
                LocalActionId = o.EnvActId,
                ActionKind = "event_opt",
                OptionIndex = optIdx,
                IsSkipOrDone = o.IsSkipOrDone,
                ActionProb = Math.Clamp(o.Prob, 0f, 1f),
                EntryKey = o.EventOption?.TextKey ?? "",
                DisplayLabel = o.Label,
            };
        }
        return BuildMacroCmd("event", res.VWin, tops, stateSeq);
    }

    static CoopActionCmdMsg? EvalGuestRestOnHost(RunState s, Player guest, CoopGuestInfoMsg info, long stateSeq)
    {
        var offers = info.Offers ?? Array.Empty<CoopGuestOfferSnap>();
        if (offers.Length == 0 && !info.HasProceed) return null;
        if (offers.Length == 0 && info.HasProceed)
        {
            return BuildMacroCmd("rest", -1f, new[]
            {
                new CoopOptionSnap
                {
                    TargetSlot = 1,
                    LocalActionId = 124,
                    ActionKind = "rest_opt",
                    OptionIndex = -1,
                    IsSkipOrDone = true,
                    ActionProb = 1f,
                    DisplayLabel = E2Ev3Loc.T("离开篝火", "Leave Rest Site"),
                }
            }, stateSeq);
        }

        LiveRunSyncState r = default;
        FillRunBase(s, guest, ref r, 5);
        var actLabels = new Dictionary<int, (string label, int optIdx)>();
        foreach (var o in offers)
        {
            string nm = (o.EntryKey ?? "").ToUpperInvariant();
            if (nm.Contains("HEAL")) actLabels[119] = (E2Ev3Loc.T("休息回血", "Rest (Heal)"), o.Index);
            else if (nm.Contains("SMITH")) actLabels[120] = (E2Ev3Loc.T("锻造升级", "Smith (Upgrade)"), o.Index);
            else if (nm.Contains("LIFT")) actLabels[121] = (E2Ev3Loc.T("举重 (+1 力量)", "Lift (+1 Str)"), o.Index);
            else if (nm.Contains("DIG")) actLabels[122] = (E2Ev3Loc.T("挖掘遗物", "Dig"), o.Index);
            else if (nm.Contains("COOK")) actLabels[123] = (E2Ev3Loc.T("烹饪", "Cook"), o.Index);
            else if (nm.Contains("KINDLE")) actLabels[125] = (E2Ev3Loc.T("点亮南瓜灯", "Kindle"), o.Index);
            else if (nm.Contains("CLONE")) actLabels[126] = (E2Ev3Loc.T("克隆卡牌", "Clone"), o.Index);
            else if (nm.Contains("HATCH")) actLabels[410] = (E2Ev3Loc.T("孵化鸟蛋", "Hatch"), o.Index);
            else if (nm.Contains("RESTORE")) actLabels[413] = (E2Ev3Loc.T("恢复 Wuppy", "Restore Wuppy"), o.Index);
            else if (nm.Contains("MEND")) actLabels[415] = (E2Ev3Loc.T("治疗队友", "Mend Ally"), o.Index);
        }
        if (info.HasProceed || actLabels.Count == 0)
            actLabels[124] = (E2Ev3Loc.T("离开篝火", "Leave Rest Site"), -1);

        if (offers.Length > 0 && info.HasProceed)
        {
            int usedMask = 0;
            if (!actLabels.ContainsKey(119)) usedMask |= 1;
            if (!actLabels.ContainsKey(120)) usedMask |= 2;
            if (!actLabels.ContainsKey(121)) usedMask |= 4;
            if (!actLabels.ContainsKey(122)) usedMask |= 8;
            if (!actLabels.ContainsKey(123)) usedMask |= 16;
            if (!actLabels.ContainsKey(125)) usedMask |= 32;
            if (!actLabels.ContainsKey(126)) usedMask |= 64;
            if (!actLabels.ContainsKey(410)) usedMask |= 128;
            if (!actLabels.ContainsKey(415)) r.rest_used_mask |= unchecked((int)0x80000000);
            r.rest_used_mask = (r.rest_used_mask & ~0xFF) | (usedMask & 0xFF);
        }

        SyncLiveRun(_rsPtr, s, guest, ref r, IntPtr.Zero, IntPtr.Zero);
        EvalMacroRunState(s, guest, 5, out _, out int nc, out float vWin);

        var list = new List<(float score, CoopOptionSnap snap)>();
        for (int k = 0; k < Math.Min(nc, 64); k++)
        {
            int act = _candActs[k];
            if (actLabels.TryGetValue(act, out var val))
            {
                list.Add((_candLogits[k], new CoopOptionSnap
                {
                    TargetSlot = 1,
                    LocalActionId = act,
                    ActionKind = "rest_opt",
                    OptionIndex = val.optIdx,
                    IsSkipOrDone = act == 124,
                    ActionProb = _candProbs[k],
                    DisplayLabel = val.label,
                }));
            }
        }
        list.Sort((a, b) => b.score.CompareTo(a.score));
        return list.Count > 0 ? BuildMacroCmd("rest", vWin, list.Take(4).Select(x => x.snap).ToArray(), stateSeq) : null;
    }

    static CoopActionCmdMsg? EvalGuestShopOnHost(RunState s, Player guest, CoopGuestInfoMsg info, long stateSeq)
    {
        var foul = TryCheckShopFoulPotion(s, guest);
        if (foul != null) return ConvertAdviceToGuestCmd("shop", foul, stateSeq);

        LiveRunSyncState r = default;
        FillRunBase(s, guest, ref r, 4);
        var actLabels = new Dictionary<int, (string label, int optIdx)>();
        int clsSlot = 0, clessSlot = 5, relSlot = 0, potSlot = 0;

        foreach (var o in info.Offers ?? Array.Empty<CoopGuestOfferSnap>())
        {
            if (o.Kind == "shop_card")
            {
                int slot = o.Colorless
                    ? (clessSlot < 7 ? clessSlot++ : (clsSlot < 5 ? clsSlot++ : -1))
                    : (clsSlot < 5 ? clsSlot++ : -1);
                if (slot >= 0)
                {
                    r.shop_card_ids[slot] = o.Id;
                    r.shop_card_upg[slot] = (byte)(o.Upgraded ? 1 : 0);
                    r.shop_card_ench_id[slot] = (byte)Math.Clamp(o.EnchantId, 0, 255);
                    r.shop_card_ench_amt[slot] = (byte)Math.Clamp(o.EnchantAmt, 0, 255);
                    r.shop_card_rarity[slot] = (byte)Math.Clamp(o.Rarity, 0, 3);
                    r.shop_card_colorless[slot] = (byte)(o.Colorless ? 1 : 0);
                    r.shop_card_on_sale[slot] = (byte)(o.OnSale ? 1 : 0);
                    r.shop_card_price[slot] = o.Price;
                    actLabels[127 + slot] = (E2Ev3Loc.T($"买牌: {o.Label} ({o.Price}金{(o.OnSale ? " 折" : "")})", $"Buy: {o.Label} ({o.Price}g)"), o.Index);
                }
            }
            else if (o.Kind == "shop_relic" && relSlot < 3)
            {
                r.shop_relic_ids[relSlot] = o.Id;
                r.shop_relic_price[relSlot] = o.Price;
                actLabels[134 + relSlot] = (E2Ev3Loc.T($"买遗物: {o.Label} ({o.Price}金)", $"Buy Relic: {o.Label} ({o.Price}g)"), o.Index);
                relSlot++;
            }
            else if (o.Kind == "shop_potion" && potSlot < 3)
            {
                r.shop_potion_ids[potSlot] = o.Id;
                r.shop_potion_rarity[potSlot] = (byte)Math.Clamp(o.Rarity, 0, 3);
                r.shop_potion_price[potSlot] = o.Price;
                actLabels[137 + potSlot] = (E2Ev3Loc.T($"买药水: {o.Label} ({o.Price}金)", $"Buy Potion: {o.Label} ({o.Price}g)"), o.Index);
                potSlot++;
            }
            else if (o.Kind == "shop_remove")
            {
                r.shop_remove_price = o.Price <= 0 ? -2 : o.Price;
                actLabels[140] = (E2Ev3Loc.T($"删牌服务 ({o.Price}金)", $"Card Removal ({o.Price}g)"), o.Index);
            }
        }
        for (int j = clsSlot; j < 5; j++) r.shop_card_sold[j] = 1;
        for (int j = clessSlot; j < 7; j++) r.shop_card_sold[j] = 1;
        for (int j = relSlot; j < 3; j++) r.shop_relic_sold[j] = 1;
        for (int j = potSlot; j < 3; j++) r.shop_potion_sold[j] = 1;
        if (r.shop_remove_price == 0) r.shop_remove_used_here = 1;
        actLabels[141] = (E2Ev3Loc.T("离开商店", "Leave Shop"), -1);

        SyncLiveRun(_rsPtr, s, guest, ref r, IntPtr.Zero, IntPtr.Zero);
        EvalMacroRunState(s, guest, 4, out _, out int nc, out float vWin);

        var list = new List<(float score, CoopOptionSnap snap)>();
        for (int k = 0; k < Math.Min(nc, 64); k++)
        {
            int act = _candActs[k];
            if (actLabels.TryGetValue(act, out var val))
            {
                list.Add((_candLogits[k], new CoopOptionSnap
                {
                    TargetSlot = 1,
                    LocalActionId = act,
                    ActionKind = "shop_item",
                    OptionIndex = val.optIdx,
                    IsSkipOrDone = act == 141,
                    ActionProb = _candProbs[k],
                    DisplayLabel = val.label,
                }));
            }
            else if ((act >= 400 && act <= 409) || (act >= 450 && act <= 459))
            {
                bool isDisc = act >= 450;
                int sl = isDisc ? (act - 450) : (act - 400);
                string pn = E2Ev3Loc.PotionName(sl < guest.PotionSlots.Count ? guest.PotionSlots[sl] : null, sl);
                string verb = isDisc ? E2Ev3Loc.T("丢弃药水", "Discard Potion") : E2Ev3Loc.T("使用药水", "Use Potion");
                list.Add((_candLogits[k], new CoopOptionSnap
                {
                    TargetSlot = 1,
                    LocalActionId = act,
                    ActionKind = "use_potion",
                    PotionSlot = sl,
                    ActionProb = _candProbs[k],
                    DisplayLabel = $"{verb}: {pn}",
                }));
            }
        }
        list.Sort((a, b) => b.score.CompareTo(a.score));
        return list.Count > 0 ? BuildMacroCmd("shop", vWin, list.Take(4).Select(x => x.snap).ToArray(), stateSeq) : null;
    }

    static CoopActionCmdMsg? EvalGuestFakeShopOnHost(RunState s, Player guest, CoopGuestInfoMsg info, long stateSeq)
    {
        var fakeRelIds = new int[6];
        var fakePrices = new int[6];
        var fakeSold = new byte[6] { 1, 1, 1, 1, 1, 1 };
        var actLabels = new Dictionary<int, (string label, int optIdx)>
        {
            [141] = (E2Ev3Loc.T("离开假商店", "Leave Fake Shop"), -1),
        };
        int slot = 0;
        foreach (var o in info.Offers ?? Array.Empty<CoopGuestOfferSnap>())
        {
            if (o.Kind == "fake_relic" && slot < 6)
            {
                fakeRelIds[slot] = o.Id;
                fakePrices[slot] = o.Price;
                fakeSold[slot] = 0;
                actLabels[127 + slot] = (E2Ev3Loc.T($"买假遗物: {o.Label} ({o.Price}金)", $"Buy Relic: {o.Label} ({o.Price}g)"), o.Index);
                slot++;
            }
        }
        int foulSlot = -1;
        PotionModel? foulPot = null;
        for (int sl = 0; sl < guest.PotionSlots.Count; sl++)
            if (guest.PotionSlots[sl] is FoulPotion fp) { foulSlot = sl; foulPot = fp; break; }
        if (foulSlot >= 0)
        {
            string fpName = E2Ev3Loc.PotionName(foulPot, foulSlot);
            actLabels[414] = (E2Ev3Loc.T($"扔 {fpName} 开战 (槽{foulSlot + 1})", $"Throw {fpName} to Fight (Slot {foulSlot + 1})"), -1);
        }

        LiveRunSyncState r = default;
        FillRunBase(s, guest, ref r, 4);
        SyncLiveRun(_rsPtr, s, guest, ref r, IntPtr.Zero, IntPtr.Zero);
        e2e_v2_set_fake_shop(_rsPtr, 1, fakeRelIds, fakePrices, fakeSold);
        EvalMacroRunState(s, guest, 4, out _, out int nc, out float vWin);

        var list = new List<(float score, CoopOptionSnap snap)>();
        for (int k = 0; k < Math.Min(nc, 64); k++)
        {
            int act = _candActs[k];
            if (actLabels.TryGetValue(act, out var val))
            {
                if (act == 414 && foulSlot >= 0)
                {
                    list.Add((_candLogits[k], new CoopOptionSnap
                    {
                        TargetSlot = 1,
                        LocalActionId = 400 + foulSlot,
                        ActionKind = "use_potion",
                        PotionSlot = foulSlot,
                        ActionProb = _candProbs[k],
                        DisplayLabel = val.label,
                    }));
                }
                else
                {
                    list.Add((_candLogits[k], new CoopOptionSnap
                    {
                        TargetSlot = 1,
                        LocalActionId = act,
                        ActionKind = "shop_item",
                        OptionIndex = val.optIdx,
                        IsSkipOrDone = act == 141,
                        ActionProb = _candProbs[k],
                        DisplayLabel = val.label,
                    }));
                }
            }
        }
        list.Sort((a, b) => b.score.CompareTo(a.score));
        return list.Count > 0 ? BuildMacroCmd("fake_shop", vWin, list.Take(4).Select(x => x.snap).ToArray(), stateSeq) : null;
    }

    static CoopActionCmdMsg? EvalGuestBundlesOnHost(RunState s, Player guest, CoopGuestInfoMsg info, long stateSeq)
    {
        var offers = info.Offers ?? Array.Empty<CoopGuestOfferSnap>();
        if (offers.Length == 0) return null;
        var groups = offers.GroupBy(o => o.Index).OrderBy(g => g.Key).ToList();
        var list = new List<(float score, CoopOptionSnap snap)>();
        float vWinOut = -1f;
        foreach (var grp in groups)
        {
            int bi = grp.Key;
            var cards = grp.ToList();
            LiveRunSyncState r = default;
            FillRunBase(s, guest, ref r, 3);
            int cnt = Math.Min(4, cards.Count);
            r.num_card_offers = cnt;
            for (int j = 0; j < cnt; j++)
            {
                var c = cards[j];
                r.offer_card_ids[j] = c.Id;
                r.offer_card_upg[j] = (byte)(c.Upgraded ? 1 : 0);
                r.offer_card_ench_id[j] = (byte)Math.Clamp(c.EnchantId, 0, 255);
                r.offer_card_ench_amt[j] = (byte)Math.Clamp(c.EnchantAmt, 0, 255);
                r.offer_card_rarity[j] = (byte)Math.Clamp(c.Rarity, 0, 3);
            }
            SyncLiveRun(_rsPtr, s, guest, ref r, IntPtr.Zero, IntPtr.Zero);
            EvalMacroRunState(s, guest, 3, out _, out int nc, out float vwB);
            vWinOut = vwB;
            float skipL = 0f;
            for (int k = 0; k < Math.Min(nc, 64); k++) if (_candActs[k] == 123) skipL = _candLogits[k];
            float sumMargin = 0f;
            for (int k = 0; k < Math.Min(nc, 64); k++)
            {
                int act = _candActs[k];
                if (act >= 119 && act < 119 + cnt) sumMargin += (_candLogits[k] - skipL);
            }
            string lbl = E2Ev3Loc.T($"组合 {bi + 1}: [{string.Join(", ", cards.Select(c => c.Label))}]", $"Bundle {bi + 1}: [{string.Join(", ", cards.Select(c => c.Label))}]");
            list.Add((sumMargin, new CoopOptionSnap
            {
                TargetSlot = 1,
                ActionKind = "bundle_pick",
                OptionIndex = bi,
                DisplayLabel = lbl,
            }));
        }
        if (info.CanSkip)
        {
            list.Add((0f, new CoopOptionSnap
            {
                TargetSlot = 1,
                ActionKind = "bundle_pick",
                OptionIndex = -1,
                IsSkipOrDone = true,
                DisplayLabel = E2Ev3Loc.T("跳过组合", "Skip Bundle"),
            }));
        }
        SoftmaxCoopOptions(list);
        list.Sort((a, b) => b.score.CompareTo(a.score));
        return list.Count > 0 ? BuildMacroCmd("bundle_select", vWinOut, list.Take(4).Select(x => x.snap).ToArray(), stateSeq) : null;
    }

    static CoopActionCmdMsg? EvalGuestTreasureOnHost(RunState s, Player guest, CoopGuestInfoMsg info, long stateSeq)
    {
        var offers = info.Offers ?? Array.Empty<CoopGuestOfferSnap>();
        if (offers.Length == 1 && offers[0].Kind == "open_chest")
        {
            return BuildMacroCmd("treasure", -1f, new[]
            {
                new CoopOptionSnap { TargetSlot = 1, ActionKind = "open_chest", IsChestOpen = true, ActionProb = 1f, DisplayLabel = E2Ev3Loc.T("点击宝箱", "Open Chest") }
            }, stateSeq);
        }
        if (offers.Length > 0) return EvalGuestRelicChoiceOnHost(s, guest, info, stateSeq, "treasure");
        if (info.HasProceed)
        {
            return BuildMacroCmd("treasure", -1f, new[]
            {
                new CoopOptionSnap { TargetSlot = 1, ActionKind = "proceed", IsSkipOrDone = true, ActionProb = 1f, DisplayLabel = E2Ev3Loc.T("离开宝箱房 / 继续", "Leave Treasure / Proceed") }
            }, stateSeq);
        }
        return null;
    }

    static CoopActionCmdMsg? EvalGuestRelicChoiceOnHost(RunState s, Player guest, CoopGuestInfoMsg info, long stateSeq, string screenKind = "relic_choice")
    {
        var offers = info.Offers ?? Array.Empty<CoopGuestOfferSnap>();
        if (offers.Length == 0) return null;

        var list = new List<(float score, CoopOptionSnap snap)>();
        float vWinOut = -1f;

        // Native 2P Joint 2-Relic Treasure Drafting via STSN-2P!
        if (s.Players.Count == 2 && CoopNativeCore.IsLoaded && offers.Length == 2)
        {
            LiveRunSyncState r2 = default;
            FillRunBase(s, guest, ref r2, 7);
            r2.offered_relic_id = offers[0].Id;
            SyncLiveRun(_rsPtr, s, guest, ref r2, IntPtr.Zero, IntPtr.Zero);
            EvalMacroRunState(s, guest, 7, out _, out int nc2, out float vw2, treasureRelicId0: offers[0].Id, treasureRelicId1: offers[1].Id);
            vWinOut = vw2;
            float l0 = 0f, l1 = 0f, p0 = 0.5f, p1 = 0.5f;
            bool got0 = false, got1 = false;
            for (int k = 0; k < Math.Min(nc2, 64); k++)
            {
                if (_candActs[k] == 490) { l0 = _candLogits[k]; p0 = _candProbs[k]; got0 = true; }
                else if (_candActs[k] == 491) { l1 = _candLogits[k]; p1 = _candProbs[k]; got1 = true; }
            }
            if (got0 && got1)
            {
                float sumP = Math.Max(1e-6f, p0 + p1);
                list.Add((l0, new CoopOptionSnap { TargetSlot = 1, LocalActionId = 490, ActionKind = "relic_pick", OptionIndex = offers[0].Index, IsSkipOrDone = false, ActionProb = p0 / sumP, DisplayLabel = $"{E2Ev3Loc.T("抢选", "Bid")}: {offers[0].Label}" }));
                list.Add((l1, new CoopOptionSnap { TargetSlot = 1, LocalActionId = 491, ActionKind = "relic_pick", OptionIndex = offers[1].Index, IsSkipOrDone = false, ActionProb = p1 / sumP, DisplayLabel = $"{E2Ev3Loc.T("抢选", "Bid")}: {offers[1].Label}" }));
                list.Sort((a, b) => b.score.CompareTo(a.score));
                return BuildMacroCmd(screenKind, vWinOut, list.Select(x => x.snap).ToArray(), stateSeq);
            }
        }

        foreach (var o in offers)
        {
            LiveRunSyncState r = default;
            FillRunBase(s, guest, ref r, 7); // PHASE_TREASURE
            r.offered_relic_id = o.Id;
            SyncLiveRun(_rsPtr, s, guest, ref r, IntPtr.Zero, IntPtr.Zero);
            EvalMacroRunState(s, guest, 7, out int bestAct, out int nc, out float vw, treasureRelicId0: o.Id, treasureRelicId1: 0);
            vWinOut = vw;
            float takeL = 0f, skipL = 0f;
            for (int k = 0; k < Math.Min(nc, 64); k++)
            {
                if (_candActs[k] == 119) takeL = _candLogits[k];
                else if (_candActs[k] == 120) skipL = _candLogits[k];
            }
            bool isTreasureBid = string.Equals(screenKind, "treasure", StringComparison.Ordinal);
            string verb = (isTreasureBid || bestAct == 119) ? E2Ev3Loc.T("领取", "Take") : E2Ev3Loc.T("跳过", "Skip");
            list.Add((takeL - skipL, new CoopOptionSnap
            {
                TargetSlot = 1,
                ActionKind = "relic_pick",
                OptionIndex = o.Index,
                // In 2P Treasure Room, players MUST bid on a relic (ProceedButton is disabled until voted)!
                IsSkipOrDone = !isTreasureBid && bestAct != 119,
                ActionProb = (isTreasureBid || bestAct == 119) ? 0.9f : 0.1f,
                DisplayLabel = $"{verb}: {o.Label} (Δ={takeL - skipL:+0.00;-0.00})",
            }));
        }
        list.Sort((a, b) => b.score.CompareTo(a.score));
        return BuildMacroCmd(screenKind, vWinOut, list.Take(4).Select(x => x.snap).ToArray(), stateSeq);
    }

    static CoopActionCmdMsg? EvalGuestRewardsOnHost(RunState s, Player guest, CoopGuestInfoMsg info, long stateSeq)
    {
        var offers = info.Offers ?? Array.Empty<CoopGuestOfferSnap>();
        var list = new List<(float score, CoopOptionSnap snap)>();
        float vWinOut = -1f;
        int heldPots = 0;
        foreach (var p in guest.PotionSlots) if (p != null) heldPots++;
        bool beltFull = heldPots >= guest.PotionSlots.Count;

        foreach (var o in offers)
        {
            if (o.Kind == "gold")
            {
                list.Add((100f, new CoopOptionSnap { TargetSlot = 1, ActionKind = "reward_btn", OptionIndex = o.Index, ActionProb = 1f, DisplayLabel = o.Label }));
            }
            else if (o.Kind == "card_reward")
            {
                list.Add((40f, new CoopOptionSnap { TargetSlot = 1, ActionKind = "reward_btn", OptionIndex = o.Index, ActionProb = 0.85f, DisplayLabel = o.Label }));
            }
            else if (o.Kind == "relic")
            {
                LiveRunSyncState r = default;
                FillRunBase(s, guest, ref r, 10);
                r.offered_relic_id = o.Id;
                SyncLiveRun(_rsPtr, s, guest, ref r, IntPtr.Zero, IntPtr.Zero);
                EvalMacroRunState(s, guest, 10, out int bestAct, out int nc, out float vw);
                vWinOut = vw;
                float takeL = 0f, skipL = 0f;
                for (int k = 0; k < Math.Min(nc, 64); k++)
                {
                    if (_candActs[k] == 119) takeL = _candLogits[k];
                    else if (_candActs[k] == 120) skipL = _candLogits[k];
                }
                bool want = bestAct == 119;
                string verb = want ? E2Ev3Loc.T("领取遗物", "Take Relic") : E2Ev3Loc.T("建议跳过遗物", "Skip Relic");
                list.Add((want ? 50f + (takeL - skipL) : -10f, new CoopOptionSnap
                {
                    TargetSlot = 1,
                    ActionKind = "reward_btn",
                    OptionIndex = o.Index,
                    IsSkipOrDone = !want,
                    ActionProb = want ? 0.9f : 0.1f,
                    DisplayLabel = $"{verb}: {o.Label} (Δ={takeL - skipL:+0.00;-0.00})",
                }));
            }
            else if (o.Kind == "potion")
            {
                LiveRunSyncState r = default;
                FillRunBase(s, guest, ref r, 8);
                r.offered_potion_id = o.Id;
                SyncLiveRun(_rsPtr, s, guest, ref r, IntPtr.Zero, IntPtr.Zero);
                EvalMacroRunState(s, guest, 8, out int bestAct, out _, out float vw);
                vWinOut = vw;
                bool want = bestAct != 142;
                int potSlot = (bestAct >= 460 && bestAct <= 469) ? bestAct - 460
                            : ((bestAct >= 400 && bestAct <= 409) ? bestAct - 400
                            : ((bestAct >= 143 && bestAct <= 147) ? bestAct - 143 : -1));
                string lbl = want
                    ? (beltFull && potSlot >= 0
                        ? E2Ev3Loc.T($"换药水(槽{potSlot + 1}) → {o.Label}", $"Swap Slot {potSlot + 1} → {o.Label}")
                        : E2Ev3Loc.T($"领取药水: {o.Label}", $"Take Potion: {o.Label}"))
                    : E2Ev3Loc.T($"跳过药水: {o.Label}", $"Skip Potion: {o.Label}");
                list.Add((want ? 30f : -5f, new CoopOptionSnap
                {
                    TargetSlot = 1,
                    ActionKind = "reward_btn",
                    OptionIndex = o.Index,
                    PotionSlot = beltFull && want ? potSlot : -1,
                    IsSkipOrDone = !want,
                    ActionProb = want ? 0.85f : 0.15f,
                    DisplayLabel = lbl,
                }));
            }
            else if (o.Kind == "remove_card")
            {
                LiveRunSyncState r = default;
                FillRunBase(s, guest, ref r, 9);
                r.deck_sel_purpose = 12; // DSEL_REMOVE_OPT
                r.deck_sel_remaining = 1;
                SyncLiveRun(_rsPtr, s, guest, ref r, IntPtr.Zero, IntPtr.Zero);
                EvalMacroRunState(s, guest, 9, out int bestAct, out _, out float vw);
                vWinOut = vw;
                bool want = bestAct != 412;
                list.Add((want ? 38f : -8f, new CoopOptionSnap
                {
                    TargetSlot = 1,
                    ActionKind = "reward_btn",
                    OptionIndex = o.Index,
                    IsSkipOrDone = !want,
                    ActionProb = want ? 0.85f : 0.15f,
                    DisplayLabel = want ? o.Label : E2Ev3Loc.T("建议跳过删牌奖励", "Skip Card Removal"),
                }));
            }
        }
        list.Sort((a, b) => b.score.CompareTo(a.score));
        if (list.Count == 0 || list[0].snap.IsSkipOrDone)
        {
            list.Insert(0, (1f, new CoopOptionSnap
            {
                TargetSlot = 1,
                ActionKind = "proceed",
                IsSkipOrDone = true,
                ActionProb = 0.9f,
                DisplayLabel = E2Ev3Loc.T("继续 / 跳过剩余战利品", "Proceed / Skip Remaining"),
            }));
        }
        return BuildMacroCmd("rewards", vWinOut, list.Take(4).Select(x => x.snap).ToArray(), stateSeq);
    }

    static CoopActionCmdMsg? EvalGuestCardRewardOnHost(RunState s, Player guest, CoopGuestInfoMsg info, long stateSeq)
    {
        var offers = info.Offers ?? Array.Empty<CoopGuestOfferSnap>();
        if (offers.Length == 0) return null;

        int guestSlot = (s.Players.Count > 1 && s.Players[0].NetId == guest.NetId) ? 0 : 1;
        var raw = new List<(float score, CoopOptionSnap snap)>();
        float vWinOut = -1f;

        // Primary path: native STSN-2P INT8 Card Reward evaluation (knows ALL 43 MP cards + teammate synergy!)
        if (s.Players.Count == 2 && CoopNativeCore.IsLoaded)
        {
            var inputs = new CoopNativeCore.CardRewardOfferInput[offers.Length];
            for (int j = 0; j < offers.Length; j++)
            {
                var o = offers[j];
                inputs[j] = new CoopNativeCore.CardRewardOfferInput(
                    o.Id, o.Upgraded, (byte)Math.Clamp(o.EnchantId, 0, 255), (byte)Math.Clamp(o.EnchantAmt, 0, 255),
                    (byte)Math.Clamp(o.Rarity > 0 ? o.Rarity : 2, 1, 4));
            }
            if (CoopNativeCore.EvalLiveCardReward(s, guestSlot, inputs, info.CanSkip, info.CanReroll, Math.Max(1, info.RemainingPicks), out float vw2p, out var scored2p) &&
                scored2p.Count > 0)
            {
                vWinOut = vw2p;
                foreach (var it in scored2p)
                {
                    if (it.IsReroll)
                    {
                        raw.Add((it.Logit, new CoopOptionSnap
                        {
                            TargetSlot = guestSlot,
                            LocalActionId = it.LocalActId,
                            ActionKind = "card_pick",
                            IsReroll = true,
                            ActionProb = it.Prob,
                            DisplayLabel = E2Ev3Loc.T("重随选牌", "Reroll Cards"),
                        }));
                    }
                    else if (it.IsSkip)
                    {
                        raw.Add((it.Logit, new CoopOptionSnap
                        {
                            TargetSlot = guestSlot,
                            LocalActionId = it.LocalActId,
                            ActionKind = "card_pick",
                            IsSkipOrDone = true,
                            ActionProb = it.Prob,
                            DisplayLabel = E2Ev3Loc.T("跳过选牌", "Skip"),
                        }));
                    }
                    else if (it.OfferIdx >= 0 && it.OfferIdx < offers.Length)
                    {
                        var o = offers[it.OfferIdx];
                        raw.Add((it.Logit, new CoopOptionSnap
                        {
                            TargetSlot = guestSlot,
                            LocalActionId = it.LocalActId,
                            ActionKind = "card_pick",
                            OptionIndex = o.Index,
                            ActionProb = it.Prob,
                            DisplayLabel = o.Label,
                        }));
                    }
                }
                if (raw.Count > 0)
                {
                    raw.Sort((a, b) => b.score.CompareTo(a.score));
                    return BuildMacroCmd("card_reward", vWinOut, raw.Take(4).Select(x => x.snap).ToArray(), stateSeq);
                }
            }
        }

        if (offers.Length <= 4)
        {
            LiveRunSyncState r = default;
            FillRunBase(s, guest, ref r, 3);
            r.num_card_offers = offers.Length;
            for (int j = 0; j < offers.Length; j++)
            {
                r.offer_card_ids[j] = offers[j].Id;
                r.offer_card_upg[j] = (byte)(offers[j].Upgraded ? 1 : 0);
                r.offer_card_ench_id[j] = (byte)Math.Clamp(offers[j].EnchantId, 0, 255);
                r.offer_card_ench_amt[j] = (byte)Math.Clamp(offers[j].EnchantAmt, 0, 255);
                r.offer_card_rarity[j] = (byte)Math.Clamp(offers[j].Rarity, 0, 3);
            }
            SyncLiveRun(_rsPtr, s, guest, ref r, IntPtr.Zero, IntPtr.Zero, cardRewardCanReroll: info.CanReroll ? 1 : 0);
            e2e_v2_eval_run_state(_rsPtr, _net, out _, out _, out int nc, _candActs, _candSem, _candProbs, _candLogits, out vWinOut, out _, out _);
            for (int k = 0; k < Math.Min(nc, 64); k++)
            {
                int act = _candActs[k];
                if (act >= 119 && act < 119 + offers.Length)
                {
                    var o = offers[act - 119];
                    raw.Add((_candLogits[k], new CoopOptionSnap
                    {
                        TargetSlot = 1,
                        LocalActionId = act,
                        ActionKind = "card_pick",
                        OptionIndex = o.Index,
                        ActionProb = _candProbs[k],
                        DisplayLabel = o.Label,
                    }));
                }
                else if (act == 411 && info.CanReroll)
                {
                    raw.Add((_candLogits[k], new CoopOptionSnap
                    {
                        TargetSlot = 1,
                        LocalActionId = act,
                        ActionKind = "card_pick",
                        IsReroll = true,
                        ActionProb = _candProbs[k],
                        DisplayLabel = E2Ev3Loc.T("重随选牌", "Reroll Cards"),
                    }));
                }
                else if (act == 123 && info.CanSkip)
                {
                    raw.Add((_candLogits[k], new CoopOptionSnap
                    {
                        TargetSlot = 1,
                        LocalActionId = act,
                        ActionKind = "card_pick",
                        IsSkipOrDone = true,
                        ActionProb = _candProbs[k],
                        DisplayLabel = E2Ev3Loc.T("跳过选牌", "Skip"),
                    }));
                }
            }
        }
        else
        {
            for (int off = 0; off < offers.Length; off += 4)
            {
                LiveRunSyncState rB = default;
                FillRunBase(s, guest, ref rB, 3);
                int cnt = Math.Min(4, offers.Length - off);
                rB.num_card_offers = cnt;
                for (int j = 0; j < cnt; j++)
                {
                    var o = offers[off + j];
                    rB.offer_card_ids[j] = o.Id;
                    rB.offer_card_upg[j] = (byte)(o.Upgraded ? 1 : 0);
                    rB.offer_card_ench_id[j] = (byte)Math.Clamp(o.EnchantId, 0, 255);
                    rB.offer_card_ench_amt[j] = (byte)Math.Clamp(o.EnchantAmt, 0, 255);
                    rB.offer_card_rarity[j] = (byte)Math.Clamp(o.Rarity, 0, 3);
                }
                SyncLiveRun(_rsPtr, s, guest, ref rB, IntPtr.Zero, IntPtr.Zero);
                e2e_v2_eval_run_state(_rsPtr, _net, out _, out _, out int ncB, _candActs, _candSem, _candProbs, _candLogits, out float vwB, out _, out _);
                vWinOut = vwB;
                float skipL = 0f;
                for (int k = 0; k < Math.Min(ncB, 64); k++) if (_candActs[k] == 123) skipL = _candLogits[k];
                for (int k = 0; k < Math.Min(ncB, 64); k++)
                {
                    int act = _candActs[k];
                    if (act >= 119 && act < 119 + cnt)
                    {
                        var o = offers[off + (act - 119)];
                        raw.Add((_candLogits[k] - skipL, new CoopOptionSnap
                        {
                            TargetSlot = 1,
                            LocalActionId = act,
                            ActionKind = "card_pick",
                            OptionIndex = o.Index,
                            DisplayLabel = o.Label,
                        }));
                    }
                }
            }
            if (info.CanSkip)
            {
                raw.Add((0f, new CoopOptionSnap
                {
                    TargetSlot = 1,
                    LocalActionId = 123,
                    ActionKind = "card_pick",
                    IsSkipOrDone = true,
                    DisplayLabel = E2Ev3Loc.T("跳过选牌", "Skip"),
                }));
            }
            SoftmaxCoopOptions(raw);
        }

        raw.Sort((a, b) => b.score.CompareTo(a.score));
        return raw.Count > 0 ? BuildMacroCmd("card_reward", vWinOut, raw.Take(4).Select(x => x.snap).ToArray(), stateSeq) : null;
    }

    static CoopActionCmdMsg? EvalGuestDeckSelectOnHost(RunState s, Player guest, CoopGuestInfoMsg info, long stateSeq)
    {
        var allOffers = info.Offers ?? Array.Empty<CoopGuestOfferSnap>();
        var offers = allOffers.Where(o => o.Kind != "card_selected").ToArray();
        if (offers.Length == 0) return null;

        // Match already-selected cards ("card_selected") back to Guest's lockstep deck so multi-select never re-recommends them!
        var skipDeck = new HashSet<CardModel>(ReferenceEqualityComparer.Instance);
        foreach (var so in allOffers)
        {
            if (so.Kind != "card_selected") continue;
            var match = guest.Deck?.Cards?.FirstOrDefault(c =>
                !skipDeck.Contains(c) && CardIdOf(c) == so.Id && c.IsUpgraded == so.Upgraded && EnchantIdOf(c) == so.EnchantId)
                ?? guest.Deck?.Cards?.FirstOrDefault(c => !skipDeck.Contains(c) && CardIdOf(c) == so.Id && c.IsUpgraded == so.Upgraded);
            if (match != null) skipDeck.Add(match);
        }

        LiveRunSyncState r = default;
        FillRunBase(s, guest, ref r, 9);
        if (skipDeck.Count > 0 && guest.Deck?.Cards != null)
        {
            int nd2 = 0;
            foreach (var c in guest.Deck.Cards)
            {
                if (nd2 >= 64) break;
                if (skipDeck.Contains(c)) continue;
                r.deck_ids[nd2] = CardIdOf(c);
                r.deck_upg[nd2] = (byte)(c.IsUpgraded ? 1 : 0);
                r.deck_ench_id[nd2] = EnchantIdOf(c);
                r.deck_ench_amt[nd2] = EnchantAmtOf(c);
                nd2++;
            }
            if (nd2 > 0) r.deck_count = nd2;
        }
        string evRoomKey = ((s.CurrentRoom as EventRoom)?.CanonicalEvent?.Id.Entry ?? "").ToUpperInvariant();
        if (evRoomKey.Length > 0 && EventIds.TryGetValue(evRoomKey, out int evDeckId))
            r.cur_event_id = evDeckId;
        r.deck_sel_purpose = Math.Max(1, info.DeckSelectPurpose);
        if (r.deck_sel_purpose == 5 && info.DeckSelectEnchantId > 0)
        {
            r.deck_sel_ench_id = info.DeckSelectEnchantId;
            r.deck_sel_ench_amt = Math.Clamp(Math.Max(1, info.DeckSelectEnchantAmt), 1, 255);
        }
        r.deck_sel_remaining = Math.Clamp(info.RemainingPicks, 1, 16);
        SyncLiveRun(_rsPtr, s, guest, ref r, IntPtr.Zero, IntPtr.Zero, skipDeckCards: skipDeck.Count > 0 ? skipDeck : null);
        EvalMacroRunState(s, guest, 9, out _, out int nc, out float vWin);

        // Map (cardId, upgraded, enchantId) -> best logit/prob from deck group candidates [200..259], with (cardId, upgraded) fallback
        var scoreByCardEnch = new Dictionary<(int cid, int upg, int enchId), (float lg, float prob)>();
        var scoreByCard = new Dictionary<(int cid, int upg), (float lg, float prob)>();
        float skipLg = -1e9f, skipProb = 0f;
        for (int k = 0; k < Math.Min(nc, 64); k++)
        {
            int act = _candActs[k];
            if (act == 412)
            {
                skipLg = _candLogits[k];
                skipProb = _candProbs[k];
            }
            else if (act >= 200 && act <= 259)
            {
                int grp = act - 200;
                if (e2e_v2_get_deck_group(_rsPtr, grp, out int gCid, out int gUpg, out int gEnchId, out _, out _, out _) != 0)
                {
                    var keyE = (gCid, gUpg, gEnchId);
                    if (!scoreByCardEnch.TryGetValue(keyE, out var prevE) || _candLogits[k] > prevE.lg)
                        scoreByCardEnch[keyE] = (_candLogits[k], _candProbs[k]);
                    var key = (gCid, gUpg);
                    if (!scoreByCard.TryGetValue(key, out var prev) || _candLogits[k] > prev.lg)
                        scoreByCard[key] = (_candLogits[k], _candProbs[k]);
                }
            }
        }

        var list = new List<(float score, CoopOptionSnap snap)>();
        var seenKey = new HashSet<(int cid, int upg, int enchId)>();
        foreach (var o in offers)
        {
            var keyE = (o.Id, o.Upgraded ? 1 : 0, o.EnchantId);
            if (!seenKey.Add(keyE)) continue;
            if (scoreByCardEnch.TryGetValue(keyE, out var sc) || scoreByCard.TryGetValue((o.Id, o.Upgraded ? 1 : 0), out sc))
            {
                list.Add((sc.lg, new CoopOptionSnap
                {
                    TargetSlot = 1,
                    ActionKind = "deck_card",
                    OptionIndex = o.Index,
                    ActionProb = sc.prob,
                    DisplayLabel = o.Label,
                }));
            }
        }
        if (info.CanSkip && skipLg > -1e8f)
        {
            list.Add((skipLg, new CoopOptionSnap
            {
                TargetSlot = 1,
                ActionKind = "deck_card",
                IsSkipOrDone = true,
                ActionProb = skipProb,
                DisplayLabel = E2Ev3Loc.T("跳过 / 取消", "Skip / Cancel"),
            }));
        }
        list.Sort((a, b) => b.score.CompareTo(a.score));
        return list.Count > 0 ? BuildMacroCmd("deck_select", vWin, list.Take(4).Select(x => x.snap).ToArray(), stateSeq) : null;
    }

    static CoopActionCmdMsg? EvalGuestHandSelectOnHost(RunState s, Player guest, CoopGuestInfoMsg info, long stateSeq)
    {
        if (_net == IntPtr.Zero && !Coop.CoopNativeCore.IsLoaded) return null;
        var cs = (s.CurrentRoom as CombatRoom)?.CombatState ?? CombatManager.Instance?.DebugOnlyGetState();
        var gHand = guest.PlayerCombatState?.Hand?.Cards;
        if (cs == null || gHand == null || gHand.Count == 0) return null;
        var offers = info.Offers ?? Array.Empty<CoopGuestOfferSnap>();
        var eligibleIdx = new HashSet<int>();
        var alreadySel = new List<CardModel>();
        foreach (var o in offers)
        {
            if (o.Kind == "hand_selected")
            {
                if (o.Index >= 0 && o.Index < gHand.Count) alreadySel.Add(gHand[o.Index]);
            }
            else if (o.Kind == "hand")
            {
                eligibleIdx.Add(o.Index);
            }
        }
        if (eligibleIdx.Count == 0) return null;

        int maxSel = alreadySel.Count + Math.Max(1, info.RemainingPicks);
        var prefs = new CardSelectorPrefs(new MegaCrit.Sts2.Core.Localization.LocString("card_selection", info.ModalPromptKey ?? ""), info.CanSkip ? 0 : maxSel, maxSel)
        {
            Cancelable = info.ModalCancelable,
        };
        var ctx = new ActiveSelectContext("card_selection", info.ModalPromptKey, info.ModalMethod ?? "", null, null, 0, info.ModalCancelable);
        bool forceUpg = string.Equals(info.ModalMethod, nameof(MegaCrit.Sts2.Core.Commands.CardSelectCmd.FromHandForUpgrade), StringComparison.OrdinalIgnoreCase);
        var res = EvaluateCombatHandSelect(s, guest, cs, alreadySel, c =>
        {
            for (int i = 0; i < gHand.Count; i++)
                if (ReferenceEquals(gHand[i], c)) return eligibleIdx.Contains(i);
            return false;
        }, prefs, ctx, forceUpgrade: forceUpg);

        if (res == null || res.Options.Count == 0) return null;
        var list = new List<CoopOptionSnap>(4);
        foreach (var opt in res.Options.Take(4))
        {
            int hIdx = -1;
            if (opt.Card != null)
            {
                for (int i = 0; i < gHand.Count; i++)
                    if (ReferenceEquals(gHand[i], opt.Card)) { hIdx = i; break; }
            }
            list.Add(new CoopOptionSnap
            {
                TargetSlot = 1,
                LocalActionId = opt.EnvActId,
                ActionKind = opt.IsSkipOrDone ? "confirm" : "hand_card",
                OptionIndex = hIdx,
                IsSkipOrDone = opt.IsSkipOrDone,
                ActionProb = Math.Clamp(opt.Prob, 0f, 1f),
                DisplayLabel = opt.Label,
            });
        }
        return list.Count > 0 ? BuildMacroCmd("hand_select", res.VWin, list.ToArray(), stateSeq) : null;
    }

    static CoopActionCmdMsg? EvalGuestCombatPileSelectOnHost(RunState s, Player guest, CoopGuestInfoMsg info, long stateSeq)
    {
        if (_net == IntPtr.Zero && !Coop.CoopNativeCore.IsLoaded) return null;
        var cs = (s.CurrentRoom as CombatRoom)?.CombatState ?? CombatManager.Instance?.DebugOnlyGetState();
        var offers = info.Offers ?? Array.Empty<CoopGuestOfferSnap>();
        if (cs == null || offers.Length == 0 || guest.PlayerCombatState == null) return null;

        string pKind = (offers[0].Kind ?? "discard").ToLowerInvariant();
        CardPile? pile = pKind.Contains("draw") ? guest.PlayerCombatState.DrawPile
            : (pKind.Contains("exhaust") ? guest.PlayerCombatState.ExhaustPile : guest.PlayerCombatState.DiscardPile);
        if (pile == null || pile.Cards.Count == 0) return null;

        // Match each Guest offer back to lockstep pile cards by (CardId, Upgraded)
        var usedPile = new HashSet<int>();
        var cardToOfferIdx = new Dictionary<CardModel, int>(ReferenceEqualityComparer.Instance);
        var matchedCards = new List<CardModel>(offers.Length);
        foreach (var o in offers)
        {
            for (int j = 0; j < pile.Cards.Count; j++)
            {
                if (usedPile.Contains(j)) continue;
                var pc = pile.Cards[j];
                if (CardIdOf(pc) == o.Id && pc.IsUpgraded == o.Upgraded)
                {
                    usedPile.Add(j);
                    matchedCards.Add(pc);
                    cardToOfferIdx[pc] = o.Index;
                    break;
                }
            }
        }
        if (matchedCards.Count == 0) return null;

        int maxSel = Math.Max(1, info.RemainingPicks);
        var prefs = new CardSelectorPrefs(new MegaCrit.Sts2.Core.Localization.LocString("card_selection", info.ModalPromptKey ?? ""), info.CanSkip ? 0 : maxSel, maxSel)
        {
            Cancelable = info.ModalCancelable,
        };
        var ctx = new ActiveSelectContext("card_selection", info.ModalPromptKey, info.ModalMethod ?? "", null, null, 0, info.ModalCancelable);
        var res = EvaluateCombatPileSelect(s, guest, cs, matchedCards, pile, Array.Empty<CardModel>(), prefs, ctx);
        if (res == null || res.Options.Count == 0) return null;

        var list = new List<CoopOptionSnap>(4);
        foreach (var opt in res.Options.Take(4))
        {
            int oIdx = (opt.Card != null && cardToOfferIdx.TryGetValue(opt.Card, out int idx)) ? idx : -1;
            list.Add(new CoopOptionSnap
            {
                TargetSlot = 1,
                LocalActionId = opt.EnvActId,
                ActionKind = opt.IsSkipOrDone ? "confirm" : "pile_card",
                OptionIndex = oIdx,
                IsSkipOrDone = opt.IsSkipOrDone,
                ActionProb = Math.Clamp(opt.Prob, 0f, 1f),
                DisplayLabel = opt.Label,
            });
        }
        return list.Count > 0 ? BuildMacroCmd("combat_pile_select", res.VWin, list.ToArray(), stateSeq) : null;
    }

    static CoopActionCmdMsg? EvalGuestCombatDiscoverOnHost(RunState s, Player guest, CoopGuestInfoMsg info, long stateSeq)
    {
        bool use2pChoice = s.Players.Count == 2 && Coop.CoopNativeCore.IsLoaded;
        if (!use2pChoice && _net == IntPtr.Zero) return null;
        var cs = (s.CurrentRoom as CombatRoom)?.CombatState ?? CombatManager.Instance?.DebugOnlyGetState();
        var offers = info.Offers ?? Array.Empty<CoopGuestOfferSnap>();
        if (cs == null || offers.Length == 0) return null;

        if (!use2pChoice) SyncCombatIntoRun(s, guest, cs);
        var list = new List<(float score, CoopOptionSnap snap)>();
        float vWinOut = -1f;

        if (offers.Length <= 3 && offers.All(o => o.Upgraded == offers[0].Upgraded))
        {
            LiveCombatChoiceSync chs = default;
            chs.mode = 10; // CHOICE_DISCOVER
            if (offers[0].Upgraded) chs.pending_exhaust = 1;
            int n = offers.Length;
            for (int i = 0; i < n; i++)
            {
                chs.discover_ids[i] = offers[i].Id;
                chs.candidates[i] = (byte)i;
            }
            int nCand = n;
            if (info.CanSkip) chs.candidates[nCand++] = 0xFF;
            chs.num_candidates = nCand;
            int nc;
            if (use2pChoice)
            {
                if (!EvalCombatChoice2p(s, guest, ref chs, out nc, out vWinOut)) nc = 0;
            }
            else
            {
                e2e_v2_sync_live_choice(_rsPtr, ref chs);
                e2e_v2_eval_run_state(_rsPtr, _net, out _, out _, out nc, _candActs, _candSem, _candProbs, _candLogits, out vWinOut, out _, out _);
            }
            for (int k = 0; k < Math.Min(nc, 64); k++)
            {
                int act = _candActs[k];
                if (act >= 300 && act < 300 + n)
                {
                    var o = offers[act - 300];
                    list.Add((_candLogits[k], new CoopOptionSnap
                    {
                        TargetSlot = 1,
                        LocalActionId = act,
                        ActionKind = "discover_card",
                        OptionIndex = o.Index,
                        ActionProb = _candProbs[k],
                        DisplayLabel = o.Label,
                    }));
                }
                else if (info.CanSkip && act == 300 + n)
                {
                    list.Add((_candLogits[k], new CoopOptionSnap
                    {
                        TargetSlot = 1,
                        LocalActionId = act,
                        ActionKind = "discover_card",
                        IsSkipOrDone = true,
                        ActionProb = _candProbs[k],
                        DisplayLabel = E2Ev3Loc.T("跳过选择", "Skip"),
                    }));
                }
            }
        }
        else
        {
            int anchorCid = IsDefect(guest) ? E2Ev3Ids.Cards["STRIKE_DEFECT"]
                : (IsRegent(guest) ? E2Ev3Ids.Cards["STRIKE_REGENT"]
                : (IsNecrobinder(guest) ? E2Ev3Ids.Cards["STRIKE_NECROBINDER"]
                : (IsFool(guest) ? E2Ev3Ids.Cards["STRIKE_FOOL"]
                : (IsSilent(guest) ? E2Ev3Ids.Cards["STRIKE_SILENT"] : E2Ev3Ids.Cards["STRIKE_IRONCLAD"]))));
            foreach (bool isUpg in new[] { true, false })
            {
                var grp = offers.Where(o => o.Upgraded == isUpg).ToList();
                for (int off = 0; off < grp.Count; off += 2)
                {
                    int cnt = Math.Min(2, grp.Count - off);
                    LiveCombatChoiceSync chs = default;
                    chs.mode = 10;
                    if (isUpg) chs.pending_exhaust = 1;
                    chs.discover_ids[0] = anchorCid;
                    chs.candidates[0] = 0;
                    for (int j = 0; j < cnt; j++)
                    {
                        chs.discover_ids[1 + j] = grp[off + j].Id;
                        chs.candidates[1 + j] = (byte)(1 + j);
                    }
                    chs.num_candidates = 1 + cnt;
                    int nc;
                    float vwB;
                    if (use2pChoice)
                    {
                        if (!EvalCombatChoice2p(s, guest, ref chs, out nc, out vwB)) continue;
                    }
                    else
                    {
                        e2e_v2_sync_live_choice(_rsPtr, ref chs);
                        e2e_v2_eval_run_state(_rsPtr, _net, out _, out _, out nc, _candActs, _candSem, _candProbs, _candLogits, out vwB, out _, out _);
                    }
                    vWinOut = vwB;
                    float anchorL = 0f;
                    for (int k = 0; k < Math.Min(nc, 64); k++) if (_candActs[k] == 300) anchorL = _candLogits[k];
                    for (int k = 0; k < Math.Min(nc, 64); k++)
                    {
                        int act = _candActs[k];
                        if (act >= 301 && act <= 300 + cnt)
                        {
                            var o = grp[off + (act - 301)];
                            list.Add((_candLogits[k] - anchorL, new CoopOptionSnap
                            {
                                TargetSlot = 1,
                                LocalActionId = act,
                                ActionKind = "discover_card",
                                OptionIndex = o.Index,
                                DisplayLabel = o.Label,
                            }));
                        }
                    }
                }
            }
            SoftmaxCoopOptions(list);
        }
        list.Sort((a, b) => b.score.CompareTo(a.score));
        return list.Count > 0 ? BuildMacroCmd("combat_discover", vWinOut, list.Take(4).Select(x => x.snap).ToArray(), stateSeq) : null;
    }

    static void SoftmaxCoopOptions(List<(float score, CoopOptionSnap snap)> list)
    {
        if (list.Count == 0) return;
        float mx = list.Max(x => x.score);
        double sum = 0.0;
        var exps = new double[list.Count];
        for (int i = 0; i < list.Count; i++) { exps[i] = Math.Exp(list[i].score - mx); sum += exps[i]; }
        float inv = sum > 0.0 ? (float)(1.0 / sum) : 1f / list.Count;
        for (int i = 0; i < list.Count; i++) list[i].snap.ActionProb = (float)exps[i] * inv;
    }

    static CoopActionCmdMsg BuildMacroCmd(string screenKind, float vWin, CoopOptionSnap[] topOpts, long stateSeq)
    {
        var best = topOpts[0];
        return new CoopActionCmdMsg
        {
            Type = "action_cmd",
            StateSeq = stateSeq,
            TargetSlot = 1,
            Phase = "guest_macro:" + screenKind,
            LocalActionId = best.LocalActionId,
            ActionKind = best.ActionKind,
            OptionIndex = best.OptionIndex,
            WinProb = vWin >= 0f ? Math.Clamp(vWin, 0f, 1f) : -1f,
            ActionProb = best.ActionProb,
            DisplayLabel = best.DisplayLabel,
            TopOptions = topOpts,
        };
    }

    // =========================================================================
    // 3. GUEST-SIDE: Re-bind Host macro decision to Guest's live Godot/STS2 UI!
    // =========================================================================
    public static AdviceResult? BindGuestMacroAdvice(RunState s, Player me, CoopActionCmdMsg cmd)
    {
        if (cmd == null || string.IsNullOrEmpty(cmd.Phase) || !cmd.Phase.StartsWith("guest_macro:", StringComparison.Ordinal))
            return null;

        string screenKind = cmd.Phase.Substring("guest_macro:".Length);
        var srcOpts = cmd.TopOptions is { Length: > 0 }
            ? cmd.TopOptions
            : new[]
            {
                new CoopOptionSnap
                {
                    TargetSlot = 1,
                    LocalActionId = cmd.LocalActionId,
                    ActionKind = cmd.ActionKind,
                    OptionIndex = cmd.OptionIndex,
                    ActionProb = cmd.ActionProb,
                    DisplayLabel = cmd.DisplayLabel,
                }
            };

        Control? topOv = GetVisibleTopOverlay();
        NPlayerHand? liveHand = (NCombatRoom.Instance ?? NEventRoom.Instance?.EmbeddedCombatRoom)?.Ui?.Hand;

        // Validate live Guest screen matches screenKind so stale Host macro commands NEVER flash on the wrong screen!
        bool screenMatches = screenKind switch
        {
            "map" => NMapScreen.Instance is { IsOpen: true, IsTravelEnabled: true, IsTraveling: false } ms && ms.IsVisibleInTree(),
            "event" => s.CurrentRoom is EventRoom && topOv == null,
            "rest" => s.CurrentRoom is RestSiteRoom && topOv == null,
            "shop" => s.CurrentRoom is MerchantRoom && topOv == null,
            "fake_shop" => s.CurrentRoom is EventRoom && topOv == null,
            "treasure" => s.CurrentRoom is TreasureRoom && topOv == null,
            "rewards" => topOv is NRewardsScreen,
            "card_reward" => topOv is NCardRewardSelectionScreen or NChooseACardSelectionScreen or NSimpleCardSelectScreen,
            "bundle_select" => topOv is NChooseABundleSelectionScreen,
            "relic_choice" => topOv is NChooseARelicSelection,
            "deck_select" => topOv is NCardGridSelectionScreen,
            "confirm_select" => topOv is NCardGridSelectionScreen,
            "hand_select" => CombatManager.Instance?.IsInProgress == true && liveHand is { IsInCardSelection: true },
            "hand_confirm" => CombatManager.Instance?.IsInProgress == true && liveHand is { IsInCardSelection: true },
            "combat_pile_select" => topOv is NCombatPileCardSelectScreen,
            "combat_discover" => topOv is NChooseACardSelectionScreen or NSimpleCardSelectScreen,
            _ => false,
        };
        if (!screenMatches) return null;

        var ranked = new List<RankedOption>(srcOpts.Length);

        // Pre-fetch live screen collections once for instant binding
        IReadOnlyList<EventOption>? evOpts = null;
        if (screenKind == "event" && s.CurrentRoom is EventRoom evRm)
        {
            EventModel? lev = null;
            try { lev = RunManager.Instance?.EventSynchronizer?.GetLocalEvent(); } catch { }
            lev ??= evRm.LocalMutableEvent;
            evOpts = lev?.CurrentOptions;
            // Guard against stale Event Page 1 packet arriving on Event Page 2: verify at least one EntryKey matches!
            if (evOpts != null && srcOpts.Any(o => !string.IsNullOrEmpty(o.EntryKey)))
            {
                bool anyKeyMatch = false;
                foreach (var o in srcOpts)
                {
                    if (string.IsNullOrEmpty(o.EntryKey)) continue;
                    if (evOpts.Any(eo => string.Equals(eo.TextKey, o.EntryKey, StringComparison.Ordinal)))
                    {
                        anyKeyMatch = true;
                        break;
                    }
                }
                if (!anyKeyMatch) return null;
            }
        }
        IReadOnlyList<RestSiteOption>? restOpts = (screenKind == "rest")
            ? ((s.CurrentRoom as RestSiteRoom)?.Options ?? NRestSiteRoom.Instance?.Options)
            : null;
        List<MerchantEntry>? shopEntries = null;
        if (screenKind == "shop")
        {
            shopEntries = RunManager.Instance?.MerchantSynchronizer?.GetLocalInventory()?.AllEntries?.ToList();
        }
        else if (screenKind == "fake_shop" && s.CurrentRoom is EventRoom evFakeBind)
        {
            EventModel? levFake = null;
            try { levFake = RunManager.Instance?.EventSynchronizer?.GetLocalEvent(); } catch { }
            levFake ??= evFakeBind.LocalMutableEvent;
            var fInv = (levFake as MegaCrit.Sts2.Core.Models.Events.FakeMerchant)?.Inventory
                ?? RunManager.Instance?.MerchantSynchronizer?.GetLocalInventory();
            shopEntries = fInv?.AllEntries?.ToList();
        }
        List<Reward>? liveRewards = (screenKind == "rewards" && topOv is NRewardsScreen rwS && FRewardsSet?.GetValue(rwS) is RewardsSet rset)
            ? GetVisibleRewardsList(rset, rwS)
            : null;
        IReadOnlyList<CardCreationResult>? rewCardOpts = (screenKind == "card_reward" && topOv is NCardRewardSelectionScreen crS)
            ? FRewardOpts?.GetValue(crS) as IReadOnlyList<CardCreationResult>
            : null;
        IReadOnlyList<CardModel>? chooseCards = ((screenKind == "card_reward" || screenKind == "combat_discover") && topOv is NChooseACardSelectionScreen chS)
            ? FChooseCards?.GetValue(chS) as IReadOnlyList<CardModel>
            : (((screenKind == "card_reward" || screenKind == "combat_discover") && topOv is NSimpleCardSelectScreen simS)
                ? FGridCards?.GetValue(simS) as IReadOnlyList<CardModel>
                : null);
        IReadOnlyList<RelicModel>? liveRelics = (screenKind == "relic_choice" && topOv is NChooseARelicSelection rlS)
            ? FChooseRelics?.GetValue(rlS) as IReadOnlyList<RelicModel>
            : (screenKind == "treasure" ? RunManager.Instance?.TreasureRoomRelicSynchronizer?.CurrentRelics : null);
        IReadOnlyList<CardModel>? deckCards = null;
        if ((screenKind == "deck_select" || screenKind == "combat_pile_select") && topOv is NCardGridSelectionScreen grS)
        {
            deckCards = FGridCards?.GetValue(grS) as IReadOnlyList<CardModel>;
            if ((deckCards == null || deckCards.Count == 0) && grS is NCombatPileCardSelectScreen pScr && FPilePile?.GetValue(pScr) is CardPile pObj)
            {
                var pf = FPileFilter?.GetValue(pScr) as Func<CardModel, bool>;
                deckCards = (pf != null ? pObj.Cards.Where(pf) : pObj.Cards).ToList();
            }
        }
        IReadOnlyList<CardModel>? handCards = (screenKind == "hand_select") ? me.PlayerCombatState?.Hand?.Cards : null;

        foreach (var o in srcOpts)
        {
            MapPoint? mp = null;
            EventOption? evOpt = null;
            RestSiteOption? restOpt = null;
            MerchantEntry? shopEntry = null;
            Reward? rew = null;
            CardModel? card = null;
            RelicModel? relic = null;
            int bundleIdx = -1;

            if (o.ActionKind == "map_node" && o.MapCol >= 0 && o.MapRow >= 0 && s.Map != null)
            {
                // GetPoint handles StartingMapPoint (row 0), BossMapPoint, and SecondBossMapPoint which GetAllMapPoints omits!
                mp = s.Map.GetPoint(o.MapCol, o.MapRow)
                     ?? s.Map.GetAllMapPoints().FirstOrDefault(p => p.coord.col == o.MapCol && p.coord.row == o.MapRow);
            }
            else if (o.ActionKind == "event_opt" && evOpts != null)
            {
                if (!string.IsNullOrEmpty(o.EntryKey))
                    evOpt = evOpts.FirstOrDefault(eo => string.Equals(eo.TextKey, o.EntryKey, StringComparison.Ordinal));
                if (evOpt == null && o.OptionIndex >= 0 && o.OptionIndex < evOpts.Count)
                    evOpt = evOpts[o.OptionIndex];
            }
            else if (o.ActionKind == "rest_opt" && restOpts != null && o.OptionIndex >= 0 && o.OptionIndex < restOpts.Count)
            {
                restOpt = restOpts[o.OptionIndex];
            }
            else if (o.ActionKind == "shop_item" && shopEntries != null && o.OptionIndex >= 0 && o.OptionIndex < shopEntries.Count)
            {
                shopEntry = shopEntries[o.OptionIndex];
                if (shopEntry is MerchantCardEntry mce) card = mce.CreationResult?.Card;
            }
            else if (o.ActionKind == "reward_btn" && liveRewards != null && o.OptionIndex >= 0 && o.OptionIndex < liveRewards.Count)
            {
                rew = liveRewards[o.OptionIndex];
            }
            else if ((o.ActionKind == "card_pick" || o.ActionKind == "discover_card") && !o.IsSkipOrDone && !o.IsReroll)
            {
                if (rewCardOpts != null && o.OptionIndex >= 0 && o.OptionIndex < rewCardOpts.Count)
                    card = rewCardOpts[o.OptionIndex].Card;
                else if (chooseCards != null && o.OptionIndex >= 0 && o.OptionIndex < chooseCards.Count)
                    card = chooseCards[o.OptionIndex];
            }
            else if (o.ActionKind == "bundle_pick" && !o.IsSkipOrDone && o.OptionIndex >= 0)
            {
                bundleIdx = o.OptionIndex;
            }
            else if (o.ActionKind == "relic_pick" && liveRelics != null && o.OptionIndex >= 0 && o.OptionIndex < liveRelics.Count)
            {
                relic = liveRelics[o.OptionIndex];
            }
            else if ((o.ActionKind == "deck_card" || o.ActionKind == "pile_card") && !o.IsSkipOrDone && deckCards != null && o.OptionIndex >= 0 && o.OptionIndex < deckCards.Count)
            {
                card = deckCards[o.OptionIndex];
            }
            else if (o.ActionKind == "hand_card" && !o.IsSkipOrDone && handCards != null && o.OptionIndex >= 0 && o.OptionIndex < handCards.Count)
            {
                card = handCards[o.OptionIndex];
            }

            ranked.Add(new RankedOption(
                o.DisplayLabel,
                o.ActionProb,
                o.ActionProb,
                Card: card,
                EnvActId: o.LocalActionId,
                IsSkipOrDone: o.IsSkipOrDone,
                IsReroll: o.IsReroll,
                MapPoint: mp,
                EventOption: evOpt,
                RestOption: restOpt,
                ShopEntry: shopEntry,
                PotionSlot: o.PotionSlot,
                Reward: rew,
                Relic: relic,
                BundleIndex: bundleIdx,
                IsChestOpen: o.IsChestOpen));
        }

        string screenTag = screenKind switch
        {
            "map" => E2Ev3Loc.T("双人 · 地图选路", "2P · Map"),
            "event" => E2Ev3Loc.T("双人 · 事件", "2P · Event"),
            "rest" => E2Ev3Loc.T("双人 · 篝火", "2P · Rest Site"),
            "shop" => E2Ev3Loc.T("双人 · 商店", "2P · Shop"),
            "fake_shop" => E2Ev3Loc.T("双人 · 假商店", "2P · Fake Shop"),
            "treasure" => E2Ev3Loc.T("双人 · 宝箱", "2P · Treasure"),
            "rewards" => E2Ev3Loc.T("双人 · 战利品", "2P · Rewards"),
            "card_reward" => E2Ev3Loc.T("双人 · 选牌", "2P · Card Pick"),
            "bundle_select" => E2Ev3Loc.T("双人 · 组合选择", "2P · Bundle Pick"),
            "relic_choice" => E2Ev3Loc.T("双人 · 选遗物", "2P · Relic Pick"),
            "deck_select" => E2Ev3Loc.T("双人 · 牌组选择", "2P · Deck Select"),
            "confirm_select" => E2Ev3Loc.T("双人 · 确认选择", "2P · Confirm"),
            "hand_select" => E2Ev3Loc.T("双人 · 手牌选择", "2P · Hand Choice"),
            "hand_confirm" => E2Ev3Loc.T("双人 · 确认手牌", "2P · Confirm Hand"),
            "combat_pile_select" => E2Ev3Loc.T("双人 · 牌堆选择", "2P · Pile Choice"),
            "combat_discover" => E2Ev3Loc.T("双人 · 发现选牌", "2P · Discover"),
            _ => E2Ev3Loc.T("双人 · 房客", "2P · Guest"),
        };
        string summary = cmd.WinProb >= 0f
            ? $"{E2Ev3Loc.T("推荐", "Best")}: {cmd.DisplayLabel} | {E2Ev3Loc.T("胜率", "Win")}={cmd.WinProb * 100f:F1}%"
            : $"{E2Ev3Loc.T("推荐", "Best")}: {cmd.DisplayLabel}";
        return new AdviceResult(screenTag, cmd.WinProb, summary, ranked);
    }
}
