#!/usr/bin/env bash
# Lunula's AoC solutions (experiments/aoc) against ports to C, OCaml, Clojure, Python and JavaScript: the same
# algorithm, written as each language is usually written. The inputs are the user's own and stay where they are
# (~/projects/advent/YEAR/input/DD.txt, or $AOC_INPUTS/YEAR/input/DD.txt); nothing here prints or stores an answer:
# each port's output is compared with Lunula's by md5.
#   bench/aoc/run.sh check [PUZZLE...] [-l LANG]   every port gives Lunula's output (prints same / DIFF / FAIL)
#   bench/aoc/run.sh time [PUZZLE...]              best wall time in ms of each, as a table (RUNS, default 3)
# PUZZLE is like 2017d15; LANG one of lunula lunula-c c ocaml clojure bb python pypy js.
set -uo pipefail
HERE=$(cd "$(dirname "$0")" && pwd); ROOT=$(cd "$HERE/../.." && pwd)
LUNULA=${LUNULA:-$ROOT/lunula}; INPUTS=${AOC_INPUTS:-$HOME/projects/advent}
OUT=${OUT:-${TMPDIR:-/tmp}/lunula-aoc}; RUNS=${RUNS:-3}; mkdir -p "$OUT"
export LN_HOME=${LN_HOME:-$ROOT} LN_CACHE=${LN_CACHE:-$OUT/cache}
mode=${1:-check}; shift || true
LANGS="lunula lunula-c c ocaml clojure bb python pypy js"; PUZ=()
while [ $# -gt 0 ]; do case $1 in -l) LANGS=$2; shift 2;; *) PUZ+=("$1"); shift;; esac; done
[ ${#PUZ[@]} = 0 ] && PUZ=($(cd "$HERE" && ls -d 20??d?? | sort))
input() { echo "$INPUTS/${1:0:4}/input/${1:5:2}.txt"; }
build() { # puzzle lang: builds what needs building, prints the command to run it (without the input path)
  local p=$1 l=$2 d=$HERE/$1 o=$OUT/$1; mkdir -p "$o"
  case $l in
    lunula) echo "$LUNULA $ROOT/experiments/aoc/${p:0:4}/d${p:5:2}.lun";;
    lunula-c) "$LUNULA" build "$ROOT/experiments/aoc/${p:0:4}/d${p:5:2}.lun" "$o/lc" >/dev/null 2>&1 && echo "$o/lc";;
    c) [ -f "$d/p.c" ] && gcc -O2 -o "$o/c" "$d/p.c" -lm 2>/dev/null && echo "$o/c";;
    ocaml) [ -f "$d/p.ml" ] && (cd "$o" && cp "$d/p.ml" . && ocamlopt -O3 -o ml p.ml 2>/dev/null || ocamlopt -o ml p.ml) >/dev/null && echo "$o/ml";;
    clojure) [ -f "$d/p.clj" ] && echo "clojure -M $d/p.clj";;
    bb) [ -f "$d/p.clj" ] && echo "bb $d/p.clj";;
    python) [ -f "$d/p.py" ] && echo "python3 $d/p.py";;
    pypy) [ -f "$d/p.py" ] && echo "pypy3 $d/p.py";;
    js) [ -f "$d/p.js" ] && echo "node $d/p.js";;
  esac; }
sum() { (cd "$HERE/$1" 2>/dev/null; timeout 600 $2 "$(input "$1")" 2>/dev/null | md5sum | cut -c1-32); }
if [ "$mode" = check ]; then
  for p in "${PUZ[@]}"; do want=$(sum "$p" "$(build "$p" lunula)")
    for l in $LANGS; do [ $l = lunula ] && continue; cmd=$(build "$p" $l) || { echo "$p $l FAIL(build)"; continue; }
      [ -z "$cmd" ] && continue; got=$(sum "$p" "$cmd"); [ "$got" = "$want" ] && echo "$p $l same" || echo "$p $l DIFF"; done; done
  exit 0; fi
# time: a table of best wall times in ms
printf '| ms |'; for l in $LANGS; do printf ' %s |' $l; done; echo; printf '|---|'; for l in $LANGS; do printf -- '---|'; done; echo
for p in "${PUZ[@]}"; do printf '| %s |' $p; want=$(sum "$p" "$(build "$p" lunula)")
  for l in $LANGS; do cmd=$(build "$p" $l); if [ -z "$cmd" ]; then printf ' |'; continue; fi
    [ "$(sum "$p" "$cmd")" = "$want" ] || { printf ' wrong |'; continue; }
    hyperfine -N -w 1 -r "$RUNS" --export-json "$OUT/t.json" -- "$cmd $(input "$p")" >/dev/null 2>&1 || { printf ' fail |'; continue; }
    printf ' %s |' "$(python3 -c "import json;print(round(min(json.load(open('$OUT/t.json'))['results'][0]['times'])*1000))")"; done; echo; done
