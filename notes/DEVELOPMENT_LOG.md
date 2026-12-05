# Development log (benchmarks are case C seat-level searches unless noted)

Benchmark: tasks Veronica@seat0 x Ward@seat{1,2,6,7}, 4 threads, otherwise idle laptop, target D<=212.78 (F<=20).
All versions explore identical trees unless noted (node counts compared) -> pure speed changes are exact.

| step | change | benchmark (max task) | nodes | note |
|---|---|---|---|---|
| cdd2 | DD bound, early exit | (1.7x slower than cdd4 on same tasks) | | baseline |
| cdd4 | + max-marginal domain filtering, static hub-first order | 1.7x faster than cdd2 | | fail-first order was >=5x slower: rejected |
| cdd5/6 | backward pass vectorized, skip filtered states, 60 iters | 116.8 s | 810,237 | 60 iters beat 25/40 |
| cdd7 | DP accumulation restructured, int32 unary setup | ~same as cdd6 | same | neutral |
| cdd8 | 21MB weight array -> 4 relation-type tables (27KB, cache resident) | 93.2 s | 810,237 | 1.25x (memory bandwidth) |

Soundness checks: bound path test (0 violations), strict filter path test (0 violations, 1450 removals along the
best-distance path with threshold = its own value - 1).
| cdd9 | Polyak step (first try) | worse | | NOTE: zsh did not word-split "$cfg", only PGAMMA=1.0 was really tested |
| cdd10 | DP compressed to free seats (K=48-depth) | 12% slower | identical tree | most work is at depth 4-5 (K=43-44), overhead > savings: rejected |
| cdd11 | smaller initial step below depth 4 | 25% faster (1 task) | +7% nodes | superseded by Polyak |
| cdd12 | capped Polyak step toward the prune threshold, gamma=2, decay 0.96 | 57.8 s (was 99.9 s) | 663,355 | **1.73x** on benchmark; depth-5 iterations 11 -> 5 |

Profile facts (corner task s0=0,s1=1): 95% of nodes at depth 5, 99.9% of them pruned; forest DP = 74% of time.
| cdd13 | Polyak on uncompressed code (compression dropped) | 7.56 s vs 7.90 s (1 task) | identical | base for further work |
| cdd14 | stable (inherited) forest partition | 3.7x worse | 174K vs 67K | rejected: fresh greedy partition per node is better |
| cdd15 | repeated filter rounds | -7% nodes, +5% time | | rejected |
| cdd16 | friend-table multiplier lambda alone | slightly worse | | relaxation reaches F=56 (> 24 tables!) -> useless alone |
| cdd17 | lambda + per-student "<=1 friend tablemate" multipliers rho (RSC=8) | **34.8 s max / 91 s total (was 57.8 / 168)** | 346K (was 663K) | **1.86x total CPU**; path test 0 violations on 3 arrangements |
| cdd18/19 | extra root iterations; windowed min-domain ordering | <=13% fewer nodes, no time gain (pinned) | | rejected |

Key fact behind cdd17: max-D arrangement has only F=12 friend tables (true score 270), while the old bound charged it D+100=310.
Best F<=20 arrangements found by annealing score ~305.14, so case C has ~7.6 points of real slack vs 312.78.
Benchmarking note: i5-1235U has 2 P-cores (CPUs 0-3) + 8 E-cores (4-11); parallel benchmarks are now pinned one per E-core.
| cdd20 | generalized engine: F range [FMIN,FCAP], free-sign lambda, blossom Fmax prune + Fmax-tightened cap, exact leaf check | case C unchanged | identical | path tests 0 violations (C x3, B best F=21, incumbent in [21,22]) |
| cdd21 | unary setup vectorized; per-node precomputed masks/tablemate lists | **1.36x** (same tree) | identical | |
| cdd22 | exact row-skipping in forest DP | 50% slower | identical | only 5.7% rows skippable: rejected |
| cdd23 | Knuth estimator mode (KNUTH=P) | estimator within 2-3% of exact counts on 2 tasks | | |
| case B | new engine vs bprod on identical subproblem (Veronica@0, Vicky@1, F=21) | **~5x less CPU** (Knuth 4.9e6 vs 3.7e7 nodes) | | |
| cdd24 | tablemate-first branching (TMFIRST) | case B: 1.5x fewer nodes; case C: 2.7x worse | | use for A/B only |
| cdd24 | guided-search soundness test (GUIDE=file, TGT=value-1) | A incumbent, B best, C F=20: all reach leaf as CANDIDATE | | |
| cdd27 | variable orders (greedy connectivity), edge-partition orders, hub permutations | current FVS order + abs(wd) edge sort best | | greedy orders 25,000x worse; enemies-first 20x worse |
| cdd27 | tablemate-first: exact runs | A: 1.85x faster; B: 5-8x slower | | Knuth estimates for tablemate-first are heavy-tailed (150x off): verified with exact runs |
| cdd26 | free-sign rho for case A (all 44 active students must be matched) | A static: 2.2x fewer nodes (sample) | | |
| cdd28 | extra iterations for near-threshold nodes | -12% nodes, same time | | rejected |
| cdd28 | case-B tuning PGAMMA=1.5 RSC=4 | 1.23-1.30x on 3 B tasks | | B-specific settings |
| - | split case C into F intervals | [19,20] costs the same as [0,20]; [0,18] is 13x cheaper | | no gain: C's cost is all in F=20 |

Full-case Knuth estimates (current engine, before B tuning): A static 3.3e8 nodes (A uses tablemate-first, ~1.85x faster in time);
B 1.1e9 nodes; C 5.7e8 nodes. Inactive students: Vanessa, William, Todd, Wanda (44 active).
| cdd29 | max-marginal averaging for theta (simultaneous) | bound diverges | | rejected (needs sequential TRW-S style) |
| cdd29 | more iterations at shallow depths | -5..8% nodes, slower | | rejected: convergence is not the bottleneck |
| cdd30 | isolated-vertex fix: theta=0 for vertices without edges in forest j | **1.18x** | -5..12% | spurious disagreement updates only loosened the bound |
| cdd31/32 | distance-1 capacity multipliers pi_v ("#friends at d=1 <= free orthogonal seats"), vectorized | C 1.25x, A 1.1x, B slower | C -1.4..3.3x nodes | use for A and C (not B) |
| cdd33 | diagonal (d^2=2) capacity multipliers | no node change, slower | | rejected |
| cdd34 | table-level group bounds | slower | | rejected (bound too sensitive to exact seat) |
| cdd35 | per-forest seat prices; heavy-ball momentum | slower | | rejected |
| cdd36 | domain-aware matching bound | no effect (removes ~1 of 70 edges) | | rejected |
| - | enemy packing constraint | relaxation already over-penalizes enemies | | rejected |
| cdd37/38 | **warm start from previous sibling / most recent node at same depth** (+snake seat order) | **A 2.0x, C 1.75x, B 1.45x** | fewer | biggest single win of this round |
| cdd38 | retuned under warm starts: C PGAMMA=1.5; B unchanged; A unchanged | C ~7% | | |
| cdd39 | plateau-based early stop | more nodes, no gain | | rejected |
| cdd40 | forest cap KF=3 (never needs a 4th forest) | ~4% | identical | smaller multiplier struct |
| cdd41 | alternate child-order direction per parent (cousin warm start continuity) | 1-2% | | kept |

Sample-based total estimates after the algorithmic phase (laptop E-core-hours, all cores loaded): A 4.6, B 31.3, C 16.9 (earlier engine versions: ~190, first versions: 500-1000).

## Micro-optimization phase
| step | change | gain | note |
|---|---|---|---|
| cdd42 | prepUnary via placed-friend lists (10x less work), mask folded into base unary, vectorizable special-entry code | 1.02-1.10x | identical trees |
| cdd43 | intrinsics max-plus kernel (6 AVX2 / 3 AVX-512 accumulators), vector argmax | ~1.02x | compiler was already good |
| build | -funroll-loops | 1.02-1.04x | PGO tried (correct profile): no gain or worse |
| cdd44 | drop unused theta[0] slot | ~1% | |
| prove | dirFlip reset per task -> per-task determinism (node counts reproduce exactly) | - | found while documenting |

Soundness suite on final engine: 6 path tests (0 violations), 3 guided tests, 7 brute-force end-to-end tests (search reports exactly the brute-force set, e.g. 516/516).

## Production run
- Server: vast.ai Xeon Gold 6152 (44 vCPU quota 42.24), $0.136/h, restarted once with the deterministic engine; cases B then C with 42 threads. AVX-512 vs AVX2 equal under full load (clocks drop to ~1.8 GHz).
- Laptop: case A with 12 threads.
- Result: A 564/564 (61.6M nodes, only candidate = incumbent, EQUAL), B 564/564 (460M nodes, 0 candidates), C 564/564 (161M nodes, 0 candidates). VERIFIED. Cloud cost $0.27.

## Readable rewrite
- The engine was rewritten as `src/search.h` (documented `Search` class, per-case settings table) with a small driver, and the test programs now share it. The rewrite reproduces the previous engine's node counts exactly on every task compared (same thread history), and is as fast or faster.
- Found while comparing: a node cut by the matching bound before computing its multipliers let its next sibling warm-start from multipliers left over from a *previous task* on the same thread. This was harmless for soundness (any multipliers give a valid bound), but node counts depended on task order. Fixed by warm-starting only from multipliers computed in the current task. All logs in `results/` were regenerated with the fixed engine.
