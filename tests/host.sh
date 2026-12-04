#!/bin/sh
# The host is the outermost answer to the names in earmuffs: what sees it, what does not, the hints for the old names,
# and host names carried through freeze and thaw.
cd "$(dirname "$0")/.."; d=$(mktemp -d); trap 'rm -rf "$d"' EXIT; bad=0
want() { case "$2" in *"$3"*) ;; *) echo "host: $1: want [$3] in [$2]"; bad=1;; esac; }
printf '(*println* "top" *args*)\n(defn main [] (*println* "main" (*getenv* "LN_HOST_T")))\n' > "$d/p.lun"
want "a file's top level and main" "$(LN_HOST_T=v ./lunula "$d/p.lun" a b)" 'top ["a" "b"]
main v'
printf '(*println* "lib")\n(defn f [] 1)\n' > "$d/lib.lun"; printf '(import "lib.lun" :as l)\n' > "$d/u.lun"
want "a library's top level" "$(./lunula "$d/u.lun" 2>&1)" "*println* is not given here"
want "eval, inside the host" "$(./lunula -e "(eval '(*println* 1))" 2>&1)" "1"
want "println" "$(./lunula -e '(println 1)' 2>&1)" "the host gives it as *println*"
want "read-file" "$(./lunula -e '(read-file "x")' 2>&1)" "use *slurp*"
want "*io*" "$(./lunula -e '(defn f [] (*io* :write 1)) (f)' 2>&1)" "the host gives each thing by its own name"
want "a raw question is not a name" "$(./lunula -e '(*write* "x")' 2>&1)" "*write* is not given here"
want "a host question's arity" "$(./lunula -e '(*now* 1)' 2>&1)" "*now*: expected 0 arguments"
(cd "$d" && "$OLDPWD/lunula" -e '(*spit* "f.bin" (freeze [(fn [] (*getenv* "LN_HOST_T")) (fn [] (*println* "p") 1)])) 0' >/dev/null)
want "host names thawed" "$(cd "$d" && LN_HOST_T=w "$OLDPWD/lunula" -e '(let [[a b] (thaw (*slurp* "f.bin"))] [(a) (b)])')" 'p
["w" 1]'
printf '(defn f [x]\n  (+ x nil))\n(defn g [x] (+ 1 (f x)))\n(defn main []\n  (+ 1 (g 1)))\n' > "$d/tr.lun"
want "a runtime error's lines" "$(./lunula "$d/tr.lun" 2>&1)" '    2 |   (+ x nil))
  in f, line 2
  called from g, line 3
  called from main, line 5'
printf '(defn f [n] (*println* "f" n) n)\n(def f (memoize f))\n(f 2)\n(f 2)\n' > "$d/mi.lun"
want "memoize of a fn that takes *names*" "$(./lunula "$d/mi.lun" 2>&1)" 'f 2'
printf '(defn fib [n] (*println* n) (if (< n 2) n (+ (fib (- n 1)) (fib (- n 2)))))\n(def fib (memoize fib))\n(*println* :r (fib 5))\n' > "$d/mr.lun"
want "memoize of a recursive fn that takes *names*" "$(./lunula "$d/mr.lun" 2>&1)" ':r 5'
want "-e prints no nil" "$(./lunula -e '(*println* 1)' 2>&1)" '1'
[ "$(./lunula -e '(*println* 1)' 2>&1)" = 1 ] || { echo "host: -e printed more than 1"; bad=1; }
want "#t" "$(./lunula -e '#t' 2>&1)" "write true"
want "dotted pair" "$(./lunula -e "'(1 . 2)" 2>&1)" "there are no dotted pairs"
want "integer literal" "$(./lunula -e '[99999999999999999999 0x1ffffffffffffffff (type 123456789012345678901234567890)]' 2>&1)" "[99999999999999999999 36893488147419103231 :int]"
want "a Scheme name" "$(./lunula -e '(quotient 7 2)' 2>&1)" "use quot"
[ $bad = 0 ] && echo "host: ok"; exit $bad
