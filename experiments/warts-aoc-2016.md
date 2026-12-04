# Warts found solving Advent of Code 2016 in Lunula

Solutions: `experiments/aoc/2016/dNN.lun`, plus `md5.lun` (MD5 in Lunula, imported by days 5, 14 and 17). Each
takes the input path as its first argument (default `~/projects/advent/2016/input/NN.txt`) and prints
`part1 X` / `part2 X`. Days 5 and 14 run part 2 only when the second argument is `full` (it takes minutes).
Binary: the frozen copy `frozen-r2/lunula` (with its `lunula.c`), taken 2026-12-04 while the repo's
`lunula.c` was being changed (repo HEAD `f85b608`, working tree modified), so the exact source is not pinned.

## Results

Lunula: whole-process wall ms, best of 3 (days 5 and 14: one run). Reference: the user's solutions run offline,
one run, whole process: days 1–4 `py/pNN.py` (~20 ms of Python start; days 3–4 import numpy, ~100 ms),
days 6–25 `clojure/pNN.clj` through `java -cp` with the cached classpath (~0.5 s JVM start plus ~1 s loading
`util`; day 13 loads clerk, ~7 s). Day 23 part 2 and day 25 in the reference are closed forms worked out in
comments; they agree with the simulation here. The machine had 16 cores and other jobs running (other agents,
and my own long MD5 runs overlapped the day 5 timings), so treat small differences as noise.

| day | part 1 | part 2 | ms | -O ms | reference ms | notes |
|---|---|---|---|---|---|---|
| 1 | ok | ok | 8 | 7 | py 23 | every block walked; `escape` out of `reduce` at the first repeat |
| 2 | ok | ok | 8 | 8 | py 25 | keypads as vectors of strings |
| 3 | ok | ok | 8 | 8 | py 135 | `(apply map vector three)` for columns |
| 4 | ok | ok | 19 | 19 | py 170 | PEG parse; `sort-by` on `[(- n) ch]` |
| 5 | ok | ok | 154145 | 161645 | none | **part 1 only by default** (154 s); both parts 249 s with `full` (26.3M hashes at ~9.5 µs). No runnable reference (py/clj stubs, nim not installed): checked against a hashlib script |
| 6 | ok | ok | 6 | 6 | clj 918 | `max-key`/`min-key` over `frequencies` |
| 7 | ok | ok | 77 | 79 | clj 1185 | no `take-nth` (wart 7) |
| 8 | ok | ok | 6 | 6 | clj 882 | part 2 printed as a 50x6 picture and read by eye |
| 9 | ok | ok | 6 | 5 | clj 1285 | lengths only, recursive |
| 10 | ok | ok | 7 | 6 | clj 1207 | PEG grammar as a map of rules |
| 11 | ok | ok | 733 | 649 | clj 73346 | BFS over sorted `[gen chip]` floor pairs; `-c` 760 |
| 12 | ok | ok | 4788 | 4767 | clj 7667 | `match` per instruction (wart 2): a destructure + `case` VM is 2.4x faster; `-c` 3158 |
| 13 | ok | ok | 6 | 6 | clj 7833 | hand-written popcount |
| 14 | ok | ok | 904 | 851 | clj 99720 | **part 1 only by default**; part 2 with `full`: 345 s (46M rehashes on 4 words, never building the hex string) |
| 15 | ok | ok | 5 | 5 | clj 1388 | sieve, stepping by the product of the sizes |
| 16 | ok | ok | 4057 | 3422 | clj 20863 | 35M-element vector grown by `conj` in place (52 ns per element, 755 MB); checksum as chunk parity. `native` on `dragon` and `-c` gave nothing (4159) |
| 17 | ok | ok | 2105 | 2113 | clj 1693 | BFS over all paths, MD5 per state. `-c`: builds in 7 s, runs 2570 (slower, wart 3) |
| 18 | ok | ok | 3946 | 3997 | clj 23610 | `mapv` per row, 40M cells at ~100 ns; `-c` 4848 (slower, wart 3) |
| 19 | ok | ok | 437 | 451 | clj 2353 | next-pointer vector updated in place; checked against brute force on n < 30; `-c` 577 (slower, wart 3) |
| 20 | ok | ok | 5 | 5 | clj 1111 | sort and merge ranges |
| 21 | ok | ok | 6 | 6 | clj 1183 | part 2 undoes each step; rotate-on by trying the rotations |
| 22 | ok | ok | 833 | 851 | clj 5341 | BFS over `[empty goal]` positions |
| 23 | ok | ok | 6 | 6 | clj 942 | multiply-loop peephole found with `match` on a 6-instruction slice (wart 4) |
| 24 | ok | ok | 48 | 48 | clj 6924 | BFS per point, orders by `all-results` |
| 25 | ok | n/a | 420 | 417 | clj 1962 | flat `case` VM, stops at the first wrong output; `-c` 324 |

All 49 answers match. The MD5 days dominate: without days 5 and 14 the year runs in about 18 s.

## Warts

Ordered by severity.

### 1. `native` takes minutes on a long straight-line int function, and the result is slower
- Repro: MD5's 64 steps unrolled by a macro into one `let` (148 bindings, ~1700 bytecode ops; `block` in
  `experiments/aoc/2016/md5.lun`):
  ```
  (import "md5.lun" :as m)
  (defn main [] (time (native m/block)))
  ```
  → `Elapsed: 182167 ms`. The generated C is 3.6 MB for this one function. Calling the native version
  50k times: 295 ms; the interpreted one: 273 ms. So three minutes of clang buys a slowdown.
- Smaller, synthetic (`python3` writes one `let` of n bindings `xi (bit-xor (bit-and (+ x(i-1) i) 4294967295) y)`,
  then `((native f) 1)`): n=25 → 46 KB of C, 0.55 s; n=100 → 207 KB, 2.7 s; n=200 → 428 KB, 6.6 s. About 2 KB of
  C per binding of three int ops.
- Cause, inferred from short excerpts of the C (not a full reading): every `bit-and`/`bit-xor`/shift is `R.ncall(...)` (a call to the native, not inline C), and
  after each call the code branches on the result's type (`if(ISINT(r[7]))...goto L15; if(ISFLO(r[7]))...goto L16`)
  and continues on both paths, with register spills (`r[4]=0;r[8]=i_8;at(code+N,...)`) around every call. clang
  time on one 40k-line function is what explodes. The MD5 function's C has 15,396 `R.ncall` sites for 580
  `NATIVE` ops in its bytecode, about 26 copies of each call.
- `-c` does not have the problem: day 17, which imports the same `md5.lun`, builds with `-c` in 7 s.
- Expected: bit ops inline in the fast tier (they are pure int ops), so a function of ints and bit ops is small
  C; or, failing that, a size limit past which `native` refuses with a message rather than spending minutes.
  Nothing says why the time went (no message, no progress).
- Severity: **slow** (worse than the known "`native` doesn't speed some shapes": here it hangs the program for
  minutes).
- Workaround: don't `native` it; the interpreter runs the unrolled block at ~5.5 µs, 1.5x faster than the
  self-calling 64-step loop from 2015 (`d04.lun`).

### 2. `match` with nested vector patterns is ~2x slower than destructuring the same data
- Repro (no input):
  ```
  (def prog [[:inc [:reg 0]] [:dec [:reg 1]] [:jnz [:reg 1] [:num -2]]])
  (defn run-match [r]
    ((fn exec [pc r]
       (if (>= pc 3) r
         (match (prog pc)
           [:inc [:reg x]] (exec (inc pc) (update r x inc))
           [:dec [:reg x]] (exec (inc pc) (update r x dec))
           [:jnz [:reg x] [:num y]] (exec (if (= 0 (r x)) (inc pc) (+ pc y)) r))))
     0 r))
  (time (run-match [0 1000000]))     ; 480 ms, 160 ns per instruction
  ```
  Controls on the same data and machine: destructure the nested instructions and `case` on the op,
  `(let [[op [_ x] [_ y]] (prog pc)] (case op ...))`: 229 ms. `match` over flat instructions
  (`[:inc true 0 false 0]`, patterns `[:inc _ x _ _]`): 251 ms; destructure + `case` over flat: 213 ms.
  So the cost is the nested sub-patterns in `match`, not `match` itself nor the data shape. `-O` changes none.
- Day 12 (27M instructions): 4.8 s with `match`, 2.0 s with `case`. `match` is the idiom the tour and the 2015
  solutions use for an instruction set; nothing hints that it costs this much over a plain destructure.
- Expected: a nested `match` pattern costs about what the nested destructure does.
- Severity: **slow**.
- Workaround: flatten instructions (day 25 does), or destructure and `case`.

### 3. `-c` programs run slower than the interpreter on plain vector loops
- Repro (`c19.lun`, no input):
  ```
  (defn from-left [n]                ; day 19's loop: next-pointers in a vector, assoc in place
    ((fn again [nx cur]
       (let [victim (nx cur)]
         (if (= victim cur) (inc cur)
           (let [nx (assoc nx cur (nx victim))] (again nx (nx cur))))))
     (conj (vec (range 1 n)) 0) 0))
  (defn rows [k]                     ; day 18's shape: mapv of a closure per row
    (reduce (fn [acc _] (let [row (mapv (fn [i] (odd? (+ i acc))) (range 100))]
                          (+ acc (count (filter identity row)))))
            0 (range k)))
  (defn main [] (*println* (time (from-left 3000000))) (*println* (time (rows 100000))))
  ```
  `lunula c19.lun`: 188 ms and 609 ms. `lunula -c c19.lun c19.bin && ./c19.bin`: 214 ms and 937 ms (1.5x slower).
- On whole days: 18 (3946 → 4848 ms), 19 (437 → 577), 17 (2105 → 2570) and 11 (733 → 760) are slower compiled;
  12 (4788 → 3158) and 25 (420 → 324), the int-register VMs, are faster; 16 is the same. Each build takes 5–7 s.
- The known list has "`-O` sometimes slower" and "`native` doesn't speed some shapes"; this is the compiled
  program losing to the interpreter, which is a step further.
- Expected: `-c` never slower than the interpreter on the same code (fall back to the interpreter's handlers
  for shapes it cannot type).
- Severity: **slow**.

### 4. A name repeated in a `match` pattern binds twice instead of requiring equal values
- Repro:
  ```
  (match [1 2] [x x] :same _ :diff)   ;=> :same
  (let [[x x] [1 2]] x)              ;=> 2
  (fn [x x] x)                       ;=> #fn
  ```
- Hit on day 23: the multiply peephole wants "`cpy b c`, ..., `jnz c -2`" with the same `c`. Writing `c` twice
  in the pattern looks like it checks that, and silently doesn't; I named them `c c2 c3` and compared.
- Expected: either `match` unifies repeated names (as Erlang's and Racket's matchers do), or it is a compile
  error ("x is bound twice in this pattern"), as `fn [x x]` and `let [[x x]]` should be. Neither the tour nor
  `docs/` says what a repeated name does.
- Severity: **wart** (silent wrong answer).

### 5. MD5 in Lunula: 9.5 µs a hash makes days 5 and 14 take minutes (cost report; md5 missing is known)
- `md5.lun`: ~70 lines, RFC test vectors and hashlib agree. Unrolled block 5.5 µs; a whole digest of a short
  string 8.7–9.5 µs (building the 16 words through `(ord (subs s k (inc k)))` costs ~2 µs, the known missing
  byte accessor). `md5/rehash` re-hashes a digest's hex without building the string: 6.5 µs.
- Day 5: 154 s for part 1, 249 s for both (26.3M hashes). Day 14 part 2 (2017 hashes per index): 345 s.
  The user's Clojure (Java's MessageDigest) does day 14 in 100 s.
- `native` makes it worse (wart 1); `-O` and `-c` gave nothing (`-c`, on the earlier loop version: 762 vs 610 ms).
- Severity: **missing** (known), listed for the cost.

### 6. `sort` refuses a string that every other sequence function takes
- Repro:
  ```
  (sort "cba")              ;=> error: sort: not a vector [:type]
  (sort-by identity "cba")  ;=> ["a" "b" "c"]
  (sort #{3 1 2})           ;=> [1 2 3]
  (map identity "ab")       ;=> ["a" "b"]   ; also distinct, frequencies, reverse
  ```
- Expected: `(sort s)` sorts the characters, like `sort-by` does; the message also says "not a vector" though
  sets and maps are accepted.
- Severity: **wart** (minor).
- Workaround: `(sort (vec s))`.

### 7. No `take-nth`
- `(take-nth 2 [1 2 3])` → `undefined: take-nth`. It is not in the "missing" table of `docs/from-clojure.md`.
  Day 7 needed the even and odd pieces of a split; used `(keep-indexed #(when (even? %1) %2) xs)`.
- Severity: **missing** (minor). Same family: no popcount (`bit-count`), which day 13 wrote by hand.

### 8. `LN_CACHE` must be mode 700, and the error is a `:type` error
- Repro: `mkdir d` (mode 775 under the usual umask), then
  `LN_CACHE=d lunula -e '((native (fn [x] (+ x 1))) 1)'` →
  `error: compile: .../d is not a directory only you can write [:type]`.
- The check is reasonable (shared cache = someone else's `.so`), but the first `native` after `mkdir` fails, the
  kind is `:type`, and the message does not say what to do (`chmod 700`). `--help` documents `LN_CACHE` without
  the requirement. `-c` does not need the cache and works, so this shows only with `native`.
- Severity: **wart** (minor).

### Bit again
- `(int "12")` → `error: not a number [:type]`, still without the function name (2015 "bit again", 2024 wart 11).
- `(partition 2 1 xs)` still an arity error (documented).
- The 35M-element `conj` loop of day 16 (52 ns an element) gains nothing from `native`, `-O` or `-c` (known shape).

## 2015 warts that no longer reproduce

- 2015 #1 (`native` C fails to compile past ~62 locals): a 70-binding `let` compiles and runs under `native`.
  A 200-binding `let` compiles; at 400 bindings it is refused cleanly: `error: function has too many locals [:invalid]`.
- 2015 #2 (`-c` leaves imported names undefined): a program importing `md5.lun` built with `-c` and ran correctly.
- 2015 #4 (bit ops binary only, no `bit-not`, odd shift counts): `(bit-and 1 3 7)` and `(bit-xor b c d)` work,
  `(bit-not 0)` is `-1`, `(bit-shift-left 1 -1)` raises "the count is negative", `(bit-shift-right 1 64)` and
  `(bit-shift-left 0 64)` are 0.
- 2015 #6 (errors inside `all-results` lose inner frames): now `in f, line 2`, `called from main, line 4`.
- 2015 #7 (compile errors point at the `defn`): an undefined name on line 3 of a `defn` now shows line 3.
- 2015 #8 (no permutations/combinations): `std/comb` has them.
- `true?` exists now.
