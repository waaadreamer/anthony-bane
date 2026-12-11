#pragma once
#include <array>
#include <cstdint>
#include "sts2/core/generated_ids.hpp"
#include "sts2/core/state.hpp"

namespace sts2 {

// ============================================================================
// Complete Singleplayer Necrobinder Card Pool (STS2 v0.114.0)
// 86 Singleplayer cards (91 total in NecrobinderCardPool minus 5 MultiplayerOnly:
// CACOPHONY, GLIMPSE_BEYOND, LEGION_OF_BONE, SOULBOUND, UNDERWORLD)
// + 2 Direct Tokens (SOUL, SWEEPING_GAZE).
// ============================================================================

static constexpr CardId kAllNecroCards[86] = {
    // 4 Basic
    CardId::BODYGUARD,        CardId::DEFEND_NECROBINDER, CardId::STRIKE_NECROBINDER, CardId::UNLEASH,
    // 20 Common
    CardId::AFTERLIFE,        CardId::BLIGHT_STRIKE,    CardId::DEFILE,           CardId::DEFY,
    CardId::DRAIN_POWER,      CardId::FEAR,             CardId::FLATTEN,          CardId::GRAVE_WARDEN,
    CardId::GRAVEBLAST,       CardId::INVOKE,           CardId::NEGATIVE_PULSE,   CardId::POKE,
    CardId::PULL_AGGRO,       CardId::REAP,             CardId::REAVE,            CardId::SCOURGE,
    CardId::SCULPTING_STRIKE, CardId::SNAP,             CardId::SOW,              CardId::WISP,
    // 35 Uncommon
    CardId::BONE_SHARDS,      CardId::BORROWED_TIME,    CardId::BURY,             CardId::CALCIFY,
    CardId::CAPTURE_SPIRIT,   CardId::CLEANSE,          CardId::COUNTDOWN,        CardId::DANSE_MACABRE,
    CardId::DEATH_MARCH,      CardId::DEATHBRINGER,     CardId::DEATHS_DOOR,      CardId::DEBILITATE,
    CardId::DELAY,            CardId::DIRGE,            CardId::DREDGE,           CardId::ENFEEBLING_TOUCH,
    CardId::FETCH,            CardId::FRIENDSHIP,       CardId::HAUNT,            CardId::HIGH_FIVE,
    CardId::LETHALITY,        CardId::MELANCHOLY,       CardId::NO_ESCAPE,        CardId::PAGESTORM,
    CardId::PARSE,            CardId::PULL_FROM_BELOW,  CardId::PUTREFY,          CardId::RATTLE,
    CardId::RIGHT_HAND_HAND,  CardId::SEVERANCE,        CardId::SHROUD,           CardId::SIC_EM,
    CardId::SLEIGHT_OF_FLESH, CardId::SPUR,             CardId::VEILPIERCER,
    // 25 Rare
    CardId::BANSHEES_CRY,     CardId::CALL_OF_THE_VOID, CardId::DEMESNE,          CardId::DEVOUR_LIFE,
    CardId::EIDOLON,          CardId::END_OF_DAYS,      CardId::ERADICATE,        CardId::HANG,
    CardId::MISERY,           CardId::NECRO_MASTERY,    CardId::NEUROSURGE,       CardId::OBLIVION,
    CardId::REANIMATE,        CardId::REAPER_FORM,      CardId::SACRIFICE,        CardId::SEANCE,
    CardId::SENTRY_MODE,      CardId::SHARED_FATE,      CardId::SOUL_STORM,       CardId::SPIRIT_OF_ASH,
    CardId::SQUEEZE,          CardId::THE_SCYTHE,       CardId::TIMES_UP,         CardId::TRANSFIGURE,
    CardId::UNDEATH,
    // 2 Ancient
    CardId::FORBIDDEN_GRIMOIRE, CardId::PROTECTOR,
};
static constexpr int kNumNecroCards = 86;

// Generatable in-combat Necrobinder Attacks (31 cards: 11 Common + 12 Uncommon + 8 Rare; excludes Basic & Ancient!)
static constexpr CardId kNecroAttackCards[31] = {
    CardId::BANSHEES_CRY,     CardId::BLIGHT_STRIKE,    CardId::BONE_SHARDS,      CardId::BURY,
    CardId::DEATH_MARCH,      CardId::DEBILITATE,       CardId::DEFILE,           CardId::DRAIN_POWER,
    CardId::ERADICATE,        CardId::FETCH,            CardId::FLATTEN,          CardId::GRAVEBLAST,
    CardId::HANG,             CardId::HIGH_FIVE,        CardId::MISERY,           CardId::POKE,
    CardId::PULL_FROM_BELOW,  CardId::RATTLE,           CardId::REAP,             CardId::REAVE,
    CardId::RIGHT_HAND_HAND,  CardId::SCULPTING_STRIKE, CardId::SEVERANCE,        CardId::SIC_EM,
    CardId::SNAP,             CardId::SOUL_STORM,       CardId::SOW,              CardId::SQUEEZE,
    CardId::THE_SCYTHE,       CardId::TIMES_UP,         CardId::VEILPIERCER,
};
static constexpr int kNumNecroAttacks = 31;

// Generatable in-combat Necrobinder Powers (17 cards: 9 Uncommon + 8 Rare; excludes Ancient ForbiddenGrimoire!)
static constexpr CardId kNecroPowerCards[17] = {
    CardId::CALCIFY,          CardId::CALL_OF_THE_VOID, CardId::COUNTDOWN,        CardId::DANSE_MACABRE,
    CardId::DEMESNE,          CardId::DEVOUR_LIFE,      CardId::FRIENDSHIP,       CardId::HAUNT,
    CardId::LETHALITY,        CardId::NECRO_MASTERY,    CardId::NEUROSURGE,       CardId::PAGESTORM,
    CardId::REAPER_FORM,      CardId::SENTRY_MODE,      CardId::SHROUD,           CardId::SLEIGHT_OF_FLESH,
    CardId::SPIRIT_OF_ASH,
};
static constexpr int kNumNecroPowers = 17;

// Generatable in-combat Necrobinder Skills (30 cards: 9 Common + 14 Uncommon + 7 Rare;
// excludes Basic DefendNecrobinder/Bodyguard and CanBeGeneratedInCombat=false Eidolon/Transfigure!)
static constexpr CardId kNecroSkillCards[30] = {
    CardId::AFTERLIFE,        CardId::BORROWED_TIME,    CardId::CAPTURE_SPIRIT,   CardId::CLEANSE,
    CardId::DEATHBRINGER,     CardId::DEATHS_DOOR,      CardId::DEFY,             CardId::DELAY,
    CardId::DIRGE,            CardId::DREDGE,           CardId::END_OF_DAYS,      CardId::ENFEEBLING_TOUCH,
    CardId::FEAR,             CardId::GRAVE_WARDEN,     CardId::INVOKE,           CardId::MELANCHOLY,
    CardId::NEGATIVE_PULSE,   CardId::NO_ESCAPE,        CardId::OBLIVION,         CardId::PARSE,
    CardId::PULL_AGGRO,       CardId::PUTREFY,          CardId::REANIMATE,        CardId::SACRIFICE,
    CardId::SCOURGE,          CardId::SEANCE,           CardId::SHARED_FATE,      CardId::SPUR,
    CardId::UNDEATH,          CardId::WISP,
};
static constexpr int kNumNecroSkills = 30;

// Generatable Necrobinder card helper (78 cards: 32 Attacks + 17 Powers + 29 Skills)
static constexpr int kNumNecroGeneratable = kNumNecroAttacks + kNumNecroPowers + kNumNecroSkills;
inline CardId get_necro_generatable_card(int idx) noexcept {
    if (idx < kNumNecroAttacks) return kNecroAttackCards[idx];
    idx -= kNumNecroAttacks;
    if (idx < kNumNecroPowers) return kNecroPowerCards[idx];
    idx -= kNumNecroPowers;
    return kNecroSkillCards[idx % kNumNecroSkills];
}

// Canonical Ethereal cards in NecrobinderCardPool (8 cards, for BigHat Turn-1 generation)
static constexpr CardId kNecroEtherealCards[8] = {
    CardId::DEFILE,           CardId::DEFY,             CardId::DEMESNE,          CardId::ENFEEBLING_TOUCH,
    CardId::FEAR,             CardId::LETHALITY,        CardId::PARSE,            CardId::SEANCE,
};
static constexpr int kNumNecroEthereal = 8;

// 0-cost non-X generatable Necrobinder cards (10 cards, for Jackpot / InfestedAutomaton TouchCore)
static constexpr CardId kNecroZeroCostCards[10] = {
    CardId::DEATH_MARCH,      CardId::FETCH,            CardId::MISERY,           CardId::NEUROSURGE,
    CardId::OBLIVION,         CardId::POKE,             CardId::RIGHT_HAND_HAND,  CardId::SHARED_FATE,
    CardId::UNDEATH,          CardId::WISP,
};
static constexpr int kNumNecroZeroCost = 10;

// Draftable Necrobinder cards by rarity (20 Common, 35 Uncommon, 25 Rare)
static constexpr CardId kDraftNecroCommon[20] = {
    CardId::AFTERLIFE,        CardId::BLIGHT_STRIKE,    CardId::DEFILE,           CardId::DEFY,
    CardId::DRAIN_POWER,      CardId::FEAR,             CardId::FLATTEN,          CardId::GRAVE_WARDEN,
    CardId::GRAVEBLAST,       CardId::INVOKE,           CardId::NEGATIVE_PULSE,   CardId::POKE,
    CardId::PULL_AGGRO,       CardId::REAP,             CardId::REAVE,            CardId::SCOURGE,
    CardId::SCULPTING_STRIKE, CardId::SNAP,             CardId::SOW,              CardId::WISP,
};
static constexpr int kNum_kDraftNecroCommon = 20;

static constexpr CardId kDraftNecroUncommon[35] = {
    CardId::BONE_SHARDS,      CardId::BORROWED_TIME,    CardId::BURY,             CardId::CALCIFY,
    CardId::CAPTURE_SPIRIT,   CardId::CLEANSE,          CardId::COUNTDOWN,        CardId::DANSE_MACABRE,
    CardId::DEATH_MARCH,      CardId::DEATHBRINGER,     CardId::DEATHS_DOOR,      CardId::DEBILITATE,
    CardId::DELAY,            CardId::DIRGE,            CardId::DREDGE,           CardId::ENFEEBLING_TOUCH,
    CardId::FETCH,            CardId::FRIENDSHIP,       CardId::HAUNT,            CardId::HIGH_FIVE,
    CardId::LETHALITY,        CardId::MELANCHOLY,       CardId::NO_ESCAPE,        CardId::PAGESTORM,
    CardId::PARSE,            CardId::PULL_FROM_BELOW,  CardId::PUTREFY,          CardId::RATTLE,
    CardId::RIGHT_HAND_HAND,  CardId::SEVERANCE,        CardId::SHROUD,           CardId::SIC_EM,
    CardId::SLEIGHT_OF_FLESH, CardId::SPUR,             CardId::VEILPIERCER,
};
static constexpr int kNum_kDraftNecroUncommon = 35;

static constexpr CardId kDraftNecroRare[25] = {
    CardId::BANSHEES_CRY,     CardId::CALL_OF_THE_VOID, CardId::DEMESNE,          CardId::DEVOUR_LIFE,
    CardId::EIDOLON,          CardId::END_OF_DAYS,      CardId::ERADICATE,        CardId::HANG,
    CardId::MISERY,           CardId::NECRO_MASTERY,    CardId::NEUROSURGE,       CardId::OBLIVION,
    CardId::REANIMATE,        CardId::REAPER_FORM,      CardId::SACRIFICE,        CardId::SEANCE,
    CardId::SENTRY_MODE,      CardId::SHARED_FATE,      CardId::SOUL_STORM,       CardId::SPIRIT_OF_ASH,
    CardId::SQUEEZE,          CardId::THE_SCYTHE,       CardId::TIMES_UP,         CardId::TRANSFIGURE,
    CardId::UNDEATH,
};
static constexpr int kNum_kDraftNecroRare = 25;

// Shop & typed draft pools for Necrobinder (exact STS2 v0.115.0 rarity x type splits)
static constexpr CardId kNecroAtkCommon[11] = {
    CardId::BLIGHT_STRIKE,    CardId::DEFILE,           CardId::DRAIN_POWER,      CardId::FLATTEN,
    CardId::GRAVEBLAST,       CardId::POKE,             CardId::REAP,             CardId::REAVE,
    CardId::SCULPTING_STRIKE, CardId::SNAP,             CardId::SOW,
};
static constexpr int kNum_kNecroAtkCommon = 11;

static constexpr CardId kNecroAtkUncommon[12] = {
    CardId::BONE_SHARDS,      CardId::BURY,             CardId::DEATH_MARCH,      CardId::DEBILITATE,
    CardId::FETCH,            CardId::HIGH_FIVE,        CardId::PULL_FROM_BELOW,  CardId::RATTLE,
    CardId::RIGHT_HAND_HAND,  CardId::SEVERANCE,        CardId::SIC_EM,           CardId::VEILPIERCER,
};
static constexpr int kNum_kNecroAtkUncommon = 12;

static constexpr CardId kNecroAtkRare[8] = {
    CardId::BANSHEES_CRY,     CardId::ERADICATE,        CardId::HANG,             CardId::MISERY,
    CardId::SOUL_STORM,       CardId::SQUEEZE,          CardId::THE_SCYTHE,       CardId::TIMES_UP,
};
static constexpr int kNum_kNecroAtkRare = 8;

static constexpr CardId kNecroSklCommon[9] = {
    CardId::AFTERLIFE,        CardId::DEFY,             CardId::FEAR,             CardId::GRAVE_WARDEN,
    CardId::INVOKE,           CardId::NEGATIVE_PULSE,   CardId::PULL_AGGRO,       CardId::SCOURGE,
    CardId::WISP,
};
static constexpr int kNum_kNecroSklCommon = 9;

static constexpr CardId kNecroSklUncommon[14] = {
    CardId::BORROWED_TIME,    CardId::CAPTURE_SPIRIT,   CardId::CLEANSE,          CardId::DEATHBRINGER,
    CardId::DEATHS_DOOR,      CardId::DELAY,            CardId::DIRGE,            CardId::DREDGE,
    CardId::ENFEEBLING_TOUCH, CardId::MELANCHOLY,       CardId::NO_ESCAPE,        CardId::PARSE,
    CardId::PUTREFY,          CardId::SPUR,
};
static constexpr int kNum_kNecroSklUncommon = 14;

static constexpr CardId kNecroSklRare[9] = {
    CardId::EIDOLON,          CardId::END_OF_DAYS,      CardId::OBLIVION,         CardId::REANIMATE,
    CardId::SACRIFICE,        CardId::SEANCE,           CardId::SHARED_FATE,      CardId::TRANSFIGURE,
    CardId::UNDEATH,
};
static constexpr int kNum_kNecroSklRare = 9;

static constexpr CardId kNecroPwrUncommon[9] = {
    CardId::CALCIFY,          CardId::COUNTDOWN,        CardId::DANSE_MACABRE,    CardId::FRIENDSHIP,
    CardId::HAUNT,            CardId::LETHALITY,        CardId::PAGESTORM,        CardId::SHROUD,
    CardId::SLEIGHT_OF_FLESH,
};
static constexpr int kNum_kNecroPwrUncommon = 9;

static constexpr CardId kNecroPwrRare[8] = {
    CardId::CALL_OF_THE_VOID, CardId::DEMESNE,          CardId::DEVOUR_LIFE,      CardId::NECRO_MASTERY,
    CardId::NEUROSURGE,       CardId::REAPER_FORM,      CardId::SENTRY_MODE,      CardId::SPIRIT_OF_ASH,
};
static constexpr int kNum_kNecroPwrRare = 8;

// Necrobinder-specific potion pools (replace class potions with PotionOfDoom / BoneBrew / PotOfGhouls)
static constexpr PotionId kNecroPotionPoolCommon[16] = {
    PotionId::POTION_OF_DOOM, PotionId::FIRE_POTION, PotionId::BLOCK_POTION, PotionId::ENERGY_POTION,
    PotionId::STRENGTH_POTION, PotionId::DEXTERITY_POTION, PotionId::FLEX_POTION, PotionId::SPEED_POTION,
    PotionId::SWIFT_POTION, PotionId::WEAK_POTION, PotionId::VULNERABLE_POTION, PotionId::EXPLOSIVE_AMPOULE,
    PotionId::ATTACK_POTION, PotionId::SKILL_POTION, PotionId::POWER_POTION, PotionId::COLORLESS_POTION,
};
static constexpr int kNum_kNecroPotionPoolCommon = 16;

static constexpr PotionId kNecroPotionPoolUncommon[16] = {
    PotionId::BLESSING_OF_THE_FORGE, PotionId::LIQUID_BRONZE, PotionId::HEART_OF_IRON, PotionId::REGEN_POTION,
    PotionId::FORTIFIER, PotionId::DUPLICATOR, PotionId::FYSH_OIL, PotionId::CURE_ALL,
    PotionId::CLARITY, PotionId::POTION_OF_BINDING, PotionId::POWDERED_DEMISE, PotionId::RADIANT_TINCTURE,
    PotionId::STABLE_SERUM, PotionId::BONE_BREW, PotionId::GAMBLERS_BREW, PotionId::TOUCH_OF_INSANITY,
};
static constexpr int kNum_kNecroPotionPoolUncommon = 16;

static constexpr PotionId kNecroPotionPoolRare[16] = {
    PotionId::POT_OF_GHOULS, PotionId::SHACKLING_POTION, PotionId::GIGANTIFICATION_POTION, PotionId::LUCKY_TONIC,
    PotionId::MAZALETHS_GIFT, PotionId::SHIP_IN_A_BOTTLE, PotionId::BEETLE_JUICE, PotionId::FAIRY_IN_A_BOTTLE,
    PotionId::FRUIT_JUICE, PotionId::SNECKO_OIL, PotionId::DISTILLED_CHAOS, PotionId::BOTTLED_POTENTIAL,
    PotionId::OROBIC_ACID, PotionId::ENTROPIC_BREW, PotionId::LIQUID_MEMORIES, PotionId::DROPLET_OF_PRECOGNITION,
};
static constexpr int kNum_kNecroPotionPoolRare = 16;

inline bool is_necro_rare_card(CardId id) noexcept {
    switch (id) {
        case CardId::BANSHEES_CRY: case CardId::CALL_OF_THE_VOID: case CardId::DEMESNE: case CardId::DEVOUR_LIFE:
        case CardId::EIDOLON: case CardId::END_OF_DAYS: case CardId::ERADICATE: case CardId::HANG:
        case CardId::MISERY: case CardId::NECRO_MASTERY: case CardId::NEUROSURGE: case CardId::OBLIVION:
        case CardId::REANIMATE: case CardId::REAPER_FORM: case CardId::SACRIFICE: case CardId::SEANCE:
        case CardId::SENTRY_MODE: case CardId::SHARED_FATE: case CardId::SOUL_STORM: case CardId::SPIRIT_OF_ASH:
        case CardId::SQUEEZE: case CardId::THE_SCYTHE: case CardId::TIMES_UP: case CardId::TRANSFIGURE:
        case CardId::UNDEATH:
            return true;
        default:
            return false;
    }
}

inline bool is_necro_uncommon_card(CardId id) noexcept {
    switch (id) {
        case CardId::BONE_SHARDS: case CardId::BORROWED_TIME: case CardId::BURY: case CardId::CALCIFY:
        case CardId::CAPTURE_SPIRIT: case CardId::CLEANSE: case CardId::COUNTDOWN: case CardId::DANSE_MACABRE:
        case CardId::DEATH_MARCH: case CardId::DEATHBRINGER: case CardId::DEATHS_DOOR: case CardId::DEBILITATE:
        case CardId::DELAY: case CardId::DIRGE: case CardId::DREDGE: case CardId::ENFEEBLING_TOUCH:
        case CardId::FETCH: case CardId::FRIENDSHIP: case CardId::HAUNT: case CardId::HIGH_FIVE:
        case CardId::LETHALITY: case CardId::MELANCHOLY: case CardId::NO_ESCAPE: case CardId::PAGESTORM:
        case CardId::PARSE: case CardId::PULL_FROM_BELOW: case CardId::PUTREFY: case CardId::RATTLE:
        case CardId::RIGHT_HAND_HAND: case CardId::SEVERANCE: case CardId::SHROUD: case CardId::SIC_EM:
        case CardId::SLEIGHT_OF_FLESH: case CardId::SPUR: case CardId::VEILPIERCER:
            return true;
        default:
            return false;
    }
}

inline bool is_necro_class_relic(RelicId id) noexcept {
    switch (id) {
        case RelicId::BOUND_PHYLACTERY:
        case RelicId::PHYLACTERY_UNBOUND:
        case RelicId::BONE_FLUTE:
        case RelicId::BOOK_REPAIR_KNIFE:
        case RelicId::FUNERARY_MASK:
        case RelicId::BIG_HAT:
        case RelicId::BOOKMARK:
        case RelicId::IVORY_TILE:
        case RelicId::UNDYING_SIGIL:
            return true;
        default:
            return false;
    }
}

// Companion Necrobinder Relic Catalog (catalog indices 282..290, preserving 0..263 IC/Shared, 264..272 Silent, 273..281 Fool!)
static constexpr uint16_t kNecroRelicCatBase        = 282;
static constexpr uint16_t kNumNecroRelics           = 9;
static constexpr uint16_t kCatIdx_BOUND_PHYLACTERY  = 282;
static constexpr uint16_t kCatIdx_PHYLACTERY_UNBOUND= 283;
static constexpr uint16_t kCatIdx_BONE_FLUTE        = 284;
static constexpr uint16_t kCatIdx_BOOK_REPAIR_KNIFE = 285;
static constexpr uint16_t kCatIdx_FUNERARY_MASK     = 286;
static constexpr uint16_t kCatIdx_BIG_HAT           = 287;
static constexpr uint16_t kCatIdx_BOOKMARK          = 288;
static constexpr uint16_t kCatIdx_IVORY_TILE        = 289;
static constexpr uint16_t kCatIdx_UNDYING_SIGIL     = 290;

struct NecroRelicCatalogEntry {
    RelicId  id;
    uint8_t  rarity;           // 1=Starter,2=Common,3=Uncommon,4=Rare,5=Shop
    uint8_t  allowed_in_shops;
    uint16_t necro_flag;       // NecroRelicFlags bit
};

static constexpr NecroRelicCatalogEntry kNecroRelicCatalog[kNumNecroRelics] = {
    {RelicId::BOUND_PHYLACTERY,   1, 0, NRF_BOUND_PHYLACTERY},   // 282
    {RelicId::PHYLACTERY_UNBOUND, 1, 0, NRF_PHYLACTERY_UNBOUND}, // 283
    {RelicId::BONE_FLUTE,         2, 1, NRF_BONE_FLUTE},         // 284
    {RelicId::BOOK_REPAIR_KNIFE,  3, 1, NRF_BOOK_REPAIR_KNIFE},  // 285
    {RelicId::FUNERARY_MASK,      3, 1, NRF_FUNERARY_MASK},      // 286
    {RelicId::BIG_HAT,            4, 1, NRF_BIG_HAT},            // 287
    {RelicId::BOOKMARK,           4, 1, NRF_BOOKMARK},           // 288
    {RelicId::IVORY_TILE,         4, 1, NRF_IVORY_TILE},         // 289
    {RelicId::UNDYING_SIGIL,      5, 1, NRF_UNDYING_SIGIL},      // 290
};

inline uint16_t necro_relic_flag_for_id(RelicId id) noexcept {
    switch (id) {
        case RelicId::BOUND_PHYLACTERY:   return NRF_BOUND_PHYLACTERY;
        case RelicId::PHYLACTERY_UNBOUND: return NRF_PHYLACTERY_UNBOUND;
        case RelicId::BONE_FLUTE:         return NRF_BONE_FLUTE;
        case RelicId::BOOK_REPAIR_KNIFE:  return NRF_BOOK_REPAIR_KNIFE;
        case RelicId::FUNERARY_MASK:      return NRF_FUNERARY_MASK;
        case RelicId::BIG_HAT:            return NRF_BIG_HAT;
        case RelicId::BOOKMARK:           return NRF_BOOKMARK;
        case RelicId::IVORY_TILE:         return NRF_IVORY_TILE;
        case RelicId::UNDYING_SIGIL:      return NRF_UNDYING_SIGIL;
        default:                          return NRF_NONE;
    }
}

} // namespace sts2
