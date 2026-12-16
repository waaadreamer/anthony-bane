using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text.RegularExpressions;
using MegaCrit.Sts2.Core.Combat;
using MegaCrit.Sts2.Core.Context;
using MegaCrit.Sts2.Core.Entities.Cards;
using MegaCrit.Sts2.Core.Entities.Creatures;
using MegaCrit.Sts2.Core.Entities.Merchant;
using MegaCrit.Sts2.Core.Entities.Players;
using MegaCrit.Sts2.Core.Entities.Potions;
using MegaCrit.Sts2.Core.Entities.RestSite;
using MegaCrit.Sts2.Core.Events;
using MegaCrit.Sts2.Core.Map;
using MegaCrit.Sts2.Core.Models;
using MegaCrit.Sts2.Core.MonsterMoves.Intents;
using MegaCrit.Sts2.Core.Rewards;
using MegaCrit.Sts2.Core.Rooms;
using MegaCrit.Sts2.Core.Runs;
using MegaCrit.Sts2.Core.ValueProps;

namespace Sts2CombatAI;

public static unsafe partial class E2Ev3ModAdvisor
{
    const string LibPath = "sts2_mcts.dll";

    [StructLayout(LayoutKind.Sequential)]
    struct LiveSyncState
    {
        public short player_hp, player_max_hp, player_block;
        public sbyte player_energy, player_max_energy;
        public byte round_num, has_burning_blood, exhausted_this_turn, lost_hp_this_turn;
        public ushort cards_played_turn, attacks_played_turn, times_damaged_combat;

        public short p_str, p_dex, p_vuln, p_weak, p_frail, p_art;
        public short p_barricade, p_corruption, p_demon_form, p_feel_no_pain, p_dark_embrace;
        public short p_juggernaut, p_rage, p_one_two_punch, p_flame_barrier, p_plating;
        public short p_rupture, p_cruelty, p_colossus, p_no_draw, p_free_attack;
        public short p_vicious, p_unmovable, p_pyre, p_crimson, p_inferno;
        public short p_aggression, p_hellraiser, p_juggling, p_stampede, p_setup_str;

        public byte hand_count;
        public fixed ushort hand_ids[10];
        public fixed byte hand_flags[10];
        public fixed sbyte hand_cost_override[10];
        public fixed short hand_misc[10];

        public byte draw_count;
        public fixed ushort draw_ids[80];
        public fixed byte draw_flags[80];

        public byte discard_count;
        public fixed ushort discard_ids[80];
        public fixed byte discard_flags[80];

        public byte exhaust_count;
        public fixed ushort exhaust_ids[80];
        public fixed byte exhaust_flags[80];

        public byte num_enemies;
        public fixed byte enemy_alive[6];
        public fixed ushort enemy_ids[6];
        public fixed short enemy_hp[6];
        public fixed short enemy_max_hp[6];
        public fixed short enemy_block[6];
        public fixed byte enemy_intent_type[6];
        public fixed short enemy_intent_dmg[6];
        public fixed byte enemy_intent_hits[6];
        public fixed short enemy_str[6];
        public fixed short enemy_vuln[6];
        public fixed short enemy_weak[6];
        public fixed short enemy_art[6];
        public fixed short enemy_ritual[6];
        public fixed short enemy_thorns[6];
        public fixed short enemy_plating[6];
        public fixed short enemy_mangle[6];
        public fixed short enemy_intangible[6];

        public fixed ushort extra_p_pow_ids[8];
        public fixed short extra_p_pow_amts[8];
        public fixed ushort extra_e_pow_ids[24];
        public fixed short extra_e_pow_amts[24];

        public byte aeonglass_intensity, skills_played_turn, bound_played_turn;
        public fixed byte hand_afflictions[10];
        public fixed byte enemy_special_flags[6];
        public byte nunchaku_ctr, pen_nib_ctr, happy_flower_ctr;
        public uint relic_mask;

        public fixed sbyte draw_cost[80];
        public fixed sbyte discard_cost[80];
        public fixed short draw_misc[80];
        public fixed short discard_misc[80];
        public sbyte facing_enemy;
        public byte block_cards_this_turn, juggling_attacks, withering_counter;
        public fixed byte enemy_counter[6];
        public fixed byte enemy_hit_this_turn[6];
        public fixed short enemy_hp_lost_this_turn[6];
        public fixed short enemy_stolen_stat[6];

        public ushort relic_flags, hp_lost_dmg_turn;
        public uint relic_mask_mid, relic_mask2_lo, relic_mask2_hi;
        public byte pendulum_ctr, tuning_fork_ctr, iron_club_ctr, kusarigama_ctr;
        public byte rainbow_mask_turn, potions_held_count, art_of_war_ready, pocketwatch_ready;

        public fixed ushort hand_enchant[10];
        public fixed ushort draw_enchant[80];
        public fixed ushort discard_enchant[80];

        public fixed ushort potions[5];
        public byte potion_slots, potions_enabled;
        public fixed float potion_costs[5];
    }

    [StructLayout(LayoutKind.Sequential)]
    struct LiveSyncStateExt
    {
        public fixed byte draw_afflictions[80];
        public fixed byte discard_afflictions[80];
        public fixed sbyte hand_cost_delta[10];
        public fixed sbyte draw_cost_delta[80];
        public fixed sbyte discard_cost_delta[80];
        public byte soldiers_stew_stacks, bound_cards_remaining;
        public sbyte tender_lost_turn;
        public byte next_turn_block, crimson_self_dmg, inferno_self_dmg, relic_flags2, joss_paper_ctr;
        public fixed byte enemy_move_state[6];
        public fixed byte enemy_move_log_len[6];
        public fixed byte enemy_move_log[96];
        public fixed ushort enemy_stolen_card_id[6];
        public fixed byte enemy_stolen_card_flags[6];
    }

    [StructLayout(LayoutKind.Sequential)]
    struct LiveRunSyncState
    {
        public int phase, return_phase, act, biome, ascension, floor, current_room_type;
        public int hp, max_hp, gold, base_max_energy, removals_used, potion_slots;
        public fixed int potions[5];

        public ulong combat_relic_lo, combat_relic_hi, macro_relic_mask;
        public int has_burning_blood, has_lizard_tail_used, girya_lifts, winged_boots_charges;
        public int silver_crucible_left, maw_bank_active, tea_set_ready, elites_killed, combats_won_act;
        public int num_relics;
        public fixed int relic_ids[48];

        public fixed int act_boss_idx[2];
        public int boss_stage;

        public int deck_count;
        public fixed int deck_ids[64];
        public fixed byte deck_upg[64];
        public fixed byte deck_ench_id[64];
        public fixed byte deck_ench_amt[64];

        public int num_card_offers;
        public fixed int offer_card_ids[4];
        public fixed byte offer_card_upg[4];
        public fixed byte offer_card_ench_id[4];
        public fixed byte offer_card_ench_amt[4];
        public fixed byte offer_card_rarity[4];

        public fixed int shop_card_ids[7];
        public fixed byte shop_card_upg[7];
        public fixed byte shop_card_ench_id[7];
        public fixed byte shop_card_ench_amt[7];
        public fixed byte shop_card_rarity[7];
        public fixed byte shop_card_colorless[7];
        public fixed byte shop_card_on_sale[7];
        public fixed byte shop_card_sold[7];
        public fixed int shop_card_price[7];

        public fixed int shop_relic_ids[3];
        public fixed byte shop_relic_sold[3];
        public fixed int shop_relic_price[3];

        public fixed int shop_potion_ids[3];
        public fixed byte shop_potion_rarity[3];
        public fixed byte shop_potion_sold[3];
        public fixed int shop_potion_price[3];

        public int shop_remove_price, shop_remove_used_here;
        public int rest_used_mask;

        public int cur_event_id, num_event_opts;
        public fixed byte ev_enabled[6];
        public fixed byte ev_effect_kind[6];
        public fixed int ev_hp_delta[6];
        public fixed int ev_max_hp_delta[6];
        public fixed int ev_gold_delta[6];
        public fixed int ev_relic_ids[6];
        public fixed int ev_card_ids[6];
        public fixed int ev_curse_ids[6];
        public fixed byte ev_ench_id[6];
        public fixed byte ev_ench_amt[6];
        public fixed byte ev_param[6];

        public int offered_relic_id, offered_potion_id;
        public int deck_sel_purpose, deck_sel_remaining, deck_sel_ench_id, deck_sel_ench_amt;

        public int map_num_rooms, map_length, map_has_second_boss, map_cur_row, map_cur_col;
        public fixed byte map_exists[133];
        public fixed byte map_point_type[133];
        public fixed byte map_child_mask[133];
    }

    [StructLayout(LayoutKind.Sequential)]
    internal struct LiveCombatChoiceSync
    {
        public int mode, pending_draw, pending_str, pending_exhaust, pending_rupture_str, pending_enemy_idx, pending_curse_rank, num_candidates;
        public fixed byte candidates[48];
        public fixed int discover_ids[3];
    }

    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern IntPtr e2e_v3_net_load([MarshalAs(UnmanagedType.LPUTF8Str)] string binPath, int useInt8);
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern int mcts_net_version(IntPtr netHandle);
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern void mcts_net_destroy(IntPtr netHandle);
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern int mcts_live_sync_size();
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern int mcts_live_sync_ext_size();
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern int e2e_v2_live_run_sync_size();
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern int e2e_v2_live_choice_sync_size();
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern IntPtr e2e_v2_run_state_create();
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern void e2e_v2_run_state_destroy(IntPtr runState);
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern void e2e_v2_sync_live_run(IntPtr runState, ref LiveRunSyncState sync, IntPtr combatSyncOrZero, IntPtr combatExtSyncOrZero);
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern void e2e_v2_sync_live_choice(IntPtr runState, ref LiveCombatChoiceSync choice);
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern void e2e_v2_set_run_odds(IntPtr runState, float cardRareOffset, float unkMonsterOdds, float unkTreasureOdds, float unkShopOdds, float potionDropOdds, int jossPaperCtr);
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern void e2e_v2_set_future_pot_opts(IntPtr runState, [In] int[] potSlots, [In] int[] cardTypes, int n);
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern void e2e_v2_set_fake_shop(IntPtr runState, int inFakeShop, [In] int[] relicIds6, [In] int[] prices6, [In] byte[] sold6);
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern void e2e_v2_set_combat_extra(
        IntPtr runState, ushort historyLastAtkPacked, int manualCardsPlayedTurn, int paelsLegionCd,
        int fakeHappyFlowerCtr, int fakeTeaSetReady, int pollinousCoreCtr,
        uint dampenedHandMask, ulong dampenedDrawMask, ulong dampenedDiscMask);

    [StructLayout(LayoutKind.Sequential)]
    struct LiveRunV31Extra
    {
        public int bone_tea_left;
        public int ember_tea_left;
        public int tea_discourtesy_left;
        public int fur_coat_act;
        public fixed byte fur_coat_marked[19];
        public byte _pad0;
        public int sword_of_stone_elites;
        public int paels_wing_sacrifices;
        public int glass_eye_left;
        public int paels_tooth_count;
        public int wongo_ticket_combats_left;
        public int toy_box_wax_count;
        public int toy_box_wax_melted;
        public int toy_box_combats_seen;
        public int golden_compass_act;
        public int event_page_step;
        public int endless_conveyor_grabs;
        public int event_combat_tag;
        public int fake_tea_set_ready;
        public int pollinous_core_ctr;
        public int fake_happy_flower_ctr;
        public int card_reward_can_reroll;
        public fixed int event_give_relic_ids[3];
        public int debt_gold_lost;
        public int pending_spec_relic_cnt;
        public int pending_spec_pot_cnt;
        public int pending_spec_card_cnt;
        public uint extra_rrf2;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct LiveSilentExtra
    {
        public int character;
        public ushort cards_drawn_combat;
        public byte shivs_played_turn;
        public byte discards_this_turn;
        public byte sly_triggered_turn;
        public byte nightmare_count;
        public fixed byte _pad0[2];
        public uint sly_hand_mask;
        public uint sly_combat_hand_mask;
        public ulong sly_draw_mask;
        public ulong sly_disc_mask;
        public int extra_p_pow_count;
        public fixed ushort extra_p_pow_ids[32];
        public fixed short extra_p_pow_amts[32];
        public fixed int extra_e_pow_count[6];
        public fixed ushort extra_e_pow_ids[72];
        public fixed short extra_e_pow_amts[72];
        public fixed ushort nightmare_ids[8];
        public fixed byte nightmare_flags[8];
        public fixed ushort nightmare_ench[8];
        public fixed short nightmare_misc[8];
        public fixed byte nightmare_copies[8];
    }

    [StructLayout(LayoutKind.Sequential)]
    struct LiveFoolExtra
    {
        public byte arrow_slots_total;
        public byte arrow_slots_avail;
        public byte wah_started_turn;
        public byte cho_started_turn;
        public byte ki_started_turn;
        public byte fool_turn_flags;
        public byte encore_played_since;
        public byte ennui_sadness_amt;
        public byte orb_slot_count;
        public byte orb_count;
        public fixed byte enemy_impaled_arrows[6];
        public fixed byte enemy_impaled_hit_ctr[6];
        public fixed byte orb_types[10];
        public fixed short orb_charges[10];
        public fixed short deck_misc[80];
        public byte sadness_generated_combat;
        public byte toric_turns;
        public byte automation_cards_left;
        public byte _pad0;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct LiveNecroExtra
    {
        public short osty_hp;
        public short osty_max_hp;
        public byte osty_alive;
        public byte osty_ever_summoned;
        public byte osty_attacks_turn;
        public byte necro_turn_flags;
        public byte ethereal_played_combat;
        public byte non_initial_draws_turn;
        public byte attacks_started_turn;
        public byte _pad0;
        public fixed sbyte hand_cost_delta_combat[10];
        public fixed sbyte _pad1[2];
        public uint hand_played_turn_mask;
        public fixed sbyte draw_cost_delta_combat[80];
        public fixed sbyte disc_cost_delta_combat[80];
        public fixed sbyte exh_cost_delta_combat[80];
        public fixed byte hand_replay_count[10];
        public fixed byte _pad2[2];
        public fixed byte draw_replay_count[80];
        public fixed byte disc_replay_count[80];
        public fixed byte exh_replay_count[80];
        public fixed byte draw_played_turn_mask[10];
        public fixed byte disc_played_turn_mask[10];
    }

    [StructLayout(LayoutKind.Sequential)]
    struct LiveRegentExtra
    {
        public byte stars;
        public byte stars_gained_turn;
        public byte stars_spent_turn;
        public byte cards_generated_combat;
        public byte galactic_dust_ctr;
        public byte regent_turn_flags;
        public byte void_form_played_turn;
        public byte orbit_inst_cnt;
        public fixed byte orbit_inst_spent[4];
        public byte monologue_inst_cnt;
        public byte _pad0;
        public ushort forge_total_combat;
        public fixed short monologue_inst_applied[4];
        public fixed byte enemy_atk_hits_turn[6];
        public fixed byte _pad1[2];
        public fixed sbyte hand_star_cost_ov[10];
        public fixed byte _pad2[2];
    }

    [StructLayout(LayoutKind.Sequential)]
    struct LiveDefectExtra
    {
        public byte defect_turn_flags;
        public byte metronome_orbs_channeled;
        public byte lightning_channeled_combat;
        public byte energy_spent_turn;
        public byte first_in_series_plays_turn;
        public byte feral_zero_atks_turn;
        public byte status_drawn_turn;
        public byte _pad0;
        public ushort orbs_channeled_combat;
        public ushort _reserved0;
        public uint _reserved1;
    }

    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern int e2e_v3_live_v31_extra_size();
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern void e2e_v3_set_v31_extra(IntPtr runState, ref LiveRunV31Extra extra);
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern int e2e_v3_live_silent_extra_size();
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern void e2e_v3_set_silent_extra(IntPtr runState, ref LiveSilentExtra extra);
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern int e2e_v3_live_fool_extra_size();
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern void e2e_v3_set_fool_extra(IntPtr runState, ref LiveFoolExtra extra);
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern int e2e_v3_live_necro_extra_size();
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern void e2e_v3_set_necro_extra(IntPtr runState, ref LiveNecroExtra extra);
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern int e2e_v3_live_regent_extra_size();
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern void e2e_v3_set_regent_extra(IntPtr runState, ref LiveRegentExtra extra);
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern int e2e_v3_live_defect_extra_size();
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern void e2e_v3_set_defect_extra(IntPtr runState, ref LiveDefectExtra extra);
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern int e2e_v2_get_deck_group(IntPtr runState, int groupIdx, out int outCardId, out int outUpgraded, out int outEnchId, out int outEnchAmt, out int outCount, out int outFirstDeckIdx);
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern int e2e_v2_eval_run_state(
        IntPtr runState, IntPtr netHandle,
        out int outBestEnvAct, out int outBestSemType, out int outNumCands,
        [Out] int[] outCandEnvActs64, [Out] int[] outCandSemTypes64, [Out] float[] outCandProbs64, [Out] float[] outCandLogits64,
        out float outVWin, out float outVMile, out float outVCombat);
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern IntPtr mcts_create(int numWorlds, float cPuct, float gamma, int profile);
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern void mcts_set_profile(IntPtr pool, int profile);
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern void mcts_configure_v11(
        IntPtr pool,
        int selectMode, int maxEotDepth, int bossMaxEotDepth,
        int useTreeReuse, int useAutoChain, int useZeroDeath, int useFinalLethal,
        float relicScale);
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern void mcts_destroy(IntPtr pool);
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern int e2e_v2_apply_choice_guard(
        IntPtr runState, int numCands,
        [In] int[] candEnvActs, [Out] byte[] outKeep);
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern int e2e_v2_combat_search_mcts(
        IntPtr mctsPool, IntPtr runState, IntPtr netHandle,
        int simsPerWorld, ulong seed, int enableEarlyStop,
        [Out] float[] outVisits112, [Out] float[] outQ112,
        out int outSimsRun, out float outRootVWin, out float outRootVCombat);
    [StructLayout(LayoutKind.Sequential)]
    struct LockStepCombatOut
    {
        public int ok, done, choice_mode;
        public int p_hp, p_blk, p_en;
        public int p_str, p_dex, p_vuln, p_weak, p_frail;
        public int hand_cnt, draw_cnt, disc_cnt, exh_cnt;
        public int num_enemies;
        public fixed int e_hp[6];
        public fixed int e_blk[6];
        public fixed int e_alive[6];
        public fixed int e_str[6];
        public fixed int e_vuln[6];
        public fixed int e_weak[6];
    }

    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern int e2e_v2_lockstep_combat_step(
        IntPtr runState, int envAct,
        out int outPlayerHp, out int outPlayerBlock, out int outPlayerEnergy, out int outDone,
        out int outNumEnemies, [Out] int[] outEnemyHp6, [Out] int[] outEnemyBlock6, [Out] int[] outEnemyAlive6,
        out int outPStr, out int outPVuln, out int outPWeak);
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern void e2e_v2_lockstep_combat_step_v2(IntPtr runState, int envAct, out LockStepCombatOut outRes);
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern void e2e_v2_sim_rollout_combat(
        IntPtr runState, IntPtr netHandle, int numTrials, ulong seed,
        out float outWr, out float outAvgHpLoss, out float outAvgTurns, out float outVWin, out float outVCombat);
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern int e2e_v2_compare_obs_pair(
        IntPtr simR, IntPtr liveR, IntPtr netHandle,
        out int outGlobDiffs, out int outRelDiffs, out int outActSame,
        out int outFirstGlobIdx, out float outFirstGlobSim, out float outFirstGlobLive,
        out int outFirstRelIdx, out float outMaxLogitDiff);
    [DllImport(LibPath, CallingConvention = CallingConvention.Cdecl)]
    static extern int e2e_v2_sim_replay_combat_exact(
        IntPtr runState, IntPtr netHandle, ulong seed, out int outEndHp, out int outTurns);

    static readonly HashSet<string> DedicatedPlayerPowers = new()
    {
        "STRENGTH_POWER", "DEXTERITY_POWER", "VULNERABLE_POWER", "WEAK_POWER", "FRAIL_POWER", "ARTIFACT_POWER",
        "BARRICADE_POWER", "CORRUPTION_POWER", "DEMON_FORM_POWER", "FEEL_NO_PAIN_POWER", "DARK_EMBRACE_POWER",
        "JUGGERNAUT_POWER", "RAGE_POWER", "ONE_TWO_PUNCH_POWER", "FLAME_BARRIER_POWER", "PLATING_POWER",
        "RUPTURE_POWER", "CRUELTY_POWER", "COLOSSUS_POWER", "NO_DRAW_POWER", "FREE_ATTACK_POWER",
        "VICIOUS_POWER", "UNMOVABLE_POWER", "PYRE_POWER", "CRIMSON_MANTLE_POWER", "INFERNO_POWER",
        "AGGRESSION_POWER", "HELLRAISER_POWER", "JUGGLING_POWER", "STAMPEDE_POWER", "SETUP_STRIKE_POWER",
    };

    static readonly HashSet<string> DedicatedEnemyPowers = new()
    {
        "STRENGTH_POWER", "VULNERABLE_POWER", "WEAK_POWER", "ARTIFACT_POWER",
        "RITUAL_POWER", "THORNS_POWER", "PLATING_POWER", "MANGLE_POWER", "INTANGIBLE_POWER",
    };

    static readonly Dictionary<string, int> EventIds = new(StringComparer.OrdinalIgnoreCase)
    {
        ["AROMA_OF_CHAOS"] = 0, ["BYRDONIS_NEST"] = 1, ["DENSE_VEGETATION"] = 2, ["JUNGLE_MAZE_ADVENTURE"] = 3,
        ["LUMINOUS_CHOIR"] = 4, ["MORPHIC_GROVE"] = 5, ["SAPPHIRE_SEED"] = 6, ["SUNKEN_STATUE"] = 7,
        ["TABLET_OF_TRUTH"] = 8, ["UNREST_SITE"] = 9, ["WELLSPRING"] = 10, ["WHISPERING_HOLLOW"] = 11,
        ["WOOD_CARVINGS"] = 12, ["ABYSSAL_BATHS"] = 13, ["DROWNING_BEACON"] = 14, ["ENDLESS_CONVEYOR"] = 15,
        ["SPIRALING_WHIRLPOOL"] = 16, ["SUNKEN_TREASURY"] = 17, ["DOORS_OF_LIGHT_AND_DARK"] = 18, ["TRASH_HEAP"] = 19,
        ["WATERLOGGED_SCRIPTORIUM"] = 20, ["WUPPY_IN_TROUBLE"] = 21, ["AMALGAMATOR"] = 22, ["BUGSLAYER"] = 23,
        ["COLOSSAL_FLOWER"] = 24, ["FIELD_OF_MAN_SIZED_HOLES"] = 25, ["INFESTED_AUTOMATON"] = 26, ["LOST_WISP"] = 27,
        ["SPIRIT_GRAFTER"] = 28, ["ZEN_WEAVER"] = 29, ["GRAVE_OF_THE_FORGOTTEN"] = 30, ["REFLECTIONS"] = 31,
        ["ROUND_TEA_PARTY"] = 32, ["SHRINE_OF_THE_WARLORD"] = 33, ["TINKER_TIME"] = 34, ["TRIAL"] = 35,
        ["BRAIN_LEECH"] = 36, ["DOLL_ROOM"] = 37, ["MUSEUM_OF_TORTURE"] = 38, ["RANWID_THE_ELDER"] = 39,
        ["ROOM_FULL_OF_CHEESE"] = 40, ["SELF_HELP_BOOK"] = 41, ["SLIPPERY_BRIDGE"] = 42, ["STONE_OF_ALL_TIME"] = 43,
        ["SYMBIOTE"] = 44, ["TEA_MASTER"] = 45, ["THE_LEGENDS_WERE_TRUE"] = 46, ["THIS_OR_THAT"] = 47,
        ["WELCOME_TO_WONGOS"] = 48, ["RELIC_TRADER"] = 49, ["HUNGRY_FOR_MUSHROOMS"] = 50,
        ["POTION_COURIER"] = 51, ["PUNCH_OFF"] = 52, ["WATERFALL_OF_OBVIOUS_SECRETS"] = 53,
        ["THE_FUTURE_OF_POTIONS"] = 54, ["BATTLEWORN_DUMMY"] = 55, ["CRYSTAL_SPHERE"] = 56,
        ["FAKE_MERCHANT"] = 57, ["THE_LANTERN_KEY"] = 58, ["WAR_HISTORIAN_REPY"] = 59,
        ["THERMAE_NONUPEIPE"] = 60, ["SCROLL_BOXES"] = 61, ["COLORFUL_PHILOSOPHERS"] = 62,
        ["NEOW"] = 100, ["OROBAS"] = 101, ["PAEL"] = 102, ["TEZCATARA"] = 103,
        ["NONUPEIPE"] = 104, ["TANX"] = 105, ["VAKUU"] = 106, ["DARV"] = 107,
    };

    internal static short CardMiscOf(CardModel c, int totalCardsPlayedCombat = 0, HashSet<CardModel>? playedThisTurn = null, int roundNum = 1)
    {
        try
        {
            if (c is MegaCrit.Sts2.Core.Models.Cards.MadScience ms)
            {
                int mtype = ms.TinkerTimeType switch
                {
                    CardType.Attack => 1,
                    CardType.Skill => 2,
                    CardType.Power => 3,
                    _ => 1,
                };
                int rider = ms.TinkerTimeRider switch
                {
                    MegaCrit.Sts2.Core.Models.Events.TinkerTime.RiderEffect.Sapping => 1,
                    MegaCrit.Sts2.Core.Models.Events.TinkerTime.RiderEffect.Violence => 2,
                    MegaCrit.Sts2.Core.Models.Events.TinkerTime.RiderEffect.Choking => 3,
                    MegaCrit.Sts2.Core.Models.Events.TinkerTime.RiderEffect.Energized => 4,
                    MegaCrit.Sts2.Core.Models.Events.TinkerTime.RiderEffect.Wisdom => 5,
                    MegaCrit.Sts2.Core.Models.Events.TinkerTime.RiderEffect.Chaos => 6,
                    MegaCrit.Sts2.Core.Models.Events.TinkerTime.RiderEffect.Expertise => 7,
                    MegaCrit.Sts2.Core.Models.Events.TinkerTime.RiderEffect.Curious => 8,
                    MegaCrit.Sts2.Core.Models.Events.TinkerTime.RiderEffect.Improvement => 9,
                    _ => 0,
                };
                int val = 0;
                if (mtype == 1 && c.DynamicVars.TryGetValue("Damage", out var md)) val = (int)Math.Round(md.BaseValue);
                else if (mtype == 2 && c.DynamicVars.TryGetValue("Block", out var mb)) val = (int)Math.Round(mb.BaseValue);
                val = Math.Clamp(val, 0, 255);
                return (short)(0x4000 | ((rider & 0xF) << 10) | ((mtype & 0x3) << 8) | val);
            }
            string entry = c.Id.Entry;
            if (entry == "DINGY_DAGGER")
            {
                return (short)Math.Clamp(c.CurrentUpgradeLevel, 0, 100);
            }
            if (entry == "RAMPAGE" && c.DynamicVars.TryGetValue("Damage", out var rd))
            {
                return (short)Math.Clamp((int)Math.Round(rd.BaseValue) - 10, 0, 30000);
            }
            if (entry == "THRASH" && c.DynamicVars.TryGetValue("Damage", out var td))
            {
                int baseD = c.IsUpgraded ? 6 : 4;
                return (short)Math.Clamp((int)Math.Round(td.BaseValue) - baseD, 0, 30000);
            }
            if (entry == "MAUL" && c.DynamicVars.TryGetValue("Damage", out var mauld))
            {
                int baseD = c.IsUpgraded ? 6 : 5;
                return (short)Math.Clamp((int)Math.Round(mauld.BaseValue) - baseD, 0, 30000);
            }
            if (entry == "SEARING_BLOW" && c.DynamicVars.TryGetValue("Damage", out var sd))
            {
                int baseD = c.IsUpgraded ? 16 : 12;
                return (short)Math.Clamp((int)Math.Round(sd.BaseValue) - baseD, 0, 30000);
            }
            if (entry == "FRANTIC_ESCAPE")
            {
                int cost = c.EnergyCost.GetWithModifiers(CostModifiers.Local);
                return (short)Math.Clamp(cost - 1, 0, 20);
            }
            if (c is MegaCrit.Sts2.Core.Models.Cards.ShowOff so)
            {
                return (short)Math.Clamp(so.IncreasedAim, 0, 30000);
            }
            if (c is MegaCrit.Sts2.Core.Models.Cards.TheScythe scythe)
            {
                return (short)Math.Clamp(scythe.IncreasedDamage, 0, 30000);
            }
            if (entry == "SOVEREIGN_BLADE" && c.DynamicVars.TryGetValue("Damage", out var sbd))
            {
                return (short)Math.Clamp((int)Math.Round(sbd.BaseValue) - 10, 0, 30000);
            }
            if (entry == "KINGLY_PUNCH" && c.DynamicVars.TryGetValue("Damage", out var kpd))
            {
                int baseD = c.IsUpgraded ? 10 : 8;
                return (short)Math.Clamp((int)Math.Round(kpd.BaseValue) - baseD, 0, 30000);
            }
            if (entry == "CLAW")
            {
                if (ClawExtraDmgField?.GetValue(c) is decimal clEx)
                    return (short)Math.Clamp((int)Math.Round(clEx), 0, 30000);
                if (c.DynamicVars.TryGetValue("Damage", out var cld))
                {
                    int baseD = c.IsUpgraded ? 4 : 3;
                    return (short)Math.Clamp((int)Math.Round(cld.BaseValue) - baseD, 0, 30000);
                }
            }
            if (c is MegaCrit.Sts2.Core.Models.Cards.GeneticAlgorithm gaCard)
            {
                return (short)Math.Clamp(gaCard.IncreasedBlock, 0, 30000);
            }
            if (entry == "GENETIC_ALGORITHM")
            {
                if (GeneticAlgIncBlockField?.GetValue(c) is int gaInc)
                    return (short)Math.Clamp(gaInc, 0, 30000);
                if (c.DynamicVars.TryGetValue("Block", out var gad))
                    return (short)Math.Clamp((int)Math.Round(gad.BaseValue) - 1, 0, 30000);
            }
            if (playedThisTurn != null && playedThisTurn.Contains(c))
            {
                if (entry == "BOUNCE") return (short)Math.Clamp(roundNum, 1, 255);
                if (entry == "BOLAS" || entry == "THRUMMING_HATCHET") return 1;
            }
            if (entry == "GOLD_AXE")
            {
                return (short)Math.Clamp(totalCardsPlayedCombat, 0, 30000);
            }
        }
        catch { }
        return 0;
    }

    internal static byte AfflictionFlagsOf(CardModel c)
    {
        try
        {
            string? a = c.Affliction?.Id.Entry?.ToUpperInvariant();
            if (string.IsNullOrEmpty(a)) return 0;
            if (a.Contains("BOUND")) return 1 << 0;
            if (a.Contains("ENTANGLED")) return 1 << 1;
            if (a.Contains("SMOG")) return 1 << 2;
            if (a.Contains("HEX")) return 1 << 3;
            if (a.Contains("RING")) return 1 << 4;
            if (a.Contains("TAINT")) return 1 << 5;
            if (a.Contains("GALVAN")) return 1 << 6;
        }
        catch { }
        return 0;
    }

    public static Player? GetLocalPlayer(RunState? s)
    {
        if (s?.Players == null || s.Players.Count == 0) return null;
        if (s.Players.Count == 1) return s.Players[0];
        try
        {
            var local = LocalContext.GetMe(s);
            if (local != null) return local;
        }
        catch { }
        return s.Players[0];
    }

    public static Creature? GetAliveAllyTarget(Player me, CombatState? cs)
    {
        if (cs?.PlayerCreatures == null) return null;
        foreach (var c in cs.PlayerCreatures)
        {
            if (c != null && c != me.Creature && c.IsAlive)
                return c;
        }
        return null;
    }

    static int CardIdOf(CardModel? c) => c != null && E2Ev3Ids.Cards.TryGetValue(c.Id.Entry, out int id) ? id : 0;
    static int MonsterIdOf(Creature? cr) => cr?.Monster != null && E2Ev3Ids.Monsters.TryGetValue(cr.Monster.Id.Entry, out int id) ? id : 0;
    static int PowerIdOf(PowerModel? p) => p != null && E2Ev3Ids.Powers.TryGetValue(p.Id.Entry, out int id) ? id : 0;
    static int RelicIdOf(RelicModel? r) => r != null && E2Ev3Ids.Relics.TryGetValue(r.Id.Entry, out int id) ? id : 0;
    static int PotionIdOf(PotionModel? p) => p != null && E2Ev3Ids.Potions.TryGetValue(p.Id.Entry, out int id) ? id : 0;
    internal static byte EnchantIdOf(CardModel? c)
    {
        try
        {
            var e = c?.Enchantment;
            if (e != null && E2Ev3Ids.Enchants.TryGetValue(e.Id.Entry, out int id)) return (byte)id;
        }
        catch { }
        return 0;
    }
    internal static byte EnchantAmtOf(CardModel? c)
    {
        try { return c?.Enchantment != null ? (byte)Math.Clamp(c.Enchantment.Amount, 0, 255) : (byte)0; }
        catch { return 0; }
    }
    internal static byte CardRarityByte(CardModel? c) => c?.Rarity switch
    {
        CardRarity.Common => 2,
        CardRarity.Uncommon => 3,
        CardRarity.Rare => 4,
        _ => 2,
    };
    static byte PotionRarityByte(PotionModel? p) => p?.Rarity switch
    {
        PotionRarity.Common => 2,
        PotionRarity.Uncommon => 3,
        PotionRarity.Rare => 4,
        _ => 2,
    };

    static readonly FieldInfo? MomentumExtraDamageField =
        typeof(MegaCrit.Sts2.Core.Models.Enchantments.Momentum).GetField("_extraDamage", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? LocalCostModsField =
        typeof(CardEnergyCost).GetField("_localModifiers", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? PaelsLegionCooldownField =
        typeof(MegaCrit.Sts2.Core.Models.Relics.PaelsLegion).GetField("_cooldown", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? KnowledgeDemonCurseCounterField =
        typeof(MegaCrit.Sts2.Core.Models.Monsters.KnowledgeDemon).GetField("_curseOfKnowledgeCounter", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? PowerInternalDataField =
        typeof(MegaCrit.Sts2.Core.Models.PowerModel).GetField("_internalData", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? RuinedHelmetUsedField =
        typeof(MegaCrit.Sts2.Core.Models.Relics.RuinedHelmet).GetField("_usedThisCombat", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? PermafrostUsedField =
        typeof(MegaCrit.Sts2.Core.Models.Relics.Permafrost).GetField("_activatedThisCombat", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? CentennialUsedField =
        typeof(MegaCrit.Sts2.Core.Models.Relics.CentennialPuzzle).GetField("_usedThisCombat", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? LavaLampDamagedField =
        typeof(MegaCrit.Sts2.Core.Models.Relics.LavaLamp).GetField("_tookDamageThisCombat", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? PaelsTearsLeftoverField =
        typeof(MegaCrit.Sts2.Core.Models.Relics.PaelsTears).GetField("_hadLeftoverEnergy", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? MiniRegentUsedField =
        typeof(MegaCrit.Sts2.Core.Models.Relics.MiniRegent).GetField("_usedThisTurn", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? RegaliteUsedField =
        typeof(MegaCrit.Sts2.Core.Models.Relics.Regalite).GetField("_usedThisTurn", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? MetronomeOrbsField =
        typeof(MegaCrit.Sts2.Core.Models.Relics.Metronome).GetField("_orbsChanneled", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? ClawExtraDmgField =
        typeof(MegaCrit.Sts2.Core.Models.Cards.Claw).GetField("_extraDamageFromClawPlays", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? GeneticAlgIncBlockField =
        typeof(MegaCrit.Sts2.Core.Models.Cards.GeneticAlgorithm).GetField("_increasedBlock", BindingFlags.Instance | BindingFlags.NonPublic);

    internal static short PowerSyncAmtOf(PowerModel pw)
    {
        if (pw is MegaCrit.Sts2.Core.Models.Powers.ToricToughnessPower ttp &&
            ttp.DynamicVars.TryGetValue("Block", out var bv))
            return (short)Math.Clamp((int)Math.Round(bv.BaseValue), 0, 32000);
        return (short)Math.Clamp(pw.Amount, -32000, 32000);
    }

    static HashSet<CardModel>? GetDampenedCards(Player me)
    {
        try
        {
            var dp = me.Creature.GetPower<MegaCrit.Sts2.Core.Models.Powers.DampenPower>();
            if (dp == null) return null;
            object? data = PowerInternalDataField?.GetValue(dp);
            if (data == null) return null;
            HashSet<CardModel>? set = null;
            foreach (var f in data.GetType().GetFields(BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic))
            {
                object? val = f.GetValue(data);
                if (val == null) continue;
                if (val is IEnumerable<CardModel> cards)
                {
                    foreach (var c in cards) (set ??= new HashSet<CardModel>(ReferenceEqualityComparer.Instance)).Add(c);
                }
                else if (val is System.Collections.IDictionary dict)
                {
                    foreach (object? k in dict.Keys)
                        if (k is CardModel ck) (set ??= new HashSet<CardModel>(ReferenceEqualityComparer.Instance)).Add(ck);
                    foreach (object? v in dict.Values)
                    {
                        if (v is CardModel cv) (set ??= new HashSet<CardModel>(ReferenceEqualityComparer.Instance)).Add(cv);
                        else if (v is IEnumerable<CardModel> cvs)
                            foreach (var c in cvs) (set ??= new HashSet<CardModel>(ReferenceEqualityComparer.Instance)).Add(c);
                    }
                }
            }
            return set;
        }
        catch { return null; }
    }

    static ushort PackCardEnchant(CardModel c)
    {
        byte eid = EnchantIdOf(c);
        if (eid == 0) return 0;
        byte eamt = EnchantAmtOf(c);
        ushort packed = (ushort)(((eid & 0x1F) << 8) | eamt);
        try
        {
            var en = c.Enchantment;
            if (en is MegaCrit.Sts2.Core.Models.Enchantments.Momentum mom)
            {
                int extra = MomentumExtraDamageField?.GetValue(mom) is int ex ? ex : 0;
                int stacks = Math.Clamp(extra / Math.Max(1, (int)eamt), 0, 7);
                packed |= (ushort)(stacks << 13);
            }
            else if (en is { Status: MegaCrit.Sts2.Core.Entities.Enchantments.EnchantmentStatus.Disabled })
            {
                packed |= 0x8000;
            }
        }
        catch { }
        return packed;
    }

    static byte CardFlagsOf(CardModel c)
    {
        byte fl = 0;
        if (c.IsUpgraded) fl |= 1;
        try
        {
            if (c.Keywords.Contains(CardKeyword.Ethereal)) fl |= 2;
            if (c.Keywords.Contains(CardKeyword.Exhaust)) fl |= 4;
            if (c.Keywords.Contains(CardKeyword.Retain)) fl |= 8;
            if (c.Keywords.Contains(CardKeyword.Innate)) fl |= 16;
        }
        catch { }
        return fl;
    }

    static readonly PropertyInfo? CardPlayFinishedWasEtherealProp =
        typeof(MegaCrit.Sts2.Core.Combat.History.Entries.CardPlayFinishedEntry).GetProperty("WasEthereal", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
    static readonly PropertyInfo? CardBaseReplayCountProp =
        typeof(CardModel).GetProperty("BaseReplayCount", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
    static readonly PropertyInfo? PlayerOstyProp =
        typeof(Player).GetProperty("Osty", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);

    static bool IsCombatRelativeCostMod(LocalCostModifier m) =>
        m.Expiration == LocalCostModifierExpiration.EndOfCombat &&
        m.Type == LocalCostType.Relative;

    static void ResolveEndOfCombatLocalCost(List<LocalCostModifier> mods, int baseC, out int permBase, out int combatDelta)
    {
        int v = baseC;
        permBase = baseC;
        combatDelta = 0;
        foreach (var m in mods)
        {
            if (m.Expiration != LocalCostModifierExpiration.EndOfCombat) continue;
            if (m.Type == LocalCostType.Relative)
            {
                combatDelta += m.Amount;
                v += m.Amount;
            }
            else if (m.Type == LocalCostType.Absolute)
            {
                int nextV = m.Modify(v);
                if (!m.IsReduceOnly || nextV < v)
                {
                    // Effective EndOfCombat Absolute modifier (Snecko/Slither/Madness/Enlightenment+) overwrites earlier AddThisCombat!
                    permBase = Math.Max(0, nextV);
                    combatDelta = 0;
                }
                v = nextV;
            }
        }
    }

    internal static sbyte CombatCostDeltaOf(CardModel c)
    {
        try
        {
            if (c.EnergyCost.CostsX || !c.EnergyCost.HasLocalModifiers || c.Id.Entry == "FRANTIC_ESCAPE") return 0;
            int baseC = c.EnergyCost.GetWithModifiers(CostModifiers.None);
            if (baseC < 0) return 0;
            if (LocalCostModsField?.GetValue(c.EnergyCost) is List<LocalCostModifier> mods && mods.Count > 0)
            {
                ResolveEndOfCombatLocalCost(mods, baseC, out _, out int combatDelta);
                return (sbyte)Math.Clamp(combatDelta, -120, 120);
            }
        }
        catch { }
        return 0;
    }

    internal static byte CardBaseReplayCountOf(CardModel c)
    {
        try
        {
            if (CardBaseReplayCountProp?.GetValue(c) is int rc && rc > 0)
                return (byte)Math.Clamp(rc, 0, 15);
        }
        catch { }
        return 0;
    }

    // Split local card energy cost modifiers cleanly into CF_FREE_TURN / CF_FREE_COMBAT / cost_override / cost_delta_until_played,
    // leaving EndOfCombat relative deltas (AddThisCombat: BansheesCry/Melancholy/Transfigure) to LiveNecroExtra.*_cost_delta_combat
    // and leaving cost_override = -1 for unmodified cards so global modifiers (Corruption/FreeAttack/BrilliantScarf/Stomp/Pinpoint/FranticEscape/Tangled/SpikedGauntlets)
    // are computed natively in cards_ironclad.hpp:get_card_cost_fast with ZERO double-counting!
    internal static void FillCardCostAndFlags(CardModel c, ref byte flags, out sbyte costOverride, out sbyte costDelta, bool isConfused = false, int attacksPlayedTurn = 0, int skillsPlayedTurn = 0)
    {
        costOverride = -1;
        costDelta = 0;
        try
        {
            if (c.EnergyCost.CostsX || !c.EnergyCost.HasLocalModifiers) return;
            int baseC = c.EnergyCost.GetWithModifiers(CostModifiers.None);
            int localC = c.EnergyCost.GetWithModifiers(CostModifiers.Local);
            if (baseC < 0 || localC < 0) return;
            if (c.Id.Entry == "FRANTIC_ESCAPE")
            {
                // FRANTIC_ESCAPE's permanent +1/play ramp is encoded in misc; only forward free-turn/free-combat flags.
                if (localC == 0 && baseC > 0) flags |= (1 << 5);
                return;
            }
            if (c.Id.Entry is "STOMP" or "PINPOINT")
            {
                // STOMP (-attacks_played_turn) and PINPOINT (-skills_played_turn) implement their per-turn discount as
                // EndOfTurn local modifiers in sts2.dll, while cards_ironclad.hpp:get_card_cost_fast ALREADY subtracts
                // attacks_played_turn / skills_played_turn! Evaluate full modifier list chronologically and align C++ cost!
                int turnDiscountCnt = c.Id.Entry == "STOMP" ? attacksPlayedTurn : skillsPlayedTurn;
                if (LocalCostModsField?.GetValue(c.EnergyCost) is List<LocalCostModifier> smods && smods.Count > 0)
                {
                    int EvalStompFull(LocalCostModifierExpiration drop)
                    {
                        int v = baseC;
                        foreach (var m in smods)
                            if ((m.Expiration & drop) == 0) v = m.Modify(v);
                        return Math.Max(0, v);
                    }
                    ResolveEndOfCombatLocalCost(smods, baseC, out int permBase, out int combatDelta);
                    int permLocal = Math.Max(0, permBase + combatDelta);
                    int nextTurn = EvalStompFull(LocalCostModifierExpiration.EndOfTurn);
                    int afterPlay = EvalStompFull(LocalCostModifierExpiration.WhenPlayed);
                    if (localC == 0 && nextTurn == 0 && afterPlay == 0 && permLocal == 0 && baseC > 0 && combatDelta == 0)
                    {
                        if (isConfused || c.Enchantment?.Id.Entry is "SLITHER" or "TEZCATARAS_EMBER") costOverride = 0;
                        else flags |= (1 << 6);
                        return;
                    }
                    int expectedNextC = Math.Max(0, nextTurn - turnDiscountCnt);
                    if (localC == 0 && expectedNextC > 0)
                    {
                        flags |= (1 << 5); // CF_FREE_TURN
                        if (permBase != baseC) costOverride = (sbyte)Math.Clamp(permBase, 0, 10);
                        int remDelta = nextTurn - (permBase + combatDelta);
                        if (remDelta != 0) costDelta = (sbyte)Math.Clamp(remDelta, -120, 120);
                        return;
                    }
                    if (permBase != baseC) costOverride = (sbyte)Math.Clamp(permBase, 0, 10);
                    int expectedUnclamped = permBase + combatDelta - turnDiscountCnt;
                    if (Math.Max(0, expectedUnclamped) != localC)
                    {
                        costDelta = (sbyte)Math.Clamp(localC - expectedUnclamped, -120, 120);
                    }
                    else if (nextTurn != permLocal)
                    {
                        int remDelta = nextTurn - (permBase + combatDelta);
                        if (remDelta != 0 && Math.Max(0, expectedUnclamped + remDelta) == localC)
                            costDelta = (sbyte)Math.Clamp(remDelta, -120, 120);
                    }
                }
                return;
            }
            if (LocalCostModsField?.GetValue(c.EnergyCost) is List<LocalCostModifier> mods && mods.Count > 0)
            {
                bool anyNonCombatRel = false;
                foreach (var m in mods)
                    if (!IsCombatRelativeCostMod(m)) { anyNonCombatRel = true; break; }
                // Pure AddThisCombat modifiers (BansheesCry, Melancholy, Transfigure) belong exclusively in cost_delta_combat!
                if (!anyNonCombatRel)
                {
                    if (c.CanonicalStarCost > 0 && !c.HasStarCostX && c.CurrentStarCost == 0 && baseC == 0 && localC == 0)
                    {
                        if (c.GetStarCostThisCombat() == 0) flags |= (1 << 6);
                        else flags |= (1 << 5);
                    }
                    return;
                }

                // Evaluate FULL modifier list chronologically (exact sts2.dll CardEnergyCost.GetWithModifiers order!)
                int EvalFull(LocalCostModifierExpiration drop)
                {
                    int v = baseC;
                    foreach (var m in mods)
                        if ((m.Expiration & drop) == 0) v = m.Modify(v);
                    return Math.Max(0, v);
                }
                ResolveEndOfCombatLocalCost(mods, baseC, out int permBase, out int combatDelta);
                int permLocal = Math.Max(0, permBase + combatDelta);
                int curLocal = EvalFull(0);
                int nextTurn = EvalFull(LocalCostModifierExpiration.EndOfTurn);
                int afterPlay = EvalFull(LocalCostModifierExpiration.WhenPlayed);

                if (curLocal == 0 && nextTurn != 0)
                {
                    // Free this turn (e.g. LiquidMemories, Discovery, MummifiedHand, InfernalBlade, Flatten, Potions)
                    flags |= (1 << 5); // CF_FREE_TURN
                    if (permBase != baseC) costOverride = (sbyte)Math.Clamp(permBase, 0, 10);
                    int remDelta = nextTurn - (permBase + combatDelta);
                    if (remDelta != 0) costDelta = (sbyte)Math.Clamp(remDelta, -120, 120);
                    return;
                }
                if (curLocal == 0 && nextTurn == 0 && afterPlay == 0 && permLocal == 0 && baseC > 0 && combatDelta == 0)
                {
                    // Permanent 0-cost this combat (Madness, TouchOfInsanity, Enlightenment+): set CF_FREE_COMBAT for obs f[1],
                    // except Snecko/Confused, Slither, TezcatarasEmber, AdaptiveStrike, & MomentumStrike which use costOverride = 0!
                    if (isConfused || c.Enchantment?.Id.Entry is "SLITHER" or "TEZCATARAS_EMBER" ||
                        c.Id.Entry is "ADAPTIVE_STRIKE" or "MOMENTUM_STRIKE") costOverride = 0;
                    else flags |= (1 << 6); // CF_FREE_COMBAT
                    return;
                }
                if (permBase != baseC)
                {
                    costOverride = (sbyte)Math.Clamp(permBase, 0, 10);
                }
                if (afterPlay != curLocal || nextTurn != curLocal || curLocal != permLocal)
                {
                    // Transient modifier (e.g. Forethought, Setup, Enlightenment, Bookmark, SneckoOil, Discovery+Transfigure, Forethought+Flatten):
                    // choose costDelta so C++ computes max(0, permBase + combatDelta + costDelta) == curLocal identically!
                    int dCur = curLocal - (permBase + combatDelta);
                    if (dCur != 0) costDelta = (sbyte)Math.Clamp(dCur, -120, 120);
                }
                return;
            }
            if (localC != baseC)
                costOverride = (sbyte)Math.Clamp(localC, 0, 10);
            // P1-9: 0-energy Star cards made free (TouchOfInsanity SetToFreeThisCombat / SetToFreeThisTurn) across Hand/Draw/Discard!
            if (c.CanonicalStarCost > 0 && !c.HasStarCostX && c.CurrentStarCost == 0 && baseC == 0 && localC == 0)
            {
                if (c.GetStarCostThisCombat() == 0) flags |= (1 << 6); // CF_FREE_COMBAT
                else flags |= (1 << 5); // CF_FREE_TURN
            }
        }
        catch { }
    }

    static readonly FieldInfo? TeaDiscCombatsField = typeof(MegaCrit.Sts2.Core.Models.Relics.TeaOfDiscourtesy).GetField("_combatsLeft", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly PropertyInfo? FurCoatCoordsSetProp = typeof(MegaCrit.Sts2.Core.Models.Relics.FurCoat).GetProperty("FurCoatCoordsSet", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
    static readonly PropertyInfo? FurCoatRowsProp = typeof(MegaCrit.Sts2.Core.Models.Relics.FurCoat).GetProperty("FurCoatCoordRows", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
    static readonly PropertyInfo? FurCoatColsProp = typeof(MegaCrit.Sts2.Core.Models.Relics.FurCoat).GetProperty("FurCoatCoordCols", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
    static readonly FieldInfo? MusicBoxUsedField = typeof(MegaCrit.Sts2.Core.Models.Relics.MusicBox).GetField("_wasUsedThisTurn", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? PaelsEyeUsedField = typeof(MegaCrit.Sts2.Core.Models.Relics.PaelsEye).GetField("_usedThisCombat", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? EndlessConveyorGrabsField = typeof(MegaCrit.Sts2.Core.Models.Events.EndlessConveyor).GetField("_numOfGrabs", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? EndlessConveyorDishField = typeof(MegaCrit.Sts2.Core.Models.Events.EndlessConveyor).GetField("_currentDish", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? ColossalFlowerDigsField = typeof(MegaCrit.Sts2.Core.Models.Events.ColossalFlower).GetField("_numberOfDigs", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly PropertyInfo? ThermaeDrinkRelicProp = typeof(MegaCrit.Sts2.Core.Models.Events.ThermaeNonupeipe).GetProperty("DrinkRelic", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
    static readonly FieldInfo? SlipperyBridgeHoldOnsField = typeof(MegaCrit.Sts2.Core.Models.Events.SlipperyBridge).GetField("_numberOfHoldOns", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? SlipperyBridgeCardField = typeof(MegaCrit.Sts2.Core.Models.Events.SlipperyBridge).GetField("_randomCardToLose", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly PropertyInfo? SlipperyBridgeHpLossProp = typeof(MegaCrit.Sts2.Core.Models.Events.SlipperyBridge).GetProperty("CurrentHpLoss", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
    static readonly FieldInfo? AbyssalBathsLingerField = typeof(MegaCrit.Sts2.Core.Models.Events.AbyssalBaths).GetField("_lingerCount", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? TabletOfTruthDecipherField = typeof(MegaCrit.Sts2.Core.Models.Events.TabletOfTruth).GetField("_decipherCount", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? TinkerTimeTypeField = typeof(MegaCrit.Sts2.Core.Models.Events.TinkerTime).GetField("_chosenCardType", BindingFlags.Instance | BindingFlags.NonPublic);
    static readonly FieldInfo? RelicTraderOwnedField = typeof(MegaCrit.Sts2.Core.Models.Events.RelicTrader).GetField("_ownedRelics", BindingFlags.Instance | BindingFlags.NonPublic);

    static void SyncLiveRun(IntPtr rsPtr, RunState s, Player me, ref LiveRunSyncState r, IntPtr cb, IntPtr ext,
        int cardRewardCanReroll = 0, int[]? evGiveRelicIds = null, IReadOnlyList<CardModel>? handCardsOverride = null,
        HashSet<CardModel>? skipDeckCards = null)
    {
        if (rsPtr == IntPtr.Zero)
        {
            EnsureRunStatePtr();
            rsPtr = _rsPtr;
        }
        if (rsPtr == IntPtr.Zero) return;
        e2e_v2_sync_live_run(rsPtr, ref r, cb, ext);
        try
        {
            float rareOff = (float)me.PlayerOdds.CardRarity.CurrentValue;
            var unk = s.Odds.UnknownMapPoint;
            float unkMon = (float)unk.MonsterOdds;
            float unkTreas = (float)unk.TreasureOdds;
            float unkShop = (float)unk.ShopOdds;
            float potOdds = (float)me.PlayerOdds.PotionReward.CurrentValue;
            int jossCtr = -1;
            foreach (var rel in me.Relics)
            {
                if (!rel.IsMelted && rel.Id.Entry == "JOSS_PAPER")
                {
                    jossCtr = Math.Clamp(rel.DisplayAmount, 0, 4);
                    break;
                }
            }
            e2e_v2_set_run_odds(rsPtr, rareOff, unkMon, unkTreas, unkShop, potOdds, jossCtr);

            // Populate full v3.1 LiveRunV31Extra (all globals[129..159], relic_bits[192..207], FurCoat map bits, RelicTrader/Ranwid dst, Driftwood)
            LiveRunV31Extra vx = default;
            vx.fur_coat_act = -1;
            vx.golden_compass_act = -1;
            vx.fake_tea_set_ready = -1;
            vx.pollinous_core_ctr = -1;
            vx.fake_happy_flower_ctr = -1;
            vx.card_reward_can_reroll = cardRewardCanReroll;
            if (evGiveRelicIds != null)
            {
                for (int gi = 0; gi < 3 && gi < evGiveRelicIds.Length; gi++)
                    vx.event_give_relic_ids[gi] = evGiveRelicIds[gi];
            }
            int waxCount = 0, waxMelted = 0;
            foreach (var rel in me.Relics)
            {
                if (rel.IsWax)
                {
                    waxCount++;
                    if (rel.IsMelted) waxMelted++;
                }
                if (rel.IsMelted) continue;
                switch (rel)
                {
                    case MegaCrit.Sts2.Core.Models.Relics.BoneTea bt:
                        vx.bone_tea_left = Math.Max(0, bt.CombatsLeft); break;
                    case MegaCrit.Sts2.Core.Models.Relics.EmberTea et:
                        vx.ember_tea_left = Math.Max(0, et.CombatsLeft); break;
                    case MegaCrit.Sts2.Core.Models.Relics.TeaOfDiscourtesy td:
                        vx.tea_discourtesy_left = Math.Max(0, TeaDiscCombatsField?.GetValue(td) is int tdc ? tdc : td.DisplayAmount); break;
                    case MegaCrit.Sts2.Core.Models.Relics.FurCoat fc:
                        vx.fur_coat_act = fc.FurCoatActIndex;
                        if (FurCoatCoordsSetProp?.GetValue(fc) is true &&
                            FurCoatRowsProp?.GetValue(fc) is int[] fcRows &&
                            FurCoatColsProp?.GetValue(fc) is int[] fcCols)
                        {
                            int nfc = Math.Min(fcRows.Length, fcCols.Length);
                            for (int fi = 0; fi < nfc; fi++)
                            {
                                int row = fcRows[fi];
                                int col = fcCols[fi];
                                if (row >= 0 && row < 19 && col >= 0 && col < 7)
                                    vx.fur_coat_marked[row] |= (byte)(1 << col);
                            }
                        }
                        break;
                    case MegaCrit.Sts2.Core.Models.Relics.SwordOfStone sos:
                        vx.sword_of_stone_elites = Math.Max(0, sos.ElitesDefeated); break;
                    case MegaCrit.Sts2.Core.Models.Relics.PaelsWing pw:
                        vx.paels_wing_sacrifices = Math.Max(0, pw.RewardsSacrificed); break;
                    case MegaCrit.Sts2.Core.Models.Relics.PaelsTooth pt:
                        vx.paels_tooth_count = Math.Max(0, pt.DisplayAmount); break;
                    case MegaCrit.Sts2.Core.Models.Relics.WongosMysteryTicket wt:
                        vx.wongo_ticket_combats_left = wt.GaveRelic ? 0 : Math.Max(0, 5 - wt.CombatsFinished); break;
                    case MegaCrit.Sts2.Core.Models.Relics.ToyBox tb:
                        vx.toy_box_combats_seen = Math.Max(0, tb.CombatsSeen); break;
                    case MegaCrit.Sts2.Core.Models.Relics.GoldenCompass gc:
                        vx.golden_compass_act = gc.GoldenPathAct; break;
                    case MegaCrit.Sts2.Core.Models.Relics.FakeVenerableTeaSet fts:
                        vx.fake_tea_set_ready = fts.GainEnergyInNextCombat ? 1 : 0; break;
                    case MegaCrit.Sts2.Core.Models.Relics.PollinousCore pc:
                        vx.pollinous_core_ctr = Math.Clamp(pc.TurnsSeen, 0, 3); break;
                    case MegaCrit.Sts2.Core.Models.Relics.FakeHappyFlower fhf:
                        vx.fake_happy_flower_ctr = Math.Clamp(fhf.TurnsSeen, 0, 4); break;
                    case MegaCrit.Sts2.Core.Models.Relics.LavaLamp ll:
                        if (ll.TookDamageThisCombat) vx.extra_rrf2 |= (1u << 4); break;
                    case MegaCrit.Sts2.Core.Models.Relics.MusicBox mb:
                        if (MusicBoxUsedField?.GetValue(mb) is true) vx.extra_rrf2 |= (1u << 5); break;
                    case MegaCrit.Sts2.Core.Models.Relics.PaelsEye pe:
                        if (PaelsEyeUsedField?.GetValue(pe) is true) vx.extra_rrf2 |= (1u << 6); break;
                }
            }
            vx.toy_box_wax_count = waxCount;
            vx.toy_box_wax_melted = waxMelted;
            if (s.CurrentRoom is EventRoom evRmTag)
            {
                EventModel? localEv = null;
                try
                {
                    var evSync = RunManager.Instance?.EventSynchronizer;
                    if (evSync != null) localEv = evSync.GetEventForPlayer(me);
                    if (localEv == null && (s.Players.Count <= 1 || MegaCrit.Sts2.Core.Context.LocalContext.IsMe(me)))
                        localEv = evSync?.GetLocalEvent() ?? evRmTag.LocalMutableEvent;
                }
                catch
                {
                    if (s.Players.Count <= 1 || MegaCrit.Sts2.Core.Context.LocalContext.IsMe(me))
                        localEv = evRmTag.LocalMutableEvent;
                }
                if (localEv is MegaCrit.Sts2.Core.Models.Events.EndlessConveyor ec && EndlessConveyorGrabsField?.GetValue(ec) is int nGrabs)
                    vx.endless_conveyor_grabs = Math.Max(0, nGrabs);
                else if (localEv is MegaCrit.Sts2.Core.Models.Events.SlipperyBridge sb && SlipperyBridgeHoldOnsField?.GetValue(sb) is int nHold)
                    vx.event_page_step = Math.Max(0, nHold);
                else if (localEv is MegaCrit.Sts2.Core.Models.Events.AbyssalBaths ab && AbyssalBathsLingerField?.GetValue(ab) is int nLinger)
                    vx.event_page_step = Math.Max(0, nLinger);
                else if (localEv is MegaCrit.Sts2.Core.Models.Events.TabletOfTruth tot && TabletOfTruthDecipherField?.GetValue(tot) is int nDeciph)
                    vx.event_page_step = Math.Clamp(nDeciph, 0, 5);
                else if (localEv is MegaCrit.Sts2.Core.Models.Events.TinkerTime tt && TinkerTimeTypeField?.GetValue(tt) is CardType ct && ct != CardType.None)
                    vx.event_page_step = 1;
                if (CombatManager.Instance.IsInProgress)
                {
                    string evEncKey = (CombatManager.Instance.DebugOnlyGetState()?.Encounter?.Id.Entry ?? evRmTag.CanonicalEvent?.Id.Entry ?? "").ToUpperInvariant();
                    if (evEncKey.Contains("FAKE_MERCHANT")) vx.event_combat_tag = 6;
                    else if (evEncKey.Contains("MYSTERIOUS_KNIGHT")) vx.event_combat_tag = 7;
                    else if (evEncKey.Contains("BATTLEWORN_DUMMY")) vx.event_combat_tag = 4;
                }
            }
            else if (s.CurrentRoom is CombatRoom crTag)
            {
                string encKey = (crTag.Encounter?.Id.Entry ?? "").ToUpperInvariant();
                if (encKey.Contains("FAKE_MERCHANT")) vx.event_combat_tag = 6;
                else if (encKey.Contains("MYSTERIOUS_KNIGHT")) vx.event_combat_tag = 7;
                else if (encKey.Contains("BATTLEWORN_DUMMY")) vx.event_combat_tag = 4;
            }
            e2e_v3_set_v31_extra(rsPtr, ref vx);
            CombatState? liveCs = (s.CurrentRoom as CombatRoom)?.CombatState
                ?? (CombatManager.Instance.IsInProgress ? CombatManager.Instance.DebugOnlyGetState() : null);
            if (cb != IntPtr.Zero && liveCs != null && me.PlayerCombatState is { } pcs)
            {
                var cs = liveCs;
                ushort histLastAtk = 0;
                int manualCp = 0;
                foreach (var h in CombatManager.Instance.History.Entries)
                {
                    if (h is MegaCrit.Sts2.Core.Combat.History.Entries.CardPlayStartedEntry cps &&
                        cps.CardPlay.Card.Owner == me && cps.HappenedThisTurn(cs))
                    {
                        if (!cps.CardPlay.IsAutoPlay) manualCp++;
                        var cc = cps.CardPlay.Card;
                        if (cc.Type == CardType.Attack && !cc.IsDupe)
                        {
                            int cid = CardIdOf(cc);
                            if (cid > 0) histLastAtk = (ushort)((cid & 0x7FFF) | (cc.IsUpgraded ? 0x8000 : 0));
                        }
                    }
                }
                int paelsCd = -1, fakeFlower = -1, fakeTea = -1, pollCore = -1;
                foreach (var rel in me.Relics)
                {
                    if (rel.IsMelted) continue;
                    string re = rel.Id.Entry;
                    if (re == "PAELS_LEGION" && PaelsLegionCooldownField?.GetValue(rel) is int cd)
                        paelsCd = Math.Clamp(cd, 0, 2);
                    else if (re == "FAKE_HAPPY_FLOWER")
                        fakeFlower = Math.Clamp(rel.DisplayAmount, 0, 4);
                    else if (re == "FAKE_VENERABLE_TEA_SET")
                        fakeTea = rel.Status == MegaCrit.Sts2.Core.Entities.Relics.RelicStatus.Active ? 1 : 0;
                    else if (re == "POLLINOUS_CORE")
                        pollCore = Math.Clamp(rel.DisplayAmount, 0, 3);
                }
                uint dHand = 0;
                ulong dDraw = 0, dDisc = 0;
                var dampSet = GetDampenedCards(me);
                if (dampSet != null && dampSet.Count > 0)
                {
                    var dHandSrc = handCardsOverride ?? pcs.Hand.Cards;
                    int idx = 0;
                    foreach (var c in dHandSrc) { if (idx >= 10) break; if (dampSet.Contains(c)) dHand |= (1u << idx); idx++; }
                    idx = 0;
                    foreach (var c in pcs.DrawPile.Cards) { if (idx >= 64) break; if (dampSet.Contains(c)) dDraw |= (1UL << idx); idx++; }
                    idx = 0;
                    foreach (var c in pcs.DiscardPile.Cards) { if (idx >= 64) break; if (dampSet.Contains(c)) dDisc |= (1UL << idx); idx++; }
                }
                e2e_v2_set_combat_extra(rsPtr, histLastAtk, manualCp, paelsCd, fakeFlower, fakeTea, pollCore, dHand, dDraw, dDisc);
            }

            // Sync character flag (0=Ironclad, 1=Silent, 2=Fool, 3=Necrobinder, 4=Regent, 5=Defect), Silent combat counters, Sly masks, Nightmare queued cards, and FULL untruncated powers!
            LiveSilentExtra sx = default;
            sx.character = string.Equals(me.Character?.Id.Entry, "SILENT", StringComparison.OrdinalIgnoreCase)
                ? 1
                : (string.Equals(me.Character?.Id.Entry, "FOOL", StringComparison.OrdinalIgnoreCase)
                    ? 2
                    : (string.Equals(me.Character?.Id.Entry, "NECROBINDER", StringComparison.OrdinalIgnoreCase)
                        ? 3
                        : (string.Equals(me.Character?.Id.Entry, "REGENT", StringComparison.OrdinalIgnoreCase)
                            ? 4
                            : (string.Equals(me.Character?.Id.Entry, "DEFECT", StringComparison.OrdinalIgnoreCase) ? 5 : 0))));
            if (cb != IntPtr.Zero && liveCs != null && me.PlayerCombatState is { } pcsS)
            {
                var csS = liveCs;
                int drawnC = 0, shivT = 0, discT = 0, slyT = 0;
                foreach (var h in CombatManager.Instance.History.Entries)
                {
                    if (h is MegaCrit.Sts2.Core.Combat.History.Entries.CardDrawnEntry cd && cd.Card.Owner == me)
                    {
                        drawnC++;
                    }
                    else if (h is MegaCrit.Sts2.Core.Combat.History.Entries.CardDiscardedEntry cdi && cdi.Card.Owner == me && cdi.HappenedThisTurn(csS))
                    {
                        discT++;
                    }
                    else if (h is MegaCrit.Sts2.Core.Combat.History.Entries.CardPlayStartedEntry cps2 && cps2.CardPlay.Card.Owner == me && cps2.HappenedThisTurn(csS))
                    {
                        var cc = cps2.CardPlay.Card;
                        if (cc.Id.Entry == "SHIV") shivT++;
                        if (cps2.CardPlay.IsAutoPlay && cc.Keywords.Contains(CardKeyword.Sly)) slyT++;
                    }
                }
                sx.cards_drawn_combat = (ushort)Math.Clamp(drawnC, 0, 65000);
                sx.shivs_played_turn = (byte)Math.Clamp(shivT, 0, 255);
                sx.discards_this_turn = (byte)Math.Clamp(discT, 0, 255);
                sx.sly_triggered_turn = (byte)Math.Clamp(slyT, 0, 255);

                var sHandSrc = handCardsOverride ?? pcsS.Hand.Cards;
                int idxS = 0;
                bool hasMasterPlanner = PowAmt(me.Creature, "MASTER_PLANNER_POWER") > 0;
                foreach (var c in sHandSrc)
                {
                    if (idxS >= 10) break;
                    if (c.Keywords.Contains(CardKeyword.Sly))
                    {
                        sx.sly_hand_mask |= (1u << idxS);
                        if (hasMasterPlanner) sx.sly_combat_hand_mask |= (1u << idxS);
                    }
                    idxS++;
                }
                idxS = 0;
                foreach (var c in pcsS.DrawPile.Cards) { if (idxS >= 64) break; if (c.Keywords.Contains(CardKeyword.Sly)) sx.sly_draw_mask |= (1UL << idxS); idxS++; }
                idxS = 0;
                foreach (var c in pcsS.DiscardPile.Cards) { if (idxS >= 64) break; if (c.Keywords.Contains(CardKeyword.Sly)) sx.sly_disc_mask |= (1UL << idxS); idxS++; }

                int npS = 0;
                foreach (var pw in me.Creature.Powers)
                {
                    int pid = PowerIdOf(pw);
                    short pamt = PowerSyncAmtOf(pw);
                    if (pid > 0 && pamt != 0)
                    {
                        bool merged = false;
                        for (int k = 0; k < npS; k++)
                        {
                            if (sx.extra_p_pow_ids[k] == (ushort)pid)
                            {
                                sx.extra_p_pow_amts[k] = (short)Math.Clamp(sx.extra_p_pow_amts[k] + pamt, -32000, 32000);
                                merged = true;
                                break;
                            }
                        }
                        if (!merged && npS < 32)
                        {
                            sx.extra_p_pow_ids[npS] = (ushort)pid;
                            sx.extra_p_pow_amts[npS] = pamt;
                            npS++;
                        }
                    }
                    if (pw.Id.Entry == "NIGHTMARE_POWER" && sx.nightmare_count < 8)
                    {
                        try
                        {
                            object? ndata = PowerInternalDataField?.GetValue(pw);
                            if (ndata != null)
                            {
                                foreach (var f in ndata.GetType().GetFields(BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic))
                                {
                                    if (f.GetValue(ndata) is CardModel nmCard)
                                    {
                                        int nmi = sx.nightmare_count++;
                                        sx.nightmare_ids[nmi] = (ushort)CardIdOf(nmCard);
                                        sx.nightmare_flags[nmi] = CardFlagsOf(nmCard);
                                        sx.nightmare_ench[nmi] = PackCardEnchant(nmCard);
                                        sx.nightmare_misc[nmi] = CardMiscOf(nmCard, 0);
                                        sx.nightmare_copies[nmi] = (byte)Math.Clamp(pw.Amount > 0 ? pw.Amount : 3, 1, 10);
                                        break;
                                    }
                                }
                            }
                        }
                        catch { }
                    }
                }
                sx.extra_p_pow_count = npS;

                bool filterDead = csS.Enemies.Count > 6;
                int nei = 0;
                foreach (var crE in csS.Enemies)
                {
                    if (nei >= 6) break;
                    if (filterDead && !crE.IsAlive &&
                        crE.Monster is not MegaCrit.Sts2.Core.Models.Monsters.TestSubject &&
                        crE.Monster is not MegaCrit.Sts2.Core.Models.Monsters.DecimillipedeSegment)
                        continue;
                    int epc = 0;
                    foreach (var pw in crE.Powers)
                    {
                        int pid = PowerIdOf(pw);
                        if (pid > 0 && pw.Amount != 0 && epc < 12)
                        {
                            sx.extra_e_pow_ids[nei * 12 + epc] = (ushort)pid;
                            sx.extra_e_pow_amts[nei * 12 + epc] = (short)Math.Clamp(pw.Amount, -32000, 32000);
                            epc++;
                        }
                    }
                    sx.extra_e_pow_count[nei] = epc;
                    nei++;
                }
            }
            e2e_v3_set_silent_extra(rsPtr, ref sx);

            // Sync Fool combat & deck-misc extra state (arrows, melodies, orbs, impaled, lullaby/yah/baton/encore/ennui, ShowOff/TheScythe misc)
            LiveFoolExtra fx = default;
            int fdi = 0;
            foreach (var dc in me.Deck.Cards)
            {
                if (fdi >= 80) break;
                if (skipDeckCards != null && skipDeckCards.Contains(dc)) continue;
                fx.deck_misc[fdi++] = CardMiscOf(dc, 0);
            }
            if (cb != IntPtr.Zero && liveCs != null && me.PlayerCombatState is { } pcsF)
            {
                var csF = liveCs;
                fx.arrow_slots_total = (byte)Math.Clamp(pcsF.Arrows.Count, 0, 20);
                fx.arrow_slots_avail = (byte)Math.Clamp(pcsF.AvailableArrowCount, 0, 20);

                int wahT = 0, choT = 0, kiT = 0, sadGen = 0, melodyEpoch = 0;
                foreach (var h in CombatManager.Instance.History.Entries)
                {
                    if (h.GetType().Name == "MelodiesLostEntry" && h.HappenedThisTurn(csF))
                    {
                        var actorProp = h.GetType().GetProperty("Actor", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
                        if (actorProp != null && ReferenceEquals(actorProp.GetValue(h), me.Creature))
                        {
                            wahT = 0; choT = 0; kiT = 0;
                            melodyEpoch++;
                        }
                    }
                    else if (h is MegaCrit.Sts2.Core.Combat.History.Entries.CardPlayStartedEntry cpsF &&
                        cpsF.CardPlay.Card.Owner == me && cpsF.HappenedThisTurn(csF))
                    {
                        var ccF = cpsF.CardPlay.Card;
                        if (ccF.Tags.Contains(CardTag.Wah)) wahT++;
                        if (ccF.Tags.Contains(CardTag.Cho)) choT++;
                        if (ccF.Tags.Contains(CardTag.Ki)) kiT++;
                    }
                    else if (h is MegaCrit.Sts2.Core.Combat.History.Entries.CardGeneratedEntry cgF &&
                             cgF.Card.Id.Entry == "SADNESS" && (cgF.Creator == me || cgF.Card.Owner == me))
                    {
                        sadGen++;
                    }
                }
                fx.wah_started_turn = (byte)Math.Clamp(wahT, 0, 255);
                fx.cho_started_turn = (byte)Math.Clamp(choT, 0, 255);
                fx.ki_started_turn = (byte)Math.Clamp(kiT, 0, 255);
                fx.sadness_generated_combat = (byte)Math.Clamp(sadGen, 0, 255);

                byte ftf = 0;
                foreach (var pw in me.Creature.Powers)
                {
                    if (pw is MegaCrit.Sts2.Core.Models.Powers.LullabyPower lp)
                    {
                        // v0.115.0: Data.paidCompletions (HashSet<int>) tracks per-epoch completions; fallback to legacy _proccdThisTurn
                        bool lPaid = false;
                        try
                        {
                            object? ldata = PowerInternalDataField?.GetValue(lp);
                            if (ldata != null)
                            {
                                var pcF = ldata.GetType().GetField("paidCompletions", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
                                if (pcF?.GetValue(ldata) is System.Collections.Generic.HashSet<int> paidSet && paidSet.Contains(melodyEpoch))
                                    lPaid = true;
                            }
                        }
                        catch { }
                        if (!lPaid)
                        {
                            var lf = lp.GetType().GetField("_proccdThisTurn", BindingFlags.Instance | BindingFlags.NonPublic | BindingFlags.Public);
                            if (lf != null && lf.GetValue(lp) is bool lb && lb) lPaid = true;
                        }
                        if (lPaid) ftf |= 1;
                    }
                    else if (pw is MegaCrit.Sts2.Core.Models.Powers.EncorePower ep)
                    {
                        try
                        {
                            object? edata = PowerInternalDataField?.GetValue(ep);
                            if (edata != null)
                            {
                                var nf = edata.GetType().GetField("numberOfCardsPlayedSinceApplied", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
                                if (nf != null && nf.GetValue(edata) is int played)
                                    fx.encore_played_since = (byte)Math.Clamp(played, 0, 255);
                            }
                        }
                        catch { }
                    }
                    else if (pw is MegaCrit.Sts2.Core.Models.Powers.EnnuiPower enp)
                    {
                        if (enp.DynamicVars.TryGetValue("Cards", out var cv))
                            fx.ennui_sadness_amt = (byte)Math.Clamp((int)Math.Round(cv.BaseValue), 0, 255);
                    }
                    else if (pw is MegaCrit.Sts2.Core.Models.Powers.ToricToughnessPower ttp)
                    {
                        fx.toric_turns = (byte)Math.Clamp(ttp.Amount, 1, 255);
                    }
                    else if (pw is MegaCrit.Sts2.Core.Models.Powers.AutomationPower apw)
                    {
                        fx.automation_cards_left = (byte)Math.Clamp(apw.DisplayAmount, 1, 20);
                    }
                }
                foreach (var rel in me.Relics)
                {
                    if (rel is MegaCrit.Sts2.Core.Models.Relics.ConductorsBaton cbRel)
                    {
                        // v0.115.0: _triggeredCompletions (HashSet<int>) tracks per-epoch triggers; fallback to legacy _triggeredThisTurn
                        bool bPaid = false;
                        try
                        {
                            var tcF = cbRel.GetType().GetField("_triggeredCompletions", BindingFlags.Instance | BindingFlags.NonPublic | BindingFlags.Public);
                            if (tcF?.GetValue(cbRel) is System.Collections.Generic.HashSet<int> trigSet && trigSet.Contains(melodyEpoch))
                                bPaid = true;
                        }
                        catch { }
                        if (!bPaid)
                        {
                            var bf = cbRel.GetType().GetField("_triggeredThisTurn", BindingFlags.Instance | BindingFlags.NonPublic | BindingFlags.Public);
                            if (bf != null && bf.GetValue(cbRel) is bool btb && btb) bPaid = true;
                        }
                        if (bPaid) ftf |= 4;
                    }
                }
                fx.fool_turn_flags = ftf;

                if (pcsF.OrbQueue != null)
                {
                    fx.orb_slot_count = (byte)Math.Clamp(pcsF.OrbQueue.Capacity, 0, 10);
                    int oc = 0;
                    foreach (var orb in pcsF.OrbQueue.Orbs)
                    {
                        if (oc >= 10) break;
                        byte ot = 0;
                        short chg = 0;
                        if (orb is MegaCrit.Sts2.Core.Models.Orbs.LightningOrb) { ot = 1; chg = 0; }
                        else if (orb is MegaCrit.Sts2.Core.Models.Orbs.FrostOrb) { ot = 2; chg = 0; }
                        else if (orb is MegaCrit.Sts2.Core.Models.Orbs.DarkOrb dorb)
                        {
                            ot = 3;
                            var evf = dorb.GetType().GetField("_evokeVal", BindingFlags.Instance | BindingFlags.NonPublic);
                            chg = (short)Math.Clamp((int)Math.Round(evf?.GetValue(dorb) is decimal dv ? dv : dorb.EvokeVal), 0, 30000);
                        }
                        else if (orb is MegaCrit.Sts2.Core.Models.Orbs.PlasmaOrb) { ot = 4; chg = 0; }
                        else if (orb is MegaCrit.Sts2.Core.Models.Orbs.GlassOrb gorb)
                        {
                            ot = 5;
                            var pvf = gorb.GetType().GetField("_passiveVal", BindingFlags.Instance | BindingFlags.NonPublic);
                            chg = (short)Math.Clamp((int)Math.Round(pvf?.GetValue(gorb) is decimal pv ? pv : gorb.PassiveVal), 0, 30000);
                        }
                        if (ot > 0)
                        {
                            fx.orb_types[oc] = ot;
                            fx.orb_charges[oc] = chg;
                            oc++;
                        }
                    }
                    fx.orb_count = (byte)oc;
                }

                bool filterDeadF = csF.Enemies.Count > 6;
                int neiF = 0;
                foreach (var crE in csF.Enemies)
                {
                    if (neiF >= 6) break;
                    if (filterDeadF && !crE.IsAlive &&
                        crE.Monster is not MegaCrit.Sts2.Core.Models.Monsters.TestSubject &&
                        crE.Monster is not MegaCrit.Sts2.Core.Models.Monsters.DecimillipedeSegment)
                        continue;
                    foreach (var pw in crE.Powers)
                    {
                        if (pw is MegaCrit.Sts2.Core.Models.Powers.ImpaledPower ip)
                        {
                            fx.enemy_impaled_arrows[neiF] = (byte)Math.Clamp(ip.Arrows.Count, 0, 250);
                            fx.enemy_impaled_hit_ctr[neiF] = (byte)Math.Clamp(ip.HitCounter, 0, 10);
                        }
                    }
                    neiF++;
                }
            }
            e2e_v3_set_fool_extra(rsPtr, ref fx);

            // Sync Necrobinder Osty, per-combat counters, AddThisCombat cost deltas & BaseReplayCount (8th ABI)
            LiveNecroExtra nx = default;
            if (cb != IntPtr.Zero && liveCs != null && me.PlayerCombatState is { } pcsN)
            {
                var csN = liveCs;
                Creature? ostyRef = null;
                try
                {
                    if (PlayerOstyProp?.GetValue(me) is Creature osty)
                    {
                        ostyRef = osty;
                        nx.osty_ever_summoned = 1;
                        nx.osty_hp = (short)Math.Clamp(osty.CurrentHp, 0, 30000);
                        nx.osty_max_hp = (short)Math.Clamp(osty.MaxHp, 0, 30000);
                        nx.osty_alive = (osty.IsAlive && osty.CurrentHp > 0) ? (byte)1 : (byte)0;
                    }
                }
                catch { }
                int ethC = 0, atkT = 0, ostyAtkT = 0, nonInitDrawT = 0;
                byte ntf = 0;
                var fetchPlayedTurn = new HashSet<CardModel>(ReferenceEqualityComparer.Instance);
                foreach (var h in CombatManager.Instance.History.Entries)
                {
                    if (h is MegaCrit.Sts2.Core.Combat.History.Entries.CardPlayFinishedEntry cpfN &&
                        cpfN.CardPlay.Card.Owner == me)
                    {
                        bool wasEth = CardPlayFinishedWasEtherealProp?.GetValue(cpfN) is bool we
                            ? we
                            : cpfN.CardPlay.Card.Keywords.Contains(CardKeyword.Ethereal);
                        if (wasEth) ethC++;
                        if (cpfN.CardPlay.Card.Id.Entry == "FETCH" && cpfN.HappenedThisTurn(csN))
                            fetchPlayedTurn.Add(cpfN.CardPlay.Card);
                    }
                    else if (h is MegaCrit.Sts2.Core.Combat.History.Entries.CardPlayStartedEntry cpsN &&
                             cpsN.CardPlay.Card.Owner == me && cpsN.HappenedThisTurn(csN))
                    {
                        if (cpsN.CardPlay.Card.Type == CardType.Attack) atkT++;
                    }
                    else if (h is MegaCrit.Sts2.Core.Combat.History.Entries.CreatureAttackedEntry caeN &&
                             ostyRef != null && caeN.Actor == ostyRef && caeN.HappenedThisTurn(csN))
                    {
                        ostyAtkT++;
                        ntf |= 2; // NTF_OSTY_ATTACKED_TURN
                    }
                    else if (h is MegaCrit.Sts2.Core.Combat.History.Entries.CardDrawnEntry cdN &&
                             cdN.Card.Owner == me && cdN.HappenedThisTurn(csN) && !cdN.FromHandDraw)
                    {
                        nonInitDrawT++;
                    }
                    else if (h is MegaCrit.Sts2.Core.Combat.History.Entries.PowerReceivedEntry prN &&
                             prN.HappenedThisTurn(csN) && prN.Power.Id.Entry == "DOOM_POWER" && prN.Amount > 0 &&
                             (prN.Applier == me.Creature || (ostyRef != null && prN.Applier == ostyRef)))
                    {
                        ntf |= 1; // NTF_DOOM_APPLIED_TURN
                    }
                }
                nx.ethereal_played_combat = (byte)Math.Clamp(ethC, 0, 255);
                nx.attacks_started_turn = (byte)Math.Clamp(atkT, 0, 255);
                nx.osty_attacks_turn = (byte)Math.Clamp(ostyAtkT, 0, 255);
                nx.non_initial_draws_turn = (byte)Math.Clamp(nonInitDrawT, 0, 255);
                nx.necro_turn_flags = ntf;

                var handSrc = handCardsOverride ?? pcsN.Hand.Cards;
                for (int i = 0; i < handSrc.Count && i < 10; i++)
                {
                    var c = handSrc[i];
                    nx.hand_cost_delta_combat[i] = CombatCostDeltaOf(c);
                    nx.hand_replay_count[i] = CardBaseReplayCountOf(c);
                    if (fetchPlayedTurn.Contains(c)) nx.hand_played_turn_mask |= (1u << i);
                }
                var drawSrc = pcsN.DrawPile.Cards;
                for (int i = 0; i < drawSrc.Count && i < 80; i++)
                {
                    var c = drawSrc[i];
                    nx.draw_cost_delta_combat[i] = CombatCostDeltaOf(c);
                    nx.draw_replay_count[i] = CardBaseReplayCountOf(c);
                    if (fetchPlayedTurn.Contains(c)) nx.draw_played_turn_mask[i >> 3] |= (byte)(1 << (i & 7));
                }
                var discSrc = pcsN.DiscardPile.Cards;
                for (int i = 0; i < discSrc.Count && i < 80; i++)
                {
                    var c = discSrc[i];
                    nx.disc_cost_delta_combat[i] = CombatCostDeltaOf(c);
                    nx.disc_replay_count[i] = CardBaseReplayCountOf(c);
                    if (fetchPlayedTurn.Contains(c)) nx.disc_played_turn_mask[i >> 3] |= (byte)(1 << (i & 7));
                }
                var exhSrc = pcsN.ExhaustPile.Cards;
                for (int i = 0; i < exhSrc.Count && i < 80; i++)
                {
                    var c = exhSrc[i];
                    nx.exh_cost_delta_combat[i] = CombatCostDeltaOf(c);
                    nx.exh_replay_count[i] = CardBaseReplayCountOf(c);
                }
            }
            e2e_v3_set_necro_extra(rsPtr, ref nx);

            // Sync Regent Stars, Forge, GalacticDust, 4-slot Orbit/Monologue, VoidForm, PaleBlueDot, enemy attack hits (9th ABI)
            LiveRegentExtra regx = default;
            for (int i = 0; i < 10; i++) regx.hand_star_cost_ov[i] = -1;
            foreach (var rel in me.Relics)
            {
                if (rel.IsMelted) continue;
                if (rel is MegaCrit.Sts2.Core.Models.Relics.GalacticDust gd)
                    regx.galactic_dust_ctr = (byte)(Math.Max(0, gd.StarsSpent) % 10);
                else if (rel is MegaCrit.Sts2.Core.Models.Relics.MiniRegent mr)
                {
                    if (MiniRegentUsedField?.GetValue(mr) is bool mru && mru) regx.regent_turn_flags |= 1;
                }
                else if (rel is MegaCrit.Sts2.Core.Models.Relics.Regalite rg)
                {
                    if (RegaliteUsedField?.GetValue(rg) is bool rgu && rgu) regx.regent_turn_flags |= 2;
                }
            }
            if (cb != IntPtr.Zero && liveCs != null && me.PlayerCombatState is { } pcsR)
            {
                var csR = liveCs;
                regx.stars = (byte)Math.Clamp(pcsR.Stars, 0, 255);

                int sGainT = 0, sSpendT = 0, cGenC = 0;
                bool filterDeadR = csR.Enemies.Count > 6;
                var liveEnemiesR = new List<Creature>(6);
                foreach (var crE in csR.Enemies)
                {
                    if (liveEnemiesR.Count >= 6) break;
                    if (filterDeadR && !crE.IsAlive &&
                        crE.Monster is not MegaCrit.Sts2.Core.Models.Monsters.TestSubject &&
                        crE.Monster is not MegaCrit.Sts2.Core.Models.Monsters.DecimillipedeSegment)
                        continue;
                    liveEnemiesR.Add(crE);
                }
                foreach (var h in CombatManager.Instance.History.Entries)
                {
                    if (h is MegaCrit.Sts2.Core.Combat.History.Entries.StarsModifiedEntry sme &&
                        sme.Actor == me.Creature && sme.HappenedThisTurn(csR))
                    {
                        if (sme.Amount > 0) sGainT += sme.Amount;
                        else if (sme.Amount < 0) sSpendT += -sme.Amount;
                    }
                    else if (h is MegaCrit.Sts2.Core.Combat.History.Entries.CardGeneratedEntry cgR &&
                             cgR.Creator == me)
                    {
                        cGenC++;
                    }
                    else if (h is MegaCrit.Sts2.Core.Combat.History.Entries.DamageReceivedEntry drR &&
                             drR.HappenedThisTurn(csR) && drR.Dealer == me.Creature &&
                             drR.Result.Props.IsPoweredAttack())
                    {
                        for (int ei = 0; ei < liveEnemiesR.Count && ei < 6; ei++)
                        {
                            if (ReferenceEquals(liveEnemiesR[ei], drR.Result.Receiver))
                            {
                                if (regx.enemy_atk_hits_turn[ei] < 255) regx.enemy_atk_hits_turn[ei]++;
                                break;
                            }
                        }
                    }
                }
                regx.stars_gained_turn = (byte)Math.Clamp(sGainT, 0, 255);
                regx.stars_spent_turn = (byte)Math.Clamp(sSpendT, 0, 255);
                regx.cards_generated_combat = (byte)Math.Clamp(cGenC, 0, 255);

                byte orbCnt = 0, monoCnt = 0;
                foreach (var pw in me.Creature.Powers)
                {
                    if (pw.Id.Entry == "ORBIT_POWER" && orbCnt < 4)
                    {
                        int es = 0;
                        try
                        {
                            object? odata = PowerInternalDataField?.GetValue(pw);
                            var esf = odata?.GetType().GetField("energySpent", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
                            if (esf != null && esf.GetValue(odata) is int esVal) es = esVal;
                            else es = ((4 - pw.DisplayAmount) % 4 + 4) % 4;
                        }
                        catch { es = ((4 - pw.DisplayAmount) % 4 + 4) % 4; }
                        regx.orbit_inst_spent[orbCnt++] = (byte)(Math.Max(0, es) % 4);
                    }
                    else if (pw.Id.Entry == "MONOLOGUE_POWER" && monoCnt < 4)
                    {
                        regx.monologue_inst_applied[monoCnt++] = (short)Math.Clamp(pw.DisplayAmount, -32000, 32000);
                    }
                    else if (pw.Id.Entry == "VOID_FORM_POWER")
                    {
                        try
                        {
                            object? vdata = PowerInternalDataField?.GetValue(pw);
                            var cpf = vdata?.GetType().GetField("cardsPlayedThisTurn", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
                            if (cpf != null && cpf.GetValue(vdata) is int cpVal)
                                regx.void_form_played_turn = (byte)Math.Clamp(cpVal, 0, 255);
                        }
                        catch { }
                    }
                    else if (pw.Id.Entry == "PALE_BLUE_DOT_POWER")
                    {
                        try
                        {
                            object? pdata = PowerInternalDataField?.GetValue(pw);
                            var af = pdata?.GetType().GetField("alreadyActivatedThisTurn", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
                            if (af != null && af.GetValue(pdata) is bool act && act)
                                regx.regent_turn_flags |= 4;
                        }
                        catch { }
                    }
                }
                regx.orbit_inst_cnt = orbCnt;
                regx.monologue_inst_cnt = monoCnt;

                int maxBladeBonus = 0;
                foreach (var pile in new[] { pcsR.Hand.Cards, pcsR.DrawPile.Cards, pcsR.DiscardPile.Cards, pcsR.ExhaustPile.Cards })
                {
                    foreach (var bc in pile)
                    {
                        if (bc.Id.Entry == "SOVEREIGN_BLADE" && bc.DynamicVars.TryGetValue("Damage", out var bd))
                            maxBladeBonus = Math.Max(maxBladeBonus, Math.Max(0, (int)Math.Round(bd.BaseValue) - 10));
                    }
                }
                regx.forge_total_combat = (ushort)Math.Clamp(maxBladeBonus, 0, 65000);

                var rHandSrc = handCardsOverride ?? pcsR.Hand.Cards;
                for (int i = 0; i < rHandSrc.Count && i < 10; i++)
                {
                    var hc = rHandSrc[i];
                    if (hc.CanonicalStarCost > 0 && !hc.HasStarCostX && hc.CurrentStarCost == 0)
                        regx.hand_star_cost_ov[i] = 0;
                }
            }
            e2e_v3_set_regent_extra(rsPtr, ref regx);

            // Sync Defect EmotionChip, Metronome, Orb/Lightning counters, EnergySpent/EchoForm/Feral/Iteration turn counters (10th ABI)
            LiveDefectExtra dx = default;
            foreach (var rel in me.Relics)
            {
                if (rel.IsMelted) continue;
                if (rel is MegaCrit.Sts2.Core.Models.Relics.EmotionChip ec)
                {
                    if (ec.Status == MegaCrit.Sts2.Core.Entities.Relics.RelicStatus.Active)
                        dx.defect_turn_flags |= 1; // DTF_EMOTION_CHIP_RDY
                }
                else if (rel is MegaCrit.Sts2.Core.Models.Relics.Metronome mt)
                {
                    int mc = MetronomeOrbsField?.GetValue(mt) is int mv ? mv : mt.DisplayAmount;
                    dx.metronome_orbs_channeled = (byte)Math.Clamp(mc, 0, 255);
                }
            }
            if (cb != IntPtr.Zero && liveCs != null && me.PlayerCombatState != null)
            {
                var csD = liveCs;
                int orbsChan = 0, lightChan = 0, enSpentT = 0, firstSerT = 0, zeroAtkT = 0, statDrawT = 0;
                foreach (var h in CombatManager.Instance.History.Entries)
                {
                    if (h is MegaCrit.Sts2.Core.Combat.History.Entries.OrbChanneledEntry oce && oce.Actor == me.Creature)
                    {
                        orbsChan++;
                        if (oce.Orb is MegaCrit.Sts2.Core.Models.Orbs.LightningOrb) lightChan++;
                    }
                    else if (h is MegaCrit.Sts2.Core.Combat.History.Entries.EnergySpentEntry ese &&
                             ese.Actor == me.Creature && ese.HappenedThisTurn(csD))
                    {
                        if (ese.Amount > 0) enSpentT += ese.Amount;
                    }
                    else if (h is MegaCrit.Sts2.Core.Combat.History.Entries.CardPlayStartedEntry cpsD &&
                             cpsD.CardPlay.Card.Owner == me && cpsD.HappenedThisTurn(csD))
                    {
                        if (cpsD.CardPlay.IsFirstInSeries) firstSerT++;
                        if (cpsD.CardPlay.Card.Type == CardType.Attack && cpsD.CardPlay.Resources.EnergyValue == 0)
                            zeroAtkT++;
                    }
                    else if (h is MegaCrit.Sts2.Core.Combat.History.Entries.CardDrawnEntry cdD &&
                             cdD.Card.Owner == me && cdD.Card.Type == CardType.Status && cdD.HappenedThisTurn(csD))
                    {
                        statDrawT++;
                    }
                }
                int feralUsed = zeroAtkT;
                foreach (var pw in me.Creature.Powers)
                {
                    if (pw.Id.Entry == "FERAL_POWER")
                    {
                        try
                        {
                            object? fdata = PowerInternalDataField?.GetValue(pw);
                            var zf = fdata?.GetType().GetField("zeroCostAttacksPlayed", BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
                            if (zf != null && zf.GetValue(fdata) is int zv)
                                feralUsed = zv;
                            else
                                feralUsed = Math.Max(0, pw.Amount - pw.DisplayAmount);
                        }
                        catch { feralUsed = Math.Max(0, pw.Amount - pw.DisplayAmount); }
                        break;
                    }
                }
                dx.orbs_channeled_combat = (ushort)Math.Clamp(orbsChan, 0, 60000);
                dx.lightning_channeled_combat = (byte)Math.Clamp(lightChan, 0, 255);
                dx.energy_spent_turn = (byte)Math.Clamp(enSpentT, 0, 255);
                dx.first_in_series_plays_turn = (byte)Math.Clamp(firstSerT, 0, 255);
                dx.feral_zero_atks_turn = (byte)Math.Clamp(feralUsed, 0, 255);
                dx.status_drawn_turn = (byte)Math.Clamp(statDrawT, 0, 255);
                if (statDrawT > 0) dx.defect_turn_flags |= 2; // DTF_STATUS_DRAWN_TURN
            }
            e2e_v3_set_defect_extra(rsPtr, ref dx);
        }
        catch { }
    }

    internal static int BossIdxOf(EncounterModel? enc) => (enc?.Id.Entry ?? "") switch
    {
        "CEREMONIAL_BEAST_BOSS" or "LAGAVULIN_MATRIARCH_BOSS" or "KAISER_CRAB_BOSS" or "AEONGLASS_BOSS" => 0,
        "THE_KIN_BOSS" or "SOUL_FYSH_BOSS" or "KNOWLEDGE_DEMON_BOSS" or "QUEEN_BOSS" => 1,
        "VANTOM_BOSS" or "WATERFALL_GIANT_BOSS" or "THE_INSATIABLE_BOSS" or "TEST_SUBJECT_BOSS" => 2,
        _ => 0,
    };

    internal static byte MapPointTypeByte(MapPointType t) => t switch
    {
        MapPointType.Unknown => 1,
        MapPointType.Shop => 2,
        MapPointType.Treasure => 3,
        MapPointType.RestSite => 4,
        MapPointType.Monster => 5,
        MapPointType.Elite => 6,
        MapPointType.Boss => 7,
        MapPointType.Ancient => 8,
        _ => 0,
    };

    internal static int BiomeOf(RunState s)
    {
        string actId = s.Act?.Id.Entry ?? "";
        if (actId.Contains("UNDERDOCK", StringComparison.OrdinalIgnoreCase)) return 1;
        if (actId.Contains("HIVE", StringComparison.OrdinalIgnoreCase)) return 2;
        if (actId.Contains("GLORY", StringComparison.OrdinalIgnoreCase)) return 3;
        return 0;
    }

    static short PowAmt(Creature c, string entry)
    {
        foreach (var pw in c.Powers)
            if (pw.Id.Entry == entry) return (short)Math.Clamp(pw.Amount, -32000, 32000);
        return 0;
    }

    static void FillRunBase(RunState s, Player me, ref LiveRunSyncState r, int phase)
    {
        r = default;
        r.phase = phase;
        r.act = Math.Clamp(s.CurrentActIndex + 1, 1, 3);
        r.biome = BiomeOf(s);
        r.ascension = s.AscensionLevel;
        // run_engine.hpp does NOT count Row-0 Ancient rooms in r.floor (s.TotalFloor includes +1 per Act Ancient).
        r.floor = Math.Clamp(s.TotalFloor - (s.CurrentActIndex + 1), 0, 52);
        r.current_room_type = s.CurrentRoom switch
        {
            CombatRoom cr => cr.RoomType switch
            {
                RoomType.Elite => 6,
                RoomType.Boss => 7,
                _ => 5,
            },
            MerchantRoom => 2,
            TreasureRoom => 3,
            RestSiteRoom => 4,
            EventRoom er => er.CanonicalEvent is AncientEventModel ? 8 : 1,
            _ => 0,
        };
        r.hp = me.Creature.CurrentHp;
        r.max_hp = me.Creature.MaxHp;
        r.gold = me.Gold;
        r.base_max_energy = me.MaxEnergy;
        r.potion_slots = Math.Clamp(me.MaxPotionCount, 2, 5);
        for (int i = 0; i < Math.Min(5, me.PotionSlots.Count); i++)
            r.potions[i] = PotionIdOf(me.PotionSlots[i]);

        int nr = 0;
        int extraBaseMaxE = 0;
        int pumpkinLeft = 0;
        int wuppyHp = 0, wuppyMaxHp = 0;
        foreach (var rel in me.Relics)
        {
            if (rel.IsMelted) continue;
            string e = rel.Id.Entry;
            if (e is "VELVET_CHOKER" or "PHILOSOPHERS_STONE" or "SOZU" or "ECTOPLASM" or "PRISMATIC_GEM"
                or "SPIKED_GAUNTLETS" or "BLESSED_ANTLER" or "BLOOD_SOAKED_ROSE" or "WHISPERING_EARRING")
                extraBaseMaxE++;
            if (e == "BURNING_BLOOD") r.has_burning_blood = 1;
            else if (e == "LIZARD_TAIL" && rel.IsUsedUp) r.has_lizard_tail_used = 1;
            else if (e == "GIRYA") r.girya_lifts = Math.Clamp(rel.DisplayAmount, 0, 3);
            else if (e == "WING_BOOTS" || e == "WINGED_BOOTS") r.winged_boots_charges = Math.Clamp(rel.DisplayAmount, 0, 10);
            else if (e == "SILVER_CRUCIBLE") r.silver_crucible_left = Math.Clamp(rel.DisplayAmount, 0, 10);
            else if (e == "MAW_BANK" && !rel.IsUsedUp) r.maw_bank_active = 1;
            else if (e == "VENERABLE_TEA_SET" && rel.Status == MegaCrit.Sts2.Core.Entities.Relics.RelicStatus.Active) r.tea_set_ready = 1;
            else if (e == "PUMPKIN_CANDLE" && !rel.IsUsedUp && rel.Status != MegaCrit.Sts2.Core.Entities.Relics.RelicStatus.Disabled)
                pumpkinLeft = Math.Clamp(rel.DisplayAmount, 0, 31);
            else if (e == "WUPPY" && rel is MegaCrit.Sts2.Core.Models.Relics.Wuppy wRel)
            {
                wuppyHp = Math.Clamp(wRel.CurrentHp, 0, 255);
                wuppyMaxHp = Math.Clamp(wRel.MaxHp, 0, 255);
            }
            if (E2Ev3Ids.CombatRelicLo.TryGetValue(e, out ulong lo)) r.combat_relic_lo |= lo;
            if (E2Ev3Ids.CombatRelicHi.TryGetValue(e, out ulong hi)) r.combat_relic_hi |= hi;
            if (E2Ev3Ids.MacroRelic.TryGetValue(e, out ulong mr)) r.macro_relic_mask |= mr;
            if (nr < 48)
            {
                int rid = RelicIdOf(rel);
                if (rid > 0) r.relic_ids[nr++] = rid;
            }
        }
        r.num_relics = nr;
        r.base_max_energy = Math.Clamp(me.MaxEnergy + extraBaseMaxE, 1, 8);
        // Pack pumpkin_candle_left (bit8=valid, bits9..13=count) + Wuppy HP/MaxHP (bits15..22, bits23..30) into rest_used_mask (0 ABI change!)
        r.rest_used_mask = 0x100 | ((pumpkinLeft & 0x1F) << 9) | ((wuppyHp & 0xFF) << 15) | ((wuppyMaxHp & 0xFF) << 23);

        try
        {
            r.act_boss_idx[0] = BossIdxOf(s.Act?.BossEncounter);
            r.act_boss_idx[1] = BossIdxOf(s.Act?.SecondBossEncounter);
            if (s.Map?.SecondBossMapPoint != null &&
                (s.CurrentMapCoord == s.Map.SecondBossMapPoint.coord ||
                 (s.CurrentMapCoord == s.Map.BossMapPoint?.coord && phase == 1)))
                r.boss_stage = 1;
            r.removals_used = me.ExtraFields.CardShopRemovalsUsed;
            int elites = 0, actCombats = 0;
            bool visitedAnyShop = false;
            for (int ai = 0; ai < s.MapPointHistory.Count; ai++)
            {
                foreach (var h in s.MapPointHistory[ai])
                {
                    if (h.MapPointType == MapPointType.Elite) elites++;
                    if (h.MapPointType == MapPointType.Shop) visitedAnyShop = true;
                    if (ai == s.CurrentActIndex && (h.MapPointType == MapPointType.Monster || h.MapPointType == MapPointType.Elite))
                        actCombats++;
                }
            }
            if (s.CurrentRoom is CombatRoom { RoomType: RoomType.Elite } && CombatManager.Instance.IsInProgress && elites > 0)
                elites--;
            r.elites_killed = elites;
            r.combats_won_act = actCombats;
            // Exact globals[37] parity: Sim persists shop.remove_price across all phases after the first Shop visit!
            if (phase != 4 && visitedAnyShop)
            {
                int remBase = s.AscensionLevel >= 6 ? (100 + 50 * r.removals_used) : (75 + 25 * r.removals_used);
                if (me.Relics.Any(x => !x.IsMelted && x.Id.Entry == "SMILING_MASK")) remBase = 50;
                if (me.Relics.Any(x => !x.IsMelted && x.Id.Entry == "MEMBERSHIP_CARD")) remBase = (int)Math.Round(remBase * 0.5);
                if (me.Relics.Any(x => !x.IsMelted && x.Id.Entry == "LORDS_PARASOL")) remBase = 0;
                r.shop_remove_price = remBase == 0 ? -2 : remBase;
            }
        }
        catch { }

        int nd = 0;
        foreach (var c in me.Deck.Cards)
        {
            if (nd >= 64) break;
            r.deck_ids[nd] = CardIdOf(c);
            r.deck_upg[nd] = (byte)(c.IsUpgraded ? 1 : 0);
            r.deck_ench_id[nd] = EnchantIdOf(c);
            r.deck_ench_amt[nd] = EnchantAmtOf(c);
            nd++;
        }
        r.deck_count = nd;

        // 2D Map (use BossMapPoint.coord.row as canonical map_length so Act 3 SecondBossMapPoint doesn't shift boss_row!)
        try
        {
            var map = s.Map;
            if (map != null)
            {
                int maxRow = 0;
                foreach (var pt in map.GetAllMapPoints())
                    if (pt.coord.row > maxRow && pt.coord.row < 19) maxRow = pt.coord.row;
                int bossRow = map.BossMapPoint?.coord.row ?? (map.SecondBossMapPoint != null ? Math.Max(1, maxRow - 1) : maxRow);
                r.map_num_rooms = Math.Max(1, bossRow - 1);
                r.map_length = Math.Clamp(bossRow, 2, 17);
                r.map_has_second_boss = map.SecondBossMapPoint != null ? 1 : 0;
                var cur = s.CurrentMapCoord;
                if (cur.HasValue)
                {
                    r.map_cur_row = Math.Clamp(cur.Value.row, 0, 18);
                    r.map_cur_col = Math.Clamp(cur.Value.col, 0, 6);
                }
                else
                {
                    r.map_cur_row = 0;
                    r.map_cur_col = Math.Clamp(map.StartingMapPoint?.coord.col ?? 3, 0, 6);
                }
                foreach (var pt in map.GetAllMapPoints())
                {
                    int row = pt.coord.row, col = pt.coord.col;
                    if (row < 0 || row >= 19 || col < 0 || col >= 7) continue;
                    int idx = row * 7 + col;
                    r.map_exists[idx] = 1;
                    r.map_point_type[idx] = MapPointTypeByte(pt.PointType);
                    byte mask = 0;
                    foreach (var ch in pt.Children)
                        if (ch.coord.col >= 0 && ch.coord.col < 7) mask |= (byte)(1 << ch.coord.col);
                    r.map_child_mask[idx] = mask;
                }
            }
        }
        catch { }
    }

    static void FillCombat(RunState s, Player me, CombatState cs, ref LiveSyncState d, ref LiveSyncStateExt ext, List<CardModel> handList, List<Creature> enemyList)
    {
        d = default;
        ext = default;
        for (int i = 0; i < 10; i++) d.hand_cost_override[i] = -1;
        for (int i = 0; i < 80; i++) { d.draw_cost[i] = -1; d.discard_cost[i] = -1; }
        for (int i = 0; i < 6; i++) ext.enemy_move_state[i] = 0xFF;

        var pcs = me.PlayerCombatState!;
        d.player_hp = (short)me.Creature.CurrentHp;
        d.player_max_hp = (short)me.Creature.MaxHp;
        d.player_block = (short)me.Creature.Block;
        d.player_energy = (sbyte)Math.Clamp(pcs.Energy, 0, 99);
        int pyrePow = PowAmt(me.Creature, "PYRE_POWER");
        int wastePow = PowAmt(me.Creature, "WASTE_AWAY_POWER");
        int demesnePow = PowAmt(me.Creature, "DEMESNE_POWER");
        int friendPow = PowAmt(me.Creature, "FRIENDSHIP_POWER");
        // Strip dynamic turn-start bonuses that engine.hpp adds on top of s.player.max_energy!
        int dynMaxE = pyrePow - wastePow + demesnePow + friendPow;
        foreach (var rel in me.Relics)
        {
            if (rel.IsMelted) continue;
            string rn = rel.Id.Entry;
            if (rn == "BREAD") dynMaxE += (cs.RoundNumber == 1 ? -2 : 1);
            else if (rn == "PAELS_FLESH" && cs.RoundNumber >= 3) dynMaxE += 1;
            else if (rn == "PUMPKIN_CANDLE" && !rel.IsUsedUp && rel.Status != MegaCrit.Sts2.Core.Entities.Relics.RelicStatus.Disabled && rel.DisplayAmount > 0) dynMaxE += 1;
        }
        d.player_max_energy = (sbyte)Math.Clamp(pcs.MaxEnergy - dynMaxE, 1, 99);
        d.round_num = (byte)Math.Clamp(cs.RoundNumber, 1, 255);
        d.has_burning_blood = (byte)(me.Relics.Any(x => x.Id.Entry == "BURNING_BLOOD") ? 1 : 0);
        int totalCardsPlayedCombat = 0;
        HashSet<CardModel>? playedThisTurn = null;
        try
        {
            ushort cp = 0, ap = 0, sp = 0, tdc = 0, hpDmgTurn = 0;
            byte blkCards = 0, boundPlayed = 0, rainbowMask = 0;
            byte crimsonCasts = 0, infernoCasts = 0;
            bool exhTurn = false, lostHpTurn = false, exhSkillCombat = false;
            bool anyCardCombat = false, anyPowerCombat = false, anyBlkCardCombat = false;
            bool inCardPlayHist = false, anyEnemyDebuffByCardCombat = false, anyTransfigureCombat = false;
            foreach (var h in CombatManager.Instance.History.Entries)
            {
                if (h is MegaCrit.Sts2.Core.Combat.History.Entries.CardPlayStartedEntry cps && cps.CardPlay.Card.Owner == me)
                {
                    inCardPlayHist = true;
                    anyCardCombat = true;
                    var card = cps.CardPlay.Card;
                    if (card.Id.Entry == "CRIMSON_MANTLE" && crimsonCasts < 200) crimsonCasts++;
                    if (card.Id.Entry == "INFERNO" && infernoCasts < 200) infernoCasts++;
                    if (card.Id.Entry == "TRANSFIGURE") anyTransfigureCombat = true;
                    if (card.Type == CardType.Power) anyPowerCombat = true;
                    if (card.DynamicVars.TryGetValue("Block", out var bv0) && bv0.BaseValue > 0) anyBlkCardCombat = true;
                    if (cps.HappenedThisTurn(cs))
                    {
                        cp++;
                        if (card.Id.Entry is "BOUNCE" or "BOLAS" or "THRUMMING_HATCHET")
                            (playedThisTurn ??= new HashSet<CardModel>(ReferenceEqualityComparer.Instance)).Add(card);
                        if (card.Type == CardType.Attack) { ap++; rainbowMask |= 1; }
                        else if (card.Type == CardType.Skill) { sp++; rainbowMask |= 2; }
                        else if (card.Type == CardType.Power) { rainbowMask |= 4; }
                        if (card.DynamicVars.TryGetValue("Block", out var bv) && bv.BaseValue > 0) blkCards++;
                        if (AfflictionFlagsOf(card) == 1) boundPlayed++;
                    }
                }
                else if (h is MegaCrit.Sts2.Core.Combat.History.Entries.PowerReceivedEntry pr && inCardPlayHist && pr.Actor != me.Creature && pr.Actor.Side != me.Creature.Side && pr.Power.Type == MegaCrit.Sts2.Core.Entities.Powers.PowerType.Debuff)
                {
                    anyEnemyDebuffByCardCombat = true;
                }
                else if (h is MegaCrit.Sts2.Core.Combat.History.Entries.CardPlayFinishedEntry cpf && cpf.CardPlay.Card.Owner == me)
                {
                    inCardPlayHist = false;
                    totalCardsPlayedCombat++;
                }
                else if (h is MegaCrit.Sts2.Core.Combat.History.Entries.CardExhaustedEntry ce && ce.Card.Owner == me)
                {
                    if (ce.Card.Type == CardType.Skill) exhSkillCombat = true;
                    if (ce.HappenedThisTurn(cs)) exhTurn = true;
                }
                else if (h is MegaCrit.Sts2.Core.Combat.History.Entries.DamageReceivedEntry dr && dr.Result.Receiver == me.Creature && dr.Result.UnblockedDamage > 0)
                {
                    tdc++;
                    if (dr.HappenedThisTurn(cs))
                    {
                        lostHpTurn = true;
                        hpDmgTurn = (ushort)Math.Min(65000, hpDmgTurn + dr.Result.UnblockedDamage);
                    }
                }
            }
            d.cards_played_turn = cp;
            d.attacks_played_turn = ap;
            d.skills_played_turn = (byte)Math.Min((int)sp, 255);
            d.block_cards_this_turn = blkCards;
            d.bound_played_turn = boundPlayed;
            if ((rainbowMask & 7) == 7) rainbowMask |= 8; // bit 3 = RainbowRing already triggered this turn!
            d.rainbow_mask_turn = rainbowMask;
            if (PowAmt(me.Creature, "JUGGLING_POWER") > 0) d.juggling_attacks = (byte)Math.Min((int)ap, 255);
            d.exhausted_this_turn = (byte)(exhTurn ? 1 : 0);
            d.lost_hp_this_turn = (byte)(lostHpTurn ? 1 : 0);
            d.times_damaged_combat = tdc;
            d.hp_lost_dmg_turn = hpDmgTurn;
            int chainsAmt = PowAmt(me.Creature, "CHAINS_OF_BINDING_POWER");
            if (chainsAmt > 0)
            {
                int boundInHand = 0;
                foreach (var hc0 in pcs.Hand.Cards) if (AfflictionFlagsOf(hc0) == 1) boundInHand++;
                ext.bound_cards_remaining = (byte)Math.Clamp(chainsAmt - boundPlayed - boundInHand, 0, 20);
            }
            if (PowAmt(me.Creature, "CRIMSON_MANTLE_POWER") > 0) ext.crimson_self_dmg = Math.Max((byte)1, crimsonCasts);
            if (PowAmt(me.Creature, "INFERNO_POWER") > 0) ext.inferno_self_dmg = Math.Max((byte)1, infernoCasts);
            ushort rflags = 0;
            if (lostHpTurn) rflags |= (1 << 1); // RRF_DEMON_TONGUE_USD
            if (tdc > 0) rflags |= (1 << 3);    // RRF_CENTENNIAL_USD
            if (anyBlkCardCombat) rflags |= (1 << 4); // RRF_VAMBRACE_USD
            if (anyPowerCombat) rflags |= (1 << 5);   // RRF_PERMAFROST_USD
            if (anyCardCombat) rflags |= (1 << 7);    // RRF_THROWING_AXE_USD
            byte rflags2 = 0;
            if (exhSkillCombat) rflags2 |= (1 << 0);             // RRF2_BURNING_STICKS_USD
            if (anyEnemyDebuffByCardCombat) rflags2 |= (1 << 1); // RRF2_UNSETTLING_LAMP_USD
            // Refine single-use / stateful combat relics directly from sts2.dll RelicModel.Status!
            foreach (var rel in me.Relics)
            {
                string rn = rel.Id.Entry;
                bool dis = rel.IsMelted || rel.Status == MegaCrit.Sts2.Core.Entities.Relics.RelicStatus.Disabled || rel.IsUsedUp;
                if (rn == "VAMBRACE" && dis) rflags |= (1 << 4);
                else if (rn == "PERMAFROST" && (dis || (PermafrostUsedField?.GetValue(rel) is bool pfu && pfu))) rflags |= (1 << 5);
                else if (rn == "CENTENNIAL_PUZZLE" && (dis || (CentennialUsedField?.GetValue(rel) is bool cpu && cpu))) rflags |= (1 << 3);
                else if (rn == "THROWING_AXE" && dis) rflags |= (1 << 7);
                else if (rn == "RUINED_HELMET" && (dis || (RuinedHelmetUsedField?.GetValue(rel) is bool rhu && rhu))) rflags |= (1 << 2);
                else if (rn == "PUMPKIN_CANDLE" && !dis && rel.DisplayAmount > 0) rflags |= (1 << 11); // RRF_PUMPKIN_LIT
                else if (rn == "PAELS_TEARS" && (rel.Status == MegaCrit.Sts2.Core.Entities.Relics.RelicStatus.Active || (PaelsTearsLeftoverField?.GetValue(rel) is bool ptl && ptl))) rflags |= (1 << 8);
                else if (rn == "BURNING_STICKS" && dis) rflags2 |= (1 << 0);
                else if (rn == "UNSETTLING_LAMP" && dis) rflags2 |= (1 << 1);
                else if (rn == "LAVA_LAMP" && (dis || (LavaLampDamagedField?.GetValue(rel) is bool lld && lld))) rflags2 |= (1 << 4);
                else if (rn == "MUSIC_BOX" && (dis || ap > 0 || (MusicBoxUsedField?.GetValue(rel) is bool mbu && mbu))) rflags2 |= (1 << 5);
                else if (rn == "PAELS_EYE" && dis) rflags2 |= (1 << 6);
                else if (rn == "PAELS_LEGION" && (dis || rel.Status != MegaCrit.Sts2.Core.Entities.Relics.RelicStatus.Active)) rflags2 |= (1 << 7);
            }
            d.relic_flags = rflags;
            ext.relic_flags2 = rflags2;
            int tenderPow = PowAmt(me.Creature, "TENDER_POWER");
            if (tenderPow > 0)
            {
                ext.tender_lost_turn = (sbyte)Math.Min((int)cp * tenderPow, 127);
            }
            // Note: BLOCK_NEXT_TURN_POWER is already synced via extra_p_pow_ids -> p.powers; do NOT duplicate into ext.next_turn_block!
            // Aeonglass intensity + SoldiersStew stacks: scan all 4 combat piles!
            int maxWitherDmg = 0;
            int minStrikeReplay = int.MaxValue, strikeCardCnt = 0;
            bool hasHiddenGem = me.Relics.Any(rx => !rx.IsMelted && rx.Id.Entry == "HIDDEN_GEM");
            foreach (var pile in new[] { pcs.Hand.Cards, pcs.DrawPile.Cards, pcs.DiscardPile.Cards, pcs.ExhaustPile.Cards })
            {
                foreach (var wc in pile)
                {
                    if (wc.Id.Entry == "WITHER" && wc.DynamicVars.TryGetValue("Damage", out var wd))
                        maxWitherDmg = Math.Max(maxWitherDmg, (int)Math.Round(wd.BaseValue));
                    if (wc.Tags.Contains(CardTag.Strike))
                    {
                        strikeCardCnt++;
                        int br = wc.BaseReplayCount;
                        if (br < minStrikeReplay) minStrikeReplay = br;
                    }
                }
            }
            if (maxWitherDmg >= 6) d.aeonglass_intensity = (byte)Math.Clamp((maxWitherDmg / 3) - 1, 0, 20);
            if (strikeCardCnt >= 2 && minStrikeReplay > 0 && minStrikeReplay < 200)
                ext.soldiers_stew_stacks = (byte)Math.Clamp(minStrikeReplay, 0, 20);
            else if (strikeCardCnt == 1 && !hasHiddenGem && !anyTransfigureCombat && minStrikeReplay > 0 && minStrikeReplay < 200)
                ext.soldiers_stew_stacks = (byte)Math.Clamp(minStrikeReplay, 0, 20);
        }
        catch { }

        ulong rlo = 0, rhi = 0;
        foreach (var rel in me.Relics)
        {
            if (rel.IsMelted) continue;
            string re = rel.Id.Entry;
            if (E2Ev3Ids.CombatRelicLo.TryGetValue(re, out ulong lo)) rlo |= lo;
            if (E2Ev3Ids.CombatRelicHi.TryGetValue(re, out ulong hi)) rhi |= hi;
            if (re == "NUNCHAKU") d.nunchaku_ctr = (byte)Math.Clamp(rel.DisplayAmount, 0, 10);
            else if (re == "PEN_NIB") d.pen_nib_ctr = (byte)Math.Clamp(rel.DisplayAmount, 0, 10);
            else if (re == "HAPPY_FLOWER") d.happy_flower_ctr = (byte)Math.Clamp(rel.DisplayAmount, 0, 3);
            else if (re == "PENDULUM") d.pendulum_ctr = (byte)Math.Clamp(rel.DisplayAmount, 0, 3);
            else if (re == "TUNING_FORK") d.tuning_fork_ctr = (byte)Math.Clamp(rel.DisplayAmount, 0, 10);
            else if (re == "IRON_CLUB") d.iron_club_ctr = (byte)Math.Clamp(rel.DisplayAmount, 0, 4);
            else if (re == "KUSARIGAMA") d.kusarigama_ctr = (byte)Math.Clamp(rel.DisplayAmount, 0, 3);
            else if (re == "JOSS_PAPER") ext.joss_paper_ctr = (byte)Math.Clamp(rel.DisplayAmount, 0, 5);
            else if (re == "ART_OF_WAR" && d.attacks_played_turn == 0) d.art_of_war_ready = 1;
            else if (re == "POCKETWATCH" && d.cards_played_turn <= 3) d.pocketwatch_ready = 1;
        }
        d.relic_mask = (uint)(rlo & 0xFFFFFFFFUL);
        d.relic_mask_mid = (uint)(rlo >> 32);
        d.relic_mask2_lo = (uint)(rhi & 0xFFFFFFFFUL);
        d.relic_mask2_hi = (uint)(rhi >> 32);

        d.p_str = PowAmt(me.Creature, "STRENGTH_POWER");
        d.p_dex = PowAmt(me.Creature, "DEXTERITY_POWER");
        d.p_vuln = PowAmt(me.Creature, "VULNERABLE_POWER");
        d.p_weak = PowAmt(me.Creature, "WEAK_POWER");
        d.p_frail = PowAmt(me.Creature, "FRAIL_POWER");
        d.p_art = PowAmt(me.Creature, "ARTIFACT_POWER");
        d.p_barricade = PowAmt(me.Creature, "BARRICADE_POWER");
        d.p_corruption = PowAmt(me.Creature, "CORRUPTION_POWER");
        d.p_demon_form = PowAmt(me.Creature, "DEMON_FORM_POWER");
        d.p_feel_no_pain = PowAmt(me.Creature, "FEEL_NO_PAIN_POWER");
        d.p_dark_embrace = PowAmt(me.Creature, "DARK_EMBRACE_POWER");
        d.p_juggernaut = PowAmt(me.Creature, "JUGGERNAUT_POWER");
        d.p_rage = PowAmt(me.Creature, "RAGE_POWER");
        d.p_one_two_punch = PowAmt(me.Creature, "ONE_TWO_PUNCH_POWER");
        d.p_flame_barrier = PowAmt(me.Creature, "FLAME_BARRIER_POWER");
        d.p_plating = PowAmt(me.Creature, "PLATING_POWER");
        d.p_rupture = PowAmt(me.Creature, "RUPTURE_POWER");
        d.p_cruelty = PowAmt(me.Creature, "CRUELTY_POWER");
        d.p_colossus = PowAmt(me.Creature, "COLOSSUS_POWER");
        d.p_no_draw = PowAmt(me.Creature, "NO_DRAW_POWER");
        d.p_free_attack = PowAmt(me.Creature, "FREE_ATTACK_POWER");
        d.p_vicious = PowAmt(me.Creature, "VICIOUS_POWER");
        d.p_unmovable = PowAmt(me.Creature, "UNMOVABLE_POWER");
        d.p_pyre = PowAmt(me.Creature, "PYRE_POWER");
        d.p_crimson = PowAmt(me.Creature, "CRIMSON_MANTLE_POWER");
        d.p_inferno = PowAmt(me.Creature, "INFERNO_POWER");
        d.p_aggression = PowAmt(me.Creature, "AGGRESSION_POWER");
        d.p_hellraiser = PowAmt(me.Creature, "HELLRAISER_POWER");
        d.p_juggling = PowAmt(me.Creature, "JUGGLING_POWER");
        d.p_stampede = PowAmt(me.Creature, "STAMPEDE_POWER");
        d.p_setup_str = PowAmt(me.Creature, "SETUP_STRIKE_POWER");

        int ep = 0;
        foreach (var pw in me.Creature.Powers)
        {
            if (DedicatedPlayerPowers.Contains(pw.Id.Entry)) continue;
            if (ep >= 8) break;
            int pid = PowerIdOf(pw);
            if (pid > 0)
            {
                d.extra_p_pow_ids[ep] = (ushort)pid;
                d.extra_p_pow_amts[ep] = PowerSyncAmtOf(pw);
                ep++;
            }
        }

        bool isConfused = PowAmt(me.Creature, "CONFUSED_POWER") > 0;
        int apTurn = d.attacks_played_turn;
        int spTurn = d.skills_played_turn;
        handList.Clear();
        int hc = 0;
        foreach (var c in pcs.Hand.Cards)
        {
            if (hc >= 10) break;
            handList.Add(c);
            d.hand_ids[hc] = (ushort)CardIdOf(c);
            byte fl = CardFlagsOf(c);
            FillCardCostAndFlags(c, ref fl, out sbyte cOv, out sbyte cDel, isConfused, apTurn, spTurn);
            d.hand_flags[hc] = fl;
            d.hand_cost_override[hc] = cOv;
            ext.hand_cost_delta[hc] = cDel;
            d.hand_misc[hc] = CardMiscOf(c, totalCardsPlayedCombat, playedThisTurn, cs.RoundNumber);
            d.hand_afflictions[hc] = AfflictionFlagsOf(c);
            d.hand_enchant[hc] = PackCardEnchant(c);
            hc++;
        }
        d.hand_count = (byte)hc;

        int dc = 0;
        foreach (var c in pcs.DrawPile.Cards)
        {
            if (dc >= 80) break;
            d.draw_ids[dc] = (ushort)CardIdOf(c);
            byte fl = CardFlagsOf(c);
            FillCardCostAndFlags(c, ref fl, out sbyte cOv, out sbyte cDel, isConfused, apTurn, spTurn);
            d.draw_flags[dc] = fl;
            d.draw_cost[dc] = cOv;
            ext.draw_cost_delta[dc] = cDel;
            d.draw_misc[dc] = CardMiscOf(c, totalCardsPlayedCombat, playedThisTurn, cs.RoundNumber);
            ext.draw_afflictions[dc] = AfflictionFlagsOf(c);
            d.draw_enchant[dc] = PackCardEnchant(c);
            dc++;
        }
        d.draw_count = (byte)dc;

        int disc = 0;
        foreach (var c in pcs.DiscardPile.Cards)
        {
            if (disc >= 80) break;
            d.discard_ids[disc] = (ushort)CardIdOf(c);
            byte fl = CardFlagsOf(c);
            FillCardCostAndFlags(c, ref fl, out sbyte cOv, out sbyte cDel, isConfused, apTurn, spTurn);
            d.discard_flags[disc] = fl;
            d.discard_cost[disc] = cOv;
            ext.discard_cost_delta[disc] = cDel;
            d.discard_misc[disc] = CardMiscOf(c, totalCardsPlayedCombat, playedThisTurn, cs.RoundNumber);
            ext.discard_afflictions[disc] = AfflictionFlagsOf(c);
            d.discard_enchant[disc] = PackCardEnchant(c);
            disc++;
        }
        d.discard_count = (byte)disc;

        int ex = 0;
        foreach (var c in pcs.ExhaustPile.Cards)
        {
            if (ex >= 80) break;
            d.exhaust_ids[ex] = (ushort)CardIdOf(c);
            d.exhaust_flags[ex] = CardFlagsOf(c);
            ex++;
        }
        d.exhaust_count = (byte)ex;

        d.potion_slots = (byte)Math.Clamp(me.MaxPotionCount, 2, 5);
        d.potions_enabled = 1;
        byte held = 0;
        for (int i = 0; i < Math.Min(5, me.PotionSlots.Count); i++)
        {
            ushort pid = (ushort)PotionIdOf(me.PotionSlots[i]);
            d.potions[i] = pid;
            if (pid > 0) held++;
        }
        d.potions_held_count = held;

        enemyList.Clear();
        int ne = 0;
        bool filterDeadCorpses = cs.Enemies.Count > 6;
        foreach (var cr in cs.Enemies)
        {
            if (ne >= 6) break;
            if (filterDeadCorpses && !cr.IsAlive &&
                cr.Monster is not MegaCrit.Sts2.Core.Models.Monsters.TestSubject &&
                cr.Monster is not MegaCrit.Sts2.Core.Models.Monsters.DecimillipedeSegment)
                continue;
            enemyList.Add(cr);
            d.enemy_alive[ne] = (byte)(cr.IsAlive ? 1 : 0);
            d.enemy_ids[ne] = (ushort)MonsterIdOf(cr);
            d.enemy_hp[ne] = (short)Math.Clamp(cr.CurrentHp, 0, 32000);
            d.enemy_max_hp[ne] = (short)Math.Clamp(cr.MaxHp, 1, 32000);
            d.enemy_block[ne] = (short)Math.Clamp(cr.Block, 0, 32000);
            d.enemy_str[ne] = PowAmt(cr, "STRENGTH_POWER");
            d.enemy_vuln[ne] = PowAmt(cr, "VULNERABLE_POWER");
            d.enemy_weak[ne] = PowAmt(cr, "WEAK_POWER");
            d.enemy_art[ne] = PowAmt(cr, "ARTIFACT_POWER");
            d.enemy_ritual[ne] = PowAmt(cr, "RITUAL_POWER");
            d.enemy_thorns[ne] = PowAmt(cr, "THORNS_POWER");
            d.enemy_plating[ne] = PowAmt(cr, "PLATING_POWER");
            d.enemy_mangle[ne] = PowAmt(cr, "MANGLE_POWER");
            d.enemy_intangible[ne] = PowAmt(cr, "INTANGIBLE_POWER");

            int epe = 0;
            foreach (var pw in cr.Powers)
            {
                if (pw.Id.Entry == "WITHERING_PRESENCE_POWER")
                    d.withering_counter = (byte)Math.Clamp(6 - pw.DisplayAmount, 0, 5);
                if (DedicatedEnemyPowers.Contains(pw.Id.Entry)) continue;
                if (epe >= 4) break;
                int pid = PowerIdOf(pw);
                if (pid > 0)
                {
                    d.extra_e_pow_ids[ne * 4 + epe] = (ushort)pid;
                    d.extra_e_pow_amts[ne * 4 + epe] = (short)Math.Clamp(pw.Amount, -32000, 32000);
                    epe++;
                }
            }

            // Special enemy flags + per-enemy damage history this turn
            try
            {
                byte sf = 0;
                string moveId = cr.Monster?.NextMove?.StateId ?? "";
                string monKey = cr.Monster?.Id.Entry ?? "";
                if (moveId == "STUNNED")
                {
                    ext.enemy_move_state[ne] = 0xFE;
                }
                else if (monKey.Length > 0 && moveId.Length > 0 && E2Ev3MoveIds.MoveStateToIdx.TryGetValue((monKey, moveId), out byte exactMoveIdx))
                {
                    ext.enemy_move_state[ne] = exactMoveIdx;
                }
                if (cr.Monster is MegaCrit.Sts2.Core.Models.Monsters.WaterfallGiant)
                {
                    if (moveId == "EXPLODE_MOVE") sf |= 2;
                    else if (moveId == "ABOUT_TO_BLOW_MOVE" || cr.HpDisplay == MegaCrit.Sts2.Core.Entities.Creatures.HpDisplay.InfiniteWithoutNumbers) sf |= 1;
                }
                else if (cr.Monster is MegaCrit.Sts2.Core.Models.Monsters.TestSubject && !cr.IsAlive)
                {
                    sf |= 8;
                }
                else if (cr.Monster is MegaCrit.Sts2.Core.Models.Monsters.DecimillipedeSegment && !cr.IsAlive && moveId == "REATTACH_MOVE")
                {
                    sf |= 4;
                }
                d.enemy_special_flags[ne] = sf;

                short eHpLost = 0;
                byte eHit = 0;
                foreach (var h in CombatManager.Instance.History.Entries)
                {
                    if (h is MegaCrit.Sts2.Core.Combat.History.Entries.DamageReceivedEntry dr && dr.HappenedThisTurn(cs) && dr.Result.Receiver == cr)
                    {
                        if (dr.Result.UnblockedDamage > 0)
                        {
                            eHpLost = (short)Math.Min(30000, eHpLost + dr.Result.UnblockedDamage);
                            if (dr.CardSource != null && dr.CardSource.Type == CardType.Attack) eHit = 1;
                        }
                    }
                }
                d.enemy_hit_this_turn[ne] = eHit;
                d.enemy_hp_lost_this_turn[ne] = eHpLost;
            }
            catch { }

            // Intent (prefer exact raw base damage via AttackIntent.DamageCalc() to avoid Colossus/Intangible/Krane reverse-math bugs!)
            byte itype = 9;
            short idmg = 0;
            byte ihits = 0;
            try
            {
                var move = cr.Monster?.NextMove;
                if (move != null && move.Intents != null)
                {
                    bool hasAtk = false, hasDef = false, hasBuff = false, hasDebuff = false, hasSummon = false, hasStun = false;
                    foreach (var intent in move.Intents)
                    {
                        if (intent is StunIntent) hasStun = true;
                        else if (intent is AttackIntent ai)
                        {
                            hasAtk = true;
                            if (ai.DamageCalc != null)
                            {
                                idmg = (short)Math.Clamp((int)Math.Round(ai.DamageCalc()), 0, 32000);
                            }
                            else
                            {
                                int powered = ai.GetSingleDamage(cs.PlayerCreatures, cr);
                                double raw = powered;
                                if (d.p_colossus > 0) raw /= 0.5;
                                if (d.p_vuln > 0) raw /= 1.5;
                                if (d.enemy_weak[ne] > 0) raw /= 0.75;
                                raw -= d.enemy_str[ne];
                                idmg = (short)Math.Clamp((int)Math.Round(raw), 0, 32000);
                            }
                            ihits = (byte)Math.Clamp(ai.Repeats, 1, 255);
                        }
                        else if (intent is DefendIntent) hasDef = true;
                        else if (intent is BuffIntent or HealIntent) hasBuff = true;
                        else if (intent is DebuffIntent or StatusIntent or CardDebuffIntent) hasDebuff = true;
                        else if (intent is SummonIntent) hasSummon = true;
                    }
                    if (hasAtk && hasDef) itype = 4;
                    else if (hasAtk && hasDebuff) itype = 3;
                    else if (hasAtk && hasBuff) itype = 2;
                    else if (hasAtk) itype = 1;
                    else if (hasBuff) itype = 5;
                    else if (hasDebuff) itype = 6;
                    else if (hasDef) itype = 7;
                    else if (hasSummon) itype = 8;
                    if (hasStun) d.enemy_special_flags[ne] |= 16;
                }
                // WaterfallGiant EXPLODE_MOVE: DamageCalc is 0, real explosion damage comes from SteamEruptionPower!
                if (cr.Monster is MegaCrit.Sts2.Core.Models.Monsters.WaterfallGiant && move?.StateId == "EXPLODE_MOVE")
                {
                    int steam = PowAmt(cr, "STEAM_ERUPTION_POWER");
                    if (steam > 0) { idmg = (short)steam; ihits = 1; itype = 1; }
                }
                // TestSubject MULTI_CLAW_MOVE: sync exact e.counter = repeats - 3!
                if (cr.Monster is MegaCrit.Sts2.Core.Models.Monsters.TestSubject && move?.StateId == "MULTI_CLAW_MOVE" && ihits >= 3)
                {
                    d.enemy_counter[ne] = (byte)Math.Clamp(ihits - 3, 0, 20);
                }
                else if (cr.Monster is MegaCrit.Sts2.Core.Models.Monsters.Axebot)
                {
                    int stock = PowAmt(cr, "STOCK_POWER");
                    d.enemy_counter[ne] = (byte)Math.Clamp(2 - stock, 0, 5);
                }
                else if (cr.Monster is MegaCrit.Sts2.Core.Models.Monsters.Aeonglass ag)
                {
                    d.aeonglass_intensity = (byte)Math.Clamp(ag.WitherUpgradeCount, 0, 20);
                }
                else if (cr.Monster is MegaCrit.Sts2.Core.Models.Monsters.KnowledgeDemon kd)
                {
                    int kdC = -1;
                    if (KnowledgeDemonCurseCounterField?.GetValue(kd) is int kdcVal) kdC = kdcVal;
                    if (kdC < 0)
                    {
                        kdC = 0;
                        foreach (var pw in me.Creature.Powers)
                            if (pw.Id.Entry == "DISINTEGRATION_POWER" || pw.Id.Entry == "MIND_ROT_POWER" || pw.Id.Entry == "SLOTH_POWER" || pw.Id.Entry == "WASTE_AWAY_POWER")
                                kdC++;
                    }
                    d.enemy_counter[ne] = (byte)Math.Clamp(kdC, 0, 3);
                }
                else if (cr.Monster is MegaCrit.Sts2.Core.Models.Monsters.TwoTailedRat)
                {
                    d.enemy_counter[ne] = (byte)Math.Clamp(cs.RoundNumber - 1, 0, 20);
                }
            }
            catch { }
            d.enemy_intent_type[ne] = itype;
            d.enemy_intent_dmg[ne] = idmg;
            d.enemy_intent_hits[ne] = ihits;
            ne++;
        }
        d.num_enemies = (byte)ne;

        // SurroundedPower facing: exact v8 surrounded_enemy_side convention (0 = Left, 1 = Right)!
        try
        {
            var surr = me.Creature.GetPower<MegaCrit.Sts2.Core.Models.Powers.SurroundedPower>();
            if (surr != null)
            {
                bool faceLeft = surr.Facing == MegaCrit.Sts2.Core.Models.Powers.SurroundedPower.Direction.Left;
                d.facing_enemy = (sbyte)(faceLeft ? 0 : 1);
            }
        }
        catch { }
    }

}
