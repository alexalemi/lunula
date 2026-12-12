#!/usr/bin/env bash
# bench/track.sh [BASE] [PROG...]: the working tree against BASE, timed on real programs, and the result kept.
#
# Builds both with bench/prof/mk.sh (a commit's build is kept in $OUT/COMMIT and reused), runs every program
# interpreted and built with cmp.py (alternately, best CPU time of $RUNS, outputs compared by md5), prints the
# table and the geometric mean of the ratios, flags each ratio past $FLAG (default 1.05, either way), and appends
# the rows to bench/history.tsv: date, base, head (a commit, with + when the sources differ from it), prog, mode,
# base ms, head ms, head/base, same|DIFF.
#
# BASE: a commit; default HEAD when lunula's sources have changes, else HEAD~1. PROG: as cmp.py takes them (default:
# bench/aoc's puzzles whose inputs are on this machine, bench/compare's programs and bench/cliffs').
# Env: RUNS (3), QUIET (wait for a load below this before each pair of runs; default: no wait), OUT
# (${TMPDIR:-/tmp}/lunula-track), FLAG. `make bench` runs it.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd); cd "$ROOT"
OUT=${OUT:-${TMPDIR:-/tmp}/lunula-track}; RUNS=${RUNS:-3}; FLAG=${FLAG:-1.05}; mkdir -p "$OUT"
SRC="lunula.c lunula.h lunula_rt.h src lib Makefile"
dirty() { ! git diff --quiet HEAD -- $SRC 2>/dev/null; }
if [ $# -gt 0 ] && git rev-parse -q --verify "$1^{commit}" >/dev/null; then BASE=$1; shift
elif dirty; then BASE=HEAD; else BASE=HEAD~1; fi
B=$(git rev-parse --short "$BASE"); H=$(git rev-parse --short HEAD); dirty && H="$H+"
build() { # commit|- dir
  if [ "$1" != - ] && [ -x "$2/lunula" ] && [ -f "$2/.done" ]; then return; fi
  rm -rf "$2"; nice -n 10 bench/prof/mk.sh "$2" "$1" "${PROGS[@]}" >/dev/null; [ "$1" = - ] || [ ${#PROGS[@]} -gt 0 ] || touch "$2/.done"; }
PROGS=("$@")
echo "base $B, head $H: building"
build "$(git rev-parse "$BASE")" "$OUT/$B"
build - "$OUT/work"
Q=(); [ -n "${QUIET:-}" ] && Q=(-q "$QUIET")
T=$OUT/rows.tsv
bench/prof/cmp.py -c -n "$RUNS" "${Q[@]}" -t "$T" "$OUT/$B" "$OUT/work" "$@"
python3 - "$T" "$FLAG" <<'EOF'
import sys,math
rows=[l.rstrip('\n').split('\t') for l in open(sys.argv[1])];flag=float(sys.argv[2])
for m in ('int','built'):
    r=[float(x[4]) for x in rows if x[1]==m and x[5]=='same']
    if r:print(f'{m}: geometric mean {math.exp(sum(map(math.log,r))/len(r)):.3f} over {len(r)} programs')
bad=[x for x in rows if x[5]!='same' or float(x[4])>flag or float(x[4])<1/flag]
for x in bad:print(f'  {x[0]} {x[1]}: {x[4]}'+(' DIFFERENT OUTPUT' if x[5]!='same' else ''))
EOF
d=$(date +%F)
[ -f bench/history.tsv ] || printf 'date\tbase\thead\tprog\tmode\tbase_ms\thead_ms\tratio\toutput\n' > bench/history.tsv
awk -v d="$d" -v b="$B" -v h="$H" 'BEGIN{OFS="\t"}{print d,b,h,$0}' "$T" >> bench/history.tsv
echo "appended $(wc -l < "$T") rows to bench/history.tsv"
