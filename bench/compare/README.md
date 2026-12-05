# Lunula against other languages

Five small programs written once per language, with the same algorithm and size. Each prints a checksum, and `run.sh` checks it against C's output before timing.

| program | what it does | checksum |
|---|---|---|
| `empty` | prints 0: startup cost | `0` |
| `fib` | naive `fib(35)` | `9227465` |
| `loop` | 3e7 steps of `x = (75x+74) mod 65537`, summed: a tight integer loop | `983026687428` |
| `trees` | 40 times: build a complete binary tree of depth 16, then count its nodes (allocation) | `5242840` |
| `map` | 5e6 increments into an int to int hash map of 100003 keys | `100003 50 50` |
| `sieve` | Eratosthenes to 1e7, count the primes | `664579` |

## Results

Wall time in ms for the whole process, best of 5 (best of 3 for runs over 3 s), with the multiple of C in brackets. Every number includes startup, which is the `empty` column, except `clojure-warm`. That row times `(run)` inside one JVM after 3 warmup calls, best of 10.

Measured on 2026-12-02 on a 16-core x86-64 Linux machine with load around 2. Lunula was a snapshot of the build current that day. The three Lunula rows were measured again on 2026-12-03, after the lazy prelude and the first round of interpreter work (native fast paths, direct `recur` writes, `NTHI`, tests at the bottom of loops). They were measured once more on 2026-12-03 after the fast tier of compiled code (below), which took `lunula build` fib from 152 to 40 ms, and last after the map fast paths, in-place vectors in compiled code and the interpreter's `QSET` (PLAN Revision 15); C, timed alongside, gave 15, 87, 72, 22 and 17 ms, and the multiples use the C row of the table. The other rows are from 2026-12-02; Chez, re-run the same day, was within 15% of them.

| ms (x C) | empty | fib | loop | trees | map | sieve |
|---|---|---|---|---|---|---|
| C (gcc -O2) | 0.5 | 16 | 89 | 91 | 24 | 21 |
| lunula | 1.4 | 225 (14x) | 266 (3.0x) | 176 (1.9x) | 169 (7.0x) | 362 (17x) |
| lunula -O | 1.4 | 220 (14x) | 259 (2.9x) | 178 (2.0x) | 168 (7.0x) | 353 (17x) |
| lunula build | 1.7 | 41 (2.6x) | 109 (1.2x) | 119 (1.3x) | 133 (5.5x) | 172 (8.2x) |
| OCaml 4.14 (ocamlopt -O3) | 0.9 | 34 (2.1x) | 116 (1.3x) | 44 (0.5x) | 303 (13x) | 162 (7.7x) |
| Chez Scheme | 58 | 130 (8.0x) | 218 (2.5x) | 94 (1.0x) | 120 (5.0x) | 249 (12x) |
| Racket CS | 94 | 154 (9.4x) | 253 (2.8x) | 141 (1.5x) | 466 (19x) | 336 (16x) |
| Guile | 8.8 | 269 (16x) | 404 (4.5x) | 191 (2.1x) | 336 (14x) | 274 (13x) |
| Janet | 3.3 | 1022 (63x) | 518 (5.8x) | 787 (8.7x) | 334 (14x) | 916 (43x) |
| CPython | 17 | 1150 (71x) | 2052 (23x) | 652 (7.2x) | 527 (22x) | 527 (25x) |
| LuaJIT 2.1 | 1.3 | 64 (4.0x) | 188 (2.1x) | 288 (3.2x) | 16 (0.7x) | 193 (9.2x) |
| LuaJIT -joff (its interpreter) | 1.4 | 296 (19x) | 441 (5.0x) | 367 (4.0x) | 71 (3.0x) | 342 (16x) |
| PyPy | 46 | 130 (8.0x) | 131 (1.5x) | 170 (1.9x) | 220 (9.2x) | 275 (13x) |
| babashka | 8.7 | 1968 (121x) | 3517 (40x) | 916 (10x) | 1428 (60x) | 2843 (133x) |
| Clojure JVM, whole process | 636 | 648 (40x) | 722 (8.1x) | 722 (8.0x) | 1164 (49x) | 2421 (113x) |
| Clojure JVM, warm, in process | 0 | 40 (2.4x) | 109 (1.2x) | 60 (0.7x) | 543 (23x) | 1380 (64x) |

Persistent variants (`*-persistent.clj`, the same shape as the Lunula programs):

| | map | sieve |
|---|---|---|
| babashka | 2654 | 10860 |
| Clojure, warm | 1534 | 3705 |

Versions:
- gcc 13.3.0. `lunula build` compiled with clang 18.1.3, then its default (it now uses the compiler `lunula` was built with, `zig cc`; `LN_CC` sets it).
- Chez Scheme 9.5.8 (`scheme --script`), Racket 8.10 CS (`raco make` first), Guile 3.0.9 (compile cache warm).
- Janet 1.41.3-dev, CPython 3.12.3, PyPy 7.3.15 (Python 3.9).
- babashka 1.13.230, Clojure 1.12.3 on OpenJDK 21.

## What each language uses

- **Lua:** tables. `map`'s keys are dense small ints, so LuaJIT keeps them in a table's array part and indexes it
  directly; with sparse float keys (`k * 1000003 + 0.5`) the same program takes 68 ms with the JIT and 232 without.
  The LuaJIT rows were measured on 2026-12-03, alternating with the Lunula rows.
- **OCaml:** `*.ml` ports, written the usual way: a variant type for `trees`, the standard polymorphic `Hashtbl` for
  `map`, a mutable `bool array` for `sieve`. OCaml 4.14.1 without flambda (so `-O3` does nothing), measured on
  2026-12-03 alternating with the Lunula rows. Its minor heap makes `trees` cheap (allocation is a pointer bump, and
  the dead trees are never traced); `map` pays for the generic hash and boxing in `Hashtbl`.
- **Lunula's fast tier:** `lunula build` and `native` also write a function as plain C on integers, with no frames, when
  every value in it is an int and it calls only such functions. That covers `fib` and `loop` here. It asks nothing and
  allocates nothing, so on an overflow, a division by zero or a deep stack it gives up and the function runs again the
  usual way. `trees`, `map` and `sieve` use vectors and maps, which it does not handle; the usual compiled code updates a vector
  nothing else holds in place, keeping it in a C local between updates. `LN_NOFAST=1` turns it off.

- **Lunula:** persistent vectors and maps, updated in place when nothing else holds them. Its `map` uses `(assoc m k (+ 1 (get m k 0)))`; the same program with `(update m k (fnil inc 0))` takes 2.5 times as long. `-O` makes no difference here, since these programs never call one function with arguments of different kinds.
- **Clojure and babashka:** the headline `map` and `sieve` rows use transients, which are what `frequencies` and `into` use. The persistent versions are in the table above. Clojure has `^long` hints on `fib` and `mk`; bb ignores them. A `boolean-array` sieve would run near C speed on the JVM; it was not used because it is not the persistent-collection idiom.
- **Scheme, Python, Janet, C:** mutable hash tables and vectors, their normal idiom. Janet numbers are doubles; every value here stays below 2^53.
- **Trees:** Lunula and Clojure use 2-element vectors, Scheme uses pairs, Python and Janet use tuples, and C uses `malloc`/`free`. The JVM's warm run beats C here because its allocator bumps a pointer and frees young garbage for nothing.
- **Scheme implementations:** `scheme` on this machine is Chez, the fastest Scheme here. CHICKEN 5 was dropped because it has no hash tables without the srfi-69 egg, which is not installed. Gambit was not tried.
- **Python sieve:** it marks with an explicit inner loop, the same algorithm as the others. Slice assignment (`v[i*i::i] = ...`) would be much faster in CPython.

## Rerun

```sh
bench/compare/run.sh                 # all programs; or: bench/compare/run.sh fib map
LUNULA=/path/to/lunula OUT=/tmp/x RUNS=10 SKIP_JVM=1 bench/compare/run.sh
```

It needs hyperfine, gcc and each language on `PATH`. Results go to `$OUT/results.tsv` (default `/tmp/lunula-compare`), and hyperfine's raw JSON goes to `$OUT/json/`. Racket writes `compiled/` directories next to the `.rkt` files; `.gitignore` excludes them.
