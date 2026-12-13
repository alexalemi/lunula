#!/bin/sh
set -e
cd "$(dirname "$0")/.."
export ASAN_OPTIONS=detect_leaks=0
# waitall: wait for every background job and fail if any failed (a bare wait returns 0)
waitall() { st=0; for p in $pids; do wait $p || st=1; done; pids=; [ $st = 0 ] || { echo "a background test failed"; exit 1; }; }
cat src/*.c | cmp -s - lunula.c || { echo "lunula.c is not src/*.c joined: edit src/, then make lunula.c"; exit 1; }
for b in ./lunula ./lunula-asan; do $b tests/core.lun; $b tests/notes.lun; $b tests/effects.lun; for t in ideas peg data state freeze import batteries kernel implicit fast generic seq bigint hygiene; do $b tests/$t.lun; done; done
for b in ./lunula ./lunula-asan 'env LN_NOINLINE=1 ./lunula'; do $b tests/inline.lun; done; ./tests/traces.sh
# LN_NOINLINE=2 copies nothing (every call is a call, a fn that let binds is a closure): no suite may be able to tell. Values and errors only: traces differ (tests/traces.sh is not run this way)
for b in ./lunula ./lunula-asan; do for t in core notes effects ideas peg data state freeze import batteries kernel implicit fast generic seq bigint inline hygiene; do LN_NOINLINE=2 $b tests/$t.lun >/dev/null; done; done; LN_NOINLINE=2 ./tests/std.sh >/dev/null; LN_NOINLINE=2 ./tests/guides.sh >/dev/null; LN_NOINLINE=2 LN_EAGER=1 ./lunula -e 1 >/dev/null; echo "noinline 2: ok"
LN_NOINPLACE=1 ./lunula tests/kernel.lun; LN_NOINPLACE=1 ./lunula tests/state.lun; LN_EAGER=1 ./lunula -e 1 >/dev/null
# vms-test with the leak check on: closing a VM frees all of it. vms-fast counts the bytes in use, and glibc counts in them the
# freed blocks each thread keeps for itself (tcache), which fill over hundreds of VMs: without them the count is exact
./embed-test; ASAN_OPTIONS=detect_leaks=1 ./vms-test; GLIBC_TUNABLES=glibc.malloc.tcache_count=0 ./vms-fast; ./vms-tsan
./tests/nrepl.sh; ./tests/test.sh; ./tests/host.sh; ./tests/notebook.sh; python3 tests/notebook-live.py 40; ./tests/std.sh; ./tests/guides.sh; ./tests/fmt.sh; ./tests/treesitter.sh; ./tests/check.sh; ./tests/update.sh; ./tests/repl.sh; ./tests/web.sh
./lunula --help | grep -q 'lunula notebook' && ./lunula -h | grep -q 'environment:' && echo 'help: ok' || { echo 'help: FAIL'; exit 1; }
for s in ${SEEDS:-1 2 3 4}; do python3 tests/thaw.py $s 300 & pids="$pids $!"; done; waitall
for s in ${SEEDS:-1 2 3 4 5 6}; do python3 tests/fuzz.py $s 400; done
for s in 1 2 3; do python3 tests/maps.py $s; done
for s in 1 2 3; do python3 tests/versions.py $s; done
for s in ${SEEDS:-1 2 3 4}; do python3 tests/effects.py $s 400; done
for s in ${SEEDS:-1 2}; do python3 tests/kernel_fuzz.py $s 200 & pids="$pids $!"; done; LN=lunula-asan python3 tests/kernel_fuzz.py 3 60 & pids="$pids $!"; waitall
for s in ${SEEDS:-1 2 3 4}; do python3 tests/inline.py $s 400; done
LN_NOINLINE=2 python3 tests/fuzz.py 7 200; LN_NOINLINE=2 python3 tests/effects.py 7 200; LN_NOINLINE=2 python3 tests/thaw.py 7 150
for s in ${SEEDS:-1 2 3 4}; do python3 tests/table.py $s 300; done
export LN_CACHE=${LN_CACHE:-$(mktemp -d)}
for b in ./lunula ./lunula-asan; do $b tests/c.lun; done
# six at a time: each is a C compiler at work on a whole program, with the sanitizers
par() { pids="$pids $!"; np=$((np+1)); [ $np -lt 6 ] || { waitall; np=0; }; }; np=0
for t in effects ideas native state freeze fast core data batteries seq generic inline; do tests/native tests/$t.lun & par; done; LN_NOFAST=1 tests/native tests/fast.lun & par; LN_EAGER=1 tests/native tests/native.lun & par; for t in core seq inline; do LN_NOINLINE=2 tests/native tests/$t.lun >/dev/null & par; done; waitall
# LN_DIGESTS: the same program gives the same lines twice, and a function that holds a handler's label as a constant has a digest (the notebook tool makes such)
LN_DIGESTS="$LN_CACHE/d1" ./lunula tests/data.lun >/dev/null; LN_DIGESTS="$LN_CACHE/d2" ./lunula tests/data.lun >/dev/null; [ -s "$LN_CACHE/d1" ] && cmp -s "$LN_CACHE/d1" "$LN_CACHE/d2" && LN_DIGESTS="$LN_CACHE/d3" ./lunula notebook notebooks/example.lun -o "$LN_CACHE/nb.html" >/dev/null && echo "digests: ok" || { echo "digests: FAIL"; exit 1; }
./lunula build tests/c.lun "$LN_CACHE/c" && LN_CACHE=$LN_CACHE/none "$LN_CACHE/c"
./lunula build tests/cimport/main.lun "$LN_CACHE/ci" && (cd / && "$LN_CACHE/ci") | tr '\n' ' ' | grep -q "c-import top c-import: 2 {:status 3} {:dir 1} 4" && ./lunula tests/cimport/err.lun 2>&1 | grep -q "line 4 of lib.lun" && echo "c-import: ok" || { echo "c-import FAILED"; exit 1; }
for s in ${SEEDS:-1 2 3 4}; do python3 tests/native.py $s 25 & pids="$pids $!"; done; waitall
for s in ${SEEDS:-1 2 3 4}; do python3 tests/fast.py $s 40 & pids="$pids $!"; done; waitall
for s in ${SEEDS:-1 2 3 4}; do python3 tests/bigint.py $s 300 & pids="$pids $!"; done; waitall
./tests/start.sh
./tests/aoc.sh
