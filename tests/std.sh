#!/bin/sh
# The standard library's tests (tests/std/*_test.lun), through lunula --test; with ./lunula-asan too when it is built.
set -e
cd "$(dirname "$0")/.."
export ASAN_OPTIONS=${ASAN_OPTIONS:-detect_leaks=0}
for b in ./lunula ./lunula-asan; do
  [ -x "$b" ] || continue
  "$b" --test tests/std 2>/dev/null || { echo "std ($b): FAIL"; exit 1; }
done
echo "std: ok"
