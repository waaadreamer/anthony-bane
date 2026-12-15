#pragma once
#include <array>
#include <cstdint>
#include "sts2/core/generated_ids.hpp"
#include "sts2/core/state.hpp"
#include "sts2/sim/cards_silent.hpp"
#include "sts2/sim/cards_fool.hpp"
#include "sts2/sim/cards_necrobinder.hpp"
#include "sts2/sim/cards_regent.hpp"
#include "sts2/sim/cards_defect.hpp"
#include "sts2/sim/cards_mp.hpp"

namespace sts2 {

// Complete Singleplayer Ironclad card pool (85 cards from STS2 v0.114.0, excluding the 5 MultiplayerOnly cards:
// BLAZE, DEMONIC_SHIELD, MIDNIGHT, OUTRAGE, TANK)
static constexpr CardId kAllIroncladCards[] = {
    CardId::AGGRESSION,       CardId::ANGER,            CardId::ARMAMENTS,       CardId::ASHEN_STRIKE,
    CardId::BARRICADE,        CardId::BASH,             CardId::BATTLE_TRANCE,   CardId::BLOODLETTING,
    CardId::BLOOD_WALL,       CardId::BLUDGEON,         CardId::BODY_SLAM,       CardId::BRAND,
    CardId::BREAK_ID,            CardId::BREAKTHROUGH,     CardId::BULLY,           CardId::BURNING_PACT,
    CardId::CASCADE,          CardId::CINDER,           CardId::COLOSSUS,        CardId::CONFLAGRATION,
    CardId::CORRUPTION,       CardId::CRIMSON_MANTLE,   CardId::CRUELTY,         CardId::DARK_EMBRACE,
    CardId::DEFEND_IRONCLAD,  CardId::DEMON_FORM,       CardId::DISMANTLE,       CardId::DOMINATE,
    CardId::DRUM_OF_BATTLE,   CardId::EVIL_EYE,         CardId::EXPECT_A_FIGHT,  CardId::FEED,
    CardId::FEEL_NO_PAIN,     CardId::FIEND_FIRE,       CardId::FIGHT_ME,        CardId::FLAME_BARRIER,
    CardId::FORGOTTEN_RITUAL, CardId::HAVOC,            CardId::HEADBUTT,        CardId::HELLRAISER,
    CardId::HEMOKINESIS,      CardId::HOWL_FROM_BEYOND, CardId::IMPERVIOUS,      CardId::INFERNAL_BLADE,
    CardId::INFERNO,          CardId::INFLAME,          CardId::IRON_WAVE,       CardId::JUGGERNAUT,
    CardId::JUGGLING,         CardId::MANGLE,           CardId::MOLTEN_FIST,     CardId::NOT_YET,
    CardId::OFFERING,         CardId::ONE_TWO_PUNCH,    CardId::PACTS_END,       CardId::PERFECTED_STRIKE,
    CardId::PILLAGE,          CardId::POMMEL_STRIKE,    CardId::PRIMAL_FORCE,    CardId::PYRE,
    CardId::RAGE,             CardId::RAMPAGE,          CardId::RUPTURE,         CardId::SECOND_WIND,
    CardId::SETUP_STRIKE,     CardId::SHRUG_IT_OFF,     CardId::SPITE,           CardId::STAMPEDE,
    CardId::STOKE,            CardId::STOMP,            CardId::STONE_ARMOR,     CardId::STRIKE_IRONCLAD,
    CardId::SWORD_BOOMERANG,  CardId::TAUNT,            CardId::TEAR_ASUNDER,    CardId::THRASH,
    CardId::THUNDERCLAP,      CardId::TREMBLE,          CardId::TRUE_GRIT,       CardId::TWIN_STRIKE,
    CardId::UNMOVABLE,        CardId::UNRELENTING,      CardId::UPPERCUT,        CardId::VICIOUS,
    CardId::WHIRLWIND,
};
static constexpr int kNumIroncladCards = static_cast<int>(sizeof(kAllIroncladCards) / sizeof(kAllIroncladCards[0]));

// Attack-only draftable/generatable Ironclad cards (33 cards; excludes Basic Strike/Bash, Ancient Break, & Feed!)
static constexpr CardId kIroncladAttackCards[] = {
    CardId::ANGER, CardId::ASHEN_STRIKE, CardId::BLUDGEON, CardId::BODY_SLAM,
    CardId::BREAKTHROUGH, CardId::BULLY, CardId::CINDER, CardId::CONFLAGRATION,
    CardId::DISMANTLE, CardId::FIEND_FIRE, CardId::FIGHT_ME, CardId::HEADBUTT, CardId::HEMOKINESIS,
    CardId::HOWL_FROM_BEYOND, CardId::IRON_WAVE, CardId::MANGLE, CardId::MOLTEN_FIST, CardId::PACTS_END,
    CardId::PERFECTED_STRIKE, CardId::PILLAGE, CardId::POMMEL_STRIKE, CardId::RAMPAGE, CardId::SETUP_STRIKE,
    CardId::SPITE, CardId::STOMP, CardId::SWORD_BOOMERANG, CardId::TEAR_ASUNDER,
    CardId::THRASH, CardId::THUNDERCLAP, CardId::TWIN_STRIKE, CardId::UNRELENTING, CardId::UPPERCUT,
    CardId::WHIRLWIND,
};
static constexpr int kNumIroncladAttacks = static_cast<int>(sizeof(kIroncladAttackCards) / sizeof(kIroncladAttackCards[0]));

// Power-only draftable/generatable Ironclad cards (18 cards; excludes Ancient Corruption!)
static constexpr CardId kIroncladPowerCards[] = {
    CardId::AGGRESSION, CardId::BARRICADE, CardId::CRIMSON_MANTLE,
    CardId::CRUELTY, CardId::DARK_EMBRACE, CardId::DEMON_FORM, CardId::FEEL_NO_PAIN,
    CardId::HELLRAISER, CardId::INFERNO, CardId::INFLAME, CardId::JUGGERNAUT,
    CardId::JUGGLING, CardId::PYRE, CardId::RUPTURE, CardId::STAMPEDE,
    CardId::STONE_ARMOR, CardId::UNMOVABLE, CardId::VICIOUS,
};
static constexpr int kNumIroncladPowers = static_cast<int>(sizeof(kIroncladPowerCards) / sizeof(kIroncladPowerCards[0]));

// Skill-only Ironclad cards (27 generatable skills, excluding NotYet, for Distraction)
static constexpr CardId kIroncladSkillCards[] = {
    CardId::ARMAMENTS, CardId::BATTLE_TRANCE, CardId::BLOODLETTING, CardId::BLOOD_WALL,
    CardId::BRAND, CardId::BURNING_PACT, CardId::CASCADE, CardId::COLOSSUS,
    CardId::DOMINATE, CardId::DRUM_OF_BATTLE, CardId::EVIL_EYE, CardId::EXPECT_A_FIGHT,
    CardId::FLAME_BARRIER, CardId::FORGOTTEN_RITUAL, CardId::HAVOC, CardId::IMPERVIOUS,
    CardId::INFERNAL_BLADE, CardId::OFFERING, CardId::ONE_TWO_PUNCH, CardId::PRIMAL_FORCE,
    CardId::RAGE, CardId::SECOND_WIND, CardId::SHRUG_IT_OFF, CardId::STOKE,
    CardId::TAUNT, CardId::TREMBLE, CardId::TRUE_GRIT,
};
static constexpr int kNumIroncladSkills = static_cast<int>(sizeof(kIroncladSkillCards) / sizeof(kIroncladSkillCards[0]));

// Generatable Ironclad card helper (78 cards: 33 Attacks + 18 Powers + 27 Skills;
// strictly excludes Basic Strike/Defend/Bash, Ancient Break/Corruption, and CanBeGeneratedInCombat=false Feed/NotYet!)
static constexpr int kNumIroncladGeneratable = kNumIroncladAttacks + kNumIroncladPowers + kNumIroncladSkills;
inline CardId get_ironclad_generatable_card(int idx) noexcept {
    if (idx < kNumIroncladAttacks) return kIroncladAttackCards[idx];
    idx -= kNumIroncladAttacks;
    if (idx < kNumIroncladPowers) return kIroncladPowerCards[idx];
    idx -= kNumIroncladPowers;
    return kIroncladSkillCards[idx % kNumIroncladSkills];
}

// 0-cost non-X Ironclad cards (10 cards, for Jackpot generation)
static constexpr CardId kIroncladZeroCostCards[] = {
    CardId::ANGER, CardId::BATTLE_TRANCE, CardId::BLOODLETTING, CardId::BRAND,
    CardId::BULLY, CardId::OFFERING, CardId::PACTS_END, CardId::PRIMAL_FORCE,
    CardId::RAGE, CardId::SPITE,
};
static constexpr int kNumIroncladZeroCost = static_cast<int>(sizeof(kIroncladZeroCostCards) / sizeof(kIroncladZeroCostCards[0]));

// Common Ironclad cards (20 cards, for Hello World generation)
static constexpr CardId kIroncladCommonCards[] = {
    CardId::ANGER, CardId::ARMAMENTS, CardId::BLOOD_WALL, CardId::BODY_SLAM,
    CardId::BREAKTHROUGH, CardId::CINDER, CardId::HAVOC, CardId::HEADBUTT,
    CardId::IRON_WAVE, CardId::MOLTEN_FIST, CardId::PERFECTED_STRIKE, CardId::POMMEL_STRIKE,
    CardId::SETUP_STRIKE, CardId::SHRUG_IT_OFF, CardId::SWORD_BOOMERANG, CardId::TAUNT,
    CardId::THUNDERCLAP, CardId::TREMBLE, CardId::TRUE_GRIT, CardId::TWIN_STRIKE,
};
static constexpr int kNumIroncladCommon = static_cast<int>(sizeof(kIroncladCommonCards) / sizeof(kIroncladCommonCards[0]));

// Generatable Singleplayer Colorless cards (50 cards: includes JackOfAllTrades for Toolbox/ColorlessPotion;
// excludes Alchemize, HandOfGreed, HiddenGem, Splash; JackOfAllTrades itself excludes self at cast time!)
static constexpr CardId kColorlessGeneratableCards[] = {
    CardId::ANOINTED, CardId::AUTOMATION, CardId::BEAT_DOWN, CardId::BOLAS,
    CardId::CALAMITY, CardId::CATASTROPHE, CardId::DARK_SHACKLES, CardId::DISCOVERY,
    CardId::DRAMATIC_ENTRANCE, CardId::ENTROPY, CardId::EQUILIBRIUM, CardId::ETERNAL_ARMOR,
    CardId::FASTEN, CardId::FINESSE, CardId::FISTICUFFS, CardId::FLASH_OF_STEEL,
    CardId::GOLD_AXE, CardId::IMPATIENCE, CardId::JACK_OF_ALL_TRADES, CardId::JACKPOT,
    CardId::MASTER_OF_STRATEGY, CardId::MAYHEM, CardId::MIND_BLAST, CardId::MY_SHINIES,
    CardId::NOSTALGIA, CardId::OMNISLICE, CardId::PANACHE, CardId::PANIC_BUTTON,
    CardId::PREP_TIME, CardId::PRODUCTION, CardId::PROLONG, CardId::PROWESS,
    CardId::PURITY, CardId::REND, CardId::RESTLESSNESS, CardId::ROLLING_BOULDER,
    CardId::SALVO, CardId::SCRAWL, CardId::SECRET_TECHNIQUE, CardId::SECRET_WEAPON,
    CardId::SEEKER_STRIKE, CardId::SHOCKWAVE, CardId::STRATAGEM, CardId::THE_BOMB,
    CardId::THE_GAMBIT, CardId::THINKING_AHEAD, CardId::THRUMMING_HATCHET, CardId::ULTIMATE_DEFEND,
    CardId::ULTIMATE_STRIKE, CardId::VOLLEY,
};
static constexpr int kNumColorlessGeneratable = static_cast<int>(sizeof(kColorlessGeneratableCards) / sizeof(kColorlessGeneratableCards[0]));

// Playable Singleplayer Neutral card pool for Ironclad training/MCTS (86 cards:
// 53 SP Colorless + 11 Ironclad-playable Ancient + 22 Ironclad-playable Event; excludes MultiplayerOnly & cross-class Splash)
static constexpr CardId kAllNeutralCards[] = {
    // 53 Singleplayer Colorless (ColorlessCardPool.cs minus 12 MultiplayerOnly & cross-class Splash)
    CardId::ALCHEMIZE,         CardId::ANOINTED,          CardId::AUTOMATION,        CardId::BEAT_DOWN,
    CardId::BOLAS,             CardId::CALAMITY,          CardId::CATASTROPHE,       CardId::DARK_SHACKLES,
    CardId::DISCOVERY,         CardId::DRAMATIC_ENTRANCE, CardId::ENTROPY,           CardId::EQUILIBRIUM,
    CardId::ETERNAL_ARMOR,     CardId::FASTEN,            CardId::FINESSE,           CardId::FISTICUFFS,
    CardId::FLASH_OF_STEEL,    CardId::GOLD_AXE,          CardId::HAND_OF_GREED,     CardId::HIDDEN_GEM,
    CardId::IMPATIENCE,
    CardId::JACK_OF_ALL_TRADES,CardId::JACKPOT,           CardId::MASTER_OF_STRATEGY,CardId::MAYHEM,
    CardId::MIND_BLAST,        CardId::MY_SHINIES,        CardId::NOSTALGIA,         CardId::OMNISLICE,
    CardId::PANACHE,           CardId::PANIC_BUTTON,      CardId::PREP_TIME,         CardId::PRODUCTION,
    CardId::PROLONG,           CardId::PROWESS,           CardId::PURITY,            CardId::REND,
    CardId::RESTLESSNESS,      CardId::ROLLING_BOULDER,   CardId::SALVO,             CardId::SCRAWL,
    CardId::SECRET_TECHNIQUE,  CardId::SECRET_WEAPON,     CardId::SEEKER_STRIKE,     CardId::SHOCKWAVE,
    CardId::STRATAGEM,         CardId::THE_BOMB,          CardId::THE_GAMBIT,
    CardId::THINKING_AHEAD,    CardId::THRUMMING_HATCHET, CardId::ULTIMATE_DEFEND,   CardId::ULTIMATE_STRIKE,
    CardId::VOLLEY,
    // 11 Ironclad-playable Ancient cards
    CardId::ABUNDANCE,         CardId::APOTHEOSIS,        CardId::APPARITION,        CardId::BRIGHTEST_FLAME,
    CardId::MAUL,              CardId::NEOWS_FURY,        CardId::RELAX,             CardId::SUPPRESS,
    CardId::WHISTLE,           CardId::WISH,              CardId::WRAITH_FORM,
    // 22 Ironclad-playable Event cards
    CardId::BYRD_SWOOP,        CardId::CALTROPS,          CardId::CLASH,             CardId::DINGY_DAGGER,
    CardId::DISTRACTION,       CardId::DUAL_WIELD,        CardId::ENLIGHTENMENT,     CardId::ENTRENCH,
    CardId::EXTERMINATE,       CardId::FEEDING_FRENZY,    CardId::GOD_BYRD,          CardId::HELLO_WORLD,
    CardId::METAMORPHOSIS,     CardId::MIGHTY_SHIELD,     CardId::MIGHTY_WEAPON,     CardId::OUTMANEUVER,
    CardId::PECK,              CardId::REBOUND,           CardId::RIP_AND_TEAR,      CardId::SQUASH,
    CardId::STACK,             CardId::TORIC_TOUGHNESS,
};
static constexpr int kNumNeutralCards = static_cast<int>(sizeof(kAllNeutralCards) / sizeof(kAllNeutralCards[0]));

enum CardMetaFlags : uint32_t {
    CMF_NONE            = 0,
    CMF_EXHAUST         = 1u << 0,
    CMF_XCOST           = 1u << 1,
    CMF_STRIKE          = 1u << 2,
    CMF_UPG_COST1       = 1u << 3,  // Upgrade reduces cost by 1
    CMF_UPG_INNATE      = 1u << 4,  // Upgrade grants Innate
    CMF_ETHEREAL        = 1u << 5,  // Always Ethereal (unless CMF_UPG_NO_ETHEREAL when upgraded)
    CMF_INNATE          = 1u << 6,  // Always Innate
    CMF_RETAIN          = 1u << 7,  // Always Retain
    CMF_UPG_RETAIN      = 1u << 8,  // Upgrade grants Retain
    CMF_UPG_NO_EXHAUST  = 1u << 9,  // Upgrade removes Exhaust
    CMF_UPG_NO_ETHEREAL = 1u << 10, // Upgrade removes Ethereal
    CMF_DEFEND          = 1u << 11, // Defend tag (boosted by FastenPower)
    CMF_SLY             = 1u << 12, // Sly keyword (auto-plays free when discarded from hand)
    CMF_SHIV            = 1u << 13, // Shiv tag (boosted by Accuracy/PhantomBlades/FanOfKnives/HelicalDart)
    CMF_SHOOT           = 1u << 14, // Fool Shoot tag (fires arrow, FromArrow damage, Aim/Quietus/Honing/DislikeYou)
    CMF_WAH             = 1u << 15, // Fool Wah melody tag
    CMF_CHO             = 1u << 16, // Fool Cho melody tag
    CMF_KI              = 1u << 17, // Fool Ki melody tag
    CMF_OSTY_ATTACK     = 1u << 18, // Necrobinder OstyAttack tag (FromOsty damage, Squeeze count)
    CMF_UPG_COST2       = 1u << 19, // Upgrade reduces cost by 2 (BansheesCry 9 -> 7)
    CMF_ETERNAL         = 1u << 20, // Eternal keyword (cannot be removed/transformed from master deck)
    CMF_XSTAR           = 1u << 21, // Regent X-star cost (Stardust: spends all current Stars, ChemicalX +2)
    CMF_MINION          = 1u << 22, // Regent Minion tag (MinionStrike/MinionDiveBomb/MinionSacrifice; VitruvianMinion 2x)
};

struct CardMeta {
    int8_t     cost;
    CardType   type;
    TargetType target;
    uint32_t   meta_flags;
    int16_t    base_dmg;
    int16_t    upg_dmg;
    int16_t    base_blk;
    int16_t    upg_blk;
    int16_t    base_magic;
    int16_t    upg_magic;
    int8_t     star_cost = 0; // Canonical Star cost (0 = no Star cost; >0 = required Stars; Stardust uses CMF_XSTAR)
};

inline CardMeta get_card_meta(CardId id) noexcept {
    static constexpr auto kCardMetaTable = []() consteval {
        auto eval = [](CardId cid) constexpr noexcept -> CardMeta {
            switch (cid) {
        // Basic & Token & ALL STS2 Status / Curse Cards
        case CardId::STRIKE_IRONCLAD:  return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_STRIKE, 6, 9,   0, 0,   0, 0};
        case CardId::DEFEND_IRONCLAD:  return {1, CT_SKILL,  TT_SELF,      CMF_DEFEND, 0, 0,   5, 8,   0, 0};
        case CardId::BASH:             return {2, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,   8, 10,  0, 0,   2, 3};
        case CardId::GIANT_ROCK:       return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,  20, 24,  0, 0,   0, 0};
        case CardId::LUMINESCE:        return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST | CMF_RETAIN, 0, 0, 0, 0, 2, 3}; // +2/+3 Energy (Radiant Pearl token)
        case CardId::SLIMED:           return {1, CT_STATUS, TT_SELF,      CMF_EXHAUST,0, 0,   0, 0,   1, 1}; // Draw 1
        case CardId::BECKON:           return {1, CT_STATUS, TT_SELF,      CMF_NONE,   6, 6,   0, 0,   0, 0}; // EndTurn: lose 6 HP
        case CardId::FRANTIC_ESCAPE:   return {1, CT_STATUS, TT_SELF,      CMF_NONE,   0, 0,   0, 0,   1, 1}; // Sandpit +1, cost +1
        case CardId::TOXIC:            return {1, CT_STATUS, TT_SELF,      CMF_EXHAUST,5, 5,   0, 0,   0, 0}; // EndTurn: 5 dmg
        case CardId::DEBRIS:           return {1, CT_STATUS, TT_SELF,      CMF_EXHAUST,0, 0,   0, 0,   0, 0};
        case CardId::WOUND:            return {0, CT_STATUS, TT_NONE,      CMF_NONE,   0, 0,   0, 0,   0, 0};
        case CardId::DAZED:            return {0, CT_STATUS, TT_NONE,      CMF_ETHEREAL, 0, 0,   0, 0,   0, 0};
        case CardId::BURN:             return {0, CT_STATUS, TT_NONE,      CMF_NONE,     2, 4,   0, 0,   0, 0}; // EndTurn: 2/4 dmg
        case CardId::WITHER:           return {0, CT_STATUS, TT_NONE,      CMF_NONE,     3, 3,   0, 0,   0, 0}; // Aeonglass: 3 dmg
        case CardId::INFECTION:        return {0, CT_STATUS, TT_NONE,      CMF_NONE,     3, 3,   0, 0,   0, 0}; // PhrogParasite: 3 dmg
        case CardId::VOID_ID:          return {0, CT_STATUS, TT_NONE,      CMF_ETHEREAL, 0, 0,   0, 0,   1, 1}; // OnDraw: -1 Energy
        case CardId::SOOT:             return {0, CT_STATUS, TT_NONE,      CMF_NONE,     0, 0,   0, 0,   0, 0};
        case CardId::DOWSING:          return {0, CT_STATUS, TT_NONE,      CMF_NONE,     0, 0,   0, 0,   4, 4}; // Quest: Unplayable; after 4 ? rooms -> Abundance
        case CardId::SPOILS_MAP:       return {0, CT_STATUS, TT_NONE,      CMF_NONE,     0, 0,   0, 0,   0, 0}; // Quest: Unplayable; Act 2 Treasure -> +600 Gold
        case CardId::BYRDONIS_EGG:     return {0, CT_STATUS, TT_NONE,      CMF_NONE,     0, 0,   0, 0,   0, 0}; // Quest: Unplayable; Rest Site Hatch -> ByrdSwoop
        case CardId::LANTERN_KEY:      return {0, CT_STATUS, TT_NONE,      CMF_NONE,     0, 0,   0, 0,   0, 0}; // Quest: Unplayable; Act 3 ? -> WarHistorianRepy
        case CardId::ASCENDERS_BANE:
        case CardId::CLUMSY:           return {0, CT_CURSE,  TT_NONE,      CMF_ETHEREAL, 0, 0,   0, 0,   0, 0};
        case CardId::FOLLY:            return {0, CT_CURSE,  TT_NONE,      CMF_INNATE | CMF_ETHEREAL, 0, 0, 0, 0, 0, 0};
        case CardId::WRITHE:           return {0, CT_CURSE,  TT_NONE,      CMF_INNATE,   0, 0,   0, 0,   0, 0};
        case CardId::POOR_SLEEP:       return {0, CT_CURSE,  TT_NONE,      CMF_RETAIN,   0, 0,   0, 0,   0, 0};
        case CardId::BAD_LUCK:         return {0, CT_CURSE,  TT_NONE,      CMF_NONE,    13, 13,  0, 0,   0, 0}; // EndTurn: 13 unblockable HP loss
        case CardId::DEBT:             return {0, CT_CURSE,  TT_NONE,      CMF_NONE,     0, 0,   0, 0,  10, 10}; // EndTurn: lose 10 Gold
        case CardId::ENTHRALLED:       return {2, CT_CURSE,  TT_SELF,      CMF_NONE,     0, 0,   0, 0,   0, 0}; // Playable 2-cost; blocks playing other cards while in hand
        case CardId::NORMALITY:        return {0, CT_CURSE,  TT_NONE,      CMF_NONE,     0, 0,   0, 0,   3, 3}; // Max 3 cards playable/turn while in hand
        case CardId::SPORE_MIND:       return {1, CT_CURSE,  TT_SELF,      CMF_EXHAUST,  0, 0,   0, 0,   0, 0}; // Playable 1-cost Exhaust
        case CardId::CURSE_OF_THE_BELL:
        case CardId::DECAY:
        case CardId::DOUBT:
        case CardId::GREED:
        case CardId::GUILTY:
        case CardId::INJURY:
        case CardId::REGRET:
        case CardId::SHAME:            return {0, CT_CURSE,  TT_NONE,      CMF_NONE,     0, 0,   0, 0,   0, 0};

        // Attacks
        case CardId::ANGER:            return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,   6, 8,   0, 0,   0, 0};
        case CardId::ASHEN_STRIKE:     return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_STRIKE, 6, 6,   0, 0,   3, 4};
        case CardId::BLUDGEON:         return {3, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,  32, 42,  0, 0,   0, 0};
        case CardId::BODY_SLAM:        return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_UPG_COST1, 0, 0, 0, 0,  1, 1};
        case CardId::BREAK_ID:            return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,  20, 30,  0, 0,   5, 7};
        case CardId::BREAKTHROUGH:     return {1, CT_ATTACK, TT_ALL_ENEMY, CMF_NONE,   9, 13,  0, 0,   1, 1};
        case CardId::BULLY:            return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,   4, 4,   0, 0,   2, 3};
        case CardId::CINDER:           return {2, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,  18, 24,  0, 0,   0, 0};
        case CardId::CONFLAGRATION:    return {1, CT_ATTACK, TT_ALL_ENEMY, CMF_NONE,   2, 2,   0, 0,   4, 5};
        case CardId::DISMANTLE:        return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,   8, 10,  0, 0,   2, 2};
        case CardId::FEED:             return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_EXHAUST,10, 12, 0, 0,   3, 4};
        case CardId::FIEND_FIRE:       return {2, CT_ATTACK, TT_ANY_ENEMY, CMF_EXHAUST,7, 10,  0, 0,   0, 0};
        case CardId::FIGHT_ME:         return {2, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,   5, 6,   0, 0,   3, 4};
        case CardId::HEADBUTT:         return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,   9, 12,  0, 0,   0, 0};
        case CardId::HEMOKINESIS:      return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,  15, 20,  0, 0,   2, 2};
        case CardId::HOWL_FROM_BEYOND: return {3, CT_ATTACK, TT_ALL_ENEMY, CMF_NONE,  18, 24,  0, 0,   0, 0};
        case CardId::IRON_WAVE:        return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,   5, 7,   5, 7,   0, 0};
        case CardId::MANGLE:           return {3, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,  20, 26,  0, 0,  10, 15};
        case CardId::MOLTEN_FIST:      return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_EXHAUST,10, 14, 0, 0,   0, 0};
        case CardId::PACTS_END:        return {0, CT_ATTACK, TT_ALL_ENEMY, CMF_NONE,  18, 24,  0, 0,   3, 3};
        case CardId::PERFECTED_STRIKE: return {2, CT_ATTACK, TT_ANY_ENEMY, CMF_STRIKE, 6, 6,   0, 0,   2, 3};
        case CardId::PILLAGE:          return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,   6, 9,   0, 0,   0, 0};
        case CardId::POMMEL_STRIKE:    return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_STRIKE, 9, 10,  0, 0,   1, 2};
        case CardId::RAMPAGE:          return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,  10, 10,  0, 0,   5, 10};
        case CardId::SETUP_STRIKE:     return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_STRIKE, 7, 9,   0, 0,   3, 4};
        case CardId::SPITE:            return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,   5, 5,   0, 0,   2, 3};
        case CardId::STOMP:            return {3, CT_ATTACK, TT_ALL_ENEMY, CMF_NONE,  12, 15,  0, 0,   0, 0};
        case CardId::SWORD_BOOMERANG:  return {1, CT_ATTACK, TT_ALL_ENEMY, CMF_NONE,   3, 3,   0, 0,   3, 4};
        case CardId::TEAR_ASUNDER:     return {2, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,   5, 7,   0, 0,   1, 1};
        case CardId::THRASH:           return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,   4, 6,   0, 0,   2, 2};
        case CardId::THUNDERCLAP:      return {1, CT_ATTACK, TT_ALL_ENEMY, CMF_NONE,   4, 7,   0, 0,   1, 1};
        case CardId::TWIN_STRIKE:      return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_STRIKE, 5, 7,   0, 0,   2, 2};
        case CardId::UNRELENTING:      return {2, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,  14, 20,  0, 0,   1, 1};
        case CardId::UPPERCUT:         return {2, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,  13, 13,  0, 0,   1, 2};
        case CardId::WHIRLWIND:        return {0, CT_ATTACK, TT_ALL_ENEMY, CMF_XCOST,  5, 8,   0, 0,   0, 0};

        // Skills
        case CardId::ARMAMENTS:        return {1, CT_SKILL,  TT_SELF,      CMF_NONE,   0, 0,   5, 5,   0, 0};
        case CardId::BATTLE_TRANCE:    return {0, CT_SKILL,  TT_SELF,      CMF_NONE,   0, 0,   0, 0,   3, 4};
        case CardId::BLOODLETTING:     return {0, CT_SKILL,  TT_SELF,      CMF_NONE,   3, 3,   0, 0,   2, 3}; // dmg=hpLoss, magic=energy
        case CardId::BLOOD_WALL:       return {2, CT_SKILL,  TT_SELF,      CMF_NONE,   2, 2,  16, 20,  0, 0}; // dmg=hpLoss
        case CardId::BRAND:            return {0, CT_SKILL,  TT_SELF,      CMF_NONE,   1, 1,   0, 0,   1, 2}; // dmg=hpLoss, magic=str
        case CardId::BURNING_PACT:     return {1, CT_SKILL,  TT_SELF,      CMF_NONE,   0, 0,   0, 0,   2, 3};
        case CardId::CASCADE:          return {0, CT_SKILL,  TT_SELF,      CMF_XCOST,  0, 0,   0, 0,   0, 1};
        case CardId::COLOSSUS:         return {1, CT_SKILL,  TT_SELF,      CMF_NONE,   0, 0,   4, 7,   1, 1};
        case CardId::DOMINATE:         return {1, CT_SKILL,  TT_ANY_ENEMY, CMF_EXHAUST,0, 0,   0, 0,   1, 2};
        case CardId::DRUM_OF_BATTLE:   return {1, CT_SKILL,  TT_SELF,      CMF_NONE,   0, 0,   2, 2,   2, 3}; // blk=draw, magic=exhaustEnergy
        case CardId::EVIL_EYE:         return {1, CT_SKILL,  TT_SELF,      CMF_NONE,   0, 0,   8, 11,  0, 0};
        case CardId::EXPECT_A_FIGHT:   return {3, CT_SKILL,  TT_SELF,      CMF_NONE,   0, 0,  15, 20,  1, 1};
        case CardId::FLAME_BARRIER:    return {2, CT_SKILL,  TT_SELF,      CMF_NONE,   0, 0,  12, 16,  4, 6};
        case CardId::FORGOTTEN_RITUAL: return {1, CT_SKILL,  TT_SELF,      CMF_EXHAUST,0, 0,   0, 0,   3, 4};
        case CardId::HAVOC:            return {1, CT_SKILL,  TT_SELF,      CMF_UPG_COST1, 0, 0, 0, 0,  0, 0};
        case CardId::IMPERVIOUS:       return {2, CT_SKILL,  TT_SELF,      CMF_EXHAUST,0, 0,  30, 40,  0, 0};
        case CardId::INFERNAL_BLADE:   return {1, CT_SKILL,  TT_SELF,      CMF_EXHAUST | CMF_UPG_COST1, 0, 0, 0, 0, 0, 0};
        case CardId::NOT_YET:          return {2, CT_SKILL,  TT_SELF,      CMF_EXHAUST,0, 0,   0, 0,  10, 13};
        case CardId::OFFERING:         return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST,6, 6,   2, 2,   3, 5}; // dmg=hpLoss, blk=energy, magic=draw
        case CardId::ONE_TWO_PUNCH:    return {1, CT_SKILL,  TT_SELF,      CMF_NONE,   0, 0,   0, 0,   1, 2};
        case CardId::PRIMAL_FORCE:     return {0, CT_SKILL,  TT_SELF,      CMF_NONE,   0, 0,   0, 0,   0, 0};
        case CardId::RAGE:             return {0, CT_SKILL,  TT_SELF,      CMF_NONE,   0, 0,   0, 0,   3, 5};
        case CardId::SECOND_WIND:      return {1, CT_SKILL,  TT_SELF,      CMF_NONE,   0, 0,   5, 7,   0, 0};
        case CardId::SHRUG_IT_OFF:     return {1, CT_SKILL,  TT_SELF,      CMF_NONE,   0, 0,   8, 11,  1, 1};
        case CardId::STOKE:            return {1, CT_SKILL,  TT_SELF,      CMF_NONE,   0, 0,   0, 0,   0, 0};
        case CardId::TAUNT:            return {1, CT_SKILL,  TT_ANY_ENEMY, CMF_NONE,   0, 0,   6, 7,   1, 2};
        case CardId::TREMBLE:          return {1, CT_SKILL,  TT_ANY_ENEMY, CMF_EXHAUST,0, 0,   0, 0,   3, 4};
        case CardId::TRUE_GRIT:        return {1, CT_SKILL,  TT_SELF,      CMF_NONE,   0, 0,   7, 9,   0, 0};

        // Powers
        case CardId::AGGRESSION:       return {1, CT_POWER,  TT_SELF,      CMF_UPG_INNATE, 0, 0, 0, 0, 1, 1};
        case CardId::BARRICADE:        return {3, CT_POWER,  TT_SELF,      CMF_UPG_COST1,  0, 0, 0, 0, 1, 1};
        case CardId::CORRUPTION:       return {3, CT_POWER,  TT_SELF,      CMF_UPG_COST1,  0, 0, 0, 0, 1, 1};
        case CardId::CRIMSON_MANTLE:   return {1, CT_POWER,  TT_SELF,      CMF_NONE,   0, 0,   0, 0,   7, 10};
        case CardId::CRUELTY:          return {1, CT_POWER,  TT_SELF,      CMF_NONE,   0, 0,   0, 0,  25, 50};
        case CardId::DARK_EMBRACE:     return {2, CT_POWER,  TT_SELF,      CMF_UPG_COST1,  0, 0, 0, 0, 1, 1};
        case CardId::DEMON_FORM:       return {3, CT_POWER,  TT_SELF,      CMF_NONE,   0, 0,   0, 0,   3, 4};
        case CardId::FEEL_NO_PAIN:     return {1, CT_POWER,  TT_SELF,      CMF_NONE,   0, 0,   0, 0,   3, 4};
        case CardId::HELLRAISER:       return {2, CT_POWER,  TT_SELF,      CMF_UPG_COST1,  0, 0, 0, 0, 1, 1};
        case CardId::INFERNO:          return {1, CT_POWER,  TT_SELF,      CMF_NONE,   0, 0,   0, 0,   6, 9};
        case CardId::INFLAME:          return {1, CT_POWER,  TT_SELF,      CMF_NONE,   0, 0,   0, 0,   2, 3};
        case CardId::JUGGERNAUT:       return {2, CT_POWER,  TT_SELF,      CMF_NONE,   0, 0,   0, 0,   6, 8};
        case CardId::JUGGLING:         return {1, CT_POWER,  TT_SELF,      CMF_UPG_INNATE, 0, 0, 0, 0, 1, 1};
        case CardId::PYRE:             return {2, CT_POWER,  TT_SELF,      CMF_NONE,   0, 0,   0, 0,   1, 2};
        case CardId::RUPTURE:          return {1, CT_POWER,  TT_SELF,      CMF_NONE,   0, 0,   0, 0,   1, 2};
        case CardId::STAMPEDE:         return {2, CT_POWER,  TT_SELF,      CMF_UPG_COST1,  0, 0, 0, 0, 1, 1};
        case CardId::STONE_ARMOR:      return {1, CT_POWER,  TT_SELF,      CMF_NONE,   0, 0,   0, 0,   4, 6};
        case CardId::UNMOVABLE:        return {2, CT_POWER,  TT_SELF,      CMF_UPG_COST1,  0, 0, 0, 0, 1, 1};
        case CardId::VICIOUS:          return {1, CT_POWER,  TT_SELF,      CMF_NONE,   0, 0,   0, 0,   1, 2};

        // Singleplayer Colorless Cards (54 cards from ColorlessCardPool.cs, excluding 12 MultiplayerOnly)
        case CardId::ALCHEMIZE:          return {1, CT_SKILL,  TT_SELF,      CMF_EXHAUST | CMF_UPG_COST1,   0, 0,   0, 0,   0, 0};
        case CardId::ANOINTED:           return {1, CT_SKILL,  TT_SELF,      CMF_EXHAUST | CMF_UPG_RETAIN,  0, 0,   0, 0,   0, 0};
        case CardId::AUTOMATION:         return {1, CT_POWER,  TT_SELF,      CMF_UPG_COST1,                 0, 0,   0, 0,   1, 1};
        case CardId::BEAT_DOWN:          return {3, CT_SKILL,  TT_ALL_ENEMY, CMF_NONE,                      0, 0,   0, 0,   3, 4};
        case CardId::BOLAS:              return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                      3, 4,   0, 0,   0, 0};
        case CardId::CALAMITY:           return {3, CT_POWER,  TT_SELF,      CMF_UPG_COST1,                 0, 0,   0, 0,   1, 1};
        case CardId::CATASTROPHE:        return {2, CT_SKILL,  TT_SELF,      CMF_NONE,                      0, 0,   0, 0,   2, 3};
        case CardId::DARK_SHACKLES:      return {0, CT_SKILL,  TT_ANY_ENEMY, CMF_EXHAUST,                   0, 0,   0, 0,   9, 15};
        case CardId::DISCOVERY:          return {1, CT_SKILL,  TT_SELF,      CMF_EXHAUST | CMF_UPG_NO_EXHAUST, 0, 0, 0, 0,  0, 0};
        case CardId::DRAMATIC_ENTRANCE:  return {0, CT_ATTACK, TT_ALL_ENEMY, CMF_EXHAUST | CMF_INNATE,     11, 15,  0, 0,   0, 0};
        case CardId::ENTROPY:            return {1, CT_POWER,  TT_SELF,      CMF_UPG_INNATE,                0, 0,   0, 0,   1, 1};
        case CardId::EQUILIBRIUM:        return {2, CT_SKILL,  TT_SELF,      CMF_NONE,                      0, 0,  13, 16,  1, 1};
        case CardId::ETERNAL_ARMOR:      return {3, CT_POWER,  TT_SELF,      CMF_NONE,                      0, 0,   0, 0,   9, 12};
        case CardId::FASTEN:             return {1, CT_POWER,  TT_SELF,      CMF_NONE,                      0, 0,   0, 0,   4, 6};
        case CardId::FINESSE:            return {0, CT_SKILL,  TT_SELF,      CMF_NONE,                      0, 0,   4, 7,   1, 1};
        case CardId::FISTICUFFS:         return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                      7, 9,   0, 0,   0, 0};
        case CardId::FLASH_OF_STEEL:     return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                      5, 8,   0, 0,   1, 1};
        case CardId::GOLD_AXE:           return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_UPG_RETAIN,                0, 0,   0, 0,   0, 0};
        case CardId::HAND_OF_GREED:      return {2, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                     20, 25,  0, 0,  20, 25};
        case CardId::HIDDEN_GEM:         return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                      0, 0,   0, 0,   2, 3};
        case CardId::IMPATIENCE:         return {0, CT_SKILL,  TT_SELF,      CMF_NONE,                      0, 0,   0, 0,   2, 3};
        case CardId::JACK_OF_ALL_TRADES: return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                   0, 0,   0, 0,   1, 2};
        case CardId::JACKPOT:            return {3, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                     25, 30,  0, 0,   3, 3};
        case CardId::MASTER_OF_STRATEGY: return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                   0, 0,   0, 0,   3, 4};
        case CardId::MAYHEM:             return {2, CT_POWER,  TT_SELF,      CMF_UPG_COST1,                 0, 0,   0, 0,   1, 1};
        case CardId::MIND_BLAST:         return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_INNATE | CMF_UPG_COST1,    0, 0,   0, 0,   0, 0};
        case CardId::MY_SHINIES:         return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                      2, 3,   0, 0,   5, 5};
        case CardId::NOSTALGIA:          return {1, CT_POWER,  TT_SELF,      CMF_UPG_COST1,                 0, 0,   0, 0,   1, 1};
        case CardId::OMNISLICE:          return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                      8, 11,  0, 0,   0, 0};
        case CardId::PANACHE:            return {0, CT_POWER,  TT_SELF,      CMF_NONE,                      0, 0,   0, 0,  10, 14};
        case CardId::PANIC_BUTTON:       return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                   0, 0,  30, 40,  2, 2};
        case CardId::PREP_TIME:          return {1, CT_POWER,  TT_SELF,      CMF_NONE,                      0, 0,   0, 0,   4, 6};
        case CardId::PRODUCTION:         return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                   0, 0,   0, 0,   2, 3};
        case CardId::PROLONG:            return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST | CMF_UPG_NO_EXHAUST, 0, 0, 0, 0,  0, 0};
        case CardId::PROWESS:            return {1, CT_POWER,  TT_SELF,      CMF_NONE,                      0, 0,   0, 0,   1, 2};
        case CardId::PURITY:             return {0, CT_SKILL,  TT_SELF,      CMF_RETAIN | CMF_EXHAUST,      0, 0,   0, 0,   3, 5};
        case CardId::REND:               return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                     10, 12,  0, 0,   5, 8};
        case CardId::RESTLESSNESS:       return {0, CT_SKILL,  TT_SELF,      CMF_RETAIN,                    0, 0,   0, 0,   2, 3};
        case CardId::ROLLING_BOULDER:    return {3, CT_POWER,  TT_SELF,      CMF_NONE,                      0, 0,   0, 0,   5, 10};
        case CardId::SALVO:              return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                     10, 14,  0, 0,   1, 1};
        case CardId::SCRAWL:             return {1, CT_SKILL,  TT_SELF,      CMF_EXHAUST | CMF_UPG_RETAIN,  0, 0,   0, 0,   0, 0};
        case CardId::SECRET_TECHNIQUE:   return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST | CMF_UPG_NO_EXHAUST, 0, 0, 0, 0,  0, 0};
        case CardId::SECRET_WEAPON:      return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST | CMF_UPG_NO_EXHAUST, 0, 0, 0, 0,  0, 0};
        case CardId::SEEKER_STRIKE:      return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_STRIKE,                    9, 12,  0, 0,   3, 3};
        case CardId::SHOCKWAVE:          return {2, CT_SKILL,  TT_ALL_ENEMY, CMF_EXHAUST,                   0, 0,   0, 0,   3, 5};
        case CardId::SPLASH:             return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                      0, 0,   0, 0,   0, 0};
        case CardId::STRATAGEM:          return {1, CT_POWER,  TT_SELF,      CMF_UPG_COST1,                 0, 0,   0, 0,   1, 1};
        case CardId::THE_BOMB:           return {2, CT_SKILL,  TT_SELF,      CMF_NONE,                      0, 0,   0, 0,  40, 50};
        case CardId::THE_GAMBIT:         return {0, CT_SKILL,  TT_SELF,      CMF_NONE,                      0, 0,  50, 75,  1, 1};
        case CardId::THINKING_AHEAD:     return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST | CMF_UPG_NO_EXHAUST, 0, 0, 0, 0,  2, 2};
        case CardId::THRUMMING_HATCHET:  return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                     11, 14,  0, 0,   0, 0};
        case CardId::ULTIMATE_DEFEND:    return {1, CT_SKILL,  TT_SELF,      CMF_DEFEND,                    0, 0,  11, 15,  0, 0};
        case CardId::ULTIMATE_STRIKE:    return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_STRIKE,                   14, 20,  0, 0,   0, 0};
        case CardId::VOLLEY:             return {0, CT_ATTACK, TT_ALL_ENEMY, CMF_XCOST,                    10, 14,  0, 0,   0, 0};

        // Singleplayer Ancient Cards (19 new cards; Break & Corruption already above)
        case CardId::ABUNDANCE:          return {1, CT_SKILL,  TT_SELF,      CMF_EXHAUST | CMF_UPG_COST1,              0, 0,   0, 0,   0, 0};
        case CardId::APOTHEOSIS:         return {2, CT_SKILL,  TT_SELF,      CMF_EXHAUST | CMF_INNATE | CMF_UPG_COST1, 0, 0,   0, 0,   0, 0};
        case CardId::APPARITION:         return {1, CT_SKILL,  TT_SELF,      CMF_ETHEREAL | CMF_EXHAUST | CMF_UPG_NO_ETHEREAL, 0, 0, 0, 0, 1, 1};
        case CardId::BIASED_COGNITION:   return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   5, 6};
        case CardId::BRIGHTEST_FLAME:    return {0, CT_SKILL,  TT_SELF,      CMF_NONE,                                 2, 2,   0, 0,   2, 3}; // dmg=maxHpLoss, magic=energy&draw
        case CardId::FORBIDDEN_GRIMOIRE: return {2, CT_POWER,  TT_SELF,      CMF_UPG_COST1 | CMF_ETERNAL,              0, 0,   0, 0,   1, 1};
        case CardId::MAUL:               return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 5, 6,   2, 2,   2, 3}; // blk=hits, magic=increase
        case CardId::METEOR_SHOWER:      return {0, CT_ATTACK, TT_ALL_ENEMY, CMF_NONE,                                14, 21,  0, 0,   2, 2, 2};
        case CardId::NEOWS_FURY:         return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_EXHAUST,                             10, 14,  0, 0,   2, 3};
        case CardId::PROTECTOR:          return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_UPG_COST1 | CMF_OSTY_ATTACK,         10, 15,  0, 0,   0, 0};
        case CardId::QUADCAST:           return {1, CT_SKILL,  TT_SELF,      CMF_UPG_COST1,                            0, 0,   0, 0,   4, 4};
        case CardId::RELAX:              return {3, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                              0, 0,  16, 18,  2, 3};
        case CardId::SUPPRESS:           return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_INNATE,                              11, 17,  0, 0,   3, 5};
        case CardId::THE_SEALED_THRONE:  return {1, CT_POWER,  TT_SELF,      CMF_UPG_COST1,                            0, 0,   0, 0,   1, 1, 3};
        case CardId::WHISTLE:            return {2, CT_ATTACK, TT_ANY_ENEMY, CMF_EXHAUST,                             33, 44,  0, 0,   0, 0};
        case CardId::WISH:               return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST | CMF_UPG_RETAIN,             0, 0,   0, 0,   0, 0};
        case CardId::WRAITH_FORM:        return {3, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   2, 3};

        // Singleplayer Event Cards (23 cards)
        case CardId::BYRD_SWOOP:         return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                14, 18,  0, 0,   0, 0};
        case CardId::CALTROPS:           return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   3, 5};
        case CardId::CLASH:              return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                14, 18,  0, 0,   0, 0};
        case CardId::DINGY_DAGGER:       return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 7, 11,  0, 0,   0, 0};
        case CardId::DISTRACTION:        return {1, CT_SKILL,  TT_SELF,      CMF_EXHAUST | CMF_UPG_COST1,              0, 0,   0, 0,   0, 0};
        case CardId::DUAL_WIELD:         return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   1, 2};
        case CardId::ENLIGHTENMENT:      return {0, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   0, 0};
        case CardId::ENTRENCH:           return {2, CT_SKILL,  TT_SELF,      CMF_UPG_COST1,                            0, 0,   0, 0,   0, 0};
        case CardId::EXTERMINATE:        return {1, CT_ATTACK, TT_ALL_ENEMY, CMF_NONE,                                 3, 4,   0, 0,   4, 4};
        case CardId::FEEDING_FRENZY:     return {0, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   5, 7};
        case CardId::GOD_BYRD:           return {0, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,  30, 40};
        case CardId::HELLO_WORLD:        return {1, CT_POWER,  TT_SELF,      CMF_UPG_INNATE,                           0, 0,   0, 0,   1, 1};
        case CardId::MAD_SCIENCE:        return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_UPG_INNATE,                          12, 12,  8, 8,   0, 0};
        case CardId::METAMORPHOSIS:      return {2, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                              0, 0,   0, 0,   3, 5};
        case CardId::MIGHTY_SHIELD:      return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,  20, 25,  3, 3};
        case CardId::MIGHTY_WEAPON:      return {1, CT_ATTACK, TT_ALL_ENEMY, CMF_NONE,                                25, 30,  0, 0,   2, 2};
        case CardId::OUTMANEUVER:        return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   2, 3};
        case CardId::PECK:               return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 2, 2,   0, 0,   3, 4};
        case CardId::REBOUND:            return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 9, 12,  0, 0,   1, 1};
        case CardId::RIP_AND_TEAR:       return {1, CT_ATTACK, TT_ALL_ENEMY, CMF_NONE,                                 7, 9,   0, 0,   2, 2};
        case CardId::SQUASH:             return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                10, 12,  0, 0,   2, 3};
        case CardId::STACK:              return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 3,   0, 0};
        case CardId::TORIC_TOUGHNESS:    return {2, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   5, 7,   2, 2};
        case CardId::UNDEATH:            return {0, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   7, 9,   0, 0};

        // Silent Token & Basic Cards (STS2 v0.114.0)
        case CardId::SHIV:               return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_EXHAUST | CMF_SHIV,                   4, 6,   0, 0,   0, 0};
        case CardId::STRIKE_SILENT:      return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_STRIKE,                               6, 9,   0, 0,   0, 0};
        case CardId::DEFEND_SILENT:      return {1, CT_SKILL,  TT_SELF,      CMF_DEFEND,                               0, 0,   5, 8,   0, 0};
        case CardId::NEUTRALIZE:         return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 3, 4,   0, 0,   1, 2};
        case CardId::SURVIVOR:           return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   8, 11,  1, 1};

        // Silent Attacks (24 draftable: 9 Common, 11 Uncommon, 4 Rare)
        case CardId::ASSASSINATE:        return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_INNATE | CMF_EXHAUST,                10, 13,  0, 0,   1, 2};
        case CardId::BACKSTAB:           return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_INNATE | CMF_EXHAUST,                11, 15,  0, 0,   0, 0};
        case CardId::DAGGER_SPRAY:       return {1, CT_ATTACK, TT_ALL_ENEMY, CMF_NONE,                                 4, 6,   0, 0,   2, 2};
        case CardId::DAGGER_THROW:       return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 9, 12,  0, 0,   1, 1};
        case CardId::DASH:               return {2, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                10, 13, 10, 13,  0, 0};
        case CardId::ECHOING_SLASH:      return {1, CT_ATTACK, TT_ALL_ENEMY, CMF_NONE,                                10, 13,  0, 0,   0, 0};
        case CardId::FINISHER:           return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 6, 8,   0, 0,   0, 0};
        case CardId::FLECHETTES:         return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 5, 7,   0, 0,   0, 0};
        case CardId::FLICK_FLACK:        return {1, CT_ATTACK, TT_ALL_ENEMY, CMF_SLY,                                  7, 9,   0, 0,   0, 0};
        case CardId::GRAND_FINALE:       return {0, CT_ATTACK, TT_ALL_ENEMY, CMF_NONE,                                60, 75,  0, 0,   0, 0};
        case CardId::LEADING_STRIKE:     return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_STRIKE,                               3, 6,   0, 0,   2, 2};
        case CardId::MEMENTO_MORI:       return {3, CT_ATTACK, TT_RANDOM,    CMF_SLY,                                 19, 23,  0, 0,   0, 0};
        case CardId::MURDER:             return {3, CT_ATTACK, TT_ANY_ENEMY, CMF_UPG_COST1,                            1, 1,   0, 0,   1, 1};
        case CardId::PINPOINT:           return {3, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                15, 19,  0, 0,   0, 0};
        case CardId::POISONED_STAB:      return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 6, 8,   0, 0,   3, 4};
        case CardId::POUNCE:             return {2, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                14, 20,  0, 0,   1, 1};
        case CardId::PRECISE_CUT:        return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                13, 16,  0, 0,   2, 2};
        case CardId::PREDATOR:           return {2, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                15, 20,  0, 0,   2, 2};
        case CardId::RICOCHET:           return {2, CT_ATTACK, TT_RANDOM,    CMF_SLY,                                  3, 3,   0, 0,   4, 5};
        case CardId::SKEWER:             return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_XCOST,                                8, 11,  0, 0,   0, 0};
        case CardId::SLICE:              return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 6, 9,   0, 0,   0, 0};
        case CardId::STRANGLE:           return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 8, 10,  0, 0,   2, 3};
        case CardId::SUCKER_PUNCH:       return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 8, 10,  0, 0,   1, 2};
        case CardId::THE_HUNT:           return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_EXHAUST,                             10, 15,  0, 0,   1, 1};

        // Silent Skills (40 draftable: 11 Common, 17 Uncommon, 12 Rare)
        case CardId::ACROBATICS:         return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   3, 4};
        case CardId::ADRENALINE:         return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                              0, 0,   0, 0,   1, 2};
        case CardId::ANTICIPATE:         return {0, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   2, 4};
        case CardId::BACKFLIP:           return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   5, 8,   2, 2};
        case CardId::BLADE_DANCE:        return {1, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                              0, 0,   0, 0,   3, 4};
        case CardId::BLADE_OF_INK:       return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   2, 3};
        case CardId::BLUR:               return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   5, 8,   1, 1};
        case CardId::BOUNCING_FLASK:     return {2, CT_SKILL,  TT_RANDOM,    CMF_NONE,                                 0, 0,   0, 0,   3, 4};
        case CardId::BUBBLE_BUBBLE:      return {1, CT_SKILL,  TT_ANY_ENEMY, CMF_NONE,                                 0, 0,   0, 0,   9, 12};
        case CardId::BULLET_TIME:        return {3, CT_SKILL,  TT_SELF,      CMF_UPG_COST1,                            0, 0,   0, 0,   0, 0};
        case CardId::BURST:              return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   1, 2};
        case CardId::CALCULATED_GAMBLE:  return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST | CMF_UPG_RETAIN,             0, 0,   0, 0,   0, 0};
        case CardId::CLOAK_AND_DAGGER:   return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   6, 6,   1, 2};
        case CardId::CORROSIVE_WAVE:     return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   2, 3};
        case CardId::DEADLY_POISON:      return {1, CT_SKILL,  TT_ANY_ENEMY, CMF_NONE,                                 0, 0,   0, 0,   5, 7};
        case CardId::DEFLECT:            return {0, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   4, 7,   0, 0};
        case CardId::DODGE_AND_ROLL:     return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   4, 6,   0, 0};
        case CardId::ESCAPE_PLAN:        return {0, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   3, 5,   1, 1};
        case CardId::EXPERTISE:          return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   2, 3};
        case CardId::EXPOSE:             return {0, CT_SKILL,  TT_ANY_ENEMY, CMF_EXHAUST,                              0, 0,   0, 0,   2, 3};
        case CardId::HAND_TRICK:         return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   7, 10,  1, 1};
        case CardId::HAZE:               return {2, CT_SKILL,  TT_ALL_ENEMY, CMF_NONE,                                 0, 0,   0, 0,   4, 6};
        case CardId::HIDDEN_DAGGERS:     return {0, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   2, 2};
        case CardId::KNIFE_TRAP:         return {2, CT_SKILL,  TT_ANY_ENEMY, CMF_NONE,                                 0, 0,   0, 0,   0, 0};
        case CardId::LEG_SWEEP:          return {2, CT_SKILL,  TT_ANY_ENEMY, CMF_NONE,                                 0, 0,  11, 14,  2, 3};
        case CardId::MALAISE:            return {0, CT_SKILL,  TT_ANY_ENEMY, CMF_XCOST | CMF_EXHAUST,                  0, 0,   0, 0,   0, 1};
        case CardId::MIRAGE:             return {1, CT_SKILL,  TT_SELF,      CMF_EXHAUST | CMF_UPG_NO_EXHAUST,         0, 0,   0, 0,   0, 0};
        case CardId::NIGHTMARE:          return {3, CT_SKILL,  TT_SELF,      CMF_EXHAUST | CMF_UPG_COST1,              0, 0,   0, 0,   3, 3};
        case CardId::OUTBREAK:           return {3, CT_SKILL,  TT_ALL_ENEMY, CMF_NONE,                                 0, 0,   0, 0,   9, 12};
        case CardId::PIERCING_WAIL:      return {1, CT_SKILL,  TT_ALL_ENEMY, CMF_EXHAUST,                              0, 0,   0, 0,   6, 8};
        case CardId::PREPARED:           return {0, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   1, 2};
        case CardId::REFLEX:             return {3, CT_SKILL,  TT_SELF,      CMF_SLY,                                  0, 0,   0, 0,   2, 3};
        case CardId::SHADOWMELD:         return {1, CT_SKILL,  TT_SELF,      CMF_UPG_COST1,                            0, 0,   0, 0,   1, 1};
        case CardId::SHADOW_STEP:        return {1, CT_SKILL,  TT_SELF,      CMF_UPG_COST1,                            0, 0,   0, 0,   1, 1};
        case CardId::SIDESTEP:           return {0, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   1, 2};
        case CardId::SNAKEBITE:          return {2, CT_SKILL,  TT_ANY_ENEMY, CMF_RETAIN,                               0, 0,   0, 0,   7, 10};
        case CardId::STORM_OF_STEEL:     return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   0, 0};
        case CardId::TACTICIAN:          return {3, CT_SKILL,  TT_SELF,      CMF_SLY,                                  0, 0,   0, 0,   1, 2};
        case CardId::UNTOUCHABLE:        return {2, CT_SKILL,  TT_SELF,      CMF_SLY,                                  0, 0,   6, 9,   0, 0};
        case CardId::UP_MY_SLEEVE:       return {2, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   3, 4};

        // Silent Powers (16 draftable: 7 Uncommon, 9 Rare)
        case CardId::ABRASIVE:           return {3, CT_POWER,  TT_SELF,      CMF_SLY,                                  0, 0,   0, 0,   4, 6};
        case CardId::ACCELERANT:         return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   1, 2};
        case CardId::ACCURACY:           return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   4, 6};
        case CardId::AFTERIMAGE:         return {1, CT_POWER,  TT_SELF,      CMF_UPG_INNATE,                           0, 0,   0, 0,   1, 1};
        case CardId::ENVENOM:            return {2, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   1, 2};
        case CardId::FAN_OF_KNIVES:      return {2, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   4, 5};
        case CardId::FOOTWORK:           return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   2, 3};
        case CardId::INFINITE_BLADES:    return {1, CT_POWER,  TT_SELF,      CMF_UPG_INNATE,                           0, 0,   0, 0,   1, 1};
        case CardId::MASTER_PLANNER:     return {2, CT_POWER,  TT_SELF,      CMF_UPG_COST1,                            0, 0,   0, 0,   1, 1};
        case CardId::NOXIOUS_FUMES:      return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   2, 3};
        case CardId::PHANTOM_BLADES:     return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   8, 11};
        case CardId::SERPENT_FORM:       return {3, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   4, 6};
        case CardId::SPEEDSTER:          return {2, CT_POWER,  TT_SELF,      CMF_UPG_INNATE,                           0, 0,   0, 0,   3, 3};
        case CardId::TOOLS_OF_THE_TRADE: return {1, CT_POWER,  TT_SELF,      CMF_UPG_COST1,                            0, 0,   0, 0,   1, 1};
        case CardId::TRACKING:           return {2, CT_POWER,  TT_SELF,      CMF_UPG_COST1,                            0, 0,   0, 0,  50, 50};
        case CardId::WELL_LAID_PLANS:    return {2, CT_POWER,  TT_SELF,      CMF_UPG_COST1,                            0, 0,   0, 0,   1, 1};

        // ====================================================================
        // FOOL CARDS (STS2 v0.115.0 5b7e59a8 — 85 SP + 3 Direct Tokens + 22 Tarot)
        // ====================================================================
        // Fool Basic (3) & Ancient (2) & Direct Tokens (3)
        case CardId::STRIKE_FOOL:        return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_STRIKE,                               6, 9,   0, 0,   0, 0};
        case CardId::DEFEND_FOOL:        return {1, CT_SKILL,  TT_SELF,      CMF_DEFEND,                               0, 0,   5, 8,   0, 0};
        case CardId::FOOLISH_SHOT:       return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_SHOOT,                               15,20,   0, 0,   0, 0};
        case CardId::DIVINE_SHOT:        return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_SHOOT | CMF_RETAIN,                  40,50,   0, 0,   0, 0};
        case CardId::LOST_LUTE:          return {3, CT_POWER,  TT_SELF,      CMF_UPG_COST1,                            0, 0,   0, 0,   1, 1};
        case CardId::SADNESS:            return {0, CT_STATUS, TT_NONE,      CMF_RETAIN,                               0, 0,   0, 0,   0, 0};
        case CardId::JOY:                return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                              0, 0,   0, 0,   1, 2};
        case CardId::THE_SHOT:           return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_SHOOT | CMF_EXHAUST,                 20,25,   0, 0,   0, 0};

        // Fool Attacks (32 draftable: 12 Common, 13 Uncommon, 7 Rare)
        case CardId::ANGUISH:            return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 6, 8,   0, 0,   6, 8};
        case CardId::ARROW_STAB:         return {2, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                14,17,   0, 0,   6, 8};
        case CardId::BLOSSOM_SHOT:       return {2, CT_ATTACK, TT_ANY_ENEMY, CMF_SHOOT,                               14,18,   0, 0,   0, 0};
        case CardId::BOW_SMACK:          return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 8,11,   0, 0,   1, 1};
        case CardId::CODA:               return {6, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                45,60,   0, 0,   2, 2};
        case CardId::DISLIKE_YOU:        return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 8, 9,   0, 0,  50,75};
        case CardId::EPIC_RETRIEVAL:     return {2, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                16,21,   0, 0,   3, 4};
        case CardId::HEAVY_SHOT:         return {2, CT_ATTACK, TT_ANY_ENEMY, CMF_SHOOT,                               16,17,   0, 0,   3, 4};
        case CardId::HOBBLING_SHOT:      return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_SHOOT,                               12,14,   0, 0,   1, 2};
        case CardId::KI_HOP:             return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_KI,                                   7, 8,   0, 0,   2, 3};
        case CardId::KI_WHIP:            return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_KI,                                   5, 6,   0, 0,   2, 3};
        case CardId::MELODIC_SHOT:       return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_SHOOT,                               12,14,   0, 0,   0, 0};
        case CardId::MOURNING_BLOW:      return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                10,15,   0, 0,   0, 0};
        case CardId::NAIL:               return {2, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                25,30,   0, 0,   2, 3};
        case CardId::PUNCH_OF_JOY:       return {2, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                14,16,   0, 0,   1, 2};
        case CardId::QUICK_SHOT:         return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_SHOOT,                               10,13,   0, 0,   0, 0};
        case CardId::RAIN_SHOT:          return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_SHOOT,                               12,15,   0, 0,   0, 0};
        case CardId::REPEAT_SHOT:        return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_XCOST | CMF_SHOOT,                   13,16,   0, 0,   0, 0};
        case CardId::RHYTHM_STRIKE:      return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_STRIKE,                               4, 5,   0, 0,   0, 0};
        case CardId::SKY_SHOT:           return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_SHOOT | CMF_EXHAUST | CMF_INNATE,    30,40,   0, 0,   0, 0};
        case CardId::SORROWFUL_STRIKE:   return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_STRIKE,                              13,17,   0, 0,   1, 1};
        case CardId::TIMBER:             return {3, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                22,27,   0, 0,  30,35};
        case CardId::TRICK_SHOT:         return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_SHOOT,                               13,15,   0, 0,   2, 3};
        case CardId::TWIN_SHOT:          return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_SHOOT,                                8,11,   0, 0,   2, 2};
        case CardId::WAH_BLAST:          return {2, CT_ATTACK, TT_ALL_ENEMY, CMF_WAH,                                 14,18,   0, 0,   0, 0};
        case CardId::WAH_CHO:            return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_WAH | CMF_CHO,                        3, 5,   3, 5,   0, 0};
        case CardId::WAH_CHO_KI:         return {2, CT_ATTACK, TT_ANY_ENEMY, CMF_WAH | CMF_CHO | CMF_KI,               8,10,   8,10,   1, 2};
        case CardId::WAH_HAMMER:         return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_WAH,                                  9,11,   0, 0,   0, 0};
        case CardId::WAH_KI:             return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_WAH | CMF_KI,                         3, 4,   0, 0,   2, 2};
        case CardId::WAH_SYMPHONY:       return {2, CT_ATTACK, TT_ALL_ENEMY, CMF_WAH,                                  6, 6,   0, 0,   4, 6};
        case CardId::WAH_SWEEP:          return {1, CT_ATTACK, TT_ALL_ENEMY, CMF_WAH,                                  8,11,   0, 0,   0, 0};
        case CardId::WAH_TOUCH:          return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_WAH,                                  6, 8,   0, 0,   1, 2};

        // Fool Skills (31 draftable: 8 Common, 14 Uncommon, 9 Rare)
        case CardId::BLOT_OUT_THE_SKY:   return {1, CT_SKILL,  TT_SELF,      CMF_EXHAUST | CMF_UPG_COST1,              0, 0,   0, 0,   1, 1};
        case CardId::BOUNCE:             return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   8,11};
        case CardId::BRACE:              return {0, CT_SKILL,  TT_SELF,      CMF_XCOST,                                0, 0,   0, 0,   8,11};
        case CardId::BRIGHTEN_UP:        return {1, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                              0, 0,   0, 0,   2, 3};
        case CardId::CHO_BARBS:          return {1, CT_SKILL,  TT_SELF,      CMF_CHO,                                  0, 0,   8,10,   2, 3};
        case CardId::CHO_CHORUS:         return {2, CT_SKILL,  TT_SELF,      CMF_CHO,                                  0, 0,  10,14,   0, 0};
        case CardId::CHO_FIRM:           return {1, CT_SKILL,  TT_SELF,      CMF_CHO,                                  0, 0,   5, 7,   0, 0};
        case CardId::CHO_KI:             return {1, CT_SKILL,  TT_SELF,      CMF_CHO | CMF_KI,                         0, 0,   8,11,   0, 0};
        case CardId::CHO_LIMBS:          return {2, CT_SKILL,  TT_SELF,      CMF_CHO,                                  0, 0,   5, 7,   0, 0};
        case CardId::CHO_READY:          return {1, CT_SKILL,  TT_SELF,      CMF_CHO,                                  0, 0,   7, 9,   3, 4};
        case CardId::DEEP_STRETCH:       return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   7,10};
        case CardId::ENCORE:             return {0, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   2, 3};
        case CardId::FLORESCENCE:        return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   1, 1};
        case CardId::GROWTH:             return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   9,12,   1, 1};
        case CardId::HARMONIC_SHIELD:    return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   5, 7,   1, 1};
        case CardId::JEST:               return {2, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,  15,19,   1, 1};
        case CardId::KI_CHANT:           return {1, CT_SKILL,  TT_SELF,      CMF_KI,                                   0, 0,   0, 0,   3, 4};
        case CardId::KI_REST:            return {2, CT_SKILL,  TT_SELF,      CMF_KI,                                   0, 0,   0, 0,   4, 5};
        case CardId::KI_VERSE:           return {1, CT_SKILL,  TT_SELF,      CMF_KI,                                   0, 0,   0, 0,   1, 2};
        case CardId::LOCKED_IN:          return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST | CMF_UPG_NO_EXHAUST,         0, 0,   0, 0,   1, 1};
        case CardId::NOCK:               return {0, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   5, 7};
        case CardId::OPTIMISM:           return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   1, 2};
        case CardId::QUIETUS:            return {1, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                              0, 0,   0, 0,   2, 3};
        case CardId::RECALL:             return {0, CT_SKILL,  TT_ANY_ENEMY, CMF_EXHAUST | CMF_RETAIN | CMF_UPG_NO_EXHAUST, 0, 0, 0, 0, 0, 0};
        case CardId::RUMMAGE:            return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   3, 4};
        case CardId::SHOW_OFF:           return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                              0, 0,   0, 0,   3, 4};
        case CardId::STEADY_CADENCE:     return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST | CMF_UPG_NO_EXHAUST,         0, 0,   0, 0,   0, 0};
        case CardId::UPROOT:             return {0, CT_SKILL,  TT_ANY_ENEMY, CMF_NONE,                                 0, 0,   0, 0,   3, 4};
        case CardId::VITRIOL:            return {0, CT_SKILL,  TT_ANY_ENEMY, CMF_NONE,                                 0, 0,   0, 0,   2, 3};
        case CardId::WHISTLING_ARROWS:   return {0, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   3, 4,   0, 0};
        case CardId::WREST:              return {0, CT_SKILL,  TT_ANY_ENEMY, CMF_NONE,                                 0, 0,   0, 0,   2, 3};

        // Fool Powers (17 draftable: 8 Uncommon, 9 Rare)
        case CardId::ALL_IS_WELL:        return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   4, 6};
        case CardId::ARCHERY:            return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   6, 8};
        case CardId::ECSTASY:            return {2, CT_POWER,  TT_SELF,      CMF_UPG_COST1,                            0, 0,   0, 0,   1, 1};
        case CardId::ENNUI:              return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   2, 3};
        case CardId::EXPLOSIVE_ARROWS:   return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   8,11};
        case CardId::HIDDEN_ROOTS:       return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   3, 4};
        case CardId::HONING:             return {3, CT_POWER,  TT_SELF,      CMF_UPG_COST1,                            0, 0,   0, 0, 100,100};
        case CardId::LULLABY:            return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,  16,20};
        case CardId::MOTIF:              return {2, CT_POWER,  TT_SELF,      CMF_UPG_COST1,                            0, 0,   0, 0,   1, 1};
        case CardId::MYTHIC_FORM:        return {3, CT_POWER,  TT_SELF,      CMF_ETHEREAL | CMF_UPG_NO_ETHEREAL,       0, 0,   0, 0,   1, 1};
        case CardId::QUIVER:             return {1, CT_POWER,  TT_SELF,      CMF_UPG_INNATE,                           0, 0,   0, 0,   1, 1};
        case CardId::SERRATED_ARROWS:    return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,  50,75};
        case CardId::SIMPLETON:          return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   1, 2};
        case CardId::SONG_PATH:          return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   4, 6};
        case CardId::TUNE:               return {2, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   8,11};
        case CardId::VIOLENT_CHORD:      return {0, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   7, 9};
        case CardId::YAH:                return {1, CT_POWER,  TT_SELF,      CMF_UPG_COST1,                            0, 0,   0, 0,   1, 1};

        // 22 MythicForm Tarot Token Cards (all Cost 0, Exhaust; TheHighPriestess also Retain)
        case CardId::JUDGEMENT:          return {0, CT_SKILL,  TT_ANY_ENEMY, CMF_EXHAUST,                              0, 0,   0, 0,  30,40};
        case CardId::THE_FOOL:           return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                              0, 0,   0, 0,   2, 3};
        case CardId::THE_HIGH_PRIESTESS: return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST | CMF_RETAIN,                 0, 0,   0, 0,   4, 5};
        case CardId::THE_EMPEROR:        return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                              0, 0,   0, 0,   3, 4};
        case CardId::THE_EMPRESS:        return {0, CT_SKILL,  TT_ANY_ENEMY, CMF_EXHAUST,                              0, 0,   0, 0,   3, 4};
        case CardId::THE_HANGED_MAN:     return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                              0, 0,   0, 0,   6, 3};
        case CardId::THE_HIEROPHANT:     return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                              0, 0,   0, 0,   3, 4};
        case CardId::THE_CHARIOT:        return {0, CT_ATTACK, TT_ALL_ENEMY, CMF_EXHAUST,                             25,30,   0, 0,   0, 0};
        case CardId::JUSTICE:            return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_EXHAUST,                             30,35,   0, 0,   0, 0};
        case CardId::THE_MAGICIAN:       return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                              0, 0,   0, 0,   3, 4};
        case CardId::THE_MOON:           return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                              0, 0,   0, 0,   0, 0};
        case CardId::THE_TOWER:          return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_EXHAUST,                              0, 0,   0, 0,   1, 2};
        case CardId::STRENGTH:           return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                              0, 0,   0, 0,   4, 5};
        case CardId::DEATH:              return {0, CT_SKILL,  TT_ANY_ENEMY, CMF_EXHAUST,                              0, 0,   0, 0,  66,81};
        case CardId::TEMPERANCE:         return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                              0, 0,  20,25,   0, 0};
        case CardId::THE_DEVIL:          return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                              0, 0,   0, 0,   0, 0};
        case CardId::THE_HERMIT:         return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                              0, 0,   0, 0,   3, 4};
        case CardId::THE_LOVERS:         return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                              0, 0,   0, 0,   0, 0};
        case CardId::THE_STAR:           return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                              0, 0,   0, 0,   3, 4};
        case CardId::THE_SUN:            return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                              0, 0,   0, 0,   2, 3};
        case CardId::THE_WORLD:          return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                              0, 0,   0, 0,   5, 7};
        case CardId::WHEEL_OF_FORTUNE:   return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                              0, 0,   0, 0,   7, 9};

        // ====================================================================
        // NECROBINDER CARDS (STS2 v0.115.0 — 86 SP + 2 Tokens; FORBIDDEN_GRIMOIRE/PROTECTOR/UNDEATH above)
        // ====================================================================
        // Necrobinder Basic (4) & Tokens (2)
        case CardId::STRIKE_NECROBINDER: return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_STRIKE,                               6, 9,   0, 0,   0, 0};
        case CardId::DEFEND_NECROBINDER: return {1, CT_SKILL,  TT_SELF,      CMF_DEFEND,                               0, 0,   5, 8,   0, 0};
        case CardId::BODYGUARD:          return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   5, 7};
        case CardId::UNLEASH:            return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_OSTY_ATTACK,                          6, 9,   0, 0,   0, 0};
        case CardId::SOUL:               return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                              0, 0,   0, 0,   2, 3};
        case CardId::SWEEPING_GAZE:      return {0, CT_ATTACK, TT_RANDOM,    CMF_OSTY_ATTACK | CMF_ETHEREAL | CMF_EXHAUST, 10, 15, 0, 0, 0, 0};

        // Necrobinder Attacks (31 draftable: 11 Common, 12 Uncommon, 8 Rare)
        case CardId::BANSHEES_CRY:       return {9, CT_ATTACK, TT_ALL_ENEMY, CMF_UPG_COST2,                           33,33,   0, 0,   2, 2};
        case CardId::BLIGHT_STRIKE:      return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_STRIKE,                               9,11,   0, 0,   0, 0};
        case CardId::BONE_SHARDS:        return {1, CT_ATTACK, TT_ALL_ENEMY, CMF_OSTY_ATTACK,                          9,12,   9,12,   0, 0};
        case CardId::BURY:               return {4, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                52,63,   0, 0,   0, 0};
        case CardId::DEATH_MARCH:        return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 4, 6,   0, 0,   4, 6};
        case CardId::DEBILITATE:         return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                10,12,   0, 0,   2, 3};
        case CardId::DEFILE:             return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_ETHEREAL,                            13,17,   0, 0,   0, 0};
        case CardId::DRAIN_POWER:        return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                10,12,   0, 0,   2, 3};
        case CardId::ERADICATE:          return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_XCOST | CMF_RETAIN,                  11,14,   0, 0,   0, 0};
        case CardId::FETCH:              return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_OSTY_ATTACK,                          3, 6,   0, 0,   1, 1};
        case CardId::FLATTEN:            return {2, CT_ATTACK, TT_ANY_ENEMY, CMF_OSTY_ATTACK,                         12,16,   0, 0,   0, 0};
        case CardId::GRAVEBLAST:         return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_EXHAUST | CMF_UPG_NO_EXHAUST,         4, 6,   0, 0,   1, 1};
        case CardId::HANG:               return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                10,13,   0, 0,   0, 0};
        case CardId::HIGH_FIVE:          return {2, CT_ATTACK, TT_ALL_ENEMY, CMF_OSTY_ATTACK,                         11,13,   0, 0,   2, 3};
        case CardId::MISERY:             return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_UPG_RETAIN,                           7, 9,   0, 0,   0, 0};
        case CardId::POKE:               return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_OSTY_ATTACK,                          6, 9,   0, 0,   0, 0};
        case CardId::PULL_FROM_BELOW:    return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 5, 7,   0, 0,   0, 0};
        case CardId::RATTLE:             return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_OSTY_ATTACK,                          7, 9,   0, 0,   0, 0};
        case CardId::REAP:               return {3, CT_ATTACK, TT_ANY_ENEMY, CMF_RETAIN,                              27,33,   0, 0,   0, 0};
        case CardId::REAVE:              return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                10,13,   0, 0,   1, 1};
        case CardId::RIGHT_HAND_HAND:    return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_OSTY_ATTACK,                          4, 6,   0, 0,   0, 0};
        case CardId::SCULPTING_STRIKE:   return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_STRIKE,                               9,12,   0, 0,   1, 2};
        case CardId::SEVERANCE:          return {2, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                13,18,   0, 0,   3, 3};
        case CardId::SIC_EM:             return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_OSTY_ATTACK,                          5, 6,   0, 0,   3, 4};
        case CardId::SNAP:               return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_OSTY_ATTACK,                          7,10,   0, 0,   0, 0};
        case CardId::SOUL_STORM:         return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 9, 9,   0, 0,   4, 6};
        case CardId::SOW:                return {2, CT_ATTACK, TT_ALL_ENEMY, CMF_RETAIN,                              12,16,   0, 0,   0, 0};
        case CardId::SQUEEZE:            return {3, CT_ATTACK, TT_ANY_ENEMY, CMF_OSTY_ATTACK,                         25,30,   0, 0,   5, 6};
        case CardId::THE_SCYTHE:         return {2, CT_ATTACK, TT_ANY_ENEMY, CMF_EXHAUST,                             13,13,   0, 0,   5, 7};
        case CardId::TIMES_UP:           return {2, CT_ATTACK, TT_ANY_ENEMY, CMF_UPG_RETAIN,                           0, 0,   0, 0,   0, 0};
        case CardId::VEILPIERCER:        return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                10,13,   0, 0,   1, 1};

        // Necrobinder Skills (31 new + UNDEATH above: 9 Common, 14 Uncommon, 9 Rare)
        case CardId::AFTERLIFE:          return {1, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                              0, 0,   0, 0,   6, 9};
        case CardId::BORROWED_TIME:      return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   4, 6};
        case CardId::CAPTURE_SPIRIT:     return {1, CT_SKILL,  TT_ANY_ENEMY, CMF_NONE,                                 3, 4,   0, 0,   3, 4};
        case CardId::CLEANSE:            return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   3, 5};
        case CardId::DEATHBRINGER:       return {2, CT_SKILL,  TT_ALL_ENEMY, CMF_NONE,                                 0, 0,   0, 0,  21,26};
        case CardId::DEATHS_DOOR:        return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   6, 7,   2, 2};
        case CardId::DEFY:               return {1, CT_SKILL,  TT_ANY_ENEMY, CMF_ETHEREAL,                             0, 0,   6, 9,   1, 1};
        case CardId::DELAY:              return {2, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,  11,13,   1, 2};
        case CardId::DIRGE:              return {0, CT_SKILL,  TT_SELF,      CMF_XCOST | CMF_EXHAUST,                  0, 0,   0, 0,   3, 4};
        case CardId::DREDGE:             return {1, CT_SKILL,  TT_SELF,      CMF_EXHAUST | CMF_UPG_RETAIN,             0, 0,   0, 0,   3, 3};
        case CardId::EIDOLON:            return {2, CT_SKILL,  TT_SELF,      CMF_EXHAUST | CMF_UPG_COST1,              0, 0,   0, 0,   0, 0};
        case CardId::END_OF_DAYS:        return {3, CT_SKILL,  TT_ALL_ENEMY, CMF_NONE,                                 0, 0,   0, 0,  29,37};
        case CardId::ENFEEBLING_TOUCH:   return {1, CT_SKILL,  TT_ANY_ENEMY, CMF_ETHEREAL,                             0, 0,   0, 0,   8,11};
        case CardId::FEAR:               return {1, CT_SKILL,  TT_ANY_ENEMY, CMF_ETHEREAL,                             0, 0,   0, 0,   2, 3};
        case CardId::GRAVE_WARDEN:       return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   8,11,   1, 1};
        case CardId::INVOKE:             return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   2, 3};
        case CardId::MELANCHOLY:         return {3, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,  13,17,   1, 1};
        case CardId::NEGATIVE_PULSE:     return {1, CT_SKILL,  TT_ALL_ENEMY, CMF_NONE,                                 0, 0,   5, 6,   7,11};
        case CardId::NO_ESCAPE:          return {1, CT_SKILL,  TT_ANY_ENEMY, CMF_NONE,                                 0, 0,   0, 0,  10,15};
        case CardId::OBLIVION:           return {0, CT_SKILL,  TT_ANY_ENEMY, CMF_NONE,                                 0, 0,   0, 0,   3, 4};
        case CardId::PARSE:              return {1, CT_SKILL,  TT_SELF,      CMF_ETHEREAL,                             0, 0,   0, 0,   3, 4};
        case CardId::PULL_AGGRO:         return {2, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   7, 9,   4, 5};
        case CardId::PUTREFY:            return {1, CT_SKILL,  TT_ANY_ENEMY, CMF_EXHAUST,                              0, 0,   0, 0,   2, 3};
        case CardId::REANIMATE:          return {3, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                              0, 0,   0, 0,  20,25};
        case CardId::SACRIFICE:          return {1, CT_SKILL,  TT_SELF,      CMF_RETAIN | CMF_UPG_COST1,               0, 0,   0, 0,   3, 3};
        case CardId::SCOURGE:            return {1, CT_SKILL,  TT_ANY_ENEMY, CMF_NONE,                                 0, 0,   0, 0,  13,16};
        case CardId::SEANCE:             return {1, CT_SKILL,  TT_SELF,      CMF_ETHEREAL | CMF_UPG_COST1,             0, 0,   0, 0,   1, 1};
        case CardId::SHARED_FATE:        return {0, CT_SKILL,  TT_ANY_ENEMY, CMF_EXHAUST,                              0, 0,   0, 0,   2, 3};
        case CardId::SPUR:               return {1, CT_SKILL,  TT_SELF,      CMF_RETAIN,                               0, 0,   0, 0,   3, 5};
        case CardId::TRANSFIGURE:        return {1, CT_SKILL,  TT_SELF,      CMF_EXHAUST | CMF_UPG_NO_EXHAUST,         0, 0,   0, 0,   1, 1};
        case CardId::WISP:               return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST | CMF_UPG_RETAIN,             0, 0,   0, 0,   1, 1};

        // Necrobinder Powers (17 draftable: 9 Uncommon, 8 Rare)
        case CardId::CALCIFY:            return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   4, 6};
        case CardId::CALL_OF_THE_VOID:   return {1, CT_POWER,  TT_SELF,      CMF_UPG_INNATE,                           0, 0,   0, 0,   1, 1};
        case CardId::COUNTDOWN:          return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   6, 9};
        case CardId::DANSE_MACABRE:      return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   4, 6};
        case CardId::DEMESNE:            return {3, CT_POWER,  TT_SELF,      CMF_ETHEREAL | CMF_UPG_COST1,             0, 0,   0, 0,   1, 1};
        case CardId::DEVOUR_LIFE:        return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   1, 2};
        case CardId::FRIENDSHIP:         return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   2, 1};
        case CardId::HAUNT:              return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   7, 9};
        case CardId::LETHALITY:          return {1, CT_POWER,  TT_SELF,      CMF_ETHEREAL,                             0, 0,   0, 0,  50,75};
        case CardId::NECRO_MASTERY:      return {2, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   5, 8};
        case CardId::NEUROSURGE:         return {0, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   3, 4};
        case CardId::PAGESTORM:          return {1, CT_POWER,  TT_SELF,      CMF_UPG_COST1,                            0, 0,   0, 0,   1, 1};
        case CardId::REAPER_FORM:        return {3, CT_POWER,  TT_SELF,      CMF_UPG_RETAIN,                           0, 0,   0, 0,   1, 1};
        case CardId::SENTRY_MODE:        return {2, CT_POWER,  TT_SELF,      CMF_UPG_COST1,                            0, 0,   0, 0,   1, 1};
        case CardId::SHROUD:             return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   3, 4};
        case CardId::SLEIGHT_OF_FLESH:   return {2, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   9,13};
        case CardId::SPIRIT_OF_ASH:      return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   4, 5};

        // ====================================================================
        // REGENT CARDS (STS2 v0.114.0 — 86 SP + 4 Tokens; METEOR_SHOWER/THE_SEALED_THRONE/DEBRIS above)
        // ====================================================================
        // Regent Basic (4) & Tokens (4)
        case CardId::STRIKE_REGENT:      return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_STRIKE,                               6, 9,   0, 0,   0, 0};
        case CardId::DEFEND_REGENT:      return {1, CT_SKILL,  TT_SELF,      CMF_DEFEND,                               0, 0,   5, 8,   0, 0};
        case CardId::FALLING_STAR:       return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 8,12,   0, 0,   1, 1, 2};
        case CardId::VENERATE:           return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   2, 3};
        case CardId::SOVEREIGN_BLADE:    return {2, CT_ATTACK, TT_ANY_ENEMY, CMF_RETAIN | CMF_UPG_COST1,              10,10,   0, 0,   1, 1};
        case CardId::MINION_STRIKE:      return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_STRIKE | CMF_MINION | CMF_EXHAUST,    6, 9,   0, 0,   1, 1};
        case CardId::MINION_DIVE_BOMB:   return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_MINION | CMF_EXHAUST,                11,13,   0, 0,   0, 0};
        case CardId::MINION_SACRIFICE:   return {0, CT_SKILL,  TT_SELF,      CMF_MINION | CMF_EXHAUST,                 0, 0,   7,10,   0, 0};

        // Regent Attacks (29 draftable: 9 Common, 11 Uncommon, 9 Rare)
        case CardId::ASTRAL_PULSE:       return {0, CT_ATTACK, TT_ALL_ENEMY, CMF_NONE,                                 6, 8,   0, 0,   2, 2, 3};
        case CardId::BEAT_INTO_SHAPE:    return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 5, 7,   0, 0,   5, 7};
        case CardId::BOMBARDMENT:        return {3, CT_ATTACK, TT_ANY_ENEMY, CMF_EXHAUST,                             18,24,   0, 0,   0, 0};
        case CardId::CELESTIAL_MIGHT:    return {2, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 6, 6,   0, 0,   3, 4};
        case CardId::COLLISION_COURSE:   return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                10,14,   0, 0,   1, 1};
        case CardId::COMET:              return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                33,44,   0, 0,   3, 3, 5};
        case CardId::CRASH_LANDING:      return {1, CT_ATTACK, TT_ALL_ENEMY, CMF_NONE,                                21,26,   0, 0,   0, 0};
        case CardId::CRESCENT_SPEAR:     return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 8, 8,   0, 0,   2, 3, 1};
        case CardId::CRUSH_UNDER:        return {1, CT_ATTACK, TT_ALL_ENEMY, CMF_NONE,                                 8, 9,   0, 0,   1, 2};
        case CardId::DEVASTATE:          return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                35,45,   0, 0,   0, 0, 4};
        case CardId::DYING_STAR:         return {1, CT_ATTACK, TT_ALL_ENEMY, CMF_ETHEREAL,                             9,11,   0, 0,   9,11, 3};
        case CardId::GAMMA_BLAST:        return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                13,18,   0, 0,   2, 2, 3};
        case CardId::GUIDING_STAR:       return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                12,13,   0, 0,   2, 3, 1};
        case CardId::HEAVENLY_DRILL:     return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_XCOST,                                8,10,   0, 0,   4, 4};
        case CardId::HEGEMONY:           return {2, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                15,18,   0, 0,   2, 3};
        case CardId::HEIRLOOM_HAMMER:    return {2, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                20,25,   0, 0,   1, 1};
        case CardId::KINGLY_KICK:        return {4, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                27,35,   0, 0,   1, 1};
        case CardId::KINGLY_PUNCH:       return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 8,10,   0, 0,   4, 6};
        case CardId::KNOCKOUT_BLOW:      return {3, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                30,38,   0, 0,   5, 5};
        case CardId::LUNAR_BLAST:        return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 4, 5,   0, 0,   0, 0};
        case CardId::MAKE_IT_SO:         return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 6, 9,   0, 0,   3, 3};
        case CardId::PHOTON_CUT:         return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                10,13,   0, 0,   1, 2};
        case CardId::RADIATE:            return {0, CT_ATTACK, TT_ALL_ENEMY, CMF_NONE,                                 3, 4,   0, 0,   0, 0};
        case CardId::SEVEN_STARS:        return {2, CT_ATTACK, TT_ALL_ENEMY, CMF_UPG_COST1,                            7, 7,   0, 0,   7, 7, 7};
        case CardId::SHINING_STRIKE:     return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_STRIKE,                               8,11,   0, 0,   2, 2};
        case CardId::SOLAR_STRIKE:       return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_STRIKE,                               9,10,   0, 0,   1, 2};
        case CardId::STARDUST:           return {0, CT_ATTACK, TT_RANDOM,    CMF_XSTAR,                                5, 7,   0, 0,   0, 0};
        case CardId::SUPERMASSIVE:       return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 5, 5,   0, 0,   3, 4};
        case CardId::WROUGHT_IN_WAR:     return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 7, 9,   0, 0,   7, 9};

        // Regent Skills (34 draftable: 11 Common, 16 Uncommon, 7 Rare)
        case CardId::ALIGNMENT:          return {0, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   2, 3, 2};
        case CardId::BEGONE:             return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   1, 1};
        case CardId::BIG_BANG:           return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST | CMF_UPG_INNATE,             0, 0,   0, 0,   5, 5};
        case CardId::BULWARK:            return {2, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,  12,15,  10,13};
        case CardId::BUNDLE_OF_JOY:      return {1, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                              0, 0,   0, 0,   3, 4};
        case CardId::CHARGE:             return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   2, 2};
        case CardId::CLOAK_OF_STARS:     return {0, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   7,10,   0, 0, 1};
        case CardId::CONQUEROR:          return {1, CT_SKILL,  TT_ANY_ENEMY, CMF_NONE,                                 0, 0,   0, 0,   3, 5};
        case CardId::CONVERGENCE:        return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   1, 2};
        case CardId::COSMIC_INDIFFERENCE:return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   6, 9,   1, 1};
        case CardId::DECISIONS_DECISIONS:return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                              0, 0,   0, 0,   3, 5, 6};
        case CardId::FOREGONE_CONCLUSION:return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   2, 3};
        case CardId::GATHER_LIGHT:       return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   8,11,   1, 1};
        case CardId::GLIMMER:            return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   3, 4};
        case CardId::GLITTERSTREAM:      return {2, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,  11,13,   5, 7};
        case CardId::GLOW:               return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   1, 2};
        case CardId::GUARDS:             return {2, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                              0, 0,   0, 0,   0, 0};
        case CardId::HIDDEN_CACHE:       return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   3, 4};
        case CardId::I_AM_INVINCIBLE:    return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,  10,13,   0, 0};
        case CardId::KNOW_THY_PLACE:     return {0, CT_SKILL,  TT_ANY_ENEMY, CMF_EXHAUST | CMF_UPG_NO_EXHAUST,         0, 0,   0, 0,   1, 1};
        case CardId::MANIFEST_AUTHORITY: return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   7, 8,   1, 1};
        case CardId::MONOLOGUE:          return {0, CT_SKILL,  TT_SELF,      CMF_UPG_RETAIN,                           0, 0,   0, 0,   1, 1};
        case CardId::PARTICLE_WALL:      return {0, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   9,12,   0, 0, 2};
        case CardId::PATTER:             return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   8,10,   2, 3};
        case CardId::PROPHESIZE:         return {2, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   6, 9};
        case CardId::QUASAR:             return {0, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   3, 3, 2};
        case CardId::REFINE_BLADE:       return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   8,12};
        case CardId::REFLECT:            return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,  15,20,   1, 1, 3};
        case CardId::RESONANCE:          return {1, CT_SKILL,  TT_ALL_ENEMY, CMF_NONE,                                 0, 0,   0, 0,   1, 2, 2};
        case CardId::ROYAL_GAMBLE:       return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST | CMF_UPG_RETAIN,             0, 0,   0, 0,   9, 9, 5};
        case CardId::SPOILS_OF_BATTLE:   return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   6, 9};
        case CardId::SUMMON_FORTH:       return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   8,11};
        case CardId::TERRAFORMING:       return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   7,10};
        case CardId::THE_SMITH:          return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,  30,40, 4};

        // Regent Powers (17 draftable: 8 Uncommon, 9 Rare)
        case CardId::ARSENAL:            return {1, CT_POWER,  TT_SELF,      CMF_UPG_INNATE,                           0, 0,   0, 0,   1, 1};
        case CardId::BLACK_HOLE:         return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   3, 4};
        case CardId::CHILD_OF_THE_STARS: return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   2, 3};
        case CardId::FURNACE:            return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   5, 7};
        case CardId::GENESIS:            return {2, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   2, 3};
        case CardId::MONARCHS_GAZE:      return {2, CT_POWER,  TT_SELF,      CMF_UPG_COST1,                            0, 0,   0, 0,   1, 1};
        case CardId::NEUTRON_AEGIS:      return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   8,11, 5};
        case CardId::ORBIT:              return {2, CT_POWER,  TT_SELF,      CMF_UPG_COST1,                            0, 0,   0, 0,   1, 1};
        case CardId::PALE_BLUE_DOT:      return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   1, 2};
        case CardId::PARRY:              return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,  10,14};
        case CardId::PILLAR_OF_CREATION: return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   2, 3};
        case CardId::ROYALTIES:          return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,  30,40};
        case CardId::SEEKING_EDGE:       return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   7,11};
        case CardId::SPECTRUM_SHIFT:     return {2, CT_POWER,  TT_SELF,      CMF_UPG_COST1,                            0, 0,   0, 0,   1, 1};
        case CardId::SWORD_SAGE:         return {2, CT_POWER,  TT_SELF,      CMF_UPG_COST1,                            0, 0,   0, 0,   1, 1};
        case CardId::TYRANNY:            return {1, CT_POWER,  TT_SELF,      CMF_UPG_INNATE,                           0, 0,   0, 0,   1, 1};
        case CardId::VOID_FORM:          return {3, CT_POWER,  TT_SELF,      CMF_ETHEREAL | CMF_UPG_NO_ETHEREAL,       0, 0,   0, 0,   2, 2};

        // ====================================================================
        // DEFECT CARDS (STS2 v0.114.0 — 86 SP + 1 Token FUEL; BIASED_COGNITION & QUADCAST above)
        // ====================================================================
        // Defect Basic (4) & Token (1)
        case CardId::STRIKE_DEFECT:      return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_STRIKE,                               6, 9,   0, 0,   0, 0};
        case CardId::DEFEND_DEFECT:      return {1, CT_SKILL,  TT_SELF,      CMF_DEFEND,                               0, 0,   5, 8,   0, 0};
        case CardId::ZAP:                return {1, CT_SKILL,  TT_SELF,      CMF_UPG_COST1,                            0, 0,   0, 0,   1, 1};
        case CardId::DUALCAST:           return {1, CT_SKILL,  TT_SELF,      CMF_UPG_COST1,                            0, 0,   0, 0,   2, 2};
        case CardId::FUEL:               return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                              0, 0,   0, 0,   1, 2};

        // Defect Attacks (28 draftable: 12 Common, 8 Uncommon, 8 Rare)
        case CardId::ADAPTIVE_STRIKE:    return {2, CT_ATTACK, TT_ANY_ENEMY, CMF_STRIKE,                              18,23,   0, 0,   0, 0};
        case CardId::ALL_FOR_ONE:        return {2, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                10,14,   0, 0,   0, 0};
        case CardId::BALL_LIGHTNING:     return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 7,10,   0, 0,   1, 1};
        case CardId::BARRAGE:            return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 5, 7,   0, 0,   0, 0};
        case CardId::BEAM_CELL:          return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 3, 4,   0, 0,   1, 2};
        case CardId::CLAW:               return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 3, 4,   0, 0,   2, 3};
        case CardId::COLD_SNAP:          return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 6, 9,   0, 0,   1, 1};
        case CardId::COMPILE_DRIVER:     return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 7,10,   0, 0,   0, 0};
        case CardId::FLAK_CANNON:        return {2, CT_ATTACK, TT_RANDOM,    CMF_NONE,                                 8,11,   0, 0,   0, 0};
        case CardId::FOCUSED_STRIKE:     return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_STRIKE,                               9,11,   0, 0,   1, 2};
        case CardId::FTL:                return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 5, 6,   0, 0,   3, 4};
        case CardId::GO_FOR_THE_EYES:    return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 3, 4,   0, 0,   1, 2};
        case CardId::GUNK_UP:            return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 4, 5,   0, 0,   3, 3};
        case CardId::HELIX_DRILL:        return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 3, 5,   0, 0,   0, 0};
        case CardId::HYPERBEAM:          return {2, CT_ATTACK, TT_ALL_ENEMY, CMF_NONE,                                24,30,   0, 0,   3, 3};
        case CardId::ICE_LANCE:          return {3, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                19,24,   0, 0,   3, 3};
        case CardId::METEOR_STRIKE:      return {5, CT_ATTACK, TT_ANY_ENEMY, CMF_STRIKE,                              24,30,   0, 0,   3, 3};
        case CardId::MOMENTUM_STRIKE:    return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_STRIKE,                              11,15,   0, 0,   0, 0};
        case CardId::NULL_ID:            return {2, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                10,13,   0, 0,   1, 2};
        case CardId::REFRACT:            return {3, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                10,13,   0, 0,   2, 2};
        case CardId::ROCKET_PUNCH:       return {2, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                13,14,   0, 0,   1, 2};
        case CardId::SCRAPE:             return {1, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 7,10,   0, 0,   4, 5};
        case CardId::SHATTER:            return {1, CT_ATTACK, TT_ALL_ENEMY, CMF_EXHAUST,                              7,11,   0, 0,   0, 0};
        case CardId::SUNDER:             return {3, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                26,34,   0, 0,   3, 3};
        case CardId::SWEEPING_BEAM:      return {1, CT_ATTACK, TT_ALL_ENEMY, CMF_NONE,                                 6, 9,   0, 0,   1, 1};
        case CardId::SYNTHESIS:          return {2, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                14,20,   0, 0,   1, 1};
        case CardId::TESLA_COIL:         return {0, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 3, 4,   0, 0,   1, 2};
        case CardId::UPROAR:             return {2, CT_ATTACK, TT_ANY_ENEMY, CMF_NONE,                                 6, 8,   0, 0,   2, 2};

        // Defect Skills (33 draftable: 8 Common, 17 Uncommon, 8 Rare)
        case CardId::BOOST_AWAY:         return {0, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   6, 9,   1, 1};
        case CardId::BOOT_SEQUENCE:      return {0, CT_SKILL,  TT_SELF,      CMF_INNATE | CMF_EXHAUST,                 0, 0,  10,13,   0, 0};
        case CardId::CHAOS:              return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   1, 2};
        case CardId::CHARGE_BATTERY:     return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   7,10,   1, 1};
        case CardId::CHILL:              return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST | CMF_UPG_NO_EXHAUST,         0, 0,   0, 0,   0, 0};
        case CardId::COMPACT:            return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   6, 7,   0, 0};
        case CardId::COOLHEADED:         return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   1, 2};
        case CardId::DARKNESS:           return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   1, 2};
        case CardId::DOUBLE_ENERGY:      return {1, CT_SKILL,  TT_SELF,      CMF_EXHAUST | CMF_UPG_COST1,              0, 0,   0, 0,   0, 0};
        case CardId::FIGHT_THROUGH:      return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,  13,17,   2, 2};
        case CardId::FUSION:             return {1, CT_SKILL,  TT_SELF,      CMF_EXHAUST | CMF_UPG_NO_EXHAUST,         0, 0,   0, 0,   1, 1};
        case CardId::GENETIC_ALGORITHM:  return {1, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                              0, 0,   1, 1,   3, 4};
        case CardId::GLACIER:            return {2, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   6, 9,   2, 2};
        case CardId::GLASSWORK:          return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   5, 8,   1, 1};
        case CardId::HOLOGRAM:           return {1, CT_SKILL,  TT_SELF,      CMF_EXHAUST | CMF_UPG_NO_EXHAUST,         0, 0,   3, 5,   1, 1};
        case CardId::HOTFIX:             return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST | CMF_UPG_NO_EXHAUST,         0, 0,   0, 0,   2, 2};
        case CardId::LEAP:               return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   9,12,   0, 0};
        case CardId::LIGHTNING_ROD:      return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   4, 7,   2, 2};
        case CardId::MODDED:             return {0, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   1, 2};
        case CardId::MULTI_CAST:         return {0, CT_SKILL,  TT_SELF,      CMF_XCOST,                                0, 0,   0, 0,   0, 1};
        case CardId::OVERCLOCK:          return {0, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   2, 3};
        case CardId::RAINBOW:            return {2, CT_SKILL,  TT_SELF,      CMF_EXHAUST | CMF_UPG_NO_EXHAUST,         0, 0,   0, 0,   1, 1};
        case CardId::REBOOT:             return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                              0, 0,   0, 0,   4, 6};
        case CardId::SCAVENGE:           return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   2, 3};
        case CardId::SHADOW_SHIELD:      return {2, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,  11,15,   1, 1};
        case CardId::SIGNAL_BOOST:       return {1, CT_SKILL,  TT_SELF,      CMF_EXHAUST | CMF_UPG_COST1,              0, 0,   0, 0,   1, 1};
        case CardId::SKIM:               return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   3, 4};
        case CardId::SUPERCRITICAL:      return {0, CT_SKILL,  TT_SELF,      CMF_EXHAUST,                              0, 0,   0, 0,   4, 6};
        case CardId::SYNCHRONIZE:        return {1, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   1, 2};
        case CardId::TEMPEST:            return {0, CT_SKILL,  TT_SELF,      CMF_XCOST,                                0, 0,   0, 0,   0, 1};
        case CardId::TURBO:              return {0, CT_SKILL,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   2, 3};
        case CardId::VOLTAIC:            return {3, CT_SKILL,  TT_SELF,      CMF_EXHAUST | CMF_UPG_NO_EXHAUST,         0, 0,   0, 0,   0, 0};
        case CardId::WHITE_NOISE:        return {1, CT_SKILL,  TT_SELF,      CMF_EXHAUST | CMF_UPG_COST1,              0, 0,   0, 0,   1, 1};

        // Defect Powers (19 draftable: 10 Uncommon, 9 Rare)
        case CardId::BUFFER:             return {2, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   1, 2};
        case CardId::BULK_UP:            return {2, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   2, 3};
        case CardId::CAPACITOR:          return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   2, 3};
        case CardId::CONSUMING_SHADOW:   return {2, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   2, 3};
        case CardId::COOLANT:            return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   2, 3};
        case CardId::CREATIVE_AI:        return {3, CT_POWER,  TT_SELF,      CMF_UPG_COST1,                            0, 0,   0, 0,   1, 1};
        case CardId::DEFRAGMENT:         return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   1, 2};
        case CardId::ECHO_FORM:          return {3, CT_POWER,  TT_SELF,      CMF_ETHEREAL | CMF_UPG_NO_ETHEREAL,       0, 0,   0, 0,   1, 1};
        case CardId::FERAL:              return {2, CT_POWER,  TT_SELF,      CMF_UPG_COST1,                            0, 0,   0, 0,   1, 1};
        case CardId::HAILSTORM:          return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   6, 8};
        case CardId::ITERATION:          return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   2, 3};
        case CardId::LOOP:               return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   1, 2};
        case CardId::MACHINE_LEARNING:   return {1, CT_POWER,  TT_SELF,      CMF_UPG_INNATE,                           0, 0,   0, 0,   1, 1};
        case CardId::SMOKESTACK:         return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   5, 7};
        case CardId::SPINNER:            return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   1, 1};
        case CardId::STORM:              return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   1, 2};
        case CardId::SUBROUTINE:         return {1, CT_POWER,  TT_SELF,      CMF_UPG_COST1,                            0, 0,   0, 0,   1, 1};
        case CardId::THUNDER:            return {1, CT_POWER,  TT_SELF,      CMF_NONE,                                 0, 0,   0, 0,   8,11};
        case CardId::TRASH_TO_TREASURE:  return {1, CT_POWER,  TT_SELF,      CMF_UPG_COST1,                            0, 0,   0, 0,   1, 1};

        // ====================================================================
        // All 43 STS2 v0.115.0 MultiplayerOnly Cards (Exact CIL Metadata!)
        // ====================================================================
        // Colorless MP (12)
        case CardId::BEACON_OF_HOPE:     return {2, CT_POWER,  TT_SELF,       CMF_UPG_INNATE,                          0, 0,   0, 0,   1, 1};
        case CardId::BELIEVE_IN_YOU:     return {0, CT_SKILL,  TT_ANY_ALLY,   CMF_NONE,                                0, 0,   0, 0,   2, 3};
        case CardId::COORDINATE:         return {1, CT_SKILL,  TT_ANY_ALLY,   CMF_NONE,                                0, 0,   0, 0,   5, 8};
        case CardId::GANG_UP:            return {1, CT_ATTACK, TT_ANY_ENEMY,  CMF_NONE,                                5, 5,   0, 0,   5, 7};
        case CardId::HUDDLE_UP:          return {1, CT_SKILL,  TT_ALL_ALLIES, CMF_EXHAUST,                             0, 0,   0, 0,   2, 3};
        case CardId::INTERCEPT:          return {1, CT_SKILL,  TT_ANY_ALLY,   CMF_NONE,                                0, 0,   9,13,   1, 1};
        case CardId::KNOCKDOWN:          return {3, CT_ATTACK, TT_ANY_ENEMY,  CMF_NONE,                               10,14,   0, 0,   2, 3};
        case CardId::LIFT:               return {1, CT_SKILL,  TT_ANY_ALLY,   CMF_NONE,                                0, 0,  11,16,   0, 0};
        case CardId::MIMIC:              return {1, CT_SKILL,  TT_ANY_ALLY,   CMF_EXHAUST | CMF_UPG_NO_EXHAUST,        0, 0,   0, 0,   0, 0};
        case CardId::RALLY:              return {2, CT_SKILL,  TT_ALL_ALLIES, CMF_NONE,                                0, 0,  12,17,   0, 0};
        case CardId::TAG_TEAM:           return {2, CT_ATTACK, TT_ANY_ENEMY,  CMF_NONE,                               11,15,   0, 0,   1, 1};
        case CardId::THE_BALL:           return {1, CT_ATTACK, TT_ANY_ENEMY,  CMF_NONE,                               10,10,   0, 0,  10,15};
        // Ironclad MP (5)
        case CardId::BLAZE:              return {2, CT_SKILL,  TT_ANY_ALLY,   CMF_NONE,                                0, 0,   0, 0,   5, 7};
        case CardId::DEMONIC_SHIELD:     return {0, CT_SKILL,  TT_ANY_ALLY,   CMF_EXHAUST | CMF_UPG_NO_EXHAUST,        0, 0,   0, 0,   1, 1};
        case CardId::MIDNIGHT:           return {12,CT_ATTACK, TT_ANY_ENEMY,  CMF_NONE,                               60,72,   0, 0,   0, 0};
        case CardId::OUTRAGE:            return {0, CT_ATTACK, TT_ANY_ENEMY,  CMF_NONE,                                9,13,   0, 0,   0, 0};
        case CardId::TANK:               return {1, CT_POWER,  TT_SELF,       CMF_UPG_COST1,                           0, 0,   0, 0,   1, 1};
        // Silent MP (5)
        case CardId::BLADE_SYMPHONY:     return {2, CT_SKILL,  TT_ALL_ALLIES, CMF_UPG_COST1,                           0, 0,   0, 0,   2, 2};
        case CardId::CONCOCT:            return {0, CT_SKILL,  TT_ANY_ALLY,   CMF_NONE,                                0, 0,   0, 0,   3, 4};
        case CardId::FADE:               return {0, CT_SKILL,  TT_ANY_ALLY,   CMF_RETAIN,                              0, 0,   0, 0,   6, 9};
        case CardId::FLANKING:           return {2, CT_SKILL,  TT_ANY_ENEMY,  CMF_UPG_COST1,                           0, 0,   0, 0,   2, 2};
        case CardId::SNEAKY:             return {2, CT_POWER,  TT_SELF,       CMF_SLY,                                 0, 0,   0, 0,   1, 2};
        // Defect MP (5)
        case CardId::ENERGY_SURGE:       return {1, CT_SKILL,  TT_ALL_ALLIES, CMF_EXHAUST,                             0, 0,   0, 0,   2, 3};
        case CardId::HIBERNATE:          return {2, CT_SKILL,  TT_SELF,       CMF_NONE,                                0, 0,   0, 0,   2, 3};
        case CardId::IGNITION:           return {1, CT_SKILL,  TT_ANY_ALLY,   CMF_EXHAUST | CMF_UPG_NO_EXHAUST,        0, 0,   0, 0,   1, 1};
        case CardId::IMITATION_LEARNING: return {1, CT_SKILL,  TT_ANY_ALLY,   CMF_EXHAUST,                             0, 0,   0, 0,   2, 3};
        case CardId::ONE_FOR_ALL:        return {1, CT_POWER,  TT_ALL_ALLIES, CMF_NONE,                                0, 0,   0, 0,   3, 4};
        // Necrobinder MP (5)
        case CardId::CACOPHONY:          return {2, CT_POWER,  TT_SELF,       CMF_NONE,                               66,99,   0, 0,  33,33};
        case CardId::GLIMPSE_BEYOND:     return {1, CT_SKILL,  TT_ALL_ALLIES, CMF_EXHAUST,                             0, 0,   0, 0,   3, 4};
        case CardId::LEGION_OF_BONE:     return {2, CT_SKILL,  TT_ALL_ALLIES, CMF_NONE,                                0, 0,   0, 0,   6, 8};
        case CardId::SOULBOUND:          return {1, CT_POWER,  TT_ANY_ALLY,   CMF_UPG_INNATE,                          0, 0,   0, 0,   1, 1};
        case CardId::UNDERWORLD:         return {2, CT_SKILL,  TT_SELF,       CMF_EXHAUST | CMF_UPG_NO_EXHAUST,        0, 0,   0, 0,   1, 1};
        // Regent MP (5)
        case CardId::CONSTELLATION:      return {0, CT_SKILL,  TT_ANY_ALLY,   CMF_NONE,                                0, 0,   9,12,   1, 1, /*star_cost=*/2};
        case CardId::HAMMER_TIME:        return {2, CT_POWER,  TT_SELF,       CMF_UPG_COST1,                           0, 0,   0, 0,   1, 1};
        case CardId::LARGESSE:           return {0, CT_SKILL,  TT_ANY_ALLY,   CMF_NONE,                                0, 0,   0, 0,   1, 1};
        case CardId::PLOT:               return {1, CT_SKILL,  TT_ALL_ALLIES, CMF_NONE,                                0, 0,   0, 0,   2, 3};
        case CardId::TUTOR:              return {1, CT_SKILL,  TT_ANY_ALLY,   CMF_UPG_COST1,                           0, 0,   0, 0,   1, 1};
        // Fool MP (6)
        case CardId::COMPOST:            return {0, CT_POWER,  TT_SELF,       CMF_NONE,                                0, 0,   0, 0,   1, 2};
        case CardId::COVERING_FIRE:      return {1, CT_POWER,  TT_SELF,       CMF_NONE,                                0, 0,   0, 0,   8,11};
        case CardId::ENRAPTURE:          return {1, CT_SKILL,  TT_ANY_ALLY,   CMF_NONE,                                0, 0,   0, 0,   6, 9};
        case CardId::ENSEMBLE:           return {3, CT_SKILL,  TT_SELF,       CMF_EXHAUST,                             0, 0,   0, 0,   4, 5};
        case CardId::SELF_DEPRECATE:     return {1, CT_SKILL,  TT_ALL_ALLIES, CMF_NONE,                                0, 0,   0, 0,   1, 2};
        case CardId::YOGA:               return {1, CT_SKILL,  TT_ALL_ALLIES, CMF_NONE,                                0, 0,   0, 0,   6, 8};

        default:                       return {1, CT_SKILL,  TT_SELF,      CMF_NONE,   0, 0,   0, 0,   0, 0};
            }
        };
        std::array<CardMeta, NUM_CARDS + 1> tbl{};
        for (int i = 0; i <= NUM_CARDS; ++i) {
            tbl[static_cast<size_t>(i)] = eval(static_cast<CardId>(i));
        }
        return tbl;
    }();
    const uint16_t idx = static_cast<uint16_t>(id);
    return (idx <= NUM_CARDS) ? kCardMetaTable[idx] : CardMeta{1, CT_SKILL, TT_SELF, CMF_NONE, 0, 0, 0, 0, 0, 0};
}

inline bool is_strike_card(CardId id) noexcept {
    return (get_card_meta(id).meta_flags & CMF_STRIKE) != 0;
}

inline bool is_defend_card(CardId id) noexcept {
    return (get_card_meta(id).meta_flags & CMF_DEFEND) != 0;
}

inline bool is_shiv_card(CardId id) noexcept {
    return (get_card_meta(id).meta_flags & CMF_SHIV) != 0;
}

inline bool is_shoot_card(CardId id) noexcept {
    return (get_card_meta(id).meta_flags & CMF_SHOOT) != 0;
}

inline bool is_wah_card(CardId id) noexcept {
    return (get_card_meta(id).meta_flags & CMF_WAH) != 0;
}

inline bool is_cho_card(CardId id) noexcept {
    return (get_card_meta(id).meta_flags & CMF_CHO) != 0;
}

inline bool is_ki_card(CardId id) noexcept {
    return (get_card_meta(id).meta_flags & CMF_KI) != 0;
}

inline bool is_melody_card(CardId id) noexcept {
    return (get_card_meta(id).meta_flags & (CMF_WAH | CMF_CHO | CMF_KI)) != 0;
}

inline bool is_osty_attack_card(CardId id) noexcept {
    return (get_card_meta(id).meta_flags & CMF_OSTY_ATTACK) != 0;
}

inline bool is_card_ethereal(const CardInstance& c, const CardMeta& m) noexcept {
    const bool upg = (c.flags & CF_UPGRADED) != 0;
    const bool base_eth = ((m.meta_flags & CMF_ETHEREAL) != 0) && !(upg && ((m.meta_flags & CMF_UPG_NO_ETHEREAL) != 0));
    return base_eth || ((c.flags & CF_ETHEREAL) != 0) || ((c.afflictions & AFF_HEXED) != 0);
}

inline bool is_card_retain(const CardInstance& c, const CardMeta& m) noexcept {
    const bool upg = (c.flags & CF_UPGRADED) != 0;
    return ((m.meta_flags & CMF_RETAIN) != 0) ||
           (upg && ((m.meta_flags & CMF_UPG_RETAIN) != 0)) ||
           ((c.flags & CF_RETAIN) != 0) ||
           (c.enchant_id == static_cast<uint8_t>(EnchantId::STEADY)) ||
           (c.enchant_id == static_cast<uint8_t>(EnchantId::ROYALLY_APPROVED));
}

inline bool is_necrobinder_supported_card(CardId id) noexcept {
    static const std::array<uint8_t, NUM_CARDS + 1> kSupported = []() {
        std::array<uint8_t, NUM_CARDS + 1> tbl{};
        auto mark = [&](CardId cid) {
            const uint16_t idx = static_cast<uint16_t>(cid);
            if (idx > 0 && idx <= NUM_CARDS) tbl[idx] = 1;
        };
        for (CardId cid : kAllNecroCards) mark(cid);
        mark(CardId::SOUL);
        mark(CardId::SWEEPING_GAZE);
        for (CardId cid : kAllNeutralCards) mark(cid);
        mark(CardId::MAD_SCIENCE);
        mark(CardId::DOWSING);
        mark(CardId::SPOILS_MAP);
        mark(CardId::BYRDONIS_EGG);
        mark(CardId::LANTERN_KEY);
        tbl[static_cast<uint16_t>(CardId::SPLASH)] = 0;
        return tbl;
    }();
    const uint16_t idx = static_cast<uint16_t>(id);
    return (idx > 0 && idx <= NUM_CARDS) && (kSupported[idx] != 0);
}

inline int melodies_this_turn(const PlayerState& p) noexcept {
    return (p.wah_started_turn > 0 ? 1 : 0) +
           (p.cho_started_turn > 0 ? 1 : 0) +
           (p.ki_started_turn > 0 ? 1 : 0);
}

inline bool card_gains_block_for_stretch(const CardInstance& c, const CardMeta& m) noexcept {
    if (c.enchant_id == static_cast<uint8_t>(EnchantId::ADROIT) ||
        c.enchant_id == static_cast<uint8_t>(EnchantId::NIMBLE) ||
        c.enchant_id == static_cast<uint8_t>(EnchantId::GOOPY)) {
        return true;
    }
    if (c.id == CardId::MAD_SCIENCE && (c.misc & 0x4000)) {
        return (((c.misc >> 8) & 0x3) == 2) && ((c.misc & 0xFF) > 0);
    }
    if (m.base_blk > 0 || m.upg_blk > 0) {
        if (c.id == CardId::OFFERING || c.id == CardId::DRUM_OF_BATTLE || c.id == CardId::MAUL) return false;
        return true;
    }
    return c.id == CardId::ENTRENCH || c.id == CardId::FISTICUFFS ||
           c.id == CardId::STACK || c.id == CardId::MIRAGE || c.id == CardId::ESCAPE_PLAN ||
           c.id == CardId::SACRIFICE || c.id == CardId::MIMIC || c.id == CardId::DEMONIC_SHIELD;
}

inline bool is_fool_supported_card(CardId id) noexcept {
    static const std::array<uint8_t, NUM_CARDS + 1> kSupported = []() {
        std::array<uint8_t, NUM_CARDS + 1> tbl{};
        auto mark = [&](CardId cid) {
            const uint16_t idx = static_cast<uint16_t>(cid);
            if (idx > 0 && idx <= NUM_CARDS) tbl[idx] = 1;
        };
        for (CardId cid : kAllFoolCards) mark(cid);
        mark(CardId::SADNESS);
        mark(CardId::JOY);
        mark(CardId::THE_SHOT);
        for (CardId cid : kAllTarotCards) mark(cid);
        mark(CardId::SHIV);
        mark(CardId::SOOT);
        for (CardId cid : kAllNeutralCards) mark(cid);
        mark(CardId::MAD_SCIENCE);
        mark(CardId::DOWSING);
        mark(CardId::SPOILS_MAP);
        mark(CardId::BYRDONIS_EGG);
        mark(CardId::LANTERN_KEY);
        tbl[static_cast<uint16_t>(CardId::SPLASH)] = 0;
        return tbl;
    }();
    const uint16_t idx = static_cast<uint16_t>(id);
    return (idx > 0 && idx <= NUM_CARDS) && (kSupported[idx] != 0);
}

inline bool is_card_sly(const CardInstance& c) noexcept {
    return ((get_card_meta(c.id).meta_flags & CMF_SLY) != 0) ||
           ((c.enchant_flags & (CEF_SLY_COMBAT | CEF_SLY_TURN)) != 0);
}

inline bool is_silent_supported_card(CardId id) noexcept {
    static const std::array<uint8_t, NUM_CARDS + 1> kSupported = []() {
        std::array<uint8_t, NUM_CARDS + 1> tbl{};
        auto mark = [&](CardId cid) {
            const uint16_t idx = static_cast<uint16_t>(cid);
            if (idx > 0 && idx <= NUM_CARDS) tbl[idx] = 1;
        };
        for (CardId cid : kAllSilentCards) mark(cid);
        mark(CardId::SHIV);
        for (CardId cid : kAllNeutralCards) mark(cid);
        mark(CardId::MAD_SCIENCE);
        mark(CardId::DOWSING);
        mark(CardId::SPOILS_MAP);
        mark(CardId::BYRDONIS_EGG);
        mark(CardId::LANTERN_KEY);
        tbl[static_cast<uint16_t>(CardId::SPLASH)] = 0;
        return tbl;
    }();
    const uint16_t idx = static_cast<uint16_t>(id);
    return (idx > 0 && idx <= NUM_CARDS) && (kSupported[idx] != 0);
}

// O(1) lookup: true iff card is an Ironclad, supported Colorless, Ancient, or Event card
// (explicitly excludes CardId::NONE, CardId::SPLASH, and all other characters' class cards).
inline bool is_ironclad_supported_card(CardId id) noexcept {
    static const std::array<uint8_t, NUM_CARDS + 1> kSupported = []() {
        std::array<uint8_t, NUM_CARDS + 1> tbl{};
        auto mark = [&](CardId cid) {
            const uint16_t idx = static_cast<uint16_t>(cid);
            if (idx > 0 && idx <= NUM_CARDS) tbl[idx] = 1;
        };
        for (CardId cid : kAllIroncladCards) mark(cid);
        for (CardId cid : kAllNeutralCards) mark(cid);
        mark(CardId::MAD_SCIENCE);
        mark(CardId::DOWSING);
        mark(CardId::SPOILS_MAP);
        mark(CardId::BYRDONIS_EGG);
        mark(CardId::LANTERN_KEY);
        tbl[static_cast<uint16_t>(CardId::SPLASH)] = 0;
        return tbl;
    }();
    const uint16_t idx = static_cast<uint16_t>(id);
    return (idx > 0 && idx <= NUM_CARDS) && (kSupported[idx] != 0);
}

inline bool is_minion_card(CardId id) noexcept {
    return (get_card_meta(id).meta_flags & CMF_MINION) != 0;
}

inline bool is_regent_supported_card(CardId id) noexcept {
    static const std::array<uint8_t, NUM_CARDS + 1> kSupported = []() {
        std::array<uint8_t, NUM_CARDS + 1> tbl{};
        auto mark = [&](CardId cid) {
            const uint16_t idx = static_cast<uint16_t>(cid);
            if (idx > 0 && idx <= NUM_CARDS) tbl[idx] = 1;
        };
        for (CardId cid : kAllRegentCards) mark(cid);
        mark(CardId::SOVEREIGN_BLADE);
        mark(CardId::MINION_STRIKE);
        mark(CardId::MINION_DIVE_BOMB);
        mark(CardId::MINION_SACRIFICE);
        mark(CardId::DEBRIS);
        for (CardId cid : kAllNeutralCards) mark(cid);
        mark(CardId::MAD_SCIENCE);
        mark(CardId::DOWSING);
        mark(CardId::SPOILS_MAP);
        mark(CardId::BYRDONIS_EGG);
        mark(CardId::LANTERN_KEY);
        tbl[static_cast<uint16_t>(CardId::SPLASH)] = 0;
        return tbl;
    }();
    const uint16_t idx = static_cast<uint16_t>(id);
    return (idx > 0 && idx <= NUM_CARDS) && (kSupported[idx] != 0);
}

inline bool is_defect_supported_card(CardId id) noexcept {
    static const std::array<uint8_t, NUM_CARDS + 1> kSupported = []() {
        std::array<uint8_t, NUM_CARDS + 1> tbl{};
        auto mark = [&](CardId cid) {
            const uint16_t idx = static_cast<uint16_t>(cid);
            if (idx > 0 && idx <= NUM_CARDS) tbl[idx] = 1;
        };
        for (CardId cid : kAllDefectCards) mark(cid);
        mark(CardId::FUEL);
        for (CardId cid : kAllNeutralCards) mark(cid);
        mark(CardId::MAD_SCIENCE);
        mark(CardId::DOWSING);
        mark(CardId::SPOILS_MAP);
        mark(CardId::BYRDONIS_EGG);
        mark(CardId::LANTERN_KEY);
        tbl[static_cast<uint16_t>(CardId::SPLASH)] = 0;
        return tbl;
    }();
    const uint16_t idx = static_cast<uint16_t>(id);
    return (idx > 0 && idx <= NUM_CARDS) && (kSupported[idx] != 0);
}

inline bool is_rare_card(CardId id) noexcept {
    if (is_mp_rare_card(id)) return true;
    switch (id) {
        // 25 Ironclad Rares
        case CardId::AGGRESSION: case CardId::BARRICADE: case CardId::BRAND: case CardId::CASCADE:
        case CardId::CONFLAGRATION: case CardId::CRIMSON_MANTLE: case CardId::DARK_EMBRACE:
        case CardId::DEMON_FORM: case CardId::DOMINATE: case CardId::FEED: case CardId::FIEND_FIRE:
        case CardId::HELLRAISER: case CardId::IMPERVIOUS: case CardId::JUGGERNAUT: case CardId::MANGLE:
        case CardId::NOT_YET: case CardId::OFFERING: case CardId::ONE_TWO_PUNCH: case CardId::PACTS_END:
        case CardId::PRIMAL_FORCE: case CardId::PYRE: case CardId::STOKE: case CardId::TEAR_ASUNDER:
        case CardId::THRASH: case CardId::UNMOVABLE:
        // 22 SP Colorless Rares
        case CardId::ALCHEMIZE: case CardId::ANOINTED: case CardId::BEAT_DOWN: case CardId::BOLAS:
        case CardId::CALAMITY: case CardId::ENTROPY: case CardId::ETERNAL_ARMOR: case CardId::GOLD_AXE:
        case CardId::HAND_OF_GREED: case CardId::HIDDEN_GEM: case CardId::JACKPOT:
        case CardId::MASTER_OF_STRATEGY: case CardId::MAYHEM: case CardId::MY_SHINIES:
        case CardId::NOSTALGIA: case CardId::REND: case CardId::ROLLING_BOULDER: case CardId::SCRAWL:
        case CardId::SECRET_TECHNIQUE: case CardId::SECRET_WEAPON: case CardId::SPLASH:
        case CardId::THE_GAMBIT:
            return true;
        default:
            return is_silent_rare_card(id) || is_fool_rare_card(id) || is_necro_rare_card(id) || is_regent_rare_card(id) || is_defect_rare_card(id);
    }
}

inline bool is_card_playable_type(CardId id, CardType t) noexcept {
    if (id == CardId::NONE) return false;
    if (id == CardId::SLIMED || id == CardId::BECKON || id == CardId::FRANTIC_ESCAPE ||
        id == CardId::TOXIC || id == CardId::DEBRIS ||
        id == CardId::ENTHRALLED || id == CardId::SPORE_MIND) return true;
    return t != CT_STATUS && t != CT_CURSE;
}

// Effective CardType/TargetType helper (handles live-synced MadScience Skill/Power variants packed in c.misc!)
inline CardType get_effective_card_type(const CardInstance& c, const CardMeta& m) noexcept {
    if (c.id == CardId::MAD_SCIENCE && (c.misc & 0x4000)) {
        int tc = (c.misc >> 8) & 0x3;
        if (tc == 2) return CT_SKILL;
        if (tc == 3) return CT_POWER;
        return CT_ATTACK;
    }
    return m.type;
}

inline TargetType get_effective_card_target(const CardInstance& c, const CardMeta& m) noexcept {
    if (c.id == CardId::MAD_SCIENCE && (c.misc & 0x4000)) {
        int tc = (c.misc >> 8) & 0x3;
        return (tc == 1) ? TT_ANY_ENEMY : TT_SELF;
    }
    return m.target;
}

inline TargetType get_combat_card_target(const CombatState& s, const CardInstance& c, const CardMeta& m) noexcept {
    if (c.id == CardId::SHIV && s.player.powers.get(PowerId::FAN_OF_KNIVES_POWER) > 0) {
        return TT_ALL_ENEMY;
    }
    if (c.id == CardId::SOVEREIGN_BLADE && s.player.powers.get(PowerId::SEEKING_EDGE_POWER) > 0) {
        return TT_ALL_ENEMY;
    }
    return get_effective_card_target(c, m);
}

// Fast pre-hoisted card cost helper (zero repeated PowerMap linear scans in hot loops!)
// Exact STS2 Hook order:
//   1. Local card cost (CF_FREE_TURN / CF_FREE_COMBAT -> 0, else base + deltas - Stomp/Pinpoint), clamped >= 0
//   2. TryModifyEnergyCostInCombat (Early): TangledPower (+Amount on Attacks), SpikedGauntlets (+1 on Powers), CuriousPower (-Amount on Powers)
//   3. TryModifyEnergyCostInCombatLate (Late): Corruption (Skills -> 0), and when apply_hand_overrides=true:
//      BrilliantScarf (6th manual play -> 0), FreeAttackPower (Attacks -> 0), FreeSkillPower (Skills -> 0)
// Stage 1 LocalEnergyCost (before combat-wide Power/Relic hooks like BorrowedTime/Tangled/Corruption; used by Bookmark)
inline int get_card_local_energy_cost(
    const CombatState& s,
    const CardInstance& c,
    const CardMeta& m) noexcept
{
    if (m.meta_flags & CMF_XCOST) return s.player.energy;
    int cost = 0;
    if (!(c.flags & (CF_FREE_TURN | CF_FREE_COMBAT))) {
        cost = (c.cost_override >= 0)
            ? c.cost_override
            : ((c.enchant_id == static_cast<uint8_t>(EnchantId::TEZCATARAS_EMBER)) ? 0 : m.cost);
        if ((c.flags & CF_UPGRADED) && c.cost_override < 0 &&
            c.enchant_id != static_cast<uint8_t>(EnchantId::TEZCATARAS_EMBER)) {
            if (m.meta_flags & CMF_UPG_COST2) cost = std::max(0, cost - 2);
            else if (m.meta_flags & CMF_UPG_COST1) cost = std::max(0, cost - 1);
        }
        cost += c.cost_delta_combat;
        cost += c.cost_delta_until_played;
        cost += c.cost_delta_turn;
        if (c.id == CardId::FRANTIC_ESCAPE || c.id == CardId::UP_MY_SLEEVE) {
            cost += c.misc; // FranticEscape (+1/play) & UpMySleeve (-1/play since last Confused/Slither override)
        }
        if (c.id == CardId::STOMP) {
            const int cnt = (c.cost_override >= 0)
                ? std::max(0, static_cast<int>(s.player.attacks_played_turn) - static_cast<int>(c.cost_override_base_cnt))
                : static_cast<int>(s.player.attacks_played_turn);
            cost -= cnt;
        } else if (c.id == CardId::PINPOINT) {
            const int cnt = (c.cost_override >= 0)
                ? std::max(0, static_cast<int>(s.player.skills_played_turn) - static_cast<int>(c.cost_override_base_cnt))
                : static_cast<int>(s.player.skills_played_turn);
            cost -= cnt;
        }
        if (cost < 0) cost = 0;
    }
    return cost;
}

inline int8_t get_card_cost_fast(
    const CombatState& s,
    const CardInstance& c,
    const CardMeta& m,
    CardType eff_type,
    bool has_corrupt,
    bool has_free_atk,
    bool dampened,
    int16_t tangled,
    bool has_free_skl = false,
    bool apply_hand_overrides = true) noexcept
{
    if (m.meta_flags & CMF_XCOST) return s.player.energy;
    (void)dampened;

    // Stage 1: Local card cost (clamped >= 0 before Early hooks!)
    int cost = get_card_local_energy_cost(s, c, m);

    // Stage 2: TryModifyEnergyCostInCombat (Early hooks apply on top of CF_FREE_TURN / CF_FREE_COMBAT!)
    // PowerList runs BEFORE Hand cards in C# Hook.TryModifyEnergyCostInCombat (Tangled before Coda/ChoLimbs)!
    if (eff_type == CT_ATTACK && tangled > 0) {
        cost += tangled;
    }
    if (s.player.powers.count > 0) {
        int16_t bt = s.player.powers.get(PowerId::BORROWED_TIME_POWER);
        if (bt > 0) cost += bt;
    }
    if (c.id == CardId::CHO_LIMBS && (s.player.wah_started_turn > 0 || s.player.ki_started_turn > 0)) {
        cost = std::max(0, cost - 2);
    } else if (c.id == CardId::CODA) {
        cost = std::max(0, cost - 2 * melodies_this_turn(s.player));
    }
    if (eff_type == CT_POWER) {
        if (s.player.relic_mask2 & RF2_SPIKED_GAUNTLETS) cost += 1;
        int16_t curious = s.player.powers.get(PowerId::CURIOUS_POWER);
        if (curious > 0 && cost > 0) cost = std::max(0, cost - static_cast<int>(curious));
    }
    if (cost < 0) cost = 0;

    // Stage 3: TryModifyEnergyCostInCombatLate (Late 0-cost overrides)
    if (eff_type == CT_SKILL && has_corrupt) return 0;
    if (apply_hand_overrides) {
        if ((s.player.relic_mask2 & RF2_BRILLIANT_SCARF) && s.player.manual_cards_played_turn == 5) return 0;
        if (eff_type == CT_SKILL && has_free_skl) return 0;
        if (eff_type == CT_ATTACK && has_free_atk) return 0;
        if (s.player.powers.count > 0) {
            if (eff_type == CT_POWER && s.player.powers.get(PowerId::FREE_POWER_POWER) > 0) return 0;
            if (s.player.powers.get(PowerId::VEILPIERCER_POWER) > 0 && is_card_ethereal(c, m)) return 0;
            int16_t vf = s.player.powers.get(PowerId::VOID_FORM_POWER);
            if (vf > 0 && static_cast<int>(s.player.void_form_played_turn) < static_cast<int>(vf)) return 0;
        }
        // EnsemblePower (2P): next Amount cards played from Hand by allies cost 0 (non-X; X already returned above!)
        if (s.num_players > 1 && !s.ally.is_downed && s.ally.powers.get(PowerId::ENSEMBLE_POWER) > 0) return 0;
    }
    return static_cast<int8_t>(cost);
}

// Effective Star cost in combat (exact sts2.dll CardModel.GetStarCostWithModifiers):
//   - CMF_XSTAR (Stardust): returns current Stars (bypasses CF_FREE_* & VoidForm/BrilliantScarf!)
//   - Non-X Star cards: CF_FREE_TURN / CF_FREE_COMBAT -> 0; BrilliantScarf (6th manual) & VoidFormPower -> 0
inline int16_t get_card_star_cost_in_combat(
    const CombatState& s,
    const CardInstance& c,
    const CardMeta& m,
    bool apply_hand_overrides = true) noexcept
{
    if (m.meta_flags & CMF_XSTAR) return static_cast<int16_t>(s.player.stars);
    if (m.star_cost <= 0) return 0;
    if ((c.flags & (CF_FREE_TURN | CF_FREE_COMBAT)) || (c.star_free_flags & (SFF_FREE_TURN | SFF_FREE_COMBAT))) return 0;
    // P1-11 FIX: Support non-zero live star-cost overrides encoded in upper 6 bits of star_free_flags (zero sim overhead!)
    if ((c.star_free_flags & 0xFCu) != 0) {
        return static_cast<int16_t>((c.star_free_flags >> 2) - 1);
    }
    if (apply_hand_overrides) {
        if ((s.player.relic_mask2 & RF2_BRILLIANT_SCARF) && s.player.manual_cards_played_turn == 5) return 0;
        if (s.player.powers.count > 0) {
            int16_t vf = s.player.powers.get(PowerId::VOID_FORM_POWER);
            if (vf > 0 && static_cast<int>(s.player.void_form_played_turn) < static_cast<int>(vf)) return 0;
        }
    }
    return static_cast<int16_t>(m.star_cost);
}

inline int8_t get_card_cost_in_combat(const CombatState& s, const CardInstance& c, bool apply_hand_overrides = true) noexcept {
    const CardMeta m = get_card_meta(c.id);
    const CardType eff_type = get_effective_card_type(c, m);
    bool has_corrupt = false, has_free_atk = false, has_free_skl = false, dampened = false;
    int16_t tangled = 0;
    if (s.player.powers.count > 0) {
        for (int pi = 0; pi < s.player.powers.count; ++pi) {
            const PowerSlot& ps = s.player.powers.slots[pi];
            if (ps.id == PowerId::CORRUPTION_POWER) has_corrupt = (ps.amount > 0);
            else if (ps.id == PowerId::FREE_ATTACK_POWER) has_free_atk = (ps.amount > 0);
            else if (ps.id == PowerId::FREE_SKILL_POWER) has_free_skl = (ps.amount > 0);
            else if (ps.id == PowerId::DAMPEN_POWER) dampened = (ps.amount > 0);
            else if (ps.id == PowerId::TANGLED_POWER) tangled = ps.amount;
        }
    }
    return get_card_cost_fast(s, c, m, eff_type, has_corrupt, has_free_atk, dampened, tangled, has_free_skl, apply_hand_overrides);
}

} // namespace sts2
