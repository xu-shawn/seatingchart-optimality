// Path test: follows a known seating student by student (in the search's branching order) and checks,
// at every depth, that
//   * the matching bound is at least the seating's number of friend tables,
//   * value so far + bound >= the seating's exact integer value (the bound never cuts off a real seating),
//   * domain filtering with threshold "value - 1" never removes one of the seating's seats.
//
//   path_test CASE SEATING_FILE
#include "../src/search.h"

int main(int argc, char** argv) {
    if (argc < 3) { fprintf(stderr, "usage: %s CASE SEATING_FILE\n", argv[0]); return 1; }
    static Model model;
    model.build("6_by_8.txt", argv[1][0]);
    std::vector<int> seatOf = model.inst.readSeating(argv[2]);

    i64 value = 0;
    int friendTables = 0;
    for (int a = 0; a < N; a++)
        for (int b = a + 1; b < N; b++) {
            if (!model.inst.related(a, b)) continue;
            value += model.baseWeight[model.pairType[a][b]][seatOf[a]][seatOf[b]];
            if (model.pairType[a][b] == model.friendType && Model::tablemate(seatOf[a]) == seatOf[b]) friendTables++;
        }
    value += 5 * SCALE * friendTables;
    printf("seating: %d friend tables, value %.6f, case %c (F in [%d, %d])\n", friendTables, (double)value / SCALE,
           model.cfg.name, model.cfg.minF, model.cfg.maxF);
    if (friendTables < model.cfg.minF || friendTables > model.cfg.maxF) { printf("not in this case\n"); return 0; }

    auto search = std::make_unique<Search>(model);
    search->reset();
    i64 constant = 5 * SCALE * model.cfg.maxF, soFar = 0;
    int violations = 0, removed = 0;
    for (int d = 0; d < N; d++) {
        search->matchingBoundF = search->matchingBound(d);
        if (search->matchingBoundF < friendTables) { violations++; printf("depth %d: matching bound too small\n", d); }
        if (d >= 1 && N - d > 1) {
            search->mult[d] = search->mult[d - 1];
            i64 b = search->bound(d, LLONG_MIN);
            if (soFar + b + constant < value) { violations++; printf("depth %d: bound below the seating's value\n", d); }
            removed += search->filterDomains(d, value - 1 - constant - soFar);
            for (int v = 0; v < N; v++)
                if (!search->placed[v] && !((search->domain[d][v] >> seatOf[v]) & 1)) {
                    violations++;
                    printf("depth %d: filtering removed %s's seat\n", d, model.inst.names[v].c_str());
                }
            if (d <= 10) printf("depth %2d: bound - true value = %.4f\n", d, (double)(soFar + b + constant - value) / SCALE);
        }
        int student = model.studentOrder[d];
        soFar += search->place(d, student, seatOf[student]);
    }
    if (soFar + 5 * SCALE * search->friendTablesPlaced[N] != value) { violations++; printf("bookkeeping mismatch at the leaf\n"); }
    printf("PATH TEST: violations=%d (seats filtered along the way: %d)\n", violations, removed);
    return violations ? 1 : 0;
}
