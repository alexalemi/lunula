# Macro hygiene

A macro is a function from forms to a form (`defmacro`), and forms are plain data: lists, vectors and symbols.
A name a macro writes is still the macro's own. A local it binds is not seen by the code it was given, and a local
of the code around the call is not seen by it. The suite is `tests/hygiene.lun`; the ruling is PLAN Revision 29.

```lunula
(defmacro m [x] (list 'let ['t 1] (list '+ x 't)))
(let [t 10] (m t))                      ; 11: the macro's t is not the caller's
(defmacro pair [x] `(list ~x ~x))
(let [list 5] (pair 1))                 ; (1 1): the macro's list is the global
```

## The rules

1. **A symbol carries a mark**: a number in its word above the 32 bits of its name's number, 0 for text the reader
   read. `=`, hash, `name`, `str`, the printer, `sort`, freeze and the digest see only the name. Only the lookup of
   a local sees the mark. `quote` gives its form with every mark removed.
2. **Expansion.** The macro is given a copy of its arguments in which every symbol has bit 63. In what it returns,
   a symbol with the bit came from the arguments and gets back what it was; any other symbol was written by the
   macro (by a quote, a backquote, a helper function, a native, `symbol`) and gets a mark new for this expansion.
   A part of the arguments found whole in the result is put back as the very form it was.
3. **Meaning.** A binder (`let`, `fn` parameters, `loop`, patterns) binds the symbol with its mark. A reference
   is the nearest local with the same name and the same mark; when there is none, the name's global, special
   form or macro. `defmacro` belongs at top level, so that is the name as it was where the macro was defined.
4. **`def`, `defn`, `defmacro` name a global by the name alone.** A macro that writes `(defn helper ...)` defines
   `helper`. A macro may write a macro.
5. **Capture on purpose.** A name in earmuffs is never marked: it is passed by name, so a macro that binds `*x*`
   binds it for its body and for what the body calls. For a plain name, `(capture 'it)` in a macro is `it` as
   the macro's user wrote it (it takes the mark of the call's head, so it also works when the call is in another
   macro's template). `~'it` does not capture.
6. **Syntax is not shadowed.** `quote if let fn def defmacro` cannot be names of locals ("if is a special form: it
   cannot be the name of a local"). `&` and `_` in patterns and `catch` in `try` are read by name, with any mark.
7. **Libraries.** A symbol written by a macro named `p/m` is `p/name` when the library defines `p/name`. So a
   library's macro built with `list` and `quote` finds the library's helpers, as one built with a backquote does
   (`import` renames inside backquotes, and `core/NAME` exists only there).
8. **What the compiler and the reader write** (`get` and `%from` for patterns, `deref` for `@`, `hash-map`,
   `hash-set`, `tagged`, `quasiquote` for literals, `apply` and `do` for functions that take *names*, `do` and
   `%catch` for `try`) carries a mark no local has, and means the global.
9. **`x#` is a plain name.** `t#` in a template needs no rule and works as in Clojure: each expansion has its
   own. `gensym` stays, for the name of a global.

A map or set literal in a template stays one (`` `(let [{:keys [a b]} ~m] ...) `` binds `a` and `b`, the macro's).

## What follows from the rules

- A pair of macros cannot share a plain local: `(defmacro w [& b] `(let [secret 1] ~@b))` and a macro that writes
  `secret` do not meet. Share a name in earmuffs, or use `capture` in both.
- An undefined name a macro wrote gets the hint "a macro wrote this name. A name a macro writes is the macro's
  own local or a global, never a local of the code that uses the macro; in the macro, (capture 'x) is the name as
  its user wrote it".
- `macroexpand-1` is `(apply m (rest form))`: it shows what the macro's function returns, without marks. A
  marked symbol prints as its name anywhere.
- A macro that evaluates code built around its arguments while it expands, `(eval (list 'let ['a 1] x))`, finds
  its own `a` apart from the `a` in `x`. `(eval x)` works.
- A map, set or tagged *value* (not a form) that a macro puts in its expansion keeps the marks of the symbols in
  it: only forms are walked. Nothing can tell, since `=`, hash and the printer ignore marks.
- One program can expand 2^27 macro calls; after that, "too many macro expansions in one program".
- Not covered: a local named like one of the `%` forms the compiler reads (`%gref`, `%imp-fn`, the names
  `inreduce` binds): those are the compiler's own names and stay plain.

## In `lunula.c`

- The word: `HB(v)` is the name without marks, `HCOL(v)` the mark, `HM` bit 63, `HGLOB` the mark of rule 8,
  `HCALL` what `capture` returns until `hunmark` replaces it. `nm`, `vhash_`, `veq_`, `gfind`, `gslot` and
  `same()` in `lunula_rt.h` (compiled prelude macros compare symbols) use the low bits only.
- `hexpand(fn, args, n, head's mark, macro's name)` is the one place a macro's function is called: the macro
  branch of `an_` and `fnform`'s call of `%fn-arities` (so the names that rewriter writes are marked too).
  `hmark`, `hunmark`, the table `hmt` (marked copy -> the form it copies, for rule 2's putting back; the copies are
  held until the result is read, so none is updated in place or has its address reused), `hstrip` for `quote`.
- `an_`: a symbol that `lookup` misses is looked up as `HB(x)`. A list's head that has a mark and is no local is
  `HB(h)` with `hg` set, and the tests "no local has this name" that follow take `hg` for an answer: the plain
  name must not be looked up again, or the caller's local would be found.
- A comparison with a word the compiler reads as syntax, in a form that may hold marks, is on `HB()`: `qqf`
  (`unquote`), `f_trym` and `antry` (`catch`), `hraise` (`raise` as a clause's name), `%argc`, `renm`
  (`hash-map`), and `mentionsb` for `recur`. `hyex` lists what is never marked (rules 5 and 6), `hbind` what
  cannot be bound; `hbind` is called by `newid` and where a name is bound to a fn literal as a form
  (`bindform` itself is called by the compiler with `fn` as a placeholder).
- A new form built in C that names a global function or macro: write `SYM("name")|HGLOB`.
- `capture` is made a global after the prelude is read. A name interned before the prelude moves the number of
  every symbol in it, and a `LOADV` of a symbol is hashed by number.

## Measured (2026-12-05, against 74282ca)

- `make test` green; no macro in the prelude, `lib/std`, tools, tests or guides was edited for it.
- Compile time, alternating, best of 25, ms, before/after: `-e 1` 1.8/1.8; `LN_EAGER=1 -e 1` 10.1/10.5;
  `tests/core.lun` 151.4/150.9; `tests/inline.lun` 47.2/48.7; `tests/data.lun` 8.4/8.9; loading
  `experiments/sicm/mech.lun` 55.8/57.6. Each expansion copies its arguments once and its result once.
- Run time, best of 9, ms: `bench/fib.lun` 68.9/69.0, `bench/sieve.lun` 74.3/75.4, and 68.8/75.8 for the old build
  with 5 KB of dead code put where the new functions are: layout, not work. No instruction changed.
- Digests (`LN_DIGESTS`, 11 suites and AoC 2023, 10,800 lines): 287 differ, all of three kinds. 116 macro
  functions whose template holds an `x#` name (`or and %for match doseq if-let when-let dotimes case time
  with-out-str`, the suites' `is noleak copies`) and the 116 top-level forms that define them: the symbol
  constant is `x#` where it was `x__N`. 53 forms and one lifted `try` in `tests/effects.lun` that quote a form
  holding such a name (`(quote ~expr)` around a `(catch e# ...)`). Two backquoted map literals (AoC 2023 day 2,
  `std/csv`), now built as map forms. No function of a program that holds none of these differs.
