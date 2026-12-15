#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include "sts2/core/generated_ids.hpp"
#include "sts2/core/rng.hpp"

namespace sts2 {

constexpr int MAX_HAND          = 10;
constexpr int MAX_PILE          = 160;
constexpr int MAX_ENEMIES       = 6;
constexpr int MAX_POWERS        = 20;
constexpr int MAX_RELICS        = 16;
constexpr int MAX_POTIONS       = 10;
constexpr int MAX_COMBAT_ACTIONS = 112; // 0=EndTurn, 1..60=Play, 61..78=Pot0..2, 79..99=Choice, 100..111=Pot3..4 (Pot5..9 via ACT_EXT_COMBAT_POT_START)
constexpr int MAX_CHOICE_CANDS  = 48;
constexpr int NUM_CHOICE_MODES  = 36;   // ChoiceMode 0..35 (incl. CHOICE_TUTOR)
constexpr int MAX_NIGHTMARE_SLOTS = 8;
constexpr int MAX_SHOWOFF_SLOTS   = 4;
constexpr int MAX_ORBS            = 10;

enum TurnStartStage : uint8_t {
    TS_NONE                 = 0,
    TS_TOOLBOX              = 1,
    TS_GAMBLING_CHIP        = 2,
    TS_TOASTY_MITTENS       = 3,
    TS_TOOLS_OF_TRADE       = 4,
    TS_AFTER_SIDE_START     = 5,
    TS_AUTO_PREPLAY         = 6,
    TS_FOREGONE_CONCLUSION  = 7,
    TS_TYRANNY              = 8,
};

enum CharacterId : uint8_t {
    CHAR_IRONCLAD    = 0,
    CHAR_SILENT      = 1,
    CHAR_FOOL        = 2,
    CHAR_NECROBINDER = 3,
    CHAR_REGENT      = 4,
    CHAR_DEFECT      = 5,
};

// Defect-exclusive combat relic flags (9 official STS2 v0.114.0 Defect relics: DefectRelicPool + InfusedCore)
enum DefectRelicFlags : uint16_t {
    DRF_NONE               = 0,
    DRF_CRACKED_CORE       = 1u << 0, // Turn 1 BeforeSideTurnStart: Channel 1 Lightning
    DRF_INFUSED_CORE       = 1u << 1, // Turn 1 AfterSideTurnStart: Channel 3 Lightning; +1 Lightning Passive & Evoke after Focus clamp (TouchOfOrobas)
    DRF_DATA_DISK          = 1u << 2, // AfterRoomEntered(CombatRoom): +1 FocusPower
    DRF_GOLD_PLATED_CABLES = 1u << 3, // Front orb (Orbs[0]) triggers Passive +1 extra time (when countAffectedByHooks=true)
    DRF_SYMBIOTIC_VIRUS    = 1u << 4, // Turn 1 AfterSideTurnStart: Channel 1 Dark
    DRF_EMOTION_CHIP       = 1u << 5, // AfterPlayerTurnStart: if player took unblocked damage last turn, trigger all Orbs passive (hooks=true)
    DRF_POWER_CELL         = 1u << 6, // Turn 1 BeforeSideTurnStart: move up to 2 random 0-cost non-X cards from Draw -> Hand (non-Innate first)
    DRF_METRONOME          = 1u << 7, // AfterOrbChanneled: on exact 7th orb channeled this combat (once/combat), deal 30 unpowered AoE dmg
    DRF_RUNIC_CAPACITOR    = 1u << 8, // Turn 1 AfterSideTurnStart: +3 Orb slots (capped at 10)
};

enum DefectTurnFlags : uint8_t {
    DTF_NONE              = 0,
    DTF_EMOTION_CHIP_RDY  = 1u << 0, // Took unblocked HP damage this turn (armed for next turn's EmotionChip)
    DTF_STATUS_DRAWN_TURN = 1u << 1, // Already drew a Status card this turn (IterationPower already fired)
    DTF_EMOTION_CHIP_FIRE = 1u << 2, // Latched at begin_player_turn from DTF_EMOTION_CHIP_RDY; fires at AfterPlayerTurnStart
};

// Regent-exclusive combat relic flags (9 official STS2 v0.114.0 Regent relics: RegentRelicPool + DivineDestiny)
enum RegentRelicFlags : uint16_t {
    RGF_NONE             = 0,
    RGF_DIVINE_RIGHT     = 1u << 0, // AfterRoomEntered(CombatRoom): +3 Stars
    RGF_DIVINE_DESTINY   = 1u << 1, // Turn 1 AfterSideTurnStart: +7 Stars (TouchOfOrobas)
    RGF_FENCING_MANUAL   = 1u << 2, // Turn 1 AfterSideTurnStart: Forge 10
    RGF_GALACTIC_DUST    = 1u << 3, // Run-persistent AfterStarsSpent: every 10 Stars spent -> +10 unpowered Block
    RGF_LUNAR_PASTRY     = 1u << 4, // AfterSideTurnEnd(player): +1 Star
    RGF_MINI_REGENT      = 1u << 5, // Once/turn AfterStarsSpent: +1 Strength
    RGF_ORANGE_DOUGH     = 1u << 6, // Turn 1 AfterSideTurnStart: generate 2 distinct Colorless cards into hand
    RGF_REGALITE         = 1u << 7, // Once/turn AfterCardGeneratedForCombat: +4 unpowered Block
    RGF_VITRUVIAN_MINION = 1u << 8, // 2x damage & block on Minion-tag cards (MinionStrike/MinionDiveBomb/MinionSacrifice)
};

enum RegentTurnFlags : uint8_t {
    RTF_NONE              = 0,
    RTF_MINI_REGENT_USD   = 1u << 0, // MiniRegent already granted +1 Strength this turn
    RTF_REGALITE_USD      = 1u << 1, // Regalite already granted +4 Block this turn
    RTF_PALE_BLUE_DOT_USD = 1u << 2, // PaleBlueDotPower already triggered at 5 cards played this turn
};

// Necrobinder-exclusive combat relic flags (9 official STS2 v0.114.0 Necrobinder relics: NecrobinderRelicPool + PhylacteryUnbound)
enum NecroRelicFlags : uint16_t {
    NRF_NONE                = 0,
    NRF_BOUND_PHYLACTERY    = 1u << 0, // BeforeCombatStart: Summon 1; Turn 2+ AfterEnergyResetLate: Summon 1
    NRF_PHYLACTERY_UNBOUND  = 1u << 1, // BeforeCombatStart: Summon 5; Every turn AfterSideTurnStart: Summon 2 (TouchOfOrobas)
    NRF_BONE_FLUTE          = 1u << 2, // AfterAttack(Osty): +2 unpowered Block
    NRF_BOOK_REPAIR_KNIFE   = 1u << 3, // AfterDiedToDoom(fatal non-minion enemy): heal 3 each
    NRF_FUNERARY_MASK       = 1u << 4, // Turn 1 BeforeHandDraw: shuffle 3 Souls into draw pile
    NRF_BIG_HAT             = 1u << 5, // Turn 1 AfterSideTurnStart: generate 2 distinct Ethereal class cards into hand
    NRF_BOOKMARK            = 1u << 6, // AfterFlush: 1 random retained non-X card with cost > 0 gets -1 cost until played
    NRF_IVORY_TILE          = 1u << 7, // AfterCardPlayed(energy_value >= 3): +1 Energy
    NRF_UNDYING_SIGIL       = 1u << 8, // Doomed attackers deal 0.5x powered attack dmg to owner
};

enum NecroTurnFlags : uint8_t {
    NTF_NONE              = 0,
    NTF_DOOM_APPLIED_TURN = 1u << 0, // Owner applied Doom this turn (DeathsDoor 3x block)
    NTF_OSTY_ATTACKED_TURN= 1u << 1, // Osty completed an attack this turn (Flatten 0-cost)
};

// Fool-exclusive combat relic flags (9 official STS2 v0.114.0 Fool relics: FoolRelicPool + Storyteller)
enum FoolRelicFlags : uint16_t {
    FRF_NONE             = 0,
    FRF_SONG_BOW         = 1u << 0, // CombatRoom enter: +6 AimPower
    FRF_STORYTELLER      = 1u << 1, // CombatRoom enter: +12 AimPower; BeforeSideTurnEnd: +3 AimPower (TouchOfOrobas)
    FRF_EXERCISE_MAT     = 1u << 2, // Turn 1 AfterSideTurnStart: +6 StretchPower
    FRF_OCARINA          = 1u << 3, // Turn 1 BeforeHandDraw: generate 1 random melody card into hand
    FRF_WHITTLING_KNIFE  = 1u << 4, // AfterShuffle: +5 AimPower
    FRF_CONDUCTORS_BATON = 1u << 5, // Once/turn AfterCardPlayed when MelodiesThisTurn>=3: ConductorsBatonPower(1)
    FRF_FERTILIZER       = 1u << 6, // AfterCardGeneratedForCombat(Sadness): +1 StrengthPower
    FRF_TWINE            = 1u << 7, // AfterArrowDislodged(own): +4 unpowered Block
    FRF_BIZARRE_LAMP     = 1u << 8, // Turn 1 BeforeHandDraw: generate 1 Joy then 1 Sadness into hand
};

enum FoolTurnFlags : uint8_t {
    FTF_NONE           = 0,
    FTF_LULLABY_PROCCD = 1u << 0,
    FTF_YAH_PROCCD     = 1u << 1,
    FTF_BATON_PROCCD   = 1u << 2,
};

// Lightweight exact Defect-compatible Orb types (for TheMagician Tarot & future Defect support)
enum OrbType : uint8_t {
    ORB_NONE      = 0,
    ORB_LIGHTNING = 1, // Passive EOT: 3 random unpowered dmg; Evoke: 8 random unpowered dmg
    ORB_FROST     = 2, // Passive EOT: 2 unpowered Block; Evoke: 5 unpowered Block
    ORB_DARK      = 3, // Passive EOT: charge += 6; Evoke: charge unpowered dmg to lowest-HP enemy
    ORB_PLASMA    = 4, // Passive turn start: +1 Energy; Evoke: +2 Energy
    ORB_GLASS     = 5, // Passive EOT: charge (starts 4) unpowered AoE dmg then charge--; Evoke: 2*charge AoE dmg
};

struct OrbSlot {
    uint8_t type = ORB_NONE;
    int16_t charge = 0; // Dark accumulated damage (starts at 6)
};

struct ShowOffSlot {
    uint16_t card_sort_key = 0;
    uint8_t  deck_slot = 0xFF;
    uint8_t  aim_inc = 0; // 2 base, 3 upgraded
};

// Silent-exclusive combat relic flags (9 official STS2 v0.114.0 Silent relics: SilentRelicPool + RingOfTheDrake)
enum SilentRelicFlags : uint16_t {
    SRF_NONE              = 0,
    SRF_RING_OF_THE_SNAKE = 1u << 0, // Turn 1: +2 draw
    SRF_RING_OF_THE_DRAKE = 1u << 1, // Turns 1..3: +2 draw (TouchOfOrobas starter upgrade)
    SRF_SNECKO_SKULL      = 1u << 2, // +1 additional Poison whenever player applies Poison
    SRF_TINGSHA           = 1u << 3, // On card discard (player turn): 3 unpowered dmg to random enemy
    SRF_TWISTED_FUNNEL    = 1u << 4, // Turn 1 start: apply 4 Poison to all enemies
    SRF_HELICAL_DART      = 1u << 5, // After playing a Shiv: +1 temp Dexterity (HelicalDartPower)
    SRF_PAPER_KRANE       = 1u << 6, // Weak enemies deal 40% less attack damage (0.60x vs 0.75x)
    SRF_TOUGH_BANDAGES    = 1u << 7, // On card discard (player turn): +3 unpowered Block
    SRF_NINJA_SCROLL      = 1u << 8, // Turn 1 BeforeHandDraw: add 3 Shivs to hand
};

// Card flags bitmask
enum CardFlags : uint8_t {
    CF_NONE        = 0,
    CF_UPGRADED    = 1 << 0,
    CF_ETHEREAL    = 1 << 1,
    CF_EXHAUST     = 1 << 2,
    CF_RETAIN      = 1 << 3,
    CF_INNATE      = 1 << 4,
    CF_FREE_TURN   = 1 << 5,
    CF_FREE_COMBAT = 1 << 6,
    CF_BOUND       = 1 << 7, // Mirrors AFF_BOUND for backward compat with live MOD/obs
};

// Independent temporary Star-free flags (preserved when Snecko/Slither/SneckoOil/Transfigure overwrite Energy cost!)
enum StarFreeFlags : uint8_t {
    SFF_NONE        = 0,
    SFF_FREE_TURN   = 1 << 0,
    SFF_FREE_COMBAT = 1 << 1,
};

// All 22 non-deprecated STS2 v0.114.0 Card Enchantments (exact sts2.dll semantics)
enum class EnchantId : uint8_t {
    NONE               = 0,
    ADROIT             = 1,  // OnPlay: gain Amount Block (scales w/ Dex/Frail)
    CLONE              = 2,  // Out-of-combat Rest Site clone option
    CORRUPTED          = 3,  // Attack: 1.5x powered dmg; OnPlay: lose 2 unblockable HP
    GLAM               = 4,  // First play in combat only: Replay +1 (plays twice)
    GOOPY              = 5,  // Defend: Exhaust + +(Amount-1) Block; AfterCardPlayed: Amount++
    IMBUED             = 6,  // Skill: Starts at bottom of draw pile; Turn 1 auto-plays free
    INKY               = 7,  // OnPlay: apply 1 Weak to target (or AllEnemies)
    INSTINCT           = 8,  // Attack: 2.0x powered dmg
    MOMENTUM           = 9,  // Attack: +enchant_extra dmg; OnPlay: enchant_extra += Amount
    NIMBLE             = 10, // Block card: +Amount Block
    PERFECT_FIT        = 11, // On non-initial shuffle: placed at top of draw pile (index 0)
    ROYALLY_APPROVED   = 12, // Adds Innate + Retain
    SHARP              = 13, // Attack: +Amount powered dmg
    SLITHER            = 14, // On draw into hand: randomize cost 0..3 for combat
    SLUMBERING_ESSENCE = 15, // EOT (BeforeFlush) while in hand: -1 cost until played
    SOULS_POWER        = 16, // Removes Exhaust keyword
    SOWN               = 17, // First play in combat only: +Amount Energy
    SPIRAL             = 18, // Replay +1 on EVERY play
    STEADY             = 19, // Adds Retain
    SWIFT              = 20, // First play in combat only: draw Amount cards
    TEZCATARAS_EMBER   = 21, // Permanent 0-cost + Eternal + +3 powered attack dmg
    VIGOROUS           = 22, // First play in combat only: +Amount powered attack dmg
};

// Per-card enchantment runtime status flags
enum CardEnchantFlags : uint8_t {
    CEF_NONE         = 0,
    CEF_USED         = 1 << 0, // EnchantmentStatus.Disabled (Glam, Sown, Swift, Vigorous)
    CEF_REPLAY_SHIFT = 1,      // Bits 1..3 hold BaseReplayCount (0..7, e.g. HiddenGem)
    CEF_REPLAY_MASK  = 0x0Eu,
    CEF_SLY_COMBAT   = 1 << 4, // Permanent Sly keyword for this combat (MasterPlannerPower)
    CEF_SLY_TURN     = 1 << 5, // Single-turn Sly keyword (HandTrick, cleared at EOT)
    CEF_PLAYED_TURN  = 1 << 6, // Card instance finished playing this turn (Fetch draw-once-per-turn, cleared at EOT/clone)
    CEF_DAMPENED_UPG = 1 << 7, // MagiKnight DampenPower temporarily stripped CF_UPGRADED (restored on death!)
};

// All 7 STS2 card afflictions (stored in CardInstance::afflictions)
enum AfflictionFlags : uint8_t {
    AFF_NONE       = 0,
    AFF_BOUND      = 1 << 0, // Queen ChainsOfBindingPower (max 1 Bound card/turn)
    AFF_ENTANGLED  = 1 << 1, // VineShambler TangledPower (+1 cost this turn)
    AFF_SMOG       = 1 << 2, // LivingFog SmoggyPower (Skills unplayable after 1st Skill/turn)
    AFF_HEXED      = 1 << 3, // SpectralKnight HexPower (Ethereal while Hexed; cleared on SpectralKnight death!)
    AFF_RINGING    = 1 << 4, // CeremonialBeast RingingPower (max 1 card/turn!)
    AFF_TAINTED    = 1 << 5, // InfestedPrism VitalSparkPower (playing Skill -> TaintedPower(amt)!)
    AFF_GALVANIZED = 1 << 6, // GlobeHead GalvanicPower (playing Power deals amt blockable dmg!)
};

// Enemy per-monster state flags
enum EnemyFlags : uint8_t {
    EF_NONE            = 0,
    EF_PERFORMED_FIRST = 1 << 0, // MonsterMoveStateMachine._performedFirstMove
    EF_PERFORMED_CUR   = 1 << 1, // MoveState._performedAtLeastOnce
    EF_IS_FRONT        = 1 << 2, // Nibbit / Toadpole front slot flag
    EF_IS_ALONE        = 1 << 3, // Nibbit solo flag
    EF_REVIVING        = 1 << 4, // TestSubject / Illusion / Decimillipede untargetable reviving state
    EF_ABOUT_TO_BLOW   = 1 << 5, // WaterfallGiant SteamEruption phase (survives at 0 HP -> ExplodeMove)
    EF_CHARGED         = 1 << 6, // FrogKnight HasBeetleCharged
    EF_NEMESIS_TOGGLE  = 1 << 7, // TestSubject Phase 3 NemesisPower Intangible alternator
};

enum EnemyFlags2 : uint8_t {
    EF2_NONE              = 0,
    EF2_AMALGAM_DIED      = 1 << 0, // Queen Phase 2 flag
    EF2_OFF_BALANCE       = 1 << 1, // BowlbugRock Imbalanced flag
    EF2_ESCAPED           = 1 << 2, // ThievingHopper / FatGremlin escaped
    EF2_DEAD_SEGMENT      = 1 << 3, // Decimillipede segment waiting in DEAD_MOVE -> REATTACH_MOVE
    EF2_STUN_RESUME       = 1 << 4, // After CreatureCmd.Stun turn, next roll resumes at move_state without advancing!
    EF2_SPAWNED_THIS_TURN = 1 << 5, // Spawned mid Enemy turn: must NOT act on same Enemy turn!
    EF2_NEEDS_FIRST_ROLL  = 1 << 6, // Newly spawned mid-combat: roll initial move on next Player turn!
};

enum CardType : uint8_t {
    CT_NONE   = 0,
    CT_ATTACK = 1,
    CT_SKILL  = 2,
    CT_POWER  = 3,
    CT_STATUS = 4,
    CT_CURSE  = 5,
};

enum TargetType : uint8_t {
    TT_NONE       = 0,
    TT_SELF       = 1,
    TT_ANY_ENEMY  = 2,
    TT_ALL_ENEMY  = 3,
    TT_RANDOM     = 4,
    TT_ANY_PLAYER = 5,
    TT_ANY_ALLY   = 6,
    TT_ALL_ALLIES = 7,
};

enum IntentType : uint8_t {
    INTENT_NONE        = 0,
    INTENT_ATTACK      = 1,
    INTENT_ATTACK_BUFF = 2,
    INTENT_ATTACK_DEBUFF = 3,
    INTENT_ATTACK_DEFEND = 4,
    INTENT_BUFF        = 5,
    INTENT_DEBUFF      = 6,
    INTENT_DEFEND      = 7,
    INTENT_SUMMON      = 8,
    INTENT_UNKNOWN     = 9,
};

enum ChoiceMode : uint8_t {
    CHOICE_NONE = 0,
    CHOICE_EXHAUST_HAND = 1,
    CHOICE_UPGRADE_HAND = 2,
    CHOICE_HEADBUTT_DISCARD = 3,
    CHOICE_KNOWLEDGE_CURSE = 4,   // Knowledge Demon: 0=Disintegration(6+k), 1=MindRot/Sloth/WasteAway
    CHOICE_ASHWATER_EXHAUST = 5,  // Ashwater: multi-exhaust hand cards (0..hand-1, last=0xFF Done)
    CHOICE_GAMBLERS_BREW = 6,     // GamblersBrew: multi-discard hand cards then redraw N (0..hand-1, last=0xFF Done)
    CHOICE_LIQUID_MEMORIES = 7,   // LiquidMemories: pick 1 discard card -> hand costing 0 this turn
    CHOICE_TOUCH_OF_INSANITY = 8, // TouchOfInsanity: pick 1 hand card -> cost 0 this combat
    CHOICE_DROPLET_PRECOG = 9,    // DropletOfPrecognition: pick 1 draw card (canonical sorted!) -> hand
    CHOICE_DISCOVER_CARD = 10,    // Attack/Skill/Power/ColorlessPotion: pick 1 of 3 discovered cards -> hand free this turn
    CHOICE_DISCARD_HAND = 11,     // Silent exact-count discard (Survivor/Acrobatics/DaggerThrow/Prepared/HiddenDaggers/ToolsOfTheTrade)
    CHOICE_HAND_TRICK_SLY = 12,   // HandTrick: pick 1 non-Sly Skill in hand -> temporary Sly this turn
    CHOICE_NIGHTMARE_HAND = 13,   // Nightmare: pick 1 card in hand -> generate 3 copies next turn
    CHOICE_ENTROPY_HAND = 14,     // EntropyPower: pick distinct cards in hand -> pool-preserving transform
    CHOICE_FLORESCENCE = 15,      // Florescence: pick 1 hand card -> transform into TheShot (pending_str=upg)
    CHOICE_KICHANT = 16,          // KiChant: pick 1 of top 3/4 draw cards -> hand, discard rest
    CHOICE_LOCKED_IN = 17,        // LockedIn: pick 1 Shoot card from draw pile -> hand
    CHOICE_HERMIT_HAND = 18,      // TheHermit (Tarot): pick 1 hand card -> Exhaust if Curse else Discard, then draw 3/4
    CHOICE_GRAVEBLAST = 19,       // Graveblast: pick 1 card from discard pile -> hand
    CHOICE_DREDGE = 20,           // Dredge: pick exact min(3, hand_space, discard) cards from discard pile -> hand
    CHOICE_CLEANSE = 21,          // Cleanse: pick 1 card from draw pile -> exhaust
    CHOICE_SEANCE = 22,           // Seance: pick 1 card from draw pile -> transform into Soul
    CHOICE_SCULPTING_STRIKE = 23, // SculptingStrike: pick 1 hand card without local Ethereal -> add Ethereal
    CHOICE_SNAP_RETAIN = 24,      // Snap: pick 1 hand card without Retain -> add Retain
    CHOICE_TRANSFIGURE = 25,      // Transfigure: pick 1 hand card -> combat cost +1 (if non-X) & BaseReplayCount++
    CHOICE_BEGONE = 26,           // Begone: pick 1 hand card -> transform into MinionStrike (upg if Begone+)
    CHOICE_CHARGE = 27,           // Charge: pick up to 2 draw cards -> transform into MinionDiveBomb (upg if Charge+)
    CHOICE_GUARDS = 28,           // Guards: optional multi-select hand cards (0xFF=Done) -> transform into MinionSacrifice
    CHOICE_PUT_ON_TOP_HAND = 29,  // Glimmer / PhotonCut: pick 1 hand card -> top of draw pile
    CHOICE_HEIRLOOM_HAMMER = 30,  // HeirloomHammer: pick 1 Colorless hand card -> add clone to hand
    CHOICE_DECISIONS_DECISIONS = 31, // DecisionsDecisions: pick 1 playable Skill in hand -> auto-play 3x
    CHOICE_FOREGONE_CONCLUSION = 32, // ForegoneConclusionPower: BeforeHandDraw pick Amount draw cards -> hand
    CHOICE_SCAVENGE            = 33, // Scavenge: pick 1 hand card -> exhaust, then gain EnergyNextTurnPower(2/3)
    CHOICE_HOLOGRAM            = 34, // Hologram: pick 1 discard card -> hand
    CHOICE_TUTOR               = 35, // Tutor (2P): target ally picks 1 card from their draw pile -> hand
};

inline bool is_hand_choice_mode(uint8_t mode) noexcept {
    return mode == CHOICE_EXHAUST_HAND ||
           mode == CHOICE_UPGRADE_HAND ||
           mode == CHOICE_ASHWATER_EXHAUST ||
           mode == CHOICE_GAMBLERS_BREW ||
           mode == CHOICE_TOUCH_OF_INSANITY ||
           mode == CHOICE_DISCARD_HAND ||
           mode == CHOICE_HAND_TRICK_SLY ||
           mode == CHOICE_NIGHTMARE_HAND ||
           mode == CHOICE_ENTROPY_HAND ||
           mode == CHOICE_FLORESCENCE ||
           mode == CHOICE_HERMIT_HAND ||
           mode == CHOICE_SCULPTING_STRIKE ||
           mode == CHOICE_SNAP_RETAIN ||
           mode == CHOICE_TRANSFIGURE ||
           mode == CHOICE_BEGONE ||
           mode == CHOICE_GUARDS ||
           mode == CHOICE_PUT_ON_TOP_HAND ||
           mode == CHOICE_HEIRLOOM_HAMMER ||
           mode == CHOICE_DECISIONS_DECISIONS ||
           mode == CHOICE_SCAVENGE;
}

struct CardInstance {
    CardId   id = CardId::NONE;
    uint16_t sort_key = 0;          // Preserves sts2 CardModel.CompareTo order for StableShuffle alignment
    int8_t   cost_override = -1;    // -1 = use canonical cost
    int8_t   cost_delta_turn = 0;   // Resets at end of turn
    int8_t   cost_delta_until_played = 0; // Resets when card is played (ExpectAFight / SlumberingEssence / Bookmark)
    int8_t   cost_delta_combat = 0; // Persists for combat (BansheesCry -2/ethereal, Melancholy -1/death, Transfigure +1)
    uint8_t  flags = 0;
    uint8_t  enchant_id = 0;        // EnchantId (0..22)
    uint8_t  enchant_amt = 0;       // EnchantmentModel.Amount
    uint8_t  enchant_flags = 0;     // CardEnchantFlags (bit 0 = CEF_USED / Disabled)
    uint8_t  afflictions = 0;       // AfflictionFlags bitmask (all 7 STS2 afflictions!)
    uint8_t  deck_slot = 0xFF;      // Master-deck index (0..MAX_MASTER_DECK-1), or 0xFF for temporary/cloned cards
    uint8_t  cost_override_base_cnt = 0; // Skills/Attacks already played this turn when Confused/Slither set cost_override
    uint8_t  star_free_flags = 0;   // StarFreeFlags (occupies alignment padding byte; sizeof(CardInstance) stays 20B!)
    int16_t  misc = 0;              // Rampage / Thrash / Maul / GoldAxe / FranticEscape / MadScience / UpMySleeve
    int16_t  enchant_extra = 0;     // Momentum accumulated ExtraDamage (independent of misc!)
};
static_assert(sizeof(CardInstance) == 20, "CardInstance must remain 20 bytes");

struct NightmareSlot {
    CardInstance card = {};
    uint8_t      copies = 0;
};

inline void apply_enchantment_on_card(
    CardInstance& c,
    EnchantId eid,
    uint8_t amt = 0,
    bool used = false,
    int16_t extra = 0) noexcept
{
    c.enchant_id = static_cast<uint8_t>(eid);
    c.enchant_amt = (eid == EnchantId::GOOPY && amt == 0) ? 1 : amt;
    c.enchant_flags = static_cast<uint8_t>((c.enchant_flags & ~CEF_USED) | (used ? CEF_USED : CEF_NONE));
    c.enchant_extra = extra;
    switch (eid) {
        case EnchantId::GOOPY:
            c.flags |= CF_EXHAUST;
            break;
        case EnchantId::ROYALLY_APPROVED:
            c.flags |= static_cast<uint8_t>(CF_INNATE | CF_RETAIN);
            break;
        case EnchantId::STEADY:
            c.flags |= CF_RETAIN;
            break;
        case EnchantId::SOULS_POWER:
            c.flags &= static_cast<uint8_t>(~CF_EXHAUST);
            break;
        case EnchantId::TEZCATARAS_EMBER:
            if (c.cost_override < 0) c.cost_override = 0;
            break;
        default:
            break;
    }
}

// Compact 16-bit LiveSyncState enchantment wire format:
//   0 = no enchantment
//   Standard: (used_bit << 15) | ((enchant_id & 0x1F) << 8) | (enchant_amt & 0xFF)
//   MOMENTUM (never disables): bits 13..15 hold accumulated stack count (0..7); extra = stacks * amt
inline uint16_t pack_card_enchant(const CardInstance& c) noexcept {
    if (c.enchant_id == 0) return 0;
    uint16_t eid = static_cast<uint16_t>(c.enchant_id & 0x1Fu);
    uint16_t amt = static_cast<uint16_t>(c.enchant_amt);
    if (c.enchant_id == static_cast<uint8_t>(EnchantId::MOMENTUM)) {
        uint16_t stacks = 0;
        if (c.enchant_amt > 0 && c.enchant_extra > 0) {
            int s = static_cast<int>(c.enchant_extra) / static_cast<int>(c.enchant_amt);
            stacks = static_cast<uint16_t>(s > 7 ? 7 : s);
        }
        return static_cast<uint16_t>((stacks << 13) | (eid << 8) | amt);
    }
    uint16_t used = (c.enchant_flags & CEF_USED) ? 1u : 0u;
    return static_cast<uint16_t>((used << 15) | (eid << 8) | amt);
}

inline void unpack_card_enchant(CardInstance& c, uint16_t packed) noexcept {
    if (packed == 0) return;
    EnchantId eid = static_cast<EnchantId>((packed >> 8) & 0x1Fu);
    uint8_t amt = static_cast<uint8_t>(packed & 0xFFu);
    if (eid == EnchantId::MOMENTUM) {
        int16_t stacks = static_cast<int16_t>((packed >> 13) & 0x7u);
        apply_enchantment_on_card(c, eid, amt, false, static_cast<int16_t>(stacks * static_cast<int16_t>(amt)));
    } else {
        bool used = (packed & 0x8000u) != 0;
        apply_enchantment_on_card(c, eid, amt, used, 0);
    }
}

template <int CAP>
struct CardPile {
    CardInstance cards[CAP];
    uint8_t count = 0;

    inline void clear() noexcept { count = 0; }

    inline bool push_back(const CardInstance& c) noexcept {
        if (count >= CAP) return false;
        cards[count++] = c;
        return true;
    }

    inline CardInstance pop_front() noexcept {
        CardInstance c = cards[0];
        for (int i = 1; i < count; ++i) cards[i - 1] = cards[i];
        count--;
        return c;
    }

    inline CardInstance remove_at(int idx) noexcept {
        CardInstance c = cards[idx];
        for (int i = idx + 1; i < count; ++i) cards[i - 1] = cards[i];
        count--;
        return c;
    }
};

struct PowerSlot {
    PowerId id = PowerId::NONE;
    int16_t amount = 0;
    uint8_t skip_next_tick = 0;
    uint8_t _pad = 0;
};

struct PowerMap {
    PowerSlot slots[MAX_POWERS];
    uint8_t count = 0;

    inline void clear() noexcept { count = 0; }

    inline int16_t get(PowerId id) const noexcept {
        for (int i = 0; i < count; ++i) {
            if (slots[i].id == id) return slots[i].amount;
        }
        return 0;
    }

    inline void set(PowerId id, int16_t val) noexcept {
        for (int i = 0; i < count; ++i) {
            if (slots[i].id == id) {
                if (val == 0) {
                    slots[i] = slots[--count];
                } else {
                    slots[i].amount = val;
                }
                return;
            }
        }
        if (val != 0 && count < MAX_POWERS) {
            slots[count++] = {id, val, 0, 0};
        }
    }

    inline void add(PowerId id, int16_t delta, bool set_skip_next_tick = false) noexcept {
        if (delta == 0) return;
        for (int i = 0; i < count; ++i) {
            if (slots[i].id == id) {
                int16_t nv = static_cast<int16_t>(slots[i].amount + delta);
                if (nv == 0) {
                    slots[i] = slots[--count];
                } else {
                    slots[i].amount = nv;
                    // STS2: SkipNextDurationTick is ONLY set on newly applied powers (0 -> >0),
                    // NEVER when stacking onto an already-active Vulnerable/Weak/Frail!
                }
                return;
            }
        }
        if (count < MAX_POWERS) {
            slots[count++] = {id, delta, static_cast<uint8_t>(set_skip_next_tick ? 1 : 0), 0};
        }
    }

    inline void tick_down_duration(PowerId id) noexcept {
        for (int i = 0; i < count; ++i) {
            if (slots[i].id == id) {
                if (slots[i].skip_next_tick) {
                    slots[i].skip_next_tick = 0;
                } else if (slots[i].amount > 0) {
                    slots[i].amount--;
                    if (slots[i].amount == 0) {
                        slots[i] = slots[--count];
                    }
                }
                return;
            }
        }
    }
};

struct EnemyState {
    MonsterId id = MonsterId::NONE;
    uint8_t   alive = 0;
    uint8_t   move_state = 0;
    uint8_t   intent_type = INTENT_NONE;
    uint8_t   stunned = 0;          // Plow / Shriek / Imbalanced / Ravenous / Burrowed / Flutter stun
    uint8_t   hit_this_turn = 0;    // Skittish first-hit tracker
    uint8_t   phase = 0;            // Test Subject Adaptable respawns (0->1->2)
    uint8_t   revive_timer = 0;     // Decimillipede Reattach / Illusion / TestSubject Respawn
    uint8_t   slot_idx = 0;         // Staggered slot index (KinFollower, Gardener, Myte, Exoskeleton, Wriggler, etc.)
    uint8_t   flags = 0;            // EnemyFlags bitmask
    uint8_t   flags2 = 0;           // EnemyFlags2 bitmask
    uint8_t   counter = 0;          // Per-monster counter (KnowledgeDemon casts, PressureGun, MultiClaw, Axebot, Rat)
    uint8_t   turn_order = 0;       // Exact Encounter.Slots turn & move-roll order (SortEnemiesBySlotName!)
    int16_t   hp = 0;
    int16_t   max_hp = 0;
    int16_t   block = 0;
    int16_t   intent_dmg = 0;
    int16_t   hp_lost_this_turn = 0;// Hardened Shell cap (20/turn)
    int16_t   saved_steam_dmg = 0;  // Waterfall Giant SteamEruptionDamage
    int16_t   stolen_stat = 0;      // TheLost PossessStrength / TheForgotten PossessSpeed
    uint8_t   intent_hits = 0;
    uint8_t   move_log_len = 0;
    uint8_t   impaled_arrows = 0;   // Fool ImpaledPower: total arrows currently impaled (FIFO)
    uint8_t   impaled_hit_ctr = 0;  // Fool ImpaledPower: hits remaining before next arrow dislodges (1P / obs)
    uint8_t   impaled_arrows_by_slot[2] = {}; // Per-slot impaled arrow counts in 2P (supports Fool+Fool mirror!)
    uint8_t   impaled_hit_ctr_by_slot[2] = {}; // Per-applier ImpaledPower hit counters in 2P (R4 P1-3)
    uint16_t  impaled_fifo_bits = 0; // Bit k = owner slot (0/1) of k-th impaled arrow in FIFO order (up to 16)
    uint8_t   atk_hits_taken_turn = 0; // Powered player attack hits received this turn (Regent BeatIntoShape)
    uint8_t   atk_hits_taken_by_slot[2] = {}; // Per-slot non-Osty powered attack hits this turn (2P GangUp)
    uint8_t   osty_atk_hits_turn = 0;  // Osty powered attack hits this turn (counts as non-owner ally hit for GangUp, R4 P2-3)
    int16_t   strangle_by_slot[2] = {}; // Per-applier StranglePower stacks in 2P (R4 P1-2)
    int16_t   oblivion_by_slot[2] = {}; // Per-applier OblivionPower stacks in 2P (R4 P1-2)
    int16_t   sic_em_by_slot[2] = {};   // Per-applier SicEmPower stacks in 2P (R4 P1-3)
    int16_t   sandpit_by_slot[2] = {};  // Per-target SandpitPower stacks in 2P (R4 P1-4)
    uint16_t  knockdown_flanking_mult[2] = {}; // 0 or 1 => 1x; >1 => product of max(1, kd) * max(1, fl) benefiting slot 0/1
    uint8_t   knockdown_by_slot[2] = {}; // Exact Counter stacks of KnockdownPower benefiting slot 0/1 (additive per power!)
    uint8_t   flanking_by_slot[2] = {};  // Exact Counter stacks of FlankingPower benefiting slot 0/1 (additive per power!)
    uint8_t   tag_team_extra[2] = {};  // Stacked TagTeam extra play counts benefiting logical slot 0/1
    uint8_t   move_log[16] = {};
    CardInstance stolen_card = {};     // ThievingHopper SwipePower stolen card (slot 0 in 2P)
    CardInstance stolen_card_p1 = {};  // ThievingHopper SwipePower stolen card for logical slot 1 in 2P
    int16_t   stolen_stat_p1 = 0;      // TheLost/TheForgotten stolen stat for logical slot 1 in 2P
    PowerMap  powers;
    Rng       ai_rng;
};

// Fast 128-bit bitmasks of combat relics (0 in default training -> zero overhead!)
// Bits 0..23 on CombatRelicFlags MUST stay at exact positions 0..23 for Micro v2.2 32-dim encode_relic_obs compat!
enum CombatRelicFlags : uint64_t {
    RF_NONE               = 0,
    // --- Existing 24 combat relics (bits 0..23, DO NOT REORDER!) ---
    RF_NUNCHAKU           = 1ULL << 0,
    RF_PEN_NIB            = 1ULL << 1,
    RF_ORNAMENTAL_FAN     = 1ULL << 2,
    RF_KUNAI              = 1ULL << 3,
    RF_SHURIKEN           = 1ULL << 4,
    RF_LETTER_OPENER      = 1ULL << 5,
    RF_ORICHALCUM         = 1ULL << 6,
    RF_ART_OF_WAR         = 1ULL << 7,
    RF_HAPPY_FLOWER       = 1ULL << 8,
    RF_HORN_CLEAT         = 1ULL << 9,
    RF_CAPTAINS_WHEEL     = 1ULL << 10,
    RF_POCKETWATCH        = 1ULL << 11,
    RF_PAPER_PHROG        = 1ULL << 12,
    RF_CHARONS_ASHES      = 1ULL << 13,
    RF_ICE_CREAM          = 1ULL << 14,
    RF_RUNIC_PYRAMID      = 1ULL << 15,
    RF_TUNGSTEN_ROD       = 1ULL << 16,
    RF_MERCURY_HOURGLASS  = 1ULL << 17,
    RF_STRIKE_DUMMY       = 1ULL << 18,
    RF_GREMLIN_HORN       = 1ULL << 19,
    RF_CLOAK_CLASP        = 1ULL << 20,
    RF_CHEMICAL_X         = 1ULL << 21,
    RF_STONE_CALENDAR     = 1ULL << 22,
    RF_BLACK_BLOOD        = 1ULL << 23,
    // --- Phase 2: 5 Ironclad-exclusive relics (bits 24..28) ---
    RF_RED_SKULL          = 1ULL << 24,
    RF_SELF_FORMING_CLAY  = 1ULL << 25,
    RF_BRIMSTONE          = 1ULL << 26,
    RF_DEMON_TONGUE       = 1ULL << 27,
    RF_RUINED_HELMET      = 1ULL << 28,
    // --- Phase 2: Shared combat staples part 1 (bits 29..63) ---
    RF_ANCHOR             = 1ULL << 29,
    RF_BAG_OF_PREPARATION = 1ULL << 30,
    RF_LANTERN            = 1ULL << 31,
    RF_VAJRA              = 1ULL << 32,
    RF_ODDLY_SMOOTH_STONE = 1ULL << 33,
    RF_BAG_OF_MARBLES     = 1ULL << 34,
    RF_BRONZE_SCALES      = 1ULL << 35,
    RF_CENTENNIAL_PUZZLE  = 1ULL << 36,
    RF_RED_MASK           = 1ULL << 37,
    RF_BLOOD_VIAL         = 1ULL << 38,
    RF_GORGET             = 1ULL << 39,
    RF_FESTIVE_POPPER     = 1ULL << 40,
    RF_VENERABLE_TEA_SET  = 1ULL << 41,
    RF_PENDULUM           = 1ULL << 42,
    RF_AKABEKO            = 1ULL << 43,
    RF_VAMBRACE           = 1ULL << 44,
    RF_PERMAFROST         = 1ULL << 45,
    RF_CANDELABRA         = 1ULL << 46,
    RF_PANTOGRAPH         = 1ULL << 47,
    RF_MINIATURE_CANNON   = 1ULL << 48,
    RF_KUSARIGAMA         = 1ULL << 49,
    RF_TUNING_FORK        = 1ULL << 50,
    RF_PARRYING_SHIELD    = 1ULL << 51,
    RF_RIPPLE_BASIN       = 1ULL << 52,
    RF_SPARKLING_ROUGE    = 1ULL << 53,
    RF_STONE_CRACKER      = 1ULL << 54,
    RF_REPTILE_TRINKET    = 1ULL << 55,
    RF_MUMMIFIED_HAND     = 1ULL << 56,
    RF_MEAT_ON_THE_BONE   = 1ULL << 57,
    RF_LIZARD_TAIL        = 1ULL << 58,
    RF_BEATING_REMNANT    = 1ULL << 59,
    RF_STURDY_CLAMP       = 1ULL << 60,
    RF_CHANDELIER         = 1ULL << 61,
    RF_INTIMIDATING_HELMET= 1ULL << 62,
    RF_UNCEASING_TOP      = 1ULL << 63,
};

enum CombatRelicFlags2 : uint64_t {
    RF2_NONE              = 0,
    // --- Phase 2: Shared combat staples part 2 (bits 0..7) ---
    RF2_GAME_PIECE        = 1ULL << 0,
    RF2_RAINBOW_RING      = 1ULL << 1,
    RF2_BREAD             = 1ULL << 2,
    RF2_SLING_OF_COURAGE  = 1ULL << 3,
    RF2_THE_ABACUS        = 1ULL << 4,
    RF2_BELT_BUCKLE       = 1ULL << 5,
    RF2_SCREAMING_FLAGON  = 1ULL << 6,
    RF2_RINGING_TRIANGLE  = 1ULL << 7,
    // --- Phase 2: Ancient / Boss combat relics (bits 8..33) ---
    RF2_VELVET_CHOKER     = 1ULL << 8,
    RF2_PHILOSOPHERS_STONE= 1ULL << 9,
    RF2_SOZU              = 1ULL << 10,
    RF2_ECTOPLASM         = 1ULL << 11,
    RF2_PRISMATIC_GEM     = 1ULL << 12,
    RF2_PAELS_FLESH       = 1ULL << 13,
    RF2_PUMPKIN_CANDLE    = 1ULL << 14,
    RF2_SEAL_OF_GOLD      = 1ULL << 15,
    RF2_VERY_HOT_COCOA    = 1ULL << 16,
    RF2_SPIKED_GAUNTLETS  = 1ULL << 17,
    RF2_BLESSED_ANTLER    = 1ULL << 18,
    RF2_BLOOD_SOAKED_ROSE = 1ULL << 19,
    RF2_WHISPERING_EARRING= 1ULL << 20,
    RF2_SNECKO_EYE        = 1ULL << 21,
    RF2_PAELS_BLOOD       = 1ULL << 22,
    RF2_PAELS_TEARS       = 1ULL << 23,
    RF2_FIDDLE            = 1ULL << 24,
    RF2_BOOMING_CONCH     = 1ULL << 25,
    RF2_DIAMOND_DIADEM    = 1ULL << 26,
    RF2_SAI               = 1ULL << 27,
    RF2_IRON_CLUB         = 1ULL << 28,
    RF2_THROWING_AXE      = 1ULL << 29,
    RF2_CROSSBOW          = 1ULL << 30,
    RF2_BRILLIANT_SCARF   = 1ULL << 31,
    RF2_JEWELED_MASK      = 1ULL << 32,
    RF2_RADIANT_PEARL     = 1ULL << 33,
    RF2_POTION_BELT       = 1ULL << 34,
    // --- Phase 6: 13 SharedRelicPool combat/macro relics (bits 35..47) ---
    RF2_GAMBLING_CHIP     = 1ULL << 35,
    RF2_TOOLBOX           = 1ULL << 36,
    RF2_GIRYA             = 1ULL << 37,
    RF2_BURNING_STICKS    = 1ULL << 38,
    RF2_JOSS_PAPER        = 1ULL << 39,
    RF2_MYSTIC_LIGHTER    = 1ULL << 40,
    RF2_RAZOR_TOOTH       = 1ULL << 41,
    RF2_UNSETTLING_LAMP   = 1ULL << 42,
    RF2_VEXING_PUZZLEBOX  = 1ULL << 43,
    RF2_BELLOWS           = 1ULL << 44,
    RF2_LAVA_LAMP         = 1ULL << 45,
    RF2_PETRIFIED_TOAD    = 1ULL << 46,
    RF2_GHOST_SEED        = 1ULL << 47,
    // --- Phase 7: Remaining Ancient & Event combat relics (bits 48..57) ---
    RF2_PAELS_LEGION      = 1ULL << 48,
    RF2_TOASTY_MITTENS    = 1ULL << 49,
    RF2_MUSIC_BOX         = 1ULL << 50,
    RF2_CHOICES_PARADOX   = 1ULL << 51,
    RF2_ROYAL_POISON      = 1ULL << 52,
    RF2_POLLINOUS_CORE    = 1ULL << 53,
    RF2_BIG_MUSHROOM      = 1ULL << 54,
    RF2_THE_BOOT          = 1ULL << 55,
    RF2_HAND_DRILL        = 1ULL << 56,
    RF2_SWORD_OF_JADE     = 1ULL << 57,
    RF2_BIIIG_HUG         = 1ULL << 58,
    RF2_PAELS_EYE         = 1ULL << 59,
    // --- Round-8/9: Event & FakeMerchant combat relics (bits 60..63) ---
    RF2_FAKE_HAPPY_FLOWER = 1ULL << 60, // Every 5th turn: +1 Energy
    RF2_FAKE_TEA_SET      = 1ULL << 61, // Rest Site -> +1 Energy Turn 1 next combat
    RF2_HISTORY_COURSE    = 1ULL << 62, // Turn >= 2 start: auto-play dupe of last Attack played prev turn
    RF2_BATH_TOWEL        = 1ULL << 63, // Turn 1 start: heal 8 HP (ThermaeNonupeipe)
};

enum RelicRuntimeFlags2 : uint8_t {
    RRF2_NONE                = 0,
    RRF2_BURNING_STICKS_USD  = 1u << 0, // BurningSticks triggered this combat
    RRF2_UNSETTLING_LAMP_USD = 1u << 1, // UnsettlingLamp finished triggering this combat
    RRF2_UNSETTLING_LAMP_ACT = 1u << 2, // UnsettlingLamp currently doubling debuffs for triggering card
    RRF2_IN_CARD_PLAY        = 1u << 3, // Currently inside execute_card_play (card-sourced debuffs only)
    RRF2_LAVA_LAMP_BROKEN    = 1u << 4, // Player took unblocked non-unblockable damage this combat (LavaLamp)
    RRF2_MUSIC_BOX_USD       = 1u << 5, // MusicBox triggered this turn (reset each turn)
    RRF2_PAELS_EYE_USD       = 1u << 6, // PaelsEye extra turn triggered this combat
    RRF2_PAELS_LEGION_SLEEP  = 1u << 7, // PaelsLegion on cooldown (>0) for LiveSync Ext wire parity
};

// Event Combat Relic bitmask (internal to PlayerState, zero wire ABI impact)
enum EventRelicFlags : uint16_t {
    ERF_NONE                 = 0,
    ERF_OBSIDIAN_VICE        = 1u << 0, // EOT: deal hand.count unpowered dmg to random enemy
    ERF_THUMBSCREW           = 1u << 1, // Multi-hit Attack cards hit +1 extra time
    ERF_TORMENTOUS_COLLAR    = 1u << 2, // Elite T1: apply 2 Weak to all enemies
    ERF_DAUGHTER_OF_THE_WIND = 1u << 3, // On play Attack: gain 1 unpowered Block
    ERF_MR_STRUGGLES         = 1u << 4, // Turn start after draw: deal turn_num unpowered dmg to all enemies
    ERF_LOST_WISP            = 1u << 5, // On play Power: deal 8 unpowered dmg to all enemies
    ERF_FORGOTTEN_SOUL       = 1u << 6, // On card Exhaust: deal 1 unpowered dmg to random enemy
    ERF_BONE_TEA_ACTIVE      = 1u << 7, // T1 after draw: upgrade all cards in starting hand
    ERF_EMBER_TEA_ACTIVE     = 1u << 8, // Combat start: gain +2 Strength
    ERF_TEA_DISCOURTESY      = 1u << 9, // Combat start: shuffle 2 Dazed into draw pile
    ERF_MIGHTY_WINGS         = 1u << 10,// Single powered attack hit >= 30 dmg -> +2 Strength
    ERF_FAKE_ANCHOR          = 1u << 11,// Combat start: +4 unpowered Block
    ERF_FAKE_BLOOD_VIAL      = 1u << 12,// Turn 1 start: heal 1 HP
    ERF_FAKE_ORICHALCUM      = 1u << 13,// EOT if Block == 0: +3 unpowered Block
    ERF_FAKE_SNECKO_EYE      = 1u << 14,// Combat start: ConfusedPower(1) ONLY (no +2 draw!)
    ERF_FAKE_STRIKE_DUMMY    = 1u << 15,// Powered Strike-tag attacks: +1 damage
};

// Compact bitfield for per-combat / per-turn relic state flags
enum RelicRuntimeFlags : uint16_t {
    RRF_NONE             = 0,
    RRF_RED_SKULL_ACTIVE = 1u << 0,
    RRF_DEMON_TONGUE_USD = 1u << 1, // used this player turn
    RRF_RUINED_HELM_USD  = 1u << 2, // used this combat
    RRF_CENTENNIAL_USD   = 1u << 3, // used this combat
    RRF_VAMBRACE_USD     = 1u << 4, // used this combat
    RRF_PERMAFROST_USD   = 1u << 5, // used this combat
    RRF_LIZARD_TAIL_USD  = 1u << 6, // used this run/combat
    RRF_THROWING_AXE_USD = 1u << 7, // used this combat
    RRF_PAELS_TEARS_RDY  = 1u << 8, // saved energy prev turn -> +2E next turn
    RRF_TEA_SET_RDY      = 1u << 9, // rested before this combat -> +2E T1
    RRF_BREAD_ACTIVE     = 1u << 10,// Bread active
    RRF_PUMPKIN_LIT      = 1u << 11,// PumpkinCandle KindleCount > 0
    RRF_SEAL_HAS_GOLD    = 1u << 12,// SealOfGold player has Gold >= 3
    RRF_IS_ELITE_ROOM    = 1u << 13,// Elite room flag (SlingOfCourage, BoomingConch)
    RRF_IS_BOSS_ROOM     = 1u << 14,// Boss room flag (Pantograph)
    RRF_BELT_BUCKLE_ACT  = 1u << 15,// BeltBuckle currently active (+2 Dex)
};

struct PlayerState {
    PlayerState() noexcept {}
    int16_t  hp = 80;
    int16_t  max_hp = 80;
    int16_t  block = 0;
    int16_t  pending_steam_dmg = 0; // Legacy field kept zeroed (Waterfall Giant now uses real EXPLODE_MOVE!)
    int8_t   energy = 3;
    int8_t   max_energy = 3;
    int8_t   facing_enemy = 1;      // Kaiser Crab Surrounded orientation (1=Right/Rocket initially per SurroundedPower.cs:3007!)
    uint8_t  turn_num = 0;
    uint8_t  relic_count = 0;
    uint8_t  potion_count = 0;
    uint8_t  stars = 0;
    uint8_t  exhausted_this_turn = 0;
    uint8_t  lost_hp_this_turn = 0;
    uint8_t  block_cards_this_turn = 0;
    uint8_t  crimson_self_dmg = 0;
    uint8_t  inferno_self_dmg = 0;
    uint8_t  juggling_attacks = 0;
    uint8_t  is_player_turn = 1;
    uint8_t  bound_played_turn = 0;     // Queen Bound limit (max 1/turn)
    uint8_t  bound_cards_remaining = 0; // Chains of Binding draw counter per turn
    uint8_t  skills_played_turn = 0;    // Smoggy limit (max 1 skill/turn)
    uint8_t  withering_counter = 0;     // Aeonglass Withering Presence (every 6 cards -> Wither to Hand)
    uint8_t  aeonglass_intensity = 0;   // Aeonglass Increasing Intensity casts (Wither dmg = 3*(1+n), STR = 3+n)
    int8_t   tender_lost_turn = 0;      // Tender power temporary -STR/-DEX restored at end of turn
    uint16_t times_damaged_combat = 0;
    uint16_t cards_played_turn = 0;
    uint16_t attacks_played_turn = 0;
    uint16_t relic_flags = 0;           // RelicRuntimeFlags bitmask
    uint8_t  paels_legion_cd = 0;       // PaelsLegion cooldown (0=active, set to 2 on Block card, -1 each player turn start; fits in alignment pad before relic_mask!)
    uint8_t  pollinous_core_ctr = 0;    // PollinousCore persistent hands-seen counter (0..3, 4th hand draws +2; fits in alignment pad before relic_mask!)
    uint64_t relic_mask = 0;            // CombatRelicFlags bitmask (bits 0..23 legacy + 24..63 Phase 2)
    uint64_t relic_mask2 = 0;           // CombatRelicFlags2 bitmask (bits 0..33 Phase 2)
    uint8_t  nunchaku_ctr = 0;          // 0..9 attacks played (10th grants +1 Energy)
    uint8_t  pen_nib_ctr = 0;           // 0..9 attacks played (10th deals 2x powered attack dmg)
    uint8_t  happy_flower_ctr = 0;      // 0..2 turns seen (every 3rd turn grants +1 Energy)
    uint8_t  art_of_war_ready = 0;      // 1 if 0 attacks played last turn -> +1 Energy start of next turn
    uint8_t  pocketwatch_ready = 0;     // 1 if <=3 cards played last turn -> +3 draw start of next turn
    uint8_t  pendulum_ctr = 0;          // 0..2 turns seen (every 3rd turn grants +1 draw)
    uint8_t  tuning_fork_ctr = 0;       // 0..9 skills played (every 10th grants +7 Block)
    uint8_t  iron_club_ctr = 0;         // 0..3 cards played (every 4th grants +1 draw)
    uint8_t  kusarigama_ctr = 0;        // 0..2 attacks this turn (every 3rd deals 6 random dmg)
    uint8_t  rainbow_mask_turn = 0;     // bit0=Atk, bit1=Skl, bit2=Pwr, bit3=triggered
    uint8_t  potions_held_count = 0;    // Potions currently held (BeltBuckle: 0 -> +2 Dex)
    uint8_t  potion_slots = 3;          // Max potion slots (3 default, 5 with POTION_BELT)
    uint16_t hp_lost_dmg_turn = 0;      // BeatingRemnant 20 HP/turn damage loss cap
    uint8_t  soldiers_stew_stacks = 0;  // SoldiersStew: +N Replay on all Strike-tag cards for combat
    uint8_t  next_turn_block = 0;       // Optional extra next-turn unpowered Block (ShipInABottle uses BlockNextTurnPower)
    uint8_t  relic_flags2 = 0;          // RelicRuntimeFlags2 bitmask (BurningSticks, UnsettlingLamp)
    uint8_t  manual_cards_played_turn = 0; // Manual (non-auto-play) card plays this turn (BrilliantScarf; fits in alignment pad before event_relic_mask!)
    uint16_t event_relic_mask = 0;      // EventRelicFlags bitmask (Museum/Doll/Tea/LostWisp/ForgottenSoul/MightyWings)
    uint8_t  joss_paper_ctr = 0;        // JossPaper exhaust counter (0..4, 5th exhaust draws 1)
    uint8_t  cards_played_combat = 0;   // Total card plays/replays this combat (GoldAxe, saturating 0..255; fits in alignment pad before powers!)
    PowerMap powers;
    RelicId  relics[1] = {};              // Starter combat relic slot 0 (BurningBlood)
    uint16_t silent_relic_mask = 0;       // SilentRelicFlags bitmask (9 official Silent combat relics)
    uint16_t fool_relic_mask = 0;         // FoolRelicFlags bitmask (9 official Fool combat relics)
    uint16_t necro_relic_mask = 0;        // NecroRelicFlags bitmask (9 official Necrobinder combat relics)
    uint16_t regent_relic_mask = 0;       // RegentRelicFlags bitmask (9 official Regent combat relics)
    uint16_t defect_relic_mask = 0;       // DefectRelicFlags bitmask (9 official Defect combat relics)
    uint16_t cards_drawn_combat = 0;      // Total cards drawn this combat (Murder: 1 + cards_drawn_combat)
    uint8_t  shivs_played_turn = 0;       // Shivs played this turn (PhantomBlades first-Shiv bonus)
    uint8_t  character = CHAR_IRONCLAD;   // Active CharacterId (0=Ironclad, 1=Silent, 2=Fool, 3=Necrobinder, 4=Regent, 5=Defect)
    // Defect combat state (zeroed on non-Defect runs; orbs[] live below)
    uint8_t  defect_turn_flags = 0;       // DefectTurnFlags bitmask (EmotionChip / Iteration)
    uint8_t  metronome_orbs_channeled = 0;// Metronome combat counter (triggers 30 unpowered AoE on exact == 7)
    uint8_t  lightning_channeled_combat = 0; // Total Lightning orbs channeled this combat (Voltaic, saturating 255)
    uint8_t  energy_spent_turn = 0;       // Total Energy spent this turn (HelixDrill hit count, saturating 255)
    uint8_t  first_in_series_plays_turn = 0; // First-in-series card plays started this turn (EchoFormPower)
    uint8_t  feral_zero_atks_turn = 0;    // 0-cost non-dupe Attacks returned by FeralPower this turn
    uint8_t  status_drawn_turn = 0;       // Status cards drawn this turn (IterationPower <= 1 check)
    uint16_t orbs_channeled_combat = 0;   // Total orbs channeled this combat (obs/diagnostics)
    // Regent combat state (zeroed on non-Regent runs; note `stars` is at top of PlayerState)
    uint8_t  galactic_dust_ctr = 0;       // GalacticDust run-persistent counter (0..9, every 10 Stars spent -> +10 unpowered Block)
    uint8_t  stars_gained_turn = 0;       // Total Stars gained this turn (Radiate hit count)
    uint8_t  stars_spent_turn = 0;        // Total Stars spent this turn (obs & diagnostics)
    uint8_t  cards_generated_combat = 0;  // Total cards generated/transformed by owner this combat (Supermassive scaling, saturating 255)
    uint8_t  regent_turn_flags = 0;       // RegentTurnFlags bitmask (MiniRegent / Regalite / PaleBlueDot once-per-turn)
    uint8_t  void_form_played_turn = 0;   // Manual cards finished this turn under VoidFormPower (255 on VoidForm cast turn!)
    uint8_t  orbit_inst_cnt = 0;          // Active instanced OrbitPower count (0..4, matches sts2.dll PowerInstanceType.Instanced)
    uint8_t  orbit_inst_spent[4] = {};    // Per-instance Orbit energy spent mod 4 (persists across turns!)
    uint8_t  monologue_inst_cnt = 0;      // Active instanced MonologuePower count this turn (0..4)
    uint8_t  monologue_inst_applied[4] = {}; // Per-instance Monologue StrengthApplied to revert at EOT (each blocked by Artifact!)
    uint16_t forge_total_combat = 0;      // Diagnostic total Forge amount this combat (actual blade dmg is per-card CardInstance::misc)
    // Necrobinder & Osty combat state (zeroed on non-Necrobinder runs)
    int16_t  osty_hp = 0;                 // Current Osty HP (0 if missing/dead)
    int16_t  osty_max_hp = 0;             // Current Osty Max HP (reset to summon amt on revive!)
    uint8_t  osty_alive = 0;              // 1 if Osty is currently alive
    // Wuppy (WuppyInTrouble event pet relic): persistent HP across combats, absorbs powered attacks PRE-BLOCK!
    int16_t  wuppy_hp = 0;                // Current Wuppy HP (0 if unowned or dead)
    int16_t  wuppy_max_hp = 0;            // Wuppy Max HP (60=HelpImmediately, 30=BeCautious, 0=unowned)
    uint8_t  osty_ever_summoned = 0;      // 1 if Osty has been summoned at least once this combat
    uint8_t  osty_attacks_turn = 0;       // Osty attacks completed this turn (Rattle hits = 1 + osty_attacks_turn)
    uint8_t  necro_turn_flags = 0;        // NecroTurnFlags bitmask (DoomApplied / OstyAttacked this turn)
    uint8_t  ethereal_played_combat = 0;  // Ethereal cards finished playing this combat (PullFromBelow / BansheesCry)
    uint8_t  non_initial_draws_turn = 0;  // Cards drawn outside initial hand draw this turn (DeathMarch)
    uint8_t  attacks_started_turn = 0;    // Attack cards started this turn (LethalityPower first-attack check)
    // Fool combat state (zeroed on non-Fool runs)
    uint8_t  arrow_slots_total = 0;       // Total arrow slots (1 for Fool, +1 per Quiver)
    uint8_t  arrow_slots_avail = 0;       // Available (Retrieved) arrow slots
    uint8_t  sadness_generated_combat = 0;// Total Sadness generated this combat (Anguish scaling, saturating 255)
    uint8_t  wah_started_turn = 0;        // Wah cards started in current melody epoch (since turn start or last LoseAll)
    uint8_t  cho_started_turn = 0;        // Cho cards started in current melody epoch
    uint8_t  ki_started_turn = 0;         // Ki cards started in current melody epoch
    uint8_t  melody_reset_epoch = 0;      // Increments on MelodyCmd.LoseAll (SteadyCadence); reset on player turn start
    uint16_t lullaby_paid_mask = 0;       // Bitmask of melody_reset_epoch values already paid/suppressed by LullabyPower
    uint16_t baton_paid_mask = 0;         // Bitmask of melody_reset_epoch values already triggered by ConductorsBaton
    uint8_t  in_arrow_shot_attack = 0;    // 1 during Shot card AttackCommand/RainShot splash (ShowOffPower kill gate)
    uint16_t melody_play_ordinal = 0;     // Monotonic per-turn play ordinal (1-based)
    uint16_t first_wah_ordinal = 0;       // First Wah play ordinal this turn (0 = none)
    uint16_t first_cho_ordinal = 0;       // First Cho play ordinal this turn (0 = none)
    uint16_t first_ki_ordinal = 0;        // First Ki play ordinal this turn (0 = none)
    uint8_t  ennui_sadness_amt = 0;       // EnnuiPower private _sadnessAmount (+1 per Ennui copy played)
    uint8_t  fool_turn_flags = 0;         // FoolTurnFlags bitmask (Lullaby / Yah / ConductorsBaton once-per-turn)
    uint8_t  encore_played_since = 0;     // EncorePower cards finished since applied
    uint8_t  encore_in_flight = 0;        // EncorePower cards currently executing
    uint8_t  stretch_in_flight = 0;       // StretchPower tracking active GainsBlock card
    uint8_t  stretch_gave_bonus = 0;      // StretchPower actually added bonus block on tracked card
    uint8_t  in_flight_cho_ki = 0;        // Cho/Ki cards currently in PlayPile (WahSymphony AllPiles count)
    int16_t  stretch_snap_amt = 0;        // StretchPower snapshot amount at BeforeCardPlayed
    uint8_t  showoff_count = 0;           // Active ShowOffPower instances this turn
    ShowOffSlot showoff_slots[MAX_SHOWOFF_SLOTS] = {};
    uint8_t  orb_slot_count = 0;          // Active orb slots (0 default, +3/+4 from TheMagician Tarot)
    uint8_t  orb_count = 0;               // Active channeled orbs (0..orb_slot_count)
    OrbSlot  orbs[MAX_ORBS] = {};         // FIFO orb queue (index 0 = oldest / next to evoke)
    NightmareSlot nightmare_slots[MAX_NIGHTMARE_SLOTS] = {}; // Instanced NightmarePower targets for next BeforeHandDraw
    uint8_t  nightmare_count = 0;         // Number of active NightmareSlot entries
    uint8_t  discards_this_turn = 0;      // Cards discarded during player turn (obs & diagnostics)
    uint8_t  sly_triggered_turn = 0;      // Sly cards auto-played this turn (obs & diagnostics)
    uint16_t history_last_atk_packed = 0; // HistoryCourse: bits 0..14 = CardId, bit 15 = upgraded
    uint8_t  fake_happy_flower_ctr = 0;   // FakeHappyFlower: 0..4 turns seen (every 5th turn +1 Energy)
    uint8_t  fake_tea_set_ready = 0;      // FakeVenerableTeaSet: 1 if visited RestSite -> +1 Energy Turn 1
    PotionId potions[MAX_POTIONS] = {};
    uint8_t  potions_used_combat = 0;   // Count of potions consumed in combat (manual + Fairy auto-trigger)
    uint8_t  seal_gold_charges = 0;     // SealOfGold remaining 3-gold turns available (0 = unlimited/untracked legacy)
    float    potion_costs[MAX_POTIONS] = {}; // Dynamic per-slot opportunity cost in combat reward units [0.0, 1.5]
    // 2P Co-op per-player combat fields (swapped seamlessly with PlayerState!)
    uint8_t  is_downed = 0;               // 1 if dead/downed in 2P while partner still fights
    uint8_t  ready_to_end_turn = 0;       // 1 if already marked ReadyToEndTurn this round
    uint8_t  cacophony_cnt = 0;           // Active instanced CacophonyPower count (0..4)
    uint8_t  cacophony_rem[4] = {};       // Remaining draws before next trigger (starts at 33)
    uint8_t  cacophony_dmg[4] = {};       // Trigger damage per instance (66 or 99)
    uint8_t  mp_guard_flags = 0;          // bit0=BeaconOfHope recursing, bit1=Soulbound recursing
    int16_t  coop_start_hp = 80;
    int16_t  coop_hp_lost_raw = 0;
    int32_t  coop_gold = 0;
    uint8_t  coop_stolen_deck_slot = 0xFF;
    uint8_t  coop_stolen_card_escaped = 0;
    uint16_t coop_stolen_gold_lost = 0;
    uint8_t  coop_seal_gold_spent = 0;
    uint16_t coop_debt_gold_lost = 0;
    uint16_t coop_hand_of_greed_gold = 0;
    // 2P turn-start Phase-A snapshot of DRAW_CARDS_NEXT_TURN_POWER (prevents P0 Plot from being consumed by P1 in same round)
    int16_t  pending_draw_next_turn_snap = 0;
    // Persistent cross-combat card scaling (Goopy/ShowOff/TheScythe/GeneticAlgorithm) preserved when downed in 2P
    struct DownedPersistEntry {
        CardId  id = CardId::NONE;
        uint8_t deck_slot = 0xFF;
        uint8_t enchant_id = 0;
        int8_t  enchant_amt = 0;
        int16_t misc = 0;
    };
    uint8_t  downed_persist_cnt = 0;
    DownedPersistEntry downed_persist[16] = {};
    CardPile<MAX_HAND> hand;
    CardPile<MAX_PILE> draw;
    CardPile<MAX_PILE> discard;
    CardPile<MAX_PILE> exhaust;

    inline bool has_relic(RelicId r) const noexcept {
        for (int i = 0; i < relic_count; ++i)
            if (relics[i] == r) return true;
        return false;
    }

    inline bool has_relic_ex(uint64_t lo_bit, uint64_t hi_bit = 0) const noexcept {
        return ((relic_mask & lo_bit) != 0) || ((relic_mask2 & hi_bit) != 0);
    }
};

struct ChoiceState {
    uint8_t mode = CHOICE_NONE;
    uint8_t pending_draw = 0;       // Burning Pact draws / multi-discard / Entropy remaining picks
    uint8_t pending_str = 0;        // Brand gains Str / HiddenDaggers post-shivs / Toolbox+GamblingChip
    uint8_t pending_exhaust = 0;    // Whether the played card exhausts after choice
    int16_t pending_rupture_str = 0;// Deferred Rupture strength from the played card
    int8_t  pending_enemy_idx = -1; // For CHOICE_KNOWLEDGE_CURSE: enemy index to resume enemy turn after choice
    uint8_t pending_curse_rank = 0; // 0=MindRot/Disint6, 1=Sloth/Disint7, 2=WasteAway/Disint8 (also discard batch_start)
    uint8_t num_candidates = 0;
    uint8_t candidates[MAX_CHOICE_CANDS] = {};    // Indices into hand/discard/draw (0xFF = Done sentinel for multi-select)
    CardInstance pending_card;      // Card currently in Play pile waiting for choice (id==NONE for potion/relic choices)
    CardId  discover_ids[3] = {};   // Offered CardIds for CHOICE_DISCOVER_CARD (Attack/Skill/Power/ColorlessPotion)
    // Deferred AfterCardPlayed & multi-replay continuation state (runs cleanly AFTER choice resolves!)
    uint8_t pending_has_deferred_after = 0;
    uint8_t pending_rep_juggling = 0;
    uint8_t pending_is_dupe = 0;
    uint8_t pending_is_auto_play = 0;
    uint8_t pending_rebound_active = 0;
    uint8_t pending_nostalgia_active = 0;
    uint8_t pending_target_died = 0;
    uint8_t pending_replays_left = 0;
    int8_t  pending_target_idx = -1;
    int8_t  pending_x_energy = 0;
    int8_t  pending_eff_paid = 0;
    int16_t pending_afterimage = 0;
    int16_t pending_serpent = 0;
    uint16_t pending_play_ordinal = 0;
    uint8_t pending_melody_snap = 0; // bit0=first_w, bit1=first_c, bit2=first_k, bit3=all3, bits4..7=epoch
    uint8_t pending_stretch_tracked = 0;
    uint8_t pending_encore_tracked = 0;
    uint8_t pending_stars_spent = 0;
    uint8_t pending_monologue_cnt = 0;
    uint8_t pending_feral_return = 0;
    int16_t pending_storm = 0;
    int16_t pending_subroutine = 0;
    int16_t pending_strangle[MAX_ENEMIES] = {};
    int16_t pending_oblivion[MAX_ENEMIES] = {};
};

struct CombatState {
    CombatState() noexcept {}
    PlayerState player;
    EnemyState  enemies[MAX_ENEMIES];
    uint8_t     num_enemies = 0;
    uint8_t     round_num = 0;
    uint8_t     done = 0;
    uint8_t     won = 0;
    uint8_t     ascension = 0;
    uint8_t     encounter_type = 0; // Legacy 0..2 or Act-1..3 bucket
    uint8_t     use_extracted_enc = 0; // 0 = legacy bit-exact Oracle diff, 1 = all 80 Act 1-3 extracted encounters
    uint8_t     extracted_enc_idx = 0; // 0..79 index into kExtractedEncounters
    uint8_t     event_combat_mode = 0; // 0 = normal encounter, 1..7 = special event combat override
    uint8_t     fur_coat_active = 0;   // 1 if FurCoat is active in this combat (sets spawned/respawned enemies to 1 HP!)
    uint8_t     stolen_deck_slot = 0xFF; // Master-deck index stolen by ThievingHopper (0xFF = none)
    uint8_t     stolen_card_escaped = 0; // 1 if ThievingHopper escaped with the stolen card
    uint16_t    stolen_gold_lost = 0;    // Unrecovered gold stolen by escaping GremlinMerc / FatGremlin
    int32_t     player_gold = 0;         // Run gold snapshot synced into combat (MyShinies / Thievery)
    uint8_t     act_num = 1;           // 1, 2, 3
    uint8_t     floor_num = 1;         // Total run floor (TheTower Tarot: 1*floor / 2*floor)
    uint8_t     potions_enabled = 0;   // DEFAULT 0 for v2.2 backward compat (1 unmasks potion actions 61..78)
    uint8_t     fled = 0;              // 1 if player fled combat (Lock 2 flee_penalty)
    uint8_t     seal_gold_spent = 0;   // Number of turns SealOfGold actually granted +1E (drains 3g * count at combat end)
    uint8_t     turn_start_stage = TS_NONE; // Resumable turn-start continuation stage across start-of-turn choices
    uint8_t     turn_start_extra_turn = 0;  // Saved is_extra_turn across turn-start choice pause
    uint8_t     turn_start_tot_draw = 0;    // Saved ToolsOfTheTrade discard count across turn-start choice pause
    uint8_t     turn_start_draw_n = 0;      // Saved opening hand draw count across ForegoneConclusion choice pause
    uint16_t    turn_start_hc_prev_atk = 0; // Saved HistoryCourse prev-turn attack across turn-start choice pause
    uint16_t    debt_gold_lost = 0;    // Gold drained by Debt curse in hand at end of player turn (10g/copy/turn)
    int16_t     start_hp = 80;
    int16_t     hp_lost_raw = 0;
    int16_t     enemy_total_max_hp = 0;
    uint16_t    next_sort_key = 100;
    uint16_t    hand_of_greed_gold = 0; // Fatal gold earned via Hand of Greed in combat
    float       start_potion_value = 0.0f; // Recorded at combat init/equip for Terminal-Only Belt-Delta reward!
    Rng         shuffle_rng;
    Rng         combat_rng;
    Rng         monster_ai_rng;
    Rng         target_rng;
    Rng         card_select_rng;
    uint8_t     eidolon_rem_cnt = 0;   // Remaining snapshotted Ethereal cards across active Eidolon frames (LIFO stack)
    uint8_t     eidolon_fin_cnt = 0;   // Active nested Eidolon deferred-finish stack depth (0..4)
    uint8_t     eidolon_owner_slot = 0;// Logical player slot owning active Eidolon/Decisions deferred-finish stack in 2P (R4 P0-2)
    uint8_t     combat_death_seq = 0;  // Increments on any creature death (lets Melancholy in Play pile self-discount)
    uint8_t     end_turn_flags = 0;    // bit0=in_end_turn (re-entrancy guard), bit1=pending_end_turn (VoidForm deferred EndTurn)
    uint16_t    eidolon_rem_keys[MAX_PILE] = {};
    CardId      eidolon_rem_ids[MAX_PILE] = {};
    struct DeferredCardFinish {
        uint8_t      rem_cnt = 0;      // Number of top items in eidolon_rem_* owned by this Eidolon frame
        uint8_t      should_exhaust = 0;
        uint8_t      rep_juggling = 0;
        uint8_t      is_dupe = 0;
        uint8_t      is_auto_play = 0;
        uint8_t      rebound_active = 0;
        uint8_t      nostalgia_active = 0;
        uint8_t      target_died = 0;
        uint8_t      replays_left = 0;
        uint8_t      stretch_tracked = 0;
        uint8_t      encore_tracked = 0;
        uint8_t      stars_spent = 0;
        uint8_t      monologue_cnt = 0;
        uint8_t      feral_return = 0;
        int8_t       target_idx = -1;
        int8_t       x_energy = 0;
        int8_t       eff_paid = 0;
        int16_t      rupture_str = 0;
        int16_t      afterimage = 0;
        int16_t      serpent = 0;
        int16_t      storm = 0;
        int16_t      subroutine = 0;
        uint16_t     play_ordinal = 0;
        uint8_t      melody_snap = 0; // bit0=first_w, bit1=first_c, bit2=first_k, bit3=all3, bits4..7=epoch
        int16_t      strangle[MAX_ENEMIES] = {};
        int16_t      oblivion[MAX_ENEMIES] = {};
        CardInstance card{};
    } eidolon_fin_stack[4];
    ChoiceState choice;
    // 2P Co-op multiplayer fields (num_players == 1 keeps 100% legacy 1P behavior!)
    uint8_t     num_players = 1;
    uint8_t     actor_slot = 0;        // Logical player slot (0 or 1) currently loaded in `player`
    uint8_t     choice_actor_slot = 0; // Logical player slot owning active `choice`
    uint8_t     pending_turn_start_p1 = 0; // 1 if logical P1 turn start is queued after P0 turn-start choice
    uint8_t     active_turn_mask = 3;  // Bitmask of players participating in current round / extra turn (P0-3)
    uint32_t    turn_epoch = 0;        // Monotonic turn/extra-turn epoch for 2P re-entrancy guards (R3 P0-2)
    uint8_t     imitation_q_cnt = 0;
    uint8_t     imitation_q_owner[4] = {};
    CardInstance imitation_q_cards[4] = {};
    uint16_t    total_cards_exhausted_combat = 0; // All players' exhausted cards this combat (Midnight)
    uint16_t    slow_cards_played_since_enemy = 0; // Total cards played by all players since Enemy turn start (2P SlowPower, R7 P1-3)
    PlayerState ally;                  // Holds logical player `actor_slot ^ 1` when num_players == 2
};

static_assert(std::is_trivially_copyable_v<CombatState>, "CombatState MUST be trivially copyable POD for memcpy Clone!");

// Ultra-fast active-element swap of PlayerState (swaps scalar header + only live cards in hand/draw/discard/exhaust!)
inline void swap_player_states(PlayerState& a, PlayerState& b) noexcept {
    constexpr size_t kHeaderBytes = offsetof(PlayerState, hand);
    uint8_t hdr_tmp[kHeaderBytes];
    std::memcpy(hdr_tmp, &a, kHeaderBytes);
    std::memcpy(&a, &b, kHeaderBytes);
    std::memcpy(&b, hdr_tmp, kHeaderBytes);

    auto swap_pile = [](auto& pa, auto& pb) noexcept {
        const uint8_t na = pa.count;
        const uint8_t nb = pb.count;
        const int nmax = static_cast<int>(na > nb ? na : nb);
        for (int i = 0; i < nmax; ++i) {
            CardInstance tmp = pa.cards[i];
            pa.cards[i] = pb.cards[i];
            pb.cards[i] = tmp;
        }
        pa.count = nb;
        pb.count = na;
    };
    swap_pile(a.hand, b.hand);
    swap_pile(a.draw, b.draw);
    swap_pile(a.discard, b.discard);
    swap_pile(a.exhaust, b.exhaust);
}

inline void sync_combat_actor_scalars_out(CombatState& s) noexcept {
    if (s.num_players <= 1) return;
    s.player.coop_start_hp = s.start_hp;
    s.player.coop_hp_lost_raw = s.hp_lost_raw;
    s.player.coop_gold = s.player_gold;
    s.player.coop_stolen_deck_slot = s.stolen_deck_slot;
    s.player.coop_stolen_card_escaped = s.stolen_card_escaped;
    s.player.coop_stolen_gold_lost = s.stolen_gold_lost;
    s.player.coop_seal_gold_spent = s.seal_gold_spent;
    s.player.coop_debt_gold_lost = s.debt_gold_lost;
    s.player.coop_hand_of_greed_gold = s.hand_of_greed_gold;
}

inline void sync_combat_actor_scalars_in(CombatState& s) noexcept {
    if (s.num_players <= 1) return;
    s.start_hp = s.player.coop_start_hp;
    s.hp_lost_raw = s.player.coop_hp_lost_raw;
    s.player_gold = s.player.coop_gold;
    s.stolen_deck_slot = s.player.coop_stolen_deck_slot;
    s.stolen_card_escaped = s.player.coop_stolen_card_escaped;
    s.stolen_gold_lost = s.player.coop_stolen_gold_lost;
    s.seal_gold_spent = s.player.coop_seal_gold_spent;
    s.debt_gold_lost = s.player.coop_debt_gold_lost;
    s.hand_of_greed_gold = s.player.coop_hand_of_greed_gold;
}

inline void set_active_player(CombatState& s, uint8_t target_slot) noexcept {
    if (s.num_players <= 1) return;
    target_slot &= 1u;
    if (s.actor_slot == target_slot) return;
    sync_combat_actor_scalars_out(s);
    swap_player_states(s.player, s.ally);
    s.actor_slot = target_slot;
    sync_combat_actor_scalars_in(s);
}

inline const PlayerState& get_logical_player(const CombatState& s, uint8_t slot) noexcept {
    if (s.num_players <= 1 || (slot & 1u) == s.actor_slot) return s.player;
    return s.ally;
}

inline PlayerState& get_logical_player(CombatState& s, uint8_t slot) noexcept {
    if (s.num_players <= 1 || (slot & 1u) == s.actor_slot) return s.player;
    return s.ally;
}

inline bool card_instance_canonical_less(const CardInstance& a, const CardInstance& b) noexcept {
    if (a.id != b.id) return static_cast<uint16_t>(a.id) < static_cast<uint16_t>(b.id);
    if (a.sort_key != b.sort_key) return a.sort_key < b.sort_key;
    if (a.flags != b.flags) return a.flags < b.flags;
    if (a.cost_override != b.cost_override) return a.cost_override < b.cost_override;
    if (a.cost_override_base_cnt != b.cost_override_base_cnt) return a.cost_override_base_cnt < b.cost_override_base_cnt;
    if (a.cost_delta_turn != b.cost_delta_turn) return a.cost_delta_turn < b.cost_delta_turn;
    if (a.cost_delta_until_played != b.cost_delta_until_played) return a.cost_delta_until_played < b.cost_delta_until_played;
    if (a.cost_delta_combat != b.cost_delta_combat) return a.cost_delta_combat < b.cost_delta_combat;
    if (a.enchant_id != b.enchant_id) return a.enchant_id < b.enchant_id;
    if (a.enchant_amt != b.enchant_amt) return a.enchant_amt < b.enchant_amt;
    if (a.enchant_flags != b.enchant_flags) return a.enchant_flags < b.enchant_flags;
    if (a.afflictions != b.afflictions) return a.afflictions < b.afflictions;
    if (a.misc != b.misc) return a.misc < b.misc;
    return a.enchant_extra < b.enchant_extra;
}

// Strict No-S/L determinized clone for IS-MCTS search:
// Copies state via memcpy, replaces ALL hidden RNG streams, canonical-sorts & re-shuffles the draw pile,
// remaps CHOICE_DROPLET_PRECOG / CHOICE_LOCKED_IN draw-pile candidate indices if active, and zeroes unused tail slots.
inline void clone_determinized(const CombatState& src, CombatState& dst, uint64_t new_seed) noexcept {
    std::memcpy(&dst, &src, sizeof(CombatState));
    dst.shuffle_rng.seed(new_seed);
    dst.combat_rng.seed(new_seed ^ 0x9E3779B97F4A7C15ULL);
    dst.monster_ai_rng.seed(new_seed ^ 0xBF58476D1CE4E5B9ULL);
    dst.target_rng.seed(new_seed ^ 0x94D049BB133111EBULL);
    dst.card_select_rng.seed(new_seed ^ 0xD6E8FEB86659FD93ULL);
    for (int e = 0; e < MAX_ENEMIES; ++e) {
        dst.enemies[e].ai_rng.seed(new_seed ^ (0x517CC1B727220A95ULL + static_cast<uint64_t>(e) * 0x9E3779B97F4A7C15ULL));
    }
    auto determinize_pile_for_choice = [&](CardPile<MAX_PILE>& pile, bool remap_cands, bool kichant_mode) {
        const int pn = static_cast<int>(pile.count);
        if (pn > 1) {
            if (remap_cands) {
                uint8_t order[MAX_PILE];
                uint8_t inv_perm[MAX_PILE];
                for (int i = 0; i < pn; ++i) order[i] = static_cast<uint8_t>(i);
                std::sort(order, order + pn, [&](uint8_t a, uint8_t b) {
                    return card_instance_canonical_less(pile.cards[a], pile.cards[b]);
                });
                dst.shuffle_rng.unstable_shuffle(order, pn);
                CardInstance tmp[MAX_PILE];
                for (int i = 0; i < pn; ++i) {
                    tmp[i] = pile.cards[order[i]];
                    inv_perm[order[i]] = static_cast<uint8_t>(i);
                }
                std::memcpy(pile.cards, tmp, static_cast<size_t>(pn) * sizeof(CardInstance));
                for (int k = 0; k < dst.choice.num_candidates && k < MAX_CHOICE_CANDS; ++k) {
                    uint8_t old_idx = dst.choice.candidates[k];
                    if (old_idx < pn) dst.choice.candidates[k] = inv_perm[old_idx];
                }
            } else if (kichant_mode) {
                const int k = std::min<int>(pn, static_cast<int>(dst.choice.pending_draw));
                if (pn - k > 1) {
                    std::sort(pile.cards + k, pile.cards + pn, card_instance_canonical_less);
                    dst.shuffle_rng.unstable_shuffle(pile.cards + k, pn - k);
                }
            } else {
                std::sort(pile.cards, pile.cards + pn, card_instance_canonical_less);
                dst.shuffle_rng.unstable_shuffle(pile.cards, pn);
            }
        }
        if (pn < MAX_PILE) {
            std::memset(pile.cards + pn, 0, static_cast<size_t>(MAX_PILE - pn) * sizeof(CardInstance));
        }
    };
    const bool is_draw_choice =
        (dst.choice.mode == CHOICE_DROPLET_PRECOG || dst.choice.mode == CHOICE_LOCKED_IN ||
         dst.choice.mode == CHOICE_CLEANSE || dst.choice.mode == CHOICE_SEANCE ||
         dst.choice.mode == CHOICE_CHARGE || dst.choice.mode == CHOICE_FOREGONE_CONCLUSION);
    const bool is_tutor_choice = (dst.choice.mode == CHOICE_TUTOR);
    const uint8_t choice_owner_slot = (dst.num_players > 1) ? (dst.choice_actor_slot & 1u) : dst.actor_slot;
    const bool player_owns_choice = (dst.num_players <= 1) || (dst.actor_slot == choice_owner_slot);
    determinize_pile_for_choice(
        dst.player.draw,
        (is_draw_choice || is_tutor_choice) && player_owns_choice,
        (dst.choice.mode == CHOICE_KICHANT) && player_owns_choice);
    if (dst.num_players > 1) {
        determinize_pile_for_choice(
            dst.ally.draw,
            (is_draw_choice || is_tutor_choice) && !player_owns_choice,
            (dst.choice.mode == CHOICE_KICHANT) && !player_owns_choice);
    }
}

} // namespace sts2
