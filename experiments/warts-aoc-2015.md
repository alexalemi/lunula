# Warts found solving Advent of Code 2015 in Lunula

Solutions: `experiments/aoc/2015/dNN.lun`. Each takes the input path as its first argument
(default `~/projects/advent/2015/input/NN.txt`) and prints `part1 N` / `part2 N`.
Binary: a frozen copy of `./lunula` taken 2026-12-04 08:52 (repo HEAD was `bf33e93`, with uncommitted
changes to `lunula.c` in the working tree, so the exact source is not pinned).

## Results

Lunula: whole-process wall time, best of 3 (day 4: one run). Reference: the user's solutions, run
offline. Days 1–5 and 7: `py/pNN.py`, one run, whole process (day 4 uses `hashlib`). The other days:
`clojure/pNN.clj` on the JVM (`clojure -M -e "(require 'pNN) ..."`), one run, whole process: **about
6 s of that is JVM start and loading the namespace's deps** (day 1 alone took 6.0 s), so only the
excess over ~6 s says anything about the algorithm. The Clojure column was measured while my
first day-4 run was going (same machine), so it is a rough comparison; day 4 was rerun alone. (bb could not run them: most have no `-main`,
and day 6 took 154 s.)

| day | part 1 | part 2 | lunula ms | reference ms | notes |
|---|---|---|---|---|---|
| 1 | ok | ok | 6 | py 24 | `escape` out of `reduce` for the first basement step |
| 2 | ok | ok | 5 | py 28 | |
| 3 | ok | ok | 9 | py 28 | sets of `[x y]`, `keep-indexed` for even/odd moves |
| 4 | ok | ok | 42190 | py 4815 | **MD5 written in Lunula** (no `std/md5`, wart 3). 12.6 µs per candidate, 3.9M candidates. Python's `hashlib` is C; the same algorithm in pure Python is 2.7x *slower* than Lunula (359 vs 131 ms on 9k candidates). `native` and `-O` gave nothing (wart 4); `-c` hit wart 1 |
| 5 | ok | ok | 9 | py 29 | |
| 6 | ok | ok | 1698 | clj 43769 | 1M-cell flat vector, `assoc` in place; 41M updates at ~40 ns. `(reduce ... (range x0 (inc x1)))` per row was ~20% slower than a self-calling row loop |
| 7 | ok | ok | 7 | py 30 | wire cache in a `hold` |
| 8 | ok | ok | 6 | clj 6719 | one PEG with `constant` counts the unescaped characters |
| 9 | ok | ok | 63 | clj 7346 | routes by `all-results`/`*choose*` (no `permutations`, wart 7) |
| 10 | ok | ok | 1853 | clj 25546 | `partition-by` + `mapcat`; a hand-written run-length loop is 750 ms (2.5x) |
| 11 | ok | ok | 913 | clj 9871 | |
| 12 | ok | ok | 10 | clj 6756 | `std/json` |
| 13 | ok | ok | 83 | clj 7058 | `all-results` again |
| 14 | ok | ok | 8 | clj 6511 | closed-form distance |
| 15 | ok | ok | 743 | clj 8756 | `for` over compositions of 100 |
| 16 | ok | ok | 5 | clj 6682 | `case` with a list of string constants |
| 17 | ok | ok | 67 | clj 8540 | `all-results` with `(*choose* [true false])` |
| 18 | ok | ok | 1411 | clj 9111 | flat vector, `mapv` per step with a `for` over neighbours |
| 19 | ok | ok | 6 | clj 6473 | `peg-find-all` for part 1; part 2 by the Rn/Ar/Y count formula |
| 20 | ok | ok | 1571 | clj 21014 | sieve over a vector of target/10 houses, in place |
| 21 | ok | ok | 5 | clj 6559 | `{true won false lost}` destructuring of `group-by` |
| 22 | ok | ok | 1482 | clj 13465 | DFS over spell choices, best-so-far in a `hold`; state as a map |
| 23 | ok | ok | 6 | clj 7055 | VM with `match` on `[:jie r off]` vectors |
| 24 | ok | ok | 530 | clj 9643 | subsets by `all-results`; smallest size first |
| 25 | ok | n/a | 4 | clj 7672 | modular exponentiation |

All 49 answers match the reference solutions (day 24: the reference prints the groups; their
products match).

Most 2024 warts are fixed in this binary: `first` on sets and maps, runtime errors now show the
line and the callers, `str/split` takes a PEG, `gcd`/`lcm`/`bit-shift-left` exist, `take` works on
strings, and the day-16 heap crash no longer reproduces.

## Warts

Ordered by severity.

### 1. `native` and `-c` emit C that does not compile for a function with more than ~62 locals
- Repro (`big.lun`, generated: one `let` with 62 bindings):
  ```
  (defn big [x] (let [a0 (+ x 0) a1 (+ x 1) ... a61 (+ x 61)] (+ a0 a1 ... a61)))
  (def nb (native big))
  ```
  `python3 -c "n=62; print('(defn big [x] (let [' + ' '.join(f'a{i} (+ x {i})' for i in range(n)) + '] (+ ' + ' '.join(f'a{i}' for i in range(n)) + ')))'); print('(def nb (native big)) (*println* (nb 1))')" > b62.lun`
  Output:
  ```
  error: C: error: expected ';' after expression
  /home/alemi/.cache/lunula/742b...c:182:3602: error: use of undeclared identifier 'i65'
  /home/alemi/.cache/lunula/742b...c:182:3629: [:invalid]
  ```
- Cause, from the generated C: registers are declared as `i64 iN; double fN; V uN;`, so register
  64 declares a variable named `i64`, which shadows the type `i64`; the next `i64 i65;` no longer
  parses. Hit by `lunula -c` on the day 4 program (16 C errors, the same `i64`/`i65` pattern);
  each of its named functions compiles alone with `native`, so the big function is one `-c`
  generates for the whole program. (The `-c` run used `LN_HOME` pointing at the repo's modified
  working tree, see wart 2; the `native` repro above needs no `LN_HOME`.)
- Expected: compiles. (Rename the registers, e.g. `r_i64`.) The error message also does not name the
  function, and ends in a bare `[:invalid]` where the C message was cut.
- Severity: **bug** (codegen).
- Workaround: split the function.

### 2. `lunula -c`: names from an `import` are undefined at run time
- Repro (two files in one directory):
  ```
  ; lib.lun
  (defn f [x] (inc x))
  ; m.lun
  (import "lib.lun" :as l)
  (defn main [] (*println* (l/f 1)))
  ```
  `lunula m.lun` prints `2`. `lunula -c m.lun m.bin && ./m.bin` builds, then prints
  `error: undefined: l/f`. The same program with `f` defined in `m.lun` works under `-c`.
- Expected: the compiled program includes what it imports, or `-c` refuses at build time.
- Caveat: this binary has no `lunula.c` beside it, so I ran `-c` with `LN_HOME` pointing at the
  repo's working tree (being edited). Programs without an import compiled and ran fine that way.
- Severity: **bug**.
- Workaround: put everything in one file for `-c`.

### 3. No MD5 (or any hash) in the standard library
- `(import "std/md5" :as m)` → `error: import: there is no std/md5 ...`. No `sha256` function either,
  though `lunula --sha256 FILE` exists in the binary.
- 2015 day 4 (and 2016 days 5, 14, 17) need MD5. Written in Lunula it is ~45 lines (in `d04.lun`)
  and correct on the RFC vectors, at ~11–13 µs per hash once tuned: 42 s for day 4 against 4.8 s
  for Python with `hashlib`.
- Expected: `std/md5` / `std/sha256` (hex digest of a string), or `md5` as a host-provided C
  function. The binary already computes SHA-256 for `--sha256`; it is just not reachable from code.
- Severity: **missing** (and the biggest time sink of the year).
- Workaround: `md5` and the tuned `first-word` in `experiments/aoc/2015/d04.lun`.

### 4. Bit operations: binary only, no `bit-not`, and shifts that disagree on out-of-range counts
- Repro:
  ```
  (bit-xor 1 2 3)          ;=> error: bit-xor: wrong number of arguments (3) [:arity]
  (bit-and 1 3 7)          ;=> same; also bit-or
  (bit-not 0)              ;=> error: undefined: bit-not (hint: did you mean bit-or ...)
  (bit-shift-left 4294967295 30)  ;=> error: integer overflow [:overflow]
                           ;   hint: integers are 61 bits; use a float (1.0 * x) for bigger numbers
  (bit-shift-left 0 64)    ;=> error: integer overflow
  (bit-shift-left 1 -1)    ;=> error: integer overflow
  (bit-shift-right 1 64)   ;=> 1      (the count is taken mod 64)
  (bit-shift-right 8 65)   ;=> 4
  (bit-shift-right 8 -1)   ;=> 0
  ```
- Expected: variadic `bit-and`/`bit-or`/`bit-xor` as in Clojure (MD5's `F`, `G`, `H` read
  `b ^ c ^ d`); a `bit-not`; one rule for shift counts outside 0..60 (an error naming the count, or
  0 for a right shift); `(bit-shift-left 0 64)` is 0. The overflow hint suggesting a float is wrong
  advice for a bit shift. For 32-bit work I masked before shifting:
  `(bit-shift-left (bit-and x (bit-shift-right 0xffffffff c)) c)`.
- Severity: **missing** / **wart** (the shift results are what C or Java would do, but undocumented).
- Workaround: nest the binary forms; `(bit-xor x 0xffffffff)` for a 32-bit not; mask before
  shifting left.

### 5. `native` gives no speedup on the MD5 step function
- Day 4's hot function `first-word` (61 steps of `bit-and`/`bit-or`/`bit-xor`/shifts on ints, reading
  three constant vectors `K`, `G`, `S` and a `cond` on the step): interpreted 8.5 µs per call,
  `(native first-word)` 8.8 µs. An earlier version passing each round's mix as a closure: 10 µs
  interpreted, 15 µs native (slower). A 1M-iteration loop mixing `bit-xor`, `bit-shift-right`,
  `bit-shift-left` and `bit-and`: 66–73 ms interpreted, 58–70 ms native. `-O`: same as plain.
- By contrast, small loops do gain: 3M iterations of `(bit-xor (+ x 7) (bit-and x 255))` 48→25 ms,
  of `(+ (bit-shift-right x 3) 1000)` 37→15 ms. So it is specific shapes (vector reads, `cond`,
  `bit-shift-left`, which can raise?) that drop out of the fast tier, silently.
- Expected: a way to see why a function did not get the fast tier (as `LN_DIS` shows bytecode),
  and the MD5 step, which is ints plus reads of constant int vectors, to be in it.
- Severity: **slow**.

### 6. Errors inside any run (`hold`, `escape`, `all-results`, `yields`) lose the inner frames
- Repro (`e1.lun`):
  ```
  (defn f [x]
    (+ x nil))
  (defn main []
    (*println* (all-results (fn [*choose*] (f (*choose* [1 2]))))))
  ```
  Output: `error: +: not a number: nil` with only `4 | (*println* (all-results ...` and
  `called from main, line 4`. The same `f` called from `map` reports `in f, line 2`, then
  `called from map`, `called from main, line 4`.
- Hit on day 9 (a destructuring slip inside the `walk` loop under `all-results`): the error pointed at
  the `let` in `main`.
- Not about resuming: `(all-results (fn [*choose*] (f 1)))` with no question asked, `(escape (fn
  [*return*] (f 1)))`, `(hold 0 (fn [*st*] (f 1)))` and `(yields (fn [*yield*] (*yield* 1) (f 1)))`
  all report only the line in `main` (`hold` adds `called from hold`); `in f, line 2` is lost.
  Days 7 and 22 run their whole search inside a `hold`, so any error there points at `main`.
- Expected: the frames inside the run's body (`in f, line 2`).
- Severity: **wart** (errors).

### 7. Errors found while compiling point at the `defn` (or the `import`), not the form
- Repro:
  ```
  (defn f [xs]
    (let [n (count xs)]
      (some true? xs)))        ; line 3
  ```
  → `error: undefined: true? [:undefined]` showing line 1, `(defn f [xs]`. Likewise
  `(bit-xor a b c)` on line 3 of a `defn` reports the arity error at the `defn` line.
- In a library the location is the importer's: with that `defn` in `x.lun`, `(import "x.lun" :as x)`
  reports `1 | (import "x.lun" :as x)`, `in a fn, line 1`, never naming `x.lun`.
- Expected: the file and line of the offending form. (Runtime errors now do this well.)
- Severity: **wart** (errors).

### 8. No `permutations`, `combinations` or `subsets`
- `(permutations [1 2 3])`, `(combinations [1 2 3] 2)` → `undefined`.
- Days 9, 13, 17, 21 and 24 need them. `all-results` with `*choose*` replaces them well (and lets
  the search prune), but each use is 6–8 lines of a self-calling `pick`, and the first thing a
  newcomer looks for is the function.
- Severity: **missing**.
- Workaround: `all-results` with a self-calling `pick` (see `d09.lun`, `d17.lun`).

### 9. `-c` refuses host names at a program's top level
- Repro: `top.lun` is `(*println* (inc 1))`. `lunula top.lun` prints 2; `lunula -c top.lun top.bin`
  → `error: *println* is not given here. ... The host gives it to a program's top level and main ...`.
- Expected: the same as the interpreter, or the message to say that a compiled program must use
  `main` (it currently says the top level *is* given it).
- Caveat: as in wart 2, `-c` ran with `LN_HOME` at the repo's modified working tree.
- Severity: **wart** (minor; all my solutions use `main`).
- Workaround: put the code in `main`.

### 10. No way to read byte i of a string as a number
- `(ord "abc" 1)` → arity error; `(get "abc" 1)` is `"b"`. MD5 needs the bytes: I used
  `(ord (subs s i (inc i)))`, which allocates a string per byte. A `(byte-at s i)`, or `ord` taking
  an index, would do.
- Severity: **missing** (minor).
- Workaround: `(ord (subs s i (inc i)))`.

### 11. `partition-by` + `mapcat` is 2.5x slower than a hand loop
- Day 10 (look-and-say, 5.1M digits at the end):
  `(vec (mapcat (fn [run] [(count run) (first run)]) (partition-by identity ds)))` 1.85 s total;
  a self-calling loop that `conj`es count and digit 0.75 s. Every run becomes a small vector, then a
  pair, then is copied by `mapcat`, then by `vec`.
- Severity: **slow** (mild).
- Workaround: the hand loop (kept the idiomatic version in `d10.lun`).

### Bit again from 2024
- `(partition 2 1 xs)` still an arity error (documented); I wrote `(map vector cs (rest cs))`.
- `true?` missing (documented), and wart 7 meant the message pointed at the wrong line.
- `(int "12")` → `error: not a number [:type]`, still without the function name (2024 wart 11).

## Things that were pleasant

- `all-results` + `*choose*` covered every search of the year (routes, seatings, containers,
  package groups), and `hold` for a best-so-far bound in day 22 was natural.
- `std/json` made day 12 a 10-line program.
- In-place `assoc` on vectors of millions of elements (days 6 and 20) with no special effort.
- Runtime errors now show the line and the chain of callers.
- Integer MD5 in Lunula runs 2.7x faster than the same code in CPython.
