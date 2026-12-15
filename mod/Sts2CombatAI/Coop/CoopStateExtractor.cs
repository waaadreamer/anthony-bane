using System;
using System.Collections.Generic;
using System.Linq;
using System.Reflection;
using MegaCrit.Sts2.Core.Combat;
using MegaCrit.Sts2.Core.Entities.Cards;
using MegaCrit.Sts2.Core.Entities.Creatures;
using MegaCrit.Sts2.Core.Entities.Players;
using MegaCrit.Sts2.Core.Models;
using MegaCrit.Sts2.Core.MonsterMoves.Intents;
using MegaCrit.Sts2.Core.Nodes.Screens.Map;
using MegaCrit.Sts2.Core.Rooms;
using MegaCrit.Sts2.Core.Runs;

namespace Sts2CombatAI.Coop;

/// <summary>
/// Extracts BOTH Host (slot 0) and Guest (slot 1) states directly from Host's lockstep
/// RunManager / CombatManager memory, merging Guest's lightweight UI heartbeat.
/// </summary>
public static class CoopStateExtractor
{
    public static bool TryExtractSnapshot(
        long stateSeq,
        CoopGuestInfoMsg? guestUi,
        out CoopHostSnapshot snapshot)
    {
        snapshot = new CoopHostSnapshot { StateSeq = stateSeq, GuestUi = guestUi };
        var rm = RunManager.Instance;
        if (rm == null) return false;
        var rs = rm.DebugOnlyGetState();
        if (rs == null || rs.Players == null || rs.Players.Count != 2) return false;

        snapshot.Ascension = rs.AscensionLevel;
        snapshot.Act = rs.CurrentActIndex + 1;
        // Align with C++ run_engine.hpp floor convention (excludes Row-0 Ancient per act).
        snapshot.Floor = Math.Clamp(rs.TotalFloor - (rs.CurrentActIndex + 1), 0, 52);

        var cm = CombatManager.Instance;
        var cs = cm?.DebugOnlyGetState();
        bool inCombat = cm != null && cm.IsInProgress && cs != null;
        // P1-12 FIX: Detect modal selection on EITHER Host or Guest!
        bool hostModal = E2Ev3ScreenHooks.CurrentSelect != null;
        bool guestModal = string.Equals(guestUi?.Phase, "modal_select", StringComparison.OrdinalIgnoreCase);
        snapshot.Phase = inCombat
            ? ((hostModal || guestModal) ? "modal_select" : "combat")
            : DetectMacroPhase(rs);
        snapshot.Turn = inCombat && cs != null ? cs.RoundNumber : 0;
        // P2 FIX: Populate room_type (0=Monster, 1=Elite, 2=Boss) & biome cleanly!
        snapshot.RoomType = rs.CurrentRoom switch
        {
            CombatRoom cr when cr.RoomType == RoomType.Elite => 1,
            CombatRoom cr when cr.RoomType == RoomType.Boss => 2,
            _ => 0,
        };
        snapshot.Biome = Math.Clamp(rs.CurrentActIndex, 0, 3);

        var players = new CoopPlayerSnap[2];
        for (int s = 0; s < 2; s++)
        {
            players[s] = ExtractPlayer(rs.Players[s], s, inCombat, cm);
        }
        snapshot.Players = players;

        var liveEnemies = new List<Creature>(6);
        var enemies = new List<CoopEnemySnap>(6);
        if (inCombat && cs != null)
        {
            bool filterDead = cs.Enemies.Count > 6;
            int ei = 0;
            foreach (var cr in cs.Enemies)
            {
                if (ei >= 6) break;
                if (filterDead && !cr.IsAlive &&
                    cr.Monster is not MegaCrit.Sts2.Core.Models.Monsters.TestSubject &&
                    cr.Monster is not MegaCrit.Sts2.Core.Models.Monsters.DecimillipedeSegment)
                    continue;
                liveEnemies.Add(cr);
                enemies.Add(ExtractEnemy(cr, cs, ei));
                ei++;
            }
        }
        snapshot.Enemies = enemies.ToArray();
        snapshot.LegalCandidates = BuildLegalCandidates(rs, cs, cm, snapshot, liveEnemies, inCombat);
        return true;
    }

    static string DetectMacroPhase(IRunState rs)
    {
        if (NMapScreen.Instance is { IsOpen: true }) return "map";
        var room = rs.CurrentRoom;
        if (room is RestSiteRoom) return "rest";
        if (room is TreasureRoom) return "treasure";
        if (room is MerchantRoom) return "shop";
        if (room is EventRoom) return "event";
        return "macro";
    }

    static CoopPlayerSnap ExtractPlayer(Player p, int slot, bool inCombat, CombatManager? cm)
    {
        var c = p.Creature;
        var pcs = p.PlayerCombatState;
        var snap = new CoopPlayerSnap
        {
            Slot = slot,
            NetId = p.NetId,
            CharId = MapCharacterId(p.Character?.Id?.Entry),
            Hp = c?.CurrentHp ?? 0,
            MaxHp = c?.MaxHp ?? 1,
            Block = c?.Block ?? 0,
            Gold = p.Gold,
            Energy = pcs?.Energy ?? 0,
            MaxEnergy = pcs?.MaxEnergy ?? 3,
            Stars = pcs?.Stars ?? 0,
            OstyAlive = p.Osty is { IsAlive: true },
            OstyHp = p.Osty?.CurrentHp ?? 0,
            OstyMaxHp = p.Osty?.MaxHp ?? 0,
            ArrowSlotsTotal = pcs?.Arrows?.Count ?? 0,
            ArrowSlotsAvail = pcs?.AvailableArrowCount ?? 0,
            OrbSlotCount = pcs?.OrbQueue?.Capacity ?? 0,
            IsDowned = c != null && c.CurrentHp <= 0,
            ReadyToEndTurn = cm != null && cm.IsPlayerReadyToEndTurn(p),
        };

        if (inCombat && pcs != null)
        {
            var hand = pcs.Hand?.Cards;
            if (hand != null)
            {
                int n = Math.Min(hand.Count, 10);
                snap.HandCardIds = new int[n];
                snap.HandUpgraded = new bool[n];
                snap.HandCosts = new int[n];
                snap.HandStarCosts = new int[n];
                snap.HandTargetTypes = new int[n];
                snap.HandPlayable = new bool[n];
                for (int i = 0; i < n; i++)
                {
                    var card = hand[i];
                    snap.HandCardIds[i] = LookupCardId(card.Id?.Entry);
                    snap.HandUpgraded[i] = card.IsUpgraded;
                    // R2 L4 P1-3 & P2 FIX: Use CostModifiers.Local and preserve unplayable (<0) sentinel -2!
                    int rawLocalCost = card.EnergyCost?.GetWithModifiers(CostModifiers.Local) ?? 0;
                    snap.HandCosts[i] = (card.EnergyCost?.CostsX == true)
                        ? 0
                        : (rawLocalCost < 0 ? -2 : rawLocalCost);
                    snap.HandStarCosts[i] = card.HasStarCostX
                        ? 0
                        : Math.Max(0, card.GetStarCostWithModifiers());
                    snap.HandTargetTypes[i] = (int)card.TargetType;
                    snap.HandPlayable[i] = card.CanPlay();
                }
            }
            ExtractPile(pcs.DrawPile?.Cards, out var drawIds, out var drawUpg);
            snap.DrawCardIds = drawIds;
            snap.DrawUpgraded = drawUpg;
            ExtractPile(pcs.DiscardPile?.Cards, out var discIds, out var discUpg);
            snap.DiscardCardIds = discIds;
            snap.DiscardUpgraded = discUpg;
            ExtractPile(pcs.ExhaustPile?.Cards, out var exhIds, out var exhUpg);
            snap.ExhaustCardIds = exhIds;
            snap.ExhaustUpgraded = exhUpg;

            // R3 L4 P1-2: Extract Defect Orb Queue (exact ORB_LIGHTNING=1..ORB_GLASS=5 & Dark/Glass charges!)
            if (pcs.OrbQueue?.Orbs != null)
            {
                var oTypes = new List<int>();
                var oCharges = new List<int>();
                foreach (var orb in pcs.OrbQueue.Orbs)
                {
                    if (oTypes.Count >= 10) break;
                    int ot = 0;
                    int chg = 0;
                    if (orb is MegaCrit.Sts2.Core.Models.Orbs.LightningOrb) { ot = 1; }
                    else if (orb is MegaCrit.Sts2.Core.Models.Orbs.FrostOrb) { ot = 2; }
                    else if (orb is MegaCrit.Sts2.Core.Models.Orbs.DarkOrb dorb)
                    {
                        ot = 3;
                        var evf = dorb.GetType().GetField("_evokeVal", BindingFlags.Instance | BindingFlags.NonPublic);
                        chg = Math.Clamp((int)Math.Round(evf?.GetValue(dorb) is decimal dv ? dv : dorb.EvokeVal), 0, 30000);
                    }
                    else if (orb is MegaCrit.Sts2.Core.Models.Orbs.PlasmaOrb) { ot = 4; }
                    else if (orb is MegaCrit.Sts2.Core.Models.Orbs.GlassOrb gorb)
                    {
                        ot = 5;
                        var pvf = gorb.GetType().GetField("_passiveVal", BindingFlags.Instance | BindingFlags.NonPublic);
                        chg = Math.Clamp((int)Math.Round(pvf?.GetValue(gorb) is decimal pv ? pv : gorb.PassiveVal), 0, 30000);
                    }
                    if (ot > 0)
                    {
                        oTypes.Add(ot);
                        oCharges.Add(chg);
                    }
                }
                snap.OrbTypes = oTypes.ToArray();
                snap.OrbCharges = oCharges.ToArray();
            }
        }

        ExtractPile(p.Deck?.Cards, out var deckIds, out var deckUpg);
        snap.DeckCardIds = deckIds;
        snap.DeckUpgraded = deckUpg;
        snap.RelicIds = p.Relics.Select(r => LookupRelicId(r.Id?.Entry)).ToArray();
        // R2 L4 P1-7: Report 0 for IsQueued / removed potions so C++ deduplication matches live usable slots 1-to-1!
        snap.PotionIds = p.PotionSlots.Select(pt =>
            (pt != null && !pt.IsQueued && !pt.HasBeenRemovedFromState) ? LookupPotionId(pt.Id?.Entry) : 0).ToArray();

        if (c?.Powers != null)
        {
            var pids = new List<int>();
            var pamts = new List<int>();
            foreach (var pw in c.Powers)
            {
                pids.Add(LookupPowerId(pw.Id?.Entry));
                pamts.Add(pw.Amount);
            }
            snap.PowerIds = pids.ToArray();
            snap.PowerAmounts = pamts.ToArray();
        }
        return snap;
    }

    // A4 P0-4: Extract exact Host-independent raw base damage, repeat count, and IntentType (matching E2Ev3NativeCore.cs:2444-2496)!
    static CoopEnemySnap ExtractEnemy(Creature cr, CombatState cs, int slot)
    {
        int iType = 9; // INTENT_UNKNOWN
        int iDmg = 0;
        int iHits = 0;
        try
        {
            var nextMove = cr.Monster?.NextMove;
            if (nextMove?.Intents != null)
            {
                bool hasAtk = false, hasDef = false, hasBuff = false, hasDebuff = false, hasSummon = false;
                foreach (var intent in nextMove.Intents)
                {
                    if (intent is AttackIntent ai)
                    {
                        hasAtk = true;
                        int baseDmg;
                        if (ai.DamageCalc != null)
                        {
                            baseDmg = Math.Clamp((int)Math.Round(ai.DamageCalc()), 0, 32000);
                        }
                        else
                        {
                            // R2 L4 P2-5: Reverse enemy Weak/Strength when DamageCalc is null (matching 1P E2Ev3NativeCore.cs:2466-2472)!
                            double raw = ai.GetSingleDamage(cs.PlayerCreatures, cr);
                            int eStr = 0, eWeak = 0;
                            if (cr.Powers != null)
                            {
                                foreach (var pw in cr.Powers)
                                {
                                    if (pw.Id?.Entry == "STRENGTH_POWER") eStr = pw.Amount;
                                    else if (pw.Id?.Entry == "WEAK_POWER") eWeak = pw.Amount;
                                }
                            }
                            if (eWeak > 0) raw /= 0.75;
                            raw -= eStr;
                            baseDmg = Math.Clamp((int)Math.Round(raw), 0, 32000);
                        }
                        int reps = Math.Clamp(ai.Repeats, 1, 255);
                        if (iHits == 0)
                        {
                            iDmg = baseDmg;
                            iHits = reps;
                        }
                        else
                        {
                            // Multi-attack-intent composite move: preserve total hit count & average per-hit
                            int total = iDmg * iHits + baseDmg * reps;
                            iHits = Math.Clamp(iHits + reps, 1, 255);
                            iDmg = total / iHits;
                        }
                    }
                    else if (intent is DefendIntent) hasDef = true;
                    else if (intent is BuffIntent or HealIntent) hasBuff = true;
                    else if (intent is DebuffIntent or StatusIntent or CardDebuffIntent) hasDebuff = true;
                    else if (intent is SummonIntent) hasSummon = true;
                }
                if (hasAtk && hasDef) iType = 4;
                else if (hasAtk && hasDebuff) iType = 3;
                else if (hasAtk && hasBuff) iType = 2;
                else if (hasAtk) iType = 1;
                else if (hasBuff) iType = 5;
                else if (hasDebuff) iType = 6;
                else if (hasDef) iType = 7;
                else if (hasSummon) iType = 8;
            }
            if (cr.Monster is MegaCrit.Sts2.Core.Models.Monsters.WaterfallGiant && cr.Monster.NextMove?.StateId == "EXPLODE_MOVE" && cr.Powers != null)
            {
                foreach (var pw in cr.Powers)
                {
                    if (pw.Id?.Entry == "STEAM_ERUPTION_POWER" && pw.Amount > 0)
                    {
                        iDmg = pw.Amount;
                        iHits = 1;
                        iType = 1;
                        break;
                    }
                }
            }
        }
        catch { }

        var snap = new CoopEnemySnap
        {
            Slot = slot,
            MonsterId = LookupMonsterId(cr.Monster?.Id?.Entry),
            Hp = cr.CurrentHp,
            MaxHp = cr.MaxHp,
            Block = cr.Block,
            Alive = cr.IsAlive,
            IntentType = iType,
            IntentDamage = iDmg,
            IntentHits = iHits,
        };
        if (cr.Powers != null)
        {
            var pids = new List<int>();
            var pamts = new List<int>();
            foreach (var pw in cr.Powers)
            {
                pids.Add(LookupPowerId(pw.Id?.Entry));
                pamts.Add(pw.Amount);
            }
            snap.PowerIds = pids.ToArray();
            snap.PowerAmounts = pamts.ToArray();
        }
        return snap;
    }

    static int CombatPotionLocalAction(int slotIdx, int targetIdx)
    {
        if (slotIdx < 3) return 61 + slotIdx * 6 + targetIdx;
        if (slotIdx < 5) return 100 + (slotIdx - 3) * 6 + targetIdx;
        return 420 + (slotIdx - 5) * 6 + targetIdx;
    }

    static CoopLegalCandidateSnap[] BuildLegalCandidates(
        IRunState rs,
        CombatState? cs,
        CombatManager? cm,
        CoopHostSnapshot snap,
        List<Creature> liveEnemies,
        bool inCombat)
    {
        var cands = new List<CoopLegalCandidateSnap>();
        if (!inCombat || cs == null || cm == null) return cands.ToArray();

        // P1-12 FIX: Suppress normal combat candidates whenever either Host or Guest has an active modal selection!
        if (string.Equals(snap.Phase, "modal_select", StringComparison.OrdinalIgnoreCase) ||
            E2Ev3ScreenHooks.CurrentSelect != null ||
            string.Equals(snap.GuestUi?.Phase, "modal_select", StringComparison.OrdinalIgnoreCase))
            return cands.ToArray();

        // A4 P1-2: Do not emit actions during enemy turn, end-of-turn transitions, disabled input, or combat end!
        if (cm.IsEnemyTurnStarted || cm.EndingPlayerTurnPhaseOne || cm.EndingPlayerTurnPhaseTwo ||
            cm.PlayerActionsDisabled || cm.IsOverOrEnding || cs.CurrentSide != CombatSide.Player)
            return cands.ToArray();

        for (int slot = 0; slot < snap.Players.Length && slot < rs.Players.Count; slot++)
        {
            var pSnap = snap.Players[slot];
            var player = rs.Players[slot];
            if (pSnap.IsDowned || pSnap.ReadyToEndTurn) continue;
            var allyPlayer = rs.Players[slot ^ 1];
            bool allyAlive = !snap.Players[slot ^ 1].IsDowned && allyPlayer.Creature != null && allyPlayer.Creature.IsAlive;
            int baseAct = slot * 512;

            var hand = player.PlayerCombatState?.Hand?.Cards;
            if (hand != null)
            {
                int nh = Math.Min(hand.Count, pSnap.HandCardIds.Length);
                for (int hi = 0; hi < nh; hi++)
                {
                    if (!pSnap.HandPlayable[hi]) continue;
                    var card = hand[hi];
                    string cTitle = card.Title ?? card.Id?.Entry ?? $"hand[{hi}]";
                    TargetType tt = card.TargetType;

                    if (tt == TargetType.AnyEnemy)
                    {
                        for (int ei = 0; ei < liveEnemies.Count && ei < snap.Enemies.Length; ei++)
                        {
                            var ecr = liveEnemies[ei];
                            if (!ecr.IsAlive || !ecr.IsHittable || !card.CanPlayTargeting(ecr)) continue;
                            int localAct = 1 + hi * 6 + ei;
                            cands.Add(new CoopLegalCandidateSnap
                            {
                                Slot = slot,
                                JointActionId = baseAct + localAct,
                                LocalActionId = localAct,
                                ActionKind = "play_card",
                                HandIndex = hi,
                                TargetIndex = ei,
                                CardId = pSnap.HandCardIds[hi],
                                EnergyCost = pSnap.HandCosts[hi],
                                StarCost = pSnap.HandStarCosts[hi],
                                Label = $"P{slot}: {cTitle} -> {ecr.Name ?? $"Enemy[{ei}]"}",
                            });
                        }
                    }
                    else if (tt == TargetType.AnyAlly)
                    {
                        int ally = slot ^ 1;
                        if (allyAlive && allyPlayer.Creature != null && card.CanPlayTargeting(allyPlayer.Creature))
                        {
                            int localAct = 1 + hi * 6;
                            cands.Add(new CoopLegalCandidateSnap
                            {
                                Slot = slot,
                                JointActionId = baseAct + localAct,
                                LocalActionId = localAct,
                                ActionKind = "play_card_ally",
                                HandIndex = hi,
                                TargetIndex = 100 + ally,
                                CardId = pSnap.HandCardIds[hi],
                                EnergyCost = pSnap.HandCosts[hi],
                                StarCost = pSnap.HandStarCosts[hi],
                                Label = $"P{slot}: {cTitle} -> P{ally}",
                            });
                        }
                    }
                    else if (tt == TargetType.AnyPlayer)
                    {
                        // R2 L4 P1-8: Avoid colliding JointActionId; target Self (fallback Ally only if Self invalid).
                        if (player.Creature != null && card.CanPlayTargeting(player.Creature))
                        {
                            int localAct = 1 + hi * 6;
                            cands.Add(new CoopLegalCandidateSnap
                            {
                                Slot = slot,
                                JointActionId = baseAct + localAct,
                                LocalActionId = localAct,
                                ActionKind = "play_card",
                                HandIndex = hi,
                                TargetIndex = -1,
                                CardId = pSnap.HandCardIds[hi],
                                EnergyCost = pSnap.HandCosts[hi],
                                StarCost = pSnap.HandStarCosts[hi],
                                Label = $"P{slot}: {cTitle} -> Self",
                            });
                        }
                        else
                        {
                            int ally = slot ^ 1;
                            if (allyAlive && allyPlayer.Creature != null && card.CanPlayTargeting(allyPlayer.Creature))
                            {
                                int localAct = 1 + hi * 6;
                                cands.Add(new CoopLegalCandidateSnap
                                {
                                    Slot = slot,
                                    JointActionId = baseAct + localAct,
                                    LocalActionId = localAct,
                                    ActionKind = "play_card_ally",
                                    HandIndex = hi,
                                    TargetIndex = 100 + ally,
                                    CardId = pSnap.HandCardIds[hi],
                                    EnergyCost = pSnap.HandCosts[hi],
                                    StarCost = pSnap.HandStarCosts[hi],
                                    Label = $"P{slot}: {cTitle} -> P{ally}",
                                });
                            }
                        }
                    }
                    else
                    {
                        int localAct = 1 + hi * 6;
                        cands.Add(new CoopLegalCandidateSnap
                        {
                            Slot = slot,
                            JointActionId = baseAct + localAct,
                            LocalActionId = localAct,
                            ActionKind = "play_card",
                            HandIndex = hi,
                            TargetIndex = -1,
                            CardId = pSnap.HandCardIds[hi],
                            EnergyCost = pSnap.HandCosts[hi],
                            StarCost = pSnap.HandStarCosts[hi],
                            Label = $"P{slot}: {cTitle}",
                        });
                    }
                }
            }

            // A4 P1-2: Combat potion candidates (Self/Enemy + AnyPlayer targeting Ally!)
            bool potionsLocked = RunManager.Instance?.IsPotionUseLocked == true;
            if (!potionsLocked)
            {
                int npSlots = Math.Min(player.PotionSlots.Count, 10);
                for (int ps = 0; ps < npSlots; ps++)
                {
                    var pot = player.PotionSlots[ps];
                    if (pot == null || pot.IsQueued || pot.HasBeenRemovedFromState || !pot.PassesCustomUsabilityCheck)
                        continue;
                    if (pot.Usage.ToString() == "Automatic") continue;
                    string pTitle = pot.Title?.GetFormattedText() ?? pot.Id?.Entry ?? $"Potion[{ps}]";

                    if (pot.TargetType == TargetType.AnyEnemy)
                    {
                        for (int ei = 0; ei < liveEnemies.Count && ei < snap.Enemies.Length; ei++)
                        {
                            var ecr = liveEnemies[ei];
                            if (!ecr.IsAlive || !ecr.IsHittable || !pot.IsValidTarget(ecr)) continue;
                            int localAct = CombatPotionLocalAction(ps, ei);
                            cands.Add(new CoopLegalCandidateSnap
                            {
                                Slot = slot,
                                JointActionId = baseAct + localAct,
                                LocalActionId = localAct,
                                ActionKind = "use_potion",
                                OptionIndex = ps,
                                TargetIndex = ei,
                                Label = $"P{slot}: {pTitle} -> {ecr.Name ?? $"Enemy[{ei}]"}",
                            });
                        }
                    }
                    else
                    {
                        // R2 L4 P1-8 (Exact sts2.dll PotionModel.IsValidTarget IL): TargetType.AllAllies requires null!
                        Creature? selfTgt = pot.TargetType is TargetType.Self or TargetType.AnyPlayer
                            ? player.Creature
                            : null;
                        bool selfValid = pot.IsValidTarget(selfTgt) ||
                                         (selfTgt != null && pot.IsValidTarget(null)) ||
                                         (selfTgt == null && player.Creature != null && pot.IsValidTarget(player.Creature));
                        if (selfValid)
                        {
                            int localAct = CombatPotionLocalAction(ps, 0);
                            cands.Add(new CoopLegalCandidateSnap
                            {
                                Slot = slot,
                                JointActionId = baseAct + localAct,
                                LocalActionId = localAct,
                                ActionKind = "use_potion",
                                OptionIndex = ps,
                                TargetIndex = -1,
                                Label = $"P{slot}: {pTitle}",
                            });
                        }
                        if (pot.TargetType == TargetType.AnyPlayer && allyAlive && allyPlayer.Creature != null &&
                            pot.IsValidTarget(allyPlayer.Creature))
                        {
                            int ally = slot ^ 1;
                            int localAct = 480 + ps; // ACT_EXT_COMBAT_POT_ALLY_START + ps
                            cands.Add(new CoopLegalCandidateSnap
                            {
                                Slot = slot,
                                JointActionId = baseAct + localAct,
                                LocalActionId = localAct,
                                ActionKind = "use_potion_ally",
                                OptionIndex = ps,
                                TargetIndex = 100 + ally,
                                Label = $"P{slot}: {pTitle} -> P{ally}",
                            });
                        }
                    }
                }
            }

            // End Turn for player `slot`
            cands.Add(new CoopLegalCandidateSnap
            {
                Slot = slot,
                JointActionId = baseAct + 0,
                LocalActionId = 0,
                ActionKind = "end_turn",
                Label = $"P{slot}: End Turn",
            });
        }
        return cands.ToArray();
    }

    static void ExtractPile(IReadOnlyList<CardModel>? cards, out int[] ids, out bool[] upg)
    {
        if (cards == null || cards.Count == 0)
        {
            ids = Array.Empty<int>();
            upg = Array.Empty<bool>();
            return;
        }
        ids = new int[cards.Count];
        upg = new bool[cards.Count];
        for (int i = 0; i < cards.Count; i++)
        {
            ids[i] = LookupCardId(cards[i].Id?.Entry);
            upg[i] = cards[i].IsUpgraded;
        }
    }

    static int MapCharacterId(string? entry)
    {
        if (string.IsNullOrEmpty(entry)) return 0;
        string u = entry.ToUpperInvariant();
        if (u.Contains("SILENT")) return 1;
        if (u.Contains("FOOL")) return 2;
        if (u.Contains("NECROBINDER")) return 3;
        if (u.Contains("REGENT")) return 4;
        if (u.Contains("DEFECT")) return 5;
        return 0;
    }

    static int LookupCardId(string? entry) =>
        !string.IsNullOrEmpty(entry) && E2Ev3Ids.Cards.TryGetValue(entry, out int id) ? id : 0;

    static int LookupPowerId(string? entry) =>
        !string.IsNullOrEmpty(entry) && E2Ev3Ids.Powers.TryGetValue(entry, out int id) ? id : 0;

    static int LookupRelicId(string? entry) =>
        !string.IsNullOrEmpty(entry) && E2Ev3Ids.Relics.TryGetValue(entry, out int id) ? id : 0;

    static int LookupPotionId(string? entry) =>
        !string.IsNullOrEmpty(entry) && E2Ev3Ids.Potions.TryGetValue(entry, out int id) ? id : 0;

    static int LookupMonsterId(string? entry) =>
        !string.IsNullOrEmpty(entry) && E2Ev3Ids.Monsters.TryGetValue(entry, out int id) ? id : 0;
}
