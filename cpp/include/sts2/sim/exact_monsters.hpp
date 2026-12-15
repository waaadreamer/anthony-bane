#pragma once
// 100% Exact STS2 v0.114.0 Monster State-Machine, Encounter Spawner, Summoner & Special-Move Engine.
// Included inside `namespace sts2 { ... }` in `engine.hpp` after core damage/power/card helpers are declared.

// Forward declarations from engine.hpp (already inside namespace sts2)
inline void deal_damage_to_player(CombatState& s, int32_t dmg, bool unblockable, bool is_powered_attack,
                                  EnemyState* attacker, int16_t* rupture_deferred) noexcept;
inline bool check_combat_end(CombatState& s) noexcept;

// Exact STS2 v0.115.0 Multiplayer Scaling helpers (MultiplayerScalingModel.GetMultiplayerScaling)
inline bool is_boss_encounter_mp(const CombatState& s) noexcept {
    if (s.player.relic_flags & RRF_IS_BOSS_ROOM) return true;
    if (s.num_players > 1 && (s.ally.relic_flags & RRF_IS_BOSS_ROOM)) return true;
    if (s.use_extracted_enc && s.extracted_enc_idx < kNumExactEncounters) {
        return kExactEncounters[s.extracted_enc_idx].room_type == 3;
    }
    return false;
}

inline int16_t scale_hp_mp(const CombatState& s, int32_t base_hp) noexcept {
    if (s.num_players <= 1 || base_hp <= 0) return static_cast<int16_t>(std::clamp<int32_t>(base_hp, 1, 30000));
    const int32_t p = static_cast<int32_t>(s.num_players);
    // Exact Decimal scaling: Act 1 -> 1.1, Act 2 -> 1.2, Act 3 non-Boss -> 1.2, Act 3 Boss -> 1.3
    int32_t mult10 = 12;
    if (s.act_num <= 1) mult10 = 11;
    else if (s.act_num >= 3 && is_boss_encounter_mp(s)) mult10 = 13;
    int32_t scaled = (base_hp * p * mult10) / 10;
    return static_cast<int16_t>(std::clamp<int32_t>(scaled, 1, 30000));
}

// Exact STS2 v0.115.0 PowerCmd.Apply initial-application MP scaling (all 12 ShouldScaleInMultiplayer powers)
inline int16_t scale_enemy_power_mp(const CombatState& s, PowerId pid, int16_t amount) noexcept {
    if (s.num_players <= 1 || amount <= 0) return amount;
    const int32_t p = static_cast<int32_t>(s.num_players);
    const int32_t a = static_cast<int32_t>(amount);
    switch (pid) {
        case PowerId::CURL_UP_POWER:
        case PowerId::FLUTTER_POWER:
        case PowerId::HARDENED_SHELL_POWER:
        case PowerId::PLOW_POWER:
        case PowerId::RAMPART_POWER:
        case PowerId::REATTACH_POWER:
        case PowerId::REGEN_POWER:
        case PowerId::SHRIEK_POWER:
            return scale_hp_mp(s, a);
        case PowerId::ARTIFACT_POWER:
            return static_cast<int16_t>(std::min<int32_t>(30000, a + (p - 1)));
        case PowerId::PLATING_POWER:
            return static_cast<int16_t>(std::min<int32_t>(30000, a * (2 * (p - 1) + 1)));
        case PowerId::SKITTISH_POWER:
            return static_cast<int16_t>(std::min<int32_t>(30000, (a * (2 + (p - 1))) / 2));
        case PowerId::SLIPPERY_POWER:
            return static_cast<int16_t>(std::min<int32_t>(30000, a * p));
        default:
            return amount;
    }
}

template <typename Fn>
inline void for_each_alive_player_combat(CombatState& s, Fn&& fn) noexcept {
    if (s.num_players <= 1) {
        if (s.player.hp > 0 && !s.player.is_downed) fn();
        return;
    }
    const uint8_t saved_slot = s.actor_slot;
    for (uint8_t ps = 0; ps < s.num_players; ++ps) {
        set_active_player(s, ps);
        if (s.player.hp > 0 && !s.player.is_downed) {
            fn();
        }
        if (s.done) break;
    }
    set_active_player(s, saved_slot);
}

// Helper: insert status card at random position in Draw or Discard pile (CardPileCmd.cs:509 uses RunState.Rng.Shuffle!)
inline void insert_card_into_draw_random(CombatState& s, CardInstance c) noexcept {
    auto& d = s.player.draw;
    if (d.count >= MAX_PILE) return;
    int pos = s.shuffle_rng.next_int(static_cast<int>(d.count) + 1);
    for (int k = d.count; k > pos; --k) d.cards[k] = d.cards[k - 1];
    d.cards[pos] = c;
    d.count++;
}

inline void insert_card_into_discard_random(CombatState& s, CardInstance c) noexcept {
    auto& d = s.player.discard;
    if (d.count >= MAX_PILE) return;
    int pos = s.shuffle_rng.next_int(static_cast<int>(d.count) + 1);
    for (int k = d.count; k > pos; --k) d.cards[k] = d.cards[k - 1];
    d.cards[pos] = c;
    d.count++;
}

// Helper: create a status CardInstance with canonical flags & active afflictions
inline CardInstance make_status_card(CombatState& s, CardId cid) noexcept {
    CardInstance sc{};
    sc.id = cid;
    sc.sort_key = s.next_sort_key++;
    sc.cost_override = -1;
    const CardMeta cm = get_card_meta(cid);
    if (cm.meta_flags & CMF_EXHAUST) sc.flags |= CF_EXHAUST;
    if (cm.meta_flags & CMF_ETHEREAL) sc.flags |= CF_ETHEREAL;
    if (cm.meta_flags & CMF_INNATE) sc.flags |= CF_INNATE;
    if (s.player.powers.get(PowerId::HEX_POWER) > 0) sc.afflictions |= AFF_HEXED;
    if (s.player.powers.get(PowerId::RINGING_POWER) > 0) sc.afflictions |= AFF_RINGING;
    return sc;
}

// Helper: apply an affliction across all piles (matching card type filter: 0=all, CT_SKILL, CT_POWER)
inline void afflict_all_piles(CombatState& s, uint8_t aff_bit, CardType type_filter = CT_NONE) noexcept {
    auto apply_pile = [&](auto& pile) {
        for (int i = 0; i < pile.count; ++i) {
            if (type_filter == CT_NONE || get_card_meta(pile.cards[i].id).type == type_filter) {
                pile.cards[i].afflictions |= aff_bit;
            }
        }
    };
    apply_pile(s.player.hand);
    apply_pile(s.player.draw);
    apply_pile(s.player.discard);
}

inline void clear_affliction_all_piles(CombatState& s, uint8_t aff_bit) noexcept {
    auto clear_pile = [&](auto& pile) {
        for (int i = 0; i < pile.count; ++i) {
            pile.cards[i].afflictions &= static_cast<uint8_t>(~aff_bit);
            if (aff_bit & AFF_BOUND) pile.cards[i].flags &= static_cast<uint8_t>(~CF_BOUND);
        }
    };
    clear_pile(s.player.hand);
    clear_pile(s.player.draw);
    clear_pile(s.player.discard);
    clear_pile(s.player.exhaust);
}

// Lookup a move index by SpecialMoveId on an ExactMonsterDef
inline int find_move_by_special(const ExactMonsterDef& md, uint8_t spec) noexcept {
    for (int i = 0; i < md.num_moves; ++i) {
        if (md.moves[i].special_move == spec) return i;
    }
    return -1;
}

// Lookup a move index by intent_type / fallback (e.g., STUN_MOVE, DEAD_MOVE)
inline int find_move_by_intent_and_dmg(const ExactMonsterDef& md, uint8_t itype, int16_t dmg) noexcept {
    for (int i = 0; i < md.num_moves; ++i) {
        if (md.moves[i].intent_type == itype && md.moves[i].dmg == dmg) return i;
    }
    return -1;
}

// Force enemy into a specific move index immediately (like MonsterModel.SetMoveImmediate)
inline void force_enemy_move(EnemyState& e, const ExactMonsterDef& md, int mv_idx, uint8_t ascension = 0) noexcept {
    if (mv_idx < 0 || mv_idx >= md.num_moves) return;
    e.move_state = static_cast<uint8_t>(mv_idx);
    e.flags &= static_cast<uint8_t>(~EF_PERFORMED_CUR);
    const ExactMoveDef& m = md.moves[mv_idx];
    const bool deadly = ascension >= 9;
    e.intent_type = m.intent_type;
    e.intent_dmg  = m.dmg;
    e.intent_hits = m.hits;
    if (m.special_move == MS_WATERFALL_EXPLODE) {
        e.intent_type = INTENT_ATTACK;
        e.intent_dmg  = e.saved_steam_dmg;
        e.intent_hits = 1;
    } else if (m.special_move == MS_WATERFALL_PRESSURE_GUN) {
        e.intent_dmg = static_cast<int16_t>((deadly ? 23 : 20) + 5 * e.counter);
    } else if (m.special_move == MS_TEST_SUBJECT_MULTICLAW) {
        e.intent_dmg = deadly ? 11 : 10;
        e.intent_hits = static_cast<uint8_t>(3 + e.counter);
    } else if (m.special_move == MS_FORGOTTEN_DREAD) {
        e.intent_dmg = static_cast<int16_t>((deadly ? 15 : 13) + e.powers.get(PowerId::DEXTERITY_POWER));
        e.intent_hits = 1;
    }
}

// Update enemy intent from current move_state (handles dynamic dmg/hits moves!)
inline void sync_exact_enemy_intent(EnemyState& e, uint8_t ascension = 0) noexcept {
    const ExactMonsterDef* md = get_exact_monster_def(e.id, ascension);
    if (!md || e.move_state >= md->num_moves) return;
    const ExactMoveDef& m = md->moves[e.move_state];
    const bool deadly = ascension >= 9;
    e.intent_type = m.intent_type;
    e.intent_dmg  = m.dmg;
    e.intent_hits = m.hits;
    if (m.special_move == MS_WATERFALL_EXPLODE) {
        e.intent_type = INTENT_ATTACK;
        e.intent_dmg  = e.saved_steam_dmg;
        e.intent_hits = 1;
    } else if (m.special_move == MS_WATERFALL_PRESSURE_GUN) {
        e.intent_dmg = static_cast<int16_t>((deadly ? 23 : 20) + 5 * e.counter);
    } else if (m.special_move == MS_TEST_SUBJECT_MULTICLAW) {
        e.intent_dmg = deadly ? 11 : 10;
        e.intent_hits = static_cast<uint8_t>(3 + e.counter);
    } else if (m.special_move == MS_FORGOTTEN_DREAD) {
        e.intent_dmg = static_cast<int16_t>((deadly ? 15 : 13) + e.powers.get(PowerId::DEXTERITY_POWER));
        e.intent_hits = 1;
    }
}

// Exact replica of Creature.SetUniqueMonsterHpValue(creaturesOnSide, RunState.Rng.Niche)!
inline int16_t roll_unique_monster_hp(CombatState& s, MonsterId mid, int exclude_idx = -1) noexcept {
    const ExactMonsterDef* md = get_exact_monster_def(mid, s.ascension);
    if (!md) return 20;
    if (md->max_hp <= md->min_hp) return md->min_hp;
    int16_t pool[64];
    int pcnt = 0;
    for (int16_t v = md->min_hp; v <= md->max_hp && pcnt < 64; ++v) {
        const int16_t scaled_v = scale_hp_mp(s, v);
        bool used = false;
        for (int k = 0; k < s.num_enemies; ++k) {
            if (k == exclude_idx) continue;
            if ((s.enemies[k].alive || (s.enemies[k].flags & EF_REVIVING)) && s.enemies[k].max_hp == scaled_v) {
                used = true;
                break;
            }
        }
        if (!used) pool[pcnt++] = v;
    }
    if (pcnt > 0) return pool[s.combat_rng.next_int(pcnt)];
    return static_cast<int16_t>(s.combat_rng.next_int(md->min_hp, md->max_hp + 1));
}

// Compute canonical sts2.dll Encounter.Slots turn-order key for an enemy at array index `idx`
inline uint8_t default_enemy_turn_order(MonsterId mid, int idx) noexcept {
    if (mid == MonsterId::THE_OBSCURA) return 1;
    if (mid == MonsterId::PARAFRIGHT)  return 0;
    if (mid == MonsterId::FOGMOG)      return 1;
    if (mid == MonsterId::EYE_WITH_TEETH) return 0;
    if (mid == MonsterId::LIVING_FOG)  return 5;
    if (mid == MonsterId::OVICOPTER)   return 5;
    if (mid == MonsterId::FABRICATOR)  return 2;
    if (mid == MonsterId::TWO_TAILED_RAT) return static_cast<uint8_t>(2 + idx);
    return static_cast<uint8_t>(10 + idx);
}

// Helper: pick first unused turn_order from a small candidate list (exact EncounterModel.GetNextSlot!)
inline uint8_t pick_free_turn_order(const CombatState& s, const uint8_t* cands, int n_cands, uint8_t fallback) noexcept {
    for (int ci = 0; ci < n_cands; ++ci) {
        uint8_t ord = cands[ci];
        bool taken = false;
        for (int k = 0; k < s.num_enemies; ++k) {
            if ((s.enemies[k].alive || (s.enemies[k].flags & EF_REVIVING)) && s.enemies[k].turn_order == ord) {
                taken = true;
                break;
            }
        }
        if (!taken) return ord;
    }
    return fallback;
}

// Spawn a single monster into slot `slot_pos` (or next free slot if `slot_pos < 0`).
// Returns spawned enemy index or -1 if full.
inline int spawn_exact_enemy(
    CombatState& s,
    MonsterId mid,
    uint8_t slot_idx,
    int slot_pos = -1,
    int16_t hp_override = -1,
    bool add_minion_power = false,
    bool start_stunned = false,
    bool grant_t1_plating_block = false,
    uint8_t turn_order_override = 255) noexcept
{
    int idx = slot_pos;
    if (idx < 0) {
        for (int k = 0; k < MAX_ENEMIES; ++k) {
            if (k >= s.num_enemies || (!s.enemies[k].alive && !(s.enemies[k].flags & EF_REVIVING) && !(s.enemies[k].flags2 & EF2_DEAD_SEGMENT) && s.enemies[k].revive_timer == 0)) {
                idx = k;
                break;
            }
        }
    }
    if (idx < 0 || idx >= MAX_ENEMIES) return -1;
    if (idx >= s.num_enemies) s.num_enemies = static_cast<uint8_t>(idx + 1);

    // Roll HP via SetUniqueMonsterHpValue BEFORE setting alive=1 (excluding `idx` itself!)
    int16_t hp = (hp_override > 0) ? hp_override : roll_unique_monster_hp(s, mid, idx);
    if (s.num_players > 1) {
        hp = scale_hp_mp(s, hp);
    }

    EnemyState& e = s.enemies[idx];
    std::memset(&e, 0, sizeof(EnemyState));
    e.knockdown_flanking_mult[0] = 1;
    e.knockdown_flanking_mult[1] = 1;
    const ExactMonsterDef* md = get_exact_monster_def(mid, s.ascension);
    e.alive = 1;
    e.id = mid;
    e.slot_idx = slot_idx;
    e.turn_order = (turn_order_override != 255) ? turn_order_override : default_enemy_turn_order(mid, idx);
    e.max_hp = hp;
    e.hp = hp;

    if (!s.player.is_player_turn) {
        e.flags2 |= EF2_SPAWNED_THIS_TURN;
    }

    if (md) {
        for (int pk = 0; pk < md->num_init_powers; ++pk) {
            if (md->init_powers[pk].power_id > 0 && md->init_powers[pk].amount != 0) {
                const PowerId pid = static_cast<PowerId>(md->init_powers[pk].power_id);
                const int16_t amt = (s.num_players > 1)
                    ? scale_enemy_power_mp(s, pid, md->init_powers[pk].amount)
                    : md->init_powers[pk].amount;
                e.powers.set(pid, amt);
            }
        }
    }
    if (add_minion_power) {
        e.powers.set(PowerId::MINION_POWER, 1);
    }
    if (s.round_num > 0) {
        // R6 P2-1: On Round 1, only apply PhilosophersStone for players who have ALREADY started Turn 1
        // (prevents double +1 STR when P0's FestivePopper spawns an enemy before P1's Turn-1 begin_player_turn)!
        int16_t philo_str = 0;
        if ((s.player.relic_mask2 & RF2_PHILOSOPHERS_STONE) && (s.round_num > 1 || s.player.turn_num > 0)) philo_str++;
        if (s.num_players > 1 && (s.ally.relic_mask2 & RF2_PHILOSOPHERS_STONE) && (s.round_num > 1 || s.ally.turn_num > 0)) philo_str++;
        if (philo_str > 0) apply_power(e.powers, PowerId::STRENGTH_POWER, philo_str);
    }
    if (grant_t1_plating_block) {
        int16_t plt = e.powers.get(PowerId::PLATING_POWER);
        if (plt > 0) e.block = plt;
    }
    if (mid == MonsterId::CUBEX_CONSTRUCT) {
        int32_t cb = (s.num_players > 1) ? (13 * static_cast<int32_t>(s.num_players)) : 13;
        e.block = static_cast<int16_t>(std::min<int32_t>(999, e.block + cb));
    }
    if (mid == MonsterId::GREMLIN_MERC && e.powers.get(PowerId::THIEVERY_POWER) <= 0) {
        e.powers.set(PowerId::THIEVERY_POWER, 20);
    }
    if (s.fur_coat_active) {
        e.hp = 1;
    }
    if (start_stunned) {
        e.stunned = 2; // Spawned stunned (SPAWNED_MOVE -> roll initial move next turn!)
        e.intent_type = INTENT_UNKNOWN;
        e.intent_dmg = 0;
        e.intent_hits = 0;
    } else if (s.round_num > 0) {
        e.flags2 |= EF2_NEEDS_FIRST_ROLL;
    }
    // Check combat-start enemy powers that immediately afflict player cards!
    if (e.powers.get(PowerId::VITAL_SPARK_POWER) > 0) {
        for_each_alive_player_combat(s, [&]() { afflict_all_piles(s, AFF_TAINTED, CT_SKILL); });
    }
    if (e.powers.get(PowerId::GALVANIC_POWER) > 0) {
        for_each_alive_player_combat(s, [&]() { afflict_all_piles(s, AFF_GALVANIZED, CT_POWER); });
    }
    return idx;
}

// Spawn ALL enemies for any of the 80 real STS2 Act 1-3 encounters (exact fixed + 13 random-composition rules!)
inline void spawn_exact_encounter(CombatState& s, int enc_idx) noexcept {
    enc_idx = std::clamp(enc_idx, 0, kNumExactEncounters - 1);
    const ExactEncounterDef& ed = kExactEncounters[enc_idx];
    s.use_extracted_enc = 1;
    s.extracted_enc_idx = static_cast<uint8_t>(enc_idx);
    s.act_num = ed.act;
    s.encounter_type = static_cast<uint8_t>(ed.act - 1);
    s.num_enemies = 0;

    if (ed.player_surrounded) {
        for_each_alive_player_combat(s, [&]() {
            apply_power(s.player.powers, PowerId::SURROUNDED_POWER, 1);
            s.player.facing_enemy = 1; // Right (Rocket) per SurroundedPower.cs:3007!
        });
    }

    auto add_mon = [&](MonsterId mid, uint8_t slot_idx, int16_t hp_ov = -1) -> int {
        return spawn_exact_enemy(s, mid, slot_idx, s.num_enemies, hp_ov, false, false, /*grant_t1_plating_block=*/true);
    };

    switch (ed.spawn_mode) {
        case SPAWN_FIXED: {
            for (int i = 0; i < ed.num_enemies && i < MAX_ENEMIES; ++i) {
                int ei = add_mon(static_cast<MonsterId>(ed.monster_ids[i]), ed.slot_indices[i]);
                if (ei >= 0) {
                    // Nibbit flags: solo vs multi-enemy front
                    if (s.enemies[ei].id == MonsterId::NIBBIT) {
                        if (ed.num_enemies == 1) s.enemies[ei].flags |= EF_IS_ALONE;
                        else if (i == 0) s.enemies[ei].flags |= EF_IS_FRONT;
                    }
                    // Toadpole front flag
                    if (s.enemies[ei].id == MonsterId::TOADPOLE && i == 0) {
                        s.enemies[ei].flags |= EF_IS_FRONT;
                    }
                }
            }
            break;
        }
        case SPAWN_FLYCONID_NORMAL: {
            MonsterId mslime = (s.combat_rng.next_int(2) == 0) ? MonsterId::LEAF_SLIME_M : MonsterId::TWIG_SLIME_M;
            add_mon(mslime, 0);
            add_mon(MonsterId::FLYCONID, 1);
            break;
        }
        case SPAWN_RUBY_RAIDERS_NORMAL: {
            MonsterId pool[5] = {
                MonsterId::AXE_RUBY_RAIDER, MonsterId::ASSASSIN_RUBY_RAIDER,
                MonsterId::BRUTE_RUBY_RAIDER, MonsterId::CROSSBOW_RUBY_RAIDER,
                MonsterId::TRACKER_RUBY_RAIDER
            };
            int n = 5;
            for (int k = 0; k < 3; ++k) {
                int pick = s.combat_rng.next_int(n);
                add_mon(pool[pick], static_cast<uint8_t>(k));
                pool[pick] = pool[--n];
            }
            break;
        }
        case SPAWN_SLIMES_NORMAL: {
            bool flg = (s.combat_rng.next_int(2) == 0);
            add_mon(MonsterId::TWIG_SLIME_M, 0);
            add_mon(MonsterId::LEAF_SLIME_M, 1);
            add_mon(flg ? MonsterId::LEAF_SLIME_S : MonsterId::TWIG_SLIME_S, 2);
            add_mon(flg ? MonsterId::TWIG_SLIME_S : MonsterId::LEAF_SLIME_S, 3);
            break;
        }
        case SPAWN_SLIMES_WEAK: {
            bool flg = (s.combat_rng.next_int(2) == 0);
            MonsterId mslime = (s.combat_rng.next_int(2) == 0) ? MonsterId::LEAF_SLIME_M : MonsterId::TWIG_SLIME_M;
            add_mon(flg ? MonsterId::LEAF_SLIME_S : MonsterId::TWIG_SLIME_S, 0);
            add_mon(mslime, 1);
            add_mon(flg ? MonsterId::TWIG_SLIME_S : MonsterId::LEAF_SLIME_S, 2);
            break;
        }
        case SPAWN_SLITHERING_STRANGLER_NORMAL: {
            int sub = s.combat_rng.next_int(3);
            if (sub == 0) {
                add_mon(MonsterId::SNAPPING_JAXFRUIT, 0);
            } else if (sub == 1) {
                add_mon((s.combat_rng.next_int(2) == 0) ? MonsterId::LEAF_SLIME_M : MonsterId::TWIG_SLIME_M, 0);
            } else {
                add_mon((s.combat_rng.next_int(2) == 0) ? MonsterId::LEAF_SLIME_S : MonsterId::TWIG_SLIME_S, 0);
                add_mon((s.combat_rng.next_int(2) == 0) ? MonsterId::LEAF_SLIME_S : MonsterId::TWIG_SLIME_S, 1);
            }
            add_mon(MonsterId::SLITHERING_STRANGLER, s.num_enemies);
            break;
        }
        case SPAWN_CORPSE_SLUGS_NORMAL:
        case SPAWN_CORPSE_SLUGS_WEAK: {
            int cnt = (ed.spawn_mode == SPAWN_CORPSE_SLUGS_NORMAL) ? 3 : 2;
            int base_mv = s.combat_rng.next_int(3);
            for (int k = 0; k < cnt; ++k) {
                add_mon(MonsterId::CORPSE_SLUG, static_cast<uint8_t>((base_mv + k) % 3));
            }
            break;
        }
        case SPAWN_TWO_TAILED_RATS_NORMAL: {
            int base_mv = s.combat_rng.next_int(3);
            for (int k = 0; k < 3; ++k) {
                add_mon(MonsterId::TWO_TAILED_RAT, static_cast<uint8_t>((base_mv + k) % 3));
            }
            break;
        }
        case SPAWN_DECIMILLIPEDE_ELITE: {
            // Exact distinct even HP in {40,42,44,46} (A0-A7) or {46,48,50,52} (A8+) per DecimillipedeSegment.cs!
            int16_t base_hp = (s.ascension >= 8) ? 46 : 40;
            int16_t hps[4] = {base_hp, static_cast<int16_t>(base_hp + 2), static_cast<int16_t>(base_hp + 4), static_cast<int16_t>(base_hp + 6)};
            int rem = 4;
            int base_mv = s.combat_rng.next_int(3);
            MonsterId segs[3] = {
                MonsterId::DECIMILLIPEDE_SEGMENT_FRONT,
                MonsterId::DECIMILLIPEDE_SEGMENT_MIDDLE,
                MonsterId::DECIMILLIPEDE_SEGMENT_BACK
            };
            for (int k = 0; k < 3; ++k) {
                int pick = s.combat_rng.next_int(rem);
                int16_t hp = hps[pick];
                hps[pick] = hps[--rem];
                add_mon(segs[k], static_cast<uint8_t>((base_mv + k) % 3), hp);
            }
            break;
        }
        case SPAWN_BOWLBUGS_NORMAL: {
            add_mon(MonsterId::BOWLBUG_ROCK, 0);
            MonsterId workers[3] = {MonsterId::BOWLBUG_EGG, MonsterId::BOWLBUG_NECTAR, MonsterId::BOWLBUG_SILK};
            int n = 3;
            for (int k = 0; k < 2; ++k) {
                int pick = s.combat_rng.next_int(n);
                add_mon(workers[pick], static_cast<uint8_t>(k + 1));
                workers[pick] = workers[--n];
            }
            break;
        }
        case SPAWN_BOWLBUGS_WEAK: {
            // HiveEncounters.BatchA.cs:41-45: BowlbugRock + 50/50 Egg or Nectar (NO BowlbugSilk!)
            add_mon(MonsterId::BOWLBUG_ROCK, 0);
            MonsterId workers[2] = {MonsterId::BOWLBUG_EGG, MonsterId::BOWLBUG_NECTAR};
            add_mon(workers[s.combat_rng.next_int(2)], 1);
            break;
        }
        case SPAWN_SCROLLS_OF_BITING_NORMAL:
        case SPAWN_SCROLLS_OF_BITING_WEAK: {
            int base_mv = s.combat_rng.next_int(3);
            add_mon(MonsterId::SCROLL_OF_BITING, static_cast<uint8_t>(base_mv % 3));
            add_mon(MonsterId::SCROLL_OF_BITING, static_cast<uint8_t>((base_mv + 1) % 3));
            add_mon(MonsterId::SCROLL_OF_BITING, static_cast<uint8_t>((base_mv + 2) % 3));
            if (ed.spawn_mode == SPAWN_SCROLLS_OF_BITING_NORMAL) {
                add_mon(MonsterId::SCROLL_OF_BITING, 2);
            }
            break;
        }
        default:
            break;
    }
}

// Evaluate ALL 16 ConditionalBranchState predicates with 1:1 sts2.dll fidelity!
inline uint8_t eval_cond_branch(const CombatState& s, int enemy_idx, const ExactCondBranch& cb) noexcept {
    const EnemyState& e = s.enemies[enemy_idx];
    auto t = [&](int idx) -> uint8_t {
        return (idx >= 0 && idx < cb.num_targets) ? cb.targets[idx] : cb.targets[0];
    };
    switch (cb.cond_id) {
        case COND_OFF_BALANCE:
            // BowlbugRock: targets = [DIZZY_MOVE, HEADBUTT_MOVE]
            return (e.flags2 & EF2_OFF_BALANCE) ? t(0) : t(1);
        case COND_EXOSKELETON_INIT:
            // Exoskeleton: targets = [SKITTER, MANDIBLES, ENRAGE, RAND] by slot 0/1/2/else
            return t(std::min<int>(e.slot_idx, cb.num_targets - 1));
        case COND_FABRICATOR_CAN_SUMMON: {
            // Fabricator: CanFabricate = alive enemies < 4; targets = [RAND, DISINTEGRATE_MOVE]
            int alive_cnt = 0;
            for (int i = 0; i < s.num_enemies; ++i) if (s.enemies[i].alive) alive_cnt++;
            return (alive_cnt < 4) ? t(0) : t(1);
        }
        case COND_FROG_KNIGHT_CHARGE:
            // FrogKnight: targets = [TONGUE_LASH, BEETLE_CHARGE]
            return (!(e.flags & EF_CHARGED) && e.hp < e.max_hp / 2) ? t(1) : t(0);
        case COND_KNOWLEDGE_CURSE_LT3:
            // KnowledgeDemon: targets = [CURSE_OF_KNOWLEDGE, SLAP]
            return (e.counter < 3) ? t(0) : t(1);
        case COND_HAS_ASLEEP:
            // LagavulinMatriarch: targets = [SLEEP_MOVE, SLASH_MOVE]
            return (e.powers.get(PowerId::ASLEEP_POWER) > 0) ? t(0) : t(1);
        case COND_LIVING_SHIELD_ALLY: {
            // LivingShield: targets = [SHIELD_SLAM, SMASH] (SMASH if no other alive enemy!)
            int allies = 0;
            for (int i = 0; i < s.num_enemies; ++i) if (i != enemy_idx && s.enemies[i].alive) allies++;
            return (allies > 0) ? t(0) : t(1);
        }
        case COND_MYTE_INIT:
            // Myte: slot 0 ("first") -> TOXIC_MOVE, slot 1 ("second") -> SUCK_MOVE
            return (e.slot_idx == 0) ? t(0) : t(1);
        case COND_NIBBIT_INIT:
            // Nibbit.cs:63-78: targets = [HISS_MOVE (back of pair), SLICE_MOVE (front of pair), BUTT_MOVE (alone!)]
            if (e.flags & EF_IS_ALONE) return t(2);
            return (e.flags & EF_IS_FRONT) ? t(1) : t(0);
        case COND_OVICOPTER_CAN_LAY: {
            // Ovicopter: CanLay = alive enemies <= 3; targets = [LAY_EGGS, NUTRITIONAL_PASTE]
            int alive_cnt = 0;
            for (int i = 0; i < s.num_enemies; ++i) if (s.enemies[i].alive) alive_cnt++;
            return (alive_cnt <= 3) ? t(0) : t(1);
        }
        case COND_GARDENER_INIT:
            // PhantasmalGardener: slot 0..3 -> [FLAIL, BITE, LASH, ENLARGE]
            return t(e.slot_idx % std::max<uint8_t>(1, cb.num_targets));
        case COND_QUEEN_AMALGAM_DEAD:
            // Queen: targets = [BURN_BRIGHT_FOR_ME, OFF_WITH_YOUR_HEAD]
            return (e.flags2 & EF2_AMALGAM_DIED) ? t(1) : t(0);
        case COND_HAS_SLUMBER:
            // SlumberingBeetle: targets = [SNORE_MOVE, ROLL_OUT_MOVE]
            return (e.powers.get(PowerId::SLUMBER_POWER) > 0) ? t(0) : t(1);
        case COND_TEST_SUBJECT_RESPAWNS_LT2:
            // TestSubject: targets = [MULTI_CLAW (Respawns < 2), PHASE3_LACERATE (Respawns >= 2)]
            return (e.phase < 2) ? t(0) : t(1);
        case COND_TOADPOLE_INIT:
            // Toadpole.cs:34-36: front (slot 0) -> SPIKEN_MOVE (t(1)), rear (slot 1) -> WHIRL_MOVE (t(0))!
            return ((e.flags & EF_IS_FRONT) || e.slot_idx == 0) ? t(1) : t(0);
        case COND_WRIGGLER_INIT:
            // Wriggler: staggered slot 0/2 -> NASTY_BITE, slot 1/3 -> WRIGGLE
            return t(e.slot_idx % std::max<uint8_t>(1, cb.num_targets));
        default:
            return t(0);
    }
}

// Evaluate RandomBranchState with BIT-EXACT sts2.dll RandomBranchState.GetNextState semantics!
// NOTE: In sts2.dll, ALL enemies in a combat share RunState.Rng.CombatMonsterAi (`s.monster_ai_rng`)!
inline uint8_t eval_rand_branch(CombatState& s, EnemyState& e, const ExactRandBranch& rb) noexcept {
    auto get_weight = [&](const ExactRandOpt& opt) -> float {
        float base_w = opt.weight;
        // Exact TwoTailedRat.cs:125-128 & 194-219 CanSummon():
        // TurnsUntilSummonable<=0 (counter>=2), CallForBackupCount<3 (phase<3), free slot (alive<5),
        // AND no teammate currently intending CALL_FOR_BACKUP_MOVE (move_state == 3)!
        if (e.id == MonsterId::TWO_TAILED_RAT) {
            int alive_cnt = 0;
            bool teammate_calling = false;
            int max_backups = e.phase;
            for (int j = 0; j < s.num_enemies; ++j) {
                if (!s.enemies[j].alive) continue;
                alive_cnt++;
                if (&s.enemies[j] != &e && s.enemies[j].id == MonsterId::TWO_TAILED_RAT) {
                    if (s.enemies[j].phase > max_backups) max_backups = s.enemies[j].phase;
                    if (s.enemies[j].move_state == 3 && !s.enemies[j].stunned) teammate_calling = true;
                }
            }
            bool can_summon = (e.counter >= 2) && (alive_cnt < 5) && (max_backups < 3) && !teammate_calling;
            if (opt.target_node == 3) base_w = can_summon ? 0.75f : 0.0f;
            else base_w = can_summon ? (1.0f / 12.0f) : 1.0f;
        }
        float mult = 1.0f;
        uint8_t tgt = opt.target_node;
        if (opt.repeat_kind == MR_USE_ONCE) {
            for (int i = 0; i < e.move_log_len; ++i) {
                if (e.move_log[i] == tgt) { mult = 0.0f; break; }
            }
        } else if (opt.repeat_kind == MR_CANNOT_REPEAT || opt.repeat_kind == MR_MAX_X) {
            int lim = (opt.repeat_kind == MR_CANNOT_REPEAT) ? 1 : std::max<int>(1, opt.max_times);
            if (e.move_log_len >= lim) {
                bool all_same = true;
                for (int k = 0; k < lim; ++k) {
                    if (e.move_log[e.move_log_len - 1 - k] != tgt) { all_same = false; break; }
                }
                if (all_same) mult = 0.0f;
            }
        }
        if (opt.cooldown > 0 && mult > 0.0f) {
            int start = std::max<int>(0, static_cast<int>(e.move_log_len) - static_cast<int>(opt.cooldown));
            for (int i = start; i < e.move_log_len; ++i) {
                if (e.move_log[i] == tgt) return 0.0f;
            }
        }
        return mult * base_w;
    };

    float total_w = 0.0f;
    float wts[8] = {};
    for (int i = 0; i < rb.num_opts && i < 8; ++i) {
        wts[i] = get_weight(rb.opts[i]);
        total_w += wts[i];
    }
    // Exact RandomBranchState.cs:112-121: ALWAYS calls NextFloat(total_w) even when total_w == 0.0f!
    float r = s.monster_ai_rng.next_float(total_w);
    for (int i = 0; i < rb.num_opts && i < 8; ++i) {
        r -= wts[i];
        if (r <= 0.0f) return rb.opts[i].target_node;
    }
    return rb.opts[rb.num_opts - 1].target_node;
}

inline void append_enemy_move_log(EnemyState& e, uint8_t mv) noexcept {
    if (e.move_log_len < 16) e.move_log[e.move_log_len++] = mv;
    else {
        for (int i = 1; i < 16; ++i) e.move_log[i - 1] = e.move_log[i];
        e.move_log[15] = mv;
    }
}

// Exact replica of MonsterMoveStateMachine.RollMove for ALL 102 Act 1-3 monsters!
inline void exact_roll_next_move(CombatState& s, int enemy_idx, bool is_first_turn) noexcept {
    EnemyState& e = s.enemies[enemy_idx];
    if (!e.alive && !(e.flags & EF_REVIVING) && !(e.flags2 & EF2_DEAD_SEGMENT)) return;

    const ExactMonsterDef* md = get_exact_monster_def(e.id, s.ascension);
    if (!md || md->num_moves == 0) {
        e.intent_type = INTENT_ATTACK; e.intent_dmg = 10; e.intent_hits = 1;
        return;
    }

    // After CreatureCmd.Stun turn completes, resume directly at e.move_state without advancing follow_up_node!
    if (e.flags2 & EF2_STUN_RESUME) {
        e.flags2 &= static_cast<uint8_t>(~EF2_STUN_RESUME);
        e.flags &= static_cast<uint8_t>(~EF_PERFORMED_CUR);
        append_enemy_move_log(e, e.move_state);
        sync_exact_enemy_intent(e, s.ascension);
        return;
    }

    // Special starter-move-index monsters (KinFollower, CorpseSlug, ScrollOfBiting, TwoTailedRat, DecimillipedeSegment)
    if (!(e.flags & EF_PERFORMED_FIRST) && (is_first_turn || (e.flags2 & EF2_NEEDS_FIRST_ROLL))) {
        e.flags2 &= static_cast<uint8_t>(~EF2_NEEDS_FIRST_ROLL);
        uint8_t cur = md->init_node;
        if (e.id == MonsterId::KIN_FOLLOWER) {
            // KinFollower.cs:116: Index 0 -> POWER_DANCE (2), Index 1 -> QUICK_SLASH (0), Index 2 -> BOOMERANG (1)
            static constexpr uint8_t kin_init[3] = {2, 0, 1};
            cur = kin_init[e.slot_idx % 3];
        } else if (e.id == MonsterId::CHOMPER && e.slot_idx == 1) {
            // ChompersNormal: 2nd Chomper has ScreamFirst=true -> SCREECH_MOVE (1) on Turn 1!
            cur = 1;
        } else if (e.id == MonsterId::INKLET && e.slot_idx == 1) {
            // InkletsNormal: middle Inklet has MiddleInklet=true -> WHIRLWIND_MOVE (2) on Turn 1!
            cur = 2;
        } else if (e.id == MonsterId::PUNCH_CONSTRUCT && e.slot_idx == 10) {
            // PunchOffEventEncounter: 1st PunchConstruct has StartsWithFastPunch=true -> FAST_PUNCH_MOVE (1)!
            cur = 1;
        } else if (e.id == MonsterId::TWO_TAILED_RAT && e.slot_idx == 255) {
            // Dynamically summoned TwoTailedRat has StarterMoveIndex == -1 -> starts at RAND (100)!
            cur = 100;
        } else if (e.id == MonsterId::CORPSE_SLUG || e.id == MonsterId::SCROLL_OF_BITING ||
                   e.id == MonsterId::TWO_TAILED_RAT ||
                   e.id == MonsterId::DECIMILLIPEDE_SEGMENT_FRONT ||
                   e.id == MonsterId::DECIMILLIPEDE_SEGMENT_MIDDLE ||
                   e.id == MonsterId::DECIMILLIPEDE_SEGMENT_BACK) {
            cur = static_cast<uint8_t>(e.slot_idx % std::min<uint8_t>(3, md->num_moves));
        }

        // Resolve initial node if it is a branch node (CondBranch or RandBranch)
        int guard = 0;
        while (cur >= 100 && guard++ < 8) {
            if (cur >= 200) {
                int ci = cur - 200;
                cur = (ci < md->num_conds) ? eval_cond_branch(s, enemy_idx, md->conds[ci]) : 0;
            } else {
                int ri = cur - 100;
                cur = (ri < md->num_rands) ? eval_rand_branch(s, e, md->rands[ri]) : 0;
            }
        }
        if (cur >= md->num_moves) cur = 0;
        e.move_state = cur;
        e.flags &= static_cast<uint8_t>(~EF_PERFORMED_CUR);
        append_enemy_move_log(e, cur);
        sync_exact_enemy_intent(e, s.ascension);
        return;
    }

    // Subsequent turns: respect MustPerformOnceBeforeTransitioning!
    if (e.move_state < md->num_moves) {
        const ExactMoveDef& cur_m = md->moves[e.move_state];
        if (cur_m.must_perform_once && !(e.flags & EF_PERFORMED_CUR)) {
            sync_exact_enemy_intent(e, s.ascension);
            return;
        }
        uint8_t nxt = cur_m.follow_up_node;
        if (nxt == 255) nxt = md->init_node;
        int guard = 0;
        while (nxt >= 100 && guard++ < 8) {
            if (nxt >= 200) {
                int ci = nxt - 200;
                nxt = (ci < md->num_conds) ? eval_cond_branch(s, enemy_idx, md->conds[ci]) : 0;
            } else {
                int ri = nxt - 100;
                nxt = (ri < md->num_rands) ? eval_rand_branch(s, e, md->rands[ri]) : 0;
            }
        }
        if (nxt >= md->num_moves) nxt = 0;
        e.move_state = nxt;
        e.flags &= static_cast<uint8_t>(~EF_PERFORMED_CUR);
        append_enemy_move_log(e, nxt);
        sync_exact_enemy_intent(e, s.ascension);
    }
}

// Execute a move for enemy `enemy_idx` with 100% exact sts2.dll semantics!
// Returns `true` if enemy turn must pause for `CHOICE_KNOWLEDGE_CURSE` (KnowledgeDemon)!
inline bool exact_execute_enemy_move(CombatState& s, int enemy_idx) noexcept {
    EnemyState& e = s.enemies[enemy_idx];
    if (s.done) return false;

    const bool tough = s.ascension >= 8;
    const bool deadly = s.ascension >= 9;

    // Handle reviving / dead-segment monsters that still execute their Enemy-turn state (TestSubject, Decimillipede, Illusion)
    if (!e.alive) {
        if (e.flags & EF_REVIVING) {
            if (e.id == MonsterId::TEST_SUBJECT) {
                // TestSubject RespawnMove: heal to 200/212 (P2) or 300/313 (P3), swap powers!
                e.flags &= static_cast<uint8_t>(~EF_REVIVING);
                e.flags |= (EF_PERFORMED_FIRST | EF_PERFORMED_CUR);
                e.alive = 1;
                e.phase++;
                e.block = 0;
                e.max_hp = scale_hp_mp(s, e.phase == 1 ? (tough ? 212 : 200) : (tough ? 313 : 300));
                e.hp = e.max_hp;
                if (e.phase == 1) {
                    e.powers.set(PowerId::PAINFUL_STABS_POWER, 1);
                } else {
                    e.powers.set(PowerId::ADAPTABLE_POWER, 0);
                    e.powers.set(PowerId::PAINFUL_STABS_POWER, 0);
                    e.powers.set(PowerId::NEMESIS_POWER, 1);
                    e.flags &= static_cast<uint8_t>(~EF_NEMESIS_TOGGLE);
                }
                return false;
            }
            if (e.powers.get(PowerId::ILLUSION_POWER) > 0) {
                // IllusionPower ReviveMove: revive to full HP preserving buffs!
                e.flags &= static_cast<uint8_t>(~EF_REVIVING);
                e.alive = 1;
                e.hp = e.max_hp;
                e.block = 0;
                return false;
            }
        }
        if (e.flags2 & EF2_DEAD_SEGMENT) {
            // DecimillipedeSegment: Turn 1 = DEAD_MOVE (revive_timer 2->1 -> queue REATTACH_MOVE!), Turn 2 = REATTACH_MOVE (heal 25 HP -> RAND)!
            if (e.revive_timer > 1) {
                e.revive_timer--;
                e.move_state = 4; // REATTACH_MOVE
                e.flags &= static_cast<uint8_t>(~EF_PERFORMED_CUR); // Must keep REATTACH_MOVE on next turn!
                append_enemy_move_log(e, 3); // DEAD_MOVE
                sync_exact_enemy_intent(e, s.ascension);
            } else {
                e.flags2 &= static_cast<uint8_t>(~EF2_DEAD_SEGMENT);
                e.revive_timer = 0;
                e.alive = 1;
                int16_t reatt = e.powers.get(PowerId::REATTACH_POWER);
                e.hp = (reatt > 0) ? reatt : 25;
                e.block = 0;
                e.move_state = 4; // REATTACH_MOVE -> follow_up_node = 100 (RAND)!
                append_enemy_move_log(e, 4);
                e.flags |= (EF_PERFORMED_FIRST | EF_PERFORMED_CUR);
            }
            return false;
        }
        return false;
    }

    if (e.stunned) {
        if (e.stunned == 2) {
            // Newly spawned stunned minion (Wriggler / SneakyGremlin / FatGremlin): roll initial move next turn!
            e.stunned = 0;
            e.flags2 |= EF2_NEEDS_FIRST_ROLL;
        } else {
            // Mid-combat CreatureCmd.Stun (Ravenous / Burrowed / Slumber / Flutter): resume at e.move_state next turn!
            e.stunned = 0;
            e.flags |= EF_PERFORMED_FIRST;
            e.flags2 |= EF2_STUN_RESUME;
        }
        return false;
    }

    e.flags |= (EF_PERFORMED_FIRST | EF_PERFORMED_CUR);

    const ExactMonsterDef* md = get_exact_monster_def(e.id, s.ascension);
    if (!md || e.move_state >= md->num_moves) return false;
    const ExactMoveDef& m = md->moves[e.move_state];

    // Helper for powered enemy attacks (handles BackAttack inside single floor, Vigor across ALL hits,
    // PainfulStabs, SuckPower, PaperCuts, Imbalanced, AND 2P TargetingAllOpponents hitting ALL alive players!)
    auto do_attack = [&](int32_t base_dmg, int hits) {
        int total_unblocked_hits = 0;
        bool all_players_blocked = true;
        if (s.num_players <= 1) {
            if (!e.alive || s.done) return;
            bool back_atk = false;
            if (s.player.powers.get(PowerId::SURROUNDED_POWER) > 0) {
                back_atk = (surrounded_enemy_side(e, enemy_idx) != s.player.facing_enemy);
            }
            int32_t hp_before_atk = s.player.hp;
            int32_t osty_hp_before_atk = s.player.osty_hp;
            for (int h = 0; h < hits && s.player.hp > 0 && !s.player.is_downed && e.alive; ++h) {
                const int16_t e_doom = e.powers.get(PowerId::DOOM_POWER);
                const bool undying_half = ((s.player.necro_relic_mask & NRF_UNDYING_SIGIL) != 0) && (e_doom > 0) && (e.hp <= e_doom);
                int32_t dmg = calc_attack_damage(base_dmg, e.powers, s.player.powers, false, true, 0, back_atk, false, false, false, (s.player.silent_relic_mask & SRF_PAPER_KRANE) != 0, undying_half);
                int32_t hp_pre_hit = s.player.hp;
                deal_damage_to_player(s, dmg, false, true, &e, nullptr);
                if (s.player.hp < hp_pre_hit) {
                    total_unblocked_hits++;
                    int16_t pc = e.powers.get(PowerId::PAPER_CUTS_POWER);
                    if (pc > 0 && s.player.max_hp > 1) {
                        s.player.max_hp = static_cast<int16_t>(std::max<int32_t>(1, s.player.max_hp - pc));
                        if (s.player.hp > s.player.max_hp) s.player.hp = s.player.max_hp;
                    }
                    int16_t ps = e.powers.get(PowerId::PAINFUL_STABS_POWER);
                    for (int k = 0; k < ps; ++k) {
                        s.player.discard.push_back(make_status_card(s, CardId::WOUND));
                    }
                }
            }
            if (s.player.hp != hp_before_atk || s.player.osty_hp != osty_hp_before_atk) {
                all_players_blocked = false;
            }
        } else {
            // R7 P1-1 (Exact CIL AttackCommand + CreatureCmd.Damage):
            // Outer loop over hits, inner loop over alive players, with per-hit check_combat_end(s) at end of each hit
            // so CoveredPower/GuardedPower AfterDeath strips before hit h+1 and Thorns on P0 kills enemy AFTER hit h hits P1!
            const uint8_t saved = s.actor_slot;
            int32_t hp_before[2], osty_before[2];
            for (uint8_t ps = 0; ps < 2; ++ps) {
                const PlayerState& lp = get_logical_player(s, ps);
                hp_before[ps] = lp.hp;
                osty_before[ps] = lp.osty_hp;
            }
            for (int h = 0; h < hits && !s.done && e.alive && !(e.flags & EF_REVIVING); ++h) {
                uint8_t alive_this_hit = 0;
                for (uint8_t ps = 0; ps < 2; ++ps) {
                    const PlayerState& lp = get_logical_player(s, ps);
                    if (!lp.is_downed && lp.hp > 0) alive_this_hit |= static_cast<uint8_t>(1u << ps);
                }
                if (alive_this_hit == 0) break;
                // P1-4 FIX: Snapshot attacker powers & HP before inner 2P player loop so ps=0 Thorns/FlameBarrier/Reflect
                // killing e (which clears e.powers) does NOT corrupt ps=1's same-hit damage/PaperCuts/PainfulStabs!
                const PowerMap e_powers_snap = e.powers;
                const int16_t e_hp_snap = e.hp;
                for (uint8_t ps = 0; ps < 2 && !s.done; ++ps) {
                    if (!(alive_this_hit & (1u << ps))) continue;
                    set_active_player(s, ps);
                    if (s.player.is_downed || s.player.hp <= 0) continue;
                    bool back_atk = false;
                    if (s.player.powers.get(PowerId::SURROUNDED_POWER) > 0) {
                        back_atk = (surrounded_enemy_side(e, enemy_idx) != s.player.facing_enemy);
                    }
                    const int16_t e_doom = e_powers_snap.get(PowerId::DOOM_POWER);
                    const bool undying_half = ((s.player.necro_relic_mask & NRF_UNDYING_SIGIL) != 0) && (e_doom > 0) && (e_hp_snap <= e_doom);
                    int32_t dmg = calc_attack_damage(base_dmg, e_powers_snap, s.player.powers, false, true, 0, back_atk, false, false, false, (s.player.silent_relic_mask & SRF_PAPER_KRANE) != 0, undying_half);
                    int32_t hp_pre_hit = s.player.hp;
                    deal_damage_to_player(s, dmg, false, true, &e, nullptr);
                    if (s.player.hp < hp_pre_hit) {
                        total_unblocked_hits++;
                        int16_t pc = e_powers_snap.get(PowerId::PAPER_CUTS_POWER);
                        if (pc > 0 && s.player.max_hp > 1) {
                            s.player.max_hp = static_cast<int16_t>(std::max<int32_t>(1, s.player.max_hp - pc));
                            if (s.player.hp > s.player.max_hp) s.player.hp = s.player.max_hp;
                        }
                        int16_t ps_stabs = e_powers_snap.get(PowerId::PAINFUL_STABS_POWER);
                        for (int k = 0; k < ps_stabs; ++k) {
                            s.player.discard.push_back(make_status_card(s, CardId::WOUND));
                        }
                    }
                }
                if (check_combat_end(s)) break;
            }
            for (uint8_t ps = 0; ps < 2; ++ps) {
                const PlayerState& lp = get_logical_player(s, ps);
                if (lp.hp != hp_before[ps] || lp.osty_hp != osty_before[ps]) all_players_blocked = false;
            }
            set_active_player(s, saved);
        }
        // VigorPower clears AFTER the full multi-hit AttackCommand (VigorPower.cs:3759-3816)!
        if (e.powers.get(PowerId::VIGOR_POWER) > 0) {
            e.powers.set(PowerId::VIGOR_POWER, 0);
        }
        // SuckPower (FossilStalker, v0.115.0): +amount STR per unblocked hit to Player ONLY (not Osty/Wuppy)!
        int16_t suck = e.powers.get(PowerId::SUCK_POWER);
        if (suck > 0 && total_unblocked_hits > 0 && e.alive) {
            apply_power(e.powers, PowerId::STRENGTH_POWER, static_cast<int16_t>(suck * total_unblocked_hits));
        }
        // ImbalancedPower (BowlbugRock): if attacks are fully blocked (0 HP lost by Player or Osty), sets off-balance!
        if (hits > 0 && e.alive && e.powers.get(PowerId::IMBALANCED_POWER) > 0 && all_players_blocked) {
            e.flags2 |= EF2_OFF_BALANCE;
        }
    };

    // Handle special moves that override standard execution cleanly
    switch (m.special_move) {
        case MS_WATERFALL_ABOUT_TO_BLOW:
            // WaterfallGiant.cs:298-299: AboutToBlowMove saves SteamEruptionDamage & removes SteamEruptionPower HERE!
            e.saved_steam_dmg = e.powers.get(PowerId::STEAM_ERUPTION_POWER);
            e.powers.set(PowerId::STEAM_ERUPTION_POWER, 0);
            return false;

        case MS_WATERFALL_EXPLODE: {
            do_attack(e.saved_steam_dmg, 1);
            e.flags &= static_cast<uint8_t>(~EF_ABOUT_TO_BLOW);
            e.alive = 0;
            e.hp = 0;
            e.block = 0;
            e.powers.clear();
            clear_enemy_2p_debuff_arrays(e);
            on_any_creature_died_melancholy(s);
            return false;
        }

        case MS_WATERFALL_PRESSURE_GUN: {
            int32_t d = (deadly ? 23 : 20) + 5 * e.counter;
            e.counter++;
            do_attack(d, 1);
            if (e.alive) apply_power(e.powers, PowerId::STEAM_ERUPTION_POWER, 3);
            return false;
        }

        case MS_AEONGLASS_INTENSITY: {
            // IncreasingIntensity (Aeonglass.cs:143-166, R4 P2-2): store WitherUpgradeCount on Aeonglass e.counter!
            if (e.counter < 20) e.counter++;
            const uint8_t next_int = e.counter;
            for_each_alive_player_combat(s, [&]() {
                s.player.aeonglass_intensity = next_int;
                const int wither_cnt = deadly ? 2 : 1;
                for (int wk = 0; wk < wither_cnt; ++wk) {
                    CardInstance wc = make_status_card(s, CardId::WITHER);
                    wc.misc = static_cast<int16_t>(next_int);
                    insert_card_into_discard_random(s, wc);
                }
            });
            apply_power(e.powers, PowerId::STRENGTH_POWER, static_cast<int16_t>((deadly ? 4 : 3) + (next_int - 1)));
            return false;
        }

        case MS_KNOWLEDGE_CURSE: {
            if (e.counter < 3) {
                uint8_t alive_mask = 0;
                if (s.num_players > 1) {
                    if (!get_logical_player(s, 0).is_downed && get_logical_player(s, 0).hp > 0) alive_mask |= 1u;
                    if (!get_logical_player(s, 1).is_downed && get_logical_player(s, 1).hp > 0) alive_mask |= 2u;
                } else if (s.player.hp > 0) {
                    alive_mask = 1u;
                }
                if (alive_mask != 0) {
                    const uint8_t first_slot = (alive_mask & 1u) ? 0 : 1;
                    s.choice.mode = CHOICE_KNOWLEDGE_CURSE;
                    s.choice.pending_enemy_idx = static_cast<int8_t>(enemy_idx);
                    s.choice.pending_curse_rank = e.counter;
                    s.choice.pending_draw = static_cast<uint8_t>(alive_mask & ~(1u << first_slot)); // remaining players to curse!
                    s.choice.num_candidates = 2;
                    s.choice.candidates[0] = 0; // Disintegration(6+k)
                    s.choice.candidates[1] = 1; // MindRot(1) / Sloth(3) / WasteAway(1)
                    s.choice_actor_slot = first_slot;
                    e.counter++;
                    return true; // Pause enemy turn for player choice!
                }
            }
            return false;
        }

        case MS_TEST_SUBJECT_MULTICLAW: {
            int hits = 3 + e.counter;
            e.counter++;
            do_attack(deadly ? 11 : 10, hits);
            return false;
        }

        case MS_ENTOMANCER_PHEROMONE: {
            int16_t hive = e.powers.get(PowerId::PERSONAL_HIVE_POWER);
            if (hive < 3) {
                apply_power(e.powers, PowerId::PERSONAL_HIVE_POWER, 1);
                apply_power(e.powers, PowerId::STRENGTH_POWER, 1);
            } else {
                apply_power(e.powers, PowerId::STRENGTH_POWER, 2);
            }
            return false;
        }

        case MS_FORGOTTEN_DREAD: {
            int32_t d = (deadly ? 15 : 13) + e.powers.get(PowerId::DEXTERITY_POWER);
            do_attack(d, 1);
            return false;
        }

        case MS_FORGOTTEN_MIASMA: {
            // TheForgotten.cs:57-59: -2 DEX to ALL alive players, GainBlock(8 * mp_mult) BEFORE +2 DEX to self!
            for_each_alive_player_combat(s, [&]() {
                int16_t before_dex = s.player.powers.get(PowerId::DEXTERITY_POWER);
                apply_power(s.player.powers, PowerId::DEXTERITY_POWER, -2, false);
                int16_t drained = static_cast<int16_t>(before_dex - s.player.powers.get(PowerId::DEXTERITY_POWER));
                if (drained > 0) {
                    if (s.num_players > 1 && s.actor_slot == 1) e.stolen_stat_p1 = static_cast<int16_t>(e.stolen_stat_p1 + drained);
                    else e.stolen_stat = static_cast<int16_t>(e.stolen_stat + drained);
                }
            });
            int32_t blk = static_cast<int32_t>(8 + e.powers.get(PowerId::DEXTERITY_POWER)) * (s.num_players > 1 ? 2 : 1);
            if (blk > 0) e.block = static_cast<int16_t>(std::min<int32_t>(999, e.block + blk));
            apply_power(e.powers, PowerId::DEXTERITY_POWER, 2);
            return false;
        }

        case MS_LOST_DEBILITATE: {
            // TheLost.cs:51-52: -2 STR to ALL alive players, +2 STR to self!
            for_each_alive_player_combat(s, [&]() {
                int16_t before_str = s.player.powers.get(PowerId::STRENGTH_POWER);
                apply_power(s.player.powers, PowerId::STRENGTH_POWER, -2, false);
                int16_t drained = static_cast<int16_t>(before_str - s.player.powers.get(PowerId::STRENGTH_POWER));
                if (drained > 0) {
                    if (s.num_players > 1 && s.actor_slot == 1) e.stolen_stat_p1 = static_cast<int16_t>(e.stolen_stat_p1 + drained);
                    else e.stolen_stat = static_cast<int16_t>(e.stolen_stat + drained);
                }
            });
            if (e.alive) apply_power(e.powers, PowerId::STRENGTH_POWER, 2);
            return false;
        }

        case MS_SOUL_FYSH_BECKON: {
            // 1 Beckon to Draw (Random) + 1 Beckon to Discard for ALL alive players!
            for_each_alive_player_combat(s, [&]() {
                insert_card_into_draw_random(s, make_status_card(s, CardId::BECKON));
                s.player.discard.push_back(make_status_card(s, CardId::BECKON));
            });
            return false;
        }

        case MS_INSATIABLE_LIQUIFY: {
            // TheInsatiable.cs:143-149 (R4 P1-4): per-player Sandpit(4) + 3 FranticEscape to Draw + 3 to Discard for ALL alive players!
            if (s.num_players > 1) {
                for (uint8_t ps = 0; ps < 2; ++ps) {
                    const PlayerState& lp = get_logical_player(s, ps);
                    if (!lp.is_downed && lp.hp > 0 && e.sandpit_by_slot[ps] <= 0) {
                        e.sandpit_by_slot[ps] = 4;
                    }
                }
                int16_t min_sp = 0;
                for (uint8_t ps = 0; ps < 2; ++ps) {
                    if (e.sandpit_by_slot[ps] > 0 && (min_sp == 0 || e.sandpit_by_slot[ps] < min_sp)) {
                        min_sp = e.sandpit_by_slot[ps];
                    }
                }
                e.powers.set(PowerId::SANDPIT_POWER, min_sp);
            } else {
                if (e.powers.get(PowerId::SANDPIT_POWER) <= 0) e.powers.set(PowerId::SANDPIT_POWER, 4);
            }
            for_each_alive_player_combat(s, [&]() {
                for (int k = 0; k < 3; ++k) insert_card_into_draw_random(s, make_status_card(s, CardId::FRANTIC_ESCAPE));
                for (int k = 0; k < 3; ++k) insert_card_into_discard_random(s, make_status_card(s, CardId::FRANTIC_ESCAPE));
            });
            return false;
        }

        case MS_NOISEBOT_NOISE: {
            // 1 Dazed to Discard + 1 Dazed to Draw (Random) for ALL alive players!
            for_each_alive_player_combat(s, [&]() {
                s.player.discard.push_back(make_status_card(s, CardId::DAZED));
                insert_card_into_draw_random(s, make_status_card(s, CardId::DAZED));
            });
            return false;
        }

        case MS_QUEEN_BURN_BRIGHT: {
            // +1 STR to all living teammates (TorchHeadAmalgam), +20 (*2 in 2P) Block to Queen!
            for (int j = 0; j < s.num_enemies; ++j) {
                if (j != enemy_idx && s.enemies[j].alive) {
                    apply_power(s.enemies[j].powers, PowerId::STRENGTH_POWER, 1);
                }
            }
            e.block = static_cast<int16_t>(std::min<int32_t>(999, e.block + (s.num_players > 1 ? 40 : 20)));
            return false;
        }

        case MS_GUARDBOT_GUARD: {
            // Exact v0.115.0 CIL: Guardbot.GuardMove uses ValueProp.Unpowered (4), NOT ValueProp.Move (8) -> 15 Block (1.0x in 2P)!
            for (int j = 0; j < s.num_enemies; ++j) {
                if (j != enemy_idx && s.enemies[j].alive && s.enemies[j].id == MonsterId::FABRICATOR) {
                    s.enemies[j].block = static_cast<int16_t>(std::min<int32_t>(999, s.enemies[j].block + 15));
                    break;
                }
            }
            return false;
        }

        case MS_OBSCURA_WAIL: {
            // +3 STR to ALL living enemies (including self and Parafright!)
            for (int j = 0; j < s.num_enemies; ++j) {
                if (s.enemies[j].alive) apply_power(s.enemies[j].powers, PowerId::STRENGTH_POWER, 3);
            }
            return false;
        }

        case MS_FOGMOG_SUMMON: {
            // Overgrowth.cs:33 Slots=["illusion"(0), "fogmog"(1)] -> EyeWithTeeth acts BEFORE Fogmog!
            spawn_exact_enemy(s, MonsterId::EYE_WITH_TEETH, 0, -1, -1, true, false, false, /*turn_order=*/0);
            return false;
        }

        case MS_OBSCURA_SUMMON: {
            // TheObscuraNormal.Slots = ["illusion"(0), "obscura"(1)] -> Parafright acts BEFORE TheObscura!
            spawn_exact_enemy(s, MonsterId::PARAFRIGHT, 0, -1, -1, true, false, false, /*turn_order=*/0);
            return false;
        }

        case MS_LIVING_FOG_BLOAT: {
            // LivingFog.cs:89-101: spawns GasBomb into bomb1..bomb5 (turn_order 0..4 < livingFog=5) BEFORE attacking!
            static constexpr uint8_t bomb_ords[5] = {0, 1, 2, 3, 4};
            uint8_t ord = pick_free_turn_order(s, bomb_ords, 5, 0);
            spawn_exact_enemy(s, MonsterId::GAS_BOMB, 0, -1, -1, true, false, false, ord);
            do_attack(m.dmg, m.hits);
            return false;
        }

        case MS_GAS_BOMB_EXPLODE: {
            do_attack(deadly ? 9 : 8, 1);
            e.alive = 0;
            e.hp = 0;
            e.block = 0;
            e.powers.clear();
            clear_enemy_2p_debuff_arrays(e);
            on_any_creature_died_melancholy(s);
            return false;
        }

        case MS_OVICOPTER_LAY_EGGS: {
            // Ovicopter.cs:85-93 & OvicopterNormal.Slots = ["egg1"(0).."egg5"(4), "ovicopter"(5)]:
            // Spawns up to 3 ToughEggs into LastOrDefault unused slot (egg5->egg4->egg3), rolling unique HP per spawn,
            // then SortEnemiesBySlotName puts them in ascending slot order (egg3, egg4, egg5)!
            static constexpr uint8_t egg_rev_ords[5] = {4, 3, 2, 1, 0};
            uint8_t chosen_ords[3];
            int16_t chosen_hps[3];
            int n_spawn = 0;
            // Track already-used MaxHp values + newly rolled ones
            int16_t used_hps[12];
            int n_used = 0;
            for (int j = 0; j < s.num_enemies && n_used < 12; ++j) {
                if (s.enemies[j].alive || (s.enemies[j].flags & EF_REVIVING)) used_hps[n_used++] = s.enemies[j].max_hp;
            }
            bool used_ord[6] = {};
            for (int j = 0; j < s.num_enemies; ++j) {
                if ((s.enemies[j].alive || (s.enemies[j].flags & EF_REVIVING)) && s.enemies[j].turn_order < 6) {
                    used_ord[s.enemies[j].turn_order] = true;
                }
            }
            const ExactMonsterDef* emd = get_exact_monster_def(MonsterId::TOUGH_EGG, s.ascension);
            int16_t emin = emd ? emd->min_hp : (tough ? 15 : 14);
            int16_t emax = emd ? emd->max_hp : (tough ? 19 : 18);
            for (int k = 0; k < 3; ++k) {
                uint8_t ord = 255;
                for (int c = 0; c < 5; ++c) {
                    if (!used_ord[egg_rev_ords[c]]) { ord = egg_rev_ords[c]; break; }
                }
                if (ord == 255) break;
                used_ord[ord] = true;
                // Exact SetUniqueMonsterHpValue (R3 P2-1: compare MP-scaled HP against used_hps!)
                int16_t pool[16]; int pcnt = 0;
                for (int16_t v = emin; v <= emax && pcnt < 16; ++v) {
                    const int16_t sv = scale_hp_mp(s, v);
                    bool taken = false;
                    for (int u = 0; u < n_used; ++u) if (used_hps[u] == sv) { taken = true; break; }
                    if (!taken) pool[pcnt++] = v;
                }
                int16_t hp = (pcnt > 0) ? pool[s.combat_rng.next_int(pcnt)]
                                        : static_cast<int16_t>(s.combat_rng.next_int(emin, emax + 1));
                if (n_used < 12) used_hps[n_used++] = scale_hp_mp(s, hp);
                chosen_ords[n_spawn] = ord;
                chosen_hps[n_spawn] = hp;
                n_spawn++;
            }
            // Spawn in ascending turn_order (egg3, egg4, egg5) to match sts2 SortEnemiesBySlotName slot alignment!
            for (int k = n_spawn - 1; k >= 0; --k) {
                spawn_exact_enemy(s, MonsterId::TOUGH_EGG, static_cast<uint8_t>(k), -1, chosen_hps[k], true, false, false, chosen_ords[k]);
            }
            return false;
        }

        case MS_TOUGH_EGG_HATCH: {
            // ToughEgg.cs:161-174: clear all powers except MinionPower, roll Hatchling HP 19..22 (A0) / 20..23 (A8+) via Niche!
            int16_t nhp = tough ? static_cast<int16_t>(s.combat_rng.next_int(20, 24))
                                : static_cast<int16_t>(s.combat_rng.next_int(19, 23));
            if (s.num_players > 1) nhp = scale_hp_mp(s, nhp);
            e.max_hp = nhp;
            e.hp = nhp;
            int16_t minp = e.powers.get(PowerId::MINION_POWER);
            e.powers.clear();
            clear_enemy_2p_debuff_arrays(e);
            if (minp > 0) e.powers.set(PowerId::MINION_POWER, minp);
            return false;
        }

        case MS_FABRICATOR_SUMMON:
        case MS_FABRICATOR_STRIKE_SUMMON: {
            // Fabricator.cs:76-118 & FabricatorNormal.Slots = ["bot1"(0), "bot2"(1), "fabricator"(2), "bot3"(3), "bot4"(4)]!
            if (m.dmg > 0 && m.hits > 0) do_attack(m.dmg, m.hits);
            static constexpr uint8_t bot_ords[4] = {0, 1, 3, 4};
            auto spawn_bot = [&](MonsterId a, uint8_t code_a, MonsterId b, uint8_t code_b) {
                if (!e.alive || s.done) return;
                if (s.num_players <= 1 && s.player.hp <= 0) return;
                uint8_t ord = pick_free_turn_order(s, bot_ords, 4, 255);
                if (ord == 255) return; // All 4 bot slots occupied!
                MonsterId opts[2]; uint8_t codes[2]; int n = 0;
                if (e.counter != code_a) { opts[n] = a; codes[n] = code_a; n++; }
                if (e.counter != code_b) { opts[n] = b; codes[n] = code_b; n++; }
                if (n == 0) return;
                int pick = s.monster_ai_rng.next_int(n);
                e.counter = codes[pick];
                spawn_exact_enemy(s, opts[pick], 0, -1, -1, true, false, false, ord);
            };
            if (m.special_move == MS_FABRICATOR_SUMMON) {
                spawn_bot(MonsterId::GUARDBOT, 1, MonsterId::NOISEBOT, 2);
                spawn_bot(MonsterId::ZAPBOT, 3, MonsterId::STABBOT, 4);
            } else {
                spawn_bot(MonsterId::ZAPBOT, 3, MonsterId::STABBOT, 4);
            }
            return false;
        }

        case MS_TWO_TAILED_BACKUP: {
            // TwoTailedRat.cs:180-191: spawns into last unused slot (second=1, first=0) with StarterMoveIndex=-1 (255)!
            static constexpr uint8_t rat_ords[5] = {4, 3, 2, 1, 0}; // LastOrDefault unused!
            uint8_t ord = pick_free_turn_order(s, rat_ords, 5, 255);
            if (ord != 255) {
                spawn_exact_enemy(s, MonsterId::TWO_TAILED_RAT, 255, -1, -1, false, false, false, ord);
            }
            uint8_t max_b = 0;
            for (int j = 0; j < s.num_enemies; ++j) {
                if (s.enemies[j].alive && s.enemies[j].id == MonsterId::TWO_TAILED_RAT) {
                    if (s.enemies[j].phase + 1 > max_b) max_b = static_cast<uint8_t>(s.enemies[j].phase + 1);
                }
            }
            for (int j = 0; j < s.num_enemies; ++j) {
                if (s.enemies[j].alive && s.enemies[j].id == MonsterId::TWO_TAILED_RAT) {
                    s.enemies[j].phase = max_b;
                }
            }
            return false;
        }

        case MS_AXEBOT_BOOT_UP: {
            int16_t blk_gain = static_cast<int16_t>((deadly ? 15 : 10) * (s.num_players > 1 ? 2 : 1));
            int16_t str_per = deadly ? 4 : 3;
            e.block = static_cast<int16_t>(std::min<int32_t>(999, e.block + blk_gain));
            apply_power(e.powers, PowerId::STRENGTH_POWER, static_cast<int16_t>(str_per * std::max<int>(1, e.counter)));
            return false;
        }

        case MS_LAGAVULIN_SLEEP: {
            int16_t asl = e.powers.get(PowerId::ASLEEP_POWER);
            if (asl > 0) {
                asl--;
                e.powers.set(PowerId::ASLEEP_POWER, asl);
                if (asl == 0) {
                    // Natural 3-turn wakeup also removes PlatingPower(12) (AsleepPower.cs:141-147)!
                    e.powers.set(PowerId::PLATING_POWER, 0);
                }
            }
            return false;
        }

        case MS_LAGAVULIN_WAKE:
            return false; // Stunned wake-up turn

        case MS_SLUMBER_SNORE: {
            // SlumberPower.cs:40-50 decrements at AfterSideTurnEnd(Enemy) and does NOT remove Plating!
            return false;
        }

        case MS_BOWLBUG_DIZZY:
            e.flags2 &= static_cast<uint8_t>(~EF2_OFF_BALANCE);
            return false;

        case MS_FROG_KNIGHT_CHARGE:
            e.flags |= EF_CHARGED;
            do_attack(m.dmg, m.hits);
            return false;

        case MS_THIEVING_SWIPE: {
            // ThievingHopper.cs:196-215: search Draw then Discard, preferring non-Basic (Uncommon->Common/Rare->Basic) via card_select_rng!
            auto is_basic = [](CardId cid) {
                return cid == CardId::STRIKE_IRONCLAD || cid == CardId::DEFEND_IRONCLAD || cid == CardId::BASH ||
                       cid == CardId::STRIKE_SILENT || cid == CardId::DEFEND_SILENT ||
                       cid == CardId::NEUTRALIZE || cid == CardId::SURVIVOR ||
                       cid == CardId::STRIKE_NECROBINDER || cid == CardId::DEFEND_NECROBINDER ||
                       cid == CardId::BODYGUARD || cid == CardId::UNLEASH ||
                       cid == CardId::STRIKE_REGENT || cid == CardId::DEFEND_REGENT ||
                       cid == CardId::FALLING_STAR || cid == CardId::VENERATE ||
                       cid == CardId::STRIKE_DEFECT || cid == CardId::DEFEND_DEFECT ||
                       cid == CardId::ZAP || cid == CardId::DUALCAST ||
                       cid == CardId::STRIKE_FOOL || cid == CardId::DEFEND_FOOL ||
                       cid == CardId::FOOLISH_SHOT;
            };
            auto is_uncommon = [](CardId cid) {
                if (is_silent_uncommon_card(cid)) return true;
                if (is_necro_uncommon_card(cid)) return true;
                if (is_regent_uncommon_card(cid)) return true;
                if (is_defect_uncommon_card(cid)) return true;
                for (int i = 0; i < kNum_kDraftFoolUncommon; ++i) {
                    if (kDraftFoolUncommon[i] == cid) return true;
                }
                if (is_mp_only_card(cid) && !is_mp_rare_card(cid)) return true;
                switch (cid) {
                    case CardId::ASHEN_STRIKE: case CardId::BATTLE_TRANCE: case CardId::BLOODLETTING:
                    case CardId::BLUDGEON: case CardId::BULLY: case CardId::BURNING_PACT:
                    case CardId::COLOSSUS: case CardId::CRUELTY: case CardId::DISMANTLE:
                    case CardId::DRUM_OF_BATTLE: case CardId::EVIL_EYE: case CardId::EXPECT_A_FIGHT:
                    case CardId::FEEL_NO_PAIN: case CardId::FIGHT_ME: case CardId::FLAME_BARRIER:
                    case CardId::FORGOTTEN_RITUAL: case CardId::HEMOKINESIS: case CardId::HOWL_FROM_BEYOND:
                    case CardId::INFERNAL_BLADE: case CardId::INFERNO: case CardId::INFLAME:
                    case CardId::JUGGLING: case CardId::PILLAGE: case CardId::RAGE:
                    case CardId::RAMPAGE: case CardId::RUPTURE: case CardId::SECOND_WIND:
                    case CardId::SPITE: case CardId::STAMPEDE: case CardId::STOMP:
                    case CardId::STONE_ARMOR: case CardId::UNRELENTING: case CardId::UPPERCUT:
                    case CardId::VICIOUS: case CardId::WHIRLWIND:
                        return true;
                    default: return false;
                }
            };
            auto is_ancient_card = [](CardId cid) -> bool {
                switch (cid) {
                    case CardId::ABUNDANCE: case CardId::APOTHEOSIS: case CardId::APPARITION:
                    case CardId::BREAK_ID: case CardId::BRIGHTEST_FLAME: case CardId::CORRUPTION:
                    case CardId::FORBIDDEN_GRIMOIRE: case CardId::MAUL: case CardId::METEOR_SHOWER:
                    case CardId::NEOWS_FURY: case CardId::PROTECTOR: case CardId::RELAX:
                    case CardId::SUPPRESS: case CardId::THE_SEALED_THRONE:
                    case CardId::BIASED_COGNITION: case CardId::QUADCAST:
                    case CardId::WHISTLE: case CardId::WISH: case CardId::WRAITH_FORM:
                        return true;
                    default: return false;
                }
            };
            // Exact SwipePower.cs priority: 0=Uncommon, 1=Common/Rare, 2=Basic, 3=Ancient/Imbued; master-deck cards only (deck_slot != 0xFF)!
            struct Cand { uint8_t pile; uint8_t idx; uint8_t prio; };
            for_each_alive_player_combat(s, [&]() {
                Cand cands[MAX_PILE * 2];
                int cnt = 0;
                uint8_t best_prio = 9;
                auto collect = [&](const CardPile<MAX_PILE>& pl, uint8_t pid) {
                    for (uint8_t i = 0; i < pl.count; ++i) {
                        const CardInstance& ci = pl.cards[i];
                        if (ci.deck_slot == 0xFF) continue;
                        CardMeta cm = get_card_meta(ci.id);
                        if (cm.type == CT_STATUS || cm.type == CT_CURSE) continue;
                        uint8_t pr = 1;
                        if (is_ancient_card(ci.id) || ci.enchant_id == static_cast<uint8_t>(EnchantId::IMBUED)) pr = 3;
                        else if (is_basic(ci.id)) pr = 2;
                        else if (is_uncommon(ci.id)) pr = 0;
                        if (pr < best_prio) best_prio = pr;
                        cands[cnt++] = {pid, i, pr};
                    }
                };
                collect(s.player.draw, 0);
                collect(s.player.discard, 1);
                int filt[MAX_PILE * 2]; int fc = 0;
                for (int i = 0; i < cnt; ++i) if (cands[i].prio == best_prio) filt[fc++] = i;
                if (fc > 0) {
                    int pick = filt[s.card_select_rng.next_int(fc)];
                    CardInstance stolen = (cands[pick].pile == 0)
                        ? s.player.draw.remove_at(cands[pick].idx)
                        : s.player.discard.remove_at(cands[pick].idx);
                    if (e.alive) {
                        if (s.actor_slot == 0) e.stolen_card = stolen;
                        else e.stolen_card_p1 = stolen;
                        s.stolen_deck_slot = stolen.deck_slot;
                        apply_power(e.powers, PowerId::SWIPE_POWER, 1);
                    }
                }
            });
            do_attack(m.dmg, m.hits);
            return false;
        }

        case MS_CEREMONIAL_STAMP: {
            int16_t plow_amt = deadly ? 160 : 150;
            if (s.num_players > 1) plow_amt = scale_enemy_power_mp(s, PowerId::PLOW_POWER, plow_amt);
            if (e.powers.get(PowerId::PLOW_POWER) <= 0) e.powers.set(PowerId::PLOW_POWER, plow_amt);
            return false;
        }

        default:
            break;
    }

    // Standard exact move execution (matches parsed decompiled sts2.dll C# 1:1!)
    if (e.id == MonsterId::TWO_TAILED_RAT && e.counter < 10) e.counter++;
    if (m.dmg > 0 && m.hits > 0) {
        do_attack(m.dmg, m.hits);
    }
    if (e.alive && e.id == MonsterId::GREMLIN_MERC) {
        int16_t th = e.powers.get(PowerId::THIEVERY_POWER);
        if (th > 0) {
            for_each_alive_player_combat(s, [&]() {
                if (s.player_gold > 0) {
                    int32_t st = std::min<int32_t>(th, s.player_gold);
                    s.player_gold -= st;
                    e.stolen_stat = static_cast<int16_t>(std::min<int32_t>(30000, e.stolen_stat + st));
                    s.stolen_gold_lost = static_cast<uint16_t>(std::min<int32_t>(60000, static_cast<int32_t>(s.stolen_gold_lost) + st));
                }
            });
        }
    }
    if (e.alive) {
        if (m.blk > 0) {
            int32_t b = m.blk + e.powers.get(PowerId::DEXTERITY_POWER);
            if (s.num_players > 1) b *= static_cast<int32_t>(s.num_players); // Exact 2.0x in 2P!
            if (b > 0) e.block = static_cast<int16_t>(std::min<int32_t>(999, e.block + b));
        }
        if (m.heal > 0) {
            int32_t h_amt = m.heal;
            if (s.num_players > 1 && (e.id == MonsterId::KNOWLEDGE_DEMON || e.id == MonsterId::WATERFALL_GIANT)) {
                h_amt *= static_cast<int32_t>(s.num_players);
            }
            e.hp = static_cast<int16_t>(std::min<int32_t>(e.max_hp, static_cast<int32_t>(e.hp) + h_amt));
        }
        // CeremonialBeast.cs:133-145: PLOW_MOVE (move_state==0) only grants +2 STR if PlowPower was NOT broken during attack!
        if (m.self_str != 0 && !(e.id == MonsterId::CEREMONIAL_BEAST && e.move_state == 0 && e.powers.get(PowerId::PLOW_POWER) <= 0)) {
            apply_power(e.powers, PowerId::STRENGTH_POWER, m.self_str);
        }
        if (m.self_dex != 0) apply_power(e.powers, PowerId::DEXTERITY_POWER, m.self_dex);
        if (m.self_plating != 0) {
            int16_t sp_amt = (s.num_players > 1 && e.powers.get(PowerId::PLATING_POWER) <= 0)
                ? scale_enemy_power_mp(s, PowerId::PLATING_POWER, m.self_plating)
                : m.self_plating;
            apply_power(e.powers, PowerId::PLATING_POWER, sp_amt);
        }
        if (m.self_thorns != 0) apply_power(e.powers, PowerId::THORNS_POWER, m.self_thorns); // signed! removes Thorns on Toadpole/SpinyToad!
        if (m.self_artifact != 0) {
            int16_t sa_amt = (s.num_players > 1 && e.powers.get(PowerId::ARTIFACT_POWER) <= 0)
                ? scale_enemy_power_mp(s, PowerId::ARTIFACT_POWER, m.self_artifact)
                : m.self_artifact;
            apply_power(e.powers, PowerId::ARTIFACT_POWER, sa_amt);
        }

        auto apply_self_spec = [&](uint16_t sp_u16, int16_t amt) {
            if (sp_u16 == 0 || amt == 0) return;
            PowerId sp = static_cast<PowerId>(sp_u16);
            int16_t scaled_amt = (s.num_players > 1 && e.powers.get(sp) <= 0)
                ? scale_enemy_power_mp(s, sp, amt)
                : amt;
            if (sp == PowerId::RITUAL_POWER) {
                // RitualPower.cs:41-44: skip trigger on the same Enemy turn it was applied!
                e.powers.add(sp, scaled_amt, /*set_skip_next_tick=*/true);
            } else if (sp == PowerId::PLOW_POWER || sp == PowerId::SANDPIT_POWER) {
                if (e.powers.get(sp) <= 0) e.powers.set(sp, scaled_amt);
            } else {
                apply_power(e.powers, sp, scaled_amt);
            }
            if (sp == PowerId::VITAL_SPARK_POWER) {
                for_each_alive_player_combat(s, [&]() { afflict_all_piles(s, AFF_TAINTED, CT_SKILL); });
            }
            if (sp == PowerId::GALVANIC_POWER) {
                for_each_alive_player_combat(s, [&]() { afflict_all_piles(s, AFF_GALVANIZED, CT_POWER); });
            }
        };
        apply_self_spec(m.special_self_power, m.special_self_amt);
        apply_self_spec(m.special_self_power2, m.special_self_amt2);

        if (m.flags & MF_REMOVE_SOAR) e.powers.set(PowerId::SOAR_POWER, 0);
        if (m.flags & (MF_ESCAPE | MF_SUICIDE)) {
            if (m.flags & MF_ESCAPE) {
                e.flags2 |= EF2_ESCAPED;
                if (e.powers.get(PowerId::SWIPE_POWER) > 0) {
                    if (e.stolen_card.id != CardId::NONE && e.stolen_card.deck_slot != 0xFF) {
                        if (s.num_players > 1) {
                            const uint8_t saved = s.actor_slot;
                            set_active_player(s, 0);
                            s.stolen_card_escaped = 1;
                            set_active_player(s, saved);
                        } else {
                            s.stolen_card_escaped = 1;
                        }
                    }
                    if (s.num_players > 1 && e.stolen_card_p1.id != CardId::NONE && e.stolen_card_p1.deck_slot != 0xFF) {
                        const uint8_t saved = s.actor_slot;
                        set_active_player(s, 1);
                        s.stolen_card_escaped = 1;
                        set_active_player(s, saved);
                    }
                }
            }
            e.alive = 0;
            e.hp = 0;
            e.block = 0;
            e.powers.clear();
            clear_enemy_2p_debuff_arrays(e);
            e.stolen_card = CardInstance{};
            e.stolen_card_p1 = CardInstance{};
            e.stolen_stat = 0;
            e.stolen_stat_p1 = 0;
            if (m.flags & MF_SUICIDE) {
                on_any_creature_died_melancholy(s);
            }
        }
    }

    for_each_alive_player_combat(s, [&]() {
        if (e.id == MonsterId::QUEEN) {
            // Exact sts2.dll Queen.YoureMineMove: Frail(99) -> Weak(99) -> Vulnerable(99) (Artifact blocks Frail first!)
            if (m.p_frail > 0) apply_power(s.player.powers, PowerId::FRAIL_POWER, m.p_frail, true);
            if (m.p_weak > 0) apply_power(s.player.powers, PowerId::WEAK_POWER, m.p_weak, true);
            if (m.p_vuln > 0) apply_power(s.player.powers, PowerId::VULNERABLE_POWER, m.p_vuln, true);
        } else {
            if (m.p_vuln > 0) apply_power(s.player.powers, PowerId::VULNERABLE_POWER, m.p_vuln, true);
            if (m.p_weak > 0) apply_power(s.player.powers, PowerId::WEAK_POWER, m.p_weak, true);
            if (m.p_frail > 0) apply_power(s.player.powers, PowerId::FRAIL_POWER, m.p_frail, true);
        }
        if (m.p_str_drain > 0) apply_power(s.player.powers, PowerId::STRENGTH_POWER, static_cast<int16_t>(-m.p_str_drain), false);
        if (m.p_dex_drain > 0) apply_power(s.player.powers, PowerId::DEXTERITY_POWER, static_cast<int16_t>(-m.p_dex_drain), false);
        if (m.special_p_debuff > 0 && m.special_p_debuff_amt != 0) {
            PowerId pd = static_cast<PowerId>(m.special_p_debuff);
            auto consume_artifact_if_blocked = [&]() noexcept -> bool {
                if (is_debuff_power(pd)) {
                    int16_t art = s.player.powers.get(PowerId::ARTIFACT_POWER);
                    if (art > 0) {
                        s.player.powers.set(PowerId::ARTIFACT_POWER, static_cast<int16_t>(art - 1));
                        return true;
                    }
                }
                return false;
            };
            if (pd == PowerId::CHAINS_OF_BINDING_POWER || pd == PowerId::SMOGGY_POWER) {
                if (!consume_artifact_if_blocked()) {
                    s.player.powers.set(pd, std::max<int16_t>(s.player.powers.get(pd), m.special_p_debuff_amt));
                }
            } else if (pd == PowerId::DAMPEN_POWER) {
                if (!consume_artifact_if_blocked()) {
                    bool was_active = s.player.powers.get(pd) > 0;
                    s.player.powers.set(pd, std::max<int16_t>(s.player.powers.get(pd), m.special_p_debuff_amt));
                    if (!was_active) {
                        auto strip_upg = [](auto& pile) {
                            for (int i = 0; i < pile.count; ++i) {
                                if (pile.cards[i].flags & CF_UPGRADED) {
                                    pile.cards[i].flags &= static_cast<uint8_t>(~CF_UPGRADED);
                                    pile.cards[i].enchant_flags |= CEF_DAMPENED_UPG;
                                }
                            }
                        };
                        strip_upg(s.player.hand);
                        strip_upg(s.player.draw);
                        strip_upg(s.player.discard);
                        strip_upg(s.player.exhaust);
                    }
                }
            } else if (pd == PowerId::HEX_POWER) {
                if (apply_power_ex(s, s.player.powers, pd, m.special_p_debuff_amt, false, false)) {
                    afflict_all_piles(s, AFF_HEXED, CT_NONE);
                }
            } else if (pd == PowerId::RINGING_POWER) {
                if (apply_power_ex(s, s.player.powers, pd, 1, false, false)) {
                    afflict_all_piles(s, AFF_RINGING, CT_NONE);
                }
            } else if (pd == PowerId::SHRINK_POWER) {
                // ShrinkerBeetle applies ShrinkPower(-1) (infinite until Shrinker dies)!
                if (!consume_artifact_if_blocked()) {
                    s.player.powers.set(pd, m.special_p_debuff_amt);
                }
            } else {
                apply_power(s.player.powers, pd, m.special_p_debuff_amt, true);
            }
        }
        if (m.status_card_id > 0) {
            CardId cid = static_cast<CardId>(m.status_card_id);
            for (uint8_t k = 0; k < m.status_to_hand; ++k) {
                CardInstance sc = make_status_card(s, cid);
                if (s.player.hand.count < MAX_HAND) s.player.hand.push_back(sc);
                else s.player.discard.push_back(sc);
            }
            for (uint8_t k = 0; k < m.status_to_draw; ++k) {
                insert_card_into_draw_random(s, make_status_card(s, cid));
            }
            for (uint8_t k = 0; k < m.status_to_discard; ++k) {
                s.player.discard.push_back(make_status_card(s, cid));
            }
        }
    });
    return false;
}
