#!/bin/bash
# run/run_case.sh CASE THREADS     (CASE = A | B | C; settings are in src/search.h)
# Runs every task of the case not yet recorded as finished in results/CASE_*.log, so it can be resumed.
set -e
cd "$(dirname "$0")/.."
CASE=$1; THREADS=$2
mkdir -p results
cat results/${CASE}_*.log 2>/dev/null | grep '^TASK' | sed -E 's/.*\(s0=([0-9]+) s1=([0-9]+)\).*/\1 \2/' | sort -u > results/.done_$CASE || true
grep -vxF -f results/.done_$CASE run/tasks_$CASE.txt > results/.todo_$CASE || true
echo "case $CASE: $(wc -l < results/.todo_$CASE) tasks to do, $(wc -l < results/.done_$CASE) already done"
LOG=results/${CASE}_$(ls results/${CASE}_*.log 2>/dev/null | wc -l).log
echo "# bin/prove $CASE $THREADS (target 81993405 = floor(2^18 * 312.7800207804074...))" > $LOG
bin/prove $CASE $THREADS results/.todo_$CASE >> $LOG 2>&1
echo "case $CASE finished: $(grep -c '^TASK' $LOG) tasks in $LOG, candidates: $(grep -c CANDIDATE $LOG || true)"
