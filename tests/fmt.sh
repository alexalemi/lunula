#!/bin/sh
# lunula fmt: the layout rules on a sample, stdin errors giving the text back, --check, that formatting the
# repository's own sources twice changes nothing the second time, and that they are formatted (and never what they read as: fmt checks that itself).
cd "$(dirname "$0")/.."; d=$(mktemp -d); trap 'rm -rf "$d"' EXIT; bad=0
printf '(defn   foo [x y]\n(let [a (+ x\n1)\n      b 2]\n     (when ( > a b )\n  (*println* "hi"  a)\n     )))\n\n\n\n(def m {:a 1\n   :b   2})\n(foo 1\n  2)(foo 3 4) ; note   \n(cond (= 1 2) :a\n    :else :b)\n(if x 1\n      2)\n'"'"'(1 2\n3)\n(defn s [] "one\n   two  \nthree")\n(g #tag\n x #(+ %% 1) @y)\n(loop [i 0]\n(if (< i 3)\n(recur (+ i 1))\ni))\n(dotimes [i 3]\n(*println* i))\n' > "$d/a.lun"
want='(defn   foo [x y]
  (let [a (+ x
             1)
        b 2]
    (when (> a b)
      (*println* "hi"  a))))

(def m {:a 1
        :b   2})
(foo 1
     2) (foo 3 4) ; note
(cond (= 1 2) :a
      :else :b)
(if x 1
  2)
'"'"'(1 2
  3)
(defn s [] "one
   two  
three")
(g #tag
   x #(+ % 1) @y)
(loop [i 0]
  (if (< i 3)
    (recur (+ i 1))
    i))
(dotimes [i 3]
  (*println* i))'
got=$(./lunula fmt < "$d/a.lun"); [ "$got" = "$want" ] || { echo "fmt: the sample:"; printf '%s\n' "$got" | diff - "$(printf '%s' "$want" > "$d/w"; echo "$d/w")"; bad=1; }
s='(def s "a


b")
(f "x

")'; [ "$(printf '%s\n' "$s" | ./lunula fmt)" = "$s" ] || { echo "fmt: blank lines inside a string should stay"; bad=1; }
[ "$(printf '(a' | ./lunula fmt 2>/dev/null)" = "(a" ] || { echo "fmt: an error should give the text back"; bad=1; }
cp "$d/a.lun" "$d/b.lun"; ./lunula fmt --check "$d/b.lun" >/dev/null && { echo "fmt: --check should exit 1 for a file it would change"; bad=1; }
cmp -s "$d/a.lun" "$d/b.lun" || { echo "fmt: --check changed the file"; bad=1; }
./lunula fmt "$d/b.lun" >/dev/null; ./lunula fmt --check "$d/b.lun" >/dev/null || { echo "fmt: a formatted file should pass --check"; bad=1; }
for f in $(git ls-files '*.lun'); do o="$d/$(echo "$f" | tr / _)"; ./lunula fmt < "$f" > "$o" 2>"$d/err" || { echo "fmt: $f: $(cat "$d/err")"; bad=1; continue; }
  ./lunula fmt < "$o" | cmp -s - "$o" || { echo "fmt: formatting $f twice changes it"; bad=1; }; done
u=$(git ls-files '*.lun' | xargs ./lunula fmt --check 2>&1) || { echo "fmt: not formatted (run lunula fmt on them):"; echo "$u"; bad=1; }
[ $bad = 0 ] && echo "fmt: ok"; exit $bad
