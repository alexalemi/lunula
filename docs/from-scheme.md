# Lunula for Scheme programmers

You know the core of Lunula already: a small set of special forms, proper tail calls,
first-class functions, code as data, `quasiquote`, `eval`. What will look strange is
the surface, which is Clojure's, and three decisions underneath it:

1. **Values never change.** There are no pairs to `set-car!`, no `vector-set!`, no
   hash tables to mutate. Variables change; values don't.
2. **A `fn` copies the variables it names.** A closure is code plus the values it
   captured, so a closure can never change a variable outside itself.
3. **Effect handlers replace `call/cc`.** Continuations are delimited by `handle`, and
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
| `(map f xs ys)` | `(map-indexed (fn [i x] (f x (ys i))) xs)`: `map` takes one collection |
| `(apply f 1 xs)` | `(apply f 1 xs)` |
| `(reverse xs)` | `(reverse xs)` |
| `(vector-set! v i x)` | `(set! (v i) x)` on a local (below) |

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
(with-out-str (doseq [x [1 2]] (print x)))      ;; => "12"
(let [ys [10 20]] (map-indexed (fn [i x] (+ x (ys i))) [1 2])) ;; => [11 22]
(apply + 1 [2 3])                               ;; => 6
(reverse '(1 2 3))                              ;; => [3 2 1]
(let [v [1 2 3]] (set! (v 1) 9) v)              ;; => [1 9 3]
(cons 1 [2])                                    ;; raises :undefined
-->

Values cannot form cycles, which is what lets reference counting replace a tracing
collector (and lets the runtime update in place, below). There is no circular list to
build and no `eq?` question to ask.

## Variables change; values don't

Every local is a variable, and `set!` changes it. A place inside a variable can be
assigned too: `(set! (v 1) x)` means "make `v` hold a vector like this one but with `x`
at index 1". The old value is untouched, so another name holding it sees no change:

```lunula
(let [v [1 2 3]
      before v]
  (set! (v 0) 99)
  [v before])          ;; => [[99 2 3] [1 2 3]]

(let [m {:a {:b [1 2]}}]
  (set! (((m :a) :b) 1) 20)
  m)                   ;; => {:a {:b [1 20]}}
```

This is cheap. Values are reference counted, and an update to a value that nothing
else holds happens in place, so a loop that `set!`s a vector does no copying. When the
value is shared, as with `before` above, the first update copies once. `spec/holds.md`
lists exactly when an update is in place; tour §3 shows the `%copies` counter.

```lunula
(let [v [] c (%copies)]
  (dotimes [i 100000] (set! v (conj v i)))
  [(count v) (- (%copies) c)])        ;; => [100000 0]
```

Globals are different. `def` works only at top level, and only top-level code may
`set!` a global. Inside functions, there is no internal `define`; use `let`.

```lunula
(def total 0)
(defn bump [] (set! total 1))  ;; raises :invalid
(defn setup [] (def x 1))      ;; raises :invalid
```

## The variable rule: a `fn` copies what it names

This is the one rule that will bite a Schemer. When a `fn` is made, it copies the
values of the outer variables it mentions. Assigning one inside the function changes
only the copy for that call; the next call starts again from the captured value.

```lunula
(defn make-counter []
  (let [n 0]
    (fn [] (set! n (+ n 1)) n)))
(let [c (make-counter)] [(c) (c) (c)])   ;; => [1 1 1]

(let [n 0]
  (map (fn [x] (set! n (+ n x))) [1 2 3])
  n)                                     ;; => 0
```

The Scheme counter idiom, a closure over a mutable variable, is exactly what this
rules out. In exchange, a function's result depends only on its arguments and captured
values: functions can be compared, cached, frozen to bytes and resumed in another
process (tour §4, §14, §15). When you want state that outlives a call, say so with a
`ref`, whose value lives in one immutable "world" (tour §11):

```lunula
(defn make-counter []
  (let [n (ref 0)]
    (fn [] (swap! n inc))))
(let [c (make-counter)] [(c) (c) (c)])   ;; => [1 2 3]
```

To let a function update a caller's variable, mark the parameter and the argument with
`&`. Both ends must say it, so every place a variable can change is visible at the call:

```lunula
(defn push! [&stack x] (set! stack (conj stack x)) (count stack))
(let [s [1 2]] [(push! &s 3) s])         ;; => [3 [1 2 3]]
```

`let`, `loop`, `while`, `doseq`, `dotimes` and the bodies of `handle` are not
functions, so they share the enclosing variables:

```lunula
(let [n 0]
  (doseq [x [1 2 3]] (set! n (+ n x)))
  n)                                     ;; => 6
```

## Tail calls, and why `loop`/`recur` still exist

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

So why `loop` and `recur`, which Scheme does without? Because of the variable rule. A
named `let` in Scheme is a local procedure calling itself; in Lunula a procedure copies
the variables it names, so a loop written that way could not assign the variables
around it. A `loop` body shares them, like a `let` body. `recur` jumps back to the
nearest `loop` and must be in tail position; it does not target a `fn`.

```lunula
;; Scheme: (let loop ((i 0) (acc '())) (if (< i 5) (loop (+ i 1) (cons (* i i) acc)) acc))
(loop [i 0 acc []]
  (if (< i 5) (recur (+ i 1) (conj acc (* i i))) acc))   ;; => [0 1 4 9 16]

(let [hits 0]
  (loop [i 0]
    (when (< i 10)
      (when (odd? i) (set! hits (+ hits 1)))
      (recur (+ i 1))))
  hits)                                                    ;; => 5
```

For a local recursive procedure, give the `fn` a name. There is no `letrec`; local
mutually recursive procedures are written as top-level `defn`s.

```lunula
((fn fact [n] (if (< n 2) 1 (* n (fact (- n 1))))) 15)    ;; => 1307674368000
```

## `call/cc` becomes effect handlers

There is no `call/cc`, no `dynamic-wind` and no undelimited continuation. Instead,
`defop` declares an operation and `handle` installs a handler for it. Performing the
operation pauses the program and passes the question to the nearest handler. A clause
that names `k` gets the rest of the computation up to the `handle`, a delimited
continuation, as a function. It may call `k` once, several times or not at all
(tour §9, §10).

A clause without `k` just answers, and the program continues:

```lunula
(defop ask [question])
(handle (str "Hello, " (ask "name?") "!")
  (ask [q] "Ada"))                                 ;; => "Hello, Ada!"
```

Escape, the most common use of `call/cc`: a clause that never calls `k`.

```lunula
(defop found [x])
(defn find-first [pred xs]
  (handle (do (doseq [x xs] (when (pred x) (found x))) nil)
    (found [x] k x)))
(find-first even? [1 3 4 5 6])                     ;; => 4
```

Generators and coroutines: call `k` once, now or later. A handler can return `k` itself,
which is how you get a pull-style iterator:

```lunula
(defop yield [x])
(defn numbers [] (yield 1) (yield 2) (yield 3))
(let [out []]
  (handle (numbers) (yield [x] (set! out (conj out (* 10 x)))))
  out)                                             ;; => [10 20 30]

(defn start [f] (handle (do (f) nil) (yield [x] k [x k])))
(let [[a k1] (start numbers) [b k2] (k1 nil)] [a b]) ;; => [1 2]
```

Backtracking (`amb`): call `k` once per choice. Each call runs the rest of the body
again from the choice point, with its own copy of the local variables there.

```lunula
(defop choose [xs])
(handle (let [a (choose [1 2 3]) b (choose [3 4 5])]
          (if (= (+ a b) 6) [[a b]] []))
  (choose [xs] k (mapcat k xs)))                   ;; => [[1 5] [2 4] [3 3]]
```

Things a Schemer should know:

- The continuation includes its handler ("deep" handlers), so an operation performed
  again after a resume is handled by the same clause.
- A `handle` body whose clause resumes `k` cannot assign variables outside the
  `handle`, since the body may run more than once. Bind them inside, or return them.
- `(finally ...)` is the `dynamic-wind` exit thunk. It runs however the body ends; when
  `k` is resumed twice, it runs twice.
- Paused programs are values: they compare by content, and `freeze` turns one into
  bytes you can resume later (tour §10, §15).

```lunula
(defop ask2 [])
(let [n 0] (handle (set! n (ask2)) (ask2 [] k (k 1))) n)   ;; raises :type
```

## Errors: `raise` and `try`

`raise` takes any value. `try` catches by pattern, as `match` does, and has an optional
`finally`. Built-in errors are maps with an `:error` kind and a `:message`, so you
usually catch on the kind:

```lunula
(try (raise {:error :parse :line 3}) (catch {:error :parse :line n} [:bad-line n]))  ;; => [:bad-line 3]
(try (nth [1 2] 5) (catch e (e :error)))                                         ;; => :range
(try (raise 'oops) (catch e [:caught e]))                                        ;; => [:caught oops]
```

There is no `error` procedure, no `with-exception-handler` and no condition system. A
`raise` clause in a `handle` catches, but it cannot resume: an error ends the code that
raised it. `try` is a macro over `handle`; `(macroexpand-1 '(try a (catch e b)))` shows
the expansion.

## Macros: `defmacro`, not `syntax-rules`

Macros are `defmacro` functions from code to code, written with quasiquote (`` ` ``,
`~`, `~@`). There is no `syntax-rules`, `syntax-case` or hygiene. A symbol ending in
`#` inside a template becomes a fresh name, which avoids the usual capture of the
caller's variables:

```lunula
(defmacro my-or [a b] `(let [t# ~a] (if t# t# ~b)))
(let [t 5] (my-or nil t))                          ;; => 5

(defmacro swap-vars! [a b] `(let [tmp# ~a] (set! ~a ~b) (set! ~b tmp#)))
(let [x 1 y 2] (swap-vars! x y) [x y])             ;; => [2 1]
```

The other direction of hygiene is not handled: a template's free symbols (`let`, `if`,
a helper's name) are looked up where the macro is used. A local named like a global
helper the macro calls will capture it. Name helpers distinctively, and check
expansions with `macroexpand-1` and `macroexpand`. A macro must be defined in an earlier
top-level form than its first use.

```lunula
(macroexpand-1 '(when ok (go)))                    ;; => (if ok (do (go)))
```

## Numbers

| | Scheme | Lunula |
|---|---|---|
| Integers | exact, unbounded | 61-bit, from −2⁶⁰ to 2⁶⁰−1; overflow raises `:overflow` |
| Rationals | `(/ 1 3)` is exact `1/3` | none: `/` always gives a float |
| Floats | inexact reals | 64-bit doubles |
| `(= 1 1.0)` | `#t` | `false`: an int and a float are different values |
| `(quotient a b)` `(remainder a b)` `(modulo a b)` | | `(quot a b)` `(rem a b)` `(mod a b)` |
| `exact->inexact` / `exact` | | `(double x)` / `(int x)` (truncates), `round`, `floor` |
| `(expt 2 10)` | `1024` | `(pow 2 10)` is `1024.0` |

```lunula
(/ 6 2)                          ;; => 3.0
(quot 7 2)                       ;; => 3
[(quot -7 2) (rem -7 2) (mod -7 2)]  ;; => [-3 -1 1]
(= 1 1.0)                        ;; => false
(< 1 1.5)                        ;; => true
(* 1152921504606846975 2)        ;; raises :overflow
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

Strings are immutable byte strings; `count` and `subs` work in bytes, not characters.
There is no character type: `(nth s i)` gives a one-byte string. `str` concatenates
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
| `(display x)` `(newline)` / `(write x)` | `(print x)` `(println)` / `(pr x)`, `(prn x)` |

<!-- check
(str "a" "b" 1)                           ;; => "ab1"
(subs "hello" 1 3)                        ;; => "el"
(nth "abc" 0)                             ;; => "a"
[(str 42) (parse-long "42") (parse-double "2.5")] ;; => ["42" 42 2.5]
[(name 'a) (symbol "a")]                  ;; => ["a" a]
[(ord "a") (char 97)]                     ;; => [97 "a"]
(with-out-str (print "x" 1) (println) (pr "x") (prn 1)) ;; => "x 1\n\"x\"1\n"
(count "λ")                               ;; => 2
(format "%s has %d moons" "Mars" 2)       ;; => "Mars has 2 moons"
(str/split "a,b,c" ",")                   ;; => ["a" "b" "c"]
-->

## Modules: `import`

There is no `define-library` or R6RS `library`. `(import "file.lun" :as m)` runs a file
once and gives its top-level names the prefix `m/`. Paths are relative to the importing
file. `:sha256` pins the exact content (`lunula --sha256 file.lun` prints the hash),
and there is no registry or version solving (tour §17). The standard library ships
inside the binary and imports the same way: `(import "std/json" :as json)`.

```lunula
(spit "stack.lun" "(defn push [s x] (conj s x)) (defn top [s] (last s))")
(import "stack.lun" :as st)
(st/top (st/push [1] 2))                   ;; => 2
```


## The rest of the language

- **Tagged data and `match`**: `#point {:x 1}` attaches a tag; `match` destructures by
  shape and tag. It replaces `define-record-type` (tour §7).
- **PEGs**: `peg-match` with Janet's grammar vocabulary, for parsing (tour §8).
- **`freeze`/`thaw`**: any value to bytes and back, including closures and paused
  continuations (tour §15).
- **Native code**: `lunula -c prog.lun out` compiles a program to an executable through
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
| `(test expr expected)` and `lunula --judge file.lun [--accept]` | Snapshot tests whose expected values the tool fills in |
| `lunula --test [dir]` | Run `*_test.lun`, `*-test.lun` and `test_*.lun` files |
| `lunula --nrepl` | An nREPL server for Conjure, CIDER or Calva |

Error messages name the error kind in brackets and give a hint for names from other
Lisps: `lambda`, `begin`, `progn`, `setq` and `defun` all point at the Lunula name.

## Speed

From `bench/compare/README.md` (measured 2026-12-02; whole-process wall time in ms,
startup included, best of several runs):

| ms | startup | fib 35 | loop | trees | map | sieve |
|---|---|---|---|---|---|---|
| lunula | 3.4 | 239 | 552 | 271 | 278 | 799 |
| lunula -c | 3.9 | 159 | 119 | 148 | 184 | 418 |
| Chez Scheme | 58 | 130 | 218 | 94 | 120 | 249 |
| Racket CS | 94 | 154 | 253 | 141 | 466 | 336 |
| Guile | 8.8 | 269 | 404 | 191 | 336 | 274 |

Chez beats the interpreter on every program, by 1.8× to 3.2×, and beats the compiled
code on all but `loop`. The interpreter is close to Guile except on `sieve`, where it is
three times slower. Lunula starts fastest, which matters for scripts.

## Where to go next

- Tour §3–4 (variables and the function rule), §9–10 (effects, paused programs), §11
  (refs and the world), §19 (the twelve special forms, and why `let` and `loop` are
  among them).
- `spec/holds.md`: when an update is in place.
- `PLAN.md`: the design decisions, newest revision first.
- `docs/std.md`: the standard library built into the binary (json, fs, process, cli, http,
  test, csv, time and more), each imported as `(import "std/NAME" :as x)`.
