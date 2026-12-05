# Optimality of the 312.78 seating chart: proof outline

**Claim.** For the instance `6_by_8.txt`, no seating scores more than
`6_by_8_312.txt`, whose exact score is

    S* = 4335699262967248 / 13861816532109 = 312.7800207804074...

The proof combines a short mathematical argument (sections 1–4) with an exhaustive,
deterministic branch-and-bound computation (sections 5–7). The computation uses only
upper bounds that are valid for every choice of their parameters, so the parameters do
not need to be checked. Section 8 lists what an independent checker should verify.

## 1. Score as a sum over pairs

Each directed relation "a lists b as a friend" contributes 4/d² + 5·[a,b share a table];
each directed relation "a lists b as an enemy" contributes −3/d² − 5·[same table].
Combining the two directions of each unordered pair gives exactly three pair types in this
instance (checked by `verify/check_case_split.py`):

| type | distance weight | table weight | count |
|---|---|---|---|
| friend | 4 | +5 | 72 |
| enemy | −3 | −5 | 39 |
| mixed (friend one way, enemy the other) | 1 | 0 | 2 |

So Score = D + T, where D = Σ w_d/d² over related pairs, and T = 5F − 5E. Here F is the
number of tables seating a friend pair and E the number seating an enemy pair.

## 2. Symmetry

The four reflections of the 6×8 room (rows r↦5−r, columns c↦7−c) preserve all distances
and map tables (seats 2k, 2k+1 of a row) onto tables. Every seating therefore has an
image of equal score with Veronica in the top-left quadrant (rows 0–2, columns 0–3: 12
seats). Ward is not restricted: Ward may sit on any of the other 47 seats. This gives
**12 × 47 = 564 tasks**.

## 3. Case split on F

F is at most the size of a maximum matching in the friend graph. That graph has 44
students and 72 friend pairs, and its maximum matching is 22, computed independently with
networkx. So F ∈ {0,…,22}, and three cases cover everything:

* **A:** F = 22
* **B:** F = 21
* **C:** F ≤ 20

Each case is searched over all 564 tasks.

## 4. Exact integer arithmetic

The search works with integers scaled by K = 2¹⁸.

* **Pair weights.** For each pair type and pair of seats, the weight is
  ⌈K·(w_d/d² + [same table]·(w_t − 5·[friend]))⌉. This is the score with the friend-table
  bonus removed and rounded up. The bonus is added back exactly as 5K·F.
* **Upper bound.** The integer value of a seating is therefore ≥ K × its exact score.
* **Target.** The search proves "integer value ≤ TGT" with TGT = ⌊K·S*⌋ = 81993405.
  Any seating it rules out has exact score ≤ TGT/K ≤ S*.
* **Candidates.** Every complete seating whose integer value exceeds TGT is printed as a
  CANDIDATE and re-scored with exact rational arithmetic (`verify/verify_results.py`).

## 5. Search

The search is depth-first and assigns students to seats.

* **Order.** Veronica and Ward come first (fixed by the task), then the feedback vertex
  set of the friend graph (Trina, Ted, Wendy, Trish, Victor, Tim), then a breadth-first
  order through friends.
* **Case A** fills the tablemate seat of an already-seated student first.
* **Completeness.** At every node the children are all remaining allowed seats of the
  chosen student (or all students allowed on the chosen seat). Seats are removed from a
  domain only by the bound test below, so the search is complete.

A node is discarded when one of these holds:
1. **Matching.** The maximum number of friend tables still achievable (Edmonds'
   blossom algorithm on the friend graph, restricted to students who can still get a
   tablemate) is less than the case's minimum F.
2. **Bound.** `current value + U ≤ TGT`, where U is the Lagrangian bound of section 6.

A seat s is removed from student v's domain when the bound with v fixed at s is ≤ TGT.
The bound is evaluated with the same multipliers, via the max-marginals of the same
forest dynamic programs.

## 6. The bound (valid for all multiplier values)

Fix the placed students. For the unplaced students, the following constraints hold in
every completion with F in the case's range [F_min, F_cap]:

1. **Seats.** Every seat holds at most one student.
2. **F range.** F_min ≤ F ≤ min(F_cap, F_max), where F_max is the matching bound.
3. **Tablemates.** Every student has at most one friend tablemate. In case A every one
   of the 44 students with friends has exactly one, because F = 22 = 44/2.
4. **Distance-1 friends.** The number of v's friends at distance 1 is at most the number
   of v's orthogonal neighbour seats not occupied by a placed non-friend of v.

The related pairs among unplaced students are partitioned into forests 0, 1, 2. Each
forest gets its own copy of the seat variables; pairs that fit in no forest are bounded by
their maximum weight. Constraint 1 on copy 0 is relaxed with prices μ ≥ 0, and agreement
of copies j ≥ 1 with copy 0 with free multipliers θ. Constraints 2–4 are relaxed with:

* λ, which re-weights each friend table from 5 to 5−λ and adds λ·F_cap (λ ≥ 0) or
  λ·F_min (λ < 0);
* ρ_v ≥ 0, or free in case A;
* π_v ≥ 0.

For **any** values of these multipliers, the relaxed problem is a sum of independent
maximizations, each over a forest, which dynamic programming solves exactly. It also
includes a constant term that is ≥ 0 on feasible points. By weak Lagrangian duality its
optimum U is an upper bound on the best completion. The multipliers only affect how
tight U is, never whether it is valid. They are chosen by Polyak-type subgradient steps
warm-started from the previous node at the same depth.

All arithmetic in the bound is exact int32/int64 on the rounded-up weights, and no
floating point enters U. (Floating point appears only in choosing step sizes, and any
step size is valid.)

## 7. Leaves

At depth 48 the seating is complete. Its exact integer value (current value + 5K·F) is
compared with TGT, and F is checked to lie in the case's range.

## 8. What a checker must verify

1. The statements in sections 1–4 (`verify/check_case_split.py` checks the data-dependent
   ones).
2. That `src/search.h` implements sections 5–7. The relevant methods of `Search` are `search`,
   `bound`, `evaluate`, `constantTerm`, `setUnary`/`prepareUnaryTerms`, `solveForest`,
   `filterDomains` and `matchingBound`; the per-case settings are `caseSettings`.
3. That the logs in `results/` contain a completion line for each of the 3 × 564 tasks, and
   that every CANDIDATE re-scores at most S* (`verify/verify_results.py`).
4. Optionally, re-running any task. The search is deterministic, so per-task node counts
   reproduce exactly on any x86-64 machine (verified across an Alder Lake laptop and a
   Skylake-SP server, with AVX2 and AVX-512 builds).
