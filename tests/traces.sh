#!/bin/sh
# An error's trace names the functions and lines of the program as written: a function copied into its callers
# (LN_NOINLINE=1 turns the copies off) shows as the call it stands for, interpreted and built.
cd "$(dirname "$0")/traces" || exit 1
d=$(mktemp -d); trap 'rm -rf "$d"' EXIT
export LN_CACHE="$d/cache"
for f in t*.lun; do
  LN_NOINLINE=1 ../../lunula "$f" > "$d/want" 2>&1
  ../../lunula "$f" > "$d/got" 2>&1
  grep -q '^error: ' "$d/want" || { echo "traces: FAIL $f raised nothing"; cat "$d/want"; exit 1; }
  cmp -s "$d/want" "$d/got" || { echo "traces: FAIL $f"; diff "$d/want" "$d/got"; exit 1; }
done
for f in t2.lun t9.lun t12.lun t17.lun t18.lun; do
  LN_NOINLINE=1 ../../lunula "$f" > "$d/want" 2>&1
  ../../lunula build "$f" "$d/p" > /dev/null 2>&1 || { echo "traces: FAIL building $f"; exit 1; }
  "$d/p" > "$d/got" 2>&1
  cmp -s "$d/want" "$d/got" || { echo "traces: FAIL $f built"; diff "$d/want" "$d/got"; exit 1; }
done
echo "traces: ok"
