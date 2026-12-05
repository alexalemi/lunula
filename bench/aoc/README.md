# Advent of Code: Lunula against other languages

Sixteen puzzles whose Lunula solutions are in `experiments/aoc/`, ported to C, OCaml, Clojure, Python and JavaScript
(`20YYdDD/p.*`). Each program reads the input file named on the command line and prints both parts.

```sh
./run.sh check            # every port prints what Lunula prints (compared by md5)
RUNS=3 ./run.sh time      # hyperfine, mean wall time in ms, a markdown table
./run.sh time -l "lunula c" 2015d10 2017d15   # some languages, some puzzles
```

Inputs are read from `$AOC_INPUTS/YEAR/input/DD.txt` (default `~/projects/advent`); they are not in the repository.

## Results

Measured 2026-12-04, a 16-core x86-64 Linux machine, load around 1.3, 3 runs each (hyperfine means). Times include start-up (the JVM's
is ~0.5 s of each Clojure figure). The last row is the geometric mean of each language's time over Lunula's.

| ms | lunula | lunula build | C (gcc -O2) | OCaml | Clojure (JVM, arrays) | babashka | CPython | PyPy | Node |
|---|---|---|---|---|---|---|---|---|---|
| 2015d10 | 1567 | 1640 | 24 | 294 | 870 | 4542 | 2745 | 1609 | 69 |
| 2015d18 | 1465 | 961 | 21 | 47 | 1005 | 6007 | 1527 | 191 | 103 |
| 2015d20 | 1525 | 859 | 265 | 424 | 906 | 8452 | 10277 | 480 | 357 |
| 2016d12 | 3318 | 2772 | 31 | 73 | 2167 | 10576 | 2523 | 307 | 498 |
| 2016d16 | 3056 | 2603 | 40 | 105 | 950 | 10442 | 1500 | 1377 | 111 |
| 2017d05 | 1042 | 539 | 69 | 93 | 643 | 5929 | 2867 | 312 | 214 |
| 2017d15 | 3970 | 1036 | 368 | 542 | 1520 | 18351 | 19234 | 651 | 1798 |
| 2017d22 | 1884 | 1857 | 128 | 1046 | 2292 | 6041 | 2078 | 1003 | 459 |
| 2018d14 | 2575 | 1493 | 134 | 313 | 992 | 16838 | 8461 | 575 | 324 |
| 2018d18 | 1709 | 1103 | 23 | 36 | 2372 | 10566 | 1674 | 264 | 96 |
| 2019d16 | 1148 | 592 | 119 | 187 | 1469 | 6349 | 2099 | 214 | 157 |
| 2020d15 | 1339 | 1092 | 501 | 596 | 983 | 5388 | 3139 | 787 | 472 |
| 2020d23 | 954 | 619 | 160 | 185 | 1120 | 4520 | 3001 | 245 | 189 |
| 2022d20 | 3877 | 2397 | 35 | 236 | 1429 | 6615 | 814 | 156 | 61 |
| 2023d17 | 726 | 644 | 10 | 21 | 996 | 1035 | 344 | 122 | 56 |
| 2024d06 | 1470 | 1098 | 22 | 38 | 944 | 6056 | 1517 | 238 | 137 |
| **geomean vs lunula** | 1.00x | 0.67x | 0.04x | 0.09x | 0.69x | 3.88x | 1.43x | 0.23x | 0.11x |

- The two Lunula columns were timed in a second run the same day, after `lunula build` changed to use `zig cc` (the
  first run used clang 18, slower by up to 1.5x); Clojure and babashka on 2019d16 were timed again after a fix to
  that port (reflection in its inner loop had made it take 267 s).
- **lunula build** compiles each function to C (`lunula build`, clang 22 via `zig cc`). It is faster on 14 puzzles and
  about the same on 2015d10 and 2017d22 (not profiled yet).

## The ports

- Written by Claude to be fast in each language, not to be the same program: C and OCaml use arrays and loops, and so
  do the **Clojure** ports (Java arrays, `loop`/`recur`, type hints): the Clojure column is not idiomatic Clojure
  against idiomatic Lunula. babashka runs the same `p.clj` files.
- 2023d17 (C, OCaml) keeps a running sum of costs; 2024d06 (C, OCaml) uses stamp arrays instead of clearing;
  2022d20 shifts in place; 2018d18 (C) has its own hash table. The answers are the same as Lunula's (`check`).

## Versions

gcc 13.3.0; OCaml 4.14.1; Clojure 1.12.3 on OpenJDK 21; babashka 1.13.230; CPython 3.12.3; PyPy 7.3.15; Node 24.12.0;
zig cc (clang 22.1.8) for Lunula and `lunula build`.
