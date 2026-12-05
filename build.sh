#!/bin/bash
# Builds the search engine and the test programs into bin/ (g++ >= 11, x86-64 with AVX2; AVX-512 used if present).
set -e
cd "$(dirname "$0")"
mkdir -p bin
EXTRA=""
grep -q avx512f /proc/cpuinfo && EXTRA="-DUSE512 -mprefer-vector-width=512"
FLAGS="-O3 -march=native -std=c++20 -pthread -funroll-loops -Wall -Wextra $EXTRA"
g++ $FLAGS src/prove.cpp               -o bin/prove
g++ $FLAGS tests/path_test.cpp         -o bin/path_test
g++ $FLAGS tests/restricted_search.cpp -o bin/restricted_search
g++ $FLAGS tests/dump_nodes.cpp        -o bin/dump_nodes
echo "built bin/prove and the test programs (extra flags: ${EXTRA:-none})"
