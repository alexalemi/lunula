# Lunula

A small, embeddable, fast Lisp where every value is immutable. It is one C file.

- **Values never change, and neither do names.** `let` binds, `loop`/`recur` (or a function calling itself in tail position) carries a value through time without using stack, and `(conj v 1)` updates `v` in place when nothing else holds it, through reference counting and uniqueness. There is no assignment.
- **Runs.** Generators, early exit and search are one feature: `(run f)` gives `f` a way to ask, and its caller the rest of `f` as a continuation it can resume once, twice or never. Over it, each common use is a name in earmuffs and the function that answers it: `*return*`/`escape`, `*yield*`/`yields`, `*choose*`/`all-results` and `first-result`, and `hold` for state. A paused program is a value. The outside world is names the host gives, such as `*println*`, `*slurp*` and `*getenv*`: the host is the outermost answer, and a function that uses one is passed it for you, so `doc` shows which of them a function uses.
- **State is kept by the code around it.** `(hold v (fn [*st*] body))` keeps a value that body reads with `@*st*` and replaces with `swap!`; a name in earmuffs is passed for you to the functions that use it. There are no refs and no global state: `hold` is a piece like `escape`, and the state lasts as long as its function runs.
- **PEGs** instead of regular expressions, **tagged data** with optional structural contracts, **generic functions** (`defmethod`: methods chosen by the kinds of all the arguments, the built-in arithmetic included), and **identity by content** (`digest`).
- **Native code and C:**
  - `native` compiles a function, and those it calls, in process.
  - Compiled functions of ints also become plain C with no frames (the fast tier): `fib` takes under 3× C's time.
  - `lunula build` builds a program.
  - `defc` calls C from a prototype.
- **Eight special forms:** `quote if let fn def defmacro loop recur`. Everything else is a macro or a function.
- **Hygienic `defmacro`:** macros are functions on plain lists, and a name a macro writes is still its own: it
  neither takes nor is taken by a local of the code that uses it. `(capture 'it)` says otherwise on purpose.

## Build and run

```sh
make lunula          # ./lunula, built with zig cc; make lunula CC=clang (or CC=gcc) uses another C compiler
make test            # the full suite (ASan, fuzzers, native code; about 6 minutes)
make install         # ~/.local/bin/lunula, the runtime for lunula build, and the Neovim files (PREFIX=... to change)

lunula               # the REPL
lunula file.lun      # run a file
lunula eval '(+ 1 2)'   # run a string (also -e)
lunula check file.lun   # undefined names and wrong numbers of arguments, without running
lunula build file.lun out   # compile to a native program
lunula help          # every subcommand and environment variable
```

**The REPL** numbers its prompts (`3>`). `*1 *2 *3` are the last three results and `*e` the last error, as in
Clojure; `(In 3)` is what you typed at `3>` and `(Out 3)` its value, as in IPython. Nothing changes: each prompt is a
new top-level form, and the REPL gives it these names as they are then. Up and down go through earlier inputs (kept
between sessions in `~/.local/state/lunula/history`), tab completes a name. The editor colours code as you type and
shows the partner of the bracket at the cursor (in red when the kinds differ). A form can run over several lines: Enter
runs a complete form and otherwise opens a new line indented to the bracket it is in, with the closers still needed shown
dimly after the text; Alt-Enter runs the form with them added. `NO_COLOR` turns colours off.
Commands start with a comma, as in Racket and Guile:

| | |
|---|---|
| `,edit [N\|NAME\|FILE]` | Edit in `$VISUAL`/`$EDITOR`, as IPython's `%edit`: input N, the last input, a file (made if missing), or the definition of NAME (typed here, or in the file it came from, opened at its line). It runs when the editor quits. |
| `,time CODE` | Run CODE and say how long it took. |
| `,hist [N]`, `,rerun N ...` | The last inputs, numbered; run some again. |
| `,load FILE`, `,save FILE` | Run a file's definitions here; write the session's inputs to a file. |
| `,who`, `,help`, `,quit` | The names defined here; the commands; leave. |

## Tools

| | |
|---|---|
| `lunula nrepl [port]` | An nREPL server for Conjure, CIDER or Calva. It writes `.nrepl-port`. |
| `lunula test [--accept\|--accept-all] [PATH ...]` | The tests: every `*_test.lun`, `*-test.lun` and `test_*.lun` under `tests/` (or the files and folders given), each in its own process, with `file:line`, expected and got for every failure. `--accept` fills in tests that have no expected value; `--accept-all` also replaces wrong ones. |
| `(test expr expected)` | A test (the only kind): checks a value against an expression, or against its printed form; `(test expr)` has its answer filled in by `lunula test --accept`; an expected error is `(raises :kind)`. |
| `lunula notebook file.lun -o out.html` | A notebook: `;;` prose and code cells, in a page with a REPL in the notebook's environment. `lunula notebook file.lun --serve [port]` serves it live and rebuilds it on save (see [docs/notebook.md](docs/notebook.md)). |
| `lunula update` | Installs the latest Lunula over this one, unless what is installed was built from newer or changed source. `--check` only says whether there is one; `--force` installs it regardless. |
| `lunula check FILE ...` | Reads the files without running them and warns, as `file:line: message` with a hint, of names nothing defines, of calls with a number of arguments the function does not take (`area: expected 2 arguments, got 1`), and of what the compiler refuses. Macros are expanded and imports read; nothing else runs. It warns only of what is sure: no types, and nothing about a function it cannot see (`spec/check.md`). Status 1 when there is a warning. |
| `lunula fmt [--check] [FILE ...]` | Lays out source: indentation by the Clojure style guide's rules, spacing inside brackets, closing brackets on the line before, blank lines. It never changes what the code reads as (it checks), never moves strings or comments, and never breaks long lines. With no file it filters stdin to stdout; `--check` only names the files it would change. |
| `(import "lib.lun" :as m :sha256 "...")` | A library under the prefix `m/`, pinned to its content. `lunula hash lib.lun` prints the hash. |
| `(freeze v)` / `(thaw b)` | Any value as bytes, including functions and paused programs. |
| `(*slurp* path)`, `(*spit* path x)`, `(*spit* path x :append true)` | Read and write a whole file. They ask the host, so an embedding app decides what a program may touch. |
| `comp`, `partial`, `juxt`, `complement`, `constantly`, `fnil`; `(sort-by keyfn comparator coll)` | Clojure's function builders, and sorts that take a comparator (a number like `compare`, or a boolean like `>`). Maps sort as their `[k v]` entries. `(*exit* code)` ends a script. |
| `(doc name)`, `(apropos "text")`, `macroexpand-1`, `macroexpand` | Look things up from the REPL: what a name is, the names that contain some text, what a macro call becomes. `(defn f "doc" [x] ...)` gives a function a docstring, which `doc` prints. |
| `*args*`, `(*sh* ["prog" "arg"] opts)`, `*getenv*`, `*stat*`, `*list-dir*`, ... | Scripting: the arguments after the script, programs, the environment and the file system. |

**Neovim:**
- `make install` puts syntax highlighting, filetype settings and the Conjure hookup in `~/.local/share/nvim/site`.
- With [Conjure](https://github.com/Olical/conjure) installed, `.lun` buffers evaluate through `lunula nrepl`. Conjure starts the server when there is no `.nrepl-port`.
- Layout: `:LunulaFmt` (`<localleader>tf` in a Lunula buffer) formats the buffer with `lunula fmt`; `vim.g.lunula_fmt_on_save = true` does it on each write.
- With [nvim-parinfer](https://github.com/gpanders/nvim-parinfer) installed, parinfer is on in `.lun` buffers (`vim.g.lunula_parinfer = false` turns that off; `:ParinferToggle` per buffer).
- `make install` also builds the [tree-sitter](https://tree-sitter.github.io/) parser (`editors/tree-sitter-lunula`, needs only a C compiler): `.lun` buffers are highlighted from the parse (`#html "..."` as HTML), fold with `foldmethod=expr`, and vim-sexp works on the tree. `vim.g.lunula_treesitter = false` keeps the regex syntax.
- `.lun` buffers are indented as `lunula fmt` lays them out, so parinfer, which places closing brackets by indentation, keeps them where they belong.
- With [vim-sexp](https://github.com/guns/vim-sexp) (and [the mappings for regular people](https://github.com/tpope/vim-sexp-mappings-for-regular-people)) installed, their keys (`>)`, `<f`, `dsf`, ...) work in `.lun` buffers as in Clojure ones (`vim.g.lunula_sexp = false` turns that off).
- Warnings: each write runs `lunula check` and shows what it finds as diagnostics; `:LunulaCheck` runs it on demand, and `vim.g.lunula_check = false` leaves it to that.

- Tests, in a Lunula buffer: `<localleader>tj` (`:LunulaTest`) marks each `(test ...)` ✓, ✗ or ○ and shows what a failing one got; `ta` fills in missing expected values, `tA` also replaces wrong ones, `tr` goes through them one by one (y/n/q), `tc` clears the marks. `require("lunulatest").setup({ map = {...}, on_save = true })` changes them.

## Standard library

`(import "std/json" :as json)` loads a library that is built into the binary. Each one is a Lunula file in `lib/std/`, and [docs/std.md](docs/std.md) describes them all:

- `std/json`: parse and write JSON
- `std/fs`: files, directories, paths and globs
- `std/process`: run programs with `shell`, `sh` and `out`
- `std/cli`: command-line options, help text and subcommands
- `std/http`: an HTTP server with a router, and a client
- `std/csv`, `std/base64`, `std/html` (hiccup-style), `std/time` (UTC dates, ISO 8601, strftime)
- `std/comb` (permutations and combinations), `std/heap` (a priority queue), `std/ratio` (exact fractions)

## Learn it

`docs/tutorial.html` is the tour. It explains each idea and has a live REPL in every example. The page is self-contained: open it in a browser. `make docs/tutorial.html` rebuilds it, which needs emscripten.

`docs/cheatsheet.pdf` is the language on two pages (`make docs/cheatsheet.pdf` rebuilds it, which needs typst).

Coming from another Lisp or from Python? [docs/from-clojure.md](docs/from-clojure.md), [docs/from-scheme.md](docs/from-scheme.md), [docs/from-janet.md](docs/from-janet.md) and [docs/from-python.md](docs/from-python.md) say what carries over, what differs and what is missing. Every example in them is checked by `make test`.

`PLAN.md` holds the design and the decisions behind it, newest first. The C is written in pieces, `src/` (see `src/README.md`), and `make` joins them into `lunula.c`. `spec/holds.md` says when an update happens in place.

## Embedding

See `lunula.h`, and compile `lunula.c` with `-DLN_LIB` into your program. `ln_open()` gives an interpreter (`LnVM*`) and every other function takes it: `ln_eval(vm, src, len, &out)` runs code, `ln_call_global(vm, "main", args, n, &out)` calls a function. `ln_defop(vm, "name", n, fn, data)` makes your C function the answer to `*name*`, or replaces what `*println*`, `*slurp*` and the rest do, so the host decides what I/O a program may do. A process can hold several interpreters, each with its own definitions and memory, and `ln_close` frees one. One thread at a time uses an interpreter; different interpreters can run on different threads at once. A value belongs to the interpreter that made it. The tour (chapter 18) has a short host; `tests/embed.c` and `tests/vms.c` are longer ones.

## License

MIT. See [LICENSE](LICENSE).
