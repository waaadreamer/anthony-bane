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
using MegaCrit.Sts2.Core.ValueProps;

namespace Sts2CombatAI.Coop;

/// <summary>
/// Extracts BOTH Host (slot 0) and Guest (slot 1) states directly from Host's lockstep
/// RunManager / CombatManager memory, merging Guest's lightweight UI heartbeat.
/// </summary>
public static class CoopStateExtractor
{
    static readonly FieldInfo? MomentumExtraDamageField =
        typeof(MegaCrit.Sts2.Core.Models.Enchantments.Momentum).GetField("_extraDamage", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? PaelsLegionCooldownField =
        typeof(MegaCrit.Sts2.Core.Models.Relics.PaelsLegion).GetField("_cooldown", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly PropertyInfo? CardPlayFinishedWasEtherealProp =
        typeof(MegaCrit.Sts2.Core.Combat.History.Entries.CardPlayFinishedEntry).GetProperty("WasEthereal", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
    static readonly FieldInfo? PowerInternalDataField =
        typeof(PowerModel).GetField("_internalData", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? RuinedHelmetUsedField =
        typeof(MegaCrit.Sts2.Core.Models.Relics.RuinedHelmet).GetField("_usedThisCombat", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? PermafrostUsedField =
        typeof(MegaCrit.Sts2.Core.Models.Relics.Permafrost).GetField("_activatedThisCombat", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? CentennialUsedField =
        typeof(MegaCrit.Sts2.Core.Models.Relics.CentennialPuzzle).GetField("_usedThisCombat", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? LavaLampDamagedField =
        typeof(MegaCrit.Sts2.Core.Models.Relics.LavaLamp).GetField("_tookDamageThisCombat", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? PaelsTearsLeftoverField =
        typeof(MegaCrit.Sts2.Core.Models.Relics.PaelsTears).GetField("_hadLeftoverEnergy", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? MusicBoxUsedField =
        typeof(MegaCrit.Sts2.Core.Models.Relics.MusicBox).GetField("_hasUsed", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? PaelsEyeUsedField =
        typeof(MegaCrit.Sts2.Core.Models.Relics.PaelsEye).GetField("_usedThisCombat", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? TeaDiscCombatsField =
        typeof(MegaCrit.Sts2.Core.Models.Relics.TeaOfDiscourtesy).GetField("_combatsLeft", BindingFlags.Instance | BindingFlags.NonPublic);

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
        snapshot.Phase = inCombat ? "combat" : DetectMacroPhase(rs);
        snapshot.Turn = inCombat && cs != null ? cs.RoundNumber : 0;
        // P2 FIX: Populate room_type (0=Monster, 1=Elite, 2=Boss) & biome cleanly!
        snapshot.RoomType = rs.CurrentRoom switch
        {
            CombatRoom cr when cr.RoomType == RoomType.Elite => 1,
            CombatRoom cr when cr.RoomType == RoomType.Boss => 2,
            _ => 0,
        };
        // CRITICAL FIX: Exact biome ID (OVERGROWTH=0, UNDERDOCKS=1, HIVE=2, GLORY=3) + exact ActBossIdx & Map progress!
        snapshot.Biome = E2Ev3ModAdvisor.BiomeOf(rs);
        snapshot.ActBossIdx = new[]
        {
            E2Ev3ModAdvisor.BossIdxOf(rs.Act?.BossEncounter),
            E2Ev3ModAdvisor.BossIdxOf(rs.Act?.SecondBossEncounter),
        };
        PopulateMapProgress(rs, snapshot);
        snapshot.Map = ExtractMapSnap(rs);
        snapshot.ElitesKilled = ExtractElitesKilled(rs);

        int totalExhaustedCombat = 0;
        int slowCardsSinceEnemy = 0;
        var enemyAtkHits = new Dictionary<Creature, int[]>(ReferenceEqualityComparer.Instance);
        var enemyOstyHits = new Dictionary<Creature, int>(ReferenceEqualityComparer.Instance);
        if (inCombat && cs != null && cm?.History?.Entries != null)
        {
            try
            {
                foreach (var h in cm.History.Entries)
                {
                    if (h is MegaCrit.Sts2.Core.Combat.History.Entries.CardExhaustedEntry)
                    {
                        totalExhaustedCombat++;
                    }
                    else if (h is MegaCrit.Sts2.Core.Combat.History.Entries.CardPlayStartedEntry cpsSlow && cpsSlow.HappenedThisTurn(cs))
                    {
                        slowCardsSinceEnemy++;
                    }
                    else if (h is MegaCrit.Sts2.Core.Combat.History.Entries.DamageReceivedEntry dr && dr.HappenedThisTurn(cs) && dr.Result?.Receiver != null)
                    {
                        if (dr.Result.Props.IsPoweredAttack() && dr.CardSource != null && dr.CardSource.Type == CardType.Attack)
                        {
                            var rec = dr.Result.Receiver;
                            if (dr.Dealer != null && (dr.Dealer == rs.Players[0].Osty || dr.Dealer == rs.Players[1].Osty))
                            {
                                enemyOstyHits.TryGetValue(rec, out int oh);
                                enemyOstyHits[rec] = oh + 1;
                            }
                            else if (dr.CardSource.Owner != null)
                            {
                                if (!enemyAtkHits.TryGetValue(rec, out var arr))
                                {
                                    arr = new int[2];
                                    enemyAtkHits[rec] = arr;
                                }
                                if (dr.CardSource.Owner == rs.Players[0]) arr[0]++;
                                else if (dr.CardSource.Owner == rs.Players[1]) arr[1]++;
                            }
                        }
                    }
                }
            }
            catch { }
        }
        snapshot.TotalCardsExhaustedCombat = totalExhaustedCombat;
        snapshot.SlowCardsPlayedSinceEnemy = slowCardsSinceEnemy;

        var players = new CoopPlayerSnap[2];
        for (int s = 0; s < 2; s++)
        {
            players[s] = ExtractPlayer(rs, rs.Players[s], s, inCombat, cm, cs);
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
                enemies.Add(ExtractEnemy(cr, cs, rs, ei, enemyAtkHits, enemyOstyHits));
                ei++;
            }
        }
        snapshot.Enemies = enemies.ToArray();
        snapshot.LegalCandidates = BuildLegalCandidates(rs, cs, cm, snapshot, liveEnemies, inCombat);
        return true;
    }

    public static void PopulateMapProgress(RunState rs, CoopHostSnapshot snap)
    {
        try
        {
            var map = rs.Map;
            if (map != null)
            {
                int maxRow = 0;
                foreach (var pt in map.GetAllMapPoints())
                    if (pt.coord.row > maxRow && pt.coord.row < 19) maxRow = pt.coord.row;
                int bossRow = map.BossMapPoint?.coord.row ?? (map.SecondBossMapPoint != null ? Math.Max(1, maxRow - 1) : maxRow);
                snap.MapBossRow = Math.Clamp(bossRow, 2, 17);
                snap.MapHasSecondBoss = map.SecondBossMapPoint != null;
                var cur = rs.CurrentMapCoord;
                snap.MapCurRow = cur.HasValue ? Math.Clamp(cur.Value.row, 0, 18) : 0;
                if (map.SecondBossMapPoint != null && cur.HasValue && cur.Value == map.SecondBossMapPoint.coord)
                    snap.BossStage = 1;
            }
        }
        catch { }
    }

    public static CoopMapSnap ExtractMapSnap(RunState rs, bool isMapPhase = false)
    {
        var ms = new CoopMapSnap();
        try
        {
            var map = rs.Map;
            if (map == null) return ms;

            int maxRow = 0;
            foreach (var pt in map.GetAllMapPoints())
                if (pt.coord.row > maxRow && pt.coord.row < 19) maxRow = pt.coord.row;
            int bossRow = map.BossMapPoint?.coord.row ?? (map.SecondBossMapPoint != null ? Math.Max(1, maxRow - 1) : maxRow);
            ms.NumRooms = (byte)Math.Clamp(Math.Max(1, bossRow - 1), 1, 16);
            ms.MapLength = (byte)Math.Clamp(bossRow, 2, 17);
            ms.HasSecondBoss = map.SecondBossMapPoint != null;

            var cur = rs.CurrentMapCoord;
            if (cur.HasValue)
            {
                ms.CurRow = (byte)Math.Clamp(cur.Value.row, 0, 18);
                ms.CurCol = (byte)Math.Clamp(cur.Value.col, 0, 6);
            }
            else
            {
                ms.CurRow = 0;
                ms.CurCol = (byte)Math.Clamp(map.StartingMapPoint?.coord.col ?? 3, 0, 6);
            }
            if (map.SecondBossMapPoint != null &&
                (cur == map.SecondBossMapPoint.coord ||
                 (isMapPhase && cur == map.BossMapPoint?.coord)))
            {
                ms.BossStage = 1;
            }

            foreach (var pt in map.GetAllMapPoints())
            {
                int row = pt.coord.row, col = pt.coord.col;
                if (row < 0 || row >= 19 || col < 0 || col >= 7) continue;
                int idx = row * 7 + col;
                ms.Exists[idx] = 1;
                ms.PointType[idx] = E2Ev3ModAdvisor.MapPointTypeByte(pt.PointType);
                byte mask = 0;
                foreach (var ch in pt.Children)
                    if (ch.coord.col >= 0 && ch.coord.col < 7) mask |= (byte)(1 << ch.coord.col);
                ms.ChildMask[idx] = mask;
            }
            // Ensure StartingMapPoint / BossMapPoint / SecondBossMapPoint are present even if GetAllMapPoints omits them
            void EnsureSpecialPoint(MegaCrit.Sts2.Core.Map.MapPoint? pt)
            {
                if (pt == null) return;
                int row = pt.coord.row, col = pt.coord.col;
                if (row < 0 || row >= 19 || col < 0 || col >= 7) return;
                int idx = row * 7 + col;
                ms.Exists[idx] = 1;
                ms.PointType[idx] = E2Ev3ModAdvisor.MapPointTypeByte(pt.PointType);
                byte mask = ms.ChildMask[idx];
                foreach (var ch in pt.Children)
                    if (ch.coord.col >= 0 && ch.coord.col < 7) mask |= (byte)(1 << ch.coord.col);
                ms.ChildMask[idx] = mask;
            }
            EnsureSpecialPoint(map.StartingMapPoint);
            EnsureSpecialPoint(map.BossMapPoint);
            EnsureSpecialPoint(map.SecondBossMapPoint);
            ms.Valid = true;
        }
        catch { }
        return ms;
    }

    public static int ExtractElitesKilled(RunState rs)
    {
        try
        {
            int elites = 0;
            for (int ai = 0; ai < rs.MapPointHistory.Count; ai++)
            {
                foreach (var h in rs.MapPointHistory[ai])
                    if (h.MapPointType == MegaCrit.Sts2.Core.Map.MapPointType.Elite) elites++;
            }
            if (rs.CurrentRoom is CombatRoom { RoomType: RoomType.Elite } &&
                CombatManager.Instance?.IsInProgress == true && elites > 0)
                elites--;
            return Math.Clamp(elites, 0, 255);
        }
        catch { return 0; }
    }

    public static CoopPlayerSnap[] ExtractMacroPlayers(RunState rs)
    {
        var players = new CoopPlayerSnap[2];
        for (int s = 0; s < 2 && s < rs.Players.Count; s++)
            players[s] = ExtractPlayer(rs, rs.Players[s], s, inCombat: false, cm: null, cs: null);
        return players;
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

    static CoopPlayerSnap ExtractPlayer(RunState rs, Player p, int slot, bool inCombat, CombatManager? cm, CombatState? cs)
    {
        var c = p.Creature;
        var pcs = p.PlayerCombatState;
        int extraBaseMaxE = 0;
        if (!inCombat)
        {
            foreach (var rel in p.Relics)
            {
                if (rel.IsMelted) continue;
                string e = rel.Id?.Entry ?? "";
                if (e is "VELVET_CHOKER" or "PHILOSOPHERS_STONE" or "SOZU" or "ECTOPLASM" or "PRISMATIC_GEM"
                    or "SPIKED_GAUNTLETS" or "BLESSED_ANTLER" or "BLOOD_SOAKED_ROSE" or "WHISPERING_EARRING")
                    extraBaseMaxE++;
            }
        }
        int dynMaxE = 0;
        if (inCombat && cs != null && c != null)
        {
            foreach (var pw in c.Powers)
            {
                string pe = pw.Id?.Entry ?? "";
                if (pe == "PYRE_POWER" || pe == "DEMESNE_POWER" || pe == "FRIENDSHIP_POWER") dynMaxE += pw.Amount;
                else if (pe == "WASTE_AWAY_POWER") dynMaxE -= pw.Amount;
            }
            foreach (var rel in p.Relics)
            {
                if (rel.IsMelted) continue;
                string rn = rel.Id?.Entry ?? "";
                if (rn == "BREAD") dynMaxE += (cs.RoundNumber == 1 ? -2 : 1);
                else if (rn == "PAELS_FLESH" && cs.RoundNumber >= 3) dynMaxE += 1;
                else if (rn == "PUMPKIN_CANDLE" && !rel.IsUsedUp && rel.Status != MegaCrit.Sts2.Core.Entities.Relics.RelicStatus.Disabled && rel.DisplayAmount > 0) dynMaxE += 1;
            }
        }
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
            MaxEnergy = pcs != null ? Math.Clamp(pcs.MaxEnergy - dynMaxE, 1, 99) : Math.Clamp(p.MaxEnergy + extraBaseMaxE, 1, 10),
            Stars = pcs?.Stars ?? 0,
            OstyAlive = p.Osty is { IsAlive: true },
            OstyHp = p.Osty?.CurrentHp ?? 0,
            OstyMaxHp = p.Osty?.MaxHp ?? 0,
            ArrowSlotsTotal = pcs?.Arrows?.Count ?? 0,
            ArrowSlotsAvail = pcs?.AvailableArrowCount ?? 0,
            OrbSlotCount = pcs?.OrbQueue?.Capacity ?? 0,
            IsDowned = c != null && c.CurrentHp <= 0,
            // PlayerActionsDisabled in sts2.dll is LOCAL-PLAYER-ONLY (set by OnEndedTurnLocally() when Host clicks End Turn!).
            // Apply it strictly to the local player so ending Host's turn NEVER blanks Guest's combat recommendations!
            ReadyToEndTurn = cm != null && (cm.IsPlayerReadyToEndTurn(p) || (MegaCrit.Sts2.Core.Context.LocalContext.IsMe(p) && cm.PlayerActionsDisabled)),
        };

        // v2 RunState odds & event_combat_tag
        try
        {
            snap.CardRareOffset = (float)p.PlayerOdds.CardRarity.CurrentValue;
            var unk = rs.Odds.UnknownMapPoint;
            snap.UnkMonsterOdds = (float)unk.MonsterOdds;
            snap.UnkTreasureOdds = (float)unk.TreasureOdds;
            snap.UnkShopOdds = (float)unk.ShopOdds;
            snap.PotionDropOdds = (float)p.PlayerOdds.PotionReward.CurrentValue;
        }
        catch { }
        try
        {
            string encKey = "";
            if (cs?.Encounter != null) encKey = (cs.Encounter.Id?.Entry ?? "").ToUpperInvariant();
            else if (rs.CurrentRoom is CombatRoom crTag) encKey = (crTag.Encounter?.Id?.Entry ?? "").ToUpperInvariant();
            else if (rs.CurrentRoom is EventRoom evRmTag) encKey = (evRmTag.CanonicalEvent?.Id?.Entry ?? "").ToUpperInvariant();
            if (encKey.Contains("FAKE_MERCHANT")) snap.EventCombatTag = 6;
            else if (encKey.Contains("MYSTERIOUS_KNIGHT")) snap.EventCombatTag = 7;
            else if (encKey.Contains("BATTLEWORN_DUMMY")) snap.EventCombatTag = 4;
        }
        catch { }

        var playedThisTurn = new HashSet<CardModel>(ReferenceEqualityComparer.Instance);
        int totalCardsPlayedCombat = 0;
        if (inCombat && cs != null && cm?.History?.Entries != null)
        {
            try
            {
                int cp = 0, ap = 0, sp = 0, manualCp = 0, boundP = 0, discT = 0, shivT = 0, drawnC = 0, tdc = 0;
                int firstSerT = 0, zeroAtkT = 0, orbsChan = 0, lightChan = 0, enSpentT = 0, statDrawT = 0;
                int sGainT = 0, sSpendT = 0, cGenC = 0;
                int ethC = 0, ostyAtkT = 0, nonInitDrawT = 0;
                int wahT = 0, choT = 0, kiT = 0, blkT = 0, slyT = 0, sadGen = 0, melodyEpoch = 0;
                byte ntf = 0;
                bool exhT = false, lostHpT = false;
                bool anyBlkC = false, anyPowC = false, anyCardC = false, exhSklC = false, anyEnemyDebuffByCardC = false;
                var ostyRef = p.Osty;
                foreach (var h in cm.History.Entries)
                {
                    if (h is MegaCrit.Sts2.Core.Combat.History.Entries.CardPlayStartedEntry cps && cps.CardPlay.Card.Owner == p)
                    {
                        var cc = cps.CardPlay.Card;
                        totalCardsPlayedCombat++;
                        anyCardC = true;
                        if (cc.Type == CardType.Power) anyPowC = true;
                        bool hasBlkVar = cc.DynamicVars != null && cc.DynamicVars.TryGetValue("Block", out var blkDv) && blkDv.BaseValue > 0;
                        if (hasBlkVar) anyBlkC = true;
                        if (cps.HappenedThisTurn(cs))
                        {
                            cp++;
                            playedThisTurn.Add(cc);
                            if (!cps.CardPlay.IsAutoPlay) manualCp++;
                            if (cps.CardPlay.IsAutoPlay && cc.Keywords.Contains(CardKeyword.Sly)) slyT++;
                            if (cps.CardPlay.IsFirstInSeries) firstSerT++;
                            if (hasBlkVar) blkT++;
                            if (cc.Type == CardType.Attack)
                            {
                                ap++;
                                if (cps.CardPlay.Resources.EnergyValue == 0) zeroAtkT++;
                            }
                            else if (cc.Type == CardType.Skill) sp++;
                            if (cc.Id?.Entry == "SHIV") shivT++;
                            if (E2Ev3ModAdvisor.AfflictionFlagsOf(cc) == 1) boundP++;
                            if (cc.Tags.Contains(CardTag.Wah)) wahT++;
                            if (cc.Tags.Contains(CardTag.Cho)) choT++;
                            if (cc.Tags.Contains(CardTag.Ki)) kiT++;
                        }
                    }
                    else if (h is MegaCrit.Sts2.Core.Combat.History.Entries.CardPlayFinishedEntry cpf && cpf.CardPlay.Card.Owner == p)
                    {
                        bool wasEth = CardPlayFinishedWasEtherealProp?.GetValue(cpf) is bool we
                            ? we
                            : cpf.CardPlay.Card.Keywords.Contains(CardKeyword.Ethereal);
                        if (wasEth) ethC++;
                    }
                    else if (h is MegaCrit.Sts2.Core.Combat.History.Entries.CardDrawnEntry cd && cd.Card.Owner == p)
                    {
                        drawnC++;
                        if (cd.HappenedThisTurn(cs))
                        {
                            if (!cd.FromHandDraw) nonInitDrawT++;
                            if (cd.Card.Type == CardType.Status) statDrawT++;
                        }
                    }
                    else if (h is MegaCrit.Sts2.Core.Combat.History.Entries.CardDiscardedEntry cdi && cdi.Card.Owner == p && cdi.HappenedThisTurn(cs))
                    {
                        discT++;
                    }
                    else if (h is MegaCrit.Sts2.Core.Combat.History.Entries.CardExhaustedEntry ce && ce.Card.Owner == p)
                    {
                        if (ce.Card.Type == CardType.Skill) exhSklC = true;
                        if (ce.HappenedThisTurn(cs)) exhT = true;
                    }
                    else if (h is MegaCrit.Sts2.Core.Combat.History.Entries.DamageReceivedEntry dr && dr.Result.Receiver == c && dr.Result.UnblockedDamage > 0)
                    {
                        tdc++;
                        if (dr.HappenedThisTurn(cs)) lostHpT = true;
                    }
                    else if (h is MegaCrit.Sts2.Core.Combat.History.Entries.OrbChanneledEntry oce && oce.Actor == c)
                    {
                        orbsChan++;
                        if (oce.Orb is MegaCrit.Sts2.Core.Models.Orbs.LightningOrb) lightChan++;
                    }
                    else if (h is MegaCrit.Sts2.Core.Combat.History.Entries.EnergySpentEntry ese && ese.Actor == c && ese.HappenedThisTurn(cs))
                    {
                        if (ese.Amount > 0) enSpentT += ese.Amount;
                    }
                    else if (h is MegaCrit.Sts2.Core.Combat.History.Entries.StarsModifiedEntry sme && sme.Actor == c && sme.HappenedThisTurn(cs))
                    {
                        if (sme.Amount > 0) sGainT += sme.Amount;
                        else if (sme.Amount < 0) sSpendT += -sme.Amount;
                    }
                    else if (h is MegaCrit.Sts2.Core.Combat.History.Entries.CardGeneratedEntry cg)
                    {
                        if (cg.Creator == p) cGenC++;
                        if (cg.Card.Id?.Entry == "SADNESS" && (cg.Creator == p || cg.Card.Owner == p)) sadGen++;
                    }
                    else if (h is MegaCrit.Sts2.Core.Combat.History.Entries.CreatureAttackedEntry cae && ostyRef != null && cae.Actor == ostyRef && cae.HappenedThisTurn(cs))
                    {
                        ostyAtkT++;
                        ntf |= 2;
                    }
                    else if (h is MegaCrit.Sts2.Core.Combat.History.Entries.PowerReceivedEntry pr)
                    {
                        if (pr.HappenedThisTurn(cs) && pr.Power.Id?.Entry == "DOOM_POWER" && pr.Amount > 0 &&
                            (pr.Applier == c || (ostyRef != null && pr.Applier == ostyRef)))
                        {
                            ntf |= 1;
                        }
                        if (pr.Applier == c && pr.Actor != c && pr.Power.Type == MegaCrit.Sts2.Core.Entities.Powers.PowerType.Debuff)
                        {
                            anyEnemyDebuffByCardC = true;
                        }
                    }
                    else if (h.GetType().Name == "MelodiesLostEntry" && h.HappenedThisTurn(cs))
                    {
                        var actorProp = h.GetType().GetProperty("Actor", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
                        if (actorProp != null && ReferenceEquals(actorProp.GetValue(h), c)) { wahT = 0; choT = 0; kiT = 0; melodyEpoch++; }
                    }
                }
                snap.CardsPlayedTurn = cp;
                snap.AttacksPlayedTurn = ap;
                snap.AttacksStartedTurn = ap;
                snap.SkillsPlayedTurn = sp;
                snap.BlockCardsThisTurn = blkT;
                snap.SlyTriggeredTurn = slyT;
                snap.ManualCardsPlayedTurn = manualCp;
                snap.BoundPlayedTurn = boundP;
                snap.DiscardsThisTurn = discT;
                snap.ShivsPlayedTurn = shivT;
                snap.ExhaustedThisTurn = exhT;
                snap.LostHpThisTurn = lostHpT;
                snap.CardsDrawnCombat = drawnC;
                snap.TimesDamagedCombat = tdc;
                snap.FirstInSeriesPlaysTurn = firstSerT;
                snap.OrbsChanneledCombat = orbsChan;
                snap.LightningChanneledCombat = lightChan;
                snap.EnergySpentTurn = enSpentT;
                snap.StatusDrawnTurn = statDrawT;
                if (statDrawT > 0) snap.DefectTurnFlags |= 2;
                snap.FeralZeroAtksTurn = zeroAtkT;
                snap.StarsGainedTurn = sGainT;
                snap.StarsSpentTurn = sSpendT;
                snap.CardsGeneratedCombat = cGenC;
                snap.EtherealPlayedCombat = ethC;
                snap.OstyAttacksTurn = ostyAtkT;
                snap.NonInitialDrawsTurn = nonInitDrawT;
                snap.NecroTurnFlags = ntf;
                snap.WahStartedTurn = wahT;
                snap.ChoStartedTurn = choT;
                snap.KiStartedTurn = kiT;
                snap.SadnessGeneratedCombat = (byte)Math.Clamp(sadGen, 0, 255);
                ushort rflags = 0;
                if (lostHpT) rflags |= (1 << 1);
                if (tdc > 0) rflags |= (1 << 3);
                if (anyBlkC) rflags |= (1 << 4);
                if (anyPowC) rflags |= (1 << 5);
                if (anyCardC) rflags |= (1 << 7);
                byte rflags2 = 0;
                if (exhSklC) rflags2 |= (1 << 0);
                if (anyEnemyDebuffByCardC) rflags2 |= (1 << 1);
                // Refine single-use / stateful combat relics directly from sts2.dll RelicModel.Status!
                foreach (var rel in p.Relics)
                {
                    string rn = rel.Id?.Entry ?? "";
                    bool dis = rel.IsMelted || rel.Status == MegaCrit.Sts2.Core.Entities.Relics.RelicStatus.Disabled || rel.IsUsedUp;
                    if (rn == "VAMBRACE" && dis) rflags |= (1 << 4);
                    else if (rn == "PERMAFROST" && (dis || (PermafrostUsedField?.GetValue(rel) is bool pfu && pfu))) rflags |= (1 << 5);
                    else if (rn == "CENTENNIAL_PUZZLE" && (dis || (CentennialUsedField?.GetValue(rel) is bool cpu && cpu))) rflags |= (1 << 3);
                    else if (rn == "THROWING_AXE" && dis) rflags |= (1 << 7);
                    else if (rn == "RUINED_HELMET" && (dis || (RuinedHelmetUsedField?.GetValue(rel) is bool rhu && rhu))) rflags |= (1 << 2);
                    else if (rn == "PUMPKIN_CANDLE" && !dis && rel.DisplayAmount > 0) rflags |= (1 << 11);
                    else if (rn == "PAELS_TEARS" && (rel.Status == MegaCrit.Sts2.Core.Entities.Relics.RelicStatus.Active || (PaelsTearsLeftoverField?.GetValue(rel) is bool ptl && ptl))) rflags |= (1 << 8);
                    else if (rn == "BURNING_STICKS" && dis) rflags2 |= (1 << 0);
                    else if (rn == "UNSETTLING_LAMP" && dis) rflags2 |= (1 << 1);
                    else if (rn == "LAVA_LAMP" && (dis || (LavaLampDamagedField?.GetValue(rel) is bool lld && lld))) rflags2 |= (1 << 4);
                    else if (rn == "MUSIC_BOX" && (dis || ap > 0 || (MusicBoxUsedField?.GetValue(rel) is bool mbu && mbu))) rflags2 |= (1 << 5);
                    else if (rn == "PAELS_EYE" && (dis || (PaelsEyeUsedField?.GetValue(rel) is bool peu && peu))) rflags2 |= (1 << 6);
                    else if (rn == "PAELS_LEGION" && (dis || rel.Status != MegaCrit.Sts2.Core.Entities.Relics.RelicStatus.Active)) rflags2 |= (1 << 7);
                }
                snap.RelicFlags = rflags;
                snap.RelicFlags2 = rflags2;

                // Character power internals (Feral, Orbit, Monologue, VoidForm, PaleBlueDot, Encore, Ennui, Surrounded, Lullaby, Nightmare)
                var powIntFld = PowerInternalDataField;
                byte orbCnt = 0, monoCnt = 0;
                var nmIds = new List<int>(3);
                var nmUpg = new List<bool>(3);
                if (c?.Powers != null)
                {
                    foreach (var pw in c.Powers)
                    {
                        string pe = pw.Id?.Entry ?? "";
                        if (pe == "NIGHTMARE_POWER" && nmIds.Count < 3)
                        {
                            try
                            {
                                object? ndata = powIntFld?.GetValue(pw);
                                if (ndata != null)
                                {
                                    foreach (var f in ndata.GetType().GetFields(BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic))
                                    {
                                        if (f.GetValue(ndata) is CardModel nmCard)
                                        {
                                            int nmCid = LookupCardId(nmCard.Id?.Entry);
                                            if (nmCid > 0) { nmIds.Add(nmCid); nmUpg.Add(nmCard.IsUpgraded); }
                                            break;
                                        }
                                    }
                                }
                            }
                            catch { }
                        }
                        else if (pw is MegaCrit.Sts2.Core.Models.Powers.LullabyPower lp)
                        {
                            bool lPaid = false;
                            try
                            {
                                object? ldata = powIntFld?.GetValue(lp);
                                var pcF = ldata?.GetType().GetField("paidCompletions", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
                                if (pcF?.GetValue(ldata) is HashSet<int> paidSet && paidSet.Contains(melodyEpoch))
                                    lPaid = true;
                            }
                            catch { }
                            if (!lPaid)
                            {
                                var lf = lp.GetType().GetField("_proccdThisTurn", BindingFlags.Instance | BindingFlags.NonPublic | BindingFlags.Public);
                                if (lf?.GetValue(lp) is bool lb && lb) lPaid = true;
                            }
                            if (lPaid) snap.LullabyPaid = true;
                        }
                        else if (pe == "FERAL_POWER")
                        {
                            try
                            {
                                object? fd = powIntFld?.GetValue(pw);
                                var zf = fd?.GetType().GetField("zeroCostAttacksPlayed", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
                                snap.FeralZeroAtksTurn = (zf?.GetValue(fd) is int zv) ? zv : Math.Max(0, pw.Amount - pw.DisplayAmount);
                            }
                            catch { }
                        }
                        else if (pe == "ORBIT_POWER" && orbCnt < 4)
                        {
                            int es = ((4 - pw.DisplayAmount) % 4 + 4) % 4;
                            try
                            {
                                object? od = powIntFld?.GetValue(pw);
                                var esf = od?.GetType().GetField("energySpent", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
                                if (esf?.GetValue(od) is int esv) es = Math.Max(0, esv) % 4;
                            }
                            catch { }
                            snap.OrbitInstSpent[orbCnt++] = (byte)es;
                        }
                        else if (pe == "MONOLOGUE_POWER" && monoCnt < 4)
                        {
                            snap.MonologueInstApplied[monoCnt++] = (byte)Math.Clamp(pw.DisplayAmount, 0, 255);
                        }
                        else if (pe == "VOID_FORM_POWER")
                        {
                            try
                            {
                                object? vd = powIntFld?.GetValue(pw);
                                var cpf2 = vd?.GetType().GetField("cardsPlayedThisTurn", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
                                if (cpf2?.GetValue(vd) is int cpv) snap.VoidFormPlayedTurn = cpv;
                            }
                            catch { }
                        }
                        else if (pe == "PALE_BLUE_DOT_POWER")
                        {
                            try
                            {
                                object? pd = powIntFld?.GetValue(pw);
                                var af = pd?.GetType().GetField("alreadyActivatedThisTurn", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
                                if (af?.GetValue(pd) is bool act && act) snap.RegentTurnFlags |= 4;
                            }
                            catch { }
                        }
                        else if (pw is MegaCrit.Sts2.Core.Models.Powers.EncorePower ep)
                        {
                            try
                            {
                                object? ed = powIntFld?.GetValue(ep);
                                var nf = ed?.GetType().GetField("numberOfCardsPlayedSinceApplied", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
                                if (nf?.GetValue(ed) is int pl) snap.EncorePlayedSince = pl;
                            }
                            catch { }
                        }
                        else if (pw is MegaCrit.Sts2.Core.Models.Powers.EnnuiPower enp && enp.DynamicVars.TryGetValue("Cards", out var cv))
                        {
                            snap.EnnuiSadnessAmt = (int)Math.Round(cv.BaseValue);
                        }
                        else if (pw is MegaCrit.Sts2.Core.Models.Powers.SurroundedPower surr)
                        {
                            snap.FacingEnemy = (sbyte)(surr.Facing == MegaCrit.Sts2.Core.Models.Powers.SurroundedPower.Direction.Left ? 0 : 1);
                        }
                    }
                }
                snap.OrbitInstCnt = orbCnt;
                snap.MonologueInstCnt = monoCnt;
                if (nmIds.Count > 0)
                {
                    snap.NightmareIds = nmIds.ToArray();
                    snap.NightmareUpgraded = nmUpg.ToArray();
                }
            }
            catch { }
        }

        if (inCombat && pcs != null)
        {
            bool hasMasterPlanner = c?.Powers?.Any(pw => pw.Id?.Entry == "MASTER_PLANNER_POWER" && pw.Amount > 0) == true;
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
                snap.HandEnchIds = new byte[n];
                snap.HandEnchAmts = new byte[n];
                snap.HandAfflictions = new byte[n];
                snap.HandExtraFlags = new byte[n];
                snap.HandMisc = new short[n];
                snap.HandCostDeltaUntilPlayed = new sbyte[n];
                snap.HandCostDeltaCombat = new sbyte[n];
                snap.HandReplayCount = new byte[n];
                snap.HandEnchantExtra = new short[n];
                ushort cefUsedMask = 0;
                int roundNum = cs?.RoundNumber ?? 1;
                bool isConf = c?.Powers?.Any(pw => pw.Id?.Entry == "CONFUSED_POWER" && pw.Amount > 0) == true;
                for (int i = 0; i < n; i++)
                {
                    var card = hand[i];
                    snap.HandCardIds[i] = LookupCardId(card.Id?.Entry);
                    snap.HandUpgraded[i] = card.IsUpgraded;
                    byte cfTmp = 0;
                    E2Ev3ModAdvisor.FillCardCostAndFlags(card, ref cfTmp, out sbyte cOv, out sbyte cDeltaUp, isConf, snap.AttacksPlayedTurn, snap.SkillsPlayedTurn);
                    // P0 FIX (100% parity with 1P E2Ev3NativeCore): hand_cost maps to C++ ci.cost_override (-1 = no override).
                    // Never bake cost_delta_until_played / cost_delta_combat into hand_cost, or C++ applies the delta TWICE!
                    int rawLocalCost = card.EnergyCost?.GetWithModifiers(CostModifiers.Local) ?? 0;
                    snap.HandCosts[i] = (card.EnergyCost?.CostsX == true)
                        ? 0
                        : (rawLocalCost < 0 ? -2 : cOv);
                    snap.HandStarCosts[i] = card.HasStarCostX
                        ? 0
                        : Math.Max(0, card.GetStarCostWithModifiers());
                    snap.HandTargetTypes[i] = (int)card.TargetType;
                    snap.HandPlayable[i] = card.CanPlay();
                    snap.HandEnchIds[i] = E2Ev3ModAdvisor.EnchantIdOf(card);
                    snap.HandEnchAmts[i] = E2Ev3ModAdvisor.EnchantAmtOf(card);
                    try
                    {
                        var en = card.Enchantment;
                        if (en is MegaCrit.Sts2.Core.Models.Enchantments.Momentum mom &&
                            MomentumExtraDamageField?.GetValue(mom) is int momEx)
                            snap.HandEnchantExtra[i] = (short)Math.Clamp(momEx, -32000, 32000);
                        else if (en is { Status: MegaCrit.Sts2.Core.Entities.Enchantments.EnchantmentStatus.Disabled })
                            cefUsedMask |= (ushort)(1 << i);
                    }
                    catch { }
                    snap.HandAfflictions[i] = E2Ev3ModAdvisor.AfflictionFlagsOf(card);
                    snap.HandMisc[i] = E2Ev3ModAdvisor.CardMiscOf(card, totalCardsPlayedCombat, playedThisTurn, roundNum);
                    snap.HandCostDeltaUntilPlayed[i] = cDeltaUp;
                    snap.HandCostDeltaCombat[i] = E2Ev3ModAdvisor.CombatCostDeltaOf(card);
                    snap.HandReplayCount[i] = E2Ev3ModAdvisor.CardBaseReplayCountOf(card);
                    byte xf = 0;
                    try
                    {
                        if (card.Keywords.Contains(CardKeyword.Exhaust)) xf |= 0x01;
                        if (card.Keywords.Contains(CardKeyword.Ethereal)) xf |= 0x02;
                        if (card.Keywords.Contains(CardKeyword.Retain)) xf |= 0x04;
                        if (card.Keywords.Contains(CardKeyword.Innate)) xf |= 0x08;
                        if ((cfTmp & 32) != 0) xf |= 0x10; // CF_FREE_TURN
                        if ((cfTmp & 64) != 0) xf |= 0x20; // CF_FREE_COMBAT
                        if (card.Keywords.Contains(CardKeyword.Sly))
                        {
                            xf |= 0x40;
                            if (hasMasterPlanner) xf |= 0x80;
                        }
                    }
                    catch { }
                    snap.HandExtraFlags[i] = xf;
                }
                snap.HandCefUsedMask = cefUsedMask;
            }
            int roundNumP = cs?.RoundNumber ?? 1;
            ExtractPileRich(pcs.DrawPile?.Cards, totalCardsPlayedCombat, playedThisTurn, roundNumP,
                out var drawIds, out var drawUpg, out var drawCosts, out var drawEnchIds, out var drawEnchAmts, out var drawMisc);
            snap.DrawCardIds = drawIds;
            snap.DrawUpgraded = drawUpg;
            snap.DrawCosts = drawCosts;
            snap.DrawEnchIds = drawEnchIds;
            snap.DrawEnchAmts = drawEnchAmts;
            snap.DrawMisc = drawMisc;
            ExtractPileRich(pcs.DiscardPile?.Cards, totalCardsPlayedCombat, playedThisTurn, roundNumP,
                out var discIds, out var discUpg, out var discCosts, out var discEnchIds, out var discEnchAmts, out var discMisc);
            snap.DiscardCardIds = discIds;
            snap.DiscardUpgraded = discUpg;
            snap.DiscardCosts = discCosts;
            snap.DiscardEnchIds = discEnchIds;
            snap.DiscardEnchAmts = discEnchAmts;
            snap.DiscardMisc = discMisc;
            ExtractPileRich(pcs.ExhaustPile?.Cards, totalCardsPlayedCombat, playedThisTurn, roundNumP,
                out var exhIds, out var exhUpg, out _, out var exhEnchIds, out var exhEnchAmts, out var exhMisc);
            snap.ExhaustCardIds = exhIds;
            snap.ExhaustUpgraded = exhUpg;
            snap.ExhaustEnchIds = exhEnchIds;
            snap.ExhaustEnchAmts = exhEnchAmts;
            snap.ExhaustMisc = exhMisc;

            int maxBladeBonus = 0;
            int maxWitherDmg = 0;
            foreach (var pile in new[] { pcs.Hand?.Cards, pcs.DrawPile?.Cards, pcs.DiscardPile?.Cards, pcs.ExhaustPile?.Cards })
            {
                if (pile == null) continue;
                foreach (var bc in pile)
                {
                    string? cid = bc.Id?.Entry;
                    if (cid == "SOVEREIGN_BLADE" && bc.DynamicVars.TryGetValue("Damage", out var bd))
                        maxBladeBonus = Math.Max(maxBladeBonus, Math.Max(0, (int)Math.Round(bd.BaseValue) - 10));
                    else if (cid == "WITHER" && bc.DynamicVars.TryGetValue("Damage", out var wd))
                        maxWitherDmg = Math.Max(maxWitherDmg, (int)Math.Round(wd.BaseValue));
                }
            }
            snap.ForgeTotalCombat = maxBladeBonus;
            byte agInt = maxWitherDmg >= 6 ? (byte)Math.Clamp((maxWitherDmg / 3) - 1, 0, 20) : (byte)0;
            if (cs?.Enemies != null)
            {
                foreach (var ecr in cs.Enemies)
                {
                    if (ecr.Monster is MegaCrit.Sts2.Core.Models.Monsters.Aeonglass ag)
                    {
                        agInt = Math.Max(agInt, (byte)Math.Clamp(ag.WitherUpgradeCount, 0, 20));
                        break;
                    }
                }
            }
            snap.AeonglassIntensity = agInt;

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

        ExtractDeckWithEnchants(p.Deck?.Cards, out var deckIds, out var deckUpg, out var deckEnchIds, out var deckEnchAmts);
        snap.DeckCardIds = deckIds;
        snap.DeckUpgraded = deckUpg;
        snap.DeckEnchIds = deckEnchIds;
        snap.DeckEnchAmts = deckEnchAmts;

        // Filter out melted relics and unknown (0) relic IDs, and extract combat + v2 macro relic counters!
        var relIds = new List<int>(p.Relics.Count);
        int waxCount = 0, waxMelted = 0;
        foreach (var rel in p.Relics)
        {
            if (rel.IsWax)
            {
                waxCount++;
                if (rel.IsMelted) waxMelted++;
            }
            if (rel.IsMelted) continue;
            int rid = LookupRelicId(rel.Id?.Entry);
            if (rid > 0) relIds.Add(rid);
            string re = rel.Id?.Entry ?? "";
            if (re == "PEN_NIB") snap.PenNibCtr = Math.Clamp(rel.DisplayAmount, 0, 10);
            else if (re == "NUNCHAKU") snap.NunchakuCtr = Math.Clamp(rel.DisplayAmount, 0, 10);
            else if (re == "HAPPY_FLOWER") snap.HappyFlowerCtr = Math.Clamp(rel.DisplayAmount, 0, 3);
            else if (re == "PENDULUM") snap.PendulumCtr = Math.Clamp(rel.DisplayAmount, 0, 3);
            else if (re == "TUNING_FORK") snap.TuningForkCtr = Math.Clamp(rel.DisplayAmount, 0, 10);
            else if (re == "IRON_CLUB") snap.IronClubCtr = Math.Clamp(rel.DisplayAmount, 0, 4);
            else if (re == "KUSARIGAMA") snap.KusarigamaCtr = Math.Clamp(rel.DisplayAmount, 0, 3);
            else if (re == "GIRYA") snap.GiryaLifts = (byte)Math.Clamp(rel.DisplayAmount, 0, 3);
            else if (re == "JOSS_PAPER") snap.JossPaperCtr = (byte)Math.Clamp(rel.DisplayAmount, 0, 4);
            else if (re == "WING_BOOTS" || re == "WINGED_BOOTS") snap.WingedBootsCharges = Math.Clamp(rel.DisplayAmount, 0, 10);
            else if (rel is MegaCrit.Sts2.Core.Models.Relics.EmotionChip ec && ec.Status == MegaCrit.Sts2.Core.Entities.Relics.RelicStatus.Active)
                snap.DefectTurnFlags |= 1;
            else if (rel is MegaCrit.Sts2.Core.Models.Relics.Metronome mt)
            {
                var mf = typeof(MegaCrit.Sts2.Core.Models.Relics.Metronome).GetField("_orbsChanneled", BindingFlags.Instance | BindingFlags.NonPublic);
                snap.MetronomeOrbsChanneled = Math.Clamp(mf?.GetValue(mt) is int mv ? mv : mt.DisplayAmount, 0, 255);
            }
            else if (rel is MegaCrit.Sts2.Core.Models.Relics.GalacticDust gd)
                snap.GalacticDustCtr = Math.Max(0, gd.StarsSpent) % 10;
            else if (rel is MegaCrit.Sts2.Core.Models.Relics.MiniRegent mr)
            {
                var mrf = typeof(MegaCrit.Sts2.Core.Models.Relics.MiniRegent).GetField("_usedThisTurn", BindingFlags.Instance | BindingFlags.NonPublic);
                if (mrf?.GetValue(mr) is bool mru && mru) snap.RegentTurnFlags |= 1;
            }
            else if (rel is MegaCrit.Sts2.Core.Models.Relics.Regalite rg)
            {
                var rgf = typeof(MegaCrit.Sts2.Core.Models.Relics.Regalite).GetField("_usedThisTurn", BindingFlags.Instance | BindingFlags.NonPublic);
                if (rgf?.GetValue(rg) is bool rgu && rgu) snap.RegentTurnFlags |= 2;
            }
            else if (re == "PUMPKIN_CANDLE" && !rel.IsUsedUp && rel.Status != MegaCrit.Sts2.Core.Entities.Relics.RelicStatus.Disabled && rel.DisplayAmount > 0)
            {
                snap.RelicFlags |= (1 << 11);
                snap.PumpkinCandleLeft = (byte)Math.Clamp(rel.DisplayAmount, 0, 31);
            }
            else if (re == "PAELS_LEGION" && PaelsLegionCooldownField?.GetValue(rel) is int plCd)
                snap.PaelsLegionCd = Math.Clamp(plCd, 0, 2);
            else if (re == "WUPPY" && rel is MegaCrit.Sts2.Core.Models.Relics.Wuppy wRel)
            {
                snap.WuppyHp = Math.Clamp(wRel.CurrentHp, 0, 30000);
                snap.WuppyMaxHp = Math.Clamp(wRel.MaxHp, 0, 30000);
            }
            else if (rel is MegaCrit.Sts2.Core.Models.Relics.BoneTea bt)
                snap.BoneTeaLeft = (byte)Math.Clamp(bt.CombatsLeft, 0, 10);
            else if (rel is MegaCrit.Sts2.Core.Models.Relics.EmberTea et)
                snap.EmberTeaLeft = (byte)Math.Clamp(et.CombatsLeft, 0, 10);
            else if (rel is MegaCrit.Sts2.Core.Models.Relics.TeaOfDiscourtesy td)
                snap.TeaDiscourtesyLeft = (byte)Math.Clamp(TeaDiscCombatsField?.GetValue(td) is int tdcVal ? tdcVal : td.DisplayAmount, 0, 10);
            else if (rel is MegaCrit.Sts2.Core.Models.Relics.FurCoat fc)
                snap.FurCoatAct = (fc.FurCoatActIndex >= 0 && fc.FurCoatActIndex <= 2) ? (byte)(fc.FurCoatActIndex + 1) : (byte)0xFF;
            else if (rel is MegaCrit.Sts2.Core.Models.Relics.GoldenCompass gc)
                snap.GoldenCompassAct = (gc.GoldenPathAct >= 0 && gc.GoldenPathAct <= 2) ? (byte)(gc.GoldenPathAct + 1) : (byte)0xFF;
            else if (rel is MegaCrit.Sts2.Core.Models.Relics.SwordOfStone sos)
                snap.SwordOfStoneElites = (byte)Math.Clamp(sos.ElitesDefeated, 0, 10);
            else if (rel is MegaCrit.Sts2.Core.Models.Relics.PaelsWing pwRel)
                snap.PaelsWingSacrifices = (byte)Math.Clamp(pwRel.RewardsSacrificed, 0, 10);
            else if (rel is MegaCrit.Sts2.Core.Models.Relics.PaelsTooth ptRel)
                snap.PaelsToothCount = (byte)Math.Clamp(ptRel.DisplayAmount, 0, 10);
            else if (rel is MegaCrit.Sts2.Core.Models.Relics.WongosMysteryTicket wtRel)
                snap.WongoTicketCombatsLeft = (byte)(wtRel.GaveRelic ? 0 : Math.Clamp(5 - wtRel.CombatsFinished, 0, 10));
            else if (rel is MegaCrit.Sts2.Core.Models.Relics.ToyBox tbRel)
                snap.ToyBoxCombatsSeen = (byte)Math.Clamp(tbRel.CombatsSeen, 0, 30);
            else if (rel is MegaCrit.Sts2.Core.Models.Relics.FakeVenerableTeaSet fts)
                snap.FakeTeaSetReady = fts.GainEnergyInNextCombat;
            else if (rel is MegaCrit.Sts2.Core.Models.Relics.PollinousCore pcRel)
                snap.PollinousCoreCtr = (byte)Math.Clamp(pcRel.TurnsSeen, 0, 3);
            else if (rel is MegaCrit.Sts2.Core.Models.Relics.FakeHappyFlower fhf)
                snap.FakeHappyFlowerCtr = (byte)Math.Clamp(fhf.TurnsSeen, 0, 4);
        }
        snap.ToyBoxWaxCount = (byte)Math.Clamp(waxCount, 0, 10);
        snap.ToyBoxWaxMelted = (byte)Math.Clamp(waxMelted, 0, 10);
        try { snap.RemovalsUsed = Math.Clamp(p.ExtraFields.CardShopRemovalsUsed, 0, 255); } catch { }
        snap.RelicIds = relIds.ToArray();

        // R2 L4 P1-7: Report 0 for IsQueued / removed potions so C++ deduplication matches live usable slots 1-to-1!
        snap.PotionIds = p.PotionSlots.Select(pt =>
            (pt != null && !pt.IsQueued && !pt.HasBeenRemovedFromState) ? LookupPotionId(pt.Id?.Entry) : 0).ToArray();

        if (c?.Powers != null)
        {
            var pids = new List<int>();
            var pamts = new List<int>();
            foreach (var pw in c.Powers)
            {
                int pid = LookupPowerId(pw.Id?.Entry);
                int amt = E2Ev3ModAdvisor.PowerSyncAmtOf(pw);
                if (pid <= 0 || amt == 0) continue;
                int existing = pids.IndexOf(pid);
                if (existing >= 0) pamts[existing] = Math.Clamp(pamts[existing] + amt, -32000, 32000);
                else { pids.Add(pid); pamts.Add(amt); }
            }
            snap.PowerIds = pids.ToArray();
            snap.PowerAmounts = pamts.ToArray();
        }
        return snap;
    }

    // A4 P0-4: Extract exact Host-independent raw base damage, repeat count, IntentType, move_state, special_flags, and 2P debuff ownership!
    static CoopEnemySnap ExtractEnemy(
        Creature cr,
        CombatState cs,
        RunState rs,
        int slot,
        Dictionary<Creature, int[]> enemyAtkHits,
        Dictionary<Creature, int> enemyOstyHits)
    {
        int iType = 9; // INTENT_UNKNOWN
        int iDmg = 0;
        int iHits = 0;
        byte specialFlags = 0;
        byte moveState = 0;
        try
        {
            var nextMove = cr.Monster?.NextMove;
            string moveId = nextMove?.StateId ?? "";
            string monKey = cr.Monster?.Id?.Entry ?? "";
            if (moveId == "STUNNED")
                moveState = 0xFE;
            else if (monKey.Length > 0 && moveId.Length > 0 && E2Ev3MoveIds.MoveStateToIdx.TryGetValue((monKey, moveId), out byte exactMoveIdx))
                moveState = exactMoveIdx;

            if (cr.Monster is MegaCrit.Sts2.Core.Models.Monsters.WaterfallGiant)
            {
                if (moveId == "EXPLODE_MOVE" || moveId == "ABOUT_TO_BLOW_MOVE" || cr.HpDisplay == MegaCrit.Sts2.Core.Entities.Creatures.HpDisplay.InfiniteWithoutNumbers)
                    specialFlags |= 1;
            }
            else if (cr.Monster is MegaCrit.Sts2.Core.Models.Monsters.TestSubject && !cr.IsAlive)
            {
                specialFlags |= 8;
            }
            else if (cr.Monster is MegaCrit.Sts2.Core.Models.Monsters.DecimillipedeSegment && !cr.IsAlive && moveId == "REATTACH_MOVE")
            {
                specialFlags |= 4;
            }

            if (nextMove?.Intents != null)
            {
                bool hasAtk = false, hasDef = false, hasBuff = false, hasDebuff = false, hasSummon = false, hasStun = false;
                foreach (var intent in nextMove.Intents)
                {
                    if (intent is StunIntent) hasStun = true;
                    else if (intent is AttackIntent ai)
                    {
                        hasAtk = true;
                        int baseDmg;
                        if (ai.DamageCalc != null)
                        {
                            baseDmg = Math.Clamp((int)Math.Round(ai.DamageCalc()), 0, 32000);
                        }
                        else
                        {
                            // Exact 2P damage reversal: pick an alive player WITHOUT Covered/Intangible so raw isn't clamped to 0/1!
                            Creature? refP = null;
                            foreach (var pc in cs.PlayerCreatures)
                            {
                                if (!pc.IsAlive) continue;
                                bool hasZeroOrCap = pc.Powers != null && pc.Powers.Any(ppw =>
                                    ppw.Amount > 0 && (ppw.Id?.Entry == "COVERED_POWER" || ppw.Id?.Entry == "INTANGIBLE_POWER"));
                                if (!hasZeroOrCap) { refP = pc; break; }
                                refP ??= pc;
                            }
                            double raw = refP != null
                                ? ai.GetSingleDamage(new[] { refP }, cr)
                                : ai.GetSingleDamage(cs.PlayerCreatures, cr);
                            int eStr = 0, eWeak = 0, eVuln = 0, eShrink = 0, eDebil = 0, eDoom = 0;
                            if (cr.Powers != null)
                            {
                                foreach (var pw in cr.Powers)
                                {
                                    string pe = pw.Id?.Entry ?? "";
                                    if (pe == "STRENGTH_POWER") eStr = pw.Amount;
                                    else if (pe == "WEAK_POWER") eWeak = pw.Amount;
                                    else if (pe == "VULNERABLE_POWER") eVuln = pw.Amount;
                                    else if (pe == "SHRINK_POWER") eShrink = pw.Amount;
                                    else if (pe == "DEBILITATE_POWER") eDebil = pw.Amount;
                                    else if (pe == "DOOM_POWER") eDoom = pw.Amount;
                                }
                            }
                            bool hasPaperKrane = false;
                            if (refP != null)
                            {
                                bool pCol = false, pVuln = false, pDebil = false, pIntercept = false, pTank = false, pGuarded = false, pUndying = false;
                                if (refP.Player?.Relics != null)
                                {
                                    foreach (var rl in refP.Player.Relics)
                                    {
                                        if (rl.IsMelted) continue;
                                        string rne = rl.Id?.Entry ?? "";
                                        if (rne == "PAPER_KRANE") hasPaperKrane = true;
                                        else if (rne == "UNDYING_SIGIL") pUndying = true;
                                    }
                                }
                                if (refP.Powers != null)
                                {
                                    foreach (var ppw in refP.Powers)
                                    {
                                        if (ppw.Amount <= 0) continue;
                                        string ppe = ppw.Id?.Entry ?? "";
                                        if (ppe == "COLOSSUS_POWER") pCol = true;
                                        else if (ppe == "VULNERABLE_POWER") pVuln = true;
                                        else if (ppe == "DEBILITATE_POWER") pDebil = true;
                                        else if (ppe == "INTERCEPT_POWER") pIntercept = true;
                                        else if (ppe == "TANK_POWER") pTank = true;
                                        else if (ppe == "GUARDED_POWER") pGuarded = true;
                                    }
                                }
                                if (pCol && eVuln > 0) raw /= 0.5;
                                if (pVuln) raw /= (pDebil ? 2.0 : 1.5);
                                if (pIntercept) raw /= 2.0;
                                if (pTank) raw /= 1.5;
                                if (pGuarded) raw /= 0.5;
                                if (pUndying && eDoom > 0) raw /= 0.5;
                            }
                            if (eWeak > 0) raw /= (hasPaperKrane ? 0.6 : (eDebil > 0 ? 0.5 : 0.75));
                            if (eShrink > 0) raw /= 0.7;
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
                if (hasStun) specialFlags |= 16;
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

        var kdMult = new byte[] { 1, 1 };
        var tagExtra = new byte[] { 0, 0 };
        var impBySlot = new byte[] { 0, 0 };
        var impHitBySlot = new byte[] { 0, 0 };
        var strangleBySlot = new byte[] { 0, 0 };
        var oblivionBySlot = new byte[] { 0, 0 };
        var sicEmBySlot = new byte[] { 0, 0 };
        var sandpitBySlot = new byte[] { 0, 0 };
        var atkHits = new byte[] { 0, 0 };
        if (enemyAtkHits.TryGetValue(cr, out var ah))
        {
            atkHits[0] = (byte)Math.Clamp(ah[0], 0, 255);
            atkHits[1] = (byte)Math.Clamp(ah[1], 0, 255);
        }
        enemyOstyHits.TryGetValue(cr, out int ostyH);

        var p0Cr = rs.Players.Count > 0 ? rs.Players[0].Creature : null;
        var p1Cr = rs.Players.Count > 1 ? rs.Players[1].Creature : null;

        short eHpLostTurn = 0;
        byte eHitTurn = 0;
        try
        {
            var cmHist = CombatManager.Instance?.History?.Entries;
            if (cmHist != null)
            {
                foreach (var h in cmHist)
                {
                    if (h is MegaCrit.Sts2.Core.Combat.History.Entries.DamageReceivedEntry dr &&
                        dr.HappenedThisTurn(cs) && dr.Result.Receiver == cr && dr.Result.UnblockedDamage > 0)
                    {
                        eHpLostTurn = (short)Math.Min(30000, eHpLostTurn + dr.Result.UnblockedDamage);
                        if (dr.CardSource != null && dr.CardSource.Type == CardType.Attack) eHitTurn = 1;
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
            SpecialFlags = specialFlags,
            MoveState = moveState,
            KnockdownFlankingMult = kdMult,
            TagTeamExtra = tagExtra,
            AtkHitsBySlot = atkHits,
            ImpaledArrowsBySlot = impBySlot,
            ImpaledHitCtrBySlot = impHitBySlot,
            StrangleBySlot = strangleBySlot,
            OblivionBySlot = oblivionBySlot,
            SicEmBySlot = sicEmBySlot,
            SandpitBySlot = sandpitBySlot,
            OstyAtkHitsTurn = (byte)Math.Clamp(ostyH, 0, 255),
            HitThisTurn = eHitTurn,
            HpLostThisTurn = eHpLostTurn,
        };
        if (cr.Powers != null)
        {
            var pids = new List<int>();
            var pamts = new List<int>();
            foreach (var pw in cr.Powers)
            {
                string pe = pw.Id?.Entry ?? "";
                int applierSlot = (pw.Applier != null && pw.Applier == p1Cr) ? 1 : ((pw.Applier != null && pw.Applier == p0Cr) ? 0 : -1);
                if (pe == "SANDPIT_POWER" && pw.Amount > 0)
                {
                    // In sts2.dll, SandpitPower.Applier is the Boss and pw.Target is the player!
                    int tgtSlot = (pw.Target != null && pw.Target == p1Cr) ? 1 : ((pw.Target != null && pw.Target == p0Cr) ? 0 : -1);
                    if (tgtSlot >= 0)
                        sandpitBySlot[tgtSlot] = (byte)Math.Clamp(pw.Amount, 0, 255);
                }
                else if (applierSlot >= 0 && pw.Amount > 0)
                {
                    int other = applierSlot ^ 1;
                    if (pe == "KNOCKDOWN_POWER" || pe == "FLANKING_POWER")
                        kdMult[other] = (byte)Math.Clamp(kdMult[other] * Math.Max(1, pw.Amount), 1, 64);
                    else if (pe == "TAG_TEAM_POWER")
                        tagExtra[other] = (byte)Math.Clamp(tagExtra[other] + pw.Amount, 0, 255);
                    else if (pw is MegaCrit.Sts2.Core.Models.Powers.ImpaledPower ip)
                    {
                        impBySlot[applierSlot] = (byte)Math.Clamp(impBySlot[applierSlot] + ip.Arrows.Count, 0, 250);
                        impHitBySlot[applierSlot] = (byte)Math.Clamp(ip.HitCounter, 0, 10);
                    }
                    else if (pe == "IMPALED_POWER")
                        impBySlot[applierSlot] = (byte)Math.Clamp(impBySlot[applierSlot] + pw.Amount, 0, 250);
                    else if (pe == "STRANGLE_POWER")
                        strangleBySlot[applierSlot] = (byte)Math.Clamp(strangleBySlot[applierSlot] + pw.Amount, 0, 255);
                    else if (pe == "OBLIVION_POWER")
                        oblivionBySlot[applierSlot] = (byte)Math.Clamp(oblivionBySlot[applierSlot] + pw.Amount, 0, 255);
                    else if (pe == "SIC_EM_POWER")
                        sicEmBySlot[applierSlot] = (byte)Math.Clamp(sicEmBySlot[applierSlot] + pw.Amount, 0, 255);
                }

                int pid = LookupPowerId(pe);
                // Exact C++ parity: Aeonglass spawns two WitheringPresencePower instances (one per player, Amount=1 each);
                // C++ sim stores canonical threshold 6 once (never sum 1+1=2!).
                int amt = (pe == "WITHERING_PRESENCE_POWER") ? 6 : E2Ev3ModAdvisor.PowerSyncAmtOf(pw);
                if (pid <= 0 || amt == 0) continue;
                int existing = pids.IndexOf(pid);
                if (existing >= 0)
                {
                    // SandpitPower has one instance per player (e.g. 4 and 4) — use Min (nearest countdown), NOT sum (8)!
                    // WitheringPresencePower has one instance per player — keep canonical 6, NOT sum (12)!
                    pamts[existing] = (pe == "SANDPIT_POWER" || pe == "WITHERING_PRESENCE_POWER")
                        ? Math.Min(pamts[existing], amt)
                        : Math.Clamp(pamts[existing] + amt, -32000, 32000);
                }
                else { pids.Add(pid); pamts.Add(amt); }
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

        // Do not emit actions during enemy turn, end-of-turn transitions, or combat end.
        // CRITICAL FIX: Do NOT gate on cm.PlayerActionsDisabled globally (it is Host-local only and flips true the instant
        // Host presses End Turn, which previously wiped out Guest's entire combat HUD for the rest of the turn!).
        if (cm.IsEnemyTurnStarted || cm.EndingPlayerTurnPhaseOne || cm.EndingPlayerTurnPhaseTwo ||
            cm.IsOverOrEnding || cs.CurrentSide != CombatSide.Player)
            return cands.ToArray();

        // Per-slot combat modal suppression: if ONE player opens Armaments/Headbutt/Seek, only skip THAT player's
        // combat candidates so the OTHER player never loses their combat HUD!
        var hostHand = (MegaCrit.Sts2.Core.Nodes.Rooms.NCombatRoom.Instance ?? MegaCrit.Sts2.Core.Nodes.Rooms.NEventRoom.Instance?.EmbeddedCombatRoom)?.Ui?.Hand;
        bool hostInCombatModal = E2Ev3ScreenHooks.CurrentSelect != null || hostHand?.IsInCardSelection == true;
        string gScreen = (snap.GuestUi?.ScreenKind ?? "").Trim().ToLowerInvariant();
        bool guestInCombatModal = string.Equals(snap.GuestUi?.Phase, "modal_select", StringComparison.OrdinalIgnoreCase) &&
            (gScreen == "hand_select" || gScreen == "combat_pile_select" || gScreen == "combat_discover");

        for (int slot = 0; slot < snap.Players.Length && slot < rs.Players.Count; slot++)
        {
            var pSnap = snap.Players[slot];
            var player = rs.Players[slot];
            bool isHostPlayer = MegaCrit.Sts2.Core.Context.LocalContext.IsMe(player);
            if (isHostPlayer && hostInCombatModal) continue;
            if (!isHostPlayer && guestInCombatModal) continue;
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
                    int effEnergyCost = (card.EnergyCost?.CostsX == true)
                        ? -1
                        : Math.Max(0, card.EnergyCost?.GetWithModifiers(CostModifiers.All) ?? 0);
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
                                EnergyCost = effEnergyCost,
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
                                EnergyCost = effEnergyCost,
                                StarCost = pSnap.HandStarCosts[hi],
                                Label = $"P{slot}: {cTitle} -> P{ally}",
                            });
                        }
                    }
                    else if (tt == TargetType.AnyPlayer)
                    {
                        // Verified against sts2.dll CardModel.IsValidTarget: AnyPlayer cards accept null target (and reject non-null).
                        if (card.CanPlayTargeting(null) || (player.Creature != null && card.CanPlayTargeting(player.Creature)))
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
                                EnergyCost = effEnergyCost,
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
                                    EnergyCost = effEnergyCost,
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
                            EnergyCost = effEnergyCost,
                            StarCost = pSnap.HandStarCosts[hi],
                            Label = $"P{slot}: {cTitle}",
                        });
                    }
                }
            }

            // A4 P1-2: Combat potion candidates (Self/Enemy + AnyPlayer/AnyAlly targeting Ally!)
            bool potionsLocked = RunManager.Instance?.IsPotionUseLocked == true || !player.CanUseOrRemovePotions;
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
                        if ((pot.TargetType == TargetType.AnyPlayer || pot.TargetType == TargetType.AnyAlly) && allyAlive && allyPlayer.Creature != null &&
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

    static void ExtractPileRich(
        IReadOnlyList<CardModel>? cards, int totalCardsPlayedCombat, HashSet<CardModel> playedThisTurn, int roundNum,
        out int[] ids, out bool[] upg, out sbyte[] costs, out byte[] enchIds, out byte[] enchAmts, out short[] misc)
    {
        if (cards == null || cards.Count == 0)
        {
            ids = Array.Empty<int>();
            upg = Array.Empty<bool>();
            costs = Array.Empty<sbyte>();
            enchIds = Array.Empty<byte>();
            enchAmts = Array.Empty<byte>();
            misc = Array.Empty<short>();
            return;
        }
        int n = Math.Min(64, cards.Count);
        ids = new int[n];
        upg = new bool[n];
        costs = new sbyte[n];
        enchIds = new byte[n];
        enchAmts = new byte[n];
        misc = new short[n];
        for (int i = 0; i < n; i++)
        {
            var c = cards[i];
            ids[i] = LookupCardId(c.Id?.Entry);
            upg[i] = c.IsUpgraded;
            byte cfTmp = 0;
            E2Ev3ModAdvisor.FillCardCostAndFlags(c, ref cfTmp, out sbyte cOv, out _);
            costs[i] = cOv;
            enchIds[i] = E2Ev3ModAdvisor.EnchantIdOf(c);
            enchAmts[i] = E2Ev3ModAdvisor.EnchantAmtOf(c);
            misc[i] = E2Ev3ModAdvisor.CardMiscOf(c, totalCardsPlayedCombat, playedThisTurn, roundNum);
        }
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

    static void ExtractDeckWithEnchants(IReadOnlyList<CardModel>? cards, out int[] ids, out bool[] upg, out byte[] enchIds, out byte[] enchAmts)
    {
        if (cards == null || cards.Count == 0)
        {
            ids = Array.Empty<int>();
            upg = Array.Empty<bool>();
            enchIds = Array.Empty<byte>();
            enchAmts = Array.Empty<byte>();
            return;
        }
        ids = new int[cards.Count];
        upg = new bool[cards.Count];
        enchIds = new byte[cards.Count];
        enchAmts = new byte[cards.Count];
        for (int i = 0; i < cards.Count; i++)
        {
            ids[i] = LookupCardId(cards[i].Id?.Entry);
            upg[i] = cards[i].IsUpgraded;
            enchIds[i] = E2Ev3ModAdvisor.EnchantIdOf(cards[i]);
            enchAmts[i] = E2Ev3ModAdvisor.EnchantAmtOf(cards[i]);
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
