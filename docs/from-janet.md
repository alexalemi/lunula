# Lunula for Janet programmers

Lunula and Janet are close relatives. Both are a small C core that embeds in a host,
starts in a few milliseconds, parses with PEGs instead of regular expressions, and
compiles to a single native executable. Lunula's PEG vocabulary is Janet's, and its
embedding design follows Janet's single-file model. The differences come from one
decision Janet does not make: **nothing mutable can be held.** There are no tables,
arrays or buffers. In their place:

- Maps, vectors and sets are immutable, and an update to one that nothing else holds
  happens **in place**, so they serve where you would reach for `@{}` and `@[]`.
- **A `fn` copies the variables it names.** A closure never sees later changes to an
  outer variable and never changes one; Janet's `var` captured by a closure has no
  equivalent. Shared state lives in refs.
- **Effect handlers** replace fibers: one mechanism for errors, generators, early exit
  and backtracking, with continuations that can be resumed more than once.

This guide is for someone fluent in Janet. "Tour §N" refers to a chapter of
`docs/tutorial.html`. Every `lunula` block here runs, and `tests/guides.sh` checks the
values shown after `;; =>`.

## Syntax: Clojure's surface

Lunula's reader follows Clojure rather than Janet, which matters most for quasiquote:

| Janet | Lunula | Notes |
|---|---|---|
| `~(a ,x ,;xs)` | `` `(a ~x ~@xs) `` | In Lunula `~` is *unquote*, and `,` is whitespace |
| `'(a b)` | `'(a b)` | |
| `@[1 2]`, `@{:a 1}`, `@"buf"` | `[1 2]`, `{:a 1}`, `"buf"` | `@x` is `(deref x)`, for refs |
| `[1 2]` (tuple), `{:a 1}` (struct) | `[1 2]`, `{:a 1}` | |
| `(fn [x &opt y] ...)` | `(fn [x & [y]] ...)` | `&name` is an in-out parameter in Lunula |
| `(fn [& args] ...)` | `(fn [& args] ...)` | `args` is a vector |
| `(defn f "doc" [x] ...)` | the same | `(doc f)` shows it |
| `(var x 1)`, `(set x 2)` | `(let [x 1] ...)`, `(set! x 2)` | Every local is assignable |
| `(++ x)`, `(+= x 2)` | `(set! x (inc x))`, `(set! x (+ x 2))` | |
| `#` comment | `;` comment | `#` starts tags, sets and `#(...)` short functions |

```lunula
(let [x 5 xs [1 2]] `(a ~x ~@xs))          ;; => (a 5 1 2)
(let [x 5] `(a ,x))                        ;; => (a x)
((fn [x & [y]] [x y]) 1)                   ;; => [1 nil]
(let [x 1] (set! x (+ x 2)) x)             ;; => 3
```

Habits that fail, and how:

```lunula
@[1 2]                                     ;; raises :type
(peg-match ~(<- :d+) "12")                 ;; raises :undefined
(defn f [x &opt y] [x y]) (f 1 2)          ;; raises :arity
```

The last one is accepted at definition: `&opt` reads as an in-out parameter called
`opt`, and the error comes only at the call.

## Data: immutable, updated in place when unique

| Janet | Lunula |
|---|---|
| `@[]` / `(array/push a x)` | `[]` / `(set! a (conj a x))` |
| `(array/pop a)` | `(peek a)`, then `(set! a (pop a))` |
| `(put a i x)` / `(put t k v)` | `(set! (a i) x)` / `(set! (t k) v)` |
| `(put-in t [:a :b] v)`, `(update t k f)` | `(set! ((t :a) :b) v)`, `(set! t (update t k f))` |
| `(get ds k)`, `(in ds k)` | `(get ds k)` or `(ds k)` |
| `(length x)` | `(count x)` |
| `(keys t)`, `(values t)`, `(pairs t)` | `(keys t)`, `(vals t)`, `(entries t)` |
| `(table/clone t)` | not needed: `t` itself |
| `(sort a)` (in place) | `(set! a (sort a))`, or just `(sort a)` for the value |
| `(buffer/push-string b s)` | `(set! b (str b s))`, or collect parts and `str/join` |

<!-- check
(let [a []] (set! a (conj a 1)) (set! a (conj a 2)) a) ;; => [1 2]
(let [a [1 2] top (peek a)] (set! a (pop a)) [top a]) ;; => [2 [1]]
(let [a [1 2] t {}] (set! (a 0) 9) (set! (t :k) 1) [a t]) ;; => [[9 2] {:k 1}]
(let [t {:a {:b 1}}] (set! ((t :a) :b) 2) (set! t (update t :n (fnil inc 0))) t) ;; => {:a {:b 2} :n 1}
[(get {:a 1} :a) ({:a 1} :a) ([5 6] 1)] ;; => [1 1 6]
(count [1 2])                          ;; => 2
(let [t {:a 1}] [(keys t) (vals t) (entries t)]) ;; => [[:a] [1] [[:a 1]]]
(let [a [3 1 2]] (set! a (sort a)) a)  ;; => [1 2 3]
(let [b "ab"] (set! b (str b "cd")) b) ;; => "abcd"
(length [1])                           ;; raises :undefined
-->

The update syntax looks like mutation, but what changes is the variable, not the value.
Anything else holding the old value still sees it, which is the difference from a Janet
table shared between two names:

```lunula
(let [t {:hits 0}
      alias t]
  (set! (t :hits) 1)
  [t alias])                               ;; => [{:hits 1} {:hits 0}]
```

The cost is what you would pay for a table. Values are reference counted; when the
variable is the only holder, `conj`, `assoc` and `set!` update the storage in place. A
shared value is copied on its first update (for large values, through an overlay that
makes it amortised O(log n)), and then the variable owns its copy. `spec/holds.md` gives
the rules, and `%copies` counts copies:

```lunula
(let [m {} c (%copies)]
  (dotimes [i 10000] (set! (m i) (* i i)))
  [(count m) (- (%copies) c)])             ;; => [10000 0]
```

Because values cannot change, there are no cycles, and reference counting needs no
tracing collector. Any value can be a map key, including vectors and maps, compared by
content. Maps iterate in hash order, the same for equal maps.

Numbers differ too. Janet numbers are doubles; Lunula has 61-bit integers, which raise
`:overflow` instead of losing precision, and separate 64-bit floats. So `(= 1 1.0)`,
which is true in Janet, is false here. `/` always gives a float, as in Janet.

```lunula
[(= 1 1.0) (/ 7 2) (quot 7 2) (type 1) (type 1.0)]   ;; => [false 3.5 3 :int :float]
(* 1152921504606846975 2)                             ;; raises :overflow
```

Strings are immutable and byte-indexed, as Janet's are. The sequence
functions (`map`, `filter`, `vec`) see a string as its characters, each a one-character string.

## `def`, `var` and the variable rule

In Janet, `def` makes an immutable binding anywhere and `var` a mutable one, and a
closure captures the variable itself, so it sees later `set`s and can make its own.

In Lunula, `def` is for globals only, at top level. Every local made by `let` (or a
parameter) can be assigned with `set!`. And a `fn` **copies** the outer variables it
names when it is made. Assigning one inside the function changes only that call's copy:

```lunula
;; Janet: (var n 0) (defn bump [] (++ n)) (bump) (bump) n  => 2
(defn make-counter []
  (let [n 0] (fn [] (set! n (+ n 1)) n)))
(let [c (make-counter)] [(c) (c) (c)])     ;; => [1 1 1]

(let [n 0]
  (map (fn [x] (set! n (+ n x))) [1 2 3])  ; the fn changes its own copy
  n)                                       ;; => 0
```

Loops (`loop`, `while`, `doseq`, `dotimes`) and `handle` bodies are not functions, so
they do assign the variables around them. For state shared between calls, use a ref:
`(ref v)`, `@r`, `(swap! r f args...)`, `(reset! r v)`. All refs live in one immutable
value, the world, which you can snapshot with `(world)`, roll back with `(restore! w)`,
or fork with `(in-world w f)` (tour §11).

```lunula
(defn make-counter []
  (let [n (ref 0)] (fn [] (swap! n inc))))
(let [c (make-counter)] [(c) (c) (c)])     ;; => [1 2 3]
```

Why: a function's result depends only on its arguments and what it captured, so
functions compare by content, can be memoized safely, and freeze to bytes with
everything they need (tour §4, §14, §15).

To let a function assign a caller's variable, mark both ends with `&`:

```lunula
(defn push! [&stack x] (set! stack (conj stack x)) nil)
(let [s [1]] (push! &s 2) s)               ;; => [1 2]
```

## Loops and sequence functions

There is no `loop` with `:in`/`:range` verbs, no `each` and no `seq` macro. `loop` is
Clojure's: bindings, then `recur` in tail position. The everyday forms:

| Janet | Lunula |
|---|---|
| `(each x xs ...)` | `(doseq [x xs] ...)` |
| `(for i 0 n ...)` | `(dotimes [i n] ...)` |
| `(loop [x :in xs :when (odd? x)] ...)` | `(doseq [x xs :when (odd? x)] ...)` |
| `(seq [x :in xs :when (odd? x)] (* x x))` | `(for [x xs :when (odd? x)] (* x x))` |
| `(map f xs ys)` | `(map-indexed (fn [i x] (f x (ys i))) xs)`: `map` takes one collection |
| `(reduce f init xs)` | `(reduce f init xs)` |
| `(filter pred xs)`, `(range a b)` | the same; `range` returns a vector |
| `(string/split "," s)`, `(string/join parts ",")` | `(str/split s ",")`, `(str/join "," parts)`: arguments swap |
| `(string/format "%d" n)` | `(format "%d" n)`: C-style directives, no `%q`/`%j` |
| `(string/ascii-upper s)`, `(string/trim s)` | `(str/upper-case s)`, `(str/trim s)` |
| `(string/find "b" s)` | `(str/index-of s "b")` |
| `(string/replace-all "a" "b" s)` | `(str/replace s "a" "b")` |

<!-- check
(with-out-str (doseq [x [1 2]] (print x)))          ;; => "12"
(let [acc []] (dotimes [i 3] (set! acc (conj acc i))) acc) ;; => [0 1 2]
(let [acc []] (doseq [x [1 2 3] :when (odd? x)] (set! acc (conj acc x))) acc) ;; => [1 3]
(for [x [1 2 3] :when (odd? x)] (* x x))            ;; => [1 9]
(let [ys [10 20]] (map-indexed (fn [i x] (+ x (ys i))) [1 2])) ;; => [11 22]
[(reduce + 0 [1 2]) (filter odd? [1 2 3]) (range 3)] ;; => [3 [1 3] [0 1 2]]
[(str/split "a,b" ",") (str/join "," ["a" "b"])]     ;; => [["a" "b"] "a,b"]
(format "%d|%5.1f|%s" 3 2.25 :k)                   ;; => "3|  2.2|:k"
[(str/upper-case "ab") (str/trim " a ")]            ;; => ["AB" "a"]
(str/index-of "abc" "b")                            ;; => 1
(str/replace "aXa" "a" "b")                         ;; => "bXb"
(range 1 3)                                         ;; => [1 2]
(map + [1] [2])                                     ;; raises :arity
-->

Everything is eager: `map` and `filter` return vectors. For lazy streams there are
generators (below) and `lazy`/`ltake` (tour §12).

## PEGs: Janet's dialect, with differences

`peg-match`, `peg-find`, `peg-find-all`, `peg-replace` and `peg-replace-all` take Janet's
grammar vocabulary: `*` `+` `!` `>` `any` `some` `opt`/`?` `between` `at-least`
`at-most` `repeat` and `(n patt)`, `if` `if-not` `look` `to` `thru` `set` `range`,
`<-`/`capture`/`quote` with tags, `group`, `%`/`accumulate`, `/`/`replace`,
`constant`, `$`/`position`, `line`, `column`, `number` (with a base), `drop`,
`->`/`backref`, `backmatch`, `error`, `sub` and `split`. The classes `:d :a :w :s :h`
and their negations `:D :A :W :S :H`, with `+` and `*` suffixes, are built in. A
grammar is a map of rules starting at `:main`.

```lunula
(peg-match '(* (<- :d+) "-" (<- :d+)) "12-34")          ;; => ["12" "34"]
(peg-match '{:main (* :pair (any (* "," :pair)))
             :pair (group (* (<- :w+) "=" (number :d+)))}
           "a=1,b=22")                                  ;; => [["a" 1] ["b" 22]]
(peg-find-all "an" "banana")                            ;; => [1 3]
(peg-replace-all '(<- :d) (fn [m & caps] (str "<" m ">")) "a1b2")  ;; => "a<1>b<2>"
(peg-match '(split "," (<- (any 1))) "a,b")             ;; => ["a" "b"]
(peg-match '(<- :D+) "ab1")                             ;; => ["ab"]
```

What differs, each checked against Janet 1.41:

- **Quoting.** Write patterns with `'`, and use `` ` `` with `~` to put a function or
  value in: `` `(/ (<- :d+) ~parse-long) ``. Janet's `~(... ,f)` does not work, and a
  bare symbol where a function is expected is refused with a hint.
- **Missing operators:** `cmt`, `unref`, `lenprefix`, `nth`, `only-tags`, `til`,
  `argument`, and the binary-integer patterns (`int`, `uint`, `int-be`, `uint-be`).
  Functions in `/` cannot fail the match; check afterwards, or write the condition as a
  pattern.
- **No `peg/compile`.** Patterns are plain data, passed as they are.
- **Results** are vectors, not arrays. Positions are byte offsets, as in Janet.
- **`(error p)`** raises the value `p` captured; with no capture it raises an
  `:invalid` error whose message gives the byte position. `try` catches either.
- **Actions are ordinary code** that runs once the match has succeeded, so a function
  in `/` may perform effects, and a handler can even resume the match twice.
- `str/replace` also accepts a PEG as the pattern; `str/split` takes only a string.

```lunula
(peg-match `(/ (<- :d+) ~parse-long) "42")             ;; => [42]
(peg-match '(/ (<- :d+) parse-long) "42")              ;; raises :invalid
(peg-match '(cmt (<- 1) identity) "a")                 ;; raises :invalid
(try (peg-match '(* (<- 1) (error (constant :bad))) "ab") (catch e e))  ;; => :bad
(str/replace "a1b22" '(some :d) "#")                   ;; => "a#b#"
```

## Fibers and `ev` become effect handlers

A Janet fiber is a paused function you resume with a value; `yield` and signals carry
values out. In Lunula, `defop` declares an operation and `handle` gives it a meaning for
the code inside. Performing the operation pauses the program and asks the nearest
handler. A clause that names `k` receives the rest of the computation, up to the
`handle`, as a function: calling `(k v)` is `(resume fiber v)`. Unlike a fiber, `k` can
be called **more than once**, each call running the rest from the same point (tour §9,
§10).

```lunula
;; Janet: (def f (fiber/new (fn [] (yield 1) (yield 2) 3))) (resume f) ...
(defop yield [x])
(defn body [] (yield 1) (yield 2) 3)

(let [out []]
  [(handle (body) (yield [x] (set! out (conj out x))))    ; answer each yield with nil
   out])                                                   ;; => [3 [1 2]]

(defn start [f] (handle (do (f) nil) (yield [x] k [x k])))  ; a resumable "fiber"
(let [[a k1] (start body) [b k2] (k1 nil)] [a b])          ;; => [1 2]
```

| Janet | Lunula |
|---|---|
| `(fiber/new f)` + `(resume f v)` | `(handle (f) (op [args] k ...))` and `(k v)` |
| `(yield x)` | an operation you declare, `(defop yield [x])` |
| `(generate [x :in xs] ...)`, `coro` | a handler that collects, or returns `k` |
| `(error x)`, `(try body ([err] ...))` | `(raise x)`, `(try body (catch err ...))` |
| `(protect body)` | `(try [true body] (catch e [false e]))` |
| `(defer (close f) body)`, `with` | `(handle body (finally (close)))` or `(try ... (finally ...))` |
| fiber signal masks | which operations each `handle` lists |
| `ev/go`, `ev/sleep`, channels | none: one interpreter runs one program, with no event loop |

<!-- check
(try (raise "boom") (catch err (str "caught " err)))   ;; => "caught boom"
(try [true (+ 1 2)] (catch e [false e]))               ;; => [true 3]
(try [true (raise :x)] (catch e [false e]))            ;; => [false :x]
(with-out-str (handle (println "body") (finally (println "close"))))  ;; => "body\nclose\n"
-->

What fibers cannot do and handlers can, in one example: backtracking, by resuming once
per choice.

```lunula
(defop choose [xs])
(handle (let [a (choose [1 2 3]) b (choose [1 2 3])]
          (if (= (+ a b) 4) [[a b]] []))
  (choose [xs] k (mapcat k xs)))                       ;; => [[1 3] [2 2] [3 1]]
```

Errors are any value; built-in ones are maps with `:error` and `:message`, and `catch`
takes a pattern:

```lunula
(try (nth [1] 5) (catch {:error k} k))                 ;; => :range
(try (raise {:error :mine :n 7}) (catch {:error :mine :n n} n))   ;; => 7
```

A `handle` body whose clause resumes `k` may not assign variables outside it, since it
can run more than once. `finally` runs however the body ends, and once per resume.

## The OS: host operations

Janet's `os/` and `file/` functions become **host operations**: the embedding program
answers them, and the `lunula` binary answers with the obvious system calls. Because
they are operations, a `handle` can intercept them, for tests or sandboxing.

| Janet | Lunula |
|---|---|
| `(slurp p)`, `(spit p s)`, `(spit p s :a)` | `(slurp p)`, `(spit p s)`, `(spit p s :append true)` |
| `(os/getenv "HOME")` | `(getenv "HOME")` |
| `(os/execute ["ls"] :px)`, `(os/spawn ...)` | `(sh ["ls"] nil)` → `{:exit :out :err}`; options `{:in :dir :env}` |
| `(os/cwd)`, `(os/dir p)`, `(os/mkdir p)`, `(os/rm p)`, `(os/rename a b)` | `(cwd)`, `(list-dir p)`, `(mkdir p)`, `(rm p)`, `(rename a b)` |
| `(os/stat p)` | `(stat p)` → `{:type :size ...}` or `nil` |
| `(os/time)`, `(os/sleep s)` | `(now)` in milliseconds, `(sleep s)` |
| `(os/exit 2)` | `(exit 2)` |
| `(dyn :args)` | none: this build gives a script no way to read its arguments (`std/cli` parses an argument vector you already have) |
| `(file/read stdin :all)`, `(getline)` | `(read-stdin)`, `(read-line)` |

<!-- check
(spit "a.txt" "x") (spit "a.txt" "y" :append true) (slurp "a.txt") ;; => "xy"
(sh ["sh" "-c" "echo $V"] {:env {"V" "ok"}})          ;; => {:exit 0 :out "ok\n" :err ""}
(mkdir "d") (spit "d/f" "1") (rename "d/f" "d/g") [(list-dir "d") ((stat "d/g") :size)] ;; => [["g"] 1]
(rm "d/g") (stat "d/g")                                ;; => nil
(handle (slurp "/etc/hostname") (read-file [p] "mocked")) ;; => "mocked"
-->

## Modules: `import` with a hash instead of jpm

`(import "lib.lun" :as m)` runs a file once and gives its top-level names the prefix
`m/`, as Janet's `(import ./lib :as m)` does. The path is a string relative to the
importing file. There is no jpm, bundle or registry: a library is a file you get by any
means, and `:sha256 "..."` pins its content (`lunula --sha256 lib.lun` prints the
hash). Two versions of a library live side by side under two prefixes (tour §17). The
standard library is built into the binary, with spork-like modules imported as
`(import "std/json" :as json)`.

```lunula
(spit "geo.lun" "(def pi 3.14159) (defn area [r] (* pi r r))")
(import "geo.lun" :as geo)
(geo/area 1)                                   ;; => 3.14159
(import "std/json" :as json)
(json/encode {:a [1 2]})                               ;; => "{\"a\":[1,2]}"
```


## Macros

`defmacro` with quasiquote, as in Janet, but in Clojure notation. Instead of
`(with-syms [t] ...)`, end a name with `#` inside the template for a fresh symbol.
`macex` is `macroexpand`.

```lunula
(defmacro twice [x] `(let [t# ~x] (+ t# t#)))
(twice 3)                                              ;; => 6
(macroexpand-1 '(twice 3))   ; (let [t__2 3] (+ t__2 t__2)), numbered by a counter
(first (macroexpand-1 '(twice 3)))                     ;; => let
```

## Compiling, embedding, images

| Janet | Lunula |
|---|---|
| `jpm quickbin main.janet out` | `lunula -c main.lun out`: compiles each function to C, links a standalone executable |
| `ffi/defbind`, C modules | `(defc "int f(int x);" ...)`: declare C functions from prototypes |
| `marshal` / `unmarshal`, `make-image` | `freeze` / `thaw`, `image` / `restore-image` |
| `janet.h` + `janet.c` | `lunula.h` + `lunula.c` |

`freeze` handles any value, including closures and paused continuations, so a stopped
program can be written to disk and resumed elsewhere (tour §15). `(native f)` compiles
one function to C in process (tour §18).

```lunula
(def add5 (let [n 5] (fn [x] (+ x n))))
((thaw (freeze add5)) 10)                              ;; => 15
```

## Speed

From `bench/compare/README.md` (measured 2026-12-02; whole-process wall time in ms,
startup included; Janet 1.41.3 using mutable tables and arrays):

| ms | startup | fib 35 | loop | trees | map | sieve |
|---|---|---|---|---|---|---|
| lunula | 3.4 | 239 | 552 | 271 | 278 | 799 |
| lunula -c | 3.9 | 159 | 119 | 148 | 184 | 418 |
| Janet | 3.3 | 1022 | 518 | 787 | 334 | 916 |

Startup is the same. The interpreter is about 4× faster than Janet on function calls
(fib), 3× on allocation (trees), a little faster on hash-map updates and the sieve, and a
little slower on a tight integer loop (552 against 518). Compiled with `-c`, the loop is
4× faster than Janet's.

## Where to go next

- Tour §3–4 (variables and the function rule), §8 (PEGs), §9–11 (effects, paused
  programs, refs), §15 (freezing), §17 (libraries), §18 (C and native code).
- `spec/holds.md` for when updates are in place; `PLAN.md` for the design, newest
  revision first.
- `docs/std.md`: the standard library built into the binary (json, fs, process, cli, http,
  test, csv, time and more), each imported as `(import "std/NAME" :as x)`.
