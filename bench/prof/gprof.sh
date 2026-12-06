#!/usr/bin/env bash
# bench/prof/gprof.sh DIR PROG [LINES]: a flat gprof profile of PROG as `lunula build` makes it (DIR from mk.sh): the
# emitted C and the runtime compiled with clang -O2 -march=native -pg (gcc -O2 does not vectorize and misleads; CC and
# CFLAGS override). The sampled seconds leave out time in the kernel (page faults): see /usr/bin/time for that.
# The C is left in DIR/prof/PROG/PROG.c, to read or to edit by hand for an upper bound.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd); D=$(cd "$1" && pwd); p=$2; n=${3:-16}
mkdir -p "$D/prof/$p"; cd "$D/prof/$p"
if [ -d "$ROOT/bench/compare/$p" ]; then src=$ROOT/bench/compare/$p/$p.lun; inp=; else src=$ROOT/experiments/aoc/${p:0:4}/d${p:5:2}.lun; inp=${AOC_INPUTS:-$HOME/projects/advent}/${p:0:4}/input/${p:5:2}.txt; fi
LN_HOME=$D LN_CACHE=$D/cache LN_CC=true "$D/lunula" build "$src" "$D/prof/$p/$p" >/dev/null 2>&1   # only the C: $p.c
${CC:-clang} -std=gnu11 -O2 ${CFLAGS:--march=native} -pg -g -fno-omit-frame-pointer -w -DLN_AOT -I"$D" -o "$p.pg" "$p.c" "$D/lunula.c" -lm
./"$p.pg" $inp >/dev/null; gprof -b -p "./$p.pg" gmon.out 2>/dev/null | sed -n "4,$((n+5))p" | cut -c1-100
