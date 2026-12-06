#!/usr/bin/env bash
# bench/prof/leaves.sh DIR prog... : count hand-overs to the interpreter per site in built programs
ROOT=$(cd "$(dirname "$0")/../.." && pwd); D=$(cd $1 && pwd); shift
for p in "$@"; do mkdir -p $D/prof/$p; cd $D/prof/$p
  if [ -d $ROOT/bench/compare/$p ]; then src=$ROOT/bench/compare/$p/$p.lun; inp=; else src=$ROOT/experiments/aoc/${p:0:4}/d${p:5:2}.lun; inp=$HOME/projects/advent/${p:0:4}/input/${p:5:2}.txt; fi
  LN_HOME=$D LN_CACHE=$D/cache LN_CC=true $D/lunula build $src $D/prof/$p/$p >/dev/null 2>&1
  python3 $ROOT/bench/prof/leavecount.py $p.c > lc.c && clang -std=gnu11 -O2 -march=native -w -DLN_AOT -I$D -o lc lc.c $D/lunula.c -lm
  echo "== $p"; ./lc $inp 2>&1 >/dev/null | head -${N:-5}; done
