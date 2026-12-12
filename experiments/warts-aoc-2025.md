# Warts found solving Advent of Code 2025 in Lunula

Solutions: `experiments/aoc/2025/dNN.lun` (12 days). Each takes the input path as its first argument (default
`~/projects/advent/2025/input/NN.txt`) and prints `part1 X` / `part2 X` from `main`. No shared helper file.
Binary: a frozen copy of `./lunula` (sha256 of the binary starts `8c0e15610c088b73`, of the `lunula.c` beside it
`058541bc9a94fb56`), run with `LN_CACHE` set to a private directory.

## Results

Lunula: whole-process wall time, best of 3, plain and `-O`. Answers checked in both modes, and under `-c` for the
four days built that way. Reference: the user's `python/pNN.py`, copied to a scratch dir with the inputs and run
offline (`unshare -rn python3 -I -B`), best of 3. The machine was shared (load average 1.5–5 on 16 cores).

| day | part 1 | part 2 | ms | -O ms | -c ms | reference ms | notes |
|---|---|---|---|---|---|---|---|
| 1 | ok | ok | 7 | 7 | | py 103 | `reduce` over turns; zeros passed computed per turn. Click by click (670k steps) also gives the right answer: 18 ms in-process |
| 2 | ok | ok | 6 | 6 | | py 1119 | repeated IDs generated as block × (1 + 10^u + ...), no scan. Brute force over the 1.7M IDs with `str`/`subs` also gives the right answers: 1.4 s |
| 3 | ok | ok | 11 | 11 | | py 23 | greedy digit choice; needed an `index-of` for vectors (wart 4) |
| 4 | ok | ok | 186 | 154 | 145 | py 286 | set of `[r c]`, remove reachable rolls a round at a time |
| 5 | ok | ok | 7 | 5 | | py 24 | sort and merge ranges |
| 6 | ok | ok | 7 | 7 | | py 23 | column spans; `(apply str (map #(get % c) rows))` reads a column |
| 7 | ok | ok | 5 | 5 | | py 33 | `reduce` over rows into a map column → timelines, `(fnil + 0)` |
| 8 | ok | ok | 265 | 269 | 282 | py 973 | `sort` of 500k `[d i j]`, union-find in a vector, `escape` out of `reduce` for part 2. Distance as `(sum (map f a b))`: 355 ms (wart 5) |
| 9 | ok | ok | 107 | 112 | 117 | py 4424 | compressed grid, flood fill, prefix sums. A plain "no edge crosses the rectangle" scan, best area first, also gives the right answer: 1.5 s in-process |
| 10 | ok | ok | 235 | 227 | 211 | py 1918 | part 2 by halving: a parity-matching subset of buttons, then twice a smaller problem. With `memoize`: 5.5 s (wart 1) |
| 11 | ok | ok | 5 | 5 | | py 22 | path counts memoized in a map threaded through a local recursive `fn` |
| 12 | ok | n/a | 6 | 5 | | py ~320 s (claude12.py, one run) | two bounds decide every region (cell count; one bounding box per present, its size read from the shapes); raises if one is undecided |

All 23 answers match the reference. Day 12: `p12.py` (a packing search) did not finish within 300 s; `claude12.py`
in the same directory (a backtracking search) took about 320 s in one run and agrees. `-O` changed nothing beyond noise. `-c` took 7–12 s to build each program and gained 0–20%.

No day needed a different algorithm for speed in Lunula: the naive versions I tried (days 1, 2, 9; each checked
against the reference) all ran in under 2 s. The one large slowdown came from a library function, `memoize` (wart 1).

## Warts

Ranked by cost.

### 1. `memoize` hashes its whole argument list on every call (still there: 2024 #12, 2020 #4)
- Repro:
  ```
  (def f (memoize (fn [g k] (if (= k 0) 0 (+ 1 (f g (- k 1)))))))
  (defn main []
    (let [g (range 10000) t0 (*now*) r (f g 2000)]
      (*println* r (- (*now*) t0) "ms")))
  ```
  188 ms for 2000 calls, ~94 µs a call: each lookup hashes all 10000 elements again. With
  `(into {} (map (fn [i] [i (str i)]) (range 10000)))` as `g`: 702 ms, ~350 µs a call.
- Day 10, part 2: the memoized function needs the machine's table (parity → button subsets; up to a few thousand
  entries), so the table is an argument. `(def fewest (memoize (fn [table t] ...)))` took 5.3 s for about 5300 calls.
  The same recursion with a cache map in a `hold` per machine takes 38 ms, 140x faster.
- Expected: an immutable collection caches its hash, or `memoize` hashes a large key once. Then the documented idiom
  `(def f (memoize (fn ...)))` with the context as an argument becomes usable.
- Severity: **slow**, the largest cost this year.
- Workaround: a `hold` cache. It changes the function's shape (`contains?` on `@*memo*`, `swap! *memo* assoc`, and
  the caller wraps each top-level call in `(hold {} (fn [*memo*] ...))`). Or thread a memo map through the recursion,
  as day 11 does. That works when the function returns its memo map as well as its value.

### 2. A local `(memoize (fn f [...] ...))` does not cache its own recursive calls (still there: 2020 #4, 2019 #5)
- Repro:
  ```
  (defn main []
    (let [fib (memoize (fn fib [n] (if (< n 2) n (+ (fib (- n 1)) (fib (- n 2))))))]
      (*println* (fib 32))))
  ```
  65 ms, which is the 7M calls of the plain recursion. The inner `fib` is the plain function. `(fib 80)` does not finish in 10 s.
- With wart 1 this leaves no direct way to memoize a recursion over data read at run time. `def` inside `main` is
  refused, so the data cannot be a global, and passing it as an argument is wart 1. Days 10 and 11 needed this;
  each used a different workaround (a `hold` cache, a memo map threaded through the recursion).
- Expected: `(memoize (fn f [...] ...))` caches the calls to `f` inside the body, or a `memo-fn` form that does.
- Severity: **missing**.

### 3. `sort-by` costs 1.6–5x a plain `sort` on the same data
- Repro:
  ```
  (defn main []
    (let [v (map (fn [i] [(mod (* i 7919) 1000003) i (- i)]) (range 500000))
          ks (map first v)
          t0 (*now*) a (sort v) t1 (*now*) b (sort-by first v) t2 (*now*) c (sort ks) t3 (*now*) d (sort-by - ks) t4 (*now*)]
      (*println* (- t1 t0) (- t2 t1) (- t3 t2) (- t4 t3))))
  ```
  `(sort v)` 123 ms, `(sort-by first v)` 201 ms, `(sort ks)` 58 ms, `(sort-by - ks)` 280 ms.
- `sort-by` decorates each element as `[(f x) i x]` and sorts those triples with the general `compare`, then strips
  them. So sorting by an int key is slower than sorting the whole tuples, and much slower than sorting ints.
- Day 8: I sorted `[d i j]` with `sort` rather than `(sort-by first ...)`, which is the natural spelling.
- Expected: `sort-by` compares the keys only (they are all computed first anyway), with a fast path when every key
  is an int.
- Severity: **slow** (mild).

### 4. No `index-of` on vectors
- Repro: `(index-of [3 9 9] 9)` gives `error: undefined: index-of`. The hint gives an idiom:
  `(some (fn [i] (when (= (nth v i) y) i)) (range (count v)))`. It is good, and stops early (2022 #1 is fixed),
  but every program that needs it carries its own helper (day 3: the position of the largest digit in a window).
- Also missing and reached for: `transpose` (`(apply map str rows)` works, and day 6 used `(apply str (map ...))`
  per column), `take-nth`, `partition-all`.
- Severity: **missing** (small).

### 5. Small-vector arithmetic through `map` costs 5x writing it out
- Repro:
  ```
  (defn main []
    (let [ps (map (fn [i] [i (+ i 1) (+ i 2)]) (range 300000))
          t0 (*now*) a (map (fn [p] (sum (map (fn [x y] (* (- x y) (- x y))) p [1 2 3]))) ps)
          t1 (*now*) c (map (fn [[x y z]] (+ (* (- x 1) (- x 1)) (* (- y 2) (- y 2)) (* (- z 3) (- z 3)))) ps)
          t2 (*now*)]
      (*println* (- t1 t0) (- t2 t1) (= a c))))
  ```
  70 ms against 14 ms. `(map f a b)` over two collections is about 2x `(map f a)` over one (3M elements: 103–106 ms
  against 41–56 ms). That is better than the 6–7x of 2018 #2, but the intermediate vector and `sum` remain.
- Day 8: with the 3D distance written as `(sum (map ...))` the program takes 355 ms; destructured, 264 ms (best of 3, same session).
- Expected: perhaps nothing; it is the cost of building a vector per pair. Worth knowing for hot code.
- Severity: **slow** (mild).

### 6. Error messages that could say more
- `(reduce + [1 2])` gives `reduce: expected 3 arguments, got 2`. A hint that the initial value is required (it is
  the most common slip from Clojure) would save a look at the docs.
- `(apply min (filter odd? [2 4]))` gives `min: wrong number of arguments (0)`, which does not say the collection was
  empty. Day 10 seeds `min` with a large "impossible" value instead of handling the empty case.
- `(nth "abc" 5)` gives `nth: index out of range`. On a vector the same error says `index 5 out of range (count 2)`.
- Severity: **wart** (errors).

### 7. `-O` and `-c` gain little on this year
- `-O` changed nothing beyond noise on any day. `-c` (7–12 s to build) gave 0–20% on the four heaviest days.
  The time goes to the prelude's collection functions (`for`, `filter`, `sort`, set and map updates), not to
  int loops. This is a note, not a bug.

## Earlier warts that no longer reproduce

Checked against this binary:

- 2020 #1: `inc` in a loop costs what `(+ i 1)` does: 20M steps, 50 ms both. Under `-c`: 3 ms (was 383).
- 2020 #3: `vec` of a vector nothing else holds no longer copies: `(vec (repeat 30000000 0))` 245 ms, against
  247 ms without `vec`. The queue repro, `(conj (vec (rest q)) (first q))` on 50 items 2M times, makes 0 copies
  (2M in 2020) and takes 245 ms, against 139 ms for `(conj (rest q) (first q))` (1330 against 131 in 2020): `vec` of
  a view still costs about 1.8x.
- 2020 #5, 2024 #11: ordering errors now name the operators and the values:
  `(min-key str ["a"] ["b"])` → `< > <= >= order numbers, not "[\"b\"]" and "[\"a\"]": (compare a b) orders any two
  values`. `(int "7")` → `int: takes a number; a string of digits is read with (parse-int s)`.
- 2020 #6: `(partition 2 1 xs)` works.
- 2018 #2: `map` over two collections is about 2x one collection, not 6–7x (wart 5).
- 2018 #3: `max-key` keeps the last of equal keys, as Clojure does.
- 2019 #8: `reduce-kv` on a vector works.
- 2016 #6: `sort` takes a string.
- 2017 #3: `apropos` lists matching names (`(apropos "index")`).
- 2022 #1: the `index-of` hint now uses `some` and stops at the first match.
- 2024 #0: the heap-corruption crash from `((fn up [a i] ...) (conj h x) (count h))` is gone: the 2024 repro runs
  with 100000 pushes and gives the right count.

Only the warts named in this section and under "Still there" were rechecked. The others from earlier reports were
not, so leaving one out here does not mean it is fixed.

Rechecked 2026-12-12 (PLAN Revision 40): 2020 #2 is gone (the swap repro takes the same time with `(v k)` and `get`,
interpreted and built, with copies on or off; `bench/cliffs/vk.lun` keeps it timed). Wart 1 here is fixed: the hash of a
big argument was already kept, and the cost was the check that a new entry cannot hold the cache, which now walks a
big argument once (`bench/cliffs/memo.lun`, 0.66 s to 0.04 s). 2020 #3, `vec` of a view, is fixed too (`vec` is copied
into its caller; it never copied a view).

Still there (as of the report):
- 2020 #2: indexing by calling the vector, `(v k)`, inside an update chain keeps `v` shared. The 2020 swap repro
  (1M swaps on a 1M vector) takes 177 ms with `(v k)` and 35 ms with `(get v k)`. This year's solutions use `get`
  where it matters (day 9's prefix sums), so the wart did not cost anything.
- 2020 #4, 2019 #5, 2024 #12: warts 1 and 2 above.
- 2023 #2, 2024 #3: `(def f (memoize f))` where `f` uses an earmuffed name is refused. The message now explains why
  and what to do.
- 2016 #7: no `take-nth`; no `partition-all` (documented).

## Things that were pleasant

- Most days were short, and each solution ran correctly on its first or second attempt. Every day runs in under 0.3 s
  with no tuning beyond the algorithm.
- PEGs parsed day 10's machine lines (lights in brackets, button lists in parentheses, counters in braces) into nested vectors in one 2-line grammar, and
  `str/split` takes a PEG (day 11's `"abc: d e"`).
- `escape` out of a `reduce` (day 8's "first pair that joins everything") reads as it should.
- A `hold` with an earmuffed `*memo*` is a clean local cache once it is set up, and needs no global.
- In-place `assoc` on a 250k-cell flat grid (day 9's flood fill and prefix sums) is fast with no special effort.
