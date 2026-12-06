# Lunula for Python programmers

Lunula is a small Lisp: one C file, a start under 2 ms, and a standard library built into the
binary. It is a good fit for the jobs you might give a Python script (glue, data
munging, parsing, small tools), and its interpreter is faster than CPython on most of
the benchmarks below. The differences you will feel are:

- **Lisp syntax.** Every call is `(function args...)`, and everything is an expression.
- **Values never change.** There is no `list.append` that changes a list in place for
  everyone holding it. You make a new value, and when nothing else holds the old one,
  Lunula does the update in place, so it costs the same as `append`.
- **Names never change.** There is no assignment: no `x = x + 1`, `nonlocal` or
  `global`. `let` binds a name, a loop is `loop`/`recur`, which rebinds the loop's names for the
  next step, and state kept as code runs is held by `hold`: `(hold 0 (fn [*n*] ...))`.
- **One mechanism, `run`,** covers generators, early exit and search.

This guide is for someone who writes Python every day. It shows the Lunula way to do
what you already do, and the traps on the way. "Tour §N" points at a chapter of the
tour, `docs/tutorial.html`. Every `lunula` block here runs, and `tests/guides.sh`
checks the values shown after `;; =>`.

## Reading Lisp

A parenthesised list is a call: the first item is the function, the rest are the
arguments. Operators are functions too, so they come first and take any number of
arguments.

| Python | Lunula |
|---|---|
| `f(x, y)` | `(f x y)` |
| `a + b * c` | `(+ a (* b c))` |
| `a < b < c` | `(< a b c)` |
| `x if cond else y` | `(if cond x y)` |
| `not x`, `a and b`, `a or b` | `(not x)`, `(and a b)`, `(or a b)` |
| `x == y`, `x != y` | `(= x y)`, `(not= x y)` |
| `None`, `True`, `False` | `nil`, `true`, `false` |
| `"text"` | `"text"` (always double quotes) |
| `# comment` | `; comment` |
| `[1, 2, 3]` | `[1 2 3]` (commas are optional whitespace) |
| `{"a": 1, "b": 2}` | `{"a" 1 "b" 2}`, or with keywords `{:a 1 :b 2}` |
| `{1, 2}` | `#{1 2}` |

<!-- check
(let [f (fn [x y] (- x y))] (f 5 3))    ;; => 2
(let [a 1 b 2 c 3] (+ a (* b c)))       ;; => 7
(< 1 2 3)                               ;; => true
(< 1 3 2)                               ;; => false
(if (> 2 1) :x :y)                      ;; => :x
[(not nil) (and 1 2) (or nil 3)]        ;; => [true 2 3]
[(= [1] [1]) (not= 1 2)]                ;; => [true true]
[1, 2, 3]                               ;; => [1 2 3]
({"a" 1 "b" 2} "b")                     ;; => 2
#{1 2}                                  ;; => #{2 1}
-->

Names can contain `-`, `?`, `!` and `/`, so `even?`, `swap!` and `str/join` are single
names. **Keywords** like `:name` are names that stand for themselves; they are the usual
map keys, where Python would use short strings.

There are no statements. `if`, `let` and `do` all have values, and a function returns
the value of its last expression; there is no `return`.

```lunula
(defn describe [n]
  (let [kind (if (even? n) "even" "odd")]
    (str n " is " kind)))
(describe 7)                           ;; => "7 is odd"

(def x 5)
(+ 1 (if (> x 3) 10 20))               ;; => 11
(defn grade [score]
  (cond (>= score 90) "A"
        (>= score 80) "B"
        :else "C"))
(map grade [95 85 40])                 ;; => ["A" "B" "C"]
```

**Truthiness is different.** Only `nil` and `false` are false. `0`, `""`, `[]` and `{}`
are true, so test emptiness with `empty?`:

```lunula
[(if 0 :yes :no) (if "" :yes :no) (if [] :yes :no) (if nil :yes :no)]  ;; => [:yes :yes :yes :no]
(empty? [])                                                            ;; => true
```

## Names, and the append idiom

`def` makes a global; `let` makes local names. There is no assignment: a name keeps
the value it was bound to. Instead of `x = x + 1`, bind a new name (it can be the same
name, shadowing the old one), and instead of a loop that updates variables, use
`reduce`, or `loop`/`recur`:

```lunula
(def limit 10)
(let [x 1 x (+ x 1)] x)                ;; => 2
(let [x 1] (set! x 2))                 ;; raises :syntax
(reduce + 0 [1 2 3])                   ;; => 6
```

Values themselves never change. `conj` returns a new vector with one more item, and
`assoc` a new map with one more key. So "append to a list in a loop" is a `loop`
whose vector `recur` passes on, one longer each time:

```lunula
(loop [items [] x 0]
  (if (< x 5)
    (recur (conj items (* x x)) (inc x))
    items))                            ;; => [0 1 4 9 16]
(for [x (range 5)] (* x x))            ;; => [0 1 4 9 16]
```

`recur` must be the last thing the loop does; it is a jump, so this uses no stack however
many times it repeats. A function can also call itself by name; a call to itself in tail
position is the same jump, and one that is not, as in `fib`, is ordinary recursion.

This is the idiom, and it is **O(1) amortised**, like `list.append`. Values are reference
counted: when the loop's `items` is the only thing holding the vector, `conj` adds to it
in place. A copy happens only if something else holds the old value, and then only once.
You can watch it with the `%copies` counter (tour §3):

```lunula
(let [c (%copies)
      v ((fn again [v i] (if (< i 100000) (again (conj v i) (inc i)) v)) [] 0)]
  [(count v) (- (%copies) c)])        ;; => [100000 0]

(let [a [1 2 3]
      b a                             ; in Python, b would be the same list as a
      a (conj a 4)]
  [a b])                              ;; => [[1 2 3 4] [1 2 3]]
```

The second example is the bug Python programmers know, `b = a; a.append(4)` changing
`b`, made impossible. For a change deep inside, `assoc-in` and `update-in` take a path:

```lunula
(-> {:a {:scores [1 2]}}
    (assoc-in [:a :scores 0] 99)
    (assoc :b "new"))                 ;; => {:a {:scores [99 2]} :b "new"}
```

Keep hot loops on local names. A global's value is held by the global itself, so
updating it goes through a slower path; build the value in a local loop and `def` it once.
A global is changed only by a top-level `def` of the same name.

## State kept while code runs

A `fn` (Python's `lambda`, but with any body) sees the values its names had when it was
made, and since names never change, that is all there is to closures. Nothing is
mutable. For state that code keeps as it runs, the job of `nonlocal` or an attribute on
`self`, use `(hold init (fn [*st*] body...))`: in body, `@*st*` reads the state and
`(swap! *st* f args...)` and `(reset! *st* v)` replace it. A name in earmuffs is passed
for you to the functions that use it, so they need not take it as a parameter:

```lunula
(defn next-id [] (swap! *ids* inc))
(hold 0 (fn [*ids*] [(next-id) (next-id) (next-id)]))   ;; => [1 2 3]
```

The state lasts as long as the function runs. A function that would change its caller's
list returns the new list instead.

Default and keyword arguments come from destructuring the rest arguments; there are no
`*args`/`**kwargs` beyond that, and several parameter lists are
written as arities: `(defn area ([w] (area w w)) ([w h] (* w h)))`.

```lunula
(defn greet [name & [greeting]] (str (or greeting "Hello") ", " name))
[(greet "Ada") (greet "Ada" "Hi")]       ;; => ["Hello, Ada" "Hi, Ada"]
(defn area [{:w w :h h}] (* w h))
(area {:w 2 :h 3})                       ;; => 6
```

## Lists, dicts and sets

| Python | Lunula |
|---|---|
| `len(xs)` | `(count xs)` |
| `xs[0]`, `xs[-1]` | `(xs 0)` or `(nth xs 0)`, `(last xs)` |
| `xs[1:3]`, `xs[1:]` | `(slice xs 1 3)`, `(slice xs 1)` (no negative indexes) |
| `xs + ys` | `(concat xs ys)` or `(into xs ys)` |
| `xs.append(x)` | `(conj xs x)`, carried through `loop`/`recur` |
| `xs.pop()` | `(peek xs)` and `(pop xs)` |
| `xs[i] = v` | `(assoc xs i v)` |
| `x in xs` | `(some #{x} xs)` (not `contains?`, which tests an index) |
| `sorted(xs)`, `sorted(xs, key=f, reverse=True)` | `(sort xs)`, `(sort-by f > xs)` |
| `list(reversed(xs))` | `(reverse xs)` |
| `sum(xs)`, `max(xs)`, `max(xs, key=f)` | `(sum xs)`, `(apply max xs)`, `(apply max-key f xs)` |
| `any(...)`, `all(...)` | `(some f xs)`, `(every? f xs)` |
| `list(enumerate(xs))` | `(map-indexed vector xs)` |
| `list(zip(xs, ys))` | `(map vector xs ys)` |
| `list(range(a, b, step))` | `(range a b step)`, a vector |
| `d[k]`, `d.get(k, default)` | `(d k)`, `(get d k default)`; a missing key gives `nil`, not `KeyError` |
| `d[k] = v`, `del d[k]` | `(assoc d k v)`, `(dissoc d k)` |
| `k in d` | `(contains? d k)` |
| `d.keys()`, `d.values()`, `d.items()` | `(keys d)`, `(vals d)`, `(entries d)` |
| `{**a, **b}` | `(merge a b)` |
| `Counter(xs)` | `(frequencies xs)` |
| `defaultdict(list)` append | `(update d k (fnil conj []) x)` |
| `itertools.groupby` / group into dict | `(group-by f xs)` |
| `set(xs)`, `a | b`, `a & b`, `a - b` | `(set xs)`, `(union a b)`, `(intersection a b)`, `(difference a b)` |
| `s.add(x)`, `s.discard(x)` | `(conj s x)`, `(disj s x)` |

<!-- check
(let [xs [1 2 3]] [(count xs) (xs 0) (last xs) (slice xs 1 3) (slice xs 1)]) ;; => [3 1 3 [2 3] [2 3]]
[(concat [1] [2]) (into [1] [2])]       ;; => [[1 2] [1 2]]
(let [xs [1 2 3]] [(peek xs) (pop xs) (assoc xs 0 9)]) ;; => [3 [1 2] [9 2 3]]
[(some #{2} [1 2]) (contains? [10 20] 10) (contains? [10 20] 1)] ;; => [2 false true]
[(sort [3 1 2]) (sort-by count > ["a" "ccc" "bb"])] ;; => [[1 2 3] ["ccc" "bb" "a"]]
(reverse [1 2 3])                       ;; => [3 2 1]
[(sum [1 2 3]) (apply max [1 5 2]) (apply max-key count ["a" "bbb" "cc"])] ;; => [6 5 "bbb"]
[(some even? [1 2]) (every? even? [2 4])] ;; => [true true]
(map-indexed vector [:a :b])            ;; => [[0 :a] [1 :b]]
(let [ys [:x :y]] (map-indexed (fn [i x] [x (ys i)]) [1 2])) ;; => [[1 :x] [2 :y]]
(range 3)                               ;; => [0 1 2]
(let [d {:a 1}] [(d :a) (get d :z 0) (d :z)]) ;; => [1 0 nil]
(dissoc (assoc {:a 1} :b 2) :a)         ;; => {:b 2}
(contains? {:a nil} :a)                 ;; => true
(let [d {:a 1 :b 2}] [(sort (keys d)) (sort (vals d)) (sort (entries d))]) ;; => [[:a :b] [1 2] [[:a 1] [:b 2]]]
(merge {:a 1} {:b 2} {:a 3})            ;; => {:a 3 :b 2}
(frequencies [:x :y :x])                ;; => {:x 2 :y 1}
(update {} :k (fnil conj []) 1)         ;; => {:k [1]}
(group-by even? [1 2 3 4])              ;; => {false [1 3] true [2 4]}
[(set [1 1 2]) (union #{1} #{2}) (intersection #{1 2} #{2}) (difference #{1 2} #{2})] ;; => [#{1 2} #{1 2} #{2} #{1}]
[(conj #{1} 2) (disj #{1 2} 1)]         ;; => [#{1 2} #{2}]
-->

Two things differ from `dict`. Maps iterate in **hash order**, not insertion order
(equal maps always agree, but you did not choose the order); sort when order matters.
And any value can be a key, including vectors and maps, because no value can change
under you, so there is no "unhashable type".

```lunula
(keys {:a 1 :b 2 :c 3 :d 4})                 ;; => [:c :b :d :a]
({[1 2] "pair" {:x 1} "map"} [1 2])          ;; => "pair"
```

## Comprehensions

`map` and `filter` over a collection return vectors right away. Over an endless source such as
`(range)`, `(iterate f x)`, `(cycle xs)` or a generator, they give a sequence worked out as it is
read, like an iterator you can read twice: `(take 3 (filter odd? (range)))` is `[1 3 5]`, and
`(map vector (range) xs)` is `enumerate`. `for` is a list comprehension, with `:when` for the
condition and `:let` for a local:

| Python | Lunula |
|---|---|
| `[x * x for x in xs]` | `(map (fn [x] (* x x)) xs)` or `(for [x xs] (* x x))` |
| `[x for x in xs if x > 0]` | `(filter pos? xs)` or `(for [x xs :when (pos? x)] x)` |
| `[(x, y) for x in a for y in b]` | `(for [x a y b] [x y])` |
| `{k: f(v) for k, v in d.items()}` | `(into {} (for [[k v] d] [k (f v)]))` |
| `{f(x) for x in xs}` | `(set (map f xs))` |
| `while i < n: ...; i += 1` | `(loop [i 0] (when (< i n) ... (recur (inc i))))` |
| `for i in range(n): ...` (for effect) | `(dotimes [i n] ...)` or `(doseq [x xs] ...)` |
| `functools.reduce(f, xs, init)` | `(reduce f init xs)` (the initial value is required) |

```lunula
(for [x (range 10) :when (odd? x) :let [y (* x x)]] y)  ;; => [1 9 25 49 81]
(for [x [1 2] y [:a :b]] [x y])                         ;; => [[1 :a] [1 :b] [2 :a] [2 :b]]
(into {} (for [[k v] {:a 1 :b 2}] [k (* 10 v)]))        ;; => {:a 10 :b 20}
(set (map count ["a" "bb" "cc"]))                       ;; => #{1 2}
(reduce + 0 [1 2 3])                                    ;; => 6
(->> (range 10) (filter even?) (map #(* % %)) (reduce + 0))  ;; => 120
```

`->>` threads a value through each form as its last argument; it reads like a Unix pipe.
`#(* % %)` is a short `fn` whose argument is `%`.

## Strings

| Python | Lunula |
|---|---|
| `f"{name} is {age}"` | `(str name " is " age)` |
| `f"{x:.2f}"`, `"%5d" % n` | `(format "%.2f" x)`, `(format "%5d" n)` |
| `str(x)`, `repr(x)` | `(str x)`, `(pr-str x)` |
| `int("42")`, `float("2.5")` | `(parse-long "42")`, `(parse-double "2.5")`; `nil` if not a number |
| `s.split(",")`, `",".join(xs)` | `(str/split s ",")`, `(str/join "," xs)` |
| `s.split()` (on whitespace) | `(peg-match '(any (+ (<- (some :S)) :s)) s)` |
| `s.strip()`, `s.upper()`, `s.lower()` | `(str/trim s)`, `(str/upper-case s)`, `(str/lower-case s)` |
| `s.startswith(p)`, `p in s` | `(str/starts-with? s p)`, `(str/includes? s p)` |
| `s.find(p)` | `(str/index-of s p)`, `nil` if absent |
| `s.replace(a, b)` | `(str/replace s a b)` |
| `s.splitlines()` | `(str/split-lines s)` |
| `s[1:3]`, `len(s)` | `(subs s 1 3)`, `(count s)` |
| `list(s)` | `(str/split s "")` |
| `ord(s[i])` (`s` ASCII), `hashlib.md5(s).hexdigest()` | `(ord s i)`, `(str/md5 s)`; also `str/sha256` |
| `ord(c)`, `chr(n)` | `(ord c)`, `(char n)` |
| `re.findall`, `re.sub` | PEGs: `peg-match`, `peg-replace-all` (tour §8) |

<!-- check
(let [name "Ada" age 36] (str name " is " age)) ;; => "Ada is 36"
[(format "%.2f" 3.14159) (format "%5d" 42) (format "%-4s|%x|%s" "ab" 255 [1 "a"])] ;; => ["3.14" "   42" "ab  |ff|[1 \"a\"]"]
[(str 1.5) (str "a") (pr-str "a")]      ;; => ["1.5" "a" "\"a\""]
[(parse-long "42") (parse-double "2.5") (parse-long "x")] ;; => [42 2.5 nil]
[(str/split "a,b" ",") (str/join "," [1 2])] ;; => [["a" "b"] "1,2"]
(peg-match '(any (+ (<- (some :S)) :s)) "  two  words ") ;; => ["two" "words"]
[(str/trim "  a ") (str/upper-case "a") (str/lower-case "A")] ;; => ["a" "A" "a"]
[(str/starts-with? "moon" "mo") (str/includes? "moon" "oo")] ;; => [true true]
[(str/index-of "moon" "n") (str/index-of "moon" "x")] ;; => [3 nil]
(str/replace "a-b-c" "-" "+")           ;; => "a+b+c"
[(str/split-lines "a\nb\n") (str/split-lines "a\nb")] ;; => [["a" "b"] ["a" "b"]]
[(subs "hello" 1 3) (count "hello")]    ;; => ["el" 5]
(str/split "abc" "")                        ;; => ["a" "b" "c"]
[(ord "a") (char 97)]                   ;; => [97 "a"]
(peg-replace-all '(some :d) "#" "a1b22") ;; => "a#b#"
-->

Strings are immutable and indexed by character, as in Python 3: `count`, `nth` and `subs`
count characters, so `(count "λ")` is 1 (`(str/bytes s)` gives the UTF-8 bytes). The sequence functions
see a string as its characters: `(map f "abc")` calls `f` on `"a"`, `"b"` and `"c"`. There is no character type: one
character is a one-character string.

```lunula
(count "λ")                     ;; => 1
(map str/upper-case (str/split "ab" ""))  ;; => ["A" "B"]
(map identity "ab")             ;; => ["a" "b"]
```

Printing is `*println*`, a name the host gives your program (see Files, below):
`(*println* x y)` prints its arguments separated by spaces with a newline, like
`print`. `prn` prints readable forms, with quotes, like `print(repr(x))`. `(*print* (format fmt args...))` is
`print(fmt % args, end="")`. `pprint` pretty-prints data. `with-out-str` runs its body
with a `*print*` and `*println*` that keep what is printed, and gives that as a string.

```lunula
(with-out-str (*println* "total:" 3 [1 "a"]))   ;; => "total: 3 [1 \"a\"]\n"
(with-out-str (prn "a" 1))                    ;; => "\"a\" 1\n"
```

## Numbers

Integers are unbounded, as Python's are: small ones are 61-bit immediates and bigger ones
are big integers, the change made on its own, both of type `:int`. Floats are 64-bit, as
in Python. `/` always gives a float, like Python 3's `/`. `quot` truncates toward zero,
so it is **not** `//` for negative numbers; `mod` matches Python's `%`.

```lunula
[(/ 7 2) (/ 6 2) (quot 7 2)]           ;; => [3.5 3.0 3]
[(quot -7 2) (floor (/ -7 2)) (mod -7 2)]  ;; => [-3 -4 1]
(* 1152921504606846975 2)              ;; => 2305843009213693950
(= 1 1.0)                              ;; => false
(pow 2 10)                             ;; => 1024
(round 2.5)                            ;; => 3
```

Also note `(= 1 1.0)` is false (an int and a float are different values, though `<`
compares them), `pow` of integers gives an integer (a negative or float power gives a float), and `round` rounds halves away from zero where
Python rounds to even.

## Exceptions: `raise` and `try`

`raise` takes any value; there are no exception classes. Built-in errors are maps with
an `:error` kind and a `:message`, and that is the convention for your own errors too.
`catch` takes a pattern, like a `match` case, so `except ValueError as e` becomes a
pattern on the `:error` key:

```lunula
(defn parse-age [s]
  (let [n (parse-long s)]
    (if (nil? n) (raise {:error :value :message (str "not a number: " s)}) n)))

(try (parse-age "x")
  (catch {:error :value :message m} [:bad m])
  (catch e [:other e]))                       ;; => [:bad "not a number: x"]

(try (nth [1 2] 5) (catch e (e :error)))      ;; => :range
(try (+ 1 nil) (catch e (e :error)))          ;; => :type

(try 1 (finally 2))                           ;; raises :syntax
```

Uncaught errors print the message, the kind in brackets, the source line and often a
hint. Common kinds: `:type`, `:range`, `:arity`, `:undefined`, `:divide`,
`:io`, `:unhandled`.

## Generators are runs

A Python generator `yield`s values to whoever is iterating. In Lunula, the producer is a
function given a way to ask, and the consumer is a **run** that decides what each asked
value means (tour §10). A name in earmuffs, such as `*yield*`, is passed for you to the
functions that use it, so the producer is plain code:

```lunula
(defn evens-below [n]
  ((fn again [i] (when (< i n) (*yield* i) (again (+ i 2)))) 0))

(yields (fn [*yield*] (evens-below 10)))      ;; => [0 2 4 6 8]
```

`(run f)` calls `(f q)` and returns `r`; `(r done ask)` is `(done v)` when f finished,
or `(ask k x)` when it asked `(q x)`. `k` is the rest of the producer, the equivalent of
the suspended generator. Calling `(k nil)` resumes it, like `next()`, and gives the next
`r`; not calling it stops it, like `break`; returning it lets someone else resume later:

```lunula
(defn evens [] ((fn again [i] (*yield* i) (again (+ i 2))) 0))   ; infinite
(defn take-yields [n r]
  (if (= n 0) []
    (r (fn [v] []) (fn [k x] (into [x] (take-yields (dec n) (k nil)))))))
(take-yields 3 (run (fn [*yield*] (evens))))  ;; => [0 2 4]
```

`generate` does this for you: it gives the yielded values as a sequence that runs the
producer only as far as it is read, so the plain sequence functions work on it:

```lunula
(defn evens [] ((fn again [i] (*yield* i) (again (+ i 2))) 0))
(take 3 (generate (fn [*yield*] (evens))))           ;; => [0 2 4]
(first (filter #(> % 7) (generate (fn [*yield*] (evens)))))  ;; => 8
```

Calling `(k a)` makes the paused `(*yield* x)` return `a`, like `send()`. The same mechanism gives you things Python needs libraries for: early exit from
any depth (`escape`, with `*return*`), and backtracking search, where `k` is called once
per choice (`all-results` and `first-result`, with `*choose*`; tour §10, §13). Dependency injection needs no mechanism at all: an earmuffed name is an
argument the caller gives once, and every call below passes it on.

```lunula
(defn connect [] (str "connecting to " (*config* :host)))
(let [*config* {:host "db.local"}] (connect))  ;; => "connecting to db.local"
```

## `with`: nothing to close

Values never change and files are read and written whole (`*slurp*`, `*spit*`), so there is
no file handle to close and no `__exit__`. To do something after a body however it ends, catch the error, do it, and
raise it again:

```lunula
(defn with-resource [name f]
  (let [r (try [true (f name)] (catch e [false e]))]
    (*println* "closed" name)
    (if (r 0) (r 1) (raise (r 1)))))
(with-out-str (with-resource "db" (fn [r] (*println* "using" r))))   ;; => "using db\nclosed db\n"
(with-out-str (try (with-resource "db" (fn [r] (raise :oops))) (catch e nil)))  ;; => "closed db\n"
```

## Classes become data and functions

There are no classes or objects. Data is maps and vectors; behaviour is functions that
take data and return new data.

```lunula
;; class Account: def __init__(self, owner): ...; def deposit(self, n): self.balance += n
(defn account [owner] {:owner owner :balance 0})
(defn deposit [acct n] (update acct :balance + n))

(-> (account "Ada")
    (deposit 50)
    (deposit 25))                       ;; => {:owner "Ada" :balance 75}
```

For several kinds of thing, attach a **tag** and dispatch with `match`, which replaces a
class hierarchy with `isinstance` checks or method overriding:

```lunula
(defn area [shape]
  (match shape
    #circle {:r r}     (* 3.14159 r r)
    #rect {:w w :h h}  (* w h)))
(map area [#circle {:r 1} #rect {:w 2 :h 3}])  ;; => [3.14159 6]
```

`match` keeps every case in one place. Where other code should add cases, as a subclass overrides a method (or as
`functools.singledispatch` and `__add__` do), use a generic function: `defmethod` picks the method by the kinds of
all the arguments, and the built-in `+`, `<`, `sqrt`... take methods for your kinds the way `__add__` and `__lt__` do.

```lunula
(defmethod perimeter [#circle {:r r}] (* 2 3.14159 r))
(defmethod perimeter [#rect {:w w :h h}] (* 2 (+ w h)))
(defmethod + [#money [a cur] #money [b cur2]] #money [(+ a b) cur])
[(perimeter #rect {:w 2 :h 3}) (+ #money [1 :eur] #money [2 :eur])]  ;; => [10 #money [3 :eur]]
```

`ensure` validates shapes of data where it crosses a boundary, the role of a dataclass's
types or a pydantic model (tour §7):

```lunula
(ensure {:name :string :age :int} {:name "Ada" :age 36})       ;; => {:name "Ada" :age 36}
(try (ensure {:name :string :age :int} {:name "Ada" :age "36"})
  (catch e (e :path)))                                        ;; => [:age]
```

When an object's state really must change as code runs, keep it in a `hold`.

## Modules

`(import "file.lun" :as m)` runs a file once and gives its top-level names the prefix
`m/`, like `import file as m`. Paths are relative to the importing file. There is no
pip: a library is a file you get by any means, and `:sha256 "..."` pins its exact
content (`lunula hash file.lun` prints the hash; tour §17). The standard library is
built into the binary and imports the same way, for example
`(import "std/json" :as json)`.

```lunula
(*spit* "geometry.lun" "(def pi 3.14159) (defn circle-area [r] (* pi r r))")
(import "geometry.lun" :as geo)
(geo/circle-area 1)                ;; => 3.14159
```


## Files, processes and the environment

A program reaches the outside only through **names in earmuffs that the host gives**:
`*println*`, `*slurp*`, `*getenv*` and the rest below. The host, the program that runs
yours, is the outermost answer to them: it gives them to your file's top level and to
`(defn main [] ...)` (like `if __name__ == "__main__": main()`, but main gets the world as
arguments). A name in earmuffs is an implicit argument: a function that uses one, or calls
one that does, takes it without your writing it, and each call passes it on. `(doc f)`
lists what is passed for you, so it shows which of the host's names a function uses.

| Python | Lunula |
|---|---|
| `print(x)` | `(*println* x)` |
| `open(p).read()` | `(*slurp* p)` |
| `open(p, "w").write(s)`, mode `"a"` | `(*spit* p s)`, `(*spit* p s :append true)` |
| `os.environ.get("HOME")` | `(*getenv* "HOME")`, `nil` if unset |
| `subprocess.run(["ls", "-l"], capture_output=True, text=True)` | `(*sh* ["ls" "-l"] nil)` → `{:exit 0 :out "..." :err ""}` |
| `subprocess.run(..., input=s, cwd=d, env=e)` | `(*sh* argv {:in s :dir d :env {"K" "v"}})` |
| `os.listdir`, `os.mkdir`, `os.remove`, `os.rename`, `os.getcwd` | `(*list-dir* p)`, `(*mkdir* p)`, `(*rm* p)`, `(*rename* a b)`, `(*cwd*)` |
| `os.stat(p)`, `os.path.exists(p)` | `(*stat* p)` → `{:type :size ...}`, or `nil` |
| `time.time()`, `time.sleep(s)` | `(*now*)` and `(*sleep* ms)`, in milliseconds |
| `sys.stdin.read()`, `input()` | `(*read-stdin*)`, `(*read-line*)` |
| `sys.exit(2)` | `(*exit* 2)` |
| `random.random()`, `random.randint` | `(*rand*)`, `(rand-int n)` |
| `json.loads`, `json.dumps` | `std/json`: `(import "std/json" :as json)` |
| `sys.argv[1:]` | `*args*` |

<!-- check
(*spit* "notes.txt" "a\n") (*spit* "notes.txt" "b\n" :append true) (*slurp* "notes.txt") ;; => "a\nb\n"
(*getenv* "LUNULA_SURELY_UNSET")           ;; => nil
(*sh* ["echo" "hi"] nil)                   ;; => {:exit 0 :out "hi\n" :err ""}
(*sh* ["sh" "-c" "cat; pwd; echo $K"] {:in "x\n" :dir "/" :env {"K" "v"}}) ;; => {:exit 0 :out "x\n/\nv\n" :err ""}
(*mkdir* "sub") (*spit* "sub/f" "xy") [(*list-dir* "sub") ((*stat* "sub/f") :size) (*stat* "nope")] ;; => [["f"] 2 nil]
(*rename* "sub/f" "sub/g") (*rm* "sub/g") (*list-dir* "sub") ;; => []
(string? (*cwd*))                          ;; => true
(int? (*now*))                             ;; => true
(import "std/json" :as json)
(json/encode {:a [1 2]})                 ;; => "{\"a\":[1,2]}"
-->

Because `*slurp*` is an argument, a test gives code another one with `let`, and no
monkeypatching:

```lunula
(defn word-count [path] (count (str/split (str/trim (*slurp* path)) " ")))
(let [*slurp* (fn [p] "three little words")] (word-count "/any/file.txt"))   ;; => 3
```

An application that embeds Lunula answers them itself, and so decides what scripts may
touch.

## Performance

From `bench/compare/README.md` (the Lunula rows measured 2026-12-06, the others 2026-12-03, on one machine;
whole-process wall time in ms, startup included):

| ms | startup | fib 35 | loop | trees | map | sieve |
|---|---|---|---|---|---|---|
| lunula | 1.7 | 233 | 216 | 178 | 156 | 318 |
| lunula build | 1.7 | 41 | 102 | 111 | 96 | 137 |
| CPython 3.12 | 17 | 1150 | 2052 | 652 | 527 | 527 |
| PyPy | 46 | 130 | 131 | 170 | 220 | 275 |

In `bench/compare`, the interpreter is 3–9× faster than CPython on function calls,
integer loops, allocation and hash-map updates, and 1.7× faster on the sieve, a tight loop
over one big vector (318 against 527 ms). PyPy's JIT is faster than the interpreter except
on `map` (220 against 156 ms). `lunula build`, which compiles a program to a native
executable through C, is faster than PyPy on all five: 41 ms against 130 on `fib`, since a
function of ints becomes plain C, and 137 against 275 on the sieve. Startup is 1.7 ms
against CPython's 17.

What makes Lunula code fast or slow:

- Updates to values nothing else holds are in place. Carry accumulators as
  arguments of a function calling itself, or through `reduce`.
- A value shared by two names, or held by a global, is copied (or for big values,
  overlaid) on its first update. `spec/holds.md` gives the exact rules.
- `(native f)` compiles a hot function, and the functions it calls, to C in process, if a
  C compiler is installed (tour §18).

## Tools

| | |
|---|---|
| `lunula`, `lunula file.lun`, `lunula -e '(+ 1 2)'` | REPL, script, one-liner (prints the last value) |
| `(doc name)` | What a name is: its docstring, written `(defn f "Doubles x." [x] ...)` as in Python, or how many arguments it takes |
| `lunula check file.lun` | Like pyflakes: undefined names and calls with a wrong number of arguments, found without running |
| `lunula fmt file.lun` | Like black, for whitespace: indentation and spacing |
| `(test expr expected)`, `lunula test --accept` | pytest-style files of tests, whose expected values the tool fills in for you |
| `lunula test [dir]` | Run `test_*.lun`, `*_test.lun` and `*-test.lun` files, like pytest |
| `lunula notebook file.lun --serve` | A notebook from a plain file: `;;` comments are markdown cells |
| `lunula nrepl` | An editor connection (Neovim with Conjure, Emacs with CIDER, VS Code with Calva) |
| `lunula build prog.lun out` | A standalone native executable |

## Where to go next

The tour, `docs/tutorial.html`, has a live REPL in every example: §1–5 cover the basics
in order, §9 implicit names, §10 runs, §11 state, §16 tools, §17 libraries.

- `docs/std.md`: the standard library built into the binary (json, fs, process, cli, http, csv, time and more), each imported as `(import "std/NAME" :as x)`.
