# Lunula

A small, embeddable, fast Lisp where every value is immutable. It is one C file.

- **Values never change; variables do.** `(set! x (conj x 1))` updates in place when nothing else holds `x`, through reference counting and uniqueness. A `fn` copies what it names, so functions never change.
- **Effects and handlers.** State, errors, generators and search are all one feature: `defop` and `handle`, with continuations you can resume once, twice or never. A paused program is a value.
- **Shared state is a value too.** Every `ref` lives in one immutable world, which you can snapshot, roll back, fork in a search, or `freeze` to bytes along with the rest of the program.
- **PEGs** instead of regular expressions, **tagged data** with optional structural contracts, and **identity by content** (`digest`).
- **Native code and C:**
  - `native` compiles a function in process.
  - `lunula -c` builds a program.
  - `defc` calls C from a prototype.
- **Twelve special forms:** `quote if let fn loop recur def defmacro defop set! & handle`. Everything else is a macro or a function.

## Build and run

```sh
make                 # ./lunula (needs a C compiler; clang or gcc)
make test            # the full suite (ASan, fuzzers, native code)
make install         # ~/.local/bin/lunula, the runtime for -c, and the Neovim files (PREFIX=... to change)

lunula               # a REPL
lunula file.lun      # run a file
lunula -e '(+ 1 2)'  # run a string
lunula -c file.lun out   # compile to a native program
lunula --help        # every command and environment variable
```

## Tools

| | |
|---|---|
| `lunula --nrepl [port]` | An nREPL server for Conjure, CIDER or Calva. It writes `.nrepl-port`. |
| `(test expr expected)` | A snapshot test. `lunula --judge file.lun` writes `file.lun.tested` with every expected value filled in or corrected; `--accept` writes it into the file. |
| `lunula --notebook file.lun -o out.html` | A notebook: `;;` prose and code cells, in a page you can edit and re-run. `lunula --notebook file.lun --serve [port]` serves it live and rebuilds it on save (see [docs/notebook.md](docs/notebook.md)). |
| `(import "lib.lun" :as m :sha256 "...")` | A library under the prefix `m/`, pinned to its content. `lunula --sha256 lib.lun` prints the hash. |
| `(freeze v)` / `(thaw b)`, `(image)` / `(restore-image b)` | Any value as bytes, including functions and paused programs. An image holds the whole program. |
| `(slurp path)`, `(spit path x)`, `(spit path x :append true)` | Read and write a whole file. They ask the host, so an embedding app decides what a program may touch. |
| `comp`, `partial`, `juxt`, `complement`, `constantly`, `fnil`; `(sort-by keyfn comparator coll)` | Clojure's function builders, and sorts that take a comparator (a number like `compare`, or a boolean like `>`). Maps sort as their `[k v]` entries. `(exit code)` ends a script. |
| `(doc name)`, `macroexpand-1`, `macroexpand` | Look things up from the REPL. |

**Neovim:**
- `make install` puts syntax highlighting, filetype settings and the Conjure hookup in `~/.local/share/nvim/site`.
- With [Conjure](https://github.com/Olical/conjure) installed, `.lun` buffers evaluate through `lunula --nrepl`. Conjure starts the server when there is no `.nrepl-port`.
- `:LunulaJudge` shows what a file's tests would change, and `:LunulaJudgeAccept` writes it.

## Learn it

`docs/tutorial.html` is the tour. It explains each idea and has a live REPL in every example. The page is self-contained: open it in a browser. `make docs/tutorial.html` rebuilds it, which needs emscripten.

`PLAN.md` holds the design and the decisions behind it, newest first. `spec/holds.md` says when an update happens in place.

## Embedding

See `lunula.h`. You get one interpreter per process and host functions answer ops, so the host decides what I/O a program may do.
