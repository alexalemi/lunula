# Warts found porting SICP chapter 3 to Lunula

Binary: `lunula` at commit 7f066df (built Dec 4 07:32). Ports are in `experiments/sicp/`:
`ch3-1.lun`, `ch3-3-queue.lun`, `ch3-3-circuits.lun`, `ch3-3-constraints.lun`, `ch3-4.lun`, `ch3-5.lun`.
Each runs standalone, checks its results with `expect` (raises on mismatch, so the file exits 1), and prints a summary.
All six pass under `lunula`, `lunula -O` and `lunula-asan` (with `ASAN_OPTIONS=detect_leaks=0`; see the last wart).

Each numbered repro below was run as written (with `lunula -e '...'` or as a file in a scratch directory) and the
output pasted. Timings are milliseconds from `*clock*`, on this machine.

## Ranked: what would bother a user most

### 1. A state handle kept past its `hold` is answered by whatever run is around it now (bug)

The docs say a function that keeps `*st*` and is called after its hold ended "has no one to answer it" and raises
`:unhandled`. That is only true when no other run is around. Inside any other `hold`, `escape` or `yields`, the
stale question is answered by that run: it reads and writes an unrelated state, or ends an `escape` early.

```clojure
(def counter (hold 0 (fn [n] (fn [] (swap! n inc)))))
(*println* (hold {:balance 100} (fn [*account*] (try (counter) (catch e (e :message))))))
(*println* (escape (fn [*return*] (counter) :not-reached)))
(*println* (hold 41 (fn [other] (counter))))
(*println* (hold 1 (fn [a] (hold 2 (fn [b] (counter) [@a @b])))))
(*println* (hold 0 (fn [a] (let [x (hold 7 (fn [b] b))] (hold 50 (fn [c] (swap! x inc) [@a @c]))))))
(yields (fn [*yield*] (*yield* 1) (counter)))
```
```
+: not a number: {:balance 100}
nil
42
[2 2]
[0 51]
error: nth: index 0 out of range (count 0) [:range]
```
The mechanism, from these outputs, is that a handle is in effect a nesting depth:
- `counter` came from a hold at depth 1. Called inside two nested holds, it changes the *outer* one (`[2 2]`, so
  `a` went from 1 to 2).
- A handle made at depth 2 hits whatever hold is at depth 2 now.
- Two handles leaked from different holds are `=`: `(= h1 h2)` gives `true`.
- In the last line, a handle leaks from a finished inner hold and is used inside its *sibling*. It increments the
  sibling's 50, inside a program that is otherwise correct.

A live handle is routed correctly, even through a run resumed under extra nesting:
`(hold 0 (fn [c] (let [k ((run (fn [q] (q 1) (swap! c inc))) identity (fn [k x] k))] (hold 100 (fn [d] (k nil) [@c @d])))))`
gives `[1 100]`.
- Expected: `:unhandled` each time (the tour, chapter 11, and from-clojure.md say it raises), or the handle tied to
  its own hold. The tour also says "a question belongs to the run that gave its q, however deep".
- What happens: the counter swaps the `{:balance 100}` account, increments another hold's 41 to 42, and makes
  `escape` return `nil` as if `*return*` had been called.
- Severity: **bug**. It corrupts state silently. It is also the one way an SICP-style object can outlive its hold,
  so people will run into it by accident. The SICP circuit simulator "works" across two holds because of this:
  build the circuit in one hold, return `@*sim*`, then `(hold saved (fn [*sim*] (set-signal! 0 1) (propagate)))`.
  The action closures stored in the world still hold the first hold's handle, and the second hold answers them.
- Workaround: never let a closure that uses a hold escape it. Keep closures out of the state, as the "pure port"
  in `ch3-3-circuits.lun` does.

### 2. A local self-referential stream can't be tied without recomputing: SICP's `solve` and `sqrt-stream` (missing)

SICP 3.5.3–3.5.4 defines a stream in terms of itself inside a procedure, as `guesses` in `sqrt-stream` and the
`y`/`dy` pair in `solve`. Lunula has no internal define and no `letrec`. The self-name of a named `fn` is the
un-memoized function, so every self call builds a new stream. Keeping the stream in a `hold` doesn't help either:
the thunks ask the hold, so `memoize` caches nothing. Both versions take exponential time.

```clojure
(defmacro cons-stream [a b] `[~a (memoize (fn [] ~b))])
(defn stream-map [f & ss] (if (nil? (first ss)) nil (cons-stream (apply f (map first ss)) (apply stream-map f (map lrest ss)))))
(defn add-streams [a b] (stream-map + a b))
(defn scale-stream [s k] (stream-map (fn [x] (* x k)) s))
(defn stream-ref [s n] (if (= n 0) (first s) (stream-ref (lrest s) (- n 1))))
(defn solve3 [f y0 dt]
  ((fn ys [] (cons-stream y0 (add-streams (scale-stream (stream-map f (ys)) dt) (ys))))))
(defn solve-hold [f y0 dt n]
  (hold nil (fn [*y*]
    (reset! *y* (cons-stream y0 (add-streams (scale-stream (stream-map f @*y*) dt) @*y*)))
    (stream-ref @*y* n))))
(defn solve-self [f y0 dt]     ; a memoized function passed to itself
  (let [ys (memoize (fn [self] (cons-stream y0 (add-streams (scale-stream (stream-map f (self self)) dt) (self self)))))]
    (ys ys)))
(doseq [n [10 12 14 16]]
  (let [t0 (*clock*) a (stream-ref (solve3 (fn [v] v) 1.0 0.001) n)
        t1 (*clock*) b (solve-hold (fn [v] v) 1.0 0.001 n)
        t2 (*clock*) c (stream-ref (solve-self (fn [v] v) 1.0 0.001) n)
        t3 (*clock*)]
    (*println* (format "n=%d  named fn %.1f ms   hold %.1f ms   self-passing memoize %.1f ms" n (- t1 t0) (- t2 t1) (- t3 t2)))))
```
```
n=10  named fn 4.9 ms   hold 3.5 ms   self-passing memoize 4.1 ms
n=12  named fn 19.5 ms   hold 14.8 ms   self-passing memoize 18.8 ms
n=14  named fn 88.4 ms   hold 82.9 ms   self-passing memoize 108.6 ms
n=16  named fn 384.1 ms   hold 298.6 ms   self-passing memoize 432.8 ms
```
(`(stream-ref s n)` here is `(if (= n 0) (nth s 0) (stream-ref (lrest s) (- n 1)))`.)

The self-passing version fails because a memoized function used as a key into its own cache is never found,
which is a separate surprise:

```clojure
(defn slow [] ((fn f [n a] (if (= n 0) a (f (- n 1) (+ a 1)))) 30000000 0))
(let [m (memoize (fn [self] (slow)))]
  (let [t0 (*clock*)] (m m) (let [t1 (*clock*)] (m m) (let [t2 (*clock*)] (m :k) (let [t3 (*clock*)] (m :k)
    [(- t1 t0) (- t2 t1) (- t3 t2) (- (*clock*) t3)])))))
```
```
[187.01891195774078 186.4004870057106 186.74715501070023 0.0022140145301818848]
```
The second `(m m)` recomputes, while the second `(m :k)` is cached. Presumably the key's content (its cache)
changes when the entry is stored.
SICP's `(stream-ref (solve (lambda (y) y) 1 0.001) 1000)` would take about 2^1000 steps.
- Expected: some way to bind a local recursive value, such as `letrec`, a self-name that refers to the memoized
  value, or a `delay` that sees its own binding.
- Severity: **missing**. It is the one part of 3.5 that can't be written the way SICP writes it.
- Workarounds (the only ones I found):
  - Top-level `def`s tie the knot through globals: `(def y (integral (fn [] dy) ...)) (def dy (stream-map f y))`.
    This works, but there is only one `y`.
  - A memoized global keyed on the arguments, as in `ch3-5.lun`: `(def solve (memoize (fn [f y0 dt] ... (solve f y0 dt) ...)))`.
    It works because functions compare by content. The cache keeps every stream forever.
  - Restate the stream without self-reference: `(iterate (fn [v] (+ v (* dt (f v)))) y0)`.

### 3. `memoize` stops caching without a word when the computation is observed (wart, documented)

This matters most in chapter 3, which is about observing computations.
- Ex 3.51 (a `show` that prints) gives different output from SICP, because each `stream-ref` recomputes and reprints.
- Ex 3.52 (`accum` with `sum` in a hold) gives different sums.
- Ex 3.27 asks you to count `memo-fib`'s calls. Counting them with a hold switches the cache off, so the count
  measures the un-memoized function.

```clojure
(defmacro cons-stream [a b] `[~a (memoize (fn [] ~b))])
(defn stream-map [f & ss] (if (nil? (first ss)) nil (cons-stream (apply f (map first ss)) (apply stream-map f (map lrest ss)))))
(defn stream-ref [s n] (if (= n 0) (nth s 0) (stream-ref (lrest s) (- n 1))))
(defn stream-enumerate-interval [lo hi] (if (> lo hi) nil (cons-stream lo (stream-enumerate-interval (+ lo 1) hi))))
(defn show [x] (*println* x) x)
(let [x (stream-map show (stream-enumerate-interval 0 10))] (stream-ref x 5) (stream-ref x 7))
```
```
0 1 2 3 4 5 1 2 3 4 5 6 7        ; SICP: 0 1 2 3 4 5 6 7
```
```clojure
(defn sq-counted [x] (swap! *calls* inc) (* x x))
(hold 0 (fn [*calls*] (let [f (memoize sq-counted)] [(f 3) (f 3) (f 3) @*calls*])))
```
```
[9 9 9 3]
```
Ex 3.52's sums come out as `[1 6 15 162 162 362]`; SICP's are 1 6 10 136 136 210.
- Expected: either the cache, or a warning (even a debug flag such as `LN_MEMO_WARN`) when a memoized function
  turns out to be uncacheable.
- Severity: **wart**. The rule is principled and documented in tour §12, but nothing tells you it is happening:
  no warning, no `(memo-cached? f)`. With self-referential streams, "quietly uncached" means "quietly exponential".
- Workaround: write SICP's own memoize with a table in a hold (`table-fib` in `ch3-3-queue.lun`), or keep side
  effects out of streams.

### 4. A stream drawn from `*rand*` is not a value: the same element changes (wart)

```clojure
;; with cons-stream and stream-ref as in #3
(defn host-randoms [] (cons-stream (*rand*) (host-randoms)))
(def hr (host-randoms))
(= (stream-ref hr 3) (stream-ref hr 3))
```
```
false
```
- Expected: a forced stream element stays forced. In SICP, `(delay ...)` runs once, so a stream built from
  `random` is fixed once you have looked at it.
- Severity: **wart**. It follows from #3, because `*rand*` asks the host. It breaks SICP 3.5.5's argument that a
  random stream is an ordinary value you can pass around. Two consumers of "the same" random stream see
  different numbers.
- Workaround: generate the stream from a seed with a pure `rand-update` (`random-numbers` in `ch3-5.lun`).

### 5. Redefining a prelude name silently changes other prelude functions, but some names are "closed" (wart)

SICP's names collide with builtins all the time: `assoc` (3.3.3 tables), `double` (3.5.2), `merge` (ex 3.56),
`interleave` (3.5.3), `rand-int`, `check`, `first`/`rest`, `map`. From probing 20 names plus `get`, the rule seems
to be:
- **C natives are closed.** `count`, `conj`, `nth`, `list`, `get`, `assoc` and `double` are all in `nats[]`.
- **Prelude `defn`s are open.** `first`, `rest`, `map`, `filter`, `reduce`, `memoize`, `merge`, `interleave`,
  `partition`, `iterate`, `lmap`, `check` and `rand-int` can be redefined.

Which is which is invisible to the user. Redefining an open name also changes the prelude functions that call it.

```clojure
(defn first [s] :mine)
(*println* (ltake 2 (iterate inc 0)))
(defn map [f s] :mine)
(*println* (mapv inc [1 2]))
```
```
[]
:mine
```
```clojure
(defn assoc [key records] ...)   ; error: assoc is closed and cannot be redefined [:type]
(defn double [x] x)              ; error: double is closed and cannot be redefined [:type]
(defn merge [a b] ...)           ; accepted, silently
(defn rand-int [n] ...)          ; accepted, silently. ch3-1.lun does this; an audit of every top-level
                                 ; name in my six files found no other builtin shadowed
```
- Expected: prelude functions keep calling the prelude's own `first` and `map`, and a redefinition of a builtin
  gets a warning. Closed vs. open should not depend on whether a function is written in C, and the error kind
  should not be `:type`.
- Severity: **wart**. `(defn map ...)` breaking `mapv` is a nasty surprise for whoever does it.
- Workaround: give your own versions other names (`assoc-rec`, `doubles`, `smerge`, `sinterleave`, `expect`
  for the check helper).

### 6. A function that needs an implicit name can't be passed as a value to the code that provides it (wart)

The natural "process" API is `(parallel-execute p1 p2)`, where `p1` uses `*mem*` and `parallel-execute` runs
each process under a `run` that answers `*mem*`. But naming `p1` as a value captures the caller's `*mem*`, and
the caller has none:

```clojure
(defn p1 [] (*mem* :read :x))
(defn start [proc] (run (fn [*mem*] (proc))))
(start p1)
```
```
error: *mem* is not given here. It is an argument passed for you: bind it, as in (let [*mem* ...] ...) [:type]
    3 | (start p1)
```
- Expected: either it works (the provider binds `*mem*`), or the hint names the fix that applies here: pass
  `(fn [*mem*] (p1))`. The suggested `(let [*mem* ...])` is the wrong fix, and `:type` is an odd kind for it.
- Severity: **wart**. It is consistent with "lexical, not dynamic", but every caller ends up writing
  `(fn [*mem*] (p1))`.
- Workaround: write processes as `(fn [*mem*] ...)`, as `yields`/`escape` expect (`ch3-4.lun`).

### 7. `=` and `zero?` are not numeric: `(= 9 9.0)` is false, `(zero? 0.0)` is false (wart, and a bug for `zero?`)

`/` always gives a float, and the constraint network compares with `=`. The ex 3.37 network fails while it is
being built: the multiplier z·5 = 9 computes z = 1.8, then recomputes 1.8·5 = 9.0 and finds a contradiction
with the constant 9. In SICP, 9/5 is exact and `(= 9 9.)` is `#t`.

```clojure
[(zero? 0.0) (= 9 9.0) (= 77.0 77)]
```
```
[false false false]
```
```
error: Contradiction [9 9.0] [:contradiction]     ; from (c/ (cv 9) (cv 5)) in ex 3.37
```
The converter also prints `Probe: Fahrenheit temp = 77.0` where SICP prints `77`.
- Expected: `zero?` true for 0.0 (it is `(= x 0)` in the prelude). A numeric-equality function should exist,
  like Clojure's `==`, which is undefined here.
- Severity: **bug** for `zero?`, **wart** for `=` (it is a stated design decision, but there is no `==` to reach for).
- Workaround: `(defn num= [a b] (if (and (number? a) (number? b)) (and (<= a b) (<= b a)) (= a b)))`.

### 8. Queues: `rest` copies the whole vector, so a vector queue is quadratic (missing)

SICP's queue exists to make both ends O(1). The obvious Lunula queue (`conj` to insert, `rest` to delete) is
O(n) per delete. `slice` copies too.

```clojure
(let [v (vec (range 100000)) t0 (*clock*)
      r ((fn again [q n] (if (empty? q) n (again (rest q) (+ n 1)))) v 0)]
  [r (- (*clock*) t0)])
```
```
[100000 4150.405361056328]     ; ms: 4 s to drain 100k
```
- Expected: a persistent queue (Clojure has `PersistentQueue`), or an O(1) `rest`/`pop-front` on vectors.
- Severity: **missing**.
- Workaround: `{:head i :tail j :items {i x}}`, which is O(1) at both ends and gives a deque (ex 3.23) for free,
  or the two-vector banker's queue. Draining 20k items takes 170 ms naive, 4 ms with the index map and 3 ms with
  two vectors (`ch3-3-queue.lun`).

### 9. Objects as nested holds: each question searches outward, O(depth) (wart, performance)

Handles are first-class (`(hold 0 (fn [a] ...))` gives `a`, which can be put in a vector), so N objects can be
made by nesting N holds in CPS. A `swap!` on the outermost one then costs time proportional to the nesting depth:

```clojure
(defn with-cells [inits k] (if (empty? inits) (k []) (hold (first inits) (fn [c] (with-cells (rest inits) (fn [cs] (k (into [c] cs))))))))
(doseq [n [10 1000 4000]]
  (with-cells (vec (range n)) (fn [cs]
    (let [t0 (*clock*)] (dotimes [i 10000] (swap! (cs 0) inc)) (*println* n "outermost 10k swaps ms" (- (*clock*) t0)))
    (let [t0 (*clock*)] (dotimes [i 10000] (swap! (cs (dec n)) inc)) (*println* n "innermost 10k swaps ms" (- (*clock*) t0))))))
```
```
10   outermost 4.1 ms    innermost 3.3 ms
1000 outermost 115.3 ms  innermost 3.2 ms
4000 outermost 396.7 ms  innermost 2.6 ms
```
- Severity: **wart**. "A swap! takes a few hundred nanoseconds" is true only for the innermost hold.
- Workaround: one hold of a map keyed by id (design B in `ch3-1.lun`). It is O(1) and is the better design anyway.

### 10. LCG `rand-update` with the usual constants overflows, and the hint has infix arithmetic in it (wart + doc)

```clojure
(mod (* 1103515245 1126542223) 2147483648)
```
```
error: integer overflow [:overflow]
  hint: integers are 61 bits; use a float (1.0 * x) for bigger numbers
```
- Expected: wrapping or modular multiply (`unchecked-multiply`, or `bit-shift-left` and a mask). `bit-and`,
  `bit-or`, `bit-xor` and `bit-shift-right` exist, but `bit-shift-left` doesn't. The float advice is wrong for
  modular arithmetic, because it loses the low bits. `(1.0 * x)` is not Lunula syntax.
- Severity: **wart** (and **doc** for the hint).
- Workaround: Park–Miller `(mod (* 16807 x) 2147483647)`, whose products fit in 61 bits.

## Smaller warts

| # | Title | Repro → output | Expected | Severity | Workaround |
|---|---|---|---|---|---|
| 11 | `*clock*`'s unit is undocumented, and `doc` says it does not exist | `(doc *clock*)` → `*clock* is not defined`; `(*clock*)` → `287798986.04` (ms, monotonic) | Doc says "milliseconds"; `doc` knows host names | doc | Read `f_clock` in lunula.c. I first took it for seconds and believed `hold` was 1000× slower than it is |
| 12 | `doc` has no text for the chapter-3 core | `(doc hold)` → `hold: a function of 2 arguments`; the same for `memoize`, `lmap`, `iterate`, `swap!` | A sentence each | doc | Read the tour |
| 13 | from-scheme.md says `while` remains; it was removed | from-scheme.md:171 "`while`, `doseq` and `dotimes` remain"; `(while false 1)` → `undefined: while` (the hint is good) | Fix the guide | doc | A self-calling fn |
| 14 | `lmap` takes one stream; SICP's `stream-map` (ex 3.50) takes several; no `lnth`/stream-ref, no `lzip` | `(lmap + s1 s2)` → `lmap: expected 2 arguments, got 3 [:arity]`; `(lnth s 5)` → `undefined: lnth` | `lmap` variadic like `map`; `lnth` | missing | 3-line variadic `stream-map` |
| 15 | `gcd` missing (used in 3.1.2's Cesàro test, 1.2.5, 2.1.1) | `(gcd 12 18)` → `undefined: gcd` | Builtin | missing | Euclid in two lines |
| 16 | `def` inside `hold` is refused, so SICP's REPL session (each step a top-level `define`) must become one big `hold` body | `(hold 0 (fn [*c*] (def x 1)))` → `def belongs at top level` | n/a (design) | wart | One `let` per session, or return `@*sim*` and re-hold (but see #1 for closures in the state) |
| 16b | `defn` inside a top-level `let` is accepted, but `def` inside a `hold` body is refused; both are "not at top level" | `(let [x 1] (defn f [] x))` → `nil` (f defined); `(hold 0 (fn [*c*] (def x 1)))` → `:invalid` | One rule | wart | n/a |
| 17 | `swap!` on a world map returns the whole world, so every per-object update needs a `get` | `(fn [x] (swap! *world* update id + x))` returned `{0 25, 1 0}` instead of 25 (my first bug in ch3-1) | n/a | wart | `((swap! *world* update id + x) id)`; a `swap-in!` that returns the inner value would help |
| 18 | `-e` prints the value of the last form after its output, so a printing one-liner ends in `nil` | `lunula -e '(*println* 1)'` → `1` then `nil` | No echo of `nil`, or a flag to turn it off | wart | Ignore it |
| 19 | `lunula-asan` reports a leak in `bput` at exit for every program, even `(+ 1 2)` | `Direct leak of 18 byte(s) ... bput lunula.c:323` | Clean exit, or the leak suppressed in the binary | wart | `ASAN_OPTIONS=detect_leaks=0`, as tests/run.sh does |
| 20 | `(compare 1 1.0)` is 1: an int sorts after an equal float | `(compare 1 1.0)` → `1` | 0, or documented | wart | n/a |

## Chapter 3 ideas that don't translate (and why)

- **`set!` on a captured variable** (make-withdraw, make-accumulator, `rand` with local `x`). Names never change,
  and closures capture values. Local state is either an argument of a self-calling function (a coroutine), a slot
  in a held map, or a value threaded by hand. All three are in `ch3-1.lun`.
- **Objects that outlive the code that made them.** A `hold` lasts only while its function runs, so an object made
  at top level and used by later top-level forms (SICP's whole REPL style, `(define acc (make-account 100))`) is
  impossible. Everything lives inside one `hold` body. Pure values (design A) and coroutine objects (design C) do
  survive, because they are values. A coroutine account can even be `freeze`d to bytes (1.7 KB) and thawed.
- **Sharing and identity (3.3.1).** There is no `set-car!`, `set-cdr!`, `eq?`, `append!` or cyclic list. `z1` and
  `z2` in the `set-to-wow!` example are the same value (`=` and `hash` agree), and `count-pairs` (ex 3.16–3.17)
  can't tell shared cells from copies. Cycles (ex 3.13, 3.18–3.19) can't be built. Modelling sharing means making
  pointers explicit: a heap map of id → cell, where set-car! is an assoc on the heap and `eq?` is `=` on ids.
  `ch3-3-queue.lun` does that, including cycle detection. This is the one place where the Lunula answer is
  "write a memory".
- **"Same" vs "equal" (3.1.3).** With content equality, `(make-decrementer 25)` twice gives *equal* functions.
  The SICP question "are peter-acc and paul-acc the same?" has an answer only for objects with ids. There, two
  accounts with the same balance are different, and a joint account (ex 3.7) is two closures over one id, which
  is easy.
- **Concurrency (3.4).** There are no threads, no `parallel-execute` and no mutexes. What is there is better for
  *teaching* 3.4: a process is a run that asks for every shared read and write, and a scheduler under
  `all-results` enumerates every interleaving. `ch3-4.lun` reproduces SICP's {101 121 110 11 100} and, serialized,
  {101 121}. It also covers the lost update, ex 3.43's "total kept but not a permutation", and the deadlocking
  exchange, found in 2 of 6 schedules and fixed by ordered acquisition (ex 3.48, 176 schedules, none deadlock).
  What can't be shown is real parallel speedup or a real race.
- **Self-referential local streams (3.5.3–3.5.4).** See wart #2.
- **Memoized streams with side effects (ex 3.51, 3.52, 3.27).** See wart #3. The exercises that study *when*
  delayed code runs produce different answers, by design.
- **Exact rationals.** `exp-series` gives `1 1.0 0.5 0.1666…`, not `1 1 1/2 1/6`. The constraint network needs a
  numeric `=` (wart #7).
- **3.2, the environment model.** There is no frame mutation, so the half of 3.2 that explains how `set!` changes a
  binding in an enclosing frame has nothing to describe. The other half, frames as the values a closure captured,
  holds exactly. Lunula's "a function is its code plus its captured values" (tour §14) *is* that model, with
  content equality on top.

## What a Lunula-native design looks like for objects with state

I tried four designs and used the first and last everywhere:

1. **One `hold` of a world map, objects are ids** (design B in `ch3-1.lun`, the circuits, the constraints, the
   tables). This is the most SICP-like. `make-account` allocates an id in `*world*` and returns a message-passing
   closure over the id, so `((acc :withdraw) 50)` reads as in SICP. Wires are ids, the agenda is a field, and
   constraints are ids whose dispatch closures are stored in the world. SICP's `eq?` on `me` becomes `=` on ids,
   and joint accounts (ex 3.7) are two closures over one id. The costs:
   - everything must run inside the hold;
   - `swap!` returns the whole world;
   - closures stored in the world tie the world to that hold (#1).
   The half-adder transcript (`sum 0`, `carry 0`, `sum 8`, `carry 11`, `sum 16`) came out right on the first run.
2. **A coroutine per object** (design C). `make-account` is a paused run, `(send k msg)` gives
   `[reply next-k]`, and the state is the argument of a self-calling function. It is the purest form of an "object
   as a process", but there is no identity. You have to thread `next-k`, an old `k` still answers with its old
   state (the account forks), and two accounts with equal history are `=`. It is cheap: 100k messages took 39 ms.
   It can be frozen.
3. **Nested holds with first-class handles**: each object is its own hold, and "allocation" is nesting, in CPS.
   It works, but a question costs O(nesting depth) (#9), and the CPS shape is awkward.
4. **Pure world threading** (design A, the second circuit port). Every `!` procedure takes the world and returns
   the next one, and actions are `(fn [world] world')`. It is about as long as the hold version (the `let` chains
   replace `swap!`), with no restrictions: the world is an ordinary value you can return, keep, compare, freeze or
   fork. The hold port and the pure port give the identical log.

My recommendation: model the world as a value (design 4), and use a `hold` (design 1) only as a convenience that
saves threading it through deep call chains. Keep closures *out* of held state, or at least never let them leave
the hold.

## Things that were nicer than in Scheme

- **Testing randomness and I/O needs no mocking framework.** `(let [*rand* (fn [] 0.25)] (monte-carlo ...))`
  makes a Monte Carlo run deterministic, and `with-out-str` captures the probe output for an assertion.
- **The state is a value, so rollback, snapshots and comparisons are free.** A queue's old versions stay valid
  (ex 3.21's confusion can't arise: a queue prints as itself). The circuit world can be returned from the hold and
  inspected. A coroutine account can be `freeze`d.
- **Interleavings for 3.4 come from a 25-line scheduler over runs and `*choose*`.** It enumerates every schedule,
  finds deadlocks and checks invariants over all of them. SICP can only draw the timing diagrams.
- **Implicit names show which state a function touches.** `(doc withdraw)` lists `*balance*`, and an object's
  dependencies are in its signature rather than hidden in a closure.
- **`(def fib (memoize fib))`, rebinding the same name, memoizes the recursion too**, because inner calls go
  through the global (`slow-fib` in `ch3-3-queue.lun`: fib 70 is instant). Under a *different* name,
  `(def memo-fib (memoize fib))`, the inner calls still go to the plain `fib`, as in SICP's ex 3.27.
- **Memoized functions keyed on functions work**, because functions compare by content. That is what lets a global
  memo table stand in for `letrec` in `solve`.
- **Top-level self-referential streams** (`ones`, `integers`, `fibs`, `hamming`, `primes` with a `prime?` that
  uses `primes`, and the mutually recursive `sine-series`/`cosine-series`) are all literal transcriptions, and the
  cons-stream macro is one line, because a stream is the prelude's own `[x thunk]`.
- **Error messages were mostly good.** Using a handle after its hold (when nothing else is around), `swap!` on a
  non-state, `def` inside a function, `set!`, `delay`/`force` and `while` all name the Lunula way to do it.
