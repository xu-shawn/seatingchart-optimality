// Edmonds' blossom algorithm: size of a maximum matching in a general graph.
#pragma once
#include <vector>
#include <algorithm>

class MaxMatching {
public:
    explicit MaxMatching(int n)
        : n(n), adj(n), match(n, -1), parent(n), base(n), used(n), inBlossom(n) {}

    void addEdge(int a, int b) {
        adj[a].push_back(b);
        adj[b].push_back(a);
    }

    int solve() {
        int size = 0;
        for (int v = 0; v < n; v++) {
            if (match[v] != -1) continue;
            int end = findAugmentingPath(v);
            if (end == -1) continue;
            size++;
            while (end != -1) {                  // flip the augmenting path
                int p = parent[end], next = match[p];
                match[end] = p;
                match[p] = end;
                end = next;
            }
        }
        return size;
    }

private:
    int n;
    std::vector<std::vector<int>> adj;
    std::vector<int> match, parent, base, queue;
    std::vector<char> used, inBlossom;

    int lowestCommonAncestor(int a, int b) {
        std::vector<char> seen(n, 0);
        for (;;) {
            a = base[a];
            seen[a] = 1;
            if (match[a] == -1) break;
            a = parent[match[a]];
        }
        for (;;) {
            b = base[b];
            if (seen[b]) return b;
            b = parent[match[b]];
        }
    }

    void markPath(int v, int b, int child) {
        while (base[v] != b) {
            inBlossom[base[v]] = inBlossom[base[match[v]]] = 1;
            parent[v] = child;
            child = match[v];
            v = parent[match[v]];
        }
    }

    int findAugmentingPath(int root) {
        std::fill(used.begin(), used.end(), 0);
        std::fill(parent.begin(), parent.end(), -1);
        for (int i = 0; i < n; i++) base[i] = i;
        used[root] = 1;
        queue.assign(1, root);
        for (size_t head = 0; head < queue.size(); head++) {
            int v = queue[head];
            for (int to : adj[v]) {
                if (base[v] == base[to] || match[v] == to) continue;
                if (to == root || (match[to] != -1 && parent[match[to]] != -1)) {
                    int b = lowestCommonAncestor(v, to);          // odd cycle: contract it
                    std::fill(inBlossom.begin(), inBlossom.end(), 0);
                    markPath(v, b, to);
                    markPath(to, b, v);
                    for (int i = 0; i < n; i++)
                        if (inBlossom[base[i]]) {
                            base[i] = b;
                            if (!used[i]) { used[i] = 1; queue.push_back(i); }
                        }
                } else if (parent[to] == -1) {
                    parent[to] = v;
                    if (match[to] == -1) return to;               // augmenting path found
                    used[match[to]] = 1;
                    queue.push_back(match[to]);
                }
            }
        }
        return -1;
    }
};
