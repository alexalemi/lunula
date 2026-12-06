// Lunula cheat sheet: two pages, front and back. Build: typst compile --font-path docs/fonts docs/cheatsheet.typ (make docs/cheatsheet.pdf).
// Every ```lunula block is checked against the real binary by tests/guides.sh: `form ;; => value`.

// The colours, fonts and code colouring are the website's (site/assets/site.css, site/hl.lun).
#let ink = rgb("#10131a")
#let mute = rgb("#555b66")
#let rule = rgb("#d9dde3")
#let cell = rgb("#f5f7fa")
#let blue = rgb("#0b4f8a")
#let red = rgb("#c1121f")
#let wash = rgb("#e8f0f8")
#let green = rgb("#2f6b31")
#let violet = rgb("#6f3a96")

#set document(title: "Lunula cheat sheet", author: "Lunula", date: datetime(year: 2026, month: 12, day: 6))
#set page(paper: "us-letter", flipped: true, margin: (x: 0.38in, top: 0.1in, bottom: 0.3in), columns: 3,
  background: place(top, block(width: 100%, height: 0.46in, fill: wash, stroke: (bottom: 0.6pt + rule))))
#set columns(gutter: 0.22in)
#set text(font: "Go", size: 7.7pt, fill: ink, hyphenate: false)
#set par(leading: 0.4em, spacing: 0.5em, justify: false)
#set list(indent: 0pt, body-indent: 0.4em, spacing: 0.4em, marker: text(fill: blue)[•])

#let mono = "JetBrains Mono"
#show raw: set text(font: mono, size: 7.25pt, features: (calt: 0, liga: 0))
#show raw.where(block: false, lang: none): it => box(fill: cell, inset: (x: 1.5pt), outset: (y: 1.4pt), radius: 1.5pt, it)
// one line of code, coloured as the website colours it
#let forms = "def defn defmacro defmethod defpromote defc fn let if loop recur quote do cond case when when-not when-let if-let if-not match try catch raise import for doseq dotimes and or".split(" ")
#let token = regex("\s+|;.*|#?\"(\\\\.|[^\"\\\\])*\"|[()\[\]{}'`~@^]|[^\s()\[\]{}\";'`~@^]+")
#let colour(l) = par(hanging-indent: 2em, leading: 1.3pt, text(font: mono, l.matches(token).map(m => {
  let t = m.text
  let c = if t.starts-with(";") or t.match(regex("^[()\[\]{}]$")) != none { mute }
    else if t.starts-with("\"") or t.starts-with("#\"") { green }
    else if t.starts-with(":") or (t.starts-with("#") and t.len() > 1) { violet }
    else if t.match(regex("^[+-]?\d")) != none or t in ("true", "false", "nil") or t in forms { blue }
    else { ink }
  text(fill: c, t)
}).join()))
// a ```lunula block: each `;; => answer` shown as `→ answer`, at the right of its line, or
// under it when both don't fit
#let codeline(l) = {
  let i = l.position(";; =>")
  let nb(t) = t.replace(regex("  +"), m => m.text.replace(" ", "\u{a0}"))
  if i == none { return colour(nb(l)) }
  let code = colour(nb(l.slice(0, i).trim(at: end)))
  let ans = text(font: mono, text(fill: mute, "→ ") + text(fill: blue, l.slice(i + 5).trim()))
  layout(sz => {
    if measure(code).width + measure(ans).width + 6pt <= sz.width {
      grid(columns: (auto, 1fr), code, align(right, ans))
    } else { stack(spacing: 1.3pt, code, align(right, ans)) }
  })
}
#show raw.where(lang: "lunula").or(raw.where(lang: "lun")): it => block(width: 100%, breakable: false, fill: cell, inset: (x: 4pt, y: 3pt), radius: 3pt,
  stroke: 0.5pt + rule, above: 0.4em, below: 0.5em,
  text(size: 7pt, top-edge: 0.74em, bottom-edge: -0.2em, stack(spacing: 1.3pt, ..it.text.split("\n").map(codeline))))
// a list of names, each as code
#let names(s) = s.split(" ").map(n => raw(n)).join(" ")

#show heading.where(level: 1): it => block(above: 0.75em, below: 0.35em, width: 100%,
  stack(spacing: 2.2pt, text(size: 9.4pt, weight: 700, fill: blue, it.body), line(length: 100%, stroke: 0.6pt + rule)))
#show heading.where(level: 2): it => block(above: 0.6em, below: 0.3em, text(size: 7.4pt, weight: 700, fill: ink, it.body))

#let tbl(w: auto, ..rows) = block(breakable: false, table(
  columns: (w, 1fr), stroke: none, inset: (x: 2pt, y: 1.6pt),
  fill: (_, y) => if calc.odd(y) { cell } else { none },
  ..rows,
))
// the notebook's moon: a disc of radius 21, less a disc of radius 18 up and to the right (site/build.lun)
#let moon(h) = image(bytes("<svg xmlns='http://www.w3.org/2000/svg' viewBox='3 3 40 42'><path fill='" + blue.to-hex() + "' d='M24.73 3.012A21 21 0 1 0 42.204 34.47A18 18 0 1 1 24.73 3.012z'/></svg>"), format: "svg", height: h)
#let header(sub) = place(top, scope: "parent", float: true, clearance: 0.9em,
  block(width: 100%, height: 0.26in + 0.1in,
    grid(columns: (auto, auto, 1fr), rows: 0.26in, align: (left + horizon, left + horizon, right + horizon), column-gutter: (6pt, 10pt),
      moon(0.23in),
      text(size: 18pt, weight: 500, tracking: -0.4pt)[Lunula],
      text(size: 7.8pt, fill: mute, sub))))

// ═══════════════════════════════ FRONT ═══════════════════════════════
#header[A small, fast Lisp where every value is immutable · Clojure data, a Scheme kernel · *cheat sheet* 1/2]

= Running it
#tbl(
  [`lunula`], [the REPL],
  [`lunula f.lun a b`], [run a file's definitions, then `(main)`; `*args*` is `["a" "b"]`],
  [`lunula run f.lun`], [the same, for any file name],
  [`lunula eval '(+ 1 2)'`], [print a value (also `-e`); `lunula -` reads stdin],
  [`lunula build f.lun out`], [a native program, through C],
  [`lunula check f.lun`], [undefined names, wrong arity],
  [`lunula test [--accept]`], [run `*_test.lun`, `test_*.lun` files; fill in answers],
  [`lunula fmt [--check]`], [lay out source (whitespace only)],
  [`lunula notebook f.lun`], [`;;` prose + cells as a page (`--serve`)],
  [`lunula nrepl`], [nREPL for Conjure, CIDER, Calva],
  [`lunula update`], [install the latest Lunula],
  [`lunula help`], [the rest; `(doc name)` inside code],
)

= The REPL
Prompts are numbered. Nothing is reassigned: each prompt is a new top-level form, given names for what came before.
#tbl(
  [`*1 *2 *3`, `*e`], [the last three values; the last error],
  [`(In 3)`, `(Out 3)`], [what you typed at `3>`, and its value],
  [`,edit [N|name|file]`], [edit an input, a definition or a file in `$EDITOR`; runs when you quit],
  [`,time code`], [run it and say how long it took],
  [`,hist`, `,rerun 3 5`], [earlier inputs; run some again],
  [`,load f`, `,save f`], [load a file here; save this session's inputs],
  [`,who`, `,help`, `,quit`], [the names you defined; the commands; leave],
)
Tab completes names; ↑ recalls history (kept between sessions); Ctrl-A/E/K/U/W as in a shell; forms may span lines.

= Reading it
```lunula
[1 3.5 1e3 (* 99999999999 99999999999)] ;; => [1 3.5 1000.0 9999999999800000000001]
[(/ 6 3) (quot 7 2) (rem -7 2) (mod -7 2)] ;; => [2.0 3 -1 1]
["λx" (count "λx") #"raw \n"]              ;; => ["λx" 2 "raw \\n"]
[:key 'sym nil true [1 2] {:a 1} #{:s} '(1 2)] ;; => [:key sym nil true [1 2] {:a 1} #{:s} (1 2)]
[#point {:x 1} (type 1.5) (type "s")]      ;; => [#point {:x 1} :float :string]
```
- Integers never overflow; `/` gives a float. Strings count characters (UTF-8); a character is a 1-char string.
- Eight special forms: `quote if let fn def defmacro loop recur`; the rest are macros and functions. Only `nil` and `false` are false.
- Maps print in hash order. Commas are whitespace; `;` starts a comment.

#block(breakable: false)[
= Functions and names
```lunula
(defn sq "Squares." [x] (* x x))
(defn hyp ([a] (hyp a a)) ([a b] (+ (sq a) (sq b))))
[(hyp 3) (hyp 3 4)]                          ;; => [18 25]
((fn [x & more] [x more]) 1 2 3)             ;; => [1 [2 3]]
(let [[a & r] [1 2 3] {:keys [k]} {:k 9}] [a r k]) ;; => [1 [2 3] 9]
(->> [1 2 3] (map inc) (reduce + 0))         ;; => 9
[((comp inc inc) 1) ((partial + 10) 1)]      ;; => [3 11]
```
`(doc sq)` shows the docstring. A global can be named before it is defined. Also `->`, `juxt`, `fnil`.]

= Choosing
```lunula
(cond (< 1 0) :neg (= 1 1) :one :else :other) ;; => :one
(case 2 1 :a 2 :b :default)                   ;; => :b
(defn area [s]
  (match s
    #circle r          (* 3 r r)
    #rect {:w w :h h}  (* w h)
    [x y]              (* x y)
    _                  :unknown))
(map area [#circle 2 #rect {:w 2 :h 3} [4 5] :x]) ;; => [12 6 20 :unknown]
```
Also #names("if when when-not if-let when-let and or not").

= Repeating
`recur` and a function calling itself in tail position are jumps:
```lunula
(loop [i 0 acc []] (if (< i 4) (recur (inc i) (conj acc i)) acc)) ;; => [0 1 2 3]
((fn again [n] (if (> n 9) n (again (* n 2)))) 1) ;; => 16
(reduce + 0 (range 101))                      ;; => 5050
(for [x (range 4) :when (odd? x) y [:a :b]] [x y]) ;; => [[1 :a] [1 :b] [3 :a] [3 :b]]
(with-out-str (doseq [x [1 2]] (*print* x)))  ;; => "12"
```
`reduce` always takes a start value; `for` takes `:let` and `:when`.


= Collections
"Changing" a vector, map or set gives a new one; one nothing else holds is updated in place, so this is fast.
```lunula
(def v [10 20 30])
[(v 1) (get v 9 :none) (last v)]              ;; => [20 :none 30]
[(conj v 40) (assoc v 0 :x) (slice v 1)]      ;; => [[10 20 30 40] [:x 20 30] [20 30]]
```
```lunula
(def m {:a 1 :b {:c 2}})
[(m :a) (:a m) (get m :z 0) (get-in m [:b :c])] ;; => [1 1 0 2]
(assoc m :d 4)             ;; => {:a 1 :b {:c 2} :d 4}
(dissoc m :b)              ;; => {:a 1}
(update m :a inc)          ;; => {:a 2 :b {:c 2}}
(update-in m [:b :c] + 10) ;; => {:a 1 :b {:c 12}}
(assoc-in {} [:x :y] 1)    ;; => {:x {:y 1}}
```
```lunula
(merge {:a 1} {:b 2})      ;; => {:a 1 :b 2}
(into {} [[:a 1] [:b 2]])  ;; => {:a 1 :b 2}
(zipmap [:a :b] [1 2])     ;; => {:a 1 :b 2}
(into {} (filter (fn [[k v]] (odd? v)) {:a 1 :b 2})) ;; => {:a 1}
```
```lunula
(def s #{1 2})
[(s 2) (s 9) (conj s 3) (disj s 1)]      ;; => [2 nil #{1 2 3} #{2}]
[(union s #{3}) (difference s #{2})]     ;; => [#{1 2 3} #{1}]
```
A map is walked as `[k v]` entries. Also #names("keys vals select-keys contains? intersection subset? set count empty? first rest nth"). `conj` on a list appends at the end; `rest` of a vector shares it.

#block(breakable: false)[
= Sequence functions
```lunula
(map + [1 2] [10 20])              ;; => [11 22]
(filter odd? (range 10))           ;; => [1 3 5 7 9]
(remove odd? (range 6))            ;; => [0 2 4]
(mapcat (fn [x] [x x]) [1 2])      ;; => [1 1 2 2]
(sort-by - [3 1 2])                ;; => [3 2 1]
(group-by odd? [1 2 3])            ;; => {true [1 3] false [2]}
(frequencies "abca")               ;; => {"a" 2 "b" 1 "c" 1}
(partition 2 [1 2 3 4 5])          ;; => [[1 2] [3 4]]
(partition-by odd? [1 3 2 4 5])    ;; => [[1 3] [2 4] [5]]
[(some even? [1 4]) (every? odd? [1 3])] ;; => [true true]
```
On collections these give vectors. Also #names("take drop take-while drop-while keep map-indexed sort reverse interleave flatten partition-all min-key max-key").]

= Sequences worked out as they are read
#names("(range) iterate cycle repeat lazy-cons generate") give a `:seq`; `map`/`filter` of one give another; `take`, `first`, `nth`, `some` read it.
```lunula
(take 5 (range))                          ;; => [0 1 2 3 4]
(take 4 (iterate (fn [x] (* 2 x)) 1))     ;; => [1 2 4 8]
(first (filter (fn [x] (> x 99)) (map (fn [x] (* x x)) (range)))) ;; => 100
(defn fibs [a b] (lazy-cons a (fibs b (+ a b))))
(take 6 (fibs 0 1))                       ;; => [0 1 1 2 3 5]
```
`(range a b)` is a plain vector. `(count (range))` raises: it never ends.

= Strings
```lunula
(str "a" 1 :k)                       ;; => "a1:k"
[(subs "hello" 1 3) (get "héllo" 1)] ;; => ["el" "é"]
(str/split "a,b,c" ",")              ;; => ["a" "b" "c"]
(str/join "-" [1 2])                 ;; => "1-2"
(format "%d-%s %.2f" 3 "x" 1.5)      ;; => "3-x 1.50"
[(parse-long "42") (pr-str "s") (read-string "(1)")] ;; => [42 "\"s\"" (1)]
```
`str/`: #names("trim upper-case lower-case replace starts-with? ends-with? includes? index-of split-lines blank?")

== Patterns are PEGs, not regexes
```lunula
(peg-match '(any (+ (<- :d+) 1)) "a1b22")    ;; => ["1" "22"]
(peg-replace-all '(some :s) " " "a  b \n c") ;; => "a b c"
[(peg-find :d "ab3") (peg-find-all "an" "banana")] ;; => [2 [1 3]]
```
`(<- p)` captures; `*` is a sequence, `+` a choice, `any`/`some` repeat; `:d :a :s :w` are classes, `:d+` one or more.

// ═══════════════════════════════ BACK ═══════════════════════════════
#pagebreak()
#header[Nothing changes · names in earmuffs · asking the caller · *cheat sheet* 2/2]

= Nothing changes
Values never change, and neither do names: no `set!`, no atoms. `recur` rebinds a `loop`'s names for its next step.
- *Rebind* with `let`; *carry* values through `loop`/`recur`; *update* with `assoc`/`update` (in place when nothing else holds the value, so no transients).
- *State while code runs* is `hold`: its body gets a name to `swap!`, `reset!` and read with `@`.
```lunula
(hold 0 (fn [*n*] (swap! *n* inc) (swap! *n* + 10) @*n*)) ;; => 11
(def fast-sq (memoize (fn [x] (* x x))))
(fast-sq 9)                                  ;; => 81
```
`memoize` keeps a value only when working it out asked nothing of the code around it (no I/O).

= Errors
`raise` any value; `catch` takes a *pattern*. Built-in errors are maps with `:error` and `:message`.
```lunula
(try (nth [1 2] 5) (catch {:error k} k))     ;; => :range
(try (raise {:error :funds :need 10})
  (catch {:error :funds :need n} n)
  (catch e :other))                          ;; => 10
(try (+ 1 :a) (catch e (e :message)))        ;; => "+: not a number: :a"
(ensure {:x :int :tags [:keyword]} {:x 1 :tags [:a]}) ;; => {:x 1 :tags [:a]}
(try (ensure {:x :int} {:x "1"}) (catch e (e :path))) ;; => [:x]
```
Kinds: #names(":type :range :arity :syntax :invalid :undefined"). No `finally`. `ensure` checks a shape.

= Names in earmuffs are implicit arguments
A function that uses `*x*`, or calls one that does, takes it as a hidden argument, and every call passes the caller's. Lexical, not dynamic: bind it with `let`.
```lunula
(defn price [n] (* n *rate*))
(defn total [xs] (reduce + 0 (map price xs)))
[(let [*rate* 3] (total [1 2])) (let [*rate* 10] (total [1 2]))] ;; => [9 30]
```
`(doc total)` says `passed for you: *rate*`. Redefining `price` recompiles its callers when what it needs changes.

= Macros
A name a macro writes is its own, apart from any name in the code it is given; `(capture 'it)` is one that code sees.
```lunula
(defmacro my-or [a b] `(let [x ~a] (if x x ~b)))
(let [x 5] (my-or nil x))                     ;; => 5
(defmacro aif [c a b]
  `(let [~(capture 'it) ~c] (if ~(capture 'it) ~a ~b)))
(aif (+ 2 3) (* it 2) 0)                      ;; => 10
```

#block(breakable: false)[
= I/O: names the host gives
Nothing reaches the outside on its own: the host gives these to a file's top level and to `main`; a test or an embedding app can give others.
#tbl(w: 1fr,
  [`(*println* x ...)`, `*print*`], [print; `with-out-str` keeps it],
  [`(*slurp* p)`, `(*spit* p s)`], [read, write a file (`:append true`)],
  [`*args*`, `(*getenv* "HOME")`], [the command line; the environment],
  [`(*sh* ["ls" "-l"] opts)`], [run a program: `{:exit :out :err}`],
  [`(*now*)`, `(*sleep* ms)`, `(*rand*)`], [the clock, a pause, a random float],
  [`*stat* *list-dir* *mkdir* *rm*`], [files (`std/fs` builds on them)],
  [`(*exit* 2)`], [end the program],
)]
```lunula
(defn config [] (str/trim (*slurp* "/etc/app.conf")))
(let [*slurp* (fn [path] " debug=1\n")] (config)) ;; => "debug=1"
(with-out-str (*println* "hi") (*print* 1))      ;; => "hi\n1"
```

= A whole program
```lun
;; count.lun   run: lunula count.lun a.txt b.txt
(defn lines [path] (count (str/split-lines (*slurp* path))))
(defn main []
  (doseq [path *args*]
    (*println* (lines path) path)))
```
Definitions run first, then `main`; `(*exit* 1)` ends early with a status.


= Asking the caller: runs
Early exit, generators, search and state are one feature. Code *asks* through a name in earmuffs; the function around it *answers*, and may resume the code once, many times, or never.
```lunula
(escape (fn [*return*]
  (reduce (fn [a x] (if (> a 10) (*return* a) (+ a x))) 0 (range 100)))) ;; => 15
(defn odds [n] (doseq [i (range n)] (when (odd? i) (*yield* i))))
(yields (fn [*yield*] (odds 6)))              ;; => [1 3 5]
(take 2 (generate (fn [*yield*] (odds 99))))  ;; => [1 3]
(all-results (fn [*choose*]
  (let [a (*choose* [1 2 3]) b (*choose* [1 2 3])]
    (if (= 4 (+ a b)) [a b] (*choose* [])))))  ;; => [[1 3] [2 2] [3 1]]
(defn greet [] (str "Hello, " (*ask* :name)))
(let [*ask* {:name "Ada"}] (greet))           ;; => "Hello, Ada"
```
The pairs: `*return*` and `escape`; `*yield*` and `yields` or `generate` (as read); `*choose*` and `all-results` or `first-result`; `hold` for state. `(run f)` is the form under them all.

#block(breakable: false)[
= Tags and generic functions
A tag marks a value: `#point {:x 1}`. `defmethod` chooses by the kinds of *all* the arguments (a tag, else `type`).
```lunula
(defmethod perimeter [#circle r] (* 6 r))
(defmethod perimeter [#rect {:w w :h h}] (* 2 (+ w h)))
(map perimeter [#circle 2 #rect {:w 2 :h 3}]) ;; => [12 10]
(defmethod size [:string s] (count s))
(defmethod size [:vector v] (count v))
[(size "abc") (size [1 2])]                   ;; => [3 2]
(defmethod + [#v2 [a b] #v2 [c d]] #v2 [(+ a c) (+ b d)])
(+ #v2 [1 2] #v2 [3 4])                       ;; => #v2 [4 6]
```
`derive` and `isa?` relate kinds; `defpromote` converts mixed arguments. The built-in `+ - * / <` use methods only where they would otherwise raise.]

= Libraries and tests
```lunula
(import "std/json" :as json)
(json/parse "{\"a\": [1, 2]}")                ;; => {"a" [1 2]}
```
- `(import "lib.lun" :as m :sha256 "…")`: a file under the prefix `m/`, pinned (`lunula hash lib.lun`).
- Built in: `std/`#names("json fs process cli http csv base64 comb heap ratio html time").
- `(test expr expected)` in a `*_test.lun` file; `(test expr)` gets its answer from `lunula test --accept`; `(raises :range)` expects an error.

= Speed and the machine
- `lunula build prog.lun out`: a native program; functions become C, and all-int ones plain C.
- `(native f)` compiles one function in process; `defc` binds C from a prototype string.
- `(freeze v)`, `(thaw b)`: any value as bytes, paused runs too.

= Embedding in C
`lunula.h`: `vm = ln_open()`, and every call takes `vm`: `ln_eval(vm, src, len, &out)`, `ln_call_global(vm, "main", args, n, &out)`. `ln_defop(vm, "name", n, fn, data)` answers `*name*`: the app decides what I/O a program may do.

= Coming from Clojure
#tbl(
  [`atom`, `set!`, `binding`], [`hold`; `let`; names in earmuffs],
  [`println`, `slurp`], [`*println*`, `*slurp*`],
  [`throw`, `ex-info`], [`raise` anything; `catch` a pattern],
  [`defrecord`, `defprotocol`], [tags, `defmethod`, `match`],
  [regexes], [PEGs; `#"..."` is a raw string],
  [`(reduce f coll)`], [`(reduce f init coll)`],
  [`seq`, `lazy-seq`], [not needed; `lazy-cons`],
  [`subvec`, `long`, `float`], [`slice`, `int`, `double`],
  [`ns`, `require`], [`(import "…" :as p)`],
)
= Editors
- *Neovim* (`make install`): Conjure evaluates through `lunula nrepl`; `:LunulaFmt` lays out; `<localleader>tj` marks tests ✓/✗.
- *Emacs* (CIDER), *VS Code* (Calva): `lunula nrepl`.
