#!/bin/sh
set -e
cd "$(dirname "$0")/.."
export ASAN_OPTIONS=detect_leaks=0
for b in ./lunula ./lunula-asan; do $b tests/core.lun; $b tests/notes.lun; $b tests/effects.lun; $b tests/vars.lun; for t in ideas peg data world freeze import batteries; do $b tests/$t.lun; $b -O tests/$t.lun; done; $b -O tests/vars.lun; $b -O tests/core.lun; $b -O tests/effects.lun; done
./embed-test
./tests/image.sh; ./tests/image.sh ./lunula-asan; ./tests/nrepl.sh; ./tests/judge.sh; ./tests/notebook.sh; ./tests/std.sh; ./tests/guides.sh
./lunula --help | grep -q -- '--notebook' && ./lunula -h | grep -q 'environment:' && echo 'help: ok' || { echo 'help: FAIL'; exit 1; }
for s in ${SEEDS:-1 2 3 4}; do python3 tests/thaw.py $s 300 & done; wait
for s in ${SEEDS:-1 2 3 4 5 6}; do python3 tests/fuzz.py $s 400; done
for s in 1 2 3; do python3 tests/maps.py $s; done
for s in 1 2 3; do python3 tests/versions.py $s; done
for s in ${SEEDS:-1 2 3 4}; do python3 tests/effects.py $s 400; done
for s in ${SEEDS:-1 2 3 4 5 6}; do python3 tests/vars.py $s 300; done
for s in ${SEEDS:-1 2 3 4}; do python3 tests/inline.py $s 400; done
for s in ${SEEDS:-1 2 3 4}; do python3 tests/table.py $s 300; done
export LN_CACHE=${LN_CACHE:-$(mktemp -d)}
for b in ./lunula ./lunula-asan; do $b tests/c.lun; done
for t in effects vars ideas native world freeze; do tests/native tests/$t.lun & done; wait
./lunula -c tests/c.lun "$LN_CACHE/c" && LN_CACHE=$LN_CACHE/none "$LN_CACHE/c"
for s in ${SEEDS:-1 2 3 4}; do python3 tests/native.py $s 25 & done; wait
for s in ${SEEDS:-1 2}; do python3 tests/vars.py $s 60 tests/native; python3 tests/effects.py $s 60 tests/native; done
./tests/aoc.sh
