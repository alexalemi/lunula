# Lunula for Clojure programmers

Lunula reads like Clojure: vectors, maps, sets and keywords, `defn`, `let` with a
binding vector, destructuring, threading macros, `->>` pipelines over `map`, `filter` and
`reduce`. Most core names mean what you expect. Underneath it is a different machine:

- One C file, no JVM. It starts in under 2 ms and embeds like Lua.
- Values are immutable, and an update to a value nothing else holds happens **in place**.
  There are no transients because there is nothing for them to do.
- **Collections are eager.** `map` and `filter` over a collection return vectors; over an endless source such as `(range)` they return a sequence made as it is read.
- **Names never change.** There is no `set!` on locals or globals, and no `volatile!`.
  State kept as code runs is `(hold v (fn [*st*] ...))`, passed for you as an earmuffed name.
- **Runs** are the one mechanism for generators, early exit and search: `(run f)` gives f
  a way to ask, and its caller the rest of f whenever it asks. Dependency injection is an
  earmuffed name, passed for you like `*println*`, which the host gives.

This guide covers what is the same, what differs and why, and the specific traps.
Pointers of the form "tour §N" refer to the tour, `docs/tutorial.html`. Every `lunula`
block here runs, and `tests/guides.sh` checks the values shown after `;; =>`.

## What carries over

```lunula
(defn summarize [people]
  (->> people
       (filter #(>= (:age %) 18))
       (map :name)
       (sort)
       (str/join ", ")))
(summarize [{:name "Bo" :age 31} {:name "Al" :age 12} {:name "Cy" :age 45}])  ;; => "Bo, Cy"

(-> {:name "moon"} (assoc :age 4) (update :age inc))     ;; => {:name "moon" :age 5}
(let [[a b & more] [1 2 3 4]] [a b more])                ;; => [1 2 [3 4]]
(for [x (range 4) y (range x) :when (odd? (+ x y))] [x y]) ;; => [[1 0] [2 1] [3 0] [3 2]]
(group-by odd? (range 6))                                ;; => {true [1 3 5] false [0 2 4]}
(frequencies [:a :b :a])                                 ;; => {:a 2 :b 1}
(sort-by :age > [{:age 3} {:age 9}])                     ;; => [{:age 9} {:age 3}]
(merge-with + {:a 1} {:a 2 :b 3})                        ;; => {:a 3 :b 3}
(update-in {:a {:b 1}} [:a :b] inc)                      ;; => {:a {:b 2}}
((juxt inc dec) 5)                                       ;; => [6 4]
(some-> {:a {:b 2}} :a :b (* 10))                        ;; => 20
(union #{1 2} #{2 3})                                    ;; => #{1 2 3}
```

Also the same: `#(... % %2 ...)`, `if-let`, `when-let`, `as->`, `case`,
`doseq` and `for` with `:let` and `:when`, `comp`, `partial`, `fnil`,
`every-pred`, `some-fn`, `select-keys`, `zipmap`, `reduce-kv`, `keep`,
`map-indexed`, `partition-by`, `interleave`, `max-key`, `assoc-in`, `get-in`. Printing
(`prn`, `pprint`, `time`) goes through `*print*` and `*println*`, names the host gives (see below). Collections and keywords are functions. `nil` and `false` are the
only false values. `(= 1 1.0)` is `false`, as in Clojure. The `clojure.string` functions
you use most are built in under the `str/` prefix, with no `require`:
`str/join`, `str/split`, `str/trim`, `str/upper-case`, `str/replace`, `str/includes?`,
`str/starts-with?`, `str/index-of`, `str/split-lines`, `str/blank?`, `str/capitalize`.

## One kind of sequence: vectors, and sequences made as they are read

Every sequence function takes any sequence: a vector, a list, a map (as its `[k v]`
entries), a set, a string, or a sequence that is made as it is read, such as `(range)`,
`(iterate f x)`, `(cycle xs)`, `(repeat x)` or a generator. There is no separate lazy
`map` or `filter`, and no `seq` to call first.

What comes back follows one rule. From collections you get a vector, so results can be
counted, compared, printed and indexed without forcing anything. From a sequence made as
it is read you get another one, and `take`, `take-while`, `first`, `nth` and `some` take
what you need from it, as in Clojure:

```lunula
(map inc [1 2 3])                              ;; => [2 3 4]
(type (filter odd? (range 5)))                 ;; => :vector
((map inc [1 2 3]) 0)                          ;; => 2
(into {} (map (fn [[k v]] [k (inc v)]) {:a 1})) ;; => {:a 2}
(take 3 (iterate inc 0))                       ;; => [0 1 2]
(take 4 (map #(* % %) (filter odd? (range))))  ;; => [1 9 25 49]
(first (filter #(> (* % %) 50) (range)))       ;; => 8
(map vector (range) [:a :b])                   ;; => [[0 :a] [1 :b]]
(take 3 (for [x (range) :when (odd? x)] (* x x))) ;; => [1 9 25]
(take 5 (cycle [1 2]))                         ;; => [1 2 1 2 1]
(defn fibs [a b] (lazy-cons a (fibs b (+ a b))))
(nth (fibs 0 1) 50)                            ;; => 12586269025
```

- Mixing the two gives a vector as long as the shortest collection: `(map vector (range) xs)`
  numbers `xs`.
- `(lazy-cons x more)` is Clojure's `(lazy-seq (cons x more))`: `more` is worked out when it is
  first read. `generate` is a generator that runs only as far as it is read:
  `(take 3 (generate (fn [*yield*] ...)))`.
- `count`, `reduce`, `sort`, `last` and `into` read the whole sequence. On one that is known never to end
  (`(range)`, `iterate`, `cycle`, `repeat`, and what `map`, `filter` and the rest make from them) they raise
  `:invalid` at once instead of running for good; take what you need first.
- Each item is worked out once and kept, as Clojure's are, unless working it out asked something of the
  host (printing, say): then reading it again works it out again.
- A sequence prints with parentheses, its first ten items and `...` if there are more: `(0 1 2 3 4 5 6 7 8 9 ...)`.
- A sequence equals, hashes and sorts as its items, as in Clojure: `(= (map inc (take-while pos? xs)) [2 3])`.
- What working an item out asks reaches the code around it when `first`, `rest`, `take`, `drop` or `doseq` read
  it: a `*return*` inside a `map` over `(range)` returns from the `escape`. `nth`, `count`, `sort` and `=` read in the
  runtime: there `hold`'s state and `with-out-str`'s printing work, but a question that needs the rest of the program
  (`*return*`, `*choose*`) raises `:pause` (read with `take` or `doseq` instead).
- `reduce` with an early exit uses a run instead of `reduced`.
- `rest` and `drop` share the vector they come from, so walking a vector with `first` and
  `rest` costs what a list would. `(into [x] v)` copies.
- A built-in that other built-ins use cannot be redefined: `(defn map ...)` is an error,
  since they would change with it. One nothing else uses, such as `gcd` or `sum`, a
  program may define for itself.

<!-- check
(count (range))                 ;; raises :invalid
(reduce + 0 (iterate inc 0))    ;; raises :invalid
(take 2 (rest (range)))         ;; => [1 2]
(count (generate (fn [*yield*] (*yield* 1) (*yield* 2))))  ;; => 2
(take 3 (repeat :x))            ;; => [:x :x :x]
(take-while #(< % 3) (range))   ;; => [0 1 2]
(type (range))                  ;; => :seq
-->

Lists exist only as code. A quoted list is a vector with a flag that prints it with
parentheses, so `(vector? '(1 2))` is true and `conj` adds to the **end** of a list too.

```lunula
[(vector? '(1 2)) (conj '(1 2) 3) (= '(1 2) [1 2])]   ;; => [true (1 2 3) true]
```

`count`, `nth`, `get` and `subs` work on a string in characters (UTF-8; `(str/bytes s)` gives the
bytes), and there is no character type. The
sequence functions (`map`, `filter`, `vec`, `frequencies`, ...) see a string as its
characters, each a one-character string:

```lunula
(str/split "abc" "")              ;; => ["a" "b" "c"]
(frequencies (str/split "aab" "")) ;; => {"a" 2 "b" 1}
(count "λ")                   ;; => 1
(subs "aλb" 1 2)              ;; => "λ"
(reverse "abc")               ;; => ["c" "b" "a"]
(frequencies "aab")           ;; => {"a" 2 "b" 1}
```

## Maps iterate in hash order

Maps and sets are hash tables kept in hash order, not insertion order, and small maps
are no exception. Equal maps print, iterate and hash identically however they were
built, but the order is not one you chose. Sort when order matters; a map sorts as its
entries. There is no `sorted-map` or `sorted-set`.

```lunula
(keys {:a 1 :b 2 :c 3 :d 4})                 ;; => [:c :b :d :a]
(= (keys {:a 1 :b 2}) (keys {:b 2 :a 1}))    ;; => true
(sort {:b 1 :a 2})                           ;; => [[:a 2] [:b 1]]
```

## Functions: arities, `reduce` with an initial value

`fn` and `defn` take one parameter vector or several arities, as in Clojure. A call to a
multi-arity function picks the arity by count, which costs a few nanoseconds; an arity that
calls the function's own name goes through that choice again. There are
no `:pre`/`:post` maps (a map in that position is just an expression in the body).
`defn` takes a docstring, which `doc` shows. Optional arguments can also come from destructuring the rest:

```lunula
(defn greet [name & [greeting]]
  (str (or greeting "Hello") ", " name))
[(greet "Ada") (greet "Ada" "Hi")]          ;; => ["Hello, Ada" "Hi, Ada"]
(defn f "a docstring" [x] x)
(f 1)                                       ;; => 1
(defn area ([w] (area w w)) ([w h] (* w h)))
[(area 3) (area 3 4)]                       ;; => [9 12]
(area 1 2 3)                                ;; raises :arity
```

`reduce` always takes an initial value. `map`, `mapv` and `mapcat` take several collections, as in Clojure. Calls in tail
position do not grow the stack (including mutual recursion), so `trampoline` and
`letfn` are not needed and do not exist. Globals can be used before they are defined,
so neither is `declare`.

```lunula
(reduce + 0 [1 2 3])                        ;; => 6
(reduce + [1 2 3])                          ;; raises :arity
(map + [1 2] [10 20])                       ;; => [11 22]
(map-indexed (fn [i x] (+ x ([10 20] i))) [1 2])  ;; => [11 22]

(defn ev? [n] (if (= n 0) true (od? (- n 1))))
(defn od? [n] (if (= n 0) false (ev? (- n 1))))
(ev? 1000001)                               ;; => false
```

## `loop`/`recur`, and functions that call themselves

`loop` and `recur` are Clojure's: a `loop`'s bindings see the ones before them, may be
patterns, and `recur` rebinds them and jumps. `recur` must be in tail position, and
without a `loop` it goes back to the top of the `fn` it is in.

```lunula
(loop [i 0 acc 0] (if (< i 10) (recur (inc i) (+ acc i)) acc))   ;; => 45
(loop [n 3 xs (range n)] (if (empty? xs) n (recur (inc n) (rest xs))))   ;; => 6
(loop [[x & more] [1 2 3] acc []] (if x (recur more (conj acc (* x x))) acc))   ;; => [1 4 9]
((fn [n acc] (if (= n 0) acc (recur (dec n) (* acc n)))) 5 1)   ;; => 120
(loop [i 0] (+ 1 (recur (inc i))))          ;; raises :syntax
```

A function may also call itself by name. A call to itself in tail position is compiled to
a jump, so it uses no stack, as `recur` does:

```lunula
((fn again [i acc] (if (< i 10) (again (+ i 1) (+ acc i)) acc)) 0 0)   ;; => 45
(defn count-down [n] (if (= n 0) :done (count-down (- n 1))))
(count-down 3000000)                        ;; => :done
(let [i 5] ((fn again [i j] [i j]) 1 i))    ;; => [1 5]
```

When the name is called only in tail position, as here, the compiler makes no closure: the
form compiles to the same jump as a `loop`. Unlike `loop`'s bindings, the arguments are evaluated in the
outer scope, like any call, so a later one cannot use an earlier one. Inside a `defn`, its
name is the global, as in Clojure, so `(def f (memoize f))` caches the recursive calls too
(and a local `(memoize (fn fib [n] ...))` does: its calls to `fib` go through the cache);
a tail call to it is still a tail call and uses no stack. A call to itself that is not in tail position, as in
`fib`, is ordinary recursion and uses the stack.


## Destructuring is smaller

Vector patterns, `&` and `:as` work as in Clojure, and so do `:keys`, `:strs`, `:or`
and `:as` in a map pattern. **Other map patterns are written key first,** `{:key name}`,
which is the opposite of Clojure's `{name :key}`; `{n :name}` is refused.

```lunula
(let [{:name n :age a} {:name "Ada" :age 36}] [n a])  ;; => ["Ada" 36]
(let [{"k" v} {"k" 1}] v)                             ;; => 1
(let [{:keys [a b]} {:a 1 :b 2}] [a b])               ;; => [1 2]
(let [{:keys [a] :or {a 0} :as m} {}] [a m])          ;; => [0 {}]
(let [{n :name} {:name "Ada"}] n)                     ;; raises :invalid
(let [[x :as all] [1 2]] all)                         ;; => [1 2]
(let [{n :name} {}] (or n "default"))                 ;; raises :invalid
(let [{:n n} {}] (or n "default"))                    ;; => "default"
```

`match` (tour §7) does deeper structural matching, with literals and tags.

## No atoms: names, self calls and state

A name keeps the value it was bound to; there is no `set!`. A value that changes as a
loop runs is a `loop` name that `recur` rebinds, an argument of a function calling itself,
or is carried by `reduce`. A nested change is `assoc-in` or `update-in`:

```lunula
(let [x 1] (set! x 2))                       ;; raises :syntax
(let [v [1 2 3]
      w (assoc v 0 99)]
  [w v])                       ;; => [[99 2 3] [1 2 3]]
```

When nothing else holds the value, the update happens in place, so a function calling itself with
`assoc` or `conj` is the idiom for building a vector or map, and it is as fast as a
transient:

```lunula
(let [c (%copies)
      m ((fn again [m i] (if (< i 10000) (again (assoc m i (* i i)) (inc i)) m)) {} 0)]
  [(count m) (m 99) (- (%copies) c)])        ;; => [10000 9801 0]
```

There are no atoms or refs: nothing changes. State that a computation keeps as it goes is
held by **`hold`**, a piece like `escape`: `(hold init (fn [*st*]
body...))` runs body, where `@*st*` (or `(*st*)`) is what it holds and `(reset! *st* v)`, `(swap! *st* f args...)` or `(*st* v)` replace it.
`*st*` is a question to that `hold`, answered in place without pausing anything: a
`swap!` takes about 200 nanoseconds, the time of some thirty plain calls. An earmuffed name is passed for you to the functions that use it, like
`*println*`:

```lunula
(defn next-id [] (swap! *ids* inc))
(hold 0 (fn [*ids*] [(next-id) (next-id) (next-id)]))   ;; => [1 2 3]
```

The state lives as long as the function runs: a function that keeps `*st*` and is called
after it has returned has no one to answer it.

```lunula
(def counter (hold 0 (fn [n] (fn [] (swap! n inc)))))
(counter)   ;; raises :unhandled
```

There are no watches, validators, agents, STM transactions or `compare-and-set!`, and
no threads to race: one interpreter runs one program.

Globals are made with `def`, at top level only, and a second `def` replaces the value:
`(def n (inc n))`. A function cannot `def` a global.

## Macros keep their names apart

`defmacro`, `` ` ``, `~` and `~@` are Clojure's. The backquote does not qualify symbols
with a namespace, and it need not: a name a macro writes is the macro's own, however the
macro built it. A local the macro binds is not seen by the code it was given, so `t#` is
not needed (it is read as a plain name, and works). A name the macro leaves free means the
global, even where the caller has a local of that name.

```lunula
(defmacro my-or [a b] `(let [t ~a] (if t t ~b)))
(let [t 5] (my-or nil t))                          ;; => 5

(defmacro my-or2 [a b] `(let [t# ~a] (if t# t# ~b)))
(let [t 5] (my-or2 nil t))                         ;; => 5

(defmacro pair [x] (list 'list x x))
(let [list 5] (pair 1))                            ;; => (1 1)
```

`~'it` does not capture: a quoted name is the macro's too. A macro that binds a name for
its caller's code says so with `capture`. Names in earmuffs are passed by name, so a macro
that binds `*out*` for its body needs nothing. `quote`, `if`, `let`, `fn`, `def` and
`defmacro` cannot be names of locals.

```lunula
(defmacro aif [c a b] `(let [~(capture 'it) ~c] (if ~(capture 'it) ~a ~b)))
(aif (+ 2 3) (* it 2) 0)                           ;; => 10
```

## Namespaces become prefixes

There is no `ns`, `require` or namespace object. `(import "file.lun" :as m)` runs a file
once and gives its top-level names the prefix `m/`, inside its own code too. A slash in
a name is just part of the name: `str/join` is one global, built in, and `(name :a/b)`
is `"a/b"`. The standard library, built into the binary, imports the same way:
`(import "std/json" :as json)`.

```lunula
(*spit* "geo.lun" "(def pi 3.14159) (defn area [r] (* pi r r))")
(import "geo.lun" :as geo)
(geo/area 2)                         ;; => 12.56636
(name :a/b)                                  ;; => "a/b"
```

`:sha256 "..."` pins a library's exact content; `lunula hash file.lun`
prints the hash. There is no registry, no version solving and no private names
(tour §17).

## No regex: PEGs

There are no regular expressions. `#"..."` is a **raw string** (backslashes kept), not a
pattern, so `(str/split s #"\d")` splits on the two characters `\d` and quietly finds
nothing. Use string separators, or a PEG: a grammar written as data, with Janet's
vocabulary (tour §8).

```lunula
(str/split "a1b22c" #"\d")                          ;; => ["a1b22c"]
(peg-match '(some (+ (<- :a+) :d+)) "a1b22c")       ;; => ["a" "b" "c"]
(peg-replace-all '(some :d) "#" "a1b22c")           ;; => "a#b#c"
(str/replace "a1b22c" '(some :d) "#")               ;; => "a#b#c"
(peg-match '{:main (* :pair (any (* "," :pair)))
             :pair (group (* (<- :w+) "=" (number :d+)))}
           "a=1,b=22")                              ;; => [["a" 1] ["b" 22]]
```

| Clojure | Lunula |
|---|---|
| `(re-find #"\d+" s)` | `(peg-match '(* (any (if-not :d 1)) (<- :d+)) s)` returns `[match]`, or `nil` |
| `(re-matches #"\d+" s)` | `(peg-match '(* (<- :d+) -1) s)` |
| `(re-seq #"\d+" s)` | `(peg-match '(any (+ (<- :d+) 1)) s)` |
| position of a match | `(peg-find pat s)`, `(peg-find-all pat s)` |
| `(str/replace s #"\s+" " ")` | `(peg-replace-all '(some :s) " " s)` |

<!-- check
(peg-match '(* (any (if-not :d 1)) (<- :d+)) "ab12c3") ;; => ["12"]
(peg-match '(* (<- :d+) -1) "123")                     ;; => ["123"]
(peg-match '(* (<- :d+) -1) "12x")                     ;; => nil
(peg-match '(any (+ (<- :d+) 1)) "a1b22")              ;; => ["1" "22"]
[(peg-find :d "ab3") (peg-find-all "an" "banana")]     ;; => [2 [1 3]]
(peg-replace-all '(some :s) " " "a  b \n c")           ;; => "a b c"
-->

## Generic functions instead of protocols, multimethods and records

Polymorphism comes from data, and from methods chosen by the kinds of all the arguments (as in Julia):

- **Tagged values** replace records and types: `#point {:x 1 :y 2}` is a map with a tag.
  `match` dispatches on tag and shape, like a closed multimethod.
- **`defmethod`** opens a function: `(defmethod area [#circle r] ...)` makes `area` a generic function (or adds to
  it). A parameter is `name` (any value), `:kind name`, or `#tag pattern`; a value's kind is its tag as a keyword,
  else its `type`. The method whose kinds fit most specifically, argument by argument, is called; there is no
  dispatch function and no `defmulti`. `(derive :dog :animal)` and `isa?` work on kinds. A method is a function like
  any `defn`: the earmuffed names it uses come from whoever calls the generic function, so a method's `*print*` goes
  into a caller's `with-out-str`, and its `*yield*` reaches the caller's `yields`.
- **The built-in arithmetic is generic**: `+ - * / <` and the math functions take methods for other kinds (a tag,
  `:symbol`, `:string`...), never for numbers alone, and a method runs only where the built-in would raise: `(+ 1 2)`
  and `(/ 1 2)` mean the same in every program. `(defpromote :int :v2 f)`
  converts an argument when no method fits two different kinds. `std/ratio` is exact fractions built this way.
- **Maps of functions** replace protocol instances.
- **Earmuffed names** replace `binding`: `*ask*` in a function is an argument every call
  passes for you, so the caller decides what it means (below).
- **Contracts** (`ensure`) replace spec: shapes are data, maps are open, function
  contracts blame the caller or the function (tour §7).

```lunula
(defn area [s]
  (match s
    #circle r          (* 3 r r)
    #rect {:w w :h h}  (* w h)
    _                  :unknown))
(map area [#circle 2 #rect {:w 2 :h 3} :blob])    ;; => [12 6 :unknown]

(defmethod perimeter [#circle r] (* 6 r))
(defmethod perimeter [#rect {:w w :h h}] (* 2 (+ w h)))
(map perimeter [#circle 2 #rect {:w 2 :h 3}])     ;; => [12 10]

(defmethod + [#v2 [a b] #v2 [c d]] #v2 [(+ a c) (+ b d)])
(defpromote :int :v2 (fn [n] #v2 [n n]))
[(+ #v2 [1 2] #v2 [3 4]) (+ 1 #v2 [1 2])]         ;; => [#v2 [4 6] #v2 [2 3]]

(def shapes {:square {:area (fn [s] (* s s))}})
(((shapes :square) :area) 4)                      ;; => 16

(ensure {:x :int :tags [:keyword]} {:x 1 :tags [:a] :extra "fine"}) ;; => {:x 1 :tags [:a] :extra "fine"}
(try (ensure {:x :int} {:x "1"}) (catch e (e :path)))               ;; => [:x]
```

There is no metadata: no `meta`, `with-meta` or `^` hints.

## No Java, and no ambient I/O: the names the host gives

There is no interop, and no function reaches the outside on its own. Printing, files,
the environment, programs, the clock and random numbers are **names in earmuffs that the
host gives**: `(*println* "hi")`, `(*slurp* path)`, `(*getenv* "HOME")`. The host, the
program that runs yours, is their outermost answer: it gives them to the file's top level
and to `(defn main [] ...)`.

A name in earmuffs is an **implicit argument**: a function that uses one, or calls one
that does, takes it as a hidden first argument, and every call passes it along. So
`(defn log [x] (*println* "log:" x))` is called `(log 1)`, and `(doc log)` says
`passed for you: *println*`: the host names it uses. It is lexical, not dynamic like a
Clojure `^:dynamic` var: `(let [*println* f] body)` gives `f` to the code in body and what
it calls.

| Clojure / Java | Lunula |
|---|---|
| `(defn -main [& args] ...)` | `(defn main [] ...)`, args from `*args*` |
| `(println x)`, `print`, `prn`, `printf` | `(*println* x)`, `*print*`; `prn` and `pprint` are functions over them; `(*print* (format ...))` |
| `(slurp f)` / `(spit f s)` / `(spit f s :append true)` | `(*slurp* f)` / `(*spit* f s)` / `(*spit* f s :append true)` |
| `(System/getenv "HOME")` | `(*getenv* "HOME")`, `nil` when unset |
| `(clojure.java.shell/sh "ls" "-l")` | `(*sh* ["ls" "-l"] nil)` → `{:exit :out :err}`; options `{:in :dir :env}` |
| `(System/currentTimeMillis)` | `(*now*)` |
| `(Thread/sleep 10)` | `(*sleep* 10)`, in milliseconds |
| `java.io.File` methods | `(*stat* p)`, `*list-dir*`, `*mkdir*`, `*rm*`, `*rename*`, `*cwd*`; `std/fs` over them |
| `(System/exit 2)` | `(*exit* 2)` |
| `(rand)`, `(rand-int n)`, `shuffle` | `(*rand*)`, `(rand-int n)`, `(shuffle xs)` |
| `with-out-str` | the same: it gives its body a `*print*` and `*println*` that keep what is written |

<!-- check
(*spit* "a.txt" "hi") (*spit* "a.txt" "!" :append true) (*slurp* "a.txt") ;; => "hi!"
(*getenv* "LUNULA_SURELY_UNSET")             ;; => nil
(*sh* ["sh" "-c" "echo $X; exit 3"] {:env {"X" "1"}})  ;; => {:exit 3 :out "1\n" :err ""}
(int? (*now*))                               ;; => true
(*sleep* 10)                                 ;; => nil
(*mkdir* "d") (*spit* "d/f" "x") [(*list-dir* "d") ((*stat* "d/f") :size) ((*stat* "d") :type)] ;; => [["f"] 1 :dir]
-->

Since `*slurp*` is an argument, a test gives code a different one; that replaces `with-redefs`:

```lunula
(defn config [] (str/trim (*slurp* "/etc/app.conf")))
(let [*slurp* (fn [path] "  debug=1\n")] (config))           ;; => "debug=1"
(with-out-str (*println* "noise") :quiet)             ;; => "noise\n"
```

## Generators, early exit and search are one feature

`(run f)` calls `(f q)`. When f asks `(q args...)`, the run stops there and gives its
caller the rest of f as a function `k`, which it may resume once, several times or never
(tour §10, §13). `(r done ask)` is how the caller looks at a run `r`: `(done v)` when f
finished, `(ask k args...)` when it asked. The common callers come in pairs, a name in earmuffs the code
asks and the function that answers it: `*return*` and `escape` (early return),
`*yield*` and `yields` (generators),
`*choose*` and `all-results` or `first-result` (search), and `hold` for state. A name in earmuffs is passed for you to the functions that use it, which
is how a question reaches code deep inside:

```lunula
(defn greet [] (str "Hello, " (*ask* :name)))
[(let [*ask* {:name "Ada"}] (greet)) (let [*ask* {:name "Bo"}] (greet))]   ;; => ["Hello, Ada" "Hello, Bo"]

;; early exit from reduce: a question that is never resumed
(escape (fn [*return*] (reduce (fn [a x] (if (> a 10) (*return* a) (+ a x))) 0 (range 100))))   ;; => 15

;; a generator, consumed eagerly
(defn odds [n] (doseq [i (range n)] (when (odd? i) (*yield* i))))
(yields (fn [*yield*] (odds 5)))                                     ;; => [1 3]

;; search: resume once per choice
(all-results (fn [*choose*]
  (let [a (*choose* [1 2 3]) b (*choose* [1 2 3])] (if (= 4 (+ a b)) [a b] (*choose* [])))))   ;; => [[1 3] [2 2] [3 1]]
```

Exceptions are values. `raise` takes anything; built-in errors are maps with `:error`
and `:message`. `catch` takes a **pattern**, not a class: `(catch e ...)` catches
everything, `(catch {:error :range} ...)` only range errors. The map you raise is the
`ex-data`; there is no `ex-info`, `throw` or `assert`.

```lunula
(try (nth [1 2] 5) (catch {:error k :message m} [k m]))   ;; => [:range "nth: index 5 out of range (count 2)"]
(try (raise {:error :funds :need 10}) (catch {:error :funds :need n} n) (catch e :other)) ;; => 10
(try 1 (finally 2))                                        ;; raises :syntax
```

`(catch Exception e ...)` works: a capitalised class name before the name is ignored, and
`e` is bound to whatever was raised.

## In-place updates when unique

The promise, from `spec/holds.md`: an update to a value that nothing else holds happens
in place; a write to a shared value copies once (amortised O(log n) for large values,
through an overlay). So persistent-collection code and transient-style code are the same
code. What holds a value: live names that will still be used, containers, captured
closures, paused continuations, and globals. A global's value is shared, so a loop that
appends to a vector should carry it as an argument and `def` the result once.

```lunula
(let [v [1 2 3] c (%copies) w (conj v 4)]
  [w v (- (%copies) c)])           ;; => [[1 2 3 4] [1 2 3] 1]
```

`(owned v)` asserts that `v` is unique, raising `:shared` if not.

## Integers and math

Integers have no size limit: past 61 bits they become big integers on their own, with no
`N` suffix, no `*'` and no separate BigInt type (`(type x)` is `:int` either way, and a big that shrinks back is a small
one again, so `=` and hashing never see the difference). Bit operations take integers of any size, as if in two's complement (as Python's). `/` of numbers always returns a float; exact fractions are a library,
`std/ratio` (`(q/ratio 1 2)`, no `1/2` literal), whose ratios `+`, `<` and the rest take through their methods. `quot`,
`rem` and `mod` behave as in Clojure.

```lunula
(/ 1 2)                          ;; => 0.5
(/ 6 2)                          ;; => 3.0
(* 1152921504606846975 2)        ;; => 2305843009213693950
(pow 2 100)                      ;; => 1267650600228229401496703205376
[(quot -7 2) (rem -7 2) (mod -7 2)]  ;; => [-3 -1 1]
```

## Freeze, native code, tools

- `(freeze v)` turns any value into bytes, closures and paused continuations included;
  `(thaw b)` brings it back (tour §15).
- `lunula build prog.lun out` compiles a program to a native executable through C, with no
  JVM and a start under 2 ms. `(native f)` compiles one function in process; `defc` declares C
  functions from their prototypes (tour §18).

```lunula
(def add5 (let [n 5] (fn [x] (+ x n))))
((thaw (freeze add5)) 1)           ;; => 6
(= (thaw (freeze add5)) add5)      ;; => true
```

| Tool | Clojure counterpart |
|---|---|
| `lunula nrepl [port]` | nREPL for Conjure, CIDER or Calva; writes `.nrepl-port` |
| `deftest`, `is`, `are`, `testing` | `(test expr expected)` at the top level of a `*_test.lun` file (or in a `let` or function); `lunula test --accept` fills in expected values (`--accept-all` also corrects them), like a REPL-driven test |
| `lunula test [dir]` | `clojure -X:test`; runs `*_test.lun`, `*-test.lun`, `test_*.lun`, each in its own process |
| `lunula check file.lun` | clj-kondo's first job: undefined names and calls with a wrong number of arguments, found without running, as `file:line: message` |
| `lunula fmt [--check] file.lun` | cljfmt: indentation and spacing by the Clojure style guide; whitespace only |
| `lunula notebook file.lun --serve` | Clerk: `;;` comments as prose, live page |
| `(doc name)`, `macroexpand-1`, `macroexpand` | the same; `doc` shows a `defn` docstring, or the arity |

## Clojure functions that are missing or differ


| Clojure | In Lunula |
|---|---|
| `seq`, `next`, `cons`, `lazy-seq`, `doall`, `dorun`, `realized?`, `repeatedly` | collections are their own sequences: `(into [x] xs)` for `cons`, `(lazy-cons x more)` for `lazy-seq`, `(generate (fn [*yield*] ...))` for `repeatedly` |
| `(range)`, `(range a b)`, `(range a b step)` | the same: `(range)` never ends, the others are vectors |
| `(reduce f coll)` | init required: `(reduce f init coll)` |
| `reduced`, `trampoline`, `letfn`, `declare`, `defonce`, `comment` | missing; early exit via a run, tail calls are proper, globals can be named before definition |
| `(partition n step pad coll)` | missing; `(partition n coll)` and `(partition n step coll)` drop a short tail, `partition-all` keeps it |
| `(nth coll i not-found)` | the same |
| `(pr-str a b)` | one argument |
| `subvec` | `(slice v start end?)` |
| `take-last`, `drop-last`, `split-at`, `split-with`, `reductions` | missing |
| `atom`, `add-watch`, `agent`, `dosync`, `alter`, `volatile!` | `(hold v (fn [*st*] ...))`, with `swap!`, `reset!`, `@` on it |
| `set!`, `vswap!` | no assignment: `let`, `loop`/`recur`, or `hold` |
| `transient`, `persistent!`, `conj!` | not needed: unique values update in place |
| `ns`, `require`, `namespace`, `defn-` | `import` with `:as` prefix |
| `defrecord`, `deftype`, `defprotocol`, `defmulti`, `reify` | tagged values, `defmethod` (dispatch on the kinds of all the arguments), `match`, maps of functions |
| `meta`, `with-meta`, `:pre`/`:post` | missing |
| `re-find`, `re-seq`, `re-matches`, regex literals | PEGs; `#"..."` is a raw string |
| `throw`, `ex-info`, `ex-data`, `assert` | `raise` any value; error maps; `catch` by pattern |
| `sorted-map`, `sorted-set` | `sort` on demand |
| `seq?`, `coll?`, `sequential?`, `list?`, `boolean`, `identical?`, `char?` | missing; `type` gives `:vector`, `:map`, `:set`, `:list`, … |
| `long`, `float` | `int`, `double` |
| `println-str`, `print-str` | `(with-out-str (*println* 1))` |
| `str/reverse`, `str/escape` | missing; `(apply str (reverse s))` |
| `conj` on a list | appends at the end |
| `(name :a/b)` | `"a/b"`: no namespaces in keywords |
| `(char 97)` | `"a"`: no character type |
| `(first "abc")`, `(seq "abc")`, `(vec "abc")` | the same, with one-character strings for characters |
| `(keys m)` order | hash order, the same for equal maps |
| `{:keys [a]}`, `{a :a}`, `:as`, `:or` | all but `{a :a}`, which is written `{:a a}` |
| `for` with `:while` | `:let` and `:when` only |
| `delay`/`force`, `condp`, `cond->`, `cond->>`, `some->>`, `while`, `pr`, `printf` | missing: `(memoize (fn [] e))` is a delayed value, called to get it; `match` or `cond`; `let` steps; `loop`/`recur`; `(*print* (pr-str x))`, `(*print* (format ...))` |
| `not-any?`, `not-every?`, `when-some`, `if-some`, `key`, `val`, `update-keys`, `update-vals`, `doto`, `run!`, `binding`, `with-redefs` | missing; `doseq` for `run!`, `(not (some f xs))`, `(into {} (map ...))` over entries, earmuffed names bound with `let` for `binding`/`with-redefs` |

<!-- check
(loop [i 0] i)                  ;; => 0
(recur 1)                       ;; raises :syntax
((fn again [i acc] (if (< i 3) (again (inc i) (conj acc i)) acc)) 0 [])  ;; => [0 1 2]
(seq [1])                       ;; raises :undefined
(next [1])                      ;; raises :undefined
(cons 1 [2])                    ;; raises :undefined
(lazy-seq [1])                  ;; raises :undefined
(doall [1])                     ;; raises :undefined
(dorun [1])                     ;; raises :undefined
(realized? 1)                   ;; raises :undefined
(take 2 (cycle [1]))            ;; => [1 1]
(repeatedly 2 rand)             ;; raises :undefined
(range 1 3)                     ;; => [1 2]
(reduced 1)                     ;; raises :undefined
(trampoline inc 1)              ;; raises :undefined
(letfn [] 1)                    ;; raises :undefined
(declare 1)                     ;; raises :undefined
(defonce 1 1)                   ;; raises :undefined
(comment 1)                     ;; raises :undefined
(mapv + [1] [2])                ;; => [3]
(partition 2 1 [1 2 3])         ;; => [[1 2] [2 3]]
(partition-all 2 [1 2 3])       ;; => [[1 2] [3]]
(partition 2 [1 2 3])           ;; => [[1 2]]
(nth [1] 5 :x)                  ;; => :x
(get [1] 5 :x)                  ;; => :x
(pr-str 1 2)                    ;; raises :arity
(subvec [1 2 3] 1)              ;; raises :undefined
[(slice [1 2 3 4] 1 3) (slice [1 2 3] 1)] ;; => [[2 3] [2 3]]
(take-last 1 [1])               ;; raises :undefined
(drop-last [1])                 ;; raises :undefined
(split-at 1 [1])                ;; raises :undefined
(split-with odd? [1])           ;; raises :undefined
(reductions + [1])              ;; raises :undefined
(atom 0)                        ;; raises :undefined
(add-watch 1 2 3)               ;; raises :undefined
(agent 1)                       ;; raises :undefined
(dosync 1)                      ;; raises :undefined
(alter 1 inc)                   ;; raises :undefined
(volatile! 1)                   ;; raises :undefined
(transient [])                  ;; raises :undefined
(persistent! [])                ;; raises :undefined
(conj! [] 1)                    ;; raises :undefined
(ns 1)                          ;; raises :undefined
(require 1)                     ;; raises :undefined
(namespace :a/b)                ;; raises :undefined
(defn- 1 2)                     ;; raises :undefined
(defrecord 1 2)                 ;; raises :undefined
(deftype 1 2)                   ;; raises :undefined
(defprotocol 1)                 ;; raises :undefined
(defmulti 1 2)                  ;; raises :undefined
(reify)                         ;; raises :undefined
(meta [1])                      ;; raises :undefined
(with-meta [1] {})              ;; raises :undefined
(re-find "a" "a")               ;; raises :undefined
(re-seq "a" "a")                ;; raises :undefined
(re-matches "a" "a")            ;; raises :undefined
(count #"\d")                   ;; => 2
(throw 1)                       ;; raises :undefined
(ex-info "x" {})                ;; raises :undefined
(ex-data 1)                     ;; raises :undefined
(assert true)                   ;; raises :undefined
(sorted-map :a 1)               ;; raises :undefined
(sorted-set 1)                  ;; raises :undefined
(seq? [1])                      ;; raises :undefined
(coll? [1])                     ;; raises :undefined
(sequential? [1])               ;; raises :undefined
(list? [1])                     ;; raises :undefined
(boolean 1)                     ;; raises :undefined
(identical? 1 1)                ;; raises :undefined
(char? "a")                     ;; raises :undefined
[(type [1]) (type {}) (type #{}) (type '(1))] ;; => [:vector :map :set :list]
(long 1.5)                      ;; raises :undefined
(float 1)                       ;; raises :undefined
[(int 1.5) (double 1)]          ;; => [1 1.0]
(println-str 1)                 ;; raises :undefined
(print-str 1)                   ;; raises :undefined
(with-out-str (*println* 1))  ;; => "1\n"
(str/reverse "ab")              ;; raises :undefined
(str/escape "a" {})             ;; raises :undefined
(apply str (reverse "ab"))      ;; => "ba"
(conj '(1 2) 3)                 ;; => (1 2 3)
(name :a/b)                     ;; => "a/b"
(char 97)                       ;; => "a"
(first "abc")                   ;; => "a"
(vec "abc")                     ;; => ["a" "b" "c"]
(count "λ")                     ;; => 1
(let [{:keys [a]} {:a 1}] a)    ;; => 1
(let [{:a a} {:a 1}] a)         ;; => 1
(take 2 (iterate inc 5))        ;; => [5 6]
(for [x [1 2] :while true] x)   ;; raises :invalid
(not-any? odd? [1])             ;; raises :undefined
(not-every? odd? [1])           ;; raises :undefined
(when-some [x 1] x)             ;; raises :undefined
(if-some [x 1] x 2)             ;; raises :undefined
(key 1)                         ;; raises :undefined
(val 1)                         ;; raises :undefined
(update-keys {} inc)            ;; raises :undefined
(update-vals {} inc)            ;; raises :undefined
(doto 1)                        ;; raises :undefined
(run! inc [1])                  ;; raises :undefined
(binding [] 1)                  ;; raises :undefined
(with-redefs [] 1)              ;; raises :undefined
(hold 0 (fn [n] (doseq [x [1 2]] (swap! n + x)) @n)) ;; => 3
(not (some odd? [2 4]))         ;; => true
(into {} (map (fn [[k v]] [k (inc v)]) {:a 1})) ;; => {:a 2}
-->

## Speed

From `bench/compare/README.md` (the Lunula rows measured 2026-12-06, the others 2026-12-03, on one machine;
whole-process wall time in ms, startup included; "warm" times `(run)` inside one JVM after warmup):

| ms | startup | fib 35 | loop | trees | map | sieve |
|---|---|---|---|---|---|---|
| lunula | 1.7 | 233 | 216 | 178 | 156 | 318 |
| lunula build | 1.7 | 41 | 102 | 111 | 96 | 137 |
| babashka | 8.7 | 1968 | 3517 | 916 | 1428 | 2843 |
| Clojure JVM, whole process | 636 | 648 | 722 | 722 | 1164 | 2421 |
| Clojure JVM, warm | 0 | 40 | 109 | 60 | 543 | 1380 |

Against babashka, the interpreter is 5–16× faster. Against a warm JVM it loses on numeric code
(fib, loop, trees) and wins where the JVM must go through persistent collections or
transients (map, sieve). For scripts and short processes, startup dominates.

## Where to go next

- Tour §3–4 (names and functions), §9–13 (implicit names, runs, state,
  `memoize`, paused programs), §15 (freezing), §17 (libraries), §19 (the eight
  special forms).
- `spec/holds.md` for in-place updates, and `PLAN.md` for the decisions behind them.
- `docs/std.md`: the standard library built into the binary (json, fs, process, cli, http, csv, time and more), each imported as `(import "std/NAME" :as x)`.
