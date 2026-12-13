#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <set>
#include <vector>
#include "sts2/env/vec_env.hpp"

using namespace sts2;

struct ObsPack {
    float globals[OBS_GLOBAL_F];
    float rbits[OBS_RELIC_BITS];
    int32_t at[OBS_MAX_ACTIVE], ae[OBS_MAX_ACTIVE];
    float af[OBS_MAX_ACTIVE * OBS_TOKEN_F];
    int32_t de[OBS_MAX_DECK_BAG], re[OBS_MAX_RELIC_BAG];
    uint8_t dc[OBS_MAX_DECK_BAG * 3], dm[OBS_MAX_DECK_BAG * 2];
    int16_t pids[OBS_MAX_POWERS], pamts[OBS_MAX_POWERS];
    uint8_t etok[OBS_MAX_ENEMIES];
    int16_t eids[OBS_MAX_ENEMIES * OBS_MAX_POWERS], eamts[OBS_MAX_ENEMIES * OBS_MAX_POWERS];
    uint8_t cm[OBS_MAX_CANDS];
    int16_t cs[OBS_MAX_CANDS], cd[OBS_MAX_CANDS], ct[OBS_MAX_CANDS];
    float cf[OBS_MAX_CANDS * OBS_CAND_F];
    int32_t ca[OBS_MAX_CANDS];
    uint8_t is_m = 0;

    void encode(const RunState& r) {
        encode_obs(r, globals, rbits, at, ae, af, de, dc, dm, re,
                   pids, pamts, etok, eids, eamts,
                   cm, cs, cd, ct, cf, ca, &is_m,
                   nullptr, nullptr, nullptr, nullptr, true);
    }
    int count_cands() const {
        int n = 0;
        for (int i = 0; i < OBS_MAX_CANDS; ++i) if (cm[i]) n++;
        return n;
    }
    int find_cand_act(int32_t env_act) const {
        for (int i = 0; i < OBS_MAX_CANDS; ++i) if (cm[i] && ca[i] == env_act) return i;
        return -1;
    }
};

static bool card_in_class_pool(CardId id, uint8_t ch) {
    auto in_arr = [&](const CardId* arr, int n) {
        for (int i = 0; i < n; ++i) if (arr[i] == id) return true;
        return false;
    };
    if (ch == CHAR_IRONCLAD) return in_arr(kDraftIcCommon, kNum_kDraftIcCommon) || in_arr(kDraftIcUncommon, kNum_kDraftIcUncommon) || in_arr(kDraftIcRare, kNum_kDraftIcRare);
    if (ch == CHAR_SILENT)   return in_arr(kDraftSilCommon, kNum_kDraftSilCommon) || in_arr(kDraftSilUncommon, kNum_kDraftSilUncommon) || in_arr(kDraftSilRare, kNum_kDraftSilRare);
    if (ch == CHAR_FOOL)     return in_arr(kDraftFoolCommon, kNum_kDraftFoolCommon) || in_arr(kDraftFoolUncommon, kNum_kDraftFoolUncommon) || in_arr(kDraftFoolRare, kNum_kDraftFoolRare);
    if (ch == CHAR_NECROBINDER) return in_arr(kDraftNecroCommon, kNum_kDraftNecroCommon) || in_arr(kDraftNecroUncommon, kNum_kDraftNecroUncommon) || in_arr(kDraftNecroRare, kNum_kDraftNecroRare);
    if (ch == CHAR_REGENT)   return in_arr(kDraftRegentCommon, kNum_kDraftRegentCommon) || in_arr(kDraftRegentUncommon, kNum_kDraftRegentUncommon) || in_arr(kDraftRegentRare, kNum_kDraftRegentRare);
    if (ch == CHAR_DEFECT)   return in_arr(kDraftDefectCommon, kNum_kDraftDefectCommon) || in_arr(kDraftDefectUncommon, kNum_kDraftDefectUncommon) || in_arr(kDraftDefectRare, kNum_kDraftDefectRare);
    return false;
}

int main() {
    int passed = 0, total = 0;
    auto chk = [&](bool cond, const char* name) {
        total++;
        if (cond) {
            passed++;
        } else {
            std::printf("FAIL [%d]: %s\n", total, name);
        }
    };

    // 1. ColorfulPhilosophers (ID 62): Hive-only, excludes own char, no ScrollBoxes=61 obs collision, 3 distinct off-class options, 1C+1U+1R all from chosen off-class!
    {
        bool seen_in_non_hive = false;
        int seen_in_hive = 0;
        bool own_char_offered = false;
        bool obs_ok = true;
        bool rewards_ok = true;
        for (uint64_t seed = 1; seed <= 400; ++seed) {
            for (uint8_t ch = 0; ch < 6; ++ch) {
                // Non-Hive biome (Overgrowth): ColorfulPhilosophers (62) must NEVER appear
                {
                    RunState r;
                    run_reset(r, seed * 13 + ch, 10, 0.0f, ch, /*allow_cross_class=*/true);
                    r.act = 1; r.biome = BIOME_OVERGROWTH;
                    enter_event_room(r);
                    if (r.cur_event_id == 62 || r.cur_event_id == 61) seen_in_non_hive = true;
                }
                // Hive biome (Act 2): ColorfulPhilosophers (62) can appear
                {
                    RunState r;
                    run_reset(r, seed * 31 + ch, 10, 0.0f, ch, /*allow_cross_class=*/true);
                    r.act = 2; r.biome = BIOME_HIVE;
                    r.seen_events_mask = ~((1ULL << 62)); // Force ID 62!
                    enter_event_room(r);
                    if (r.cur_event_id == 62) {
                        seen_in_hive++;
                        if (r.num_event_opts != 3) obs_ok = false;
                        std::set<uint8_t> chs;
                        for (int i = 0; i < 3; ++i) {
                            if (r.event_opts[i].param == ch || r.event_opts[i].param >= 6) own_char_offered = true;
                            chs.insert(r.event_opts[i].param);
                        }
                        if (chs.size() != 3) obs_ok = false;
                        ObsPack obs;
                        obs.encode(r);
                        // Must have 3 legal event opt candidates (0, 1, 2) and non-zero class icon tokens (NOT ScrollBoxes!)
                        int c0 = obs.find_cand_act(E2E_ACT_OPT_START + 0);
                        int c1 = obs.find_cand_act(E2E_ACT_OPT_START + 1);
                        int c2 = obs.find_cand_act(E2E_ACT_OPT_START + 2);
                        if (c0 < 0 || c1 < 0 || c2 < 0) obs_ok = false;
                        if (c2 >= 0) {
                            int16_t src = obs.cs[c2];
                            if (src < OBS_GLOBAL_TOKENS + OBS_POOLED_SLOTS) obs_ok = false;
                            else {
                                int aidx = src - (OBS_GLOBAL_TOKENS + OBS_POOLED_SLOTS);
                                uint8_t target_ch = r.event_opts[2].param;
                                if (obs.af[aidx * OBS_TOKEN_F + 16 + target_ch] < 0.5f) obs_ok = false;
                            }
                        }
                        // Pick option 2 (previously unreachable!) and verify 3 rewards: Common(2), Uncommon(3), Rare(4), ALL from chosen off-class!
                        uint8_t chosen = r.event_opts[2].param;
                        run_step_ext(r, E2E_ACT_OPT_START + 2);
                        const uint8_t want_rar[3] = {2, 3, 4};
                        for (int rew_i = 0; rew_i < 3; ++rew_i) {
                            if (r.phase != PHASE_CARD_REWARD || r.num_card_offers != 3) { rewards_ok = false; break; }
                            for (int oi = 0; oi < 3; ++oi) {
                                if (r.card_offers[oi].rarity != want_rar[rew_i]) rewards_ok = false;
                                if (!card_in_class_pool(r.card_offers[oi].id, chosen)) rewards_ok = false;
                            }
                            run_step_ext(r, E2E_ACT_OPT_START + 4); // Skip
                        }
                        if (r.phase != PHASE_MAP) rewards_ok = false;
                    }
                }
            }
        }
        chk(!seen_in_non_hive, "ColorfulPhilosophers never appears outside Act 2 Hive");
        chk(seen_in_hive == 400 * 6, "ColorfulPhilosophers spawns cleanly with ID 62 in Hive");
        chk(!own_char_offered, "ColorfulPhilosophers never offers player's own class");
        chk(obs_ok, "ColorfulPhilosophers obs encodes all 3 off-class options & opt 2 is reachable");
        chk(rewards_ok, "ColorfulPhilosophers yields 3 Common + 3 Uncommon + 3 Rare all from chosen off-class");
    }

    // 2. ScrollBoxes (ID 61) still works cleanly & Defect 1% triple-Claw easter egg works
    {
        RunState r;
        run_reset(r, 777, 10, 0.0f, CHAR_DEFECT, true);
        r.pending_scroll_boxes = 1;
        advance_after_rewards(r);
        ObsPack obs;
        obs.encode(r);
        chk(r.phase == PHASE_EVENT && r.cur_event_id == 61 && r.event_opts[0].effect_kind == EVFX_SCROLL_BUNDLE, "ScrollBoxes opens with ID 61 + EVFX_SCROLL_BUNDLE");
        chk(obs.find_cand_act(E2E_ACT_OPT_START + 0) >= 0 && obs.find_cand_act(E2E_ACT_OPT_START + 1) >= 0 && obs.find_cand_act(E2E_ACT_OPT_START + 2) < 0, "ScrollBoxes obs emits exact 2 bundle candidates");
        int triple_claw = 0;
        for (uint64_t s = 1; s <= 2000; ++s) {
            RunState rd;
            run_reset(rd, s, 10, 0.0f, CHAR_DEFECT, true);
            rd.pending_scroll_boxes = 1;
            advance_after_rewards(rd);
            for (int b = 0; b < 2; ++b) {
                if (rd.scroll_box_bundles[b][0] == CardId::CLAW &&
                    rd.scroll_box_bundles[b][1] == CardId::CLAW &&
                    rd.scroll_box_bundles[b][2] == CardId::CLAW) triple_claw++;
            }
        }
        chk(triple_claw > 10 && triple_claw < 90, "ScrollBoxes Defect 1% triple-Claw easter egg triggers at ~1%/bundle");
    }

    // 3. Orobas Pool 1 exact weights (1/3 ElectricShrymp, 1/3 GlassEye, 2/9 SeaGlass, 1/9 PrismaticGem) + SeaGlass pre-rolled obs + 15-card 5C/5U/5R 0..15 multi-pick + skip!
    {
        int cnt_shrymp = 0, cnt_glass = 0, cnt_sea = 0, cnt_prism = 0;
        int n_orobas = 0;
        bool sea_obs_ok = true;
        for (uint64_t seed = 1; seed <= 12000; ++seed) {
            RunState r;
            run_reset(r, seed, 10, 0.0f, CHAR_IRONCLAD, true);
            r.act = 2; r.biome = BIOME_HIVE;
            enter_ancient_room(r);
            if (r.cur_event_id != 101) continue;
            n_orobas++;
            uint16_t rc = r.event_opts[0].relic_cat_idx;
            RelicId rid = get_catalog_relic_id(rc);
            if (rid == RelicId::ELECTRIC_SHRYMP) cnt_shrymp++;
            else if (rid == RelicId::GLASS_EYE) cnt_glass++;
            else if (rid == RelicId::SEA_GLASS) {
                cnt_sea++;
                if (r.orobas_sea_glass_char >= 6 || r.orobas_sea_glass_char == r.character) sea_obs_ok = false;
                if (cnt_sea <= 20) {
                    ObsPack obs;
                    obs.encode(r);
                    int c0 = obs.find_cand_act(E2E_ACT_OPT_START + 0);
                    if (c0 < 0 || obs.cd[c0] < OBS_GLOBAL_TOKENS + OBS_POOLED_SLOTS) sea_obs_ok = false;
                }
            } else if (rid == RelicId::PRISMATIC_GEM) cnt_prism++;
        }
        double p_sh = double(cnt_shrymp) / n_orobas;
        double p_gl = double(cnt_glass) / n_orobas;
        double p_sg = double(cnt_sea) / n_orobas;
        double p_pr = double(cnt_prism) / n_orobas;
        chk(std::fabs(p_sh - 1.0/3.0) < 0.03 && std::fabs(p_gl - 1.0/3.0) < 0.03 &&
            std::fabs(p_sg - 2.0/9.0) < 0.03 && std::fabs(p_pr - 1.0/9.0) < 0.025,
            "Orobas Pool 1 cross-class weights match exact 1/3, 1/3, 2/9, 1/9");
        chk(sea_obs_ok, "Orobas SeaGlass pre-rolls off-class char and exposes it in obs");

        // Test SeaGlass full 5C + 5U + 5R multi-pick (0..15) + Skip (E2E_ACT_OPT_START+4) actually skips instead of taking offer #4 + NO PaelsWing/Driftwood!
        RunState r;
        run_reset(r, 999, 10, 0.0f, CHAR_IRONCLAD, true);
        r.macro_relic_mask |= (MRF_PAELS_WING | MRF_DRIFTWOOD);
        r.orobas_sea_glass_char = CHAR_DEFECT;
        int init_deck = r.deck_count;
        run_obtain_relic(r, kCatIdx_SEA_GLASS);
        advance_after_rewards(r);
        // Batch 1: 5 Defect Commons, cancelable, NO Driftwood reroll
        chk(r.phase == PHASE_CARD_REWARD && r.num_card_offers == 5 && r.card_reward_is_select == 2 && r.card_reward_can_reroll == 0,
            "SeaGlass batch 1 opens 5-card cancelable CardSelectCmd without Driftwood");
        bool b1_ok = true;
        for (int i = 0; i < 5; ++i) {
            if (r.card_offers[i].rarity != 2 || !card_in_class_pool(r.card_offers[i].id, CHAR_DEFECT)) b1_ok = false;
        }
        chk(b1_ok, "SeaGlass batch 1 offers 5 Defect Commons");
        // Take offer #4 via ACT_EXT_CARD_TAKE_START + 4, then Skip via E2E_ACT_OPT_START + 4!
        run_step_ext(r, ACT_EXT_CARD_TAKE_START + 4);
        chk(r.phase == PHASE_CARD_REWARD && r.num_card_offers == 4 && r.deck_count == init_deck + 1, "SeaGlass batch 1 multi-pick allows picking card #4 and staying in batch");
        run_step_ext(r, E2E_ACT_OPT_START + 4); // Done/Skip batch 1 -> moves to batch 2!
        chk(r.phase == PHASE_CARD_REWARD && r.num_card_offers == 5 && r.deck_count == init_deck + 1 && r.paels_wing_sacrifices == 0,
            "SeaGlass Skip advances to batch 2 without taking card #4 and without triggering PaelsWing");
        // Batch 2: 5 Defect Uncommons -> skip all 5 immediately via E2E_ACT_OPT_START + 4 (tests 5-offer Skip bug!)
        bool b2_ok = true;
        for (int i = 0; i < 5; ++i) if (r.card_offers[i].rarity != 3 || !card_in_class_pool(r.card_offers[i].id, CHAR_DEFECT)) b2_ok = false;
        chk(b2_ok, "SeaGlass batch 2 offers 5 Defect Uncommons");
        run_step_ext(r, E2E_ACT_OPT_START + 4);
        chk(r.phase == PHASE_CARD_REWARD && r.num_card_offers == 5 && r.deck_count == init_deck + 1,
            "SeaGlass Skip on 5-offer batch 2 skips cleanly without taking card #4");
        // Batch 3: 5 Defect Rares (previously reverted to own class AND dropped to 3 offers!) -> pick 3 of them then Done!
        bool b3_ok = true;
        for (int i = 0; i < 5; ++i) if (r.card_offers[i].rarity != 4 || !card_in_class_pool(r.card_offers[i].id, CHAR_DEFECT)) b3_ok = false;
        chk(b3_ok, "SeaGlass batch 3 offers 5 Defect Rares (NOT own class, NOT truncated to 3)");
        run_step_ext(r, E2E_ACT_OPT_START + 0);
        run_step_ext(r, E2E_ACT_OPT_START + 0);
        run_step_ext(r, E2E_ACT_OPT_START + 0);
        run_step_ext(r, E2E_ACT_OPT_START + 4);
        chk(r.phase == PHASE_MAP && r.deck_count == init_deck + 4 && r.paels_wing_sacrifices == 0,
            "SeaGlass allows picking 3 Rares + 1 Common = 4 cards total and exits cleanly to MAP");
    }

    // 4. Kaleidoscope: BOTH rewards 1 & 2 are 3 distinct off-classes (reward 2 never reverts to own class!)
    {
        bool kal_ok = true;
        for (uint64_t seed = 1; seed <= 50; ++seed) {
            RunState r;
            run_reset(r, seed, 10, 0.0f, CHAR_SILENT, true);
            run_obtain_relic(r, kCatIdx_KALEIDOSCOPE);
            advance_after_rewards(r);
            for (int rew_i = 0; rew_i < 2; ++rew_i) {
                if (r.phase != PHASE_CARD_REWARD || r.num_card_offers != 3) { kal_ok = false; break; }
                std::set<uint8_t> cls_seen;
                for (int oi = 0; oi < 3; ++oi) {
                    if (card_in_class_pool(r.card_offers[oi].id, CHAR_SILENT)) kal_ok = false;
                    for (uint8_t c = 0; c < 6; ++c) {
                        if (c != CHAR_SILENT && card_in_class_pool(r.card_offers[oi].id, c)) cls_seen.insert(c);
                    }
                }
                if (cls_seen.size() != 3) kal_ok = false;
                run_step_ext(r, E2E_ACT_OPT_START + 4);
            }
        }
        chk(kal_ok, "Kaleidoscope rewards 1 & 2 both offer 3 distinct off-classes without replacement");
    }

    // 5. PrismaticGem: uniform 1/6 own class (not 11/36 = 30.6%!)
    {
        int own_cnt = 0, tot = 0;
        RunState r;
        run_reset(r, 12345, 10, 0.0f, CHAR_IRONCLAD, true);
        r.combat_relic_hi |= RF2_PRISMATIC_GEM;
        for (int k = 0; k < 2000; ++k) {
            populate_card_reward(r, 0, false, false, 3, false);
            for (int i = 0; i < 3; ++i) {
                tot++;
                if (card_in_class_pool(r.card_offers[i].id, CHAR_IRONCLAD)) own_cnt++;
            }
        }
        double p_own = double(own_cnt) / tot;
        chk(std::fabs(p_own - 1.0/6.0) < 0.02, "PrismaticGem own-class probability is ~1/6 (16.7%), not 30.6%");
    }

    // 6. Splash: opens CHOICE_DISCOVER_CARD with 3 distinct off-class attacks (excl. own class), Splash+ upgrades picked, free this turn!
    {
        RunState r;
        run_reset(r, 4242, 10, 0.0f, CHAR_IRONCLAD, true);
        start_run_combat(r, 0, 0);
        auto& s = r.combat;
        s.player.hand.count = 0;
        CardInstance sp{};
        sp.id = CardId::SPLASH;
        sp.flags = CF_UPGRADED;
        s.player.hand.push_back(sp);
        s.player.energy = 3;
        bool ok = play_card(s, 0, 0);
        chk(ok && s.choice.mode == CHOICE_DISCOVER_CARD && s.choice.num_candidates == 3, "Splash+ opens 3-card CHOICE_DISCOVER_CARD modal");
        bool all_off_atk = true;
        std::set<CardId> uniq;
        for (int i = 0; i < 3; ++i) {
            CardId cid = s.choice.discover_ids[i];
            uniq.insert(cid);
            if (get_card_meta(cid).type != CT_ATTACK || card_in_class_pool(cid, CHAR_IRONCLAD)) all_off_atk = false;
        }
        chk(all_off_atk && uniq.size() == 3, "Splash offers 3 distinct off-class Attacks excluding own class");
        step_combat_env_action(s, ACT_EXT_CHOICE_START + 1);
        chk(s.choice.mode == CHOICE_NONE && s.player.hand.count == 1 &&
            (s.player.hand.cards[0].flags & CF_UPGRADED) != 0 &&
            (s.player.hand.cards[0].flags & CF_FREE_TURN) != 0,
            "Splash+ chosen attack enters hand upgraded and free this turn");
    }

    // 7. WuppyInTrouble (ID 21) + Wuppy combat pre-block redirect + HP persistence + Rest Site Restore + HasEventPet gate!
    {
        RunState r;
        run_reset(r, 2026, 10, 0.0f, CHAR_IRONCLAD, true);
        r.act = 1; r.biome = BIOME_UNDERDOCKS;
        r.seen_events_mask = ~(1ULL << 21);
        enter_event_room(r);
        chk(r.cur_event_id == 21 && r.event_opts[0].relic_cat_idx == kCatIdx_WUPPY && r.event_opts[0].param == 60 &&
            r.event_opts[1].relic_cat_idx == kCatIdx_WUPPY && r.event_opts[1].param == 30,
            "WuppyInTrouble offers 60HP Wuppy + Injury (Opt 0) and 30HP Wuppy -5% HP (Opt 1)");
        int hp_before = r.hp;
        run_step_ext(r, E2E_ACT_OPT_START + 1); // BeCautious -> -5% HP + 30HP Wuppy
        chk(r.hp == hp_before - (hp_before / 20) && r.wuppy_max_hp == 30 && r.wuppy_hp == 30 && run_has_event_pet(r),
            "WuppyInTrouble BeCautious deducts floor(5% HP) and grants 30/30 Wuppy pet");
        // Verify Pael Pool 3 excludes PaelsLegion when holding Wuppy!
        bool saw_legion = false;
        for (uint64_t s = 1; s <= 200; ++s) {
            RunState rp = r;
            rp.event_rng.seed(s);
            rp.act = 2; rp.biome = BIOME_HIVE;
            enter_ancient_room(rp);
            if (rp.cur_event_id == 102 && get_catalog_relic_id(rp.event_opts[2].relic_cat_idx) == RelicId::PAELS_LEGION) saw_legion = true;
        }
        chk(!saw_legion, "Pael Pool 3 excludes PaelsLegion when player owns Wuppy (HasEventPet)");
        // Combat test: Wuppy absorbs powered attack PRE-BLOCK, leaving Player Block intact; overkill spills to Player Block!
        start_run_combat(r, 0, 0);
        auto& s = r.combat;
        s.player.block = 10;
        int16_t p_hp0 = s.player.hp;
        deal_damage_to_player(s, 18, false, true); // Wuppy takes 18 (30->12), Player Block stays 10, Player HP untouched!
        chk(s.player.wuppy_hp == 12 && s.player.block == 10 && s.player.hp == p_hp0,
            "Wuppy absorbs powered attack PRE-BLOCK without touching Player Block");
        deal_damage_to_player(s, 25, false, true); // Wuppy takes 12 (12->0), 13 overkill -> 10 Player Block -> 3 Player HP!
        chk(s.player.wuppy_hp == 0 && s.player.block == 0 && s.player.hp == p_hp0 - 3,
            "Wuppy overkill spills to Player Block then Player HP");
        sync_combat_to_run_counters(r);
        chk(r.wuppy_hp == 0 && r.wuppy_max_hp == 30, "Wuppy HP persists as 0/30 after combat");
        // Rest Site: Restore option offered & restores Wuppy to 30/30!
        enter_rest_site(r);
        ObsPack robs;
        robs.encode(r);
        chk(robs.find_cand_act(ACT_EXT_REST_RESTORE) >= 0, "Rest Site exposes ACT_EXT_REST_RESTORE when Wuppy is injured/dead");
        run_step_ext(r, ACT_EXT_REST_RESTORE);
        chk(r.wuppy_hp == 30 && r.phase == PHASE_MAP, "ACT_EXT_REST_RESTORE restores Wuppy to full MaxHp (30/30)");
    }

    // 8. SpiralingWhirlpool (ID 16): Defect Basic Strike/Defend enchantable with SPIRAL!
    {
        RunState r;
        run_reset(r, 55, 10, 0.0f, CHAR_DEFECT, true);
        r.act = 1; r.biome = BIOME_UNDERDOCKS;
        r.seen_events_mask = ~(1ULL << 16);
        enter_event_room(r);
        chk(r.cur_event_id == 16, "Defect is allowed into SpiralingWhirlpool (ID 16)");
        run_step_ext(r, E2E_ACT_OPT_START + 1); // Observe -> DSEL_ENCHANT SPIRAL
        chk(r.phase == PHASE_DECK_SELECT && r.num_deck_groups >= 2, "Defect SpiralingWhirlpool lists Strike/Defend for SPIRAL enchant");
    }

    // 9. InfestedAutomaton (ID 26): Fool includes LOCKED_IN/STEADY_CADENCE/VIOLENT_CHORD, Necro includes DEATH_MARCH, Act 2 upgrade rolls!
    {
        bool saw_locked = false, saw_cadence = false, saw_violent = false, saw_dm = false, saw_upg = false;
        for (uint64_t seed = 1; seed <= 800; ++seed) {
            RunState rf;
            run_reset(rf, seed, 10, 0.0f, CHAR_FOOL, true);
            rf.act = 2; rf.biome = BIOME_HIVE;
            rf.seen_events_mask = ~(1ULL << 26);
            enter_event_room(rf);
            int before = rf.deck_count;
            run_step_ext(rf, E2E_ACT_OPT_START + 1); // TouchCore
            if (rf.deck_count > before) {
                CardId cid = rf.deck[rf.deck_count - 1].id;
                if (cid == CardId::LOCKED_IN) saw_locked = true;
                if (cid == CardId::STEADY_CADENCE) saw_cadence = true;
                if (cid == CardId::VIOLENT_CHORD) saw_violent = true;
                if (rf.deck[rf.deck_count - 1].upgraded) saw_upg = true;
            }
            RunState rn;
            run_reset(rn, seed, 10, 0.0f, CHAR_NECROBINDER, true);
            rn.act = 2; rn.biome = BIOME_HIVE;
            rn.seen_events_mask = ~(1ULL << 26);
            enter_event_room(rn);
            int nb = rn.deck_count;
            run_step_ext(rn, E2E_ACT_OPT_START + 1);
            if (rn.deck_count > nb && rn.deck[rn.deck_count - 1].id == CardId::DEATH_MARCH) saw_dm = true;
        }
        chk(saw_locked && saw_cadence && saw_violent && saw_dm, "InfestedAutomaton 0-cost pool includes all v0.115.0 Fool & Necro Uncommons");
        chk(saw_upg, "InfestedAutomaton applies Act 2 upgrade chance roll");
    }

    // 10. RanwidTheElder (39) & StoneOfAllTime (43): pre-rolled visible potion in obs & exact slot consumed; Ranwid Opt 2 grants 2 mandatory relics!
    {
        RunState r;
        run_reset(r, 31415, 10, 0.0f, CHAR_IRONCLAD, true);
        r.act = 2; r.biome = BIOME_HIVE; r.gold = 200;
        r.potions[0] = PotionId::FIRE_POTION;
        r.potions[1] = PotionId::FAIRY_IN_A_BOTTLE;
        run_recount_potions(r);
        run_obtain_relic(r, 10); // tradable relic
        r.seen_events_mask = ~(1ULL << 39);
        enter_event_room(r);
        chk(r.cur_event_id == 39 && r.event_give_pot_slot < 2, "RanwidTheElder pre-rolls sacrificed potion slot");
        ObsPack obs;
        obs.encode(r);
        int c1 = obs.find_cand_act(E2E_ACT_OPT_START + 1);
        int16_t dst = (c1 >= 0) ? obs.cd[c1] : 0;
        int aidx = dst - (OBS_GLOBAL_TOKENS + OBS_POOLED_SLOTS);
        chk(c1 >= 0 && dst >= OBS_GLOBAL_TOKENS + OBS_POOLED_SLOTS &&
            obs.ae[aidx] == ent_potion(r.potions[r.event_give_pot_slot]),
            "RanwidTheElder obs exposes exact pre-rolled sacrificed potion on dst_tok");
        uint8_t want_sl = r.event_give_pot_slot;
        run_step_ext(r, E2E_ACT_OPT_START + 1);
        chk(r.potions[want_sl] == PotionId::NONE && r.potions[1 - want_sl] != PotionId::NONE,
            "RanwidTheElder consumes exact pre-rolled potion slot");
    }

    // 11. MuseumOfTorture (38): obs does NOT emit fake INJURY dst_tok, still marks curse risk f[6]/cf[3]=1!
    {
        RunState r;
        run_reset(r, 8888, 10, 0.0f, CHAR_IRONCLAD, true);
        r.act = 2; r.biome = BIOME_HIVE;
        r.seen_events_mask = ~(1ULL << 38);
        enter_event_room(r);
        ObsPack obs;
        obs.encode(r);
        int c0 = obs.find_cand_act(E2E_ACT_OPT_START + 0);
        chk(r.cur_event_id == 38 && c0 >= 0 && obs.cd[c0] == 0 && obs.cf[c0 * OBS_CAND_F + 3] > 0.5f,
            "MuseumOfTorture obs marks unknown curse risk without fake INJURY token");
    }

    // 12. FakeMerchant (57): enters FakeShop directly with FoulPotion, can buy a fake relic AND throw FoulPotion to fight!
    {
        RunState r;
        run_reset(r, 5757, 10, 0.0f, CHAR_IRONCLAD, true);
        r.act = 2; r.biome = BIOME_HIVE; r.gold = 200;
        r.potions[0] = PotionId::FOUL_POTION;
        run_recount_potions(r);
        r.seen_events_mask = ~(1ULL << 57);
        enter_event_room(r);
        chk(r.phase == PHASE_SHOP && r.in_fake_shop == 1, "FakeMerchant enters FakeShop directly even when holding FoulPotion");
        ObsPack obs;
        obs.encode(r);
        chk(obs.find_cand_act(E2E_ACT_SHOP_START + 0) >= 0 && obs.find_cand_act(ACT_EXT_FAKE_MERCHANT_FIGHT) >= 0,
            "FakeMerchant FakeShop exposes both Fake Relic purchases and ACT_EXT_FAKE_MERCHANT_FIGHT");
        // Buy relic 0 first, then throw FoulPotion to start FakeMerchantMonster fight!
        run_step_ext(r, E2E_ACT_SHOP_START + 0);
        chk(r.phase == PHASE_SHOP && r.in_fake_shop == 1 && r.fake_shop_sold[0] == 1, "FakeMerchant allows buying relic before fighting");
        run_step_ext(r, ACT_EXT_FAKE_MERCHANT_FIGHT);
        chk(r.phase == PHASE_COMBAT && r.in_fake_shop == 0 && r.event_combat_tag == 6 && r.potions[0] == PotionId::NONE,
            "ACT_EXT_FAKE_MERCHANT_FIGHT consumes FoulPotion and starts FakeMerchantMonster combat");
    }

    // 13. Driftwood + LastingCandy parity & ColorfulPhilosophers reroll preservation!
    {
        RunState r;
        run_reset(r, 4444, 10, 0.0f, CHAR_IRONCLAD, true);
        r.macro_relic_mask |= (MRF_DRIFTWOOD | MRF_LASTING_CANDY);
        r.lasting_candy_ctr = 1; // Odd -> 2nd combat reward triggers 4-card LastingCandy!
        r.combat_primary_card_rew = 1;
        r.current_room_type = MPT_MONSTER;
        push_card_reward(r, {255, 0, 0, 255, 0, 0, 1});
        advance_after_rewards(r);
        chk(r.num_card_offers == 4 && r.lasting_candy_ctr == 2 && r.card_reward_can_reroll == 1,
            "LastingCandy grants 4-card reward and increments ctr to 2");
        run_step_ext(r, ACT_EXT_CARD_REROLL);
        chk(r.num_card_offers == 4 && r.lasting_candy_ctr == 2,
            "Driftwood reroll on 4-card LastingCandy reward preserves 4 cards (no parity inversion)");
        // Now test 3-card reward (ctr == 2 -> even -> 3 cards) reroll stays 3 cards!
        run_step_ext(r, E2E_ACT_OPT_START + 4);
        r.combat_primary_card_rew = 1;
        push_card_reward(r, {255, 0, 0, 255, 0, 0, 1});
        advance_after_rewards(r);
        chk(r.num_card_offers == 3 && r.lasting_candy_ctr == 3, "Next combat reward has 3 cards and increments ctr to 3");
        run_step_ext(r, ACT_EXT_CARD_REROLL);
        chk(r.num_card_offers == 3 && r.lasting_candy_ctr == 3,
            "Driftwood reroll on 3-card reward stays 3 cards (does not hallucinate 4th Power card)");
    }

    // 14. NeowsBones paired card-reward relics never clobber flags (HeftyTablet + LeadPaperweight)
    {
        RunState r;
        run_reset(r, 6161, 10, 0.0f, CHAR_IRONCLAD, true);
        uint16_t lp_cat = 0xFFFF;
        for (uint16_t k = 0; k < kNumAllRelicCatalog; ++k) if (get_catalog_relic_id(k) == RelicId::LEAD_PAPERWEIGHT) { lp_cat = k; break; }
        run_obtain_relic(r, kCatIdx_HEFTY_TABLET);
        run_obtain_relic(r, lp_cat);
        advance_after_rewards(r);
        bool r1_ok = (r.phase == PHASE_CARD_REWARD && r.num_card_offers == 3 && r.card_offers[0].rarity == 4 &&
                      card_in_class_pool(r.card_offers[0].id, CHAR_IRONCLAD));
        run_step_ext(r, E2E_ACT_OPT_START + 4);
        bool r2_ok = (r.phase == PHASE_CARD_REWARD && r.num_card_offers == 2 &&
                      !card_in_class_pool(r.card_offers[0].id, CHAR_IRONCLAD));
        chk(r1_ok && r2_ok, "Structured PendingCardReward queue prevents flag clobbering between HeftyTablet & LeadPaperweight");
    }

    // 15. run_step_ext ACT_EXT_DECK_SKIP preserves rew_mile on Act 1 Boss -> Act 2 transition!
    {
        RunState r;
        run_reset(r, 7171, 10, 0.0f, CHAR_NECROBINDER, true);
        r.act = 1; r.current_room_type = MPT_BOSS;
        r.map.cur_row = static_cast<int8_t>(r.map.boss_row());
        enter_deck_select(r, DSEL_REMOVE_OPT, 1, PHASE_MAP);
        auto res = run_step_ext(r, ACT_EXT_DECK_SKIP);
        chk(r.act == 2 && res.rew_mile >= 0.09f, "ACT_EXT_DECK_SKIP computes and returns Act-clear rew_mile (+0.10)");
    }

    // 16. SlipperyBridge HoldOn excludes ALL previously skipped deck indices via slippery_skipped_mask!
    {
        RunState r;
        run_reset(r, 9191, 10, 0.0f, CHAR_IRONCLAD, true);
        r.floor = 10; r.hp = 80; r.max_hp = 80;
        r.seen_events_mask = ~(1ULL << 42);
        enter_event_room(r);
        std::set<uint8_t> seen_idx;
        bool no_early_repeat = true;
        seen_idx.insert(r.event_opts[0].param);
        for (int k = 0; k < 5; ++k) {
            run_step_ext(r, E2E_ACT_OPT_START + 1); // HoldOn
            uint8_t idx = r.event_opts[0].param;
            if (seen_idx.count(idx)) no_early_repeat = false;
            seen_idx.insert(idx);
        }
        chk(no_early_repeat, "SlipperyBridge HoldOn never bounces back to previously skipped cards before exhausting deck");
    }

    std::printf("test_events_v115: %d/%d passed\n", passed, total);
    return (passed == total) ? 0 : 1;
}
