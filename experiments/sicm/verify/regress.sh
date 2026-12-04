#!/bin/bash
# Run every chapter's tests, dump each chapter's symbolic results, and check them with sympy.
# Usage: experiments/sicm/verify/regress.sh [lunula binary]   (needs python3 with sympy; scipy for the numeric checkers)
D=$(cd "$(dirname "$0")/.." && pwd); L=${1:-$D/../../lunula}; T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
export LN_CACHE=${LN_CACHE:-$T/cache}; mkdir -p "$LN_CACHE"; chmod 700 "$LN_CACHE"
cd "$D" || exit 1
"$L" --test basics.lun ch1.lun ch2.lun ch3.lun ch4.lun ch5.lun ch6.lun ch7.lun 2>&1 | tail -1
for c in 1 2 3 5 6 7; do
  SICM_PY=$T/ch$c.py.txt "$L" ch$c.lun > /dev/null 2>&1
  printf "sympy ch$c: "; (cd "$D/verify" && python3 -I verify_ch$c.py "$T/ch$c.py.txt" 2>&1 | tail -1)
done
