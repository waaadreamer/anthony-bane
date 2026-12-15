#pragma once
#include <cmath>
#include <algorithm>
#include <functional>
#include "sts2/core/state.hpp"
#include "sts2/sim/cards_ironclad.hpp"
#include "sts2/core/generated_monsters.hpp"
#include "sts2/core/generated_encounters_a10.hpp"

namespace sts2 {

// Backward-compatible alias for all callers
static constexpr int kNumExtractedEncounters = kNumExactEncounters;

// Forward declarations for mutually recursive triggers (Hellraiser / DarkEmbrace / Vicious / AutoPlay)
inline void draw_cards(CombatState& s, int count, bool from_hand_draw = false, int depth = 0) noexcept;
inline int8_t surrounded_enemy_side(const EnemyState& e, int idx) noexcept {
    if (e.powers.get(PowerId::BACK_ATTACK_LEFT_POWER) > 0) return 0;  // Left
    if (e.powers.get(PowerId::BACK_ATTACK_RIGHT_POWER) > 0) return 1; // Right
    return static_cast<int8_t>(idx);
}

inline void execute_card_play(CombatState& s, CardInstance c, int target_idx, bool is_auto_play, bool force_exhaust, int x_energy, int depth = 0, int paid_cost = -1, bool is_dupe = false, int stars_spent = 0, bool allow_auto_choice = false) noexcept;
inline void execute_card_play_replays(
    CombatState& s, CardInstance c, int target_idx, bool is_auto_play,
    int x_energy, int depth, int eff_paid, bool is_dupe,
    int remaining_reps, bool should_exhaust, bool rebound_active, bool nostalgia_active,
    int stars_spent = 0, bool feral_return = false, bool defer_end_turn_drain = false, bool allow_auto_choice = false) noexcept;
inline void advance_player_turn_start(CombatState& s) noexcept;
inline void end_player_turn(CombatState& s) noexcept;
inline bool is_auto_play_vetoed(const CombatState& s, const CardInstance& c, const CardMeta& meta) noexcept;
inline void store_nightmare_card(CombatState& s, const CardInstance& sel) noexcept;
inline CardId roll_transform_card_in_combat(CombatState& s, CardId orig) noexcept;
inline void on_enemy_block_broken(CombatState& s, int ei) noexcept;
inline int calc_auto_play_x(const CombatState& s, const CardInstance& c) noexcept {
    const CardMeta m = get_card_meta(c.id);
    if (m.meta_flags & CMF_XCOST) {
        return static_cast<int>(s.player.energy) + ((s.player.relic_mask & RF_CHEMICAL_X) ? 2 : 0);
    }
    if (m.meta_flags & CMF_XSTAR) {
        return static_cast<int>(s.player.stars) + ((s.player.relic_mask & RF_CHEMICAL_X) ? 2 : 0);
    }
    return 0;
}
inline void finish_enemy_turn_after(CombatState& s, int start_enemy_idx) noexcept;
inline bool can_play_card(const CombatState& s, int hand_idx, int target_idx) noexcept;
inline void update_red_skull(CombatState& s) noexcept;
inline void heal_player(CombatState& s, int32_t amt) noexcept;
inline bool try_fairy_in_a_bottle(CombatState& s) noexcept;
inline bool try_lizard_tail(CombatState& s) noexcept;
inline PotionId roll_combat_potion(CombatState& s) noexcept;
inline void sync_potions_held_and_belt_buckle(CombatState& s, bool allow_buckle_trigger = true) noexcept;
inline void check_unceasing_top(CombatState& s, int depth = 0) noexcept;
inline void pick_3_distinct_discover_cards(CombatState& s, const CardId* pool, int pool_n, CardId out_ids[3]) noexcept;
inline CardInstance make_generated_card(CombatState& s, CardId cid, bool free_this_turn = true, bool trigger_gen_hook = true) noexcept;
inline void on_enemy_hit_by_powered_attack_impaled(CombatState& s, int ei, bool is_epic_retrieval, int epic_energy, int depth) noexcept;
inline void dislodge_all_arrows_on_death(CombatState& s, int ei, bool is_epic_retrieval, int epic_energy, int depth) noexcept;
inline void trigger_showoff_on_fatal(CombatState& s) noexcept;
inline void summon_osty(CombatState& s, int32_t amt) noexcept;
inline void kill_osty(CombatState& s) noexcept;
inline void deal_damage_to_osty(CombatState& s, int32_t raw_dmg) noexcept;
inline void on_any_creature_died_melancholy(CombatState& s, bool trigger_compost = true) noexcept;
inline void trigger_doom_kill_enemies(CombatState& s) noexcept;
inline void on_card_generated_by_player(CombatState& s, int depth = 0, bool is_status = false) noexcept;
inline void gain_stars(CombatState& s, int32_t amt, int depth = 0) noexcept;
inline void spend_stars(CombatState& s, int32_t amt, int depth = 0) noexcept;
inline void on_energy_spent_orbit(CombatState& s, int32_t paid) noexcept;
inline void sync_sword_sage_replays(CombatState& s, int32_t delta) noexcept;
inline void forge_sovereign_blade(CombatState& s, int32_t amt, int depth = 0, bool from_hammer_time = false) noexcept;
inline void begin_round_2p(CombatState& s) noexcept;
inline void on_soul_generated_by_player_2p(CombatState& s, int depth = 0) noexcept;
inline bool is_colorless_card_for_heirloom(CardId cid) noexcept;
inline void gain_player_block(CombatState& s, int32_t amt, bool is_card_block) noexcept;
inline void sync_enemy_kf_mult(EnemyState& e) noexcept {
    for (int ps = 0; ps < 2; ++ps) {
        const int32_t kd = (e.knockdown_by_slot[ps] > 0) ? static_cast<int32_t>(e.knockdown_by_slot[ps]) : 1;
        const int32_t fl = (e.flanking_by_slot[ps] > 0) ? static_cast<int32_t>(e.flanking_by_slot[ps]) : 1;
        e.knockdown_flanking_mult[ps] = static_cast<uint16_t>(std::min<int32_t>(64, kd * fl));
    }
}

inline void clear_enemy_2p_debuff_arrays(EnemyState& e) noexcept {
    e.strangle_by_slot[0] = 0; e.strangle_by_slot[1] = 0;
    e.oblivion_by_slot[0] = 0; e.oblivion_by_slot[1] = 0;
    e.sic_em_by_slot[0] = 0; e.sic_em_by_slot[1] = 0;
    e.tag_team_extra[0] = 0; e.tag_team_extra[1] = 0;
    e.knockdown_by_slot[0] = 0; e.knockdown_by_slot[1] = 0;
    e.flanking_by_slot[0] = 0; e.flanking_by_slot[1] = 0;
    e.knockdown_flanking_mult[0] = 1; e.knockdown_flanking_mult[1] = 1;
    e.sandpit_by_slot[0] = 0; e.sandpit_by_slot[1] = 0;
}

inline bool deal_damage_to_enemy_ex(CombatState& s, int ei, int32_t dmg, bool is_attack, bool* out_target_died, bool unblockable, int32_t* out_total_dmg, bool is_doom_kill, bool is_epic_retrieval, int epic_energy, bool is_osty_atk) noexcept;
inline void deal_aoe_non_attack_damage(CombatState& s, int32_t dmg, bool unblockable) noexcept;

inline bool is_attack_intent(uint8_t it) noexcept {
    return it == INTENT_ATTACK || it == INTENT_ATTACK_BUFF ||
           it == INTENT_ATTACK_DEBUFF || it == INTENT_ATTACK_DEFEND;
}

inline bool is_debuff_power(PowerId pid) noexcept {
    switch (pid) {
        case PowerId::VULNERABLE_POWER:
        case PowerId::WEAK_POWER:
        case PowerId::FRAIL_POWER:
        case PowerId::MANGLE_POWER:
        case PowerId::DARK_SHACKLES_POWER:
        case PowerId::NO_DRAW_POWER:
        case PowerId::CHAINS_OF_BINDING_POWER:
        case PowerId::CONSTRICT_POWER:
        case PowerId::DAMPEN_POWER:
        case PowerId::DISINTEGRATION_POWER:
        case PowerId::HEX_POWER:
        case PowerId::MIND_ROT_POWER:
        case PowerId::RINGING_POWER:
        case PowerId::SHRINK_POWER:
        case PowerId::SLOTH_POWER:
        case PowerId::SMOGGY_POWER:
        case PowerId::TAINTED_POWER:
        case PowerId::TANGLED_POWER:
        case PowerId::TENDER_POWER:
        case PowerId::WASTE_AWAY_POWER:
        case PowerId::SURROUNDED_POWER:
        case PowerId::NO_BLOCK_POWER:
        case PowerId::WRAITH_FORM_POWER:
        case PowerId::THE_GAMBIT_POWER:
        case PowerId::BIASED_COGNITION_POWER:
        case PowerId::DEMISE_POWER:
        case PowerId::SHACKLING_POTION_POWER:
        // 27 additional STS2 v0.114.0 PowerType.Debuff powers
        case PowerId::CONFUSED_POWER:
        case PowerId::POISON_POWER:
        case PowerId::SLOW_POWER:
        case PowerId::DOOM_POWER:
        case PowerId::STRANGLE_POWER:
        case PowerId::DEBILITATE_POWER:
        case PowerId::NO_ENERGY_GAIN_POWER:
        case PowerId::BORROWED_TIME_POWER:
        case PowerId::AMNESIA_POWER:
        case PowerId::IMBALANCED_POWER:
        case PowerId::KNOCKDOWN_POWER:
        case PowerId::TAG_TEAM_POWER:
        case PowerId::PLOW_POWER:
        case PowerId::SHRIEK_POWER:
        case PowerId::CONQUEROR_POWER:
        case PowerId::FLANKING_POWER:
        case PowerId::OBLIVION_POWER:
        case PowerId::NEUROSURGE_POWER:
        case PowerId::MAGIC_BOMB_POWER:
        case PowerId::ENCORE_POWER:
        case PowerId::SIC_EM_POWER:
        case PowerId::DISLIKE_YOU_POWER:
        case PowerId::HANG_POWER:
        case PowerId::YOU_ARE_MINE_POWER:
        case PowerId::AEONGLASS_DOMINION_POWER:
        case PowerId::INSATIABLE_DOMINION_POWER:
        case PowerId::LAGAVULIN_MATRIARCH_DOMINION_POWER:
        case PowerId::PIERCING_WAIL_POWER:
        case PowerId::ENFEEBLING_TOUCH_POWER:
        case PowerId::CRUSH_UNDER_POWER:
        case PowerId::DYING_STAR_POWER:
        case PowerId::MONARCHS_GAZE_STRENGTH_DOWN_POWER:
        case PowerId::HYPERBEAM_FOCUS_DOWN_POWER:
            return true;
        default:
            return false;
    }
}

inline bool is_temp_stat_debuff_power(PowerId pid) noexcept {
    return pid == PowerId::MANGLE_POWER ||
           pid == PowerId::SHACKLING_POTION_POWER ||
           pid == PowerId::DARK_SHACKLES_POWER ||
           pid == PowerId::PIERCING_WAIL_POWER ||
           pid == PowerId::ENFEEBLING_TOUCH_POWER ||
           pid == PowerId::CRUSH_UNDER_POWER ||
           pid == PowerId::DYING_STAR_POWER ||
           pid == PowerId::MONARCHS_GAZE_STRENGTH_DOWN_POWER;
}

inline bool is_single_stack_power(PowerId pid) noexcept {
    return pid == PowerId::BARRICADE_POWER ||
           pid == PowerId::CORRUPTION_POWER ||
           pid == PowerId::HELLRAISER_POWER ||
           pid == PowerId::NO_DRAW_POWER ||
           pid == PowerId::SMOGGY_POWER ||
           pid == PowerId::RINGING_POWER ||
           pid == PowerId::BURROWED_POWER ||
           pid == PowerId::SOAR_POWER ||
           pid == PowerId::NEMESIS_POWER ||
           pid == PowerId::SURROUNDED_POWER ||
           pid == PowerId::THE_GAMBIT_POWER ||
           pid == PowerId::CONFUSED_POWER ||
           pid == PowerId::FAN_OF_KNIVES_POWER ||
           pid == PowerId::MASTER_PLANNER_POWER ||
           pid == PowerId::WELL_LAID_PLANS_POWER ||
           pid == PowerId::CONDUCTORS_BATON_POWER ||
           pid == PowerId::SEEKING_EDGE_POWER;
}

inline bool apply_power_ex(
    CombatState& s,
    PowerMap& pm,
    PowerId pid,
    int16_t amount,
    bool applied_by_player,
    bool skip_next_tick = false,
    int depth = 0) noexcept
{
    if (amount == 0) return false;
    bool is_debuff = (is_debuff_power(pid) && amount != 0) ||
                     ((pid == PowerId::STRENGTH_POWER || pid == PowerId::DEXTERITY_POWER || pid == PowerId::FOCUS_POWER) && amount < 0);
    if (is_debuff) {
        int16_t art = pm.get(PowerId::ARTIFACT_POWER);
        if (art > 0) {
            pm.set(PowerId::ARTIFACT_POWER, static_cast<int16_t>(art - 1));
            return false;
        }
        // SneckoSkull (Silent Common relic): +1 additional Poison whenever player applies Poison!
        if (applied_by_player && pid == PowerId::POISON_POWER && amount > 0 &&
            (s.player.silent_relic_mask & SRF_SNECKO_SKULL)) {
            amount = static_cast<int16_t>(amount + 1);
        }
        // UnsettlingLamp (sts2.dll): first CARD each combat that applies a debuff to an enemy
        // doubles ALL debuffs applied by that card (not relics/potions; finishes on AfterCardPlayed)!
        if (applied_by_player && (&pm != &s.player.powers) &&
            (s.player.relic_mask2 & RF2_UNSETTLING_LAMP) &&
            (s.player.relic_flags2 & RRF2_IN_CARD_PLAY) &&
            !(s.player.relic_flags2 & RRF2_UNSETTLING_LAMP_USD) &&
            !is_single_stack_power(pid)) {
            s.player.relic_flags2 |= RRF2_UNSETTLING_LAMP_ACT;
            amount = static_cast<int16_t>(amount * 2);
        }
    }

    auto maybe_double_player_str = [&](int16_t str_amt) noexcept -> int16_t {
        if (&pm == &s.player.powers && str_amt > 0 &&
            (s.player.relic_mask & RF_RUINED_HELMET) && !(s.player.relic_flags & RRF_RUINED_HELM_USD)) {
            s.player.relic_flags |= RRF_RUINED_HELM_USD;
            return static_cast<int16_t>(str_amt * 2);
        }
        return str_amt;
    };

    if (pid == PowerId::SETUP_STRIKE_POWER || pid == PowerId::FEEDING_FRENZY_POWER ||
        pid == PowerId::REPTILE_TRINKET_POWER || pid == PowerId::FLEX_POTION_POWER) {
        pm.add(PowerId::STRENGTH_POWER, maybe_double_player_str(amount));
        pm.add(pid, amount);
    } else if (pid == PowerId::SPEED_POTION_POWER || pid == PowerId::ANTICIPATE_POWER ||
               pid == PowerId::HELICAL_DART_POWER) {
        pm.add(PowerId::DEXTERITY_POWER, amount);
        pm.add(pid, amount);
    } else if (pid == PowerId::CHO_BARBS_POWER) {
        pm.add(PowerId::THORNS_POWER, amount);
        pm.add(pid, amount);
    } else if (pid == PowerId::FOCUSED_STRIKE_POWER || pid == PowerId::HOTFIX_POWER ||
               pid == PowerId::SYNCHRONIZE_POWER) {
        pm.add(PowerId::FOCUS_POWER, amount);
        pm.add(pid, amount);
    } else if (pid == PowerId::HYPERBEAM_FOCUS_DOWN_POWER) {
        pm.add(PowerId::FOCUS_POWER, static_cast<int16_t>(-amount));
        pm.add(pid, amount);
    } else if (pid == PowerId::MANGLE_POWER || pid == PowerId::SHACKLING_POTION_POWER ||
               pid == PowerId::DARK_SHACKLES_POWER || pid == PowerId::PIERCING_WAIL_POWER ||
               pid == PowerId::ENFEEBLING_TOUCH_POWER || pid == PowerId::CRUSH_UNDER_POWER ||
               pid == PowerId::DYING_STAR_POWER || pid == PowerId::MONARCHS_GAZE_STRENGTH_DOWN_POWER) {
        pm.add(PowerId::STRENGTH_POWER, static_cast<int16_t>(-amount));
        pm.add(pid, amount);
    } else if (pid == PowerId::STRENGTH_POWER) {
        pm.add(PowerId::STRENGTH_POWER, maybe_double_player_str(amount));
    } else if (is_single_stack_power(pid)) {
        pm.set(pid, 1);
    } else {
        const bool was_absent = (pm.get(pid) == 0);
        pm.add(pid, amount, skip_next_tick && is_debuff_power(pid));
        if (pid == PowerId::LULLABY_POWER && &pm == &s.player.powers && was_absent &&
            melodies_this_turn(s.player) >= 3) {
            // LullabyPower.AfterApplied (v0.115.0): suppress retroactive proc for CURRENT melody epoch only!
            const uint8_t ep = std::min<uint8_t>(15, s.player.melody_reset_epoch);
            s.player.lullaby_paid_mask |= static_cast<uint16_t>(1u << ep);
        } else if (pid == PowerId::SWORD_SAGE_POWER && &pm == &s.player.powers && amount > 0) {
            sync_sword_sage_replays(s, amount);
        } else if (pid == PowerId::VOID_FORM_POWER && &pm == &s.player.powers && amount > 0) {
            // VoidFormPower.BeforeApplied / BeforePowerAmountChanged: disable 0-cost on the cast turn!
            s.player.void_form_played_turn = 255;
        } else if (pid == PowerId::ORBIT_POWER && &pm == &s.player.powers && amount > 0) {
            for (int k = 0; k < amount && s.player.orbit_inst_cnt < 4; ++k) {
                s.player.orbit_inst_spent[s.player.orbit_inst_cnt++] = 0;
            }
        } else if (pid == PowerId::MONOLOGUE_POWER && &pm == &s.player.powers && amount > 0) {
            for (int k = 0; k < amount && s.player.monologue_inst_cnt < 4; ++k) {
                s.player.monologue_inst_applied[s.player.monologue_inst_cnt++] = 0;
            }
        }
    }

    // Necrobinder Doom hooks: track DoomApplied this turn (DeathsDoor) + ShroudPower (+Amount unpowered Block)!
    if (applied_by_player && pid == PowerId::DOOM_POWER && amount > 0) {
        s.player.necro_turn_flags |= NTF_DOOM_APPLIED_TURN;
        int16_t shr = s.player.powers.get(PowerId::SHROUD_POWER);
        if (shr > 0 && depth < 12 && !s.done) {
            gain_player_block(s, shr, false);
        }
    }

    // Necrobinder SleightOfFleshPower: whenever owner applies/changes a non-temporary Debuff on an enemy
    // (including the internal StrengthPower(-amt) of TemporaryStrengthPower debuffs like EnfeeblingTouch/Mangle/PiercingWail/DarkShackles!),
    // deal Amount unpowered dmg once!
    if (applied_by_player && is_debuff && (&pm != &s.player.powers) && depth < 12 && !s.done) {
        int16_t sof = s.player.powers.get(PowerId::SLEIGHT_OF_FLESH_POWER);
        if (sof > 0) {
            for (int ei = 0; ei < s.num_enemies && ei < MAX_ENEMIES; ++ei) {
                if (&s.enemies[ei].powers == &pm) {
                    if (s.enemies[ei].alive && s.enemies[ei].hp > 0 && !(s.enemies[ei].flags & EF_REVIVING)) {
                        deal_damage_to_enemy_ex(s, ei, sof, /*is_attack=*/false, nullptr, false, nullptr, false, false, 0, false);
                    }
                    break;
                }
            }
        }
    }

    // ViciousPower: whenever player applies Vulnerable, draw cards
    if (applied_by_player && pid == PowerId::VULNERABLE_POWER && amount > 0) {
        int16_t vic = s.player.powers.get(PowerId::VICIOUS_POWER);
        if (vic > 0 && depth < 12) {
            draw_cards(s, vic, false, depth + 1);
        }
    }
    return true;
}

// Legacy shorthand for non-player / init power application
inline void apply_power(PowerMap& pm, PowerId pid, int16_t amount, bool skip_next_tick = false) noexcept {
    if (amount == 0) return;
    bool is_debuff = (is_debuff_power(pid) && amount != 0) ||
                     ((pid == PowerId::STRENGTH_POWER || pid == PowerId::DEXTERITY_POWER || pid == PowerId::FOCUS_POWER) && amount < 0);
    if (is_debuff) {
        int16_t art = pm.get(PowerId::ARTIFACT_POWER);
        if (art > 0) {
            pm.set(PowerId::ARTIFACT_POWER, static_cast<int16_t>(art - 1));
            return;
        }
    }
    if (is_single_stack_power(pid)) pm.set(pid, 1);
    else pm.add(pid, amount, skip_next_tick && is_debuff_power(pid));
}

// Enchantment damage hook (runs BEFORE Strength/Vigor/Relics/Weak/Vuln, matching sts2.dll Hook.cs:2271-2299!)
inline double calc_enchant_attack_base(int32_t raw_dmg, const CardInstance& c) noexcept {
    if (c.enchant_id == 0) return static_cast<double>(raw_dmg);
    double d = static_cast<double>(raw_dmg);
    switch (static_cast<EnchantId>(c.enchant_id)) {
        case EnchantId::SHARP:
            d += static_cast<double>(c.enchant_amt);
            break;
        case EnchantId::VIGOROUS:
            if (!(c.enchant_flags & CEF_USED)) d += static_cast<double>(c.enchant_amt);
            break;
        case EnchantId::MOMENTUM:
            d += static_cast<double>(c.enchant_extra);
            break;
        case EnchantId::TEZCATARAS_EMBER:
            d += 3.0;
            break;
        case EnchantId::CORRUPTED:
            d *= 1.5;
            break;
        case EnchantId::INSTINCT:
            d *= 2.0;
            break;
        default:
            break;
    }
    return d;
}

// Enchantment additive block hook (runs BEFORE Dexterity/Fasten/Frail/Unmovable/Vambrace, matching Hook.ModifyBlock!)
inline int32_t calc_enchant_block_add(const CardInstance& c) noexcept {
    switch (static_cast<EnchantId>(c.enchant_id)) {
        case EnchantId::NIMBLE:
            return static_cast<int32_t>(c.enchant_amt);
        case EnchantId::GOOPY:
            return std::max<int32_t>(0, static_cast<int32_t>(c.enchant_amt) - 1);
        default:
            return 0;
    }
}

// Exact STS2 Decimal-aligned damage calculation (PoweredAttack):
// ((base -> EnchantAdd -> EnchantMult) + Strength + Vigor + Tainted) * (Weak ? 0.75) * (Shrink ? 0.70)
// * (Slow ? 1+0.1*cards_before) * (Soar ? 0.50) * (Flutter ? 0.50) * (Vulnerable ? 1.5 + Cruelty/100)
// * (Colossus ? 0.5) * (BackAttack ? 1.5)
// Single floor with +1e-9 epsilon eliminates all 16 IEEE-754 double vs C# Decimal truncation mismatches!
inline int32_t calc_attack_damage_f(
    double base_dmg,
    const PowerMap& attacker,
    const PowerMap& defender,
    bool attacker_is_player = true,
    bool defender_is_player = false,
    uint16_t player_cards_played_turn = 0,
    bool back_attack = false,
    bool has_paper_phrog = false,
    bool pen_nib_double = false,
    bool gigant_triple = false,
    bool has_paper_krane = false,
    bool is_from_arrow = false,
    int32_t aim_add_override = 0,
    bool target_impaled = false,
    bool is_wah_hammer = false,
    bool ignore_quietus = false,
    bool is_osty_atk = false,
    bool is_lethality_first = false,
    bool is_hang_card = false,
    bool undying_sigil_half = false,
    bool is_sovereign_blade = false,
    bool vitruvian_double = false,
    double extra_mult = 1.0) noexcept
{
    int32_t extra = 0;
    if (is_osty_atk) {
        // Osty powered attack (FromOsty): ignores Player Strength/Vigor; applies CalcifyPower!
        extra = attacker.get(PowerId::CALCIFY_POWER);
    } else {
        extra = attacker.get(PowerId::STRENGTH_POWER) + attacker.get(PowerId::VIGOR_POWER) + aim_add_override;
        if (!attacker_is_player && defender_is_player) {
            extra += defender.get(PowerId::TAINTED_POWER);
        }
    }
    double dmg = base_dmg + static_cast<double>(extra);
    if (!is_osty_atk && attacker.get(PowerId::WEAK_POWER) > 0) {
        double w_mult = 0.75;
        if (defender_is_player && has_paper_krane) w_mult -= 0.15; // PaperKrane: 0.75 -> 0.60
        if (attacker.get(PowerId::DEBILITATE_POWER) > 0) w_mult -= (1.0 - w_mult); // 0.75 -> 0.50
        dmg *= w_mult;
    }
    if (!is_osty_atk && attacker.get(PowerId::SHRINK_POWER) != 0) dmg *= 0.70;
    if (attacker_is_player && defender.get(PowerId::SLOW_POWER) > 0 && player_cards_played_turn > 0) {
        dmg *= (1.0 + 0.1 * static_cast<double>(player_cards_played_turn));
    }
    if (attacker_is_player && defender.get(PowerId::SOAR_POWER) > 0) dmg *= 0.50;
    if (attacker_is_player && defender.get(PowerId::FLUTTER_POWER) > 0) dmg *= 0.50;
    if (defender.get(PowerId::VULNERABLE_POWER) > 0) {
        double v_mult = 1.5;
        if (attacker_is_player) {
            if (!is_osty_atk && has_paper_phrog) v_mult += 0.25; // PaperPhrog checks dealer.Player (null for Osty!)
            int16_t cruelty = attacker.get(PowerId::CRUELTY_POWER);
            if (cruelty > 0) v_mult += static_cast<double>(cruelty) / 100.0; // CrueltyPower checks PetOwner!
        }
        if (defender.get(PowerId::DEBILITATE_POWER) > 0) v_mult += (v_mult - 1.0); // 1.50 -> 2.00
        dmg *= v_mult;
    }
    if (attacker_is_player) {
        if (defender.get(PowerId::WEAK_POWER) > 0) {
            int16_t trk = attacker.get(PowerId::TRACKING_POWER);
            if (trk > 0) dmg *= (1.0 + static_cast<double>(trk) / 100.0);
        }
        if (is_from_arrow) {
            int16_t hon = attacker.get(PowerId::HONING_POWER);
            if (hon > 0) dmg *= (1.0 + static_cast<double>(hon) / 100.0);
            if (!ignore_quietus) {
                int16_t qui = attacker.get(PowerId::QUIETUS_POWER);
                if (qui > 0) dmg *= static_cast<double>(qui);
            }
            int16_t dis = defender.get(PowerId::DISLIKE_YOU_POWER);
            if (dis > 0) dmg *= (1.0 + static_cast<double>(dis) / 100.0);
        }
        if (target_impaled) {
            int16_t ser = attacker.get(PowerId::SERRATED_ARROWS_POWER);
            if (ser > 0) dmg *= (1.0 + static_cast<double>(ser) / 100.0);
            if (is_wah_hammer) dmg *= 2.0;
        }
        if (attacker.get(PowerId::DOUBLE_DAMAGE_POWER) > 0) {
            dmg *= 2.0;
        }
        if (is_lethality_first) {
            int16_t leth = attacker.get(PowerId::LETHALITY_POWER);
            if (leth > 0) dmg *= (1.0 + static_cast<double>(leth) / 100.0);
        }
        if (is_hang_card) {
            int16_t hng = defender.get(PowerId::HANG_POWER);
            if (hng > 0) dmg *= static_cast<double>(hng);
        }
        if (is_sovereign_blade && defender.get(PowerId::CONQUEROR_POWER) > 0) {
            dmg *= 2.0;
        }
        if (vitruvian_double) {
            dmg *= 2.0;
        }
    }
    if (attacker_is_player && pen_nib_double) {
        dmg *= 2.0;
    }
    if (attacker_is_player && gigant_triple) {
        dmg *= 3.0;
    }
    if (extra_mult != 1.0) {
        dmg *= extra_mult;
    }
    if (defender_is_player) {
        // Exact sts2.dll CIL: CoveredPower unconditionally returns 0; InterceptPower returns covered.Count + 1 (2x).
        if (defender.get(PowerId::COVERED_POWER) > 0) {
            return 0;
        }
        if (defender.get(PowerId::INTERCEPT_POWER) > 0) {
            dmg *= 2.0;
        }
        if (defender.get(PowerId::TANK_POWER) > 0) {
            dmg *= 1.5; // TankPower: 1.5x enemy attack damage!
        }
        if (defender.get(PowerId::GUARDED_POWER) > 0) {
            dmg *= 0.5; // GuardedPower: 0.5x enemy attack damage!
        }
        if (undying_sigil_half) {
            dmg *= 0.5;
        }
        if (defender.get(PowerId::CONDUCTORS_BATON_POWER) > 0) {
            dmg *= 0.75;
        }
        if (defender.get(PowerId::COLOSSUS_POWER) > 0 &&
            attacker.get(PowerId::VULNERABLE_POWER) > 0)
        {
            dmg *= 0.5;
        }
    }
    if (back_attack) dmg *= 1.5;
    int32_t out = static_cast<int32_t>(std::floor(dmg + 1e-9));
    return out < 0 ? 0 : out;
}

inline int32_t calc_attack_damage(
    int32_t base_dmg,
    const PowerMap& attacker,
    const PowerMap& defender,
    bool attacker_is_player = true,
    bool defender_is_player = false,
    uint16_t player_cards_played_turn = 0,
    bool back_attack = false,
    bool has_paper_phrog = false,
    bool pen_nib_double = false,
    bool gigant_triple = false,
    bool has_paper_krane = false,
    bool undying_sigil_half = false) noexcept
{
    return calc_attack_damage_f(
        static_cast<double>(base_dmg), attacker, defender,
        attacker_is_player, defender_is_player, player_cards_played_turn,
        back_attack, has_paper_phrog, pen_nib_double, gigant_triple, has_paper_krane,
        false, 0, false, false, false, false, false, false, undying_sigil_half);
}

inline int32_t calc_card_block(
    const CombatState& s,
    int32_t base_blk,
    bool is_defend = false,
    bool is_live_preview = true,
    bool is_tracked_stretch_play = false,
    bool vitruvian_double = false) noexcept
{
    const auto& owner = s.player.powers;
    if (owner.get(PowerId::NO_BLOCK_POWER) > 0) return 0;
    const int32_t stretch_add = is_live_preview
        ? (s.player.stretch_in_flight ? static_cast<int32_t>(s.player.stretch_snap_amt) : static_cast<int32_t>(owner.get(PowerId::STRETCH_POWER)))
        : (is_tracked_stretch_play ? static_cast<int32_t>(s.player.stretch_snap_amt) : 0);
    int32_t extra_blk = owner.get(PowerId::DEXTERITY_POWER) + (is_defend ? owner.get(PowerId::FASTEN_POWER) : 0) + stretch_add;
    double blk = static_cast<double>(base_blk + extra_blk);
    if (owner.get(PowerId::FRAIL_POWER) > 0) blk *= 0.75;
    int16_t unmov = owner.get(PowerId::UNMOVABLE_POWER);
    if (unmov > 0 && s.player.block_cards_this_turn < unmov) {
        blk *= 2.0;
    }
    int16_t smeld = owner.get(PowerId::SHADOWMELD_POWER);
    if (smeld > 0) {
        int shift = std::min<int>(10, static_cast<int>(smeld));
        blk *= static_cast<double>(1 << shift);
    }
    if ((s.player.relic_mask2 & RF2_PAELS_LEGION) && s.player.paels_legion_cd == 0) {
        blk *= 2.0;
    }
    if ((s.player.relic_mask & RF_VAMBRACE) && !(s.player.relic_flags & RRF_VAMBRACE_USD)) {
        blk *= 2.0;
    }
    if (vitruvian_double) {
        blk *= 2.0;
    }
    int32_t out = static_cast<int32_t>(std::floor(blk + 1e-9));
    return out < 0 ? 0 : out;
}

// Cross-player powered Block calculation (Exact CIL: Caster's Dexterity/Stretch + Receiver's Frail/NoBlock!)
inline int32_t calc_ally_card_block(
    const CombatState& s,
    const PlayerState& target_p,
    int32_t base_blk,
    bool is_tracked_stretch_play = false) noexcept
{
    if (target_p.is_downed || target_p.hp <= 0) return 0;
    if (target_p.powers.get(PowerId::NO_BLOCK_POWER) > 0) return 0;
    const auto& caster = s.player.powers;
    const int32_t stretch_add = is_tracked_stretch_play ? static_cast<int32_t>(s.player.stretch_snap_amt) : 0;
    double blk = static_cast<double>(base_blk + caster.get(PowerId::DEXTERITY_POWER) + stretch_add);
    if (target_p.powers.get(PowerId::FRAIL_POWER) > 0) blk *= 0.75;
    // Exact sts2.dll CIL (P1-7 / R2 P1-4 / R3 P1-4 / R4 P1-1): Vambrace, PaelsLegion, Unmovable(counted!) check caster; Shadowmeld checks target!
    if ((s.player.relic_mask & RF_VAMBRACE) && !(s.player.relic_flags & RRF_VAMBRACE_USD)) blk *= 2.0;
    if ((s.player.relic_mask2 & RF2_PAELS_LEGION) && s.player.paels_legion_cd == 0) blk *= 2.0;
    int16_t unmov = caster.get(PowerId::UNMOVABLE_POWER);
    if (unmov > 0 && static_cast<int32_t>(s.player.block_cards_this_turn) < static_cast<int32_t>(unmov)) blk *= 2.0;
    int16_t tgt_smeld = target_p.powers.get(PowerId::SHADOWMELD_POWER);
    if (tgt_smeld > 0) {
        int shift = std::min<int>(10, static_cast<int>(tgt_smeld));
        blk *= static_cast<double>(1 << shift);
    }
    int32_t out = static_cast<int32_t>(std::floor(blk + 1e-9));
    return out < 0 ? 0 : out;
}

inline void trigger_gremlin_horn_all_2p(CombatState& s) noexcept {
    if (s.num_players <= 1) {
        if ((s.player.relic_mask & RF_GREMLIN_HORN) && s.player.hp > 0) {
            s.player.energy = static_cast<int8_t>(std::min<int32_t>(99, s.player.energy + 1));
            draw_cards(s, 1, false, 0);
        }
        return;
    }
    const uint8_t saved = s.actor_slot;
    for (uint8_t ps = 0; ps < 2; ++ps) {
        set_active_player(s, ps);
        if (!s.player.is_downed && s.player.hp > 0 && (s.player.relic_mask & RF_GREMLIN_HORN)) {
            s.player.energy = static_cast<int8_t>(std::min<int32_t>(99, s.player.energy + 1));
            draw_cards(s, 1, false, 0);
        }
    }
    set_active_player(s, saved);
}

inline void gain_ally_block_2p(CombatState& s, int32_t amt, bool is_card_block = false) noexcept {
    if (s.num_players <= 1 || amt <= 0 || s.ally.is_downed || s.ally.hp <= 0) return;
    const uint8_t saved = s.actor_slot;
    set_active_player(s, static_cast<uint8_t>(saved ^ 1u));
    gain_player_block(s, amt, is_card_block);
    set_active_player(s, saved);
}

inline int pick_random_alive_enemy(CombatState& s) noexcept {
    int alive[MAX_ENEMIES];
    int cnt = 0;
    for (int i = 0; i < s.num_enemies; ++i) {
        if (s.enemies[i].alive) alive[cnt++] = i;
    }
    if (cnt == 0) return -1;
    // Note: sts2 Rng.NextItem always calls NextInt(count) even when count==1!
    return alive[s.target_rng.next_int(cnt)];
}

inline int pick_random_hittable_enemy(CombatState& s) noexcept {
    int alive[MAX_ENEMIES];
    int cnt = 0;
    for (int i = 0; i < s.num_enemies; ++i) {
        if (s.enemies[i].alive && !(s.enemies[i].flags & EF_REVIVING)) alive[cnt++] = i;
    }
    if (cnt == 0) return -1;
    return alive[s.target_rng.next_int(cnt)];
}

// Include exact 102-monster & 80-encounter engine right after forward decls
#include "sts2/sim/exact_monsters.hpp"

inline void on_enemy_block_broken(CombatState& s, int ei) noexcept {
    if (ei < 0 || ei >= s.num_enemies) return;
    EnemyState& e = s.enemies[ei];
    // HandDrill (TrashHeap Forgotten relic): breaking enemy Block applies 2 Vulnerable (relic-sourced, NOT card-sourced -> never triggers UnsettlingLamp!)
    if (s.player.relic_mask2 & RF2_HAND_DRILL) {
        uint8_t saved_in_play = s.player.relic_flags2 & RRF2_IN_CARD_PLAY;
        s.player.relic_flags2 &= static_cast<uint8_t>(~RRF2_IN_CARD_PLAY);
        apply_power_ex(s, e.powers, PowerId::VULNERABLE_POWER, 2, true);
        s.player.relic_flags2 |= saved_in_play;
    }
    // BurrowedPower (Tunneler): breaking block stuns Tunneler (nextMoveId = "BITE_MOVE" = 0) and removes BurrowedPower!
    if (e.powers.get(PowerId::BURROWED_POWER) > 0) {
        e.powers.set(PowerId::BURROWED_POWER, 0);
        e.move_state = 0; // BITE_MOVE per BurrowedPower.cs:33!
        e.stunned = 1;
        e.intent_type = INTENT_UNKNOWN; e.intent_dmg = 0; e.intent_hits = 0;
    }
}

// Returns true ONLY if kill is "Fatal" (ShouldOwnerDeathTriggerFatal: false ONLY on Minion and non-final Reattach/Illusion!)
// Sets `*out_target_died = true` whenever the original enemy at slot `ei` reached 0 HP (even if a replacement spawned into slot `ei`!)
inline bool deal_damage_to_enemy_ex(
    CombatState& s,
    int ei,
    int32_t dmg,
    bool is_attack = true,
    bool* out_target_died = nullptr,
    bool unblockable = false,
    int32_t* out_total_dmg = nullptr,
    bool is_doom_kill = false,
    bool is_epic_retrieval = false,
    int epic_energy = 0,
    bool is_osty_atk = false) noexcept
{
    if (out_total_dmg) *out_total_dmg = 0;
    if (ei < 0 || ei >= s.num_enemies) return false;
    EnemyState& e = s.enemies[ei];
    if (!e.alive || (e.flags & EF_REVIVING)) return false;
    // CurlUp triggers on ANY powered Attack hit (even if 0 dmg or fully blocked), NOT non-attack damage!
    if (is_attack) {
        e.hit_this_turn |= 4;
        if (!is_osty_atk) {
            if (e.atk_hits_taken_turn < 255) e.atk_hits_taken_turn++;
            const uint8_t sl = s.actor_slot & 1u;
            if (e.atk_hits_taken_by_slot[sl] < 255) e.atk_hits_taken_by_slot[sl]++;
        } else {
            if (e.osty_atk_hits_turn < 255) e.osty_atk_hits_turn++;
        }
    }
    if (dmg <= 0) {
        if (is_attack && !is_osty_atk && !s.done && e.alive && e.hp > 0) {
            int16_t mg = s.player.powers.get(PowerId::MONARCHS_GAZE_POWER);
            if (mg > 0) {
                uint8_t saved_in_play = s.player.relic_flags2 & RRF2_IN_CARD_PLAY;
                s.player.relic_flags2 &= static_cast<uint8_t>(~RRF2_IN_CARD_PLAY);
                apply_power_ex(s, e.powers, PowerId::MONARCHS_GAZE_STRENGTH_DOWN_POWER, mg, true);
                s.player.relic_flags2 |= saved_in_play;
            }
        }
        if (is_attack && is_osty_atk && !s.done) {
            int16_t sic = (s.num_players > 1) ? e.sic_em_by_slot[s.actor_slot & 1u] : e.powers.get(PowerId::SIC_EM_POWER);
            if (sic > 0) summon_osty(s, sic);
        }
        if (is_attack && e.impaled_arrows > 0 && e.alive && !(e.flags & EF_REVIVING)) {
            on_enemy_hit_by_powered_attack_impaled(s, ei, is_epic_retrieval, epic_energy, 0);
        }
        return false;
    }
    if (!is_doom_kill && e.powers.get(PowerId::INTANGIBLE_POWER) > 0 && dmg > 1) dmg = 1;

    int16_t block_before = e.block;
    int32_t blocked = unblockable ? 0 : std::min<int32_t>(e.block, dmg);
    e.block = static_cast<int16_t>(e.block - blocked);
    int32_t hp_loss = dmg - blocked;
    const bool broke_block = (block_before > 0 && e.block == 0);

    // PersonalHivePower (Entomancer): whenever hit by an Attack, insert Dazed at random Draw position!
    if (is_attack) {
        int16_t hive = e.powers.get(PowerId::PERSONAL_HIVE_POWER);
        for (int k = 0; k < hive && s.player.draw.count < MAX_PILE; ++k) {
            insert_card_into_draw_random(s, make_status_card(s, CardId::DAZED));
        }
    }

    // WaterfallGiant in ABOUT_TO_BLOW stays hittable at 9999 HP for HandDrill/MightyWings/PersonalHive/Envenom, but never dies again!
    if (e.flags & EF_ABOUT_TO_BLOW) {
        if (broke_block && !s.done) on_enemy_block_broken(s, ei);
        if (is_attack && hp_loss > 0 && hp_loss < 5 && (s.player.relic_mask2 & RF2_THE_BOOT)) {
            hp_loss = 5;
        }
        if (is_attack && (blocked + hp_loss) >= 30 && (s.player.event_relic_mask & ERF_MIGHTY_WINGS)) {
            apply_power_ex(s, s.player.powers, PowerId::STRENGTH_POWER, 2, true);
        }
        if (is_attack && !is_osty_atk && hp_loss > 0) {
            int16_t env = s.player.powers.get(PowerId::ENVENOM_POWER);
            if (env > 0) {
                uint8_t saved_in_play = s.player.relic_flags2 & RRF2_IN_CARD_PLAY;
                s.player.relic_flags2 &= static_cast<uint8_t>(~RRF2_IN_CARD_PLAY);
                apply_power_ex(s, e.powers, PowerId::POISON_POWER, env, true);
                s.player.relic_flags2 |= saved_in_play;
            }
            int16_t conc = s.player.powers.get(PowerId::CONCOCT_POWER);
            if (conc > 0) {
                uint8_t saved_in_play = s.player.relic_flags2 & RRF2_IN_CARD_PLAY;
                s.player.relic_flags2 &= static_cast<uint8_t>(~RRF2_IN_CARD_PLAY);
                apply_power_ex(s, e.powers, PowerId::POISON_POWER, conc, true);
                s.player.relic_flags2 |= saved_in_play;
            }
        }
        if (is_attack && is_osty_atk && !s.done) {
            int16_t sic = (s.num_players > 1) ? e.sic_em_by_slot[s.actor_slot & 1u] : e.powers.get(PowerId::SIC_EM_POWER);
            if (sic > 0) summon_osty(s, sic);
        }
        if (is_attack && !is_osty_atk && !s.done) {
            int16_t mg = s.player.powers.get(PowerId::MONARCHS_GAZE_POWER);
            if (mg > 0) {
                uint8_t saved_in_play = s.player.relic_flags2 & RRF2_IN_CARD_PLAY;
                s.player.relic_flags2 &= static_cast<uint8_t>(~RRF2_IN_CARD_PLAY);
                apply_power_ex(s, e.powers, PowerId::MONARCHS_GAZE_STRENGTH_DOWN_POWER, mg, true);
                s.player.relic_flags2 |= saved_in_play;
            }
        }
        if (is_attack && (blocked + hp_loss) > 0 && !s.done) {
            int16_t rf = s.player.powers.get(PowerId::REAPER_FORM_POWER);
            if (rf > 0) {
                uint8_t saved_in_play = s.player.relic_flags2 & RRF2_IN_CARD_PLAY;
                s.player.relic_flags2 &= static_cast<uint8_t>(~RRF2_IN_CARD_PLAY);
                int16_t d_add = static_cast<int16_t>(std::min<int32_t>(30000, (blocked + hp_loss) * static_cast<int32_t>(rf)));
                apply_power_ex(s, e.powers, PowerId::DOOM_POWER, d_add, true);
                s.player.relic_flags2 |= saved_in_play;
            }
            if (s.num_players > 1 && !s.ally.is_downed && s.ally.hp > 0) {
                int16_t uw = s.ally.powers.get(PowerId::UNDERWORLD_POWER);
                if (uw > 0) {
                    const uint8_t saved = s.actor_slot;
                    set_active_player(s, static_cast<uint8_t>(saved ^ 1u));
                    uint8_t saved_in_play = s.player.relic_flags2 & RRF2_IN_CARD_PLAY;
                    s.player.relic_flags2 &= static_cast<uint8_t>(~RRF2_IN_CARD_PLAY);
                    int16_t d_add = static_cast<int16_t>(std::min<int32_t>(30000, (blocked + hp_loss) * static_cast<int32_t>(uw)));
                    apply_power_ex(s, e.powers, PowerId::DOOM_POWER, d_add, true);
                    s.player.relic_flags2 |= saved_in_play;
                    set_active_player(s, saved);
                }
            }
        }
        if (is_attack && e.impaled_arrows > 0) {
            on_enemy_hit_by_powered_attack_impaled(s, ei, is_epic_retrieval, epic_energy, 0);
        }
        if (out_total_dmg) *out_total_dmg = blocked + hp_loss;
        return false;
    }

    // Exact sts2.dll hook order:
    // 1. ModifyHpLostBeforeOstyLate: HardToKillPower, HardenedShellPower
    // 2. ModifyHpLostAfterOsty: SlipperyPower
    // 3. ModifyHpLostAfterOstyLate: TheBoot (1..4 -> 5)
    // 4. AfterDamageGiven: MightyWings (TotalDamage = Blocked + min(hp_loss, e.hp) >= 30 -> +2 STR)
    bool slippery_triggered = false;
    if (hp_loss > 0 && !is_doom_kill) {
        // HardToKillPower (Exoskeleton): cap single-hit HP loss!
        int16_t htk = e.powers.get(PowerId::HARD_TO_KILL_POWER);
        if (htk > 0 && hp_loss > htk) hp_loss = htk;
        // HardenedShellPower (Skulking Colony): cap total HP loss per side-turn (ALL damage sources!)
        int16_t hsh = e.powers.get(PowerId::HARDENED_SHELL_POWER);
        if (hsh > 0) {
            int32_t rem = std::max<int32_t>(0, static_cast<int32_t>(hsh) - static_cast<int32_t>(e.hp_lost_this_turn));
            if (hp_loss > rem) hp_loss = rem;
        }
        // SlipperyPower (Vantom / Inklets): reduce HP loss >= 1 to 1 (decrements in AfterDamageReceived if UnblockedDamage >= 1)
        int16_t slip = e.powers.get(PowerId::SLIPPERY_POWER);
        if (slip > 0 && hp_loss >= 1) {
            if (hp_loss > 1) hp_loss = 1;
            slippery_triggered = true;
        }
        // TheBoot (ModifyHpLostAfterOstyLate): unblocked powered attack damage 1..4 boosted to 5!
        if (is_attack && hp_loss >= 1 && hp_loss < 5 && (s.player.relic_mask2 & RF2_THE_BOOT)) {
            hp_loss = 5;
        }
    }
    const int32_t eff_unblocked_for_tot = std::min<int32_t>(hp_loss, static_cast<int32_t>(e.hp));
    if (out_total_dmg) *out_total_dmg = blocked + eff_unblocked_for_tot;
    // MightyWings (AfterDamageGiven): TotalDamage = BlockedDamage + UnblockedDamage (excludes Overkill!) >= 30 -> +2 STR!
    if (is_attack && (s.player.event_relic_mask & ERF_MIGHTY_WINGS)) {
        if (blocked + eff_unblocked_for_tot >= 30) {
            apply_power_ex(s, s.player.powers, PowerId::STRENGTH_POWER, 2, true);
        }
    }
    if (slippery_triggered && hp_loss >= 1) {
        int16_t slip = e.powers.get(PowerId::SLIPPERY_POWER);
        if (slip > 0) e.powers.set(PowerId::SLIPPERY_POWER, static_cast<int16_t>(slip - 1));
    }

    // Exact sts2.dll CreatureCmd.Damage order: ApplyDamageResults (subtract e.hp FIRST) BEFORE AfterBlockBroken & AfterDamageGiven!
    // Prevents lethal hits from applying Doom/Poison to dying enemies and prevents HandDrill/ReaperForm+SleightOfFlesh re-entrancy!
    if (hp_loss > 0) {
        e.hp_lost_this_turn = static_cast<int16_t>(std::min<int32_t>(9999, e.hp_lost_this_turn + hp_loss));
        e.hp = static_cast<int16_t>(std::max<int32_t>(0, e.hp - hp_loss));
    }
    const bool survived_direct_hit = (e.alive && e.hp > 0);
    const MonsterId orig_eid = e.id;
    const bool orig_atb = (e.flags & EF_ABOUT_TO_BLOW) != 0;
    const int16_t orig_stock = e.powers.get(PowerId::STOCK_POWER);
    auto target_died_secondary = [&]() noexcept -> bool {
        if (!survived_direct_hit) return false;
        if (!e.alive || e.id != orig_eid) return true;
        if (!orig_atb && (e.flags & EF_ABOUT_TO_BLOW)) return true;
        if (orig_stock > 0 && e.powers.get(PowerId::STOCK_POWER) < orig_stock) return true;
        return false;
    };
    if (broke_block && !s.done) {
        on_enemy_block_broken(s, ei);
    }

    if (is_attack && (blocked + eff_unblocked_for_tot) > 0 && e.alive && e.hp > 0 && !s.done) {
        // ReaperFormPower (AfterDamageGiven): owner or Osty powered attack applies TotalDamage * Amount Doom (only if target alive!)
        int16_t rf = s.player.powers.get(PowerId::REAPER_FORM_POWER);
        if (rf > 0) {
            const int32_t eff_tot = blocked + eff_unblocked_for_tot;
            if (eff_tot > 0) {
                uint8_t saved_in_play = s.player.relic_flags2 & RRF2_IN_CARD_PLAY;
                s.player.relic_flags2 &= static_cast<uint8_t>(~RRF2_IN_CARD_PLAY);
                int16_t d_add = static_cast<int16_t>(std::min<int32_t>(30000, eff_tot * static_cast<int32_t>(rf)));
                apply_power_ex(s, e.powers, PowerId::DOOM_POWER, d_add, true);
                s.player.relic_flags2 |= saved_in_play;
            }
        }
        // UnderworldPower (2P, AfterDamageGiven): when ANOTHER ally deals powered attack dmg,
        // Necrobinder (Power.Owner = s.ally) applies Doom equal to TotalDamage * Amount!
        if (s.num_players > 1 && !s.ally.is_downed && s.ally.hp > 0) {
            int16_t uw = s.ally.powers.get(PowerId::UNDERWORLD_POWER);
            if (uw > 0) {
                const int32_t eff_tot = blocked + eff_unblocked_for_tot;
                if (eff_tot > 0) {
                    const uint8_t saved = s.actor_slot;
                    set_active_player(s, static_cast<uint8_t>(saved ^ 1u));
                    uint8_t saved_in_play = s.player.relic_flags2 & RRF2_IN_CARD_PLAY;
                    s.player.relic_flags2 &= static_cast<uint8_t>(~RRF2_IN_CARD_PLAY);
                    int16_t d_add = static_cast<int16_t>(std::min<int32_t>(30000, eff_tot * static_cast<int32_t>(uw)));
                    apply_power_ex(s, e.powers, PowerId::DOOM_POWER, d_add, true);
                    s.player.relic_flags2 |= saved_in_play;
                    set_active_player(s, saved);
                }
            }
        }
    }
    if (is_attack && is_osty_atk && !s.done) {
        int16_t sic = (s.num_players > 1) ? e.sic_em_by_slot[s.actor_slot & 1u] : e.powers.get(PowerId::SIC_EM_POWER);
        if (sic > 0) summon_osty(s, sic);
    }
    if (is_attack && !is_osty_atk && e.alive && e.hp > 0 && !s.done) {
        int16_t mg = s.player.powers.get(PowerId::MONARCHS_GAZE_POWER);
        if (mg > 0) {
            uint8_t saved_in_play = s.player.relic_flags2 & RRF2_IN_CARD_PLAY;
            s.player.relic_flags2 &= static_cast<uint8_t>(~RRF2_IN_CARD_PLAY);
            apply_power_ex(s, e.powers, PowerId::MONARCHS_GAZE_STRENGTH_DOWN_POWER, mg, true);
            s.player.relic_flags2 |= saved_in_play;
        }
    }
    // If AfterBlockBroken / ReaperForm triggered SleightOfFlesh killing/replacing the target, mark target died (NO Fatal credit to attacker!).
    if (target_died_secondary()) {
        if (out_target_died) *out_target_died = true;
        return false;
    }

    if (hp_loss > 0) {
        // EnvenomPower & ConcoctPower (AfterDamageGiven): unblocked powered attack damage from Player (NOT Osty!) applies Poison!
        if (is_attack && !is_osty_atk && e.alive && e.hp > 0 && !s.done) {
            int16_t env = s.player.powers.get(PowerId::ENVENOM_POWER);
            if (env > 0) {
                uint8_t saved_in_play = s.player.relic_flags2 & RRF2_IN_CARD_PLAY;
                s.player.relic_flags2 &= static_cast<uint8_t>(~RRF2_IN_CARD_PLAY);
                apply_power_ex(s, e.powers, PowerId::POISON_POWER, env, true);
                s.player.relic_flags2 |= saved_in_play;
            }
            int16_t conc = s.player.powers.get(PowerId::CONCOCT_POWER);
            if (conc > 0 && e.alive && e.hp > 0) {
                uint8_t saved_in_play = s.player.relic_flags2 & RRF2_IN_CARD_PLAY;
                s.player.relic_flags2 &= static_cast<uint8_t>(~RRF2_IN_CARD_PLAY);
                apply_power_ex(s, e.powers, PowerId::POISON_POWER, conc, true);
                s.player.relic_flags2 |= saved_in_play;
            }
        }
        if (target_died_secondary()) {
            if (out_target_died) *out_target_died = true;
            return false;
        }
        // Mark deferred AfterAttack / AfterCardPlayed triggers (Skittish fires AFTER multi-hit cards!)
        if (hp_loss > 0 && !is_doom_kill && e.alive && e.hp > 0) {
            if (is_attack) e.hit_this_turn |= 2; // bit 1 = unblocked attack hit during this card

            // FlutterPower (ThievingHopper): decrement per unblocked attack hit; at 0 stun (advancing nextState)!
            if (is_attack) {
                int16_t flt = e.powers.get(PowerId::FLUTTER_POWER);
                if (flt > 0) {
                    flt--;
                    e.powers.set(PowerId::FLUTTER_POWER, flt);
                    if (flt == 0) {
                        if (const ExactMonsterDef* md = get_exact_monster_def(e.id, s.ascension)) {
                            if (e.move_state < md->num_moves) {
                                uint8_t nxt = md->moves[e.move_state].follow_up_node;
                                if (nxt < md->num_moves) e.move_state = nxt;
                            }
                        }
                        e.stunned = 1;
                        e.intent_type = INTENT_UNKNOWN; e.intent_dmg = 0; e.intent_hits = 0;
                    }
                }
            }
            // AsleepPower (Lagavulin Matriarch): waking on HP loss removes Plating(12) + CreatureCmd.Stun(WakeUpMove, "SLASH_MOVE"=1)!
            if (e.powers.get(PowerId::ASLEEP_POWER) > 0) {
                e.powers.set(PowerId::ASLEEP_POWER, 0);
                e.powers.set(PowerId::PLATING_POWER, 0);
                e.move_state = 1; // SLASH_MOVE per LagavulinMatriarch.cs:27 & AsleepPower.cs!
                e.stunned = 1;
                e.intent_type = INTENT_UNKNOWN; e.intent_dmg = 0; e.intent_hits = 0;
            }
            // SlumberPower (Slumbering Beetle): decrement on HP loss; at 0 stun (nextMove="ROLL_OUT_MOVE"=1) & remove Plating!
            int16_t slm = e.powers.get(PowerId::SLUMBER_POWER);
            if (slm > 0) {
                slm--;
                e.powers.set(PowerId::SLUMBER_POWER, slm);
                if (slm == 0) {
                    e.powers.set(PowerId::PLATING_POWER, 0);
                    e.move_state = 1; // ROLL_OUT_MOVE per SlumberPower.cs:29!
                    e.stunned = 1;
                    e.intent_type = INTENT_UNKNOWN; e.intent_dmg = 0; e.intent_hits = 0;
                }
            }
        }

        // PlowPower (Ceremonial Beast): at <= 150 (A0) / 160 (A9+) HP, removes Plow+STR+temp-STR-loss and forces STUN_MOVE (-> BEAST_CRY Phase 2)!
        int16_t plow = e.powers.get(PowerId::PLOW_POWER);
        if (plow > 0 && e.alive && e.hp > 0 && e.hp <= plow) {
            e.powers.set(PowerId::STRENGTH_POWER, 0);
            e.powers.set(PowerId::MANGLE_POWER, 0);
            e.powers.set(PowerId::SHACKLING_POTION_POWER, 0);
            e.powers.set(PowerId::DARK_SHACKLES_POWER, 0);
            e.powers.set(PowerId::PIERCING_WAIL_POWER, 0);
            e.powers.set(PowerId::ENFEEBLING_TOUCH_POWER, 0);
            e.powers.set(PowerId::CRUSH_UNDER_POWER, 0);
            e.powers.set(PowerId::DYING_STAR_POWER, 0);
            e.powers.set(PowerId::MONARCHS_GAZE_STRENGTH_DOWN_POWER, 0);
            e.powers.set(PowerId::PLOW_POWER, 0);
            if (const ExactMonsterDef* md = get_exact_monster_def(e.id, s.ascension)) {
                int stun_mv = find_move_by_intent_and_dmg(*md, INTENT_UNKNOWN, 0);
                if (stun_mv >= 0) force_enemy_move(e, *md, stun_mv, s.ascension);
                else e.stunned = 1;
            } else {
                e.stunned = 1;
            }
        }
        // ShriekPower (Terror Eel): at <= 70 (A0) / 75 (A8+) HP, forces STUN_MOVE (-> TERROR_MOVE 99 Vuln)!
        int16_t shrk = e.powers.get(PowerId::SHRIEK_POWER);
        if (shrk > 0 && e.alive && e.hp > 0 && e.hp <= shrk) {
            e.powers.set(PowerId::SHRIEK_POWER, 0);
            if (const ExactMonsterDef* md = get_exact_monster_def(e.id, s.ascension)) {
                int stun_mv = find_move_by_intent_and_dmg(*md, INTENT_UNKNOWN, 0);
                if (stun_mv >= 0) force_enemy_move(e, *md, stun_mv, s.ascension);
                else e.stunned = 1;
            } else {
                e.stunned = 1;
            }
        }

        if (e.alive && e.hp <= 0) {
            if (out_target_died) *out_target_died = true;
            // Melancholy: any creature death reduces Melancholy combat cost by 1 across all piles!
            // (CompostPower only fires on UNPREVENTED deaths, triggered below after SteamEruption/Adaptable/Reattach/Illusion!)
            on_any_creature_died_melancholy(s, /*trigger_compost=*/false);
            // Fool ImpaledPower.AfterDeath: dislodge all impaled arrows BEFORE phase-reset / powers.clear() / slot reuse!
            if (e.impaled_arrows > 0) {
                dislodge_all_arrows_on_death(s, ei, is_epic_retrieval, epic_energy, 0);
            }
            // 1. WaterfallGiant SteamEruptionPower: stays alive at ABOUT_TO_BLOW_MOVE; clears ALL powers EXCEPT SteamEruption!
            //    Per SteamEruptionPower.cs / Hook.ShouldOwnerDeathTriggerFatal: still counts as a Fatal kill!
            int16_t steam = e.powers.get(PowerId::STEAM_ERUPTION_POWER);
            if (steam > 0) {
                if (is_attack) trigger_showoff_on_fatal(s);
                e.flags |= EF_ABOUT_TO_BLOW;
                e.saved_steam_dmg = steam;
                e.hp = 9999;
                e.max_hp = 9999;
                e.block = 0;
                e.powers.clear();
                clear_enemy_2p_debuff_arrays(e);
                e.powers.set(PowerId::STEAM_ERUPTION_POWER, steam);
                if (const ExactMonsterDef* md = get_exact_monster_def(e.id, s.ascension)) {
                    int ab_mv = find_move_by_special(*md, MS_WATERFALL_ABOUT_TO_BLOW);
                    if (ab_mv >= 0) force_enemy_move(e, *md, ab_mv, s.ascension);
                }
                trigger_gremlin_horn_all_2p(s);
                return true;
            }

            // 2. TestSubject AdaptablePower: 1-turn untargetable RESPAWN_MOVE (Phase 1 100/111 -> Phase 2 200/212 -> Phase 3 300/313)!
            //    Per AdaptablePower.cs / Hook.ShouldOwnerDeathTriggerFatal: still counts as a Fatal kill!
            if (e.powers.get(PowerId::ADAPTABLE_POWER) > 0 && e.phase < 2) {
                if (is_attack) trigger_showoff_on_fatal(s);
                e.alive = 0;
                e.flags |= EF_REVIVING;
                e.hp = 0;
                e.block = 0;
                // STS2: only AdaptablePower has ShouldPowerBeRemovedAfterOwnerDeath => false (Enrage is cleared!)
                e.powers.clear();
                clear_enemy_2p_debuff_arrays(e);
                e.powers.set(PowerId::ADAPTABLE_POWER, 1);
                if (const ExactMonsterDef* md = get_exact_monster_def(e.id, s.ascension)) {
                    int resp_mv = find_move_by_special(*md, MS_TEST_SUBJECT_RESPAWN);
                    if (resp_mv >= 0) force_enemy_move(e, *md, resp_mv, s.ascension);
                }
                trigger_gremlin_horn_all_2p(s);
                return true;
            }

            MonsterId dead_id = e.id;
            int16_t reatt = e.powers.get(PowerId::REATTACH_POWER);
            int16_t illus = e.powers.get(PowerId::ILLUSION_POWER);
            int16_t infst = e.powers.get(PowerId::INFESTED_POWER);
            int16_t stock = e.powers.get(PowerId::STOCK_POWER);
            int16_t surp  = e.powers.get(PowerId::SURPRISE_POWER);
            int16_t stolen = e.stolen_stat;
            bool was_minion = (e.powers.get(PowerId::MINION_POWER) > 0);
            bool was_leader = !was_minion;

            e.alive = 0;
            e.hp = 0;
            e.block = 0;

            // Check if any OTHER enemy is still alive (for Decimillipede Reattach & Illusion revive)
            bool other_alive = false;
            for (int j = 0; j < s.num_enemies; ++j) {
                if (j != ei && s.enemies[j].alive) { other_alive = true; break; }
            }

            // 3. Decimillipede ReattachPower: stays dead for 1 turn (DEAD_MOVE) -> REATTACH_MOVE (25 HP); clears ALL other powers!
            if (reatt > 0 && other_alive) {
                e.flags2 |= EF2_DEAD_SEGMENT;
                e.flags &= static_cast<uint8_t>(~EF_PERFORMED_CUR);
                e.move_state = 3; // DEAD_MOVE
                e.intent_type = INTENT_UNKNOWN;
                e.intent_dmg = 0;
                e.intent_hits = 0;
                e.revive_timer = 2;
                e.powers.clear();
                clear_enemy_2p_debuff_arrays(e);
                e.powers.set(PowerId::REATTACH_POWER, reatt);
                trigger_gremlin_horn_all_2p(s);
                return false; // Feed ONLY triggers on last segment!
            }

            // 4. IllusionPower (IllusionPower.cs:37-45): revives next Enemy turn preserving buffs & ITemporaryPower (Mangle/Shackling),
            //    while clearing all non-temporary Debuffs (Vuln, Weak, Frail, Demise, Debilitate, Poison, Strangle, Slow, Shrink, Constrict)!
            if (illus > 0 && other_alive) {
                e.flags |= EF_REVIVING;
                e.powers.set(PowerId::VULNERABLE_POWER, 0);
                e.powers.set(PowerId::WEAK_POWER, 0);
                e.powers.set(PowerId::FRAIL_POWER, 0);
                e.powers.set(PowerId::DEMISE_POWER, 0);
                e.powers.set(PowerId::DEBILITATE_POWER, 0);
                e.powers.set(PowerId::POISON_POWER, 0);
                e.powers.set(PowerId::STRANGLE_POWER, 0);
                e.strangle_by_slot[0] = 0; e.strangle_by_slot[1] = 0;
                e.powers.set(PowerId::SLOW_POWER, 0);
                e.powers.set(PowerId::SHRINK_POWER, 0);
                e.powers.set(PowerId::CONSTRICT_POWER, 0);
                e.powers.set(PowerId::DOOM_POWER, 0);
                e.powers.set(PowerId::OBLIVION_POWER, 0);
                e.oblivion_by_slot[0] = 0; e.oblivion_by_slot[1] = 0;
                e.powers.set(PowerId::SIC_EM_POWER, 0);
                e.sic_em_by_slot[0] = 0; e.sic_em_by_slot[1] = 0;
                e.powers.set(PowerId::HANG_POWER, 0);
                e.powers.set(PowerId::DISLIKE_YOU_POWER, 0);
                e.powers.set(PowerId::CONQUEROR_POWER, 0);
                e.powers.set(PowerId::KNOCKDOWN_POWER, 0);
                e.powers.set(PowerId::FLANKING_POWER, 0);
                e.powers.set(PowerId::TAG_TEAM_POWER, 0);
                e.knockdown_by_slot[0] = 0; e.knockdown_by_slot[1] = 0;
                e.flanking_by_slot[0] = 0; e.flanking_by_slot[1] = 0;
                e.knockdown_flanking_mult[0] = 1; e.knockdown_flanking_mult[1] = 1;
                e.tag_team_extra[0] = 0; e.tag_team_extra[1] = 0;
                trigger_gremlin_horn_all_2p(s);
                return false;
            }

            // R2 P2-3: True unprevented enemy death -> fire CompostPower!
            if (s.num_players > 1) {
                int32_t comp_e = 0;
                if (!s.player.is_downed && s.player.hp > 0) comp_e += std::max<int32_t>(0, s.player.powers.get(PowerId::COMPOST_POWER));
                if (!s.ally.is_downed && s.ally.hp > 0) comp_e += std::max<int32_t>(0, s.ally.powers.get(PowerId::COMPOST_POWER));
                if (comp_e > 0) {
                    if (!s.player.is_downed && s.player.hp > 0) s.player.energy = static_cast<int8_t>(std::min<int32_t>(99, static_cast<int32_t>(s.player.energy) + comp_e));
                    if (!s.ally.is_downed && s.ally.hp > 0) s.ally.energy = static_cast<int8_t>(std::min<int32_t>(99, static_cast<int32_t>(s.ally.energy) + comp_e));
                }
            }

            int16_t heist_amt = e.powers.get(PowerId::HEIST_POWER);
            e.powers.clear();
            clear_enemy_2p_debuff_arrays(e);
            // ThievingHopper SwipePower: killing it returns stolen card POST-COMBAT (not mid-combat to hand!)
            // Since stolen_card_escaped stays 0, r.deck keeps the card cleanly in settle_finished_combat.
            e.stolen_card = CardInstance{};
            e.stolen_card_p1 = CardInstance{};
            // FatGremlin HeistPower: killing it recovers stolen gold for ALL players (including downed, CIL BeforeDeath)!
            if (heist_amt > 0) {
                const uint8_t saved_slot = s.actor_slot;
                const uint8_t np_h = (s.num_players > 1) ? 2 : 1;
                for (uint8_t ps = 0; ps < np_h; ++ps) {
                    if (s.num_players > 1) set_active_player(s, ps);
                    int32_t rec = std::min<int32_t>(heist_amt, static_cast<int32_t>(s.stolen_gold_lost));
                    s.stolen_gold_lost = static_cast<uint16_t>(s.stolen_gold_lost - rec);
                    s.player_gold += rec;
                }
                if (s.num_players > 1) set_active_player(s, saved_slot);
            }

            // 5. On-death caster debuff cleanup & stat restoration (100% exact sts2.dll!)
            if (dead_id == MonsterId::SPECTRAL_KNIGHT) {
                for_each_alive_player_combat(s, [&]() {
                    s.player.powers.set(PowerId::HEX_POWER, 0);
                    clear_affliction_all_piles(s, AFF_HEXED);
                });
            } else if (dead_id == MonsterId::MAGI_KNIGHT) {
                for_each_alive_player_combat(s, [&]() {
                    s.player.powers.set(PowerId::DAMPEN_POWER, 0);
                    auto restore_dampen = [](auto& pile) {
                        for (int i = 0; i < pile.count; ++i) {
                            if (pile.cards[i].enchant_flags & CEF_DAMPENED_UPG) {
                                pile.cards[i].flags |= CF_UPGRADED;
                                pile.cards[i].enchant_flags &= static_cast<uint8_t>(~CEF_DAMPENED_UPG);
                            }
                        }
                    };
                    restore_dampen(s.player.hand);
                    restore_dampen(s.player.draw);
                    restore_dampen(s.player.discard);
                    restore_dampen(s.player.exhaust);
                });
            } else if (dead_id == MonsterId::SLITHERING_STRANGLER) {
                for_each_alive_player_combat(s, [&]() { s.player.powers.set(PowerId::CONSTRICT_POWER, 0); });
            } else if (dead_id == MonsterId::SHRINKER_BEETLE) {
                for_each_alive_player_combat(s, [&]() { s.player.powers.set(PowerId::SHRINK_POWER, 0); });
            } else if (dead_id == MonsterId::THE_LOST && (stolen > 0 || e.stolen_stat_p1 > 0)) {
                const int16_t st0 = stolen;
                const int16_t st1 = e.stolen_stat_p1;
                e.stolen_stat_p1 = 0;
                for_each_alive_player_combat(s, [&]() {
                    const int16_t amt = (s.num_players > 1 && s.actor_slot == 1) ? st1 : st0;
                    if (amt > 0) apply_power(s.player.powers, PowerId::STRENGTH_POWER, amt);
                });
            } else if (dead_id == MonsterId::THE_FORGOTTEN && (stolen > 0 || e.stolen_stat_p1 > 0)) {
                const int16_t st0 = stolen;
                const int16_t st1 = e.stolen_stat_p1;
                e.stolen_stat_p1 = 0;
                for_each_alive_player_combat(s, [&]() {
                    const int16_t amt = (s.num_players > 1 && s.actor_slot == 1) ? st1 : st0;
                    if (amt > 0) apply_power(s.player.powers, PowerId::DEXTERITY_POWER, amt);
                });
            } else if (dead_id == MonsterId::TORCH_HEAD_AMALGAM) {
                // Queen Phase 2 trigger: set EF2_AMALGAM_DIED; if Queen is on BURN_BRIGHT, immediately switch to ENRAGE!
                for (int j = 0; j < s.num_enemies; ++j) {
                    if (s.enemies[j].alive && s.enemies[j].id == MonsterId::QUEEN) {
                        s.enemies[j].flags2 |= EF2_AMALGAM_DIED;
                        if (const ExactMonsterDef* qmd = get_exact_monster_def(MonsterId::QUEEN, s.ascension)) {
                            if (s.enemies[j].move_state < qmd->num_moves &&
                                qmd->moves[s.enemies[j].move_state].special_move == MS_QUEEN_BURN_BRIGHT) {
                                // Find ENRAGE_MOVE (self_str == 2, intent == INTENT_BUFF)
                                for (int k = 0; k < qmd->num_moves; ++k) {
                                    if (qmd->moves[k].intent_type == INTENT_BUFF && qmd->moves[k].self_str > 0) {
                                        force_enemy_move(s.enemies[j], *qmd, k, s.ascension);
                                        break;
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // 6. Death-Spawners: Infested (4 real stunned Wrigglers), Stock (Axebot 70/80->80/90->90/100), Surprise (Sneaky+FatGremlin)
            if (infst > 0) {
                for (int k = 0; k < 4; ++k) {
                    // StartStunned = true -> keep INTENT_UNKNOWN (SPAWNED_MOVE), do NOT overwrite intent!
                    spawn_exact_enemy(s, MonsterId::WRIGGLER, static_cast<uint8_t>(k), -1, -1, false, /*start_stunned=*/true, false);
                }
            }
            if (stock > 0) {
                int16_t next_stock = static_cast<int16_t>(stock - 1);
                uint8_t resp_cnt = static_cast<uint8_t>(2 - next_stock);
                int16_t next_hp = static_cast<int16_t>((s.ascension >= 8 ? 80 : 70) + 10 * resp_cnt);
                int ai = spawn_exact_enemy(s, MonsterId::AXEBOT, 0, ei, next_hp, false, false, false);
                if (ai >= 0) {
                    s.enemies[ai].powers.set(PowerId::STOCK_POWER, next_stock);
                    s.enemies[ai].counter = resp_cnt;
                    s.enemies[ai].flags2 &= static_cast<uint8_t>(~EF2_NEEDS_FIRST_ROLL);
                    if (!s.player.is_player_turn) s.enemies[ai].flags2 |= EF2_STUN_RESUME;
                    if (const ExactMonsterDef* amd = get_exact_monster_def(MonsterId::AXEBOT, s.ascension)) {
                        int boot_mv = find_move_by_special(*amd, MS_AXEBOT_BOOT_UP);
                        if (boot_mv >= 0) force_enemy_move(s.enemies[ai], *amd, boot_mv, s.ascension);
                    }
                }
            }
            if (surp > 0) {
                // SurprisePower.cs:34-35: rolls FatGremlin HP FIRST (CreateCreature), then adds SneakyGremlin FIRST, then FatGremlin SECOND!
                // Both already have SPAWNED_MOVE as move[0] (-> TACKLE_MOVE / FLEE_MOVE), so place directly on move[0]!
                int16_t fat_hp = roll_unique_monster_hp(s, MonsterId::FAT_GREMLIN);
                int s1 = spawn_exact_enemy(s, MonsterId::SNEAKY_GREMLIN, 0, -1, -1, false, false, false);
                if (s1 >= 0) {
                    s.enemies[s1].flags2 &= static_cast<uint8_t>(~EF2_NEEDS_FIRST_ROLL);
                    if (!s.player.is_player_turn) s.enemies[s1].flags2 |= EF2_STUN_RESUME;
                    s.enemies[s1].move_state = 0;
                    sync_exact_enemy_intent(s.enemies[s1], s.ascension);
                }
                int s2 = spawn_exact_enemy(s, MonsterId::FAT_GREMLIN, 1, -1, fat_hp, false, false, false);
                if (s2 >= 0) {
                    if (stolen > 0) {
                        s.enemies[s2].powers.set(PowerId::HEIST_POWER, stolen);
                    }
                    s.enemies[s2].flags2 &= static_cast<uint8_t>(~EF2_NEEDS_FIRST_ROLL);
                    if (!s.player.is_player_turn) s.enemies[s2].flags2 |= EF2_STUN_RESUME;
                    s.enemies[s2].move_state = 0;
                    sync_exact_enemy_intent(s.enemies[s2], s.ascension);
                }
            }

            // 7. On-ally-death reactions: CrabRage (+6 STR, +99 Block + auto-face!), Ravenous (+STR & Stun), Minion abandon!
            bool any_leader_alive = false;
            for (int j = 0; j < s.num_enemies; ++j) {
                if (!s.enemies[j].alive) continue;
                if (s.enemies[j].powers.get(PowerId::MINION_POWER) <= 0) any_leader_alive = true;
                if (s.enemies[j].powers.get(PowerId::CRAB_RAGE_POWER) > 0) {
                    apply_power(s.enemies[j].powers, PowerId::STRENGTH_POWER, 6); // Exact +6 STR (CrabRagePower.cs:416)!
                    // Exact v0.115.0 CIL: CrabRagePower uses ValueProp.Unpowered (4), NOT ValueProp.Move (8) -> 99 Block (1.0x in 2P)!
                    s.enemies[j].block = static_cast<int16_t>(std::min<int32_t>(999, s.enemies[j].block + 99));
                    s.enemies[j].powers.set(PowerId::CRAB_RAGE_POWER, 0);
                    const uint8_t surv_side = surrounded_enemy_side(s.enemies[j], j);
                    s.player.facing_enemy = surv_side; // Auto-face survivor (SurroundedPower.cs:38-44)!
                    if (s.num_players > 1) s.ally.facing_enemy = surv_side;
                }
                int16_t rav = s.enemies[j].powers.get(PowerId::RAVENOUS_POWER);
                if (rav > 0) {
                    apply_power(s.enemies[j].powers, PowerId::STRENGTH_POWER, rav);
                    s.enemies[j].stunned = 1;
                    s.enemies[j].intent_type = INTENT_UNKNOWN;
                    s.enemies[j].intent_dmg = 0;
                    s.enemies[j].intent_hits = 0;
                }
            }
            if (was_leader && !any_leader_alive) {
                for (int j = 0; j < s.num_enemies; ++j) {
                    if (s.enemies[j].powers.get(PowerId::MINION_POWER) > 0) {
                        s.enemies[j].alive = 0;
                        s.enemies[j].hp = 0;
                        s.enemies[j].flags &= static_cast<uint8_t>(~EF_REVIVING);
                        s.enemies[j].powers.clear();
                        clear_enemy_2p_debuff_arrays(s.enemies[j]);
                    }
                }
            }
            // If ALL enemies are dead (no live & no reviving), clear dead-segment flags so combat ends!
            bool any_active = false;
            for (int j = 0; j < s.num_enemies; ++j) {
                if (s.enemies[j].alive || (s.enemies[j].flags & EF_REVIVING)) { any_active = true; break; }
            }
            if (!any_active) {
                for (int j = 0; j < s.num_enemies; ++j) {
                    s.enemies[j].flags2 &= static_cast<uint8_t>(~EF2_DEAD_SEGMENT);
                    s.enemies[j].revive_timer = 0;
                }
            } else {
                trigger_gremlin_horn_all_2p(s);
            }
            if (is_attack && illus == 0) {
                // ShowOffPower.CountsAsKill (v0.115.0): excludes IllusionPower, INCLUDES MinionPower, gated on Shot attack kill!
                trigger_showoff_on_fatal(s);
            }
            return !was_minion; // MinionPower.ShouldOwnerDeathTriggerFatal() => false!
        }
    }
    // Surviving enemy hit by powered attack: decrement Fool ImpaledPower HitCounter (3 -> 2 -> 1 -> 0 -> FIFO dislodge)!
    if (is_attack && e.alive && !(e.flags & EF_REVIVING) && e.impaled_arrows > 0) {
        on_enemy_hit_by_powered_attack_impaled(s, ei, is_epic_retrieval, epic_energy, 0);
    }
    return false;
}

// Snapshot alive enemies BEFORE non-attack AoE damage so death-spawners (PhrogParasite/Axebot/GremlinMerc)
// cannot be hit by the same AoE wave that killed their host!
inline void deal_aoe_non_attack_damage(CombatState& s, int32_t dmg, bool unblockable = false) noexcept {
    int snap_n = std::min<int>(s.num_enemies, MAX_ENEMIES);
    uint8_t snap_alive[MAX_ENEMIES] = {};
    for (int i = 0; i < snap_n; ++i) {
        if (s.enemies[i].alive) snap_alive[i] = 1;
    }
    for (int i = 0; i < snap_n && !s.done; ++i) {
        if (snap_alive[i] && s.enemies[i].alive) {
            deal_damage_to_enemy_ex(s, i, dmg, /*is_attack=*/false, nullptr, unblockable);
        }
    }
}

inline void deal_aoe_orb_damage(CombatState& s, int32_t dmg, bool unblockable = false) noexcept {
    int snap_n = std::min<int>(s.num_enemies, MAX_ENEMIES);
    uint8_t snap_alive[MAX_ENEMIES] = {};
    for (int i = 0; i < snap_n; ++i) {
        if (s.enemies[i].alive && !(s.enemies[i].flags & EF_REVIVING)) snap_alive[i] = 1;
    }
    for (int i = 0; i < snap_n && !s.done; ++i) {
        if (snap_alive[i] && s.enemies[i].alive && !(s.enemies[i].flags & EF_REVIVING)) {
            deal_damage_to_enemy_ex(s, i, dmg, /*is_attack=*/false, nullptr, unblockable);
        }
    }
}

inline void gain_player_block(CombatState& s, int32_t amt, bool is_card_block = false) noexcept {
    if (amt <= 0) return;
    if (!is_card_block) {
        int16_t smeld = s.player.powers.get(PowerId::SHADOWMELD_POWER);
        if (smeld > 0) {
            int shift = std::min<int>(10, static_cast<int>(smeld));
            amt = std::min<int32_t>(9999, amt << shift);
        }
    }
    s.player.block = static_cast<int16_t>(std::min<int32_t>(9999, s.player.block + amt));
    // BeaconOfHopePower (2P, AfterBlockGained): exact sts2.dll per-instance guard on `this` (`s.player.mp_guard_flags` bit 0).
    // Mutual BeaconOfHope echoes once from partner's independent instance before both flags are set!
    if (s.num_players > 1 && s.player.is_player_turn && !s.ally.is_downed && s.ally.hp > 0 &&
        amt >= 2 && !(s.player.mp_guard_flags & 1u) &&
        s.player.powers.get(PowerId::BEACON_OF_HOPE_POWER) > 0) {
        s.player.mp_guard_flags |= 1u;
        gain_ally_block_2p(s, amt / 2, false);
        s.player.mp_guard_flags &= static_cast<uint8_t>(~1u);
    }
    int16_t jug = s.player.powers.get(PowerId::JUGGERNAUT_POWER);
    if (jug > 0) {
        int ei = pick_random_alive_enemy(s);
        if (ei >= 0) {
            deal_damage_to_enemy_ex(s, ei, jug, /*is_attack=*/false);
        }
    }
}

inline void update_red_skull(CombatState& s) noexcept {
    auto& p = s.player;
    if (!(p.relic_mask & RF_RED_SKULL) || p.hp <= 0) return;
    bool below_half = (p.hp <= (p.max_hp / 2));
    bool is_active = (p.relic_flags & RRF_RED_SKULL_ACTIVE) != 0;
    if (below_half && !is_active) {
        p.relic_flags |= RRF_RED_SKULL_ACTIVE;
        apply_power_ex(s, p.powers, PowerId::STRENGTH_POWER, 3, true);
    } else if (!below_half && is_active) {
        p.relic_flags &= static_cast<uint16_t>(~RRF_RED_SKULL_ACTIVE);
        p.powers.add(PowerId::STRENGTH_POWER, -3);
    }
}

inline void heal_player(CombatState& s, int32_t amt) noexcept {
    if (amt <= 0 || s.player.hp <= 0) return;
    s.player.hp = static_cast<int16_t>(std::min<int32_t>(s.player.max_hp, static_cast<int32_t>(s.player.hp) + amt));
    update_red_skull(s);
}

inline bool try_lizard_tail(CombatState& s) noexcept {
    auto& p = s.player;
    if (p.hp <= 0 && (p.relic_mask & RF_LIZARD_TAIL) && !(p.relic_flags & RRF_LIZARD_TAIL_USD)) {
        p.relic_flags |= RRF_LIZARD_TAIL_USD;
        p.hp = static_cast<int16_t>(std::max<int32_t>(1, p.max_hp / 2));
        update_red_skull(s);
        return true;
    }
    return false;
}

inline void check_unceasing_top(CombatState& s, int depth) noexcept {
    auto& p = s.player;
    if (!s.done && p.is_player_turn && s.choice.mode == CHOICE_NONE &&
        (p.relic_mask & RF_UNCEASING_TOP) && p.hand.count == 0 &&
        (p.draw.count + p.discard.count) > 0 && depth < 12) {
        draw_cards(s, 1, false, depth + 1);
    }
}

inline void deal_damage_to_player(
    CombatState& s,
    int32_t dmg,
    bool unblockable = false,
    bool is_powered_attack = true,
    EnemyState* attacker = nullptr,
    int16_t* rupture_deferred = nullptr) noexcept
{
    auto& p = s.player;
    // Exact sts2.dll WuppysLoyaltyPower.ModifyPreBlockDamageTarget (CreatureCmd::GetDamageResults):
    // Powered attacks hitting Player redirect PRE-BLOCK damage to alive Wuppy; if Wuppy absorbs 100%, Player is NOT hit!
    bool wuppy_fully_absorbed = false;
    bool wuppy_died_deferred = false;
    if (is_powered_attack && dmg > 0 && p.wuppy_hp > 0) {
        if (p.powers.get(PowerId::INTANGIBLE_POWER) > 0 && dmg > 1) dmg = 1;
        int32_t wuppy_take = std::min<int32_t>(dmg, static_cast<int32_t>(p.wuppy_hp));
        p.wuppy_hp = static_cast<int16_t>(p.wuppy_hp - wuppy_take);
        wuppy_died_deferred = (wuppy_take > 0 && p.wuppy_hp == 0);
        dmg -= wuppy_take;
        if (dmg <= 0) {
            wuppy_fully_absorbed = true;
        }
    }
    // ThornsPower (BeforeDamageReceived): fires BEFORE attack damage on Player (exact sts2.dll: fires even under CoveredPower; skipped if Wuppy absorbed hit)!
    if (is_powered_attack && !wuppy_fully_absorbed && attacker != nullptr && attacker->alive) {
        int a_idx = static_cast<int>(attacker - s.enemies);
        if (a_idx >= 0 && a_idx < s.num_enemies) {
            int16_t th = p.powers.get(PowerId::THORNS_POWER);
            if (th > 0) {
                deal_damage_to_enemy_ex(s, a_idx, th, /*is_attack=*/false);
            }
        }
    }
    int32_t blocked_amt = 0;
    if (dmg > 0) {
        // Exact sts2.dll IntangiblePower.ModifyDamageCap: runs in Hook.ModifyDamage BEFORE Block and BEFORE Osty!
        if (p.powers.get(PowerId::INTANGIBLE_POWER) > 0 && dmg > 1) {
            dmg = 1;
        }
        int32_t hp_loss = dmg;
        if (!unblockable) {
            int32_t blocked = std::min<int32_t>(p.block, dmg);
            blocked_amt = blocked;
            p.block = static_cast<int16_t>(p.block - blocked);
            hp_loss = dmg - blocked;
        }
        // Exact DieForYouPower (ModifyUnblockedDamageTarget): powered attacks hitting Player redirect unblocked
        // damage to alive Osty BEFORE Player's TungstenRod/BeatingRemnant/Buffer!
        // Overkill spills back to Player and THEN passes through Player's AfterOsty modifiers!
        // Defer NecroMastery & Melancholy until AFTER both Osty & Player overflow HP losses are applied (CreatureCmd.cs:156-167,365-377).
        int32_t osty_take_deferred = 0;
        bool osty_died_deferred = false;
        if (is_powered_attack && hp_loss > 0 && p.osty_alive && p.osty_hp > 0) {
            osty_take_deferred = std::min<int32_t>(hp_loss, static_cast<int32_t>(p.osty_hp));
            p.osty_hp = static_cast<int16_t>(p.osty_hp - osty_take_deferred);
            hp_loss -= osty_take_deferred;
            osty_died_deferred = (p.osty_hp <= 0);
            if (osty_died_deferred) {
                p.osty_hp = 0;
                p.osty_alive = 0;
            }
        }
        if (hp_loss > 0 && (p.relic_mask & RF_TUNGSTEN_ROD)) {
            hp_loss = std::max<int32_t>(0, hp_loss - 1);
        }
        if (hp_loss > 0 && (p.relic_mask & RF_BEATING_REMNANT)) {
            int32_t rem_cap = std::max<int32_t>(0, 20 - static_cast<int32_t>(p.hp_lost_dmg_turn));
            if (hp_loss > rem_cap) hp_loss = rem_cap;
        }
        // BufferPower (LuckyTonic): prevents next HP loss from damage, consumes 1 stack!
        if (hp_loss > 0) {
            int16_t buf = p.powers.get(PowerId::BUFFER_POWER);
            if (buf > 0) {
                p.powers.set(PowerId::BUFFER_POWER, static_cast<int16_t>(buf - 1));
                hp_loss = 0;
            }
        }
        if (hp_loss > 0) {
            int32_t actual = std::min<int32_t>(p.hp, hp_loss);
            p.hp = static_cast<int16_t>(p.hp - actual);
            s.hp_lost_raw = static_cast<int16_t>(s.hp_lost_raw + actual);
            p.hp_lost_dmg_turn = static_cast<uint16_t>(std::min<int32_t>(9999, static_cast<int32_t>(p.hp_lost_dmg_turn) + actual));
            p.lost_hp_this_turn = 1;
            p.times_damaged_combat++;
            // LavaLamp (sts2.dll AfterDamageReceived): breaks on UnblockedDamage > 0 && !ValueProp.Unblockable
            if (!unblockable && actual > 0) {
                p.relic_flags2 |= RRF2_LAVA_LAMP_BROKEN;
            }
            // EmotionChip (sts2.dll AfterDamageReceived): arms on any UnblockedDamage > 0!
            if (actual > 0 && (p.defect_relic_mask & DRF_EMOTION_CHIP)) {
                p.defect_turn_flags |= DTF_EMOTION_CHIP_RDY;
            }

            // TheGambitPower: taking unblocked powered attack damage kills the player immediately!
            if (is_powered_attack && p.powers.get(PowerId::THE_GAMBIT_POWER) > 0) {
                p.powers.set(PowerId::THE_GAMBIT_POWER, 0);
                p.hp = 0;
            }

            if (p.hp <= 0) {
                if (!try_fairy_in_a_bottle(s)) {
                    try_lizard_tail(s);
                }
                if (p.hp <= 0 && p.osty_alive) {
                    p.osty_hp = 0;
                    p.osty_alive = 0;
                }
            }
            update_red_skull(s);

            if (p.hp > 0) {
                if (p.relic_mask & RF_SELF_FORMING_CLAY) {
                    p.powers.add(PowerId::SELF_FORMING_CLAY_POWER, 3);
                }
                if (p.is_player_turn && (p.relic_mask & RF_DEMON_TONGUE) && !(p.relic_flags & RRF_DEMON_TONGUE_USD) && actual > 0) {
                    p.relic_flags |= RRF_DEMON_TONGUE_USD;
                    heal_player(s, actual);
                }
                if (!s.done && (p.relic_mask & RF_CENTENNIAL_PUZZLE) && !(p.relic_flags & RRF_CENTENNIAL_USD)) {
                    p.relic_flags |= RRF_CENTENNIAL_USD;
                    draw_cards(s, 3, false, 0);
                }
            }

            if (p.is_player_turn && p.hp > 0) {
                int16_t rup = p.powers.get(PowerId::RUPTURE_POWER);
                if (rup > 0) {
                    if (rupture_deferred != nullptr) {
                        *rupture_deferred = static_cast<int16_t>(*rupture_deferred + rup);
                    } else {
                        apply_power_ex(s, p.powers, PowerId::STRENGTH_POWER, rup, true);
                    }
                }
                int16_t inf = p.powers.get(PowerId::INFERNO_POWER);
                if (inf > 0) {
                    deal_aoe_non_attack_damage(s, inf);
                }
            }
        }
        // Fire deferred Osty AfterCurrentHpChanged (NecroMastery) & death (Melancholy) AFTER Player overflow HP loss!
        if (osty_take_deferred > 0 && p.hp > 0 && !s.done) {
            int16_t nm = p.powers.get(PowerId::NECRO_MASTERY_POWER);
            if (nm > 0) {
                deal_aoe_non_attack_damage(s, osty_take_deferred * static_cast<int32_t>(nm), /*unblockable=*/true);
            }
        }
        if (osty_died_deferred && (p.hp > 0 || s.num_players > 1) && !s.done) {
            on_any_creature_died_melancholy(s, /*trigger_compost=*/true);
        }
    }
    if (wuppy_died_deferred && (p.hp > 0 || s.num_players > 1) && !s.done) {
        on_any_creature_died_melancholy(s, /*trigger_compost=*/true);
    }
    // FlameBarrierPower & ReflectPower (AfterDamageReceived):
    //   - FlameBarrier fires even on 0-dmg powered enemy attacks hitting Player (skipped if Wuppy fully absorbed hit!)
    //   - ReflectPower deals blocked_amt unpowered dmg back to attacker when blocked_amt > 0 (stacking extends turns, not dmg!)
    if (is_powered_attack && !wuppy_fully_absorbed && p.hp > 0 && !s.done && attacker != nullptr && attacker->alive) {
        int a_idx = static_cast<int>(attacker - s.enemies);
        if (a_idx >= 0 && a_idx < s.num_enemies) {
            int16_t fb = p.powers.get(PowerId::FLAME_BARRIER_POWER);
            if (fb > 0) {
                deal_damage_to_enemy_ex(s, a_idx, fb, /*is_attack=*/false);
            }
            if (blocked_amt > 0 && p.hp > 0 && !s.done && attacker->alive &&
                p.powers.get(PowerId::REFLECT_POWER) > 0) {
                deal_damage_to_enemy_ex(s, a_idx, blocked_amt, /*is_attack=*/false);
            }
        }
    }
}

inline void exhaust_card(CombatState& s, CardInstance c, bool caused_by_ethereal = false, int depth = 0) noexcept {
    c.cost_delta_turn = 0;
    c.cost_delta_until_played = 0;
    c.flags &= static_cast<uint8_t>(~CF_FREE_TURN);
    c.star_free_flags &= static_cast<uint8_t>(~SFF_FREE_TURN);
    s.player.exhaust.push_back(c);
    s.player.exhausted_this_turn = 1;
    if (s.total_cards_exhausted_combat < 60000) s.total_cards_exhausted_combat++;
    // Midnight (2P, AfterCardExhausted): -1 combat cost on ALL Midnight cards owned by ANY player!
    {
        auto dec_midnight = [](auto& pile) {
            for (int i = 0; i < pile.count; ++i) {
                if (pile.cards[i].id == CardId::MIDNIGHT && pile.cards[i].cost_delta_combat > -60) {
                    pile.cards[i].cost_delta_combat--;
                }
            }
        };
        dec_midnight(s.player.hand);
        dec_midnight(s.player.draw);
        dec_midnight(s.player.discard);
        dec_midnight(s.player.exhaust);
        if (s.num_players > 1) {
            dec_midnight(s.ally.hand);
            dec_midnight(s.ally.draw);
            dec_midnight(s.ally.discard);
            dec_midnight(s.ally.exhaust);
        }
    }

    int16_t fnp = s.player.powers.get(PowerId::FEEL_NO_PAIN_POWER);
    if (fnp > 0) {
        gain_player_block(s, fnp, false);
    }
    int16_t de = s.player.powers.get(PowerId::DARK_EMBRACE_POWER);
    if (de > 0 && !caused_by_ethereal && depth < 12) {
        draw_cards(s, de, false, depth + 1);
    }
    if (c.id == CardId::DRUM_OF_BATTLE) {
        bool upg = (c.flags & CF_UPGRADED) != 0;
        int play_mult = 1 + static_cast<int>((c.enchant_flags & CEF_REPLAY_MASK) >> CEF_REPLAY_SHIFT);
        if (c.enchant_id == static_cast<uint8_t>(EnchantId::SPIRAL) ||
            (c.enchant_id == static_cast<uint8_t>(EnchantId::GLAM) && !(c.enchant_flags & CEF_USED))) {
            play_mult += 1;
        }
        int16_t dup = s.player.powers.get(PowerId::DUPLICATION_POWER);
        if (dup > 0) {
            play_mult += 1;
            s.player.powers.set(PowerId::DUPLICATION_POWER, static_cast<int16_t>(dup - 1));
        }
        s.player.energy = static_cast<int8_t>(std::min<int>(99, s.player.energy + (upg ? 3 : 2) * play_mult));
    }
    if ((s.player.relic_mask & RF_CHARONS_ASHES) && !s.done && depth < 12) {
        deal_aoe_non_attack_damage(s, 3);
    }
    // BurningSticks: first time each combat you Exhaust a Skill -> add a copy into your Hand!
    if ((s.player.relic_mask2 & RF2_BURNING_STICKS) &&
        !(s.player.relic_flags2 & RRF2_BURNING_STICKS_USD) && !s.done) {
        const CardMeta cm = get_card_meta(c.id);
        if (get_effective_card_type(c, cm) == CT_SKILL) {
            s.player.relic_flags2 |= RRF2_BURNING_STICKS_USD;
            CardInstance copy = c;
            copy.sort_key = s.next_sort_key++;
            copy.deck_slot = 0xFF;
            if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(copy);
            else if (s.player.discard.count < MAX_PILE) s.player.discard.push_back(copy);
            on_card_generated_by_player(s, depth + 1);
        }
    }
    // ForgottenSoul (sts2.dll): whenever you Exhaust a card -> deal 1 unpowered dmg to random enemy!
    if ((s.player.event_relic_mask & ERF_FORGOTTEN_SOUL) && !s.done) {
        int rt = pick_random_alive_enemy(s);
        if (rt >= 0) deal_damage_to_enemy_ex(s, rt, 1, /*is_attack=*/false);
    }
    // JossPaper (sts2.dll): every 5 cards Exhausted -> draw 1 card!
    // Ethereal exhausts defer draw until AfterSideTurnEnd (after end-of-turn hand discard).
    if ((s.player.relic_mask2 & RF2_JOSS_PAPER) && !s.done && depth < 12) {
        if (s.player.joss_paper_ctr < 250) s.player.joss_paper_ctr++;
        if (!caused_by_ethereal && s.player.joss_paper_ctr >= 5) {
            s.player.joss_paper_ctr = static_cast<uint8_t>(s.player.joss_paper_ctr - 5);
            draw_cards(s, 1, false, depth + 1);
        }
    }
}

inline int count_strikes_in_combat(const CombatState& s, bool playing_is_strike) noexcept {
    // Exact sts2.dll PerfectedStrike.cs: counts CardTag.Strike across ALL piles (Hand + Draw + Discard + Exhaust + Play)!
    int cnt = playing_is_strike ? 1 : 0;
    for (int i = 0; i < s.player.hand.count; ++i)
        if (is_strike_card(s.player.hand.cards[i].id)) cnt++;
    for (int i = 0; i < s.player.draw.count; ++i)
        if (is_strike_card(s.player.draw.cards[i].id)) cnt++;
    for (int i = 0; i < s.player.discard.count; ++i)
        if (is_strike_card(s.player.discard.cards[i].id)) cnt++;
    for (int i = 0; i < s.player.exhaust.count; ++i)
        if (is_strike_card(s.player.exhaust.cards[i].id)) cnt++;
    return cnt;
}

inline int32_t dingy_dagger_damage(const CardInstance& c) noexcept {
    // DingyDagger.cs:24,35: unlimited upgrades (+3 + CurrentUpgradeLevel -> 7, 11, 16, 22, 29, 37...)!
    int32_t lvl = (c.misc > 0) ? static_cast<int32_t>(c.misc) : ((c.flags & CF_UPGRADED) ? 1 : 0);
    return 7 + 3 * lvl + (lvl * (lvl + 1)) / 2;
}

inline bool is_card_upgradable(const CardInstance& c) noexcept {
    if (c.id == CardId::DINGY_DAGGER) return true;
    if (c.flags & CF_UPGRADED) return false;
    const CardMeta m = get_card_meta(c.id);
    return m.type != CT_STATUS && m.type != CT_CURSE && c.id != CardId::NONE;
}

inline void upgrade_card_in_place(CardInstance& c) noexcept {
    if (!is_card_upgradable(c)) return;
    if (c.id == CardId::DINGY_DAGGER) {
        if (c.misc == 0 && (c.flags & CF_UPGRADED)) c.misc = 1;
        if (c.misc < 100) c.misc++;
        c.flags |= CF_UPGRADED;
        return;
    }
    c.flags |= CF_UPGRADED;
    const CardMeta m = get_card_meta(c.id);
    if (m.meta_flags & CMF_UPG_INNATE) c.flags |= CF_INNATE;
    if (m.meta_flags & CMF_UPG_RETAIN) c.flags |= CF_RETAIN;
    if (m.meta_flags & CMF_UPG_NO_EXHAUST) c.flags &= static_cast<uint8_t>(~CF_EXHAUST);
    if (m.meta_flags & CMF_UPG_NO_ETHEREAL) c.flags &= static_cast<uint8_t>(~CF_ETHEREAL);
}

// Exact STS2 CardPileCmd.Shuffle:
// Merges discard into draw, sorts by (id, sort_key) (StableShuffle), then UnstableShuffle(shuffle_rng).
inline void shuffle_discard_into_draw(CombatState& s, bool force_empty_shuffle = false) noexcept {
    auto& p = s.player;
    if (p.discard.count == 0 && !force_empty_shuffle) return;
    for (int i = 0; i < p.discard.count; ++i) {
        p.draw.push_back(p.discard.cards[i]);
    }
    p.discard.clear();
    // StableShuffle: exact replica of sts2 CardModel.CompareTo:
    //   (id, is_upgraded, resolved_energy_cost, misc_dynamic_var, sort_key)
    std::stable_sort(p.draw.cards, p.draw.cards + p.draw.count,
              [&s](const CardInstance& a, const CardInstance& b) {
                  if (a.id != b.id) return static_cast<uint16_t>(a.id) < static_cast<uint16_t>(b.id);
                  uint8_t ua = (a.flags & CF_UPGRADED) ? 1 : 0;
                  uint8_t ub = (b.flags & CF_UPGRADED) ? 1 : 0;
                  if (ua != ub) return ua < ub;
                  int8_t ca = get_card_cost_in_combat(s, a, /*apply_hand_overrides=*/false);
                  int8_t cb = get_card_cost_in_combat(s, b, /*apply_hand_overrides=*/false);
                  if (ca != cb) return ca < cb;
                  if (a.misc != b.misc) return a.misc < b.misc;
                  return a.sort_key < b.sort_key;
              });
    s.shuffle_rng.unstable_shuffle(p.draw.cards, p.draw.count);

    // PerfectFit (ModifyShuffleOrder, non-initial shuffle): place PerfectFit cards on TOP of draw pile (index 0!)
    bool any_pf = false;
    for (int i = 0; i < p.draw.count; ++i) {
        if (p.draw.cards[i].enchant_id == static_cast<uint8_t>(EnchantId::PERFECT_FIT)) {
            any_pf = true;
            break;
        }
    }
    if (any_pf) {
        std::stable_partition(p.draw.cards, p.draw.cards + p.draw.count,
            [](const CardInstance& c) { return c.enchant_id == static_cast<uint8_t>(EnchantId::PERFECT_FIT); });
    }

    // TheAbacus (AfterShuffle): gain 6 unpowered Block
    if (p.relic_mask2 & RF2_THE_ABACUS) {
        gain_player_block(s, 6, false);
    }
    // WhittlingKnife (Fool Uncommon relic, AfterShuffle): apply 5 AimPower
    if (p.fool_relic_mask & FRF_WHITTLING_KNIFE) {
        apply_power_ex(s, p.powers, PowerId::AIM_POWER, 5, true);
    }

    // Exact sts2.dll BiiigHug (AfterShuffle): generate 1 Soot into Draw pile at random position (creator=Owner)!
    if ((p.relic_mask2 & RF2_BIIIG_HUG) && p.draw.count < MAX_PILE) {
        insert_card_into_draw_random(s, make_status_card(s, CardId::SOOT));
        on_card_generated_by_player(s, 0, /*is_status=*/true);
    }

    // StratagemPower (AfterShuffle): move `strat` cards from Draw into Hand
    int16_t strat = p.powers.get(PowerId::STRATAGEM_POWER);
    for (int k = 0; k < strat && p.draw.count > 0 && p.hand.count < MAX_HAND; ++k) {
        CardInstance sc = p.draw.pop_front();
        p.hand.push_back(sc);
    }
}

inline void record_downed_persist_card(PlayerState& p, const CardInstance& ci) noexcept {
    if (ci.deck_slot == 0xFF) return;
    const bool is_goopy = (ci.enchant_id == static_cast<uint8_t>(EnchantId::GOOPY));
    const bool is_misc_grow = (ci.id == CardId::SHOW_OFF || ci.id == CardId::THE_SCYTHE || ci.id == CardId::GENETIC_ALGORITHM);
    if (!is_goopy && !is_misc_grow) return;
    for (int i = 0; i < p.downed_persist_cnt && i < 16; ++i) {
        if (p.downed_persist[i].deck_slot == ci.deck_slot) {
            if (is_goopy && ci.enchant_amt > p.downed_persist[i].enchant_amt) p.downed_persist[i].enchant_amt = ci.enchant_amt;
            if (is_misc_grow && ci.misc > p.downed_persist[i].misc) p.downed_persist[i].misc = ci.misc;
            return;
        }
    }
    if (p.downed_persist_cnt < 16) {
        auto& dp = p.downed_persist[p.downed_persist_cnt++];
        dp.id = ci.id;
        dp.deck_slot = ci.deck_slot;
        dp.enchant_id = ci.enchant_id;
        dp.enchant_amt = ci.enchant_amt;
        dp.misc = ci.misc;
    }
}

inline void handle_player_downed_2p(CombatState& s) noexcept {
    if (s.num_players <= 1 || s.player.is_downed) return;
    const bool osty_was_alive = (s.player.osty_alive != 0);
    // P1-8 FIX: Snapshot permanent growth master-deck cards BEFORE clearing piles!
    auto snap_pile = [&](const auto& pile) {
        for (int i = 0; i < pile.count; ++i) record_downed_persist_card(s.player, pile.cards[i]);
    };
    snap_pile(s.player.hand);
    snap_pile(s.player.draw);
    snap_pile(s.player.discard);
    snap_pile(s.player.exhaust);
    s.player.hp = 0;
    s.player.block = 0;
    s.player.energy = 0;
    s.player.stars = 0;
    s.player.osty_hp = 0;
    s.player.osty_alive = 0;
    s.player.is_downed = 1;
    s.player.ready_to_end_turn = 1;
    s.player.hand.clear();
    s.player.draw.clear();
    s.player.discard.clear();
    s.player.exhaust.clear();
    // P0-1 FIX: Never allow a downed player to retain an active modal choice!
    const uint8_t down_slot = s.actor_slot & 1u;
    if (s.choice.mode != CHOICE_NONE) {
        if (s.choice.mode == CHOICE_TUTOR ||
            (s.choice.mode != CHOICE_KNOWLEDGE_CURSE && (s.choice_actor_slot & 1u) == down_slot)) {
            s.choice.mode = CHOICE_NONE;
        }
    }
    // Remove ally CoveredPower / GuardedPower whose applier just died, AND clear partner's Intercept/Tank if covered/guarded player died!
    if (s.player.powers.get(PowerId::INTERCEPT_POWER) > 0) {
        s.player.powers.set(PowerId::INTERCEPT_POWER, 0);
        s.ally.powers.set(PowerId::COVERED_POWER, 0);
    }
    if (s.player.powers.get(PowerId::COVERED_POWER) > 0) {
        s.player.powers.set(PowerId::COVERED_POWER, 0);
        s.ally.powers.set(PowerId::INTERCEPT_POWER, 0);
    }
    if (s.player.powers.get(PowerId::TANK_POWER) > 0) {
        s.player.powers.set(PowerId::TANK_POWER, 0);
        s.ally.powers.set(PowerId::GUARDED_POWER, 0);
    }
    // R2 P1-3 (Exact CIL): GuardedPower dying does NOT strip surviving partner's TankPower!
    // Exact sts2.dll: dead creatures lose all powers!
    s.player.powers.clear();
    // R4 P0-2: Clear combat-global Eidolon/Decisions deferred-finish stack if owned by the newly downed player!
    if (s.eidolon_fin_cnt > 0 && s.eidolon_owner_slot == down_slot) {
        s.eidolon_fin_cnt = 0;
        s.eidolon_rem_cnt = 0;
    }
    // R6 P0-1: Clear combat-global turn_start_stage if the newly downed player was in turn-start continuation!
    if (s.turn_start_stage != TS_NONE && (s.choice.mode == CHOICE_NONE || s.choice_actor_slot == down_slot)) {
        s.turn_start_stage = TS_NONE;
    }
    // CompostPower & Melancholy fire on unprevented player death (and simultaneous Osty death if Osty was still alive)!
    if (osty_was_alive) on_any_creature_died_melancholy(s, /*trigger_compost=*/true);
    on_any_creature_died_melancholy(s, /*trigger_compost=*/true);
}

inline bool check_combat_end(CombatState& s) noexcept {
    if (s.done) return true;
    if (s.num_players > 1) {
        // Check BOTH players for death (Fairy/LizardTail first, then downed)
        if (s.player.hp <= 0 && !s.player.is_downed) {
            if (!try_fairy_in_a_bottle(s) && !try_lizard_tail(s)) {
                handle_player_downed_2p(s);
            }
        }
        if (s.ally.hp <= 0 && !s.ally.is_downed) {
            const uint8_t saved = s.actor_slot;
            set_active_player(s, static_cast<uint8_t>(saved ^ 1u));
            if (!try_fairy_in_a_bottle(s) && !try_lizard_tail(s)) {
                handle_player_downed_2p(s);
            }
            set_active_player(s, saved);
        }
        if ((s.player.hp <= 0 || s.player.is_downed) && (s.ally.hp <= 0 || s.ally.is_downed)) {
            s.done = 1;
            s.won = 0;
            s.eidolon_rem_cnt = 0;
            s.eidolon_fin_cnt = 0;
            return true;
        }
    } else if (s.player.hp <= 0) {
        if (try_fairy_in_a_bottle(s) || try_lizard_tail(s)) {
            return false;
        }
        s.done = 1;
        s.won = 0;
        s.eidolon_rem_cnt = 0;
        s.eidolon_fin_cnt = 0;
        return true;
    }
    bool any_active = false;
    for (int i = 0; i < s.num_enemies; ++i) {
        if (s.enemies[i].alive || (s.enemies[i].flags & (EF_REVIVING | EF_ABOUT_TO_BLOW))) {
            any_active = true;
            break;
        }
    }
    if (!any_active) {
        s.done = 1;
        s.won = 1;
        s.eidolon_rem_cnt = 0;
        s.eidolon_fin_cnt = 0;
        auto post_combat_revive_and_heal = [](PlayerState& ps, bool is_mp) noexcept {
            // Exact Player.ReviveBeforeCombatEnd: revive downed player to 1 HP BEFORE AfterCombatEnd relics!
            if (is_mp && (ps.is_downed || ps.hp <= 0)) {
                ps.is_downed = 0;
                ps.hp = 1;
            }
            if (ps.hp > 0) {
                int32_t heal_amt = 0;
                if ((ps.relic_mask & RF_MEAT_ON_THE_BONE) && ps.hp <= (ps.max_hp / 2)) heal_amt += 12;
                if (ps.has_relic(RelicId::BURNING_BLOOD)) heal_amt += 6;
                if (ps.relic_mask & RF_BLACK_BLOOD) heal_amt += 12;
                if (heal_amt > 0) {
                    ps.hp = static_cast<int16_t>(std::min<int32_t>(ps.max_hp, ps.hp + heal_amt));
                }
            }
        };
        post_combat_revive_and_heal(s.player, s.num_players > 1);
        if (s.num_players > 1) {
            post_combat_revive_and_heal(s.ally, true);
        }
        return true;
    }
    return false;
}

// Shared single-card draw core used by BOTH draw_cards() and draw_one_card_return_type() (Pillage)
// Guarantees 100% parity for Confused/Slither, Hex, Ringing, Void -1E, Automation, Hellraiser, and ChainsOfBinding!
// ============================================================================
// Silent Combat Helpers: Poison Trigger, Shiv Generation, Discard+Sly, Char Pools
// ============================================================================

inline void trigger_enemy_poison(CombatState& s, int ei) noexcept {
    if (ei < 0 || ei >= s.num_enemies) return;
    EnemyState& e = s.enemies[ei];
    if (!e.alive || (e.flags & EF_REVIVING)) return;
    int16_t pois = e.powers.get(PowerId::POISON_POWER);
    if (pois <= 0) return;
    int16_t accel = (!s.player.is_downed && s.player.hp > 0) ? s.player.powers.get(PowerId::ACCELERANT_POWER) : 0;
    if (s.num_players > 1 && !s.ally.is_downed && s.ally.hp > 0) {
        accel = static_cast<int16_t>(std::min<int32_t>(30000,
            static_cast<int32_t>(accel) + static_cast<int32_t>(s.ally.powers.get(PowerId::ACCELERANT_POWER))));
    }
    int triggers = std::min<int>(static_cast<int>(pois), 1 + std::max<int>(0, static_cast<int>(accel)));
    for (int t = 0; t < triggers && e.alive && !s.done; ++t) {
        int16_t cur = e.powers.get(PowerId::POISON_POWER);
        if (cur <= 0) break;
        bool target_died = false;
        deal_damage_to_enemy_ex(s, ei, cur, /*is_attack=*/false, &target_died, /*unblockable=*/true);
        // If the original enemy died (including Axebot StockPower slot-reuse or WaterfallGiant ABOUT_TO_BLOW),
        // stop ticking and NEVER write residual Poison onto the replacement / phase-transition entity!
        if (target_died || !e.alive || (e.flags & (EF_REVIVING | EF_ABOUT_TO_BLOW)) || s.done) return;
        e.powers.set(PowerId::POISON_POWER, static_cast<int16_t>(cur - 1));
    }
}

inline void create_shivs_in_hand(
    CombatState& s,
    int count,
    bool upgraded = false,
    EnchantId ench = EnchantId::NONE,
    uint8_t ench_amt = 0) noexcept
{
    if (count <= 0 || s.done) return;
    for (int i = 0; i < count; ++i) {
        CardInstance shiv = make_generated_card(s, CardId::SHIV, /*free_this_turn=*/false);
        if (upgraded) upgrade_card_in_place(shiv);
        if (ench != EnchantId::NONE) apply_enchantment_on_card(shiv, ench, ench_amt);
        if (s.player.hand.count < MAX_HAND) {
            s.player.hand.push_back(shiv);
        } else if (s.player.discard.count < MAX_PILE) {
            s.player.discard.push_back(shiv);
        }
    }
}

inline bool remove_card_by_sort_key_any_pile(CombatState& s, uint16_t sk, CardInstance& out_card, bool include_exhaust = false) noexcept {
    auto try_pile = [&](auto& pile) -> bool {
        for (int i = pile.count - 1; i >= 0; --i) {
            if (pile.cards[i].sort_key == sk) {
                out_card = pile.remove_at(i);
                return true;
            }
        }
        return false;
    };
    return try_pile(s.player.discard) || try_pile(s.player.draw) || try_pile(s.player.hand) ||
           (include_exhaust && try_pile(s.player.exhaust));
}

inline bool is_auto_play_vetoed(const CombatState& s, const CardInstance& c, const CardMeta& meta) noexcept {
    if (!is_card_playable_type(c.id, meta.type)) return true;
    if (meta.target == TT_ANY_ALLY && (s.num_players <= 1 || s.ally.is_downed || s.ally.hp <= 0)) return true;
    if (c.id == CardId::GRAND_FINALE && s.player.draw.count != 0) return true;
    if ((s.player.relic_mask2 & RF2_VELVET_CHOKER) && s.player.cards_played_turn >= 6) return true;
    if (s.player.cards_played_turn >= 3) {
        for (int i = 0; i < s.player.hand.count; ++i) {
            if (s.player.hand.cards[i].id == CardId::NORMALITY) return true;
        }
    }
    if (((c.flags & CF_BOUND) || (c.afflictions & AFF_BOUND)) && s.player.bound_played_turn >= 1) return true;
    int16_t sloth = s.player.powers.get(PowerId::SLOTH_POWER);
    if (sloth > 0 && s.player.cards_played_turn >= sloth) return true;
    if ((c.afflictions & AFF_RINGING) && s.player.powers.get(PowerId::RINGING_POWER) > 0 && s.player.cards_played_turn >= 1) return true;
    if (meta.type == CT_SKILL) {
        int16_t smoggy = s.player.powers.get(PowerId::SMOGGY_POWER);
        if (smoggy > 0 && s.player.skills_played_turn >= smoggy) return true;
    }
    // EncorePower: limits remaining cards played this turn (applies to BOTH manual and auto-play!)
    int16_t enc = s.player.powers.get(PowerId::ENCORE_POWER);
    if (enc > 0 && static_cast<int>(s.player.encore_played_since) + static_cast<int>(s.player.encore_in_flight) >= static_cast<int>(enc)) {
        return true;
    }
    return false;
}

// ============================================================================
// Fool Combat Helpers: Arrows/Impale, Melodies, Sadness/Joy, ShowOff, Orbs
// ============================================================================

inline void reset_melody_turn_counters(PlayerState& p) noexcept {
    p.wah_started_turn = 0;
    p.cho_started_turn = 0;
    p.ki_started_turn = 0;
    p.melody_reset_epoch = 0;
    p.lullaby_paid_mask = 0;
    p.baton_paid_mask = 0;
    p.melody_play_ordinal = 0;
    p.first_wah_ordinal = 0;
    p.first_cho_ordinal = 0;
    p.first_ki_ordinal = 0;
}

// Exact MelodyCmd.LoseAll (STS2 v0.115.0): clears held Melodies and advances melody_reset_epoch so
// all 7 melody listeners (Motif/LostLute/SongPath/ViolentChord/Tune/Lullaby/ConductorsBaton) can proc again!
inline void lose_all_melodies(PlayerState& p) noexcept {
    p.wah_started_turn = 0;
    p.cho_started_turn = 0;
    p.ki_started_turn = 0;
    p.first_wah_ordinal = 0;
    p.first_cho_ordinal = 0;
    p.first_ki_ordinal = 0;
    if (p.melody_reset_epoch < 15) p.melody_reset_epoch++;
}

inline void ensure_arrow_slot_for_shoot(CombatState& s, CardId cid) noexcept {
    if (s.player.arrow_slots_total == 0 && is_shoot_card(cid)) {
        s.player.arrow_slots_total = 1;
        s.player.arrow_slots_avail = 1;
    }
}

inline void sync_enemy_impaled_power(EnemyState& e) noexcept {
    if (e.impaled_arrows > 0) {
        if (e.impaled_hit_ctr == 0) e.impaled_hit_ctr = 3;
        e.powers.set(PowerId::IMPALED_POWER, static_cast<int16_t>(e.impaled_hit_ctr));
    } else {
        e.impaled_hit_ctr = 0;
        e.powers.set(PowerId::IMPALED_POWER, 0);
    }
}

inline void generate_sadness_into_hand(CombatState& s, int count) noexcept {
    if (count <= 0 || s.done) return;
    for (int i = 0; i < count && !s.done; ++i) {
        CardInstance sad = make_generated_card(s, CardId::SADNESS, /*free_this_turn=*/false);
        if (s.player.hand.count < MAX_HAND) {
            s.player.hand.push_back(sad);
        } else if (s.player.discard.count < MAX_PILE) {
            s.player.discard.push_back(sad);
        } else {
            continue;
        }
        if (s.player.sadness_generated_combat < 255) s.player.sadness_generated_combat++;
        // AllIsWellPower (AfterCardGeneratedForCombat): gain Amount unpowered Block
        int16_t aiw = s.player.powers.get(PowerId::ALL_IS_WELL_POWER);
        if (aiw > 0) {
            gain_player_block(s, aiw, false);
            if (check_combat_end(s)) return;
        }
        // Fertilizer (Fool Rare relic): +1 StrengthPower whenever Owner generates Sadness
        if (s.player.fool_relic_mask & FRF_FERTILIZER) {
            apply_power_ex(s, s.player.powers, PowerId::STRENGTH_POWER, 1, true);
        }
    }
}

inline void generate_joy_into_hand(CombatState& s, int count, bool upgraded = false) noexcept {
    if (count <= 0 || s.done) return;
    for (int i = 0; i < count && !s.done; ++i) {
        CardInstance j = make_generated_card(s, CardId::JOY, /*free_this_turn=*/false);
        if (upgraded) upgrade_card_in_place(j);
        if (s.player.hand.count < MAX_HAND) {
            s.player.hand.push_back(j);
        } else if (s.player.discard.count < MAX_PILE) {
            s.player.discard.push_back(j);
        }
    }
}

inline void on_arrow_shot_hook(CombatState& s, bool had_arrow) noexcept {
    if (s.done) return;
    // CoveringFirePower (2P, AfterArrowShot): fires even when had_arrow==false (does not check arrow != null)!
    if (s.num_players > 1 && !s.ally.is_downed && s.ally.hp > 0) {
        int16_t cf = s.player.powers.get(PowerId::COVERING_FIRE_POWER);
        if (cf > 0) {
            gain_ally_block_2p(s, cf, false);
            if (check_combat_end(s)) return;
        }
    }
    if (!had_arrow || s.done) return;
    // WhistlingArrows.AfterArrowShot: return all WhistlingArrows from Discard -> Hand!
    for (int i = s.player.discard.count - 1; i >= 0 && s.player.hand.count < MAX_HAND; --i) {
        if (s.player.discard.cards[i].id == CardId::WHISTLING_ARROWS) {
            CardInstance wa = s.player.discard.remove_at(i);
            s.player.hand.push_back(wa);
        }
    }
}

inline void fire_after_arrow_dislodged(CombatState& s, bool is_epic_retrieval, int epic_energy) noexcept {
    auto& p = s.player;
    // YahPower (v0.115.0): NO per-turn cap — every dislodged arrow grants Amount Energy!
    {
        int16_t yah = p.powers.get(PowerId::YAH_POWER);
        if (yah > 0) {
            p.energy = static_cast<int8_t>(std::min<int32_t>(99, p.energy + yah));
        }
    }
    // Twine (Fool Rare relic): +4 unpowered Block on own arrow dislodge
    if (p.fool_relic_mask & FRF_TWINE) {
        gain_player_block(s, 4, false);
    }
    // EpicRetrieval: +3/+4 Energy per arrow dislodged by EpicRetrieval's own hit/kill
    if (is_epic_retrieval && epic_energy > 0) {
        p.energy = static_cast<int8_t>(std::min<int32_t>(99, p.energy + epic_energy));
    }
    // RetrieveArrow: Away -> Retrieved
    if (p.arrow_slots_avail < p.arrow_slots_total) {
        p.arrow_slots_avail++;
    }
}

inline bool dislodge_one_arrow(CombatState& s, int ei, bool is_epic_retrieval, int epic_energy, int depth, int8_t forced_owner = -1) noexcept {
    (void)depth;
    if (ei < 0 || ei >= s.num_enemies) return false;
    EnemyState& e = s.enemies[ei];
    if (e.impaled_arrows == 0) return false;
    uint8_t owner = 0;
    if (s.num_players > 1) {
        if (forced_owner >= 0 && forced_owner <= 1) {
            owner = static_cast<uint8_t>(forced_owner);
            if (e.impaled_arrows_by_slot[owner] == 0) return false;
            e.impaled_arrows_by_slot[owner]--;
            uint16_t mask = e.impaled_fifo_bits;
            for (int b = 0; b < 16 && b < e.impaled_arrows; ++b) {
                if (((mask >> b) & 1u) == owner) {
                    uint16_t low = static_cast<uint16_t>(mask & ((1u << b) - 1u));
                    uint16_t high = static_cast<uint16_t>((mask >> (b + 1)) << b);
                    e.impaled_fifo_bits = static_cast<uint16_t>(low | high);
                    break;
                }
            }
        } else if (e.impaled_arrows_by_slot[0] == 0 && e.impaled_arrows_by_slot[1] == 0) {
            owner = s.actor_slot & 1u;
        } else {
            owner = static_cast<uint8_t>(e.impaled_fifo_bits & 1u);
            e.impaled_fifo_bits >>= 1;
            if (e.impaled_arrows_by_slot[owner] == 0) owner ^= 1u;
            if (e.impaled_arrows_by_slot[owner] > 0) e.impaled_arrows_by_slot[owner]--;
        }
        if (e.impaled_arrows_by_slot[owner] == 0) e.impaled_hit_ctr_by_slot[owner] = 0;
    } else if (e.impaled_arrows_by_slot[0] > 0) {
        e.impaled_arrows_by_slot[0]--;
    }
    e.impaled_arrows--;
    if (s.num_players > 1) {
        uint8_t min_ctr = 0;
        for (int ps = 0; ps < 2; ++ps) {
            if (e.impaled_arrows_by_slot[ps] > 0 && e.impaled_hit_ctr_by_slot[ps] > 0) {
                if (min_ctr == 0 || e.impaled_hit_ctr_by_slot[ps] < min_ctr) min_ctr = e.impaled_hit_ctr_by_slot[ps];
            }
        }
        e.impaled_hit_ctr = min_ctr;
    }
    sync_enemy_impaled_power(e);
    const uint8_t saved = s.actor_slot;
    const bool swapped = (s.num_players > 1 && s.actor_slot != owner);
    const bool own_epic = is_epic_retrieval && (!swapped);
    if (swapped) set_active_player(s, owner);
    if (!s.player.is_downed && s.player.hp > 0) {
        fire_after_arrow_dislodged(s, own_epic, own_epic ? epic_energy : 0);
    }
    if (swapped) set_active_player(s, saved);
    return true;
}

inline int dislodge_all_arrows(CombatState& s, int ei, bool is_epic_retrieval, int epic_energy, int depth, int8_t forced_owner = -1) noexcept {
    if (ei < 0 || ei >= s.num_enemies) return 0;
    int count = 0;
    if (s.num_players > 1 && forced_owner >= 0 && forced_owner <= 1) {
        while (s.enemies[ei].impaled_arrows_by_slot[forced_owner] > 0 && !s.done) {
            if (!dislodge_one_arrow(s, ei, is_epic_retrieval, epic_energy, depth, forced_owner)) break;
            count++;
            if (check_combat_end(s)) break;
        }
        return count;
    }
    while (s.enemies[ei].impaled_arrows > 0 && !s.done) {
        if (!dislodge_one_arrow(s, ei, is_epic_retrieval, epic_energy, depth)) break;
        count++;
        if (check_combat_end(s)) break;
    }
    return count;
}

inline void dislodge_all_arrows_on_death(CombatState& s, int ei, bool is_epic_retrieval, int epic_energy, int depth) noexcept {
    (void)depth;
    if (ei < 0 || ei >= s.num_enemies) return;
    EnemyState& e = s.enemies[ei];
    uint8_t n = e.impaled_arrows;
    uint8_t n0 = e.impaled_arrows_by_slot[0];
    uint8_t n1 = e.impaled_arrows_by_slot[1];
    e.impaled_arrows = 0;
    e.impaled_arrows_by_slot[0] = 0;
    e.impaled_arrows_by_slot[1] = 0;
    e.impaled_hit_ctr_by_slot[0] = 0;
    e.impaled_hit_ctr_by_slot[1] = 0;
    e.impaled_fifo_bits = 0;
    e.impaled_hit_ctr = 0;
    e.powers.set(PowerId::IMPALED_POWER, 0);
    if (s.num_players <= 1) {
        for (uint8_t k = 0; k < n && !s.player.is_downed && s.player.hp > 0; ++k) {
            fire_after_arrow_dislodged(s, is_epic_retrieval, epic_energy);
        }
        return;
    }
    if (n0 + n1 == 0 && n > 0) {
        if ((s.actor_slot & 1u) == 0) n0 = n;
        else n1 = n;
    }
    const uint8_t saved = s.actor_slot;
    const uint8_t counts[2] = {n0, n1};
    for (uint8_t ps = 0; ps < 2; ++ps) {
        if (counts[ps] == 0) continue;
        set_active_player(s, ps);
        // R6 P1-3 (Exact CIL EpicRetrieval.AfterArrowDislodged): ONLY grant EpicRetrieval Energy for caster's own arrows!
        const bool own_epic = is_epic_retrieval && (ps == (saved & 1u));
        for (uint8_t k = 0; k < counts[ps] && !s.player.is_downed && s.player.hp > 0; ++k) {
            fire_after_arrow_dislodged(s, own_epic, own_epic ? epic_energy : 0);
        }
    }
    set_active_player(s, saved);
}

inline void on_enemy_hit_by_powered_attack_impaled(CombatState& s, int ei, bool is_epic_retrieval, int epic_energy, int depth) noexcept {
    if (ei < 0 || ei >= s.num_enemies) return;
    EnemyState& e = s.enemies[ei];
    if (e.impaled_arrows == 0) return;
    if (s.num_players > 1) {
        // R4 P1-3 (Exact CIL ImpaledPower InstanceType=2): ONLY applier's own powered attacks decrement applier's impaled counter!
        const uint8_t attacker = s.actor_slot & 1u;
        if (e.impaled_arrows_by_slot[attacker] == 0) return;
        if (e.impaled_hit_ctr_by_slot[attacker] > 1) {
            e.impaled_hit_ctr_by_slot[attacker]--;
            e.impaled_hit_ctr = e.impaled_hit_ctr_by_slot[attacker];
            sync_enemy_impaled_power(e);
        } else {
            e.impaled_hit_ctr_by_slot[attacker] = (e.impaled_arrows_by_slot[attacker] > 1) ? 3 : 0;
            dislodge_one_arrow(s, ei, is_epic_retrieval, epic_energy, depth, static_cast<int8_t>(attacker));
        }
        return;
    }
    if (e.impaled_hit_ctr > 1) {
        e.impaled_hit_ctr--;
        sync_enemy_impaled_power(e);
    } else {
        e.impaled_hit_ctr = 3;
        dislodge_one_arrow(s, ei, is_epic_retrieval, epic_energy, depth);
    }
}

inline void on_enemy_impaled_by_arrow(CombatState& s, int ei, int depth, bool target_was_killed = false) noexcept {
    if (ei < 0 || ei >= s.num_enemies) return;
    EnemyState& e = s.enemies[ei];
    // WaterfallGiant in EF_ABOUT_TO_BLOW has CurrentHp=999999999 (IsDead==false per WaterfallGiant.cs:131),
    // so arrows still impale it on both the transition shot and subsequent shots!
    const bool already_dead = target_was_killed || !e.alive || (e.flags & EF_REVIVING);
    if (!already_dead) {
        const uint8_t owner = (s.num_players > 1) ? static_cast<uint8_t>(s.actor_slot & 1u) : 0u;
        if (e.impaled_arrows == 0) {
            e.impaled_hit_ctr = 3;
            e.impaled_arrows_by_slot[0] = 0;
            e.impaled_arrows_by_slot[1] = 0;
            e.impaled_hit_ctr_by_slot[0] = 0;
            e.impaled_hit_ctr_by_slot[1] = 0;
            e.impaled_fifo_bits = 0;
        }
        if (e.impaled_arrows_by_slot[owner] == 0) {
            e.impaled_hit_ctr_by_slot[owner] = 3;
        }
        if (e.impaled_arrows < 16 && owner) {
            e.impaled_fifo_bits |= static_cast<uint16_t>(1u << e.impaled_arrows);
        }
        if (e.impaled_arrows < 250) {
            e.impaled_arrows++;
            e.impaled_arrows_by_slot[owner]++;
        }
        sync_enemy_impaled_power(e);
    }
    // ExplosiveArrowsPower: deal Amount unpowered AoE damage on arrow impale!
    int16_t exp_arr = s.player.powers.get(PowerId::EXPLOSIVE_ARROWS_POWER);
    if (exp_arr > 0 && !s.done) {
        deal_aoe_non_attack_damage(s, exp_arr);
    }
    if (already_dead) {
        // Target died during the shot (incl. Axebot StockPower in-place respawn & TestSubject EF_REVIVING):
        // ArrowCmd.cs:103-120 immediately dislodges/retrieves the arrow without sticking to a replacement enemy!
        if (s.player.hp > 0 && !s.done) {
            // fire_after_arrow_dislodged already returns 1 arrow slot to arrow_slots_avail!
            fire_after_arrow_dislodged(s, false, 0);
        } else if (s.player.arrow_slots_avail < s.player.arrow_slots_total) {
            s.player.arrow_slots_avail++;
        }
    } else if ((!e.alive || (e.flags & EF_REVIVING)) && e.impaled_arrows > 0 && s.player.hp > 0) {
        // Target died from ExplosiveArrows -> immediately dislodge this arrow!
        dislodge_one_arrow(s, ei, false, 0, depth);
    }
}

inline void trigger_showoff_on_fatal(CombatState& s) noexcept {
    auto& p = s.player;
    // ShowOffPower (v0.115.0): ONLY triggers on kills by the next fired Shot (persists across turns until a Shot fires)!
    if (!p.in_arrow_shot_attack || p.showoff_count == 0) return;
    for (int k = 0; k < p.showoff_count && k < MAX_SHOWOFF_SLOTS; ++k) {
        const ShowOffSlot& sl = p.showoff_slots[k];
        auto bump_pile = [&](auto& pile) {
            for (int i = 0; i < pile.count; ++i) {
                if (pile.cards[i].id == CardId::SHOW_OFF && pile.cards[i].sort_key == sl.card_sort_key) {
                    pile.cards[i].misc = static_cast<int16_t>(std::min<int32_t>(999, pile.cards[i].misc + sl.aim_inc));
                    return true;
                }
            }
            return false;
        };
        if (!bump_pile(p.exhaust) && !bump_pile(p.discard) && !bump_pile(p.hand)) {
            bump_pile(p.draw);
        }
    }
    p.showoff_count = 0;
    p.powers.set(PowerId::SHOW_OFF_POWER, 0);
}

// Exact STS2 v0.114.0 Orb Engine (5 Orbs: Lightning/Frost/Dark/Plasma/Glass + Focus + InfusedCore + Cables + Metronome + Thunder)
inline int32_t modify_orb_value(const CombatState& s, int32_t base_val, uint8_t orb_type = ORB_NONE) noexcept {
    // Exact Hook.ModifyOrbValue order: Creature.Powers (FocusPower, clamps >= 0) BEFORE Player.Relics (InfusedCore +1 Lightning)!
    int32_t v = base_val + static_cast<int32_t>(s.player.powers.get(PowerId::FOCUS_POWER));
    if (v < 0) v = 0;
    if (orb_type == ORB_LIGHTNING && (s.player.defect_relic_mask & DRF_INFUSED_CORE)) {
        v += 1;
    }
    return v;
}

inline int32_t count_distinct_orb_types(const PlayerState& p) noexcept {
    uint8_t mask = 0;
    for (int i = 0; i < p.orb_count && i < MAX_ORBS; ++i) {
        if (p.orbs[i].type >= 1 && p.orbs[i].type <= 5) {
            mask |= static_cast<uint8_t>(1u << p.orbs[i].type);
        }
    }
    int32_t cnt = 0;
    for (int b = 1; b <= 5; ++b) {
        if (mask & (1u << b)) cnt++;
    }
    return cnt;
}

inline uint8_t roll_random_orb_type(CombatState& s) noexcept {
    // Exact sts2.dll OrbModel._validOrbs: all 5 orbs uniformly (Lightning, Frost, Dark, Plasma, Glass)
    return static_cast<uint8_t>(ORB_LIGHTNING + s.combat_rng.next_int(5));
}

inline void add_orb_slots(CombatState& s, int32_t amt) noexcept {
    if (amt <= 0) return;
    s.player.orb_slot_count = static_cast<uint8_t>(
        std::min<int32_t>(MAX_ORBS, static_cast<int32_t>(s.player.orb_slot_count) + amt));
}

inline void remove_orb_slots(CombatState& s, int32_t amt) noexcept {
    if (amt <= 0) return;
    auto& p = s.player;
    int32_t new_cap = std::max<int32_t>(0, static_cast<int32_t>(p.orb_slot_count) - amt);
    p.orb_slot_count = static_cast<uint8_t>(new_cap);
    // Exact OrbQueue.RemoveCapacity: removes excess from BACK (Orbs.Last()) WITHOUT evoking!
    while (p.orb_count > p.orb_slot_count) {
        p.orb_count--;
        p.orbs[p.orb_count] = OrbSlot{};
    }
}

inline void evoke_orb_at(CombatState& s, int idx, bool dequeue = true) noexcept {
    auto& p = s.player;
    if (s.done || p.orb_count == 0 || idx < 0 || idx >= p.orb_count) return;
    OrbSlot orb = p.orbs[idx];
    if (dequeue) {
        for (int i = idx + 1; i < p.orb_count; ++i) p.orbs[i - 1] = p.orbs[i];
        p.orb_count--;
        p.orbs[p.orb_count] = OrbSlot{};
    }
    if (s.done) return;
    if (orb.type == ORB_LIGHTNING) {
        int32_t val = modify_orb_value(s, 8, ORB_LIGHTNING);
        int rt = pick_random_hittable_enemy(s);
        if (rt >= 0 && val > 0) {
            deal_damage_to_enemy_ex(s, rt, val, /*is_attack=*/false);
            if (check_combat_end(s)) return;
        }
        // ThunderPower (AfterOrbEvoked): if Lightning target is still alive, deal Amount unpowered dmg!
        if (rt >= 0 && !s.done && s.enemies[rt].alive && !(s.enemies[rt].flags & EF_REVIVING)) {
            int16_t th = p.powers.get(PowerId::THUNDER_POWER);
            if (th > 0) {
                deal_damage_to_enemy_ex(s, rt, th, /*is_attack=*/false);
                check_combat_end(s);
            }
        }
    } else if (orb.type == ORB_FROST) {
        int32_t val = modify_orb_value(s, 5, ORB_FROST);
        if (val > 0) {
            gain_player_block(s, val, false);
            if (s.num_players > 1 && !s.done && !s.ally.is_downed && s.ally.hp > 0 &&
                s.player.powers.get(PowerId::HIBERNATE_POWER) > 0) {
                gain_ally_block_2p(s, val, false);
            }
            check_combat_end(s);
        }
    } else if (orb.type == ORB_DARK) {
        int low = -1;
        int32_t low_hp = 0x7FFFFFFF;
        for (int i = 0; i < s.num_enemies; ++i) {
            if (s.enemies[i].alive && !(s.enemies[i].flags & EF_REVIVING) && s.enemies[i].hp < low_hp) {
                low_hp = s.enemies[i].hp;
                low = i;
            }
        }
        if (low >= 0 && orb.charge > 0) {
            deal_damage_to_enemy_ex(s, low, orb.charge, /*is_attack=*/false);
            check_combat_end(s);
        }
    } else if (orb.type == ORB_PLASMA) {
        p.energy = static_cast<int8_t>(std::min<int32_t>(99, static_cast<int32_t>(p.energy) + 2));
    } else if (orb.type == ORB_GLASS) {
        int32_t evoke_val = modify_orb_value(s, static_cast<int32_t>(orb.charge), ORB_GLASS) * 2;
        if (evoke_val > 0) {
            deal_aoe_orb_damage(s, evoke_val);
            check_combat_end(s);
        }
    }
}

inline void evoke_oldest_orb(CombatState& s) noexcept {
    evoke_orb_at(s, 0, true);
}

inline void channel_orb(CombatState& s, uint8_t orb_type) noexcept {
    auto& p = s.player;
    if (s.done || orb_type == ORB_NONE) return;
    // Exact OrbCmd.Channel: non-Defect (BaseOrbSlotCount == 0) auto-adds 1 slot when Capacity == 0;
    // Defect (BaseOrbSlotCount == 3) at 0 slots (BulkUp) is a no-op!
    if (p.orb_slot_count == 0) {
        if (p.character != CHAR_DEFECT) {
            add_orb_slots(s, 1);
        } else {
            return;
        }
    }
    if (p.orb_count >= p.orb_slot_count) {
        evoke_orb_at(s, 0, true);
        if (check_combat_end(s)) return;
    }
    if (p.orb_count < p.orb_slot_count && p.orb_count < MAX_ORBS) {
        int16_t init_ch = (orb_type == ORB_DARK) ? 6 : ((orb_type == ORB_GLASS) ? 4 : 0);
        p.orbs[p.orb_count++] = OrbSlot{orb_type, init_ch};
        if (p.orbs_channeled_combat < 60000) p.orbs_channeled_combat++;
        if (orb_type == ORB_LIGHTNING && p.lightning_channeled_combat < 255) {
            p.lightning_channeled_combat++;
        }
        // Metronome (AfterOrbChanneled): on exact 7th orb channeled this combat (once/combat), 30 unpowered AoE dmg!
        if (p.defect_relic_mask & DRF_METRONOME) {
            if (p.metronome_orbs_channeled < 255) p.metronome_orbs_channeled++;
            if (p.metronome_orbs_channeled == 7) {
                deal_aoe_orb_damage(s, 30);
                check_combat_end(s);
            }
        }
    }
}

inline void trigger_orb_passive(CombatState& s, int idx, int target_ei = -1, bool affected_by_hooks = true) noexcept {
    auto& p = s.player;
    if (s.done || idx < 0 || idx >= p.orb_count || idx >= MAX_ORBS) return;
    int triggers = 1;
    if (affected_by_hooks && idx == 0 && (p.defect_relic_mask & DRF_GOLD_PLATED_CABLES)) {
        triggers += 1;
    }
    for (int t = 0; t < triggers && !s.done && idx < p.orb_count; ++t) {
        OrbSlot& orb = p.orbs[idx];
        if (orb.type == ORB_LIGHTNING) {
            int32_t val = modify_orb_value(s, 3, ORB_LIGHTNING);
            int rt = (target_ei >= 0 && target_ei < s.num_enemies)
                ? ((s.enemies[target_ei].alive && !(s.enemies[target_ei].flags & EF_REVIVING)) ? target_ei : -1)
                : pick_random_hittable_enemy(s);
            if (rt >= 0 && val > 0) {
                deal_damage_to_enemy_ex(s, rt, val, /*is_attack=*/false);
                if (check_combat_end(s)) return;
            }
        } else if (orb.type == ORB_FROST) {
            int32_t val = modify_orb_value(s, 2, ORB_FROST);
            if (val > 0) {
                gain_player_block(s, val, false);
                if (s.num_players > 1 && !s.done && !s.ally.is_downed && s.ally.hp > 0 &&
                    s.player.powers.get(PowerId::HIBERNATE_POWER) > 0) {
                    gain_ally_block_2p(s, val, false);
                }
                if (check_combat_end(s)) return;
            }
        } else if (orb.type == ORB_DARK) {
            int32_t inc = modify_orb_value(s, 6, ORB_DARK);
            orb.charge = static_cast<int16_t>(std::min<int32_t>(9999, static_cast<int32_t>(orb.charge) + inc));
        } else if (orb.type == ORB_PLASMA) {
            p.energy = static_cast<int8_t>(std::min<int32_t>(99, static_cast<int32_t>(p.energy) + 1));
        } else if (orb.type == ORB_GLASS) {
            int32_t val = modify_orb_value(s, static_cast<int32_t>(orb.charge), ORB_GLASS);
            if (val > 0) {
                orb.charge = static_cast<int16_t>(std::max<int>(0, static_cast<int>(orb.charge) - 1));
                deal_aoe_orb_damage(s, val);
                if (check_combat_end(s)) return;
            }
        }
    }
}

inline void trigger_orbs_turn_start(CombatState& s) noexcept {
    auto& p = s.player;
    const int n = std::min<int>(p.orb_count, MAX_ORBS);
    for (int i = 0; i < n && i < p.orb_count && !s.done; ++i) {
        if (p.orbs[i].type == ORB_PLASMA) {
            trigger_orb_passive(s, i, -1, /*affected_by_hooks=*/true);
        }
    }
}

inline void trigger_orbs_turn_end(CombatState& s) noexcept {
    auto& p = s.player;
    const int n = std::min<int>(p.orb_count, MAX_ORBS);
    for (int i = 0; i < n && i < p.orb_count && !s.done; ++i) {
        if (p.orbs[i].type != ORB_PLASMA && p.orbs[i].type != ORB_NONE) {
            trigger_orb_passive(s, i, -1, /*affected_by_hooks=*/true);
        }
    }
}

// ============================================================================
// Necrobinder Combat Helpers: Osty Lifecycle, Doom Batch Kill, Souls, Misery
// ============================================================================

inline void on_any_creature_died_melancholy(CombatState& s, bool trigger_compost) noexcept {
    s.combat_death_seq++;
    auto dec_pile = [](auto& pile) {
        for (int i = 0; i < pile.count; ++i) {
            if (pile.cards[i].id == CardId::MELANCHOLY && pile.cards[i].cost_delta_combat > -30) {
                pile.cards[i].cost_delta_combat--;
            }
        }
    };
    dec_pile(s.player.hand);
    dec_pile(s.player.draw);
    dec_pile(s.player.discard);
    dec_pile(s.player.exhaust);
    if (s.num_players > 1) {
        dec_pile(s.ally.hand);
        dec_pile(s.ally.draw);
        dec_pile(s.ally.discard);
        dec_pile(s.ally.exhaust);
        // CompostPower (2P, AfterDeath on UNPREVENTED creature death): grants Amount Energy to ALL alive players!
        if (trigger_compost) {
            int32_t comp_e = 0;
            if (!s.player.is_downed && s.player.hp > 0) comp_e += std::max<int32_t>(0, s.player.powers.get(PowerId::COMPOST_POWER));
            if (!s.ally.is_downed && s.ally.hp > 0) comp_e += std::max<int32_t>(0, s.ally.powers.get(PowerId::COMPOST_POWER));
            if (comp_e > 0) {
                if (!s.player.is_downed && s.player.hp > 0) {
                    s.player.energy = static_cast<int8_t>(std::min<int32_t>(99, static_cast<int32_t>(s.player.energy) + comp_e));
                }
                if (!s.ally.is_downed && s.ally.hp > 0) {
                    s.ally.energy = static_cast<int8_t>(std::min<int32_t>(99, static_cast<int32_t>(s.ally.energy) + comp_e));
                }
            }
        }
    }
}

// SoulboundPower (2P, AfterCardGeneratedForCombat): whenever Applier generates a Soul, ally adds Amount Souls to Draw (Random)!
inline void on_soul_generated_by_player_2p(CombatState& s, int depth) noexcept {
    if (s.num_players <= 1 || s.done || s.ally.is_downed || s.ally.hp <= 0 || depth > 8) return;
    if (s.ally.mp_guard_flags & 2u) return;
    int16_t sb = s.ally.powers.get(PowerId::SOULBOUND_POWER);
    if (sb <= 0) return;
    s.ally.mp_guard_flags |= 2u;
    const uint8_t saved = s.actor_slot;
    set_active_player(s, static_cast<uint8_t>(saved ^ 1u));
    for (int k = 0; k < sb && s.player.draw.count < MAX_PILE && !s.done; ++k) {
        CardInstance soul = make_generated_card(s, CardId::SOUL, /*free_this_turn=*/false, /*trigger_gen_hook=*/false);
        insert_card_into_draw_random(s, soul);
        on_card_generated_by_player(s, depth + 1);
        on_soul_generated_by_player_2p(s, depth + 1); // R4 P2-1: Exact mutual Soulbound single echo (guarded by mp_guard_flags & 2u)!
    }
    set_active_player(s, saved);
    s.ally.mp_guard_flags &= static_cast<uint8_t>(~2u);
}

inline int get_card_unclamped_base_cost(const CombatState& s, const CardInstance& hc, const CardMeta& hm, bool include_turn_mods = true) noexcept {
    int base_c = 0;
    if (hc.cost_override >= 0) {
        base_c = static_cast<int>(hc.cost_override);
    } else if (hc.enchant_id == static_cast<uint8_t>(EnchantId::TEZCATARAS_EMBER)) {
        base_c = 0;
    } else {
        int upg_red = ((hc.flags & CF_UPGRADED) != 0)
            ? ((hm.meta_flags & CMF_UPG_COST2) ? 2 : ((hm.meta_flags & CMF_UPG_COST1) ? 1 : 0))
            : 0;
        base_c = std::max(0, static_cast<int>(hm.cost) - upg_red);
    }
    base_c += static_cast<int>(hc.cost_delta_combat);
    base_c += static_cast<int>(hc.cost_delta_until_played);
    if (hc.id == CardId::UP_MY_SLEEVE || hc.id == CardId::FRANTIC_ESCAPE) {
        base_c += static_cast<int>(hc.misc);
    }
    if (include_turn_mods) {
        base_c += static_cast<int>(hc.cost_delta_turn);
        if (hc.id == CardId::PINPOINT) {
            int delta_cnt = (hc.cost_override >= 0)
                ? std::max(0, static_cast<int>(s.player.skills_played_turn) - static_cast<int>(hc.cost_override_base_cnt))
                : static_cast<int>(s.player.skills_played_turn);
            base_c -= delta_cnt;
        } else if (hc.id == CardId::STOMP) {
            int delta_cnt = (hc.cost_override >= 0)
                ? std::max(0, static_cast<int>(s.player.attacks_played_turn) - static_cast<int>(hc.cost_override_base_cnt))
                : static_cast<int>(s.player.attacks_played_turn);
            base_c -= delta_cnt;
        }
    }
    return base_c;
}

inline void apply_transfigure_to_card(const CombatState& s, CardInstance& hc) noexcept {
    const CardMeta hm = get_card_meta(hc.id);
    const CardType ht = get_effective_card_type(hc, hm);
    if (!(hm.meta_flags & CMF_XCOST) && is_card_playable_type(hc.id, ht) && hm.cost >= 0) {
        if (hc.flags & CF_FREE_COMBAT) {
            hc.star_free_flags |= SFF_FREE_COMBAT;
            hc.flags &= static_cast<uint8_t>(~CF_FREE_COMBAT);
            hc.cost_override = 0;
            hc.cost_delta_combat = 0;
            hc.cost_delta_until_played = 0;
            if (hc.id == CardId::UP_MY_SLEEVE || hc.id == CardId::FRANTIC_ESCAPE) hc.misc = 0;
        }
        if (hc.flags & CF_FREE_TURN) {
            hc.star_free_flags |= SFF_FREE_TURN;
            hc.flags &= static_cast<uint8_t>(~CF_FREE_TURN);
            // Use unclamped base cost so Melancholy (e.g. 3-4=-1) + CF_FREE_TURN + Transfigure(+1) resolves to 1 this turn!
            int pre_unclamped = get_card_unclamped_base_cost(s, hc, hm, /*include_turn_mods=*/true);
            hc.cost_delta_turn = static_cast<int8_t>(std::clamp<int>(static_cast<int>(hc.cost_delta_turn) - pre_unclamped, -120, 120));
        }
        if (hc.cost_delta_combat < 100) hc.cost_delta_combat++;
    }
    uint8_t cur_r = static_cast<uint8_t>((hc.enchant_flags & CEF_REPLAY_MASK) >> CEF_REPLAY_SHIFT);
    if (cur_r < 7) cur_r++;
    hc.enchant_flags = static_cast<uint8_t>((hc.enchant_flags & ~CEF_REPLAY_MASK) | (cur_r << CEF_REPLAY_SHIFT));
}

inline void summon_osty(CombatState& s, int32_t amt) noexcept {
    if (amt <= 0 || s.done || s.player.hp <= 0) return;
    auto& p = s.player;
    if (p.osty_alive) {
        // OstyCmd.cs Case A: alive Osty gains +amt MaxHP AND heals +amt HP!
        p.osty_max_hp = static_cast<int16_t>(std::min<int32_t>(9999, static_cast<int32_t>(p.osty_max_hp) + amt));
        p.osty_hp = static_cast<int16_t>(std::min<int32_t>(p.osty_max_hp, static_cast<int32_t>(p.osty_hp) + amt));
    } else {
        // OstyCmd.cs Cases B & C: first summon OR reviving dead Osty RESETS MaxHP = amt, HP = amt!
        p.osty_max_hp = static_cast<int16_t>(std::min<int32_t>(9999, amt));
        p.osty_hp = p.osty_max_hp;
        p.osty_alive = 1;
        p.osty_ever_summoned = 1;
    }
}

inline void kill_osty(CombatState& s) noexcept {
    auto& p = s.player;
    if (!p.osty_alive) return;
    const int32_t lost = std::max<int32_t>(0, static_cast<int32_t>(p.osty_hp));
    p.osty_hp = 0;
    p.osty_alive = 0;
    if (lost > 0) {
        int16_t nm = p.powers.get(PowerId::NECRO_MASTERY_POWER);
        if (nm > 0 && !s.done) {
            deal_aoe_non_attack_damage(s, lost * static_cast<int32_t>(nm), /*unblockable=*/true);
        }
    }
    on_any_creature_died_melancholy(s);
}

inline void deal_damage_to_osty(CombatState& s, int32_t raw_dmg) noexcept {
    // CreatureCmd.cs:236: blockOwner = target.PetOwner?.Creature ?? target (Player's Block absorbs damage hitting Osty!)
    if (raw_dmg <= 0 || !s.player.osty_alive || s.player.osty_hp <= 0) return;
    auto& p = s.player;
    int32_t blocked = std::min<int32_t>(p.block, raw_dmg);
    p.block = static_cast<int16_t>(p.block - blocked);
    int32_t unblocked = raw_dmg - blocked;
    if (unblocked <= 0) return;
    int32_t lost = std::min<int32_t>(unblocked, static_cast<int32_t>(p.osty_hp));
    p.osty_hp = static_cast<int16_t>(p.osty_hp - lost);
    const bool died = (p.osty_hp <= 0);
    if (died) {
        p.osty_hp = 0;
        p.osty_alive = 0;
    }
    if (lost > 0) {
        int16_t nm = p.powers.get(PowerId::NECRO_MASTERY_POWER);
        if (nm > 0 && !s.done) {
            deal_aoe_non_attack_damage(s, lost * static_cast<int32_t>(nm), /*unblockable=*/true);
        }
    }
    if (died) {
        on_any_creature_died_melancholy(s);
    }
}

inline void trigger_doom_kill_enemies(CombatState& s) noexcept {
    // Exact DoomPower.DoomKill (used by Enemy BeforeSideTurnEnd AND EndOfDays):
    // Snapshot all doomed enemies, kill each in order, then fire BookRepairKnife (+3 HP per fatal non-Minion enemy, respecting ReattachPower)!
    uint8_t doomed[MAX_ENEMIES] = {};
    uint8_t was_minion[MAX_ENEMIES] = {};
    uint8_t had_reattach[MAX_ENEMIES] = {};
    uint8_t had_illusion[MAX_ENEMIES] = {};
    const int dn = std::min<int>(s.num_enemies, MAX_ENEMIES);
    bool any = false;
    for (int i = 0; i < dn; ++i) {
        const EnemyState& e = s.enemies[i];
        if (e.alive && !(e.flags & EF_REVIVING)) {
            int16_t dm = e.powers.get(PowerId::DOOM_POWER);
            if (dm > 0 && e.hp <= dm) {
                doomed[i] = 1;
                was_minion[i] = (e.powers.get(PowerId::MINION_POWER) > 0) ? 1 : 0;
                had_reattach[i] = (e.powers.get(PowerId::REATTACH_POWER) > 0) ? 1 : 0;
                had_illusion[i] = (e.powers.get(PowerId::ILLUSION_POWER) > 0) ? 1 : 0;
                any = true;
            }
        }
    }
    if (!any) return;
    uint8_t killed_by_doom[MAX_ENEMIES] = {};
    for (int i = 0; i < dn && !s.done; ++i) {
        if (doomed[i] && s.enemies[i].alive && !(s.enemies[i].flags & EF_REVIVING)) {
            killed_by_doom[i] = 1;
            deal_damage_to_enemy_ex(s, i, s.enemies[i].hp, /*is_attack=*/false, nullptr, /*unblockable=*/true, nullptr, /*is_doom_kill=*/true, false, 0, false);
            if (check_combat_end(s)) break;
        }
    }
    bool any_reattach_alive = false;
    for (int i = 0; i < dn; ++i) {
        if (s.enemies[i].alive && !(s.enemies[i].flags & EF_REVIVING) &&
            s.enemies[i].powers.get(PowerId::REATTACH_POWER) > 0) {
            any_reattach_alive = true;
            break;
        }
    }
    int fatal_doom_cnt = 0;
    for (int i = 0; i < dn; ++i) {
        if (!killed_by_doom[i] || was_minion[i]) continue;
        if (had_reattach[i]) {
            if (any_reattach_alive) continue;
        } else if (had_illusion[i] && !s.won) {
            continue;
        }
        fatal_doom_cnt++;
    }
    // BookRepairKnife (AfterDiedToDoom): heal 3 HP per fatal non-Minion enemy killed by Doom for EVERY alive owner!
    if (fatal_doom_cnt > 0) {
        if (s.num_players <= 1) {
            if ((s.player.necro_relic_mask & NRF_BOOK_REPAIR_KNIFE) && s.player.hp > 0) {
                heal_player(s, fatal_doom_cnt * 3);
            }
        } else {
            const uint8_t saved = s.actor_slot;
            for (uint8_t ps = 0; ps < 2; ++ps) {
                set_active_player(s, ps);
                if (!s.player.is_downed && s.player.hp > 0 && (s.player.necro_relic_mask & NRF_BOOK_REPAIR_KNIFE)) {
                    heal_player(s, fatal_doom_cnt * 3);
                }
            }
            set_active_player(s, saved);
        }
    }
}

inline void generate_souls_into_draw(CombatState& s, int count, bool upgraded = false) noexcept {
    for (int k = 0; k < count && s.player.draw.count < MAX_PILE; ++k) {
        CardInstance sc = make_generated_card(s, CardId::SOUL, /*free_this_turn=*/false);
        if (upgraded) upgrade_card_in_place(sc);
        insert_card_into_draw_random(s, sc);
    }
}

inline void generate_souls_into_hand(CombatState& s, int count, bool upgraded = false) noexcept {
    for (int k = 0; k < count; ++k) {
        CardInstance sc = make_generated_card(s, CardId::SOUL, /*free_this_turn=*/false);
        if (upgraded) upgrade_card_in_place(sc);
        if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(sc);
        else if (s.player.discard.count < MAX_PILE) s.player.discard.push_back(sc);
    }
}

inline void on_osty_attack_finished(CombatState& s) noexcept {
    auto& p = s.player;
    if (p.osty_attacks_turn < 255) p.osty_attacks_turn++;
    p.necro_turn_flags |= NTF_OSTY_ATTACKED_TURN;
    // Flatten: once Osty attacks this turn, all Flatten cards in combat piles become 0-cost this turn!
    auto mark_flatten = [](auto& pile) {
        for (int i = 0; i < pile.count; ++i) {
            if (pile.cards[i].id == CardId::FLATTEN) pile.cards[i].flags |= CF_FREE_TURN;
        }
    };
    mark_flatten(p.hand);
    mark_flatten(p.draw);
    mark_flatten(p.discard);
    mark_flatten(p.exhaust);
    // BoneFlute (AfterAttack(Osty)): gain 2 unpowered Block once per AttackCommand!
    if ((p.necro_relic_mask & NRF_BONE_FLUTE) && !s.done && p.hp > 0) {
        gain_player_block(s, 2, false);
    }
}

inline int32_t count_other_osty_attack_cards(const CombatState& s, uint16_t excl_sort_key) noexcept {
    auto cnt_pile = [excl_sort_key](const auto& pile) -> int32_t {
        int32_t n = 0;
        for (int i = 0; i < pile.count; ++i) {
            if (pile.cards[i].sort_key != excl_sort_key && is_osty_attack_card(pile.cards[i].id)) n++;
        }
        return n;
    };
    return cnt_pile(s.player.hand) + cnt_pile(s.player.draw) + cnt_pile(s.player.discard) + cnt_pile(s.player.exhaust);
}

inline int32_t count_exhausted_souls(const CombatState& s) noexcept {
    int32_t n = 0;
    for (int i = 0; i < s.player.exhaust.count; ++i) {
        if (s.player.exhaust.cards[i].id == CardId::SOUL) n++;
    }
    return n;
}

// ============================================================================
// Regent Core Helpers (STS2 v0.114.0 exact: Stars, Forge, Orbit, SwordSage, CardGen)
// ============================================================================

inline void on_card_generated_by_player(CombatState& s, int depth, bool is_status) noexcept {
    auto& p = s.player;
    if (p.cards_generated_combat < 255) p.cards_generated_combat++;
    if (s.done || p.hp <= 0 || depth >= 12) return;
    int16_t ars = p.powers.get(PowerId::ARSENAL_POWER);
    if (ars > 0) {
        apply_power_ex(s, p.powers, PowerId::STRENGTH_POWER, ars, true, false, depth + 1);
    }
    int16_t poc = p.powers.get(PowerId::PILLAR_OF_CREATION_POWER);
    if (poc > 0 && !s.done) {
        gain_player_block(s, poc, false);
    }
    if ((p.regent_relic_mask & RGF_REGALITE) && !(p.regent_turn_flags & RTF_REGALITE_USD) && !s.done) {
        p.regent_turn_flags |= RTF_REGALITE_USD;
        gain_player_block(s, 4, false);
    }
    // Defect AfterCardGeneratedForCombat (strictly creator == Owner && card.Type == Status!):
    //   SmokestackPower (AoE unpowered dmg), TrashToTreasurePower (random orbs), RocketPunch (-1 cost until played)
    if (is_status && !s.done) {
        int16_t smoke = p.powers.get(PowerId::SMOKESTACK_POWER);
        if (smoke > 0) {
            deal_aoe_orb_damage(s, smoke);
            if (check_combat_end(s)) return;
        }
        int16_t ttt = p.powers.get(PowerId::TRASH_TO_TREASURE_POWER);
        for (int k = 0; k < ttt && !s.done; ++k) {
            channel_orb(s, roll_random_orb_type(s));
            if (check_combat_end(s)) return;
        }
        auto disc_rp = [](auto& pile) {
            for (int i = 0; i < pile.count; ++i) {
                if (pile.cards[i].id == CardId::ROCKET_PUNCH && pile.cards[i].cost_delta_until_played > -20) {
                    pile.cards[i].cost_delta_until_played = static_cast<int8_t>(pile.cards[i].cost_delta_until_played - 1);
                }
            }
        };
        disc_rp(p.hand);
        disc_rp(p.draw);
        disc_rp(p.discard);
        disc_rp(p.exhaust);
    }
}

inline void gain_stars(CombatState& s, int32_t amt, int depth) noexcept {
    if (amt <= 0 || s.done || s.player.hp <= 0) return;
    auto& p = s.player;
    p.stars = static_cast<uint8_t>(std::min<int32_t>(255, static_cast<int32_t>(p.stars) + amt));
    p.stars_gained_turn = static_cast<uint8_t>(std::min<int32_t>(255, static_cast<int32_t>(p.stars_gained_turn) + amt));
    // BlackHolePower.AfterStarsGained: deals Amount unpowered AoE dmg ONCE per gain event (not per star!)
    int16_t bh = p.powers.get(PowerId::BLACK_HOLE_POWER);
    if (bh > 0 && depth < 12 && !s.done) {
        deal_aoe_non_attack_damage(s, bh);
        check_combat_end(s);
    }
}

inline void spend_stars(CombatState& s, int32_t amt, int depth) noexcept {
    if (amt <= 0) return;
    auto& p = s.player;
    const int32_t actual = std::min<int32_t>(amt, static_cast<int32_t>(p.stars));
    p.stars = static_cast<uint8_t>(static_cast<int32_t>(p.stars) - actual);
    p.stars_spent_turn = static_cast<uint8_t>(std::min<int32_t>(255, static_cast<int32_t>(p.stars_spent_turn) + amt));
    if (s.done || p.hp <= 0) return;
    // ChildOfTheStarsPower.AfterStarsSpent: Amount * stars_spent unpowered Block
    int16_t cots = p.powers.get(PowerId::CHILD_OF_THE_STARS_POWER);
    if (cots > 0 && !s.done) {
        gain_player_block(s, static_cast<int32_t>(cots) * amt, false);
        if (check_combat_end(s)) return;
    }
    // GalacticDust (run-persistent counter): every 10 Stars spent -> +10 unpowered Block!
    if ((p.regent_relic_mask & RGF_GALACTIC_DUST) && !s.done) {
        int32_t tot = static_cast<int32_t>(p.galactic_dust_ctr) + amt;
        int32_t procs = tot / 10;
        p.galactic_dust_ctr = static_cast<uint8_t>(tot % 10);
        if (procs > 0) {
            gain_player_block(s, procs * 10, false);
            if (check_combat_end(s)) return;
        }
    }
    // MiniRegent: once per turn on AfterStarsSpent -> +1 Strength!
    if ((p.regent_relic_mask & RGF_MINI_REGENT) && !(p.regent_turn_flags & RTF_MINI_REGENT_USD) && !s.done) {
        p.regent_turn_flags |= RTF_MINI_REGENT_USD;
        apply_power_ex(s, p.powers, PowerId::STRENGTH_POWER, 1, true, false, depth + 1);
    }
}

inline void on_energy_spent_orbit(CombatState& s, int32_t paid) noexcept {
    if (paid <= 0 || s.done || s.player.hp <= 0) return;
    auto& p = s.player;
    const int n = std::min<int>(static_cast<int>(p.orbit_inst_cnt), 4);
    for (int i = 0; i < n; ++i) {
        int32_t tot = static_cast<int32_t>(p.orbit_inst_spent[i]) + paid;
        int32_t procs = tot / 4;
        p.orbit_inst_spent[i] = static_cast<uint8_t>(tot % 4);
        if (procs > 0) {
            p.energy = static_cast<int8_t>(std::min<int32_t>(99, static_cast<int32_t>(p.energy) + procs));
        }
    }
}

inline void sync_sword_sage_replays(CombatState& s, int32_t delta) noexcept {
    if (delta == 0) return;
    auto upd_pile = [delta](auto& pile) {
        for (int i = 0; i < pile.count; ++i) {
            if (pile.cards[i].id == CardId::SOVEREIGN_BLADE) {
                int cur = static_cast<int>((pile.cards[i].enchant_flags & CEF_REPLAY_MASK) >> CEF_REPLAY_SHIFT);
                int nxt = std::clamp(cur + static_cast<int>(delta), 0, 7);
                pile.cards[i].enchant_flags = static_cast<uint8_t>(
                    (pile.cards[i].enchant_flags & ~CEF_REPLAY_MASK) |
                    (static_cast<uint8_t>(nxt) << CEF_REPLAY_SHIFT));
            }
        }
    };
    upd_pile(s.player.hand);
    upd_pile(s.player.draw);
    upd_pile(s.player.discard);
    upd_pile(s.player.exhaust);
}

inline void forge_sovereign_blade(CombatState& s, int32_t amt, int depth, bool from_hammer_time) noexcept {
    if (s.done || s.player.hp <= 0) return;
    auto& p = s.player;
    auto has_blade = [](const auto& pile) noexcept -> bool {
        for (int i = 0; i < pile.count; ++i) {
            if (pile.cards[i].id == CardId::SOVEREIGN_BLADE) return true;
        }
        return false;
    };
    // Exact ForgeCmd.Forge: create new SovereignBlade iff no non-exhausted blade exists!
    // Insert into pile FIRST, then fire AfterCardGeneratedForCombat (matches CardPileCmd.AddGeneratedCardsToCombat)!
    if (!has_blade(p.hand) && !has_blade(p.draw) && !has_blade(p.discard)) {
        CardInstance blade = make_generated_card(s, CardId::SOVEREIGN_BLADE, /*free_this_turn=*/false, /*trigger_gen_hook=*/false);
        if (p.hand.count < MAX_HAND) p.hand.push_back(blade);
        else if (p.discard.count < MAX_PILE) p.discard.push_back(blade);
        on_card_generated_by_player(s, depth + 1);
        if (check_combat_end(s)) return;
    }
    // Always add +amt to ALL non-dupe SovereignBlades across ALL piles INCLUDING Exhaust!
    if (amt > 0) {
        p.forge_total_combat = static_cast<uint16_t>(std::min<int32_t>(60000, static_cast<int32_t>(p.forge_total_combat) + amt));
        auto buff_pile = [amt](auto& pile) {
            for (int i = 0; i < pile.count; ++i) {
                if (pile.cards[i].id == CardId::SOVEREIGN_BLADE) {
                    pile.cards[i].misc = static_cast<int16_t>(std::min<int32_t>(9999, static_cast<int32_t>(pile.cards[i].misc) + amt));
                }
            }
        };
        buff_pile(p.hand);
        buff_pile(p.draw);
        buff_pile(p.discard);
        buff_pile(p.exhaust);
    }
    // HammerTimePower (2P, AfterForge): whenever Owner Forges, all other alive players also Forge (recursion guarded)!
    if (!from_hammer_time && !s.done && s.num_players > 1 && !s.ally.is_downed && s.ally.hp > 0 &&
        s.player.powers.get(PowerId::HAMMER_TIME_POWER) > 0 && depth < 8) {
        const uint8_t saved = s.actor_slot;
        set_active_player(s, static_cast<uint8_t>(saved ^ 1u));
        forge_sovereign_blade(s, amt, depth + 1, /*from_hammer_time=*/true);
        set_active_player(s, saved);
    }
}

inline bool is_colorless_card_for_heirloom(CardId cid) noexcept {
    // Exact sts2.dll VisualCardPool.IsColorless: ColorlessCardPool + TokenCardPool + visually colorless Event/Ancient cards!
    static const std::array<uint8_t, NUM_CARDS + 1> kColorlessTbl = []() {
        std::array<uint8_t, NUM_CARDS + 1> tbl{};
        auto mark = [&](CardId id) {
            const uint16_t idx = static_cast<uint16_t>(id);
            if (idx > 0 && idx <= NUM_CARDS) tbl[idx] = 1;
        };
        // 53 SP Colorless + Splash + 12 MP Colorless
        for (int i = 0; i < 53; ++i) mark(kAllNeutralCards[i]);
        mark(CardId::SPLASH);
        for (CardId mcid : kMpColorlessAll) mark(mcid);
        // TokenCardPool
        mark(CardId::SOVEREIGN_BLADE);
        mark(CardId::MINION_STRIKE);
        mark(CardId::MINION_DIVE_BOMB);
        mark(CardId::MINION_SACRIFICE);
        mark(CardId::SHIV);
        mark(CardId::SOUL);
        mark(CardId::SWEEPING_GAZE);
        mark(CardId::LUMINESCE);
        mark(CardId::THE_SHOT);
        mark(CardId::JOY);
        mark(CardId::FUEL);
        mark(CardId::GIANT_ROCK);
        // Visually colorless Event / Ancient cards (excludes character-colored & QuestCardPool cards: ByrdonisEgg/LanternKey/SpoilsMap/Dowsing!)
        mark(CardId::ABUNDANCE);      mark(CardId::APOTHEOSIS);    mark(CardId::APPARITION);
        mark(CardId::BRIGHTEST_FLAME);mark(CardId::BYRD_SWOOP);    mark(CardId::DINGY_DAGGER);
        mark(CardId::ENLIGHTENMENT);  mark(CardId::EXTERMINATE);   mark(CardId::FEEDING_FRENZY);
        mark(CardId::GOD_BYRD);       mark(CardId::MAD_SCIENCE);   mark(CardId::MAUL);
        mark(CardId::METAMORPHOSIS);  mark(CardId::MIGHTY_SHIELD); mark(CardId::MIGHTY_WEAPON);
        mark(CardId::NEOWS_FURY);     mark(CardId::PECK);          mark(CardId::RELAX);
        mark(CardId::SQUASH);         mark(CardId::TORIC_TOUGHNESS);
        mark(CardId::WISH);           mark(CardId::WHISTLE);
        return tbl;
    }();
    const uint16_t idx = static_cast<uint16_t>(cid);
    return (idx > 0 && idx <= NUM_CARDS) && (kColorlessTbl[idx] != 0);
}

inline int fill_colorless_generatable_pool(const CombatState& s, CardId* out) noexcept {
    int n = 0;
    for (int i = 0; i < kNumColorlessGeneratable; ++i) out[n++] = kColorlessGeneratableCards[i];
    if (s.num_players > 1) {
        for (int i = 0; i < 12; ++i) out[n++] = kMpColorlessAll[i];
    }
    return n;
}

inline int pick_distinct_colorless_cards(CombatState& s, int count, CardId* out_ids) noexcept {
    CardId pool[kNumColorlessGeneratable + 12];
    const int pool_n = fill_colorless_generatable_pool(s, pool);
    const int n = std::min<int>(count, pool_n);
    if (n <= 0) return 0;
    for (int k = 0; k < n; ++k) {
        int j = k + s.combat_rng.next_int(pool_n - k);
        std::swap(pool[k], pool[j]);
        out_ids[k] = pool[k];
    }
    return n;
}

inline int32_t count_star_cost_cards_in_combat(const CombatState& s, bool self_is_star_card) noexcept {
    auto is_sc = [](CardId cid) noexcept -> bool {
        const CardMeta m = get_card_meta(cid);
        return (m.star_cost > 0) || ((m.meta_flags & CMF_XSTAR) != 0);
    };
    int32_t cnt = self_is_star_card ? 1 : 0;
    for (int i = 0; i < s.player.hand.count; ++i) if (is_sc(s.player.hand.cards[i].id)) cnt++;
    for (int i = 0; i < s.player.draw.count; ++i) if (is_sc(s.player.draw.cards[i].id)) cnt++;
    for (int i = 0; i < s.player.discard.count; ++i) if (is_sc(s.player.discard.cards[i].id)) cnt++;
    for (int i = 0; i < s.player.exhaust.count; ++i) if (is_sc(s.player.exhaust.cards[i].id)) cnt++;
    return cnt;
}

inline void store_nightmare_card(CombatState& s, const CardInstance& sel) noexcept {
    CardInstance nm = sel;
    nm.afflictions = 0;
    nm.flags &= static_cast<uint8_t>(~(CF_BOUND | CF_FREE_TURN));
    nm.star_free_flags &= static_cast<uint8_t>(~SFF_FREE_TURN);
    nm.cost_delta_turn = 0;
    nm.cost_override_base_cnt = 0;
    nm.enchant_flags &= static_cast<uint8_t>(~(CEF_SLY_TURN | CEF_PLAYED_TURN));
    nm.deck_slot = 0xFF; // Temporary copies generated by Nightmare never own a master-deck slot!

    auto& p = s.player;
    bool merged = false;
    for (int i = 0; i < p.nightmare_count; ++i) {
        const CardInstance& ex = p.nightmare_slots[i].card;
        if (ex.id == nm.id && ex.flags == nm.flags && ex.cost_override == nm.cost_override &&
            ex.cost_delta_combat == nm.cost_delta_combat &&
            ex.cost_delta_until_played == nm.cost_delta_until_played &&
            ex.enchant_id == nm.enchant_id && ex.enchant_amt == nm.enchant_amt &&
            ex.enchant_flags == nm.enchant_flags && ex.enchant_extra == nm.enchant_extra &&
            ex.misc == nm.misc) {
            p.nightmare_slots[i].copies = static_cast<uint8_t>(std::min<int>(30, static_cast<int>(p.nightmare_slots[i].copies) + 3));
            merged = true;
            break;
        }
    }
    if (!merged && p.nightmare_count < MAX_NIGHTMARE_SLOTS) {
        p.nightmare_slots[p.nightmare_count].card = nm;
        p.nightmare_slots[p.nightmare_count].copies = 3;
        p.nightmare_count++;
    }
    int16_t tot = 0;
    for (int i = 0; i < p.nightmare_count; ++i) tot = static_cast<int16_t>(tot + p.nightmare_slots[i].copies);
    p.powers.set(PowerId::NIGHTMARE_POWER, tot);
}

// Broadcast discard hooks (ToughBandages/Tingsha), optional draw_after, then auto-play Sly cards
// over cards already pushed onto `s.player.discard` in [batch_start, s.player.discard.count).
inline void finish_discard_batch_from_pile(CombatState& s, int batch_start, int draw_after = 0, int depth = 0, bool from_hand = true) noexcept {
    auto& p = s.player;
    int batch_end = static_cast<int>(p.discard.count);
    if (batch_start < 0) batch_start = 0;
    if (batch_start > batch_end) batch_start = batch_end;
    const int n = batch_end - batch_start;
    uint16_t sly_keys[MAX_HAND];
    int n_sly = 0;
    if (from_hand) {
        for (int i = batch_start; i < batch_end; ++i) {
            if (is_card_sly(p.discard.cards[i]) && n_sly < MAX_HAND) {
                sly_keys[n_sly++] = p.discard.cards[i].sort_key;
            }
        }
    }
    if (n > 0) {
        if (p.is_player_turn) {
            p.discards_this_turn = static_cast<uint8_t>(std::min<int>(255, static_cast<int>(p.discards_this_turn) + n));
            const bool has_bandages = (p.silent_relic_mask & SRF_TOUGH_BANDAGES) != 0;
            const bool has_tingsha = (p.silent_relic_mask & SRF_TINGSHA) != 0;
            if (has_bandages || has_tingsha) {
                for (int k = 0; k < n && !s.done; ++k) {
                    if (has_bandages) {
                        gain_player_block(s, 3, false);
                        if (check_combat_end(s)) return;
                    }
                    if (has_tingsha) {
                        int rt = pick_random_alive_enemy(s);
                        if (rt >= 0) {
                            deal_damage_to_enemy_ex(s, rt, 3, /*is_attack=*/false);
                            if (check_combat_end(s)) return;
                        }
                    }
                }
            }
        }
    }
    if (draw_after > 0 && !s.done) {
        draw_cards(s, draw_after, false, depth + 1);
        if (check_combat_end(s)) return;
    }
    for (int k = 0; k < n_sly && !s.done && depth < 9; ++k) {
        CardInstance sly_c;
        if (!remove_card_by_sort_key_any_pile(s, sly_keys[k], sly_c)) continue;
        CardMeta sm = get_card_meta(sly_c.id);
        sm.type = get_effective_card_type(sly_c, sm);
        sm.target = get_combat_card_target(s, sly_c, sm);
        // Check ShouldPlay veto BEFORE touching sly_triggered_turn or consuming target_rng (AutoPlayCmd.cs:229-262)!
        if (is_auto_play_vetoed(s, sly_c, sm)) {
            const bool upg_no_exh = (((sly_c.flags & CF_UPGRADED) != 0) && ((sm.meta_flags & CMF_UPG_NO_EXHAUST) != 0)) ||
                                    (sly_c.enchant_id == static_cast<uint8_t>(EnchantId::SOULS_POWER));
            const bool blocked_exh = (sly_c.enchant_id == static_cast<uint8_t>(EnchantId::GOOPY)) ||
                                     (!upg_no_exh && (((sm.meta_flags & CMF_EXHAUST) != 0) || ((sly_c.flags & CF_EXHAUST) != 0)));
            if (blocked_exh) exhaust_card(s, sly_c, false, depth + 1);
            else p.discard.push_back(sly_c);
            if (check_combat_end(s)) return;
            continue;
        }
        if (p.sly_triggered_turn < 255) p.sly_triggered_turn++;
        int tgt = (sm.target == TT_ANY_ENEMY) ? pick_random_alive_enemy(s) : 0;
        if (sm.target == TT_ANY_ENEMY && tgt < 0) {
            p.discard.push_back(sly_c);
            continue;
        }
        execute_card_play(s, sly_c, tgt, /*is_auto_play=*/true, /*force_exhaust=*/false, calc_auto_play_x(s, sly_c), depth + 1);
        if (check_combat_end(s)) return;
    }
}

inline void discard_cards_batch(CombatState& s, const CardInstance* cards, int n, int draw_after = 0, int depth = 0, bool from_hand = true) noexcept {
    if (n <= 0 || s.done) {
        if (draw_after > 0 && !s.done) draw_cards(s, draw_after, false, depth + 1);
        return;
    }
    int batch_start = static_cast<int>(s.player.discard.count);
    for (int i = 0; i < n; ++i) {
        // CardCmd.Discard does NOT clear CF_FREE_TURN / cost_delta_turn (those clear at EOT or on play!)
        s.player.discard.push_back(cards[i]);
    }
    finish_discard_batch_from_pile(s, batch_start, draw_after, depth, from_hand);
}

// Character-aware combat card pools (zero RNG diff for Ironclad, Silent, Fool, Necrobinder, & Regent!)
inline void char_attack_pool(const CombatState& s, const CardId*& pool, int& n) noexcept {
    if (s.player.character == CHAR_SILENT) { pool = kSilentAttackCards; n = kNumSilentAttacks; }
    else if (s.player.character == CHAR_FOOL) { pool = kFoolAttackCards; n = kNumFoolAttacks; }
    else if (s.player.character == CHAR_NECROBINDER) { pool = kNecroAttackCards; n = kNumNecroAttacks; }
    else if (s.player.character == CHAR_REGENT) { pool = kRegentAttackCards; n = kNumRegentAttacks; }
    else if (s.player.character == CHAR_DEFECT) { pool = kDefectAttackCards; n = kNumDefectAttacks; }
    else { pool = kIroncladAttackCards; n = kNumIroncladAttacks; }
}
inline void char_skill_pool(const CombatState& s, const CardId*& pool, int& n) noexcept {
    if (s.player.character == CHAR_SILENT) { pool = kSilentSkillCards; n = kNumSilentSkills; }
    else if (s.player.character == CHAR_FOOL) { pool = kFoolSkillCards; n = kNumFoolSkills; }
    else if (s.player.character == CHAR_NECROBINDER) { pool = kNecroSkillCards; n = kNumNecroSkills; }
    else if (s.player.character == CHAR_REGENT) { pool = kRegentSkillCards; n = kNumRegentSkills; }
    else if (s.player.character == CHAR_DEFECT) { pool = kDefectSkillCards; n = kNumDefectSkills; }
    else { pool = kIroncladSkillCards; n = kNumIroncladSkills; }
}
inline void char_power_pool(const CombatState& s, const CardId*& pool, int& n) noexcept {
    if (s.player.character == CHAR_SILENT) { pool = kSilentPowerCards; n = kNumSilentPowers; }
    else if (s.player.character == CHAR_FOOL) { pool = kFoolPowerCards; n = kNumFoolPowers; }
    else if (s.player.character == CHAR_NECROBINDER) { pool = kNecroPowerCards; n = kNumNecroPowers; }
    else if (s.player.character == CHAR_REGENT) { pool = kRegentPowerCards; n = kNumRegentPowers; }
    else if (s.player.character == CHAR_DEFECT) { pool = kDefectPowerCards; n = kNumDefectPowers; }
    else { pool = kIroncladPowerCards; n = kNumIroncladPowers; }
}
inline void char_common_pool(const CombatState& s, const CardId*& pool, int& n) noexcept {
    if (s.player.character == CHAR_SILENT) { pool = kDraftSilCommon; n = kNum_kDraftSilCommon; }
    else if (s.player.character == CHAR_FOOL) { pool = kDraftFoolCommon; n = kNum_kDraftFoolCommon; }
    else if (s.player.character == CHAR_NECROBINDER) { pool = kDraftNecroCommon; n = kNum_kDraftNecroCommon; }
    else if (s.player.character == CHAR_REGENT) { pool = kDraftRegentCommon; n = kNum_kDraftRegentCommon; }
    else if (s.player.character == CHAR_DEFECT) { pool = kDraftDefectCommon; n = kNum_kDraftDefectCommon; }
    else { pool = kIroncladCommonCards; n = kNumIroncladCommon; }
}
inline void char_zero_cost_pool(const CombatState& s, const CardId*& pool, int& n) noexcept {
    if (s.player.character == CHAR_SILENT) { pool = kSilentZeroCostCards; n = kNumSilentZeroCost; }
    else if (s.player.character == CHAR_FOOL) { pool = kFoolZeroCostCards; n = kNumFoolZeroCost; }
    else if (s.player.character == CHAR_NECROBINDER) { pool = kNecroZeroCostCards; n = kNumNecroZeroCost; }
    else if (s.player.character == CHAR_REGENT) { pool = kRegentZeroCostCards; n = kNumRegentZeroCost; }
    else if (s.player.character == CHAR_DEFECT) { pool = kDefectZeroCostCards; n = kNumDefectZeroCost; }
    else { pool = kIroncladZeroCostCards; n = kNumIroncladZeroCost; }
}
inline CardId roll_char_generatable_card(CombatState& s) noexcept {
    if (s.player.character == CHAR_SILENT) {
        return get_silent_generatable_card(s.combat_rng.next_int(kNumSilentGeneratable));
    }
    if (s.player.character == CHAR_FOOL) {
        return get_fool_generatable_card(s.combat_rng.next_int(kNumFoolGeneratable));
    }
    if (s.player.character == CHAR_NECROBINDER) {
        return get_necro_generatable_card(s.combat_rng.next_int(kNumNecroGeneratable));
    }
    if (s.player.character == CHAR_REGENT) {
        return get_regent_generatable_card(s.combat_rng.next_int(kNumRegentGeneratable));
    }
    if (s.player.character == CHAR_DEFECT) {
        return get_defect_generatable_card(s.combat_rng.next_int(kNumDefectGeneratable));
    }
    return get_ironclad_generatable_card(s.combat_rng.next_int(kNumIroncladGeneratable));
}

// Pool-preserving combat card transformation (CardFactory.cs:16-29, used by EntropyPower):
//   Status -> StatusCardPool(13), Curse -> CurseCardPool(18),
//   Token/Event/Ancient/Colorless (incl. Shiv) -> ColorlessCardPool,
//   Class card -> own character generatable pool (always excluding original card!).
inline bool canonical_draw_card_less(const CardInstance& a, const CardInstance& b) noexcept {
    if (a.id != b.id) return static_cast<uint16_t>(a.id) < static_cast<uint16_t>(b.id);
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
    if (a.enchant_extra != b.enchant_extra) return a.enchant_extra < b.enchant_extra;
    return a.sort_key < b.sort_key;
}

inline CardId roll_transform_card_in_combat(CombatState& s, CardId orig) noexcept {
    static constexpr CardId kCombatStatusPool[] = {
        CardId::BECKON, CardId::BURN, CardId::DAZED, CardId::DEBRIS,
        CardId::INFECTION, CardId::WITHER,
        CardId::SLIMED, CardId::TOXIC, CardId::VOID_ID, CardId::WOUND,
    };
    static constexpr CardId kCombatCursePool[] = {
        CardId::BAD_LUCK, CardId::CLUMSY, CardId::CURSE_OF_THE_BELL,
        CardId::DEBT, CardId::DECAY, CardId::DOUBT, CardId::ENTHRALLED,
        CardId::FOLLY, CardId::GREED, CardId::GUILTY, CardId::INJURY,
        CardId::NORMALITY, CardId::POOR_SLEEP, CardId::REGRET, CardId::SHAME,
        CardId::SPORE_MIND, CardId::WRITHE,
    };
    auto pick_excl = [&](const CardId* pool, int n) noexcept -> CardId {
        if (n <= 0) return orig;
        int avail = 0;
        for (int i = 0; i < n; ++i) if (pool[i] != orig) avail++;
        if (avail <= 0) return pool[0];
        int pick = s.combat_rng.next_int(avail);
        for (int i = 0; i < n; ++i) {
            if (pool[i] == orig) continue;
            if (pick-- == 0) return pool[i];
        }
        return pool[0];
    };
    const CardMeta m = get_card_meta(orig);
    if (m.type == CT_STATUS) {
        return pick_excl(kCombatStatusPool, static_cast<int>(sizeof(kCombatStatusPool) / sizeof(kCombatStatusPool[0])));
    }
    if (m.type == CT_CURSE) {
        return pick_excl(kCombatCursePool, static_cast<int>(sizeof(kCombatCursePool) / sizeof(kCombatCursePool[0])));
    }
    // Helper: pick random colorless excluding orig (includes kMpColorlessAll in 2P!)
    auto pick_colorless_excl = [&]() -> CardId {
        CardId cpool[kNumColorlessGeneratable + 12];
        const int cn = fill_colorless_generatable_pool(s, cpool);
        return pick_excl(cpool, cn);
    };
    // Check if orig belongs to Silent class pool or Ironclad class pool; otherwise Token/Event/Ancient/Colorless -> Colorless!
    bool is_sil = false;
    for (int i = 0; i < kNumSilentCards; ++i) {
        if (kAllSilentCards[i] == orig) { is_sil = true; break; }
    }
    if (is_sil) {
        // Silent Ancient cards (Suppress, WraithForm) transform into Colorless per CardFactory.cs!
        if (orig == CardId::SUPPRESS || orig == CardId::WRAITH_FORM) {
            return pick_colorless_excl();
        }
        int avail = 0;
        for (int i = 0; i < kNumSilentGeneratable; ++i) if (get_silent_generatable_card(i) != orig) avail++;
        int pick = s.combat_rng.next_int(std::max(1, avail));
        for (int i = 0; i < kNumSilentGeneratable; ++i) {
            CardId cid = get_silent_generatable_card(i);
            if (cid == orig) continue;
            if (pick-- == 0) return cid;
        }
        return get_silent_generatable_card(0);
    }
    bool is_fool = false;
    for (int i = 0; i < kNumFoolCards; ++i) {
        if (kAllFoolCards[i] == orig) { is_fool = true; break; }
    }
    if (is_fool) {
        if (orig == CardId::DIVINE_SHOT || orig == CardId::LOST_LUTE) {
            return pick_colorless_excl();
        }
        int avail = 0;
        for (int i = 0; i < kNumFoolGeneratable; ++i) if (get_fool_generatable_card(i) != orig) avail++;
        int pick = s.combat_rng.next_int(std::max(1, avail));
        for (int i = 0; i < kNumFoolGeneratable; ++i) {
            CardId cid = get_fool_generatable_card(i);
            if (cid == orig) continue;
            if (pick-- == 0) return cid;
        }
        return get_fool_generatable_card(0);
    }
    bool is_necro = false;
    for (int i = 0; i < kNumNecroCards; ++i) {
        if (kAllNecroCards[i] == orig) { is_necro = true; break; }
    }
    if (is_necro && orig != CardId::FORBIDDEN_GRIMOIRE && orig != CardId::PROTECTOR) {
        int avail = 0;
        for (int i = 0; i < kNumNecroGeneratable; ++i) if (get_necro_generatable_card(i) != orig) avail++;
        int pick = s.combat_rng.next_int(std::max(1, avail));
        for (int i = 0; i < kNumNecroGeneratable; ++i) {
            CardId cid = get_necro_generatable_card(i);
            if (cid == orig) continue;
            if (pick-- == 0) return cid;
        }
        return get_necro_generatable_card(0);
    }
    bool is_regent = false;
    for (int i = 0; i < kNumRegentCards; ++i) {
        if (kAllRegentCards[i] == orig) { is_regent = true; break; }
    }
    if (is_regent) {
        if (orig == CardId::METEOR_SHOWER || orig == CardId::THE_SEALED_THRONE) {
            return pick_colorless_excl();
        }
        int avail = 0;
        for (int i = 0; i < kNumRegentGeneratable; ++i) if (get_regent_generatable_card(i) != orig) avail++;
        int pick = s.combat_rng.next_int(std::max(1, avail));
        for (int i = 0; i < kNumRegentGeneratable; ++i) {
            CardId cid = get_regent_generatable_card(i);
            if (cid == orig) continue;
            if (pick-- == 0) return cid;
        }
        return get_regent_generatable_card(0);
    }
    bool is_defect = false;
    for (int i = 0; i < kNumDefectCards; ++i) {
        if (kAllDefectCards[i] == orig) { is_defect = true; break; }
    }
    if (is_defect) {
        if (orig == CardId::BIASED_COGNITION || orig == CardId::QUADCAST) {
            return pick_colorless_excl();
        }
        int avail = 0;
        for (int i = 0; i < kNumDefectGeneratable; ++i) if (get_defect_generatable_card(i) != orig) avail++;
        int pick = s.combat_rng.next_int(std::max(1, avail));
        for (int i = 0; i < kNumDefectGeneratable; ++i) {
            CardId cid = get_defect_generatable_card(i);
            if (cid == orig) continue;
            if (pick-- == 0) return cid;
        }
        return get_defect_generatable_card(0);
    }
    bool is_ic = (orig == CardId::STRIKE_IRONCLAD || orig == CardId::DEFEND_IRONCLAD || orig == CardId::BASH);
    if (!is_ic) {
        for (int i = 0; i < kNumIroncladGeneratable; ++i) {
            if (get_ironclad_generatable_card(i) == orig) { is_ic = true; break; }
        }
    }
    if (is_ic && orig != CardId::CORRUPTION && orig != CardId::BREAK_ID) {
        int avail = 0;
        for (int i = 0; i < kNumIroncladGeneratable; ++i) if (get_ironclad_generatable_card(i) != orig) avail++;
        int pick = s.combat_rng.next_int(std::max(1, avail));
        for (int i = 0; i < kNumIroncladGeneratable; ++i) {
            CardId cid = get_ironclad_generatable_card(i);
            if (cid == orig) continue;
            if (pick-- == 0) return cid;
        }
        return get_ironclad_generatable_card(0);
    }
    return pick_colorless_excl();
}

inline CardType draw_single_card_core(CombatState& s, int depth, bool from_hand_draw = false) noexcept {
    auto& p = s.player;
    if (p.hand.count >= MAX_HAND) return CT_NONE;
    if (p.draw.count == 0) {
        if (p.discard.count == 0) return CT_NONE;
        shuffle_discard_into_draw(s);
    }
    if (p.draw.count == 0) return CT_NONE;
    CardInstance c = p.draw.pop_front();
    if (p.cards_drawn_combat < 65000) p.cards_drawn_combat++;
    if (!from_hand_draw && p.is_player_turn && p.non_initial_draws_turn < 255) {
        p.non_initial_draws_turn++;
    }
    const CardMeta dm = get_card_meta(c.id);
    const CardType dt = get_effective_card_type(c, dm);
    // SneckoEye / ConfusedPower OR Slither enchantment: randomize drawn card cost 0..3
    // Overwrites prior combat cost delta (UpMySleeve) and snapshots turn play counter (Pinpoint/Stomp)!
    if (p.powers.get(PowerId::CONFUSED_POWER) > 0 ||
        c.enchant_id == static_cast<uint8_t>(EnchantId::SLITHER)) {
        if (!(dm.meta_flags & CMF_XCOST) && is_card_playable_type(c.id, dt)) {
            if (c.flags & CF_FREE_COMBAT) c.star_free_flags |= SFF_FREE_COMBAT;
            if (c.flags & CF_FREE_TURN)   c.star_free_flags |= SFF_FREE_TURN;
            c.flags &= static_cast<uint8_t>(~(CF_FREE_COMBAT | CF_FREE_TURN));
            c.cost_override = static_cast<int8_t>(s.combat_rng.next_int(4));
            c.cost_delta_combat = 0;
            c.cost_delta_until_played = 0;
            c.cost_delta_turn = 0;
            if (c.id == CardId::UP_MY_SLEEVE || c.id == CardId::FRANTIC_ESCAPE) c.misc = 0;
            if (c.id == CardId::PINPOINT) c.cost_override_base_cnt = p.skills_played_turn;
            else if (c.id == CardId::STOMP) c.cost_override_base_cnt = static_cast<uint8_t>(std::min<uint16_t>(255, p.attacks_played_turn));
        }
    }
    // Spectral Knight HexPower & RingingPower: apply afflictions on draw
    if (p.powers.get(PowerId::HEX_POWER) > 0) {
        c.afflictions |= AFF_HEXED;
    }
    if (p.powers.get(PowerId::RINGING_POWER) > 0) {
        c.afflictions |= AFF_RINGING;
    }
    p.hand.push_back(c);
    if (c.id == CardId::VOID_ID && p.energy > 0) {
        p.energy = static_cast<int8_t>(p.energy - 1);
    } else if (c.id == CardId::KINGLY_KICK) {
        // KinglyKick.AfterCardDrawn: EnergyCost.AddThisCombat(-1) (no premature 0 clamp so Tangled/BorrowedTime +1 still nets cleanly!)
        CardInstance& hc = p.hand.cards[p.hand.count - 1];
        if (hc.cost_delta_combat > -30) {
            hc.cost_delta_combat = static_cast<int8_t>(hc.cost_delta_combat - 1);
        }
    } else if (c.id == CardId::KINGLY_PUNCH) {
        // KinglyPunch.AfterCardDrawn: permanently increase ExtraDamage by 4 (upg 6) for combat!
        CardInstance& hc = p.hand.cards[p.hand.count - 1];
        int32_t inc = (hc.flags & CF_UPGRADED) ? 6 : 4;
        hc.misc = static_cast<int16_t>(std::min<int32_t>(9999, static_cast<int32_t>(hc.misc) + inc));
    }

    // CorrosiveWavePower (AfterCardDrawn): apply Poison to all alive enemies on ANY draw!
    int16_t cw = p.powers.get(PowerId::CORROSIVE_WAVE_POWER);
    if (cw > 0 && !s.done) {
        uint8_t saved_in_play = p.relic_flags2 & RRF2_IN_CARD_PLAY;
        p.relic_flags2 &= static_cast<uint8_t>(~RRF2_IN_CARD_PLAY);
        for (int ei = 0; ei < s.num_enemies && !s.done; ++ei) {
            if (s.enemies[ei].alive && !(s.enemies[ei].flags & EF_REVIVING)) {
                apply_power_ex(s, s.enemies[ei].powers, PowerId::POISON_POWER, cw, true, false, depth + 1);
            }
        }
        p.relic_flags2 |= saved_in_play;
    }
    // SpeedsterPower (AfterCardDrawn): non-hand-draw during player turn deals unpowered AoE damage!
    if (!from_hand_draw && p.is_player_turn && !s.done) {
        int16_t spd = p.powers.get(PowerId::SPEEDSTER_POWER);
        if (spd > 0) {
            deal_aoe_non_attack_damage(s, spd);
            check_combat_end(s);
        }
    }
    // PagestormPower (AfterCardDrawn): whenever you draw an Ethereal card, draw Amount cards!
    if (!s.done && depth < 12 && is_card_ethereal(c, dm)) {
        int16_t ps = p.powers.get(PowerId::PAGESTORM_POWER);
        if (ps > 0) {
            draw_cards(s, ps, /*from_hand_draw=*/false, depth + 1);
            check_combat_end(s);
        }
    }
    // IterationPower (AfterCardDrawn): first Status card drawn each turn draws Amount cards!
    if (dt == CT_STATUS) {
        if (p.status_drawn_turn < 255) p.status_drawn_turn++;
        if (p.status_drawn_turn == 1) {
            p.defect_turn_flags |= DTF_STATUS_DRAWN_TURN;
            if (!s.done && depth < 12) {
                int16_t iter_p = p.powers.get(PowerId::ITERATION_POWER);
                if (iter_p > 0) {
                    draw_cards(s, iter_p, /*from_hand_draw=*/false, depth + 1);
                    check_combat_end(s);
                }
            }
        }
    }

    // AutomationPower: every 10 cards drawn -> gain `amount` Energy!
    for (int pk = 0; pk < p.powers.count; ++pk) {
        if (p.powers.slots[pk].id == PowerId::AUTOMATION_POWER && p.powers.slots[pk].amount > 0) {
            if (p.powers.slots[pk].skip_next_tick == 0) p.powers.slots[pk].skip_next_tick = 10;
            p.powers.slots[pk].skip_next_tick--;
            if (p.powers.slots[pk].skip_next_tick == 0) {
                p.energy = static_cast<int8_t>(std::min<int>(99, p.energy + p.powers.slots[pk].amount));
                p.powers.slots[pk].skip_next_tick = 10;
            }
            break;
        }
    }
    // CacophonyPower (2P, AfterCardDrawn on ANY player's draw!): every 33 draws -> deal 66/99 unpowered dmg to random enemy!
    if (!s.done) {
        auto tick_cacophony = [&](PlayerState& cp) {
            if (cp.is_downed || cp.hp <= 0 || cp.cacophony_cnt == 0) return;
            const int nc = std::min<int>(cp.cacophony_cnt, 4);
            for (int ci = 0; ci < nc && !s.done; ++ci) {
                if (cp.cacophony_rem[ci] > 0) cp.cacophony_rem[ci]--;
                if (cp.cacophony_rem[ci] == 0) {
                    cp.cacophony_rem[ci] = 33;
                    int rt = pick_random_hittable_enemy(s);
                    if (rt >= 0 && cp.cacophony_dmg[ci] > 0) {
                        deal_damage_to_enemy_ex(s, rt, cp.cacophony_dmg[ci], /*is_attack=*/false);
                        check_combat_end(s);
                    }
                }
            }
        };
        tick_cacophony(s.player);
        if (s.num_players > 1 && !s.done && !s.ally.is_downed && s.ally.hp > 0 && s.ally.cacophony_cnt > 0) {
            const uint8_t saved = s.actor_slot;
            set_active_player(s, static_cast<uint8_t>(saved ^ 1u));
            tick_cacophony(s.player);
            set_active_player(s, saved);
        }
        if (s.done) return dt;
    }

    // HellraiserPower (AfterCardDrawnEarly) runs BEFORE ChainsOfBinding (AfterCardDrawn),
    // but ChainsOfBinding STILL runs in Hook.AfterCardDrawn on that drawn card!
    if (p.powers.get(PowerId::HELLRAISER_POWER) > 0 && is_strike_card(c.id) && !s.done && depth < 9) {
        CardInstance auto_c = p.hand.remove_at(p.hand.count - 1);
        const uint16_t sk = auto_c.sort_key;
        const TargetType atgt = get_effective_card_target(auto_c, get_card_meta(auto_c.id));
        int tgt = (atgt == TT_ANY_ENEMY) ? pick_random_alive_enemy(s) : 0;
        if (tgt >= 0) {
            execute_card_play(s, auto_c, tgt, /*is_auto_play=*/true, /*force_exhaust=*/false, calc_auto_play_x(s, auto_c), depth + 1);
            check_combat_end(s);
        } else {
            p.discard.push_back(auto_c);
        }
        // ChainsOfBindingPower.AfterCardDrawn still binds the drawn card (consuming 1 bind slot this turn!)
        if (!s.done && p.bound_cards_remaining > 0) {
            auto mark_bound_by_sk = [sk](auto& pile) -> bool {
                for (int i = pile.count - 1; i >= 0; --i) {
                    if (pile.cards[i].sort_key == sk) {
                        if (pile.cards[i].afflictions == 0) {
                            pile.cards[i].flags |= CF_BOUND;
                            pile.cards[i].afflictions |= AFF_BOUND;
                            return true;
                        }
                        return false;
                    }
                }
                return false;
            };
            if (mark_bound_by_sk(p.discard) || mark_bound_by_sk(p.draw) || mark_bound_by_sk(p.exhaust) || mark_bound_by_sk(p.hand)) {
                p.bound_cards_remaining--;
            }
        }
        return dt;
    }

    // Queen ChainsOfBindingPower (AfterCardDrawn): first N un-afflicted cards drawn each turn are Afflicted with Bound!
    if (p.bound_cards_remaining > 0 && p.hand.count > 0 && p.hand.cards[p.hand.count - 1].afflictions == 0) {
        p.hand.cards[p.hand.count - 1].flags |= CF_BOUND;
        p.hand.cards[p.hand.count - 1].afflictions |= AFF_BOUND;
        p.bound_cards_remaining--;
    }
    return dt;
}

inline void draw_cards(CombatState& s, int count, bool from_hand_draw, int depth) noexcept {
    auto& p = s.player;
    // Exact sts2.dll Fiddle.ShouldDraw: blocks non-hand draws ONLY during player's turn (allows enemy-turn CentennialPuzzle!)
    if (!from_hand_draw && (p.powers.get(PowerId::NO_DRAW_POWER) > 0 || ((p.relic_mask2 & RF2_FIDDLE) && p.is_player_turn))) return;
    for (int i = 0; i < count; ++i) {
        if (draw_single_card_core(s, depth, from_hand_draw) == CT_NONE) break;
        if (s.done) break;
    }
}

// Helper for Pillage / EscapePlan: draw 1 card and return its effective type (CT_NONE if nothing drawn)
inline CardType draw_one_card_return_type(CombatState& s, int depth) noexcept {
    auto& p = s.player;
    if (p.powers.get(PowerId::NO_DRAW_POWER) > 0 || ((p.relic_mask2 & RF2_FIDDLE) && p.is_player_turn)) return CT_NONE;
    return draw_single_card_core(s, depth, false);
}

// ---------- Monster Move State Machines (verified against decompiled sts2.dll) ----------

inline void set_enemy_intent_from_state(EnemyState& e, uint8_t asc) noexcept {
    const bool deadly = asc >= 9;
    switch (e.id) {
        case MonsterId::FUZZY_WURM_CRAWLER: {
            int16_t dmg = deadly ? 6 : 4;
            if (e.move_state == 0 || e.move_state == 2) {
                e.intent_type = INTENT_ATTACK; e.intent_dmg = dmg; e.intent_hits = 1;
            } else {
                e.intent_type = INTENT_BUFF; e.intent_dmg = 0; e.intent_hits = 0;
            }
            break;
        }
        case MonsterId::CUBEX_CONSTRUCT: {
            int16_t blast = deadly ? 8 : 7;
            int16_t expel = deadly ? 6 : 5;
            if (e.move_state == 0) {
                e.intent_type = INTENT_BUFF; e.intent_dmg = 0; e.intent_hits = 0;
            } else if (e.move_state == 1 || e.move_state == 2) {
                e.intent_type = INTENT_ATTACK_BUFF; e.intent_dmg = blast; e.intent_hits = 1;
            } else {
                e.intent_type = INTENT_ATTACK; e.intent_dmg = expel; e.intent_hits = 2;
            }
            break;
        }
        case MonsterId::FLYCONID: {
            int16_t spore = deadly ? 9 : 8;
            int16_t smash = deadly ? 12 : 11;
            if (e.move_state == 0) {
                e.intent_type = INTENT_DEBUFF; e.intent_dmg = 0; e.intent_hits = 0;
            } else if (e.move_state == 1) {
                e.intent_type = INTENT_ATTACK_DEBUFF; e.intent_dmg = spore; e.intent_hits = 1;
            } else {
                e.intent_type = INTENT_ATTACK; e.intent_dmg = smash; e.intent_hits = 1;
            }
            break;
        }
        case MonsterId::LEAF_SLIME_M: {
            int16_t clump = deadly ? 9 : 8;
            if (e.move_state == 0) {
                e.intent_type = INTENT_DEBUFF; e.intent_dmg = 0; e.intent_hits = 0;
            } else {
                e.intent_type = INTENT_ATTACK; e.intent_dmg = clump; e.intent_hits = 1;
            }
            break;
        }
        case MonsterId::TWIG_SLIME_M: {
            int16_t clump = deadly ? 12 : 11;
            if (e.move_state == 0) {
                e.intent_type = INTENT_DEBUFF; e.intent_dmg = 0; e.intent_hits = 0;
            } else {
                e.intent_type = INTENT_ATTACK; e.intent_dmg = clump; e.intent_hits = 1;
            }
            break;
        }
        default:
            e.intent_type = INTENT_NONE; e.intent_dmg = 0; e.intent_hits = 0;
            break;
    }
}

inline void enemy_roll_next_move(CombatState& s, int enemy_idx, bool is_first_turn) noexcept {
    EnemyState& e = s.enemies[enemy_idx];
    if (!e.alive && !(e.flags & EF_REVIVING) && !(e.flags2 & EF2_DEAD_SEGMENT)) return;
    if (s.use_extracted_enc) {
        exact_roll_next_move(s, enemy_idx, is_first_turn);
        return;
    }
    switch (e.id) {
        case MonsterId::FUZZY_WURM_CRAWLER:
            if (is_first_turn) e.move_state = 0;
            else if (e.move_state == 0) e.move_state = 1;
            else if (e.move_state == 1) e.move_state = 2;
            else e.move_state = 0;
            break;

        case MonsterId::CUBEX_CONSTRUCT:
            if (is_first_turn) e.move_state = 0;
            else if (e.move_state == 0) e.move_state = 1;
            else if (e.move_state == 1) e.move_state = 2;
            else if (e.move_state == 2) e.move_state = 3;
            else e.move_state = 1;
            break;

        case MonsterId::FLYCONID: {
            auto in_recent = [&](uint8_t st, int n_back) {
                int start = std::max(0, static_cast<int>(e.move_log_len) - n_back);
                for (int i = start; i < e.move_log_len; ++i)
                    if (e.move_log[i] == st) return true;
                return false;
            };
            if (is_first_turn) {
                float w1 = 1.0f, w2 = 1.0f;
                float r = s.monster_ai_rng.next_float(w1 + w2);
                e.move_state = (r <= w1) ? 1 : 2;
            } else {
                float w0 = in_recent(0, 3) ? 0.0f : 1.0f;
                float w1 = in_recent(1, 2) ? 0.0f : 1.0f;
                float w2 = in_recent(2, 1) ? 0.0f : 1.0f;
                float r = s.monster_ai_rng.next_float(w0 + w1 + w2);
                if (r <= w0) e.move_state = 0;
                else if (r <= w0 + w1) e.move_state = 1;
                else e.move_state = 2;
            }
            break;
        }
        case MonsterId::LEAF_SLIME_M:
            if (is_first_turn) e.move_state = 0;
            else e.move_state = (e.move_state == 0) ? 1 : 0;
            break;

        case MonsterId::TWIG_SLIME_M: {
            if (is_first_turn) {
                e.move_state = 0;
            } else {
                bool last_sticky = e.move_log_len > 0 && e.move_log[e.move_log_len - 1] == 0;
                bool last2_pounce = e.move_log_len >= 2 &&
                    e.move_log[e.move_log_len - 1] == 1 && e.move_log[e.move_log_len - 2] == 1;
                float w_pounce = last2_pounce ? 0.0f : 1.0f;
                float w_sticky = last_sticky ? 0.0f : 1.0f;
                float r = s.monster_ai_rng.next_float(w_pounce + w_sticky);
                e.move_state = (r <= w_pounce) ? 1 : 0;
            }
            break;
        }
        default:
            break;
    }
    set_enemy_intent_from_state(e, s.ascension);
}

inline bool execute_enemy_move(CombatState& s, int enemy_idx) noexcept {
    if (s.use_extracted_enc) {
        return exact_execute_enemy_move(s, enemy_idx);
    }
    EnemyState& e = s.enemies[enemy_idx];
    if (!e.alive || s.done) return false;
    if (e.move_log_len < 16) e.move_log[e.move_log_len++] = e.move_state;
    else {
        for (int i = 1; i < 16; ++i) e.move_log[i - 1] = e.move_log[i];
        e.move_log[15] = e.move_state;
    }

    if (e.stunned) {
        e.stunned = 0;
        return false;
    }

    auto do_attack = [&](int32_t base_dmg, int hits) {
        const bool has_krane = (s.player.silent_relic_mask & SRF_PAPER_KRANE) != 0;
        for (int h = 0; h < hits && s.player.hp > 0 && e.alive; ++h) {
            const int16_t e_doom = e.powers.get(PowerId::DOOM_POWER);
            const bool undying_half = ((s.player.necro_relic_mask & NRF_UNDYING_SIGIL) != 0) && (e_doom > 0) && (e.hp <= e_doom);
            int32_t dmg = calc_attack_damage(base_dmg, e.powers, s.player.powers, false, true, 0, false, false, false, false, has_krane, undying_half);
            deal_damage_to_player(s, dmg, false, true, &e, nullptr);
        }
    };

    const bool deadly = s.ascension >= 9;
    switch (e.id) {
        case MonsterId::FUZZY_WURM_CRAWLER:
            if (e.move_state == 0 || e.move_state == 2) {
                do_attack(deadly ? 6 : 4, 1);
            } else {
                apply_power(e.powers, PowerId::STRENGTH_POWER, 7);
            }
            break;

        case MonsterId::CUBEX_CONSTRUCT:
            if (e.move_state == 0) {
                apply_power(e.powers, PowerId::STRENGTH_POWER, 2);
            } else if (e.move_state == 1 || e.move_state == 2) {
                do_attack(deadly ? 8 : 7, 1);
                if (s.player.hp > 0 && e.alive) apply_power(e.powers, PowerId::STRENGTH_POWER, 2);
            } else {
                do_attack(deadly ? 6 : 5, 2);
            }
            break;

        case MonsterId::FLYCONID:
            if (e.move_state == 0) {
                apply_power(s.player.powers, PowerId::VULNERABLE_POWER, 2, /*skip_next_tick=*/true);
            } else if (e.move_state == 1) {
                do_attack(deadly ? 9 : 8, 1);
                if (s.player.hp > 0 && e.alive) apply_power(s.player.powers, PowerId::FRAIL_POWER, 2, /*skip_next_tick=*/true);
            } else {
                do_attack(deadly ? 12 : 11, 1);
            }
            break;

        case MonsterId::LEAF_SLIME_M:
            if (e.move_state == 0) {
                for (int k = 0; k < 2; ++k) {
                    CardInstance sl{};
                    sl.id = CardId::SLIMED;
                    sl.sort_key = s.next_sort_key++;
                    sl.cost_override = -1;
                    sl.flags = CF_EXHAUST;
                    s.player.discard.push_back(sl);
                }
            } else {
                do_attack(deadly ? 9 : 8, 1);
            }
            break;

        case MonsterId::TWIG_SLIME_M:
            if (e.move_state == 0) {
                CardInstance sl{};
                sl.id = CardId::SLIMED;
                sl.sort_key = s.next_sort_key++;
                sl.cost_override = -1;
                sl.flags = CF_EXHAUST;
                s.player.discard.push_back(sl);
            } else {
                do_attack(deadly ? 12 : 11, 1);
            }
            break;

        default:
            break;
    }
    return false;
}

inline void tick_down_round_powers(PowerMap& pm) noexcept {
    pm.tick_down_duration(PowerId::VULNERABLE_POWER);
    pm.tick_down_duration(PowerId::WEAK_POWER);
    pm.tick_down_duration(PowerId::FRAIL_POWER);
}

// Start a new player turn
inline void clear_player_block_turn_start(CombatState& s) noexcept {
    // Clear block unless BarricadePower or BlurPower is active (SturdyClamp retains up to 10 Block!)
    // Note: BlurPower ticks down in AfterSideTurnStart (TS_AFTER_SIDE_START), NOT here!
    int16_t blur_pow = s.player.powers.get(PowerId::BLUR_POWER);
    if (s.player.powers.get(PowerId::BARRICADE_POWER) <= 0 && blur_pow <= 0) {
        if (s.player.relic_mask & RF_STURDY_CLAMP) {
            s.player.block = static_cast<int16_t>(std::min<int16_t>(s.player.block, 10));
        } else {
            s.player.block = 0;
        }
    }
}

// P1-5 FIX: Side-wide Phase-A turn-start reset for 2P (runs for ALL participating alive players BEFORE P0's
// turn-start hooks/auto-plays so P0's EnergySurge/Plot/Constellation/HuddleUp never get overwritten or prematurely consumed by P1!).
inline void reset_player_turn_start_base_2p(CombatState& s) noexcept {
    auto& p = s.player;
    p.turn_num++;
    p.is_player_turn = 1;
    p.ready_to_end_turn = 0;
    p.fool_turn_flags = FTF_NONE;
    p.encore_played_since = 0;
    p.encore_in_flight = 0;
    p.stretch_in_flight = 0;
    p.stretch_gave_bonus = 0;
    p.in_arrow_shot_attack = 0;
    p.powers.set(PowerId::TAINTED_POWER, 0);
    reset_melody_turn_counters(p);
    p.stars_gained_turn = 0;
    p.stars_spent_turn = 0;
    p.regent_turn_flags = 0;
    p.void_form_played_turn = 0;
    p.cards_played_turn = 0;
    p.manual_cards_played_turn = 0;
    p.attacks_played_turn = 0;
    p.skills_played_turn = 0;
    p.first_in_series_plays_turn = 0;
    p.block_cards_this_turn = 0;
    p.attacks_started_turn = 0;
    p.shivs_played_turn = 0;
    p.osty_attacks_turn = 0;
    p.necro_turn_flags = 0;
    p.energy_spent_turn = 0;
    p.feral_zero_atks_turn = 0;
    p.status_drawn_turn = 0;
    p.defect_turn_flags &= static_cast<uint8_t>(~DTF_STATUS_DRAWN_TURN);
    p.non_initial_draws_turn = 0;
    p.discards_this_turn = 0;
    p.sly_triggered_turn = 0;
    p.bound_played_turn = 0;
    p.bound_cards_remaining = static_cast<uint8_t>(std::max<int16_t>(0, p.powers.get(PowerId::CHAINS_OF_BINDING_POWER)));
    p.tender_lost_turn = 0;
    p.exhausted_this_turn = 0;
    p.lost_hp_this_turn = 0;
    p.juggling_attacks = 0;
    p.kusarigama_ctr = 0;
    p.rainbow_mask_turn = 0;
    p.hp_lost_dmg_turn = 0;
    if (p.paels_legion_cd > 0) p.paels_legion_cd--;
    p.relic_flags &= static_cast<uint16_t>(~RRF_DEMON_TONGUE_USD);
    p.relic_flags2 &= static_cast<uint8_t>(~RRF2_MUSIC_BOX_USD);

    clear_player_block_turn_start(s);

    // Snapshot & consume DRAW_CARDS_NEXT_TURN_POWER from previous round BEFORE P0 can cast Plot this round!
    p.pending_draw_next_turn_snap = p.powers.get(PowerId::DRAW_CARDS_NEXT_TURN_POWER);
    if (p.pending_draw_next_turn_snap > 0) p.powers.set(PowerId::DRAW_CARDS_NEXT_TURN_POWER, 0);

    // Reset base energy side-wide BEFORE P0's turn-start auto-plays (e.g. EnergySurge)
    int32_t eff_max_e = static_cast<int32_t>(p.max_energy) + p.powers.get(PowerId::PYRE_POWER) +
                        p.powers.get(PowerId::DEMESNE_POWER) + p.powers.get(PowerId::FRIENDSHIP_POWER) -
                        p.powers.get(PowerId::WASTE_AWAY_POWER);
    int16_t ent_e = p.powers.get(PowerId::ENERGY_NEXT_TURN_POWER);
    if (ent_e > 0) {
        p.powers.set(PowerId::ENERGY_NEXT_TURN_POWER, 0);
        eff_max_e += ent_e;
    }
    int16_t rad_e = p.powers.get(PowerId::RADIANCE_POWER);
    if (rad_e > 0) {
        p.powers.set(PowerId::RADIANCE_POWER, static_cast<int16_t>(rad_e - 1));
        eff_max_e += 1;
    }
    if ((p.relic_mask | p.relic_mask2) != 0) {
        if ((p.relic_mask & RF_ART_OF_WAR) && p.art_of_war_ready) {
            eff_max_e += 1;
            p.art_of_war_ready = 0;
        }
        if (p.relic_mask & RF_HAPPY_FLOWER) {
            p.happy_flower_ctr = static_cast<uint8_t>((p.happy_flower_ctr + 1) % 3);
            if (p.happy_flower_ctr == 0) eff_max_e += 1;
        }
        if (p.relic_mask2 & RF2_FAKE_HAPPY_FLOWER) {
            p.fake_happy_flower_ctr = static_cast<uint8_t>((p.fake_happy_flower_ctr + 1) % 5);
            if (p.fake_happy_flower_ctr == 0) eff_max_e += 1;
        }
        if ((p.relic_mask & RF_LANTERN) && p.turn_num == 1) eff_max_e += 1;
        if ((p.relic_mask & RF_VENERABLE_TEA_SET) && p.turn_num == 1 && (p.relic_flags & RRF_TEA_SET_RDY)) {
            eff_max_e += 2;
            p.relic_flags &= static_cast<uint16_t>(~RRF_TEA_SET_RDY);
        }
        if ((p.relic_mask2 & RF2_FAKE_TEA_SET) && p.turn_num == 1 && p.fake_tea_set_ready) {
            eff_max_e += 1;
            p.fake_tea_set_ready = 0;
        }
        if ((p.relic_mask2 & RF2_VERY_HOT_COCOA) && p.turn_num == 1) eff_max_e += 4;
        if ((p.relic_mask2 & RF2_BOOMING_CONCH) && p.turn_num == 1 && (p.relic_flags & RRF_IS_ELITE_ROOM)) eff_max_e += 1;
        if ((p.relic_mask & RF_CANDELABRA) && p.turn_num == 2) eff_max_e += 2;
        if ((p.relic_mask & RF_CHANDELIER) && p.turn_num == 3) eff_max_e += 3;
        if ((p.relic_mask2 & RF2_PAELS_FLESH) && p.turn_num >= 3) eff_max_e += 1;
        if (p.relic_mask2 & RF2_BREAD) {
            if (p.turn_num == 1) eff_max_e -= 2;
            else eff_max_e += 1;
        }
        if ((p.relic_mask2 & RF2_PUMPKIN_CANDLE) && (p.relic_flags & RRF_PUMPKIN_LIT)) eff_max_e += 1;
        if ((p.relic_mask2 & RF2_SEAL_OF_GOLD) && (p.relic_flags & RRF_SEAL_HAS_GOLD)) {
            eff_max_e += 1;
            if (p.seal_gold_charges > 0) {
                p.seal_gold_charges--;
                if (p.coop_seal_gold_spent < 255) p.coop_seal_gold_spent++;
                if (p.seal_gold_charges == 0) {
                    p.relic_flags &= static_cast<uint16_t>(~RRF_SEAL_HAS_GOLD);
                }
            }
        }
        if ((p.relic_mask2 & RF2_PAELS_TEARS) && (p.relic_flags & RRF_PAELS_TEARS_RDY)) {
            eff_max_e += 2;
            p.relic_flags &= static_cast<uint16_t>(~RRF_PAELS_TEARS_RDY);
        }
    }
    if ((p.relic_mask & RF_ICE_CREAM) && p.turn_num > 1) {
        p.energy = static_cast<int8_t>(std::min<int32_t>(99, static_cast<int32_t>(p.energy) + std::max<int32_t>(0, eff_max_e)));
    } else {
        p.energy = static_cast<int8_t>(std::max<int32_t>(0, std::min<int32_t>(99, eff_max_e)));
    }
}

inline void begin_player_turn(CombatState& s, bool is_extra_turn = false, bool skip_block_clear = false, bool pre_reset_done = false) noexcept {
    if (!is_extra_turn) s.round_num++;
    s.end_turn_flags = 0;
    if (!pre_reset_done) {
        s.player.turn_num++;
        s.player.is_player_turn = 1;
        s.player.fool_turn_flags = FTF_NONE;
        s.player.encore_played_since = 0;
        s.player.encore_in_flight = 0;
        s.player.stretch_in_flight = 0;
        s.player.stretch_gave_bonus = 0;
        s.player.in_arrow_shot_attack = 0;
        // TaintedPower (v0.115.0): cleared in BeforeSideTurnStart (so Extra Turns also clear Tainted!)
        s.player.powers.set(PowerId::TAINTED_POWER, 0);
        reset_melody_turn_counters(s.player);
        // Reset Regent per-turn counters BEFORE DivineRight / Genesis / StarNextTurn so Turn-1 Stars count for Radiate!
        s.player.stars_gained_turn = 0;
        s.player.stars_spent_turn = 0;
        s.player.regent_turn_flags = 0;
        if (!skip_block_clear) s.player.void_form_played_turn = 0;
        s.player.ready_to_end_turn = 0;
    }

    // AggressionPower (BeforeSideTurnStart): pull up to `amount` random Attacks from Discard -> Hand and upgrade
    // Note: sts2 calls UnstableShuffle(CombatCardSelection) even when discard has 0 Attacks (consuming 1 next_ulong)!
    int16_t agg = s.player.powers.get(PowerId::AGGRESSION_POWER);
    if (agg > 0) {
        int atk_indices[MAX_PILE];
        int atk_cnt = 0;
        for (int i = 0; i < s.player.discard.count; ++i) {
            const CardInstance& dc = s.player.discard.cards[i];
            if (get_effective_card_type(dc, get_card_meta(dc.id)) == CT_ATTACK) {
                atk_indices[atk_cnt++] = i;
            }
        }
        s.card_select_rng.unstable_shuffle(atk_indices, atk_cnt);
        if (atk_cnt > 0) {
            int take = std::min<int>(agg, atk_cnt);
            std::sort(atk_indices, atk_indices + take, std::greater<int>());
            for (int k = 0; k < take && s.player.hand.count < MAX_HAND; ++k) {
                CardInstance c = s.player.discard.remove_at(atk_indices[k]);
                upgrade_card_in_place(c);
                s.player.hand.push_back(c);
            }
        }
    }

    // HistoryCourse: snapshot previous turn's last Attack BEFORE any draw/start-of-turn card triggers!
    const uint16_t hc_prev_atk = s.player.history_last_atk_packed;
    s.player.history_last_atk_packed = 0;

    // Clear block unless already pre-cleared side-wide in 2P begin_round_2p / end_round_2p (R5 P1-2)!
    if (!skip_block_clear) {
        clear_player_block_turn_start(s);
    }

    // AfterBlockCleared relics: Anchor (T1 +10), FakeAnchor (T1 +4), HornCleat (T2 +14), CaptainsWheel (T3 +18), Sai (+7 every turn)
    // (DiamondDiadem runs in AfterSideTurnStart after BlurPower tick-down!)
    if ((s.player.relic_mask & (RF_ANCHOR | RF_HORN_CLEAT | RF_CAPTAINS_WHEEL)) ||
        (s.player.relic_mask2 & RF2_SAI) ||
        (s.player.event_relic_mask & ERF_FAKE_ANCHOR)) {
        if ((s.player.relic_mask & RF_ANCHOR) && s.player.turn_num == 1) {
            gain_player_block(s, 10, false);
            if (check_combat_end(s)) return;
        }
        if ((s.player.event_relic_mask & ERF_FAKE_ANCHOR) && s.player.turn_num == 1) {
            gain_player_block(s, 4, false);
            if (check_combat_end(s)) return;
        }
        if ((s.player.relic_mask & RF_HORN_CLEAT) && s.player.turn_num == 2) {
            gain_player_block(s, 14, false);
            if (check_combat_end(s)) return;
        }
        if ((s.player.relic_mask & RF_CAPTAINS_WHEEL) && s.player.turn_num == 3) {
            gain_player_block(s, 18, false);
            if (check_combat_end(s)) return;
        }
        if (s.player.relic_mask2 & RF2_SAI) {
            gain_player_block(s, 7, false);
            if (check_combat_end(s)) return;
        }
    }

    // AfterBlockCleared triggers: SelfFormingClayPower, BlockNextTurnPower (Prolong) & ToricToughnessPower
    int16_t sfc = s.player.powers.get(PowerId::SELF_FORMING_CLAY_POWER);
    if (sfc > 0) {
        s.player.powers.set(PowerId::SELF_FORMING_CLAY_POWER, 0);
        gain_player_block(s, sfc, false);
        if (check_combat_end(s)) return;
    }
    int16_t bnt = s.player.powers.get(PowerId::BLOCK_NEXT_TURN_POWER);
    if (bnt > 0) {
        s.player.powers.set(PowerId::BLOCK_NEXT_TURN_POWER, 0);
        gain_player_block(s, bnt, false);
        if (check_combat_end(s)) return;
    }
    if (s.player.next_turn_block > 0) {
        uint8_t ntb = s.player.next_turn_block;
        s.player.next_turn_block = 0;
        gain_player_block(s, ntb, false);
        if (check_combat_end(s)) return;
    }
    for (int pk = 0; pk < s.player.powers.count; ++pk) {
        if (s.player.powers.slots[pk].id == PowerId::TORIC_TOUGHNESS_POWER) {
            int16_t tt_blk = s.player.powers.slots[pk].amount;
            uint8_t tt_rem = s.player.powers.slots[pk].skip_next_tick;
            if (tt_rem <= 1) s.player.powers.set(PowerId::TORIC_TOUGHNESS_POWER, 0);
            else s.player.powers.slots[pk].skip_next_tick = static_cast<uint8_t>(tt_rem - 1);
            if (tt_blk > 0) {
                gain_player_block(s, tt_blk, false);
                if (check_combat_end(s)) return;
            }
            break;
        }
    }

    // Turn 1 Combat-Start Relics (zero overhead when relic masks are all 0!)
    if (s.player.turn_num == 1 && (((s.player.relic_mask | s.player.relic_mask2) != 0) || s.player.event_relic_mask != 0 || s.player.silent_relic_mask != 0 || s.player.fool_relic_mask != 0 || s.player.necro_relic_mask != 0 || s.player.regent_relic_mask != 0 || s.player.defect_relic_mask != 0)) {
        auto& p = s.player;
        // Defect Turn 1 Relics: DataDisk (AfterRoomEntered: +1 Focus), CrackedCore (BeforeSideTurnStart: 1 Lightning),
        // PowerCell (BeforeSideTurnStart: up to 2 random 0-cost non-X cards from Draw -> Hand, non-Innate first)
        if (p.defect_relic_mask & DRF_DATA_DISK) {
            apply_power_ex(s, p.powers, PowerId::FOCUS_POWER, 1, true);
        }
        if (p.defect_relic_mask & DRF_CRACKED_CORE) {
            channel_orb(s, ORB_LIGHTNING);
            if (check_combat_end(s)) return;
        }
        if (p.defect_relic_mask & DRF_POWER_CELL) {
            uint16_t non_inn_keys[MAX_PILE], inn_keys[MAX_PILE];
            int n_non_inn = 0, n_inn = 0;
            for (int i = 0; i < p.draw.count; ++i) {
                const CardInstance& dc = p.draw.cards[i];
                const CardMeta dcm = get_card_meta(dc.id);
                const CardType dct = get_effective_card_type(dc, dcm);
                if (!(dcm.meta_flags & CMF_XCOST) && is_card_playable_type(dc.id, dct) &&
                    get_card_local_energy_cost(s, dc, dcm) == 0) {
                    const bool is_inn = ((dc.flags & CF_INNATE) != 0) || ((dcm.meta_flags & CMF_INNATE) != 0) ||
                                        ((dc.flags & CF_UPGRADED) != 0 && (dcm.meta_flags & CMF_UPG_INNATE) != 0);
                    if (is_inn) inn_keys[n_inn++] = dc.sort_key;
                    else non_inn_keys[n_non_inn++] = dc.sort_key;
                }
            }
            if (n_non_inn > 1) s.card_select_rng.unstable_shuffle(non_inn_keys, n_non_inn);
            if (n_inn > 1) s.card_select_rng.unstable_shuffle(inn_keys, n_inn);
            uint16_t picked_keys[2] = {};
            int n_pick = 0;
            for (int k = 0; k < n_non_inn && n_pick < 2; ++k) picked_keys[n_pick++] = non_inn_keys[k];
            for (int k = 0; k < n_inn && n_pick < 2; ++k) picked_keys[n_pick++] = inn_keys[k];
            for (int k = 0; k < n_pick && p.hand.count < MAX_HAND; ++k) {
                for (int i = 0; i < p.draw.count; ++i) {
                    if (p.draw.cards[i].sort_key == picked_keys[k]) {
                        p.hand.push_back(p.draw.remove_at(i));
                        break;
                    }
                }
            }
        }
        // Regent Starter Relic (AfterRoomEntered CombatRoom): DivineRight (+3 Stars, counts for T1 Radiate!)
        if (p.regent_relic_mask & RGF_DIVINE_RIGHT) {
            gain_stars(s, 3, 0);
            if (check_combat_end(s)) return;
        }
        // Necrobinder Starter Relics (BeforeCombatStart): BoundPhylactery (Summon 1), PhylacteryUnbound (Summon 5)
        if (p.necro_relic_mask & NRF_BOUND_PHYLACTERY) summon_osty(s, 1);
        if (p.necro_relic_mask & NRF_PHYLACTERY_UNBOUND) summon_osty(s, 5);
        // Fool Starter Relics (AfterRoomEntered CombatRoom): SongBow (+6 Aim), Storyteller (+12 Aim)
        if (p.fool_relic_mask & FRF_SONG_BOW) apply_power_ex(s, p.powers, PowerId::AIM_POWER, 6, true);
        if (p.fool_relic_mask & FRF_STORYTELLER) apply_power_ex(s, p.powers, PowerId::AIM_POWER, 12, true);
        if (p.relic_mask & RF_STONE_CRACKER) {
            int upg_idx[MAX_PILE];
            int ucnt = 0;
            for (int i = 0; i < p.draw.count; ++i) {
                if (is_card_upgradable(p.draw.cards[i])) upg_idx[ucnt++] = i;
            }
            int take = std::min<int>(2, ucnt);
            for (int k = 0; k < take; ++k) {
                int pick = k + s.card_select_rng.next_int(ucnt - k);
                std::swap(upg_idx[k], upg_idx[pick]);
                upgrade_card_in_place(p.draw.cards[upg_idx[k]]);
            }
        }
        if (p.relic_mask2 & RF2_BLESSED_ANTLER) {
            for (int k = 0; k < 3 && p.draw.count < MAX_PILE; ++k) {
                insert_card_into_draw_random(s, make_status_card(s, CardId::DAZED));
                on_card_generated_by_player(s, 0, true);
            }
        }
        if ((p.relic_mask2 & RF2_SNECKO_EYE) || (p.event_relic_mask & ERF_FAKE_SNECKO_EYE)) {
            p.powers.set(PowerId::CONFUSED_POWER, 1);
        }
        if (p.relic_mask2 & RF2_JEWELED_MASK) {
            // JeweledMask.cs: prefers non-Innate Power cards first, falling back to Innate Powers if none!
            int pwr_non_inn[MAX_PILE], pwr_inn[MAX_PILE];
            int n_non_inn = 0, n_inn = 0;
            for (int i = 0; i < p.draw.count; ++i) {
                const CardInstance& dc = p.draw.cards[i];
                const CardMeta dcm = get_card_meta(dc.id);
                if (get_effective_card_type(dc, dcm) == CT_POWER) {
                    const bool is_inn = ((dc.flags & CF_INNATE) != 0) || ((dcm.meta_flags & CMF_INNATE) != 0) ||
                                        ((dc.flags & CF_UPGRADED) != 0 && (dcm.meta_flags & CMF_UPG_INNATE) != 0);
                    if (is_inn) pwr_inn[n_inn++] = i;
                    else pwr_non_inn[n_non_inn++] = i;
                }
            }
            const int* pool_arr = (n_non_inn > 0) ? pwr_non_inn : pwr_inn;
            const int pcnt = (n_non_inn > 0) ? n_non_inn : n_inn;
            if (pcnt > 0 && p.hand.count < MAX_HAND) {
                int pick = pool_arr[s.card_select_rng.next_int(pcnt)];
                CardInstance jc = p.draw.remove_at(pick);
                jc.flags |= CF_FREE_COMBAT;
                p.hand.push_back(jc);
            }
        }
        if (p.relic_mask & RF_VAJRA) apply_power_ex(s, p.powers, PowerId::STRENGTH_POWER, 1, true);
        if (p.relic_mask & RF_ODDLY_SMOOTH_STONE) apply_power_ex(s, p.powers, PowerId::DEXTERITY_POWER, 1, true);
        if (p.relic_mask & RF_BRONZE_SCALES) apply_power_ex(s, p.powers, PowerId::THORNS_POWER, 3, true);
        if (p.relic_mask & RF_GORGET) apply_power_ex(s, p.powers, PowerId::PLATING_POWER, 4, true);
        if (p.relic_mask2 & RF2_RINGING_TRIANGLE) apply_power_ex(s, p.powers, PowerId::RETAIN_HAND_POWER, 1, true);
        if ((p.relic_mask2 & RF2_BELT_BUCKLE) && p.potions_held_count == 0 && !(p.relic_flags & RRF_BELT_BUCKLE_ACT)) {
            p.relic_flags |= RRF_BELT_BUCKLE_ACT;
            apply_power_ex(s, p.powers, PowerId::DEXTERITY_POWER, 2, true);
        }
        if ((p.relic_mask2 & RF2_SLING_OF_COURAGE) && (p.relic_flags & RRF_IS_ELITE_ROOM)) {
            apply_power_ex(s, p.powers, PowerId::STRENGTH_POWER, 2, true);
        }
        if (p.relic_mask2 & RF2_SWORD_OF_JADE) {
            apply_power_ex(s, p.powers, PowerId::STRENGTH_POWER, 3, true);
        }
        if ((p.relic_mask & RF_PANTOGRAPH) && (p.relic_flags & RRF_IS_BOSS_ROOM)) {
            heal_player(s, 25);
        }
        if (p.relic_mask & RF_BLOOD_VIAL) {
            heal_player(s, 2);
        }
        if (p.event_relic_mask & ERF_FAKE_BLOOD_VIAL) {
            heal_player(s, 1);
        }
        if (p.relic_mask2 & RF2_BATH_TOWEL) {
            heal_player(s, 8);
        }
        if (p.relic_mask & RF_AKABEKO) {
            apply_power_ex(s, p.powers, PowerId::VIGOR_POWER, 8, true);
        }
        if (p.relic_mask & RF_RED_SKULL) {
            update_red_skull(s);
        }
        if (p.relic_mask2 & RF2_PHILOSOPHERS_STONE) {
            for (int i = 0; i < s.num_enemies; ++i) {
                if (s.enemies[i].alive) apply_power(s.enemies[i].powers, PowerId::STRENGTH_POWER, 1);
            }
        }
        if (p.relic_mask & RF_BAG_OF_MARBLES) {
            for (int i = 0; i < s.num_enemies; ++i) {
                if (s.enemies[i].alive) apply_power_ex(s, s.enemies[i].powers, PowerId::VULNERABLE_POWER, 1, true);
            }
        }
        if (p.relic_mask & RF_RED_MASK) {
            for (int i = 0; i < s.num_enemies; ++i) {
                if (s.enemies[i].alive) apply_power_ex(s, s.enemies[i].powers, PowerId::WEAK_POWER, 1, true);
            }
        }
        // TwistedFunnel (Turn 1 BeforeSideTurnStart): runs alongside BagOfMarbles/RedMask, BEFORE FestivePopper!
        if (p.silent_relic_mask & SRF_TWISTED_FUNNEL) {
            for (int i = 0; i < s.num_enemies && !s.done; ++i) {
                if (s.enemies[i].alive && !(s.enemies[i].flags & EF_REVIVING)) {
                    apply_power_ex(s, s.enemies[i].powers, PowerId::POISON_POWER, 4, true);
                }
            }
        }
        // Event combat relics (Turn 1 start): TormentousCollar, EmberTea, TeaOfDiscourtesy
        if ((p.event_relic_mask & ERF_TORMENTOUS_COLLAR) && (p.relic_flags & RRF_IS_ELITE_ROOM)) {
            for (int i = 0; i < s.num_enemies; ++i) {
                if (s.enemies[i].alive) apply_power_ex(s, s.enemies[i].powers, PowerId::WEAK_POWER, 2, true);
            }
        }
        if (p.event_relic_mask & ERF_EMBER_TEA_ACTIVE) {
            apply_power_ex(s, p.powers, PowerId::STRENGTH_POWER, 2, true);
        }
        if (p.event_relic_mask & ERF_TEA_DISCOURTESY) {
            for (int k = 0; k < 2 && p.draw.count < MAX_PILE; ++k) {
                CardInstance dz{};
                dz.id = CardId::DAZED;
                dz.flags = CF_ETHEREAL;
                dz.sort_key = s.next_sort_key++;
                int pos = s.combat_rng.next_int(p.draw.count + 1);
                p.draw.push_back(dz);
                if (pos < p.draw.count - 1) std::swap(p.draw.cards[pos], p.draw.cards[p.draw.count - 1]);
                // BeforeCombatStart (before Turn 1 BeforeSideTurnStart): logs CardGeneratedEntry for Supermassive without firing T1 Regalite!
                if (p.cards_generated_combat < 255) p.cards_generated_combat++;
                for (int ri = 0; ri < p.draw.count; ++ri) {
                    if (p.draw.cards[ri].id == CardId::ROCKET_PUNCH && p.draw.cards[ri].cost_delta_until_played > -20) {
                        p.draw.cards[ri].cost_delta_until_played--;
                    }
                }
            }
        }
    }

    if (!pre_reset_done) {
        int32_t eff_max_e = static_cast<int32_t>(s.player.max_energy) + s.player.powers.get(PowerId::PYRE_POWER) +
                            s.player.powers.get(PowerId::DEMESNE_POWER) + s.player.powers.get(PowerId::FRIENDSHIP_POWER) -
                            s.player.powers.get(PowerId::WASTE_AWAY_POWER);
        int16_t ent_e = s.player.powers.get(PowerId::ENERGY_NEXT_TURN_POWER);
        if (ent_e > 0) {
            s.player.powers.set(PowerId::ENERGY_NEXT_TURN_POWER, 0);
            eff_max_e += ent_e;
        }
        int16_t rad_e = s.player.powers.get(PowerId::RADIANCE_POWER);
        if (rad_e > 0) {
            s.player.powers.set(PowerId::RADIANCE_POWER, static_cast<int16_t>(rad_e - 1));
            eff_max_e += 1;
        }
        if ((s.player.relic_mask | s.player.relic_mask2) != 0) {
            auto& p = s.player;
            if ((p.relic_mask & RF_ART_OF_WAR) && p.art_of_war_ready) {
                eff_max_e += 1;
                p.art_of_war_ready = 0;
            }
            if (p.relic_mask & RF_HAPPY_FLOWER) {
                p.happy_flower_ctr = static_cast<uint8_t>((p.happy_flower_ctr + 1) % 3);
                if (p.happy_flower_ctr == 0) eff_max_e += 1;
            }
            if (p.relic_mask2 & RF2_FAKE_HAPPY_FLOWER) {
                p.fake_happy_flower_ctr = static_cast<uint8_t>((p.fake_happy_flower_ctr + 1) % 5);
                if (p.fake_happy_flower_ctr == 0) eff_max_e += 1;
            }
            if ((p.relic_mask & RF_LANTERN) && p.turn_num == 1) eff_max_e += 1;
            if ((p.relic_mask & RF_VENERABLE_TEA_SET) && p.turn_num == 1 && (p.relic_flags & RRF_TEA_SET_RDY)) {
                eff_max_e += 2;
                p.relic_flags &= static_cast<uint16_t>(~RRF_TEA_SET_RDY);
            }
            if ((p.relic_mask2 & RF2_FAKE_TEA_SET) && p.turn_num == 1 && p.fake_tea_set_ready) {
                eff_max_e += 1;
                p.fake_tea_set_ready = 0;
            }
            if ((p.relic_mask2 & RF2_VERY_HOT_COCOA) && p.turn_num == 1) eff_max_e += 4;
            if ((p.relic_mask2 & RF2_BOOMING_CONCH) && p.turn_num == 1 && (p.relic_flags & RRF_IS_ELITE_ROOM)) eff_max_e += 1;
            if ((p.relic_mask & RF_CANDELABRA) && p.turn_num == 2) eff_max_e += 2;
            if ((p.relic_mask & RF_CHANDELIER) && p.turn_num == 3) eff_max_e += 3;
            if ((p.relic_mask2 & RF2_PAELS_FLESH) && p.turn_num >= 3) eff_max_e += 1;
            if (p.relic_mask2 & RF2_BREAD) {
                if (p.turn_num == 1) eff_max_e -= 2;
                else eff_max_e += 1;
            }
            if ((p.relic_mask2 & RF2_PUMPKIN_CANDLE) && (p.relic_flags & RRF_PUMPKIN_LIT)) eff_max_e += 1;
            if ((p.relic_mask2 & RF2_SEAL_OF_GOLD) && (p.relic_flags & RRF_SEAL_HAS_GOLD)) {
                eff_max_e += 1;
                if (p.seal_gold_charges > 0) {
                    p.seal_gold_charges--;
                    if (s.seal_gold_spent < 255) s.seal_gold_spent++;
                    if (p.seal_gold_charges == 0) {
                        p.relic_flags &= static_cast<uint16_t>(~RRF_SEAL_HAS_GOLD);
                    }
                }
            }
            if ((p.relic_mask2 & RF2_PAELS_TEARS) && (p.relic_flags & RRF_PAELS_TEARS_RDY)) {
                eff_max_e += 2;
                p.relic_flags &= static_cast<uint16_t>(~RRF_PAELS_TEARS_RDY);
            }
        }
        if ((s.player.relic_mask & RF_ICE_CREAM) && s.player.turn_num > 1) {
            s.player.energy = static_cast<int8_t>(std::min<int32_t>(99, static_cast<int32_t>(s.player.energy) + std::max<int32_t>(0, eff_max_e)));
        } else {
            s.player.energy = static_cast<int8_t>(std::max<int32_t>(0, std::min<int32_t>(99, eff_max_e)));
        }
    }
    // BoundPhylactery (AfterEnergyResetLate): Turn 2+ Summon 1 BEFORE hand draw!
    if (s.player.turn_num > 1 && (s.player.necro_relic_mask & NRF_BOUND_PHYLACTERY)) {
        summon_osty(s, 1);
    }
    // Regent AfterEnergyReset powers: GenesisPower (+N Stars) & StarNextTurnPower (+N Stars, one-shot)
    {
        int16_t gen_s = s.player.powers.get(PowerId::GENESIS_POWER);
        if (gen_s > 0) {
            gain_stars(s, gen_s, 0);
            if (check_combat_end(s)) return;
        }
        int16_t snt_s = s.player.powers.get(PowerId::STAR_NEXT_TURN_POWER);
        if (snt_s > 0) {
            s.player.powers.set(PowerId::STAR_NEXT_TURN_POWER, 0);
            gain_stars(s, snt_s, 0);
            if (check_combat_end(s)) return;
        }
        // Rotate EmotionChip latch BEFORE Turn 2+ AfterEnergyReset hooks (LightningRod/Spinner) so Turn N damage arms Turn N+1!
        {
            const bool ec_prev = (s.player.defect_turn_flags & DTF_EMOTION_CHIP_RDY) != 0;
            s.player.defect_turn_flags = ec_prev ? DTF_EMOTION_CHIP_FIRE : DTF_NONE;
        }
        // Defect AfterEnergyReset powers: LightningRodPower (channel 1 Lightning, decrement) & SpinnerPower (channel Amount Glass)
        int16_t lrod = s.player.powers.get(PowerId::LIGHTNING_ROD_POWER);
        if (lrod > 0 && !s.done) {
            s.player.powers.set(PowerId::LIGHTNING_ROD_POWER, static_cast<int16_t>(lrod - 1));
            channel_orb(s, ORB_LIGHTNING);
            if (check_combat_end(s)) return;
        }
        int16_t spn = s.player.powers.get(PowerId::SPINNER_POWER);
        for (int k = 0; k < spn && !s.done; ++k) {
            channel_orb(s, ORB_GLASS);
            if (check_combat_end(s)) return;
        }
    }
    if (!pre_reset_done) {
        if (!skip_block_clear) {
            s.player.cards_played_turn = 0;
            s.player.manual_cards_played_turn = 0;
            s.player.attacks_played_turn = 0;
            s.player.skills_played_turn = 0;
            s.player.first_in_series_plays_turn = 0;
            s.player.block_cards_this_turn = 0;
        }
        s.player.attacks_started_turn = 0;
        s.player.shivs_played_turn = 0;
        s.player.osty_attacks_turn = 0;
        s.player.necro_turn_flags = 0;
        s.player.energy_spent_turn = 0;
        s.player.feral_zero_atks_turn = 0;
        s.player.status_drawn_turn = 0;
        s.player.defect_turn_flags &= static_cast<uint8_t>(~DTF_STATUS_DRAWN_TURN);
        s.player.non_initial_draws_turn = 0;
        s.player.discards_this_turn = 0;
        s.player.sly_triggered_turn = 0;
        s.player.bound_played_turn = 0;
        s.player.bound_cards_remaining = static_cast<uint8_t>(std::max<int16_t>(0, s.player.powers.get(PowerId::CHAINS_OF_BINDING_POWER)));
        s.player.tender_lost_turn = 0;
        s.player.exhausted_this_turn = 0;
        s.player.lost_hp_this_turn = 0;
        s.player.juggling_attacks = 0;
        s.player.kusarigama_ctr = 0;
        s.player.rainbow_mask_turn = 0;
        s.player.hp_lost_dmg_turn = 0;
        if (s.player.paels_legion_cd > 0) s.player.paels_legion_cd--;
        s.player.relic_flags &= static_cast<uint16_t>(~RRF_DEMON_TONGUE_USD);
        s.player.relic_flags2 &= static_cast<uint8_t>(~RRF2_MUSIC_BOX_USD);
    }

    // Reset per-turn enemy trackers & roll next moves in exact Encounter.Slots turn_order (skip move roll on Extra Turn!)
    if (!is_extra_turn) {
        int ord_idx[MAX_ENEMIES];
        int ord_cnt = 0;
        for (int i = 0; i < s.num_enemies; ++i) {
            s.enemies[i].hit_this_turn = 0;
            s.enemies[i].hp_lost_this_turn = 0;
            s.enemies[i].atk_hits_taken_turn = 0;
            s.enemies[i].flags2 &= static_cast<uint8_t>(~EF2_SPAWNED_THIS_TURN);
            if (s.enemies[i].alive || (s.enemies[i].flags & EF_REVIVING) || (s.enemies[i].flags2 & EF2_DEAD_SEGMENT)) {
                ord_idx[ord_cnt++] = i;
            }
        }
        std::stable_sort(ord_idx, ord_idx + ord_cnt, [&s](int a, int b) {
            return s.enemies[a].turn_order < s.enemies[b].turn_order;
        });
        for (int k = 0; k < ord_cnt; ++k) {
            int i = ord_idx[k];
            if (s.enemies[i].stunned) {
                s.enemies[i].intent_type = INTENT_UNKNOWN;
                s.enemies[i].intent_dmg = 0;
                s.enemies[i].intent_hits = 0;
            } else {
                enemy_roll_next_move(s, i, s.round_num == 1);
            }
        }
    } else if (s.num_players <= 1) {
        // In 2P, enemy per-round/per-extra-turn trackers are reset cleanly ONCE in begin_round_2p / end_round_2p!
        for (int i = 0; i < s.num_enemies; ++i) {
            s.enemies[i].hit_this_turn = 0;
            s.enemies[i].hp_lost_this_turn = 0;
            s.enemies[i].atk_hits_taken_turn = 0;
            s.enemies[i].atk_hits_taken_by_slot[0] = 0;
            s.enemies[i].atk_hits_taken_by_slot[1] = 0;
            s.enemies[i].flags2 &= static_cast<uint8_t>(~EF2_SPAWNED_THIS_TURN);
        }
    }

    // BeforeHandDraw triggers: Bolas, ThrummingHatchet & Bounce return to Hand if played last turn!
    auto pull_returning_cards = [&](auto& pile, bool allow_bounce) {
        for (int i = pile.count - 1; i >= 0; --i) {
            CardId cid = pile.cards[i].id;
            if ((cid == CardId::BOLAS || cid == CardId::THRUMMING_HATCHET) && pile.cards[i].misc > 0) {
                pile.cards[i].misc = 0;
                if (s.player.hand.count < MAX_HAND) {
                    CardInstance rc = pile.remove_at(i);
                    s.player.hand.push_back(rc);
                }
            } else if (allow_bounce && cid == CardId::BOUNCE && pile.cards[i].misc > 0 &&
                       pile.cards[i].misc == static_cast<int16_t>(s.player.turn_num - 1)) {
                pile.cards[i].misc = 0;
                CardInstance rc = pile.remove_at(i);
                if (s.player.hand.count < MAX_HAND) {
                    s.player.hand.push_back(rc);
                } else {
                    // CardPileCmd.Add(this, PileType.Hand): overflows into Discard when Hand is full!
                    s.player.discard.push_back(rc);
                }
            }
        }
    };
    pull_returning_cards(s.player.discard, true);
    pull_returning_cards(s.player.draw, true);
    pull_returning_cards(s.player.exhaust, true);
    for (int i = 0; i < s.player.hand.count; ++i) {
        CardId cid = s.player.hand.cards[i].id;
        if (cid == CardId::BOLAS || cid == CardId::THRUMMING_HATCHET || cid == CardId::BOUNCE)
            s.player.hand.cards[i].misc = 0;
    }
    for (int i = 0; i < s.player.exhaust.count; ++i) {
        CardId cid = s.player.exhaust.cards[i].id;
        if (cid == CardId::BOLAS || cid == CardId::THRUMMING_HATCHET)
            s.player.exhaust.cards[i].misc = 0;
    }
    // Fool BeforeHandDraw relics & powers: Ocarina (T1), BizarreLamp (T1), EnnuiPower (Sadness), MythicFormPower (Tarots)
    if (s.player.turn_num == 1 && (s.player.fool_relic_mask & FRF_OCARINA)) {
        CardId mid = kFoolMelodyCards[s.combat_rng.next_int(kNumFoolMelody)];
        CardInstance mc = make_generated_card(s, mid, /*free_this_turn=*/false);
        if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(mc);
        else if (s.player.discard.count < MAX_PILE) s.player.discard.push_back(mc);
    }
    if (s.player.turn_num == 1 && (s.player.fool_relic_mask & FRF_BIZARRE_LAMP)) {
        generate_joy_into_hand(s, 1);
        generate_sadness_into_hand(s, 1);
    }
    if (s.player.ennui_sadness_amt > 0) {
        generate_sadness_into_hand(s, static_cast<int>(s.player.ennui_sadness_amt));
        if (check_combat_end(s)) return;
    }
    {
        int16_t mf = s.player.powers.get(PowerId::MYTHIC_FORM_POWER);
        for (int k = 0; k < mf && !s.done; ++k) {
            CardId tid = kAllTarotCards[s.card_select_rng.next_int(kNumTarotCards)];
            CardInstance tc = make_generated_card(s, tid, /*free_this_turn=*/false);
            if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(tc);
            else if (s.player.discard.count < MAX_PILE) s.player.discard.push_back(tc);
        }
    }
    // Necrobinder BeforeHandDraw relics & powers: FuneraryMask (T1 -> 3 Souls into draw; preserve T1 Innate ordering!), CallOfTheVoid, SentryMode
    if (s.player.turn_num == 1 && (s.player.necro_relic_mask & NRF_FUNERARY_MASK)) {
        generate_souls_into_draw(s, 3, false);
        std::stable_partition(s.player.draw.cards, s.player.draw.cards + s.player.draw.count,
                              [](const CardInstance& c) { return (c.flags & CF_INNATE) != 0; });
    }
    {
        int16_t cotv = s.player.powers.get(PowerId::CALL_OF_THE_VOID_POWER);
        for (int k = 0; k < cotv && !s.done; ++k) {
            CardId gid = roll_char_generatable_card(s);
            CardInstance gc = make_generated_card(s, gid, /*free_this_turn=*/false);
            gc.flags |= CF_ETHEREAL;
            if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(gc);
            else if (s.player.discard.count < MAX_PILE) s.player.discard.push_back(gc);
        }
        int16_t smode = s.player.powers.get(PowerId::SENTRY_MODE_POWER);
        for (int k = 0; k < smode && !s.done; ++k) {
            CardInstance sg = make_generated_card(s, CardId::SWEEPING_GAZE, /*free_this_turn=*/false);
            if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(sg);
            else if (s.player.discard.count < MAX_PILE) s.player.discard.push_back(sg);
        }
    }
    // BeforeHandDraw: NinjaScroll (Turn 1 -> 3 Shivs), InfiniteBlades (-> N Shivs), Nightmare (all instanced slots)
    // (Note: TwistedFunnel ran in BeforeSideTurnStart; ShadowStepPower & NoxiousFumesPower run in AfterSideTurnStart!)
    if (s.player.turn_num == 1 && (s.player.silent_relic_mask & SRF_NINJA_SCROLL)) {
        create_shivs_in_hand(s, 3);
    }
    {
        int16_t ib = s.player.powers.get(PowerId::INFINITE_BLADES_POWER);
        if (ib > 0) create_shivs_in_hand(s, ib);
    }
    if (s.player.nightmare_count > 0) {
        NightmareSlot saved[MAX_NIGHTMARE_SLOTS];
        const int n_slots = std::min<int>(s.player.nightmare_count, MAX_NIGHTMARE_SLOTS);
        for (int i = 0; i < n_slots; ++i) saved[i] = s.player.nightmare_slots[i];
        s.player.nightmare_count = 0;
        s.player.powers.set(PowerId::NIGHTMARE_POWER, 0);
        for (int i = 0; i < n_slots; ++i) {
            if (saved[i].card.id == CardId::NONE || saved[i].copies == 0) continue;
            for (int k = 0; k < saved[i].copies; ++k) {
                CardInstance copy = saved[i].card;
                copy.sort_key = s.next_sort_key++;
                copy.deck_slot = 0xFF;
                if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(copy);
                else if (s.player.discard.count < MAX_PILE) s.player.discard.push_back(copy);
                on_card_generated_by_player(s, 0);
            }
        }
    }
    // Regent BeforeHandDraw power: SpectrumShiftPower (generate Amount distinct Colorless cards into Hand)
    {
        int16_t sp_sh = s.player.powers.get(PowerId::SPECTRUM_SHIFT_POWER);
        if (sp_sh > 0 && !s.done) {
            CardId col_ids[16];
            int n_gen = pick_distinct_colorless_cards(s, std::min<int>(16, static_cast<int>(sp_sh)), col_ids);
            for (int k = 0; k < n_gen && !s.done; ++k) {
                CardInstance gc = make_generated_card(s, col_ids[k], /*free_this_turn=*/false, /*trigger_gen_hook=*/false);
                if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(gc);
                else if (s.player.discard.count < MAX_PILE) s.player.discard.push_back(gc);
                on_card_generated_by_player(s, 0);
                if (check_combat_end(s)) return;
            }
        }
    }
    // Defect BeforeHandDraw power: CreativeAiPower (generate Amount random class Powers into Hand)
    {
        int16_t cai = s.player.powers.get(PowerId::CREATIVE_AI_POWER);
        if (cai > 0 && !s.done) {
            const CardId* ppool = nullptr;
            int ppool_n = 0;
            char_power_pool(s, ppool, ppool_n);
            for (int k = 0; k < cai && !s.done; ++k) {
                CardId pid = ppool[s.combat_rng.next_int(ppool_n)];
                CardInstance pc = make_generated_card(s, pid, /*free_this_turn=*/false, /*trigger_gen_hook=*/false);
                if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(pc);
                else if (s.player.discard.count < MAX_PILE) s.player.discard.push_back(pc);
                on_card_generated_by_player(s, 0);
                if (check_combat_end(s)) return;
            }
        }
    }
    int16_t hello = s.player.powers.get(PowerId::HELLO_WORLD_POWER);
    if (hello > 0) {
        const CardId* cpool = nullptr;
        int cpool_n = 0;
        char_common_pool(s, cpool, cpool_n);
        CardId hw_picked[8] = {};
        int n_hw = 0;
        for (int k = 0; k < hello; ++k) {
            CardId gen_id = cpool[s.combat_rng.next_int(cpool_n)];
            for (int t = 0; t < 12; ++t) {
                bool dup = false;
                for (int j = 0; j < n_hw; ++j) if (hw_picked[j] == gen_id) { dup = true; break; }
                if (!dup) break;
                gen_id = cpool[s.combat_rng.next_int(cpool_n)];
            }
            if (n_hw < 8) hw_picked[n_hw++] = gen_id;
            CardInstance gen = make_generated_card(s, gen_id, /*free_this_turn=*/false);
            if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(gen);
            else s.player.discard.push_back(gen);
        }
    }

    // Draw starting hand (5 + DrawCardsNextTurn + ClarityPower + ToolsOfTheTrade + Draw Relics - MindRotPower!)
    int16_t dcnt = 0;
    if (pre_reset_done) {
        dcnt = s.player.pending_draw_next_turn_snap;
        s.player.pending_draw_next_turn_snap = 0;
    } else {
        dcnt = s.player.powers.get(PowerId::DRAW_CARDS_NEXT_TURN_POWER);
        if (dcnt > 0) s.player.powers.set(PowerId::DRAW_CARDS_NEXT_TURN_POWER, 0);
    }
    int16_t clar_d = s.player.powers.get(PowerId::CLARITY_POWER);
    if (clar_d > 0) {
        s.player.powers.set(PowerId::CLARITY_POWER, static_cast<int16_t>(clar_d - 1));
        dcnt = static_cast<int16_t>(dcnt + 1);
    }
    int16_t tot_draw = s.player.powers.get(PowerId::TOOLS_OF_THE_TRADE_POWER);
    int16_t ennui_draw = s.player.powers.get(PowerId::ENNUI_POWER);
    int16_t demesne_draw = s.player.powers.get(PowerId::DEMESNE_POWER);
    int16_t tyranny_draw = s.player.powers.get(PowerId::TYRANNY_POWER);
    int16_t ml_draw = s.player.powers.get(PowerId::MACHINE_LEARNING_POWER);
    int draw_n = std::max<int>(0, 5 + static_cast<int>(dcnt) + static_cast<int>(tot_draw) + static_cast<int>(ennui_draw) + static_cast<int>(demesne_draw) + static_cast<int>(tyranny_draw) + static_cast<int>(ml_draw) - static_cast<int>(s.player.powers.get(PowerId::MIND_ROT_POWER)));
    if ((s.player.silent_relic_mask & SRF_RING_OF_THE_SNAKE) && s.player.turn_num == 1) draw_n += 2;
    if ((s.player.silent_relic_mask & SRF_RING_OF_THE_DRAKE) && s.player.turn_num <= 3) draw_n += 2;
    if ((s.player.relic_mask | s.player.relic_mask2) != 0) {
        auto& p = s.player;
        if ((p.relic_mask & RF_POCKETWATCH) && p.pocketwatch_ready) {
            draw_n += 3;
            p.pocketwatch_ready = 0;
        }
        if ((p.relic_mask & RF_BAG_OF_PREPARATION) && p.turn_num == 1) draw_n += 2;
        if ((p.relic_mask2 & RF2_BOOMING_CONCH) && p.turn_num == 1 && (p.relic_flags & RRF_IS_ELITE_ROOM)) draw_n += 2;
        if (p.relic_mask2 & RF2_SNECKO_EYE) draw_n += 2;
        if (p.relic_mask2 & RF2_PAELS_BLOOD) draw_n += 1;
        if (p.relic_mask2 & RF2_FIDDLE) draw_n += 2;
        if (p.relic_mask & RF_PENDULUM) {
            p.pendulum_ctr = static_cast<uint8_t>((p.pendulum_ctr + 1) % 3);
            if (p.pendulum_ctr == 0) draw_n += 1;
        }
        if ((p.relic_mask2 & RF2_BIG_MUSHROOM) && p.turn_num == 1) {
            draw_n = std::max<int>(0, draw_n - 2);
        }
        if (p.relic_mask2 & RF2_POLLINOUS_CORE) {
            p.pollinous_core_ctr = static_cast<uint8_t>((p.pollinous_core_ctr + 1) % 4);
            if (p.pollinous_core_ctr == 0) draw_n += 2;
        }
    }
    // GhostSeed (sts2.dll GhostSeed.CanAffect): Basic Strikes and Defends gain Ethereal for combat!
    if (s.player.turn_num == 1 && (s.player.relic_mask2 & RF2_GHOST_SEED)) {
        auto apply_ghost_seed = [](auto& pile) {
            for (int i = 0; i < pile.count; ++i) {
                const CardId cid = pile.cards[i].id;
                if (cid == CardId::STRIKE_IRONCLAD || cid == CardId::DEFEND_IRONCLAD ||
                    cid == CardId::STRIKE_SILENT || cid == CardId::DEFEND_SILENT ||
                    cid == CardId::STRIKE_FOOL || cid == CardId::DEFEND_FOOL ||
                    cid == CardId::STRIKE_NECROBINDER || cid == CardId::DEFEND_NECROBINDER ||
                    cid == CardId::STRIKE_REGENT || cid == CardId::DEFEND_REGENT) {
                    pile.cards[i].flags |= CF_ETHEREAL;
                }
            }
        };
        apply_ghost_seed(s.player.draw);
        apply_ghost_seed(s.player.hand);
        apply_ghost_seed(s.player.discard);
    }

    // PetrifiedToad (Turn 1): procure a Potion-Shaped Rock if potions_enabled, no Sozu, and empty slot available!
    if (s.player.turn_num == 1 && (s.player.relic_mask2 & RF2_PETRIFIED_TOAD) &&
        !(s.player.relic_mask2 & RF2_SOZU) && s.potions_enabled) {
        const uint8_t lim = std::min<uint8_t>(s.player.potion_slots, MAX_POTIONS);
        for (uint8_t sl = 0; sl < lim; ++sl) {
            if (s.player.potions[sl] == PotionId::NONE) {
                s.player.potions[sl] = PotionId::POTION_SHAPED_ROCK;
                s.player.potion_costs[sl] = 0.0f; // Procured in combat -> zero opportunity cost!
                sync_potions_held_and_belt_buckle(s, true);
                break;
            }
        }
    }

    // Imbued (Turn 1 before hand draw): sort Imbued cards to bottom of draw pile (CombatManager.cs!)
    // Also check Turn 1 Innate count (draws max(draw_n, innate_count)!) and RadiantPearl (BeforeHandDraw)!
    if (s.player.turn_num == 1) {
        if ((s.player.relic_mask2 & RF2_RADIANT_PEARL) && s.player.hand.count < MAX_HAND) {
            CardInstance lum{};
            lum.id = CardId::LUMINESCE;
            lum.sort_key = s.next_sort_key++;
            lum.cost_override = -1;
            lum.flags = CF_EXHAUST | CF_RETAIN;
            s.player.hand.push_back(lum);
            on_card_generated_by_player(s, 0);
            if (check_combat_end(s)) return;
        }
        bool any_imbued_draw = false;
        int innate_cnt = 0;
        for (int i = 0; i < s.player.draw.count; ++i) {
            const CardInstance& dc = s.player.draw.cards[i];
            if (dc.enchant_id == static_cast<uint8_t>(EnchantId::IMBUED)) any_imbued_draw = true;
            const CardMeta dcm = get_card_meta(dc.id);
            if ((dc.flags & CF_INNATE) || (dcm.meta_flags & CMF_INNATE) ||
                ((dc.flags & CF_UPGRADED) && (dcm.meta_flags & CMF_UPG_INNATE))) {
                innate_cnt++;
            }
        }
        if (innate_cnt > draw_n) draw_n = std::min<int>(MAX_HAND, innate_cnt);
        if (any_imbued_draw) {
            std::stable_partition(s.player.draw.cards, s.player.draw.cards + s.player.draw.count,
                [](const CardInstance& c) { return c.enchant_id != static_cast<uint8_t>(EnchantId::IMBUED); });
        }
    }

    s.turn_start_extra_turn = is_extra_turn ? 1 : 0;
    s.turn_start_hc_prev_atk = hc_prev_atk;
    s.turn_start_tot_draw = static_cast<uint8_t>(std::min<int16_t>(255, std::max<int16_t>(0, tot_draw)));
    s.turn_start_draw_n = static_cast<uint8_t>(std::clamp(draw_n, 0, 255));

    // ForegoneConclusionPower (BeforeHandDraw): exact sts2.dll CardPileCmd.ShuffleIfNecessary only shuffles when draw.count == 0!
    {
        int16_t fc_amt = s.player.powers.get(PowerId::FOREGONE_CONCLUSION_POWER);
        if (fc_amt > 0 && !s.done) {
            s.player.powers.set(PowerId::FOREGONE_CONCLUSION_POWER, 0);
            if (s.player.draw.count == 0 && s.player.discard.count > 0) {
                shuffle_discard_into_draw(s);
                if (check_combat_end(s)) return;
            }
            const int dcnt = static_cast<int>(s.player.draw.count);
            const int need = std::min<int>(static_cast<int>(fc_amt), dcnt);
            if (need > 0) {
                if (need >= dcnt) {
                    while (s.player.draw.count > 0) {
                        CardInstance fc_c = s.player.draw.pop_front();
                        if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(fc_c);
                        else if (s.player.discard.count < MAX_PILE) s.player.discard.push_back(fc_c);
                    }
                } else {
                    uint8_t idx[MAX_PILE];
                    for (int i = 0; i < dcnt; ++i) idx[i] = static_cast<uint8_t>(i);
                    std::sort(idx, idx + dcnt, [&](uint8_t a, uint8_t b) {
                        return canonical_draw_card_less(s.player.draw.cards[a], s.player.draw.cards[b]);
                    });
                    s.choice = ChoiceState{};
                    s.choice.mode = CHOICE_FOREGONE_CONCLUSION;
                    s.choice.pending_draw = static_cast<uint8_t>(need);
                    uint8_t lim = static_cast<uint8_t>(std::min<int>(MAX_CHOICE_CANDS, dcnt));
                    for (uint8_t k = 0; k < lim; ++k) s.choice.candidates[k] = idx[k];
                    s.choice.num_candidates = lim;
                    s.turn_start_stage = TS_FOREGONE_CONCLUSION;
                    return;
                }
            }
        }
    }

    s.turn_start_stage = TS_FOREGONE_CONCLUSION;
    advance_player_turn_start(s);
}

inline void advance_player_turn_start(CombatState& s) noexcept {
    while (s.turn_start_stage != TS_NONE && !s.done && s.choice.mode == CHOICE_NONE && !s.player.is_downed && s.player.hp > 0) {
        auto& p = s.player;
        const uint8_t stage = s.turn_start_stage;
        switch (stage) {
            case TS_FOREGONE_CONCLUSION: {
                s.turn_start_stage = TS_TOOLBOX;
                draw_cards(s, static_cast<int>(s.turn_start_draw_n), /*from_hand_draw=*/true, 0);
                if (check_combat_end(s) || p.is_downed || p.hp <= 0) { s.turn_start_stage = TS_NONE; return; }
                // Turn-1 damage relics (RoyalPoison / FestivePopper) run AFTER opening hand draw!
                if (p.turn_num == 1) {
                    if (p.relic_mask2 & RF2_ROYAL_POISON) {
                        deal_damage_to_player(s, 4, /*unblockable=*/true, /*is_powered_attack=*/false);
                        if (check_combat_end(s) || p.is_downed || p.hp <= 0) { s.turn_start_stage = TS_NONE; return; }
                    }
                    if (p.relic_mask & RF_FESTIVE_POPPER) {
                        deal_aoe_non_attack_damage(s, 9);
                        if (check_combat_end(s) || p.is_downed || p.hp <= 0) { s.turn_start_stage = TS_NONE; return; }
                    }
                }
                // AfterHandDraw / AfterPlayerTurnStart relics
                if (((p.relic_mask | p.relic_mask2) != 0 || p.event_relic_mask != 0) && !s.done) {
                    if (((p.relic_mask2 & RF2_BELLOWS) || (p.event_relic_mask & ERF_BONE_TEA_ACTIVE)) && p.turn_num == 1) {
                        for (int i = 0; i < p.hand.count; ++i) {
                            upgrade_card_in_place(p.hand.cards[i]);
                        }
                    }
                    if (p.event_relic_mask & ERF_MR_STRUGGLES) {
                        int32_t sdmg = static_cast<int32_t>(p.turn_num);
                        deal_aoe_non_attack_damage(s, sdmg);
                        if (check_combat_end(s)) { s.turn_start_stage = TS_NONE; return; }
                    }
                    if ((p.relic_mask2 & RF2_VEXING_PUZZLEBOX) && p.turn_num == 1 && p.hand.count < MAX_HAND) {
                        CardId gen_id = roll_char_generatable_card(s);
                        p.hand.push_back(make_generated_card(s, gen_id, /*free_this_turn=*/true));
                        if (check_combat_end(s)) { s.turn_start_stage = TS_NONE; return; }
                    }
                    if ((p.relic_mask2 & RF2_CHOICES_PARADOX) && p.turn_num == 1 && p.hand.count < MAX_HAND) {
                        CardId gen_id = roll_char_generatable_card(s);
                        CardInstance gen = make_generated_card(s, gen_id, /*free_this_turn=*/false);
                        gen.flags |= CF_RETAIN;
                        p.hand.push_back(gen);
                        if (check_combat_end(s)) { s.turn_start_stage = TS_NONE; return; }
                    }
                }
                break;
            }
            case TS_TOOLBOX: {
                s.turn_start_stage = TS_GAMBLING_CHIP;
                if ((p.relic_mask2 & RF2_TOOLBOX) && p.turn_num == 1) {
                    s.choice = ChoiceState{};
                    s.choice.mode = CHOICE_DISCOVER_CARD;
                    s.choice.pending_draw = 1; // 1 = normal cost (Toolbox)
                    s.choice.pending_exhaust = ((p.relic_mask2 & RF2_BELLOWS) || (p.event_relic_mask & ERF_BONE_TEA_ACTIVE)) ? 1 : 0;
                    CardId tb_pool[kNumColorlessGeneratable + 12];
                    int tb_n = fill_colorless_generatable_pool(s, tb_pool);
                    pick_3_distinct_discover_cards(s, tb_pool, tb_n, s.choice.discover_ids);
                    s.choice.num_candidates = 3;
                    for (uint8_t k = 0; k < 3; ++k) s.choice.candidates[k] = k;
                    return;
                }
                break;
            }
            case TS_GAMBLING_CHIP: {
                s.turn_start_stage = TS_TOASTY_MITTENS;
                if ((p.relic_mask2 & RF2_GAMBLING_CHIP) && p.turn_num == 1 && p.hand.count > 0) {
                    s.choice = ChoiceState{};
                    s.choice.mode = CHOICE_GAMBLERS_BREW;
                    s.choice.pending_draw = 0;
                    s.choice.pending_curse_rank = p.discard.count;
                    const uint8_t lim = std::min<uint8_t>(p.hand.count, MAX_HAND);
                    for (uint8_t k = 0; k < lim; ++k) s.choice.candidates[k] = k;
                    s.choice.candidates[lim] = 0xFF;
                    s.choice.num_candidates = static_cast<uint8_t>(lim + 1);
                    return;
                }
                break;
            }
            case TS_TOASTY_MITTENS: {
                s.turn_start_stage = TS_TOOLS_OF_TRADE;
                if (p.relic_mask2 & RF2_TOASTY_MITTENS) {
                    if (p.hand.count > 0) {
                        s.choice = ChoiceState{};
                        s.choice.mode = CHOICE_EXHAUST_HAND;
                        s.choice.pending_draw = 0;
                        s.choice.pending_str = 1;
                        s.choice.pending_card = CardInstance{};
                        s.choice.num_candidates = static_cast<uint8_t>(std::min<int>(MAX_HAND, p.hand.count));
                        for (uint8_t k = 0; k < s.choice.num_candidates; ++k) s.choice.candidates[k] = k;
                        return;
                    }
                    apply_power_ex(s, p.powers, PowerId::STRENGTH_POWER, 1, true);
                }
                break;
            }
            case TS_TOOLS_OF_TRADE: {
                s.turn_start_stage = (p.powers.get(PowerId::TYRANNY_POWER) > 0) ? TS_TYRANNY : TS_AFTER_SIDE_START;
                // Remaining AfterPlayerTurnStart relics (Crossbow, MercuryHourglass, Brimstone, SparklingRouge)
                if (p.relic_mask2 & RF2_CROSSBOW) {
                    const CardId* apool = nullptr;
                    int apool_n = 0;
                    char_attack_pool(s, apool, apool_n);
                    CardId gen_id = apool[s.combat_rng.next_int(apool_n)];
                    CardInstance gen = make_generated_card(s, gen_id, /*free_this_turn=*/true);
                    if (p.hand.count < MAX_HAND) p.hand.push_back(gen);
                    else p.discard.push_back(gen);
                }
                if (p.relic_mask & RF_MERCURY_HOURGLASS) {
                    deal_aoe_non_attack_damage(s, 3);
                    if (check_combat_end(s)) { s.turn_start_stage = TS_NONE; return; }
                }
                if (p.relic_mask & RF_BRIMSTONE) {
                    apply_power_ex(s, p.powers, PowerId::STRENGTH_POWER, 2, true);
                    for (int i = 0; i < s.num_enemies; ++i) {
                        if (s.enemies[i].alive) apply_power(s.enemies[i].powers, PowerId::STRENGTH_POWER, 1);
                    }
                }
                if ((p.relic_mask & RF_SPARKLING_ROUGE) && p.turn_num == 3) {
                    apply_power_ex(s, p.powers, PowerId::STRENGTH_POWER, 1, true);
                    apply_power_ex(s, p.powers, PowerId::DEXTERITY_POWER, 1, true);
                }
                // SummonNextTurnPower (AfterPlayerTurnStart): summon Osty and clear!
                {
                    int16_t snt = p.powers.get(PowerId::SUMMON_NEXT_TURN_POWER);
                    if (snt > 0) {
                        p.powers.set(PowerId::SUMMON_NEXT_TURN_POWER, 0);
                        summon_osty(s, snt);
                    }
                }
                // EcstasyPower (AfterPlayerTurnStart): transform up to Amount random Sadness in Hand into Joy!
                {
                    int16_t ecst = p.powers.get(PowerId::ECSTASY_POWER);
                    if (ecst > 0 && p.hand.count > 0) {
                        int sad_idx[MAX_HAND];
                        int n_sad = 0;
                        for (int i = 0; i < p.hand.count; ++i) {
                            if (p.hand.cards[i].id == CardId::SADNESS) sad_idx[n_sad++] = i;
                        }
                        if (n_sad > 1) s.card_select_rng.unstable_shuffle(sad_idx, n_sad);
                        int take = std::min<int>(static_cast<int>(ecst), n_sad);
                        for (int k = 0; k < take; ++k) {
                            p.hand.cards[sad_idx[k]] = make_generated_card(s, CardId::JOY, /*free_this_turn=*/false);
                        }
                    }
                }
                // Defect AfterPlayerTurnStart: LoopPower (front orb passive Amt times, hooks=false) & EmotionChip (all orbs passive, hooks=true)
                {
                    int16_t lp = p.powers.get(PowerId::LOOP_POWER);
                    for (int k = 0; k < lp && p.orb_count > 0 && !s.done; ++k) {
                        trigger_orb_passive(s, 0, -1, /*affected_by_hooks=*/false);
                        if (check_combat_end(s)) { s.turn_start_stage = TS_NONE; return; }
                    }
                    if ((p.defect_relic_mask & DRF_EMOTION_CHIP) && (p.defect_turn_flags & DTF_EMOTION_CHIP_FIRE)) {
                        p.defect_turn_flags &= static_cast<uint8_t>(~DTF_EMOTION_CHIP_FIRE);
                        if (p.turn_num > 1 && p.orb_count > 0 && !s.done) {
                            const int n_o = std::min<int>(p.orb_count, MAX_ORBS);
                            for (int oi = 0; oi < n_o && oi < p.orb_count && !s.done; ++oi) {
                                trigger_orb_passive(s, oi, -1, /*affected_by_hooks=*/true);
                                if (check_combat_end(s)) { s.turn_start_stage = TS_NONE; return; }
                            }
                        }
                    }
                }
                // P1-7 FIX: HibernatePower decrements in AfterPlayerTurnStart AFTER LoopPower / EmotionChip Frost passives!
                {
                    int16_t hib = p.powers.get(PowerId::HIBERNATE_POWER);
                    if (hib > 0) p.powers.set(PowerId::HIBERNATE_POWER, static_cast<int16_t>(hib - 1));
                }
                // ToolsOfTheTradePower (AfterPlayerTurnStart): discard `tot_draw` cards from hand!
                if (s.turn_start_tot_draw > 0 && !s.done && p.hand.count > 0) {
                    int need = std::min<int>(static_cast<int>(s.turn_start_tot_draw), static_cast<int>(p.hand.count));
                    if (need >= p.hand.count) {
                        CardInstance snap[MAX_HAND];
                        int n_snap = p.hand.count;
                        for (int i = 0; i < n_snap; ++i) snap[i] = p.hand.cards[i];
                        p.hand.clear();
                        discard_cards_batch(s, snap, n_snap, 0, 0);
                        if (check_combat_end(s)) { s.turn_start_stage = TS_NONE; return; }
                    } else {
                        s.choice = ChoiceState{};
                        s.choice.mode = CHOICE_DISCARD_HAND;
                        s.choice.pending_draw = static_cast<uint8_t>(need);
                        s.choice.pending_str = 0;
                        s.choice.pending_curse_rank = p.discard.count;
                        s.choice.pending_card = CardInstance{};
                        const uint8_t lim = std::min<uint8_t>(p.hand.count, MAX_HAND);
                        for (uint8_t k = 0; k < lim; ++k) s.choice.candidates[k] = k;
                        s.choice.num_candidates = lim;
                        return;
                    }
                }
                break;
            }
            case TS_TYRANNY: {
                s.turn_start_stage = TS_AFTER_SIDE_START;
                // TyrannyPower (AfterPlayerTurnStart): exhaust Amount cards from Hand!
                int16_t tyr = p.powers.get(PowerId::TYRANNY_POWER);
                if (tyr > 0 && !s.done && p.hand.count > 0) {
                    int need = std::min<int>(static_cast<int>(tyr), static_cast<int>(p.hand.count));
                    if (need >= p.hand.count) {
                        CardInstance snap[MAX_HAND];
                        int n_snap = p.hand.count;
                        for (int i = 0; i < n_snap; ++i) snap[i] = p.hand.cards[i];
                        p.hand.clear();
                        for (int i = 0; i < n_snap && !s.done; ++i) {
                            exhaust_card(s, snap[i], false, 0);
                        }
                        if (check_combat_end(s)) { s.turn_start_stage = TS_NONE; return; }
                    } else {
                        s.choice = ChoiceState{};
                        s.choice.mode = CHOICE_EXHAUST_HAND;
                        s.choice.pending_draw = 0;
                        s.choice.pending_str = 0;
                        s.choice.pending_curse_rank = static_cast<uint8_t>(need); // Remaining Tyranny exhausts
                        const uint8_t init_elig = std::min<uint8_t>(p.hand.count, MAX_HAND);
                        s.choice.pending_eff_paid = static_cast<int8_t>(init_elig); // Snapshot prefix (DarkEmbrace-safe!)
                        s.choice.pending_card = CardInstance{};
                        for (uint8_t k = 0; k < init_elig; ++k) s.choice.candidates[k] = k;
                        s.choice.num_candidates = init_elig;
                        return;
                    }
                }
                break;
            }
            case TS_AFTER_SIDE_START: {
                s.turn_start_stage = TS_AUTO_PREPLAY;
                // Exact CombatEngine.cs AfterSideTurnStart: runs strictly AFTER Hand Draw & ToolsOfTheTrade!
                // 1. BlurPower tick-down, ReflectPower direct decrement, & ConductorsBatonPower removal (AfterSideTurnStart!)
                {
                    int16_t bp = p.powers.get(PowerId::BLUR_POWER);
                    if (bp > 0) p.powers.set(PowerId::BLUR_POWER, static_cast<int16_t>(bp - 1));
                    int16_t refl = p.powers.get(PowerId::REFLECT_POWER);
                    if (refl > 0) p.powers.set(PowerId::REFLECT_POWER, static_cast<int16_t>(refl - 1));
                }
                p.powers.set(PowerId::CONDUCTORS_BATON_POWER, 0);
                // Regent AfterSideTurnStart relics & powers: DivineDestiny (T1 +7 Stars), FencingManual (T1 Forge 10),
                // OrangeDough (T1 -> 2 distinct Colorless), FurnacePower (Forge Amount)
                if (p.turn_num == 1 && (p.regent_relic_mask & RGF_DIVINE_DESTINY)) {
                    gain_stars(s, 7, 0);
                    if (check_combat_end(s)) { s.turn_start_stage = TS_NONE; return; }
                }
                if (p.turn_num == 1 && (p.regent_relic_mask & RGF_FENCING_MANUAL)) {
                    forge_sovereign_blade(s, 10, 0);
                    if (check_combat_end(s)) { s.turn_start_stage = TS_NONE; return; }
                }
                if (p.turn_num == 1 && (p.regent_relic_mask & RGF_ORANGE_DOUGH)) {
                    CardId od_ids[2];
                    int n_od = pick_distinct_colorless_cards(s, 2, od_ids);
                    for (int k = 0; k < n_od && !s.done; ++k) {
                        CardInstance oc = make_generated_card(s, od_ids[k], /*free_this_turn=*/false);
                        if (p.hand.count < MAX_HAND) p.hand.push_back(oc);
                        else if (p.discard.count < MAX_PILE) p.discard.push_back(oc);
                        if (check_combat_end(s)) { s.turn_start_stage = TS_NONE; return; }
                    }
                }
                {
                    int16_t furn = p.powers.get(PowerId::FURNACE_POWER);
                    if (furn > 0 && !s.done) {
                        forge_sovereign_blade(s, furn, 0);
                        if (check_combat_end(s)) { s.turn_start_stage = TS_NONE; return; }
                    }
                }
                // Defect AfterSideTurnStart relics & powers: InfusedCore (T1 3 Lightning), RunicCapacitor (T1 +3 slots),
                // SymbioticVirus (T1 1 Dark), BiasedCognitionPower (-Focus), CoolantPower (Block per distinct orb type)
                if (p.turn_num == 1 && (p.defect_relic_mask & DRF_INFUSED_CORE)) {
                    for (int k = 0; k < 3 && !s.done; ++k) {
                        channel_orb(s, ORB_LIGHTNING);
                        if (check_combat_end(s)) { s.turn_start_stage = TS_NONE; return; }
                    }
                }
                if (p.turn_num == 1 && (p.defect_relic_mask & DRF_RUNIC_CAPACITOR)) {
                    add_orb_slots(s, 3);
                }
                if (p.turn_num == 1 && (p.defect_relic_mask & DRF_SYMBIOTIC_VIRUS)) {
                    channel_orb(s, ORB_DARK);
                    if (check_combat_end(s)) { s.turn_start_stage = TS_NONE; return; }
                }
                {
                    int16_t bc = p.powers.get(PowerId::BIASED_COGNITION_POWER);
                    if (bc > 0 && !s.done) {
                        apply_power_ex(s, p.powers, PowerId::FOCUS_POWER, static_cast<int16_t>(-bc), false);
                    }
                    int16_t cool = p.powers.get(PowerId::COOLANT_POWER);
                    if (cool > 0 && !s.done) {
                        int32_t dist = count_distinct_orb_types(p);
                        if (dist > 0) {
                            gain_player_block(s, static_cast<int32_t>(cool) * dist, false);
                            if (check_combat_end(s)) { s.turn_start_stage = TS_NONE; return; }
                        }
                    }
                }
                // Necrobinder AfterSideTurnStart: PhylacteryUnbound (+2 Summon EVERY turn incl. T1), BigHat (T1 -> 2 distinct Ethereal cards),
                // CountdownPower (Doom to random enemy), NeurosurgePower (self Doom!)
                if (p.necro_relic_mask & NRF_PHYLACTERY_UNBOUND) {
                    summon_osty(s, 2);
                }
                if (p.turn_num == 1 && (p.necro_relic_mask & NRF_BIG_HAT)) {
                    CardId eth_pool[kNumNecroEthereal];
                    for (int k = 0; k < kNumNecroEthereal; ++k) eth_pool[k] = kNecroEtherealCards[k];
                    for (int k = 0; k < 2; ++k) {
                        int pick = k + s.combat_rng.next_int(kNumNecroEthereal - k);
                        std::swap(eth_pool[k], eth_pool[pick]);
                        CardInstance ec = make_generated_card(s, eth_pool[k], /*free_this_turn=*/false);
                        if (p.hand.count < MAX_HAND) p.hand.push_back(ec);
                        else if (p.discard.count < MAX_PILE) p.discard.push_back(ec);
                    }
                }
                {
                    int16_t cd = p.powers.get(PowerId::COUNTDOWN_POWER);
                    if (cd > 0 && !s.done) {
                        int rt = pick_random_alive_enemy(s);
                        if (rt >= 0) apply_power_ex(s, s.enemies[rt].powers, PowerId::DOOM_POWER, cd, true);
                        if (check_combat_end(s)) { s.turn_start_stage = TS_NONE; return; }
                    }
                    int16_t ns = p.powers.get(PowerId::NEUROSURGE_POWER);
                    if (ns > 0 && !s.done) {
                        apply_power_ex(s, p.powers, PowerId::DOOM_POWER, ns, true);
                        if (check_combat_end(s)) { s.turn_start_stage = TS_NONE; return; }
                    }
                }
                if ((p.fool_relic_mask & FRF_EXERCISE_MAT) && p.turn_num == 1) {
                    apply_power_ex(s, p.powers, PowerId::STRETCH_POWER, 6, true);
                }
                {
                    int16_t arch = p.powers.get(PowerId::ARCHERY_POWER);
                    if (arch > 0) apply_power_ex(s, p.powers, PowerId::AIM_POWER, arch, true);
                    int16_t hroots = p.powers.get(PowerId::HIDDEN_ROOTS_POWER);
                    if (hroots > 0) apply_power_ex(s, p.powers, PowerId::STRETCH_POWER, hroots, true);
                }
                if ((p.relic_mask2 & RF2_DIAMOND_DIADEM) && p.turn_num == 1) {
                    gain_player_block(s, 20, false);
                    apply_power_ex(s, p.powers, PowerId::BLUR_POWER, 1, true);
                    if (check_combat_end(s)) { s.turn_start_stage = TS_NONE; return; }
                }
                // 2. ShadowStepPower -> DoubleDamagePower
                {
                    int16_t ss = p.powers.get(PowerId::SHADOW_STEP_POWER);
                    if (ss > 0) {
                        p.powers.set(PowerId::SHADOW_STEP_POWER, 0);
                        apply_power_ex(s, p.powers, PowerId::DOUBLE_DAMAGE_POWER, ss, true);
                    }
                }
                // 3. NoxiousFumesPower -> Poison all alive enemies
                {
                    int16_t nf = p.powers.get(PowerId::NOXIOUS_FUMES_POWER);
                    if (nf > 0) {
                        for (int ei = 0; ei < s.num_enemies && !s.done; ++ei) {
                            if (s.enemies[ei].alive && !(s.enemies[ei].flags & EF_REVIVING)) {
                                apply_power_ex(s, s.enemies[ei].powers, PowerId::POISON_POWER, nf, true);
                            }
                        }
                    }
                }
                // 4. RampartPower (LivingShield): skips Extra Turns!
                if (!s.turn_start_extra_turn && !s.done) {
                    for (int i = 0; i < s.num_enemies; ++i) {
                        if (!s.enemies[i].alive) continue;
                        int16_t ramp = s.enemies[i].powers.get(PowerId::RAMPART_POWER);
                        if (ramp > 0) {
                            for (int j = 0; j < s.num_enemies; ++j) {
                                if (s.enemies[j].alive && s.enemies[j].id == MonsterId::TURRET_OPERATOR) {
                                    s.enemies[j].block = static_cast<int16_t>(std::min<int32_t>(999, s.enemies[j].block + ramp));
                                }
                            }
                        }
                    }
                }
                // 5. DemonForm, PrepTime, WraithForm, Plating, CrimsonMantle, Inferno, RollingBoulder, GodByrd
                int16_t demon = p.powers.get(PowerId::DEMON_FORM_POWER);
                if (demon > 0) apply_power_ex(s, p.powers, PowerId::STRENGTH_POWER, demon, true);

                int16_t prep = p.powers.get(PowerId::PREP_TIME_POWER);
                if (prep > 0) apply_power_ex(s, p.powers, PowerId::VIGOR_POWER, prep, true);

                int16_t wraith = p.powers.get(PowerId::WRAITH_FORM_POWER);
                if (wraith > 0) apply_power_ex(s, p.powers, PowerId::DEXTERITY_POWER, static_cast<int16_t>(-wraith), true);

                int16_t plating = p.powers.get(PowerId::PLATING_POWER);
                if (plating > 0 && p.turn_num > 1) {
                    p.powers.set(PowerId::PLATING_POWER, static_cast<int16_t>(plating - 1));
                }

                int16_t crimson = p.powers.get(PowerId::CRIMSON_MANTLE_POWER);
                if (crimson > 0) {
                    if (p.crimson_self_dmg > 0) {
                        deal_damage_to_player(s, p.crimson_self_dmg, /*unblockable=*/true, /*is_powered_attack=*/false);
                        if (check_combat_end(s) || p.is_downed || p.hp <= 0) { s.turn_start_stage = TS_NONE; return; }
                    }
                    gain_player_block(s, crimson, false);
                    if (check_combat_end(s) || p.is_downed || p.hp <= 0) { s.turn_start_stage = TS_NONE; return; }
                }

                int16_t inferno = p.powers.get(PowerId::INFERNO_POWER);
                if (inferno > 0 && p.inferno_self_dmg > 0) {
                    deal_damage_to_player(s, p.inferno_self_dmg, /*unblockable=*/true, /*is_powered_attack=*/false);
                    if (check_combat_end(s) || p.is_downed || p.hp <= 0) { s.turn_start_stage = TS_NONE; return; }
                }

                for (int pk = 0; pk < p.powers.count; ++pk) {
                    if (p.powers.slots[pk].id == PowerId::ROLLING_BOULDER_POWER && p.powers.slots[pk].amount > 0) {
                        int16_t rb_dmg = p.powers.slots[pk].amount;
                        int16_t rb_inc = p.powers.slots[pk]._pad > 0 ? static_cast<int16_t>(p.powers.slots[pk]._pad) : 5;
                        p.powers.slots[pk].amount = static_cast<int16_t>(std::min<int32_t>(9999, rb_dmg + rb_inc));
                        deal_aoe_non_attack_damage(s, rb_dmg);
                        if (check_combat_end(s)) { s.turn_start_stage = TS_NONE; return; }
                        break;
                    }
                }

                int16_t gbyrd = p.powers.get(PowerId::GOD_BYRD_POWER);
                if (gbyrd > 0) {
                    p.powers.set(PowerId::GOD_BYRD_POWER, 0);
                    deal_aoe_non_attack_damage(s, gbyrd);
                    if (check_combat_end(s)) { s.turn_start_stage = TS_NONE; return; }
                }

                // 6. EntropyPower (EntropyPower.cs:331-337): interactively choose `ent` distinct hand cards
                //    and transform each within its own pool (Token/Shiv/Colorless -> Colorless, Curse -> Curse, Status -> Status, Class -> Class)!
                int16_t ent = p.powers.get(PowerId::ENTROPY_POWER);
                if (ent > 0 && !s.done && p.hand.count > 0) {
                    int n_tr = std::min<int>(static_cast<int>(ent), static_cast<int>(p.hand.count));
                    if (n_tr >= p.hand.count) {
                        for (int hi = 0; hi < p.hand.count; ++hi) {
                            CardId tid = roll_transform_card_in_combat(s, p.hand.cards[hi].id);
                            p.hand.cards[hi] = make_generated_card(s, tid, /*free_this_turn=*/false);
                        }
                    } else {
                        s.choice = ChoiceState{};
                        s.choice.mode = CHOICE_ENTROPY_HAND;
                        s.choice.pending_draw = static_cast<uint8_t>(n_tr);
                        s.choice.pending_card = CardInstance{};
                        const uint8_t lim = std::min<uint8_t>(p.hand.count, MAX_HAND);
                        for (uint8_t k = 0; k < lim; ++k) s.choice.candidates[k] = k;
                        s.choice.num_candidates = lim;
                        return;
                    }
                }
                break;
            }
            case TS_AUTO_PREPLAY: {
                s.turn_start_stage = TS_NONE;
                // OrbQueue.AfterTurnStart (PlasmaOrb passive): runs strictly AFTER all AfterSideTurnStart hooks!
                if (p.orb_count > 0 && !s.done) {
                    trigger_orbs_turn_start(s);
                    if (check_combat_end(s)) return;
                }
                // Bombardment (AfterAutoPrePlayPhaseEnteredEarly): every Bombardment in Exhaust auto-plays vs random enemy (stays in Exhaust!)
                {
                    uint16_t bomb_keys[16];
                    int n_bomb = 0;
                    for (int i = 0; i < p.exhaust.count && n_bomb < 16; ++i) {
                        if (p.exhaust.cards[i].id == CardId::BOMBARDMENT) {
                            bomb_keys[n_bomb++] = p.exhaust.cards[i].sort_key;
                        }
                    }
                    for (int k = 0; k < n_bomb && !s.done; ++k) {
                        int found = -1;
                        for (int i = 0; i < p.exhaust.count; ++i) {
                            if (p.exhaust.cards[i].sort_key == bomb_keys[k] && p.exhaust.cards[i].id == CardId::BOMBARDMENT) {
                                found = i;
                                break;
                            }
                        }
                        if (found < 0) continue;
                        if (is_auto_play_vetoed(s, p.exhaust.cards[found], get_card_meta(p.exhaust.cards[found].id))) continue;
                        CardInstance bc = p.exhaust.remove_at(found);
                        int rt = pick_random_alive_enemy(s);
                        if (rt >= 0) {
                            execute_card_play(s, bc, rt, /*is_auto_play=*/true, /*force_exhaust=*/false, 0, 1, -1, false, 0);
                            if (check_combat_end(s) || p.is_downed || p.hp <= 0) return;
                            if (s.end_turn_flags & 2u) break;
                        } else {
                            p.exhaust.push_back(bc);
                        }
                    }
                }
                // MayhemPower: auto-play top `mayhem` card(s) of Draw pile
                int16_t mayhem = p.powers.get(PowerId::MAYHEM_POWER);
                for (int k = 0; k < mayhem && !s.done && !p.is_downed && p.hp > 0 && s.choice.mode == CHOICE_NONE && !(s.end_turn_flags & 2u); ++k) {
                    if (p.draw.count == 0 && p.discard.count > 0) shuffle_discard_into_draw(s);
                    if (p.draw.count == 0) break;
                    CardInstance top = p.draw.pop_front();
                    const CardMeta tm = get_card_meta(top.id);
                    const TargetType tt = get_combat_card_target(s, top, tm);
                    int rt = (tt == TT_ANY_ENEMY) ? pick_random_alive_enemy(s) : 0;
                    if (rt >= 0) {
                        execute_card_play(s, top, rt, /*is_auto_play=*/true, /*force_exhaust=*/false, calc_auto_play_x(s, top), 1);
                        if (check_combat_end(s) || p.is_downed || p.hp <= 0) return;
                        if (s.choice.mode != CHOICE_NONE) break;
                    } else {
                        p.discard.push_back(top);
                    }
                }

                // HistoryCourse (AfterAutoPrePlayPhaseEntered, Turn >= 2): auto-play dupe of last Attack played prev turn!
                if ((p.relic_mask2 & RF2_HISTORY_COURSE) && p.turn_num >= 2 && s.turn_start_hc_prev_atk != 0 && !s.done && !p.is_downed && p.hp > 0 && !(s.end_turn_flags & 2u)) {
                    CardId hc_id = static_cast<CardId>(s.turn_start_hc_prev_atk & 0x7FFFu);
                    bool hc_upg = (s.turn_start_hc_prev_atk & 0x8000u) != 0;
                    CardInstance dup = make_generated_card(s, hc_id, /*free_this_turn=*/false, /*trigger_gen_hook=*/false);
                    if (hc_upg) upgrade_card_in_place(dup);
                    const CardMeta hm = get_card_meta(dup.id);
                    const TargetType ht = get_combat_card_target(s, dup, hm);
                    int rt = (ht == TT_ANY_ENEMY) ? pick_random_alive_enemy(s) : 0;
                    if (rt >= 0) {
                        execute_card_play(s, dup, rt, /*is_auto_play=*/true, /*force_exhaust=*/false, calc_auto_play_x(s, dup), 1, -1, /*is_dupe=*/true);
                        if (check_combat_end(s) || p.is_downed || p.hp <= 0) return;
                    }
                }

                // Imbued (AfterAutoPrePlayPhaseEntered, Turn 1): auto-play all Imbued cards owned by player for free!
                if (p.turn_num == 1 && !s.done && !p.is_downed && p.hp > 0 && !(s.end_turn_flags & 2u)) {
                    CardInstance imbued_cards[16];
                    int imbued_cnt = 0;
                    auto pull_imbued = [&](auto& pile) {
                        for (int i = 0; i < pile.count && imbued_cnt < 16; ) {
                            if (pile.cards[i].enchant_id == static_cast<uint8_t>(EnchantId::IMBUED)) {
                                imbued_cards[imbued_cnt++] = pile.remove_at(i);
                            } else {
                                ++i;
                            }
                        }
                    };
                    pull_imbued(p.draw);
                    pull_imbued(p.hand);
                    pull_imbued(p.discard);
                    for (int k = 0; k < imbued_cnt && !s.done && !p.is_downed && p.hp > 0; ++k) {
                        if ((s.end_turn_flags & 2u) || s.choice.mode != CHOICE_NONE) {
                            p.discard.push_back(imbued_cards[k]);
                            continue;
                        }
                        const CardMeta im = get_card_meta(imbued_cards[k].id);
                        const TargetType itgt = get_combat_card_target(s, imbued_cards[k], im);
                        int rt = (itgt == TT_ANY_ENEMY) ? pick_random_alive_enemy(s) : 0;
                        if (rt >= 0) {
                            execute_card_play(s, imbued_cards[k], rt, /*is_auto_play=*/true, /*force_exhaust=*/false, calc_auto_play_x(s, imbued_cards[k]), 1, -1);
                            if (check_combat_end(s) || p.is_downed || p.hp <= 0) return;
                        } else {
                            p.discard.push_back(imbued_cards[k]);
                        }
                    }
                }

                // WhisperingEarring: Turn 1 auto-plays up to 13 playable cards
                if ((p.relic_mask2 & RF2_WHISPERING_EARRING) && p.turn_num == 1 && !s.done && !p.is_downed && p.hp > 0 && !(s.end_turn_flags & 2u)) {
                    for (int we = 0; we < 13 && !s.done && !p.is_downed && p.hp > 0 && s.choice.mode == CHOICE_NONE && !(s.end_turn_flags & 2u); ++we) {
                        int pick_hi = -1;
                        int pick_ti = 0;
                        for (int hi = 0; hi < p.hand.count; ++hi) {
                            const CardInstance& hc = p.hand.cards[hi];
                            CardMeta hm = get_card_meta(hc.id);
                            hm.type = get_effective_card_type(hc, hm);
                            hm.target = get_combat_card_target(s, hc, hm);
                            // Exact WhisperingEarring.cs: targets HittableEnemies.FirstOrDefault() (no target_rng burn!)
                            int ti = 0;
                            if (hm.target == TT_ANY_ENEMY) {
                                ti = -1;
                                for (int ei = 0; ei < s.num_enemies; ++ei) {
                                    if (s.enemies[ei].alive && !(s.enemies[ei].flags & EF_REVIVING)) { ti = ei; break; }
                                }
                            }
                            if (ti >= 0 && can_play_card(s, hi, ti)) {
                                pick_hi = hi;
                                pick_ti = ti;
                                break;
                            }
                        }
                        if (pick_hi < 0) break;
                        CardInstance pc = p.hand.remove_at(pick_hi);
                        CardMeta pm = get_card_meta(pc.id);
                        pm.type = get_effective_card_type(pc, pm);
                        bool is_xc = (pm.meta_flags & CMF_XCOST) != 0;
                        bool is_xs = (pm.meta_flags & CMF_XSTAR) != 0;
                        int8_t cost = get_card_cost_in_combat(s, pc);
                        int16_t scost = get_card_star_cost_in_combat(s, pc, pm);
                        int x_val = is_xc ? (p.energy + ((p.relic_mask & RF_CHEMICAL_X) ? 2 : 0))
                                  : (is_xs ? (static_cast<int>(p.stars) + ((p.relic_mask & RF_CHEMICAL_X) ? 2 : 0)) : 0);
                        p.energy = static_cast<int8_t>(p.energy - cost);
                        on_energy_spent_orbit(s, cost);
                        if (scost > 0) spend_stars(s, scost, 1);
                        if (check_combat_end(s) || p.is_downed || p.hp <= 0) return;
                        execute_card_play(s, pc, pick_ti, /*is_auto_play=*/true, /*force_exhaust=*/false, x_val, 1, cost, false, scost);
                        if (check_combat_end(s) || p.is_downed || p.hp <= 0) return;
                    }
                }
                if ((s.end_turn_flags & 2u) && !(s.end_turn_flags & 1u) && !s.done && !p.is_downed && p.hp > 0 && s.choice.mode == CHOICE_NONE) {
                    s.end_turn_flags &= static_cast<uint8_t>(~2u);
                    end_player_turn(s);
                    return;
                }
                break;
            }
            default:
                s.turn_start_stage = TS_NONE;
                break;
        }
    }
    // R6 P0-1: Never leave stale turn_start_stage armed after player is downed or combat ends!
    if (s.done || s.player.is_downed || s.player.hp <= 0) {
        s.turn_start_stage = TS_NONE;
    }
}

inline void end_player_side_for_actor(CombatState& s, bool& out_extra_turn) noexcept {
    out_extra_turn = false;
    if (s.done || (s.end_turn_flags & 1u)) return;
    struct EndTurnGuard {
        uint8_t& flags;
        ~EndTurnGuard() noexcept { flags &= static_cast<uint8_t>(~1u); }
    };
    s.end_turn_flags |= (1u | 4u); // bit0=in_end_turn, bit2=entered_end_turn_this_round
    s.end_turn_flags &= static_cast<uint8_t>(~2u);
    EndTurnGuard et_guard{s.end_turn_flags};

    // 1. AutoPostPlay phase (exact sts2.dll IterateHookListeners order: Player Powers FIRST, then Player Piles!):
    //    StampedePower & SimpletonPower run BEFORE Draw (IAmInvincible) & Exhaust (HowlFromBeyond)!
    int16_t stampede = s.player.powers.get(PowerId::STAMPEDE_POWER);
    for (int k = 0; k < stampede && !s.done; ++k) {
        int atk_h[MAX_HAND];
        int atk_c = 0;
        for (int i = 0; i < s.player.hand.count; ++i) {
            const CardInstance& hc = s.player.hand.cards[i];
            if (get_effective_card_type(hc, get_card_meta(hc.id)) == CT_ATTACK) {
                atk_h[atk_c++] = i;
            }
        }
        if (atk_c == 0) break;
        int chosen = atk_h[s.card_select_rng.next_int(atk_c)];
        CardInstance ac = s.player.hand.remove_at(chosen);
        const TargetType atgt = get_combat_card_target(s, ac, get_card_meta(ac.id));
        int tgt = (atgt == TT_ANY_ENEMY) ? pick_random_alive_enemy(s) : 0;
        if (tgt >= 0) {
            execute_card_play(s, ac, tgt, /*is_auto_play=*/true, /*force_exhaust=*/false, calc_auto_play_x(s, ac), 1);
            if (check_combat_end(s) || s.player.is_downed || s.player.hp <= 0) return;
        } else {
            s.player.discard.push_back(ac);
        }
    }

    // SimpletonPower (AfterAutoPostPlayPhaseEntered): Amount times, auto-play a random lowest-cost playable Hand card!
    int16_t simp = s.player.powers.get(PowerId::SIMPLETON_POWER);
    for (int k = 0; k < simp && !s.done && !s.player.is_downed && s.player.hp > 0; ++k) {
        int best_cost = 1000000000;
        int cand_h[MAX_HAND];
        int cand_c = 0;
        for (int i = 0; i < s.player.hand.count; ++i) {
            const CardInstance& hc = s.player.hand.cards[i];
            CardMeta hm = get_card_meta(hc.id);
            hm.type = get_effective_card_type(hc, hm);
            if (!is_card_playable_type(hc.id, hm.type)) continue;
            int cc = (hm.meta_flags & CMF_XCOST) ? 999999999 : static_cast<int>(get_card_cost_in_combat(s, hc));
            if (cc < best_cost) {
                best_cost = cc;
                cand_c = 0;
                cand_h[cand_c++] = i;
            } else if (cc == best_cost) {
                cand_h[cand_c++] = i;
            }
        }
        if (cand_c == 0) break;
        int chosen = cand_h[s.card_select_rng.next_int(cand_c)];
        CardInstance sc = s.player.hand.remove_at(chosen);
        const CardMeta sm = get_card_meta(sc.id);
        const TargetType stgt = get_combat_card_target(s, sc, sm);
        int tgt = (stgt == TT_ANY_ENEMY) ? pick_random_alive_enemy(s) : 0;
        if (tgt >= 0) {
            execute_card_play(s, sc, tgt, /*is_auto_play=*/true, /*force_exhaust=*/false, calc_auto_play_x(s, sc), 1);
            if (check_combat_end(s) || s.player.is_downed || s.player.hp <= 0) return;
        } else {
            s.player.discard.push_back(sc);
        }
    }

    // Draw pile: IAmInvincible on top of Draw (each instance fires at most once per turn end, even under Rebound/Nostalgia!)
    uint16_t iai_seen[MAX_PILE];
    int iai_seen_cnt = 0;
    for (int iai_it = 0; iai_it < MAX_PILE && !s.done && !s.player.is_downed && s.player.hp > 0 && s.player.draw.count > 0 &&
                         s.player.draw.cards[0].id == CardId::I_AM_INVINCIBLE; ++iai_it) {
        const uint16_t sk = s.player.draw.cards[0].sort_key;
        bool already = false;
        for (int j = 0; j < iai_seen_cnt; ++j) if (iai_seen[j] == sk) { already = true; break; }
        if (already) break;
        if (iai_seen_cnt < MAX_PILE) iai_seen[iai_seen_cnt++] = sk;
        CardInstance ic = s.player.draw.pop_front();
        execute_card_play(s, ic, 0, /*is_auto_play=*/true, /*force_exhaust=*/false, 0, 1);
        if (check_combat_end(s) || s.player.is_downed || s.player.hp <= 0) return;
    }
    // Exhaust pile: exact sts2.dll HowlFromBeyond.AfterAutoPostPlayPhaseEntered removes card from Exhaust and AutoPlays it (lands in Discard!)
    int howl_count_init = 0;
    for (int i = 0; i < s.player.exhaust.count; ++i) {
        if (s.player.exhaust.cards[i].id == CardId::HOWL_FROM_BEYOND) howl_count_init++;
    }
    for (int k = 0; k < howl_count_init && !s.done && !s.player.is_downed && s.player.hp > 0; ++k) {
        int hidx = -1;
        for (int i = 0; i < s.player.exhaust.count; ++i) {
            if (s.player.exhaust.cards[i].id == CardId::HOWL_FROM_BEYOND) { hidx = i; break; }
        }
        if (hidx < 0) break;
        CardInstance hc = s.player.exhaust.remove_at(hidx);
        execute_card_play(s, hc, 0, /*is_auto_play=*/true, /*force_exhaust=*/false, 0, 1);
        if (check_combat_end(s) || s.player.is_downed || s.player.hp <= 0) return;
    }

    // Exact sts2.dll PaelsEye (BeforeSideTurnEndEarly): first turn per combat ending with 0 cards played ->
    // exhaust snapshotted initial hand (so DarkEmbrace/JossPaper draws don't self-mill!) and take an immediate Extra Turn!
    bool paels_eye_extra_turn = false;
    if ((s.player.relic_mask2 & RF2_PAELS_EYE) &&
        !(s.player.relic_flags2 & RRF2_PAELS_EYE_USD) &&
        s.player.manual_cards_played_turn == 0 &&
        !(s.player.turn_num == 1 && (s.player.relic_mask2 & RF2_WHISPERING_EARRING))) {
        paels_eye_extra_turn = true;
        s.player.relic_flags2 |= RRF2_PAELS_EYE_USD;
        CardInstance pe_snap[MAX_HAND];
        int pe_n = std::min<int>(s.player.hand.count, MAX_HAND);
        for (int i = 0; i < pe_n; ++i) pe_snap[i] = s.player.hand.cards[i];
        s.player.hand.clear();
        for (int i = 0; i < pe_n && !s.done; ++i) {
            exhaust_card(s, pe_snap[i], false, 0);
        }
        if (check_combat_end(s)) return;
    }

    // 2. BeforeSideTurnEndVeryEarly (Orichalcum / FakeOrichalcum check BEFORE Plating!) + BeforeSideTurnEndEarly (Plating, Regen & TheBomb)
    const bool orichalcum_trigger = (s.player.relic_mask & RF_ORICHALCUM) && (s.player.block == 0);
    const bool fake_orichalcum_trigger = (s.player.event_relic_mask & ERF_FAKE_ORICHALCUM) && (s.player.block == 0);
    int16_t regen = s.player.powers.get(PowerId::REGEN_POWER);
    if (regen > 0 && s.player.hp > 0) {
        heal_player(s, regen);
        s.player.powers.set(PowerId::REGEN_POWER, static_cast<int16_t>(regen - 1));
    }
    int16_t plating = s.player.powers.get(PowerId::PLATING_POWER);
    if (plating > 0) {
        gain_player_block(s, plating, false);
        if (check_combat_end(s)) return;
    }
    if (orichalcum_trigger && !s.done) {
        gain_player_block(s, 6, false);
        if (check_combat_end(s)) return;
    }
    if (fake_orichalcum_trigger && !s.done) {
        gain_player_block(s, 3, false);
        if (check_combat_end(s)) return;
    }
    if ((s.player.relic_mask & RF_CLOAK_CLASP) && s.player.hand.count > 0 && !s.done) {
        gain_player_block(s, s.player.hand.count, false);
        if (check_combat_end(s)) return;
    }
    // ObsidianVice (sts2.dll): BeforeSideTurnEnd deals hand.count unpowered dmg to random enemy!
    if ((s.player.event_relic_mask & ERF_OBSIDIAN_VICE) && s.player.hand.count > 0 && !s.done) {
        int rt = pick_random_alive_enemy(s);
        if (rt >= 0) {
            deal_damage_to_enemy_ex(s, rt, s.player.hand.count, /*is_attack=*/false);
            if (check_combat_end(s)) return;
        }
    }
    if ((s.player.relic_mask & RF_RIPPLE_BASIN) && s.player.attacks_played_turn == 0 && !s.done) {
        gain_player_block(s, 4, false);
        if (check_combat_end(s)) return;
    }
    if ((s.player.relic_mask2 & RF2_SCREAMING_FLAGON) && s.player.hand.count == 0 && !s.done) {
        deal_aoe_non_attack_damage(s, 20);
        if (check_combat_end(s)) return;
    }
    // Storyteller (Fool upgraded starter relic, BeforeSideTurnEnd): +3 AimPower
    if ((s.player.fool_relic_mask & FRF_STORYTELLER) && !s.done) {
        apply_power_ex(s, s.player.powers, PowerId::AIM_POWER, 3, true);
    }
    // HailstormPower (BeforeSideTurnEnd): if player has >= 1 Frost orb, deal Amount unpowered AoE dmg!
    if (!s.done) {
        int16_t hs = s.player.powers.get(PowerId::HAILSTORM_POWER);
        if (hs > 0) {
            bool has_frost = false;
            for (int oi = 0; oi < s.player.orb_count && oi < MAX_ORBS; ++oi) {
                if (s.player.orbs[oi].type == ORB_FROST) { has_frost = true; break; }
            }
            if (has_frost) {
                deal_aoe_orb_damage(s, hs);
                if (check_combat_end(s)) return;
            }
        }
    }
    // Orb Turn-End Passives (Lightning/Frost/Dark/Glass)
    if (s.player.orb_count > 0 && !s.done) {
        trigger_orbs_turn_end(s);
        if (check_combat_end(s)) return;
    }
    if ((s.player.relic_mask & RF_STONE_CALENDAR) && s.player.turn_num == 7 && !s.done) {
        deal_aoe_non_attack_damage(s, 52);
        if (check_combat_end(s)) return;
    }
    for (int pk = 0; pk < s.player.powers.count; ++pk) {
        if (s.player.powers.slots[pk].id == PowerId::THE_BOMB_POWER) {
            uint8_t rem = s.player.powers.slots[pk].skip_next_tick;
            if (rem > 1) {
                s.player.powers.slots[pk].skip_next_tick = static_cast<uint8_t>(rem - 1);
            } else {
                int16_t bomb_dmg = s.player.powers.slots[pk].amount;
                s.player.powers.set(PowerId::THE_BOMB_POWER, 0);
                if (bomb_dmg > 0) {
                    deal_aoe_non_attack_damage(s, bomb_dmg);
                    if (check_combat_end(s)) return;
                }
            }
            break;
        }
    }

    // 3. Exact CombatEngine.cs:404-462 End-of-Turn hand processing:
    //    Partition initial hand into turnEndCards (HasTurnEndInHandEffect, even if Hexed/Ethereal!) vs
    //    pure etherealCards (non-EOT Ethereal/Hexed).
    //    Pass 1: Exhaust pure etherealCards first (strictly by sort_key from initial hand -> never exhausts
    //            newly DarkEmbrace/DeadBranch/CentennialPuzzle-drawn Ethereal cards!).
    //    Pass 2: Remove each turnEndCard by sort_key, resolve its EOT effect (Regret uses initial hand_sz_eot),
    //            then Exhaust (if Ethereal/Hexed) or Discard (leaves hand BEFORE RunicPyramid/WellLaidPlans!).
    //    Pass 3: Flush remaining hand (including any Pass 1/2 draws) without touching newly drawn Burn/Decay
    //            when retained by RunicPyramid/WellLaidPlans!
    const bool retain_all_hand = (s.player.powers.get(PowerId::RETAIN_HAND_POWER) > 0) ||
                                 (s.player.powers.get(PowerId::WELL_LAID_PLANS_POWER) > 0) ||
                                 ((s.player.relic_mask & RF_RUNIC_PYRAMID) != 0);
    const bool retain_shivs = (s.player.powers.get(PowerId::PHANTOM_BLADES_POWER) > 0);
    const int hand_sz_eot = std::min<int>(s.player.hand.count, MAX_HAND);
    auto is_eot_hand_card = [](CardId id) noexcept -> bool {
        return id == CardId::BURN || id == CardId::WITHER || id == CardId::INFECTION ||
               id == CardId::TOXIC || id == CardId::BECKON || id == CardId::BAD_LUCK ||
               id == CardId::DECAY || id == CardId::DOUBT || id == CardId::REGRET ||
               id == CardId::SHAME || id == CardId::DEBT;
    };
    auto is_ethereal_or_hexed = [](const CardInstance& c) noexcept -> bool {
        const CardMeta hm = get_card_meta(c.id);
        const bool is_upg = (c.flags & CF_UPGRADED) != 0;
        const bool upg_no_eth = is_upg && ((hm.meta_flags & CMF_UPG_NO_ETHEREAL) != 0);
        const bool card_ethereal = !upg_no_eth && (((c.flags & CF_ETHEREAL) != 0) || ((hm.meta_flags & CMF_ETHEREAL) != 0));
        return card_ethereal || ((c.afflictions & AFF_HEXED) != 0);
    };
    CardInstance eot_snap[MAX_HAND];
    uint16_t init_keys[MAX_HAND] = {};
    uint8_t eot_role[MAX_HAND] = {}; // 0=normal, 1=pure ethereal, 2=turn-end effect card
    int ethereal_exhausted = 0;
    for (int i = 0; i < hand_sz_eot; ++i) {
        eot_snap[i] = s.player.hand.cards[i];
        init_keys[i] = eot_snap[i].sort_key;
        if (is_eot_hand_card(eot_snap[i].id)) eot_role[i] = 2;
        else if (is_ethereal_or_hexed(eot_snap[i])) eot_role[i] = 1;
    }
    auto remove_hand_by_key = [&](uint16_t sk, CardInstance& out) -> bool {
        for (int j = 0; j < s.player.hand.count; ++j) {
            if (s.player.hand.cards[j].sort_key == sk) {
                out = s.player.hand.remove_at(j);
                return true;
            }
        }
        return false;
    };
    // Pass 1: Exhaust pure ethereal/hexed cards from initial hand FIRST
    for (int i = 0; i < hand_sz_eot; ++i) {
        if (eot_role[i] != 1) continue;
        CardInstance c{};
        if (!remove_hand_by_key(init_keys[i], c)) continue;
        c.flags &= static_cast<uint8_t>(~(CF_BOUND | CF_FREE_TURN));
        c.afflictions &= static_cast<uint8_t>(~(AFF_BOUND | AFF_RINGING | AFF_SMOG | AFF_ENTANGLED));
        c.cost_delta_turn = 0;
        ethereal_exhausted++;
        exhaust_card(s, c, /*caused_by_ethereal=*/true, 0);
        if (check_combat_end(s)) return;
    }
    // Pass 2: Resolve turn-end Status/Curse cards (including Hexed ones!) then Exhaust (if ethereal/hexed) or Discard!
    for (int i = 0; i < hand_sz_eot; ++i) {
        if (eot_role[i] != 2) continue;
        CardInstance c{};
        if (!remove_hand_by_key(init_keys[i], c)) continue;
        const bool also_eth = is_ethereal_or_hexed(c);
        c.flags &= static_cast<uint8_t>(~(CF_BOUND | CF_FREE_TURN));
        c.afflictions &= static_cast<uint8_t>(~(AFF_BOUND | AFF_RINGING | AFF_SMOG | AFF_ENTANGLED));
        c.cost_delta_turn = 0;
        if (s.player.hp > 0 && !s.player.is_downed) {
            if (c.id == CardId::BURN) {
                deal_damage_to_player(s, (c.flags & CF_UPGRADED) ? 4 : 2, false, false);
                if (check_combat_end(s) || s.player.is_downed || s.player.hp <= 0) return;
            } else if (c.id == CardId::WITHER) {
                deal_damage_to_player(s, 3 * (1 + static_cast<int32_t>(s.player.aeonglass_intensity)), false, false);
                if (check_combat_end(s) || s.player.is_downed || s.player.hp <= 0) return;
            } else if (c.id == CardId::INFECTION) {
                deal_damage_to_player(s, 3, false, false);
                if (check_combat_end(s) || s.player.is_downed || s.player.hp <= 0) return;
            } else if (c.id == CardId::TOXIC) {
                deal_damage_to_player(s, 5, false, false);
                if (check_combat_end(s) || s.player.is_downed || s.player.hp <= 0) return;
            } else if (c.id == CardId::BECKON) {
                deal_damage_to_player(s, 6, /*unblockable=*/true, false);
                if (check_combat_end(s) || s.player.is_downed || s.player.hp <= 0) return;
            } else if (c.id == CardId::BAD_LUCK) {
                deal_damage_to_player(s, 13, /*unblockable=*/true, false);
                if (check_combat_end(s) || s.player.is_downed || s.player.hp <= 0) return;
            } else if (c.id == CardId::DECAY) {
                deal_damage_to_player(s, 2, false, false);
                if (check_combat_end(s) || s.player.is_downed || s.player.hp <= 0) return;
            } else if (c.id == CardId::DOUBT) {
                bool already_weak = s.player.powers.get(PowerId::WEAK_POWER) > 0;
                apply_power(s.player.powers, PowerId::WEAK_POWER, 1, !already_weak);
            } else if (c.id == CardId::REGRET) {
                deal_damage_to_player(s, hand_sz_eot, /*unblockable=*/true, false);
                if (check_combat_end(s) || s.player.is_downed || s.player.hp <= 0) return;
            } else if (c.id == CardId::SHAME) {
                bool already_frail = s.player.powers.get(PowerId::FRAIL_POWER) > 0;
                apply_power(s.player.powers, PowerId::FRAIL_POWER, 1, !already_frail);
            } else if (c.id == CardId::DEBT) {
                s.debt_gold_lost = static_cast<uint16_t>(std::min<int32_t>(30000, static_cast<int32_t>(s.debt_gold_lost) + 10));
            }
        }
        if (s.player.is_downed || s.player.hp <= 0) return;
        if (also_eth) {
            ethereal_exhausted++;
            exhaust_card(s, c, /*caused_by_ethereal=*/true, 0);
            if (check_combat_end(s) || s.player.is_downed || s.player.hp <= 0) return;
        } else {
            s.player.discard.push_back(c);
        }
    }
    // Pass 3: Flush remaining hand (including any Pass 1/2 draws) cleanly into Retain vs Discard!
    const int flush_cnt = std::min<int>(s.player.hand.count, MAX_HAND);
    CardInstance flush_snap[MAX_HAND];
    for (int i = 0; i < flush_cnt; ++i) {
        flush_snap[i] = s.player.hand.cards[i];
    }
    s.player.hand.clear();
    for (int i = 0; i < flush_cnt; ++i) {
        CardInstance c = flush_snap[i];
        c.flags &= static_cast<uint8_t>(~(CF_BOUND | CF_FREE_TURN));
        c.afflictions &= static_cast<uint8_t>(~(AFF_BOUND | AFF_RINGING | AFF_SMOG | AFF_ENTANGLED));
        c.cost_delta_turn = 0;
        const CardMeta hm = get_card_meta(c.id);
        bool was_in_init = false;
        for (int k = 0; k < hand_sz_eot; ++k) {
            if (init_keys[k] == c.sort_key) { was_in_init = true; break; }
        }
        if (was_in_init && c.enchant_id == static_cast<uint8_t>(EnchantId::SLUMBERING_ESSENCE) && !(hm.meta_flags & CMF_XCOST)) {
            c.cost_delta_until_played = static_cast<int8_t>(std::max<int>(-10, static_cast<int>(c.cost_delta_until_played) - 1));
        }
        const bool is_upg = (c.flags & CF_UPGRADED) != 0;
        const bool card_retain = (c.flags & CF_RETAIN) != 0 ||
                                 (hm.meta_flags & CMF_RETAIN) != 0 ||
                                 (is_upg && (hm.meta_flags & CMF_UPG_RETAIN) != 0) ||
                                 (retain_shivs && is_shiv_card(c.id)) ||
                                 (c.enchant_id == static_cast<uint8_t>(EnchantId::STEADY)) ||
                                 (c.enchant_id == static_cast<uint8_t>(EnchantId::ROYALLY_APPROVED));
        if (card_retain || retain_all_hand) {
            s.player.hand.push_back(c);
        } else {
            s.player.discard.push_back(c);
        }
    }

    // Exact sts2.dll Bookmark (AfterFlush): pick 1 random retained non-X playable card with LocalEnergyCost > 0 -> -1 cost until played!
    if ((s.player.necro_relic_mask & NRF_BOOKMARK) && s.player.hand.count > 0) {
        int bm_idx[MAX_HAND];
        int bm_cnt = 0;
        for (int i = 0; i < s.player.hand.count; ++i) {
            const CardInstance& rc = s.player.hand.cards[i];
            const CardMeta rm = get_card_meta(rc.id);
            const CardType rt = get_effective_card_type(rc, rm);
            if (!(rm.meta_flags & CMF_XCOST) && is_card_playable_type(rc.id, rt) && get_card_local_energy_cost(s, rc, rm) > 0) {
                bm_idx[bm_cnt++] = i;
            }
        }
        if (bm_cnt > 0) {
            int pick = bm_idx[s.card_select_rng.next_int(bm_cnt)];
            s.player.hand.cards[pick].cost_delta_until_played =
                static_cast<int8_t>(std::max<int>(-10, static_cast<int>(s.player.hand.cards[pick].cost_delta_until_played) - 1));
        }
    }

    // Exact sts2.dll ChainsOfBindingPower.BeforeSideTurnEnd + CardModel.ClearTemporarySlyThisTurn:
    // clear Bound, single-turn Sly, CEF_PLAYED_TURN (Fetch), and turn-start cost_override_base_cnt across ALL piles!
    {
        auto clear_eot_pile = [](auto& pile) {
            for (int i = 0; i < pile.count; ++i) {
                pile.cards[i].flags &= static_cast<uint8_t>(~(CF_BOUND | CF_FREE_TURN));
                pile.cards[i].star_free_flags &= static_cast<uint8_t>(~SFF_FREE_TURN);
                pile.cards[i].afflictions &= static_cast<uint8_t>(~AFF_BOUND);
                pile.cards[i].enchant_flags &= static_cast<uint8_t>(~(CEF_SLY_TURN | CEF_PLAYED_TURN));
                pile.cards[i].cost_delta_turn = 0;
                pile.cards[i].cost_override_base_cnt = 0;
            }
        };
        clear_eot_pile(s.player.hand);
        clear_eot_pile(s.player.draw);
        clear_eot_pile(s.player.discard);
        clear_eot_pile(s.player.exhaust);
    }

    // DarkEmbracePower (sts2.dll AfterSideTurnEnd): resolve deferred ethereal exhaust draws after hand discard!
    {
        int16_t de_eot = s.player.powers.get(PowerId::DARK_EMBRACE_POWER);
        if (de_eot > 0 && ethereal_exhausted > 0 && !s.done) {
            draw_cards(s, static_cast<int>(de_eot) * ethereal_exhausted, false, 0);
            if (check_combat_end(s)) return;
        }
    }

    // JossPaper (sts2.dll AfterSideTurnEnd): resolve deferred ethereal exhaust draws after hand discard!
    if ((s.player.relic_mask2 & RF2_JOSS_PAPER) && s.player.joss_paper_ctr >= 5 && !s.done) {
        int n_draw = s.player.joss_paper_ctr / 5;
        s.player.joss_paper_ctr = static_cast<uint8_t>(s.player.joss_paper_ctr % 5);
        draw_cards(s, n_draw, false, 0);
        if (check_combat_end(s)) return;
    }

    // 3b. End-of-player-turn debuff damages (Knowledge Demon Disintegration, Constrict)
    int16_t disint = s.player.powers.get(PowerId::DISINTEGRATION_POWER);
    if (disint > 0 && !s.done && !s.player.is_downed && s.player.hp > 0) {
        deal_damage_to_player(s, disint, false, false);
        if (check_combat_end(s) || s.player.is_downed || s.player.hp <= 0) return;
    }
    int16_t constr = s.player.powers.get(PowerId::CONSTRICT_POWER);
    if (constr > 0 && !s.done && !s.player.is_downed && s.player.hp > 0) {
        deal_damage_to_player(s, constr, false, false);
        if (check_combat_end(s) || s.player.is_downed || s.player.hp <= 0) return;
    }
    // Exact sts2.dll ParryingShield.AfterSideTurnEnd: triggers AFTER EOT Status/Curse/Debuff damage!
    if ((s.player.relic_mask & RF_PARRYING_SHIELD) && s.player.block >= 10 && !s.done) {
        int rt = pick_random_alive_enemy(s);
        if (rt >= 0) {
            deal_damage_to_enemy_ex(s, rt, 6, /*is_attack=*/false);
            if (check_combat_end(s)) return;
        }
    }
    // Restore TenderPower temporary -STR/-DEX lost this turn
    if (s.player.tender_lost_turn > 0) {
        s.player.powers.add(PowerId::STRENGTH_POWER, s.player.tender_lost_turn);
        s.player.powers.add(PowerId::DEXTERITY_POWER, s.player.tender_lost_turn);
        s.player.tender_lost_turn = 0;
    }
    // Exact player end-of-turn power cleanups:
    // - TangledPower removes completely (TangledPower.cs:3293)
    // - RingingPower removes completely (RingingPower.cs:2079)
    // - SmoggyPower is permanent (StackType.Single, SmoggyPower.cs:2731 -> DO NOT tick down!)
    // - ShrinkPower(-1) persists until ShrinkerBeetle dies (only positive temporary Shrink ticks down!)
    s.player.powers.set(PowerId::TANGLED_POWER, 0);
    if (s.player.powers.get(PowerId::RINGING_POWER) > 0) {
        s.player.powers.set(PowerId::RINGING_POWER, 0);
        clear_affliction_all_piles(s, AFF_RINGING);
    }
    if (s.player.powers.get(PowerId::SHRINK_POWER) > 0) {
        s.player.powers.tick_down_duration(PowerId::SHRINK_POWER);
    }
    if (s.player.powers.get(PowerId::DEBILITATE_POWER) > 0) {
        s.player.powers.tick_down_duration(PowerId::DEBILITATE_POWER);
    }

    // 4. End of Player turn temporary powers
    s.player.powers.set(PowerId::NO_DRAW_POWER, 0);
    s.player.powers.set(PowerId::RAGE_POWER, 0);
    s.player.powers.set(PowerId::ONE_TWO_PUNCH_POWER, 0);
    s.player.powers.set(PowerId::BURST_POWER, 0);
    s.player.powers.set(PowerId::CORROSIVE_WAVE_POWER, 0);
    s.player.powers.set(PowerId::SHADOWMELD_POWER, 0);
    s.player.powers.set(PowerId::DUPLICATION_POWER, 0);
    s.player.powers.set(PowerId::REBOUND_POWER, 0);
    int16_t dd_p = s.player.powers.get(PowerId::DOUBLE_DAMAGE_POWER);
    if (dd_p > 0) s.player.powers.set(PowerId::DOUBLE_DAMAGE_POWER, static_cast<int16_t>(dd_p - 1));
    int16_t p_ritual = s.player.powers.get(PowerId::RITUAL_POWER);
    if (p_ritual > 0) {
        apply_power_ex(s, s.player.powers, PowerId::STRENGTH_POWER, p_ritual, true);
    }
    int16_t ret_h = s.player.powers.get(PowerId::RETAIN_HAND_POWER);
    if (ret_h > 0) s.player.powers.set(PowerId::RETAIN_HAND_POWER, static_cast<int16_t>(ret_h - 1));
    for (int pk = 0; pk < s.player.powers.count; ++pk) {
        if (s.player.powers.slots[pk].id == PowerId::PANACHE_POWER) {
            s.player.powers.slots[pk].skip_next_tick = 5;
            break;
        }
    }
    // Defect AfterSideTurnEnd: ConsumingShadowPower (EvokeLast Amt times) & TemporaryFocusPower reverts!
    {
        int16_t csh = s.player.powers.get(PowerId::CONSUMING_SHADOW_POWER);
        for (int k = 0; k < csh && s.player.orb_count > 0 && !s.done; ++k) {
            evoke_orb_at(s, s.player.orb_count - 1, /*dequeue=*/true);
            if (check_combat_end(s)) return;
        }
        int16_t tf_fs = s.player.powers.get(PowerId::FOCUSED_STRIKE_POWER);
        if (tf_fs != 0) {
            s.player.powers.set(PowerId::FOCUSED_STRIKE_POWER, 0);
            apply_power_ex(s, s.player.powers, PowerId::FOCUS_POWER, static_cast<int16_t>(-tf_fs), false);
        }
        int16_t tf_hf = s.player.powers.get(PowerId::HOTFIX_POWER);
        if (tf_hf != 0) {
            s.player.powers.set(PowerId::HOTFIX_POWER, 0);
            apply_power_ex(s, s.player.powers, PowerId::FOCUS_POWER, static_cast<int16_t>(-tf_hf), false);
        }
        int16_t tf_sy = s.player.powers.get(PowerId::SYNCHRONIZE_POWER);
        if (tf_sy != 0) {
            s.player.powers.set(PowerId::SYNCHRONIZE_POWER, 0);
            apply_power_ex(s, s.player.powers, PowerId::FOCUS_POWER, static_cast<int16_t>(-tf_sy), false);
        }
        int16_t tf_hb = s.player.powers.get(PowerId::HYPERBEAM_FOCUS_DOWN_POWER);
        if (tf_hb != 0) {
            s.player.powers.set(PowerId::HYPERBEAM_FOCUS_DOWN_POWER, 0);
            apply_power_ex(s, s.player.powers, PowerId::FOCUS_POWER, tf_hb, true);
        }
    }
    int16_t setup_str = s.player.powers.get(PowerId::SETUP_STRIKE_POWER);
    if (setup_str != 0) {
        s.player.powers.set(PowerId::SETUP_STRIKE_POWER, 0);
        apply_power_ex(s, s.player.powers, PowerId::STRENGTH_POWER, static_cast<int16_t>(-setup_str), false);
    }
    int16_t frenzy_str = s.player.powers.get(PowerId::FEEDING_FRENZY_POWER);
    if (frenzy_str != 0) {
        s.player.powers.set(PowerId::FEEDING_FRENZY_POWER, 0);
        apply_power_ex(s, s.player.powers, PowerId::STRENGTH_POWER, static_cast<int16_t>(-frenzy_str), false);
    }
    int16_t reptile_str = s.player.powers.get(PowerId::REPTILE_TRINKET_POWER);
    if (reptile_str != 0) {
        s.player.powers.set(PowerId::REPTILE_TRINKET_POWER, 0);
        apply_power_ex(s, s.player.powers, PowerId::STRENGTH_POWER, static_cast<int16_t>(-reptile_str), false);
    }
    int16_t flex_str = s.player.powers.get(PowerId::FLEX_POTION_POWER);
    if (flex_str != 0) {
        s.player.powers.set(PowerId::FLEX_POTION_POWER, 0);
        apply_power_ex(s, s.player.powers, PowerId::STRENGTH_POWER, static_cast<int16_t>(-flex_str), false);
    }
    int16_t speed_dex = s.player.powers.get(PowerId::SPEED_POTION_POWER);
    if (speed_dex != 0) {
        s.player.powers.set(PowerId::SPEED_POTION_POWER, 0);
        apply_power_ex(s, s.player.powers, PowerId::DEXTERITY_POWER, static_cast<int16_t>(-speed_dex), false);
    }
    int16_t antic_dex = s.player.powers.get(PowerId::ANTICIPATE_POWER);
    if (antic_dex != 0) {
        s.player.powers.set(PowerId::ANTICIPATE_POWER, 0);
        apply_power_ex(s, s.player.powers, PowerId::DEXTERITY_POWER, static_cast<int16_t>(-antic_dex), false);
    }
    int16_t hdart_dex = s.player.powers.get(PowerId::HELICAL_DART_POWER);
    if (hdart_dex != 0) {
        s.player.powers.set(PowerId::HELICAL_DART_POWER, 0);
        apply_power_ex(s, s.player.powers, PowerId::DEXTERITY_POWER, static_cast<int16_t>(-hdart_dex), false);
    }
    int16_t coord_str = s.player.powers.get(PowerId::COORDINATE_POWER);
    if (coord_str != 0) {
        s.player.powers.set(PowerId::COORDINATE_POWER, 0);
        apply_power_ex(s, s.player.powers, PowerId::STRENGTH_POWER, static_cast<int16_t>(-coord_str), false);
    }
    int16_t fade_dex = s.player.powers.get(PowerId::FADE_POWER);
    if (fade_dex != 0) {
        s.player.powers.set(PowerId::FADE_POWER, 0);
        apply_power_ex(s, s.player.powers, PowerId::DEXTERITY_POWER, static_cast<int16_t>(-fade_dex), false);
    }
    // Exact DoomPower.cs AfterSideTurnEnd(Player): Player-side Doom kills player if hp <= doom (preventable by Fairy/LizardTail)!
    {
        int16_t p_doom = s.player.powers.get(PowerId::DOOM_POWER);
        if (p_doom > 0 && !s.done && s.player.hp <= p_doom) {
            s.player.hp = 0;
            if (!try_fairy_in_a_bottle(s)) {
                try_lizard_tail(s);
            }
            if (s.player.hp <= 0 && s.player.osty_alive) {
                s.player.osty_hp = 0;
                s.player.osty_alive = 0;
            }
            if (check_combat_end(s) || s.player.is_downed || s.player.hp <= 0) return;
        }
    }
    // R2 P1-2: ConcoctPower expires at Player AfterSideTurnEnd (CIL ConcoctPower.AfterSideTurnEnd)!
    s.player.powers.set(PowerId::CONCOCT_POWER, 0);
    // Regent Player AfterSideTurnEnd: MonologuePower per-instance Strength revert (each checks Artifact!) & LunarPastry (+1 Star)
    if (s.player.monologue_inst_cnt > 0) {
        const int n_mono = std::min<int>(static_cast<int>(s.player.monologue_inst_cnt), 4);
        uint8_t applied_snap[4];
        for (int i = 0; i < n_mono; ++i) applied_snap[i] = s.player.monologue_inst_applied[i];
        s.player.monologue_inst_cnt = 0;
        for (int i = 0; i < 4; ++i) s.player.monologue_inst_applied[i] = 0;
        s.player.powers.set(PowerId::MONOLOGUE_POWER, 0);
        for (int i = 0; i < n_mono; ++i) {
            if (applied_snap[i] > 0) {
                apply_power_ex(s, s.player.powers, PowerId::STRENGTH_POWER, static_cast<int16_t>(-static_cast<int16_t>(applied_snap[i])), false);
            }
        }
    }
    if ((s.player.regent_relic_mask & RGF_LUNAR_PASTRY) && !s.done && s.player.hp > 0) {
        gain_stars(s, 1, 0);
        if (check_combat_end(s) || s.player.is_downed || s.player.hp <= 0) return;
    }
    // Necrobinder Player AfterSideTurnEnd cleanup: BorrowedTimePower & (in 1P) enemy OblivionPower
    // (In 2P, OblivionPower is cleared in end_round_2p AFTER both players finish EOT auto-plays!)
    s.player.powers.set(PowerId::BORROWED_TIME_POWER, 0);
    if (s.num_players <= 1) {
        for (int i = 0; i < s.num_enemies; ++i) {
            if (s.enemies[i].alive) s.enemies[i].powers.set(PowerId::OBLIVION_POWER, 0);
        }
    }
    // Fool Player AfterSideTurnEnd cleanup: Encore, KiVerse, Quietus, ShowOff, DislikeYou
    s.player.powers.set(PowerId::ENCORE_POWER, 0);
    s.player.encore_played_since = 0;
    s.player.encore_in_flight = 0;
    s.player.powers.set(PowerId::QUIETUS_POWER, 0);
    // v0.115.0: KiVersePower, ShowOffPower, and DislikeYouPower all persist across turns until consumed!
    if (s.player.relic_mask & (RF_ART_OF_WAR | RF_POCKETWATCH)) {
        if (s.player.relic_mask & RF_ART_OF_WAR) {
            s.player.art_of_war_ready = (s.player.attacks_played_turn == 0) ? 1 : 0;
        }
        if (s.player.relic_mask & RF_POCKETWATCH) {
            s.player.pocketwatch_ready = (s.player.cards_played_turn <= 3) ? 1 : 0;
        }
    }
    if (s.player.relic_mask2 & RF2_PAELS_TEARS) {
        if (s.player.energy > 0) s.player.relic_flags |= RRF_PAELS_TEARS_RDY;
        else s.player.relic_flags &= static_cast<uint16_t>(~RRF_PAELS_TEARS_RDY);
    }

    // PaelsEye / ExtraTurnPower (Ambergris / TheHangedMan): skip Enemy turn completely and begin player's next turn immediately!
    int16_t extra_t = s.player.powers.get(PowerId::EXTRA_TURN_POWER);
    if ((paels_eye_extra_turn || extra_t > 0) && !s.done && !s.player.is_downed && s.player.hp > 0) {
        if (!paels_eye_extra_turn && extra_t > 0) {
            s.player.powers.set(PowerId::EXTRA_TURN_POWER, static_cast<int16_t>(extra_t - 1));
        }
        reset_melody_turn_counters(s.player);
        out_extra_turn = true;
        return;
    }

    // Exact CombatEngine.cs:386: ResetMelodyTurnCounters right before switching to Enemy side!
    reset_melody_turn_counters(s.player);
}

inline void start_enemy_turn_and_finish(CombatState& s) noexcept {
    if (s.done) return;
    s.turn_epoch++; // R5 P0-1: Increment monotonic epoch on Enemy Turn entry so CHOICE_KNOWLEDGE_CURSE never gets clobbered!
    s.slow_cards_played_since_enemy = 0; // R7 P1-3: SlowPower resets at AfterSideTurnStart(Enemy)!
    // 5. Start of Enemy turn (BeforeSideTurnStart / AfterSideTurnStart / AfterSideTurnStartLate for Enemy!)
    // Note: BeatingRemnant (hp_lost_dmg_turn) resets ONLY at Player turn start (BeatingRemnant.cs)!
    // Split into 3 whole-side passes so Pass-2 Poison deaths (e.g. Kaiser Crab Left -> Right CrabRage +99 Block)
    // cannot have their newly granted Block immediately wiped by a later iteration of the same loop!
    s.player.is_player_turn = 0;
    if (s.num_players > 1) s.ally.is_player_turn = 0;
    const int e_snap_n = std::min<int>(s.num_enemies, MAX_ENEMIES);
    uint8_t e_snap_alive[MAX_ENEMIES] = {};
    // Pass 1: BeforeSideTurnStart — reset HardenedShell counter, clear non-Burrowed Block, decay Plating.
    for (int i = 0; i < e_snap_n; ++i) {
        EnemyState& e = s.enemies[i];
        e.hp_lost_this_turn = 0; // HardenedShell resets at start of EVERY side turn!
        if (!e.alive) continue;
        e_snap_alive[i] = 1;
        // BurrowedPower: block persists across turns!
        if (e.powers.get(PowerId::BURROWED_POWER) <= 0) {
            e.block = 0;
        }
        // PlatingPower: decrements at AfterSideTurnStart(Enemy) when RoundNumber > 1!
        // Exact CIL: enemy PlatingPower.Decrement = Players.Count (1 in 1P, 2 in 2P)!
        int16_t e_plt = e.powers.get(PowerId::PLATING_POWER);
        if (e_plt > 0 && s.round_num > 1) {
            const int16_t dec = static_cast<int16_t>(std::max<uint8_t>(1, s.num_players));
            e.powers.set(PowerId::PLATING_POWER, static_cast<int16_t>(std::max<int>(0, static_cast<int>(e_plt) - dec)));
        }
    }
    // Pass 2: AfterSideTurnStart — PoisonPower triggers (1 + Accelerant times, unblockable/unpowered).
    for (int i = 0; i < e_snap_n; ++i) {
        if (!e_snap_alive[i]) continue;
        EnemyState& e = s.enemies[i];
        if (!e.alive || (e.flags & EF_REVIVING)) continue;
        if (e.powers.get(PowerId::POISON_POWER) > 0) {
            trigger_enemy_poison(s, i);
            if (check_combat_end(s)) return;
        }
    }
    // Pass 3: AfterSideTurnStartLate — SandpitPower ticks down (BEFORE enemy attacks, per-player in 2P, R4 P1-4!).
    for (int i = 0; i < e_snap_n; ++i) {
        if (!e_snap_alive[i]) continue;
        EnemyState& e = s.enemies[i];
        if (!e.alive || (e.flags & EF_REVIVING)) continue;
        if (s.num_players > 1) {
            const uint8_t saved = s.actor_slot;
            for (uint8_t ps = 0; ps < 2 && !s.done; ++ps) {
                if (e.sandpit_by_slot[ps] <= 0) continue;
                set_active_player(s, ps);
                if (s.player.is_downed || s.player.hp <= 0) {
                    e.sandpit_by_slot[ps] = 0;
                    continue;
                }
                e.sandpit_by_slot[ps]--;
                if (e.sandpit_by_slot[ps] <= 0) {
                    s.player.hp = 0;
                    s.player.osty_hp = 0;
                    s.player.osty_alive = 0;
                    if (check_combat_end(s)) { set_active_player(s, saved); return; }
                }
            }
            set_active_player(s, saved);
            int16_t min_sp = 0;
            for (uint8_t ps = 0; ps < 2; ++ps) {
                const PlayerState& lp = get_logical_player(s, ps);
                if (!lp.is_downed && lp.hp > 0 && e.sandpit_by_slot[ps] > 0 && (min_sp == 0 || e.sandpit_by_slot[ps] < min_sp)) {
                    min_sp = e.sandpit_by_slot[ps];
                }
            }
            e.powers.set(PowerId::SANDPIT_POWER, min_sp);
        } else {
            int16_t sand = e.powers.get(PowerId::SANDPIT_POWER);
            if (sand > 0) {
                sand--;
                e.powers.set(PowerId::SANDPIT_POWER, sand);
                if (sand <= 0) {
                    s.player.hp = 0;
                    if (check_combat_end(s)) return;
                }
            }
        }
    }

    finish_enemy_turn_after(s, 0);
}

inline void end_round_2p(CombatState& s) noexcept;

inline void end_player_turn(CombatState& s) noexcept {
    if (s.done || (s.end_turn_flags & 1u)) return;
    if (s.num_players > 1) {
        s.player.ready_to_end_turn = 1;
        if (s.ally.is_downed || s.ally.hp <= 0 || s.ally.ready_to_end_turn) {
            end_round_2p(s);
        }
        return;
    }
    bool extra_t = false;
    end_player_side_for_actor(s, extra_t);
    if (s.done) return;
    if (extra_t) {
        s.end_turn_flags &= static_cast<uint8_t>(~3u);
        begin_player_turn(s, /*is_extra_turn=*/true);
        return;
    }
    start_enemy_turn_and_finish(s);
}

inline void finish_enemy_turn_after(CombatState& s, int start_ord_pos) noexcept {
    // Snapshot acting enemies in exact Encounter.Slots turn_order (skipping any enemy spawned during this Enemy turn!)
    int ord_idx[MAX_ENEMIES];
    int ord_cnt = 0;
    for (int i = 0; i < s.num_enemies; ++i) {
        if (s.enemies[i].flags2 & EF2_SPAWNED_THIS_TURN) continue;
        if (s.enemies[i].alive || (s.enemies[i].flags & EF_REVIVING) || (s.enemies[i].flags2 & EF2_DEAD_SEGMENT)) {
            ord_idx[ord_cnt++] = i;
        }
    }
    std::stable_sort(ord_idx, ord_idx + ord_cnt, [&s](int a, int b) {
        return s.enemies[a].turn_order < s.enemies[b].turn_order;
    });
    for (int k = start_ord_pos; k < ord_cnt; ++k) {
        if (s.done) return;
        int i = ord_idx[k];
        if (s.enemies[i].flags2 & EF2_SPAWNED_THIS_TURN) continue;
        bool paused_for_choice = execute_enemy_move(s, i);
        if (paused_for_choice) {
            s.choice.pending_enemy_idx = static_cast<int8_t>(k);
            return; // Waiting for CHOICE_KNOWLEDGE_CURSE resolution!
        }
        if (check_combat_end(s)) return;
    }

    // 6. End of Enemy turn powers:
    // Exact sts2.dll hook order:
    //   a) BeforeSideTurnEndEarly: enemy PlatingPower (+Block) and RegenPower (+HP) run BEFORE DoomPower!
    //   b) BeforeSideTurnEnd: DoomPower batched kill + BookRepairKnife heal!
    //   c) AfterSideTurnEnd: ChoBarbs/FlameBarrier/Intangible/Slumber/Strangle/SicEm/EnfeeblingTouch/Mangle cleanup!
    for (int i = 0; i < s.num_enemies; ++i) {
        EnemyState& e = s.enemies[i];
        if (!e.alive || (e.flags & EF_REVIVING)) continue;
        int16_t e_plt = e.powers.get(PowerId::PLATING_POWER);
        if (e_plt > 0) {
            e.block = static_cast<int16_t>(std::min<int32_t>(999, e.block + e_plt));
        }
        int16_t e_reg = e.powers.get(PowerId::REGEN_POWER);
        if (e_reg > 0) {
            e.hp = static_cast<int16_t>(std::min<int32_t>(e.max_hp, static_cast<int32_t>(e.hp) + e_reg));
            e.powers.set(PowerId::REGEN_POWER, static_cast<int16_t>(e_reg - 1));
        }
    }
    trigger_doom_kill_enemies(s);
    if (check_combat_end(s)) return;
    for_each_alive_player_combat(s, [&]() {
        int16_t cb = s.player.powers.get(PowerId::CHO_BARBS_POWER);
        if (cb > 0) {
            s.player.powers.set(PowerId::CHO_BARBS_POWER, 0);
            int16_t th = s.player.powers.get(PowerId::THORNS_POWER);
            s.player.powers.set(PowerId::THORNS_POWER, static_cast<int16_t>(std::max<int>(0, static_cast<int>(th) - static_cast<int>(cb))));
        }
        s.player.powers.set(PowerId::FLAME_BARRIER_POWER, 0);
        s.player.powers.set(PowerId::COVERED_POWER, 0);
        s.player.powers.set(PowerId::INTERCEPT_POWER, 0);
        s.player.powers.set(PowerId::UNDERWORLD_POWER, 0);
        int16_t col = s.player.powers.get(PowerId::COLOSSUS_POWER);
        if (col > 0) s.player.powers.set(PowerId::COLOSSUS_POWER, static_cast<int16_t>(col - 1));
        int16_t noblk = s.player.powers.get(PowerId::NO_BLOCK_POWER);
        if (noblk > 0) s.player.powers.set(PowerId::NO_BLOCK_POWER, static_cast<int16_t>(noblk - 1));
        int16_t p_int = s.player.powers.get(PowerId::INTANGIBLE_POWER);
        if (p_int > 0) s.player.powers.set(PowerId::INTANGIBLE_POWER, static_cast<int16_t>(p_int - 1));
        tick_down_round_powers(s.player.powers);
    });

    for (int i = 0; i < s.num_enemies; ++i) {
        EnemyState& e = s.enemies[i];
        if (!e.alive) continue;
        // PlatingPower already ran in BeforeSideTurnEndEarly (above, before DoomPower)!
        int16_t slm = e.powers.get(PowerId::SLUMBER_POWER);
        if (slm > 0) {
            slm--;
            e.powers.set(PowerId::SLUMBER_POWER, slm);
            if (slm == 0) {
                e.powers.set(PowerId::PLATING_POWER, 0);
            }
        }

        tick_down_round_powers(e.powers);
        // Exact sts2.dll BattlewornDummyTimeLimitPower: countdown each Enemy turn end; at 0 dummy escapes with NO rewards!
        int16_t btl = e.powers.get(PowerId::BATTLEWORN_DUMMY_TIME_LIMIT_POWER);
        if (btl > 0) {
            btl--;
            e.powers.set(PowerId::BATTLEWORN_DUMMY_TIME_LIMIT_POWER, btl);
            if (btl == 0) {
                e.alive = 0;
                e.flags2 |= EF2_ESCAPED;
                s.done = 1;
                s.won = 1;
                s.fled = 2; // Timed out dummy escape (survive w/ 0 rewards)
                // R2 P2-5: Revive downed 2P partner to 1 HP cleanly on combat win!
                if (s.num_players > 1) {
                    if (s.player.is_downed || s.player.hp <= 0) { s.player.is_downed = 0; s.player.hp = 1; }
                    if (s.ally.is_downed || s.ally.hp <= 0) { s.ally.is_downed = 0; s.ally.hp = 1; }
                }
                return;
            }
        }
        e.powers.set(PowerId::STRANGLE_POWER, 0); // StranglePower.cs: cleared at AfterSideTurnEnd(Enemy)
        e.strangle_by_slot[0] = 0; e.strangle_by_slot[1] = 0;
        e.powers.set(PowerId::SIC_EM_POWER, 0);   // SicEmPower.cs: cleared at AfterSideTurnEnd(Enemy)
        e.sic_em_by_slot[0] = 0; e.sic_em_by_slot[1] = 0;
        e.powers.set(PowerId::KNOCKDOWN_POWER, 0);
        e.powers.set(PowerId::FLANKING_POWER, 0);
        e.knockdown_by_slot[0] = 0;
        e.knockdown_by_slot[1] = 0;
        e.flanking_by_slot[0] = 0;
        e.flanking_by_slot[1] = 0;
        e.knockdown_flanking_mult[0] = 1;
        e.knockdown_flanking_mult[1] = 1;
        e.atk_hits_taken_by_slot[0] = 0;
        e.atk_hits_taken_by_slot[1] = 0;
        e.osty_atk_hits_turn = 0;
        int16_t enf = e.powers.get(PowerId::ENFEEBLING_TOUCH_POWER);
        if (enf != 0) {
            e.powers.set(PowerId::ENFEEBLING_TOUCH_POWER, 0);
            e.powers.add(PowerId::STRENGTH_POWER, enf);
        }
        int16_t mangle = e.powers.get(PowerId::MANGLE_POWER);
        if (mangle != 0) {
            e.powers.set(PowerId::MANGLE_POWER, 0);
            e.powers.add(PowerId::STRENGTH_POWER, mangle);
        }
        int16_t shack = e.powers.get(PowerId::SHACKLING_POTION_POWER);
        if (shack != 0) {
            e.powers.set(PowerId::SHACKLING_POTION_POWER, 0);
            e.powers.add(PowerId::STRENGTH_POWER, shack);
        }
        int16_t dshack = e.powers.get(PowerId::DARK_SHACKLES_POWER);
        if (dshack != 0) {
            e.powers.set(PowerId::DARK_SHACKLES_POWER, 0);
            e.powers.add(PowerId::STRENGTH_POWER, dshack);
        }
        int16_t pwail = e.powers.get(PowerId::PIERCING_WAIL_POWER);
        if (pwail != 0) {
            e.powers.set(PowerId::PIERCING_WAIL_POWER, 0);
            e.powers.add(PowerId::STRENGTH_POWER, pwail);
        }
        int16_t crush_u = e.powers.get(PowerId::CRUSH_UNDER_POWER);
        if (crush_u != 0) {
            e.powers.set(PowerId::CRUSH_UNDER_POWER, 0);
            e.powers.add(PowerId::STRENGTH_POWER, crush_u);
        }
        int16_t dying_s = e.powers.get(PowerId::DYING_STAR_POWER);
        if (dying_s != 0) {
            e.powers.set(PowerId::DYING_STAR_POWER, 0);
            e.powers.add(PowerId::STRENGTH_POWER, dying_s);
        }
        int16_t mg_sd = e.powers.get(PowerId::MONARCHS_GAZE_STRENGTH_DOWN_POWER);
        if (mg_sd != 0) {
            e.powers.set(PowerId::MONARCHS_GAZE_STRENGTH_DOWN_POWER, 0);
            e.powers.add(PowerId::STRENGTH_POWER, mg_sd);
        }
        int16_t conq = e.powers.get(PowerId::CONQUEROR_POWER);
        if (conq > 0) {
            e.powers.set(PowerId::CONQUEROR_POWER, static_cast<int16_t>(conq - 1));
        }
        if (e.powers.get(PowerId::SHRINK_POWER) > 0) {
            e.powers.tick_down_duration(PowerId::SHRINK_POWER);
        }
        if (e.powers.get(PowerId::DEBILITATE_POWER) > 0) {
            e.powers.tick_down_duration(PowerId::DEBILITATE_POWER);
        }
        // DemisePower (PowderedDemise): deals `amount` unblockable unpowered damage at end of enemy turn!
        int16_t demise = e.powers.get(PowerId::DEMISE_POWER);
        if (demise > 0) {
            deal_damage_to_enemy_ex(s, i, demise, /*is_attack=*/false, nullptr, /*unblockable=*/true);
            if (check_combat_end(s)) return;
            if (!e.alive) continue;
        }

        // RitualPower: skips trigger on the same turn it was applied (skip_next_tick)!
        for (int pk = 0; pk < e.powers.count; ++pk) {
            if (e.powers.slots[pk].id == PowerId::RITUAL_POWER) {
                if (e.powers.slots[pk].skip_next_tick) {
                    e.powers.slots[pk].skip_next_tick = 0;
                } else if (e.powers.slots[pk].amount > 0) {
                    apply_power(e.powers, PowerId::STRENGTH_POWER, e.powers.slots[pk].amount);
                }
                break;
            }
        }
        int16_t str_per_turn = e.powers.get(PowerId::TERRITORIAL_POWER)
                             + e.powers.get(PowerId::HIGH_VOLTAGE_POWER);
        if (str_per_turn > 0) {
            apply_power(e.powers, PowerId::STRENGTH_POWER, str_per_turn);
        }

        // HatchPower (ToughEgg): decrements at AfterSideTurnEnd(Enemy) (HatchPower.cs:18-24)!
        int16_t e_hatch = e.powers.get(PowerId::HATCH_POWER);
        if (e_hatch > 0) {
            e.powers.set(PowerId::HATCH_POWER, static_cast<int16_t>(e_hatch - 1));
        }

        // NemesisPower (TestSubject P3): toggles IntangiblePower(1) every other Enemy turn end!
        if (e.powers.get(PowerId::NEMESIS_POWER) > 0) {
            if (e.flags & EF_NEMESIS_TOGGLE) {
                e.flags &= static_cast<uint8_t>(~EF_NEMESIS_TOGGLE);
                e.powers.set(PowerId::INTANGIBLE_POWER, 0);
            } else {
                e.flags |= EF_NEMESIS_TOGGLE;
                e.powers.set(PowerId::INTANGIBLE_POWER, 1);
            }
        } else {
            // Standard IntangiblePower (e.g. SoulFysh FadeMove applies 2 -> ticks 2->1 here, 1->0 next turn!)
            int16_t e_int = e.powers.get(PowerId::INTANGIBLE_POWER);
            if (e_int > 0) {
                e.powers.set(PowerId::INTANGIBLE_POWER, static_cast<int16_t>(e_int - 1));
            }
        }
    }

    if (s.round_num >= 50) {
        s.done = 1;
        s.won = 0;
        return;
    }

    s.end_turn_flags &= static_cast<uint8_t>(~3u);
    if (s.num_players > 1) {
        begin_round_2p(s);
    } else {
        begin_player_turn(s);
    }
}

inline void finish_card_destination(CombatState& s, CardInstance c, bool should_exhaust, int16_t rupture_str, int depth, bool put_on_draw_top = false, bool feral_return = false) noexcept {
    CardMeta meta = get_card_meta(c.id);
    meta.type = get_effective_card_type(c, meta);
    if (c.id == CardId::FLATTEN && (s.player.necro_turn_flags & NTF_OSTY_ATTACKED_TURN)) {
        c.flags |= CF_FREE_TURN;
    }
    if (rupture_str > 0) {
        apply_power_ex(s, s.player.powers, PowerId::STRENGTH_POWER, rupture_str, true, false, depth);
    }
    if (meta.type == CT_POWER) {
        // Powers leave combat piles
    } else if (feral_return) {
        // FeralPower.ModifyCardPlayResultLocation: returns 0-cost non-dupe Attack directly to Hand (even if Exhaust; overflow Discard)!
        if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(c);
        else s.player.discard.push_back(c);
    } else if (c.id == CardId::THE_BALL && !should_exhaust && !put_on_draw_top &&
               s.num_players > 1 && !s.ally.is_downed && s.ally.hp > 0 && s.ally.draw.count < MAX_PILE) {
        // TheBall.GetResultLocationForCardPlay: transfers to random alive ally's Draw pile at Random position!
        // R2 P1-9: Clear foreign caster's deck_slot so ThievingHopper never corrupts ally's master deck!
        c.deck_slot = 0xFF;
        auto& ad = s.ally.draw;
        int pos = s.shuffle_rng.next_int(static_cast<int>(ad.count) + 1);
        for (int k = ad.count; k > pos; --k) ad.cards[k] = ad.cards[k - 1];
        ad.cards[pos] = c;
        ad.count++;
    } else if (c.id == CardId::SHINING_STRIKE && !should_exhaust && s.player.draw.count < MAX_PILE) {
        // ShiningStrike.GetResultLocationForCardPlay: redirects Discard -> Top of Draw pile!
        for (int k = s.player.draw.count; k > 0; --k)
            s.player.draw.cards[k] = s.player.draw.cards[k - 1];
        s.player.draw.cards[0] = c;
        s.player.draw.count++;
    } else if (c.id == CardId::PARTICLE_WALL && !should_exhaust) {
        // ParticleWall.GetResultLocationForCardPlay: redirects Discard -> Hand (Rebound/Nostalgia only intercept PileType.Discard!)
        if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(c);
        else s.player.discard.push_back(c);
    } else if (c.id == CardId::MOURNING_BLOW) {
        // MourningBlow.cs: OnPlay calls CombatState.CreateCard<Sadness>() -> fires CardGenerated
        // (increments sadness_generated_combat & triggers Fertilizer +1 Str), then transforms into Sadness!
        CardInstance sad = make_generated_card(s, CardId::SADNESS, /*free_this_turn=*/false);
        if (s.player.sadness_generated_combat < 255) s.player.sadness_generated_combat++;
        if (s.player.fool_relic_mask & FRF_FERTILIZER) {
            apply_power_ex(s, s.player.powers, PowerId::STRENGTH_POWER, 1, true, false, depth);
        }
        if (should_exhaust) {
            exhaust_card(s, sad, false, depth);
        } else if (put_on_draw_top && s.player.draw.count < MAX_PILE) {
            for (int k = s.player.draw.count; k > 0; --k)
                s.player.draw.cards[k] = s.player.draw.cards[k - 1];
            s.player.draw.cards[0] = sad;
            s.player.draw.count++;
        } else {
            if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(sad);
            else s.player.discard.push_back(sad);
        }
    } else if (should_exhaust) {
        // MourningBlow.cs + CardModel.cs:1394-1429: TransformIntoAfterPlay transforms into Sadness BEFORE moving to Exhaust!
        CardInstance out_c = (c.id == CardId::MOURNING_BLOW)
            ? make_generated_card(s, CardId::SADNESS, /*free_this_turn=*/false)
            : c;
        exhaust_card(s, out_c, false, depth);
    } else if (put_on_draw_top && s.player.draw.count < MAX_PILE) {
        // MourningBlow.cs:29-35 transforms into Sadness and only redirects Discard -> Hand (Rebound/Nostalgia puts transformed Sadness on top of draw!)
        CardInstance out_c = (c.id == CardId::MOURNING_BLOW)
            ? make_generated_card(s, CardId::SADNESS, /*free_this_turn=*/false)
            : c;
        for (int k = s.player.draw.count; k > 0; --k)
            s.player.draw.cards[k] = s.player.draw.cards[k - 1];
        s.player.draw.cards[0] = out_c;
        s.player.draw.count++;
    } else if (c.id == CardId::MOURNING_BLOW) {
        // MourningBlow.cs (IsLastInSeries): transforms into Sadness and redirects Discard -> Hand (no SadnessGenerated increment!)
        CardInstance sad = make_generated_card(s, CardId::SADNESS, /*free_this_turn=*/false);
        if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(sad);
        else s.player.discard.push_back(sad);
    } else {
        s.player.discard.push_back(c);
    }
    check_combat_end(s);
}

// Shared post-OnPlay Enchantment + AfterCardPlayed helper (CardModel.cs:1353-1387).
// Executed immediately for non-choice cards, OR deferred cleanly inside step_choice_action()
// AFTER the modal choice (discard/exhaust/upgrade/headbutt/handtrick/nightmare/discover) completes!
inline void finish_single_card_play_after_onplay(
    CombatState& s,
    CardInstance& c,
    const CardMeta& meta,
    int ti,
    bool target_ti_died,
    int16_t afterimage_before,
    int16_t serpent_before,
    const int16_t strangle_before[MAX_ENEMIES],
    bool rep_juggling_trigger,
    bool is_dupe,
    int16_t& rupture_deferred,
    int depth,
    uint16_t cur_play_ordinal = 0,
    bool track_stretch = false,
    bool track_encore = false,
    const int16_t* oblivion_before = nullptr,
    int eff_paid = 0,
    int stars_spent = 0,
    bool is_auto_play = false,
    bool is_last_in_series = true,
    uint8_t monologue_snap = 0,
    int16_t storm_before = 0,
    int16_t subroutine_before = 0,
    uint8_t melody_snap = 0) noexcept
{
    // 1. Enchantment.OnPlay (runs after card OnPlay, including post-choice EnchantId::INKY!)
    if (c.enchant_id != 0 && s.player.hp > 0 && !s.done) {
        switch (static_cast<EnchantId>(c.enchant_id)) {
            case EnchantId::ADROIT: {
                const bool card_already_blocked = (meta.base_blk > 0 || meta.upg_blk > 0);
                if (track_stretch && s.player.stretch_snap_amt > 0) s.player.stretch_gave_bonus = 1;
                int32_t b = calc_card_block(s, static_cast<int32_t>(c.enchant_amt), is_defend_card(c.id), /*is_live_preview=*/false, track_stretch);
                if (b > 0) {
                    gain_player_block(s, b, true);
                    if (!card_already_blocked) {
                        s.player.block_cards_this_turn++;
                    }
                    if ((s.player.relic_mask2 & RF2_PAELS_LEGION) && s.player.paels_legion_cd == 0) {
                        s.player.paels_legion_cd = 2;
                    }
                    if ((s.player.relic_mask & RF_VAMBRACE) && !(s.player.relic_flags & RRF_VAMBRACE_USD)) {
                        s.player.relic_flags |= RRF_VAMBRACE_USD;
                    }
                }
                break;
            }
            case EnchantId::CORRUPTED:
                deal_damage_to_player(s, 2, /*unblockable=*/true, /*is_powered_attack=*/false, nullptr, &rupture_deferred);
                break;
            case EnchantId::INKY:
                if (meta.target == TT_ALL_ENEMY && c.id != CardId::SWORD_BOOMERANG && c.id != CardId::RIP_AND_TEAR &&
                    c.id != CardId::BEAT_DOWN && c.id != CardId::VOLLEY) {
                    for (int i = 0; i < s.num_enemies; ++i) {
                        if (s.enemies[i].alive) {
                            apply_power_ex(s, s.enemies[i].powers, PowerId::WEAK_POWER, 1, true, false, depth);
                        }
                    }
                } else if (meta.target == TT_ANY_ENEMY && ti >= 0 && ti < s.num_enemies && !target_ti_died && s.enemies[ti].alive) {
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::WEAK_POWER, 1, true, false, depth);
                }
                break;
            case EnchantId::MOMENTUM:
                c.enchant_extra = static_cast<int16_t>(std::min<int32_t>(999, static_cast<int32_t>(c.enchant_extra) + static_cast<int32_t>(c.enchant_amt)));
                break;
            case EnchantId::SOWN:
                if (!(c.enchant_flags & CEF_USED)) {
                    s.player.energy = static_cast<int8_t>(std::min<int32_t>(99, static_cast<int32_t>(s.player.energy) + static_cast<int32_t>(c.enchant_amt)));
                }
                break;
            case EnchantId::SWIFT:
                if (!(c.enchant_flags & CEF_USED) && depth < 12) {
                    draw_cards(s, static_cast<int>(c.enchant_amt), false, depth + 1);
                }
                break;
            default:
                break;
        }
    }

    // 2. Enchantment.AfterCardPlayed (runs BEFORE MusicBox clone so Sown/Swift/Vigorous/Glam are already disabled on the clone!)
    if (c.enchant_id != 0) {
        switch (static_cast<EnchantId>(c.enchant_id)) {
            case EnchantId::GLAM:
            case EnchantId::SOWN:
            case EnchantId::SWIFT:
            case EnchantId::VIGOROUS:
                c.enchant_flags |= CEF_USED;
                break;
            case EnchantId::GOOPY:
                if (c.enchant_amt < 250) c.enchant_amt++;
                break;
            default:
                break;
        }
    }

    // 3. RagePower, CalamityPower, & MusicBox: AfterCardPlayed triggers on Attacks
    if (meta.type == CT_ATTACK && !s.done) {
        int16_t rage = s.player.powers.get(PowerId::RAGE_POWER);
        if (rage > 0) gain_player_block(s, rage, false);

        // Exact sts2.dll MusicBox: first Attack played each turn adds an Ethereal clone (preserving original cost!) to Hand
        if ((s.player.relic_mask2 & RF2_MUSIC_BOX) &&
            !(s.player.relic_flags2 & RRF2_MUSIC_BOX_USD) &&
            s.player.hand.count < MAX_HAND) {
            s.player.relic_flags2 |= RRF2_MUSIC_BOX_USD;
            CardInstance copy = c;
            copy.sort_key = s.next_sort_key++;
            copy.deck_slot = 0xFF;
            copy.flags |= CF_ETHEREAL;
            s.player.hand.push_back(copy);
            on_card_generated_by_player(s, depth + 1);
        }

        int16_t cal = s.player.powers.get(PowerId::CALAMITY_POWER);
        if (cal > 0) {
            const CardId* apool = nullptr;
            int apool_n = 0;
            char_attack_pool(s, apool, apool_n);
            for (int k = 0; k < cal; ++k) {
                CardId gen_id = apool[s.combat_rng.next_int(apool_n)];
                CardInstance gen = make_generated_card(s, gen_id, /*free_this_turn=*/false);
                if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(gen);
                else s.player.discard.push_back(gen);
            }
        }
    }

    // 4. Silent AfterCardPlayed powers & relics
    if (!s.done) {
        if (is_shiv_card(c.id)) {
            if (s.player.shivs_played_turn < 255) s.player.shivs_played_turn++;
            if (s.player.silent_relic_mask & SRF_HELICAL_DART) {
                apply_power_ex(s, s.player.powers, PowerId::HELICAL_DART_POWER, 1, true, false, depth);
            }
        }
        if (afterimage_before > 0) {
            gain_player_block(s, afterimage_before, false);
        }
        if (serpent_before > 0 && !s.done) {
            int rt = pick_random_alive_enemy(s);
            if (rt >= 0) deal_damage_to_enemy_ex(s, rt, serpent_before, /*is_attack=*/false);
        }
        if (meta.type == CT_SKILL && s.player.powers.get(PowerId::MASTER_PLANNER_POWER) > 0) {
            c.enchant_flags |= CEF_SLY_COMBAT;
        }
    }

    // 4b. Fool AfterCardPlayed hooks: StretchPower consume, EncorePower finish, Melody powers & ConductorsBaton!
    if (track_stretch) {
        s.player.stretch_in_flight = 0;
        if (s.player.stretch_gave_bonus) {
            s.player.stretch_gave_bonus = 0;
            int16_t cur_st = s.player.powers.get(PowerId::STRETCH_POWER);
            int16_t next_st = static_cast<int16_t>(std::max<int>(0, static_cast<int>(cur_st) - static_cast<int>(s.player.stretch_snap_amt)));
            s.player.powers.set(PowerId::STRETCH_POWER, next_st);
        }
    }
    if (track_encore) {
        if (s.player.encore_in_flight > 0) s.player.encore_in_flight--;
        if (s.player.encore_played_since < 255) s.player.encore_played_since++;
    }
    (void)cur_play_ordinal;
    const bool first_w = (melody_snap & 1u) != 0;
    const bool first_c = (melody_snap & 2u) != 0;
    const bool first_k = (melody_snap & 4u) != 0;
    const bool all3_done = (melody_snap & 8u) != 0;
    const uint8_t play_ep = static_cast<uint8_t>((melody_snap >> 4) & 0x0Fu);
    const uint16_t ep_bit = static_cast<uint16_t>(1u << play_ep);
    // Snapshot LullabyPower presence BEFORE LostLutePower auto-plays so auto-playing [SteadyCadence, Lullaby]
    // cannot retroactively proc LullabyPower for the prior epoch!
    const int16_t lul_before_lute = s.player.powers.get(PowerId::LULLABY_POWER);
    if (!s.done && (first_w || first_c || first_k)) {
        auto& p = s.player;
        // SongPathPower (first Cho in epoch), ViolentChordPower (first Wah in epoch -> random hittable enemy!),
        // TunePower (first Ki in epoch -> +Amount AimPower!) — exact STS2 v0.115.0!
        if (first_c) {
            int16_t sp = p.powers.get(PowerId::SONG_PATH_POWER);
            if (sp > 0) {
                gain_player_block(s, sp, false);
                if (check_combat_end(s)) return;
            }
        }
        if (first_w && !s.done) {
            int16_t vc = p.powers.get(PowerId::VIOLENT_CHORD_POWER);
            if (vc > 0) {
                int rt = pick_random_hittable_enemy(s);
                if (rt >= 0) {
                    deal_damage_to_enemy_ex(s, rt, vc, /*is_attack=*/false);
                    if (check_combat_end(s)) return;
                }
            }
        }
        if (first_k && !s.done) {
            int16_t tn = p.powers.get(PowerId::TUNE_POWER);
            if (tn > 0) {
                apply_power_ex(s, p.powers, PowerId::AIM_POWER, tn, true, false, depth);
                if (check_combat_end(s)) return;
            }
        }
        // MotifPower & LostLutePower: count tags on this card that were first play in this melody epoch!
        int mel_trigs = (first_w ? 1 : 0) + (first_c ? 1 : 0) + (first_k ? 1 : 0);
        if (mel_trigs > 0 && !s.done) {
            int16_t mot = p.powers.get(PowerId::MOTIF_POWER);
            if (mot > 0 && depth < 12) {
                draw_cards(s, mel_trigs * static_cast<int>(mot), false, depth + 1);
                if (check_combat_end(s)) return;
            }
            int16_t ll = p.powers.get(PowerId::LOST_LUTE_POWER);
            if (ll > 0 && depth < 9 && !s.done) {
                int n_auto = std::min<int>(16, mel_trigs * static_cast<int>(ll));
                // AutoPlayCmd.FromTopOfDrawPileCore (AutoPlayCmd.cs:158-183): preload ALL N cards from draw BEFORE playing!
                CardInstance preload[16];
                int n_pre = 0;
                uint8_t pre_ck = 0;
                for (int k = 0; k < n_auto; ++k) {
                    if (p.draw.count == 0 && p.discard.count > 0) shuffle_discard_into_draw(s);
                    if (p.draw.count == 0) break;
                    preload[n_pre] = p.draw.pop_front();
                    if (get_card_meta(preload[n_pre].id).meta_flags & (CMF_CHO | CMF_KI)) pre_ck++;
                    n_pre++;
                }
                const uint8_t trigger_ck = (meta.meta_flags & (CMF_CHO | CMF_KI)) ? 1 : 0;
                p.in_flight_cho_ki = static_cast<uint8_t>(p.in_flight_cho_ki + trigger_ck + pre_ck);
                uint8_t rem_pre_ck = pre_ck;
                for (int k = 0; k < n_pre && !s.done; ++k) {
                    CardInstance tc = preload[k];
                    const bool is_ck = (get_card_meta(tc.id).meta_flags & (CMF_CHO | CMF_KI)) != 0;
                    if (is_ck && rem_pre_ck > 0) {
                        rem_pre_ck--;
                        if (p.in_flight_cho_ki > 0) p.in_flight_cho_ki--;
                    }
                    CardMeta tm = get_card_meta(tc.id);
                    tm.type = get_effective_card_type(tc, tm);
                    tm.target = get_combat_card_target(s, tc, tm);
                    int rt = (tm.target == TT_ANY_ENEMY) ? pick_random_alive_enemy(s) : 0;
                    if (tm.target == TT_ANY_ENEMY && rt < 0) {
                        p.discard.push_back(tc);
                        continue;
                    }
                    execute_card_play(s, tc, rt, /*is_auto_play=*/true, /*force_exhaust=*/false, calc_auto_play_x(s, tc), depth + 1, -1);
                    if (check_combat_end(s)) break;
                }
                const uint8_t sub_ck = static_cast<uint8_t>(trigger_ck + rem_pre_ck);
                p.in_flight_cho_ki = (p.in_flight_cho_ki >= sub_ck) ? static_cast<uint8_t>(p.in_flight_cho_ki - sub_ck) : 0;
                if (s.done) return;
            }
        }
    }
    if (!s.done && all3_done) {
        if (!(s.player.lullaby_paid_mask & ep_bit) && lul_before_lute > 0) {
            int16_t lul = s.player.powers.get(PowerId::LULLABY_POWER);
            if (lul > 0) {
                s.player.lullaby_paid_mask |= ep_bit;
                gain_player_block(s, lul, false);
                if (check_combat_end(s)) return;
            }
        }
        if (!(s.player.baton_paid_mask & ep_bit) && (s.player.fool_relic_mask & FRF_CONDUCTORS_BATON)) {
            s.player.baton_paid_mask |= ep_bit;
            apply_power_ex(s, s.player.powers, PowerId::CONDUCTORS_BATON_POWER, 1, true, false, depth);
        }
    }

    // 4c. Necrobinder AfterCardPlayed hooks (OblivionPower, IvoryTile, Soul->DevourLife/Haunt, Ethereal->BansheesCry, Fetch)
    if (oblivion_before != nullptr && !s.done) {
        // OblivionPower.cs:38 calls PowerCmd.Apply(..., cardSource: null) -> must NOT consume UnsettlingLamp!
        uint8_t saved_in_play = s.player.relic_flags2 & RRF2_IN_CARD_PLAY;
        s.player.relic_flags2 &= static_cast<uint8_t>(~RRF2_IN_CARD_PLAY);
        for (int i = 0; i < s.num_enemies && i < MAX_ENEMIES; ++i) {
            if (oblivion_before[i] > 0 && s.enemies[i].alive && s.enemies[i].hp > 0) {
                apply_power_ex(s, s.enemies[i].powers, PowerId::DOOM_POWER, oblivion_before[i], true, false, depth);
            }
        }
        s.player.relic_flags2 |= saved_in_play;
    }
    if (!s.done && (s.player.necro_relic_mask & NRF_IVORY_TILE) && eff_paid >= 3) {
        s.player.energy = static_cast<int8_t>(std::min<int32_t>(99, static_cast<int32_t>(s.player.energy) + 1));
    }
    if (!s.done && c.id == CardId::SOUL) {
        int16_t dl = s.player.powers.get(PowerId::DEVOUR_LIFE_POWER);
        if (dl > 0) summon_osty(s, dl);
        int16_t haunt = s.player.powers.get(PowerId::HAUNT_POWER);
        if (haunt > 0 && !s.done) {
            int rt = pick_random_alive_enemy(s);
            if (rt >= 0) {
                deal_damage_to_enemy_ex(s, rt, haunt, /*is_attack=*/false, nullptr, /*unblockable=*/true);
            }
        }
    }
    if (is_card_ethereal(c, meta)) {
        if (s.player.ethereal_played_combat < 255) s.player.ethereal_played_combat++;
        auto dec_banshee = [](CardInstance& bc) noexcept {
            if (bc.id == CardId::BANSHEES_CRY && bc.cost_delta_combat > -120) {
                bc.cost_delta_combat = static_cast<int8_t>(bc.cost_delta_combat - 2);
            }
        };
        dec_banshee(c);
        for (int i = 0; i < s.player.hand.count; ++i) dec_banshee(s.player.hand.cards[i]);
        for (int i = 0; i < s.player.draw.count; ++i) dec_banshee(s.player.draw.cards[i]);
        for (int i = 0; i < s.player.discard.count; ++i) dec_banshee(s.player.discard.cards[i]);
        for (int i = 0; i < s.player.exhaust.count; ++i) dec_banshee(s.player.exhaust.cards[i]);
    }
    if (c.id == CardId::FETCH) {
        c.enchant_flags |= CEF_PLAYED_TURN;
    }

    // 4d. Regent AfterCardPlayed hooks (MonologuePower, BlackHolePower, PaleBlueDotPower, VoidFormPower)
    if (!s.done && monologue_snap > 0 && s.player.monologue_inst_cnt > 0) {
        const int n_m = std::min<int>(static_cast<int>(monologue_snap), std::min<int>(static_cast<int>(s.player.monologue_inst_cnt), 4));
        for (int mi = 0; mi < n_m; ++mi) {
            apply_power_ex(s, s.player.powers, PowerId::STRENGTH_POWER, 1, true, false, depth);
            if (s.player.monologue_inst_applied[mi] < 250) s.player.monologue_inst_applied[mi]++;
        }
    }
    if (!s.done && stars_spent > 0 && is_last_in_series) {
        int16_t bh = s.player.powers.get(PowerId::BLACK_HOLE_POWER);
        if (bh > 0) {
            deal_aoe_non_attack_damage(s, bh);
            check_combat_end(s);
        }
    }
    if (!s.done && !(s.player.regent_turn_flags & RTF_PALE_BLUE_DOT_USD) && s.player.cards_played_turn >= 5) {
        int16_t pbd = s.player.powers.get(PowerId::PALE_BLUE_DOT_POWER);
        if (pbd > 0) {
            s.player.regent_turn_flags |= RTF_PALE_BLUE_DOT_USD;
            apply_power_ex(s, s.player.powers, PowerId::DRAW_CARDS_NEXT_TURN_POWER, pbd, true, false, depth);
        }
    }
    if (!is_auto_play && is_last_in_series && s.player.powers.get(PowerId::VOID_FORM_POWER) > 0) {
        if (s.player.void_form_played_turn < 255) s.player.void_form_played_turn++;
    }

    // 4e. Defect AfterCardPlayed hooks (StormPower, SubroutinePower — snapshotted at BeforeCardPlayed!)
    if (!s.done && storm_before > 0) {
        for (int k = 0; k < storm_before && !s.done; ++k) {
            channel_orb(s, ORB_LIGHTNING);
            if (check_combat_end(s)) return;
        }
    }
    if (!s.done && subroutine_before > 0) {
        s.player.energy = static_cast<int8_t>(std::min<int32_t>(99, static_cast<int32_t>(s.player.energy) + static_cast<int32_t>(subroutine_before)));
    }

    // 5. PanachePower: every 5 cards played in a single turn deals `amount` unpowered AoE damage (Panache itself excluded!)
    if (c.id != CardId::PANACHE && !s.done) {
        for (int pk = 0; pk < s.player.powers.count; ++pk) {
            if (s.player.powers.slots[pk].id == PowerId::PANACHE_POWER && s.player.powers.slots[pk].amount > 0) {
                if (s.player.powers.slots[pk].skip_next_tick == 0) s.player.powers.slots[pk].skip_next_tick = 5;
                s.player.powers.slots[pk].skip_next_tick--;
                if (s.player.powers.slots[pk].skip_next_tick == 0) {
                    int16_t pdmg = s.player.powers.slots[pk].amount;
                    s.player.powers.slots[pk].skip_next_tick = 5;
                    deal_aoe_non_attack_damage(s, pdmg);
                }
                break;
            }
        }
    }

    // 6. GoldAxe tracking: increment misc on all GoldAxe cards after a card finishes playing
    if (c.id == CardId::GOLD_AXE) c.misc++;
    for (int i = 0; i < s.player.hand.count; ++i)
        if (s.player.hand.cards[i].id == CardId::GOLD_AXE) s.player.hand.cards[i].misc++;
    for (int i = 0; i < s.player.draw.count; ++i)
        if (s.player.draw.cards[i].id == CardId::GOLD_AXE) s.player.draw.cards[i].misc++;
    for (int i = 0; i < s.player.discard.count; ++i)
        if (s.player.discard.cards[i].id == CardId::GOLD_AXE) s.player.discard.cards[i].misc++;

    // 7. Deferred AfterAttack / AfterCardPlayed enemy reactions (SkittishPower & CurlUpPower)
    for (int i = 0; i < s.num_enemies; ++i) {
        EnemyState& e = s.enemies[i];
        if (!e.alive) continue;
        if ((e.hit_this_turn & 2) && !(e.hit_this_turn & 1)) {
            int16_t skit = e.powers.get(PowerId::SKITTISH_POWER);
            if (skit > 0) {
                e.hit_this_turn |= 1;
                e.block = static_cast<int16_t>(std::min<int32_t>(999, e.block + skit));
            }
        }
        if (e.hit_this_turn & 4) {
            int16_t curl = e.powers.get(PowerId::CURL_UP_POWER);
            if (curl > 0) {
                e.block = static_cast<int16_t>(std::min<int32_t>(999, e.block + curl));
                e.powers.set(PowerId::CURL_UP_POWER, 0);
            }
        }
        e.hit_this_turn &= 1;
    }

    // 8. Boss/Elite AfterCardPlayed reactions
    for (int i = 0; i < s.num_enemies; ++i) {
        if (!s.enemies[i].alive) continue;
        int16_t wp = s.enemies[i].powers.get(PowerId::WITHERING_PRESENCE_POWER);
        if (wp > 0) {
            s.player.withering_counter++;
            if (s.player.withering_counter >= wp) {
                s.player.withering_counter = 0;
                CardInstance wc = make_status_card(s, CardId::WITHER);
                wc.misc = static_cast<int16_t>(s.player.aeonglass_intensity);
                if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(wc);
                else s.player.discard.push_back(wc);
            }
            break;
        }
    }
    if (meta.type == CT_SKILL) {
        for (int i = 0; i < s.num_enemies; ++i) {
            if (!s.enemies[i].alive) continue;
            int16_t enr = s.enemies[i].powers.get(PowerId::ENRAGE_POWER);
            if (enr > 0) apply_power(s.enemies[i].powers, PowerId::STRENGTH_POWER, enr);
            int16_t vs = s.enemies[i].powers.get(PowerId::VITAL_SPARK_POWER);
            if (vs > 0 && (c.afflictions & AFF_TAINTED) && s.player.hp > 0) {
                apply_power(s.player.powers, PowerId::TAINTED_POWER, vs, false);
            }
        }
    }
    if (meta.type == CT_POWER && (c.afflictions & AFF_GALVANIZED)) {
        for (int i = 0; i < s.num_enemies; ++i) {
            if (!s.enemies[i].alive) continue;
            int16_t galv = s.enemies[i].powers.get(PowerId::GALVANIC_POWER);
            if (galv > 0 && s.player.hp > 0) {
                deal_damage_to_player(s, galv, false, false, nullptr, nullptr);
            }
        }
    }
    for (int i = 0; i < s.num_enemies && i < MAX_ENEMIES && !s.done; ++i) {
        if (strangle_before[i] > 0 && s.enemies[i].alive) {
            deal_damage_to_enemy_ex(s, i, strangle_before[i], /*is_attack=*/false, nullptr, /*unblockable=*/true);
        }
    }
    if (s.player.powers.get(PowerId::TENDER_POWER) > 0) {
        apply_power_ex(s, s.player.powers, PowerId::STRENGTH_POWER, -1, false, false, depth);
        apply_power_ex(s, s.player.powers, PowerId::DEXTERITY_POWER, -1, false, false, depth);
        s.player.tender_lost_turn = static_cast<int8_t>(std::min<int>(100, s.player.tender_lost_turn + 1));
    }

    // 9. Flush deferred Rupture Strength
    if (rupture_deferred > 0 && !s.done && s.player.hp > 0) {
        apply_power_ex(s, s.player.powers, PowerId::STRENGTH_POWER, rupture_deferred, true, false, depth);
        rupture_deferred = 0;
    }

    // Exact sts2.dll CardModel.cs:1382: RecordCardPlayed (skills_played_turn++) runs AFTER OnPlay,
    // fixing both SmoggyPower + Sly Skills and Snecko/Slither Pinpoint draw cost reduction!
    if (meta.type == CT_SKILL) {
        s.player.skills_played_turn++;
    }

    // 10. AfterCardPlayed combat relics
    if (!s.done && (((s.player.relic_mask | s.player.relic_mask2) != 0) || s.player.event_relic_mask != 0)) {
        auto& p = s.player;
        if (meta.type == CT_ATTACK) {
            if ((p.relic_mask2 & RF2_HISTORY_COURSE) && !is_dupe) {
                p.history_last_atk_packed = static_cast<uint16_t>(
                    (static_cast<uint16_t>(c.id) & 0x7FFFu) | ((c.flags & CF_UPGRADED) ? 0x8000u : 0u));
            }
            if (p.event_relic_mask & ERF_DAUGHTER_OF_THE_WIND) {
                gain_player_block(s, 1, false);
            }
            if (p.relic_mask & RF_NUNCHAKU) {
                p.nunchaku_ctr = static_cast<uint8_t>((p.nunchaku_ctr + 1) % 10);
                if (p.nunchaku_ctr == 0) {
                    p.energy = static_cast<int8_t>(std::min<int32_t>(99, p.energy + 1));
                }
            }
            if ((p.attacks_played_turn % 3) == 0) {
                if (p.relic_mask & RF_ORNAMENTAL_FAN) gain_player_block(s, 4, false);
                if (p.relic_mask & RF_KUNAI) apply_power_ex(s, p.powers, PowerId::DEXTERITY_POWER, 1, true, false, depth);
                if (p.relic_mask & RF_SHURIKEN) apply_power_ex(s, p.powers, PowerId::STRENGTH_POWER, 1, true, false, depth);
            }
            if (p.relic_mask & RF_KUSARIGAMA) {
                p.kusarigama_ctr++;
                if (p.kusarigama_ctr >= 3) {
                    p.kusarigama_ctr = 0;
                    int rt = pick_random_alive_enemy(s);
                    if (rt >= 0) deal_damage_to_enemy_ex(s, rt, 6, /*is_attack=*/false);
                }
            }
        } else if (meta.type == CT_SKILL) {
            if ((p.relic_mask & RF_LETTER_OPENER) && (p.skills_played_turn % 3) == 0) {
                deal_aoe_non_attack_damage(s, 5);
            }
            if (p.relic_mask & RF_TUNING_FORK) {
                p.tuning_fork_ctr = static_cast<uint8_t>((p.tuning_fork_ctr + 1) % 10);
                if (p.tuning_fork_ctr == 0) gain_player_block(s, 7, false);
            }
        } else if (meta.type == CT_POWER) {
            if (p.event_relic_mask & ERF_LOST_WISP) deal_aoe_non_attack_damage(s, 8);
            if ((p.relic_mask & RF_PERMAFROST) && !(p.relic_flags & RRF_PERMAFROST_USD)) {
                p.relic_flags |= RRF_PERMAFROST_USD;
                gain_player_block(s, 7, false);
            }
            if ((p.relic_mask & RF_MUMMIFIED_HAND) && p.hand.count > 0) {
                int cands[MAX_HAND];
                int ccnt = 0;
                for (int i = 0; i < p.hand.count; ++i) {
                    const CardInstance& hc = p.hand.cards[i];
                    const CardMeta hm = get_card_meta(hc.id);
                    const CardType ht = get_effective_card_type(hc, hm);
                    const bool non_x_e = !(hm.meta_flags & CMF_XCOST) && get_card_cost_in_combat(s, hc) > 0;
                    const bool non_x_s = !(hm.meta_flags & CMF_XSTAR) && get_card_star_cost_in_combat(s, hc, hm) > 0;
                    if (is_card_playable_type(hc.id, ht) && (non_x_e || non_x_s)) {
                        cands[ccnt++] = i;
                    }
                }
                if (ccnt == 0) {
                    // Exact MummifiedHand.cs fallback: if all cards cost 0E & 0* right now (e.g. VoidForm), pick any card with BaseCost>0 || BaseStarCost>0!
                    for (int i = 0; i < p.hand.count; ++i) {
                        const CardInstance& hc = p.hand.cards[i];
                        const CardMeta hm = get_card_meta(hc.id);
                        const CardType ht = get_effective_card_type(hc, hm);
                        const bool base_e = !(hm.meta_flags & CMF_XCOST) && hm.cost > 0;
                        const bool base_s = !(hm.meta_flags & CMF_XSTAR) && hm.star_cost > 0;
                        if (is_card_playable_type(hc.id, ht) && (base_e || base_s)) cands[ccnt++] = i;
                    }
                }
                if (ccnt > 0) {
                    int pick = cands[s.card_select_rng.next_int(ccnt)];
                    p.hand.cards[pick].flags |= CF_FREE_TURN;
                }
            }
            if ((p.relic_mask2 & RF2_GAME_PIECE) && !s.done && depth < 12) {
                draw_cards(s, 1, false, depth + 1);
            }
        }
        if (p.relic_mask2 & RF2_IRON_CLUB) {
            p.iron_club_ctr = static_cast<uint8_t>((p.iron_club_ctr + 1) % 4);
            if (p.iron_club_ctr == 0 && !s.done && depth < 12) {
                draw_cards(s, 1, false, depth + 1);
            }
        }
        if ((p.relic_mask2 & RF2_RAINBOW_RING) && !(p.rainbow_mask_turn & 8)) {
            if (meta.type == CT_ATTACK) p.rainbow_mask_turn |= 1;
            else if (meta.type == CT_SKILL) p.rainbow_mask_turn |= 2;
            else if (meta.type == CT_POWER) p.rainbow_mask_turn |= 4;
            if ((p.rainbow_mask_turn & 7) == 7) {
                p.rainbow_mask_turn |= 8;
                apply_power_ex(s, p.powers, PowerId::STRENGTH_POWER, 1, true, false, depth);
                apply_power_ex(s, p.powers, PowerId::DEXTERITY_POWER, 1, true, false, depth);
            }
        }
    }

    // 11. RazorTooth: upgrade Attack/Skill for remainder of combat
    if ((s.player.relic_mask2 & RF2_RAZOR_TOOTH) && (meta.type == CT_ATTACK || meta.type == CT_SKILL)) {
        upgrade_card_in_place(c);
    }

    // 12. JugglingPower: clone 3rd Attack play/replay this turn into Hand (or Discard if Hand full)
    if (rep_juggling_trigger && !s.done) {
        int16_t jug = s.player.powers.get(PowerId::JUGGLING_POWER);
        for (int k = 0; k < jug; ++k) {
            CardInstance clone = c;
            clone.sort_key = s.next_sort_key++;
            clone.deck_slot = 0xFF;
            clone.enchant_flags &= static_cast<uint8_t>(~CEF_PLAYED_TURN); // Fetch.AfterCloned clears played-this-turn history!
            if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(clone);
            else s.player.discard.push_back(clone);
            if (!s.done) on_card_generated_by_player(s, depth + 1);
        }
    }

    // 13. RightHandHand & MakeItSo (AfterCardPlayedLate: runs AFTER AfterCardPlayed relics/powers and BEFORE c moves from Play -> Discard!)
    // Also 2P MP AfterCardPlayed hooks: SneakyPower, EnsemblePower, ImitationLearningPower!
    if (s.num_players > 1 && !s.done && !s.ally.is_downed && s.ally.hp > 0) {
        if (meta.type == CT_ATTACK) {
            int16_t snk = s.ally.powers.get(PowerId::SNEAKY_POWER);
            if (snk > 0) {
                gain_ally_block_2p(s, snk, false);
                if (check_combat_end(s)) return;
            }
        }
        if (is_last_in_series) {
            int16_t ens = s.ally.powers.get(PowerId::ENSEMBLE_POWER);
            if (ens > 0) {
                s.ally.powers.set(PowerId::ENSEMBLE_POWER, static_cast<int16_t>(ens - 1));
            }
        }
    }
    if (!s.done && eff_paid >= 2) {
        int di = 0;
        while (di < s.player.discard.count && s.player.hand.count < MAX_HAND) {
            if (s.player.discard.cards[di].id == CardId::RIGHT_HAND_HAND) {
                CardInstance rhh = s.player.discard.remove_at(di);
                s.player.hand.push_back(rhh);
            } else {
                ++di;
            }
        }
    }
    if (!s.done && meta.type == CT_SKILL && (s.player.skills_played_turn % 3) == 0) {
        auto pull_make_it_so = [&](auto& pile, bool is_discard_pile) {
            int pi = 0;
            while (pi < pile.count) {
                if (pile.cards[pi].id == CardId::MAKE_IT_SO) {
                    if (s.player.hand.count < MAX_HAND) {
                        s.player.hand.push_back(pile.remove_at(pi));
                    } else if (!is_discard_pile) {
                        CardInstance mv = pile.remove_at(pi);
                        if (s.player.discard.count < MAX_PILE) s.player.discard.push_back(mv);
                    } else {
                        ++pi;
                    }
                } else {
                    ++pi;
                }
            }
        };
        pull_make_it_so(s.player.draw, false);
        pull_make_it_so(s.player.discard, true);
        pull_make_it_so(s.player.exhaust, false);
    }
}

inline void execute_card_play(
    CombatState& s,
    CardInstance c,
    int target_idx,
    bool is_auto_play,
    bool force_exhaust,
    int x_energy,
    int depth,
    int paid_cost,
    bool is_dupe,
    int stars_spent,
    bool allow_auto_choice) noexcept
{
    CardMeta meta = get_card_meta(c.id);
    meta.type = get_effective_card_type(c, meta);
    meta.target = get_combat_card_target(s, c, meta);
    bool upg = (c.flags & CF_UPGRADED) != 0;
    bool upg_no_exhaust = (upg && ((meta.meta_flags & CMF_UPG_NO_EXHAUST) != 0)) ||
                          (c.enchant_id == static_cast<uint8_t>(EnchantId::SOULS_POWER));

    // Exact sts2.dll AutoPlayCmd.PlayCardsCore (AutoPlayCmd.cs:229-238):
    // AutoPlay STILL respects Unplayable keyword and Hook.ShouldPlay!
    if (is_auto_play && is_auto_play_vetoed(s, c, meta)) {
        if (is_dupe) return; // Duplicated card (HistoryCourse) vanishes if blocked!
        const bool blocked_exhaust = force_exhaust ||
                                     (c.enchant_id == static_cast<uint8_t>(EnchantId::GOOPY)) ||
                                     (!upg_no_exhaust && (((meta.meta_flags & CMF_EXHAUST) != 0) || ((c.flags & CF_EXHAUST) != 0)));
        if (blocked_exhaust) exhaust_card(s, c, false, depth + 1);
        else s.player.discard.push_back(c);
        return;
    }

    // Capture CardPlay.Resources.EnergyValue BEFORE clearing temporary cost deltas (used by IntimidatingHelmet per replay!)
    const int eff_paid = (paid_cost >= 0) ? paid_cost : static_cast<int>(get_card_cost_in_combat(s, c));
    // Reset cost-until-played, turn-or-until-played (SneckoOil), & SetToFreeThisTurn (WhenPlayed!)
    // Exact Flatten.cs: Flatten uses SetTemporaryCostOverrideThisTurn(0) which persists across replays/redraws until EOT!
    c.cost_delta_until_played = 0;
    c.cost_delta_turn = 0;
    if (!(c.id == CardId::FLATTEN && (s.player.necro_turn_flags & NTF_OSTY_ATTACKED_TURN))) {
        c.flags &= static_cast<uint8_t>(~CF_FREE_TURN);
    c.star_free_flags &= static_cast<uint8_t>(~SFF_FREE_TURN);
    }
    // Exact sts2.dll ChainsOfBindingPower: keep Bound affliction on the card until BeforeSideTurnEnd (cannot replay same Bound card if redrawn!)
    if ((c.flags & CF_BOUND) || (c.afflictions & AFF_BOUND)) {
        s.player.bound_played_turn++;
    }
    if (s.player.powers.get(PowerId::SURROUNDED_POWER) > 0 && meta.target == TT_ANY_ENEMY && target_idx >= 0 && target_idx < s.num_enemies) {
        s.player.facing_enemy = surrounded_enemy_side(s.enemies[target_idx], target_idx);
    }

    // EnchantPlayCount (Spiral always +1, Glam +1 on first play in combat) + BaseReplayCount (HiddenGem) + SoldiersStew (Strike-tag +N Replay)
    // run BEFORE OneTwoPunch, DuplicationPower & ThrowingAxe!
    int play_count = 1 + static_cast<int>((c.enchant_flags & CEF_REPLAY_MASK) >> CEF_REPLAY_SHIFT);
    if (c.enchant_id == static_cast<uint8_t>(EnchantId::SPIRAL)) {
        play_count += 1;
    } else if (c.enchant_id == static_cast<uint8_t>(EnchantId::GLAM) && !(c.enchant_flags & CEF_USED)) {
        play_count += 1;
    }
    if (s.player.soldiers_stew_stacks > 0 && is_strike_card(c.id)) {
        play_count += static_cast<int>(s.player.soldiers_stew_stacks);
    }
    if (meta.type == CT_ATTACK) {
        int16_t otp = s.player.powers.get(PowerId::ONE_TWO_PUNCH_POWER);
        if (otp > 0) {
            s.player.powers.set(PowerId::ONE_TWO_PUNCH_POWER, static_cast<int16_t>(otp - 1));
            play_count += 1;
        }
    } else if (meta.type == CT_SKILL) {
        int16_t burst_p = s.player.powers.get(PowerId::BURST_POWER);
        if (burst_p > 0) {
            s.player.powers.set(PowerId::BURST_POWER, static_cast<int16_t>(burst_p - 1));
            play_count += 1;
        }
    }
    {
        int16_t dup_p = s.player.powers.get(PowerId::DUPLICATION_POWER);
        if (dup_p > 0) {
            s.player.powers.set(PowerId::DUPLICATION_POWER, static_cast<int16_t>(dup_p - 1));
            play_count += 1;
        }
    }
    if ((s.player.relic_mask2 & RF2_THROWING_AXE) && !(s.player.relic_flags & RRF_THROWING_AXE_USD)) {
        s.player.relic_flags |= RRF_THROWING_AXE_USD;
        play_count += 1;
    }
    // KiVersePower (v0.114.0): next Amount Wah or Cho cards played this turn play +1 extra time (Ki-only excluded!)
    if ((meta.meta_flags & (CMF_WAH | CMF_CHO)) != 0) {
        int16_t kv = s.player.powers.get(PowerId::KI_VERSE_POWER);
        if (kv > 0) {
            s.player.powers.set(PowerId::KI_VERSE_POWER, static_cast<int16_t>(kv - 1));
            play_count += 1;
        }
    }
    // Defect ModifyCardPlayCount: EchoFormPower (first Amount first-in-series plays this turn, incl. auto-plays!)
    // & SignalBoostPower (next Amount Power cards played, persists across turns!)
    {
        int16_t ef_p = s.player.powers.get(PowerId::ECHO_FORM_POWER);
        if (ef_p > 0 && static_cast<int>(s.player.first_in_series_plays_turn) < static_cast<int>(ef_p)) {
            play_count += 1;
        }
        if (s.player.first_in_series_plays_turn < 255) s.player.first_in_series_plays_turn++;
    }
    if (meta.type == CT_POWER) {
        int16_t sb_p = s.player.powers.get(PowerId::SIGNAL_BOOST_POWER);
        if (sb_p > 0) {
            s.player.powers.set(PowerId::SIGNAL_BOOST_POWER, static_cast<int16_t>(sb_p - 1));
            play_count += 1;
        }
    }
    // TagTeamPower (2P, ModifyCardPlayCount): AnyEnemy/AllEnemies Attack by OTHER player plays +extra times and removes TagTeam!
    if (s.num_players > 1 && meta.type == CT_ATTACK &&
        (meta.target == TT_ANY_ENEMY || meta.target == TT_ALL_ENEMY)) {
        const uint8_t sl = s.actor_slot & 1u;
        if (meta.target == TT_ANY_ENEMY && target_idx >= 0 && target_idx < s.num_enemies) {
            EnemyState& te = s.enemies[target_idx];
            if (te.alive && te.tag_team_extra[sl] > 0) {
                play_count += static_cast<int>(te.tag_team_extra[sl]);
                te.tag_team_extra[sl] = 0;
                if (te.tag_team_extra[sl ^ 1u] == 0) te.powers.set(PowerId::TAG_TEAM_POWER, 0);
            }
        } else if (meta.target == TT_ALL_ENEMY) {
            for (int ei = 0; ei < s.num_enemies; ++ei) {
                EnemyState& te = s.enemies[ei];
                if (te.alive && te.tag_team_extra[sl] > 0) {
                    play_count += static_cast<int>(te.tag_team_extra[sl]);
                    te.tag_team_extra[sl] = 0;
                    if (te.tag_team_extra[sl ^ 1u] == 0) te.powers.set(PowerId::TAG_TEAM_POWER, 0);
                }
            }
        }
    }
    // ImitationLearningPower (2P, BeforeCardPlayed): if alive ally has ImitationLearningPower and this is a Power card,
    // snapshot a clone to auto-play on ally right after this card finishes!
    bool queued_imitation = false;
    if (s.num_players > 1 && meta.type == CT_POWER && depth < 6 &&
        !s.ally.is_downed && s.ally.hp > 0 && s.ally.powers.get(PowerId::IMITATION_LEARNING_POWER) > 0 &&
        s.imitation_q_cnt < 4) {
        CardInstance iclone = c;
        iclone.sort_key = s.next_sort_key++;
        iclone.deck_slot = 0xFF;
        s.imitation_q_owner[s.imitation_q_cnt] = static_cast<uint8_t>(s.actor_slot ^ 1u);
        s.imitation_q_cards[s.imitation_q_cnt] = iclone;
        s.imitation_q_cnt++;
        queued_imitation = true;
    }

    bool should_exhaust = force_exhaust ||
                          (c.enchant_id == static_cast<uint8_t>(EnchantId::GOOPY)) ||
                          (!upg_no_exhaust && (((meta.meta_flags & CMF_EXHAUST) != 0) || ((c.flags & CF_EXHAUST) != 0))) ||
                          (meta.type == CT_SKILL && s.player.powers.get(PowerId::CORRUPTION_POWER) > 0);

    // Check ReboundPower, NostalgiaPower, and FeralPower BEFORE card play/replay loop starts (CardModel.cs:1295-1329)!
    bool rebound_active = (s.player.powers.get(PowerId::REBOUND_POWER) > 0);
    bool nostalgia_active = (meta.type == CT_ATTACK || meta.type == CT_SKILL) &&
                            (static_cast<int32_t>(s.player.attacks_played_turn + s.player.skills_played_turn) <
                             static_cast<int32_t>(s.player.powers.get(PowerId::NOSTALGIA_POWER)));
    bool feral_return = false;
    if (!is_dupe && meta.type == CT_ATTACK && eff_paid == 0) {
        int16_t fer = s.player.powers.get(PowerId::FERAL_POWER);
        if (fer > static_cast<int16_t>(s.player.feral_zero_atks_turn)) {
            if (s.player.feral_zero_atks_turn < 255) s.player.feral_zero_atks_turn++;
            feral_return = true;
        }
    }

    execute_card_play_replays(s, c, target_idx, is_auto_play, x_energy, depth, eff_paid, is_dupe,
                              play_count, should_exhaust, rebound_active, nostalgia_active, stars_spent, feral_return,
                              /*defer_end_turn_drain=*/queued_imitation, allow_auto_choice);
    // Drain ImitationLearningPower queued Power clone on ally BEFORE draining original caster's VoidForm end-turn (R3 P0-3 FIX)!
    if (queued_imitation && s.imitation_q_cnt > 0) {
        const uint8_t im_owner = s.imitation_q_owner[--s.imitation_q_cnt];
        const CardInstance im_card = s.imitation_q_cards[s.imitation_q_cnt];
        const bool caster_pending_end = (s.end_turn_flags & 2u) != 0;
        const uint32_t im_start_epoch = s.turn_epoch;
        s.end_turn_flags &= static_cast<uint8_t>(~2u);
        if (!s.done && s.choice.mode == CHOICE_NONE) {
            const uint8_t saved = s.actor_slot;
            set_active_player(s, im_owner);
            if (!s.player.is_downed && s.player.hp > 0) {
                int16_t ilp = s.player.powers.get(PowerId::IMITATION_LEARNING_POWER);
                if (ilp > 0 && !is_auto_play_vetoed(s, im_card, get_card_meta(im_card.id))) {
                    s.player.powers.set(PowerId::IMITATION_LEARNING_POWER, static_cast<int16_t>(ilp - 1));
                    // R6 P1-2 (Exact CIL CardCmd.AutoPlay): pass paid_cost = -1 so EnergyValue reflects card cost (IntimidatingHelmet / RightHandHand)!
                    execute_card_play(s, im_card, 0, /*is_auto_play=*/true, /*force_exhaust=*/false, 0, depth + 1, /*paid_cost=*/-1, /*is_dupe=*/true, 0);
                    check_combat_end(s);
                    if (s.choice.mode != CHOICE_NONE && s.choice.mode != CHOICE_TUTOR) {
                        s.choice_actor_slot = im_owner;
                    }
                    // Drain any VoidForm pending end-turn triggered by the imitated Power on im_owner immediately!
                    if ((s.end_turn_flags & 2u) && !(s.end_turn_flags & 1u) && !s.done && s.choice.mode == CHOICE_NONE) {
                        s.end_turn_flags &= static_cast<uint8_t>(~2u);
                        end_player_turn(s);
                    }
                }
            }
            if (s.choice.mode == CHOICE_NONE) set_active_player(s, saved);
        }
        if (caster_pending_end && !s.done && s.turn_epoch == im_start_epoch) {
            if (depth == 0 && !(s.end_turn_flags & 1u) && s.choice.mode == CHOICE_NONE) {
                end_player_turn(s);
            } else {
                s.end_turn_flags |= 2u;
            }
        }
    }
}

inline void execute_card_play_replays(
    CombatState& s,
    CardInstance c,
    int target_idx,
    bool is_auto_play,
    int x_energy,
    int depth,
    int eff_paid,
    bool is_dupe,
    int play_count,
    bool should_exhaust,
    bool rebound_active,
    bool nostalgia_active,
    int stars_spent,
    bool feral_return,
    bool defer_end_turn_drain,
    bool allow_auto_choice) noexcept
{
    const bool auto_resolve_necro = is_auto_play && (!allow_auto_choice || ((s.end_turn_flags & 1u) != 0));
    CardMeta meta = get_card_meta(c.id);
    meta.type = get_effective_card_type(c, meta);
    meta.target = get_combat_card_target(s, c, meta);
    bool upg = (c.flags & CF_UPGRADED) != 0;

    const bool has_paper_phrog = (s.player.relic_mask & RF_PAPER_PHROG) != 0;
    const int32_t strike_bonus = (meta.type == CT_ATTACK && is_strike_card(c.id))
        ? (((s.player.relic_mask & RF_STRIKE_DUMMY) ? 3 : 0) + ((s.player.event_relic_mask & ERF_FAKE_STRIKE_DUMMY) ? 1 : 0))
        : 0;
    const int32_t lighter_bonus = (meta.type == CT_ATTACK && c.enchant_id != 0 && (s.player.relic_mask2 & RF2_MYSTIC_LIGHTER)) ? 9 : 0;
    auto ts_hits = [&](int h) noexcept -> int {
        return (h > 1 && (s.player.event_relic_mask & ERF_THUMBSCREW)) ? (h + 1) : h;
    };

    int16_t rupture_deferred = 0;
    bool entered_choice = false;
    bool target_ti_died = false;

    // UnsettlingLamp RAII scope: tracks card-sourced debuffs per single play (rep == 0 finalizes RRF2_UNSETTLING_LAMP_USD
    // so subsequent replays do NOT double again!)
    struct UnsettlingLampCardGuard {
        uint8_t& flags2;
        bool prev_in_card;
        bool prev_active;
        explicit UnsettlingLampCardGuard(uint8_t& f) noexcept
            : flags2(f),
              prev_in_card((f & RRF2_IN_CARD_PLAY) != 0),
              prev_active((f & RRF2_UNSETTLING_LAMP_ACT) != 0) {
            flags2 |= RRF2_IN_CARD_PLAY;
            flags2 &= static_cast<uint8_t>(~RRF2_UNSETTLING_LAMP_ACT);
        }
        ~UnsettlingLampCardGuard() noexcept {
            if (flags2 & RRF2_UNSETTLING_LAMP_ACT) {
                flags2 &= static_cast<uint8_t>(~RRF2_UNSETTLING_LAMP_ACT);
                flags2 |= RRF2_UNSETTLING_LAMP_USD;
            }
            if (!prev_in_card) flags2 &= static_cast<uint8_t>(~RRF2_IN_CARD_PLAY);
            if (prev_active) flags2 |= RRF2_UNSETTLING_LAMP_ACT;
        }
    };

    // Exact sts2.dll CardModel.OnPlayWrapper (CardModel.cs:1329-1410):
    // EVERY replay runs BeforeCardPlayed, RecordCardPlayStarted, OnPlay, RecordCardPlayed, and AfterCardPlayed!
    // P0-2 FIX: abort replays cleanly if acting player becomes downed in 2P!
    for (int rep = 0; rep < play_count && !s.done && !s.player.is_downed && s.player.hp > 0 && !entered_choice && s.choice.mode == CHOICE_NONE; ++rep) {
        UnsettlingLampCardGuard lamp_guard(s.player.relic_flags2);
        const bool fizzle_target = (meta.target == TT_ANY_ENEMY && target_idx == -1);
        int ti = (meta.target == TT_ANY_ENEMY) ? (fizzle_target ? 0 : target_idx) : 0;
        if (meta.target == TT_ANY_ENEMY && !fizzle_target && (ti < 0 || ti >= s.num_enemies)) break;
        const uint8_t mel_death_seq_before = (c.id == CardId::MELANCHOLY) ? s.combat_death_seq : 0;
        uint8_t eid_fin_before = 0, eid_rem_before = 0, eid_rem_added = 0;

        // Recompute card stats each replay in case RazorTooth upgraded c on an earlier replay!
        upg = (c.flags & CF_UPGRADED) != 0;
        const int16_t base_dmg = upg ? meta.upg_dmg : meta.base_dmg;
        const int16_t base_blk = upg ? meta.upg_blk : meta.base_blk;
        const int16_t magic    = upg ? meta.upg_magic : meta.base_magic;
        const int32_t cannon_bonus = (meta.type == CT_ATTACK && upg && (s.player.relic_mask & RF_MINIATURE_CANNON)) ? 3 : 0;
        int32_t shiv_bonus = 0;
        if (is_shiv_card(c.id)) {
            shiv_bonus += s.player.powers.get(PowerId::ACCURACY_POWER);
            if (s.player.shivs_played_turn == 0) {
                shiv_bonus += s.player.powers.get(PowerId::PHANTOM_BLADES_POWER);
            }
        }
        bool ofa_zero_cost = (eff_paid == 0);
        if (!ofa_zero_cost && is_auto_play && eff_paid < 0 && !(meta.meta_flags & CMF_XCOST)) {
            // R4 P1-6 (Exact CIL OneForAllPower): auto-played 0-cost Attacks get +Amount too!
            const bool hc = (s.player.powers.get(PowerId::CORRUPTION_POWER) > 0);
            const bool hfa = (s.player.powers.get(PowerId::FREE_ATTACK_POWER) > 0);
            const bool hfs = (s.player.powers.get(PowerId::FREE_SKILL_POWER) > 0);
            const bool hd = (s.player.powers.get(PowerId::DAMPEN_POWER) > 0);
            const int16_t ht = s.player.powers.get(PowerId::TANGLED_POWER);
            ofa_zero_cost = (get_card_cost_fast(s, c, meta, meta.type, hc, hfa, hd, ht, hfs) == 0);
        }
        const int32_t one_for_all_bonus = (meta.type == CT_ATTACK && !(meta.meta_flags & CMF_XCOST) && ofa_zero_cost)
            ? std::max<int32_t>(0, s.player.powers.get(PowerId::ONE_FOR_ALL_POWER)) : 0;
        const int32_t atk_relic_bonus = strike_bonus + cannon_bonus + lighter_bonus + shiv_bonus + one_for_all_bonus;

        // BeforeCardPlayed: snapshot enemy StranglePower, AfterimagePower, SerpentFormPower (no self-trigger!),
        // decrement FreeAttackPower / FreeSkillPower, track StretchPower & EncorePower, and trigger IntimidatingHelmet!
        bool track_stretch = false;
        if (!s.player.stretch_in_flight && s.player.powers.get(PowerId::STRETCH_POWER) > 0 &&
            card_gains_block_for_stretch(c, meta)) {
            track_stretch = true;
            s.player.stretch_in_flight = 1;
            s.player.stretch_gave_bonus = 0;
            s.player.stretch_snap_amt = s.player.powers.get(PowerId::STRETCH_POWER);
        }
        bool track_encore = false;
        if (s.player.powers.get(PowerId::ENCORE_POWER) > 0) {
            track_encore = true;
            if (s.player.encore_in_flight < 255) s.player.encore_in_flight++;
        }
        int16_t strangle_before[MAX_ENEMIES] = {};
        int16_t oblivion_before[MAX_ENEMIES] = {};
        for (int i = 0; i < s.num_enemies && i < MAX_ENEMIES; ++i) {
            if (s.enemies[i].alive) {
                strangle_before[i] = (s.num_players > 1) ? s.enemies[i].strangle_by_slot[s.actor_slot & 1u] : s.enemies[i].powers.get(PowerId::STRANGLE_POWER);
                oblivion_before[i] = (s.num_players > 1) ? s.enemies[i].oblivion_by_slot[s.actor_slot & 1u] : s.enemies[i].powers.get(PowerId::OBLIVION_POWER);
            }
        }
        const int16_t afterimage_before = s.player.powers.get(PowerId::AFTERIMAGE_POWER);
        const int16_t serpent_before = s.player.powers.get(PowerId::SERPENT_FORM_POWER);
        const int16_t storm_before = (meta.type == CT_POWER) ? s.player.powers.get(PowerId::STORM_POWER) : 0;
        const int16_t subroutine_before = (meta.type == CT_POWER) ? s.player.powers.get(PowerId::SUBROUTINE_POWER) : 0;
        const uint8_t monologue_snap = s.player.monologue_inst_cnt;
        {
            // TheSealedThronePower (BeforeCardPlayed): Gain Amount Stars before card OnPlay executes!
            int16_t tst = s.player.powers.get(PowerId::THE_SEALED_THRONE_POWER);
            if (tst > 0 && !s.done) {
                gain_stars(s, tst, depth + 1);
                if (check_combat_end(s)) return;
            }
        }
        if (is_card_ethereal(c, meta)) {
            int16_t vp = s.player.powers.get(PowerId::VEILPIERCER_POWER);
            if (vp > 0) {
                s.player.powers.set(PowerId::VEILPIERCER_POWER, static_cast<int16_t>(vp - 1));
            }
            int16_t soa = s.player.powers.get(PowerId::SPIRIT_OF_ASH_POWER);
            if (soa > 0) {
                gain_player_block(s, soa, false);
                if (check_combat_end(s)) return;
            }
        }
        {
            // DanseMacabrePower.cs:161 uses raw EnergyXValue (eff_paid before ChemicalX +2), NOT ModifyXValue!
            int16_t dm = s.player.powers.get(PowerId::DANSE_MACABRE_POWER);
            if (dm > 0 && eff_paid >= 2) {
                gain_player_block(s, dm, false);
                if (check_combat_end(s)) return;
            }
        }
        if (meta.type == CT_ATTACK) {
            int16_t fa = s.player.powers.get(PowerId::FREE_ATTACK_POWER);
            if (fa > 0) {
                s.player.powers.set(PowerId::FREE_ATTACK_POWER, static_cast<int16_t>(fa - 1));
            }
        } else if (meta.type == CT_SKILL) {
            int16_t fs = s.player.powers.get(PowerId::FREE_SKILL_POWER);
            if (fs > 0) {
                s.player.powers.set(PowerId::FREE_SKILL_POWER, static_cast<int16_t>(fs - 1));
            }
        } else if (meta.type == CT_POWER) {
            int16_t fp = s.player.powers.get(PowerId::FREE_POWER_POWER);
            if (fp > 0) {
                s.player.powers.set(PowerId::FREE_POWER_POWER, static_cast<int16_t>(fp - 1));
            }
        }
        if ((s.player.relic_mask & RF_INTIMIDATING_HELMET) && eff_paid >= 2) {
            gain_player_block(s, 4, false);
            if (check_combat_end(s)) return;
        }

        // SlowPower uses total cards played by all players since Enemy turn start (R7 P1-3); GoldAxe uses cards_played_combat!
        const uint16_t cards_before_play = s.player.cards_played_turn;
        const uint16_t slow_cards_before = (s.num_players > 1)
            ? std::max<uint16_t>(s.slow_cards_played_since_enemy, static_cast<uint16_t>(s.player.cards_played_turn + s.ally.cards_played_turn))
            : cards_before_play;
        const uint8_t  cards_combat_before = s.player.cards_played_combat;
        s.player.cards_played_turn++;
        if (s.slow_cards_played_since_enemy < 60000) s.slow_cards_played_since_enemy++;
        if (s.player.cards_played_combat < 255) s.player.cards_played_combat++;
        if (!is_auto_play && s.player.manual_cards_played_turn < 255) s.player.manual_cards_played_turn++;
        // RecordCardPlayStarted: Fool Melody play ordinal, per-epoch counters & start snapshot (exact MelodyCmd.Walk v0.115.0!)
        const uint16_t cur_play_ordinal = ++s.player.melody_play_ordinal;
        uint8_t melody_snap = static_cast<uint8_t>(std::min<uint8_t>(15, s.player.melody_reset_epoch) << 4);
        if (meta.meta_flags & CMF_WAH) {
            if (s.player.wah_started_turn == 0) melody_snap |= 1u;
            if (s.player.wah_started_turn < 255) s.player.wah_started_turn++;
            if (s.player.first_wah_ordinal == 0) s.player.first_wah_ordinal = cur_play_ordinal;
        }
        if (meta.meta_flags & CMF_CHO) {
            if (s.player.cho_started_turn == 0) melody_snap |= 2u;
            if (s.player.cho_started_turn < 255) s.player.cho_started_turn++;
            if (s.player.first_cho_ordinal == 0) s.player.first_cho_ordinal = cur_play_ordinal;
        }
        if (meta.meta_flags & CMF_KI) {
            if (s.player.ki_started_turn == 0) melody_snap |= 4u;
            if (s.player.ki_started_turn < 255) s.player.ki_started_turn++;
            if (s.player.first_ki_ordinal == 0) s.player.first_ki_ordinal = cur_play_ordinal;
        }
        if (melodies_this_turn(s.player) >= 3) melody_snap |= 8u;
        bool rep_juggling_trigger = false;
        if (meta.type == CT_ATTACK) {
            s.player.attacks_played_turn++;
            if (s.player.attacks_started_turn < 255) s.player.attacks_started_turn++;
            if (eff_paid == 0 && s.player.powers.get(PowerId::FERAL_POWER) == 0 && s.player.feral_zero_atks_turn < 255) {
                s.player.feral_zero_atks_turn++;
            }
            if (s.player.powers.get(PowerId::JUGGLING_POWER) > 0) {
                s.player.juggling_attacks++;
                if (s.player.juggling_attacks == 3) rep_juggling_trigger = true;
            }
        }
        const bool is_lethality_first = (meta.type == CT_ATTACK && s.player.attacks_started_turn == 1 &&
                                         s.player.powers.get(PowerId::LETHALITY_POWER) > 0);
        const bool is_hang_card = (c.id == CardId::HANG);
        // BeforeCardPlayed: PenNib (10th attack play/replay deals 2x powered attack dmg ONLY for that single play!)
        bool pen_nib_double = false;
        if (meta.type == CT_ATTACK && (s.player.relic_mask & RF_PEN_NIB)) {
            s.player.pen_nib_ctr = static_cast<uint8_t>((s.player.pen_nib_ctr + 1) % 10);
            if (s.player.pen_nib_ctr == 0) pen_nib_double = true;
        }

        const bool gigant_triple = (meta.type == CT_ATTACK &&
                                    s.player.powers.get(PowerId::GIGANTIFICATION_POWER) > 0);
        bool did_osty_attack_hit = false;

        // Clear per-card hit flags (bits 1 & 2) before resolving card hits
        for (int i = 0; i < s.num_enemies; ++i) s.enemies[i].hit_this_turn &= 1;

        const bool is_sovereign_blade = (c.id == CardId::SOVEREIGN_BLADE);
        const bool vitruvian_double = is_minion_card(c.id) && ((s.player.regent_relic_mask & RGF_VITRUVIAN_MINION) != 0);

        bool gained_card_block = false;
        auto do_card_block = [&](int32_t raw_blk) -> int32_t {
            if (track_stretch && s.player.stretch_snap_amt > 0) s.player.stretch_gave_bonus = 1;
            int32_t b = calc_card_block(s, raw_blk + calc_enchant_block_add(c), is_defend_card(c.id), /*is_live_preview=*/false, track_stretch, vitruvian_double);
            if (b > 0) {
                gain_player_block(s, b, true);
                gained_card_block = true;
            }
            return b;
        };

        bool did_attack_hit = false;
        const bool is_epic_ret = (c.id == CardId::EPIC_RETRIEVAL);
        const int epic_ret_e = is_epic_ret ? static_cast<int>(magic) : 0;
        const bool is_wah_ham = (c.id == CardId::WAH_HAMMER);
        auto do_single_atk = [&](int idx, int32_t raw_dmg, int32_t* out_total_dmg = nullptr, bool* out_died = nullptr) -> bool {
            if (out_total_dmg) *out_total_dmg = 0;
            if (out_died) *out_died = false;
            if (fizzle_target || idx < 0 || !s.enemies[idx].alive) return false;
            if (meta.target == TT_ANY_ENEMY && idx == ti && target_ti_died) return false;
            did_attack_hit = true;
            // Enemy ThornsPower (BeforeDamageReceived, cardSource==null -> immediate Rupture!): fires BEFORE attack damage!
            int16_t thorns = s.enemies[idx].powers.get(PowerId::THORNS_POWER);
            if (thorns > 0 && s.player.hp > 0) {
                deal_damage_to_player(s, thorns, false, false, nullptr, nullptr);
                if (s.player.hp <= 0 || !s.enemies[idx].alive) return false;
            }
            const bool tgt_imp = (s.enemies[idx].impaled_arrows > 0);
            const double kf_mult = (s.num_players > 1 && s.enemies[idx].knockdown_flanking_mult[s.actor_slot & 1u] > 1)
                ? static_cast<double>(s.enemies[idx].knockdown_flanking_mult[s.actor_slot & 1u]) : 1.0;
            int32_t d = calc_attack_damage_f(calc_enchant_attack_base(raw_dmg, c) + static_cast<double>(atk_relic_bonus), s.player.powers, s.enemies[idx].powers, true, false, slow_cards_before, false, has_paper_phrog, pen_nib_double, gigant_triple, false, false, 0, tgt_imp, is_wah_ham, /*ignore_quietus=*/false, /*is_osty_atk=*/false, is_lethality_first, is_hang_card, /*undying_sigil_half=*/false, is_sovereign_blade, vitruvian_double, kf_mult);
            bool hit_died = false;
            bool killed = deal_damage_to_enemy_ex(s, idx, d, /*is_attack=*/true, &hit_died, /*unblockable=*/false, out_total_dmg, false, is_epic_ret, epic_ret_e);
            if (out_died) *out_died = hit_died;
            if (hit_died && meta.target == TT_ANY_ENEMY && idx == ti) target_ti_died = true;
            return killed;
        };

        auto do_osty_atk = [&](int idx, int32_t raw_dmg, int num_hits = 1) -> bool {
            if (!s.player.osty_alive || num_hits <= 0) return false;
            if (fizzle_target || idx < 0 || idx >= s.num_enemies || !s.enemies[idx].alive ||
                (meta.target == TT_ANY_ENEMY && idx == ti && target_ti_died)) {
                // AttackCommand.cs:139,193-197: Osty attack on a dead target on replay still fires AfterAttack (BoneFlute + Rattle/Flatten)!
                if (!s.done && s.player.hp > 0) on_osty_attack_finished(s);
                return false;
            }
            const int eff_hits = ts_hits(num_hits);
            bool any_killed = false;
            bool ran_any = false;
            for (int h = 0; h < eff_hits && !s.done && s.player.hp > 0 && s.player.osty_alive; ++h) {
                if (!s.enemies[idx].alive) break;
                if (meta.target == TT_ANY_ENEMY && idx == ti && target_ti_died) break;
                ran_any = true;
                did_osty_attack_hit = true;
                int16_t thorns = s.enemies[idx].powers.get(PowerId::THORNS_POWER);
                if (thorns > 0 && s.player.osty_alive) {
                    deal_damage_to_osty(s, thorns);
                    if (!s.enemies[idx].alive || s.done) break;
                }
                const bool tgt_imp = (s.enemies[idx].impaled_arrows > 0);
                // R7 P1-5 (Exact CIL Knockdown/Flanking): Osty (dealer != Owner.Creature) receives BOTH players' multipliers!
                double kf_mult = 1.0;
                if (s.num_players > 1) {
                    if (s.enemies[idx].knockdown_flanking_mult[0] > 1) kf_mult *= static_cast<double>(s.enemies[idx].knockdown_flanking_mult[0]);
                    if (s.enemies[idx].knockdown_flanking_mult[1] > 1) kf_mult *= static_cast<double>(s.enemies[idx].knockdown_flanking_mult[1]);
                }
                int32_t d = calc_attack_damage_f(
                    calc_enchant_attack_base(raw_dmg, c) + static_cast<double>(cannon_bonus + lighter_bonus + one_for_all_bonus),
                    s.player.powers, s.enemies[idx].powers,
                    true, false, slow_cards_before, false,
                    has_paper_phrog, pen_nib_double, gigant_triple, false,
                    false, 0, tgt_imp, false, /*ignore_quietus=*/false,
                    /*is_osty_atk=*/true, is_lethality_first, false, false, false, false, kf_mult);
                bool hit_died = false;
                if (deal_damage_to_enemy_ex(s, idx, d, /*is_attack=*/true, &hit_died, /*unblockable=*/false, nullptr, /*is_doom_kill=*/false, /*is_epic_retrieval=*/false, /*epic_energy=*/0, /*is_osty_atk=*/true)) {
                    any_killed = true;
                }
                if (hit_died && meta.target == TT_ANY_ENEMY && idx == ti) target_ti_died = true;
            }
            if (ran_any && !s.done) on_osty_attack_finished(s);
            return any_killed;
        };

        auto do_osty_aoe_atk = [&](int32_t raw_dmg) {
            if (!s.player.osty_alive) return;
            const int snap_n = std::min<int>(s.num_enemies, MAX_ENEMIES);
            uint8_t snap_alive[MAX_ENEMIES] = {};
            bool any_target = false;
            for (int i = 0; i < snap_n; ++i) {
                if (s.enemies[i].alive) { snap_alive[i] = 1; any_target = true; }
            }
            if (!any_target) return;
            did_osty_attack_hit = true;
            for (int i = 0; i < snap_n && !s.done && s.player.hp > 0; ++i) {
                if (!snap_alive[i] || !s.enemies[i].alive) continue;
                int16_t thorns = s.enemies[i].powers.get(PowerId::THORNS_POWER);
                if (thorns > 0 && s.player.osty_alive) {
                    deal_damage_to_osty(s, thorns);
                    if (s.done) break;
                    if (!s.enemies[i].alive) { snap_alive[i] = 0; continue; }
                }
                const bool tgt_imp = (s.enemies[i].impaled_arrows > 0);
                // R7 P1-5 (Exact CIL Knockdown/Flanking): Osty (dealer != Owner.Creature) receives BOTH players' multipliers!
                double kf_mult = 1.0;
                if (s.num_players > 1) {
                    if (s.enemies[i].knockdown_flanking_mult[0] > 1) kf_mult *= static_cast<double>(s.enemies[i].knockdown_flanking_mult[0]);
                    if (s.enemies[i].knockdown_flanking_mult[1] > 1) kf_mult *= static_cast<double>(s.enemies[i].knockdown_flanking_mult[1]);
                }
                int32_t d = calc_attack_damage_f(
                    calc_enchant_attack_base(raw_dmg, c) + static_cast<double>(cannon_bonus + lighter_bonus + one_for_all_bonus),
                    s.player.powers, s.enemies[i].powers,
                    true, false, slow_cards_before, false,
                    has_paper_phrog, pen_nib_double, gigant_triple, false,
                    false, 0, tgt_imp, false, /*ignore_quietus=*/false,
                    /*is_osty_atk=*/true, is_lethality_first, false, false, false, false, kf_mult);
                bool hit_died = false;
                deal_damage_to_enemy_ex(s, i, d, /*is_attack=*/true, &hit_died, /*unblockable=*/false, nullptr, /*is_doom_kill=*/false, /*is_epic_retrieval=*/false, /*epic_energy=*/0, /*is_osty_atk=*/true);
                if (hit_died) snap_alive[i] = 0;
            }
            if (!s.done) on_osty_attack_finished(s);
        };

        auto do_arrow_shot = [&](int idx, int32_t raw_dmg, int num_hits, bool is_heavy_shot = false, bool is_rain_shot = false, int32_t* out_sum_total = nullptr) -> bool {
            if (out_sum_total) *out_sum_total = 0;
            if (fizzle_target || idx < 0 || idx >= s.num_enemies || !s.enemies[idx].alive || (s.enemies[idx].flags & EF_REVIVING)) return false;
            if (meta.target == TT_ANY_ENEMY && idx == ti && target_ti_died) return false;
            ensure_arrow_slot_for_shoot(s, c.id);
            if (s.player.arrow_slots_avail == 0) {
                on_arrow_shot_hook(s, false);
                return false;
            }
            s.player.arrow_slots_avail--;
            on_arrow_shot_hook(s, true);
            if (!s.enemies[idx].alive || (s.enemies[idx].flags & EF_REVIVING) || s.done) {
                // Arrow was shot -> consume any ShowOffPower latched via AfterArrowShot (ShowOffPower.AfterCardPlayed fallback)
                s.player.showoff_count = 0;
                s.player.powers.set(PowerId::SHOW_OFF_POWER, 0);
                if (s.player.arrow_slots_avail < s.player.arrow_slots_total) s.player.arrow_slots_avail++;
                return false;
            }
            const uint8_t prev_in_shot = s.player.in_arrow_shot_attack;
            s.player.in_arrow_shot_attack = 1;
            const int16_t aim_snap = s.player.powers.get(PowerId::AIM_POWER);
            const int32_t aim_add = static_cast<int32_t>(aim_snap) * (is_heavy_shot ? (upg ? 4 : 3) : 1);
            int32_t sum_tot = 0;
            bool shot_killed_target = false;
            const int eff_hits = ts_hits(num_hits);
            for (int h = 0; h < eff_hits && !s.done && s.player.hp > 0; ++h) {
                if (!s.enemies[idx].alive || (s.enemies[idx].flags & EF_REVIVING)) break;
                if (meta.target == TT_ANY_ENEMY && idx == ti && target_ti_died) break;
                did_attack_hit = true;
                int16_t thorns = s.enemies[idx].powers.get(PowerId::THORNS_POWER);
                if (thorns > 0 && s.player.hp > 0) {
                    deal_damage_to_player(s, thorns, false, false, nullptr, nullptr);
                    if (s.player.hp <= 0 || !s.enemies[idx].alive) break;
                }
                const bool tgt_imp = (s.enemies[idx].impaled_arrows > 0);
                const double kf_mult = (s.num_players > 1 && s.enemies[idx].knockdown_flanking_mult[s.actor_slot & 1u] > 1)
                    ? static_cast<double>(s.enemies[idx].knockdown_flanking_mult[s.actor_slot & 1u]) : 1.0;
                int32_t d = calc_attack_damage_f(
                    calc_enchant_attack_base(raw_dmg, c) + static_cast<double>(atk_relic_bonus),
                    s.player.powers, s.enemies[idx].powers,
                    true, false, slow_cards_before, false,
                    has_paper_phrog, pen_nib_double, gigant_triple, false,
                    /*is_from_arrow=*/true, aim_add, tgt_imp, false, false, false, false, false, false, false, false, kf_mult);
                bool hit_died = false;
                int32_t htot = 0;
                deal_damage_to_enemy_ex(s, idx, d, /*is_attack=*/true, &hit_died, /*unblockable=*/false, &htot);
                sum_tot += htot;
                if (hit_died && !(s.enemies[idx].flags & EF_ABOUT_TO_BLOW)) shot_killed_target = true;
                if (hit_died && meta.target == TT_ANY_ENEMY && idx == ti) target_ti_died = true;
            }
            // Consume AimPower (amount snapped before attack), QuietusPower, and target DislikeYouPower (v0.115.0)
            // right after primary arrow hits (BEFORE RainShot splash!)
            if (aim_snap > 0) {
                int16_t cur_aim = s.player.powers.get(PowerId::AIM_POWER);
                s.player.powers.set(PowerId::AIM_POWER, static_cast<int16_t>(std::max<int>(0, static_cast<int>(cur_aim) - static_cast<int>(aim_snap))));
            }
            s.player.powers.set(PowerId::QUIETUS_POWER, 0);
            s.enemies[idx].powers.set(PowerId::DISLIKE_YOU_POWER, 0);
            if (out_sum_total) *out_sum_total = sum_tot;
            if (is_rain_shot && !s.done) {
                // RainShot.cs:58-77: splash sum_tot as powered ValueProp.Move attack even if sum_tot == 0 (triggers Thorns/CurlUp/Impaled!)
                const int snap_n = std::min<int>(s.num_enemies, MAX_ENEMIES);
                uint8_t snap_other[MAX_ENEMIES] = {};
                for (int i = 0; i < snap_n; ++i) {
                    if (i != idx && s.enemies[i].alive && !(s.enemies[i].flags & EF_REVIVING)) snap_other[i] = 1;
                }
                for (int i = 0; i < snap_n && !s.done && s.player.hp > 0; ++i) {
                    if (snap_other[i] && s.enemies[i].alive && !(s.enemies[i].flags & EF_REVIVING)) {
                        int16_t th = s.enemies[i].powers.get(PowerId::THORNS_POWER);
                        if (th > 0 && s.player.hp > 0) {
                            deal_damage_to_player(s, th, false, false, nullptr, nullptr);
                            if (s.player.hp <= 0 || !s.enemies[i].alive) continue;
                        }
                        deal_damage_to_enemy_ex(s, i, sum_tot, /*is_attack=*/true);
                    }
                }
            }
            // ShowOffPower.AfterAttack (v0.115.0): consume ALL active ShowOffPower instances after Shot finishes
            // (even on non-kill, and strictly BEFORE ExplosiveArrowsPower!)
            s.player.in_arrow_shot_attack = prev_in_shot;
            s.player.showoff_count = 0;
            s.player.powers.set(PowerId::SHOW_OFF_POWER, 0);
            if (!s.done) {
                on_enemy_impaled_by_arrow(s, idx, depth, shot_killed_target);
            } else {
                // Combat ended from the arrow hit itself -> retrieve arrow cleanly
                if (s.player.arrow_slots_avail < s.player.arrow_slots_total) s.player.arrow_slots_avail++;
            }
            return true;
        };

        // Snapshot alive enemies PER HIT (exact AttackCommand.cs:233-289): within a single hit wave,
        // death-spawners (PhrogParasite/Axebot/GremlinMerc) cannot absorb that same hit, while
        // subsequent hits (Whirlwind/Conflagration h>=1) DO re-query newly spawned alive enemies!
        auto do_aoe_atk = [&](int32_t raw_dmg, int hits = 1) {
            if (hits <= 0) return;
            for (int h = 0; h < hits && !s.done; ++h) {
                int snap_n = std::min<int>(s.num_enemies, MAX_ENEMIES);
                uint8_t snap_alive[MAX_ENEMIES] = {};
                bool any_target = false;
                for (int i = 0; i < snap_n; ++i) {
                    if (s.enemies[i].alive) { snap_alive[i] = 1; any_target = true; }
                }
                if (!any_target) break;
                did_attack_hit = true;
                for (int i = 0; i < snap_n && !s.done && s.player.hp > 0; ++i) {
                    if (!snap_alive[i] || !s.enemies[i].alive) continue;
                    int16_t thorns = s.enemies[i].powers.get(PowerId::THORNS_POWER);
                    if (thorns > 0 && s.player.hp > 0) {
                        deal_damage_to_player(s, thorns, false, false, nullptr, nullptr);
                        if (s.player.hp <= 0) break;
                        if (!s.enemies[i].alive) { snap_alive[i] = 0; continue; }
                    }
                    const bool tgt_imp = (s.enemies[i].impaled_arrows > 0);
                    const double kf_mult = (s.num_players > 1 && s.enemies[i].knockdown_flanking_mult[s.actor_slot & 1u] > 1)
                        ? static_cast<double>(s.enemies[i].knockdown_flanking_mult[s.actor_slot & 1u]) : 1.0;
                    int32_t d = calc_attack_damage_f(calc_enchant_attack_base(raw_dmg, c) + static_cast<double>(atk_relic_bonus), s.player.powers, s.enemies[i].powers, true, false, slow_cards_before, false, has_paper_phrog, pen_nib_double, gigant_triple, false, false, 0, tgt_imp, false, /*ignore_quietus=*/false, /*is_osty_atk=*/false, is_lethality_first, false, /*undying_sigil_half=*/false, is_sovereign_blade, vitruvian_double, kf_mult);
                    bool hit_died = false;
                    deal_damage_to_enemy_ex(s, i, d, /*is_attack=*/true, &hit_died, /*unblockable=*/false, nullptr);
                    if (hit_died) snap_alive[i] = 0;
                }
            }
        };

        switch (c.id) {
            // ---------- Basic / Token / Status ----------
            case CardId::STRIKE_IRONCLAD:
            case CardId::BLUDGEON:
            case CardId::GIANT_ROCK:
                do_single_atk(ti, base_dmg);
                break;

            case CardId::DEFEND_IRONCLAD:
            case CardId::IMPERVIOUS:
                do_card_block(base_blk);
                break;

            case CardId::LUMINESCE:
                s.player.energy = static_cast<int8_t>(std::min<int32_t>(99, static_cast<int32_t>(s.player.energy) + magic));
                break;

            case CardId::SLIMED:
                draw_cards(s, magic, false, depth + 1);
                should_exhaust = true;
                break;

            case CardId::FRANTIC_ESCAPE:
                c.misc++; // Permanently increases cost by +1
                for (int i = 0; i < s.num_enemies; ++i) {
                    if (!s.enemies[i].alive) continue;
                    if (s.num_players > 1) {
                        const uint8_t sl = s.actor_slot & 1u;
                        if (s.enemies[i].sandpit_by_slot[sl] > 0) {
                            s.enemies[i].sandpit_by_slot[sl]++;
                            int16_t min_sp = 0;
                            for (uint8_t ps = 0; ps < 2; ++ps) {
                                const PlayerState& lp = get_logical_player(s, ps);
                                if (!lp.is_downed && lp.hp > 0 && s.enemies[i].sandpit_by_slot[ps] > 0 &&
                                    (min_sp == 0 || s.enemies[i].sandpit_by_slot[ps] < min_sp)) {
                                    min_sp = s.enemies[i].sandpit_by_slot[ps];
                                }
                            }
                            s.enemies[i].powers.set(PowerId::SANDPIT_POWER, min_sp);
                        }
                    } else if (s.enemies[i].powers.get(PowerId::SANDPIT_POWER) > 0) {
                        s.enemies[i].powers.add(PowerId::SANDPIT_POWER, 1);
                    }
                }
                break;

            case CardId::BECKON:
            case CardId::ENTHRALLED:
                break; // Playable (Beckon=1E avoids 6 HP loss; Enthralled=2E removes forced-play lock)

            case CardId::TOXIC:
            case CardId::DEBRIS:
            case CardId::SPORE_MIND:
                should_exhaust = true;
                break;

            // ---------- Attacks ----------
            case CardId::ANGER: {
                do_single_atk(ti, base_dmg);
                if (!s.done) {
                    CardInstance copy = c;
                    copy.sort_key = s.next_sort_key++;
                    copy.deck_slot = 0xFF;
                    s.player.discard.push_back(copy);
                    on_card_generated_by_player(s, depth + 1);
                }
                break;
            }
            case CardId::ASHEN_STRIKE: {
                int32_t d = base_dmg + magic * static_cast<int32_t>(s.player.exhaust.count);
                do_single_atk(ti, d);
                break;
            }
            case CardId::BASH:
            case CardId::BREAK_ID: {
                do_single_atk(ti, base_dmg);
                if (!target_ti_died && s.enemies[ti].alive) {
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::VULNERABLE_POWER, magic, true, false, depth);
                }
                break;
            }
            case CardId::BODY_SLAM: {
                do_single_atk(ti, s.player.block);
                break;
            }
            case CardId::BREAKTHROUGH: {
                deal_damage_to_player(s, magic, true, false, nullptr, &rupture_deferred);
                if (s.player.hp > 0) do_aoe_atk(base_dmg, 1);
                break;
            }
            case CardId::BULLY: {
                int32_t vuln = s.enemies[ti].powers.get(PowerId::VULNERABLE_POWER);
                do_single_atk(ti, base_dmg + magic * vuln);
                break;
            }
            case CardId::CINDER: {
                do_single_atk(ti, base_dmg);
                if (s.player.hand.count > 0) {
                    int idx = s.card_select_rng.next_int(s.player.hand.count);
                    CardInstance ex = s.player.hand.remove_at(idx);
                    exhaust_card(s, ex, false, depth + 1);
                }
                break;
            }
            case CardId::CONFLAGRATION: {
                do_aoe_atk(base_dmg, ts_hits(magic));
                break;
            }
            case CardId::DISMANTLE: {
                int hits = ts_hits((s.enemies[ti].powers.get(PowerId::VULNERABLE_POWER) > 0) ? magic : 1);
                for (int h = 0; h < hits && s.enemies[ti].alive; ++h)
                    do_single_atk(ti, base_dmg);
                break;
            }
            case CardId::FEED: {
                bool killed = do_single_atk(ti, base_dmg);
                if (killed) {
                    s.player.max_hp = static_cast<int16_t>(s.player.max_hp + magic);
                    s.player.hp = static_cast<int16_t>(s.player.hp + magic);
                    update_red_skull(s);
                }
                break;
            }
            case CardId::FIEND_FIRE: {
                // Snapshot initial hand sort_keys and exhaust one-by-one while in hand (respects MAX_HAND=10 with DarkEmbrace!)
                uint16_t snap_sk[MAX_HAND];
                int cnt = s.player.hand.count;
                for (int k = 0; k < cnt; ++k) snap_sk[k] = s.player.hand.cards[k].sort_key;
                int ex_cnt = 0;
                for (int k = 0; k < cnt; ++k) {
                    int pos = -1;
                    for (int hi = 0; hi < s.player.hand.count; ++hi) {
                        if (s.player.hand.cards[hi].sort_key == snap_sk[k]) { pos = hi; break; }
                    }
                    if (pos >= 0) {
                        CardInstance ex = s.player.hand.remove_at(pos);
                        exhaust_card(s, ex, false, depth + 1);
                        ex_cnt++;
                    }
                }
                int ff_hits = ts_hits(ex_cnt);
                for (int h = 0; h < ff_hits && s.enemies[ti].alive; ++h)
                    do_single_atk(ti, base_dmg);
                break;
            }
            case CardId::FIGHT_ME: {
                int fm_hits = ts_hits(2);
                for (int h = 0; h < fm_hits && !target_ti_died && s.enemies[ti].alive; ++h)
                    do_single_atk(ti, base_dmg);
                apply_power_ex(s, s.player.powers, PowerId::STRENGTH_POWER, magic, true, false, depth);
                if (!target_ti_died && s.enemies[ti].alive)
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::STRENGTH_POWER, 1, true, false, depth);
                break;
            }
            case CardId::HEADBUTT: {
                do_single_atk(ti, base_dmg);
                if (!s.done && !s.player.is_downed && s.player.hp > 0 && s.player.discard.count > 0) {
                    if (is_auto_play) {
                        CardInstance mv = s.player.discard.remove_at(0);
                        // Put on top of draw pile (index 0)
                        if (s.player.draw.count < MAX_PILE) {
                            for (int k = s.player.draw.count; k > 0; --k)
                                s.player.draw.cards[k] = s.player.draw.cards[k - 1];
                            s.player.draw.cards[0] = mv;
                            s.player.draw.count++;
                        }
                    } else {
                        s.choice.mode = CHOICE_HEADBUTT_DISCARD;
                        s.choice.pending_draw = 0;
                        s.choice.pending_str = 0;
                        s.choice.pending_exhaust = should_exhaust ? 1 : 0;
                        s.choice.pending_rupture_str = rupture_deferred;
                        s.choice.pending_card = c;
                        s.choice.num_candidates = static_cast<uint8_t>(std::min<int>(MAX_CHOICE_CANDS, s.player.discard.count));
                        for (uint8_t k = 0; k < s.choice.num_candidates; ++k) s.choice.candidates[k] = k;
                        entered_choice = true;
                    }
                }
                break;
            }
            case CardId::HEMOKINESIS: {
                deal_damage_to_player(s, magic, true, false, nullptr, &rupture_deferred);
                if (s.player.hp > 0) do_single_atk(ti, base_dmg);
                break;
            }
            case CardId::HOWL_FROM_BEYOND: {
                do_aoe_atk(base_dmg, 1);
                break;
            }
            case CardId::IRON_WAVE: {
                do_card_block(base_blk);
                do_single_atk(ti, base_dmg);
                break;
            }
            case CardId::MANGLE: {
                do_single_atk(ti, base_dmg);
                if (!target_ti_died && s.enemies[ti].alive)
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::MANGLE_POWER, magic, true, false, depth);
                break;
            }
            case CardId::MOLTEN_FIST: {
                do_single_atk(ti, base_dmg);
                if (!target_ti_died && s.enemies[ti].alive) {
                    int16_t v = s.enemies[ti].powers.get(PowerId::VULNERABLE_POWER);
                    if (v > 0) apply_power_ex(s, s.enemies[ti].powers, PowerId::VULNERABLE_POWER, v, true, false, depth);
                }
                break;
            }
            case CardId::PACTS_END: {
                if (s.player.exhaust.count >= magic) do_aoe_atk(base_dmg, 1);
                break;
            }
            case CardId::PERFECTED_STRIKE: {
                int strikes = count_strikes_in_combat(s, true);
                do_single_atk(ti, base_dmg + magic * strikes);
                break;
            }
            case CardId::PILLAGE: {
                do_single_atk(ti, base_dmg);
                CardType drawn;
                int pguard = 0;
                do {
                    drawn = draw_one_card_return_type(s, depth + 1);
                } while (drawn == CT_ATTACK && s.player.hand.count < MAX_HAND && !s.done && ++pguard < 25);
                break;
            }
            case CardId::POMMEL_STRIKE: {
                do_single_atk(ti, base_dmg);
                draw_cards(s, magic, false, depth + 1);
                break;
            }
            case CardId::RAMPAGE: {
                do_single_atk(ti, base_dmg + c.misc);
                c.misc = static_cast<int16_t>(c.misc + magic);
                break;
            }
            case CardId::SETUP_STRIKE: {
                do_single_atk(ti, base_dmg);
                apply_power_ex(s, s.player.powers, PowerId::SETUP_STRIKE_POWER, magic, true, false, depth);
                break;
            }
            case CardId::SPITE: {
                int hits = ts_hits(s.player.lost_hp_this_turn ? magic : 1);
                for (int h = 0; h < hits && s.enemies[ti].alive; ++h)
                    do_single_atk(ti, base_dmg);
                break;
            }
            case CardId::STOMP: {
                do_aoe_atk(base_dmg, 1);
                break;
            }
            case CardId::SWORD_BOOMERANG: {
                int sb_hits = ts_hits(magic);
                for (int h = 0; h < sb_hits; ++h) {
                    int rt = pick_random_alive_enemy(s);
                    if (rt < 0) break;
                    do_single_atk(rt, base_dmg);
                }
                break;
            }
            case CardId::TEAR_ASUNDER: {
                int hits = ts_hits(1 + static_cast<int>(s.player.times_damaged_combat));
                for (int h = 0; h < hits && s.enemies[ti].alive; ++h)
                    do_single_atk(ti, base_dmg);
                break;
            }
            case CardId::THRASH: {
                int th_hits = ts_hits(magic);
                for (int h = 0; h < th_hits && s.enemies[ti].alive; ++h)
                    do_single_atk(ti, base_dmg + c.misc);
                // Consume VigorPower immediately after Thrash's AttackCommand (AfterAttack) BEFORE evaluating exhausted Attack!
                if (s.player.powers.get(PowerId::VIGOR_POWER) > 0) {
                    s.player.powers.set(PowerId::VIGOR_POWER, 0);
                }
                // Exhaust random Attack in hand and add its effective damage to Thrash
                int atk_idx[MAX_HAND];
                int atk_cnt = 0;
                for (int i = 0; i < s.player.hand.count; ++i) {
                    const CardInstance& hc = s.player.hand.cards[i];
                    if (get_effective_card_type(hc, get_card_meta(hc.id)) == CT_ATTACK)
                        atk_idx[atk_cnt++] = i;
                }
                if (atk_cnt > 0) {
                    int pick = atk_idx[s.card_select_rng.next_int(atk_cnt)];
                    CardInstance ex = s.player.hand.remove_at(pick);
                    const CardMeta em = get_card_meta(ex.id);
                    bool e_upg = (ex.flags & CF_UPGRADED) != 0;
                    int32_t raw_d = (ex.id == CardId::MAD_SCIENCE && (ex.misc & 0x4000))
                        ? (ex.misc & 0xFF)
                        : ((e_upg ? em.upg_dmg : em.base_dmg) + ex.misc);
                    if (ex.id == CardId::BODY_SLAM) raw_d = s.player.block;
                    else if (ex.id == CardId::DINGY_DAGGER) raw_d = dingy_dagger_damage(ex);
                    else if (ex.id == CardId::ASHEN_STRIKE) raw_d += (e_upg ? 4 : 3) * s.player.exhaust.count;
                    else if (ex.id == CardId::PERFECTED_STRIKE) raw_d += (e_upg ? 3 : 2) * count_strikes_in_combat(s, is_strike_card(ex.id));
                    else if (ex.id == CardId::MIND_BLAST) raw_d = s.player.draw.count;
                    else if (ex.id == CardId::GOLD_AXE) raw_d = std::max<int32_t>(ex.misc, static_cast<int32_t>(s.player.cards_played_combat));
                    int32_t ex_bonus = 0;
                    if ((s.player.relic_mask & RF_STRIKE_DUMMY) && is_strike_card(ex.id)) ex_bonus += 3;
                    if ((s.player.event_relic_mask & ERF_FAKE_STRIKE_DUMMY) && is_strike_card(ex.id)) ex_bonus += 1;
                    if ((s.player.relic_mask & RF_MINIATURE_CANNON) && e_upg) ex_bonus += 3;
                    if ((s.player.relic_mask2 & RF2_MYSTIC_LIGHTER) && ex.enchant_id != 0) ex_bonus += 9;
                    PowerMap empty_pm;
                    int32_t eff = calc_attack_damage_f(calc_enchant_attack_base(raw_d, ex) + static_cast<double>(ex_bonus), s.player.powers, empty_pm, true, false);
                    c.misc = static_cast<int16_t>(c.misc + eff);
                    exhaust_card(s, ex, false, depth + 1);
                }
                break;
            }
            case CardId::THUNDERCLAP: {
                do_aoe_atk(base_dmg, 1);
                for (int i = 0; i < s.num_enemies; ++i) {
                    if (s.enemies[i].alive)
                        apply_power_ex(s, s.enemies[i].powers, PowerId::VULNERABLE_POWER, magic, true, false, depth);
                }
                break;
            }
            case CardId::TWIN_STRIKE: {
                int tw_hits = ts_hits(magic);
                for (int h = 0; h < tw_hits && s.enemies[ti].alive; ++h)
                    do_single_atk(ti, base_dmg);
                break;
            }
            case CardId::UNRELENTING: {
                do_single_atk(ti, base_dmg);
                apply_power_ex(s, s.player.powers, PowerId::FREE_ATTACK_POWER, magic, true, false, depth);
                break;
            }
            case CardId::UPPERCUT: {
                do_single_atk(ti, base_dmg);
                if (!target_ti_died && s.enemies[ti].alive) {
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::WEAK_POWER, magic, true, false, depth);
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::VULNERABLE_POWER, magic, true, false, depth);
                }
                break;
            }
            case CardId::WHIRLWIND: {
                do_aoe_atk(base_dmg, ts_hits(x_energy));
                break;
            }

            // ---------- Skills ----------
            case CardId::ARMAMENTS: {
                do_card_block(base_blk);
                if (upg) {
                    for (int i = 0; i < s.player.hand.count; ++i)
                        upgrade_card_in_place(s.player.hand.cards[i]);
                } else {
                    uint8_t cands[MAX_HAND];
                    uint8_t cnt = 0;
                    for (uint8_t i = 0; i < s.player.hand.count; ++i) {
                        if (is_card_upgradable(s.player.hand.cards[i])) cands[cnt++] = i;
                    }
                    if (cnt > 0) {
                        if (is_auto_play) {
                            upgrade_card_in_place(s.player.hand.cards[cands[0]]);
                        } else {
                            s.choice.mode = CHOICE_UPGRADE_HAND;
                            s.choice.pending_draw = 0;
                            s.choice.pending_str = 0;
                            s.choice.pending_exhaust = should_exhaust ? 1 : 0;
                            s.choice.pending_rupture_str = rupture_deferred;
                            s.choice.pending_card = c;
                            s.choice.num_candidates = cnt;
                            for (uint8_t k = 0; k < cnt; ++k) s.choice.candidates[k] = cands[k];
                            entered_choice = true;
                        }
                    }
                }
                break;
            }
            case CardId::BATTLE_TRANCE: {
                draw_cards(s, magic, false, depth + 1);
                apply_power_ex(s, s.player.powers, PowerId::NO_DRAW_POWER, 1, true, false, depth);
                break;
            }
            case CardId::BLOODLETTING: {
                deal_damage_to_player(s, base_dmg, true, false, nullptr, &rupture_deferred);
                if (s.player.hp > 0) s.player.energy = static_cast<int8_t>(std::min<int>(99, s.player.energy + magic));
                break;
            }
            case CardId::BLOOD_WALL: {
                deal_damage_to_player(s, base_dmg, true, false, nullptr, &rupture_deferred);
                if (s.player.hp > 0) do_card_block(base_blk);
                break;
            }
            case CardId::BRAND: {
                deal_damage_to_player(s, base_dmg, true, false, nullptr, &rupture_deferred);
                if (s.player.hp > 0) {
                    if (s.player.hand.count > 0) {
                        if (is_auto_play) {
                            CardInstance ex = s.player.hand.remove_at(0);
                            exhaust_card(s, ex, false, depth + 1);
                            apply_power_ex(s, s.player.powers, PowerId::STRENGTH_POWER, magic, true, false, depth);
                        } else {
                            s.choice.mode = CHOICE_EXHAUST_HAND;
                            s.choice.pending_draw = 0;
                            s.choice.pending_str = static_cast<uint8_t>(magic);
                            s.choice.pending_exhaust = should_exhaust ? 1 : 0;
                            s.choice.pending_rupture_str = rupture_deferred;
                            s.choice.pending_card = c;
                            s.choice.num_candidates = s.player.hand.count;
                            for (uint8_t k = 0; k < s.choice.num_candidates; ++k) s.choice.candidates[k] = k;
                            entered_choice = true;
                        }
                    } else {
                        apply_power_ex(s, s.player.powers, PowerId::STRENGTH_POWER, magic, true, false, depth);
                    }
                }
                break;
            }
            case CardId::BURNING_PACT: {
                if (s.player.hand.count > 0) {
                    if (is_auto_play) {
                        CardInstance ex = s.player.hand.remove_at(0);
                        exhaust_card(s, ex, false, depth + 1);
                        draw_cards(s, magic, false, depth + 1);
                    } else {
                        s.choice.mode = CHOICE_EXHAUST_HAND;
                        s.choice.pending_draw = static_cast<uint8_t>(magic);
                        s.choice.pending_str = 0;
                        s.choice.pending_exhaust = should_exhaust ? 1 : 0;
                        s.choice.pending_rupture_str = rupture_deferred;
                        s.choice.pending_card = c;
                        s.choice.num_candidates = s.player.hand.count;
                        for (uint8_t k = 0; k < s.choice.num_candidates; ++k) s.choice.candidates[k] = k;
                        entered_choice = true;
                    }
                } else {
                    draw_cards(s, magic, false, depth + 1);
                }
                break;
            }
            case CardId::CASCADE: {
                int num = x_energy + magic;
                if (depth < 8 && num > 0) {
                    CardInstance popped[16];
                    int pcnt = 0;
                    for (int k = 0; k < num && pcnt < 16; ++k) {
                        if (s.player.draw.count == 0) {
                            if (s.player.discard.count == 0) break;
                            shuffle_discard_into_draw(s);
                        }
                        if (s.player.draw.count == 0) break;
                        popped[pcnt++] = s.player.draw.pop_front();
                    }
                    for (int k = 0; k < pcnt && !s.done && s.player.hp > 0; ++k) {
                        const TargetType ptgt = get_combat_card_target(s, popped[k], get_card_meta(popped[k].id));
                        int rt = (ptgt == TT_ANY_ENEMY) ? pick_random_alive_enemy(s) : 0;
                        execute_card_play(s, popped[k], rt >= 0 ? rt : 0, true, false, calc_auto_play_x(s, popped[k]), depth + 1);
                    }
                }
                break;
            }
            case CardId::COLOSSUS: {
                do_card_block(base_blk);
                apply_power_ex(s, s.player.powers, PowerId::COLOSSUS_POWER, magic, true, false, depth);
                break;
            }
            case CardId::DOMINATE: {
                if (!target_ti_died && s.enemies[ti].alive) {
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::VULNERABLE_POWER, magic, true, false, depth);
                    int16_t v = s.enemies[ti].powers.get(PowerId::VULNERABLE_POWER);
                    if (v > 0) apply_power_ex(s, s.player.powers, PowerId::STRENGTH_POWER, v, true, false, depth);
                }
                break;
            }
            case CardId::DRUM_OF_BATTLE: {
                draw_cards(s, base_blk, false, depth + 1);
                break;
            }
            case CardId::EVIL_EYE: {
                int times = s.player.exhausted_this_turn ? 2 : 1;
                for (int k = 0; k < times; ++k) do_card_block(base_blk);
                break;
            }
            case CardId::EXPECT_A_FIGHT: {
                do_card_block(base_blk);
                for (int i = 0; i < s.player.hand.count; ++i) {
                    const CardInstance& hc = s.player.hand.cards[i];
                    const CardMeta hm = get_card_meta(hc.id);
                    if (get_effective_card_type(hc, hm) == CT_ATTACK && !(hm.meta_flags & CMF_XCOST)) {
                        s.player.hand.cards[i].cost_delta_until_played =
                            static_cast<int8_t>(s.player.hand.cards[i].cost_delta_until_played - magic);
                    }
                }
                break;
            }
            case CardId::FLAME_BARRIER: {
                do_card_block(base_blk);
                apply_power_ex(s, s.player.powers, PowerId::FLAME_BARRIER_POWER, magic, true, false, depth);
                break;
            }
            case CardId::FORGOTTEN_RITUAL: {
                if (s.player.exhausted_this_turn) {
                    s.player.energy = static_cast<int8_t>(std::min<int>(99, s.player.energy + magic));
                }
                break;
            }
            case CardId::HAVOC: {
                if (depth < 8) {
                    if (s.player.draw.count == 0 && s.player.discard.count > 0)
                        shuffle_discard_into_draw(s);
                    if (s.player.draw.count > 0) {
                        CardInstance top = s.player.draw.pop_front();
                        const TargetType tt = get_combat_card_target(s, top, get_card_meta(top.id));
                        int rt = (tt == TT_ANY_ENEMY) ? pick_random_alive_enemy(s) : 0;
                        execute_card_play(s, top, rt >= 0 ? rt : 0, true, /*force_exhaust=*/true, calc_auto_play_x(s, top), depth + 1);
                    }
                }
                break;
            }
            case CardId::INFERNAL_BLADE: {
                const CardId* ap = nullptr; int an = 0; char_attack_pool(s, ap, an);
                CardId gen_id = ap[s.combat_rng.next_int(an)];
                CardInstance gen = make_generated_card(s, gen_id, /*free_this_turn=*/true);
                if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(gen);
                else s.player.discard.push_back(gen);
                break;
            }
            case CardId::NOT_YET: {
                heal_player(s, magic);
                break;
            }
            case CardId::OFFERING: {
                deal_damage_to_player(s, base_dmg, true, false, nullptr, &rupture_deferred);
                if (s.player.hp > 0) {
                    s.player.energy = static_cast<int8_t>(std::min<int>(99, s.player.energy + base_blk));
                    draw_cards(s, magic, false, depth + 1);
                }
                break;
            }
            case CardId::ONE_TWO_PUNCH: {
                apply_power_ex(s, s.player.powers, PowerId::ONE_TWO_PUNCH_POWER, magic, true, false, depth);
                break;
            }
            case CardId::PRIMAL_FORCE: {
                for (int i = 0; i < s.player.hand.count; ++i) {
                    const CardInstance& hc = s.player.hand.cards[i];
                    if (get_effective_card_type(hc, get_card_meta(hc.id)) == CT_ATTACK) {
                        CardInstance rock{};
                        rock.id = CardId::GIANT_ROCK;
                        rock.sort_key = s.next_sort_key++;
                        rock.cost_override = -1;
                        rock.flags = upg ? CF_UPGRADED : CF_NONE;
                        s.player.hand.cards[i] = rock;
                        on_card_generated_by_player(s, depth + 1);
                    }
                }
                break;
            }
            case CardId::RAGE: {
                apply_power_ex(s, s.player.powers, PowerId::RAGE_POWER, magic, true, false, depth);
                break;
            }
            case CardId::SECOND_WIND: {
                uint16_t snap_sk[MAX_HAND];
                int snap_cnt = 0;
                for (int i = 0; i < s.player.hand.count; ++i) {
                    const CardInstance& hc = s.player.hand.cards[i];
                    if (get_effective_card_type(hc, get_card_meta(hc.id)) != CT_ATTACK) {
                        snap_sk[snap_cnt++] = hc.sort_key;
                    }
                }
                for (int k = 0; k < snap_cnt; ++k) {
                    int pos = -1;
                    for (int hi = 0; hi < s.player.hand.count; ++hi) {
                        if (s.player.hand.cards[hi].sort_key == snap_sk[k]) { pos = hi; break; }
                    }
                    if (pos >= 0) {
                        CardInstance ex = s.player.hand.remove_at(pos);
                        exhaust_card(s, ex, false, depth + 1);
                        do_card_block(base_blk);
                    }
                }
                break;
            }
            case CardId::SHRUG_IT_OFF: {
                do_card_block(base_blk);
                draw_cards(s, magic, false, depth + 1);
                break;
            }
            case CardId::STOKE: {
                uint16_t snap_sk[MAX_HAND];
                int cnt = s.player.hand.count;
                for (int k = 0; k < cnt; ++k) snap_sk[k] = s.player.hand.cards[k].sort_key;
                int ex_cnt = 0;
                for (int k = 0; k < cnt; ++k) {
                    int pos = -1;
                    for (int hi = 0; hi < s.player.hand.count; ++hi) {
                        if (s.player.hand.cards[hi].sort_key == snap_sk[k]) { pos = hi; break; }
                    }
                    if (pos >= 0) {
                        CardInstance ex = s.player.hand.remove_at(pos);
                        exhaust_card(s, ex, false, depth + 1);
                        ex_cnt++;
                    }
                }
                for (int k = 0; k < ex_cnt; ++k) {
                    CardId gen_id = roll_char_generatable_card(s);
                    CardInstance gen = make_generated_card(s, gen_id, /*free_this_turn=*/false);
                    if (upg) upgrade_card_in_place(gen);
                    if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(gen);
                    else s.player.discard.push_back(gen);
                }
                break;
            }
            case CardId::TAUNT: {
                do_card_block(base_blk);
                if (s.enemies[ti].alive)
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::VULNERABLE_POWER, magic, true, false, depth);
                break;
            }
            case CardId::TREMBLE: {
                if (s.enemies[ti].alive)
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::VULNERABLE_POWER, magic, true, false, depth);
                break;
            }
            case CardId::TRUE_GRIT: {
                do_card_block(base_blk);
                if (s.player.hand.count > 0) {
                    if (upg) {
                        if (is_auto_play) {
                            CardInstance ex = s.player.hand.remove_at(0);
                            exhaust_card(s, ex, false, depth + 1);
                        } else {
                            s.choice.mode = CHOICE_EXHAUST_HAND;
                            s.choice.pending_draw = 0;
                            s.choice.pending_str = 0;
                            s.choice.pending_exhaust = should_exhaust ? 1 : 0;
                            s.choice.pending_rupture_str = rupture_deferred;
                            s.choice.pending_card = c;
                            s.choice.num_candidates = s.player.hand.count;
                            for (uint8_t k = 0; k < s.choice.num_candidates; ++k) s.choice.candidates[k] = k;
                            entered_choice = true;
                        }
                    } else {
                        int pick = s.card_select_rng.next_int(s.player.hand.count);
                        CardInstance ex = s.player.hand.remove_at(pick);
                        exhaust_card(s, ex, false, depth + 1);
                    }
                }
                break;
            }

            // ---------- Powers ----------
            case CardId::AGGRESSION:
                apply_power_ex(s, s.player.powers, PowerId::AGGRESSION_POWER, magic, true, false, depth);
                break;
            case CardId::BARRICADE:
                apply_power_ex(s, s.player.powers, PowerId::BARRICADE_POWER, 1, true, false, depth);
                break;
            case CardId::CORRUPTION:
                apply_power_ex(s, s.player.powers, PowerId::CORRUPTION_POWER, 1, true, false, depth);
                break;
            case CardId::CRIMSON_MANTLE:
                apply_power_ex(s, s.player.powers, PowerId::CRIMSON_MANTLE_POWER, magic, true, false, depth);
                s.player.crimson_self_dmg++;
                break;
            case CardId::CRUELTY:
                apply_power_ex(s, s.player.powers, PowerId::CRUELTY_POWER, magic, true, false, depth);
                break;
            case CardId::DARK_EMBRACE:
                apply_power_ex(s, s.player.powers, PowerId::DARK_EMBRACE_POWER, magic, true, false, depth);
                break;
            case CardId::DEMON_FORM:
                apply_power_ex(s, s.player.powers, PowerId::DEMON_FORM_POWER, magic, true, false, depth);
                break;
            case CardId::FEEL_NO_PAIN:
                apply_power_ex(s, s.player.powers, PowerId::FEEL_NO_PAIN_POWER, magic, true, false, depth);
                break;
            case CardId::HELLRAISER:
                apply_power_ex(s, s.player.powers, PowerId::HELLRAISER_POWER, 1, true, false, depth);
                break;
            case CardId::INFERNO:
                apply_power_ex(s, s.player.powers, PowerId::INFERNO_POWER, magic, true, false, depth);
                s.player.inferno_self_dmg++;
                break;
            case CardId::INFLAME:
                apply_power_ex(s, s.player.powers, PowerId::STRENGTH_POWER, magic, true, false, depth);
                break;
            case CardId::JUGGERNAUT:
                apply_power_ex(s, s.player.powers, PowerId::JUGGERNAUT_POWER, magic, true, false, depth);
                break;
            case CardId::JUGGLING:
                apply_power_ex(s, s.player.powers, PowerId::JUGGLING_POWER, magic, true, false, depth);
                s.player.juggling_attacks = static_cast<uint8_t>(s.player.attacks_played_turn);
                break;
            case CardId::PYRE:
                apply_power_ex(s, s.player.powers, PowerId::PYRE_POWER, magic, true, false, depth);
                break;
            case CardId::RUPTURE:
                apply_power_ex(s, s.player.powers, PowerId::RUPTURE_POWER, magic, true, false, depth);
                break;
            case CardId::STAMPEDE:
                apply_power_ex(s, s.player.powers, PowerId::STAMPEDE_POWER, magic, true, false, depth);
                break;
            case CardId::STONE_ARMOR:
                apply_power_ex(s, s.player.powers, PowerId::PLATING_POWER, magic, true, false, depth);
                break;
            case CardId::UNMOVABLE:
                apply_power_ex(s, s.player.powers, PowerId::UNMOVABLE_POWER, magic, true, false, depth);
                break;
            case CardId::VICIOUS:
                apply_power_ex(s, s.player.powers, PowerId::VICIOUS_POWER, magic, true, false, depth);
                break;

            // ---------- Singleplayer Colorless Cards (54) ----------
            case CardId::ALCHEMIZE: {
                // Exact sts2.dll Alchemize: procure 1 random in-combat potion into first empty slot (respects Sozu + BeltBuckle!)
                if (!(s.player.relic_mask2 & RF2_SOZU)) {
                    const int n_slots = std::min<int>(s.player.potion_slots, MAX_POTIONS);
                    for (int sl = 0; sl < n_slots; ++sl) {
                        if (s.player.potions[sl] == PotionId::NONE) {
                            s.player.potions[sl] = roll_combat_potion(s);
                            s.player.potion_costs[sl] = 0.0f;
                            sync_potions_held_and_belt_buckle(s);
                            break;
                        }
                    }
                }
                break;
            }
            case CardId::HIDDEN_GEM: {
                // Exact sts2.dll HiddenGem: pick 1 random playable Attack/Skill/Power in draw pile with BaseReplayCount < 1 -> +2 (+3 upg) Replay
                int cands[MAX_PILE];
                int nc = 0;
                for (int i = 0; i < s.player.draw.count; ++i) {
                    const CardInstance& dc = s.player.draw.cards[i];
                    const CardMeta dm = get_card_meta(dc.id);
                    if (dm.type != CT_ATTACK && dm.type != CT_SKILL && dm.type != CT_POWER) continue;
                    if (dm.target == TT_NONE) continue;
                    if (((dc.enchant_flags & CEF_REPLAY_MASK) >> CEF_REPLAY_SHIFT) >= 1) continue;
                    cands[nc++] = i;
                }
                if (nc > 0) {
                    int pick = cands[s.card_select_rng.next_int(nc)];
                    uint8_t add_r = upg ? 3u : 2u;
                    uint8_t cur_r = (s.player.draw.cards[pick].enchant_flags & CEF_REPLAY_MASK) >> CEF_REPLAY_SHIFT;
                    uint8_t next_r = static_cast<uint8_t>(std::min<int>(7, static_cast<int>(cur_r) + static_cast<int>(add_r)));
                    s.player.draw.cards[pick].enchant_flags = static_cast<uint8_t>(
                        (s.player.draw.cards[pick].enchant_flags & ~CEF_REPLAY_MASK) | (next_r << CEF_REPLAY_SHIFT));
                }
                break;
            }

            case CardId::ANOINTED: {
                int rare_idx[MAX_PILE];
                int rcnt = 0;
                for (int i = 0; i < s.player.draw.count; ++i) {
                    if (is_rare_card(s.player.draw.cards[i].id)) rare_idx[rcnt++] = i;
                }
                if (rcnt > 0) {
                    s.card_select_rng.unstable_shuffle(rare_idx, rcnt);
                    int take = std::min<int>(rcnt, MAX_HAND - s.player.hand.count);
                    if (take > 0) {
                        std::sort(rare_idx, rare_idx + take, std::greater<int>());
                        for (int k = 0; k < take; ++k) {
                            s.player.hand.push_back(s.player.draw.remove_at(rare_idx[k]));
                        }
                    }
                }
                break;
            }
            case CardId::AUTOMATION: {
                bool found = false;
                for (int pk = 0; pk < s.player.powers.count; ++pk) {
                    if (s.player.powers.slots[pk].id == PowerId::AUTOMATION_POWER) {
                        s.player.powers.slots[pk].amount = static_cast<int16_t>(s.player.powers.slots[pk].amount + magic);
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    s.player.powers.set(PowerId::AUTOMATION_POWER, magic);
                    for (int pk = 0; pk < s.player.powers.count; ++pk) {
                        if (s.player.powers.slots[pk].id == PowerId::AUTOMATION_POWER) {
                            s.player.powers.slots[pk].skip_next_tick = 10;
                            break;
                        }
                    }
                }
                break;
            }
            case CardId::BEAT_DOWN: {
                if (depth < 8) {
                    int atk_idx[MAX_PILE];
                    int acnt = 0;
                    for (int i = 0; i < s.player.discard.count; ++i) {
                        const CardInstance& dc = s.player.discard.cards[i];
                        const CardMeta dm = get_card_meta(dc.id);
                        const CardType dt = get_effective_card_type(dc, dm);
                        if (dt == CT_ATTACK && is_card_playable_type(dc.id, dt)) atk_idx[acnt++] = i;
                    }
                    if (acnt > 0) {
                        s.card_select_rng.unstable_shuffle(atk_idx, acnt);
                        int take = std::min<int>(magic, acnt);
                        std::sort(atk_idx, atk_idx + take, std::greater<int>());
                        CardInstance to_play[8];
                        int pcnt = 0;
                        for (int k = 0; k < take && pcnt < 8; ++k) {
                            to_play[pcnt++] = s.player.discard.remove_at(atk_idx[k]);
                        }
                        for (int k = 0; k < pcnt && !s.done && s.player.hp > 0; ++k) {
                            const TargetType tt = get_combat_card_target(s, to_play[k], get_card_meta(to_play[k].id));
                            int rt = (tt == TT_ANY_ENEMY) ? pick_random_alive_enemy(s) : 0;
                            if (rt >= 0) execute_card_play(s, to_play[k], rt, true, false, calc_auto_play_x(s, to_play[k]), depth + 1);
                            else s.player.discard.push_back(to_play[k]);
                        }
                    }
                }
                break;
            }
            case CardId::BOLAS:
            case CardId::THRUMMING_HATCHET: {
                do_single_atk(ti, base_dmg);
                c.misc = 1; // Marks card played this turn so BeforeHandDraw returns it to Hand!
                break;
            }
            case CardId::CALAMITY:
                apply_power_ex(s, s.player.powers, PowerId::CALAMITY_POWER, magic, true, false, depth);
                break;

            case CardId::CATASTROPHE: {
                if (depth < 8) {
                    for (int k = 0; k < magic && !s.done && s.player.hp > 0 && s.player.draw.count > 0; ++k) {
                        int play_idx[MAX_PILE];
                        int pcnt = 0;
                        for (int i = 0; i < s.player.draw.count; ++i) {
                            const CardInstance& dc = s.player.draw.cards[i];
                            const CardType dt = get_effective_card_type(dc, get_card_meta(dc.id));
                            if (is_card_playable_type(dc.id, dt))
                                play_idx[pcnt++] = i;
                        }
                        int pick = (pcnt > 0)
                            ? play_idx[s.card_select_rng.next_int(pcnt)]
                            : s.card_select_rng.next_int(s.player.draw.count);
                        CardInstance ac = s.player.draw.remove_at(pick);
                        const TargetType atgt = get_combat_card_target(s, ac, get_card_meta(ac.id));
                        int rt = (atgt == TT_ANY_ENEMY) ? pick_random_alive_enemy(s) : 0;
                        if (rt >= 0) execute_card_play(s, ac, rt, true, false, calc_auto_play_x(s, ac), depth + 1);
                        else s.player.discard.push_back(ac);
                    }
                }
                break;
            }
            case CardId::DARK_SHACKLES: {
                if (!target_ti_died && s.enemies[ti].alive) {
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::DARK_SHACKLES_POWER, magic, true, false, depth);
                }
                break;
            }
            case CardId::DISCOVERY: {
                if (is_auto_play) {
                    CardId gen_id = roll_char_generatable_card(s);
                    CardInstance gen = make_generated_card(s, gen_id, /*free_this_turn=*/true);
                    if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(gen);
                    else s.player.discard.push_back(gen);
                } else {
                    s.choice = ChoiceState{};
                    s.choice.mode = CHOICE_DISCOVER_CARD;
                    s.choice.pending_draw = 0; // 0 = free this turn
                    s.choice.pending_exhaust = should_exhaust ? 2 : 0; // bit0=upgrade picked(0), bit1=pending_card exhausts
                    s.choice.pending_rupture_str = rupture_deferred;
                    s.choice.pending_card = c;
                    int picked = 0;
                    for (int tries = 0; tries < 64 && picked < 3; ++tries) {
                        CardId cand = roll_char_generatable_card(s);
                        bool dup = false;
                        for (int j = 0; j < picked; ++j) if (s.choice.discover_ids[j] == cand) { dup = true; break; }
                        if (!dup) s.choice.discover_ids[picked++] = cand;
                    }
                    s.choice.num_candidates = 3;
                    for (uint8_t k = 0; k < 3; ++k) s.choice.candidates[k] = k;
                    entered_choice = true;
                }
                break;
            }
            case CardId::DRAMATIC_ENTRANCE: {
                do_aoe_atk(base_dmg, 1);
                break;
            }
            case CardId::ENTROPY:
                apply_power_ex(s, s.player.powers, PowerId::ENTROPY_POWER, magic, true, false, depth);
                break;

            case CardId::EQUILIBRIUM: {
                do_card_block(base_blk);
                apply_power_ex(s, s.player.powers, PowerId::RETAIN_HAND_POWER, magic, true, false, depth);
                break;
            }
            case CardId::ETERNAL_ARMOR:
                apply_power_ex(s, s.player.powers, PowerId::PLATING_POWER, magic, true, false, depth);
                break;

            case CardId::FASTEN:
                apply_power_ex(s, s.player.powers, PowerId::FASTEN_POWER, magic, true, false, depth);
                break;

            case CardId::FINESSE: {
                do_card_block(base_blk);
                draw_cards(s, magic, false, depth + 1);
                break;
            }
            case CardId::FISTICUFFS: {
                if (ti >= 0 && ti < s.num_enemies && s.enemies[ti].alive) {
                    int32_t actual_tot = 0;
                    do_single_atk(ti, base_dmg, &actual_tot);
                    if (s.player.hp > 0 && actual_tot > 0) do_card_block(actual_tot);
                }
                break;
            }
            case CardId::FLASH_OF_STEEL: {
                do_single_atk(ti, base_dmg);
                draw_cards(s, magic, false, depth + 1);
                break;
            }
            case CardId::GOLD_AXE: {
                do_single_atk(ti, std::max<int32_t>(c.misc, static_cast<int32_t>(cards_combat_before)));
                break;
            }
            case CardId::HAND_OF_GREED: {
                bool killed = do_single_atk(ti, base_dmg);
                if (killed) {
                    s.hand_of_greed_gold = static_cast<uint16_t>(std::min<int32_t>(60000, static_cast<int32_t>(s.hand_of_greed_gold) + magic));
                }
                break;
            }
            case CardId::DINGY_DAGGER: {
                do_single_atk(ti, dingy_dagger_damage(c));
                break;
            }
            case CardId::ULTIMATE_STRIKE:
            case CardId::BYRD_SWOOP:
            case CardId::CLASH: {
                do_single_atk(ti, base_dmg);
                break;
            }
            case CardId::MAD_SCIENCE: {
                if ((c.misc & 0x4000) == 0) {
                    do_single_atk(ti, base_dmg);
                } else {
                    const int32_t val = c.misc & 0xFF;
                    const int mtype = (c.misc >> 8) & 0x3;
                    const int rider = (c.misc >> 10) & 0xF;
                    if (mtype == 1) {
                        const int hits = (rider == 2) ? 3 : 1; // Violence = 3 hits
                        for (int h = 0; h < hits && !s.done && !target_ti_died; ++h)
                            do_single_atk(ti, val);
                    } else if (mtype == 2) {
                        do_card_block(val);
                    } else if (mtype == 3) {
                        if (rider == 7) { // Expertise: +2 Str, +2 Dex
                            apply_power_ex(s, s.player.powers, PowerId::STRENGTH_POWER, 2, true, false, depth);
                            apply_power_ex(s, s.player.powers, PowerId::DEXTERITY_POWER, 2, true, false, depth);
                        } else if (rider == 8) {
                            apply_power_ex(s, s.player.powers, PowerId::CURIOUS_POWER, 1, true, false, depth);
                        } else if (rider == 9) {
                            apply_power_ex(s, s.player.powers, PowerId::IMPROVEMENT_POWER, 1, true, false, depth);
                        }
                    }
                    if (!s.done && mtype != 3) {
                        if (rider == 1 && mtype == 1 && !target_ti_died && s.enemies[ti].alive) { // Sapping: 2 Weak, 2 Vuln
                            apply_power_ex(s, s.enemies[ti].powers, PowerId::WEAK_POWER, 2, true, false, depth);
                            apply_power_ex(s, s.enemies[ti].powers, PowerId::VULNERABLE_POWER, 2, true, false, depth);
                        } else if (rider == 3 && mtype == 1 && !target_ti_died && s.enemies[ti].alive) { // Choking: Strangle(6)
                            const int16_t str_b = s.enemies[ti].powers.get(PowerId::STRANGLE_POWER);
                            if (apply_power_ex(s, s.enemies[ti].powers, PowerId::STRANGLE_POWER, 6, true, false, depth)) {
                                const int16_t str_d = static_cast<int16_t>(s.enemies[ti].powers.get(PowerId::STRANGLE_POWER) - str_b);
                                if (str_d > 0) s.enemies[ti].strangle_by_slot[s.actor_slot & 1u] = static_cast<int16_t>(std::min<int32_t>(30000, s.enemies[ti].strangle_by_slot[s.actor_slot & 1u] + str_d));
                            }
                        } else if (rider == 4) { // Energized: +2 Energy
                            s.player.energy = static_cast<int8_t>(std::min<int32_t>(99, s.player.energy + 2));
                        } else if (rider == 5) { // Wisdom: Draw 3
                            draw_cards(s, 3, false, depth + 1);
                        } else if (rider == 6) { // Chaos: 1 random free generatable character card
                            CardId gen_id = roll_char_generatable_card(s);
                            CardInstance gen = make_generated_card(s, gen_id, /*free_this_turn=*/true);
                            if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(gen);
                            else s.player.discard.push_back(gen);
                        }
                    }
                }
                break;
            }
            case CardId::IMPATIENCE: {
                bool has_atk = false;
                for (int i = 0; i < s.player.hand.count; ++i) {
                    const CardInstance& hc = s.player.hand.cards[i];
                    if (get_effective_card_type(hc, get_card_meta(hc.id)) == CT_ATTACK) { has_atk = true; break; }
                }
                if (!has_atk) draw_cards(s, magic, false, depth + 1);
                break;
            }
            case CardId::JACK_OF_ALL_TRADES: {
                CardId jpool[kNumColorlessGeneratable + 12];
                const int jn = fill_colorless_generatable_pool(s, jpool);
                CardId picked_ids[4] = {};
                int np = 0;
                for (int k = 0; k < magic && k < 4; ++k) {
                    CardId gen_id = CardId::FINESSE;
                    for (int t = 0; t < 24; ++t) {
                        CardId cand = jpool[s.combat_rng.next_int(jn)];
                        if (cand == CardId::JACK_OF_ALL_TRADES) continue;
                        bool dup = false;
                        for (int j = 0; j < np; ++j) if (picked_ids[j] == cand) { dup = true; break; }
                        if (!dup) { gen_id = cand; break; }
                    }
                    picked_ids[np++] = gen_id;
                    CardInstance gen = make_generated_card(s, gen_id, /*free_this_turn=*/false);
                    if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(gen);
                    else s.player.discard.push_back(gen);
                }
                break;
            }
            case CardId::JACKPOT: {
                do_single_atk(ti, base_dmg);
                {
                    const CardId* zp = nullptr; int zn = 0; char_zero_cost_pool(s, zp, zn);
                    for (int k = 0; k < magic; ++k) {
                        CardId gen_id = zp[s.combat_rng.next_int(zn)];
                        CardInstance gen = make_generated_card(s, gen_id, /*free_this_turn=*/false);
                        if (upg) upgrade_card_in_place(gen);
                        if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(gen);
                        else s.player.discard.push_back(gen);
                    }
                }
                break;
            }
            case CardId::MASTER_OF_STRATEGY: {
                draw_cards(s, magic, false, depth + 1);
                break;
            }
            case CardId::MAYHEM:
                apply_power_ex(s, s.player.powers, PowerId::MAYHEM_POWER, magic, true, false, depth);
                break;

            case CardId::MIND_BLAST: {
                do_single_atk(ti, static_cast<int32_t>(s.player.draw.count));
                break;
            }
            case CardId::MY_SHINIES: {
                // Exact sts2.dll v0.114.0 MyShinies: 2/3 dmg, hits = 1 + Gold / 25!
                int ms_hits = ts_hits(1 + std::max<int>(0, s.player_gold) / 25);
                for (int h = 0; h < ms_hits && !target_ti_died && s.enemies[ti].alive; ++h)
                    do_single_atk(ti, base_dmg);
                break;
            }
            case CardId::PECK: {
                int pk_hits = ts_hits(magic);
                for (int h = 0; h < pk_hits && !target_ti_died && s.enemies[ti].alive; ++h)
                    do_single_atk(ti, base_dmg);
                break;
            }
            case CardId::NOSTALGIA:
                apply_power_ex(s, s.player.powers, PowerId::NOSTALGIA_POWER, magic, true, false, depth);
                break;

            case CardId::OMNISLICE: {
                if (ti >= 0 && ti < s.num_enemies && s.enemies[ti].alive) {
                    int32_t actual_tot = 0;
                    do_single_atk(ti, base_dmg, &actual_tot);
                    if (actual_tot > 0 && !s.done) {
                        int snap_n = std::min<int>(s.num_enemies, MAX_ENEMIES);
                        uint8_t snap_tm[MAX_ENEMIES] = {};
                        for (int i = 0; i < snap_n; ++i) {
                            if (i != ti && s.enemies[i].alive) snap_tm[i] = 1;
                        }
                        for (int i = 0; i < snap_n && !s.done; ++i) {
                            if (snap_tm[i] && s.enemies[i].alive && s.player.hp > 0) {
                                int16_t thorns = s.enemies[i].powers.get(PowerId::THORNS_POWER);
                                if (thorns > 0) {
                                    deal_damage_to_player(s, thorns, false, false, nullptr, nullptr);
                                    if (s.player.hp <= 0 || !s.enemies[i].alive) continue;
                                }
                                deal_damage_to_enemy_ex(s, i, actual_tot, /*is_attack=*/true);
                            }
                        }
                    }
                }
                break;
            }
            case CardId::PANACHE: {
                bool found = false;
                for (int pk = 0; pk < s.player.powers.count; ++pk) {
                    if (s.player.powers.slots[pk].id == PowerId::PANACHE_POWER) {
                        s.player.powers.slots[pk].amount = static_cast<int16_t>(s.player.powers.slots[pk].amount + magic);
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    s.player.powers.set(PowerId::PANACHE_POWER, magic);
                    for (int pk = 0; pk < s.player.powers.count; ++pk) {
                        if (s.player.powers.slots[pk].id == PowerId::PANACHE_POWER) {
                            s.player.powers.slots[pk].skip_next_tick = 5;
                            break;
                        }
                    }
                }
                break;
            }
            case CardId::PANIC_BUTTON: {
                do_card_block(base_blk);
                apply_power_ex(s, s.player.powers, PowerId::NO_BLOCK_POWER, magic, true, false, depth);
                break;
            }
            case CardId::PREP_TIME:
                apply_power_ex(s, s.player.powers, PowerId::PREP_TIME_POWER, magic, true, false, depth);
                break;

            case CardId::PRODUCTION: {
                s.player.energy = static_cast<int8_t>(std::min<int>(99, s.player.energy + magic));
                break;
            }
            case CardId::PROLONG: {
                if (s.player.block > 0) {
                    apply_power_ex(s, s.player.powers, PowerId::BLOCK_NEXT_TURN_POWER, s.player.block, true, false, depth);
                }
                break;
            }
            case CardId::PROWESS: {
                apply_power_ex(s, s.player.powers, PowerId::STRENGTH_POWER, magic, true, false, depth);
                apply_power_ex(s, s.player.powers, PowerId::DEXTERITY_POWER, magic, true, false, depth);
                break;
            }
            case CardId::PURITY: {
                if (s.player.hand.count > 0) {
                    const int max_picks = std::max<int>(1, magic); // 3 base, 5 upgraded
                    if (is_auto_play) {
                        int exhausted = 0;
                        for (int k = 0; k < max_picks && s.player.hand.count > 0; ++k) {
                            int pick = -1;
                            for (int i = 0; i < s.player.hand.count; ++i) {
                                CardType ht = get_effective_card_type(s.player.hand.cards[i], get_card_meta(s.player.hand.cards[i].id));
                                if (ht == CT_STATUS || ht == CT_CURSE) { pick = i; break; }
                            }
                            if (pick < 0) break;
                            CardInstance ex = s.player.hand.remove_at(pick);
                            exhaust_card(s, ex, false, depth + 1);
                            exhausted++;
                            if (check_combat_end(s)) break;
                        }
                        if (exhausted == 0 && s.player.hand.count > 0 && !s.done) {
                            CardInstance ex = s.player.hand.remove_at(0);
                            exhaust_card(s, ex, false, depth + 1);
                        }
                    } else {
                        // Multi-select up to 3 (5 upgraded) hand cards, with 0xFF Done sentinel!
                        // Reuses CHOICE_ASHWATER_EXHAUST with pending_str = max_picks and pending_card = c!
                        s.choice = ChoiceState{};
                        s.choice.mode = CHOICE_ASHWATER_EXHAUST;
                        const uint8_t lim = std::min<uint8_t>(s.player.hand.count, MAX_HAND);
                        s.choice.pending_draw = lim; // eligible hand prefix (DarkEmbrace isolation!)
                        s.choice.pending_str = static_cast<uint8_t>(max_picks);
                        s.choice.pending_exhaust = should_exhaust ? 1 : 0;
                        s.choice.pending_rupture_str = rupture_deferred;
                        s.choice.pending_card = c;
                        for (uint8_t k = 0; k < lim; ++k) s.choice.candidates[k] = k;
                        s.choice.candidates[lim] = 0xFF; // Done sentinel (exhaust 0..max_picks cards)
                        s.choice.num_candidates = static_cast<uint8_t>(lim + 1);
                        entered_choice = true;
                    }
                }
                break;
            }
            case CardId::REND: {
                int debuffs = 0;
                const auto& epm = s.enemies[ti].powers;
                for (int pk = 0; pk < epm.count; ++pk) {
                    PowerId pid = epm.slots[pk].id;
                    int16_t amt = epm.slots[pk].amount;
                    if (pid == PowerId::MANGLE_POWER || pid == PowerId::DARK_SHACKLES_POWER ||
                        pid == PowerId::PIERCING_WAIL_POWER || pid == PowerId::SHACKLING_POTION_POWER) continue;
                    if ((is_debuff_power(pid) && amt != 0) ||
                        ((pid == PowerId::STRENGTH_POWER || pid == PowerId::DEXTERITY_POWER) && amt < 0)) {
                        debuffs++;
                    }
                }
                do_single_atk(ti, base_dmg + magic * debuffs);
                break;
            }
            case CardId::RESTLESSNESS: {
                if (s.player.hand.count == 0) {
                    draw_cards(s, magic, false, depth + 1);
                    s.player.energy = static_cast<int8_t>(std::min<int>(99, s.player.energy + magic));
                }
                break;
            }
            case CardId::ROLLING_BOULDER: {
                bool found = false;
                for (int pk = 0; pk < s.player.powers.count; ++pk) {
                    if (s.player.powers.slots[pk].id == PowerId::ROLLING_BOULDER_POWER) {
                        s.player.powers.slots[pk].amount = static_cast<int16_t>(s.player.powers.slots[pk].amount + magic);
                        s.player.powers.slots[pk]._pad = static_cast<uint8_t>(std::min<int>(250, s.player.powers.slots[pk]._pad + 5));
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    s.player.powers.set(PowerId::ROLLING_BOULDER_POWER, magic);
                    for (int pk = 0; pk < s.player.powers.count; ++pk) {
                        if (s.player.powers.slots[pk].id == PowerId::ROLLING_BOULDER_POWER) {
                            s.player.powers.slots[pk]._pad = 5;
                            break;
                        }
                    }
                }
                break;
            }
            case CardId::SALVO: {
                do_single_atk(ti, base_dmg);
                apply_power_ex(s, s.player.powers, PowerId::RETAIN_HAND_POWER, magic, true, false, depth);
                break;
            }
            case CardId::SCRAWL: {
                int need = MAX_HAND - static_cast<int>(s.player.hand.count);
                if (need > 0) draw_cards(s, need, false, depth + 1);
                break;
            }
            case CardId::SECRET_TECHNIQUE: {
                if (s.player.hand.count < MAX_HAND) {
                    uint8_t cands[MAX_PILE];
                    int cnt = 0;
                    for (uint8_t i = 0; i < s.player.draw.count; ++i) {
                        const CardMeta dm = get_card_meta(s.player.draw.cards[i].id);
                        if (get_effective_card_type(s.player.draw.cards[i], dm) == CT_SKILL) cands[cnt++] = i;
                    }
                    if (cnt > 0) {
                        if (is_auto_play) {
                            int pick = cands[s.card_select_rng.next_int(cnt)];
                            s.player.hand.push_back(s.player.draw.remove_at(pick));
                        } else {
                            // Strictly No-S/L: total-order canonical sort of matching draw indices!
                            std::sort(cands, cands + cnt, [&](uint8_t a, uint8_t b) {
                                return canonical_draw_card_less(s.player.draw.cards[a], s.player.draw.cards[b]);
                            });
                            s.choice = ChoiceState{};
                            s.choice.mode = CHOICE_DROPLET_PRECOG;
                            s.choice.pending_exhaust = should_exhaust ? 1 : 0;
                            s.choice.pending_rupture_str = rupture_deferred;
                            s.choice.pending_card = c;
                            uint8_t lim = static_cast<uint8_t>(std::min<int>(16, cnt));
                            for (uint8_t k = 0; k < lim; ++k) s.choice.candidates[k] = cands[k];
                            s.choice.num_candidates = lim;
                            entered_choice = true;
                        }
                    }
                }
                break;
            }
            case CardId::SECRET_WEAPON: {
                if (s.player.hand.count < MAX_HAND) {
                    uint8_t cands[MAX_PILE];
                    int cnt = 0;
                    for (uint8_t i = 0; i < s.player.draw.count; ++i) {
                        const CardMeta dm = get_card_meta(s.player.draw.cards[i].id);
                        if (get_effective_card_type(s.player.draw.cards[i], dm) == CT_ATTACK) cands[cnt++] = i;
                    }
                    if (cnt > 0) {
                        if (is_auto_play) {
                            int pick = cands[s.card_select_rng.next_int(cnt)];
                            s.player.hand.push_back(s.player.draw.remove_at(pick));
                        } else {
                            std::sort(cands, cands + cnt, [&](uint8_t a, uint8_t b) {
                                return canonical_draw_card_less(s.player.draw.cards[a], s.player.draw.cards[b]);
                            });
                            s.choice = ChoiceState{};
                            s.choice.mode = CHOICE_DROPLET_PRECOG;
                            s.choice.pending_exhaust = should_exhaust ? 1 : 0;
                            s.choice.pending_rupture_str = rupture_deferred;
                            s.choice.pending_card = c;
                            uint8_t lim = static_cast<uint8_t>(std::min<int>(16, cnt));
                            for (uint8_t k = 0; k < lim; ++k) s.choice.candidates[k] = cands[k];
                            s.choice.num_candidates = lim;
                            entered_choice = true;
                        }
                    }
                }
                break;
            }
            case CardId::SEEKER_STRIKE: {
                do_single_atk(ti, base_dmg);
                if (!s.done && !s.player.is_downed && s.player.hp > 0 && s.player.draw.count > 0 && s.player.hand.count < MAX_HAND) {
                    if (is_auto_play) {
                        int pick = s.card_select_rng.next_int(s.player.draw.count);
                        s.player.hand.push_back(s.player.draw.remove_at(pick));
                    } else {
                        // STS2 SeekerStrike: choose 1 of up to `magic` (3) random distinct cards from Draw Pile -> Hand!
                        uint8_t pool[MAX_PILE];
                        const int dcnt = static_cast<int>(s.player.draw.count);
                        for (int i = 0; i < dcnt; ++i) pool[i] = static_cast<uint8_t>(i);
                        const int offer = std::min<int>(std::max<int>(1, magic), dcnt);
                        for (int i = 0; i < offer; ++i) {
                            int j = i + s.card_select_rng.next_int(dcnt - i);
                            std::swap(pool[i], pool[j]);
                        }
                        // Sort offered indices canonically (strict No-S/L!)
                        std::sort(pool, pool + offer, [&](uint8_t a, uint8_t b) {
                            return canonical_draw_card_less(s.player.draw.cards[a], s.player.draw.cards[b]);
                        });
                        s.choice = ChoiceState{};
                        s.choice.mode = CHOICE_DROPLET_PRECOG;
                        s.choice.pending_exhaust = should_exhaust ? 1 : 0;
                        s.choice.pending_rupture_str = rupture_deferred;
                        s.choice.pending_card = c;
                        for (uint8_t k = 0; k < offer; ++k) s.choice.candidates[k] = pool[k];
                        s.choice.num_candidates = static_cast<uint8_t>(offer);
                        entered_choice = true;
                    }
                }
                break;
            }
            case CardId::SHOCKWAVE: {
                for (int i = 0; i < s.num_enemies; ++i) {
                    if (s.enemies[i].alive) {
                        apply_power_ex(s, s.enemies[i].powers, PowerId::WEAK_POWER, magic, true, false, depth);
                        apply_power_ex(s, s.enemies[i].powers, PowerId::VULNERABLE_POWER, magic, true, false, depth);
                    }
                }
                break;
            }
            case CardId::SPLASH: {
                // Exact sts2.dll v0.115.0 Splash::OnPlay:
                // Remove player's own character pool, pool all Attacks across the 5 other characters,
                // pick 3 distinct Attacks (upgraded if Splash+), show 3-choice modal, chosen card SetToFreeThisTurn -> Hand!
                CardId splash_pool[256];
                int sn = 0;
                const uint8_t orig_ch = s.player.character;
                for (uint8_t ch = 0; ch < 6; ++ch) {
                    if (ch == orig_ch) continue;
                    s.player.character = ch;
                    const CardId* ap = nullptr; int an = 0;
                    char_attack_pool(s, ap, an);
                    for (int k = 0; k < an && sn < 256; ++k) splash_pool[sn++] = ap[k];
                }
                s.player.character = orig_ch;
                if (sn > 0) {
                    if (is_auto_play) {
                        CardId gen_id = splash_pool[s.combat_rng.next_int(sn)];
                        CardInstance gen = make_generated_card(s, gen_id, /*free_this_turn=*/true, /*trigger_gen_hook=*/false);
                        if (upg) upgrade_card_in_place(gen);
                        if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(gen);
                        else if (s.player.discard.count < MAX_PILE) s.player.discard.push_back(gen);
                        on_card_generated_by_player(s, depth + 1);
                    } else {
                        s.choice = ChoiceState{};
                        s.choice.mode = CHOICE_DISCOVER_CARD;
                        s.choice.pending_draw = 0; // 0 = SetToFreeThisTurn
                        s.choice.pending_exhaust = static_cast<uint8_t>((upg ? 1 : 0) | (should_exhaust ? 2 : 0)); // bit0=upgrade picked, bit1=pending_card exhausts
                        s.choice.pending_rupture_str = rupture_deferred;
                        s.choice.pending_card = c;
                        pick_3_distinct_discover_cards(s, splash_pool, sn, s.choice.discover_ids);
                        s.choice.num_candidates = 3;
                        for (uint8_t k = 0; k < 3; ++k) s.choice.candidates[k] = k;
                        entered_choice = true;
                    }
                }
                break;
            }
            case CardId::STRATAGEM:
                apply_power_ex(s, s.player.powers, PowerId::STRATAGEM_POWER, magic, true, false, depth);
                break;

            case CardId::THE_BOMB: {
                bool found = false;
                for (int pk = 0; pk < s.player.powers.count; ++pk) {
                    if (s.player.powers.slots[pk].id == PowerId::THE_BOMB_POWER) {
                        s.player.powers.slots[pk].amount = static_cast<int16_t>(s.player.powers.slots[pk].amount + magic);
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    s.player.powers.set(PowerId::THE_BOMB_POWER, magic);
                    for (int pk = 0; pk < s.player.powers.count; ++pk) {
                        if (s.player.powers.slots[pk].id == PowerId::THE_BOMB_POWER) {
                            s.player.powers.slots[pk].skip_next_tick = 3;
                            break;
                        }
                    }
                }
                break;
            }
            case CardId::THE_GAMBIT: {
                do_card_block(base_blk);
                apply_power_ex(s, s.player.powers, PowerId::THE_GAMBIT_POWER, 1, true, false, depth);
                break;
            }
            case CardId::THINKING_AHEAD: {
                draw_cards(s, magic, false, depth + 1);
                if (s.player.hand.count > 0 && s.player.draw.count < MAX_PILE) {
                    int pick = s.player.hand.count - 1;
                    for (int i = 0; i < s.player.hand.count; ++i) {
                        CardType ht = get_card_meta(s.player.hand.cards[i].id).type;
                        if (ht == CT_STATUS || ht == CT_CURSE) { pick = i; break; }
                    }
                    CardInstance mv = s.player.hand.remove_at(pick);
                    for (int k = s.player.draw.count; k > 0; --k)
                        s.player.draw.cards[k] = s.player.draw.cards[k - 1];
                    s.player.draw.cards[0] = mv;
                    s.player.draw.count++;
                }
                break;
            }
            case CardId::ULTIMATE_DEFEND: {
                do_card_block(base_blk);
                break;
            }
            case CardId::VOLLEY: {
                int vl_hits = ts_hits(x_energy);
                for (int h = 0; h < vl_hits; ++h) {
                    int rt = pick_random_alive_enemy(s);
                    if (rt < 0) break;
                    do_single_atk(rt, base_dmg);
                }
                break;
            }

            // ---------- Singleplayer Ancient Cards (19 new) ----------
            case CardId::ABUNDANCE: {
                const CardId* pp = nullptr; int pn = 0; char_power_pool(s, pp, pn);
                if (is_auto_play) {
                    CardId gen_id = pp[s.combat_rng.next_int(pn)];
                    CardInstance gen = make_generated_card(s, gen_id, /*free_this_turn=*/true);
                    upgrade_card_in_place(gen);
                    if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(gen);
                    else s.player.discard.push_back(gen);
                } else {
                    s.choice = ChoiceState{};
                    s.choice.mode = CHOICE_DISCOVER_CARD;
                    s.choice.pending_draw = 0; // 0 = free this turn
                    s.choice.pending_exhaust = static_cast<uint8_t>(1 | (should_exhaust ? 2 : 0)); // bit0=upgrade picked(1), bit1=pending_card exhausts
                    s.choice.pending_rupture_str = rupture_deferred;
                    s.choice.pending_card = c;
                    pick_3_distinct_discover_cards(s, pp, pn, s.choice.discover_ids);
                    s.choice.num_candidates = 3;
                    for (uint8_t k = 0; k < 3; ++k) s.choice.candidates[k] = k;
                    entered_choice = true;
                }
                break;
            }
            case CardId::APOTHEOSIS: {
                for (int i = 0; i < s.player.hand.count; ++i) upgrade_card_in_place(s.player.hand.cards[i]);
                for (int i = 0; i < s.player.draw.count; ++i) upgrade_card_in_place(s.player.draw.cards[i]);
                for (int i = 0; i < s.player.discard.count; ++i) upgrade_card_in_place(s.player.discard.cards[i]);
                for (int i = 0; i < s.player.exhaust.count; ++i) upgrade_card_in_place(s.player.exhaust.cards[i]);
                break;
            }
            case CardId::APPARITION: {
                apply_power_ex(s, s.player.powers, PowerId::INTANGIBLE_POWER, magic, true, false, depth);
                break;
            }
            case CardId::BIASED_COGNITION: {
                apply_power_ex(s, s.player.powers, PowerId::FOCUS_POWER, magic, true, false, depth);
                apply_power_ex(s, s.player.powers, PowerId::BIASED_COGNITION_POWER, 1, true, false, depth);
                break;
            }
            case CardId::BRIGHTEST_FLAME: {
                s.player.energy = static_cast<int8_t>(std::min<int>(99, s.player.energy + magic));
                draw_cards(s, magic, false, depth + 1);
                s.player.max_hp = static_cast<int16_t>(std::max<int>(1, s.player.max_hp - base_dmg));
                if (s.player.hp > s.player.max_hp) s.player.hp = s.player.max_hp;
                break;
            }
            case CardId::FORBIDDEN_GRIMOIRE:
                apply_power_ex(s, s.player.powers, PowerId::FORBIDDEN_GRIMOIRE_POWER, magic, true, false, depth);
                break;
            case CardId::MAUL: {
                int ml_hits = ts_hits(2);
                for (int h = 0; h < ml_hits && !target_ti_died && s.enemies[ti].alive; ++h)
                    do_single_atk(ti, base_dmg + c.misc);
                c.misc = static_cast<int16_t>(c.misc + magic);
                for (int i = 0; i < s.player.hand.count; ++i)
                    if (s.player.hand.cards[i].id == CardId::MAUL) s.player.hand.cards[i].misc = static_cast<int16_t>(s.player.hand.cards[i].misc + magic);
                for (int i = 0; i < s.player.draw.count; ++i)
                    if (s.player.draw.cards[i].id == CardId::MAUL) s.player.draw.cards[i].misc = static_cast<int16_t>(s.player.draw.cards[i].misc + magic);
                for (int i = 0; i < s.player.discard.count; ++i)
                    if (s.player.discard.cards[i].id == CardId::MAUL) s.player.discard.cards[i].misc = static_cast<int16_t>(s.player.discard.cards[i].misc + magic);
                for (int i = 0; i < s.player.exhaust.count; ++i)
                    if (s.player.exhaust.cards[i].id == CardId::MAUL) s.player.exhaust.cards[i].misc = static_cast<int16_t>(s.player.exhaust.cards[i].misc + magic);
                break;
            }
            case CardId::METEOR_SHOWER: {
                do_aoe_atk(base_dmg, 1);
                for (int i = 0; i < s.num_enemies && !s.done; ++i) {
                    if (s.enemies[i].alive && !(s.enemies[i].flags & EF_REVIVING)) {
                        apply_power_ex(s, s.enemies[i].powers, PowerId::WEAK_POWER, magic, true, false, depth);
                    }
                }
                for (int i = 0; i < s.num_enemies && !s.done; ++i) {
                    if (s.enemies[i].alive && !(s.enemies[i].flags & EF_REVIVING)) {
                        apply_power_ex(s, s.enemies[i].powers, PowerId::VULNERABLE_POWER, magic, true, false, depth);
                    }
                }
                break;
            }
            case CardId::NEOWS_FURY: {
                do_single_atk(ti, base_dmg);
                int take = std::min<int>(magic, std::min<int>(s.player.discard.count, MAX_HAND - s.player.hand.count));
                for (int k = 0; k < take; ++k) {
                    int pick = s.card_select_rng.next_int(s.player.discard.count);
                    s.player.hand.push_back(s.player.discard.remove_at(pick));
                }
                break;
            }
            case CardId::QUADCAST: {
                if (s.player.orb_count > 0) {
                    for (int q = 0; q < 4 && !s.done && s.player.orb_count > 0; ++q) {
                        evoke_orb_at(s, 0, /*dequeue=*/(q == 3));
                    }
                }
                break;
            }
            case CardId::RELAX: {
                do_card_block(base_blk);
                apply_power_ex(s, s.player.powers, PowerId::DRAW_CARDS_NEXT_TURN_POWER, magic, true, false, depth);
                apply_power_ex(s, s.player.powers, PowerId::ENERGY_NEXT_TURN_POWER, magic, true, false, depth);
                break;
            }
            case CardId::SUPPRESS: {
                do_single_atk(ti, base_dmg);
                if (!target_ti_died && s.enemies[ti].alive)
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::WEAK_POWER, magic, true, false, depth);
                break;
            }
            case CardId::THE_SEALED_THRONE:
                apply_power_ex(s, s.player.powers, PowerId::THE_SEALED_THRONE_POWER, magic, true, false, depth);
                break;
            case CardId::WHISTLE: {
                do_single_atk(ti, base_dmg);
                if (!target_ti_died && s.enemies[ti].alive) {
                    s.enemies[ti].stunned = 1;
                    s.enemies[ti].flags2 |= EF2_STUN_RESUME;
                    s.enemies[ti].intent_type = INTENT_UNKNOWN;
                    s.enemies[ti].intent_dmg = 0;
                    s.enemies[ti].intent_hits = 0;
                }
                break;
            }
            case CardId::WISH: {
                if (s.player.draw.count > 0 && s.player.hand.count < MAX_HAND) {
                    if (is_auto_play) {
                        int pick = s.card_select_rng.next_int(s.player.draw.count);
                        s.player.hand.push_back(s.player.draw.remove_at(pick));
                    } else {
                        uint8_t idx[MAX_PILE];
                        const int dcnt = std::min<int>(s.player.draw.count, MAX_PILE);
                        for (int i = 0; i < dcnt; ++i) idx[i] = static_cast<uint8_t>(i);
                        std::sort(idx, idx + dcnt, [&](uint8_t a, uint8_t b) {
                            return canonical_draw_card_less(s.player.draw.cards[a], s.player.draw.cards[b]);
                        });
                        s.choice = ChoiceState{};
                        s.choice.mode = CHOICE_DROPLET_PRECOG;
                        s.choice.pending_exhaust = should_exhaust ? 1 : 0;
                        s.choice.pending_rupture_str = rupture_deferred;
                        s.choice.pending_card = c;
                        const uint8_t lim = static_cast<uint8_t>(std::min<int>(MAX_CHOICE_CANDS, dcnt));
                        for (uint8_t k = 0; k < lim; ++k) s.choice.candidates[k] = idx[k];
                        s.choice.num_candidates = lim;
                        entered_choice = true;
                    }
                }
                break;
            }
            case CardId::WRAITH_FORM: {
                apply_power_ex(s, s.player.powers, PowerId::INTANGIBLE_POWER, magic, true, false, depth);
                apply_power_ex(s, s.player.powers, PowerId::WRAITH_FORM_POWER, 1, true, false, depth);
                break;
            }

            // ---------- Singleplayer Event Cards (23) ----------
            case CardId::CALTROPS:
                apply_power_ex(s, s.player.powers, PowerId::THORNS_POWER, magic, true, false, depth);
                break;

            case CardId::DISTRACTION: {
                const CardId* sp = nullptr; int sn = 0; char_skill_pool(s, sp, sn);
                CardId gen_id = sp[s.combat_rng.next_int(sn)];
                CardInstance gen = make_generated_card(s, gen_id, /*free_this_turn=*/true);
                if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(gen);
                else s.player.discard.push_back(gen);
                break;
            }
            case CardId::DUAL_WIELD: {
                int cands[MAX_HAND];
                int cnt = 0;
                for (int i = 0; i < s.player.hand.count; ++i) {
                    CardType ht = get_card_meta(s.player.hand.cards[i].id).type;
                    if (ht == CT_ATTACK || ht == CT_POWER) cands[cnt++] = i;
                }
                if (cnt > 0) {
                    int pick = cands[s.card_select_rng.next_int(cnt)];
                    CardInstance src_c = s.player.hand.cards[pick];
                    for (int k = 0; k < magic && !s.done; ++k) {
                        CardInstance clone = src_c;
                        clone.sort_key = s.next_sort_key++;
                        clone.deck_slot = 0xFF;
                        clone.enchant_flags &= static_cast<uint8_t>(~CEF_PLAYED_TURN);
                        if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(clone);
                        else if (s.player.discard.count < MAX_PILE) s.player.discard.push_back(clone);
                        on_card_generated_by_player(s, depth + 1);
                    }
                }
                break;
            }
            case CardId::ENLIGHTENMENT: {
                for (int i = 0; i < s.player.hand.count; ++i) {
                    CardInstance& hc = s.player.hand.cards[i];
                    const CardMeta hm = get_card_meta(hc.id);
                    if (hm.meta_flags & CMF_XCOST) continue;
                    int cur_c = get_card_local_energy_cost(s, hc, hm);
                    if (upg) {
                        // Exact sts2.dll Enlightenment+: SetThisCombat(1, reduceOnly: true).
                        // Check permanent combat cost (ignoring transient CF_FREE_TURN & cost_delta_turn) so:
                        // 1) A 3-cost card with CF_FREE_TURN still gets permanent cost_override=1 for future turns;
                        // 2) A 0-cost card temporarily raised to 3 by SneckoOil only drops to 1 this turn (NOT permanently!).
                        int perm_c = (hc.flags & CF_FREE_COMBAT)
                            ? 0
                            : std::max(0, get_card_unclamped_base_cost(s, hc, hm, /*include_turn_mods=*/false));
                        if (perm_c > 1) {
                            hc.cost_override = 1;
                            hc.cost_override_base_cnt = (hc.id == CardId::PINPOINT) ? s.player.skills_played_turn
                                : ((hc.id == CardId::STOMP) ? static_cast<uint8_t>(std::min<uint16_t>(255, s.player.attacks_played_turn)) : 0);
                            hc.cost_delta_combat = 0;
                            hc.cost_delta_until_played = 0;
                            if (hc.id == CardId::UP_MY_SLEEVE || hc.id == CardId::FRANTIC_ESCAPE) hc.misc = 0;
                            if (!(hc.flags & CF_FREE_TURN)) {
                                // Preserve a lower transient cost this turn (e.g. SneckoOil 0 -> stay 0), clamp >1 down to 1!
                                hc.cost_delta_turn = (cur_c < 1) ? static_cast<int8_t>(cur_c - 1) : 0;
                            }
                        } else if (cur_c > 1) {
                            // Permanent cost is already <= 1 (e.g. 0-cost card under SneckoOil 3): cap only this turn to 1!
                            hc.cost_delta_turn = static_cast<int8_t>(std::clamp<int>(static_cast<int>(hc.cost_delta_turn) - (cur_c - 1), -120, 120));
                        }
                    } else if (cur_c > 1) {
                        hc.cost_delta_turn = static_cast<int8_t>(std::clamp<int>(static_cast<int>(hc.cost_delta_turn) - (cur_c - 1), -120, 120));
                    }
                }
                break;
            }
            case CardId::ENTRENCH: {
                // Entrench.cs + ShadowmeldPower.cs: ValueProp.Unpowered | ValueProp.Move with cardSource=this ->
                // ignores Dex/Frail/NoBlock, adds Nimble, and respects Unmovable, Shadowmeld (2^Amount), Vambrace, PaelsLegion!
                int32_t eb = static_cast<int32_t>(s.player.block) + calc_enchant_block_add(c);
                if (eb > 0) {
                    int16_t unmov = s.player.powers.get(PowerId::UNMOVABLE_POWER);
                    if (unmov > 0 && s.player.block_cards_this_turn < unmov) eb *= 2;
                    int16_t smeld = s.player.powers.get(PowerId::SHADOWMELD_POWER);
                    if (smeld > 0) {
                        int shift = std::min<int>(10, static_cast<int>(smeld));
                        eb = std::min<int32_t>(9999, eb << shift);
                    }
                    if ((s.player.relic_mask & RF_VAMBRACE) && !(s.player.relic_flags & RRF_VAMBRACE_USD)) eb *= 2;
                    if ((s.player.relic_mask2 & RF2_PAELS_LEGION) && s.player.paels_legion_cd == 0) eb *= 2;
                    gain_player_block(s, eb, true);
                    gained_card_block = true;
                }
                break;
            }
            case CardId::EXTERMINATE: {
                do_aoe_atk(base_dmg, ts_hits(magic));
                break;
            }
            case CardId::FEEDING_FRENZY: {
                apply_power_ex(s, s.player.powers, PowerId::FEEDING_FRENZY_POWER, magic, true, false, depth);
                break;
            }
            case CardId::GOD_BYRD: {
                apply_power_ex(s, s.player.powers, PowerId::GOD_BYRD_POWER, magic, true, false, depth);
                break;
            }
            case CardId::HELLO_WORLD: {
                apply_power_ex(s, s.player.powers, PowerId::HELLO_WORLD_POWER, magic, true, false, depth);
                break;
            }
            case CardId::METAMORPHOSIS: {
                const CardId* ap = nullptr; int an = 0; char_attack_pool(s, ap, an);
                for (int k = 0; k < magic && s.player.draw.count < MAX_PILE && !s.done; ++k) {
                    CardId gen_id = ap[s.combat_rng.next_int(an)];
                    CardInstance gen = make_generated_card(s, gen_id, /*free_this_turn=*/false);
                    gen.flags |= CF_FREE_COMBAT;
                    insert_card_into_draw_random(s, gen);
                }
                break;
            }
            case CardId::MIGHTY_SHIELD: {
                do_card_block(base_blk);
                for (int k = 0; k < magic && s.player.draw.count < MAX_PILE && !s.done; ++k) {
                    insert_card_into_draw_random(s, make_status_card(s, CardId::DAZED));
                    on_card_generated_by_player(s, depth + 1, /*is_status=*/true);
                }
                break;
            }
            case CardId::MIGHTY_WEAPON: {
                do_aoe_atk(base_dmg, 1);
                for (int k = 0; k < magic && s.player.draw.count < MAX_PILE && !s.done; ++k) {
                    insert_card_into_draw_random(s, make_status_card(s, CardId::DAZED));
                    on_card_generated_by_player(s, depth + 1, /*is_status=*/true);
                }
                break;
            }
            case CardId::OUTMANEUVER: {
                apply_power_ex(s, s.player.powers, PowerId::ENERGY_NEXT_TURN_POWER, magic, true, false, depth);
                break;
            }
            case CardId::REBOUND: {
                do_single_atk(ti, base_dmg);
                apply_power_ex(s, s.player.powers, PowerId::REBOUND_POWER, magic, true, false, depth);
                break;
            }
            case CardId::RIP_AND_TEAR: {
                int rt_hits = ts_hits(magic);
                for (int h = 0; h < rt_hits; ++h) {
                    int rt = pick_random_alive_enemy(s);
                    if (rt < 0) break;
                    do_single_atk(rt, base_dmg);
                }
                break;
            }
            case CardId::SQUASH: {
                do_single_atk(ti, base_dmg);
                if (!target_ti_died && s.enemies[ti].alive)
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::VULNERABLE_POWER, magic, true, false, depth);
                break;
            }
            case CardId::STACK: {
                do_card_block(static_cast<int32_t>(s.player.discard.count) + base_blk);
                break;
            }
            case CardId::TORIC_TOUGHNESS: {
                int32_t gained = do_card_block(base_blk);
                if (gained > 0) {
                    bool found = false;
                    for (int pk = 0; pk < s.player.powers.count; ++pk) {
                        if (s.player.powers.slots[pk].id == PowerId::TORIC_TOUGHNESS_POWER) {
                            s.player.powers.slots[pk].amount = static_cast<int16_t>(std::min<int32_t>(9999, s.player.powers.slots[pk].amount + gained));
                            s.player.powers.slots[pk].skip_next_tick = static_cast<uint8_t>(magic);
                            found = true;
                            break;
                        }
                    }
                    if (!found) {
                        s.player.powers.set(PowerId::TORIC_TOUGHNESS_POWER, static_cast<int16_t>(gained));
                        for (int pk = 0; pk < s.player.powers.count; ++pk) {
                            if (s.player.powers.slots[pk].id == PowerId::TORIC_TOUGHNESS_POWER) {
                                s.player.powers.slots[pk].skip_next_tick = static_cast<uint8_t>(magic);
                                break;
                            }
                        }
                    }
                }
                break;
            }

            case CardId::UNDEATH: {
                do_card_block(base_blk);
                if (!s.done) {
                    CardInstance copy = c;
                    copy.sort_key = s.next_sort_key++;
                    copy.deck_slot = 0xFF;
                    if (s.player.discard.count < MAX_PILE) s.player.discard.push_back(copy);
                    on_card_generated_by_player(s, depth + 1);
                }
                break;
            }

            // =====================================================================
            // Silent Cards (86 SP cards + Shiv token; Suppress & WraithForm above)
            // =====================================================================
            case CardId::SHIV: {
                if (meta.target == TT_ALL_ENEMY) {
                    do_aoe_atk(base_dmg, 1);
                } else {
                    do_single_atk(ti, base_dmg);
                }
                break;
            }
            case CardId::STRIKE_SILENT:
            case CardId::BACKSTAB:
            case CardId::SLICE:
            case CardId::PINPOINT: {
                do_single_atk(ti, base_dmg);
                break;
            }
            case CardId::DEFEND_SILENT:
            case CardId::DEFLECT:
            case CardId::UNTOUCHABLE: {
                do_card_block(base_blk);
                break;
            }
            case CardId::NEUTRALIZE:
            case CardId::SUCKER_PUNCH: {
                do_single_atk(ti, base_dmg);
                if (!target_ti_died && s.enemies[ti].alive) {
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::WEAK_POWER, magic, true, false, depth);
                }
                break;
            }
            case CardId::ASSASSINATE: {
                do_single_atk(ti, base_dmg);
                if (!target_ti_died && s.enemies[ti].alive) {
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::VULNERABLE_POWER, magic, true, false, depth);
                }
                break;
            }
            case CardId::DAGGER_SPRAY: {
                do_aoe_atk(base_dmg, ts_hits(magic));
                break;
            }
            case CardId::FLICK_FLACK:
            case CardId::GRAND_FINALE: {
                do_aoe_atk(base_dmg, 1);
                break;
            }
            case CardId::DASH: {
                do_card_block(base_blk);
                do_single_atk(ti, base_dmg);
                break;
            }
            case CardId::ECHOING_SLASH: {
                int attacks = 1;
                int safety = 0;
                while (attacks-- > 0 && !s.done && s.player.hp > 0 && safety++ < 20) {
                    int snap_n = std::min<int>(s.num_enemies, MAX_ENEMIES);
                    uint8_t snap_alive[MAX_ENEMIES] = {};
                    bool any_target = false;
                    for (int i = 0; i < snap_n; ++i) {
                        if (s.enemies[i].alive && !(s.enemies[i].flags & EF_REVIVING)) { snap_alive[i] = 1; any_target = true; }
                    }
                    if (!any_target) break;
                    did_attack_hit = true;
                    int wave_kills = 0;
                    for (int i = 0; i < snap_n && !s.done && s.player.hp > 0; ++i) {
                        if (!snap_alive[i] || !s.enemies[i].alive) continue;
                        int16_t thorns = s.enemies[i].powers.get(PowerId::THORNS_POWER);
                        if (thorns > 0 && s.player.hp > 0) {
                            deal_damage_to_player(s, thorns, false, false, nullptr, nullptr);
                            if (s.player.hp <= 0) break;
                            if (!s.enemies[i].alive) { snap_alive[i] = 0; continue; }
                        }
                        const double es_kf = (s.num_players > 1 && s.enemies[i].knockdown_flanking_mult[s.actor_slot & 1u] > 1)
                            ? static_cast<double>(s.enemies[i].knockdown_flanking_mult[s.actor_slot & 1u]) : 1.0;
                        int32_t d = calc_attack_damage_f(calc_enchant_attack_base(base_dmg, c) + static_cast<double>(atk_relic_bonus), s.player.powers, s.enemies[i].powers, true, false, slow_cards_before, false, has_paper_phrog, pen_nib_double, gigant_triple, false, false, 0, false, false, false, false, false, false, false, false, false, es_kf);
                        bool hit_died = false;
                        deal_damage_to_enemy_ex(s, i, d, /*is_attack=*/true, &hit_died, /*unblockable=*/false, nullptr);
                        if (hit_died) { snap_alive[i] = 0; wave_kills++; }
                    }
                    if (s.player.hp <= 0) break;
                    attacks += wave_kills;
                }
                break;
            }
            case CardId::FINISHER: {
                int prev_atks = std::max<int>(0, static_cast<int>(s.player.attacks_played_turn) - 1);
                int fh = ts_hits(prev_atks);
                did_attack_hit = true; // AttackCommand.Execute() consumes VigorPower even at 0 hits!
                for (int h = 0; h < fh && !s.done; ++h) do_single_atk(ti, base_dmg);
                break;
            }
            case CardId::FLECHETTES: {
                int skl_cnt = 0;
                for (int i = 0; i < s.player.hand.count; ++i) {
                    const CardInstance& hc = s.player.hand.cards[i];
                    if (get_effective_card_type(hc, get_card_meta(hc.id)) == CT_SKILL) skl_cnt++;
                }
                int fh = ts_hits(skl_cnt);
                did_attack_hit = true; // AttackCommand.Execute() consumes VigorPower even at 0 hits!
                for (int h = 0; h < fh && !s.done; ++h) do_single_atk(ti, base_dmg);
                break;
            }
            case CardId::LEADING_STRIKE: {
                do_single_atk(ti, base_dmg);
                if (!s.done) create_shivs_in_hand(s, magic);
                break;
            }
            case CardId::MEMENTO_MORI: {
                int lowest_idx = -1;
                int32_t lowest_hp = 0x7FFFFFFF;
                for (int i = 0; i < s.num_enemies; ++i) {
                    if (s.enemies[i].alive && !(s.enemies[i].flags & EF_REVIVING)) {
                        if (s.enemies[i].hp < lowest_hp) {
                            lowest_hp = s.enemies[i].hp;
                            lowest_idx = i;
                        }
                    }
                }
                if (lowest_idx >= 0) do_single_atk(lowest_idx, base_dmg);
                break;
            }
            case CardId::MURDER: {
                do_single_atk(ti, 1 + static_cast<int32_t>(s.player.cards_drawn_combat));
                break;
            }
            case CardId::POISONED_STAB: {
                do_single_atk(ti, base_dmg);
                if (!target_ti_died && s.enemies[ti].alive) {
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::POISON_POWER, magic, true, false, depth);
                }
                break;
            }
            case CardId::POUNCE: {
                do_single_atk(ti, base_dmg);
                if (!s.done) apply_power_ex(s, s.player.powers, PowerId::FREE_SKILL_POWER, 1, true, false, depth);
                break;
            }
            case CardId::PRECISE_CUT: {
                // PreciseCut.cs: passes unclamped (base_dmg - 2*hand.count) into ModifyDamage; clamped >= 0 AFTER Strength/Vigor/Enchants!
                int32_t pd = static_cast<int32_t>(base_dmg) - 2 * static_cast<int32_t>(s.player.hand.count);
                do_single_atk(ti, pd);
                break;
            }
            case CardId::PREDATOR: {
                do_single_atk(ti, base_dmg);
                if (!s.done) apply_power_ex(s, s.player.powers, PowerId::DRAW_CARDS_NEXT_TURN_POWER, magic, true, false, depth);
                break;
            }
            case CardId::RICOCHET: {
                int rh = ts_hits(magic);
                for (int h = 0; h < rh && !s.done; ++h) {
                    int rt = pick_random_alive_enemy(s);
                    if (rt < 0) break;
                    do_single_atk(rt, base_dmg);
                }
                break;
            }
            case CardId::SKEWER: {
                int xh = ts_hits(x_energy);
                did_attack_hit = true; // AttackCommand.Execute() consumes VigorPower even at X=0!
                for (int h = 0; h < xh && !s.done; ++h) do_single_atk(ti, base_dmg);
                break;
            }
            case CardId::STRANGLE: {
                do_single_atk(ti, base_dmg);
                if (!target_ti_died && s.enemies[ti].alive) {
                    const int16_t str_b = s.enemies[ti].powers.get(PowerId::STRANGLE_POWER);
                    if (apply_power_ex(s, s.enemies[ti].powers, PowerId::STRANGLE_POWER, magic, true, false, depth)) {
                        const int16_t str_d = static_cast<int16_t>(s.enemies[ti].powers.get(PowerId::STRANGLE_POWER) - str_b);
                        if (str_d > 0) s.enemies[ti].strangle_by_slot[s.actor_slot & 1u] = static_cast<int16_t>(std::min<int32_t>(30000, s.enemies[ti].strangle_by_slot[s.actor_slot & 1u] + str_d));
                    }
                }
                break;
            }
            case CardId::THE_HUNT: {
                if (do_single_atk(ti, base_dmg)) {
                    apply_power_ex(s, s.player.powers, PowerId::THE_HUNT_POWER, 1, true, false, depth);
                }
                break;
            }
            // Silent discard-choice cards: Survivor, Acrobatics, DaggerThrow, Prepared, HiddenDaggers
            case CardId::SURVIVOR:
            case CardId::ACROBATICS:
            case CardId::DAGGER_THROW:
            case CardId::PREPARED:
            case CardId::HIDDEN_DAGGERS: {
                int need_disc = 1;
                uint8_t post_shivs = 0;
                if (c.id == CardId::SURVIVOR) {
                    do_card_block(base_blk);
                    if (check_combat_end(s)) break;
                    need_disc = 1;
                } else if (c.id == CardId::ACROBATICS) {
                    draw_cards(s, magic, false, depth + 1);
                    need_disc = 1;
                } else if (c.id == CardId::DAGGER_THROW) {
                    do_single_atk(ti, base_dmg);
                    if (check_combat_end(s)) break;
                    draw_cards(s, 1, false, depth + 1);
                    need_disc = 1;
                } else if (c.id == CardId::PREPARED) {
                    draw_cards(s, magic, false, depth + 1);
                    need_disc = magic;
                } else { // HIDDEN_DAGGERS
                    need_disc = 2;
                    post_shivs = static_cast<uint8_t>(2u | (upg ? 0x10u : 0u));
                }
                if (!s.done && s.player.hand.count > 0) {
                    if (s.player.hand.count <= need_disc) {
                        CardInstance snap[MAX_HAND];
                        int n_snap = s.player.hand.count;
                        for (int i = 0; i < n_snap; ++i) snap[i] = s.player.hand.cards[i];
                        s.player.hand.clear();
                        discard_cards_batch(s, snap, n_snap, 0, depth + 1);
                        if (!s.done && post_shivs > 0) {
                            create_shivs_in_hand(s, post_shivs & 0x0F, (post_shivs & 0x10) != 0);
                        }
                    } else if (!is_auto_play && s.choice.mode == CHOICE_NONE) {
                        s.choice = ChoiceState{};
                        s.choice.mode = CHOICE_DISCARD_HAND;
                        s.choice.pending_draw = static_cast<uint8_t>(need_disc);
                        s.choice.pending_str = post_shivs;
                        s.choice.pending_curse_rank = s.player.discard.count;
                        s.choice.pending_exhaust = should_exhaust ? 1 : 0;
                        s.choice.pending_rupture_str = rupture_deferred;
                        s.choice.pending_card = c;
                        const uint8_t lim = std::min<uint8_t>(s.player.hand.count, MAX_HAND);
                        for (uint8_t k = 0; k < lim; ++k) s.choice.candidates[k] = k;
                        s.choice.num_candidates = lim;
                        entered_choice = true;
                    } else {
                        CardInstance snap[MAX_HAND];
                        int n_snap = 0;
                        for (int k = 0; k < need_disc && s.player.hand.count > 0; ++k) {
                            int pick = s.card_select_rng.next_int(s.player.hand.count);
                            snap[n_snap++] = s.player.hand.remove_at(pick);
                        }
                        discard_cards_batch(s, snap, n_snap, 0, depth + 1);
                        if (!s.done && post_shivs > 0) {
                            create_shivs_in_hand(s, post_shivs & 0x0F, (post_shivs & 0x10) != 0);
                        }
                    }
                } else if (!s.done && post_shivs > 0) {
                    create_shivs_in_hand(s, post_shivs & 0x0F, (post_shivs & 0x10) != 0);
                }
                break;
            }
            case CardId::ADRENALINE: {
                s.player.energy = static_cast<int8_t>(std::min<int32_t>(99, s.player.energy + magic));
                draw_cards(s, 2, false, depth + 1);
                break;
            }
            case CardId::ANTICIPATE: {
                apply_power_ex(s, s.player.powers, PowerId::ANTICIPATE_POWER, magic, true, false, depth);
                break;
            }
            case CardId::BACKFLIP: {
                do_card_block(base_blk);
                if (!s.done) draw_cards(s, magic, false, depth + 1);
                break;
            }
            case CardId::BLADE_DANCE: {
                create_shivs_in_hand(s, magic);
                break;
            }
            case CardId::BLADE_OF_INK: {
                create_shivs_in_hand(s, magic, false, EnchantId::INKY, 1);
                break;
            }
            case CardId::BLUR: {
                do_card_block(base_blk);
                if (!s.done) apply_power_ex(s, s.player.powers, PowerId::BLUR_POWER, magic, true, false, depth);
                break;
            }
            case CardId::BOUNCING_FLASK: {
                for (int k = 0; k < magic && !s.done; ++k) {
                    int rt = pick_random_alive_enemy(s);
                    if (rt < 0) break;
                    apply_power_ex(s, s.enemies[rt].powers, PowerId::POISON_POWER, 3, true, false, depth);
                }
                break;
            }
            case CardId::BUBBLE_BUBBLE: {
                if (s.enemies[ti].alive && s.enemies[ti].powers.get(PowerId::POISON_POWER) > 0) {
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::POISON_POWER, magic, true, false, depth);
                }
                break;
            }
            case CardId::BULLET_TIME: {
                for (int i = 0; i < s.player.hand.count; ++i) {
                    if (!(get_card_meta(s.player.hand.cards[i].id).meta_flags & CMF_XCOST)) {
                        s.player.hand.cards[i].flags |= CF_FREE_TURN;
                    }
                }
                apply_power_ex(s, s.player.powers, PowerId::NO_DRAW_POWER, 1, true, false, depth);
                break;
            }
            case CardId::BURST: {
                apply_power_ex(s, s.player.powers, PowerId::BURST_POWER, magic, true, false, depth);
                break;
            }
            case CardId::CALCULATED_GAMBLE: {
                int n = s.player.hand.count;
                if (n > 0) {
                    CardInstance snap[MAX_HAND];
                    for (int i = 0; i < n; ++i) snap[i] = s.player.hand.cards[i];
                    s.player.hand.clear();
                    discard_cards_batch(s, snap, n, n, depth + 1);
                }
                break;
            }
            case CardId::CLOAK_AND_DAGGER: {
                do_card_block(base_blk);
                if (!s.done) create_shivs_in_hand(s, magic);
                break;
            }
            case CardId::CORROSIVE_WAVE: {
                apply_power_ex(s, s.player.powers, PowerId::CORROSIVE_WAVE_POWER, magic, true, false, depth);
                break;
            }
            case CardId::DEADLY_POISON:
            case CardId::SNAKEBITE: {
                if (s.enemies[ti].alive) {
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::POISON_POWER, magic, true, false, depth);
                }
                break;
            }
            case CardId::DODGE_AND_ROLL: {
                int32_t gained = do_card_block(base_blk);
                if (gained > 0 && !s.done) {
                    int16_t bnt_amt = static_cast<int16_t>(std::min<int32_t>(9999, gained));
                    apply_power_ex(s, s.player.powers, PowerId::BLOCK_NEXT_TURN_POWER, bnt_amt, true, false, depth);
                }
                break;
            }
            case CardId::ESCAPE_PLAN: {
                if (draw_one_card_return_type(s, depth + 1) == CT_SKILL && !s.done) {
                    do_card_block(base_blk);
                }
                break;
            }
            case CardId::EXPERTISE: {
                draw_cards(s, magic, false, depth + 1);
                if (!s.done) apply_power_ex(s, s.player.powers, PowerId::RETAIN_HAND_POWER, 1, true, false, depth);
                break;
            }
            case CardId::EXPOSE: {
                if (s.enemies[ti].alive) {
                    // Expose.cs: calls CreatureCmd.LoseBlock -> triggers AfterBlockBroken (Burrowed stun / HandDrill) BEFORE stripping Artifact!
                    const bool had_block = (s.enemies[ti].block > 0);
                    s.enemies[ti].block = 0;
                    if (had_block) on_enemy_block_broken(s, ti);
                    if (s.enemies[ti].alive) {
                        s.enemies[ti].powers.set(PowerId::ARTIFACT_POWER, 0);
                        apply_power_ex(s, s.enemies[ti].powers, PowerId::VULNERABLE_POWER, magic, true, false, depth);
                    }
                }
                break;
            }
            case CardId::HAND_TRICK: {
                do_card_block(base_blk);
                if (!s.done) {
                    uint8_t cands[MAX_HAND];
                    uint8_t nc = 0;
                    for (uint8_t i = 0; i < s.player.hand.count && i < MAX_HAND; ++i) {
                        const CardInstance& hc = s.player.hand.cards[i];
                        if (get_effective_card_type(hc, get_card_meta(hc.id)) == CT_SKILL && !is_card_sly(hc)) {
                            cands[nc++] = i;
                        }
                    }
                    if (nc == 1) {
                        s.player.hand.cards[cands[0]].enchant_flags |= CEF_SLY_TURN;
                    } else if (nc >= 2) {
                        if (!is_auto_play && s.choice.mode == CHOICE_NONE) {
                            s.choice = ChoiceState{};
                            s.choice.mode = CHOICE_HAND_TRICK_SLY;
                            s.choice.pending_exhaust = should_exhaust ? 1 : 0;
                            s.choice.pending_rupture_str = rupture_deferred;
                            s.choice.pending_card = c;
                            for (uint8_t k = 0; k < nc; ++k) s.choice.candidates[k] = cands[k];
                            s.choice.num_candidates = nc;
                            entered_choice = true;
                        } else {
                            uint8_t pick = cands[s.card_select_rng.next_int(nc)];
                            s.player.hand.cards[pick].enchant_flags |= CEF_SLY_TURN;
                        }
                    }
                }
                break;
            }
            case CardId::HAZE: {
                for (int i = 0; i < s.num_enemies && !s.done; ++i) {
                    if (s.enemies[i].alive && !(s.enemies[i].flags & EF_REVIVING)) {
                        apply_power_ex(s, s.enemies[i].powers, PowerId::POISON_POWER, magic, true, false, depth);
                    }
                }
                const int16_t wk = upg ? 2 : 1;
                for (int i = 0; i < s.num_enemies && !s.done; ++i) {
                    if (s.enemies[i].alive && !(s.enemies[i].flags & EF_REVIVING)) {
                        apply_power_ex(s, s.enemies[i].powers, PowerId::WEAK_POWER, wk, true, false, depth);
                    }
                }
                break;
            }
            case CardId::KNIFE_TRAP: {
                // KnifeTrap.cs: upgrade Exhausted Shivs if upgraded, then pop & auto-play each one-by-one!
                // Guard depth < 9 (never delete Shivs from Exhaust) and stop targeting slot ti if the original entity died (Axebot StockPower)!
                uint16_t shiv_keys[MAX_PILE];
                int n_sh = 0;
                for (int i = 0; i < s.player.exhaust.count; ++i) {
                    if (is_shiv_card(s.player.exhaust.cards[i].id)) {
                        if (upg) upgrade_card_in_place(s.player.exhaust.cards[i]);
                        if (n_sh < MAX_PILE) shiv_keys[n_sh++] = s.player.exhaust.cards[i].sort_key;
                    }
                }
                if (depth < 9 && ti >= 0 && ti < s.num_enemies) {
                    const MonsterId orig_id = s.enemies[ti].id;
                    const int16_t orig_max_hp = s.enemies[ti].max_hp;
                    const uint8_t orig_ctr = s.enemies[ti].counter;
                    const int16_t orig_stock = s.enemies[ti].powers.get(PowerId::STOCK_POWER);
                    const bool orig_about_to_blow = (s.enemies[ti].flags & EF_ABOUT_TO_BLOW) != 0;
                    for (int k = 0; k < n_sh && !s.done; ++k) {
                        const bool same_living_target =
                            s.enemies[ti].alive && !(s.enemies[ti].flags & EF_REVIVING) &&
                            s.enemies[ti].id == orig_id &&
                            s.enemies[ti].max_hp == orig_max_hp &&
                            s.enemies[ti].counter == orig_ctr &&
                            s.enemies[ti].powers.get(PowerId::STOCK_POWER) == orig_stock &&
                            (((s.enemies[ti].flags & EF_ABOUT_TO_BLOW) != 0) == orig_about_to_blow);
                        // KnifeTrap.cs + AutoPlayCmd.cs:246-262: if original target died (without FanOfKnives),
                        // remaining exhausted Shivs STILL auto-play as fizzle plays (target=-1: zero damage to
                        // replacement Axebot, while still firing Afterimage/SerpentForm/Kunai/Shuriken/Finisher/FeelNoPain)!
                        const int shiv_tgt = (same_living_target || s.player.powers.get(PowerId::FAN_OF_KNIVES_POWER) > 0) ? ti : -1;
                        int eidx = -1;
                        for (int i = 0; i < s.player.exhaust.count; ++i) {
                            if (s.player.exhaust.cards[i].sort_key == shiv_keys[k]) { eidx = i; break; }
                        }
                        if (eidx < 0) continue;
                        CardInstance sh = s.player.exhaust.remove_at(eidx);
                        execute_card_play(s, sh, shiv_tgt, /*is_auto_play=*/true, /*force_exhaust=*/false, 0, depth + 1);
                        if (check_combat_end(s)) break;
                    }
                }
                break;
            }
            case CardId::LEG_SWEEP: {
                do_card_block(base_blk);
                if (!s.done && s.enemies[ti].alive) {
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::WEAK_POWER, magic, true, false, depth);
                }
                break;
            }
            case CardId::MALAISE: {
                int amt = x_energy + (upg ? 1 : 0);
                if (amt > 0 && s.enemies[ti].alive) {
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::STRENGTH_POWER, static_cast<int16_t>(-amt), true, false, depth);
                    if (s.enemies[ti].alive) {
                        apply_power_ex(s, s.enemies[ti].powers, PowerId::WEAK_POWER, static_cast<int16_t>(amt), true, false, depth);
                    }
                }
                break;
            }
            case CardId::MIRAGE: {
                int32_t sum_p = 0;
                for (int i = 0; i < s.num_enemies; ++i) {
                    if (s.enemies[i].alive) {
                        sum_p += std::max<int32_t>(0, s.enemies[i].powers.get(PowerId::POISON_POWER));
                    }
                }
                do_card_block(sum_p);
                break;
            }
            case CardId::NIGHTMARE: {
                if (s.player.hand.count == 1) {
                    store_nightmare_card(s, s.player.hand.cards[0]);
                } else if (s.player.hand.count >= 2) {
                    if (!is_auto_play && s.choice.mode == CHOICE_NONE) {
                        s.choice = ChoiceState{};
                        s.choice.mode = CHOICE_NIGHTMARE_HAND;
                        s.choice.pending_exhaust = should_exhaust ? 1 : 0;
                        s.choice.pending_rupture_str = rupture_deferred;
                        s.choice.pending_card = c;
                        const uint8_t lim = std::min<uint8_t>(s.player.hand.count, MAX_HAND);
                        for (uint8_t k = 0; k < lim; ++k) s.choice.candidates[k] = k;
                        s.choice.num_candidates = lim;
                        entered_choice = true;
                    } else {
                        int pick = s.card_select_rng.next_int(s.player.hand.count);
                        store_nightmare_card(s, s.player.hand.cards[pick]);
                    }
                }
                break;
            }
            case CardId::OUTBREAK: {
                int snap_n = std::min<int>(s.num_enemies, MAX_ENEMIES);
                uint8_t snap_alive[MAX_ENEMIES] = {};
                for (int i = 0; i < snap_n; ++i) {
                    if (s.enemies[i].alive && !(s.enemies[i].flags & EF_REVIVING)) snap_alive[i] = 1;
                }
                for (int i = 0; i < snap_n && !s.done; ++i) {
                    if (snap_alive[i] && s.enemies[i].alive) {
                        apply_power_ex(s, s.enemies[i].powers, PowerId::POISON_POWER, magic, true, false, depth);
                    }
                }
                for (int i = 0; i < snap_n && !s.done; ++i) {
                    if (snap_alive[i] && s.enemies[i].alive) {
                        trigger_enemy_poison(s, i);
                        if (check_combat_end(s)) break;
                    }
                }
                break;
            }
            case CardId::PIERCING_WAIL: {
                for (int i = 0; i < s.num_enemies && !s.done; ++i) {
                    if (s.enemies[i].alive && !(s.enemies[i].flags & EF_REVIVING)) {
                        apply_power_ex(s, s.enemies[i].powers, PowerId::PIERCING_WAIL_POWER, magic, true, false, depth);
                    }
                }
                break;
            }
            case CardId::REFLEX: {
                draw_cards(s, magic, false, depth + 1);
                break;
            }
            case CardId::SHADOWMELD: {
                apply_power_ex(s, s.player.powers, PowerId::SHADOWMELD_POWER, 1, true, false, depth);
                break;
            }
            case CardId::SHADOW_STEP: {
                int n = s.player.hand.count;
                if (n > 0) {
                    CardInstance snap[MAX_HAND];
                    for (int i = 0; i < n; ++i) snap[i] = s.player.hand.cards[i];
                    s.player.hand.clear();
                    discard_cards_batch(s, snap, n, 0, depth + 1);
                }
                if (!s.done) apply_power_ex(s, s.player.powers, PowerId::SHADOW_STEP_POWER, 1, true, false, depth);
                break;
            }
            case CardId::SIDESTEP: {
                apply_power_ex(s, s.player.powers, PowerId::ENERGY_NEXT_TURN_POWER, magic, true, false, depth);
                break;
            }
            case CardId::STORM_OF_STEEL: {
                int n = s.player.hand.count;
                if (n > 0) {
                    CardInstance snap[MAX_HAND];
                    for (int i = 0; i < n; ++i) snap[i] = s.player.hand.cards[i];
                    s.player.hand.clear();
                    discard_cards_batch(s, snap, n, 0, depth + 1);
                    if (!s.done) create_shivs_in_hand(s, n, upg);
                }
                break;
            }
            case CardId::TACTICIAN: {
                s.player.energy = static_cast<int8_t>(std::min<int32_t>(99, s.player.energy + magic));
                break;
            }
            case CardId::UP_MY_SLEEVE: {
                create_shivs_in_hand(s, magic);
                c.misc = static_cast<int16_t>(std::max<int>(-10, static_cast<int>(c.misc) - 1));
                break;
            }
            case CardId::ABRASIVE: {
                apply_power_ex(s, s.player.powers, PowerId::DEXTERITY_POWER, 1, true, false, depth);
                apply_power_ex(s, s.player.powers, PowerId::THORNS_POWER, magic, true, false, depth);
                break;
            }
            case CardId::ACCELERANT: {
                apply_power_ex(s, s.player.powers, PowerId::ACCELERANT_POWER, magic, true, false, depth);
                break;
            }
            case CardId::ACCURACY: {
                apply_power_ex(s, s.player.powers, PowerId::ACCURACY_POWER, magic, true, false, depth);
                break;
            }
            case CardId::AFTERIMAGE: {
                apply_power_ex(s, s.player.powers, PowerId::AFTERIMAGE_POWER, magic, true, false, depth);
                break;
            }
            case CardId::ENVENOM: {
                apply_power_ex(s, s.player.powers, PowerId::ENVENOM_POWER, magic, true, false, depth);
                break;
            }
            case CardId::FAN_OF_KNIVES: {
                apply_power_ex(s, s.player.powers, PowerId::FAN_OF_KNIVES_POWER, 1, true, false, depth);
                create_shivs_in_hand(s, magic);
                break;
            }
            case CardId::FOOTWORK: {
                apply_power_ex(s, s.player.powers, PowerId::DEXTERITY_POWER, magic, true, false, depth);
                break;
            }
            case CardId::INFINITE_BLADES: {
                apply_power_ex(s, s.player.powers, PowerId::INFINITE_BLADES_POWER, 1, true, false, depth);
                break;
            }
            case CardId::MASTER_PLANNER: {
                apply_power_ex(s, s.player.powers, PowerId::MASTER_PLANNER_POWER, 1, true, false, depth);
                break;
            }
            case CardId::NOXIOUS_FUMES: {
                apply_power_ex(s, s.player.powers, PowerId::NOXIOUS_FUMES_POWER, magic, true, false, depth);
                break;
            }
            case CardId::PHANTOM_BLADES: {
                apply_power_ex(s, s.player.powers, PowerId::PHANTOM_BLADES_POWER, magic, true, false, depth);
                break;
            }
            case CardId::SERPENT_FORM: {
                apply_power_ex(s, s.player.powers, PowerId::SERPENT_FORM_POWER, magic, true, false, depth);
                break;
            }
            case CardId::SPEEDSTER: {
                apply_power_ex(s, s.player.powers, PowerId::SPEEDSTER_POWER, magic, true, false, depth);
                break;
            }
            case CardId::TOOLS_OF_THE_TRADE: {
                apply_power_ex(s, s.player.powers, PowerId::TOOLS_OF_THE_TRADE_POWER, 1, true, false, depth);
                break;
            }
            case CardId::TRACKING: {
                apply_power_ex(s, s.player.powers, PowerId::TRACKING_POWER, magic, true, false, depth);
                break;
            }
            case CardId::WELL_LAID_PLANS: {
                apply_power_ex(s, s.player.powers, PowerId::WELL_LAID_PLANS_POWER, 1, true, false, depth);
                break;
            }

            // ================================================================
            // FOOL CARDS (STS2 v0.114.0 a7b9a9c0 — 85 SP + 3 Tokens + 22 Tarot)
            // ================================================================
            case CardId::STRIKE_FOOL:
            case CardId::CODA:
            case CardId::EPIC_RETRIEVAL:
            case CardId::MOURNING_BLOW:
            case CardId::WAH_HAMMER:
            case CardId::JUSTICE:
                do_single_atk(ti, base_dmg);
                break;

            case CardId::DEFEND_FOOL:
            case CardId::WHISTLING_ARROWS:
            case CardId::TEMPERANCE:
                do_card_block(base_blk);
                break;

            case CardId::FOOLISH_SHOT:
            case CardId::QUICK_SHOT:
            case CardId::SKY_SHOT:
            case CardId::DIVINE_SHOT:
            case CardId::THE_SHOT:
                do_arrow_shot(ti, base_dmg, 1);
                break;

            case CardId::HEAVY_SHOT:
                do_arrow_shot(ti, base_dmg, 1, /*is_heavy_shot=*/true);
                break;

            case CardId::RAIN_SHOT:
                do_arrow_shot(ti, base_dmg, 1, false, /*is_rain_shot=*/true);
                break;

            case CardId::TWIN_SHOT:
                do_arrow_shot(ti, base_dmg, 2);
                break;

            case CardId::MELODIC_SHOT:
                do_arrow_shot(ti, base_dmg, 1 + melodies_this_turn(s.player));
                break;

            case CardId::REPEAT_SHOT:
                if (x_energy > 0) do_arrow_shot(ti, base_dmg, x_energy);
                break;

            case CardId::BLOSSOM_SHOT: {
                int32_t sum_tot = 0;
                if (do_arrow_shot(ti, base_dmg, 1, false, false, &sum_tot) && sum_tot > 0 && !s.done) {
                    apply_power_ex(s, s.player.powers, PowerId::STRETCH_POWER, static_cast<int16_t>(std::min<int32_t>(9999, sum_tot)), true, false, depth);
                }
                break;
            }
            case CardId::HOBBLING_SHOT: {
                if (do_arrow_shot(ti, base_dmg, 1) && !s.done && !fizzle_target && !target_ti_died &&
                    ti >= 0 && ti < s.num_enemies && s.enemies[ti].alive &&
                    !(s.enemies[ti].flags & (EF_REVIVING | EF_ABOUT_TO_BLOW))) {
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::WEAK_POWER, magic, true, false, depth);
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::VULNERABLE_POWER, magic, true, false, depth);
                }
                break;
            }
            case CardId::TRICK_SHOT: {
                if (do_arrow_shot(ti, base_dmg, 1) && !s.done) {
                    draw_cards(s, magic, false, depth + 1);
                }
                break;
            }
            case CardId::ARROW_STAB: {
                do_single_atk(ti, base_dmg);
                if (!s.done) apply_power_ex(s, s.player.powers, PowerId::AIM_POWER, magic, true, false, depth);
                break;
            }
            case CardId::BOW_SMACK: {
                const bool was_imp = (!fizzle_target && ti >= 0 && ti < s.num_enemies && s.enemies[ti].impaled_arrows > 0);
                do_single_atk(ti, base_dmg);
                if (was_imp && !s.done) {
                    s.player.energy = static_cast<int8_t>(std::min<int32_t>(99, static_cast<int32_t>(s.player.energy) + magic));
                }
                break;
            }
            case CardId::KI_HOP: {
                const bool was_imp = (!fizzle_target && ti >= 0 && ti < s.num_enemies && s.enemies[ti].impaled_arrows > 0);
                do_single_atk(ti, base_dmg);
                if (was_imp && !s.done) draw_cards(s, magic, false, depth + 1);
                break;
            }
            case CardId::KI_WHIP: {
                do_single_atk(ti, base_dmg);
                if (!s.done) apply_power_ex(s, s.player.powers, PowerId::ENERGY_NEXT_TURN_POWER, magic, true, false, depth);
                break;
            }
            case CardId::SORROWFUL_STRIKE: {
                do_single_atk(ti, base_dmg);
                if (!s.done) generate_sadness_into_hand(s, 1);
                break;
            }
            case CardId::WAH_SWEEP:
            case CardId::THE_CHARIOT:
                do_aoe_atk(base_dmg, 1);
                break;

            case CardId::WAH_TOUCH: {
                do_single_atk(ti, base_dmg);
                if (!s.done && !fizzle_target && !target_ti_died && ti >= 0 && ti < s.num_enemies &&
                    s.enemies[ti].alive && !(s.enemies[ti].flags & (EF_REVIVING | EF_ABOUT_TO_BLOW))) {
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::VULNERABLE_POWER, magic, true, false, depth);
                }
                break;
            }
            case CardId::ANGUISH: {
                int32_t ang_dmg = base_dmg + static_cast<int32_t>(magic) * static_cast<int32_t>(s.player.sadness_generated_combat);
                do_single_atk(ti, ang_dmg);
                break;
            }
            case CardId::DISLIKE_YOU: {
                do_single_atk(ti, base_dmg);
                if (!s.done && !fizzle_target && !target_ti_died && ti >= 0 && ti < s.num_enemies &&
                    s.enemies[ti].alive && !(s.enemies[ti].flags & (EF_REVIVING | EF_ABOUT_TO_BLOW))) {
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::DISLIKE_YOU_POWER, magic, true, false, depth);
                }
                break;
            }
            case CardId::NAIL: {
                if (!fizzle_target && ti >= 0 && ti < s.num_enemies &&
                    s.enemies[ti].alive && !(s.enemies[ti].flags & EF_REVIVING) &&
                    s.enemies[ti].impaled_arrows > 0) {
                    do_single_atk(ti, base_dmg);
                    if (!s.done && !target_ti_died && s.enemies[ti].alive &&
                        !(s.enemies[ti].flags & (EF_REVIVING | EF_ABOUT_TO_BLOW))) {
                        apply_power_ex(s, s.enemies[ti].powers, PowerId::WEAK_POWER, magic, true, false, depth);
                        apply_power_ex(s, s.enemies[ti].powers, PowerId::VULNERABLE_POWER, magic, true, false, depth);
                    }
                }
                break;
            }
            case CardId::PUNCH_OF_JOY: {
                do_single_atk(ti, base_dmg);
                if (!s.done && s.player.hand.count > 0) {
                    int sad_idx[MAX_HAND];
                    int n_sad = 0;
                    for (int i = 0; i < s.player.hand.count; ++i) {
                        if (s.player.hand.cards[i].id == CardId::SADNESS) sad_idx[n_sad++] = i;
                    }
                    if (n_sad > 1) s.card_select_rng.unstable_shuffle(sad_idx, n_sad);
                    int take = std::min<int>(static_cast<int>(magic), n_sad);
                    for (int k = 0; k < take; ++k) {
                        s.player.hand.cards[sad_idx[k]] = make_generated_card(s, CardId::JOY, /*free_this_turn=*/false);
                    }
                }
                break;
            }
            case CardId::RHYTHM_STRIKE: {
                int hits = ts_hits(1 + melodies_this_turn(s.player));
                for (int h = 0; h < hits && !s.done; ++h) do_single_atk(ti, base_dmg);
                break;
            }
            case CardId::STEADY_CADENCE: {
                // v0.115.0 Rework: 0-cost Skill — Draw MelodyCount cards, then LoseAll Melodies!
                int mel = melodies_this_turn(s.player);
                if (!s.done && mel > 0) draw_cards(s, mel, false, depth + 1);
                if (!s.done) lose_all_melodies(s.player);
                break;
            }
            case CardId::TIMBER: {
                bool was_killed = false;
                do_single_atk(ti, base_dmg, nullptr, &was_killed);
                if (was_killed && !s.done) do_aoe_atk(magic, 1);
                break;
            }
            case CardId::WAH_BLAST: {
                int hits = (s.player.cho_started_turn > 0 || s.player.ki_started_turn > 0) ? 2 : 1;
                do_aoe_atk(base_dmg, ts_hits(hits));
                break;
            }
            case CardId::WAH_CHO: {
                do_card_block(base_blk);
                if (!s.done) do_single_atk(ti, base_dmg);
                break;
            }
            case CardId::WAH_CHO_KI: {
                do_single_atk(ti, base_dmg);
                if (!s.done) do_card_block(base_blk);
                if (!s.done) draw_cards(s, magic, false, depth + 1);
                break;
            }
            case CardId::WAH_KI: {
                int hits = ts_hits(2);
                for (int h = 0; h < hits && !s.done && !s.player.is_downed && s.player.hp > 0; ++h) do_single_atk(ti, base_dmg);
                if (check_combat_end(s) || s.player.is_downed || s.player.hp <= 0) break;
                if (s.player.discard.count > 0) {
                    if (s.player.discard.count == 1 || is_auto_play) {
                        int pick = (s.player.discard.count == 1) ? 0 : s.card_select_rng.next_int(s.player.discard.count);
                        CardInstance mv = s.player.discard.remove_at(pick);
                        if (s.player.draw.count < MAX_PILE) {
                            for (int k = s.player.draw.count; k > 0; --k)
                                s.player.draw.cards[k] = s.player.draw.cards[k - 1];
                            s.player.draw.cards[0] = mv;
                            s.player.draw.count++;
                        }
                    } else {
                        s.choice = ChoiceState{};
                        s.choice.mode = CHOICE_HEADBUTT_DISCARD;
                        s.choice.pending_exhaust = should_exhaust ? 1 : 0;
                        s.choice.pending_rupture_str = rupture_deferred;
                        s.choice.pending_card = c;
                        uint8_t lim = std::min<uint8_t>(s.player.discard.count, MAX_CHOICE_CANDS);
                        for (uint8_t k = 0; k < lim; ++k) s.choice.candidates[k] = k;
                        s.choice.num_candidates = lim;
                        entered_choice = true;
                    }
                }
                break;
            }
            case CardId::WAH_SYMPHONY: {
                auto count_cho_ki = [](const auto& pile) -> int {
                    int n = 0;
                    for (int i = 0; i < pile.count; ++i) {
                        if (get_card_meta(pile.cards[i].id).meta_flags & (CMF_CHO | CMF_KI)) n++;
                    }
                    return n;
                };
                int cnt = count_cho_ki(s.player.hand) + count_cho_ki(s.player.draw) +
                          count_cho_ki(s.player.discard) + count_cho_ki(s.player.exhaust) +
                          static_cast<int>(s.player.in_flight_cho_ki);
                do_aoe_atk(base_dmg + magic * cnt, 1);
                break;
            }
            case CardId::CHO_BARBS: {
                do_card_block(base_blk);
                if (!s.done) apply_power_ex(s, s.player.powers, PowerId::CHO_BARBS_POWER, magic, true, false, depth);
                break;
            }
            case CardId::CHO_FIRM: {
                do_card_block(base_blk);
                if (!s.done && s.player.arrow_slots_avail > 0) do_card_block(base_blk);
                break;
            }
            case CardId::CHO_READY: {
                do_card_block(base_blk);
                if (!s.done) apply_power_ex(s, s.player.powers, PowerId::AIM_POWER, magic, true, false, depth);
                break;
            }
            case CardId::CHO_KI: {
                int16_t pre_st = s.player.powers.get(PowerId::STRETCH_POWER);
                do_card_block(base_blk);
                if (!s.done && pre_st > 0) {
                    apply_power_ex(s, s.player.powers, PowerId::STRETCH_POWER, pre_st, true, false, depth);
                }
                break;
            }
            case CardId::CHO_LIMBS: {
                do_card_block(base_blk);
                if (!s.done) do_card_block(base_blk);
                break;
            }
            case CardId::CHO_CHORUS: {
                do_card_block(base_blk);
                if (check_combat_end(s)) break;
                s.player.in_flight_cho_ki++;
                uint16_t wk_keys[MAX_HAND];
                int n_wk = 0;
                for (int i = 0; i < s.player.hand.count; ++i) {
                    if ((get_card_meta(s.player.hand.cards[i].id).meta_flags & (CMF_WAH | CMF_KI)) && n_wk < MAX_HAND) {
                        wk_keys[n_wk++] = s.player.hand.cards[i].sort_key;
                    }
                }
                for (int k = 0; k < n_wk && !s.done && depth < 9; ++k) {
                    int hidx = -1;
                    for (int i = 0; i < s.player.hand.count; ++i) {
                        if (s.player.hand.cards[i].sort_key == wk_keys[k]) { hidx = i; break; }
                    }
                    if (hidx < 0) continue;
                    CardInstance wc = s.player.hand.remove_at(hidx);
                    CardMeta wm = get_card_meta(wc.id);
                    wm.type = get_effective_card_type(wc, wm);
                    wm.target = get_combat_card_target(s, wc, wm);
                    int rt = (wm.target == TT_ANY_ENEMY) ? pick_random_alive_enemy(s) : 0;
                    if (wm.target == TT_ANY_ENEMY && rt < 0) {
                        s.player.discard.push_back(wc);
                        continue;
                    }
                    execute_card_play(s, wc, rt, /*is_auto_play=*/true, /*force_exhaust=*/false, calc_auto_play_x(s, wc), depth + 1, -1);
                    if (check_combat_end(s)) break;
                }
                if (s.player.in_flight_cho_ki > 0) s.player.in_flight_cho_ki--;
                break;
            }
            case CardId::DEEP_STRETCH: {
                apply_power_ex(s, s.player.powers, PowerId::STRETCH_POWER, magic, true, false, depth);
                if (!s.done) draw_cards(s, 1, false, depth + 1);
                break;
            }
            case CardId::JEST: {
                do_card_block(base_blk);
                if (!s.done) generate_sadness_into_hand(s, 1);
                break;
            }
            case CardId::KI_CHANT: {
                const int want = static_cast<int>(magic);
                if (s.player.draw.count == 0 && s.player.discard.count > 0) {
                    shuffle_discard_into_draw(s);
                } else if (s.player.draw.count < want && s.player.discard.count > 0) {
                    CardInstance saved_top[MAX_HAND];
                    int n_saved = std::min<int>(s.player.draw.count, want);
                    for (int i = 0; i < n_saved; ++i) saved_top[i] = s.player.draw.cards[i];
                    s.player.draw.clear();
                    shuffle_discard_into_draw(s);
                    // Prepend original draw cards back on top in original order!
                    int cur_n = std::min<int>(s.player.draw.count, MAX_PILE - n_saved);
                    for (int i = cur_n - 1; i >= 0; --i) s.player.draw.cards[i + n_saved] = s.player.draw.cards[i];
                    for (int i = 0; i < n_saved; ++i) s.player.draw.cards[i] = saved_top[i];
                    s.player.draw.count = static_cast<uint8_t>(cur_n + n_saved);
                }
                int avail = std::min<int>(want, static_cast<int>(s.player.draw.count));
                if (avail == 1) {
                    CardInstance mv = s.player.draw.pop_front();
                    if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(mv);
                    else s.player.discard.push_back(mv);
                } else if (avail > 1) {
                    if (is_auto_play) {
                        int pick = s.card_select_rng.next_int(avail);
                        CardInstance mv = s.player.draw.remove_at(pick);
                        if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(mv);
                        else s.player.discard.push_back(mv);
                        CardInstance disc[MAX_HAND];
                        int nd = 0;
                        for (int k = 0; k < avail - 1 && s.player.draw.count > 0; ++k) {
                            disc[nd++] = s.player.draw.pop_front();
                        }
                        if (nd > 0) discard_cards_batch(s, disc, nd, 0, depth + 1, /*from_hand=*/false);
                    } else {
                        s.choice = ChoiceState{};
                        s.choice.mode = CHOICE_KICHANT;
                        s.choice.pending_draw = static_cast<uint8_t>(avail);
                        s.choice.pending_exhaust = should_exhaust ? 1 : 0;
                        s.choice.pending_rupture_str = rupture_deferred;
                        s.choice.pending_card = c;
                        for (uint8_t k = 0; k < static_cast<uint8_t>(avail); ++k) s.choice.candidates[k] = k;
                        s.choice.num_candidates = static_cast<uint8_t>(avail);
                        entered_choice = true;
                    }
                }
                break;
            }
            case CardId::NOCK: {
                apply_power_ex(s, s.player.powers, PowerId::AIM_POWER, magic, true, false, depth);
                break;
            }
            case CardId::RECALL: {
                if (!fizzle_target && ti >= 0 && ti < s.num_enemies) {
                    const int8_t own_sl = (s.num_players > 1) ? static_cast<int8_t>(s.actor_slot & 1u) : int8_t(-1);
                    dislodge_all_arrows(s, ti, false, 0, depth, own_sl);
                }
                break;
            }
            case CardId::UPROOT: {
                const uint8_t own_arr = (!fizzle_target && ti >= 0 && ti < s.num_enemies)
                    ? ((s.num_players > 1) ? s.enemies[ti].impaled_arrows_by_slot[s.actor_slot & 1u] : s.enemies[ti].impaled_arrows) : 0;
                if (own_arr > 0) {
                    const int8_t own_sl = (s.num_players > 1) ? static_cast<int8_t>(s.actor_slot & 1u) : int8_t(-1);
                    dislodge_all_arrows(s, ti, false, 0, depth, own_sl);
                    if (!s.done && s.enemies[ti].alive && !(s.enemies[ti].flags & EF_REVIVING)) {
                        apply_power_ex(s, s.enemies[ti].powers, PowerId::VULNERABLE_POWER, magic, true, false, depth);
                    }
                }
                break;
            }
            case CardId::WREST: {
                const uint8_t own_arr = (!fizzle_target && ti >= 0 && ti < s.num_enemies)
                    ? ((s.num_players > 1) ? s.enemies[ti].impaled_arrows_by_slot[s.actor_slot & 1u] : s.enemies[ti].impaled_arrows) : 0;
                if (own_arr > 0) {
                    const int8_t own_sl = (s.num_players > 1) ? static_cast<int8_t>(s.actor_slot & 1u) : int8_t(-1);
                    dislodge_all_arrows(s, ti, false, 0, depth, own_sl);
                    if (!s.done) draw_cards(s, magic, false, depth + 1);
                }
                break;
            }
            case CardId::BLOT_OUT_THE_SKY: {
                CardId sid = kFoolGenShootCards[s.combat_rng.next_int(kNumFoolGenShoot)];
                CardInstance gen = make_generated_card(s, sid, /*free_this_turn=*/true);
                ensure_arrow_slot_for_shoot(s, sid);
                if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(gen);
                else s.player.discard.push_back(gen);
                break;
            }
            case CardId::BRACE: {
                for (int k = 0; k < x_energy && !s.done; ++k) {
                    apply_power_ex(s, s.player.powers, PowerId::AIM_POWER, magic, true, false, depth);
                }
                break;
            }
            case CardId::GROWTH: {
                do_card_block(base_blk);
                if (!s.done && s.player.hand.count > 0) {
                    int sad_idx[MAX_HAND];
                    int n_sad = 0;
                    for (int i = 0; i < s.player.hand.count; ++i) {
                        if (s.player.hand.cards[i].id == CardId::SADNESS) sad_idx[n_sad++] = i;
                    }
                    if (n_sad > 0) {
                        if (n_sad > 1) s.card_select_rng.unstable_shuffle(sad_idx, n_sad);
                        CardInstance clone = c;
                        clone.sort_key = s.next_sort_key++;
                        clone.deck_slot = 0xFF;
                        clone.afflictions = 0;
                        clone.cost_delta_turn = 0;
                        clone.flags &= static_cast<uint8_t>(~(CF_BOUND | CF_FREE_TURN));
                        s.player.hand.cards[sad_idx[0]] = clone;
                        on_card_generated_by_player(s, depth + 1);
                    }
                }
                break;
            }
            case CardId::HARMONIC_SHIELD: {
                // v0.115.0 Rework: Gain 5(7) Block, then gain Block an additional time per held Melody (separate instances -> Stretch/Dex/Frail each!)
                const int reps = 1 + melodies_this_turn(s.player);
                for (int k = 0; k < reps && !s.done; ++k) {
                    do_card_block(base_blk);
                }
                break;
            }
            case CardId::KI_REST: {
                apply_power_ex(s, s.player.powers, PowerId::ENERGY_NEXT_TURN_POWER, magic, true, false, depth);
                if (!s.done && (s.player.wah_started_turn > 0 || s.player.cho_started_turn > 0)) {
                    apply_power_ex(s, s.player.powers, PowerId::RETAIN_HAND_POWER, 1, true, false, depth);
                }
                break;
            }
            case CardId::KI_VERSE: {
                apply_power_ex(s, s.player.powers, PowerId::KI_VERSE_POWER, magic, true, false, depth);
                break;
            }
            case CardId::LOCKED_IN: {
                uint8_t shoot_slots[MAX_PILE];
                int n_sh = 0;
                for (int i = 0; i < s.player.draw.count && n_sh < MAX_PILE; ++i) {
                    if (is_shoot_card(s.player.draw.cards[i].id)) shoot_slots[n_sh++] = static_cast<uint8_t>(i);
                }
                if (n_sh == 1) {
                    CardInstance mv = s.player.draw.remove_at(shoot_slots[0]);
                    if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(mv);
                    else s.player.discard.push_back(mv);
                } else if (n_sh > 1) {
                    std::sort(shoot_slots, shoot_slots + n_sh, [&](uint8_t a, uint8_t b) {
                        return canonical_draw_card_less(s.player.draw.cards[a], s.player.draw.cards[b]);
                    });
                    if (is_auto_play) {
                        int pick = s.card_select_rng.next_int(n_sh);
                        CardInstance mv = s.player.draw.remove_at(shoot_slots[pick]);
                        if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(mv);
                        else s.player.discard.push_back(mv);
                    } else {
                        s.choice = ChoiceState{};
                        s.choice.mode = CHOICE_LOCKED_IN;
                        s.choice.pending_exhaust = should_exhaust ? 1 : 0;
                        s.choice.pending_rupture_str = rupture_deferred;
                        s.choice.pending_card = c;
                        const uint8_t lim = static_cast<uint8_t>(std::min<int>(MAX_CHOICE_CANDS, n_sh));
                        for (uint8_t k = 0; k < lim; ++k) s.choice.candidates[k] = shoot_slots[k];
                        s.choice.num_candidates = lim;
                        entered_choice = true;
                    }
                }
                break;
            }
            case CardId::RUMMAGE: {
                draw_cards(s, magic, false, depth + 1);
                if (!s.done) generate_sadness_into_hand(s, 1);
                break;
            }
            case CardId::VITRIOL: {
                if (!fizzle_target && ti >= 0 && ti < s.num_enemies &&
                    s.enemies[ti].alive && !(s.enemies[ti].flags & EF_REVIVING)) {
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::WEAK_POWER, magic, true, false, depth);
                }
                if (!s.done) generate_sadness_into_hand(s, 2);
                break;
            }
            case CardId::BOUNCE: {
                apply_power_ex(s, s.player.powers, PowerId::STRETCH_POWER, magic, true, false, depth);
                c.misc = static_cast<int16_t>(s.player.turn_num);
                break;
            }
            case CardId::BRIGHTEN_UP: {
                generate_sadness_into_hand(s, 2);
                if (!s.done) generate_joy_into_hand(s, magic);
                break;
            }
            case CardId::ENCORE: {
                s.player.energy = static_cast<int8_t>(std::min<int32_t>(99, static_cast<int32_t>(s.player.energy) + 1));
                draw_cards(s, magic, false, depth + 1);
                if (!s.done) apply_power_ex(s, s.player.powers, PowerId::ENCORE_POWER, 1, true, false, depth);
                break;
            }
            case CardId::FLORESCENCE: {
                if (!s.done && s.player.hand.count > 0) {
                    if (s.player.hand.count == 1 || is_auto_play) {
                        int pick = (s.player.hand.count == 1) ? 0 : s.card_select_rng.next_int(s.player.hand.count);
                        CardInstance ts = make_generated_card(s, CardId::THE_SHOT, /*free_this_turn=*/false);
                        if (upg) upgrade_card_in_place(ts);
                        ensure_arrow_slot_for_shoot(s, CardId::THE_SHOT);
                        s.player.hand.cards[pick] = ts;
                    } else {
                        s.choice = ChoiceState{};
                        s.choice.mode = CHOICE_FLORESCENCE;
                        s.choice.pending_str = upg ? 1 : 0;
                        s.choice.pending_exhaust = should_exhaust ? 1 : 0;
                        s.choice.pending_rupture_str = rupture_deferred;
                        s.choice.pending_card = c;
                        uint8_t lim = std::min<uint8_t>(s.player.hand.count, MAX_HAND);
                        for (uint8_t k = 0; k < lim; ++k) s.choice.candidates[k] = k;
                        s.choice.num_candidates = lim;
                        entered_choice = true;
                    }
                }
                break;
            }
            case CardId::OPTIMISM: {
                CardInstance sads[MAX_HAND];
                int n_sad = 0;
                for (int i = s.player.hand.count - 1; i >= 0; --i) {
                    if (s.player.hand.cards[i].id == CardId::SADNESS) {
                        sads[n_sad++] = s.player.hand.remove_at(i);
                    }
                }
                for (int k = n_sad - 1; k >= 0 && !s.done; --k) {
                    exhaust_card(s, sads[k], false, depth + 1);
                }
                if (!s.done && n_sad > 0) draw_cards(s, n_sad * static_cast<int>(magic), false, depth + 1);
                break;
            }
            case CardId::QUIETUS: {
                apply_power_ex(s, s.player.powers, PowerId::QUIETUS_POWER, magic, true, false, depth);
                break;
            }
            case CardId::SHOW_OFF: {
                int16_t cur_aim = static_cast<int16_t>(5 + c.misc);
                apply_power_ex(s, s.player.powers, PowerId::AIM_POWER, cur_aim, true, false, depth);
                if (!s.done) {
                    if (s.player.showoff_count < MAX_SHOWOFF_SLOTS) {
                        s.player.showoff_slots[s.player.showoff_count++] =
                            ShowOffSlot{c.sort_key, c.deck_slot, static_cast<uint8_t>(magic)};
                    }
                    apply_power_ex(s, s.player.powers, PowerId::SHOW_OFF_POWER, magic, true, false, depth);
                }
                break;
            }
            case CardId::JOY: {
                s.player.energy = static_cast<int8_t>(std::min<int32_t>(99, static_cast<int32_t>(s.player.energy) + magic));
                draw_cards(s, 1, false, depth + 1);
                break;
            }
            // Fool Powers (18: 17 draftable + Ancient LostLute)
            case CardId::ALL_IS_WELL:
                apply_power_ex(s, s.player.powers, PowerId::ALL_IS_WELL_POWER, magic, true, false, depth);
                break;
            case CardId::ARCHERY:
                apply_power_ex(s, s.player.powers, PowerId::ARCHERY_POWER, magic, true, false, depth);
                break;
            case CardId::ECSTASY:
                apply_power_ex(s, s.player.powers, PowerId::ECSTASY_POWER, 1, true, false, depth);
                break;
            case CardId::ENNUI:
                apply_power_ex(s, s.player.powers, PowerId::ENNUI_POWER, magic, true, false, depth);
                if (s.player.ennui_sadness_amt < 255) s.player.ennui_sadness_amt++;
                break;
            case CardId::EXPLOSIVE_ARROWS:
                apply_power_ex(s, s.player.powers, PowerId::EXPLOSIVE_ARROWS_POWER, magic, true, false, depth);
                break;
            case CardId::HIDDEN_ROOTS:
                apply_power_ex(s, s.player.powers, PowerId::HIDDEN_ROOTS_POWER, magic, true, false, depth);
                break;
            case CardId::HONING:
                apply_power_ex(s, s.player.powers, PowerId::HONING_POWER, magic, true, false, depth);
                break;
            case CardId::LOST_LUTE:
                apply_power_ex(s, s.player.powers, PowerId::LOST_LUTE_POWER, 1, true, false, depth);
                break;
            case CardId::LULLABY:
                apply_power_ex(s, s.player.powers, PowerId::LULLABY_POWER, magic, true, false, depth);
                break;
            case CardId::MOTIF:
                apply_power_ex(s, s.player.powers, PowerId::MOTIF_POWER, 1, true, false, depth);
                break;
            case CardId::MYTHIC_FORM:
                apply_power_ex(s, s.player.powers, PowerId::MYTHIC_FORM_POWER, 1, true, false, depth);
                break;
            case CardId::QUIVER:
                if (s.player.arrow_slots_total < 250) {
                    s.player.arrow_slots_total++;
                    s.player.arrow_slots_avail++;
                }
                break;
            case CardId::SERRATED_ARROWS:
                apply_power_ex(s, s.player.powers, PowerId::SERRATED_ARROWS_POWER, magic, true, false, depth);
                break;
            case CardId::SIMPLETON:
                apply_power_ex(s, s.player.powers, PowerId::SIMPLETON_POWER, magic, true, false, depth);
                break;
            case CardId::SONG_PATH:
                apply_power_ex(s, s.player.powers, PowerId::SONG_PATH_POWER, magic, true, false, depth);
                break;
            case CardId::TUNE:
                apply_power_ex(s, s.player.powers, PowerId::TUNE_POWER, magic, true, false, depth);
                break;
            case CardId::VIOLENT_CHORD:
                apply_power_ex(s, s.player.powers, PowerId::VIOLENT_CHORD_POWER, magic, true, false, depth);
                break;
            case CardId::YAH:
                apply_power_ex(s, s.player.powers, PowerId::YAH_POWER, magic, true, false, depth);
                break;

            // ================================================================
            // 22 MYTHIC FORM TAROT TOKEN CARDS (v0.114.0 exact)
            // ================================================================
            case CardId::JUDGEMENT: {
                if (!fizzle_target && ti >= 0 && ti < s.num_enemies &&
                    s.enemies[ti].alive && !(s.enemies[ti].flags & EF_REVIVING) &&
                    s.enemies[ti].hp <= magic) {
                    deal_damage_to_enemy_ex(s, ti, s.enemies[ti].hp, /*is_attack=*/false, nullptr, /*unblockable=*/true, nullptr, /*is_doom_kill=*/true);
                }
                break;
            }
            case CardId::THE_FOOL: {
                for (int k = 0; k < magic && !s.done && depth < 9; ++k) {
                    int play_idx[MAX_HAND];
                    int n_pl = 0;
                    for (int i = 0; i < s.player.hand.count; ++i) {
                        const CardInstance& hc = s.player.hand.cards[i];
                        const CardMeta hm = get_card_meta(hc.id);
                        if (is_card_playable_type(hc.id, get_effective_card_type(hc, hm))) play_idx[n_pl++] = i;
                    }
                    if (n_pl == 0) break;
                    int pick = play_idx[s.card_select_rng.next_int(n_pl)];
                    CardInstance fc = s.player.hand.remove_at(pick);
                    const CardMeta fm = get_card_meta(fc.id);
                    const TargetType ft = get_combat_card_target(s, fc, fm);
                    int rt = (ft == TT_ANY_ENEMY) ? pick_random_alive_enemy(s) : 0;
                    if (ft == TT_ANY_ENEMY && rt < 0) {
                        s.player.discard.push_back(fc);
                        continue;
                    }
                    execute_card_play(s, fc, rt, /*is_auto_play=*/true, /*force_exhaust=*/false, calc_auto_play_x(s, fc), depth + 1, -1);
                    if (check_combat_end(s)) break;
                }
                break;
            }
            case CardId::THE_HIGH_PRIESTESS:
                draw_cards(s, magic, false, depth + 1);
                break;
            case CardId::THE_EMPEROR:
                s.player.energy = static_cast<int8_t>(std::min<int32_t>(99, static_cast<int32_t>(s.player.energy) + magic));
                break;
            case CardId::THE_EMPRESS:
                if (!fizzle_target && ti >= 0 && ti < s.num_enemies &&
                    s.enemies[ti].alive && !(s.enemies[ti].flags & EF_REVIVING)) {
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::WEAK_POWER, magic, true, false, depth);
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::VULNERABLE_POWER, magic, true, false, depth);
                }
                break;
            case CardId::THE_HANGED_MAN:
                deal_damage_to_player(s, magic, /*unblockable=*/true, /*is_powered_attack=*/false, nullptr, &rupture_deferred);
                if (!s.done && s.player.hp > 0) {
                    apply_power_ex(s, s.player.powers, PowerId::EXTRA_TURN_POWER, 1, true, false, depth);
                }
                break;
            case CardId::THE_HIEROPHANT: {
                CardId hpool[kNumColorlessGeneratable + 12];
                const int hn = fill_colorless_generatable_pool(s, hpool);
                CardId picked[4] = {};
                int np = 0;
                for (int k = 0; k < magic && np < 4; ++k) {
                    CardId cid = hpool[s.combat_rng.next_int(hn)];
                    for (int tr = 0; tr < 16; ++tr) {
                        bool dup = false;
                        for (int j = 0; j < np; ++j) if (picked[j] == cid) { dup = true; break; }
                        if (!dup) break;
                        cid = hpool[s.combat_rng.next_int(hn)];
                    }
                    picked[np++] = cid;
                    CardInstance gen = make_generated_card(s, cid, /*free_this_turn=*/false);
                    if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(gen);
                    else if (s.player.discard.count < MAX_PILE) s.player.discard.push_back(gen);
                }
                break;
            }
            case CardId::THE_MAGICIAN: {
                s.player.orb_slot_count = static_cast<uint8_t>(std::min<int>(MAX_ORBS, static_cast<int>(s.player.orb_slot_count) + magic));
                for (int k = 0; k < magic && !s.done; ++k) {
                    uint8_t ot = static_cast<uint8_t>(1 + s.combat_rng.next_int(5)); // 1..5: Lightning/Frost/Dark/Plasma/Glass
                    channel_orb(s, ot);
                }
                break;
            }
            case CardId::THE_MOON: {
                int space = std::max<int>(0, MAX_HAND - static_cast<int>(s.player.hand.count));
                if (space > 0) create_shivs_in_hand(s, space, upg);
                break;
            }
            case CardId::THE_TOWER: {
                int32_t fl = std::max<int32_t>(1, static_cast<int32_t>(s.floor_num));
                do_single_atk(ti, fl * static_cast<int32_t>(magic));
                break;
            }
            case CardId::STRENGTH:
                apply_power_ex(s, s.player.powers, PowerId::STRENGTH_POWER, magic, true, false, depth);
                break;
            case CardId::DEATH:
                if (!fizzle_target && ti >= 0 && ti < s.num_enemies &&
                    s.enemies[ti].alive && !(s.enemies[ti].flags & EF_REVIVING)) {
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::DOOM_POWER, magic, true, false, depth);
                }
                break;
            case CardId::THE_DEVIL: {
                CardInstance snap[MAX_HAND];
                int n_ex = s.player.hand.count;
                for (int i = 0; i < n_ex; ++i) snap[i] = s.player.hand.cards[i];
                s.player.hand.clear();
                for (int i = 0; i < n_ex && !s.done; ++i) {
                    exhaust_card(s, snap[i], false, depth + 1);
                }
                // AutoPlayCmd.FromTopOfDrawPileCore (AutoPlayCmd.cs:158-183): preload ALL N cards from draw BEFORE playing!
                CardInstance preload[MAX_HAND];
                int n_pre = 0;
                uint8_t pre_ck = 0;
                for (int k = 0; k < n_ex && !s.done; ++k) {
                    if (s.player.draw.count == 0 && s.player.discard.count > 0) shuffle_discard_into_draw(s);
                    if (s.player.draw.count == 0) break;
                    CardInstance tc = s.player.draw.pop_front();
                    if (upg) upgrade_card_in_place(tc);
                    if (get_card_meta(tc.id).meta_flags & (CMF_CHO | CMF_KI)) pre_ck++;
                    preload[n_pre++] = tc;
                }
                s.player.in_flight_cho_ki = static_cast<uint8_t>(s.player.in_flight_cho_ki + pre_ck);
                uint8_t rem_pre_ck = pre_ck;
                for (int k = 0; k < n_pre && !s.done && depth < 9; ++k) {
                    CardInstance tc = preload[k];
                    if ((get_card_meta(tc.id).meta_flags & (CMF_CHO | CMF_KI)) && rem_pre_ck > 0) {
                        rem_pre_ck--;
                        if (s.player.in_flight_cho_ki > 0) s.player.in_flight_cho_ki--;
                    }
                    CardMeta tm = get_card_meta(tc.id);
                    tm.type = get_effective_card_type(tc, tm);
                    tm.target = get_combat_card_target(s, tc, tm);
                    int rt = (tm.target == TT_ANY_ENEMY) ? pick_random_alive_enemy(s) : 0;
                    if (tm.target == TT_ANY_ENEMY && rt < 0) {
                        s.player.discard.push_back(tc);
                        continue;
                    }
                    execute_card_play(s, tc, rt, /*is_auto_play=*/true, /*force_exhaust=*/false, calc_auto_play_x(s, tc), depth + 1, -1);
                    if (check_combat_end(s)) break;
                }
                s.player.in_flight_cho_ki = (s.player.in_flight_cho_ki >= rem_pre_ck)
                    ? static_cast<uint8_t>(s.player.in_flight_cho_ki - rem_pre_ck) : 0;
                break;
            }
            case CardId::THE_HERMIT: {
                if (s.player.hand.count == 0) {
                    draw_cards(s, magic, false, depth + 1);
                } else if (s.player.hand.count == 1 || is_auto_play) {
                    int pick = (s.player.hand.count == 1) ? 0 : s.card_select_rng.next_int(s.player.hand.count);
                    CardInstance hc = s.player.hand.remove_at(pick);
                    if (get_card_meta(hc.id).type == CT_CURSE) {
                        exhaust_card(s, hc, false, depth + 1);
                    } else {
                        discard_cards_batch(s, &hc, 1, 0, depth + 1);
                    }
                    if (!s.done) draw_cards(s, magic, false, depth + 1);
                } else {
                    s.choice = ChoiceState{};
                    s.choice.mode = CHOICE_HERMIT_HAND;
                    s.choice.pending_draw = static_cast<uint8_t>(magic);
                    s.choice.pending_exhaust = should_exhaust ? 1 : 0;
                    s.choice.pending_rupture_str = rupture_deferred;
                    s.choice.pending_card = c;
                    uint8_t lim = std::min<uint8_t>(s.player.hand.count, MAX_HAND);
                    for (uint8_t k = 0; k < lim; ++k) s.choice.candidates[k] = k;
                    s.choice.num_candidates = lim;
                    entered_choice = true;
                }
                break;
            }
            case CardId::THE_LOVERS: {
                // Generate random cards from other implemented character pools to fill Hand
                while (s.player.hand.count < MAX_HAND && !s.done) {
                    static constexpr uint8_t kChars[6] = {CHAR_IRONCLAD, CHAR_SILENT, CHAR_FOOL, CHAR_NECROBINDER, CHAR_REGENT, CHAR_DEFECT};
                    uint8_t others[5];
                    int no = 0;
                    for (uint8_t ch : kChars) {
                        if (ch != s.player.character && no < 5) others[no++] = ch;
                    }
                    uint8_t picked_ch = others[s.combat_rng.next_int(no)];
                    CardId cid = CardId::NONE;
                    if (picked_ch == CHAR_IRONCLAD) {
                        cid = get_ironclad_generatable_card(s.combat_rng.next_int(kNumIroncladGeneratable));
                    } else if (picked_ch == CHAR_SILENT) {
                        cid = get_silent_generatable_card(s.combat_rng.next_int(kNumSilentGeneratable));
                    } else if (picked_ch == CHAR_FOOL) {
                        cid = get_fool_generatable_card(s.combat_rng.next_int(kNumFoolGeneratable));
                    } else if (picked_ch == CHAR_NECROBINDER) {
                        cid = get_necro_generatable_card(s.combat_rng.next_int(kNumNecroGeneratable));
                    } else if (picked_ch == CHAR_REGENT) {
                        cid = get_regent_generatable_card(s.combat_rng.next_int(kNumRegentGeneratable));
                    } else {
                        cid = get_defect_generatable_card(s.combat_rng.next_int(kNumDefectGeneratable));
                    }
                    CardInstance gen = make_generated_card(s, cid, /*free_this_turn=*/false);
                    if (upg) upgrade_card_in_place(gen);
                    ensure_arrow_slot_for_shoot(s, cid);
                    s.player.hand.push_back(gen);
                }
                break;
            }
            case CardId::THE_STAR:
                apply_power_ex(s, s.player.powers, PowerId::ENERGY_NEXT_TURN_POWER, magic, true, false, depth);
                apply_power_ex(s, s.player.powers, PowerId::DRAW_CARDS_NEXT_TURN_POWER, magic, true, false, depth);
                break;
            case CardId::THE_SUN:
                draw_cards(s, magic, false, depth + 1);
                if (!s.done) {
                    s.player.energy = static_cast<int8_t>(std::min<int32_t>(99, static_cast<int32_t>(s.player.energy) + magic));
                    for (int k = 0; k < 2 && s.player.draw.count < MAX_PILE && !s.done; ++k) {
                        insert_card_into_draw_random(s, make_status_card(s, CardId::SOOT));
                        on_card_generated_by_player(s, depth + 1, /*is_status=*/true);
                    }
                }
                break;
            case CardId::THE_WORLD: {
                int space = std::max<int>(0, MAX_HAND - static_cast<int>(s.player.hand.count));
                int take = std::min<int>(static_cast<int>(magic), std::min<int>(space, static_cast<int>(s.player.discard.count)));
                for (int k = 0; k < take && s.player.discard.count > 0 && s.player.hand.count < MAX_HAND; ++k) {
                    int pick = s.card_select_rng.next_int(s.player.discard.count);
                    s.player.hand.push_back(s.player.discard.remove_at(pick));
                }
                break;
            }
            case CardId::WHEEL_OF_FORTUNE: {
                if (s.player.hand.count > 0) {
                    CardInstance snap[MAX_HAND];
                    int n_snap = s.player.hand.count;
                    for (int i = 0; i < n_snap; ++i) snap[i] = s.player.hand.cards[i];
                    s.player.hand.clear();
                    discard_cards_batch(s, snap, n_snap, magic, depth + 1);
                } else {
                    draw_cards(s, magic, false, depth + 1);
                }
                break;
            }

            // =====================================================================
            // Necrobinder Cards (86 SP cards + Soul & SweepingGaze; ForbiddenGrimoire/Undeath above)
            // =====================================================================
            // --- Basic & Tokens ---
            case CardId::STRIKE_NECROBINDER:
            case CardId::BURY:
            case CardId::DEFILE:
            case CardId::REAP:
                do_single_atk(ti, base_dmg);
                break;
            case CardId::DEFEND_NECROBINDER:
            case CardId::MELANCHOLY:
                do_card_block(base_blk);
                break;
            case CardId::BODYGUARD:
            case CardId::AFTERLIFE:
            case CardId::REANIMATE:
                summon_osty(s, magic);
                break;
            case CardId::UNLEASH:
                if (s.player.osty_alive) {
                    do_osty_atk(ti, static_cast<int32_t>(base_dmg) + static_cast<int32_t>(s.player.osty_hp), 1);
                }
                break;
            case CardId::PROTECTOR:
                if (s.player.osty_alive) {
                    do_osty_atk(ti, static_cast<int32_t>(base_dmg) + static_cast<int32_t>(s.player.osty_max_hp), 1);
                }
                break;
            case CardId::SOUL:
                draw_cards(s, magic, false, depth + 1);
                break;
            case CardId::SWEEPING_GAZE:
                if (s.player.osty_alive) {
                    int rt = pick_random_alive_enemy(s);
                    if (rt >= 0) do_osty_atk(rt, base_dmg, 1);
                }
                break;

            // --- Necrobinder Attacks ---
            case CardId::BANSHEES_CRY:
            case CardId::SOW:
                do_aoe_atk(base_dmg, 1);
                break;
            case CardId::BLIGHT_STRIKE: {
                int32_t tot_dmg = 0;
                do_single_atk(ti, base_dmg, &tot_dmg);
                if (!fizzle_target && !s.done && !target_ti_died && tot_dmg > 0 && s.enemies[ti].alive) {
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::DOOM_POWER, tot_dmg, true, false, depth);
                }
                break;
            }
            case CardId::BONE_SHARDS: {
                if (s.player.osty_alive) {
                    do_osty_aoe_atk(base_dmg);
                    if (!s.done) do_card_block(base_blk);
                    if (!s.done && s.player.osty_alive) kill_osty(s);
                }
                break;
            }
            case CardId::DEATH_MARCH: {
                int32_t dmg = static_cast<int32_t>(base_dmg) + static_cast<int32_t>(magic) * static_cast<int32_t>(s.player.non_initial_draws_turn);
                do_single_atk(ti, dmg);
                break;
            }
            case CardId::DEBILITATE: {
                do_single_atk(ti, base_dmg);
                if (!fizzle_target && !s.done && !target_ti_died && s.enemies[ti].alive) {
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::DEBILITATE_POWER, magic, true, false, depth);
                }
                break;
            }
            case CardId::DRAIN_POWER: {
                do_single_atk(ti, base_dmg);
                if (!s.done && s.player.discard.count > 0) {
                    int upg_d[MAX_PILE];
                    int ucnt = 0;
                    for (int i = 0; i < s.player.discard.count; ++i) {
                        if (is_card_upgradable(s.player.discard.cards[i])) upg_d[ucnt++] = i;
                    }
                    if (ucnt > 1) s.card_select_rng.unstable_shuffle(upg_d, ucnt);
                    int take = std::min<int>(static_cast<int>(magic), ucnt);
                    for (int i = 0; i < take; ++i) {
                        upgrade_card_in_place(s.player.discard.cards[upg_d[i]]);
                    }
                }
                break;
            }
            case CardId::ERADICATE: {
                int hits = ts_hits(x_energy);
                did_attack_hit = true; // DamageCmd.Attack.WithHitCount(0) still consumes VigorPower!
                for (int h = 0; h < hits && !s.done && !target_ti_died && s.player.hp > 0; ++h) {
                    do_single_atk(ti, base_dmg);
                }
                break;
            }
            case CardId::FEAR: {
                // v0.115.0 Rework: Skill (no attack damage), Ethereal, Apply 2(3) Vulnerable
                if (!fizzle_target && !s.done && !target_ti_died && s.enemies[ti].alive) {
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::VULNERABLE_POWER, magic, true, false, depth);
                }
                break;
            }
            case CardId::FETCH: {
                if (s.player.osty_alive) {
                    do_osty_atk(ti, base_dmg, 1);
                    if (!s.done && !(c.enchant_flags & CEF_PLAYED_TURN)) {
                        draw_cards(s, magic, false, depth + 1);
                    }
                }
                break;
            }
            case CardId::FLATTEN:
            case CardId::POKE:
            case CardId::RIGHT_HAND_HAND:
                if (s.player.osty_alive) do_osty_atk(ti, base_dmg, 1);
                break;
            case CardId::GRAVEBLAST: {
                do_single_atk(ti, base_dmg);
                if (!s.done && !s.player.is_downed && s.player.hp > 0 && s.player.discard.count > 0 && s.player.hand.count < MAX_HAND) {
                    if (s.player.discard.count == 1) {
                        s.player.hand.push_back(s.player.discard.remove_at(0));
                    } else if (auto_resolve_necro) {
                        int pick = s.card_select_rng.next_int(s.player.discard.count);
                        s.player.hand.push_back(s.player.discard.remove_at(pick));
                    } else {
                        s.choice = ChoiceState{};
                        s.choice.mode = CHOICE_GRAVEBLAST;
                        s.choice.pending_card = c;
                        s.choice.pending_exhaust = should_exhaust ? 1 : 0;
                        s.choice.pending_rupture_str = rupture_deferred;
                        const uint8_t lim = std::min<uint8_t>(s.player.discard.count, MAX_CHOICE_CANDS);
                        for (uint8_t k = 0; k < lim; ++k) s.choice.candidates[k] = k;
                        s.choice.num_candidates = lim;
                        entered_choice = true;
                    }
                }
                break;
            }
            case CardId::HANG: {
                do_single_atk(ti, base_dmg);
                if (!fizzle_target && !s.done && !target_ti_died && s.enemies[ti].alive) {
                    int32_t cur_hang = s.enemies[ti].powers.get(PowerId::HANG_POWER);
                    int32_t add_hang = std::max<int32_t>(2, cur_hang);
                    if (cur_hang + add_hang > 30000) add_hang = std::max<int32_t>(0, 30000 - cur_hang);
                    if (add_hang > 0) {
                        apply_power_ex(s, s.enemies[ti].powers, PowerId::HANG_POWER, add_hang, true, false, depth);
                    }
                }
                break;
            }
            case CardId::HIGH_FIVE: {
                if (s.player.osty_alive) {
                    do_osty_aoe_atk(base_dmg);
                    if (!s.done) {
                        for (int i = 0; i < s.num_enemies && !s.done; ++i) {
                            if (s.enemies[i].alive && !(s.enemies[i].flags & EF_REVIVING)) {
                                apply_power_ex(s, s.enemies[i].powers, PowerId::VULNERABLE_POWER, magic, true, false, depth);
                            }
                        }
                    }
                }
                break;
            }
            case CardId::MISERY: {
                PowerId snap_ids[MAX_POWERS];
                int16_t snap_amts[MAX_POWERS];
                int n_snap = 0;
                // P1-6 FIX: Snapshot 2P per-slot enemy debuff auxiliary arrays before attack!
                int16_t snap_strangle[2] = {0, 0};
                int16_t snap_oblivion[2] = {0, 0};
                int16_t snap_sic_em[2] = {0, 0};
                uint8_t snap_kd[2] = {0, 0};
                uint8_t snap_fl[2] = {0, 0};
                uint8_t snap_tag_team[2] = {0, 0};
                if (!fizzle_target && ti >= 0 && ti < s.num_enemies && s.enemies[ti].alive) {
                    const EnemyState& src_e = s.enemies[ti];
                    for (int ps = 0; ps < 2; ++ps) {
                        snap_strangle[ps] = src_e.strangle_by_slot[ps];
                        snap_oblivion[ps] = src_e.oblivion_by_slot[ps];
                        snap_sic_em[ps]   = src_e.sic_em_by_slot[ps];
                        snap_kd[ps]       = src_e.knockdown_by_slot[ps];
                        snap_fl[ps]       = src_e.flanking_by_slot[ps];
                        snap_tag_team[ps] = src_e.tag_team_extra[ps];
                    }
                    const PowerMap& pm = src_e.powers;
                    int32_t temp_str_loss = pm.get(PowerId::ENFEEBLING_TOUCH_POWER) +
                                            pm.get(PowerId::MANGLE_POWER) +
                                            pm.get(PowerId::DARK_SHACKLES_POWER) +
                                            pm.get(PowerId::PIERCING_WAIL_POWER) +
                                            pm.get(PowerId::SHACKLING_POTION_POWER);
                    for (int k = 0; k < pm.count && n_snap < MAX_POWERS; ++k) {
                        PowerId pid = pm.slots[k].id;
                        int16_t amt = pm.slots[k].amount;
                        if (pid == PowerId::STRENGTH_POWER) {
                            if (amt < 0) {
                                int32_t net_str = static_cast<int32_t>(amt) + temp_str_loss;
                                if (net_str != 0) {
                                    snap_ids[n_snap] = PowerId::STRENGTH_POWER;
                                    snap_amts[n_snap] = static_cast<int16_t>(std::clamp<int32_t>(net_str, -999, 999));
                                    n_snap++;
                                }
                            }
                        } else if ((pid == PowerId::DEXTERITY_POWER && amt < 0) ||
                                   (amt > 0 && is_debuff_power(pid))) {
                            snap_ids[n_snap] = pid;
                            snap_amts[n_snap] = amt;
                            n_snap++;
                        }
                    }
                }
                do_single_atk(ti, base_dmg);
                if (!s.done && n_snap > 0) {
                    for (int j = 0; j < s.num_enemies && !s.done; ++j) {
                        if (j == ti || !s.enemies[j].alive || (s.enemies[j].flags & EF_REVIVING)) continue;
                        for (int k = 0; k < n_snap && !s.done && s.enemies[j].alive; ++k) {
                            const PowerId pid = snap_ids[k];
                            if (apply_power_ex(s, s.enemies[j].powers, pid, snap_amts[k], true, false, depth)) {
                                if (pid == PowerId::STRANGLE_POWER) {
                                    for (int ps = 0; ps < 2; ++ps) {
                                        s.enemies[j].strangle_by_slot[ps] = static_cast<int16_t>(std::min<int32_t>(30000, s.enemies[j].strangle_by_slot[ps] + snap_strangle[ps]));
                                    }
                                } else if (pid == PowerId::OBLIVION_POWER) {
                                    for (int ps = 0; ps < 2; ++ps) {
                                        s.enemies[j].oblivion_by_slot[ps] = static_cast<int16_t>(std::min<int32_t>(30000, s.enemies[j].oblivion_by_slot[ps] + snap_oblivion[ps]));
                                    }
                                } else if (pid == PowerId::SIC_EM_POWER) {
                                    for (int ps = 0; ps < 2; ++ps) {
                                        s.enemies[j].sic_em_by_slot[ps] = static_cast<int16_t>(std::min<int32_t>(30000, s.enemies[j].sic_em_by_slot[ps] + snap_sic_em[ps]));
                                    }
                                } else if (pid == PowerId::TAG_TEAM_POWER) {
                                    for (int ps = 0; ps < 2; ++ps) {
                                        s.enemies[j].tag_team_extra[ps] = static_cast<uint8_t>(std::min<int32_t>(10, static_cast<int32_t>(s.enemies[j].tag_team_extra[ps]) + static_cast<int32_t>(snap_tag_team[ps])));
                                    }
                                } else if (pid == PowerId::KNOCKDOWN_POWER) {
                                    for (int ps = 0; ps < 2; ++ps) {
                                        s.enemies[j].knockdown_by_slot[ps] = static_cast<uint8_t>(std::min<int32_t>(64, static_cast<int32_t>(s.enemies[j].knockdown_by_slot[ps]) + static_cast<int32_t>(snap_kd[ps])));
                                    }
                                    sync_enemy_kf_mult(s.enemies[j]);
                                } else if (pid == PowerId::FLANKING_POWER) {
                                    for (int ps = 0; ps < 2; ++ps) {
                                        s.enemies[j].flanking_by_slot[ps] = static_cast<uint8_t>(std::min<int32_t>(64, static_cast<int32_t>(s.enemies[j].flanking_by_slot[ps]) + static_cast<int32_t>(snap_fl[ps])));
                                    }
                                    sync_enemy_kf_mult(s.enemies[j]);
                                }
                            }
                        }
                    }
                }
                break;
            }
            case CardId::PULL_FROM_BELOW: {
                int base_hits = static_cast<int>(s.player.ethereal_played_combat);
                int hits = ts_hits(base_hits);
                did_attack_hit = true; // DamageCmd.Attack.WithHitCount(0) still consumes VigorPower!
                for (int h = 0; h < hits && !s.done && !target_ti_died && s.player.hp > 0; ++h) {
                    do_single_atk(ti, base_dmg);
                }
                break;
            }
            case CardId::RATTLE: {
                if (s.player.osty_alive) {
                    int hits = 1 + static_cast<int>(s.player.osty_attacks_turn);
                    do_osty_atk(ti, base_dmg, hits);
                }
                break;
            }
            case CardId::REAVE: {
                do_single_atk(ti, base_dmg);
                if (!s.done) generate_souls_into_draw(s, magic, upg);
                break;
            }
            case CardId::SCULPTING_STRIKE: {
                do_single_atk(ti, base_dmg);
                if (!s.done && !s.player.is_downed && s.player.hp > 0 && s.player.hand.count > 0) {
                    uint8_t elig[MAX_HAND];
                    uint8_t ne = 0;
                    for (uint8_t k = 0; k < s.player.hand.count && k < MAX_HAND; ++k) {
                        const CardInstance& hc = s.player.hand.cards[k];
                        const CardMeta hm = get_card_meta(hc.id);
                        const bool has_local_eth = ((hc.flags & CF_ETHEREAL) != 0) ||
                                                   (((hm.meta_flags & CMF_ETHEREAL) != 0) && !((hc.flags & CF_UPGRADED) && (hm.meta_flags & CMF_UPG_NO_ETHEREAL)));
                        if (!has_local_eth) elig[ne++] = k;
                    }
                    const int want = std::max<int>(1, static_cast<int>(magic)); // v0.115.0: 1 base, 2 upgraded!
                    if (ne <= want) {
                        for (uint8_t k = 0; k < ne; ++k) s.player.hand.cards[elig[k]].flags |= CF_ETHEREAL;
                    } else if (is_auto_play) {
                        s.card_select_rng.unstable_shuffle(elig, ne);
                        for (int k = 0; k < want; ++k) s.player.hand.cards[elig[k]].flags |= CF_ETHEREAL;
                    } else {
                        s.choice = ChoiceState{};
                        s.choice.mode = CHOICE_SCULPTING_STRIKE;
                        s.choice.pending_draw = static_cast<uint8_t>(want);
                        s.choice.pending_card = c;
                        s.choice.pending_exhaust = should_exhaust ? 1 : 0;
                        s.choice.pending_rupture_str = rupture_deferred;
                        for (uint8_t k = 0; k < ne; ++k) s.choice.candidates[k] = elig[k];
                        s.choice.num_candidates = ne;
                        entered_choice = true;
                    }
                }
                break;
            }
            case CardId::SEVERANCE: {
                do_single_atk(ti, base_dmg);
                if (!s.done) {
                    // 3 Souls: 1 random into draw, 1 into discard, 1 into hand
                    generate_souls_into_draw(s, 1, false);
                    if (s.player.discard.count < MAX_PILE) {
                        s.player.discard.push_back(make_generated_card(s, CardId::SOUL, false));
                    }
                    generate_souls_into_hand(s, 1, false);
                }
                break;
            }
            case CardId::SIC_EM: {
                if (s.player.osty_alive) do_osty_atk(ti, base_dmg, 1);
                if (!fizzle_target && !s.done && !target_ti_died && s.enemies[ti].alive) {
                    const int16_t sic_b = s.enemies[ti].powers.get(PowerId::SIC_EM_POWER);
                    if (apply_power_ex(s, s.enemies[ti].powers, PowerId::SIC_EM_POWER, magic, true, false, depth)) {
                        const int16_t sic_d = static_cast<int16_t>(s.enemies[ti].powers.get(PowerId::SIC_EM_POWER) - sic_b);
                        if (sic_d > 0) s.enemies[ti].sic_em_by_slot[s.actor_slot & 1u] = static_cast<int16_t>(std::min<int32_t>(30000, s.enemies[ti].sic_em_by_slot[s.actor_slot & 1u] + sic_d));
                    }
                }
                break;
            }
            case CardId::SNAP: {
                if (s.player.osty_alive) do_osty_atk(ti, base_dmg, 1);
                if (!s.done && !s.player.is_downed && s.player.hp > 0 && s.player.hand.count > 0) {
                    uint8_t elig[MAX_HAND];
                    uint8_t ne = 0;
                    for (uint8_t k = 0; k < s.player.hand.count && k < MAX_HAND; ++k) {
                        const CardInstance& hc = s.player.hand.cards[k];
                        if (!is_card_retain(hc, get_card_meta(hc.id))) elig[ne++] = k;
                    }
                    if (ne == 1) {
                        s.player.hand.cards[elig[0]].flags |= CF_RETAIN;
                    } else if (ne >= 2 && auto_resolve_necro) {
                        int pick = s.card_select_rng.next_int(ne);
                        s.player.hand.cards[elig[pick]].flags |= CF_RETAIN;
                    } else if (ne >= 2) {
                        s.choice = ChoiceState{};
                        s.choice.mode = CHOICE_SNAP_RETAIN;
                        s.choice.pending_card = c;
                        s.choice.pending_exhaust = should_exhaust ? 1 : 0;
                        s.choice.pending_rupture_str = rupture_deferred;
                        for (uint8_t k = 0; k < ne; ++k) s.choice.candidates[k] = elig[k];
                        s.choice.num_candidates = ne;
                        entered_choice = true;
                    }
                }
                break;
            }
            case CardId::SOUL_STORM: {
                int32_t dmg = static_cast<int32_t>(base_dmg) + static_cast<int32_t>(magic) * count_exhausted_souls(s);
                do_single_atk(ti, dmg);
                break;
            }
            case CardId::SQUEEZE: {
                if (s.player.osty_alive) {
                    int32_t dmg = static_cast<int32_t>(base_dmg) + static_cast<int32_t>(magic) * count_other_osty_attack_cards(s, c.sort_key);
                    do_osty_atk(ti, dmg, 1);
                }
                break;
            }
            case CardId::THE_SCYTHE: {
                do_single_atk(ti, static_cast<int32_t>(base_dmg) + static_cast<int32_t>(c.misc));
                c.misc = static_cast<int16_t>(std::min<int32_t>(9999, static_cast<int32_t>(c.misc) + static_cast<int32_t>(magic)));
                break;
            }
            case CardId::TIMES_UP: {
                int32_t doom_dmg = (!fizzle_target && ti >= 0 && ti < s.num_enemies)
                    ? static_cast<int32_t>(s.enemies[ti].powers.get(PowerId::DOOM_POWER))
                    : 0;
                do_single_atk(ti, doom_dmg);
                break;
            }
            case CardId::VEILPIERCER: {
                do_single_atk(ti, base_dmg);
                if (!s.done) {
                    apply_power_ex(s, s.player.powers, PowerId::VEILPIERCER_POWER, magic, true, false, depth);
                }
                break;
            }

            // --- Necrobinder Skills ---
            case CardId::BORROWED_TIME: {
                s.player.energy = static_cast<int8_t>(std::min<int32_t>(99, static_cast<int32_t>(s.player.energy) + magic));
                apply_power_ex(s, s.player.powers, PowerId::BORROWED_TIME_POWER, 1, false, false, depth);
                break;
            }
            case CardId::CAPTURE_SPIRIT: {
                if (!fizzle_target && ti >= 0 && ti < s.num_enemies && s.enemies[ti].alive) {
                    deal_damage_to_enemy_ex(s, ti, base_dmg, /*is_attack=*/false, nullptr, /*unblockable=*/true);
                }
                if (!s.done) generate_souls_into_draw(s, magic, false);
                break;
            }
            case CardId::CLEANSE: {
                summon_osty(s, magic);
                if (!s.done && !s.player.is_downed && s.player.hp > 0 && s.player.draw.count > 0) {
                    if (s.player.draw.count == 1) {
                        CardInstance ex = s.player.draw.remove_at(0);
                        exhaust_card(s, ex, false, depth + 1);
                    } else if (auto_resolve_necro) {
                        int pick = s.card_select_rng.next_int(s.player.draw.count);
                        CardInstance ex = s.player.draw.remove_at(pick);
                        exhaust_card(s, ex, false, depth + 1);
                    } else {
                        uint8_t order[MAX_PILE];
                        int n = s.player.draw.count;
                        for (int k = 0; k < n; ++k) order[k] = static_cast<uint8_t>(k);
                        std::sort(order, order + n, [&](uint8_t a, uint8_t b) {
                            return canonical_draw_card_less(s.player.draw.cards[a], s.player.draw.cards[b]);
                        });
                        const uint8_t lim = static_cast<uint8_t>(std::min<int>(n, MAX_CHOICE_CANDS));
                        s.choice = ChoiceState{};
                        s.choice.mode = CHOICE_CLEANSE;
                        s.choice.pending_card = c;
                        s.choice.pending_exhaust = should_exhaust ? 1 : 0;
                        s.choice.pending_rupture_str = rupture_deferred;
                        for (uint8_t k = 0; k < lim; ++k) s.choice.candidates[k] = order[k];
                        s.choice.num_candidates = lim;
                        entered_choice = true;
                    }
                }
                break;
            }
            case CardId::DEATHBRINGER: {
                for (int i = 0; i < s.num_enemies && !s.done; ++i) {
                    if (s.enemies[i].alive && !(s.enemies[i].flags & EF_REVIVING)) {
                        apply_power_ex(s, s.enemies[i].powers, PowerId::DOOM_POWER, magic, true, false, depth);
                    }
                }
                for (int i = 0; i < s.num_enemies && !s.done; ++i) {
                    if (s.enemies[i].alive && !(s.enemies[i].flags & EF_REVIVING)) {
                        apply_power_ex(s, s.enemies[i].powers, PowerId::WEAK_POWER, 1, true, false, depth);
                    }
                }
                break;
            }
            case CardId::DEATHS_DOOR: {
                int reps = 1 + ((s.player.necro_turn_flags & NTF_DOOM_APPLIED_TURN) ? static_cast<int>(magic) : 0);
                for (int k = 0; k < reps && !s.done; ++k) {
                    do_card_block(base_blk);
                }
                break;
            }
            case CardId::DEFY: {
                do_card_block(base_blk);
                if (!fizzle_target && !s.done && ti >= 0 && ti < s.num_enemies && s.enemies[ti].alive) {
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::WEAK_POWER, magic, true, false, depth);
                }
                break;
            }
            case CardId::DELAY: {
                do_card_block(base_blk);
                if (!s.done) apply_power_ex(s, s.player.powers, PowerId::ENERGY_NEXT_TURN_POWER, magic, true, false, depth);
                break;
            }
            case CardId::DIRGE: {
                for (int k = 0; k < x_energy && !s.done; ++k) {
                    summon_osty(s, magic);
                }
                if (!s.done && x_energy > 0) {
                    generate_souls_into_draw(s, x_energy, upg);
                }
                break;
            }
            case CardId::DREDGE: {
                int space = std::max<int>(0, MAX_HAND - static_cast<int>(s.player.hand.count));
                int take = std::min<int>(static_cast<int>(magic), std::min<int>(space, static_cast<int>(s.player.discard.count)));
                if (take > 0) {
                    if (take >= s.player.discard.count) {
                        while (s.player.discard.count > 0 && s.player.hand.count < MAX_HAND) {
                            s.player.hand.push_back(s.player.discard.remove_at(0));
                        }
                    } else if (auto_resolve_necro) {
                        for (int k = 0; k < take && s.player.discard.count > 0 && s.player.hand.count < MAX_HAND; ++k) {
                            int pick = s.card_select_rng.next_int(s.player.discard.count);
                            s.player.hand.push_back(s.player.discard.remove_at(pick));
                        }
                    } else {
                        s.choice = ChoiceState{};
                        s.choice.mode = CHOICE_DREDGE;
                        s.choice.pending_card = c;
                        s.choice.pending_exhaust = should_exhaust ? 1 : 0;
                        s.choice.pending_draw = static_cast<uint8_t>(take);
                        s.choice.pending_rupture_str = rupture_deferred;
                        const uint8_t lim = std::min<uint8_t>(s.player.discard.count, MAX_CHOICE_CANDS);
                        for (uint8_t k = 0; k < lim; ++k) s.choice.candidates[k] = k;
                        s.choice.num_candidates = lim;
                        entered_choice = true;
                    }
                }
                break;
            }
            case CardId::EIDOLON: {
                if (depth < 9 && s.player.exhaust.count > 0) {
                    uint32_t snap_keys[MAX_PILE];
                    CardId   snap_ids[MAX_PILE];
                    int n_snap = 0;
                    for (int i = 0; i < s.player.exhaust.count; ++i) {
                        const CardInstance& ec = s.player.exhaust.cards[i];
                        CardMeta em = get_card_meta(ec.id);
                        em.type = get_effective_card_type(ec, em);
                        if (is_card_ethereal(ec, em) && is_card_playable_type(ec.id, em.type)) {
                            snap_keys[n_snap] = ec.sort_key;
                            snap_ids[n_snap] = ec.id;
                            n_snap++;
                        }
                    }
                    for (int k = 0; k < n_snap && !s.done && s.player.hp > 0; ++k) {
                        int found = -1;
                        for (int i = 0; i < s.player.exhaust.count; ++i) {
                            if (s.player.exhaust.cards[i].sort_key == snap_keys[k] &&
                                s.player.exhaust.cards[i].id == snap_ids[k]) {
                                found = i;
                                break;
                            }
                        }
                        if (found < 0) continue;
                        CardInstance ec = s.player.exhaust.cards[found];
                        CardMeta em = get_card_meta(ec.id);
                        em.type = get_effective_card_type(ec, em);
                        em.target = get_combat_card_target(s, ec, em);
                        int rt = (em.target == TT_ANY_ENEMY) ? pick_random_alive_enemy(s) : 0;
                        if (em.target == TT_ANY_ENEMY && rt < 0) continue;
                        s.player.exhaust.remove_at(found);
                        // Let execute_card_play handle auto-play veto natively (re-exhausts Exhaust cards w/ FeelNoPain/DarkEmbrace!)
                        eid_fin_before = s.eidolon_fin_cnt;
                        eid_rem_before = s.eidolon_rem_cnt;
                        execute_card_play(s, ec, rt, /*is_auto_play=*/true, /*force_exhaust=*/false, calc_auto_play_x(s, ec), depth + 1, -1, false, 0, /*allow_auto_choice=*/!(s.end_turn_flags & 1u));
                        if (check_combat_end(s)) break;
                        if (s.choice.mode != CHOICE_NONE) {
                            // Insert remaining snapshotted Ethereal cards (reversed so back-pop runs forward!) at eid_rem_before,
                            // BELOW any inner nested Eidolon's queued cards so inner Eidolons complete first (only if frame fits on 4-slot stack!).
                            if (s.eidolon_fin_cnt < 4) {
                                const int n_rem = std::min<int>(n_snap - (k + 1), static_cast<int>(MAX_PILE - s.eidolon_rem_cnt));
                                if (n_rem > 0) {
                                    const int inner_cnt = static_cast<int>(s.eidolon_rem_cnt) - static_cast<int>(eid_rem_before);
                                    for (int m = inner_cnt - 1; m >= 0; --m) {
                                        s.eidolon_rem_keys[eid_rem_before + n_rem + m] = s.eidolon_rem_keys[eid_rem_before + m];
                                        s.eidolon_rem_ids[eid_rem_before + n_rem + m]  = s.eidolon_rem_ids[eid_rem_before + m];
                                    }
                                    for (int r = 0; r < n_rem; ++r) {
                                        int src_idx = (k + 1) + (n_rem - 1 - r);
                                        s.eidolon_rem_keys[eid_rem_before + r] = static_cast<uint16_t>(snap_keys[src_idx]);
                                        s.eidolon_rem_ids[eid_rem_before + r]  = snap_ids[src_idx];
                                    }
                                    s.eidolon_rem_cnt = static_cast<uint8_t>(s.eidolon_rem_cnt + n_rem);
                                    eid_rem_added = static_cast<uint8_t>(n_rem);
                                }
                            }
                            break;
                        }
                    }
                }
                break;
            }
            case CardId::END_OF_DAYS: {
                for (int i = 0; i < s.num_enemies && !s.done; ++i) {
                    if (s.enemies[i].alive && !(s.enemies[i].flags & EF_REVIVING)) {
                        apply_power_ex(s, s.enemies[i].powers, PowerId::DOOM_POWER, magic, true, false, depth);
                    }
                }
                if (!s.done) trigger_doom_kill_enemies(s);
                break;
            }
            case CardId::ENFEEBLING_TOUCH: {
                if (!fizzle_target && ti >= 0 && ti < s.num_enemies && s.enemies[ti].alive) {
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::ENFEEBLING_TOUCH_POWER, magic, true, false, depth);
                }
                break;
            }
            case CardId::GRAVE_WARDEN: {
                do_card_block(base_blk);
                if (!s.done) generate_souls_into_draw(s, magic, false);
                break;
            }
            case CardId::INVOKE: {
                apply_power_ex(s, s.player.powers, PowerId::SUMMON_NEXT_TURN_POWER, magic, true, false, depth);
                apply_power_ex(s, s.player.powers, PowerId::ENERGY_NEXT_TURN_POWER, magic, true, false, depth);
                break;
            }
            case CardId::NEGATIVE_PULSE: {
                do_card_block(base_blk);
                for (int i = 0; i < s.num_enemies && !s.done; ++i) {
                    if (s.enemies[i].alive && !(s.enemies[i].flags & EF_REVIVING)) {
                        apply_power_ex(s, s.enemies[i].powers, PowerId::DOOM_POWER, magic, true, false, depth);
                    }
                }
                break;
            }
            case CardId::NO_ESCAPE: {
                if (!fizzle_target && ti >= 0 && ti < s.num_enemies && s.enemies[ti].alive) {
                    int32_t cur_doom = s.enemies[ti].powers.get(PowerId::DOOM_POWER);
                    int32_t add_doom = static_cast<int32_t>(magic) + 5 * (cur_doom / 10);
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::DOOM_POWER, add_doom, true, false, depth);
                }
                break;
            }
            case CardId::OBLIVION: {
                if (!fizzle_target && ti >= 0 && ti < s.num_enemies && s.enemies[ti].alive) {
                    const int16_t obl_b = s.enemies[ti].powers.get(PowerId::OBLIVION_POWER);
                    if (apply_power_ex(s, s.enemies[ti].powers, PowerId::OBLIVION_POWER, magic, true, false, depth)) {
                        const int16_t obl_d = static_cast<int16_t>(s.enemies[ti].powers.get(PowerId::OBLIVION_POWER) - obl_b);
                        if (obl_d > 0) s.enemies[ti].oblivion_by_slot[s.actor_slot & 1u] = static_cast<int16_t>(std::min<int32_t>(30000, s.enemies[ti].oblivion_by_slot[s.actor_slot & 1u] + obl_d));
                    }
                }
                break;
            }
            case CardId::PARSE:
                draw_cards(s, magic, false, depth + 1);
                break;
            case CardId::PULL_AGGRO: {
                summon_osty(s, magic);
                if (!s.done) do_card_block(base_blk);
                break;
            }
            case CardId::PUTREFY: {
                if (!fizzle_target && ti >= 0 && ti < s.num_enemies && s.enemies[ti].alive) {
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::WEAK_POWER, magic, true, false, depth);
                    if (s.enemies[ti].alive) {
                        apply_power_ex(s, s.enemies[ti].powers, PowerId::VULNERABLE_POWER, magic, true, false, depth);
                    }
                }
                break;
            }
            case CardId::SACRIFICE: {
                if (s.player.osty_alive) {
                    int32_t blk = static_cast<int32_t>(s.player.osty_max_hp) * 3;
                    kill_osty(s);
                    if (!s.done && blk > 0) do_card_block(blk);
                }
                break;
            }
            case CardId::SCOURGE: {
                if (!fizzle_target && ti >= 0 && ti < s.num_enemies && s.enemies[ti].alive) {
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::DOOM_POWER, magic, true, false, depth);
                }
                if (!s.done) draw_cards(s, upg ? 2 : 1, false, depth + 1);
                break;
            }
            case CardId::SEANCE: {
                if (s.player.draw.count > 0) {
                    if (s.player.draw.count == 1) {
                        s.player.draw.cards[0] = make_generated_card(s, CardId::SOUL, false);
                    } else if (auto_resolve_necro) {
                        int pick = s.card_select_rng.next_int(s.player.draw.count);
                        s.player.draw.cards[pick] = make_generated_card(s, CardId::SOUL, false);
                    } else {
                        uint8_t order[MAX_PILE];
                        int n = s.player.draw.count;
                        for (int k = 0; k < n; ++k) order[k] = static_cast<uint8_t>(k);
                        std::sort(order, order + n, [&](uint8_t a, uint8_t b) {
                            return canonical_draw_card_less(s.player.draw.cards[a], s.player.draw.cards[b]);
                        });
                        const uint8_t lim = static_cast<uint8_t>(std::min<int>(n, MAX_CHOICE_CANDS));
                        s.choice = ChoiceState{};
                        s.choice.mode = CHOICE_SEANCE;
                        s.choice.pending_card = c;
                        s.choice.pending_exhaust = should_exhaust ? 1 : 0;
                        s.choice.pending_rupture_str = rupture_deferred;
                        for (uint8_t k = 0; k < lim; ++k) s.choice.candidates[k] = order[k];
                        s.choice.num_candidates = lim;
                        entered_choice = true;
                    }
                }
                break;
            }
            case CardId::SHARED_FATE: {
                apply_power_ex(s, s.player.powers, PowerId::STRENGTH_POWER, -2, false, false, depth);
                if (!fizzle_target && !s.done && ti >= 0 && ti < s.num_enemies && s.enemies[ti].alive) {
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::STRENGTH_POWER, -magic, true, false, depth);
                }
                break;
            }
            case CardId::SPUR: {
                summon_osty(s, magic);
                if (!s.done && s.player.osty_alive) {
                    int16_t heal_amt = upg ? 7 : 5;
                    s.player.osty_hp = static_cast<int16_t>(std::min<int32_t>(s.player.osty_max_hp, static_cast<int32_t>(s.player.osty_hp) + heal_amt));
                }
                break;
            }
            case CardId::TRANSFIGURE: {
                if (s.player.hand.count == 1) {
                    apply_transfigure_to_card(s, s.player.hand.cards[0]);
                } else if (s.player.hand.count >= 2 && auto_resolve_necro) {
                    int pick = s.card_select_rng.next_int(s.player.hand.count);
                    apply_transfigure_to_card(s, s.player.hand.cards[pick]);
                } else if (s.player.hand.count >= 2) {
                    s.choice = ChoiceState{};
                    s.choice.mode = CHOICE_TRANSFIGURE;
                    s.choice.pending_card = c;
                    s.choice.pending_exhaust = should_exhaust ? 1 : 0;
                    s.choice.pending_rupture_str = rupture_deferred;
                    const uint8_t lim = std::min<uint8_t>(s.player.hand.count, MAX_HAND);
                    for (uint8_t k = 0; k < lim; ++k) s.choice.candidates[k] = k;
                    s.choice.num_candidates = lim;
                    entered_choice = true;
                }
                break;
            }
            case CardId::WISP:
                s.player.energy = static_cast<int8_t>(std::min<int32_t>(99, static_cast<int32_t>(s.player.energy) + magic));
                break;

            // --- Necrobinder Powers ---
            case CardId::CALCIFY:
                apply_power_ex(s, s.player.powers, PowerId::CALCIFY_POWER, magic, true, false, depth);
                break;
            case CardId::CALL_OF_THE_VOID:
                apply_power_ex(s, s.player.powers, PowerId::CALL_OF_THE_VOID_POWER, magic, true, false, depth);
                break;
            case CardId::COUNTDOWN:
                apply_power_ex(s, s.player.powers, PowerId::COUNTDOWN_POWER, magic, true, false, depth);
                break;
            case CardId::DANSE_MACABRE:
                apply_power_ex(s, s.player.powers, PowerId::DANSE_MACABRE_POWER, magic, true, false, depth);
                break;
            case CardId::DEMESNE:
                apply_power_ex(s, s.player.powers, PowerId::DEMESNE_POWER, magic, true, false, depth);
                break;
            case CardId::DEVOUR_LIFE:
                apply_power_ex(s, s.player.powers, PowerId::DEVOUR_LIFE_POWER, magic, true, false, depth);
                break;
            case CardId::FRIENDSHIP:
                apply_power_ex(s, s.player.powers, PowerId::STRENGTH_POWER, -magic, false, false, depth);
                apply_power_ex(s, s.player.powers, PowerId::FRIENDSHIP_POWER, 1, true, false, depth);
                break;
            case CardId::HAUNT:
                apply_power_ex(s, s.player.powers, PowerId::HAUNT_POWER, magic, true, false, depth);
                break;
            case CardId::LETHALITY:
                apply_power_ex(s, s.player.powers, PowerId::LETHALITY_POWER, magic, true, false, depth);
                break;
            case CardId::NECRO_MASTERY:
                summon_osty(s, magic);
                if (!s.done) apply_power_ex(s, s.player.powers, PowerId::NECRO_MASTERY_POWER, 1, true, false, depth);
                break;
            case CardId::NEUROSURGE:
                s.player.energy = static_cast<int8_t>(std::min<int32_t>(99, static_cast<int32_t>(s.player.energy) + magic));
                draw_cards(s, 2, false, depth + 1);
                if (!s.done) apply_power_ex(s, s.player.powers, PowerId::NEUROSURGE_POWER, 3, false, false, depth);
                break;
            case CardId::PAGESTORM:
                apply_power_ex(s, s.player.powers, PowerId::PAGESTORM_POWER, magic, true, false, depth);
                break;
            case CardId::REAPER_FORM:
                apply_power_ex(s, s.player.powers, PowerId::REAPER_FORM_POWER, magic, true, false, depth);
                break;
            case CardId::SENTRY_MODE:
                apply_power_ex(s, s.player.powers, PowerId::SENTRY_MODE_POWER, magic, true, false, depth);
                break;
            case CardId::SHROUD:
                apply_power_ex(s, s.player.powers, PowerId::SHROUD_POWER, magic, true, false, depth);
                break;
            case CardId::SLEIGHT_OF_FLESH:
                apply_power_ex(s, s.player.powers, PowerId::SLEIGHT_OF_FLESH_POWER, magic, true, false, depth);
                break;
            case CardId::SPIRIT_OF_ASH:
                apply_power_ex(s, s.player.powers, PowerId::SPIRIT_OF_ASH_POWER, magic, true, false, depth);
                break;

            // =================================================================
            // REGENT CARDS (STS2 v0.114.0 — 84 remaining SP + 4 Tokens; METEOR_SHOWER/THE_SEALED_THRONE/DEBRIS above)
            // =================================================================
            case CardId::STRIKE_REGENT:
            case CardId::BOMBARDMENT:
            case CardId::DEVASTATE:
            case CardId::KINGLY_KICK:
            case CardId::MAKE_IT_SO:
            case CardId::MINION_DIVE_BOMB:
                do_single_atk(ti, base_dmg);
                break;
            case CardId::DEFEND_REGENT:
            case CardId::CLOAK_OF_STARS:
            case CardId::I_AM_INVINCIBLE:
            case CardId::PARTICLE_WALL:
            case CardId::MINION_SACRIFICE:
                do_card_block(base_blk);
                break;
            case CardId::FALLING_STAR:
            case CardId::COMET:
            case CardId::GAMMA_BLAST: {
                do_single_atk(ti, base_dmg);
                if (!target_ti_died && !fizzle_target && ti >= 0 && ti < s.num_enemies && s.enemies[ti].alive) {
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::WEAK_POWER, magic, true, false, depth);
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::VULNERABLE_POWER, magic, true, false, depth);
                }
                break;
            }
            case CardId::VENERATE:
            case CardId::ROYAL_GAMBLE:
                gain_stars(s, magic, depth + 1);
                break;
            case CardId::SOVEREIGN_BLADE: {
                const int32_t sb_dmg = 10 + static_cast<int32_t>(c.misc);
                if (s.player.powers.get(PowerId::SEEKING_EDGE_POWER) > 0) {
                    do_aoe_atk(sb_dmg, 1);
                } else {
                    do_single_atk(ti, sb_dmg);
                }
                if (!s.done && s.player.hp > 0) {
                    int16_t parry = s.player.powers.get(PowerId::PARRY_POWER);
                    if (parry > 0) do_card_block(parry);
                }
                break;
            }
            case CardId::MINION_STRIKE: {
                do_single_atk(ti, base_dmg);
                if (!s.done && depth < 12) draw_cards(s, magic, false, depth + 1);
                break;
            }
            case CardId::ASTRAL_PULSE:
            case CardId::SEVEN_STARS:
                do_aoe_atk(base_dmg, ts_hits(magic));
                break;
            case CardId::BEAT_INTO_SHAPE: {
                const int hits_before = (!fizzle_target && ti >= 0 && ti < s.num_enemies)
                    ? static_cast<int>((s.num_players > 1) ? s.enemies[ti].atk_hits_taken_by_slot[s.actor_slot & 1u] : s.enemies[ti].atk_hits_taken_turn) : 0;
                do_single_atk(ti, base_dmg);
                if (!s.done) forge_sovereign_blade(s, static_cast<int32_t>(magic) * (1 + hits_before), depth + 1);
                break;
            }
            case CardId::CELESTIAL_MIGHT: {
                const int eff_h = ts_hits(magic);
                for (int h = 0; h < eff_h && !s.done && !target_ti_died; ++h) {
                    do_single_atk(ti, base_dmg);
                }
                break;
            }
            case CardId::COLLISION_COURSE: {
                do_single_atk(ti, base_dmg);
                if (!s.done) {
                    CardInstance db = make_generated_card(s, CardId::DEBRIS, /*free_this_turn=*/false);
                    if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(db);
                    else if (s.player.discard.count < MAX_PILE) s.player.discard.push_back(db);
                }
                break;
            }
            case CardId::CRASH_LANDING: {
                do_aoe_atk(base_dmg, 1);
                while (!s.done && s.player.hand.count < MAX_HAND) {
                    s.player.hand.push_back(make_generated_card(s, CardId::DEBRIS, /*free_this_turn=*/false, /*trigger_gen_hook=*/false));
                    on_card_generated_by_player(s, depth + 1, /*is_status=*/true);
                }
                break;
            }
            case CardId::CRESCENT_SPEAR: {
                const int32_t k_star = count_star_cost_cards_in_combat(s, /*self_is_star_card=*/true);
                do_single_atk(ti, static_cast<int32_t>(base_dmg) + static_cast<int32_t>(magic) * k_star);
                break;
            }
            case CardId::CRUSH_UNDER: {
                uint8_t snap_alive[MAX_ENEMIES] = {};
                const int snap_n = std::min<int>(s.num_enemies, MAX_ENEMIES);
                for (int i = 0; i < snap_n; ++i) {
                    if (s.enemies[i].alive && !(s.enemies[i].flags & EF_REVIVING)) snap_alive[i] = 1;
                }
                do_aoe_atk(base_dmg, 1);
                for (int i = 0; i < snap_n && !s.done; ++i) {
                    if (snap_alive[i] && s.enemies[i].alive && !(s.enemies[i].flags & EF_REVIVING)) {
                        apply_power_ex(s, s.enemies[i].powers, PowerId::CRUSH_UNDER_POWER, magic, true, false, depth);
                    }
                }
                break;
            }
            case CardId::DYING_STAR: {
                uint8_t snap_alive[MAX_ENEMIES] = {};
                const int snap_n = std::min<int>(s.num_enemies, MAX_ENEMIES);
                for (int i = 0; i < snap_n; ++i) {
                    if (s.enemies[i].alive && !(s.enemies[i].flags & EF_REVIVING)) snap_alive[i] = 1;
                }
                do_aoe_atk(base_dmg, 1);
                for (int i = 0; i < snap_n && !s.done; ++i) {
                    if (snap_alive[i] && s.enemies[i].alive && !(s.enemies[i].flags & EF_REVIVING)) {
                        apply_power_ex(s, s.enemies[i].powers, PowerId::DYING_STAR_POWER, magic, true, false, depth);
                    }
                }
                break;
            }
            case CardId::GUIDING_STAR: {
                do_single_atk(ti, base_dmg);
                if (!s.done) apply_power_ex(s, s.player.powers, PowerId::DRAW_CARDS_NEXT_TURN_POWER, magic, true, false, depth);
                break;
            }
            case CardId::HEAVENLY_DRILL: {
                int hx = x_energy;
                if (hx >= 4) hx *= 2;
                const int eff_h = ts_hits(hx);
                for (int h = 0; h < eff_h && !s.done && !target_ti_died; ++h) {
                    do_single_atk(ti, base_dmg);
                }
                break;
            }
            case CardId::HEGEMONY: {
                do_single_atk(ti, base_dmg);
                if (!s.done) apply_power_ex(s, s.player.powers, PowerId::ENERGY_NEXT_TURN_POWER, magic, true, false, depth);
                break;
            }
            case CardId::HEIRLOOM_HAMMER: {
                do_single_atk(ti, base_dmg);
                if (!s.done && !s.player.is_downed && s.player.hp > 0 && s.player.hand.count > 0) {
                    uint8_t cands[MAX_HAND];
                    uint8_t cnt = 0;
                    for (uint8_t i = 0; i < s.player.hand.count && i < MAX_HAND; ++i) {
                        if (is_colorless_card_for_heirloom(s.player.hand.cards[i].id)) {
                            cands[cnt++] = i;
                        }
                    }
                    if (cnt == 1 || (cnt > 1 && is_auto_play)) {
                        CardInstance clone = s.player.hand.cards[cands[0]];
                        clone.sort_key = s.next_sort_key++;
                        clone.deck_slot = 0xFF;
                        clone.enchant_flags &= static_cast<uint8_t>(~CEF_PLAYED_TURN);
                        if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(clone);
                        else if (s.player.discard.count < MAX_PILE) s.player.discard.push_back(clone);
                        on_card_generated_by_player(s, depth + 1);
                    } else if (cnt > 1) {
                        s.choice = ChoiceState{};
                        s.choice.mode = CHOICE_HEIRLOOM_HAMMER;
                        s.choice.pending_exhaust = should_exhaust ? 1 : 0;
                        s.choice.pending_rupture_str = rupture_deferred;
                        s.choice.pending_card = c;
                        for (uint8_t k = 0; k < cnt; ++k) s.choice.candidates[k] = cands[k];
                        s.choice.num_candidates = cnt;
                        entered_choice = true;
                    }
                }
                break;
            }
            case CardId::KINGLY_PUNCH: {
                do_single_atk(ti, static_cast<int32_t>(base_dmg) + static_cast<int32_t>(c.misc));
                break;
            }
            case CardId::KNOCKOUT_BLOW: {
                bool hit_died = false;
                do_single_atk(ti, base_dmg, nullptr, &hit_died);
                if (hit_died && !s.done) gain_stars(s, magic, depth + 1);
                break;
            }
            case CardId::LUNAR_BLAST: {
                const int eff_h = ts_hits(static_cast<int>(s.player.skills_played_turn));
                for (int h = 0; h < eff_h && !s.done && !target_ti_died; ++h) {
                    do_single_atk(ti, base_dmg);
                }
                break;
            }
            case CardId::PHOTON_CUT: {
                do_single_atk(ti, base_dmg);
                if (!s.done && !s.player.is_downed && s.player.hp > 0 && depth < 12) draw_cards(s, magic, false, depth + 1);
                if (!s.done && !s.player.is_downed && s.player.hp > 0 && s.player.hand.count > 0) {
                    if (s.player.hand.count == 1 || is_auto_play) {
                        CardInstance mv = s.player.hand.remove_at(0);
                        if (s.player.draw.count < MAX_PILE) {
                            for (int k = s.player.draw.count; k > 0; --k) s.player.draw.cards[k] = s.player.draw.cards[k - 1];
                            s.player.draw.cards[0] = mv;
                            s.player.draw.count++;
                        }
                    } else {
                        s.choice = ChoiceState{};
                        s.choice.mode = CHOICE_PUT_ON_TOP_HAND;
                        s.choice.pending_exhaust = should_exhaust ? 1 : 0;
                        s.choice.pending_rupture_str = rupture_deferred;
                        s.choice.pending_card = c;
                        const uint8_t lim = std::min<uint8_t>(s.player.hand.count, MAX_HAND);
                        for (uint8_t k = 0; k < lim; ++k) s.choice.candidates[k] = k;
                        s.choice.num_candidates = lim;
                        entered_choice = true;
                    }
                }
                break;
            }
            case CardId::RADIATE: {
                const int eff_h = ts_hits(static_cast<int>(s.player.stars_gained_turn));
                do_aoe_atk(base_dmg, eff_h);
                break;
            }
            case CardId::SHINING_STRIKE:
            case CardId::SOLAR_STRIKE: {
                do_single_atk(ti, base_dmg);
                if (!s.done) gain_stars(s, magic, depth + 1);
                break;
            }
            case CardId::STARDUST: {
                const int eff_h = ts_hits(x_energy);
                for (int h = 0; h < eff_h && !s.done; ++h) {
                    int rt = pick_random_alive_enemy(s);
                    if (rt < 0) break;
                    do_single_atk(rt, base_dmg);
                }
                break;
            }
            case CardId::SUPERMASSIVE: {
                do_single_atk(ti, static_cast<int32_t>(base_dmg) + static_cast<int32_t>(magic) * static_cast<int32_t>(s.player.cards_generated_combat));
                break;
            }
            case CardId::WROUGHT_IN_WAR: {
                do_single_atk(ti, base_dmg);
                if (!s.done) forge_sovereign_blade(s, magic, depth + 1);
                break;
            }
            // Regent Skills
            case CardId::ALIGNMENT:
                s.player.energy = static_cast<int8_t>(std::min<int32_t>(99, static_cast<int32_t>(s.player.energy) + magic));
                break;
            case CardId::BEGONE: {
                if (!s.done && s.player.hand.count > 0) {
                    if (s.player.hand.count == 1 || is_auto_play) {
                        CardInstance ms = make_generated_card(s, CardId::MINION_STRIKE, /*free_this_turn=*/false, /*trigger_gen_hook=*/false);
                        if (upg) upgrade_card_in_place(ms);
                        s.player.hand.cards[0] = ms;
                        on_card_generated_by_player(s, depth + 1);
                    } else {
                        s.choice = ChoiceState{};
                        s.choice.mode = CHOICE_BEGONE;
                        s.choice.pending_str = upg ? 1 : 0;
                        s.choice.pending_exhaust = should_exhaust ? 1 : 0;
                        s.choice.pending_rupture_str = rupture_deferred;
                        s.choice.pending_card = c;
                        const uint8_t lim = std::min<uint8_t>(s.player.hand.count, MAX_HAND);
                        for (uint8_t k = 0; k < lim; ++k) s.choice.candidates[k] = k;
                        s.choice.num_candidates = lim;
                        entered_choice = true;
                    }
                }
                break;
            }
            case CardId::BIG_BANG: {
                // Exact order: Draw 1 -> Gain 1 Star -> Gain 1 Energy -> Forge 5
                if (depth < 12) draw_cards(s, 1, false, depth + 1);
                if (!s.done) gain_stars(s, 1, depth + 1);
                if (!s.done) s.player.energy = static_cast<int8_t>(std::min<int32_t>(99, static_cast<int32_t>(s.player.energy) + 1));
                if (!s.done) forge_sovereign_blade(s, magic, depth + 1);
                break;
            }
            case CardId::BULWARK: {
                do_card_block(base_blk);
                if (!s.done) forge_sovereign_blade(s, magic, depth + 1);
                break;
            }
            case CardId::BUNDLE_OF_JOY: {
                CardId col_ids[8];
                int n_gen = pick_distinct_colorless_cards(s, std::min<int>(8, static_cast<int>(magic)), col_ids);
                for (int k = 0; k < n_gen && !s.done; ++k) {
                    CardInstance gc = make_generated_card(s, col_ids[k], /*free_this_turn=*/false, /*trigger_gen_hook=*/false);
                    if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(gc);
                    else if (s.player.discard.count < MAX_PILE) s.player.discard.push_back(gc);
                    on_card_generated_by_player(s, depth + 1);
                }
                break;
            }
            case CardId::CHARGE: {
                if (!s.done && s.player.draw.count > 0) {
                    const int dcnt = static_cast<int>(s.player.draw.count);
                    const int need = std::min<int>(static_cast<int>(magic), dcnt);
                    if (need >= dcnt || is_auto_play) {
                        uint16_t ch_keys[MAX_PILE];
                        for (int i = 0; i < need; ++i) ch_keys[i] = s.player.draw.cards[i].sort_key;
                        for (int i = 0; i < need && !s.done; ++i) {
                            int slot = -1;
                            for (int j = 0; j < s.player.draw.count; ++j) {
                                if (s.player.draw.cards[j].sort_key == ch_keys[i]) { slot = j; break; }
                            }
                            if (slot < 0) continue;
                            CardInstance mdb = make_generated_card(s, CardId::MINION_DIVE_BOMB, /*free_this_turn=*/false, /*trigger_gen_hook=*/false);
                            if (upg) upgrade_card_in_place(mdb);
                            s.player.draw.cards[slot] = mdb;
                            on_card_generated_by_player(s, depth + 1);
                        }
                    } else {
                        uint8_t idx[MAX_PILE];
                        for (int i = 0; i < dcnt; ++i) idx[i] = static_cast<uint8_t>(i);
                        std::sort(idx, idx + dcnt, [&](uint8_t a, uint8_t b) {
                            return canonical_draw_card_less(s.player.draw.cards[a], s.player.draw.cards[b]);
                        });
                        s.choice = ChoiceState{};
                        s.choice.mode = CHOICE_CHARGE;
                        s.choice.pending_draw = static_cast<uint8_t>(need);
                        s.choice.pending_str = upg ? 1 : 0;
                        s.choice.pending_exhaust = should_exhaust ? 1 : 0;
                        s.choice.pending_rupture_str = rupture_deferred;
                        s.choice.pending_card = c;
                        uint8_t lim = static_cast<uint8_t>(std::min<int>(MAX_CHOICE_CANDS, dcnt));
                        for (uint8_t k = 0; k < lim; ++k) s.choice.candidates[k] = idx[k];
                        s.choice.num_candidates = lim;
                        entered_choice = true;
                    }
                }
                break;
            }
            case CardId::CONQUEROR: {
                forge_sovereign_blade(s, magic, depth + 1);
                if (!s.done && !target_ti_died && !fizzle_target && ti >= 0 && ti < s.num_enemies && s.enemies[ti].alive) {
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::CONQUEROR_POWER, 1, true, false, depth);
                }
                break;
            }
            case CardId::CONVERGENCE: {
                apply_power_ex(s, s.player.powers, PowerId::RETAIN_HAND_POWER, 1, true, false, depth);
                apply_power_ex(s, s.player.powers, PowerId::ENERGY_NEXT_TURN_POWER, 1, true, false, depth);
                apply_power_ex(s, s.player.powers, PowerId::STAR_NEXT_TURN_POWER, magic, true, false, depth);
                break;
            }
            case CardId::COSMIC_INDIFFERENCE: {
                do_card_block(base_blk);
                if (!s.done && s.player.discard.count > 0) {
                    if (s.player.discard.count == 1 || is_auto_play) {
                        CardInstance mv = s.player.discard.remove_at(0);
                        if (s.player.draw.count < MAX_PILE) {
                            for (int k = s.player.draw.count; k > 0; --k) s.player.draw.cards[k] = s.player.draw.cards[k - 1];
                            s.player.draw.cards[0] = mv;
                            s.player.draw.count++;
                        }
                    } else {
                        s.choice = ChoiceState{};
                        s.choice.mode = CHOICE_HEADBUTT_DISCARD;
                        s.choice.pending_exhaust = should_exhaust ? 1 : 0;
                        s.choice.pending_rupture_str = rupture_deferred;
                        s.choice.pending_card = c;
                        uint8_t lim = std::min<uint8_t>(static_cast<uint8_t>(MAX_CHOICE_CANDS), s.player.discard.count);
                        for (uint8_t k = 0; k < lim; ++k) s.choice.candidates[k] = k;
                        s.choice.num_candidates = lim;
                        entered_choice = true;
                    }
                }
                break;
            }
            case CardId::DECISIONS_DECISIONS: {
                if (depth < 12) draw_cards(s, magic, false, depth + 1);
                if (!s.done && s.player.hand.count > 0) {
                    uint8_t cands[MAX_HAND];
                    uint8_t cnt = 0;
                    for (uint8_t i = 0; i < s.player.hand.count && i < MAX_HAND; ++i) {
                        const CardInstance& hc = s.player.hand.cards[i];
                        const CardMeta hm = get_card_meta(hc.id);
                        const CardType ht = get_effective_card_type(hc, hm);
                        if (ht == CT_SKILL && is_card_playable_type(hc.id, ht) && hm.cost >= 0) {
                            cands[cnt++] = i;
                        }
                    }
                    if (cnt > 0) {
                        if (is_auto_play) {
                            if (depth < 8) {
                                CardInstance sel = s.player.hand.remove_at(cands[0]);
                                const uint16_t sel_sk = sel.sort_key;
                                for (int rep_d = 0; rep_d < 3 && !s.done && s.player.hp > 0; ++rep_d) {
                                    if (rep_d > 0) {
                                        if (!remove_card_by_sort_key_any_pile(s, sel_sk, sel, /*include_exhaust=*/true)) break;
                                    }
                                    CardMeta sm = get_card_meta(sel.id);
                                    sm.type = get_effective_card_type(sel, sm);
                                    sm.target = get_combat_card_target(s, sel, sm);
                                    int rt = (sm.target == TT_ANY_ENEMY) ? pick_random_alive_enemy(s) : 0;
                                    if (sm.target == TT_ANY_ENEMY && rt < 0) {
                                        s.player.discard.push_back(sel);
                                        break;
                                    }
                                    execute_card_play(s, sel, rt, /*is_auto_play=*/true, /*force_exhaust=*/false, calc_auto_play_x(s, sel), depth + 1, -1, false, 0);
                                    if (check_combat_end(s) || (s.end_turn_flags & 2u)) break;
                                }
                            }
                        } else {
                            s.choice = ChoiceState{};
                            s.choice.mode = CHOICE_DECISIONS_DECISIONS;
                            s.choice.pending_exhaust = should_exhaust ? 1 : 0;
                            s.choice.pending_rupture_str = rupture_deferred;
                            s.choice.pending_card = c;
                            for (uint8_t k = 0; k < cnt; ++k) s.choice.candidates[k] = cands[k];
                            s.choice.num_candidates = cnt;
                            entered_choice = true;
                        }
                    }
                }
                break;
            }
            case CardId::FOREGONE_CONCLUSION:
                apply_power_ex(s, s.player.powers, PowerId::FOREGONE_CONCLUSION_POWER, magic, true, false, depth);
                break;
            case CardId::GATHER_LIGHT: {
                do_card_block(base_blk);
                if (!s.done) gain_stars(s, magic, depth + 1);
                break;
            }
            case CardId::GLIMMER: {
                if (depth < 12) draw_cards(s, magic, false, depth + 1);
                if (!s.done && s.player.hand.count > 0) {
                    if (s.player.hand.count == 1 || is_auto_play) {
                        CardInstance mv = s.player.hand.remove_at(0);
                        if (s.player.draw.count < MAX_PILE) {
                            for (int k = s.player.draw.count; k > 0; --k) s.player.draw.cards[k] = s.player.draw.cards[k - 1];
                            s.player.draw.cards[0] = mv;
                            s.player.draw.count++;
                        }
                    } else {
                        s.choice = ChoiceState{};
                        s.choice.mode = CHOICE_PUT_ON_TOP_HAND;
                        s.choice.pending_exhaust = should_exhaust ? 1 : 0;
                        s.choice.pending_rupture_str = rupture_deferred;
                        s.choice.pending_card = c;
                        const uint8_t lim = std::min<uint8_t>(s.player.hand.count, MAX_HAND);
                        for (uint8_t k = 0; k < lim; ++k) s.choice.candidates[k] = k;
                        s.choice.num_candidates = lim;
                        entered_choice = true;
                    }
                }
                break;
            }
            case CardId::GLITTERSTREAM: {
                // Exact sts2.dll Glitterstream.cs: Hook.ModifyBlock(magic, ValueProp.Move) BEFORE gaining Block & applying BlockNextTurn!
                int32_t next_blk = calc_card_block(s, static_cast<int32_t>(magic) + calc_enchant_block_add(c), false, /*is_live_preview=*/false, track_stretch);
                do_card_block(base_blk);
                if (!s.done && next_blk > 0) {
                    apply_power_ex(s, s.player.powers, PowerId::BLOCK_NEXT_TURN_POWER, static_cast<int16_t>(std::min<int32_t>(9999, next_blk)), true, false, depth);
                }
                break;
            }
            case CardId::GLOW: {
                gain_stars(s, magic, depth + 1);
                if (!s.done && depth < 12) draw_cards(s, 1, false, depth + 1);
                if (!s.done) apply_power_ex(s, s.player.powers, PowerId::DRAW_CARDS_NEXT_TURN_POWER, 1, true, false, depth);
                break;
            }
            case CardId::GUARDS: {
                if (!s.done && s.player.hand.count > 0) {
                    if (is_auto_play) {
                        // Optional 0..N transform: when auto-played, transform any Status/Curse cards safely.
                        for (uint8_t i = 0; i < s.player.hand.count && i < MAX_HAND && !s.done; ++i) {
                            CardType ht = get_effective_card_type(s.player.hand.cards[i], get_card_meta(s.player.hand.cards[i].id));
                            if (ht == CT_STATUS || ht == CT_CURSE) {
                                CardInstance ms = make_generated_card(s, CardId::MINION_SACRIFICE, /*free_this_turn=*/false, /*trigger_gen_hook=*/false);
                                if (upg) upgrade_card_in_place(ms);
                                s.player.hand.cards[i] = ms;
                                on_card_generated_by_player(s, depth + 1);
                            }
                        }
                    } else {
                        s.choice = ChoiceState{};
                        s.choice.mode = CHOICE_GUARDS;
                        s.choice.pending_str = upg ? 1 : 0;
                        s.choice.pending_exhaust = should_exhaust ? 1 : 0;
                        s.choice.pending_rupture_str = rupture_deferred;
                        s.choice.pending_card = c;
                        const uint8_t lim = std::min<uint8_t>(s.player.hand.count, MAX_HAND);
                        for (uint8_t k = 0; k < lim; ++k) s.choice.candidates[k] = k;
                        s.choice.candidates[lim] = 0xFF; // Done sentinel (0..all cards!)
                        s.choice.num_candidates = static_cast<uint8_t>(lim + 1);
                        entered_choice = true;
                    }
                }
                break;
            }
            case CardId::HIDDEN_CACHE: {
                gain_stars(s, 1, depth + 1);
                if (!s.done) apply_power_ex(s, s.player.powers, PowerId::STAR_NEXT_TURN_POWER, magic, true, false, depth);
                break;
            }
            case CardId::KNOW_THY_PLACE: {
                if (!target_ti_died && !fizzle_target && ti >= 0 && ti < s.num_enemies && s.enemies[ti].alive) {
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::WEAK_POWER, magic, true, false, depth);
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::VULNERABLE_POWER, magic, true, false, depth);
                }
                break;
            }
            case CardId::MANIFEST_AUTHORITY: {
                do_card_block(base_blk);
                if (!s.done) {
                    CardId mpool[kNumColorlessGeneratable + 12];
                    const int mn = fill_colorless_generatable_pool(s, mpool);
                    CardId cid = mpool[s.combat_rng.next_int(mn)];
                    CardInstance gc = make_generated_card(s, cid, /*free_this_turn=*/false, /*trigger_gen_hook=*/false);
                    if (upg) upgrade_card_in_place(gc);
                    if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(gc);
                    else if (s.player.discard.count < MAX_PILE) s.player.discard.push_back(gc);
                    on_card_generated_by_player(s, depth + 1);
                }
                break;
            }
            case CardId::MONOLOGUE:
                apply_power_ex(s, s.player.powers, PowerId::MONOLOGUE_POWER, 1, true, false, depth);
                break;
            case CardId::PATTER: {
                do_card_block(base_blk);
                if (!s.done) apply_power_ex(s, s.player.powers, PowerId::VIGOR_POWER, magic, true, false, depth);
                break;
            }
            case CardId::PROPHESIZE:
                if (depth < 12) draw_cards(s, magic, false, depth + 1);
                break;
            case CardId::QUASAR: {
                CardId q_ids[3] = {CardId::NONE, CardId::NONE, CardId::NONE};
                CardId qpool[kNumColorlessGeneratable + 12];
                const int qn = fill_colorless_generatable_pool(s, qpool);
                pick_3_distinct_discover_cards(s, qpool, qn, q_ids);
                if (is_auto_play) {
                    if (q_ids[0] != CardId::NONE) {
                        CardInstance gc = make_generated_card(s, q_ids[0], /*free_this_turn=*/false, /*trigger_gen_hook=*/false);
                        if (upg) upgrade_card_in_place(gc);
                        if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(gc);
                        else if (s.player.discard.count < MAX_PILE) s.player.discard.push_back(gc);
                        on_card_generated_by_player(s, depth + 1);
                    }
                } else {
                    s.choice = ChoiceState{};
                    s.choice.mode = CHOICE_DISCOVER_CARD;
                    s.choice.pending_draw = 2; // 2 = Quasar: normal cost, skippable (candidates[3]=0xFF)!
                    s.choice.pending_exhaust = static_cast<uint8_t>((upg ? 1u : 0u) | (should_exhaust ? 2u : 0u));
                    s.choice.pending_rupture_str = rupture_deferred;
                    s.choice.pending_card = c;
                    for (int k = 0; k < 3; ++k) s.choice.discover_ids[k] = q_ids[k];
                    s.choice.num_candidates = 4;
                    for (uint8_t k = 0; k < 3; ++k) s.choice.candidates[k] = k;
                    s.choice.candidates[3] = 0xFF; // Skip option (canSkip: true!)
                    entered_choice = true;
                }
                break;
            }
            case CardId::REFINE_BLADE: {
                forge_sovereign_blade(s, magic, depth + 1);
                if (!s.done) apply_power_ex(s, s.player.powers, PowerId::ENERGY_NEXT_TURN_POWER, 1, true, false, depth);
                break;
            }
            case CardId::REFLECT: {
                do_card_block(base_blk);
                if (!s.done) apply_power_ex(s, s.player.powers, PowerId::REFLECT_POWER, magic, true, false, depth);
                break;
            }
            case CardId::RESONANCE: {
                apply_power_ex(s, s.player.powers, PowerId::STRENGTH_POWER, magic, true, false, depth);
                for (int i = 0; i < s.num_enemies && !s.done; ++i) {
                    if (s.enemies[i].alive && !(s.enemies[i].flags & EF_REVIVING)) {
                        // Exact sts2.dll Resonance.cs: ALWAYS -1 Strength to all enemies (even when upgraded!)
                        apply_power_ex(s, s.enemies[i].powers, PowerId::STRENGTH_POWER, -1, true, false, depth);
                    }
                }
                break;
            }
            case CardId::SPOILS_OF_BATTLE: {
                forge_sovereign_blade(s, magic, depth + 1);
                if (!s.done && depth < 12) draw_cards(s, 2, false, depth + 1);
                break;
            }
            case CardId::SUMMON_FORTH: {
                auto pull_blades = [&](auto& pile, bool is_discard_pile) {
                    int pi = 0;
                    while (pi < pile.count) {
                        if (pile.cards[pi].id == CardId::SOVEREIGN_BLADE) {
                            if (s.player.hand.count < MAX_HAND) {
                                s.player.hand.push_back(pile.remove_at(pi));
                            } else if (!is_discard_pile) {
                                CardInstance mv = pile.remove_at(pi);
                                if (s.player.discard.count < MAX_PILE) s.player.discard.push_back(mv);
                            } else {
                                ++pi;
                            }
                        } else {
                            ++pi;
                        }
                    }
                };
                pull_blades(s.player.draw, false);
                pull_blades(s.player.discard, true);
                pull_blades(s.player.exhaust, false);
                if (!s.done) forge_sovereign_blade(s, magic, depth + 1);
                break;
            }
            case CardId::TERRAFORMING:
                apply_power_ex(s, s.player.powers, PowerId::VIGOR_POWER, magic, true, false, depth);
                break;
            case CardId::THE_SMITH:
                forge_sovereign_blade(s, magic, depth + 1);
                break;
            // Regent Powers
            case CardId::ARSENAL:
                apply_power_ex(s, s.player.powers, PowerId::ARSENAL_POWER, magic, true, false, depth);
                break;
            case CardId::BLACK_HOLE:
                apply_power_ex(s, s.player.powers, PowerId::BLACK_HOLE_POWER, magic, true, false, depth);
                break;
            case CardId::CHILD_OF_THE_STARS:
                apply_power_ex(s, s.player.powers, PowerId::CHILD_OF_THE_STARS_POWER, magic, true, false, depth);
                break;
            case CardId::FURNACE:
                apply_power_ex(s, s.player.powers, PowerId::FURNACE_POWER, magic, true, false, depth);
                break;
            case CardId::GENESIS:
                apply_power_ex(s, s.player.powers, PowerId::GENESIS_POWER, magic, true, false, depth);
                break;
            case CardId::MONARCHS_GAZE:
                apply_power_ex(s, s.player.powers, PowerId::MONARCHS_GAZE_POWER, magic, true, false, depth);
                break;
            case CardId::NEUTRON_AEGIS:
                apply_power_ex(s, s.player.powers, PowerId::PLATING_POWER, magic, true, false, depth);
                break;
            case CardId::ORBIT:
                apply_power_ex(s, s.player.powers, PowerId::ORBIT_POWER, magic, true, false, depth);
                break;
            case CardId::PALE_BLUE_DOT:
                apply_power_ex(s, s.player.powers, PowerId::PALE_BLUE_DOT_POWER, magic, true, false, depth);
                break;
            case CardId::PARRY:
                apply_power_ex(s, s.player.powers, PowerId::PARRY_POWER, magic, true, false, depth);
                break;
            case CardId::PILLAR_OF_CREATION:
                apply_power_ex(s, s.player.powers, PowerId::PILLAR_OF_CREATION_POWER, magic, true, false, depth);
                break;
            case CardId::ROYALTIES:
                apply_power_ex(s, s.player.powers, PowerId::ROYALTIES_POWER, magic, true, false, depth);
                break;
            case CardId::SEEKING_EDGE: {
                apply_power_ex(s, s.player.powers, PowerId::SEEKING_EDGE_POWER, 1, true, false, depth);
                if (!s.done) forge_sovereign_blade(s, magic, depth + 1);
                break;
            }
            case CardId::SPECTRUM_SHIFT:
                apply_power_ex(s, s.player.powers, PowerId::SPECTRUM_SHIFT_POWER, magic, true, false, depth);
                break;
            case CardId::SWORD_SAGE:
                apply_power_ex(s, s.player.powers, PowerId::SWORD_SAGE_POWER, magic, true, false, depth);
                break;
            case CardId::TYRANNY:
                apply_power_ex(s, s.player.powers, PowerId::TYRANNY_POWER, magic, true, false, depth);
                break;
            case CardId::VOID_FORM: {
                apply_power_ex(s, s.player.powers, PowerId::VOID_FORM_POWER, magic, true, false, depth);
                // Exact sts2.dll VoidForm.cs: PlayerCmd.EndTurn sets deferred end-of-turn after all replays & card destination!
                s.end_turn_flags |= 2u;
                break;
            }

            // ================================================================
            // DEFECT CARDS (STS2 v0.114.0 — 86 SP + 1 Token FUEL; BIASED_COGNITION & QUADCAST above)
            // ================================================================
            // Defect Basic & Token
            case CardId::STRIKE_DEFECT:
                do_single_atk(ti, base_dmg);
                break;
            case CardId::DEFEND_DEFECT:
                do_card_block(base_blk);
                break;
            case CardId::ZAP:
                channel_orb(s, ORB_LIGHTNING);
                break;
            case CardId::DUALCAST: {
                if (s.player.orb_count > 0) {
                    evoke_orb_at(s, 0, /*dequeue=*/false);
                    if (!s.done && s.player.orb_count > 0) evoke_orb_at(s, 0, /*dequeue=*/true);
                }
                break;
            }
            case CardId::FUEL:
                s.player.energy = static_cast<int8_t>(std::min<int32_t>(99, static_cast<int32_t>(s.player.energy) + magic));
                break;

            // Defect Attacks (28 draftable)
            case CardId::ADAPTIVE_STRIKE: {
                do_single_atk(ti, base_dmg);
                if (!check_combat_end(s)) {
                    CardInstance cl = c;
                    cl.sort_key = s.next_sort_key++;
                    cl.deck_slot = 0xFF;
                    cl.cost_override = 0;
                    cl.cost_delta_combat = 0;
                    cl.cost_delta_until_played = 0;
                    cl.cost_delta_turn = 0;
                    cl.flags &= static_cast<uint8_t>(~(CF_FREE_TURN | CF_FREE_COMBAT | CF_BOUND));
                    cl.star_free_flags = 0;
                    cl.afflictions &= static_cast<uint8_t>(~(AFF_BOUND | AFF_ENTANGLED | AFF_SMOG | AFF_RINGING));
                    cl.enchant_flags &= static_cast<uint8_t>(~(CEF_SLY_TURN | CEF_PLAYED_TURN));
                    if (s.player.discard.count < MAX_PILE) s.player.discard.push_back(cl);
                    on_card_generated_by_player(s, depth + 1);
                }
                break;
            }
            case CardId::ALL_FOR_ONE: {
                do_single_atk(ti, base_dmg);
                if (!check_combat_end(s)) {
                    int di = 0;
                    while (di < s.player.discard.count && s.player.hand.count < MAX_HAND) {
                        const CardInstance& dc = s.player.discard.cards[di];
                        const CardMeta dm = get_card_meta(dc.id);
                        const CardType dt = get_effective_card_type(dc, dm);
                        if (!(dm.meta_flags & CMF_XCOST) &&
                            (dt == CT_ATTACK || dt == CT_SKILL || dt == CT_POWER) &&
                            get_card_cost_in_combat(s, dc, /*apply_hand_overrides=*/false) == 0) {
                            s.player.hand.push_back(s.player.discard.remove_at(di));
                        } else {
                            ++di;
                        }
                    }
                }
                break;
            }
            case CardId::BALL_LIGHTNING: {
                do_single_atk(ti, base_dmg);
                if (!s.done) channel_orb(s, ORB_LIGHTNING);
                break;
            }
            case CardId::BARRAGE: {
                if (!fizzle_target) did_attack_hit = true;
                int hits = static_cast<int>(s.player.orb_count);
                if (hits > 0) {
                    const int eff_h = ts_hits(hits);
                    for (int h = 0; h < eff_h && !s.done; ++h) do_single_atk(ti, base_dmg);
                }
                break;
            }
            case CardId::BEAM_CELL: {
                do_single_atk(ti, base_dmg);
                if (!fizzle_target && !s.done && !target_ti_died && s.enemies[ti].alive) {
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::VULNERABLE_POWER, magic, true, false, depth);
                }
                break;
            }
            case CardId::CLAW: {
                do_single_atk(ti, static_cast<int32_t>(base_dmg) + static_cast<int32_t>(c.misc));
                auto buff_claw = [&](CardInstance& cc) {
                    if (cc.id == CardId::CLAW) {
                        cc.misc = static_cast<int16_t>(std::min<int32_t>(9999, static_cast<int32_t>(cc.misc) + magic));
                    }
                };
                buff_claw(c);
                for (int i = 0; i < s.player.hand.count; ++i) buff_claw(s.player.hand.cards[i]);
                for (int i = 0; i < s.player.draw.count; ++i) buff_claw(s.player.draw.cards[i]);
                for (int i = 0; i < s.player.discard.count; ++i) buff_claw(s.player.discard.cards[i]);
                for (int i = 0; i < s.player.exhaust.count; ++i) buff_claw(s.player.exhaust.cards[i]);
                break;
            }
            case CardId::COLD_SNAP: {
                do_single_atk(ti, base_dmg);
                if (!s.done) channel_orb(s, ORB_FROST);
                break;
            }
            case CardId::COMPILE_DRIVER: {
                do_single_atk(ti, base_dmg);
                if (!s.done && depth < 12) {
                    int32_t dist = count_distinct_orb_types(s.player);
                    if (dist > 0) draw_cards(s, dist, false, depth + 1);
                }
                break;
            }
            case CardId::FLAK_CANNON: {
                auto is_true_status = [](const CardInstance& sc) noexcept -> bool {
                    if (sc.id == CardId::DOWSING || sc.id == CardId::SPOILS_MAP ||
                        sc.id == CardId::BYRDONIS_EGG || sc.id == CardId::LANTERN_KEY) return false;
                    return get_effective_card_type(sc, get_card_meta(sc.id)) == CT_STATUS;
                };
                uint16_t status_keys[MAX_PILE];
                int n_exh = 0;
                auto collect_keys = [&](const auto& pile) {
                    for (int i = 0; i < pile.count && n_exh < MAX_PILE; ++i) {
                        if (is_true_status(pile.cards[i])) status_keys[n_exh++] = pile.cards[i].sort_key;
                    }
                };
                collect_keys(s.player.hand);
                collect_keys(s.player.draw);
                collect_keys(s.player.discard);
                auto remove_by_key = [&](auto& pile, uint16_t key, CardInstance& out_c) noexcept -> bool {
                    for (int i = 0; i < pile.count; ++i) {
                        if (pile.cards[i].sort_key == key) { out_c = pile.remove_at(i); return true; }
                    }
                    return false;
                };
                for (int k = 0; k < n_exh && !s.done; ++k) {
                    CardInstance sc{};
                    if (remove_by_key(s.player.hand, status_keys[k], sc) ||
                        remove_by_key(s.player.draw, status_keys[k], sc) ||
                        remove_by_key(s.player.discard, status_keys[k], sc)) {
                        exhaust_card(s, sc, false, depth + 1);
                    }
                }
                if (!check_combat_end(s)) {
                    did_attack_hit = true;
                    if (n_exh > 0) {
                        const int eff_h = ts_hits(n_exh);
                        for (int h = 0; h < eff_h && !s.done; ++h) {
                            int rt = pick_random_hittable_enemy(s);
                            if (rt < 0) break;
                            do_single_atk(rt, base_dmg);
                        }
                    }
                }
                break;
            }
            case CardId::FOCUSED_STRIKE: {
                do_single_atk(ti, base_dmg);
                if (!s.done) apply_power_ex(s, s.player.powers, PowerId::FOCUSED_STRIKE_POWER, magic, true, false, depth);
                break;
            }
            case CardId::FTL: {
                do_single_atk(ti, base_dmg);
                if (!s.done && depth < 12 && static_cast<int>(cards_before_play) < static_cast<int>(magic)) {
                    draw_cards(s, 1, false, depth + 1);
                }
                break;
            }
            case CardId::GO_FOR_THE_EYES: {
                do_single_atk(ti, base_dmg);
                if (!fizzle_target && !s.done && !target_ti_died && ti >= 0 && ti < s.num_enemies &&
                    s.enemies[ti].alive && is_attack_intent(s.enemies[ti].intent_type)) {
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::WEAK_POWER, magic, true, false, depth);
                }
                break;
            }
            case CardId::GUNK_UP: {
                const int eff_h = ts_hits(magic);
                for (int h = 0; h < eff_h && !s.done; ++h) do_single_atk(ti, base_dmg);
                if (!s.done) {
                    if (s.player.discard.count < MAX_PILE) s.player.discard.push_back(make_status_card(s, CardId::SLIMED));
                    on_card_generated_by_player(s, depth + 1, /*is_status=*/true);
                }
                break;
            }
            case CardId::HELIX_DRILL: {
                if (!fizzle_target) did_attack_hit = true;
                const int hits = std::max(0, static_cast<int>(s.player.energy_spent_turn) - ((!is_auto_play) ? std::max(0, eff_paid) : 0));
                if (hits > 0) {
                    const int eff_h = ts_hits(hits);
                    for (int h = 0; h < eff_h && !s.done; ++h) do_single_atk(ti, base_dmg);
                }
                break;
            }
            case CardId::HYPERBEAM: {
                do_aoe_atk(base_dmg, 1);
                if (!s.done) {
                    apply_power_ex(s, s.player.powers, PowerId::HYPERBEAM_FOCUS_DOWN_POWER, magic, true, false, depth);
                }
                break;
            }
            case CardId::ICE_LANCE: {
                do_single_atk(ti, base_dmg);
                for (int k = 0; k < magic && !s.done; ++k) channel_orb(s, ORB_FROST);
                break;
            }
            case CardId::METEOR_STRIKE: {
                do_single_atk(ti, base_dmg);
                for (int k = 0; k < magic && !s.done; ++k) channel_orb(s, ORB_PLASMA);
                break;
            }
            case CardId::MOMENTUM_STRIKE: {
                do_single_atk(ti, base_dmg);
                c.cost_override = 0;
                c.cost_delta_combat = 0;
                c.cost_delta_until_played = 0;
                c.cost_delta_turn = 0;
                break;
            }
            case CardId::NULL_ID: {
                do_single_atk(ti, base_dmg);
                if (!fizzle_target && !s.done && !target_ti_died && s.enemies[ti].alive) {
                    apply_power_ex(s, s.enemies[ti].powers, PowerId::WEAK_POWER, magic, true, false, depth);
                }
                if (!s.done) channel_orb(s, ORB_DARK);
                break;
            }
            case CardId::REFRACT: {
                const int eff_h = ts_hits(magic);
                for (int h = 0; h < eff_h && !s.done; ++h) do_single_atk(ti, base_dmg);
                for (int k = 0; k < magic && !s.done; ++k) channel_orb(s, ORB_GLASS);
                break;
            }
            case CardId::ROCKET_PUNCH: {
                do_single_atk(ti, base_dmg);
                if (!s.done && depth < 12) draw_cards(s, magic, false, depth + 1);
                break;
            }
            case CardId::SCRAPE: {
                do_single_atk(ti, base_dmg);
                if (!s.done && depth < 12 && s.player.powers.get(PowerId::NO_DRAW_POWER) == 0 &&
                    !((s.player.relic_mask2 & RF2_FIDDLE) && s.player.is_player_turn)) {
                    uint16_t drawn_keys[MAX_HAND];
                    int n_drawn = 0;
                    for (int k = 0; k < magic && !s.done && s.player.hand.count < MAX_HAND; ++k) {
                        uint8_t h_before = s.player.hand.count;
                        CardType dt = draw_single_card_core(s, depth + 1, false);
                        if (dt == CT_NONE) break;
                        if (s.player.hand.count > h_before && n_drawn < MAX_HAND) {
                            // Record sort_key of the drawn card (at index h_before before any Pagestorm/Iteration extra draws!)
                            drawn_keys[n_drawn++] = s.player.hand.cards[h_before].sort_key;
                        }
                        if (check_combat_end(s)) break;
                    }
                    if (!s.done && n_drawn > 0) {
                        CardInstance to_disc[MAX_HAND];
                        int n_disc = 0;
                        for (int k = 0; k < n_drawn; ++k) {
                            for (int hi = 0; hi < s.player.hand.count; ++hi) {
                                if (s.player.hand.cards[hi].sort_key == drawn_keys[k]) {
                                    const CardInstance& hc = s.player.hand.cards[hi];
                                    const CardMeta hm = get_card_meta(hc.id);
                                    const CardType ht = get_effective_card_type(hc, hm);
                                    if (!is_card_playable_type(hc.id, ht) || (hm.meta_flags & CMF_XCOST) || get_card_cost_in_combat(s, hc) != 0) {
                                        to_disc[n_disc++] = s.player.hand.remove_at(hi);
                                    }
                                    break;
                                }
                            }
                        }
                        if (n_disc > 0) discard_cards_batch(s, to_disc, n_disc, 0, depth + 1, /*from_hand=*/true);
                    }
                }
                break;
            }
            case CardId::SHATTER: {
                do_aoe_atk(base_dmg, 1);
                if (!s.done) {
                    const int n_orbs = static_cast<int>(s.player.orb_count);
                    for (int k = 0; k < n_orbs && !s.done && s.player.orb_count > 0; ++k) {
                        evoke_orb_at(s, 0, /*dequeue=*/false);
                        if (!s.done && s.player.orb_count > 0) evoke_orb_at(s, 0, /*dequeue=*/true);
                    }
                }
                break;
            }
            case CardId::SUNDER: {
                bool killed = false;
                do_single_atk(ti, base_dmg, nullptr, &killed);
                if (killed && !s.done) {
                    s.player.energy = static_cast<int8_t>(std::min<int32_t>(99, static_cast<int32_t>(s.player.energy) + magic));
                }
                break;
            }
            case CardId::SWEEPING_BEAM: {
                do_aoe_atk(base_dmg, 1);
                if (!s.done && depth < 12) draw_cards(s, magic, false, depth + 1);
                break;
            }
            case CardId::SYNTHESIS: {
                do_single_atk(ti, base_dmg);
                if (!s.done) apply_power_ex(s, s.player.powers, PowerId::FREE_POWER_POWER, magic, true, false, depth);
                break;
            }
            case CardId::TESLA_COIL: {
                do_single_atk(ti, base_dmg);
                if (!fizzle_target && !s.done) {
                    const int n_o = static_cast<int>(s.player.orb_count);
                    for (int oi = 0; oi < n_o && oi < s.player.orb_count && !s.done; ++oi) {
                        if (s.player.orbs[oi].type == ORB_LIGHTNING) {
                            for (int t = 0; t < magic && !s.done; ++t) {
                                trigger_orb_passive(s, oi, ti, /*affected_by_hooks=*/false);
                            }
                        }
                    }
                }
                break;
            }
            case CardId::UPROAR: {
                const int eff_h = ts_hits(magic);
                for (int h = 0; h < eff_h && !s.done; ++h) do_single_atk(ti, base_dmg);
                if (!check_combat_end(s) && depth < 9 && s.player.draw.count > 0) {
                    int play_idx[MAX_PILE], any_idx[MAX_PILE];
                    int n_play = 0, n_any = 0;
                    for (int i = 0; i < s.player.draw.count; ++i) {
                        const CardInstance& dc = s.player.draw.cards[i];
                        const CardMeta dm = get_card_meta(dc.id);
                        const CardType dt = get_effective_card_type(dc, dm);
                        if (dt == CT_ATTACK) {
                            any_idx[n_any++] = i;
                            if (is_card_playable_type(dc.id, dt)) play_idx[n_play++] = i;
                        }
                    }
                    const int* arr = (n_play > 0) ? play_idx : any_idx;
                    const int cnt = (n_play > 0) ? n_play : n_any;
                    if (cnt > 0) {
                        int pick = arr[s.card_select_rng.next_int(cnt)];
                        CardInstance uc = s.player.draw.remove_at(pick);
                        CardMeta um = get_card_meta(uc.id);
                        um.type = get_effective_card_type(uc, um);
                        um.target = get_combat_card_target(s, uc, um);
                        int rt = (um.target == TT_ANY_ENEMY) ? pick_random_hittable_enemy(s) : 0;
                        if (um.target == TT_ANY_ENEMY && rt < 0) {
                            s.player.discard.push_back(uc);
                        } else {
                            execute_card_play(s, uc, rt, /*is_auto_play=*/true, /*force_exhaust=*/false, calc_auto_play_x(s, uc), depth + 1, -1);
                        }
                    }
                }
                break;
            }

            // Defect Skills (33 draftable)
            case CardId::BOOST_AWAY: {
                do_card_block(base_blk);
                if (!s.done) {
                    if (s.player.discard.count < MAX_PILE) s.player.discard.push_back(make_status_card(s, CardId::DAZED));
                    on_card_generated_by_player(s, depth + 1, /*is_status=*/true);
                }
                break;
            }
            case CardId::BOOT_SEQUENCE:
                do_card_block(base_blk);
                break;
            case CardId::CHAOS: {
                for (int k = 0; k < magic && !s.done; ++k) channel_orb(s, roll_random_orb_type(s));
                break;
            }
            case CardId::CHARGE_BATTERY: {
                do_card_block(base_blk);
                if (!s.done) apply_power_ex(s, s.player.powers, PowerId::ENERGY_NEXT_TURN_POWER, magic, true, false, depth);
                break;
            }
            case CardId::CHILL: {
                int n_hit = 0;
                for (int i = 0; i < s.num_enemies; ++i) {
                    if (s.enemies[i].alive && !(s.enemies[i].flags & EF_REVIVING)) n_hit++;
                }
                for (int k = 0; k < n_hit && !s.done; ++k) channel_orb(s, ORB_FROST);
                break;
            }
            case CardId::COMPACT: {
                do_card_block(base_blk);
                if (!s.done) {
                    for (int i = 0; i < s.player.hand.count && !s.done; ++i) {
                        const CardInstance& hc = s.player.hand.cards[i];
                        if (hc.id == CardId::DOWSING || hc.id == CardId::SPOILS_MAP ||
                            hc.id == CardId::BYRDONIS_EGG || hc.id == CardId::LANTERN_KEY) continue;
                        if (get_effective_card_type(hc, get_card_meta(hc.id)) == CT_STATUS) {
                            CardInstance fl = make_generated_card(s, CardId::FUEL, /*free_this_turn=*/false, /*trigger_gen_hook=*/false);
                            if (upg) upgrade_card_in_place(fl);
                            s.player.hand.cards[i] = fl;
                            on_card_generated_by_player(s, depth + 1, /*is_status=*/false);
                        }
                    }
                }
                break;
            }
            case CardId::COOLHEADED: {
                channel_orb(s, ORB_FROST);
                if (!s.done && depth < 12) draw_cards(s, magic, false, depth + 1);
                break;
            }
            case CardId::DARKNESS: {
                channel_orb(s, ORB_DARK);
                if (!s.done) {
                    const int n_o = static_cast<int>(s.player.orb_count);
                    for (int oi = 0; oi < n_o && oi < s.player.orb_count && !s.done; ++oi) {
                        if (s.player.orbs[oi].type == ORB_DARK) {
                            for (int t = 0; t < magic && !s.done; ++t) {
                                trigger_orb_passive(s, oi, -1, /*affected_by_hooks=*/false);
                            }
                        }
                    }
                }
                break;
            }
            case CardId::DOUBLE_ENERGY:
                s.player.energy = static_cast<int8_t>(std::min<int32_t>(99, static_cast<int32_t>(s.player.energy) * 2));
                break;
            case CardId::FIGHT_THROUGH: {
                do_card_block(base_blk);
                for (int k = 0; k < magic && !s.done; ++k) {
                    if (s.player.discard.count < MAX_PILE) s.player.discard.push_back(make_status_card(s, CardId::WOUND));
                    on_card_generated_by_player(s, depth + 1, /*is_status=*/true);
                }
                break;
            }
            case CardId::FUSION:
                channel_orb(s, ORB_PLASMA);
                break;
            case CardId::GENETIC_ALGORITHM: {
                do_card_block(static_cast<int32_t>(base_blk) + static_cast<int32_t>(c.misc));
                c.misc = static_cast<int16_t>(std::min<int32_t>(9999, static_cast<int32_t>(c.misc) + magic));
                break;
            }
            case CardId::GLACIER: {
                do_card_block(base_blk);
                for (int k = 0; k < magic && !s.done; ++k) channel_orb(s, ORB_FROST);
                break;
            }
            case CardId::GLASSWORK: {
                do_card_block(base_blk);
                if (!s.done) channel_orb(s, ORB_GLASS);
                break;
            }
            case CardId::HOLOGRAM: {
                do_card_block(base_blk);
                if (!s.done && s.player.discard.count > 0 && s.player.hand.count < MAX_HAND) {
                    if (is_auto_play) {
                        int pick = s.card_select_rng.next_int(s.player.discard.count);
                        s.player.hand.push_back(s.player.discard.remove_at(pick));
                    } else if (s.player.discard.count == 1) {
                        s.player.hand.push_back(s.player.discard.remove_at(0));
                    } else {
                        s.choice = ChoiceState{};
                        s.choice.mode = CHOICE_HOLOGRAM;
                        s.choice.pending_card = c;
                        s.choice.pending_exhaust = should_exhaust ? 1 : 0;
                        s.choice.pending_rupture_str = rupture_deferred;
                        const uint8_t lim = std::min<uint8_t>(s.player.discard.count, MAX_CHOICE_CANDS);
                        for (uint8_t k = 0; k < lim; ++k) s.choice.candidates[k] = k;
                        s.choice.num_candidates = lim;
                        entered_choice = true;
                    }
                }
                break;
            }
            case CardId::HOTFIX:
                apply_power_ex(s, s.player.powers, PowerId::HOTFIX_POWER, magic, true, false, depth);
                break;
            case CardId::LEAP:
                do_card_block(base_blk);
                break;
            case CardId::LIGHTNING_ROD: {
                do_card_block(base_blk);
                if (!s.done) apply_power_ex(s, s.player.powers, PowerId::LIGHTNING_ROD_POWER, magic, true, false, depth);
                break;
            }
            case CardId::MODDED: {
                add_orb_slots(s, 1);
                if (!s.done && depth < 12) draw_cards(s, magic, false, depth + 1);
                if (c.cost_delta_combat < 30) c.cost_delta_combat = static_cast<int8_t>(c.cost_delta_combat + 1);
                break;
            }
            case CardId::MULTI_CAST: {
                int n_ev = x_energy + (upg ? 1 : 0);
                if (n_ev > 0 && s.player.orb_count > 0) {
                    for (int q = 0; q < n_ev && !s.done && s.player.orb_count > 0; ++q) {
                        evoke_orb_at(s, 0, /*dequeue=*/(q == n_ev - 1));
                    }
                }
                break;
            }
            case CardId::OVERCLOCK: {
                if (depth < 12) draw_cards(s, magic, false, depth + 1);
                if (!s.done) {
                    if (s.player.discard.count < MAX_PILE) s.player.discard.push_back(make_status_card(s, CardId::BURN));
                    on_card_generated_by_player(s, depth + 1, /*is_status=*/true);
                }
                break;
            }
            case CardId::RAINBOW: {
                channel_orb(s, ORB_LIGHTNING);
                if (!s.done) channel_orb(s, ORB_FROST);
                if (!s.done) channel_orb(s, ORB_DARK);
                break;
            }
            case CardId::REBOOT: {
                while (s.player.hand.count > 0 && s.player.discard.count < MAX_PILE) {
                    s.player.discard.push_back(s.player.hand.remove_at(0));
                }
                while (s.player.draw.count > 0 && s.player.discard.count < MAX_PILE) {
                    s.player.discard.push_back(s.player.draw.remove_at(0));
                }
                shuffle_discard_into_draw(s, /*force_empty_shuffle=*/true);
                if (!s.done && depth < 12) draw_cards(s, magic, false, depth + 1);
                break;
            }
            case CardId::SCAVENGE: {
                if (s.player.hand.count == 0) {
                    apply_power_ex(s, s.player.powers, PowerId::ENERGY_NEXT_TURN_POWER, magic, true, false, depth);
                } else if (is_auto_play) {
                    int pick = s.card_select_rng.next_int(s.player.hand.count);
                    CardInstance ec = s.player.hand.remove_at(pick);
                    exhaust_card(s, ec, false, depth + 1);
                    if (!s.done) apply_power_ex(s, s.player.powers, PowerId::ENERGY_NEXT_TURN_POWER, magic, true, false, depth);
                } else if (s.player.hand.count == 1) {
                    CardInstance ec = s.player.hand.remove_at(0);
                    exhaust_card(s, ec, false, depth + 1);
                    if (!s.done) apply_power_ex(s, s.player.powers, PowerId::ENERGY_NEXT_TURN_POWER, magic, true, false, depth);
                } else {
                    s.choice = ChoiceState{};
                    s.choice.mode = CHOICE_SCAVENGE;
                    s.choice.pending_str = static_cast<uint8_t>(magic);
                    s.choice.pending_card = c;
                    s.choice.pending_exhaust = should_exhaust ? 1 : 0;
                    s.choice.pending_rupture_str = rupture_deferred;
                    const uint8_t lim = std::min<uint8_t>(s.player.hand.count, MAX_HAND);
                    for (uint8_t k = 0; k < lim; ++k) s.choice.candidates[k] = k;
                    s.choice.num_candidates = lim;
                    entered_choice = true;
                }
                break;
            }
            case CardId::SHADOW_SHIELD: {
                do_card_block(base_blk);
                if (!s.done) channel_orb(s, ORB_DARK);
                break;
            }
            case CardId::SIGNAL_BOOST:
                apply_power_ex(s, s.player.powers, PowerId::SIGNAL_BOOST_POWER, magic, true, false, depth);
                break;
            case CardId::SKIM:
                if (depth < 12) draw_cards(s, magic, false, depth + 1);
                break;
            case CardId::SUPERCRITICAL:
                s.player.energy = static_cast<int8_t>(std::min<int32_t>(99, static_cast<int32_t>(s.player.energy) + magic));
                break;
            case CardId::SYNCHRONIZE: {
                int32_t dist = count_distinct_orb_types(s.player);
                if (dist > 0) {
                    apply_power_ex(s, s.player.powers, PowerId::SYNCHRONIZE_POWER, static_cast<int16_t>(magic * dist), true, false, depth);
                }
                break;
            }
            case CardId::TEMPEST: {
                int n_l = x_energy + (upg ? 1 : 0);
                for (int k = 0; k < n_l && !s.done; ++k) channel_orb(s, ORB_LIGHTNING);
                break;
            }
            case CardId::TURBO: {
                s.player.energy = static_cast<int8_t>(std::min<int32_t>(99, static_cast<int32_t>(s.player.energy) + magic));
                if (!s.done) {
                    if (s.player.discard.count < MAX_PILE) s.player.discard.push_back(make_status_card(s, CardId::VOID_ID));
                    on_card_generated_by_player(s, depth + 1, /*is_status=*/true);
                }
                break;
            }
            case CardId::VOLTAIC: {
                const int n_l = static_cast<int>(s.player.lightning_channeled_combat);
                for (int k = 0; k < n_l && !s.done; ++k) channel_orb(s, ORB_LIGHTNING);
                break;
            }
            case CardId::WHITE_NOISE: {
                const CardId* ppool = nullptr;
                int ppool_n = 0;
                char_power_pool(s, ppool, ppool_n);
                CardId pid = ppool[s.combat_rng.next_int(ppool_n)];
                CardInstance pc = make_generated_card(s, pid, /*free_this_turn=*/true, /*trigger_gen_hook=*/false);
                if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(pc);
                else if (s.player.discard.count < MAX_PILE) s.player.discard.push_back(pc);
                on_card_generated_by_player(s, depth + 1);
                break;
            }

            // Defect Powers (19 draftable; BIASED_COGNITION above)
            case CardId::BUFFER:
                apply_power_ex(s, s.player.powers, PowerId::BUFFER_POWER, magic, true, false, depth);
                break;
            case CardId::BULK_UP: {
                remove_orb_slots(s, 1);
                apply_power_ex(s, s.player.powers, PowerId::STRENGTH_POWER, magic, true, false, depth);
                apply_power_ex(s, s.player.powers, PowerId::DEXTERITY_POWER, magic, true, false, depth);
                break;
            }
            case CardId::CAPACITOR:
                add_orb_slots(s, magic);
                break;
            case CardId::CONSUMING_SHADOW: {
                for (int k = 0; k < magic && !s.done; ++k) channel_orb(s, ORB_DARK);
                if (!s.done) apply_power_ex(s, s.player.powers, PowerId::CONSUMING_SHADOW_POWER, 1, true, false, depth);
                break;
            }
            case CardId::COOLANT:
                apply_power_ex(s, s.player.powers, PowerId::COOLANT_POWER, magic, true, false, depth);
                break;
            case CardId::CREATIVE_AI:
                apply_power_ex(s, s.player.powers, PowerId::CREATIVE_AI_POWER, magic, true, false, depth);
                break;
            case CardId::DEFRAGMENT:
                apply_power_ex(s, s.player.powers, PowerId::FOCUS_POWER, magic, true, false, depth);
                break;
            case CardId::ECHO_FORM:
                apply_power_ex(s, s.player.powers, PowerId::ECHO_FORM_POWER, magic, true, false, depth);
                break;
            case CardId::FERAL:
                apply_power_ex(s, s.player.powers, PowerId::FERAL_POWER, magic, true, false, depth);
                break;
            case CardId::HAILSTORM:
                apply_power_ex(s, s.player.powers, PowerId::HAILSTORM_POWER, magic, true, false, depth);
                break;
            case CardId::ITERATION:
                apply_power_ex(s, s.player.powers, PowerId::ITERATION_POWER, magic, true, false, depth);
                break;
            case CardId::LOOP:
                apply_power_ex(s, s.player.powers, PowerId::LOOP_POWER, magic, true, false, depth);
                break;
            case CardId::MACHINE_LEARNING:
                apply_power_ex(s, s.player.powers, PowerId::MACHINE_LEARNING_POWER, magic, true, false, depth);
                break;
            case CardId::SMOKESTACK:
                apply_power_ex(s, s.player.powers, PowerId::SMOKESTACK_POWER, magic, true, false, depth);
                break;
            case CardId::SPINNER: {
                if (upg) {
                    channel_orb(s, ORB_GLASS);
                    if (check_combat_end(s)) break;
                }
                apply_power_ex(s, s.player.powers, PowerId::SPINNER_POWER, magic, true, false, depth);
                break;
            }
            case CardId::STORM:
                apply_power_ex(s, s.player.powers, PowerId::STORM_POWER, magic, true, false, depth);
                break;
            case CardId::SUBROUTINE:
                apply_power_ex(s, s.player.powers, PowerId::SUBROUTINE_POWER, magic, true, false, depth);
                break;
            case CardId::THUNDER:
                apply_power_ex(s, s.player.powers, PowerId::THUNDER_POWER, magic, true, false, depth);
                break;
            case CardId::TRASH_TO_TREASURE:
                apply_power_ex(s, s.player.powers, PowerId::TRASH_TO_TREASURE_POWER, magic, true, false, depth);
                break;

            // ================================================================
            // ALL 43 STS2 v0.115.0 MultiplayerOnly Cards (Exact CIL Semantics!)
            // ================================================================
            // --- Colorless MP (12) ---
            case CardId::BEACON_OF_HOPE:
                s.player.powers.set(PowerId::BEACON_OF_HOPE_POWER, 1);
                break;
            case CardId::BELIEVE_IN_YOU:
                if (s.num_players > 1 && !s.ally.is_downed && s.ally.hp > 0) {
                    s.ally.energy = static_cast<int8_t>(std::min<int32_t>(99, static_cast<int32_t>(s.ally.energy) + magic));
                }
                break;
            case CardId::COORDINATE:
                if (s.num_players > 1 && !s.ally.is_downed && s.ally.hp > 0) {
                    const uint8_t saved = s.actor_slot;
                    set_active_player(s, static_cast<uint8_t>(saved ^ 1u));
                    apply_power_ex(s, s.player.powers, PowerId::STRENGTH_POWER, magic, true, false, depth);
                    apply_power_ex(s, s.player.powers, PowerId::COORDINATE_POWER, magic, true, false, depth);
                    set_active_player(s, saved);
                }
                break;
            case CardId::GANG_UP: {
                int32_t ally_hits = 0;
                if (ti >= 0 && ti < s.num_enemies) {
                    // R4 P2-3 (Exact CIL): Dealer != card.Owner.Creature && Side == Ally -> partner hits + any Osty hits!
                    ally_hits = static_cast<int32_t>(s.enemies[ti].atk_hits_taken_by_slot[(s.actor_slot & 1u) ^ 1u]) +
                                static_cast<int32_t>(s.enemies[ti].osty_atk_hits_turn);
                }
                do_single_atk(ti, base_dmg + magic * ally_hits);
                break;
            }
            case CardId::HUDDLE_UP: {
                draw_cards(s, magic, false, depth + 1);
                if (s.num_players > 1 && !s.done && !s.ally.is_downed && s.ally.hp > 0) {
                    const uint8_t saved = s.actor_slot;
                    set_active_player(s, static_cast<uint8_t>(saved ^ 1u));
                    draw_cards(s, magic, false, depth + 1);
                    set_active_player(s, saved);
                }
                break;
            }
            case CardId::INTERCEPT: {
                do_card_block(base_blk);
                if (s.num_players > 1 && !s.done && !s.ally.is_downed && s.ally.hp > 0) {
                    s.ally.powers.set(PowerId::COVERED_POWER, 1);
                    s.player.powers.set(PowerId::INTERCEPT_POWER, 1);
                }
                break;
            }
            case CardId::KNOCKDOWN: {
                do_single_atk(ti, base_dmg);
                if (!fizzle_target && !target_ti_died && !s.done && !s.player.is_downed && s.player.hp > 0 && ti >= 0 && ti < s.num_enemies && s.enemies[ti].alive && !(s.enemies[ti].flags & EF_REVIVING)) {
                    const int16_t before_kd = s.enemies[ti].powers.get(PowerId::KNOCKDOWN_POWER);
                    if (apply_power_ex(s, s.enemies[ti].powers, PowerId::KNOCKDOWN_POWER, magic, true, false, depth)) {
                        const int32_t eff_kd = std::max<int32_t>(1, static_cast<int32_t>(s.enemies[ti].powers.get(PowerId::KNOCKDOWN_POWER) - before_kd));
                        const uint8_t other = static_cast<uint8_t>((s.actor_slot & 1u) ^ 1u);
                        s.enemies[ti].knockdown_by_slot[other] = static_cast<uint8_t>(std::min<int32_t>(64, static_cast<int32_t>(s.enemies[ti].knockdown_by_slot[other]) + eff_kd));
                        sync_enemy_kf_mult(s.enemies[ti]);
                    }
                }
                break;
            }
            case CardId::LIFT: {
                if (s.num_players > 1 && !s.ally.is_downed && s.ally.hp > 0) {
                    if (track_stretch && s.player.stretch_snap_amt > 0) s.player.stretch_gave_bonus = 1;
                    int32_t ab = calc_ally_card_block(s, s.ally, base_blk + calc_enchant_block_add(c), track_stretch);
                    if (ab > 0) {
                        gain_ally_block_2p(s, ab, true);
                        gained_card_block = true;
                    }
                }
                break;
            }
            case CardId::MIMIC: {
                if (s.num_players > 1 && !s.ally.is_downed && s.ally.hp > 0) {
                    do_card_block(static_cast<int32_t>(s.ally.block));
                }
                break;
            }
            case CardId::RALLY: {
                do_card_block(base_blk);
                if (s.num_players > 1 && !s.done && !s.ally.is_downed && s.ally.hp > 0) {
                    int32_t ab = calc_ally_card_block(s, s.ally, base_blk + calc_enchant_block_add(c), track_stretch);
                    if (ab > 0) {
                        gain_ally_block_2p(s, ab, true);
                        gained_card_block = true;
                    }
                }
                break;
            }
            case CardId::TAG_TEAM: {
                do_single_atk(ti, base_dmg);
                if (!fizzle_target && !target_ti_died && !s.done && !s.player.is_downed && s.player.hp > 0 && ti >= 0 && ti < s.num_enemies && s.enemies[ti].alive && !(s.enemies[ti].flags & EF_REVIVING)) {
                    const int16_t before_tt = s.enemies[ti].powers.get(PowerId::TAG_TEAM_POWER);
                    if (apply_power_ex(s, s.enemies[ti].powers, PowerId::TAG_TEAM_POWER, 1, true, false, depth)) {
                        const int32_t delta_tt = std::max<int32_t>(1, static_cast<int32_t>(s.enemies[ti].powers.get(PowerId::TAG_TEAM_POWER) - before_tt));
                        const uint8_t other = static_cast<uint8_t>((s.actor_slot & 1u) ^ 1u);
                        s.enemies[ti].tag_team_extra[other] = static_cast<uint8_t>(std::min<int32_t>(10, static_cast<int32_t>(s.enemies[ti].tag_team_extra[other]) + delta_tt));
                    }
                }
                break;
            }
            case CardId::THE_BALL: {
                do_single_atk(ti, base_dmg + static_cast<int32_t>(c.misc));
                c.misc = static_cast<int16_t>(std::min<int32_t>(9999, static_cast<int32_t>(c.misc) + magic));
                break;
            }
            // --- Ironclad MP (5) ---
            case CardId::BLAZE:
                if (s.num_players > 1 && !s.ally.is_downed && s.ally.hp > 0) {
                    const uint8_t saved = s.actor_slot;
                    set_active_player(s, static_cast<uint8_t>(saved ^ 1u));
                    apply_power_ex(s, s.player.powers, PowerId::STRENGTH_POWER, magic, true, false, depth);
                    set_active_player(s, saved);
                }
                break;
            case CardId::DEMONIC_SHIELD: {
                deal_damage_to_player(s, 1, /*unblockable=*/true, /*is_powered_attack=*/false, nullptr, &rupture_deferred);
                if (!s.done && !s.player.is_downed && s.player.hp > 0 && s.num_players > 1 && !s.ally.is_downed && s.ally.hp > 0) {
                    if (track_stretch && s.player.stretch_snap_amt > 0) s.player.stretch_gave_bonus = 1;
                    int32_t ab = calc_ally_card_block(s, s.ally, static_cast<int32_t>(s.player.block) + calc_enchant_block_add(c), track_stretch);
                    if (ab > 0) {
                        gain_ally_block_2p(s, ab, true);
                        gained_card_block = true;
                    }
                }
                break;
            }
            case CardId::MIDNIGHT:
                do_single_atk(ti, base_dmg);
                break;
            case CardId::OUTRAGE: {
                do_single_atk(ti, base_dmg);
                if (!s.done) {
                    auto add_outrage_clone = [&](CombatState& st) {
                        if (st.player.discard.count < MAX_PILE) {
                            CardInstance cl = c;
                            cl.sort_key = st.next_sort_key++;
                            cl.deck_slot = 0xFF;
                            st.player.discard.push_back(cl);
                            on_card_generated_by_player(st, depth + 1);
                        }
                    };
                    add_outrage_clone(s);
                    if (s.num_players > 1 && !s.done && !s.ally.is_downed && s.ally.hp > 0) {
                        // R2 P1-6: Outrage creator is CardModel.Owner -> fire on_card_generated_by_player on caster!
                        if (s.ally.discard.count < MAX_PILE) {
                            CardInstance cl = c;
                            cl.sort_key = s.next_sort_key++;
                            cl.deck_slot = 0xFF;
                            s.ally.discard.push_back(cl);
                            on_card_generated_by_player(s, depth + 1);
                        }
                    }
                }
                break;
            }
            case CardId::TANK: {
                s.player.powers.set(PowerId::TANK_POWER, 1);
                if (s.num_players > 1 && !s.ally.is_downed && s.ally.hp > 0) {
                    s.ally.powers.set(PowerId::GUARDED_POWER, 1);
                }
                break;
            }
            // --- Silent MP (5) ---
            case CardId::BLADE_SYMPHONY: {
                // R2 P1-1: Pass explicit upgraded=false (3rd arg)!
                create_shivs_in_hand(s, magic, /*upgraded=*/false);
                if (s.num_players > 1 && !s.done && !s.ally.is_downed && s.ally.hp > 0) {
                    const uint8_t saved = s.actor_slot;
                    set_active_player(s, static_cast<uint8_t>(saved ^ 1u));
                    create_shivs_in_hand(s, magic, /*upgraded=*/false);
                    set_active_player(s, saved);
                }
                break;
            }
            case CardId::CONCOCT:
                if (s.num_players > 1 && !s.ally.is_downed && s.ally.hp > 0) {
                    apply_power_ex(s, s.ally.powers, PowerId::CONCOCT_POWER, magic, true, false, depth);
                }
                break;
            case CardId::FADE:
                if (s.num_players > 1 && !s.ally.is_downed && s.ally.hp > 0) {
                    const uint8_t saved = s.actor_slot;
                    set_active_player(s, static_cast<uint8_t>(saved ^ 1u));
                    apply_power_ex(s, s.player.powers, PowerId::DEXTERITY_POWER, magic, true, false, depth);
                    apply_power_ex(s, s.player.powers, PowerId::FADE_POWER, magic, true, false, depth);
                    set_active_player(s, saved);
                }
                break;
            case CardId::FLANKING: {
                if (!fizzle_target && !target_ti_died && ti >= 0 && ti < s.num_enemies && s.enemies[ti].alive && !(s.enemies[ti].flags & EF_REVIVING)) {
                    const int16_t before_fl = s.enemies[ti].powers.get(PowerId::FLANKING_POWER);
                    if (apply_power_ex(s, s.enemies[ti].powers, PowerId::FLANKING_POWER, 2, true, false, depth)) {
                        const int32_t eff_fl = std::max<int32_t>(2, static_cast<int32_t>(s.enemies[ti].powers.get(PowerId::FLANKING_POWER) - before_fl));
                        const uint8_t other = static_cast<uint8_t>((s.actor_slot & 1u) ^ 1u);
                        s.enemies[ti].flanking_by_slot[other] = static_cast<uint8_t>(std::min<int32_t>(64, static_cast<int32_t>(s.enemies[ti].flanking_by_slot[other]) + eff_fl));
                        sync_enemy_kf_mult(s.enemies[ti]);
                    }
                }
                break;
            }
            case CardId::SNEAKY:
                apply_power_ex(s, s.player.powers, PowerId::SNEAKY_POWER, magic, true, false, depth);
                break;
            // --- Defect MP (5) ---
            case CardId::ENERGY_SURGE: {
                s.player.energy = static_cast<int8_t>(std::min<int32_t>(99, static_cast<int32_t>(s.player.energy) + magic));
                if (s.num_players > 1 && !s.ally.is_downed && s.ally.hp > 0) {
                    s.ally.energy = static_cast<int8_t>(std::min<int32_t>(99, static_cast<int32_t>(s.ally.energy) + magic));
                }
                break;
            }
            case CardId::HIBERNATE: {
                // Exact CIL order: apply HibernatePower FIRST, then channel 2/3 Frost orbs (so evoked Frost shares Block!)
                apply_power_ex(s, s.player.powers, PowerId::HIBERNATE_POWER, 1, true, false, depth);
                for (int k = 0; k < magic && !s.done; ++k) channel_orb(s, ORB_FROST);
                break;
            }
            case CardId::IGNITION: {
                if (s.num_players > 1 && !s.ally.is_downed && s.ally.hp > 0) {
                    const uint8_t saved = s.actor_slot;
                    set_active_player(s, static_cast<uint8_t>(saved ^ 1u));
                    channel_orb(s, ORB_PLASMA);
                    set_active_player(s, saved);
                }
                break;
            }
            case CardId::IMITATION_LEARNING:
                apply_power_ex(s, s.player.powers, PowerId::IMITATION_LEARNING_POWER, magic, true, false, depth);
                break;
            case CardId::ONE_FOR_ALL: {
                apply_power_ex(s, s.player.powers, PowerId::ONE_FOR_ALL_POWER, magic, true, false, depth);
                if (s.num_players > 1 && !s.ally.is_downed && s.ally.hp > 0) {
                    apply_power_ex(s, s.ally.powers, PowerId::ONE_FOR_ALL_POWER, magic, true, false, depth);
                }
                break;
            }
            // --- Necrobinder MP (5) ---
            case CardId::CACOPHONY: {
                if (s.player.cacophony_cnt < 4) {
                    s.player.cacophony_rem[s.player.cacophony_cnt] = 33;
                    s.player.cacophony_dmg[s.player.cacophony_cnt] = static_cast<uint8_t>(upg ? 99 : 66);
                    s.player.cacophony_cnt++;
                }
                apply_power_ex(s, s.player.powers, PowerId::CACOPHONY_POWER, static_cast<int16_t>(upg ? 99 : 66), true, false, depth);
                break;
            }
            case CardId::GLIMPSE_BEYOND: {
                for (int k = 0; k < magic && s.player.draw.count < MAX_PILE && !s.done; ++k) {
                    CardInstance soul = make_generated_card(s, CardId::SOUL, /*free_this_turn=*/false, /*trigger_gen_hook=*/false);
                    insert_card_into_draw_random(s, soul);
                    on_card_generated_by_player(s, depth + 1);
                    on_soul_generated_by_player_2p(s, depth + 1);
                }
                if (s.num_players > 1 && !s.done && !s.ally.is_downed && s.ally.hp > 0) {
                    const uint8_t saved = s.actor_slot;
                    for (int k = 0; k < magic && s.ally.draw.count < MAX_PILE && !s.done; ++k) {
                        set_active_player(s, static_cast<uint8_t>(saved ^ 1u));
                        CardInstance soul = make_generated_card(s, CardId::SOUL, /*free_this_turn=*/false, /*trigger_gen_hook=*/false);
                        insert_card_into_draw_random(s, soul);
                        set_active_player(s, saved);
                        // Creator is Owner -> triggers both AfterCardGeneratedForCombat & Soulbound on ally!
                        on_card_generated_by_player(s, depth + 1);
                        on_soul_generated_by_player_2p(s, depth + 1);
                    }
                }
                break;
            }
            case CardId::LEGION_OF_BONE: {
                summon_osty(s, magic);
                if (s.num_players > 1 && !s.done && !s.ally.is_downed && s.ally.hp > 0) {
                    const uint8_t saved = s.actor_slot;
                    set_active_player(s, static_cast<uint8_t>(saved ^ 1u));
                    summon_osty(s, magic);
                    set_active_player(s, saved);
                }
                break;
            }
            case CardId::SOULBOUND:
                if (s.num_players > 1 && !s.ally.is_downed && s.ally.hp > 0) {
                    apply_power_ex(s, s.ally.powers, PowerId::SOULBOUND_POWER, 1, true, false, depth);
                }
                break;
            case CardId::UNDERWORLD:
                apply_power_ex(s, s.player.powers, PowerId::UNDERWORLD_POWER, 1, true, false, depth);
                break;
            // --- Regent MP (5) ---
            case CardId::CONSTELLATION: {
                if (s.num_players > 1 && !s.ally.is_downed && s.ally.hp > 0) {
                    const uint8_t saved = s.actor_slot;
                    set_active_player(s, static_cast<uint8_t>(saved ^ 1u));
                    draw_cards(s, 1, false, depth + 1);
                    if (!s.done && !s.player.is_downed && s.player.hp > 0) {
                        s.player.energy = static_cast<int8_t>(std::min<int32_t>(99, static_cast<int32_t>(s.player.energy) + 1));
                    }
                    set_active_player(s, saved);
                    if (!s.done && !s.ally.is_downed && s.ally.hp > 0) {
                        if (track_stretch && s.player.stretch_snap_amt > 0) s.player.stretch_gave_bonus = 1;
                        int32_t ab = calc_ally_card_block(s, s.ally, base_blk + calc_enchant_block_add(c), track_stretch);
                        if (ab > 0) {
                            gain_ally_block_2p(s, ab, true);
                            gained_card_block = true;
                        }
                    }
                }
                break;
            }
            case CardId::HAMMER_TIME:
                s.player.powers.set(PowerId::HAMMER_TIME_POWER, 1);
                break;
            case CardId::LARGESSE: {
                if (s.num_players > 1 && !s.ally.is_downed && s.ally.hp > 0) {
                    // Pick random colorless card (SP + MP Colorless pool) and add to ally's hand (upgraded if Largesse+)
                    const int tot_cl = kNumColorlessGeneratable + 12;
                    const int pick = s.card_select_rng.next_int(tot_cl);
                    const CardId cid = (pick < kNumColorlessGeneratable)
                        ? kColorlessGeneratableCards[pick]
                        : kMpColorlessAll[pick - kNumColorlessGeneratable];
                    const uint8_t saved = s.actor_slot;
                    set_active_player(s, static_cast<uint8_t>(saved ^ 1u));
                    CardInstance gc = make_generated_card(s, cid, /*free_this_turn=*/false, /*trigger_gen_hook=*/false);
                    if (upg) upgrade_card_in_place(gc);
                    if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(gc);
                    else if (s.player.discard.count < MAX_PILE) s.player.discard.push_back(gc);
                    set_active_player(s, saved);
                    on_card_generated_by_player(s, depth + 1);
                }
                break;
            }
            case CardId::PLOT: {
                apply_power_ex(s, s.player.powers, PowerId::DRAW_CARDS_NEXT_TURN_POWER, magic, true, false, depth);
                if (s.num_players > 1 && !s.ally.is_downed && s.ally.hp > 0) {
                    apply_power_ex(s, s.ally.powers, PowerId::DRAW_CARDS_NEXT_TURN_POWER, magic, true, false, depth);
                }
                break;
            }
            case CardId::TUTOR: {
                if (s.num_players > 1 && !s.ally.is_downed && s.ally.hp > 0 && s.ally.draw.count > 0) {
                    if (is_auto_play) {
                        int pick = s.card_select_rng.next_int(s.ally.draw.count);
                        CardInstance tc = s.ally.draw.remove_at(pick);
                        if (s.ally.hand.count < MAX_HAND) s.ally.hand.push_back(tc);
                        else if (s.ally.discard.count < MAX_PILE) s.ally.discard.push_back(tc);
                    } else {
                        // Open CHOICE_TUTOR owned by ally (choice_actor_slot = ally_slot)!
                        s.choice = ChoiceState{};
                        s.choice.mode = CHOICE_TUTOR;
                        s.choice.pending_card = c;
                        s.choice.pending_exhaust = should_exhaust ? 1 : 0;
                        s.choice.pending_rupture_str = rupture_deferred;
                        // R2 P2-1 (Strict No-S/L): sort ALL ally.draw.count indices canonically BEFORE truncating to MAX_CHOICE_CANDS!
                        uint8_t all_idx[MAX_PILE];
                        const uint8_t total_d = s.ally.draw.count;
                        for (uint8_t k = 0; k < total_d; ++k) all_idx[k] = k;
                        std::stable_sort(all_idx, all_idx + total_d, [&](uint8_t a, uint8_t b) {
                            return canonical_draw_card_less(s.ally.draw.cards[a], s.ally.draw.cards[b]);
                        });
                        const uint8_t lim = std::min<uint8_t>(total_d, static_cast<uint8_t>(MAX_CHOICE_CANDS));
                        for (uint8_t k = 0; k < lim; ++k) s.choice.candidates[k] = all_idx[k];
                        s.choice.num_candidates = lim;
                        s.choice_actor_slot = static_cast<uint8_t>(s.actor_slot ^ 1u);
                        entered_choice = true;
                    }
                }
                break;
            }
            // --- Fool MP (6) ---
            case CardId::COMPOST:
                apply_power_ex(s, s.player.powers, PowerId::COMPOST_POWER, magic, true, false, depth);
                break;
            case CardId::COVERING_FIRE:
                apply_power_ex(s, s.player.powers, PowerId::COVERING_FIRE_POWER, magic, true, false, depth);
                break;
            case CardId::ENRAPTURE:
                if (s.num_players > 1 && !s.ally.is_downed && s.ally.hp > 0) {
                    apply_power_ex(s, s.ally.powers, PowerId::VIGOR_POWER, magic, true, false, depth);
                    apply_power_ex(s, s.ally.powers, PowerId::STRETCH_POWER, magic, true, false, depth);
                }
                break;
            case CardId::ENSEMBLE:
                apply_power_ex(s, s.player.powers, PowerId::ENSEMBLE_POWER, magic, true, false, depth);
                break;
            case CardId::SELF_DEPRECATE: {
                // 1 Sadness to Owner's Hand + 1/2 Joy to alive ally's Hand (excludes Owner!)
                CardInstance sad = make_generated_card(s, CardId::SADNESS, /*free_this_turn=*/false, /*trigger_gen_hook=*/false);
                if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(sad);
                else if (s.player.discard.count < MAX_PILE) s.player.discard.push_back(sad);
                if (s.player.sadness_generated_combat < 255) s.player.sadness_generated_combat++;
                // R3 P1-5: AllIsWellPower triggers on Sadness generated by Owner!
                int16_t aiw = s.player.powers.get(PowerId::ALL_IS_WELL_POWER);
                if (aiw > 0) {
                    gain_player_block(s, aiw, false);
                    if (check_combat_end(s)) break;
                }
                if (s.player.fool_relic_mask & FRF_FERTILIZER) {
                    apply_power_ex(s, s.player.powers, PowerId::STRENGTH_POWER, 1, true, false, depth);
                }
                on_card_generated_by_player(s, depth + 1);
                if (s.num_players > 1 && !s.done && !s.ally.is_downed && s.ally.hp > 0) {
                    const uint8_t saved = s.actor_slot;
                    for (int k = 0; k < magic && !s.done; ++k) {
                        set_active_player(s, static_cast<uint8_t>(saved ^ 1u));
                        CardInstance joy = make_generated_card(s, CardId::JOY, /*free_this_turn=*/false, /*trigger_gen_hook=*/false);
                        if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(joy);
                        else if (s.player.discard.count < MAX_PILE) s.player.discard.push_back(joy);
                        set_active_player(s, saved);
                        on_card_generated_by_player(s, depth + 1);
                    }
                }
                break;
            }
            case CardId::YOGA: {
                apply_power_ex(s, s.player.powers, PowerId::STRETCH_POWER, magic, true, false, depth);
                if (s.num_players > 1 && !s.ally.is_downed && s.ally.hp > 0) {
                    apply_power_ex(s, s.ally.powers, PowerId::STRETCH_POWER, magic, true, false, depth);
                }
                break;
            }

            default:
                break;
        }

        if (gained_card_block) {
            s.player.block_cards_this_turn++;
            if ((s.player.relic_mask2 & RF2_PAELS_LEGION) && s.player.paels_legion_cd == 0) {
                s.player.paels_legion_cd = 2;
            }
            if ((s.player.relic_mask & RF_VAMBRACE) && !(s.player.relic_flags & RRF_VAMBRACE_USD)) {
                s.player.relic_flags |= RRF_VAMBRACE_USD;
            }
        }

        // VigorPower (only consumed when an AttackCommand actually ran!) & GigantificationPower
        if (did_attack_hit && s.player.powers.get(PowerId::VIGOR_POWER) > 0) {
            s.player.powers.set(PowerId::VIGOR_POWER, 0);
        }
        if (gigant_triple && (did_attack_hit || did_osty_attack_hit)) {
            int16_t gig = s.player.powers.get(PowerId::GIGANTIFICATION_POWER);
            if (gig > 0) s.player.powers.set(PowerId::GIGANTIFICATION_POWER, static_cast<int16_t>(gig - 1));
        }

        if (entered_choice) {
            // Defer Enchantment.OnPlay, Enchantment.AfterCardPlayed, ALL AfterCardPlayed hooks, and remaining replays
            // cleanly until step_choice_action() resolves the player's selection (CardModel.cs:1353-1387)!
            if (check_combat_end(s) || s.player.is_downed || s.player.hp <= 0) {
                s.choice.mode = CHOICE_NONE;
                if (!is_dupe) record_downed_persist_card(s.player, c);
                return;
            }
            s.choice.pending_has_deferred_after = 1;
            s.choice.pending_rep_juggling = rep_juggling_trigger ? 1 : 0;
            s.choice.pending_is_dupe = is_dupe ? 1 : 0;
            s.choice.pending_is_auto_play = static_cast<uint8_t>((is_auto_play ? 1u : 0u) | (allow_auto_choice ? 2u : 0u));
            s.choice.pending_rebound_active = rebound_active ? 1 : 0;
            s.choice.pending_nostalgia_active = nostalgia_active ? 1 : 0;
            s.choice.pending_feral_return = feral_return ? 1 : 0;
            s.choice.pending_target_idx = static_cast<int8_t>(fizzle_target ? -1 : ti);
            s.choice.pending_target_died = (target_ti_died || fizzle_target) ? 1 : 0;
            s.choice.pending_replays_left = static_cast<uint8_t>(std::max(0, play_count - 1 - rep));
            s.choice.pending_x_energy = static_cast<int8_t>(std::clamp(x_energy, 0, 99));
            s.choice.pending_eff_paid = static_cast<int8_t>(std::clamp(eff_paid, 0, 99));
            s.choice.pending_afterimage = afterimage_before;
            s.choice.pending_serpent = serpent_before;
            s.choice.pending_play_ordinal = cur_play_ordinal;
            s.choice.pending_melody_snap = melody_snap;
            s.choice.pending_stretch_tracked = track_stretch ? 1 : 0;
            s.choice.pending_encore_tracked = track_encore ? 1 : 0;
            s.choice.pending_stars_spent = static_cast<uint8_t>(std::clamp(stars_spent, 0, 255));
            s.choice.pending_monologue_cnt = monologue_snap;
            s.choice.pending_storm = storm_before;
            s.choice.pending_subroutine = subroutine_before;
            for (int i = 0; i < MAX_ENEMIES; ++i) {
                s.choice.pending_strangle[i] = strangle_before[i];
                s.choice.pending_oblivion[i] = oblivion_before[i];
            }
            if (is_dupe) s.choice.pending_exhaust |= 0x80u;
            return;
        }

        if (c.id == CardId::EIDOLON && s.choice.mode != CHOICE_NONE && s.eidolon_fin_cnt < 4) {
            // An Ethereal card auto-played by Eidolon (incl. a nested Ethereal Eidolon) opened a modal choice:
            // insert this Eidolon's DeferredCardFinish at eid_fin_before (BELOW any inner nested Eidolon frames)!
            if (check_combat_end(s) || s.player.is_downed || s.player.hp <= 0) {
                s.choice.mode = CHOICE_NONE;
                return;
            }
            const int ins = std::min<int>(static_cast<int>(eid_fin_before), static_cast<int>(s.eidolon_fin_cnt));
            for (int m = static_cast<int>(s.eidolon_fin_cnt) - 1; m >= ins; --m) {
                s.eidolon_fin_stack[m + 1] = s.eidolon_fin_stack[m];
            }
            s.eidolon_fin_cnt++;
            s.eidolon_owner_slot = s.actor_slot & 1u;
            auto& ef = s.eidolon_fin_stack[ins];
            ef = CombatState::DeferredCardFinish{};
            ef.rem_cnt = eid_rem_added;
            ef.card = c;
            ef.should_exhaust = should_exhaust ? 1 : 0;
            ef.rep_juggling = rep_juggling_trigger ? 1 : 0;
            ef.is_dupe = is_dupe ? 1 : 0;
            ef.is_auto_play = is_auto_play ? 1 : 0;
            ef.rebound_active = rebound_active ? 1 : 0;
            ef.nostalgia_active = nostalgia_active ? 1 : 0;
            ef.feral_return = feral_return ? 1 : 0;
            ef.target_idx = static_cast<int8_t>(fizzle_target ? -1 : ti);
            ef.target_died = (target_ti_died || fizzle_target) ? 1 : 0;
            ef.replays_left = static_cast<uint8_t>(std::max(0, play_count - 1 - rep));
            ef.x_energy = static_cast<int8_t>(std::clamp(x_energy, 0, 99));
            ef.eff_paid = static_cast<int8_t>(std::clamp(eff_paid, 0, 99));
            ef.rupture_str = rupture_deferred;
            ef.afterimage = afterimage_before;
            ef.serpent = serpent_before;
            ef.play_ordinal = cur_play_ordinal;
            ef.melody_snap = melody_snap;
            ef.stretch_tracked = track_stretch ? 1 : 0;
            ef.encore_tracked = track_encore ? 1 : 0;
            ef.stars_spent = static_cast<uint8_t>(std::clamp(stars_spent, 0, 255));
            ef.monologue_cnt = monologue_snap;
            ef.storm = storm_before;
            ef.subroutine = subroutine_before;
            for (int i = 0; i < MAX_ENEMIES; ++i) {
                ef.strangle[i] = strangle_before[i];
                ef.oblivion[i] = oblivion_before[i];
            }
            return;
        }

        const bool is_last_rep = (rep == play_count - 1);
        finish_single_card_play_after_onplay(
            s, c, meta, fizzle_target ? -1 : ti, target_ti_died || fizzle_target,
            afterimage_before, serpent_before, strangle_before, rep_juggling_trigger,
            is_dupe, rupture_deferred, depth, cur_play_ordinal, track_stretch, track_encore,
            oblivion_before, eff_paid, stars_spent, is_auto_play, is_last_rep, monologue_snap,
            storm_before, subroutine_before, melody_snap);
        // Melancholy stays in PileType.Play throughout OnPlay AND AfterCardPlayed (Juggernaut/LetterOpener/Panache/Inky)!
        if (c.id == CardId::MELANCHOLY) {
            uint8_t dd = static_cast<uint8_t>(s.combat_death_seq - mel_death_seq_before);
            if (dd > 0) {
                c.cost_delta_combat = static_cast<int8_t>(std::max<int>(-30, static_cast<int>(c.cost_delta_combat) - static_cast<int>(dd)));
            }
        }

        if (check_combat_end(s) || s.player.is_downed || s.player.hp <= 0) {
            // Preserve permanent cross-combat card mutations (ShowOff / TheScythe / GeneticAlgorithm misc, Goopy amt) on combat end OR 2P player down!
            if (!is_dupe && (c.id == CardId::SHOW_OFF || c.id == CardId::THE_SCYTHE || c.id == CardId::GENETIC_ALGORITHM || c.enchant_id == static_cast<uint8_t>(EnchantId::GOOPY))) {
                if (s.player.is_downed || s.player.hp <= 0) {
                    record_downed_persist_card(s.player, c);
                } else if (should_exhaust) {
                    s.player.exhaust.push_back(c);
                } else {
                    s.player.discard.push_back(c);
                }
            }
            return;
        }
    }

    if (!entered_choice && !s.done && !s.player.is_downed && s.player.hp > 0) {
        if (!is_dupe) {
            bool put_on_draw_top = false;
            const bool the_ball_pass = (c.id == CardId::THE_BALL && s.num_players > 1 && !s.ally.is_downed && s.ally.hp > 0);
            if (!feral_return && meta.type != CT_POWER && !should_exhaust && !the_ball_pass &&
                c.id != CardId::PARTICLE_WALL && c.id != CardId::SHINING_STRIKE) {
                if (rebound_active) {
                    int16_t reb = s.player.powers.get(PowerId::REBOUND_POWER);
                    if (reb > 0) {
                        s.player.powers.set(PowerId::REBOUND_POWER, static_cast<int16_t>(reb - 1));
                        put_on_draw_top = true;
                    }
                }
                if (!put_on_draw_top && nostalgia_active) {
                    put_on_draw_top = true;
                }
            }
            finish_card_destination(s, c, should_exhaust, rupture_deferred, depth, put_on_draw_top, feral_return);
        }
        check_unceasing_top(s, depth);
        if (!defer_end_turn_drain && depth == 0 && (s.end_turn_flags & 2u) && !(s.end_turn_flags & 1u) && !s.done && s.choice.mode == CHOICE_NONE) {
            s.end_turn_flags &= static_cast<uint8_t>(~2u);
            end_player_turn(s);
        }
    }
}

inline bool can_play_card_untargeted(const CombatState& s, int hand_idx) noexcept {
    if (s.done || s.choice.mode != CHOICE_NONE) return false;
    if (hand_idx < 0 || hand_idx >= s.player.hand.count) return false;
    // VelvetChoker: hard cap 6 cards playable per turn!
    if ((s.player.relic_mask2 & RF2_VELVET_CHOKER) && s.player.cards_played_turn >= 6) return false;
    const CardInstance& c = s.player.hand.cards[hand_idx];
    CardMeta meta = get_card_meta(c.id);
    meta.type = get_effective_card_type(c, meta);
    if (!is_card_playable_type(c.id, meta.type)) return false;
    // Enthralled curse: while Enthralled is in Hand, ONLY Enthralled may be manually played!
    if (c.id != CardId::ENTHRALLED) {
        for (int i = 0; i < s.player.hand.count; ++i) {
            if (s.player.hand.cards[i].id == CardId::ENTHRALLED) return false;
        }
    }
    // Normality curse: while Normality is in Hand, max 3 cards playable this turn!
    if (s.player.cards_played_turn >= 3) {
        for (int i = 0; i < s.player.hand.count; ++i) {
            if (s.player.hand.cards[i].id == CardId::NORMALITY) return false;
        }
    }
    // Clash: only playable if EVERY card in Hand is an Attack!
    if (c.id == CardId::CLASH) {
        for (int i = 0; i < s.player.hand.count; ++i) {
            const CardInstance& hc = s.player.hand.cards[i];
            if (get_effective_card_type(hc, get_card_meta(hc.id)) != CT_ATTACK) return false;
        }
    }
    // Grand Finale: only playable if Draw pile is empty!
    if (c.id == CardId::GRAND_FINALE && s.player.draw.count != 0) return false;
    // High Five: only playable if Osty is alive!
    if (c.id == CardId::HIGH_FIVE && !s.player.osty_alive) return false;
    // Queen Bound affliction: only 1 Bound card can be played each turn!
    if (((c.flags & CF_BOUND) || (c.afflictions & AFF_BOUND)) && s.player.bound_played_turn >= 1) return false;

    // Single-pass scan over player powers (replaces separate linear PowerMap::get calls!)
    bool has_corrupt = false, has_free_atk = false, has_free_skl = false, dampened = false;
    int16_t tangled = 0, ringing = 0, sloth = 0, smoggy = 0, encore = 0;
    for (int pi = 0; pi < s.player.powers.count; ++pi) {
        const PowerSlot& ps = s.player.powers.slots[pi];
        switch (ps.id) {
            case PowerId::CORRUPTION_POWER:  has_corrupt = (ps.amount > 0); break;
            case PowerId::FREE_ATTACK_POWER: has_free_atk = (ps.amount > 0); break;
            case PowerId::FREE_SKILL_POWER:  has_free_skl = (ps.amount > 0); break;
            case PowerId::DAMPEN_POWER:      dampened = (ps.amount > 0); break;
            case PowerId::TANGLED_POWER:     tangled = ps.amount; break;
            case PowerId::RINGING_POWER:     ringing = ps.amount; break;
            case PowerId::SLOTH_POWER:       sloth = ps.amount; break;
            case PowerId::SMOGGY_POWER:      smoggy = ps.amount; break;
            case PowerId::ENCORE_POWER:      encore = ps.amount; break;
            default: break;
        }
    }
    if (ringing > 0 && s.player.cards_played_turn >= 1) return false;
    if (sloth > 0 && s.player.cards_played_turn >= sloth) return false;
    if (encore > 0 && static_cast<int>(s.player.encore_played_since) + static_cast<int>(s.player.encore_in_flight) >= static_cast<int>(encore)) return false;
    if (meta.type == CT_SKILL && smoggy > 0 && s.player.skills_played_turn >= smoggy) return false;
    int8_t cost = get_card_cost_fast(s, c, meta, meta.type, has_corrupt, has_free_atk, dampened, tangled, has_free_skl);
    if (cost > s.player.energy) return false;
    int16_t scost = get_card_star_cost_in_combat(s, c, meta);
    return static_cast<int32_t>(scost) <= static_cast<int32_t>(s.player.stars);
}

inline bool can_play_card(const CombatState& s, int hand_idx, int target_idx) noexcept {
    if (!can_play_card_untargeted(s, hand_idx)) return false;
    const CardInstance& c = s.player.hand.cards[hand_idx];
    const TargetType tt = get_combat_card_target(s, c, get_card_meta(c.id));
    if (tt == TT_ANY_ENEMY) {
        if (target_idx < 0 || target_idx >= s.num_enemies || !s.enemies[target_idx].alive || (s.enemies[target_idx].flags & EF_REVIVING)) return false;
    } else if (tt == TT_ANY_ALLY) {
        // CardModel.CanPlay: AnyAlly cards are unplayable when partner is downed / in 1P!
        if (s.num_players <= 1 || s.ally.is_downed || s.ally.hp <= 0 || target_idx != 0) return false;
    } else {
        if (target_idx != 0) return false;
    }
    return true;
}

inline bool play_card(CombatState& s, int hand_idx, int target_idx) noexcept {
    if (!can_play_card(s, hand_idx, target_idx)) return false;

    CardInstance c = s.player.hand.remove_at(hand_idx);
    CardMeta meta = get_card_meta(c.id);
    meta.type = get_effective_card_type(c, meta);
    meta.target = get_combat_card_target(s, c, meta);
    const bool is_xcost = (meta.meta_flags & CMF_XCOST) != 0;
    const bool is_xstar = (meta.meta_flags & CMF_XSTAR) != 0;
    // Exact CardModel.SpendResources: resolve both Energy & Stars upfront; spend Energy FIRST (Orbit), Stars SECOND!
    const int8_t cost = get_card_cost_in_combat(s, c);
    const int16_t scost = get_card_star_cost_in_combat(s, c, meta);

    int x_val = is_xcost ? (s.player.energy + ((s.player.relic_mask & RF_CHEMICAL_X) ? 2 : 0))
              : (is_xstar ? (static_cast<int>(s.player.stars) + ((s.player.relic_mask & RF_CHEMICAL_X) ? 2 : 0)) : 0);
    s.player.energy = static_cast<int8_t>(s.player.energy - cost);
    if (cost > 0) {
        s.player.energy_spent_turn = static_cast<uint8_t>(
            std::min<int32_t>(255, static_cast<int32_t>(s.player.energy_spent_turn) + static_cast<int32_t>(cost)));
    }
    on_energy_spent_orbit(s, cost);
    if (scost > 0) {
        spend_stars(s, scost, 0);
        if (check_combat_end(s)) return true;
    }

    execute_card_play(s, c, target_idx, /*is_auto_play=*/false, /*force_exhaust=*/false, x_val, 0, cost, false, scost);
    return true;
}

// ============================================================================
// STS2 v0.114.0 Exact Combat Potions Engine (NO Sacred Bark!)
// Covers ALL 39 non-modal + 9 modal + 2 event Ironclad/Shared combat potions.
// ============================================================================

constexpr float MAX_POTION_COST = 1.5f;

struct PotionMeta {
    TargetType target;
    bool       usable_in_combat;
    float      default_cost; // Default bootstrap opportunity cost in combat reward units [0.0, 1.5]
};

inline PotionMeta get_potion_meta(PotionId pid) noexcept {
    switch (pid) {
        // Empirically calibrated from 39,168-combat A10 49-Floor TightBelt DP scan (checkpoints/a10_potion_dp_costs.json)
        // Common Combat Potions
        case PotionId::BLOOD_POTION:            return {TT_SELF,      true,  1.35f};
        case PotionId::AMBERGRIS:               return {TT_SELF,      true,  2.00f};
        case PotionId::FIRE_POTION:             return {TT_ANY_ENEMY, true,  0.69f};
        case PotionId::BLOCK_POTION:            return {TT_SELF,      true,  0.96f};
        case PotionId::ENERGY_POTION:           return {TT_SELF,      true,  0.50f};
        case PotionId::STRENGTH_POTION:         return {TT_SELF,      true,  1.25f};
        case PotionId::DEXTERITY_POTION:        return {TT_SELF,      true,  0.70f};
        case PotionId::FLEX_POTION:             return {TT_SELF,      true,  0.45f};
        case PotionId::SPEED_POTION:            return {TT_SELF,      true,  0.45f};
        case PotionId::SWIFT_POTION:            return {TT_SELF,      true,  0.45f};
        case PotionId::WEAK_POTION:             return {TT_ANY_ENEMY, true,  0.76f};
        case PotionId::VULNERABLE_POTION:       return {TT_ANY_ENEMY, true,  0.91f};
        case PotionId::EXPLOSIVE_AMPOULE:       return {TT_ALL_ENEMY, true,  0.55f};
        case PotionId::ATTACK_POTION:           return {TT_SELF,      true,  1.30f};
        case PotionId::SKILL_POTION:            return {TT_SELF,      true,  0.82f};
        case PotionId::POWER_POTION:            return {TT_SELF,      true,  1.35f};
        case PotionId::COLORLESS_POTION:        return {TT_SELF,      true,  1.05f};

        // Uncommon Combat Potions
        case PotionId::BLESSING_OF_THE_FORGE:   return {TT_SELF,      true,  0.55f};
        case PotionId::LIQUID_BRONZE:           return {TT_SELF,      true,  0.72f};
        case PotionId::HEART_OF_IRON:           return {TT_SELF,      true,  1.35f};
        case PotionId::REGEN_POTION:            return {TT_SELF,      true,  1.35f};
        case PotionId::FORTIFIER:               return {TT_SELF,      true,  0.70f};
        case PotionId::DUPLICATOR:              return {TT_SELF,      true,  0.55f};
        case PotionId::FYSH_OIL:                return {TT_SELF,      true,  0.71f};
        case PotionId::CURE_ALL:                return {TT_SELF,      true,  1.04f};
        case PotionId::CLARITY:                 return {TT_SELF,      true,  0.76f};
        case PotionId::POTION_OF_BINDING:       return {TT_ALL_ENEMY, true,  0.93f};
        case PotionId::POWDERED_DEMISE:         return {TT_ANY_ENEMY, true,  1.03f};
        case PotionId::RADIANT_TINCTURE:        return {TT_SELF,      true,  1.30f};
        case PotionId::STABLE_SERUM:            return {TT_SELF,      true,  0.48f};
        case PotionId::ASHWATER:                return {TT_SELF,      true,  0.48f};
        case PotionId::GAMBLERS_BREW:           return {TT_SELF,      true,  0.48f};
        case PotionId::TOUCH_OF_INSANITY:       return {TT_SELF,      true,  1.29f};

        // Rare Combat Potions
        case PotionId::SOLDIERS_STEW:           return {TT_SELF,      true,  1.35f};
        case PotionId::SHACKLING_POTION:        return {TT_ALL_ENEMY, true,  0.96f};
        case PotionId::GIGANTIFICATION_POTION:  return {TT_SELF,      true,  1.33f};
        case PotionId::LUCKY_TONIC:             return {TT_SELF,      true,  0.92f};
        case PotionId::MAZALETHS_GIFT:          return {TT_SELF,      true,  1.35f};
        case PotionId::SHIP_IN_A_BOTTLE:        return {TT_SELF,      true,  1.30f};
        case PotionId::BEETLE_JUICE:            return {TT_ANY_ENEMY, true,  1.11f};
        case PotionId::FAIRY_IN_A_BOTTLE:       return {TT_NONE,      false, 1.35f}; // Auto-trigger only!
        case PotionId::FRUIT_JUICE:             return {TT_SELF,      true,  0.65f};
        case PotionId::SNECKO_OIL:              return {TT_SELF,      true,  1.30f};
        case PotionId::DISTILLED_CHAOS:         return {TT_SELF,      true,  1.35f};
        case PotionId::BOTTLED_POTENTIAL:       return {TT_SELF,      true,  0.50f};
        case PotionId::OROBIC_ACID:             return {TT_SELF,      true,  1.35f};
        case PotionId::ENTROPIC_BREW:           return {TT_SELF,      true,  1.35f};
        case PotionId::LIQUID_MEMORIES:         return {TT_SELF,      true,  0.76f};
        case PotionId::DROPLET_OF_PRECOGNITION: return {TT_SELF,      true,  0.48f};

        // Event / Special Combat Potions
        case PotionId::POTION_SHAPED_ROCK:      return {TT_ANY_ENEMY, true,  0.63f};
        case PotionId::FOUL_POTION:             return {TT_ALL_ENEMY, true,  0.79f};
        case PotionId::GLOWWATER_POTION:        return {TT_SELF,      true,  1.20f};

        // Silent-Exclusive Combat Potions (Silent4 Epoch)
        case PotionId::POISON_POTION:           return {TT_ANY_ENEMY, true,  0.55f};
        case PotionId::CUNNING_POTION:          return {TT_SELF,      true,  0.70f};
        case PotionId::GHOST_IN_A_JAR:          return {TT_SELF,      true,  1.40f};

        // Fool-Exclusive Combat Potions (Fool4 Epoch)
        case PotionId::PRECISION_POTION:        return {TT_SELF,      true,  0.65f};
        case PotionId::BOTTLED_SONG:            return {TT_SELF,      true,  0.80f};
        case PotionId::CRYSTALLINE_EUPHORIA:    return {TT_SELF,      true,  0.90f};

        // Necrobinder-Exclusive Combat Potions
        case PotionId::POTION_OF_DOOM:          return {TT_ANY_ENEMY, true,  0.75f};
        case PotionId::BONE_BREW:               return {TT_SELF,      true,  0.85f};
        case PotionId::POT_OF_GHOULS:           return {TT_SELF,      true,  0.95f};

        // Regent-Exclusive Combat Potions (Regent4 Epoch)
        case PotionId::STAR_POTION:             return {TT_SELF,      true,  0.65f};
        case PotionId::KINGS_COURAGE:           return {TT_SELF,      true,  0.85f};
        case PotionId::COSMIC_CONCOCTION:       return {TT_SELF,      true,  1.15f};

        // Defect-Exclusive Combat Potions (Defect4 Epoch)
        case PotionId::FOCUS_POTION:            return {TT_SELF,      true,  0.90f};
        case PotionId::POTION_OF_CAPACITY:      return {TT_SELF,      true,  0.80f};
        case PotionId::ESSENCE_OF_DARKNESS:     return {TT_SELF,      true,  1.20f};

        default:                                return {TT_NONE,      false, 0.0f};
    }
}

// Valid Ironclad + Shared combat-generatable potion pools by rarity for EntropicBrew / Alchemize
// (PotionFactory.cs:19-28: 65% Common / 25% Uncommon / 10% Rare; excludes FairyInABottle, FruitJuice,
//  RegenPotion [CanBeGeneratedInCombat=false], EntropicBrew, Deprecated, Event-only & other-class potions!)
static constexpr PotionId kCombatPotCommon[] = {
    PotionId::BLOOD_POTION,
    PotionId::FIRE_POTION,
    PotionId::BLOCK_POTION,
    PotionId::ENERGY_POTION,
    PotionId::STRENGTH_POTION,
    PotionId::DEXTERITY_POTION,
    PotionId::FLEX_POTION,
    PotionId::SPEED_POTION,
    PotionId::SWIFT_POTION,
    PotionId::WEAK_POTION,
    PotionId::VULNERABLE_POTION,
    PotionId::EXPLOSIVE_AMPOULE,
    PotionId::ATTACK_POTION,
    PotionId::SKILL_POTION,
    PotionId::POWER_POTION,
    PotionId::COLORLESS_POTION,
};
static constexpr PotionId kCombatPotUncommon[] = {
    PotionId::ASHWATER,
    PotionId::BLESSING_OF_THE_FORGE,
    PotionId::LIQUID_BRONZE,
    PotionId::HEART_OF_IRON,
    PotionId::FORTIFIER,
    PotionId::DUPLICATOR,
    PotionId::FYSH_OIL,
    PotionId::CURE_ALL,
    PotionId::CLARITY,
    PotionId::POTION_OF_BINDING,
    PotionId::POWDERED_DEMISE,
    PotionId::RADIANT_TINCTURE,
    PotionId::STABLE_SERUM,
    PotionId::GAMBLERS_BREW,
    PotionId::TOUCH_OF_INSANITY,
};
static constexpr PotionId kCombatPotRare[] = {
    PotionId::SOLDIERS_STEW,
    PotionId::SHACKLING_POTION,
    PotionId::GIGANTIFICATION_POTION,
    PotionId::LUCKY_TONIC,
    PotionId::MAZALETHS_GIFT,
    PotionId::SHIP_IN_A_BOTTLE,
    PotionId::BEETLE_JUICE,
    PotionId::SNECKO_OIL,
    PotionId::DISTILLED_CHAOS,
    PotionId::BOTTLED_POTENTIAL,
    PotionId::OROBIC_ACID,
    PotionId::LIQUID_MEMORIES,
    PotionId::DROPLET_OF_PRECOGNITION,
};
static constexpr int kNumCombatPotCommon   = static_cast<int>(sizeof(kCombatPotCommon) / sizeof(kCombatPotCommon[0]));
static constexpr int kNumCombatPotUncommon = static_cast<int>(sizeof(kCombatPotUncommon) / sizeof(kCombatPotUncommon[0]));
static constexpr int kNumCombatPotRare     = static_cast<int>(sizeof(kCombatPotRare) / sizeof(kCombatPotRare[0]));

inline PotionId roll_combat_potion_rng(Rng& rng, uint8_t character = CHAR_IRONCLAD) noexcept {
    int r = rng.next_int(100);
    if (character == CHAR_SILENT) {
        static constexpr PotionId kSilCombatPotCommon[] = {
            PotionId::POISON_POTION, PotionId::FIRE_POTION, PotionId::BLOCK_POTION, PotionId::ENERGY_POTION,
            PotionId::STRENGTH_POTION, PotionId::DEXTERITY_POTION, PotionId::FLEX_POTION, PotionId::SPEED_POTION,
            PotionId::SWIFT_POTION, PotionId::WEAK_POTION, PotionId::VULNERABLE_POTION, PotionId::EXPLOSIVE_AMPOULE,
            PotionId::ATTACK_POTION, PotionId::SKILL_POTION, PotionId::POWER_POTION, PotionId::COLORLESS_POTION,
        };
        static constexpr PotionId kSilCombatPotUncommon[] = {
            PotionId::CUNNING_POTION, PotionId::BLESSING_OF_THE_FORGE, PotionId::LIQUID_BRONZE, PotionId::HEART_OF_IRON,
            PotionId::FORTIFIER, PotionId::DUPLICATOR, PotionId::FYSH_OIL, PotionId::CURE_ALL,
            PotionId::CLARITY, PotionId::POTION_OF_BINDING, PotionId::POWDERED_DEMISE, PotionId::RADIANT_TINCTURE,
            PotionId::STABLE_SERUM, PotionId::GAMBLERS_BREW, PotionId::TOUCH_OF_INSANITY,
        };
        static constexpr PotionId kSilCombatPotRare[] = {
            PotionId::GHOST_IN_A_JAR, PotionId::SHACKLING_POTION, PotionId::GIGANTIFICATION_POTION, PotionId::LUCKY_TONIC,
            PotionId::MAZALETHS_GIFT, PotionId::SHIP_IN_A_BOTTLE, PotionId::BEETLE_JUICE, PotionId::SNECKO_OIL,
            PotionId::DISTILLED_CHAOS, PotionId::BOTTLED_POTENTIAL, PotionId::OROBIC_ACID, PotionId::LIQUID_MEMORIES,
            PotionId::DROPLET_OF_PRECOGNITION,
        };
        if (r < 65) return kSilCombatPotCommon[rng.next_int(16)];
        if (r < 90) return kSilCombatPotUncommon[rng.next_int(15)];
        return kSilCombatPotRare[rng.next_int(13)];
    }
    if (character == CHAR_FOOL) {
        static constexpr PotionId kFoolCombatPotCommon[] = {
            PotionId::PRECISION_POTION, PotionId::FIRE_POTION, PotionId::BLOCK_POTION, PotionId::ENERGY_POTION,
            PotionId::STRENGTH_POTION, PotionId::DEXTERITY_POTION, PotionId::FLEX_POTION, PotionId::SPEED_POTION,
            PotionId::SWIFT_POTION, PotionId::WEAK_POTION, PotionId::VULNERABLE_POTION, PotionId::EXPLOSIVE_AMPOULE,
            PotionId::ATTACK_POTION, PotionId::SKILL_POTION, PotionId::POWER_POTION, PotionId::COLORLESS_POTION,
        };
        static constexpr PotionId kFoolCombatPotUncommon[] = {
            PotionId::BOTTLED_SONG, PotionId::BLESSING_OF_THE_FORGE, PotionId::LIQUID_BRONZE, PotionId::HEART_OF_IRON,
            PotionId::FORTIFIER, PotionId::DUPLICATOR, PotionId::FYSH_OIL, PotionId::CURE_ALL,
            PotionId::CLARITY, PotionId::POTION_OF_BINDING, PotionId::POWDERED_DEMISE, PotionId::RADIANT_TINCTURE,
            PotionId::STABLE_SERUM, PotionId::GAMBLERS_BREW, PotionId::TOUCH_OF_INSANITY,
        };
        static constexpr PotionId kFoolCombatPotRare[] = {
            PotionId::CRYSTALLINE_EUPHORIA, PotionId::SHACKLING_POTION, PotionId::GIGANTIFICATION_POTION, PotionId::LUCKY_TONIC,
            PotionId::MAZALETHS_GIFT, PotionId::SHIP_IN_A_BOTTLE, PotionId::BEETLE_JUICE, PotionId::SNECKO_OIL,
            PotionId::DISTILLED_CHAOS, PotionId::BOTTLED_POTENTIAL, PotionId::OROBIC_ACID, PotionId::LIQUID_MEMORIES,
            PotionId::DROPLET_OF_PRECOGNITION,
        };
        if (r < 65) return kFoolCombatPotCommon[rng.next_int(16)];
        if (r < 90) return kFoolCombatPotUncommon[rng.next_int(15)];
        return kFoolCombatPotRare[rng.next_int(13)];
    }
    if (character == CHAR_NECROBINDER) {
        static constexpr PotionId kNecroCombatPotCommon[] = {
            PotionId::POTION_OF_DOOM, PotionId::FIRE_POTION, PotionId::BLOCK_POTION, PotionId::ENERGY_POTION,
            PotionId::STRENGTH_POTION, PotionId::DEXTERITY_POTION, PotionId::FLEX_POTION, PotionId::SPEED_POTION,
            PotionId::SWIFT_POTION, PotionId::WEAK_POTION, PotionId::VULNERABLE_POTION, PotionId::EXPLOSIVE_AMPOULE,
            PotionId::ATTACK_POTION, PotionId::SKILL_POTION, PotionId::POWER_POTION, PotionId::COLORLESS_POTION,
        };
        static constexpr PotionId kNecroCombatPotUncommon[] = {
            PotionId::BONE_BREW, PotionId::BLESSING_OF_THE_FORGE, PotionId::LIQUID_BRONZE, PotionId::HEART_OF_IRON,
            PotionId::FORTIFIER, PotionId::DUPLICATOR, PotionId::FYSH_OIL, PotionId::CURE_ALL,
            PotionId::CLARITY, PotionId::POTION_OF_BINDING, PotionId::POWDERED_DEMISE, PotionId::RADIANT_TINCTURE,
            PotionId::STABLE_SERUM, PotionId::GAMBLERS_BREW, PotionId::TOUCH_OF_INSANITY,
        };
        static constexpr PotionId kNecroCombatPotRare[] = {
            PotionId::POT_OF_GHOULS, PotionId::SHACKLING_POTION, PotionId::GIGANTIFICATION_POTION, PotionId::LUCKY_TONIC,
            PotionId::MAZALETHS_GIFT, PotionId::SHIP_IN_A_BOTTLE, PotionId::BEETLE_JUICE, PotionId::SNECKO_OIL,
            PotionId::DISTILLED_CHAOS, PotionId::BOTTLED_POTENTIAL, PotionId::OROBIC_ACID, PotionId::LIQUID_MEMORIES,
            PotionId::DROPLET_OF_PRECOGNITION,
        };
        if (r < 65) return kNecroCombatPotCommon[rng.next_int(16)];
        if (r < 90) return kNecroCombatPotUncommon[rng.next_int(15)];
        return kNecroCombatPotRare[rng.next_int(13)];
    }
    if (character == CHAR_REGENT) {
        static constexpr PotionId kRegentCombatPotCommon[] = {
            PotionId::STAR_POTION, PotionId::FIRE_POTION, PotionId::BLOCK_POTION, PotionId::ENERGY_POTION,
            PotionId::STRENGTH_POTION, PotionId::DEXTERITY_POTION, PotionId::FLEX_POTION, PotionId::SPEED_POTION,
            PotionId::SWIFT_POTION, PotionId::WEAK_POTION, PotionId::VULNERABLE_POTION, PotionId::EXPLOSIVE_AMPOULE,
            PotionId::ATTACK_POTION, PotionId::SKILL_POTION, PotionId::POWER_POTION, PotionId::COLORLESS_POTION,
        };
        static constexpr PotionId kRegentCombatPotUncommon[] = {
            PotionId::KINGS_COURAGE, PotionId::BLESSING_OF_THE_FORGE, PotionId::LIQUID_BRONZE, PotionId::HEART_OF_IRON,
            PotionId::FORTIFIER, PotionId::DUPLICATOR, PotionId::FYSH_OIL, PotionId::CURE_ALL,
            PotionId::CLARITY, PotionId::POTION_OF_BINDING, PotionId::POWDERED_DEMISE, PotionId::RADIANT_TINCTURE,
            PotionId::STABLE_SERUM, PotionId::GAMBLERS_BREW, PotionId::TOUCH_OF_INSANITY,
        };
        static constexpr PotionId kRegentCombatPotRare[] = {
            PotionId::COSMIC_CONCOCTION, PotionId::SHACKLING_POTION, PotionId::GIGANTIFICATION_POTION, PotionId::LUCKY_TONIC,
            PotionId::MAZALETHS_GIFT, PotionId::SHIP_IN_A_BOTTLE, PotionId::BEETLE_JUICE, PotionId::SNECKO_OIL,
            PotionId::DISTILLED_CHAOS, PotionId::BOTTLED_POTENTIAL, PotionId::OROBIC_ACID, PotionId::LIQUID_MEMORIES,
            PotionId::DROPLET_OF_PRECOGNITION,
        };
        if (r < 65) return kRegentCombatPotCommon[rng.next_int(16)];
        if (r < 90) return kRegentCombatPotUncommon[rng.next_int(15)];
        return kRegentCombatPotRare[rng.next_int(13)];
    }
    if (character == CHAR_DEFECT) {
        static constexpr PotionId kDefectCombatPotCommon[] = {
            PotionId::FOCUS_POTION, PotionId::FIRE_POTION, PotionId::BLOCK_POTION, PotionId::ENERGY_POTION,
            PotionId::STRENGTH_POTION, PotionId::DEXTERITY_POTION, PotionId::FLEX_POTION, PotionId::SPEED_POTION,
            PotionId::SWIFT_POTION, PotionId::WEAK_POTION, PotionId::VULNERABLE_POTION, PotionId::EXPLOSIVE_AMPOULE,
            PotionId::ATTACK_POTION, PotionId::SKILL_POTION, PotionId::POWER_POTION, PotionId::COLORLESS_POTION,
        };
        static constexpr PotionId kDefectCombatPotUncommon[] = {
            PotionId::POTION_OF_CAPACITY, PotionId::BLESSING_OF_THE_FORGE, PotionId::LIQUID_BRONZE, PotionId::HEART_OF_IRON,
            PotionId::FORTIFIER, PotionId::DUPLICATOR, PotionId::FYSH_OIL, PotionId::CURE_ALL,
            PotionId::CLARITY, PotionId::POTION_OF_BINDING, PotionId::POWDERED_DEMISE, PotionId::RADIANT_TINCTURE,
            PotionId::STABLE_SERUM, PotionId::GAMBLERS_BREW, PotionId::TOUCH_OF_INSANITY,
        };
        static constexpr PotionId kDefectCombatPotRare[] = {
            PotionId::ESSENCE_OF_DARKNESS, PotionId::SHACKLING_POTION, PotionId::GIGANTIFICATION_POTION, PotionId::LUCKY_TONIC,
            PotionId::MAZALETHS_GIFT, PotionId::SHIP_IN_A_BOTTLE, PotionId::BEETLE_JUICE, PotionId::SNECKO_OIL,
            PotionId::DISTILLED_CHAOS, PotionId::BOTTLED_POTENTIAL, PotionId::OROBIC_ACID, PotionId::LIQUID_MEMORIES,
            PotionId::DROPLET_OF_PRECOGNITION,
        };
        if (r < 65) return kDefectCombatPotCommon[rng.next_int(16)];
        if (r < 90) return kDefectCombatPotUncommon[rng.next_int(15)];
        return kDefectCombatPotRare[rng.next_int(13)];
    }
    if (r < 65) return kCombatPotCommon[rng.next_int(kNumCombatPotCommon)];
    if (r < 90) return kCombatPotUncommon[rng.next_int(kNumCombatPotUncommon)];
    return kCombatPotRare[rng.next_int(kNumCombatPotRare)];
}

// Full 48-potion OOC Ironclad+Shared pool (for EntropicBrew both in-combat & OOC per EntropicBrew.cs:25-26!)
static constexpr PotionId kOocPotUncommon[] = {
    PotionId::ASHWATER, PotionId::BLESSING_OF_THE_FORGE, PotionId::LIQUID_BRONZE, PotionId::HEART_OF_IRON,
    PotionId::REGEN_POTION, PotionId::FORTIFIER, PotionId::DUPLICATOR, PotionId::FYSH_OIL,
    PotionId::CURE_ALL, PotionId::CLARITY, PotionId::POTION_OF_BINDING, PotionId::POWDERED_DEMISE,
    PotionId::RADIANT_TINCTURE, PotionId::STABLE_SERUM, PotionId::GAMBLERS_BREW, PotionId::TOUCH_OF_INSANITY,
};
static constexpr PotionId kOocPotRare[] = {
    PotionId::SOLDIERS_STEW, PotionId::SHACKLING_POTION, PotionId::GIGANTIFICATION_POTION, PotionId::LUCKY_TONIC,
    PotionId::MAZALETHS_GIFT, PotionId::SHIP_IN_A_BOTTLE, PotionId::BEETLE_JUICE, PotionId::FAIRY_IN_A_BOTTLE,
    PotionId::FRUIT_JUICE, PotionId::SNECKO_OIL, PotionId::DISTILLED_CHAOS, PotionId::BOTTLED_POTENTIAL,
    PotionId::OROBIC_ACID, PotionId::ENTROPIC_BREW, PotionId::LIQUID_MEMORIES, PotionId::DROPLET_OF_PRECOGNITION,
};
inline PotionId roll_ooc_potion_rng(Rng& rng, uint8_t character = CHAR_IRONCLAD) noexcept {
    int r = rng.next_int(100);
    if (character == CHAR_SILENT) {
        if (r < 65) return kSilentPotionPoolCommon[rng.next_int(kNum_kSilentPotionPoolCommon)];
        if (r < 90) return kSilentPotionPoolUncommon[rng.next_int(kNum_kSilentPotionPoolUncommon)];
        return kSilentPotionPoolRare[rng.next_int(kNum_kSilentPotionPoolRare)];
    }
    if (character == CHAR_FOOL) {
        if (r < 65) return kFoolPotionPoolCommon[rng.next_int(kNum_kFoolPotionPoolCommon)];
        if (r < 90) return kFoolPotionPoolUncommon[rng.next_int(kNum_kFoolPotionPoolUncommon)];
        return kFoolPotionPoolRare[rng.next_int(kNum_kFoolPotionPoolRare)];
    }
    if (character == CHAR_NECROBINDER) {
        if (r < 65) return kNecroPotionPoolCommon[rng.next_int(kNum_kNecroPotionPoolCommon)];
        if (r < 90) return kNecroPotionPoolUncommon[rng.next_int(kNum_kNecroPotionPoolUncommon)];
        return kNecroPotionPoolRare[rng.next_int(kNum_kNecroPotionPoolRare)];
    }
    if (character == CHAR_REGENT) {
        if (r < 65) return kRegentPotionPoolCommon[rng.next_int(kNum_kRegentPotionPoolCommon)];
        if (r < 90) return kRegentPotionPoolUncommon[rng.next_int(kNum_kRegentPotionPoolUncommon)];
        return kRegentPotionPoolRare[rng.next_int(kNum_kRegentPotionPoolRare)];
    }
    if (character == CHAR_DEFECT) {
        if (r < 65) return kDefectPotionPoolCommon[rng.next_int(kNum_kDefectPotionPoolCommon)];
        if (r < 90) return kDefectPotionPoolUncommon[rng.next_int(kNum_kDefectPotionPoolUncommon)];
        return kDefectPotionPoolRare[rng.next_int(kNum_kDefectPotionPoolRare)];
    }
    if (r < 65) return kCombatPotCommon[rng.next_int(kNumCombatPotCommon)];
    if (r < 90) return kOocPotUncommon[rng.next_int(16)];
    return kOocPotRare[rng.next_int(16)];
}

inline PotionId roll_combat_potion(CombatState& s) noexcept {
    return roll_combat_potion_rng(s.combat_rng, s.player.character);
}

// Flat array of combat-generatable potions (44 potions; excludes RegenPotion) for legacy inject_random_sts2_potions
static constexpr PotionId kEntropicBrewPool[] = {
    PotionId::BLOOD_POTION, PotionId::FIRE_POTION, PotionId::BLOCK_POTION, PotionId::ENERGY_POTION,
    PotionId::STRENGTH_POTION, PotionId::DEXTERITY_POTION, PotionId::FLEX_POTION, PotionId::SPEED_POTION,
    PotionId::SWIFT_POTION, PotionId::WEAK_POTION, PotionId::VULNERABLE_POTION, PotionId::EXPLOSIVE_AMPOULE,
    PotionId::ATTACK_POTION, PotionId::SKILL_POTION, PotionId::POWER_POTION, PotionId::COLORLESS_POTION,
    PotionId::ASHWATER, PotionId::BLESSING_OF_THE_FORGE, PotionId::LIQUID_BRONZE, PotionId::HEART_OF_IRON,
    PotionId::FORTIFIER, PotionId::DUPLICATOR, PotionId::FYSH_OIL, PotionId::CURE_ALL,
    PotionId::CLARITY, PotionId::POTION_OF_BINDING, PotionId::POWDERED_DEMISE, PotionId::RADIANT_TINCTURE,
    PotionId::STABLE_SERUM, PotionId::GAMBLERS_BREW, PotionId::TOUCH_OF_INSANITY,
    PotionId::SOLDIERS_STEW, PotionId::SHACKLING_POTION, PotionId::GIGANTIFICATION_POTION,
    PotionId::LUCKY_TONIC, PotionId::MAZALETHS_GIFT, PotionId::SHIP_IN_A_BOTTLE, PotionId::BEETLE_JUICE,
    PotionId::SNECKO_OIL, PotionId::DISTILLED_CHAOS, PotionId::BOTTLED_POTENTIAL, PotionId::OROBIC_ACID,
    PotionId::LIQUID_MEMORIES, PotionId::DROPLET_OF_PRECOGNITION,
};
static constexpr int kNumEntropicBrewPool = static_cast<int>(sizeof(kEntropicBrewPool) / sizeof(kEntropicBrewPool[0]));

inline float compute_belt_value(const CombatState& s) noexcept {
    const auto& p = s.player;
    const int n_slots = std::min<int>(p.potion_slots, MAX_POTIONS);
    float total = 0.0f;
    for (int i = 0; i < n_slots; ++i) {
        if (p.potions[i] != PotionId::NONE) {
            total += std::clamp(p.potion_costs[i], 0.0f, MAX_POTION_COST);
        }
    }
    return total;
}

inline void sync_potions_held_and_belt_buckle(CombatState& s, bool allow_buckle_trigger) noexcept {
    auto& p = s.player;
    const int n_slots = std::min<int>(p.potion_slots, MAX_POTIONS);
    uint8_t held = 0;
    for (int i = 0; i < n_slots; ++i) {
        if (p.potions[i] != PotionId::NONE) held++;
    }
    p.potions_held_count = held;
    p.potion_count = held;

    if (allow_buckle_trigger && (p.relic_mask2 & RF2_BELT_BUCKLE)) {
        const bool is_active = (p.relic_flags & RRF_BELT_BUCKLE_ACT) != 0;
        if (held == 0 && !is_active) {
            p.relic_flags |= RRF_BELT_BUCKLE_ACT;
            apply_power_ex(s, p.powers, PowerId::DEXTERITY_POWER, 2, true);
        } else if (held > 0 && is_active) {
            p.relic_flags &= static_cast<uint16_t>(~RRF_BELT_BUCKLE_ACT);
            p.powers.add(PowerId::DEXTERITY_POWER, -2);
        }
    }
}

inline void equip_potions(
    CombatState& s,
    int n_potions,
    const uint16_t* ids,
    const float* costs,
    int potion_slots = 3,
    bool enabled = true) noexcept
{
    auto& p = s.player;
    int eff_slots = std::clamp(potion_slots, 1, MAX_POTIONS);
    if (p.relic_mask2 & RF2_POTION_BELT) {
        int belt_min = (s.ascension >= 4) ? 4 : 5;
        eff_slots = std::max(eff_slots, belt_min);
    }
    p.potion_slots = static_cast<uint8_t>(eff_slots);
    for (int i = 0; i < MAX_POTIONS; ++i) {
        p.potions[i] = PotionId::NONE;
        p.potion_costs[i] = 0.0f;
    }
    const int lim = std::min<int>(n_potions, eff_slots);
    for (int i = 0; i < lim; ++i) {
        PotionId pid = ids ? static_cast<PotionId>(ids[i]) : PotionId::NONE;
        p.potions[i] = pid;
        if (pid != PotionId::NONE) {
            float raw_c = (costs != nullptr) ? costs[i] : get_potion_meta(pid).default_cost;
            p.potion_costs[i] = std::clamp(raw_c, 0.0f, MAX_POTION_COST);
        }
    }
    sync_potions_held_and_belt_buckle(s, /*allow_buckle_trigger=*/true);
    s.potions_enabled = enabled ? 1 : 0;
    s.start_potion_value = compute_belt_value(s);
}

inline bool try_fairy_in_a_bottle(CombatState& s) noexcept {
    auto& p = s.player;
    if (p.hp > 0) return false;
    const int n_slots = std::min<int>(p.potion_slots, MAX_POTIONS);
    for (int i = 0; i < n_slots; ++i) {
        if (p.potions[i] == PotionId::FAIRY_IN_A_BOTTLE) {
            p.potions[i] = PotionId::NONE;
            p.potion_costs[i] = 0.0f;
            if (p.potions_used_combat < 255) p.potions_used_combat++;
            int32_t heal_hp = std::max<int32_t>(1, (static_cast<int32_t>(p.max_hp) * 30) / 100);
            p.hp = static_cast<int16_t>(std::min<int32_t>(p.max_hp, heal_hp));
            update_red_skull(s);
            if (p.relic_mask & RF_REPTILE_TRINKET) {
                apply_power_ex(s, p.powers, PowerId::REPTILE_TRINKET_POWER, 3, true);
            }
            sync_potions_held_and_belt_buckle(s, /*allow_buckle_trigger=*/true);
            return true;
        }
    }
    return false;
}

inline bool can_use_potion(const CombatState& s, int slot, int target_idx) noexcept {
    if (s.done || s.choice.mode != CHOICE_NONE || !s.potions_enabled) return false;
    if (slot < 0 || slot >= s.player.potion_slots || slot >= MAX_POTIONS) return false;
    const PotionId pid = s.player.potions[slot];
    const PotionMeta pm = get_potion_meta(pid);
    if (!pm.usable_in_combat) return false;
    if (pm.target == TT_ANY_ENEMY) {
        if (target_idx < 0 || target_idx >= s.num_enemies || !s.enemies[target_idx].alive || (s.enemies[target_idx].flags & EF_REVIVING)) {
            return false;
        }
    } else {
        if (target_idx != 0) return false;
    }
    return true;
}

inline CardInstance make_generated_card(CombatState& s, CardId cid, bool free_this_turn, bool trigger_gen_hook) noexcept {
    CardInstance gen{};
    gen.id = cid;
    gen.sort_key = s.next_sort_key++;
    gen.cost_override = -1;
    if (free_this_turn) gen.flags |= CF_FREE_TURN;
    const CardMeta gm = get_card_meta(cid);
    if (gm.meta_flags & CMF_EXHAUST) gen.flags |= CF_EXHAUST;
    if (gm.meta_flags & CMF_ETHEREAL) gen.flags |= CF_ETHEREAL;
    if (gm.meta_flags & CMF_RETAIN) gen.flags |= CF_RETAIN;
    if (gm.meta_flags & CMF_INNATE) gen.flags |= CF_INNATE;
    if (cid == CardId::SOVEREIGN_BLADE) {
        int16_t ss = s.player.powers.get(PowerId::SWORD_SAGE_POWER);
        if (ss > 0) {
            int reps = std::clamp<int>(static_cast<int>(ss), 0, 7);
            gen.enchant_flags = static_cast<uint8_t>(
                (gen.enchant_flags & ~CEF_REPLAY_MASK) | (static_cast<uint8_t>(reps) << CEF_REPLAY_SHIFT));
        }
    } else if (cid == CardId::BANSHEES_CRY && s.player.ethereal_played_combat > 0) {
        int32_t red = std::min<int32_t>(120, 2 * static_cast<int32_t>(s.player.ethereal_played_combat));
        gen.cost_delta_combat = static_cast<int8_t>(-red);
    } else if (cid == CardId::MIDNIGHT && s.total_cards_exhausted_combat > 0) {
        int32_t red = std::min<int32_t>(60, static_cast<int32_t>(s.total_cards_exhausted_combat));
        gen.cost_delta_combat = static_cast<int8_t>(-red);
    } else if (cid == CardId::FLATTEN && (s.player.necro_turn_flags & NTF_OSTY_ATTACKED_TURN)) {
        gen.flags |= CF_FREE_TURN;
    }
    // Apply active combat-wide card afflictions to newly generated cards!
    if (s.player.powers.get(PowerId::HEX_POWER) > 0) gen.afflictions |= AFF_HEXED;
    if (s.player.powers.get(PowerId::RINGING_POWER) > 0) gen.afflictions |= AFF_RINGING;
    if (gm.type == CT_POWER) {
        for (int i = 0; i < s.num_enemies; ++i) {
            if (s.enemies[i].alive && s.enemies[i].powers.get(PowerId::GALVANIC_POWER) > 0) {
                gen.afflictions |= AFF_GALVANIZED;
                break;
            }
        }
    } else if (gm.type == CT_SKILL) {
        for (int i = 0; i < s.num_enemies; ++i) {
            if (s.enemies[i].alive && s.enemies[i].powers.get(PowerId::VITAL_SPARK_POWER) > 0) {
                gen.afflictions |= AFF_TAINTED;
                break;
            }
        }
    }
    if (trigger_gen_hook) {
        on_card_generated_by_player(s, 0, gm.type == CT_STATUS);
        if (cid == CardId::SOUL) {
            on_soul_generated_by_player_2p(s, 1);
        }
    }
    return gen;
}

inline void pick_3_distinct_discover_cards(
    CombatState& s,
    const CardId* pool,
    int pool_len,
    CardId out_ids[3]) noexcept
{
    int picked = 0;
    for (int tries = 0; tries < 64 && picked < 3 && pool_len > 0; ++tries) {
        CardId cand = pool[s.combat_rng.next_int(pool_len)];
        if (cand == CardId::FEED || cand == CardId::NOT_YET || cand == CardId::HAND_OF_GREED) continue;
        bool dup = false;
        for (int j = 0; j < picked; ++j) {
            if (out_ids[j] == cand) { dup = true; break; }
        }
        if (!dup) out_ids[picked++] = cand;
    }
    for (int i = 0; i < pool_len && picked < 3; ++i) {
        CardId cand = pool[i];
        if (cand == CardId::FEED || cand == CardId::NOT_YET || cand == CardId::HAND_OF_GREED) continue;
        bool dup = false;
        for (int j = 0; j < picked; ++j) {
            if (out_ids[j] == cand) { dup = true; break; }
        }
        if (!dup) out_ids[picked++] = cand;
    }
    while (picked < 3) {
        out_ids[picked++] = (pool_len > 0) ? pool[0] : CardId::STRIKE_IRONCLAD;
    }
}

inline bool use_potion(CombatState& s, int slot, int target_idx, bool is_ally_loan = false, float loan_cost = -1.0f, PotionId loan_pid = PotionId::NONE) noexcept {
    if (!is_ally_loan) {
        if (!can_use_potion(s, slot, target_idx)) return false;
    } else {
        if (s.done || s.choice.mode != CHOICE_NONE || !s.potions_enabled || loan_pid == PotionId::NONE) return false;
    }

    auto& p = s.player;
    const PotionId pid = is_ally_loan ? loan_pid : p.potions[slot];
    const float brew_cost = std::clamp((is_ally_loan && loan_cost >= 0.0f) ? loan_cost : p.potion_costs[slot], 0.0f, MAX_POTION_COST);
    if (!is_ally_loan) {
        p.potions[slot] = PotionId::NONE;
        p.potion_costs[slot] = 0.0f;
        if (p.potions_used_combat < 255) p.potions_used_combat++;
    }
    // Exact sts2.dll SurroundedPower::BeforePotionUsed: targeted potion turns player to face target!
    if (p.powers.get(PowerId::SURROUNDED_POWER) > 0 && get_potion_meta(pid).target == TT_ANY_ENEMY &&
        target_idx >= 0 && target_idx < s.num_enemies) {
        p.facing_enemy = surrounded_enemy_side(s.enemies[target_idx], target_idx);
    }

    bool entered_choice = false;

    switch (pid) {
        case PotionId::BLOOD_POTION: {
            int32_t heal_amt = std::max<int32_t>(1, (static_cast<int32_t>(p.max_hp) * 20) / 100);
            heal_player(s, heal_amt);
            break;
        }
        case PotionId::AMBERGRIS: {
            int32_t heal_amt = std::max<int32_t>(1, static_cast<int32_t>(p.max_hp) / 2);
            heal_player(s, heal_amt);
            // Exact sts2.dll Ambergris.cs: in combat also grants ExtraTurnPower(1)!
            apply_power_ex(s, p.powers, PowerId::EXTRA_TURN_POWER, 1, true);
            break;
        }
        case PotionId::SOLDIERS_STEW: {
            // Exact sts2.dll SoldiersStew.cs:21-23: increment BaseReplayCount (+1 Replay) ONLY on Strike cards currently in combat piles!
            auto bump_strikes = [](auto& pile) {
                for (int i = 0; i < pile.count; ++i) {
                    if (is_strike_card(pile.cards[i].id)) {
                        uint8_t cur_rep = (pile.cards[i].enchant_flags & CEF_REPLAY_MASK) >> CEF_REPLAY_SHIFT;
                        if (cur_rep < 7) {
                            pile.cards[i].enchant_flags = static_cast<uint8_t>(
                                (pile.cards[i].enchant_flags & ~CEF_REPLAY_MASK) | ((cur_rep + 1) << CEF_REPLAY_SHIFT));
                        }
                    }
                }
            };
            bump_strikes(p.hand);
            bump_strikes(p.draw);
            bump_strikes(p.discard);
            bump_strikes(p.exhaust);
            break;
        }
        case PotionId::FIRE_POTION: {
            deal_damage_to_enemy_ex(s, target_idx, 20, /*is_attack=*/false);
            break;
        }
        case PotionId::POTION_SHAPED_ROCK: {
            deal_damage_to_enemy_ex(s, target_idx, 15, /*is_attack=*/false);
            break;
        }
        case PotionId::BLOCK_POTION: {
            gain_player_block(s, 12, false);
            break;
        }
        case PotionId::ENERGY_POTION: {
            p.energy = static_cast<int8_t>(std::min<int32_t>(99, static_cast<int32_t>(p.energy) + 2));
            break;
        }
        case PotionId::STRENGTH_POTION: {
            apply_power_ex(s, p.powers, PowerId::STRENGTH_POWER, 2, true);
            break;
        }
        case PotionId::DEXTERITY_POTION: {
            apply_power_ex(s, p.powers, PowerId::DEXTERITY_POWER, 2, true);
            break;
        }
        case PotionId::FLEX_POTION: {
            apply_power_ex(s, p.powers, PowerId::FLEX_POTION_POWER, 5, true);
            break;
        }
        case PotionId::SPEED_POTION: {
            apply_power_ex(s, p.powers, PowerId::SPEED_POTION_POWER, 5, true);
            break;
        }
        case PotionId::SWIFT_POTION: {
            draw_cards(s, 3, false, 0);
            break;
        }
        case PotionId::WEAK_POTION: {
            if (target_idx >= 0 && target_idx < s.num_enemies && s.enemies[target_idx].alive) {
                apply_power_ex(s, s.enemies[target_idx].powers, PowerId::WEAK_POWER, 3, true);
            }
            break;
        }
        case PotionId::VULNERABLE_POTION: {
            if (target_idx >= 0 && target_idx < s.num_enemies && s.enemies[target_idx].alive) {
                apply_power_ex(s, s.enemies[target_idx].powers, PowerId::VULNERABLE_POWER, 3, true);
            }
            break;
        }
        case PotionId::EXPLOSIVE_AMPOULE: {
            deal_aoe_non_attack_damage(s, 10);
            break;
        }
        case PotionId::FOUL_POTION: {
            deal_aoe_non_attack_damage(s, 12);
            // Exact sts2.dll FoulPotion (R3 P1-6): deals 12 damage to ALL enemies AND ALL alive players!
            if (s.num_players <= 1) {
                if (!s.done) deal_damage_to_player(s, 12, /*unblockable=*/false, /*is_powered_attack=*/false);
            } else {
                const uint8_t saved = s.actor_slot;
                for (uint8_t ps = 0; ps < 2 && !s.done; ++ps) {
                    set_active_player(s, ps);
                    if (!s.player.is_downed && s.player.hp > 0) {
                        deal_damage_to_player(s, 12, /*unblockable=*/false, /*is_powered_attack=*/false);
                    }
                }
                set_active_player(s, saved);
            }
            break;
        }
        case PotionId::GLOWWATER_POTION: {
            // Exact sts2.dll GlowwaterPotion: exhaust snapshotted initial hand (so DarkEmbrace/JossPaper draws don't self-mill!), then draw 10!
            CardInstance gw_snap[MAX_HAND];
            int gw_n = std::min<int>(p.hand.count, MAX_HAND);
            for (int i = 0; i < gw_n; ++i) gw_snap[i] = p.hand.cards[i];
            p.hand.clear();
            for (int i = 0; i < gw_n && !s.done; ++i) {
                exhaust_card(s, gw_snap[i], false, 0);
            }
            if (!s.done) draw_cards(s, 10, /*from_hand_draw=*/false, 0);
            break;
        }
        case PotionId::BLESSING_OF_THE_FORGE: {
            for (int i = 0; i < p.hand.count; ++i) {
                upgrade_card_in_place(p.hand.cards[i]);
            }
            break;
        }
        case PotionId::LIQUID_BRONZE: {
            apply_power_ex(s, p.powers, PowerId::THORNS_POWER, 3, true);
            break;
        }
        case PotionId::HEART_OF_IRON: {
            apply_power_ex(s, p.powers, PowerId::PLATING_POWER, 7, true);
            break;
        }
        case PotionId::REGEN_POTION: {
            apply_power_ex(s, p.powers, PowerId::REGEN_POWER, 5, true);
            break;
        }
        case PotionId::FORTIFIER: {
            if (p.block > 0) gain_player_block(s, static_cast<int32_t>(p.block) * 2, false);
            break;
        }
        case PotionId::DUPLICATOR: {
            apply_power_ex(s, p.powers, PowerId::DUPLICATION_POWER, 1, true);
            break;
        }
        case PotionId::FYSH_OIL: {
            apply_power_ex(s, p.powers, PowerId::STRENGTH_POWER, 1, true);
            apply_power_ex(s, p.powers, PowerId::DEXTERITY_POWER, 1, true);
            break;
        }
        case PotionId::CURE_ALL: {
            p.energy = static_cast<int8_t>(std::min<int32_t>(99, static_cast<int32_t>(p.energy) + 1));
            draw_cards(s, 2, false, 0);
            break;
        }
        case PotionId::CLARITY: {
            draw_cards(s, 1, false, 0);
            apply_power_ex(s, p.powers, PowerId::CLARITY_POWER, 3, true);
            break;
        }
        case PotionId::POTION_OF_BINDING: {
            for (int i = 0; i < s.num_enemies; ++i) {
                if (s.enemies[i].alive) {
                    apply_power_ex(s, s.enemies[i].powers, PowerId::WEAK_POWER, 1, true);
                    apply_power_ex(s, s.enemies[i].powers, PowerId::VULNERABLE_POWER, 1, true);
                }
            }
            break;
        }
        case PotionId::POWDERED_DEMISE: {
            if (target_idx >= 0 && target_idx < s.num_enemies && s.enemies[target_idx].alive) {
                apply_power_ex(s, s.enemies[target_idx].powers, PowerId::DEMISE_POWER, 9, true);
            }
            break;
        }
        case PotionId::RADIANT_TINCTURE: {
            p.energy = static_cast<int8_t>(std::min<int32_t>(99, static_cast<int32_t>(p.energy) + 1));
            apply_power_ex(s, p.powers, PowerId::RADIANCE_POWER, 3, true);
            break;
        }
        case PotionId::STABLE_SERUM: {
            apply_power_ex(s, p.powers, PowerId::RETAIN_HAND_POWER, 2, true);
            break;
        }
        case PotionId::SHACKLING_POTION: {
            for (int i = 0; i < s.num_enemies; ++i) {
                if (s.enemies[i].alive) {
                    apply_power_ex(s, s.enemies[i].powers, PowerId::SHACKLING_POTION_POWER, 7, true);
                }
            }
            break;
        }
        case PotionId::GIGANTIFICATION_POTION: {
            apply_power_ex(s, p.powers, PowerId::GIGANTIFICATION_POWER, 1, true);
            break;
        }
        case PotionId::LUCKY_TONIC: {
            apply_power_ex(s, p.powers, PowerId::BUFFER_POWER, 1, true);
            break;
        }
        case PotionId::MAZALETHS_GIFT: {
            apply_power_ex(s, p.powers, PowerId::RITUAL_POWER, 1, true);
            break;
        }
        case PotionId::SHIP_IN_A_BOTTLE: {
            gain_player_block(s, 10, false);
            apply_power_ex(s, p.powers, PowerId::BLOCK_NEXT_TURN_POWER, 10, true);
            break;
        }
        case PotionId::POISON_POTION: {
            if (target_idx >= 0 && target_idx < s.num_enemies && s.enemies[target_idx].alive) {
                apply_power_ex(s, s.enemies[target_idx].powers, PowerId::POISON_POWER, 6, true);
            }
            break;
        }
        case PotionId::CUNNING_POTION: {
            create_shivs_in_hand(s, 3, /*upgraded=*/true);
            break;
        }
        case PotionId::GHOST_IN_A_JAR: {
            apply_power_ex(s, p.powers, PowerId::INTANGIBLE_POWER, 1, true);
            break;
        }
        case PotionId::FOCUS_POTION: {
            apply_power_ex(s, p.powers, PowerId::FOCUS_POWER, 2, true);
            break;
        }
        case PotionId::POTION_OF_CAPACITY: {
            add_orb_slots(s, 2);
            break;
        }
        case PotionId::ESSENCE_OF_DARKNESS: {
            const int cap = static_cast<int>(p.orb_slot_count);
            for (int k = 0; k < cap && !s.done; ++k) {
                channel_orb(s, ORB_DARK);
            }
            break;
        }
        case PotionId::PRECISION_POTION: {
            apply_power_ex(s, p.powers, PowerId::AIM_POWER, 21, true);
            break;
        }
        case PotionId::BOTTLED_SONG: {
            // Exact BottledSong.cs: pick 1 Wah, 1 Cho, 1 Ki card in order, SetToFreeThisTurn, generate into Hand!
            CardId picks[3] = {
                kFoolWahCards[s.combat_rng.next_int(kNumFoolWah)],
                kFoolChoCards[s.combat_rng.next_int(kNumFoolCho)],
                kFoolKiCards[s.combat_rng.next_int(kNumFoolKi)],
            };
            for (int k = 0; k < 3; ++k) {
                CardInstance mc = make_generated_card(s, picks[k], /*free_this_turn=*/true);
                if (p.hand.count < MAX_HAND) p.hand.push_back(mc);
                else if (p.discard.count < MAX_PILE) p.discard.push_back(mc);
            }
            break;
        }
        case PotionId::CRYSTALLINE_EUPHORIA: {
            // Exact CrystallineEuphoria.cs: generate 3 Joy, then fill remaining Hand slots with Sadness!
            generate_joy_into_hand(s, 3);
            int rem = std::max<int>(0, MAX_HAND - static_cast<int>(p.hand.count));
            if (rem > 0 && !s.done) generate_sadness_into_hand(s, rem);
            break;
        }
        case PotionId::BEETLE_JUICE: {
            if (target_idx >= 0 && target_idx < s.num_enemies && s.enemies[target_idx].alive) {
                apply_power_ex(s, s.enemies[target_idx].powers, PowerId::SHRINK_POWER, 4, true);
            }
            break;
        }
        case PotionId::FRUIT_JUICE: {
            p.max_hp = static_cast<int16_t>(std::min<int32_t>(9999, static_cast<int32_t>(p.max_hp) + 5));
            p.hp = static_cast<int16_t>(std::min<int32_t>(p.max_hp, static_cast<int32_t>(p.hp) + 5));
            update_red_skull(s);
            break;
        }
        case PotionId::SNECKO_OIL: {
            draw_cards(s, 7, false, 0);
            // Exact sts2.dll SneckoOil.cs: temporary cost override ThisTurnOrUntilPlayed (0..3), computed against
            // card's own base cost (not transient FreeAttack/BrilliantScarf/Corruption=0 overrides!)
            for (int i = 0; i < p.hand.count; ++i) {
                CardInstance& hc = p.hand.cards[i];
                const CardMeta hm = get_card_meta(hc.id);
                const CardType ht = get_effective_card_type(hc, hm);
                if (!(hm.meta_flags & CMF_XCOST) && is_card_playable_type(hc.id, ht)) {
                    if (hc.flags & CF_FREE_TURN) hc.star_free_flags |= SFF_FREE_TURN;
                    hc.flags &= static_cast<uint8_t>(~CF_FREE_TURN);
                    hc.cost_delta_turn = 0;
                    if (hc.flags & CF_FREE_COMBAT) {
                        // SneckoOil SetThisTurnOrUntilPlayed(0..3) appends AFTER SetToFreeThisCombat -> convert CF_FREE_COMBAT to cost_override=0, preserving star_free_flags!
                        hc.star_free_flags |= SFF_FREE_COMBAT;
                        hc.flags &= static_cast<uint8_t>(~CF_FREE_COMBAT);
                        hc.cost_override = 0;
                        hc.cost_delta_combat = 0;
                        hc.cost_delta_until_played = 0;
                        if (hc.id == CardId::UP_MY_SLEEVE || hc.id == CardId::FRANTIC_ESCAPE) hc.misc = 0;
                    }
                    int base_c = 0;
                    if (hc.cost_override >= 0) {
                        base_c = static_cast<int>(hc.cost_override);
                    } else if (hc.enchant_id == static_cast<uint8_t>(EnchantId::TEZCATARAS_EMBER)) {
                        base_c = 0;
                    } else {
                        int upg_red = ((hc.flags & CF_UPGRADED) != 0)
                            ? ((hm.meta_flags & CMF_UPG_COST2) ? 2 : ((hm.meta_flags & CMF_UPG_COST1) ? 1 : 0))
                            : 0;
                        base_c = std::max(0, static_cast<int>(hm.cost) - upg_red);
                    }
                    base_c += static_cast<int>(hc.cost_delta_combat);
                    base_c += static_cast<int>(hc.cost_delta_until_played);
                    if (hc.id == CardId::PINPOINT) {
                        int delta_cnt = (hc.cost_override >= 0)
                            ? std::max(0, static_cast<int>(p.skills_played_turn) - static_cast<int>(hc.cost_override_base_cnt))
                            : static_cast<int>(p.skills_played_turn);
                        base_c -= delta_cnt;
                    } else if (hc.id == CardId::STOMP) {
                        int delta_cnt = (hc.cost_override >= 0)
                            ? std::max(0, static_cast<int>(p.attacks_played_turn) - static_cast<int>(hc.cost_override_base_cnt))
                            : static_cast<int>(p.attacks_played_turn);
                        base_c -= delta_cnt;
                    } else if (hc.id == CardId::UP_MY_SLEEVE || hc.id == CardId::FRANTIC_ESCAPE) {
                        base_c += static_cast<int>(hc.misc);
                    }
                    int rnd = s.combat_rng.next_int(4);
                    hc.cost_delta_turn = static_cast<int8_t>(rnd - base_c);
                }
            }
            break;
        }
        case PotionId::DISTILLED_CHAOS: {
            // Exact sts2.dll AutoPlayCmd.FromTopOfDrawPile: preload top 3 cards first, then execute each w/ paid_cost=-1!
            CardInstance tops[3];
            int nt = 0;
            for (int k = 0; k < 3; ++k) {
                if (p.draw.count == 0 && p.discard.count > 0) shuffle_discard_into_draw(s);
                if (p.draw.count == 0) break;
                tops[nt++] = p.draw.pop_front();
            }
            for (int k = 0; k < nt && !s.done && p.hp > 0; ++k) {
                const CardMeta tm = get_card_meta(tops[k].id);
                const TargetType tt = get_combat_card_target(s, tops[k], tm);
                int rt = (tt == TT_ANY_ENEMY) ? pick_random_alive_enemy(s) : 0;
                if (rt >= 0) {
                    execute_card_play(s, tops[k], rt, /*is_auto_play=*/true, /*force_exhaust=*/false, calc_auto_play_x(s, tops[k]), 1, -1);
                    if (check_combat_end(s) || p.is_downed || p.hp <= 0) break;
                    if ((s.end_turn_flags & 2u) || s.choice.mode != CHOICE_NONE) {
                        for (int j = nt - 1; j > k; --j) {
                            if (p.draw.count < MAX_PILE) {
                                for (int m = p.draw.count; m > 0; --m) p.draw.cards[m] = p.draw.cards[m - 1];
                                p.draw.cards[0] = tops[j];
                                p.draw.count++;
                            }
                        }
                        break;
                    }
                } else {
                    p.discard.push_back(tops[k]);
                }
            }
            break;
        }
        case PotionId::BOTTLED_POTENTIAL: {
            // Exact sts2.dll BottledPotential.cs:20-27: move BOTH Hand AND Discard into Draw, shuffle, run AfterShuffle, draw 5!
            for (int i = 0; i < p.hand.count; ++i) {
                CardInstance hc = p.hand.cards[i];
                hc.flags &= static_cast<uint8_t>(~CF_FREE_TURN);
                hc.star_free_flags &= static_cast<uint8_t>(~SFF_FREE_TURN);
                hc.cost_delta_turn = 0;
                p.draw.push_back(hc);
            }
            p.hand.clear();
            for (int i = 0; i < p.discard.count; ++i) {
                p.draw.push_back(p.discard.cards[i]);
            }
            p.discard.clear();
            if (p.draw.count > 1) {
                s.shuffle_rng.unstable_shuffle(p.draw.cards, p.draw.count);
            }
            // BottledPotential triggers AfterShuffle hooks (PerfectFit, TheAbacus, BiiigHug, Stratagem)!
            bool any_pf = false;
            for (int i = 0; i < p.draw.count; ++i) {
                if (p.draw.cards[i].enchant_id == static_cast<uint8_t>(EnchantId::PERFECT_FIT)) { any_pf = true; break; }
            }
            if (any_pf) {
                std::stable_partition(p.draw.cards, p.draw.cards + p.draw.count,
                    [](const CardInstance& c) { return c.enchant_id == static_cast<uint8_t>(EnchantId::PERFECT_FIT); });
            }
            if (p.relic_mask2 & RF2_THE_ABACUS) gain_player_block(s, 6, false);
            if (p.fool_relic_mask & FRF_WHITTLING_KNIFE) apply_power_ex(s, p.powers, PowerId::AIM_POWER, 5, true);
            if ((p.relic_mask2 & RF2_BIIIG_HUG) && p.draw.count < MAX_PILE) {
                insert_card_into_draw_random(s, make_status_card(s, CardId::SOOT));
                on_card_generated_by_player(s, 0, /*is_status=*/true);
            }
            int16_t strat = p.powers.get(PowerId::STRATAGEM_POWER);
            for (int k = 0; k < strat && p.draw.count > 0 && p.hand.count < MAX_HAND; ++k) {
                p.hand.push_back(p.draw.pop_front());
            }
            draw_cards(s, 5, false, 0);
            break;
        }
        case PotionId::OROBIC_ACID: {
            const CardId *ap = nullptr, *sp = nullptr, *pp = nullptr;
            int an = 0, sn = 0, pn = 0;
            char_attack_pool(s, ap, an);
            char_skill_pool(s, sp, sn);
            char_power_pool(s, pp, pn);
            CardId a_id = ap[s.combat_rng.next_int(an)];
            if (a_id == CardId::FEED || a_id == CardId::NOT_YET) a_id = CardId::POMMEL_STRIKE;
            CardId s_id = sp[s.combat_rng.next_int(sn)];
            CardId p_id = pp[s.combat_rng.next_int(pn)];
            if (p.hand.count < MAX_HAND) p.hand.push_back(make_generated_card(s, a_id, true));
            if (p.hand.count < MAX_HAND) p.hand.push_back(make_generated_card(s, s_id, true));
            if (p.hand.count < MAX_HAND) p.hand.push_back(make_generated_card(s, p_id, true));
            break;
        }
        case PotionId::ENTROPIC_BREW: {
            if (!(p.relic_mask2 & RF2_SOZU)) {
                const int n_slots = std::min<int>(p.potion_slots, MAX_POTIONS);
                int n_filled = 0;
                for (int i = 0; i < n_slots; ++i) {
                    if (p.potions[i] == PotionId::NONE) n_filled++;
                }
                // Conserve opportunity cost across generated slots so EntropicBrew NEVER manufactures positive belt_delta!
                const float per_slot_cost = (n_filled > 0) ? (brew_cost / static_cast<float>(n_filled)) : 0.0f;
                for (int i = 0; i < n_slots; ++i) {
                    if (p.potions[i] == PotionId::NONE) {
                        PotionId gen_p = roll_ooc_potion_rng(s.combat_rng, p.character);
                        p.potions[i] = gen_p;
                        p.potion_costs[i] = per_slot_cost;
                    }
                }
            }
            break;
        }

        // ---------- 9 Modal Combat Potions ----------
        case PotionId::ASHWATER: {
            if (p.hand.count > 0) {
                s.choice = ChoiceState{};
                s.choice.mode = CHOICE_ASHWATER_EXHAUST;
                // Snapshot initial hand prefix length so DarkEmbrace draws appended to back of hand cannot become Ashwater targets!
                const uint8_t init_elig = std::min<uint8_t>(p.hand.count, MAX_HAND);
                s.choice.pending_draw = init_elig;
                for (uint8_t k = 0; k < init_elig; ++k) s.choice.candidates[k] = k;
                s.choice.candidates[init_elig] = 0xFF; // Done sentinel (mapped to fixed action 89!)
                s.choice.num_candidates = static_cast<uint8_t>(init_elig + 1);
                entered_choice = true;
            }
            break;
        }
        case PotionId::GAMBLERS_BREW: {
            if (p.hand.count > 0) {
                s.choice = ChoiceState{};
                s.choice.mode = CHOICE_GAMBLERS_BREW;
                s.choice.pending_draw = 0;
                s.choice.pending_curse_rank = p.discard.count;
                for (uint8_t k = 0; k < p.hand.count && k < MAX_HAND; ++k) s.choice.candidates[k] = k;
                s.choice.candidates[p.hand.count] = 0xFF; // Done sentinel
                s.choice.num_candidates = static_cast<uint8_t>(p.hand.count + 1);
                entered_choice = true;
            }
            break;
        }
        case PotionId::LIQUID_MEMORIES: {
            if (p.discard.count > 0 && p.hand.count < MAX_HAND) {
                s.choice = ChoiceState{};
                s.choice.mode = CHOICE_LIQUID_MEMORIES;
                uint8_t lim = std::min<uint8_t>(static_cast<uint8_t>(MAX_CHOICE_CANDS), p.discard.count);
                for (uint8_t k = 0; k < lim; ++k) s.choice.candidates[k] = k;
                s.choice.num_candidates = lim;
                entered_choice = true;
            }
            break;
        }
        case PotionId::TOUCH_OF_INSANITY: {
            if (p.hand.count > 0) {
                uint8_t cands[MAX_HAND];
                uint8_t cnt = 0;
                for (uint8_t i = 0; i < p.hand.count && i < MAX_HAND; ++i) {
                    const CardInstance& hc = p.hand.cards[i];
                    const CardMeta hm = get_card_meta(hc.id);
                    const CardType ht = get_effective_card_type(hc, hm);
                    if (!(hm.meta_flags & CMF_XCOST) && is_card_playable_type(hc.id, ht)) {
                        int upg_red = ((hc.flags & CF_UPGRADED) != 0)
                            ? ((hm.meta_flags & CMF_UPG_COST2) ? 2 : ((hm.meta_flags & CMF_UPG_COST1) ? 1 : 0))
                            : 0;
                        int base_c = (hc.cost_override >= 0) ? hc.cost_override
                                   : ((hc.enchant_id == static_cast<uint8_t>(EnchantId::TEZCATARAS_EMBER)) ? 0
                                      : std::max(0, static_cast<int>(hm.cost) - upg_red));
                        base_c = std::max(0, base_c + static_cast<int>(hc.cost_delta_combat));
                        if (hc.id == CardId::UP_MY_SLEEVE || hc.id == CardId::FRANTIC_ESCAPE) {
                            base_c = std::max(0, base_c + static_cast<int>(hc.misc));
                        }
                        if (get_card_cost_in_combat(s, hc) > 0 || (base_c > 0 && !(hc.flags & CF_FREE_COMBAT)) ||
                            (!(hm.meta_flags & CMF_XSTAR) && (get_card_star_cost_in_combat(s, hc, hm) > 0 || (hm.star_cost > 0 && !(hc.flags & CF_FREE_COMBAT) && !(hc.star_free_flags & SFF_FREE_COMBAT))))) {
                            cands[cnt++] = i;
                        }
                    }
                }
                if (cnt > 0) {
                    s.choice = ChoiceState{};
                    s.choice.mode = CHOICE_TOUCH_OF_INSANITY;
                    for (uint8_t k = 0; k < cnt; ++k) s.choice.candidates[k] = cands[k];
                    s.choice.num_candidates = cnt;
                    entered_choice = true;
                }
            }
            break;
        }
        case PotionId::DROPLET_OF_PRECOGNITION: {
            if (p.draw.count > 0 && p.hand.count < MAX_HAND) {
                // Strictly No-S/L: sort draw indices by canonical card key so draw order NEVER leaks!
                uint8_t idx[MAX_PILE];
                const int dcnt = std::min<int>(p.draw.count, MAX_PILE);
                for (int i = 0; i < dcnt; ++i) idx[i] = static_cast<uint8_t>(i);
                std::sort(idx, idx + dcnt, [&](uint8_t a, uint8_t b) {
                    return canonical_draw_card_less(p.draw.cards[a], p.draw.cards[b]);
                });
                s.choice = ChoiceState{};
                s.choice.mode = CHOICE_DROPLET_PRECOG;
                uint8_t lim = static_cast<uint8_t>(std::min<int>(MAX_CHOICE_CANDS, dcnt));
                for (uint8_t k = 0; k < lim; ++k) s.choice.candidates[k] = idx[k];
                s.choice.num_candidates = lim;
                entered_choice = true;
            }
            break;
        }
        case PotionId::ATTACK_POTION: {
            const CardId* ap = nullptr; int an = 0; char_attack_pool(s, ap, an);
            s.choice = ChoiceState{};
            s.choice.mode = CHOICE_DISCOVER_CARD;
            pick_3_distinct_discover_cards(s, ap, an, s.choice.discover_ids);
            s.choice.num_candidates = 3;
            for (uint8_t k = 0; k < 3; ++k) s.choice.candidates[k] = k;
            entered_choice = true;
            break;
        }
        case PotionId::SKILL_POTION: {
            const CardId* sp = nullptr; int sn = 0; char_skill_pool(s, sp, sn);
            s.choice = ChoiceState{};
            s.choice.mode = CHOICE_DISCOVER_CARD;
            pick_3_distinct_discover_cards(s, sp, sn, s.choice.discover_ids);
            s.choice.num_candidates = 3;
            for (uint8_t k = 0; k < 3; ++k) s.choice.candidates[k] = k;
            entered_choice = true;
            break;
        }
        case PotionId::POWER_POTION: {
            const CardId* pp = nullptr; int pn = 0; char_power_pool(s, pp, pn);
            s.choice = ChoiceState{};
            s.choice.mode = CHOICE_DISCOVER_CARD;
            pick_3_distinct_discover_cards(s, pp, pn, s.choice.discover_ids);
            s.choice.num_candidates = 3;
            for (uint8_t k = 0; k < 3; ++k) s.choice.candidates[k] = k;
            entered_choice = true;
            break;
        }
        case PotionId::COLORLESS_POTION: {
            s.choice = ChoiceState{};
            s.choice.mode = CHOICE_DISCOVER_CARD;
            CardId cpool[kNumColorlessGeneratable + 12];
            const int cn = fill_colorless_generatable_pool(s, cpool);
            pick_3_distinct_discover_cards(s, cpool, cn, s.choice.discover_ids);
            s.choice.num_candidates = 3;
            for (uint8_t k = 0; k < 3; ++k) s.choice.candidates[k] = k;
            entered_choice = true;
            break;
        }
        case PotionId::POTION_OF_DOOM: {
            if (target_idx >= 0 && target_idx < s.num_enemies && s.enemies[target_idx].alive) {
                apply_power_ex(s, s.enemies[target_idx].powers, PowerId::DOOM_POWER, 33, true, false, 0);
            }
            break;
        }
        case PotionId::BONE_BREW: {
            summon_osty(s, 15);
            break;
        }
        case PotionId::POT_OF_GHOULS: {
            generate_souls_into_hand(s, 2, false);
            break;
        }
        case PotionId::STAR_POTION: {
            gain_stars(s, 3, 0);
            break;
        }
        case PotionId::KINGS_COURAGE: {
            forge_sovereign_blade(s, 15, 0);
            break;
        }
        case PotionId::COSMIC_CONCOCTION: {
            CardId col_ids[3];
            int n_cc = pick_distinct_colorless_cards(s, 3, col_ids);
            for (int k = 0; k < n_cc && !s.done; ++k) {
                CardInstance cc = make_generated_card(s, col_ids[k], /*free_this_turn=*/false, /*trigger_gen_hook=*/false);
                upgrade_card_in_place(cc);
                if (p.hand.count < MAX_HAND) p.hand.push_back(cc);
                else if (p.discard.count < MAX_PILE) p.discard.push_back(cc);
                on_card_generated_by_player(s, 0);
            }
            break;
        }
        default:
            break;
    }

    // Relic AfterPotionUsed hooks: ReptileTrinket (+3 temp Str) & BeltBuckle (+2/-2 Dex)
    // P0-6 FIX: on ally loan, ReptileTrinket fires on GIVER (in use_potion_on_ally_2p) and slot-0 BeltBuckle is suppressed!
    if (!is_ally_loan) {
        if (!s.done && p.hp > 0) {
            if (p.relic_mask & RF_REPTILE_TRINKET) {
                apply_power_ex(s, p.powers, PowerId::REPTILE_TRINKET_POWER, 3, true);
            }
            sync_potions_held_and_belt_buckle(s, /*allow_buckle_trigger=*/true);
        } else {
            sync_potions_held_and_belt_buckle(s, /*allow_buckle_trigger=*/false);
        }
    } else if (pid == PotionId::ENTROPIC_BREW) {
        sync_potions_held_and_belt_buckle(s, /*allow_buckle_trigger=*/false);
    }

    if (check_combat_end(s)) {
        if (entered_choice) s.choice.mode = CHOICE_NONE;
        return true;
    }
    if (!entered_choice) {
        check_unceasing_top(s, 0);
        if ((s.end_turn_flags & 2u) && !(s.end_turn_flags & 1u) && !s.done && s.choice.mode == CHOICE_NONE) {
            s.end_turn_flags &= static_cast<uint8_t>(~2u);
            end_player_turn(s);
        }
    }
    return true;
}

inline bool step_choice_action(CombatState& s, int choice_arg) noexcept {
    if (s.done || s.choice.mode == CHOICE_NONE) return false;

    int choice_idx = -1;
    if (is_hand_choice_mode(s.choice.mode)) {
        // Hand-based choices map directly to actual hand_slot (0..9) or fixed Done sentinel (MAX_HAND=10 -> action 89)!
        if (choice_arg < 0 || choice_arg > MAX_HAND) return false;
        const uint8_t want_cand = (choice_arg == MAX_HAND) ? static_cast<uint8_t>(0xFF) : static_cast<uint8_t>(choice_arg);
        for (int k = 0; k < s.choice.num_candidates && k < MAX_CHOICE_CANDS; ++k) {
            if (s.choice.candidates[k] == want_cand) {
                choice_idx = k;
                break;
            }
        }
        if (choice_idx < 0) return false;
    } else {
        if (choice_arg < 0 || choice_arg >= s.choice.num_candidates) return false;
        choice_idx = choice_arg;
    }

    ChoiceState ch = s.choice;
    s.choice.mode = CHOICE_NONE;
    s.choice.num_candidates = 0;

    if (ch.mode == CHOICE_KNOWLEDGE_CURSE) {
        // KnowledgeDemon 1-of-2 choice: 0 = Disintegration(6+rank), 1 = MindRot(1) / Sloth(3) / WasteAway(1)
        if (choice_idx == 0) {
            int16_t dmg = static_cast<int16_t>(6 + ch.pending_curse_rank);
            apply_power(s.player.powers, PowerId::DISINTEGRATION_POWER, dmg, false);
        } else {
            if (ch.pending_curse_rank == 0) apply_power(s.player.powers, PowerId::MIND_ROT_POWER, 1, false);
            else if (ch.pending_curse_rank == 1) apply_power(s.player.powers, PowerId::SLOTH_POWER, 3, false);
            else apply_power(s.player.powers, PowerId::WASTE_AWAY_POWER, 1, false);
        }
        // P0-5 FIX: in 2P, chain CHOICE_KNOWLEDGE_CURSE to remaining alive player (ch.pending_draw bitmask) before resuming enemy turn!
        if (s.num_players > 1 && ch.pending_draw != 0) {
            const uint8_t next_slot = (ch.pending_draw & 1u) ? 0 : 1;
            const PlayerState& np = get_logical_player(s, next_slot);
            if (!np.is_downed && np.hp > 0) {
                s.choice = ch;
                s.choice.mode = CHOICE_KNOWLEDGE_CURSE;
                s.choice.pending_draw = static_cast<uint8_t>(ch.pending_draw & ~(1u << next_slot));
                s.choice.num_candidates = 2;
                s.choice.candidates[0] = 0;
                s.choice.candidates[1] = 1;
                s.choice_actor_slot = next_slot;
                return true;
            }
        }
        if (s.num_players > 1) set_active_player(s, 0);
        finish_enemy_turn_after(s, ch.pending_enemy_idx + 1);
        return true;
    }

    // ---------- Potion-Originated & Multi-Select Modal Choices ----------
    if (ch.mode == CHOICE_ASHWATER_EXHAUST) {
        uint8_t slot = ch.candidates[choice_idx];
        uint8_t rem_elig = ch.pending_draw;
        uint8_t max_picks = ch.pending_str; // 0 = unlimited (Ashwater), >0 = remaining picks (Purity: 3/5)
        if (slot != 0xFF && slot < s.player.hand.count) {
            CardInstance ex = s.player.hand.remove_at(slot);
            if (rem_elig > 0) rem_elig--;
            if (max_picks > 0) max_picks--;
            exhaust_card(s, ex, false, 0);
            rem_elig = std::min<uint8_t>(rem_elig, std::min<uint8_t>(s.player.hand.count, MAX_HAND));
            bool can_pick_more = (ch.pending_str == 0) || (max_picks > 0);
            if (!check_combat_end(s) && rem_elig > 0 && can_pick_more) {
                s.choice = ch;
                s.choice.mode = CHOICE_ASHWATER_EXHAUST;
                s.choice.pending_draw = rem_elig;
                s.choice.pending_str = max_picks;
                for (uint8_t k = 0; k < rem_elig; ++k) s.choice.candidates[k] = k;
                s.choice.candidates[rem_elig] = 0xFF;
                s.choice.num_candidates = static_cast<uint8_t>(rem_elig + 1);
                return true;
            }
        }
        if (ch.pending_card.id == CardId::NONE) {
            if (!check_combat_end(s)) check_unceasing_top(s, 0);
            return true;
        }
        // Purity finished -> fall through to post-choice card finalization!
    }
    if (ch.mode == CHOICE_GAMBLERS_BREW) {
        uint8_t slot = ch.candidates[choice_idx];
        uint8_t disc_cnt = ch.pending_draw;
        uint8_t batch_start = ch.pending_curse_rank;
        if (slot != 0xFF && slot < s.player.hand.count) {
            CardInstance dc = s.player.hand.remove_at(slot);
            s.player.discard.push_back(dc);
            disc_cnt++;
            if (s.player.hand.count > 0) {
                s.choice = ChoiceState{};
                s.choice.mode = CHOICE_GAMBLERS_BREW;
                s.choice.pending_draw = disc_cnt;
                s.choice.pending_curse_rank = batch_start;
                const uint8_t lim = std::min<uint8_t>(s.player.hand.count, MAX_HAND);
                for (uint8_t k = 0; k < lim; ++k) s.choice.candidates[k] = k;
                s.choice.candidates[lim] = 0xFF;
                s.choice.num_candidates = static_cast<uint8_t>(lim + 1);
                return true;
            }
        }
        if (disc_cnt > 0) {
            finish_discard_batch_from_pile(s, static_cast<int>(batch_start), static_cast<int>(disc_cnt), 0);
        }
        if (!check_combat_end(s)) {
            if ((s.end_turn_flags & 2u) && !(s.end_turn_flags & 1u) && s.choice.mode == CHOICE_NONE) {
                s.end_turn_flags &= static_cast<uint8_t>(~2u);
                s.turn_start_stage = TS_NONE;
                end_player_turn(s);
                return true;
            }
            if (s.turn_start_stage != TS_NONE && s.choice.mode == CHOICE_NONE) advance_player_turn_start(s);
            if (!s.done && s.choice.mode == CHOICE_NONE) check_unceasing_top(s, 0);
        }
        return true;
    }
    if (ch.mode == CHOICE_DISCARD_HAND) {
        uint8_t slot = ch.candidates[choice_idx];
        uint8_t rem = ch.pending_draw;
        uint8_t batch_start = ch.pending_curse_rank;
        if (slot < s.player.hand.count) {
            CardInstance dc = s.player.hand.remove_at(slot);
            s.player.discard.push_back(dc);
            if (rem > 0) rem--;
        } else {
            rem = 0;
        }
        if (rem > 0 && s.player.hand.count > 0) {
            s.choice = ch;
            s.choice.pending_draw = rem;
            const uint8_t lim = std::min<uint8_t>(s.player.hand.count, MAX_HAND);
            for (uint8_t k = 0; k < lim; ++k) s.choice.candidates[k] = k;
            s.choice.num_candidates = lim;
            return true;
        }
        finish_discard_batch_from_pile(s, static_cast<int>(batch_start), 0, 0);
        if (!s.done && ch.pending_str > 0) {
            create_shivs_in_hand(s, ch.pending_str & 0x0F, (ch.pending_str & 0x10) != 0);
        }
        if (ch.pending_card.id == CardId::NONE) {
            if (!check_combat_end(s)) {
                if ((s.end_turn_flags & 2u) && !(s.end_turn_flags & 1u) && s.choice.mode == CHOICE_NONE) {
                    s.end_turn_flags &= static_cast<uint8_t>(~2u);
                    s.turn_start_stage = TS_NONE;
                    end_player_turn(s);
                    return true;
                }
                if (s.turn_start_stage != TS_NONE && s.choice.mode == CHOICE_NONE) advance_player_turn_start(s);
                if (!s.done && s.choice.mode == CHOICE_NONE) check_unceasing_top(s, 0);
            }
            return true;
        }
        // Card-sourced discard choice -> fall through to deferred post-choice card finalization!
    }
    if (ch.mode == CHOICE_ENTROPY_HAND) {
        uint8_t slot = ch.candidates[choice_idx];
        uint8_t rem = ch.pending_draw;
        if (slot < s.player.hand.count) {
            CardId tid = roll_transform_card_in_combat(s, s.player.hand.cards[slot].id);
            s.player.hand.cards[slot] = make_generated_card(s, tid, /*free_this_turn=*/false);
            if (rem > 0) rem--;
        } else {
            rem = 0;
        }
        if (rem > 0) {
            // Remove chosen slot from remaining distinct candidates
            s.choice = ChoiceState{};
            s.choice.mode = CHOICE_ENTROPY_HAND;
            s.choice.pending_draw = rem;
            uint8_t nc = 0;
            for (uint8_t k = 0; k < ch.num_candidates; ++k) {
                if (k != choice_idx && ch.candidates[k] < s.player.hand.count) {
                    s.choice.candidates[nc++] = ch.candidates[k];
                }
            }
            if (nc > 0) {
                s.choice.num_candidates = nc;
                return true;
            }
            s.choice.mode = CHOICE_NONE;
        }
        if (!check_combat_end(s)) {
            if (s.turn_start_stage != TS_NONE && s.choice.mode == CHOICE_NONE) advance_player_turn_start(s);
            if (!s.done && s.choice.mode == CHOICE_NONE) check_unceasing_top(s, 0);
        }
        return true;
    }
    if (ch.mode == CHOICE_LIQUID_MEMORIES) {
        uint8_t dslot = ch.candidates[choice_idx];
        if (dslot < s.player.discard.count && s.player.hand.count < MAX_HAND) {
            CardInstance mv = s.player.discard.remove_at(dslot);
            mv.flags |= CF_FREE_TURN;
            s.player.hand.push_back(mv);
        }
        check_combat_end(s);
        return true;
    }
    if (ch.mode == CHOICE_TOUCH_OF_INSANITY) {
        uint8_t hslot = ch.candidates[choice_idx];
        if (hslot < s.player.hand.count) {
            s.player.hand.cards[hslot].flags |= CF_FREE_COMBAT;
        }
        check_combat_end(s);
        return true;
    }
    if (ch.mode == CHOICE_DROPLET_PRECOG) {
        uint8_t drslot = ch.candidates[choice_idx];
        if (drslot < s.player.draw.count && s.player.hand.count < MAX_HAND) {
            CardInstance mv = s.player.draw.remove_at(drslot);
            s.player.hand.push_back(mv);
        }
        if (ch.pending_card.id == CardId::NONE) {
            check_combat_end(s);
            return true;
        }
        // SecretWeapon / SecretTechnique / SeekerStrike -> fall through to post-choice card finalization!
    }
    if (ch.mode == CHOICE_DISCOVER_CARD) {
        if (choice_idx >= 0 && choice_idx < 3 && ch.candidates[choice_idx] != 0xFF) {
            CardId picked = ch.discover_ids[choice_idx];
            if (picked != CardId::NONE) {
                const bool free_this_turn = (ch.pending_draw == 0); // 0 = Potion/Discovery/Abundance (free), 1 = Toolbox, 2 = Quasar (normal cost)
                CardInstance gen = make_generated_card(s, picked, free_this_turn, /*trigger_gen_hook=*/false);
                if (ch.pending_exhaust & 1) {
                    // Toolbox+Bellows, Abundance, or Quasar+: chosen card is upgraded!
                    upgrade_card_in_place(gen);
                }
                if (s.player.hand.count < MAX_HAND) {
                    s.player.hand.push_back(gen);
                } else if (s.player.discard.count < MAX_PILE) {
                    gen.flags &= static_cast<uint8_t>(~CF_FREE_TURN);
                    gen.star_free_flags &= static_cast<uint8_t>(~SFF_FREE_TURN);
                    s.player.discard.push_back(gen);
                }
                on_card_generated_by_player(s, 0);
            }
        }
        if (ch.pending_card.id != CardId::NONE) {
            // Card-sourced Discover (Discovery / Abundance / Quasar): fall through to deferred finalization!
        } else {
            if (!check_combat_end(s)) {
                if (s.turn_start_stage != TS_NONE && s.choice.mode == CHOICE_NONE) advance_player_turn_start(s);
            }
            return true;
        }
    }

    uint8_t target_slot = ch.candidates[choice_idx];
    if (ch.mode == CHOICE_EXHAUST_HAND) {
        uint8_t rem_tyr = (ch.pending_card.id == CardId::NONE) ? ch.pending_curse_rank : 0;
        uint8_t rem_elig = (rem_tyr > 0 && ch.pending_eff_paid > 0) ? static_cast<uint8_t>(ch.pending_eff_paid) : 0;
        if (target_slot < s.player.hand.count) {
            CardInstance ex = s.player.hand.remove_at(target_slot);
            if (rem_elig > 0) rem_elig--;
            if (rem_tyr > 0) rem_tyr--;
            exhaust_card(s, ex, false, 0);
        } else {
            rem_tyr = 0;
        }
        if (rem_tyr > 0 && !check_combat_end(s)) {
            rem_elig = std::min<uint8_t>(rem_elig, std::min<uint8_t>(s.player.hand.count, MAX_HAND));
            if (rem_elig > 0) {
                s.choice = ch;
                s.choice.mode = CHOICE_EXHAUST_HAND;
                s.choice.pending_curse_rank = rem_tyr;
                s.choice.pending_eff_paid = static_cast<int8_t>(rem_elig);
                for (uint8_t k = 0; k < rem_elig; ++k) s.choice.candidates[k] = k;
                s.choice.num_candidates = rem_elig;
                return true;
            }
        }
        if (ch.pending_draw > 0) draw_cards(s, ch.pending_draw, false, 0);
        if (ch.pending_str > 0) apply_power_ex(s, s.player.powers, PowerId::STRENGTH_POWER, ch.pending_str, true);
        if (ch.pending_card.id == CardId::NONE) {
            // Relic/Power-sourced exhaust (ToastyMittens / Tyranny): resume turn-start continuation!
            if (!check_combat_end(s)) {
                if (s.turn_start_stage != TS_NONE && s.choice.mode == CHOICE_NONE) advance_player_turn_start(s);
                if (!s.done && s.choice.mode == CHOICE_NONE) check_unceasing_top(s, 0);
            }
            return true;
        }
    } else if (ch.mode == CHOICE_UPGRADE_HAND) {
        if (target_slot < s.player.hand.count) {
            upgrade_card_in_place(s.player.hand.cards[target_slot]);
        }
    } else if (ch.mode == CHOICE_HEADBUTT_DISCARD) {
        if (target_slot < s.player.discard.count) {
            CardInstance mv = s.player.discard.remove_at(target_slot);
            if (s.player.draw.count < MAX_PILE) {
                for (int k = s.player.draw.count; k > 0; --k)
                    s.player.draw.cards[k] = s.player.draw.cards[k - 1];
                s.player.draw.cards[0] = mv;
                s.player.draw.count++;
            }
        }
    } else if (ch.mode == CHOICE_HAND_TRICK_SLY) {
        if (target_slot < s.player.hand.count) {
            s.player.hand.cards[target_slot].enchant_flags |= CEF_SLY_TURN;
        }
    } else if (ch.mode == CHOICE_NIGHTMARE_HAND) {
        if (target_slot < s.player.hand.count) {
            store_nightmare_card(s, s.player.hand.cards[target_slot]);
        }
    } else if (ch.mode == CHOICE_FLORESCENCE) {
        if (target_slot < s.player.hand.count) {
            CardInstance ts = make_generated_card(s, CardId::THE_SHOT, /*free_this_turn=*/false);
            if (ch.pending_str != 0) upgrade_card_in_place(ts);
            ensure_arrow_slot_for_shoot(s, CardId::THE_SHOT);
            s.player.hand.cards[target_slot] = ts;
        }
    } else if (ch.mode == CHOICE_KICHANT) {
        const int avail = std::min<int>(static_cast<int>(ch.pending_draw), static_cast<int>(s.player.draw.count));
        if (target_slot < static_cast<uint8_t>(avail)) {
            CardInstance mv = s.player.draw.remove_at(target_slot);
            if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(mv);
            else s.player.discard.push_back(mv);
            CardInstance disc[MAX_HAND];
            int nd = 0;
            for (int k = 0; k < avail - 1 && s.player.draw.count > 0; ++k) {
                disc[nd++] = s.player.draw.pop_front();
            }
            if (nd > 0) discard_cards_batch(s, disc, nd, 0, 0, /*from_hand=*/false);
        }
    } else if (ch.mode == CHOICE_LOCKED_IN) {
        if (target_slot < s.player.draw.count) {
            CardInstance mv = s.player.draw.remove_at(target_slot);
            if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(mv);
            else s.player.discard.push_back(mv);
        }
    } else if (ch.mode == CHOICE_HERMIT_HAND) {
        if (target_slot < s.player.hand.count) {
            CardInstance hc = s.player.hand.remove_at(target_slot);
            if (get_card_meta(hc.id).type == CT_CURSE) {
                exhaust_card(s, hc, false, 0);
            } else {
                discard_cards_batch(s, &hc, 1, 0, 0);
            }
        }
        if (!s.done && ch.pending_draw > 0) draw_cards(s, ch.pending_draw, false, 0);
    } else if (ch.mode == CHOICE_GRAVEBLAST) {
        if (target_slot < s.player.discard.count && s.player.hand.count < MAX_HAND) {
            s.player.hand.push_back(s.player.discard.remove_at(target_slot));
        }
    } else if (ch.mode == CHOICE_DREDGE) {
        uint8_t rem = ch.pending_draw;
        if (target_slot < s.player.discard.count && s.player.hand.count < MAX_HAND) {
            s.player.hand.push_back(s.player.discard.remove_at(target_slot));
            if (rem > 0) rem--;
        } else {
            rem = 0;
        }
        if (rem > 0 && s.player.discard.count > 0 && s.player.hand.count < MAX_HAND) {
            if (rem >= s.player.discard.count) {
                while (s.player.discard.count > 0 && s.player.hand.count < MAX_HAND) {
                    s.player.hand.push_back(s.player.discard.remove_at(0));
                }
            } else {
                s.choice = ch;
                s.choice.mode = CHOICE_DREDGE;
                s.choice.pending_draw = rem;
                const uint8_t lim = std::min<uint8_t>(s.player.discard.count, MAX_CHOICE_CANDS);
                for (uint8_t k = 0; k < lim; ++k) s.choice.candidates[k] = k;
                s.choice.num_candidates = lim;
                return true;
            }
        }
    } else if (ch.mode == CHOICE_CLEANSE) {
        if (target_slot < s.player.draw.count) {
            CardInstance ex = s.player.draw.remove_at(target_slot);
            exhaust_card(s, ex, false, 0);
        }
    } else if (ch.mode == CHOICE_SEANCE) {
        if (target_slot < s.player.draw.count) {
            s.player.draw.cards[target_slot] = make_generated_card(s, CardId::SOUL, /*free_this_turn=*/false);
        }
    } else if (ch.mode == CHOICE_SCULPTING_STRIKE) {
        if (target_slot < s.player.hand.count) {
            s.player.hand.cards[target_slot].flags |= CF_ETHEREAL;
        }
        const uint8_t rem = (ch.pending_draw > 1) ? static_cast<uint8_t>(ch.pending_draw - 1) : 0;
        if (rem > 0 && s.player.hand.count > 0) {
            uint8_t elig[MAX_HAND];
            uint8_t ne = 0;
            for (uint8_t k = 0; k < s.player.hand.count && k < MAX_HAND; ++k) {
                const CardInstance& hc = s.player.hand.cards[k];
                const CardMeta hm = get_card_meta(hc.id);
                const bool has_local_eth = ((hc.flags & CF_ETHEREAL) != 0) ||
                                           (((hm.meta_flags & CMF_ETHEREAL) != 0) && !((hc.flags & CF_UPGRADED) && (hm.meta_flags & CMF_UPG_NO_ETHEREAL)));
                if (!has_local_eth) elig[ne++] = k;
            }
            if (ne <= rem) {
                for (uint8_t k = 0; k < ne; ++k) s.player.hand.cards[elig[k]].flags |= CF_ETHEREAL;
            } else {
                s.choice = ch;
                s.choice.mode = CHOICE_SCULPTING_STRIKE;
                s.choice.pending_draw = rem;
                for (uint8_t k = 0; k < ne; ++k) s.choice.candidates[k] = elig[k];
                s.choice.num_candidates = ne;
                return true;
            }
        }
    } else if (ch.mode == CHOICE_SNAP_RETAIN) {
        if (target_slot < s.player.hand.count) {
            s.player.hand.cards[target_slot].flags |= CF_RETAIN;
        }
    } else if (ch.mode == CHOICE_TRANSFIGURE) {
        if (target_slot < s.player.hand.count) {
            apply_transfigure_to_card(s, s.player.hand.cards[target_slot]);
        }
    } else if (ch.mode == CHOICE_BEGONE) {
        if (target_slot < s.player.hand.count) {
            CardInstance ms = make_generated_card(s, CardId::MINION_STRIKE, /*free_this_turn=*/false, /*trigger_gen_hook=*/false);
            if (ch.pending_str != 0) upgrade_card_in_place(ms);
            s.player.hand.cards[target_slot] = ms;
            on_card_generated_by_player(s, 0);
        }
    } else if (ch.mode == CHOICE_CHARGE) {
        uint8_t rem = ch.pending_draw;
        // Snapshot candidate sort_keys BEFORE firing AfterCardGeneratedForCombat so any draw-pile shift (e.g. Juggernaut+GremlinHorn) remaps safely!
        uint16_t rem_keys[MAX_CHOICE_CANDS];
        uint8_t rem_key_cnt = 0;
        for (uint8_t k = 0; k < ch.num_candidates && k < MAX_CHOICE_CANDS; ++k) {
            if (k != choice_idx && ch.candidates[k] < s.player.draw.count) {
                rem_keys[rem_key_cnt++] = s.player.draw.cards[ch.candidates[k]].sort_key;
            }
        }
        if (target_slot < s.player.draw.count) {
            CardInstance mdb = make_generated_card(s, CardId::MINION_DIVE_BOMB, /*free_this_turn=*/false, /*trigger_gen_hook=*/false);
            if (ch.pending_str != 0) upgrade_card_in_place(mdb);
            s.player.draw.cards[target_slot] = mdb;
            on_card_generated_by_player(s, 0);
            if (rem > 0) rem--;
        } else {
            rem = 0;
        }
        if (rem > 0 && !check_combat_end(s)) {
            s.choice = ch;
            s.choice.mode = CHOICE_CHARGE;
            s.choice.pending_draw = rem;
            uint8_t nc = 0;
            for (uint8_t rk = 0; rk < rem_key_cnt; ++rk) {
                for (uint8_t di = 0; di < s.player.draw.count; ++di) {
                    if (s.player.draw.cards[di].sort_key == rem_keys[rk]) {
                        s.choice.candidates[nc++] = di;
                        break;
                    }
                }
            }
            if (nc > 0) {
                s.choice.num_candidates = nc;
                return true;
            }
            s.choice.mode = CHOICE_NONE;
        }
    } else if (ch.mode == CHOICE_GUARDS) {
        if (target_slot != 0xFF && target_slot < s.player.hand.count) {
            uint16_t rem_keys[MAX_HAND];
            uint8_t rem_key_cnt = 0;
            for (uint8_t k = 0; k < ch.num_candidates && k < MAX_CHOICE_CANDS; ++k) {
                uint8_t ck = ch.candidates[k];
                if (ck == 0xFF) continue;
                if (k != choice_idx && ck < s.player.hand.count && rem_key_cnt < MAX_HAND) {
                    rem_keys[rem_key_cnt++] = s.player.hand.cards[ck].sort_key;
                }
            }
            CardInstance msac = make_generated_card(s, CardId::MINION_SACRIFICE, /*free_this_turn=*/false, /*trigger_gen_hook=*/false);
            if (ch.pending_str != 0) upgrade_card_in_place(msac);
            s.player.hand.cards[target_slot] = msac;
            on_card_generated_by_player(s, 0);
            if (!check_combat_end(s)) {
                s.choice = ch;
                s.choice.mode = CHOICE_GUARDS;
                uint8_t nc = 0;
                for (uint8_t rk = 0; rk < rem_key_cnt; ++rk) {
                    for (uint8_t hi = 0; hi < s.player.hand.count && hi < MAX_HAND; ++hi) {
                        if (s.player.hand.cards[hi].sort_key == rem_keys[rk]) {
                            s.choice.candidates[nc++] = hi;
                            break;
                        }
                    }
                }
                if (nc > 0) {
                    s.choice.candidates[nc++] = 0xFF;
                    s.choice.num_candidates = nc;
                    return true;
                }
                s.choice.mode = CHOICE_NONE;
            }
        }
    } else if (ch.mode == CHOICE_PUT_ON_TOP_HAND) {
        if (target_slot < s.player.hand.count) {
            CardInstance mv = s.player.hand.remove_at(target_slot);
            if (s.player.draw.count < MAX_PILE) {
                for (int k = s.player.draw.count; k > 0; --k)
                    s.player.draw.cards[k] = s.player.draw.cards[k - 1];
                s.player.draw.cards[0] = mv;
                s.player.draw.count++;
            }
        }
    } else if (ch.mode == CHOICE_HEIRLOOM_HAMMER) {
        if (target_slot < s.player.hand.count) {
            CardInstance clone = s.player.hand.cards[target_slot];
            clone.sort_key = s.next_sort_key++;
            clone.deck_slot = 0xFF;
            clone.enchant_flags &= static_cast<uint8_t>(~CEF_PLAYED_TURN);
            if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(clone);
            else if (s.player.discard.count < MAX_PILE) s.player.discard.push_back(clone);
            on_card_generated_by_player(s, 0);
        }
    } else if (ch.mode == CHOICE_DECISIONS_DECISIONS) {
        if (target_slot < s.player.hand.count) {
            CardInstance sel = s.player.hand.remove_at(target_slot);
            const uint16_t sel_sk = sel.sort_key;
            for (int rep_d = 0; rep_d < 3 && !s.done && s.player.hp > 0; ++rep_d) {
                if (rep_d > 0) {
                    if (!remove_card_by_sort_key_any_pile(s, sel_sk, sel, /*include_exhaust=*/true)) break;
                }
                CardMeta sm = get_card_meta(sel.id);
                sm.type = get_effective_card_type(sel, sm);
                sm.target = get_combat_card_target(s, sel, sm);
                int rt = (sm.target == TT_ANY_ENEMY) ? pick_random_alive_enemy(s) : 0;
                if (sm.target == TT_ANY_ENEMY && rt < 0) {
                    s.player.discard.push_back(sel);
                    break;
                }
                execute_card_play(s, sel, rt, /*is_auto_play=*/true, /*force_exhaust=*/false, calc_auto_play_x(s, sel), 1, -1, false, 0);
                if (check_combat_end(s) || (s.end_turn_flags & 2u)) break;
                if (s.choice.mode != CHOICE_NONE) {
                    // Selected Skill opened a modal choice: attach remaining auto-plays to its choice & defer DecisionsDecisions!
                    s.choice.pending_replays_left = static_cast<uint8_t>(std::min<int>(20, static_cast<int>(s.choice.pending_replays_left) + (2 - rep_d)));
                    if (s.eidolon_fin_cnt < 4 && ch.pending_card.id != CardId::NONE) {
                        s.eidolon_owner_slot = s.actor_slot & 1u;
                        auto& ef = s.eidolon_fin_stack[s.eidolon_fin_cnt++];
                        ef = CombatState::DeferredCardFinish{};
                        ef.rem_cnt = 0;
                        ef.card = ch.pending_card;
                        ef.should_exhaust = (ch.pending_exhaust & 1u) ? 1 : 0;
                        ef.rep_juggling = ch.pending_rep_juggling;
                        ef.is_dupe = (ch.pending_is_dupe != 0 || (ch.pending_exhaust & 0x80u) != 0) ? 1 : 0;
                        ef.is_auto_play = ch.pending_is_auto_play;
                        ef.rebound_active = ch.pending_rebound_active;
                        ef.nostalgia_active = ch.pending_nostalgia_active;
                        ef.target_idx = ch.pending_target_idx;
                        ef.target_died = ch.pending_target_died;
                        ef.replays_left = ch.pending_replays_left;
                        ef.x_energy = ch.pending_x_energy;
                        ef.eff_paid = ch.pending_eff_paid;
                        ef.rupture_str = ch.pending_rupture_str;
                        ef.afterimage = ch.pending_afterimage;
                        ef.serpent = ch.pending_serpent;
                        ef.play_ordinal = ch.pending_play_ordinal;
                        ef.stretch_tracked = ch.pending_stretch_tracked;
                        ef.encore_tracked = ch.pending_encore_tracked;
                        ef.stars_spent = ch.pending_stars_spent;
                        ef.monologue_cnt = ch.pending_monologue_cnt;
                        ef.storm = ch.pending_storm;
                        ef.subroutine = ch.pending_subroutine;
                        for (int i = 0; i < MAX_ENEMIES; ++i) {
                            ef.strangle[i] = ch.pending_strangle[i];
                            ef.oblivion[i] = ch.pending_oblivion[i];
                        }
                    }
                    return true;
                }
            }
        }
    } else if (ch.mode == CHOICE_FOREGONE_CONCLUSION) {
        uint8_t rem = ch.pending_draw;
        if (target_slot < s.player.draw.count) {
            CardInstance mv = s.player.draw.remove_at(target_slot);
            if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(mv);
            else if (s.player.discard.count < MAX_PILE) s.player.discard.push_back(mv);
            if (rem > 0) rem--;
        } else {
            rem = 0;
        }
        if (rem > 0 && s.player.draw.count > 0) {
            const int dcnt = static_cast<int>(s.player.draw.count);
            if (rem >= dcnt) {
                while (s.player.draw.count > 0) {
                    CardInstance mv = s.player.draw.pop_front();
                    if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(mv);
                    else if (s.player.discard.count < MAX_PILE) s.player.discard.push_back(mv);
                }
            } else {
                uint8_t idx[MAX_PILE];
                for (int i = 0; i < dcnt; ++i) idx[i] = static_cast<uint8_t>(i);
                std::sort(idx, idx + dcnt, [&](uint8_t a, uint8_t b) {
                    return canonical_draw_card_less(s.player.draw.cards[a], s.player.draw.cards[b]);
                });
                s.choice = ChoiceState{};
                s.choice.mode = CHOICE_FOREGONE_CONCLUSION;
                s.choice.pending_draw = rem;
                uint8_t lim = static_cast<uint8_t>(std::min<int>(MAX_CHOICE_CANDS, dcnt));
                for (uint8_t k = 0; k < lim; ++k) s.choice.candidates[k] = idx[k];
                s.choice.num_candidates = lim;
                return true;
            }
        }
        if (!check_combat_end(s)) {
            if (s.turn_start_stage != TS_NONE && s.choice.mode == CHOICE_NONE) advance_player_turn_start(s);
            if (!s.done && s.choice.mode == CHOICE_NONE) check_unceasing_top(s, 0);
        }
        return true;
    } else if (ch.mode == CHOICE_SCAVENGE) {
        if (target_slot < s.player.hand.count) {
            CardInstance ec = s.player.hand.remove_at(target_slot);
            exhaust_card(s, ec, false, 0);
        }
        if (!s.done && ch.pending_str > 0) {
            apply_power_ex(s, s.player.powers, PowerId::ENERGY_NEXT_TURN_POWER, ch.pending_str, true, false, 0);
        }
    } else if (ch.mode == CHOICE_HOLOGRAM) {
        if (target_slot < s.player.discard.count && s.player.hand.count < MAX_HAND) {
            s.player.hand.push_back(s.player.discard.remove_at(target_slot));
        }
    } else if (ch.mode == CHOICE_TUTOR) {
        // Tutor (2P): move chosen card from ally's draw pile -> ally's hand (or discard if full)!
        if (s.num_players > 1 && target_slot < s.ally.draw.count) {
            CardInstance tc = s.ally.draw.remove_at(target_slot);
            if (s.ally.hand.count < MAX_HAND) s.ally.hand.push_back(tc);
            else if (s.ally.discard.count < MAX_PILE) s.ally.discard.push_back(tc);
        }
    }

    // Unified deferred Enchantment.OnPlay (incl. INKY) + AfterCardPlayed hooks for ALL card-sourced modal choices!
    const bool is_dupe_choice = (ch.pending_is_dupe != 0) || ((ch.pending_exhaust & 0x80u) != 0);
    const bool do_exhaust_choice = (ch.mode == CHOICE_DISCOVER_CARD)
        ? ((ch.pending_exhaust & 2u) != 0)
        : ((ch.pending_exhaust & 1u) != 0);

    auto resume_eidolon_queue_and_finish = [&]() noexcept {
        while (!s.done && s.player.hp > 0 && s.choice.mode == CHOICE_NONE && s.eidolon_fin_cnt > 0 &&
               (s.num_players <= 1 || s.eidolon_owner_slot == (s.actor_slot & 1u))) {
            auto& top = s.eidolon_fin_stack[s.eidolon_fin_cnt - 1];
            if (top.rem_cnt > 0 && s.eidolon_rem_cnt > 0) {
                s.eidolon_rem_cnt--;
                top.rem_cnt--;
                uint16_t rk = s.eidolon_rem_keys[s.eidolon_rem_cnt];
                CardId rid = s.eidolon_rem_ids[s.eidolon_rem_cnt];
                int found = -1;
                for (int i = 0; i < s.player.exhaust.count; ++i) {
                    if (s.player.exhaust.cards[i].sort_key == rk && s.player.exhaust.cards[i].id == rid) {
                        found = i;
                        break;
                    }
                }
                if (found < 0) continue;
                CardInstance ec = s.player.exhaust.cards[found];
                CardMeta em = get_card_meta(ec.id);
                em.type = get_effective_card_type(ec, em);
                em.target = get_combat_card_target(s, ec, em);
                int rt = (em.target == TT_ANY_ENEMY) ? pick_random_alive_enemy(s) : 0;
                if (em.target == TT_ANY_ENEMY && rt < 0) continue;
                s.player.exhaust.remove_at(found);
                execute_card_play(s, ec, rt, /*is_auto_play=*/true, /*force_exhaust=*/false, calc_auto_play_x(s, ec), 1, -1, false, 0, /*allow_auto_choice=*/!(s.end_turn_flags & 1u));
                if (check_combat_end(s)) return;
                continue;
            }
            CombatState::DeferredCardFinish ef = s.eidolon_fin_stack[--s.eidolon_fin_cnt];
            CardMeta em = get_card_meta(ef.card.id);
            em.type = get_effective_card_type(ef.card, em);
            em.target = get_combat_card_target(s, ef.card, em);
            const bool prev_ic = (s.player.relic_flags2 & RRF2_IN_CARD_PLAY) != 0;
            s.player.relic_flags2 |= RRF2_IN_CARD_PLAY;
            finish_single_card_play_after_onplay(
                s, ef.card, em, static_cast<int>(ef.target_idx),
                ef.target_died != 0, ef.afterimage, ef.serpent,
                ef.strangle, ef.rep_juggling != 0, ef.is_dupe != 0,
                ef.rupture_str, 0, ef.play_ordinal,
                ef.stretch_tracked != 0, ef.encore_tracked != 0,
                ef.oblivion, static_cast<int>(ef.eff_paid),
                static_cast<int>(ef.stars_spent), ef.is_auto_play != 0,
                ef.replays_left == 0, ef.monologue_cnt, ef.storm, ef.subroutine, ef.melody_snap);
            if (s.player.relic_flags2 & RRF2_UNSETTLING_LAMP_ACT) {
                s.player.relic_flags2 &= static_cast<uint8_t>(~RRF2_UNSETTLING_LAMP_ACT);
                s.player.relic_flags2 |= RRF2_UNSETTLING_LAMP_USD;
            }
            if (!prev_ic) s.player.relic_flags2 &= static_cast<uint8_t>(~RRF2_IN_CARD_PLAY);
            if (check_combat_end(s)) return;
            if (ef.replays_left > 0) {
                execute_card_play_replays(
                    s, ef.card, static_cast<int>(ef.target_idx),
                    ef.is_auto_play != 0, static_cast<int>(ef.x_energy), 0,
                    static_cast<int>(ef.eff_paid), ef.is_dupe != 0,
                    static_cast<int>(ef.replays_left), ef.should_exhaust != 0,
                    ef.rebound_active != 0, ef.nostalgia_active != 0,
                    static_cast<int>(ef.stars_spent), ef.feral_return != 0);
            } else if (ef.is_dupe) {
                if (ef.rupture_str > 0 && !s.done && s.player.hp > 0) {
                    apply_power_ex(s, s.player.powers, PowerId::STRENGTH_POWER, ef.rupture_str, true, false, 0);
                }
            } else {
                const bool ef_feral = (ef.feral_return != 0);
                const bool ef_ball_pass = (ef.card.id == CardId::THE_BALL && s.num_players > 1 && !s.ally.is_downed && s.ally.hp > 0);
                bool put_top = false;
                if (!ef_feral && em.type != CT_POWER && !ef.should_exhaust && !ef_ball_pass &&
                    ef.card.id != CardId::PARTICLE_WALL && ef.card.id != CardId::SHINING_STRIKE) {
                    if (ef.rebound_active) {
                        int16_t reb = s.player.powers.get(PowerId::REBOUND_POWER);
                        if (reb > 0) {
                            s.player.powers.set(PowerId::REBOUND_POWER, static_cast<int16_t>(reb - 1));
                            put_top = true;
                        }
                    }
                    if (!put_top && ef.nostalgia_active) put_top = true;
                }
                finish_card_destination(s, ef.card, ef.should_exhaust != 0, ef.rupture_str, 0, put_top, ef_feral);
            }
        }
        if (s.done) {
            s.eidolon_rem_cnt = 0;
            s.eidolon_fin_cnt = 0;
        }
    };

    if (ch.pending_has_deferred_after && ch.pending_card.id != CardId::NONE) {
        CardMeta pm = get_card_meta(ch.pending_card.id);
        pm.type = get_effective_card_type(ch.pending_card, pm);
        pm.target = get_combat_card_target(s, ch.pending_card, pm);
        // Scope UnsettlingLamp around deferred Enchantment.OnPlay (e.g. Inky on choice cards!)
        const bool prev_in_card = (s.player.relic_flags2 & RRF2_IN_CARD_PLAY) != 0;
        s.player.relic_flags2 |= RRF2_IN_CARD_PLAY;
        finish_single_card_play_after_onplay(
            s, ch.pending_card, pm, static_cast<int>(ch.pending_target_idx),
            ch.pending_target_died != 0, ch.pending_afterimage, ch.pending_serpent,
            ch.pending_strangle, ch.pending_rep_juggling != 0, is_dupe_choice,
            ch.pending_rupture_str, 0, ch.pending_play_ordinal,
            ch.pending_stretch_tracked != 0, ch.pending_encore_tracked != 0,
            ch.pending_oblivion, static_cast<int>(ch.pending_eff_paid),
            static_cast<int>(ch.pending_stars_spent), (ch.pending_is_auto_play & 1u) != 0,
            ch.pending_replays_left == 0, ch.pending_monologue_cnt, ch.pending_storm, ch.pending_subroutine, ch.pending_melody_snap);
        if (s.player.relic_flags2 & RRF2_UNSETTLING_LAMP_ACT) {
            s.player.relic_flags2 &= static_cast<uint8_t>(~RRF2_UNSETTLING_LAMP_ACT);
            s.player.relic_flags2 |= RRF2_UNSETTLING_LAMP_USD;
        }
        if (!prev_in_card) s.player.relic_flags2 &= static_cast<uint8_t>(~RRF2_IN_CARD_PLAY);
        if (check_combat_end(s)) return true;
        // If Burst / Duplicator / Spiral still has remaining replays on this card, continue cleanly!
        if (ch.pending_replays_left > 0 && !s.done) {
            execute_card_play_replays(
                s, ch.pending_card, static_cast<int>(ch.pending_target_idx),
                (ch.pending_is_auto_play & 1u) != 0, static_cast<int>(ch.pending_x_energy), 0,
                static_cast<int>(ch.pending_eff_paid), is_dupe_choice,
                static_cast<int>(ch.pending_replays_left), do_exhaust_choice,
                ch.pending_rebound_active != 0, ch.pending_nostalgia_active != 0,
                static_cast<int>(ch.pending_stars_spent), ch.pending_feral_return != 0,
                /*defer_end_turn_drain=*/false, (ch.pending_is_auto_play & 2u) != 0);
            resume_eidolon_queue_and_finish();
            if (!s.done && s.choice.mode == CHOICE_NONE) check_unceasing_top(s, 0);
            if ((s.end_turn_flags & 2u) && !(s.end_turn_flags & 1u) && !s.done && s.choice.mode == CHOICE_NONE) {
                s.end_turn_flags &= static_cast<uint8_t>(~2u);
                end_player_turn(s);
            }
            return true;
        }
    }

    if (is_dupe_choice) {
        if (ch.pending_rupture_str > 0 && !s.done && s.player.hp > 0) {
            apply_power_ex(s, s.player.powers, PowerId::STRENGTH_POWER, ch.pending_rupture_str, true, false, 0);
        }
    } else {
        const bool feral_return = (ch.pending_feral_return != 0);
        bool put_on_draw_top = false;
        {
            const CardMeta pm = get_card_meta(ch.pending_card.id);
            const CardType pt = get_effective_card_type(ch.pending_card, pm);
            const bool ch_ball_pass = (ch.pending_card.id == CardId::THE_BALL && s.num_players > 1 && !s.ally.is_downed && s.ally.hp > 0);
            if (!feral_return && pt != CT_POWER && !do_exhaust_choice && !ch_ball_pass &&
                ch.pending_card.id != CardId::PARTICLE_WALL && ch.pending_card.id != CardId::SHINING_STRIKE) {
                if (ch.pending_rebound_active) {
                    int16_t reb = s.player.powers.get(PowerId::REBOUND_POWER);
                    if (reb > 0) {
                        s.player.powers.set(PowerId::REBOUND_POWER, static_cast<int16_t>(reb - 1));
                        put_on_draw_top = true;
                    }
                }
                if (!put_on_draw_top && ch.pending_nostalgia_active) {
                    put_on_draw_top = true;
                }
            }
        }
        finish_card_destination(s, ch.pending_card, do_exhaust_choice, ch.pending_rupture_str, 0, put_on_draw_top, feral_return);
    }
    resume_eidolon_queue_and_finish();
    if (!s.done && s.choice.mode == CHOICE_NONE) check_unceasing_top(s, 0);
    if ((s.end_turn_flags & 2u) && !(s.end_turn_flags & 1u) && !s.done && s.choice.mode == CHOICE_NONE) {
        s.end_turn_flags &= static_cast<uint8_t>(~2u);
        end_player_turn(s);
    }
    return true;
}

inline bool step_first_legal_choice(CombatState& s) noexcept {
    if (s.done || s.choice.mode == CHOICE_NONE || s.choice.num_candidates == 0) return false;
    if (is_hand_choice_mode(s.choice.mode)) {
        uint8_t c0 = s.choice.candidates[0];
        return step_choice_action(s, (c0 == 0xFF) ? MAX_HAND : static_cast<int>(c0));
    }
    return step_choice_action(s, 0);
}

// Unified action execution:
//   0        = End Turn
//   1..60    = Play card i = (action - 1) / 6, target t = (action - 1) % 6
//   61..78   = Use potion slot = (action - 61) / 6 (0..2), target t = (action - 61) % 6 (0..5)
//   79..94   = Resolve mid-combat Choice (hand choices: 79+hand_slot & 89=Done; non-hand: 79+k)
//   100..111 = Use potion slot = 3 + (action - 100) / 6 (3..4), target t = (action - 100) % 6 (0..5) [v2.3]
inline bool step_action(CombatState& s, int action) noexcept {
    if (s.done) return false;
    if (s.choice.mode != CHOICE_NONE) {
        if (action >= 79 && action < 79 + MAX_CHOICE_CANDS) {
            return step_choice_action(s, action - 79);
        }
        return false;
    }
    if (action == 0) {
        end_player_turn(s);
        return true;
    }
    if (action >= 1 && action <= 60) {
        int hand_idx = (action - 1) / 6;
        int tgt_idx  = (action - 1) % 6;
        return play_card(s, hand_idx, tgt_idx);
    }
    if (action >= 61 && action <= 78) {
        int slot_idx = (action - 61) / 6;
        int tgt_idx  = (action - 61) % 6;
        return use_potion(s, slot_idx, tgt_idx);
    }
    if (action >= 100 && action <= 111) {
        int slot_idx = 3 + (action - 100) / 6;
        int tgt_idx  = (action - 100) % 6;
        return use_potion(s, slot_idx, tgt_idx);
    }
    return false;
}

// Extended combat action dispatcher supporting slots 5..9 (env_action 420..449) and un-truncated choices (300..347).
inline bool step_combat_env_action(CombatState& s, int32_t env_action) noexcept {
    if (s.done) return false;
    if (s.choice.mode != CHOICE_NONE) {
        if (env_action >= 300 && env_action < 300 + MAX_CHOICE_CANDS) {
            return step_choice_action(s, env_action - 300);
        }
        if (env_action >= 79 && env_action < 79 + MAX_CHOICE_CANDS) {
            return step_choice_action(s, env_action - 79);
        }
        return false;
    }
    if (env_action >= 420 && env_action < 420 + (MAX_POTIONS - 5) * 6) {
        int slot_idx = 5 + (env_action - 420) / 6;
        int tgt_idx  = (env_action - 420) % 6;
        return use_potion(s, slot_idx, tgt_idx);
    }
    return step_action(s, std::clamp(env_action, 0, MAX_COMBAT_ACTIONS - 1));
}

// Initialize a standalone combat for RL training or fixed-seed evaluation
// Samples extra cards from ALL 85 singleplayer Ironclad cards!
inline float compute_enemy_dmg_pct(const CombatState& s) noexcept {
    if (s.enemy_total_max_hp <= 0) return 0.0f;
    int32_t rem = 0;
    for (int i = 0; i < s.num_enemies; ++i) {
        if (s.enemies[i].alive) rem += s.enemies[i].hp;
    }
    return std::clamp(1.0f - static_cast<float>(rem) / static_cast<float>(s.enemy_total_max_hp), 0.0f, 1.0f);
}

inline void init_custom_deck_combat_ex(
    CombatState& s,
    uint64_t seed_val,
    int enc_idx,
    int player_hp,
    int player_max_hp,
    int max_energy,
    const int32_t* card_ids,
    const uint8_t* card_upgs,
    int deck_len,
    uint64_t relic_lo,
    uint64_t relic_hi,
    uint16_t init_relic_flags = 0,
    uint8_t potions_held = 0,
    const uint16_t* card_enchs = nullptr,
    uint8_t ascension = 0,
    const int16_t* card_miscs = nullptr,
    bool auto_begin_turn = true) noexcept
{
    std::memset(&s, 0, sizeof(CombatState));
    s.ascension = std::min<uint8_t>(10, ascension);
    s.next_sort_key = 100;
    s.shuffle_rng.seed(seed_val);
    s.combat_rng.seed(seed_val ^ 0xA0761D6478BD642FULL);
    s.monster_ai_rng.seed(seed_val ^ 0xE7037ED1A0B428DBULL);
    s.target_rng.seed(seed_val ^ 0x8EBC6AF09C88C6E3ULL);
    s.card_select_rng.seed(seed_val ^ 0x589965CC75374CC3ULL);

    enc_idx = std::clamp(enc_idx, 0, kNumExactEncounters - 1);
    const ExactEncounterDef& ee = kExactEncounters[enc_idx];
    s.use_extracted_enc = 1;
    s.extracted_enc_idx = static_cast<uint8_t>(enc_idx);
    s.act_num = ee.act;
    s.encounter_type = static_cast<uint8_t>(ee.act - 1);

    auto& p = s.player;
    p.max_hp = static_cast<int16_t>(std::max(1, player_max_hp));
    p.hp = static_cast<int16_t>(std::clamp(player_hp, 1, static_cast<int>(p.max_hp)));
    s.start_hp = p.hp;
    p.max_energy = static_cast<int8_t>(std::clamp(max_energy, 1, 10));
    p.relic_mask = relic_lo;
    p.relic_mask2 = relic_hi;
    p.relic_flags = init_relic_flags;
    p.potions_held_count = potions_held;
    p.potion_slots = (s.ascension >= 4)
        ? ((relic_hi & RF2_POTION_BELT) ? 4 : 2)
        : ((relic_hi & RF2_POTION_BELT) ? 5 : 3);
    if (ee.room_type == 2) p.relic_flags |= RRF_IS_ELITE_ROOM;
    else if (ee.room_type == 3) p.relic_flags |= RRF_IS_BOSS_ROOM;
    if (relic_hi & RF2_BREAD) p.relic_flags |= RRF_BREAD_ACTIVE;

    if ((relic_lo & RF_BLACK_BLOOD) || p.character != CHAR_IRONCLAD) {
        p.relic_count = 0;
        p.relics[0] = RelicId::NONE;
    } else {
        p.relics[0] = RelicId::BURNING_BLOOD;
        p.relic_count = 1;
    }

    uint16_t sk = 1;
    int lim = std::min<int>(deck_len, MAX_PILE);
    for (int i = 0; i < lim; ++i) {
        CardId cid = static_cast<CardId>(card_ids[i]);
        CardInstance ci{};
        ci.id = cid;
        ci.sort_key = sk++;
        ci.cost_override = -1;
        ci.deck_slot = static_cast<uint8_t>(i < 255 ? i : 255);
        const CardMeta m = get_card_meta(cid);
        bool upg = (card_upgs && card_upgs[i]);
        if ((m.meta_flags & CMF_EXHAUST) && !(upg && (m.meta_flags & CMF_UPG_NO_EXHAUST))) ci.flags |= CF_EXHAUST;
        if ((m.meta_flags & CMF_ETHEREAL) && !(upg && (m.meta_flags & CMF_UPG_NO_ETHEREAL))) ci.flags |= CF_ETHEREAL;
        if (m.meta_flags & CMF_INNATE) ci.flags |= CF_INNATE;
        if (m.meta_flags & CMF_RETAIN) ci.flags |= CF_RETAIN;
        if (upg) {
            ci.flags |= CF_UPGRADED;
            if (m.meta_flags & CMF_UPG_INNATE) ci.flags |= CF_INNATE;
            if (m.meta_flags & CMF_UPG_RETAIN) ci.flags |= CF_RETAIN;
        }
        if (card_enchs && card_enchs[i] != 0) {
            unpack_card_enchant(ci, card_enchs[i]);
        }
        if (card_miscs && card_miscs[i] != 0) {
            ci.misc = card_miscs[i];
        }
        if (is_shoot_card(cid) && p.arrow_slots_total == 0) {
            p.arrow_slots_total = 1;
            p.arrow_slots_avail = 1;
        }
        p.draw.push_back(ci);
    }
    if (p.character == CHAR_FOOL && p.arrow_slots_total == 0) {
        p.arrow_slots_total = 1;
        p.arrow_slots_avail = 1;
    }

    s.shuffle_rng.unstable_shuffle(p.draw.cards, p.draw.count);
    std::stable_partition(p.draw.cards, p.draw.cards + p.draw.count,
                          [](const CardInstance& c) { return (c.flags & CF_INNATE) != 0; });

    spawn_exact_encounter(s, enc_idx);
    int16_t tot_ehp = 0;
    for (int i = 0; i < s.num_enemies; ++i) tot_ehp = static_cast<int16_t>(std::min<int32_t>(30000, tot_ehp + s.enemies[i].max_hp));
    s.enemy_total_max_hp = tot_ehp;

    if (auto_begin_turn) {
        begin_player_turn(s);
    }
}

// ============================================================================
// 2-Player Co-op Simultaneous/Interleaved Combat Coordinator
// ============================================================================
constexpr int32_t ACT_EXT_COMBAT_POT_ALLY_START = 480; // 480..489: use AnyPlayer potion slot 0..9 on alive ally
constexpr int32_t COOP_ACT_PLAYER_STRIDE        = 512; // joint_act = (slot * 512) + local_act

inline void begin_round_2p(CombatState& s) noexcept {
    if (s.done || s.num_players <= 1) return;
    s.round_num++;
    s.pending_turn_start_p1 = 0;
    s.active_turn_mask = 3; // P0-3: both players participate in normal round!
    // P0-4, R4 P0-3, R5 P1-2 & P1-5 FIX: Side-wide Phase-A reset of block, turn_num, per-turn counters,
    // DRAW_CARDS_NEXT_TURN_POWER snapshot, and base energy on BOTH alive players BEFORE starting P0 so
    // P0's turn-start Block/EnergySurge/Plot/Constellation/HuddleUp/ImitationLearning never get wiped or prematurely consumed by P1!
    for (uint8_t ps = 0; ps < 2; ++ps) {
        set_active_player(s, ps);
        const bool alive_p = (!s.player.is_downed && s.player.hp > 0);
        if (alive_p) {
            reset_player_turn_start_base_2p(s);
        } else {
            s.player.is_player_turn = 1;
            s.player.ready_to_end_turn = 1;
        }
    }
    set_active_player(s, 0);

    // P0-1 FIX: Reset per-round enemy trackers, roll next enemy moves/intents in exact turn_order,
    // and trigger enemy RampartPower ONCE per round before starting P0 and P1 player turns!
    {
        int ord_idx[MAX_ENEMIES];
        int ord_cnt = 0;
        for (int i = 0; i < s.num_enemies; ++i) {
            s.enemies[i].hit_this_turn = 0;
            s.enemies[i].hp_lost_this_turn = 0;
            s.enemies[i].atk_hits_taken_turn = 0;
            s.enemies[i].atk_hits_taken_by_slot[0] = 0;
            s.enemies[i].atk_hits_taken_by_slot[1] = 0;
            s.enemies[i].osty_atk_hits_turn = 0;
            s.enemies[i].knockdown_by_slot[0] = 0;
            s.enemies[i].knockdown_by_slot[1] = 0;
            s.enemies[i].flanking_by_slot[0] = 0;
            s.enemies[i].flanking_by_slot[1] = 0;
            s.enemies[i].knockdown_flanking_mult[0] = 1;
            s.enemies[i].knockdown_flanking_mult[1] = 1;
            s.enemies[i].flags2 &= static_cast<uint8_t>(~EF2_SPAWNED_THIS_TURN);
            if (s.enemies[i].alive || (s.enemies[i].flags & EF_REVIVING) || (s.enemies[i].flags2 & EF2_DEAD_SEGMENT)) {
                ord_idx[ord_cnt++] = i;
            }
        }
        std::stable_sort(ord_idx, ord_idx + ord_cnt, [&s](int a, int b) {
            return s.enemies[a].turn_order < s.enemies[b].turn_order;
        });
        for (int k = 0; k < ord_cnt; ++k) {
            int i = ord_idx[k];
            if (s.enemies[i].stunned) {
                s.enemies[i].intent_type = INTENT_UNKNOWN;
                s.enemies[i].intent_dmg = 0;
                s.enemies[i].intent_hits = 0;
            } else {
                enemy_roll_next_move(s, i, s.round_num == 1);
            }
        }
        // Enemy RampartPower (LivingShield -> TurretOperator block at start of player round)
        for (int i = 0; i < s.num_enemies; ++i) {
            if (!s.enemies[i].alive) continue;
            int16_t ramp = s.enemies[i].powers.get(PowerId::RAMPART_POWER);
            if (ramp > 0) {
                for (int j = 0; j < s.num_enemies; ++j) {
                    if (s.enemies[j].alive && s.enemies[j].id == MonsterId::TURRET_OPERATOR) {
                        s.enemies[j].block = static_cast<int16_t>(std::min<int32_t>(999, s.enemies[j].block + ramp));
                    }
                }
            }
        }
    }

    // Start P0 (if alive); if P0 pauses on a turn-start choice (Toolbox/GamblingChip/ForegoneConclusion),
    // queue P1's turn start via pending_turn_start_p1!
    // R2 P0-2, R3 P0-1/P0-2 & R5 P0-1/P1-2: Guard via monotonic turn_epoch (incl. Enemy Turn!) and preserve TUTOR/KNOWLEDGE_CURSE/ImitationLearning actor!
    s.turn_epoch++;
    const uint32_t start_epoch = s.turn_epoch;
    set_active_player(s, 0);
    if (!s.player.is_downed && s.player.hp > 0) {
        s.end_turn_flags &= static_cast<uint8_t>(~3u);
        begin_player_turn(s, /*is_extra_turn=*/true, /*skip_block_clear=*/true, /*pre_reset_done=*/true);
        if (s.done || s.turn_epoch != start_epoch) return;
        if (s.choice.mode != CHOICE_NONE) {
            if (s.choice.mode != CHOICE_TUTOR && s.choice.mode != CHOICE_KNOWLEDGE_CURSE) s.choice_actor_slot = s.actor_slot;
            s.pending_turn_start_p1 = 1;
            return;
        }
    } else {
        s.player.is_player_turn = 1;
        s.player.ready_to_end_turn = 1;
    }

    set_active_player(s, 1);
    if (!s.player.is_downed && s.player.hp > 0) {
        s.end_turn_flags &= static_cast<uint8_t>(~3u);
        begin_player_turn(s, /*is_extra_turn=*/true, /*skip_block_clear=*/true, /*pre_reset_done=*/true);
        if (s.done || s.turn_epoch != start_epoch) return;
        if (s.choice.mode != CHOICE_NONE) {
            if (s.choice.mode != CHOICE_TUTOR && s.choice.mode != CHOICE_KNOWLEDGE_CURSE) s.choice_actor_slot = s.actor_slot;
            return;
        }
    } else {
        s.player.is_player_turn = 1;
        s.player.ready_to_end_turn = 1;
    }
    set_active_player(s, 0);
    // R2 P0-2: If both players are now downed or ready_to_end_turn (e.g. P0 auto-ended & P1 died), end round immediately!
    if (!s.done && s.choice.mode == CHOICE_NONE &&
        (s.player.is_downed || s.player.hp <= 0 || s.player.ready_to_end_turn) &&
        (s.ally.is_downed || s.ally.hp <= 0 || s.ally.ready_to_end_turn)) {
        end_round_2p(s);
    }
}

inline void end_round_2p(CombatState& s) noexcept {
    if (s.done || s.num_players <= 1) return;
    s.pending_turn_start_p1 = 0; // R4 P0-3: Never leak pending_turn_start_p1 across round / solo Extra-Turn boundaries!
    s.turn_start_stage = TS_NONE; // R6 P0-1: Never leak stale turn_start_stage across round boundaries!
    const uint8_t cur_mask = (s.active_turn_mask != 0) ? s.active_turn_mask : 3u;
    uint8_t extra_mask = 0;
    for (uint8_t ps = 0; ps < 2 && !s.done; ++ps) {
        set_active_player(s, ps);
        if (!(cur_mask & (1u << ps))) {
            // P1-7 FIX: Non-acting partner in a solo Extra Turn still expires side-end ConcoctPower
            // and checks ExtraTurnPower (e.g. granted mid-turn by Ambergris potion)!
            s.player.powers.set(PowerId::CONCOCT_POWER, 0);
            if (!s.player.is_downed && s.player.hp > 0) {
                int16_t extra_t = s.player.powers.get(PowerId::EXTRA_TURN_POWER);
                if (extra_t > 0) {
                    s.player.powers.set(PowerId::EXTRA_TURN_POWER, static_cast<int16_t>(extra_t - 1));
                    extra_mask |= static_cast<uint8_t>(1u << ps);
                }
            }
            continue;
        }
        if (!s.player.is_downed && s.player.hp > 0) {
            bool ex = false;
            s.end_turn_flags &= static_cast<uint8_t>(~3u);
            end_player_side_for_actor(s, ex);
            if (ex && !s.player.is_downed && s.player.hp > 0) extra_mask |= static_cast<uint8_t>(1u << ps);
        }
    }
    if (s.done) return;
    // R2 P1-10, R4 P1-2 & R5 P1-3: Clear enemy OblivionPower (and per-slot stacks) across ALL slots (incl. reviving)!
    for (int i = 0; i < s.num_enemies; ++i) {
        s.enemies[i].powers.set(PowerId::OBLIVION_POWER, 0);
        s.enemies[i].oblivion_by_slot[0] = 0;
        s.enemies[i].oblivion_by_slot[1] = 0;
    }
    if (extra_mask != 0) {
        // Exact PlayersTakingExtraTurn rule: only players in extra_mask take an extra turn; partner stays ready!
        s.active_turn_mask = extra_mask;
        // R2 P1-5: Reset per-turn enemy trackers (incl. atk_hits_taken_by_slot & osty_atk_hits_turn!) ONCE per extra-turn round!
        for (int i = 0; i < s.num_enemies; ++i) {
            s.enemies[i].hit_this_turn = 0;
            s.enemies[i].hp_lost_this_turn = 0;
            s.enemies[i].atk_hits_taken_turn = 0;
            s.enemies[i].atk_hits_taken_by_slot[0] = 0;
            s.enemies[i].atk_hits_taken_by_slot[1] = 0;
            s.enemies[i].osty_atk_hits_turn = 0;
            s.enemies[i].flags2 &= static_cast<uint8_t>(~EF2_SPAWNED_THIS_TURN);
        }
        s.turn_epoch++;
        const uint32_t ex_epoch = s.turn_epoch;
        for (uint8_t ps = 0; ps < 2; ++ps) {
            set_active_player(s, ps);
            const bool taking_ex = ((extra_mask & (1u << ps)) && !s.player.is_downed && s.player.hp > 0);
            if (taking_ex) {
                reset_player_turn_start_base_2p(s);
            } else {
                s.player.ready_to_end_turn = 1;
            }
        }
        for (uint8_t ps = 0; ps < 2 && !s.done; ++ps) {
            set_active_player(s, ps);
            if ((extra_mask & (1u << ps)) && !s.player.is_downed && s.player.hp > 0) {
                s.end_turn_flags &= static_cast<uint8_t>(~3u);
                begin_player_turn(s, /*is_extra_turn=*/true, /*skip_block_clear=*/true, /*pre_reset_done=*/true);
                if (s.done || s.turn_epoch != ex_epoch) return;
                if (s.choice.mode != CHOICE_NONE) {
                    if (s.choice.mode != CHOICE_TUTOR && s.choice.mode != CHOICE_KNOWLEDGE_CURSE) s.choice_actor_slot = s.actor_slot;
                    if (ps == 0 && (extra_mask & 2u)) s.pending_turn_start_p1 = 1;
                    return;
                }
            }
        }
        set_active_player(s, 0);
        if (!s.done && s.choice.mode == CHOICE_NONE &&
            (s.player.is_downed || s.player.hp <= 0 || s.player.ready_to_end_turn) &&
            (s.ally.is_downed || s.ally.hp <= 0 || s.ally.ready_to_end_turn)) {
            end_round_2p(s);
        }
        return;
    }
    s.active_turn_mask = 3;
    set_active_player(s, 0);
    s.end_turn_flags &= static_cast<uint8_t>(~3u);
    start_enemy_turn_and_finish(s);
}

inline bool can_use_potion_on_ally_2p(const CombatState& s, int slot) noexcept {
    if (s.done || s.choice.mode != CHOICE_NONE || !s.potions_enabled) return false;
    if (s.num_players <= 1 || s.ally.is_downed || s.ally.hp <= 0) return false;
    if (slot < 0 || slot >= s.player.potion_slots || slot >= MAX_POTIONS) return false;
    PotionId pid = s.player.potions[slot];
    if (pid == PotionId::NONE || !is_potion_any_player(pid)) return false;
    const PotionMeta pm = get_potion_meta(pid);
    if (!pm.usable_in_combat) return false;
    if (pid == PotionId::ENTROPIC_BREW) {
        if (s.ally.potion_slots <= 0 || (s.ally.relic_mask2 & RF2_SOZU)) return false;
        bool has_empty = false;
        for (int i = 0; i < s.ally.potion_slots && i < MAX_POTIONS; ++i) {
            if (s.ally.potions[i] == PotionId::NONE) { has_empty = true; break; }
        }
        if (!has_empty) return false;
    }
    if ((pid == PotionId::ASHWATER || pid == PotionId::GAMBLERS_BREW) && s.ally.hand.count == 0) return false;
    if (pid == PotionId::TOUCH_OF_INSANITY) {
        // R2 P1-12: Mirror exact use_potion:14194-14213 eligibility on s.ally!
        bool any_pos = false;
        const PlayerState& ap = s.ally;
        const bool a_corrupt = (ap.powers.get(PowerId::CORRUPTION_POWER) > 0);
        const bool a_free_atk = (ap.powers.get(PowerId::FREE_ATTACK_POWER) > 0);
        const bool a_free_skl = (ap.powers.get(PowerId::FREE_SKILL_POWER) > 0);
        const int16_t a_tangled = ap.powers.get(PowerId::TANGLED_POWER);
        const int16_t a_borrowed = ap.powers.get(PowerId::BORROWED_TIME_POWER);
        const bool a_ensemble = (!s.player.is_downed && s.player.hp > 0 && s.player.powers.get(PowerId::ENSEMBLE_POWER) > 0);
        for (int i = 0; i < ap.hand.count; ++i) {
            const auto& hc = ap.hand.cards[i];
            const CardMeta hm = get_card_meta(hc.id);
            const CardType ht = get_effective_card_type(hc, hm);
            if (!(hm.meta_flags & CMF_XCOST) && is_card_playable_type(hc.id, ht)) {
                int upg_red = ((hc.flags & CF_UPGRADED) != 0)
                    ? ((hm.meta_flags & CMF_UPG_COST2) ? 2 : ((hm.meta_flags & CMF_UPG_COST1) ? 1 : 0)) : 0;
                int base_c = (hc.cost_override >= 0) ? hc.cost_override
                           : ((hc.enchant_id == static_cast<uint8_t>(EnchantId::TEZCATARAS_EMBER)) ? 0
                              : std::max(0, static_cast<int>(hm.cost) - upg_red));
                base_c = std::max(0, base_c + static_cast<int>(hc.cost_delta_combat));
                if (hc.id == CardId::UP_MY_SLEEVE || hc.id == CardId::FRANTIC_ESCAPE) {
                    base_c = std::max(0, base_c + static_cast<int>(hc.misc));
                }
                int cur_c = (hc.flags & (CF_FREE_TURN | CF_FREE_COMBAT)) ? 0
                          : std::max(0, base_c + static_cast<int>(hc.cost_delta_turn) + static_cast<int>(hc.cost_delta_until_played));
                if (ht == CT_SKILL && (a_corrupt || a_free_skl)) cur_c = 0;
                if (ht == CT_ATTACK && a_free_atk) cur_c = 0;
                if (ht == CT_ATTACK && a_tangled > 0) cur_c += a_tangled;
                if (a_borrowed > 0) cur_c += a_borrowed;
                if (a_ensemble) cur_c = 0;
                const bool star_free = ((hc.flags & (CF_FREE_TURN | CF_FREE_COMBAT)) != 0) ||
                                       ((hc.star_free_flags & (SFF_FREE_TURN | SFF_FREE_COMBAT)) != 0);
                if (cur_c > 0 || (base_c > 0 && !(hc.flags & CF_FREE_COMBAT)) ||
                    (!(hm.meta_flags & CMF_XSTAR) && hm.star_cost > 0 && !star_free)) {
                    any_pos = true; break;
                }
            }
        }
        if (!any_pos) return false;
    }
    if (pid == PotionId::LIQUID_MEMORIES && (s.ally.discard.count == 0 || s.ally.hand.count >= MAX_HAND)) return false;
    if (pid == PotionId::DROPLET_OF_PRECOGNITION && (s.ally.draw.count == 0 || s.ally.hand.count >= MAX_HAND)) return false;
    return true;
}

inline bool use_potion_on_ally_2p(CombatState& s, int slot) noexcept {
    if (!can_use_potion_on_ally_2p(s, slot)) return false;
    const uint8_t giver = s.actor_slot;
    const uint8_t receiver = static_cast<uint8_t>(giver ^ 1u);
    const PotionId pid = s.player.potions[slot];
    const float giver_cost = s.player.potion_costs[slot];

    // R5 P2-2: Consume giver's potion & trigger giver's ReptileTrinket / BeltBuckle BEFORE executing receiver's potion
    // (so DistilledChaos -> VoidForm round transitions cannot cause giver to miss BeltBuckle or delay ReptileTrinket to Round N+1)!
    const uint32_t pot_epoch = s.turn_epoch;
    s.player.potions[slot] = PotionId::NONE;
    s.player.potion_costs[slot] = 0.0f;
    if (s.player.potions_used_combat < 255) s.player.potions_used_combat++;
    if (!s.done && !s.player.is_downed && s.player.hp > 0) {
        if (s.player.relic_mask & RF_REPTILE_TRINKET) {
            apply_power_ex(s, s.player.powers, PowerId::REPTILE_TRINKET_POWER, 3, true);
        }
        sync_potions_held_and_belt_buckle(s, /*allow_buckle_trigger=*/true);
    } else {
        sync_potions_held_and_belt_buckle(s, /*allow_buckle_trigger=*/false);
    }

    // Execute potion effect directly on receiver WITHOUT overwriting receiver's potions[0] (R2 P0-3 FIX)!
    set_active_player(s, receiver);
    bool ok = false;
    if (pid == PotionId::ENTROPIC_BREW) {
        if (!(s.player.relic_mask2 & RF2_SOZU)) {
            const int n_slots = std::min<int>(s.player.potion_slots, MAX_POTIONS);
            int n_filled = 0;
            for (int i = 0; i < n_slots; ++i) if (s.player.potions[i] == PotionId::NONE) n_filled++;
            const float per_slot_cost = (n_filled > 0) ? (std::clamp(giver_cost, 0.0f, MAX_POTION_COST) / static_cast<float>(n_filled)) : 0.0f;
            for (int i = 0; i < n_slots; ++i) {
                if (s.player.potions[i] == PotionId::NONE) {
                    s.player.potions[i] = roll_ooc_potion_rng(s.combat_rng, s.player.character);
                    s.player.potion_costs[i] = per_slot_cost;
                }
            }
            // R2 P0-3 FIX: allow_buckle_trigger=true so receiver's BeltBuckle deactivates upon procuring potions!
            sync_potions_held_and_belt_buckle(s, /*allow_buckle_trigger=*/true);
            ok = true;
        }
    } else {
        ok = use_potion(s, 0, 0, /*is_ally_loan=*/true, giver_cost, pid);
    }
    const uint8_t post_use_slot = s.actor_slot;

    // R4 P0-1 FIX: Never clobber choice_actor_slot if use_potion triggered a round transition (turn_epoch changed),
    // KnowledgeCurse, Tutor, or ImitationLearning choice!
    if (ok && s.choice.mode != CHOICE_NONE) {
        if (s.turn_epoch == pot_epoch && s.choice.mode != CHOICE_TUTOR && s.choice.mode != CHOICE_KNOWLEDGE_CURSE) {
            s.choice_actor_slot = post_use_slot;
            set_active_player(s, post_use_slot);
        } else {
            set_active_player(s, (s.choice.mode == CHOICE_TUTOR)
                ? static_cast<uint8_t>((s.choice_actor_slot & 1u) ^ 1u)
                : (s.choice_actor_slot & 1u));
        }
    } else {
        set_active_player(s, giver);
    }
    return ok;
}

// Unified 2P Joint Interleaved Combat Step:
//   joint_act = (slot * 512) + local_act  (slot in {0, 1}, local_act in [0..511])
//   - Any player not downed & not ready_to_end_turn may act at any step (arbitrary interleaving!).
//   - If a combat choice is active, strictly validates target_slot == choice_actor_slot!
inline bool step_combat_2p(CombatState& s, int32_t joint_act) noexcept {
    if (s.done) return false;
    if (s.num_players <= 1) {
        return step_combat_env_action(s, joint_act);
    }
    const uint8_t target_slot = static_cast<uint8_t>((joint_act >= COOP_ACT_PLAYER_STRIDE) ? 1 : 0);
    const int32_t local_act = joint_act & (COOP_ACT_PLAYER_STRIDE - 1);

    if (s.choice.mode != CHOICE_NONE) {
        // R2 P1-13: Reject joint actions belonging to the non-choice player!
        if (target_slot != (s.choice_actor_slot & 1u)) return false;
        set_active_player(s, (s.choice.mode == CHOICE_TUTOR)
            ? static_cast<uint8_t>((s.choice_actor_slot & 1u) ^ 1u)
            : (s.choice_actor_slot & 1u));
        bool ok = step_combat_env_action(s, local_act);
        if (!ok) return false;
        // If turn-start choice for P0 finished and P1 still needs turn start, run P1 turn start now!
        if (!s.done && s.choice.mode == CHOICE_NONE && s.pending_turn_start_p1) {
            s.pending_turn_start_p1 = 0;
            const uint32_t cur_epoch = s.turn_epoch;
            set_active_player(s, 1);
            if (!s.player.is_downed && s.player.hp > 0) {
                s.end_turn_flags &= static_cast<uint8_t>(~3u); // R2 P0-2 FIX: clear stale end_turn_flags!
                begin_player_turn(s, /*is_extra_turn=*/true, /*skip_block_clear=*/true, /*pre_reset_done=*/true);
                if (s.done || s.turn_epoch != cur_epoch) return true;
                if (s.choice.mode != CHOICE_NONE) {
                    if (s.choice.mode != CHOICE_TUTOR && s.choice.mode != CHOICE_KNOWLEDGE_CURSE) s.choice_actor_slot = s.actor_slot;
                    return true;
                }
            } else {
                s.player.is_player_turn = 1;
                s.player.ready_to_end_turn = 1;
            }
            set_active_player(s, 0);
        }
        // P0-1 FIX: if resolving the choice downed the actor while partner already readied, trigger end_round_2p to prevent deadlock!
        if (!s.done && s.choice.mode == CHOICE_NONE &&
            (s.player.is_downed || s.player.hp <= 0 || s.player.ready_to_end_turn) &&
            (s.ally.is_downed || s.ally.hp <= 0 || s.ally.ready_to_end_turn)) {
            end_round_2p(s);
        }
        return true;
    }

    const PlayerState& lp = get_logical_player(s, target_slot);
    if (lp.is_downed || lp.hp <= 0 || lp.ready_to_end_turn) return false;

    set_active_player(s, target_slot);
    bool ok = false;
    if (local_act == 0) {
        s.player.ready_to_end_turn = 1;
        ok = true;
        if (s.ally.is_downed || s.ally.hp <= 0 || s.ally.ready_to_end_turn) {
            end_round_2p(s);
        }
    } else if (local_act >= ACT_EXT_COMBAT_POT_ALLY_START && local_act < ACT_EXT_COMBAT_POT_ALLY_START + MAX_POTIONS) {
        ok = use_potion_on_ally_2p(s, local_act - ACT_EXT_COMBAT_POT_ALLY_START);
    } else {
        const uint32_t act_epoch = s.turn_epoch;
        ok = step_combat_env_action(s, local_act);
        // R4 P0-1 & P0-1 FIX: Only assign choice_actor_slot = s.actor_slot when still in the same turn_epoch
        // AND the actor is still alive (never assign a modal choice to a downed player!).
        if (ok && s.choice.mode != CHOICE_NONE && s.choice.mode != CHOICE_TUTOR &&
            s.choice.mode != CHOICE_KNOWLEDGE_CURSE && s.turn_epoch == act_epoch) {
            if (s.player.is_downed || s.player.hp <= 0) {
                s.choice.mode = CHOICE_NONE;
            } else {
                s.choice_actor_slot = s.actor_slot;
            }
        }
    }

    // If acting player downed themselves (e.g. Offering/Bloodletting/Thorns) and partner already readied, trigger enemy turn!
    if (ok && !s.done && s.choice.mode == CHOICE_NONE &&
        (s.player.is_downed || s.player.hp <= 0 || s.player.ready_to_end_turn) &&
        (s.ally.is_downed || s.ally.hp <= 0 || s.ally.ready_to_end_turn)) {
        end_round_2p(s);
    }
    return ok;
}

} // namespace sts2
