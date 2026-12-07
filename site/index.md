<div class="hero">
{{mark}}
<h1>Lunula</h1>
<p>A small Lisp in one C file. Values never change, everything else a program does is a question its caller answers, and a paused program is a value you can keep.</p>
</div>

```lunula repl
(map inc [1 2 3])
(pow 2 100)
(all-results (fn [*flip*] [(*flip* [:heads :tails]) (*flip* [:heads :tails])]))
;try (= (fn [x] (+ x 1)) (fn [y] (+ y 1)))
```

<p class="repl-note">This is the real interpreter, compiled to WebAssembly and running in your browser (about 1 MB, fetched the first time you run something). Enter runs; Shift+Enter adds a line.</p>

<ul class="three">
<li><strong>Nothing changes.</strong> <span>Values are immutable and there is no assignment. A function's result depends on its arguments and on nothing else.</span></li>
<li><strong>To do anything else, ask.</strong> <span>Printing, reading a file, keeping state, leaving early: the code asks, and the code that called it answers.</span></li>
<li><strong>Speed is invisible.</strong> <span>An update in place, a function compiled to C, a built executable: each gives the values the plain interpreter gives.</span></li>
</ul>

## Install

```sh
curl -fsSL https://alexalemi.com/lunula/install.sh | sh
```

That downloads the source, builds it and puts `lunula` in `~/.local/bin`. It needs a C compiler (zig, clang or gcc) and `make`, and takes about ten seconds. [Install](install.html) has the details and the other ways.

## What it's for

Lunula is for the jobs a small language does well: scripts and command-line tools, glue, parsing and data munging, and a scripting language inside a C program. It is one C file with no dependencies beyond libc, it starts in a few milliseconds, and its standard library (JSON, files, processes, an HTTP server, command-line options and more) is built into the binary. `lunula build` turns a script into an executable.

Its data is Clojure's: vectors, maps, sets and keywords, with `let`, destructuring and `->>` pipelines. What it does with them is its own. There are no variables to assign and no objects that change, so a program is values and functions all the way down. That is what makes the rest possible: a function, or a program stopped halfway, can be compared, hashed, written to a file and started again somewhere else.

It is also an experiment. Lunula was designed and written by Claude, an AI model, with a person giving direction. It is new (work began in December 2026) and it will change. It is tested hard, but nobody has depended on it yet. [How it's made](made.html) says more.

## A taste

Every example on this site ran when the site was built, and runs again here if you press Run. You can edit them.

**Nothing changes.** "Adding" to a map gives a new map. The old one is still there:

```lunula
(def moon {:name "Luna" :phases [:new :waxing :full :waning]})
(def bigger (assoc moon :radius-km 1737.4))
[(count moon) (count bigger) (update moon :phases count)]
```

**To do anything else, ask.** A name in earmuffs, like `*println*`, is an argument that every call passes along for you. Whoever calls the function decides what the name means. Here the same function prints to the page, and then to a string:

```lunula
(defn report [x] (*println* "the value is" x) x)
[(report 42) (with-out-str (report 7))]
```

Some questions want more than an answer. `*yield*` hands a value to the caller and waits; `*return*` leaves at once; `*choose*` asks for one of several values, and `all-results` answers by running the rest of the program once for each:

```lunula
(defn squares [n] (doseq [i (range n)] (*yield* (* i i))))
(defn first-over [limit xs] (doseq [x xs] (when (> x limit) (*return* x))))
[(yields (fn [*yield*] (squares 6)))
 (escape (fn [*return*] (first-over 10 [3 8 21 34])))
 (all-results (fn [*choose*]
   (let [a (*choose* [1 2 3]) b (*choose* [1 2 3])]
     (if (= 4 (+ a b)) [a b] (*choose* [])))))]
```

All three are a few lines over one function, `run`, which gives a program a way to ask and gives its caller the rest of the program when it does.

**A paused program is a value.** Here the caller does not answer the question. It freezes the rest of the program into bytes instead. Later, in this process or another one, the bytes are thawed and the program carries on, as many times as you like:

```lunula
(def frozen
  ((run (fn [ask] (str "Hello, " (ask "name?") "!")))
   identity
   (fn [rest-of-program question] (freeze rest-of-program))))
(defn finish [r] (r identity (fn [k q] :asked-again)))
[(count frozen)
 (finish ((thaw frozen) "Ada"))
 (finish ((thaw frozen) "Grace"))]
```

**Identity comes from content.** Two functions with the same code and the same captured values are equal, and have the same SHA-256 digest on every machine:

```lunula
(defn adder [n] (fn [x] (+ x n)))
[(= (adder 1) (adder 1)) (= (adder 1) (adder 2)) (subs (digest (adder 1)) 0 16)]
```

**Patterns are data.** There are no regular expressions. A [parsing expression grammar](peg.html) is a quoted form, and it can match nested structure:

```lunula
(peg-match '{:main (* :pair (any (* "," :pair)))
             :pair (group (* (<- :w+) "=" (number :d+)))}
           "a=1,b=22,c=333")
```

**Integers do not overflow**, and macros are hygienic:

```lunula
(defmacro swap-if [c a b] `(let [t ~c] (if t [~b ~a] [~a ~b])))
(let [t :mine] [(reduce * 1 (range 1 26)) (swap-if true t :other)])
```

**Error messages are friendly.** Misspell a name, and Lunula shows you the line and suggests the name you meant:

```lunula error
(fliter odd? [1 2 3])
```

## Where next

- The [tutorial](tutorial.html) starts from nothing and ends with paused programs, with a live example at every step.
- If you know another language, start from what you know: [Clojure](from-clojure.html), [Python](from-python.html), [Scheme](from-scheme.html) or [Janet](from-janet.html).
- The [playground](playground.html) is a page to write code in. The [cheat sheet](cheatsheet.html) is the language on two sides of paper.
- To use it for real work: [scripts and the REPL](scripting.html), [tests](testing.html), [parsing with PEGs](peg.html), [libraries](libraries.html), [standalone binaries](binaries.html), and [embedding it in a C program](embedding.html).
