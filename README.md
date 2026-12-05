# The 312.78 seating chart is optimal

This repository contains a computer-assisted proof that the seating in `6_by_8_312.txt`
(score **312.7800207804074** = 4335699262967248/13861816532109) is optimal for the
48-student instance `6_by_8.txt` (problem statement: `problem.md`). No seating scores higher.

**Status: proved.** All 1692 search tasks finished (683 million nodes). The only seating
reaching the target is the incumbent itself, at exactly equal score. Details: [`results/SUMMARY.md`](results/SUMMARY.md).
The full computation takes about 25 CPU-hours; on a rented 61-CPU server it ran in 25 minutes ($0.14).

## How the proof works (one paragraph)

The four reflections of the room let us put Veronica in the top-left quadrant (12 seats),
with Ward on any other seat: 12 × 47 = 564 tasks. The number F of tables seating a friend
pair is at most 22, the maximum matching of the friend graph, so three cases cover all
seatings:

* **A:** F = 22
* **B:** F = 21
* **C:** F ≤ 20

For each case and task, a depth-first search places students on seats. At every node it
computes an upper bound on the best completion and discards the node if the bound is at
most the incumbent's score. The bound is a Lagrangian relaxation (dual decomposition into
forests solved exactly by dynamic programming), and it is valid for *any* multiplier
values. Arithmetic is exact integer arithmetic with all weights rounded up. Every complete
seating that survives is printed and re-scored with exact fractions. Details are in
[`PROOF.md`](PROOF.md).

## Verify it

```bash
./build.sh                                   # g++ >= 11, x86-64 (AVX2; AVX-512 used if present)
tests/run_tests.sh                           # soundness tests (a few minutes)
python3 verify/verify_results.py 6_by_8.txt 6_by_8_312.txt results   # checks the shipped logs
```

To re-run the whole proof (about 25 CPU-hours on a modern server core; resumable, any number of threads):

```bash
run/run_case.sh A 32; run/run_case.sh B 32; run/run_case.sh C 32   # resumable; logs go to results/
```

Each task is deterministic, so any single task can be re-run and its node count compared
with the logged one: put `s0 s1` in a file and run `bin/prove B 1 that_file`.

## Why the result can be trusted

1. **A short mathematical argument** (`PROOF.md`) shows the bound is valid for every
   multiplier value, so the numerical tuning cannot make the proof wrong. A bug could
   only come from code that fails to implement the argument.
2. **Small, readable code.** The search engine is one header (`src/search.h`), with the
   bound, the forest dynamic programs and the search written as short documented methods.
3. **Independent checks**, both data-dependent and end to end
   (`verify/check_case_split.py`, `tests/run_tests.sh`):
   * the maximum matching is computed with networkx and the reflections are checked
     separately;
   * path tests check the bound against known near-optimal seatings at every depth;
   * guided searches drive the real search code down known seatings;
   * brute-force comparisons on sub-problems with 9 free students (362,880 completions):
     the search must report exactly the completions above the target, e.g. all 516 of
     them;
   * **an independent re-implementation of the bound** (`verify/check_bound.py`, Python and
     numpy with exact integer weights derived from the definitions). It recomputes the
     engine's bound at sampled nodes from the dumped multipliers and requires exact
     equality: 685 of 685 sampled nodes agree. The checker was mutation-tested and flags
     every perturbation that can change the bound.
4. **Complete, re-checkable logs.** Every one of the 1692 tasks has a completion line
   with its node count. Tasks are deterministic, so anyone can re-run any subset and get
   identical counts, and every candidate seating is re-scored with exact rational
   arithmetic.


## Layout

| path | contents |
|---|---|
| `src/search.h` | the search engine: per-case settings, weight tables, the Lagrangian bound, the search |
| `src/prove.cpp` | command-line driver: `bin/prove CASE THREADS [TASKFILE]` |
| `src/instance.h`, `src/blossom.h` | instance loader and room geometry, Edmonds' blossom matching |
| `run/` | per-case settings, task lists (largest first), resumable runner |
| `tests/` | path test, guided and brute-force searches, node dumps for the checker, test seatings, `run_tests.sh` |
| `verify/` | exact re-scoring and completeness check of logs; independent case-split check; independent bound re-computation |
| `results/` | logs of the full computation and `SUMMARY.md` |
| `notes/DEVELOPMENT_LOG.md` | history of the algorithm development (what was tried, what helped) |
