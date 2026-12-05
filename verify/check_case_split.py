#!/usr/bin/env python3
"""Independent checks of the facts the case split relies on (uses networkx, not the C++ engine).

1. F (number of tables seating a friend pair) is at most the maximum matching of the
   friend graph, which is 22, so cases A (F=22), B (F=21), C (F<=20) are exhaustive.
2. The four room reflections preserve tables and distances, so restricting Veronica to the
   top-left quadrant (rows 0-2, cols 0-3) loses no arrangement up to symmetry.
3. Table bonus model: every pair has (distance weight, table weight) in
   {(4,5) friend, (-3,-5) enemy, (1,0) mixed}, so T = 5*F - 5*E <= 5*F.
"""
import sys
import networkx as nx
sys.path.insert(0, '.')
from verify_results import parse_instance

R, C, names, fr, en = parse_instance(sys.argv[1] if len(sys.argv) > 1 else '6_by_8.txt')
pw = {}
for a, ts in fr.items():
    for b in ts:
        k = tuple(sorted((a, b))); x = pw.get(k, (0, 0)); pw[k] = (x[0] + 4, x[1] + 5)
for a, ts in en.items():
    for b in ts:
        k = tuple(sorted((a, b))); x = pw.get(k, (0, 0)); pw[k] = (x[0] - 3, x[1] - 5)
types = sorted(set(pw.values()))
print("pair (distance weight, table weight) types:", types, {t: sum(1 for v in pw.values() if v == t) for t in types})
assert set(types) <= {(4, 5), (-3, -5), (1, 0)}
G = nx.Graph(); G.add_edges_from(k for k, v in pw.items() if v[1] > 0)
M = nx.max_weight_matching(G, maxcardinality=True)
active = sorted(G.nodes())
print(f"friend graph: {G.number_of_nodes()} students with a friend relation, {G.number_of_edges()} friend pairs; maximum matching = {len(M)}")
assert len(M) == 22
# symmetry
def tables_preserved(f):
    for p in range(R * C):
        q = p ^ 1  # tablemate seat (tables are seats 2k, 2k+1 within a row)
        if f(p) ^ 1 != f(q): return False
    return True
refl = [lambda p: p, lambda p: (R - 1 - p // C) * C + p % C, lambda p: (p // C) * C + (C - 1 - p % C),
        lambda p: (R - 1 - p // C) * C + (C - 1 - p % C)]
for f in refl:
    assert tables_preserved(f)
    for p in range(R * C):
        for q in range(R * C):
            dp = ((p // C - q // C) ** 2 + (p % C - q % C) ** 2)
            dq = ((f(p) // C - f(q) // C) ** 2 + (f(p) % C - f(q) % C) ** 2)
            assert dp == dq
rep = [p for p in range(R * C) if p // C < R // 2 and p % C < C // 2]
assert all(any(f(p) in rep for f in refl) for p in range(R * C))
print(f"4 reflections preserve distances and tables; every seat maps into the {len(rep)} representative seats")
print("CASE SPLIT OK: F <= 22, so F in [0,20] (C), 21 (B), 22 (A) is exhaustive")
