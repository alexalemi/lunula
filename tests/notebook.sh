#!/bin/sh
# lunula notebook: build notebooks/example.lun and look for its outputs; then serve a directory briefly.
set -e
cd "$(dirname "$0")/.."
d=$(mktemp -d); trap 'rm -rf "$d"' EXIT
./lunula notebook notebooks/example.lun -o "$d/ex.html" >/dev/null
f="$d/ex.html"; bad=0
want() { grep -qF -- "$1" "$f" || { echo "notebook: missing $1"; bad=1; }; }
want '<title>Moons, a Lunula notebook</title>'
want '<h2 id="tables">Tables</h2>'
want '<td>Jupiter</td>'                                  # a vector of maps is a table
want '<td class=n>1737.4</td>'
want '<span class="v">[&quot;Moon&quot; &quot;Io&quot; &quot;Titan&quot;]</span>'   # a value
want '<span class="p">measuring 4 moons</span>'          # printed output
want '<span class="v">7487.1</span>'
want '<span class="e">+: not a number: :two [:type]</span>'   # an error stays in its cell
want '<span class="v">2</span>'                          # state
want '<span class="v">[0 10 20 :done]</span>'            # a paused program
want '<div class="html"><p style='                       # #html
want '<div class="cell hide-code"><details>'
want '<div class="cell hide-result">'
if grep -qF 'a single-; comment' "$f"; then echo "notebook: a single-; comment was shown"; bad=1; fi
if [ -f web/lunula.js ]; then want 'id="engine"'; fi
# dictionaries: in key order, no table when the keys are not names, over several lines when long
printf ';; # D\n{10 :a 9 #{3 1 2}}\n\n[{2 0 1 5} {2 3 1 4}]\n\n(into {} (map (fn [i] [[i 0] (str "value " i)]) (range 9)))\n' > "$d/d.lun"
./lunula notebook "$d/d.lun" -o "$d/d.html" >/dev/null; f="$d/d.html"
want '<span class="v">{9 #{1 2 3}, 10 :a}</span>'
want '<span class="v">[{1 5, 2 0} {1 4, 2 3}]</span>'
want '<span class="v lay">{[0 0] &quot;value 0&quot;'
want '   [8 0] &quot;value 8&quot;}</span>'
# percent cells
printf ';; # P\n;; %%%%\n(def a 1)\n; kept\n(+ a 1)\n;; %%%% two\n(*println* "hi")\n[a]\n' > "$d/p.lun"
./lunula notebook "$d/p.lun" -o "$d/p.html" >/dev/null; f="$d/p.html"
want '; kept'
want '<span class="v">2</span>'
want '<span class="p">hi</span>'
want '<span class="v">[1]</span>'
# a def shows its value; nil shows nothing
printf ';; # D\n(def x (+ 1 2))\n(defn f [] 1)\n' > "$d/d.lun"
./lunula notebook "$d/d.lun" -o "$d/d.html" >/dev/null; f="$d/d.html"
want '<output aria-live="polite"><span class="v">3</span></output>'
want '<output aria-live="polite"></output>'
# snapshot tests show verdicts; code is highlighted
printf ';; # T\n(defn sq [x] (* x x)) ; c\n(test (sq 3) 9)\n(test (sq 3) 10)\n(test (sq -2))\n' > "$d/t.lun"
./lunula notebook "$d/t.lun" -o "$d/t.html" >/dev/null; f="$d/t.html"
want '<pre class="judge pass"><span class="mark">✓</span> (sq 3)</pre>'
want 'got      9'
want 'not recorded yet: 4'
want 'Tests: 1 passed, 1 failed, 1 not recorded yet.'
want '<span class="hf">defn</span> <span class="hd">sq</span>'
want '<span class="hc">; c</span>'
if grep -qF 'FAIL (sq 3)' "$f"; then echo "notebook: a test printed FAIL into the page"; bad=1; fi
# a lone ; at the end hides the value, not what was printed
printf ';; # Q\n(do (*println* "hi") 5) ;\n(+ 3 4) ; note;\n' > "$d/q.lun"
./lunula notebook "$d/q.lun" -o "$d/q.html" >/dev/null; f="$d/q.html"
want '<output aria-live="polite"><span class="p">hi</span>
</output>'
want '<span class="v">7</span>'
# relative paths are next to the notebook, built from anywhere; the files read go into the page for re-runs
mkdir -p "$d/rel/sub"; printf 'hello' > "$d/rel/sub/data.txt"; printf ';; # R\n(*slurp* "sub/data.txt")\n' > "$d/rel/r.lun"
(cd / && "$OLDPWD/lunula" notebook "$d/rel/r.lun" -o "$d/r.html" >/dev/null); f="$d/r.html"
want '<span class="v">&quot;hello&quot;</span>'
if [ -f web/lunula.js ]; then want '(*spit* &quot;sub/data.txt&quot; &quot;hello&quot;)'; want '(*mkdir* &quot;sub&quot;)'; fi
# live: a directory, switching to the file saved last
mkdir "$d/nb"; cp "$d/p.lun" "$d/nb/"
port=$((20000 + $$ % 20000))
./lunula notebook "$d/nb" --serve $port >/dev/null 2>&1 & pid=$!
ok=0; for i in $(seq 1 80); do if curl -sf "http://127.0.0.1:$port/version" >/dev/null 2>&1; then ok=1; break; fi; sleep 0.1; done
[ $ok = 1 ] || { echo "notebook: --serve did not start"; kill $pid; exit 1; }
v1=$(curl -sf "http://127.0.0.1:$port/version")
curl -sf "http://127.0.0.1:$port/" | grep -qF '<title>P</title>' || { echo "notebook: --serve page"; bad=1; }
sleep 1; printf ';; # Q\n(+ 40 2)\n' > "$d/nb/q.lun"
v2=$(curl -sf "http://127.0.0.1:$port/version")
[ "$v1" != "$v2" ] || { echo "notebook: --serve did not rebuild"; bad=1; }
curl -sf "http://127.0.0.1:$port/" | grep -qF '<span class="v">42</span>' || { echo "notebook: --serve did not switch files"; bad=1; }
[ "$(curl -s -o /dev/null -w '%{http_code}' "http://127.0.0.1:$port/x")" = 404 ] || { echo "notebook: --serve 404"; bad=1; }
kill $pid; wait $pid 2>/dev/null || true
[ $bad = 0 ] && echo "notebook: ok"
