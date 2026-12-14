#pragma once
#include <vector>
#include "sts2/search/lethal_solver.hpp"
#include "sts2/search/turn_frontier.hpp"
#include "sts2/search/mcts_v4_opt.hpp"
#include "sts2/search/blunder_audit.hpp"
#include "sts2/core/thread_pool.hpp"

namespace sts2::search {

inline sts2::FastThreadPool& get_search_v3_pool() {
#ifdef _WIN32
    static sts2::FastThreadPool pool(24);
#else
    static sts2::FastThreadPool pool(32);
#endif
    return pool;
}

// ============================================================================
// Pure Tie-Breaking Micro-Quality Scorer (Strict No-S/L, bounded [0.0, 1.0])
//   Used ONLY when `micro_tiebreak > 0.0f` to break near-ties in Q (within 1e-3).
// ============================================================================
inline void compute_root_micro_scores(
    const RunState& r,
    const uint8_t* mask64,
    const int32_t* env_acts64,
    float* out_scores64) noexcept
{
    std::memset(out_scores64, 0, sizeof(float) * OBS_MAX_CANDS);
    if (r.done || r.phase != PHASE_COMBAT || r.combat.done || r.combat.choice.mode != CHOICE_NONE) return;

    const CombatState& s = r.combat;
    const PlayerState& p = s.player;

    bool has_slow = false;
    bool has_withering = false;
    for (int i = 0; i < s.num_enemies && i < MAX_ENEMIES; ++i) {
        if (!s.enemies[i].alive) continue;
        if (s.enemies[i].powers.get(PowerId::SLOW_POWER) > 0) has_slow = true;
        if (s.enemies[i].powers.get(PowerId::WITHERING_PRESENCE_POWER) > 0) has_withering = true;
    }

    const bool card_cap_warn =
        has_withering ||
        ((p.relic_mask2 & RF2_VELVET_CHOKER) != 0) ||
        (p.powers.get(PowerId::TENDER_POWER) > 0) ||
        (p.powers.get(PowerId::RINGING_POWER) > 0) ||
        (p.powers.get(PowerId::SLOTH_POWER) > 0) ||
        (p.powers.get(PowerId::ENCORE_POWER) > 0);

    bool has_playable_atk = false;
    bool has_playable_nonvuln_atk = false;
    bool has_playable_skl = false;
    bool has_playable_0cost_clean = false;

    for (int h = 0; h < p.hand.count; ++h) {
        if (!can_play_card_untargeted(s, h)) continue;
        const CardInstance& hc = p.hand.cards[h];
        const CardMeta cm = get_card_meta(hc.id);
        const CardType ct = get_effective_card_type(hc, cm);
        if (ct == CT_ATTACK) {
            has_playable_atk = true;
            if (!is_vuln_card(hc.id)) has_playable_nonvuln_atk = true;
        } else if (ct == CT_SKILL) {
            has_playable_skl = true;
        }
        const int8_t eff_cost = get_card_cost_in_combat(s, hc);
        const int16_t eff_scost = get_card_star_cost_in_combat(s, hc, cm);
        if (eff_cost <= 0 && !(cm.meta_flags & CMF_XCOST) &&
            eff_scost <= 0 && !(cm.meta_flags & CMF_XSTAR) &&
            ct != CT_STATUS && ct != CT_CURSE && !is_self_dmg_card(hc.id)) {
            has_playable_0cost_clean = true;
        }
    }

    for (int c = 0; c < OBS_MAX_CANDS; ++c) {
        if (!mask64[c]) continue;
        const int32_t act = env_acts64[c];
        if (act == 0) {
            // EndTurn: penalize slightly on tie when clean 0-cost cards are playable without Slow/card-cap hazard
            out_scores64[c] = (has_playable_0cost_clean && !has_slow && !card_cap_warn) ? 0.0f : 0.25f;
            continue;
        }
        if (act >= 1 && act <= 60) {
            const int h = (act - 1) / 6;
            const int t = (act - 1) % 6;
            if (h < 0 || h >= p.hand.count) continue;
            const CardInstance& hc = p.hand.cards[h];
            const CardMeta cm = get_card_meta(hc.id);
            const CardType ct = get_effective_card_type(hc, cm);

            float sc = 0.35f;
            // 1. Clean 0-cost play preference over EndTurn on tie (exclude Star-spending & X-Star cards!)
            const int8_t eff_cost = get_card_cost_in_combat(s, hc);
            const int16_t eff_scost = get_card_star_cost_in_combat(s, hc, cm);
            if (eff_cost <= 0 && !(cm.meta_flags & CMF_XCOST) &&
                eff_scost <= 0 && !(cm.meta_flags & CMF_XSTAR) &&
                ct != CT_STATUS && ct != CT_CURSE && !is_self_dmg_card(hc.id)) {
                sc += 0.15f;
            }
            // 2. Setup-before-Payoff general ordering rules:
            //    (a) Power before Attacks/Skills (e.g. Juggernaut before Rage/Defend, Inflame before Strike, FeelNoPain before Exhaust)
            if (ct == CT_POWER && (has_playable_atk || has_playable_skl)) {
                sc += 0.30f;
            }
            //    (b) Skill before Attack against Slow enemies (+10% dmg per prior card!)
            if (has_slow && ct == CT_SKILL && has_playable_atk) {
                sc += 0.30f;
            }
            //    (c) Vulnerable applicator before non-Vulnerable Attacks (when target isn't already Vulnerable)
            if (is_vuln_card(hc.id) && has_playable_nonvuln_atk) {
                bool tgt_unvuln = false;
                if (get_combat_card_target(s, hc, cm) == TT_ANY_ENEMY) {
                    if (t >= 0 && t < s.num_enemies && s.enemies[t].alive &&
                        s.enemies[t].powers.get(PowerId::VULNERABLE_POWER) <= 0) {
                        tgt_unvuln = true;
                    }
                } else {
                    for (int ei = 0; ei < s.num_enemies && ei < MAX_ENEMIES; ++ei) {
                        if (s.enemies[ei].alive && s.enemies[ei].powers.get(PowerId::VULNERABLE_POWER) <= 0) {
                            tgt_unvuln = true;
                            break;
                        }
                    }
                }
                if (tgt_unvuln) sc += 0.30f;
            }
            //    (d) Slight preference for higher base damage / block on exact tie
            const bool upg = (hc.flags & CF_UPGRADED) != 0;
            const int32_t bd = upg ? cm.upg_dmg : cm.base_dmg;
            const int32_t bb = upg ? cm.upg_blk : cm.base_blk;
            sc += 0.10f * std::clamp(static_cast<float>(bd + bb) / 30.0f, 0.0f, 1.0f);
            out_scores64[c] = std::clamp(sc, 0.0f, 1.0f);
        } else {
            out_scores64[c] = 0.25f;
        }
    }
}

struct SearchEdgeV3 {
    int32_t env_act = 0;
    uint8_t cand_idx = 0;
    uint8_t is_end_turn = 0;
    uint8_t _pad[2] = {};
    float   prior = 0.0f;
    float   step_reward = 0.0f;
    int32_t child = -1;
    int32_t visits = 0;
    float   value_sum = 0.0f;
    float   hp_sum = 0.0f;       // Secondary predicted post-combat HP sum (aux_hp / realized hp_frac)
};

static constexpr int LOOP_NUM_CONSUMABLE_BUFFS = 18;

struct LoopSigV3 {
    uint64_t piles_hash = 0;
    uint8_t  valid = 0;
    uint8_t  round_num = 0;
    int8_t   energy = 0;
    uint8_t  potions_used = 0;
    uint8_t  exhaust_count = 0;
    uint8_t  juggling_attacks = 0;
    uint8_t  nunchaku_ctr = 0;
    uint8_t  iron_club_ctr = 0;
    uint8_t  alive_enemies = 0;
    uint8_t  manual_cards_played_turn = 0;
    uint8_t  relic_flags2 = 0;
    uint8_t  arrow_slots_avail = 0;
    uint8_t  fool_turn_flags = 0;
    uint8_t  melody_mask = 0;
    uint8_t  orb_slot_count = 0;
    uint8_t  orb_count = 0;
    uint8_t  defect_turn_flags = 0;
    uint8_t  metronome_orbs_channeled = 0;
    uint8_t  first_in_series_plays_turn = 0;
    uint8_t  feral_zero_atks_turn = 0;
    uint8_t  osty_alive = 0;
    uint8_t  osty_attacks_turn = 0;
    uint8_t  necro_turn_flags = 0;
    uint8_t  attacks_started_turn = 0;
    uint8_t  stars = 0;
    uint8_t  regent_turn_flags = 0;
    uint8_t  galactic_dust_ctr = 0;
    uint8_t  void_form_played_turn = 0;
    uint8_t  stars_gained_turn = 0;
    uint8_t  cards_generated_combat = 0;
    uint8_t  orbit_inst_cnt = 0;
    uint8_t  orbit_inst_spent[4] = {};
    uint8_t  monologue_inst_cnt = 0;
    uint8_t  skills_played_turn = 0;
    uint16_t relic_flags = 0;
    uint16_t cards_played_turn = 0;
    int16_t  hp = 0;
    int16_t  block = 0;
    int16_t  player_str = 0;
    int16_t  player_focus = 0;
    int16_t  osty_hp = 0;
    int16_t  osty_max_hp = 0;
    int16_t  wuppy_hp = 0;
    int16_t  borrowed_time_pwr = 0;
    int16_t  consumable_buffs[LOOP_NUM_CONSUMABLE_BUFFS] = {};
    int32_t  sum_enemy_hp = 0;
    int16_t  enemy_hp[MAX_ENEMIES] = {};
    uint8_t  enemy_impaled[MAX_ENEMIES] = {};
    uint8_t  enemy_impaled_hits[MAX_ENEMIES] = {};
    OrbSlot  orbs[MAX_ORBS] = {};
};

struct SearchNodeV3 {
    int32_t  parent = -1;
    int32_t  parent_edge = -1;
    uint8_t  expanded = 0;
    uint8_t  terminal = 0;
    uint8_t  combat_end_leaf = 0; // 1 = combat ended (!done), needs 1 public NN V_win eval then becomes terminal!
    uint8_t  horizon_leaf = 0;    // 1 = cross-turn horizon cap reached (in combat), eval V_win+aux_hp ONCE then cache terminal!
    uint8_t  loop_ff_win = 0;     // 1 = verified productive infinite loop fast-forwarded to combat win!
    float    terminal_val = 0.0f;
    float    terminal_hp = 0.0f;
    float    init_v = 0.0f;
    float    init_hp = 0.0f;
    int32_t  visits = 0;
    float    value_sum = 0.0f;    // Pooled sum of backed-up values across ALL DAG paths through this node!
    float    hp_sum = 0.0f;       // Pooled sum of backed-up secondary aux_hp values across ALL DAG paths!
    int32_t  edge_offset = 0;
    uint8_t  num_edges = 0;
    uint64_t state_hash = 0;
    LoopSigV3 loop_sig{};
    RunState state;
};

inline void extract_consumable_loop_buffs(
    const PowerMap& pm,
    int16_t (&out_buffs)[LOOP_NUM_CONSUMABLE_BUFFS]) noexcept
{
    for (int k = 0; k < LOOP_NUM_CONSUMABLE_BUFFS; ++k) out_buffs[k] = 0;
    for (int i = 0; i < pm.count; ++i) {
        const PowerSlot& ps = pm.slots[i];
        if (ps.amount <= 0) continue;
        switch (ps.id) {
            case PowerId::FREE_ATTACK_POWER:     out_buffs[0]  = ps.amount; break;
            case PowerId::FREE_SKILL_POWER:      out_buffs[1]  = ps.amount; break;
            case PowerId::FREE_POWER_POWER:      out_buffs[2]  = ps.amount; break;
            case PowerId::ONE_TWO_PUNCH_POWER:   out_buffs[3]  = ps.amount; break;
            case PowerId::DUPLICATION_POWER:     out_buffs[4]  = ps.amount; break;
            case PowerId::GIGANTIFICATION_POWER: out_buffs[5]  = ps.amount; break;
            case PowerId::DOUBLE_DAMAGE_POWER:   out_buffs[6]  = ps.amount; break;
            case PowerId::REBOUND_POWER:         out_buffs[7]  = ps.amount; break;
            case PowerId::SETUP_STRIKE_POWER:    out_buffs[8]  = ps.amount; break;
            case PowerId::BURST_POWER:           out_buffs[9]  = ps.amount; break;
            case PowerId::KI_VERSE_POWER:        out_buffs[10] = ps.amount; break;
            case PowerId::VIGOR_POWER:           out_buffs[11] = ps.amount; break;
            case PowerId::QUIETUS_POWER:         out_buffs[12] = ps.amount; break;
            case PowerId::AIM_POWER:             out_buffs[13] = ps.amount; break;
            case PowerId::STRETCH_POWER:         out_buffs[14] = ps.amount; break;
            case PowerId::LETHALITY_POWER:       out_buffs[15] = ps.amount; break;
            case PowerId::VEILPIERCER_POWER:     out_buffs[16] = ps.amount; break;
            case PowerId::SIGNAL_BOOST_POWER:    out_buffs[17] = ps.amount; break;
            default: break;
        }
    }
}

inline LoopSigV3 make_loop_sig(const RunState& r) noexcept {
    LoopSigV3 sig{};
    if (!r.done && r.phase == PHASE_COMBAT && !r.combat.done && r.combat.choice.mode == CHOICE_NONE) {
        const CombatState& cs = r.combat;
        const PlayerState& p = cs.player;
        sig.valid = 1;
        sig.piles_hash = hash_loop_piles(cs);
        sig.round_num = cs.round_num;
        sig.energy = p.energy;
        sig.potions_used = p.potions_used_combat;
        sig.exhaust_count = p.exhaust.count;
        sig.juggling_attacks = p.juggling_attacks;
        sig.nunchaku_ctr = p.nunchaku_ctr;
        sig.iron_club_ctr = p.iron_club_ctr;
        sig.alive_enemies = static_cast<uint8_t>(count_targetable_alive_enemies(cs));
        sig.manual_cards_played_turn = p.manual_cards_played_turn;
        sig.relic_flags2 = p.relic_flags2;
        sig.arrow_slots_avail = p.arrow_slots_avail;
        sig.fool_turn_flags = p.fool_turn_flags;
        const uint16_t ep_bit = static_cast<uint16_t>(1u << std::min<uint8_t>(15, p.melody_reset_epoch));
        sig.melody_mask = static_cast<uint8_t>(
            (p.wah_started_turn > 0 ? 1u : 0u) |
            (p.cho_started_turn > 0 ? 2u : 0u) |
            (p.ki_started_turn > 0 ? 4u : 0u) |
            ((p.lullaby_paid_mask & ep_bit) ? 8u : 0u) |
            ((p.baton_paid_mask & ep_bit) ? 16u : 0u));
        sig.orb_slot_count = p.orb_slot_count;
        sig.orb_count = p.orb_count;
        sig.defect_turn_flags = p.defect_turn_flags;
        sig.metronome_orbs_channeled = p.metronome_orbs_channeled;
        sig.first_in_series_plays_turn = p.first_in_series_plays_turn;
        sig.feral_zero_atks_turn = p.feral_zero_atks_turn;
        for (int oi = 0; oi < MAX_ORBS; ++oi) {
            sig.orbs[oi] = (oi < p.orb_count) ? p.orbs[oi] : OrbSlot{};
        }
        sig.osty_alive = p.osty_alive;
        sig.osty_attacks_turn = p.osty_attacks_turn;
        sig.necro_turn_flags = p.necro_turn_flags;
        sig.attacks_started_turn = p.attacks_started_turn;
        sig.osty_hp = p.osty_hp;
        sig.osty_max_hp = p.osty_max_hp;
        sig.wuppy_hp = p.wuppy_hp;
        sig.borrowed_time_pwr = p.powers.get(PowerId::BORROWED_TIME_POWER);
        sig.stars = p.stars;
        sig.regent_turn_flags = p.regent_turn_flags;
        sig.galactic_dust_ctr = p.galactic_dust_ctr;
        sig.void_form_played_turn = p.void_form_played_turn;
        sig.stars_gained_turn = p.stars_gained_turn;
        sig.cards_generated_combat = p.cards_generated_combat;
        sig.orbit_inst_cnt = p.orbit_inst_cnt;
        for (int oi = 0; oi < 4; ++oi) sig.orbit_inst_spent[oi] = p.orbit_inst_spent[oi];
        sig.monologue_inst_cnt = p.monologue_inst_cnt;
        sig.skills_played_turn = p.skills_played_turn;
        sig.relic_flags = p.relic_flags;
        sig.cards_played_turn = p.cards_played_turn;
        sig.hp = p.hp;
        sig.block = p.block;
        sig.player_str = p.powers.get(PowerId::STRENGTH_POWER);
        sig.player_focus = p.powers.get(PowerId::FOCUS_POWER);
        extract_consumable_loop_buffs(p.powers, sig.consumable_buffs);
        sig.sum_enemy_hp = sum_alive_enemy_hp(cs);
        for (int i = 0; i < MAX_ENEMIES; ++i) {
            const bool alive_t = (i < cs.num_enemies && cs.enemies[i].alive && !(cs.enemies[i].flags & EF_REVIVING));
            sig.enemy_hp[i] = alive_t ? cs.enemies[i].hp : 0;
            sig.enemy_impaled[i] = alive_t ? cs.enemies[i].impaled_arrows : 0;
            sig.enemy_impaled_hits[i] = alive_t ? cs.enemies[i].impaled_hit_ctr : 0;
        }
    }
    return sig;
}

inline bool is_verified_productive_loop(
    const LoopSigV3& prev,
    const LoopSigV3& cur,
    const CombatState& cur_cbt) noexcept
{
    if (!prev.valid || !cur.valid) return false;
    if (prev.round_num != cur.round_num) return false;
    if (cur.cards_played_turn <= prev.cards_played_turn) return false; // Must play >= 1 card (never potion-only!)
    if (cur.potions_used != prev.potions_used) return false;           // Never triggered by potion consumption!
    if (cur.exhaust_count != prev.exhaust_count) return false;         // No net exhaust
    if (cur.relic_flags != prev.relic_flags || cur.relic_flags2 != prev.relic_flags2) return false; // No 1-time relic triggers!
    if (cur.arrow_slots_avail != prev.arrow_slots_avail) return false; // Consumed OR dislodged finite arrows!
    for (int i = 0; i < MAX_ENEMIES; ++i) {
        if (cur.enemy_impaled[i] != prev.enemy_impaled[i] ||
            cur.enemy_impaled_hits[i] != prev.enemy_impaled_hits[i]) return false; // Exact per-enemy impaled countdown match!
    }
    if (cur.fool_turn_flags != prev.fool_turn_flags) return false;     // No 1-time Lullaby/Yah/ConductorsBaton triggers
    if (cur.melody_mask != prev.melody_mask) return false;             // No 1-time first-Wah/Cho/Ki triggers
    if (cur.orb_slot_count < prev.orb_slot_count) return false;
    if (cur.orb_count != prev.orb_count) return false;                 // Evoked or shifted orb queue
    for (int oi = 0; oi < cur.orb_count && oi < MAX_ORBS; ++oi) {
        if (cur.orbs[oi].type != prev.orbs[oi].type ||
            cur.orbs[oi].charge < prev.orbs[oi].charge) return false;  // Orb type changed or Glass/Dark charge degraded
    }
    if (cur.defect_turn_flags != prev.defect_turn_flags) return false; // No 1-time EmotionChip/Iteration transitions
    if ((cur_cbt.player.defect_relic_mask & DRF_METRONOME) && prev.metronome_orbs_channeled < 7 && cur.metronome_orbs_channeled >= 7) return false;
    if (cur.first_in_series_plays_turn != prev.first_in_series_plays_turn &&
        cur_cbt.player.powers.get(PowerId::ECHO_FORM_POWER) > 0 &&
        prev.first_in_series_plays_turn < cur_cbt.player.powers.get(PowerId::ECHO_FORM_POWER)) return false;
    if (cur.feral_zero_atks_turn != prev.feral_zero_atks_turn &&
        cur_cbt.player.powers.get(PowerId::FERAL_POWER) > 0 &&
        prev.feral_zero_atks_turn < cur_cbt.player.powers.get(PowerId::FERAL_POWER)) return false;
    // FTL draws only when cards_played_before < 3 (4 upgraded): reject false loop certification before threshold!
    if (prev.cards_played_turn < 4) {
        const auto& pl = cur_cbt.player;
        for (int i = 0; i < pl.hand.count; ++i) if (pl.hand.cards[i].id == CardId::FTL) return false;
        for (int i = 0; i < pl.draw.count; ++i) if (pl.draw.cards[i].id == CardId::FTL) return false;
        for (int i = 0; i < pl.discard.count; ++i) if (pl.discard.cards[i].id == CardId::FTL) return false;
    }
    if (cur.player_focus < prev.player_focus) return false;
    if (cur.osty_alive != prev.osty_alive || cur.osty_hp < prev.osty_hp || cur.osty_max_hp < prev.osty_max_hp) return false;
    if (cur.wuppy_hp < prev.wuppy_hp) return false;
    if (cur.osty_attacks_turn < prev.osty_attacks_turn) return false;
    if (cur.borrowed_time_pwr > prev.borrowed_time_pwr) return false; // Escalating BorrowedTime cost breaks loop!
    if (cur.necro_turn_flags != prev.necro_turn_flags) return false;   // No 1-time Doom/Osty turn flag transition
    if (prev.attacks_started_turn == 0 && cur.attacks_started_turn > 0 && cur_cbt.player.powers.get(PowerId::LETHALITY_POWER) > 0) return false;
    if (cur.juggling_attacks != prev.juggling_attacks && cur_cbt.player.powers.get(PowerId::JUGGLING_POWER) > 0) return false;
    if (cur.piles_hash != prev.piles_hash) return false;
    if (cur.energy < prev.energy || cur.stars < prev.stars || cur.hp < prev.hp || cur.block < prev.block) return false;
    if (cur.regent_turn_flags != prev.regent_turn_flags) return false;
    if (cur.stars_gained_turn < prev.stars_gained_turn || cur.cards_generated_combat < prev.cards_generated_combat) return false;
    if (cur.orbit_inst_cnt != prev.orbit_inst_cnt || cur.monologue_inst_cnt != prev.monologue_inst_cnt) return false;
    for (int oi = 0; oi < cur.orbit_inst_cnt && oi < 4; ++oi) {
        if (cur.orbit_inst_spent[oi] < prev.orbit_inst_spent[oi]) return false; // Blocks periodic 4-energy Orbit refund!
    }
    if ((cur_cbt.player.regent_relic_mask & RGF_GALACTIC_DUST) && cur.galactic_dust_ctr < prev.galactic_dust_ctr) return false;
    if (cur_cbt.player.powers.get(PowerId::VOID_FORM_POWER) > 0 && cur.void_form_played_turn != prev.void_form_played_turn) return false;
    // Periodic mod-3 Skill guard (MakeItSo / LetterOpener): disallow cycles that cross a multiple-of-3 boundary without period 3!
    if ((cur.skills_played_turn / 3) != (prev.skills_played_turn / 3) &&
        ((cur.skills_played_turn - prev.skills_played_turn) % 3) != 0) return false;
    if (cur.player_str < prev.player_str) return false;
    for (int k = 0; k < LOOP_NUM_CONSUMABLE_BUFFS; ++k) {
        if (cur.consumable_buffs[k] < prev.consumable_buffs[k]) return false; // Never consumed ANY 1-shot buff!
    }
    if (cur.sum_enemy_hp >= prev.sum_enemy_hp) return false;           // Must deal strictly positive enemy HP damage!
    if (cur.alive_enemies != prev.alive_enemies) return false;         // Killing an enemy mid-cycle breaks conditional target loops!
    // In multi-enemy fights, require EVERY alive enemy to lose HP in the cycle so a single-target
    // conditional loop (e.g. Dropkick on 1 Vulnerable enemy) is never falsely fast-forwarded to full combat win!
    if (cur.alive_enemies > 1) {
        for (int i = 0; i < cur_cbt.num_enemies && i < MAX_ENEMIES; ++i) {
            if (cur_cbt.enemies[i].alive && !(cur_cbt.enemies[i].flags & EF_REVIVING)) {
                if (cur.enemy_hp[i] >= prev.enemy_hp[i]) return false;
            }
        }
    }

    // Reject periodic / once-per-turn / on-kill one-time energy/draw triggers that don't repeat every loop iteration
    const PlayerState& p = cur_cbt.player;
    if ((p.relic_mask2 & RF2_BRILLIANT_SCARF) && prev.manual_cards_played_turn <= 5 && cur.manual_cards_played_turn > 5) return false;
    if ((p.relic_mask & RF_NUNCHAKU) && cur.nunchaku_ctr < prev.nunchaku_ctr) return false;
    if ((p.relic_mask2 & RF2_IRON_CLUB) && cur.iron_club_ctr < prev.iron_club_ctr) return false;
    if ((p.relic_mask & RF_GREMLIN_HORN) && cur.alive_enemies < prev.alive_enemies) return false;
    if (p.powers.get(PowerId::AUTOMATION_POWER) > 0) return false;
    return true;
}

// Fast-forward a verified productive infinite loop to exact post-combat win state (identical scale to real combat win!)
inline float fast_forward_loop_combat_win(RunState& r, float w_mile, float w_hp) noexcept {
    const uint8_t prev_act = r.act;
    const uint8_t prev_floor = r.floor;
    const uint8_t prev_boss_stage = r.boss_stage;
    const uint8_t prev_phase = r.phase;

    for (int i = 0; i < r.combat.num_enemies && i < MAX_ENEMIES; ++i) {
        r.combat.enemies[i].alive = 0;
        r.combat.enemies[i].hp = 0;
        r.combat.enemies[i].flags &= static_cast<uint8_t>(~(EF_REVIVING | EF_ABOUT_TO_BLOW));
    }
    check_combat_end(r.combat);

    if (r.is_combat_practice == 2 && r.combat.won) {
        sync_combat_to_run_counters(r);
        r.boss_stage = 1;
        r.map.cur_row = static_cast<int8_t>(r.map.second_boss_row());
        r.map.cur_col = MAP_WIDTH / 2;
        r.floor++;
        r.is_combat_practice = 1;
        int enc2 = pick_act_encounter(r, 2);
        start_run_combat(r, enc2, 2);
    } else {
        settle_finished_combat(r);
    }

    float rew_win = 0.0f;
    float rew_mile = 0.0f;
    if (!r.is_combat_practice) {
        if (r.done && r.won) {
            rew_win = 1.0f;
            rew_mile += 4.0f;
        }
        if (r.floor > prev_floor) rew_mile += 0.02f * static_cast<float>(r.floor - prev_floor);
        if (prev_act == 1 && r.act == 2) rew_mile += 0.10f;
        if (prev_act == 2 && r.act == 3) rew_mile += 0.50f;
        if (prev_act == 3 && r.act == 3 && prev_boss_stage == 0 && r.boss_stage == 1 && prev_phase == PHASE_COMBAT) {
            rew_mile += 1.50f;
        }
    }
    float sr = rew_win + w_mile * rew_mile;
    if (r.done && r.won && w_hp != 0.0f) {
        sr += w_hp * state_hp_frac(r);
    }
    return sr;
}

struct WorldTreeV3 {
    static constexpr int MAX_SEARCH_PATH = 96;

    std::vector<SearchNodeV3> nodes;
    std::vector<SearchEdgeV3> edges;
    int32_t pending_leaf = -1;
    float   q_min = 1e30f;
    float   q_max = -1e30f;

    // Explicit current simulation path for 100% cycle-safe DAG backprop!
    int32_t path_nodes[MAX_SEARCH_PATH] = {};
    int32_t path_edges[MAX_SEARCH_PATH] = {};
    int32_t path_len = 0;

    // Cache-hot O(1)-reset within-world open-addressing Zobrist TT
    std::vector<uint64_t> tt_keys;
    std::vector<int32_t>  tt_vals;
    std::vector<uint32_t> tt_gen;
    uint32_t cur_gen = 1;
    uint32_t tt_mask = 0;

    // Per-tree telemetry (zero thread contention!)
    uint64_t tt_lookups = 0;
    uint64_t tt_hits = 0;
    uint64_t loop_ff_hits = 0;

    // Strict No-S/L Same-Turn Subtree Reuse metadata
    uint8_t  reuse_valid = 0;
    uint8_t  reuse_act   = 0;
    uint8_t  reuse_floor = 0;
    uint8_t  reuse_round = 0;
    uint8_t  reuse_turn  = 0;
    uint8_t  reuse_hit_last = 0;
    int32_t  reuse_vis_last = 0;

    inline int32_t root_edge_visits() const noexcept {
        if (nodes.empty() || !nodes[0].expanded) return 0;
        const SearchNodeV3& root = nodes[0];
        int32_t s = 0;
        for (int k = 0; k < root.num_edges; ++k) s += edges[root.edge_offset + k].visits;
        return s;
    }

    // Re-root this world's DAG at an already-expanded deterministic child node!
    // Strict No-S/L invariant: caller MUST verify `real_r` matches `child.state` on public hash & draw.count!
    // Returns reused root visits (> 0 on success, 0 on bailout -> build fresh).
    int32_t reroot_subtree_v4(
        int32_t child_idx,
        const RunState& real_r,
        const uint8_t* mask64,
        const int32_t* env_acts64,
        const RootParetoMaskV4* root_pm,
        bool use_tt) noexcept
    {
        if (child_idx <= 0 || child_idx >= static_cast<int32_t>(nodes.size())) return 0;
        const SearchNodeV3& prev_root = nodes[0];
        const SearchNodeV3& ch = nodes[child_idx];
        if (!ch.expanded || ch.terminal || ch.combat_end_leaf || ch.visits <= 0 || ch.num_edges == 0) return 0;
        if (real_r.done || real_r.phase != PHASE_COMBAT || real_r.combat.done || real_r.combat.choice.mode != CHOICE_NONE) return 0;
        if (ch.state.done || ch.state.phase != PHASE_COMBAT || ch.state.combat.done || ch.state.combat.choice.mode != CHOICE_NONE) return 0;
        if (ch.state.act != real_r.act || ch.state.floor != real_r.floor ||
            ch.state.combat.round_num != real_r.combat.round_num ||
            ch.state.combat.player.turn_num != real_r.combat.player.turn_num) return 0;
        // Strict No-S/L deterministic transition guard: zero cards drawn & zero RNG consumed on root->child!
        if (ch.state.combat.player.cards_played_turn != real_r.combat.player.cards_played_turn) return 0;
        if (ch.state.combat.player.cards_drawn_combat != real_r.combat.player.cards_drawn_combat) return 0;
        if (ch.state.combat.player.cards_drawn_combat != prev_root.state.combat.player.cards_drawn_combat) return 0;
        if (ch.state.combat.target_rng.counter != prev_root.state.combat.target_rng.counter ||
            ch.state.combat.combat_rng.counter != prev_root.state.combat.combat_rng.counter) return 0;
        if (ch.state.combat.player.draw.count != real_r.combat.player.draw.count) return 0;
        if (tf_public_combat_hash(ch.state.combat) != tf_public_combat_hash(real_r.combat)) return 0;

        const int32_t old_n = static_cast<int32_t>(nodes.size());
        thread_local std::vector<int32_t> old_to_new;
        thread_local std::vector<int32_t> bfs_q;
        thread_local std::vector<SearchNodeV3> new_nodes;
        thread_local std::vector<SearchEdgeV3> new_edges;
        old_to_new.assign(static_cast<size_t>(old_n), -1);
        bfs_q.clear();
        new_nodes.clear();
        new_edges.clear();

        old_to_new[child_idx] = 0;
        bfs_q.push_back(child_idx);

        // First validate & remap root edges against current legal `mask64/env_acts64` (and optional `root_pm`!)
        int32_t mapped_root_cands[OBS_MAX_CANDS];
        int n_valid_root_edges = 0;
        for (int k = 0; k < ch.num_edges; ++k) {
            const SearchEdgeV3& oe = edges[ch.edge_offset + k];
            int mc = tf_find_cand(mask64, env_acts64, oe.env_act);
            if (mc < 0) {
                // Canonical hand card slot might have shifted? Try matching canonical card if card play
                if (oe.env_act >= 1 && oe.env_act <= 60) {
                    const int oh = (oe.env_act - 1) / 6;
                    const int ot = (oe.env_act - 1) % 6;
                    if (oh >= 0 && oh < ch.state.combat.player.hand.count) {
                        const CardInstance& oc = ch.state.combat.player.hand.cards[oh];
                        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                            if (!mask64[c]) continue;
                            const int32_t ea = env_acts64[c];
                            if (ea >= 1 && ea <= 60 && ((ea - 1) % 6) == ot) {
                                const int nh = (ea - 1) / 6;
                                if (nh >= 0 && nh < real_r.combat.player.hand.count &&
                                    card_canonical_eq(oc, real_r.combat.player.hand.cards[nh])) {
                                    mc = c;
                                    break;
                                }
                            }
                        }
                    }
                }
            }
            if (mc >= 0 && root_pm && root_pm->pruned_cnt > 0 && !root_pm->keep[mc]) {
                mc = -1; // Pruned by root Pareto mask!
            }
            mapped_root_cands[k] = mc;
            if (mc >= 0) n_valid_root_edges++;
        }
        if (n_valid_root_edges <= 0) return 0;

        // Collect all reachable nodes via BFS from child_idx
        for (size_t qi = 0; qi < bfs_q.size(); ++qi) {
            const int32_t oi = bfs_q[qi];
            const SearchNodeV3& on = nodes[oi];
            for (int k = 0; k < on.num_edges; ++k) {
                if (oi == child_idx && mapped_root_cands[k] < 0) continue;
                const int32_t oc = edges[on.edge_offset + k].child;
                if (oc >= 0 && oc < old_n && old_to_new[oc] < 0) {
                    old_to_new[oc] = static_cast<int32_t>(bfs_q.size());
                    bfs_q.push_back(oc);
                }
            }
        }

        new_nodes.reserve(bfs_q.size() + 16);
        new_edges.reserve(bfs_q.size() * 8 + 32);

        q_min = 1e30f;
        q_max = -1e30f;

        for (size_t ni = 0; ni < bfs_q.size(); ++ni) {
            const int32_t oi = bfs_q[ni];
            SearchNodeV3 nn = nodes[oi];
            nn.parent = (ni == 0) ? -1 : -1;
            nn.parent_edge = -1;
            nn.edge_offset = static_cast<int32_t>(new_edges.size());
            uint8_t kept_e = 0;

            // Collect prior transfer mass for root if pruned
            float extra_p[OBS_MAX_CANDS] = {};
            if (ni == 0 && root_pm && root_pm->pruned_cnt > 0) {
                for (int k = 0; k < nodes[oi].num_edges; ++k) {
                    if (mapped_root_cands[k] < 0) {
                        const int raw_c = tf_find_cand(mask64, env_acts64, edges[nodes[oi].edge_offset + k].env_act);
                        if (raw_c >= 0 && root_pm->dom_target[raw_c] >= 0) {
                            extra_p[root_pm->dom_target[raw_c]] += edges[nodes[oi].edge_offset + k].prior;
                        }
                    }
                }
            }

            for (int k = 0; k < nodes[oi].num_edges; ++k) {
                if (ni == 0 && mapped_root_cands[k] < 0) continue;
                SearchEdgeV3 ne = edges[nodes[oi].edge_offset + k];
                if (ni == 0) {
                    const int mc = mapped_root_cands[k];
                    ne.cand_idx = static_cast<uint8_t>(mc);
                    ne.env_act = env_acts64[mc];
                    ne.prior += extra_p[mc];
                }
                if (ne.child >= 0 && ne.child < old_n) {
                    ne.child = old_to_new[ne.child];
                } else {
                    ne.child = -1;
                }
                if (ne.visits > 0) {
                    update_q_bounds(ne.value_sum / static_cast<float>(ne.visits));
                }
                new_edges.push_back(ne);
                kept_e++;
            }
            nn.num_edges = kept_e;
            new_nodes.push_back(nn);
        }

        // Normalize root priors if any were pruned (v11.12: never inflate combat-potion priors!)
        if (new_nodes[0].num_edges > 0) {
            float p_nonpot = 0.0f, p_pot = 0.0f;
            int n_nonpot = 0;
            for (int k = 0; k < new_nodes[0].num_edges; ++k) {
                const auto& ne = new_edges[new_nodes[0].edge_offset + k];
                if (is_combat_potion_action_v4(ne.env_act)) p_pot += ne.prior;
                else { p_nonpot += ne.prior; n_nonpot++; }
            }
            if (n_nonpot > 0 && p_nonpot > 1e-6f && p_pot < 0.999f) {
                const float scale = std::max<float>(0.0f, 1.0f - p_pot) / p_nonpot;
                for (int k = 0; k < new_nodes[0].num_edges; ++k) {
                    auto& ne = new_edges[new_nodes[0].edge_offset + k];
                    if (!is_combat_potion_action_v4(ne.env_act)) ne.prior *= scale;
                }
            } else if (p_nonpot + p_pot > 1e-6f) {
                const float invp = 1.0f / (p_nonpot + p_pot);
                for (int k = 0; k < new_nodes[0].num_edges; ++k) new_edges[new_nodes[0].edge_offset + k].prior *= invp;
            }
        }

        nodes.swap(new_nodes);
        edges.swap(new_edges);
        pending_leaf = -1;
        path_len = 0;
        path_nodes[0] = 0;
        tt_lookups = 0;
        tt_hits = 0;
        loop_ff_hits = 0;
        if (use_tt) {
            tt_clear();
            for (int32_t i = 0; i < static_cast<int32_t>(nodes.size()); ++i) {
                if (nodes[i].state_hash != 0 && !nodes[i].terminal && !nodes[i].combat_end_leaf && !nodes[i].loop_ff_win) {
                    tt_insert(nodes[i].state_hash, i);
                }
            }
        }
        return nodes[0].visits;
    }

    void ensure_capacity(int max_nodes) {
        if (static_cast<int>(nodes.capacity()) < max_nodes) {
            nodes.reserve(static_cast<size_t>(max_nodes));
        }
        if (static_cast<int>(edges.capacity()) < max_nodes * 16) {
            edges.reserve(static_cast<size_t>(max_nodes) * 16);
        }
        uint32_t want_cap = 256;
        while (want_cap < static_cast<uint32_t>(max_nodes * 4)) want_cap <<= 1;
        if (tt_keys.size() < want_cap) {
            tt_keys.assign(want_cap, 0);
            tt_vals.assign(want_cap, -1);
            tt_gen.assign(want_cap, 0);
            tt_mask = want_cap - 1;
            cur_gen = 1;
        }
    }

    inline void tt_clear() noexcept {
        cur_gen++;
        if (cur_gen == 0) {
            std::fill(tt_gen.begin(), tt_gen.end(), 0);
            cur_gen = 1;
        }
    }

    inline bool tt_secondary_match(const RunState& a, const RunState& b) const noexcept {
        if (a.phase != b.phase || a.done != b.done || a.won != b.won) return false;
        if (a.phase != PHASE_COMBAT) return false;
        const CombatState& ca = a.combat;
        const CombatState& cb = b.combat;
        if (ca.round_num != cb.round_num || ca.choice.mode != cb.choice.mode) return false;
        const PlayerState& pa = ca.player;
        const PlayerState& pb = cb.player;
        return pa.cards_played_turn == pb.cards_played_turn &&
               pa.potions_used_combat == pb.potions_used_combat &&
               pa.hp == pb.hp && pa.max_hp == pb.max_hp &&
               pa.block == pb.block && pa.energy == pb.energy && pa.stars == pb.stars &&
               pa.orb_count == pb.orb_count && pa.orb_slot_count == pb.orb_slot_count &&
               pa.hand.count == pb.hand.count &&
               pa.draw.count == pb.draw.count &&
               pa.discard.count == pb.discard.count &&
               pa.exhaust.count == pb.exhaust.count &&
               sum_alive_enemy_hp(ca) == sum_alive_enemy_hp(cb);
    }

    inline int32_t tt_find(uint64_t key, const RunState& st) const noexcept {
        if (tt_mask == 0) return -1;
        uint32_t idx = static_cast<uint32_t>(key) & tt_mask;
        for (uint32_t p = 0; p < 32; ++p) {
            uint32_t sl = (idx + p) & tt_mask;
            if (tt_gen[sl] != cur_gen) return -1;
            if (tt_keys[sl] == key) {
                int32_t ni = tt_vals[sl];
                if (ni >= 0 && ni < static_cast<int32_t>(nodes.size()) && tt_secondary_match(nodes[ni].state, st)) {
                    return ni;
                }
            }
        }
        return -1;
    }

    inline void tt_insert(uint64_t key, int32_t node_idx) noexcept {
        if (tt_mask == 0) return;
        uint32_t idx = static_cast<uint32_t>(key) & tt_mask;
        for (uint32_t p = 0; p < 32; ++p) {
            uint32_t sl = (idx + p) & tt_mask;
            if (tt_gen[sl] != cur_gen) {
                tt_gen[sl] = cur_gen;
                tt_keys[sl] = key;
                tt_vals[sl] = node_idx;
                return;
            }
            if (tt_keys[sl] == key) return; // keep first canonical node
        }
    }

    inline bool is_node_on_path(int32_t node_idx) const noexcept {
        for (int i = 0; i <= path_len; ++i) {
            if (path_nodes[i] == node_idx) return true;
        }
        return false;
    }

    inline void update_q_bounds(float q) noexcept {
        if (q < q_min) q_min = q;
        if (q > q_max) q_max = q;
    }

    // Cycle-safe DAG backprop strictly along recorded `path_nodes[0..path_len]` & `path_edges[0..path_len-1]`!
    // When `use_tt == 0`, this is bit-identical to parent-pointer tree backprop.
    inline void backprop_path(float leaf_val, float gamma_turn, bool use_tt, float leaf_hp = 0.0f) noexcept {
        float v = leaf_val;
        float hp = leaf_hp;
        for (int d = path_len; d >= 0; --d) {
            const int32_t ni = path_nodes[d];
            SearchNodeV3& nd = nodes[ni];
            nd.visits++;
            nd.value_sum += v;
            nd.hp_sum += hp;
            if (d > 0) {
                SearchEdgeV3& e = edges[path_edges[d - 1]];
                const float g = e.is_end_turn ? gamma_turn : 1.0f;
                const float g_hp = e.is_end_turn ? 0.999f : 1.0f;
                v = e.step_reward + g * v;
                hp = g_hp * hp;
                e.visits++;
                e.value_sum += v;
                e.hp_sum += hp;
                if (use_tt && e.child >= 0 && nodes[e.child].visits > 0) {
                    const float q_pool = e.step_reward + g * (nodes[e.child].value_sum / static_cast<float>(nodes[e.child].visits));
                    update_q_bounds(q_pool);
                } else {
                    update_q_bounds(e.value_sum / static_cast<float>(e.visits));
                }
            }
        }
    }
};

struct SearchConfigV3 {
    int32_t n_worlds = 4;
    int32_t max_sims_per_world = 8;
    float   c_puct = 1.0f;
    float   fpu_reduction = 0.03f;
    float   fpu_root_reduction = 0.0f;
    float   q_scale_floor = 0.05f;
    int32_t use_q_norm = 1;       // 1 = adaptive MuZero Q-scale max(q_scale_floor, q_max - q_min)
    float   prior_temp = 1.0f;    // Softmax temperature on NN policy priors inside tree
    float   w_mile = 0.0f;        // Weight of V_mile / rew_mile (0.0 = zero shaping)
    float   w_hp = 0.0f;          // Weight of aux_hp / realized hp_frac on combat win (0.0 = zero shaping)
    float   gamma_turn = 0.9995f; // Tiny per-turn discount (1.0 within turn) to prefer faster lethal
    int32_t select_mode = 0;      // 0=visits argmax (tie Q), 1=Q argmax (vis>=min), 2=hybrid visits+Q override, 3=completed-Q
    float   select_param = 0.0f;

    // Hybrid C++20 Planner toggles (all independently ablatable!)
    int32_t use_tt = 0;           // 1 = within-world Zobrist DAG transposition table
    int32_t use_lethal = 0;       // 1 = heal-preserving deterministic 1-turn exact lethal solver
    int32_t use_loop_ff = 0;      // 1 = within-world productive infinite-loop fast-forward detector
    float   micro_tiebreak = 0.0f;// Pure root tie-break micro-bonus scale (0.0 = off, e.g. 0.001)
    int32_t use_turn_beam = 0;    // 1 = bounded 1-turn Zobrist deterministic beam search on no-draw hands
    int32_t lethal_max_nodes = 384;
    int32_t turn_beam_width = 8;

    // Pure-NN Secondary aux_hp Tie-Break (lexicographic within primary Q noise band, zero WR trade-off!)
    float   hp_tiebreak_band = 0.0f;    // 0.0 = off; e.g. 0.004..0.008 primary Q band
    float   hp_tiebreak_margin = 0.003f;// Minimum world-centered shrunk aux_hp gain required to flip tie
    float   hp_tiebreak_min_v = 0.0f;   // Optional minimum v_all (e.g. 0.75 for saturated fights only)

    // MCTS v4/v5 Pruning, Reuse, Early-Stop, Auto-Chain & Better-Eval toggles (all independently ablatable!)
    int32_t use_dom_prune = 0;          // 1 = Zero-FP C++20 Root Pareto Edge Pruning + prior transfer
    int32_t use_tree_reuse = 0;         // 1 = Strict No-S/L Same-Turn MCTS Subtree Reuse
    int32_t early_stop_min_sims = 0;    // 0 = off; e.g. 8..10 = exact mathematical Visit-Lock early stop
    int32_t ext_sims_per_world = 0;     // 0 = fixed max_sims_per_world; e.g. 32 = adaptive extension on hard/Boss turns
    float   relic_scale = 0.0f;         // 0.0 = off; e.g. 1.0 = carry-over relic setup bonus on combat_end_leaf
    int32_t use_auto_chain = 0;         // 1 = 100%-lossless forced-END_TURN auto-chaining inside MCTS tree!
    float   potion_prior_floor = 0.0f;  // e.g. 0.06 = danger-gated root exploration prior floor on combat potions
    int32_t boss_base_sims = 0;         // 0 = use max_sims_per_world; e.g. 32 = deep base sims on Boss fights
    int32_t boss_ext_sims = 0;          // 0 = use ext_sims_per_world; e.g. 64 = 4x deep extension on hard Boss turns

    // MCTS v9: 0%-FP Zero-Death Survival Guard, Final-Boss Exact Lethal, Post-Decision Relic/Meta Lethal Upgrader
    int32_t use_zero_death = 0;         // 1 = Exact deterministic lethal-incoming survival pruning & prior floor
    int32_t use_final_lethal = 0;       // 1 = Exact 1-turn Final Boss (Floor 46) lethal solver (incl. potions!)
    int32_t use_lethal_upgrade = 0;     // 1 = Post-decision 0-HP-loss carry-over relic & meta-card lethal upgrader
    int32_t max_eot_depth = 0;          // 0 = unlimited; 1 = Anti-Clairvoyance 1-turn horizon cap (stop expanding at Turn t+1!)
    int32_t boss_max_eot_depth = -1;    // -1 = inherit max_eot_depth; 0 = unlimited on Boss; 1/2 = cap on Boss!
};

inline bool is_forced_end_turn(const CombatState& s) noexcept {
    if (s.done || s.choice.mode != CHOICE_NONE) return false;
    if (has_usable_combat_potion(s)) return false;
    for (int h = 0; h < s.player.hand.count; ++h) {
        if (can_play_card_untargeted(s, h)) return false;
    }
    return true;
}

// Per-env 1-Turn Deterministic Beam state (for batched single-pass GPU EoT evaluation)
struct TurnBeamCandV3 {
    int32_t  first_env_act = 0;
    int32_t  first_cand_idx = 0;
    int32_t  heur_score = 0;
    int32_t  enemy_dmg = 0;
    int16_t  player_hp = 0;
    int16_t  player_blk = 0;
    float    val_sum = 0.0f;
    int32_t  val_cnt = 0;
    RunState pre_eot_state;
};

struct TurnBeamEnvSlotV3 {
    static constexpr int MAX_TB_CANDS = 16;
    static constexpr int MAX_TB_WORLDS = 4;
    int32_t env_idx = -1;
    int32_t greedy_cand = 0;
    uint8_t eligible = 0;
    uint8_t num_cands = 0;
    uint8_t n_worlds = 0;
    uint8_t _pad = 0;
    TurnBeamCandV3 cands[MAX_TB_CANDS];
    RunState eot_states[MAX_TB_CANDS * MAX_TB_WORLDS];
    uint8_t  eot_needs_nn[MAX_TB_CANDS * MAX_TB_WORLDS];
    uint8_t  eot_combat_end[MAX_TB_CANDS * MAX_TB_WORLDS];
    float    eot_step_rew[MAX_TB_CANDS * MAX_TB_WORLDS];
};

struct SearchVecEnvV3 {
    std::vector<RunState> envs;
    std::vector<uint64_t> seeds;
    std::vector<int32_t>  cur_cand_env_acts;
    std::vector<uint8_t>  cur_cand_masks;
    std::vector<uint8_t>  cur_num_legal;

    // Exact Turn-1 combat snapshot tracking (for Failed-Combat Replay!)
    std::vector<RunState> combat_start_snaps;
    std::vector<uint8_t>  combat_start_valid;
    std::vector<uint8_t>  combat_start_act;
    std::vector<uint8_t>  combat_start_rk;
    std::vector<uint8_t>  combat_start_bs;
    std::vector<uint8_t>  combat_start_enc;
    std::vector<uint8_t>  combat_start_floor;
    std::vector<uint8_t>  fail_staged;
    std::vector<FailedCombatSnapV3> failed_combats;
    uint8_t enable_fail_harvest = 0;
    uint8_t ascension = 10;
    uint8_t character_mode = 0; // 0=Ironclad, 1=Silent, 2=Mixed(IC+Sil), 3=Fool, 4=MixedAll(6-char), 5=Necrobinder, 6=Regent, 7=Defect
    uint8_t map_dag_v32 = 0;    // v3.2 zero-ABI Map DAG risk DP features toggle
    uint8_t allow_cross_class = 0; // v4.0 unlock cross-class relics/events/cards

    // Search engine state
    SearchConfigV3 scfg;
    int32_t active_n_search = 0;
    std::vector<int32_t> search_env_ids;          // [0..active_n_search-1]
    std::vector<uint8_t> search_greedy_cands;     // [0..active_n_search-1]
    std::vector<float>   search_raw_probs;        // [active_n_search * OBS_MAX_CANDS] (untempered T=1.0, dedup-summed)
    std::vector<float>   search_micro_scores;     // [active_n_search * OBS_MAX_CANDS]
    std::vector<WorldTreeV3> trees;               // flat [active_n_search * n_worlds]

    // Packed leaf mapping for batched GPU evaluation (deterministic ascending tree order)
    std::vector<int32_t> leaf_tree_idx;           // [max_leaves] -> index into `trees`
    std::vector<int32_t> leaf_cand_env_acts;      // [max_leaves * OBS_MAX_CANDS]
    std::vector<uint8_t> leaf_cand_masks;         // [max_leaves * OBS_MAX_CANDS]

    // TurnBeam scratch buffers
    int32_t active_n_tb = 0;
    std::vector<TurnBeamEnvSlotV3> tb_slots;
    std::vector<int32_t> tb_leaf_slot;            // [max_tb_leaves] -> index into tb_slots
    std::vector<int32_t> tb_leaf_cw;              // [max_tb_leaves] -> c * W_beam + w

    // Turn-Frontier + Single-Batch Critic + PlanCache state
    TurnFrontierConfig tf_cfg;
    int32_t active_n_tf = 0;
    std::vector<TurnPlanCacheV3> tf_caches;       // [n_envs]
    std::vector<TurnFrontierSlotV3> tf_slots;     // [active_n_tf]
    std::vector<int32_t> tf_leaf_slot;            // [max_tf_leaves] -> index into tf_slots
    std::vector<int32_t> tf_leaf_cw;              // [max_tf_leaves] -> c * W + w
    uint64_t stat_tf_calls = 0;
    uint64_t stat_tf_cache_hits = 0;
    uint64_t stat_tf_imm_lethal = 0;
    uint64_t stat_tf_imm_pareto = 0;
    uint64_t stat_tf_batched_solves = 0;
    uint64_t stat_tf_choice_solves = 0;
    uint64_t stat_tf_hp_tb_flips = 0;
    uint64_t stat_tf_total_leaves = 0;

    // Cumulative hybrid planner telemetry
    uint64_t stat_tt_lookups = 0;
    uint64_t stat_tt_hits = 0;
    uint64_t stat_lethal_calls = 0;
    uint64_t stat_lethal_hits = 0;
    uint64_t stat_loop_ff_hits = 0;
    uint64_t stat_turn_beam_calls = 0;
    uint64_t stat_turn_beam_hits = 0;
    uint64_t stat_hp_tiebreak_flips = 0;
    std::vector<uint8_t> search_hp_tb_flipped;

    // MCTS v4 per-env state & telemetry
    std::vector<int32_t> last_step_env_act;         // [n_envs] last env_act executed by s3_vec_step_subset
    std::vector<uint8_t> search_env_done;           // [active_n_search] 1 = finished via budget or early-stop
    std::vector<uint8_t> search_env_is_boss;        // [active_n_search] 1 = Boss combat
    std::vector<uint8_t> search_env_is_final_boss;  // [active_n_search] 1 = Act 3 Boss 2 (Final Boss: 1 HP = 100% WIN!)
    std::vector<int32_t> search_env_budget;         // [active_n_search] adaptive target sims per world
    std::vector<int32_t> search_env_sims_run;       // [active_n_search] sims run in current call (incl. reused)
    std::vector<RootParetoMaskV4> search_root_pm;   // [active_n_search] cached root Pareto masks
    std::vector<ZeroDeathMaskV9>  search_root_zd;   // [active_n_search] cached Zero-Death survival masks
    std::vector<float>            search_root_tac_pfloor;     // [active_n_search * OBS_MAX_CANDS]
    std::vector<uint8_t>          search_root_has_tac_pfloor; // [active_n_search]
    BlunderAuditorV1              auditor;
    uint64_t stat_zd_triggers = 0;
    uint64_t stat_zd_pruned = 0;
    uint64_t stat_final_lethal_hits = 0;
    uint64_t stat_lethal_upgrade_hits = 0;

    // Strict No-S/L 1-Ply Deterministic Macro Critic Lookahead scratch
    static constexpr int MAX_MACRO_1PLY_CANDS = 16;
    struct Macro1PlySlot {
        int32_t  env_idx = -1;
        uint8_t  eligible = 0;
        uint8_t  num_cands = 0;
        uint8_t  cands[MAX_MACRO_1PLY_CANDS] = {};
        RunState children[MAX_MACRO_1PLY_CANDS];
        float    child_vals[MAX_MACRO_1PLY_CANDS] = {};
    };
    int32_t active_n_macro = 0;
    std::vector<Macro1PlySlot> macro_slots;
    std::vector<int32_t> macro_leaf_slot;
    std::vector<int32_t> macro_leaf_ci;
    uint64_t stat_macro_1ply_calls = 0;
    uint64_t stat_macro_1ply_flips = 0;
    uint64_t stat_dom_pruned_edges = 0;
    uint64_t stat_dom_guard_hits   = 0;
    uint64_t stat_tree_reuse_hits  = 0;
    uint64_t stat_tree_reuse_visits = 0;
    uint64_t stat_early_stop_envs  = 0;
    uint64_t stat_ext_sims_envs    = 0;

    void ensure_search_buffers(int32_t n_search, int32_t max_env_id = 0) {
        const int32_t n_env_tot = std::max<int32_t>(
            std::max<int32_t>(n_search, static_cast<int32_t>(envs.size())),
            max_env_id + 1);
        const int32_t total_trees = std::max<int32_t>(1, n_env_tot * scfg.n_worlds);
        if (static_cast<int32_t>(trees.size()) < total_trees) {
            trees.resize(static_cast<size_t>(total_trees));
        }
        const int32_t max_s = std::max<int32_t>(
            std::max<int32_t>(scfg.max_sims_per_world, scfg.ext_sims_per_world),
            std::max<int32_t>(scfg.boss_base_sims, scfg.boss_ext_sims));
        const int max_nodes = std::max<int32_t>(4, max_s * 2 + 16);
        for (int32_t i = 0; i < total_trees; ++i) {
            trees[i].ensure_capacity(max_nodes);
        }
        if (static_cast<int32_t>(last_step_env_act.size()) < n_env_tot) {
            last_step_env_act.assign(static_cast<size_t>(n_env_tot), -1);
        }
        const int32_t max_batch_leaves = std::max<int32_t>(1, n_search * scfg.n_worlds);
        if (static_cast<int32_t>(leaf_tree_idx.size()) < max_batch_leaves) {
            leaf_tree_idx.resize(static_cast<size_t>(max_batch_leaves));
            leaf_cand_env_acts.resize(static_cast<size_t>(max_batch_leaves) * OBS_MAX_CANDS);
            leaf_cand_masks.resize(static_cast<size_t>(max_batch_leaves) * OBS_MAX_CANDS);
        }
        if (static_cast<int32_t>(search_env_ids.size()) < n_search) {
            search_env_ids.resize(static_cast<size_t>(n_search));
            search_greedy_cands.resize(static_cast<size_t>(n_search));
            search_raw_probs.resize(static_cast<size_t>(n_search) * OBS_MAX_CANDS);
            search_micro_scores.resize(static_cast<size_t>(n_search) * OBS_MAX_CANDS);
            search_hp_tb_flipped.resize(static_cast<size_t>(n_search));
            search_env_done.resize(static_cast<size_t>(n_search));
            search_env_is_boss.resize(static_cast<size_t>(n_search));
            search_env_is_final_boss.resize(static_cast<size_t>(n_search));
            search_env_budget.resize(static_cast<size_t>(n_search));
            search_env_sims_run.resize(static_cast<size_t>(n_search));
            search_root_pm.resize(static_cast<size_t>(n_search));
            search_root_zd.resize(static_cast<size_t>(n_search));
            search_root_tac_pfloor.resize(static_cast<size_t>(n_search) * OBS_MAX_CANDS);
            search_root_has_tac_pfloor.resize(static_cast<size_t>(n_search));
        }
    }

    void ensure_tb_buffers(int32_t n_tb, int32_t max_leaves) {
        if (static_cast<int32_t>(tb_slots.size()) < n_tb) {
            tb_slots.resize(static_cast<size_t>(n_tb));
        }
        const int32_t cap = std::max<int32_t>(1, max_leaves);
        if (static_cast<int32_t>(tb_leaf_slot.size()) < cap) {
            tb_leaf_slot.resize(static_cast<size_t>(cap));
            tb_leaf_cw.resize(static_cast<size_t>(cap));
        }
    }

    void ensure_tf_buffers(int32_t n_tf, int32_t max_leaves) {
        if (tf_caches.size() < envs.size()) {
            tf_caches.resize(envs.size());
        }
        if (static_cast<int32_t>(tf_slots.size()) < n_tf) {
            tf_slots.resize(static_cast<size_t>(n_tf));
        }
        const int32_t cap = std::max<int32_t>(1, max_leaves);
        if (static_cast<int32_t>(tf_leaf_slot.size()) < cap) {
            tf_leaf_slot.resize(static_cast<size_t>(cap));
            tf_leaf_cw.resize(static_cast<size_t>(cap));
        }
    }
};

inline void expand_node_edges_v3(
    WorldTreeV3& tr,
    int32_t node_idx,
    const float* logits64,
    float leaf_val,
    const uint8_t* mask64,
    const int32_t* env_acts64,
    const SearchConfigV3& scfg,
    float leaf_hp = 0.0f,
    const RootParetoMaskV4* root_pm = nullptr,
    const float* root_prior_floor64 = nullptr) noexcept
{
    SearchNodeV3& nd = tr.nodes[node_idx];
    nd.init_v = leaf_val;
    nd.init_hp = leaf_hp;
    nd.expanded = 1;
    // Only track q_min/q_max from within-world evaluations (node_idx > 0);
    // root.init_v is public V_pub and must not inflate world w's q_scale!
    if (node_idx > 0) {
        tr.update_q_bounds(leaf_val);
    }

    // If this node is a post-combat boundary leaf, cache its NN value as terminal and do NOT expand macro/Boss2 actions!
    if (nd.combat_end_leaf) {
        nd.terminal = 1;
        nd.terminal_val = leaf_val; // NEVER distort primary V_win!
        // Exact realized post-combat HP fraction + carry-over relic setup bonus STRICTLY inside secondary hp_tb!
        const float rel_raw = (scfg.relic_scale > 0.0f && !nd.state.done) ? tf_relic_setup_bonus_hp(nd.state) : 0.0f;
        nd.terminal_hp = state_hp_frac(nd.state) + scfg.relic_scale * rel_raw;
        nd.edge_offset = static_cast<int32_t>(tr.edges.size());
        nd.num_edges = 0;
        tr.backprop_path(nd.terminal_val, scfg.gamma_turn, scfg.use_tt != 0, nd.terminal_hp);
        return;
    }

    // Anti-Clairvoyance Cross-Turn Horizon Cap: cache Turn t+1 public NN (V_win, aux_hp) as terminal leaf!
    if (nd.horizon_leaf) {
        nd.terminal = 1;
        nd.terminal_val = leaf_val;
        nd.terminal_hp = leaf_hp;
        nd.edge_offset = static_cast<int32_t>(tr.edges.size());
        nd.num_edges = 0;
        tr.backprop_path(nd.terminal_val, scfg.gamma_turn, scfg.use_tt != 0, nd.terminal_hp);
        return;
    }

    nd.edge_offset = static_cast<int32_t>(tr.edges.size());
    nd.num_edges = 0;

    const bool use_rpm = (node_idx == 0 && root_pm != nullptr && root_pm->pruned_cnt > 0);
    const float inv_temp = 1.0f / std::max<float>(0.05f, scfg.prior_temp);
    float max_l = -1e30f;
    int legal_cnt = 0;
    for (int c = 0; c < OBS_MAX_CANDS; ++c) {
        if (mask64[c]) {
            legal_cnt++;
            float sl = logits64[c] * inv_temp;
            if (sl > max_l) max_l = sl;
        }
    }

    if (legal_cnt > 0) {
        float probs[OBS_MAX_CANDS];
        float sum_exp = 0.0f;
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (mask64[c]) {
                probs[c] = std::exp(logits64[c] * inv_temp - max_l);
                sum_exp += probs[c];
            } else {
                probs[c] = 0.0f;
            }
        }
        const float inv_sum = (sum_exp > 1e-12f) ? (1.0f / sum_exp) : (1.0f / static_cast<float>(legal_cnt));
        // If root Pareto mask pruned strictly dominated blunders, transfer their prior mass to their dominators!
        float eff_p[OBS_MAX_CANDS] = {};
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (!mask64[c]) continue;
            const float pc = probs[c] * inv_sum;
            if (use_rpm && !root_pm->keep[c]) {
                const int8_t dt = root_pm->dom_target[c];
                if (dt >= 0 && dt < OBS_MAX_CANDS && root_pm->keep[dt]) {
                    eff_p[dt] += pc;
                }
            } else {
                eff_p[c] += pc;
            }
        }
        if (use_rpm) {
            renormalize_rpm_priors_v12(mask64, env_acts64, *root_pm, eff_p);
        }
        // Zero-Death verified survival prior floor (ONLY on lethal-incoming turns; NEVER alters raw_p!)
        if (node_idx == 0 && root_prior_floor64 != nullptr) {
            bool bumped_zd = false;
            for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                if (!mask64[c] || (use_rpm && !root_pm->keep[c])) continue;
                const float fl = root_prior_floor64[c];
                if (fl > 0.0f && eff_p[c] < fl) {
                    eff_p[c] = fl;
                    bumped_zd = true;
                }
            }
            if (bumped_zd) {
                float p_sum = 0.0f;
                for (int c = 0; c < OBS_MAX_CANDS; ++c) if (mask64[c] && (!use_rpm || root_pm->keep[c])) p_sum += eff_p[c];
                if (p_sum > 1e-9f) {
                    const float renorm = 1.0f / p_sum;
                    for (int c = 0; c < OBS_MAX_CANDS; ++c) eff_p[c] *= renorm;
                }
            }
        }
        // Danger-gated root combat-potion exploration prior floor (NEVER alters raw_p; guarantees MCTS actually evaluates life-saving potions!)
        if (node_idx == 0 && scfg.potion_prior_floor > 0.0f && nd.state.phase == PHASE_COMBAT &&
            nd.state.combat.choice.mode == CHOICE_NONE &&
            (leaf_val < 0.72f || room_kind_of(nd.state) == 2))
        {
            const float eff_floor = tf_is_final_boss(nd.state)
                ? std::min<float>(0.12f, scfg.potion_prior_floor * 2.0f)
                : scfg.potion_prior_floor;
            bool bumped = false;
            for (int c = 0; c < OBS_MAX_CANDS; ++c) {
                if (!mask64[c] || (use_rpm && !root_pm->keep[c])) continue;
                const int32_t ea = env_acts64[c];
                const bool is_pot = (ea >= 61 && ea <= 78) || (ea >= 100 && ea <= 111) ||
                                    (ea >= ACT_EXT_COMBAT_POT_START && ea < ACT_EXT_COMBAT_POT_START + (MAX_POTIONS - 5) * 6);
                if (is_pot && eff_p[c] < eff_floor) {
                    eff_p[c] = eff_floor;
                    bumped = true;
                }
            }
            if (bumped) {
                float p_sum = 0.0f;
                for (int c = 0; c < OBS_MAX_CANDS; ++c) if (mask64[c] && (!use_rpm || root_pm->keep[c])) p_sum += eff_p[c];
                if (p_sum > 1e-9f) {
                    const float renorm = 1.0f / p_sum;
                    for (int c = 0; c < OBS_MAX_CANDS; ++c) eff_p[c] *= renorm;
                }
            }
        }

        const bool in_choice = (nd.state.phase == PHASE_COMBAT && nd.state.combat.choice.mode != CHOICE_NONE);
        const bool can_dedup_cards = (nd.state.phase == PHASE_COMBAT && !in_choice);
        const bool can_dedup_hand_choice = (in_choice && is_hand_choice_mode(nd.state.combat.choice.mode));
        const auto& hand = nd.state.combat.player.hand;

        int8_t edge_h[OBS_MAX_CANDS];
        int8_t edge_t[OBS_MAX_CANDS];
        float  edge_best_logit[OBS_MAX_CANDS];

        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (!mask64[c]) continue;
            if (use_rpm && !root_pm->keep[c]) continue;
            const int32_t ea = env_acts64[c];
            const float p_c = eff_p[c];

            int dedup_h = -1;
            int dedup_t = -1;
            if (can_dedup_cards && ea >= 1 && ea <= 60) {
                const int h = (ea - 1) / 6;
                const int t = (ea - 1) % 6;
                if (h >= 0 && h < hand.count) { dedup_h = h; dedup_t = t; }
            } else if (can_dedup_hand_choice && ea >= ACT_EXT_CHOICE_START && ea < ACT_EXT_CHOICE_START + MAX_HAND) {
                const int h = ea - ACT_EXT_CHOICE_START;
                if (h >= 0 && h < hand.count) { dedup_h = h; dedup_t = 127; }
            }

            if (dedup_h >= 0) {
                bool merged = false;
                for (int k = 0; k < nd.num_edges; ++k) {
                    if (edge_h[k] >= 0 && edge_t[k] == dedup_t &&
                        card_canonical_eq(hand.cards[edge_h[k]], hand.cards[dedup_h])) {
                        SearchEdgeV3& prev_e = tr.edges[nd.edge_offset + k];
                        prev_e.prior += p_c;
                        if (logits64[c] > edge_best_logit[k]) {
                            edge_best_logit[k] = logits64[c];
                            prev_e.cand_idx = static_cast<uint8_t>(c);
                            prev_e.env_act = ea;
                            edge_h[k] = static_cast<int8_t>(dedup_h);
                        }
                        merged = true;
                        break;
                    }
                }
                if (merged) continue;
                edge_h[nd.num_edges] = static_cast<int8_t>(dedup_h);
                edge_t[nd.num_edges] = static_cast<int8_t>(dedup_t);
                edge_best_logit[nd.num_edges] = logits64[c];
            } else {
                edge_h[nd.num_edges] = -1;
                edge_t[nd.num_edges] = -1;
                edge_best_logit[nd.num_edges] = logits64[c];
            }

            SearchEdgeV3 e{};
            e.env_act = ea;
            e.cand_idx = static_cast<uint8_t>(c);
            e.is_end_turn = (!in_choice && ea == 0) ? 1 : 0;
            e.prior = p_c;
            e.step_reward = 0.0f;
            e.child = -1;
            e.visits = 0;
            e.value_sum = 0.0f;
            tr.edges.push_back(e);
            nd.num_edges++;
        }
    }

    tr.backprop_path(leaf_val, scfg.gamma_turn, scfg.use_tt != 0, leaf_hp);
}

inline int32_t pick_puct_edge_v3(
    const WorldTreeV3& tr,
    int32_t cur,
    const SearchConfigV3& scfg,
    const float* root_micro64 = nullptr) noexcept
{
    const SearchNodeV3& nd = tr.nodes[cur];
    const float sqrt_n = std::sqrt(static_cast<float>(std::max<int32_t>(1, nd.visits)));

    float q_scale = 1.0f;
    if (scfg.use_q_norm) {
        float span = (tr.q_max > tr.q_min) ? (tr.q_max - tr.q_min) : 0.0f;
        q_scale = std::max<float>(scfg.q_scale_floor, span);
    }

    // World-Calibrated KataGo Prior-Scaled FPU:
    //   Anchor FPU to world w's own visited-children mean (NOT stale public root.init_v!)
    //   fpu_val = fpu_base - fpu_red * sqrt(visited_prior_sum) * q_scale
    // Eliminates V_pub vs V_priv mismatch: even when Q drops sharply below public V_root
    // (e.g. V_pub=0.61 -> Q_world=0.21 in a tough Boss draw), unvisited p~=0 garbage moves
    // can NEVER outscore a visited p=1.00 action, while plausible splits explore smoothly
    // in BOTH good worlds (V_priv > V_pub) and bad worlds (V_priv < V_pub)!
    const bool use_tt = (scfg.use_tt != 0);
    float visited_prior_sum = 0.0f;
    float visited_w_sum = 0.0f;
    float visited_v_sum = 0.0f;
    for (int k = 0; k < nd.num_edges; ++k) {
        const SearchEdgeV3& e = tr.edges[nd.edge_offset + k];
        if (e.visits > 0) {
            visited_prior_sum += e.prior;
            float qk = e.value_sum / static_cast<float>(e.visits);
            if (use_tt && e.child >= 0 && tr.nodes[e.child].visits > 0) {
                const float g = e.is_end_turn ? scfg.gamma_turn : 1.0f;
                qk = e.step_reward + g * (tr.nodes[e.child].value_sum / static_cast<float>(tr.nodes[e.child].visits));
            }
            const float ev = static_cast<float>(e.visits);
            visited_w_sum += ev;
            visited_v_sum += ev * qk;
        }
    }
    const float m_vis = std::clamp<float>(visited_prior_sum, 0.0f, 1.0f);
    const float q_vis_mean = (visited_w_sum > 0.0f) ? (visited_v_sum / visited_w_sum) : nd.init_v;
    // Law-of-Total-Expectation FPU base:
    //   fpu_base = (1 - M) * init_v + M * q_vis_mean
    //   - When M -> 1 (dominant p~=1.0 move visited): calibrates 100% to world w's Q (zero V_pub/V_priv leak!)
    //   - When M < 1 (real alternatives exist) and visited move blunders below init_v: residual (1-M)*init_v rescues!
    const float fpu_base = (1.0f - m_vis) * nd.init_v + m_vis * q_vis_mean;
    const float fpu_red = (cur == 0) ? scfg.fpu_root_reduction : scfg.fpu_reduction;
    const float fpu_scale = (m_vis > 0.0f) ? std::sqrt(m_vis) : 0.0f;
    const float fpu_val = fpu_base - fpu_red * fpu_scale * q_scale;

    int32_t best_e = nd.edge_offset;
    float best_sc = -1e30f;
    const float c_eff = scfg.c_puct * q_scale;
    const bool use_micro = (cur == 0 && root_micro64 != nullptr && scfg.micro_tiebreak > 0.0f);

    for (int k = 0; k < nd.num_edges; ++k) {
        const int32_t ei = nd.edge_offset + k;
        const SearchEdgeV3& e = tr.edges[ei];
        // Defense-in-depth cycle guard: never follow an edge whose child is already on current path!
        if (e.child >= 0 && tr.is_node_on_path(e.child)) continue;

        float q = fpu_val;
        if (use_tt && e.child >= 0 && tr.nodes[e.child].visits > 0) {
            const float g = e.is_end_turn ? scfg.gamma_turn : 1.0f;
            q = e.step_reward + g * (tr.nodes[e.child].value_sum / static_cast<float>(tr.nodes[e.child].visits));
        } else if (e.visits > 0) {
            q = e.value_sum / static_cast<float>(e.visits);
        }
        if (use_micro && e.cand_idx < OBS_MAX_CANDS) {
            q += scfg.micro_tiebreak * root_micro64[e.cand_idx];
        }
        const float u = c_eff * e.prior * sqrt_n / (1.0f + static_cast<float>(e.visits));
        const float sc = q + u;
        if (sc > best_sc) {
            best_sc = sc;
            best_e = ei;
        }
    }
    return best_e;
}

// ============================================================================
// Bounded 1-Turn Zobrist Deterministic Beam Expansion (Strict No-S/L!)
//   - Only activates when hand is purely deterministic (every legal card play is
//     non-draw, non-random, non-choice), >= 2 playable cards, and 0 usable potions.
// ============================================================================
inline int find_cand_for_env_act(const uint8_t* mask64, const int32_t* env_acts64, int32_t env_act) noexcept {
    for (int c = 0; c < OBS_MAX_CANDS; ++c) {
        if (mask64[c] && env_acts64[c] == env_act) return c;
    }
    return -1;
}

inline void build_turn_beam_for_env(
    const RunState& src_r,
    const uint8_t* mask64,
    const int32_t* env_acts64,
    int32_t greedy_cand,
    int32_t beam_width,
    int32_t w_beam,
    uint64_t step_seed,
    int32_t env_i,
    const SearchConfigV3& scfg,
    TurnBeamEnvSlotV3& slot) noexcept
{
    slot.env_idx = env_i;
    slot.greedy_cand = greedy_cand;
    slot.eligible = 0;
    slot.num_cands = 0;
    slot.n_worlds = static_cast<uint8_t>(std::clamp<int32_t>(w_beam, 1, TurnBeamEnvSlotV3::MAX_TB_WORLDS));

    if (src_r.done || src_r.phase != PHASE_COMBAT || src_r.combat.done || src_r.combat.choice.mode != CHOICE_NONE) return;
    const bool has_pot = has_usable_combat_potion(src_r.combat);
    // In Boss fights with a usable potion, always let full PIMC-MCTS decide whether to drink a potion!
    if (has_pot && room_kind_of(src_r) == 2) return;
    // Also if the greedy policy itself wants to use a potion, let MCTS evaluate it!
    if (has_pot && greedy_cand >= 0 && greedy_cand < OBS_MAX_CANDS && mask64[greedy_cand]) {
        const int32_t g_act = env_acts64[greedy_cand];
        if ((g_act >= 61 && g_act <= 78) ||
            (g_act >= 100 && g_act <= 111) ||
            (g_act >= ACT_EXT_COMBAT_POT_START && g_act < ACT_EXT_COMBAT_POT_START + (MAX_POTIONS - 5) * 6)) {
            return;
        }
    }

    RunState base_r = src_r;
    sanitize_combat_for_strict_det(base_r.combat);

    // Must have >= 2 playable cards AND every legal card play from root must be deterministic non-draw/non-random/non-choice!
    int playable_hand_slots = 0;
    const int alive_root = count_targetable_alive_enemies(base_r.combat);
    if (alive_root <= 0) return;

    for (int h = 0; h < base_r.combat.player.hand.count; ++h) {
        if (!can_play_card_untargeted(base_r.combat, h)) continue;
        playable_hand_slots++;
        const CardInstance& hc = base_r.combat.player.hand.cards[h];
        const TargetType tt = get_combat_card_target(base_r.combat, hc, get_card_meta(hc.id));
        int t0 = 0;
        if (tt == TT_ANY_ENEMY) {
            t0 = -1;
            for (int t = 0; t < base_r.combat.num_enemies && t < MAX_ENEMIES; ++t) {
                if (base_r.combat.enemies[t].alive && !(base_r.combat.enemies[t].flags & EF_REVIVING)) { t0 = t; break; }
            }
            if (t0 < 0) continue;
        }
        CombatState probe = base_r.combat;
        if (!step_action(probe, 1 + h * 6 + t0)) continue;
        if (probe.round_num != base_r.combat.round_num || probe.player.turn_num != base_r.combat.player.turn_num || (probe.end_turn_flags & 4u)) return; // Immediate end-turn card (e.g. VoidForm, incl. ExtraTurn) -> fallback to MCTS!
        if (probe.choice.mode != CHOICE_NONE) return;
        if (step_used_nondet_rng(base_r.combat, probe, alive_root)) return;
        if (base_r.combat.player.draw.count > 1 && probe.player.cards_drawn_combat != base_r.combat.player.cards_drawn_combat) return;
        if (!draw_pile_untouched(base_r.combat.player.draw, probe.player.draw, hc.id == CardId::FLAK_CANNON)) return;
    }
    if (playable_hand_slots < 2) return;

    // Bounded Zobrist-deduplicated BFS over deterministic same-turn card plays
    static constexpr int MAX_BFS_NODES = 160;
    static constexpr int MAX_BFS_DEPTH = 8;
    struct BfsNode {
        RunState st;
        int32_t  first_act;
        int32_t  first_cand;
        int32_t  heur;
        int32_t  enemy_dmg;
        uint8_t  depth;
        uint8_t  is_maximal;
    };

    const int32_t root_ehp = sum_alive_enemy_hp_and_block(base_r.combat);
    const int16_t root_hp = base_r.combat.player.hp;
    const int32_t root_pwr_cnt = base_r.combat.player.powers.count;

    auto score_pre_eot = [&](const CombatState& cs) noexcept -> int32_t {
        const int32_t edmg = root_ehp - sum_alive_enemy_hp_and_block(cs);
        const int32_t hpl = std::max<int32_t>(0, static_cast<int32_t>(root_hp) - static_cast<int32_t>(cs.player.hp));
        const int32_t pw_gain = std::max<int32_t>(0, static_cast<int32_t>(cs.player.powers.count) - root_pwr_cnt);
        int32_t debuff_val = 0;
        for (int i = 0; i < cs.num_enemies && i < MAX_ENEMIES; ++i) {
            if (!cs.enemies[i].alive) continue;
            const auto& ep = cs.enemies[i].powers;
            debuff_val += std::min<int32_t>(3, ep.get(PowerId::VULNERABLE_POWER)) * 6;
            debuff_val += std::min<int32_t>(3, ep.get(PowerId::WEAK_POWER)) * 5;
            debuff_val += std::max<int32_t>(0, static_cast<int32_t>(ep.get(PowerId::POISON_POWER))) * 4;
            debuff_val += std::max<int32_t>(0, static_cast<int32_t>(ep.get(PowerId::STRANGLE_POWER))) * 4;
            const int32_t edoom = std::max<int32_t>(0, static_cast<int32_t>(ep.get(PowerId::DOOM_POWER)));
            if (edoom > 0) {
                debuff_val += edoom * 3;
                if (edoom >= cs.enemies[i].hp) debuff_val += 40;
            }
            const int16_t estr = ep.get(PowerId::STRENGTH_POWER);
            if (estr < 0) debuff_val += std::min<int32_t>(10, static_cast<int32_t>(-estr)) * 4;
        }
        const int32_t regent_stack = (cs.player.character == CHAR_REGENT)
            ? (static_cast<int32_t>(cs.player.stars) * 4 + static_cast<int32_t>(std::min<uint16_t>(200, cs.player.forge_total_combat)) * 2)
            : 0;
        int32_t defect_stack = 0;
        if (cs.player.character == CHAR_DEFECT) {
            const int32_t foc = static_cast<int32_t>(cs.player.powers.get(PowerId::FOCUS_POWER));
            defect_stack += foc * 8 + static_cast<int32_t>(cs.player.orb_slot_count) * 4;
            defect_stack += std::max<int32_t>(0, static_cast<int32_t>(cs.player.powers.get(PowerId::ECHO_FORM_POWER))) * 20;
            defect_stack += std::max<int32_t>(0, static_cast<int32_t>(cs.player.powers.get(PowerId::BUFFER_POWER))) * 15;
            for (int oi = 0; oi < cs.player.orb_count && oi < MAX_ORBS; ++oi) {
                const OrbSlot& o = cs.player.orbs[oi];
                if (o.type == ORB_FROST) defect_stack += std::max<int32_t>(0, 2 + foc) * 2;
                else if (o.type == ORB_LIGHTNING) defect_stack += std::max<int32_t>(0, 3 + foc) * 2;
                else if (o.type == ORB_DARK) defect_stack += std::max<int32_t>(0, static_cast<int32_t>(o.charge)) * 2;
                else if (o.type == ORB_PLASMA) defect_stack += 12;
                else if (o.type == ORB_GLASS) defect_stack += std::max<int32_t>(0, static_cast<int32_t>(o.charge) + foc) * 3;
            }
        }
        const int32_t fool_stack = std::max<int32_t>(0, static_cast<int32_t>(cs.player.powers.get(PowerId::AIM_POWER))) * 2 +
                                   std::max<int32_t>(0, static_cast<int32_t>(cs.player.powers.get(PowerId::STRETCH_POWER))) * 2 +
                                   std::max<int32_t>(0, static_cast<int32_t>(cs.player.powers.get(PowerId::EXTRA_TURN_POWER))) * 75 +
                                   (cs.player.osty_alive ? (static_cast<int32_t>(cs.player.osty_hp) * 2) : 0) +
                                   static_cast<int32_t>(cs.player.wuppy_hp) * 3 +
                                   regent_stack + defect_stack;
        return edmg * 3 + static_cast<int32_t>(cs.player.block) * 2 + pw_gain * 18 + debuff_val + fool_stack - hpl * 5;
    };

    // Use compact open-addressing visited set (512 slots)
    static constexpr int TB_VIS_CAP = 512;
    static constexpr int TB_VIS_MASK = TB_VIS_CAP - 1;
    uint64_t vis_keys[TB_VIS_CAP];
    std::memset(vis_keys, 0, sizeof(vis_keys));
    auto vis_add = [&](uint64_t k) -> bool {
        if (k == 0) k = 1;
        uint32_t idx = static_cast<uint32_t>(k) & TB_VIS_MASK;
        for (uint32_t p = 0; p < 24; ++p) {
            uint32_t sl = (idx + p) & TB_VIS_MASK;
            if (vis_keys[sl] == 0) { vis_keys[sl] = k; return true; }
            if (vis_keys[sl] == k) return false;
        }
        return false;
    };

    // Allocate BFS buffer on heap-free thread-local vector to keep stack small
    thread_local std::vector<BfsNode> q;
    q.clear();
    q.reserve(MAX_BFS_NODES);

    const int end_turn_cand = find_cand_for_env_act(mask64, env_acts64, 0);
    BfsNode root_node{};
    root_node.st = base_r;
    root_node.first_act = 0;
    root_node.first_cand = (end_turn_cand >= 0) ? end_turn_cand : greedy_cand;
    root_node.heur = score_pre_eot(base_r.combat);
    root_node.enemy_dmg = 0;
    root_node.depth = 0;
    root_node.is_maximal = 0;
    q.push_back(root_node);
    vis_add(hash_combat_state_full(base_r));

    size_t head = 0;
    while (head < q.size() && static_cast<int>(q.size()) < MAX_BFS_NODES) {
        const BfsNode cur = q[head]; // copy by value before q grows!
        if (cur.depth >= MAX_BFS_DEPTH) {
            q[head].is_maximal = 1;
            head++;
            continue;
        }
        const CombatState& cs = cur.st.combat;
        const int alive_c = count_targetable_alive_enemies(cs);
        bool expanded_any = false;

        for (int h = 0; h < cs.player.hand.count && static_cast<int>(q.size()) < MAX_BFS_NODES; ++h) {
            if (!can_play_card_untargeted(cs, h)) continue;
            bool dup = false;
            for (int j = 0; j < h; ++j) {
                if (card_canonical_eq(cs.player.hand.cards[j], cs.player.hand.cards[h])) { dup = true; break; }
            }
            if (dup) continue;

            const CardInstance& hc = cs.player.hand.cards[h];
            const TargetType tt = get_combat_card_target(cs, hc, get_card_meta(hc.id));
            const int t_start = 0;
            const int t_end = (tt == TT_ANY_ENEMY) ? std::min<int>(cs.num_enemies, MAX_ENEMIES) : 1;

            for (int t = t_start; t < t_end && static_cast<int>(q.size()) < MAX_BFS_NODES; ++t) {
                if (tt == TT_ANY_ENEMY && (!cs.enemies[t].alive || (cs.enemies[t].flags & EF_REVIVING))) continue;
                const int32_t act = 1 + h * 6 + t;
                int32_t fc = cur.first_cand;
                int32_t fa = cur.first_act;
                if (cur.depth == 0) {
                    fc = find_cand_for_env_act(mask64, env_acts64, act);
                    if (fc < 0) continue;
                    fa = act;
                }
                RunState nxt_r = cur.st;
                if (!step_action(nxt_r.combat, act)) continue;
                if (nxt_r.combat.done) {
                    // Lethal or self-death: if self-death skip; if lethal (when use_lethal=0), skip TurnBeam and let MCTS handle
                    if (nxt_r.combat.won && nxt_r.combat.player.hp > 0) return;
                    continue;
                }
                if (nxt_r.combat.round_num != cs.round_num || nxt_r.combat.player.turn_num != cs.player.turn_num || (nxt_r.combat.end_turn_flags & 4u)) return; // Immediate end-turn card (VoidForm, incl. ExtraTurn) -> fallback to MCTS!
                if (nxt_r.combat.choice.mode != CHOICE_NONE) return; // Non-det choice appeared mid-turn -> fallback to MCTS!
                if (step_used_nondet_rng(cs, nxt_r.combat, alive_c)) return;
                if (cs.player.draw.count > 1 && nxt_r.combat.player.cards_drawn_combat != cs.player.cards_drawn_combat) return;
                if (!draw_pile_untouched(cs.player.draw, nxt_r.combat.player.draw, cs.player.hand.cards[h].id == CardId::FLAK_CANNON)) return;

                expanded_any = true;
                const uint64_t hk = hash_combat_state_full(nxt_r);
                if (!vis_add(hk)) continue;

                BfsNode nb{};
                nb.st = nxt_r;
                nb.first_act = fa;
                nb.first_cand = fc;
                nb.heur = score_pre_eot(nxt_r.combat);
                nb.enemy_dmg = root_ehp - sum_alive_enemy_hp_and_block(nxt_r.combat);
                nb.depth = static_cast<uint8_t>(cur.depth + 1);
                nb.is_maximal = 0;
                q.push_back(nb);
            }
        }
        if (!expanded_any) q[head].is_maximal = 1;
        head++;
    }
    // Mark remaining unexpanded frontier nodes as maximal candidates
    for (size_t i = head; i < q.size(); ++i) q[i].is_maximal = 1;

    if (q.size() <= 1) return;

    // Select top `K = min(beam_width, MAX_TB_CANDS)` distinct pre-EoT states:
    //   1) Always include root (EndTurn immediately) if legal
    //   2) Best maximal state per distinct `first_cand` (prioritizing highest heur score, ensuring greedy_cand included!)
    //   3) Fill remaining slots up to K with highest heur score remaining states
    const int K = std::clamp<int>(beam_width, 2, TurnBeamEnvSlotV3::MAX_TB_CANDS);
    uint8_t picked[MAX_BFS_NODES] = {};
    int chosen_idx[TurnBeamEnvSlotV3::MAX_TB_CANDS];
    int n_chosen = 0;

    auto add_pick = [&](int qi) {
        if (qi < 0 || qi >= static_cast<int>(q.size()) || picked[qi] || n_chosen >= K) return;
        picked[qi] = 1;
        chosen_idx[n_chosen++] = qi;
    };

    // First: best state for greedy_cand!
    {
        int best_g = -1;
        for (int i = 0; i < static_cast<int>(q.size()); ++i) {
            if (q[i].first_cand == greedy_cand) {
                if (best_g < 0 ||
                    (q[i].is_maximal > q[best_g].is_maximal) ||
                    (q[i].is_maximal == q[best_g].is_maximal && q[i].heur > q[best_g].heur)) {
                    best_g = i;
                }
            }
        }
        add_pick(best_g);
    }

    // Second: root (EndTurn immediately)
    if (end_turn_cand >= 0) add_pick(0);

    // Third: best state per distinct first_cand sorted by (is_maximal, heur)
    {
        int best_per_cand[OBS_MAX_CANDS];
        std::fill(best_per_cand, best_per_cand + OBS_MAX_CANDS, -1);
        for (int i = 1; i < static_cast<int>(q.size()); ++i) {
            const int fc = q[i].first_cand;
            if (fc < 0 || fc >= OBS_MAX_CANDS) continue;
            int prev = best_per_cand[fc];
            if (prev < 0 ||
                (q[i].is_maximal > q[prev].is_maximal) ||
                (q[i].is_maximal == q[prev].is_maximal && q[i].heur > q[prev].heur)) {
                best_per_cand[fc] = i;
            }
        }
        int cand_list[OBS_MAX_CANDS];
        int n_cl = 0;
        for (int c = 0; c < OBS_MAX_CANDS; ++c) {
            if (best_per_cand[c] >= 0 && !picked[best_per_cand[c]]) {
                cand_list[n_cl++] = best_per_cand[c];
            }
        }
        std::sort(cand_list, cand_list + n_cl, [&](int a, int b) {
            if (q[a].is_maximal != q[b].is_maximal) return q[a].is_maximal > q[b].is_maximal;
            if (q[a].heur != q[b].heur) return q[a].heur > q[b].heur;
            return a < b;
        });
        for (int i = 0; i < n_cl && n_chosen < K; ++i) add_pick(cand_list[i]);
    }

    // Fourth: fill remaining slots with highest heur maximal states
    if (n_chosen < K) {
        int rem[MAX_BFS_NODES];
        int n_rem = 0;
        for (int i = 1; i < static_cast<int>(q.size()); ++i) {
            if (!picked[i]) rem[n_rem++] = i;
        }
        std::sort(rem, rem + n_rem, [&](int a, int b) {
            if (q[a].is_maximal != q[b].is_maximal) return q[a].is_maximal > q[b].is_maximal;
            if (q[a].heur != q[b].heur) return q[a].heur > q[b].heur;
            return a < b;
        });
        for (int i = 0; i < n_rem && n_chosen < K; ++i) add_pick(rem[i]);
    }

    if (n_chosen <= 1) return;

    // Step EndTurn (env_act = 0) across `W_beam` Strict No-S/L determinized worlds for each candidate!
    const int Wb = static_cast<int>(slot.n_worlds);
    bool any_cand_safe = false;
    slot.eligible = 1;
    slot.num_cands = static_cast<uint8_t>(n_chosen);
    for (int ci = 0; ci < n_chosen; ++ci) {
        const BfsNode& bn = q[chosen_idx[ci]];
        TurnBeamCandV3& tc = slot.cands[ci];
        tc.first_env_act = bn.first_act;
        tc.first_cand_idx = bn.first_cand;
        tc.heur_score = bn.heur;
        tc.enemy_dmg = bn.enemy_dmg;
        tc.player_hp = bn.st.combat.player.hp;
        tc.player_blk = bn.st.combat.player.block;
        tc.val_sum = 0.0f;
        tc.val_cnt = 0;
        tc.pre_eot_state = bn.st;

        bool cand_died = false;
        for (int w = 0; w < Wb; ++w) {
            const int cw = ci * Wb + w;
            uint64_t det_seed = step_seed
                ^ (static_cast<uint64_t>(env_i + 1) * 0x9E3779B97F4A7C15ULL)
                ^ (static_cast<uint64_t>(w + 1) * 0xBF58476D1CE4E5B9ULL);
            det_seed = Rng::splitmix64(det_seed);

            RunState& eot = slot.eot_states[cw];
            run_clone_determinized_strict_v3(tc.pre_eot_state, eot, det_seed);
            const StepResult sres = run_step_ext(eot, 0); // EndTurn!
            float sr = sres.rew_win + scfg.w_mile * sres.rew_mile;
            if (eot.done && eot.won && scfg.w_hp != 0.0f) {
                sr += scfg.w_hp * state_hp_frac(eot);
            }
            slot.eot_step_rew[cw] = sr;
            if (eot.done) {
                if (!eot.won) cand_died = true;
                slot.eot_needs_nn[cw] = 0;
                slot.eot_combat_end[cw] = 0;
                tc.val_sum += sr;
                tc.val_cnt++;
            } else {
                slot.eot_needs_nn[cw] = 1;
                slot.eot_combat_end[cw] = (sres.combat_ended || eot.phase != PHASE_COMBAT) ? 1 : 0;
            }
        }
        if (!cand_died) any_cand_safe = true;
    }
    // If player has a usable potion and NO card-only line survives safely, fall back to full MCTS so it can drink a potion!
    if (has_pot && !any_cand_safe) {
        slot.eligible = 0;
        slot.num_cands = 0;
    }
}


} // namespace sts2::search
