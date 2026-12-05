#!/bin/bash
# Soundness tests of the search engine (run ./build.sh first). Every line must report OK / 0 violations.
set -e
cd "$(dirname "$0")/.."
S=tests/arrangements
echo "== 1. path tests: along known seatings the bound never drops below the true value, and filtering never removes their seats"
for spec in "C $S/sa_f20_1.arr" "C $S/sa_f20_2.arr" "C $S/sa_f20_3.arr" "C $S/dmax2.txt" "B $S/best_f21.txt" "A 6_by_8_312.txt"; do
  set -- $spec
  echo "case $1 $(basename $2): $(bin/path_test $1 $2 | grep -E '^PATH')"
done
echo "== 2. guided searches: the real search, restricted to a seating's branch with target = its value - 1, must report it"
for spec in "C $S/f20_1_sym.arr" "B $S/best_b_sym.arr" "A $S/inc_sym.arr"; do
  set -- $spec
  echo "case $1 $(basename $2): $(bin/restricted_search $1 $2 guided)"
done
echo "== 3. brute force: with 9 students of a seating freed, the search must report exactly the completions above the target"
for spec in "C $S/f20_1_sym.arr 4 10" "C $S/f20_1_sym.arr 5 25" "C $S/f20_1_sym.arr 11 30" "B $S/best_b_sym.arr 6 10" \
            "B $S/best_b_sym.arr 7 25" "A $S/inc_sym.arr 8 10" "A $S/inc_sym.arr 9 25"; do
  set -- $spec
  echo "case $1 seed $3, target best - $4: $(bin/restricted_search $1 $2 brute 9 $3 $4)"
done
echo "== 4. independent case-split facts (networkx)"
(cd verify && python3 check_case_split.py ../6_by_8.txt)
echo "== 5. independent re-computation of the bound at sampled nodes (verify/check_bound.py)"
mkdir -p tests/out
for spec in "C 0 7" "B 0 8" "A 0 24"; do
  set -- $spec
  bin/dump_nodes $1 $2 $3 200 tests/out/dump_$1.jsonl > /dev/null
  echo "case $1: $(python3 verify/check_bound.py 6_by_8.txt tests/out/dump_$1.jsonl | tail -n 1)"
done
