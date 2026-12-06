#!/bin/sh
# How a built program starts (PLAN Revision 33). A function compiled as the program starts finds the C its build made by
# a key of its content; one that finds none still runs, as bytecode, and gives the same output, so nothing else shows it.
cd "$(dirname "$0")/.." || exit 1
d=$(mktemp -d); trap 'rm -rf "$d"' EXIT
f="-DLN_VERIFY -DLN_SWITCH -fsanitize=address,undefined -fno-sanitize-recover=undefined"
export ASAN_OPTIONS=detect_leaks=0
fail() { echo "start: FAIL: $1"; exit 1; }
# every function these programs define has its C, and so have nearly all the built-ins they load (LN_NATSTAT=2 names the rest:
# built-ins the runtime itself first asks for as the program runs, which the build never saw)
for t in tests/seq.lun tests/fast.lun bench/sieve.lun; do
  ./lunula build "$t" > "$d/p.c" || fail "$t does not build"
  clang -std=gnu11 -O0 -w $f -o "$d/p" "$d/p.c" lunula-aot.o -lm || fail "$t: C"
  LN_NATSTAT=2 "$d/p" 2>&1 >/dev/null | grep '^native: ' > "$d/s"
  set -- $(tail -1 "$d/s"); [ "$2" -gt 5 ] && [ $(($4-$2)) -le 60 ] || fail "$t: $*"
  for n in $(grep -o '^(defn [^ ]*' "$t" | cut -c7-); do grep -qxF "native: none for $n" "$d/s" && fail "$t: no C for $n"; done
done
echo "start: ok"
