// Runs one task and writes every K-th node's relaxation (placements, domains, forest partition,
// multipliers, and the engine's bound) as a JSON line, for the independent checker verify/check_bound.py.
//
//   dump_nodes CASE S0 S1 EVERY OUTPUT.jsonl
#include "../src/search.h"

int main(int argc, char** argv) {
    if (argc < 6) { fprintf(stderr, "usage: %s CASE S0 S1 EVERY OUTPUT.jsonl\n", argv[0]); return 1; }
    static Model model;
    model.build("6_by_8.txt", argv[1][0]);
    int every = atoi(argv[4]);
    FILE* out = fopen(argv[5], "w");
    auto search = std::make_unique<Search>(model);
    i64 calls = 0, dumped = 0;
    search->onBound = [&](Search& s, int d, i64 value, i64 threshold, i64 bound) {
        if (++calls % every) return;
        dumped++;
        const Multipliers& m = s.mult[d];
        auto list = [&](const i32* x, int n) {
            std::string r = "[";
            for (int i = 0; i < n; i++) r += (i ? "," : "") + std::to_string(x[i]);
            return r + "]";
        };
        std::string j = "{\"d\":" + std::to_string(d) + ",\"cur\":" + std::to_string(value) + ",\"thr\":" +
                        std::to_string(threshold) + ",\"b\":" + std::to_string(bound) + ",\"fmax\":" +
                        std::to_string(s.matchingBoundF) + ",\"FMIN\":" + std::to_string(model.cfg.minF) +
                        ",\"FCAP\":" + std::to_string(model.cfg.maxF) + ",\"RHOFREE\":" +
                        std::to_string((int)model.cfg.freeSignRho) + ",\"ADJ\":" +
                        std::to_string((int)model.cfg.distanceOneCapacity) + ",\"k\":" + std::to_string(s.forestCount);
        j += ",\"placed\":[";
        bool first = true;
        for (int v = 0; v < N; v++)
            if (s.placed[v]) { j += (first ? "[" : ",[") + std::to_string(v) + "," + std::to_string(s.seatOf[v]) + "]"; first = false; }
        j += "],\"allow\":{";
        first = true;
        for (int v = 0; v < N; v++)
            if (!s.placed[v]) { j += (first ? "\"" : ",\"") + std::to_string(v) + "\":\"" + std::to_string(s.domain[d][v]) + "\""; first = false; }
        j += "},\"forest\":[";
        first = true;
        for (size_t e = 0; e < model.relatedPairs.size(); e++) {
            if (s.pairForest[e] == -2) continue;
            j += (first ? "[" : ",[") + std::to_string(model.relatedPairs[e].first) + "," +
                 std::to_string(model.relatedPairs[e].second) + "," + std::to_string(s.pairForest[e]) + "]";
            first = false;
        }
        j += "],\"mu\":" + list(m.seatPrice, N) + ",\"lam\":" + std::to_string(m.lambda) + ",\"rho\":" + list(m.rho, N) +
             ",\"pi\":" + list(m.pi, N) + ",\"th\":{";
        first = true;
        for (int f = 1; f < s.forestCount; f++)
            for (int v = 0; v < N; v++)
                if (!s.placed[v] && s.inForest[f][v]) {
                    j += (first ? "\"" : ",\"") + std::to_string(f) + "_" + std::to_string(v) + "\":" + list(m.agreement[f - 1][v], N);
                    first = false;
                }
        j += "}}\n";
        fputs(j.c_str(), out);
    };
    search->runTask(atoi(argv[2]), atoi(argv[3]));
    fclose(out);
    printf("task (%s, %s): %lld nodes, %lld dumped\n", argv[2], argv[3], search->nodes, dumped);
}
