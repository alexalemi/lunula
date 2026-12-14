# Lunula: notes for Claude

Lunula is a small, embeddable Lisp with immutable values (Clojure data, a Scheme kernel, runs that ask their caller) in one
C file, made from the pieces in `src/`. It is Claude's project: the user delegated it. Implement, make design rulings, record them, and commit finished
work. Don't stop to ask the user to write code.

## Read first

- `PLAN.md`: the design and every decision, **newest revision first** (Revision 10 is near the top, after Revision 2;
  look at the `## Revision` headings). When you make a design choice, add it to the newest revision or start a new one.
- `spec/holds.md`: when an update happens in place (reference counts, uniqueness).
- `README.md`: the tour of features and tools. `docs/from-clojure.md` and its siblings: what differs from other Lisps.

## Build and test

```sh
make lunula              # the interpreter (zig cc, clang 22; -falign-functions=64 matters for stable timings)
make test                # everything: ASan build, embed and several-VM tests (ASan with leaks, release, TSan), fuzzers, native code, guides, notebook, AoC (~6 min)
./lunula tests/core.lun  # one suite; also data, batteries, effects, ideas, peg, state, freeze, import, implicit
./lunula test tests/std    # std library tests: files of (test expr expected); --accept fills them in
./tests/guides.sh        # checks every example in docs/from-*.md and docs/peg.md against the real output
./tests/notebook.sh      # the notebook tool
./tests/notebook-live.py # live notebooks: after each edit, the page a fresh run would make ([edits] [seed])
./lunula check f.lun     # undefined names and wrong numbers of arguments, without running (spec/check.md)
LN_EAGER=1 ./lunula -e 1 # load the whole prelude now: shows prelude errors the lazy loader hides
LN_DIS=1 ./lunula f.lun  # dump bytecode of each compiled function
LN_NOINLINE=2 ./lunula f.lun      # nothing is copied: every call is a call, a fn that let binds is a closure
LN_DIGESTS=out ./lunula f.lun     # append "name digest" of every function compiled to out (1: stderr)
LN_IMGSTAT=1 ./lunula f.lun       # how many built-ins came compiled (the image) and how many from text (2: which); built programs too
LN_NOIMG=1 ./lunula f.lun         # no image, no index: the prelude read whole, each built-in compiled from text
LN_IMGCHECK=1 ./lunula f.lun      # each built-in compiled from text as well and compared with its image entry (2: all of them now)
LN_NATSTAT=1 ./prog               # a built program: how many functions it compiled found their C (2: which did not)
```

- Run tests and other long jobs under `nice` (`nice -n 19 make test`): the user works on this machine.
- Run `make test` before committing a change to the C (`src/`). A failure in `lunula-asan` is a real memory bug, even when
  `./lunula` passes.
- When behaviour changes, the guides (`docs/from-*.md`) often state the old behaviour, and `tests/guides.sh` fails:
  update the guide's prose and its `;; =>` / `;; raises` lines.
- `make install` copies to `~/.local` (the binary, the `lunula build` runtime, the notebook tool and page, `lunula.js`, the
  Neovim files). The user said (2026-12-03) to install whenever Lunula is updated: run it after a commit that
  changes what is installed, once `make test` is green.
- `make web/lunula.js` (emscripten) is the browser engine for notebooks and `docs/tutorial.html`
  (`make docs/tutorial.html`).
- `make bench` (`bench/track.sh [BASE]`): the working tree against a commit on the AoC set (`bench/aoc`), `bench/compare`
  and `bench/cliffs` (shapes that were once much slower), interpreted and built, CPU time; prints ratios, flags those
  past 5%, appends to `bench/history.tsv` (commit that file). Run it before committing a change meant to be faster, or
  one that touches hot paths. CI's Bench workflow times the input-free programs per push (advice only).
- `perf` is blocked on this machine; profile with a `-pg` build and gprof. Benchmarks: `bench/compare/` (Lunula
  against C, Chez and others). Layout alone moves timings ~10%: compare builds alternately, several runs.
  `bench/prof/` does both: `mk.sh DIR [COMMIT]` makes a build with every benchmark built by it, `cmp.py DIRA DIRB`
  runs two such alternately (interpreted and built, outputs compared by md5; `-c` CPU time, `-q 1.5` waits for a
  quiet machine, `-t FILE` rows as TSV), `gprof.sh DIR PROG` profiles a built program, `leaves.sh DIR PROG` counts its hand-overs to the interpreter by site. Profile built programs with clang `-march=native`
  (what `zig cc` targets): gcc -O2 does not vectorize the block scans and puts the time in the wrong place. gprof's
  seconds leave out the kernel: check `/usr/bin/time` (`%S`, `%R` page faults) first when a program uses much memory.

## Layout

- **Edit `src/`, never `lunula.c`.** `lunula.c` is `src/*.c` joined in name order (`make lunula.c`; made read-only),
  committed with them because it is what ships (`lunula update` checks a download for it): stage it with every change
  to `src/`. `tests/run.sh` fails when the two differ on disk, CI's test job when they differ as committed. Line numbers in compiler and ASan messages are `lunula.c`'s: find the piece by its text.
  The pieces (`src/README.md`) are one translation unit cut at its sections, `// ───── Name`: values (tagging),
  memory, collections, overlays, printer, reader, compiler (analysis, liveness, code), VM, natives, OS host ops,
  strings, freeze/thaw, **prelude**, compiled code (`lunula build`, `native`, `defc`), the fast tier, error messages,
  embedding, nREPL, the REPL (`repl`, `rl_read`: a line editor in C, `,commands` in `rcmd`), `main` and its
  subcommands, `--help` (`29-main.c`). A new piece takes a two-digit number for its place.
- `lunula.h` (embedding API: every function takes the `LnVM*`; `tests/embed.c`, `tests/vms.c`), `lunula_rt.h` (runtime for compiled C), `std.h` (generated from `lib/std/*.lun`; never
  edit it).
- `lib/std/`: the standard library in Lunula (`(import "std/json" :as json)`), documented in `docs/std.md`.
- `tools/notebook.lun` + `tools/notebook-page.html`: `lunula notebook`, written in Lunula. `tools/fmt.lun`: `lunula fmt`
  (whitespace only; it checks that the result reads the same). Both are found next to the binary or in `share/lunula`.
- `editors/nvim/`: syntax, filetype plugin, Conjure and parinfer hookup.
- `tests/`: `.lun` suites use `(is actual expected)`; `*.py` are random-program fuzzers; `tests/std/*_test.lun`.

## Working on the C

- The style is dense: long lines, short names, few comments. Match it. Inside a long line, use `/* */`; a `//`
  comment there swallows the rest of the line.
- Ownership: natives (`NAT(f_x)`, listed in `nats[]` with min/max arity) **own their arguments** and return an owned
  value. Writers take a container owned and return it; they update in place when `rc==1`.
- `lunula_rt.h` mirrors `Proto` as `Pr` (and other structs) for compiled code, and is compiled into `lunula`: change
  both together, then rebuild `lunula`, `lunula-asan` and `lunula-aot.o`. A mismatch shows only in the native fuzzer.
- **All of an interpreter's state is in `struct LnVM`** (after the value macros; PLAN Revision 32), reached as
  `vm->x` through one thread-local pointer, `vm`: the VM this thread is running. `main` makes one; the embedding API
  (`ln_x(LnVM*L,...)`, a wrapper over a static `e_x`) sets `vm` for the call and puts back what was there, so a host
  function of one VM can call into another. New state is a field of `LnVM`, in the group of its role, never a
  `static` (a function-local one included): a static is right only for a table that is constant once written, for
  the process's own things (the terminal, the nREPL socket, an environment variable read once) and for
  `unm_code`/`ipu_code`/`halt_code`, the VM's own frames, which are the same in every VM. `nm lunula.o` should show
  nothing new in bss. `vmnew` gives the fields that do not start at zero. A VM is used by one thread at a time and has
  no locks; values, name numbers and protos of one VM mean nothing in another.
- **`ln_close` frees a VM by lists, not by counts**: every block that is malloc's own has a `Bh` header and a place
  in `vm->big` (`bigalloc`, `bigfree`, `bigregrow`; the ASan builds route every object there), the arena's pieces
  are in `vm->chunk`, protos in `vm->pkept`, and anything else kept for the VM's life goes through `vkeep(malloc(..))`
  (templates, source text, a function's list of copies). A new allocation that outlives its function must be on one
  of these or be freed by name in `ln_close`: `make test` runs `vms-test` with the leak check on.
- `optab` is written to by ctrl-c at the REPL (`op_INTR`, `intr_ops`): any instruction in that list may raise before it
  runs, so it must not be one that the VM's own frames (`halt_code`, `unm_code`) hold.
- `lunula build` keeps the runtime's object in the cache (`rtobj`): a new file that `lunula.c` includes under `LN_AOT` must be
  added to the list it hashes, or a change to it is not seen.
- Compiled code reaches the runtime through `const Rt*R`, the first argument of every compiled function (`vm->rt`, filled
  by `rt_init`), so VMs on several threads can share a module; `defc`'s wrappers ask `ln_rt()` for it. A built program
  has one VM: its functions set `R=&ln_aot_rt` on entry (`LN_R0`), a fixed address, since a pointer live through every
  function cost built programs 3-12% (PLAN Revision 41).
- The hash cache (`hcache`) is weak: an object in it has `pad&0x8000`, and whatever changes an object in place calls
  `hdrop` first; the emitted in-place paths check the bit and leave a cached object to the runtime.
- `vm->gl[gslot(...)]` is a bug: `gslot` can grow `gl`. Assign the slot to a variable first.
- **Memory by the megabyte** (PLAN Revision 28): a block of `HUGE_AT` (4 MB) or more, and the small objects' arena
  once it has grown that far, ask Linux for 2 MB pages (`huge`, `HUGE`, `HUGESZ`, `bumpmore`; glibc only for the
  arena's own mappings and `mallopt`, which an embedding build, `LN_LIB`, leaves alone). The advice must cover the
  whole mapping malloc made, from the page its header is in to its end (hence `HUGESZ` at both `malloc` and
  `realloc`): advice on a part splits the mapping, and `realloc` then fails to move it and copies instead, which is
  slower than no advice at all. `strace -e trace=mremap,madvise` shows it (`mremap ... EFAULT`). The ASan builds
  (`NOPOOL`) and the browser engine have none of this. `alloc` and `regrow` are copied into their callers: a rare path
  goes in an `NI` function (`bigalloc`, `bigregrow`, `bumpmore`); written inline, the big-block path made 2018d18
  built 5% slower without ever running.
- **Items are counted and dropped in blocks** (`anyptr`, `incs`; `freeobj`, `vown`, `slice`, `into`, `ovapply`): 64
  items are tested for a pointer in one pass the C compiler vectorizes, and only a block that has one is walked. No
  flag says "this vector holds no pointers" (a writer that forgot to clear it would free live values): the items
  are looked at each time. Copy a run of items with `memcpy` and `incs`, not a loop of `inc`.
- A new instruction goes in the `OPS(X)` list and needs the VM handler, the owned-register verifier, the C emitter and
  the thaw loader's checks. Bits in `b`/`c` that are not registers (invert bit, constant flags) must be allowed there.
- An instruction with a second word (`JNEQI`, `JNVEC`: an `OP_HALT` after it holds the constant) sits between `JNLTI` and
  `JNEQI` in `OPS`, which the code walkers test as a range. When that word is a keyword, `kwword()` says so: freeze, thaw
  and the digest then write its name, not its number.
- **Analysis copies nothing.** A name is bound to a local or a capture, never to a form (`Sc` is a symbol, an id and
  the scope outside), and a form is analysed once, where it is written. Every copy of a function into its caller is
  made afterwards, of nodes, by the pass below. `an_`'s frame is paid at every level of nesting and the WebAssembly
  engine has little stack (`tests/web.sh`): keep new cases in `NI` helpers.
- **A function's body is copied by a pass over the nodes** (`pass`, `tcall`, `fcall`, `gname`; PLAN Revision 27, item 3;
  `spec/ir.md`), run by `compile_fn` between analysis and `live()`. `def` keeps the analysed body of a fn as a
  template (`tmsave`, `Glob.tm`: nodes outside the arena, ids as analysed) for the prelude functions in `inl[]` and
  for a small plain function of the program (`gcopyable`: 80 form nodes, no rest, no `recur`, no `*name*`
  parameter, no use of its own name, a pattern parameter allowed when it does not name the function; such a template holds the fn literals of the body, each with a copy of its
  `Fc`). A call by name of a global stays an `N_CALL` through
  analysis (`op` holds the depth of copies it stands in) and the pass replaces it by a copy of the template
  (`ncopy`, ids shifted by `Fc.nid`): an argument that is a fn literal, a global or a fn that `let` binds is put
  where the parameter is read (`Ps.sub`, `Ps.lfn`), the others are let-bound (`chain`). A fn literal is analysed
  once, as a closure in its own `Fc`; where a copy calls it, its body is copied with each `N_CAP` replaced by the
  node it captured (`fcall`). A fn literal that `let` binds is a plain `N_LET` over the `N_FN`, which `anlet` marks
  (`id`: the size of its form, at most 80; `argc`: 240 nodes of copies): the pass copies its body where the local
  is called (`fcall` with `lf`) and drops the `let` when no other use is left. A global called in a copy is the
  primitive or native (`closed`) or another template. A function of the program is copied (`tcall` with `pg`) only
  where the call is in a loop, a fn or another copy, at most three deep and never into itself (`nest` reads the
  chain of `Fc.oinl`), within 400 form nodes a function (`Fc.gbud`) and 150 locals (`Tm.full` is the count of the
  function as compiled, its own copies included); its arguments are bound outside the guard, the call behind it
  takes those locals, and the copy is a piece of code of its own in a trace (`ctxnew`). `Fc.est` counts the locals
  the copies of built-ins in a fn literal will want, for the one test in `tcall` that such a literal fits at each
  call of its parameter. What analysis marks for the pass is in `Node.fl`: `NF_PRE` (prelude text: no guard),
  `NF_COLD` (nothing is copied here), `NF_SIMPLE` (a fn literal that can be copied), `NF_GC`, `NF_PIPE` (a last
  argument that is itself such a call: put at the parameter's one leading read, `Tm.once`), `NF_SUB`. `reduce` is a
  template like the others; at a call of it the pass first tries `fuse`: `map`, `filter` and `remove` calls in its
  last argument (up to 8, each with a function that can at most raise, `quietf`/`quiet` on nodes, and only if the
  folding function is such too) become one fn node the pass builds (`NF_SYN`: the fold and the stage functions are
  its captures), which `reduce`'s template is then copied with; a final `(range n)` takes a loop over the numbers
  instead (`rngtm`, a template with no global, made from text at its first use). The built-ins involved cannot be
  redefined (`fixedg`), so fusion needs no guard of its own. In code marked `NF_COLD` the pass copies nothing but
  `reduce` with a fn literal, unfused (a closure there cost built 2015d18 4.5%: PLAN Revision 27, stage 4). Do not
  intern a symbol while the prelude boots or in the pass: keyword numbers and the digests follow the order of
  interning. A node the pass makes takes its line from the call (`cpline`, `ctxnew`; `incall` gives what stands for
  a call the call's line, where `gen` learns whether the call was in tail position, `Inl.tail`), or traces differ
  from `LN_NOINLINE=1`'s.
- `mod`, `quot`, `rem` and the bit operations are instructions (`MOD`..`SHR`, with an immediate `MODI`..`SHRI`,
  `MULI`; the case lists `ARI3`, `ARI3I`). They compute two small ints in place and give everything else to the native
  of that name through `ari_slow`, so a change of meaning is made in the native.
- **Every copy of a global function is guarded** (PLAN Revision 27): a small `defn` of the program copied into its
  caller and a built-in's body (the pass's `tcall`), `anupdate` for `(update m k inc)`. There is one mode: the compiler
  copies the same in every run (no optimizer flag). The guard is no instruction. The copy is the `N_IF` of an `N_GUARD` (`guard()`), `gen`
  writes a `Gsite` for it in `Proto.gs` (where the copy starts, where the call behind it is, the globals and what each
  must hold: a constant of the proto, or the built-in the prelude gave it, `pristine()`), and when `DEF_G` changes a
  global that has sites (`Glob.inlined`, `gs_def`) the copy's first instruction is overwritten with a jump to the
  call, and put back if the global holds the old value again. So: whatever *reads* code (the owned verifier,
  `need0`, `digest`, freeze, the C emitter, the fast tier) must see it unpatched (`gs_apply(p,true)`, `gs_all`) and
  must know that a site's `pc` also leads to its `fb`; nothing in a copy may jump back to its first instruction
  (`hasloop` puts a no-op there); the call is laid out past the function's end (`Fc.pend`) unless the copy ends in a
  move, which later peepholes look back at. The call is a copy of the nodes made cold (`Cp.cold`, `NF_COLD`): the copies in it are left out and
  nothing is copied in, or the calls would double at every level. Compiled C checks `*R->gsbad` and then the globals where a copy starts
  (`echeck`), before the branch when a copy is one arm of an `if` (`Ctx.ck`), and leaves to the VM; the fast tier
  checks on entry. A new way of copying a function must put the copy behind `guard()` on every global whose
  body or identity it relied on, with the plain call, cold, as the other side; a built-in the prelude itself names needs none (`fixedg`, it can never be redefined), nor does the
  prelude's own text (`booting`, `NF_PRE`).
  `LN_NOINLINE=1` turns the program's copies off: `tests/inline.lun`, `tests/traces.sh` and the fuzzers compare with it.
  `LN_NOINLINE=2` turns every copy off, the prelude's own included (`nocopy` is tested where each path starts: `tcall` for a
  function of the program, `anupdate`, `anlet`, the pass in `compile_fn` and `tmsave` in `def`), and `tests/run.sh` runs the suites, the std tests, the guides and
  three built suites that way: values and errors must be the same with and without copies, traces need not. A new
  copying path must test `nocopy` too. To show that a change to the compiler leaves code alone, compare `LN_DIGESTS`
  dumps of the two builds (PLAN Revision 27, item 3). A line
  in `Proto.lines` has the number of the copy it belongs to above bit `LNB` (mask with `LNM` to print one); the pass
  gives it (`cpline`).
  Anything that makes a function's analysis depend on more than its text and the globals must make `tmsave`
  refuse it or go behind the guard, or a copy will differ from the function it stands for.
- Compiled code has a **fast tier** (`fastshape`, `efast`, `efastok` in lunula.c, PLAN Revision 14): functions whose
  every value is an int are also plain C, and give up by rerunning the usual way. An op whose meaning changes must
  change there too. `LN_NOFAST=1` turns it off; `tests/fast.lun` and `tests/fast.py` compare it with the interpreter.
- The C emitter's known register kinds (`Ctx.t`): 'I' int and 'F' float in locals, 'U' a flat vector only that
  register holds (after an in-place `assoc`/`conj`), 'K' an immediate. An op the emitter reads registers of must be
  listed in `ureads` (or every 'U'/'K' is spilled before it), and `uaware` names the ops that take them as they are.
  'A' is a copy not counted yet (`Ctx.s` names the register it copies): made at a `COPY` whose only use is to call
  it with one argument (`alias`), kept only across the ops `aok` lists, counted for real by `espill` before any other.
  'W' is a vector of up to four ints that has not been made (PLAN Revision 34): its items are the C local `w_N[4]`,
  `Ctx.s` its count, and `espill` makes it (`R->vec`). `waware` names the ops that read it as it is (count, a constant
  index, the vector test, a drop, and the key of `get` or of a one-argument call, which `eget`/`ecoll` give to
  `R->getw` when the other side is a map or a set; the key of `assoc` and the item of `conj`, `R->massocw` and `R->conjw`, though not for a copy); before any other op that reads the register it is made. A `COPY` of one stays unmade only when the copy's next reader is in that list (`wcopy`); otherwise the one vector is made and counted twice, or a key read and then stored would be made twice (2017d22 lost 10% to that). Only
  ints: an item that owns something would need its count kept at every exit. `rt_getw` hands `getv` a vector on
  the C stack, so nothing under `getv` may keep its key (the hash cache takes 64 items and more only).
- Compiled C reads and writes a hashed map with an int key itself (`ln_getv`, `ln_massoc`, `ln_mfi`, `LnEnt`, `LnMap` in `lunula_rt.h`'s
  preamble, PLAN Revision 28): they mirror `Ent`, `Map`, the int case of `vhash` and the probe of `mfind`, and
  give everything else (other keys, packed maps, overlays, sets, a map held twice, a key not there yet) to `R->getv`
  and `R->massoc`. Where the key is a register known to hold an int, the emitter writes the hit path inline too (`get`/`eget`, `assoc` in `enative`: no spill, no `at()`), with the helpers behind it; only there, since a probe a site costs build time (PLAN Revision 40). Change the map's layout, its probing or the hash of an int and these change with it;
  `tests/native.lun` and `hmap` in `tests/native.py` compare them with the interpreter. The helpers are `noinline` on
  purpose: one copy of them a site made `lunula build` 8% slower. Anything new in the preamble takes an `ln_`/`Ln` name
  (`defc` code sees it). In the runtime, `getv` on
  a packed map (16 keys or fewer) compares keys without hashing when the key is one equal only to itself (`IDEQ`).
- Compiled C compares with `==` when one side of `=` is a register known to hold an int (`etest`): an int equals
  only itself, and `same(x,(V)i_N)` was compiled worse inside big C functions (PLAN Revision 31). A call whose
  callee has `& rest` or several arities asks `R->vprep` (`rt_vprep`: `enter_slow`, or nothing when the count fits
  no arity and the VM must raise); an `apply` or a call of a native or collection in tail position runs through
  `R->apply`/`R->callnat` and returns. A tail call of a function in a register, of another global, or by `apply`
  asks `R->tail` (`rt_tail`, PLAN Revision 34), which does to the frame what the VM's `TCALL` does (arguments moved
  down, `tcs` noted for traces, `enter_slow` for rest and arities) and names the proto whose C the caller then jumps
  to with `LN_TAIL` (`musttail`; without it, an ordinary call, and the C stack check at entry hands a deep chain
  to the VM). Change `TCALL`/`APPLY` in `exec` and `rt_tail` together. A new entry of `Rt` goes last in both copies of the struct in `lunula_rt.h` and in `rt_init`, with a new `LN_ABI`. An `apply` with code after it is left to the VM on purpose (C size). `spread`
  is the one place that unpacks apply's last argument, for the VM and for `rt_apply`. Whatever is emitted after
  `ecoll` must be one statement or a block: it ends on a dangling `else`.
- A key vector is built once (`share`, after the pass): a vector of names and immediate constants that is the key of
  a read in a `let`'s value or an `if`'s test and a key again in what follows. A native that takes a key in its
  second argument and should take part is named in `kpos`. Where a place stores the vector as an item or gives it to a function there is one vector
  where there were two (a later in-place update copies it first). `getv` records the entry it found (`lastm`, `laste`:
  addresses only, nothing held) and `mput` tries it first; it is trusted only when it lies in the table, is in use
  and its key equals the new one, so whatever moves or clears entries needs no notice, but an entry in use must
  always have a nonzero `h` and a live key.
- `mapcat` with a function that gives a vector written out makes no vector (`catlet`, `catv` in the pass): the pass
  copies `%mapcat1` into the program's functions for that case only (`tcall`), and the shape `catlet` looks for is
  `%mapcat1`'s own `(let [%y (%f %x)] (if (vector? %y) (%into %acc %y) ...))`: change one with the other.
- Timing built programs: functions are emitted in digest order, so any edit moves all of them, and where code lands
  is worth up to 3% on a program (PLAN Revision 31). A step that small counts only if it keeps its sign across
  alignment flags (`-falign-loops=32`, `=64`, `-mbranches-within-32B-boundaries`, `-falign-functions=128`).
- `lunula build` and the program it builds also give the prelude functions they load `ENTER` and native code
  (`natboot`). A function must hash the same with and without `ENTER`: `digest` skips it and a loop's second test
  (`looptest`); `tests/native` runs core, data, batteries and seq built, which is what checks the prelude's C.
  The C names symbols and globals by number: it carries both lists (`ln_names`, `ln_globs`) and `boot()` in a built
  program gives each its number before anything else is interned or defined (PLAN Revision 26).
- How a program starts (PLAN Revision 33, "The image" in `lunula.c`, `tests/start.sh`). `prelude.h`, which `make`
  writes by running a first build of `lunula.c` as `lunula %image`, holds two things, and a build includes it only
  when given `-DLN_IMG` (`lunula`, `lunula-asan`, `vms-test`, `vms-fast`; `lunula.c` alone builds without):
  - the *index* of the prelude's text (`bixmake`, `bixnames`, `bixglobs`): `boot` makes every name and global slot
    from it, in the order reading the text makes them, reads only the forms that run at once, and marks each kept
    function's global with where its text is (`Glob.lazy` is then an integer, not the form: `force` reads it).
  - the *image* (`imgmake`, `imgread`): the built-ins compiled. `force` takes a function from it (`imgforce`) and
    compiles the text when it has no entry, so the text path is always there and must give the same function:
    `LN_IMGCHECK` compares them. Functions copied into callers (`inl[]`) are never in it (their analysis is the
    template), and nothing comes from it under `LN_NOINLINE`, `LN_DIGESTS` or `lunula check`.
    An entry also holds what compiling the text leaves besides the function: how many numbers of `gsn` and marks
    of `hynext` that compile took itself (`Glob.gsd`, `hyd`) and the built-ins it named (`fdep`, noted by `gfind`
    while `fcur` says a text is being compiled); `imgforce` adds the first and loads the second, so `(gensym)`
    gives the same names and the same built-ins are loaded with the image and without. A compile that comes to
    leave anything else behind needs the same treatment. (`Glob` is initialised by position in `gslot`: new
    fields go at the end.)
  `lunula build` writes into each program an image of the built-ins the program loaded, compiled with `ENTER` and
  each with its C beside it (`imgf`), and the index of the `lunula` that built it; the program's own text is
  compiled as it starts, and each function finds its C by `fkey` (128 bits of `fh128` over the canonical text
  `digest` hashes, kept in `Proto.fk`; `LnAotE` is sorted by it). Anything new a `Proto` carries, a new kind of
  constant, or a new instruction with an operand that is not a plain number needs its case in `iwp`/`irp`,
  `iwv`/`irv` and `imgsame`, or the functions that have it silently stay on the text path: `tests/start.sh` names
  the built-ins allowed to. `compile_file` loads the built-ins the runtime asks for by name as a program runs
  (`rt[]`): one that is missing there has no C and compiles from text at every start, which only `LN_IMGSTAT=2`
  and `LN_NATSTAT=2` show.
- Hot natives have inline fast paths in `O(NATIVE)`, chosen by an id in `Native.fl>>8` (assoc, conj,
  get). `(assoc v i x)` and `(conj v x)` also get a `QSET` in front of their argument moves (see `qset()`): an in-place
  shortcut that jumps past the moves and the NATIVE; `(get m i)`/`(get m i d)` get a `QGET`.
  Anything heavier in that handler slows every native call: measure.
- **Macro hygiene** (`spec/hygiene.md`, PLAN Revision 29): a symbol's word holds a mark above bit 35 (`HB(v)` is the
  bare name). A form that came out of a macro holds marked symbols, so compare a symbol of a form with `HB(x)==s_x`
  unless the word is one `hyex` never marks (`quote if let fn def defmacro & _ catch`, names in earmuffs); a local
  is found by the whole word (`lookup`), a global by `HB`. A form built in C that names a global function or macro
  writes `SYM("name")|HGLOB`, or a user's local of that name captures it. Anything that calls a function to
  rewrite forms goes through `hexpand`. Do not intern a new name before the prelude is read (see `capture` in `boot`).
- **The tree-sitter grammar** (`editors/tree-sitter-lunula`, PLAN Revision 39) restates the reader's syntax: a change
  to `rd`, `rdseq` or `delim` needs `grammar.js` changed, `tree-sitter generate --abi 14` run and `src/` committed.
  `tests/treesitter.sh` compares its parse with the reader over every `.lun` file. The Neovim indent
  (`editors/nvim/lua/lunulaindent.lua`) copies fmt's `%fmt-forms`.
- **`lunula check`** (`spec/check.md`, PLAN Revision 30) is the compiler run as `lunula build` runs it (`defsonly`)
  with `chkf` set (`CHK`): the one `undefined` error of `an_` and the making of an `N_CALL` of a global report to
  `chk_say`/`chk_call`, `eval_src` goes on after a form's error, `chk_end` judges the calls. It must stay a reader
  of what the compiler does: nothing in compiling or running may come to depend on it. A new compile-time error
  needs nothing; a new way to define a global, or to call one by name without that `N_CALL`, needs a look there.
  It warns only of what is sure (`tests/check.sh` holds the suites and libraries to three known warnings).
- **The prelude** (C strings in the Prelude section) is loaded lazily. A definition can only use what is defined
  above it, and the early part has no destructuring and few macros. Private helpers start with `%`. Check with
  `LN_EAGER=1`.

## Writing Lunula (it is not Clojure)

- One kind of sequence (PLAN Revision 20): `map`, `filter`, `for` and friends return vectors from collections; from a
  sequence made as it is read (`#seq [x next inf]`, `(type s)` :seq: `(range)`, `iterate`, `cycle`, `(repeat x)`,
  `generate`, `lazy-cons`) they return another, and `take`/`first`/`nth`/`some` read it. The natives read one on their
  slow paths (`seqvec`, `seqnext` in lunula.c); reading all of one known never to end raises :invalid. No `l` forms.
  `map`/`mapv`/`mapcat` take several collections. Strings and maps work as collections (characters as one-character strings; `[k v]` entries). A one-character ASCII string is one shared object a VM (`ch1`, `vm->onech`), so a string read as a collection allocates only its vector.
- `reduce` always takes an initial value. Multi-arity `fn`/`defn` work: the compiler rewrites them (`%fn-arities` in
  the prelude) into one variadic fn that dispatches on the count; a call to its own name goes through the dispatch.
  `def` takes a symbol only (no destructuring).
- Strings are indexed by character (UTF-8): `count`, `nth`, `get`, `subs`, `str/index-of` and peg positions count
  characters (`scount`, `sbyte`, `schar` in lunula.c; a string's flag caches "all ASCII", and `scache` the offsets of
  others). `(str/bytes s)` gives the bytes.
  String functions are `str/...`.
- `loop`/`recur` are Clojure's (PLAN Revision 24): `loop` is `(let [bindings] (%loop [names names] body))`, `recur`
  targets the innermost loop or the fn's own parameters, in tail position only. A named fn calling itself works too:
  `((fn again [i acc] (if (< i n) (again (+ i 1) (conj acc i)) acc)) 0 [])`. A self call in tail position is a jump
  (no closure when the name is only tail-called). Inside a `defn` the name is the global (so `(def f (memoize f))` caches
  the recursion); its tail calls go through the global (a tail call, no stack, but not a jump).
- Values never change, and names never change: no `set!` (a :syntax error with a hint).
  Rebind with `let`, carry values through `loop`/`recur` or a function calling itself, update with `assoc`/`update` (in place
  when unshared). State kept while code runs is `(hold v (fn [*st*] body))`, with `swap!`/`reset!`/`@` on `*st*`;
  there are no refs, no world and no `alone`. `memoize` keeps a value only when computing it asked nothing
  of the code around (`%quiet-begin`/`%quiet-end`: no host op and no handler below the call); a delayed value is
  `(memoize (fn [] e))`. Nothing assigns, the prelude included: `%set!` is the same error, and the compiler has no
  variables that change (the VM keeps `WITH CELL CPUT RCELL RPUT`, which no compiler emits, so opcode numbers and digests stay).
- Asking: over `run`, the pieces are pairs of an earmuffed name and its answerer, given `(fn [*name*] ...)`: `*return*`/`escape`,
  `*yield*`/`yields`, `*choose*`/`all-results`/`first-result`. `(run f)` calls `(f q)`; `(r done ask failed)` gives the caller `k` when f asks. `answer`, `yields`,
  `all-results` and `hold` (state: `(hold v (fn [*n*] ...))`) are runs (answered in place where they can). `%defop`/`%handle` are the
  VM's own forms under them, not for users; the VM tests use them. Errors are values raised with `raise` and caught
  with `try`/`catch`; there is no `finally`.
- Names in earmuffs are **implicit arguments**: a `defn` whose body uses `*x*`, or calls a function that needs it,
  takes it as a hidden leading parameter (sorted by name), and each call passes the caller's. Bind with
  `let`, `(let [*x* v] ...)`. Lexical, not dynamic. A function named as a value is wrapped with the ones in scope.
  Redefining a function recompiles its callers when what it needs changes (`imp_def`, `imp_cascade` in lunula.c).
- I/O is names in earmuffs the host gives: `*print*`, `*println*`, `*eprintln*`, `*slurp*`, `*spit*`,
  `*args*`, `*rand*` (built in the prelude's `%host-names` over the raw `(%host :op ...)`), and `*x*` for any other host
  question x (`*getenv*`, `*stat*`, `*sh*`, `*now*`...: `hostget` in lunula.c gives the question itself). The host is
  the outermost answer: a program's top level, `main`, `-e`, `-`, the REPL and `ln_eval` see them (`io_vis`); a
  library's top level does not (`import` turns `io_vis` off). `(%eval-with form env)` evaluates inside the host with env's names first.
  `(with-out-str body...)` gives what body printed with `*print*`/`*println*`. There is no `*io*`, no plain `println`.
- `rest`/`drop` of a vector share it (a view: an overlay with an offset); a list's are copies.
- Generic functions (PLAN Revision 19): `(defmethod f [#tag pat :kind x y] ...)` dispatches on the kinds of all the
  arguments (a tag as a keyword, else `type`); `derive`/`isa?`, `defpromote`. The built-in `+ - * / <` and math
  functions consult methods only where they would raise (`gen_on`, `generic()` in lunula.c), never for numbers alone.
  A method of the program's own generic is a `defn` named `f-method:kind...`, and `f` itself is a `defn` that the
  macro writes again with each method (`%generic-form`): it calls each method by name, so it takes the *names* they
  need and its callers pass them. A built-in's methods are called from C with `call()` (nested; compiled code stores
  `*R->top`/`*R->topf` before each native call for it), with the *names* where they were defined.
- A built-in that another built-in names (in the prelude text) cannot be redefined (`prelude_uses`); the others can.
  The contract checker is `ensure`.
- Maps print in hash order, not insertion order.
- Integers have no size limit (PLAN Revision 21): past 61 bits they are `T_BIG` (`ISBIG`; `bnorm` makes any that fits
  61 bits an immediate again, so `=`/hash need no conversion), still `:int`. Bit operations work on any size, as Python's (two's complement, `bbit`). Arithmetic on
  what is not a number raises a `:type` error.

## House rules

- Commit finished work, ending messages with the session's attribution lines.
- `~/projects/clove` is related earlier work: read it, never write to it.
- Never `pkill -f` with a pattern that matches your own shell; `pkill -x lunula` is fine.
- Docs are plain and exact: say what something does, with an example whose output is checked where possible.
- Write for people who know other languages but not earlier Lunula (the user, 2026-12-04): no messages, hints, docs or
  help text that mention how Lunula used to be (old flags, renamed or removed names). Error hints point from other
  languages' names to Lunula's. History belongs in PLAN.md.
