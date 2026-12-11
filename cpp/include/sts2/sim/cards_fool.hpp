#pragma once
#include <array>
#include <cstdint>
#include "sts2/core/generated_ids.hpp"
#include "sts2/core/state.hpp"

namespace sts2 {

// ============================================================================
// Complete Singleplayer Fool Card Pool (STS2 v0.114.0 a7b9a9c0)
// 85 Singleplayer cards (91 total in FoolCardPool minus 6 MultiplayerOnly:
// COMPOST, COVERING_FIRE, ENRAPTURE, ENSEMBLE, SELF_DEPRECATE, YOGA)
// + 3 Direct Tokens/Statuses (SADNESS, JOY, THE_SHOT)
// + 22 MythicForm Tarot Tokens (kAllTarotCards).
// ============================================================================

static constexpr CardId kAllFoolCards[] = {
    CardId::ALL_IS_WELL,      CardId::ANGUISH,          CardId::ARCHERY,          CardId::ARROW_STAB,
    CardId::BLOSSOM_SHOT,     CardId::BLOT_OUT_THE_SKY, CardId::BOUNCE,           CardId::BOW_SMACK,
    CardId::BRACE,            CardId::BRIGHTEN_UP,      CardId::CHO_BARBS,        CardId::CHO_CHORUS,
    CardId::CHO_FIRM,         CardId::CHO_KI,           CardId::CHO_LIMBS,        CardId::CHO_READY,
    CardId::CODA,             CardId::DEEP_STRETCH,     CardId::DEFEND_FOOL,      CardId::DISLIKE_YOU,
    CardId::DIVINE_SHOT,      CardId::ECSTASY,          CardId::ENCORE,           CardId::ENNUI,
    CardId::EPIC_RETRIEVAL,   CardId::EXPLOSIVE_ARROWS, CardId::FLORESCENCE,      CardId::FOOLISH_SHOT,
    CardId::GROWTH,           CardId::HARMONIC_SHIELD,  CardId::HEAVY_SHOT,       CardId::HIDDEN_ROOTS,
    CardId::HOBBLING_SHOT,    CardId::HONING,           CardId::JEST,             CardId::KI_CHANT,
    CardId::KI_HOP,           CardId::KI_REST,          CardId::KI_VERSE,         CardId::KI_WHIP,
    CardId::LOCKED_IN,        CardId::LOST_LUTE,        CardId::LULLABY,          CardId::MELODIC_SHOT,
    CardId::MOTIF,            CardId::MOURNING_BLOW,    CardId::MYTHIC_FORM,      CardId::NAIL,
    CardId::NOCK,             CardId::OPTIMISM,         CardId::PUNCH_OF_JOY,     CardId::QUICK_SHOT,
    CardId::QUIETUS,          CardId::QUIVER,           CardId::RAIN_SHOT,        CardId::RECALL,
    CardId::REPEAT_SHOT,      CardId::RHYTHM_STRIKE,    CardId::RUMMAGE,          CardId::SERRATED_ARROWS,
    CardId::SHOW_OFF,         CardId::SIMPLETON,        CardId::SKY_SHOT,         CardId::SONG_PATH,
    CardId::SORROWFUL_STRIKE, CardId::STEADY_CADENCE,   CardId::STRIKE_FOOL,      CardId::TIMBER,
    CardId::TRICK_SHOT,       CardId::TUNE,             CardId::TWIN_SHOT,        CardId::UPROOT,
    CardId::VIOLENT_CHORD,    CardId::VITRIOL,          CardId::WAH_BLAST,        CardId::WAH_CHO,
    CardId::WAH_CHO_KI,       CardId::WAH_HAMMER,       CardId::WAH_KI,           CardId::WAH_SYMPHONY,
    CardId::WAH_SWEEP,        CardId::WAH_TOUCH,        CardId::WHISTLING_ARROWS, CardId::WREST,
    CardId::YAH,
};
static constexpr int kNumFoolCards = static_cast<int>(sizeof(kAllFoolCards) / sizeof(kAllFoolCards[0]));

// All 22 MythicForm Tarot Token cards (TarotCards.All, STS2 v0.114.0)
static constexpr CardId kAllTarotCards[22] = {
    CardId::JUDGEMENT,         CardId::THE_FOOL,          CardId::THE_HIGH_PRIESTESS, CardId::THE_EMPEROR,
    CardId::THE_EMPRESS,       CardId::THE_HANGED_MAN,    CardId::THE_HIEROPHANT,     CardId::THE_CHARIOT,
    CardId::JUSTICE,           CardId::THE_MAGICIAN,      CardId::THE_MOON,           CardId::THE_TOWER,
    CardId::STRENGTH,          CardId::DEATH,             CardId::TEMPERANCE,         CardId::THE_DEVIL,
    CardId::THE_HERMIT,        CardId::THE_LOVERS,        CardId::THE_STAR,           CardId::THE_SUN,
    CardId::THE_WORLD,         CardId::WHEEL_OF_FORTUNE,
};
static constexpr int kNumTarotCards = 22;

// Generatable in-combat Fool Attacks (32 cards: 12 Common + 13 Uncommon + 7 Rare; excludes Basic & Ancient!)
static constexpr CardId kFoolAttackCards[] = {
    CardId::ANGUISH,          CardId::ARROW_STAB,       CardId::BLOSSOM_SHOT,     CardId::BOW_SMACK,
    CardId::CODA,             CardId::DISLIKE_YOU,      CardId::EPIC_RETRIEVAL,   CardId::HEAVY_SHOT,
    CardId::HOBBLING_SHOT,    CardId::KI_HOP,           CardId::KI_WHIP,          CardId::MELODIC_SHOT,
    CardId::MOURNING_BLOW,    CardId::NAIL,             CardId::PUNCH_OF_JOY,     CardId::QUICK_SHOT,
    CardId::RAIN_SHOT,        CardId::REPEAT_SHOT,      CardId::RHYTHM_STRIKE,    CardId::SKY_SHOT,
    CardId::SORROWFUL_STRIKE, CardId::TIMBER,           CardId::TRICK_SHOT,       CardId::TWIN_SHOT,
    CardId::WAH_BLAST,        CardId::WAH_CHO,          CardId::WAH_CHO_KI,       CardId::WAH_HAMMER,
    CardId::WAH_KI,           CardId::WAH_SYMPHONY,     CardId::WAH_SWEEP,        CardId::WAH_TOUCH,
};
static constexpr int kNumFoolAttacks = static_cast<int>(sizeof(kFoolAttackCards) / sizeof(kFoolAttackCards[0]));

// Generatable in-combat Fool Powers (17 cards: 8 Uncommon + 9 Rare; excludes Ancient LostLute!)
static constexpr CardId kFoolPowerCards[] = {
    CardId::ALL_IS_WELL,      CardId::ARCHERY,          CardId::ECSTASY,          CardId::ENNUI,
    CardId::EXPLOSIVE_ARROWS, CardId::HIDDEN_ROOTS,     CardId::HONING,           CardId::LULLABY,
    CardId::MOTIF,            CardId::MYTHIC_FORM,      CardId::QUIVER,           CardId::SERRATED_ARROWS,
    CardId::SIMPLETON,        CardId::SONG_PATH,        CardId::TUNE,             CardId::VIOLENT_CHORD,
    CardId::YAH,
};
static constexpr int kNumFoolPowers = static_cast<int>(sizeof(kFoolPowerCards) / sizeof(kFoolPowerCards[0]));

// Generatable in-combat Fool Skills (31 cards: 8 Common + 14 Uncommon + 9 Rare; excludes Basic DefendFool!)
static constexpr CardId kFoolSkillCards[] = {
    CardId::BLOT_OUT_THE_SKY, CardId::BOUNCE,           CardId::BRACE,            CardId::BRIGHTEN_UP,
    CardId::CHO_BARBS,        CardId::CHO_CHORUS,       CardId::CHO_FIRM,         CardId::CHO_KI,
    CardId::CHO_LIMBS,        CardId::CHO_READY,        CardId::DEEP_STRETCH,     CardId::ENCORE,
    CardId::FLORESCENCE,      CardId::GROWTH,           CardId::HARMONIC_SHIELD,  CardId::JEST,
    CardId::KI_CHANT,         CardId::KI_REST,          CardId::KI_VERSE,         CardId::LOCKED_IN,
    CardId::NOCK,             CardId::OPTIMISM,         CardId::QUIETUS,          CardId::RECALL,
    CardId::RUMMAGE,          CardId::SHOW_OFF,         CardId::STEADY_CADENCE,   CardId::UPROOT,
    CardId::VITRIOL,          CardId::WHISTLING_ARROWS, CardId::WREST,
};
static constexpr int kNumFoolSkills = static_cast<int>(sizeof(kFoolSkillCards) / sizeof(kFoolSkillCards[0]));

// Generatable Fool card helper (80 cards: 33 Attacks + 17 Powers + 30 Skills)
static constexpr int kNumFoolGeneratable = kNumFoolAttacks + kNumFoolPowers + kNumFoolSkills;
inline CardId get_fool_generatable_card(int idx) noexcept {
    if (idx < kNumFoolAttacks) return kFoolAttackCards[idx];
    idx -= kNumFoolAttacks;
    if (idx < kNumFoolPowers) return kFoolPowerCards[idx];
    idx -= kNumFoolPowers;
    return kFoolSkillCards[idx % kNumFoolSkills];
}

// Generatable Shoot cards (10 cards, for BlotOutTheSky — excludes Basic FoolishShot & Ancient DivineShot)
static constexpr CardId kFoolGenShootCards[10] = {
    CardId::BLOSSOM_SHOT, CardId::HEAVY_SHOT,   CardId::HOBBLING_SHOT, CardId::MELODIC_SHOT, CardId::QUICK_SHOT,
    CardId::RAIN_SHOT,    CardId::REPEAT_SHOT,  CardId::SKY_SHOT,      CardId::TRICK_SHOT,   CardId::TWIN_SHOT,
};
static constexpr int kNumFoolGenShoot = 10;

// Generatable Melody pools (Ocarina: 19 cards; BottledSong: 8 Wah / 8 Cho / 8 Ki)
static constexpr CardId kFoolWahCards[8] = {
    CardId::WAH_BLAST, CardId::WAH_CHO, CardId::WAH_CHO_KI, CardId::WAH_HAMMER,
    CardId::WAH_KI,    CardId::WAH_SYMPHONY, CardId::WAH_SWEEP, CardId::WAH_TOUCH,
};
static constexpr int kNumFoolWah = 8;

static constexpr CardId kFoolChoCards[8] = {
    CardId::CHO_BARBS, CardId::CHO_CHORUS, CardId::CHO_FIRM, CardId::CHO_KI,
    CardId::CHO_LIMBS, CardId::CHO_READY,  CardId::WAH_CHO,  CardId::WAH_CHO_KI,
};
static constexpr int kNumFoolCho = 8;

static constexpr CardId kFoolKiCards[8] = {
    CardId::CHO_KI,   CardId::KI_CHANT, CardId::KI_HOP, CardId::KI_REST,
    CardId::KI_VERSE, CardId::KI_WHIP,  CardId::WAH_CHO_KI, CardId::WAH_KI,
};
static constexpr int kNumFoolKi = 8;

static constexpr CardId kFoolMelodyCards[19] = {
    CardId::CHO_BARBS, CardId::CHO_CHORUS, CardId::CHO_FIRM,  CardId::CHO_KI,    CardId::CHO_LIMBS,
    CardId::CHO_READY, CardId::KI_CHANT,   CardId::KI_HOP,    CardId::KI_REST,   CardId::KI_VERSE,
    CardId::KI_WHIP,   CardId::WAH_BLAST,  CardId::WAH_CHO,   CardId::WAH_CHO_KI,CardId::WAH_HAMMER,
    CardId::WAH_KI,    CardId::WAH_SYMPHONY, CardId::WAH_SWEEP, CardId::WAH_TOUCH,
};
static constexpr int kNumFoolMelody = 19;

// 0-cost non-X generatable Fool cards (15 cards, for Jackpot generation — STS2 v0.115.0)
static constexpr CardId kFoolZeroCostCards[15] = {
    CardId::ENCORE,           CardId::LOCKED_IN,        CardId::MOURNING_BLOW,    CardId::NOCK,
    CardId::QUICK_SHOT,       CardId::RECALL,           CardId::RHYTHM_STRIKE,    CardId::SHOW_OFF,
    CardId::STEADY_CADENCE,   CardId::UPROOT,           CardId::VIOLENT_CHORD,    CardId::VITRIOL,
    CardId::WAH_CHO,          CardId::WHISTLING_ARROWS, CardId::WREST,
};
static constexpr int kNumFoolZeroCost = 15;

// Draftable Fool cards by rarity (20 Common, 35 Uncommon, 25 Rare)
static constexpr CardId kDraftFoolCommon[20] = {
    CardId::ARROW_STAB,    CardId::BOW_SMACK,        CardId::CHO_BARBS,     CardId::CHO_FIRM,
    CardId::CHO_READY,     CardId::DEEP_STRETCH,     CardId::JEST,          CardId::KI_CHANT,
    CardId::KI_HOP,        CardId::KI_WHIP,          CardId::MOURNING_BLOW, CardId::NOCK,
    CardId::QUICK_SHOT,    CardId::RAIN_SHOT,        CardId::RECALL,        CardId::SORROWFUL_STRIKE,
    CardId::TWIN_SHOT,     CardId::WAH_HAMMER,       CardId::WAH_SWEEP,     CardId::WAH_TOUCH,
};
static constexpr int kNum_kDraftFoolCommon = 20;

static constexpr CardId kDraftFoolUncommon[35] = {
    CardId::ALL_IS_WELL,      CardId::ANGUISH,          CardId::BLOSSOM_SHOT,     CardId::BLOT_OUT_THE_SKY,
    CardId::BRACE,            CardId::CHO_KI,           CardId::CHO_LIMBS,        CardId::DISLIKE_YOU,
    CardId::EPIC_RETRIEVAL,   CardId::EXPLOSIVE_ARROWS, CardId::GROWTH,           CardId::HARMONIC_SHIELD,
    CardId::HEAVY_SHOT,       CardId::HIDDEN_ROOTS,     CardId::HOBBLING_SHOT,    CardId::KI_REST,
    CardId::LOCKED_IN,        CardId::PUNCH_OF_JOY,     CardId::QUIVER,           CardId::RHYTHM_STRIKE,
    CardId::RUMMAGE,          CardId::SERRATED_ARROWS,  CardId::SONG_PATH,        CardId::STEADY_CADENCE,
    CardId::TIMBER,           CardId::TRICK_SHOT,       CardId::TUNE,             CardId::UPROOT,
    CardId::VIOLENT_CHORD,    CardId::VITRIOL,          CardId::WAH_BLAST,        CardId::WAH_CHO,
    CardId::WAH_KI,           CardId::WHISTLING_ARROWS, CardId::WREST,
};
static constexpr int kNum_kDraftFoolUncommon = 35;

static constexpr CardId kDraftFoolRare[25] = {
    CardId::ARCHERY,          CardId::BOUNCE,           CardId::BRIGHTEN_UP,      CardId::CHO_CHORUS,
    CardId::CODA,             CardId::ECSTASY,          CardId::ENCORE,           CardId::ENNUI,
    CardId::FLORESCENCE,      CardId::HONING,           CardId::KI_VERSE,         CardId::LULLABY,
    CardId::MELODIC_SHOT,     CardId::MOTIF,            CardId::MYTHIC_FORM,      CardId::NAIL,
    CardId::OPTIMISM,         CardId::QUIETUS,          CardId::REPEAT_SHOT,      CardId::SHOW_OFF,
    CardId::SIMPLETON,        CardId::SKY_SHOT,         CardId::WAH_CHO_KI,       CardId::WAH_SYMPHONY,
    CardId::YAH,
};
static constexpr int kNum_kDraftFoolRare = 25;

// Shop & typed draft pools for Fool (exact STS2 v0.114.0 rarity x type splits)
static constexpr CardId kFoolAtkCommon[12] = {
    CardId::ARROW_STAB,       CardId::BOW_SMACK,        CardId::KI_HOP,           CardId::KI_WHIP,
    CardId::MOURNING_BLOW,    CardId::QUICK_SHOT,       CardId::RAIN_SHOT,        CardId::SORROWFUL_STRIKE,
    CardId::TWIN_SHOT,        CardId::WAH_HAMMER,       CardId::WAH_SWEEP,        CardId::WAH_TOUCH,
};
static constexpr int kNum_kFoolAtkCommon = 12;

static constexpr CardId kFoolAtkUncommon[13] = {
    CardId::ANGUISH,          CardId::BLOSSOM_SHOT,     CardId::DISLIKE_YOU,      CardId::EPIC_RETRIEVAL,
    CardId::HEAVY_SHOT,       CardId::HOBBLING_SHOT,    CardId::PUNCH_OF_JOY,     CardId::RHYTHM_STRIKE,
    CardId::TIMBER,           CardId::TRICK_SHOT,       CardId::WAH_BLAST,        CardId::WAH_CHO,
    CardId::WAH_KI,
};
static constexpr int kNum_kFoolAtkUncommon = 13;

static constexpr CardId kFoolAtkRare[7] = {
    CardId::CODA,             CardId::MELODIC_SHOT,     CardId::NAIL,             CardId::REPEAT_SHOT,
    CardId::SKY_SHOT,         CardId::WAH_CHO_KI,       CardId::WAH_SYMPHONY,
};
static constexpr int kNum_kFoolAtkRare = 7;

static constexpr CardId kFoolSklCommon[8] = {
    CardId::CHO_BARBS,        CardId::CHO_FIRM,         CardId::CHO_READY,        CardId::DEEP_STRETCH,
    CardId::JEST,             CardId::KI_CHANT,         CardId::NOCK,             CardId::RECALL,
};
static constexpr int kNum_kFoolSklCommon = 8;

static constexpr CardId kFoolSklUncommon[14] = {
    CardId::BLOT_OUT_THE_SKY, CardId::BRACE,            CardId::CHO_KI,           CardId::CHO_LIMBS,
    CardId::GROWTH,           CardId::HARMONIC_SHIELD,  CardId::KI_REST,          CardId::LOCKED_IN,
    CardId::RUMMAGE,          CardId::STEADY_CADENCE,   CardId::UPROOT,           CardId::VITRIOL,
    CardId::WHISTLING_ARROWS, CardId::WREST,
};
static constexpr int kNum_kFoolSklUncommon = 14;

static constexpr CardId kFoolSklRare[9] = {
    CardId::BOUNCE,           CardId::BRIGHTEN_UP,      CardId::CHO_CHORUS,       CardId::ENCORE,
    CardId::FLORESCENCE,      CardId::KI_VERSE,         CardId::OPTIMISM,         CardId::QUIETUS,
    CardId::SHOW_OFF,
};
static constexpr int kNum_kFoolSklRare = 9;

static constexpr CardId kFoolPwrUncommon[8] = {
    CardId::ALL_IS_WELL,      CardId::EXPLOSIVE_ARROWS, CardId::HIDDEN_ROOTS,     CardId::QUIVER,
    CardId::SERRATED_ARROWS,  CardId::SONG_PATH,        CardId::TUNE,             CardId::VIOLENT_CHORD,
};
static constexpr int kNum_kFoolPwrUncommon = 8;

static constexpr CardId kFoolPwrRare[9] = {
    CardId::ARCHERY,          CardId::ECSTASY,          CardId::ENNUI,            CardId::HONING,
    CardId::LULLABY,          CardId::MOTIF,            CardId::MYTHIC_FORM,      CardId::SIMPLETON,
    CardId::YAH,
};
static constexpr int kNum_kFoolPwrRare = 9;

// Fool-specific potion pools (replace class potions with PrecisionPotion / BottledSong / CrystallineEuphoria)
static constexpr PotionId kFoolPotionPoolCommon[16] = {
    PotionId::PRECISION_POTION, PotionId::FIRE_POTION, PotionId::BLOCK_POTION, PotionId::ENERGY_POTION,
    PotionId::STRENGTH_POTION, PotionId::DEXTERITY_POTION, PotionId::FLEX_POTION, PotionId::SPEED_POTION,
    PotionId::SWIFT_POTION, PotionId::WEAK_POTION, PotionId::VULNERABLE_POTION, PotionId::EXPLOSIVE_AMPOULE,
    PotionId::ATTACK_POTION, PotionId::SKILL_POTION, PotionId::POWER_POTION, PotionId::COLORLESS_POTION,
};
static constexpr int kNum_kFoolPotionPoolCommon = 16;

static constexpr PotionId kFoolPotionPoolUncommon[16] = {
    PotionId::BLESSING_OF_THE_FORGE, PotionId::LIQUID_BRONZE, PotionId::HEART_OF_IRON, PotionId::REGEN_POTION,
    PotionId::FORTIFIER, PotionId::DUPLICATOR, PotionId::FYSH_OIL, PotionId::CURE_ALL,
    PotionId::CLARITY, PotionId::POTION_OF_BINDING, PotionId::POWDERED_DEMISE, PotionId::RADIANT_TINCTURE,
    PotionId::STABLE_SERUM, PotionId::BOTTLED_SONG, PotionId::GAMBLERS_BREW, PotionId::TOUCH_OF_INSANITY,
};
static constexpr int kNum_kFoolPotionPoolUncommon = 16;

static constexpr PotionId kFoolPotionPoolRare[16] = {
    PotionId::CRYSTALLINE_EUPHORIA, PotionId::SHACKLING_POTION, PotionId::GIGANTIFICATION_POTION, PotionId::LUCKY_TONIC,
    PotionId::MAZALETHS_GIFT, PotionId::SHIP_IN_A_BOTTLE, PotionId::BEETLE_JUICE, PotionId::FAIRY_IN_A_BOTTLE,
    PotionId::FRUIT_JUICE, PotionId::SNECKO_OIL, PotionId::DISTILLED_CHAOS, PotionId::BOTTLED_POTENTIAL,
    PotionId::OROBIC_ACID, PotionId::ENTROPIC_BREW, PotionId::LIQUID_MEMORIES, PotionId::DROPLET_OF_PRECOGNITION,
};
static constexpr int kNum_kFoolPotionPoolRare = 16;

inline bool is_fool_rare_card(CardId id) noexcept {
    switch (id) {
        case CardId::ARCHERY: case CardId::BOUNCE: case CardId::BRIGHTEN_UP: case CardId::CHO_CHORUS:
        case CardId::CODA: case CardId::ECSTASY: case CardId::ENCORE: case CardId::ENNUI:
        case CardId::FLORESCENCE: case CardId::HONING: case CardId::KI_VERSE: case CardId::LULLABY:
        case CardId::MELODIC_SHOT: case CardId::MOTIF: case CardId::MYTHIC_FORM: case CardId::NAIL:
        case CardId::OPTIMISM: case CardId::QUIETUS: case CardId::REPEAT_SHOT: case CardId::SHOW_OFF:
        case CardId::SIMPLETON: case CardId::SKY_SHOT: case CardId::WAH_CHO_KI: case CardId::WAH_SYMPHONY:
        case CardId::YAH:
            return true;
        default:
            return false;
    }
}

inline bool is_fool_uncommon_card(CardId id) noexcept {
    switch (id) {
        case CardId::ALL_IS_WELL: case CardId::ANGUISH: case CardId::BLOSSOM_SHOT: case CardId::BLOT_OUT_THE_SKY:
        case CardId::BRACE: case CardId::CHO_KI: case CardId::CHO_LIMBS: case CardId::DISLIKE_YOU:
        case CardId::EPIC_RETRIEVAL: case CardId::EXPLOSIVE_ARROWS: case CardId::GROWTH: case CardId::HARMONIC_SHIELD:
        case CardId::HEAVY_SHOT: case CardId::HIDDEN_ROOTS: case CardId::HOBBLING_SHOT: case CardId::KI_REST:
        case CardId::LOCKED_IN: case CardId::PUNCH_OF_JOY: case CardId::QUIVER: case CardId::RHYTHM_STRIKE:
        case CardId::RUMMAGE: case CardId::SERRATED_ARROWS: case CardId::SONG_PATH: case CardId::STEADY_CADENCE:
        case CardId::TIMBER: case CardId::TRICK_SHOT: case CardId::TUNE: case CardId::UPROOT:
        case CardId::VIOLENT_CHORD: case CardId::VITRIOL: case CardId::WAH_BLAST: case CardId::WAH_CHO:
        case CardId::WAH_KI: case CardId::WHISTLING_ARROWS: case CardId::WREST:
            return true;
        default:
            return false;
    }
}

inline bool is_fool_class_relic(RelicId id) noexcept {
    switch (id) {
        case RelicId::SONG_BOW:
        case RelicId::STORYTELLER:
        case RelicId::EXERCISE_MAT:
        case RelicId::OCARINA:
        case RelicId::WHITTLING_KNIFE:
        case RelicId::CONDUCTORS_BATON:
        case RelicId::FERTILIZER:
        case RelicId::TWINE:
        case RelicId::BIZARRE_LAMP:
            return true;
        default:
            return false;
    }
}

// Companion Fool Relic Catalog (catalog indices 273..281, preserving Ironclad/Shared 0..263 & Silent 264..272 untouched!)
static constexpr uint16_t kFoolRelicCatBase = 273;
static constexpr uint16_t kNumFoolRelics    = 9;
static constexpr uint16_t kCatIdx_SONG_BOW         = 273;
static constexpr uint16_t kCatIdx_STORYTELLER      = 274;
static constexpr uint16_t kCatIdx_EXERCISE_MAT     = 275;
static constexpr uint16_t kCatIdx_OCARINA          = 276;
static constexpr uint16_t kCatIdx_WHITTLING_KNIFE  = 277;
static constexpr uint16_t kCatIdx_CONDUCTORS_BATON = 278;
static constexpr uint16_t kCatIdx_FERTILIZER       = 279;
static constexpr uint16_t kCatIdx_TWINE            = 280;
static constexpr uint16_t kCatIdx_BIZARRE_LAMP     = 281;

struct FoolRelicCatalogEntry {
    RelicId  id;
    uint8_t  rarity;           // 1=Starter,2=Common,3=Uncommon,4=Rare,5=Shop
    uint8_t  allowed_in_shops;
    uint16_t fool_flag;        // FoolRelicFlags bit
};

static constexpr FoolRelicCatalogEntry kFoolRelicCatalog[kNumFoolRelics] = {
    {RelicId::SONG_BOW,         1, 0, FRF_SONG_BOW},         // 273
    {RelicId::STORYTELLER,      1, 0, FRF_STORYTELLER},      // 274
    {RelicId::EXERCISE_MAT,     2, 1, FRF_EXERCISE_MAT},     // 275
    {RelicId::OCARINA,          3, 1, FRF_OCARINA},          // 276
    {RelicId::WHITTLING_KNIFE,  3, 1, FRF_WHITTLING_KNIFE},  // 277
    {RelicId::CONDUCTORS_BATON, 4, 1, FRF_CONDUCTORS_BATON}, // 278
    {RelicId::FERTILIZER,       4, 1, FRF_FERTILIZER},       // 279
    {RelicId::TWINE,            4, 1, FRF_TWINE},            // 280
    {RelicId::BIZARRE_LAMP,     5, 1, FRF_BIZARRE_LAMP},     // 281
};

inline uint16_t fool_relic_flag_for_id(RelicId id) noexcept {
    switch (id) {
        case RelicId::SONG_BOW:         return FRF_SONG_BOW;
        case RelicId::STORYTELLER:      return FRF_STORYTELLER;
        case RelicId::EXERCISE_MAT:     return FRF_EXERCISE_MAT;
        case RelicId::OCARINA:          return FRF_OCARINA;
        case RelicId::WHITTLING_KNIFE:  return FRF_WHITTLING_KNIFE;
        case RelicId::CONDUCTORS_BATON: return FRF_CONDUCTORS_BATON;
        case RelicId::FERTILIZER:       return FRF_FERTILIZER;
        case RelicId::TWINE:            return FRF_TWINE;
        case RelicId::BIZARRE_LAMP:     return FRF_BIZARRE_LAMP;
        default:                        return FRF_NONE;
    }
}

} // namespace sts2
