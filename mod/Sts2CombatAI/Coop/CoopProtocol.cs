using System;
using System.IO;
using System.Text.Json;
using System.Text.Json.Serialization;

namespace Sts2CombatAI.Coop;

/// <summary>
/// Configuration loaded from `coop_config.json` next to Sts2CombatAI.dll (all fields optional).
/// Role: "auto" (detect from STS2 NetService host status), "host", or "guest".
/// </summary>
public sealed class CoopConfig
{
    public bool Enabled { get; set; } = true;
    public string Role { get; set; } = "auto";
    public string Transport { get; set; } = "sts2";        // "sts2" (native STS2 Steam P2P/ENet, zero IP/firewall), "tcp", or "both"
    public string HostAddress { get; set; } = "127.0.0.1";
    public int Port { get; set; } = 28765;
    public string InferenceHost { get; set; } = "127.0.0.1";
    public int InferencePort { get; set; } = 28766;
    public string InferenceBackend { get; set; } = "auto"; // "auto" (prefer native C++ INT8), "native", or "tcp"
    public int PollIntervalMs { get; set; } = 120;
    // Solo + AI Teammate mode preferences (persisted in coop_config.json)
    public bool AiFollowHost { get; set; } = true;         // true = follow Host votes on Map/SharedEvent/Treasure; false = AI autonomous
    public int AiPaceMs { get; set; } = 450;               // ms delay between AI teammate plays (120=Fast, 450=Normal, 800=Slow)
    public string AiCharacter { get; set; } = "RANDOM";    // "RANDOM" or character entry key (IRONCLAD/SILENT/DEFECT/REGENT/NECROBINDER/FOOL)

    public static CoopConfig Load(string modDir)
    {
        try
        {
            string path = Path.Combine(modDir, "coop_config.json");
            if (File.Exists(path))
            {
                string txt = File.ReadAllText(path);
                var cfg = JsonSerializer.Deserialize<CoopConfig>(txt, CoopJson.Options);
                if (cfg != null) return cfg;
            }
        }
        catch
        {
            // Fall back to default config cleanly.
        }
        return new CoopConfig();
    }

    public void Save(string modDir)
    {
        try
        {
            if (string.IsNullOrEmpty(modDir)) return;
            string path = Path.Combine(modDir, "coop_config.json");
            var pretty = new JsonSerializerOptions(CoopJson.Options) { WriteIndented = true };
            File.WriteAllText(path, JsonSerializer.Serialize(this, pretty));
        }
        catch { }
    }
}

public static class CoopJson
{
    public static readonly JsonSerializerOptions Options = new()
    {
        PropertyNamingPolicy = JsonNamingPolicy.SnakeCaseLower,
        DefaultIgnoreCondition = JsonIgnoreCondition.WhenWritingNull,
        WriteIndented = false,
    };
}

public sealed class CoopGuestOfferSnap
{
    public int Index { get; set; }
    public string Kind { get; set; } = "";       // "card", "relic", "potion", "gold", "card_reward", "remove_card", "rest", "shop_card", "shop_relic", "shop_potion", "shop_remove", "open_chest", "proceed"
    public string EntryKey { get; set; } = "";   // e.g. "POMMEL_STRIKE", "VAJRA", "HEAL", "SMITH"
    public int Id { get; set; }                  // E2Ev3Ids mapped card/relic/potion id
    public bool Upgraded { get; set; }
    public int EnchantId { get; set; }
    public int EnchantAmt { get; set; }
    public int Rarity { get; set; }
    public bool Colorless { get; set; }
    public bool OnSale { get; set; }
    public int Price { get; set; }
    public string Label { get; set; } = "";
}

/// <summary>
/// Lightweight UI/screen state message sent from Guest MOD -> Host MOD Server (over STS2 P2P).
/// Zero neural network on Guest: Host combines lockstep Guest Player memory + this screen snapshot
/// to compute BOTH 2P combat AND full non-combat macro/modal advice (Neow/Events/Map/Rewards/Shop/Rest/Cards)!
/// </summary>
public sealed class CoopGuestInfoMsg
{
    public string Type { get; set; } = "guest_info";
    public ulong PlayerNetId { get; set; }
    public long StateSeq { get; set; }
    public string Phase { get; set; } = "unknown";
    public string ScreenKind { get; set; } = "none"; // "combat","map","event","rest","shop","treasure","rewards","card_reward","relic_choice","deck_select","hand_select"
    public string? ModalMethod { get; set; }
    public string? ModalPromptKey { get; set; }
    public bool ModalCancelable { get; set; }
    public int[]? ModalCardIds { get; set; }
    public bool CanSkip { get; set; }
    public bool CanReroll { get; set; }
    public bool HasProceed { get; set; }
    public int DeckSelectPurpose { get; set; } = -1;
    public int DeckSelectEnchantId { get; set; }
    public int DeckSelectEnchantAmt { get; set; }
    public int RemainingPicks { get; set; } = 1;
    public CoopGuestOfferSnap[]? Offers { get; set; }
    public bool ReadyForCommand { get; set; } = true;
}

public sealed class CoopOptionSnap
{
    public int TargetSlot { get; set; }
    public int JointActionId { get; set; }
    public int LocalActionId { get; set; }
    public string ActionKind { get; set; } = "wait";
    public int HandIndex { get; set; } = -1;
    public int CardId { get; set; }
    public int TargetIndex { get; set; } = -1;
    public int OptionIndex { get; set; } = -1;
    public int MapCol { get; set; } = -1;
    public int MapRow { get; set; } = -1;
    public bool IsSkipOrDone { get; set; }
    public bool IsReroll { get; set; }
    public bool IsChestOpen { get; set; }
    public int PotionSlot { get; set; } = -1;
    public float ActionProb { get; set; }
    public string EntryKey { get; set; } = "";
    public string DisplayLabel { get; set; } = "";
}

/// <summary>
/// Centralized decision emitted by Host MOD Server (computed by STSN-2P) and dispatched to Host or Guest.
/// </summary>
public sealed class CoopActionCmdMsg
{
    public string Type { get; set; } = "action_cmd";
    public long CommandId { get; set; }
    public long StateSeq { get; set; }
    public int TargetSlot { get; set; }            // 0 = Host (P0), 1 = Guest (P1)
    public string Phase { get; set; } = "combat";
    public int JointActionId { get; set; }         // slot * 512 + local_action_id
    public int LocalActionId { get; set; }
    public string ActionKind { get; set; } = "wait";
    public int HandIndex { get; set; } = -1;
    public int CardId { get; set; }
    public int TargetIndex { get; set; } = -1;     // -1=none, 0..5=enemy, 100+slot=ally
    public int OptionIndex { get; set; } = -1;
    public float WinProb { get; set; }
    public float ActionProb { get; set; }
    public string DisplayLabel { get; set; } = "";
    public string? StatusText { get; set; }
    public CoopOptionSnap[]? TopOptions { get; set; }
    public CoopOptionSnap[]? Slot0Options { get; set; }
    public CoopOptionSnap[]? Slot1Options { get; set; }
}

/// <summary>
/// Complete 2P lockstep snapshot extracted on Host and sent to local STSN-2P inference server.
/// </summary>
public sealed class CoopHostSnapshot
{
    public string Type { get; set; } = "eval_request";
    public long StateSeq { get; set; }
    public int Ascension { get; set; }
    public int Act { get; set; }
    public int Floor { get; set; }
    public string Phase { get; set; } = "unknown";
    public int Turn { get; set; }
    public int RoomType { get; set; }              // 0=Monster, 1=Elite, 2=Boss
    public int Biome { get; set; }                 // 0..3
    public int[] ActBossIdx { get; set; } = new[] { 0, 0 };
    public int MapCurRow { get; set; }
    public int MapBossRow { get; set; }
    public bool MapHasSecondBoss { get; set; }
    public int BossStage { get; set; }
    public int ElitesKilled { get; set; }
    public CoopMapSnap? Map { get; set; }
    public int TotalCardsExhaustedCombat { get; set; }
    public int SlowCardsPlayedSinceEnemy { get; set; }
    public CoopPlayerSnap[] Players { get; set; } = Array.Empty<CoopPlayerSnap>();
    public CoopEnemySnap[] Enemies { get; set; } = Array.Empty<CoopEnemySnap>();
    public CoopLegalCandidateSnap[] LegalCandidates { get; set; } = Array.Empty<CoopLegalCandidateSnap>();
    public CoopGuestInfoMsg? GuestUi { get; set; }
}

public sealed class CoopPlayerSnap
{
    public int Slot { get; set; }
    public ulong NetId { get; set; }
    public int CharId { get; set; }
    public int Hp { get; set; }
    public int MaxHp { get; set; }
    public int Block { get; set; }
    public int Gold { get; set; }
    public int Energy { get; set; }
    public int MaxEnergy { get; set; }
    public int Stars { get; set; }
    public bool OstyAlive { get; set; }
    public int OstyHp { get; set; }
    public int OstyMaxHp { get; set; }
    public int ArrowSlotsTotal { get; set; }
    public int ArrowSlotsAvail { get; set; }
    public int OrbSlotCount { get; set; }
    public int[] OrbTypes { get; set; } = Array.Empty<int>();
    public int[] OrbCharges { get; set; } = Array.Empty<int>();
    public bool IsDowned { get; set; }
    public bool ReadyToEndTurn { get; set; }
    public int[] HandCardIds { get; set; } = Array.Empty<int>();
    public bool[] HandUpgraded { get; set; } = Array.Empty<bool>();
    public int[] HandCosts { get; set; } = Array.Empty<int>();
    public int[] HandStarCosts { get; set; } = Array.Empty<int>();
    public int[] HandTargetTypes { get; set; } = Array.Empty<int>();
    public bool[] HandPlayable { get; set; } = Array.Empty<bool>();
    public byte[] HandEnchIds { get; set; } = Array.Empty<byte>();
    public byte[] HandEnchAmts { get; set; } = Array.Empty<byte>();
    public byte[] HandAfflictions { get; set; } = Array.Empty<byte>();
    public byte[] HandExtraFlags { get; set; } = Array.Empty<byte>();
    public short[] HandMisc { get; set; } = Array.Empty<short>();
    public sbyte[] HandCostDeltaUntilPlayed { get; set; } = Array.Empty<sbyte>();
    public sbyte[] HandCostDeltaCombat { get; set; } = Array.Empty<sbyte>();
    public byte[] HandReplayCount { get; set; } = Array.Empty<byte>();
    public int[] DrawCardIds { get; set; } = Array.Empty<int>();
    public bool[] DrawUpgraded { get; set; } = Array.Empty<bool>();
    public sbyte[] DrawCosts { get; set; } = Array.Empty<sbyte>();
    public byte[] DrawEnchIds { get; set; } = Array.Empty<byte>();
    public byte[] DrawEnchAmts { get; set; } = Array.Empty<byte>();
    public short[] DrawMisc { get; set; } = Array.Empty<short>();
    public int[] DiscardCardIds { get; set; } = Array.Empty<int>();
    public bool[] DiscardUpgraded { get; set; } = Array.Empty<bool>();
    public sbyte[] DiscardCosts { get; set; } = Array.Empty<sbyte>();
    public byte[] DiscardEnchIds { get; set; } = Array.Empty<byte>();
    public byte[] DiscardEnchAmts { get; set; } = Array.Empty<byte>();
    public short[] DiscardMisc { get; set; } = Array.Empty<short>();
    public int[] ExhaustCardIds { get; set; } = Array.Empty<int>();
    public bool[] ExhaustUpgraded { get; set; } = Array.Empty<bool>();
    public int[] DeckCardIds { get; set; } = Array.Empty<int>();
    public bool[] DeckUpgraded { get; set; } = Array.Empty<bool>();
    public byte[] DeckEnchIds { get; set; } = Array.Empty<byte>();
    public byte[] DeckEnchAmts { get; set; } = Array.Empty<byte>();
    public int CardsPlayedTurn { get; set; }
    public int AttacksPlayedTurn { get; set; }
    public int SkillsPlayedTurn { get; set; }
    public int ManualCardsPlayedTurn { get; set; }
    public int BoundPlayedTurn { get; set; }
    public int DiscardsThisTurn { get; set; }
    public int ShivsPlayedTurn { get; set; }
    public bool ExhaustedThisTurn { get; set; }
    public bool LostHpThisTurn { get; set; }
    public int PenNibCtr { get; set; }
    public int NunchakuCtr { get; set; }
    public int HappyFlowerCtr { get; set; }
    public int PendulumCtr { get; set; }
    public int TuningForkCtr { get; set; }
    public int IronClubCtr { get; set; }
    public int KusarigamaCtr { get; set; }
    public ushort RelicFlags { get; set; }
    public byte RelicFlags2 { get; set; }
    public int CardsDrawnCombat { get; set; }
    public int TimesDamagedCombat { get; set; }
    public int RemovalsUsed { get; set; }
    public int WingedBootsCharges { get; set; }
    public sbyte FacingEnemy { get; set; } = 1;
    // Character-specific combat parity fields (Defect/Regent/Necro/Fool)
    public int FirstInSeriesPlaysTurn { get; set; }
    public int LightningChanneledCombat { get; set; }
    public int EnergySpentTurn { get; set; }
    public int MetronomeOrbsChanneled { get; set; }
    public int FeralZeroAtksTurn { get; set; }
    public int StatusDrawnTurn { get; set; }
    public byte DefectTurnFlags { get; set; }
    public int OrbsChanneledCombat { get; set; }
    public int StarsGainedTurn { get; set; }
    public int StarsSpentTurn { get; set; }
    public int CardsGeneratedCombat { get; set; }
    public int GalacticDustCtr { get; set; }
    public int VoidFormPlayedTurn { get; set; }
    public byte RegentTurnFlags { get; set; }
    public byte OrbitInstCnt { get; set; }
    public byte[] OrbitInstSpent { get; set; } = new byte[4];
    public byte MonologueInstCnt { get; set; }
    public byte[] MonologueInstApplied { get; set; } = new byte[4];
    public int ForgeTotalCombat { get; set; }
    public int OstyAttacksTurn { get; set; }
    public int EtherealPlayedCombat { get; set; }
    public int NonInitialDrawsTurn { get; set; }
    public byte NecroTurnFlags { get; set; }
    public int WahStartedTurn { get; set; }
    public int ChoStartedTurn { get; set; }
    public int KiStartedTurn { get; set; }
    public int EncorePlayedSince { get; set; }
    public int EnnuiSadnessAmt { get; set; }
    public int AttacksStartedTurn { get; set; }
    public int BlockCardsThisTurn { get; set; }
    public int PaelsLegionCd { get; set; }
    public int SlyTriggeredTurn { get; set; }
    public byte AeonglassIntensity { get; set; }
    public int WuppyHp { get; set; }
    public int WuppyMaxHp { get; set; }
    public ushort HandCefUsedMask { get; set; }
    public short[] HandEnchantExtra { get; set; } = Array.Empty<short>();
    // v2 Sim-to-Real parity fields (run odds, relic counters, Sadness/Nightmare/Lullaby/Exhaust)
    public float CardRareOffset { get; set; }
    public float UnkMonsterOdds { get; set; }
    public float UnkTreasureOdds { get; set; }
    public float UnkShopOdds { get; set; }
    public float PotionDropOdds { get; set; }
    public ushort DebtGoldLost { get; set; }
    public int[] NightmareIds { get; set; } = Array.Empty<int>();
    public bool[] NightmareUpgraded { get; set; } = Array.Empty<bool>();
    public short[] ExhaustMisc { get; set; } = Array.Empty<short>();
    public byte[] ExhaustEnchIds { get; set; } = Array.Empty<byte>();
    public byte[] ExhaustEnchAmts { get; set; } = Array.Empty<byte>();
    public byte SadnessGeneratedCombat { get; set; }
    public bool LullabyPaid { get; set; }
    public byte GiryaLifts { get; set; }
    public byte JossPaperCtr { get; set; }
    public byte PollinousCoreCtr { get; set; }
    public byte FakeHappyFlowerCtr { get; set; }
    public bool FakeTeaSetReady { get; set; }
    public byte FurCoatAct { get; set; } = 0xFF;
    public byte GoldenCompassAct { get; set; } = 0xFF;
    public byte SwordOfStoneElites { get; set; }
    public byte PumpkinCandleLeft { get; set; }
    public byte BoneTeaLeft { get; set; }
    public byte EmberTeaLeft { get; set; }
    public byte TeaDiscourtesyLeft { get; set; }
    public byte PaelsWingSacrifices { get; set; }
    public byte GlassEyeLeft { get; set; }
    public byte PaelsToothCount { get; set; }
    public byte WongoTicketCombatsLeft { get; set; }
    public byte ToyBoxWaxCount { get; set; }
    public byte ToyBoxWaxMelted { get; set; }
    public byte ToyBoxCombatsSeen { get; set; }
    public byte EventCombatTag { get; set; }
    public int[] RelicIds { get; set; } = Array.Empty<int>();
    public int[] PotionIds { get; set; } = Array.Empty<int>();
    public int[] PowerIds { get; set; } = Array.Empty<int>();
    public int[] PowerAmounts { get; set; } = Array.Empty<int>();
}

public sealed class CoopEnemySnap
{
    public int Slot { get; set; }
    public int MonsterId { get; set; }
    public int Hp { get; set; }
    public int MaxHp { get; set; }
    public int Block { get; set; }
    public bool Alive { get; set; }
    public int IntentType { get; set; }
    public int IntentDamage { get; set; }
    public int IntentHits { get; set; }
    public int[] PowerIds { get; set; } = Array.Empty<int>();
    public int[] PowerAmounts { get; set; } = Array.Empty<int>();
    public byte SpecialFlags { get; set; }
    public byte MoveState { get; set; }
    public byte[] KnockdownFlankingMult { get; set; } = new byte[] { 1, 1 };
    public byte[] TagTeamExtra { get; set; } = new byte[] { 0, 0 };
    public byte[] AtkHitsBySlot { get; set; } = new byte[] { 0, 0 };
    public byte[] ImpaledArrowsBySlot { get; set; } = new byte[] { 0, 0 };
    public byte[] StrangleBySlot { get; set; } = new byte[] { 0, 0 };
    public byte[] OblivionBySlot { get; set; } = new byte[] { 0, 0 };
    public byte[] SicEmBySlot { get; set; } = new byte[] { 0, 0 };
    public byte[] SandpitBySlot { get; set; } = new byte[] { 0, 0 };
    public byte OstyAtkHitsTurn { get; set; }
    public byte HitThisTurn { get; set; }
    public short HpLostThisTurn { get; set; }
    public byte[] ImpaledHitCtrBySlot { get; set; } = new byte[] { 0, 0 };
}

public sealed class CoopLegalCandidateSnap
{
    public int Slot { get; set; }                  // 0=P0, 1=P1, 2=Shared
    public int JointActionId { get; set; }
    public int LocalActionId { get; set; }
    public string ActionKind { get; set; } = "";
    public int HandIndex { get; set; } = -1;
    public int TargetIndex { get; set; } = -1;
    public int OptionIndex { get; set; } = -1;
    public int CardId { get; set; }
    public int EnergyCost { get; set; }
    public int StarCost { get; set; }
    public string Label { get; set; } = "";
}

public sealed class CoopMapSnap
{
    public byte CurRow { get; set; }
    public byte CurCol { get; set; }
    public byte MapLength { get; set; }
    public byte NumRooms { get; set; }
    public bool HasSecondBoss { get; set; }
    public byte BossStage { get; set; }
    public bool Valid { get; set; }
    public byte[] Exists { get; set; } = new byte[133];
    public byte[] PointType { get; set; } = new byte[133];
    public byte[] ChildMask { get; set; } = new byte[133];
}
