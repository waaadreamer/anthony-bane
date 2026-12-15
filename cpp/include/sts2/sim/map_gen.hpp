#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include "sts2/core/generated_macro_tables.hpp"
#include "sts2/core/rng.hpp"

namespace sts2 {

// Exact MegaCrit.Sts2.Core.Map.MapPointType enum values (verified against sts2.dll)
enum MapPointType : uint8_t {
    MPT_UNASSIGNED = 0,
    MPT_UNKNOWN    = 1,
    MPT_SHOP       = 2,
    MPT_TREASURE   = 3,
    MPT_REST_SITE  = 4,
    MPT_MONSTER    = 5,
    MPT_ELITE      = 6,
    MPT_BOSS       = 7,
    MPT_ANCIENT    = 8,
};

constexpr int MAP_WIDTH    = 7;
constexpr int MAX_MAP_ROWS = 19; // Row 0 = Ancient, 1..15 = rooms, 16 = Boss, 17 = SecondBoss

// Exact Box-Muller NextGaussianInt matching MegaCrit.Sts2.Core.Random.Rng::NextGaussianInt
inline int32_t rng_next_gaussian_int(Rng& rng, int32_t mean, int32_t std_dev, int32_t min_val, int32_t max_val) noexcept {
    constexpr double kTwoPi = 6.283185307179586476925286766559;
    double u1 = 1.0 - rng.next_double();
    double u2 = 1.0 - rng.next_double();
    if (u1 < 1e-15) u1 = 1e-15;
    double z = std::sqrt(-2.0 * std::log(u1)) * std::sin(kTwoPi * u2);
    double val = static_cast<double>(mean) + static_cast<double>(std_dev) * z;
    // C# Math.Round uses round-half-to-even (nearbyint under default FE_TONEAREST)
    int32_t rounded = static_cast<int32_t>(std::nearbyint(val));
    return std::clamp(rounded, min_val, max_val);
}

// Exact ListExtensions.StableShuffle(list, rng):
// Caller provides already-sorted canonical order, then UnstableShuffle spawns child Rng(rng.next_ulong()).
template <typename T>
inline void rng_stable_shuffle(Rng& rng, T* data, int32_t count) noexcept {
    rng.unstable_shuffle(data, count);
}

// Compact POD 2D StandardActMap state (~1.8 KB, zero heap allocations, trivially copyable!)
struct ActMapState {
    uint8_t  biome = BIOME_OVERGROWTH;
    uint8_t  num_rooms = 15;       // BaseNumberOfRooms (15, 15, 14, 13)
    uint8_t  map_length = 16;      // num_rooms + 1 (Grid rows 0..map_length-1; Boss is row map_length)
    uint8_t  has_second_boss = 0;  // A10 DoubleBoss on Act 3 -> row map_length + 1
    int8_t   cur_row = 0;          // Current player row (0 = Starting Ancient)
    int8_t   cur_col = 3;          // Current player col (3 = center)
    uint8_t  num_elites_target = 5;
    uint8_t  num_shops_target = 3;
    uint8_t  num_rests_target = 6;
    uint8_t  num_unknowns_target = 12;

    // Grid presence & node metadata: [row][col], row in [0..MAX_MAP_ROWS-1], col in [0..6]
    uint8_t  exists[MAX_MAP_ROWS][MAP_WIDTH] = {};
    uint8_t  point_type[MAX_MAP_ROWS][MAP_WIDTH] = {};
    uint8_t  can_modify[MAX_MAP_ROWS][MAP_WIDTH] = {};
    uint8_t  child_mask[MAX_MAP_ROWS][MAP_WIDTH] = {};  // Bit c set => edge to (row+1, c)
    uint8_t  parent_mask[MAX_MAP_ROWS][MAP_WIDTH] = {}; // Bit c set => edge from (row-1, c)

    // Precomputed backward DP lookahead features (strictly public map info!)
    uint8_t  max_elites_ahead[MAX_MAP_ROWS][MAP_WIDTH] = {};
    uint8_t  max_rests_ahead[MAX_MAP_ROWS][MAP_WIDTH] = {};
    uint8_t  max_shops_ahead[MAX_MAP_ROWS][MAP_WIDTH] = {};
    uint8_t  max_unknowns_ahead[MAX_MAP_ROWS][MAP_WIDTH] = {};
    uint8_t  dist_to_rest[MAX_MAP_ROWS][MAP_WIDTH] = {};
    uint8_t  dist_to_shop[MAX_MAP_ROWS][MAP_WIDTH] = {};
    uint8_t  dist_to_elite[MAX_MAP_ROWS][MAP_WIDTH] = {};
    uint8_t  min_elites_ahead[MAX_MAP_ROWS][MAP_WIDTH] = {};
    uint8_t  min_combats_ahead[MAX_MAP_ROWS][MAP_WIDTH] = {};

    inline int boss_row() const noexcept { return static_cast<int>(map_length); }
    inline int second_boss_row() const noexcept { return static_cast<int>(map_length) + 1; }
    inline int final_row() const noexcept { return has_second_boss ? second_boss_row() : boss_row(); }

    inline void add_edge(int r, int c, int nc) noexcept {
        child_mask[r][c] |= static_cast<uint8_t>(1u << nc);
        parent_mask[r + 1][nc] |= static_cast<uint8_t>(1u << c);
    }

    inline void remove_edge(int r, int c, int nc) noexcept {
        child_mask[r][c] &= static_cast<uint8_t>(~(1u << nc));
        parent_mask[r + 1][nc] &= static_cast<uint8_t>(~(1u << c));
    }

    inline uint8_t get_next_col_mask(bool allow_winged_boots_jump = false) const noexcept {
        if (cur_row >= final_row()) return 0;
        const int next_r = cur_row + 1;
        if (next_r >= boss_row()) {
            return static_cast<uint8_t>(1u << (MAP_WIDTH / 2)); // Boss / SecondBoss at col 3
        }
        uint8_t mask = child_mask[cur_row][cur_col];
        if (allow_winged_boots_jump && cur_row >= 1) {
            uint8_t all_next = 0;
            for (int c = 0; c < MAP_WIDTH; ++c) {
                if (exists[next_r][c]) all_next |= static_cast<uint8_t>(1u << c);
            }
            mask |= all_next;
        }
        return mask;
    }

    static inline bool has_crossover(const ActMapState& m, int r, int c, int target_col) noexcept {
        int delta = target_col - c;
        if (delta == 0 || delta == MAP_WIDTH) return false;
        if (!m.exists[r][target_col]) return false;
        uint8_t cm = m.child_mask[r][target_col];
        while (cm) {
            int child_c = __builtin_ctz(cm);
            cm &= static_cast<uint8_t>(cm - 1);
            if ((child_c - target_col) == -delta) return true;
        }
        return false;
    }

    inline bool is_valid_point_type(uint8_t pt, int r, int c) const noexcept {
        // 1. Lower row restriction (sts2.dll: RestSite >= 5, Elite >= 6)
        if (pt == MPT_REST_SITE && r < 5) return false;
        if (pt == MPT_ELITE && r < 6) return false;

        // 2. Upper row restriction (sts2.dll: RestSite forbidden for row >= map_length - 3)
        if (pt == MPT_REST_SITE && r >= static_cast<int>(map_length) - 3) return false;

        // 3 & 4. Parent & Child restrictions: Elite, RestSite, Treasure, Shop
        const bool pc_restrict = (pt == MPT_ELITE || pt == MPT_REST_SITE || pt == MPT_TREASURE || pt == MPT_SHOP);
        if (pc_restrict) {
            uint8_t pm = parent_mask[r][c];
            while (pm) {
                int pc = __builtin_ctz(pm);
                pm &= static_cast<uint8_t>(pm - 1);
                if (point_type[r - 1][pc] == pt) return false;
            }
            uint8_t cm = child_mask[r][c];
            while (cm) {
                int cc = __builtin_ctz(cm);
                cm &= static_cast<uint8_t>(cm - 1);
                if (point_type[r + 1][cc] == pt) return false;
            }
        }

        // 5. Sibling restriction: RestSite, Monster, Unknown, Elite, Shop
        const bool sib_restrict = (pt == MPT_REST_SITE || pt == MPT_MONSTER ||
                                   pt == MPT_UNKNOWN || pt == MPT_ELITE || pt == MPT_SHOP);
        if (sib_restrict) {
            uint8_t pm = parent_mask[r][c];
            while (pm) {
                int pc = __builtin_ctz(pm);
                pm &= static_cast<uint8_t>(pm - 1);
                uint8_t sibs = static_cast<uint8_t>(child_mask[r - 1][pc] & ~(1u << c));
                while (sibs) {
                    int sc = __builtin_ctz(sibs);
                    sibs &= static_cast<uint8_t>(sibs - 1);
                    if (point_type[r][sc] == pt) return false;
                }
            }
        }
        return true;
    }

    inline void compute_lookahead() noexcept {
        std::memset(max_elites_ahead, 0, sizeof(max_elites_ahead));
        std::memset(max_rests_ahead, 0, sizeof(max_rests_ahead));
        std::memset(max_shops_ahead, 0, sizeof(max_shops_ahead));
        std::memset(max_unknowns_ahead, 0, sizeof(max_unknowns_ahead));
        std::memset(dist_to_rest, 20, sizeof(dist_to_rest));
        std::memset(dist_to_shop, 20, sizeof(dist_to_shop));
        std::memset(dist_to_elite, 20, sizeof(dist_to_elite));
        std::memset(min_elites_ahead, 0, sizeof(min_elites_ahead));
        std::memset(min_combats_ahead, 0, sizeof(min_combats_ahead));

        for (int r = static_cast<int>(map_length) - 1; r >= 0; --r) {
            for (int c = 0; c < MAP_WIDTH; ++c) {
                if (!exists[r][c]) continue;
                uint8_t me = 0, mr = 0, ms = 0, mu = 0;
                uint8_t dr = 20, ds = 20, de = 20;
                uint8_t mine = 255, minc = 255;
                uint8_t cm = child_mask[r][c];
                while (cm) {
                    int nc = __builtin_ctz(cm);
                    cm &= static_cast<uint8_t>(cm - 1);
                    if (r + 1 < static_cast<int>(map_length)) {
                        me = std::max(me, max_elites_ahead[r + 1][nc]);
                        mr = std::max(mr, max_rests_ahead[r + 1][nc]);
                        ms = std::max(ms, max_shops_ahead[r + 1][nc]);
                        mu = std::max(mu, max_unknowns_ahead[r + 1][nc]);
                        dr = std::min<uint8_t>(dr, static_cast<uint8_t>(std::min<int>(20, dist_to_rest[r + 1][nc] + 1)));
                        ds = std::min<uint8_t>(ds, static_cast<uint8_t>(std::min<int>(20, dist_to_shop[r + 1][nc] + 1)));
                        de = std::min<uint8_t>(de, static_cast<uint8_t>(std::min<int>(20, dist_to_elite[r + 1][nc] + 1)));
                        mine = std::min(mine, min_elites_ahead[r + 1][nc]);
                        minc = std::min(minc, min_combats_ahead[r + 1][nc]);
                    }
                }
                if (mine == 255) mine = 0;
                if (minc == 255) minc = 0;
                const uint8_t pt = point_type[r][c];
                max_elites_ahead[r][c]   = static_cast<uint8_t>(me + (pt == MPT_ELITE ? 1 : 0));
                max_rests_ahead[r][c]    = static_cast<uint8_t>(mr + (pt == MPT_REST_SITE ? 1 : 0));
                max_shops_ahead[r][c]    = static_cast<uint8_t>(ms + (pt == MPT_SHOP ? 1 : 0));
                max_unknowns_ahead[r][c] = static_cast<uint8_t>(mu + (pt == MPT_UNKNOWN ? 1 : 0));
                dist_to_rest[r][c]       = (pt == MPT_REST_SITE) ? 0 : dr;
                dist_to_shop[r][c]       = (pt == MPT_SHOP) ? 0 : ds;
                dist_to_elite[r][c]      = (pt == MPT_ELITE) ? 0 : de;
                min_elites_ahead[r][c]   = static_cast<uint8_t>(mine + (pt == MPT_ELITE ? 1 : 0));
                min_combats_ahead[r][c]  = static_cast<uint8_t>(minc + (pt == MPT_MONSTER ? 1 : 0));
            }
        }
    }
};

static_assert(std::is_trivially_copyable_v<ActMapState>, "ActMapState must be trivially copyable POD");

namespace detail {

// Collect all existing grid points (rows 1..map_length-1) in canonical (col, row) order
struct GridCoord {
    uint8_t col;
    uint8_t row;
};

inline int collect_grid_points(const ActMapState& m, GridCoord* out, uint8_t filter_type, bool require_mod) noexcept {
    int n = 0;
    for (int c = 0; c < MAP_WIDTH; ++c) {
        for (int r = 1; r < static_cast<int>(m.map_length); ++r) {
            if (!m.exists[r][c]) continue;
            if (filter_type != 255 && m.point_type[r][c] != filter_type) continue;
            if (require_mod && !m.can_modify[r][c]) continue;
            out[n++] = {static_cast<uint8_t>(c), static_cast<uint8_t>(r)};
        }
    }
    return n;
}

// Exact O(microsecond) Dual-Path Lockstep DFS for MapPathPruning::PruneDuplicateSegments.
// Finds ALL arbitrary-length internal-node-disjoint duplicate segments (start -> ... -> end)
// sharing identical room-type sequences, with ZERO heap allocation and ZERO large hash tables!
struct PruneSeg {
    uint8_t len;
    uint8_t rows[MAX_MAP_ROWS];
    uint8_t cols[MAX_MAP_ROWS];
};

inline void prune_remove_point(ActMapState& m, int r, int c) noexcept {
    uint8_t cm = m.child_mask[r][c];
    while (cm) {
        int cc = __builtin_ctz(cm);
        cm &= static_cast<uint8_t>(cm - 1);
        m.remove_edge(r, c, cc);
    }
    uint8_t pm = m.parent_mask[r][c];
    while (pm) {
        int pc = __builtin_ctz(pm);
        pm &= static_cast<uint8_t>(pm - 1);
        m.remove_edge(r - 1, pc, c);
    }
    m.exists[r][c] = 0;
    m.point_type[r][c] = MPT_UNASSIGNED;
    m.can_modify[r][c] = 0;
}

inline bool prune_segment(ActMapState& m, const PruneSeg& seg) noexcept {
    bool result = false;
    const int end_r = seg.rows[seg.len - 1];
    const int end_c = seg.cols[seg.len - 1];

    for (int i = 0; i < seg.len - 1; ++i) {
        const int r = seg.rows[i];
        const int c = seg.cols[i];
        const uint8_t pt = m.point_type[r][c];
        if (!m.exists[r][c] && pt != MPT_ANCIENT && pt != MPT_BOSS) return true;
        if (r == 0 || pt == MPT_ANCIENT || pt == MPT_BOSS) continue;

        if (__builtin_popcount(m.child_mask[r][c]) > 1 || __builtin_popcount(m.parent_mask[r][c]) > 1) continue;

        bool parent_single_child = false;
        uint8_t pm = m.parent_mask[r][c];
        while (pm) {
            int pc = __builtin_ctz(pm);
            pm &= static_cast<uint8_t>(pm - 1);
            if (__builtin_popcount(m.child_mask[r - 1][pc]) == 1 && m.exists[r - 1][pc]) {
                parent_single_child = true;
                break;
            }
        }
        if (parent_single_child) continue;

        bool tail_branch_single_parent = false;
        for (int k = i; k < seg.len; ++k) {
            int nr = seg.rows[k], nc = seg.cols[k];
            if (__builtin_popcount(m.child_mask[nr][nc]) > 1 && __builtin_popcount(m.parent_mask[nr][nc]) == 1) {
                tail_branch_single_parent = true;
                break;
            }
        }
        if (tail_branch_single_parent) continue;

        if (__builtin_popcount(m.parent_mask[end_r][end_c]) == 1) return false;

        bool stranded_outside = false;
        uint8_t cm = m.child_mask[r][c];
        while (cm) {
            int cc = __builtin_ctz(cm);
            cm &= static_cast<uint8_t>(cm - 1);
            if (__builtin_popcount(m.parent_mask[r + 1][cc]) == 1) {
                bool in_seg = false;
                for (int k = 0; k < seg.len; ++k) {
                    if (seg.rows[k] == r + 1 && seg.cols[k] == cc) { in_seg = true; break; }
                }
                if (!in_seg) { stranded_outside = true; break; }
            }
        }
        if (!stranded_outside) {
            prune_remove_point(m, r, c);
            result = true;
        }
    }
    return result;
}

inline bool break_parent_child_in_segment(ActMapState& m, const PruneSeg& seg) noexcept {
    bool result = false;
    for (int i = 0; i < seg.len - 1; ++i) {
        int r = seg.rows[i], c = seg.cols[i];
        if (__builtin_popcount(m.child_mask[r][c]) < 2) continue;
        int nr = seg.rows[i + 1], nc = seg.cols[i + 1];
        if ((m.child_mask[r][c] & (1u << nc)) && __builtin_popcount(m.parent_mask[nr][nc]) != 1) {
            m.remove_edge(r, c, nc);
            result = true;
        }
    }
    return result;
}

// Return codes for dual_path_try_prune:
//   0 = no common child reached anywhere in subtree (permanently dead for this graph snapshot)
//   1 = reached a common child, but unable to prune on this prefix
//   2 = successfully pruned an edge/node
inline int dual_path_try_prune(
    ActMapState& m, Rng& rng,
    int cur_r, int c1, int c2, int depth,
    uint8_t* r_buf, uint8_t* c1_buf, uint8_t* c2_buf,
    uint8_t dead_pair[MAX_MAP_ROWS][MAP_WIDTH]) noexcept
{
    if (cur_r >= static_cast<int>(m.map_length)) return 0;
    if (dead_pair[cur_r][c1] & (1u << c2)) return 0;

    r_buf[depth] = static_cast<uint8_t>(cur_r);
    c1_buf[depth] = static_cast<uint8_t>(c1);
    c2_buf[depth] = static_cast<uint8_t>(c2);

    const uint8_t m1 = m.child_mask[cur_r][c1];
    const uint8_t m2 = m.child_mask[cur_r][c2];
    const int nr = cur_r + 1;
    bool saw_common = false;

    uint8_t common = static_cast<uint8_t>(m1 & m2);
    while (common) {
        saw_common = true;
        int ec = __builtin_ctz(common);
        common &= static_cast<uint8_t>(common - 1);
        PruneSeg segs[2];
        segs[0].len = segs[1].len = static_cast<uint8_t>(depth + 2);
        for (int i = 0; i <= depth; ++i) {
            segs[0].rows[i] = segs[1].rows[i] = r_buf[i];
            segs[0].cols[i] = c1_buf[i];
            segs[1].cols[i] = c2_buf[i];
        }
        segs[0].rows[depth + 1] = segs[1].rows[depth + 1] = static_cast<uint8_t>(nr);
        segs[0].cols[depth + 1] = segs[1].cols[depth + 1] = static_cast<uint8_t>(ec);

        int first = rng.next_int(2);
        if (prune_segment(m, segs[first])) return 2;
        if (break_parent_child_in_segment(m, segs[first])) return 2;
        if (break_parent_child_in_segment(m, segs[1 - first])) return 2;
    }

    if (nr < static_cast<int>(m.map_length)) {
        uint8_t a = m1;
        while (a) {
            int nc1 = __builtin_ctz(a);
            a &= static_cast<uint8_t>(a - 1);
            const uint8_t t1 = m.point_type[nr][nc1];
            uint8_t b = m2;
            while (b) {
                int nc2 = __builtin_ctz(b);
                b &= static_cast<uint8_t>(b - 1);
                if (nc1 == nc2) continue;
                if (m.point_type[nr][nc2] != t1) continue;
                int rc = dual_path_try_prune(m, rng, nr, nc1, nc2, depth + 1, r_buf, c1_buf, c2_buf, dead_pair);
                if (rc == 2) return 2;
                if (rc == 1) saw_common = true;
            }
        }
    }
    if (!saw_common) {
        dead_pair[cur_r][c1] |= static_cast<uint8_t>(1u << c2);
        dead_pair[cur_r][c2] |= static_cast<uint8_t>(1u << c1);
        return 0;
    }
    return 1;
}

inline void prune_duplicate_segments(ActMapState& m, Rng& rng) noexcept {
    uint8_t r_buf[MAX_MAP_ROWS];
    uint8_t c1_buf[MAX_MAP_ROWS];
    uint8_t c2_buf[MAX_MAP_ROWS];
    uint8_t dead_pair[MAX_MAP_ROWS][MAP_WIDTH];
    const int mlen = static_cast<int>(m.map_length);

    for (int iter = 0; iter < 50; ++iter) {
        bool pruned_any = false;
        std::memset(dead_pair, 0, sizeof(dead_pair));
        for (int sr = 0; sr < mlen - 1 && !pruned_any; ++sr) {
            const int c_start = (sr == 0) ? (MAP_WIDTH / 2) : 0;
            const int c_end   = (sr == 0) ? (MAP_WIDTH / 2 + 1) : MAP_WIDTH;
            for (int sc = c_start; sc < c_end && !pruned_any; ++sc) {
                if (!m.exists[sr][sc]) continue;
                uint8_t cm = m.child_mask[sr][sc];
                if (__builtin_popcount(cm) < 2) continue;

                int cols[MAP_WIDTH];
                int nc = 0;
                while (cm) {
                    cols[nc++] = __builtin_ctz(cm);
                    cm &= static_cast<uint8_t>(cm - 1);
                }
                r_buf[0] = static_cast<uint8_t>(sr);
                c1_buf[0] = c2_buf[0] = static_cast<uint8_t>(sc);

                for (int i = 0; i < nc && !pruned_any; ++i) {
                    int ca = cols[i];
                    uint8_t ta = m.point_type[sr + 1][ca];
                    for (int j = i + 1; j < nc && !pruned_any; ++j) {
                        int cb = cols[j];
                        if (m.point_type[sr + 1][cb] != ta) continue;
                        if (dual_path_try_prune(m, rng, sr + 1, ca, cb, 1, r_buf, c1_buf, c2_buf, dead_pair) == 2) {
                            pruned_any = true;
                        }
                    }
                }
            }
        }
        if (!pruned_any) break;
    }
}

inline bool repair_point_type(ActMapState& m, uint8_t pt, int target, Rng& rng) noexcept {
    int current = 0;
    for (int r = 1; r < static_cast<int>(m.map_length); ++r) {
        for (int c = 0; c < MAP_WIDTH; ++c) {
            if (m.exists[r][c] && m.can_modify[r][c] && m.point_type[r][c] == pt) current++;
        }
    }
    int deficit = target - current;
    if (deficit <= 0) return false;

    GridCoord cands[MAX_MAP_ROWS * MAP_WIDTH];
    int n_cands = collect_grid_points(m, cands, MPT_MONSTER, true);
    rng_stable_shuffle(rng, cands, n_cands);

    if (pt != MPT_UNKNOWN) {
        GridCoord unk_cands[MAX_MAP_ROWS * MAP_WIDTH];
        int n_unk = collect_grid_points(m, unk_cands, MPT_UNKNOWN, true);
        rng_stable_shuffle(rng, unk_cands, n_unk);
        for (int i = 0; i < n_unk; ++i) cands[n_cands++] = unk_cands[i];
    }

    bool repaired = false;
    for (int i = 0; i < n_cands && deficit > 0; ++i) {
        int r = cands[i].row, c = cands[i].col;
        if (m.is_valid_point_type(pt, r, c)) {
            m.point_type[r][c] = pt;
            deficit--;
            repaired = true;
        }
    }
    return repaired;
}

inline void remap_col_in_row(ActMapState& m, int r, int old_c, int new_c) noexcept {
    if (old_c == new_c) return;
    // Update parent -> (r, old_c) edges
    uint8_t pm = m.parent_mask[r][old_c];
    while (pm) {
        int pc = __builtin_ctz(pm);
        pm &= static_cast<uint8_t>(pm - 1);
        m.child_mask[r - 1][pc] &= static_cast<uint8_t>(~(1u << old_c));
        m.child_mask[r - 1][pc] |= static_cast<uint8_t>(1u << new_c);
    }
    // Update (r, old_c) -> child edges
    uint8_t cm = m.child_mask[r][old_c];
    while (cm) {
        int cc = __builtin_ctz(cm);
        cm &= static_cast<uint8_t>(cm - 1);
        m.parent_mask[r + 1][cc] &= static_cast<uint8_t>(~(1u << old_c));
        m.parent_mask[r + 1][cc] |= static_cast<uint8_t>(1u << new_c);
    }
    m.exists[r][new_c] = m.exists[r][old_c];
    m.point_type[r][new_c] = m.point_type[r][old_c];
    m.can_modify[r][new_c] = m.can_modify[r][old_c];
    m.child_mask[r][new_c] = m.child_mask[r][old_c];
    m.parent_mask[r][new_c] = m.parent_mask[r][old_c];

    m.exists[r][old_c] = 0;
    m.point_type[r][old_c] = MPT_UNASSIGNED;
    m.can_modify[r][old_c] = 0;
    m.child_mask[r][old_c] = 0;
    m.parent_mask[r][old_c] = 0;
}

// Exact MapPostProcessing::CenterGrid + SpreadAdjacentMapPoints + StraightenPaths
inline void post_process_map(ActMapState& m) noexcept {
    const int rows = static_cast<int>(m.map_length);

    auto col_empty = [&](int col) -> bool {
        for (int r = 1; r < rows; ++r) {
            if (m.exists[r][col]) return false;
        }
        return true;
    };

    // 1. CenterGrid
    bool left_empty = col_empty(0) && col_empty(1);
    bool right_empty = col_empty(MAP_WIDTH - 1) && col_empty(MAP_WIDTH - 2);
    int shift = 0;
    if (left_empty && !right_empty) shift = -1;
    else if (!left_empty && right_empty) shift = 1;

    if (shift != 0) {
        for (int r = 1; r < rows; ++r) {
            if (shift > 0) {
                for (int c = MAP_WIDTH - 2; c >= 0; --c) {
                    if (m.exists[r][c]) remap_col_in_row(m, r, c, c + 1);
                }
            } else {
                for (int c = 1; c < MAP_WIDTH; ++c) {
                    if (m.exists[r][c]) remap_col_in_row(m, r, c, c - 1);
                }
            }
        }
    }

    // 2. SpreadAdjacentMapPoints (exact sts2.dll snapshot rowPoints order + full parent/child constraints!)
    for (int r = 1; r < rows; ++r) {
        int row_cols[MAP_WIDTH];
        int nr = 0;
        for (int c = 0; c < MAP_WIDTH; ++c) {
            if (m.exists[r][c]) row_cols[nr++] = c;
        }
        if (nr <= 1) continue;
        for (int pass = 0; pass < 16; ++pass) {
            bool changed = false;
            for (int idx = 0; idx < nr; ++idx) {
                int c = row_cols[idx];
                int min_c = 0, max_c = MAP_WIDTH - 1;
                uint8_t pm = m.parent_mask[r][c];
                while (pm) {
                    int pc = __builtin_ctz(pm);
                    pm &= static_cast<uint8_t>(pm - 1);
                    min_c = std::max(min_c, pc - 1);
                    max_c = std::min(max_c, pc + 1);
                }
                uint8_t cm = m.child_mask[r][c];
                while (cm) {
                    int cc = __builtin_ctz(cm);
                    cm &= static_cast<uint8_t>(cm - 1);
                    min_c = std::max(min_c, cc - 1);
                    max_c = std::min(max_c, cc + 1);
                }
                auto compute_gap = [&](int cand) -> int {
                    int best = 99;
                    for (int oi = 0; oi < nr; ++oi) {
                        if (oi != idx) best = std::min(best, std::abs(cand - row_cols[oi]));
                    }
                    return best;
                };
                int best_col = c;
                int best_gap = compute_gap(c);
                for (int cand = min_c; cand <= max_c; ++cand) {
                    if (cand == c || m.exists[r][cand]) continue;
                    int gap = compute_gap(cand);
                    if (gap > best_gap) {
                        best_gap = gap;
                        best_col = cand;
                    }
                }
                if (best_col != c) {
                    remap_col_in_row(m, r, c, best_col);
                    row_cols[idx] = best_col;
                    changed = true;
                }
            }
            if (!changed) break;
        }
    }

    // 3. StraightenPaths (exact sts2.dll: all grid rows 1..rows-1)
    for (int r = 1; r < rows; ++r) {
        for (int c = 0; c < MAP_WIDTH; ++c) {
            if (!m.exists[r][c]) continue;
            if (__builtin_popcount(m.parent_mask[r][c]) != 1 || __builtin_popcount(m.child_mask[r][c]) != 1) continue;
            int pc = __builtin_ctz(m.parent_mask[r][c]);
            int cc = __builtin_ctz(m.child_mask[r][c]);
            if (c < pc && c < cc && c < MAP_WIDTH - 1 && !m.exists[r][c + 1]) {
                remap_col_in_row(m, r, c, c + 1);
            } else if (c > pc && c > cc && c > 0 && !m.exists[r][c - 1]) {
                remap_col_in_row(m, r, c, c - 1);
            }
        }
    }
}

} // namespace detail

// Generate a complete, authentic STS2 v0.115.0 2D StandardActMap for the given biome, ascension & player mode!
// Exact ActModel::GetNumberOfRooms(bool isMultiplayer): subtracts 1 room per Act in Multiplayer (14/14/13/12 vs 15/15/14/13).
inline void generate_standard_act_map(
    ActMapState& m,
    ActBiome biome,
    uint8_t ascension,
    Rng& map_rng,
    bool is_multiplayer = false) noexcept
{
    std::memset(&m, 0, sizeof(ActMapState));
    const ActMapSpec& spec = kActMapSpecs[static_cast<int>(biome)];
    m.biome = static_cast<uint8_t>(biome);
    const uint8_t rooms = static_cast<uint8_t>(std::max<int>(1, static_cast<int>(spec.base_rooms) - (is_multiplayer ? 1 : 0)));
    m.num_rooms = rooms;
    m.map_length = static_cast<uint8_t>(rooms + 1);
    m.has_second_boss = (biome == BIOME_GLORY && ascension >= 10) ? 1 : 0;
    m.cur_row = 0;
    m.cur_col = MAP_WIDTH / 2;

    // Exact ActModel::GetMapPointTypes & MapPointTypeCounts (verified against sts2.dll!)
    int rest_count = spec.rest_is_gauss
        ? rng_next_gaussian_int(map_rng, spec.rest_mean, 1, spec.rest_min, spec.rest_max)
        : map_rng.next_int(spec.rest_min, spec.rest_max + 1);
    int unk_count = rng_next_gaussian_int(map_rng, 12, 1, 10, 14) + spec.unknown_offset;
    // SwarmingElites (A1+): Round(5.0f * 1.6f) = 8; A0: 5
    int elite_count = (ascension >= 1) ? 8 : 5;
    int shop_count = 3;

    m.num_rests_target = static_cast<uint8_t>(rest_count);
    m.num_unknowns_target = static_cast<uint8_t>(unk_count);
    m.num_elites_target = static_cast<uint8_t>(elite_count);
    m.num_shops_target = static_cast<uint8_t>(shop_count);

    // Starting Ancient node (row 0, col 3) & Boss node (row map_length, col 3)
    const int center = MAP_WIDTH / 2;
    m.exists[0][center] = 1;
    m.point_type[0][center] = MPT_ANCIENT;
    m.can_modify[0][center] = 0;

    const int b_row = m.boss_row();
    m.exists[b_row][center] = 1;
    m.point_type[b_row][center] = MPT_BOSS;
    m.can_modify[b_row][center] = 0;

    if (m.has_second_boss) {
        const int sb_row = m.second_boss_row();
        m.exists[sb_row][center] = 1;
        m.point_type[sb_row][center] = MPT_BOSS;
        m.can_modify[sb_row][center] = 0;
        m.add_edge(b_row, center, center);
    }

    // 1. StandardActMap::GenerateMap (7 iterations of random walks from row 1 to map_length-1)
    uint8_t start_cols_mask = 0;
    for (int iter = 0; iter < 7; ++iter) {
        int col = map_rng.next_int(0, MAP_WIDTH);
        if (iter == 1) {
            while (start_cols_mask & (1u << col)) {
                col = map_rng.next_int(0, MAP_WIDTH);
            }
        }
        start_cols_mask |= static_cast<uint8_t>(1u << col);
        m.exists[1][col] = 1;
        m.can_modify[1][col] = 1;

        int cur_r = 1;
        int cur_c = col;
        while (cur_r < static_cast<int>(m.map_length) - 1) {
            int left = std::max(0, cur_c - 1);
            int right = std::min(MAP_WIDTH - 1, cur_c + 1);
            int8_t offsets[3] = {-1, 0, 1};
            rng_stable_shuffle(map_rng, offsets, 3);
            int next_c = cur_c;
            for (int k = 0; k < 3; ++k) {
                int cand = (offsets[k] == -1) ? left : ((offsets[k] == 1) ? right : cur_c);
                if (!ActMapState::has_crossover(m, cur_r, cur_c, cand)) {
                    next_c = cand;
                    break;
                }
            }
            m.exists[cur_r + 1][next_c] = 1;
            m.can_modify[cur_r + 1][next_c] = 1;
            m.add_edge(cur_r, cur_c, next_c);
            cur_r++;
            cur_c = next_c;
        }
    }

    // Connect row 1 to StartingMapPoint and last row (map_length-1) to BossMapPoint
    for (int c = 0; c < MAP_WIDTH; ++c) {
        if (m.exists[1][c]) m.add_edge(0, center, c);
        if (m.exists[m.map_length - 1][c]) m.add_edge(m.map_length - 1, c, center);
    }

    // 2. StandardActMap::AssignPointTypes
    // Fixed rows: row map_length-1 -> RestSite, row map_length-7 -> Treasure, row 1 -> Monster
    for (int c = 0; c < MAP_WIDTH; ++c) {
        if (m.exists[m.map_length - 1][c]) {
            m.point_type[m.map_length - 1][c] = MPT_REST_SITE;
            m.can_modify[m.map_length - 1][c] = 0;
        }
        if (m.map_length >= 7 && m.exists[m.map_length - 7][c]) {
            m.point_type[m.map_length - 7][c] = MPT_TREASURE;
            m.can_modify[m.map_length - 7][c] = 0;
        }
        if (m.exists[1][c]) {
            m.point_type[1][c] = MPT_MONSTER;
            m.can_modify[1][c] = 0;
        }
    }

    // Enqueue exact target counts: Rest -> Shop -> Elite -> Unknown
    uint8_t queue[64];
    int q_len = 0;
    for (int i = 0; i < rest_count && q_len < 64; ++i) queue[q_len++] = MPT_REST_SITE;
    for (int i = 0; i < shop_count && q_len < 64; ++i) queue[q_len++] = MPT_SHOP;
    for (int i = 0; i < elite_count && q_len < 64; ++i) queue[q_len++] = MPT_ELITE;
    for (int i = 0; i < unk_count && q_len < 64; ++i) queue[q_len++] = MPT_UNKNOWN;

    // 3 rounds of AssignRemainingTypesToRandomPoints
    detail::GridCoord unassigned[MAX_MAP_ROWS * MAP_WIDTH];
    for (int round = 0; round < 3 && q_len > 0; ++round) {
        int n_un = detail::collect_grid_points(m, unassigned, MPT_UNASSIGNED, false);
        rng_stable_shuffle(map_rng, unassigned, n_un);
        for (int u = 0; u < n_un && q_len > 0; ++u) {
            int r = unassigned[u].row, c = unassigned[u].col;
            int found_idx = -1;
            for (int qi = 0; qi < q_len; ++qi) {
                if (m.is_valid_point_type(queue[qi], r, c)) {
                    found_idx = qi;
                    break;
                }
            }
            if (found_idx >= 0) {
                m.point_type[r][c] = queue[found_idx];
                // Preserve exact FIFO queue order for remaining elements
                for (int qi = found_idx + 1; qi < q_len; ++qi) queue[qi - 1] = queue[qi];
                q_len--;
            }
        }
    }

    // Fallback: remaining unassigned -> Monster
    for (int r = 1; r < static_cast<int>(m.map_length); ++r) {
        for (int c = 0; c < MAP_WIDTH; ++c) {
            if (m.exists[r][c] && m.point_type[r][c] == MPT_UNASSIGNED) {
                m.point_type[r][c] = MPT_MONSTER;
            }
        }
    }

    // 3. MapPathPruning::PruneAndRepair (3 rounds)
    for (int p_round = 0; p_round < 3; ++p_round) {
        detail::prune_duplicate_segments(m, map_rng);
        bool repaired = false;
        repaired |= detail::repair_point_type(m, MPT_SHOP, shop_count, map_rng);
        repaired |= detail::repair_point_type(m, MPT_ELITE, elite_count, map_rng);
        repaired |= detail::repair_point_type(m, MPT_REST_SITE, rest_count, map_rng);
        repaired |= detail::repair_point_type(m, MPT_UNKNOWN, unk_count, map_rng);
        if (!repaired) break;
    }

    // 4. MapPostProcessing (CenterGrid -> SpreadAdjacentMapPoints -> StraightenPaths)
    detail::post_process_map(m);

    // 5. Precompute 2D DAG lookahead features for Entity Transformer
    m.compute_lookahead();
}

// Exact MegaCrit.Sts2.Core.Map.GoldenPathActMap (GoldenCompass Ancient relic):
// Fixed 16-room (SP) / 15-room (MP: removes index 2 per GoldenPathActMap::.ctor) single-lane path down column 3.
inline void generate_golden_path_map(ActMapState& m, uint8_t biome, bool has_second_boss = false, bool is_multiplayer = false) noexcept {
    static constexpr uint8_t kGoldenTypes[16] = {
        MPT_MONSTER, MPT_UNKNOWN, MPT_MONSTER, MPT_REST_SITE,
        MPT_MONSTER, MPT_REST_SITE, MPT_UNKNOWN, MPT_TREASURE,
        MPT_UNKNOWN, MPT_TREASURE, MPT_UNKNOWN, MPT_SHOP,
        MPT_ELITE, MPT_REST_SITE, MPT_ELITE, MPT_REST_SITE,
    };
    const int n_rooms = is_multiplayer ? 15 : 16;
    std::memset(&m, 0, sizeof(ActMapState));
    m.biome = biome;
    m.num_rooms = static_cast<uint8_t>(n_rooms);
    m.map_length = static_cast<uint8_t>(n_rooms + 1); // SP: 17, MP: 16
    m.has_second_boss = has_second_boss ? 1 : 0;
    m.cur_row = 0;
    m.cur_col = MAP_WIDTH / 2;

    const int center = MAP_WIDTH / 2;
    m.exists[0][center] = 1;
    m.point_type[0][center] = MPT_ANCIENT;
    m.can_modify[0][center] = 0;

    int out_r = 1;
    for (int i = 0; i < 16; ++i) {
        if (is_multiplayer && i == 2) continue; // Exact GoldenPathActMap::.ctor: list.RemoveAt(2) when Players.Count > 1
        m.exists[out_r][center] = 1;
        m.point_type[out_r][center] = kGoldenTypes[i];
        m.can_modify[out_r][center] = 0;
        m.add_edge(out_r - 1, center, center);
        out_r++;
    }

    const int b_row = m.boss_row();
    m.exists[b_row][center] = 1;
    m.point_type[b_row][center] = MPT_BOSS;
    m.can_modify[b_row][center] = 0;
    m.add_edge(b_row - 1, center, center);

    if (m.has_second_boss) {
        const int sb_row = m.second_boss_row();
        m.exists[sb_row][center] = 1;
        m.point_type[sb_row][center] = MPT_BOSS;
        m.can_modify[sb_row][center] = 0;
        m.add_edge(b_row, center, center);
    }

    m.compute_lookahead();
}

} // namespace sts2
