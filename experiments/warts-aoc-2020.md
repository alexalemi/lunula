# Warts found solving Advent of Code 2020 in Lunula

Solutions: `experiments/aoc/2020/dNN.lun`. Each takes the input path as its first argument
(default `~/projects/advent/2020/input/NN.txt`) and prints `part1 X` / `part2 X` from `main`.
Binary: a frozen copy of `./lunula` taken 2026-12-04 10:15 (sha256 of the binary starts `4fd7a8dacf62636d`, of the
`lunula.c` beside it `c98d4360ec37df1b`; repo HEAD was near `a7ea610`, with uncommitted changes to `lunula.c`, so the
exact source is not pinned).

## Results

Lunula: whole-process wall time, best of 3, plain and `-O`, with the answers checked in both modes (and under `-c`
where tried). Reference: the user's `py/pNN.py`, run offline (`unshare -rn python3 -I -B`) through a small loader in
my scratch dir. Their `utils.py` resolves the input to a path that does not exist and would then try to download.
Times are whole process, best of 3 (days 15, 17 and 23: one run). The machine was shared with other agents (load
average 3–5 on 16 cores), so the memory-bound days (15, 23) move by up to ±20% between runs.

| day | part 1 | part 2 | ms | -O ms | reference ms | notes |
|---|---|---|---|---|---|---|
| 1 | ok | ok | 4 | 4 | py 33 | set lookup; `(first (for ...))` builds every triple first (eager `for`) |
| 2 | ok | ok | 4 | 5 | py 37 | one PEG per line |
| 3 | ok | ok | 3 | 3 | py 52 | `range` with a step |
| 4 | ok | ok | 5 | 5 | py 62 | a PEG per field, `match` on the `hgt` capture |
| 5 | ok | ok | 3 | 4 | py 35 | |
| 6 | ok | ok | 7 | 7 | py 37 | `apply union` / `apply intersection` |
| 7 | ok | ok | 41 | 41 | py 83 | PEG grammar per line. A local memoized recursion is impossible (wart 4), so a top-level `memoize` with the whole graph in the key |
| 8 | ok | ok | 6 | 6 | py 81 | `case` on keyword ops |
| 9 | ok | ok | 4 | 3 | py 55 | two pointers over a running sum |
| 10 | ok | ok | 3 | 3 | py 138 | `reduce` into a map of ways |
| 11 | ok | ok | 545 | 548 | py 2777 | flat vector, neighbour lists computed once, `map-indexed` step until nothing changes; `-c` 404 |
| 12 | ok | ok | 3 | 3 | py 48 | |
| 13 | ok | ok | 3 | 3 | py 37 | CRT by sieving with `lcm` |
| 14 | ok | ok | 27 | 28 | py 101 | `bit-not`, `bit-and`, `bit-or` now all there |
| 15 | ok | ok | 1667 | 1645 | py 9978 | 30M turns on a 30M flat vector updated in place; `-c` 1829 (wart 1) |
| 16 | ok | ok | 13 | 11 | py 42 | elimination with sets |
| 17 | ok | ok | 386 | 384 | py 12317 | set of active cells, `frequencies` of neighbours; `-c` 432 |
| 18 | ok | ok | 7 | 7 | py 61 | **PEG** that folds as it matches (the tour's calculator); two grammars, 6 lines each |
| 19 | ok | ok | 11 | 11 | py 1013 | **PEG** built from the rules as data (`:r42` ...). Part 2: see the note below |
| 20 | ok | ok | 91 | 87 | py 351 | 8 orientations per tile computed once (inside the search, and with `vec` everywhere: 578 ms); `-c` 119 |
| 21 | ok | ok | 4 | 4 | py 36 | |
| 22 | ok | ok | 756 | 743 | py 1477 | decks as vectors, `(conj (rest d) x y)` as a queue (with `(vec (rest d))`: 1082 ms, wart 3); `-c` 778 |
| 23 | ok | ok | 1118 | 1144 | py 34690 | 10M moves on a 1M successor vector in place. My first version took 2.7 s (wart 2); `-c` 1016 |
| 24 | ok | ok | 662 | 663 | py 3537 | axial hex coordinates, set life; `-c` 755 |
| 25 | ok | n/a | 210 | 203 | py 1913 | loop size by stepping, then `pow-mod`; `-c` 192 (within noise; an earlier run had `-c` slower) |

All 49 answers match the reference. `-O` changed nothing measurable on any day. `lunula -c` (6–10 s to build each)
was faster on days 11 and 23, even on 25, and slower on 15, 17, 20, 22 and 24. The one cause I pinned down is wart 1.

Days 15 and 23 (in-place vector updates): the idiomatic shape, a self-calling loop that `assoc`s into a vector nothing
else holds, is fast with no special effort. Day 15's `play` (building the 30M table included) takes 1.6 s
interpreted, timed alone in its own process. With `(+ t 1)` in place of `(inc t)` it takes 1.5 s interpreted and
1.35 s under `native`. A C loop over 4-byte cells takes 0.74 s, so Lunula is about 2x C here; both are bound by cache
misses. A hash map instead of the vector also works: 2.8 s, 335 MB. Day 23 runs in 1.1 s once every read of the vector
is a `get` or comes before the update. The traps that cost 2–3x are warts 2 and 3, plus wart 1 under `-c`.

Day 19 note: rules 8 and 11 written as the PEG they read as (`:r8 (some :r42)`, `:r11 (+ (* :r42 :r11 :r31) (* :r42
:r31))`) match **no** message, silently: `(some :r42)` eats every 42-chunk and a PEG never gives one back. That is how
PEGs work (Janet's do the same), not a Lunula bug. The solution matches `42{a} 31{b}` with two counted `group`s and
checks `a > b >= 1`, which is right only because no chunk matches both 42 and 31 in these inputs. Part 1's direct
translation works because every rule matches strings of one length.

## Warts

Ordered by severity.

### 1. `inc`, `dec`, `zero?`, `odd?` (all prelude functions) cost 3x a primitive, and ~80x in compiled code
- Repro (`ci.lun`):
  ```
  (defn count-up [n] ((fn again [i] (if (< i n) (again (inc i)) i)) 0))
  (defn main [] (let [t0 (*now*) r (count-up 20000000)] (*println* (- (*now*) t0) "ms")))
  ```
  Each cell below is a separate process:

  | 20M steps | `(+ i 1)` | `(inc i)` |
  |---|---|---|
  | plain | 54 ms | 183 ms |
  | `-O` | 57 ms | 184 ms |
  | `(native count-up)`, called through the native fn | 5 ms | 285 ms |
  | `lunula -c` | 4 ms | 383 ms |

  With `inc`, compiled code is slower than the interpreter. `LN_NOFAST=1` gives the same numbers, so it is not the fast
  tier giving up. My guess is that each `inc` is a call out of C into the interpreted prelude function. `zero?`
  behaves the same: counting down with `(zero? i)` takes 288 ms plain and 445 ms under `-c`, while `(= i 0)` takes
  107 ms plain and under 1 ms under `-c`. `odd?` likewise: 766 ms compiled against 10 ms for `(= 1 (mod i 2))`. `dec`,
  `pos?`, `neg?`, `even?`, `abs` and `not=` are prelude definitions too.
- Effect on the year: day 15 under `-c` took 2.29 s with `(inc t)` against 1.67 s interpreted, and 1.49 s with
  `(+ t 1)`. Day 25's loop took 160 ms interpreted and 190 ms under `-c` with `(inc n)`; with `(+ n 1)`, 110 ms and
  50 ms. `-O` does not inline them either. Days 17, 20, 22 and 24 also lost under `-c`. Their time goes to prelude
  functions such as `frequencies`, `for` and `mapv`, which may pay the same crossing; I did not measure that.
- Expected: `inc`/`dec`/`zero?`/`pos?`/`neg?`/`even?`/`odd?` compiled as the primitive they stand for (they are
  the most common words in loop code), in the VM, the fast tier, `-O` and `-c`.
- Severity: **slow** (the biggest one: it turns `-c` and `native` from a gain into a loss on ordinary code). The known
  item "`native` not speeding some shapes" may be partly this.
- Workaround: write `(+ i 1)`, `(= i 0)`, `(= 1 (mod i 2))` in hot loops.

### 2. Indexing by calling the vector, `(v k)`, keeps `v` alive past an update where `(get v k)` does not
- Repro (`th2.lun`, swap two entries of a 1M vector, 1M times; each version's result is checked equal to the others):
  ```
  (defn swap-a [v n] ((fn again [v i] (if (= i n) v
     (let [j (mod (* i 7) 1000000) k (mod (* i 13) 1000000)]
       (again (-> v (assoc j (v k)) (assoc k (v j))) (+ i 1))))) v 0))
  ```
  | body of the loop | ms |
  |---|---|
  | `(-> v (assoc j (v k)) (assoc k (v j)))` | ~170 |
  | `(-> v (assoc j (get v k)) (assoc k (get v j)))` | 41 |
  | `x (v j) y (v k)` bound first, then `(-> v (assoc j y) (assoc k x))` | 60 |
  | `w (assoc v j (get v k))`, then `(assoc w k (get v j))` (old `v` read in a later binding) | 158 |

  `%copies` reports 0 in every case. `spec/holds.md` ruling 11 ("pure writers run after their siblings") lets the
  compiler read with `get` before the update. A call `(v k)` is not treated as a pure read: `v` stays live across the
  first `assoc`, which then writes to a shared vector (an overlay) instead of in place, about 4x slower. The last row
  is the same cost for a real reason, since the old `v` is used afterwards. That one is expected, but it is just as
  silent.
- Day 23: `(-> succ (assoc cur (succ c)) (assoc c (succ dest)) (assoc dest a))` ran 10M moves in 2.8 s. The same with
  `(get succ c)` and `(get succ dest)` took 1.1 s.
- Collections are functions and the guide shows `(v i)` as the way to index, so this is the natural spelling.
- Expected: treat a call whose callee is a local known to hold a vector or map as the same pure read as `get` under ruling 11.
  At least count shared (overlay) writes somewhere `%copies`-like, so the 4x can be seen.
- Severity: **slow** (a silent 3–4x on the hot loop of the one day that stresses in-place updates).
- Workaround: `get` in any expression that also updates the vector, or bind the reads first.

### 3. `vec` copies a vector nothing else holds
- Repro:
  ```
  (defn main [] (let [v (vec (repeat 30000000 0))] (*println* (count v))))
  ```
  0.61 s and 0.47 GB peak. Without `vec`: 0.27 s and 0.24 GB (`repeat` already returns a vector). `%copies` reports 0
  for this copy.
- Queue repro: `(defn qa [q n] (if (= n 0) (count q) (qa (conj (vec (rest q)) (first q)) (- n 1))))` on a 50-item
  vector, 2M steps: 1330 ms and 2M copies. `(conj (rest q) (first q))`: 131 ms, 0 copies, constant memory (20M steps:
  3 MB).
- `(vec (repeat n 0))` is the house style for a zeroed table in earlier years' solutions (2015 day 6 among them).
  `(vec (rest q))` is what a Clojure programmer writes to get a vector back from `rest`, which here is already a vector.
  I had wrapped `map`/`for`/`reverse` results in `vec` out of the same habit on several days. Removing those took day
  20 from 126 to 91 ms; the solutions have none left where the argument is already a vector.
- Expected: `vec` of a vector (or a view of one) that nothing else holds returns it, as `conj` would.
- Severity: **slow** (2x time and memory on day 15's table; 10x on day 22's queue).
- Workaround: drop the `vec`.

### 4. No way to memoize a local recursive function; the global workaround hashes its whole context on every call
- Repro:
  ```
  (defn main []
    (let [fib (memoize (fn fib [n] (if (< n 2) n (+ (fib (- n 1)) (fib (- n 2))))))]
      (*println* (fib 32))))
  ```
  This runs in 77 ms (3.5M calls): the inner `fib` is the plain function, so only the outer call is cached. Without the
  inner name, `(let [fib (memoize (fn [n] ... (fib ...)))] ...)` is `error: undefined: fib`. A top-level
  `(def fib (memoize (fn [n] ...)))` takes 0 ms.
- Day 7's memo needs the graph, which comes from `*args*`. `def` inside `main` is refused, so the graph becomes an
  argument and part of the key. `memoize` then hashes the whole map on every call (2024 wart 12, still there). With a
  map of 1000 entries, 2000 calls take 51 ms. With 10000 entries they take 798 ms, ~400 µs a call:
  ```
  (def f (memoize (fn [g k] (if (= k 0) 0 (+ 1 (f g (- k 1)))))))
  (f (into {} (map (fn [i] [i (str i)]) (range 10000))) 2000)
  ```
- Expected: a way to write a memoized local recursion (a `memo-fn` whose name inside the body is the cached version,
  or `(memoize (fn f [...] ...))` caching the self calls). Or have `memoize` hash keys that are large immutable
  collections once (by identity or a cached hash).
- Severity: **missing** / **slow**. AoC needs this often (day 7 here, 2020 day 10 in its recursive form).
- Workaround: a top-level memoized `def` with small arguments, or a cache carried in a `hold`.

### 5. Ordering errors name neither the function nor the values, and a tail call drops the caller from the trace
- Repro:
  ```
  (defn canon [e]
    (min-key str e (vec (reverse e))))
  (defn main []
    (*println* (canon ["a" "b"])))
  ```
  Output: `error: cannot order values that are not numbers [:type]`, pointing at line 4 in `main`. `min-key` and
  `canon` are both missing (the `min-key` call is in tail position). The same call bound in a `let` reports
  `in canon, line 2`. Compare `(+ 1 :x)`: `+: not a number: :x`.
- Expected: `<: not a number: "ab"` (the function and the value), as `+` does. Then the dropped frame matters less.
- Also, from earlier years and still there: `(int "12")` → `error: not a number [:type]`, with no function name.
- Severity: **wart** (errors).

### 6. Smaller things
- `(first (for ...))` and `(some f (for ...))` build every element first: `for` is eager. Day 20's first search
  computed all 8 orientations of every unused tile at every position: 578 ms, against 126 ms with them precomputed.
  `first-result`/`*choose*` stops early, but `for` is what one writes. (Related: 2021 wart 1.)
- `(native f)` also speeds up `f` itself: compiled code is attached by digest, so after `(def nf (native f))` a call to
  `f` runs native too. That is by design (tour, "Identity"), but it means an A/B timing in one process compares native
  with native. I got "no speedup" from `native` until I timed in separate processes.
- `(partition 2 1 xs)` is still an arity error (documented).
- A `-c` build takes 6–11 s for a 30-line program, so trying it on every day costs more than running them.

## Earlier warts that no longer reproduce

Checked against this binary:

- 2015 #1: `native` on a function with 62 locals compiles and runs.
- 2015 #2: `lunula -c` on a program that imports a file builds and runs, and the imported names are defined.
- 2015 #4: `bit-and`/`bit-or`/`bit-xor` are variadic and `bit-not` exists. `(bit-shift-left 0 64)` is 0 and
  `(bit-shift-right 1 64)` is 0. A negative count is a `:type` error that states the rule. The overflow message now
  shows the expression.
- 2015 #6: an error inside `all-results` or `hold` now shows `in f, line N` and the callers.
- 2015 #7: a compile error inside a `defn` points at the offending line, not the `defn`.
- 2015 #8: `std/comb` has `permutations`, `combinations`, `subsets`.
- 2015 (bit again): `true?` exists.
- 2021 #3, 2023 #4: `(get-in m ks default)` works; maps and sets can be called with a default.
- 2021 #5: `(update [1 2] 2 (fnil inc 0))` appends.
- 2022 #1: an error from a native passed to `reduce` points at the right line, in `main`.
- 2022 #2, 2023 #3: a quoted `(fn ...)` in a PEG action, and `~f` inside a `'`-quoted grammar, are both refused, with
  a message saying to use a backquote and `~`.
- 2022 #3: `apply` takes a list or a set as its last argument, and leading arguments.
- 2022 #4: `(parse-int "ff" 16)` works.
- 2022 #5: `parse-int` raises `:overflow` on overflow instead of returning nil.
- 2023 #5, 2024 #4: `str/split` takes a PEG (`(str/split s '(some :s))`).
- 2023 #7: `(pow 2 10)` is the integer 1024.
- 2023 #10: `parse-int` accepts leading and trailing spaces alike.
- 2024 #1: `first` on a set works.
- 2024 #6: `take`, `drop` and `reverse` accept strings and sets.

Still there: 2024 #12, `memoize` hashing whole arguments (folded into wart 4). 2024 #9, `def` inside `main` refused
(part of wart 4). `(int "12")` without a function name (wart 5). `(partition 2 1 xs)`.

## Things that were pleasant

- PEGs did days 2, 4, 7, 18 and 19 with no hand parsing. Day 18 is the tour's calculator with a second grammar for
  precedence. Day 19 turns the puzzle's rules into a PEG map with `(keyword (str "r" n))` keys, and
  `peg-match` takes it as is.
- In-place `assoc` on 30M- and 1M-element vectors in self-calling loops (days 15 and 23) with no special API, about
  2x C on day 15.
- `match` on a PEG capture (`[n "cm"]`) for day 4's heights.
