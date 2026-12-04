# Warts found solving Advent of Code 2018 in Lunula

Solutions: `experiments/aoc/2018/dNN.lun`, plus `device.lun` (the 16-op machine shared by days 16, 19 and 21,
imported as `(import "device.lun" :as dev)`). Each takes the input path as its first argument (default
`~/projects/advent/2018/input/NN.txt`), prints `part1 X` / `part2 X` from `defn main`. Day 10's part 1 is a picture,
printed on the lines after `part1`.

Binary: a frozen copy of `lunula` with its `lunula.c` beside it, taken 2026-12-04 10:15 (repo HEAD was `f85b608`; the
working tree may have had uncommitted changes). `LN_CACHE` pointed at a scratch folder.

## Results

Lunula: whole-process wall time, best of 3, plain and `-O`. Reference: the user's own solutions, one run, whole
process, offline (`unshare -rn`, with `~/projects/advent` mounted read-only). `py` = `py/pNN.py`; `clj` =
`clojure/pNN.clj` with `java -cp <the .cpcache classpath> clojure.main`, **about 1 s of which is JVM start and loading
clerk**. Several references needed a small loader in scratch (noted); none of their files were changed.

| day | part 1 | part 2 | ms | -O ms | reference ms | notes |
|---|---|---|---|---|---|---|
| 1 | ok | ok | 28 | 29 | py 60 | set of seen sums, self-calling loop over the changes |
| 2 | ok | ok | 218 | 227 | py 134 | reference part 1 is commented out in `p02.py`; ran that code as written from scratch |
| 3 | ok | ok | 89 | 86 | py 149 | 1M-cell flat vector, `update` in place |
| 4 | ok | ok | 6 | 7 | py 144 | `match` on PEG captures of each log line |
| 5 | ok | ok | 33 | 32 | py 213 | stack of character codes; part 2 reacts the already-reacted polymer |
| 6 | ok | ok | 942 | 902 | py 749 | `-c` 1205 (slower, wart 1). Loader: `p06.py` opens `006.txt` |
| 7 | ok | ok | 4 | 4 | py 148 | loader: `typing.DefaultDict()` no longer makes a defaultdict on this Python |
| 8 | ok | ok | 6 | 7 | py 43 | recursive parse giving `[node next-index]` |
| 9 | ok | ok | 729 | 716 | py 694 | linked circle as two int vectors (next, prev) updated in place, millions of marbles. `-c` 794 |
| 10 | ok | ok | 324 | 321 | py 38 (defs only) | `p10.py` only defines functions; a scratch driver calls them. Picture identical, second equal |
| 11 | ok | ok | 1495 | 1546 | py 1719 | summed-area table. Loader: `jax` stubbed by numpy. Reference part 2 only tries sizes below 50; same answer. `-c` 1854 (wart 1) |
| 12 | ok | ok | 12 | 12 | py 132 | extrapolates once the sum grows by a constant |
| 13 | mismatch (see note) | no reference | 38 | 38 | py 143 (part 1 only) | **`p13.py` part 1 differs**: its `update` only checks for a crash with carts that already moved this tick. With that check also covering carts still to move (a 3-line change, in a scratch copy of `update`), it gives Lunula's answer. Part 2 has no reference; an independent Python check agrees |
| 14 | ok | ok | 2878 | 3127 | js 3657 | digit vector of tens of millions grown in place. Reference `js/p14.ts` is Deno with remote imports: a loader strips types/imports and runs it in node. `-c` 2708 |
| 15 | ok | ok | 3100 | 3126 | clj 9141 | combat: two BFS per move over a distance vector; early exit from the round with `escape`. `py/p15.py` is a stub. Also checked on the five public examples of the puzzle text. `-c` 3218 |
| 16 | ok | ok | 13 | 13 | clj 932 | `clojure/p16.clj` never defines `OPS` (it lived in a REPL); the loader defines it as the 16 ops of the file's own `step`, as a set. `rust/p16` only prints its input |
| 17 | ok | ok | 168 | 167 | clj 10436 | mutually recursive `fall`/`scan`/`spread` over a grid held in a `hold`, updated in place |
| 18 | ok | ok | 1881 | 2013 | clj 9991 | cycle detection on whole grids as map keys. `-c` 1284 (faster) |
| 19 | ok | ok | 1092 | 1148 | clj 2272 | part 1 simulated (millions of steps, ~130 ns each); part 2 runs the setup to `ip = 1`, then sums divisors. `-c` 1552 (wart 1) |
| 20 | ok | ok | 22 | 22 | clj 1261 | stack of branch points, then BFS |
| 21 | ok | ok | 62 | 64 | clj 1085 | the division loop is found by its shape at run time and replaced by `quot`; values come out as a generator (`*yield*`) stopped by `escape` |
| 22 | ok | ok | 1189 | 1168 | clj 3766 | Dijkstra with `std/heap`. A margin of 60 past the target was too small; 200 works. The reference has depth and target written in; they equal the input's. `-c` 1399 |
| 23 | ok | ok | 96 | 96 | clj 2604 | octree subdivision with `std/heap` |
| 24 | ok | ok | 1532 | 1551 | clj 2870 | boosts from 1 upward; a round that kills nobody is a stalemate. `-c` 1841 |
| 25 | ok | n/a | 1916 | 1856 | clj 2272 | flood fill over a neighbour list; a distance call per pair of points, through 2-collection `map` (wart 2). `-c` 2531 |

47 of the 49 answers agree directly with the user's solutions. Day 13 part 1 agrees with `p13.py` once its collision
check is fixed (above), and day 13 part 2 has no reference of the user's: an independent Python check agrees. Every day runs
in under 4 s, so no day needed a second algorithm for time. Day 21 part 2 would need a shortcut in any language, and
day 22 needed a wider margin.

## Warts

Ranked by how much they cost. Each repro is synthetic.

### 1. `lunula -c` makes most of the heavy days slower than the interpreter; `map` and `filter` lose 35–45%
- `-c` on the 10 slowest days: slower on 6 (day 6 942→1205 ms, 11 1495→1854, 19 1092→1552, 22 1189→1399,
  24 1532→1841, 25 1916→2531); about the same on 3 (9, 14, 15); faster only on day 18 (1881→1284). Build time is
  7–10 s per program.
- Repro (`cmap.lun`):
  ```
  (defn main []
    (let [v (vec (range 1000))]
      (let [t (*now*) n (reduce (fn [a _] (+ a (count (map inc v)))) 0 (range 10000))] (*println* "map inc" (- (*now*) t) "ms"))
      (let [t (*now*) n (reduce (fn [a _] (+ a (count (filter odd? v)))) 0 (range 10000))] (*println* "filter odd?" (- (*now*) t) "ms"))
      (let [t (*now*) n (reduce (fn [a _] (+ a (reduce + 0 v))) 0 (range 10000))] (*println* "reduce +" (- (*now*) t) "ms"))))
  ```
  Best of 3: `lunula cmap.lun` 145 / 223 / 82 ms; `lunula -c cmap.lun c && ./c` 198 / 322 / 18 ms. So `reduce`
  gains 4.5x compiled, but `map` is 37% and `filter` 45% slower. AoC code is mostly `map`/`filter`/`for`.
- Expected: compiled code at least as fast as the interpreter. A guess at the cause, not verified: the compiler
  inlines `map`/`filter` with a known function (the `inl[]` list in `lunula.c`), and the compiled program seems not
  to get that, or to call the callback through a slower path.
- Severity: **slow**. Worse than the known "`native` doesn't speed some shapes": here `-c` makes typical code slower.

### 2. `map` over two collections is 6–7x slower per element than over one
- Repro:
  ```
  (let [a (vec (range 1000)) b (vec (range 1000))] (time (count (map + a b))))   ; ~100 µs
  (let [a (vec (range 1000))] (time (count (map inc a))))                         ; ~17 µs
  ```
  On 4-element vectors (a 4-D Manhattan distance, day 25): `(sum (map #(abs (- %1 %2)) a b))` takes 765 ns, against
  160 ns written out as `(+ (abs (- (a 0) (b 0))) ...)`. `(count (map + a b))` alone is 770 ns, `(count (map inc a))` 160 ns.
  `mapv` and `mapcat` with several collections share the cost.
- Cause: `%map-many` in the prelude builds a fresh argument vector per element (a `reduce` over the collections)
  and `apply`s the function to it.
- Expected: a 2- and 3-collection case that calls `(f x y)` directly, as Clojure does.
- Severity: **slow**. Day 25 spends most of its 1.9 s here.

### 3. `max-key` / `min-key` keep the *first* of equal keys (Clojure keeps the last), and call `f` twice per item
- Repro:
  ```
  [(max-key count [1] [2]) (min-key count [1] [2])]             ;=> [[1] [1]]; Clojure gives [[2] [2]]
  (hold 0 (fn [*n*] (apply max-key (fn [x] (swap! *n* inc) x) (range 10)) @*n*))   ;=> 18 calls for 10 items
  ```
- `docs/from-clojure.md` lists `max-key` among things that are "the same". AoC tie rules (day 4's sleepiest minute,
  day 15's reading order) make tie-breaking matter. The prelude's
  `(reduce (fn [a b] (if (> (f b) (f a)) b a)) ...)` recomputes `(f a)` at every step.
- Expected: either Clojure's rule (last wins) or a sentence in the guide; and `f` called once per item.
- Severity: **wart** (silent difference) plus **slow** when the key is costly.

### 4. `LN_CACHE` rejects a fresh `mkdir`'d directory and does not create a missing one
- Repro:
  ```
  mkdir /tmp/c && LN_CACHE=/tmp/c lunula -e '((native (fn [x] (+ x 1))) 1)'
  ;=> error: compile: /tmp/c is not a directory only you can write [:type]
  LN_CACHE=/tmp/missing/sub lunula -e '((native (fn [x] (+ x 1))) 1)'   ; same message
  ```
  With the usual umask 002 the new directory is mode 0775, which the check refuses. `chmod 700` fixes it.
- Expected: create a missing directory with mode 0700; a message that says which check failed (missing, not ours,
  group-writable) and what to do; an error kind other than `:type`. `--help` lists `LN_CACHE` without the rule.
- Severity: **wart** (setup). (`-c` does not go through this check.)

### 5. Small error-message gaps met on the way
- `(int "12")` → `error: not a number [:type]`: no function name, no pointer to `parse-int`. Reported in 2015
  ("bit again from 2024"); still the same. I hit it on day 1 (`(map int lines)`).
- `~` outside a syntax-quote: `(peg-match ~(* "a" ,x) s)` (a Janet habit) →
  `error: undefined: unquote`, with the hint "def it (at top level) before code that runs uses it". The hint should say
  that `~` only means something inside `` ` ``.
- Severity: **wart** (errors), minor.

### Notes, not warts
- `hold` + `swap!` costs about 300 ns, as documented. In day 19 a `swap!` counter inside the device loop
  tripled its time (1.1 s → 3.5 s). The day-17 grid in a `hold`, updated by `swap! assoc`, stays in place and is fast.
- Non-tail recursion is fine to well over 100k frames (day 17's fall recursion, day 8's tree).
- `cons`, `seq?`, `take-last` are missing, as the guide says; `cons` has a good hint.

## No longer reproduces (from the 2015 report)

- **2015 wart 1** (`native`/`-c` emit uncompilable C past ~62 locals): the 62- and 70-local repros compile and run.
- **2015 wart 2** (`-c`: names from an `import` undefined at run time): days 16, 19 and 21 import `device.lun` and
  build and run under `-c`; the two-file repro prints `2`.
- **2015 wart 4** (bit ops): `bit-and`/`bit-or`/`bit-xor` take several arguments, `bit-not` exists,
  `(bit-shift-left 0 64)` is 0, `(bit-shift-right 8 65)` is 0, a negative count raises "the count is negative", and
  the overflow message names the call without suggesting floats.
- **2015 wart 6** (errors inside `hold`/`escape`/`all-results` lose the inner frames): now `in f, line 2`,
  `called from main`.
- **2015 wart 7** (compile errors point at the `defn`): an undefined name now shows its own line. In an imported file
  the location is still the importer's line (known).
- **2015 wart 8** (no permutations): `std/comb` has `permutations`, `combinations`, `subsets`. `true?` exists.
- Still as known: no `std/md5`; `(ord s i)` is an arity error; `-c` refuses `*println*` at top level;
  `(partition 2 1 xs)` is an arity error (documented).

## Things that were pleasant

- In-place updates did the heavy lifting with no ceremony: the marble circle as two int vectors (day 9), the
  scoreboard of tens of millions of digits (day 14), the water grid in a `hold` (day 17).
- Day 21: a generator (`*yield*`) consumed by a `hold` and stopped by `escape` reads like the problem statement.
- PEGs with `group`/`constant` parsed every input format of the year, including day 24's optional weak/immune lists.
- `std/heap` was enough for days 22 and 23. A million pushes take ~270 ms.
- Runtime errors point at the right line inside runs now.
