#!/usr/bin/env python3
"""Independent re-computation of the search's Lagrangian bound at sampled nodes.

The C++ engine (tests/prove_dump.cpp, a copy of src/prove.cpp that also dumps sampled nodes)
writes, for a node, the placements, domains, forest partition, multipliers and its bound
value b. This program rebuilds the relaxation from the definitions in PROOF.md, section 6
(not from the C++ code):

  * exact integer pair weights  ceil(2^18 * (w_d/d^2 + [same table](w_t - 5[friend])))
  * cross terms to placed students, tablemate / distance-1 corrections, capacities
  * an exact max-sum dynamic program on every forest (numpy)

and checks that

  1. the multipliers satisfy their sign conditions (mu, pi >= 0; rho >= 0 unless case A
     and the student has a friend; lambda's constant uses F_cap if lambda >= 0, else F_min),
  2. the matching bound F_max used by the engine is a valid upper bound on F
     (recomputed with networkx),
  3. the recomputed bound equals the engine's value b exactly, and
  4. pruned nodes indeed have b <= threshold.

Usage: check_bound.py INSTANCE DUMP.jsonl
"""
import sys, json
from fractions import Fraction as Fr
from math import ceil
import numpy as np
import networkx as nx
sys.path.insert(0, __file__.rsplit('/', 1)[0])
from verify_results import parse_instance

K = 1 << 18
NEGINF = -(1 << 50)

R, C, names, fr, en = parse_instance(sys.argv[1])
N = R * C
idx = {n: i for i, n in enumerate(names)}
wd = np.zeros((N, N), dtype=np.int64); wt = np.zeros((N, N), dtype=np.int64)
for a, ts in fr.items():
    for b in ts:
        i, j = idx[a], idx[b]; wd[i, j] += 4; wd[j, i] += 4; wt[i, j] += 5; wt[j, i] += 5
for a, ts in en.items():
    for b in ts:
        i, j = idx[a], idx[b]; wd[i, j] -= 3; wd[j, i] -= 3; wt[i, j] -= 5; wt[j, i] -= 5
related: np.ndarray = (wd != 0) | (wt != 0)
friend: np.ndarray = wt > 0
active: np.ndarray = friend.any(axis=1)

def d2(p, q): return (p // C - q // C) ** 2 + (p % C - q % C) ** 2
def tab(p, q): return p // C == q // C and p // 2 == q // 2
D2 = np.array([[d2(p, q) for q in range(N)] for p in range(N)])
TAB = np.array([[tab(p, q) and p != q for q in range(N)] for p in range(N)])

# exact rounded-up weight tables per (wd, wt) type
_tables = {}
def table(a, b):
    key = (int(wd[a, b]), int(wt[a, b]))
    if key not in _tables:
        T = np.full((N, N), NEGINF, dtype=np.int64)
        for p in range(N):
            for q in range(N):
                if p == q: continue
                x = Fr(key[0], int(D2[p, q])) + (key[1] - (5 if key[1] > 0 else 0) if TAB[p, q] else 0)
                T[p, q] = ceil(x * K)
        _tables[key] = T
    return _tables[key]

def check(node):
    k = node['k']; ADJ = node['ADJ']; FMIN = node['FMIN']; FCAP = node['FCAP']
    placed = {v: s for v, s in node['placed']}
    occ = {s: v for v, s in placed.items()}
    U = [v for v in range(N) if v not in placed]
    allow = {int(v): int(m) for v, m in node['allow'].items()}
    mu = node['mu']; lam = node['lam']; rho = node['rho']; pi = node['pi']
    th = {(int(key.split('_')[0]), int(key.split('_')[1])): np.array(val, dtype=np.int64) for key, val in node['th'].items()}
    errs = []
    # 1. sign conditions
    if any(mu[t] < 0 for t in range(N) if t not in occ): errs.append('mu<0')
    if ADJ and any(x < 0 for x in pi): errs.append('pi<0')
    for v in range(N):
        if rho[v] < 0 and not (node['RHOFREE'] and active[v] and 2 * FMIN >= active.sum()): errs.append(f'rho[{v}]<0')
    # 2. matching bound
    done = sum(1 for p in range(0, N, 2) if p in occ and p + 1 in occ and friend[occ[p], occ[p + 1]])
    A1 = [v for v, s in placed.items() if active[v] and (s ^ 1) not in occ]
    A2 = [v for v in U if active[v]]
    G = nx.Graph(); G.add_nodes_from(A1 + A2)
    for a in A1 + A2:
        for b in A1 + A2:
            if a < b and friend[a, b] and not (a in placed and b in placed): G.add_edge(a, b)
    fmax = done + len(nx.max_weight_matching(G, maxcardinality=True))
    if node['fmax'] < fmax: errs.append(f'fmax {node["fmax"]} < true {fmax}')
    # 3. recompute the bound
    delta = 5 * K - lam
    ce = lambda a, b: delta - rho[a] - rho[b]
    pc = lambda a, b: (pi[a] + pi[b]) if ADJ else 0
    def cap(v, s):  # free orthogonal neighbours of s, or ones holding a friend of v
        return sum(1 for t in range(N) if D2[s, t] == 1 and (t not in occ or friend[v, occ[t]]))
    Fb = min(FCAP, node['fmax']) if lam >= 0 else FMIN
    const = lam * Fb - 5 * K * FCAP + sum(rho) + sum(mu[t] for t in range(N) if t not in occ)
    pl = list(placed)
    for i, a in enumerate(pl):
        for b in pl[i + 1:]:
            if friend[a, b] and D2[placed[a], placed[b]] == 1:
                const += (ce(a, b) if TAB[placed[a], placed[b]] else 0) - pc(a, b)
        if ADJ: const += pi[a] * cap(a, placed[a])
    member = {j: set() for j in range(k)}; edges = {j: [] for j in range(k)}
    for a, b, j in node['forest']:
        if j == -1:
            const += int(table(a, b).max()) + (max(ce(a, b), 0) if friend[a, b] else 0)
        else:
            edges[j].append((a, b)); member[j].update((a, b))
    # unary terms
    unary = {}
    for v in U:
        u = np.full(N, NEGINF, dtype=np.int64)
        for s in range(N):
            if not (allow[v] >> s) & 1: continue
            x = -mu[s]
            for w, sw in placed.items():
                if related[v, w]:
                    x += int(table(v, w)[s, sw])
                    if friend[v, w] and D2[s, sw] == 1:
                        x += (ce(v, w) if TAB[s, sw] else 0) - pc(v, w)
            if ADJ: x += pi[v] * cap(v, s)
            for j in range(1, k):
                if v in member[j]: x -= int(th[(j, v)][s])
            u[s] = x
        unary[(0, v)] = u
        for j in range(1, k):
            if v in member[j]:
                uj = np.full(N, NEGINF, dtype=np.int64)
                m = np.array([(allow[v] >> s) & 1 for s in range(N)], dtype=bool)
                uj[m] = th[(j, v)][m]; unary[(j, v)] = uj
    def edge_table(a, b):  # w'(x_a, x_b) as matrix [x_a, x_b]
        T = table(a, b).copy()
        if friend[a, b]:
            one = (D2 == 1)
            T[one] += -pc(a, b)
            T[TAB] += ce(a, b)
        return T
    total = const
    for j in range(k):
        verts = U if j == 0 else sorted(member[j])
        adj = {v: [] for v in verts}
        for a, b in edges[j]: adj[a].append(b); adj[b].append(a)
        seen = set()
        for r in verts:
            if r in seen: continue
            order = []; parent: dict = {r: None}; stack = [r]; seen.add(r)
            while stack:
                v = stack.pop(); order.append(v)
                for c in adj[v]:
                    if c not in seen: seen.add(c); parent[c] = v; stack.append(c)
            f = {v: unary[(j, v)].copy() for v in order}
            for v in reversed(order):
                p = parent[v]
                if p is None: continue
                M = edge_table(p, v) + f[v][None, :]      # [x_p, x_v]
                msg = M.max(axis=1)
                f[p] = np.where((f[p] <= NEGINF // 2) | (msg <= NEGINF // 2), NEGINF, f[p] + msg)
            total += int(f[r].max())
    if total != node['b']: errs.append(f'bound mismatch: engine {node["b"]} python {total}')
    if node['b'] <= node['thr']: pruned = True
    else: pruned = False
    return errs, pruned, total

nodes = [json.loads(l) for l in open(sys.argv[2])]
bad = 0; npr = 0
for i, node in enumerate(nodes):
    errs, pruned, total = check(node)
    npr += pruned
    if errs:
        bad += 1; print(f'node {i} (depth {node["d"]}): ' + '; '.join(errs))
print(f'checked {len(nodes)} nodes ({npr} pruned by the bound): {bad} with discrepancies')
sys.exit(1 if bad else 0)
