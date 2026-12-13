#!/usr/bin/env bash
# bench/prof/mk.sh DIR [COMMIT] [PROG...]: a build of lunula in DIR (of COMMIT; "-", the default, is the working tree)
# with the benchmark programs built by it in DIR/bin. DIR is then what cmp.py and gprof.sh take.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/../.." && pwd); D=$(mkdir -p "$1" && cd "$1" && pwd); C=${2:--}; shift; [ $# -gt 0 ] && shift
[ -f "$ROOT/std.h" ] || make -s -C "$ROOT" std.h   # made, not committed: a fresh checkout has none
if [ "$C" = - ]; then cp "$ROOT"/{lunula.h,lunula_rt.h,std.h} "$D"/; cat "$ROOT"/src/*.c > "$D/lunula.c"   # src/ as it is, made or not
else for f in lunula.c lunula.h lunula_rt.h; do git -C "$ROOT" show "$C:$f" > "$D/$f"; done; cp "$ROOT/std.h" "$D"/; fi
I=; rm -f "$D/prelude.h"; if grep -q '"%image"' "$D/lunula.c"; then I=-DLN_IMG; (cd "$D" && zig cc -std=gnu11 -O0 -fno-sanitize=all -w -o lunula0 lunula.c -lm && ./lunula0 %image > prelude.h && rm lunula0); fi # as make does
(cd "$D" && zig cc -std=gnu11 -O2 -fno-sanitize=all -fomit-frame-pointer -falign-functions=64 -w $I -DLN_CCDEF='"zig cc"' -s -o lunula lunula.c -lm)
export LN_HOME=$D LN_CACHE=$D/cache; mkdir -p "$D/bin" "$D/cache"; chmod 700 "$D/cache"
[ $# = 0 ] && set -- $(cd "$ROOT/bench/aoc" && ls -d 20??d??) empty fib loop trees map sieve $(cd "$ROOT/bench/cliffs" && ls *.lun | sed 's/\.lun$//')
for p in "$@"; do if [ -d "$ROOT/bench/compare/$p" ]; then src=$ROOT/bench/compare/$p/$p.lun; elif [ -f "$ROOT/bench/cliffs/$p.lun" ]; then src=$ROOT/bench/cliffs/$p.lun; else src=$ROOT/experiments/aoc/${p:0:4}/d${p:5:2}.lun; fi
  ( "$D/lunula" build "$src" "$D/bin/$p" >/dev/null 2>&1 || echo "FAIL $p" ) &
  while [ "$(jobs -r | wc -l)" -ge 6 ]; do sleep 0.2; done; done; wait
