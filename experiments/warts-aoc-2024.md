# Warts found solving Advent of Code 2024 in Lunula

Solutions: `experiments/aoc/2024/dNN.lun`. Each takes the input path as its first argument
(default `~/projects/advent/2024/input/NN.txt`) and prints `part1 N` / `part2 N`.
Binary: `/home/alemi/projects/lunula/lunula` as of 2026-12-04.

## Results

Lunula: whole-process wall time, best of 3. Python: the user's `pNN.py`, one run, whole process;
those include their embedded example asserts (and a tqdm bar on day 6), so they are a rough
comparison only. Algorithm differences that matter are noted (I read p06, p09 and p23).

| day | part 1 | part 2 | lunula ms | python ms | notes |
|---|---|---|---|---|---|
| 1 | ok | ok | 7 | 37 | reads with `std/fs` `read-lines` |
| 2 | ok | ok | 13 | 63 | |
| 3 | ok | ok | 6 | 50 | PEG with `constant`/`group`, `match` on the ops |
| 4 | ok | ok | 118 | 102 | grid as map `{[r c] ch}` |
| 5 | ok | ok | 8 | 44 | `sort` with a rule-set comparator; `{true good false bad}` destructuring of `group-by` |
| 6 | ok | ok | 1426 | 5482 | tuned: int positions, states only at turns. My first version, the same algorithm as p06.py (set of every position+direction state), took 7400 ms: **slower than the Python** (`-O` 7230, `-c` 6530) |
| 7 | ok | ok | 34 | 44 | backwards search with `first-result` / `*choose*` |
| 8 | ok | ok | 7 | 26 | `for` with `:let`/`:when` |
| 9 | ok | ok | 25 | 1850 | in-place `assoc` on a 95k vector; part 2 uses per-size cursors (p09.py scans the deque for each file) |
| 10 | ok | ok | 17 | 48 | part 1 `all-results`, part 2 `memoize`; globals read from `*args*` at top level |
| 11 | ok | ok | 82 | 107 | `memoize` on two arguments |
| 12 | ok | ok | 82 | 1018 | BFS with a vector as queue; `hold` for the seen set |
| 13 | ok | ok | 6 | 28 | Cramer's rule |
| 14 | ok | ok | 458 | 2093 | `escape` out of a `doseq`. `(native at)` and `-c`: no gain (wart 8) |
| 15 | ok | ok | 55 | 66 | `match` on cell contents, BFS of cells to push |
| 16 | ok | ok | 187 | 3332 | Dijkstra with a binary heap written in Lunula (no priority queue); hit the crash in wart 0 |
| 17 | ok | ok | 8 | 43 | VM with `match`; part 2 octal digits by `first-result` |
| 18 | ok | ok | 22 | 215 | BFS by frontier sets + bisection |
| 19 | ok | ok | 125 | 334 | `memoize` over a global towel list (335 ms if the list is an argument) |
| 20 | ok | ok | 495 | 6616 | flat int positions, time vector; `-c` slower (wart 8) |
| 21 | ok | ok | 7 | 34 | `memoize` on [keys depth] |
| 22 | ok | ok | 636 | 2864 | two 130321-element vectors updated in place inside nested loops (Python needs `toolz`: ran with the repo's .venv) |
| 23 | ok | ok | 375 | 50 | Bron-Kerbosch on sets without a pivot (p23.py uses a pivot, so this is not like for like) |
| 24 | ok | ok | 7 | 474 | memoized wire values; part 2 by adder-structure rules |
| 25 | ok | n/a | 59 | 53 | |

All 49 answers match the Python reference (days 1–25; day 25 has one part).

## Warts

Ordered roughly by how much they bothered me.

### 0. Crash: heap corruption from `((fn loop [a i] ...) (conj h x) (count h))`
- Repro (no input needed):
  ```
  (defn push [h x]
    ((fn up [a i] (if (= i 0) a (up (assoc a i 0) 0)))
     (conj h x) (count h)))
  (count (reduce push [] (range 100)))
  ```
  Output (from a file and from `lunula -e`; the same with `-O` and with `LN_NOINPLACE=1`):
  ```
  realloc(): invalid next size
  Aborted (core dumped)
  ```
  `(range 66)` gives 66; `(range 67)` and up crash (malloc also reports
  `corrupted size vs. prev_size` in variants). `lunula-asan` runs the same file fine (prints 100,
  exit 0) and reports nothing, so ASan does not see it. Small cases give correct values.
  Needed: a named `fn` applied on the spot (the loop form), one argument `(conj h x)` and a later
  argument still reading `h`, and a self call that `assoc`s. Same shape through `(fn again ...)`
  instead of `reduce` crashes too. With `(defn step [a i] ...)` instead of the inline named fn: fine.
  With `(let [n (count h)] ((fn up ...) (conj h x) n))`: fine.
- Hit on day 16: a binary-heap `heap-push` written the obvious way (`(conj h x)` then sift up from
  `(count h)`) aborted the process on the real input after ~66 pushes.
- Expected: no crash. My first guess was `conj` updating `h` in place while the next argument still
  reads it, but it still crashes with `LN_NOINPLACE=1`, so it is something else in how the inline
  loop's arguments are set up (the crash appears where the vector grows past 64).
- Severity: **bug (crash)**.
- Workaround: compute `(count h)` in a `let` before the call.

### 1. `first` (also `second`, `last`) on a set or map gives `(get coll 0)`: nil, or a wrong value
- Repro:
  ```
  (first #{7 8})     ;=> nil
  (first #{0 9})     ;=> 0          ; because 0 is a member
  (second #{1 9})    ;=> 1          ; because 1 is a member
  (last #{1 2 3})    ;=> 2          ; (get s 2)
  (first {0 :a})     ;=> :a
  (first {:a 1})     ;=> nil
  ```
  The prelude defines `(defn first [v] (get v 0))`, `(defn last [v] (get v (- (count v) 1)))`.
- Expected: an element / entry (the docs say every sequence function takes a vector, a map as
  its entries, or a set), or an error. Silently wrong answers are the worst case.
- Hit on day 12 (`(first todo)` on a set of unvisited cells): surfaced much later as
  `+: not a number: nil` with no location (see 2).
- Severity: **bug**.
- Workaround: `(first (vec s))` (O(n)), or restructure to walk `(keys g)`.

### 2. Runtime errors inside functions carry no location, no function name, no stack
- Repro (`err.lun`):
  ```
  (defn f [x]
    (+ x nil))
  (defn g [x] (inc (f x)))
  (defn main []
    (*println* (g 1)))
  ```
  Output:
  ```
  error: +: not a number: nil [:type]
    hint: a nil reached arithmetic: a missing map key, (first []) or an if without an else?
  ```
  With the call at top level instead of in `main`, the only line shown is the top-level form's
  (`3 | (*println* (f 1))`), never the line inside `f`.
- Expected: the line of the failing form, or at least the function names on the way. The tour
  (§16 "Errors that help") says "Every error prints its message, its kind ..., the source line".
  No `LN_*` variable turns on a trace (grepped lunula.c).
- Severity: **wart** (the doc claim makes it a doc bug too). In a 60-line AoC program this
  turns every nil into a bisection hunt.
- Workaround: `dbg`/`*eprintln*` bisection.

### 3. The documented `(def f (memoize f))` idiom breaks when `f` uses an earmuffed name
- Repro:
  ```
  (defn f [n] (*println* "computing" n) (* n 2))
  (def f (memoize f))
  (defn main [] (*println* (f 3)))
  ```
  Output: `error: f: expected 2 arguments, got 1 [:arity]` (no location).
  Same with a `hold` counter: `(defn fib [n] (swap! *calls* inc) ...) (def fib (memoize fib))`
  called inside `(hold 0 (fn [*calls*] (fib 25)))`.
- Expected: either it works (and just doesn't cache, as documented for functions that ask), or a
  clear error at the `def` saying memoize cannot wrap a function with implicit arguments.
  `(def mf (memoize f))` under a different name runs (and recomputes each time, as documented).
  The arity error names the user's function and an arity the user never wrote (the hidden one).
- Severity: **bug** (confusing message for a natural thing: adding a debug print to a memoized fn).
- Workaround: remove the print / state from the memoized function.

### 4. No built-in whitespace split (only a PEG)
- Repro:
  ```
  (str/split "3   4" " ")         ;=> ["3" "" "" "4"]
  (str/split "a  b" '(some :s))   ;=> error: split: takes two strings [:invalid]
  (str/split "a b  c" #" +")      ;=> ["a b  c"]   (documented trap, still bites)
  (words "a b")                   ;=> undefined
  ```
- Expected: a `words`/`str/split-ws`, or `str/split` taking a PEG the way `str/replace` does.
  Day 1's input is the first thing everyone parses.
- Severity: **missing**.
- Workaround: a PEG. I used `(peg-match '(any (+ (number (* (? "-") :d+)) 1)) s)` as an
  `ints` helper on most days (it is good once you have it), or
  `(peg-match '(any (+ (<- (some (if-not :s 1))) 1)) s)` for words.

### 5. `lines` silently drops blank lines; `str/split-lines` does not
- Repro:
  ```
  (lines "a\n\nb")            ;=> ["a" "b"]
  (str/split-lines "a\n\nb")  ;=> ["a" "" "b"]
  (str/split-lines "a\r\nb")  ;=> ["a\r" "b"]
  ```
- Expected: two names for the same thing to behave the same, or the difference documented
  (`lines` is `(filter (fn [l] (not= l "")) (split s "\n"))` and isn't in any guide). Code that
  finds the blank line between the two sections of an AoC input with `lines` gets nothing.
- Severity: **wart**/**doc**.
- Workaround: `(str/split text "\n\n")` for sections (works well).

### 6. `take`, `drop`, `rest`, `reverse` refuse strings and sets, with an internal function's name
- Repro:
  ```
  (take 2 "abc")    ;=> error: slice: not a vector [:type]
  (rest "abc")      ;=> error: slice: not a vector [:type]
  (take 2 #{1 2 3}) ;=> error: slice: not a vector [:type]
  (reverse #{1 2})  ;=> error: nth: not a vector [:type]
  (peek #{1})       ;=> error: peek: not a vector [:type]
  ```
  while `(butlast "abc")` gives `["a" "b"]`, `(map-indexed vector "ab")` and `(sort #{3 1})` work,
  and `(drop-while odd? #{1})` works.
- Expected: the guide says strings and sets "work as collections" for sequence functions; either
  they all do, or the error names the function called (`take`) and says to `vec` first.
- Severity: **wart**.
- Workaround: `(vec s)` first.

### 7. `doc` on built-ins says only the arity
- Repro: `(doc sort)` → `sort: a function of 1 or more arguments`; likewise `first`, `hold`,
  `first-result`, `peg-match`, `str/split`, `native` (`a built-in function of 1 argument`).
- Expected: one line of what it does: does `sort` take a comparator, and is it a boolean or
  -1/0/1 one? (Both work, I found by trying.) What does `first-result` return when nothing is found?
- Severity: **doc**.
- Workaround: read the prelude source in lunula.c.

### 8. `lunula -c` and `native` made tuned AoC code slower, not faster
- Numbers: whole process, ms, interpreter and the `-c` binary run alternately, 4 runs each:
  | day | interpreter | `-c` binary |
  |---|---|---|
  | 6 (ints, string `get`, set of ints) | 1353–1437 | 1790–1806 |
  | 11 (`memoize`, `str`, `parse-int`) | 82–86 | 87–96 |
  | 14 (int arithmetic, `mod`, set of pairs) | 449–468 | 509–537 |
  | 20 (int arithmetic over a vector) | 497–507 | 524–569 |
  - In-process `native` on the hot function, after the first run has cached the build:
    day 14 `(def at (native at))` 449–454 (interp 449–468); day 6 `(def walk (native walk))`
    1528–1533 (interp 1353–1437). The first run, which compiles, adds ~0.4–0.9 s.
  - The naive day 6 (sets of `[[r c] [dr dc]]`): interp 7.45 s, `-c` 6.53 s — the only gain, 12 %.
  - Each `lunula -c` build took 4.5–7.2 s.
- Expected: compiled code at least as fast as the interpreter. The tour shows 2–5x on fib and
  loops; on AoC-style code (vectors, sets, maps, strings, closures) it is 0–30 % slower.
- Severity: **slow**.
- Workaround: none needed; just don't bother with `-c` for this kind of code.

### 9. `def` inside `main` is refused, so a program whose globals come from `*args*` reads them at top level
- Repro: `(defn main [] (def grid 1))` → `error: def belongs at top level; let makes local names [:invalid]`.
- This is by design and the message is good. But for AoC style (`grid` global used by many small
  functions, `(def f (memoize f))` over it) the input must be read at the top level with
  `(def path (or (first *args*) "..."))`, which works (the top level sees `*args*`), while the
  other days read it in `main`. Two patterns for one job.
- Severity: **wart** (minor).

### 10. Data passed as a map to small helpers costs ~3x plain arguments in a hot loop
- Microbenchmark, 3M calls: `(defn f1 [{:keys [a b]} x] ...)` 149 ms, `(defn f2 [m x] (+ (m :a) (m :b) x))`
  174 ms, `(defn f3 [a b x] ...)` 54 ms.
- On day 6: helpers taking `{:text :n}` and reading a cell with `subs` 3.5 s;
  `get` instead of `subs` 2.8 s; helpers inlined with plain arguments 1.35 s. So both `subs`
  allocation and map lookups matter; `{:keys}` destructuring itself is not the problem.
- Severity: **slow** (mild; expected for a dynamic language, but worth a line in a perf guide).

### 11. Missing small numeric helpers
- `gcd`, `lcm`, `bit-shift-left` (while `bit-shift-right` exists), `integer?`, `count-by`/`count-if`,
  `index-of` on vectors, `digit?`, `zip`/`transpose` (`(apply map vector rows)` works).
- `(int "5")` → `error: not a number [:type]` (no function name).
- Severity: **missing**.

### 12. `memoize` keys hash whole arguments every call
- Day 19 with the towel list (~450 strings) as a memoized function's argument: 335 ms; the same
  function reading a global list: 125 ms. The vector is hashed on every call even though it never
  changes.
- Severity: **slow** (mild). Workaround: a global, read at top level (see 9).

### 13. Same algorithm, slower than CPython on day 6
- p06.py and my first d06 both keep a set of every (position, direction) state per trial obstacle.
  Python (complex-number positions, tuple states): 5.5 s including tqdm. Lunula (`[r c]` vectors,
  `[p d]` states in a set): 7.4 s. Sets of small vectors seem to be the cost (hash + allocate a
  vector per step). With int-encoded states it drops to 1.4 s.
- Severity: **slow**. Workaround: encode coordinates as ints (`(+ (* r stride) c)`).

### 14. Smaller things
- `(sort > ["b" "a"])` → `error: cannot order values that are not numbers [:type]`; the message names
  neither `>` nor `sort`. `(sort ["b" "a"])` works; for descending strings, `(reverse (sort ...))`.
- `cond->` is missing (documented) — I reached for it on day 16 for "add this successor only
  if not a wall"; `(into [...] (when ok [x]))` does it.
- `(update {} :a inc)` fails as `error: +: not a number: nil` — names `+`, not `inc`/`update`.
- `(ord "λ")` → 206: the first byte, silently. `(byte 98)` → `"b"`, the same as `(char 98)`; `byte`
  sounds like it should go the other way (string → int), and `(byte "abc" 1)` is an arity error.
- The overflow hint says `use a float (1.0 * x)`: infix, in a Lisp.
- An integer literal over 2⁶⁰ (`4611686018427387904`) is an `:overflow` error at read time,
  with the same arithmetic hint.
- `(apply max [])` / `(max)` → arity error; no way to give a default (Clojure is the same).
- `(str/split-lines "a\r\nb")` keeps the `\r`.
- `(do (import "std/fs" :as fs) (fs/read-lines p))` in one `-e` form → `undefined: fs/read-lines`
  (the form is compiled before the import runs); fine as two top-level forms.
- `fs/read-lines` on a missing file reports `error: *slurp*: cannot open /nonexistent [:io]`: the
  host op, not the function called, and no location.

## Things that were pleasant

- PEGs with `constant`, `group` and `number` replaced every regex (day 3 in one grammar).
- In-place `assoc` makes the two-pointer compaction on day 9 (95k-element vector) take 25 ms total.
- `first-result`/`all-results` with `*choose*` read naturally for day 7 and day 10.
- Map destructuring with non-keyword keys, `{true good false bad}`, on a `group-by`.
- `escape` from inside `doseq` (day 14).
- Startup is ~2 ms, so small days run in single-digit ms.
