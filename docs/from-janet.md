# Lunula for Janet programmers

Lunula and Janet are close relatives. Both are a small C core that embeds in a host,
starts in a few milliseconds, parses with PEGs instead of regular expressions, and
compiles to a single native executable. Lunula's PEG vocabulary is Janet's, and its
embedding design follows Janet's single-file model. The differences come from one
decision Janet does not make: **nothing mutable can be held.** There are no tables,
arrays or buffers. In their place:

- Maps, vectors and sets are immutable, and an update to one that nothing else holds
  happens **in place**, so they serve where you would reach for `@{}` and `@[]`.
- **Names never change.** There is no `var` and no `set`: `let` binds, `loop`/`recur`
  (or a function calling itself) passes new values on, and state kept as code runs lives in a
  `hold`: `(hold 0 (fn [*n*] ...))`.
- **Runs** replace fibers: one mechanism for generators, early exit and backtracking,
  with continuations that can be resumed more than once.

This guide is for someone fluent in Janet. "Tour §N" refers to a chapter of
`docs/tutorial.html`. Every `lunula` block here runs, and `tests/guides.sh` checks the
values shown after `;; =>`.

## Syntax: Clojure's surface

Lunula's reader follows Clojure rather than Janet, which matters most for quasiquote:

| Janet | Lunula | Notes |
|---|---|---|
| `~(a ,x ,;xs)` | `` `(a ~x ~@xs) `` | In Lunula `~` is *unquote*, and `,` is whitespace |
| `'(a b)` | `'(a b)` | |
| `@[1 2]`, `@{:a 1}`, `@"buf"` | `[1 2]`, `{:a 1}`, `"buf"` | `@x` is `(deref x)`, for state |
| `[1 2]` (tuple), `{:a 1}` (struct) | `[1 2]`, `{:a 1}` | |
| `(fn [x &opt y] ...)` | `(fn [x & [y]] ...)` | `&opt` is a :syntax error |
| `(fn [& args] ...)` | `(fn [& args] ...)` | `args` is a vector |
| `(defn f "doc" [x] ...)` | the same | `(doc f)` shows it |
| `(var x 1)`, `(set x 2)` | `(let [x 1 x (+ x 1)] ...)`, `loop`/`recur`, or `hold` | No assignment |
| `(++ x)`, `(+= x 2)` | `(inc x)`, `(+ x 2)` as a new binding; `(swap! *st* + 2)` on state | |
| `#` comment | `;` comment | `#` starts tags, sets and `#(...)` short functions |

```lunula
(let [x 5 xs [1 2]] `(a ~x ~@xs))          ;; => (a 5 1 2)
(let [x 5] `(a ,x))                        ;; => (a x)
((fn [x & [y]] [x y]) 1)                   ;; => [1 nil]
(let [x 1 x (+ x 2)] x)                    ;; => 3
```

Habits that fail, and how:

```lunula
@[1 2]                                     ;; raises :type
(peg-match ~(<- :d+) "12")                 ;; raises :undefined
(defn f [x &opt y] [x y])                  ;; raises :syntax
```

## Data: immutable, updated in place when unique

| Janet | Lunula |
|---|---|
| `@[]` / `(array/push a x)` | `[]` / `(conj a x)` |
| `(array/pop a)` | `(peek a)` and `(pop a)` |
| `(put a i x)` / `(put t k v)` | `(assoc a i x)` / `(assoc t k v)` |
| `(put-in t [:a :b] v)`, `(update t k f)` | `(assoc-in t [:a :b] v)`, `(update t k f)` |
| `(get ds k)`, `(in ds k)` | `(get ds k)` or `(ds k)` |
| `(length x)` | `(count x)` |
| `(keys t)`, `(values t)`, `(pairs t)` | `(keys t)`, `(vals t)`, `(entries t)` |
| `(table/clone t)` | not needed: `t` itself |
| `(sort a)` (in place) | `(sort a)`, which returns the sorted value |
| `(buffer/push-string b s)` | `(str b s)`, or collect parts and `str/join` |

<!-- check
(conj (conj [] 1) 2)                   ;; => [1 2]
(let [a [1 2]] [(peek a) (pop a)])     ;; => [2 [1]]
[(assoc [1 2] 0 9) (assoc {} :k 1)]    ;; => [[9 2] {:k 1}]
(update (assoc-in {:a {:b 1}} [:a :b] 2) :n (fnil inc 0)) ;; => {:a {:b 2} :n 1}
[(get {:a 1} :a) ({:a 1} :a) ([5 6] 1)] ;; => [1 1 6]
(count [1 2])                          ;; => 2
(let [t {:a 1}] [(keys t) (vals t) (entries t)]) ;; => [[:a] [1] [[:a 1]]]
(sort [3 1 2])                         ;; => [1 2 3]
(str "ab" "cd")                        ;; => "abcd"
(length [1])                           ;; raises :undefined
-->

An update returns a new value; the old one is unchanged, and anything else holding it
still sees it. That is the difference from a Janet table shared between two names:

```lunula
(let [t {:hits 0}
      t2 (assoc t :hits 1)]
  [t2 t])                                  ;; => [{:hits 1} {:hits 0}]
```

The cost is what you would pay for a table. Values are reference counted; when nothing
else holds a value, `conj`, `assoc` and `update` change its storage in place. A shared
value is copied on its first update (for large values, through an overlay that makes it
amortised O(log n)), and then the new value owns its copy. So a function that calls
itself with the map as an argument builds it without copying. `spec/holds.md` gives the rules, and
`%copies` counts copies:

```lunula
(let [c (%copies)
      m ((fn again [m i] (if (< i 10000) (again (assoc m i (* i i)) (inc i)) m)) {} 0)]
  [(count m) (- (%copies) c)])             ;; => [10000 0]
```

Because values cannot change, there are no cycles, and reference counting needs no
tracing collector. Any value can be a map key, including vectors and maps, compared by
content. Maps iterate in hash order, the same for equal maps.

Numbers differ too. Janet numbers are doubles; Lunula has exact integers of any size, which
never lose precision, and separate 64-bit floats. So `(= 1 1.0)`,
which is true in Janet, is false here. `/` always gives a float, as in Janet.

```lunula
[(= 1 1.0) (/ 7 2) (quot 7 2) (type 1) (type 1.0)]   ;; => [false 3.5 3 :int :float]
(* 1152921504606846975 2)                             ;; => 2305843009213693950
```

Strings are immutable, and unlike Janet's they are indexed by character: `count`, `nth`,
`get` and `subs` count UTF-8 characters (`(str/bytes s)` gives the bytes). The sequence
functions (`map`, `filter`, `vec`) see a string as its characters, each a one-character string.

## `def`, `var` and assignment

In Janet, `def` makes an immutable binding anywhere and `var` a mutable one, and a
closure captures the variable itself, so it sees later `set`s and can make its own.

In Lunula, `def` is for globals only, at top level; a second `def` of a name replaces
it. Locals are made by `let`, and no name is ever assigned: there is no `set!`. A value
that changes as a loop runs is a `loop` name that `recur` rebinds, an argument of a
function calling itself, or is carried by `reduce`; a closure sees the values its names had when it was made, which never
change.

```lunula
(let [x 1] (set! x 2))                     ;; raises :syntax
((fn again [i n] (if (< i 4) (again (inc i) (+ n i)) n)) 0 0)   ;; => 6
(reduce + 0 [1 2 3])                       ;; => 6
```

For state kept while a computation runs, use `(hold init (fn [*st*] body...))`: in body,
`@*st*` is the state and `(swap! *st* f args...)`, `(reset! *st* v)` replace it. `*st*`
is an implicit argument, like a dynamic binding that is lexical: the functions that use
it are given it by every call. The state ends when the function returns.

```lunula
;; Janet: (var n 0) (defn bump [] (++ n)) (bump) (bump) n  => 2
(defn bump [] (swap! *n* inc))
(hold 0 (fn [*n*] (bump) (bump) @*n*))   ;; => 2
```

Why: a function's result depends only on its arguments and what it captured, so
functions compare by content, can be memoized safely, and freeze to bytes with
everything they need (tour §4, §14, §15). A function that would update a caller's
`var` returns the new value instead.

## Loops and sequence functions

Janet's `loop` with its verbs, `each` and `seq` are not here. To repeat, use Clojure's
`loop`/`recur`, `(loop [i 0 acc []] (if (< i 3) (recur (inc i) (conj acc i)) acc))`, or a
function that calls itself by name; a call to itself in tail position is a jump and uses no
stack. The everyday forms:

| Janet | Lunula |
|---|---|
| `(each x xs ...)` | `(doseq [x xs] ...)` |
| `(for i 0 n ...)` | `(dotimes [i n] ...)` |
| `(loop [x :in xs :when (odd? x)] ...)` | `(doseq [x xs :when (odd? x)] ...)` |
| `(while (< i n) ... (++ i))` | `(loop [i 0] (when (< i n) ... (recur (inc i))))`; there is no `while` |
| `(seq [x :in xs :when (odd? x)] (* x x))` | `(for [x xs :when (odd? x)] (* x x))` |
| `(map f xs ys)` | the same; it stops at the shortest |
| `(reduce f init xs)` | `(reduce f init xs)` |
| `(filter pred xs)`, `(range a b)` | the same; `range` returns a vector |
| `(string/split "," s)`, `(string/join parts ",")` | `(str/split s ",")`, `(str/join "," parts)`: arguments swap |
| `(string/format "%d" n)` | `(format "%d" n)`: C-style directives, no `%q`/`%j` |
| `(string/ascii-upper s)`, `(string/trim s)` | `(str/upper-case s)`, `(str/trim s)` |
| `(string/find "b" s)` | `(str/index-of s "b")` |
| `(string/replace-all "a" "b" s)` | `(str/replace s "a" "b")` |

<!-- check
(with-out-str (doseq [x [1 2]] (*print* x))) ;; => "12"
(hold [] (fn [acc] (dotimes [i 3] (swap! acc conj i)) @acc)) ;; => [0 1 2]
(hold [] (fn [acc] (doseq [x [1 2 3] :when (odd? x)] (swap! acc conj x)) @acc)) ;; => [1 3]
(for [x [1 2 3] :when (odd? x)] (* x x))            ;; => [1 9]
(let [ys [10 20]] (map-indexed (fn [i x] (+ x (ys i))) [1 2])) ;; => [11 22]
[(reduce + 0 [1 2]) (filter odd? [1 2 3]) (range 3)] ;; => [3 [1 3] [0 1 2]]
[(str/split "a,b" ",") (str/join "," ["a" "b"])]     ;; => [["a" "b"] "a,b"]
(format "%d|%5.1f|%s" 3 2.25 :k)                   ;; => "3|  2.2|:k"
[(str/upper-case "ab") (str/trim " a ")]            ;; => ["AB" "a"]
(str/index-of "abc" "b")                            ;; => 1
(str/replace "aXa" "a" "b")                         ;; => "bXb"
(range 1 3)                                         ;; => [1 2]
(map + [1] [2])                                     ;; => [3]
-->

`map` and `filter` return vectors from collections. They also take sequences made as they are
read, such as `(range)`, `(iterate f x)` and `(generate (fn [*yield*] ...))`, Janet's fibers as
generators, and give one back: `(take 3 (map inc (range)))` is `[1 2 3]` (tour §5, §12).

## PEGs: Janet's dialect, with differences

`peg-match`, `peg-find`, `peg-find-all`, `peg-replace` and `peg-replace-all` take Janet's
grammar vocabulary: `*` `+` `!` `>` `any` `some` `opt`/`?` `between` `at-least`
`at-most` `repeat` and `(n patt)`, `if` `if-not` `look` `to` `thru` `set` `range`,
`<-`/`capture`/`quote` with tags, `group`, `%`/`accumulate`, `/`/`replace`,
`constant`, `$`/`position`, `line`, `column`, `number` (with a base), `drop`,
`->`/`backref`, `backmatch`, `error`, `sub` and `split`, plus `tagged` (below). The classes `:d :a :w :s :h`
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

[The PEG page](peg.md) has every pattern with examples. What differs, each checked against Janet 1.41:

- **Quoting.** Write patterns with `'`, and use `` ` `` with `~` to put a function or
  value in: `` `(/ (<- :d+) ~parse-long) ``. Janet's `~(... ,f)` does not work, and a
  bare symbol where a function is expected is refused with a hint.
- **Missing operators:** `cmt`, `unref`, `lenprefix`, `nth`, `only-tags`, `til`,
  `argument`, and the binary-integer patterns (`int`, `uint`, `int-be`, `uint-be`).
  Functions in `/` cannot fail the match; check afterwards, or write the condition as a
  pattern.
- **No `peg/compile`.** Patterns are plain data, passed as they are.
- **Results** are vectors, not arrays. Positions are character offsets, so they work with `subs`; an integer pattern, `set` and `range` match characters.
- **`(error p)`** raises the value `p` captured; with no capture it raises an
  `:invalid` error whose message gives the position. `try` catches either.
- **Actions are ordinary code** that runs once the match has succeeded, so a function
  in `/` may ask its run a question, and `all-results` can even resume the match twice.
- `str/replace` also accepts a PEG as the pattern, and so does `str/split`.
- **`(tagged sym patt)`**, not in Janet, captures a tagged value `#sym x` for `match`: x is
  patt's one capture, the text matched when it captures nothing, or a vector of its captures
  when it captures several.

```lunula
(peg-match `(/ (<- :d+) ~parse-long) "42")             ;; => [42]
(peg-match '(/ (<- :d+) parse-long) "42")              ;; raises :invalid
(peg-match '(cmt (<- 1) identity) "a")                 ;; raises :invalid
(try (peg-match '(* (<- 1) (error (constant :bad))) "ab") (catch e e))  ;; => :bad
(str/replace "a1b22" '(some :d) "#")                   ;; => "a#b#"
(peg-match `(any (+ (tagged num (/ (<- :d+) ~parse-long)) (tagged word :a+) 1)) "ab 12")  ;; => [#word "ab" #num 12]
(peg-match '(tagged pt (* (<- :d+) "," (<- :d+))) "3,4") ;; => [#pt ["3" "4"]]
```

## Fibers and `ev` become runs

A Janet fiber is a paused function you resume with a value; `yield` and signals carry
values out. In Lunula, `(run f)` calls `(f q)`, and when f asks `(q args...)` the run
stops there and gives its caller the rest of f as a function `k`: calling `(k v)` is
`(resume fiber v)`. `(r done ask)` looks at a run `r`: `(done v)` when f finished,
`(ask k args...)` when it asked. Unlike a fiber, `k` can be called **more than once**,
each call running the rest from the same point (tour §10, §13). A name in earmuffs, like
`*yield*`, is passed for you to the functions that use it.

```lunula
;; Janet: (def f (fiber/new (fn [] (yield 1) (yield 2) 3))) (resume f) ...
(defn body [] (*yield* 1) (*yield* 2) 3)

(yields (fn [*yield*] (body)))                             ;; => [1 2]

(defn next-of [r] (r (fn [v] [v nil]) (fn [k x] [x (k nil)])))  ; a resumable "fiber"
(let [[a r1] (next-of (run (fn [*yield*] (body))))
      [b r2] (next-of r1)
      [c r3] (next-of r2)]
  [a b c])                                                 ;; => [1 2 3]
```

| Janet | Lunula |
|---|---|
| `(fiber/new f)` + `(resume f v)` | `(run f)`, stepped with `(r done ask)`; `(k v)` resumes |
| `(yield x)` | `(q x)`, with the `q` the run gave f, or an earmuffed name such as `*yield*` |
| `(generate [x :in xs] ...)`, `coro` | `(yields (fn [*yield*] ...))`, or a run |
| `(return :label x)` in a `prompt` | `(escape (fn [*return*] ... (*return* x)))` |
| `(error x)`, `(try body ([err] ...))` | `(raise x)`, `(try body (catch err ...))` |
| `(protect body)` | `(try [true body] (catch e [false e]))` |
| `(defer (close f) body)`, `with` | none needed: a program holds nothing to close. Catch, clean up, raise again |
| fiber signal masks | none: a question goes to the run that gave its `q` |
| `ev/go`, `ev/sleep`, channels | none: one interpreter runs one program, with no event loop |

<!-- check
(try (raise "boom") (catch err (str "caught " err)))   ;; => "caught boom"
(try [true (+ 1 2)] (catch e [false e]))               ;; => [true 3]
(try [true (raise :x)] (catch e [false e]))            ;; => [false :x]
-->

What fibers cannot do and runs can, in one example: backtracking, by resuming once per
choice.

```lunula
(all-results (fn [*choose*]
  (let [a (*choose* [1 2 3]) b (*choose* [1 2 3])]
    (if (= (+ a b) 4) [a b] (*choose* [])))))             ;; => [[1 3] [2 2] [3 1]]
```

Errors are any value; built-in ones are maps with `:error` and `:message`, and `catch`
takes a pattern:

```lunula
(try (nth [1] 5) (catch {:error k} k))                 ;; => :range
(try (raise {:error :mine :n 7}) (catch {:error :mine :n n} n))   ;; => 7
```

State kept during a search that resumes `k` (a memo table, say) goes in a `hold`
around the search.

## The OS: the names the host gives

Janet's `os/` and `file/` functions, and printing, become **names in earmuffs that the
host gives**: `*println*`, `*slurp*`, `*getenv*`... The host, the program that runs
yours, is their outermost answer: it gives them to the file's top level and to
`(defn main [] ...)`. The embedding program decides what they do, and the `lunula` binary
answers with the obvious system calls. Like a Janet dynamic binding, such a name is not
written at each call: a function that uses it takes it as an implicit argument, passed
along by every call. Unlike `(dyn ...)` it is lexical, and `(let [*slurp* f] body)` gives
body another one, so a test can answer it.

| Janet | Lunula |
|---|---|
| `(print x)`, `(prin x)`, `(printf ...)` | `(*println* x)`, `(*print* x)`, `(*print* (format ...))` |
| `(slurp p)`, `(spit p s)`, `(spit p s :a)` | `(*slurp* p)`, `(*spit* p s)`, `(*spit* p s :append true)` |
| `(os/getenv "HOME")` | `(*getenv* "HOME")` |
| `(os/execute ["ls"] :px)`, `(os/spawn ...)` | `(*sh* ["ls"] nil)` → `{:exit :out :err}`; options `{:in :dir :env}` |
| `(os/cwd)`, `(os/dir p)`, `(os/mkdir p)`, `(os/rm p)`, `(os/rename a b)` | `(*cwd*)`, `(*list-dir* p)`, `(*mkdir* p)`, `(*rm* p)`, `(*rename* a b)` |
| `(os/stat p)` | `(*stat* p)` → `{:type :size ...}` or `nil` |
| `(os/time)`, `(os/sleep s)` | `(*now*)` and `(*sleep* ms)`, in milliseconds |
| `(os/exit 2)` | `(*exit* 2)` |
| `(dyn :args)` | `*args*` |
| `(file/read stdin :all)`, `(getline)` | `(*read-stdin*)`, `(*read-line*)` |

<!-- check
(*spit* "a.txt" "x") (*spit* "a.txt" "y" :append true) (*slurp* "a.txt") ;; => "xy"
(*sh* ["sh" "-c" "echo $V"] {:env {"V" "ok"}})          ;; => {:exit 0 :out "ok\n" :err ""}
(*mkdir* "d") (*spit* "d/f" "1") (*rename* "d/f" "d/g") [(*list-dir* "d") ((*stat* "d/g") :size)] ;; => [["g"] 1]
(*rm* "d/g") (*stat* "d/g")                                ;; => nil
(let [*slurp* (fn [p] "mocked")] (*slurp* "/etc/hostname")) ;; => "mocked"
-->

## Modules: `import` with a hash instead of jpm

`(import "lib.lun" :as m)` runs a file once and gives its top-level names the prefix
`m/`, as Janet's `(import ./lib :as m)` does. The path is a string relative to the
importing file. There is no jpm, bundle or registry: a library is a file you get by any
means, and `:sha256 "..."` pins its content (`lunula hash lib.lun` prints the
hash). Two versions of a library live side by side under two prefixes (tour §17). The
standard library is built into the binary, with spork-like modules imported as
`(import "std/json" :as json)`.

```lunula
(*spit* "geo.lun" "(def pi 3.14159) (defn area [r] (* pi r r))")
(import "geo.lun" :as geo)
(geo/area 1)                                   ;; => 3.14159
(import "std/json" :as json)
(json/encode {:a [1 2]})                               ;; => "{\"a\":[1,2]}"
```


## Macros

`defmacro` with quasiquote, as in Janet, but in Clojure notation. There is no
`with-syms` and no need for `gensym`: a name a macro writes is the macro's own. A local
it binds is not seen by the code it was given, and where it writes `+` or `let` it gets
the built-in, whatever the code around the call has bound. `(capture 'it)` in a macro is
the name `it` as the macro's user wrote it, for a macro that binds a name on purpose.
`macex` is `macroexpand`.

```lunula
(defmacro twice [x] `(let [t ~x] (+ t t)))
(let [t 10] (twice (+ t 1)))                           ;; => 22
(let [+ -] (twice 3))                                  ;; => 6
(macroexpand-1 '(twice 3))                             ;; => (let [t 3] (+ t t))
```

## Compiling, embedding, images

| Janet | Lunula |
|---|---|
| `jpm quickbin main.janet out` | `lunula build main.lun out`: compiles each function to C, links a standalone executable |
| `ffi/defbind`, C modules | `(defc "int f(int x);" ...)`: declare C functions from prototypes |
| `marshal` / `unmarshal` | `freeze` / `thaw` |
| `janet.h` + `janet.c` | `lunula.h` + `lunula.c`, compiled with `-DLN_LIB` |
| `janet_init()`, one VM a thread | `ln_open()` gives an interpreter and every function takes it; a process can hold several |
| `janet -k file.janet` | `lunula check file.lun`: undefined names and calls with a wrong number of arguments, without running |

`freeze` handles any value, including closures and paused continuations, so a stopped
program can be written to disk and resumed elsewhere (tour §15). `(native f)` compiles
one function to C in process (tour §18).

```lunula
(def add5 (let [n 5] (fn [x] (+ x n))))
((thaw (freeze add5)) 10)                              ;; => 15
```

## Speed

From `bench/compare/README.md` (the Lunula rows measured 2026-12-06, Janet's 2026-12-03, on one machine;
whole-process wall time in ms, startup included; Janet 1.41.3 using mutable tables and arrays):

| ms | startup | fib 35 | loop | trees | map | sieve |
|---|---|---|---|---|---|---|
| lunula | 1.7 | 233 | 216 | 178 | 156 | 318 |
| lunula build | 1.7 | 41 | 102 | 111 | 96 | 137 |
| Janet | 3.3 | 1022 | 518 | 787 | 334 | 916 |

Lunula starts faster. The interpreter is about 4.4× faster than Janet on function calls
(fib) and allocation (trees), and 2 to 3× on a tight integer loop, hash-map updates and
the sieve. Compiled with `lunula build`, the loop is about 5× faster than Janet's.

## Where to go next

- Tour §3–4 (names and functions), §8 (PEGs), §9–13 (implicit names, runs, state,
  caches, paused programs), §15 (freezing), §17 (libraries), §18 (C and native code).
- `spec/holds.md` for when updates are in place; `PLAN.md` for the design, newest
  revision first.
- `docs/std.md`: the standard library built into the binary (json, fs, process, cli, http, csv, time and more), each imported as `(import "std/NAME" :as x)`.
