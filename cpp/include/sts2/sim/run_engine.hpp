#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include "sts2/sim/combat_engine.hpp"
#include "sts2/core/generated_macro_tables.hpp"
#include "sts2/sim/map_gen.hpp"

namespace sts2 {

// Unified End-to-End Run Phases
enum RunPhase : uint8_t {
    PHASE_COMBAT        = 0,  // Active combat in CombatState (actions 0..111)
    PHASE_MAP           = 1,  // 2D StandardActMap node choice (actions 112..118)
    PHASE_ANCIENT       = 2,  // Act 1 Neow / Act 2-3 Ancients blessing (actions 119..126)
    PHASE_CARD_REWARD   = 3,  // Post-combat/event card draft (actions 119..124)
    PHASE_SHOP          = 4,  // Merchant inventory (actions 127..141)
    PHASE_REST_SITE     = 5,  // Rest Site options: Heal/Smith/Lift/Dig/Cook/Leave (actions 119..126)
    PHASE_EVENT         = 6,  // Interactive ? Room event (actions 119..126)
    PHASE_TREASURE      = 7,  // Chest relic Take/Skip (actions 119..120)
    PHASE_POTION_REWARD = 8,  // Post-combat potion Take/Replace/Skip (actions 142..147)
    PHASE_DECK_SELECT   = 9,  // Canonical deck card selection: Smith/Remove/Transform/Dup/Enchant (actions 148..191)
    PHASE_RELIC_REWARD  = 10, // Boss/Elite/Event relic Take/Skip (actions 119..120)
    PHASE_DONE          = 11, // Terminal (won or lost)
};

// Purpose of PHASE_DECK_SELECT
enum DeckSelectPurpose : uint8_t {
    DSEL_NONE          = 0,
    DSEL_UPGRADE       = 1, // Rest Smith / Event / Ancient upgrade
    DSEL_REMOVE        = 2, // Shop / Event / Ancient remove
    DSEL_TRANSFORM     = 3, // Event / Ancient transform
    DSEL_DUPLICATE     = 4, // Dolly's Mirror / Clone
    DSEL_ENCHANT       = 5, // Event / Ancient / Relic enchantment
    DSEL_TRANSFORM_UPG = 6, // Astrolabe: transform + upgrade
    DSEL_CLAWS_MAUL         = 7,  // Claws (Orobas): optional 0..6 transform into Maul (preserving upgrade & compatible enchants)
    DSEL_PAELS_TOOTH        = 8,  // PaelsTooth: interactively select up to 5 removable+upgradable cards to store
    DSEL_WOOD_CARVING       = 9,  // WoodCarvings: interactively select 1 Basic removable card to transform into Peck/ToricToughness
    DSEL_AMALGAMATE_STRIKE  = 10, // Amalgamator: interactively select 2 removable Basic Strikes -> UltimateStrike
    DSEL_AMALGAMATE_DEFEND  = 11, // Amalgamator: interactively select 2 removable Basic Defends -> UltimateDefend
    DSEL_REMOVE_OPT         = 12, // ForbiddenGrimoirePower: skippable post-combat CardRemovalReward (ACT_EXT_DECK_SKIP)
};

// Unified flat action layout (E2E_MAX_ACTIONS = 192, multiple of 64 for BF16 Tensor Cores!)
constexpr int E2E_ACT_COMBAT_START  = 0;    // 0..111 (112 combat actions: bit-identical to Micro v2.3!)
constexpr int E2E_ACT_MAP_START     = 112;  // 112..118 (7 next-row columns 0..6)
constexpr int E2E_ACT_OPT_START     = 119;  // 119..126 (8 generic option slots)
constexpr int E2E_ACT_SHOP_START    = 127;  // 127..141 (15 shop slots: 0..4 class, 5..6 colorless, 7..9 relics, 10..12 potions, 13 remove, 14 leave)
constexpr int E2E_ACT_POT_REW_START = 142;  // 142..147 (0=Skip, 1..5=Take into/replace slot 0..4)
constexpr int E2E_ACT_DECK_START    = 148;  // 148..191 (44 canonical distinct deck card slots)
constexpr int E2E_MAX_ACTIONS       = 192;
constexpr int MAX_MASTER_DECK       = 128;
constexpr int MAX_RUN_RELICS        = 48;
constexpr int MAX_EVENT_OPTS        = 6;
constexpr int MAX_CARD_REWARD_OPTS  = 8;
constexpr int MAX_DECK_GROUPS       = 60;

// Extended action IDs (beyond legacy 0..191 flat slots)
constexpr int32_t ACT_EXT_DECK_START            = 200; // 200..259 (up to 60 canonical deck groups)
constexpr int32_t ACT_EXT_CHOICE_START          = 300; // 300..363 (up to 64 un-truncated combat choices)
constexpr int32_t ACT_EXT_OOC_DRINK_START       = 400; // 400..409 (out-of-combat drink potion slot 0..9)
constexpr int32_t ACT_EXT_REST_HATCH            = 410; // Rest Site Hatch option (ByrdonisEgg -> ByrdSwoop)
constexpr int32_t ACT_EXT_CARD_REROLL           = 411; // Card Reward Reroll option (Driftwood)
constexpr int32_t ACT_EXT_DECK_SKIP             = 412; // Cancelable Deck Select Finish/Skip (Claws 0..6)
constexpr int32_t ACT_EXT_COMBAT_POT_START      = 420; // 420..449 (combat potion slots 5..9 x 6 targets)
constexpr int32_t ACT_EXT_OOC_DISCARD_START     = 450; // 450..459 (out-of-combat discard potion slot 0..9)
constexpr int32_t ACT_EXT_POT_REW_REPLACE_START = 460; // 460..469 (potion reward take/replace slot 0..9)
constexpr int32_t ACT_EXT_CARD_TAKE_START       = 470; // 470..477 (card reward take offer 0..7)
constexpr int32_t ACT_EXT_REST_RESTORE          = 413; // Rest Site Restore option (Wuppy -> full MaxHp)
constexpr int32_t ACT_EXT_FAKE_MERCHANT_FIGHT   = 414; // FakeMerchant mid-shop throw FoulPotion -> fight FakeMerchantMonster
constexpr int32_t ACT_EXT_REST_MEND             = 415; // 2P Rest Site Mend option (heal ally 30% MaxHP + ally RegalPillow/StoneHumidifier)
constexpr int32_t ACT_EXT_TREASURE_2P_BASE      = 490; // 490..496: 2P Treasure 2-relic joint allocation

// Master deck card record (persistent across combats & acts)
struct MasterCard {
    CardId  id = CardId::NONE;
    uint8_t upgraded = 0;
    uint8_t enchant_id = 0;
    uint8_t enchant_amt = 0;
    uint8_t _pad = 0;
    int16_t misc = 0; // Persistent forged/card metadata (e.g. TinkerTime MAD_SCIENCE encoding)
};

struct CardOffer {
    CardId  id = CardId::NONE;
    uint8_t upgraded = 0;
    uint8_t enchant_id = 0;
    uint8_t enchant_amt = 0;
    uint8_t rarity = 2; // 2=Common, 3=Uncommon, 4=Rare
};

struct ShopCardSlot {
    CardId  id = CardId::NONE;
    uint8_t upgraded = 0;
    uint8_t enchant_id = 0;
    uint8_t enchant_amt = 0;
    uint8_t rarity = 2;
    uint8_t is_colorless = 0;
    uint8_t on_sale = 0;
    uint8_t sold = 0;
    int16_t base_price = 0;
    int16_t price = 0;
};

struct ShopRelicSlot {
    uint16_t catalog_idx = 0;
    uint8_t  sold = 0;
    uint8_t  _pad = 0;
    int16_t  base_price = 0;
    int16_t  price = 0;
};

struct ShopPotionSlot {
    PotionId id = PotionId::NONE;
    uint8_t  rarity = 2;
    uint8_t  sold = 0;
    int16_t  base_price = 0;
    int16_t  price = 0;
};

struct ShopState {
    ShopCardSlot   cards[7];   // 0..4 Ironclad (2 Atk, 2 Skl, 1 Pwr), 5..6 Colorless (Unc, Rare)
    ShopRelicSlot  relics[3];  // 0..1 RollRarity, 2 Shop rarity
    ShopPotionSlot potions[3];
    int16_t        remove_base_price = 75;
    int16_t        remove_price = 75;
    uint8_t        remove_used_here = 0;
    uint8_t        _pad = 0;
};

// Interactive Event / Ancient Option descriptor (publicly observable by Entity Transformer!)
enum EventEffectKind : uint8_t {
    EVFX_LEAVE              = 0,
    EVFX_STAT_TRADE         = 1,  // HP / MaxHP / Gold / Curse / Heal
    EVFX_GAIN_RELIC         = 2,  // Gain specific catalog relic (+ optional HP/Gold/Curse)
    EVFX_UPGRADE_SELECT     = 3,  // Choose card to upgrade (+ optional HP/Gold)
    EVFX_REMOVE_SELECT      = 4,  // Choose card to remove (+ optional deferred curse AFTER remove!)
    EVFX_TRANSFORM_SEL      = 5,  // Choose card to transform (+ optional HP/Gold)
    EVFX_DUPLICATE_SEL      = 6,  // Choose card to duplicate
    EVFX_ENCHANT_SELECT     = 7,  // Choose card to enchant with (enchant_id, enchant_amt)
    EVFX_GAIN_CARD          = 8,  // Open card reward or gain specific card
    EVFX_GAIN_POTION        = 9,  // Gain random potion(s)
    EVFX_EVENT_COMBAT       = 10, // Trigger combat for bonus relic/gold
    EVFX_UPGRADE_RAND2      = 11, // Upgrade N random cards
    EVFX_AMALGAMATE         = 12, // Amalgamator: remove 2 Basic Strikes/Defends -> UltimateStrike/UltimateDefend
    EVFX_REFLECTIONS        = 13, // Reflections: param=0 downgrade 2 + upgrade 4; param=1 duplicate deck + BadLuck
    EVFX_LIFT_POTION        = 14, // StoneOfAllTime: discard 1 held potion + apply max_hp/hp delta
    EVFX_TRANSFORM_BASIC_TO = 15, // WoodCarvings: interactively select 1 Basic card -> opt.card_id (Peck/ToricToughness)
    EVFX_TINKER_STEP        = 16, // TinkerTime: 2-step interactive MadScience craft (param=type 1..3, sub_param=0 or rider 1..9)
    EVFX_SCROLL_BUNDLE      = 17, // ScrollBoxes: pick 1 of 2 disjoint 3-card bundles (param=0/1)
};

// Sub-modes for EVFX_GAIN_CARD when card_id == CardId::NONE (strict No-S/L deferred rolling!)
enum EventRandCardPool : uint8_t {
    EVRC_CARD_REWARD      = 0, // Open default-odds 3-card Ironclad reward (opt.param = reward count, default 1)
    EVRC_IC_COMMON        = 1, // Single random Common Ironclad card
    EVRC_IC_POWER         = 2, // Single random Ironclad Power card (InfestedAutomaton Study)
    EVRC_IC_ZERO_COST     = 3, // Single random 0-cost Ironclad card (InfestedAutomaton Touch Core)
    EVRC_COLORLESS_REWARD = 4, // Open 3-card skippable Colorless card reward (BrainLeech Rip)
    EVRC_RARE_REWARD      = 5, // Open 3-card Rare Ironclad reward (WaterfallOfObviousSecrets Negotiate)
    EVRC_COMMON_REWARD    = 6, // Open Common-only 4-card Ironclad reward (RoomFullOfCheese Gorge, opt.param rewards)
    EVRC_CARD_REWARD_4    = 7, // Open default-odds 4-card Ironclad reward (BrainLeech Share Knowledge)
    EVRC_TRASH_HEAP_CARD  = 8, // Single random Forgotten card from kTrashHeapCardPool[10] (TrashHeap Grab)
    EVRC_COLORLESS_SINGLE = 9, // Single random Colorless card (EndlessConveyor FriedEel)
};

struct EventOptionDef {
    uint8_t  enabled = 0;
    uint8_t  effect_kind = EVFX_LEAVE;
    int16_t  hp_delta = 0;       // + = heal, - = damage
    int16_t  max_hp_delta = 0;
    int16_t  gold_delta = 0;     // + = gain, - = cost
    uint16_t relic_cat_idx = 0xFFFF;
    CardId   card_id = CardId::NONE;
    CardId   curse_id = CardId::NONE;
    uint8_t  enchant_id = 0;
    uint8_t  enchant_amt = 0;
    uint8_t  param = 0;          // e.g. # cards/relics, combat room kind, reward rarity
    uint8_t  sub_param = 0;      // For unknown EVFX_GAIN_RELIC: rarity (0/2/3/4); for EVFX_GAIN_CARD: EventRandCardPool
};

// Canonical grouping of master deck cards for PHASE_DECK_SELECT (permutation-invariant!)
struct DeckGroupEntry {
    CardId  id = CardId::NONE;
    uint8_t upgraded = 0;
    uint8_t enchant_id = 0;
    uint8_t enchant_amt = 0;
    int16_t misc = 0;
    uint8_t count = 0;
    uint8_t first_deck_idx = 0;
};

// Complete POD End-to-End STS2 v0.114.0 Run State (~12 KB, zero heap allocs, memcpy-cloneable!)
struct RunState {
    RunState() noexcept {}
    // Core progress
    uint8_t  phase = PHASE_ANCIENT;
    uint8_t  return_phase = PHASE_MAP; // Phase to resume after PHASE_DECK_SELECT
    uint8_t  act = 1;                  // 1, 2, 3
    uint8_t  biome = BIOME_OVERGROWTH; // 0..3
    uint8_t  ascension = 10;
    uint8_t  floor = 0;                // Global floor counter (0..52)
    uint8_t  done = 0;
    uint8_t  won = 0;
    uint8_t  is_combat_practice = 0;   // 1 => single-combat Act 2/3 practice slice (ends after 1 combat!)
    uint8_t  practice_started = 0;
    uint8_t  last_step_was_macro = 1;  // 1 if last step was macro, 0 if combat (for separate entropy coef!)
    uint8_t  current_room_type = MPT_ANCIENT;

    // Player persistent stats
    int16_t  hp = 80;
    int16_t  max_hp = 80;
    int16_t  gold = 99;
    int8_t   base_max_energy = 3;
    uint8_t  removals_used = 0;
    uint8_t  potion_slots = 2;         // 2 on A4+, 3 on A0-A3 (+2 with PotionBelt)
    uint8_t  potions_held = 0;
    PotionId potions[MAX_POTIONS] = {};

    // Persistent relics (128-bit combat + 64-bit macro + ordered list for Entity IDs)
    uint64_t combat_relic_lo = 0;
    uint64_t combat_relic_hi = 0;
    uint64_t macro_relic_mask = 0;
    uint8_t  has_burning_blood = 1;
    uint8_t  has_lizard_tail_used = 0;
    uint8_t  joss_paper_ctr = 0;
    uint8_t  girya_lifts = 0;          // 0..3 (+1 Str/lift)
    uint8_t  winged_boots_charges = 0; // 0..3
    uint8_t  silver_crucible_left = 0; // 0..3 (first 3 card rewards upgraded)
    uint8_t  silver_crucible_treasures_seen = 0; // 1st treasure chest suppressed by SilverCrucible
    uint8_t  fishing_rod_ctr = 0;      // Every 3rd Monster combat upgrades 1 random card
    uint8_t  lava_rock_used = 0;       // Act 1 Boss drops 2 extra relics (once)
    uint8_t  silken_tress_used = 0;    // First card reward enchanted w/ Glam (once)
    uint8_t  darv_seen = 0;            // Shared Ancient Darv appears at most once per run
    uint8_t  fur_coat_left = 0;        // Legacy counter (kept for compat; exact map marks below!)
    uint8_t  fur_coat_act = 0;         // Exact sts2.dll FurCoat: act whose map was marked
    uint8_t  fur_coat_marked[MAX_MAP_ROWS] = {}; // Exact sts2.dll FurCoat: 8 random Monster/Elite map coords (col bitmask)
    uint8_t  sword_of_stone_elites = 0;// SwordOfStone: Elite kills toward SwordOfJade (5)
    uint8_t  pumpkin_candle_left = 0;  // PumpkinCandle: remaining lit combats (starts at 5, Kindle +5 at Rest)
    uint8_t  bone_tea_left = 0;        // BoneTea: remaining combats upgrading starting hand (1)
    uint8_t  ember_tea_left = 0;       // EmberTea: remaining combats granting +2 Strength (5)
    uint8_t  tea_discourtesy_left = 0; // TeaOfDiscourtesy: next combat shuffles 2 Dazed into draw pile (1)
    uint8_t  paels_wing_sacrifices = 0;// PaelsWing: skipped card rewards toward next relic (every 2)
    uint8_t  glass_eye_left = 0;       // GlassEye: remaining fixed-rarity rewards (5->2C,2U,1R)
    uint8_t  paels_tooth_count = 0;    // PaelsTooth: stored removed cards returned upgraded 1/combat
    MasterCard paels_tooth_stored[5];
    uint8_t  maw_bank_active = 0;
    uint8_t  tea_set_ready = 0;
    uint8_t  book_five_rings_ctr = 0;
    uint8_t  lasting_candy_ctr = 0;
    // Persistent across-combat relic counters (exact sts2.dll parity)
    uint8_t  happy_flower_ctr = 0;
    uint8_t  nunchaku_ctr = 0;
    uint8_t  pen_nib_ctr = 0;
    uint8_t  tuning_fork_ctr = 0;
    uint8_t  pendulum_ctr = 0;
    uint8_t  pollinous_core_ctr = 0;
    uint8_t  iron_club_ctr = 0;
    uint8_t  fake_happy_flower_ctr = 0; // FakeHappyFlower: 0..4 turns seen (every 5th turn +1 Energy)
    uint8_t  fake_tea_set_ready = 0;    // FakeVenerableTeaSet: armed at RestSite -> +1 Energy Turn 1
    uint8_t  golden_compass_act = 0;   // GoldenCompass: act whose map was replaced by GoldenPathActMap
    // Exact sts2.dll ToyBox wax relic tracking (5 wax relics, melt oldest 1 every 3 combats)
    uint8_t  pending_toy_box_wax = 0;
    uint8_t  offered_relic_is_wax = 0;
    uint8_t  toy_box_wax_count = 0;
    uint8_t  toy_box_wax_melted = 0;
    uint8_t  toy_box_combats_seen = 0;
    uint16_t toy_box_wax_cats[5] = {0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF};
    uint8_t  combats_won_act = 0;
    uint8_t  elites_killed = 0;
    uint8_t  weak_enc_used = 0;
    uint8_t  num_relics = 0;
    RelicId  relic_ids[MAX_RUN_RELICS] = {};
    uint8_t  owned_catalog_bits[(kNumRelicCatalog + 7) / 8] = {};
    uint8_t  seen_catalog_bits[(kNumRelicCatalog + 7) / 8] = {}; // RelicGrabBag depletion (never cleared on remove/trade/melt!)

    // Master deck (persistent)
    uint8_t    deck_count = 0;
    MasterCard deck[MAX_MASTER_DECK];

    // Exact sts2.dll Odds accumulators
    float    card_rare_offset = Sts2MacroConstants::kBaseRareOff;
    float    unk_monster_odds = Sts2MacroConstants::kUnkMonster;
    float    unk_treasure_odds = Sts2MacroConstants::kUnkTreasure;
    float    unk_shop_odds = Sts2MacroConstants::kUnkShop;
    float    potion_drop_odds = Sts2MacroConstants::kPotBaseOdds;

    // Encounter & Event no-repeat bags per Act/Run
    uint8_t  act_boss_idx[2] = {0, 1}; // [0]=first boss, [1]=second boss (A10 Act 3 DoubleBoss!)
    uint8_t  boss_stage = 0;           // 0=first boss, 1=second boss
    uint8_t  last_monster_enc = 255;
    uint16_t seen_weak_mask = 0;
    uint16_t seen_normal_mask = 0;
    uint8_t  seen_elite_mask = 0;
    uint64_t seen_events_mask = 0;

    // Optional training-only Card-Pool Banning (zeroed on run_reset; 0 = disabled / 100% standard STS2)
    static constexpr int MAX_BANNED_CARDS = 16;
    uint8_t  ban_count = 0;
    CardId   banned_cards[MAX_BANNED_CARDS] = {};

    // 2D StandardActMap
    ActMapState map;

    // Active sub-phase state
    // Structured Card Reward Queue (eliminates scalar flag clobbering across NeowsBones / SeaGlass / Kaleidoscope / ColorfulPhilosophers / Driftwood!)
    struct PendingCardReward {
        uint8_t odds_mode = 255;     // 255=infer from room, 0=Reg, 1=Elite, 2=Boss, 4=MandatorySelect, 5=DreamCatcher, 6=CancelableSelect
        uint8_t force_rare = 0;
        uint8_t force_colorless = 0;
        uint8_t char_override = 255; // 255=own, 0..5=specific char, 254=3 distinct off-classes (Kaleidoscope)
        uint8_t offer_count = 0;     // 0=default (3 or 4 w/ LastingCandy), else explicit
        uint8_t force_rarity = 0;    // 0=roll odds, 2=Common, 3=Uncommon, 4=Rare
        uint8_t flags = 0;           // bit0=allow_lasting_candy, bit1=no_pool_mod, bit2=multi_pick_any, bit3=is_glass_eye, bit4=use_lava_lamp
    };
    static constexpr int MAX_PENDING_CR_Q = 10;
    PendingCardReward pending_cr_q[MAX_PENDING_CR_Q] = {};
    uint8_t   pending_cr_cnt = 0;
    uint8_t   reward_return_phase = PHASE_MAP; // PHASE_SHOP for mid-shop Orrery/Cauldron, else PHASE_MAP
    uint8_t   pending_card_rewards = 0;        // Mirror of pending_cr_cnt for diagnostics/legacy checks
    uint8_t   extra_rare_card_rewards = 0;     // WhiteStar: extra Boss-pool Rare card reward after Elite
    uint8_t   card_reward_is_rare = 0;
    uint8_t   card_reward_is_colorless = 0;    // LeadPaperweight: 2 Colorless choices
    uint8_t   card_reward_char_override = 255; // Active/last override (255=own, 0..5=char, 254=3 distinct off-classes)
    uint8_t   allow_cross_class = 0;           // v4.0 runtime toggle: unlock PrismaticGem/Kaleidoscope/SeaGlass/ColorfulPhilosophers/Splash
    uint8_t   card_reward_offer_count = 0;     // 0 = default (3, or 4 w/ LastingCandy)
    uint8_t   card_reward_odds_mode = 255;     // 255 = infer from current_room_type, else 0/1/2/4/5/6
    uint8_t   card_reward_picks_left = 1;      // Multi-pick CardSelectCmd (RoomFullOfCheese: 2 of 8, SeaGlass: 0..5 per batch)
    uint8_t   num_card_offers = 0;
    CardOffer card_offers[MAX_CARD_REWARD_OPTS];
    uint8_t   pending_scroll_boxes = 0;     // ScrollBoxes: pending 2-bundle interactive choice
    CardId    scroll_box_bundles[2][3] = {}; // 2 disjoint 3-card bundles (2 distinct Commons + 1 distinct Uncommon each)

    // Wuppy pet relic persistent HP (0/0 when unowned; 60/60 HelpImmediately or 30/30 BeCautious)
    int16_t   wuppy_hp = 0;
    int16_t   wuppy_max_hp = 0;
    uint8_t   has_hatched_byrdpip = 0; // Set on Rest Site Hatch (ByrdonisEgg -> Byrdpip pet) for Player::HasEventPet()!

    // Pending interactive deck selection queued by Ancient/Shop relics (Pomander/PreciseScissors/NewLeaf/DollysMirror/etc.)
    uint8_t   pending_deck_sel_purpose = DSEL_NONE;
    uint8_t   pending_deck_sel_count = 0;
    uint8_t   pending_deck_sel_ench_id = 0;
    uint8_t   pending_deck_sel_ench_amt = 0;
    CardId    pending_post_dsel_card = CardId::NONE; // Curse/card added AFTER deck selection finishes (no delete-own-curse exploit!)

    // Pending potion / relic reward after combat, treasure, TinyMailbox, or Cauldron
    PotionId  offered_potion = PotionId::NONE;
    uint8_t   pending_potion_rewards = 0;
    uint8_t   pending_relic_rewards = 0;
    uint16_t  offered_relic_cat = 0xFFFF;
    uint8_t   combat_was_lava_intact = 0;

    // Rest site state (supports MiniatureTent multi-option! bit8=Restore Wuppy)
    uint16_t  rest_used_mask = 0; // bit0=Heal, bit1=Smith, bit2=Lift, bit3=Dig, bit4=Cook, bit5=Kindle, bit6=Clone, bit7=Hatch, bit8=Restore

    // Shop state
    ShopState shop;

    // Event / Ancient state
    uint8_t        cur_event_id = 0;
    uint8_t        num_event_opts = 0;
    uint8_t        event_page_step = 0;            // Multi-page counter (AbyssalBaths, TabletOfTruth)
    uint8_t        wongo_ticket_combats_left = 0;  // WongosMysteryTicket: 5 combats -> +3 relics
    uint8_t        endless_conveyor_grabs = 0;     // EndlessConveyor: grab counter (every 5th = SeapunkSalad)
    uint8_t        endless_conveyor_last_dish = 0; // EndlessConveyor: prevent consecutive duplicate dish
    uint8_t        act3_ancient_is_tanx = 0;       // ShrineOfTheWarlord IsAllowed: !(Act.Ancient is Tanx)
    uint8_t        act3_ancient_is_nonupeipe = 0;  // ThermaeNonupeipe IsAllowed: !(Act.Ancient is Nonupeipe)
    uint8_t        bath_robes_used = 0;            // BathRobes: once, full heal before first Boss combat
    uint8_t        combat_primary_card_rew = 0;    // 1 for primary combat card reward (LastingCandy excludes PrayerWheel 2nd & WhiteStar)
    uint8_t        card_reward_can_reroll = 0;     // Driftwood: 1 if current PHASE_CARD_REWARD can be rerolled once
    uint8_t        card_reward_is_select = 0;      // 1 for CardSelectCmd (RoomFullOfCheese/BrainLeech Share/HeftyTablet)
    uint8_t        cur_cr_kind = 0;                // Saved Driftwood reroll params: 0=standard, 1=specific
    uint8_t        cur_cr_mode = 0;
    uint8_t        cur_cr_flags = 0;               // bit0=force_rare, bit1=force_colorless, bit2=use_lava_lamp, bit3=use_rare_offset, bit4=allow_lasting_candy
    uint8_t        cur_cr_override_cnt = 0;
    uint8_t        cur_cr_force_rar = 0;
    uint8_t        cur_cr_spec_type = 0;
    uint8_t        cur_cr_spec_upg = 0;
    uint8_t        cur_cr_char_override = 255;     // Saved Driftwood reroll char_override (255/0..5/254)
    uint8_t        cur_cr_flags2 = 0;              // Saved Driftwood reroll extra flags (bit0=lc_active, bit1=no_pool_mod)
    uint8_t        orobas_sea_glass_char = 255;    // Pre-rolled off-class character for Orobas SeaGlass (visible in obs!)
    uint8_t        event_give_pot_slot = 255;      // Pre-rolled sacrificed potion slot for RanwidTheElder / StoneOfAllTime (visible in obs!)
    uint64_t       slippery_skipped_mask = 0;      // SlipperyBridge HoldOn: bitmask of skipped deck indices (0..63)
    uint16_t       event_give_relic_cat[3] = {0xFFFF, 0xFFFF, 0xFFFF}; // RelicTrader/Ranwid given relics
    EventOptionDef event_opts[MAX_EVENT_OPTS];
    uint8_t        pending_event_combat_relic = 0; // bit0=PunchOff Relic, bit1=PunchOff Potion, bit2=DenseVeg DreamCatcher
    uint8_t        pending_free_shop_remove = 0;   // LordsParasol deferred free removal if shop relic queued deck select
    uint8_t        pending_grimoire_removals = 0;  // ForbiddenGrimoirePower dedicated skippable post-reward CardRemovalReward count (never clobbered by relics!)
    uint8_t        event_combat_tag = 0;           // 0=normal, 3/4/5=BattlewornDummyV1/2/3, 6=FakeMerchant, 7=MysteriousKnight
    uint8_t        event_curric_bucket = 0;        // Stage 8 training-only curriculum bucket (0=authentic, 1=SeaGlass, 2=Wuppy, 3=FakeMerchant+Foul, 4=ColorfulPhilosophers)
    uint8_t        is_multiplayer = 0;             // 1 in 2P Co-op: enables 43 MP cards + MassiveScroll, excludes SilverCrucible/WingedBoots/FakeMerchant

    // Round-8 FakeMerchant shop state & specific reward queues (internal RunState only, zero ABI impact!)
    uint8_t        in_fake_shop = 0;
    uint8_t        fake_shop_sold[6] = {};
    uint16_t       fake_shop_cats[6] = {0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF};
    int16_t        fake_shop_prices[6] = {};
    uint8_t        pending_spec_relic_cnt = 0;
    uint16_t       pending_spec_relics[8] = {};
    uint8_t        pending_spec_pot_cnt = 0;
    PotionId       pending_spec_pots[6] = {};
    uint8_t        pending_spec_card_cnt = 0;
    uint8_t        pending_spec_card_rar[6] = {};
    uint8_t        pending_spec_card_type[6] = {};
    uint8_t        pending_spec_card_upg[6] = {};
    uint8_t        future_pot_slot[3] = {};
    uint8_t        future_pot_rar[3] = {};
    uint8_t        future_pot_type[3] = {};

    // Deck selection state
    uint8_t        deck_sel_purpose = DSEL_NONE;
    uint8_t        deck_sel_remaining = 0;
    uint8_t        deck_sel_enchant_id = 0;
    uint8_t        deck_sel_enchant_amt = 0;
    uint8_t        num_deck_groups = 0;
    DeckGroupEntry deck_groups[MAX_DECK_GROUPS];

    // Embedded full CombatState (zero divergence from Micro combat engine!)
    CombatState combat;

    // Separate deterministic RNG streams (strict No-S/L!)
    Rng map_rng;
    Rng encounter_rng;
    Rng reward_rng;
    Rng shop_rng;
    Rng event_rng;
    Rng combat_seed_rng;

    // Episode diagnostics
    uint32_t total_steps = 0;
    uint16_t macro_steps = 0;
    uint16_t combat_steps = 0;
    uint8_t  max_act_reached = 1;
    // Character & Silent persistent state (carved from 7-byte struct tail alignment pad -> exact 13912B ABI!)
    uint8_t  character = CHAR_IRONCLAD;
    uint16_t silent_relic_mask = 0;          // SilentRelicFlags bitmask (9 official Silent relics)
    uint16_t owned_silent_catalog_bits = 0;  // Ownership bits for catalog indices 264..272
    uint16_t seen_silent_catalog_bits = 0;   // RelicGrabBag depletion bits for catalog indices 264..272
    uint16_t fool_relic_mask = 0;            // FoolRelicFlags bitmask (9 official Fool relics)
    uint16_t owned_fool_catalog_bits = 0;    // Ownership bits for catalog indices 273..281
    uint16_t seen_fool_catalog_bits = 0;     // RelicGrabBag depletion bits for catalog indices 273..281
    uint16_t necro_relic_mask = 0;           // NecroRelicFlags bitmask (9 official Necrobinder relics)
    uint16_t owned_necro_catalog_bits = 0;   // Ownership bits for catalog indices 282..290
    uint16_t seen_necro_catalog_bits = 0;    // RelicGrabBag depletion bits for catalog indices 282..290
    uint16_t regent_relic_mask = 0;          // RegentRelicFlags bitmask (9 official Regent relics)
    uint16_t owned_regent_catalog_bits = 0;  // Ownership bits for catalog indices 291..299
    uint16_t seen_regent_catalog_bits = 0;   // RelicGrabBag depletion bits for catalog indices 291..299
    uint8_t  galactic_dust_ctr = 0;          // GalacticDust run-persistent counter (0..9)
    uint16_t defect_relic_mask = 0;          // DefectRelicFlags bitmask (9 official Defect relics)
    uint16_t owned_defect_catalog_bits = 0;  // Ownership bits for catalog indices 300..308
    uint16_t seen_defect_catalog_bits = 0;   // RelicGrabBag depletion bits for catalog indices 300..308
};

static_assert(std::is_trivially_copyable_v<RunState>, "RunState MUST be trivially copyable POD for zero-copy snapshots!");

// ============================================================================
// Helper utilities: Character, Deck, Relics, Potions, Economy
// ============================================================================

static constexpr int kNumAllRelicCatalog = kNumRelicCatalog + kNumSilentRelics + kNumFoolRelics + kNumNecroRelics + kNumRegentRelics + kNumDefectRelics; // 309

inline CardId char_basic_strike(uint8_t ch) noexcept {
    if (ch == CHAR_SILENT)      return CardId::STRIKE_SILENT;
    if (ch == CHAR_FOOL)        return CardId::STRIKE_FOOL;
    if (ch == CHAR_NECROBINDER) return CardId::STRIKE_NECROBINDER;
    if (ch == CHAR_REGENT)      return CardId::STRIKE_REGENT;
    if (ch == CHAR_DEFECT)      return CardId::STRIKE_DEFECT;
    return CardId::STRIKE_IRONCLAD;
}
inline CardId char_basic_defend(uint8_t ch) noexcept {
    if (ch == CHAR_SILENT)      return CardId::DEFEND_SILENT;
    if (ch == CHAR_FOOL)        return CardId::DEFEND_FOOL;
    if (ch == CHAR_NECROBINDER) return CardId::DEFEND_NECROBINDER;
    if (ch == CHAR_REGENT)      return CardId::DEFEND_REGENT;
    if (ch == CHAR_DEFECT)      return CardId::DEFEND_DEFECT;
    return CardId::DEFEND_IRONCLAD;
}
inline bool is_valid_relic_cat(uint16_t cat_idx) noexcept {
    return cat_idx < kNumAllRelicCatalog;
}
inline RelicId get_catalog_relic_id(uint16_t cat_idx) noexcept {
    if (cat_idx < kNumRelicCatalog) return kRelicCatalog[cat_idx].id;
    if (cat_idx < kFoolRelicCatBase) return kSilentRelicCatalog[cat_idx - kSilentRelicCatBase].id;
    if (cat_idx < kNecroRelicCatBase) return kFoolRelicCatalog[cat_idx - kFoolRelicCatBase].id;
    if (cat_idx < kRegentRelicCatBase) return kNecroRelicCatalog[cat_idx - kNecroRelicCatBase].id;
    if (cat_idx < kDefectRelicCatBase) return kRegentRelicCatalog[cat_idx - kRegentRelicCatBase].id;
    if (cat_idx < kNumAllRelicCatalog) return kDefectRelicCatalog[cat_idx - kDefectRelicCatBase].id;
    return RelicId::NONE;
}
inline uint8_t get_catalog_relic_rarity(uint16_t cat_idx) noexcept {
    if (cat_idx < kNumRelicCatalog) return kRelicCatalog[cat_idx].rarity;
    if (cat_idx < kFoolRelicCatBase) return kSilentRelicCatalog[cat_idx - kSilentRelicCatBase].rarity;
    if (cat_idx < kNecroRelicCatBase) return kFoolRelicCatalog[cat_idx - kFoolRelicCatBase].rarity;
    if (cat_idx < kRegentRelicCatBase) return kNecroRelicCatalog[cat_idx - kNecroRelicCatBase].rarity;
    if (cat_idx < kDefectRelicCatBase) return kRegentRelicCatalog[cat_idx - kRegentRelicCatBase].rarity;
    if (cat_idx < kNumAllRelicCatalog) return kDefectRelicCatalog[cat_idx - kDefectRelicCatBase].rarity;
    return 0;
}
inline bool get_catalog_relic_allowed_in_shops(uint16_t cat_idx) noexcept {
    if (cat_idx < kNumRelicCatalog) return kRelicCatalog[cat_idx].allowed_in_shops != 0;
    if (cat_idx < kFoolRelicCatBase) return kSilentRelicCatalog[cat_idx - kSilentRelicCatBase].allowed_in_shops != 0;
    if (cat_idx < kNecroRelicCatBase) return kFoolRelicCatalog[cat_idx - kFoolRelicCatBase].allowed_in_shops != 0;
    if (cat_idx < kRegentRelicCatBase) return kNecroRelicCatalog[cat_idx - kNecroRelicCatBase].allowed_in_shops != 0;
    if (cat_idx < kDefectRelicCatBase) return kRegentRelicCatalog[cat_idx - kRegentRelicCatBase].allowed_in_shops != 0;
    if (cat_idx < kNumAllRelicCatalog) return kDefectRelicCatalog[cat_idx - kDefectRelicCatBase].allowed_in_shops != 0;
    return false;
}

inline bool run_has_catalog_relic(const RunState& r, uint16_t cat_idx) noexcept {
    if (cat_idx < kNumRelicCatalog) {
        return (r.owned_catalog_bits[cat_idx >> 3] & (1u << (cat_idx & 7))) != 0;
    }
    if (cat_idx < kFoolRelicCatBase) {
        return (r.owned_silent_catalog_bits & (1u << (cat_idx - kSilentRelicCatBase))) != 0;
    }
    if (cat_idx < kNecroRelicCatBase) {
        return (r.owned_fool_catalog_bits & (1u << (cat_idx - kFoolRelicCatBase))) != 0;
    }
    if (cat_idx < kRegentRelicCatBase) {
        return (r.owned_necro_catalog_bits & (1u << (cat_idx - kNecroRelicCatBase))) != 0;
    }
    if (cat_idx < kDefectRelicCatBase) {
        return (r.owned_regent_catalog_bits & (1u << (cat_idx - kRegentRelicCatBase))) != 0;
    }
    if (cat_idx < kNumAllRelicCatalog) {
        return (r.owned_defect_catalog_bits & (1u << (cat_idx - kDefectRelicCatBase))) != 0;
    }
    return true;
}

inline bool run_has_seen_catalog_relic(const RunState& r, uint16_t cat_idx) noexcept {
    if (cat_idx < kNumRelicCatalog) {
        return ((r.seen_catalog_bits[cat_idx >> 3] | r.owned_catalog_bits[cat_idx >> 3]) & (1u << (cat_idx & 7))) != 0;
    }
    if (cat_idx < kFoolRelicCatBase) {
        return ((r.seen_silent_catalog_bits | r.owned_silent_catalog_bits) & (1u << (cat_idx - kSilentRelicCatBase))) != 0;
    }
    if (cat_idx < kNecroRelicCatBase) {
        return ((r.seen_fool_catalog_bits | r.owned_fool_catalog_bits) & (1u << (cat_idx - kFoolRelicCatBase))) != 0;
    }
    if (cat_idx < kRegentRelicCatBase) {
        return ((r.seen_necro_catalog_bits | r.owned_necro_catalog_bits) & (1u << (cat_idx - kNecroRelicCatBase))) != 0;
    }
    if (cat_idx < kDefectRelicCatBase) {
        return ((r.seen_regent_catalog_bits | r.owned_regent_catalog_bits) & (1u << (cat_idx - kRegentRelicCatBase))) != 0;
    }
    if (cat_idx < kNumAllRelicCatalog) {
        return ((r.seen_defect_catalog_bits | r.owned_defect_catalog_bits) & (1u << (cat_idx - kDefectRelicCatBase))) != 0;
    }
    return true;
}

inline void run_mark_seen_catalog_relic(RunState& r, uint16_t cat_idx) noexcept {
    if (cat_idx < kNumRelicCatalog) {
        r.seen_catalog_bits[cat_idx >> 3] |= static_cast<uint8_t>(1u << (cat_idx & 7));
    } else if (cat_idx < kFoolRelicCatBase) {
        r.seen_silent_catalog_bits |= static_cast<uint16_t>(1u << (cat_idx - kSilentRelicCatBase));
    } else if (cat_idx < kNecroRelicCatBase) {
        r.seen_fool_catalog_bits |= static_cast<uint16_t>(1u << (cat_idx - kFoolRelicCatBase));
    } else if (cat_idx < kRegentRelicCatBase) {
        r.seen_necro_catalog_bits |= static_cast<uint16_t>(1u << (cat_idx - kNecroRelicCatBase));
    } else if (cat_idx < kDefectRelicCatBase) {
        r.seen_regent_catalog_bits |= static_cast<uint16_t>(1u << (cat_idx - kRegentRelicCatBase));
    } else if (cat_idx < kNumAllRelicCatalog) {
        r.seen_defect_catalog_bits |= static_cast<uint16_t>(1u << (cat_idx - kDefectRelicCatBase));
    }
}

inline void run_mark_catalog_relic(RunState& r, uint16_t cat_idx) noexcept {
    if (cat_idx < kNumRelicCatalog) {
        r.owned_catalog_bits[cat_idx >> 3] |= static_cast<uint8_t>(1u << (cat_idx & 7));
        r.seen_catalog_bits[cat_idx >> 3]  |= static_cast<uint8_t>(1u << (cat_idx & 7));
    } else if (cat_idx < kFoolRelicCatBase) {
        r.owned_silent_catalog_bits |= static_cast<uint16_t>(1u << (cat_idx - kSilentRelicCatBase));
        r.seen_silent_catalog_bits  |= static_cast<uint16_t>(1u << (cat_idx - kSilentRelicCatBase));
    } else if (cat_idx < kNecroRelicCatBase) {
        r.owned_fool_catalog_bits |= static_cast<uint16_t>(1u << (cat_idx - kFoolRelicCatBase));
        r.seen_fool_catalog_bits  |= static_cast<uint16_t>(1u << (cat_idx - kFoolRelicCatBase));
    } else if (cat_idx < kRegentRelicCatBase) {
        r.owned_necro_catalog_bits |= static_cast<uint16_t>(1u << (cat_idx - kNecroRelicCatBase));
        r.seen_necro_catalog_bits  |= static_cast<uint16_t>(1u << (cat_idx - kNecroRelicCatBase));
    } else if (cat_idx < kDefectRelicCatBase) {
        r.owned_regent_catalog_bits |= static_cast<uint16_t>(1u << (cat_idx - kRegentRelicCatBase));
        r.seen_regent_catalog_bits  |= static_cast<uint16_t>(1u << (cat_idx - kRegentRelicCatBase));
    } else if (cat_idx < kNumAllRelicCatalog) {
        r.owned_defect_catalog_bits |= static_cast<uint16_t>(1u << (cat_idx - kDefectRelicCatBase));
        r.seen_defect_catalog_bits  |= static_cast<uint16_t>(1u << (cat_idx - kDefectRelicCatBase));
    }
}

inline void run_gain_gold(RunState& r, int32_t amount) noexcept {
    if (amount <= 0) return;
    if (r.combat_relic_hi & RF2_ECTOPLASM) return;
    if (r.macro_relic_mask & MRF_BOWLER_HAT) {
        // Exact sts2.dll BowlerHat: amount * 1.25m
        amount = static_cast<int32_t>(std::lround(static_cast<double>(amount) * 1.25));
    }
    r.gold = static_cast<int16_t>(std::min<int32_t>(30000, static_cast<int32_t>(r.gold) + amount));
    if (r.macro_relic_mask & MRF_DRAGON_FRUIT) {
        r.max_hp = static_cast<int16_t>(std::min<int32_t>(999, static_cast<int32_t>(r.max_hp) + 1));
        if (!(r.is_multiplayer && r.hp <= 0)) {
            r.hp = static_cast<int16_t>(std::min<int32_t>(r.max_hp, static_cast<int32_t>(r.hp) + 1));
        }
    }
}

inline void run_heal(RunState& r, int32_t amount) noexcept {
    if (amount <= 0 || r.done) return;
    if (r.is_multiplayer && r.hp <= 0) return; // R2 P1-3: Never resurrect an OOC-dead (0 HP) player in 2P!
    r.hp = static_cast<int16_t>(std::min<int32_t>(r.max_hp, static_cast<int32_t>(r.hp) + amount));
}

inline void run_gain_max_hp(RunState& r, int32_t amount) noexcept {
    if (amount <= 0 || r.done) return;
    r.max_hp = static_cast<int16_t>(std::min<int32_t>(999, static_cast<int32_t>(r.max_hp) + amount));
    if (!(r.is_multiplayer && r.hp <= 0)) {
        r.hp = static_cast<int16_t>(std::min<int32_t>(r.max_hp, static_cast<int32_t>(r.hp) + amount));
    }
}

inline void run_lose_hp(RunState& r, int32_t dmg) noexcept {
    if (dmg <= 0 || r.done) return;
    r.hp = static_cast<int16_t>(r.hp - dmg);
    if (r.hp <= 0) {
        r.hp = 0;
        r.done = 1;
        r.won = 0;
        r.phase = PHASE_DONE;
    }
}

inline void run_recount_potions(RunState& r) noexcept {
    uint8_t c = 0;
    for (int i = 0; i < r.potion_slots && i < MAX_POTIONS; ++i) {
        if (r.potions[i] != PotionId::NONE) c++;
    }
    r.potions_held = c;
}

inline bool run_add_potion_if_space(RunState& r, PotionId pid) noexcept {
    if (pid == PotionId::NONE || (r.combat_relic_hi & RF2_SOZU)) return false;
    for (int i = 0; i < r.potion_slots && i < MAX_POTIONS; ++i) {
        if (r.potions[i] == PotionId::NONE) {
            r.potions[i] = pid;
            run_recount_potions(r);
            return true;
        }
    }
    return false;
}

inline PotionId roll_random_potion(Rng& rng, uint8_t* out_rarity = nullptr, uint8_t character = CHAR_IRONCLAD) noexcept {
    float u = rng.next_float();
    if (character == CHAR_SILENT) {
        if (u < 0.65f) {
            if (out_rarity) *out_rarity = 2;
            return kSilentPotionPoolCommon[rng.next_int(kNum_kSilentPotionPoolCommon)];
        } else if (u < 0.90f) {
            if (out_rarity) *out_rarity = 3;
            return kSilentPotionPoolUncommon[rng.next_int(kNum_kSilentPotionPoolUncommon)];
        } else {
            if (out_rarity) *out_rarity = 4;
            return kSilentPotionPoolRare[rng.next_int(kNum_kSilentPotionPoolRare)];
        }
    }
    if (character == CHAR_FOOL) {
        if (u < 0.65f) {
            if (out_rarity) *out_rarity = 2;
            return kFoolPotionPoolCommon[rng.next_int(kNum_kFoolPotionPoolCommon)];
        } else if (u < 0.90f) {
            if (out_rarity) *out_rarity = 3;
            return kFoolPotionPoolUncommon[rng.next_int(kNum_kFoolPotionPoolUncommon)];
        } else {
            if (out_rarity) *out_rarity = 4;
            return kFoolPotionPoolRare[rng.next_int(kNum_kFoolPotionPoolRare)];
        }
    }
    if (character == CHAR_NECROBINDER) {
        if (u < 0.65f) {
            if (out_rarity) *out_rarity = 2;
            return kNecroPotionPoolCommon[rng.next_int(kNum_kNecroPotionPoolCommon)];
        } else if (u < 0.90f) {
            if (out_rarity) *out_rarity = 3;
            return kNecroPotionPoolUncommon[rng.next_int(kNum_kNecroPotionPoolUncommon)];
        } else {
            if (out_rarity) *out_rarity = 4;
            return kNecroPotionPoolRare[rng.next_int(kNum_kNecroPotionPoolRare)];
        }
    }
    if (character == CHAR_REGENT) {
        if (u < 0.65f) {
            if (out_rarity) *out_rarity = 2;
            return kRegentPotionPoolCommon[rng.next_int(kNum_kRegentPotionPoolCommon)];
        } else if (u < 0.90f) {
            if (out_rarity) *out_rarity = 3;
            return kRegentPotionPoolUncommon[rng.next_int(kNum_kRegentPotionPoolUncommon)];
        } else {
            if (out_rarity) *out_rarity = 4;
            return kRegentPotionPoolRare[rng.next_int(kNum_kRegentPotionPoolRare)];
        }
    }
    if (character == CHAR_DEFECT) {
        if (u < 0.65f) {
            if (out_rarity) *out_rarity = 2;
            return kDefectPotionPoolCommon[rng.next_int(kNum_kDefectPotionPoolCommon)];
        } else if (u < 0.90f) {
            if (out_rarity) *out_rarity = 3;
            return kDefectPotionPoolUncommon[rng.next_int(kNum_kDefectPotionPoolUncommon)];
        } else {
            if (out_rarity) *out_rarity = 4;
            return kDefectPotionPoolRare[rng.next_int(kNum_kDefectPotionPoolRare)];
        }
    }
    if (u < 0.65f) {
        if (out_rarity) *out_rarity = 2;
        return kPotionPoolCommon[rng.next_int(kNum_kPotionPoolCommon)];
    } else if (u < 0.90f) {
        if (out_rarity) *out_rarity = 3;
        return kPotionPoolUncommon[rng.next_int(kNum_kPotionPoolUncommon)];
    } else {
        if (out_rarity) *out_rarity = 4;
        return kPotionPoolRare[rng.next_int(kNum_kPotionPoolRare)];
    }
}

// Exact sts2.dll PotionFactory::CreateRandomPotionOutOfCombat: uniform over all character-eligible OOC potions!
inline PotionId roll_uniform_ooc_potion(Rng& rng, uint8_t character = CHAR_IRONCLAD) noexcept {
    if (character == CHAR_SILENT) {
        const int tot = kNum_kSilentPotionPoolCommon + kNum_kSilentPotionPoolUncommon + kNum_kSilentPotionPoolRare;
        int idx = rng.next_int(tot);
        if (idx < kNum_kSilentPotionPoolCommon) return kSilentPotionPoolCommon[idx];
        idx -= kNum_kSilentPotionPoolCommon;
        if (idx < kNum_kSilentPotionPoolUncommon) return kSilentPotionPoolUncommon[idx];
        return kSilentPotionPoolRare[idx - kNum_kSilentPotionPoolUncommon];
    }
    if (character == CHAR_FOOL) {
        const int tot = kNum_kFoolPotionPoolCommon + kNum_kFoolPotionPoolUncommon + kNum_kFoolPotionPoolRare;
        int idx = rng.next_int(tot);
        if (idx < kNum_kFoolPotionPoolCommon) return kFoolPotionPoolCommon[idx];
        idx -= kNum_kFoolPotionPoolCommon;
        if (idx < kNum_kFoolPotionPoolUncommon) return kFoolPotionPoolUncommon[idx];
        return kFoolPotionPoolRare[idx - kNum_kFoolPotionPoolUncommon];
    }
    if (character == CHAR_NECROBINDER) {
        const int tot = kNum_kNecroPotionPoolCommon + kNum_kNecroPotionPoolUncommon + kNum_kNecroPotionPoolRare;
        int idx = rng.next_int(tot);
        if (idx < kNum_kNecroPotionPoolCommon) return kNecroPotionPoolCommon[idx];
        idx -= kNum_kNecroPotionPoolCommon;
        if (idx < kNum_kNecroPotionPoolUncommon) return kNecroPotionPoolUncommon[idx];
        return kNecroPotionPoolRare[idx - kNum_kNecroPotionPoolUncommon];
    }
    if (character == CHAR_REGENT) {
        const int tot = kNum_kRegentPotionPoolCommon + kNum_kRegentPotionPoolUncommon + kNum_kRegentPotionPoolRare;
        int idx = rng.next_int(tot);
        if (idx < kNum_kRegentPotionPoolCommon) return kRegentPotionPoolCommon[idx];
        idx -= kNum_kRegentPotionPoolCommon;
        if (idx < kNum_kRegentPotionPoolUncommon) return kRegentPotionPoolUncommon[idx];
        return kRegentPotionPoolRare[idx - kNum_kRegentPotionPoolUncommon];
    }
    if (character == CHAR_DEFECT) {
        const int tot = kNum_kDefectPotionPoolCommon + kNum_kDefectPotionPoolUncommon + kNum_kDefectPotionPoolRare;
        int idx = rng.next_int(tot);
        if (idx < kNum_kDefectPotionPoolCommon) return kDefectPotionPoolCommon[idx];
        idx -= kNum_kDefectPotionPoolCommon;
        if (idx < kNum_kDefectPotionPoolUncommon) return kDefectPotionPoolUncommon[idx];
        return kDefectPotionPoolRare[idx - kNum_kDefectPotionPoolUncommon];
    }
    const int tot = kNum_kPotionPoolCommon + kNum_kPotionPoolUncommon + kNum_kPotionPoolRare;
    int idx = rng.next_int(tot);
    if (idx < kNum_kPotionPoolCommon) return kPotionPoolCommon[idx];
    idx -= kNum_kPotionPoolCommon;
    if (idx < kNum_kPotionPoolUncommon) return kPotionPoolUncommon[idx];
    return kPotionPoolRare[idx - kNum_kPotionPoolUncommon];
}

inline bool is_card_upgradable_master(const MasterCard& c) noexcept {
    if (c.id == CardId::DINGY_DAGGER) return true; // Exact sts2.dll DingyDagger: unlimited upgrades!
    if (c.upgraded) return false;
    const CardMeta m = get_card_meta(c.id);
    return m.type != CT_CURSE && m.type != CT_STATUS && c.id != CardId::NONE;
}

inline void upgrade_master_card_in_place(MasterCard& c) noexcept {
    if (c.id == CardId::DINGY_DAGGER) {
        c.upgraded = 1;
        c.misc = static_cast<int16_t>(std::min<int>(50, c.misc + 1));
    } else {
        c.upgraded = 1;
    }
}

inline bool is_card_basic_master(const MasterCard& c) noexcept {
    return c.id == CardId::STRIKE_IRONCLAD || c.id == CardId::DEFEND_IRONCLAD || c.id == CardId::BASH ||
           c.id == CardId::STRIKE_SILENT || c.id == CardId::DEFEND_SILENT ||
           c.id == CardId::NEUTRALIZE || c.id == CardId::SURVIVOR ||
           c.id == CardId::STRIKE_FOOL || c.id == CardId::DEFEND_FOOL || c.id == CardId::FOOLISH_SHOT ||
           c.id == CardId::STRIKE_NECROBINDER || c.id == CardId::DEFEND_NECROBINDER ||
           c.id == CardId::BODYGUARD || c.id == CardId::UNLEASH ||
           c.id == CardId::STRIKE_REGENT || c.id == CardId::DEFEND_REGENT ||
           c.id == CardId::FALLING_STAR || c.id == CardId::VENERATE ||
           c.id == CardId::STRIKE_DEFECT || c.id == CardId::DEFEND_DEFECT ||
           c.id == CardId::ZAP || c.id == CardId::DUALCAST;
}

inline CardType get_master_card_type(const MasterCard& c) noexcept {
    if (c.id == CardId::MAD_SCIENCE && (c.misc & 0x4000)) {
        int tc = (c.misc >> 8) & 0x3;
        if (tc == 2) return CT_SKILL;
        if (tc == 3) return CT_POWER;
        return CT_ATTACK;
    }
    return get_card_meta(c.id).type;
}

inline bool is_card_removable_master(const MasterCard& c) noexcept {
    // Exact sts2.dll CardKeyword.Eternal & CardType.Quest enforcement:
    // AscendersBane, CurseOfTheBell, Greed, Enthralled, BadLuck, Folly, ForbiddenGrimoire (CMF_ETERNAL),
    // Quest cards (ByrdonisEgg, LanternKey, SpoilsMap), and TezcatarasEmber-enchanted cards are non-removable/non-transformable!
    if (c.id == CardId::NONE) return false;
    if (get_card_meta(c.id).meta_flags & CMF_ETERNAL) return false;
    if (c.id == CardId::ASCENDERS_BANE || c.id == CardId::CURSE_OF_THE_BELL ||
        c.id == CardId::GREED || c.id == CardId::ENTHRALLED ||
        c.id == CardId::BAD_LUCK || c.id == CardId::FOLLY ||
        c.id == CardId::BYRDONIS_EGG || c.id == CardId::LANTERN_KEY ||
        c.id == CardId::SPOILS_MAP || c.id == CardId::DOWSING) return false;
    if (c.enchant_id == static_cast<uint8_t>(EnchantId::TEZCATARAS_EMBER)) return false;
    return true;
}

inline bool run_has_removable_card(const RunState& r) noexcept {
    for (int i = 0; i < r.deck_count; ++i) {
        if (is_card_removable_master(r.deck[i])) return true;
    }
    return false;
}

inline bool is_card_enchantable_with(const MasterCard& c, EnchantId eid) noexcept {
    if (c.id == CardId::NONE || c.enchant_id != 0) return false;
    const CardMeta m = get_card_meta(c.id);
    const CardType eff_type = get_master_card_type(c);
    if (eff_type == CT_CURSE || eff_type == CT_STATUS) return false;
    switch (eid) {
        case EnchantId::SHARP:
        case EnchantId::VIGOROUS:
        case EnchantId::MOMENTUM:
        case EnchantId::CORRUPTED:
        case EnchantId::INSTINCT:
            return eff_type == CT_ATTACK;
        case EnchantId::NIMBLE:
            if (c.id == CardId::MAD_SCIENCE && (c.misc & 0x4000)) return eff_type == CT_SKILL;
            if (c.id == CardId::FISTICUFFS || c.id == CardId::ENTRENCH || c.id == CardId::MIRAGE || c.id == CardId::SACRIFICE) return true; // Exact sts2.dll: GainsBlock=true!
            if (c.id == CardId::DRUM_OF_BATTLE || c.id == CardId::OFFERING || c.id == CardId::MAUL) return false;
            return m.base_blk > 0 || m.upg_blk > 0;
        case EnchantId::IMBUED:
            return eff_type == CT_SKILL;
        case EnchantId::SOULS_POWER:
            return (m.meta_flags & CMF_EXHAUST) != 0 && !(c.upgraded && (m.meta_flags & CMF_UPG_NO_EXHAUST));
        case EnchantId::SPIRAL:
            return c.id == CardId::STRIKE_IRONCLAD || c.id == CardId::DEFEND_IRONCLAD ||
                   c.id == CardId::STRIKE_SILENT || c.id == CardId::DEFEND_SILENT ||
                   c.id == CardId::STRIKE_FOOL || c.id == CardId::DEFEND_FOOL ||
                   c.id == CardId::STRIKE_NECROBINDER || c.id == CardId::DEFEND_NECROBINDER ||
                   c.id == CardId::STRIKE_REGENT || c.id == CardId::DEFEND_REGENT ||
                   c.id == CardId::STRIKE_DEFECT || c.id == CardId::DEFEND_DEFECT; // sts2.dll Spiral: Basic Strike/Defend only!
        case EnchantId::SLITHER:
            return !(m.meta_flags & CMF_XCOST) && is_card_playable_type(c.id, eff_type);
        case EnchantId::ROYALLY_APPROVED:
            return eff_type == CT_ATTACK || eff_type == CT_SKILL;
        case EnchantId::GOOPY:
            return is_defend_card(c.id);
        default:
            return true;
    }
}

inline void run_add_card(RunState& r, CardId id, uint8_t upg = 0, uint8_t ench_id = 0, uint8_t ench_amt = 0, int16_t misc = 0, bool allow_bing_bong = true) noexcept {
    if (id == CardId::NONE || r.deck_count >= MAX_MASTER_DECK) return;
    MasterCard mc{id, upg, ench_id, ench_amt, 0, misc};
    const CardType eff_type = get_master_card_type(mc);
    if (!mc.upgraded && eff_type != CT_CURSE && eff_type != CT_STATUS) {
        if (eff_type == CT_ATTACK && (r.macro_relic_mask & MRF_MOLTEN_EGG)) mc.upgraded = 1;
        else if (eff_type == CT_SKILL && (r.macro_relic_mask & MRF_TOXIC_EGG)) mc.upgraded = 1;
        else if (eff_type == CT_POWER && (r.macro_relic_mask & MRF_FROZEN_EGG)) mc.upgraded = 1;
    }
    // Exact sts2.dll FresnelLens::TryModifyCardBeingAddedToDeck (ongoing Nimble 2 on Block cards!)
    if ((r.macro_relic_mask & MRF_FRESNEL_LENS) && mc.enchant_id == 0 && is_card_enchantable_with(mc, EnchantId::NIMBLE)) {
        mc.enchant_id = static_cast<uint8_t>(EnchantId::NIMBLE);
        mc.enchant_amt = 2;
    }
    r.deck[r.deck_count++] = mc;
    if (eff_type == CT_CURSE && (r.macro_relic_mask & MRF_DARKSTONE_PERIAPT)) {
        run_gain_max_hp(r, 6);
    }
    if (r.macro_relic_mask & MRF_LUCKY_FYSH) {
        run_gain_gold(r, 15);
    }
    if (r.macro_relic_mask & MRF_BOOK_OF_FIVE_RINGS) {
        r.book_five_rings_ctr++;
        if (r.book_five_rings_ctr >= 5) {
            r.book_five_rings_ctr = 0;
            run_heal(r, 20); // Exact sts2.dll BookOfFiveRings CanonicalVars: heal 20 HP!
        }
    }
    // Exact sts2.dll BingBong: whenever you add a card to your Deck, add 1 additional copy (non-recursive)!
    if (allow_bing_bong && run_has_catalog_relic(r, kCatIdx_BING_BONG) && r.deck_count < MAX_MASTER_DECK) {
        run_add_card(r, mc.id, mc.upgraded, mc.enchant_id, mc.enchant_amt, mc.misc, /*allow_bing_bong=*/false);
    }
}

inline void run_remove_deck_idx(RunState& r, int idx) noexcept {
    if (idx < 0 || idx >= r.deck_count) return;
    for (int i = idx + 1; i < r.deck_count; ++i) r.deck[i - 1] = r.deck[i];
    r.deck_count--;
}

inline void run_transform_deck_idx(RunState& r, int idx, CardId new_id, uint8_t upg = 0, uint8_t ench_id = 0, uint8_t ench_amt = 0) noexcept {
    if (idx < 0 || idx >= r.deck_count || new_id == CardId::NONE) return;
    run_remove_deck_idx(r, idx);
    run_add_card(r, new_id, upg, ench_id, ench_amt);
}

inline bool is_draft_colorless_card(CardId id) noexcept {
    for (int i = 0; i < kNum_kDraftColorlessUncommon; ++i) if (kDraftColorlessUncommon[i] == id) return true;
    for (int i = 0; i < kNum_kDraftColorlessRare; ++i) if (kDraftColorlessRare[i] == id) return true;
    for (int i = 0; i < 12; ++i) if (kMpColorlessAll[i] == id) return true; // R2 P1-2: MP Colorless transforms stay Colorless!
    return false;
}

inline bool is_transform_colorless_source(CardId id) noexcept {
    if (is_draft_colorless_card(id)) return true;
    // Exact sts2.dll CardFactory::GetDefaultTransformationOptions:
    // Quest, Event, Ancient (incl. Ironclad Corruption/Break & Silent Suppress/WraithForm), Token cards -> ColorlessCardPool!
    if (id == CardId::DOWSING || id == CardId::SPOILS_MAP || id == CardId::BYRDONIS_EGG || id == CardId::LANTERN_KEY ||
        id == CardId::ABUNDANCE || id == CardId::APOTHEOSIS || id == CardId::APPARITION ||
        id == CardId::BREAK_ID || id == CardId::BRIGHTEST_FLAME || id == CardId::CORRUPTION ||
        id == CardId::DIVINE_SHOT || id == CardId::LOST_LUTE ||
        id == CardId::PROTECTOR || id == CardId::FORBIDDEN_GRIMOIRE ||
        id == CardId::METEOR_SHOWER || id == CardId::THE_SEALED_THRONE ||
        id == CardId::BIASED_COGNITION || id == CardId::QUADCAST ||
        id == CardId::MAUL || id == CardId::NEOWS_FURY ||
        id == CardId::RELAX || id == CardId::SUPPRESS || id == CardId::WHISTLE ||
        id == CardId::WISH || id == CardId::WRAITH_FORM ||
        id == CardId::BYRD_SWOOP || id == CardId::CALTROPS || id == CardId::CLASH ||
        id == CardId::DINGY_DAGGER || id == CardId::DISTRACTION || id == CardId::DUAL_WIELD ||
        id == CardId::ENLIGHTENMENT || id == CardId::ENTRENCH || id == CardId::EXTERMINATE ||
        id == CardId::FEEDING_FRENZY || id == CardId::GOD_BYRD || id == CardId::HELLO_WORLD ||
        id == CardId::MAD_SCIENCE || id == CardId::METAMORPHOSIS || id == CardId::MIGHTY_SHIELD ||
        id == CardId::MIGHTY_WEAPON || id == CardId::OUTMANEUVER || id == CardId::PECK ||
        id == CardId::REBOUND || id == CardId::RIP_AND_TEAR || id == CardId::SQUASH ||
        id == CardId::STACK || id == CardId::TORIC_TOUGHNESS) return true;
    return false;
}

// Exact sts2.dll CardFactory::CreateTransformationCard:
//   Curse -> random different Curse from full 18-card CurseCardPool;
//   Colorless/Quest/Event/Ancient -> random different Colorless;
//   Class/Basic -> random different class draftable card (uniform over pool).
inline CardId roll_transformed_card(const MasterCard& orig, Rng& rng, uint8_t character = CHAR_IRONCLAD, bool include_mp = false) noexcept {
    const CardType ct = get_master_card_type(orig);
    if (ct == CT_CURSE) {
        static constexpr CardId kTransformCurses[18] = {
            CardId::ASCENDERS_BANE, CardId::BAD_LUCK, CardId::CLUMSY, CardId::CURSE_OF_THE_BELL,
            CardId::DEBT, CardId::DECAY, CardId::DOUBT, CardId::ENTHRALLED,
            CardId::FOLLY, CardId::GREED, CardId::GUILTY, CardId::INJURY,
            CardId::NORMALITY, CardId::POOR_SLEEP, CardId::REGRET, CardId::SHAME,
            CardId::SPORE_MIND, CardId::WRITHE,
        };
        int avail = 0;
        for (int i = 0; i < 18; ++i) if (kTransformCurses[i] != orig.id) avail++;
        int pick = rng.next_int(std::max(1, avail));
        for (int i = 0; i < 18; ++i) {
            if (kTransformCurses[i] == orig.id) continue;
            if (pick-- == 0) return kTransformCurses[i];
        }
        return kTransformCurses[0];
    }
    if (is_transform_colorless_source(orig.id)) {
        const int mp_n = include_mp ? 12 : 0;
        const int tot = kNum_kDraftColorlessUncommon + kNum_kDraftColorlessRare + mp_n;
        auto at = [&](int idx) noexcept -> CardId {
            if (idx < kNum_kDraftColorlessUncommon) return kDraftColorlessUncommon[idx];
            idx -= kNum_kDraftColorlessUncommon;
            if (idx < kNum_kDraftColorlessRare) return kDraftColorlessRare[idx];
            return kMpColorlessAll[idx - kNum_kDraftColorlessRare];
        };
        CardId pick = at(rng.next_int(tot));
        for (int t = 0; t < 8 && pick == orig.id; ++t) pick = at(rng.next_int(tot));
        return pick;
    }
    const CardId* mp_u = nullptr; int n_mpu = 0;
    const CardId* mp_r = nullptr; int n_mpr = 0;
    if (include_mp) {
        get_mp_class_cards_by_rarity(character, 3, mp_u, n_mpu);
        get_mp_class_cards_by_rarity(character, 4, mp_r, n_mpr);
    }
    auto pick_with_mp = [&](const CardId* c_arr, int n_c, const CardId* u_arr, int n_u, const CardId* r_arr, int n_r) noexcept -> CardId {
        const int tot = n_c + n_u + n_r + n_mpu + n_mpr;
        auto at = [&](int idx) noexcept -> CardId {
            if (idx < n_c) return c_arr[idx];
            idx -= n_c;
            if (idx < n_u) return u_arr[idx];
            idx -= n_u;
            if (idx < n_r) return r_arr[idx];
            idx -= n_r;
            if (idx < n_mpu) return mp_u[idx];
            return mp_r[idx - n_mpu];
        };
        CardId pick = at(rng.next_int(tot));
        for (int t = 0; t < 8 && pick == orig.id; ++t) pick = at(rng.next_int(tot));
        return pick;
    };
    if (character == CHAR_SILENT)
        return pick_with_mp(kDraftSilCommon, kNum_kDraftSilCommon, kDraftSilUncommon, kNum_kDraftSilUncommon, kDraftSilRare, kNum_kDraftSilRare);
    if (character == CHAR_FOOL)
        return pick_with_mp(kDraftFoolCommon, kNum_kDraftFoolCommon, kDraftFoolUncommon, kNum_kDraftFoolUncommon, kDraftFoolRare, kNum_kDraftFoolRare);
    if (character == CHAR_NECROBINDER)
        return pick_with_mp(kDraftNecroCommon, kNum_kDraftNecroCommon, kDraftNecroUncommon, kNum_kDraftNecroUncommon, kDraftNecroRare, kNum_kDraftNecroRare);
    if (character == CHAR_REGENT)
        return pick_with_mp(kDraftRegentCommon, kNum_kDraftRegentCommon, kDraftRegentUncommon, kNum_kDraftRegentUncommon, kDraftRegentRare, kNum_kDraftRegentRare);
    if (character == CHAR_DEFECT)
        return pick_with_mp(kDraftDefectCommon, kNum_kDraftDefectCommon, kDraftDefectUncommon, kNum_kDraftDefectUncommon, kDraftDefectRare, kNum_kDraftDefectRare);
    return pick_with_mp(kDraftIcCommon, kNum_kDraftIcCommon, kDraftIcUncommon, kNum_kDraftIcUncommon, kDraftIcRare, kNum_kDraftIcRare);
}

inline bool is_card_banned(const RunState& r, CardId cid) noexcept {
    const int n = std::min<int>(r.ban_count, RunState::MAX_BANNED_CARDS);
    for (int i = 0; i < n; ++i) {
        if (r.banned_cards[i] == cid) return true;
    }
    return false;
}

inline CardId roll_class_card_by_rarity(Rng& rng, uint8_t rarity, uint8_t character = CHAR_IRONCLAD, bool include_mp = false) noexcept {
    const CardId* sp_ptr = nullptr;
    int sp_n = 0;
    if (character == CHAR_SILENT) {
        if (rarity == 4) { sp_ptr = kDraftSilRare; sp_n = kNum_kDraftSilRare; }
        else if (rarity == 3) { sp_ptr = kDraftSilUncommon; sp_n = kNum_kDraftSilUncommon; }
        else { sp_ptr = kDraftSilCommon; sp_n = kNum_kDraftSilCommon; }
    } else if (character == CHAR_FOOL) {
        if (rarity == 4) { sp_ptr = kDraftFoolRare; sp_n = kNum_kDraftFoolRare; }
        else if (rarity == 3) { sp_ptr = kDraftFoolUncommon; sp_n = kNum_kDraftFoolUncommon; }
        else { sp_ptr = kDraftFoolCommon; sp_n = kNum_kDraftFoolCommon; }
    } else if (character == CHAR_NECROBINDER) {
        if (rarity == 4) { sp_ptr = kDraftNecroRare; sp_n = kNum_kDraftNecroRare; }
        else if (rarity == 3) { sp_ptr = kDraftNecroUncommon; sp_n = kNum_kDraftNecroUncommon; }
        else { sp_ptr = kDraftNecroCommon; sp_n = kNum_kDraftNecroCommon; }
    } else if (character == CHAR_REGENT) {
        if (rarity == 4) { sp_ptr = kDraftRegentRare; sp_n = kNum_kDraftRegentRare; }
        else if (rarity == 3) { sp_ptr = kDraftRegentUncommon; sp_n = kNum_kDraftRegentUncommon; }
        else { sp_ptr = kDraftRegentCommon; sp_n = kNum_kDraftRegentCommon; }
    } else if (character == CHAR_DEFECT) {
        if (rarity == 4) { sp_ptr = kDraftDefectRare; sp_n = kNum_kDraftDefectRare; }
        else if (rarity == 3) { sp_ptr = kDraftDefectUncommon; sp_n = kNum_kDraftDefectUncommon; }
        else { sp_ptr = kDraftDefectCommon; sp_n = kNum_kDraftDefectCommon; }
    } else {
        if (rarity == 4) { sp_ptr = kDraftIcRare; sp_n = kNum_kDraftIcRare; }
        else if (rarity == 3) { sp_ptr = kDraftIcUncommon; sp_n = kNum_kDraftIcUncommon; }
        else { sp_ptr = kDraftIcCommon; sp_n = kNum_kDraftIcCommon; }
    }
    if (include_mp && (rarity == 3 || rarity == 4)) {
        const CardId* mp_ptr = nullptr;
        int mp_n = 0;
        get_mp_class_cards_by_rarity(character, rarity, mp_ptr, mp_n);
        if (mp_n > 0) {
            int pick = rng.next_int(sp_n + mp_n);
            return (pick < sp_n) ? sp_ptr[pick] : mp_ptr[pick - sp_n];
        }
    }
    return sp_ptr[rng.next_int(sp_n)];
}

inline CardId roll_ironclad_card_by_rarity(Rng& rng, uint8_t rarity) noexcept {
    return roll_class_card_by_rarity(rng, rarity, CHAR_IRONCLAD);
}

inline CardId roll_colorless_card_by_rarity(Rng& rng, uint8_t rarity, bool include_mp = false) noexcept {
    if (rarity == 4) {
        if (include_mp) {
            int pick = rng.next_int(kNum_kDraftColorlessRare + 4);
            return (pick < kNum_kDraftColorlessRare) ? kDraftColorlessRare[pick] : kMpColorlessRare[pick - kNum_kDraftColorlessRare];
        }
        return kDraftColorlessRare[rng.next_int(kNum_kDraftColorlessRare)];
    }
    if (include_mp) {
        int pick = rng.next_int(kNum_kDraftColorlessUncommon + 8);
        return (pick < kNum_kDraftColorlessUncommon) ? kDraftColorlessUncommon[pick] : kMpColorlessUncommon[pick - kNum_kDraftColorlessUncommon];
    }
    return kDraftColorlessUncommon[rng.next_int(kNum_kDraftColorlessUncommon)];
}

// Exact sts2.dll CardRarityOdds::Roll & RollWithoutChangingFutureOdds
inline uint8_t roll_card_rarity(RunState& r, int odds_mode /*0=Reg,1=Elite,2=Boss,3=Shop*/, Rng& rng, bool mutate_offset = true, bool use_offset = true) noexcept {
    if (odds_mode == 2) {
        if (mutate_offset) r.card_rare_offset = Sts2MacroConstants::kBaseRareOff;
        return 4;
    }
    const bool a7 = (r.ascension >= 7);
    float base_rare = 0.03f;
    float base_unc = 0.37f;
    if (odds_mode == 0) {
        base_rare = a7 ? Sts2MacroConstants::kRegRareA7 : Sts2MacroConstants::kRegRareA0;
        base_unc = Sts2MacroConstants::kRegUncommon;
    } else if (odds_mode == 1) {
        base_rare = a7 ? Sts2MacroConstants::kEliteRareA7 : Sts2MacroConstants::kEliteRareA0;
        base_unc = Sts2MacroConstants::kEliteUncommon;
    } else {
        base_rare = a7 ? Sts2MacroConstants::kShopRareA7 : Sts2MacroConstants::kShopRareA0;
        base_unc = Sts2MacroConstants::kShopUncommon;
    }
    const float u = rng.next_float();
    // Exact sts2.dll: Shop RollWithoutChangingFutureOdds uses card_rare_offset WITHOUT mutating it;
    // Fixed/Event rolls without UseRarityOdds pass use_offset=false & mutate_offset=false!
    const float rare_thresh = use_offset ? (base_rare + r.card_rare_offset) : base_rare;
    uint8_t rar = 2;
    if (u < rare_thresh) {
        rar = 4;
        if (mutate_offset) r.card_rare_offset = Sts2MacroConstants::kBaseRareOff;
    } else {
        if (u < rare_thresh + base_unc) rar = 3;
        if (mutate_offset) {
            const float grow = a7 ? Sts2MacroConstants::kRarityGrowA7 : Sts2MacroConstants::kRarityGrowA0;
            r.card_rare_offset = std::min(r.card_rare_offset + grow, Sts2MacroConstants::kMaxRareOff);
        }
    }
    return rar;
}

// Exact sts2.dll CardFactory::RollForUpgrade
inline uint8_t roll_card_upgrade(const RunState& r, uint8_t rarity, Rng& rng) noexcept {
    if (rarity == 4) return 0; // sts2.dll never rolls upgrade on Rare card rewards!
    const float scale = (r.ascension >= 7) ? Sts2MacroConstants::kUpgScaleA7 : Sts2MacroConstants::kUpgScaleA0;
    const float chance = static_cast<float>(r.act - 1) * scale;
    const float u = rng.next_float();
    return (u <= chance) ? 1 : 0;
}

// Exact sts2.dll RelicModel.HasUponPickupEffect (15 Common/Uncommon/Rare/Shop relics)
inline bool is_relic_has_pickup_effect(RelicId id) noexcept {
    switch (id) {
        case RelicId::CAULDRON:
        case RelicId::DOLLYS_MIRROR:
        case RelicId::GNARLED_HAMMER:
        case RelicId::KIFUDA:
        case RelicId::LEES_WAFFLE:
        case RelicId::MANGO:
        case RelicId::OLD_COIN:
        case RelicId::ORRERY:
        case RelicId::PEAR:
        case RelicId::POTION_BELT:
        case RelicId::PUNCH_DAGGER:
        case RelicId::ROYAL_STAMP:
        case RelicId::STRAWBERRY:
        case RelicId::WAR_PAINT:
        case RelicId::WHETSTONE:
            return true;
        default:
            return false;
    }
}

// Exact sts2.dll RelicLists.notAllowedLateInAct3 (17 relics forbidden from Act 3 Treasure Chest onward!)
inline bool is_relic_banned_late_act3(RelicId id) noexcept {
    switch (id) {
        case RelicId::AMETHYST_AUBERGINE:
        case RelicId::BOOK_OF_FIVE_RINGS:
        case RelicId::BOWLER_HAT:
        case RelicId::DRAGON_FRUIT:
        case RelicId::FROZEN_EGG:
        case RelicId::GIRYA:
        case RelicId::JUZU_BRACELET:
        case RelicId::LASTING_CANDY:
        case RelicId::LUCKY_FYSH:
        case RelicId::MEAL_TICKET:
        case RelicId::MOLTEN_EGG:
        case RelicId::OLD_COIN:
        case RelicId::PLANISPHERE:
        case RelicId::SHOVEL:
        case RelicId::TOXIC_EGG:
        case RelicId::WHITE_BEAST_STATUE:
        case RelicId::WHITE_STAR:
            return true;
        default:
            return false;
    }
}

// Exact sts2.dll IroncladRelicPool (8 class relics — excluded from TreasureRoom SharedRelicGrabBag!)
inline bool is_ironclad_class_relic(RelicId id) noexcept {
    switch (id) {
        case RelicId::BRIMSTONE:
        case RelicId::BURNING_BLOOD:
        case RelicId::CHARONS_ASHES:
        case RelicId::DEMON_TONGUE:
        case RelicId::PAPER_PHROG:
        case RelicId::RED_SKULL:
        case RelicId::RUINED_HELMET:
        case RelicId::SELF_FORMING_CLAY:
            return true;
        default:
            return false;
    }
}

// Exact sts2.dll RelicModel.IsTradable (RanwidTheElder / RelicTrader):
// Must be Common/Uncommon/Rare/Shop, NOT HasUponPickupEffect, NOT Melted Wax, and NOT UsedUp (LizardTail/MawBank/WingedBoots; Girya IS tradable in v0.115.0)!
inline bool is_relic_tradable_run(const RunState& r, uint16_t cat_idx) noexcept {
    if (!is_valid_relic_cat(cat_idx)) return false;
    const uint8_t rarity = get_catalog_relic_rarity(cat_idx);
    const RelicId id = get_catalog_relic_id(cat_idx);
    if (rarity < 2 || rarity > 5) return false;
    if (is_relic_has_pickup_effect(id)) return false;
    if (id == RelicId::LIZARD_TAIL && r.has_lizard_tail_used) return false;
    if (id == RelicId::MAW_BANK && !r.maw_bank_active) return false;
    if (id == RelicId::WINGED_BOOTS && r.winged_boots_charges == 0) return false;
    return true;
}

inline bool push_card_reward(RunState& r, const RunState::PendingCardReward& spec) noexcept {
    if (r.pending_cr_cnt < RunState::MAX_PENDING_CR_Q) {
        r.pending_cr_q[r.pending_cr_cnt++] = spec;
        r.pending_card_rewards = r.pending_cr_cnt;
        return true;
    }
    return false;
}

inline void clear_card_reward_queue(RunState& r) noexcept {
    r.pending_cr_cnt = 0;
    r.pending_card_rewards = 0;
    r.extra_rare_card_rewards = 0;
    r.card_reward_is_rare = 0;
    r.card_reward_is_colorless = 0;
    r.card_reward_char_override = 255;
    r.card_reward_offer_count = 0;
    r.card_reward_odds_mode = 255;
}

inline bool run_has_event_pet(const RunState& r) noexcept {
    // Exact sts2.dll Player::HasEventPet(): Relics.Any(r => r.AddsPet) || Deck.Any(c => c is ByrdonisEgg)
    if (r.wuppy_max_hp > 0 || r.has_hatched_byrdpip != 0) return true;
    for (int i = 0; i < r.num_relics; ++i) {
        const RelicId id = r.relic_ids[i];
        if (id == RelicId::WUPPY || id == RelicId::BYRDPIP || id == RelicId::PAELS_LEGION) return true;
    }
    for (int i = 0; i < r.deck_count; ++i) {
        if (r.deck[i].id == CardId::BYRDONIS_EGG) return true;
    }
    return false;
}

inline uint16_t pull_relic_from_pool(RunState& r, const uint16_t* pool, int n, Rng& rng, bool for_shop = false, bool shared_only = false, uint8_t silent_extra_rarity = 0) noexcept {
    const bool late_act3 = (r.act >= 3 && r.map.cur_row >= r.map.map_length - 7);
    uint16_t cands[kNumAllRelicCatalog];
    int nc = 0;
    for (int i = 0; i < n && nc < kNumAllRelicCatalog; ++i) {
        uint16_t ci = pool[i];
        if (run_has_seen_catalog_relic(r, ci)) continue;
        const RelicId cid = get_catalog_relic_id(ci);
        if (for_shop && !get_catalog_relic_allowed_in_shops(ci)) continue;
        if (late_act3 && is_relic_banned_late_act3(cid)) continue;
        if (shared_only && (is_ironclad_class_relic(cid) || is_silent_class_relic(cid) || is_fool_class_relic(cid) || is_necro_class_relic(cid) || is_regent_class_relic(cid) || is_defect_class_relic(cid))) continue;
        if (r.character != CHAR_IRONCLAD && is_ironclad_class_relic(cid)) continue;
        cands[nc++] = ci;
    }
    // For Silent / Fool / Necrobinder runs, include class RelicPool relics of the matching rarity (unless shared_only like Treasure Chest)!
    if (r.character == CHAR_SILENT && !shared_only && silent_extra_rarity >= 2 && silent_extra_rarity <= 5) {
        for (uint16_t k = 0; k < kNumSilentRelics && nc < kNumAllRelicCatalog; ++k) {
            const uint16_t ci = static_cast<uint16_t>(kSilentRelicCatBase + k);
            if (kSilentRelicCatalog[k].rarity != silent_extra_rarity) continue;
            if (run_has_seen_catalog_relic(r, ci)) continue;
            if (for_shop && !kSilentRelicCatalog[k].allowed_in_shops) continue;
            cands[nc++] = ci;
        }
    } else if (r.character == CHAR_FOOL && !shared_only && silent_extra_rarity >= 2 && silent_extra_rarity <= 5) {
        for (uint16_t k = 0; k < kNumFoolRelics && nc < kNumAllRelicCatalog; ++k) {
            const uint16_t ci = static_cast<uint16_t>(kFoolRelicCatBase + k);
            if (kFoolRelicCatalog[k].rarity != silent_extra_rarity) continue;
            if (run_has_seen_catalog_relic(r, ci)) continue;
            if (for_shop && !kFoolRelicCatalog[k].allowed_in_shops) continue;
            cands[nc++] = ci;
        }
    } else if (r.character == CHAR_NECROBINDER && !shared_only && silent_extra_rarity >= 2 && silent_extra_rarity <= 5) {
        for (uint16_t k = 0; k < kNumNecroRelics && nc < kNumAllRelicCatalog; ++k) {
            const uint16_t ci = static_cast<uint16_t>(kNecroRelicCatBase + k);
            if (kNecroRelicCatalog[k].rarity != silent_extra_rarity) continue;
            if (run_has_seen_catalog_relic(r, ci)) continue;
            if (for_shop && !kNecroRelicCatalog[k].allowed_in_shops) continue;
            cands[nc++] = ci;
        }
    } else if (r.character == CHAR_REGENT && !shared_only && silent_extra_rarity >= 2 && silent_extra_rarity <= 5) {
        for (uint16_t k = 0; k < kNumRegentRelics && nc < kNumAllRelicCatalog; ++k) {
            const uint16_t ci = static_cast<uint16_t>(kRegentRelicCatBase + k);
            if (kRegentRelicCatalog[k].rarity != silent_extra_rarity) continue;
            if (run_has_seen_catalog_relic(r, ci)) continue;
            if (for_shop && !kRegentRelicCatalog[k].allowed_in_shops) continue;
            cands[nc++] = ci;
        }
    } else if (r.character == CHAR_DEFECT && !shared_only && silent_extra_rarity >= 2 && silent_extra_rarity <= 5) {
        for (uint16_t k = 0; k < kNumDefectRelics && nc < kNumAllRelicCatalog; ++k) {
            const uint16_t ci = static_cast<uint16_t>(kDefectRelicCatBase + k);
            if (kDefectRelicCatalog[k].rarity != silent_extra_rarity) continue;
            if (run_has_seen_catalog_relic(r, ci)) continue;
            if (for_shop && !kDefectRelicCatalog[k].allowed_in_shops) continue;
            cands[nc++] = ci;
        }
    }
    if (nc == 0) return 0xFFFF;
    const uint16_t picked = cands[rng.next_int(nc)];
    // Exact sts2.dll RelicGrabBag: once pulled (offered in shop/treasure/reward), permanently depleted from bag!
    run_mark_seen_catalog_relic(r, picked);
    return picked;
}

// Exact sts2.dll RelicFactory::RollRarity (<0.50 Common, <0.83 Uncommon, else Rare)
inline uint16_t roll_relic_from_bag(RunState& r, Rng& rng, uint8_t force_rarity = 0, bool for_shop = false, bool shared_only = false) noexcept {
    uint8_t rar = force_rarity;
    if (rar == 0) {
        float u = rng.next_float();
        if (u < Sts2MacroConstants::kRelicCommonMax) rar = 2;
        else if (u < Sts2MacroConstants::kRelicUncommonMax) rar = 3;
        else rar = 4;
    }
    uint16_t idx = 0xFFFF;
    if (rar == 2) idx = pull_relic_from_pool(r, kRelicPoolCommon, kNum_kRelicPoolCommon, rng, for_shop, shared_only, 2);
    else if (rar == 3) idx = pull_relic_from_pool(r, kRelicPoolUncommon, kNum_kRelicPoolUncommon, rng, for_shop, shared_only, 3);
    else if (rar == 4) idx = pull_relic_from_pool(r, kRelicPoolRare, kNum_kRelicPoolRare, rng, for_shop, shared_only, 4);
    else if (rar == 5) idx = pull_relic_from_pool(r, kRelicPoolShop, kNum_kRelicPoolShop, rng, for_shop, shared_only, 5);
    else if (rar == 7) idx = pull_relic_from_pool(r, kRelicPoolAncient, kNum_kRelicPoolAncient, rng, for_shop, shared_only, 0);

    // Fallback to next available pool
    if (idx == 0xFFFF) idx = pull_relic_from_pool(r, kRelicPoolCommon, kNum_kRelicPoolCommon, rng, for_shop, shared_only, 2);
    if (idx == 0xFFFF) idx = pull_relic_from_pool(r, kRelicPoolUncommon, kNum_kRelicPoolUncommon, rng, for_shop, shared_only, 3);
    if (idx == 0xFFFF) idx = pull_relic_from_pool(r, kRelicPoolRare, kNum_kRelicPoolRare, rng, for_shop, shared_only, 4);
    return idx;
}

inline void run_upgrade_random_cards(RunState& r, CardType filter_type, int count, Rng& rng) noexcept {
    int cands[MAX_MASTER_DECK];
    int nc = 0;
    for (int i = 0; i < r.deck_count; ++i) {
        if (!is_card_upgradable_master(r.deck[i])) continue;
        if (filter_type != CT_NONE && get_master_card_type(r.deck[i]) != filter_type) continue;
        cands[nc++] = i;
    }
    rng.unstable_shuffle(cands, nc);
    for (int i = 0; i < count && i < nc; ++i) upgrade_master_card_in_place(r.deck[cands[i]]);
}

inline void run_enchant_random_cards(RunState& r, EnchantId eid, uint8_t amt, int count, Rng& rng) noexcept {
    int cands[MAX_MASTER_DECK];
    int nc = 0;
    for (int i = 0; i < r.deck_count; ++i) {
        if (is_card_enchantable_with(r.deck[i], eid)) cands[nc++] = i;
    }
    rng.unstable_shuffle(cands, nc);
    for (int i = 0; i < count && i < nc; ++i) {
        r.deck[cands[i]].enchant_id = static_cast<uint8_t>(eid);
        r.deck[cands[i]].enchant_amt = amt;
    }
}

inline void auto_resolve_pending_deck_sel(RunState& r) noexcept {
    if (r.pending_deck_sel_purpose == DSEL_NONE) return;
    uint8_t prev_purp = r.pending_deck_sel_purpose;
    uint8_t prev_cnt  = std::max<uint8_t>(1, r.pending_deck_sel_count);
    uint8_t prev_eid  = r.pending_deck_sel_ench_id;
    uint8_t prev_eamt = r.pending_deck_sel_ench_amt;
    r.pending_deck_sel_purpose = DSEL_NONE;
    r.pending_deck_sel_count = 0;
    r.pending_deck_sel_ench_id = 0;
    r.pending_deck_sel_ench_amt = 0;
    if (prev_purp == DSEL_UPGRADE) {
        run_upgrade_random_cards(r, CT_NONE, prev_cnt, r.reward_rng);
    } else if (prev_purp == DSEL_REMOVE) {
        for (int rm = 0; rm < prev_cnt; ++rm) {
            int cands[MAX_MASTER_DECK], nc = 0;
            for (int ci = 0; ci < r.deck_count; ++ci) if (is_card_removable_master(r.deck[ci])) cands[nc++] = ci;
            if (nc > 0) run_remove_deck_idx(r, cands[r.reward_rng.next_int(nc)]);
        }
    } else if (prev_purp == DSEL_TRANSFORM) {
        for (int tr = 0; tr < prev_cnt; ++tr) {
            int cands[MAX_MASTER_DECK], nc = 0;
            for (int ci = 0; ci < r.deck_count; ++ci) if (is_card_removable_master(r.deck[ci])) cands[nc++] = ci;
            if (nc > 0) {
                int ti = cands[r.reward_rng.next_int(nc)];
                run_transform_deck_idx(r, ti, roll_transformed_card(r.deck[ti], r.reward_rng, r.character, r.is_multiplayer != 0), 0);
            }
        }
    } else if (prev_purp == DSEL_DUPLICATE) {
        for (int dp = 0; dp < prev_cnt && r.deck_count > 0 && r.deck_count < MAX_MASTER_DECK; ++dp) {
            MasterCard mc = r.deck[r.reward_rng.next_int(r.deck_count)];
            run_add_card(r, mc.id, mc.upgraded, mc.enchant_id, mc.enchant_amt, mc.misc);
        }
    } else if (prev_purp == DSEL_ENCHANT && prev_eid != 0) {
        run_enchant_random_cards(r, static_cast<EnchantId>(prev_eid), prev_eamt, prev_cnt, r.reward_rng);
    }
}

inline void queue_pending_deck_sel(RunState& r, uint8_t purpose, uint8_t count, uint8_t ench_id = 0, uint8_t ench_amt = 0) noexcept {
    if (r.pending_deck_sel_purpose != DSEL_NONE) {
        auto_resolve_pending_deck_sel(r);
    }
    r.pending_deck_sel_purpose = purpose;
    r.pending_deck_sel_count = count;
    r.pending_deck_sel_ench_id = ench_id;
    r.pending_deck_sel_ench_amt = ench_amt;
}

// Obtain a relic from kRelicCatalog / kSilentRelicCatalog and execute all on-obtain effects immediately!
inline void run_obtain_relic(RunState& r, uint16_t cat_idx) noexcept {
    if (!is_valid_relic_cat(cat_idx) || run_has_catalog_relic(r, cat_idx)) return;
    run_mark_catalog_relic(r, cat_idx);
    if (cat_idx >= kDefectRelicCatBase) {
        const DefectRelicCatalogEntry& de = kDefectRelicCatalog[cat_idx - kDefectRelicCatBase];
        if (de.id == RelicId::INFUSED_CORE) {
            // TouchOfOrobas replaces CrackedCore -> InfusedCore in-place!
            r.defect_relic_mask &= static_cast<uint16_t>(~DRF_CRACKED_CORE);
            r.owned_defect_catalog_bits &= ~(1ULL << (kCatIdx_CRACKED_CORE - kDefectRelicCatBase));
            bool replaced = false;
            for (int i = 0; i < r.num_relics; ++i) {
                if (r.relic_ids[i] == RelicId::CRACKED_CORE) {
                    r.relic_ids[i] = RelicId::INFUSED_CORE;
                    replaced = true;
                    break;
                }
            }
            if (!replaced && r.num_relics < MAX_RUN_RELICS) r.relic_ids[r.num_relics++] = de.id;
        } else {
            if (r.num_relics < MAX_RUN_RELICS) r.relic_ids[r.num_relics++] = de.id;
        }
        r.defect_relic_mask |= de.defect_flag;
        return;
    }
    if (cat_idx >= kRegentRelicCatBase) {
        const RegentRelicCatalogEntry& re = kRegentRelicCatalog[cat_idx - kRegentRelicCatBase];
        if (re.id == RelicId::DIVINE_DESTINY) {
            // TouchOfOrobas replaces DivineRight -> DivineDestiny in-place!
            r.regent_relic_mask &= static_cast<uint16_t>(~RGF_DIVINE_RIGHT);
            r.owned_regent_catalog_bits &= ~(1ULL << (kCatIdx_DIVINE_RIGHT - kRegentRelicCatBase));
            bool replaced = false;
            for (int i = 0; i < r.num_relics; ++i) {
                if (r.relic_ids[i] == RelicId::DIVINE_RIGHT) {
                    r.relic_ids[i] = RelicId::DIVINE_DESTINY;
                    replaced = true;
                    break;
                }
            }
            if (!replaced && r.num_relics < MAX_RUN_RELICS) r.relic_ids[r.num_relics++] = re.id;
        } else {
            if (r.num_relics < MAX_RUN_RELICS) r.relic_ids[r.num_relics++] = re.id;
        }
        r.regent_relic_mask |= re.regent_flag;
        return;
    }
    if (cat_idx >= kNecroRelicCatBase) {
        const NecroRelicCatalogEntry& ne = kNecroRelicCatalog[cat_idx - kNecroRelicCatBase];
        if (ne.id == RelicId::PHYLACTERY_UNBOUND) {
            // TouchOfOrobas replaces BoundPhylactery -> PhylacteryUnbound in-place!
            r.necro_relic_mask &= static_cast<uint16_t>(~NRF_BOUND_PHYLACTERY);
            r.owned_necro_catalog_bits &= ~(1ULL << (kCatIdx_BOUND_PHYLACTERY - kNecroRelicCatBase));
            bool replaced = false;
            for (int i = 0; i < r.num_relics; ++i) {
                if (r.relic_ids[i] == RelicId::BOUND_PHYLACTERY) {
                    r.relic_ids[i] = RelicId::PHYLACTERY_UNBOUND;
                    replaced = true;
                    break;
                }
            }
            if (!replaced && r.num_relics < MAX_RUN_RELICS) r.relic_ids[r.num_relics++] = ne.id;
        } else {
            if (r.num_relics < MAX_RUN_RELICS) r.relic_ids[r.num_relics++] = ne.id;
        }
        r.necro_relic_mask |= ne.necro_flag;
        return;
    }
    if (cat_idx >= kFoolRelicCatBase) {
        const FoolRelicCatalogEntry& fe = kFoolRelicCatalog[cat_idx - kFoolRelicCatBase];
        if (fe.id == RelicId::STORYTELLER) {
            // TouchOfOrobas replaces SongBow -> Storyteller in-place!
            r.fool_relic_mask &= static_cast<uint16_t>(~FRF_SONG_BOW);
            bool replaced = false;
            for (int i = 0; i < r.num_relics; ++i) {
                if (r.relic_ids[i] == RelicId::SONG_BOW) {
                    r.relic_ids[i] = RelicId::STORYTELLER;
                    replaced = true;
                    break;
                }
            }
            if (!replaced && r.num_relics < MAX_RUN_RELICS) r.relic_ids[r.num_relics++] = fe.id;
        } else {
            if (r.num_relics < MAX_RUN_RELICS) r.relic_ids[r.num_relics++] = fe.id;
        }
        r.fool_relic_mask |= fe.fool_flag;
        return;
    }
    if (cat_idx >= kSilentRelicCatBase) {
        const SilentRelicCatalogEntry& se = kSilentRelicCatalog[cat_idx - kSilentRelicCatBase];
        if (se.id == RelicId::RING_OF_THE_DRAKE) {
            // TouchOfOrobas replaces RingOfTheSnake -> RingOfTheDrake
            r.silent_relic_mask &= static_cast<uint16_t>(~SRF_RING_OF_THE_SNAKE);
            bool replaced = false;
            for (int i = 0; i < r.num_relics; ++i) {
                if (r.relic_ids[i] == RelicId::RING_OF_THE_SNAKE) {
                    r.relic_ids[i] = RelicId::RING_OF_THE_DRAKE;
                    replaced = true;
                    break;
                }
            }
            if (!replaced && r.num_relics < MAX_RUN_RELICS) r.relic_ids[r.num_relics++] = se.id;
        } else {
            if (r.num_relics < MAX_RUN_RELICS) r.relic_ids[r.num_relics++] = se.id;
        }
        r.silent_relic_mask |= se.silent_flag;
        return;
    }
    const RelicCatalogEntry& e = kRelicCatalog[cat_idx];
    if (e.combat_lo & RF_BLACK_BLOOD) {
        // TouchOfOrobas replaces BurningBlood -> BlackBlood in-place (zero stale BurningBlood in r.relic_ids!)
        r.has_burning_blood = 0;
        bool replaced = false;
        for (int i = 0; i < r.num_relics; ++i) {
            if (r.relic_ids[i] == RelicId::BURNING_BLOOD) {
                r.relic_ids[i] = e.id;
                replaced = true;
                break;
            }
        }
        if (!replaced && r.num_relics < MAX_RUN_RELICS) r.relic_ids[r.num_relics++] = e.id;
    } else {
        if (r.num_relics < MAX_RUN_RELICS) r.relic_ids[r.num_relics++] = e.id;
    }
    r.combat_relic_lo |= e.combat_lo;
    r.combat_relic_hi |= e.combat_hi;
    r.macro_relic_mask |= e.macro_bits;

    // Energy / Belt relics
    if (e.combat_hi & RF2_POTION_BELT) {
        r.potion_slots = static_cast<uint8_t>(std::min<int>(MAX_POTIONS, r.potion_slots + 2));
    }
    if (e.combat_hi & (RF2_VELVET_CHOKER | RF2_PHILOSOPHERS_STONE | RF2_SOZU |
                       RF2_ECTOPLASM | RF2_PRISMATIC_GEM | RF2_SPIKED_GAUNTLETS |
                       RF2_BLESSED_ANTLER | RF2_BLOOD_SOAKED_ROSE | RF2_WHISPERING_EARRING)) {
        r.base_max_energy = static_cast<int8_t>(std::min<int>(8, r.base_max_energy + 1));
    }

    // Immediate on-obtain macro relic effects (verified against sts2.dll!)
    if (e.macro_bits & MRF_STRAWBERRY)       run_gain_max_hp(r, 7);
    if (e.macro_bits & MRF_PEAR)             run_gain_max_hp(r, 10);
    if (e.macro_bits & MRF_MANGO)            run_gain_max_hp(r, 14);
    if (e.macro_bits & MRF_LOOMING_FRUIT)    run_gain_max_hp(r, 31);
    if (e.macro_bits & MRF_LEES_WAFFLE)      { run_gain_max_hp(r, 7); r.hp = r.max_hp; }
    if (e.macro_bits & MRF_OLD_COIN)         run_gain_gold(r, 300);
    if (e.macro_bits & MRF_GOLDEN_PEARL)     run_gain_gold(r, 150);
    if (e.macro_bits & MRF_MAW_BANK)         r.maw_bank_active = 1;
    if (e.macro_bits & MRF_WINGED_BOOTS)     r.winged_boots_charges = 3;
    if (e.macro_bits & MRF_SILVER_CRUCIBLE)  { r.silver_crucible_left = 3; r.silver_crucible_treasures_seen = 0; }
    if (e.macro_bits & MRF_SILKEN_TRESS)     { r.gold = 0; r.silken_tress_used = 0; }
    if (e.macro_bits & MRF_WAR_PAINT)        run_upgrade_random_cards(r, CT_SKILL, 2, r.reward_rng);
    if (e.macro_bits & MRF_WHETSTONE)        run_upgrade_random_cards(r, CT_ATTACK, 2, r.reward_rng);
    if (e.macro_bits & MRF_GNARLED_HAMMER)   queue_pending_deck_sel(r, DSEL_ENCHANT, 3, static_cast<uint8_t>(EnchantId::SHARP), 3);
    if (e.macro_bits & MRF_KIFUDA)           queue_pending_deck_sel(r, DSEL_ENCHANT, 3, static_cast<uint8_t>(EnchantId::ADROIT), 3);
    if (e.macro_bits & MRF_PUNCH_DAGGER)     queue_pending_deck_sel(r, DSEL_ENCHANT, 1, static_cast<uint8_t>(EnchantId::MOMENTUM), 5);
    // Note: MRF_FRESNEL_LENS is an ongoing modifier (rewards, shop, & deck-add), NOT a one-time pickup enchant!
    if (e.macro_bits & MRF_ROYAL_STAMP)      queue_pending_deck_sel(r, DSEL_ENCHANT, 1, static_cast<uint8_t>(EnchantId::ROYALLY_APPROVED), 1);
    if (e.macro_bits & MRF_CAULDRON) {
        if (!(r.combat_relic_hi & RF2_SOZU)) {
            r.pending_potion_rewards = static_cast<uint8_t>(std::min<int>(5, r.pending_potion_rewards + 5));
        }
    }
    if (e.macro_bits & MRF_ORRERY) {
        // sts2.dll Orrery uses 5 RegularEncounter card rewards
        for (int k = 0; k < 5; ++k) push_card_reward(r, {0, 0, 0, 255, 0, 0, 0});
    }

    if (e.id == RelicId::LASTING_CANDY) {
        r.lasting_candy_ctr = 0; // CombatRewardsSeen starts at 0 on pickup (fires on 2nd, 4th, 6th... combat reward!)
    }
    // Exact sts2.dll BloodSoakedRose::AfterObtained -> adds Enthralled curse to master deck!
    if (e.id == RelicId::BLOOD_SOAKED_ROSE) {
        run_add_card(r, CardId::ENTHRALLED, 0);
    }
    // Exact sts2.dll FakeLeesWaffle (+10% MaxHP heal) & FakeMango (+3 MaxHP)
    if (e.id == RelicId::FAKE_LEES_WAFFLE) {
        run_heal(r, std::max<int32_t>(1, static_cast<int32_t>(static_cast<double>(r.max_hp) * 0.1)));
    }
    if (e.id == RelicId::FAKE_MANGO) {
        run_gain_max_hp(r, 3);
    }

    // Exact sts2.dll DollysMirror -> interactive duplicate card selection!
    if (e.id == RelicId::DOLLYS_MIRROR && r.deck_count > 0 && r.deck_count < MAX_MASTER_DECK) {
        queue_pending_deck_sel(r, DSEL_DUPLICATE, 1);
    }

    // =========================================================================
    // Exact sts2.dll Act 1 Neow Ancient Relic On-Obtain Effects (27 singleplayer relics)
    // =========================================================================
    if (e.id == RelicId::CURSED_PEARL) {
        run_add_card(r, CardId::GREED, 0);
        run_gain_gold(r, 333);
    } else if (e.id == RelicId::MASSIVE_SCROLL) {
        // Exact sts2.dll MassiveScroll::AfterObtained: choose 1 of 3 distinct MultiplayerOnly cards from [Owner.Character, Colorless], skippable!
        push_card_reward(r, {6, 0, 0, 253, 3, 0, 0});
    } else if (e.id == RelicId::HEFTY_TABLET) {
        run_add_card(r, CardId::INJURY, 0);
        // CardSelectCmd (odds_mode=6 -> select_mode=2, no PaelsWing / SilverCrucible / SilkenTress / Driftwood)
        push_card_reward(r, {6, 1, 0, 255, 0, 0, 0});
    } else if (e.id == RelicId::LARGE_CAPSULE) {
        for (int k = 0; k < 2; ++k) {
            uint16_t rc = roll_relic_from_bag(r, r.reward_rng, 0);
            if (rc != 0xFFFF) run_obtain_relic(r, rc);
        }
        run_add_card(r, char_basic_strike(r.character), 0);
        run_add_card(r, char_basic_defend(r.character), 0);
    } else if (e.id == RelicId::LEAFY_POULTICE) {
        // Exact sts2.dll LeafyPoultice.cs (FirstOrDefault): transform FIRST removable Basic Strike & FIRST Basic Defend!
        r.max_hp = static_cast<int16_t>(std::max<int32_t>(1, r.max_hp - 12));
        r.hp = std::min(r.hp, r.max_hp);
        const CardId b_str = char_basic_strike(r.character);
        const CardId b_def = char_basic_defend(r.character);
        int s_idx = -1, d_idx = -1;
        for (int i = 0; i < r.deck_count && (s_idx < 0 || d_idx < 0); ++i) {
            if (s_idx < 0 && r.deck[i].id == b_str && is_card_removable_master(r.deck[i])) s_idx = i;
            else if (d_idx < 0 && r.deck[i].id == b_def && is_card_removable_master(r.deck[i])) d_idx = i;
        }
        // Transform higher index first so lower index stays valid!
        if (s_idx >= 0 && d_idx >= 0) {
            if (s_idx > d_idx) {
                run_transform_deck_idx(r, s_idx, roll_transformed_card(r.deck[s_idx], r.reward_rng, r.character, r.is_multiplayer != 0), 0);
                run_transform_deck_idx(r, d_idx, roll_transformed_card(r.deck[d_idx], r.reward_rng, r.character, r.is_multiplayer != 0), 0);
            } else {
                run_transform_deck_idx(r, d_idx, roll_transformed_card(r.deck[d_idx], r.reward_rng, r.character, r.is_multiplayer != 0), 0);
                run_transform_deck_idx(r, s_idx, roll_transformed_card(r.deck[s_idx], r.reward_rng, r.character, r.is_multiplayer != 0), 0);
            }
        } else if (s_idx >= 0) {
            run_transform_deck_idx(r, s_idx, roll_transformed_card(r.deck[s_idx], r.reward_rng, r.character, r.is_multiplayer != 0), 0);
        } else if (d_idx >= 0) {
            run_transform_deck_idx(r, d_idx, roll_transformed_card(r.deck[d_idx], r.reward_rng, r.character, r.is_multiplayer != 0), 0);
        }
    } else if (e.id == RelicId::NEOWS_BONES) {
        // Exact sts2.dll NeowsBones.cs: grants 2 random eligible Neow Ancient relics + 1 random Curse (CanBeGeneratedByModifiers)!
        uint16_t pool[32];
        int np = 0;
        auto try_add = [&](uint16_t cat) {
            if (cat >= kNumRelicCatalog || kRelicCatalog[cat].id == RelicId::NEOWS_BONES) return;
            if (r.is_multiplayer && (kRelicCatalog[cat].id == RelicId::SILVER_CRUCIBLE || kRelicCatalog[cat].id == RelicId::WINGED_BOOTS)) return;
            if (!run_has_catalog_relic(r, cat) && np < 32) pool[np++] = cat;
        };
        for (int i = 0; i < kNum_kNeowCursePool; ++i) try_add(kNeowCursePool[i]);
        for (int i = 0; i < kNum_kNeowPosBasePool; ++i) try_add(kNeowPosBasePool[i]);
        if (r.is_multiplayer) try_add(219); // MassiveScroll (MP-only Neow Ancient relic!)
        if (r.allow_cross_class) try_add(kCatIdx_KALEIDOSCOPE);
        try_add(kCatIdx_LAVA_ROCK);
        try_add(kCatIdx_SMALL_CAPSULE);
        try_add(kCatIdx_NUTRITIOUS_OYSTER);
        try_add(kCatIdx_STONE_HUMIDIFIER);
        try_add(kCatIdx_NEOWS_TALISMAN);
        try_add(kCatIdx_POMANDER);
        r.reward_rng.unstable_shuffle(pool, np);
        int take = std::min(2, np);
        for (int k = 0; k < take; ++k) {
            uint8_t prev_purp = r.pending_deck_sel_purpose;
            uint8_t prev_cnt  = r.pending_deck_sel_count;
            uint8_t prev_eid  = r.pending_deck_sel_ench_id;
            uint8_t prev_eamt = r.pending_deck_sel_ench_amt;
            r.pending_deck_sel_purpose = DSEL_NONE;
            r.pending_deck_sel_count = 0;
            r.pending_deck_sel_ench_id = 0;
            r.pending_deck_sel_ench_amt = 0;
            run_obtain_relic(r, pool[k]);
            if (prev_purp != DSEL_NONE) {
                if (r.pending_deck_sel_purpose == DSEL_NONE) {
                    r.pending_deck_sel_purpose = prev_purp;
                    r.pending_deck_sel_count = prev_cnt;
                    r.pending_deck_sel_ench_id = prev_eid;
                    r.pending_deck_sel_ench_amt = prev_eamt;
                } else if (r.pending_deck_sel_purpose == prev_purp && r.pending_deck_sel_ench_id == prev_eid) {
                    // Same modal kind (e.g. PrecariousShears + PreciseScissors -> 2 + 1 = 3 removals): accumulate count!
                    r.pending_deck_sel_count = static_cast<uint8_t>(std::min<int>(10, static_cast<int>(prev_cnt) + static_cast<int>(r.pending_deck_sel_count)));
                } else {
                    // Different modal kinds: keep 2nd as interactive pending, resolve 1st randomly
                    if (prev_purp == DSEL_UPGRADE) run_upgrade_random_cards(r, CT_NONE, prev_cnt, r.reward_rng);
                    else if (prev_purp == DSEL_REMOVE) {
                        for (int rm = 0; rm < prev_cnt; ++rm) {
                            int cands[MAX_MASTER_DECK], nc = 0;
                            for (int ci = 0; ci < r.deck_count; ++ci) if (is_card_removable_master(r.deck[ci])) cands[nc++] = ci;
                            if (nc > 0) run_remove_deck_idx(r, cands[r.reward_rng.next_int(nc)]);
                        }
                    } else if (prev_purp == DSEL_TRANSFORM) {
                        for (int tr = 0; tr < prev_cnt; ++tr) {
                            int cands[MAX_MASTER_DECK], nc = 0;
                            for (int ci = 0; ci < r.deck_count; ++ci) if (is_card_removable_master(r.deck[ci])) cands[nc++] = ci;
                            if (nc > 0) {
                                int ti = cands[r.reward_rng.next_int(nc)];
                                run_transform_deck_idx(r, ti, roll_transformed_card(r.deck[ti], r.reward_rng, r.character, r.is_multiplayer != 0), 0);
                            }
                        }
                    } else if (prev_purp == DSEL_ENCHANT && prev_eid != 0) {
                        run_enchant_random_cards(r, static_cast<EnchantId>(prev_eid), prev_eamt, prev_cnt, r.reward_rng);
                    }
                }
            }
        }
        static constexpr CardId kNeowBonesCurses[10] = {
            CardId::CLUMSY, CardId::DEBT, CardId::DECAY, CardId::DOUBT, CardId::GUILTY,
            CardId::INJURY, CardId::NORMALITY, CardId::REGRET, CardId::SHAME, CardId::WRITHE
        };
        CardId nb_curse = kNeowBonesCurses[r.reward_rng.next_int(10)];
        if (r.pending_deck_sel_purpose != DSEL_NONE && r.pending_post_dsel_card == CardId::NONE) {
            r.pending_post_dsel_card = nb_curse; // Prevent immediately removing NeowBones' own curse!
        } else {
            run_add_card(r, nb_curse, 0);
        }
    } else if (e.id == RelicId::PRECARIOUS_SHEARS) {
        run_lose_hp(r, 16);
        if (!r.done) {
            r.pending_deck_sel_purpose = DSEL_REMOVE;
            r.pending_deck_sel_count = 2;
        }
    } else if (e.id == RelicId::ARCANE_SCROLL) {
        run_add_card(r, roll_class_card_by_rarity(r.reward_rng, 4, r.character, r.is_multiplayer != 0), 0);
    } else if (e.id == RelicId::KALEIDOSCOPE) {
        // Exact sts2.dll Kaleidoscope: 2 cross-class CardRewards, each 3 distinct off-classes (NoCardPoolModifications)
        if (r.allow_cross_class) {
            push_card_reward(r, {0, 0, 0, 254, 0, 0, 2});
            push_card_reward(r, {0, 0, 0, 254, 0, 0, 2});
        } else {
            push_card_reward(r, {0, 0, 1, 255, 0, 0, 0});
            push_card_reward(r, {0, 0, 1, 255, 0, 0, 0});
        }
    } else if (e.id == RelicId::LEAD_PAPERWEIGHT) {
        // Exact sts2.dll LeadPaperweight.cs: cancelable CardSelectCmd (mode=6 -> select_mode=2, 2 Colorless choices)
        push_card_reward(r, {6, 0, 1, 255, 2, 0, 0});
    } else if (e.id == RelicId::LOST_COFFER) {
        push_card_reward(r, {0, 0, 0, 255, 0, 0, 0});
        if (!(r.combat_relic_hi & RF2_SOZU)) {
            r.pending_potion_rewards = static_cast<uint8_t>(std::min<int>(5, r.pending_potion_rewards + 1));
        }
    } else if (e.id == RelicId::NEOWS_TORMENT) {
        run_add_card(r, CardId::NEOWS_FURY, 0);
    } else if (e.id == RelicId::NEW_LEAF) {
        r.pending_deck_sel_purpose = DSEL_TRANSFORM;
        r.pending_deck_sel_count = 1;
    } else if (e.id == RelicId::PHIAL_HOLSTER) {
        r.potion_slots = static_cast<uint8_t>(std::min<int>(MAX_POTIONS, r.potion_slots + 1));
        for (int k = 0; k < 2; ++k) run_add_potion_if_space(r, roll_random_potion(r.reward_rng, nullptr, r.character));
    } else if (e.id == RelicId::PRECISE_SCISSORS) {
        r.pending_deck_sel_purpose = DSEL_REMOVE;
        r.pending_deck_sel_count = 1;
    } else if (e.id == RelicId::SCROLL_BOXES) {
        // Exact sts2.dll ScrollBoxes.cs: interactive choice between 2 disjoint 3-card bundles (2 distinct Commons + 1 distinct Uncommon each)!
        r.pending_scroll_boxes = static_cast<uint8_t>(std::min<int>(3, r.pending_scroll_boxes + 1));
    } else if (e.id == RelicId::SMALL_CAPSULE) {
        r.pending_relic_rewards = static_cast<uint8_t>(std::min<int>(3, r.pending_relic_rewards + 1));
    } else if (e.id == RelicId::NUTRITIOUS_OYSTER) {
        run_gain_max_hp(r, 11);
    } else if (e.id == RelicId::NEOWS_TALISMAN) {
        // Exact sts2.dll: upgrade last Basic Strike and last Basic Defend
        const CardId b_str = char_basic_strike(r.character);
        const CardId b_def = char_basic_defend(r.character);
        for (int i = r.deck_count - 1; i >= 0; --i) {
            if (r.deck[i].id == b_str && !r.deck[i].upgraded) { r.deck[i].upgraded = 1; break; }
        }
        for (int i = r.deck_count - 1; i >= 0; --i) {
            if (r.deck[i].id == b_def && !r.deck[i].upgraded) { r.deck[i].upgraded = 1; break; }
        }
    } else if (e.id == RelicId::POMANDER) {
        r.pending_deck_sel_purpose = DSEL_UPGRADE;
        r.pending_deck_sel_count = 1;
    }

    // =========================================================================
    // Exact sts2.dll Act 2 & Act 3 Ancient Relic On-Obtain Effects
    // =========================================================================
    else if (e.id == RelicId::TOUCH_OF_OROBAS) {
        // Upgrades BurningBlood -> BlackBlood (IC), RingOfTheSnake -> RingOfTheDrake (Silent), SongBow -> Storyteller (Fool), BoundPhylactery -> PhylacteryUnbound (Necro)!
        if (r.character == CHAR_SILENT) {
            if (r.silent_relic_mask & SRF_RING_OF_THE_SNAKE) run_obtain_relic(r, kCatIdx_RING_OF_THE_DRAKE);
        } else if (r.character == CHAR_FOOL) {
            if (r.fool_relic_mask & FRF_SONG_BOW) run_obtain_relic(r, kCatIdx_STORYTELLER);
        } else if (r.character == CHAR_NECROBINDER) {
            if (r.necro_relic_mask & NRF_BOUND_PHYLACTERY) run_obtain_relic(r, kCatIdx_PHYLACTERY_UNBOUND);
        } else if (r.character == CHAR_REGENT) {
            if (r.regent_relic_mask & RGF_DIVINE_RIGHT) run_obtain_relic(r, kCatIdx_DIVINE_DESTINY);
        } else if (r.character == CHAR_DEFECT) {
            if (r.defect_relic_mask & DRF_CRACKED_CORE) run_obtain_relic(r, kCatIdx_INFUSED_CORE);
        } else {
            if (r.has_burning_blood) run_obtain_relic(r, kCatIdx_BLACK_BLOOD);
        }
    } else if (e.id == RelicId::SAND_CASTLE) {
        run_upgrade_random_cards(r, CT_NONE, 6, r.reward_rng);
    } else if (e.id == RelicId::GLASS_EYE) {
        // Exact sts2.dll GlassEye: 5 card rewards (2 Common, 2 Uncommon, 1 Rare)
        static constexpr uint8_t kGeRar[5] = {2, 2, 3, 3, 4};
        for (int k = 0; k < 5; ++k) {
            if (push_card_reward(r, {0, 0, 0, 255, 0, kGeRar[k], 8})) {
                r.glass_eye_left = static_cast<uint8_t>(std::min<int>(10, r.glass_eye_left + 1));
            }
        }
    } else if (e.id == RelicId::ALCHEMICAL_COFFER) {
        // Exact sts2.dll AlchemicalCoffer.cs: GrowPotionSlots(4) + 4 distinct OOC potions!
        r.potion_slots = static_cast<uint8_t>(std::min<int>(MAX_POTIONS, r.potion_slots + 4));
        PotionId picked[4] = {};
        int np = 0;
        for (int k = 0; k < 4; ++k) {
            PotionId pid = roll_random_potion(r.reward_rng, nullptr, r.character);
            for (int tries = 0; tries < 24; ++tries) {
                bool dup = false;
                for (int j = 0; j < np; ++j) if (picked[j] == pid) { dup = true; break; }
                if (!dup) break;
                pid = roll_random_potion(r.reward_rng, nullptr, r.character);
            }
            picked[np++] = pid;
            run_add_potion_if_space(r, pid);
        }
    } else if (e.id == RelicId::PAELS_TOOTH) {
        // Exact sts2.dll PaelsTooth.cs: interactively select up to 5 removable+upgradable cards to store & return upgraded!
        int elig = 0;
        for (int i = 0; i < r.deck_count; ++i) {
            if (is_card_removable_master(r.deck[i]) && is_card_upgradable_master(r.deck[i])) elig++;
        }
        int take = std::min<int>(5 - static_cast<int>(r.paels_tooth_count), elig);
        if (take > 0) {
            queue_pending_deck_sel(r, DSEL_PAELS_TOOTH, static_cast<uint8_t>(take));
        }
    } else if (e.id == RelicId::PAELS_WING) {
        // Exact sts2.dll PaelsWing: grants NOTHING on obtain; skipping 2 card rewards grants 1 relic!
    } else if (e.id == RelicId::PUMPKIN_CANDLE) {
        // Exact sts2.dll PumpkinCandle: starts with 5 lit combats, rekindled (+5) at Rest Site!
        r.pumpkin_candle_left = static_cast<uint8_t>(std::min<int>(25, r.pumpkin_candle_left + 5));
    } else if (e.id == RelicId::YUMMY_COOKIE) {
        // Exact sts2.dll YummyCookie: interactively upgrade 4 cards
        r.pending_deck_sel_purpose = DSEL_UPGRADE;
        r.pending_deck_sel_count = 4;
    } else if (e.id == RelicId::NUTRITIOUS_SOUP) {
        const CardId b_str = char_basic_strike(r.character);
        for (int i = 0; i < r.deck_count; ++i) {
            if (r.deck[i].id == b_str && r.deck[i].enchant_id == 0) {
                r.deck[i].enchant_id = static_cast<uint8_t>(EnchantId::TEZCATARAS_EMBER);
                r.deck[i].enchant_amt = 1;
            }
        }
    } else if (e.id == RelicId::BIIIG_HUG) {
        // Exact sts2.dll BiiigHug: remove 4 cards on obtain; RF2_BIIIG_HUG inserts Soot into Draw on EVERY shuffle in combat!
        r.pending_deck_sel_purpose = DSEL_REMOVE;
        r.pending_deck_sel_count = 4;
    } else if (e.id == RelicId::STORYBOOK) {
        run_add_card(r, CardId::BRIGHTEST_FLAME, 0);
    } else if (e.id == RelicId::SIGNET_RING) {
        run_gain_gold(r, 888);
    } else if (e.id == RelicId::JEWELRY_BOX) {
        run_add_card(r, CardId::APOTHEOSIS, 0);
    } else if (e.id == RelicId::BEAUTIFUL_BRACELET) {
        run_enchant_random_cards(r, EnchantId::SWIFT, 2, 4, r.reward_rng);
    } else if (e.id == RelicId::CLAWS) {
        // Exact sts2.dll Claws (Orobas): interactively select 0..6 transformable cards -> Maul (preserving upgrade & compatible enchant)!
        r.pending_deck_sel_purpose = DSEL_CLAWS_MAUL;
        r.pending_deck_sel_count = 6;
    } else if (e.id == RelicId::TANXS_WHISTLE) {
        run_add_card(r, CardId::WHISTLE, 0);
    } else if (e.id == RelicId::TRI_BOOMERANG) {
        // Exact sts2.dll TriBoomerang: interactively enchant 3 Attacks w/ Instinct 1
        r.pending_deck_sel_purpose = DSEL_ENCHANT;
        r.pending_deck_sel_count = 3;
        r.pending_deck_sel_ench_id = static_cast<uint8_t>(EnchantId::INSTINCT);
        r.pending_deck_sel_ench_amt = 1;
    } else if (e.id == RelicId::PRESERVED_FOG) {
        // Exact sts2.dll PreservedFog: remove 3 cards FIRST, then add Eternal curse Folly!
        r.pending_deck_sel_purpose = DSEL_REMOVE;
        r.pending_deck_sel_count = 3;
        r.pending_post_dsel_card = CardId::FOLLY;
    } else if (e.id == RelicId::SERE_TALON) {
        r.max_hp = static_cast<int16_t>(std::max<int32_t>(1, r.max_hp - 9));
        r.hp = std::min(r.hp, r.max_hp);
        for (int k = 0; k < 3; ++k) run_add_card(r, CardId::WISH, 0);
    } else if (e.id == RelicId::DISTINGUISHED_CAPE) {
        // Exact sts2.dll DistinguishedCape: 2 distinct random curses from all 10 CanBeGeneratedByModifiers curses + 3 Apparitions!
        static constexpr CardId kCurses[10] = {
            CardId::CLUMSY, CardId::DEBT, CardId::DECAY, CardId::DOUBT, CardId::GUILTY,
            CardId::INJURY, CardId::NORMALITY, CardId::REGRET, CardId::SHAME, CardId::WRITHE
        };
        int c0 = r.reward_rng.next_int(10);
        int c1 = (c0 + 1 + r.reward_rng.next_int(9)) % 10;
        run_add_card(r, kCurses[c0], 0);
        run_add_card(r, kCurses[c1], 0);
        for (int k = 0; k < 3; ++k) run_add_card(r, CardId::APPARITION, 0);
    } else if (e.id == RelicId::DUSTY_TOME) {
        // Exact sts2.dll DustyTome: Ironclad -> Corruption+, Silent -> WraithForm+, Fool -> LostLute+, Necrobinder -> ForbiddenGrimoire+!
        const CardId dt_id = (r.character == CHAR_SILENT)      ? CardId::WRAITH_FORM
                           : (r.character == CHAR_FOOL)        ? CardId::LOST_LUTE
                           : (r.character == CHAR_NECROBINDER) ? CardId::FORBIDDEN_GRIMOIRE
                           : (r.character == CHAR_REGENT)      ? CardId::THE_SEALED_THRONE
                           : (r.character == CHAR_DEFECT)      ? CardId::BIASED_COGNITION
                                                               : CardId::CORRUPTION;
        run_add_card(r, dt_id, 1);
    } else if (e.id == RelicId::EMPTY_CAGE) {
        r.pending_deck_sel_purpose = DSEL_REMOVE;
        r.pending_deck_sel_count = 2;
    } else if (e.id == RelicId::ASTROLABE) {
        // Exact sts2.dll Astrolabe: interactively transform & upgrade 3 cards
        r.pending_deck_sel_purpose = DSEL_TRANSFORM_UPG;
        r.pending_deck_sel_count = 3;
    } else if (e.id == RelicId::PANDORAS_BOX) {
        const CardId b_str = char_basic_strike(r.character);
        const CardId b_def = char_basic_defend(r.character);
        const int orig_n = r.deck_count;
        for (int i = orig_n - 1; i >= 0; --i) {
            if ((r.deck[i].id == b_str || r.deck[i].id == b_def) &&
                is_card_removable_master(r.deck[i])) {
                run_transform_deck_idx(r, i, roll_transformed_card(r.deck[i], r.reward_rng, r.character, r.is_multiplayer != 0), 0);
            }
        }
    } else if (e.id == RelicId::CALLING_BELL) {
        run_add_card(r, CardId::CURSE_OF_THE_BELL, 0);
        for (uint8_t rr = 2; rr <= 4; ++rr) {
            uint16_t rc = roll_relic_from_bag(r, r.reward_rng, rr);
            if (rc != 0xFFFF) run_obtain_relic(r, rc);
        }
    }
    // =========================================================================
    // Exact sts2.dll Remaining 19 Ancient Relics & Event Relics On-Obtain Effects
    // =========================================================================
    else if (e.id == RelicId::ARCHAIC_TOOTH) {
        // Exact sts2.dll ArchaicTooth.cs: Bash -> Break, Neutralize -> Suppress, FoolishShot -> DivineShot, Unleash -> Protector!
        const CardId src_id = (r.character == CHAR_SILENT)      ? CardId::NEUTRALIZE
                            : (r.character == CHAR_FOOL)        ? CardId::FOOLISH_SHOT
                            : (r.character == CHAR_NECROBINDER) ? CardId::UNLEASH
                            : (r.character == CHAR_REGENT)      ? CardId::FALLING_STAR
                            : (r.character == CHAR_DEFECT)      ? CardId::DUALCAST
                                                                : CardId::BASH;
        const CardId dst_id = (r.character == CHAR_SILENT)      ? CardId::SUPPRESS
                            : (r.character == CHAR_FOOL)        ? CardId::DIVINE_SHOT
                            : (r.character == CHAR_NECROBINDER) ? CardId::PROTECTOR
                            : (r.character == CHAR_REGENT)      ? CardId::METEOR_SHOWER
                            : (r.character == CHAR_DEFECT)      ? CardId::QUADCAST
                                                                : CardId::BREAK_ID;
        for (int i = 0; i < r.deck_count; ++i) {
            if (r.deck[i].id == src_id) {
                const uint8_t keep_upg = r.deck[i].upgraded;
                uint8_t keep_eid = r.deck[i].enchant_id;
                uint8_t keep_eamt = r.deck[i].enchant_amt;
                if (keep_eid != 0) {
                    MasterCard probe{dst_id, keep_upg, 0, 0, 0, 0};
                    if (!is_card_enchantable_with(probe, static_cast<EnchantId>(keep_eid))) {
                        keep_eid = 0;
                        keep_eamt = 0;
                    }
                }
                run_transform_deck_idx(r, i, dst_id, keep_upg, keep_eid, keep_eamt);
                break;
            }
        }
    } else if (e.id == RelicId::DOWSING_ROD) {
        run_add_card(r, CardId::DOWSING, 0);
    } else if (e.id == RelicId::ELECTRIC_SHRYMP) {
        r.pending_deck_sel_purpose = DSEL_ENCHANT;
        r.pending_deck_sel_count = 1;
        r.pending_deck_sel_ench_id = static_cast<uint8_t>(EnchantId::IMBUED);
        r.pending_deck_sel_ench_amt = 1;
    } else if (e.id == RelicId::FUR_COAT) {
        // Exact sts2.dll FurCoat.cs: marks up to 8 random Monster/Elite nodes on the CURRENT act map!
        r.fur_coat_act = r.act;
        std::memset(r.fur_coat_marked, 0, sizeof(r.fur_coat_marked));
        struct RC { uint8_t row, col; };
        RC cands[MAX_MAP_ROWS * MAP_WIDTH];
        int nc = 0;
        for (int row = 0; row < MAX_MAP_ROWS; ++row) {
            for (int col = 0; col < MAP_WIDTH; ++col) {
                if (r.map.exists[row][col] &&
                    (r.map.point_type[row][col] == MPT_MONSTER || r.map.point_type[row][col] == MPT_ELITE)) {
                    cands[nc++] = {static_cast<uint8_t>(row), static_cast<uint8_t>(col)};
                }
            }
        }
        r.reward_rng.unstable_shuffle(cands, nc);
        int mark_n = std::min(8, nc);
        for (int k = 0; k < mark_n; ++k) {
            r.fur_coat_marked[cands[k].row] |= static_cast<uint8_t>(1u << cands[k].col);
        }
        r.fur_coat_left = static_cast<uint8_t>(mark_n);
    } else if (e.id == RelicId::NEOWS_SACRIFICE) {
        run_add_card(r, CardId::GUILTY, 0);
        run_add_potion_if_space(r, PotionId::AMBERGRIS);
    } else if (e.id == RelicId::PAELS_CLAW) {
        for (int i = 0; i < r.deck_count; ++i) {
            if (is_card_enchantable_with(r.deck[i], EnchantId::GOOPY)) {
                r.deck[i].enchant_id = static_cast<uint8_t>(EnchantId::GOOPY);
                r.deck[i].enchant_amt = 1;
            }
        }
    } else if (e.id == RelicId::PAELS_GROWTH) {
        r.pending_deck_sel_purpose = DSEL_ENCHANT;
        r.pending_deck_sel_count = 1;
        r.pending_deck_sel_ench_id = static_cast<uint8_t>(EnchantId::CLONE);
        r.pending_deck_sel_ench_amt = 4;
    } else if (e.id == RelicId::PAELS_HORN) {
        run_add_card(r, CardId::RELAX, 0);
        run_add_card(r, CardId::RELAX, 0);
    } else if (e.id == RelicId::SEA_GLASS) {
        if (r.allow_cross_class) {
            // Exact sts2.dll v0.115.0 SeaGlass: chosen off-class character (pre-rolled at Orobas!),
            // offers 15 cards = 5 Common + 5 Uncommon + 5 Rare (CardSelectCmd, min=0 max=15, NoCardPoolModifications|NoRarityModification).
            // Modeled as 3 cancelable multi-pick CardSelectCmd batches (0..5 each) -> mathematically isomorphic to 0..15 grid select!
            uint8_t oc = (r.orobas_sea_glass_char < 6 && r.orobas_sea_glass_char != r.character)
                ? r.orobas_sea_glass_char
                : static_cast<uint8_t>((static_cast<int>(r.character) + 1 + r.reward_rng.next_int(5)) % 6);
            r.orobas_sea_glass_char = 255;
            // flags: bit1=no_pool_mod (2), bit2=multi_pick_any (4) -> 6; odds_mode=6 -> select_mode=2 (cancelable, NO PaelsWing/Driftwood/Crucible/Silken)
            push_card_reward(r, {6, 0, 0, oc, 5, 2, 6}); // 5 distinct Commons (pick 0..5)
            push_card_reward(r, {6, 0, 0, oc, 5, 3, 6}); // 5 distinct Uncommons (pick 0..5)
            push_card_reward(r, {6, 0, 0, oc, 5, 4, 6}); // 5 distinct Rares (pick 0..5)
        } else {
            // Legacy single-class stub: model off-synergy dilution with colorless/basic cards
            for (int k = 0; k < 2; ++k) run_add_card(r, roll_colorless_card_by_rarity(r.reward_rng, 3, r.is_multiplayer != 0), 0);
            run_add_card(r, roll_colorless_card_by_rarity(r.reward_rng, 4, r.is_multiplayer != 0), 0);
            run_add_card(r, char_basic_strike(r.character), 0);
            run_add_card(r, char_basic_defend(r.character), 0);
            run_add_card(r, char_basic_strike(r.character), 0);
        }
    } else if (e.id == RelicId::WUPPY) {
        // Exact sts2.dll Wuppy::AfterObtained: if MaxHp wasn't preset by WuppyInTrouble (60 or 30), default to 60!
        if (r.wuppy_max_hp <= 0) {
            r.wuppy_max_hp = 60;
            r.wuppy_hp = 60;
        }
    } else if (e.id == RelicId::TOY_BOX) {
        // Exact sts2.dll ToyBox: offers 5 Wax relics that melt 1 left-to-right every 3 combats!
        r.pending_toy_box_wax = static_cast<uint8_t>(std::min<int>(5, r.pending_toy_box_wax + 5));
    } else if (e.id == RelicId::GOLDEN_COMPASS) {
        // Exact sts2.dll GoldenCompass: replaces current act map with GoldenPathActMap (16 rooms SP / 15 rooms MP)!
        r.golden_compass_act = r.act;
        generate_golden_path_map(r.map, r.map.biome, r.map.has_second_boss != 0, r.is_multiplayer != 0);
    } else if (e.id == RelicId::BIG_MUSHROOM) {
        run_gain_max_hp(r, 20);
    } else if (e.id == RelicId::FRAGRANT_MUSHROOM) {
        run_lose_hp(r, 15);
        if (!r.done) run_upgrade_random_cards(r, CT_NONE, 2, r.reward_rng);
    } else if (e.id == RelicId::BONE_TEA) {
        r.bone_tea_left = static_cast<uint8_t>(std::min<int>(10, r.bone_tea_left + 1));
    } else if (e.id == RelicId::EMBER_TEA) {
        r.ember_tea_left = static_cast<uint8_t>(std::min<int>(20, r.ember_tea_left + 5));
    }
}

// Remove an owned relic by catalog index (used by RelicTrader, ToyBox wax melt, and SwordOfStone -> SwordOfJade)
inline void run_remove_catalog_relic(RunState& r, uint16_t cat_idx) noexcept {
    if (!is_valid_relic_cat(cat_idx)) return;
    const RelicId rid = get_catalog_relic_id(cat_idx);
    int pos = -1;
    for (int i = 0; i < r.num_relics; ++i) {
        if (r.relic_ids[i] == rid) { pos = i; break; }
    }
    if (pos < 0) return;
    for (int i = pos + 1; i < r.num_relics; ++i) r.relic_ids[i - 1] = r.relic_ids[i];
    r.num_relics--;
    if (rid == RelicId::MAW_BANK) r.maw_bank_active = 0;
    if (rid == RelicId::WINGED_BOOTS) r.winged_boots_charges = 0;
    // Recompute ALL bitmasks & owned_catalog_bits from remaining relics (exact, zero stale bits!)
    r.combat_relic_lo = 0;
    r.combat_relic_hi = 0;
    r.macro_relic_mask = 0;
    r.silent_relic_mask = 0;
    r.owned_silent_catalog_bits = 0;
    r.fool_relic_mask = 0;
    r.owned_fool_catalog_bits = 0;
    r.necro_relic_mask = 0;
    r.owned_necro_catalog_bits = 0;
    r.regent_relic_mask = 0;
    r.owned_regent_catalog_bits = 0;
    r.defect_relic_mask = 0;
    r.owned_defect_catalog_bits = 0;
    std::memset(r.owned_catalog_bits, 0, sizeof(r.owned_catalog_bits));
    for (int i = 0; i < r.num_relics; ++i) {
        bool found = false;
        for (uint16_t c = 0; c < kNumRelicCatalog; ++c) {
            if (kRelicCatalog[c].id == r.relic_ids[i]) {
                r.owned_catalog_bits[c >> 3] |= static_cast<uint8_t>(1u << (c & 7));
                r.combat_relic_lo |= kRelicCatalog[c].combat_lo;
                r.combat_relic_hi |= kRelicCatalog[c].combat_hi;
                r.macro_relic_mask |= kRelicCatalog[c].macro_bits;
                found = true;
                break;
            }
        }
        if (!found) {
            for (uint16_t k = 0; k < kNumSilentRelics; ++k) {
                if (kSilentRelicCatalog[k].id == r.relic_ids[i]) {
                    r.owned_silent_catalog_bits |= static_cast<uint16_t>(1u << k);
                    r.silent_relic_mask |= kSilentRelicCatalog[k].silent_flag;
                    found = true;
                    break;
                }
            }
        }
        if (!found) {
            for (uint16_t k = 0; k < kNumFoolRelics; ++k) {
                if (kFoolRelicCatalog[k].id == r.relic_ids[i]) {
                    r.owned_fool_catalog_bits |= static_cast<uint16_t>(1u << k);
                    r.fool_relic_mask |= kFoolRelicCatalog[k].fool_flag;
                    found = true;
                    break;
                }
            }
        }
        if (!found) {
            for (uint16_t k = 0; k < kNumNecroRelics; ++k) {
                if (kNecroRelicCatalog[k].id == r.relic_ids[i]) {
                    r.owned_necro_catalog_bits |= static_cast<uint16_t>(1u << k);
                    r.necro_relic_mask |= kNecroRelicCatalog[k].necro_flag;
                    found = true;
                    break;
                }
            }
        }
        if (!found) {
            for (uint16_t k = 0; k < kNumRegentRelics; ++k) {
                if (kRegentRelicCatalog[k].id == r.relic_ids[i]) {
                    r.owned_regent_catalog_bits |= static_cast<uint16_t>(1u << k);
                    r.regent_relic_mask |= kRegentRelicCatalog[k].regent_flag;
                    found = true;
                    break;
                }
            }
        }
        if (!found) {
            for (uint16_t k = 0; k < kNumDefectRelics; ++k) {
                if (kDefectRelicCatalog[k].id == r.relic_ids[i]) {
                    r.owned_defect_catalog_bits |= static_cast<uint16_t>(1u << k);
                    r.defect_relic_mask |= kDefectRelicCatalog[k].defect_flag;
                    break;
                }
            }
        }
    }
}

// Exact sts2.dll Claws.cs transform: preserve Upgraded status and compatible Enchantment onto Maul (BEFORE BingBong duplication!)
inline void run_transform_deck_to_maul_claws(RunState& r, int didx) noexcept {
    if (didx < 0 || didx >= r.deck_count) return;
    const uint8_t keep_upg = r.deck[didx].upgraded;
    uint8_t keep_eid = r.deck[didx].enchant_id;
    uint8_t keep_eamt = r.deck[didx].enchant_amt;
    if (keep_eid != 0) {
        MasterCard probe{CardId::MAUL, keep_upg, 0, 0, 0, 0};
        if (!is_card_enchantable_with(probe, static_cast<EnchantId>(keep_eid))) {
            keep_eid = 0;
            keep_eamt = 0;
        }
    }
    run_transform_deck_idx(r, didx, CardId::MAUL, keep_upg, keep_eid, keep_eamt);
}

// ============================================================================
// Canonical Deck Selection Builder (up to 60 distinct (id, upg, ench) groups)
// ============================================================================

inline bool build_deck_select_groups(RunState& r, uint8_t purpose, uint8_t ench_id = 0) noexcept {
    r.num_deck_groups = 0;
    const CardId b_str = char_basic_strike(r.character);
    const CardId b_def = char_basic_defend(r.character);
    for (int i = 0; i < r.deck_count; ++i) {
        const MasterCard& c = r.deck[i];
        bool ok = false;
        switch (purpose) {
            case DSEL_UPGRADE:           ok = is_card_upgradable_master(c); break;
            case DSEL_REMOVE:
            case DSEL_REMOVE_OPT:        ok = is_card_removable_master(c); break;
            case DSEL_TRANSFORM:         ok = is_card_removable_master(c); break;
            case DSEL_TRANSFORM_UPG:     ok = is_card_removable_master(c); break;
            case DSEL_CLAWS_MAUL:        ok = is_card_removable_master(c) && c.id != CardId::MAUL; break;
            case DSEL_PAELS_TOOTH:       ok = is_card_removable_master(c) && is_card_upgradable_master(c); break;
            case DSEL_WOOD_CARVING:      ok = is_card_basic_master(c) && is_card_removable_master(c); break;
            case DSEL_AMALGAMATE_STRIKE: ok = (c.id == b_str) && is_card_removable_master(c); break;
            case DSEL_AMALGAMATE_DEFEND: ok = (c.id == b_def) && is_card_removable_master(c); break;
            case DSEL_DUPLICATE:
                // Exact sts2.dll DollysMirror.cs:15-17: Quest cards (SpoilsMap/LanternKey/ByrdonisEgg/Dowsing) cannot be duplicated!
                ok = (c.id != CardId::NONE) &&
                     (c.id != CardId::BYRDONIS_EGG && c.id != CardId::LANTERN_KEY &&
                      c.id != CardId::DOWSING && c.id != CardId::SPOILS_MAP);
                break;
            case DSEL_ENCHANT:
                ok = is_card_enchantable_with(c, static_cast<EnchantId>(ench_id));
                // Exact sts2.dll SelfHelpBook (ev41): Swift 2 -> Power only; Nimble 2 -> Skill only (excludes IronWave)!
                if (ok && r.current_room_type == MPT_UNKNOWN && r.cur_event_id == 41) {
                    if (ench_id == static_cast<uint8_t>(EnchantId::SWIFT)) ok = (get_master_card_type(c) == CT_POWER);
                    else if (ench_id == static_cast<uint8_t>(EnchantId::NIMBLE)) ok = (get_master_card_type(c) == CT_SKILL);
                }
                break;
            default: break;
        }
        if (!ok) continue;
        int found = -1;
        for (int g = 0; g < r.num_deck_groups; ++g) {
            if (r.deck_groups[g].id == c.id && r.deck_groups[g].upgraded == c.upgraded &&
                r.deck_groups[g].enchant_id == c.enchant_id && r.deck_groups[g].enchant_amt == c.enchant_amt &&
                r.deck_groups[g].misc == c.misc) {
                found = g;
                break;
            }
        }
        if (found >= 0) {
            r.deck_groups[found].count++;
        } else if (r.num_deck_groups < MAX_DECK_GROUPS) {
            r.deck_groups[r.num_deck_groups++] = {c.id, c.upgraded, c.enchant_id, c.enchant_amt, c.misc, 1, static_cast<uint8_t>(i)};
        }
    }
    // Sort canonically by (id, upgraded, enchant_id, enchant_amt, misc) for strict permutation invariance
    std::sort(r.deck_groups, r.deck_groups + r.num_deck_groups, [](const DeckGroupEntry& a, const DeckGroupEntry& b) {
        if (a.id != b.id) return static_cast<uint16_t>(a.id) < static_cast<uint16_t>(b.id);
        if (a.upgraded != b.upgraded) return a.upgraded < b.upgraded;
        if (a.enchant_id != b.enchant_id) return a.enchant_id < b.enchant_id;
        if (a.enchant_amt != b.enchant_amt) return a.enchant_amt < b.enchant_amt;
        return a.misc < b.misc;
    });
    return r.num_deck_groups > 0;
}

inline void flush_post_dsel_card(RunState& r) noexcept {
    if (r.pending_post_dsel_card != CardId::NONE) {
        CardId cid = r.pending_post_dsel_card;
        r.pending_post_dsel_card = CardId::NONE;
        run_add_card(r, cid, 0);
    }
}

inline void enter_deck_select(RunState& r, uint8_t purpose, uint8_t count, uint8_t ret_phase, uint8_t ench_id = 0, uint8_t ench_amt = 0) noexcept {
    r.deck_sel_purpose = purpose;
    r.deck_sel_remaining = count;
    r.deck_sel_enchant_id = ench_id;
    r.deck_sel_enchant_amt = ench_amt;
    r.return_phase = ret_phase;
    if (build_deck_select_groups(r, purpose, ench_id)) {
        r.phase = PHASE_DECK_SELECT;
    } else {
        r.deck_sel_purpose = DSEL_NONE;
        flush_post_dsel_card(r);
        r.phase = ret_phase;
    }
}

// ============================================================================
// Card Reward, Shop, Rest Site, Ancient, & Event Generators
// ============================================================================

inline void populate_card_reward(
    RunState& r,
    int odds_mode,
    bool force_rare = false,
    bool force_colorless = false,
    int override_count = 0,
    bool use_lava_lamp = true,
    uint8_t force_rarity = 0,
    bool use_rare_offset = false,
    uint8_t select_mode = 0 /*0=CardReward,1=MandatorySelect,2=CancelableSelect*/,
    bool allow_lasting_candy = false,
    bool is_reroll = false,
    uint8_t char_override = 255 /*255=own, 0..5=specific char, 254=3 distinct off-classes*/,
    bool no_pool_mod = false,
    bool force_lc_slot = false) noexcept
{
    const bool is_select = (select_mode != 0);
    int n_opts = (override_count > 0) ? override_count : 3;
    // Exact sts2.dll LastingCandy: ONLY fires on primary combat encounter rewards (2nd, 4th, 6th... combat after pickup!)
    // On Driftwood reroll, preserve exact snapshot `force_lc_slot` so ctr++ never inverts 3<->4 parity!
    const bool lasting_candy_slot = is_reroll
        ? force_lc_slot
        : (!is_select && allow_lasting_candy && use_lava_lamp && override_count == 0 &&
           (r.macro_relic_mask & MRF_LASTING_CANDY) && (r.lasting_candy_ctr > 0) && (r.lasting_candy_ctr % 2 == 1));
    if (lasting_candy_slot) {
        n_opts = 4;
    }
    r.num_card_offers = static_cast<uint8_t>(std::min(n_opts, MAX_CARD_REWARD_OPTS));
    r.card_reward_picks_left = 1;
    r.card_reward_is_select = select_mode;
    r.card_reward_can_reroll = (!is_select && !is_reroll && (r.macro_relic_mask & MRF_DRIFTWOOD) != 0) ? 1 : 0;
    r.card_reward_char_override = char_override;
    r.cur_cr_kind = 0;
    r.cur_cr_mode = static_cast<uint8_t>(odds_mode);
    r.cur_cr_flags = static_cast<uint8_t>(
        (force_rare ? 1u : 0u) |
        (force_colorless ? 2u : 0u) |
        (use_lava_lamp ? 4u : 0u) |
        (use_rare_offset ? 8u : 0u) |
        (allow_lasting_candy ? 16u : 0u));
    r.cur_cr_override_cnt = static_cast<uint8_t>(override_count);
    r.cur_cr_force_rar = force_rarity;
    r.cur_cr_char_override = char_override;
    r.cur_cr_flags2 = static_cast<uint8_t>((lasting_candy_slot ? 1u : 0u) | (no_pool_mod ? 2u : 0u));

    // Exact sts2.dll Kaleidoscope (char_override == 254): shuffle 5 off-classes WITHOUT replacement -> 1 card per distinct class!
    uint8_t off_classes[5] = {};
    if (char_override == 254) {
        int oi = 0;
        for (uint8_t c = 0; c < 6; ++c) {
            if (c != r.character) off_classes[oi++] = c;
        }
        r.reward_rng.unstable_shuffle(off_classes, 5);
    }

    // Exact sts2.dll v0.114.0: WingCharm, Glitter, and FresnelLens do NOT check IsCardReward (apply to CardSelectCmd too!)
    int wing_slot = (r.macro_relic_mask & MRF_WING_CHARM) ? r.reward_rng.next_int(r.num_card_offers) : -1;
    const bool crucible_active = (!is_select && r.silver_crucible_left > 0);
    const bool silken_active = (!is_select && (r.macro_relic_mask & MRF_SILKEN_TRESS) != 0 && !r.silken_tress_used);
    const bool glitter_active = ((r.macro_relic_mask & MRF_GLITTER) != 0);
    const bool prismatic_active = (!force_colorless && !is_select && !no_pool_mod && (r.combat_relic_hi & RF2_PRISMATIC_GEM) != 0);
    const bool odds_use_off = (use_lava_lamp || use_rare_offset);

    for (int i = 0; i < r.num_card_offers; ++i) {
        // Combat rewards and DreamCatcher use & mutate card_rare_offset; WhiteStar rare roll resets pity offset!
        uint8_t rar = (force_rarity >= 2 && force_rarity <= 4) ? force_rarity
                    : (force_rare ? 4 : roll_card_rarity(r, odds_mode, r.reward_rng, /*mutate_offset=*/odds_use_off, /*use_offset=*/odds_use_off));
        if (force_rare && odds_use_off) {
            r.card_rare_offset = Sts2MacroConstants::kBaseRareOff;
        }
        CardId cid = CardId::NONE;
        const bool inc_mp = (r.is_multiplayer != 0);
        for (int tries = 0; tries < 24; ++tries) {
            if (char_override == 253) {
                // Exact sts2.dll MassiveScroll: MultiplayerOnly cards from [Owner.Character, Colorless] with RegularEncounter odds (Uncommon/Rare only)!
                uint8_t mrar = (rar >= 4) ? 4 : 3;
                const CardId* cm_ptr = nullptr;
                int cm_n = 0;
                get_mp_class_cards_by_rarity(r.character, mrar, cm_ptr, cm_n);
                const CardId* cl_ptr = (mrar == 4) ? kMpColorlessRare : kMpColorlessUncommon;
                const int cl_n = (mrar == 4) ? 4 : 8;
                int pick = r.reward_rng.next_int(cm_n + cl_n);
                cid = (pick < cm_n) ? cm_ptr[pick] : cl_ptr[pick - cm_n];
                rar = mrar;
            } else if (force_colorless) {
                if (r.allow_cross_class && rar == 3 && r.reward_rng.next_int(54) == 0) {
                    cid = CardId::SPLASH;
                } else {
                    cid = roll_colorless_card_by_rarity(r.reward_rng, rar >= 4 ? 4 : 3, inc_mp);
                }
            } else if (char_override < 6) {
                cid = roll_class_card_by_rarity(r.reward_rng, rar, char_override, inc_mp);
            } else if (char_override == 254) {
                cid = roll_class_card_by_rarity(r.reward_rng, rar, off_classes[i % 5], inc_mp);
            } else if (i == 3 && lasting_candy_slot) {
                // Exact sts2.dll LastingCandy: roll Power rarity via CardRarityOdds (incl. MP Class Powers when inc_mp!)
                uint8_t prar = (rar >= 4) ? 4 : 3;
                const CardId* sp_arr = nullptr;
                int sp_n = 0;
                if (r.character == CHAR_SILENT) {
                    sp_arr = (prar == 4) ? kSilPwrRare : kSilPwrUncommon;
                    sp_n = (prar == 4) ? kNum_kSilPwrRare : kNum_kSilPwrUncommon;
                } else if (r.character == CHAR_FOOL) {
                    sp_arr = (prar == 4) ? kFoolPwrRare : kFoolPwrUncommon;
                    sp_n = (prar == 4) ? kNum_kFoolPwrRare : kNum_kFoolPwrUncommon;
                } else if (r.character == CHAR_NECROBINDER) {
                    sp_arr = (prar == 4) ? kNecroPwrRare : kNecroPwrUncommon;
                    sp_n = (prar == 4) ? kNum_kNecroPwrRare : kNum_kNecroPwrUncommon;
                } else if (r.character == CHAR_REGENT) {
                    sp_arr = (prar == 4) ? kRegentPwrRare : kRegentPwrUncommon;
                    sp_n = (prar == 4) ? kNum_kRegentPwrRare : kNum_kRegentPwrUncommon;
                } else if (r.character == CHAR_DEFECT) {
                    sp_arr = (prar == 4) ? kDefectPwrRare : kDefectPwrUncommon;
                    sp_n = (prar == 4) ? kNum_kDefectPwrRare : kNum_kDefectPwrUncommon;
                } else {
                    sp_arr = (prar == 4) ? kIcPwrRare : kIcPwrUncommon;
                    sp_n = (prar == 4) ? kNum_kIcPwrRare : kNum_kIcPwrUncommon;
                }
                CardId p_cands[32];
                int p_cnt = 0;
                for (int pi = 0; pi < sp_n && p_cnt < 32; ++pi) p_cands[p_cnt++] = sp_arr[pi];
                if (inc_mp) {
                    const CardId* mp_arr = nullptr;
                    int mp_n = 0;
                    get_mp_class_cards_by_rarity(r.character, prar, mp_arr, mp_n);
                    for (int pi = 0; pi < mp_n && p_cnt < 32; ++pi) {
                        if (get_card_meta(mp_arr[pi]).type == CT_POWER) p_cands[p_cnt++] = mp_arr[pi];
                    }
                }
                cid = (p_cnt > 0) ? p_cands[r.reward_rng.next_int(p_cnt)] : sp_arr[0];
                rar = prar;
            } else if (prismatic_active) {
                // Exact sts2.dll PrismaticGem: uniform union of all 6 character pools (1/6 own class, 5/6 off-class)!
                if (r.allow_cross_class) {
                    cid = roll_class_card_by_rarity(r.reward_rng, rar, static_cast<uint8_t>(r.reward_rng.next_int(6)), inc_mp);
                } else if (r.reward_rng.next_int(6) != 0) {
                    cid = roll_colorless_card_by_rarity(r.reward_rng, rar >= 4 ? 4 : 3, inc_mp);
                } else {
                    cid = roll_class_card_by_rarity(r.reward_rng, rar, r.character, inc_mp);
                }
            } else if (!is_select && !no_pool_mod && (r.macro_relic_mask & MRF_DINGY_RUG) && rar >= 3 && r.reward_rng.next_int(100) < 47) {
                // Exact sts2.dll DingyRug: merges Colorless pool into reward -> 0% on Common, ~47% on Uncommon/Rare!
                cid = roll_colorless_card_by_rarity(r.reward_rng, rar >= 4 ? 4 : 3, inc_mp);
            } else {
                cid = roll_class_card_by_rarity(r.reward_rng, rar, r.character, inc_mp);
            }
            bool dup = is_card_banned(r, cid);
            for (int j = 0; j < i && !dup; ++j) if (r.card_offers[j].id == cid) { dup = true; break; }
            if (!dup) break;
        }
        uint8_t upg = 0;
        if ((use_lava_lamp && r.combat_was_lava_intact) || crucible_active) {
            upg = 1;
        } else {
            upg = roll_card_upgrade(r, rar, r.reward_rng);
        }
        const CardMeta cm = get_card_meta(cid);
        if (cm.type == CT_ATTACK && (r.macro_relic_mask & MRF_MOLTEN_EGG)) upg = 1;
        if (cm.type == CT_SKILL && (r.macro_relic_mask & MRF_TOXIC_EGG)) upg = 1;
        if (cm.type == CT_POWER && (r.macro_relic_mask & MRF_FROZEN_EGG)) upg = 1;

        uint8_t eid = (i == wing_slot) ? static_cast<uint8_t>(EnchantId::SWIFT) : 0;
        uint8_t eamt = (i == wing_slot) ? 1 : 0;
        // Exact sts2.dll SilkenTress (1st card reward) & Glitter (ongoing): enchant card reward options w/ Glam
        if ((silken_active || glitter_active) && eid == 0) {
            eid = static_cast<uint8_t>(EnchantId::GLAM);
            eamt = 1;
        }
        // Exact sts2.dll FresnelLens::TryModifyCardRewardOptionsLate (ongoing Nimble 2 on Block cards)
        if ((r.macro_relic_mask & MRF_FRESNEL_LENS) && eid == 0 && is_card_enchantable_with(MasterCard{cid, upg, 0, 0, 0, 0}, EnchantId::NIMBLE)) {
            eid = static_cast<uint8_t>(EnchantId::NIMBLE);
            eamt = 2;
        }
        r.card_offers[i] = {cid, upg, eid, eamt, rar};
    }
    if (crucible_active) r.silver_crucible_left--;
    if (silken_active) r.silken_tress_used = 1;
    r.phase = PHASE_CARD_REWARD;
}

inline int16_t apply_shop_discount(const RunState& r, int32_t price) noexcept {
    // Exact sts2.dll LordsParasol (#1047): does NOT modify shelf prices (auto-buys on entry w/ ignoreCost=true!)
    double p = static_cast<double>(price);
    if (r.macro_relic_mask & MRF_THE_COURIER) p *= 0.80;
    if (r.macro_relic_mask & MRF_MEMBERSHIP_CARD) p *= 0.50;
    return static_cast<int16_t>(std::max<int32_t>(1, static_cast<int32_t>(std::lround(p))));
}

inline void populate_shop_card_slot(RunState& r, int idx, bool is_colorless, CardType want_type, uint8_t force_rar = 0) noexcept {
    auto& sc = r.shop.cards[idx];
    // Exact sts2.dll MerchantInventory: RollWithoutChangingFutureOdds uses card_rare_offset WITHOUT mutating it!
    uint8_t rar = force_rar ? force_rar : roll_card_rarity(r, 3, r.shop_rng, /*mutate_offset=*/false, /*use_offset=*/true);
    // Exact sts2.dll MerchantInventory::NextMerchantRarity: Ironclad has no Common Powers -> promote Common to Uncommon!
    if (!is_colorless && want_type == CT_POWER && rar < 3) rar = 3;
    CardId cid = CardId::NONE;
    for (int tries = 0; tries < 24; ++tries) {
        if (is_colorless) {
            cid = roll_colorless_card_by_rarity(r.shop_rng, rar, r.is_multiplayer != 0);
        } else {
            const CardId* sp_arr = nullptr;
            int sp_n = 0;
            if (r.character == CHAR_SILENT) {
                if (want_type == CT_ATTACK) {
                    if (rar == 4) { sp_arr = kSilAtkRare; sp_n = kNum_kSilAtkRare; }
                    else if (rar == 3) { sp_arr = kSilAtkUncommon; sp_n = kNum_kSilAtkUncommon; }
                    else { sp_arr = kSilAtkCommon; sp_n = kNum_kSilAtkCommon; }
                } else if (want_type == CT_SKILL) {
                    if (rar == 4) { sp_arr = kSilSklRare; sp_n = kNum_kSilSklRare; }
                    else if (rar == 3) { sp_arr = kSilSklUncommon; sp_n = kNum_kSilSklUncommon; }
                    else { sp_arr = kSilSklCommon; sp_n = kNum_kSilSklCommon; }
                } else {
                    if (rar == 4) { sp_arr = kSilPwrRare; sp_n = kNum_kSilPwrRare; }
                    else { sp_arr = kSilPwrUncommon; sp_n = kNum_kSilPwrUncommon; }
                }
            } else if (r.character == CHAR_FOOL) {
                if (want_type == CT_ATTACK) {
                    if (rar == 4) { sp_arr = kFoolAtkRare; sp_n = kNum_kFoolAtkRare; }
                    else if (rar == 3) { sp_arr = kFoolAtkUncommon; sp_n = kNum_kFoolAtkUncommon; }
                    else { sp_arr = kFoolAtkCommon; sp_n = kNum_kFoolAtkCommon; }
                } else if (want_type == CT_SKILL) {
                    if (rar == 4) { sp_arr = kFoolSklRare; sp_n = kNum_kFoolSklRare; }
                    else if (rar == 3) { sp_arr = kFoolSklUncommon; sp_n = kNum_kFoolSklUncommon; }
                    else { sp_arr = kFoolSklCommon; sp_n = kNum_kFoolSklCommon; }
                } else {
                    if (rar == 4) { sp_arr = kFoolPwrRare; sp_n = kNum_kFoolPwrRare; }
                    else { sp_arr = kFoolPwrUncommon; sp_n = kNum_kFoolPwrUncommon; }
                }
            } else if (r.character == CHAR_NECROBINDER) {
                if (want_type == CT_ATTACK) {
                    if (rar == 4) { sp_arr = kNecroAtkRare; sp_n = kNum_kNecroAtkRare; }
                    else if (rar == 3) { sp_arr = kNecroAtkUncommon; sp_n = kNum_kNecroAtkUncommon; }
                    else { sp_arr = kNecroAtkCommon; sp_n = kNum_kNecroAtkCommon; }
                } else if (want_type == CT_SKILL) {
                    if (rar == 4) { sp_arr = kNecroSklRare; sp_n = kNum_kNecroSklRare; }
                    else if (rar == 3) { sp_arr = kNecroSklUncommon; sp_n = kNum_kNecroSklUncommon; }
                    else { sp_arr = kNecroSklCommon; sp_n = kNum_kNecroSklCommon; }
                } else {
                    if (rar == 4) { sp_arr = kNecroPwrRare; sp_n = kNum_kNecroPwrRare; }
                    else { sp_arr = kNecroPwrUncommon; sp_n = kNum_kNecroPwrUncommon; }
                }
            } else if (r.character == CHAR_REGENT) {
                if (want_type == CT_ATTACK) {
                    if (rar == 4) { sp_arr = kRegentAtkRare; sp_n = kNum_kRegentAtkRare; }
                    else if (rar == 3) { sp_arr = kRegentAtkUncommon; sp_n = kNum_kRegentAtkUncommon; }
                    else { sp_arr = kRegentAtkCommon; sp_n = kNum_kRegentAtkCommon; }
                } else if (want_type == CT_SKILL) {
                    if (rar == 4) { sp_arr = kRegentSklRare; sp_n = kNum_kRegentSklRare; }
                    else if (rar == 3) { sp_arr = kRegentSklUncommon; sp_n = kNum_kRegentSklUncommon; }
                    else { sp_arr = kRegentSklCommon; sp_n = kNum_kRegentSklCommon; }
                } else {
                    if (rar == 4) { sp_arr = kRegentPwrRare; sp_n = kNum_kRegentPwrRare; }
                    else { sp_arr = kRegentPwrUncommon; sp_n = kNum_kRegentPwrUncommon; }
                }
            } else if (r.character == CHAR_DEFECT) {
                if (want_type == CT_ATTACK) {
                    if (rar == 4) { sp_arr = kDefectAtkRare; sp_n = kNum_kDefectAtkRare; }
                    else if (rar == 3) { sp_arr = kDefectAtkUncommon; sp_n = kNum_kDefectAtkUncommon; }
                    else { sp_arr = kDefectAtkCommon; sp_n = kNum_kDefectAtkCommon; }
                } else if (want_type == CT_SKILL) {
                    if (rar == 4) { sp_arr = kDefectSklRare; sp_n = kNum_kDefectSklRare; }
                    else if (rar == 3) { sp_arr = kDefectSklUncommon; sp_n = kNum_kDefectSklUncommon; }
                    else { sp_arr = kDefectSklCommon; sp_n = kNum_kDefectSklCommon; }
                } else {
                    if (rar == 4) { sp_arr = kDefectPwrRare; sp_n = kNum_kDefectPwrRare; }
                    else { sp_arr = kDefectPwrUncommon; sp_n = kNum_kDefectPwrUncommon; }
                }
            } else {
                if (want_type == CT_ATTACK) {
                    if (rar == 4) { sp_arr = kIcAtkRare; sp_n = kNum_kIcAtkRare; }
                    else if (rar == 3) { sp_arr = kIcAtkUncommon; sp_n = kNum_kIcAtkUncommon; }
                    else { sp_arr = kIcAtkCommon; sp_n = kNum_kIcAtkCommon; }
                } else if (want_type == CT_SKILL) {
                    if (rar == 4) { sp_arr = kIcSklRare; sp_n = kNum_kIcSklRare; }
                    else if (rar == 3) { sp_arr = kIcSklUncommon; sp_n = kNum_kIcSklUncommon; }
                    else { sp_arr = kIcSklCommon; sp_n = kNum_kIcSklCommon; }
                } else {
                    if (rar == 4) { sp_arr = kIcPwrRare; sp_n = kNum_kIcPwrRare; }
                    else { sp_arr = kIcPwrUncommon; sp_n = kNum_kIcPwrUncommon; }
                }
            }
            CardId mp_match[6];
            int mp_mn = 0;
            if (r.is_multiplayer && rar >= 3) {
                const CardId* mp_p = nullptr; int mp_n = 0;
                get_mp_class_cards_by_rarity(r.character, rar >= 4 ? 4 : 3, mp_p, mp_n);
                for (int mi = 0; mi < mp_n && mp_mn < 6; ++mi) {
                    if (get_card_meta(mp_p[mi]).type == want_type) mp_match[mp_mn++] = mp_p[mi];
                }
            }
            const int tot = sp_n + mp_mn;
            const int pick = r.shop_rng.next_int(std::max(1, tot));
            cid = (pick < sp_n) ? sp_arr[pick] : mp_match[pick - sp_n];
        }
        bool dup = is_card_banned(r, cid);
        for (int j = 0; j < 7 && !dup; ++j) if (j != idx && !r.shop.cards[j].sold && r.shop.cards[j].id == cid) { dup = true; break; }
        if (!dup) break;
    }
    int32_t base = (rar == 4) ? Sts2MacroConstants::kCardPriceRare
                 : (rar == 3) ? Sts2MacroConstants::kCardPriceUncommon
                              : Sts2MacroConstants::kCardPriceCommon;
    if (is_colorless) base = static_cast<int32_t>(std::floor(base * Sts2MacroConstants::kColorlessPriceMult));
    float jitter = 0.95f + r.shop_rng.next_float() * 0.10f;
    int32_t cost = static_cast<int32_t>(std::floor(base * jitter));
    sc.id = cid;
    sc.rarity = rar;
    sc.is_colorless = is_colorless ? 1 : 0;
    sc.on_sale = 0;
    sc.sold = 0;
    sc.upgraded = 0;
    sc.enchant_id = 0;
    sc.enchant_amt = 0;
    const CardMeta cm = get_card_meta(cid);
    if (cm.type == CT_ATTACK && (r.macro_relic_mask & MRF_MOLTEN_EGG)) sc.upgraded = 1;
    if (cm.type == CT_SKILL && (r.macro_relic_mask & MRF_TOXIC_EGG)) sc.upgraded = 1;
    if (cm.type == CT_POWER && (r.macro_relic_mask & MRF_FROZEN_EGG)) sc.upgraded = 1;
    if ((r.macro_relic_mask & MRF_FRESNEL_LENS) && is_card_enchantable_with(MasterCard{cid, sc.upgraded, 0, 0, 0, 0}, EnchantId::NIMBLE)) {
        sc.enchant_id = static_cast<uint8_t>(EnchantId::NIMBLE);
        sc.enchant_amt = 2;
    }
    sc.base_price = static_cast<int16_t>(cost);
    sc.price = apply_shop_discount(r, cost);
}

inline void populate_shop_relic_slot(RunState& r, int idx, bool is_courier_restock = false) noexcept {
    auto& sr = r.shop.relics[idx];
    // Exact sts2.dll TheCourier: restocked Shop Relic slot 2 rolls normal rarity (not Shop rarity)!
    uint8_t want_rar = (idx == 2 && !is_courier_restock) ? 5 : 0;
    uint16_t cat = roll_relic_from_bag(r, r.shop_rng, want_rar, true);
    for (int t = 0; t < 8 && cat != 0xFFFF; ++t) {
        bool dup = false;
        for (int j = 0; j < 3; ++j) {
            if (j != idx && !r.shop.relics[j].sold && r.shop.relics[j].catalog_idx == cat) dup = true;
        }
        if (!dup) break;
        cat = roll_relic_from_bag(r, r.shop_rng, want_rar, true);
    }
    if (cat == 0xFFFF) {
        sr.sold = 1;
        sr.catalog_idx = 0xFFFF;
        sr.base_price = 0;
        sr.price = 0;
    } else {
        uint8_t rrar = get_catalog_relic_rarity(cat);
        int32_t base = (rrar == 4) ? Sts2MacroConstants::kRelicPriceRare
                     : (rrar == 3) ? Sts2MacroConstants::kRelicPriceUncommon
                     : (rrar == 5) ? Sts2MacroConstants::kRelicPriceShop
                                   : Sts2MacroConstants::kRelicPriceCommon;
        float jitter = 0.85f + r.shop_rng.next_float() * 0.30f;
        int32_t raw_cost = static_cast<int32_t>(std::lround(base * jitter));
        sr.catalog_idx = cat;
        sr.sold = 0;
        sr.base_price = static_cast<int16_t>(raw_cost);
        sr.price = apply_shop_discount(r, raw_cost);
    }
}

inline void populate_shop_potion_slot(RunState& r, int idx) noexcept {
    auto& sp = r.shop.potions[idx];
    uint8_t prar = 2;
    PotionId pid = roll_random_potion(r.shop_rng, &prar, r.character);
    for (int t = 0; t < 12; ++t) {
        bool dup = false;
        for (int j = 0; j < 3; ++j) {
            if (j != idx && !r.shop.potions[j].sold && r.shop.potions[j].id == pid) { dup = true; break; }
        }
        if (!dup) break;
        pid = roll_random_potion(r.shop_rng, &prar, r.character);
    }
    int32_t base = (prar == 4) ? Sts2MacroConstants::kPotionPriceRare
                 : (prar == 3) ? Sts2MacroConstants::kPotionPriceUncommon
                               : Sts2MacroConstants::kPotionPriceCommon;
    float jitter = 0.95f + r.shop_rng.next_float() * 0.10f;
    int32_t raw_cost = static_cast<int32_t>(std::lround(base * jitter));
    sp.id = pid;
    sp.rarity = prar;
    sp.sold = 0;
    sp.base_price = static_cast<int16_t>(raw_cost);
    sp.price = apply_shop_discount(r, raw_cost);
}

inline void reprice_shop_inventory(RunState& r) noexcept {
    for (int i = 0; i < 7; ++i) {
        auto& sc = r.shop.cards[i];
        if (sc.sold) continue;
        int16_t p = apply_shop_discount(r, sc.base_price);
        sc.price = sc.on_sale ? static_cast<int16_t>(std::max<int>(1, p / 2)) : p;
        const CardMeta cm = get_card_meta(sc.id);
        if (cm.type == CT_ATTACK && (r.macro_relic_mask & MRF_MOLTEN_EGG)) sc.upgraded = 1;
        if (cm.type == CT_SKILL && (r.macro_relic_mask & MRF_TOXIC_EGG)) sc.upgraded = 1;
        if (cm.type == CT_POWER && (r.macro_relic_mask & MRF_FROZEN_EGG)) sc.upgraded = 1;
        if ((r.macro_relic_mask & MRF_FRESNEL_LENS) && sc.enchant_id == 0 && is_card_enchantable_with(MasterCard{sc.id, sc.upgraded, 0, 0, 0, 0}, EnchantId::NIMBLE)) {
            sc.enchant_id = static_cast<uint8_t>(EnchantId::NIMBLE);
            sc.enchant_amt = 2;
        }
    }
    for (int i = 0; i < 3; ++i) {
        if (!r.shop.relics[i].sold) r.shop.relics[i].price = apply_shop_discount(r, r.shop.relics[i].base_price);
        if (!r.shop.potions[i].sold) r.shop.potions[i].price = apply_shop_discount(r, r.shop.potions[i].base_price);
    }
    r.shop.remove_price = apply_shop_discount(r, r.shop.remove_base_price);
}

inline void advance_after_rewards(RunState& r) noexcept;

inline void enter_shop_room(RunState& r) noexcept {
    r.combat_was_lava_intact = 0;
    r.in_fake_shop = 0;
    // Exact sts2.dll FoulPotion + MerchantRoom: throw ALL held FoulPotions at Merchant for +100g each!
    {
        bool threw = false;
        for (int i = 0; i < r.potion_slots && i < MAX_POTIONS; ++i) {
            if (r.potions[i] == PotionId::FOUL_POTION) {
                r.potions[i] = PotionId::NONE;
                run_gain_gold(r, 100);
                threw = true;
            }
        }
        if (threw) run_recount_potions(r);
    }
    if (r.macro_relic_mask & MRF_MEAL_TICKET) run_heal(r, 15);
    std::memset(&r.shop, 0, sizeof(ShopState));
    for (int i = 0; i < 3; ++i) r.shop.relics[i].sold = 1;
    // 5 Ironclad cards: 2 Attack, 2 Skill, 1 Power (sts2.dll MerchantInventory)
    populate_shop_card_slot(r, 0, false, CT_ATTACK);
    populate_shop_card_slot(r, 1, false, CT_ATTACK);
    populate_shop_card_slot(r, 2, false, CT_SKILL);
    populate_shop_card_slot(r, 3, false, CT_SKILL);
    populate_shop_card_slot(r, 4, false, CT_POWER);
    // 2 Colorless cards: 1 Uncommon, 1 Rare
    populate_shop_card_slot(r, 5, true, CT_NONE, 3);
    populate_shop_card_slot(r, 6, true, CT_NONE, 4);
    // Random class card 50% off!
    int sale_idx = r.shop_rng.next_int(5);
    r.shop.cards[sale_idx].on_sale = 1;
    r.shop.cards[sale_idx].price = static_cast<int16_t>(std::max<int>(1, r.shop.cards[sale_idx].price / 2));

    // 3 Relics: 2 RollRarity + 1 Shop rarity (sts2.dll; respects IsAllowedInShops!)
    for (int i = 0; i < 3; ++i) populate_shop_relic_slot(r, i);

    // 3 Potions
    for (int i = 0; i < 3; ++i) populate_shop_potion_slot(r, i);

    // Card removal cost: A6+ Inflation = 100 + 50*n, A0-A5 = 75 + 25*n
    int32_t rem_base = (r.ascension >= 6) ? Sts2MacroConstants::kRemoveBaseA6 : Sts2MacroConstants::kRemoveBaseA0;
    int32_t rem_inc  = (r.ascension >= 6) ? Sts2MacroConstants::kRemoveIncA6  : Sts2MacroConstants::kRemoveIncA0;
    r.shop.remove_base_price = static_cast<int16_t>(rem_base + rem_inc * static_cast<int32_t>(r.removals_used));
    r.shop.remove_price = apply_shop_discount(r, r.shop.remove_base_price);
    r.shop.remove_used_here = 0;
    r.phase = PHASE_SHOP;

    // Exact sts2.dll LordsParasol (#1047) & STS2 Wiki: on entering Merchant, IMMEDIATELY obtain ALL
    // shop cards, ALL shop relics, and all potions that fit (respects Sozu) at 0 gold (MawBank stays intact!),
    // then perform 1 unskippable free Card Removal; un-bought potions stay on shelf at normal prices!
    if (r.macro_relic_mask & MRF_LORDS_PARASOL) {
        for (int i = 0; i < 7; ++i) {
            auto& sc = r.shop.cards[i];
            if (!sc.sold && r.deck_count < MAX_MASTER_DECK) {
                run_add_card(r, sc.id, sc.upgraded, sc.enchant_id, sc.enchant_amt);
                if (r.macro_relic_mask & MRF_THE_COURIER) {
                    CardType wt = (i < 2) ? CT_ATTACK : ((i < 4) ? CT_SKILL : ((i == 4) ? CT_POWER : CT_NONE));
                    populate_shop_card_slot(r, i, i >= 5, wt, i == 5 ? 3 : (i == 6 ? 4 : 0));
                } else {
                    sc.sold = 1;
                }
            }
        }
        for (int i = 0; i < 3; ++i) {
            auto& sr = r.shop.relics[i];
            if (!sr.sold && sr.catalog_idx != 0xFFFF) {
                uint16_t bought = sr.catalog_idx;
                sr.sold = 1;
                run_obtain_relic(r, bought);
                if (r.macro_relic_mask & MRF_THE_COURIER) {
                    populate_shop_relic_slot(r, i, /*is_courier_restock=*/true);
                }
            }
        }
        if (!(r.combat_relic_hi & RF2_SOZU)) {
            for (int i = 0; i < 3; ++i) {
                auto& sp = r.shop.potions[i];
                if (!sp.sold && run_add_potion_if_space(r, sp.id)) {
                    if (r.macro_relic_mask & MRF_THE_COURIER) {
                        populate_shop_potion_slot(r, i);
                    } else {
                        sp.sold = 1;
                    }
                }
            }
        }
        reprice_shop_inventory(r);
        if (!r.shop.remove_used_here && r.deck_count > 1 && run_has_removable_card(r)) {
            r.shop.remove_used_here = 1;
            r.removals_used++;
            if (r.pending_deck_sel_purpose == DSEL_NONE) {
                r.reward_return_phase = PHASE_SHOP;
                enter_deck_select(r, DSEL_REMOVE, 1, PHASE_SHOP);
                return;
            } else {
                r.pending_free_shop_remove = 1;
            }
        }
        if (r.pending_deck_sel_purpose != DSEL_NONE || r.pending_free_shop_remove ||
            r.pending_card_rewards > 0 || r.pending_potion_rewards > 0 ||
            r.pending_relic_rewards > 0 || r.offered_potion != PotionId::NONE) {
            r.reward_return_phase = PHASE_SHOP;
            advance_after_rewards(r);
        }
    }
}

inline void enter_rest_site(RunState& r) noexcept {
    r.combat_was_lava_intact = 0;
    r.rest_used_mask = 0;
    if (r.macro_relic_mask & MRF_ETERNAL_FEATHER) {
        run_heal(r, (static_cast<int32_t>(r.deck_count) / 5) * 3);
    }
    // Exact sts2.dll VenerableTeaSet.cs & FakeVenerableTeaSet.cs: arm upon entering ANY Rest Site!
    if (r.combat_relic_lo & RF_VENERABLE_TEA_SET) {
        r.tea_set_ready = 1;
    }
    if (r.combat_relic_hi & RF2_FAKE_TEA_SET) {
        r.fake_tea_set_ready = 1;
    }
    r.phase = PHASE_REST_SITE;
}

inline void enter_treasure_room(RunState& r) noexcept {
    r.combat_was_lava_intact = 0;
    // Exact sts2.dll SilverCrucible: suppresses gold, relic, & SpoilsMap in the 1st Treasure room entered!
    if (r.macro_relic_mask & MRF_SILVER_CRUCIBLE) {
        r.silver_crucible_treasures_seen++;
        if (r.silver_crucible_treasures_seen == 1) {
            r.phase = PHASE_MAP;
            return;
        }
    }
    // Exact sts2.dll SpoilsMap Quest: reaching Act 2's guaranteed Treasure row completes every SpoilsMap (+600g & removes card)!
    if (r.act == 2 && r.map.cur_row == r.map.map_length - 7) {
        for (int i = r.deck_count - 1; i >= 0; --i) {
            if (r.deck[i].id == CardId::SPOILS_MAP) {
                run_remove_deck_idx(r, i);
                run_gain_gold(r, 600);
            }
        }
    }
    // sts2.dll TreasureRoom: gold = NextInt(42, 53) * (A3+ Poverty ? 0.75 : 1.0)
    int32_t raw_gold = r.reward_rng.next_int(Sts2MacroConstants::kTreasureGoldMin, Sts2MacroConstants::kTreasureGoldMaxExc);
    if (r.ascension >= 3) raw_gold = static_cast<int32_t>(static_cast<float>(raw_gold) * Sts2MacroConstants::kPovertyMult);
    run_gain_gold(r, raw_gold);
    // Exact sts2.dll TreasureRoom: pulls strictly from SharedRelicGrabBag (excludes Ironclad class relics)!
    r.offered_relic_cat = roll_relic_from_bag(r, r.reward_rng, 0, /*for_shop=*/false, /*shared_only=*/true);
    if (r.offered_relic_cat == 0xFFFF) {
        r.phase = PHASE_MAP;
    } else {
        r.phase = PHASE_TREASURE;
    }
}

// ============================================================================
// Exact STS2 v0.114.0 8-Ancient Generator (verified 1:1 against reference/sts2.dll!)
//   Act 1: Neow (2 Positive + 1 Curse Ancient Relics w/ exact coin-flip pairs & exclusions)
//   Act 2: Orobas / Pael / Tezcatara / Darv (shared)
//   Act 3: Nonupeipe / Tanx / Vakuu / Darv (shared if not yet seen)
// ============================================================================
inline bool is_banned_cross_class_relic_cat(uint16_t cat_idx) noexcept {
    return cat_idx == kCatIdx_SEA_GLASS ||
           cat_idx == kCatIdx_PRISMATIC_GEM ||
           cat_idx == kCatIdx_KALEIDOSCOPE;
}

inline void enter_ancient_room(RunState& r, uint8_t force_ancient_id = 255) noexcept {
    r.combat_was_lava_intact = 0;
    std::memset(r.event_opts, 0, sizeof(r.event_opts));
    r.num_event_opts = 3;

    auto make_relic_opt = [&](uint16_t cat_idx) -> EventOptionDef {
        if (cat_idx == 0xFFFF || !is_valid_relic_cat(cat_idx)) {
            return {1, EVFX_STAT_TRADE, 20, 8, 100, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0};
        }
        return {1, EVFX_GAIN_RELIC, 0, 0, 0, cat_idx, CardId::NONE, CardId::NONE, 0, 0, 0, 0};
    };

    auto pick_unowned = [&](const uint16_t* pool, int n, uint16_t excl0 = 0xFFFF, uint16_t excl1 = 0xFFFF) -> uint16_t {
        uint16_t cands[24];
        int nc = 0;
        for (int i = 0; i < n && nc < 24; ++i) {
            uint16_t c = pool[i];
            if (c == excl0 || c == excl1 || run_has_catalog_relic(r, c)) continue;
            cands[nc++] = c;
        }
        if (nc == 0) return roll_relic_from_bag(r, r.event_rng, 7);
        return cands[r.event_rng.next_int(nc)];
    };

    if (r.act == 1) {
        // Exact sts2.dll Neow::GenerateInitialOptions:
        //   1 Curse Ancient Relic + 2 Positive Ancient Relics (w/ exact coin-flip pairs & mutual exclusions!)
        r.cur_event_id = 100; // Neow
        uint16_t curse_excl = 0xFFFF;
        if (r.is_multiplayer) {
            for (int i = 0; i < kNum_kNeowCursePool; ++i) {
                if (get_catalog_relic_id(kNeowCursePool[i]) == RelicId::SILVER_CRUCIBLE) {
                    curse_excl = kNeowCursePool[i];
                    break;
                }
            }
        }
        uint16_t chosen_curse = pick_unowned(kNeowCursePool, kNum_kNeowCursePool, curse_excl);

        uint16_t pos[24];
        int np = 0;
        for (int i = 0; i < kNum_kNeowPosBasePool; ++i) {
            uint16_t c = kNeowPosBasePool[i];
            if (r.is_multiplayer && get_catalog_relic_id(c) == RelicId::WINGED_BOOTS) continue; // WingedBoots is SP-only!
            if (run_has_catalog_relic(r, c)) continue;
            // Exact sts2.dll Neow mutual exclusions with chosen curse:
            if (chosen_curse == kCatIdx_CURSED_PEARL && c == kCatIdx_GOLDEN_PEARL) continue;
            if (chosen_curse == kCatIdx_HEFTY_TABLET && c == kCatIdx_ARCANE_SCROLL) continue;
            if (chosen_curse == kCatIdx_LEAFY_POULTICE && c == kCatIdx_NEW_LEAF) continue;
            if (chosen_curse == kCatIdx_PRECARIOUS_SHEARS && c == kCatIdx_PRECISE_SCISSORS) continue;
            if (chosen_curse == kCatIdx_NEOWS_SACRIFICE && (c == kCatIdx_PHIAL_HOLSTER || c == kCatIdx_LOST_COFFER)) continue;
            pos[np++] = c;
        }
        if (r.is_multiplayer && !run_has_catalog_relic(r, 219) && np < 24) {
            pos[np++] = 219; // MassiveScroll (MP-only Ancient relic in Neow PositiveOptions!)
        }
        if (r.allow_cross_class && !run_has_catalog_relic(r, kCatIdx_KALEIDOSCOPE) && np < 24) {
            pos[np++] = kCatIdx_KALEIDOSCOPE;
        }
        // 3 authentic coin-flip positive pairs (sts2.dll Neow::GenerateInitialOptions)
        if (chosen_curse != kCatIdx_LARGE_CAPSULE) {
            uint16_t p0 = (r.event_rng.next_int(2) == 0) ? kCatIdx_LAVA_ROCK : kCatIdx_SMALL_CAPSULE;
            if (!run_has_catalog_relic(r, p0) && np < 24) pos[np++] = p0;
        }
        {
            uint16_t p1 = (r.event_rng.next_int(2) == 0) ? kCatIdx_NUTRITIOUS_OYSTER : kCatIdx_STONE_HUMIDIFIER;
            if (!run_has_catalog_relic(r, p1) && np < 24) pos[np++] = p1;
        }
        {
            uint16_t p2 = (r.event_rng.next_int(2) == 0) ? kCatIdx_NEOWS_TALISMAN : kCatIdx_POMANDER;
            if (!run_has_catalog_relic(r, p2) && np < 24) pos[np++] = p2;
        }
        r.event_rng.unstable_shuffle(pos, np);
        uint16_t pos0 = (np >= 1) ? pos[0] : roll_relic_from_bag(r, r.event_rng, 7);
        uint16_t pos1 = (np >= 2) ? pos[1] : roll_relic_from_bag(r, r.event_rng, 7);

        r.event_opts[0] = make_relic_opt(pos0);
        r.event_opts[1] = make_relic_opt(pos1);
        r.event_opts[2] = make_relic_opt(chosen_curse);
    } else if (r.act == 2) {
        // Exact sts2.dll RunState.cs:388-413: Darv has 12.5% chance in Act 2 (1/8), else uniform across Orobas/Pael/Tezcatara!
        const bool force_sea_glass = (r.event_curric_bucket == 1 && r.allow_cross_class && !run_has_catalog_relic(r, kCatIdx_SEA_GLASS));
        int which = (force_ancient_id == 101) ? 0
                  : (force_ancient_id == 102) ? 1
                  : (force_ancient_id == 103) ? 2
                  : (force_ancient_id == 107) ? 3
                  : (force_sea_glass ? 0 : ((r.event_rng.next_int(8) == 0) ? 3 : r.event_rng.next_int(3)));
        if (which == 0) {
            r.cur_event_id = 101; // Orobas
            r.orobas_sea_glass_char = 255;
            if (r.allow_cross_class) {
                // Exact sts2.dll Orobas::GenerateInitialOptions:
                // OptionPool1 = [ElectricShrymp, GlassEye, (NextFloat() < 1/3 ? PrismaticGem : SeaGlass)] ->
                // ElectricShrymp 1/3, GlassEye 1/3, SeaGlass 2/9, PrismaticGem 1/9!
                uint16_t chosen_p1 = kCatIdx_SEA_GLASS;
                if (!force_sea_glass) {
                    uint16_t third = (r.event_rng.next_int(3) == 0) ? kCatIdx_PRISMATIC_GEM : kCatIdx_SEA_GLASS;
                    uint16_t p1_3[3] = {215, 157, third};
                    chosen_p1 = pick_unowned(p1_3, 3);
                }
                r.event_opts[0] = make_relic_opt(chosen_p1);
                if (chosen_p1 == kCatIdx_SEA_GLASS) {
                    r.orobas_sea_glass_char = static_cast<uint8_t>((static_cast<int>(r.character) + 1 + r.event_rng.next_int(5)) % 6);
                    r.event_opts[0].param = r.orobas_sea_glass_char;
                }
            } else {
                r.event_opts[0] = make_relic_opt(pick_unowned(kOrobasPool1, kNum_kOrobasPool1));
            }
            r.event_opts[1] = make_relic_opt(pick_unowned(kOrobasPool2, kNum_kOrobasPool2));
            uint16_t op3[2];
            int n3 = 0;
            bool has_starter_relic = (r.character == CHAR_SILENT)
                ? ((r.silent_relic_mask & SRF_RING_OF_THE_SNAKE) != 0)
                : (r.character == CHAR_FOOL)
                    ? ((r.fool_relic_mask & FRF_SONG_BOW) != 0)
                    : (r.character == CHAR_NECROBINDER)
                        ? ((r.necro_relic_mask & NRF_BOUND_PHYLACTERY) != 0)
                        : (r.character == CHAR_REGENT)
                            ? ((r.regent_relic_mask & RGF_DIVINE_RIGHT) != 0)
                            : (r.character == CHAR_DEFECT)
                                ? ((r.defect_relic_mask & DRF_CRACKED_CORE) != 0)
                                : (r.has_burning_blood != 0);
            if (has_starter_relic && !run_has_catalog_relic(r, kCatIdx_TOUCH_OF_OROBAS)) op3[n3++] = kCatIdx_TOUCH_OF_OROBAS;
            const CardId arch_card = (r.character == CHAR_SILENT)      ? CardId::NEUTRALIZE
                                   : (r.character == CHAR_FOOL)        ? CardId::FOOLISH_SHOT
                                   : (r.character == CHAR_NECROBINDER) ? CardId::UNLEASH
                                   : (r.character == CHAR_REGENT)      ? CardId::FALLING_STAR
                                   : (r.character == CHAR_DEFECT)      ? CardId::DUALCAST
                                                                       : CardId::BASH;
            bool has_arch = false;
            for (int i = 0; i < r.deck_count; ++i) if (r.deck[i].id == arch_card) { has_arch = true; break; }
            if (has_arch && !run_has_catalog_relic(r, kCatIdx_ARCHAIC_TOOTH)) op3[n3++] = kCatIdx_ARCHAIC_TOOTH;
            if (n3 > 0) {
                r.event_opts[2] = make_relic_opt(op3[r.event_rng.next_int(n3)]);
            } else {
                // Exact sts2.dll Orobas: lock Pool 3 when neither TouchOfOrobas nor ArchaicTooth is eligible!
                r.event_opts[2] = {0, EVFX_LEAVE, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0};
            }
        } else if (which == 1) {
            r.cur_event_id = 102; // Pael (sts2.dll Pael.cs exact pools & gating!)
            r.event_opts[0] = make_relic_opt(pick_unowned(kPaelPool1, kNum_kPaelPool1));
            uint16_t pp2[8];
            int np2 = 0;
            auto add_p2 = [&](uint16_t ci) { if (!run_has_catalog_relic(r, ci) && np2 < 8) pp2[np2++] = ci; };
            add_p2(kCatIdx_PAELS_WING);
            int goopy_ok = 0, rem_ok = 0;
            for (int i = 0; i < r.deck_count; ++i) {
                if (is_card_enchantable_with(r.deck[i], EnchantId::GOOPY)) goopy_ok++;
                if (is_card_removable_master(r.deck[i])) rem_ok++;
            }
            if (goopy_ok >= 3) add_p2(kCatIdx_PAELS_CLAW);
            if (rem_ok >= 5) add_p2(kCatIdx_PAELS_TOOTH);
            // sts2.dll Pael.cs: duplicates {Wing, Claw, Tooth} once then appends PaelsGrowth
            int base_np2 = np2;
            for (int k = 0; k < base_np2 && np2 < 7; ++k) pp2[np2++] = pp2[k];
            add_p2(kCatIdx_PAELS_GROWTH);
            r.event_opts[1] = make_relic_opt(np2 > 0 ? pp2[r.event_rng.next_int(np2)] : pick_unowned(kPaelPool2, kNum_kPaelPool2));
            // Exact sts2.dll Pael Pool 3: PaelsLegion ONLY offered when !Owner.HasEventPet()!
            uint16_t pp3[3];
            int np3 = 0;
            for (int i = 0; i < kNum_kPaelPool3; ++i) {
                if (kPaelPool3[i] == kCatIdx_PAELS_LEGION && run_has_event_pet(r)) continue;
                pp3[np3++] = kPaelPool3[i];
            }
            r.event_opts[2] = make_relic_opt(pick_unowned(pp3, np3));
        } else if (which == 2) {
            r.cur_event_id = 103; // Tezcatara
            uint16_t p1_cands[4];
            int n1 = 0;
            for (int i = 0; i < kNum_kTezcataraPool1; ++i) p1_cands[n1++] = kTezcataraPool1[i];
            for (int i = 0; i < r.deck_count; ++i) {
                if (r.deck[i].id == char_basic_strike(r.character)) { p1_cands[n1++] = kCatIdx_NUTRITIOUS_SOUP; break; }
            }
            r.event_opts[0] = make_relic_opt(pick_unowned(p1_cands, n1));
            r.event_opts[1] = make_relic_opt(pick_unowned(kTezcataraPool2, kNum_kTezcataraPool2));
            r.event_opts[2] = make_relic_opt(pick_unowned(kTezcataraPool3, kNum_kTezcataraPool3));
        } else {
            r.cur_event_id = 107; // Darv (Act 2: 50% 3 relics, 50% 2 relics + DustyTome per sts2.dll!)
            r.darv_seen = 1;
            uint16_t d0 = pick_unowned(kDarvAct2Pool, kNum_kDarvAct2Pool);
            uint16_t d1 = pick_unowned(kDarvAct2Pool, kNum_kDarvAct2Pool, d0);
            uint16_t d2 = (r.event_rng.next_int(2) == 0)
                ? kCatIdx_DUSTY_TOME
                : pick_unowned(kDarvAct2Pool, kNum_kDarvAct2Pool, d0, d1);
            r.event_opts[0] = make_relic_opt(d0);
            r.event_opts[1] = make_relic_opt(d1);
            r.event_opts[2] = make_relic_opt(d2);
        }
    } else {
        // Exact sts2.dll RunState.cs:388-413: if Darv wasn't seen in Act 2 (7/8), 1/14 (~6.25% total) chance in Act 3!
        int which = (force_ancient_id == 104) ? 0
                  : (force_ancient_id == 105) ? 1
                  : (force_ancient_id == 106) ? 2
                  : (force_ancient_id == 107) ? 3
                  : ((!r.darv_seen && r.event_rng.next_int(14) == 0) ? 3 : r.event_rng.next_int(3));
        if (which == 0) {
            r.cur_event_id = 104; // Nonupeipe
            r.act3_ancient_is_nonupeipe = 1;
            uint16_t cands[16];
            int nc = 0;
            for (int i = 0; i < kNum_kNonupeipePool; ++i) cands[nc++] = kNonupeipePool[i];
            int swift_ok = 0;
            for (int i = 0; i < r.deck_count; ++i) if (is_card_enchantable_with(r.deck[i], EnchantId::SWIFT)) swift_ok++;
            if (swift_ok >= 4) cands[nc++] = kCatIdx_BEAUTIFUL_BRACELET; // Exact sts2.dll: >= 4 eligible cards!
            uint16_t a0 = pick_unowned(cands, nc);
            uint16_t a1 = pick_unowned(cands, nc, a0);
            uint16_t a2 = pick_unowned(cands, nc, a0, a1);
            r.event_opts[0] = make_relic_opt(a0);
            r.event_opts[1] = make_relic_opt(a1);
            r.event_opts[2] = make_relic_opt(a2);
        } else if (which == 1) {
            r.cur_event_id = 105; // Tanx
            r.act3_ancient_is_tanx = 1;
            uint16_t cands[16];
            int nc = 0;
            for (int i = 0; i < kNum_kTanxPool; ++i) cands[nc++] = kTanxPool[i];
            int inst_ok = 0;
            for (int i = 0; i < r.deck_count; ++i) if (is_card_enchantable_with(r.deck[i], EnchantId::INSTINCT)) inst_ok++;
            if (inst_ok >= 3) cands[nc++] = kCatIdx_TRI_BOOMERANG;
            uint16_t a0 = pick_unowned(cands, nc);
            uint16_t a1 = pick_unowned(cands, nc, a0);
            uint16_t a2 = pick_unowned(cands, nc, a0, a1);
            r.event_opts[0] = make_relic_opt(a0);
            r.event_opts[1] = make_relic_opt(a1);
            r.event_opts[2] = make_relic_opt(a2);
        } else if (which == 2) {
            r.cur_event_id = 106; // Vakuu
            r.event_opts[0] = make_relic_opt(pick_unowned(kVakuuPool1, kNum_kVakuuPool1));
            r.event_opts[1] = make_relic_opt(pick_unowned(kVakuuPool2, kNum_kVakuuPool2));
            r.event_opts[2] = make_relic_opt(pick_unowned(kVakuuPool3, kNum_kVakuuPool3));
        } else {
            r.cur_event_id = 107; // Darv (Act 3: no Ectoplasm/Sozu; 50% 3 relics, 50% 2 relics + DustyTome per sts2.dll!)
            r.darv_seen = 1;
            uint16_t d0 = pick_unowned(kDarvAct3Pool, kNum_kDarvAct3Pool);
            uint16_t d1 = pick_unowned(kDarvAct3Pool, kNum_kDarvAct3Pool, d0);
            uint16_t d2 = (r.event_rng.next_int(2) == 0)
                ? kCatIdx_DUSTY_TOME
                : pick_unowned(kDarvAct3Pool, kNum_kDarvAct3Pool, d0, d1);
            r.event_opts[0] = make_relic_opt(d0);
            r.event_opts[1] = make_relic_opt(d1);
            r.event_opts[2] = make_relic_opt(d2);
        }
    }
    r.phase = PHASE_ANCIENT;
}

// ============================================================================
// Authentic STS2 v0.114.0 ? Room Event Generator (49 verified events across 4 Biomes + Shared!)
// Aligned 1:1 with reference/sts2.dll & reference/sts2-sim Act Event pools & numeric values.
//   0..12  : Overgrowth (13 events)
//   13..21 : Underdocks (9 events; SunkenStatue shared w/ Overgrowth id=7)
//   22..29 : Hive (8 events)
//   30..35 : Glory (6 events)
//   36..48 : Shared (13 events)
// ============================================================================
// Exact sts2.dll EndlessConveyor dish roller (8 dishes, weighted, no consecutive repeat, every 5th = SeapunkSalad!)
inline uint8_t roll_endless_conveyor_dish(RunState& r) noexcept {
    r.endless_conveyor_grabs++;
    if (r.endless_conveyor_grabs % 5 == 0) {
        r.endless_conveyor_last_dish = 8; // SEAPUNK_SALAD (FeedingFrenzy)
        return 8;
    }
    struct DishW { uint8_t id; float w; };
    DishW list[8];
    int n = 0;
    auto push = [&](uint8_t id, float w) {
        if (id != r.endless_conveyor_last_dish && n < 8) list[n++] = {id, w};
    };
    push(1, 6.0f); // CAVIAR (+4 MaxHP)
    push(2, 3.0f); // SPICY_SNAPPY (random upgrade 1)
    push(3, 3.0f); // JELLY_LIVER (transform 1)
    push(4, 3.0f); // FRIED_EEL (random Colorless card)
    if (r.potions_held < r.potion_slots) push(5, 3.0f); // SUSPICIOUS_CONDIMENT (random potion)
    if (r.hp < r.max_hp) push(6, 6.0f); // CLAM_ROLL (+10 HP)
    if (r.endless_conveyor_grabs > 1) push(7, 1.0f); // GOLDEN_FYSH (+75g free!)
    float tot = 0.0f;
    for (int i = 0; i < n; ++i) tot += list[i].w;
    float u = r.event_rng.next_float() * tot;
    uint8_t pick = (n > 0) ? list[n - 1].id : 1;
    for (int i = 0; i < n; ++i) {
        u -= list[i].w;
        if (u < 0.0f) { pick = list[i].id; break; }
    }
    r.endless_conveyor_last_dish = pick;
    return pick;
}

inline EventOptionDef make_endless_conveyor_grab_opt(const RunState& r, uint8_t dish) noexcept {
    const uint8_t can = (r.gold >= 40) ? 1 : 0;
    switch (dish) {
        case 1: return {can, EVFX_STAT_TRADE,    0,  4, -40, 0xFFFF, CardId::NONE,           CardId::NONE, 0, 0, 1, 6}; // Caviar (+4 MaxHP)
        case 2: return {can, EVFX_UPGRADE_RAND2, 0,  0, -40, 0xFFFF, CardId::NONE,           CardId::NONE, 0, 0, 1, 6}; // SpicySnappy (rand upg)
        case 3: return {can, EVFX_TRANSFORM_SEL, 0,  0, -40, 0xFFFF, CardId::NONE,           CardId::NONE, 0, 0, 1, 6}; // JellyLiver (transform 1)
        case 4: return {can, EVFX_GAIN_CARD,     0,  0, -40, 0xFFFF, CardId::NONE,           CardId::NONE, 0, 0, 1, EVRC_COLORLESS_SINGLE}; // FriedEel
        case 5: return {can, EVFX_GAIN_POTION,   0,  0, -40, 0xFFFF, CardId::NONE,           CardId::NONE, 0, 0, 1, 6}; // SuspiciousCondiment
        case 6: return {can, EVFX_STAT_TRADE,   10,  0, -40, 0xFFFF, CardId::NONE,           CardId::NONE, 0, 0, 6, 6}; // ClamRoll (+10 HP)
        case 7: return {can, EVFX_STAT_TRADE,    0,  0,  75, 0xFFFF, CardId::NONE,           CardId::NONE, 0, 0, 7, 6}; // GoldenFysh (+75g free!)
        case 8: return {can, EVFX_GAIN_CARD,     0,  0, -40, 0xFFFF, CardId::FEEDING_FRENZY, CardId::NONE, 0, 0, 1, 6}; // SeapunkSalad
        default:return {can, EVFX_STAT_TRADE,    0,  4, -40, 0xFFFF, CardId::NONE,           CardId::NONE, 0, 0, 1, 6};
    }
}

inline bool run_has_card(const RunState& r, CardId cid) noexcept {
    for (int i = 0; i < r.deck_count; ++i) if (r.deck[i].id == cid) return true;
    return false;
}

inline uint8_t get_potion_rarity_code(PotionId pid) noexcept {
    if (pid == PotionId::POISON_POTION || pid == PotionId::PRECISION_POTION || pid == PotionId::POTION_OF_DOOM || pid == PotionId::STAR_POTION || pid == PotionId::FOCUS_POTION) return 2;
    if (pid == PotionId::CUNNING_POTION || pid == PotionId::BOTTLED_SONG || pid == PotionId::BONE_BREW || pid == PotionId::KINGS_COURAGE || pid == PotionId::POTION_OF_CAPACITY) return 3;
    if (pid == PotionId::GHOST_IN_A_JAR || pid == PotionId::CRYSTALLINE_EUPHORIA || pid == PotionId::POT_OF_GHOULS || pid == PotionId::COSMIC_CONCOCTION || pid == PotionId::ESSENCE_OF_DARKNESS) return 4;
    for (int i = 0; i < kNum_kPotionPoolCommon; ++i) if (kPotionPoolCommon[i] == pid) return 2;
    for (int i = 0; i < kNum_kPotionPoolUncommon; ++i) if (kPotionPoolUncommon[i] == pid) return 3;
    for (int i = 0; i < kNum_kPotionPoolRare; ++i) if (kPotionPoolRare[i] == pid) return 4;
    // Event potions (Ambergris, FoulPotion, GlowwaterPotion) map to Rare per TheFutureOfPotions.cs:25!
    return 4;
}

inline void push_spec_relic(RunState& r, uint16_t cat_idx) noexcept {
    if (is_valid_relic_cat(cat_idx) && r.pending_spec_relic_cnt < 8) {
        r.pending_spec_relics[r.pending_spec_relic_cnt++] = cat_idx;
    }
}

inline void push_spec_potion(RunState& r, PotionId pid) noexcept {
    if (pid != PotionId::NONE && !(r.combat_relic_hi & RF2_SOZU) && r.pending_spec_pot_cnt < 6) {
        r.pending_spec_pots[r.pending_spec_pot_cnt++] = pid;
    }
}

inline void push_spec_card_reward(RunState& r, uint8_t rar, uint8_t type_filter, uint8_t force_upg) noexcept {
    if (r.pending_spec_card_cnt < 6) {
        int idx = r.pending_spec_card_cnt++;
        r.pending_spec_card_rar[idx] = rar;
        r.pending_spec_card_type[idx] = type_filter;
        r.pending_spec_card_upg[idx] = force_upg;
    }
}

// Uniform rarity (and optional type-filtered & force-upgraded) 3-card class reward
// Used by TheFutureOfPotions & CrystalSphere (NoRarityModification | NoCardPoolModifications!)
inline void populate_specific_card_reward(RunState& r, uint8_t rar, uint8_t type_filter, uint8_t force_upg, bool is_reroll = false) noexcept {
    CardId cands[64];
    int nc = 0;
    auto add_pool = [&](const CardId* arr, int n, bool respect_ban) {
        for (int i = 0; i < n && nc < 64; ++i) {
            if (respect_ban && is_card_banned(r, arr[i])) continue;
            if (type_filter == 0 || static_cast<uint8_t>(get_card_meta(arr[i]).type) == type_filter) {
                cands[nc++] = arr[i];
            }
        }
    };
    if (r.character == CHAR_SILENT) {
        if (rar == 4) add_pool(kDraftSilRare, kNum_kDraftSilRare, true);
        else if (rar == 3) add_pool(kDraftSilUncommon, kNum_kDraftSilUncommon, true);
        else add_pool(kDraftSilCommon, kNum_kDraftSilCommon, true);
        if (nc == 0) add_pool(kDraftSilCommon, kNum_kDraftSilCommon, false);
    } else if (r.character == CHAR_FOOL) {
        if (rar == 4) add_pool(kDraftFoolRare, kNum_kDraftFoolRare, true);
        else if (rar == 3) add_pool(kDraftFoolUncommon, kNum_kDraftFoolUncommon, true);
        else add_pool(kDraftFoolCommon, kNum_kDraftFoolCommon, true);
        if (nc == 0) add_pool(kDraftFoolCommon, kNum_kDraftFoolCommon, false);
    } else if (r.character == CHAR_NECROBINDER) {
        if (rar == 4) add_pool(kDraftNecroRare, kNum_kDraftNecroRare, true);
        else if (rar == 3) add_pool(kDraftNecroUncommon, kNum_kDraftNecroUncommon, true);
        else add_pool(kDraftNecroCommon, kNum_kDraftNecroCommon, true);
        if (nc == 0) add_pool(kDraftNecroCommon, kNum_kDraftNecroCommon, false);
    } else if (r.character == CHAR_REGENT) {
        if (rar == 4) add_pool(kDraftRegentRare, kNum_kDraftRegentRare, true);
        else if (rar == 3) add_pool(kDraftRegentUncommon, kNum_kDraftRegentUncommon, true);
        else add_pool(kDraftRegentCommon, kNum_kDraftRegentCommon, true);
        if (nc == 0) add_pool(kDraftRegentCommon, kNum_kDraftRegentCommon, false);
    } else if (r.character == CHAR_DEFECT) {
        if (rar == 4) add_pool(kDraftDefectRare, kNum_kDraftDefectRare, true);
        else if (rar == 3) add_pool(kDraftDefectUncommon, kNum_kDraftDefectUncommon, true);
        else add_pool(kDraftDefectCommon, kNum_kDraftDefectCommon, true);
        if (nc == 0) add_pool(kDraftDefectCommon, kNum_kDraftDefectCommon, false);
    } else {
        if (rar == 4) add_pool(kDraftIcRare, kNum_kDraftIcRare, true);
        else if (rar == 3) add_pool(kDraftIcUncommon, kNum_kDraftIcUncommon, true);
        else add_pool(kDraftIcCommon, kNum_kDraftIcCommon, true);
        if (nc == 0) add_pool(kDraftIcCommon, kNum_kDraftIcCommon, false);
    }

    if (r.is_multiplayer && (rar == 3 || rar == 4)) {
        const CardId* mp_arr = nullptr;
        int mp_n = 0;
        get_mp_class_cards_by_rarity(r.character, rar, mp_arr, mp_n);
        add_pool(mp_arr, mp_n, true);
    }

    r.reward_rng.unstable_shuffle(cands, nc);
    int n_opts = std::min(3, nc);
    r.num_card_offers = static_cast<uint8_t>(n_opts);
    r.card_reward_is_select = 0;
    r.card_reward_can_reroll = (!is_reroll && (r.macro_relic_mask & MRF_DRIFTWOOD) != 0) ? 1 : 0;
    r.cur_cr_kind = 1;
    r.cur_cr_force_rar = rar;
    r.cur_cr_spec_type = type_filter;
    r.cur_cr_spec_upg = force_upg;

    int wing_slot = (r.macro_relic_mask & MRF_WING_CHARM) && n_opts > 0 ? r.reward_rng.next_int(n_opts) : -1;
    const bool crucible_active = (r.silver_crucible_left > 0);
    const bool silken_active = ((r.macro_relic_mask & MRF_SILKEN_TRESS) != 0 && !r.silken_tress_used);
    const bool glitter_active = ((r.macro_relic_mask & MRF_GLITTER) != 0);

    for (int i = 0; i < n_opts; ++i) {
        CardId cid = cands[i];
        uint8_t upg = (force_upg || crucible_active) ? 1 : roll_card_upgrade(r, rar, r.reward_rng);
        const CardMeta cm = get_card_meta(cid);
        if (cm.type == CT_ATTACK && (r.macro_relic_mask & MRF_MOLTEN_EGG)) upg = 1;
        if (cm.type == CT_SKILL && (r.macro_relic_mask & MRF_TOXIC_EGG)) upg = 1;
        if (cm.type == CT_POWER && (r.macro_relic_mask & MRF_FROZEN_EGG)) upg = 1;
        uint8_t eid = (i == wing_slot) ? static_cast<uint8_t>(EnchantId::SWIFT) : 0;
        uint8_t eamt = (i == wing_slot) ? 1 : 0;
        if ((silken_active || glitter_active) && eid == 0) {
            eid = static_cast<uint8_t>(EnchantId::GLAM);
            eamt = 1;
        }
        if ((r.macro_relic_mask & MRF_FRESNEL_LENS) && eid == 0 && is_card_enchantable_with(MasterCard{cid, upg, 0, 0, 0, 0}, EnchantId::NIMBLE)) {
            eid = static_cast<uint8_t>(EnchantId::NIMBLE);
            eamt = 2;
        }
        r.card_offers[i] = {cid, upg, eid, eamt, rar};
    }
    if (crucible_active) r.silver_crucible_left--;
    if (silken_active) r.silken_tress_used = 1;
    r.phase = PHASE_CARD_REWARD;
}

// Exact sts2.dll Driftwood (Orobas Ancient relic): once per CardReward, reroll all card options with identical pool/odds/LastingCandy!
inline void reroll_current_card_reward(RunState& r) noexcept {
    if (r.phase != PHASE_CARD_REWARD || !r.card_reward_can_reroll || !(r.macro_relic_mask & MRF_DRIFTWOOD)) return;
    r.card_reward_can_reroll = 0;
    if (r.cur_cr_kind == 1) {
        populate_specific_card_reward(r, r.cur_cr_force_rar, r.cur_cr_spec_type, r.cur_cr_spec_upg, /*is_reroll=*/true);
    } else {
        populate_card_reward(
            r,
            static_cast<int>(r.cur_cr_mode),
            (r.cur_cr_flags & 1u) != 0,
            (r.cur_cr_flags & 2u) != 0,
            static_cast<int>(r.cur_cr_override_cnt),
            (r.cur_cr_flags & 4u) != 0,
            r.cur_cr_force_rar,
            (r.cur_cr_flags & 8u) != 0,
            /*select_mode=*/0,
            (r.cur_cr_flags & 16u) != 0,
            /*is_reroll=*/true,
            r.cur_cr_char_override,
            (r.cur_cr_flags2 & 2u) != 0,
            (r.cur_cr_flags2 & 1u) != 0);
    }
}

// Exact sts2.dll CrystalSphereMinigame (11x11 board, 15 items) resolved with exact E2Ev3Eval 3x3 max-cover heuristic!
inline void resolve_crystal_sphere_minigame(RunState& r, int divinations) noexcept {
    struct CSItem {
        uint8_t kind;     // 0=Relic, 1=PotCommon, 2=PotRare, 3=CardC, 4=CardU, 5=CardR, 6=Curse, 7=Gold10, 8=Gold30
        uint8_t w, h;
        int8_t  px, py;
        bool    placed, revealed;
    };
    static constexpr CSItem kBatch[15] = {
        {0, 4, 4, -1, -1, false, false}, // Relic (4x4)
        {1, 1, 3, -1, -1, false, false}, // Common Potion (1x3)
        {1, 1, 3, -1, -1, false, false}, // Common Potion (1x3)
        {2, 2, 2, -1, -1, false, false}, // Rare Potion (2x2)
        {3, 2, 2, -1, -1, false, false}, // Common CardReward (2x2)
        {4, 2, 2, -1, -1, false, false}, // Uncommon CardReward (2x2)
        {5, 2, 2, -1, -1, false, false}, // Rare CardReward (2x2)
        {6, 2, 2, -1, -1, false, false}, // Curse Doubt (2x2)
        {7, 1, 1, -1, -1, false, false}, // Gold 10 (1x1) x5
        {7, 1, 1, -1, -1, false, false},
        {7, 1, 1, -1, -1, false, false},
        {7, 1, 1, -1, -1, false, false},
        {7, 1, 1, -1, -1, false, false},
        {8, 2, 1, -1, -1, false, false}, // Big Gold 30 (2x1) x2
        {8, 2, 1, -1, -1, false, false},
    };
    bool hidden[11][11];
    int8_t occ[11][11];
    CSItem items[15];

    // Exact CrystalSphereMinigame.cs:37-48: 11x11 board w/ Manhattan-distance<=2 corners cleared, up to 10 placement retries
    for (int attempt = 0; attempt < 10; ++attempt) {
        for (int x = 0; x < 11; ++x) {
            for (int y = 0; y < 11; ++y) {
                int dx = std::min(x, 10 - x);
                int dy = std::min(y, 10 - y);
                hidden[x][y] = (dx + dy > 2);
                occ[x][y] = -1;
            }
        }
        bool all_ok = true;
        for (int i = 0; i < 15; ++i) {
            items[i] = kBatch[i];
            if (!all_ok) continue;
            int cand_x[121], cand_y[121], nc = 0;
            for (int x = 0; x <= 11 - items[i].w; ++x) {
                for (int y = 0; y <= 11 - items[i].h; ++y) {
                    bool ok = true;
                    for (int dx = 0; dx < items[i].w && ok; ++dx)
                        for (int dy = 0; dy < items[i].h && ok; ++dy)
                            if (!hidden[x + dx][y + dy] || occ[x + dx][y + dy] >= 0) ok = false;
                    if (ok) { cand_x[nc] = x; cand_y[nc] = y; nc++; }
                }
            }
            if (nc == 0) { all_ok = false; continue; }
            int p = r.event_rng.next_int(nc);
            items[i].px = static_cast<int8_t>(cand_x[p]);
            items[i].py = static_cast<int8_t>(cand_y[p]);
            items[i].placed = true;
            for (int dx = 0; dx < items[i].w; ++dx)
                for (int dy = 0; dy < items[i].h; ++dy)
                    occ[cand_x[p] + dx][cand_y[p] + dy] = static_cast<int8_t>(i);
        }
        if (all_ok) break;
    }

    // Information-safe 3x3 max-cover heuristic (strictly uses ONLY already-revealed cells!):
    // Avoids completing partially-revealed Doubt (kind==6) and prioritizes finishing partially-revealed rewards!
    for (int step = 0; step < divinations; ++step) {
        // Compute risk/bonus map strictly from currently-visible (!hidden) tiles
        double cell_mod[11][11] = {};
        for (int x = 0; x < 11; ++x) {
            for (int y = 0; y < 11; ++y) {
                if (hidden[x][y]) continue;
                int8_t iid = occ[x][y];
                if (iid < 0 || items[iid].revealed) continue;
                const bool is_doubt = (items[iid].kind == 6);
                const double w = is_doubt ? -80.0 : (items[iid].kind == 0 ? 18.0 : (items[iid].kind <= 5 ? 12.0 : 4.0));
                for (int dx = -1; dx <= 1; ++dx) {
                    for (int dy = -1; dy <= 1; ++dy) {
                        int nx = x + dx, ny = y + dy;
                        if (nx >= 0 && nx < 11 && ny >= 0 && ny < 11 && hidden[nx][ny]) {
                            cell_mod[nx][ny] += w;
                        }
                    }
                }
            }
        }
        int bx = -1, by = -1;
        double best_sc = -1e9;
        for (int x = 0; x < 11; ++x) {
            for (int y = 0; y < 11; ++y) {
                if (!hidden[x][y]) continue;
                int cover = 0;
                double mod_sum = 0.0;
                for (int dx = -1; dx <= 1; ++dx)
                    for (int dy = -1; dy <= 1; ++dy) {
                        int nx = x + dx, ny = y + dy;
                        if (nx >= 0 && nx < 11 && ny >= 0 && ny < 11 && hidden[nx][ny]) {
                            cover++;
                            mod_sum += cell_mod[nx][ny];
                        }
                    }
                double sc = static_cast<double>(cover) * 10.0 + mod_sum - (std::abs(x - 5.0) + std::abs(y - 5.0)) * 0.1;
                if (sc > best_sc) { best_sc = sc; bx = x; by = y; }
            }
        }
        if (bx < 0) break;
        for (int dx = -1; dx <= 1; ++dx) {
            for (int dy = -1; dy <= 1; ++dy) {
                int nx = bx + dx, ny = by + dy;
                if (nx < 0 || nx >= 11 || ny < 0 || ny >= 11 || !hidden[nx][ny]) continue;
                hidden[nx][ny] = false;
                int8_t iid = occ[nx][ny];
                if (iid >= 0 && !items[iid].revealed && items[iid].placed) {
                    bool done_item = true;
                    for (int ix = 0; ix < items[iid].w && done_item; ++ix)
                        for (int iy = 0; iy < items[iid].h && done_item; ++iy)
                            if (hidden[items[iid].px + ix][items[iid].py + iy]) done_item = false;
                    if (done_item) {
                        items[iid].revealed = true;
                        if (items[iid].kind == 6) {
                            run_add_card(r, CardId::DOUBT, 0);
                        }
                    }
                }
            }
        }
    }

    // Convert revealed items into exact rewards (Gold immediate; Relic/Potion/Card queued for model!)
    for (int i = 0; i < 15; ++i) {
        if (!items[i].revealed) continue;
        switch (items[i].kind) {
            case 0: r.pending_relic_rewards = static_cast<uint8_t>(std::min<int>(5, r.pending_relic_rewards + 1)); break;
            case 1: push_spec_potion(r, (r.character == CHAR_SILENT)
                        ? kSilentPotionPoolCommon[r.event_rng.next_int(kNum_kSilentPotionPoolCommon)]
                        : (r.character == CHAR_FOOL)
                            ? kFoolPotionPoolCommon[r.event_rng.next_int(kNum_kFoolPotionPoolCommon)]
                            : (r.character == CHAR_NECROBINDER)
                                ? kNecroPotionPoolCommon[r.event_rng.next_int(kNum_kNecroPotionPoolCommon)]
                                : (r.character == CHAR_REGENT)
                                    ? kRegentPotionPoolCommon[r.event_rng.next_int(kNum_kRegentPotionPoolCommon)]
                                    : (r.character == CHAR_DEFECT)
                                        ? kDefectPotionPoolCommon[r.event_rng.next_int(kNum_kDefectPotionPoolCommon)]
                                        : kPotionPoolCommon[r.event_rng.next_int(kNum_kPotionPoolCommon)]); break;
            case 2: push_spec_potion(r, (r.character == CHAR_SILENT)
                        ? kSilentPotionPoolRare[r.event_rng.next_int(kNum_kSilentPotionPoolRare)]
                        : (r.character == CHAR_FOOL)
                            ? kFoolPotionPoolRare[r.event_rng.next_int(kNum_kFoolPotionPoolRare)]
                            : (r.character == CHAR_NECROBINDER)
                                ? kNecroPotionPoolRare[r.event_rng.next_int(kNum_kNecroPotionPoolRare)]
                                : (r.character == CHAR_REGENT)
                                    ? kRegentPotionPoolRare[r.event_rng.next_int(kNum_kRegentPotionPoolRare)]
                                    : (r.character == CHAR_DEFECT)
                                        ? kDefectPotionPoolRare[r.event_rng.next_int(kNum_kDefectPotionPoolRare)]
                                        : kPotionPoolRare[r.event_rng.next_int(kNum_kPotionPoolRare)]); break;
            case 3: push_spec_card_reward(r, 2, 0, 0); break;
            case 4: push_spec_card_reward(r, 3, 0, 0); break;
            case 5: push_spec_card_reward(r, 4, 0, 0); break;
            case 7: run_gain_gold(r, 10); break;
            case 8: run_gain_gold(r, 30); break;
            default: break;
        }
    }
}

inline bool is_event_allowed_run(const RunState& r, uint8_t eid) noexcept {
    auto count_tradable_relics = [&]() noexcept -> int {
        int c = 0;
        for (int i = 0; i < r.num_relics; ++i) {
            for (uint16_t k = 0; k < kNumAllRelicCatalog; ++k) {
                if (get_catalog_relic_id(k) == r.relic_ids[i]) {
                    if (is_relic_tradable_run(r, k)) c++;
                    break;
                }
            }
        }
        return c;
    };
    auto has_enchantable = [&](EnchantId en_id) noexcept -> bool {
        for (int i = 0; i < r.deck_count; ++i) {
            if (is_card_enchantable_with(r.deck[i], en_id)) return true;
        }
        return false;
    };
    auto count_removable = [&]() noexcept -> int {
        int c = 0;
        for (int i = 0; i < r.deck_count; ++i) if (is_card_removable_master(r.deck[i])) c++;
        return c;
    };
    switch (eid) {
        case 1:  return !run_has_event_pet(r);
        case 4:  return r.gold >= 149;
        case 5:  return r.gold >= 100 && count_removable() >= 2;
        case 9:  return r.hp * 10 <= r.max_hp * 7;
        case 11: return r.gold >= 44;
        case 12: {
            for (int i = 0; i < r.deck_count; ++i)
                if (is_card_basic_master(r.deck[i]) && is_card_removable_master(r.deck[i])) return true;
            return false;
        }
        case 15: return r.gold >= 120;
        case 16: return has_enchantable(EnchantId::SPIRAL);
        case 19: return r.hp > 5;
        case 20: return r.gold >= 55;
        case 21: return r.hp > (r.hp / 20) && !run_has_event_pet(r);
        case 22: {
            int ns = 0, nd = 0;
            const CardId bstr = char_basic_strike(r.character);
            const CardId bdef = char_basic_defend(r.character);
            for (int i = 0; i < r.deck_count; ++i) {
                if (!is_card_removable_master(r.deck[i])) continue;
                if (r.deck[i].id == bstr) ns++;
                else if (r.deck[i].id == bdef) nd++;
            }
            return ns >= 2 && nd >= 2;
        }
        case 24: return r.hp >= 19;
        case 25: return has_enchantable(EnchantId::PERFECT_FIT);
        case 29: return r.gold >= 125;
        case 30: return has_enchantable(EnchantId::SOULS_POWER);
        case 32: return r.hp >= 12;
        case 33: return !r.act3_ancient_is_tanx;
        case 36: return r.act <= 2;
        case 37: return r.act == 2;
        case 38: return r.act == 2;
        case 39: return r.act >= 2 && r.gold >= 100 && r.potions_held > 0 && count_tradable_relics() >= 1;
        case 40: return r.act <= 2;
        case 41: return true;
        case 42: return r.floor > 6 && count_removable() >= 1;
        case 43: return r.act == 2 && r.potions_held > 0;
        case 44: return r.act >= 2;
        case 45: return r.act <= 2 && r.gold >= 150;
        case 46: return r.act == 1 && r.hp >= 10;
        case 47: return true;
        case 48: return r.act == 2 && r.gold >= 100;
        case 49: return r.act >= 2 && count_tradable_relics() >= 5;
        case 51: return r.act >= 2;
        case 52: return r.floor >= 6;
        case 54: return r.potions_held >= 2;
        case 56: return r.act >= 2 && r.gold >= 100;
        case 57: {
            if (r.is_multiplayer || r.act < 2) return false;
            if (r.gold >= 100) return true;
            for (int i = 0; i < r.potion_slots && i < MAX_POTIONS; ++i)
                if (r.potions[i] == PotionId::FOUL_POTION) return true;
            return false;
        }
        case 2:  return !r.is_multiplayer || r.hp > 8;
        case 3:  return !r.is_multiplayer || r.hp > 18;
        case 60: return r.gold > 175 && r.hp * 4 <= r.max_hp * 3 && !r.act3_ancient_is_nonupeipe;
        default: return true;
    }
}

inline void enter_event_room(RunState& r, uint8_t force_event_id = 255, const RunState* partner = nullptr) noexcept {
    r.combat_was_lava_intact = 0;
    r.event_page_step = 0;
    r.event_give_pot_slot = 255;
    r.slippery_skipped_mask = 0;
    r.event_give_relic_cat[0] = r.event_give_relic_cat[1] = r.event_give_relic_cat[2] = 0xFFFF;
    std::memset(r.event_opts, 0, sizeof(r.event_opts));
    uint8_t pool[48];
    int np = 0;
    auto event_allowed = [&](uint8_t eid) -> bool {
        return is_event_allowed_run(r, eid) && (!partner || is_event_allowed_run(*partner, eid));
    };
    auto has_enchantable = [&](EnchantId ench) -> bool {
        for (int i = 0; i < r.deck_count; ++i) {
            if (is_card_enchantable_with(r.deck[i], ench)) return true;
        }
        return false;
    };
    auto push_if_unseen = [&](uint8_t eid) {
        if (eid < 64 && (r.seen_events_mask & (1ULL << eid)) == 0 && event_allowed(eid) && np < 48) {
            pool[np++] = eid;
        }
    };
    if (r.biome == BIOME_OVERGROWTH) {
        for (uint8_t e = 0; e <= 12; ++e) push_if_unseen(e);
    } else if (r.biome == BIOME_UNDERDOCKS) {
        push_if_unseen(7); // SunkenStatue is in both Overgrowth and Underdocks in sts2.dll!
        for (uint8_t e = 13; e <= 21; ++e) push_if_unseen(e);
        push_if_unseen(52); // PunchOff
        push_if_unseen(53); // WaterfallOfObviousSecrets
    } else if (r.biome == BIOME_HIVE) {
        for (uint8_t e = 22; e <= 29; ++e) push_if_unseen(e);
        push_if_unseen(58); // TheLanternKey (Act 2 Hive)
        if (r.allow_cross_class) {
            push_if_unseen(62); // Exact sts2.dll Hive::get_AllEvents: ColorfulPhilosophers (Act 2 Hive! Dedicated ID 62 avoids ScrollBoxes=61 collision)
        }
    } else {
        for (uint8_t e = 30; e <= 35; ++e) push_if_unseen(e);
        push_if_unseen(50); // HungryForMushrooms
        push_if_unseen(55); // BattlewornDummy (Act 3 Glory)
        push_if_unseen(60); // ThermaeNonupeipe (Act 3 Glory)
    }
    for (uint8_t e = 36; e <= 49; ++e) push_if_unseen(e);
    push_if_unseen(51); // PotionCourier
    push_if_unseen(54); // TheFutureOfPotions (Shared Act 1-3)
    push_if_unseen(56); // CrystalSphere (Shared Act 2-3)
    push_if_unseen(57); // FakeMerchant (Shared Act 2-3)

    // Exact sts2.dll LanternKey.ModifyNextEvent: in Act 3, holding LanternKey forces WarHistorianRepy (id=59)!
    uint8_t forced_curric_eid = 255;
    if (r.event_curric_bucket == 2 && r.act == 1 && (r.seen_events_mask & (1ULL << 21)) == 0 && event_allowed(21)) {
        forced_curric_eid = 21; // WuppyInTrouble
    } else if (r.event_curric_bucket == 3 && r.act == 2 && (r.seen_events_mask & (1ULL << 57)) == 0 && event_allowed(57)) {
        forced_curric_eid = 57; // FakeMerchant
    } else if (r.event_curric_bucket == 4 && r.act == 2 && r.allow_cross_class && (r.seen_events_mask & (1ULL << 62)) == 0 && event_allowed(62)) {
        forced_curric_eid = 62; // ColorfulPhilosophers
    }
    uint8_t eid = (force_event_id != 255)
        ? force_event_id
        : ((r.act == 3 && run_has_card(r, CardId::LANTERN_KEY))
            ? 59
            : ((forced_curric_eid != 255)
                ? forced_curric_eid
                : ((np > 0) ? pool[r.event_rng.next_int(np)] : 47))); // Safe fallback: ThisOrThat
    if (eid != 59) r.seen_events_mask |= (1ULL << eid);
    r.cur_event_id = eid;

    const int16_t rest_heal = static_cast<int16_t>(
        std::floor(static_cast<double>(r.max_hp) * Sts2MacroConstants::kRestHealFrac) +
        ((r.macro_relic_mask & MRF_REGAL_PILLOW) ? 15.0 : 0.0));
    const int16_t full_heal = static_cast<int16_t>(std::max<int32_t>(0, r.max_hp - r.hp));
    const int16_t heal_33   = static_cast<int16_t>(std::max<int32_t>(1, static_cast<int32_t>(r.max_hp * 0.33f)));

    auto add_opt = [&](int idx, EventOptionDef opt) {
        if (opt.gold_delta < 0 && r.gold < -opt.gold_delta) opt.enabled = 0;
        r.event_opts[idx] = opt;
    };

    switch (eid) {
        // --------------------- OVERGROWTH (Act 1A, 0..12) ---------------------
        case 0: // AromaOfChaos (sts2.dll: Let Go = Transform 1 vs Maintain Control = Upgrade 1)
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_TRANSFORM_SEL, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 1, 0});
            add_opt(1, {1, EVFX_UPGRADE_SELECT, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 1, 0});
            break;
        case 1: // ByrdonisNest (sts2.dll: Eat = +7 MaxHP vs Take = ByrdonisEgg Quest card, hatched at Rest Site -> ByrdSwoop!)
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_STAT_TRADE, 0, 7, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            add_opt(1, {1, EVFX_GAIN_CARD, 0, 0, 0, 0xFFFF, CardId::BYRDONIS_EGG, CardId::NONE, 0, 0, 0, 0});
            break;
        case 2: { // DenseVegetation (sts2.dll: Trudge On = -8 HP & +61..99g vs Rest = RestHeal + Monster combat)
            int16_t dv_gold = static_cast<int16_t>(r.event_rng.next_int(61, 100));
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_STAT_TRADE, -8, 0, dv_gold, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            add_opt(1, {1, EVFX_EVENT_COMBAT, rest_heal, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 1, 0});
            break;
        }
        case 3: { // JungleMazeAdventure (sts2.dll: Solo = -18 HP & +135..165g vs Join Forces = +35..65g)
            int16_t g_solo = static_cast<int16_t>(135 + r.event_rng.next_int(31));
            int16_t g_join = static_cast<int16_t>(35 + r.event_rng.next_int(31));
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_STAT_TRADE, -18, 0, g_solo, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            add_opt(1, {1, EVFX_STAT_TRADE, 0, 0, g_join, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            break;
        }
        case 4: { // LuminousChoir (sts2.dll: 2 options only! (149 - NextInt(0,50))g -> Unknown Relic vs Remove 2 THEN SporeMind)
            int16_t lc_cost = static_cast<int16_t>(149 - r.event_rng.next_int(50));
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_GAIN_RELIC, 0, 0, static_cast<int16_t>(-lc_cost), 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 1, 0});
            add_opt(1, {1, EVFX_REMOVE_SELECT, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::SPORE_MIND, 0, 0, 2, 0});
            break;
        }
        case 5: // MorphicGrove (sts2.dll: Group = Lose ALL gold -> Transform 2 vs Loner = +5 MaxHP)
            r.num_event_opts = 2;
            add_opt(0, {static_cast<uint8_t>(r.gold >= 100 ? 1 : 0), EVFX_TRANSFORM_SEL, 0, 0, static_cast<int16_t>(-r.gold), 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 2, 0});
            add_opt(1, {1, EVFX_STAT_TRADE, 0, 5, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            break;
        case 6: // SapphireSeed (sts2.dll: Eat = +9 HP & Upgrade 1 vs Plant = Enchant Sown 1)
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_UPGRADE_SELECT, 9, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 1, 0});
            add_opt(1, {1, EVFX_ENCHANT_SELECT, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, static_cast<uint8_t>(EnchantId::SOWN), 1, 1, 0});
            break;
        case 7: { // SunkenStatue (Overgrowth & Underdocks, sts2.dll: Dive = -7 HP & 111 + [-10..10]g vs Grab Sword = SwordOfStone)
            int16_t sg = static_cast<int16_t>(111 + r.event_rng.next_int(21) - 10);
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_STAT_TRADE, -7, 0, sg, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            add_opt(1, {1, EVFX_GAIN_RELIC, 0, 0, 0, kCatIdx_SWORD_OF_STONE, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            break;
        }
        case 8: // TabletOfTruth (sts2.dll 5-page escalating event: Decipher -3/-6/-12/-24/-(MaxHP-1) MaxHP vs Smash +20 HP / GiveUp)
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_UPGRADE_RAND2, 0, -3, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 1, 1});
            add_opt(1, {1, EVFX_STAT_TRADE, 20, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            break;
        case 9: // UnrestSite (sts2.dll: Rest = Full Heal + PoorSleep vs Kill = -8 MaxHP + Unknown Relic)
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_STAT_TRADE, full_heal, 0, 0, 0xFFFF, CardId::NONE, CardId::POOR_SLEEP, 0, 0, 0, 0});
            add_opt(1, {1, EVFX_GAIN_RELIC, 0, -8, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 1, 0});
            break;
        case 10: // Wellspring (sts2.dll: Bottle = Gain 1 Potion vs Bathe = Remove 1 THEN Guilty)
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_GAIN_POTION, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 1, 0});
            add_opt(1, {1, EVFX_REMOVE_SELECT, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::GUILTY, 0, 0, 1, 0});
            break;
        case 11: { // WhisperingHollow (sts2.dll: (35 + [-9..9])g -> 2 Potions vs Hug -9 HP -> Transform 1)
            int16_t wh_cost = static_cast<int16_t>(35 + r.event_rng.next_int(19) - 9);
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_GAIN_POTION, 0, 0, static_cast<int16_t>(-wh_cost), 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 2, 0});
            add_opt(1, {1, EVFX_TRANSFORM_SEL, -9, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 1, 0});
            break;
        }
        case 12: { // WoodCarvings (sts2.dll: Bird = Basic->Peck vs Snake = Enchant Slither 1 vs Torus = Basic->ToricToughness)
            bool has_basic = false;
            for (int i = 0; i < r.deck_count; ++i) {
                if (is_card_basic_master(r.deck[i]) && is_card_removable_master(r.deck[i])) { has_basic = true; break; }
            }
            r.num_event_opts = 3;
            add_opt(0, {static_cast<uint8_t>(has_basic ? 1 : 0), EVFX_TRANSFORM_BASIC_TO, 0, 0, 0, 0xFFFF, CardId::PECK, CardId::NONE, 0, 0, 1, 0});
            add_opt(1, {static_cast<uint8_t>(has_enchantable(EnchantId::SLITHER) ? 1 : 0), EVFX_ENCHANT_SELECT, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, static_cast<uint8_t>(EnchantId::SLITHER), 1, 1, 0});
            add_opt(2, {static_cast<uint8_t>(has_basic ? 1 : 0), EVFX_TRANSFORM_BASIC_TO, 0, 0, 0, 0xFFFF, CardId::TORIC_TOUGHNESS, CardId::NONE, 0, 0, 1, 0});
            break;
        }

        // --------------------- UNDERDOCKS (Act 1B, 13..21) ---------------------
        case 13: // AbyssalBaths (sts2.dll multi-page escalating event: Immerse -3 HP & +2 MaxHP -> Linger -4..-12 HP vs Abstain +10 HP / Exit)
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_STAT_TRADE, -3, 2, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 1, 0});
            add_opt(1, {1, EVFX_STAT_TRADE, 10, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            break;
        case 14: // DrowningBeacon (sts2.dll: Climb = -13 MaxHP -> FresnelLens vs Bottle = GlowwaterPotion!)
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_GAIN_RELIC, 0, -13, 0, kCatIdx_FRESNEL_LENS, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            add_opt(1, {1, EVFX_GAIN_POTION, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 1, 3}); // sub_param=3 -> GLOWWATER_POTION
            break;
        case 15: { // EndlessConveyor (sts2.dll multi-page belt: Opt 0 = Grab rolled dish [40g], Opt 1 = Observe Chef [free rand upg] -> page 1+: Leave!)
            r.endless_conveyor_grabs = 0;
            r.endless_conveyor_last_dish = 0;
            uint8_t dish = roll_endless_conveyor_dish(r);
            r.num_event_opts = 2;
            add_opt(0, make_endless_conveyor_grab_opt(r, dish));
            add_opt(1, {1, EVFX_UPGRADE_RAND2, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 1, 0});
            break;
        }
        case 16: // SpiralingWhirlpool (sts2.dll: Drink = Heal 33% MaxHP vs Observe = Enchant Spiral 1)
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_STAT_TRADE, heal_33, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            add_opt(1, {1, EVFX_ENCHANT_SELECT, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, static_cast<uint8_t>(EnchantId::SPIRAL), 1, 1, 0});
            break;
        case 17: { // SunkenTreasury (sts2.dll: Small = 60 + NextInt(16) - 8 vs Large = 333 + NextInt(61) - 30 + Greed)
            int16_t g_sm = static_cast<int16_t>(60 + r.event_rng.next_int(16) - 8);
            int16_t g_lg = static_cast<int16_t>(333 + r.event_rng.next_int(61) - 30);
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_STAT_TRADE, 0, 0, g_sm, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            add_opt(1, {1, EVFX_STAT_TRADE, 0, 0, g_lg, 0xFFFF, CardId::NONE, CardId::GREED, 0, 0, 0, 0});
            break;
        }
        case 18: // DoorsOfLightAndDark (sts2.dll: Light = Upgrade 1 vs Dark = Remove 1)
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_UPGRADE_SELECT, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 1, 0});
            add_opt(1, {1, EVFX_REMOVE_SELECT, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 1, 0});
            break;
        case 19: // TrashHeap (sts2.dll: Dive In = -8 HP -> Forgotten Relic pool only! vs Grab = +100g + Random Forgotten Card!)
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_GAIN_RELIC, -8, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 1, 6}); // sub_param=6 -> kTrashHeapRelicPool
            add_opt(1, {1, EVFX_GAIN_CARD, 0, 0, 100, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 1, EVRC_TRASH_HEAP_CARD});
            break;
        case 20: // WaterloggedScriptorium (sts2.dll: Bloody Ink = +6 MaxHP vs 55g -> Enchant 1 Steady vs 120g -> Enchant 2 Steady)
            r.num_event_opts = 3;
            add_opt(0, {1, EVFX_STAT_TRADE, 0, 6, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            add_opt(1, {1, EVFX_ENCHANT_SELECT, 0, 0, -55, 0xFFFF, CardId::NONE, CardId::NONE, static_cast<uint8_t>(EnchantId::STEADY), 1, 1, 0});
            add_opt(2, {1, EVFX_ENCHANT_SELECT, 0, 0, -120, 0xFFFF, CardId::NONE, CardId::NONE, static_cast<uint8_t>(EnchantId::STEADY), 1, 2, 0});
            break;
        case 21: { // Exact sts2.dll v0.115.0 WuppyInTrouble: HelpImmediately (+Injury + 60HP Wuppy) vs BeCautious (-5% HP + 30HP Wuppy) vs Ignore (1 uniform OOC potion)
            int16_t w_loss = static_cast<int16_t>(-(r.hp / 20));
            r.num_event_opts = 3;
            add_opt(0, {1, EVFX_GAIN_RELIC, 0, 0, 0, kCatIdx_WUPPY, CardId::NONE, CardId::INJURY, 0, 0, 60, 0});
            add_opt(1, {1, EVFX_GAIN_RELIC, w_loss, 0, 0, kCatIdx_WUPPY, CardId::NONE, CardId::NONE, 0, 0, 30, 0});
            add_opt(2, {1, EVFX_GAIN_POTION, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 1, 0});
            break;
        }

        // --------------------- HIVE (Act 2, 22..29) ---------------------
        case 22: { // Amalgamator (sts2.dll: 2 options only! Combine 2 Basic Strikes -> UltimateStrike vs Combine 2 Basic Defends -> UltimateDefend)
            int n_str = 0, n_def = 0;
            const CardId bstr = char_basic_strike(r.character);
            const CardId bdef = char_basic_defend(r.character);
            for (int i = 0; i < r.deck_count; ++i) {
                if (!is_card_removable_master(r.deck[i])) continue;
                if (r.deck[i].id == bstr) n_str++;
                else if (r.deck[i].id == bdef) n_def++;
            }
            r.num_event_opts = 2;
            add_opt(0, {static_cast<uint8_t>(n_str >= 2 ? 1 : 0), EVFX_AMALGAMATE, 0, 0, 0, 0xFFFF, CardId::ULTIMATE_STRIKE, CardId::NONE, 0, 0, 0, 0});
            add_opt(1, {static_cast<uint8_t>(n_def >= 2 ? 1 : 0), EVFX_AMALGAMATE, 0, 0, 0, 0xFFFF, CardId::ULTIMATE_DEFEND, CardId::NONE, 0, 0, 1, 0});
            break;
        }
        case 23: // Bugslayer (sts2.dll: Extermination = Gain Exterminate vs Squash = Gain Squash)
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_GAIN_CARD, 0, 0, 0, 0xFFFF, CardId::EXTERMINATE, CardId::NONE, 0, 0, 0, 0});
            add_opt(1, {1, EVFX_GAIN_CARD, 0, 0, 0, 0xFFFF, CardId::SQUASH, CardId::NONE, 0, 0, 0, 0});
            break;
        case 24: // ColossalFlower (sts2.dll dig steps: 35g vs -5 HP & 75g vs -11 HP & 135g vs -18 HP & PollinousCore event relic)
            r.num_event_opts = 4;
            add_opt(0, {1, EVFX_STAT_TRADE, 0, 0, 35, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            add_opt(1, {1, EVFX_STAT_TRADE, -5, 0, 75, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            add_opt(2, {1, EVFX_STAT_TRADE, -11, 0, 135, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            add_opt(3, {1, EVFX_GAIN_RELIC, -18, 0, 0, kCatIdx_POLLINOUS_CORE, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            break;
        case 25: // FieldOfManSizedHoles (sts2.dll: Resist = Remove 2 + Normality vs Enter = Enchant PerfectFit 1)
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_REMOVE_SELECT, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NORMALITY, 0, 0, 2, 0});
            add_opt(1, {1, EVFX_ENCHANT_SELECT, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, static_cast<uint8_t>(EnchantId::PERFECT_FIT), 1, 1, 0});
            break;
        case 26: // InfestedAutomaton (sts2.dll: Study = Random Power vs Touch Core = Random 0-cost Ironclad card — rolled AFTER choice!)
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_GAIN_CARD, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, EVRC_IC_POWER});
            add_opt(1, {1, EVFX_GAIN_CARD, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, EVRC_IC_ZERO_COST});
            break;
        case 27: { // LostWisp (sts2.dll: Claim = LostWisp relic [Power -> 8 AoE] + Decay vs Search = 60 + [-15..15]g)
            int16_t lw_gold = static_cast<int16_t>(60 + r.event_rng.next_int(31) - 15);
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_GAIN_RELIC, 0, 0, 0, kCatIdx_LOST_WISP, CardId::NONE, CardId::DECAY, 0, 0, 0, 0});
            add_opt(1, {1, EVFX_STAT_TRADE, 0, 0, lw_gold, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            break;
        }
        case 28: // SpiritGrafter (sts2.dll: Let It In = +25 HP + Metamorphosis vs Rejection = -10 HP & Upgrade 1)
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_GAIN_CARD, 25, 0, 0, 0xFFFF, CardId::METAMORPHOSIS, CardId::NONE, 0, 0, 0, 0});
            add_opt(1, {1, EVFX_UPGRADE_SELECT, -10, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 1, 0});
            break;
        case 29: // ZenWeaver (sts2.dll: 3 options only! 25g -> Enlightenment vs 125g -> Remove 1 vs 250g -> Remove 2)
            r.num_event_opts = 3;
            add_opt(0, {1, EVFX_GAIN_CARD, 0, 0, -25, 0xFFFF, CardId::ENLIGHTENMENT, CardId::NONE, 0, 0, 0, 0});
            add_opt(1, {1, EVFX_REMOVE_SELECT, 0, 0, -125, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 1, 0});
            add_opt(2, {1, EVFX_REMOVE_SELECT, 0, 0, -250, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 2, 0});
            break;

        // --------------------- GLORY (Act 3, 30..35) ---------------------
        case 30: // GraveOfTheForgotten (sts2.dll: Confront = SoulsPower + Decay vs Accept = ForgottenSoul relic)
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_ENCHANT_SELECT, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::DECAY, static_cast<uint8_t>(EnchantId::SOULS_POWER), 1, 1, 0});
            add_opt(1, {1, EVFX_GAIN_RELIC, 0, 0, 0, kCatIdx_FORGOTTEN_SOUL, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            break;
        case 31: // Reflections (sts2.dll: Touch Mirror = Downgrade 2 random + Upgrade 4 random vs Shatter = Duplicate deck + BadLuck)
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_REFLECTIONS, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            add_opt(1, {1, EVFX_REFLECTIONS, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::BAD_LUCK, 0, 0, 1, 0});
            break;
        case 32: // RoundTeaParty (sts2.dll: Enjoy Tea = Full Heal + RoyalPoison vs Pick Fight = -11 HP & Unknown Random Relic)
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_GAIN_RELIC, full_heal, 0, 0, kCatIdx_ROYAL_POISON, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            add_opt(1, {1, EVFX_GAIN_RELIC, -11, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 1, 0});
            break;
        case 33: // ShrineOfTheWarlord (sts2.dll: MightyWeapon vs MightyShield vs MightyWings + Clumsy)
            r.num_event_opts = 3;
            add_opt(0, {1, EVFX_GAIN_CARD, 0, 0, 0, 0xFFFF, CardId::MIGHTY_WEAPON, CardId::NONE, 0, 0, 0, 0});
            add_opt(1, {1, EVFX_GAIN_CARD, 0, 0, 0, 0xFFFF, CardId::MIGHTY_SHIELD, CardId::NONE, 0, 0, 0, 0});
            add_opt(2, {1, EVFX_GAIN_RELIC, 0, 0, 0, kCatIdx_MIGHTY_WINGS, CardId::NONE, CardId::CLUMSY, 0, 0, 0, 0});
            break;
        case 34: { // TinkerTime (sts2.dll: 2-step interactive MadScience craft: Step 1 pick 1 of 2 card types, Step 2 pick 1 of 2 riders!)
            uint8_t types[3] = {1, 2, 3}; // 1=Attack, 2=Skill, 3=Power
            r.event_rng.unstable_shuffle(types, 3);
            r.num_event_opts = 2;
            r.event_page_step = 0;
            add_opt(0, {1, EVFX_TINKER_STEP, 0, 0, 0, 0xFFFF, CardId::MAD_SCIENCE, CardId::NONE, 0, 0, types[0], 0});
            add_opt(1, {1, EVFX_TINKER_STEP, 0, 0, 0, 0xFFFF, CardId::MAD_SCIENCE, CardId::NONE, 0, 0, types[1], 0});
            break;
        }
        case 35: { // Trial (sts2.dll: 1 of 3 defendants: Merchant [2 Relics+Regret vs Upg2+Shame], Noble [300g+Regret vs Heal 10], Nondescript [2 Default Rewards+Doubt vs Transform2+Doubt])
            int def = r.event_rng.next_int(3);
            r.num_event_opts = 2;
            if (def == 0) {
                add_opt(0, {1, EVFX_GAIN_RELIC, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::REGRET, 0, 0, 2, 0});
                add_opt(1, {1, EVFX_UPGRADE_SELECT, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::SHAME, 0, 0, 2, 0});
            } else if (def == 1) {
                add_opt(0, {1, EVFX_STAT_TRADE, 0, 0, 300, 0xFFFF, CardId::NONE, CardId::REGRET, 0, 0, 0, 0});
                add_opt(1, {1, EVFX_STAT_TRADE, 10, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            } else {
                add_opt(0, {1, EVFX_GAIN_CARD, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::DOUBT, 0, 0, 2, EVRC_CARD_REWARD});
                add_opt(1, {1, EVFX_TRANSFORM_SEL, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::DOUBT, 0, 0, 2, 0});
            }
            break;
        }

        // --------------------- SHARED EVENTS (Exact sts2.dll IsAllowed-gated, 36..48) ---------------------
        case 36: // BrainLeech (sts2.dll: Share Knowledge = default-odds Ironclad choice vs Rip = -5 HP & Colorless Card Reward)
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_GAIN_CARD, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 1, EVRC_CARD_REWARD_4});
            add_opt(1, {1, EVFX_GAIN_CARD, -5, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 1, EVRC_COLORLESS_REWARD});
            break;
        case 37: // DollRoom (Act 2 only; sts2.dll 2-page event: Random [0 HP -> 1 random Doll] vs TakeSomeTime [-5 HP -> choose 1 of 2] vs Examine [-15 HP -> choose 1 of 3])
            r.num_event_opts = 3;
            add_opt(0, {1, EVFX_GAIN_RELIC, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 1, 7});  // sub_param=7 -> random Doll relic
            add_opt(1, {1, EVFX_STAT_TRADE, -5, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 2, 3}); // sub_param=3 -> open 2-Doll page
            add_opt(2, {1, EVFX_STAT_TRADE, -15, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 3, 3});// sub_param=3 -> open 3-Doll page
            break;
        case 38: { // MuseumOfTorture (Act 2 only; sts2.dll: Take [ObsidianVice/Thumbscrew/TormentousCollar] + Random Curse [sub_param=12, NOT revealed as Injury!] vs Break Out = -10 MaxHP)
            static constexpr uint16_t kMuseumRelics[3] = {
                kCatIdx_OBSIDIAN_VICE, kCatIdx_THUMBSCREW, kCatIdx_TORMENTOUS_COLLAR
            };
            uint16_t offered_m = kMuseumRelics[r.event_rng.next_int(3)];
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_GAIN_RELIC, 0, 0, 0, offered_m, CardId::NONE, CardId::NONE, 0, 0, 1, 12});
            add_opt(1, {1, EVFX_STAT_TRADE, 0, -10, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            break;
        }
        case 39: { // RanwidTheElder (Act 2-3 & Gold>=100 & Potion & Tradable Relic; sts2.dll: pre-rolls visible Potion & Tradable Relic!)
            uint16_t trad_cats[MAX_RUN_RELICS];
            int nt = 0;
            for (int i = 0; i < r.num_relics && nt < MAX_RUN_RELICS; ++i) {
                for (uint16_t k = 0; k < kNumAllRelicCatalog; ++k) {
                    if (get_catalog_relic_id(k) == r.relic_ids[i]) {
                        if (is_relic_tradable_run(r, k)) trad_cats[nt++] = k;
                        break;
                    }
                }
            }
            if (nt > 0) r.event_give_relic_cat[2] = trad_cats[r.event_rng.next_int(nt)];
            int held_pots[MAX_POTIONS], nhp = 0;
            for (int i = 0; i < r.potion_slots && i < MAX_POTIONS; ++i) {
                if (r.potions[i] != PotionId::NONE) held_pots[nhp++] = i;
            }
            if (nhp > 0) r.event_give_pot_slot = static_cast<uint8_t>(held_pots[r.event_rng.next_int(nhp)]);
            r.num_event_opts = 3;
            add_opt(0, {1, EVFX_GAIN_RELIC, 0, 0, -100, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 1, 0});
            add_opt(1, {static_cast<uint8_t>(nhp > 0 ? 1 : 0), EVFX_LIFT_POTION, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 1, 0});
            add_opt(2, {static_cast<uint8_t>(nt > 0 ? 1 : 0), EVFX_GAIN_RELIC, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 2, 0});
            break;
        }
        case 40: // RoomFullOfCheese (Act 1-2; sts2.dll: Search = -14 HP -> ChosenCheese [+1 MaxHP/combat] vs Gorge = 2x Common Card Rewards)
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_GAIN_RELIC, -14, 0, 0, kCatIdx_CHOSEN_CHEESE, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            add_opt(1, {1, EVFX_GAIN_CARD, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 2, EVRC_COMMON_REWARD});
            break;
        case 41: { // SelfHelpBook (sts2.dll: Read Back = Sharp 2 on Attack vs Passage = Nimble 2 on Block Skill vs Entire = Swift 2 on Power!)
            bool has_atk = false, has_skl = false, has_pwr = false;
            for (int i = 0; i < r.deck_count; ++i) {
                if (is_card_enchantable_with(r.deck[i], EnchantId::SHARP)) has_atk = true;
                if (get_master_card_type(r.deck[i]) == CT_SKILL && is_card_enchantable_with(r.deck[i], EnchantId::NIMBLE)) has_skl = true;
                if (get_master_card_type(r.deck[i]) == CT_POWER && is_card_enchantable_with(r.deck[i], EnchantId::SWIFT)) has_pwr = true;
            }
            if (!has_atk && !has_skl && !has_pwr) {
                r.num_event_opts = 1;
                add_opt(0, {1, EVFX_LEAVE, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            } else {
                r.num_event_opts = 3;
                add_opt(0, {static_cast<uint8_t>(has_atk ? 1 : 0), EVFX_ENCHANT_SELECT, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, static_cast<uint8_t>(EnchantId::SHARP), 2, 1, 0});
                add_opt(1, {static_cast<uint8_t>(has_skl ? 1 : 0), EVFX_ENCHANT_SELECT, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, static_cast<uint8_t>(EnchantId::NIMBLE), 2, 1, 0});
                add_opt(2, {static_cast<uint8_t>(has_pwr ? 1 : 0), EVFX_ENCHANT_SELECT, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, static_cast<uint8_t>(EnchantId::SWIFT), 2, 1, 0});
            }
            break;
        }
        case 42: { // SlipperyBridge (sts2.dll multi-page: Overcome removes specific random non-basic card vs HoldOn -3,-4,... HP rerolls!)
            int cands[MAX_MASTER_DECK];
            int nc = 0;
            for (int i = 0; i < r.deck_count; ++i) {
                if (is_card_removable_master(r.deck[i]) && !is_card_basic_master(r.deck[i])) cands[nc++] = i;
            }
            if (nc == 0) {
                for (int i = 0; i < r.deck_count; ++i) if (is_card_removable_master(r.deck[i])) cands[nc++] = i;
            }
            if (nc == 0) {
                r.num_event_opts = 1;
                add_opt(0, {1, EVFX_LEAVE, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            } else {
                int pick = cands[r.event_rng.next_int(nc)];
                r.num_event_opts = 2;
                add_opt(0, {1, EVFX_STAT_TRADE, 0, 0, 0, 0xFFFF, r.deck[pick].id, CardId::NONE, 0, 0, static_cast<uint8_t>(pick), 2});
                add_opt(1, {1, EVFX_STAT_TRADE, -3, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 1, 2});
            }
            break;
        }
        case 43: { // StoneOfAllTime (sts2.dll: pre-rolls visible sacrificed Potion! Lift = Discard Potion -> +10 MaxHP vs Push = -6 HP & Enchant Vigorous 8)
            int held_pots[MAX_POTIONS], nhp = 0;
            for (int i = 0; i < r.potion_slots && i < MAX_POTIONS; ++i) {
                if (r.potions[i] != PotionId::NONE) held_pots[nhp++] = i;
            }
            if (nhp > 0) r.event_give_pot_slot = static_cast<uint8_t>(held_pots[r.event_rng.next_int(nhp)]);
            r.num_event_opts = 2;
            add_opt(0, {static_cast<uint8_t>(nhp > 0 ? 1 : 0), EVFX_LIFT_POTION, 0, 10, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            add_opt(1, {static_cast<uint8_t>(has_enchantable(EnchantId::VIGOROUS) ? 1 : 0), EVFX_ENCHANT_SELECT, -6, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, static_cast<uint8_t>(EnchantId::VIGOROUS), 8, 1, 0});
            break;
        }
        case 44: // Symbiote (sts2.dll: Approach = Enchant Corrupted 1 vs Kill With Fire = Transform 1)
            r.num_event_opts = 2;
            add_opt(0, {static_cast<uint8_t>(has_enchantable(EnchantId::CORRUPTED) ? 1 : 0), EVFX_ENCHANT_SELECT, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, static_cast<uint8_t>(EnchantId::CORRUPTED), 1, 1, 0});
            add_opt(1, {1, EVFX_TRANSFORM_SEL, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 1, 0});
            break;
        case 45: // TeaMaster (Act 1-2 & Gold>=150; sts2.dll: 50g -> BoneTea [1 combat upg hand] vs 150g -> EmberTea [5 combats +2 STR] vs TeaOfDiscourtesy [free, +2 Dazed next combat])
            r.num_event_opts = 3;
            add_opt(0, {1, EVFX_GAIN_RELIC, 0, 0, -50, kCatIdx_BONE_TEA, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            add_opt(1, {1, EVFX_GAIN_RELIC, 0, 0, -150, kCatIdx_EMBER_TEA, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            add_opt(2, {1, EVFX_STAT_TRADE, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 1, 4}); // sub_param=4 -> TeaOfDiscourtesy (+2 Dazed next combat)
            break;
        case 46: // TheLegendsWereTrue (sts2.dll: Nab the Map = SpoilsMap Quest [+600g Act 2 Treasure] vs Slowly Find Exit = -8 HP & Potion!)
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_GAIN_CARD, 0, 0, 0, 0xFFFF, CardId::SPOILS_MAP, CardId::NONE, 0, 0, 0, 0});
            add_opt(1, {1, EVFX_GAIN_POTION, -8, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 1, 0});
            break;
        case 47: { // ThisOrThat (sts2.dll: Plain = -6 HP & +41..68g vs Ornate = Unknown Relic + Clumsy)
            int16_t tt_gold = static_cast<int16_t>(41 + r.event_rng.next_int(28));
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_STAT_TRADE, -6, 0, tt_gold, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            add_opt(1, {1, EVFX_GAIN_RELIC, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::CLUMSY, 0, 0, 1, 0});
            break;
        }
        case 48: { // WelcomeToWongos (sts2.dll: 100g Common vs 200g specific Rare vs 300g WongosMysteryTicket [5 combats->3 Relics] vs Leave [downgrade 1]!)
            uint16_t feat_rare = roll_relic_from_bag(r, r.event_rng, 4, true);
            r.num_event_opts = 4;
            add_opt(0, {1, EVFX_GAIN_RELIC, 0, 0, -100, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 1, 2});
            add_opt(1, {1, EVFX_GAIN_RELIC, 0, 0, -200, feat_rare, CardId::NONE, CardId::NONE, 0, 0, 1, 4});
            add_opt(2, {1, EVFX_STAT_TRADE, 0, 0, -300, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 3, 7}); // sub_param=7 -> WongosMysteryTicket
            add_opt(3, {1, EVFX_STAT_TRADE, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 1, 5});    // sub_param=5 -> downgrade 1 random upgraded card
            break;
        }
        case 49: { // RelicTrader (sts2.dll Act 2-3, >=5 tradable relics: pick 1 of up to 3 relic swaps)
            uint16_t owned_cats[MAX_RUN_RELICS];
            int no = 0;
            for (int i = 0; i < r.num_relics && no < MAX_RUN_RELICS; ++i) {
                for (uint16_t k = 0; k < kNumAllRelicCatalog; ++k) {
                    if (get_catalog_relic_id(k) == r.relic_ids[i]) {
                        if (is_relic_tradable_run(r, k)) owned_cats[no++] = k;
                        break;
                    }
                }
            }
            r.event_rng.unstable_shuffle(owned_cats, no);
            int nt = std::min(3, no);
            if (nt == 0) {
                r.num_event_opts = 1;
                add_opt(0, {1, EVFX_LEAVE, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            } else {
                r.num_event_opts = static_cast<uint8_t>(nt);
                uint16_t new_cats[3] = {0xFFFF, 0xFFFF, 0xFFFF};
                for (int k = 0; k < nt; ++k) {
                    uint16_t nc = roll_relic_from_bag(r, r.event_rng, 0);
                    for (int t = 0; t < 8 && nc != 0xFFFF; ++t) {
                        bool dup = false;
                        for (int j = 0; j < k; ++j) if (new_cats[j] == nc) { dup = true; break; }
                        if (!dup) break;
                        nc = roll_relic_from_bag(r, r.event_rng, 0);
                    }
                    new_cats[k] = nc;
                    r.event_give_relic_cat[k] = owned_cats[k];
                    add_opt(k, {1, EVFX_GAIN_RELIC, 0, 0, 0, nc, CardId::NONE, CardId::NONE, 0, 0, 1, 0});
                }
            }
            break;
        }
        case 50: // HungryForMushrooms (Act 3 Glory, sts2.dll: BigMushroom [+20 MaxHP,-2 T1 draw] vs FragrantMushroom [-15 HP, upg 2])
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_GAIN_RELIC, 0, 0, 0, kCatIdx_BIG_MUSHROOM, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            add_opt(1, {1, EVFX_GAIN_RELIC, 0, 0, 0, kCatIdx_FRAGRANT_MUSHROOM, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            break;
        case 51: // PotionCourier (Shared Act 2-3, sts2.dll: Grab Potions [3x FoulPotion] vs Ransack [1 Uncommon Potion])
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_GAIN_POTION, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 3, 1}); // sub_param=1 -> FOUL_POTION
            add_opt(1, {1, EVFX_GAIN_POTION, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 1, 2}); // sub_param=2 -> Uncommon potion
            break;
        case 52: // PunchOff (Underdocks floor>=6, sts2.dll: Nab = Random Relic + Injury vs Fight = Elite-tier combat for relic)
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_GAIN_RELIC, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::INJURY, 0, 0, 1, 0});
            add_opt(1, {1, EVFX_EVENT_COMBAT, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 2, 0});
            break;
        case 53: // WaterfallOfObviousSecrets (Underdocks, sts2.dll: Be Nice [DingyDagger] vs Beat Up [Relic+2xGuilty] vs Negotiate [-70g 1 random Rare])
            r.num_event_opts = 3;
            add_opt(0, {1, EVFX_GAIN_CARD, 0, 0, 0, 0xFFFF, CardId::DINGY_DAGGER, CardId::NONE, 0, 0, 0, 0});
            add_opt(1, {1, EVFX_GAIN_RELIC, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::GUILTY, 0, 0, 1, 0});
            add_opt(2, {1, EVFX_GAIN_CARD, 0, 0, -70, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 1, EVRC_RARE_REWARD});
            break;
        case 54: { // TheFutureOfPotions (Shared Act 1-3, >=2 potions: discard 1 of up to 3 potions -> upgraded 3-card reward of matching rarity & rolled type!)
            int cnt = 0;
            for (int i = 0; i < r.potion_slots && i < MAX_POTIONS && cnt < 3; ++i) {
                if (r.potions[i] == PotionId::NONE) continue;
                uint8_t rar = get_potion_rarity_code(r.potions[i]);
                uint8_t ctype = (rar == 2)
                    ? static_cast<uint8_t>(r.event_rng.next_int(2) == 0 ? CT_ATTACK : CT_SKILL)
                    : static_cast<uint8_t>(1 + r.event_rng.next_int(3)); // CT_ATTACK=1, CT_SKILL=2, CT_POWER=3
                r.future_pot_slot[cnt] = static_cast<uint8_t>(i);
                r.future_pot_rar[cnt] = rar;
                r.future_pot_type[cnt] = ctype;
                add_opt(cnt, {1, EVFX_GAIN_CARD, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, rar, ctype});
                cnt++;
            }
            if (cnt == 0) {
                r.num_event_opts = 1;
                add_opt(0, {1, EVFX_LEAVE, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            } else {
                r.num_event_opts = static_cast<uint8_t>(cnt);
            }
            break;
        }
        case 55: // BattlewornDummy (Act 3 Glory: 3-turn DPS check: 75 HP->Potion, 150 HP->Upg 2, 300 HP->Relic)
            r.num_event_opts = 3;
            add_opt(0, {1, EVFX_EVENT_COMBAT, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 3, 0});
            add_opt(1, {1, EVFX_EVENT_COMBAT, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 4, 0});
            add_opt(2, {1, EVFX_EVENT_COMBAT, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 5, 0});
            break;
        case 56: { // CrystalSphere (Shared Act 2-3, Gold>=100: -(51..99)g -> 3 divinations vs Debt -> 6 divinations!)
            int16_t cs_cost = static_cast<int16_t>(50 + r.event_rng.next_int(1, 50));
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_STAT_TRADE, 0, 0, static_cast<int16_t>(-cs_cost), 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 3, 8});
            add_opt(1, {1, EVFX_STAT_TRADE, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::DEBT, 0, 0, 6, 8});
            break;
        }
        case 57: { // Exact sts2.dll FakeMerchant (Shared Act 2-3): ALWAYS open Fake Shop first so all 6 Fake Relics are visible;
            // if holding FoulPotion, model can inspect/buy relics AND throw FoulPotion mid-shop via ACT_EXT_FAKE_MERCHANT_FIGHT!
            uint16_t fake_pool[9] = {
                kCatIdx_FAKE_ANCHOR, kCatIdx_FAKE_BLOOD_VIAL, kCatIdx_FAKE_HAPPY_FLOWER,
                kCatIdx_FAKE_LEES_WAFFLE, kCatIdx_FAKE_MANGO, kCatIdx_FAKE_ORICHALCUM,
                kCatIdx_FAKE_SNECKO_EYE, kCatIdx_FAKE_STRIKE_DUMMY, kCatIdx_FAKE_VENERABLE_TEA_SET
            };
            r.event_rng.unstable_shuffle(fake_pool, 9);
            for (int i = 0; i < 6; ++i) {
                r.fake_shop_cats[i] = fake_pool[i];
                float jitter = 0.85f + r.shop_rng.next_float() * 0.30f;
                r.fake_shop_prices[i] = static_cast<int16_t>(std::lround(50.0 * static_cast<double>(jitter)));
                r.fake_shop_sold[i] = 0;
            }
            r.in_fake_shop = 1;
            r.phase = PHASE_SHOP;
            return;
        }
        case 58: // TheLanternKey (Act 2 Hive: Return Key +100g vs Fight MysteriousKnight -> LanternKey Quest card)
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_STAT_TRADE, 0, 0, 100, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            add_opt(1, {1, EVFX_EVENT_COMBAT, 0, 0, 0, 0xFFFF, CardId::LANTERN_KEY, CardId::NONE, 0, 0, 7, 0});
            break;
        case 59: // WarHistorianRepy (Act 3 priority when holding LanternKey: Unlock Cage [HistoryCourse] vs Unlock Chest [2 Potions + 2 Relics])
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_GAIN_RELIC, 0, 0, 0, kCatIdx_HISTORY_COURSE, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            add_opt(1, {1, EVFX_STAT_TRADE, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 2, 10});
            break;
        case 60: { // ThermaeNonupeipe (Act 3 Glory, Gold>175, HP<=75%, !Nonupeipe: -88g BathTowel / -AllGold BathRobes / -31HP+3xGuilty Nonupeipe relic)
            uint16_t drink_cands[16];
            int nd = 0;
            for (int i = 0; i < kNum_kNonupeipePool; ++i) {
                uint16_t cat = kNonupeipePool[i];
                if (cat < kNumRelicCatalog && kRelicCatalog[cat].id != RelicId::LOOMING_FRUIT) drink_cands[nd++] = cat;
            }
            // Exact sts2.dll ThermaeNonupeipe.cs: all 9 non-LoomingFruit Nonupeipe relics (including BeautifulBracelet!)
            drink_cands[nd++] = kCatIdx_BEAUTIFUL_BRACELET;
            uint16_t drink_cat = (nd > 0) ? drink_cands[r.event_rng.next_int(nd)] : kCatIdx_BATH_TOWEL;
            r.num_event_opts = 3;
            add_opt(0, {1, EVFX_GAIN_RELIC, 0, 0, -88, kCatIdx_BATH_TOWEL, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            add_opt(1, {1, EVFX_GAIN_RELIC, 0, 0, static_cast<int16_t>(-r.gold), kCatIdx_BATH_ROBES, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            add_opt(2, {1, EVFX_GAIN_RELIC, -31, 0, 0, drink_cat, CardId::NONE, CardId::GUILTY, 0, 0, 0, 0});
            break;
        }
        case 62: { // Exact sts2.dll v0.115.0 ColorfulPhilosophers (Act 2 Hive! Dedicated ID 62 avoids ScrollBoxes=61 collision):
            // Filter out Owner's own character from CardPoolColorOrder (6 chars -> 5 other chars), randomly remove 2 preserving order -> 3 other-class pools!
            // Choosing a pool grants 3 CardRewards (3 Common + 3 Uncommon + 3 Rare, NoRarityModification|NoCardPoolModifications).
            uint8_t others[5];
            int no = 0;
            for (uint8_t ch = 0; ch < 6; ++ch) {
                if (ch != r.character) others[no++] = ch;
            }
            while (no > 3) {
                int drop = r.event_rng.next_int(no);
                for (int k = drop + 1; k < no; ++k) others[k - 1] = others[k];
                no--;
            }
            r.num_event_opts = static_cast<uint8_t>(no);
            for (int i = 0; i < no; ++i) {
                add_opt(i, {1, EVFX_STAT_TRADE, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, others[i], 11});
            }
            break;
        }
        default: // Fallback: ThisOrThat (allowed all acts)
            r.num_event_opts = 2;
            add_opt(0, {1, EVFX_STAT_TRADE, -6, 0, 54, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0});
            add_opt(1, {1, EVFX_GAIN_RELIC, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::CLUMSY, 0, 0, 1, 0});
            break;
    }
    r.phase = PHASE_EVENT;
}

// ============================================================================
// Combat Launcher & Post-Combat Settlement (100% shared CombatState!)
// ============================================================================

inline int pick_act_encounter(RunState& r, uint8_t room_kind /*0=Monster, 1=Elite, 2=Boss*/) noexcept {
    const BiomeEncounterPool& bp = kBiomeEncounters[r.biome];
    if (room_kind == 2) {
        return static_cast<int>(bp.boss[r.act_boss_idx[r.boss_stage] % bp.num_boss]);
    }
    if (room_kind == 1) {
        uint8_t cands[4];
        int nc = 0;
        for (int i = 0; i < bp.num_elite; ++i) {
            if ((r.seen_elite_mask & (1u << i)) == 0) cands[nc++] = bp.elite[i];
        }
        if (nc == 0) {
            r.seen_elite_mask = 0;
            for (int i = 0; i < bp.num_elite; ++i) cands[nc++] = bp.elite[i];
        }
        int pick = r.encounter_rng.next_int(nc);
        uint8_t enc = cands[pick];
        for (int i = 0; i < bp.num_elite; ++i) if (bp.elite[i] == enc) r.seen_elite_mask |= static_cast<uint8_t>(1u << i);
        return static_cast<int>(enc);
    }
    // Monster room: weak vs normal
    const ActMapSpec& spec = kActMapSpecs[r.biome];
    if (r.weak_enc_used < spec.weak_encounters) {
        r.weak_enc_used++;
        uint8_t cands[6];
        int nc = 0;
        for (int i = 0; i < bp.num_weak; ++i) {
            if ((r.seen_weak_mask & (1u << i)) == 0 && bp.weak[i] != r.last_monster_enc) cands[nc++] = bp.weak[i];
        }
        if (nc == 0) {
            r.seen_weak_mask = 0;
            for (int i = 0; i < bp.num_weak; ++i) cands[nc++] = bp.weak[i];
        }
        uint8_t enc = cands[r.encounter_rng.next_int(nc)];
        for (int i = 0; i < bp.num_weak; ++i) if (bp.weak[i] == enc) r.seen_weak_mask |= static_cast<uint16_t>(1u << i);
        r.last_monster_enc = enc;
        return static_cast<int>(enc);
    }
    uint8_t cands[16];
    int nc = 0;
    for (int i = 0; i < bp.num_normal; ++i) {
        if ((r.seen_normal_mask & (1u << i)) == 0 && bp.normal[i] != r.last_monster_enc) cands[nc++] = bp.normal[i];
    }
    if (nc == 0) {
        r.seen_normal_mask = 0;
        for (int i = 0; i < bp.num_normal; ++i) cands[nc++] = bp.normal[i];
    }
    uint8_t enc = cands[r.encounter_rng.next_int(nc)];
    for (int i = 0; i < bp.num_normal; ++i) if (bp.normal[i] == enc) r.seen_normal_mask |= static_cast<uint16_t>(1u << i);
    r.last_monster_enc = enc;
    return static_cast<int>(enc);
}

inline void start_run_combat(RunState& r, int enc_idx, uint8_t room_kind /*0=Monster,1=Elite,2=Boss*/, uint8_t event_combat_mode = 0 /*1=DenseVeg 4xWriggler, 2=PunchOff 2xPunchConstruct*/) noexcept {
    int32_t cids[MAX_MASTER_DECK];
    uint8_t cupgs[MAX_MASTER_DECK];
    uint16_t cenchs[MAX_MASTER_DECK];
    int16_t cmiscs[MAX_MASTER_DECK];
    for (int i = 0; i < r.deck_count; ++i) {
        cids[i] = static_cast<int32_t>(r.deck[i].id);
        cupgs[i] = r.deck[i].upgraded;
        if (r.deck[i].enchant_id != 0) {
            cenchs[i] = static_cast<uint16_t>((static_cast<uint16_t>(r.deck[i].enchant_id & 0x1Fu) << 8) | r.deck[i].enchant_amt);
        } else {
            cenchs[i] = 0;
        }
        cmiscs[i] = r.deck[i].misc;
    }
    uint16_t init_rf = 0;
    if (room_kind == 1) init_rf |= RRF_IS_ELITE_ROOM;
    if (room_kind == 2) init_rf |= RRF_IS_BOSS_ROOM;
    if (r.tea_set_ready) { init_rf |= RRF_TEA_SET_RDY; r.tea_set_ready = 0; }
    if (r.has_lizard_tail_used) init_rf |= RRF_LIZARD_TAIL_USD;
    const uint8_t seal_charges = static_cast<uint8_t>(std::min<int32_t>(255, std::max<int32_t>(0, r.gold) / 3));
    if (seal_charges > 0) init_rf |= RRF_SEAL_HAS_GOLD;
    if ((r.combat_relic_hi & RF2_PUMPKIN_CANDLE) && r.pumpkin_candle_left > 0) init_rf |= RRF_PUMPKIN_LIT;
    if (r.combat_relic_hi & RF2_BREAD) init_rf |= RRF_BREAD_ACTIVE;

    // Exact sts2.dll BathRobes (BeforeCombatStart): once, full heal before first Boss combat!
    if (room_kind == 2 && !r.bath_robes_used && run_has_catalog_relic(r, kCatIdx_BATH_ROBES)) {
        r.bath_robes_used = 1;
        run_heal(r, std::max<int32_t>(0, static_cast<int32_t>(r.max_hp) - static_cast<int32_t>(r.hp)));
    }

    uint64_t cseed = r.combat_seed_rng.next_ulong();
    init_custom_deck_combat_ex(
        r.combat, cseed, enc_idx,
        r.hp, r.max_hp, r.base_max_energy,
        cids, cupgs, static_cast<int32_t>(r.deck_count),
        r.combat_relic_lo, r.combat_relic_hi, init_rf, r.potions_held,
        cenchs, r.ascension, cmiscs, /*auto_begin_turn=*/false);
    r.combat.event_combat_mode = event_combat_mode;
    r.combat.player_gold = r.gold;
    r.combat.stolen_deck_slot = 0xFF;
    r.combat.stolen_card_escaped = 0;
    r.combat.stolen_gold_lost = 0;
    r.combat.fur_coat_active = 0;

    if (event_combat_mode == 1) {
        // Exact sts2.dll DenseVegetationEventEncounter: 4 unstunned Wrigglers (slots 0..3)!
        r.combat.num_enemies = 0;
        for (uint8_t k = 0; k < 4; ++k) {
            spawn_exact_enemy(r.combat, MonsterId::WRIGGLER, k, -1, -1, false, false, false);
        }
        int16_t tot_ehp = 0;
        for (int i = 0; i < r.combat.num_enemies; ++i) tot_ehp = static_cast<int16_t>(std::min<int32_t>(30000, tot_ehp + r.combat.enemies[i].max_hp));
        r.combat.enemy_total_max_hp = tot_ehp;
    } else if (event_combat_mode == 2) {
        // Exact sts2.dll PunchOffEventEncounter: 2 PunchConstructs w/ StartingHpReduction NextInt(2,10), slot 0 StartsWithFastPunch!
        r.combat.num_enemies = 0;
        for (uint8_t k = 0; k < 2; ++k) {
            int ei = spawn_exact_enemy(r.combat, MonsterId::PUNCH_CONSTRUCT, (k == 0) ? 10 : 1, -1, -1, false, false, false);
            if (ei >= 0) {
                int red = r.combat.combat_rng.next_int(2, 10);
                r.combat.enemies[ei].hp = static_cast<int16_t>(std::max<int>(1, r.combat.enemies[ei].hp - red));
            }
        }
        int16_t tot_ehp = 0;
        for (int i = 0; i < r.combat.num_enemies; ++i) tot_ehp = static_cast<int16_t>(std::min<int32_t>(30000, tot_ehp + r.combat.enemies[i].max_hp));
        r.combat.enemy_total_max_hp = tot_ehp;
    } else if (event_combat_mode >= 3 && event_combat_mode <= 7) {
        r.combat.num_enemies = 0;
        MonsterId ev_mid = MonsterId::BATTLE_FRIEND_V1;
        if (event_combat_mode == 4) ev_mid = MonsterId::BATTLE_FRIEND_V2;
        else if (event_combat_mode == 5) ev_mid = MonsterId::BATTLE_FRIEND_V3;
        else if (event_combat_mode == 6) ev_mid = MonsterId::FAKE_MERCHANT_MONSTER;
        else if (event_combat_mode == 7) ev_mid = MonsterId::MYSTERIOUS_KNIGHT;
        spawn_exact_enemy(r.combat, ev_mid, 0, -1, -1, false, false, /*grant_t1_plating_block=*/(event_combat_mode == 7));
        int16_t tot_ehp = 0;
        for (int i = 0; i < r.combat.num_enemies; ++i) tot_ehp = static_cast<int16_t>(std::min<int32_t>(30000, tot_ehp + r.combat.enemies[i].max_hp));
        r.combat.enemy_total_max_hp = tot_ehp;
    }

    // Sync BurningBlood vs BlackBlood, Silent character/relic mask, JossPaper counter, Girya strength, SealOfGold charges,
    // & Potion Belt BEFORE Turn 1 triggers (fixes PetrifiedToad, BeltBuckle, PhialHolster, Girya, Fairy, & Silent T1 relics!)
    r.combat.player.character = r.character;
    r.combat.player.silent_relic_mask = r.silent_relic_mask;
    r.combat.player.fool_relic_mask = r.fool_relic_mask;
    r.combat.player.necro_relic_mask = r.necro_relic_mask;
    r.combat.player.regent_relic_mask = r.regent_relic_mask;
    r.combat.player.galactic_dust_ctr = r.galactic_dust_ctr;
    r.combat.player.defect_relic_mask = r.defect_relic_mask;
    r.combat.player.wuppy_hp = r.wuppy_hp;
    r.combat.player.wuppy_max_hp = r.wuppy_max_hp;
    r.combat.floor_num = r.floor;
    if (r.character == CHAR_FOOL && r.combat.player.arrow_slots_total == 0) {
        r.combat.player.arrow_slots_total = 1;
        r.combat.player.arrow_slots_avail = 1;
    }
    if (r.character == CHAR_DEFECT && r.combat.player.orb_slot_count == 0) {
        r.combat.player.orb_slot_count = 3;
    }
    if (!r.has_burning_blood) {
        r.combat.player.relic_count = 0;
        r.combat.player.relics[0] = RelicId::NONE;
    }
    r.combat.player.joss_paper_ctr = r.joss_paper_ctr;
    r.combat.player.happy_flower_ctr = r.happy_flower_ctr;
    r.combat.player.fake_happy_flower_ctr = r.fake_happy_flower_ctr;
    r.combat.player.fake_tea_set_ready = r.fake_tea_set_ready;
    r.fake_tea_set_ready = 0;
    r.combat.player.nunchaku_ctr = r.nunchaku_ctr;
    r.combat.player.pen_nib_ctr = r.pen_nib_ctr;
    r.combat.player.tuning_fork_ctr = r.tuning_fork_ctr;
    r.combat.player.pendulum_ctr = r.pendulum_ctr;
    r.combat.player.pollinous_core_ctr = r.pollinous_core_ctr;
    r.combat.player.iron_club_ctr = r.iron_club_ctr;
    r.combat.player.seal_gold_charges = seal_charges;
    r.combat.seal_gold_spent = 0;
    if ((r.combat_relic_hi & RF2_GIRYA) && r.girya_lifts > 0) {
        r.combat.player.powers.add(PowerId::STRENGTH_POWER, static_cast<int16_t>(r.girya_lifts));
    }
    // Sync Event Combat Relics (Museum / DollRoom / LostWisp / ForgottenSoul / MightyWings / TeaMaster)
    uint16_t erf = 0;
    if (run_has_catalog_relic(r, kCatIdx_OBSIDIAN_VICE))        erf |= ERF_OBSIDIAN_VICE;
    if (run_has_catalog_relic(r, kCatIdx_THUMBSCREW))           erf |= ERF_THUMBSCREW;
    if (run_has_catalog_relic(r, kCatIdx_TORMENTOUS_COLLAR))    erf |= ERF_TORMENTOUS_COLLAR;
    if (run_has_catalog_relic(r, kCatIdx_DAUGHTER_OF_THE_WIND)) erf |= ERF_DAUGHTER_OF_THE_WIND;
    if (run_has_catalog_relic(r, kCatIdx_MR_STRUGGLES))         erf |= ERF_MR_STRUGGLES;
    if (run_has_catalog_relic(r, kCatIdx_LOST_WISP))            erf |= ERF_LOST_WISP;
    if (run_has_catalog_relic(r, kCatIdx_FORGOTTEN_SOUL))       erf |= ERF_FORGOTTEN_SOUL;
    if (run_has_catalog_relic(r, kCatIdx_MIGHTY_WINGS))         erf |= ERF_MIGHTY_WINGS;
    if (r.bone_tea_left > 0)                                    erf |= ERF_BONE_TEA_ACTIVE;
    if (r.ember_tea_left > 0)                                   erf |= ERF_EMBER_TEA_ACTIVE;
    if (r.tea_discourtesy_left > 0)                             erf |= ERF_TEA_DISCOURTESY;
    if (run_has_catalog_relic(r, kCatIdx_FAKE_ANCHOR))          erf |= ERF_FAKE_ANCHOR;
    if (run_has_catalog_relic(r, kCatIdx_FAKE_BLOOD_VIAL))      erf |= ERF_FAKE_BLOOD_VIAL;
    if (run_has_catalog_relic(r, kCatIdx_FAKE_ORICHALCUM))      erf |= ERF_FAKE_ORICHALCUM;
    if (run_has_catalog_relic(r, kCatIdx_FAKE_SNECKO_EYE))      erf |= ERF_FAKE_SNECKO_EYE;
    if (run_has_catalog_relic(r, kCatIdx_FAKE_STRIKE_DUMMY))    erf |= ERF_FAKE_STRIKE_DUMMY;
    r.combat.player.event_relic_mask = erf;

    // Exact sts2.dll DelicateFrond: fill all empty potion slots at start of every combat!
    if ((r.macro_relic_mask & MRF_DELICATE_FROND) && !(r.combat_relic_hi & RF2_SOZU)) {
        while (r.potions_held < r.potion_slots && r.potions_held < MAX_POTIONS) {
            if (!run_add_potion_if_space(r, roll_random_potion(r.reward_rng, nullptr, r.character))) break;
        }
    }

    // Exact sts2.dll FurCoat.cs: enemies (including mid-combat spawns/respawns!) start at 1 HP on marked map coords!
    if ((r.macro_relic_mask & MRF_FUR_COAT) && room_kind != 2 &&
        r.fur_coat_act == r.act &&
        r.map.cur_row >= 0 && r.map.cur_row < MAX_MAP_ROWS &&
        r.map.cur_col >= 0 && r.map.cur_col < MAP_WIDTH &&
        (r.fur_coat_marked[r.map.cur_row] & (1u << r.map.cur_col))) {
        r.combat.fur_coat_active = 1;
        if (r.fur_coat_left > 0) r.fur_coat_left--;
        for (int ei = 0; ei < r.combat.num_enemies; ++ei) {
            if (r.combat.enemies[ei].alive && r.combat.enemies[ei].hp > 1) {
                r.combat.enemies[ei].hp = 1;
            }
        }
    }

    // Equip persistent potions (cost=0.0f in pure E2E run because real opportunity cost comes from future floors!)
    uint16_t pids[MAX_POTIONS] = {};
    float pcosts[MAX_POTIONS] = {};
    for (int i = 0; i < r.potion_slots && i < MAX_POTIONS; ++i) {
        pids[i] = static_cast<uint16_t>(r.potions[i]);
        pcosts[i] = 0.0f;
    }
    equip_potions(r.combat, MAX_POTIONS, pids, pcosts, r.potion_slots, true);

    begin_player_turn(r.combat);
    r.phase = PHASE_COMBAT;
}

inline void enter_act(RunState& r, uint8_t new_act) noexcept {
    r.act = new_act;
    if (new_act > r.max_act_reached) r.max_act_reached = new_act;
    if (new_act == 1) {
        r.biome = (r.event_curric_bucket == 2)
            ? BIOME_UNDERDOCKS
            : ((r.map_rng.next_int(2) == 0) ? BIOME_OVERGROWTH : BIOME_UNDERDOCKS);
    } else if (new_act == 2) {
        r.biome = BIOME_HIVE;
        if (r.event_curric_bucket == 3 && r.potion_slots > 0 && !(r.combat_relic_hi & RF2_SOZU)) {
            bool has_foul = false;
            for (int i = 0; i < r.potion_slots && i < MAX_POTIONS; ++i) {
                if (r.potions[i] == PotionId::FOUL_POTION) { has_foul = true; break; }
            }
            if (!has_foul && !run_add_potion_if_space(r, PotionId::FOUL_POTION)) {
                r.potions[r.potion_slots - 1] = PotionId::FOUL_POTION;
                run_recount_potions(r);
            }
        }
    } else {
        r.biome = BIOME_GLORY;
    }
    r.combats_won_act = 0;
    r.weak_enc_used = 0;
    r.seen_weak_mask = 0;
    r.seen_normal_mask = 0;
    r.seen_elite_mask = 0;
    r.last_monster_enc = 255;
    r.boss_stage = 0;

    // Reset UnknownMapPointOdds per Act (sts2.dll)
    r.unk_monster_odds = Sts2MacroConstants::kUnkMonster;
    r.unk_treasure_odds = Sts2MacroConstants::kUnkTreasure;
    r.unk_shop_odds = Sts2MacroConstants::kUnkShop;

    // Pick Act Bosses (2 distinct bosses for A10 Act 3 DoubleBoss!)
    const int nb = kBiomeEncounters[r.biome].num_boss;
    uint8_t b0 = static_cast<uint8_t>(r.encounter_rng.next_int(nb));
    uint8_t b1 = static_cast<uint8_t>((b0 + 1 + r.encounter_rng.next_int(std::max(1, nb - 1))) % nb);
    r.act_boss_idx[0] = b0;
    r.act_boss_idx[1] = b1;

    // Generate authentic 2D StandardActMap (exact ActModel::GetNumberOfRooms: -1 room/Act in Multiplayer)!
    generate_standard_act_map(r.map, static_cast<ActBiome>(r.biome), r.ascension, r.map_rng, r.is_multiplayer != 0);

    // Act transition heal (between Act 1->2 and Act 2->3):
    // Exact sts2.dll AncientEventModel.<BeforeEventStarted>: A0-A1 full heal; A2+ WearyTraveler truncates (int)(missing * 0.8)!
    if (new_act > 1) {
        // Exact sts2.dll MawBank: +12g on entering Act 2/3 Ancient room as well!
        if (r.maw_bank_active) run_gain_gold(r, 12);
        int32_t missing = r.max_hp - r.hp;
        if (missing > 0) {
            int32_t heal_amt = (r.ascension >= 2)
                ? static_cast<int32_t>(static_cast<double>(missing) * Sts2MacroConstants::kWearyHealFrac)
                : missing;
            run_heal(r, heal_amt);
        }
    }

    // Enter Row 0 Ancient room (Neow in Act 1, Orobas/Pael/Tezcatara in Act 2, Nonupeipe/Tanx/Vakuu/Darv in Act 3)
    r.current_room_type = MPT_ANCIENT;
    enter_ancient_room(r);
}

inline void advance_after_rewards(RunState& r) noexcept {
    if (r.done) { r.phase = PHASE_DONE; return; }
    // 0. Any pending interactive deck selection queued by a relic (Pomander/PreciseScissors/NewLeaf/DollysMirror/EmptyCage/etc.)?
    if (r.pending_deck_sel_purpose != DSEL_NONE) {
        uint8_t purp = r.pending_deck_sel_purpose;
        uint8_t cnt  = std::max<uint8_t>(1, r.pending_deck_sel_count);
        uint8_t eid  = r.pending_deck_sel_ench_id;
        uint8_t eamt = r.pending_deck_sel_ench_amt;
        r.pending_deck_sel_purpose = DSEL_NONE;
        r.pending_deck_sel_count = 0;
        r.pending_deck_sel_ench_id = 0;
        r.pending_deck_sel_ench_amt = 0;
        uint8_t ret_p = (r.reward_return_phase == PHASE_SHOP) ? PHASE_SHOP : PHASE_MAP;
        enter_deck_select(r, purp, cnt, ret_p, eid, eamt);
        if (r.phase == PHASE_DECK_SELECT) return;
        // If no eligible cards existed, fall through to remaining rewards!
    }
    if (r.pending_free_shop_remove) {
        r.pending_free_shop_remove = 0;
        uint8_t ret_p = (r.reward_return_phase == PHASE_SHOP) ? PHASE_SHOP : PHASE_MAP;
        enter_deck_select(r, DSEL_REMOVE, 1, ret_p);
        if (r.phase == PHASE_DECK_SELECT) return;
    }
    // 0b. ScrollBoxes interactive 2-bundle choice (2 disjoint bundles of 2 distinct Commons + 1 distinct Uncommon each)
    if (r.pending_scroll_boxes > 0) {
        r.pending_scroll_boxes--;
        CardId c4[4] = {};
        for (int k = 0; k < 4; ++k) {
            CardId cid = roll_class_card_by_rarity(r.reward_rng, 2, r.character);
            for (int tries = 0; tries < 24; ++tries) {
                bool dup = false;
                for (int j = 0; j < k; ++j) if (c4[j] == cid) { dup = true; break; }
                if (!dup) break;
                cid = roll_class_card_by_rarity(r.reward_rng, 2, r.character);
            }
            c4[k] = cid;
        }
        CardId u2[2] = {};
        for (int k = 0; k < 2; ++k) {
            CardId cid = roll_class_card_by_rarity(r.reward_rng, 3, r.character, r.is_multiplayer != 0);
            for (int tries = 0; tries < 24; ++tries) {
                bool dup = false;
                for (int j = 0; j < k; ++j) if (u2[j] == cid) { dup = true; break; }
                if (!dup) break;
                cid = roll_class_card_by_rarity(r.reward_rng, 3, r.character, r.is_multiplayer != 0);
            }
            u2[k] = cid;
        }
        r.scroll_box_bundles[0][0] = c4[0]; r.scroll_box_bundles[0][1] = c4[1]; r.scroll_box_bundles[0][2] = u2[0];
        r.scroll_box_bundles[1][0] = c4[2]; r.scroll_box_bundles[1][1] = c4[3]; r.scroll_box_bundles[1][2] = u2[1];
        // Exact sts2.dll ScrollBoxes::GenerateRandomBundles: Defect has 1% chance per bundle to be triple Claw!
        if (r.character == CHAR_DEFECT) {
            for (int b = 0; b < 2; ++b) {
                if (r.reward_rng.next_int(100) == 0) {
                    r.scroll_box_bundles[b][0] = CardId::CLAW;
                    r.scroll_box_bundles[b][1] = CardId::CLAW;
                    r.scroll_box_bundles[b][2] = CardId::CLAW;
                }
            }
        }
        std::memset(r.event_opts, 0, sizeof(r.event_opts));
        r.cur_event_id = 61; // ScrollBoxes 2-bundle picker
        r.num_event_opts = 2;
        r.event_opts[0] = {1, EVFX_SCROLL_BUNDLE, 0, 0, 0, 0xFFFF, r.scroll_box_bundles[0][2], CardId::NONE, 0, 0, 0, 0};
        r.event_opts[1] = {1, EVFX_SCROLL_BUNDLE, 0, 0, 0, 0xFFFF, r.scroll_box_bundles[1][2], CardId::NONE, 0, 0, 1, 0};
        r.phase = PHASE_EVENT;
        return;
    }
    // 1. Any pending relic reward (specific FakeMerchant relics, ToyBox Wax, or normal)?
    if (r.pending_spec_relic_cnt > 0) {
        uint16_t rc = r.pending_spec_relics[0];
        for (int k = 1; k < r.pending_spec_relic_cnt; ++k) r.pending_spec_relics[k - 1] = r.pending_spec_relics[k];
        r.pending_spec_relic_cnt--;
        if (is_valid_relic_cat(rc) && !run_has_catalog_relic(r, rc)) {
            r.offered_relic_cat = rc;
            r.offered_relic_is_wax = 0;
            r.phase = PHASE_RELIC_REWARD;
            return;
        }
    }
    if (r.pending_toy_box_wax > 0) {
        r.pending_toy_box_wax--;
        uint16_t rc = roll_relic_from_bag(r, r.reward_rng, 0);
        if (rc != 0xFFFF) {
            r.offered_relic_cat = rc;
            r.offered_relic_is_wax = 1;
            r.phase = PHASE_RELIC_REWARD;
            return;
        }
    }
    if (r.pending_relic_rewards > 0) {
        r.pending_relic_rewards--;
        uint16_t rc = roll_relic_from_bag(r, r.reward_rng, 0);
        if (rc != 0xFFFF) {
            r.offered_relic_cat = rc;
            r.offered_relic_is_wax = 0;
            r.phase = PHASE_RELIC_REWARD;
            return;
        }
    }
    // 2. Any pending card reward (specific FutureOfPotions/CrystalSphere first, then generic)?
    if (r.pending_spec_card_cnt > 0) {
        uint8_t srar = r.pending_spec_card_rar[0];
        uint8_t stype = r.pending_spec_card_type[0];
        uint8_t supg = r.pending_spec_card_upg[0];
        for (int k = 1; k < r.pending_spec_card_cnt; ++k) {
            r.pending_spec_card_rar[k - 1] = r.pending_spec_card_rar[k];
            r.pending_spec_card_type[k - 1] = r.pending_spec_card_type[k];
            r.pending_spec_card_upg[k - 1] = r.pending_spec_card_upg[k];
        }
        r.pending_spec_card_cnt--;
        populate_specific_card_reward(r, srar, stype, supg);
        return;
    }
    if (r.pending_cr_cnt > 0) {
        const RunState::PendingCardReward spec = r.pending_cr_q[0];
        for (int k = 1; k < r.pending_cr_cnt; ++k) r.pending_cr_q[k - 1] = r.pending_cr_q[k];
        r.pending_cr_cnt--;
        r.pending_card_rewards = r.pending_cr_cnt;

        const bool fr = (spec.force_rare != 0);
        const bool fc = (spec.force_colorless != 0);
        const int oc  = static_cast<int>(spec.offer_count);
        const bool is_combat_rew = (spec.odds_mode == 255);
        const bool is_dream_catcher = (spec.odds_mode == 5);
        const uint8_t sel_mode = (spec.odds_mode == 4) ? 1 : ((spec.odds_mode == 6) ? 2 : 0);
        const bool allow_lc = (is_combat_rew && ((spec.flags & 1u) != 0) && r.combat_primary_card_rew != 0);
        if (allow_lc) r.combat_primary_card_rew = 0; // PrayerWheel's 2nd reward does NOT trigger LastingCandy!
        const bool no_pool_mod = (spec.flags & 2u) != 0;
        const bool multi_pick_any = (spec.flags & 4u) != 0;
        if ((spec.flags & 8u) && r.glass_eye_left > 0) r.glass_eye_left--;
        const int mode = !is_combat_rew
            ? ((spec.odds_mode == 4 || spec.odds_mode == 6 || is_dream_catcher) ? 0 : static_cast<int>(spec.odds_mode))
            : ((r.current_room_type == MPT_BOSS) ? 2 : ((r.current_room_type == MPT_ELITE) ? 1 : 0));
        populate_card_reward(
            r, mode, fr, fc, oc, is_combat_rew, spec.force_rarity,
            /*use_rare_offset=*/is_dream_catcher, /*select_mode=*/sel_mode,
            /*allow_lasting_candy=*/allow_lc, /*is_reroll=*/false,
            /*char_override=*/spec.char_override, /*no_pool_mod=*/no_pool_mod);
        if (multi_pick_any) {
            r.card_reward_picks_left = r.num_card_offers; // SeaGlass 0..5 cancelable multi-pick per rarity batch!
        }
        // Exact sts2.dll CombatRoom.cs:521 LastingCandy: increment AFTER primary combat card reward is populated (and ONLY while owned!)
        if (allow_lc && (r.macro_relic_mask & MRF_LASTING_CANDY)) {
            r.lasting_candy_ctr++;
        }
        return;
    }
    // 2b. WhiteStar extra Boss-pool Rare card reward after Elite (isFromCombat=false -> NO LastingCandy!)
    if (r.extra_rare_card_rewards > 0) {
        r.extra_rare_card_rewards--;
        populate_card_reward(r, 2, true, false, 0, true, 0, false, /*select_mode=*/0, /*allow_lasting_candy=*/false);
        return;
    }
    // All combat card rewards for this room are now settled -> clear LavaLamp flag so it cannot leak!
    r.combat_was_lava_intact = 0;
    // 3. Any pending potion reward?
    if (r.combat_relic_hi & RF2_SOZU) {
        r.offered_potion = PotionId::NONE;
        r.pending_potion_rewards = 0;
        r.pending_spec_pot_cnt = 0;
    } else {
        if (r.offered_potion != PotionId::NONE) {
            r.phase = PHASE_POTION_REWARD;
            return;
        }
        if (r.pending_spec_pot_cnt > 0) {
            PotionId pid = r.pending_spec_pots[0];
            for (int k = 1; k < r.pending_spec_pot_cnt; ++k) r.pending_spec_pots[k - 1] = r.pending_spec_pots[k];
            r.pending_spec_pot_cnt--;
            r.offered_potion = pid;
            r.phase = PHASE_POTION_REWARD;
            return;
        }
        if (r.pending_potion_rewards > 0) {
            r.pending_potion_rewards--;
            r.offered_potion = roll_random_potion(r.reward_rng, nullptr, r.character);
            r.phase = PHASE_POTION_REWARD;
            return;
        }
    }
    // 3a. ForbiddenGrimoirePower skippable post-combat CardRemovalReward (runs AFTER relic/card/potion rewards; dedicated counter cannot be clobbered!)
    if (r.pending_grimoire_removals > 0) {
        uint8_t cnt = r.pending_grimoire_removals;
        r.pending_grimoire_removals = 0;
        uint8_t ret_p = (r.reward_return_phase == PHASE_SHOP) ? PHASE_SHOP : PHASE_MAP;
        enter_deck_select(r, DSEL_REMOVE_OPT, cnt, ret_p);
        if (r.phase == PHASE_DECK_SELECT) return;
    }
    // 3b. Returning mid-shop (Orrery/Cauldron/DollysMirror) or mid-event (EndlessConveyor potion replacement)?
    if ((r.reward_return_phase == PHASE_SHOP && r.current_room_type == MPT_SHOP) ||
        (r.reward_return_phase == PHASE_EVENT && r.current_room_type == MPT_UNKNOWN)) {
        uint8_t ret = r.reward_return_phase;
        r.reward_return_phase = PHASE_MAP;
        r.phase = ret;
        return;
    }
    r.reward_return_phase = PHASE_MAP;
    // 4. Finished Act Boss?
    if (r.current_room_type == MPT_BOSS) {
        if (r.is_multiplayer != 0) {
            // In 2P Co-op, CoopRunState synchronizes Act transition / DoubleBoss after BOTH players finish rewards.
            r.cur_event_id = 0;
            r.phase = PHASE_MAP;
            return;
        }
        if (r.map.has_second_boss && r.boss_stage == 0) {
            // A10 Act 3 DoubleBoss: proceed straight to SecondBossMapPoint!
            r.boss_stage = 1;
            r.map.cur_row = static_cast<int8_t>(r.map.second_boss_row());
            r.floor++;
            if (r.maw_bank_active) run_gain_gold(r, 12);
            int enc = pick_act_encounter(r, 2);
            start_run_combat(r, enc, 2);
            return;
        }
        if (r.act >= 3) {
            r.done = 1;
            r.won = 1;
            r.phase = PHASE_DONE;
            return;
        }
        enter_act(r, static_cast<uint8_t>(r.act + 1));
        return;
    }
    // 5. Return to 2D Map selection!
    r.cur_event_id = 0;
    r.phase = PHASE_MAP;
}

// Shared post-combat persistent counter & consumable sync (used by settle_finished_combat AND DoubleBoss Practice transitions!)
inline void sync_combat_to_run_counters(RunState& r) noexcept {
    r.hp = r.combat.player.hp;
    r.max_hp = r.combat.player.max_hp;
    r.joss_paper_ctr = r.combat.player.joss_paper_ctr;
    r.galactic_dust_ctr = r.combat.player.galactic_dust_ctr;
    r.happy_flower_ctr = r.combat.player.happy_flower_ctr;
    r.fake_happy_flower_ctr = r.combat.player.fake_happy_flower_ctr;
    r.nunchaku_ctr = r.combat.player.nunchaku_ctr;
    r.pen_nib_ctr = r.combat.player.pen_nib_ctr;
    r.tuning_fork_ctr = r.combat.player.tuning_fork_ctr;
    r.pendulum_ctr = r.combat.player.pendulum_ctr;
    r.pollinous_core_ctr = r.combat.player.pollinous_core_ctr;
    r.iron_club_ctr = r.combat.player.iron_club_ctr;
    if (r.combat.player.relic_flags & RRF_LIZARD_TAIL_USD) r.has_lizard_tail_used = 1;
    for (int i = 0; i < r.potion_slots && i < MAX_POTIONS; ++i) {
        r.potions[i] = r.combat.player.potions[i];
    }
    run_recount_potions(r);

    // Seal of Gold: deduct 3g * turns where SealOfGold actually granted +1E (exact sts2.dll parity!)
    if (r.combat_relic_hi & RF2_SEAL_OF_GOLD) {
        int32_t drain = 3 * static_cast<int32_t>(r.combat.seal_gold_spent);
        r.gold = static_cast<int16_t>(std::max<int32_t>(0, static_cast<int32_t>(r.gold) - drain));
    }
    // Debt curse: deduct gold lost at EOT while Debt was in hand!
    if (r.combat.debt_gold_lost > 0) {
        r.gold = static_cast<int16_t>(std::max<int32_t>(0, static_cast<int32_t>(r.gold) - static_cast<int32_t>(r.combat.debt_gold_lost)));
    }
    // HandOfGreed: grant fatal gold earned during combat!
    if (r.combat.hand_of_greed_gold > 0) {
        run_gain_gold(r, static_cast<int32_t>(r.combat.hand_of_greed_gold));
    }
    // Exact Goopy permanent cross-combat scaling (Goopy.cs:257-267):
    // Sync ONLY master-deck cards via exact CardInstance::deck_slot (0xFF temporary Nightmare/MusicBox/DualWield clones NEVER leak!)
    {
        auto scan_goopy = [&](const auto& pile) {
            for (int i = 0; i < pile.count; ++i) {
                const CardInstance& ci = pile.cards[i];
                if (ci.enchant_id == static_cast<uint8_t>(EnchantId::GOOPY) && ci.deck_slot < r.deck_count) {
                    MasterCard& mc = r.deck[ci.deck_slot];
                    if (mc.enchant_id == static_cast<uint8_t>(EnchantId::GOOPY) && ci.enchant_amt > mc.enchant_amt) {
                        mc.enchant_amt = ci.enchant_amt;
                    }
                }
                if ((ci.id == CardId::SHOW_OFF || ci.id == CardId::THE_SCYTHE || ci.id == CardId::GENETIC_ALGORITHM) && ci.deck_slot < r.deck_count) {
                    MasterCard& mc = r.deck[ci.deck_slot];
                    if (mc.id == ci.id && ci.misc > mc.misc) {
                        mc.misc = ci.misc;
                    }
                }
            }
        };
        scan_goopy(r.combat.player.hand);
        scan_goopy(r.combat.player.draw);
        scan_goopy(r.combat.player.discard);
        scan_goopy(r.combat.player.exhaust);
        // P1-8 FIX: Also write back permanent growth cards snapshotted before a 2P player was downed!
        for (int i = 0; i < r.combat.player.downed_persist_cnt && i < 16; ++i) {
            const auto& dp = r.combat.player.downed_persist[i];
            if (dp.deck_slot >= r.deck_count) continue;
            MasterCard& mc = r.deck[dp.deck_slot];
            if (dp.enchant_id == static_cast<uint8_t>(EnchantId::GOOPY) &&
                mc.enchant_id == static_cast<uint8_t>(EnchantId::GOOPY) &&
                dp.enchant_amt > mc.enchant_amt) {
                mc.enchant_amt = dp.enchant_amt;
            }
            if ((dp.id == CardId::SHOW_OFF || dp.id == CardId::THE_SCYTHE || dp.id == CardId::GENETIC_ALGORITHM) &&
                mc.id == dp.id && dp.misc > mc.misc) {
                mc.misc = dp.misc;
            }
        }
    }
    // Exact sts2.dll Wuppy::AfterCurrentHpChanged: persist remaining Wuppy HP across combats!
    if (r.wuppy_max_hp > 0) {
        r.wuppy_hp = std::clamp<int16_t>(r.combat.player.wuppy_hp, 0, r.wuppy_max_hp);
    }
    // Exact sts2.dll PumpkinCandle & TeaMaster: decrement combat-duration counters after every combat!
    if (r.pumpkin_candle_left > 0) r.pumpkin_candle_left--;
    if (r.bone_tea_left > 0) r.bone_tea_left--;
    if (r.ember_tea_left > 0) r.ember_tea_left--;
    if (r.tea_discourtesy_left > 0) r.tea_discourtesy_left--;
}

inline void settle_finished_combat(RunState& r) noexcept {
    sync_combat_to_run_counters(r);

    const uint8_t ev_combat_flags = r.pending_event_combat_relic;
    r.pending_event_combat_relic = 0;
    const uint8_t ev_tag = r.event_combat_tag;
    r.event_combat_tag = 0;

    if (!r.combat.won) {
        r.combat_was_lava_intact = 0;
        r.done = 1;
        r.won = 0;
        r.phase = PHASE_DONE;
        return;
    }

    // Exact sts2.dll ThievingHopper (SwipePower) & GremlinMerc/FatGremlin (Thievery/Heist) macro settlement:
    if (r.combat.stolen_gold_lost > 0) {
        r.gold = static_cast<int16_t>(std::max<int32_t>(0, static_cast<int32_t>(r.gold) - static_cast<int32_t>(r.combat.stolen_gold_lost)));
    }
    if (r.combat.stolen_card_escaped && r.combat.stolen_deck_slot < r.deck_count) {
        run_remove_deck_idx(r, static_cast<int>(r.combat.stolen_deck_slot));
    }

    // Combat Practice slice ends cleanly right after 1 combat!
    // Keep r.phase = PHASE_MAP (with updated HP/MaxHP/Potions/Gold/elites_killed) so e2e_c_api can snapshot
    // the exact pre-reset post-combat state for V_EMA(s_post_combat) bootstrapping!
    if (r.is_combat_practice) {
        r.combat_was_lava_intact = 0;
        r.combats_won_act++;
        if (r.current_room_type == MPT_ELITE) r.elites_killed++;
        r.done = 1;
        r.won = 1;
        r.phase = PHASE_MAP;
        return;
    }

    r.combats_won_act++;
    // Exact sts2.dll ToyBox.AfterCombatEnd: melt oldest unmelted Wax relic every 3 combats!
    if (r.toy_box_wax_melted < r.toy_box_wax_count && r.toy_box_combats_seen < 15) {
        r.toy_box_combats_seen++;
        if (r.toy_box_combats_seen % 3 == 0) {
            uint16_t melt_cat = r.toy_box_wax_cats[r.toy_box_wax_melted++];
            if (melt_cat != 0xFFFF) {
                run_remove_catalog_relic(r, melt_cat);
            }
        }
    }
    // Exact sts2.dll ImprovementPower (MadScience): randomly upgrade `amount` upgradable deck cards after winning combat!
    {
        int16_t imp = r.combat.player.powers.get(PowerId::IMPROVEMENT_POWER);
        if (imp > 0) run_upgrade_random_cards(r, CT_NONE, imp, r.reward_rng);
    }
    // Exact sts2.dll Guilty curse: auto-removes from Master Deck after surviving 5 combats!
    for (int i = r.deck_count - 1; i >= 0; --i) {
        if (r.deck[i].id == CardId::GUILTY) {
            r.deck[i].misc++;
            if (r.deck[i].misc >= 5) run_remove_deck_idx(r, i);
        }
    }
    // Exact sts2.dll ChosenCheese: +1 MaxHP after every survived combat!
    if (run_has_catalog_relic(r, kCatIdx_CHOSEN_CHEESE)) {
        run_gain_max_hp(r, 1);
    }
    // Exact sts2.dll PaelsTooth: return 1 random stored card upgraded after each survived combat!
    if (r.paels_tooth_count > 0) {
        int pick = r.reward_rng.next_int(r.paels_tooth_count);
        MasterCard mc = r.paels_tooth_stored[pick];
        r.paels_tooth_stored[pick] = r.paels_tooth_stored[--r.paels_tooth_count];
        run_add_card(r, mc.id, 1, mc.enchant_id, mc.enchant_amt, mc.misc);
    }
    r.combat_was_lava_intact = ((r.combat_relic_hi & RF2_LAVA_LAMP) &&
                                !(r.combat.player.relic_flags2 & RRF2_LAVA_LAMP_BROKEN)) ? 1 : 0;

    // Queue rewards
    clear_card_reward_queue(r);
    r.pending_relic_rewards = 0;
    r.offered_potion = PotionId::NONE;

    // Exact sts2.dll RewardsSet::WithRewardsFromRoom & AmethystAubergine:
    // Final-act (Act 3) Bosses yield ZERO room rewards (including BOTH bosses on A10 DoubleBoss)!
    const bool is_final_act_boss = (r.current_room_type == MPT_BOSS && r.act >= 3);
    const bool is_run_ending_boss = (r.current_room_type == MPT_BOSS && r.act >= 3 &&
                                     (!r.map.has_second_boss || r.boss_stage >= 1));
    // Exact sts2.dll WongosMysteryTicket: after 5 won combats (not BattlewornDummy timeout!), awards 3 random Relics
    if (r.wongo_ticket_combats_left > 0 && r.combat.fled == 0) {
        r.wongo_ticket_combats_left--;
        if (r.wongo_ticket_combats_left == 0 && !is_run_ending_boss) {
            r.pending_relic_rewards = static_cast<uint8_t>(std::min<int>(5, r.pending_relic_rewards + 3));
        }
    }
    // Exact sts2.dll RoyaltiesPower.AfterCombatEnd: room.AddExtraReward(GoldReward(Amount)) — fires on Act 3 Boss 1 of A10 DoubleBoss too!
    {
        int16_t roy_g = r.combat.player.powers.get(PowerId::ROYALTIES_POWER);
        if (roy_g > 0 && r.combat.fled == 0 && !is_run_ending_boss) {
            run_gain_gold(r, static_cast<int32_t>(roy_g));
        }
    }
    // Exact sts2.dll BattlewornDummy (ev_tag 3/4/5): NO generic combat gold/card/potion rewards!
    // If timed out (fled == 2), ZERO rewards; if killed, ONLY the chosen tier reward!
    if (ev_tag >= 3 && ev_tag <= 5) {
        if (r.combat.fled != 2) {
            if (ev_tag == 3) {
                push_spec_potion(r, roll_uniform_ooc_potion(r.reward_rng, r.character));
            } else if (ev_tag == 4) {
                run_upgrade_random_cards(r, CT_NONE, 2, r.event_rng);
            } else {
                r.pending_relic_rewards = static_cast<uint8_t>(std::min<int>(5, r.pending_relic_rewards + 1));
            }
            // ForbiddenGrimoirePower also adds skippable CardRemovalReward on BattlewornDummy victory!
            int16_t fg_cnt_d = r.combat.player.powers.get(PowerId::FORBIDDEN_GRIMOIRE_POWER);
            if (fg_cnt_d > 0 && r.combat.fled == 0) {
                r.pending_grimoire_removals = static_cast<uint8_t>(std::min<int>(10, static_cast<int>(r.pending_grimoire_removals) + fg_cnt_d));
            }
        }
        advance_after_rewards(r);
        return;
    }

    if (!is_final_act_boss) {
        r.combat_primary_card_rew = 1;
        // Exact sts2.dll EncounterModel gold ranges (Monster 10..20, Elite 35..45, Boss 100..100) * A3+ Poverty 0.75;
        // FakeMerchantEventEncounter.GoldReward = 300 is a fixed non-Poverty event reward!
        int32_t g_min = Sts2MacroConstants::kMonsterGoldMin;
        int32_t g_max = Sts2MacroConstants::kMonsterGoldMax;
        if (ev_tag == 6) {
            g_min = 300;
            g_max = 300;
        } else if (r.current_room_type == MPT_ELITE) {
            g_min = Sts2MacroConstants::kEliteGoldMin;
            g_max = Sts2MacroConstants::kEliteGoldMax;
        } else if (r.current_room_type == MPT_BOSS) {
            g_min = Sts2MacroConstants::kBossGold;
            g_max = Sts2MacroConstants::kBossGold;
        }
        if (r.ascension >= 3 && ev_tag != 6) {
            g_min = static_cast<int32_t>(static_cast<double>(g_min) * Sts2MacroConstants::kPovertyMult);
            g_max = static_cast<int32_t>(static_cast<double>(g_max) * Sts2MacroConstants::kPovertyMult);
        }
        int32_t gold_rew = (g_max > g_min) ? r.reward_rng.next_int(g_min, g_max + 1) : g_min;
        run_gain_gold(r, gold_rew);
        // Exact sts2.dll AmethystAubergine: adds a SEPARATE 15g GoldReward (triggers DragonFruit a second time!)
        if (r.macro_relic_mask & MRF_AMETHYST_AUBERGINE) run_gain_gold(r, 15);

        // Exact sts2.dll FakeMerchantMonster (ev_tag == 6): FakeMerchantsRug + all unsold fake relics as skippable RelicRewards!
        if (ev_tag == 6) {
            push_spec_relic(r, kCatIdx_FAKE_MERCHANTS_RUG);
            for (int k = 0; k < 6; ++k) {
                if (!r.fake_shop_sold[k] && r.fake_shop_cats[k] < kNumRelicCatalog) {
                    push_spec_relic(r, r.fake_shop_cats[k]);
                }
            }
        }
        // Exact sts2.dll TheLanternKey -> MysteriousKnight (ev_tag == 7): adds LanternKey Quest card on victory!
        if (ev_tag == 7) {
            run_add_card(r, CardId::LANTERN_KEY, 0);
        }

        if (r.current_room_type == MPT_BOSS) {
            push_card_reward(r, {255, 0, 0, 255, 0, 0, 1});
            // Exact sts2.dll LavaRock: Act 1 Boss drops 2 extra relics (once)!
            if ((r.macro_relic_mask & MRF_LAVA_ROCK) && !r.lava_rock_used && r.act == 1) {
                r.lava_rock_used = 1;
                r.pending_relic_rewards = static_cast<uint8_t>(r.pending_relic_rewards + 2);
            }
        } else if (r.current_room_type == MPT_ELITE) {
            r.elites_killed++;
            push_card_reward(r, {255, 0, 0, 255, 0, 0, 1});
            // Exact sts2.dll WhiteStar: adds an EXTRA Boss-rarity Rare card reward after Elites!
            if (r.macro_relic_mask & MRF_WHITE_STAR) r.extra_rare_card_rewards++;
            r.pending_relic_rewards = (r.macro_relic_mask & MRF_BLACK_STAR) ? 2 : 1;
            // Exact sts2.dll WarHammer: after Elite victory, upgrade 4 random cards!
            if (r.macro_relic_mask & MRF_WAR_HAMMER) {
                run_upgrade_random_cards(r, CT_NONE, 4, r.reward_rng);
            }
            // Exact sts2.dll SwordOfStone: after 5 Elite victories, replaces itself with SwordOfJade!
            if ((r.macro_relic_mask & MRF_SWORD_OF_STONE) && !run_has_catalog_relic(r, kCatIdx_SWORD_OF_JADE)) {
                r.sword_of_stone_elites++;
                if (r.sword_of_stone_elites >= 5) {
                    run_remove_catalog_relic(r, kCatIdx_SWORD_OF_STONE);
                    run_obtain_relic(r, kCatIdx_SWORD_OF_JADE);
                }
            }
        } else if (ev_combat_flags & 1u) {
            // PunchOff event combat: NOT an Elite room (no elites_killed, WhiteStar, BlackStar, or WarHammer!),
            // grants standard card reward + bonus RelicReward + bonus PotionReward!
            push_card_reward(r, {255, 0, 0, 255, 0, 0, 1});
            if (r.macro_relic_mask & MRF_PRAYER_WHEEL) push_card_reward(r, {255, 0, 0, 255, 0, 0, 0});
            r.pending_relic_rewards = static_cast<uint8_t>(r.pending_relic_rewards + 1);
            if ((ev_combat_flags & 2u) && !(r.combat_relic_hi & RF2_SOZU)) {
                r.pending_potion_rewards = static_cast<uint8_t>(std::min<int>(5, r.pending_potion_rewards + 1));
            }
        } else {
            push_card_reward(r, {255, 0, 0, 255, 0, 0, 1});
            if (r.macro_relic_mask & MRF_PRAYER_WHEEL) push_card_reward(r, {255, 0, 0, 255, 0, 0, 0});
            // Exact sts2.dll DenseVegetation Rest + DreamCatcher: preserves extra card reward!
            if (ev_combat_flags & 4u) {
                push_card_reward(r, {5, 0, 0, 255, 0, 0, 0});
            }
            // Exact sts2.dll FishingRod: every 3rd Monster combat upgrades 1 random card!
            if (r.macro_relic_mask & MRF_FISHING_ROD) {
                r.fishing_rod_ctr++;
                if (r.fishing_rod_ctr % 3 == 0) {
                    run_upgrade_random_cards(r, CT_NONE, 1, r.reward_rng);
                }
            }
        }

        // Exact sts2.dll RewardsSet::GenerateRewardsFor: Monster, Elite, AND Act 1/2 Boss all roll Potion drop!
        if (!(r.combat_relic_hi & RF2_SOZU)) {
            bool drop = false;
            if (r.macro_relic_mask & MRF_WHITE_BEAST_STATUE) {
                drop = true;
            } else {
                float bonus = (r.current_room_type == MPT_ELITE) ? Sts2MacroConstants::kPotEliteBonus : 0.0f;
                float thresh = r.potion_drop_odds + bonus;
                if (r.reward_rng.next_float() < thresh) {
                    r.potion_drop_odds -= Sts2MacroConstants::kPotStep;
                    drop = true;
                } else {
                    r.potion_drop_odds += Sts2MacroConstants::kPotStep;
                }
            }
            if (drop) r.offered_potion = roll_random_potion(r.reward_rng, nullptr, r.character);
        }
    }

    // Exact sts2.dll CombatRoom.cs:523-544 & TheHunt.cs:676-688:
    // CombatRoom.ExtraRewards (TheHunt Fatal extra CardReward) STILL trigger on Act 3 Boss 1 (A10 DoubleBoss)!
    {
        const bool is_run_ending_boss = (r.current_room_type == MPT_BOSS && r.act >= 3 &&
                                         (!r.map.has_second_boss || r.boss_stage >= 1));
        int16_t hunt_cnt = r.combat.player.powers.get(PowerId::THE_HUNT_POWER);
        if (hunt_cnt > 0 && r.combat.fled == 0 && !is_run_ending_boss) {
            for (int hc = 0; hc < hunt_cnt && hc < 6; ++hc) {
                push_card_reward(r, {255, 0, 0, 255, 0, 0, 0});
            }
        }
        int16_t fg_cnt = r.combat.player.powers.get(PowerId::FORBIDDEN_GRIMOIRE_POWER);
        if (fg_cnt > 0 && r.combat.fled == 0 && !is_run_ending_boss) {
            r.pending_grimoire_removals = static_cast<uint8_t>(std::min<int>(10, static_cast<int>(r.pending_grimoire_removals) + fg_cnt));
        }
    }

    advance_after_rewards(r);
}

// ============================================================================
// Reset, Reseed/Clone, & Unified Step Function
// ============================================================================

inline void run_reset(
    RunState& r,
    uint64_t seed,
    uint8_t ascension = 10,
    float warmup_inject_prob = 0.0f,
    uint8_t character = CHAR_IRONCLAD,
    bool allow_cross_class = false,
    uint8_t event_curric_bucket = 0,
    bool is_multiplayer = false) noexcept
{
    // Zero macro state prefix + tail counters without redundantly zeroing the ~6.8 KB embedded CombatState
    // (start_run_combat always zeroes r.combat cleanly on combat start!)
    std::memset(&r, 0, static_cast<size_t>(reinterpret_cast<const char*>(&r.combat) - reinterpret_cast<const char*>(&r)));
    r.allow_cross_class = allow_cross_class ? 1 : 0;
    r.is_multiplayer = is_multiplayer ? 1 : 0;
    r.event_curric_bucket = event_curric_bucket;
    r.card_reward_char_override = 255;
    r.cur_cr_char_override = 255;
    r.orobas_sea_glass_char = 255;
    r.event_give_pot_slot = 255;
    r.wuppy_hp = 0;
    r.wuppy_max_hp = 0;
    r.total_steps = 0;
    r.macro_steps = 0;
    r.combat_steps = 0;
    r.character = character;
    r.silent_relic_mask = 0;
    r.owned_silent_catalog_bits = 0;
    r.seen_silent_catalog_bits = 0;
    r.fool_relic_mask = 0;
    r.owned_fool_catalog_bits = 0;
    r.seen_fool_catalog_bits = 0;
    r.necro_relic_mask = 0;
    r.owned_necro_catalog_bits = 0;
    r.seen_necro_catalog_bits = 0;
    r.regent_relic_mask = 0;
    r.owned_regent_catalog_bits = 0;
    r.seen_regent_catalog_bits = 0;
    r.galactic_dust_ctr = 0;
    r.defect_relic_mask = 0;
    r.owned_defect_catalog_bits = 0;
    r.seen_defect_catalog_bits = 0;
    r.max_act_reached = 1;
    r.ascension = ascension;
    r.max_hp = (character == CHAR_SILENT)      ? 70
             : (character == CHAR_FOOL)        ? 77
             : (character == CHAR_NECROBINDER) ? 66
             : (character == CHAR_REGENT)      ? 75
             : (character == CHAR_DEFECT)      ? 75
                                               : 80;
    // Exact sts2.dll AncientEventModel::CalculateVars + Creature.cs:270 ((int)(MaxHp * 0.8m) truncates!):
    // A0-A1 heals 100%; A2+ WearyTraveler heals 80% truncated -> 64/80 (IC), 56/70 (Silent), 61/77 (Fool), 52/66 (Necro), 60/75 (Regent)!
    r.hp = (ascension >= 2)
        ? static_cast<int16_t>(std::floor(static_cast<double>(r.max_hp) * Sts2MacroConstants::kWearyHealFrac + 1e-9))
        : r.max_hp;
    r.gold = 99;
    r.base_max_energy = 3;
    r.potion_slots = (ascension >= 4) ? 2 : 3;
    if (character == CHAR_SILENT) {
        r.has_burning_blood = 0;
        r.silent_relic_mask = SRF_RING_OF_THE_SNAKE;
        r.relic_ids[0] = RelicId::RING_OF_THE_SNAKE;
        r.num_relics = 1;
        run_mark_catalog_relic(r, kCatIdx_RING_OF_THE_SNAKE);
    } else if (character == CHAR_FOOL) {
        r.has_burning_blood = 0;
        r.fool_relic_mask = FRF_SONG_BOW;
        r.relic_ids[0] = RelicId::SONG_BOW;
        r.num_relics = 1;
        run_mark_catalog_relic(r, kCatIdx_SONG_BOW);
    } else if (character == CHAR_NECROBINDER) {
        r.has_burning_blood = 0;
        r.necro_relic_mask = NRF_BOUND_PHYLACTERY;
        r.relic_ids[0] = RelicId::BOUND_PHYLACTERY;
        r.num_relics = 1;
        run_mark_catalog_relic(r, kCatIdx_BOUND_PHYLACTERY);
    } else if (character == CHAR_REGENT) {
        r.has_burning_blood = 0;
        r.regent_relic_mask = RGF_DIVINE_RIGHT;
        r.relic_ids[0] = RelicId::DIVINE_RIGHT;
        r.num_relics = 1;
        run_mark_catalog_relic(r, kCatIdx_DIVINE_RIGHT);
    } else if (character == CHAR_DEFECT) {
        r.has_burning_blood = 0;
        r.defect_relic_mask = DRF_CRACKED_CORE;
        r.relic_ids[0] = RelicId::CRACKED_CORE;
        r.num_relics = 1;
        run_mark_catalog_relic(r, kCatIdx_CRACKED_CORE);
    } else {
        r.has_burning_blood = 1;
        r.relic_ids[0] = RelicId::BURNING_BLOOD;
        r.num_relics = 1;
    }
    r.card_rare_offset = Sts2MacroConstants::kBaseRareOff;
    r.card_reward_odds_mode = 255;
    r.reward_return_phase = PHASE_MAP;
    r.unk_monster_odds = Sts2MacroConstants::kUnkMonster;
    r.unk_treasure_odds = Sts2MacroConstants::kUnkTreasure;
    r.unk_shop_odds = Sts2MacroConstants::kUnkShop;
    r.potion_drop_odds = Sts2MacroConstants::kPotBaseOdds;

    // Seed independent RNG streams
    uint64_t s = seed;
    r.map_rng.seed(Rng::splitmix64(s));
    r.encounter_rng.seed(Rng::splitmix64(s));
    r.reward_rng.seed(Rng::splitmix64(s));
    r.shop_rng.seed(Rng::splitmix64(s));
    r.event_rng.seed(Rng::splitmix64(s));
    r.combat_seed_rng.seed(Rng::splitmix64(s));

    if (character == CHAR_SILENT) {
        // Official STS2 v0.114.0 Silent Starter Deck: 5x Strike, 5x Defend, 1x Neutralize, 1x Survivor (+ Ascender's Bane on A5+)
        for (int i = 0; i < 5; ++i) r.deck[r.deck_count++] = {CardId::STRIKE_SILENT, 0, 0, 0, 0};
        for (int i = 0; i < 5; ++i) r.deck[r.deck_count++] = {CardId::DEFEND_SILENT, 0, 0, 0, 0};
        r.deck[r.deck_count++] = {CardId::NEUTRALIZE, 0, 0, 0, 0};
        r.deck[r.deck_count++] = {CardId::SURVIVOR, 0, 0, 0, 0};
    } else if (character == CHAR_FOOL) {
        // Official STS2 v0.114.0 Fool Starter Deck: 5x StrikeFool, 4x DefendFool, 1x FoolishShot (+ Ascender's Bane on A5+)
        for (int i = 0; i < 5; ++i) r.deck[r.deck_count++] = {CardId::STRIKE_FOOL, 0, 0, 0, 0};
        for (int i = 0; i < 4; ++i) r.deck[r.deck_count++] = {CardId::DEFEND_FOOL, 0, 0, 0, 0};
        r.deck[r.deck_count++] = {CardId::FOOLISH_SHOT, 0, 0, 0, 0};
    } else if (character == CHAR_NECROBINDER) {
        // Official STS2 v0.114.0 Necrobinder Starter Deck: 4x Strike, 4x Defend, 1x Bodyguard, 1x Unleash (+ Ascender's Bane on A5+)
        for (int i = 0; i < 4; ++i) r.deck[r.deck_count++] = {CardId::STRIKE_NECROBINDER, 0, 0, 0, 0};
        for (int i = 0; i < 4; ++i) r.deck[r.deck_count++] = {CardId::DEFEND_NECROBINDER, 0, 0, 0, 0};
        r.deck[r.deck_count++] = {CardId::BODYGUARD, 0, 0, 0, 0};
        r.deck[r.deck_count++] = {CardId::UNLEASH, 0, 0, 0, 0};
    } else if (character == CHAR_REGENT) {
        // Official STS2 v0.114.0 Regent Starter Deck: 4x Strike, 4x Defend, 1x FallingStar, 1x Venerate (+ Ascender's Bane on A5+)
        for (int i = 0; i < 4; ++i) r.deck[r.deck_count++] = {CardId::STRIKE_REGENT, 0, 0, 0, 0};
        for (int i = 0; i < 4; ++i) r.deck[r.deck_count++] = {CardId::DEFEND_REGENT, 0, 0, 0, 0};
        r.deck[r.deck_count++] = {CardId::FALLING_STAR, 0, 0, 0, 0};
        r.deck[r.deck_count++] = {CardId::VENERATE, 0, 0, 0, 0};
    } else if (character == CHAR_DEFECT) {
        // Official STS2 v0.114.0 Defect Starter Deck: 4x StrikeDefect, 4x DefendDefect, 1x Zap, 1x Dualcast (+ Ascender's Bane on A5+)
        for (int i = 0; i < 4; ++i) r.deck[r.deck_count++] = {CardId::STRIKE_DEFECT, 0, 0, 0, 0};
        for (int i = 0; i < 4; ++i) r.deck[r.deck_count++] = {CardId::DEFEND_DEFECT, 0, 0, 0, 0};
        r.deck[r.deck_count++] = {CardId::ZAP, 0, 0, 0, 0};
        r.deck[r.deck_count++] = {CardId::DUALCAST, 0, 0, 0, 0};
    } else {
        // Official STS2 v0.114.0 Ironclad Starter Deck: 5x Strike, 4x Defend, 1x Bash (+ Ascender's Bane on A5+)
        for (int i = 0; i < 5; ++i) r.deck[r.deck_count++] = {CardId::STRIKE_IRONCLAD, 0, 0, 0, 0};
        for (int i = 0; i < 4; ++i) r.deck[r.deck_count++] = {CardId::DEFEND_IRONCLAD, 0, 0, 0, 0};
        r.deck[r.deck_count++] = {CardId::BASH, 0, 0, 0, 0};
    }
    if (ascension >= 5) {
        r.deck[r.deck_count++] = {CardId::ASCENDERS_BANE, 0, 0, 0, 0};
    }

    // Optional light starter card injection warmup (anti-collapse diversity curriculum!)
    if (warmup_inject_prob > 0.0f && r.reward_rng.next_float() < warmup_inject_prob) {
        int n_inj = 1 + r.reward_rng.next_int(2);
        for (int k = 0; k < n_inj; ++k) {
            uint8_t rar = (r.reward_rng.next_float() < 0.25f) ? 4 : ((r.reward_rng.next_float() < 0.55f) ? 3 : 2);
            run_add_card(r, roll_class_card_by_rarity(r.reward_rng, rar, r.character), 0);
        }
    }

    enter_act(r, 1);
}

// Strict No-S/L RunState clone with fresh hidden RNG streams (for Act 2/3 Combat Practice & search!)
inline void run_clone_reseed(const RunState& src, RunState& dst, uint64_t new_seed) noexcept {
    std::memcpy(&dst, &src, sizeof(RunState));
    uint64_t s = new_seed;
    dst.map_rng.seed(Rng::splitmix64(s));
    dst.encounter_rng.seed(Rng::splitmix64(s));
    dst.reward_rng.seed(Rng::splitmix64(s));
    dst.shop_rng.seed(Rng::splitmix64(s));
    dst.event_rng.seed(Rng::splitmix64(s));
    dst.combat_seed_rng.seed(Rng::splitmix64(s));
    if (dst.phase == PHASE_COMBAT) {
        clone_determinized(src.combat, dst.combat, Rng::splitmix64(s));
    }
}

// Launch a single-combat Act 2/3 Combat Practice episode from an Act 2/3 snapshot with fresh RNG!
inline void run_start_combat_practice(const RunState& snap, RunState& dst, uint64_t new_seed, uint8_t target_room_kind /*1=Elite,2=Boss,0=Normal*/) noexcept {
    run_clone_reseed(snap, dst, new_seed);
    dst.is_combat_practice = 1;
    dst.practice_started = 1;
    dst.done = 0;
    dst.won = 0;
    dst.current_room_type = (target_room_kind == 2) ? MPT_BOSS : ((target_room_kind == 1) ? MPT_ELITE : MPT_MONSTER);
    int enc = pick_act_encounter(dst, target_room_kind);
    start_run_combat(dst, enc, target_room_kind);
}

// Compute unified 192-bit legal action mask for RunState
inline void compute_e2e_action_mask(const RunState& r, uint8_t* mask) noexcept {
    std::memset(mask, 0, E2E_MAX_ACTIONS);
    if (r.done || r.phase == PHASE_DONE) {
        mask[0] = 1;
        return;
    }
    switch (r.phase) {
        case PHASE_COMBAT: {
            // Re-use exact Micro v2.3 combat legal mask (0..111)
            const auto& s = r.combat;
            const auto& p = s.player;
            if (s.choice.mode != CHOICE_NONE) {
                if (is_hand_choice_mode(s.choice.mode)) {
                    for (int k = 0; k < s.choice.num_candidates && k < MAX_CHOICE_CANDS; ++k) {
                        uint8_t cand = s.choice.candidates[k];
                        if (cand == 0xFF) mask[79 + MAX_HAND] = 1;
                        else if (cand < MAX_HAND) mask[79 + cand] = 1;
                    }
                } else {
                    const int lim = std::min<int>(s.choice.num_candidates, 21);
                    for (int k = 0; k < lim; ++k) {
                        mask[79 + k] = 1;
                    }
                }
            } else {
                mask[0] = 1;
                for (int i = 0; i < p.hand.count && i < MAX_HAND; ++i) {
                    const CardInstance& ci = p.hand.cards[i];
                    bool dup = false;
                    for (int j = 0; j < i; ++j) {
                        const CardInstance& cj = p.hand.cards[j];
                        if (cj.id == ci.id && cj.flags == ci.flags &&
                            cj.cost_override == ci.cost_override &&
                            cj.cost_override_base_cnt == ci.cost_override_base_cnt &&
                            cj.cost_delta_turn == ci.cost_delta_turn &&
                            cj.cost_delta_until_played == ci.cost_delta_until_played &&
                            cj.cost_delta_combat == ci.cost_delta_combat &&
                            cj.afflictions == ci.afflictions &&
                            cj.misc == ci.misc && cj.enchant_id == ci.enchant_id &&
                            cj.enchant_amt == ci.enchant_amt && cj.enchant_flags == ci.enchant_flags &&
                            cj.enchant_extra == ci.enchant_extra) {
                            dup = true; break;
                        }
                    }
                    if (dup) continue;
                    const TargetType tt = get_combat_card_target(s, ci, get_card_meta(ci.id));
                    if (!can_play_card_untargeted(s, i)) continue;
                    if (tt == TT_ANY_ENEMY) {
                        int ne = std::min<int>(s.num_enemies, MAX_ENEMIES);
                        for (int t = 0; t < ne; ++t) {
                            if (s.enemies[t].alive && !(s.enemies[t].flags & EF_REVIVING)) mask[1 + i * 6 + t] = 1;
                        }
                    } else {
                        mask[1 + i * 6] = 1;
                    }
                }
                if (s.potions_enabled) {
                    int nslots = std::min<int>(5, p.potion_slots);
                    for (int sl = 0; sl < nslots; ++sl) {
                        if (p.potions[sl] == PotionId::NONE) continue;
                        int base_act = (sl < 3) ? (61 + sl * 6) : (100 + (sl - 3) * 6);
                        for (int t = 0; t < MAX_ENEMIES; ++t) {
                            if (can_use_potion(s, sl, t)) mask[base_act + t] = 1;
                        }
                    }
                }
            }
            break;
        }
        case PHASE_MAP: {
            uint8_t cm = r.map.get_next_col_mask(r.winged_boots_charges > 0);
            for (int c = 0; c < MAP_WIDTH; ++c) {
                if (cm & (1u << c)) mask[E2E_ACT_MAP_START + c] = 1;
            }
            if (cm == 0) mask[E2E_ACT_MAP_START + 3] = 1; // safety fallback
            break;
        }
        case PHASE_ANCIENT:
        case PHASE_EVENT: {
            bool any = false;
            for (int i = 0; i < r.num_event_opts && i < MAX_EVENT_OPTS; ++i) {
                if (r.event_opts[i].enabled) {
                    mask[E2E_ACT_OPT_START + i] = 1;
                    any = true;
                }
            }
            if (!any) mask[E2E_ACT_OPT_START + 0] = 1;
            break;
        }
        case PHASE_CARD_REWARD: {
            for (int i = 0; i < r.num_card_offers && i < 4; ++i) {
                mask[E2E_ACT_OPT_START + i] = 1;
            }
            if (r.card_reward_is_select != 1 || r.num_card_offers == 0) {
                mask[E2E_ACT_OPT_START + 4] = 1; // Skip card reward (disabled for mandatory RoomFullOfCheese / BrainLeech!)
            }
            break;
        }
        case PHASE_SHOP: {
            if (r.in_fake_shop) {
                for (int i = 0; i < 6; ++i) {
                    if (!r.fake_shop_sold[i] && r.fake_shop_cats[i] < kNumRelicCatalog && r.gold >= r.fake_shop_prices[i]) {
                        mask[E2E_ACT_SHOP_START + i] = 1;
                    }
                }
                mask[E2E_ACT_SHOP_START + 14] = 1; // Leave fake shop
                break;
            }
            for (int i = 0; i < 7; ++i) {
                if (!r.shop.cards[i].sold && r.gold >= r.shop.cards[i].price && r.deck_count < MAX_MASTER_DECK) {
                    mask[E2E_ACT_SHOP_START + i] = 1;
                }
            }
            for (int i = 0; i < 3; ++i) {
                if (!r.shop.relics[i].sold && r.gold >= r.shop.relics[i].price) {
                    mask[E2E_ACT_SHOP_START + 7 + i] = 1;
                }
            }
            if (!(r.combat_relic_hi & RF2_SOZU) && r.potions_held < r.potion_slots) {
                for (int i = 0; i < 3; ++i) {
                    if (!r.shop.potions[i].sold && r.gold >= r.shop.potions[i].price) {
                        mask[E2E_ACT_SHOP_START + 10 + i] = 1;
                    }
                }
            }
            if (!r.shop.remove_used_here && r.gold >= r.shop.remove_price && r.deck_count > 1 && run_has_removable_card(r)) {
                mask[E2E_ACT_SHOP_START + 13] = 1;
            }
            mask[E2E_ACT_SHOP_START + 14] = 1; // Leave shop
            break;
        }
        case PHASE_REST_SITE: {
            // Opt 0 = Heal, 1 = Smith, 2 = Lift (Girya), 3 = Dig (Shovel), 4 = Cook (MeatCleaver), 5 = Leave
            if (!(r.rest_used_mask & 1u)) mask[E2E_ACT_OPT_START + 0] = 1;
            bool has_upg = false;
            for (int i = 0; i < r.deck_count; ++i) if (is_card_upgradable_master(r.deck[i])) { has_upg = true; break; }
            if (!(r.rest_used_mask & 2u) && has_upg) mask[E2E_ACT_OPT_START + 1] = 1;
            if (!(r.rest_used_mask & 4u) && (r.combat_relic_hi & RF2_GIRYA) && r.girya_lifts < 3) mask[E2E_ACT_OPT_START + 2] = 1;
            if (!(r.rest_used_mask & 8u) && (r.macro_relic_mask & MRF_SHOVEL)) mask[E2E_ACT_OPT_START + 3] = 1;
            int n_rem = 0;
            for (int i = 0; i < r.deck_count; ++i) if (is_card_removable_master(r.deck[i])) n_rem++;
            if (!(r.rest_used_mask & 16u) && (r.macro_relic_mask & MRF_MEAT_CLEAVER) && n_rem >= 2) mask[E2E_ACT_OPT_START + 4] = 1;
            if (!(r.rest_used_mask & 32u) && (r.combat_relic_hi & RF2_PUMPKIN_CANDLE)) mask[E2E_ACT_OPT_START + 6] = 1;
            bool has_clone = false;
            for (int i = 0; i < r.deck_count; ++i) {
                if (r.deck[i].enchant_id == static_cast<uint8_t>(EnchantId::CLONE)) { has_clone = true; break; }
            }
            if (!(r.rest_used_mask & 64u) && has_clone) mask[E2E_ACT_OPT_START + 7] = 1;
            if (r.rest_used_mask != 0) mask[E2E_ACT_OPT_START + 5] = 1; // Leave after using option (MiniatureTent)
            break;
        }
        case PHASE_TREASURE:
        case PHASE_RELIC_REWARD: {
            mask[E2E_ACT_OPT_START + 0] = 1; // Take relic
            mask[E2E_ACT_OPT_START + 1] = 1; // Skip relic
            break;
        }
        case PHASE_POTION_REWARD: {
            mask[E2E_ACT_POT_REW_START + 0] = 1; // Skip potion
            bool has_empty = false;
            const int legacy_lim = std::min<int>(r.potion_slots, 5);
            for (int i = 0; i < legacy_lim; ++i) {
                if (r.potions[i] == PotionId::NONE) {
                    mask[E2E_ACT_POT_REW_START + 1 + i] = 1;
                    has_empty = true;
                    break; // Only unmask first empty slot when free space exists
                }
            }
            if (!has_empty) {
                for (int i = 0; i < legacy_lim; ++i) {
                    mask[E2E_ACT_POT_REW_START + 1 + i] = 1; // Allow replacing any full slot (slots 5..9 via ACT_EXT_POT_REW_REPLACE_START)!
                }
            }
            break;
        }
        case PHASE_DECK_SELECT: {
            for (int g = 0; g < r.num_deck_groups && g < MAX_DECK_GROUPS && (E2E_ACT_DECK_START + g) < E2E_MAX_ACTIONS; ++g) {
                mask[E2E_ACT_DECK_START + g] = 1;
            }
            if (r.num_deck_groups == 0) mask[E2E_ACT_DECK_START + 0] = 1;
            break;
        }
        default:
            mask[0] = 1;
            break;
    }
}

inline void execute_card_reward_choice(RunState& r, int opt) noexcept {
    const uint8_t sel_mode = r.card_reward_is_select;
    if (sel_mode == 1 && (opt < 0 || opt >= r.num_card_offers) && r.num_card_offers > 0) {
        opt = 0; // Mandatory CardSelectCmd (RoomFullOfCheese / BrainLeech ShareKnowledge) cannot be skipped!
    }
    if (opt >= 0 && opt < r.num_card_offers) {
        const CardOffer co = r.card_offers[opt];
        run_add_card(r, co.id, co.upgraded, co.enchant_id, co.enchant_amt);
        // Multi-pick CardSelectCmd (e.g. RoomFullOfCheese Gorge: pick 2 of 8 distinct Commons without repeats!)
        if (r.card_reward_picks_left > 1 && r.num_card_offers > 1) {
            for (int k = opt + 1; k < r.num_card_offers; ++k) {
                r.card_offers[k - 1] = r.card_offers[k];
            }
            r.num_card_offers--;
            r.card_reward_picks_left--;
            return;
        }
    } else if (sel_mode == 0 && (r.macro_relic_mask & MRF_PAELS_WING)) {
        // Exact sts2.dll PaelsWing: every 2nd sacrificed CardReward (NOT CardSelectCmd!) grants 1 relic!
        r.paels_wing_sacrifices++;
        if (r.paels_wing_sacrifices % 2 == 0) {
            r.pending_relic_rewards = static_cast<uint8_t>(std::min<int>(3, r.pending_relic_rewards + 1));
        }
    }
    r.card_reward_can_reroll = 0;
    r.card_reward_is_select = 0;
    r.card_reward_picks_left = 1;
    advance_after_rewards(r);
}

inline void execute_deck_select_group(RunState& r, int g_raw) noexcept {
    int g = std::clamp(g_raw, 0, std::max(0, static_cast<int>(r.num_deck_groups) - 1));
    if (r.num_deck_groups > 0) {
        int didx = r.deck_groups[g].first_deck_idx;
        if (didx < r.deck_count) {
            switch (r.deck_sel_purpose) {
                case DSEL_UPGRADE:
                    upgrade_master_card_in_place(r.deck[didx]);
                    break;
                case DSEL_REMOVE:
                case DSEL_REMOVE_OPT:
                case DSEL_AMALGAMATE_STRIKE:
                case DSEL_AMALGAMATE_DEFEND:
                    run_remove_deck_idx(r, didx);
                    break;
                case DSEL_PAELS_TOOTH:
                    if (r.paels_tooth_count < 5) {
                        r.paels_tooth_stored[r.paels_tooth_count++] = r.deck[didx];
                    }
                    run_remove_deck_idx(r, didx);
                    break;
                case DSEL_WOOD_CARVING: {
                    CardId dst = r.pending_post_dsel_card;
                    r.pending_post_dsel_card = CardId::NONE;
                    if (dst != CardId::NONE) {
                        run_transform_deck_idx(r, didx, dst, 0);
                    }
                    break;
                }
                case DSEL_TRANSFORM: {
                    CardId new_id = roll_transformed_card(r.deck[didx], r.reward_rng, r.character, r.is_multiplayer != 0);
                    run_transform_deck_idx(r, didx, new_id, 0);
                    break;
                }
                case DSEL_TRANSFORM_UPG: {
                    CardId new_id = roll_transformed_card(r.deck[didx], r.reward_rng, r.character, r.is_multiplayer != 0);
                    uint8_t upg = (get_card_meta(new_id).type == CT_CURSE) ? 0 : 1;
                    run_transform_deck_idx(r, didx, new_id, upg);
                    break;
                }
                case DSEL_DUPLICATE: {
                    MasterCard mc = r.deck[didx];
                    run_add_card(r, mc.id, mc.upgraded, mc.enchant_id, mc.enchant_amt, mc.misc);
                    break;
                }
                case DSEL_ENCHANT:
                    r.deck[didx].enchant_id = r.deck_sel_enchant_id;
                    r.deck[didx].enchant_amt = r.deck_sel_enchant_amt;
                    break;
                case DSEL_CLAWS_MAUL:
                    run_transform_deck_to_maul_claws(r, didx);
                    break;
                default: break;
            }
        }
    }
    if (r.deck_sel_remaining > 1) {
        r.deck_sel_remaining--;
        if (!build_deck_select_groups(r, r.deck_sel_purpose, r.deck_sel_enchant_id)) {
            r.deck_sel_purpose = DSEL_NONE;
            flush_post_dsel_card(r);
            if (r.return_phase == PHASE_MAP || r.reward_return_phase == PHASE_SHOP) advance_after_rewards(r);
            else {
                r.phase = r.return_phase;
                if (r.phase == PHASE_EVENT && r.cur_event_id == 15) {
                    uint8_t next_dish = roll_endless_conveyor_dish(r);
                    r.num_event_opts = 2;
                    r.event_opts[0] = make_endless_conveyor_grab_opt(r, next_dish);
                    r.event_opts[1] = {1, EVFX_LEAVE, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0};
                }
            }
        }
    } else {
        r.deck_sel_purpose = DSEL_NONE;
        flush_post_dsel_card(r);
        if (r.return_phase == PHASE_MAP || r.reward_return_phase == PHASE_SHOP) advance_after_rewards(r);
        else {
            r.phase = r.return_phase;
            if (r.phase == PHASE_EVENT && r.cur_event_id == 15) {
                uint8_t next_dish = roll_endless_conveyor_dish(r);
                r.num_event_opts = 2;
                r.event_opts[0] = make_endless_conveyor_grab_opt(r, next_dish);
                r.event_opts[1] = {1, EVFX_LEAVE, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0};
            }
        }
    }
}

// Advance RunState by 1 unified action (0..191). Returns terminal reward (1.0 on win, 0.0 otherwise;
// pure sparse outcome for gamma=1.0 + BCE Value Head!)
inline float run_step(RunState& r, int32_t action) noexcept {
    if (r.done || r.phase == PHASE_DONE) return 0.0f;
    r.total_steps++;

    // Safety cap against degenerate infinite loops
    if (r.total_steps > 25000) {
        r.done = 1;
        r.won = 0;
        r.phase = PHASE_DONE;
        return 0.0f;
    }

    if (r.phase == PHASE_COMBAT) {
        r.last_step_was_macro = 0;
        r.combat_steps++;
        int32_t cact = std::clamp(action, 0, MAX_COMBAT_ACTIONS - 1);
        bool ok = step_action(r.combat, cact);
        if (!ok && !r.combat.done) {
            if (r.combat.choice.mode != CHOICE_NONE) step_first_legal_choice(r.combat);
            else end_player_turn(r.combat);
        }
        if (r.combat.done) {
            settle_finished_combat(r);
        }
        return (r.done && r.won) ? 1.0f : 0.0f;
    }

    r.last_step_was_macro = 1;
    r.macro_steps++;

    switch (r.phase) {
        case PHASE_MAP: {
            int col = std::clamp(action - E2E_ACT_MAP_START, 0, MAP_WIDTH - 1);
            uint8_t natural_mask = r.map.get_next_col_mask(false);
            uint8_t full_mask = r.map.get_next_col_mask(r.winged_boots_charges > 0);
            if (!(full_mask & (1u << col))) {
                col = full_mask ? __builtin_ctz(full_mask) : (MAP_WIDTH / 2);
            }
            if (!(natural_mask & (1u << col)) && r.winged_boots_charges > 0) {
                r.winged_boots_charges--;
            }
            r.map.cur_row++;
            r.map.cur_col = static_cast<int8_t>(col);
            r.floor++;

            // MawBank +12g per floor climbed while active
            if (r.maw_bank_active) run_gain_gold(r, 12);

            uint8_t pt = r.map.point_type[r.map.cur_row][r.map.cur_col];
            // Resolve ? Unknown room via exact sts2.dll UnknownMapPointOdds
            if (pt == MPT_UNKNOWN) {
                if (r.macro_relic_mask & MRF_PLANISPHERE) run_heal(r, 5);
                // Exact sts2.dll Dowsing quest: after entering 4 ? rooms, transforms via CardCmd.Transform into Abundance (triggers ToxicEgg/LuckyFysh/BingBong!)
                bool dowsing_completing = false;
                for (int di = r.deck_count - 1; di >= 0; --di) {
                    if (r.deck[di].id == CardId::DOWSING) {
                        if (r.deck[di].misc >= 3) dowsing_completing = true;
                        r.deck[di].misc++;
                        if (r.deck[di].misc >= 4) {
                            run_transform_deck_idx(r, di, CardId::ABUNDANCE, 0);
                        }
                    }
                }
                // Exact sts2.dll GoldenCompass & LanternKey (Act 3): Unknown nodes are strictly Events!
                if (((r.macro_relic_mask & MRF_GOLDEN_COMPASS) && r.golden_compass_act == r.act) ||
                    (r.act == 3 && run_has_card(r, CardId::LANTERN_KEY))) {
                    pt = MPT_UNKNOWN;
                } else {
                bool allow_mon = !(r.macro_relic_mask & MRF_JUZU_BRACELET) && !dowsing_completing;
                bool allow_shop = (r.current_room_type != MPT_SHOP); // Exact sts2.dll UnknownMapPointOdds: no consecutive Shop!
                float u = r.event_rng.next_float();
                float cum = 0.0f;
                uint8_t resolved = MPT_UNKNOWN; // Event
                if (allow_mon && r.unk_monster_odds >= 0.0f) {
                    cum += r.unk_monster_odds;
                    if (u <= cum) resolved = MPT_MONSTER;
                }
                if (resolved == MPT_UNKNOWN && r.unk_treasure_odds >= 0.0f) {
                    cum += r.unk_treasure_odds;
                    if (u <= cum) resolved = MPT_TREASURE;
                }
                if (resolved == MPT_UNKNOWN && allow_shop && r.unk_shop_odds >= 0.0f) {
                    cum += r.unk_shop_odds;
                    if (u <= cum) resolved = MPT_SHOP;
                }
                // Update cumulative odds (reset hit, increment unrolled!)
                if (resolved == MPT_MONSTER) r.unk_monster_odds = Sts2MacroConstants::kUnkMonster;
                else if (allow_mon) r.unk_monster_odds += Sts2MacroConstants::kUnkMonster;
                if (resolved == MPT_TREASURE) r.unk_treasure_odds = Sts2MacroConstants::kUnkTreasure;
                else r.unk_treasure_odds += Sts2MacroConstants::kUnkTreasure;
                if (resolved == MPT_SHOP) r.unk_shop_odds = Sts2MacroConstants::kUnkShop;
                else if (allow_shop) r.unk_shop_odds += Sts2MacroConstants::kUnkShop;
                pt = resolved;
                }
            }

            r.current_room_type = pt;
            if (pt == MPT_MONSTER) {
                int enc = pick_act_encounter(r, 0);
                start_run_combat(r, enc, 0);
            } else if (pt == MPT_ELITE) {
                int enc = pick_act_encounter(r, 1);
                start_run_combat(r, enc, 1);
            } else if (pt == MPT_BOSS) {
                int enc = pick_act_encounter(r, 2);
                start_run_combat(r, enc, 2);
            } else if (pt == MPT_SHOP) {
                enter_shop_room(r);
            } else if (pt == MPT_REST_SITE) {
                enter_rest_site(r);
            } else if (pt == MPT_TREASURE) {
                enter_treasure_room(r);
            } else {
                enter_event_room(r);
            }
            break;
        }
        case PHASE_ANCIENT:
        case PHASE_EVENT: {
            int opt_i = std::clamp(action - E2E_ACT_OPT_START, 0, static_cast<int>(r.num_event_opts) - 1);
            if (!r.event_opts[opt_i].enabled) {
                for (int k = 0; k < r.num_event_opts; ++k) if (r.event_opts[k].enabled) { opt_i = k; break; }
            }
            const EventOptionDef opt = r.event_opts[opt_i];
            if (opt.gold_delta < 0) r.gold = static_cast<int16_t>(std::max<int32_t>(0, r.gold + opt.gold_delta));
            else if (opt.gold_delta > 0) run_gain_gold(r, opt.gold_delta);
            if (opt.max_hp_delta > 0) run_gain_max_hp(r, opt.max_hp_delta);
            else if (opt.max_hp_delta < 0) {
                // Exact sts2.dll TabletOfTruth (id=8, pages 0..3): losing >= current MaxHP kills the player!
                if (r.phase == PHASE_EVENT && r.cur_event_id == 8 && r.event_page_step < 4 && -opt.max_hp_delta >= r.max_hp) {
                    r.max_hp = 1;
                    run_lose_hp(r, r.hp);
                } else {
                    r.max_hp = static_cast<int16_t>(std::max<int32_t>(1, r.max_hp + opt.max_hp_delta));
                    r.hp = std::min(r.hp, r.max_hp);
                }
            }
            if (opt.hp_delta > 0) run_heal(r, opt.hp_delta);
            else if (opt.hp_delta < 0) run_lose_hp(r, -opt.hp_delta);
            if (r.done) return 0.0f;
            // Defer penalty curse until AFTER deck selection for REMOVE/TRANSFORM(except Trial Nondescript)/DUPLICATE/REFLECTIONS
            // and AFTER relic obtain for EVFX_GAIN_RELIC (exact sts2.dll order: RelicCmd.Obtain THEN AddCurseToDeck -> LuckyFysh/BookOfFiveRings!).
            const bool is_trial_nondescript = (r.phase == PHASE_EVENT && r.cur_event_id == 35 && opt.effect_kind == EVFX_TRANSFORM_SEL);
            const bool defer_curse = (opt.effect_kind == EVFX_REMOVE_SELECT ||
                                      (opt.effect_kind == EVFX_TRANSFORM_SEL && !is_trial_nondescript) ||
                                      opt.effect_kind == EVFX_DUPLICATE_SEL ||
                                      opt.effect_kind == EVFX_REFLECTIONS ||
                                      opt.effect_kind == EVFX_GAIN_RELIC);
            auto apply_event_curse = [&]() noexcept {
                if (r.phase == PHASE_EVENT && r.cur_event_id == 38 && opt_i == 0 && opt.sub_param == 12) {
                    static constexpr CardId kMuseumCurses[10] = {
                        CardId::CLUMSY, CardId::DEBT, CardId::DECAY, CardId::DOUBT, CardId::GUILTY,
                        CardId::INJURY, CardId::NORMALITY, CardId::REGRET, CardId::SHAME, CardId::WRITHE
                    };
                    run_add_card(r, kMuseumCurses[r.event_rng.next_int(10)], 0);
                    return;
                }
                if (opt.curse_id == CardId::NONE) return;
                run_add_card(r, opt.curse_id, 0);
                // Exact sts2.dll WaterfallOfObviousSecrets (id=53, Beat Up): adds 2x Guilty!
                if (r.phase == PHASE_EVENT && r.cur_event_id == 53 && opt_i == 1 && opt.curse_id == CardId::GUILTY) {
                    run_add_card(r, CardId::GUILTY, 0);
                }
                // Exact sts2.dll ThermaeNonupeipe (id=60, Drink Waters): adds 3x Guilty total!
                if (r.phase == PHASE_EVENT && r.cur_event_id == 60 && opt_i == 2 && opt.curse_id == CardId::GUILTY) {
                    run_add_card(r, CardId::GUILTY, 0);
                    run_add_card(r, CardId::GUILTY, 0);
                }
            };
            if (!defer_curse) apply_event_curse();

            switch (opt.effect_kind) {
                case EVFX_LEAVE:
                    advance_after_rewards(r);
                    break;
                case EVFX_STAT_TRADE:
                    // Exact sts2.dll AbyssalBaths (id=13) multi-page escalating loop: -3, -4, ..., -12, -13, ... HP (unbounded!) vs Exit!
                    if (r.phase == PHASE_EVENT && r.cur_event_id == 13 && opt_i == 0 && opt.param == 1) {
                        r.event_page_step = static_cast<uint8_t>(std::min<int>(250, r.event_page_step + 1));
                        int16_t next_dmg = static_cast<int16_t>(-(3 + static_cast<int>(r.event_page_step)));
                        r.num_event_opts = 2;
                        r.event_opts[0] = {1, EVFX_STAT_TRADE, next_dmg, 2, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 1, 0};
                        r.event_opts[1] = {1, EVFX_LEAVE, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0};
                    } else if (r.phase == PHASE_EVENT && r.cur_event_id == 42 && opt.sub_param == 2) {
                        // Exact sts2.dll SlipperyBridge (id=42): opt 0 removes offered card & exits; opt 1 HoldOn rerolls card w/ escalating HP loss!
                        if (opt_i == 0) {
                            int didx = static_cast<int>(opt.param);
                            if (didx < r.deck_count && r.deck[didx].id == opt.card_id && is_card_removable_master(r.deck[didx])) {
                                run_remove_deck_idx(r, didx);
                            } else {
                                for (int k = 0; k < r.deck_count; ++k) {
                                    if (r.deck[k].id == opt.card_id && is_card_removable_master(r.deck[k])) { run_remove_deck_idx(r, k); break; }
                                }
                            }
                            advance_after_rewards(r);
                        } else {
                            // Exact sts2.dll SlipperyBridge HoldOn: record skipped card index in SkippedRemovals bitmask!
                            int prev_idx = static_cast<int>(r.event_opts[0].param);
                            if (prev_idx >= 0 && prev_idx < 64) r.slippery_skipped_mask |= (1ULL << prev_idx);
                            r.event_page_step = static_cast<uint8_t>(std::min<int>(60, r.event_page_step + 1));
                            int cands[MAX_MASTER_DECK];
                            int nc = 0;
                            for (int k = 0; k < r.deck_count; ++k) {
                                bool skipped = (k < 64) ? ((r.slippery_skipped_mask & (1ULL << k)) != 0) : (k == prev_idx);
                                if (is_card_removable_master(r.deck[k]) && !skipped) cands[nc++] = k;
                            }
                            if (nc == 0) {
                                r.slippery_skipped_mask = 0;
                                for (int k = 0; k < r.deck_count; ++k) {
                                    if (is_card_removable_master(r.deck[k]) && k != prev_idx) cands[nc++] = k;
                                }
                            }
                            if (nc == 0) {
                                for (int k = 0; k < r.deck_count; ++k) if (is_card_removable_master(r.deck[k])) cands[nc++] = k;
                            }
                            if (nc == 0) {
                                advance_after_rewards(r);
                            } else {
                                int pick = cands[r.event_rng.next_int(nc)];
                                int16_t next_dmg = static_cast<int16_t>(-(3 + static_cast<int>(r.event_page_step)));
                                r.num_event_opts = 2;
                                r.event_opts[0] = {1, EVFX_STAT_TRADE, 0, 0, 0, 0xFFFF, r.deck[pick].id, CardId::NONE, 0, 0, static_cast<uint8_t>(pick), 2};
                                r.event_opts[1] = {1, EVFX_STAT_TRADE, next_dmg, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 1, 2};
                            }
                        }
                    } else if (r.phase == PHASE_EVENT && r.cur_event_id == 37 && opt.sub_param == 3) {
                        // Exact sts2.dll DollRoom (id=37) page 2: present 2 or 3 shuffled Doll relics to pick 1!
                        uint16_t dolls[3] = {kCatIdx_DAUGHTER_OF_THE_WIND, kCatIdx_MR_STRUGGLES, kCatIdx_BING_BONG};
                        r.event_rng.unstable_shuffle(dolls, 3);
                        int nc = std::clamp<int>(opt.param, 1, 3);
                        r.num_event_opts = static_cast<uint8_t>(nc);
                        for (int k = 0; k < nc; ++k) {
                            r.event_opts[k] = {1, EVFX_GAIN_RELIC, 0, 0, 0, dolls[k], CardId::NONE, CardId::NONE, 0, 0, 0, 0};
                        }
                    } else if (r.phase == PHASE_EVENT && r.cur_event_id == 45 && opt.sub_param == 4) {
                        // Exact sts2.dll TeaOfDiscourtesy: shuffle 2 Dazed into draw pile next combat!
                        r.tea_discourtesy_left = static_cast<uint8_t>(std::min<int>(5, r.tea_discourtesy_left + 1));
                        advance_after_rewards(r);
                    } else if (r.phase == PHASE_EVENT && r.cur_event_id == 48 && opt.sub_param == 5) {
                        // Exact sts2.dll WelcomeToWongos Leave: downgrade 1 random upgraded card!
                        int upgs[MAX_MASTER_DECK];
                        int nu = 0;
                        for (int k = 0; k < r.deck_count; ++k) if (r.deck[k].upgraded) upgs[nu++] = k;
                        if (nu > 0) r.deck[upgs[r.event_rng.next_int(nu)]].upgraded = 0;
                        advance_after_rewards(r);
                    } else if (r.phase == PHASE_EVENT && r.cur_event_id == 48 && opt.sub_param == 7) {
                        // Exact sts2.dll WongosMysteryTicket (300g): after 5 combats, grants 3 random Relics!
                        r.wongo_ticket_combats_left = 5;
                        advance_after_rewards(r);
                    } else if (r.phase == PHASE_EVENT && r.cur_event_id == 15 && opt.sub_param == 6) {
                        // Exact sts2.dll EndlessConveyor: roll next dish onto belt vs Leave!
                        uint8_t next_dish = roll_endless_conveyor_dish(r);
                        r.num_event_opts = 2;
                        r.event_opts[0] = make_endless_conveyor_grab_opt(r, next_dish);
                        r.event_opts[1] = {1, EVFX_LEAVE, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0};
                    } else if (r.phase == PHASE_EVENT && r.cur_event_id == 56 && opt.sub_param == 8) {
                        // Exact sts2.dll CrystalSphere: run 11x11 minigame w/ 3x3 max-cover heuristic!
                        resolve_crystal_sphere_minigame(r, std::max<int>(1, static_cast<int>(opt.param)));
                        advance_after_rewards(r);
                    } else if (r.phase == PHASE_EVENT && r.cur_event_id == 57 && opt.sub_param == 9) {
                        // Exact sts2.dll FakeMerchant: model chose to browse Fake Shop!
                        r.in_fake_shop = 1;
                        r.phase = PHASE_SHOP;
                    } else if (r.phase == PHASE_EVENT && r.cur_event_id == 59 && opt.sub_param == 10) {
                        // Exact sts2.dll WarHistorianRepy Unlock Chest: consume LanternKey -> 2 OOC Potions + 2 Relics!
                        // In MP: removes ALL LanternKeys on initial choice and NEVER offers a 2nd reward!
                        for (int k = r.deck_count - 1; k >= 0; --k) {
                            if (r.deck[k].id == CardId::LANTERN_KEY) {
                                run_remove_deck_idx(r, k);
                                if (!r.is_multiplayer && r.event_page_step == 0) break;
                            }
                        }
                        push_spec_potion(r, roll_ooc_potion_rng(r.reward_rng, r.character));
                        push_spec_potion(r, roll_ooc_potion_rng(r.reward_rng, r.character));
                        r.pending_relic_rewards = static_cast<uint8_t>(std::min<int>(5, r.pending_relic_rewards + 2));
                        if (!r.is_multiplayer && r.event_page_step == 0 && run_has_card(r, CardId::LANTERN_KEY)) {
                            r.event_page_step = 1;
                            r.num_event_opts = 1;
                            r.event_opts[0] = {1, EVFX_GAIN_RELIC, 0, 0, 0, kCatIdx_HISTORY_COURSE, CardId::NONE, CardId::NONE, 0, 0, 0, 0};
                        } else {
                            advance_after_rewards(r);
                        }
                    } else if (r.phase == PHASE_EVENT && r.cur_event_id == 62 && opt.sub_param == 11) {
                        // Exact sts2.dll v0.115.0 ColorfulPhilosophers: open 3 fixed-rarity CardRewards (3 Common, 3 Uncommon, 3 Rare)
                        // from chosen off-class character pool with CardCreationFlags(17) = NoRarityModification | NoCardPoolModifications!
                        uint8_t ch = static_cast<uint8_t>(std::max<int>(0, std::min<int>(5, static_cast<int>(opt.param))));
                        push_card_reward(r, {0, 0, 0, ch, 3, 2, 2}); // 3 Commons, no_pool_mod
                        push_card_reward(r, {0, 0, 0, ch, 3, 3, 2}); // 3 Uncommons, no_pool_mod
                        push_card_reward(r, {0, 0, 0, ch, 3, 4, 2}); // 3 Rares, no_pool_mod
                        advance_after_rewards(r);
                    } else {
                        advance_after_rewards(r);
                    }
                    break;
                case EVFX_GAIN_RELIC: {
                    // Exact sts2.dll WarHistorianRepy (id=59) Unlock Cage: consume LanternKey -> HistoryCourse!
                    if (r.phase == PHASE_EVENT && r.cur_event_id == 59) {
                        for (int k = r.deck_count - 1; k >= 0; --k) {
                            if (r.deck[k].id == CardId::LANTERN_KEY) {
                                run_remove_deck_idx(r, k);
                                if (!r.is_multiplayer && r.event_page_step == 0) break;
                            }
                        }
                        run_obtain_relic(r, kCatIdx_HISTORY_COURSE);
                        if (!r.is_multiplayer && r.event_page_step == 0 && run_has_card(r, CardId::LANTERN_KEY)) {
                            r.event_page_step = 1;
                            r.num_event_opts = 1;
                            r.event_opts[0] = {1, EVFX_STAT_TRADE, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 2, 10};
                        } else {
                            advance_after_rewards(r);
                        }
                        break;
                    }
                    // Exact sts2.dll RelicTrader (id=49) & RanwidTheElder (id=39 opt 2): remove given relic BEFORE obtaining received relic(s)!
                    if (r.phase == PHASE_EVENT && (r.cur_event_id == 49 || r.cur_event_id == 39) &&
                        opt_i < 3 && r.event_give_relic_cat[opt_i] != 0xFFFF) {
                        run_remove_catalog_relic(r, r.event_give_relic_cat[opt_i]);
                        r.event_give_relic_cat[opt_i] = 0xFFFF;
                    }
                    uint16_t rcat = opt.relic_cat_idx;
                    if (rcat == kCatIdx_WUPPY && r.phase == PHASE_EVENT && r.cur_event_id == 21) {
                        // Exact sts2.dll v0.115.0 WuppyInTrouble: preset Wuppy MaxHp (60 or 30) BEFORE obtain, then add Injury on Opt 0!
                        r.wuppy_max_hp = (opt.param == 30) ? 30 : 60;
                        r.wuppy_hp = r.wuppy_max_hp;
                        run_obtain_relic(r, kCatIdx_WUPPY);
                        apply_event_curse();
                        advance_after_rewards(r);
                        break;
                    }
                    const bool wongo_shop_filter = (r.phase == PHASE_EVENT && r.cur_event_id == 48);
                    if (rcat == 0xFFFF) {
                        if (opt.sub_param == 6) {
                            // Exact sts2.dll TrashHeap: roll strictly from 5 Forgotten relics!
                            rcat = pull_relic_from_pool(r, kTrashHeapRelicPool, kNum_kTrashHeapRelicPool, r.event_rng, false);
                        } else if (opt.sub_param == 7) {
                            // Exact sts2.dll DollRoom Random: pick 1 of 3 Doll relics!
                            static constexpr uint16_t kDolls[3] = {
                                kCatIdx_DAUGHTER_OF_THE_WIND, kCatIdx_MR_STRUGGLES, kCatIdx_BING_BONG
                            };
                            rcat = kDolls[r.event_rng.next_int(3)];
                        } else {
                            // Unknown random relic: roll AFTER choice using public rarity in sub_param (strict No-S/L!)
                            rcat = roll_relic_from_bag(r, r.event_rng, opt.sub_param, wongo_shop_filter);
                        }
                    }
                    if (rcat != 0xFFFF) run_obtain_relic(r, rcat);
                    // Exact sts2.dll Trial Merchant (id=35) & Ranwid Opt 2 (id=39): BOTH relics are direct mandatory RelicCmd.Obtain calls!
                    if (opt.param >= 2) {
                        if (r.phase == PHASE_EVENT && (r.cur_event_id == 35 || r.cur_event_id == 39)) {
                            for (int ex = 1; ex < opt.param; ++ex) {
                                uint16_t rcat2 = roll_relic_from_bag(r, r.event_rng, opt.sub_param, wongo_shop_filter);
                                if (rcat2 != 0xFFFF) run_obtain_relic(r, rcat2);
                            }
                        } else {
                            r.pending_relic_rewards = static_cast<uint8_t>(std::min<int>(3, r.pending_relic_rewards + (opt.param - 1)));
                        }
                    }
                    apply_event_curse();
                    advance_after_rewards(r);
                    break;
                }
                case EVFX_UPGRADE_SELECT:
                    enter_deck_select(r, DSEL_UPGRADE, std::max<uint8_t>(1, opt.param), PHASE_MAP);
                    break;
                case EVFX_REMOVE_SELECT:
                    if (opt.curse_id != CardId::NONE) r.pending_post_dsel_card = opt.curse_id;
                    else if (opt.card_id != CardId::NONE) r.pending_post_dsel_card = opt.card_id;
                    enter_deck_select(r, DSEL_REMOVE, std::max<uint8_t>(1, opt.param), PHASE_MAP);
                    break;
                case EVFX_TRANSFORM_SEL:
                    if (defer_curse && opt.curse_id != CardId::NONE) r.pending_post_dsel_card = opt.curse_id;
                    if (r.phase == PHASE_EVENT && r.cur_event_id == 15 && opt.sub_param == 6) {
                        // Exact sts2.dll EndlessConveyor JellyLiver: transform 1 card, then execute_deck_select_group rolls next dish
                        // (if 0 transformable cards, roll next dish immediately so belt never stalls on JellyLiver!).
                        enter_deck_select(r, DSEL_TRANSFORM, std::max<uint8_t>(1, opt.param), PHASE_EVENT);
                        if (r.phase != PHASE_DECK_SELECT) {
                            uint8_t next_dish = roll_endless_conveyor_dish(r);
                            r.num_event_opts = 2;
                            r.event_opts[0] = make_endless_conveyor_grab_opt(r, next_dish);
                            r.event_opts[1] = {1, EVFX_LEAVE, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0};
                        }
                    } else {
                        enter_deck_select(r, DSEL_TRANSFORM, std::max<uint8_t>(1, opt.param), PHASE_MAP);
                    }
                    break;
                case EVFX_DUPLICATE_SEL:
                    if (opt.curse_id != CardId::NONE) r.pending_post_dsel_card = opt.curse_id;
                    enter_deck_select(r, DSEL_DUPLICATE, std::max<uint8_t>(1, opt.param), PHASE_MAP);
                    break;
                case EVFX_ENCHANT_SELECT:
                    enter_deck_select(r, DSEL_ENCHANT, std::max<uint8_t>(1, opt.param), PHASE_MAP, opt.enchant_id, opt.enchant_amt);
                    break;
                case EVFX_UPGRADE_RAND2:
                    run_upgrade_random_cards(r, CT_NONE, std::max<uint8_t>(1, opt.param), r.event_rng);
                    // Exact sts2.dll TabletOfTruth (id=8) 5-page escalating loop: -3/-6/-12/-24/-(MaxHP-1) MaxHP vs GiveUp!
                    if (r.phase == PHASE_EVENT && r.cur_event_id == 8 && opt_i == 0 && opt.sub_param == 1) {
                        r.event_page_step++;
                        if (r.event_page_step >= 5) {
                            advance_after_rewards(r);
                        } else {
                            int16_t next_loss = (r.event_page_step == 1) ? -6
                                              : (r.event_page_step == 2) ? -12
                                              : (r.event_page_step == 3) ? -24
                                              : static_cast<int16_t>(-std::max<int32_t>(1, static_cast<int32_t>(r.max_hp) - 1));
                            uint8_t next_upg = (r.event_page_step == 4) ? static_cast<uint8_t>(MAX_MASTER_DECK) : 1;
                            r.num_event_opts = 2;
                            r.event_opts[0] = {1, EVFX_UPGRADE_RAND2, 0, next_loss, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, next_upg, 1};
                            r.event_opts[1] = {1, EVFX_LEAVE, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0};
                        }
                    } else if (r.phase == PHASE_EVENT && r.cur_event_id == 15 && opt.sub_param == 6) {
                        // Exact sts2.dll EndlessConveyor SpicySnappy: upgrade 1 random card, then roll next dish!
                        uint8_t next_dish = roll_endless_conveyor_dish(r);
                        r.num_event_opts = 2;
                        r.event_opts[0] = make_endless_conveyor_grab_opt(r, next_dish);
                        r.event_opts[1] = {1, EVFX_LEAVE, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0};
                    } else {
                        advance_after_rewards(r);
                    }
                    break;
                case EVFX_AMALGAMATE: {
                    // Exact sts2.dll Amalgamator.cs: interactively select 2 removable Basic Strikes (param=0) or Defends (param=1), then add Ultimate card!
                    const uint8_t dsel = (opt.param == 0) ? DSEL_AMALGAMATE_STRIKE : DSEL_AMALGAMATE_DEFEND;
                    r.pending_post_dsel_card = opt.card_id;
                    enter_deck_select(r, dsel, 2, PHASE_MAP);
                    if (r.phase != PHASE_DECK_SELECT) advance_after_rewards(r);
                    break;
                }
                case EVFX_REFLECTIONS: {
                    if (opt.param == 0) {
                        // Touch a Mirror: downgrade 2 random upgraded cards, then upgrade 4 random upgradable cards
                        int upg_idxs[MAX_MASTER_DECK];
                        int nu = 0;
                        for (int i = 0; i < r.deck_count; ++i) if (r.deck[i].upgraded) upg_idxs[nu++] = i;
                        r.event_rng.unstable_shuffle(upg_idxs, nu);
                        for (int k = 0; k < 2 && k < nu; ++k) r.deck[upg_idxs[k]].upgraded = 0;
                        run_upgrade_random_cards(r, CT_NONE, 4, r.event_rng);
                    } else {
                        // Shatter: duplicate entire deck (up to MAX_MASTER_DECK - 1), then add Eternal BadLuck curse!
                        int orig_n = r.deck_count;
                        for (int i = 0; i < orig_n && r.deck_count < MAX_MASTER_DECK - 1; ++i) {
                            MasterCard mc = r.deck[i];
                            run_add_card(r, mc.id, mc.upgraded, mc.enchant_id, mc.enchant_amt, mc.misc);
                        }
                        if (opt.curse_id != CardId::NONE) run_add_card(r, opt.curse_id, 0);
                    }
                    advance_after_rewards(r);
                    break;
                }
                case EVFX_LIFT_POTION: {
                    // Exact sts2.dll StoneOfAllTime Lift (param=0) & RanwidTheElder Potion Trade (param=1 -> +1 random relic!):
                    // Consume the pre-rolled visible potion slot `r.event_give_pot_slot` (fallback random held if unset)!
                    int pick = -1;
                    if (r.event_give_pot_slot < r.potion_slots && r.event_give_pot_slot < MAX_POTIONS &&
                        r.potions[r.event_give_pot_slot] != PotionId::NONE) {
                        pick = static_cast<int>(r.event_give_pot_slot);
                    } else {
                        int held[MAX_POTIONS], nh = 0;
                        for (int i = 0; i < r.potion_slots && i < MAX_POTIONS; ++i) {
                            if (r.potions[i] != PotionId::NONE) held[nh++] = i;
                        }
                        if (nh > 0) pick = held[r.event_rng.next_int(nh)];
                    }
                    r.event_give_pot_slot = 255;
                    if (pick >= 0) {
                        r.potions[pick] = PotionId::NONE;
                        run_recount_potions(r);
                        if (opt.param >= 1) {
                            uint16_t rcat = roll_relic_from_bag(r, r.event_rng, 0);
                            if (rcat != 0xFFFF) run_obtain_relic(r, rcat);
                        }
                    }
                    advance_after_rewards(r);
                    break;
                }
                case EVFX_TRANSFORM_BASIC_TO: {
                    // Exact sts2.dll WoodCarvings.cs Bird/Torus: interactively choose 1 Basic removable card to transform into Peck / ToricToughness!
                    r.pending_post_dsel_card = opt.card_id;
                    enter_deck_select(r, DSEL_WOOD_CARVING, 1, PHASE_MAP);
                    if (r.phase != PHASE_DECK_SELECT) advance_after_rewards(r);
                    break;
                }
                case EVFX_TINKER_STEP: {
                    // Exact sts2.dll TinkerTime.cs: Step 1 (sub_param==0) picks card type -> Step 2 offers 2 of 3 riders -> crafts MAD_SCIENCE!
                    const int mtype = std::clamp<int>(static_cast<int>(opt.param), 1, 3);
                    if (opt.sub_param == 0) {
                        uint8_t riders[3];
                        if (mtype == 1) { riders[0] = 1; riders[1] = 2; riders[2] = 3; }      // Sapping, Violence, Choking
                        else if (mtype == 2) { riders[0] = 4; riders[1] = 5; riders[2] = 6; } // Energized, Wisdom, Chaos
                        else { riders[0] = 7; riders[1] = 8; riders[2] = 9; }                 // Expertise, Curious, Improvement
                        r.event_rng.unstable_shuffle(riders, 3);
                        r.event_page_step = 1;
                        r.num_event_opts = 2;
                        r.event_opts[0] = {1, EVFX_TINKER_STEP, 0, 0, 0, 0xFFFF, CardId::MAD_SCIENCE, CardId::NONE, 0, 0, static_cast<uint8_t>(mtype), riders[0]};
                        r.event_opts[1] = {1, EVFX_TINKER_STEP, 0, 0, 0, 0xFFFF, CardId::MAD_SCIENCE, CardId::NONE, 0, 0, static_cast<uint8_t>(mtype), riders[1]};
                    } else {
                        const int rider = static_cast<int>(opt.sub_param);
                        const int val = (mtype == 1) ? 12 : ((mtype == 2) ? 8 : 0);
                        const int16_t card_misc = static_cast<int16_t>(0x4000 | (rider << 10) | (mtype << 8) | (val & 0xFF));
                        run_add_card(r, CardId::MAD_SCIENCE, 0, 0, 0, card_misc);
                        advance_after_rewards(r);
                    }
                    break;
                }
                case EVFX_SCROLL_BUNDLE: {
                    // Exact sts2.dll ScrollBoxes.cs: add all 3 cards of chosen bundle!
                    const int b = (opt.param == 1) ? 1 : 0;
                    for (int k = 0; k < 3; ++k) {
                        if (r.scroll_box_bundles[b][k] != CardId::NONE) {
                            run_add_card(r, r.scroll_box_bundles[b][k], 0);
                        }
                    }
                    std::memset(r.scroll_box_bundles, 0, sizeof(r.scroll_box_bundles));
                    advance_after_rewards(r);
                    break;
                }
                case EVFX_GAIN_CARD: {
                    if (r.phase == PHASE_EVENT && r.cur_event_id == 54 && opt_i < 3) {
                        // Exact sts2.dll TheFutureOfPotions: discard chosen potion -> upgraded 3-card reward of matching rarity & rolled type!
                        uint8_t pslot = r.future_pot_slot[opt_i];
                        if (pslot < r.potion_slots && pslot < MAX_POTIONS && r.potions[pslot] != PotionId::NONE) {
                            r.potions[pslot] = PotionId::NONE;
                            run_recount_potions(r);
                        }
                        push_spec_card_reward(r, r.future_pot_rar[opt_i], r.future_pot_type[opt_i], 1);
                        advance_after_rewards(r);
                        break;
                    }
                    if (opt.card_id != CardId::NONE) {
                        int16_t card_misc = 0;
                        // TinkerTime (id=34): forge authentic MAD_SCIENCE attributes into persistent MasterCard::misc!
                        if (opt.card_id == CardId::MAD_SCIENCE && r.phase == PHASE_EVENT && r.cur_event_id == 34) {
                            const int mtype = 1 + r.event_rng.next_int(3); // 1=Attack, 2=Skill, 3=Power
                            int rider = 0;
                            int val = 0;
                            if (mtype == 1) {
                                val = 12;
                                rider = 1 + r.event_rng.next_int(3); // Exact sts2.dll: Attack riders strictly 1=Sapping, 2=Violence, 3=Choking!
                            } else if (mtype == 2) {
                                val = 8;
                                rider = 4 + r.event_rng.next_int(3); // 4=Energized, 5=Wisdom, 6=Chaos
                            } else {
                                val = 0;
                                rider = 7 + r.event_rng.next_int(3); // 7=Expertise, 8=Curious, 9=Improvement
                            }
                            card_misc = static_cast<int16_t>(0x4000 | (rider << 10) | (mtype << 8) | (val & 0xFF));
                        }
                        run_add_card(r, opt.card_id, 0, 0, 0, card_misc);
                        if (r.phase == PHASE_EVENT && r.cur_event_id == 15 && opt.sub_param == 6) {
                            // Exact sts2.dll EndlessConveyor SeapunkSalad (FeedingFrenzy): roll next dish onto belt!
                            uint8_t next_dish = roll_endless_conveyor_dish(r);
                            r.num_event_opts = 2;
                            r.event_opts[0] = make_endless_conveyor_grab_opt(r, next_dish);
                            r.event_opts[1] = {1, EVFX_LEAVE, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0};
                        } else {
                            advance_after_rewards(r);
                        }
                    } else if (opt.sub_param == EVRC_IC_COMMON) {
                        run_add_card(r, roll_class_card_by_rarity(r.event_rng, 2, r.character), 0);
                        advance_after_rewards(r);
                    } else if (opt.sub_param == EVRC_TRASH_HEAP_CARD) {
                        // Exact sts2.dll TrashHeap: roll strictly from 10 Forgotten cards!
                        run_add_card(r, kTrashHeapCardPool[r.event_rng.next_int(kNum_kTrashHeapCardPool)], 0);
                        advance_after_rewards(r);
                    } else if (opt.sub_param == EVRC_COLORLESS_SINGLE) {
                        // Exact sts2.dll EndlessConveyor FriedEel: add 1 random Colorless card using RegularEncounter base rarity odds!
                        uint8_t rar = roll_card_rarity(r, 0, r.event_rng, /*mutate_offset=*/false, /*use_offset=*/false);
                        run_add_card(r, roll_colorless_card_by_rarity(r.event_rng, rar >= 4 ? 4 : 3, r.is_multiplayer != 0), 0);
                        if (r.phase == PHASE_EVENT && r.cur_event_id == 15) {
                            uint8_t next_dish = roll_endless_conveyor_dish(r);
                            r.num_event_opts = 2;
                            r.event_opts[0] = make_endless_conveyor_grab_opt(r, next_dish);
                            r.event_opts[1] = {1, EVFX_LEAVE, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0};
                        } else {
                            advance_after_rewards(r);
                        }
                    } else if (opt.sub_param == EVRC_IC_POWER) {
                        // Exact sts2.dll InfestedAutomaton Study: roll Class Power rarity via RegularEncounter base odds (incl. MP Class Powers!)
                        uint8_t prar = roll_card_rarity(r, 0, r.event_rng, /*mutate_offset=*/false, /*use_offset=*/false);
                        uint8_t eff_prar = (prar >= 4) ? 4 : 3;
                        const CardId* sp_arr = nullptr;
                        int sp_n = 0;
                        if (r.character == CHAR_SILENT) { sp_arr = (eff_prar == 4) ? kSilPwrRare : kSilPwrUncommon; sp_n = (eff_prar == 4) ? kNum_kSilPwrRare : kNum_kSilPwrUncommon; }
                        else if (r.character == CHAR_FOOL) { sp_arr = (eff_prar == 4) ? kFoolPwrRare : kFoolPwrUncommon; sp_n = (eff_prar == 4) ? kNum_kFoolPwrRare : kNum_kFoolPwrUncommon; }
                        else if (r.character == CHAR_NECROBINDER) { sp_arr = (eff_prar == 4) ? kNecroPwrRare : kNecroPwrUncommon; sp_n = (eff_prar == 4) ? kNum_kNecroPwrRare : kNum_kNecroPwrUncommon; }
                        else if (r.character == CHAR_REGENT) { sp_arr = (eff_prar == 4) ? kRegentPwrRare : kRegentPwrUncommon; sp_n = (eff_prar == 4) ? kNum_kRegentPwrRare : kNum_kRegentPwrUncommon; }
                        else if (r.character == CHAR_DEFECT) { sp_arr = (eff_prar == 4) ? kDefectPwrRare : kDefectPwrUncommon; sp_n = (eff_prar == 4) ? kNum_kDefectPwrRare : kNum_kDefectPwrUncommon; }
                        else { sp_arr = (eff_prar == 4) ? kIcPwrRare : kIcPwrUncommon; sp_n = (eff_prar == 4) ? kNum_kIcPwrRare : kNum_kIcPwrUncommon; }
                        CardId pcands[32];
                        int pcnt = 0;
                        for (int pi = 0; pi < sp_n && pcnt < 32; ++pi) pcands[pcnt++] = sp_arr[pi];
                        if (r.is_multiplayer) {
                            const CardId* mp_arr = nullptr;
                            int mp_n = 0;
                            get_mp_class_cards_by_rarity(r.character, eff_prar, mp_arr, mp_n);
                            for (int pi = 0; pi < mp_n && pcnt < 32; ++pi) {
                                if (get_card_meta(mp_arr[pi]).type == CT_POWER) pcands[pcnt++] = mp_arr[pi];
                            }
                        }
                        CardId pcid = (pcnt > 0) ? pcands[r.event_rng.next_int(pcnt)] : sp_arr[0];
                        uint8_t pupg = roll_card_upgrade(r, eff_prar, r.event_rng);
                        run_add_card(r, pcid, pupg);
                        advance_after_rewards(r);
                    } else if (opt.sub_param == EVRC_IC_ZERO_COST) {
                        // Exact sts2.dll v0.115.0 InfestedAutomaton Touch Core: roll 0-cost class card via RegularEncounter base odds (incl. MP 0-cost cards!)
                        uint8_t zrar = roll_card_rarity(r, 0, r.event_rng, /*mutate_offset=*/false, /*use_offset=*/false);
                        CardId zcands[32];
                        int zcnt = 0;
                        auto add_z = [&](const CardId* arr, int n) {
                            for (int zi = 0; zi < n && zcnt < 32; ++zi) zcands[zcnt++] = arr[zi];
                        };
                        if (r.character == CHAR_SILENT) {
                            static constexpr CardId kSilZeroCommon[4]   = {CardId::ANTICIPATE, CardId::DEFLECT, CardId::PREPARED, CardId::SLICE};
                            static constexpr CardId kSilZeroUncommon[7] = {CardId::BACKSTAB, CardId::CALCULATED_GAMBLE, CardId::ESCAPE_PLAN, CardId::EXPOSE, CardId::HIDDEN_DAGGERS, CardId::PRECISE_CUT, CardId::SIDESTEP};
                            static constexpr CardId kSilZeroRare[3]     = {CardId::ADRENALINE, CardId::ASSASSINATE, CardId::GRAND_FINALE};
                            if (zrar >= 4) add_z(kSilZeroRare, 3); else if (zrar == 3) add_z(kSilZeroUncommon, 7); else add_z(kSilZeroCommon, 4);
                        } else if (r.character == CHAR_FOOL) {
                            static constexpr CardId kFoolZeroCommon[4]   = {CardId::MOURNING_BLOW, CardId::NOCK, CardId::QUICK_SHOT, CardId::RECALL};
                            static constexpr CardId kFoolZeroUncommon[9] = {CardId::LOCKED_IN, CardId::RHYTHM_STRIKE, CardId::STEADY_CADENCE, CardId::UPROOT, CardId::VIOLENT_CHORD, CardId::VITRIOL, CardId::WAH_CHO, CardId::WHISTLING_ARROWS, CardId::WREST};
                            static constexpr CardId kFoolZeroRare[2]     = {CardId::ENCORE, CardId::SHOW_OFF};
                            if (zrar >= 4) add_z(kFoolZeroRare, 2); else if (zrar == 3) add_z(kFoolZeroUncommon, 9); else add_z(kFoolZeroCommon, 4);
                        } else if (r.character == CHAR_NECROBINDER) {
                            static constexpr CardId kNecroZeroCommon[2]   = {CardId::POKE, CardId::WISP};
                            static constexpr CardId kNecroZeroUncommon[3] = {CardId::DEATH_MARCH, CardId::FETCH, CardId::RIGHT_HAND_HAND};
                            static constexpr CardId kNecroZeroRare[5]     = {CardId::MISERY, CardId::NEUROSURGE, CardId::OBLIVION, CardId::SHARED_FATE, CardId::UNDEATH};
                            if (zrar >= 4) add_z(kNecroZeroRare, 5); else if (zrar == 3) add_z(kNecroZeroUncommon, 3); else add_z(kNecroZeroCommon, 2);
                        } else if (r.character == CHAR_REGENT) {
                            static constexpr CardId kRegentZeroCommon[4]   = {CardId::ASTRAL_PULSE, CardId::CLOAK_OF_STARS, CardId::COLLISION_COURSE, CardId::KNOW_THY_PLACE};
                            static constexpr CardId kRegentZeroUncommon[9] = {CardId::ALIGNMENT, CardId::GAMMA_BLAST, CardId::LUNAR_BLAST, CardId::MONOLOGUE, CardId::PARTICLE_WALL, CardId::QUASAR, CardId::RADIATE, CardId::ROYAL_GAMBLE, CardId::STARDUST};
                            static constexpr CardId kRegentZeroRare[4]     = {CardId::BIG_BANG, CardId::COMET, CardId::DECISIONS_DECISIONS, CardId::MAKE_IT_SO};
                            if (zrar >= 4) add_z(kRegentZeroRare, 4); else if (zrar == 3) add_z(kRegentZeroUncommon, 9); else add_z(kRegentZeroCommon, 4);
                        } else if (r.character == CHAR_DEFECT) {
                            static constexpr CardId kDefectZeroCommon[6]   = {CardId::BEAM_CELL, CardId::BOOST_AWAY, CardId::CLAW, CardId::GO_FOR_THE_EYES, CardId::HOTFIX, CardId::TURBO};
                            static constexpr CardId kDefectZeroUncommon[5] = {CardId::BOOT_SEQUENCE, CardId::CHILL, CardId::FTL, CardId::OVERCLOCK, CardId::TESLA_COIL};
                            static constexpr CardId kDefectZeroRare[4]     = {CardId::HELIX_DRILL, CardId::MODDED, CardId::REBOOT, CardId::SUPERCRITICAL};
                            if (zrar >= 4) add_z(kDefectZeroRare, 4); else if (zrar == 3) add_z(kDefectZeroUncommon, 5); else add_z(kDefectZeroCommon, 6);
                        } else {
                            static constexpr CardId kIcZeroCommon[1]   = {CardId::ANGER};
                            static constexpr CardId kIcZeroUncommon[5] = {CardId::BATTLE_TRANCE, CardId::BLOODLETTING, CardId::BULLY, CardId::RAGE, CardId::SPITE};
                            static constexpr CardId kIcZeroRare[4]     = {CardId::BRAND, CardId::OFFERING, CardId::PACTS_END, CardId::PRIMAL_FORCE};
                            if (zrar >= 4) add_z(kIcZeroRare, 4); else if (zrar == 3) add_z(kIcZeroUncommon, 5); else add_z(kIcZeroCommon, 1);
                        }
                        if (r.is_multiplayer && (zrar == 3 || zrar >= 4)) {
                            const CardId* mp_arr = nullptr;
                            int mp_n = 0;
                            get_mp_class_cards_by_rarity(r.character, (zrar >= 4) ? 4 : 3, mp_arr, mp_n);
                            for (int zi = 0; zi < mp_n && zcnt < 32; ++zi) {
                                const CardMeta zm = get_card_meta(mp_arr[zi]);
                                if (zm.cost == 0 && !(zm.meta_flags & CMF_XCOST)) zcands[zcnt++] = mp_arr[zi];
                            }
                        }
                        CardId zcid = (zcnt > 0) ? zcands[r.event_rng.next_int(zcnt)] : CardId::ANGER;
                        uint8_t zupg = roll_card_upgrade(r, zrar, r.event_rng);
                        run_add_card(r, zcid, zupg);
                        advance_after_rewards(r);
                    } else if (opt.sub_param == EVRC_COLORLESS_REWARD) {
                        populate_card_reward(r, 0, false, true, 3, false);
                    } else if (opt.sub_param == EVRC_RARE_REWARD) {
                        // Exact sts2.dll WaterfallOfObviousSecrets (id=53, Negotiate -70g): adds 1 random Rare class card directly!
                        if (r.phase == PHASE_EVENT && r.cur_event_id == 53) {
                            run_add_card(r, roll_class_card_by_rarity(r.event_rng, 4, r.character, r.is_multiplayer != 0), 0);
                            advance_after_rewards(r);
                        } else {
                            populate_card_reward(r, 2, true, false, 3, false);
                        }
                    } else if (opt.sub_param == EVRC_COMMON_REWARD) {
                        // Exact sts2.dll RoomFullOfCheese.cs:512-514: 8 distinct Commons, mandatory pick 2 without repeats!
                        populate_card_reward(r, 0, false, false, 8, false, 2, false, /*select_mode=*/1);
                        r.card_reward_picks_left = static_cast<uint8_t>(std::max<int>(1, static_cast<int>(opt.param)));
                    } else if (opt.sub_param == EVRC_CARD_REWARD_4) {
                        // Exact sts2.dll BrainLeech.cs:19 ShareKnowledge: 5 distinct cards, mandatory pick 1!
                        populate_card_reward(r, 0, false, false, 5, false, 0, false, /*select_mode=*/1);
                    } else {
                        int n_rew = std::max<int>(1, static_cast<int>(opt.param));
                        for (int k = 1; k < n_rew; ++k) {
                            push_card_reward(r, {0, 0, 0, 255, 0, 0, 0});
                        }
                        populate_card_reward(r, 0, false, false, 3, false);
                    }
                    break;
                }
                case EVFX_GAIN_POTION: {
                    if (!(r.combat_relic_hi & RF2_SOZU)) {
                        int cnt = std::max<uint8_t>(1, opt.param);
                        for (int k = 0; k < cnt; ++k) {
                            PotionId pid = (opt.sub_param == 1)
                                ? PotionId::FOUL_POTION
                                : (opt.sub_param == 2)
                                    ? ((r.character == CHAR_SILENT)
                                        ? kSilentPotionPoolUncommon[r.reward_rng.next_int(kNum_kSilentPotionPoolUncommon)]
                                        : (r.character == CHAR_FOOL)
                                            ? kFoolPotionPoolUncommon[r.reward_rng.next_int(kNum_kFoolPotionPoolUncommon)]
                                            : (r.character == CHAR_NECROBINDER)
                                                ? kNecroPotionPoolUncommon[r.reward_rng.next_int(kNum_kNecroPotionPoolUncommon)]
                                                : (r.character == CHAR_REGENT)
                                                    ? kRegentPotionPoolUncommon[r.reward_rng.next_int(kNum_kRegentPotionPoolUncommon)]
                                                    : (r.character == CHAR_DEFECT)
                                                        ? kDefectPotionPoolUncommon[r.reward_rng.next_int(kNum_kDefectPotionPoolUncommon)]
                                                        : kPotionPoolUncommon[r.reward_rng.next_int(kNum_kPotionPoolUncommon)])
                                    : (opt.sub_param == 3)
                                        ? PotionId::GLOWWATER_POTION
                                        : (r.cur_event_id == 11
                                            ? roll_random_potion(r.reward_rng, nullptr, r.character)
                                            : roll_uniform_ooc_potion(r.reward_rng, r.character));
                            // If potion belt is full, queue as interactive PHASE_POTION_REWARD so model can Replace/Skip!
                            if (!run_add_potion_if_space(r, pid)) {
                                push_spec_potion(r, pid);
                            }
                        }
                    }
                    if (r.phase == PHASE_EVENT && r.cur_event_id == 15 && opt.sub_param == 6) {
                        // Exact sts2.dll EndlessConveyor SuspiciousCondiment: roll next dish onto belt!
                        uint8_t next_dish = roll_endless_conveyor_dish(r);
                        r.num_event_opts = 2;
                        r.event_opts[0] = make_endless_conveyor_grab_opt(r, next_dish);
                        r.event_opts[1] = {1, EVFX_LEAVE, 0, 0, 0, 0xFFFF, CardId::NONE, CardId::NONE, 0, 0, 0, 0};
                        if (r.pending_spec_pot_cnt > 0) {
                            r.reward_return_phase = PHASE_EVENT;
                            advance_after_rewards(r);
                        }
                    } else {
                        advance_after_rewards(r);
                    }
                    break;
                }
                case EVFX_EVENT_COMBAT: {
                    r.pending_event_combat_relic = 0;
                    r.event_combat_tag = 0;
                    // Exact sts2.dll DenseVegetation (id=2, Rest): triggers MimicRestSiteHeal relics (StoneHumidifier +5 MaxHP,
                    // DreamCatcher +1 card reward preserved across combat, TinyMailbox 2 potions, NOT VenerableTeaSet!) -> 4x Wrigglers!
                    if (r.phase == PHASE_EVENT && r.cur_event_id == 2 && opt.param == 1) {
                        if (r.macro_relic_mask & MRF_STONE_HUMIDIFIER) run_gain_max_hp(r, 5);
                        if (r.macro_relic_mask & MRF_DREAM_CATCHER) r.pending_event_combat_relic |= 4u;
                        if ((r.macro_relic_mask & MRF_TINY_MAILBOX) && !(r.combat_relic_hi & RF2_SOZU)) {
                            for (int tm = 0; tm < 2; ++tm) {
                                PotionId tpid = roll_random_potion(r.reward_rng, nullptr, r.character);
                                if (!run_add_potion_if_space(r, tpid)) push_spec_potion(r, tpid);
                            }
                        }
                        start_run_combat(r, 9, /*room_kind=*/0, /*event_combat_mode=*/1);
                    } else if (opt.param >= 3 && opt.param <= 5) {
                        // Exact sts2.dll BattlewornDummy (id=55): 3-turn DPS check against BattleFriendV1/V2/V3!
                        r.event_combat_tag = opt.param;
                        start_run_combat(r, 70, /*room_kind=*/0, opt.param);
                    } else if (opt.param == 6) {
                        // Exact sts2.dll FakeMerchant (id=57): throw 1 FoulPotion -> fight FakeMerchantMonster!
                        for (int i = 0; i < r.potion_slots && i < MAX_POTIONS; ++i) {
                            if (r.potions[i] == PotionId::FOUL_POTION) {
                                r.potions[i] = PotionId::NONE;
                                run_recount_potions(r);
                                break;
                            }
                        }
                        r.event_combat_tag = 6;
                        start_run_combat(r, 48, /*room_kind=*/0, 6);
                    } else if (opt.param == 7) {
                        // Exact sts2.dll TheLanternKey (id=58): fight MysteriousKnight -> LanternKey Quest card!
                        r.event_combat_tag = 7;
                        start_run_combat(r, 48, /*room_kind=*/0, 7);
                    } else if (opt.param == 2) {
                        // Exact sts2.dll PunchOff (id=52): 2x PunchConstruct (room_kind=0 NOT Elite!), bonus Relic + Potion!
                        r.pending_event_combat_relic = 3u; // bit0=Relic, bit1=Potion
                        start_run_combat(r, 35, /*room_kind=*/0, /*event_combat_mode=*/2);
                    } else {
                        int enc = pick_act_encounter(r, 0);
                        start_run_combat(r, enc, 0, 0);
                    }
                    break;
                }
                default:
                    advance_after_rewards(r);
                    break;
            }
            break;
        }
        case PHASE_CARD_REWARD: {
            int opt = action - E2E_ACT_OPT_START;
            // E2E_ACT_OPT_START + 4 is ALWAYS Skip (offers 4..7 use ACT_EXT_CARD_TAKE_START + 4..7)!
            execute_card_reward_choice(r, (opt >= 4) ? -1 : opt);
            break;
        }
        case PHASE_SHOP: {
            int sact = action - E2E_ACT_SHOP_START;
            if (r.in_fake_shop) {
                if (sact == 14 || sact < 0 || sact > 14) {
                    r.in_fake_shop = 0;
                    advance_after_rewards(r);
                    break;
                }
                if (sact >= 0 && sact < 6 && !r.fake_shop_sold[sact] &&
                    r.fake_shop_cats[sact] < kNumRelicCatalog && r.gold >= r.fake_shop_prices[sact]) {
                    r.gold = static_cast<int16_t>(std::max<int32_t>(0, r.gold - r.fake_shop_prices[sact]));
                    r.maw_bank_active = 0;
                    r.fake_shop_sold[sact] = 1;
                    run_obtain_relic(r, r.fake_shop_cats[sact]);
                }
                break;
            }
            if (sact == 14 || sact < 0 || sact > 14) {
                advance_after_rewards(r);
                break;
            }
            auto spend_shop_gold = [&](int16_t cost) {
                r.gold = static_cast<int16_t>(std::max<int32_t>(0, r.gold - cost));
                r.maw_bank_active = 0; // MawBank deactivates upon spending gold at Shop!
            };
            if (sact >= 0 && sact < 7) {
                auto& sc = r.shop.cards[sact];
                if (!sc.sold && r.gold >= sc.price) {
                    spend_shop_gold(sc.price);
                    run_add_card(r, sc.id, sc.upgraded, sc.enchant_id, sc.enchant_amt);
                    if (r.macro_relic_mask & MRF_THE_COURIER) {
                        CardType wt = (sact < 2) ? CT_ATTACK : ((sact < 4) ? CT_SKILL : ((sact == 4) ? CT_POWER : CT_NONE));
                        populate_shop_card_slot(r, sact, sact >= 5, wt, sact == 5 ? 3 : (sact == 6 ? 4 : 0));
                    } else {
                        sc.sold = 1;
                    }
                }
            } else if (sact >= 7 && sact < 10) {
                int ri = sact - 7;
                auto& sr = r.shop.relics[ri];
                if (!sr.sold && r.gold >= sr.price) {
                    spend_shop_gold(sr.price);
                    uint16_t bought = sr.catalog_idx;
                    sr.sold = 1;
                    run_obtain_relic(r, bought);
                    // Exact sts2.dll: buying MembershipCard/Eggs/FresnelLens updates remaining shop items immediately,
                    // and TheCourier refills relics too!
                    if (r.macro_relic_mask & MRF_THE_COURIER) {
                        populate_shop_relic_slot(r, ri, /*is_courier_restock=*/true);
                    }
                    reprice_shop_inventory(r);
                    // Exact sts2.dll: Orrery (5 card rewards), Cauldron (5 potion rewards), & DollysMirror
                    // resolve IMMEDIATELY mid-shop and return cleanly to PHASE_SHOP!
                    if (r.pending_deck_sel_purpose != DSEL_NONE || r.pending_card_rewards > 0 ||
                        r.pending_potion_rewards > 0 || r.pending_relic_rewards > 0 ||
                        r.offered_potion != PotionId::NONE) {
                        r.reward_return_phase = PHASE_SHOP;
                        advance_after_rewards(r);
                    }
                }
            } else if (sact >= 10 && sact < 13) {
                int pi = sact - 10;
                auto& sp = r.shop.potions[pi];
                if (!sp.sold && r.gold >= sp.price && run_add_potion_if_space(r, sp.id)) {
                    spend_shop_gold(sp.price);
                    if (r.macro_relic_mask & MRF_THE_COURIER) {
                        populate_shop_potion_slot(r, pi);
                    } else {
                        sp.sold = 1;
                    }
                }
            } else if (sact == 13) {
                if (!r.shop.remove_used_here && r.gold >= r.shop.remove_price && r.deck_count > 1 && run_has_removable_card(r)) {
                    spend_shop_gold(r.shop.remove_price);
                    r.shop.remove_used_here = 1;
                    r.removals_used++;
                    enter_deck_select(r, DSEL_REMOVE, 1, PHASE_SHOP);
                }
            }
            break;
        }
        case PHASE_REST_SITE: {
            int opt = action - E2E_ACT_OPT_START;
            const bool multi = (r.macro_relic_mask & MRF_MINIATURE_TENT) != 0;
            if (opt == 5) {
                advance_after_rewards(r);
                break;
            }
            if (opt == 0 && !(r.rest_used_mask & 1u)) {
                r.rest_used_mask |= 1u;
                int32_t heal_amt = static_cast<int32_t>(std::floor(static_cast<double>(r.max_hp) * Sts2MacroConstants::kRestHealFrac));
                if (r.macro_relic_mask & MRF_REGAL_PILLOW) heal_amt += 15;
                run_heal(r, heal_amt);
                if (r.macro_relic_mask & MRF_STONE_HUMIDIFIER) run_gain_max_hp(r, 5);
                if (r.combat_relic_lo & RF_VENERABLE_TEA_SET) r.tea_set_ready = 1;
                // Exact sts2.dll TinyMailbox: adds 2 PotionRewards on Rest Site Heal!
                if ((r.macro_relic_mask & MRF_TINY_MAILBOX) && !(r.combat_relic_hi & RF2_SOZU)) {
                    r.pending_potion_rewards = static_cast<uint8_t>(std::min<int>(5, r.pending_potion_rewards + 2));
                }
                if (r.macro_relic_mask & MRF_DREAM_CATCHER) {
                    // Exact sts2.dll DreamCatcher: RegularEncounter odds w/ card_rare_offset, NO LastingCandy!
                    push_card_reward(r, {5, 0, 0, 255, 0, 0, 0});
                }
                if (!multi) advance_after_rewards(r);
            } else if (opt == 1 && !(r.rest_used_mask & 2u)) {
                r.rest_used_mask |= 2u;
                enter_deck_select(r, DSEL_UPGRADE, 1, multi ? PHASE_REST_SITE : PHASE_MAP);
            } else if (opt == 2 && !(r.rest_used_mask & 4u) && (r.combat_relic_hi & RF2_GIRYA) && r.girya_lifts < 3) {
                r.rest_used_mask |= 4u;
                r.girya_lifts++;
                if (!multi) advance_after_rewards(r);
            } else if (opt == 3 && !(r.rest_used_mask & 8u) && (r.macro_relic_mask & MRF_SHOVEL)) {
                r.rest_used_mask |= 8u;
                r.pending_relic_rewards++;
                if (!multi) advance_after_rewards(r);
            } else if (opt == 4 && !(r.rest_used_mask & 16u) && (r.macro_relic_mask & MRF_MEAT_CLEAVER)) {
                int n_rem = 0;
                for (int i = 0; i < r.deck_count; ++i) if (is_card_removable_master(r.deck[i])) n_rem++;
                if (n_rem >= 2) {
                    r.rest_used_mask |= 16u;
                    run_gain_max_hp(r, 5); // Exact sts2.dll CookRestSiteOption: remove 2 removable cards -> +5 MaxHP!
                    enter_deck_select(r, DSEL_REMOVE, 2, multi ? PHASE_REST_SITE : PHASE_MAP);
                } else {
                    advance_after_rewards(r);
                }
            } else if (opt == 6 && !(r.rest_used_mask & 32u) && (r.combat_relic_hi & RF2_PUMPKIN_CANDLE)) {
                // Exact sts2.dll KindleRestSiteOption: adds +5 lit combats to PumpkinCandle!
                r.rest_used_mask |= 32u;
                r.pumpkin_candle_left = static_cast<uint8_t>(std::min<int>(25, r.pumpkin_candle_left + 5));
                if (!multi) advance_after_rewards(r);
            } else if (opt == 7 && !(r.rest_used_mask & 64u)) {
                // Exact sts2.dll CloneRestSiteOption (v0.114.0): duplicates ALL Clone-enchanted cards in deck!
                r.rest_used_mask |= 64u;
                const int orig_n = r.deck_count;
                for (int di = 0; di < orig_n && r.deck_count < MAX_MASTER_DECK; ++di) {
                    if (r.deck[di].enchant_id == static_cast<uint8_t>(EnchantId::CLONE)) {
                        MasterCard mc = r.deck[di];
                        run_add_card(r, mc.id, mc.upgraded, mc.enchant_id, mc.enchant_amt, mc.misc);
                    }
                }
                if (!multi) advance_after_rewards(r);
            } else {
                advance_after_rewards(r);
            }
            break;
        }
        case PHASE_TREASURE:
        case PHASE_RELIC_REWARD: {
            int opt = action - E2E_ACT_OPT_START;
            if (opt == 0 && r.offered_relic_cat != 0xFFFF) {
                uint16_t picked_cat = r.offered_relic_cat;
                bool is_wax = (r.offered_relic_is_wax != 0);
                run_obtain_relic(r, picked_cat);
                if (is_wax && r.toy_box_wax_count < 5) {
                    r.toy_box_wax_cats[r.toy_box_wax_count++] = picked_cat;
                }
            }
            r.offered_relic_cat = 0xFFFF;
            r.offered_relic_is_wax = 0;
            advance_after_rewards(r);
            break;
        }
        case PHASE_POTION_REWARD: {
            int pact = action - E2E_ACT_POT_REW_START;
            if (pact >= 1 && pact <= r.potion_slots && pact <= MAX_POTIONS && r.offered_potion != PotionId::NONE) {
                r.potions[pact - 1] = r.offered_potion;
                run_recount_potions(r);
            }
            r.offered_potion = PotionId::NONE;
            advance_after_rewards(r);
            break;
        }
        case PHASE_DECK_SELECT: {
            execute_deck_select_group(r, action - E2E_ACT_DECK_START);
            break;
        }
        default:
            r.done = 1;
            r.phase = PHASE_DONE;
            break;
    }

    return (r.done && r.won) ? 1.0f : 0.0f;
}


inline uint16_t run_compute_event_relic_mask(const RunState& r) noexcept {
    if (r.phase == PHASE_COMBAT && !r.done) return r.combat.player.event_relic_mask;
    uint16_t erf = 0;
    if (run_has_catalog_relic(r, kCatIdx_OBSIDIAN_VICE))        erf |= ERF_OBSIDIAN_VICE;
    if (run_has_catalog_relic(r, kCatIdx_THUMBSCREW))           erf |= ERF_THUMBSCREW;
    if (run_has_catalog_relic(r, kCatIdx_TORMENTOUS_COLLAR))    erf |= ERF_TORMENTOUS_COLLAR;
    if (run_has_catalog_relic(r, kCatIdx_DAUGHTER_OF_THE_WIND)) erf |= ERF_DAUGHTER_OF_THE_WIND;
    if (run_has_catalog_relic(r, kCatIdx_MR_STRUGGLES))         erf |= ERF_MR_STRUGGLES;
    if (run_has_catalog_relic(r, kCatIdx_LOST_WISP))            erf |= ERF_LOST_WISP;
    if (run_has_catalog_relic(r, kCatIdx_FORGOTTEN_SOUL))       erf |= ERF_FORGOTTEN_SOUL;
    if (run_has_catalog_relic(r, kCatIdx_MIGHTY_WINGS))         erf |= ERF_MIGHTY_WINGS;
    if (r.bone_tea_left > 0)                                    erf |= ERF_BONE_TEA_ACTIVE;
    if (r.ember_tea_left > 0)                                   erf |= ERF_EMBER_TEA_ACTIVE;
    if (r.tea_discourtesy_left > 0)                             erf |= ERF_TEA_DISCOURTESY;
    if (run_has_catalog_relic(r, kCatIdx_FAKE_ANCHOR))          erf |= ERF_FAKE_ANCHOR;
    if (run_has_catalog_relic(r, kCatIdx_FAKE_BLOOD_VIAL))      erf |= ERF_FAKE_BLOOD_VIAL;
    if (run_has_catalog_relic(r, kCatIdx_FAKE_ORICHALCUM))      erf |= ERF_FAKE_ORICHALCUM;
    if (run_has_catalog_relic(r, kCatIdx_FAKE_SNECKO_EYE))      erf |= ERF_FAKE_SNECKO_EYE;
    if (run_has_catalog_relic(r, kCatIdx_FAKE_STRIKE_DUMMY))    erf |= ERF_FAKE_STRIKE_DUMMY;
    return erf;
}

inline bool is_potion_usable_ooc(PotionId pid, const RunState& r) noexcept {
    if (pid == PotionId::BLOOD_POTION || pid == PotionId::AMBERGRIS) return r.hp < r.max_hp;
    if (pid == PotionId::FRUIT_JUICE) return true;
    if (pid == PotionId::ENTROPIC_BREW) return !(r.combat_relic_hi & RF2_SOZU);
    return false;
}

inline bool phase_allows_ooc_potion(uint8_t phase) noexcept {
    return phase == PHASE_MAP || phase == PHASE_SHOP || phase == PHASE_REST_SITE;
}

// Lookup primary boss MonsterId for a given biome + boss index in kBiomeEncounters
inline MonsterId get_act_boss_monster_id(uint8_t biome, uint8_t boss_idx) noexcept {
    const BiomeEncounterPool& bp = kBiomeEncounters[biome < 4 ? biome : 0];
    int enc = static_cast<int>(bp.boss[boss_idx % std::max<uint8_t>(1, bp.num_boss)]);
    if (enc < 0 || enc >= kNumExactEncounters) return MonsterId::NONE;
    const ExactEncounterDef& ed = kExactEncounters[enc];
    if (ed.num_enemies == 0) return MonsterId::NONE;
    // Primary boss is always last slot in multi-part bosses (THE_KIN_BOSS->KIN_PRIEST, QUEEN_BOSS->QUEEN, KAISER_CRAB->ROCKET)
    return static_cast<MonsterId>(ed.monster_ids[ed.num_enemies - 1]);
}

// ============================================================================
// E2E v2 Unified Step Function (supports OOC potions, extended DeckSelect/Choices,
// consecutive DoubleBoss Practice, and AlphaDefect Milestone vs Pure Win rewards!)
// ============================================================================
struct StepResult {
    float   rew_win = 0.0f;     // STRICTLY pure 0/1 terminal win reward (full runs only!)
    float   rew_mile = 0.0f;    // AlphaDefect milestone reward (fed ONLY to V_mile / A_mile!)
    uint8_t combat_ended = 0;   // 1 if a combat fight ended on this step (fight boundary for Semi-MDP GAE!)
    uint8_t combat_won = 0;     // 1 if that ended combat was won
    int16_t combat_end_hp = 0;  // Exact post-combat HP before any DoubleBoss Boss-2 start-of-combat heal
    int16_t combat_end_max_hp = 1;
};

inline StepResult run_step_ext(RunState& r, int32_t env_action) noexcept {
    StepResult res{};
    if (r.done || r.phase == PHASE_DONE) return res;

    const uint8_t prev_act = r.act;
    const uint8_t prev_floor = r.floor;
    const uint8_t prev_boss_stage = r.boss_stage;

    // 1. Out-of-Combat Potion Drink / Discard (Map / Shop / Rest)
    if (env_action >= ACT_EXT_OOC_DRINK_START && env_action < ACT_EXT_OOC_DRINK_START + MAX_POTIONS) {
        r.total_steps++;
        r.last_step_was_macro = 1;
        r.macro_steps++;
        int sl = env_action - ACT_EXT_OOC_DRINK_START;
        if (phase_allows_ooc_potion(r.phase) && sl >= 0 && sl < r.potion_slots && sl < MAX_POTIONS) {
            PotionId pid = r.potions[sl];
            if (is_potion_usable_ooc(pid, r)) {
                r.potions[sl] = PotionId::NONE;
                run_recount_potions(r);
                if (pid == PotionId::BLOOD_POTION) {
                    int32_t heal_amt = std::max<int32_t>(1, (static_cast<int32_t>(r.max_hp) * 20) / 100);
                    run_heal(r, heal_amt);
                } else if (pid == PotionId::AMBERGRIS) {
                    int32_t heal_amt = std::max<int32_t>(1, static_cast<int32_t>(r.max_hp) / 2);
                    run_heal(r, heal_amt);
                } else if (pid == PotionId::FRUIT_JUICE) {
                    run_gain_max_hp(r, 5);
                } else if (pid == PotionId::ENTROPIC_BREW && !(r.combat_relic_hi & RF2_SOZU)) {
                    for (int i = 0; i < r.potion_slots && i < MAX_POTIONS; ++i) {
                        if (r.potions[i] == PotionId::NONE) {
                            r.potions[i] = roll_ooc_potion_rng(r.reward_rng, r.character);
                        }
                    }
                    run_recount_potions(r);
                }
            }
        }
        return res;
    }

    if (env_action >= ACT_EXT_OOC_DISCARD_START && env_action < ACT_EXT_OOC_DISCARD_START + MAX_POTIONS) {
        r.total_steps++;
        r.last_step_was_macro = 1;
        r.macro_steps++;
        int sl = env_action - ACT_EXT_OOC_DISCARD_START;
        if (phase_allows_ooc_potion(r.phase) && sl >= 0 && sl < r.potion_slots && sl < MAX_POTIONS &&
            r.potions[sl] != PotionId::NONE) {
            r.potions[sl] = PotionId::NONE;
            run_recount_potions(r);
            if (!r.is_combat_practice) res.rew_mile -= 0.1f; // Wasteful discard penalty ONLY on V_mile!
        }
        return res;
    }

    if (r.phase == PHASE_REST_SITE && env_action == ACT_EXT_REST_HATCH) {
        // Exact sts2.dll RestSiteDecision.Hatch / Byrdpip.AfterObtained: CardCmd.Transform every ByrdonisEgg -> ByrdSwoop (fires MoltenEgg/LuckyFysh/BingBong!)
        r.total_steps++;
        r.last_step_was_macro = 1;
        r.macro_steps++;
        const bool multi = (r.macro_relic_mask & MRF_MINIATURE_TENT) != 0;
        r.rest_used_mask |= 128u;
        r.has_hatched_byrdpip = 1;
        for (int i = r.deck_count - 1; i >= 0; --i) {
            if (r.deck[i].id == CardId::BYRDONIS_EGG) {
                run_transform_deck_idx(r, i, CardId::BYRD_SWOOP, 0);
            }
        }
        if (!multi) advance_after_rewards(r);
    } else if (r.phase == PHASE_REST_SITE && env_action == ACT_EXT_REST_RESTORE) {
        // Exact sts2.dll v0.115.0 RestoreRestSiteOption: restore Wuppy back to full MaxHp!
        r.total_steps++;
        r.last_step_was_macro = 1;
        r.macro_steps++;
        const bool multi = (r.macro_relic_mask & MRF_MINIATURE_TENT) != 0;
        r.rest_used_mask |= 256u;
        if (r.wuppy_max_hp > 0) r.wuppy_hp = r.wuppy_max_hp;
        if (!multi) advance_after_rewards(r);
    } else if (r.phase == PHASE_SHOP && r.in_fake_shop && env_action == ACT_EXT_FAKE_MERCHANT_FIGHT) {
        // Exact sts2.dll v0.115.0 FakeMerchant: throw FoulPotion mid-shop (after inspecting/buying any fake relics) -> fight FakeMerchantMonster!
        r.total_steps++;
        r.last_step_was_macro = 1;
        r.macro_steps++;
        bool consumed = false;
        for (int i = 0; i < r.potion_slots && i < MAX_POTIONS; ++i) {
            if (r.potions[i] == PotionId::FOUL_POTION) {
                r.potions[i] = PotionId::NONE;
                run_recount_potions(r);
                consumed = true;
                break;
            }
        }
        if (consumed) {
            r.in_fake_shop = 0;
            r.pending_event_combat_relic = 0;
            r.event_combat_tag = 6;
            start_run_combat(r, 48, /*room_kind=*/0, 6);
        }
    } else if (r.phase == PHASE_CARD_REWARD && env_action == ACT_EXT_CARD_REROLL) {
        // Exact sts2.dll Driftwood: once per CardReward, reroll all card offers in-place!
        r.total_steps++;
        r.last_step_was_macro = 1;
        r.macro_steps++;
        reroll_current_card_reward(r);
    } else if (r.phase == PHASE_CARD_REWARD && env_action >= ACT_EXT_CARD_TAKE_START && env_action < ACT_EXT_CARD_TAKE_START + MAX_CARD_REWARD_OPTS) {
        r.total_steps++;
        r.last_step_was_macro = 1;
        r.macro_steps++;
        execute_card_reward_choice(r, env_action - ACT_EXT_CARD_TAKE_START);
    } else if (r.phase == PHASE_POTION_REWARD && env_action >= ACT_EXT_POT_REW_REPLACE_START && env_action < ACT_EXT_POT_REW_REPLACE_START + MAX_POTIONS) {
        r.total_steps++;
        r.last_step_was_macro = 1;
        r.macro_steps++;
        int sl = env_action - ACT_EXT_POT_REW_REPLACE_START;
        if (sl >= 0 && sl < r.potion_slots && sl < MAX_POTIONS && r.offered_potion != PotionId::NONE) {
            r.potions[sl] = r.offered_potion;
            run_recount_potions(r);
        }
        r.offered_potion = PotionId::NONE;
        advance_after_rewards(r);
    } else if (r.phase == PHASE_DECK_SELECT && env_action == ACT_EXT_DECK_SKIP) {
        // Cancelable Deck Select confirm/skip (Claws 0..6 transform, ForbiddenGrimoire removal)
        r.total_steps++;
        r.last_step_was_macro = 1;
        r.macro_steps++;
        r.deck_sel_purpose = DSEL_NONE;
        r.deck_sel_remaining = 0;
        flush_post_dsel_card(r);
        if (r.return_phase == PHASE_MAP || r.reward_return_phase == PHASE_SHOP) advance_after_rewards(r);
        else r.phase = r.return_phase;
    } else if (r.phase == PHASE_DECK_SELECT && env_action >= ACT_EXT_DECK_START && env_action < ACT_EXT_DECK_START + MAX_DECK_GROUPS) {
        r.total_steps++;
        r.last_step_was_macro = 1;
        r.macro_steps++;
        execute_deck_select_group(r, env_action - ACT_EXT_DECK_START);
    } else if (r.phase == PHASE_COMBAT) {
        // 3. Combat Step (handles un-truncated choices 300..347, potion slots 5..9 via 420..449, + DoubleBoss practice!)
        r.total_steps++;
        if (r.total_steps > 25000) {
            r.done = 1; r.won = 0; r.phase = PHASE_DONE;
            res.combat_ended = 1;
            return res;
        }
        r.last_step_was_macro = 0;
        r.combat_steps++;
        bool ok = step_combat_env_action(r.combat, env_action);
        if (!ok && !r.combat.done) {
            if (r.combat.choice.mode != CHOICE_NONE) step_first_legal_choice(r.combat);
            else end_player_turn(r.combat);
        }
        if (r.combat.done) {
            res.combat_ended = 1;
            res.combat_won = r.combat.won;
            res.combat_end_hp = r.combat.player.hp;
            res.combat_end_max_hp = std::max<int16_t>(1, r.combat.player.max_hp);
            // Pool 3 Consecutive Act 3 DoubleBoss Practice (is_combat_practice == 2 -> Boss 1 won -> transition directly to Boss 2!)
            if (r.is_combat_practice == 2 && r.combat.won) {
                sync_combat_to_run_counters(r);
                r.boss_stage = 1;
                r.map.cur_row = static_cast<int8_t>(r.map.second_boss_row());
                r.map.cur_col = MAP_WIDTH / 2;
                r.floor++;
                r.is_combat_practice = 1; // After Boss 2 ends, settle_finished_combat finishes the practice episode!
                int enc2 = pick_act_encounter(r, 2);
                start_run_combat(r, enc2, 2);
            } else {
                settle_finished_combat(r);
            }
        }
    } else {
        // 4. All other Macro actions (Map / Ancient / Event / CardReward / Shop / Rest / Treasure / Relic / PotionReward)
        run_step(r, env_action);
    }

    // 5. Compute AlphaDefect Milestone Rewards vs Pure Win Reward (FULL RUNS ONLY!)
    if (!r.is_combat_practice) {
        if (r.done && r.won) {
            res.rew_win = 1.0f;
            res.rew_mile += 4.0f;
        }
        if (r.floor > prev_floor) {
            res.rew_mile += 0.02f * static_cast<float>(r.floor - prev_floor);
        }
        // Act 1 Boss cleared (Act 1 -> Act 2)
        if (prev_act == 1 && r.act == 2) {
            res.rew_mile += 0.10f;
        }
        // Act 2 Boss cleared (Act 2 -> Act 3)
        if (prev_act == 2 && r.act == 3) {
            res.rew_mile += 0.50f;
        }
        // Act 3 Boss 1 cleared (boss_stage 0 -> 1 in Act 3 DoubleBoss! Fires even when TheHunt/Wongo opened post-Boss-1 rewards!)
        if (prev_act == 3 && r.act == 3 && prev_boss_stage == 0 && r.boss_stage == 1) {
            res.rew_mile += 1.50f;
        }
    }

    return res;
}

} // namespace sts2
