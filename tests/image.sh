#!/bin/sh
# A program saves its image; a fresh process restores it and carries on, a paused program included.
set -e
cd "$(dirname "$0")/.."
d=$(mktemp -d); b=${1:-./lunula}
$b -e "(defop ask [q]) (def counter (ref 0)) (def table (into [] (range 10))) (defn bump [] (swap! counter inc))
 (defn total [] (reduce + 0 table)) (defmacro twice [x] \`(do ~x ~x)) (defn asking [] (+ 1 (ask :n)))
 (def paused (handle (+ 100 (ask :x)) (ask [q] k k))) (bump) (bump) (io :write-file \"$d/app.img\" (image))" >/dev/null
got=$($b -e "(restore-image (io :read-file \"$d/app.img\")) (twice (bump)) (println io [@counter (total) (handle (asking) (ask [q] k (k 41))) (paused 5)])" | head -1)
rm -rf "$d"
[ "$got" = "[4 45 42 105]" ] || { echo "image: got $got"; exit 1; }
echo "image: ok"
