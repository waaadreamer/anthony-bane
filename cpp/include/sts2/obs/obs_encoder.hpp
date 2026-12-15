#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include "sts2/obs/schema.hpp"
#include "sts2/obs/priv_encoder.hpp"

namespace sts2 {

namespace detail {

// Helper: does this card apply Vulnerable / Weak to target(s)? (exact STS2 v0.114.0 cards!)
inline bool card_applies_weak_1ply(CardId cid, const CardInstance& c) noexcept {
    if (c.enchant_id == static_cast<uint8_t>(EnchantId::INKY)) return true;
    switch (cid) {
        case CardId::UPPERCUT:
        case CardId::SUPPRESS:
        case CardId::SHOCKWAVE:
        case CardId::METEOR_SHOWER:
        case CardId::NEUTRALIZE:
        case CardId::SUCKER_PUNCH:
        case CardId::HAZE:
        case CardId::LEG_SWEEP:
        case CardId::MALAISE:
        case CardId::HOBBLING_SHOT:
        case CardId::VITRIOL:
        case CardId::NAIL:
        case CardId::THE_EMPRESS:
        case CardId::DEFY:
        case CardId::DEATHBRINGER:
        case CardId::PUTREFY:
        case CardId::COMET:
        case CardId::FALLING_STAR:
        case CardId::GAMMA_BLAST:
        case CardId::KNOW_THY_PLACE:
        case CardId::NULL_ID:
            return true;
        default:
            return false;
    }
}

inline bool card_applies_vuln_1ply(CardId cid) noexcept {
    switch (cid) {
        case CardId::BASH:
        case CardId::UPPERCUT:
        case CardId::THUNDERCLAP:
        case CardId::SHOCKWAVE:
        case CardId::BULLY:
        case CardId::MOLTEN_FIST:
        case CardId::SQUASH:
        case CardId::TAUNT:
        case CardId::TREMBLE:
        case CardId::DOMINATE:
        case CardId::METEOR_SHOWER:
        case CardId::ASSASSINATE:
        case CardId::EXPOSE:
        case CardId::WAH_TOUCH:
        case CardId::HOBBLING_SHOT:
        case CardId::UPROOT:
        case CardId::NAIL:
        case CardId::THE_EMPRESS:
        case CardId::FEAR:
        case CardId::HIGH_FIVE:
        case CardId::PUTREFY:
        case CardId::COMET:
        case CardId::FALLING_STAR:
        case CardId::GAMMA_BLAST:
        case CardId::KNOW_THY_PLACE:
        case CardId::BEAM_CELL:
            return true;
        default:
            return false;
    }
}

inline int32_t card_energy_gain_1ply(const CardInstance& c, bool upg) noexcept {
    int32_t gain = 0;
    if (c.id == CardId::BLOODLETTING) gain += upg ? 3 : 2;
    else if (c.id == CardId::OFFERING) gain += 2;
    else if (c.id == CardId::BRIGHTEST_FLAME || c.id == CardId::LUMINESCE || c.id == CardId::PRODUCTION) gain += upg ? 3 : 2;
    else if (c.id == CardId::FORGOTTEN_RITUAL) gain += upg ? 4 : 3;
    else if (c.id == CardId::ADRENALINE || c.id == CardId::TACTICIAN) gain += upg ? 2 : 1;
    else if (c.id == CardId::JOY) gain += upg ? 2 : 1;
    else if (c.id == CardId::THE_EMPEROR) gain += upg ? 4 : 3;
    else if (c.id == CardId::THE_SUN) gain += upg ? 3 : 2;
    else if (c.id == CardId::ENCORE || c.id == CardId::WISP) gain += 1;
    else if (c.id == CardId::BORROWED_TIME) gain += upg ? 6 : 4;
    else if (c.id == CardId::NEUROSURGE) gain += upg ? 4 : 3;
    else if (c.id == CardId::ALIGNMENT) gain += upg ? 3 : 2;
    else if (c.id == CardId::BIG_BANG) gain += 1;
    else if (c.id == CardId::TURBO) gain += upg ? 3 : 2;
    else if (c.id == CardId::SUPERCRITICAL) gain += upg ? 6 : 4;
    else if (c.id == CardId::FUEL) gain += upg ? 2 : 1;
    if (c.enchant_id == static_cast<uint8_t>(EnchantId::SOWN) && !(c.enchant_flags & CEF_USED)) {
        gain += static_cast<int32_t>(c.enchant_amt);
    }
    return gain;
}

// Exact 1-ply combat consequence calculation for (card_i, enemy_j) or untargeted card_i
struct CardConseq1Ply {
    int32_t total_dmg = 0;       // Post-modifier damage (including Vulnerable/Intangible/PenNib/Gigant/multi-hit/enchants)
    int32_t hp_dmg = 0;          // Exact HP damage penetrating block
    float   kills_target = 0.0f; // 1.0 if target dies (or fraction of enemies killed for AoE)
    float   kills_all = 0.0f;    // 1.0 if ALL alive enemies die
    int32_t inc_reduction = 0;   // Exact reduction in turn-end unblocked incoming damage
    int32_t net_energy = 0;      // Energy gained minus card cost (+ Nunchaku trigger)
    float   trig_pen_nib = 0.0f;
    float   trig_nunchaku = 0.0f;
    float   breaks_aow = 0.0f;
    float   breaks_pw = 0.0f;
    float   trig_ctr_relic = 0.0f;
    int32_t eff_blk = 0;
    float   vuln_applied = 0.0f;
    float   hp_frac_removed = 0.0f;
};

struct DefectEvokePreview {
    OrbSlot evoked[32];
    int count = 0;
    int32_t total_channeled = 0;
};

inline DefectEvokePreview compute_defect_channel_evokes(
    const CombatState& s,
    const CardInstance& c,
    const CardMeta& m,
    bool upg,
    uint64_t rlo,
    int32_t play_mult) noexcept
{
    DefectEvokePreview res{};
    const auto& p = s.player;
    if (p.character != CHAR_DEFECT || p.orb_slot_count <= 0) return res;

    const int32_t reps = std::max<int32_t>(1, play_mult);
    OrbSlot q[MAX_ORBS];
    int qc = std::min<int>(p.orb_count, MAX_ORBS);
    const int qcap = std::min<int>(p.orb_slot_count, MAX_ORBS);
    for (int i = 0; i < qc; ++i) q[i] = p.orbs[i];

    int32_t cur_l_cnt = static_cast<int32_t>(p.lightning_channeled_combat);
    int32_t cur_storm = (m.type == CT_POWER) ? static_cast<int32_t>(p.powers.get(PowerId::STORM_POWER)) : 0;
    const int32_t x_tempest = (c.id == CardId::TEMPEST)
        ? (std::max<int32_t>(0, static_cast<int32_t>(p.energy)) + ((rlo & RF_CHEMICAL_X) ? 2 : 0) + (upg ? 1 : 0))
        : 0;
    int32_t alive_e = 0;
    if (c.id == CardId::CHILL) {
        for (int ei = 0; ei < s.num_enemies && ei < MAX_ENEMIES; ++ei) {
            if (s.enemies[ei].alive && !(s.enemies[ei].flags & EF_REVIVING)) alive_e++;
        }
    }

    auto sim_channel = [&](uint8_t otype, int32_t n) {
        if (n <= 0) return;
        const int16_t init_ch = (otype == ORB_DARK) ? 6 : ((otype == ORB_GLASS) ? 4 : 0);
        const int32_t n_clamped = std::min<int32_t>(n, 32);
        res.total_channeled += n;
        for (int k = 0; k < n_clamped; ++k) {
            if (qc >= qcap && qc > 0) {
                if (res.count < 32) res.evoked[res.count++] = q[0];
                for (int j = 0; j + 1 < qc; ++j) q[j] = q[j + 1];
                qc--;
            }
            if (qc < qcap) q[qc++] = OrbSlot{otype, init_ch};
            if (otype == ORB_LIGHTNING && cur_l_cnt < 255) cur_l_cnt++;
        }
    };

    for (int32_t rp = 0; rp < reps; ++rp) {
        const int32_t storm_this_rep = cur_storm;
        switch (c.id) {
            case CardId::ZAP:
            case CardId::BALL_LIGHTNING:
                sim_channel(ORB_LIGHTNING, 1); break;
            case CardId::COLD_SNAP:
            case CardId::COOLHEADED:
                sim_channel(ORB_FROST, 1); break;
            case CardId::GLACIER:
                sim_channel(ORB_FROST, 2); break;
            case CardId::ICE_LANCE:
                sim_channel(ORB_FROST, 3); break;
            case CardId::CHILL:
                sim_channel(ORB_FROST, alive_e); break;
            case CardId::DARKNESS:
            case CardId::NULL_ID:
            case CardId::SHADOW_SHIELD:
                sim_channel(ORB_DARK, 1); break;
            case CardId::CONSUMING_SHADOW:
                sim_channel(ORB_DARK, upg ? 3 : 2); break;
            case CardId::FUSION:
                sim_channel(ORB_PLASMA, 1); break;
            case CardId::METEOR_STRIKE:
                sim_channel(ORB_PLASMA, 3); break;
            case CardId::GLASSWORK:
                sim_channel(ORB_GLASS, 1); break;
            case CardId::REFRACT:
                sim_channel(ORB_GLASS, 2); break;
            case CardId::SPINNER:
                if (upg) sim_channel(ORB_GLASS, 1);
                break;
            case CardId::RAINBOW:
                sim_channel(ORB_LIGHTNING, 1);
                sim_channel(ORB_FROST, 1);
                sim_channel(ORB_DARK, 1);
                break;
            case CardId::CHAOS:
                sim_channel(ORB_NONE, upg ? 2 : 1); break;
            case CardId::TEMPEST:
                sim_channel(ORB_LIGHTNING, x_tempest); break;
            case CardId::VOLTAIC:
                sim_channel(ORB_LIGHTNING, cur_l_cnt); break;
            case CardId::STORM:
                cur_storm += (upg ? m.upg_magic : m.base_magic); break;
            default: break;
        }
        if (m.type == CT_POWER && storm_this_rep > 0) {
            sim_channel(ORB_LIGHTNING, storm_this_rep);
        }
    }
    return res;
}

inline CardConseq1Ply compute_card_conseq_1ply(
    const CombatState& s,
    const CardInstance& c,
    const CardMeta& m,
    int8_t cost,
    int32_t base_dmg,
    int32_t est_hits,
    int32_t ench_play_mult,
    int32_t eff_blk,
    bool will_exhaust,
    int target_idx, // >= 0 for TT_ANY_ENEMY, -1 for untargeted/AoE/random
    const int32_t enemy_incoming[MAX_ENEMIES],
    int32_t total_incoming,
    int alive_count,
    bool p_gigant,
    int32_t sum_enemy_incoming = -1) noexcept
{
    CardConseq1Ply out{};
    const auto& p = s.player;
    const uint64_t rlo = p.relic_mask;
    const uint64_t rhi = p.relic_mask2;
    const bool is_atk = (m.type == CT_ATTACK);
    const bool is_skl = (m.type == CT_SKILL);
    const bool has_phrog = (rlo & RF_PAPER_PHROG) != 0;
    const bool pen_nib_now = is_atk && (rlo & RF_PEN_NIB) && (p.pen_nib_ctr == 9);
    const bool nunchaku_now = is_atk && (rlo & RF_NUNCHAKU) && (p.nunchaku_ctr == 9);

    out.trig_pen_nib = pen_nib_now ? 1.0f : 0.0f;
    out.trig_nunchaku = nunchaku_now ? 1.0f : 0.0f;
    out.breaks_aow = (is_atk && (rlo & RF_ART_OF_WAR) && p.attacks_played_turn == 0) ? 1.0f : 0.0f;
    out.breaks_pw = ((rlo & RF_POCKETWATCH) && p.cards_played_turn == 3) ? 1.0f : 0.0f;

    bool trig_ctr = false;
    if ((rhi & RF2_IRON_CLUB) && p.iron_club_ctr == 3) trig_ctr = true;
    if (is_skl && (rlo & RF_TUNING_FORK) && p.tuning_fork_ctr == 9) trig_ctr = true;
    if (is_atk && (rlo & RF_KUSARIGAMA) && p.kusarigama_ctr == 2) trig_ctr = true;
    if (is_atk && (rlo & (RF_KUNAI | RF_SHURIKEN | RF_ORNAMENTAL_FAN)) && ((p.attacks_played_turn % 3) == 2)) trig_ctr = true;
    if (is_skl && (rlo & RF_LETTER_OPENER) && ((p.skills_played_turn % 3) == 2)) trig_ctr = true;
    if ((rhi & RF2_PAELS_LEGION) && p.paels_legion_cd == 0 && eff_blk > 0) trig_ctr = true;
    out.trig_ctr_relic = trig_ctr ? 1.0f : 0.0f;

    // Effective block gained including Rage, FeelNoPain, OrnamentalFan, TuningFork
    int32_t blk_gain = eff_blk;
    if (is_atk) {
        int16_t rage = p.powers.get(PowerId::RAGE_POWER);
        if (rage > 0) blk_gain += rage;
        if (p.event_relic_mask & ERF_DAUGHTER_OF_THE_WIND) blk_gain += 1;
        if ((rlo & RF_ORNAMENTAL_FAN) && ((p.attacks_played_turn % 3) == 2)) blk_gain += 4;
    }
    if (is_skl && (rlo & RF_TUNING_FORK) && p.tuning_fork_ctr == 9) blk_gain += 7;
    if (will_exhaust) {
        int16_t fnp = p.powers.get(PowerId::FEEL_NO_PAIN_POWER);
        if (fnp > 0) blk_gain += fnp;
    }
    {
        int16_t ai = p.powers.get(PowerId::AFTERIMAGE_POWER);
        if (ai > 0) {
            int32_t ai_blk = static_cast<int32_t>(ai) * std::max<int32_t>(1, ench_play_mult);
            int16_t smeld = p.powers.get(PowerId::SHADOWMELD_POWER);
            if (smeld > 0) ai_blk <<= std::min<int>(10, static_cast<int>(smeld));
            blk_gain += ai_blk;
        }
    }
    out.eff_blk = blk_gain;

    // Net energy change
    const bool upg = (c.flags & CF_UPGRADED) != 0;
    const bool is_osty_atk = is_atk && is_osty_attack_card(c.id);
    int32_t paid = (m.meta_flags & CMF_XCOST) ? std::max<int32_t>(0, p.energy) : std::max<int32_t>(0, cost);
    if (p.character == CHAR_NECROBINDER) {
        if (paid >= 2) {
            int16_t dm = p.powers.get(PowerId::DANSE_MACABRE_POWER);
            if (dm > 0) blk_gain += dm * std::max<int32_t>(1, ench_play_mult);
        }
        if (is_card_ethereal(c, m)) {
            int16_t soa = p.powers.get(PowerId::SPIRIT_OF_ASH_POWER);
            if (soa > 0) blk_gain += soa * std::max<int32_t>(1, ench_play_mult);
        }
        if (is_osty_atk && p.osty_alive && (p.necro_relic_mask & NRF_BONE_FLUTE)) {
            // BoneShards kills Osty on replay 1, so BoneFlute only triggers once on it!
            const int32_t bf_mult = (c.id == CardId::BONE_SHARDS) ? 1 : std::max<int32_t>(1, ench_play_mult);
            blk_gain += 2 * bf_mult;
        }
        int16_t shr = p.powers.get(PowerId::SHROUD_POWER);
        if (shr > 0) {
            const bool direct_doom = (c.id == CardId::BLIGHT_STRIKE || c.id == CardId::DEATHBRINGER ||
                                      c.id == CardId::END_OF_DAYS || c.id == CardId::NO_ESCAPE ||
                                      c.id == CardId::SCOURGE || c.id == CardId::NEGATIVE_PULSE);
            const bool reaper_doom = (is_atk && p.powers.get(PowerId::REAPER_FORM_POWER) > 0 && (!is_osty_atk || p.osty_alive));
            if (direct_doom || reaper_doom) {
                auto count_no_art = [&](int tidx) -> int32_t {
                    if (tidx >= 0 && tidx < s.num_enemies) {
                        const EnemyState& te = s.enemies[tidx];
                        return (te.alive && !(te.flags & EF_REVIVING) && te.powers.get(PowerId::ARTIFACT_POWER) == 0) ? 1 : 0;
                    }
                    if (m.target == TT_ALL_ENEMY) {
                        int32_t cnt = 0;
                        for (int ei = 0; ei < s.num_enemies && ei < MAX_ENEMIES; ++ei) {
                            const EnemyState& oe = s.enemies[ei];
                            if (oe.alive && !(oe.flags & EF_REVIVING) && oe.powers.get(PowerId::ARTIFACT_POWER) == 0) cnt++;
                        }
                        return cnt;
                    }
                    return (alive_count > 0) ? 1 : 0;
                };
                const int32_t shr_mult = (c.id == CardId::BONE_SHARDS) ? 1 : std::max<int32_t>(1, ench_play_mult);
                int32_t procs = 0;
                if (direct_doom) procs += count_no_art(target_idx);
                if (reaper_doom) procs += count_no_art(target_idx);
                blk_gain += shr * procs * shr_mult;
            }
        }
        out.eff_blk = blk_gain;
    }
    int32_t regent_orbit_gain = 0;
    if (p.character == CHAR_REGENT) {
        const int32_t eff_scost = (m.meta_flags & CMF_XSTAR)
            ? static_cast<int32_t>(p.stars)
            : static_cast<int32_t>(get_card_star_cost_in_combat(s, c, m));
        if (eff_scost > 0) {
            int16_t cots = p.powers.get(PowerId::CHILD_OF_THE_STARS_POWER);
            if (cots > 0) blk_gain += static_cast<int32_t>(cots) * eff_scost;
            if (p.regent_relic_mask & RGF_GALACTIC_DUST) {
                blk_gain += ((static_cast<int32_t>(p.galactic_dust_ctr) + eff_scost) / 10) * 10;
            }
        }
        if (paid > 0 && p.orbit_inst_cnt > 0) {
            for (int oi = 0; oi < p.orbit_inst_cnt && oi < 4; ++oi) {
                regent_orbit_gain += (static_cast<int32_t>(p.orbit_inst_spent[oi]) + paid) / 4;
            }
        }
        out.eff_blk = blk_gain;
    }
    int32_t defect_e_gain = 0;
    DefectEvokePreview defect_ev_prev{};
    if (p.character == CHAR_DEFECT) {
        const int32_t play_mult = std::max<int32_t>(1, ench_play_mult);
        if (c.id == CardId::DOUBLE_ENERGY) {
            int32_t cur_e = std::max<int32_t>(0, static_cast<int32_t>(p.energy) - paid);
            for (int32_t rp = 0; rp < play_mult; ++rp) {
                defect_e_gain += cur_e;
                cur_e = std::min<int32_t>(99, cur_e * 2);
            }
        }
        if (m.type == CT_POWER) {
            defect_e_gain += static_cast<int32_t>(p.powers.get(PowerId::SUBROUTINE_POWER)) * play_mult;
        }
        defect_ev_prev = compute_defect_channel_evokes(s, c, m, upg, rlo, play_mult);
        auto add_evoke_blk_e = [&](const OrbSlot& o, int32_t times) {
            if (o.type == ORB_FROST) blk_gain += modify_orb_value(s, 5, ORB_FROST) * times;
            else if (o.type == ORB_PLASMA) defect_e_gain += 2 * times;
        };
        if (p.orb_count > 0) {
            if (c.id == CardId::DUALCAST) {
                const int32_t n_ev = std::min<int32_t>(play_mult, static_cast<int32_t>(p.orb_count));
                for (int32_t k = 0; k < n_ev; ++k) add_evoke_blk_e(p.orbs[k], 2);
            } else if (c.id == CardId::QUADCAST) {
                const int32_t n_ev = std::min<int32_t>(play_mult, static_cast<int32_t>(p.orb_count));
                for (int32_t k = 0; k < n_ev; ++k) add_evoke_blk_e(p.orbs[k], 4);
            } else if (c.id == CardId::MULTI_CAST) {
                const int32_t x_ev = std::max<int32_t>(0, static_cast<int32_t>(p.energy)) + ((rlo & RF_CHEMICAL_X) ? 2 : 0) + (upg ? 1 : 0);
                if (x_ev > 0) {
                    const int32_t n_ev = std::min<int32_t>(play_mult, static_cast<int32_t>(p.orb_count));
                    for (int32_t k = 0; k < n_ev; ++k) add_evoke_blk_e(p.orbs[k], x_ev);
                }
            } else if (c.id == CardId::SHATTER) {
                for (int oi = 0; oi < p.orb_count && oi < MAX_ORBS; ++oi) add_evoke_blk_e(p.orbs[oi], 2);
            }
        }
        for (int ei = 0; ei < defect_ev_prev.count; ++ei) {
            add_evoke_blk_e(defect_ev_prev.evoked[ei], 1);
        }
        out.eff_blk = blk_gain;
    }
    int32_t e_gain = card_energy_gain_1ply(c, upg) + (nunchaku_now ? 1 : 0) +
                     (((p.necro_relic_mask & NRF_IVORY_TILE) && paid >= 3) ? 1 : 0) +
                     regent_orbit_gain + defect_e_gain;
    out.net_energy = e_gain - paid;

    // Exact per-enemy damage calculation (with target's Vulnerable/Slow/Soar/Flutter/Intangible/Block + atk relics + Bully!)
    // Exact sts2.dll v0.114.0: MiniatureCannon (+3) & MysticLighter (+9) apply to Osty attacks too (StrikeDummy does not).
    const int32_t strike_bonus = (is_atk && !is_osty_atk && is_strike_card(c.id))
        ? (((rlo & RF_STRIKE_DUMMY) ? 3 : 0) + ((p.event_relic_mask & ERF_FAKE_STRIKE_DUMMY) ? 1 : 0))
        : 0;
    const int32_t cannon_bonus = (is_atk && upg && (rlo & RF_MINIATURE_CANNON)) ? 3 : 0;
    const int32_t lighter_bonus = (is_atk && c.enchant_id != 0 && (rhi & RF2_MYSTIC_LIGHTER)) ? 9 : 0;
    const int32_t shiv_acc_bonus = (is_atk && is_shiv_card(c.id)) ? static_cast<int32_t>(p.powers.get(PowerId::ACCURACY_POWER)) : 0;
    const int32_t shiv_phantom_bonus = (is_atk && is_shiv_card(c.id) && p.shivs_played_turn == 0)
        ? static_cast<int32_t>(p.powers.get(PowerId::PHANTOM_BLADES_POWER)) : 0;
    const double atk_relic_bonus = static_cast<double>(strike_bonus + cannon_bonus + lighter_bonus + shiv_acc_bonus);
    const double enc_dmg_base = is_atk ? (calc_enchant_attack_base(base_dmg, c) + atk_relic_bonus) : 0.0;
    const double enc_dmg_first = enc_dmg_base + static_cast<double>(shiv_phantom_bonus);
    const int32_t total_hits = std::max<int32_t>(0, est_hits * ench_play_mult);
    const int32_t malaise_amt = (c.id == CardId::MALAISE)
        ? (std::max<int32_t>(0, p.energy) + ((rlo & RF_CHEMICAL_X) ? 2 : 0) + (upg ? 1 : 0))
        : 0;
    const bool has_inky = (c.enchant_id == static_cast<uint8_t>(EnchantId::INKY));
    const bool applies_weak = has_inky || ((c.id == CardId::MALAISE)
        ? (malaise_amt > 0)
        : ((c.id == CardId::HOBBLING_SHOT) ? (p.arrow_slots_avail > 0)
           : ((c.id == CardId::GO_FOR_THE_EYES) ? (target_idx >= 0 && target_idx < MAX_ENEMIES && enemy_incoming[target_idx] > 0)
              : card_applies_weak_1ply(c.id, c))));
    const bool applies_vuln = (c.id == CardId::HOBBLING_SHOT)
        ? (p.arrow_slots_avail > 0)
        : card_applies_vuln_1ply(c.id);
    const bool p_intangible = (p.powers.get(PowerId::INTANGIBLE_POWER) > 0);

    const bool has_boot = (rhi & RF2_THE_BOOT) != 0;
    const bool has_hand_drill = (rhi & RF2_HAND_DRILL) != 0;
    const bool is_shoot = is_shoot_card(c.id);
    const bool is_wah_hammer = (c.id == CardId::WAH_HAMMER);
    const bool is_lethality_first = is_atk && (p.attacks_started_turn == 0) && (p.powers.get(PowerId::LETHALITY_POWER) > 0);
    const bool is_hang_card = (c.id == CardId::HANG);
    const bool is_sov_blade = (c.id == CardId::SOVEREIGN_BLADE);
    const bool is_vit_minion = is_minion_card(c.id) && ((p.regent_relic_mask & RGF_VITRUVIAN_MINION) != 0);
    const int32_t heavy_aim_ov = is_shoot
        ? (static_cast<int32_t>(p.powers.get(PowerId::AIM_POWER)) * (c.id == CardId::HEAVY_SHOT ? (upg ? 4 : 3) : 1))
        : 0;
    const int32_t effective_total_hits = is_shoot
        ? (est_hits * std::min<int32_t>(ench_play_mult, static_cast<int32_t>(p.arrow_slots_avail)))
        : ((is_osty_atk && !p.osty_alive) ? 0
           : ((c.id == CardId::BONE_SHARDS) ? est_hits : total_hits));

    auto eval_enemy_hit = [&](int ei, int32_t& dmg_out, int32_t& hpdmg_out, bool& killed_out, int32_t& inc_red_out, bool& drill_vuln_out) {
        dmg_out = 0; hpdmg_out = 0; killed_out = false; inc_red_out = 0; drill_vuln_out = false;
        if (ei < 0 || ei >= s.num_enemies) return;
        const EnemyState& e = s.enemies[ei];
        if (!e.alive || (e.flags & EF_REVIVING)) return;
        if (c.id == CardId::NAIL) {
            const uint8_t imp_cnt = (s.num_players > 1) ? e.impaled_arrows_by_slot[s.actor_slot & 1u] : e.impaled_arrows;
            if (imp_cnt == 0) return;
        }
        if (c.id == CardId::JUDGEMENT) {
            const int32_t j_thresh = upg ? m.upg_magic : m.base_magic;
            if (e.hp <= j_thresh) {
                dmg_out = e.hp;
                hpdmg_out = e.hp;
                if (!(e.flags & EF_ABOUT_TO_BLOW)) {
                    killed_out = true;
                    inc_red_out += enemy_incoming[ei];
                }
            }
            return;
        }
        if (c.id == CardId::CAPTURE_SPIRIT) {
            // Exact CaptureSpirit.cs / combat_engine.hpp:9049: Unblockable unpowered damage (bypasses enemy Block!)
            const int32_t per_p = (e.powers.get(PowerId::INTANGIBLE_POWER) > 0) ? 1 : (upg ? 4 : 3);
            const int32_t cs_d = per_p * std::max<int32_t>(1, ench_play_mult);
            int32_t cs_hp = cs_d;
            int16_t hsh = e.powers.get(PowerId::HARDENED_SHELL_POWER);
            if (hsh > 0) {
                int32_t rem_cap = std::max<int32_t>(0, static_cast<int32_t>(hsh) - static_cast<int32_t>(e.hp_lost_this_turn));
                cs_hp = std::min<int32_t>(cs_hp, rem_cap);
            }
            dmg_out = cs_d;
            hpdmg_out = cs_hp;
            if (!(e.flags & EF_ABOUT_TO_BLOW) && cs_hp >= e.hp) {
                killed_out = true;
                inc_red_out += enemy_incoming[ei];
            }
            return;
        }
        double target_enc_first = enc_dmg_first;
        double target_enc_later = enc_dmg_base;
        if (is_atk && c.id == CardId::BULLY) {
            int32_t e_vuln = std::max<int32_t>(0, e.powers.get(PowerId::VULNERABLE_POWER));
            if (e_vuln > 0) {
                int32_t bully_base = base_dmg + e_vuln * (upg ? 3 : 2);
                target_enc_first = calc_enchant_attack_base(bully_base, c) + atk_relic_bonus;
                target_enc_later = target_enc_first;
            }
        } else if (is_atk && c.id == CardId::TIMES_UP) {
            int32_t e_doom = std::max<int32_t>(0, e.powers.get(PowerId::DOOM_POWER));
            target_enc_first = calc_enchant_attack_base(e_doom, c) + atk_relic_bonus;
            target_enc_later = target_enc_first;
        } else if (is_atk && c.id == CardId::GANG_UP) {
            const int32_t ally_h = (s.num_players > 1)
                ? (static_cast<int32_t>(e.atk_hits_taken_by_slot[(s.actor_slot & 1u) ^ 1u]) + static_cast<int32_t>(e.osty_atk_hits_turn))
                : static_cast<int32_t>(e.osty_atk_hits_turn);
            const int32_t gu_base = base_dmg + (upg ? m.upg_magic : m.base_magic) * ally_h;
            target_enc_first = calc_enchant_attack_base(gu_base, c) + atk_relic_bonus;
            target_enc_later = target_enc_first;
        } else if (is_atk && c.id == CardId::BEAT_INTO_SHAPE) {
            const int32_t own_h = (s.num_players > 1)
                ? static_cast<int32_t>(e.atk_hits_taken_by_slot[s.actor_slot & 1u])
                : static_cast<int32_t>(e.atk_hits_taken_turn);
            const int32_t bis_base = base_dmg + (upg ? m.upg_magic : m.base_magic) * own_h;
            target_enc_first = calc_enchant_attack_base(bis_base, c) + atk_relic_bonus;
            target_enc_later = target_enc_first;
        }
        if (is_atk && effective_total_hits > 0) {
            const uint8_t cur_slot = s.actor_slot & 1u;
            const bool tgt_imp = (s.num_players > 1) ? (e.impaled_arrows_by_slot[cur_slot] > 0) : (e.impaled_arrows > 0);
            const uint16_t slow_cards = (s.num_players > 1) ? s.slow_cards_played_since_enemy : p.cards_played_turn;
            const int32_t kd_fl_mult = (s.num_players > 1)
                ? (is_osty_atk
                    ? std::min<int32_t>(64, std::max<int32_t>(1, static_cast<int32_t>(e.knockdown_flanking_mult[0])) *
                                            std::max<int32_t>(1, static_cast<int32_t>(e.knockdown_flanking_mult[1])))
                    : std::max<int32_t>(1, static_cast<int32_t>(e.knockdown_flanking_mult[cur_slot])))
                : 1;
            const int32_t tag_extra_hits = (s.num_players > 1 && !is_osty_atk && est_hits > 0)
                ? (est_hits * static_cast<int32_t>(e.tag_team_extra[cur_slot]))
                : 0;
            const int32_t eff_hits_enemy = effective_total_hits + tag_extra_hits;
            int32_t per_hit = calc_attack_damage_f(
                target_enc_first, p.powers, e.powers,
                true, false, slow_cards, false,
                has_phrog, pen_nib_now, p_gigant, false,
                is_shoot, heavy_aim_ov, tgt_imp, is_wah_hammer, false,
                is_osty_atk, is_lethality_first, is_hang_card, false,
                is_sov_blade, is_vit_minion);
            if (kd_fl_mult > 1) per_hit = std::min<int32_t>(99999, per_hit * kd_fl_mult);
            if (e.powers.get(PowerId::INTANGIBLE_POWER) > 0 && per_hit > 1) per_hit = 1;
            int32_t later_hit = per_hit;
            const bool shoot_has_oneshot = is_shoot && (heavy_aim_ov > 0 || p.powers.get(PowerId::QUIETUS_POWER) > 0);
            if ((pen_nib_now || shiv_phantom_bonus > 0 || shoot_has_oneshot || is_lethality_first) && (ench_play_mult > 1 || tag_extra_hits > 0) && est_hits > 0) {
                later_hit = calc_attack_damage_f(
                    target_enc_later, p.powers, e.powers,
                    true, false, slow_cards, false,
                    has_phrog, false, p_gigant, false,
                    is_shoot, /*aim_add_override=*/0, tgt_imp, is_wah_hammer, /*ignore_quietus=*/true,
                    is_osty_atk, false, is_hang_card, false,
                    is_sov_blade, is_vit_minion);
                if (kd_fl_mult > 1) later_hit = std::min<int32_t>(99999, later_hit * kd_fl_mult);
                if (e.powers.get(PowerId::INTANGIBLE_POWER) > 0 && later_hit > 1) later_hit = 1;
            }
            // Exact hit-by-hit Block + TheBoot (1..4 unblocked -> 5) + HandDrill (block break -> 2 Vuln)
            int32_t cur_blk = e.block;
            int32_t raw_hp = 0;
            int32_t tot_d = 0;
            for (int h = 0; h < eff_hits_enemy; ++h) {
                int32_t hdmg = ((ench_play_mult > 1 || tag_extra_hits > 0) && h >= est_hits) ? later_hit : per_hit;
                tot_d += hdmg;
                int32_t absorbed = std::min(cur_blk, hdmg);
                int32_t rem = hdmg - absorbed;
                if (cur_blk > 0 && absorbed == cur_blk && has_hand_drill && e.powers.get(PowerId::ARTIFACT_POWER) == 0) {
                    drill_vuln_out = true;
                }
                cur_blk -= absorbed;
                if (has_boot && rem > 0 && rem < 5) rem = 5;
                raw_hp += rem;
            }
            dmg_out = tot_d;
            // Exact HardenedShellPower cap (uses actual power amount: 20 on A0..A8, 25 on A9+)
            int16_t hsh = e.powers.get(PowerId::HARDENED_SHELL_POWER);
            if (hsh > 0) {
                int32_t rem_cap = std::max<int32_t>(0, static_cast<int32_t>(hsh) - static_cast<int32_t>(e.hp_lost_this_turn));
                hpdmg_out = std::min(raw_hp, rem_cap);
            } else {
                hpdmg_out = raw_hp;
            }
            if (!(e.flags & EF_ABOUT_TO_BLOW) && hpdmg_out >= e.hp) {
                killed_out = true;
                inc_red_out += enemy_incoming[ei];
            }
        }
        // If not killed and player is NOT Intangible, account for Weak & -STR incoming reductions
        if (!killed_out && !p_intangible && enemy_incoming[ei] > 0) {
            int32_t cur_inc = enemy_incoming[ei];
            if (c.id == CardId::PIERCING_WAIL && e.intent_hits > 0 && e.powers.get(PowerId::ARTIFACT_POWER) == 0) {
                int32_t red = std::min<int32_t>(cur_inc, (upg ? 8 : 6) * static_cast<int32_t>(e.intent_hits));
                inc_red_out += red;
                cur_inc -= red;
            } else if (c.id == CardId::MALAISE && malaise_amt > 0 && e.intent_hits > 0 && e.powers.get(PowerId::ARTIFACT_POWER) == 0) {
                int32_t red = std::min<int32_t>(cur_inc, malaise_amt * static_cast<int32_t>(e.intent_hits));
                inc_red_out += red;
                cur_inc -= red;
            } else if (c.id == CardId::ENFEEBLING_TOUCH && e.intent_hits > 0 && e.powers.get(PowerId::ARTIFACT_POWER) == 0) {
                int32_t red = std::min<int32_t>(cur_inc, (upg ? 11 : 8) * static_cast<int32_t>(e.intent_hits));
                inc_red_out += red;
                cur_inc -= red;
            } else if (c.id == CardId::SHARED_FATE && e.intent_hits > 0 && e.powers.get(PowerId::ARTIFACT_POWER) == 0) {
                int32_t red = std::min<int32_t>(cur_inc, (upg ? 3 : 2) * static_cast<int32_t>(e.intent_hits));
                inc_red_out += red;
                cur_inc -= red;
            } else if (c.id == CardId::CRUSH_UNDER && e.intent_hits > 0 && e.powers.get(PowerId::ARTIFACT_POWER) == 0) {
                int32_t red = std::min<int32_t>(cur_inc, (upg ? 2 : 1) * static_cast<int32_t>(e.intent_hits));
                inc_red_out += red;
                cur_inc -= red;
            } else if (c.id == CardId::DYING_STAR && e.intent_hits > 0 && e.powers.get(PowerId::ARTIFACT_POWER) == 0) {
                int32_t red = std::min<int32_t>(cur_inc, (upg ? 11 : 9) * static_cast<int32_t>(e.intent_hits));
                inc_red_out += red;
                cur_inc -= red;
            } else if (c.id == CardId::RESONANCE && e.intent_hits > 0 && e.powers.get(PowerId::ARTIFACT_POWER) == 0) {
                int32_t red = std::min<int32_t>(cur_inc, 1 * static_cast<int32_t>(e.intent_hits));
                inc_red_out += red;
                cur_inc -= red;
            }
            if (c.id == CardId::DEBILITATE && cur_inc > 0 &&
                e.powers.get(PowerId::WEAK_POWER) > 0 && e.powers.get(PowerId::DEBILITATE_POWER) == 0 &&
                e.powers.get(PowerId::ARTIFACT_POWER) == 0) {
                inc_red_out += cur_inc / 3; // Weak 0.75x -> 0.50x (-33.3% incoming!)
            }
            if (applies_weak && cur_inc > 0 &&
                e.powers.get(PowerId::WEAK_POWER) == 0 && e.powers.get(PowerId::ARTIFACT_POWER) == 0) {
                const bool has_deb = (e.powers.get(PowerId::DEBILITATE_POWER) > 0);
                int32_t w_red = (p.silent_relic_mask & SRF_PAPER_KRANE) ? ((cur_inc * 2) / 5) : (cur_inc / 4);
                if (has_deb) w_red = std::min<int32_t>(cur_inc, w_red * 2);
                inc_red_out += w_red;
            }
        }
    };

    int32_t inc_saved_from_enemies = 0;
    int killed_cnt = 0;
    int32_t e_rem_blk[MAX_ENEMIES] = {};
    int32_t e_rem_hp[MAX_ENEMIES] = {};
    uint8_t e_dead[MAX_ENEMIES] = {};
    for (int ei = 0; ei < s.num_enemies && ei < MAX_ENEMIES; ++ei) {
        e_rem_blk[ei] = static_cast<int32_t>(s.enemies[ei].block);
        e_rem_hp[ei] = static_cast<int32_t>(s.enemies[ei].hp);
    }
    auto apply_rem_dmg = [&](int ei, int32_t d, int32_t hd, bool k) noexcept {
        if (ei < 0 || ei >= MAX_ENEMIES) return;
        const int32_t blk_used = std::min<int32_t>(e_rem_blk[ei], std::max<int32_t>(0, d - hd));
        e_rem_blk[ei] = std::max<int32_t>(0, e_rem_blk[ei] - blk_used);
        e_rem_hp[ei] = std::max<int32_t>(0, e_rem_hp[ei] - hd);
        if (k) e_dead[ei] = 1;
    };
    if (c.id == CardId::OUTBREAK && alive_count > 0) {
        // Exact 1-ply preview for Outbreak: applies Poison (with SneckoSkull + UnsettlingLamp + Artifact)
        // and immediately triggers (1 + Accelerant) unblockable Poison ticks on all alive enemies!
        const int32_t ob_magic = upg ? m.upg_magic : m.base_magic;
        const int32_t snecko_add = (p.silent_relic_mask & SRF_SNECKO_SKULL) ? 1 : 0;
        const int32_t lamp_mult = ((rhi & RF2_UNSETTLING_LAMP) && !(p.relic_flags2 & RRF2_UNSETTLING_LAMP_USD)) ? 2 : 1;
        const int32_t reps = std::max<int32_t>(1, ench_play_mult);
        const int32_t ticks_per_play = 1 + std::max<int32_t>(0, static_cast<int32_t>(p.powers.get(PowerId::ACCELERANT_POWER)));
        int32_t tot_ehp = 0;
        for (int ei = 0; ei < s.num_enemies && ei < MAX_ENEMIES; ++ei) {
            const EnemyState& e = s.enemies[ei];
            if (!e.alive || (e.flags & EF_REVIVING)) continue;
            tot_ehp += e.hp;
            int32_t cur_hp = e.hp;
            int32_t cur_art = e.powers.get(PowerId::ARTIFACT_POWER);
            int32_t cur_pois = e.powers.get(PowerId::POISON_POWER);
            const bool e_intang = (e.powers.get(PowerId::INTANGIBLE_POWER) > 0);
            const int16_t hsh = e.powers.get(PowerId::HARDENED_SHELL_POWER);
            int32_t rem_cap = (hsh > 0) ? std::max<int32_t>(0, static_cast<int32_t>(hsh) - static_cast<int32_t>(e.hp_lost_this_turn)) : 0x3FFFFFFF;
            int32_t e_raw = 0, e_hpd = 0;
            for (int rep = 0; rep < reps && cur_hp > 0; ++rep) {
                if (cur_art > 0) {
                    cur_art--;
                } else {
                    cur_pois += (ob_magic + snecko_add) * ((rep == 0) ? lamp_mult : 1);
                }
                for (int t = 0; t < ticks_per_play && cur_pois > 0 && cur_hp > 0; ++t) {
                    int32_t td = e_intang ? 1 : cur_pois;
                    int32_t hd = std::min(td, rem_cap);
                    e_raw += td;
                    e_hpd += hd;
                    if (hsh > 0) rem_cap -= hd;
                    cur_hp -= hd;
                    if (cur_hp <= 0 || (e.flags & EF_ABOUT_TO_BLOW)) break;
                    cur_pois--;
                }
            }
            out.total_dmg += e_raw;
            out.hp_dmg += e_hpd;
            if (!(e.flags & EF_ABOUT_TO_BLOW) && e_hpd >= e.hp) {
                killed_cnt++;
                inc_saved_from_enemies += enemy_incoming[ei];
            }
        }
        out.kills_target = static_cast<float>(killed_cnt) / static_cast<float>(alive_count);
        out.hp_frac_removed = (tot_ehp > 0) ? std::min(1.0f, static_cast<float>(out.hp_dmg) / static_cast<float>(tot_ehp)) : 0.0f;
    } else if (c.id == CardId::END_OF_DAYS && alive_count > 0) {
        const int32_t eod_magic = upg ? m.upg_magic : m.base_magic;
        const int32_t lamp_mult = ((rhi & RF2_UNSETTLING_LAMP) && !(p.relic_flags2 & RRF2_UNSETTLING_LAMP_USD)) ? 2 : 1;
        const int32_t reps = std::max<int32_t>(1, ench_play_mult);
        int32_t tot_ehp = 0;
        for (int ei = 0; ei < s.num_enemies && ei < MAX_ENEMIES; ++ei) {
            const EnemyState& e = s.enemies[ei];
            if (!e.alive || (e.flags & EF_REVIVING)) continue;
            tot_ehp += e.hp;
            int32_t cur_art = e.powers.get(PowerId::ARTIFACT_POWER);
            int32_t cur_doom = e.powers.get(PowerId::DOOM_POWER);
            for (int rep = 0; rep < reps; ++rep) {
                if (cur_art > 0) cur_art--;
                else cur_doom += eod_magic * ((rep == 0) ? lamp_mult : 1);
            }
            if (!(e.flags & EF_ABOUT_TO_BLOW) && cur_doom >= e.hp) {
                out.total_dmg += e.hp;
                out.hp_dmg += e.hp;
                killed_cnt++;
                inc_saved_from_enemies += enemy_incoming[ei];
            }
        }
        out.kills_target = static_cast<float>(killed_cnt) / static_cast<float>(alive_count);
        out.hp_frac_removed = (tot_ehp > 0) ? std::min(1.0f, static_cast<float>(out.hp_dmg) / static_cast<float>(tot_ehp)) : 0.0f;
    } else if (c.id == CardId::KNIFE_TRAP && target_idx >= 0 && alive_count > 0) {
        // Exact 1-ply preview for KnifeTrap: replays every exhausted Shiv (upgraded if KnifeTrap+);
        // respects Accuracy, PhantomBlades (1st Shiv), FanOfKnives (AoE), PenNib, TheBoot, HandDrill, HardenedShell!
        const bool fan_aoe = (p.powers.get(PowerId::FAN_OF_KNIVES_POWER) > 0);
        const int32_t acc_b = static_cast<int32_t>(p.powers.get(PowerId::ACCURACY_POWER));
        const int32_t phantom_b = static_cast<int32_t>(p.powers.get(PowerId::PHANTOM_BLADES_POWER));
        const int32_t reps = std::max<int32_t>(1, ench_play_mult);
        int32_t cur_blk[MAX_ENEMIES] = {};
        int32_t cur_hp[MAX_ENEMIES] = {};
        int32_t rem_cap[MAX_ENEMIES] = {};
        bool e_killed[MAX_ENEMIES] = {};
        int32_t tot_ehp = 0;
        for (int ei = 0; ei < s.num_enemies && ei < MAX_ENEMIES; ++ei) {
            const EnemyState& e = s.enemies[ei];
            if (!e.alive || (e.flags & EF_REVIVING)) continue;
            cur_blk[ei] = e.block;
            cur_hp[ei] = e.hp;
            int16_t hsh = e.powers.get(PowerId::HARDENED_SHELL_POWER);
            rem_cap[ei] = (hsh > 0) ? std::max<int32_t>(0, static_cast<int32_t>(hsh) - static_cast<int32_t>(e.hp_lost_this_turn)) : 0x3FFFFFFF;
            if (fan_aoe || ei == target_idx) tot_ehp += e.hp;
        }
        int32_t shivs_played_sim = static_cast<int32_t>(p.shivs_played_turn);
        int32_t pen_ctr_sim = static_cast<int32_t>(p.pen_nib_ctr);
        int32_t cards_played_sim = static_cast<int32_t>(p.cards_played_turn) + 1;
        auto apply_shiv_to_enemy = [&](int ei, double sh_enc, bool sh_pen) {
            const EnemyState& e = s.enemies[ei];
            if (!e.alive || (e.flags & EF_REVIVING) || e_killed[ei]) return;
            int32_t hdmg = calc_attack_damage_f(
                sh_enc, p.powers, e.powers,
                true, false, cards_played_sim, false,
                has_phrog, sh_pen, p_gigant);
            if (e.powers.get(PowerId::INTANGIBLE_POWER) > 0 && hdmg > 1) hdmg = 1;
            out.total_dmg += hdmg;
            int32_t absorbed = std::min(cur_blk[ei], hdmg);
            int32_t rem = hdmg - absorbed;
            if (cur_blk[ei] > 0 && absorbed == cur_blk[ei] && has_hand_drill && e.powers.get(PowerId::ARTIFACT_POWER) == 0) {
                out.vuln_applied = 1.0f;
            }
            cur_blk[ei] -= absorbed;
            if (has_boot && rem > 0 && rem < 5) rem = 5;
            int32_t hpd = std::min(rem, rem_cap[ei]);
            if (e.powers.get(PowerId::HARDENED_SHELL_POWER) > 0) rem_cap[ei] -= hpd;
            out.hp_dmg += hpd;
            cur_hp[ei] -= hpd;
            if (!(e.flags & EF_ABOUT_TO_BLOW) && cur_hp[ei] <= 0) {
                e_killed[ei] = true;
                killed_cnt++;
                inc_saved_from_enemies += enemy_incoming[ei];
            }
        };
        for (int rep = 0; rep < reps; ++rep) {
            for (int si = 0; si < p.exhaust.count; ++si) {
                const CardInstance& ec = p.exhaust.cards[si];
                if (!is_shiv_card(ec.id)) continue;
                if (!fan_aoe && e_killed[target_idx]) break;
                const bool sh_upg = upg || ((ec.flags & CF_UPGRADED) != 0);
                int32_t sh_base = (sh_upg ? 6 : 4) + ec.misc;
                int32_t sh_extra = acc_b
                    + ((sh_upg && (rlo & RF_MINIATURE_CANNON)) ? 3 : 0)
                    + ((ec.enchant_id != 0 && (rhi & RF2_MYSTIC_LIGHTER)) ? 9 : 0)
                    + ((shivs_played_sim == 0) ? phantom_b : 0);
                double sh_enc = calc_enchant_attack_base(sh_base, ec) + static_cast<double>(sh_extra);
                bool sh_pen = (rlo & RF_PEN_NIB) && (pen_ctr_sim == 9);
                pen_ctr_sim = (pen_ctr_sim + 1) % 10;
                shivs_played_sim++;
                if (fan_aoe) {
                    for (int ei = 0; ei < s.num_enemies && ei < MAX_ENEMIES; ++ei) {
                        apply_shiv_to_enemy(ei, sh_enc, sh_pen);
                    }
                } else {
                    apply_shiv_to_enemy(target_idx, sh_enc, sh_pen);
                }
                cards_played_sim++;
            }
        }
        out.kills_target = fan_aoe
            ? (static_cast<float>(killed_cnt) / static_cast<float>(alive_count))
            : (e_killed[target_idx] ? 1.0f : 0.0f);
        out.hp_frac_removed = (tot_ehp > 0) ? std::min(1.0f, static_cast<float>(out.hp_dmg) / static_cast<float>(tot_ehp)) : 0.0f;
        // Exact sts2.dll SurroundedPower facing change if target survives KnifeTrap
        if (p.powers.get(PowerId::SURROUNDED_POWER) > 0 && !e_killed[target_idx]) {
            const EnemyState& te = s.enemies[target_idx];
            int8_t after_facing = surrounded_enemy_side(te, target_idx);
            if (p.facing_enemy != after_facing) {
                const bool has_krane = (p.silent_relic_mask & SRF_PAPER_KRANE) != 0;
                for (int ei = 0; ei < s.num_enemies && ei < MAX_ENEMIES; ++ei) {
                    const EnemyState& oe = s.enemies[ei];
                    if (!oe.alive || e_killed[ei] || oe.intent_hits <= 0 || oe.intent_dmg <= 0) continue;
                    bool after_back = (surrounded_enemy_side(oe, ei) != after_facing);
                    const int16_t oe_doom = oe.powers.get(PowerId::DOOM_POWER);
                    const bool oe_undying = ((p.necro_relic_mask & NRF_UNDYING_SIGIL) != 0) && (oe_doom > 0) && (oe.hp <= oe_doom);
                    int32_t per_hit_after = calc_attack_damage(oe.intent_dmg, oe.powers, p.powers, false, true, 0, after_back, false, false, false, has_krane, oe_undying);
                    if (p_intangible && per_hit_after > 1) per_hit_after = 1;
                    int32_t after_inc = per_hit_after * oe.intent_hits;
                    inc_saved_from_enemies += (enemy_incoming[ei] - after_inc);
                }
            }
        }
    } else if (target_idx >= 0) {
        int32_t d = 0, hd = 0, ir = 0;
        bool k = false, dv = false;
        eval_enemy_hit(target_idx, d, hd, k, ir, dv);
        apply_rem_dmg(target_idx, d, hd, k);
        out.total_dmg = d;
        out.hp_dmg = hd;
        out.kills_target = k ? 1.0f : 0.0f;
        killed_cnt = k ? 1 : 0;
        inc_saved_from_enemies = ir;
        const EnemyState& te = s.enemies[target_idx];
        if (c.id == CardId::EPIC_RETRIEVAL && te.impaled_arrows > 0) {
            int32_t dislodged = k ? static_cast<int32_t>(te.impaled_arrows) : ((te.impaled_hit_ctr == 1) ? 1 : 0);
            if (dislodged > 0) out.net_energy += dislodged * (upg ? 4 : 3);
        } else if (c.id == CardId::BOW_SMACK && te.impaled_arrows > 0) {
            out.net_energy += 1;
        }
        out.hp_frac_removed = (te.hp > 0) ? std::min(1.0f, static_cast<float>(hd) / static_cast<float>(te.hp)) : 0.0f;
        // Expose strips Artifact before applying Vulnerable -> always applies Vulnerable!
        const bool impaled_vuln_ok = (c.id != CardId::NAIL && c.id != CardId::UPROOT) || (te.impaled_arrows > 0);
        if ((applies_vuln && impaled_vuln_ok &&
             (c.id == CardId::EXPOSE || te.powers.get(PowerId::ARTIFACT_POWER) == 0)) || dv) out.vuln_applied = 1.0f;
        // Exact sts2.dll SurroundedPower (Kaiser Crab): targeting an enemy changes facing -> 1.5x backstab delta!
        if (p.powers.get(PowerId::SURROUNDED_POWER) > 0 && !k) {
            int8_t after_facing = surrounded_enemy_side(te, target_idx);
            if (p.facing_enemy != after_facing) {
                const bool has_krane = (p.silent_relic_mask & SRF_PAPER_KRANE) != 0;
                for (int ei = 0; ei < s.num_enemies && ei < MAX_ENEMIES; ++ei) {
                    const EnemyState& oe = s.enemies[ei];
                    if (!oe.alive || oe.intent_hits <= 0 || oe.intent_dmg <= 0) continue;
                    bool after_back = (surrounded_enemy_side(oe, ei) != after_facing);
                    const int16_t oe_doom = oe.powers.get(PowerId::DOOM_POWER);
                    const bool oe_undying = ((p.necro_relic_mask & NRF_UNDYING_SIGIL) != 0) && (oe_doom > 0) && (oe.hp <= oe_doom);
                    int32_t per_hit_after = calc_attack_damage(oe.intent_dmg, oe.powers, p.powers, false, true, 0, after_back, false, false, false, has_krane, oe_undying);
                    if (p_intangible && per_hit_after > 1) per_hit_after = 1;
                    int32_t after_inc = per_hit_after * oe.intent_hits;
                    inc_saved_from_enemies += (enemy_incoming[ei] - after_inc);
                }
            }
        }
    } else if (c.id == CardId::MEMENTO_MORI && is_atk && total_hits > 0 && alive_count > 0) {
        // MementoMori deterministically targets the lowest-HP alive targetable enemy!
        int lowest_idx = -1;
        int32_t lowest_hp = 0x7FFFFFFF;
        for (int ei = 0; ei < s.num_enemies && ei < MAX_ENEMIES; ++ei) {
            if (s.enemies[ei].alive && !(s.enemies[ei].flags & EF_REVIVING)) {
                if (s.enemies[ei].hp < lowest_hp) {
                    lowest_hp = s.enemies[ei].hp;
                    lowest_idx = ei;
                }
            }
        }
        if (lowest_idx >= 0) {
            int32_t d = 0, hd = 0, ir = 0;
            bool k = false, dv = false;
            eval_enemy_hit(lowest_idx, d, hd, k, ir, dv);
            out.total_dmg = d;
            out.hp_dmg = hd;
            out.kills_target = k ? 1.0f : 0.0f;
            killed_cnt = k ? 1 : 0;
            inc_saved_from_enemies = ir;
            const EnemyState& te = s.enemies[lowest_idx];
            out.hp_frac_removed = (te.hp > 0) ? std::min(1.0f, static_cast<float>(hd) / static_cast<float>(te.hp)) : 0.0f;
            if (dv) out.vuln_applied = 1.0f;
        }
    } else if (m.target == TT_ALL_ENEMY) {
        int32_t tot_ehp = 0;
        for (int ei = 0; ei < s.num_enemies && ei < MAX_ENEMIES; ++ei) {
            if (!s.enemies[ei].alive || (s.enemies[ei].flags & EF_REVIVING)) continue;
            tot_ehp += s.enemies[ei].hp;
            int32_t d = 0, hd = 0, ir = 0;
            bool k = false, dv = false;
            eval_enemy_hit(ei, d, hd, k, ir, dv);
            apply_rem_dmg(ei, d, hd, k);
            out.total_dmg += d;
            out.hp_dmg += hd;
            if (k) killed_cnt++;
            inc_saved_from_enemies += ir;
            if ((applies_vuln && s.enemies[ei].powers.get(PowerId::ARTIFACT_POWER) == 0) || dv) out.vuln_applied = 1.0f;
        }
        out.kills_target = (alive_count > 0) ? (static_cast<float>(killed_cnt) / static_cast<float>(alive_count)) : 0.0f;
        out.hp_frac_removed = (tot_ehp > 0) ? std::min(1.0f, static_cast<float>(out.hp_dmg) / static_cast<float>(tot_ehp)) : 0.0f;
    } else if (m.target == TT_RANDOM && is_atk && total_hits > 0 && alive_count > 0) {
        // Expected damage averaged across alive targets (strictly permutation-invariant!)
        int64_t sum_d = 0, sum_hd = 0;
        int32_t tot_ehp = 0;
        for (int ei = 0; ei < s.num_enemies && ei < MAX_ENEMIES; ++ei) {
            if (!s.enemies[ei].alive || (s.enemies[ei].flags & EF_REVIVING)) continue;
            tot_ehp += s.enemies[ei].hp;
            int32_t d = 0, hd = 0, ir = 0;
            bool k = false, dv = false;
            eval_enemy_hit(ei, d, hd, k, ir, dv);
            sum_d += d;
            sum_hd += hd;
            if (dv) out.vuln_applied = 1.0f;
        }
        out.total_dmg = static_cast<int32_t>(sum_d / alive_count);
        out.hp_dmg = static_cast<int32_t>(sum_hd / alive_count);
        out.hp_frac_removed = (tot_ehp > 0) ? std::min(1.0f, static_cast<float>(out.hp_dmg) / static_cast<float>(tot_ehp)) : 0.0f;
    }

    // Extra relic-triggered damage: LostWisp (8 AOE unpowered on Power) & ForgottenSoul (1 random unpowered on Exhaust)
    if (m.type == CT_POWER && (p.event_relic_mask & ERF_LOST_WISP) && alive_count > 0) {
        int32_t tot_ehp = 0;
        for (int ei = 0; ei < s.num_enemies && ei < MAX_ENEMIES; ++ei) {
            const EnemyState& e = s.enemies[ei];
            if (!e.alive || (e.flags & EF_REVIVING)) continue;
            tot_ehp += e.hp;
            int32_t wd = (e.powers.get(PowerId::INTANGIBLE_POWER) > 0) ? 1 : 8;
            int32_t whd = std::max<int32_t>(0, wd - static_cast<int32_t>(e.block));
            out.total_dmg += wd;
            out.hp_dmg += whd;
            if (!(e.flags & EF_ABOUT_TO_BLOW) && whd >= e.hp) {
                killed_cnt++;
                inc_saved_from_enemies += enemy_incoming[ei];
            }
        }
        out.kills_target = std::max(out.kills_target, static_cast<float>(killed_cnt) / static_cast<float>(alive_count));
        if (tot_ehp > 0) out.hp_frac_removed = std::min(1.0f, std::max(out.hp_frac_removed, static_cast<float>(out.hp_dmg) / static_cast<float>(tot_ehp)));
    }
    if (will_exhaust && (p.event_relic_mask & ERF_FORGOTTEN_SOUL) && alive_count > 0) {
        out.total_dmg += 1;
        out.hp_dmg += 1;
    }
    if (p.character == CHAR_REGENT && alive_count > 0) {
        const int16_t bh = p.powers.get(PowerId::BLACK_HOLE_POWER);
        if (bh > 0) {
            const int32_t bh_scost = (m.meta_flags & CMF_XSTAR)
                ? static_cast<int32_t>(p.stars)
                : static_cast<int32_t>(get_card_star_cost_in_combat(s, c, m));
            const bool card_grants_stars = (c.id == CardId::VENERATE || c.id == CardId::GATHER_LIGHT ||
                                            c.id == CardId::GLOW || c.id == CardId::SOLAR_STRIKE ||
                                            c.id == CardId::SHINING_STRIKE || c.id == CardId::ROYAL_GAMBLE ||
                                            c.id == CardId::BIG_BANG || c.id == CardId::HIDDEN_CACHE);
            const bool throne_grants_stars = (p.powers.get(PowerId::THE_SEALED_THRONE_POWER) > 0);
            const int32_t bh_procs = (bh_scost > 0 ? 1 : 0) + (card_grants_stars ? 1 : 0) + (throne_grants_stars ? 1 : 0);
            if (bh_procs > 0) {
                int32_t tot_ehp = 0;
                for (int ei = 0; ei < s.num_enemies && ei < MAX_ENEMIES; ++ei) {
                    const EnemyState& e = s.enemies[ei];
                    if (!e.alive || (e.flags & EF_REVIVING)) continue;
                    tot_ehp += e.hp;
                    if (e_dead[ei]) continue;
                    const int32_t bd = ((e.powers.get(PowerId::INTANGIBLE_POWER) > 0) ? 1 : static_cast<int32_t>(bh)) * bh_procs;
                    const int32_t bhd = std::max<int32_t>(0, bd - e_rem_blk[ei]);
                    out.total_dmg += bd;
                    out.hp_dmg += bhd;
                    const bool bh_killed = !(e.flags & EF_ABOUT_TO_BLOW) && (bhd >= e_rem_hp[ei]);
                    apply_rem_dmg(ei, bd, bhd, bh_killed);
                    if (bh_killed) {
                        killed_cnt++;
                        inc_saved_from_enemies += enemy_incoming[ei];
                    }
                }
                if (target_idx >= 0 && target_idx < MAX_ENEMIES && e_dead[target_idx]) {
                    out.kills_target = 1.0f;
                } else {
                    out.kills_target = std::max(out.kills_target, static_cast<float>(killed_cnt) / static_cast<float>(alive_count));
                }
                if (tot_ehp > 0) out.hp_frac_removed = std::min(1.0f, std::max(out.hp_frac_removed, static_cast<float>(out.hp_dmg) / static_cast<float>(tot_ehp)));
            }
        }
    }
    if (p.character == CHAR_DEFECT && alive_count > 0) {
        if (c.id == CardId::SUNDER && out.kills_target >= 1.0f) {
            out.net_energy += 3;
        }
        // 1-ply Orb Evoke / TeslaCoil damage preview (Dark deterministic lowest-HP, Glass AoE, Lightning expected + Thunder)
        auto apply_orb_dmg_1ply = [&](const OrbSlot& o, int32_t times, bool is_evoke, int explicit_ti) {
            if (times <= 0) return;
            int32_t tot_ehp = 0;
            for (int ei = 0; ei < s.num_enemies && ei < MAX_ENEMIES; ++ei) {
                if (s.enemies[ei].alive && !(s.enemies[ei].flags & EF_REVIVING)) tot_ehp += s.enemies[ei].hp;
            }
            if (o.type == ORB_DARK && is_evoke && o.charge > 0) {
                for (int t = 0; t < times; ++t) {
                    int low = -1;
                    int32_t low_hp = 0x7FFFFFFF;
                    for (int ei = 0; ei < s.num_enemies && ei < MAX_ENEMIES; ++ei) {
                        const EnemyState& e = s.enemies[ei];
                        if (e.alive && !(e.flags & EF_REVIVING) && !e_dead[ei] && e_rem_hp[ei] < low_hp) {
                            low_hp = e_rem_hp[ei];
                            low = ei;
                        }
                    }
                    if (low < 0) break;
                    const int32_t d = (s.enemies[low].powers.get(PowerId::INTANGIBLE_POWER) > 0) ? 1 : static_cast<int32_t>(o.charge);
                    const int32_t hd = std::max<int32_t>(0, d - e_rem_blk[low]);
                    out.total_dmg += d;
                    out.hp_dmg += hd;
                    const bool k = !(s.enemies[low].flags & EF_ABOUT_TO_BLOW) && (hd >= e_rem_hp[low]);
                    apply_rem_dmg(low, d, hd, k);
                    if (k) { killed_cnt++; inc_saved_from_enemies += enemy_incoming[low]; }
                }
            } else if (o.type == ORB_GLASS) {
                const int32_t base_v = modify_orb_value(s, static_cast<int32_t>(o.charge), ORB_GLASS);
                const int32_t dmg_each = is_evoke ? (base_v * 2) : base_v;
                if (dmg_each > 0) {
                    for (int ei = 0; ei < s.num_enemies && ei < MAX_ENEMIES; ++ei) {
                        const EnemyState& e = s.enemies[ei];
                        if (!e.alive || (e.flags & EF_REVIVING) || e_dead[ei]) continue;
                        const int32_t d = ((e.powers.get(PowerId::INTANGIBLE_POWER) > 0) ? 1 : dmg_each) * times;
                        const int32_t hd = std::max<int32_t>(0, d - e_rem_blk[ei]);
                        out.total_dmg += d;
                        out.hp_dmg += hd;
                        const bool k = !(e.flags & EF_ABOUT_TO_BLOW) && (hd >= e_rem_hp[ei]);
                        apply_rem_dmg(ei, d, hd, k);
                        if (k) { killed_cnt++; inc_saved_from_enemies += enemy_incoming[ei]; }
                    }
                }
            } else if (o.type == ORB_LIGHTNING) {
                const int32_t base_v = modify_orb_value(s, is_evoke ? 8 : 3, ORB_LIGHTNING);
                const int32_t th_v = is_evoke ? static_cast<int32_t>(p.powers.get(PowerId::THUNDER_POWER)) : 0;
                const int32_t per_hit = base_v + th_v;
                if (per_hit > 0) {
                    int single_ei = explicit_ti;
                    if (single_ei < 0) {
                        int rem_alive = 0, last_ei = -1;
                        for (int ei = 0; ei < s.num_enemies && ei < MAX_ENEMIES; ++ei) {
                            if (s.enemies[ei].alive && !(s.enemies[ei].flags & EF_REVIVING) && !e_dead[ei]) {
                                rem_alive++; last_ei = ei;
                            }
                        }
                        if (rem_alive == 1) single_ei = last_ei;
                    }
                    if (single_ei >= 0 && single_ei < MAX_ENEMIES && !e_dead[single_ei] && s.enemies[single_ei].alive) {
                        const int32_t d = ((s.enemies[single_ei].powers.get(PowerId::INTANGIBLE_POWER) > 0) ? 1 : per_hit) * times;
                        const int32_t hd = std::max<int32_t>(0, d - e_rem_blk[single_ei]);
                        out.total_dmg += d;
                        out.hp_dmg += hd;
                        const bool k = !(s.enemies[single_ei].flags & EF_ABOUT_TO_BLOW) && (hd >= e_rem_hp[single_ei]);
                        apply_rem_dmg(single_ei, d, hd, k);
                        if (k) { killed_cnt++; inc_saved_from_enemies += enemy_incoming[single_ei]; }
                    } else {
                        out.total_dmg += per_hit * times;
                        out.hp_dmg += per_hit * times;
                    }
                }
            }
            if (target_idx >= 0 && target_idx < MAX_ENEMIES && e_dead[target_idx]) out.kills_target = 1.0f;
            else out.kills_target = std::max(out.kills_target, static_cast<float>(killed_cnt) / static_cast<float>(alive_count));
            if (tot_ehp > 0) out.hp_frac_removed = std::min(1.0f, std::max(out.hp_frac_removed, static_cast<float>(out.hp_dmg) / static_cast<float>(tot_ehp)));
        };
        const int32_t play_mult = std::max<int32_t>(1, ench_play_mult);
        if (p.orb_count > 0) {
            if (c.id == CardId::DUALCAST) {
                const int32_t n_ev = std::min<int32_t>(play_mult, static_cast<int32_t>(p.orb_count));
                for (int32_t k = 0; k < n_ev; ++k) apply_orb_dmg_1ply(p.orbs[k], 2, true, -1);
            } else if (c.id == CardId::QUADCAST) {
                const int32_t n_ev = std::min<int32_t>(play_mult, static_cast<int32_t>(p.orb_count));
                for (int32_t k = 0; k < n_ev; ++k) apply_orb_dmg_1ply(p.orbs[k], 4, true, -1);
            } else if (c.id == CardId::MULTI_CAST) {
                const int32_t x_ev = std::max<int32_t>(0, static_cast<int32_t>(p.energy)) + ((rlo & RF_CHEMICAL_X) ? 2 : 0) + (upg ? 1 : 0);
                const int32_t n_ev = std::min<int32_t>(play_mult, static_cast<int32_t>(p.orb_count));
                for (int32_t k = 0; k < n_ev; ++k) apply_orb_dmg_1ply(p.orbs[k], x_ev, true, -1);
            } else if (c.id == CardId::SHATTER) {
                for (int oi = 0; oi < p.orb_count && oi < MAX_ORBS; ++oi) apply_orb_dmg_1ply(p.orbs[oi], 2, true, -1);
            } else if (c.id == CardId::TESLA_COIL) {
                const int32_t trigs = (upg ? 2 : 1) * play_mult;
                for (int oi = 0; oi < p.orb_count && oi < MAX_ORBS; ++oi) {
                    if (p.orbs[oi].type == ORB_LIGHTNING) apply_orb_dmg_1ply(p.orbs[oi], trigs, false, target_idx);
                }
            }
        }
        // Overflow & self-evoke damage from Channel cards + StormPower!
        for (int evi = 0; evi < defect_ev_prev.count; ++evi) {
            apply_orb_dmg_1ply(defect_ev_prev.evoked[evi], 1, true, -1);
        }
        // Metronome 7th-orb 30 unpowered AoE damage trigger!
        if ((p.defect_relic_mask & DRF_METRONOME) && p.metronome_orbs_channeled < 7 &&
            static_cast<int32_t>(p.metronome_orbs_channeled) + defect_ev_prev.total_channeled >= 7) {
            int32_t tot_ehp = 0;
            for (int ei = 0; ei < s.num_enemies && ei < MAX_ENEMIES; ++ei) {
                if (s.enemies[ei].alive && !(s.enemies[ei].flags & EF_REVIVING)) tot_ehp += s.enemies[ei].hp;
            }
            for (int ei = 0; ei < s.num_enemies && ei < MAX_ENEMIES; ++ei) {
                const EnemyState& e = s.enemies[ei];
                if (!e.alive || (e.flags & EF_REVIVING) || e_dead[ei]) continue;
                const int32_t d = (e.powers.get(PowerId::INTANGIBLE_POWER) > 0) ? 1 : 30;
                const int32_t hd = std::max<int32_t>(0, d - e_rem_blk[ei]);
                out.total_dmg += d;
                out.hp_dmg += hd;
                const bool k = !(e.flags & EF_ABOUT_TO_BLOW) && (hd >= e_rem_hp[ei]);
                apply_rem_dmg(ei, d, hd, k);
                if (k) { killed_cnt++; inc_saved_from_enemies += enemy_incoming[ei]; }
            }
            if (target_idx >= 0 && target_idx < MAX_ENEMIES && e_dead[target_idx]) out.kills_target = 1.0f;
            else out.kills_target = std::max(out.kills_target, static_cast<float>(killed_cnt) / static_cast<float>(alive_count));
            if (tot_ehp > 0) out.hp_frac_removed = std::min(1.0f, std::max(out.hp_frac_removed, static_cast<float>(out.hp_dmg) / static_cast<float>(tot_ehp)));
        }
    }

    out.kills_all = (alive_count > 0 && killed_cnt >= alive_count) ? 1.0f : 0.0f;

    // Exact reduction in turn-end unblocked incoming damage:
    // 1. Wuppy (WuppysLoyaltyPower::ModifyPreBlockDamageTarget) absorbs enemy powered attacks PRE-BLOCK!
    // 2. Player Block absorbs remaining damage.
    // 3. Osty (DieForYouPower::ModifyUnblockedDamageTarget) absorbs unblocked enemy powered attacks!
    const int32_t wuppy_hp = std::max<int32_t>(0, static_cast<int32_t>(p.wuppy_hp));
    const int32_t atk_inc_before = (sum_enemy_incoming >= 0) ? sum_enemy_incoming : total_incoming;
    const int32_t atk_inc_after  = std::max<int32_t>(0, atk_inc_before - inc_saved_from_enemies);
    const int32_t wuppy_abs_before = std::min<int32_t>(wuppy_hp, atk_inc_before);
    const int32_t wuppy_abs_after  = std::min<int32_t>(wuppy_hp, atk_inc_after);
    const int32_t post_wuppy_atk_before = atk_inc_before - wuppy_abs_before;
    const int32_t post_wuppy_atk_after  = atk_inc_after - wuppy_abs_after;
    int32_t osty_hp_before = (p.character == CHAR_NECROBINDER && p.osty_alive) ? static_cast<int32_t>(p.osty_hp) : 0;
    int32_t osty_hp_after = osty_hp_before;
    if (p.character == CHAR_NECROBINDER) {
        if (c.id == CardId::BONE_SHARDS || c.id == CardId::SACRIFICE) {
            osty_hp_after = 0;
        } else {
            const int32_t mult = std::max<int32_t>(1, ench_play_mult);
            const int32_t mag1 = upg ? m.upg_magic : m.base_magic;
            if (c.id == CardId::SPUR) {
                // Spur summons mag1 (raising max_hp & hp) then heals upg?7:5 capped at new osty_max_hp!
                int32_t cur_max = p.osty_alive ? static_cast<int32_t>(p.osty_max_hp) : 0;
                int32_t new_max = cur_max + mag1 * mult;
                int32_t new_hp  = osty_hp_before + (mag1 + (upg ? 7 : 5)) * mult;
                osty_hp_after = std::min<int32_t>(new_max, new_hp);
            } else {
                int32_t sum_add = 0;
                if (c.id == CardId::BODYGUARD || c.id == CardId::AFTERLIFE || c.id == CardId::REANIMATE ||
                    c.id == CardId::CLEANSE || c.id == CardId::PULL_AGGRO || c.id == CardId::NECRO_MASTERY) {
                    sum_add = mag1 * mult;
                } else if (c.id == CardId::DIRGE) {
                    int32_t x_val = std::max<int32_t>(0, p.energy) + ((rlo & RF_CHEMICAL_X) ? 2 : 0);
                    sum_add = mag1 * x_val * mult;
                } else if (c.id == CardId::SOUL) {
                    int16_t dl = p.powers.get(PowerId::DEVOUR_LIFE_POWER);
                    if (dl > 0) sum_add = static_cast<int32_t>(dl) * mult;
                }
                if (sum_add > 0) osty_hp_after += sum_add;
            }
        }
    }
    int32_t non_atk_inc = std::max<int32_t>(0, total_incoming - atk_inc_before);
    int32_t rem_blk_before = std::max<int32_t>(0, static_cast<int32_t>(p.block) - non_atk_inc);
    int32_t osty_abs_before = (osty_hp_before > 0) ? std::min<int32_t>(osty_hp_before, std::max<int32_t>(0, post_wuppy_atk_before - rem_blk_before)) : 0;
    int32_t unblk_before = std::max<int32_t>(0, (non_atk_inc + post_wuppy_atk_before) - static_cast<int32_t>(p.block) - osty_abs_before);
    int32_t rem_blk_after = std::max<int32_t>(0, static_cast<int32_t>(p.block) + blk_gain - non_atk_inc);
    int32_t osty_abs_after = (osty_hp_after > 0) ? std::min<int32_t>(osty_hp_after, std::max<int32_t>(0, post_wuppy_atk_after - rem_blk_after)) : 0;
    int32_t unblk_after  = std::max<int32_t>(0, (non_atk_inc + post_wuppy_atk_after) - (static_cast<int32_t>(p.block) + blk_gain) - osty_abs_after);
    out.inc_reduction = unblk_before - unblk_after;
    return out;
}

// ============================================================================
// E2E v2 Observation + Dynamic Legal Candidate Encoder
// ============================================================================
// Strictly No-S/L, 100% Position-Independent / Permutation-Equivariant!
inline void encode_raw_active_obs(
    const RunState& r,
    float* globals,             // float[OBS_BASE_GLOBAL_F]
    int32_t* tok_types,         // int32[OBS_RAW_MAX_TOKENS]
    int32_t* tok_eids,          // int32[OBS_RAW_MAX_TOKENS]
    float* tok_feats,           // float[OBS_RAW_MAX_TOKENS * OBS_TOKEN_F]
    float* relic_bits,          // float[OBS_BASE_RELIC_BITS]
    uint8_t* cand_mask,         // uint8[OBS_MAX_CANDS]
    int16_t* cand_src_tok,      // int16[OBS_MAX_CANDS]  (0=Global/Self, 2+k = entity token k)
    int16_t* cand_dst_tok,      // int16[OBS_MAX_CANDS]  (0=Global/Self, 2+k = entity token k)
    int16_t* cand_sem_type,     // int16[OBS_MAX_CANDS]
    float* cand_feats,          // float[OBS_MAX_CANDS * OBS_CAND_F]
    int32_t* cand_env_act_id,   // int32[OBS_MAX_CANDS]  (internal env action id, NEVER fed to NN!)
    uint8_t* is_macro_out,
    bool map_dag_v32 = false) noexcept
{
    std::memset(globals,         0, sizeof(float)   * OBS_BASE_GLOBAL_F);
    std::memset(tok_types,       0, sizeof(int32_t) * OBS_RAW_MAX_TOKENS);
    std::memset(tok_eids,        0, sizeof(int32_t) * OBS_RAW_MAX_TOKENS);
    std::memset(tok_feats,       0, sizeof(float)   * OBS_RAW_MAX_TOKENS * OBS_TOKEN_F);
    std::memset(relic_bits,      0, sizeof(float)   * OBS_BASE_RELIC_BITS);
    std::memset(cand_mask,       0, sizeof(uint8_t) * OBS_MAX_CANDS);
    std::memset(cand_src_tok,    0, sizeof(int16_t) * OBS_MAX_CANDS);
    std::memset(cand_dst_tok,    0, sizeof(int16_t) * OBS_MAX_CANDS);
    std::memset(cand_sem_type,   0, sizeof(int16_t) * OBS_MAX_CANDS);
    std::memset(cand_feats,      0, sizeof(float)   * OBS_MAX_CANDS * OBS_CAND_F);
    std::memset(cand_env_act_id, 0, sizeof(int32_t) * OBS_MAX_CANDS);

    const bool in_combat = (r.phase == PHASE_COMBAT && !r.done);
    if (is_macro_out) *is_macro_out = in_combat ? 0 : 1;

    // -------------------------------------------------------------------------
    // 1. 192-bit full Relic Vector (permutation-invariant!)
    // -------------------------------------------------------------------------
    const uint64_t rlo = r.combat_relic_lo;
    const uint64_t rhi = r.combat_relic_hi;
    const uint64_t rma = r.macro_relic_mask;
    if (rlo) { uint64_t m = rlo; while (m) { int b = __builtin_ctzll(m); m &= (m - 1); relic_bits[b] = 1.0f; } }
    if (rhi) { uint64_t m = rhi; while (m) { int b = __builtin_ctzll(m); m &= (m - 1); relic_bits[64 + b] = 1.0f; } }
    if (rma) { uint64_t m = rma; while (m) { int b = __builtin_ctzll(m); m &= (m - 1); relic_bits[128 + b] = 1.0f; } }
    // For single-character Silent models, map the 9 Silent class relics onto 8 Ironclad-only RF_* slots
    // (12, 13, 23..28 — always 0 for Silent) + 1 unused macro_relic_mask bit (128+61=189), keeping OBS_RELIC_BITS=208 unchanged!
    if (r.character == CHAR_SILENT && r.silent_relic_mask != 0) {
        static constexpr int kSilentRelicBitSlots[9] = {12, 13, 23, 24, 25, 26, 27, 28, 189};
        const uint16_t srm = r.silent_relic_mask;
        for (int b = 0; b < 9; ++b) {
            if (srm & (1u << b)) relic_bits[kSilentRelicBitSlots[b]] = 1.0f;
        }
    } else if (r.character == CHAR_FOOL && r.fool_relic_mask != 0) {
        static constexpr int kFoolRelicBitSlots[9] = {12, 13, 23, 24, 25, 26, 27, 28, 189};
        const uint16_t frm = r.fool_relic_mask;
        for (int b = 0; b < 9; ++b) {
            if (frm & (1u << b)) relic_bits[kFoolRelicBitSlots[b]] = 1.0f;
        }
    } else if (r.character == CHAR_NECROBINDER && r.necro_relic_mask != 0) {
        static constexpr int kNecroRelicBitSlots[9] = {12, 13, 23, 24, 25, 26, 27, 28, 189};
        const uint16_t nrm = r.necro_relic_mask;
        for (int b = 0; b < 9; ++b) {
            if (nrm & (1u << b)) relic_bits[kNecroRelicBitSlots[b]] = 1.0f;
        }
    } else if (r.character == CHAR_REGENT && r.regent_relic_mask != 0) {
        static constexpr int kRegentRelicBitSlots[9] = {12, 13, 23, 24, 25, 26, 27, 28, 189};
        const uint16_t rrm = r.regent_relic_mask;
        for (int b = 0; b < 9; ++b) {
            if (rrm & (1u << b)) relic_bits[kRegentRelicBitSlots[b]] = 1.0f;
        }
    } else if (r.character == CHAR_DEFECT && r.defect_relic_mask != 0) {
        static constexpr int kDefectRelicBitSlots[9] = {12, 13, 23, 24, 25, 26, 27, 28, 189};
        const uint16_t drm = r.defect_relic_mask;
        for (int b = 0; b < 9; ++b) {
            if (drm & (1u << b)) relic_bits[kDefectRelicBitSlots[b]] = 1.0f;
        }
    }

    // -------------------------------------------------------------------------
    // 2. Global Features (OBS_BASE_GLOBAL_F = 128, strictly permutation-invariant!)
    // -------------------------------------------------------------------------
    if (r.phase < 12) globals[r.phase] = 1.0f;
    if (r.biome < 4)  globals[12 + r.biome] = 1.0f;

    const int16_t cur_hp  = in_combat ? r.combat.player.hp : r.hp;
    const int16_t cur_mhp = in_combat ? r.combat.player.max_hp : r.max_hp;
    const int rows_left   = std::max(0, r.map.final_row() - static_cast<int>(r.map.cur_row));

    globals[16] = static_cast<float>(r.act) / 3.0f;
    globals[17] = static_cast<float>(r.floor) / 50.0f;
    globals[18] = static_cast<float>(r.map.cur_row) / 17.0f;
    globals[19] = static_cast<float>(rows_left) / 17.0f;
    globals[20] = static_cast<float>(r.ascension) / 10.0f;
    globals[21] = static_cast<float>(cur_hp) / 100.0f;
    globals[22] = cur_mhp > 0 ? static_cast<float>(cur_hp) / static_cast<float>(cur_mhp) : 0.0f;
    globals[23] = static_cast<float>(cur_mhp) / 100.0f;
    globals[24] = static_cast<float>(r.gold) / 300.0f;
    globals[25] = static_cast<float>(r.removals_used) / 5.0f;
    globals[26] = static_cast<float>(r.potion_slots) / 5.0f;
    globals[27] = static_cast<float>(in_combat ? r.combat.player.potions_held_count : r.potions_held) / 5.0f;
    globals[28] = static_cast<float>(r.deck_count) / 40.0f;
    globals[29] = static_cast<float>(r.base_max_energy) / 5.0f;
    globals[30] = static_cast<float>(r.elites_killed) / 10.0f;
    globals[31] = static_cast<float>(r.winged_boots_charges) / 3.0f;

    globals[32] = r.card_rare_offset;
    globals[33] = r.unk_monster_odds;
    globals[34] = r.unk_treasure_odds;
    globals[35] = r.unk_shop_odds;
    globals[36] = r.potion_drop_odds;
    globals[37] = (r.phase == PHASE_SHOP && !r.in_fake_shop) ? (static_cast<float>(r.shop.remove_price) / 200.0f) : 0.0f;
    globals[38] = static_cast<float>(r.girya_lifts) / 3.0f;
    const uint8_t jp_ctr = (r.phase == PHASE_COMBAT) ? r.combat.player.joss_paper_ctr : r.joss_paper_ctr;
    globals[39] = static_cast<float>(jp_ctr) / 5.0f;

    const int mr = std::clamp<int>(r.map.cur_row, 0, MAX_MAP_ROWS - 1);
    const int mc = std::clamp<int>(r.map.cur_col, 0, MAP_WIDTH - 1);
    globals[40] = static_cast<float>(r.map.max_elites_ahead[mr][mc]) / 6.0f;
    globals[41] = static_cast<float>(r.map.max_rests_ahead[mr][mc]) / 6.0f;
    globals[42] = static_cast<float>(r.map.max_shops_ahead[mr][mc]) / 3.0f;
    globals[43] = static_cast<float>(r.map.max_unknowns_ahead[mr][mc]) / 10.0f;
    globals[44] = static_cast<float>(r.map.dist_to_rest[mr][mc]) / 10.0f;
    globals[45] = static_cast<float>(r.map.dist_to_shop[mr][mc]) / 10.0f;
    globals[46] = static_cast<float>(r.map.dist_to_elite[mr][mc]) / 10.0f;
    globals[47] = r.map.has_second_boss ? 1.0f : 0.0f;

    // Master Deck aggregate stats (strictly permutation-invariant!)
    {
        int atk = 0, skl = 0, pwr = 0, bad = 0, upg = 0, ench = 0, strikes = 0, cost_sum = 0;
        for (int i = 0; i < r.deck_count; ++i) {
            const MasterCard& c = r.deck[i];
            const CardMeta cm = get_card_meta(c.id);
            const CardType ct = get_master_card_type(c);
            if (ct == CT_ATTACK) atk++;
            else if (ct == CT_SKILL) skl++;
            else if (ct == CT_POWER) pwr++;
            else bad++;
            if (c.upgraded) upg++;
            if (c.enchant_id != 0) ench++;
            if (cm.meta_flags & CMF_STRIKE) strikes++;
            int cc = cm.cost;
            if (c.upgraded) {
                if (cm.meta_flags & CMF_UPG_COST2) cc = std::max(0, cc - 2);
                else if (cm.meta_flags & CMF_UPG_COST1) cc = std::max(0, cc - 1);
            }
            cost_sum += std::max(0, cc);
        }
        float inv = r.deck_count > 0 ? 1.0f / static_cast<float>(r.deck_count) : 0.0f;
        globals[48] = atk * inv;
        globals[49] = skl * inv;
        globals[50] = pwr * inv;
        globals[51] = bad * inv;
        globals[52] = (cost_sum * inv) / 3.0f;
        globals[53] = upg * inv;
        globals[54] = ench * inv;
        globals[55] = static_cast<float>(strikes) / 10.0f;
    }

    globals[114] = static_cast<float>(r.deck_sel_enchant_id) / 22.0f;
    globals[115] = static_cast<float>(r.deck_sel_enchant_amt) / 10.0f;
    globals[116] = static_cast<float>(r.deck_sel_purpose) / 6.0f;
    globals[117] = static_cast<float>(r.deck_sel_remaining) / 4.0f;
    globals[118] = static_cast<float>(r.boss_stage);
    globals[119] = static_cast<float>(r.cur_event_id) / 107.0f;
    if (r.character == CHAR_SILENT) {
        globals[79] = 1.0f; // Character=Silent indicator (0.0f for Ironclad in macro; Corruption in IC combat)
    } else if (r.character == CHAR_FOOL) {
        globals[79] = -1.0f; // Character=Fool indicator (-1.0f in macro and combat)
    } else if (r.character == CHAR_NECROBINDER) {
        globals[79] = 2.0f; // Character=Necrobinder indicator (2.0f in macro and combat)
    } else if (r.character == CHAR_REGENT) {
        globals[79] = -2.0f; // Character=Regent indicator (-2.0f in macro and combat)
    } else if (r.character == CHAR_DEFECT) {
        globals[79] = 3.0f; // Character=Defect indicator (+3.0f in macro and combat)
    }

    // -------------------------------------------------------------------------
    // Token & Candidate push helpers
    // -------------------------------------------------------------------------
    int tok_cursor = 0;
    auto push_token = [&](ObsTokenType tt, int32_t eid, int16_t* out_seq_idx = nullptr) -> float* {
        if (tok_cursor >= OBS_RAW_MAX_TOKENS) {
            if (out_seq_idx) *out_seq_idx = 0; // Fallback to global token if full
            return nullptr;
        }
        tok_types[tok_cursor] = static_cast<int32_t>(tt);
        tok_eids[tok_cursor]  = eid;
        float* f = tok_feats + tok_cursor * OBS_TOKEN_F;
        if (out_seq_idx) *out_seq_idx = static_cast<int16_t>(OBS_GLOBAL_TOKENS + tok_cursor);
        tok_cursor++;
        return f;
    };

    int cand_cursor = 0;
    auto push_cand = [&](int16_t src_seq, int16_t dst_seq, CandSemType sem, int32_t env_act) -> float* {
        if (cand_cursor >= OBS_MAX_CANDS) return nullptr;
        cand_mask[cand_cursor]       = 1;
        cand_src_tok[cand_cursor]    = src_seq;
        cand_dst_tok[cand_cursor]    = dst_seq;
        cand_sem_type[cand_cursor]   = static_cast<int16_t>(sem);
        cand_env_act_id[cand_cursor] = env_act;
        float* cf = cand_feats + cand_cursor * OBS_CAND_F;
        cand_cursor++;
        return cf;
    };

    // Potion belt tokens (emitted early so both Combat potions and Macro OOC drink/discard/replace can point to them!)
    int16_t potion_seq_idx[MAX_POTIONS] = {};
    const int n_pot_slots = std::min<int>(r.potion_slots, MAX_POTIONS);
    const uint8_t cur_pots_held = in_combat ? r.combat.player.potions_held_count : r.potions_held;
    for (int i = 0; i < n_pot_slots; ++i) {
        PotionId pid = in_combat ? r.combat.player.potions[i] : r.potions[i];
        if (pid == PotionId::NONE) continue;
        float* f = push_token(TOK_POTION, ent_potion(pid), &potion_seq_idx[i]);
        if (f) {
            const PotionMeta pm = get_potion_meta(pid);
            f[0] = 1.0f;
            // ZERO slot index! Strictly semantic potion features:
            f[1] = (pm.target == TT_ANY_ENEMY) ? 1.0f : 0.0f;
            f[2] = pm.usable_in_combat ? 1.0f : 0.0f;
            f[3] = is_potion_usable_ooc(pid, r) ? 1.0f : 0.0f;
            f[4] = (pid == PotionId::BLOOD_POTION) ? 1.0f : 0.0f;
            f[5] = (pid == PotionId::FRUIT_JUICE) ? 1.0f : 0.0f;
            f[6] = (pid == PotionId::ENTROPIC_BREW) ? 1.0f : 0.0f;
            f[7] = (pid == PotionId::FAIRY_IN_A_BOTTLE) ? 1.0f : 0.0f;
            f[8] = (cur_pots_held >= r.potion_slots) ? 1.0f : 0.0f;
        }
    }

    // -------------------------------------------------------------------------
    // 3. Phase-Specific Candidate-Referenced Tokens & Legal Candidate Actions
    // -------------------------------------------------------------------------
    if (r.done || r.phase == PHASE_DONE) {
        push_cand(0, 0, CSEM_END_TURN, 0);
    } else if (in_combat) {
        const auto& s = r.combat;
        const auto& p = s.player;
        static constexpr PowerMap kEmptyPm{};

        // Single-pass player powers
        int16_t p_disint = 0, p_constrict = 0, p_gigant = 0, p_corrupt = 0;
        int16_t p_free_atk = 0, p_free_skl = 0, p_dampen = 0, p_tangled = 0;
        int16_t p_burst = 0, p_accuracy = 0, p_phantom = 0, p_afterimage = 0;
        int16_t p_envenom = 0, p_fumes = 0, p_wlp = 0, p_accel = 0;
        int16_t p_aim = 0, p_stretch = 0, p_quietus = 0, p_honing = 0;
        int16_t p_serrated = 0, p_kiverse = 0, p_explosive_arrows = 0;
        int16_t p_all_is_well = 0, p_encore = 0;
        int16_t p_calcify = 0, p_shroud = 0, p_danse = 0, p_lethality = 0;
        int16_t p_sleight = 0, p_veilpiercer = 0, p_necro_mastery = 0, p_reaper_form = 0, p_summon_next = 0;
        int16_t p_star_next = 0, p_genesis = 0, p_furnace = 0, p_black_hole = 0;
        int16_t p_child_of_stars = 0, p_parry = 0, p_seeking_edge = 0, p_sword_sage = 0;
        int16_t p_void_form = 0, p_sealed_throne = 0;
        for (int pi = 0; pi < p.powers.count; ++pi) {
            const PowerSlot& ps = p.powers.slots[pi];
            switch (ps.id) {
                case PowerId::STRENGTH_POWER:       globals[72] = ps.amount / 10.0f; break;
                case PowerId::DEXTERITY_POWER:      globals[73] = ps.amount / 10.0f; break;
                case PowerId::VULNERABLE_POWER:     globals[74] = ps.amount / 5.0f; break;
                case PowerId::WEAK_POWER:           globals[75] = ps.amount / 5.0f; break;
                case PowerId::FRAIL_POWER:          globals[76] = ps.amount / 5.0f; break;
                case PowerId::ARTIFACT_POWER:       globals[77] = ps.amount / 3.0f; break;
                case PowerId::BARRICADE_POWER:      globals[78] = ps.amount > 0 ? 1.0f : 0.0f; break;
                case PowerId::CORRUPTION_POWER:     p_corrupt = ps.amount; globals[79] = ps.amount > 0 ? 1.0f : 0.0f; break;
                case PowerId::DEMON_FORM_POWER:     globals[80] = ps.amount / 5.0f; break;
                case PowerId::FEEL_NO_PAIN_POWER:   globals[81] = ps.amount / 10.0f; break;
                case PowerId::DARK_EMBRACE_POWER:   globals[82] = ps.amount / 3.0f; break;
                case PowerId::JUGGERNAUT_POWER:     globals[83] = ps.amount / 10.0f; break;
                case PowerId::RAGE_POWER:           globals[84] = ps.amount / 10.0f; break;
                case PowerId::ONE_TWO_PUNCH_POWER:  globals[85] = ps.amount / 3.0f; break;
                case PowerId::FLAME_BARRIER_POWER:  globals[86] = ps.amount / 10.0f; break;
                case PowerId::PLATING_POWER:        globals[87] = ps.amount / 10.0f; break;
                case PowerId::RUPTURE_POWER:        globals[88] = ps.amount / 5.0f; break;
                case PowerId::CRUELTY_POWER:        globals[89] = ps.amount / 50.0f; break;
                case PowerId::COLOSSUS_POWER:       globals[90] = ps.amount / 3.0f; break;
                case PowerId::NO_DRAW_POWER:        globals[91] = ps.amount > 0 ? 1.0f : 0.0f; break;
                case PowerId::FREE_ATTACK_POWER:    p_free_atk = ps.amount; globals[92] = ps.amount / 3.0f; break;
                case PowerId::VICIOUS_POWER:        globals[93] = ps.amount / 3.0f; break;
                case PowerId::UNMOVABLE_POWER:      globals[94] = ps.amount / 3.0f; break;
                case PowerId::PYRE_POWER:           globals[95] = ps.amount / 3.0f; break;
                case PowerId::CRIMSON_MANTLE_POWER: globals[96] = ps.amount / 10.0f; break;
                case PowerId::INFERNO_POWER:        globals[97] = ps.amount / 10.0f; break;
                case PowerId::BUFFER_POWER:         globals[98] = ps.amount / 3.0f; break;
                case PowerId::THORNS_POWER:         globals[99] = ps.amount / 10.0f; break;
                case PowerId::REGEN_POWER:          globals[100] = ps.amount / 10.0f; break;
                case PowerId::DUPLICATION_POWER:    globals[101] = ps.amount / 3.0f; break;
                case PowerId::GIGANTIFICATION_POWER:p_gigant = ps.amount; globals[102] = ps.amount / 3.0f; break;
                case PowerId::VIGOR_POWER:          globals[103] = ps.amount / 10.0f; break;
                case PowerId::DISINTEGRATION_POWER: p_disint = ps.amount; break;
                case PowerId::CONSTRICT_POWER:      p_constrict = ps.amount; break;
                case PowerId::DAMPEN_POWER:         p_dampen = ps.amount; break;
                case PowerId::TANGLED_POWER:        p_tangled = ps.amount; break;
                case PowerId::FREE_SKILL_POWER:     p_free_skl = ps.amount; break;
                case PowerId::BURST_POWER:          p_burst = ps.amount; break;
                case PowerId::ACCURACY_POWER:       p_accuracy = ps.amount; break;
                case PowerId::PHANTOM_BLADES_POWER: p_phantom = ps.amount; break;
                case PowerId::AFTERIMAGE_POWER:     p_afterimage = ps.amount; break;
                case PowerId::ENVENOM_POWER:        p_envenom = ps.amount; break;
                case PowerId::NOXIOUS_FUMES_POWER:  p_fumes = ps.amount; break;
                case PowerId::WELL_LAID_PLANS_POWER:p_wlp = ps.amount; break;
                case PowerId::ACCELERANT_POWER:     p_accel = ps.amount; break;
                case PowerId::AIM_POWER:            p_aim = ps.amount; break;
                case PowerId::STRETCH_POWER:        p_stretch = ps.amount; break;
                case PowerId::QUIETUS_POWER:        p_quietus = ps.amount; break;
                case PowerId::HONING_POWER:         p_honing = ps.amount; break;
                case PowerId::SERRATED_ARROWS_POWER:p_serrated = ps.amount; break;
                case PowerId::KI_VERSE_POWER:       p_kiverse = ps.amount; break;
                case PowerId::EXPLOSIVE_ARROWS_POWER:p_explosive_arrows = ps.amount; break;
                case PowerId::ALL_IS_WELL_POWER:    p_all_is_well = ps.amount; break;
                case PowerId::ENCORE_POWER:         p_encore = ps.amount; break;
                case PowerId::CALCIFY_POWER:        p_calcify = ps.amount; break;
                case PowerId::SHROUD_POWER:         p_shroud = ps.amount; break;
                case PowerId::DANSE_MACABRE_POWER:  p_danse = ps.amount; break;
                case PowerId::LETHALITY_POWER:      p_lethality = ps.amount; break;
                case PowerId::SLEIGHT_OF_FLESH_POWER:p_sleight = ps.amount; break;
                case PowerId::VEILPIERCER_POWER:    p_veilpiercer = ps.amount; break;
                case PowerId::NECRO_MASTERY_POWER:  p_necro_mastery = ps.amount; break;
                case PowerId::REAPER_FORM_POWER:    p_reaper_form = ps.amount; break;
                case PowerId::SUMMON_NEXT_TURN_POWER:p_summon_next = ps.amount; break;
                case PowerId::STAR_NEXT_TURN_POWER:  p_star_next = ps.amount; break;
                case PowerId::GENESIS_POWER:         p_genesis = ps.amount; break;
                case PowerId::FURNACE_POWER:         p_furnace = ps.amount; break;
                case PowerId::BLACK_HOLE_POWER:      p_black_hole = ps.amount; break;
                case PowerId::CHILD_OF_THE_STARS_POWER: p_child_of_stars = ps.amount; break;
                case PowerId::PARRY_POWER:           p_parry = ps.amount; break;
                case PowerId::SEEKING_EDGE_POWER:    p_seeking_edge = ps.amount; break;
                case PowerId::SWORD_SAGE_POWER:      p_sword_sage = ps.amount; break;
                case PowerId::VOID_FORM_POWER:       p_void_form = ps.amount; break;
                case PowerId::THE_SEALED_THRONE_POWER: p_sealed_throne = ps.amount; break;
                default: break;
            }
        }
        const bool has_corrupt_b  = (p_corrupt > 0);
        const bool has_free_atk_b = (p_free_atk > 0);
        const bool has_free_skl_b = (p_free_skl > 0);
        const bool dampened_b     = (p_dampen > 0);
        const bool p_gigant_b     = (p_gigant > 0);
        const bool has_krane      = (p.silent_relic_mask & SRF_PAPER_KRANE) != 0;

        // Emit Enemy tokens first (up to 6) + exact incoming damage per enemy
        int16_t enemy_seq_idx[MAX_ENEMIES] = {};
        int32_t enemy_incoming[MAX_ENEMIES] = {};
        const bool p_intangible = (p.powers.get(PowerId::INTANGIBLE_POWER) > 0);
        int alive_targetable_cnt = 0;
        int32_t sum_enemy_incoming = 0;
        int32_t sum_enemy_poison = 0;
        int32_t sum_enemy_impaled = 0;
        int32_t sum_enemy_doom = 0;
        int32_t doomed_lethal_cnt = 0;
        for (int i = 0; i < s.num_enemies && i < MAX_ENEMIES; ++i) {
            const EnemyState& e = s.enemies[i];
            if (!e.alive) continue;
            const int16_t e_doom = e.powers.get(PowerId::DOOM_POWER);
            if (!(e.flags & EF_REVIVING)) {
                alive_targetable_cnt++;
                sum_enemy_impaled += static_cast<int32_t>(e.impaled_arrows);
                if (e_doom > 0) {
                    sum_enemy_doom += e_doom;
                    if (e.hp <= e_doom) doomed_lethal_cnt++;
                }
            }
            bool back_atk = false;
            if (p.powers.get(PowerId::SURROUNDED_POWER) > 0) {
                back_atk = (surrounded_enemy_side(e, i) != p.facing_enemy);
            }
            const bool undying_half = ((p.necro_relic_mask & NRF_UNDYING_SIGIL) != 0) && (e_doom > 0 && e.hp <= e_doom);
            int32_t eff_idmg = (e.intent_hits > 0 && e.intent_dmg > 0)
                ? calc_attack_damage(e.intent_dmg, e.powers, p.powers, false, true, 0, back_atk, false, false, false, has_krane, undying_half)
                : 0;
            if (p_intangible && eff_idmg > 1) eff_idmg = 1;
            enemy_incoming[i] = eff_idmg * e.intent_hits;
            sum_enemy_incoming += enemy_incoming[i];

            int16_t e_str = 0, e_vuln = 0, e_weak = 0, e_art = 0, e_thorns = 0, e_plate = 0, e_scale = 0;
            int16_t e_intang = 0, e_slow = 0, e_half = 0;
            for (int pi = 0; pi < e.powers.count; ++pi) {
                const PowerSlot& ps = e.powers.slots[pi];
                switch (ps.id) {
                    case PowerId::STRENGTH_POWER:   e_str = ps.amount; break;
                    case PowerId::VULNERABLE_POWER: e_vuln = ps.amount; break;
                    case PowerId::WEAK_POWER:       e_weak = ps.amount; break;
                    case PowerId::ARTIFACT_POWER:   e_art = ps.amount; break;
                    case PowerId::THORNS_POWER:     e_thorns = ps.amount; break;
                    case PowerId::PLATING_POWER:    e_plate = ps.amount; break;
                    case PowerId::INTANGIBLE_POWER: e_intang = ps.amount; break;
                    case PowerId::SLOW_POWER:       e_slow = ps.amount; break;
                    case PowerId::POISON_POWER:     if (ps.amount > 0) sum_enemy_poison += ps.amount; break;
                    case PowerId::SOAR_POWER:
                    case PowerId::FLUTTER_POWER:    e_half = 1; break;
                    case PowerId::RITUAL_POWER:
                    case PowerId::TERRITORIAL_POWER:
                    case PowerId::HIGH_VOLTAGE_POWER:
                    case PowerId::ENRAGE_POWER:     e_scale = static_cast<int16_t>(e_scale + ps.amount); break;
                    default: break;
                }
            }
            float* f = push_token(TOK_ENEMY, ent_monster(e.id), &enemy_seq_idx[i]);
            if (f) {
                f[0]  = 1.0f;
                // ZERO slot index! Strictly enemy combat state features:
                f[1]  = (e.flags & EF_REVIVING) ? 0.0f : 1.0f; // targetable indicator
                f[2]  = static_cast<float>(e.hp) / 100.0f;
                f[3]  = e.max_hp > 0 ? static_cast<float>(e.hp) / static_cast<float>(e.max_hp) : 0.0f;
                f[4]  = static_cast<float>(e.block) / 30.0f;
                f[5]  = static_cast<float>(eff_idmg) / 30.0f;
                f[6]  = static_cast<float>(e.intent_hits) / 4.0f;
                f[7]  = static_cast<float>(enemy_incoming[i]) / 40.0f;
                f[8]  = (e.intent_type == INTENT_ATTACK || e.intent_type == INTENT_ATTACK_BUFF ||
                         e.intent_type == INTENT_ATTACK_DEBUFF || e.intent_type == INTENT_ATTACK_DEFEND) ? 1.0f : 0.0f;
                f[9]  = (e.intent_type == INTENT_BUFF || e.intent_type == INTENT_ATTACK_BUFF) ? 1.0f : 0.0f;
                f[10] = (e.intent_type == INTENT_DEBUFF || e.intent_type == INTENT_ATTACK_DEBUFF) ? 1.0f : 0.0f;
                f[11] = (e.intent_type == INTENT_DEFEND || e.intent_type == INTENT_ATTACK_DEFEND) ? 1.0f : 0.0f;
                f[12] = static_cast<float>(e_str) / 10.0f;
                f[13] = static_cast<float>(e_vuln) / 5.0f;
                f[14] = static_cast<float>(e_weak) / 5.0f;
                f[15] = static_cast<float>(e_art) / 3.0f;
                f[16] = static_cast<float>(e_thorns) / 10.0f;
                f[17] = static_cast<float>(e_plate) / 15.0f;
                f[18] = static_cast<float>(e_scale) / 5.0f;
                f[19] = (e_intang > 0) ? 1.0f : 0.0f;
                f[20] = (e_slow > 0) ? 1.0f : 0.0f;
                f[21] = (e_half > 0) ? 1.0f : 0.0f;
                f[22] = (e.flags & EF_ABOUT_TO_BLOW) ? 1.0f : 0.0f;
                f[23] = e.stunned ? 1.0f : 0.0f;
            }
        }

        if (r.character == CHAR_SILENT) {
            globals[79] = 1.0f;
            globals[80] = static_cast<float>(p.cards_drawn_combat) / 30.0f;
            globals[81] = static_cast<float>(p.skills_played_turn) / 10.0f;
            globals[82] = static_cast<float>(p.shivs_played_turn) / 5.0f;
            globals[83] = static_cast<float>(p.discards_this_turn) / 5.0f;
            globals[84] = static_cast<float>(p.sly_triggered_turn) / 5.0f;
            int nm_tot = 0;
            for (int ni = 0; ni < p.nightmare_count && ni < MAX_NIGHTMARE_SLOTS; ++ni) nm_tot += p.nightmare_slots[ni].copies;
            globals[85] = static_cast<float>(nm_tot) / 6.0f;
            globals[86] = static_cast<float>(sum_enemy_poison) / 30.0f;
            globals[88] = static_cast<float>(p_free_skl) / 3.0f;
            globals[89] = static_cast<float>(p_burst) / 3.0f;
            globals[90] = static_cast<float>(p_accuracy) / 10.0f;
            globals[92] = static_cast<float>(p_phantom) / 10.0f;
            globals[93] = static_cast<float>(p_afterimage) / 5.0f;
            globals[94] = static_cast<float>(p_envenom) / 5.0f;
            globals[95] = static_cast<float>(p_fumes) / 5.0f;
            globals[96] = p_wlp > 0 ? 1.0f : 0.0f;
            globals[97] = static_cast<float>(p_accel) / 3.0f;
        } else if (r.character == CHAR_FOOL) {
            // Preserve globals[87] (PLATING_POWER) and globals[91] (NO_DRAW_POWER) untouched!
            globals[79] = -1.0f;
            globals[80] = static_cast<float>(p.arrow_slots_avail) / 5.0f;
            globals[81] = static_cast<float>(p.arrow_slots_total) / 5.0f;
            globals[82] = static_cast<float>(sum_enemy_impaled) / 5.0f;
            globals[83] = static_cast<float>(p_aim) / 10.0f;
            globals[84] = static_cast<float>(p_stretch) / 10.0f;
            globals[85] = static_cast<float>(p.sadness_generated_combat) / 10.0f;
            globals[86] = (p.wah_started_turn > 0) ? 1.0f : 0.0f;
            globals[88] = (p.cho_started_turn > 0) ? 1.0f : 0.0f;
            globals[89] = (p.ki_started_turn > 0) ? 1.0f : 0.0f;
            globals[90] = static_cast<float>(p_quietus) / 10.0f;
            globals[92] = static_cast<float>(p_honing) / 100.0f;
            globals[93] = static_cast<float>(p_serrated) / 100.0f;
            globals[94] = static_cast<float>(p_kiverse) / 3.0f;
            globals[95] = static_cast<float>(p_explosive_arrows) / 10.0f;
            globals[96] = static_cast<float>(p_all_is_well) / 3.0f;
            globals[97] = (p_encore > 0)
                ? (static_cast<float>(std::max<int>(0, static_cast<int>(p_encore) - static_cast<int>(p.encore_played_since))) / 6.0f)
                : 0.0f;
            globals[116] = static_cast<float>(p.ennui_sadness_amt) / 5.0f; // Overwrites macro-only deck_sel_purpose during Fool combat
        } else if (r.character == CHAR_NECROBINDER) {
            // Preserve globals[87] (PLATING_POWER) and globals[91] (NO_DRAW_POWER) untouched!
            globals[79]  = 2.0f;
            globals[80]  = p.osty_alive ? 1.0f : 0.0f;
            globals[81]  = static_cast<float>(p.osty_hp) / 30.0f;
            globals[82]  = static_cast<float>(p.osty_max_hp) / 30.0f;
            globals[83]  = static_cast<float>(p.osty_attacks_turn) / 5.0f;
            globals[84]  = static_cast<float>(sum_enemy_doom) / 40.0f;
            globals[85]  = static_cast<float>(doomed_lethal_cnt) / 3.0f;
            globals[86]  = static_cast<float>(p.ethereal_played_combat) / 10.0f;
            globals[88]  = static_cast<float>(count_exhausted_souls(s)) / 5.0f;
            globals[89]  = static_cast<float>(p.non_initial_draws_turn) / 5.0f;
            globals[90]  = (p.necro_turn_flags & NTF_DOOM_APPLIED_TURN) ? 1.0f : 0.0f;
            globals[92]  = static_cast<float>(p_calcify) / 10.0f;
            globals[93]  = static_cast<float>(p_shroud) / 10.0f;
            globals[94]  = static_cast<float>(p_danse) / 10.0f;
            globals[95]  = static_cast<float>(p_lethality) / 100.0f;
            globals[96]  = static_cast<float>(p_sleight) / 15.0f;
            globals[97]  = static_cast<float>(p_veilpiercer) / 3.0f;
            globals[116] = static_cast<float>(p_necro_mastery + p_reaper_form) / 2.0f;
            globals[117] = static_cast<float>(p_summon_next) / 10.0f;
        } else if (r.character == CHAR_REGENT) {
            // Preserve globals[87] (PLATING_POWER, used by NeutronAegis!) and globals[91] (NO_DRAW_POWER) untouched!
            int32_t max_blade_dmg = 0;
            auto scan_blade_pile = [&](const auto& pile) {
                for (int bi = 0; bi < pile.count; ++bi) {
                    if (pile.cards[bi].id == CardId::SOVEREIGN_BLADE) {
                        max_blade_dmg = std::max<int32_t>(max_blade_dmg, 10 + static_cast<int32_t>(pile.cards[bi].misc));
                    }
                }
            };
            scan_blade_pile(p.hand);
            scan_blade_pile(p.draw);
            scan_blade_pile(p.discard);
            scan_blade_pile(p.exhaust);
            int32_t max_orbit_spent = 0;
            for (int oi = 0; oi < p.orbit_inst_cnt && oi < 4; ++oi) {
                max_orbit_spent = std::max<int32_t>(max_orbit_spent, static_cast<int32_t>(p.orbit_inst_spent[oi]));
            }
            globals[79]  = -2.0f;
            globals[80]  = static_cast<float>(p.stars) / 10.0f;
            globals[81]  = static_cast<float>(p.stars_gained_turn) / 10.0f;
            globals[82]  = static_cast<float>(p.stars_spent_turn) / 10.0f;
            globals[83]  = static_cast<float>(max_blade_dmg) / 50.0f;
            globals[84]  = static_cast<float>(p.skills_played_turn) / 5.0f;
            globals[85]  = static_cast<float>(p.cards_generated_combat) / 10.0f;
            globals[86]  = static_cast<float>(p.galactic_dust_ctr) / 10.0f;
            globals[88]  = static_cast<float>(p_star_next) / 5.0f;
            globals[89]  = static_cast<float>(p_genesis) / 5.0f;
            globals[90]  = static_cast<float>(p_furnace) / 10.0f;
            globals[92]  = static_cast<float>(p_black_hole) / 10.0f;
            globals[93]  = static_cast<float>(p_child_of_stars) / 5.0f;
            globals[94]  = static_cast<float>(p_parry) / 15.0f;
            globals[95]  = (p_seeking_edge > 0) ? 1.0f : 0.0f;
            globals[96]  = static_cast<float>(p_sword_sage) / 3.0f;
            globals[97]  = (p_void_form > 0)
                ? (static_cast<float>(std::max<int32_t>(0, static_cast<int32_t>(p_void_form) - static_cast<int32_t>(p.void_form_played_turn))) / 3.0f)
                : 0.0f;
            // NOTE: globals[104..115] are populated by sum_pile(draw/discard) below — NEVER write 114..115 here!
            // Only globals[116..117] are free combat-only slots (p_orbit & p_pillar are already in p_pwr_ids/p_pwr_amts!).
            globals[116] = static_cast<float>(p_sealed_throne) / 3.0f;
            globals[117] = static_cast<float>(max_orbit_spent) / 4.0f;
        } else if (r.character == CHAR_DEFECT) {
            // Preserve globals[87] (PLATING_POWER), globals[91] (NO_DRAW_POWER), globals[98..103] (BUFFER..VIGOR),
            // and globals[104..115] (populated by sum_pile(draw/discard) below) strictly untouched!
            const int32_t p_focus = static_cast<int32_t>(p.powers.get(PowerId::FOCUS_POWER));
            const int32_t p_loop = static_cast<int32_t>(p.powers.get(PowerId::LOOP_POWER));
            const int32_t p_echo = static_cast<int32_t>(p.powers.get(PowerId::ECHO_FORM_POWER));
            const int32_t p_biased = static_cast<int32_t>(p.powers.get(PowerId::BIASED_COGNITION_POWER));
            const int32_t p_free_pwr = static_cast<int32_t>(p.powers.get(PowerId::FREE_POWER_POWER));
            const int32_t p_feral = static_cast<int32_t>(p.powers.get(PowerId::FERAL_POWER));
            const int32_t p_hailstorm = static_cast<int32_t>(p.powers.get(PowerId::HAILSTORM_POWER));
            const bool has_cables = (p.defect_relic_mask & DRF_GOLD_PLATED_CABLES) != 0;
            int32_t eot_frost_blk = 0, eot_orb_dmg = 0, max_dark_chg = 0, plasma_cnt = 0;
            bool has_frost = false;
            for (int oi = 0; oi < p.orb_count && oi < MAX_ORBS; ++oi) {
                const OrbSlot& o = p.orbs[oi];
                const int32_t mult = (oi == 0 && has_cables) ? 2 : 1;
                if (o.type == ORB_FROST) {
                    has_frost = true;
                    eot_frost_blk += modify_orb_value(s, 2, ORB_FROST) * mult;
                } else if (o.type == ORB_LIGHTNING) {
                    eot_orb_dmg += modify_orb_value(s, 3, ORB_LIGHTNING) * mult;
                } else if (o.type == ORB_DARK) {
                    max_dark_chg = std::max<int32_t>(max_dark_chg, static_cast<int32_t>(o.charge));
                } else if (o.type == ORB_PLASMA) {
                    plasma_cnt++;
                } else if (o.type == ORB_GLASS) {
                    eot_orb_dmg += modify_orb_value(s, static_cast<int32_t>(o.charge), ORB_GLASS) * mult;
                }
            }
            if (has_frost && p_hailstorm > 0) eot_orb_dmg += p_hailstorm;
            // ConsumingShadowPower (AfterSideTurnEnd): EvokeLast Amt times AFTER BeforeSideTurnEnd passives!
            const int32_t p_csh = static_cast<int32_t>(p.powers.get(PowerId::CONSUMING_SHADOW_POWER));
            if (p_csh > 0 && p.orb_count > 0) {
                const int32_t p_th = static_cast<int32_t>(p.powers.get(PowerId::THUNDER_POWER));
                const int32_t n_ev_back = std::min<int32_t>(p_csh, static_cast<int32_t>(p.orb_count));
                for (int k = 0; k < n_ev_back; ++k) {
                    const int oi = static_cast<int>(p.orb_count) - 1 - k;
                    const OrbSlot& bo = p.orbs[oi];
                    const int32_t mult = (oi == 0 && has_cables) ? 2 : 1;
                    if (bo.type == ORB_FROST) {
                        eot_frost_blk += modify_orb_value(s, 5, ORB_FROST);
                    } else if (bo.type == ORB_LIGHTNING) {
                        eot_orb_dmg += modify_orb_value(s, 8, ORB_LIGHTNING) + p_th;
                    } else if (bo.type == ORB_DARK) {
                        eot_orb_dmg += static_cast<int32_t>(bo.charge) + modify_orb_value(s, 6, ORB_DARK) * mult;
                    } else if (bo.type == ORB_GLASS) {
                        const int32_t rem_chg = std::max<int32_t>(0, static_cast<int32_t>(bo.charge) - mult);
                        if (rem_chg > 0) eot_orb_dmg += modify_orb_value(s, rem_chg, ORB_GLASS) * 2;
                    }
                }
            }
            int32_t front_evoke = 0;
            if (p.orb_count > 0) {
                const OrbSlot& fo = p.orbs[0];
                if (fo.type == ORB_LIGHTNING) front_evoke = modify_orb_value(s, 8, ORB_LIGHTNING);
                else if (fo.type == ORB_FROST) front_evoke = modify_orb_value(s, 5, ORB_FROST);
                else if (fo.type == ORB_DARK) front_evoke = static_cast<int32_t>(fo.charge);
                else if (fo.type == ORB_PLASMA) front_evoke = 2;
                else if (fo.type == ORB_GLASS) front_evoke = modify_orb_value(s, static_cast<int32_t>(fo.charge), ORB_GLASS) * 2;
            }
            globals[79]  = 3.0f;
            globals[80]  = static_cast<float>(p_focus) / 10.0f;
            globals[81]  = static_cast<float>(p.orb_slot_count) / 10.0f;
            globals[82]  = static_cast<float>(p.orb_count) / 10.0f;
            globals[83]  = static_cast<float>(count_distinct_orb_types(p)) / 5.0f;
            globals[84]  = static_cast<float>(front_evoke) / 30.0f;
            globals[85]  = static_cast<float>(eot_frost_blk) / 30.0f;
            globals[86]  = static_cast<float>(eot_orb_dmg) / 30.0f;
            globals[88]  = static_cast<float>(max_dark_chg) / 50.0f;
            globals[89]  = static_cast<float>(plasma_cnt) / 5.0f;
            globals[90]  = (p_echo > 0)
                ? (static_cast<float>(std::max<int32_t>(0, p_echo - static_cast<int32_t>(p.first_in_series_plays_turn))) / 3.0f)
                : 0.0f;
            globals[92]  = static_cast<float>(p_loop) / 5.0f;
            globals[93]  = static_cast<float>(p_biased) / 5.0f;
            globals[94]  = (p.defect_relic_mask & DRF_METRONOME)
                ? (static_cast<float>(std::min<int32_t>(7, static_cast<int32_t>(p.metronome_orbs_channeled))) / 7.0f)
                : 0.0f;
            globals[95]  = (p.defect_turn_flags & DTF_EMOTION_CHIP_RDY) ? 1.0f : 0.0f;
            globals[96]  = static_cast<float>(p_free_pwr) / 3.0f;
            globals[97]  = (p_feral > 0)
                ? (static_cast<float>(std::max<int32_t>(0, p_feral - static_cast<int32_t>(p.feral_zero_atks_turn))) / 3.0f)
                : 0.0f;
            globals[116] = static_cast<float>(p.energy_spent_turn) / 10.0f;
            globals[117] = static_cast<float>(p.lightning_channeled_combat) / 10.0f;
        }

        // Emit Hand Card tokens (up to 10, individually — preserving dynamic per-card costs/afflictions/enchants!)
        int16_t hand_seq_idx[MAX_HAND] = {};
        CardMeta hand_meta[MAX_HAND];
        int8_t  hand_cost[MAX_HAND] = {};
        int32_t hand_base_dmg[MAX_HAND] = {};
        int32_t hand_est_hits[MAX_HAND] = {};
        int32_t hand_play_mult[MAX_HAND] = {};
        int32_t hand_eff_blk[MAX_HAND] = {};
        bool    hand_exhausts[MAX_HAND] = {};
        int32_t hand_eot_dmg = 0;

        for (int i = 0; i < p.hand.count && i < MAX_HAND; ++i) {
            const CardInstance& c = p.hand.cards[i];
            CardMeta m = get_card_meta(c.id);
            m.type = get_effective_card_type(c, m);
            m.target = get_combat_card_target(s, c, m);
            hand_meta[i] = m;
            const bool upg = (c.flags & CF_UPGRADED) != 0;
            const int8_t cost = get_card_cost_fast(s, c, m, m.type, has_corrupt_b, has_free_atk_b, dampened_b, p_tangled, has_free_skl_b);
            hand_cost[i] = cost;

            int32_t base_dmg = upg ? m.upg_dmg : m.base_dmg;
            if (c.id == CardId::DINGY_DAGGER) {
                base_dmg = dingy_dagger_damage(c);
            } else if (c.id == CardId::MAD_SCIENCE && (c.misc & 0x4000)) {
                base_dmg = (m.type == CT_ATTACK) ? (c.misc & 0xFF) : 0;
            } else if (m.type == CT_ATTACK) {
                base_dmg += c.misc;
            }
            const int16_t magic = upg ? m.upg_magic : m.base_magic;
            if (c.id == CardId::BODY_SLAM) base_dmg = p.block;
            else if (c.id == CardId::ASHEN_STRIKE) base_dmg += (upg ? 4 : 3) * p.exhaust.count;
            else if (c.id == CardId::PERFECTED_STRIKE) base_dmg += (upg ? 3 : 2) * count_strikes_in_combat(s, false);
            else if (c.id == CardId::MIND_BLAST) base_dmg = p.draw.count;
            else if (c.id == CardId::MURDER) {
                base_dmg += static_cast<int32_t>(p.cards_drawn_combat);
            } else if (c.id == CardId::PRECISE_CUT) {
                base_dmg = base_dmg - 2 * std::max<int32_t>(0, static_cast<int32_t>(p.hand.count) - 1);
            } else if (c.id == CardId::ANGUISH) {
                base_dmg += static_cast<int32_t>(magic) * static_cast<int32_t>(p.sadness_generated_combat);
            } else if (c.id == CardId::WAH_SYMPHONY) {
                auto count_ck = [](const auto& pile) -> int32_t {
                    int32_t n = 0;
                    for (int pi = 0; pi < pile.count; ++pi) {
                        if (get_card_meta(pile.cards[pi].id).meta_flags & (CMF_CHO | CMF_KI)) n++;
                    }
                    return n;
                };
                base_dmg += static_cast<int32_t>(magic) * (count_ck(p.hand) + count_ck(p.draw) + count_ck(p.discard) + count_ck(p.exhaust));
            } else if (c.id == CardId::THE_TOWER) {
                base_dmg = std::max<int32_t>(1, static_cast<int32_t>(s.floor_num)) * static_cast<int32_t>(magic);
            } else if (c.id == CardId::UNLEASH) {
                base_dmg += static_cast<int32_t>(p.osty_hp);
            } else if (c.id == CardId::PROTECTOR) {
                base_dmg += static_cast<int32_t>(p.osty_max_hp);
            } else if (c.id == CardId::SQUEEZE) {
                base_dmg += static_cast<int32_t>(magic) * count_other_osty_attack_cards(s, c.sort_key);
            } else if (c.id == CardId::DEATH_MARCH) {
                base_dmg += static_cast<int32_t>(magic) * static_cast<int32_t>(p.non_initial_draws_turn);
            } else if (c.id == CardId::SOUL_STORM) {
                base_dmg += static_cast<int32_t>(magic) * count_exhausted_souls(s);
            } else if (c.id == CardId::SUPERMASSIVE) {
                base_dmg += static_cast<int32_t>(magic) * static_cast<int32_t>(p.cards_generated_combat);
            } else if (c.id == CardId::CRESCENT_SPEAR) {
                // Note: card is still in p.hand here, so count_star_cost_cards_in_combat(s, false) already includes self!
                base_dmg += static_cast<int32_t>(magic) * count_star_cost_cards_in_combat(s, false);
            }
            hand_base_dmg[i] = base_dmg;

            int16_t base_blk = upg ? m.upg_blk : m.base_blk;
            if (c.id == CardId::MAD_SCIENCE) {
                base_blk = (c.misc & 0x4000) ? ((m.type == CT_SKILL) ? static_cast<int16_t>(c.misc & 0xFF) : 0) : 0;
            }
            if (c.id == CardId::STACK) base_blk = static_cast<int16_t>(base_blk + p.discard.count);
            else if (c.id == CardId::MIRAGE) base_blk = static_cast<int16_t>(std::min<int32_t>(30000, sum_enemy_poison));
            else if (c.id == CardId::BONE_SHARDS && !p.osty_alive) base_blk = 0;
            else if (c.id == CardId::SACRIFICE) base_blk = p.osty_alive ? static_cast<int16_t>(std::min<int32_t>(30000, static_cast<int32_t>(p.osty_max_hp) * 3)) : 0;
            else if (c.id == CardId::SOVEREIGN_BLADE && p_parry > 0) base_blk = p_parry;
            else if (c.id == CardId::GENETIC_ALGORITHM) base_blk = static_cast<int16_t>(std::min<int32_t>(30000, static_cast<int32_t>(base_blk) + static_cast<int32_t>(c.misc)));

            const bool h_is_osty = (m.type == CT_ATTACK) && is_osty_attack_card(c.id);
            const bool h_is_leth = (m.type == CT_ATTACK) && (p.attacks_started_turn == 0) && (p_lethality > 0);
            const bool h_is_sov = (c.id == CardId::SOVEREIGN_BLADE);
            const bool h_vitruvian = is_minion_card(c.id) && ((p.regent_relic_mask & RGF_VITRUVIAN_MINION) != 0);
            const int32_t h_strike_b = (m.type == CT_ATTACK && !h_is_osty && is_strike_card(c.id))
                ? (((rlo & RF_STRIKE_DUMMY) ? 3 : 0) + ((p.event_relic_mask & ERF_FAKE_STRIKE_DUMMY) ? 1 : 0))
                : 0;
            const int32_t h_cannon_b = (m.type == CT_ATTACK && upg && (rlo & RF_MINIATURE_CANNON)) ? 3 : 0;
            const int32_t h_lighter_b = (m.type == CT_ATTACK && c.enchant_id != 0 && (rhi & RF2_MYSTIC_LIGHTER)) ? 9 : 0;
            const int32_t h_shiv_acc = (m.type == CT_ATTACK && is_shiv_card(c.id)) ? static_cast<int32_t>(p_accuracy) : 0;
            const int32_t h_shiv_ph  = (m.type == CT_ATTACK && is_shiv_card(c.id) && p.shivs_played_turn == 0 && p_phantom > 0)
                ? static_cast<int32_t>(p_phantom) : 0;
            const bool h_is_shoot = is_shoot_card(c.id);
            const bool h_is_wh = (c.id == CardId::WAH_HAMMER);
            const int32_t h_heavy_ov = h_is_shoot
                ? (static_cast<int32_t>(p_aim) * (c.id == CardId::HEAVY_SHOT ? (upg ? 4 : 3) : 1))
                : 0;
            double enc_dmg = (m.type == CT_ATTACK)
                ? (calc_enchant_attack_base(base_dmg, c) + static_cast<double>(h_strike_b + h_cannon_b + h_lighter_b + h_shiv_acc + h_shiv_ph))
                : 0.0;
            double enc_dmg_later = enc_dmg - static_cast<double>(h_shiv_ph);
            int32_t single_dmg = (m.type == CT_ATTACK && (!h_is_shoot || p.arrow_slots_avail > 0) && (!h_is_osty || p.osty_alive))
                ? calc_attack_damage_f(enc_dmg, p.powers, kEmptyPm, true, false, 0, false, false, false, p_gigant_b, false,
                                       h_is_shoot, h_heavy_ov, false, h_is_wh, false, h_is_osty, h_is_leth, false, false,
                                       h_is_sov, h_vitruvian)
                : 0;
            const bool h_shoot_oneshot = h_is_shoot && (h_heavy_ov > 0 || p_quietus > 0);
            int32_t single_dmg_later = (m.type == CT_ATTACK && (h_shiv_ph > 0 || h_shoot_oneshot || h_is_leth) && (!h_is_shoot || p.arrow_slots_avail > 0) && (!h_is_osty || p.osty_alive))
                ? calc_attack_damage_f(enc_dmg_later, p.powers, kEmptyPm, true, false, 0, false, false, false, p_gigant_b, false,
                                       h_is_shoot, /*aim_add_override=*/0, false, h_is_wh, /*ignore_quietus=*/true, h_is_osty, false, false, false,
                                       h_is_sov, h_vitruvian)
                : single_dmg;
            int32_t est_hits = 1;
            if (c.id == CardId::FIEND_FIRE) est_hits = std::max<int32_t>(1, p.hand.count - 1);
            else if (c.id == CardId::WHIRLWIND || c.id == CardId::VOLLEY || c.id == CardId::SKEWER || c.id == CardId::REPEAT_SHOT || c.id == CardId::ERADICATE)
                est_hits = std::max<int32_t>(0, p.energy) + ((p.relic_mask & RF_CHEMICAL_X) ? 2 : 0);
            else if (c.id == CardId::HEAVENLY_DRILL) {
                int32_t x_hd = std::max<int32_t>(0, p.energy) + ((p.relic_mask & RF_CHEMICAL_X) ? 2 : 0);
                est_hits = (x_hd >= 4) ? (x_hd * 2) : x_hd;
            } else if (c.id == CardId::STARDUST) {
                est_hits = static_cast<int32_t>(p.stars) + ((p.relic_mask & RF_CHEMICAL_X) ? 2 : 0);
            } else if (c.id == CardId::LUNAR_BLAST) est_hits = static_cast<int32_t>(p.skills_played_turn);
            else if (c.id == CardId::RADIATE) est_hits = static_cast<int32_t>(p.stars_gained_turn);
            else if (c.id == CardId::SEVEN_STARS) est_hits = 7;
            else if (c.id == CardId::ASTRAL_PULSE) est_hits = 2;
            else if (c.id == CardId::CELESTIAL_MIGHT) est_hits = magic;
            else if (c.id == CardId::RATTLE) est_hits = 1 + static_cast<int32_t>(p.osty_attacks_turn);
            else if (c.id == CardId::PULL_FROM_BELOW) est_hits = static_cast<int32_t>(p.ethereal_played_combat);
            else if (c.id == CardId::TWIN_STRIKE || c.id == CardId::FIGHT_ME || c.id == CardId::THRASH ||
                     c.id == CardId::MAUL || c.id == CardId::RIP_AND_TEAR || c.id == CardId::DAGGER_SPRAY ||
                     c.id == CardId::TWIN_SHOT || c.id == CardId::WAH_KI ||
                     c.id == CardId::REFRACT || c.id == CardId::UPROAR) est_hits = 2;
            else if (c.id == CardId::GUNK_UP) est_hits = 3;
            else if (c.id == CardId::BARRAGE) est_hits = static_cast<int32_t>(p.orb_count);
            else if (c.id == CardId::HELIX_DRILL) est_hits = static_cast<int32_t>(p.energy_spent_turn);
            else if (c.id == CardId::FLAK_CANNON) {
                auto cnt_st = [](const auto& pile) noexcept -> int32_t {
                    int32_t n = 0;
                    for (int kk = 0; kk < pile.count; ++kk) {
                        const CardInstance& sc = pile.cards[kk];
                        if (sc.id == CardId::DOWSING || sc.id == CardId::SPOILS_MAP ||
                            sc.id == CardId::BYRDONIS_EGG || sc.id == CardId::LANTERN_KEY) continue;
                        if (get_effective_card_type(sc, get_card_meta(sc.id)) == CT_STATUS) n++;
                    }
                    return n;
                };
                est_hits = cnt_st(p.hand) + cnt_st(p.draw) + cnt_st(p.discard);
            }
            else if (c.id == CardId::MELODIC_SHOT || c.id == CardId::RHYTHM_STRIKE) est_hits = 1 + melodies_this_turn(p);
            else if (c.id == CardId::WAH_BLAST) est_hits = (p.cho_started_turn > 0 || p.ki_started_turn > 0) ? 2 : 1;
            else if (c.id == CardId::RICOCHET) est_hits = magic;
            else if (c.id == CardId::FINISHER) est_hits = static_cast<int32_t>(p.attacks_played_turn);
            else if (c.id == CardId::FLECHETTES) {
                est_hits = 0;
                for (int kk = 0; kk < p.hand.count; ++kk) {
                    if (get_effective_card_type(p.hand.cards[kk], get_card_meta(p.hand.cards[kk].id)) == CT_SKILL) est_hits++;
                }
            }
            else if (c.id == CardId::MAD_SCIENCE && (c.misc & 0x4000) && ((c.misc >> 10) & 0xF) == 2) est_hits = 3;
            else if (c.id == CardId::CONFLAGRATION || c.id == CardId::SWORD_BOOMERANG ||
                     c.id == CardId::EXTERMINATE || c.id == CardId::PECK || c.id == CardId::MY_SHINIES) est_hits = magic;
            else if (c.id == CardId::TEAR_ASUNDER) est_hits = 1 + static_cast<int32_t>(p.times_damaged_combat);
            else if (c.id == CardId::SPITE) est_hits = p.lost_hp_this_turn ? magic : 1;
            if (est_hits > 1 && (p.event_relic_mask & ERF_THUMBSCREW)) est_hits += 1;
            hand_est_hits[i] = est_hits;

            int32_t ench_play_mult = 1 + static_cast<int32_t>((c.enchant_flags & CEF_REPLAY_MASK) >> CEF_REPLAY_SHIFT);
            if (c.enchant_id == static_cast<uint8_t>(EnchantId::SPIRAL) ||
                (c.enchant_id == static_cast<uint8_t>(EnchantId::GLAM) && !(c.enchant_flags & CEF_USED))) {
                ench_play_mult += 1;
            }
            if (m.type == CT_SKILL && p_burst > 0) {
                ench_play_mult += 1;
            }
            if (p_kiverse > 0 && (is_wah_card(c.id) || is_cho_card(c.id))) {
                ench_play_mult += 1;
            }
            if (p.soldiers_stew_stacks > 0 && is_strike_card(c.id)) {
                ench_play_mult += static_cast<int32_t>(p.soldiers_stew_stacks);
            }
            if (r.character == CHAR_DEFECT) {
                int16_t p_ef = p.powers.get(PowerId::ECHO_FORM_POWER);
                if (p_ef > 0 && static_cast<int>(p.first_in_series_plays_turn) < static_cast<int>(p_ef)) {
                    ench_play_mult += 1;
                }
                if (m.type == CT_POWER && p.powers.get(PowerId::SIGNAL_BOOST_POWER) > 0) {
                    ench_play_mult += 1;
                }
            }
            hand_play_mult[i] = ench_play_mult;
            const int32_t eff_plays = h_is_shoot
                ? std::min<int32_t>(ench_play_mult, static_cast<int32_t>(p.arrow_slots_avail))
                : ((c.id == CardId::BONE_SHARDS) ? 1 : ench_play_mult);
            int32_t eff_dmg = (eff_plays > 0)
                ? ((single_dmg + single_dmg_later * std::max<int32_t>(0, eff_plays - 1)) * est_hits)
                : 0;

            auto calc_one_blk = [&](bool include_stretch) -> int32_t {
                int32_t b = 0;
                if (c.id == CardId::ENTRENCH) {
                    b = static_cast<int32_t>(p.block) + calc_enchant_block_add(c);
                    int16_t unmov = p.powers.get(PowerId::UNMOVABLE_POWER);
                    if (unmov > 0 && p.block_cards_this_turn < unmov) b *= 2;
                    int16_t smeld = p.powers.get(PowerId::SHADOWMELD_POWER);
                    if (smeld > 0) b = std::min<int32_t>(9999, b << std::min<int>(10, static_cast<int>(smeld)));
                    if ((rlo & RF_VAMBRACE) && !(p.relic_flags & RRF_VAMBRACE_USD)) b *= 2;
                    if ((rhi & RF2_PAELS_LEGION) && p.paels_legion_cd == 0) b *= 2;
                } else if (c.id == CardId::FISTICUFFS) {
                    b = calc_card_block(s, single_dmg + calc_enchant_block_add(c), false, include_stretch);
                } else if (c.id == CardId::ESCAPE_PLAN) {
                    const bool can_draw_ep = (p.powers.get(PowerId::NO_DRAW_POWER) <= 0) && !(rhi & RF2_FIDDLE) &&
                                             ((p.draw.count + p.discard.count) > 0) && (p.hand.count < MAX_HAND);
                    if (can_draw_ep) {
                        b = calc_card_block(s, base_blk + calc_enchant_block_add(c), false, include_stretch);
                    }
                } else if (c.id == CardId::CHO_FIRM) {
                    int32_t b1 = calc_card_block(s, base_blk + calc_enchant_block_add(c), false, include_stretch);
                    b = (p.arrow_slots_avail > 0) ? (b1 * 2) : b1;
                } else if (c.id == CardId::CHO_LIMBS) {
                    b = calc_card_block(s, base_blk + calc_enchant_block_add(c), false, include_stretch) * 2;
                } else if (c.id == CardId::HARMONIC_SHIELD) {
                    // v0.115.0: separate GainBlock per held Melody (Stretch/Dex/Frail apply to each instance!)
                    b = calc_card_block(s, base_blk + calc_enchant_block_add(c), false, include_stretch) * (1 + melodies_this_turn(p));
                } else if (c.id == CardId::DEATHS_DOOR) {
                    int reps = 1 + ((p.necro_turn_flags & NTF_DOOM_APPLIED_TURN) ? static_cast<int>(magic) : 0);
                    b = calc_card_block(s, base_blk + calc_enchant_block_add(c), false, include_stretch) * reps;
                } else if (base_blk > 0 && c.id != CardId::OFFERING && c.id != CardId::DRUM_OF_BATTLE && c.id != CardId::MAUL) {
                    b = calc_card_block(s, base_blk + calc_enchant_block_add(c), is_defend_card(c.id), include_stretch, false, h_vitruvian);
                }
                if (c.enchant_id == static_cast<uint8_t>(EnchantId::ADROIT) && c.enchant_amt > 0) {
                    b += calc_card_block(s, static_cast<int32_t>(c.enchant_amt), is_defend_card(c.id), include_stretch, false, h_vitruvian);
                }
                return b;
            };
            int32_t eff_blk = calc_one_blk(true);
            if (ench_play_mult > 1 && c.id != CardId::BONE_SHARDS && c.id != CardId::SACRIFICE) {
                int32_t eff_blk_later = (p_stretch > 0) ? calc_one_blk(false) : eff_blk;
                eff_blk += eff_blk_later * (ench_play_mult - 1);
            }
            hand_eff_blk[i] = eff_blk;

            const bool upg_no_exh = (upg && ((m.meta_flags & CMF_UPG_NO_EXHAUST) != 0)) ||
                                    (c.enchant_id == static_cast<uint8_t>(EnchantId::SOULS_POWER));
            bool will_exh = (c.enchant_id == static_cast<uint8_t>(EnchantId::GOOPY)) ||
                            (!upg_no_exh && ((m.meta_flags & CMF_EXHAUST) || (c.flags & CF_EXHAUST))) ||
                            (m.type == CT_SKILL && p_corrupt > 0);
            hand_exhausts[i] = will_exh;

            int32_t eot_c = 0;
            if (c.id == CardId::BURN) eot_c = upg ? 4 : 2;
            else if (c.id == CardId::WITHER) eot_c = 3 * (1 + static_cast<int32_t>(p.aeonglass_intensity));
            else if (c.id == CardId::INFECTION) eot_c = 3;
            else if (c.id == CardId::TOXIC) eot_c = 5;
            else if (c.id == CardId::BECKON) eot_c = 6;
            else if (c.id == CardId::BAD_LUCK) eot_c = 13;
            else if (c.id == CardId::DECAY) eot_c = 2;
            else if (c.id == CardId::REGRET) eot_c = p.hand.count;
            if (p_intangible && eot_c > 1) eot_c = 1;
            hand_eot_dmg += eot_c;

            bool playable = (s.choice.mode == CHOICE_NONE) && can_play_card_untargeted(s, i);
            bool choice_elig = false;
            if (s.choice.mode != CHOICE_NONE && is_hand_choice_mode(s.choice.mode)) {
                for (int k = 0; k < s.choice.num_candidates && k < MAX_CHOICE_CANDS; ++k) {
                    if (s.choice.candidates[k] == static_cast<uint8_t>(i)) { choice_elig = true; break; }
                }
            }

            float* f = push_token(TOK_HAND_CARD, ent_card(c.id), &hand_seq_idx[i]);
            if (f) {
                f[0]  = 1.0f;
                // ZERO slot index! f[1] = playable/cost-modified indicator instead of i/10!
                f[1]  = (c.flags & (CF_FREE_TURN | CF_FREE_COMBAT)) ? 1.0f : 0.0f;
                f[2]  = upg ? 1.0f : 0.0f;
                f[3]  = static_cast<float>(cost) / 5.0f;
                f[4]  = static_cast<float>(eff_dmg) / 30.0f;
                f[5]  = static_cast<float>(eff_blk) / 30.0f;
                const int32_t eff_magic = (c.id == CardId::SHOW_OFF) ? (5 + c.misc)
                    : (c.id == CardId::VOLTAIC) ? static_cast<int32_t>(p.lightning_channeled_combat)
                    : (c.id == CardId::COMPILE_DRIVER) ? static_cast<int32_t>(count_distinct_orb_types(p))
                    : magic;
                f[6]  = static_cast<float>(eff_magic) / 10.0f;
                f[7]  = (m.type == CT_ATTACK) ? 1.0f : 0.0f;
                f[8]  = (m.type == CT_SKILL)  ? 1.0f : 0.0f;
                f[9]  = (m.type == CT_POWER)  ? 1.0f : 0.0f;
                f[10] = (m.type == CT_STATUS || m.type == CT_CURSE) ? 1.0f : 0.0f;
                f[11] = (m.target == TT_ANY_ENEMY) ? 1.0f : 0.0f;
                f[12] = (m.target == TT_ALL_ENEMY) ? 1.0f : 0.0f;
                f[13] = will_exh ? 1.0f : 0.0f;
                f[14] = (r.character == CHAR_NECROBINDER || r.character == CHAR_REGENT || r.character == CHAR_DEFECT)
                    ? (is_card_ethereal(c, m) ? 1.0f : 0.0f)
                    : ((((m.meta_flags & CMF_ETHEREAL) && !(upg && (m.meta_flags & CMF_UPG_NO_ETHEREAL))) || (c.flags & CF_ETHEREAL)) ? 1.0f : 0.0f);
                f[15] = ((m.meta_flags & CMF_RETAIN) || (c.flags & CF_RETAIN) ||
                         ((r.character == CHAR_SILENT || r.character == CHAR_NECROBINDER || r.character == CHAR_REGENT || r.character == CHAR_DEFECT) && (upg && (m.meta_flags & CMF_UPG_RETAIN))) ||
                         (r.character == CHAR_SILENT && is_shiv_card(c.id) && p_phantom > 0))
                    ? 1.0f : 0.0f;
                f[16] = static_cast<float>(c.enchant_id) / 22.0f;
                f[17] = static_cast<float>(c.enchant_amt) / 10.0f;
                f[18] = (c.afflictions != 0) ? 1.0f : 0.0f;
                f[19] = playable ? 1.0f : 0.0f;
                f[20] = choice_elig ? 1.0f : 0.0f;
                f[21] = static_cast<float>(std::max<int32_t>(0, hand_play_mult[i] - 1)) / 3.0f; // Extra replays (HiddenGem/Spiral/Glam/SoldiersStew/SwordSage)
                // Positive = EOT status/curse dmg (Status/Curse only); Negative = Sly (-0.5/-1.0) or Regent eff_star_cost (-scost/7.0)
                if (eot_c > 0) {
                    f[22] = static_cast<float>(eot_c) / 15.0f;
                } else if (is_card_sly(c)) {
                    f[22] = (c.enchant_flags & (CEF_SLY_TURN | CEF_SLY_COMBAT)) ? -1.0f : -0.5f;
                } else if (r.character == CHAR_REGENT) {
                    const int16_t eff_sc = get_card_star_cost_in_combat(s, c, m);
                    f[22] = (eff_sc > 0) ? (-static_cast<float>(std::min<int16_t>(eff_sc, 14)) / 7.0f) : 0.0f;
                } else {
                    f[22] = 0.0f;
                }
                f[23] = (r.character == CHAR_REGENT && (m.meta_flags & CMF_XSTAR))
                    ? -1.0f
                    : ((m.meta_flags & CMF_XCOST) ? 1.0f : 0.0f);
            }
        }

        const int32_t eff_disint = (p_intangible && p_disint > 1) ? 1 : p_disint;
        const int32_t eff_constrict = (p_intangible && p_constrict > 1) ? 1 : p_constrict;
        const int32_t non_atk_eot = eff_disint + eff_constrict + p.pending_steam_dmg + hand_eot_dmg;
        const int32_t total_incoming = non_atk_eot + sum_enemy_incoming;
        const int32_t wuppy_absorb = (p.wuppy_hp > 0) ? std::min<int32_t>(p.wuppy_hp, sum_enemy_incoming) : 0;
        const int32_t post_wuppy_atk = sum_enemy_incoming - wuppy_absorb;
        const int32_t rem_blk_for_atk = std::max<int32_t>(0, static_cast<int32_t>(p.block) - non_atk_eot);
        const int32_t osty_absorb = (r.character == CHAR_NECROBINDER && p.osty_alive)
            ? std::min<int32_t>(p.osty_hp, std::max<int32_t>(0, post_wuppy_atk - rem_blk_for_atk))
            : 0;
        const int32_t unblocked = std::max<int32_t>(0, (non_atk_eot + post_wuppy_atk) - p.block - osty_absorb);
        if (p.wuppy_max_hp > 0) {
            if (float* wf = push_token(TOK_OFFER, ent_relic(RelicId::WUPPY))) {
                wf[0] = (p.wuppy_hp > 0) ? 1.0f : 0.0f;
                wf[1] = static_cast<float>(p.wuppy_hp) / 60.0f;
                wf[2] = static_cast<float>(p.wuppy_max_hp) / 60.0f;
            }
        }

        // Fill combat globals (56..71 + 104..115 + 120..127)
        globals[56] = static_cast<float>(p.energy) / 5.0f;
        globals[57] = static_cast<float>(p.max_energy) / 5.0f;
        globals[58] = static_cast<float>(p.block) / 30.0f;
        globals[59] = static_cast<float>(s.round_num) / 20.0f;
        globals[60] = static_cast<float>(p.cards_played_turn) / 10.0f;
        globals[61] = static_cast<float>(p.attacks_played_turn) / 10.0f;
        globals[62] = static_cast<float>(total_incoming) / 40.0f;
        globals[63] = static_cast<float>(unblocked) / 40.0f;
        globals[64] = std::min(2.0f, static_cast<float>(unblocked) / static_cast<float>(std::max<int16_t>(1, p.hp)));
        globals[65] = static_cast<float>(p.draw.count) / 30.0f;
        globals[66] = static_cast<float>(p.discard.count) / 30.0f;
        globals[67] = static_cast<float>(p.exhaust.count) / 30.0f;
        globals[68] = p.exhausted_this_turn ? 1.0f : 0.0f;
        globals[69] = p.lost_hp_this_turn ? 1.0f : 0.0f;
        globals[70] = static_cast<float>(s.choice.mode) / 10.0f;
        globals[71] = 1.0f;

        auto sum_pile = [&](const CardPile<MAX_PILE>& pile, float* out6) {
            int atk = 0, skl = 0, pwr = 0, bad = 0, upg = 0, csum = 0;
            for (int i = 0; i < pile.count; ++i) {
                const CardInstance& ci = pile.cards[i];
                const CardMeta cm = get_card_meta(ci.id);
                const CardType eff_t = get_effective_card_type(ci, cm);
                if (eff_t == CT_ATTACK) atk++;
                else if (eff_t == CT_SKILL) skl++;
                else if (eff_t == CT_POWER) pwr++;
                else bad++;
                if (ci.flags & CF_UPGRADED) upg++;
                csum += std::max<int>(0, get_card_cost_fast(s, ci, cm, eff_t, has_corrupt_b, has_free_atk_b, dampened_b, p_tangled, has_free_skl_b, /*apply_hand_overrides=*/false));
            }
            float inv = pile.count > 0 ? 1.0f / static_cast<float>(pile.count) : 0.0f;
            out6[0] = atk * inv; out6[1] = skl * inv; out6[2] = pwr * inv;
            out6[3] = bad * inv; out6[4] = (csum * inv) / 3.0f; out6[5] = upg * inv;
        };
        sum_pile(p.draw, globals + 104);
        sum_pile(p.discard, globals + 110);

        globals[120] = static_cast<float>(p.nunchaku_ctr) / 10.0f;
        globals[121] = static_cast<float>(p.pen_nib_ctr) / 10.0f;
        globals[122] = static_cast<float>(p.happy_flower_ctr) / 3.0f;
        globals[123] = (p.attacks_played_turn == 0 && (rlo & RF_ART_OF_WAR)) ? 1.0f : 0.0f;
        globals[124] = (p.cards_played_turn <= 3 && (rlo & RF_POCKETWATCH)) ? 1.0f : 0.0f;
        globals[125] = static_cast<float>(p.pendulum_ctr) / 3.0f;
        globals[126] = static_cast<float>(p.tuning_fork_ctr) / 10.0f;
        globals[127] = static_cast<float>(p.iron_club_ctr) / 4.0f;

        // Build Combat Legal Candidate Actions!
        if (s.choice.mode != CHOICE_NONE) {
            const uint8_t mode = s.choice.mode;
            if (is_hand_choice_mode(mode)) {
                for (int k = 0; k < s.choice.num_candidates && k < MAX_CHOICE_CANDS; ++k) {
                    uint8_t cand = s.choice.candidates[k];
                    if (cand == 0xFF) {
                        float* cf = push_cand(0, 0, CSEM_COMBAT_CHOICE_DONE, ACT_EXT_CHOICE_START + MAX_HAND);
                        if (cf) {
                            cf[0] = 1.0f;
                            cf[1] = static_cast<float>(mode) / 10.0f;
                            cf[7] = static_cast<float>(s.choice.pending_draw) / 5.0f;
                        }
                    } else if (cand < p.hand.count && cand < MAX_HAND) {
                        float* cf = push_cand(hand_seq_idx[cand], 0, CSEM_COMBAT_CHOICE, ACT_EXT_CHOICE_START + cand);
                        if (cf) {
                            cf[0] = 1.0f;
                            cf[1] = static_cast<float>(mode) / 10.0f;
                            cf[2] = static_cast<float>(hand_cost[cand]) / 5.0f;
                            cf[3] = (p.hand.cards[cand].flags & CF_UPGRADED) ? 1.0f : 0.0f;
                            cf[7] = static_cast<float>(s.choice.pending_draw) / 5.0f;
                            if (r.character == CHAR_SILENT) {
                                const CardInstance& chc = p.hand.cards[cand];
                                cf[4] = is_card_sly(chc) ? 1.0f : 0.0f;
                                cf[5] = (chc.enchant_flags & CEF_SLY_TURN) ? 1.0f : 0.0f;
                                cf[6] = (chc.enchant_flags & CEF_SLY_COMBAT) ? 1.0f : 0.0f;
                            } else if (r.character == CHAR_FOOL && mode == CHOICE_FLORESCENCE) {
                                cf[4] = (s.choice.pending_str > 0) ? 1.0f : 0.0f; // 1.0 = upgraded TheShot+
                            } else if (r.character == CHAR_REGENT && (mode == CHOICE_BEGONE || mode == CHOICE_GUARDS)) {
                                cf[4] = (s.choice.pending_str > 0) ? 1.0f : 0.0f; // 1.0 = upgraded Minion token
                            } else if (r.character == CHAR_DEFECT && mode == CHOICE_SCAVENGE) {
                                cf[4] = static_cast<float>(s.choice.pending_str) / 5.0f; // EnergyNextTurn gained (2/3)
                            }
                        }
                    }
                }
            } else if (mode == CHOICE_KNOWLEDGE_CURSE) {
                for (int k = 0; k < 2; ++k) {
                    int16_t oseq = 0;
                    int32_t eid = ENT_OFF_FX + 24 + (k == 0 ? 0 : (1 + s.choice.pending_curse_rank));
                    float* f = push_token(TOK_OFFER, eid, &oseq);
                    if (f) {
                        f[0] = 1.0f;
                        f[1] = (k == 0) ? static_cast<float>(6 + s.choice.pending_curse_rank) / 10.0f : 0.0f;
                        f[2] = (k == 1) ? static_cast<float>(1 + s.choice.pending_curse_rank) / 3.0f : 0.0f;
                        f[6] = static_cast<float>(mode) / 10.0f;
                    }
                    float* cf = push_cand(oseq, 0, CSEM_COMBAT_CHOICE, ACT_EXT_CHOICE_START + k);
                    if (cf) {
                        cf[0] = (k == 0) ? static_cast<float>(6 + s.choice.pending_curse_rank) / 10.0f : 0.0f;
                        cf[1] = (k == 1) ? 1.0f : 0.0f;
                    }
                }
            } else {
                // Non-hand card choices: DISCOVER / HEADBUTT / LIQUID_MEMORIES / DROPLET_PRECOG / KICHANT / LOCKED_IN
                // Deduplicate strictly identical cards (incl. flags, enchant_flags, enchant_extra, afflictions) and
                // preserve multiplicity in f[1] for CHOICE_KICHANT so the policy knows exact discard counts!
                struct SeenChoice {
                    CardId id; uint8_t flags; uint8_t eid; uint8_t eamt; uint8_t eflags;
                    uint8_t aff; int8_t cost; int8_t cost_ov; uint8_t cost_ov_cnt;
                    int8_t cost_dt; int8_t cost_dp; int8_t cost_dc; int16_t misc; int16_t eextra; float* tok_f; uint8_t cnt;
                };
                SeenChoice seen[MAX_CHOICE_CANDS];
                int n_seen = 0;
                for (int k = 0; k < s.choice.num_candidates && k < MAX_CHOICE_CANDS; ++k) {
                    if (mode == CHOICE_DISCOVER_CARD && s.choice.candidates[k] == 0xFF) {
                        float* cf = push_cand(0, 0, CSEM_COMBAT_CHOICE_DONE, ACT_EXT_CHOICE_START + k);
                        if (cf) {
                            cf[0] = 1.0f;
                            cf[1] = static_cast<float>(mode) / 10.0f;
                        }
                        continue;
                    }
                    CardId cid = CardId::NONE;
                    uint8_t upg = 0, cflags = 0, eid = 0, eamt = 0, eflags = 0, aff = 0, cov_cnt = 0;
                    int8_t ccost = 0, cov = -1, cdt = 0, cdp = 0, cdc = 0;
                    int16_t cmisc = 0, eextra = 0;
                    if (mode == CHOICE_DISCOVER_CARD && k < 3) {
                        cid = s.choice.discover_ids[k];
                        upg = (s.choice.pending_exhaust & 1) ? 1 : 0; // bit0: Toolbox+Bellows / Abundance upgrades chosen card!
                        cflags = upg ? CF_UPGRADED : 0;
                        if (s.choice.pending_draw == 0) {
                            ccost = 0; // Potion discover: free this turn
                        } else if (cid != CardId::NONE) {
                            // Toolbox / Quasar discover: normal combat cost (accounting for Bellows upgrade / Corruption / etc.)
                            const CardMeta dcm = get_card_meta(cid);
                            CardInstance tmp_c{};
                            tmp_c.id = cid;
                            tmp_c.cost_override = -1;
                            if (upg) tmp_c.flags |= CF_UPGRADED;
                            ccost = get_card_cost_fast(s, tmp_c, dcm, get_effective_card_type(tmp_c, dcm), has_corrupt_b, has_free_atk_b, dampened_b, p_tangled, has_free_skl_b);
                        }
                    } else if (mode == CHOICE_HEADBUTT_DISCARD || mode == CHOICE_LIQUID_MEMORIES ||
                               mode == CHOICE_GRAVEBLAST || mode == CHOICE_DREDGE || mode == CHOICE_HOLOGRAM) {
                        uint8_t dslot = s.choice.candidates[k];
                        if (dslot < p.discard.count) {
                            const auto& dc = p.discard.cards[dslot];
                            cid = dc.id; upg = (dc.flags & CF_UPGRADED) ? 1 : 0; cflags = dc.flags;
                            eid = dc.enchant_id; eamt = dc.enchant_amt; eflags = dc.enchant_flags;
                            aff = dc.afflictions; cmisc = dc.misc; eextra = dc.enchant_extra;
                            cov = dc.cost_override; cov_cnt = dc.cost_override_base_cnt;
                            cdt = dc.cost_delta_turn; cdp = dc.cost_delta_until_played; cdc = dc.cost_delta_combat;
                            const CardMeta dcm = get_card_meta(cid);
                            ccost = (mode == CHOICE_LIQUID_MEMORIES) ? 0
                                : get_card_cost_fast(s, dc, dcm, get_effective_card_type(dc, dcm), has_corrupt_b, has_free_atk_b, dampened_b, p_tangled, has_free_skl_b);
                        }
                    } else if (mode == CHOICE_DROPLET_PRECOG || mode == CHOICE_KICHANT || mode == CHOICE_LOCKED_IN ||
                               mode == CHOICE_CLEANSE || mode == CHOICE_SEANCE ||
                               mode == CHOICE_CHARGE || mode == CHOICE_FOREGONE_CONCLUSION) {
                        uint8_t drslot = s.choice.candidates[k];
                        if (drslot < p.draw.count) {
                            const auto& dc = p.draw.cards[drslot];
                            cid = dc.id; upg = (dc.flags & CF_UPGRADED) ? 1 : 0; cflags = dc.flags;
                            eid = dc.enchant_id; eamt = dc.enchant_amt; eflags = dc.enchant_flags;
                            aff = dc.afflictions; cmisc = dc.misc; eextra = dc.enchant_extra;
                            cov = dc.cost_override; cov_cnt = dc.cost_override_base_cnt;
                            cdt = dc.cost_delta_turn; cdp = dc.cost_delta_until_played; cdc = dc.cost_delta_combat;
                            const CardMeta dcm = get_card_meta(cid);
                            ccost = get_card_cost_fast(s, dc, dcm, get_effective_card_type(dc, dcm), has_corrupt_b, has_free_atk_b, dampened_b, p_tangled, has_free_skl_b);
                        }
                    }
                    if (cid == CardId::NONE) continue;
                    bool dup = false;
                    if (mode != CHOICE_DISCOVER_CARD) {
                        for (int j = 0; j < n_seen; ++j) {
                            if (seen[j].id == cid && seen[j].flags == cflags && seen[j].eid == eid &&
                                seen[j].eamt == eamt && seen[j].eflags == eflags && seen[j].aff == aff &&
                                seen[j].cost == ccost && seen[j].cost_ov == cov && seen[j].cost_ov_cnt == cov_cnt &&
                                seen[j].cost_dt == cdt && seen[j].cost_dp == cdp && seen[j].cost_dc == cdc &&
                                seen[j].misc == cmisc && seen[j].eextra == eextra) {
                                dup = true;
                                if (mode == CHOICE_KICHANT && seen[j].tok_f) {
                                    seen[j].cnt++;
                                    seen[j].tok_f[1] = static_cast<float>(seen[j].cnt) / 4.0f;
                                }
                                break;
                            }
                        }
                    }
                    if (dup) continue;

                    const CardMeta cm = get_card_meta(cid);
                    CardInstance tmp_meta_c{};
                    tmp_meta_c.id = cid;
                    tmp_meta_c.misc = cmisc;
                    const CardType eff_ct = get_effective_card_type(tmp_meta_c, cm);
                    int32_t cdmg = (cid == CardId::MAD_SCIENCE && (cmisc & 0x4000))
                        ? ((eff_ct == CT_ATTACK) ? (cmisc & 0xFF) : 0)
                        : ((upg ? cm.upg_dmg : cm.base_dmg) + ((eff_ct == CT_ATTACK && cid != CardId::MAD_SCIENCE) ? cmisc : 0));
                    int32_t cblk = (cid == CardId::MAD_SCIENCE && (cmisc & 0x4000))
                        ? ((eff_ct == CT_SKILL) ? (cmisc & 0xFF) : 0)
                        : ((upg ? cm.upg_blk : cm.base_blk) + ((cid == CardId::GENETIC_ALGORITHM) ? cmisc : 0));
                    int16_t oseq = 0;
                    float* f = push_token(TOK_OFFER, ent_card(cid), &oseq);
                    if (n_seen < MAX_CHOICE_CANDS) {
                        seen[n_seen++] = {cid, cflags, eid, eamt, eflags, aff, ccost, cov, cov_cnt, cdt, cdp, cdc, cmisc, eextra, f, 1};
                    }
                    if (f) {
                        f[0] = 1.0f;
                        if (mode == CHOICE_KICHANT) f[1] = 0.25f;
                        // ZERO choice index! Pure semantic card attributes:
                        f[2] = upg ? 1.0f : 0.0f;
                        f[3] = static_cast<float>(ccost) / 5.0f;
                        f[4] = static_cast<float>(cdmg) / 30.0f;
                        f[5] = static_cast<float>(cblk) / 30.0f;
                        f[6] = static_cast<float>(mode) / 10.0f;
                        f[7] = (eff_ct == CT_ATTACK) ? 1.0f : 0.0f;
                        f[8] = (eff_ct == CT_SKILL)  ? 1.0f : 0.0f;
                        f[9] = (eff_ct == CT_POWER)  ? 1.0f : 0.0f;
                        f[10] = static_cast<float>(eid) / 22.0f;
                        f[11] = static_cast<float>(eamt) / 10.0f;
                        f[12] = (cid == CardId::SHOW_OFF) ? (static_cast<float>(5 + cmisc) / 10.0f)
                              : (cid == CardId::THE_SCYTHE ? (static_cast<float>(cmisc) / 20.0f) : 0.0f);
                        f[13] = (cflags & CF_EXHAUST) ? 1.0f : 0.0f;
                        f[14] = (cflags & CF_RETAIN) ? 1.0f : 0.0f;
                        f[15] = (cflags & CF_ETHEREAL) ? 1.0f : 0.0f;
                        f[16] = (aff != 0) ? (static_cast<float>(aff) / 16.0f) : 0.0f;
                        f[17] = (eflags != 0) ? (static_cast<float>(eflags) / 16.0f) : 0.0f;
                        f[18] = static_cast<float>(static_cast<int>(cdt) + static_cast<int>(cdp) + static_cast<int>(cdc) + ((cov >= 0) ? (cov + 1) : 0)) / 5.0f;
                        f[19] = (eextra != 0) ? (static_cast<float>(eextra) / 10.0f) : 0.0f;
                        if (r.character == CHAR_REGENT) {
                            const bool free_offer = (mode == CHOICE_DISCOVER_CARD && s.choice.pending_draw == 0) ||
                                                    (mode == CHOICE_LIQUID_MEMORIES) ||
                                                    ((cflags & (CF_FREE_TURN | CF_FREE_COMBAT)) != 0);
                            f[22] = (!free_offer && cm.star_cost > 0) ? (-static_cast<float>(cm.star_cost) / 7.0f) : 0.0f;
                            f[23] = (cm.meta_flags & CMF_XSTAR) ? -1.0f : ((cm.meta_flags & CMF_XCOST) ? 1.0f : 0.0f);
                        }
                    }
                    float* cf = push_cand(oseq, 0, CSEM_COMBAT_CHOICE, ACT_EXT_CHOICE_START + k);
                    if (cf) {
                        cf[0] = static_cast<float>(cdmg) / 30.0f;
                        cf[1] = static_cast<float>(cblk) / 30.0f;
                        cf[2] = static_cast<float>(ccost) / 5.0f;
                        cf[3] = upg ? 1.0f : 0.0f;
                        cf[4] = (cid == CardId::SHOW_OFF) ? (static_cast<float>(5 + cmisc) / 10.0f)
                              : (cid == CardId::THE_SCYTHE ? (static_cast<float>(cmisc) / 20.0f) : 0.0f);
                        if (mode == CHOICE_DREDGE || mode == CHOICE_CHARGE || mode == CHOICE_FOREGONE_CONCLUSION) {
                            cf[7] = static_cast<float>(s.choice.pending_draw) / 5.0f;
                        }
                    }
                }
            }
        } else {
            // Normal combat turn: End Turn + Playable Cards + Usable Potions
            {
                float* cf = push_cand(0, 0, CSEM_END_TURN, 0);
                if (cf) {
                    int32_t ori_blk = (((rlo & RF_ORICHALCUM) && p.block == 0) ? 6 : 0)
                                    + (((p.event_relic_mask & ERF_FAKE_ORICHALCUM) && p.block == 0) ? 3 : 0);
                    int32_t defect_eot_frost = 0;
                    if (r.character == CHAR_DEFECT && p.orb_count > 0) {
                        const bool has_cables = (p.defect_relic_mask & DRF_GOLD_PLATED_CABLES) != 0;
                        for (int oi = 0; oi < p.orb_count && oi < MAX_ORBS; ++oi) {
                            if (p.orbs[oi].type == ORB_FROST) {
                                defect_eot_frost += modify_orb_value(s, 2, ORB_FROST) * ((oi == 0 && has_cables) ? 2 : 1);
                            }
                        }
                        const int32_t p_csh = static_cast<int32_t>(p.powers.get(PowerId::CONSUMING_SHADOW_POWER));
                        if (p_csh > 0) {
                            const int32_t n_ev_back = std::min<int32_t>(p_csh, static_cast<int32_t>(p.orb_count));
                            for (int k = 0; k < n_ev_back; ++k) {
                                const int oi = static_cast<int>(p.orb_count) - 1 - k;
                                if (p.orbs[oi].type == ORB_FROST) {
                                    defect_eot_frost += modify_orb_value(s, 5, ORB_FROST);
                                }
                            }
                        }
                    }
                    int32_t rem_blk_eot = std::max<int32_t>(0, static_cast<int32_t>(p.block) + ori_blk + defect_eot_frost - non_atk_eot);
                    int32_t eot_osty = (r.character == CHAR_NECROBINDER && p.osty_alive)
                        ? std::min<int32_t>(p.osty_hp, std::max<int32_t>(0, post_wuppy_atk - rem_blk_eot))
                        : 0;
                    int32_t eot_unblk = std::max<int32_t>(0, (non_atk_eot + post_wuppy_atk) - (static_cast<int32_t>(p.block) + ori_blk + defect_eot_frost) - eot_osty);
                    cf[4]  = -static_cast<float>(eot_unblk) / 30.0f;
                    cf[5]  = static_cast<float>(p.energy) / 5.0f;
                    cf[8]  = ((rlo & RF_ART_OF_WAR) && p.attacks_played_turn == 0) ? 1.0f : 0.0f;
                    cf[9]  = ((rlo & RF_POCKETWATCH) && p.cards_played_turn <= 3) ? 1.0f : 0.0f;
                    cf[10] = (ori_blk > 0) ? 1.0f : 0.0f;
                }
            }

            // Playable hand cards (deduplicate identical hand cards for candidate list; permutation-invariant!)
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
                        cj.misc == ci.misc && cj.enchant_id == ci.enchant_id &&
                        cj.enchant_amt == ci.enchant_amt && cj.enchant_flags == ci.enchant_flags &&
                        cj.enchant_extra == ci.enchant_extra && cj.afflictions == ci.afflictions) {
                        dup = true; break;
                    }
                }
                if (dup) continue;
                if (!can_play_card_untargeted(s, i)) continue;

                const CardMeta& cm = hand_meta[i];
                auto fill_card_cf = [&](float* cf, const CardConseq1Ply& cq) {
                    if (!cf) return;
                    cf[0]  = static_cast<float>(cq.total_dmg) / 30.0f;
                    cf[1]  = static_cast<float>(cq.hp_dmg) / 30.0f;
                    cf[2]  = cq.kills_target;
                    cf[3]  = cq.kills_all;
                    cf[4]  = static_cast<float>(cq.inc_reduction) / 30.0f;
                    cf[5]  = static_cast<float>(cq.net_energy) / 5.0f;
                    cf[6]  = cq.trig_pen_nib;
                    cf[7]  = cq.trig_nunchaku;
                    cf[8]  = cq.breaks_aow;
                    cf[9]  = cq.breaks_pw;
                    cf[10] = cq.trig_ctr_relic;
                    cf[11] = static_cast<float>(cq.eff_blk) / 30.0f;
                    cf[12] = static_cast<float>(hand_cost[i]) / 5.0f;
                    cf[13] = hand_exhausts[i] ? 1.0f : 0.0f;
                    cf[14] = cq.vuln_applied;
                    cf[15] = cq.hp_frac_removed;
                };

                if (cm.target == TT_ANY_ENEMY) {
                    int ne = std::min<int>(s.num_enemies, MAX_ENEMIES);
                    for (int t = 0; t < ne; ++t) {
                        if (!s.enemies[t].alive || (s.enemies[t].flags & EF_REVIVING)) continue;
                        CardConseq1Ply cq = compute_card_conseq_1ply(
                            s, ci, cm, hand_cost[i], hand_base_dmg[i], hand_est_hits[i],
                            hand_play_mult[i], hand_eff_blk[i], hand_exhausts[i], t,
                            enemy_incoming, total_incoming, alive_targetable_cnt, p_gigant_b, sum_enemy_incoming);
                        float* cf = push_cand(hand_seq_idx[i], enemy_seq_idx[t], CSEM_PLAY_CARD_TARGET, 1 + i * 6 + t);
                        fill_card_cf(cf, cq);
                    }
                } else {
                    CardConseq1Ply cq = compute_card_conseq_1ply(
                        s, ci, cm, hand_cost[i], hand_base_dmg[i], hand_est_hits[i],
                        hand_play_mult[i], hand_eff_blk[i], hand_exhausts[i], -1,
                        enemy_incoming, total_incoming, alive_targetable_cnt, p_gigant_b, sum_enemy_incoming);
                    float* cf = push_cand(hand_seq_idx[i], 0, CSEM_PLAY_CARD_SELF, 1 + i * 6);
                    fill_card_cf(cf, cq);
                }
            }

            // Usable Combat Potions (deduplicate identical potions in belt for candidate list!)
            if (s.potions_enabled) {
                const float room_imp = (r.current_room_type == MPT_BOSS) ? 1.0f : ((r.current_room_type == MPT_ELITE) ? 0.5f : 0.0f);
                for (int sl = 0; sl < n_pot_slots; ++sl) {
                    PotionId pid = p.potions[sl];
                    if (pid == PotionId::NONE) continue;
                    bool dup_p = false;
                    for (int j = 0; j < sl; ++j) if (p.potions[j] == pid) { dup_p = true; break; }
                    if (dup_p) continue;
                    const PotionMeta pm = get_potion_meta(pid);
                    if (!pm.usable_in_combat) continue;
                    int base_act = (sl < 3) ? (61 + sl * 6) : ((sl < 5) ? (100 + (sl - 3) * 6) : (420 + (sl - 5) * 6));

                    if (pm.target == TT_ANY_ENEMY) {
                        for (int t = 0; t < s.num_enemies && t < MAX_ENEMIES; ++t) {
                            if (!can_use_potion(s, sl, t)) continue;
                            float* cf = push_cand(potion_seq_idx[sl], enemy_seq_idx[t], CSEM_USE_POTION_TARGET, base_act + t);
                            if (cf) {
                                const EnemyState& e = s.enemies[t];
                                int32_t raw_d = (pid == PotionId::FIRE_POTION) ? 20 : ((pid == PotionId::POTION_SHAPED_ROCK) ? 15 : 0);
                                if (raw_d > 0 && e.powers.get(PowerId::INTANGIBLE_POWER) > 0) raw_d = 1;
                                int32_t hd = std::max<int32_t>(0, raw_d - static_cast<int32_t>(e.block));
                                bool kills = (raw_d > 0 && !(e.flags & EF_ABOUT_TO_BLOW) && hd >= e.hp);
                                int32_t ir = 0;
                                if (kills) ir = enemy_incoming[t];
                                else if (!p_intangible && pid == PotionId::WEAK_POTION && e.powers.get(PowerId::WEAK_POWER) == 0 && e.powers.get(PowerId::ARTIFACT_POWER) == 0)
                                    ir = has_krane ? ((enemy_incoming[t] * 2) / 5) : (enemy_incoming[t] / 4);
                                // Exact sts2.dll SurroundedPower: targeted potion turns player to face target!
                                if (p.powers.get(PowerId::SURROUNDED_POWER) > 0 && !kills) {
                                    int8_t after_facing = surrounded_enemy_side(e, t);
                                    if (p.facing_enemy != after_facing) {
                                        for (int ei = 0; ei < s.num_enemies && ei < MAX_ENEMIES; ++ei) {
                                            const EnemyState& oe = s.enemies[ei];
                                            if (!oe.alive || oe.intent_hits <= 0 || oe.intent_dmg <= 0) continue;
                                            bool after_back = (surrounded_enemy_side(oe, ei) != after_facing);
                                            const int16_t oe_doom = oe.powers.get(PowerId::DOOM_POWER);
                                            const bool oe_undying = ((p.necro_relic_mask & NRF_UNDYING_SIGIL) != 0) && (oe_doom > 0) && (oe.hp <= oe_doom);
                                            int32_t ph_after = calc_attack_damage(oe.intent_dmg, oe.powers, p.powers, false, true, 0, after_back, false, false, false, has_krane, oe_undying);
                                            if (p_intangible && ph_after > 1) ph_after = 1;
                                            int32_t after_inc = ph_after * oe.intent_hits;
                                            ir += (enemy_incoming[ei] - after_inc);
                                        }
                                    }
                                }
                                int32_t u0 = std::max<int32_t>(0, total_incoming - p.block);
                                int32_t u1 = std::max<int32_t>(0, std::max<int32_t>(0, total_incoming - ir) - p.block);
                                cf[0] = static_cast<float>(raw_d) / 30.0f;
                                cf[1] = static_cast<float>(hd) / 30.0f;
                                cf[2] = kills ? 1.0f : 0.0f;
                                cf[3] = (kills && alive_targetable_cnt == 1) ? 1.0f : 0.0f;
                                cf[4] = static_cast<float>(u0 - u1) / 30.0f;
                                cf[11] = room_imp;
                                cf[12] = static_cast<float>(cur_pots_held) / static_cast<float>(std::max<int>(1, r.potion_slots));
                                cf[14] = (pid == PotionId::VULNERABLE_POTION && e.powers.get(PowerId::ARTIFACT_POWER) == 0) ? 1.0f : 0.0f;
                                cf[15] = (e.hp > 0) ? std::min(1.0f, static_cast<float>(hd) / static_cast<float>(e.hp)) : 0.0f;
                            }
                        }
                    } else if (can_use_potion(s, sl, 0)) {
                        float* cf = push_cand(potion_seq_idx[sl], 0, CSEM_USE_POTION_SELF, base_act);
                        if (cf) {
                            int32_t aoe_d = (pid == PotionId::EXPLOSIVE_AMPOULE) ? 10 : ((pid == PotionId::FOUL_POTION) ? 12 : 0);
                            int32_t tot_d = 0, tot_hd = 0, kills = 0, ir = 0;
                            if (aoe_d > 0) {
                                for (int ei = 0; ei < s.num_enemies && ei < MAX_ENEMIES; ++ei) {
                                    if (!s.enemies[ei].alive || (s.enemies[ei].flags & EF_REVIVING)) continue;
                                    int32_t d = (s.enemies[ei].powers.get(PowerId::INTANGIBLE_POWER) > 0) ? 1 : aoe_d;
                                    int32_t hd = std::max<int32_t>(0, d - static_cast<int32_t>(s.enemies[ei].block));
                                    tot_d += d; tot_hd += hd;
                                    if (!(s.enemies[ei].flags & EF_ABOUT_TO_BLOW) && hd >= s.enemies[ei].hp) { kills++; ir += enemy_incoming[ei]; }
                                }
                            }
                            int32_t p_blk = (pid == PotionId::BLOCK_POTION) ? 12 :
                                            (pid == PotionId::SHIP_IN_A_BOTTLE) ? 10 :
                                            (pid == PotionId::FORTIFIER) ? (p.block * 2) : 0;
                            if (p_blk > 0) {
                                int16_t smeld = p.powers.get(PowerId::SHADOWMELD_POWER);
                                if (smeld > 0) p_blk = std::min<int32_t>(9999, p_blk << std::min<int>(10, static_cast<int>(smeld)));
                            }
                            if (pid == PotionId::SHACKLING_POTION && !p_intangible) {
                                for (int ei = 0; ei < s.num_enemies && ei < MAX_ENEMIES; ++ei) {
                                    if (s.enemies[ei].alive && s.enemies[ei].intent_hits > 0 && s.enemies[ei].powers.get(PowerId::ARTIFACT_POWER) == 0)
                                        ir += std::min<int32_t>(enemy_incoming[ei], 7 * s.enemies[ei].intent_hits);
                                }
                            } else if (pid == PotionId::GHOST_IN_A_JAR && !p_intangible) {
                                for (int ei = 0; ei < s.num_enemies && ei < MAX_ENEMIES; ++ei) {
                                    if (s.enemies[ei].alive && enemy_incoming[ei] > s.enemies[ei].intent_hits) {
                                        ir += (enemy_incoming[ei] - static_cast<int32_t>(s.enemies[ei].intent_hits));
                                    }
                                }
                            }
                            int32_t u0 = std::max<int32_t>(0, total_incoming - p.block);
                            int32_t u1 = std::max<int32_t>(0, std::max<int32_t>(0, total_incoming - ir) - (p.block + p_blk));
                            int32_t e_gain = (pid == PotionId::ENERGY_POTION) ? 2 :
                                             ((pid == PotionId::CURE_ALL || pid == PotionId::RADIANT_TINCTURE) ? 1 : 0);
                            cf[0] = static_cast<float>(tot_d) / 30.0f;
                            cf[1] = static_cast<float>(tot_hd) / 30.0f;
                            cf[2] = (alive_targetable_cnt > 0) ? (static_cast<float>(kills) / static_cast<float>(alive_targetable_cnt)) : 0.0f;
                            cf[3] = (alive_targetable_cnt > 0 && kills >= alive_targetable_cnt) ? 1.0f : 0.0f;
                            cf[4] = static_cast<float>(u0 - u1) / 30.0f;
                            cf[5] = static_cast<float>(e_gain) / 5.0f;
                            cf[11] = room_imp;
                            cf[12] = static_cast<float>(cur_pots_held) / static_cast<float>(std::max<int>(1, r.potion_slots));
                        }
                    }
                }
            }
        }

        // Silent Nightmare queued card context tokens (non-actionable TOK_OFFER emitted AFTER all
        // actionable tokens so they never crowd out hand/enemy/choice tokens; f[6]=0 & f[13]=1 cleanly
        // distinguishes them from combat choice TOK_OFFER where f[6]=mode/10 > 0!).
        if (p.nightmare_count > 0) {
            for (int ni = 0; ni < p.nightmare_count && ni < MAX_NIGHTMARE_SLOTS; ++ni) {
                const NightmareSlot& nm = p.nightmare_slots[ni];
                if (nm.card.id == CardId::NONE || nm.copies == 0) continue;
                const CardMeta nm_m = get_card_meta(nm.card.id);
                const CardType nm_ct = get_effective_card_type(nm.card, nm_m);
                const bool nm_upg = (nm.card.flags & CF_UPGRADED) != 0;
                const int8_t nm_cost = get_card_cost_fast(s, nm.card, nm_m, nm_ct, has_corrupt_b, has_free_atk_b, dampened_b, p_tangled, has_free_skl_b, /*apply_hand_overrides=*/false);
                const int32_t nm_dmg = (nm.card.id == CardId::MAD_SCIENCE && (nm.card.misc & 0x4000))
                    ? ((nm_ct == CT_ATTACK) ? (nm.card.misc & 0xFF) : 0)
                    : ((nm_upg ? nm_m.upg_dmg : nm_m.base_dmg) + ((nm_ct == CT_ATTACK && nm.card.id != CardId::MAD_SCIENCE) ? nm.card.misc : 0));
                const int32_t nm_blk = (nm.card.id == CardId::MAD_SCIENCE && (nm.card.misc & 0x4000))
                    ? ((nm_ct == CT_SKILL) ? (nm.card.misc & 0xFF) : 0)
                    : (nm_upg ? nm_m.upg_blk : nm_m.base_blk);
                float* f = push_token(TOK_OFFER, ent_card(nm.card.id));
                if (f) {
                    f[0]  = 1.0f;
                    f[1]  = static_cast<float>(nm.copies) / 6.0f;
                    f[2]  = nm_upg ? 1.0f : 0.0f;
                    f[3]  = static_cast<float>(nm_cost) / 5.0f;
                    f[4]  = static_cast<float>(nm_dmg) / 30.0f;
                    f[5]  = static_cast<float>(nm_blk) / 30.0f;
                    f[6]  = 0.0f;
                    f[7]  = (nm_ct == CT_ATTACK) ? 1.0f : 0.0f;
                    f[8]  = (nm_ct == CT_SKILL)  ? 1.0f : 0.0f;
                    f[9]  = (nm_ct == CT_POWER)  ? 1.0f : 0.0f;
                    f[10] = static_cast<float>(nm.card.enchant_id) / 22.0f;
                    f[11] = static_cast<float>(nm.card.enchant_amt) / 10.0f;
                    f[13] = 1.0f;
                }
            }
        }
        // Fool TheMagician active Orbs context tokens (non-actionable TOK_OFFER, f[6]=0 & f[14]=1)
        if (p.orb_count > 0) {
            for (int oi = 0; oi < p.orb_count && oi < MAX_ORBS; ++oi) {
                const OrbSlot& orb = p.orbs[oi];
                if (orb.type == ORB_NONE) continue;
                float* f = push_token(TOK_OFFER, ENT_OFF_FX + 17 + static_cast<int32_t>(orb.type));
                if (f) {
                    f[0]  = 1.0f;
                    f[1]  = static_cast<float>(orb.charge) / 20.0f;
                    f[2]  = static_cast<float>(orb.type) / 5.0f;
                    f[3]  = static_cast<float>(oi) / static_cast<float>(std::max<int>(1, p.orb_slot_count));
                    f[6]  = 0.0f;
                    f[14] = 1.0f;
                    if (r.character == CHAR_DEFECT) {
                        int32_t pv = 0, ev = 0;
                        if (orb.type == ORB_LIGHTNING) { pv = modify_orb_value(s, 3, ORB_LIGHTNING); ev = modify_orb_value(s, 8, ORB_LIGHTNING); }
                        else if (orb.type == ORB_FROST) { pv = modify_orb_value(s, 2, ORB_FROST); ev = modify_orb_value(s, 5, ORB_FROST); }
                        else if (orb.type == ORB_DARK) { pv = modify_orb_value(s, 6, ORB_DARK); ev = static_cast<int32_t>(orb.charge); }
                        else if (orb.type == ORB_PLASMA) { pv = 1; ev = 2; }
                        else if (orb.type == ORB_GLASS) { pv = modify_orb_value(s, static_cast<int32_t>(orb.charge), ORB_GLASS); ev = pv * 2; }
                        f[4]  = static_cast<float>(pv) / 20.0f;
                        f[5]  = static_cast<float>(ev) / 30.0f;
                        if (orb.type >= 1 && orb.type <= 5) f[6 + orb.type] = 1.0f; // f[7..11] one-hot OrbType
                        f[12] = (oi == 0) ? 1.0f : 0.0f;
                        f[15] = (p.orb_count >= p.orb_slot_count) ? 1.0f : 0.0f;
                        f[16] = static_cast<float>(p.orb_slot_count) / 10.0f;
                        f[17] = (oi == p.orb_count - 1) ? 1.0f : 0.0f;
                    }
                }
            }
        }
    } else {
        // =====================================================================
        // MACRO PHASES: Strictly position-independent offer tokens & candidates!
        // =====================================================================
        switch (r.phase) {
            case PHASE_MAP: {
                int next_r = r.map.cur_row + 1;
                uint8_t cm = r.map.get_next_col_mask(r.winged_boots_charges > 0);
                uint8_t nat = r.map.get_next_col_mask(false);
                if (cm == 0) cm = static_cast<uint8_t>(1u << 3);
                const bool fc_active = (r.fur_coat_act == r.act);
                auto count_fc_ahead = [&](int start_row, int start_col) noexcept -> int {
                    if (!fc_active || start_row >= MAX_MAP_ROWS) return 0;
                    int cnt = (r.fur_coat_marked[start_row] & (1u << start_col)) ? 1 : 0;
                    uint8_t reach_m = static_cast<uint8_t>(1u << start_col);
                    for (int rr = start_row; rr < r.map.boss_row() && rr + 1 < MAX_MAP_ROWS && rr < start_row + 3; ++rr) {
                        uint8_t nxt = 0;
                        uint8_t cur = reach_m;
                        while (cur) {
                            int cc = __builtin_ctz(cur);
                            cur &= static_cast<uint8_t>(cur - 1);
                            nxt |= r.map.child_mask[rr][cc];
                        }
                        reach_m = nxt;
                        cnt += __builtin_popcount(static_cast<unsigned>(reach_m & r.fur_coat_marked[rr + 1]));
                    }
                    return cnt;
                };
                for (int c = 0; c < MAP_WIDTH; ++c) {
                    if (!(cm & (1u << c))) continue;
                    uint8_t pt = (next_r < MAX_MAP_ROWS) ? r.map.point_type[next_r][c] : static_cast<uint8_t>(MPT_BOSS);
                    int16_t mseq = 0;
                    float* f = push_token(TOK_MAP_NODE, ENT_OFF_MAP_PT + pt, &mseq);
                    bool wb_jump = !(nat & (1u << c));
                    bool is_fc = fc_active && (next_r < MAX_MAP_ROWS) && ((r.fur_coat_marked[next_r] & (1u << c)) != 0);
                    int fc_ahead = fc_active ? count_fc_ahead(next_r, c) : 0;
                    if (f) {
                        f[0]  = 1.0f;
                        f[1]  = static_cast<float>(c - r.map.cur_col) / 6.0f; // relative 2D DAG geometry
                        f[2]  = 1.0f / 3.0f; // depth = 1
                        f[3]  = (pt == MPT_MONSTER) ? 1.0f : 0.0f;
                        f[4]  = (pt == MPT_ELITE) ? 1.0f : 0.0f;
                        f[5]  = (pt == MPT_REST_SITE) ? 1.0f : 0.0f;
                        f[6]  = (pt == MPT_SHOP) ? 1.0f : 0.0f;
                        f[7]  = (pt == MPT_UNKNOWN) ? 1.0f : 0.0f;
                        f[8]  = (pt == MPT_TREASURE) ? 1.0f : 0.0f;
                        f[9]  = (pt == MPT_BOSS) ? 1.0f : 0.0f;
                        if (next_r < MAX_MAP_ROWS) {
                            f[10] = static_cast<float>(r.map.max_elites_ahead[next_r][c]) / 6.0f;
                            f[11] = static_cast<float>(r.map.max_rests_ahead[next_r][c]) / 6.0f;
                            f[12] = static_cast<float>(r.map.max_shops_ahead[next_r][c]) / 3.0f;
                            f[13] = static_cast<float>(r.map.max_unknowns_ahead[next_r][c]) / 10.0f;
                            f[14] = static_cast<float>(r.map.dist_to_rest[next_r][c]) / 10.0f;
                            f[15] = static_cast<float>(r.map.dist_to_shop[next_r][c]) / 10.0f;
                            f[16] = static_cast<float>(r.map.dist_to_elite[next_r][c]) / 10.0f;
                            f[18] = static_cast<float>(__builtin_popcount(r.map.child_mask[next_r][c])) / 4.0f;
                        }
                        f[17] = wb_jump ? 1.0f : 0.0f;
                        f[19] = static_cast<float>(c) / 6.0f; // 2D map column coordinate
                        f[20] = is_fc ? 1.0f : 0.0f;          // FurCoat 1-HP marked node!
                        f[21] = static_cast<float>(std::min(4, fc_ahead)) / 4.0f;
                        if (map_dag_v32 && next_r < MAX_MAP_ROWS) {
                            f[22] = static_cast<float>(r.map.min_elites_ahead[next_r][c]) / 4.0f;
                            f[23] = static_cast<float>(r.map.min_combats_ahead[next_r][c]) / 10.0f;
                        }
                    }
                    float* cf = push_cand(mseq, 0, CSEM_MAP_MOVE, E2E_ACT_MAP_START + c);
                    if (cf) {
                        cf[0] = wb_jump ? 1.0f : 0.0f;
                        cf[1] = (pt == MPT_ELITE) ? 1.0f : 0.0f;
                        cf[2] = (pt == MPT_REST_SITE) ? 1.0f : 0.0f;
                        cf[3] = (pt == MPT_SHOP) ? 1.0f : 0.0f;
                        cf[4] = (pt == MPT_MONSTER) ? 1.0f : 0.0f;
                        cf[5] = (pt == MPT_UNKNOWN) ? 1.0f : 0.0f;
                        cf[6] = (pt == MPT_BOSS) ? 1.0f : 0.0f;
                        if (next_r < MAX_MAP_ROWS) {
                            cf[7]  = static_cast<float>(r.map.max_elites_ahead[next_r][c]) / 6.0f;
                            cf[8]  = static_cast<float>(r.map.max_rests_ahead[next_r][c]) / 6.0f;
                            cf[9]  = static_cast<float>(r.map.dist_to_rest[next_r][c]) / 10.0f;
                            cf[10] = static_cast<float>(r.map.dist_to_elite[next_r][c]) / 10.0f;
                            if (map_dag_v32) {
                                uint8_t c2 = r.map.child_mask[next_r][c];
                                float ch_r = 0.0f, ch_s = 0.0f;
                                if (next_r + 1 < r.map.boss_row() && next_r + 1 < MAX_MAP_ROWS) {
                                    uint8_t tm = c2;
                                    while (tm) {
                                        int nc = __builtin_ctz(tm);
                                        tm &= static_cast<uint8_t>(tm - 1);
                                        uint8_t npt = r.map.point_type[next_r + 1][nc];
                                        if (npt == MPT_REST_SITE) ch_r = 1.0f;
                                        else if (npt == MPT_SHOP) ch_s = 1.0f;
                                    }
                                }
                                cf[13] = ch_r;
                                cf[14] = ch_s;
                                cf[15] = static_cast<float>(__builtin_popcount(c2)) / 4.0f;
                            }
                        }
                        cf[11] = is_fc ? 1.0f : 0.0f;
                        cf[12] = static_cast<float>(std::min(4, fc_ahead)) / 4.0f;
                    }
                }
                break;
            }
            case PHASE_CARD_REWARD: {
                for (int i = 0; i < r.num_card_offers && i < MAX_CARD_REWARD_OPTS; ++i) {
                    const CardOffer& co = r.card_offers[i];
                    const CardMeta cm = get_card_meta(co.id);
                    int16_t oseq = 0;
                    float* f = push_token(TOK_OFFER, ent_card(co.id), &oseq);
                    if (f) {
                        f[0] = 1.0f;
                        // ZERO offer index!
                        f[2] = co.upgraded ? 1.0f : 0.0f;
                        f[3] = static_cast<float>(cm.cost) / 5.0f;
                        f[4] = static_cast<float>(co.upgraded ? cm.upg_dmg : cm.base_dmg) / 30.0f;
                        f[5] = static_cast<float>(co.upgraded ? cm.upg_blk : cm.base_blk) / 30.0f;
                        f[6] = static_cast<float>(co.rarity) / 4.0f;
                        f[7] = (cm.type == CT_ATTACK) ? 1.0f : 0.0f;
                        f[8] = (cm.type == CT_SKILL) ? 1.0f : 0.0f;
                        f[9] = (cm.type == CT_POWER) ? 1.0f : 0.0f;
                        f[10] = static_cast<float>(co.enchant_id) / 22.0f;
                        f[11] = static_cast<float>(co.enchant_amt) / 10.0f;
                        if (r.character == CHAR_REGENT) {
                            f[22] = (cm.star_cost > 0) ? (-static_cast<float>(cm.star_cost) / 7.0f) : 0.0f;
                            f[23] = (cm.meta_flags & CMF_XSTAR) ? -1.0f : ((cm.meta_flags & CMF_XCOST) ? 1.0f : 0.0f);
                        }
                    }
                    const int32_t take_act = (i < 4) ? (E2E_ACT_OPT_START + i) : (ACT_EXT_CARD_TAKE_START + i);
                    float* cf = push_cand(oseq, 0, CSEM_CARD_REWARD_TAKE, take_act);
                    if (cf) {
                        cf[0] = co.upgraded ? 1.0f : 0.0f;
                        cf[1] = static_cast<float>(co.rarity) / 4.0f;
                        cf[2] = static_cast<float>(cm.cost) / 5.0f;
                        cf[3] = (co.enchant_id != 0) ? 1.0f : 0.0f;
                        cf[4] = static_cast<float>(r.card_reward_picks_left) / 2.0f;
                    }
                }
                if (r.card_reward_can_reroll && (r.macro_relic_mask & MRF_DRIFTWOOD)) {
                    float* cf = push_cand(0, 0, CSEM_CARD_REWARD_REROLL, ACT_EXT_CARD_REROLL);
                    if (cf) cf[0] = 1.0f;
                }
                if (r.card_reward_is_select != 1 || r.num_card_offers == 0) {
                    push_cand(0, 0, CSEM_CARD_REWARD_SKIP, E2E_ACT_OPT_START + 4);
                }
                break;
            }
            case PHASE_SHOP: {
                if (r.in_fake_shop) {
                    if (float* ef = push_token(TOK_EVENT_CTX, ent_event(120))) {
                        ef[0] = 1.0f;
                        ef[3] = 1.0f; // FakeMerchant shop context
                    }
                    for (int i = 0; i < 6; ++i) {
                        if (r.fake_shop_sold[i] || !is_valid_relic_cat(r.fake_shop_cats[i])) continue;
                        const int16_t price = r.fake_shop_prices[i];
                        const bool can_buy = (r.gold >= price);
                        int16_t oseq = 0;
                        float* f = push_token(TOK_OFFER, ent_relic(get_catalog_relic_id(r.fake_shop_cats[i])), &oseq);
                        if (f) {
                            f[0] = 1.0f;
                            f[2] = static_cast<float>(price) / 200.0f;
                            f[3] = can_buy ? 1.0f : 0.0f;
                            f[4] = static_cast<float>(get_catalog_relic_rarity(r.fake_shop_cats[i])) / 7.0f;
                            f[5] = 1.0f; // FakeMerchant shop relic marker
                        }
                        if (can_buy) {
                            float* cf = push_cand(oseq, 0, CSEM_SHOP_BUY_RELIC, E2E_ACT_SHOP_START + i);
                            if (cf) {
                                cf[0] = static_cast<float>(price) / 200.0f;
                                cf[1] = static_cast<float>(r.gold - price) / 300.0f;
                                cf[2] = static_cast<float>(get_catalog_relic_rarity(r.fake_shop_cats[i])) / 7.0f;
                                cf[3] = 1.0f; // FakeMerchant shop relic marker
                            }
                        }
                    }
                    // Exact sts2.dll FakeMerchant: if holding FoulPotion inside FakeShop, allow throwing it to fight FakeMerchantMonster!
                    int foul_sl = -1;
                    for (int sl = 0; sl < n_pot_slots; ++sl) {
                        if (r.potions[sl] == PotionId::FOUL_POTION) { foul_sl = sl; break; }
                    }
                    if (foul_sl >= 0) {
                        int16_t rug_seq = 0;
                        if (float* rf = push_token(TOK_OFFER, ent_relic(RelicId::FAKE_MERCHANTS_RUG), &rug_seq)) {
                            rf[0] = 1.0f;
                            rf[5] = 1.0f;
                        }
                        float* cf = push_cand(potion_seq_idx[foul_sl], rug_seq, CSEM_EVENT_OPT, ACT_EXT_FAKE_MERCHANT_FIGHT);
                        if (cf) {
                            cf[4] = static_cast<float>(EVFX_EVENT_COMBAT) / 16.0f;
                            cf[5] = 6.0f / 5.0f; // event_combat_tag=6 (FakeMerchantMonster)
                            cf[7] = (rug_seq != 0) ? 1.0f : 0.0f;
                        }
                    }
                    push_cand(0, 0, CSEM_SHOP_LEAVE, E2E_ACT_SHOP_START + 14);
                    break;
                }
                for (int i = 0; i < 7; ++i) {
                    const auto& sc = r.shop.cards[i];
                    if (sc.sold) continue;
                    const CardMeta cm = get_card_meta(sc.id);
                    const bool can_buy = (r.gold >= sc.price && r.deck_count < MAX_MASTER_DECK);
                    int16_t oseq = 0;
                    float* f = push_token(TOK_OFFER, ent_card(sc.id), &oseq);
                    if (f) {
                        f[0] = 1.0f;
                        f[2] = static_cast<float>(sc.price) / 200.0f;
                        f[3] = can_buy ? 1.0f : 0.0f;
                        f[4] = sc.on_sale ? 1.0f : 0.0f;
                        f[5] = sc.upgraded ? 1.0f : 0.0f;
                        f[6] = static_cast<float>(cm.cost) / 5.0f;
                        f[7] = static_cast<float>(sc.rarity) / 4.0f;
                        f[8] = sc.is_colorless ? 1.0f : 0.0f;
                        f[10] = static_cast<float>(sc.enchant_id) / 22.0f;
                        f[11] = (cm.type == CT_ATTACK) ? 1.0f : 0.0f;
                        f[12] = (cm.type == CT_SKILL) ? 1.0f : 0.0f;
                        f[13] = (cm.type == CT_POWER) ? 1.0f : 0.0f;
                        if (r.character == CHAR_REGENT) {
                            f[22] = (cm.star_cost > 0) ? (-static_cast<float>(cm.star_cost) / 7.0f) : 0.0f;
                            f[23] = (cm.meta_flags & CMF_XSTAR) ? -1.0f : ((cm.meta_flags & CMF_XCOST) ? 1.0f : 0.0f);
                        }
                    }
                    if (can_buy) {
                        float* cf = push_cand(oseq, 0, CSEM_SHOP_BUY_CARD, E2E_ACT_SHOP_START + i);
                        if (cf) {
                            cf[0] = static_cast<float>(sc.price) / 200.0f;
                            cf[1] = static_cast<float>(r.gold - sc.price) / 300.0f;
                            cf[2] = sc.on_sale ? 1.0f : 0.0f;
                            cf[3] = sc.upgraded ? 1.0f : 0.0f;
                        }
                    }
                }
                for (int i = 0; i < 3; ++i) {
                    const auto& sr = r.shop.relics[i];
                    if (sr.sold || !is_valid_relic_cat(sr.catalog_idx)) continue;
                    const bool can_buy = (r.gold >= sr.price);
                    int16_t oseq = 0;
                    float* f = push_token(TOK_OFFER, ent_relic(get_catalog_relic_id(sr.catalog_idx)), &oseq);
                    if (f) {
                        f[0] = 1.0f;
                        f[2] = static_cast<float>(sr.price) / 200.0f;
                        f[3] = can_buy ? 1.0f : 0.0f;
                        f[4] = static_cast<float>(get_catalog_relic_rarity(sr.catalog_idx)) / 7.0f;
                    }
                    if (can_buy) {
                        float* cf = push_cand(oseq, 0, CSEM_SHOP_BUY_RELIC, E2E_ACT_SHOP_START + 7 + i);
                        if (cf) {
                            cf[0] = static_cast<float>(sr.price) / 200.0f;
                            cf[1] = static_cast<float>(r.gold - sr.price) / 300.0f;
                            cf[2] = static_cast<float>(get_catalog_relic_rarity(sr.catalog_idx)) / 7.0f;
                        }
                    }
                }
                for (int i = 0; i < 3; ++i) {
                    const auto& sp = r.shop.potions[i];
                    if (sp.sold) continue;
                    const bool can_buy = (!(r.combat_relic_hi & RF2_SOZU) && r.potions_held < r.potion_slots && r.gold >= sp.price);
                    int16_t oseq = 0;
                    float* f = push_token(TOK_OFFER, ent_potion(sp.id), &oseq);
                    if (f) {
                        f[0] = 1.0f;
                        f[2] = static_cast<float>(sp.price) / 200.0f;
                        f[3] = can_buy ? 1.0f : 0.0f;
                        f[4] = static_cast<float>(sp.rarity) / 4.0f;
                    }
                    if (can_buy) {
                        float* cf = push_cand(oseq, 0, CSEM_SHOP_BUY_POTION, E2E_ACT_SHOP_START + 10 + i);
                        if (cf) {
                            cf[0] = static_cast<float>(sp.price) / 200.0f;
                            cf[1] = static_cast<float>(r.gold - sp.price) / 300.0f;
                            cf[2] = static_cast<float>(sp.rarity) / 4.0f;
                        }
                    }
                }
                if (!r.shop.remove_used_here && r.gold >= r.shop.remove_price && r.deck_count > 1 && run_has_removable_card(r)) {
                    float* cf = push_cand(0, 0, CSEM_SHOP_REMOVE, E2E_ACT_SHOP_START + 13);
                    if (cf) {
                        cf[0] = static_cast<float>(r.shop.remove_price) / 200.0f;
                        cf[1] = static_cast<float>(r.gold - r.shop.remove_price) / 300.0f;
                    }
                }
                push_cand(0, 0, CSEM_SHOP_LEAVE, E2E_ACT_SHOP_START + 14);
                break;
            }
            case PHASE_ANCIENT:
            case PHASE_EVENT: {
                // Dedicated Event / Ancient context token (distinct d_model embedding per event & Ancient!)
                if (float* ef = push_token(TOK_EVENT_CTX, ent_event(r.cur_event_id))) {
                    ef[0] = 1.0f;
                    ef[1] = static_cast<float>(r.event_page_step) / 4.0f;
                    ef[2] = static_cast<float>(r.endless_conveyor_grabs) / 5.0f;
                    ef[3] = (r.phase == PHASE_ANCIENT) ? 1.0f : 0.0f;
                    ef[4] = static_cast<float>(r.event_combat_tag) / 7.0f;
                }
                // ScrollBoxes (cur_event_id == 61 && EVFX_SCROLL_BUNDLE): emit all 6 cards of the 2 disjoint bundles so the policy sees every card in both bundles!
                if (r.phase == PHASE_EVENT && r.cur_event_id == 61 && r.num_event_opts > 0 && r.event_opts[0].effect_kind == EVFX_SCROLL_BUNDLE) {
                    for (int b = 0; b < 2; ++b) {
                        int16_t b_src = 0, b_dst = 0;
                        for (int k = 0; k < 3; ++k) {
                            CardId cid = r.scroll_box_bundles[b][k];
                            if (cid == CardId::NONE) continue;
                            const CardMeta cm = get_card_meta(cid);
                            int16_t cseq = 0;
                            float* bf = push_token(TOK_OFFER, ent_card(cid), &cseq);
                            if (bf) {
                                bf[0] = 1.0f;
                                bf[3] = static_cast<float>(cm.cost) / 5.0f;
                                bf[4] = static_cast<float>(cm.base_dmg) / 30.0f;
                                bf[5] = static_cast<float>(cm.base_blk) / 30.0f;
                                bf[7] = (cm.type == CT_ATTACK) ? 1.0f : 0.0f;
                                bf[8] = (cm.type == CT_SKILL) ? 1.0f : 0.0f;
                                bf[9] = (cm.type == CT_POWER) ? 1.0f : 0.0f;
                                bf[12] = static_cast<float>(b); // bundle membership 0 vs 1
                            }
                            if (k == 2) b_src = cseq;      // Uncommon card as src_tok
                            else if (k == 0) b_dst = cseq; // First Common as dst_tok
                        }
                        float* cf = push_cand(b_src, b_dst, CSEM_EVENT_OPT, E2E_ACT_OPT_START + b);
                        if (cf) {
                            cf[4] = static_cast<float>(EVFX_SCROLL_BUNDLE) / 17.0f;
                            cf[5] = static_cast<float>(b);
                        }
                    }
                    break;
                }
                bool any_enabled = false;
                for (int i = 0; i < r.num_event_opts && i < MAX_EVENT_OPTS; ++i) {
                    const EventOptionDef& o = r.event_opts[i];
                    int32_t eid = ENT_OFF_FX + o.effect_kind;
                    const bool is_future_pot = (r.phase == PHASE_EVENT && r.cur_event_id == 54 && i < 3 &&
                        r.future_pot_slot[i] < MAX_POTIONS && r.potions[r.future_pot_slot[i]] != PotionId::NONE);
                    const bool is_colorful_phil = (r.phase == PHASE_EVENT && r.cur_event_id == 62 && o.sub_param == 11);
                    const bool is_orobas_seaglass = (r.phase == PHASE_ANCIENT && r.cur_event_id == 101 &&
                        o.effect_kind == EVFX_GAIN_RELIC && o.relic_cat_idx == kCatIdx_SEA_GLASS &&
                        r.allow_cross_class && r.orobas_sea_glass_char < 6);
                    static constexpr RelicId kCharIconRelic[6] = {
                        RelicId::BURNING_BLOOD, RelicId::RING_OF_THE_SNAKE, RelicId::SONG_BOW,
                        RelicId::BOUND_PHYLACTERY, RelicId::DIVINE_RIGHT, RelicId::CRACKED_CORE
                    };
                    if (is_future_pot) {
                        eid = ent_potion(r.potions[r.future_pot_slot[i]]);
                    } else if (is_colorful_phil) {
                        int ci = std::max<int>(0, std::min<int>(5, static_cast<int>(o.param)));
                        eid = ent_relic(kCharIconRelic[ci]);
                    } else if ((o.effect_kind == EVFX_GAIN_RELIC || o.effect_kind == EVFX_EVENT_COMBAT) && is_valid_relic_cat(o.relic_cat_idx)) {
                        eid = ent_relic(get_catalog_relic_id(o.relic_cat_idx));
                    } else if (o.effect_kind == EVFX_ENCHANT_SELECT && o.enchant_id > 0) {
                        eid = ENT_OFF_ENCHANT + o.enchant_id;
                    } else if (o.card_id != CardId::NONE) {
                        eid = ent_card(o.card_id);
                    }
                    const bool is_museum_rand_curse = (r.phase == PHASE_EVENT && r.cur_event_id == 38 && i == 0 && o.sub_param == 12);
                    int16_t oseq = 0;
                    float* f = push_token(TOK_OFFER, eid, &oseq);
                    if (f) {
                        f[0] = o.enabled ? 1.0f : 0.0f;
                        // ZERO option index!
                        f[2] = static_cast<float>(o.effect_kind) / 16.0f;
                        f[3] = static_cast<float>(o.hp_delta) / 30.0f;
                        f[4] = static_cast<float>(o.max_hp_delta) / 20.0f;
                        f[5] = static_cast<float>(o.gold_delta) / 200.0f;
                        f[6] = (o.curse_id != CardId::NONE || is_museum_rand_curse) ? 1.0f : 0.0f;
                        f[7] = static_cast<float>(o.enchant_id) / 22.0f;
                        f[8] = static_cast<float>(o.enchant_amt) / 10.0f;
                        f[9] = static_cast<float>(o.param) / 5.0f;
                        f[10] = static_cast<float>(o.sub_param) / 5.0f;
                        if (is_future_pot) {
                            f[12] = static_cast<float>(r.future_pot_rar[i]) / 4.0f;
                            f[13] = (r.future_pot_type[i] == CT_ATTACK) ? 1.0f : 0.0f;
                            f[14] = (r.future_pot_type[i] == CT_SKILL) ? 1.0f : 0.0f;
                            f[15] = (r.future_pot_type[i] == CT_POWER) ? 1.0f : 0.0f;
                        } else if (is_colorful_phil) {
                            int ci = std::max<int>(0, std::min<int>(5, static_cast<int>(o.param)));
                            f[16 + ci] = 1.0f;
                        } else if (is_orobas_seaglass) {
                            int ci = static_cast<int>(r.orobas_sea_glass_char);
                            f[16 + ci] = 1.0f;
                        }
                    }
                    // Bind sacrificed relic (RelicTrader / Ranwid), sacrificed potion (Ranwid / StoneOfAllTime),
                    // pre-rolled Orobas SeaGlass character icon, or specific Curse CardId to cand_dst_tok!
                    int16_t dst_seq = 0;
                    if (r.phase == PHASE_EVENT && (r.cur_event_id == 49 || r.cur_event_id == 39) &&
                        i < 3 && is_valid_relic_cat(r.event_give_relic_cat[i])) {
                        float* df = push_token(TOK_OFFER, ent_relic(get_catalog_relic_id(r.event_give_relic_cat[i])), &dst_seq);
                        if (df) {
                            df[0] = 1.0f;
                            df[4] = static_cast<float>(get_catalog_relic_rarity(r.event_give_relic_cat[i])) / 7.0f;
                            df[11] = 1.0f; // Sacrifice / cost token marker
                        }
                    } else if (r.phase == PHASE_EVENT && (r.cur_event_id == 39 || r.cur_event_id == 43) &&
                               o.effect_kind == EVFX_LIFT_POTION &&
                               r.event_give_pot_slot < MAX_POTIONS && r.potions[r.event_give_pot_slot] != PotionId::NONE) {
                        float* df = push_token(TOK_OFFER, ent_potion(r.potions[r.event_give_pot_slot]), &dst_seq);
                        if (df) {
                            df[0] = 1.0f;
                            df[11] = 1.0f; // Sacrificed potion marker
                        }
                    } else if (is_orobas_seaglass) {
                        int ci = static_cast<int>(r.orobas_sea_glass_char);
                        float* df = push_token(TOK_OFFER, ent_relic(kCharIconRelic[ci]), &dst_seq);
                        if (df) {
                            df[0] = 1.0f;
                            df[16 + ci] = 1.0f; // Pre-rolled SeaGlass off-class identity
                        }
                    } else if (o.curse_id != CardId::NONE) {
                        float* df = push_token(TOK_OFFER, ent_card(o.curse_id), &dst_seq);
                        if (df) {
                            df[0] = 1.0f;
                            df[6] = 1.0f;  // Curse cost marker
                            df[11] = 1.0f; // Sacrifice / cost token marker
                        }
                    }
                    if (o.enabled) {
                        any_enabled = true;
                        float* cf = push_cand(oseq, dst_seq, CSEM_EVENT_OPT, E2E_ACT_OPT_START + i);
                        if (cf) {
                            cf[0] = static_cast<float>(o.hp_delta) / 30.0f;
                            cf[1] = static_cast<float>(o.max_hp_delta) / 20.0f;
                            cf[2] = static_cast<float>(o.gold_delta) / 200.0f;
                            cf[3] = (o.curse_id != CardId::NONE || is_museum_rand_curse) ? 1.0f : 0.0f;
                            cf[4] = static_cast<float>(o.effect_kind) / 16.0f;
                            if (is_future_pot) {
                                cf[5] = static_cast<float>(r.future_pot_rar[i]) / 4.0f;
                                cf[6] = (r.future_pot_type[i] == CT_ATTACK) ? 1.0f : 0.0f;
                                cf[7] = (r.future_pot_type[i] == CT_SKILL) ? 1.0f : 0.0f;
                                cf[8] = (r.future_pot_type[i] == CT_POWER) ? 1.0f : 0.0f;
                            } else {
                                cf[5] = static_cast<float>(o.param) / 5.0f;
                                cf[6] = static_cast<float>(o.sub_param) / 5.0f;
                                cf[7] = (dst_seq != 0) ? 1.0f : 0.0f;
                            }
                        }
                    }
                }
                if (!any_enabled) push_cand(0, 0, CSEM_EVENT_OPT, E2E_ACT_OPT_START + 0);
                break;
            }
            case PHASE_REST_SITE: {
                bool has_upg = false;
                for (int i = 0; i < r.deck_count; ++i) if (is_card_upgradable_master(r.deck[i])) { has_upg = true; break; }
                int n_rem = 0;
                for (int i = 0; i < r.deck_count; ++i) if (is_card_removable_master(r.deck[i])) n_rem++;

                if (!(r.rest_used_mask & 1u)) {
                    int32_t heal_amt = static_cast<int32_t>(std::floor(static_cast<double>(r.max_hp) * Sts2MacroConstants::kRestHealFrac));
                    if (r.macro_relic_mask & MRF_REGAL_PILLOW) heal_amt += 15;
                    int32_t actual_heal = std::min<int32_t>(heal_amt, std::max<int32_t>(0, r.max_hp - r.hp));
                    float* cf = push_cand(0, 0, CSEM_REST_HEAL, E2E_ACT_OPT_START + 0);
                    if (cf) { cf[0] = static_cast<float>(actual_heal) / 30.0f; cf[1] = static_cast<float>(r.hp) / static_cast<float>(std::max<int16_t>(1, r.max_hp)); }
                }
                if (!(r.rest_used_mask & 2u) && has_upg) {
                    push_cand(0, 0, CSEM_REST_SMITH, E2E_ACT_OPT_START + 1);
                }
                if (!(r.rest_used_mask & 4u) && (r.combat_relic_hi & RF2_GIRYA) && r.girya_lifts < 3) {
                    float* cf = push_cand(0, 0, CSEM_REST_LIFT, E2E_ACT_OPT_START + 2);
                    if (cf) cf[0] = static_cast<float>(r.girya_lifts) / 3.0f;
                }
                if (!(r.rest_used_mask & 8u) && (r.macro_relic_mask & MRF_SHOVEL)) {
                    push_cand(0, 0, CSEM_REST_DIG, E2E_ACT_OPT_START + 3);
                }
                if (!(r.rest_used_mask & 16u) && (r.macro_relic_mask & MRF_MEAT_CLEAVER) && n_rem >= 2) {
                    push_cand(0, 0, CSEM_REST_COOK, E2E_ACT_OPT_START + 4);
                }
                if (!(r.rest_used_mask & 32u) && (r.combat_relic_hi & RF2_PUMPKIN_CANDLE)) {
                    float* cf = push_cand(0, 0, CSEM_REST_KINDLE, E2E_ACT_OPT_START + 6);
                    if (cf) cf[0] = static_cast<float>(r.pumpkin_candle_left) / 5.0f;
                }
                int n_clone = 0, n_egg = 0;
                for (int i = 0; i < r.deck_count; ++i) {
                    if (r.deck[i].enchant_id == static_cast<uint8_t>(EnchantId::CLONE)) n_clone++;
                    if (r.deck[i].id == CardId::BYRDONIS_EGG) n_egg++;
                }
                if (!(r.rest_used_mask & 64u) && n_clone > 0) {
                    float* cf = push_cand(0, 0, CSEM_REST_CLONE, E2E_ACT_OPT_START + 7);
                    if (cf) cf[0] = static_cast<float>(n_clone) / 4.0f;
                }
                if (!(r.rest_used_mask & 128u) && n_egg > 0) {
                    float* cf = push_cand(0, 0, CSEM_REST_HATCH, ACT_EXT_REST_HATCH);
                    if (cf) cf[0] = 1.0f;
                }
                if (!(r.rest_used_mask & 256u) && r.wuppy_max_hp > 0 && r.wuppy_hp < r.wuppy_max_hp) {
                    int16_t wseq = 0;
                    if (float* wf = push_token(TOK_OFFER, ent_relic(RelicId::WUPPY), &wseq)) {
                        wf[0] = 1.0f;
                        wf[1] = static_cast<float>(r.wuppy_hp) / 60.0f;
                        wf[2] = static_cast<float>(r.wuppy_max_hp) / 60.0f;
                    }
                    float* cf = push_cand(wseq, 0, CSEM_REST_HATCH, ACT_EXT_REST_RESTORE);
                    if (cf) {
                        cf[0] = static_cast<float>(r.wuppy_max_hp - r.wuppy_hp) / 60.0f;
                        cf[1] = 1.0f; // Distinguish Restore Wuppy from Hatch ByrdonisEgg (0.0f)
                    }
                }
                if (r.rest_used_mask != 0) {
                    push_cand(0, 0, CSEM_REST_LEAVE, E2E_ACT_OPT_START + 5);
                }
                break;
            }
            case PHASE_TREASURE:
            case PHASE_RELIC_REWARD: {
                int16_t oseq = 0;
                if (is_valid_relic_cat(r.offered_relic_cat)) {
                    float* f = push_token(TOK_OFFER, ent_relic(get_catalog_relic_id(r.offered_relic_cat)), &oseq);
                    if (f) {
                        f[0] = 1.0f;
                        f[4] = static_cast<float>(get_catalog_relic_rarity(r.offered_relic_cat)) / 7.0f;
                    }
                }
                push_cand(oseq, 0, CSEM_RELIC_TAKE, E2E_ACT_OPT_START + 0);
                push_cand(oseq, 0, CSEM_RELIC_SKIP, E2E_ACT_OPT_START + 1);
                break;
            }
            case PHASE_POTION_REWARD: {
                int16_t oseq = 0;
                if (r.offered_potion != PotionId::NONE) {
                    float* f = push_token(TOK_OFFER, ent_potion(r.offered_potion), &oseq);
                    if (f) {
                        const PotionMeta pm = get_potion_meta(r.offered_potion);
                        f[0] = 1.0f;
                        f[1] = (pm.target == TT_ANY_ENEMY) ? 1.0f : 0.0f;
                        f[2] = pm.usable_in_combat ? 1.0f : 0.0f;
                        f[3] = is_potion_usable_ooc(r.offered_potion, r) ? 1.0f : 0.0f;
                    }
                }
                push_cand(oseq, 0, CSEM_POT_REW_SKIP, E2E_ACT_POT_REW_START + 0);
                int empty_slot = -1;
                for (int i = 0; i < n_pot_slots; ++i) {
                    if (r.potions[i] == PotionId::NONE) { empty_slot = i; break; }
                }
                if (empty_slot >= 0) {
                    const int32_t take_act = (empty_slot < 5) ? (E2E_ACT_POT_REW_START + 1 + empty_slot) : (ACT_EXT_POT_REW_REPLACE_START + empty_slot);
                    push_cand(oseq, 0, CSEM_POT_REW_TAKE, take_act);
                } else {
                    // Belt full: candidate for replacing each distinct held potion (dst_tok = held potion!)
                    for (int i = 0; i < n_pot_slots; ++i) {
                        bool dup_p = false;
                        for (int j = 0; j < i; ++j) if (r.potions[j] == r.potions[i]) { dup_p = true; break; }
                        if (dup_p) continue;
                        const int32_t rep_act = (i < 5) ? (E2E_ACT_POT_REW_START + 1 + i) : (ACT_EXT_POT_REW_REPLACE_START + i);
                        push_cand(oseq, potion_seq_idx[i], CSEM_POT_REW_REPLACE, rep_act);
                    }
                }
                break;
            }
            case PHASE_DECK_SELECT: {
                if (r.deck_sel_purpose == DSEL_ENCHANT && r.deck_sel_enchant_id > 0) {
                    float* ef = push_token(TOK_OFFER, ENT_OFF_ENCHANT + r.deck_sel_enchant_id);
                    if (ef) {
                        ef[0] = 1.0f;
                        ef[7] = static_cast<float>(r.deck_sel_enchant_id) / 22.0f;
                        ef[8] = static_cast<float>(r.deck_sel_enchant_amt) / 10.0f;
                    }
                }
                for (int g = 0; g < r.num_deck_groups && g < MAX_DECK_GROUPS; ++g) {
                    const auto& dg = r.deck_groups[g];
                    const CardMeta cm = get_card_meta(dg.id);
                    const int16_t dmisc = (dg.first_deck_idx < r.deck_count) ? r.deck[dg.first_deck_idx].misc : 0;
                    const CardType eff_ct = (dg.first_deck_idx < r.deck_count) ? get_master_card_type(r.deck[dg.first_deck_idx]) : cm.type;
                    const int32_t ddmg = (dg.id == CardId::MAD_SCIENCE && (dmisc & 0x4000))
                        ? ((eff_ct == CT_ATTACK) ? (dmisc & 0xFF) : 0)
                        : (dg.upgraded ? cm.upg_dmg : cm.base_dmg);
                    const int32_t dblk = (dg.id == CardId::MAD_SCIENCE && (dmisc & 0x4000))
                        ? ((eff_ct == CT_SKILL) ? (dmisc & 0xFF) : 0)
                        : ((dg.upgraded ? cm.upg_blk : cm.base_blk) +
                           ((dg.id == CardId::GENETIC_ALGORITHM) ? std::max<int32_t>(0, static_cast<int32_t>(dmisc)) : 0));
                    int16_t dseq = 0;
                    float* f = push_token(TOK_DECK_SELECT, ent_card(dg.id), &dseq);
                    if (f) {
                        f[0] = 1.0f;
                        // ZERO group index!
                        f[2] = dg.upgraded ? 1.0f : 0.0f;
                        f[3] = std::log1p(static_cast<float>(dg.count));
                        f[4] = static_cast<float>(cm.cost) / 5.0f;
                        f[5] = static_cast<float>(ddmg) / 30.0f;
                        f[6] = static_cast<float>(dblk) / 30.0f;
                        f[7] = static_cast<float>(dg.enchant_id) / 22.0f;
                        f[8] = static_cast<float>(r.deck_sel_purpose) / 6.0f;
                        f[9] = (dg.id == CardId::SHOW_OFF)
                            ? (static_cast<float>(5 + dmisc) / 10.0f)
                            : ((dg.id != CardId::MAD_SCIENCE && dmisc != 0) ? (static_cast<float>(dmisc) / 10.0f) : 0.0f);
                        f[10] = static_cast<float>(r.deck_sel_enchant_id) / 22.0f;
                        f[11] = static_cast<float>(r.deck_sel_enchant_amt) / 10.0f;
                        f[12] = (eff_ct == CT_ATTACK) ? 1.0f : 0.0f;
                        f[13] = (eff_ct == CT_SKILL) ? 1.0f : 0.0f;
                        f[14] = (eff_ct == CT_POWER) ? 1.0f : 0.0f;
                    }
                    float* cf = push_cand(dseq, 0, CSEM_DECK_SELECT, ACT_EXT_DECK_START + g);
                    if (cf) {
                        cf[0] = dg.upgraded ? 1.0f : 0.0f;
                        cf[1] = std::log1p(static_cast<float>(dg.count));
                        cf[2] = static_cast<float>(cm.cost) / 5.0f;
                        cf[3] = static_cast<float>(r.deck_sel_purpose) / 11.0f;
                        cf[4] = static_cast<float>(r.deck_sel_remaining) / 5.0f;
                        cf[5] = (dg.id == CardId::SHOW_OFF) ? (static_cast<float>(5 + dmisc) / 10.0f)
                              : ((dg.id == CardId::THE_SCYTHE) ? (static_cast<float>(dmisc) / 20.0f) : 0.0f);
                    }
                }
                if (r.deck_sel_purpose == DSEL_CLAWS_MAUL || r.deck_sel_purpose == DSEL_REMOVE_OPT) {
                    float* cf = push_cand(0, 0, CSEM_DECK_SELECT_SKIP, ACT_EXT_DECK_SKIP);
                    if (cf) cf[0] = static_cast<float>(r.deck_sel_remaining) / 6.0f;
                }
                if (r.num_deck_groups == 0 && r.deck_sel_purpose != DSEL_CLAWS_MAUL && r.deck_sel_purpose != DSEL_REMOVE_OPT) {
                    push_cand(0, 0, CSEM_DECK_SELECT, ACT_EXT_DECK_START + 0);
                }
                break;
            }
            default:
                push_cand(0, 0, CSEM_END_TURN, 0);
                break;
        }

        // Out-of-Combat Potion Drink & Discard candidates (in PHASE_MAP / PHASE_SHOP / PHASE_REST_SITE!)
        if (phase_allows_ooc_potion(r.phase)) {
            bool has_affordable_shop_pot = false;
            if (r.phase == PHASE_SHOP && !r.in_fake_shop && !(r.combat_relic_hi & RF2_SOZU)) {
                for (int sp = 0; sp < 3; ++sp) {
                    if (!r.shop.potions[sp].sold && r.gold >= r.shop.potions[sp].price) {
                        has_affordable_shop_pot = true; break;
                    }
                }
            }
            for (int sl = 0; sl < n_pot_slots; ++sl) {
                PotionId pid = r.potions[sl];
                if (pid == PotionId::NONE) continue;
                bool dup_p = false;
                for (int j = 0; j < sl; ++j) if (r.potions[j] == pid) { dup_p = true; break; }
                if (dup_p) continue;
                if (is_potion_usable_ooc(pid, r)) {
                    float* cf = push_cand(potion_seq_idx[sl], 0, CSEM_OOC_POTION_DRINK, ACT_EXT_OOC_DRINK_START + sl);
                    if (cf) {
                        cf[0] = (pid == PotionId::BLOOD_POTION) ? (static_cast<float>(std::min<int32_t>(r.max_hp - r.hp, std::max<int32_t>(1, r.max_hp / 5))) / 30.0f) : 0.0f;
                        cf[1] = (pid == PotionId::FRUIT_JUICE) ? 1.0f : 0.0f;
                        cf[2] = (pid == PotionId::ENTROPIC_BREW) ? 1.0f : 0.0f;
                    }
                }
                // Discard potion candidate (allows freeing full belt in Shop/Map/Rest; -0.1 milestone penalty!)
                float* cf = push_cand(potion_seq_idx[sl], 0, CSEM_OOC_POTION_DISCARD, ACT_EXT_OOC_DISCARD_START + sl);
                if (cf) {
                    cf[0] = (r.potions_held >= r.potion_slots) ? 1.0f : 0.0f;
                    cf[1] = has_affordable_shop_pot ? 1.0f : 0.0f;
                    cf[2] = (r.phase == PHASE_SHOP) ? 1.0f : 0.0f;
                }
            }
        }
    }

    // Safety guarantee: at least 1 legal candidate always exists
    if (cand_cursor == 0) {
        push_cand(0, 0, CSEM_END_TURN, 0);
    }

    // -------------------------------------------------------------------------
    // 4. Context Tokens: Boss Preview + 2D Map 2-3 Row Lookahead
    // -------------------------------------------------------------------------

    // 4a. Explicit Current-Act Boss Preview Token(s) (+ Act 3 DoubleBoss 2nd Boss!)
    {
        int n_boss_toks = r.map.has_second_boss ? 2 : 1;
        for (int b = 0; b < n_boss_toks; ++b) {
            MonsterId bmid = get_act_boss_monster_id(r.biome, r.act_boss_idx[b]);
            if (bmid == MonsterId::NONE) continue;
            float* f = push_token(TOK_BOSS_PREVIEW, ent_monster(bmid));
            if (f) {
                f[0] = 1.0f;
                f[1] = static_cast<float>(b); // 0=primary boss, 1=second boss (A10 Act 3 DoubleBoss)
                f[2] = static_cast<float>(rows_left) / 17.0f;
                f[3] = (r.boss_stage == b) ? 1.0f : 0.0f;
                f[4] = static_cast<float>(r.act) / 3.0f;
                f[5] = static_cast<float>(r.ascension) / 10.0f;
            }
        }
    }

    // 4b. 2D Map Lookahead Preview Nodes (2-3 rows in v3; up to 6 rows in PHASE_MAP when map_dag_v32=true!)
    if (!in_combat && r.phase != PHASE_DECK_SELECT && r.map.cur_row < r.map.boss_row()) {
        const int max_bfs = (map_dag_v32 && r.phase == PHASE_MAP) ? 6 : 3;
        uint8_t reach[7] = {};
        reach[0] = static_cast<uint8_t>(1u << mc);
        uint8_t d1_mask = r.map.get_next_col_mask(r.winged_boots_charges > 0);
        reach[1] = d1_mask;
        for (int d = 1; d < max_bfs; ++d) {
            int row_d = r.map.cur_row + d;
            if (row_d >= r.map.boss_row()) break;
            uint8_t next_m = 0;
            uint8_t cur_m = reach[d];
            while (cur_m) {
                int c = __builtin_ctz(cur_m);
                cur_m &= static_cast<uint8_t>(cur_m - 1);
                if (row_d + 1 == r.map.boss_row()) {
                    next_m |= static_cast<uint8_t>(1u << (MAP_WIDTH / 2));
                } else if (row_d < MAX_MAP_ROWS) {
                    next_m |= r.map.child_mask[row_d][c];
                }
            }
            reach[d + 1] = next_m;
        }
        int start_d = (r.phase == PHASE_MAP) ? 2 : 1;
        int end_d   = (r.phase == PHASE_MAP) ? max_bfs : 2;
        for (int d = start_d; d <= end_d; ++d) {
            int row_d = r.map.cur_row + d;
            if (row_d > r.map.boss_row() || row_d >= MAX_MAP_ROWS) break;
            uint8_t m = reach[d];
            for (int c = 0; c < MAP_WIDTH; ++c) {
                if (!(m & (1u << c))) continue;
                uint8_t pt = (row_d == r.map.boss_row()) ? static_cast<uint8_t>(MPT_BOSS) : r.map.point_type[row_d][c];
                float* f = push_token(TOK_MAP_PREVIEW, ENT_OFF_MAP_PT + pt);
                if (f) {
                    f[0]  = 1.0f;
                    f[1]  = static_cast<float>(c - r.map.cur_col) / 6.0f;
                    f[2]  = static_cast<float>(d) / 3.0f;
                    f[3]  = (pt == MPT_MONSTER) ? 1.0f : 0.0f;
                    f[4]  = (pt == MPT_ELITE) ? 1.0f : 0.0f;
                    f[5]  = (pt == MPT_REST_SITE) ? 1.0f : 0.0f;
                    f[6]  = (pt == MPT_SHOP) ? 1.0f : 0.0f;
                    f[7]  = (pt == MPT_UNKNOWN) ? 1.0f : 0.0f;
                    f[8]  = (pt == MPT_TREASURE) ? 1.0f : 0.0f;
                    f[9]  = (pt == MPT_BOSS) ? 1.0f : 0.0f;
                    f[10] = static_cast<float>(r.map.max_elites_ahead[row_d][c]) / 6.0f;
                    f[11] = static_cast<float>(r.map.max_rests_ahead[row_d][c]) / 6.0f;
                    f[12] = static_cast<float>(r.map.max_shops_ahead[row_d][c]) / 3.0f;
                    f[13] = static_cast<float>(r.map.max_unknowns_ahead[row_d][c]) / 10.0f;
                    f[14] = static_cast<float>(r.map.dist_to_rest[row_d][c]) / 10.0f;
                    f[15] = static_cast<float>(r.map.dist_to_shop[row_d][c]) / 10.0f;
                    f[16] = static_cast<float>(r.map.dist_to_elite[row_d][c]) / 10.0f;
                    f[18] = static_cast<float>(__builtin_popcount(r.map.child_mask[row_d][c])) / 4.0f;
                    f[19] = static_cast<float>(c) / 6.0f;
                    f[20] = (r.fur_coat_act == r.act && (r.fur_coat_marked[row_d] & (1u << c))) ? 1.0f : 0.0f;
                    if (map_dag_v32) {
                        f[22] = static_cast<float>(r.map.min_elites_ahead[row_d][c]) / 4.0f;
                        f[23] = static_cast<float>(r.map.min_combats_ahead[row_d][c]) / 10.0f;
                    }
                }
            }
        }
    }

}


} // namespace detail

// ============================================================================
// E2E v3 Native T=48 Observation + Full 304 Power Attachment + Optional Priv
// ============================================================================
inline void encode_obs(
    const RunState& r,
    float* globals,             // float[160]
    float* relic_bits,          // float[208]
    int32_t* act_types,         // int32[41]
    int32_t* act_eids,          // int32[41]
    float* act_feats,           // float[41 * 24]
    int32_t* deck_eids,         // int32[48]
    uint8_t* deck_counts,       // uint8[48 * 3]  ([draw/master, discard, exhaust])
    uint8_t* deck_meta,         // uint8[48 * 2]  ([upgraded, enchant_id])
    int32_t* relic_eids,        // int32[40]
    int16_t* p_pwr_ids,         // int16[20]
    int16_t* p_pwr_amts,        // int16[20]
    uint8_t* e_pwr_tok,         // uint8[6]       (active slot 0..40 of alive enemy m, 255=empty)
    int16_t* e_pwr_ids,         // int16[6 * 20]
    int16_t* e_pwr_amts,        // int16[6 * 20]
    uint8_t* cand_mask,         // uint8[64]
    int16_t* cand_src_tok,      // int16[64]      (DIRECTLY in [0..47] Transformer seq space!)
    int16_t* cand_dst_tok,      // int16[64]      (DIRECTLY in [0..47] Transformer seq space!)
    int16_t* cand_sem_type,     // int16[64]
    float* cand_feats,          // float[64 * 16]
    int32_t* cand_env_act_id,   // int32[64]
    uint8_t* is_macro_out,      // uint8[1]
    // Optional privileged state pointers (pass nullptr during Eval/MCTS for strict No-S/L!)
    float* priv_globals,        // float[32] or nullptr
    int32_t* priv_tok_types,    // int32[16] or nullptr
    int32_t* priv_tok_eids,     // int32[16] or nullptr
    float* priv_tok_feats,      // float[16 * 12] or nullptr
    bool map_dag_v32 = false
) noexcept {
    // 1. Run exact battle-tested v2 encoder into compact stack buffers
    int32_t v2_types[OBS_RAW_MAX_TOKENS];
    int32_t v2_eids[OBS_RAW_MAX_TOKENS];
    float   v2_feats[OBS_RAW_MAX_TOKENS * OBS_TOKEN_F];
    int16_t v2_src[OBS_MAX_CANDS];
    int16_t v2_dst[OBS_MAX_CANDS];

    detail::encode_raw_active_obs(
        r, globals, v2_types, v2_eids, v2_feats, relic_bits,
        cand_mask, v2_src, v2_dst, cand_sem_type, cand_feats,
        cand_env_act_id, is_macro_out, map_dag_v32
    );

    // 1b. E2E v3.1 extended globals[128..159] (32 slots) + EventRelicFlags relic_bits[192..207] (16 bits)
    std::memset(globals + OBS_BASE_GLOBAL_F, 0, sizeof(float) * (OBS_GLOBAL_F - OBS_BASE_GLOBAL_F));
    std::memset(relic_bits + OBS_BASE_RELIC_BITS, 0, sizeof(float) * (OBS_RELIC_BITS - OBS_BASE_RELIC_BITS));
    {
        const uint16_t erf = run_compute_event_relic_mask(r);
        if (erf) {
            uint16_t m = erf;
            while (m) {
                int b = __builtin_ctz(static_cast<unsigned>(m));
                m = static_cast<uint16_t>(m & (m - 1));
                relic_bits[OBS_BASE_RELIC_BITS + b] = 1.0f;
            }
        }
        const bool in_c = (r.phase == PHASE_COMBAT && !r.done);
        const auto& cp = r.combat.player;
        bool has_foul = false;
        const int n_ps = std::min<int>(r.potion_slots, MAX_POTIONS);
        for (int i = 0; i < n_ps; ++i) {
            PotionId pid = in_c ? cp.potions[i] : r.potions[i];
            if (pid == PotionId::FOUL_POTION) { has_foul = true; break; }
        }
        if (in_c) {
            if (cp.powers.get(PowerId::SURROUNDED_POWER) > 0) {
                globals[128] = (cp.facing_enemy == 0) ? 1.0f : -1.0f; // +1=facing Left(Crusher), -1=facing Right(Rocket)
            }
            globals[129] = static_cast<float>(cp.paels_legion_cd) / 2.0f;
            globals[130] = static_cast<float>(cp.pollinous_core_ctr) / 4.0f;
            globals[131] = static_cast<float>(cp.fake_happy_flower_ctr) / 5.0f;
            globals[133] = (cp.relic_flags2 & RRF2_PAELS_EYE_USD) ? 1.0f : 0.0f;
            globals[134] = (cp.relic_flags2 & RRF2_MUSIC_BOX_USD) ? 1.0f : 0.0f;
            globals[135] = (cp.relic_flags2 & RRF2_LAVA_LAMP_BROKEN) ? 1.0f : 0.0f;
            globals[136] = static_cast<float>(r.combat.debt_gold_lost) / 100.0f;
            globals[137] = static_cast<float>(cp.manual_cards_played_turn) / 5.0f;
            globals[159] = (r.combat.choice.mode != CHOICE_NONE)
                ? (static_cast<float>(r.combat.choice.pending_exhaust & 0x7u) / 4.0f)
                : 0.0f;
        } else {
            globals[130] = static_cast<float>(r.pollinous_core_ctr) / 4.0f;
            globals[131] = static_cast<float>(r.fake_happy_flower_ctr) / 5.0f;
            globals[159] = static_cast<float>(r.pending_spec_relic_cnt + r.pending_spec_pot_cnt + r.pending_spec_card_cnt) / 6.0f;
        }
        globals[132] = r.fake_tea_set_ready ? 1.0f : 0.0f;
        globals[138] = r.in_fake_shop ? 1.0f : 0.0f;
        globals[139] = (r.fur_coat_act == r.act) ? 1.0f : 0.0f;
        globals[140] = static_cast<float>(r.sword_of_stone_elites) / 5.0f;
        globals[141] = static_cast<float>(r.pumpkin_candle_left) / 5.0f;
        globals[142] = static_cast<float>(r.bone_tea_left) / 3.0f;
        globals[143] = static_cast<float>(r.ember_tea_left) / 5.0f;
        globals[144] = static_cast<float>(r.tea_discourtesy_left) / 2.0f;
        globals[145] = static_cast<float>(r.paels_wing_sacrifices) / 2.0f;
        globals[146] = static_cast<float>(r.glass_eye_left) / 5.0f;
        globals[147] = static_cast<float>(r.paels_tooth_count) / 5.0f;
        globals[148] = static_cast<float>(r.wongo_ticket_combats_left) / 5.0f;
        globals[149] = static_cast<float>(r.toy_box_wax_count) / 5.0f;
        globals[150] = static_cast<float>(r.toy_box_wax_melted) / 5.0f;
        globals[151] = static_cast<float>(r.toy_box_combats_seen) / 15.0f;
        globals[152] = (r.golden_compass_act == r.act) ? 1.0f : 0.0f;
        globals[153] = static_cast<float>(r.event_page_step) / 4.0f;
        globals[154] = static_cast<float>(r.endless_conveyor_grabs) / 5.0f;
        globals[155] = static_cast<float>(r.event_combat_tag) / 7.0f;
        globals[156] = run_has_card(r, CardId::LANTERN_KEY) ? 1.0f : 0.0f;
        globals[157] = has_foul ? 1.0f : 0.0f;
        globals[158] = (r.combat_relic_hi & RF2_HISTORY_COURSE) ? 1.0f : 0.0f;
    }

    // 2. Compact active entity tokens (excluding TOK_RELIC=4 and TOK_DECK_PILE=5) into [0..40]
    //    and build exact v2_seq [0..95] -> v3_seq [0..47] pointer remapping table!
    std::memset(act_types,  0, sizeof(int32_t) * OBS_MAX_ACTIVE);
    std::memset(act_eids,   0, sizeof(int32_t) * OBS_MAX_ACTIVE);
    std::memset(act_feats,  0, sizeof(float)   * OBS_MAX_ACTIVE * OBS_TOKEN_F);
    std::memset(deck_eids,  0, sizeof(int32_t) * OBS_MAX_DECK_BAG);
    std::memset(deck_counts,0, sizeof(uint8_t) * OBS_MAX_DECK_BAG * 3);
    std::memset(deck_meta,  0, sizeof(uint8_t) * OBS_MAX_DECK_BAG * 2);
    std::memset(relic_eids, 0, sizeof(int32_t) * OBS_MAX_RELIC_BAG);
    std::memset(p_pwr_ids,  0, sizeof(int16_t) * OBS_MAX_POWERS);
    std::memset(p_pwr_amts, 0, sizeof(int16_t) * OBS_MAX_POWERS);
    std::memset(e_pwr_tok,  255, sizeof(uint8_t) * OBS_MAX_ENEMIES);
    std::memset(e_pwr_ids,  0, sizeof(int16_t) * OBS_MAX_ENEMIES * OBS_MAX_POWERS);
    std::memset(e_pwr_amts, 0, sizeof(int16_t) * OBS_MAX_ENEMIES * OBS_MAX_POWERS);

    int16_t seq_remap[OBS_RAW_SEQ_LEN];
    std::memset(seq_remap, 0, sizeof(seq_remap));
    seq_remap[0] = 0;
    seq_remap[1] = 1;

    const bool in_combat = (r.phase == PHASE_COMBAT && !r.done);
    int act_cnt = 0;
    int enemy_cursor = 0;
    int alive_scan = 0;

    auto emit_active_from_v2 = [&](int k) {
        if (act_cnt >= OBS_MAX_ACTIVE) return;
        int32_t tt = v2_types[k];
        act_types[act_cnt] = tt;
        act_eids[act_cnt]  = v2_eids[k];
        std::memcpy(
            act_feats + act_cnt * OBS_TOKEN_F,
            v2_feats  + k * OBS_TOKEN_F,
            sizeof(float) * OBS_TOKEN_F
        );
        seq_remap[OBS_GLOBAL_TOKENS + k] = static_cast<int16_t>(OBS_GLOBAL_TOKENS + OBS_POOLED_SLOTS + act_cnt);

        // Attach ALL Enemy powers directly to this exact Enemy active token (100% permutation-equivariant!)
        if (in_combat && tt == TOK_ENEMY && enemy_cursor < OBS_MAX_ENEMIES) {
            while (alive_scan < r.combat.num_enemies && alive_scan < MAX_ENEMIES && !r.combat.enemies[alive_scan].alive) {
                alive_scan++;
            }
            if (alive_scan < r.combat.num_enemies && alive_scan < MAX_ENEMIES) {
                const EnemyState& e = r.combat.enemies[alive_scan];
                e_pwr_tok[enemy_cursor] = static_cast<uint8_t>(act_cnt);
                int np = std::min<int>(e.powers.count, OBS_MAX_POWERS);
                int16_t* ids_dst = e_pwr_ids + enemy_cursor * OBS_MAX_POWERS;
                int16_t* amt_dst = e_pwr_amts + enemy_cursor * OBS_MAX_POWERS;
                int out_p = 0;
                for (int pi = 0; pi < np && out_p < OBS_MAX_POWERS; ++pi) {
                    uint16_t pid = static_cast<uint16_t>(e.powers.slots[pi].id);
                    if (pid > 0 && pid < NUM_POWERS) {
                        ids_dst[out_p] = static_cast<int16_t>(pid);
                        amt_dst[out_p] = e.powers.slots[pi].amount;
                        out_p++;
                    }
                }
                if (e.impaled_arrows > 0 && out_p < OBS_MAX_POWERS) {
                    ids_dst[out_p] = static_cast<int16_t>(PowerId::AIM_POWER);
                    amt_dst[out_p] = static_cast<int16_t>(e.impaled_arrows);
                }
                alive_scan++;
                enemy_cursor++;
            }
        }
        act_cnt++;
    };

    int total_active = 0;
    for (int k = 0; k < OBS_RAW_MAX_TOKENS; ++k) {
        int32_t tt = v2_types[k];
        if (tt != TOK_PAD && tt != TOK_RELIC && tt != TOK_DECK_PILE) total_active++;
    }

    if (total_active <= OBS_MAX_ACTIVE) {
        // Fast path (>99.9% of states): bit-identical single-pass compaction
        for (int k = 0; k < OBS_RAW_MAX_TOKENS; ++k) {
            int32_t tt = v2_types[k];
            if (tt == TOK_PAD || tt == TOK_RELIC || tt == TOK_DECK_PILE) continue;
            emit_active_from_v2(k);
        }
    } else {
        // Overflow-safe prioritized compaction (e.g. PHASE_DECK_SELECT w/ 36-44 groups or huge Headbutt discard):
        // Guarantee Boss Preview and actionable entity/candidate tokens are NEVER crowded out by non-actionable potions/previews!
        const bool pot_actionable = (in_combat && r.combat.choice.mode == CHOICE_NONE) ||
                                    phase_allows_ooc_potion(r.phase) ||
                                    (r.phase == PHASE_POTION_REWARD);
        for (int k = 0; k < OBS_RAW_MAX_TOKENS && act_cnt < OBS_MAX_ACTIVE; ++k) {
            if (v2_types[k] == TOK_BOSS_PREVIEW) emit_active_from_v2(k);
        }
        for (int k = 0; k < OBS_RAW_MAX_TOKENS && act_cnt < OBS_MAX_ACTIVE; ++k) {
            int32_t tt = v2_types[k];
            if (tt == TOK_PAD || tt == TOK_RELIC || tt == TOK_DECK_PILE || tt == TOK_BOSS_PREVIEW || tt == TOK_MAP_PREVIEW) continue;
            if (tt == TOK_POTION && !pot_actionable) continue;
            emit_active_from_v2(k);
        }
        for (int k = 0; k < OBS_RAW_MAX_TOKENS && act_cnt < OBS_MAX_ACTIVE; ++k) {
            int32_t tt = v2_types[k];
            if (tt == TOK_MAP_PREVIEW || (tt == TOK_POTION && !pot_actionable)) {
                emit_active_from_v2(k);
            }
        }
    }

    // Remap candidate src/dst pointers directly into native [0..47] space!
    // If an active token overflowed OBS_MAX_ACTIVE (seq_remap[s]==0 for s>=OBS_GLOBAL_TOKENS),
    // drop that aliased candidate whenever at least one non-overflowed legal candidate exists.
    int valid_non_overflow_cands = 0;
    for (int c = 0; c < OBS_MAX_CANDS; ++c) {
        if (!cand_mask[c]) continue;
        int s = std::clamp<int>(v2_src[c], 0, OBS_RAW_SEQ_LEN - 1);
        if (s < OBS_GLOBAL_TOKENS || seq_remap[s] != 0) valid_non_overflow_cands++;
    }
    for (int c = 0; c < OBS_MAX_CANDS; ++c) {
        if (!cand_mask[c]) {
            cand_src_tok[c] = 0;
            cand_dst_tok[c] = 0;
        } else {
            int s = std::clamp<int>(v2_src[c], 0, OBS_RAW_SEQ_LEN - 1);
            int d = std::clamp<int>(v2_dst[c], 0, OBS_RAW_SEQ_LEN - 1);
            if (s >= OBS_GLOBAL_TOKENS && seq_remap[s] == 0 && valid_non_overflow_cands > 0) {
                cand_mask[c] = 0;
                cand_src_tok[c] = 0;
                cand_dst_tok[c] = 0;
                continue;
            }
            cand_src_tok[c] = seq_remap[s];
            cand_dst_tok[c] = seq_remap[d];
        }
    }

    // 3. Attach ALL Player Powers (zero truncation, full 304 PowerId vocabulary!)
    if (in_combat) {
        const PowerMap& pm = r.combat.player.powers;
        int np = std::min<int>(pm.count, OBS_MAX_POWERS);
        for (int pi = 0; pi < np; ++pi) {
            uint16_t pid = static_cast<uint16_t>(pm.slots[pi].id);
            if (pid > 0 && pid < NUM_POWERS) {
                p_pwr_ids[pi]  = static_cast<int16_t>(pid);
                if (pm.slots[pi].id == PowerId::SURROUNDED_POWER) {
                    // Signed facing encoding: +1 = facing Left (Crusher), -1 = facing Right (Rocket)
                    p_pwr_amts[pi] = (r.combat.player.facing_enemy == 0) ? 1 : -1;
                } else if (pm.slots[pi].id == PowerId::LULLABY_POWER) {
                    // Signed proc encoding (v0.115.0): +amt = not yet triggered in current melody epoch, -amt = already triggered
                    const uint16_t ep_bit = static_cast<uint16_t>(1u << std::min<uint8_t>(15, r.combat.player.melody_reset_epoch));
                    p_pwr_amts[pi] = (r.combat.player.lullaby_paid_mask & ep_bit) ? static_cast<int16_t>(-pm.slots[pi].amount) : pm.slots[pi].amount;
                } else if (pm.slots[pi].id == PowerId::ITERATION_POWER) {
                    p_pwr_amts[pi] = (r.combat.player.defect_turn_flags & DTF_STATUS_DRAWN_TURN) ? static_cast<int16_t>(-pm.slots[pi].amount) : pm.slots[pi].amount;
                } else {
                    p_pwr_amts[pi] = pm.slots[pi].amount;
                }
            }
        }
    }

    // 4. All Held Relics Bag (canonically sorted -> strictly permutation-invariant, ZERO truncation up to 40!)
    {
        RelicId sorted_rel[MAX_RUN_RELICS];
        int nr = std::min<int>(r.num_relics, MAX_RUN_RELICS);
        for (int i = 0; i < nr; ++i) sorted_rel[i] = r.relic_ids[i];
        std::sort(sorted_rel, sorted_rel + nr, [](RelicId a, RelicId b) {
            return static_cast<uint16_t>(a) < static_cast<uint16_t>(b);
        });
        int out_r = 0;
        for (int i = 0; i < nr && out_r < OBS_MAX_RELIC_BAG; ++i) {
            if (sorted_rel[i] == RelicId::NONE) continue;
            relic_eids[out_r++] = ent_relic(sorted_rel[i]);
        }
    }

    // 5. Full Deck / Draw / Discard / Exhaust Bag (canonically sorted -> strictly permutation-invariant, ZERO truncation!)
    {
        struct PileBagEntry {
            uint32_t key; // (CardId << 9) | (upg << 8) | ench_id
            uint16_t c0;  // draw (combat) or master deck (macro)
            uint16_t c1;  // discard (combat)
            uint16_t c2;  // exhaust (combat)
        };
        PileBagEntry bag[MAX_PILE * 2];
        int nb = 0;
        auto add_card = [&](CardId cid, uint8_t upg, uint8_t eid, int p_idx) {
            if (cid == CardId::NONE) return;
            uint32_t k = (static_cast<uint32_t>(cid) << 9) | (static_cast<uint32_t>(upg & 1u) << 8) | eid;
            for (int j = 0; j < nb; ++j) {
                if (bag[j].key == k) {
                    if (p_idx == 0) bag[j].c0++;
                    else if (p_idx == 1) bag[j].c1++;
                    else bag[j].c2++;
                    return;
                }
            }
            if (nb < MAX_PILE * 2) {
                bag[nb++] = {
                    k,
                    static_cast<uint16_t>(p_idx == 0 ? 1 : 0),
                    static_cast<uint16_t>(p_idx == 1 ? 1 : 0),
                    static_cast<uint16_t>(p_idx == 2 ? 1 : 0)
                };
            }
        };

        if (in_combat) {
            const auto& p = r.combat.player;
            for (int i = 0; i < p.draw.count; ++i) {
                const auto& c = p.draw.cards[i];
                add_card(c.id, (c.flags & CF_UPGRADED) ? 1 : 0, c.enchant_id, 0);
            }
            for (int i = 0; i < p.discard.count; ++i) {
                const auto& c = p.discard.cards[i];
                add_card(c.id, (c.flags & CF_UPGRADED) ? 1 : 0, c.enchant_id, 1);
            }
            for (int i = 0; i < p.exhaust.count; ++i) {
                const auto& c = p.exhaust.cards[i];
                add_card(c.id, (c.flags & CF_UPGRADED) ? 1 : 0, c.enchant_id, 2);
            }
        } else {
            for (int i = 0; i < r.deck_count; ++i) {
                add_card(r.deck[i].id, r.deck[i].upgraded, r.deck[i].enchant_id, 0);
            }
        }

        std::sort(bag, bag + nb, [](const PileBagEntry& a, const PileBagEntry& b) { return a.key < b.key; });
        int emit = std::min(nb, OBS_MAX_DECK_BAG);
        for (int i = 0; i < emit; ++i) {
            CardId cid = static_cast<CardId>(bag[i].key >> 9);
            uint8_t upg = static_cast<uint8_t>((bag[i].key >> 8) & 1u);
            uint8_t eid = static_cast<uint8_t>(bag[i].key & 0xFFu);
            deck_eids[i] = ent_card(cid);
            deck_counts[i * 3 + 0] = static_cast<uint8_t>(std::min<uint16_t>(255, bag[i].c0));
            deck_counts[i * 3 + 1] = static_cast<uint8_t>(std::min<uint16_t>(255, bag[i].c1));
            deck_counts[i * 3 + 2] = static_cast<uint8_t>(std::min<uint16_t>(255, bag[i].c2));
            deck_meta[i * 2 + 0] = upg;
            deck_meta[i * 2 + 1] = eid;
        }
    }

    // 6. Optional Privileged State (strictly skipped if pointers are null!)
    if (priv_globals && priv_tok_types && priv_tok_eids && priv_tok_feats) {
        encode_privileged_state(r, priv_globals, priv_tok_types, priv_tok_eids, priv_tok_feats);
    }
}

} // namespace sts2
