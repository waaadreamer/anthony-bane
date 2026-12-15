#pragma once
#include <cstdint>
#include "sts2/core/generated_ids.hpp"
#include "sts2/core/state.hpp"

namespace sts2 {

// ============================================================================
// Complete STS2 v0.115.0 MultiplayerOnly Card Pools (Exact 43 cards from CIL)
//   Colorless:   12 (8 Uncommon, 4 Rare)
//   Ironclad:     5 (3 Uncommon, 2 Rare)
//   Silent:       5 (3 Uncommon, 2 Rare)
//   Defect:       5 (3 Uncommon, 2 Rare)
//   Necrobinder:  5 (3 Uncommon, 2 Rare)
//   Regent:       5 (3 Uncommon, 2 Rare)
//   Fool:         6 (3 Uncommon, 3 Rare)
//   Total:       43 (26 Uncommon, 17 Rare; 0 Common, 0 Basic, 0 Ancient)
// ============================================================================

static constexpr CardId kMpColorlessUncommon[8] = {
    CardId::BELIEVE_IN_YOU, CardId::COORDINATE, CardId::GANG_UP, CardId::HUDDLE_UP,
    CardId::INTERCEPT,      CardId::LIFT,       CardId::TAG_TEAM, CardId::THE_BALL,
};
static constexpr CardId kMpColorlessRare[4] = {
    CardId::BEACON_OF_HOPE, CardId::KNOCKDOWN, CardId::MIMIC, CardId::RALLY,
};
static constexpr CardId kMpColorlessAll[12] = {
    CardId::BEACON_OF_HOPE, CardId::BELIEVE_IN_YOU, CardId::COORDINATE, CardId::GANG_UP,
    CardId::HUDDLE_UP,      CardId::INTERCEPT,      CardId::KNOCKDOWN,  CardId::LIFT,
    CardId::MIMIC,          CardId::RALLY,          CardId::TAG_TEAM,   CardId::THE_BALL,
};

static constexpr CardId kMpIroncladUncommon[3] = {
    CardId::BLAZE, CardId::DEMONIC_SHIELD, CardId::OUTRAGE,
};
static constexpr CardId kMpIroncladRare[2] = {
    CardId::MIDNIGHT, CardId::TANK,
};

static constexpr CardId kMpSilentUncommon[3] = {
    CardId::BLADE_SYMPHONY, CardId::CONCOCT, CardId::FADE,
};
static constexpr CardId kMpSilentRare[2] = {
    CardId::FLANKING, CardId::SNEAKY,
};

static constexpr CardId kMpDefectUncommon[3] = {
    CardId::ENERGY_SURGE, CardId::HIBERNATE, CardId::IGNITION,
};
static constexpr CardId kMpDefectRare[2] = {
    CardId::IMITATION_LEARNING, CardId::ONE_FOR_ALL,
};

static constexpr CardId kMpNecroUncommon[3] = {
    CardId::LEGION_OF_BONE, CardId::SOULBOUND, CardId::UNDERWORLD,
};
static constexpr CardId kMpNecroRare[2] = {
    CardId::CACOPHONY, CardId::GLIMPSE_BEYOND,
};

static constexpr CardId kMpRegentUncommon[3] = {
    CardId::CONSTELLATION, CardId::LARGESSE, CardId::PLOT,
};
static constexpr CardId kMpRegentRare[2] = {
    CardId::HAMMER_TIME, CardId::TUTOR,
};

static constexpr CardId kMpFoolUncommon[3] = {
    CardId::COMPOST, CardId::ENRAPTURE, CardId::YOGA,
};
static constexpr CardId kMpFoolRare[3] = {
    CardId::COVERING_FIRE, CardId::ENSEMBLE, CardId::SELF_DEPRECATE,
};

inline void get_mp_class_cards_by_rarity(
    uint8_t character,
    uint8_t rarity, // 3=Uncommon, 4=Rare
    const CardId*& out_ptr,
    int& out_n) noexcept
{
    out_ptr = nullptr;
    out_n = 0;
    if (rarity == 3) {
        switch (character) {
            case CHAR_IRONCLAD:    out_ptr = kMpIroncladUncommon; out_n = 3; return;
            case CHAR_SILENT:      out_ptr = kMpSilentUncommon;   out_n = 3; return;
            case CHAR_FOOL:        out_ptr = kMpFoolUncommon;     out_n = 3; return;
            case CHAR_NECROBINDER: out_ptr = kMpNecroUncommon;    out_n = 3; return;
            case CHAR_REGENT:      out_ptr = kMpRegentUncommon;   out_n = 3; return;
            case CHAR_DEFECT:      out_ptr = kMpDefectUncommon;   out_n = 3; return;
            default: return;
        }
    } else if (rarity == 4) {
        switch (character) {
            case CHAR_IRONCLAD:    out_ptr = kMpIroncladRare; out_n = 2; return;
            case CHAR_SILENT:      out_ptr = kMpSilentRare;   out_n = 2; return;
            case CHAR_FOOL:        out_ptr = kMpFoolRare;     out_n = 3; return;
            case CHAR_NECROBINDER: out_ptr = kMpNecroRare;    out_n = 2; return;
            case CHAR_REGENT:      out_ptr = kMpRegentRare;   out_n = 2; return;
            case CHAR_DEFECT:      out_ptr = kMpDefectRare;   out_n = 2; return;
            default: return;
        }
    }
}

inline constexpr bool is_mp_only_card(CardId id) noexcept {
    switch (id) {
        // 12 Colorless
        case CardId::BEACON_OF_HOPE:
        case CardId::BELIEVE_IN_YOU:
        case CardId::COORDINATE:
        case CardId::GANG_UP:
        case CardId::HUDDLE_UP:
        case CardId::INTERCEPT:
        case CardId::KNOCKDOWN:
        case CardId::LIFT:
        case CardId::MIMIC:
        case CardId::RALLY:
        case CardId::TAG_TEAM:
        case CardId::THE_BALL:
        // 5 Ironclad
        case CardId::BLAZE:
        case CardId::DEMONIC_SHIELD:
        case CardId::MIDNIGHT:
        case CardId::OUTRAGE:
        case CardId::TANK:
        // 5 Silent
        case CardId::BLADE_SYMPHONY:
        case CardId::CONCOCT:
        case CardId::FADE:
        case CardId::FLANKING:
        case CardId::SNEAKY:
        // 5 Defect
        case CardId::ENERGY_SURGE:
        case CardId::HIBERNATE:
        case CardId::IGNITION:
        case CardId::IMITATION_LEARNING:
        case CardId::ONE_FOR_ALL:
        // 5 Necrobinder
        case CardId::CACOPHONY:
        case CardId::GLIMPSE_BEYOND:
        case CardId::LEGION_OF_BONE:
        case CardId::SOULBOUND:
        case CardId::UNDERWORLD:
        // 5 Regent
        case CardId::CONSTELLATION:
        case CardId::HAMMER_TIME:
        case CardId::LARGESSE:
        case CardId::PLOT:
        case CardId::TUTOR:
        // 6 Fool
        case CardId::COMPOST:
        case CardId::COVERING_FIRE:
        case CardId::ENRAPTURE:
        case CardId::ENSEMBLE:
        case CardId::SELF_DEPRECATE:
        case CardId::YOGA:
            return true;
        default:
            return false;
    }
}

inline constexpr bool is_mp_rare_card(CardId id) noexcept {
    switch (id) {
        case CardId::BEACON_OF_HOPE:
        case CardId::KNOCKDOWN:
        case CardId::MIMIC:
        case CardId::RALLY:
        case CardId::MIDNIGHT:
        case CardId::TANK:
        case CardId::FLANKING:
        case CardId::SNEAKY:
        case CardId::IMITATION_LEARNING:
        case CardId::ONE_FOR_ALL:
        case CardId::CACOPHONY:
        case CardId::GLIMPSE_BEYOND:
        case CardId::HAMMER_TIME:
        case CardId::TUTOR:
        case CardId::COVERING_FIRE:
        case CardId::ENSEMBLE:
        case CardId::SELF_DEPRECATE:
            return true;
        default:
            return false;
    }
}

// Helper: does PotionId have TargetType.AnyPlayer (54 of 68 potions in v0.115.0)?
// Excludes AnyEnemy (9), AllEnemies (3), Self-only (FairyInABottle), FoulPotion, NONE.
inline constexpr bool is_potion_any_player(PotionId pid) noexcept {
    switch (pid) {
        case PotionId::NONE:
        // AnyEnemy (9)
        case PotionId::BEETLE_JUICE:
        case PotionId::DEPRECATED_POTION:
        case PotionId::FIRE_POTION:
        case PotionId::POISON_POTION:
        case PotionId::POTION_OF_DOOM:
        case PotionId::POTION_SHAPED_ROCK:
        case PotionId::POWDERED_DEMISE:
        case PotionId::VULNERABLE_POTION:
        case PotionId::WEAK_POTION:
        // AllEnemies (3)
        case PotionId::EXPLOSIVE_AMPOULE:
        case PotionId::POTION_OF_BINDING:
        case PotionId::SHACKLING_POTION:
        // Self-only (1) & Dynamic (1)
        case PotionId::FAIRY_IN_A_BOTTLE:
        case PotionId::FOUL_POTION:
            return false;
        default:
            return true;
    }
}

} // namespace sts2
