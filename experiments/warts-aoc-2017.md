# Warts found solving Advent of Code 2017 in Lunula

Solutions: `experiments/aoc/2017/dNN.lun`. Days 10 and 14 share `knot.lun` (the knot hash), imported by
path. Each solution takes the input path as its first argument (default `~/projects/advent/2017/input/NN.txt`)
and prints `part1 X` / `part2 X`.
Binary: a frozen copy of `./lunula` (with `lunula.c` beside it, so `-c` and `native` work), taken
2026-12-04 around 10:15. The repo's HEAD at report time is `a7ea610` (committed 10:25, after the copy), with
other work in progress, so the exact source is not pinned. `LN_CACHE` pointed at a scratch directory.

## Results

Lunula: whole-process wall time, best of 3, plain and with `-O` (runs alternated). `-c`: the compiled
binary's run time, best of 3, on the days I tried (a second, alternated measurement is in wart 1). Every run's output (plain, `-O` and `-c`) was compared
with the reference answers. Reference: the user's Clojure solutions (`clojure/pNN.clj`), one run each
under `java ... clojure.main`, whole process: **about 650 ms of each is JVM start** (an empty
`clojure.main -e nil` took 647 ms). Their Rust days 1 and 2 ran in 4 ms; their Python day 12 in 46 ms. All
three agree with the Clojure answers. Day 25 has no part 2.

| day | part 1 | part 2 | ms | -O ms | -c ms | reference ms | notes |
|---|---|---|---|---|---|---|---|
| 1 | ok | ok | 5 | 4 | | 892 | |
| 2 | ok | ok | 5 | 4 | | 1166 | `for` with a pair of rows for the divisible pair |
| 3 | ok | ok | 4 | 4 | | 1259 | part 1 by arithmetic; part 2 walks the spiral with a map of `[x y]` |
| 4 | ok | ok | 8 | 8 | | 1028 | sorted letters per word, `set` for duplicates |
| 5 | ok | ok | 1513 | 1608 | 1338 | 1178 | jumps through a vector updated in place; the change rule is a closure. The one day slower than the JVM reference once JVM start is subtracted |
| 6 | ok | ok | 14 | 14 | | 955 | map of seen states to the step |
| 7 | ok | ok | 7 | 7 | | 874 | PEG per line; the fix found by `raise`/`catch` from the deepest unbalanced node |
| 8 | ok | ok | 6 | 5 | | 819 | comparison strings mapped to functions |
| 9 | ok | ok | 4 | 5 | | 800 | one self-calling pass over the bytes |
| 10 | ok | ok | 14 | 15 | 19 | 1369 | `knot.lun`; reversal by swaps with `assoc` in place |
| 11 | ok | ok | 12 | 12 | | 857 | cube coordinates |
| 12 | ok | ok | 7 | 7 | | 888 | `difference` on the set of programs left |
| 13 | ok | ok | 610 | 491 | 744 | 3331 | brute-force delay search with `some`; a hand loop was no faster |
| 14 | ok | ok | 638 | 613 | 826 | 3368 | 128 knot hashes (~5 ms each); flood fill on a flat vector |
| 15 | ok | ok | 4717 | 4879 | 3412 | 31689 | 45M generator steps. The steps are closures passed to the loop: inlining them is 30% faster (603 vs 414 ms on 10M) |
| 16 | ok | ok | 184 | 183 | | 2306 | the dance repeats: positions kept until the start comes back |
| 17 | ok | ok | 1465 | 1540 | 1514 | 5178 | part 1 inserts by `slice`+`into` (no insert-at, known); part 2 a 50M-step int loop |
| 18 | ok | ok | 51 | 48 | | 1287 | **each program is a run** asking `(*io* :snd v)` / `(*io* :rcv x)`; part 1 answers with `hold` and `escape`, part 2 steps two paused runs with queues |
| 19 | ok | ok | 5 | 5 | | 993 | |
| 20 | ok | ok | 751 | 776 | 910 | 2090 | part 1 in closed form at a large t; part 2 simulates 1000 ticks with `frequencies` of positions |
| 21 | ok | ok | 830 | 829 | 900 | 17332 | rules entered under the 8 symmetries; `(apply map str blocks)` joins blocks into rows. Wrote a `reductions-of` (no `reductions`) |
| 22 | ok | ok | 2218 | 2209 | 2666 | 5292 | 10M updates of a map keyed by `[x y]`, ~220 ns each |
| 23 | ok | ok | 28 | 27 | | 873 | runs the program's setup in the VM to get b and c, then counts composites |
| 24 | ok | ok | 251 | 258 | 236 | 2460 | one DFS, used parts as bits of an int (`bit-test`), parts indexed by port. The first version (remove the part by `slice`+`into`, scan all parts, a separate search for each puzzle part) took 2925 ms, and 3942 ms with `-O` |
| 25 | ok | n/a | 1280 | 1236 | 1538 | 5146 | blueprint parsed by one PEG grammar; tape as a map of position to 1 |

All 49 answers match. (The reference day 4 part 2 compares sets of letters rather than sorted letters and
fails its own example; recomputed the right way, it gives the same answer on this input.)

## Warts

Ordered by severity.

### 1. `-c` is slower than the interpreter on most of the days tried, and `native` slows simple int loops down
- Known: "`native` not speeding some shapes". This is wider than that: compiled code is *slower* than the
  interpreter on 6 of the 9 days I built with `-c`, and on plain int loops.
- Whole programs, ms, best of 3, interpreter and `-c` binary alternated: day 13 666 → 818, day 14 669 → 822,
  day 20 780 → 938, day 21 864 → 932, day 22 2.4 s → 2.7 s, day 25 1324 → 1483. Gains: day 15 5215 → 3341,
  day 5 1639 → 1348; day 24 251 → 236. Day 10 (14 → 19 ms) is too short to tell.
- Repro, collection-heavy (`b14.lun`, flood fill of a flat 512×512 vector, 20 times):
  ```
  (defn fill [g]
    ((fn go [g stack]
       (if (empty? stack) g
         (let [j (peek stack) stack (pop stack)]
           (if (= 0 (g j)) (go g stack)
             (go (assoc g j 0)
                 (into stack (keep (fn [[ok k]] (when ok k))
                                   [[(>= j 512) (- j 512)] [(< j 261632) (+ j 512)]
                                    [(> (mod j 512) 0) (dec j)] [(< (mod j 512) 511) (inc j)]])))))))
     g [0]))
  (defn main [] (*println* (reduce (fn [acc _] (+ acc (count (filter zero? (fill (vec (repeat 262144 1)))))))
                                   0 (range 20))))
  ```
  Best of 3, alternated: plain 2967 ms, `-O` 3097, `-c` 3842 (30% slower). A map keyed by `[x y]`, 5M
  updates: 873 / 899 / 933. An int loop, `(mod (* a 16807) 2147483647)` twice per pass inlined, 10M passes:
  414 / 427 / 489.
- Repro, int loops under `native` (one process per line; the file is these defs, then for the native run
  `(def lpN (native lpN))`, then `(defn main [] (let [t0 (*now*) r (lpN 1 0 20000000)] (*println* (- (*now*) t0))))`):
  ```
  (defn lp1 [a i n] (if (= i n) a (lp1 (+ a 1) (inc i) n)))
  (defn lp2 [x i n] (if (= i n) x (lp2 (bit-xor (+ x 7) (bit-and x 255)) (inc i) n)))
  (defn lp3 [a i n] ((fn go [a i] (if (= i n) a (go (+ a 1) (inc i)))) a i))
  (defn lp4 [a i n] ((fn go [a i] (if (= i n) a (go (mod (* a 16807) 2147483647) (inc i)))) a i))
  ```
  ms, best of 3, interpreter / `native` / `native` with `LN_NOFAST=1`: lp1 331 / 414 / 408, lp2 591 / 695 / 677,
  lp3 250 / 303 / 294, lp4 324 / 326 / 323. `LN_NOFAST` changes nothing, so the fast tier does not seem
  to engage on any of them; native is up to 25% slower. (The 2015 report saw 2x on a loop like lp2, but
  I do not know its exact form, so I do not call this a regression.)
- Expected: compiled code at least as fast as the interpreter; int-only self loops in the fast tier.
- Severity: **slow**.

### 2. `native` refuses an `LN_CACHE` directory made by plain `mkdir`
- Repro: `mkdir c2; LN_CACHE=$PWD/c2 lunula -e '(defn f [x] (inc x)) ((native f) 1)'`
  → `error: compile: /…/c2 is not a directory only you can write [:type]`.
- Under the usual umask 002 (Ubuntu's default for users), `mkdir` makes a group-writable directory, so the
  first thing anyone does with `LN_CACHE` fails. `chmod 700` fixes it.
- Expected: the message says it is about permissions and gives the fix (`chmod go-w`). The error kind should
  not be `:type`. Or accept a group-writable directory the user owns. (`-c` builds worked with the same
  directory.)
- Severity: **wart** (setup).

### 3. No way to list the names that exist, and several built-ins have no doc
- `(apropos "")`, `(dir)`, `(ns-publics …)` and `(%globals)` are all undefined. To find out that `bit-test`,
  `bit-not`, `byte`, `digest` and `entries` exist I grepped `lunula.c`.
- `(doc digest)` → `digest: a built-in function of 1 argument`; the same for `byte` and `dedupe`.
  `digest` takes any value (`(digest 1)` works) and gives 64 hex digits, but `(digest "")` is not the
  SHA-256 of the empty string, so it is not the hash the known "no md5/sha" item asks for. What it hashes
  is not written anywhere a program can see. `(byte 97)` is `"a"`, and `(byte "a")` raises, which is the
  opposite of what the name suggests to someone looking for a byte accessor.
- Expected: an `apropos` (or `(doc "bit")` searching), and a doc line for every built-in.
- Severity: **missing**.

### 4. `~` outside a quasiquote: the error names `unquote` with the generic "undefined" hint
- Repro: `(def x 1) ~(a ~x)` → `error: undefined: unquote [:undefined]` and the hint
  `nothing has that name here. def it ...`. I wrote `~` for the backquote out of habit, in a PEG built from parts
  (day 18).
- Expected: `~ (unquote) outside a quasiquote; did you mean \`(...)?`.
- Severity: **wart** (errors, minor).

### Bit again (documented)
- `cond->` is missing (day 14's neighbour list); the error's hint suggests the right rewrite.
- `reductions` is missing (day 21 needed every generation); wrote `reductions-of` with `reduce` and `peek`.
- No vector insert-at or remove-at (known): day 17 inserts with `slice`+`into`, and day 24's first
  version removed a part that way.
- `(partition 2 1 xs)` is still an arity error (documented).

## Earlier warts that no longer reproduce

Checked against the 2015 report's repros on this binary:

- 2015 #1, `native`/`-c` C for a function with more than ~62 locals: the 62-binding `big` now compiles
  and gives the right sum.
- 2015 #2, `lunula -c` losing imported names: days 10 and 14 import `knot.lun` and compile and run
  correctly under `-c`.
- 2015 #4, bit operations: `bit-and`, `bit-or` and `bit-xor` take 3 arguments, `bit-not` exists,
  `(bit-shift-left 0 64)` is 0, and a negative shift count raises
  `bit-shift-right: takes an integer and a count >= 0`.
- 2015 #6, frames lost inside runs: an error in `f` called under `all-results`, `escape`, `hold` or
  `yields` now shows `in f, line 2`.
- 2015 #7, compile-time errors pointing at the `defn`: `undefined: frob` and a wrong-arity `bit-test` now
  show the line of the form. (In an imported file, the importer's line is still shown, as known.)
- 2015 #8, no permutations: `std/comb` has `permutations`, `combinations` and `subsets`.

Still reproduce: `-c` refusing top-level `*println*` and `(ord "abc" 1)` (both known); `(int "12")` →
`error: not a number [:type]` with no function name (2024 wart 11).

## Things that were pleasant

- Runs fit day 18 exactly: the VM asks `*io*`, part 1 answers with `hold` + `escape`, part 2 keeps two paused
  programs as values and resumes each when its queue has input. No threads, no channels, ~30 lines.
- PEGs did all the parsing, including day 25's blueprint as one grammar, and quasiquote builds a PEG from
  parts.
- `import` resolves a path against the importing file, so `knot.lun` works from any working directory.
- 10M updates of a map keyed by `[x y]` in 2.2 s (day 22) and in-place vector updates needed no special
  effort. Every day but day 5 is faster than the JVM reference, even with JVM start subtracted.
