#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
#include "sts2/env/vec_env.hpp"
#include "sts2/search/lethal_solver.hpp"

#ifdef _WIN32
  #define STS2_API __declspec(dllexport)
#else
  #define STS2_API __attribute__((visibility("default")))
#endif

namespace {
sts2::FastThreadPool& get_e2e_v3_pool() {
#ifdef _WIN32
    static sts2::FastThreadPool pool(24);
#else
    static sts2::FastThreadPool pool(32);
#endif
    return pool;
}

// Ultra-fast (~50ns) conservative upper-bound pre-filter for 1-turn deterministic lethal.
// Skips impossible high-HP boss turns immediately with zero false negatives on real lethals.
inline bool lethal_fast_plausible(const sts2::CombatState& c) noexcept {
    using namespace sts2;
    if (c.done || c.choice.mode != CHOICE_NONE || c.player.hand.count <= 0) return false;
    int32_t total_ehp = 0;
    int32_t max_enemy_doom = 0;
    int32_t max_enemy_hang = 0;
    int32_t sum_enemy_doom = 0;
    bool any_vuln = false;
    bool any_dislike = false;
    bool any_debilitate = false;
    bool any_conqueror = false;
    for (int e = 0; e < c.num_enemies && e < MAX_ENEMIES; ++e) {
        const EnemyState& en = c.enemies[e];
        if (!en.alive || (en.flags & EF_REVIVING)) continue;
        total_ehp += static_cast<int32_t>(en.hp) + static_cast<int32_t>(en.block);
        if (en.powers.get(PowerId::VULNERABLE_POWER) > 0) any_vuln = true;
        if (en.powers.get(PowerId::DISLIKE_YOU_POWER) > 0) any_dislike = true;
        if (en.powers.get(PowerId::DEBILITATE_POWER) > 0) any_debilitate = true;
        if (en.powers.get(PowerId::CONQUEROR_POWER) > 0) any_conqueror = true;
        int32_t eh = std::max<int32_t>(0, static_cast<int32_t>(en.powers.get(PowerId::HANG_POWER)));
        if (eh > max_enemy_hang) max_enemy_hang = eh;
        int32_t ed = std::max<int32_t>(0, static_cast<int32_t>(en.powers.get(PowerId::DOOM_POWER)));
        if (ed > max_enemy_doom) max_enemy_doom = ed;
        sum_enemy_doom += ed;
    }
    if (total_ehp <= 0) return false;

    const int32_t str = std::max<int32_t>(0, c.player.powers.get(PowerId::STRENGTH_POWER));
    const int32_t acc = std::max<int32_t>(0, c.player.powers.get(PowerId::ACCURACY_POWER));
    const int32_t aim = std::max<int32_t>(0, c.player.powers.get(PowerId::AIM_POWER));
    const int32_t quietus = std::max<int32_t>(0, c.player.powers.get(PowerId::QUIETUS_POWER));
    const int32_t honing = std::max<int32_t>(0, c.player.powers.get(PowerId::HONING_POWER));
    const int32_t serrated = std::max<int32_t>(0, c.player.powers.get(PowerId::SERRATED_ARROWS_POWER));
    const int32_t calcify = std::max<int32_t>(0, c.player.powers.get(PowerId::CALCIFY_POWER));
    const int32_t lethality = std::max<int32_t>(0, c.player.powers.get(PowerId::LETHALITY_POWER));
    const int32_t black_hole = std::max<int32_t>(0, c.player.powers.get(PowerId::BLACK_HOLE_POWER));
    const int32_t sword_sage = std::max<int32_t>(0, c.player.powers.get(PowerId::SWORD_SAGE_POWER));
    const int32_t focus = std::max<int32_t>(0, c.player.powers.get(PowerId::FOCUS_POWER));
    const int32_t thunder = std::max<int32_t>(0, c.player.powers.get(PowerId::THUNDER_POWER));
    const int32_t echo_form = std::max<int32_t>(0, c.player.powers.get(PowerId::ECHO_FORM_POWER));
    const int32_t sig_boost = std::max<int32_t>(0, c.player.powers.get(PowerId::SIGNAL_BOOST_POWER));
    bool any_playable = false;
    bool has_vuln_card = any_vuln;
    bool has_burst = (c.player.powers.get(PowerId::BURST_POWER) > 0 || c.player.powers.get(PowerId::KI_VERSE_POWER) > 0 ||
                      c.player.powers.get(PowerId::GIGANTIFICATION_POWER) > 0 || c.player.powers.get(PowerId::DOUBLE_DAMAGE_POWER) > 0 ||
                      quietus > 0 || honing > 0 || serrated > 0 || lethality > 0 || any_dislike || any_debilitate ||
                      any_conqueror || sword_sage > 0 || echo_form > 0 || sig_boost > 0 ||
                      (c.player.regent_relic_mask & RGF_VITRUVIAN_MINION) != 0);
    bool has_high_burst_card = false;
    bool has_end_of_days = false;
    int32_t orb_dmg_ub = thunder * 12;
    const int32_t front_ev_mult = std::max<int32_t>(4, static_cast<int32_t>(c.player.energy) + 4);
    for (int oi = 0; oi < c.player.orb_count && oi < MAX_ORBS; ++oi) {
        const OrbSlot& o = c.player.orbs[oi];
        const int32_t om = (oi == 0) ? front_ev_mult : 4;
        if (o.type == ORB_DARK) orb_dmg_ub += std::max<int32_t>(0, static_cast<int32_t>(o.charge)) * om;
        else if (o.type == ORB_GLASS) orb_dmg_ub += (std::max<int32_t>(0, static_cast<int32_t>(o.charge)) + focus) * 2 * om * std::max<int32_t>(1, c.num_enemies);
        else if (o.type == ORB_LIGHTNING) orb_dmg_ub += (9 + focus + thunder) * om;
    }
    if ((c.player.defect_relic_mask & DRF_METRONOME) && c.player.metronome_orbs_channeled < 7) {
        orb_dmg_ub += 30 * std::max<int32_t>(1, c.num_enemies);
    }
    int32_t dmg_ub = 24 + black_hole * 8 * std::max<int32_t>(1, c.num_enemies) + orb_dmg_ub;

    for (int h = 0; h < c.player.hand.count; ++h) {
        const CardInstance& hc = c.player.hand.cards[h];
        if (can_play_card_untargeted(c, h)) any_playable = true;
        const CardId cid = hc.id;
        if (search::is_vuln_card(cid)) has_vuln_card = true;
        if (cid == CardId::BURST || cid == CardId::ONE_TWO_PUNCH || cid == CardId::KI_VERSE ||
            cid == CardId::QUIETUS || cid == CardId::DISLIKE_YOU || cid == CardId::LETHALITY ||
            cid == CardId::DEBILITATE || cid == CardId::CONQUEROR || cid == CardId::SWORD_SAGE) has_burst = true;
        if (cid == CardId::END_OF_DAYS) has_end_of_days = true;
        if (cid == CardId::GRAND_FINALE || cid == CardId::FINISHER || cid == CardId::SKEWER ||
            cid == CardId::MURDER || cid == CardId::FLECHETTES || cid == CardId::OUTBREAK ||
            cid == CardId::STORM_OF_STEEL || cid == CardId::KNIFE_TRAP || cid == CardId::BLADE_DANCE ||
            cid == CardId::WHIRLWIND || cid == CardId::BODY_SLAM || cid == CardId::FIEND_FIRE ||
            cid == CardId::THE_HUNT || cid == CardId::FEED ||
            cid == CardId::JUDGEMENT || cid == CardId::HEAVY_SHOT || cid == CardId::RAIN_SHOT ||
            cid == CardId::WAH_SYMPHONY || cid == CardId::WAH_HAMMER ||
            cid == CardId::ANGUISH || cid == CardId::TIMBER || cid == CardId::CODA ||
            cid == CardId::REPEAT_SHOT || cid == CardId::MELODIC_SHOT || cid == CardId::SKY_SHOT ||
            cid == CardId::DIVINE_SHOT || cid == CardId::THE_TOWER || cid == CardId::THE_SHOT ||
            cid == CardId::THE_MOON || cid == CardId::CHO_CHORUS || cid == CardId::SHOW_OFF ||
            cid == CardId::END_OF_DAYS || cid == CardId::TIMES_UP || cid == CardId::BURY ||
            cid == CardId::REAP || cid == CardId::BANSHEES_CRY || cid == CardId::ERADICATE ||
            cid == CardId::SQUEEZE || cid == CardId::UNLEASH || cid == CardId::PROTECTOR ||
            cid == CardId::RATTLE || cid == CardId::SOUL_STORM || cid == CardId::PULL_FROM_BELOW ||
            cid == CardId::THE_SCYTHE || cid == CardId::HANG || cid == CardId::EIDOLON ||
            cid == CardId::DEATH_MARCH ||
            cid == CardId::SOVEREIGN_BLADE || cid == CardId::THE_SMITH || cid == CardId::SUMMON_FORTH ||
            cid == CardId::CONQUEROR || cid == CardId::SEVEN_STARS || cid == CardId::COMET ||
            cid == CardId::DEVASTATE || cid == CardId::STARDUST || cid == CardId::HEAVENLY_DRILL ||
            cid == CardId::LUNAR_BLAST || cid == CardId::RADIATE || cid == CardId::BOMBARDMENT ||
            cid == CardId::SUPERMASSIVE || cid == CardId::CRESCENT_SPEAR || cid == CardId::KINGLY_KICK ||
            cid == CardId::KINGLY_PUNCH || cid == CardId::DECISIONS_DECISIONS || cid == CardId::BLACK_HOLE ||
            cid == CardId::MONOLOGUE ||
            cid == CardId::DUALCAST || cid == CardId::MULTI_CAST || cid == CardId::QUADCAST ||
            cid == CardId::SHATTER || cid == CardId::TEMPEST || cid == CardId::VOLTAIC ||
            cid == CardId::BARRAGE || cid == CardId::CLAW || cid == CardId::SUNDER ||
            cid == CardId::METEOR_STRIKE || cid == CardId::HYPERBEAM || cid == CardId::TESLA_COIL ||
            cid == CardId::HELIX_DRILL || cid == CardId::FLAK_CANNON || cid == CardId::ALL_FOR_ONE ||
            cid == CardId::SIGNAL_BOOST || cid == CardId::ECHO_FORM || cid == CardId::SMOKESTACK ||
            cid == CardId::SYNCHRONIZE ||
            (c.player.powers.get(PowerId::NECRO_MASTERY_POWER) > 0 && (cid == CardId::SACRIFICE || cid == CardId::BONE_SHARDS))) {
            has_high_burst_card = true;
        }
        const CardMeta m = get_card_meta(cid);
        const CardType ct = get_effective_card_type(hc, m);
        if (ct == CT_ATTACK) {
            int32_t bd = std::max<int32_t>({static_cast<int32_t>(m.base_dmg), static_cast<int32_t>(m.upg_dmg), 12});
            if (cid == CardId::THE_SCYTHE || cid == CardId::SOVEREIGN_BLADE || cid == CardId::KINGLY_PUNCH || cid == CardId::CLAW) {
                bd += std::max<int32_t>(0, hc.misc);
            }
            if (cid == CardId::SUPERMASSIVE) bd += 4 * static_cast<int32_t>(c.player.cards_generated_combat);
            if (cid == CardId::CRESCENT_SPEAR) bd += 3 * count_star_cost_cards_in_combat(c, true);
            if (cid == CardId::TIMES_UP) bd = std::max<int32_t>(bd, max_enemy_doom);
            if (cid == CardId::DEATH_MARCH) bd += 6 * static_cast<int32_t>(c.player.non_initial_draws_turn);
            if (cid == CardId::SOUL_STORM) bd += 3 * static_cast<int32_t>(c.player.exhaust.count);
            int32_t hits_ub = 3;
            if (cid == CardId::STARDUST) hits_ub = std::max<int32_t>(3, static_cast<int32_t>(c.player.stars) + 4);
            else if (cid == CardId::RADIATE) hits_ub = std::max<int32_t>(3, static_cast<int32_t>(c.player.stars_gained_turn) + 6);
            else if (cid == CardId::LUNAR_BLAST) hits_ub = std::max<int32_t>(3, static_cast<int32_t>(c.player.skills_played_turn) + 4);
            else if (cid == CardId::HEAVENLY_DRILL) hits_ub = std::max<int32_t>(3, 2 * (static_cast<int32_t>(c.player.energy) + 2));
            else if (cid == CardId::SEVEN_STARS) hits_ub = 8;
            else if (cid == CardId::BARRAGE) hits_ub = std::max<int32_t>(3, static_cast<int32_t>(c.player.orb_count) + 4);
            else if (cid == CardId::HELIX_DRILL) hits_ub = std::max<int32_t>(3, static_cast<int32_t>(c.player.energy_spent_turn) + static_cast<int32_t>(c.player.energy) + 4);
            else if (cid == CardId::FLAK_CANNON) hits_ub = 10;
            int32_t aim_b = is_shoot_card(cid) ? (cid == CardId::HEAVY_SHOT ? aim * 4 : aim) : 0;
            int32_t osty_b = is_osty_attack_card(cid) ? (calcify + c.player.osty_max_hp) : 0;
            int32_t q_mult = is_shoot_card(cid) ? std::max<int32_t>(1, quietus)
                           : ((cid == CardId::HANG && max_enemy_hang > 1) ? std::min<int32_t>(32, max_enemy_hang) : 1);
            dmg_ub += (bd + str + acc + aim_b + osty_b) * hits_ub * q_mult;
        } else {
            if (cid == CardId::END_OF_DAYS) dmg_ub += sum_enemy_doom + 80;
            else if (cid == CardId::TEMPEST) dmg_ub += (static_cast<int32_t>(c.player.energy) + 3) * (9 + focus + thunder);
            else if (cid == CardId::VOLTAIC) dmg_ub += static_cast<int32_t>(c.player.lightning_channeled_combat) * (9 + focus + thunder) + 28;
            else dmg_ub += 28;
        }
    }
    if (!any_playable) return false;
    // EndOfDays bypasses arbitrary enemy Block (can kill low-HP high-Block enemies even with 0 prior Doom!)
    if (has_end_of_days) return true;
    if (has_high_burst_card && total_ehp <= 260) return true;
    int32_t mult = (has_vuln_card ? 2 : 1) * (has_burst ? 2 : 1);
    return total_ehp <= dmg_ub * mult;
}
} // namespace

using namespace sts2;

extern "C" {

STS2_API void e2e_v3_get_schema_dims(int32_t* out20) {
    if (!out20) return;
    out20[0]  = OBS_GLOBAL_F;
    out20[1]  = OBS_GLOBAL_TOKENS;
    out20[2]  = OBS_POOLED_SLOTS;
    out20[3]  = OBS_MAX_ACTIVE;
    out20[4]  = OBS_SEQ_LEN;
    out20[5]  = OBS_TOKEN_F;
    out20[6]  = OBS_RELIC_BITS;
    out20[7]  = OBS_MAX_DECK_BAG;
    out20[8]  = OBS_MAX_RELIC_BAG;
    out20[9]  = OBS_MAX_POWERS;
    out20[10] = OBS_MAX_ENEMIES;
    out20[11] = OBS_POWER_VOCAB;
    out20[12] = OBS_MAX_CANDS;
    out20[13] = OBS_CAND_F;
    out20[14] = OBS_ENTITY_VOCAB;
    out20[15] = OBS_TOKEN_TYPE_VOCAB;
    out20[16] = OBS_CAND_SEM_VOCAB;
    out20[17] = PRIV_GLOBAL_F;
    out20[18] = PRIV_MAX_TOKENS;
    out20[19] = PRIV_TOK_F;
}

STS2_API E2Ev3VectorEnv* e2e_v3_vec_create(
    int32_t n_envs, uint64_t base_seed, int32_t ascension, int32_t auto_reset, int32_t emit_priv)
{
    auto* v = new E2Ev3VectorEnv();
    const size_t n = static_cast<size_t>(n_envs);
    v->envs.resize(n);
    v->post_combat_states.resize(n);
    v->pre_combat_snaps.resize(n);
    v->pre_combat_valid.assign(n, 0);
    v->pre_combat_act.assign(n, 1);
    v->pre_combat_rk.assign(n, 0);
    v->pre_combat_enc.assign(n, 0);
    v->pre_combat_ev_mode.assign(n, 0);
    v->cur_cand_env_acts.assign(n * OBS_MAX_CANDS, 0);
    v->cur_cand_masks.assign(n * OBS_MAX_CANDS, 0);
    v->practice_pool_id.assign(n, -1);
    v->practice_from_event.assign(n, 0);
    v->practice_start_hp.assign(n, 80);
    v->practice_start_max_hp.assign(n, 80);
    v->full_combat_start_hp.assign(n, 80);
    v->full_combat_start_max_hp.assign(n, 80);
    v->harvest_pool.assign(n, -1);
    v->harvest_is_fail.assign(n, 0);
    v->combat_lethal_active.assign(n, 0);
    v->last_lethal_overridden.assign(n, 0);
    v->last_lethal_found.assign(n, 0);
    v->env_z.assign(n, 0);
    v->env_run_seed.assign(n, 0);
    v->env_seed_tier.assign(n, 0);
    v->step_was_hard_seed.assign(n, 0);
    v->env_event_curric_bucket.assign(n, 0);
    v->step_was_event_curric.assign(n, 0);
    v->step_completed.resize(n);
    v->step_has_completed.assign(n, 0);
    v->step_done_seed.assign(n, 0);
    v->step_done_tier.assign(n, 0);
    v->step_done_won.assign(n, 0);
    v->step_used_probe_idx.assign(n, -1);
    v->step_used_bnd_idx.assign(n, -1);
    v->step_offered_ids.assign(n * MAX_CARD_REWARD_OPTS, 0);
    v->step_offered_cnt.assign(n, 0);
    v->step_picked_id.assign(n, 0);
    v->seeds.resize(n);
    v->ascension = static_cast<uint8_t>(std::clamp(ascension, 0, 10));
    v->auto_reset = auto_reset ? 1 : 0;
    v->emit_priv = emit_priv ? 1 : 0;

    uint64_t s = base_seed;
    for (int i = 0; i < n_envs; ++i) v->seeds[i] = Rng::splitmix64(s);

    get_e2e_v3_pool().parallel_for(n_envs, 64, [&](int s0, int e0) {
        for (int i = s0; i < e0; ++i) {
            const uint64_t rseed = Rng::splitmix64(v->seeds[i]);
            v->env_z[i] = 0;
            v->env_run_seed[i] = rseed;
            run_reset(v->envs[i], rseed, v->ascension, v->warmup_inject_prob, CHAR_IRONCLAD, v->enable_allow_cross_class != 0);
            v->practice_pool_id[i] = -1;
            v->practice_from_event[i] = 0;
            v->pre_combat_valid[i] = 0;
        }
    });
    return v;
}

STS2_API void e2e_v3_vec_destroy(E2Ev3VectorEnv* v) {
    delete v;
}

STS2_API void e2e_v3_vec_set_curriculum(
    E2Ev3VectorEnv* v, float warmup_inject_prob, float combat_practice_prob, int32_t ascension)
{
    if (!v) return;
    v->warmup_inject_prob = std::clamp(warmup_inject_prob, 0.0f, 1.0f);
    v->combat_practice_prob = std::clamp(combat_practice_prob, 0.0f, 0.75f);
    if (ascension >= 0) {
        const uint8_t new_asc = static_cast<uint8_t>(std::clamp(ascension, 0, 10));
        if (new_asc != v->ascension) {
            v->ascension = new_asc;
            for (int p = 0; p < 4; ++p) v->pools[p].clear();
        }
    }
}

STS2_API void e2e_v3_vec_set_character(E2Ev3VectorEnv* v, int32_t character_mode) {
    if (!v) return;
    v->character_mode = static_cast<uint8_t>(std::clamp(character_mode, 0, 7));
    for (int p = 0; p < 4; ++p) {
        v->pools[p].clear();
    }
    const int n = static_cast<int>(v->envs.size());
    get_e2e_v3_pool().parallel_for(n, 64, [&](int s0, int e0) {
        for (int i = s0; i < e0; ++i) {
            const uint64_t rseed = Rng::splitmix64(v->seeds[i]);
            const uint8_t z_new = sample_domino_z_v32(*v, rseed);
            v->env_z[i] = z_new;
            v->env_run_seed[i] = rseed;
            v->env_seed_tier[i] = 0;
            v->step_was_hard_seed[i] = 0;
            v->env_event_curric_bucket[i] = 0;
            v->step_was_event_curric[i] = 0;
            run_reset(v->envs[i], rseed, v->ascension, v->warmup_inject_prob, resolve_env_character(v->character_mode, rseed), v->enable_allow_cross_class != 0);
            maybe_apply_card_bans(*v, v->envs[i], rseed, z_new);
            v->practice_pool_id[i] = -1;
            v->practice_from_event[i] = 0;
            v->pre_combat_valid[i] = 0;
            v->combat_lethal_active[i] = 0;
        }
    });
}

STS2_API void e2e_v3_vec_set_dense_reward(E2Ev3VectorEnv* v, int32_t enabled) {
    if (!v) return;
    v->dense_reward_shaping = enabled ? 1 : 0;
}

STS2_API void e2e_v3_vec_set_card_ban(E2Ev3VectorEnv* v, float prob, const int32_t* card_ids, int32_t n_cards) {
    if (!v) return;
    v->card_ban_prob = std::clamp(prob, 0.0f, 1.0f);
    int cnt = 0;
    if (card_ids && n_cards > 0) {
        const int lim = std::min<int>(n_cards, RunState::MAX_BANNED_CARDS);
        for (int i = 0; i < lim; ++i) {
            if (card_ids[i] > 0) {
                v->ban_groups[0][cnt++] = static_cast<CardId>(card_ids[i]);
            }
        }
    }
    v->ban_group_sizes[0] = static_cast<uint8_t>(cnt);
    v->ban_group_count = (cnt > 0) ? 1 : 0;
}

STS2_API void e2e_v3_vec_set_card_ban_groups(
    E2Ev3VectorEnv* v,
    float prob,
    const int32_t* flat_card_ids,
    const int32_t* group_sizes,
    int32_t n_groups)
{
    if (!v) return;
    v->card_ban_prob = std::clamp(prob, 0.0f, 1.0f);
    int g_out = 0;
    int off = 0;
    if (flat_card_ids && group_sizes && n_groups > 0) {
        const int glim = std::min<int>(n_groups, E2Ev3VectorEnv::MAX_BAN_GROUPS);
        for (int g = 0; g < glim; ++g) {
            const int gsz = std::max(0, group_sizes[g]);
            int cnt = 0;
            for (int k = 0; k < gsz; ++k) {
                int32_t cid = flat_card_ids[off + k];
                if (cid > 0 && cnt < RunState::MAX_BANNED_CARDS) {
                    v->ban_groups[g_out][cnt++] = static_cast<CardId>(cid);
                }
            }
            off += gsz;
            if (cnt > 0) {
                v->ban_group_sizes[g_out] = static_cast<uint8_t>(cnt);
                g_out++;
            }
        }
    }
    v->ban_group_count = static_cast<uint8_t>(g_out);
}

STS2_API void e2e_v3_vec_set_lethal(E2Ev3VectorEnv* v, float prob, int32_t max_expansions) {
    if (!v) return;
    v->lethal_assist_prob = std::clamp(prob, 0.0f, 1.0f);
    v->lethal_max_expansions = std::clamp(max_expansions, 16, 1024);
    const int n = static_cast<int>(v->envs.size());
    for (int i = 0; i < n; ++i) {
        v->combat_lethal_active[i] = (v->envs[i].phase == PHASE_COMBAT && !v->envs[i].done)
            ? draw_lethal_active_bit(v->seeds[i], static_cast<uint64_t>(i + 1), v->lethal_assist_prob)
            : 0;
        v->last_lethal_overridden[i] = 0;
        v->last_lethal_found[i] = 0;
    }
}

STS2_API void e2e_v3_vec_get_last_lethal_flags(E2Ev3VectorEnv* v, uint8_t* out_overridden, uint8_t* out_found) {
    if (!v) return;
    const size_t n = v->envs.size();
    if (out_overridden) std::memcpy(out_overridden, v->last_lethal_overridden.data(), n);
    if (out_found)      std::memcpy(out_found,      v->last_lethal_found.data(),      n);
}

STS2_API void e2e_v3_vec_reset_all(E2Ev3VectorEnv* v, uint64_t base_seed) {
    if (!v) return;
    const int n = static_cast<int>(v->envs.size());
    uint64_t s = base_seed;
    for (int i = 0; i < n; ++i) v->seeds[i] = Rng::splitmix64(s);
    get_e2e_v3_pool().parallel_for(n, 64, [&](int s0, int e0) {
        for (int i = s0; i < e0; ++i) {
            const uint64_t rseed = Rng::splitmix64(v->seeds[i]);
            const uint8_t z_new = sample_domino_z_v32(*v, rseed);
            v->env_z[i] = z_new;
            v->env_run_seed[i] = rseed;
            v->env_seed_tier[i] = 0;
            v->step_was_hard_seed[i] = 0;
            uint8_t new_evc = 0;
            if (v->event_curric_prob > 0.0f) {
                uint64_t evc_tmp = rseed ^ 0x517CC1B727220A95ULL;
                const double uevc = static_cast<double>(Rng::splitmix64(evc_tmp) >> 11) * (1.0 / 9007199254740992.0);
                if (uevc < static_cast<double>(v->event_curric_prob)) {
                    new_evc = static_cast<uint8_t>(1 + (Rng::splitmix64(evc_tmp) % 4ULL));
                }
            }
            v->env_event_curric_bucket[i] = new_evc;
            v->step_was_event_curric[i] = 0;
            run_reset(v->envs[i], rseed, v->ascension, v->warmup_inject_prob, resolve_env_character(v->character_mode, rseed), v->enable_allow_cross_class != 0, new_evc);
            maybe_apply_card_bans(*v, v->envs[i], rseed, z_new);
            v->practice_pool_id[i] = -1;
            v->practice_from_event[i] = 0;
            v->pre_combat_valid[i] = 0;
        }
    });
}

STS2_API void e2e_v3_vec_get_obs(
    E2Ev3VectorEnv* v,
    float* globals, float* relic_bits,
    int32_t* act_types, int32_t* act_eids, float* act_feats,
    int32_t* deck_eids, uint8_t* deck_counts, uint8_t* deck_meta,
    int32_t* relic_eids,
    int16_t* p_pwr_ids, int16_t* p_pwr_amts,
    uint8_t* e_pwr_tok, int16_t* e_pwr_ids, int16_t* e_pwr_amts,
    uint8_t* cand_mask, int16_t* cand_src, int16_t* cand_dst, int16_t* cand_sem, float* cand_feats,
    uint8_t* is_macro,
    float* priv_globals, int32_t* priv_tok_types, int32_t* priv_tok_eids, float* priv_tok_feats)
{
    const int n = static_cast<int>(v->envs.size());
    const bool do_priv = (v->emit_priv != 0 && priv_globals && priv_tok_types && priv_tok_eids && priv_tok_feats);
    get_e2e_v3_pool().parallel_for(n, 64, [&](int s0, int e0) {
        for (int i = s0; i < e0; ++i) {
            const size_t si = static_cast<size_t>(i);
            const size_t bc = si * OBS_MAX_CANDS;
            uint8_t* cm_ptr = cand_mask + bc;
            int32_t* env_act_ptr = v->cur_cand_env_acts.data() + bc;
            encode_obs(
                v->envs[i],
                globals     + si * OBS_GLOBAL_F,
                relic_bits  + si * OBS_RELIC_BITS,
                act_types   + si * OBS_MAX_ACTIVE,
                act_eids    + si * OBS_MAX_ACTIVE,
                act_feats   + si * OBS_MAX_ACTIVE * OBS_TOKEN_F,
                deck_eids   + si * OBS_MAX_DECK_BAG,
                deck_counts + si * OBS_MAX_DECK_BAG * 3,
                deck_meta   + si * OBS_MAX_DECK_BAG * 2,
                relic_eids  + si * OBS_MAX_RELIC_BAG,
                p_pwr_ids   + si * OBS_MAX_POWERS,
                p_pwr_amts  + si * OBS_MAX_POWERS,
                e_pwr_tok   + si * OBS_MAX_ENEMIES,
                e_pwr_ids   + si * OBS_MAX_ENEMIES * OBS_MAX_POWERS,
                e_pwr_amts  + si * OBS_MAX_ENEMIES * OBS_MAX_POWERS,
                cm_ptr,
                cand_src    + bc,
                cand_dst    + bc,
                cand_sem    + bc,
                cand_feats  + bc * OBS_CAND_F,
                env_act_ptr,
                is_macro    + si,
                do_priv ? (priv_globals   + si * PRIV_GLOBAL_F) : nullptr,
                do_priv ? (priv_tok_types + si * PRIV_MAX_TOKENS) : nullptr,
                do_priv ? (priv_tok_eids  + si * PRIV_MAX_TOKENS) : nullptr,
                do_priv ? (priv_tok_feats + si * PRIV_MAX_TOKENS * PRIV_TOK_F) : nullptr,
                v->enable_map_dag_v32 != 0
            );
            std::memcpy(v->cur_cand_masks.data() + bc, cm_ptr, OBS_MAX_CANDS);
        }
    });
}

STS2_API void e2e_v3_vec_step_batch(
    E2Ev3VectorEnv* v,
    const int32_t* cand_indices,
    float* globals, float* relic_bits,
    int32_t* act_types, int32_t* act_eids, float* act_feats,
    int32_t* deck_eids, uint8_t* deck_counts, uint8_t* deck_meta,
    int32_t* relic_eids,
    int16_t* p_pwr_ids, int16_t* p_pwr_amts,
    uint8_t* e_pwr_tok, int16_t* e_pwr_ids, int16_t* e_pwr_amts,
    uint8_t* cand_mask, int16_t* cand_src, int16_t* cand_dst, int16_t* cand_sem, float* cand_feats,
    uint8_t* is_macro,
    float* priv_globals, int32_t* priv_tok_types, int32_t* priv_tok_eids, float* priv_tok_feats,
    float* rewards_win, float* rewards_mile,
    uint8_t* dones, uint8_t* wons, uint8_t* was_practice, int8_t* prac_pool_id,
    uint8_t* combat_ended, float* combat_end_hp_frac,
    uint8_t* ep_act, uint8_t* ep_floor, int16_t* ep_hp,
    float* prac_hp_delta_frac, float* prac_enemy_stripped, uint8_t* prac_double_boss_win)
{
    const int n = static_cast<int>(v->envs.size());
    const bool do_priv = (v->emit_priv != 0 && priv_globals && priv_tok_types && priv_tok_eids && priv_tok_feats);

    int pool_counts[4] = {v->pools[0].count, v->pools[1].count, v->pools[2].count, v->pools[3].count};
    double active_w = 0.0;
    for (int p = 0; p < 4; ++p) if (pool_counts[p] > 0) active_w += E2Ev3VectorEnv::kPoolWeights[p];
    const double eff_prac_prob = (active_w > 0.0)
        ? (static_cast<double>(v->combat_practice_prob) * std::min(1.0, active_w / 0.25))
        : 0.0;

    const int n_probe_seeds = static_cast<int>(v->probe_seeds.size());
    const int n_bnd_seeds   = static_cast<int>(v->boundary_seeds.size());

    get_e2e_v3_pool().parallel_for(n, 64, [&](int s0, int e0) {
        for (int i = s0; i < e0; ++i) {
            RunState& r = v->envs[i];
            v->harvest_pool[i] = -1;
            v->harvest_is_fail[i] = 0;
            v->step_has_completed[i] = 0;
            v->step_done_seed[i] = 0;
            v->step_done_tier[i] = 0;
            v->step_done_won[i] = 0;
            v->step_used_probe_idx[i] = -1;
            v->step_used_bnd_idx[i] = -1;
            v->step_offered_cnt[i] = 0;
            v->step_picked_id[i] = 0;

            int c = std::clamp(cand_indices[i], 0, OBS_MAX_CANDS - 1);
            const size_t si = static_cast<size_t>(i);
            const size_t base_c = si * OBS_MAX_CANDS;
            if (!v->cur_cand_masks[base_c + c]) {
                c = 0;
                for (int k = 0; k < OBS_MAX_CANDS; ++k) {
                    if (v->cur_cand_masks[base_c + k]) { c = k; break; }
                }
            }
            int32_t env_act = v->cur_cand_env_acts[base_c + c];

            const uint8_t prev_phase = r.phase;
            const uint8_t prev_prac  = r.is_combat_practice;
            const uint8_t prev_tier  = v->env_seed_tier[i];
            const uint8_t prev_evc   = v->env_event_curric_bucket[i];
            const uint8_t prev_room_type = r.current_room_type;
            const int8_t  cur_pool   = v->practice_pool_id[i];
            v->step_was_hard_seed[i] = (!prev_prac && prev_tier > 0) ? 1 : 0;
            v->step_was_event_curric[i] = (!prev_prac && prev_evc > 0) ? 1 : 0;

            // v3.2 Online Card Offer/Pick tracking on real Full-Run card rewards
            if (!prev_prac && prev_phase == PHASE_CARD_REWARD && r.num_card_offers > 0 && !r.done) {
                const uint8_t noff = std::min<uint8_t>(r.num_card_offers, static_cast<uint8_t>(MAX_CARD_REWARD_OPTS));
                v->step_offered_cnt[i] = noff;
                uint16_t* obuf = v->step_offered_ids.data() + si * MAX_CARD_REWARD_OPTS;
                for (uint8_t oi = 0; oi < noff; ++oi) {
                    obuf[oi] = static_cast<uint16_t>(r.card_offers[oi].id);
                }
                int pick_idx = -1;
                if (env_act >= E2E_ACT_OPT_START && env_act < E2E_ACT_OPT_START + static_cast<int>(noff) && env_act != E2E_ACT_OPT_START + 4) {
                    pick_idx = env_act - E2E_ACT_OPT_START;
                } else if (env_act >= ACT_EXT_CARD_TAKE_START && env_act < ACT_EXT_CARD_TAKE_START + static_cast<int>(noff)) {
                    pick_idx = env_act - ACT_EXT_CARD_TAKE_START;
                }
                if (pick_idx >= 0 && pick_idx < static_cast<int>(noff)) {
                    v->step_picked_id[i] = static_cast<uint16_t>(r.card_offers[pick_idx].id);
                }
            }

            uint8_t l_found = 0;
            uint8_t l_ovr   = 0;
            if (v->lethal_assist_prob > 0.0f && v->combat_lethal_active[i] &&
                prev_phase == PHASE_COMBAT && !r.done && r.combat.choice.mode == CHOICE_NONE &&
                lethal_fast_plausible(r.combat)) {
                const int32_t l_act = search::solve_deterministic_lethal_1turn(r, v->lethal_max_expansions, 10);
                if (l_act > 0) {
                    l_found = 1;
                    if (l_act != env_act) {
                        env_act = l_act;
                        l_ovr = 1;
                    }
                }
            }
            v->last_lethal_found[i] = l_found;
            v->last_lethal_overridden[i] = l_ovr;

            RunState pre_cand;
            const bool may_enter_combat = (!prev_prac && (prev_phase == PHASE_MAP || prev_phase == PHASE_EVENT || prev_phase == PHASE_SHOP));
            if (may_enter_combat) {
                pre_cand = r;
            }

            const StepResult sres = run_step_ext(r, env_act);

            if (v->lethal_assist_prob > 0.0f) {
                if (r.phase == PHASE_COMBAT && !r.done && (prev_phase != PHASE_COMBAT || sres.combat_ended)) {
                    v->combat_lethal_active[i] = draw_lethal_active_bit(
                        v->seeds[i],
                        static_cast<uint64_t>(r.floor * 131 + r.boss_stage * 17 + r.combats_won_act * 7 + 3),
                        v->lethal_assist_prob);
                } else if (r.phase != PHASE_COMBAT || r.done) {
                    v->combat_lethal_active[i] = 0;
                }
            }

            if (may_enter_combat && r.phase == PHASE_COMBAT && !r.done) {
                if (prev_phase == PHASE_EVENT || prev_phase == PHASE_SHOP) {
                    // Preserve post-event-cost pre-combat HP/MaxHP/Gold/Potions/Deck (r.* reflects exact state before Turn 1)
                    pre_cand.hp = r.hp;
                    pre_cand.max_hp = r.max_hp;
                    pre_cand.gold = r.gold;
                    pre_cand.potion_slots = r.potion_slots;
                    pre_cand.potions_held = r.potions_held;
                    std::memcpy(pre_cand.potions, r.potions, sizeof(r.potions));
                    pre_cand.event_combat_tag = r.event_combat_tag;
                }
                v->pre_combat_snaps[i] = pre_cand;
                v->pre_combat_valid[i] = 1;
                v->pre_combat_act[i]   = r.act;
                uint8_t rk = (r.current_room_type == MPT_BOSS) ? 2 : ((r.current_room_type == MPT_ELITE) ? 1 : 0);
                v->pre_combat_rk[i]      = rk;
                v->pre_combat_enc[i]     = r.combat.extracted_enc_idx;
                v->pre_combat_ev_mode[i] = r.combat.event_combat_mode;

                if (r.act == 3 && rk == 2 && r.boss_stage == 0) {
                    v->harvest_pool[i] = 3;
                    v->harvest_is_fail[i] = 0;
                } else if (r.act == 2 && rk >= 1) {
                    v->harvest_pool[i] = 1;
                    v->harvest_is_fail[i] = 0;
                } else if (r.act == 3 && rk <= 1) {
                    v->harvest_pool[i] = 2;
                    v->harvest_is_fail[i] = 0;
                }
            }

            if (!prev_prac && r.done && !r.won && prev_phase == PHASE_COMBAT && v->pre_combat_valid[i]) {
                uint8_t pact = v->pre_combat_act[i];
                uint8_t prk  = v->pre_combat_rk[i];
                if (pact == 1) {
                    v->harvest_pool[i] = 0;
                    v->harvest_is_fail[i] = 1;
                } else if (pact == 2 && prk >= 1) {
                    v->harvest_pool[i] = 1;
                    v->harvest_is_fail[i] = 1;
                } else if (pact == 3 && prk <= 1) {
                    v->harvest_pool[i] = 2;
                    v->harvest_is_fail[i] = 1;
                } else if (pact == 3 && prk == 2) {
                    v->harvest_pool[i] = 3;
                    v->harvest_is_fail[i] = 1;
                }
            }

            float rew_m_final = sres.rew_mile;
            if (v->dense_reward_shaping && !prev_prac) {
                if (sres.combat_ended && sres.combat_won) {
                    if (prev_room_type == MPT_ELITE) {
                        rew_m_final += 0.08f; // SpireNet +0.02 scaled 4x to match Win=+4.0
                    }
                    const int16_t end_hp = sres.combat_end_hp;
                    const int16_t end_mhp = std::max<int16_t>(1, sres.combat_end_max_hp);
                    const float sf = std::clamp(
                        static_cast<float>(v->full_combat_start_hp[i]) /
                        static_cast<float>(std::max<int16_t>(1, v->full_combat_start_max_hp[i])),
                        0.0f, 1.0f);
                    const float ef = std::clamp(
                        static_cast<float>(std::max<int16_t>(0, end_hp)) / static_cast<float>(end_mhp),
                        0.0f, 1.0f);
                    const float df = ef - sf;
                    rew_m_final += (df < 0.0f) ? (0.40f * df) : (0.20f * df);
                }
                if (r.done && !r.won) {
                    rew_m_final -= 0.40f; // SpireNet -0.10 scaled 4x to match Win=+4.0
                }
            }
            if (!r.done && r.phase == PHASE_COMBAT && (prev_phase != PHASE_COMBAT || sres.combat_ended)) {
                v->full_combat_start_hp[i] = r.combat.player.hp;
                v->full_combat_start_max_hp[i] = std::max<int16_t>(1, r.combat.player.max_hp);
            }

            rewards_win[i]          = sres.rew_win;
            rewards_mile[i]         = rew_m_final;
            dones[i]                = r.done;
            wons[i]                 = r.won;
            was_practice[i]         = (prev_prac > 0) ? 1 : 0;
            prac_pool_id[i]         = cur_pool;
            combat_ended[i]         = sres.combat_ended;
            if (sres.combat_ended) {
                if (sres.combat_won) {
                    float mhp = static_cast<float>(std::max<int16_t>(1, r.max_hp));
                    combat_end_hp_frac[i] = std::clamp(static_cast<float>(r.hp) / mhp, 0.0f, 1.0f);
                } else {
                    combat_end_hp_frac[i] = 0.0f;
                }
            } else {
                combat_end_hp_frac[i] = -1.0f;
            }
            ep_act[i]               = r.max_act_reached;
            ep_floor[i]             = r.floor;
            ep_hp[i]                = r.hp;
            prac_hp_delta_frac[i]   = 0.0f;
            prac_enemy_stripped[i]  = 0.0f;
            prac_double_boss_win[i] = 0;

            if (r.done && prev_prac > 0) {
                float start_frac = static_cast<float>(v->practice_start_hp[i]) /
                                   static_cast<float>(std::max<int16_t>(1, v->practice_start_max_hp[i]));
                float end_frac = r.won
                    ? (static_cast<float>(r.hp) / static_cast<float>(std::max<int16_t>(1, r.max_hp)))
                    : 0.0f;
                prac_hp_delta_frac[i] = end_frac - start_frac;

                if (r.won) {
                    prac_enemy_stripped[i] = 1.0f;
                    if (cur_pool == 3) {
                        prac_double_boss_win[i] = 1;
                    } else {
                        RunState& pc = v->post_combat_states[i];
                        pc = r;
                        pc.done = 0;
                        pc.won = 0;
                        pc.is_combat_practice = 0;
                        advance_post_combat_map_node_v3(pc, v->practice_from_event[i]);
                    }
                } else {
                    float pct = compute_enemy_dmg_pct(r.combat);
                    if (cur_pool == 3) {
                        prac_enemy_stripped[i] = (r.boss_stage == 0) ? (0.5f * pct) : (0.5f + 0.5f * pct);
                    } else {
                        prac_enemy_stripped[i] = pct;
                    }
                }
            }

            // v3.2 Stage completed real Full-Run deck (for DOMiNO) and failed seed (for Hard-Seed Replay)
            if (r.done && !prev_prac) {
                auto& rec = v->step_completed[i];
                rec.env_idx = i;
                rec.z = v->env_z[i];
                rec.won = r.won;
                uint8_t dlen = 0;
                for (int di = 0; di < r.deck_count && dlen < 64; ++di) {
                    if (is_draftable_deck_card_v32(r.deck[di])) {
                        rec.cards[dlen++] = static_cast<uint16_t>(r.deck[di].id);
                    }
                }
                rec.deck_len = dlen;
                v->step_has_completed[i] = 1;
                if (v->env_run_seed[i] != 0 && prev_evc == 0) {
                    v->step_done_seed[i] = v->env_run_seed[i];
                    v->step_done_tier[i] = prev_tier;
                    v->step_done_won[i]  = r.won ? 1 : 0;
                }
            }

            if (r.done && v->auto_reset) {
                uint64_t sd = Rng::splitmix64(v->seeds[i]);
                bool spawn_prac = false;
                if (eff_prac_prob > 0.0) {
                    double u = static_cast<double>(sd >> 11) * (1.0 / 9007199254740992.0);
                    spawn_prac = (u < eff_prac_prob);
                }
                if (spawn_prac) {
                    uint64_t sd2 = Rng::splitmix64(v->seeds[i]);
                    double u2 = static_cast<double>(sd2 >> 11) * (1.0 / 9007199254740992.0) * active_w;
                    int chosen_p = 0;
                    double acc = 0.0;
                    for (int p = 0; p < 4; ++p) {
                        if (pool_counts[p] <= 0) continue;
                        acc += E2Ev3VectorEnv::kPoolWeights[p];
                        chosen_p = p;
                        if (u2 <= acc) break;
                    }
                    v->env_seed_tier[i] = 0;
                    v->env_event_curric_bucket[i] = 0;
                    spawn_from_pool_v3(*v, i, chosen_p, sd);
                } else {
                    uint64_t run_sd = sd;
                    uint8_t new_tier = 0;
                    if (v->hard_seed_prob > 0.0f && (n_bnd_seeds > 0 || n_probe_seeds > 0)) {
                        uint64_t hs_tmp = sd ^ 0x3C6EF372FE94F82BULL;
                        const double uhs = static_cast<double>(Rng::splitmix64(hs_tmp) >> 11) * (1.0 / 9007199254740992.0);
                        if (uhs < static_cast<double>(v->hard_seed_prob)) {
                            bool pick_bnd = false;
                            if (n_bnd_seeds > 0 && n_probe_seeds > 0) {
                                const double ub = static_cast<double>(Rng::splitmix64(hs_tmp) >> 11) * (1.0 / 9007199254740992.0);
                                pick_bnd = (ub < 0.65);
                            } else {
                                pick_bnd = (n_bnd_seeds > 0);
                            }
                            if (pick_bnd) {
                                const int bidx = static_cast<int>(Rng::splitmix64(hs_tmp) % static_cast<uint64_t>(n_bnd_seeds));
                                if (v->boundary_seeds[bidx].retries > 0 && v->boundary_seeds[bidx].seed != 0) {
                                    run_sd = v->boundary_seeds[bidx].seed;
                                    new_tier = 2;
                                    v->step_used_bnd_idx[i] = bidx;
                                }
                            } else {
                                const int pidx = static_cast<int>(Rng::splitmix64(hs_tmp) % static_cast<uint64_t>(n_probe_seeds));
                                if (v->probe_seeds[pidx].retries > 0 && v->probe_seeds[pidx].seed != 0) {
                                    run_sd = v->probe_seeds[pidx].seed;
                                    new_tier = 1;
                                    v->step_used_probe_idx[i] = pidx;
                                }
                            }
                        }
                    }
                    const uint8_t z_new = sample_domino_z_v32(*v, sd);
                    uint8_t new_evc = 0;
                    if (new_tier == 0 && v->event_curric_prob > 0.0f) {
                        uint64_t evc_tmp = sd ^ 0x517CC1B727220A95ULL;
                        const double uevc = static_cast<double>(Rng::splitmix64(evc_tmp) >> 11) * (1.0 / 9007199254740992.0);
                        if (uevc < static_cast<double>(v->event_curric_prob)) {
                            new_evc = static_cast<uint8_t>(1 + (Rng::splitmix64(evc_tmp) % 4ULL));
                        }
                    }
                    v->env_z[i] = z_new;
                    v->env_run_seed[i] = run_sd;
                    v->env_seed_tier[i] = new_tier;
                    v->env_event_curric_bucket[i] = new_evc;
                    run_reset(r, run_sd, v->ascension, v->warmup_inject_prob, resolve_env_character(v->character_mode, run_sd), v->enable_allow_cross_class != 0, new_evc);
                    maybe_apply_card_bans(*v, r, sd, z_new);
                    v->practice_pool_id[i] = -1;
                    v->practice_from_event[i] = 0;
                    v->pre_combat_valid[i] = 0;
                }
            }

            uint8_t* cm_ptr = cand_mask + base_c;
            int32_t* env_act_ptr = v->cur_cand_env_acts.data() + base_c;
            encode_obs(
                r,
                globals     + si * OBS_GLOBAL_F,
                relic_bits  + si * OBS_RELIC_BITS,
                act_types   + si * OBS_MAX_ACTIVE,
                act_eids    + si * OBS_MAX_ACTIVE,
                act_feats   + si * OBS_MAX_ACTIVE * OBS_TOKEN_F,
                deck_eids   + si * OBS_MAX_DECK_BAG,
                deck_counts + si * OBS_MAX_DECK_BAG * 3,
                deck_meta   + si * OBS_MAX_DECK_BAG * 2,
                relic_eids  + si * OBS_MAX_RELIC_BAG,
                p_pwr_ids   + si * OBS_MAX_POWERS,
                p_pwr_amts  + si * OBS_MAX_POWERS,
                e_pwr_tok   + si * OBS_MAX_ENEMIES,
                e_pwr_ids   + si * OBS_MAX_ENEMIES * OBS_MAX_POWERS,
                e_pwr_amts  + si * OBS_MAX_ENEMIES * OBS_MAX_POWERS,
                cm_ptr,
                cand_src    + base_c,
                cand_dst    + base_c,
                cand_sem    + base_c,
                cand_feats  + base_c * OBS_CAND_F,
                env_act_ptr,
                is_macro    + si,
                do_priv ? (priv_globals   + si * PRIV_GLOBAL_F) : nullptr,
                do_priv ? (priv_tok_types + si * PRIV_MAX_TOKENS) : nullptr,
                do_priv ? (priv_tok_eids  + si * PRIV_MAX_TOKENS) : nullptr,
                do_priv ? (priv_tok_feats + si * PRIV_MAX_TOKENS * PRIV_TOK_F) : nullptr,
                v->enable_map_dag_v32 != 0
            );
            std::memcpy(v->cur_cand_masks.data() + base_c, cm_ptr, OBS_MAX_CANDS);
        }
    });

    for (int i = 0; i < n; ++i) {
        int8_t hp = v->harvest_pool[i];
        if (hp >= 0 && hp < 4 && v->pre_combat_snaps[i].ascension == v->ascension) {
            v->pools[hp].push(
                v->pre_combat_snaps[i], v->pre_combat_rk[i], v->pre_combat_enc[i],
                v->harvest_is_fail[i], v->pre_combat_ev_mode[i]);
        }
        // v3.2 Fold lock-free staged pick stats, completed runs, and failed seeds
        const uint8_t noff = v->step_offered_cnt[i];
        if (noff > 0) {
            const uint16_t* obuf = v->step_offered_ids.data() + static_cast<size_t>(i) * MAX_CARD_REWARD_OPTS;
            for (uint8_t oi = 0; oi < noff; ++oi) {
                const uint16_t cid = obuf[oi];
                if (cid > 0 && cid < NUM_CARDS) v->card_offered_total[cid]++;
            }
            const uint16_t pid = v->step_picked_id[i];
            if (pid > 0 && pid < NUM_CARDS) v->card_picked_total[pid]++;
        }
        if (v->step_has_completed[i]) {
            if (v->completed_runs.size() < 4096) {
                v->completed_runs.push_back(v->step_completed[i]);
            }
        }
        const int32_t upi = v->step_used_probe_idx[i];
        if (upi >= 0 && upi < static_cast<int32_t>(v->probe_seeds.size())) {
            if (v->probe_seeds[upi].retries > 0) v->probe_seeds[upi].retries--;
        }
        const int32_t ubi = v->step_used_bnd_idx[i];
        if (ubi >= 0 && ubi < static_cast<int32_t>(v->boundary_seeds.size())) {
            if (v->boundary_seeds[ubi].retries > 0) v->boundary_seeds[ubi].retries--;
        }
        const uint64_t dsd = v->step_done_seed[i];
        if (dsd != 0) {
            const uint8_t dtier = v->step_done_tier[i];
            const uint8_t dwon  = v->step_done_won[i];
            if (dtier == 0) {
                if (dwon) {
                    v->hs_fresh_wins++;
                } else {
                    v->hs_fresh_losses++;
                    if (v->hard_seed_probe_retries > 0) {
                        if (static_cast<int>(v->probe_seeds.size()) < E2Ev3VectorEnv::kProbeSeedCap) {
                            v->probe_seeds.push_back({dsd, v->hard_seed_probe_retries});
                        } else {
                            v->probe_seeds[v->probe_seed_head] = {dsd, v->hard_seed_probe_retries};
                            v->probe_seed_head = (v->probe_seed_head + 1) % E2Ev3VectorEnv::kProbeSeedCap;
                        }
                    }
                }
            } else if (dtier == 1) {
                if (dwon) {
                    v->hs_probe_wins++;
                    // Certified solvable boundary seed (0 < p < 1): promote once to boundary_seeds!
                    if (v->hard_seed_boundary_retries > 0) {
                        bool dup = false;
                        const int bsz = static_cast<int>(v->boundary_seeds.size());
                        for (int bk = std::max(0, bsz - 64); bk < bsz; ++bk) {
                            if (v->boundary_seeds[bk].seed == dsd) { dup = true; break; }
                        }
                        if (!dup) {
                            if (bsz < E2Ev3VectorEnv::kBoundarySeedCap) {
                                v->boundary_seeds.push_back({dsd, v->hard_seed_boundary_retries});
                            } else {
                                v->boundary_seeds[v->bnd_seed_head] = {dsd, v->hard_seed_boundary_retries};
                                v->bnd_seed_head = (v->bnd_seed_head + 1) % E2Ev3VectorEnv::kBoundarySeedCap;
                            }
                        }
                    }
                } else {
                    v->hs_probe_losses++;
                }
            } else {
                if (dwon) v->hs_bnd_wins++;
                else      v->hs_bnd_losses++;
            }
        }
    }
    // Compact exhausted entries (retries == 0) so every pool slot is 100% active on next step!
    auto compact_pool = [](std::vector<E2Ev3VectorEnv::SeedPoolEntry>& pool, int& head) {
        size_t w = 0;
        for (size_t r_idx = 0; r_idx < pool.size(); ++r_idx) {
            if (pool[r_idx].retries > 0 && pool[r_idx].seed != 0) {
                if (w != r_idx) pool[w] = pool[r_idx];
                ++w;
            }
        }
        pool.resize(w);
        if (w == 0) head = 0;
        else if (head >= static_cast<int>(w)) head %= static_cast<int>(w);
    };
    compact_pool(v->probe_seeds, v->probe_seed_head);
    compact_pool(v->boundary_seeds, v->bnd_seed_head);

    if (v->combat_practice_prob > 0.0f && n > 0 &&
        (v->pools[1].count < 256 || v->pools[2].count < 256 || v->pools[3].count < 256)) {
        int added = 0;
        const int max_chk = std::min(n, 128);
        for (int k = 0; k < max_chk && added < 8; ++k) {
            int idx = v->passive_cursor;
            v->passive_cursor = (v->passive_cursor + 1) % n;
            const RunState& r = v->envs[idx];
            if (!r.done && !r.is_combat_practice && r.phase == PHASE_MAP && r.hp > 15) {
                if (r.act == 2 && r.map.cur_row >= 5 && v->pools[1].count < 256) {
                    const uint8_t rk = (r.map.cur_row >= r.map.boss_row() - 2) ? 2 : 1;
                    v->pools[1].push(r, rk, 0, 0);
                    added++;
                } else if (r.act == 3) {
                    if (r.map.cur_row >= 1 && r.map.cur_row < r.map.boss_row() - 1 && v->pools[2].count < 256) {
                        const uint8_t rk = (r.map.cur_row >= 5) ? 1 : 0;
                        v->pools[2].push(r, rk, 0, 0);
                        added++;
                    }
                    if (r.map.cur_row >= r.map.boss_row() - 2 && v->pools[3].count < 256) {
                        v->pools[3].push(r, 2, 0, 0);
                        added++;
                    }
                }
            }
        }
    }
}

STS2_API void e2e_v3_vec_get_post_combat_obs(
    E2Ev3VectorEnv* v,
    const int32_t* indices, int32_t count,
    float* globals, float* relic_bits,
    int32_t* act_types, int32_t* act_eids, float* act_feats,
    int32_t* deck_eids, uint8_t* deck_counts, uint8_t* deck_meta,
    int32_t* relic_eids,
    int16_t* p_pwr_ids, int16_t* p_pwr_amts,
    uint8_t* e_pwr_tok, int16_t* e_pwr_ids, int16_t* e_pwr_amts,
    uint8_t* cand_mask, int16_t* cand_src, int16_t* cand_dst, int16_t* cand_sem, float* cand_feats,
    uint8_t* is_macro)
{
    if (!v || !indices || count <= 0) return;
    const int n = static_cast<int>(v->post_combat_states.size());
    int32_t dummy_env_acts[OBS_MAX_CANDS];
    for (int k = 0; k < count; ++k) {
        int idx = indices[k];
        if (idx < 0 || idx >= n) continue;
        const size_t sk = static_cast<size_t>(k);
        const size_t bc = sk * OBS_MAX_CANDS;
        encode_obs(
            v->post_combat_states[idx],
            globals     + sk * OBS_GLOBAL_F,
            relic_bits  + sk * OBS_RELIC_BITS,
            act_types   + sk * OBS_MAX_ACTIVE,
            act_eids    + sk * OBS_MAX_ACTIVE,
            act_feats   + sk * OBS_MAX_ACTIVE * OBS_TOKEN_F,
            deck_eids   + sk * OBS_MAX_DECK_BAG,
            deck_counts + sk * OBS_MAX_DECK_BAG * 3,
            deck_meta   + sk * OBS_MAX_DECK_BAG * 2,
            relic_eids  + sk * OBS_MAX_RELIC_BAG,
            p_pwr_ids   + sk * OBS_MAX_POWERS,
            p_pwr_amts  + sk * OBS_MAX_POWERS,
            e_pwr_tok   + sk * OBS_MAX_ENEMIES,
            e_pwr_ids   + sk * OBS_MAX_ENEMIES * OBS_MAX_POWERS,
            e_pwr_amts  + sk * OBS_MAX_ENEMIES * OBS_MAX_POWERS,
            cand_mask   + bc,
            cand_src    + bc,
            cand_dst    + bc,
            cand_sem    + bc,
            cand_feats  + bc * OBS_CAND_F,
            dummy_env_acts,
            is_macro    + sk,
            nullptr, nullptr, nullptr, nullptr,
            v->enable_map_dag_v32 != 0
        );
    }
}

// ============================================================================
// E2E v3.2 Diversity / Combo-Practice / Auto-Ban / Hard-Seed / Map-DAG C APIs
// ============================================================================

STS2_API void e2e_v3_vec_set_map_dag_v32(E2Ev3VectorEnv* v, int32_t enabled) {
    if (!v) return;
    v->enable_map_dag_v32 = enabled ? 1 : 0;
}

STS2_API void e2e_v3_vec_set_allow_cross_class(E2Ev3VectorEnv* v, int32_t enabled) {
    if (!v) return;
    v->enable_allow_cross_class = enabled ? 1 : 0;
    for (auto& env : v->envs) {
        env.allow_cross_class = v->enable_allow_cross_class;
    }
}

STS2_API void e2e_v3_vec_set_domino(
    E2Ev3VectorEnv* v,
    const float* z_probs,
    int32_t z_count,
    float sym_drop_prob,
    const int32_t* sym_drop_pool,
    int32_t sym_drop_n)
{
    if (!v) return;
    const int k = std::clamp<int>(z_count, 1, E2Ev3VectorEnv::MAX_Z);
    v->z_count = static_cast<uint8_t>(k);
    float sum = 0.0f;
    for (int i = 0; i < k; ++i) {
        v->z_probs[i] = (z_probs && z_probs[i] > 0.0f) ? z_probs[i] : 0.0f;
        sum += v->z_probs[i];
    }
    if (sum <= 1e-8f) {
        v->z_probs[0] = 1.0f;
        for (int i = 1; i < k; ++i) v->z_probs[i] = 0.0f;
    } else {
        for (int i = 0; i < k; ++i) v->z_probs[i] /= sum;
    }
    for (int i = k; i < E2Ev3VectorEnv::MAX_Z; ++i) v->z_probs[i] = 0.0f;
    v->z_sym_drop_prob = std::clamp(sym_drop_prob, 0.0f, 0.50f);
    int cnt = 0;
    if (sym_drop_pool && sym_drop_n > 0) {
        const int lim = std::min<int>(sym_drop_n, 64);
        for (int i = 0; i < lim; ++i) {
            if (sym_drop_pool[i] > 0 && sym_drop_pool[i] < NUM_CARDS) {
                v->z_sym_drop_pool[cnt++] = static_cast<CardId>(sym_drop_pool[i]);
            }
        }
    }
    v->z_sym_drop_count = static_cast<uint8_t>(cnt);
}

STS2_API void e2e_v3_vec_get_env_z(const E2Ev3VectorEnv* v, uint8_t* out_z) {
    if (!v || !out_z) return;
    std::memcpy(out_z, v->env_z.data(), v->env_z.size());
}

STS2_API void e2e_v3_vec_set_auto_ban(
    E2Ev3VectorEnv* v,
    float prob,
    const int32_t* card_ids,
    const float* weights,
    int32_t n_cards,
    int32_t ban_k)
{
    if (!v) return;
    v->auto_ban_prob = std::clamp(prob, 0.0f, 1.0f);
    v->auto_ban_k = static_cast<uint8_t>(std::clamp<int>(ban_k, 0, RunState::MAX_BANNED_CARDS));
    int cnt = 0;
    if (card_ids && weights && n_cards > 0) {
        const int lim = std::min<int>(n_cards, E2Ev3VectorEnv::MAX_AUTO_BAN_POOL);
        for (int i = 0; i < lim; ++i) {
            if (card_ids[i] > 0 && card_ids[i] < NUM_CARDS && weights[i] > 0.0f) {
                v->auto_ban_cards[cnt] = static_cast<CardId>(card_ids[i]);
                v->auto_ban_weights[cnt] = weights[i];
                cnt++;
            }
        }
    }
    v->auto_ban_n = static_cast<uint8_t>(cnt);
}

STS2_API void e2e_v3_vec_set_combo_packs(
    E2Ev3VectorEnv* v,
    float prob,
    const int32_t* flat_pack_ids,
    const int32_t* pack_sizes,
    int32_t n_packs,
    const int32_t* crutch_ids,
    int32_t n_crutches)
{
    if (!v) return;
    v->combo_prac_prob = std::clamp(prob, 0.0f, 0.50f);
    int p_out = 0;
    int off = 0;
    if (flat_pack_ids && pack_sizes && n_packs > 0) {
        const int plim = std::min<int>(n_packs, E2Ev3VectorEnv::MAX_COMBO_PACKS);
        for (int p = 0; p < plim; ++p) {
            const int psz = std::max(0, pack_sizes[p]);
            int cnt = 0;
            for (int k = 0; k < psz; ++k) {
                const int32_t cid = flat_pack_ids[off + k];
                if (cid > 0 && cid < NUM_CARDS && cnt < E2Ev3VectorEnv::MAX_PACK_CARDS) {
                    v->combo_packs[p_out][cnt++] = static_cast<CardId>(cid);
                }
            }
            off += psz;
            if (cnt > 0) {
                v->combo_pack_sizes[p_out] = static_cast<uint8_t>(cnt);
                p_out++;
            }
        }
    }
    v->combo_pack_count = static_cast<uint8_t>(p_out);
    int c_out = 0;
    if (crutch_ids && n_crutches > 0) {
        const int clim = std::min<int>(n_crutches, E2Ev3VectorEnv::MAX_CRUTCH_CARDS);
        for (int i = 0; i < clim; ++i) {
            if (crutch_ids[i] > 0 && crutch_ids[i] < NUM_CARDS) {
                v->crutch_cards[c_out++] = static_cast<CardId>(crutch_ids[i]);
            }
        }
    }
    v->crutch_count = static_cast<uint8_t>(c_out);
}

STS2_API void e2e_v3_vec_set_hard_seed(E2Ev3VectorEnv* v, float prob, int32_t max_retries) {
    if (!v) return;
    v->hard_seed_prob = std::clamp(prob, 0.0f, 0.75f);
    v->hard_seed_probe_retries = static_cast<uint8_t>(std::clamp(max_retries, 0, 8));
}

STS2_API void e2e_v3_vec_set_hard_seed_v4(
    E2Ev3VectorEnv* v, float prob, int32_t probe_retries, int32_t boundary_retries)
{
    if (!v) return;
    v->hard_seed_prob = std::clamp(prob, 0.0f, 0.75f);
    v->hard_seed_probe_retries = static_cast<uint8_t>(std::clamp(probe_retries, 0, 8));
    v->hard_seed_boundary_retries = static_cast<uint8_t>(std::clamp(boundary_retries, 0, 12));
}

STS2_API void e2e_v3_vec_get_last_hard_seed_flags(const E2Ev3VectorEnv* v, uint8_t* out_was_hard) {
    if (!v || !out_was_hard) return;
    std::memcpy(out_was_hard, v->step_was_hard_seed.data(), v->step_was_hard_seed.size());
}

STS2_API void e2e_v3_vec_set_event_curric(E2Ev3VectorEnv* v, float prob) {
    if (!v) return;
    v->event_curric_prob = std::clamp(prob, 0.0f, 1.0f);
}

STS2_API void e2e_v3_vec_get_last_event_curric_flags(const E2Ev3VectorEnv* v, uint8_t* out_was_evc) {
    if (!v || !out_was_evc) return;
    std::memcpy(out_was_evc, v->step_was_event_curric.data(), v->step_was_event_curric.size());
}

STS2_API void e2e_v3_vec_get_hard_seed_stats(const E2Ev3VectorEnv* v, int64_t* out_stats_8) {
    if (!v || !out_stats_8) return;
    out_stats_8[0] = static_cast<int64_t>(v->probe_seeds.size());
    out_stats_8[1] = static_cast<int64_t>(v->boundary_seeds.size());
    out_stats_8[2] = static_cast<int64_t>(v->hs_fresh_wins);
    out_stats_8[3] = static_cast<int64_t>(v->hs_fresh_losses);
    out_stats_8[4] = static_cast<int64_t>(v->hs_probe_wins);
    out_stats_8[5] = static_cast<int64_t>(v->hs_probe_losses);
    out_stats_8[6] = static_cast<int64_t>(v->hs_bnd_wins);
    out_stats_8[7] = static_cast<int64_t>(v->hs_bnd_losses);
}

STS2_API int32_t e2e_v3_vec_drain_completed_runs(
    E2Ev3VectorEnv* v,
    int32_t* out_env_idx,
    uint8_t* out_z,
    uint8_t* out_won,
    uint8_t* out_deck_len,
    uint16_t* out_cards_flat64,
    int32_t max_runs)
{
    if (!v || max_runs <= 0) return 0;
    const int32_t cnt = std::min<int32_t>(static_cast<int32_t>(v->completed_runs.size()), max_runs);
    for (int32_t k = 0; k < cnt; ++k) {
        const auto& rec = v->completed_runs[k];
        if (out_env_idx) out_env_idx[k] = rec.env_idx;
        if (out_z) out_z[k] = rec.z;
        if (out_won) out_won[k] = rec.won;
        if (out_deck_len) out_deck_len[k] = rec.deck_len;
        if (out_cards_flat64) std::memcpy(out_cards_flat64 + static_cast<size_t>(k) * 64, rec.cards, sizeof(uint16_t) * 64);
    }
    v->completed_runs.clear();
    return cnt;
}

STS2_API void e2e_v3_vec_drain_pick_stats(
    E2Ev3VectorEnv* v,
    uint64_t* out_offered,
    uint64_t* out_picked,
    int32_t vocab_sz)
{
    if (!v || vocab_sz <= 0) return;
    const int lim = std::min<int>(vocab_sz, NUM_CARDS);
    if (out_offered) std::memcpy(out_offered, v->card_offered_total, sizeof(uint64_t) * lim);
    if (out_picked)  std::memcpy(out_picked,  v->card_picked_total,  sizeof(uint64_t) * lim);
    std::memset(v->card_offered_total, 0, sizeof(v->card_offered_total));
    std::memset(v->card_picked_total,  0, sizeof(v->card_picked_total));
}

STS2_API void e2e_v3_get_pool_stats(E2Ev3VectorEnv* v, int32_t* out_counts4, int32_t* out_fail_counts4) {
    if (!v) return;
    for (int p = 0; p < 4; ++p) {
        if (out_counts4) out_counts4[p] = v->pools[p].count;
        if (out_fail_counts4) out_fail_counts4[p] = v->pools[p].fail_count;
    }
}

STS2_API void e2e_v3_vec_get_mcts_meta(
    const E2Ev3VectorEnv* v,
    uint8_t* out_is_full_cbt,
    uint8_t* out_num_legal,
    uint8_t* out_act,
    uint8_t* out_rk)
{
    if (!v) return;
    const int n = static_cast<int>(v->envs.size());
    for (int i = 0; i < n; ++i) {
        const RunState& r = v->envs[i];
        const uint8_t is_fc = (!r.done && r.phase == PHASE_COMBAT && v->practice_pool_id[i] < 0) ? 1 : 0;
        if (out_is_full_cbt) out_is_full_cbt[i] = is_fc;
        if (out_act) out_act[i] = r.act;
        if (out_rk) out_rk[i] = sts2::search::room_kind_of(r);
        if (out_num_legal) {
            if (!is_fc) {
                out_num_legal[i] = 0;
            } else {
                const uint8_t* mk = v->cur_cand_masks.data() + static_cast<size_t>(i) * OBS_MAX_CANDS;
                int cnt = 0;
                for (int c = 0; c < OBS_MAX_CANDS; ++c) cnt += (mk[c] != 0);
                out_num_legal[i] = static_cast<uint8_t>(cnt);
            }
        }
    }
}

// ============================================================================
// Unit-Test & Permutation / Power / No-S/L Verification Hooks
// ============================================================================

STS2_API void e2e_v3_test_setup_combat_with_powers(E2Ev3VectorEnv* v, int32_t idx, int32_t enc_idx) {
    if (!v || idx < 0 || idx >= static_cast<int32_t>(v->envs.size())) return;
    RunState& r = v->envs[idx];
    run_reset(r, 12345 + idx, 10, 0.0f);
    run_add_card(r, CardId::POMMEL_STRIKE, 1);
    run_add_card(r, CardId::SHRUG_IT_OFF, 0);
    run_add_card(r, CardId::UPPERCUT, 0);
    run_add_card(r, CardId::THUNDERCLAP, 0);
    r.potions[0] = PotionId::FIRE_POTION;
    r.potions[1] = PotionId::BLOCK_POTION;
    run_recount_potions(r);
    start_run_combat(r, enc_idx, 0);

    // Attach rare / non-hardcoded powers (beyond the 32 v2 hardcoded globals!) to BOTH Player and Enemies!
    r.combat.player.powers.set(PowerId::STRENGTH_POWER, 3);
    r.combat.player.powers.set(PowerId::CONFUSED_POWER, 1);
    r.combat.player.powers.set(PowerId::BLUR_POWER, 2);
    r.combat.player.powers.set(PowerId::AFTERIMAGE_POWER, 4);
    for (int ei = 0; ei < r.combat.num_enemies && ei < MAX_ENEMIES; ++ei) {
        if (!r.combat.enemies[ei].alive) continue;
        r.combat.enemies[ei].powers.set(PowerId::STRENGTH_POWER, static_cast<int16_t>(ei + 1));
        r.combat.enemies[ei].powers.set(PowerId::CURL_UP_POWER, static_cast<int16_t>(5 + ei * 2));
        r.combat.enemies[ei].powers.set(PowerId::CURIOUS_POWER, static_cast<int16_t>(2 + ei));
    }
}

STS2_API void e2e_v3_test_reverse_hand(E2Ev3VectorEnv* v, int32_t idx) {
    if (!v || idx < 0 || idx >= static_cast<int32_t>(v->envs.size())) return;
    auto& h = v->envs[idx].combat.player.hand;
    std::reverse(h.cards, h.cards + h.count);
}

STS2_API void e2e_v3_test_reverse_enemies(E2Ev3VectorEnv* v, int32_t idx) {
    if (!v || idx < 0 || idx >= static_cast<int32_t>(v->envs.size())) return;
    auto& s = v->envs[idx].combat;
    std::reverse(s.enemies, s.enemies + s.num_enemies);
}

STS2_API void e2e_v3_test_reverse_powers(E2Ev3VectorEnv* v, int32_t idx) {
    if (!v || idx < 0 || idx >= static_cast<int32_t>(v->envs.size())) return;
    auto& s = v->envs[idx].combat;
    std::reverse(s.player.powers.slots, s.player.powers.slots + s.player.powers.count);
    for (int ei = 0; ei < s.num_enemies && ei < MAX_ENEMIES; ++ei) {
        std::reverse(s.enemies[ei].powers.slots, s.enemies[ei].powers.slots + s.enemies[ei].powers.count);
    }
}

STS2_API void e2e_v3_test_reverse_relics_and_shuffle_piles(E2Ev3VectorEnv* v, int32_t idx, uint64_t seed) {
    if (!v || idx < 0 || idx >= static_cast<int32_t>(v->envs.size())) return;
    RunState& r = v->envs[idx];
    std::reverse(r.relic_ids, r.relic_ids + r.num_relics);
    std::reverse(r.deck, r.deck + r.deck_count);
    Rng rng(seed);
    auto shuf_pile = [&](CardPile<MAX_PILE>& p) {
        for (int i = static_cast<int>(p.count) - 1; i > 0; --i) {
            int j = static_cast<int>(rng.next_int(i + 1));
            std::swap(p.cards[i], p.cards[j]);
        }
    };
    shuf_pile(r.combat.player.draw);
    shuf_pile(r.combat.player.discard);
    shuf_pile(r.combat.player.exhaust);
}

STS2_API void e2e_v3_test_setup_card_reward(E2Ev3VectorEnv* v, int32_t idx) {
    if (!v || idx < 0 || idx >= static_cast<int32_t>(v->envs.size())) return;
    RunState& r = v->envs[idx];
    run_reset(r, 777 + idx, 10, 0.0f);
    r.phase = PHASE_CARD_REWARD;
    r.num_card_offers = 3;
    r.card_offers[0] = {CardId::POMMEL_STRIKE, 0, 0, 0, 0};
    r.card_offers[1] = {CardId::DEMON_FORM, 1, 0, 0, 0};
    r.card_offers[2] = {CardId::FEED, 0, 0, 0, 0};
}

STS2_API void e2e_v3_test_reverse_offers(E2Ev3VectorEnv* v, int32_t idx) {
    if (!v || idx < 0 || idx >= static_cast<int32_t>(v->envs.size())) return;
    RunState& r = v->envs[idx];
    if (r.phase == PHASE_CARD_REWARD && r.num_card_offers > 1) {
        std::reverse(r.card_offers, r.card_offers + r.num_card_offers);
    }
}


} // extern "C"
