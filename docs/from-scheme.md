# Lunula for Scheme programmers

You know the core of Lunula already: a small set of special forms, proper tail calls,
first-class functions, code as data, `quasiquote`, `eval`. What will look strange is
the surface, which is Clojure's, and three decisions underneath it:

1. **Values never change.** There are no pairs to `set-car!`, no `vector-set!`, no
   hash tables to mutate.
2. **Names never change.** There is no `set!`: `let` binds a name, `loop`/`recur` or a
   procedure calling itself passes new values on, and state kept as code runs is held by `hold`.
3. **`run` replaces `call/cc`.** Continuations are delimited by `run`, and
   you can resume them once, many times or never.

This guide is for a working Schemer. It says what carries over, what doesn't and why,
and where to read more in the tour (`docs/tutorial.html`, cited below as "tour §N").
Every `lunula` block here runs, and `tests/guides.sh` checks the values shown after
`;; =>`.

## The surface: Clojure syntax

| Scheme | Lunula | Notes |
|---|---|---|
| `(lambda (x y) ...)` | `(fn [x y] ...)` | Parameters go in a vector. |
| `(lambda (x . rest) ...)` | `(fn [x & rest] ...)` | `rest` is a vector. |
| `(define x 1)` | `(def x 1)` | Top level only. |
| `(define (f x) ...)` | `(defn f [x] ...)` | |
| `(let ((a 1) (b 2)) ...)` | `(let [a 1 b 2] ...)` | Always sequential, like `let*`. |
| `(begin a b)` | `(do a b)` | |
| `(let loop ((i 0)) ...)` | `((fn again [i] ...) 0)` | Named `let` is a named `fn` applied at once. |
| `(do ((i 0 (+ i 1))) ...)` | `((fn again [i] ...) 0)`, or `dotimes` | |
| `#(1 2 3)` | `[1 2 3]` | Vectors are the everyday sequence. |
| `'((a . 1) (b . 2))` | `{:a 1 :b 2}` | Maps, keyed by any value. |
| `'a` used as a label | `:a` | Keywords evaluate to themselves. |
| `#t` `#f` `'()` | `true` `false` `nil` | |
| `` `(a ,x ,@xs) `` | `` `(a ~x ~@xs) `` | `,` is **whitespace** in Lunula. |
| `#\a` | `"a"` | No character type; one-letter strings. |

```lunula
(defn hyp [a b] (sqrt (+ (* a a) (* b b))))
(hyp 3 4)                         ;; => 5.0
((fn [x & more] [x more]) 1 2 3)  ;; => [1 [2 3]]
(let [a 1 b (+ a 1)] [a b])       ;; => [1 2]
{:name "Luna" :phases 8}          ;; => {:phases 8 :name "Luna"}
#{:a :b}                          ;; => #{:b :a}
```

Collections are functions of their keys, and keywords are functions of maps:

```lunula
(def moon {:name "Luna" :radius 1737})
[(moon :name) (:radius moon) ([10 20 30] 1) (#{:a} :a)] ;; => ["Luna" 1737 20 :a]
```

The comma deserves a warning of its own. A Scheme quasiquote pasted in does not fail;
it quietly does something else:

```lunula
(let [x 5] `(a ,x))   ;; => (a x)
(let [x 5] `(a ~x))   ;; => (a 5)
```

Only `nil` and `false` are false. The empty list, `0` and `""` are true, and there is
no `'()` terminator to test for: ask `empty?`.

```lunula
[(if [] :t :f) (if 0 :t :f) (if nil :t :f) (empty? []) (nil? '())] ;; => [:t :t :f true false]
```

`cond` takes flat pairs, with `:else` (any true value) at the end, as in Clojure:

```lunula
(defn sign [n] (cond (< n 0) :neg (= n 0) :zero :else :pos))
(map sign [-2 0 7]) ;; => [:neg :zero :pos]
```

## No pairs: vectors, and lists are code

There is no `cons` cell. The one sequence type is the vector, and a quoted list is a
vector with a flag that makes it print with parentheses and evaluate as a call. That is
all a list is for: code.

```lunula
(type '(1 2))          ;; => :list
(vector? '(1 2))       ;; => true
(= '(1 2) [1 2])       ;; => true
(conj '(1 2) 3)        ;; => (1 2 3)
(first '(1 2 3))       ;; => 1
(rest '(1 2 3))        ;; => (2 3)
```

Note that `conj` adds at the **end**, of a list as of a vector; there is no cheap
"front". To put something in front, build a new vector: `(into [x] xs)`, or `concat`.
`cons`, `car` and `cdr` do not exist (the error for `cons` says what to use).

| Scheme | Lunula |
|---|---|
| `(car xs)` `(cdr xs)` `(cadr xs)` | `(first xs)` `(rest xs)` `(second xs)` |
| `(cons x xs)` | `(into [x] xs)` |
| `(append a b)` | `(concat a b)` |
| `(list-ref xs i)` / `(vector-ref v i)` | `(nth xs i)` or `(v i)` |
| `(length xs)` / `(string-length s)` | `(count xs)` |
| `(null? xs)` | `(empty? xs)` |
| `(list->vector xs)` | `(vec xs)` |
| `(assq k alist)` / `(cdr (assq ...))` | `(get m k)` or `(m k)` |
| `(memv x xs)` | `(some #{x} xs)` |
| `(for-each f xs)` | `(doseq [x xs] (f x))` |
| `(map f xs ys)` | the same; it stops at the shortest |
| `(apply f 1 xs)` | `(apply f 1 xs)` |
| `(reverse xs)` | `(reverse xs)` |
| `(vector-set! v i x)` | `(assoc v i x)`, in place when nothing else holds `v` (below) |

<!-- check
(into [0] [1 2])                                ;; => [0 1 2]
(concat [1] '(2) [3])                           ;; => [1 2 3]
(second [1 2 3])                                ;; => 2
(nth '(a b c) 1)                                ;; => b
[(count [1 2]) (count "abc")]                   ;; => [2 3]
[(empty? []) (empty? "")]                       ;; => [true true]
(vec '(1 2))                                    ;; => [1 2]
(get {:a 1} :a)                                 ;; => 1
(some #{3} [1 3 5])                             ;; => 3
(with-out-str (doseq [x [1 2]] (*print* x)))  ;; => "12"
(let [ys [10 20]] (map-indexed (fn [i x] (+ x (ys i))) [1 2])) ;; => [11 22]
(apply + 1 [2 3])                               ;; => 6
(reverse '(1 2 3))                              ;; => [3 2 1]
(assoc [1 2 3] 1 9)                             ;; => [1 9 3]
(cons 1 [2])                                    ;; raises :undefined
-->

Values cannot form cycles, which is what lets reference counting replace a tracing
collector (and lets the runtime update in place, below). There is no circular list to
build and no `eq?` question to ask.

## No assignment: `let`, `loop`/`recur`, `hold`

There is no `set!`. A name keeps the value it was bound to; for a new value, bind a
new name with `let`, or pass it on with `recur` or to a procedure calling itself:

```lunula
(let [x 1] (set! x 2))                 ;; raises :syntax
(let [v [1 2 3]
      w (assoc v 0 99)]
  [w v])               ;; => [[99 2 3] [1 2 3]]

(assoc-in {:a {:b [1 2]}} [:a :b 1] 20) ;; => {:a {:b [1 20]}}
```

This is cheap. Values are reference counted, and an update to a value that nothing
else holds happens in place, so a loop that `conj`s onto its accumulator does no
copying. When the value is shared, as `v` is above, the first update copies once.
`spec/holds.md` lists exactly when an update is in place; tour §3 shows the `%copies`
counter.

```lunula
(let [c (%copies)
      v ((fn again [v i] (if (< i 100000) (again (conj v i) (inc i)) v)) [] 0)]
  [(count v) (- (%copies) c)])        ;; => [100000 0]
```

Since names never change, a closure is ordinary lexical closure: a `fn` sees the values
its names had when it was made. The Scheme counter idiom, a closure over a mutable
variable, becomes `hold`, a piece like `escape`: in its function, `@*st*` is the state and
`(swap! *st* f)` replaces it. A name in earmuffs is passed for you to the procedures that
use it:

```lunula
(defn next-id [] (swap! *ids* inc))
(hold 0 (fn [*ids*] [(next-id) (next-id) (next-id)]))   ;; => [1 2 3]
```

The state lasts as long as the function runs. `doseq` and `dotimes` remain, for
side effects.

Globals are made with `def`, at top level only; a second `def` of the same name
replaces it. Inside functions, there is no internal `define`; use `let`.

```lunula
(def total 0)
(def total (inc total))
total                          ;; => 1
(defn setup [] (def x 1))      ;; raises :invalid
```

## Tail calls, and named `let`

Calls in tail position run in constant space, including mutual recursion between
globals. A global can be named before it is defined, so no forward declaration is
needed:

```lunula
(defn ev? [n] (if (= n 0) true (od? (- n 1))))
(defn od? [n] (if (= n 0) false (ev? (- n 1))))
(ev? 1000001)                            ;; => false
```

Non-tail recursion is fine to a depth of about a hundred thousand frames; past that it
raises `:depth` rather than crashing.

As in Scheme, a procedure calling itself is a way to repeat; Clojure's `loop`/`recur` is
the other (`recur` rebinds the `loop`'s names and jumps; it must be in tail position). A named `let` is a named `fn` applied at once to the
starting values. A call to its own name in tail position compiles to a jump, and when the
name is used only that way, no closure is made: the whole form is a plain jump. The
arguments are evaluated outside the `fn`, as in a named `let`. Inside a `defn`, the name
is the global, so `(def f (memoize f))` caches the recursive calls too; a tail call to it
uses no stack.

```lunula
;; Scheme: (let loop ((i 0) (acc '())) (if (< i 5) (loop (+ i 1) (cons (* i i) acc)) acc))
((fn again [i acc]
   (if (< i 5) (again (+ i 1) (conj acc (* i i))) acc))
 0 [])                                                   ;; => [0 1 4 9 16]

((fn again [i hits]
   (if (< i 10)
     (again (+ i 1) (if (odd? i) (+ hits 1) hits))
     hits))
 0 0)                                                    ;; => 5
```

The same named `fn` serves for a local recursive procedure that is not a loop. There is
no `letrec`; local mutually recursive procedures are written as top-level `defn`s.

```lunula
((fn fact [n] (if (< n 2) 1 (* n (fact (- n 1))))) 15)    ;; => 1307674368000
```

## `call/cc` becomes `run`

There is no `call/cc`, no `dynamic-wind` and no undelimited continuation. Instead,
`(run f)` calls `(f q)`, where `q` is f's way to ask a question. When f asks, the run
stops there and gives the rest of f, up to the `run`, as a function `k`: a delimited
continuation. `run` returns `r`, and `(r done ask)` is `(done v)` if f finished with
`v`, or `(ask k args...)` if f asked `(q args...)`. Calling `(k answer)` carries on and
gives the next `r`. `k` may be called once, several times or not at all.

`answer` answers every question with a function, and the program continues:

```lunula
(answer (run (fn [ask] (str "Hello, " (ask "name?") "!")))
        (fn [q] "Ada"))                            ;; => "Hello, Ada!"
```

Escape, the most common use of `call/cc`: an `ask` that never calls `k`.

```lunula
(defn find-first [pred xs]
  ((run (fn [found] (doseq [x xs] (when (pred x) (found x))) nil))
   identity (fn [k x] x)))
(find-first even? [1 3 4 5 6])                     ;; => 4
```

Generators and coroutines: call `k` once, now or later. `yields` collects; `generate` gives a sequence that runs the producer only as far as it is read (SICP's streams are `(lazy-cons x more)`, read with `take`, `first` and `rest`); stepping a run
by hand gives a pull-style iterator, and the `k` it gives is a value you may resume
again. A name in earmuffs, like `*yield*`, is passed for you to the
functions that use it:

```lunula
(defn numbers [] (*yield* 1) (*yield* 2) (*yield* 3))
(yields (fn [*yield*] (numbers)))                  ;; => [1 2 3]

(defn step [r] (r (fn [v] [:done v]) (fn [k x] [:yield x k])))
(let [[_ a k] (step (run (fn [*yield*] (numbers))))
      [_ b _] (step (k nil))]
  [a b])                                           ;; => [1 2]
```

Backtracking (`amb`): call `k` once per choice. `all-results` does that, and gives every
value; `first-result` stops at the first; `(*choose* [])` gives up on a branch. Escape
continuations are `escape` with `*return*`.

```lunula
(all-results (fn [*choose*]
  (let [a (*choose* [1 2 3]) b (*choose* [3 4 5])]
    (if (= (+ a b) 6) [a b] (*choose* [])))))        ;; => [[1 5] [2 4] [3 3]]
```

Things a Schemer should know:

- A question goes to the run that gave its `q`, however deep the call; a run inside
  does not intercept it.
- State kept for a search (a memo table, say) belongs in a `hold` around the
  search.
- There is no `dynamic-wind`: a program holds nothing that needs cleaning up. To do
  something after a body however it ends, catch the error, do it, and raise again.
- Paused programs are values: they compare by content, and `freeze` turns one into
  bytes you can resume later (tour §13, §15).

## Errors: `raise` and `try`

`raise` takes any value. `try` catches by pattern, as `match` does. Built-in errors are maps with an `:error` kind and a `:message`, so you
usually catch on the kind:

```lunula
(try (raise {:error :parse :line 3}) (catch {:error :parse :line n} [:bad-line n]))  ;; => [:bad-line 3]
(try (nth [1 2] 5) (catch e (e :error)))                                         ;; => :range
(try (raise 'oops) (catch e [:caught e]))                                        ;; => [:caught oops]
```

There is no `error` procedure, no `with-exception-handler` and no condition system. A
`catch` cannot resume: an error ends the code that raised it. A run also hands its
caller an error that ends f: `(r done ask failed)` is `(failed e)` then.

## Macros: `defmacro`, and hygienic

Macros are `defmacro` functions from code to code: the arguments arrive as lists, vectors
and symbols, and the result is built with quasiquote (`` ` ``, `~`, `~@`) or with `list`
and `quote`. There is no `syntax-rules` or `syntax-case`, and no syntax objects. Hygiene
holds all the same, in both directions. A name a macro writes is the macro's own: a local
it binds is not seen by the caller's code, and a caller's local is not seen by it.

```lunula
(defmacro my-or [a b] `(let [t ~a] (if t t ~b)))
(let [t 5] (my-or nil t))                          ;; => 5

(defmacro my-or2 [a b] (list 'let ['t a] (list 'if 't 't b)))
(let [t 5] (my-or2 nil t))                         ;; => 5

(defmacro swap-let [[a b] & body] `(let [tmp ~a ~a ~b ~b tmp] ~@body))
(let [x 1 y 2 tmp 0] (swap-let [x y] [x y tmp]))   ;; => [2 1 0]
```

A name a macro writes and does not bind means the global of that name (or the special
form, or the macro), whatever the code around the call has bound:

```lunula
(defmacro pair [x] `(list ~x ~x))
(let [list 5] (pair 1))                            ;; => (1 1)
(let [conj 1 get 2 raise 3] (for [[a b] [[1 2]]] (+ a b)))   ;; => [3]
```

`quote`, `if`, `let`, `fn`, `def` and `defmacro` cannot be names of locals. To bind a
name for the caller's code on purpose, write it with `capture`. Names in earmuffs need
nothing: they are passed by name, so a macro that binds `*x*` binds it for its body.

```lunula
(defmacro aif [c a b] `(let [~(capture 'it) ~c] (if ~(capture 'it) ~a ~b)))
(aif (+ 2 3) (* it 2) 0)                           ;; => 10

(defmacro aif2 [c a b] `(let [it ~c] (if it ~a ~b)))
(aif2 (+ 2 3) (* it 2) 0)                          ;; raises :undefined
```

`defmacro` belongs at top level, so a macro's free names can only be globals. A macro
that writes `(def name ...)` defines the global `name`. A macro must be defined in an
earlier top-level form than its first use. `macroexpand-1` and `macroexpand` show an
expansion:

```lunula
(macroexpand-1 '(when ok (go)))                    ;; => (if ok (do (go)))
```

## Numbers

| | Scheme | Lunula |
|---|---|---|
| Integers | exact, unbounded | exact, unbounded (61-bit immediates, big past that, both `:int`); bit operations on any size, as if in two's complement |
| Rationals | `(/ 1 3)` is exact `1/3` | a library: `std/ratio`'s `(q/ratio 1 3)` is `#ratio [1 3]`, which `+`, `<`... take; `/` of numbers gives a float |
| Floats | inexact reals | 64-bit doubles |
| `(= 1 1.0)` | `#t` | `false`: an int and a float are different values |
| `(quotient a b)` `(remainder a b)` `(modulo a b)` | | `(quot a b)` `(rem a b)` `(mod a b)` |
| `exact->inexact` / `exact` | | `(double x)` / `(int x)` (truncates), `round`, `floor` |
| `(expt 2 10)` | `1024` | `(pow 2 10)` is `1024`; a negative or float power gives a float |

```lunula
(/ 6 2)                          ;; => 3.0
(quot 7 2)                       ;; => 3
[(quot -7 2) (rem -7 2) (mod -7 2)]  ;; => [-3 -1 1]
(= 1 1.0)                        ;; => false
(< 1 1.5)                        ;; => true
(* 1152921504606846975 2)        ;; => 2305843009213693950
(* 1152921504606846975.0 2)      ;; => 2305843009213693952.0
[(floor 2.7) (round 2.5) (int -2.7)] ;; => [2 3 -2]
(/ 1 0)                          ;; => ##Inf
(quot 1 0)                       ;; raises :divide
```

## Equality

There is one equality, `=`, and it compares by content: numbers, strings, vectors,
maps, sets and even functions and paused continuations. There is no `eq?` or `eqv?`,
because with immutable values an address tells you nothing. Two functions are equal
when they are the same code with equal captured values (tour §14).

```lunula
[(= [1 {:a "x"}] [1 {:a "x"}]) (= (fn [x] (+ x 1)) (fn [y] (+ y 1)))]  ;; => [true true]
```

## Strings and symbols

Strings are immutable; `count`, `nth` and `subs` work in characters (UTF-8; `(str/bytes s)`
gives the bytes). There is no character type: `(nth s i)` gives a one-character string. `str` concatenates
anything, `format` is `printf`-style, and the `str/` functions cover the rest
(`str/split`, `str/join`, `str/trim`, `str/upper-case`, `str/index-of`, `str/replace`, …).
For parsing, use PEGs instead of regular expressions (tour §8).

| Scheme | Lunula |
|---|---|
| `(string-append a b)` | `(str a b)` |
| `(substring s 1 3)` | `(subs s 1 3)` |
| `(string-ref s 0)` | `(nth s 0)`, a string |
| `(number->string 42)` / `(string->number "42")` | `(str 42)` / `(parse-long "42")`, `(parse-double "2.5")` |
| `(symbol->string 'a)` / `(string->symbol "a")` | `(name 'a)` / `(symbol "a")` |
| `(char->integer #\a)` / `(integer->char 97)` | `(ord "a")` / `(char 97)` |
| `(display x)` `(newline)` / `(write x)` | `(*print* x)` `(*println*)` / `(*print* (pr-str x))`, `(prn x)`: `*print*` and `*println*` are given by the host, the outermost answer to the names a program uses |

<!-- check
(str "a" "b" 1)                           ;; => "ab1"
(subs "hello" 1 3)                        ;; => "el"
(nth "abc" 0)                             ;; => "a"
[(str 42) (parse-long "42") (parse-double "2.5")] ;; => ["42" 42 2.5]
[(name 'a) (symbol "a")]                  ;; => ["a" a]
[(ord "a") (char 97)]                     ;; => [97 "a"]
(with-out-str (*print* "x" 1) (*println*) (*print* (pr-str "x")) (prn 1)) ;; => "x 1\n\"x\"1\n"
(count "λ")                               ;; => 1
(format "%s has %d moons" "Mars" 2)       ;; => "Mars has 2 moons"
(str/split "a,b,c" ",")                   ;; => ["a" "b" "c"]
-->

## Modules: `import`

There is no `define-library` or R6RS `library`. `(import "file.lun" :as m)` runs a file
once and gives its top-level names the prefix `m/`. Paths are relative to the importing
file. `:sha256` pins the exact content (`lunula hash file.lun` prints the hash),
and there is no registry or version solving (tour §17). The standard library ships
inside the binary and imports the same way: `(import "std/json" :as json)`.

```lunula
(*spit* "stack.lun" "(defn push [s x] (conj s x)) (defn top [s] (last s))")
(import "stack.lun" :as st)
(st/top (st/push [1] 2))                   ;; => 2
```


## The rest of the language

- **Tagged data and `match`**: `#point {:x 1}` attaches a tag; `match` destructures by
  shape and tag. It replaces `define-record-type` (tour §7).
- **PEGs**: `peg-match` with Janet's grammar vocabulary, for parsing (tour §8).
- **`freeze`/`thaw`**: any value to bytes and back, including closures and paused
  continuations (tour §15).
- **Native code**: `lunula build prog.lun out` compiles a program to an executable through
  C; `native` compiles one function in process; `defc` binds C functions (tour §18).

```lunula
(defn area [s]
  (match s
    #circle r         (* 3 r r)
    #rect {:w w :h h} (* w h)))
(map area [#circle 2 #rect {:w 2 :h 5}])           ;; => [12 10]
```

## Tools

| | |
|---|---|
| `lunula` / `lunula file.lun` / `lunula -e '(+ 1 2)'` | REPL, run a file, run a string |
| `(doc name)`, `macroexpand-1`, `macroexpand` | Look things up |
| `(test expr expected)` and `lunula test file.lun [--accept]` | Snapshot tests whose expected values the tool fills in |
| `lunula test [dir]` | Run `*_test.lun`, `*-test.lun` and `test_*.lun` files |
| `lunula check file.lun` | Undefined names and calls with a wrong number of arguments, found without running |
| `lunula nrepl` | An nREPL server for Conjure, CIDER or Calva |

Error messages name the error kind in brackets and give a hint for names from other
Lisps: `lambda`, `begin`, `progn`, `setq` and `defun` all point at the Lunula name.

## Speed

From `bench/compare/README.md` (the Lunula rows measured 2026-12-06, the others 2026-12-03, on one machine;
whole-process wall time in ms, startup included, best of several runs):

| ms | startup | fib 35 | loop | trees | map | sieve |
|---|---|---|---|---|---|---|
| lunula | 1.7 | 233 | 216 | 178 | 156 | 318 |
| lunula build | 1.7 | 41 | 102 | 111 | 96 | 137 |
| Chez Scheme | 58 | 130 | 218 | 94 | 120 | 249 |
| Racket CS | 94 | 154 | 253 | 141 | 466 | 336 |
| Guile | 8.8 | 269 | 404 | 191 | 336 | 274 |

Chez beats the interpreter by 1.3× to 1.9× on every program but `loop`, where the two tie; the
compiled code beats Chez on all but `trees`. The interpreter is faster than
Guile except on `sieve`, where it is 1.2× slower. Lunula starts fastest, which matters for
scripts.

## Where to go next

- Tour §3–4 (names and functions), §9–10 (implicit names, runs), §11 (state), §13
  (paused programs), §19 (the eight special forms, and why `let` is among them).
- `spec/holds.md`: when an update is in place.
- `PLAN.md`: the design decisions, newest revision first.
- `docs/std.md`: the standard library built into the binary (json, fs, process, cli, http, csv, time and more), each imported as `(import "std/NAME" :as x)`.
