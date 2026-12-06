# Design: one core form and one inliner (PLAN Revision 27, item 3)

Read from `lunula.c` at bb6d60d (branch `kernel`), before item 1 landed. Item 1 as it landed: every copy of a
global is the `N_IF` of an `N_GUARD`, which is no instruction but an entry in the function's table of copies
(`Gsite`, `Proto.gs`; a `def` that changes the global patches the copy's first instruction into a jump to the call);
`copied()` and `used()` are how a copying path names the globals it relied on; the "copied into earlier code" error
is gone. All the stages of section 4 are implemented (3 without the slimmer `Node` and the fn record; 4 with one
fn node built by the pass for all the stages and no `eff` table; 6 without the one order function and guard
merging): analysis copies nothing, and section 1 describes the compiler as it was before. `copied()`, `used()` and the
wrapper that turned their marks into a guard went with stage 4: the two paths left that guard a built-in (`tcall`,
`anupdate`) each make their own. Line counts are of the dense C.

## 1. What exists now

**The pipeline.** `an()`/`an_()` turn a form into a `Node` tree per function (`Fc`); `compile_fn` runs `live()` over
the tree, then `gen()` writes bytecode. Everything after (`owned()`, `need0()`, the VM, the C emitter, the fast tier,
freeze/thaw, `digest`, `trace_add`) reads only `Proto`: code, constants, `lines`, `inl` (checked by grep). So item 3 is confined to
lines 466-1250, and the rest sees it only as different instructions.

**Every copy is made by analysing a source form again, in a spliced scope.** A name is bound to a *form* (`Sc.id<0`,
`Sc.form`, `Sc.at`: `bindform`, `formof`), and `an_` analyses that form where the name is used. All the paths below
are entry points to that one mechanism, each with its own conditions:

| path | what | where | checks and limits |
|---|---|---|---|
| prelude copies | a call of one of 17 prelude functions (`inl[]`: `map filter remove into keep mapcat sum some every?` and the one-liners `inc dec zero? pos? neg? even? odd?`) gets its body; fn literals and global names among the arguments are bound as forms, the rest by `let`; a last argument that is itself such a call is bound as a form ("pipe") | `inlinecall`, `Glob.src` kept at boot | always on; needs a function argument unless one parameter or `into`; `depth<=12`, `nid<=100`; refuses arguments that take *names*; a variadic one only with its rest empty (a 16-entry cache of rewritten forms); hygiene rests on the prelude naming parameters `%x` |
| fusion | `(reduce f init (map g (filter p c)))`: up to 8 `map`/`filter`/`remove` stages and a `range` source become one loop, built from text templates | `inreduce`, `form()` | stages fuse only when each function is free of effects (`purefn`, `pureform`, `hides`, a list of 19 names taken as pure); a bare `reduce` becomes a loop regardless |
| guarded copies | a call of a small `defn` of the program: `(if guard body call)`, arguments let-bound, literals bound as forms and written again in the call | `gcopy`, `gcopyable`, `Glob.gsrc/srcp/seq`, `gstk`, `gbud` | only in code that runs more than once; 3 deep, 400 nodes; refuses *names*, bodies that expanded a program macro (`umx`), a name that became a macro since (`newmac`), a built-in redefined since (`stdchg`); a `setjmp` around the body in case its analysis raises |
| let-bound fn | `(let [k (fn ...)] ...)`: a call of `k` is the body; another use takes a local the `let` fills afterwards | `anlet`, `lfapply`, `lfcall`, `lfval`, `Lf` | 8 literals a `let`, 80 nodes, 240 nodes of copies, `depth<=6`; `Fc.copying` so `top()` is false; macro expansions kept by form (`cx_find`) |
| beta | a call of any form-bound name whose form is a fn literal | `beta_`, `chain` | `depth<40`; `isfn` (no rest, no `recur`); a trace entry only for a literal given to a guarded copy (`Sc.gc`) |

Not copies, but tangled with them: `((fn name [..] ..) args)` as a loop (`inlpend`, `inln/inll/inlb/inlat`: tried and
undone; inside copies only when `ngstk`); a named fn's own loop (`selfloop`); `(update m k inc)` (`updby`);
`+ - * < = nth get count mod ...` as `N_PRIM` and closed natives as `N_NAT`; `try`/`handle` lifted to a function of
their own, called at once (`lift`, `Fc.thru`); the *names* fixed point (`imp_def`, which analyses a `def` up to 16
times and keeps macro expansions by form, `mx_find`).

**What the re-analysis costs.** Most of the supporting state exists because a body is analysed more than once and
somewhere else: `mx`/`cx`, `umx`/`newmac`/`stdchg`, the `setjmp` trial with `nid` wound back, `copying`/`top()`,
`OWN`/`Sc.own` for lines, `%`-named prelude parameters, `local`/`formof`/`hides`, and budgets counted in three
units (`depth`, `gbud`, `Lf.left`).

**Overlaps.** `inlinecall` is `gcopy` for the
prelude with one more binding rule (pipe). `lfapply` and the literal arguments of all three end in `beta_`. Two
purity analyses: `pureform`/`purefn` on forms (for fusion) and `pure()`/`ordr`/`wrnat` on nodes (for the order
siblings are evaluated in). `LN_NOINLINE=1` turns off `gcopy` only; `=2` turns off every row of the table, at four
tests of `nocopy` (`gcopy`, the call of `copycall`, `anupdate` for `updby`, `anlet`; `beta_` has nothing left to
apply to).

**Assignment is gone (stage 0).** Nothing used `%set!`, and what served it was unreachable: `anset`, `N_SET`,
`target`, `redo/dont/crossed`, `conflict/clash/asg`, `strict` and its branches in `chain`, `livea`, `operands`,
`gargs`, `N_RECUR`, the whole of `Cell` (`cap`, `set` and the fields only those two led to), `box/unbox/put/conv`,
the `%mark` scopes, `Lf.bad` and `anlet`'s retry loop. All of it is deleted; `%set!` is the `:syntax` error `set!`
is. The compiler never emits `WITH`, `CELL`, `CPUT`, `RCELL`, `RPUT`; the VM keeps them (question 1).

**`-O` is gone (stage 2).** It copied a top-level `defn` given at least one fn literal used once or twice into its
caller (`inlineuser`, `Glob.user`, `inuser`; `copyable`, `depth<=6`): `gcopy` with a narrower condition, no trial
analysis and no test of where the call stands (guarded like the rest since item 1; unguarded when this was read). The path and the flag are deleted, with `ln_aot.optimised`; the compiler has one mode.

**The node kinds are already a core form**: closed (names resolved), macro-free, with primitives chosen.

- leaves: `N_CONST`, `N_LOCAL` (id in its `Fc`, at most 255), `N_CAP` (index into the fn's captures; -1 itself),
  `N_GLOBAL`, `N_GUARD` (a global still holds this function: only as an `if`'s test).
- control: `N_IF`, `N_LET` (one id), `N_DO`, `N_LOOP` (ids `id..id+m-1`), `N_RECUR` (`->loop`), `N_TRY`, `N_HANDLE`
  (both only inside a lifted `N_FN`).
- calls: `N_CALL` (`a[0]` the callee: `N_GLOBAL` is a call by name, `CALLG`/`ASK`), `N_APPLY`, `N_PRIM`, `N_NAT`,
  `N_UPDATE`, `N_VEC`.
- `N_FN` (its `Fc`, body, parameter ids, `a[]` the captured nodes of the enclosing fn, `p` made lazily by `code()`),
  `N_DEF`.
- facts on a node: `line` (with the copy's number above bit `LNB`), and, written by `live()`: `last`, `dropv`,
  `d0/d1`.

What it lacks as a thing to copy: ids are per `Fc`; `N_CAP` is relative to one fn; nodes live in an arena freed
after each top-level form (`afree`); `live()` and `gen()` write into the tree (`last`, `dropv`, `d0/d1`, a loop's `Lp` in
`n->p`); nothing says how many locals a subtree needs.

## 2. The core form

**Ruling proposed: the `Node` tree is the core form; no new IR.** What changes is when copying happens and on what:
copies are made of nodes, by a pass between analysis and `live()`, never by analysing a form again. Merging the
entry points while still re-analysing forms would keep everything in "what the re-analysis costs".

1. **Analysis ends at the core form.** `an_` expands macros, resolves names (implicit *names* are already leading
   parameters and `%gref` calls by then), rewrites patterns and multi-arity, lifts `try`/`handle`, chooses
   `N_PRIM`/`N_NAT` for calls written with a closed global at the head, and makes loops of named fns. It copies
   nothing. A call of a global is `N_CALL` with `a[0]` an `N_GLOBAL` (target known by name); `(let [k (fn ..)] ..)`
   is `N_LET` over an `N_FN` (target known by binding); anything else is an unknown target. Macro expansion
   therefore happens once per form per analysis, and `cx`, `copying`, `umx`, `newmac`, `stdchg` have no reader.
   (`mx` stays: it serves `imp_def`'s repeated probes, which are not copying.)
2. **A fn's facts are split from its scratch.** `N_FN` points at a small record (parameter ids, local count,
   capture count, rest, name, `multi`, `thru`, source, and the `Proto` once made) and at its body. `Fc` (with
   `reg[256]`, `par[256]`, the code buffers, the scope) is made for analysis and again for `gen()`, and dropped.
3. **A template is a function's body as analysed, before the pass**, kept outside the analysis arena (which
   `afree` empties after each top-level form): a deep copy of the body, of the bodies of the fns inside it and of
   their records, made when the `def` is analysed and freed when the name is defined again (copies already made
   are independent). Kept before the pass, so a copy is specialised to its arguments where it lands, as today, and
   holds no copies itself. It can only be what the function was compiled from, so "a copy must not differ from the
   function it stands for" holds by construction, given the guard on `srcp->self`. **Copying** (`ncopy`): fresh
   nodes; local ids plus the caller's `nid` (as `shift` does for `lift`); `N_RECUR->loop` remapped; an inner
   `N_FN` gets its `a[]` copied and a record of its own, so each copy compiles its inner fns again (equal by
   digest, as two analyses of one text are now); `line` gets the new copy's number. Copying an `N_FN`'s body into
   the fn that binds it also replaces `N_CAP i` by a copy of `a[i]`; `N_CAP -1` (itself) refuses.
4. **Facts and who owns them.**
   - *Ownership and liveness*: `live()` alone, run once per function on the tree the pass produced. The pass never
     reads or writes `last`/`dropv`/`d0`/`d1`; it binds arguments with `chain`, whose order (`ordr`: compound
     first, plain locals last) is the order a call evaluates them in. `owned()` stays what it is: ownership derived again from the bytecode, the check under
     `LN_VERIFY` and what unwinding and capture read (`activeset`).
   - *What a continuation captures*: frames, and in each the registers `owned()` lists; `need0`/`spent` say whether
     a frame still needs its captures. A copied body has no frame: its values are the caller's registers and are
     captured with it. That is already so for every copy today. What it can show: two continuations taken at "the
     same place" compare by `digest` plus offset (`frpos`), so they differ between a copy and a call, as functions
     do (Revision 26).
   - *`try`/`handle` boundaries*: a lifted `N_FN` with `thru`, called at once. The pass treats it as any `N_FN`
     node (copied whole with a template; never opened), and runs inside it as inside any fn. An `N_FN` bound in one
     fn is not copied into another (its captures resolve only where it is bound); a template has no captures and
     goes anywhere, a `try` body included.
   - *Effects*: one function on nodes, `eff(n)`, giving bits (may call unknown code or ask; may raise; consumes an
     argument in place), computed bottom-up from `Native.fl` and the node kind, looking through a guard to its
     copied branch and reporting which globals that assumed. It replaces `pure()`/`ordr`'s test and
     `pureform`/`purefn`/`hides` and the list of 19 names.
   - *Implicit names*: none in the core form. `impn(g)` stays a reason not to copy (item 5 of Revision 27 keeps the
     mechanism as it is).
   - *Lines*: `Node.line` and `Fc.oinl`, as now; `OWN`, `Sc.own`, `Sc.gc` go, since the copier sets them.
5. **`Node` gets smaller.** It is about 150 bytes (180 before stage 0); `d0/d1` (64) are used by three kinds and the `N_FN` fields by
   one. Both move behind pointers, which is what makes templates cheap to keep (size to be measured).

## 3. The single inliner

A pass `inl(Fc*, Node*, env, depth)` returning a new tree, run by `compile_fn` on a function's body before `live()`,
top-down, and on each body it copies in. `env` maps a local id to the node it is known to be (`N_FN` or `N_GLOBAL`).
A call's target is known when its head is an `N_GLOBAL`, an `N_FN` node, or a local in `env`.

**Known targets.** At `N_LET` over an `N_FN`, `env[id]` is the fn. At a call whose head is a local in `env`: the
fn's body is copied, or for a global the call becomes a call by name and is looked at again (a closed native of the
right count becomes `N_PRIM`/`N_NAT` through the helper `an_` uses; on a wrong count it stays a call and raises
`:arity` when run, where `(map nth xs)` is refused at compile time today: a difference to record). After the body of a `let` is done, a bound fn with no remaining
use as a value is dropped and no closure is made; otherwise the `let` stays and the closure is made once.

**The rule.** A call is replaced by a copy of its target's body when all of these hold:

1. *Target*: an `N_FN` in `env`, or a global with a template whose value is still the function compiled from it,
   not a macro, taking no *names*.
2. *Shape*: argument count equals the fixed parameters (a variadic template only with its rest empty, bound to
   `[]`); at most 8 parameters; the body does not name itself (never a template); the global is not already on the
   stack of copies in progress (mutual recursion).
3. *Size*: template at most T nodes; added to one function at most 400; 240 for one let-bound fn; program
   functions at most 3 deep; caller's `nid` plus the template's under 250. T is set so the functions that qualify
   at 80 form nodes still do (to be measured; one unit, core nodes, replaces `fsize`, `gbud`, `Lf.left`, `depth`).
4. *Site*: a program function only in code that runs more than once (inside a fn or a loop); a prelude function
   marked for it only when an argument is a fn literal or names a global function (the one-liners always); a
   let-bound fn or a fn node at the head wherever the count matches.
5. *Guard*: a global's copy is `(if guard copy call)`, the call taking the let-bound arguments; an `N_FN`'s copy
   needs none. `LN_NOINLINE=1` turns off program functions (as now); `=2` turns off every copy.
6. *Arguments*: an argument that is an `N_FN`, used in the template at most twice and only as a call's head, goes
   into `env` and its calls get its body; any other is bound by `N_LET` through `chain`. In
   the guarded call the fn literal is the same `N_FN` (one analysis, one `Proto`), not a form written again.
7. Effects never decide a copy. They decide only fusion and guard merging below.

**How each path is subsumed.**

- `gcopy`: rules 1-6 with a template in place of `gsrc`. The trial `setjmp`, `newmac`, `stdchg`, `umx`, `gbud` go.
  A function whose body used one of the program's macros can now be copied (Revision 26 "not done").
- `inlineuser`: deleted in stage 2; it was `gcopy` with a narrower condition.
- `lfapply`/`lfval`/`anlet`'s bookkeeping, `beta_`: "known targets" above. `anlet` becomes a plain `let`.
- `inlinecall`: prelude functions get templates when loaded; rule 4 carries its condition, a flag on the global
  replaces the `inl[]` scan, and the `%`-name convention is no longer what keeps user names out.
- `inreduce`: rewrites on nodes, tried at a call by name of `reduce` before its arguments are visited (the pass is
  top-down, so the inner `map` is still a call), each valid when `eff` says the stage function can at most raise,
  and placed under the guards of every global assumed (`reduce`, `map`, ...), with the plain call on the bound
  arguments as the other branch. `(reduce f i (map g c))` becomes `(reduce F i c)` where F is an `N_FN` node the
  pass builds, `(fn [z y] (f z (g y)))` with f and g as its captures; `filter` and `remove` likewise with an `if`.
  The rule applies again to the result, so stages compose; then `reduce`'s own template is copied with F known, F's
  body is copied in, and its captures become the stage functions at call heads, which are known targets in turn.
  `(reduce f i (range n))` becomes a call of a prelude function `%reduce-range` (a template like any other, with
  its guard). No helper returns a closure, so nothing needs a known target to survive a guarded copy. The text
  templates in C go. A sequence made as it is read takes `reduce`'s own path in the copied body (Revision 20.7).
- The named-fn loop and `updby` stay in `an_`: they are analysis of one form, and the reason the loop was limited
  inside copies (`ngstk`) goes, since a body is analysed once, at depth 0.

**What it must preserve, and what checks it.**

- *Evaluation order*: arguments left to right before the body; a fused pipeline only under rule 7. `tests/inline.py`
  (babashka as oracle), `tests/fuzz.py`, `tests/effects.py`, and every suite under `LN_NOINLINE=2`.
- *Redefinition*: `tests/inline.lun` plain, `LN_NOINLINE=1` and `=2`, extended with the prelude names item 1 covers.
- *Traces*: `tests/traces.sh` (text equal to `LN_NOINLINE=1`); see question 3.
- *`%live` and copy counts* (in 14 suites) and `spec/holds.md` row 19 (a let-bound fn only called holds nothing):
  liveness runs after the pass on one tree, so last uses move as now; the suites and ASan decide.
- *`memoize` quietness*: `%quiet-begin`/`%quiet-end` compare handler markers (`mtop`, `qlow`), not call frames. The
  pass replaces a call by its body in place and never moves code across a lifted `try`/`handle`, so a marker is
  where it was. `tests/state.lun`, `tests/seq.lun`.
- *Digests*: no test or guide pins a literal digest (searched `tests/`, `docs/`, `spec/`, `README.md`). What
  tests pin: a function is `=` to itself after freeze/thaw (`tests/freeze.lun`), built and interpreted code hash the same (`tests/native`, `natboot`), and
  the same text over the same callees is one function. Opcode numbers are part of every digest (`bnum(q->op)`).

## 4. Stages

Each lands alone with `make test` green. For every stage: dump name and digest of every `Proto` compiled over the
suites, `tests/std` and `aoc/`, before and after, in plain, `LN_NOINLINE=1`, `=2` and built modes (stage 1 adds the
dump). A stage is labelled "digests unchanged" or its changes are listed in PLAN. Where bytecode is unchanged no
timing is needed; elsewhere compare instruction counts (the counting build of Revision 25) first and wall time
second, builds alternating, since layout alone moves timings 10%.

0. **Remove assignment.** *Done* (PLAN Revision 27, item 3): 76 lines, digests unchanged in every mode. Delete what section 1 lists as dead, on the compiler's side only: `anset`, `target`,
   `redo` and friends, `conflict`/`clash`/`asg`/`strict`, `N_SET`, `Cell.cap/set`, `box`/`put`/`conv`, `%mark`,
   `Lf.bad` and the retry in `anlet`. `%set!` keeps its `:syntax` error. The five opcodes keep their numbers and VM
   handlers (question 1). About 60 lines go. *Risk*: a path the abort build did not reach. *Check*: digests
   unchanged everywhere; `LN_EAGER=1`; `tests/web.sh`; the fuzzers.
1. **Oracles.** *Done* (PLAN Revision 27, item 3): no suite, guide, fuzzer or program tells mode 2 from plain; the three
   differences known are listed there. `LN_NOINLINE=2` makes every call a call and every let-bound fn a closure (one test at each entry
   point). `LN_DIGESTS=1` prints `name digest` per proto. `tests/run.sh` runs the suites and the three fuzzers under
   `=2`. *Risk*: none to behaviour; the new mode may expose order or `%live` differences that
   exist today, which are recorded or fixed before anything moves. Digests unchanged in the old modes.
2. **`-O` copies go.** *Done* (PLAN Revision 27, item 3): 9 lines, plain digests unchanged; `-O` itself is removed
   as ruled (question 2), with `ln_aot.optimised`, and `tests/run.sh` lost its `-O` runs. `inlineuser`, `inuser` and `Glob.user` as a copy condition deleted (one reader past the
   compiler, near line 3600, uses `user` to print a function's form: it reads `Glob.std`, not set for the program's functions); `-O` copies what
   plain does (question 2). *Risk*: `-O` timings of programs that leaned on unguarded copies in straight-line
   code. *Check*: `bench/compare` and the 16 AoC programs with `-O` before and after; plain digests unchanged.
3. **The pass, for prelude functions.** *Done* (PLAN Revision 27, item 3), in part: `pass`, `ncopy`, the templates
   (`Tm`, `tmsave`) and the copying of fn literals from their own analysis are in, and the generic half of
   `inlinecall` is deleted; `Node` is not slimmed and a literal is an `Fc` kept alive, not a record. Instruction
   counts are equal on `bench/compare` and the 16 AoC programs; the digests that changed are characterised in
   PLAN. While analysis-time copies (`inreduce`, `gcopy`, `Lf`) and the pass share a function's locals, `Fc.est`
   and `Glob.gnl` estimate what the other will take: that goes with stage 6. As designed: `Node` slimmed, the fn record, `ncopy`, `inl` with `env` and rules 1-6,
   templates for the marked prelude functions; `an_` stops calling `inlinecall` for anything but `reduce`, and its
   generic half is deleted. `gcopy`, `Lf` and `inreduce` stay on forms for now; they still work, because a
   form-bound name used as a value is analysed to an `N_FN` node and a let-bound fn given to `map` is an `N_LET`
   over an `N_FN`, both of which the pass sees (so `(defn each [f xs] (map f xs))` copied into a caller is still
   one loop). This is where the mechanism and most hot loops are, so it goes first. *Risk*: speed (a move or a
   guard more per item), id and capture remapping, the closure still made when a let-bound fn's only use was
   copied. *Check*: `bench/compare` `map` and `sieve` and all 16 AoC programs, interpreted and built, by
   instruction count; `tests/inline.py`; `tests/seq.lun`; `spec/holds.md` row 19 and the `%live` tests;
   `LN_EAGER=1`; the built suites under ASan (the prelude's C); `tests/web.sh` for stack. Digests of functions
   that call these may change; listed once. If the counts cannot be matched, stop: stages 0-2 stand alone.
4. **Fusion as rewrites.** *Done* (PLAN Revision 27, item 3, "Stage 4"): `reduce` has a template; `fuse` in the
   pass peels the stages off the last argument and builds one `N_FN` for them (not a rewrite per stage: the result
   is the same node), a `range` source takes a loop template made in C from text (`rngtm`) rather than a prelude
   function, which would have interned a name at boot; purity is `quiet` on nodes with the list of names kept.
   Deleted: `inreduce`, `inlinecall`, `copycall`, `form()`, `pureform`, `purefn`, `hides`, `gcall`, `intact`, and
   `copied`/`used`/`gwrap` with their list. As designed: First a prototype of the `map` rule alone, compared by instruction count with
   `inreduce` on `bench/compare/map`; go on only if equal or better. Then `eff`, the rules, `%reduce-range`;
   `inreduce`, the rest of `inlinecall`, `form()`, `pureform`, `purefn`, `hides`, `gcall`, `intact` deleted.
   *Risk*: which pipelines fuse changes with the purity test (`eff` on nodes sees through copies that `pureform`
   judged by name). *Check*: `tests/effects.lun` line 76 on, `tests/inline.py`, `tests/effects.py`, the AoC
   counts; a list of pipelines in the suites that fused before and not after, or the reverse.
5. **Let-bound fns through the pass.** *Done* (PLAN Revision 27, item 3, "Stages 5 and 6"): `anlet` makes a plain
   `N_LET` over the `N_FN` and marks it with its two budgets; the pass copies the body where the local is called
   (`fcall`), also through another name an argument gave it (`barg`), and drops the `let` when nothing else reads
   it. As designed: `Lf`, `lfcall`, `lfapply`, `lfval`, `cx`, `Fc.copying` deleted; `anlet` is
   a plain `let`. *Risk*: a `let` nested sixty deep and macros inside the fn (Revision 25: analysed once, expanded
   once). *Check*: `tests/core.lun` line 155 on, compile time of `tests/core.lun` and of the sixty-deep and
   twelve-deep nests, 2016d12 by instruction count. Digests expected unchanged; a gate.
6. **Program functions through the pass; tidy.** *Done*, without the order function and guard merging: a
   template for a small plain `defn` (`tmsave` with a size; it holds the body's fn literals), copied by `tcall`
   with the arguments bound outside the guard; recursion and depth are read from the chain of trace contexts
   (`nest`); the call behind a guard is a cold copy of nodes (`Cp.cold`), so `vm->cold` and the second analysis of
   arguments went too. `Fc.est` stays for one test (a fn literal's room at each call of its parameter): without it
   2022d15 ran 13% more instructions. As designed: Templates at `N_DEF`; `gcopy` and its refusals, `beta_`,
   `bindform`, `formof`, `Sc.form/at/own/gc`, `OWN`, the `ngstk` condition deleted. One order function
   where `ordr`/`pure` were; guard merging if question 5 says yes; CLAUDE.md's compiler notes rewritten. *Risk*:
   trace entries of nested copies; a literal argument shared between the copy and the call. *Check*:
   `tests/inline.lun`, `tests/traces.sh`, `tests/fast.lun`/`fast.py` (a copy in a fast function), freeze/thaw of
   a function with a copy inside, 2017d15 and 2017d05 by instruction count (`judge` must still become one loop).

A path moves to the pass only after everything its copied bodies feed into has moved, which fixes the order 3-6.

## 5. Open questions, with a recommended ruling

1. **The five opcodes no compiler emits** (`WITH CELL CPUT RCELL RPUT`). Removing them from `OPS` renumbers `QSET`
   to `HALT` and changes every digest; code frozen earlier may also hold them. *Recommend*: keep numbers and
   handlers through item 3; retire them at the next deliberate change of the digest's version string, with
   `wither()` and `findcell` if nothing else is then found to push such a frame.
2. **What `-O` means** once every copy is guarded. *Recommend*: nothing; the flag is accepted and does what plain
   does, `tests/run.sh` drops its `-O` runs after stage 2, and `ln_aot.optimised` stays in the ABI unused. One mode
   halves the test matrix. (Alternative: larger budgets under `-O`; then every budget needs two test runs.)
   *Ruled otherwise* (PLAN Revision 27, item 3): no flag that means nothing. Stage 2 removed `-O` and the field.
3. **One rule for traces.** Today a copy of a program function leaves the frames its call would have, a fn literal
   given to one leaves "in a fn", and prelude copies and let-bound fns leave nothing (a function given to `map`
   shows as its caller's line). *Recommend*: keep exactly that, stated as "the trace is the one `LN_NOINLINE=1`
   gives": program functions and the literals given to them get entries, the rest do not. It is what
   `tests/traces.sh` pins, and prelude code has no lines to show.
4. **`LN_NOINLINE=2`** as a second level. *Recommend*: yes; values and errors must match it, traces need not.
5. **Guards inside a fused or copied body.** Settled by item 1 as it landed: a guard is an entry in `Proto.gs` and
   costs the VM nothing while the global is unchanged, so there is nothing to merge there. What remains is compiled
   C, which tests `*R.gsbad` where a copy starts: merge those checks only if a measurement shows them.
6. **Digests.** *Recommend*: stages 0-2 and 5 "unchanged in plain mode" as a gate; stages 3, 4 and 6 may change
   the digest of a function that contains copies, recorded as a list of names with before and after; the string
   `lunula1` stays, since the meaning of no instruction changes.
7. **Functions that take *names*, and functions that name themselves.** *Recommend*: still not copied. The first
   needs the caller's names passed into the copy and interacts with `imp_cascade`; the second is a loop only when
   the global cannot change under it, which `(def f (memoize f))` contradicts. Both can follow separately.
8. **`imp_def`'s probes** analyse a `def` several times and keep `mx`. *Recommend*: out of scope; the pass does not
   run on probe analyses and no template is kept from them.
9. **Template memory.** One slimmed tree per small `defn`, for as long as the name holds it. *Recommend*: accept; measure on
   `tests/std` and the notebook tool, and keep templates only for functions under T nodes.
