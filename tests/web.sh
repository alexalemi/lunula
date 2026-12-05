#!/bin/sh
# The WebAssembly engine (notebooks, the tour): built and run once, when emcc and node are here. Its C stack is small,
# so a compiler change that grows a recursive frame shows here first (the prelude fails to load).
cd "$(dirname "$0")/.."
command -v emcc >/dev/null 2>&1 && command -v node >/dev/null 2>&1 || { echo "web: skipped (no emcc or node)"; exit 0; }
make -s web/lunula.js >/dev/null 2>&1 || { echo "web: the build failed"; exit 1; }
r=$(node -e "require(process.argv[1])({print:()=>{},printErr:s=>console.error(s)}).then(m=>console.log(m.cwrap('lunula_eval','string',['string'])('(loop [i 0 v []] (if (< i 3) (recur (inc i) (conj v (str/upper-case \"a\"))) v))')))" "$PWD/web/lunula.js" 2>&1)
[ "$r" = '["A" "A" "A"]' ] && echo "web: ok" || { echo "web: FAIL: $r"; exit 1; }
