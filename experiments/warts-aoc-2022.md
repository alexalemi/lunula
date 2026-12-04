# Warts found solving Advent of Code 2022 in Lunula

Solutions: `experiments/aoc/2022/dNN.lun`. Each takes the input path as its first argument
(default `~/projects/advent/2022/input/NN.txt`) and prints `part1 N` / `part2 N` (day 10 part 2 prints the
CRT picture; day 25 has one part). Binary: a frozen copy of the `kernel` branch's `./lunula` as of
2026-12-04 08:52. The docs I quote were read from the live tree, so a doc mismatch below could be skew
between the two; I checked each against the frozen binary. I did not try `lunula -c`, because the repo's `lunula.c` was being changed while I worked.

## Results

Lunula: whole-process wall time, best of 3, run after the reference batch had finished. Reference: the user's
Clojure notebooks `pNN.clj`, one run each on the JVM (`java -cp <deps> clojure.main`, so without the `user.clj`
that starts Clerk). That is whole-process time, with a floor of about 750 ms for JVM startup; the notebooks'
own `time` output shows real computing of several seconds on days 15, 16, 19 and 24. The algorithms differ
from mine, so the reference column is a rough check only. All 49 answers match the reference. Day 10 part 2 is a picture:
I read the letters by eye; they match what the reference prints.

| day | part 1 | part 2 | lunula ms | `-O` ms | reference ms | notes |
|---|---|---|---|---|---|---|
| 1 | ok | ok | 4 | 4 | 772 | `str/split` on `"\n\n"`, `sort >` |
| 2 | ok | ok | 4 | 4 | 780 | shapes as 0..2, `mod` arithmetic |
| 3 | ok | ok | 5 | 4 | 709 | `(apply intersection (map set strs))`, `partition 3` |
| 4 | ok | ok | 4 | 3 | 743 | chained `<=` |
| 5 | ok | ok | 4 | 4 | 723 | stacks as vectors, `slice` + `into` |
| 6 | ok | ok | 6 | 6 | 797 | `(count (set (subs ...)))` |
| 7 | ok | ok | 5 | 5 | 818 | `match` on `(str/split line " ")`; sizes keyed by path prefix |
| 8 | ok | ok | 268 | 268 | 951 | builds each ray as a vector; the reference sweeps the grid instead |
| 9 | ok | ok | 24 | 25 | 872 | rope as a vector of `[x y]`, `compare` as the sign |
| 10 | ok | ok | 4 | 4 | 6946 | x for each cycle as one vector |
| 11 | ok | ok | 268 | 263 | 1047 | monkeys as maps holding closures; `update-in` |
| 12 | ok | ok | 8 | 8 | 1106 | one BFS backwards from E |
| 13 | ok | ok | 6 | 6 | 803 | packets by `read-string` (commas are whitespace); `sort` with a -1/0/1 comparator |
| 14 | ok | ok | 458 | 442 | 8060 | set of `[x y]` |
| 15 | ok | ok | 4 | 4 | 8589 | part 2 by crossing the diamonds' outer edge lines |
| 16 | ok | ok | 229 | **325** | 11279 | DFS recording the best for each bitmask, then a best-over-subsets pass |
| 17 | ok | ok | 31 | 30 | 2043 | rows as bitmasks; cycle found on (rock, jet, top 30 rows) |
| 18 | ok | ok | 19 | 16 | 1013 | flood fill with a vector as a stack |
| 19 | ok | ok | 746 | 722 | 10892 | branch and bound, the best so far in `hold` |
| 20 | ok | ok | 4415 | **4850** | 82805 | `slice`/`into` on a 5000-element vector, 55000 times. 15.5 s with the hint's `index-of` idiom (wart 1) |
| 21 | ok | ok | 7 | 6 | 869 | part 2 undoes each operation on the way down |
| 22 | ok | ok | 16 | 16 | 24251 | the cube's 14 edges are written out for this net (hardcoded) |
| 23 | ok | ok | 1837 | 1472 | 18439 | tuned to int positions: 2.8 s with a set of `[r c]` (2024 wart 13 again) |
| 24 | ok | ok | 606 | 599 | 84398 | BFS over sets of cells; blizzards computed, not stored. The reference needed `-Xss1g` |
| 25 | ok | n/a | 4 | 3 | 777 | |

Several 2024 warts no longer reproduce on this binary: the crash (0), `first` on a set (1), errors without a
location (2: they now show the function, the line and the calls on the way), memoize with an implicit name (3),
`str/split` with a PEG (4), and `take`/`rest`/`reverse` on strings and sets (6). Most days needed no workaround
at all; only days 20 and 23 needed tuning.

## Warts

Ordered by how much they mattered.

### 1. The hint for `index-of` suggests an idiom that never stops early: day 20 took 3.5× as long with it
- Repro:
  ```
  (index-of [1 2 3] 2)
  ;; error: undefined: index-of [:undefined]
  ;;   hint: there is no index-of; use str/index-of for strings; for a vector,
  ;;         (first (keep-indexed (fn [i x] (when (= x y) i)) v))
  ```
  Following it:
  ```
  (def v (vec (range 100000)))
  (defn idx1 [v x] (first (keep-indexed (fn [i y] (when (= x y) i)) v)))
  (defn idx2 [v x] ((fn again [i] (if (= (v i) x) i (again (inc i)))) 0))
  (defn idx3 [v x] (some #(when (= (v %) x) %) (range (count v))))
  ;; 100 lookups of element 5:  idx1 524 ms, idx2 0 ms, idx3 52 ms
  ```
- What happened: `keep-indexed` is eager, so `first` of it calls the function on every element. Day 20 looks up
  a position 55,000 times in a 5000-element vector. It took 15.5 s with the hint's idiom and 4.4 s with a
  self-calling loop (both timed on a quiet machine).
- Expected: a built-in `index-of` for vectors (missing, as noted in the 2024 and SICP reports), or a hint whose
  idiom stops at the first match: `(some (fn [i] (when (= (v i) x) i)) (range (count v)))`.
- Severity: **slow** (the error hint leads you into it), and **missing**. There are also no remove-at or
  insert-at for vectors; `(into (conj (slice v 0 q) x) (slice v q))` does it.

### 2. Shift counts: `bit-shift-right` takes the count mod 64, `bit-shift-left` raises even for 0
- Repro:
  ```
  (map #(bit-shift-right 8 %) [3 4 63 64 65 67 128 131])  ;=> [1 0 0 8 4 1 8 1]
  (bit-shift-right -8 64)                                 ;=> -8
  (bit-shift-left 0 100)                                  ;=> error: integer overflow [:overflow]
  (bit-shift-left 1 -1)                                   ;=> error: integer overflow [:overflow]
  (bit-shift-left 1 60)                                   ;=> error: integer overflow [:overflow]
  ;;   hint: integers are 61 bits; use a float (1.0 * x) for bigger numbers
  ```
- What happened: `bit-shift-right` masks the count with 63, as Java does, so shifting 8 right by 64 gives 8 and
  by 65 gives 4. Integers here are 61 bits, so masking with 63 is not even the word size. `bit-shift-left` raises
  `overflow` for a negative count, and for any count over 62 even when the value is 0. The hint for a shift tells
  you to use a float.
- Expected: `(bit-shift-right x n)` for n ≥ 61 to give 0 (or -1 for a negative x). A negative count, and a left
  shift that overflows, should raise an error that names the shift, with no float advice.
- How it bit: a second, memoized version of day 16 indexed every valve (about 60) in the mask, and
  `(bit-shift-left 1 i)` raised `overflow` deep in the recursion. A bitmask over 60 or more items cannot be one integer: a documented
  limit, but one a Clojure habit (64-bit longs) hits.
- Also missing: `bit-not`, `bit-test`, `bit-set`, `bit-clear` (`undefined`). Day 16 and 17 do
  `(not= 0 (bit-and m (bit-shift-left 1 j)))` instead.
- Severity: **wart** (the right shift's wrap matches Clojure/Java, `bb` gives 8 for `(bit-shift-right 8 64)`, but
  the two shifts disagree and the hint is wrong), **missing**.

### 3. `get-in` has no default argument, and the guide says it is the same as Clojure's
- Repro:
  ```
  (get-in [[1 2]] [0 5] :d)    ;=> error: get-in: expected 2 arguments, got 3 [:arity]
  (doc get-in)                 ;=> get-in: a function of 2 arguments
  ```
  `docs/from-clojure.md:48` lists `get-in` among the functions that are "also the same".
- Expected: `(get-in m ks not-found)`, as in Clojure. Grid code reaches for `(get-in grid [r c] ".")` all the
  time; `get` takes a default and `get-in` does not.
- Severity: **missing**, **doc**.
- Workaround: `(or (get-in g [r c]) d)` (wrong when the value is `false`), or a `cell` helper (day 22).

### 4. `-O` made two days slower
- Numbers (best of 3, whole process): day 16, 229 ms plain and 325 ms with `-O`; day 20, 4415 ms and 4850 ms.
  Day 23 is the only clear gain (1837 to 1472 ms); the rest are within noise. Output is identical on all 25 days.
- Expected: `--help` says `-O` is "faster, slower start". A 100 ms loss on a 230 ms program is more than a
  slower start. Day 16 is a deep recursion through `reduce`, with eight arguments.
- Severity: **slow** (mild). The 2023 report (12b) found `-O` gave no gain; this is a loss.

### 5. `update` on a vector cannot append, though `assoc` can
- Repro:
  ```
  (assoc [1 2] 2 3)              ;=> [1 2 3]
  (update [1 2] 2 (fnil inc 0))  ;=> error: update: index out of range [:range]
  ```
- Expected: `update` at index `count` to call `f` with nil and append, as Clojure does and as `assoc` does here.
- Severity: **wart** (an inconsistency, though a clear error).

### 6. Smaller things
- Maps print with commas, `{:b 2, :a 1}` (`-e`, `pr-str`), while the `;; =>` lines in `docs/from-clojure.md`
  show them without and in another order (`{:a 2 :b 1}`). `tests/guides.sh` reads and reprints the expected
  value, so this is only cosmetic, but a reader comparing by eye sees a difference.
- `(reduce intersection (map set strs))` (my slip: no init) gives `reduce: expected 3 arguments, got 2`, which is
  clear, and the trace now shows the call chain. Nice. But the natural fix, `(reduce intersection #{} ...)`, is
  wrong (an empty set intersects to empty); `(apply intersection ...)` works. No change needed, just a trap.
- `(read-string "[1 2] [3]")` gives `[1 2]` and quietly ignores the rest (Clojure does the same).
- Recursion depth: a non-tail recursion of 100,000 frames works; 10,000,000 gives `stack overflow [:depth]`, with
  a trace that says `in d, line 1 (201 times)`. Good. (The Clojure reference for day 24 needed `-Xss1g`.)
- `(doc keep-indexed)`, `(doc get-in)`: arity only (2024 wart 7, still there).

## Things that were pleasant

- Every day gave the right answers from its first draft (day 3 after fixing my own `reduce` slip); only days 20
  and 23 were rewritten, for speed.
- `read-string` parses day 13's packets directly, and `compare` on vectors is lexicographic (2023 noted the
  difference from Clojure), so the packet comparator is a few lines of `cond`.
- `match` on `(str/split line " ")` with string literals (`["$" "cd" ".."]`) made day 7's transcript parser
  six lines. `match` on `[face-row face-col dir]` holds day 22's table of cube edges.
- `hold` for the best score in a branch and bound (day 19): `*best*` reached the recursive `search` with no
  plumbing.
- PEGs: `'(any (+ (<- (* :u :u)) (number :d+) 1))` took apart day 16's valve lines, and
  `'(any (+ (number :d+) (<- (set "LR"))))` day 22's path.
- In-place `assoc`: day 16's best-over-subsets pass is a plain `reduce` of `assoc` over a 32k-element vector
  and is fast with no special effort (not measured with `%copies`).
- Runtime errors now carry the function and line, and the calls on the way.
