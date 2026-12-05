// End-to-end tests of the complete search on sub-problems whose answer is known independently.
//
//   restricted_search CASE SEATING guided
//       Runs the real search, but only along the given seating's branch, with target = its value - 1.
//       The seating must survive every pruning test and be reported (expect 1 candidate).
//
//   restricted_search CASE SEATING brute FREE SEED POINTS
//       Frees FREE random students of the seating (their seats become their joint domain), finds every
//       completion by brute force, and runs the search with target = best - POINTS. The search must report
//       exactly the completions above the target (same count as the brute force).
#include "../src/search.h"

static i64 integerValue(const Model& m, const int* seatOf, int* friendTables) {
    i64 v = 0;
    int F = 0;
    for (int a = 0; a < N; a++)
        for (int b = a + 1; b < N; b++) {
            if (!m.inst.related(a, b)) continue;
            v += m.baseWeight[m.pairType[a][b]][seatOf[a]][seatOf[b]];
            if (m.pairType[a][b] == m.friendType && Model::tablemate(seatOf[a]) == seatOf[b]) F++;
        }
    *friendTables = F;
    return v + 5 * SCALE * F;
}

int main(int argc, char** argv) {
    if (argc < 4) { fprintf(stderr, "usage: %s CASE SEATING guided | brute FREE SEED POINTS\n", argv[0]); return 1; }
    static Model model;
    model.build("6_by_8.txt", argv[1][0]);
    std::vector<int> seatOf = model.inst.readSeating(argv[2]);
    std::string mode = argv[3];
    i64 candidates = 0;
    auto search = std::make_unique<Search>(model);
    search->report = [&](const std::string&) { candidates++; };

    if (mode == "guided") {
        int F;
        model.target = integerValue(model, seatOf.data(), &F) - 1;
        search->guideSeat = seatOf.data();
        search->runTask(seatOf[model.veronica], seatOf[model.ward]);
        printf("guided search: %lld candidate(s), %lld nodes (expect 1 candidate)\n", candidates, search->nodes);
        return candidates == 1 ? 0 : 1;
    }

    int freeCount = atoi(argv[4]);
    std::mt19937 rng(atoi(argv[5]));
    double points = atof(argv[6]);
    std::vector<int> others;
    for (int v = 0; v < N; v++)
        if (v != model.veronica && v != model.ward) others.push_back(v);
    std::shuffle(others.begin(), others.end(), rng);
    std::vector<int> freeStudents(others.begin(), others.begin() + freeCount), freeSeats;
    u64 freeMask = 0;
    for (int v : freeStudents) { freeSeats.push_back(seatOf[v]); freeMask |= 1ULL << seatOf[v]; }
    std::sort(freeSeats.begin(), freeSeats.end());

    // Brute force over all placements of the free students.
    std::vector<i64> values;
    std::vector<int> perm(freeCount), pos(seatOf);
    std::iota(perm.begin(), perm.end(), 0);
    do {
        for (int i = 0; i < freeCount; i++) pos[freeStudents[i]] = freeSeats[perm[i]];
        int F;
        i64 v = integerValue(model, pos.data(), &F);
        if (F >= model.cfg.minF && F <= model.cfg.maxF) values.push_back(v);
    } while (std::next_permutation(perm.begin(), perm.end()));
    i64 best = *std::max_element(values.begin(), values.end());
    model.target = best - (i64)(points * SCALE);
    i64 expected = std::count_if(values.begin(), values.end(), [&](i64 v) { return v > model.target; });

    u64 initialDomain[N];
    for (int v = 0; v < N; v++) initialDomain[v] = 1ULL << seatOf[v];
    for (int v : freeStudents) initialDomain[v] = freeMask;
    search->runTask(seatOf[model.veronica], seatOf[model.ward], initialDomain);
    printf("%d free students, %zu completions in the case: brute force %lld above the target, search %lld (%lld nodes) %s\n",
           freeCount, values.size(), expected, candidates, search->nodes, expected == candidates ? "OK" : "MISMATCH");
    return expected == candidates ? 0 : 1;
}
