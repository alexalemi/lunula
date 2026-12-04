# Warts found solving Advent of Code 2021 in Lunula

Solutions: `experiments/aoc/2021/dNN.lun`. Each takes the input path as its first argument
(default `~/projects/advent/2021/input/NN.txt`) and prints `part1 N` / `part2 N` (day 13 part 2 prints
the letters as `#`/`.` art; day 25 has one part).
Binary: a frozen copy of `./lunula` (branch `kernel`) as of 2026-12-04. Not rebuilt; `-c` was not usable
from the frozen copy (it looks for `../share/lunula/lunula.c` next to the binary).

## Results

Lunula: whole-process wall time, best of 3, on a machine shared with other jobs (expect ±20 %).
Reference: the user's Clojure solutions (`clojure/pNN.clj`) run once with babashka, whole process; days 8
and 19 need `math.combinatorics`, so they ran under the JVM `clojure` CLI (startup included). Those include
their embedded tests, so the comparison is rough.

| day | ok | lunula ms | reference ms | notes |
|---|---|---|---|---|
| 1 | ok | 5 | 24 | `(map < xs (drop gap xs))`; `true?` missing (wart 6) |
| 2 | ok | 5 | — | p02.clj reads a missing `02b.txt`; checked with a Python one-off |
| 3 | ok | 7 | 23 | binary by hand: no radix in `parse-int` (wart 4) |
| 4 | ok | 6 | 137 | score each board by the turn it wins; `[head & blocks]` of `str/split "\n\n"` |
| 5 | ok | 99 | 1011 | points as ints, `frequencies` |
| 6 | ok | 4 | 19 | 9-slot vector rotated with `[z & more]` |
| 7 | ok | 125 | 16 | median; part 2 tries every position (O(n·range)); p07.clj uses the mean (O(n)) |
| 8 | ok | 9 | 1223 (JVM) | segment-frequency signature, no search |
| 9 | ok | 19 | 151 | grid map `{[r c] h}`, flood fill |
| 10 | ok | 7 | 17 | stack in a self-calling fn |
| 11 | ok | 13 | 154 | flat vector, queue of cells that reach 10 |
| 12 | ok | 187 | 3339 | recursive count; also tried `hold`+`swap!` and `yields` (same answer; both in one process 290 ms) |
| 13 | ok | 6 | 23 | `FGKCKBZG`; PEG `(* "fold along " (<- 1) "=" (number :d+))` |
| 14 | ok | 7 | 31 | pair counts |
| 15 | ok | 391 | 5887 | Dijkstra with a bucket queue (map of cost → cells), `escape` out of `reduce`; `cond->` missing (wart 6) |
| 16 | ok | 7 | 45 | hex → bit string by hand: no `bit-test` (wart 4) |
| 17 | ok | 49 | — | p17.clj reads a missing `17b.txt`; checked with a Python one-off |
| 18 | ok | 1051 | 11590 | flat `[value depth]` leaves; O(n²) rescans; untuned |
| 19 | ok | 394 | 2029 (JVM) | distance fingerprints, 24 rotations by determinant; `apply` refused a map (wart 3) |
| 20 | ok | 1184 | 7521 | flat grid grown by 1 per step, background bit carried; untuned (~0.6 µs per cell, no cliff found in a microbenchmark) |
| 21 | ok | 33 | 492 | `(def wins (memoize wins))` |
| 22 | ok | 413 | 18586 | signed cuboids in a `{cuboid weight}` map. First version (vector of signed cuboids, `mapcat` in `overlap`): 13.5 s, see wart 8 |
| 23 | ok | 1700 | 64077 | Dijkstra, string states, binary heap in Lunula (written the way that crashed in 2024: no crash now). Tuned from 3764 (wart 8b) |
| 24 | ok | 5 | — | the reference only explores. Solved by the push/pop digit pairing; both answers checked by an ALU interpreter (z = 0) |
| 25 | ok | 995 | 3297 | flat vector of `">" "v" "."`; untuned |

All 49 answers agree with the reference (or, for 2, 17 and 24, with an independent check).
No crash or wrong result from the language this time. The 2024 crash (wart 0), `first` on sets (1) and
missing locations (2, mostly; see wart 1) are fixed; `str/split` now takes a PEG; `take` and `rest` work on strings.
2024 wart 3 is half fixed: a memoized function that prints now works (recomputes, as documented); one that uses a
`hold` (`(defn fib [n] (swap! *calls* inc) ...) (def fib (memoize fib))`) now fails at the `def` with a clear
`*calls* is not given here` instead of a wrong arity, so the documented idiom still cannot wrap it.

## Warts

Ordered by how much they matter.

### 1. An error raised by a native passed to `reduce` points at line 1 of the file
- Repro (`e.lun`):
  ```
  ;; comment line
  (def unrelated 42)

  (defn main []
    (*println* (reduce + 0 [1 nil])))
  ```
  Output:
  ```
  error: +: not a number: nil [:type]
      1 | ;; comment line
    in main, line 1
  ```
  Same with `(reduce max 0 [1 nil])`, `(reduce conj 5 [1])`. Whatever is on line 1 is shown as the culprit (in a
  probe where line 1 was `(defn bits ...)`, it showed that unrelated function, labelled "in main").
  With a lambda, `(reduce (fn [a x] (+ a x)) 0 [1 nil])`, the location is right (line 5); `(map + [1] [nil])`,
  `(apply + ...)` and `(sum ...)` are right too.
- Expected: line 5, as for the other higher-order calls. `(reduce + 0 xs)` is one of the most common forms in AoC
  code, so this sends you to the wrong line.
- Severity: **bug** (wrong location).

### 2. A quoted `(fn ...)` in a PEG action is silently used as a constant
- Repro:
  ```
  (peg-match '(/ (<- :d+) (fn [s] (* 2 (parse-int s)))) "21")   ;=> [(fn [s] (* 2 (parse-int s)))]
  (peg-match '(/ (<- :d+) parse-long) "42")                     ;=> error: peg: put the function itself in the pattern, with ` and ~ ...
  (peg-match `(/ (<- :d+) ~(fn [s] (* 2 (parse-int s)))) "21")  ;=> [42]
  ```
- Expected: the same helpful error as for a symbol. Janet treats a non-function as a constant, but here the "constant"
  is the unevaluated list `(fn ...)`, which no one means; the symbol case already has a good message.
- Severity: **wart** (silent wrong value).

### 3. `apply` takes only a vector as its last argument
- Repro:
  ```
  (apply max-key second {:a 1 :b 2})   ;=> error: apply: last argument must be a vector [:invalid]
  (apply + #{1 2})                     ;=> same
  (apply str "abc")                    ;=> same
  ```
- Expected: what the sequence functions take (a map as its entries, a set, a string as its characters).
  `(apply max-key second (frequencies ...))` is the natural "most common" on day 19. (2024 wart 6 was the same
  kind of problem for `take`/`rest`, which now work on strings.)
- Severity: **wart**. Workaround: `(vec m)`.

### 4. No radix: binary and hex by hand
- Repro:
  ```
  (parse-int "1011" 2)   ;=> error: parse-int: wrong number of arguments (2) [:arity]
  (bit-test 5 0)         ;=> undefined   (also bit-not, bit-set; bit-and/or/xor/shift exist)
  (format "%b" 5)        ;=> error: format: unknown directive %b
  ```
- Days 3 and 16 are both about binary; each needed its own fold `(+ (* 2 a) bit)` and a hand-built hex→bits table
  `(= 1 (bit-and 1 (bit-shift-right i k)))`.
- Expected: `(parse-int s radix)` (or `parse-bin`/`parse-hex`) and `bit-test`.
- Severity: **missing**.

### 5. `parse-int` returns nil for anything it cannot read, including overflow
- Repro:
  ```
  (parse-int "99999999999999999999")  ;=> nil   (the literal is a read-time :overflow error)
  (parse-int "0x1F")                  ;=> nil
  (parse-int "12abc")                 ;=> nil
  ```
- Expected: overflow to raise `:overflow` as literals and arithmetic do; the nil surfaces later as
  `+: not a number: nil`. (Accepting junk as nil is a defensible choice for the others, but `doc` says only
  "a built-in function of 1 argument", so you can't tell.)
- Severity: **wart**.

### 6. Known missing names that bit again: `true?`, `cond->`
- `(filter true? (map < xs (rest xs)))` on day 1 → `undefined: true?` with the generic hint ("nothing has that
  name here"), while `lines`, `index-of` and `cond->` have specific hints. Listed as missing in
  `docs/from-clojure.md`; a hint (`use identity, or (= x true)`) would cost one line.
- `cond->` on day 15 for "add each neighbour that is inside the grid": the hint is good;
  `(concat (when ok [a]) ...)` does it.
- Severity: **missing** (known).

### 7. Doc error: `docs/from-janet.md` says `str/split` takes only a string
- `docs/from-janet.md:232`: "`str/replace` also accepts a PEG as the pattern; `str/split` takes only a string."
  But `(str/split "a  b c" '(some :s))` → `["a" "b" "c"]` on this binary (good: that fixes 2024 wart 4).
- Severity: **doc**.

### 8. Building a small vector with `mapcat`/`vec` is 5x the cost of destructuring
- Day 22's cuboid intersection, first written over the axes:
  ```
  (defn overlap [a b]
    (let [c (vec (mapcat (fn [k] [(max (a k) (b k)) (min (a (inc k)) (b (inc k)))]) [0 2 4]))]
      (when (every? #(<= (c %) (c (inc %))) [0 2 4]) c)))
  ```
  300k calls: 255 ms; with `[[a1 a2 a3 a4 a5 a6] [b1 ...]]` destructuring and six `max`/`min`: 49 ms. The whole day
  went 13.5 s → 3.1 s from this alone (and 0.35 s with a weight map, an algorithmic change).
- Expected: some cost, but 5x for a 3-element `mapcat` + `every?` is a cliff worth a line in a performance
  note (closures, intermediate vectors per call).
- Severity: **slow** (mild).

### 8b. Day 23: `every?` over a `range` and a set literal per cell cost 2x
- `clear?` as `(every? #(= "." (at %)) (range a (inc b)))` and `settled?` as
  `(every? #(contains? #{"." want} (at %)) (range depth))`, rewritten as self-calling loops: 3.8 s → 1.7 s.
  Microbenchmark (100k calls): `every?` over `(range 0 6)` 42 ms vs a hand loop 22 ms; a `#{"." x}` literal with a
  non-constant member is built on every call.
- Severity: **slow** (mild: no single cliff, but the idiomatic form is 2x in a hot path).

### 9. Smaller things
- `(max-key second)` and `(apply max-key second [])` return nil; `(max)` and `(apply max [])` raise `:arity`.
  An empty candidate list gives a silent nil.
- Errors raised in a native called from `-e` say `in a fn, line 1` (e.g. `(nth [1 2 3] -1)`): an anonymous
  function the user never wrote.
- Maps print with commas (`{:b 2, :a 1}`, from `prn`, `str`, `*println*` and `-e`); the guides show
  `{:a 2 :b 1}`.
- `(reduce max 0 [1 nil])` → `cannot order values that are not numbers`: names neither `max` nor the nil.
  (Same family as 2024 #14.)
- `lunula -c` from a binary that is not installed fails with a raw `clang: error: no such file or directory:
  .../share/lunula/lunula.c`, then `error: C: the compiler failed`; a message saying the runtime source was not
  found next to the binary would be clearer.

## Things that were pleasant

- Errors inside functions now show the line and the call chain (`in f, line 2 / called from g ...`).
- `escape` out of a nested `reduce` (day 15), `memoize` on four arguments (day 21), `hold` and `yields` for a
  path count (day 12) all read naturally and ran fast.
- The 2024 heap code, written the obvious way, no longer crashes; aliasing tests (reduce over a collection while
  updating it, memo keys then `conj`, shared rows and `assoc-in`) all gave correct results, with and without `-O`.
- `[head & blocks]` destructuring of `(str/split text "\n\n")` parses most inputs in one line; PEGs for the rest.
- Most days run in under 50 ms; every day is faster than the babashka reference except day 7, where the
  algorithms differ.
