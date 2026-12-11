#!/bin/sh
# lunula test: runs (test expr expected) forms past failures, reports file:line, and --accept fills them in.
set -e
cd "$(dirname "$0")/.."
d=$(mktemp -d); trap 'rm -rf "$d"' EXIT
printf '(test (+ 1 2) 3)\n(test (+ 1 2) 4)\n(test (* 6 7))\n(test (nth [] 1))\n(*println* "said")\n(defn sq [x] (* x x))\n(test (sq 9)\n      81)\n(test [(sq 2)] [5])\n' > "$d/t_test.lun"
printf '(test 1 1)\n(let [x 2] (test (* x x) 4))\n(defn f [x] (test (inc x) 2))\n(f 1)\n' > "$d/good_test.lun"
printf '(test 1 1)\n(+ 1 :oops)\n(test 2 2)\n' > "$d/stops_test.lun"
printf '(raise :never-run)\n' > "$d/helper.lun"
out=$(./lunula test "$d" 2>&1) && { echo "test: should fail"; exit 1; }
for want in "t_test.lun:2: (test (+ 1 2) 4)" "  got  3" "t_test.lun:3: (test (* 6 7))" "no expected value; got 42" "t_test.lun:4:" "got (raises :range)" "t_test.lun:9:" "t_test.lun printed:" "said" "stops_test.lun: an error stopped the file" \
  "3 files, 10 tests: 6 passed, 2 failed, 2 to fill in, 1 did not run, 1 file stopped by an error"; do
  case "$out" in *"$want"*) ;; *) echo "test: missing: $want"; echo "$out"; exit 1;; esac; done
case "$out" in *never-run*|*"good_test.lun printed"*) echo "test: ran a non-test file or showed a passing file's output"; echo "$out"; exit 1;; esac
rm "$d/stops_test.lun"
./lunula test --accept "$d" 2>/dev/null
grep -q "(test (+ 1 2) 4)" "$d/t_test.lun" && grep -q "(test (\* 6 7) 42)" "$d/t_test.lun" || { echo "test: --accept should fill in only what is missing"; cat "$d/t_test.lun"; exit 1; }
./lunula test --accept-all "$d" 2>/dev/null || { echo "test: --accept-all should succeed"; exit 1; }
want='(test (+ 1 2) 3)
(test (+ 1 2) 3)
(test (* 6 7) 42)
(test (nth [] 1) (raises :range))
(*println* "said")
(defn sq [x] (* x x))
(test (sq 9)
      81)
(test [(sq 2)] [4])'
[ "$(cat "$d/t_test.lun")" = "$want" ] || { echo "test: --accept wrote"; cat "$d/t_test.lun"; exit 1; }
./lunula test "$d/t_test.lun" 2>/dev/null || { echo "test: accepted file should pass"; exit 1; }
printf '(test (symbol "1/2"))\n(test "a\\"b")\n' > "$d/r_test.lun"; ./lunula test --accept "$d/r_test.lun" 2>/dev/null
[ "$(cat "$d/r_test.lun")" = '(test (symbol "1/2"))
(test "a\"b" "a\"b")' ] || { echo "test: --accept wrote a value that does not read back"; cat "$d/r_test.lun"; exit 1; }
[ "$(./lunula -e '(test (+ 1 1) 2) (test (+ 1 1) 3) :not-reached' 2>&1 | head -1)" = "error: test failed: (+ 1 1)" ] || { echo "test: a plain run stops at a failing test"; exit 1; }
cat > "$d/e_test.lun" <<'E'
(def k 4)
(test (* 2 2) k)
(let [z 3] (test 4 (+ z 1)))
(test {:a [4]} {:a [k]})
(test (map inc [1 2]) (list 2 3))
(test (list 1 2) (1 2))
(test (list 'nope 'k) (nope k))
(test 'nope2 nope2)
(test (nth [] 1) (raises :range))
(test '(defn h [a] (let 3)) (defn h [a] (let 3)))
(test "x" (*slurp* "/dev/null/../x"))
(defn g [*ask*] (test 3 (*ask* 2)))
(g inc)
E
sed -i "s|/dev/null/../x|$d/x|" "$d/e_test.lun"; printf x > "$d/x"
./lunula test "$d/e_test.lun" 2>"$d/err" && ./lunula check "$d/e_test.lun" || { echo "test: an expected value that is an expression, or as printed"; cat "$d/err"; exit 1; }
printf '(test 5 (+ 1 3))\n(test 5 (nope3 1))\n(test (nth [] 1) (nth [] 1))\n' > "$d/f_test.lun"; out=$(./lunula test "$d/f_test.lun" 2>&1) && { echo "test: wrong expressions passed"; exit 1; }
for want in "want (+ 1 3)" "which is 4" "which is (raises :undefined)" "3 tests: 0 passed, 3 failed"; do case "$out" in *"$want"*) ;; *) echo "test: missing: $want"; echo "$out"; exit 1;; esac; done
./lunula -e '(try (test 1 zzz) (catch e 0)) zzz' >/dev/null 2>&1 && { echo "test: a name in an expected value became defined"; exit 1; }
echo "test: ok"
