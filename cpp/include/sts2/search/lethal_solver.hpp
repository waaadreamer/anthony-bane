#pragma once
#include "sts2/search/determinize.hpp"

namespace sts2::search {

// ============================================================================
// Heal-Preserving Deterministic 1-Turn Exact Lethal Solver (Strict No-S/L!)
//   - Card plays only (env_act 1..60); NEVER peeks at draw pile or random rolls;
//     NEVER uses potions; NEVER triggers Fairy in a Bottle or Lizard Tail!
//   - Bails out (returns -1) if ALCHEMIZE is in hand with an open potion slot
//     (non-Sozu, non-final-boss) so lethal override never wastes free potions.
//   - Maximizes (final_hp + 3*max_hp_gain + 15*the_hunt_gain + gold_gain/2 + 4*goopy_gain, ...)
//     so FEED, THE_HUNT, NOT_YET, HAND_OF_GREED, and GOOPY are preserved!
// ============================================================================
struct LethalScoreV3 {
    int32_t value = -1000000;      // composite meta-preserving score
    int32_t max_hp_gain = 0;       // FEED fatal max HP gained
    int32_t the_hunt_gain = 0;     // THE_HUNT fatal extra Rare card rewards earned
    int32_t showoff_gain = 0;      // SHOW_OFF / THE_SCYTHE permanent scaling gained
    int32_t gold_gain = 0;         // HAND_OF_GREED fatal gold earned
    int32_t goopy_gain = 0;        // GOOPY enchant permanent block increments earned
    int32_t grimoire_gain = 0;     // FORBIDDEN_GRIMOIRE post-combat free deck removals earned
    int32_t final_hp = -1000000;   // Exact post-combat player HP (incl. NOT_YET, FEED, BurningBlood, MeatOnTheBone, BookRepairKnife)
    int32_t neg_self_dmg = 0;      // -(raw self damage cards / HP lost)
    int32_t neg_depth = 0;         // Prefer shorter clean lethal sequence on exact tie

    inline bool better_than(const LethalScoreV3& o) const noexcept {
        if (value != o.value) return value > o.value;
        if (the_hunt_gain != o.the_hunt_gain) return the_hunt_gain > o.the_hunt_gain;
        if (grimoire_gain != o.grimoire_gain) return grimoire_gain > o.grimoire_gain;
        if (max_hp_gain != o.max_hp_gain) return max_hp_gain > o.max_hp_gain;
        if (showoff_gain != o.showoff_gain) return showoff_gain > o.showoff_gain;
        if (gold_gain != o.gold_gain) return gold_gain > o.gold_gain;
        if (goopy_gain != o.goopy_gain) return goopy_gain > o.goopy_gain;
        if (final_hp != o.final_hp) return final_hp > o.final_hp;
        if (neg_self_dmg != o.neg_self_dmg) return neg_self_dmg > o.neg_self_dmg;
        return neg_depth > o.neg_depth;
    }
};

inline int32_t sum_goopy_amt(const CombatState& s) noexcept {
    int32_t tot = 0;
    auto acc = [&](const auto& pile) {
        for (int i = 0; i < pile.count; ++i) {
            if (pile.cards[i].enchant_id == static_cast<uint8_t>(EnchantId::GOOPY)) {
                tot += static_cast<int32_t>(pile.cards[i].enchant_amt);
            }
        }
    };
    acc(s.player.hand);
    acc(s.player.draw);
    acc(s.player.discard);
    acc(s.player.exhaust);
    return tot;
}

inline int32_t sum_showoff_misc(const CombatState& cs) noexcept {
    int32_t tot = 0;
    auto scan = [&](const auto& pile) {
        for (int i = 0; i < pile.count; ++i) {
            if (pile.cards[i].id == CardId::SHOW_OFF || pile.cards[i].id == CardId::THE_SCYTHE || pile.cards[i].id == CardId::GENETIC_ALGORITHM) tot += pile.cards[i].misc;
        }
    };
    scan(cs.player.hand); scan(cs.player.draw); scan(cs.player.discard); scan(cs.player.exhaust);
    return tot;
}

inline bool is_self_dmg_card(CardId cid) noexcept {
    return cid == CardId::HEMOKINESIS || cid == CardId::BLOODLETTING ||
           cid == CardId::BREAKTHROUGH || cid == CardId::BLOOD_WALL ||
           cid == CardId::BRAND || cid == CardId::OFFERING || cid == CardId::BRIGHTEST_FLAME ||
           cid == CardId::THE_HANGED_MAN;
}

inline bool is_vuln_card(CardId cid) noexcept {
    return cid == CardId::BASH || cid == CardId::SHOCKWAVE || cid == CardId::UPPERCUT ||
           cid == CardId::THUNDERCLAP || cid == CardId::TREMBLE || cid == CardId::TAUNT ||
           cid == CardId::SQUASH || cid == CardId::BREAK_ID || cid == CardId::ASSASSINATE ||
           cid == CardId::EXPOSE ||
           cid == CardId::WAH_TOUCH || cid == CardId::HOBBLING_SHOT || cid == CardId::UPROOT ||
           cid == CardId::NAIL || cid == CardId::THE_EMPRESS ||
           cid == CardId::FEAR || cid == CardId::HIGH_FIVE || cid == CardId::PUTREFY ||
           cid == CardId::COMET || cid == CardId::FALLING_STAR || cid == CardId::GAMMA_BLAST ||
           cid == CardId::KNOW_THY_PLACE || cid == CardId::METEOR_SHOWER || cid == CardId::BEAM_CELL;
}

inline bool is_vuln_payoff_card(CardId cid) noexcept {
    return cid == CardId::MOLTEN_FIST || cid == CardId::DOMINATE;
}

inline int lethal_move_priority(const CombatState& s, int hand_idx) noexcept {
    const CardInstance& c = s.player.hand.cards[hand_idx];
    const CardMeta m = get_card_meta(c.id);
    const CardType ct = get_effective_card_type(c, m);
    if (c.id == CardId::NOT_YET && s.player.hp < s.player.max_hp) return 100;
    if (c.id == CardId::BLOODLETTING || c.id == CardId::LUMINESCE || c.id == CardId::PRODUCTION || c.id == CardId::FORGOTTEN_RITUAL ||
        c.id == CardId::ADRENALINE || c.id == CardId::TACTICIAN ||
        c.id == CardId::JOY || c.id == CardId::THE_EMPEROR || c.id == CardId::EPIC_RETRIEVAL ||
        c.id == CardId::RECALL || c.id == CardId::UPROOT || c.id == CardId::WREST || c.id == CardId::BOW_SMACK ||
        c.id == CardId::WISP || c.id == CardId::BORROWED_TIME || c.id == CardId::NEUROSURGE ||
        c.id == CardId::ALIGNMENT || c.id == CardId::BIG_BANG || c.id == CardId::VENERATE ||
        c.id == CardId::GLOW || c.id == CardId::ROYAL_GAMBLE || c.id == CardId::GATHER_LIGHT ||
        c.id == CardId::HIDDEN_CACHE || c.id == CardId::SOLAR_STRIKE || c.id == CardId::SHINING_STRIKE ||
        c.id == CardId::TURBO || c.id == CardId::DOUBLE_ENERGY || c.id == CardId::SUPERCRITICAL || c.id == CardId::FUEL) return 90;
    if (c.id == CardId::FEED || c.id == CardId::THE_HUNT || c.id == CardId::HAND_OF_GREED ||
        c.id == CardId::SHOW_OFF || c.id == CardId::THE_SCYTHE || c.id == CardId::FORBIDDEN_GRIMOIRE ||
        c.id == CardId::ROYALTIES || c.id == CardId::GENETIC_ALGORITHM) return 85;
    if (is_vuln_card(c.id) || c.id == CardId::DEBILITATE) return 80;
    if (ct == CT_POWER) return 75;
    if (c.enchant_id == static_cast<uint8_t>(EnchantId::GOOPY)) return 74;
    if (c.id == CardId::ONE_TWO_PUNCH || c.id == CardId::RAGE || c.id == CardId::APOTHEOSIS ||
        c.id == CardId::BURST || c.id == CardId::BLADE_DANCE || c.id == CardId::KNIFE_TRAP ||
        c.id == CardId::OUTBREAK || c.id == CardId::CLOAK_AND_DAGGER || c.id == CardId::STORM_OF_STEEL ||
        c.id == CardId::NOCK || c.id == CardId::QUIETUS || c.id == CardId::BRACE ||
        c.id == CardId::KI_VERSE || c.id == CardId::DISLIKE_YOU || c.id == CardId::JUDGEMENT ||
        c.id == CardId::CODA || c.id == CardId::TIMBER || c.id == CardId::HEAVY_SHOT ||
        c.id == CardId::SKY_SHOT || c.id == CardId::DIVINE_SHOT || c.id == CardId::THE_SHOT ||
        c.id == CardId::END_OF_DAYS || c.id == CardId::TIMES_UP || c.id == CardId::BURY ||
        c.id == CardId::REAP || c.id == CardId::BANSHEES_CRY || c.id == CardId::UNLEASH ||
        c.id == CardId::PROTECTOR || c.id == CardId::SQUEEZE || c.id == CardId::RATTLE ||
        c.id == CardId::HANG || c.id == CardId::VEILPIERCER ||
        c.id == CardId::NO_ESCAPE || c.id == CardId::DEATHBRINGER || c.id == CardId::SCOURGE ||
        c.id == CardId::REANIMATE || c.id == CardId::BODYGUARD || c.id == CardId::SPUR ||
        c.id == CardId::PULL_AGGRO || c.id == CardId::DIRGE || c.id == CardId::AFTERLIFE ||
        c.id == CardId::THE_SMITH || c.id == CardId::SUMMON_FORTH || c.id == CardId::BULWARK ||
        c.id == CardId::SPOILS_OF_BATTLE || c.id == CardId::REFINE_BLADE || c.id == CardId::CONQUEROR ||
        c.id == CardId::SEEKING_EDGE || c.id == CardId::SWORD_SAGE || c.id == CardId::BLACK_HOLE ||
        c.id == CardId::MONOLOGUE || c.id == CardId::SOVEREIGN_BLADE || c.id == CardId::SEVEN_STARS ||
        c.id == CardId::COMET || c.id == CardId::DEVASTATE || c.id == CardId::STARDUST ||
        c.id == CardId::HEAVENLY_DRILL || c.id == CardId::LUNAR_BLAST || c.id == CardId::RADIATE ||
        c.id == CardId::BOMBARDMENT || c.id == CardId::SUPERMASSIVE || c.id == CardId::CRESCENT_SPEAR ||
        c.id == CardId::KINGLY_KICK || c.id == CardId::KINGLY_PUNCH || c.id == CardId::KNOCKOUT_BLOW ||
        c.id == CardId::BEAT_INTO_SHAPE ||
        c.id == CardId::DUALCAST || c.id == CardId::MULTI_CAST || c.id == CardId::QUADCAST ||
        c.id == CardId::SHATTER || c.id == CardId::BARRAGE || c.id == CardId::CLAW ||
        c.id == CardId::SUNDER || c.id == CardId::METEOR_STRIKE || c.id == CardId::HYPERBEAM ||
        c.id == CardId::TESLA_COIL || c.id == CardId::TEMPEST || c.id == CardId::VOLTAIC ||
        c.id == CardId::HELIX_DRILL || c.id == CardId::FLAK_CANNON || c.id == CardId::ALL_FOR_ONE ||
        c.id == CardId::BALL_LIGHTNING || c.id == CardId::COLD_SNAP || c.id == CardId::ZAP ||
        c.id == CardId::RAINBOW || c.id == CardId::CHAOS || c.id == CardId::DARKNESS ||
        c.id == CardId::FUSION || c.id == CardId::GLASSWORK || c.id == CardId::ICE_LANCE ||
        c.id == CardId::REFRACT || c.id == CardId::ROCKET_PUNCH || c.id == CardId::SIGNAL_BOOST ||
        c.id == CardId::SYNCHRONIZE || c.id == CardId::SYNTHESIS || c.id == CardId::HOTFIX ||
        c.id == CardId::FOCUSED_STRIKE) return 72;
    if (ct == CT_ATTACK) return 65;
    if (m.base_blk > 0 || m.upg_blk > 0) return 45;
    return 30;
}

inline int32_t solve_deterministic_lethal_1turn(
    const RunState& r,
    int32_t max_expansions = 384,
    int32_t max_depth = 12) noexcept
{
    if (r.done || r.phase != PHASE_COMBAT) return -1;
    if (r.combat.done || r.combat.choice.mode != CHOICE_NONE) return -1;
    if (r.combat.player.hand.count == 0) return -1;

    CombatState root = r.combat;
    sanitize_combat_for_strict_det(root);

    // Quick feasibility check: must have at least 1 playable card in hand
    bool any_playable = false;
    bool has_feed_in_hand = false;
    bool has_hunt_in_hand = false;
    bool has_showoff_in_hand = (root.player.showoff_count > 0);
    bool has_hog_in_hand = false;
    bool has_goopy_in_hand = false;
    bool has_grimoire_in_hand = false;
    bool has_royalties_in_hand = false;
    bool has_doom_kill_in_hand = (root.eidolon_rem_cnt > 0);
    bool has_alchemize_in_hand = false;
    bool has_heal_in_hand = false;
    for (int h = 0; h < root.player.hand.count; ++h) {
        const CardInstance& hc = root.player.hand.cards[h];
        if (hc.id == CardId::FEED) has_feed_in_hand = true;
        if (hc.id == CardId::THE_HUNT) has_hunt_in_hand = true;
        if (hc.id == CardId::SHOW_OFF || hc.id == CardId::THE_SCYTHE || hc.id == CardId::GENETIC_ALGORITHM) has_showoff_in_hand = true;
        if (hc.id == CardId::HAND_OF_GREED) has_hog_in_hand = true;
        if (hc.enchant_id == static_cast<uint8_t>(EnchantId::GOOPY)) has_goopy_in_hand = true;
        if (hc.id == CardId::FORBIDDEN_GRIMOIRE) has_grimoire_in_hand = true;
        if (hc.id == CardId::ROYALTIES) has_royalties_in_hand = true;
        if (hc.id == CardId::END_OF_DAYS || hc.id == CardId::EIDOLON) has_doom_kill_in_hand = true;
        if (hc.id == CardId::ALCHEMIZE) has_alchemize_in_hand = true;
        if (hc.id == CardId::NOT_YET && root.player.hp < root.player.max_hp) has_heal_in_hand = true;
        if (can_play_card_untargeted(root, h)) any_playable = true;
    }
    if (!any_playable) return -1;

    // Never override Alchemize with a 1-turn lethal when an open potion slot can receive a free potion
    // (skip on the final Act 3 Boss 2 fight where post-combat potions have no future value).
    const bool is_final_boss = (r.act >= 3 && r.current_room_type == MPT_BOSS &&
                                (!r.map.has_second_boss || r.boss_stage >= 1));
    const bool grimoire_useful = !is_final_boss && run_has_removable_card(r);
    if (!grimoire_useful) has_grimoire_in_hand = false;
    if (is_final_boss) has_royalties_in_hand = false;
    if (has_alchemize_in_hand && !is_final_boss && !(root.player.relic_mask2 & RF2_SOZU)) {
        bool has_open_slot = false;
        const int n_slots = std::min<int>(root.player.potion_slots, MAX_POTIONS);
        for (int sl = 0; sl < n_slots; ++sl) {
            if (root.player.potions[sl] == PotionId::NONE) { has_open_slot = true; break; }
        }
        if (has_open_slot) return -1;
    }

    // Upper bound on post-combat HP without playing NOT_YET or FEED (for fast optimal early-exit)
    int32_t post_heal_ub = 0;
    if (root.player.has_relic(RelicId::BURNING_BLOOD)) post_heal_ub += 6;
    if (root.player.relic_mask & RF_BLACK_BLOOD) post_heal_ub += 12;
    if ((root.player.relic_mask & RF_MEAT_ON_THE_BONE) && root.player.hp <= (root.player.max_hp / 2)) post_heal_ub += 12;
    if (has_doom_kill_in_hand && (root.player.necro_relic_mask & NRF_BOOK_REPAIR_KNIFE)) {
        int32_t non_minion_alive = 0;
        for (int ei = 0; ei < root.num_enemies && ei < MAX_ENEMIES; ++ei) {
            if (root.enemies[ei].alive && !(root.enemies[ei].flags & EF_REVIVING) &&
                root.enemies[ei].powers.get(PowerId::MINION_POWER) <= 0) {
                non_minion_alive++;
            }
        }
        post_heal_ub += 3 * non_minion_alive;
    }
    const int32_t clean_hp_target = std::min<int32_t>(root.player.max_hp, static_cast<int32_t>(root.player.hp) + post_heal_ub);
    const uint8_t root_potions_used = root.player.potions_used_combat;
    const uint16_t root_lt_flag = root.player.relic_flags & RRF_LIZARD_TAIL_USD;
    const int32_t root_max_hp = root.player.max_hp;
    const int32_t root_hunt = root.player.powers.get(PowerId::THE_HUNT_POWER);
    const int32_t root_grimoire = root.player.powers.get(PowerId::FORBIDDEN_GRIMOIRE_POWER);
    const int32_t root_royalties = root.player.powers.get(PowerId::ROYALTIES_POWER);
    const int32_t root_showoff_misc = has_showoff_in_hand ? sum_showoff_misc(root) : 0;
    const int32_t root_hog_gold = static_cast<int32_t>(root.hand_of_greed_gold);
    const int32_t root_goopy = has_goopy_in_hand ? sum_goopy_amt(root) : 0;

    // Fixed-size stack open-addressing visited table (1024 slots -> zero heap allocation!)
    static constexpr int VIS_CAP = 1024;
    static constexpr int VIS_MASK = VIS_CAP - 1;
    uint64_t vis_keys[VIS_CAP];
    int16_t  vis_best_hp[VIS_CAP];
    std::memset(vis_keys, 0, sizeof(vis_keys));

    auto mark_visited = [&](uint64_t key, int16_t hp) -> bool {
        if (key == 0) key = 1;
        uint32_t idx = static_cast<uint32_t>(key) & VIS_MASK;
        for (int p = 0; p < 16; ++p) {
            uint32_t sl = (idx + static_cast<uint32_t>(p)) & VIS_MASK;
            if (vis_keys[sl] == 0) {
                vis_keys[sl] = key;
                vis_best_hp[sl] = hp;
                return true;
            }
            if (vis_keys[sl] == key) {
                if (hp > vis_best_hp[sl]) {
                    vis_best_hp[sl] = hp;
                    return true;
                }
                return false;
            }
        }
        return true;
    };

    bool found = false;
    int32_t best_first_act = -1;
    LethalScoreV3 best_score{};
    int32_t expansions = 0;
    bool early_stop = false;

    auto dfs = [&](auto& self, const CombatState& cur, int depth, int32_t first_act, int32_t self_dmg_cnt) -> void {
        if (early_stop || expansions >= max_expansions || depth >= max_depth) return;
        expansions++;

        const int alive_before = count_targetable_alive_enemies(cur);
        if (alive_before == 0) return;

        struct CandMove {
            int32_t act;
            int     prio;
            int     hand_idx;
        };
        CandMove moves[MAX_HAND * MAX_ENEMIES];
        int n_moves = 0;

        for (int h = 0; h < cur.player.hand.count; ++h) {
            if (!can_play_card_untargeted(cur, h)) continue;
            // Deduplicate identical cards in hand at this node
            bool dup = false;
            for (int j = 0; j < h; ++j) {
                if (card_canonical_eq(cur.player.hand.cards[j], cur.player.hand.cards[h])) {
                    dup = true;
                    break;
                }
            }
            if (dup) continue;

            const CardInstance& hc = cur.player.hand.cards[h];
            const TargetType tt = get_combat_card_target(cur, hc, get_card_meta(hc.id));
            const int prio = lethal_move_priority(cur, h);
            if (tt == TT_ANY_ENEMY) {
                for (int t = 0; t < cur.num_enemies && t < MAX_ENEMIES; ++t) {
                    if (cur.enemies[t].alive && !(cur.enemies[t].flags & EF_REVIVING)) {
                        // Prefer finishing lower-HP enemies with FEED/attacks
                        int tp = prio + ((cur.enemies[t].hp <= 15) ? 5 : 0);
                        moves[n_moves++] = {1 + h * 6 + t, tp, h};
                    }
                }
            } else {
                moves[n_moves++] = {1 + h * 6 + 0, prio, h};
            }
        }
        if (n_moves == 0) return;

        std::sort(moves, moves + n_moves, [](const CandMove& a, const CandMove& b) {
            if (a.prio != b.prio) return a.prio > b.prio;
            return a.act < b.act;
        });

        for (int mi = 0; mi < n_moves && !early_stop && expansions < max_expansions; ++mi) {
            const int32_t act = moves[mi].act;
            const CardInstance played_card = cur.player.hand.cards[moves[mi].hand_idx];
            CombatState nxt = cur;
            if (!step_action(nxt, act)) continue;

            // Reject immediate end-of-turn cards (e.g. VoidForm, incl. under ExtraTurnPower) inside 1-turn lethal DFS!
            if (nxt.round_num != cur.round_num || nxt.player.turn_num != cur.player.turn_num || (nxt.end_turn_flags & 4u)) continue;

            // Never accept player death or Fairy/Lizard Tail consumption
            if (nxt.player.hp <= 0) continue;
            if (nxt.player.potions_used_combat != root_potions_used) continue;
            if ((nxt.player.relic_flags & RRF_LIZARD_TAIL_USD) != root_lt_flag) continue;

            const bool rng_bad = step_used_nondet_rng(cur, nxt, alive_before);
            if (rng_bad) continue;

            const bool allow_st_pull = (played_card.id == CardId::FLAK_CANNON);
            const bool draw_ok = (cur.player.draw.count <= 1 || nxt.player.cards_drawn_combat == cur.player.cards_drawn_combat) &&
                                 draw_pile_untouched(cur.player.draw, nxt.player.draw, allow_st_pull);

            if (nxt.done) {
                if (!nxt.won) continue;
                // If draw pile was touched (e.g. POMMEL_STRIKE or FEED+DARK_EMBRACE on final killing blow),
                // PROVE via NO_DRAW_POWER that the kill happened strictly BEFORE any card draw!
                if (!draw_ok) {
                    CombatState nodraw = cur;
                    nodraw.player.powers.add(PowerId::NO_DRAW_POWER, 1);
                    if (!step_action(nodraw, act)) continue;
                    if (nodraw.round_num != cur.round_num || nodraw.player.turn_num != cur.player.turn_num || (nodraw.end_turn_flags & 4u)) continue;
                    if (!nodraw.done || !nodraw.won || nodraw.player.hp <= 0) continue;
                    if (nodraw.player.potions_used_combat != root_potions_used) continue;
                    if ((nodraw.player.relic_flags & RRF_LIZARD_TAIL_USD) != root_lt_flag) continue;
                    if (step_used_nondet_rng(cur, nodraw, alive_before)) continue;
                    if (cur.player.draw.count > 1 && nodraw.player.cards_drawn_combat != cur.player.cards_drawn_combat) continue;
                    if (!draw_pile_untouched(cur.player.draw, nodraw.player.draw, allow_st_pull)) continue;
                    nxt = nodraw;
                }

                const int32_t sd = self_dmg_cnt + (is_self_dmg_card(played_card.id) ? 1 : 0);
                const int32_t mhp_gain = static_cast<int32_t>(nxt.player.max_hp) - root_max_hp;
                const int32_t hunt_gain = std::max<int32_t>(0, static_cast<int32_t>(nxt.player.powers.get(PowerId::THE_HUNT_POWER)) - root_hunt);
                const int32_t fg_gain = grimoire_useful ? std::max<int32_t>(0, static_cast<int32_t>(nxt.player.powers.get(PowerId::FORBIDDEN_GRIMOIRE_POWER)) - root_grimoire) : 0;
                const int32_t so_gain = has_showoff_in_hand ? std::max<int32_t>(0, sum_showoff_misc(nxt) - root_showoff_misc) : 0;
                const int32_t roy_gain = (!is_final_boss) ? std::max<int32_t>(0, static_cast<int32_t>(nxt.player.powers.get(PowerId::ROYALTIES_POWER)) - root_royalties) : 0;
                const int32_t hog_gain = std::max<int32_t>(0, static_cast<int32_t>(nxt.hand_of_greed_gold) - root_hog_gold);
                const int32_t gold_gain = hog_gain + roy_gain;
                const int32_t goopy_gain = has_goopy_in_hand ? std::max<int32_t>(0, sum_goopy_amt(nxt) - root_goopy) : 0;
                const int32_t fhp = static_cast<int32_t>(nxt.player.hp);
                LethalScoreV3 sc{};
                sc.value = fhp + 3 * mhp_gain + 15 * hunt_gain + 12 * fg_gain + 5 * so_gain + (gold_gain / 2) + 4 * goopy_gain;
                sc.max_hp_gain = mhp_gain;
                sc.the_hunt_gain = hunt_gain;
                sc.grimoire_gain = fg_gain;
                sc.showoff_gain = so_gain;
                sc.gold_gain = gold_gain;
                sc.goopy_gain = goopy_gain;
                sc.final_hp = fhp;
                sc.neg_self_dmg = -sd;
                sc.neg_depth = -(depth + 1);

                const int32_t fa = (depth == 0) ? act : first_act;
                if (!found || sc.better_than(best_score)) {
                    found = true;
                    best_score = sc;
                    best_first_act = fa;
                    // Fast optimal early exit when no meta-reward card can improve further and 0 HP lost
                    if ((!has_feed_in_hand || mhp_gain > 0) &&
                        (!has_hunt_in_hand || hunt_gain > 0) &&
                        (!has_grimoire_in_hand || fg_gain > 0) &&
                        (!has_showoff_in_hand || so_gain > 0) &&
                        (!has_hog_in_hand || hog_gain > 0) &&
                        (!has_royalties_in_hand || roy_gain > 0) &&
                        (!has_goopy_in_hand || goopy_gain > 0) &&
                        (!has_heal_in_hand || fhp >= nxt.player.max_hp) &&
                        fhp >= clean_hp_target && sd == 0) {
                        early_stop = true;
                        return;
                    }
                }
                continue;
            }

            // Non-killing step MUST NOT touch draw pile or enter a choice (Strict No-S/L!)
            if (!draw_ok) continue;
            if (nxt.choice.mode != CHOICE_NONE) continue;

            const uint64_t hk = hash_lethal_state(nxt);
            if (!mark_visited(hk, nxt.player.hp)) continue;

            const int32_t sd = self_dmg_cnt + (is_self_dmg_card(played_card.id) ? 1 : 0);
            self(self, nxt, depth + 1, (depth == 0) ? act : first_act, sd);
        }
    };

    mark_visited(hash_lethal_state(root), root.player.hp);
    dfs(dfs, root, 0, -1, 0);
    return found ? best_first_act : -1;
}


} // namespace sts2::search
