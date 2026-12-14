#!/bin/sh
# lunula nrepl answers nREPL messages the way editors expect.
set -e
cd "$(dirname "$0")/.."
root=$(pwd); d=$(mktemp -d); cd "$d"
"$root/lunula" nrepl 0 > log.txt 2>&1 & pid=$!
trap 'kill $pid 2>/dev/null; rm -rf "$d"' EXIT
i=0; while [ ! -s .nrepl-port ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i+1)); done
got=$(python3 "$root/tools/nrepl_client.py" "$(cat .nrepl-port)" '{"op":"clone","id":"1"}' '{"op":"describe","id":"2"}' \
  '{"op":"eval","id":"3","code":"(def x 41) (*println* \"hi\") (+ x 1)"}' '{"op":"eval","id":"4","code":"(fliter odd? [1])","line":7}' \
  '{"op":"completions","id":"5","prefix":"filt"}' '{"op":"info","id":"6","sym":"filter"}' '{"op":"eval","id":"7","code":"#?(:clj 1 :default 2)"}' '{"op":"nope","id":"8"}' \
  '{"op":"completions","id":"9","prefix":"loo"}' '{"op":"completions","id":"10","prefix":"recu"}')
for want in '"new-session"' '"eval": {}' '"out": "hi' '"value": "42"' 'undefined: fliter' '    7 | (fliter' 'did you mean `filter`' '"eval-error"' '"candidate": "filter"' '"candidate": "loop"' '"candidate": "recur"' 'filter: (filter p c)' '"unknown-op"'; do
  printf '%s\n' "$got" | grep -qF -- "$want" || { echo "nrepl: missing $want in:"; echo "$got"; exit 1; }
done
echo "nrepl: ok"
