# Warts found solving Advent of Code 2019 in Lunula

Solutions: `experiments/aoc/2019/dNN.lun`, plus `intcode.lun`, the one Intcode machine every Intcode day imports
(`(import "intcode.lun" :as ic)`). Each takes the input path as its first argument (default
`~/projects/advent/2019/input/NN.txt`) and prints `part1 X` / `part2 X`; days 8 and 11 print the picture after
`part2`.
Binary: a frozen copy of `./lunula` taken 2026-12-04 10:15, with its `lunula.c` beside it (`f85b608`
was HEAD when I finished; the working tree's `lunula.c` was being changed, so the exact source is the frozen
copy's, not a commit).

## Results

Lunula: whole-process wall time in ms, best of 3, plain and with `-O`. Reference: the user's solutions run offline
(`unshare -rn`), one run each, whole process; `py/pNN.py` unless noted. Python's times include its interpreter
start (~80 ms) and, on day 13, drawing every frame of the game.

| day | part 1 | part 2 | ms | -O ms | reference ms | notes |
|---|---|---|---|---|---|---|
| 1 | ok | ok | 3 | 2 | py 84 | |
| 2 | ok | ok | 45 | 47 | py 135 | part 2: `first-result` over noun and verb |
| 3 | ok | ok | 95 | 99 | py 298 | map of point to first step; the reference labels both answers `Answer1` |
| 4 | ok | ok | 151 | 134 | py 1582 | `partition-by` on the digits of each candidate |
| 5 | ok | ok | 5 | 5 | py 88 | Intcode, `ic/outputs` |
| 6 | ok | ok | 17 | 16 | js (qjs) 25 | `py/p06.py` needs `frozendict` (not installed); ran `js/p06.js`. A recursive local `memoize` was not possible (wart 5) |
| 7 | ok | ok | 23 | 23 | py 144 | `std/comb` permutations; part 2 solved with runs and with state values, checked equal |
| 8 | ok | ok (picture) | 7 | 6 | py 495 | picture compared with the reference's after normalising (█ to #, margins) |
| 9 | ok | ok | 43 | 44 | py 285 | ~110 ns per Intcode instruction |
| 10 | ok | ok | 80 | 81 | py 315 | `group-by` direction, sort by [turn angle] |
| 11 | ok | ok (picture) | 34 | 34 | py 147 | `*in*`/`*out*` answered in place over a `hold`; picture compared as day 8 |
| 12 | ok | ok | 1217 | 1228 | 3374 (see notes) | `py/p12.py` needs `jax` and has part 2 commented out; there is no nim compiler for `nim/p12.nim`. Checked against a Python port of `nim/p12.nim` written in scratch, and part 2 also on the two examples in `p12.py`'s comments. `mapv`/`sum` per step |
| 13 | ok | ok | 104 | 105 | py 92907 | Breakout; the reference draws every frame |
| 14 | ok | ok | 5 | 5 | py 100 | topological order, binary search |
| 15 | ok | ok | 25 | 24 | py 8657 | **BFS over paused machines**: each droid is resumed once per direction, no walking back |
| 16 | ok | ok | 1272 | 1105 | py 4309 | part 2: in-place suffix sums over the digits after the offset; `(- i 1)` instead of `(dec i)` (wart 2) |
| 17 | ok | ok | 22 | 24 | py 179 | path split into A/B/C by `first-result` |
| 18 | ok | ok | 175 | 174 | py 53732 | key-to-key BFS, then Dijkstra on [positions keys-bitmask] with `std/heap` |
| 19 | ok | ok | 296 | 294 | py 4002 | a fresh machine per point |
| 20 | ok | ok | 676 | 682 | py 1683 | BFS over [pos level] |
| 21 | ok | ok | 88 | 88 | py 546 | springscript written by hand |
| 22 | ok | ok | 4 | 4 | py 21 | linear maps mod m; `mulmod` by 12-bit pieces (wart 4) |
| 23 | ok | ok | 59 | 59 | py 216 | 50 machines; solved with runs and with state values, checked equal |
| 24 | ok | ok | 302 | 308 | py 1016 | sets of cells, `frequencies` of neighbours |
| 25 | ok | n/a | 514 | 522 | interactive | map found by forking the paused droid; each item subset tried on its own fork. `py/p25.py` is played by hand: fed my winning command list on stdin, it prints the same password |

All 49 answers match. Every check is per part against the reference's own `Answer1`/`Answer2` line (day 3:
against its second line), apart from the two pictures, day 12 and day 25, checked as the notes say.

### `lunula -c`

| day | as written | -c ms | plain ms |
|---|---|---|---|
| 4, 12, 18, 20, 24 (no import) | same answers | 188, 1520, 175, 683, 309 | 152, 1271, 168, 674, 297 |
| 16 (no import) | same answers | 554 | 1311 |
| 9 (imports `intcode.lun`) | same answers by luck (wart 1) | 78 | 43 |
| 2, 5, 17, 21, 23 (import) | same answers by luck (not timed) | | |
| 11, 15 | crash: `not a function: nil` (wart 1) | | |
| 13 | prints 0 and 0 (wart 1) | | |
| 7, 25 | `undefined: comb/permutations`, `comb/subsets` (wart 1) | | |

With `intcode.lun` pasted into each Intcode day's file (scratch copies, no import), every one compiles and gives the
same answers as the interpreter, and `-c` gains 1.0–1.9x (interpreter vs `-c`, ms): day 7 24/23, 9 45/31,
11 35/32, 13 108/84, 15 26/17, 19 292/192, 21 90/51, 23 56/40, 25 505/270. On the days that do not import, `-c` is no
faster than the interpreter except day 16, the one whose hot loop is pure integers on a vector; wart 2 says why.
`-O` gave no consistent change: day 16 was 13% faster with it in the final run and 10% slower in an earlier full
run; the rest were within noise.

## The Intcode machine: runs or a stepped value

`intcode.lun` drives one memory vector three ways:

1. **Asked names, answered in place.** `exec` calls `(*in*)` and `(*out* x)`. They are implicit arguments, so a day
   that never needs to pause binds them to plain functions, with the state in a `hold` (days 11 and 13), or to
   `*yield*` (`ic/outputs`, days 2, 5, 9, 17, 19, 21). The machine does not know who answers.
2. **A run.** `ic/machine` makes `*in*` and `*out*` questions of a `run`; `upto-in` and `feed` turn the asks into
   `[outputs k]`, where `k` is the machine paused, waiting for input. A paused machine is a value, so day 15 searches
   by resuming the same droid once per direction, and day 25 tries each item subset on its own copy.
3. **A state value.** `boot`/`resume`: `{:mem :ip :rb :out :status}`, run until it needs input it was not given.
   It has its own copy of the dispatch loop (`step`): I kept two loops so the two could be compared. (One loop would
   do: `[outs k]` can be written over `resume`, the state standing for `k`, and the in-place handlers driven from
   it; or `resume` over the run, at the run's speed.)

Measured on the same work (ms, best of runs in one process):

| work | in place + hold | run | state value |
|---|---|---|---|
| day 13 part 2 | 99–114 | 84–98 | 71–96 |
| day 7 part 2, 20 × 120 feedback loops | | 172 | 132 |
| day 15 exploration (a fork per door) | | 19–22 | 18–20 |
| day 23, both parts | | 26–28 | 25–27 |

- **Speed.** The state value is as fast as the run or faster (up to 30% on day 7, where each resume does a few
  instructions). It forks as cheaply as `k`: calling `resume` twice on one state is the same as calling `k` twice,
  and a write to the shared memory makes an overlay, not a copy (0.2 µs at 1k cells, 6 µs at 1M, measured).
  Answering in place over a `hold` is the slowest: each `swap!` copies the state map (wart 3).
- **Reading.** In place reads best when nothing pauses: day 11's robot is a `hold` and two small functions, and the
  machine runs to the end. Runs read best when the I/O is a conversation: day 25's `(say k "north")` gives
  `[text k]`. The run's own protocol (`(r done ask)` with a tag) needed `upto-in` and `feed` before any day could
  use it, and a handler that closed over the output vector made `conj` copy (wart 3), so `upto-in` has the handlers
  return `[tag k x]` and branches outside them: continuation-passing turned back into data. The state value is the
  plainest to debug (print it) and to keep in a vector of 50 machines.
- **Copies.** `(%copies)` stayed 0 for the run and state-value drivers on days 7, 13 and 15 once written as above.
  `(%copies)` does not count overlays: check `(%shares)` too, and time it. A machine left inside a vector while it
  runs counts one overlay in all, yet costs ~30% more per resume than one taken out first (2.3 against 1.7 ms for
  2000 resumes of a synthetic machine with 100k cells, in either order): the counters do not show that cost.
- **The interpreter loop.** About 110 ns per Intcode instruction; the reference's Python takes about 5x as long on
  day 9, start-up aside. A first version made two closures per instruction (`(fn [k] (arg ...))`) and was 30%
  slower. `case` tests its clauses one after another (~1.6 ns per clause, measured).

## Warts

Ordered by severity. Repros are synthetic.

### 1. `lunula -c`: a program that imports a file gets the wrong keywords and symbols
- Repro (two files):
  ```
  ; lib.lun
  (defn boot [m] {:status m})
  ; x.lun
  (import "lib.lun" :as l)
  (defn main [] (*println* {:dir 1 :painting 2}))
  ```
  `lunula x.lun` prints `{:painting 2, :dir 1}`. `lunula -c x.lun xb && ./xb` prints `{:status 2, :boot 1}`.
- With `lib.lun` being `(defn zz [x] (inc x))` and `main` printing `:dir :painting 'foo 'bar`, the compiled program
  prints `:painting :foo bar zz`: every name shifted by one, into the names the library interned. With that
  library imported before `(import "std/comb" :as comb)`, `(comb/subsets [1])` fails with
  `error: undefined: comb/subsets` (the same shift, I think: the symbol it reaches is another name); imported after
  `std/comb`, or with other library names (`f`, `m`), it works. So whether a program breaks depends on the names.
- AoC: day 13 compiled prints 0 for both parts with no error; days 11 and 15 fail inside map lookups; days 7 and
  25 cannot find `comb/...`; day 9 happened to work. The 2015 wart (an imported name undefined under `-c`) is gone,
  replaced by this one.
- Also: imported code is not compiled. With `(defn spin [i s] (if (< i 0) s (spin (- i 1) (mod (+ s i) 10))))` in
  `liblp.lun`, `(l/spin 10000000 0)` takes 150 ms in a `-c` program (157 interpreted); the same `defn` in the
  program's own file takes 29 ms. The compiled program carries the library's source and evaluates it at start.
  That is why day 9 compiled with its import (78 ms) was slower than interpreted (43), and 31 ms as one file.
- Expected: the same output as the interpreter, and imported functions compiled with the program.
- Severity: **bug** (silent wrong results).
- Workaround: one file per program for `-c` (I pasted `intcode.lun` into scratch copies).

### 2. `inc` and `dec` keep a loop out of the fast tier, and cost 50% in the interpreter too
- Repro:
  ```
  (defn l-sub [i s] (if (< i 0) s (l-sub (- i 1) (mod (+ s i) 10))))
  (defn l-dec [i s] (if (< i 0) s (l-dec (dec i) (mod (+ s i) 10))))
  (defn main [] (time (l-sub 10000000 0)) (time (l-dec 10000000 0))
    (let [a (native l-sub) b (native l-dec)] (time (a 10000000 0)) (time (b 10000000 0))))
  ```
  Interpreted: 123 ms with `(- i 1)`, 189 ms with `(dec i)`. `native`: 35 ms and 225 ms (slower than the
  interpreter). The same with `(inc i)` against `(+ i 1)`: 182/219 against 123/35. Under `-c` the C has a fast
  function (`fz`) for `l-sub` and none for `l-dec`: 34 ms against 231 ms.
- `inc`/`dec` are prelude functions (`(defn inc [x] (+ x 1))`), so a loop that uses them makes a call per step,
  and its function gets no fast code (the tier takes int arithmetic and calls to functions in the same module).
  Both costs show: a loop with `bit-and` instead of `mod` also got no fast function yet ran in 68 ms under `-c`, so
  the call alone is several times the step. They are the idiomatic way to write a counter (`from-clojure.md`
  writes `(again (inc i) ...)`).
- AoC: day 16's suffix-sum loop went 1311 → 554 ms under `-c`, and 20% faster interpreted, by writing
  `(- i 1)`. I guess this is part of "`-c` and `native` made code slower" (2024 wart 8, and the known
  "`native` not speeding some shapes"), as AoC loops count with `inc`.
- Also: a binary built by `-c` runs the runtime compiled with `cc -O2` (clang 18 here), without the Makefile's
  `-fomit-frame-pointer -falign-functions=64` (zig cc, clang 22). The interpreter built from the frozen `lunula.c`
  with `-c`'s command line runs three loops (`inc`, a `fn again` loop, an `assoc` loop) 1.4x slower than the frozen
  binary (269/277/313 against 190/165/216 ms); with the Makefile's flags added, as fast (194/209/217). With every
  `inc`/`dec` replaced, days 4, 12, 18, 20 and 24 (maps, sets, vectors) still run 0–23% slower compiled than
  interpreted (4: 145 → 173 ms, 12: 1219 → 1495), and passing the Makefile's flags through
  `LN_CC="clang -fomit-frame-pointer -falign-functions=64"` recovers part of it (161, 1393). The rest I could not
  attribute.
- Expected: `inc`/`dec` compiled as `+ 1`/`- 1` (an op, in the fast tier); `-c` builds with the flags the
  interpreter is built with.
- Severity: **slow**.
- Workaround: `(+ i 1)` and `(- i 1)` in hot loops.

### 3. In-place updates copy when the value sits in a `hold` or in a closure
- Repro:
  ```
  (defn main []
    (let [c (%copies)]
      (hold {:buf []} (fn [*g*] (dotimes [i 10000] (swap! *g* update :buf conj i))))
      (*println* "hold:" (- (%copies) c)))
    (let [c (%copies)]
      ((fn again [g i] (if (< i 10000) (again (update g :buf conj i) (+ i 1)) g)) {:buf []} 0)
      (*println* "loop:" (- (%copies) c))))
  ```
  prints `hold: 10065` and `loop: 0`: every `swap!` copies the map (8 ms against 2 ms). The guide says this
  ("while `swap!` runs, the state and the update both hold the value"), but it makes the documented way to keep
  state the slow one: day 13 in place over a `hold` made 122,166 copies and was the slowest of the three I/O models.
- The same with a closure: a `run` handler `(fn [k x] (collect (k nil) (conj outs x)))` holds `outs`, so each `conj`
  copies (65 flat copies, then an overlay; 2x the time of handlers that return data, at 20k items).
- Also: `(assoc g :buf (conj (g :buf) i))` in a plain loop copies `:buf` while it is small (65 copies), since `g`
  still holds it; `(update g :buf conj i)` does not.
- Expected: `swap!` that takes the state out of the hold while `f` runs, so an unshared state updates in place.
- Severity: **slow**.
- Workaround: carry state as loop arguments; `update` rather than `assoc` of a `get`.

### 4. No integer wider than 61 bits, and no `mulmod`
- Repro: `(* 100000000000000 100000000000000)` → `error: integer overflow [:overflow]`. Day 22 part 2 works modulo a
  47-bit prime, so every product needs 94 bits. Python just multiplies.
- I wrote `mulmod` as Horner over 12-bit pieces of `b` (`(mod (+ (* r 4096) (* a piece)) m)`, which stays under
  2^60), and `powmod` over it. 10 lines, easy to get the piece size wrong (13-bit pieces overflow).
- Expected: `(mulmod a b m)` / `(powmod a e m)` as built-ins (C has `__int128`), or bigints.
- Severity: **missing**.

### 5. A local function cannot be both recursive and memoized
- Repro:
  ```
  (defn main []
    (let [parent {:c :b :b :a}
          depth (memoize (fn [x] (if-let [p (parent x)] (inc (depth p)) 0)))]
      (*println* (depth :c))))
  ```
  → `error: undefined: depth`, hint: "def it (at top level) before code that runs uses it, or bind it with let". It
  *is* bound with `let`; and `def` inside `main` is refused (2024 wart 9), while `parent` is only known in `main`.
  Writing `(memoize (fn depth [x] ...))` runs, but inside it `depth` names the plain fn, not the memoized one.
- Day 6 (orbit depths) wanted exactly this; I counted ancestors instead.
- Expected: a way to name the memoized function inside itself, or a hint that says how (a `hold` of a map).
- Severity: **missing** / **wart** (hint).

### 6. A loop over `(fn [k tag & x] ...)` handlers: runs need helpers before a day can use them
- Not a bug; the cost of the run protocol for a machine that asks two kinds of question. `(r done ask)` calls
  back, so every caller writes the same dispatch on the tag, and the natural version,
  `(r (fn [m] outs) (fn [k tag & x] (if (= tag :in) [outs k] (again (k nil) (conj outs (first x))))))`, closes over
  `outs` (wart 3). I ended with handlers that only return `[tag k x]` and a `case` outside. A form that gives the
  ask as data, e.g. `(step r)` → `[:done v]` / `[:ask k args]`, as the tour's own `step` helper does, would be the
  common case; it is written by hand in each program now.
- Severity: **wart** (ergonomics).

### 7. Naming a function with implicit arguments outside their scope: an error with no place and the wrong hint
- Repro:
  ```
  (defn ask-it [x] (+ x (*in*)))
  (defn main []
    (let [g ask-it]
      (*println* (let [*in* (fn [] 1)] (g 1)))))
  ```
  → `error: main needs *in*, which Lunula does not have: use (*read-line*) or (*read-stdin*)`, with no line. The
  hint is the host's canned one for `*in*`, though `*in*` here is my own name. With a neutral name, `*feed*`:
  `main needs *feed*, which the host does not give: bind it inside main, with (let [*feed* ...] ...)`, also with no
  line, and it *is* bound inside main, just after the place that named `ask-it`.
- The rule (a function named as a value is wrapped with the names in scope where it is named) is documented. Its
  other face is silent: when the naming place has the name from further out, the closer binding is ignored.
  ```
  (defn ask-it [x] (+ x (*feed*)))
  (defn helper [] (let [g ask-it] (let [*feed* (fn [] 1)] (g 1))))
  (defn main [] (let [*feed* (fn [] 2)] (*println* (helper))))
  ```
  prints 3: `g` keeps main's `*feed*`, not the one bound around the call.
- Hit with `(native ic/exec)` in `main`, where `*in*` was bound later.
- Severity: **wart** (errors).

### 8. `reduce-kv` on a vector fails with an internal message
- Repro: `(reduce-kv (fn [m i x] (assoc m x i)) {} [:a :b])` → `error: get: not a collection: :a [:type]`.
  Clojure's `reduce-kv` takes vectors (index and item); here it treats each item as an entry. Day 3.
- Expected: index and item, or `reduce-kv: takes a map`.
- Severity: **wart**.
- Workaround: `(reduce (fn [m [i x]] ...) {} (map-indexed vector v))`.

### 9. Calling a run with the wrong number of answerers: `fn: no arity takes 1 argument`
- Repro: `(defn main [] (let [r (run (fn [q] (q 1)))] (r identity)))` → `error: fn: no arity takes 1 argument
  [:arity]`, with no line. A run is a function, but nothing says this one is a run that wants `(r done ask)`. Hit on
  day 7 when I called `(k x)`'s result as if it were `k`.
- Severity: **wart** (errors, minor).

### 10. Smaller things
- `(/ 12 2 3)` → `/: wrong number of arguments (3)`; Clojure's `/` takes any number.
- `for` is eager, so `(first (for [s subsets ...] ...))` tries every subset (day 25: 1.2 s); `some` stops at the
  first. Documented (everything is eager), but `first` of a `for` is the Clojure idiom for "find".
- `(int "12")` still says `not a number [:type]` without the function's name (2015, 2024).

## Earlier warts that no longer reproduce

Checked on this binary:

- 2015 #1: `native` of a function with 62 locals compiles and runs.
- 2015 #2: an imported name is defined in a `-c` program (but see wart 1).
- 2015 #4 / 2022 #2: `bit-xor` takes three arguments, `bit-not` exists, `(bit-shift-left 0 64)` is 0,
  `(bit-shift-right 8 65)` is 0, a negative count is `bit-shift-left: the count is negative [:invalid]`.
- 2015 #6: an error inside `all-results` shows `in f, line 2`.
- 2015 #7: an undefined name inside a `defn` points at its own line.
- 2015 #8: `std/comb` has `permutations`, `combinations`, `subsets` (days 7, 25).
- 2021 #3: `apply` takes a list or a set last. 2021 #5: `parse-int` raises on overflow.
- 2022 #3: `(get-in m path default)` works. 2022 #5: `update` on a vector appends at its count.
- 2023 #4: `({:a 1} :b 5)` and `(#{1} 2 :x)` take a default. 2023 #5 / 2024 #4: `str/split` takes a PEG.
  2023 #7: `(pow 2 3)` is 8. 2023 #10: `parse-int` allows blanks at both ends. 2023 #11: `true?` exists.
- 2024 #1: `(first #{5})` is 5. 2024 #6: `(take 2 "abc")` works. `std/heap` exists (2023 #6), used on day 18.

## Things that were pleasant

- A paused machine as a value: day 15's maze is a breadth-first search over droids (25 ms, the reference walks
  back and forth for 8.7 s), and day 25 tries 2^n item sets by forking at the checkpoint instead of picking items up
  again. The state value forks the same way.
- Implicit `*in*`/`*out*`: the same `exec` served `yields`, a `hold`, a run and plain functions without change.
- Day 18 (keys and doors) in 175 ms, with `std/heap` and bit-mask key sets.
- Memory vectors updated in place, 50 machines at a time on day 23.
