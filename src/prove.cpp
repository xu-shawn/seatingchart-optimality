// Runs the search of one case over a list of tasks.
//
//   prove CASE THREADS [TASKFILE]
//
// CASE is A (22 friend tables), B (21) or C (at most 20). A task "s0 s1" fixes Veronica on seat s0 and
// Ward on seat s1; without TASKFILE all 12 x 47 = 564 tasks are run (Veronica on the top-left quarter
// of the room, which loses no generality because of the room's reflection symmetry).
//
// Output (stderr): one "TASK ... nodes=..." line per finished task and a "CANDIDATE ..." line for every
// seating whose value exceeds the target; verify/verify_results.py checks these logs.
#include "search.h"

int main(int argc, char** argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: %s CASE(A|B|C) THREADS [TASKFILE]\n", argv[0]);
        return 1;
    }
    static Model model;
    model.build("6_by_8.txt", argv[1][0]);
    int threads = atoi(argv[2]);

    std::vector<std::pair<int, int>> tasks;
    if (argc > 3) {
        std::ifstream in(argv[3]);
        int s0, s1;
        while (in >> s0 >> s1) tasks.push_back({s0, s1});
    } else {
        for (int s0 = 0; s0 < N; s0++)
            if (s0 / COLS < ROWS / 2 && s0 % COLS < COLS / 2)
                for (int s1 = 0; s1 < N; s1++)
                    if (s1 != s0) tasks.push_back({s0, s1});
    }

    std::mutex outputLock;
    std::atomic<int> next{0}, finished{0};
    std::atomic<i64> totalNodes{0}, candidates{0};
    auto start = std::chrono::steady_clock::now();
    auto seconds = [](auto t0) { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); };

    auto worker = [&]() {
        auto search = std::make_unique<Search>(model);
        search->report = [&](const std::string& line) {
            std::lock_guard<std::mutex> g(outputLock);
            fprintf(stderr, "%s\n", line.c_str());
            candidates++;
        };
        for (int i; (i = next++) < (int)tasks.size();) {
            auto [s0, s1] = tasks[i];
            auto taskStart = std::chrono::steady_clock::now();
            search->runTask(s0, s1);
            totalNodes += search->nodes;
            std::lock_guard<std::mutex> g(outputLock);
            fprintf(stderr, "TASK %d/%zu (s0=%d s1=%d) nodes=%lld %.1fs elapsed=%.0fs\n", ++finished, tasks.size(), s0, s1,
                    search->nodes, seconds(taskStart), seconds(start));
        }
    };
    std::vector<std::thread> pool;
    for (int t = 0; t < threads; t++) pool.emplace_back(worker);
    for (auto& t : pool) t.join();
    printf("case %c: %zu tasks, %lld nodes, %lld candidates, %.1fs\n", model.cfg.name, tasks.size(),
           (i64)totalNodes, (i64)candidates, seconds(start));
}
