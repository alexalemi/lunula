#!/bin/sh
# How programs start (PLAN Revision 33): the prelude is not read but for a few forms (an index says where everything is);
# its functions come compiled, from an image in the binary; a built program's own functions find the C its build made by
# a key of their content. Whatever misses still runs (read, compiled from text, as bytecode) and gives the same output, so
# only the counters show it: LN_IMGSTAT and LN_NATSTAT.
cd "$(dirname "$0")/.." || exit 1
d=$(mktemp -d); trap 'rm -rf "$d"' EXIT
f="-DLN_VERIFY -DLN_SWITCH -fsanitize=address,undefined -fno-sanitize-recover=undefined"
export ASAN_OPTIONS=detect_leaks=0
fail() { echo "start: FAIL: $1"; exit 1; }
# the functions the compiler copies into callers are compiled from text (their analysis is the template); no other built-in is
tm='^image: (reduce|map|filter|remove|into|vec|keep|mapcat|%mapcat1|sum|some|every\?|inc|dec|zero\?|pos\?|neg\?|even\?|odd\?) compiled from text$'
textonly() { grep '^image: [^ ]* compiled from text$' "$1" | grep -Ev "$tm" | head -3; }
# the interpreter: built-ins come from the image; with LN_IMGCHECK each is also compiled from text and must be the same;
# LN_NOIMG=1 (no image) gives the same output and the same traces
for t in seq core batteries; do
  LN_IMGSTAT=2 ./lunula tests/$t.lun > "$d/o1" 2> "$d/s" || fail "$t"
  grep -Eq '^image: [1-9][0-9]+ built-ins from the image.*the prelude by its index$' "$d/s" || fail "$t: the image is not in use: $(tail -1 "$d/s")"
  [ -z "$(textonly "$d/s")" ] || fail "$t: from text: $(textonly "$d/s")"
  LN_NOIMG=1 LN_IMGSTAT=1 ./lunula tests/$t.lun > "$d/o2" 2> "$d/s" || fail "$t without the image"
  grep -q '^image: 0 built-ins from the image.*the prelude read whole$' "$d/s" && cmp -s "$d/o1" "$d/o2" || fail "$t: differs without the image"
  LN_IMGCHECK=1 ./lunula tests/$t.lun > "$d/o2" 2> "$d/s" && cmp -s "$d/o1" "$d/o2" || fail "$t: LN_IMGCHECK: $(tail -1 "$d/s")"
done
LN_IMGCHECK=1 ./lunula-asan tests/data.lun > /dev/null 2> "$d/s" || fail "data, checked build: LN_IMGCHECK: $(tail -1 "$d/s")"
LN_NOIMG=1 ./tests/traces.sh > /dev/null || fail "traces differ without the image"
# every built-in in the image reads back as its text compiles (LN_IMGCHECK=2: all of them, in the order of the globals)
LN_IMGSTAT=1 LN_IMGCHECK=2 ./lunula -e 1 > /dev/null 2> "$d/s" || fail "LN_IMGCHECK=2: $(tail -1 "$d/s")"
grep -Eq '^image: [1-9][0-9]+ entries read back as their text compiles' "$d/s" || fail "LN_IMGCHECK=2: $(tail -1 "$d/s")"
# built programs: every function that can be C has its C, and the built-ins come from the program's image
for t in tests/seq.lun bench/sieve.lun tests/fast.lun; do
  ./lunula build "$t" > "$d/p.c" || fail "$t does not build"
  clang -std=gnu11 -O0 -w $f -o "$d/p" "$d/p.c" lunula-aot.o -lm || fail "$t: C"
  LN_NATSTAT=2 LN_IMGSTAT=2 "$d/p" > "$d/o1" 2> "$d/s" || fail "$t built"
  set -- $(grep '^native: .* found their C' "$d/s"); [ "$2" -gt 5 ] || fail "$t: $*"
  for n in $(grep -o '^(defn [^ ]*' "$t" | cut -c7-); do grep -qxF "native: none for $n" "$d/s" && fail "$t: no C for $n"; done
  case $t in tests/fast.lun) ;; # it defines methods as it runs: the built-ins behind defmethod are first named then
  *) [ "$2" = "$4" ] || fail "$t: $*"; [ -z "$(textonly "$d/s")" ] || fail "$t built: from text: $(textonly "$d/s")";; esac
  grep -Eq '^image: [1-9][0-9]* built-ins from the image.*the prelude by its index$' "$d/s" || fail "$t built: the image is not in use: $(tail -1 "$d/s")"
  LN_EAGER=1 "$d/p" > "$d/o2" 2>/dev/null && cmp -s "$d/o1" "$d/o2" || fail "$t built: differs with LN_EAGER"
  LN_NOIMG=1 "$d/p" > "$d/o2" 2>/dev/null && cmp -s "$d/o1" "$d/o2" || fail "$t built: differs without the image"
  LN_IMGCHECK=1 "$d/p" > "$d/o2" 2> "$d/s" && cmp -s "$d/o1" "$d/o2" || fail "$t built: LN_IMGCHECK: $(tail -1 "$d/s")"
done
# what compiling a built-in leaves besides the function, the image leaves too: the same built-ins are loaded and the
# next (gensym) has the same number, interpreted and built, with the image and without
for t in seq core batteries; do
  { cat tests/$t.lun; echo; echo '(*println* (gensym) (macroexpand (quote (when-let [x 1] x))))'; } > "$d/g.lun"
  LN_IMGSTAT=1 ./lunula "$d/g.lun" > "$d/o1" 2> "$d/s" || fail "$t and gensym"
  set -- $(grep '^image: ' "$d/s"); n=$(($2+$9))
  LN_NOIMG=1 LN_IMGSTAT=1 ./lunula "$d/g.lun" > "$d/o2" 2> "$d/s" && cmp -s "$d/o1" "$d/o2" || fail "$t: gensym differs without the image: $(tail -1 "$d/o1") $(tail -1 "$d/o2")"
  set -- $(grep '^image: ' "$d/s"); [ "$n" = "$9" ] || fail "$t: $n built-ins loaded with the image, $9 without"
done
./lunula build "$d/g.lun" > "$d/p.c" && clang -std=gnu11 -O0 -w $f -o "$d/p" "$d/p.c" lunula-aot.o -lm || fail "gensym: does not build"
"$d/p" > "$d/o2" 2>/dev/null && cmp -s "$d/o1" "$d/o2" || fail "built: gensym differs: $(tail -1 "$d/o1") $(tail -1 "$d/o2")"
LN_NOIMG=1 "$d/p" > "$d/o2" 2>/dev/null && cmp -s "$d/o1" "$d/o2" || fail "built without the image: gensym differs: $(tail -1 "$d/o1") $(tail -1 "$d/o2")"
# a program built by a lunula that read its prelude whole has no index, and starts the same way
for e in LN_EAGER LN_NOIMG; do
  env $e=1 ./lunula build tests/seq.lun > "$d/p.c" && clang -std=gnu11 -O0 -w $f -o "$d/p" "$d/p.c" lunula-aot.o -lm || fail "seq does not build with $e"
  LN_IMGSTAT=1 "$d/p" > "$d/o2" 2> "$d/s" && ./lunula tests/seq.lun | cmp -s - "$d/o2" || fail "seq built with $e"
  grep -q 'the prelude read whole$' "$d/s" || fail "seq built with $e: $(tail -1 "$d/s")"
done
echo "start: ok"
