#!/bin/sh
# lunula check (spec/check.md): what it says of tests/check/bad.lun, nothing of ok.lun and lib.lun, and of the
# suites, the libraries and the tools only the five calls the suites make wrong on purpose
cd "$(dirname "$0")/.."
fail() { echo "check: FAIL: $1"; exit 1; }
for b in ./lunula ./lunula-asan; do
  o=$($b check tests/check/ok.lun tests/check/lib.lun 2>&1) && [ -z "$o" ] || fail "$b ok.lun: $o"
  o=$($b check tests/check/bad.lun 2>&1); [ $? = 1 ] || fail "$b bad.lun: status"
  [ "$o" = "$(cat tests/check/bad.out)" ] || { echo "$o" | diff tests/check/bad.out -; fail "$b bad.lun"; }
done
./lunula check tests/check/ok.lun tests/check/bad.lun >/dev/null 2>&1; [ $? = 1 ] || fail "status of several files"
./lunula check >/dev/null 2>&1; [ $? = 2 ] || fail "status with no file"
o=$(./lunula check tests/*.lun tests/lib/*.lun tests/std/*.lun lib/std/*.lun tools/*.lun aoc/*.lun bench/*.lun 2>&1 | sed 's/:[0-9]*:/:/')
[ "$o" = "tests/batteries.lun: %ar: no arity takes 3 arguments
tests/effects.lun: big: expected 1 arguments, got 0
tests/implicit.lun: greet: expected 1 arguments, got 0
tests/native.lun: va: expected 1+ arguments, got 0
tests/native.lun: mb: no arity takes 4 arguments" ] || fail "the suites: $o"
echo "check: ok"
