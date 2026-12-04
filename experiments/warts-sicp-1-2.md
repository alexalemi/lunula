# Warts found porting SICP chapters 1–2 to Lunula

The ports are in `experiments/sicp/`: `ch1-1.lun`, `ch1-2.lun`, `ch1-3.lun`, `ch2-1.lun`, `ch2-2.lun`, `ch2-3.lun`,
`ch2-4.lun` and `ch2-5.lun`, with the shared helper `expect.lun` (`expect`, `expect-near` and the `with-checks`
macro). Every file runs standalone (`lunula ch2-5.lun`) and exits 0. The eight files run 255 checks in all, and give the same
results with `-O`. `ch2-2.lun` also writes `square-limit.svg`.

I re-ran every repro below against `./lunula` (built 2026-12-04 07:32) and pasted the output exactly. Severity is one of
**bug**, **wart**, **missing**, **doc** or **slow**. The list is roughly ordered by how much each one cost me.

**Ranked by how much they would bother a user:** 1 (copying `rest` and cons), 4 (`zero?`/`=` on 0.0), 5 (no
backtrace), 2 (implicits captured at closure creation), 3 (a big literal kills the file, wrong line), 6 (`'`/`~` split
symbols), 8 (closed and shadowable names), 7 (dotted params), 11 (no `match` guards), 10 (missing Scheme hints).

---

## 1. The documented `car`/`cdr`/`cons` replacements copy: cdr-down is O(n²), and cons-building is far worse

The prelude defines `(defn rest [v] (if (= 0 (count v)) v (slice v 1)))`, and `drop` is a `slice` too. `slice`
copies. from-scheme.md's table maps `(cdr xs)` to `(rest xs)` and `(cons x xs)` to `(into [x] xs)`.

```lunula
(defn tm [label f] (let [t (*clock*) v (f)] (*println* (format "%-28s %9.1f ms" label (- (*clock*) t))) v))
(def n 100000)
(tm "rest loop" (fn [] ((fn again [xs k] (if (empty? xs) k (again (rest xs) (inc k)))) (vec (range n)) 0)))
(tm "drop 1 loop" (fn [] ((fn again [xs k] (if (empty? xs) k (again (drop 1 xs) (inc k)))) (vec (range n)) 0)))
(tm "pop/peek loop (from the end)" (fn [] ((fn again [xs k] (if (empty? xs) k (again (pop xs) (+ k (peek xs))))) (vec (range n)) 0)))
(tm "into [x] xs (cons) build" (fn [] (count ((fn again [i acc] (if (< i n) (again (inc i) (into [i] acc)) acc)) 0 []))))
(tm "conj build" (fn [] (count ((fn again [i acc] (if (< i n) (again (inc i) (conj acc i)) acc)) 0 []))))
(tm "index loop" (fn [] (let [v (vec (range n))] ((fn again [i k] (if (= i (count v)) k (again (inc i) (+ k (v i))))) 0 0))))
```
**Happened:**
```
rest loop                       4461.8 ms
drop 1 loop                     4723.4 ms
pop/peek loop (from the end)       4.4 ms
into [x] xs (cons) build       34824.6 ms
conj build                         1.5 ms
index loop                         3.6 ms
```
At 20k items the `rest` loop takes about 220 ms. Five times the items costs about twenty times the time. `(%copies)`
reports 0 throughout, so the copying is invisible to the tool the docs give for spotting copies.
Building 100k items with the `cons` idiom takes **35 seconds**. That is the shape of SICP's `append`, `map`,
`enumerate-interval` and `accumulate` with `cons`.
**Expected:** An O(1) `rest` (an offset view), or at least a prominent cost note next to the car/cdr/cons table.
**Severity:** slow (also doc).
**Workaround:** treat the vector's END as the head of the list. `peek`/`pop`/`conj` are the O(1)
`car`/`cdr`/`cons` (4.4 ms for 100k), at the price of reversed order. Otherwise walk by index, or use
`reduce`/`map`/`mapcat`. I kept the textbook shape for textbook sizes. In ch2-3 the ordered-set and Huffman code
indexes into vectors, and ch2-3's `list->tree` passes an index for "the remaining elements".

## 2. An earmuffed name is captured where a closure is made, so it cannot be supplied later by whoever calls it

There are three faces of this, and each blocked a direct SICP port.

```lunula
;; (a) a higher-order function cannot provide an implicit to the function it is given
(defn note [x] (swap! *log* conj x))
(defn with-log [f] (hold [] (fn [*log*] (f) @*log*)))
(*println* (with-log (fn [] (note 1) (note 2))))
```
**Happened:** `error: *log* is not given here. It is an argument passed for you: bind it, as in (let [*log* ...] ...) [:type]`
at line 3.

```lunula
;; (b) SICP 2.4/2.5: a table entry that itself calls a generic operation
(defn apply-generic [op & args] ((get *ops* [op (map tag args)]) (untag (first args))))
(defn real-part [z] (apply-generic :real-part z))
(defn complex-package [] {[:real-part [(quote complex)]] (fn [z] (real-part z))})
(def ops (complex-package))
```
**Happened:** `error: *ops* is not given here. ... [:type]` at `(def ops (complex-package))`.
Layering half works: `(let [*ops* (rect-package)] (merge *ops* (complex-package)))` builds, and complex entries
then see the rect layer below them. An entry that needs the table that *contains itself* sees only the lower layer,
though. Examples are a complex whose parts are complex, a polynomial with polynomial coefficients, and the tower,
where `raise` from real to complex calls the complex package. Taking real-part of a complex holding a complex gives
`{:error :type, :message "not a function: nil"}`. Recursive data needs the table to tie a knot, and a captured
implicit can't.

```lunula
;; (c) SICP 2.2.4: painters that draw with a *draw-line* the caller supplies
(defn segments->painter [segs] (fn [frame] (doseq [[a b] segs] (*draw-line* (frame a) (frame b)))))
(def diag (segments->painter [[[0 0] [1 1]]]))
```
**Happened:** `error: *draw-line* is not given here. ...` at the `def`.

**Expected:** Some way to write "this function needs `*x*` from whoever calls it", for callbacks, table entries and
painters. Implicits are the documented way to pass the world, and many SICP structures are closures that are made
first and run later under a context.
**Severity:** wart (a design limit, and it decides how 2.4, 2.5 and the picture language have to be written).
**Workaround:** make the earmuffed name an explicit first parameter of the closure, `(fn [*ops* z] ...)`, and have
the caller pass it: `(apply proc *ops* args)`. That works, because an explicit `*ops*` parameter is not also implicit,
and it is what ch2-4 and ch2-5 do for every table entry. For (a), `expect.lun` uses a macro (`with-checks`) instead
of a function taking a thunk. For (c), painters are pure: they return the segments they would draw.

## 3. One integer literal that is too big aborts the whole file before anything runs, as "integer overflow"

```lunula
(*println* "starting")
(defn checks []
  [(+ 1 2)
   (* 3 4)
   2432902008176640000])
(*println* (checks))
```
**Happened:** "starting" is never printed. Instead:
```
error: integer overflow [:overflow]
    2 | (defn checks []
  hint: integers are 61 bits; use a float (1.0 * x) for bigger numbers
```
The reported line is 2, the start of the top-level form, but the literal is on line 5. Mine was a 40-line
`with-checks` block, and I spent a while hunting for which runtime computation overflowed, because a runtime error
in an earlier line (`(defn double ...)`, see 8) was being hidden by this read-time error.
**Expected:** A reader error such as "integer literal 2432902008176640000 is too large (max 2^60-1)" with the line of
the literal. The hint should also be Lisp: `(* 1.0 x)`, not the infix `(1.0 * x)`.
**Severity:** bug (bad message, and the reported line is wrong) plus doc (the infix hint).
**Workaround:** 19! is the largest factorial that fits. I wrote the 20! expectation as a check that it raises
`:overflow`.

## 4. `(= 0 0.0)` and `(zero? 0.0)` are false, but `(<= 0.0 0)` and `(>= 0.0 0)` are true, and there is no numeric `==`

```lunula
[(= 0 0.0) (zero? 0.0) (<= 0.0 0) (>= 0.0 0) (compare 1 1.0) (get {0 :zero} 0.0)]
```
**Happened:** `[false false true true 1 nil]`. `zero?` is the surprising one: it is a numeric predicate, and it says
0.0 is not zero. `compare` says 1 > 1.0, while `<` and `>` say neither is bigger.
The consequence in SICP (ex 2.19, UK coins with a half penny):
```lunula
(defn cc [amount coins]
  (cond (= amount 0) 1
        (or (< amount 0) (empty? coins)) 0
        :else (+ (cc amount (rest coins)) (cc (- amount (first coins)) coins))))
(*println* [(cc 10 [5 2 1]) (cc 10 [5 2 1 0.5]) (cc 10.0 [5 2 1])])
```
**Happened:** `[10 10 0]`. Once a float enters, `amount` never equals `0`, so the answer is silently wrong. In Scheme,
`(= 0 0.0)` is `#t`.
**Expected:** `zero?`, `pos?` and the like work on all numbers. A numeric equality (`==`, as in Clojure) exists for
code where an int and a float can meet. `compare` agrees with `<`.
**Severity:** wart (`zero?` is a bug in my book).
**Workaround:** `(defn num-zero? [x] (= (double x) 0.0))` in ch2-2, a tolerance-based `equ?` for reals in ch2-5,
and `expect-near` in the test helper.

## 5. Errors carry no backtrace and no inner line, only the top-level form

```lunula
(defn f [x]
  (let [y (+ x 1)]
    (nth [1 2] y)))
(defn g [x] (+ 1 (f x)))
(g 5)
```
**Happened:**
```
error: nth: index 6 out of range (count 2) [:range]
    5 | (g 5)
```
No `f`, no `g` and no line 3. With a test harness this is severe: every failure inside `(with-checks ...)` points at
the first line of that block. I bisected by hand twice, by commenting out check lines with a shell loop, and once by
loading the definitions and evaluating candidates one at a time.
**Expected:** The function names on the way down, and the line of the failing call.
**Severity:** wart (missing tooling).
**Workaround:** put a label on each assertion (`expect` puts it in the message), and bisect.

## 6. `'` and `~` inside a symbol silently split it

```lunula
(def a' 1) a          ;; => 1  (it defined a, as (quote 1))
(defn expect~ [a b] (= a b))
```
**Happened:** The first line quietly defines `a`. The second gives
`error: fn: an arity starts with its parameter vector [:syntax]`, which says nothing about `~`.
`(let [x' 5] x')` gives `error: line 1: unexpected ) [:syntax]` with the hint "there is a ) with no ( to close".
**Expected:** Either `f'` and `x~` are symbols (Clojure allows `a'`), or the reader refuses a quote or tilde glued to
a symbol with a message that says so. Primes come naturally in SICP numerics (`f'` for the derivative, 1.3.4).
**Severity:** wart, close to a bug (silent misbehaviour).
**Workaround:** names like `expect-near` and `deriv-g`.

## 7. Scheme's dotted parameter list is silently accepted with a different meaning

```lunula
((fn [x . rest] [x rest]) 1 2 3)   ;; => [1 3]
((fn [x . rest] [x rest]) 1 2)     ;; error: fn: expected 3 arguments, got 2 [:arity]
```
**Happened:** `.` is taken as an ordinary parameter name, so the function takes three arguments. This is SICP's
exercise 2.20 (`(define (same-parity x . y) ...)`), transliterated.
**Expected:** A `:syntax` error with a hint: "rest parameters are written `[x & rest]`".
**Severity:** wart.
**Workaround:** `[x & more]`.

## 8. Built-in natives are "closed" while prelude functions can be silently replaced, and SICP's names collide with both

```lunula
(defn double [x] (+ x x))
```
`error: double is closed and cannot be redefined [:type]`. The same happens for `raise`, `tag`, `sqrt`, `entries`
and `str`. But:
```lunula
(defn reverse [xs] :mine) (reverse [1 2 3])   ;; => :mine
(defn check [x] :mine) (check 1)               ;; => :mine
```
Redefining a prelude function does not break other prelude functions, which is good: after `(defn map ...)` or
`(defn rest ...)`, `mapcat`, `for`, `drop` and `second` still work. But nothing warns you. My ch1-3 defined SICP's
`(defn sum [term a next b] ...)` and silently replaced the prelude's one-argument `sum`. I found out only by
running `(doc name)` on every name my files define.
**Happened:** SICP's `double` (ex 1.41, 1.17) and `raise` (ex 2.83, the type tower) cannot be defined at all. My own
helper `entries` hit an internal-sounding native name. Meanwhile, redefining the contract function `check` or
`reverse` produces no warning. The kind is `:type`, which is odd for a naming rule.
**Expected:** Either rule, applied consistently, plus a way to see the reserved names, and a warning when a `def`
replaces a prelude name. Ideally a program could
shadow a global for its own code, as Scheme allows (`(define (double x) ...)` is fine there).
**Severity:** wart.
**Workaround:** rename: `twice`/`double-f` for `double`, `raise-type` for `raise`, `ops-for` for `entries`,
`my-sqrt`. The test helper could not be named `check` or `test` without clobbering the prelude, so it is `expect`.

## 9. 61-bit integers: SICP's big-number examples overflow, and intermediate results overflow before answers do

```lunula
(* 1152921504606846975 2)
```
`error: integer overflow [:overflow]`, with the infix hint `use a float (1.0 * x)`. `(factorial 20)` and `(fib 90)`
overflow. `expmod` squares its intermediate, so it is exact only for `m < 2^30`.
**Expected:** Overflow is documented, so this is not a surprise. It still means SICP's exactness story (1.2.1
factorials, 1.2.6 primality of large numbers) cannot be told, and there are no rationals either (`(/ 1 3)` is a
float), which 2.1 has to build.
**Severity:** missing.
**Workaround:** keep examples small, and assert that the overflow raises. ch1-2 uses a float accumulator for 25!.

## 10. No hints for several common Scheme names; two hints point the wrong way

```lunula
(quotient 7 2)              ;; hint: nothing has that name here. def it ...
(cond (> 1 2) :a else :b)   ;; error: undefined: else ... hint: nothing has that name here
(expt 2 10)                 ;; hint: did you mean `exp`?
(random 10)                 ;; hint: there is no random; use (*rand*)
(atan 1 1)                  ;; error: atan: wrong number of arguments (2) [:arity]
(exact->inexact 1)          ;; hint: nothing has that name here ...
```
**Happened:** `car`, `cons`, `cadr`, `null?`, `define`, `display`, `newline`, `begin`, `lambda`, `delay` and `assert` all get good
hints. `quotient`, `remainder`, `modulo`, `pair?`, `caddr`, `else`, `exact->inexact`, `runtime`, `set-car!` and
`list->vector` get the generic one. `expt` suggests `exp`, which computes something else (it should be `pow`, or
better a `fast-expt` on ints). `random` suggests `(*rand*)`, but `(random n)` corresponds to `(rand-int n)`. Two-argument
`atan` is `atan2`, with no hint.
**Expected:** Hints for these: `quot`/`rem`/`mod`, `:else`, `pow`, `rand-int`, `atan2`, `double`, `*clock*`.
**Severity:** wart.
**Workaround:** the guides' tables.

## 11. `match` has no guards or type patterns, and a mistaken pattern says "undefined"

```lunula
(match 5 (n :when (number? n)) :num)    ;; error: undefined: n [:undefined]
(match '(+ x 3) (+ a b) [a b])         ;; error: undefined: a [:undefined]
```
**Happened:** Symbolic differentiation (2.3.2) is a natural fit for `match`, since `['+ a b]` works nicely. But the
`number?`/`symbol?` cases need a guard, and there is none. A list-shaped pattern, which a Schemer reaches for, is
compiled as an expression, so the error blames a pattern variable.
**Expected:** A guard form, for example `x :when pred` or `(? number? n)`. A pattern that is a list should give a
`:syntax` error saying "patterns are vectors, maps, tags or literals".
**Severity:** missing, plus a misleading error.
**Workaround:** a `cond` for the atomic cases with a `match` under `:else` (`deriv-m` in ch2-3).

## 12. Error messages that name the wrong thing

```lunula
(map inc 5)      ;; error: not a map [:type]
(first 5)        ;; error: get: not a collection [:type]
(even? 2.0)      ;; error: expected integers [:type]
(mod 7.5 2)      ;; error: expected integers [:type]
(apply max [])   ;; error: max: wrong number of arguments (0) [:arity]
(defn f [a b] a) (f 1)   ;; error: f: expected 2 arguments, got 1 [:arity]
```
**Happened:** "not a map" from `map` reads as "this is not a hash map". `first` reports itself as `get`. The integer
errors don't name the function. There are two styles of arity message, and `((fn [x] x))` says "expected 1
arguments".
**Expected:** "map: 5 is not a collection", "first: ...", "even?: expected an integer, got 2.0", and one arity
message.
**Severity:** wart.
**Workaround:** none needed, just extra reading time.

## 13. A missing `)` at the end of a `defn` reports "def belongs at top level"

```lunula
(defn f [x]
  (+ x 1)

(defn g [y] y)
(*println* (g 1)))
(defn h [] 1)
```
**Happened:** `error: def belongs at top level; let makes local names [:invalid]` at line 1, with a hint about `let`
and loops. The real problem is an unbalanced paren.
**Expected:** When a `def`/`defn` sits inside a `defn` body at the head of a line, suggest "a `)` may be missing
before this line". Relatedly, an extra `)` in a long form was reported 15 lines below its real place (ch2-4,
"unexpected )" at the form's last line). That is normal for Lisps, but the hint could name the form it started in.
**Severity:** wart.
**Workaround:** count parens.

## 14. No `letrec`, and local mutual recursion gives a misleading hint

```lunula
(defn f [n] (let [ev? (fn [n] (if (= n 0) true (od? (- n 1))))
                  od? (fn [n] (if (= n 0) false (ev? (- n 1))))] (ev? n)))
(f 4)
```
**Happened:** `error: undefined: od? [:undefined]` with `hint: did you mean `odd?`?`.
**Expected:** The documented answer (from-scheme.md: "local mutually recursive procedures are written as top-level
`defn`s") is fine, but the error should say it: "a let binding cannot see later bindings; for mutual recursion use
top-level defns".
**Severity:** missing, plus a misleading hint. SICP 1.1.8's block structure works fine for single recursion
(`sqrt-block` in ch1-1).
**Workaround:** top-level `defn`s.

## 15. A named `let` gives a bare error

```lunula
(let loop [i 0] (if (< i 3) (loop (inc i)) i))
```
**Happened:** `error: let needs a vector of pairs [:invalid]`.
**Expected:** `loop`/`recur` get a hint that shows `((fn again [i] ...) 0)`, and a named let deserves the same hint.
It is the most common Scheme loop.
**Severity:** wart.
**Workaround:** `((fn loop [i] ...) 0)`.

## 16. stdout is flushed after stderr, so output before an error appears after it

```lunula
(*println* "first")
(nth [] 0)
```
Run with `lunula x.lun 2>&1 | cat`.
**Happened:**
```
error: nth: index 0 out of range (count 0) [:range]
    2 | (nth [] 0)
first
```
**Expected:** Program output, then the error, in the order they happened. It matters when a script's progress lines
are read from a log.
**Severity:** wart.
**Workaround:** none. I did not check the order on a terminal.

## 17. Small missing pieces SICP leans on

`gcd`, `square`, `cube`, `average`, `pi` (`(* 4 (atan 1))`), `expt` on ints (`pow` always gives a float:
`(pow 2 10)` is `1024.0`), `permutations`, and `runtime` (it is `*clock*`, in ms). Each is one line to write, but
`gcd` and `square` appear on every other SICP page. `(int (pow 2 a))` is the idiom for an int power.
**Severity:** missing.
**Workaround:** wrote them per file.

## 18. Docs: maps print with commas, unlike the guides; some forms have no `doc`

```lunula
(pr-str {:a 1 :b 2})   ;; => "{:b 2, :a 1}"
(doc test)             ;; test: a macro of 1 or more forms
(doc *clock*)          ;; *clock* is not defined
```
**Happened:** from-scheme.md shows `{:name "Luna" :phases 8} ;; => {:phases 8 :name "Luna"}` without commas. Presumably
the guide checker treats commas as whitespace, but the printed form differs from the docs. `doc` on `test`, `match` and
`case` gives only the arity, and on host names like `*clock*` it says "is not defined", although the name is
usable at top level.
**Expected:** Docs that match the printer, and a one-line description of every prelude macro and host name.
**Severity:** doc.
**Workaround:** read the tour.

## 19. `case` exists but from-scheme.md doesn't say so

The Scheme guide's tables have no row for `case`. I first wrote a `cond` chain for message passing (ex 2.75) before
finding `case` in from-clojure.md. Symbols in clauses are literal, as in Scheme: `(case (quote b) a 1 b 2)` gives 2.
**Severity:** doc.

## 20. `tagged`, the function form of `#tag`, is undocumented

`(tagged 'rational [1 2])` builds `#rational [1 2]` from a tag held in a variable, which is what SICP's
`attach-tag` needs. The tour and the guides show only the reader syntax `#name value`, plus `tag` and `untag` in one
example. I found `tagged` by reading the natives table in `lunula.c`. The tag must be a symbol:
`(tagged :rect 1)` gives `error: tagged: the tag should be a symbol [:invalid]`.
**Severity:** doc.

## 21. Destructuring pads with nil while `nth` raises

```lunula
(let [[a b] [1]] [a b])   ;; => [1 nil]
(nth [1] 1)               ;; error: nth: index 1 out of range (count 1) [:range]
```
**Happened:** The tour says indexing past the end is an error "because it is almost always a bug", but a vector
pattern that is too long quietly binds nil. In SICP-style code where pairs are two-element vectors, a one-element
"pair" goes unnoticed until the nil reaches arithmetic.
**Severity:** wart (inconsistency; Clojure behaves the same).

---

## SICP ideas that don't translate

- **The global, mutable operation table (`put`/`get`, 2.4.3, 2.5).** There is no mutable global. I found three
  substitutes and used the first.
  1. *Packages are pure maps; the table is their `merge`, passed as an implicit `*ops*`.* This is the most
     Lunula-like, and better than SICP in one respect: a test can bind a different table (ch2-4 wraps every entry in a
     tracer with one `let`). But because of wart 2, every entry must take `*ops*` as an explicit first parameter, and
     `apply-generic` passes it. It is a convention you must remember, and an entry written without it fails only
     when the package is built.
  2. *A literal port over `hold`:* `put!`/`get-op` do `swap!`/`@` on a `*table*`. It works, but the whole program
     has to run inside the `hold`, and an entry kept past the hold fails with
     `no handler for this question ... [:unhandled]` (checked in ch2-4).
  3. *A global rebound step by step* with `(def op-table (assoc op-table ...))` at top level. This is closest to
     SICP, since globals are looked up when called, so entries see the final table. But only top-level code can
     extend it (install procedures can't `put`), and there is one table per program.
- **The picture language's `draw-line` side effect (2.2.4).** There is no graphics, and a painter cannot pick up
  `*draw-line*` from its caller (wart 2c). So painters return segment vectors, and drawing is a separate step
  (`->svg`, which writes `square-limit.svg`). The combinators (`beside`, `below`, `flip-vert`, `corner-split`,
  `square-limit`, `transform-painter`) carry over word for word, and returning data makes them testable.
- **Pairs and `cons` (2.1.3, 2.2.1).** There are no pairs and no shared tails. `(into [x] xs)` and `(rest xs)` both
  copy (wart 1). The cheap "list" is a vector read from its end (`peek`/`pop`/`conj`). "Closure property" diagrams of box-and-pointer structure have no counterpart. A tree is nested
  vectors, and the leaf test is `(not (vector? x))`, which works for quoted lists too. `memq` returning "the tail"
  has to build a new vector (`drop`). `list->tree` (ex 2.64) returns an index for "the remaining elements"
  instead of a shared tail.
- **Exact arithmetic (1.2, 2.1).** There are no bignums and no rationals (wart 9), and `(= 1 1.0)` is false (wart 4).
  2.1 builds rationals anyway, and that works, but SICP's asides about exactness don't hold.
- **`raise` (2.83)** cannot be the tower operation's name (wart 8).
- **Normal-order evaluation, exercise 1.5 (`(define (p) (p))`).** `(defn p [] (p))` is a tail call, so it is a jump:
  calling it loops forever in constant space instead of overflowing. Exercise 1.6 (`new-if` as a procedure) does
  show the point: it raises `:depth`.
- **`runtime`-based timing (ex 1.22)** works with `*clock*`, but the timings are tiny (0.1 ms for the three primes
  past a million), far below what SICP's discussion assumes. To see the sqrt(10) growth you need much larger
  starting points.

## Things that were nicer than in Scheme

- **Tagged data is built in.** `(tagged 'rational [1 2])`, `(tag x)` and `(untag x)` are SICP's `attach-tag`,
  `type-tag` and `contents`, and the value prints as `#rational [1 2]`. `match` dispatches on tag and shape at once:
  `(match z #rectangular [x y] ... #polar [r a] ...)` is SICP 2.4.2's "dispatch on type" in two lines per type.
  `(tag 5)` is `nil`, which makes ex 2.78 (plain numbers in the generic system) trivial: an int is the type
  `integer` and a float is `real`, the bottom of the tower.
- **Structural equality everywhere.** `equal?` is just `=`. Normalised rationals compare with `=`. Even procedural
  pairs compare by content: `(= (kons 1 2) (kons 1 2))` is `true`, as are Church numerals built the same way.
- **`*rand*` is an argument, so the Fermat test can be made deterministic** with `(let [*rand* (fn [] 0.5)] ...)`,
  and `(doc fast-prime?)` says the function uses randomness.
- **Eight queens by backtracking.** `(all-results (fn [*choose*] (place-queens 8)))` finds the same 92 boards as the
  flatmap version without building intermediate lists of boards, and `first-result` stops at the first. This is
  chapter 4's `amb`, available in chapter 2.
- **Memoization is one line and safe:** `(def cc-memo (memoize (fn ...)))` caches the recursive calls too, so
  `(cc-memo 500 5)` is instant.
- **Sequences as conventional interfaces read naturally** with `->>`, `for` with `:when` (2.2.3's nested mappings,
  ex 2.40 and 2.41 are one-liners), `mapcat` as `flatmap`, and `(apply map + seqs)` for `accumulate-n`.
- **Maps for records** (points, segments, mobiles, frames, polynomials) make selectors and constructors
  self-documenting, and destructuring in parameters (`(fn [[x y]] ...)`, `{:start p :end q}`) removes most
  `car`/`cadr` noise.
- **Errors are data.** `(raise {:error :sign :message ... :a a :b b})` and `(catch {:error :sign :a a} ...)` replace
  SICP's `(error "..." a b)` and let tests check the error and its payload.
- **Speed.** Recursive and iterative chapter 1 code is fast, and deep non-tail recursion is fine to about 100k
  frames, past which it raises `:depth` with a useful hint instead of crashing.
