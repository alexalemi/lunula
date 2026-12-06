# `lunula check`

`lunula check FILE...` reads programs and libraries without running them and says what is wrong that can be
known for sure: names nothing defines, calls of a known function with a number of arguments it does not take,
and whatever the compiler itself refuses. It is a tool. The compiler never reads what it finds, the language
stays dynamic, and a program compiles and runs the same with or without it. The ruling is PLAN Revision 30; the
tests are `tests/check.sh` with `tests/check/`.

```
$ lunula check tests/check/bad.lun
tests/check/bad.lun:23: not checked: a macro here reads limit, which has its value only when the program runs
tests/check/bad.lun:6: undefined: mapp
  hint: did you mean `map?`, `map` or `mapv`?
tests/check/bad.lun:9: undefined: coutn
  hint: did you mean `count`?
tests/check/bad.lun:18: undefined: tmp
  hint: nothing has that name here. def it (at top level) before code that runs uses it, or bind it with let
tests/check/bad.lun:19: if takes 2 or 3 forms
tests/check/bad.lun:20: main needs *argv*, which the host does not give: bind it inside main, with (let [*argv* ...] ...), or check its spelling
tests/check/bad.lun:8: area: expected 2 arguments, got 1
tests/check/bad.lun:10: say: expected 1 arguments, got 0
tests/check/bad.lun:11: pad: no arity takes 3 arguments
tests/check/bad.lun:12: take: expected 2 arguments, got 3
tests/check/bad.lun:13: forward: expected 1 arguments, got 2
tests/check/bad.lun:15: below: expected 1 arguments, got 2
```

Each warning is `file:line: message` on stdout, with the hint the same error has when the program runs. The
status is 1 when any file has a warning, 0 when none has, 2 with no file. Each file is checked in a process of
its own. Warnings found while a form is compiled come first, in the order of the file; `main`'s needs and the
numbers of arguments come when the whole file has been read. (The first line above is a note on stderr, not a
warning: see macros, below.)

The one aim is that a warning is true. What cannot be known without running the program is left out, and listed
below.

## What it does

The file is compiled as `lunula build` compiles it: every form is analysed, and of the top-level forms only
`defn`, `defmacro`, `import` and a `def` of a number, string, keyword, quoted form or `fn` run (a `def` of
anything else, a vector or map literal included, does not). So:

- **Macros are expanded**, by running them, as any compile does. A macro may call the file's functions and read
  those `def`s. A macro that reads a `def` that did not run (`(def table (build))`, `(def dirs [[0 1] [1 0]])`;
  write the second `(def dirs '[[0 1] [1 0]])`) cannot be expanded; the form it is in is skipped with a note on stderr, `not checked: a macro here reads table, which has
  its value only when the program runs`, which is not a warning and does not change the status.
- **Imports are read as an import reads them**: the library's top level runs (it has no I/O, as always), so its
  functions and macros are there with their real numbers of parameters. Something wrong inside a library is
  reported once, at the `import`; check the library's own file to see more.
- **Nothing else at top level runs**: no output, no file is written, `main` is not called.

## What it warns of

1. **A name nothing defines**, exactly where the compiler says `undefined` when the program is run: the name is
   no local, no built-in, no name an import gave, and no `def` or `defn` of the file, above or below. Running
   the program stops at the first such name; check goes on and reports each.
2. **A call by name with a number of arguments the function does not take.** The function is a `defn` of the
   file (also one further down), of a library, or a built-in. The names in earmuffs a function is passed are not
   counted, as in the error at run time. A function of several arities is only said to take too many.
3. **What the compiler refuses**: `if takes 2 or 3 forms`, a `def` inside a function, a macro that raises. Such
   an error ends the top-level form it is in (the rest of that form is not looked at) and the check goes on with
   the next.
4. **`main` needing a name in earmuffs the host does not give** (`*argv*` for `*args*`): what the `lunula`
   command says when it calls `main`.

## What it leaves out, and why

- **`match` forms that miss a tag.** There is no set of tags to miss one of: `#circle 1` makes a tag by being
  written, `tagged` and a PEG make them from data, and nothing declares which tags a value can have (`ensure`
  describes one shape, `derive` orders kinds; neither closes a set). The tags the file happens to mention are a
  guess, and a `match` without a clause for one of them is often right. `match` raises `:no-match` with the
  value when no clause fits. A check would need a declaration of a closed set, which is a change to the language.
- **Calls of what is not known to be one function**: a local, a parameter, a value passed to `map` or `apply`,
  a global made by `(def f (memoize g))` or `(def f (partial g 1))` (its `def` does not run), a generic function
  (`defmethod`), a map or keyword called as a function.
- **A function defined twice.** A call is judged only when the definition in force where it was compiled is also
  the last one. (A call compiled before any definition of a function that is then defined twice is judged by the
  last.)
- **Too few arguments to a function of several arities**: its smallest arity is not kept.
- **Code inside a quote or a template** (`(eval '(f 1 2))`, a macro's backquote until it is expanded).
- **Types**, a keyword a map does not have, a branch that cannot be reached.
- **A program that defines a name a built-in has and that cannot be redefined** (`count`). A library may: its
  names get a prefix when it is imported. Check cannot tell a library from a program, so a file with a
  top-level definition named as a built-in is read as an importer reads it (every name it defines at top level
  gets a prefix), and the error that running the file as a program gives at once is not repeated. A file with no
  such name is read as a program.
- **Names in earmuffs inside functions** are parameters passed by the caller: never undefined. One nobody binds
  shows in `main`'s needs (4) or, in a library, where the caller is compiled.

Known ways to a false warning, all rare: a global defined only by code the check does not run and cannot see as
a `def` in the text (`(eval (list 'def name 1))` at top level, then used by name); a macro that expands
differently when the program runs than when it is compiled without running; a `main` written for a program
that embeds Lunula and answers names the `lunula` command does not (warning 4).

A macro that never returns hangs the check, as it hangs the compiler.

## Measured (2026-12-06)

All 392 `.lun` files of the repository: `tests/` (59, with `tests/lib`, `tests/std`, `tests/traces` and the
check's own three), `aoc/` (12), `bench/` (17), `experiments/aoc` (257), `experiments/sicm` (11),
`experiments/sicp` (21), `lib/std` (12), `tools/` (2), `notebooks/` (1). There is no `examples/`.

| file:line | warning | |
|---|---|---|
| `tests/batteries.lun:64` | `%ar: no arity takes 3 arguments` | true: the suite makes the call inside `try` to test the error |
| `tests/effects.lun:105` | `big: expected 1 arguments, got 0` | true: `(bad (big))`, the same |
| `tests/implicit.lun:61` | `greet: expected 1 arguments, got 0` | true: the same |
| `tests/check/bad.lun` | 11 warnings and one note | true: the check's own test |

No false warning, and no "not checked" note outside the check's own test. To see that silence is not blindness,
one call was changed in each file that defines a function with a plain parameter list: given three more
arguments, 321 of 322 were reported on the right line; renamed to a name nothing defines, 321 of 323 were. The
three missed are calls inside a quote or a macro's template.

## In `lunula.c`

- `chkf` (the file's name) with `defsonly` is the mode (`CHK`); `import` and the lazy loading of a built-in
  turn `defsonly` off and so the check too. `chk_file` also sets `nocopy` to 2, so every call by name is an
  `N_CALL` on its own line.
- Undefined: the one place `an_` raises `undefined` calls `chk_say` instead and compiles the name as a global.
- Calls are noted where they are made, not found by a walk of the finished tree: the tree has no one way to
  visit every node (`live`, `ncopy` and `quiet` each have their own switch over the kinds, and the bodies of
  fn literals and lifted `try`s hang off other fields), one place makes every call node of a global, and only
  there is it known how many of the arguments are names passed for you (`imp_skip`).
  Where `an_` makes the `N_CALL` of a global, `chk_call` keeps the global, the count of arguments less the
  names passed for you, the line and the global's value then. `def` keeps a mark, which `eval` changes when the
  form did not run. `chk_end` judges them when the file has been read, as `enter_slow` would.
- `eval_src` in check mode: an error ends its form, is said by `chk_err`, and the loop goes on. Before the
  first form, `chk_decl` declares the name of every `def` and `defn` in the text and, when a top-level
  definition is named as a built-in is, lists every top-level name (`chkall`), which `renm` then prefixes with
  `./` as it does for `import` (so hygiene's rule 7 holds for the file's macros too).
- `chk_say` prints `file:line: message`, the hint from `hint()`, and each text once (a body is analysed more
  than once).
