#!/bin/sh
# lunula --judge fills in and corrects (test expr expected) forms.
set -e
cd "$(dirname "$0")/.."
d=$(mktemp -d); trap 'rm -rf "$d"' EXIT
printf '(test (+ 1 2) 3)\n(test (+ 1 2) 4)\n(test (* 6 7))\n(test (nth [] 1))\n(defn sq [x] (* x x))\n(test (sq 9)\n      81)\n(test [(sq 2)] [5])\n' > "$d/t.lun"
if ./lunula --judge "$d/t.lun" 2>/dev/null; then echo "judge: should report changes"; exit 1; fi
want='(test (+ 1 2) 3)
(test (+ 1 2) 3)
(test (* 6 7) 42)
(test (nth [] 1) (raises :range))
(defn sq [x] (* x x))
(test (sq 9)
      81)
(test [(sq 2)] [4])'
[ "$(cat "$d/t.lun.tested")" = "$want" ] || { echo "judge: got"; cat "$d/t.lun.tested"; exit 1; }
./lunula --judge "$d/t.lun" --accept 2>/dev/null || true
./lunula --judge "$d/t.lun" 2>/dev/null || { echo "judge: accepted file should pass"; exit 1; }
[ "$(./lunula -e '(test (+ 1 1) 2) (test (+ 1 1) 3) :not-reached' 2>&1 | head -1)" = "error: test failed: (+ 1 1)" ] || { echo "judge: a plain run stops at a failing test"; exit 1; }
echo "judge: ok"
