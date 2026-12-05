// Branch-and-bound search proving that no seating beats a target score.
//
// Notation (see PROOF.md):
//   * Seats p = 0..47, row p/8, column p%8; seats (2k, 2k+1) form a table; the tablemate of p is p^1.
//   * All scores are integers in units of 1/SCALE (SCALE = 2^18), every weight rounded UP.
//   * "Base" pair weight: ceil(SCALE * (w_d/d^2 + [same table] * (w_t - 5*[friend]))), i.e. the score of a
//     pair with the +5 friend-table bonus removed; a seating's value is (sum of base weights) + 5*SCALE*F,
//     where F is its number of friend tables.
//   * A case restricts F to [minF, maxF] (A: 22..22, B: 21..21, C: 0..20). The search proves
//     value <= target for every seating of the case, printing any seating that exceeds it.
//
// At each node (some students placed) the search computes an upper bound on the best completion with a
// Lagrangian relaxation (section 6 of PROOF.md): the related pairs among unplaced students are split
// into forests, each forest is maximised exactly by dynamic programming over seats, and multipliers
// (prices) couple the forests and penalise relaxed constraints. The bound is valid for ANY multipliers;
// a subgradient method only makes it tighter.
#pragma once
#include "instance.h"
#include "blossom.h"
#include <immintrin.h>

typedef long long i64;
typedef int32_t i32;
typedef uint64_t u64;

constexpr i64 SCALE = 1LL << 18;
constexpr i32 NEG_INF = -(1 << 29);           // "impossible" (seat not allowed); sums stay far from overflow
constexpr int MAX_FORESTS = 3;
constexpr int MAX_PAIRS = 256;
constexpr u64 ALL_SEATS = (1ULL << N) - 1;
constexpr i64 RHO_LIMIT = 20 * SCALE;          // multiplier ranges (any value is valid; limits keep int32 safe)
constexpr i64 PI_LIMIT = 20 * SCALE;
constexpr i64 LAMBDA_LIMIT = 10 * SCALE;

inline i64 ceilScaled(long double v) {
    long double x = v * (long double)SCALE;
    i64 f = (i64)floorl(x);
    return x > (long double)f ? f + 1 : f;
}

// ------------------------------------------------------------------------------------------------
// Per-case settings
// ------------------------------------------------------------------------------------------------
struct CaseSettings {
    char name;
    int minF, maxF;              // friend-table range of the case
    bool tablemateFirst;         // branch on the empty tablemate seat of a placed student first (case A)
    bool freeSignRho;            // case A: every student with a friend has exactly one friend tablemate
    bool distanceOneCapacity;    // relax "friends at distance 1 <= free orthogonal neighbour seats"
    double polyakGamma;          // Polyak step-size factor
    int rhoStepScale;            // step scale of the tablemate multipliers rho
    int piStepScale;             // step scale of the distance-1 multipliers pi
};

inline CaseSettings caseSettings(char c) {
    switch (c) {
        case 'A': return {'A', 22, 22, true, true, true, 2.0, 8, 2};
        case 'B': return {'B', 21, 21, false, false, false, 1.5, 4, 2};
        case 'C': return {'C', 0, 20, false, false, true, 1.5, 4, 2};
    }
    throw std::runtime_error("case must be A, B or C");
}

constexpr i64 DEFAULT_TARGET = 81993405;      // floor(SCALE * 312.7800207804074...), the incumbent's score
constexpr int ITERATIONS = 60;                 // subgradient iterations per node (fewer if it prunes early)
constexpr int STEP_DECAY_PERCENT = 96;         // step-size cap shrinks by 4% per iteration

// ------------------------------------------------------------------------------------------------
// Tables derived from the instance and the case, shared by all threads
// ------------------------------------------------------------------------------------------------
struct Model {
    Instance inst;
    CaseSettings cfg;
    i64 target = DEFAULT_TARGET;

    // Pair types: one per distinct (distanceWeight, tableWeight); type 0 = unrelated.
    static constexpr int MAX_TYPES = 8;
    int pairType[N][N];
    int typeCount = 0;
    int friendType = -1;
    alignas(64) i32 baseWeight[MAX_TYPES][N][N];             // [type][p][q], NEG_INF on p == q
    i32 maxPairWeight[N][N];                                 // max over seats, for pairs left out of the forests
    // Copy of baseWeight used by the dynamic programs: for friend pairs the "close" entries
    // (tablemate, and all distance-1 seats if distanceOneCapacity) are NEG_INF and handled separately,
    // because their multiplier corrections depend on the two students.
    alignas(64) i32 dpWeight[MAX_TYPES][N][N];
    i32 closeFriendWeight;                                   // base weight of friends at distance 1 (= 4*SCALE)

    bool hasFriend[N];
    std::vector<int> friendsOf[N];
    std::vector<std::pair<int, int>> relatedPairs;          // sorted: friends, enemies, then mixed (by |w_d|)
    int studentOrder[N];                                     // branching order: hubs first
    int seatOrder[N];                                        // snake order over the rows
    int veronica, ward;

    // Geometry for the distance-1 terms
    std::vector<int> orthNeighbors[N];                       // seats at distance 1
    struct CloseSeat { int seat; bool isTablemate; };
    std::vector<CloseSeat> closeSeats[N];                   // tablemate (+ other distance-1 seats if relaxed)
    i32 noOtherSideNeighbor[N];                              // NEG_INF if the non-tablemate side seat is off the row

    static int tablemate(int p) { return p ^ 1; }

    void build(const std::string& instanceFile, char caseName) {
        inst.load(instanceFile);
        cfg = caseSettings(caseName);
        buildWeights();
        buildOrders();
        buildGeometry();
    }

private:
    void buildWeights() {
        std::map<std::pair<int, int>, int> typeOf;
        typeOf[{0, 0}] = 0;
        typeCount = 1;
        for (int p = 0; p < N; p++)
            for (int q = 0; q < N; q++) baseWeight[0][p][q] = p == q ? NEG_INF : 0;
        for (int a = 0; a < N; a++)
            for (int b = 0; b < N; b++) {
                pairType[a][b] = 0;
                if (a == b || !inst.related(a, b)) continue;
                std::pair<int, int> key = {inst.distanceWeight[a][b], inst.tableWeight[a][b]};
                auto it = typeOf.find(key);
                if (it != typeOf.end()) { pairType[a][b] = it->second; continue; }
                int t = typeCount++;
                if (t >= MAX_TYPES) throw std::runtime_error("too many pair types");
                typeOf[key] = t;
                pairType[a][b] = t;
                i32 (*w)[N] = baseWeight[t];
                for (int p = 0; p < N; p++)
                    for (int q = 0; q < N; q++) {
                        if (p == q) { w[p][q] = NEG_INF; continue; }
                        long double table = inst.sameTable[p][q] ? (long double)key.second - (key.second > 0 ? 5.0L : 0.0L) : 0.0L;
                        w[p][q] = (i32)ceilScaled((long double)key.first / inst.dist2[p][q] + table);
                    }
            }
        for (auto& [key, t] : typeOf)
            if (key.second > 0) friendType = t;
        for (int a = 0; a < N; a++)
            for (int b = 0; b < N; b++) {
                i32 best = NEG_INF;
                for (int p = 0; p < N; p++)
                    for (int q = 0; q < N; q++)
                        if (p != q) best = std::max(best, baseWeight[pairType[a][b]][p][q]);
                maxPairWeight[a][b] = a == b ? NEG_INF : best;
            }
        for (int a = 0; a < N; a++) {
            hasFriend[a] = false;
            for (int b = 0; b < N; b++)
                if (b != a && pairType[a][b] == friendType) { hasFriend[a] = true; friendsOf[a].push_back(b); }
        }
    }

    void buildOrders() {
        for (int a = 0; a < N; a++)
            for (int b = a + 1; b < N; b++)
                if (inst.related(a, b)) relatedPairs.push_back({a, b});
        if (relatedPairs.size() > MAX_PAIRS) throw std::runtime_error("too many related pairs");
        // Forest construction prefers the heaviest relations (friends 4, enemies 3, mixed 1).
        std::stable_sort(relatedPairs.begin(), relatedPairs.end(), [&](auto& x, auto& y) {
            return std::abs(inst.distanceWeight[x.first][x.second]) > std::abs(inst.distanceWeight[y.first][y.second]);
        });
        // Branching order: Veronica and Ward (fixed by the task), the rest of a feedback vertex set of the
        // friend graph, then breadth-first through friends (most friends first), then everyone else.
        veronica = inst.index("Veronica");
        ward = inst.index("Ward");
        int friendCount[N];
        for (int a = 0; a < N; a++) {
            friendCount[a] = 0;
            for (int b = 0; b < N; b++)
                if (inst.distanceWeight[a][b] > 0) friendCount[a]++;
        }
        std::vector<int> order;
        std::vector<bool> inOrder(N, false);
        for (const char* hub : {"Veronica", "Ward", "Trina", "Ted", "Wendy", "Trish", "Victor", "Tim"}) {
            order.push_back(inst.index(hub));
            inOrder[order.back()] = true;
        }
        for (size_t h = 0; h < order.size(); h++) {
            std::vector<int> next;
            for (int b = 0; b < N; b++)
                if (!inOrder[b] && inst.distanceWeight[order[h]][b] > 0) next.push_back(b);
            std::stable_sort(next.begin(), next.end(), [&](int x, int y) { return friendCount[x] > friendCount[y]; });
            for (int b : next) { inOrder[b] = true; order.push_back(b); }
        }
        for (int b = 0; b < N; b++)
            if (!inOrder[b]) order.push_back(b);
        std::copy(order.begin(), order.end(), studentOrder);
        // Seats are tried row by row in snake order (neighbouring siblings have similar multipliers).
        int k = 0;
        for (int r = 0; r < ROWS; r++)
            for (int c = 0; c < COLS; c++) seatOrder[k++] = r * COLS + ((r & 1) ? COLS - 1 - c : c);
    }

    void buildGeometry() {
        for (int p = 0; p < N; p++) {
            for (int q = 0; q < N; q++)
                if (q != p && inst.dist2[p][q] == 1) orthNeighbors[p].push_back(q);
            if (cfg.distanceOneCapacity) {
                for (int q : orthNeighbors[p]) closeSeats[p].push_back({q, q == tablemate(p)});
            } else {
                closeSeats[p].push_back({tablemate(p), true});
            }
            int side = (p % 2 == 0) ? p - 1 : p + 1;           // horizontal neighbour at another table
            noOtherSideNeighbor[p] = (side >= (p / COLS) * COLS && side < (p / COLS + 1) * COLS) ? 0 : NEG_INF;
        }
        std::memcpy(dpWeight, baseWeight, sizeof(baseWeight));
        closeFriendWeight = baseWeight[friendType][0][tablemate(0)];
        for (int p = 0; p < N; p++)
            for (const CloseSeat& c : closeSeats[p]) {
                if (baseWeight[friendType][p][c.seat] != closeFriendWeight)
                    throw std::runtime_error("friend weights at distance 1 must all be equal");
                dpWeight[friendType][p][c.seat] = NEG_INF;
            }
    }
};

// ------------------------------------------------------------------------------------------------
// Lagrange multipliers of one node (see PROOF.md, section 6)
// ------------------------------------------------------------------------------------------------
struct Multipliers {
    i32 seatPrice[N];                              // mu_t >= 0: seat t used at most once (forest 0)
    i32 agreement[MAX_FORESTS - 1][N][N];          // theta_j[v][s]: copy j of v agrees with copy 0
    i32 lambda;                                    // friend tables count (5*SCALE - lambda) each
    i32 rho[N];                                    // student v has at most (case A: exactly) one friend tablemate
    i32 pi[N];                                     // v's friends at distance 1 <= free orthogonal seats
};

// A forest of the relaxation, rooted at the lowest-numbered student of each component.
struct Forest {
    std::vector<int> neighbors[N];
    int order[N], count;                           // vertices, parents before children
    int parent[N], rootOf[N];
    int roots[N], rootCount;
};

// ------------------------------------------------------------------------------------------------
// Max-plus kernels
// ------------------------------------------------------------------------------------------------

// acc[s] = max over allowed t of (child[t] + table[t][s]); rows are 48 int32, 32-byte aligned.
inline void maxPlusMessage(const i32* child, const i32 (*table)[N], i32* acc) {
    int rows[N], n = 0;
    for (int t = 0; t < N; t++) { rows[n] = t; n += child[t] > NEG_INF / 2; }
#if defined(__AVX512F__) && defined(USE512)
    __m512i a0 = _mm512_set1_epi32(NEG_INF * 2), a1 = a0, a2 = a0;
    for (int i = 0; i < n; i++) {
        const i32* r = table[rows[i]];
        __m512i f = _mm512_set1_epi32(child[rows[i]]);
        a0 = _mm512_max_epi32(a0, _mm512_add_epi32(_mm512_loadu_si512((const void*)r), f));
        a1 = _mm512_max_epi32(a1, _mm512_add_epi32(_mm512_loadu_si512((const void*)(r + 16)), f));
        a2 = _mm512_max_epi32(a2, _mm512_add_epi32(_mm512_loadu_si512((const void*)(r + 32)), f));
    }
    _mm512_storeu_si512((void*)acc, a0);
    _mm512_storeu_si512((void*)(acc + 16), a1);
    _mm512_storeu_si512((void*)(acc + 32), a2);
#else
    __m256i a[6];
    for (auto& x : a) x = _mm256_set1_epi32(NEG_INF * 2);
    for (int i = 0; i < n; i++) {
        const __m256i* r = (const __m256i*)table[rows[i]];
        __m256i f = _mm256_set1_epi32(child[rows[i]]);
        for (int k = 0; k < 6; k++) a[k] = _mm256_max_epi32(a[k], _mm256_add_epi32(_mm256_load_si256(r + k), f));
    }
    for (int k = 0; k < 6; k++) _mm256_storeu_si256((__m256i*)acc + k, a[k]);
#endif
}

// Index of the first maximum of a[t] (+ b[t]); the maximum goes to *best.
inline int firstArgmax(const i32* a, i32* best) {
    i32 m = a[0];
    for (int t = 1; t < N; t++) m = std::max(m, a[t]);
    int i = 0;
    while (a[i] != m) i++;
    *best = m;
    return i;
}
inline int firstArgmaxOfSum(const i32* a, const i32* b, i32* best) {
    alignas(32) i32 s[N];
    for (int t = 0; t < N; t++) s[t] = a[t] + b[t];
    return firstArgmax(s, best);
}

// ------------------------------------------------------------------------------------------------
// The search (one instance per thread)
// ------------------------------------------------------------------------------------------------
class Search {
public:
    explicit Search(const Model& model) : M(model), cfg(model.cfg) {}

    // Statistics and output
    i64 nodes = 0;
    std::function<void(const std::string&)> report;            // receives CANDIDATE lines
    // Test hooks
    const int* guideSeat = nullptr;                              // only follow this seating's branch
    std::function<void(Search&, int depth, i64 value, i64 threshold, i64 bound)> onBound;

    // Search state, indexed by depth d = number of students placed
    bool placed[N];
    int seatOf[N], occupant[N];
    u64 usedSeats;
    u64 domain[N + 1][N];                  // allowed seats of each unplaced student
    i32 cross[N + 1][N][N];                // cross[d][v][s]: weight of v at s with all placed students
    int friendTablesPlaced[N + 1];
    int placementOrder[N + 1];
    Multipliers mult[N + 1];               // best multipliers found at depth d (warm start for depth d+1)
    int matchingBoundF;                    // F_max of the current node

    // ---- setup ------------------------------------------------------------------------------
    void reset(const u64* initialDomain = nullptr) {
        for (int v = 0; v < N; v++) {
            placed[v] = false;
            seatOf[v] = -1;
            domain[0][v] = initialDomain ? initialDomain[v] : ALL_SEATS;
            for (int s = 0; s < N; s++) cross[0][v][s] = 0;
        }
        for (int p = 0; p < N; p++) occupant[p] = -1;
        usedSeats = 0;
        friendTablesPlaced[0] = 0;
        std::memset(&mult[0], 0, sizeof(Multipliers));
        mult[0].lambda = (i32)(5 * SCALE);
        std::memset(warmFromSibling, 0, sizeof(warmFromSibling));
        std::memset(multComputed, 0, sizeof(multComputed));
        std::memset(reverseNext, 0, sizeof(reverseNext));
    }

    // Places `student` on `seat` at depth d, preparing depth d+1. Returns the value gained.
    i64 place(int d, int student, int seat) {
        int mate = occupant[Model::tablemate(seat)];
        friendTablesPlaced[d + 1] = friendTablesPlaced[d] + ((mate >= 0 && isFriend(student, mate)) ? 1 : 0);
        placed[student] = true;
        seatOf[student] = seat;
        occupant[seat] = student;
        usedSeats |= 1ULL << seat;
        placementOrder[d] = student;
        for (int v = 0; v < N; v++) {
            if (placed[v]) continue;
            domain[d + 1][v] = domain[d][v] & ~(1ULL << seat);
            const i32* w = M.baseWeight[M.pairType[v][student]][seat];   // tables are symmetric
            for (int s = 0; s < N; s++) cross[d + 1][v][s] = cross[d][v][s] + w[s];
        }
        return cross[d][student][seat];
    }

    void unplace(int student) {
        int seat = seatOf[student];
        placed[student] = false;
        seatOf[student] = -1;
        occupant[seat] = -1;
        usedSeats &= ~(1ULL << seat);
    }

    // One task: Veronica on seat s0, Ward on seat s1, then search everything else.
    void runTask(int s0, int s1, const u64* initialDomain = nullptr) {
        reset(initialDomain);
        nodes = 0;
        mult[1] = mult[0];
        place(0, M.veronica, s0);
        i64 value = place(1, M.ward, s1);
        search(2, value);
    }

    // ---- the depth-first search ----------------------------------------------------------------
    void search(int d, i64 value) {
        nodes++;
        if (d == N) { checkLeaf(value); return; }
        // Prune if value + bound <= target. Constant 5*SCALE*maxF is added back in the bound's constant.
        i64 threshold = M.target - 5 * SCALE * cfg.maxF - value;

        matchingBoundF = matchingBound(d);
        if (matchingBoundF < cfg.minF) return;                    // not enough friend tables possible
        if (someDomainEmpty(d)) return;

        if (N - d > 1) {
            // Warm start: multipliers of the last node at this depth (a sibling or cousin) if one computed
            // them in this task, else the parent's. (A sibling cut by the matching bound computes none.)
            if (!(warmFromSibling[d] && multComputed[d])) mult[d] = mult[d - 1];
            warmFromSibling[d] = false;
            i64 b = bound(d, threshold);
            if (onBound) onBound(*this, d, value, threshold, b);
            if (b <= threshold) return;
            filterDomains(d, threshold);
            if (someDomainEmpty(d)) return;
        }

        int seat = cfg.tablemateFirst ? emptyTablemateSeat(d) : -1;
        if (seat >= 0) {                                          // who sits next to an already placed student?
            int candidates[N], n = 0;
            for (int v = 0; v < N; v++)
                if (!placed[v] && ((domain[d][v] >> seat) & 1)) candidates[n++] = v;
            warmFromSibling[d + 1] = false;
            for (int i = 0; i < n; i++) {
                int student = candidates[i];
                if (guideSeat && guideSeat[student] != seat) continue;
                i64 gain = place(d, student, seat);
                search(d + 1, value + gain);
                unplace(student);
            }
            return;
        }

        int student = -1;                                         // where does the next student sit?
        for (int i = 0; i < N; i++)
            if (!placed[M.studentOrder[i]]) { student = M.studentOrder[i]; break; }
        u64 seats = domain[d][student];
        reverseNext[d] = !reverseNext[d];                         // alternate the direction at each depth
        for (int i = 0; i < N; i++) {
            int s = M.seatOrder[reverseNext[d] ? N - 1 - i : i];
            if (!((seats >> s) & 1)) continue;
            if (guideSeat && guideSeat[student] != s) continue;
            i64 gain = place(d, student, s);
            search(d + 1, value + gain);
            warmFromSibling[d + 1] = true;
            unplace(student);
        }
    }

    // ---- bound -------------------------------------------------------------------------------
    // Subgradient optimisation of the multipliers, warm-started from mult[d]. Returns the best (lowest)
    // bound found; stops early once it is <= stopAt. The best multipliers are left in mult[d].
    i64 bound(int d, i64 stopAt) {
        buildForests();
        prepareUnaryTerms(d);
        Multipliers cur = mult[d], best = cur;
        i64 bestBound = LLONG_MAX;
        i32 stepCap = (i32)(SCALE / 8);
        for (int it = 0; it < ITERATIONS; it++) {
            i64 L = evaluate(cur);
            if (L < bestBound) { bestBound = L; best = cur; }
            if (bestBound <= stopAt) break;

            // Subgradients
            int lambdaGrad = (cur.lambda >= 0 ? std::min(cfg.maxF, matchingBoundF) : cfg.minF) - relaxedFriendTables();
            int seatUse[N] = {0};
            for (int i = 0; i < unplacedCount; i++) seatUse[choice[0][unplaced[i]]]++;
            // Polyak step: gamma * (bound - target) / |subgradient|^2, capped by a decaying maximum.
            i32 step = stepCap;
            if (stopAt > LLONG_MIN / 2) {
                i64 norm2 = 0;
                for (int t = 0; t < N; t++)
                    if (seatFree(t)) {
                        i64 g = seatUse[t] - 1;
                        if (g > 0 || cur.seatPrice[t] > 0) norm2 += g * g;
                    }
                for (int j = 1; j < forestCount; j++)
                    for (int i = 0; i < unplacedCount; i++) {
                        int v = unplaced[i];
                        if (inForest[j][v] && choice[j][v] != choice[0][v]) norm2 += 2;
                    }
                if (!(lambdaGrad > 0 && cur.lambda <= lambdaMin()) && !(lambdaGrad < 0 && cur.lambda >= LAMBDA_LIMIT))
                    norm2 += (i64)lambdaGrad * lambdaGrad;
                if (norm2 == 0) break;
                double polyak = cfg.polyakGamma * (double)(L - stopAt) / (double)norm2;
                if (polyak > step) polyak = step;
                if (polyak < 1) polyak = 1;
                step = (i32)polyak;
            }
            for (int t = 0; t < N; t++)
                if (seatFree(t)) cur.seatPrice[t] = (i32)std::max<i64>(0, (i64)cur.seatPrice[t] + (i64)step * (seatUse[t] - 1));
            for (int j = 1; j < forestCount; j++)
                for (int i = 0; i < unplacedCount; i++) {
                    int v = unplaced[i];
                    if (inForest[j][v] && choice[j][v] != choice[0][v]) {
                        cur.agreement[j - 1][v][choice[j][v]] -= step;
                        cur.agreement[j - 1][v][choice[0][v]] += step;
                    }
                }
            int tablemates[N];
            countFriendTablemates(cur, tablemates);
            for (int v = 0; v < N; v++) {
                i64 r = (i64)cur.rho[v] - (i64)cfg.rhoStepScale * step * (1 - tablemates[v]);
                i64 low = (cfg.freeSignRho && M.hasFriend[v]) ? -RHO_LIMIT : 0;
                cur.rho[v] = (i32)std::clamp(r, low, RHO_LIMIT);
            }
            if (cfg.distanceOneCapacity) {
                int close[N];
                countCloseFriends(close);
                for (int v = 0; v < N; v++) {
                    int cap = placed[v] ? placedCapacity(v) : capacity[v][choice[0][v]];
                    i64 p = (i64)cur.pi[v] - (i64)cfg.piStepScale * step * (cap - close[v]);
                    cur.pi[v] = (i32)std::clamp<i64>(p, 0, PI_LIMIT);
                }
            }
            cur.lambda = (i32)std::clamp<i64>((i64)cur.lambda - (i64)step * lambdaGrad, lambdaMin(), LAMBDA_LIMIT);
            stepCap = stepCap * STEP_DECAY_PERCENT / 100;
        }
        mult[d] = best;
        multComputed[d] = true;
        return bestBound;
    }

    // Removes seat s from student v's domain when the bound with v fixed at s is <= threshold
    // (max-marginals of the forest programs, with the multipliers mult[d]). Returns #removed.
    int filterDomains(int d, i64 threshold) {
        prepareUnaryTerms(d);
        const Multipliers& m = mult[d];
        i64 total = evaluate(m, /*withOutside=*/true);
        i64 treeMax[MAX_FORESTS][N];
        for (int j = 0; j < forestCount; j++)
            for (int i = 0; i < forests[j].rootCount; i++) {
                int r = forests[j].roots[i];
                i32 b = NEG_INF * 2;
                for (int s = 0; s < N; s++) b = std::max(b, subtree[j][r][s]);
                treeMax[j][r] = b;
            }
        int removed = 0;
        for (int i = 0; i < unplacedCount; i++) {
            int v = unplaced[i];
            u64 seats = domain[d][v];
            for (int s = 0; s < N; s++) {
                if (!((seats >> s) & 1)) continue;
                i64 withVAtS = total;
                bool impossible = false;
                for (int j = 0; j < forestCount; j++) {
                    i32 in = subtree[j][v][s], out = outside[j][v][s];
                    if (in <= NEG_INF / 2 || out <= NEG_INF / 2) { impossible = true; break; }
                    withVAtS += (i64)in + out - treeMax[j][forests[j].rootOf[v]];
                }
                if (impossible || withVAtS <= threshold) { seats &= ~(1ULL << s); removed++; }
            }
            domain[d][v] = seats;
        }
        return removed;
    }

    // F_max: friend tables already complete + maximum matching among students who can still get a
    // friend tablemate (unplaced students with a friend, and placed ones whose tablemate seat is empty).
    int matchingBound(int d) const {
        (void)d;
        int complete = 0;
        for (int p = 0; p < N; p += 2)
            if (occupant[p] >= 0 && occupant[p + 1] >= 0 && isFriend(occupant[p], occupant[p + 1])) complete++;
        int index[N], n = 0;
        bool waiting[N] = {};                               // placed, tablemate seat still empty
        for (int v = 0; v < N; v++) {
            index[v] = -1;
            if (!M.hasFriend[v]) continue;
            if (!placed[v]) index[v] = n++;
            else if (occupant[Model::tablemate(seatOf[v])] < 0) { index[v] = n++; waiting[v] = true; }
        }
        MaxMatching matching(n);
        for (int a = 0; a < N; a++)
            for (int b = a + 1; b < N; b++)
                if (index[a] >= 0 && index[b] >= 0 && isFriend(a, b) && !(waiting[a] && waiting[b]))
                    matching.addEdge(index[a], index[b]);
        return complete + matching.solve();
    }

    // ---- relaxation internals (public for the test harnesses) --------------------------------
    Forest forests[MAX_FORESTS];
    int forestCount;
    int8_t pairForest[MAX_PAIRS];          // forest of each related pair; -1 = left out (bounded by max weight)
    bool inForest[MAX_FORESTS][N];         // v has an edge in forest j
    int unplaced[N], unplacedCount;

private:
    const Model& M;
    const CaseSettings& cfg;
    bool warmFromSibling[N + 2];
    bool multComputed[N + 2];                        // mult[d] was set by bound() during the current task
    bool reverseNext[N + 2];

    // Scratch for the relaxation of the current node
    std::vector<std::pair<int, int>> leftOutPairs;
    i64 leftOutWeight;
    int leftOutFriendPairs;
    alignas(32) i32 unary[MAX_FORESTS][N][N];
    alignas(32) i32 subtree[MAX_FORESTS][N][N];      // best value of v's subtree with v at s
    alignas(32) i32 message[MAX_FORESTS][N][N];      // message from v to its parent, as a function of the parent's seat
    alignas(32) i32 outside[MAX_FORESTS][N][N];      // best value of the rest of v's tree with v at s
    int choice[MAX_FORESTS][N];                      // maximising seat of v in forest j
    alignas(32) i32 baseUnary[N][N];                 // cross terms, NEG_INF where not allowed
    alignas(32) i32 notAllowed[N][N];                // -1 where not allowed, else 0
    alignas(32) i32 capacity[N][N];                  // free orthogonal seats of s usable by v's friends
    struct CloseFriend { int seat, friendId; bool isTablemate; };
    std::vector<CloseFriend> closeFriends[N];        // seats next to a placed friend
    i32 friendTableWeight;                           // 5*SCALE - lambda of the multipliers being evaluated

    bool isFriend(int a, int b) const { return M.pairType[a][b] == M.friendType; }
    bool seatFree(int t) const { return !((usedSeats >> t) & 1); }
    i32 lambdaMin() const { return cfg.minF > 0 ? (i32)-LAMBDA_LIMIT : 0; }

    bool someDomainEmpty(int d) const {
        for (int v = 0; v < N; v++)
            if (!placed[v] && domain[d][v] == 0) return true;
        return false;
    }

    int emptyTablemateSeat(int d) const {
        for (int i = 0; i < d; i++) {
            int mateSeat = Model::tablemate(seatOf[placementOrder[i]]);
            if (occupant[mateSeat] < 0) return mateSeat;
        }
        return -1;
    }

    void checkLeaf(i64 value) {
        int F = friendTablesPlaced[N];
        if (F < cfg.minF || F > cfg.maxF || value + 5 * SCALE * F <= M.target) return;
        std::string line = "CANDIDATE F=" + std::to_string(F) + " seats:";
        for (int p = 0; p < N; p++) line += " " + M.inst.names[occupant[p]];
        if (report) report(line);
    }

    // Splits the related pairs among unplaced students into forests: each pair goes to the first forest
    // where it closes no cycle; pairs fitting in none are left out and bounded by their maximum weight.
    void buildForests() {
        unplacedCount = 0;
        for (int v = 0; v < N; v++)
            if (!placed[v]) unplaced[unplacedCount++] = v;
        int component[MAX_FORESTS][N];
        for (auto& c : component) std::iota(c, c + N, 0);
        auto findRoot = [&](int j, int x) {
            while (component[j][x] != x) x = component[j][x] = component[j][component[j][x]];
            return x;
        };
        leftOutPairs.clear();
        leftOutWeight = 0;
        leftOutFriendPairs = 0;
        int degree[MAX_FORESTS][N] = {};
        forestCount = 1;
        for (size_t e = 0; e < M.relatedPairs.size(); e++) {
            auto [a, b] = M.relatedPairs[e];
            pairForest[e] = -2;
            if (placed[a] || placed[b]) continue;
            pairForest[e] = -1;
            for (int j = 0; j < MAX_FORESTS; j++) {
                int ra = findRoot(j, a), rb = findRoot(j, b);
                if (ra != rb) { component[j][ra] = rb; pairForest[e] = (int8_t)j; break; }
            }
            if (pairForest[e] == -1) {
                leftOutPairs.push_back({a, b});
                leftOutWeight += M.maxPairWeight[a][b];
                if (isFriend(a, b)) leftOutFriendPairs++;
            } else {
                int j = pairForest[e];
                degree[j][a]++;
                degree[j][b]++;
                forestCount = std::max(forestCount, j + 1);
            }
        }
        for (int j = 0; j < MAX_FORESTS; j++)
            for (int v = 0; v < N; v++) inForest[j][v] = degree[j][v] > 0;
        for (int j = 0; j < forestCount; j++) {
            Forest& F = forests[j];
            for (auto& nb : F.neighbors) nb.clear();
            for (size_t e = 0; e < M.relatedPairs.size(); e++)
                if (pairForest[e] == j) {
                    auto [a, b] = M.relatedPairs[e];
                    F.neighbors[a].push_back(b);
                    F.neighbors[b].push_back(a);
                }
            bool seen[N] = {};
            F.count = F.rootCount = 0;
            for (int i = 0; i < unplacedCount; i++) {
                int r = unplaced[i];
                if (seen[r]) continue;
                F.roots[F.rootCount++] = r;
                seen[r] = true;
                F.parent[r] = -1;
                F.rootOf[r] = r;
                int stack[N], top = 0;
                stack[top++] = r;
                while (top) {
                    int v = stack[--top];
                    F.order[F.count++] = v;
                    for (int c : F.neighbors[v])
                        if (!seen[c]) { seen[c] = true; F.parent[c] = v; F.rootOf[c] = r; stack[top++] = c; }
                }
            }
        }
    }

    // Terms that depend on the node but not on the multipliers.
    void prepareUnaryTerms(int d) {
        for (int i = 0; i < unplacedCount; i++) {
            int v = unplaced[i];
            u64 seats = domain[d][v];
            for (int s = 0; s < N; s++) {
                bool ok = (seats >> s) & 1;
                notAllowed[v][s] = ok ? 0 : -1;
                baseUnary[v][s] = ok ? cross[d][v][s] : NEG_INF;
                capacity[v][s] = (cfg.distanceOneCapacity && ok) ? (i32)M.orthNeighbors[s].size() : 0;
            }
            closeFriends[v].clear();
        }
        for (int w = 0; w < N; w++) {
            if (!placed[w]) continue;
            int sw = seatOf[w];
            for (const Model::CloseSeat& c : M.closeSeats[sw]) {
                if (!seatFree(c.seat)) continue;
                for (int v : M.friendsOf[w])
                    if (!placed[v] && ((domain[d][v] >> c.seat) & 1)) closeFriends[v].push_back({c.seat, w, c.isTablemate});
            }
            if (cfg.distanceOneCapacity)                   // a placed non-friend of v occupies a neighbour seat
                for (int s : M.orthNeighbors[sw]) {
                    if (!seatFree(s)) continue;
                    for (int i = 0; i < unplacedCount; i++) {
                        int v = unplaced[i];
                        if (!isFriend(v, w) && capacity[v][s] > 0) capacity[v][s]--;
                    }
                }
        }
    }

    // Multiplier-dependent corrections of a friend pair (a, b) seated at distance 1.
    i32 tablemateCorrection(const Multipliers& m, int a, int b) const { return friendTableWeight - m.rho[a] - m.rho[b]; }
    i32 closeCorrection(const Multipliers& m, int a, int b) const { return cfg.distanceOneCapacity ? m.pi[a] + m.pi[b] : 0; }

    // Lagrangian bound for multipliers m: constant + sum over forests of their exact maxima.
    // With withOutside, also computes the outside values needed for the max-marginals.
    i64 evaluate(const Multipliers& m, bool withOutside = false) {
        friendTableWeight = (i32)(5 * SCALE) - m.lambda;
        setUnary(m);
        i64 L = leftOutWeight + constantTerm(m);
        for (int t = 0; t < N; t++)
            if (seatFree(t)) L += m.seatPrice[t];
        for (int j = 0; j < forestCount; j++) {
            L += solveForest(j, m);
            if (withOutside) solveOutside(j, m);
        }
        return L;
    }

    void setUnary(const Multipliers& m) {
        for (int i = 0; i < unplacedCount; i++) {
            int v = unplaced[i];
            i32* u0 = unary[0][v];
            for (int s = 0; s < N; s++) u0[s] = baseUnary[v][s] - m.seatPrice[s];
            for (int j = 1; j < forestCount; j++)
                if (inForest[j][v])
                    for (int s = 0; s < N; s++) u0[s] -= m.agreement[j - 1][v][s];
            for (const CloseFriend& c : closeFriends[v])
                u0[c.seat] += (c.isTablemate ? tablemateCorrection(m, v, c.friendId) : 0) - closeCorrection(m, v, c.friendId);
            if (cfg.distanceOneCapacity && m.pi[v])
                for (int s = 0; s < N; s++) u0[s] += m.pi[v] * capacity[v][s];
            for (int j = 1; j < forestCount; j++) {
                i32* uj = unary[j][v];
                for (int s = 0; s < N; s++)
                    uj[s] = (inForest[j][v] ? m.agreement[j - 1][v][s] : 0) + (notAllowed[v][s] & NEG_INF);
            }
        }
    }

    // Multiplier terms not attached to unplaced students: lambda's constant, sum of rho, placed pairs,
    // placed students' distance-1 capacities, and friend pairs left out of the forests.
    i64 constantTerm(const Multipliers& m) const {
        i64 lambda = (i64)(5 * SCALE) - friendTableWeight;
        int fBound = lambda >= 0 ? std::min(cfg.maxF, matchingBoundF) : cfg.minF;
        i64 c = lambda * fBound - 5 * SCALE * cfg.maxF;
        for (int v = 0; v < N; v++) c += m.rho[v];
        for (int a = 0; a < N; a++) {
            if (!placed[a]) continue;
            for (const Model::CloseSeat& cs : M.closeSeats[seatOf[a]]) {
                int b = occupant[cs.seat];
                if (b > a && isFriend(a, b))
                    c += (cs.isTablemate ? tablemateCorrection(m, a, b) : 0) - closeCorrection(m, a, b);
            }
            if (cfg.distanceOneCapacity) c += (i64)m.pi[a] * placedCapacity(a);
        }
        for (auto [a, b] : leftOutPairs)
            if (isFriend(a, b)) c += std::max(tablemateCorrection(m, a, b), 0);
        return c;
    }

    // Adds the distance-1 terms of a friend edge: acc[s] = max(acc[s], value of the other student at
    // the tablemate seat + cTable, at another orthogonal neighbour + cOther). values: 8 padding entries
    // (NEG_INF) on each side of the 48 seats, so that s-8 and s+8 are valid indices.
    void addCloseFriendTerms(const i32* padded, i32 cTable, i32 cOther, i32* acc) const {
        const i32* x = padded + 8;
        for (int s = 0; s < N; s++) {
            i32 mate = (s & 1) ? x[s - 1] : x[s + 1];
            i32 side = ((s & 1) ? x[s + 1] : x[s - 1]) + M.noOtherSideNeighbor[s];
            i32 best = mate + cTable;
            if (cfg.distanceOneCapacity) best = std::max(best, std::max(side, std::max(x[s - 8], x[s + 8])) + cOther);
            acc[s] = std::max(acc[s], best);
        }
    }

    // Exact maximum of forest j (dynamic programming from the leaves up); records the maximising seats.
    i64 solveForest(int j, const Multipliers& m) {
        Forest& F = forests[j];
        for (int i = F.count - 1; i >= 0; i--) {
            int v = F.order[i];
            i32* fv = subtree[j][v];
            std::memcpy(fv, unary[j][v], sizeof(i32) * N);
            for (int c : F.neighbors[v]) {
                if (F.parent[c] != v) continue;
                const i32* fc = subtree[j][c];
                alignas(32) i32 acc[N];
                maxPlusMessage(fc, M.dpWeight[M.pairType[c][v]], acc);
                if (isFriend(c, v)) {
                    alignas(32) i32 padded[N + 16];
                    std::fill(padded, padded + 8, NEG_INF);
                    std::fill(padded + N + 8, padded + N + 16, NEG_INF);
                    std::memcpy(padded + 8, fc, sizeof(i32) * N);
                    addCloseFriendTerms(padded, M.closeFriendWeight + tablemateCorrection(m, c, v) - closeCorrection(m, c, v),
                                        M.closeFriendWeight - closeCorrection(m, c, v), acc);
                }
                for (int s = 0; s < N; s++) {
                    message[j][c][s] = acc[s];
                    fv[s] = (fv[s] <= NEG_INF / 2 || acc[s] <= NEG_INF / 2) ? NEG_INF : fv[s] + acc[s];
                }
            }
        }
        i64 total = 0;
        for (int i = 0; i < F.rootCount; i++) {
            int r = F.roots[i];
            i32 best;
            choice[j][r] = firstArgmax(subtree[j][r], &best);
            total += best;
        }
        for (int i = 0; i < F.count; i++) {                 // read off the maximising seats, top-down
            int v = F.order[i], p = F.parent[v];
            if (p < 0) continue;
            int ps = choice[j][p];
            i32 best;
            int bestSeat = firstArgmaxOfSum(M.dpWeight[M.pairType[p][v]][ps], subtree[j][v], &best);
            if (best < NEG_INF * 2) { best = NEG_INF * 2; bestSeat = 0; }
            if (isFriend(p, v))
                for (const Model::CloseSeat& c : M.closeSeats[ps]) {
                    if (subtree[j][v][c.seat] <= NEG_INF / 2) continue;
                    i32 x = M.closeFriendWeight + (c.isTablemate ? tablemateCorrection(m, p, v) : 0) - closeCorrection(m, p, v)
                            + subtree[j][v][c.seat];
                    if (x > best) { best = x; bestSeat = c.seat; }
                }
            choice[j][v] = bestSeat;
        }
        return total;
    }

    // Top-down pass: outside[j][c][t] = best value of everything in c's tree outside c's subtree, c at t.
    void solveOutside(int j, const Multipliers& m) {
        Forest& F = forests[j];
        for (int i = 0; i < F.count; i++) {
            int v = F.order[i];
            if (F.parent[v] < 0) std::fill(outside[j][v], outside[j][v] + N, 0);
            for (int c : F.neighbors[v]) {
                if (F.parent[c] != v) continue;
                alignas(32) i32 rest[N];                     // value at v without c's subtree
                for (int s = 0; s < N; s++)
                    rest[s] = (subtree[j][v][s] <= NEG_INF / 2 || message[j][c][s] <= NEG_INF / 2)
                                  ? NEG_INF * 2 : outside[j][v][s] + subtree[j][v][s] - message[j][c][s];
                alignas(32) i32 close[N];
                bool friends = isFriend(c, v);
                if (friends) {
                    alignas(32) i32 padded[N + 16];
                    std::fill(padded, padded + 8, NEG_INF);
                    std::fill(padded + N + 8, padded + N + 16, NEG_INF);
                    for (int s = 0; s < N; s++) padded[8 + s] = rest[s] < NEG_INF ? NEG_INF : rest[s];
                    std::fill(close, close + N, NEG_INF * 2);
                    addCloseFriendTerms(padded, M.closeFriendWeight + tablemateCorrection(m, c, v) - closeCorrection(m, c, v),
                                        M.closeFriendWeight - closeCorrection(m, c, v), close);
                }
                const i32 (*table)[N] = M.dpWeight[M.pairType[c][v]];
                for (int t = 0; t < N; t++) {
                    if (subtree[j][c][t] <= NEG_INF / 2) { outside[j][c][t] = NEG_INF; continue; }
                    i32 best = NEG_INF * 2;
                    for (int s = 0; s < N; s++) best = std::max(best, rest[s] + table[t][s]);
                    if (friends && close[t] > best) best = close[t];
                    outside[j][c][t] = best <= NEG_INF / 2 ? NEG_INF : best;
                }
            }
        }
    }

    // Friend tables in the relaxed solution (for lambda's subgradient).
    int relaxedFriendTables() const {
        int F = friendTablesPlaced[N - unplacedCount];
        for (int i = 0; i < unplacedCount; i++) {
            int v = unplaced[i];
            int w = occupant[Model::tablemate(choice[0][v])];
            if (w >= 0 && isFriend(v, w)) F++;
        }
        for (int j = 0; j < forestCount; j++)
            for (int i = 0; i < forests[j].count; i++) {
                int v = forests[j].order[i], p = forests[j].parent[v];
                if (p >= 0 && isFriend(v, p) && Model::tablemate(choice[j][v]) == choice[j][p]) F++;
            }
        if (friendTableWeight > 0) F += leftOutFriendPairs;
        return F;
    }

    // Friend tablemates of each student in the relaxed solution (for rho's subgradient).
    void countFriendTablemates(const Multipliers& m, int* count) const {
        std::fill(count, count + N, 0);
        for (int a = 0; a < N; a++) {
            if (!placed[a]) continue;
            int b = occupant[Model::tablemate(seatOf[a])];
            if (b > a && isFriend(a, b)) { count[a]++; count[b]++; }
        }
        for (int i = 0; i < unplacedCount; i++) {
            int v = unplaced[i];
            int w = occupant[Model::tablemate(choice[0][v])];
            if (w >= 0 && isFriend(v, w)) { count[v]++; count[w]++; }
        }
        for (int j = 0; j < forestCount; j++)
            for (int i = 0; i < forests[j].count; i++) {
                int v = forests[j].order[i], p = forests[j].parent[v];
                if (p >= 0 && isFriend(v, p) && Model::tablemate(choice[j][v]) == choice[j][p]) { count[v]++; count[p]++; }
            }
        for (auto [a, b] : leftOutPairs)
            if (isFriend(a, b) && tablemateCorrection(m, a, b) > 0) { count[a]++; count[b]++; }
    }

    // Friends at distance 1 of each student in the relaxed solution (for pi's subgradient).
    void countCloseFriends(int* count) const {
        std::fill(count, count + N, 0);
        for (int a = 0; a < N; a++) {
            if (!placed[a]) continue;
            for (int s : M.orthNeighbors[seatOf[a]]) {
                int b = occupant[s];
                if (b > a && isFriend(a, b)) { count[a]++; count[b]++; }
            }
        }
        for (int i = 0; i < unplacedCount; i++) {
            int v = unplaced[i];
            for (int s : M.orthNeighbors[choice[0][v]]) {
                int w = occupant[s];
                if (w >= 0 && isFriend(v, w)) { count[v]++; count[w]++; }
            }
        }
        for (int j = 0; j < forestCount; j++)
            for (int i = 0; i < forests[j].count; i++) {
                int v = forests[j].order[i], p = forests[j].parent[v];
                if (p >= 0 && isFriend(v, p) && M.inst.dist2[choice[j][v]][choice[j][p]] == 1) { count[v]++; count[p]++; }
            }
    }

    // Orthogonal neighbour seats of a placed student that are free or hold one of its friends.
    int placedCapacity(int a) const {
        int c = 0;
        for (int s : M.orthNeighbors[seatOf[a]]) {
            int w = occupant[s];
            if (w < 0 || isFriend(a, w)) c++;
        }
        return c;
    }
};
