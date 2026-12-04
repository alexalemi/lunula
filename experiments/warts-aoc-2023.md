# Warts found solving Advent of Code 2023 in Lunula

Solutions: `experiments/aoc/2023/dNN.lun` (days 1–17). Each takes the input path as its first argument and
defaults to `~/projects/advent/2023/input/NN.txt`. `experiments/aoc/2023/run.sh NN` runs one and prints the wall time.
Binary: `/home/alemi/projects/lunula/lunula` as of 2026-12-04.

## Results

Times are whole-process wall clock, best of 3, in ms, startup included. Every reference figure is also a whole
process, so it includes Python's start and its numpy/regex imports. Days 02 and 08 need the `parse` package and ran
under `uv run --offline --with parse`, which adds about 29 ms. Where there is no `pNN.py`, the reference is the
user's Janet solution (`janet/pNN.janet`) or, for day 16, a Python script I wrote (not the user's).

| day | part1 ok? | part2 ok? | lunula ms | reference ms | reference |
|---|---|---|---|---|---|
| 01 | yes | yes | 26 | 131 | python p01 |
| 02 | yes | yes | 7 | 72 | python p02 (under uv) |
| 03 | yes | yes | 13 | 46 | python p03 |
| 04 | yes | yes | 7 | 24 | python p04 |
| 05 | yes | yes | 7 | 33 | python p05 |
| 06 | yes | yes | 771 | 17 | python p06. Not like for like: Python uses the closed form, Lunula counts all 41.7M hold times by brute force (~18 ns per iteration) |
| 07 | yes | yes | 11 | 26 | python p07 |
| 08 | yes | yes | 17 | 75 | python p08 (under uv) |
| 09 | yes | yes | 14 | 29 | python p09 |
| 10 | yes | yes | 12 | 160 | janet p10 |
| 11 | yes | yes | 7 | 514 | python p11 |
| 12 | yes | yes | 286 | 1030 | janet p12. An optional brute-force part 1 with `all-results` (`d12.lun INPUT brute`) takes 9.9 s for 5.8M candidates |
| 13 | yes | yes | 44 | 215 | janet p13 |
| 14 | yes | yes | 1115 | 49042 | janet p14 (my own Python version: 394) |
| 15 | yes | yes | 14 | 20 | janet p15 |
| 16 | yes | yes | 1097 | 1526 | my own Python (janet p16 did not finish in 120 s) |
| 17 | yes | yes | 797 | 2372 | python p17 |

Features used:
- PEGs: days 2, 3, 4, 8, 9, 12, 15.
- `match`: days 7 and 15.
- `memoize`: day 12. `all-results`: day 12. `escape`: day 13. `hold`: day 15. `std/csv`: day 15. `yields`: day 3. `->`: day 8.
- `for` with `:let`/`:when`, destructuring, `->>`, `cond`, `case`, `if-let`, `fnil`, `merge-with`, `keep-indexed`.
- In-place updates: day 16 keeps two flat vectors of 48k and 12k booleans and makes 0 copies over 440 searches.

## Warts, most bothersome first

### 1. A runtime error inside `main` (or any function) gives no line, no function and no trace
Repro, `e1.lun`:
```lunula
(defn f [x]
  (into {} [x]))

(defn main []
  (f [1 2 3]))
```
Output of `lunula e1.lun`:
```
error: conj: a map takes [key value] pairs [:invalid]
```
I expected a file:line (line 2) and the chain of calls, `main` → `f` → `into`. The message names `conj`, which the
program never calls. When the failing call comes from a top-level form instead of from `main`, the line shown is the
top-level form's (`3 | (def y (f 3))`), not the line of the error. Compile errors, such as an undefined name, do give
the right line. Every AoC program runs from `main`, so both runtime errors I hit in solutions (days 2 and 10) arrived with
no location at all.
Severity: wart (the worst one for daily use). Workaround: bisect by hand, or move code to the top level to get
the line of the form at least.

### 2. `memoize` and implicit arguments do not mix
a) Memoizing a function that prints breaks the program, with no location:
```lunula
(defn f [n] (*println* "f" n) n)
(def f (memoize f))
(defn main [] (f 1) (f 1))
```
```
error: f: expected 2 arguments, got 1 [:arity]
```
b) Under another name it runs, but it never caches, and nothing says so (it prints `f 1` twice):
```lunula
(defn f [n] (*println* "f" n) n)
(def g (memoize f))
(defn main [] (g 1) (g 1))
```
c) A function that uses a user implicit, such as a `hold` counter, cannot be memoized at the top level at all:
```lunula
(defn f [n] (swap! *c* inc) n)
(def g (memoize f))
```
```
error: *c* is not given here. It is an argument passed for you: bind it, as in (let [*c* ...] ...) [:type]
    2 | (def g (memoize f))
```
I expected (a) to work like (b), or to be refused at the `def` with a message about memoize. In practice: adding
one debug line, `(when (= i 0) (*println* "dbg" j))`, to day 12's memoized `ways` (`(def ways (memoize ways))`)
makes the whole program fail with `error: ways: expected 5 arguments, got 4 [:arity]`. There is no location, and
the message says nothing about the print or about memoize. With the (b) spelling the program would run, but
uncached, so exponentially. The docs do say memoize "keeps a value only when computing it asked nothing of the code
around". For (c), the rule "a function named as a value is wrapped with the ones in scope" is documented, but not
where you would look.
On the good side, a pure memoized function does cache inside `hold`, `escape`, `all-results` and `first-result`.
I checked this with a cold cache, one process per context: `fib 80` takes 0.04–0.06 ms in each.
Severity: bug (a) / wart (b, c). Workaround: keep memoized functions pure, and debug without printing.

### 3. A quoted PEG grammar with `~f` silently turns into a constant capture
```lunula
(peg-match '{:main (/ (<- :d+) ~(fn [x] 1))} "12")
```
```
[(unquote (fn [x] 1))]
```
Any grammar with functions in it must be backquoted. Since `(/ patt value)` with a non-function value replaces the
capture with that value, the mistake raises no error. In day 2 it turned up as a nonsense parse:
`[1 [(unquote (fn [& xs] ...)) ...]]`.
Expected: an error or warning when a `'`-quoted grammar contains `unquote`.
Severity: wart. Workaround: write the grammar with a backquote.

### 4. A map or set cannot be called with a default, though keywords and `get` can
```lunula
({:a 1} :b 0)   ; error: map call takes 1 argument [:invalid]
(#{1} 2 0)      ; error: map call takes 1 argument [:invalid]   (a set, but the message says "map")
(:b {:a 1} 0)   ; => 0
(get {:a 1} :b 0) ; => 0
("abc" 1)       ; error: not a function: "abc" [:type]   (vectors are callable, strings are not)
```
In Clojure, `(m k default)` is everyday code. I hit it on day 10 (`(pipes tile [])`), and with no line number
(wart 1) it took a while to find.
Severity: wart. Workaround: `(get m k default)`.

### 5. No way to split on whitespace; `str/split` takes no PEG, though `str/replace` does
```lunula
(str/split "a  b c" " ")          ; => ["a" "" "b" "c"]
(str/split "a  b c" '(some " "))  ; error: split: takes two strings [:invalid]
(str/split " a  b c")             ; error: str/split: expected 2 arguments, got 1 [:arity]
(str/replace "a1b22c" '(some :d) "#")  ; => "a#b#c"   (str/replace does take a PEG)
```
AoC inputs are full of numbers padded with spaces (day 4: `Card   1: 41 48 | 83 86`). I wrote
`(peg-match '(any (+ (number :d+) 1)) s)` as an `ints` helper in four files (days 4, 5, 6, 9). The error names `split`, while the call
was `str/split`. `(doc str/split)` says only "a function of 2 arguments".
Severity: missing. Workaround: the PEG `ints` helper above, with `(? "-")` added for negative numbers; or
`(remove empty? (str/split s " "))`.

### 6. No priority queue or sorted collection
Day 17 (Dijkstra) needs a min-queue. With no heap, no `sorted-map` and no `sorted-set`, I wrote a bucket queue: a
map from distance to a vector of states, scanned by increasing distance. It works because the costs are small
integers. It would not work for float or very spread-out costs, and a binary heap over a vector would have to be
written from scratch.
```lunula
(sorted-map 1 2)   ; error: undefined: sorted-map [:undefined]  (generic hint)
(sorted-set 1)     ; error: undefined: sorted-set [:undefined]
```
Expected: some ordered structure, such as a heap in the prelude or a `std/heap` library, or at least a hint that
names the workaround.
Severity: missing. Workaround: the bucket queue (`d17.lun`); `aoc/2021d15.lun` does the same.

### 7. `pow` gives a float for integer arguments, and there is `bit-shift-right` but no `bit-shift-left`
```lunula
(pow 2 3)            ; => 8.0
(bit-shift-left 1 3) ; error: undefined: bit-shift-left [:undefined]
(bit-shift-right 8 1); => 4
```
On day 4, `(sum (map #(pow 2 %) ...))` printed `22193.0`, which is not an accepted answer.
Severity: wart (`pow`) / missing (`bit-shift-left`). Workaround: `(int (pow 2 n))`, which is exact only below
2^53, or a loop of `(* 2 x)`.

### 8. The docs mention forms that do not exist
- The tour (§6) says "`defn`, `when`, `cond`, `and`, `or`, **`while`**, `for` and `match` are all macros written in
  Lunula". In fact `(while false 1)` raises `undefined: while`, with the hint "there is no while", and
  from-clojure.md lists `while` as missing.
- from-clojure.md, in its missing-functions table, says to use "earmuffed names and **`with`** for
  `binding`/`with-redefs`". `(doc with)` says "with is not defined".
- from-clojure.md says "Printing (`pprint`, `time` too) takes **`io` first**". In fact `(pprint {:a 1})` and
  `(time (+ 1 2))` take no io argument, and CLAUDE.md says there is no `*io*`.
- `*clock*` gives a bare float, `287866116.399279`, and is undocumented: neither its unit (milliseconds; `(*sleep* 100)` measures 100.08) nor its epoch is stated. `(doc *clock*)` says "*clock* is not defined".
Severity: doc.

### 9. A misleading message for a non-collection given to `map`
```lunula
(map inc 5)   ; error: not a map [:type]
```
It reads as "5 is not a hash map". Expected: something like "map: 5 is not a collection", as `count` does
(`count: not a collection`). The message also has no function name, unlike most others.
Severity: wart (message). Workaround: none needed once you know what it means.

### 10. `parse-int` treats leading and trailing whitespace differently
```lunula
[(parse-int " 3") (parse-int "3 ") (parse-int "+3")]   ; => [3 nil 3]
```
Leading space is accepted and trailing space gives `nil`. A number taken from an unstripped field fails silently,
and the `nil` then blows up later, far from the cause.
Severity: wart. Workaround: `str/trim` first.

### 11. `false?` and `true?` are missing, and the hint is the generic one
```lunula
(false? 1)
; error: undefined: false? [:undefined]
;   hint: nothing has that name here. def it (at top level) before code that runs uses it, or bind it with let
```
`cond->`, `while` and `loop` get tailored hints, such as "there is no cond->; use (let [x v x (if t (f x) x)] x)".
`false?`/`true?`, `gcd`, `bit-shift-left` and `sorted-map` get the generic one (checked for each). from-clojure.md does list them as missing.
Severity: missing / wart (hint). Workaround: `(filter identity (map not= a b))` instead of `(filter false? (map = a b))`.

### 12. Code that works one character at a time is slow, because each character is a new string
Day 14 runs 118 spin cycles of a 100×100 grid kept as row strings, and takes 1.1 s. Measured on the
initial grid, averaged over 20–50 calls (`*clock*` is in ms: `(*sleep* 100)` measures 100.08):
| operation, 100x100 grid | ms |
|---|---|
| `(apply map str rows)` (transpose) | 0.56 |
| `(map vec rows)` | 0.31 (about 30 ns per character) |
| tilt one direction (split on `#`, count `O`s, rebuild) | 1.7 |
| one spin cycle | 13.4 |

With no character type and no byte access other than one-character strings (`(get s i)` gives a string), there is
no cheap path for grid puzzles. It is much faster than the Janet reference (49 s), but about 3× slower than a
plain Python version of the same algorithm (my own, using `zip(*rows)`, `str.split` and `sorted`: 394 ms in all).
Severity: slow. Workaround: convert to vectors of vectors once (`(map vec (lines s))`), as on day 16, or use
`ord` to work with integers.

### 12b. `lunula -O` did not help on an integer loop
On day 6 part 2, a tail-recursive loop of 41.7M iterations doing `*`, `-`, `>` and `inc`, the plain run takes
790 ms and the `lunula -O` run 795 ms. The `--help` text says -O makes the run "faster, slower start". I expected a
visible gain on a hot loop of ints.
Severity: slow (mild). Workaround: none tried (`lunula -c` would be the next step).

### 13. `all-results` costs about 1 µs per leaf, 3.5× plain recursion
```lunula
(all-results (fn [*choose*] (let [xs (map (fn [_] (*choose* [0 1])) (range 16))] (if (= 0 (first xs)) xs (*choose* [])))))
```
This takes 67 ms for 2^16 leaves; the same enumeration by plain recursion takes 19 ms. Day 12 part 1 by brute force
(5.8M candidates, each building a string and running a PEG) takes 9.9 s; the memoized count takes 0.3 s for both
parts. It is nice that `*choose*` works inside a `map` callback. Recorded as a data point, not as a problem.
Severity: slow (mild).

### 14. Smaller things
- `gcd`/`lcm` are missing (day 8). Severity: missing. Workaround: write them in two lines.
- There is no string repeat (`(apply str (repeat k "O"))`) and no `str/reverse` (documented).
- Day 3's number scan uses `yields`; day 8 uses `->`. Both worked as documented. Raw `run` I only probed.
- The same functions go by two names: `split` and `str/split`, `lines` and `str/split-lines`. Error messages use
  the short name (`split: takes two strings`) even when the code called `str/split`.
- `(doc f)` for built-ins gives only the arity ("lines: a function of 1 argument").
- Destructuring a map pattern against a vector silently gives nil: `(let [{:keys [a]} [1 2]] a)` gives `nil`.
- `(sort [3 1])` on vectors is lexicographic: `(sort [[2 1] [1 5] [1 2 3]])` gives `[[1 2 3] [1 5] [2 1]]`. Clojure
  compares lengths first. Handy for AoC, but different.

## Things that went well (for balance)
- `match` with `[top & more]` and `[]`, and PEG `(constant :put)`, made day 7 and day 15 short and clear.
- `($)` position captures in a PEG made the day 3 number scan a one-liner.
- In-place updates work as promised: day 16 makes 0 copies, and is faster than CPython.
- Compile-time errors (undefined names, `cond->`, `loop`) have good, specific hints and line numbers.
- `std/csv` read the day 15 input in one call, and `hold` + `swap!` worked first time.
