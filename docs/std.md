# The standard library

The standard library is a set of Lunula files compiled into the binary. Import one under a prefix of your choosing:

```clojure
(import "std/json" :as json)
(json/parse "{\"a\": [1, 2]}")   ; {"a" [1 2]}
```

Every top-level name of the library gets your prefix, so `json/parse` cannot clash with your own `parse`. The
sources are in `lib/std/`; each starts with a summary, and each function has a comment above it. The tests in
`tests/std/` show every function at work. Run them with `lunula test tests/std`.

For I/O the libraries use the names the host gives: `(*stat* p)`, `(*sh* argv opts)`, `(*slurp* p)`. They are
implicit arguments, so no call writes them. A test can answer them itself, with
`(let [*stat* (fn [p] ...)] ...)`, and an embedding app decides what a program may touch.

| Library | What it is |
|---|---|
| [std/json](#stdjson) | JSON parse and write |
| [std/fs](#stdfs) | files, directories, paths and globs |
| [std/process](#stdprocess) | run programs: `shell`, `sh`, `out` |
| [std/cli](#stdcli) | command-line options, help text and subcommands |
| [std/http](#stdhttp) | an HTTP server with a router, and a client through curl |
| [std/csv](#stdcsv) | CSV read and write |
| [std/base64](#stdbase64) | Base64 encode and decode |
| [std/comb](#stdcomb) | Permutations, combinations, subsets |
| [std/heap](#stdheap) | A priority queue |
| [std/ratio](#stdratio) | Exact fractions, as numbers |
| [std/html](#stdhtml) | HTML from hiccup-style data |
| [std/time](#stdtime) | UTC dates, ISO 8601, strftime-style formatting |

## std/json

- `(parse s)` and `(parse s {:keywordize true})`:
  - Objects become maps, arrays vectors, and `null` becomes `nil`.
  - Integers stay integers; a number with a fraction or exponent is a float.
  - `\uXXXX` escapes, surrogate pairs included, become UTF-8.
  - Errors raise `{:error :json}` with the line and column.
- `(write x)` and `(write x {:pretty true})`:
  - Keyword keys lose their colon.
  - Vectors, lists and sets become arrays.
  - Control characters are escaped; NaN and infinities raise an error.
- `encode` and `decode` are other names for `write` and `parse`.
- `read-file` and `write-file` read and write JSON files.

On a 1 MB document, parsing and writing each take a little over 100 ms.

```clojure
(json/parse "{\"a\": {\"b\": [1, null]}}" {:keywordize true})   ; {:a {:b [1 nil]}}
(json/write {:a [1 nil true]})                                    ; "{\"a\":[1,null,true]}"
```

## std/fs

Modelled on `babashka.fs`. Paths are strings.

- Paths: `join`, `parent`, `file-name`, `extension`, `strip-ext`, `split-ext`, `components`, `normalize`, `absolute`, `absolute?`, `relativize`, `expand-home`, `cwd`, `home`.
- Questions: `exists?`, `file?`, `dir?`, `size`, `mtime` (seconds), `mode`, `executable?`, `newer?`.
- Listing:
  - `list-dir` gives full paths, sorted.
  - `walk` gives everything under a directory, depth first; `file-seq` also includes the root.
  - `glob` and `match?` take patterns with `*`, `?`, `**`, `{a,b}` and `[abc]`.
- Changes: `create-dir`, `create-dirs` (like `mkdir -p`), `delete`, `delete-if-exists`, `delete-tree`, `copy` (pass `{:replace true}` to overwrite), `copy-tree`, `move`.
- Contents: `read-lines`, `write-lines`, `read-all`, `write-all`, `append`.
- Temporary files: `temp-dir`, `create-temp-dir`, `create-temp-file`, and `(with-temp-dir [d] body...)`, which deletes the directory when the body ends.
- `which` finds a program on `PATH`.

```clojure
(fs/glob "src" "**/*.lun")
(fs/with-temp-dir [d]
  (fs/write-lines (fs/join d "a.txt") ["one" "two"])
  (fs/read-lines (fs/join d "a.txt")))
```

The host's `*stat*` follows symbolic links, so a link looks like its target.

## std/process

Modelled on `babashka.process`.

A command is one of:
- a single string, split into words the way a shell would, with quotes and backslashes but no pipes or variables;
- a string followed by more arguments, which are used as they are;
- an argv vector.

A leading map holds options: `:dir`, `:in`, and `:env` (added to the environment).

- `(sh ...)` gives `{:exit :out :err :cmd}` and never raises.
- `(shell ...)` prints the program's output and raises `{:error :process}` on a non-zero exit. `{:out :string}` keeps the output in the result instead; `{:continue true}` does not raise.
- `(out ...)` gives the trimmed stdout and raises on failure. `(lines ...)` gives the lines.
- `(ok? ...)` says whether the program exited 0.
- `check` (a result that failed raises), `tokenize` and `escape` (quote a string for `sh -c`) are there too.

```clojure
(p/shell "git status --short")
(p/out "git rev-parse HEAD")
(p/sh {:dir "/tmp" :in "hi"} "cat")
```

The program's output is printed when it finishes, not as it runs.

## std/cli

Modelled on `babashka.cli`. `(parse-args args spec)` gives `{:opts {...} :args [...]}`.

It understands:
- `--key value` and `--key=value`;
- `--flag`, and `--no-flag` for false;
- `-k value` and `-kvalue`;
- `-abc`, several short flags at once;
- `--`, which ends the options.

The spec maps each option to a map of:
- `:coerce`: `:long`, `:double`, `:boolean`, `:keyword`, `:symbol`, or `[:long]` to collect repeats;
- `:alias`: the short name, such as `:p`;
- `:default`, `:require`, `:validate`, `:desc`, and `:ref` (the value's name in help).

`{:restrict true}` rejects unknown options. `{:args->opts [:file]}` names positional arguments.

- `(parse-opts args spec)` gives just the options map.
- `(help spec)` formats the options as aligned help text. Give the spec as a vector of pairs to keep its order.
- `(dispatch table args)` runs subcommands. `table` holds entries like `{:cmds ["remote" "add"] :fn f :spec {...} :desc "..."}`. `(commands table)` lists them with their `:desc`, one a line, for help text.

```clojure
(def spec {:port {:coerce :long :default 80 :alias :p :desc "port to listen on"}})
(cli/parse-args ["-p" "8080" "file.txt"] spec)   ; {:opts {:port 8080} :args ["file.txt"]}
```

## std/http

The server:
- `(serve handler {:port 8080})` serves on `127.0.0.1`.
- `(router [[:get "/users/:id" h] [:any "/files/*path" h2]])` matches routes. A matching route adds `:params` to the request. No match answers 404, and a wrong method 405.
- A request is `{:method :uri :path :query-string :query :headers :body}`.
- A handler answers a response map or a string. Response helpers: `response`, `html`, `text`, `json`, `redirect`, `not-found`, `bad-request`.
- `(files root)` serves static files.
- `(request "/users/7?x=1")` makes a request map (a `:get`; a second argument gives another method), so a handler can be tested by calling it: `((router routes) (request "/users/7"))`.
- Also: `url-encode`, `url-decode`, `parse-query`, `query-string`, `mime-type`.

The client is `get`, `post`, `put`, `patch`, `delete`, `head` and `send`. It takes the options `:headers`, `:query`, `:body`, `:timeout`, `:follow` and `:throw`, and gives `{:status :headers :body}` with lower-case header names. It raises `{:error :http}` for a status of 400 or more unless `{:throw false}`. It runs `curl`.

```clojure
(http/serve (http/router [[:get "/hello/:name" (fn [req] (http/text (str "hello " ((req :params) :name))))]]) {:port 8080})
(http/get "http://127.0.0.1:8080/hello/moon")   ; {:status 200 :headers {...} :body "hello moon"}
```

A response sends all of its headers, so `redirect` and cookies work. The server answers one request at a time.

## std/csv

RFC 4180 CSV.

- `(read s)` gives a vector of rows of strings. Quoted fields may hold separators, `""` and line breaks. Lines may end in CRLF.
- `(read-maps s {:keywordize true})` uses the header row as keys.
- `(write rows)` and `(write-maps maps {:columns [...]})` write CSV, quoting only where needed.
- Options: `:separator`, `:quote`, and `:newline` (for write).

## std/base64

- `(encode s)` and `(encode s {:url true})`. The URL alphabet has no padding.
- `(decode s)` accepts either alphabet, with or without padding, and gives any bytes back as a string.

## std/comb

Every way to choose from a collection, as a vector of vectors, in order.

- `(permutations c)`, `(combinations c k)` (the `k`-item choices, keeping order), `(subsets c)`.
- All are made at once: there are n! permutations, so keep n small. To stop at the first choice that fits, ask with
  `*choose*` under `first-result` instead.

```clojure
(import "std/comb" :as comb)
[(comb/permutations [1 2 3]) (comb/combinations [1 2 3] 2) (comb/subsets [1 2])]
; [[[1 2 3] [1 3 2] [2 1 3] [2 3 1] [3 1 2] [3 2 1]] [[1 2] [1 3] [2 3]] [[] [1] [2] [1 2]]]
```

## std/heap

A priority queue, smallest priority first: a binary heap in a vector of `[priority item]`, so `[]` is the empty heap
and `count` and `empty?` work. Priorities are compared with `compare`.

- `(push h p x)` adds `x` at priority `p`; `(peek h)` is `[p x]` for the smallest `p`, or nil; `(pop h)` drops it.
- `push` and `pop` take O(log n) and change the vector in place when nothing else holds it.

```clojure
(import "std/heap" :as heap)
(def h (-> [] (heap/push 3 :c) (heap/push 1 :a) (heap/push 2 :b)))
[(heap/peek h) (heap/peek (heap/pop h)) (count h)]   ; [[1 :a] [2 :b] 3]
```

## std/ratio

Exact fractions that `+ - * / <` and the math functions take, through their methods (generic functions: see
`defmethod`). A ratio is `#ratio [n d]` in lowest terms with `d > 1`, so `=` compares them by value; a whole one is an
int. An int meeting a ratio becomes one; a ratio meeting a float becomes a float, and the float functions (`sqrt`,
`sin`...) take it as the float it is near. Terms are ints, of any size.

- `(ratio n d)`, `(numerator x)`, `(denominator x)`, `(ratio? x)`; `(rationalize x)` gives the exact ratio of a float.
- `floor`, `ceil`, `round`, `int` and `pow` (to an integer power) stay exact. `number?` is false of a ratio;
  `(isa? :ratio :number)` is true. `sort` orders by `compare`, which is not numeric for ratios: `(sort < xs)`.

```clojure
(import "std/ratio" :as q)
(reduce + 0 (map (fn [i] (q/ratio 1 i)) (range 1 5)))   ; #ratio [25 12]
[(+ (q/ratio 1 2) 1) (* (q/ratio 1 2) 0.5) (q/ratio 6 3)] ; [#ratio [3 2] 0.25 2]
```

## std/html

Hiccup-style data to an HTML string, with escaping.

- `(html [:ul#id.cls [:li {:class ["a" "b"]} "x"]])` makes HTML. Tags may carry `#id` and `.class`.
- In attributes, `true` makes a bare attribute and `nil` or `false` leaves it out. `:class` may be a vector and `:style` a map.
- Sequences and `nil` children are flattened. `(raw s)` inserts HTML as it is.
- `escape` escapes text, and `(document head body)` makes a whole page with its DOCTYPE.

## std/time

Instants are milliseconds since 1970, in UTC.

- `now` and `since` read the host clock.
- `(date ms)` gives `{:year :month :day :hour :minute :second :millis :weekday :yday}`, and `instant` goes back.
- `(iso ms)` and `(parse-iso s)` handle ISO 8601, with `Z` or an offset.
- `(format ms "%Y-%m-%d %H:%M")` uses strftime-style patterns.
- `(plus ms n unit)` adds time. Units are `:ms`, `:seconds`, `:minutes`, `:hours`, `:days`, `:weeks`, `:months` and `:years`.
- `(duration ms)` formats a span for people.
- `leap-year?` and `days-in-month` answer calendar questions.

There is no time-zone database.
