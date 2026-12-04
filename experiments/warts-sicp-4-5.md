# Warts found porting SICP chapters 4 and 5 to Lunula

Ported files are in `experiments/sicp/`. Each runs on its own with `lunula FILE`, checks
its results, and prints a summary:

| File | What | Checks | Wall time |
|---|---|---|---|
| `ch4-1-eval.lun` | 4.1 metacircular evaluator (quote, define, set!, if, lambda, begin, cond, let, internal defines, primitives) plus 4.1.7 analyze-then-execute | 13 | 1.8 s (most of it is the timed runs) |
| `ch4-2-lazy.lun` | 4.2 lazy evaluator, memoized thunks as store cells, lazy cons streams, ex 4.29 | 4 | 0.01 s |
| `ch4-3-amb.lun` | 4.3 puzzles with the built-in `*choose*`, plus the amb evaluator (amb, set! undone on backtrack, permanent-set!) | 10 | 0.2 s |
| `ch4-4-query.lun` | 4.4 query system: unification with `&` tails, and/or/not/lisp-value, rules, the Microshaft database. Two versions: generators of frames, and SICP's lazy streams of frames | 18 | 0.15 s |
| `ch5-regsim.lun` | 5.1–5.2 register-machine simulator (machine as a value), GCD, factorial, Fibonacci, stack statistics | 15 | 1.0 s |
| `ch5-4-eceval.lun` | 5.4 explicit-control evaluator, run on the ch5 simulator; stack statistics match SICP ex 5.26/5.27 exactly | 10 | 0.3 s |

Timings (interpreter, this machine). These are single runs unless marked, and they vary by
about ±25% from run to run (interpreted `fib 20` measured anywhere from 159 to 236 ms):

- 4.1 evaluator: interpreted `(fib 20)` takes 165 ms, against 0.18 ms for native Lunula. With
  analysis done first (4.1.7) it takes 111 ms. An interpreted tail loop of 1e5 iterations
  runs in constant stack and takes 800 ms (560 ms analyzed). That is about 5–8 µs per
  interpreted procedure call.
- Cost of the mutable environments: `ch4-1-eval.lun` also contains a version with
  immutable environment chains (globals in a hold, no `set!` on locals). Best of 3 for
  `(fib 20)`: store of frames 167 ms, analyzed 116 ms, immutable chain 97 ms. The store
  costs about 1.7×.
- All six files give the same results with `-O` and under `lunula-asan`, with no ASan
  errors (leak detection off; see #18).
- 4.3: multiple-dwelling over all 5^5 branches takes 1.7 ms with `*choose*` directly and
  143 ms in the amb evaluator.
- 5.2: the simulator runs about 360 ns per machine instruction. Fib 25 is 2.8M
  instructions in 1.0 s. ECEval fib 16 is 886k machine instructions in 320 ms.

Severity: **bug** means wrong or pathological behaviour. **wart** means it works as
designed but bites. **missing** means something absent. **doc** means the docs are wrong
or silent.

---

## 1. Ending a `hold` whose state is a large flat map takes quadratic time

```clojure
(let [t0 (*clock*)
      t1 (hold {} (fn [*s*] (dotimes [i 100000] (swap! *s* assoc i i)) (*clock*)))]
  [(int (- t1 t0)) (int (- (*clock*) t1))])
;; => [59 373]        100k keys: 59 ms of swaps, then 373 ms just to leave the hold
;; with 200000 keys: [125 1512]   (doubling n multiplies the exit time by about 4)
;; state {:m {}} with (swap! *s* assoc-in [:m i] i), 200000 keys: [159 0]
;; a vector grown with swap! conj: exit 0.6 ms at 100k
```

- **Expected:** leaving a hold costs O(1), or at worst O(n). `spec/holds.md` row 12
  promises "amortised O(log n); sharing alone never triggers an O(n) copy".
- **Severity:** bug (performance).
- **Workaround:** nest the map one level down (`{:m {}}` with `assoc-in`), or keep the
  store as a vector. I first wrote the 4.1 evaluator's store as
  `{:next n :frames {id frame}}` and hit this. It now uses a vector of frames whose index
  is the id.
- **Note:** the time is spent when the hold ends, not in the swaps: gets and inserts on
  the finished map are fast. String keys behave the same: 100k keys give `[98 588]`.

## 2. `rest` (cdr) and cons-by-`into` are O(n), so SICP's car/cdr recursion is quadratic

```clojure
(defn len [xs] (if (empty? xs) 0 (+ 1 (len (rest xs)))))
(let [xs (apply list (range 20000)) t (*clock*)] [(len xs) (int (- (*clock*) t))])  ;; => [20000 161]
(let [xs (apply list (range 40000)) t (*clock*)] [(len xs) (int (- (*clock*) t))])  ;; => [40000 658]
;; consing up a 40000-list with (into (list i) acc): 5.2 s
;; (slice v 1) and (drop 1 v) are also O(n); indexing with nth is linear overall: 0.5 ms
```

- **Expected:** `from-scheme.md` maps `car`/`cdr`/`cons` to `first`/`rest`/`(into [x] xs)`
  in a table, so `rest` looks like a free operation. Every list-walking procedure in SICP
  (map, append, the evaluator's own `eval-sequence` and `list-of-values`) becomes O(n²).
- **Severity:** wart (performance), and doc: the cost is not stated anywhere.
- **Workaround:** walk by index, or use `reduce`/`map` instead of first/rest recursion. In
  the evaluators the lists are short (argument lists, bodies), so it did not matter there.
  It would matter for an interpreted `map` over a long list.

## 3. `#t` and `#f` read silently as tags, which changes the meaning of pasted Scheme

```clojure
[(if #t :yes :no) (if #f :yes :no)]     ;; => [:no :no]
(count '(if #t 1 2))                     ;; => 3
(nth '(if #t 1 2) 1)                     ;; => #t 1
```

- **Expected:** a reader error ("`#t` is Scheme; write `true`"). Instead `#t 1` is the
  value 1 tagged `t`, so `(if #t :yes :no)` is `(if <tagged :yes> :no)`, which gives
  `:no`. Any SICP program pasted with `#t`/`#f` (the query system and the evaluator
  exercises are full of them) runs and gives wrong answers.
- **Severity:** wart, close to a bug: silent wrong results.
- **Workaround:** write `true`/`false`. `from-scheme.md` gives the mapping but does not warn
  that the Scheme spelling is accepted with another meaning.

## 4. A dotted pair reads as a symbol `.`

```clojure
(let [[name & params] '(f . args)] params)   ;; => (. args)
```

- **Expected:** a reader error. SICP's `(define (f . args) ...)` and the query system's
  `(?u . ?v)` patterns read without complaint, as lists with a `.` element.
- **Severity:** wart.
- **Workaround:** pick a convention. In the query system I used `(?u & ?v)` and taught
  `unify` and `instantiate` about `&`.

## 5. `memoize` silently does not cache a thunk that uses state held outside it

```clojure
(hold 0 (fn [*n*] (let [t (memoize (fn [] (swap! *n* inc) :v))] (t) (t) (t) @*n*)))   ;; => 3
```

- **Expected (SICP 4.2):** a memoized thunk runs once. Lunula's documented rule ("keeps a
  value only when computing it asked nothing of the code around") makes the lazy
  evaluator's natural thunk, `(memoize (fn [] (actual-value exp env)))`, re-evaluate every
  time it is forced: forcing reads the held store of environments.
- **Severity:** wart. The behaviour is documented, but it fails silently: no error, just
  repeated work and repeated side effects. SICP ex 4.29's `count` would show 2 instead of 1.
- **Workaround:** keep thunks as cells in the store (`{:thunk exp :env id}`, replaced by
  `{:value v}` when forced). See `ch4-2-lazy.lun`, which also demonstrates the failing
  memoize version.
- **Wish:** a way to say "cache anyway" (`memoize!`), or a debug warning when a memoized
  function never caches.

## 6. Functions that use an implicit name cannot go in a top-level table

```clojure
(defn bump [] (swap! *st* inc))
(def table {:bump bump})
;; error: *st* is not given here. It is an argument passed for you: bind it, as in (let [*st* ...] ...) [:type]
```

- **Expected (SICP's data-directed style):** a top-level table of special forms or machine
  operations. A function stored as a value is wrapped with the implicit names in scope
  where it is made, and none are in scope at the top level.
- **Severity:** wart (design consequence).
- **Workaround:** build the table inside the hold, as a function that returns it:
  `(defn eceval-ops [] {...})`, called inside `(hold store (fn [*store*] ...))`. That is
  what `ch5-4-eceval.lun` does. In the evaluators I dispatched with `case` instead of a
  table.

## 7. An evaluator cannot be extended through an implicit table of handlers that call back into it

```clojure
(defn ev [x] (if-let [h (*special* x)] (h x) [:plain x]))
(defn twice-h [x] [:twice (ev :other)])          ; a handler calls ev, which needs *special*
(let [*special* {:t twice-h}] (ev :t))
;; error: *special* is not given here. It is an argument passed for you: bind it, as in (let [*special* ...] ...) [:type]
```

- **Expected:** the obvious way to add `amb` to a library evaluator without copying it:
  pass the extra special forms in an earmuffed map. The map's values need the map itself
  in scope, which is circular.
- **Severity:** wart.
- **Workaround:** handlers take the evaluator as an explicit argument, or (what I did) copy
  the evaluator into `ch4-3-amb.lun` and add an `amb` case.

## 8. Code built with `map`/`filter`/`reverse`/`concat` is a vector, not code, and nothing tells you

```clojure
(eval (map identity '(+ 1 2)))     ;; => [#fn[+] 1 2]      (evaluated as a vector, not a call)
[(type (map inc '(1 2))) (type (filter odd? '(1 2))) (type (reverse '(1 2)))
 (type (rest '(1 2))) (type (concat [0] '(1)))]   ;; => [:vector :vector :vector :list :vector]
(= '(1 2) [1 2])                   ;; => true
(list? '(1))                       ;; error: undefined: list? [:undefined]  hint: did you mean `list`?
```

- **Expected:** a way to ask "is this a list?" (`list?`, `seq?` or `pair?`), and code
  transformers that keep the list type. `rest`, `conj`, `assoc` and `into '()` keep
  `:list`; `map`, `filter` and `reverse` don't, and `concat` follows its first argument.
  Because `=` ignores the difference, tests cannot catch a transformer that returns
  vector-shaped code. If `let->combination` builds the application with `map`, the
  evaluator sees a vector, not a combination, and raises "Unknown expression type", far
  from the transformer that made it. Lunula's own `eval` is worse: it evaluates the
  vector and returns it.
- **Severity:** missing (`list?`) plus wart (inconsistent type preservation).
- **Workaround:** `(defn seq? [x] (= (type x) :list))` in every file, and build code with
  `(into '() ...)` or `list`/`apply list`.

## 9. Redefining a built-in is silent, and can change a prelude function that uses it

```clojure
(defn map [f xs] :mine)
(mapv inc [1 2 3])          ;; => :mine
(defn check [a b] ...)      ;; silently replaces the built-in contract `check` (tour §7)
(defn assoc [m k v] :mine)  ;; error: assoc is closed and cannot be redefined [:type]
```

- **Expected:** a user `def` shadows the name for user code only, or at least prints a
  warning. SICP teaches by defining `map`, `filter`, `accumulate` and so on at top level.
  Of the cases I probed, only `mapv` picked up a user `map`: `remove` after redefining
  `filter`, `second` after `first`, and `for`, `mapcat`, `keep` and `zipmap` after `map`
  were all unaffected. Some names are closed (`assoc`) and others are not (`map`,
  `check`), with nothing to tell you which. The task's suggestion of a `check` helper
  would have replaced `check` without a word.
- **Severity:** wart, with a small bug (`mapv` going through the user's global `map`).
- **Workaround:** use distinct names (`expect`, `m-eval`, `m-apply`). I checked every
  top-level name in these files against `doc`.

## 10. A list pattern in `match` gives a misleading error

```clojure
(match '(if a b c) ('if t c a) [t c a] _ :no)
;; error: undefined: t [:undefined]
;;   hint: nothing has that name here. def it (at top level) before code that runs uses it, or bind it with let
```

- **Expected:** either the pattern works (a list is a vector, and `['if t c a]` does
  match), or a `:syntax` error saying "write list patterns as vectors: ['if t c a]". The
  error complains about `t`, a name the pattern was meant to bind.
- **Severity:** wart (error message).
- **Workaround:** use vector patterns: `['if p c a]` matches a list.

## 11. `(*choose* 3)` says "not a map"; `(*choose* nil)` silently fails the branch

```clojure
(all-results (fn [*choose*] (*choose* 3)))      ;; error: not a map [:type]
(all-results (fn [*choose*] (*choose* nil)))    ;; => []
```

- **Expected:** "choose: expected a collection of choices, got 3". The tour's nim example
  calls `*choose*` with two arguments under a hand-written handler, which makes it unclear
  what the built-in one accepts.
- **Severity:** wart (error message).
- **Workaround:** none needed once you know: pass a vector, `(*choose* (range n))`.

## 12. `first-result` gives `nil` both for "no solution" and for a solution that is `nil`

```clojure
[(first-result (fn [*choose*] (*choose* [nil 1]))) (first-result (fn [*choose*] (*choose* [])))]
;; => [nil nil]
```

- **Expected:** a way to tell the two apart, such as a not-found argument or
  `[value]`/`nil`.
- **Severity:** wart.
- **Workaround:** wrap the result, `(first-result (fn [*choose*] [(search)]))`, or use
  `all-results`.

## 13. `doc` on prelude functions gives only the arity

```clojure
(doc lfilter)    ;; lfilter: a function of 2 arguments
(doc hold)       ;; hold: a function of 2 arguments
(doc time)       ;; time: a macro of 1 forms     ("1 forms")
```

- **Expected:** one line saying what it does. `lfilter`, `lmap`, `lrest`, `ltake` and
  `iterate` (the lazy-stream helpers) are mentioned only in passing in the tour, so `doc`
  was the only place to learn them, and it says nothing.
- **Severity:** doc.
- **Workaround:** none; read the prelude source in `lunula.c` (search for `(defn lfilter`).

## 14. No bignums: SICP's factorials overflow, and the hint is written in infix

```clojure
(defn fact [n] (if (= n 1) 1 (* n (fact (- n 1)))))
(def results [(fact 10) (fact 21)])
;; error: integer overflow [:overflow]
;;     1 | (defn fact ...) (def results [(fact 10) (fact 21)])
;;   hint: integers are 61 bits; use a float (1.0 * x) for bigger numbers
```

- **Expected:** the limit is documented. But the hint's `(1.0 * x)` is infix: in Lunula it
  is a call of `1.0` (`error: not a function: 1.0`). It should say `(* 1.0 x)`. The
  location also points at the whole top-level form rather than the `*` that overflowed.
- **Severity:** missing (bignums), plus a bad hint.
- **Workaround:** the register-machine factorial checks stop at n = 19.

## 15. "Unexpected )" names one line and shows another

```clojure
;; file:
;; 1 (def a 1)
;; 2 (def results
;; 3   (concat
;; 4     [(f (g
;; 5           [1 2])))
;; 6      3]
;; 7     [4]))
error: line 5: unexpected ) [:syntax]
    2 | (def results
  hint: there is a ) with no ( to close: count the parens on this line
```

- **Expected:** the excerpt shows line 5. "This line" in the hint is the wrong line. In a
  300-line controller listing this sent me to the top of the form instead of the stray
  paren (line 305 named, line 294 shown).
- **Severity:** bug (error reporting).
- **Workaround:** none; bisect by hand, or check the form with an editor's paren matching.

## 15b. Runtime errors point at the top-level form, with no call stack

```clojure
;; file:
;;  1 (defn inner [x]
;;  2   (* x (inner2 x)))
;;  3 (defn inner2 [x] (raise {:error :boom :message "boom"}))
;;  ...
;;  8 (def results
;;  9   [1
;; 10    2
;; 11    (inner 3)])
error: boom [:boom]
    8 | (def results
```

- **Expected:** the line of the `raise` (3), or at least the call on line 11, ideally with
  the chain of calls. Every failure in these ports pointed at the outermost form: an
  overflow deep inside the register-machine run, an unbound variable inside the
  interpreted program, a failed `expect` in a 20-check vector. With an interpreter
  running inside an interpreter, "somewhere in `(def results ...)`" is very little to go
  on.
- **Severity:** wart (error reporting); missing (a backtrace).
- **Workaround:** put the label in the error value (my `expect` takes one), and split big
  top-level forms.

## 16. A library's top level cannot print, so a script that is also a library needs `main`

```
(import "ch5-regsim.lun" :as rs)
error: *println* is not given here. ... The host gives it to a program's top level and main,
but not to a library's top level: a library's functions take it from their callers [:type]
```

- **Expected:** this is by design, and the error is excellent. But the idiom (put the
  script part in `(defn main [] ...)`, which `lunula file` runs and `import` does not) is
  not stated in `from-scheme.md`, which is where a SICP porter looks.
- **Severity:** doc.
- **Workaround:** `ch5-regsim.lun` prints only from `main`, and `ch5-4-eceval.lun` imports it.

## 17. `(conj (m :stack) x)` then `assoc` copies; `update` does not

```clojure
(let [m {:stack [] :n 0} c (%copies)
      m2 ((fn again [m i] (if (< i 1000) (again (let [s (conj (m :stack) i)] (assoc m :stack s)) (inc i)) m)) m 0)]
  [(count (m2 :stack)) (- (%copies) c)])          ;; => [1000 65]
;; the same with (update m :stack conj i)          ;; => [1000 0]
```

- **Expected:** this is `spec/holds.md` case 4, so it is documented, and the copies stop
  once the vector passes 64 items. In the register machine, though, the stack stays
  small (depth ≤ 48), so the natural "take the stack out, push, put it back" copied it on
  every push: 971,138 copies for fib 25, against 2 with `update`. The time difference was
  small (about 7%).
- **Severity:** wart (an invisible performance cliff, measurable only with `%copies`).

## 18. Smaller things

- **No `index-of`/`memq`/`member` for vectors or lists:** `(index-of [1 2 3] 2)` raises
  `:undefined`. I wrote `memq` by hand. (missing)
- **Maps print with commas, but the guides show them without:** `{:name "Luna" :phases 8}`
  prints `{:phases 8, :name "Luna"}`, while `from-scheme.md` shows
  `;; => {:phases 8 :name "Luna"}`. (doc)
- **`(/ 1 0)` is `##Inf`:** so SICP's way of making an argument fail if evaluated does not
  fail. The lazy evaluator test uses an `error` primitive instead. (documented; wart for SICP)
- **`lunula-asan` run by hand loses the program's output:** `lunula-asan -e '(*println* 1)'`
  prints an empty line, then "LeakSanitizer: detected memory leaks ... 8 byte(s) ... in
  bput", and exits 1. The output buffer is the leaked allocation, and it is never
  written. The test scripts set `ASAN_OPTIONS=detect_leaks=0`; with that, all six files
  run clean. Running the ASan build directly is what CLAUDE.md suggests for checking
  memory bugs, and its output is lost. (wart, tooling)
- **The guide says `cond` takes flat pairs:** correct. But an interpreted language with
  Scheme `cond` clauses next to Lunula's flat `cond` in the same file is easy to mix up.
  Not a bug.

---

## Ideas that don't translate

- **Mutable environments.** There are no mutable frames, so an environment is an id into a
  store held by `hold`. This works (define, set! and closures over set! variables all
  behave), but:
  - Frames are never reclaimed. After `(fib 20)`, 21,892 frames are left; after a 1e5
    tail loop, 100,002. A long-running interpreter needs its own garbage collector over
    the store.
  - It costs about 1.7× an evaluator with immutable environment chains (best of 3 for
    `fib 20`: 167 ms against 97 ms).
  - Every operation that touches an environment depends on `*store*`. This spreads
    through the signatures (fine with implicit args) and blocks top-level tables (#6).
- **A closure whose environment contains itself** (recursive `define`). This is
  impossible as a value: values cannot form cycles. The store of ids is the only way,
  for the same reason SICP needs mutation.
- **Memoized thunks** (4.2) as closures: see #5. They have to be store cells.
- **gensym in a pure lazy stream.** The query system renames rule variables with a global
  counter. In a hold, a stream tail that draws a new id would not be memoized and would
  draw new ids each time it is forced. The stream version derives the id from the frame
  (its size plus its hash). That is a hack: it works for these queries but is not
  guaranteed unique. The generator version keeps the counter in a hold and has no problem.
- **Dotted pairs and improper lists:** `(?u . ?v)`, `(define (f . args))`. A `&`
  convention replaces them (#4).
- **Instruction objects mutated to hold their execution procedures** (5.2). The assembler
  produces a vector of `(fn [machine] machine')` instead. Labels are integer pcs, and
  `(goto (reg continue))` jumps to a stored integer. This was cleaner than SICP, not worse.
- **cons/car/cdr as O(1)** (#2).
- **Interactive `try-again`** at an amb driver loop. You can do it by stepping a `run` by
  hand. I used `all-results`/`first-result`, which cover what the exercises need.
- **Bignums** (#14): SICP's factorials over 20!.

## Things that were nicer than in Scheme

- **amb is built in.** The amb evaluator's `amb` is one line, `(m-eval (*choose* alts) env)`,
  with no success and failure continuations threaded through every `analyze` procedure as
  in SICP 4.3.3. The puzzles are written directly in Lunula with `*choose*`, and a 4-line
  macro makes `amb` over expressions. Multiple-dwelling over all 3,125 branches takes 1.7 ms.
- **Undoing set! on backtrack, and permanent-set!, came free.** A hold *inside*
  `all-results` is forked per branch: the interpreted language's set! is undone when the
  search backtracks, as SICP requires, with no undo code. A hold *outside* is shared,
  which is exactly `permanent-set!` (ex 4.51); it gives SICP's `(a b 2) (a c 3) ...`. The
  natural-language parser's `*unparsed*` global became a hold inside the search with no
  restore logic.
- **The query system's `and` is a rebinding of `*yield*`.**
  `(let [*yield* (fn [f] (conjoin (rest qs) f))] (qeval (first qs) frame))` is a success
  continuation, and implicit args pass it through every function for free. `not` is
  `escape`. It came out shorter than the stream version and 1.6× faster (50 ms against 82 ms for 20 runs of `(outranked-by ?x ?y)`).
- **The machine is a value.** `run-machine` returns a new halted machine. The original is
  unchanged and can run again (the checks rely on this). Stack statistics are a map in the
  machine, not an object with messages. With `update`, the whole run does 2 copies.
- **Tagged values and `match`.** `#proc {:params ps :body b :env e}` and `#primitive f`,
  matched in `m-apply`, read better than SICP's `(tagged-list? p 'procedure)` and `cadddr`.
- **Proper tail calls through the interpreter.** An interpreted tail loop of 1e5 runs in
  constant Lunula stack, and interpreted non-tail recursion went 30,000 deep without
  trouble.
- **The ECEval stack statistics match SICP exactly:** recursive factorial max depth 5n+3,
  pushes 32n−16; iterative factorial depth 10, pushes 35n+29. Writing the simulator as a
  pure step function did not change the machine's behaviour at all.
- **`check` would have been the natural name for the test helper, but it is the contract
  built-in (#9), so every file uses `expect`.**
- **Error messages about implicit arguments are very good.** Each one says what is
  missing, that it is passed for you, and how to bind it. The library-top-level message
  explains the host rule in one sentence.
