# Lunula's C, in pieces

`lunula.c` is these files joined in name order (`make lunula.c`, which is `cat src/*.c`). It is the file that ships:
compile it alone, as `make` does, an embedding program does and `lunula build` does with its own copy. Edit the pieces
here; `lunula.c` is committed beside them and `tests/run.sh` fails when it is not exactly them joined.

The pieces are one translation unit cut at its section lines, not separate units: a piece uses what the pieces before
it define, and some preprocessor blocks run across pieces (`#ifndef LN_LIB` from `26-embed.c` to the end of
`29-main.c`). None compiles alone.

| piece | what |
|---|---|
| `00-head.c` | includes, basic types and macros |
| `01-values.c` | the tagged value word |
| `02-vm.c` | `struct LnVM`: all of an interpreter's state |
| `03-memory.c` | size classes, counts, freeing |
| `04-intern.c` | symbols and keywords |
| `05-equal.c` | equality, order, hash |
| `06-collections.c` | vectors, maps, sets; every writer takes its container owned |
| `07-overlays.c` | a big flat value written while shared: a base and a persistent tree |
| `08-printer.c`, `09-errval.c`, `10-reader.c` | printing, errors as values, reading |
| `11-globals.c` | global slots |
| `12-analyse.c` | the compiler's analysis, implicit arguments, the pass that copies functions |
| `13-live.c` | liveness |
| `14-gen.c` | bytecode |
| `15-exec.c` | the VM |
| `16-natives.c` | built-ins written in C |
| `17-os.c`, `18-strings.c` | the host's operations, strings |
| `19-freeze.c` | freeze and thaw |
| `20-generic.c` | generic functions |
| `21-prelude.c` | the built-ins written in Lunula |
| `22-image.c` | the prelude compiled ahead |
| `23-emit.c` | compiled code: the C emitter (`lunula build`, `native`, `defc`) |
| `24-fast.c` | the fast tier |
| `25-messages.c` | error messages people read |
| `26-embed.c` | the embedding API (`lunula.h`) |
| `27-nrepl.c`, `28-repl.c` | the nREPL server, the REPL |
| `29-main.c` | `main` and the subcommands |
