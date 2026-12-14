# Lunula: performance plan (draft 1; the revisions below are current, newest first, 2026-12-02)

Clojure's data on Scheme's kernel, with every mutable thing removed. Four rules:

1. Everything you can hold is an immutable value; values cannot form cycles; RC replaces GC.
2. If nobody else holds a value, an update happens in place. Promised by the spec.
3. State, errors, generators, async, generics and I/O are one feature: a call whose
   meaning comes from the surrounding code. The host is the outermost layer.
4. Compile time is pure code run early. Macros are functions; functions are copied per argument type.

Most of the speed here is decided in the spec. Sections are ordered by dependency:
each one constrains those after it. Evidence labels: **[M]** measured here,
**[D]** design argument, **[?]** open, needs an experiment.

## Status (2026-12-02)

**V0 works**: `lunula.c` (about 600 dense lines, 75 KB stripped), `make test`. Reader, macros, last-use
compiler, register VM, refcounting, flat canonical collections. No handlers yet.

Decided: `+` closed on built-ins, open on a miss; hash-order maps; no lazy seqs (reversed in Revision 20); integer
overflow performs an operation that raises by default; C built with zig cc. Also ruled: code
lists are vectors with a flag, so there is one sequence type; functions cannot be map keys
(address hashes would make order irreproducible).

Experiments (`experiments/`):

| | Result | Verdict |
|---|---|---|
| E1 adaptive maps | unique updates 1.0-1.4x the plain flat table (8.9 vs 6.3 ns at 1K, 39.8 vs 28.5 at 1M); alias-each 147-771 ns from 1K to 1M; alias-once chain 1.0x to 1.35x of unaliased | pass, with **credits** replacing one-way thaw (below) |
| E2 words | self-tag vs NaN-box, through memory: int 1.28 vs 2.96 ns, float 6.93 vs 4.66 ns. Freelist-boxed floats were 5.36, faster than self-tagged here; self-tagging is chosen for ints and for allocation-free float vectors | self-tagged, int61 |
| E3 yield by writing out | generator 9.5 ns/item at every depth 4-22; check costs +11% over opaque calls, 2.0x over calls the C compiler can optimise (E3b) | **check gate missed** (<=10%). Overridden, conditional on the ruling in section 3 that arithmetic never yields, so fib-like code carries no checks; V3 must show it |
| E4 RC cost | fib +4%, int-vector sum about +13% in a stripped-down VM; a bare heap field read with inc/dec and no dispatch is 0.31 -> 0.73 ns (2.3x), which native code must elide | pass (<=25%) |

E1 credits: a unique update earns 1 credit; a shared update may copy flat by spending n, else
it thaws the object to a trie; n unique updates on a trie turn it back to flat. Every O(n)
step is prepaid, so both directions are amortised. This fixes the alias-once loss in section 5.
E3: only frames created since the last resume are written out, so deep generators cost about 1.5 frames
per item, not one per level; the section 4 worry is resolved.

V0 gates, whole process: startup 0.6 ms (<=2, met). fib(32) 52 ms (<=120, stretch 70, met). 1M map
updates 43 ms (<=50, met; one native call to `mod` and one closure call per step). **Alias held
each step: failed in V0, fixed in Revision 2**, 1.55 s for 20K steps (about 77 us each) since V0 has no tries; that is V1's E1 port.
Sieve 2M: 129 ms (LuaJIT -joff 53, Lua 5.1 111, Janet 123, bb 1628, clove 4016).

Known V0 gaps: an error leaks whatever the live frames held (needs liveness maps, V1); REPL forms
are never freed; inserting in hash order into a growing map can cluster (trie fallback, V1);
1-arg `-` of 0.0 gives 0.0; loop inits cannot see earlier loop names; `gensym` is a counter, not
yet a compile-time handler; closures do not move captures out (section 1 says they should); `update` is a
special form with no function value and there is no `apply`; a global must be defined before code
naming it compiles, so mutual recursion needs a prior `def`; `call()` is safe only while the VM is idle (fix before
handlers or host callbacks); the 64-bit hash tie-break is untested (a mutant of it survives); numeric misses raise instead of performing; no embedding header.

Testing: `tests/fuzz.py` compares random programs with babashka on release and ASan builds and
checks that live-object counts balance. `tests/maps.py` checks large maps against a Python dict and that
order depends only on contents. Count drift on capture-free functions, invisible to both, has its own test. Seven deliberate compiler/runtime mutations were each
caught by seed 1; an unmutated control passed.

## Revision 2 (2026-12-02): the author's feedback

Where this conflicts with older text below, this wins.

**Rule 1, values.** Added host-held top-level state: `(defstate name init)`, `(state name)`,
`(set-state! name v)`, `(update-state! name f args...)`. The name is a slot owned by the host
and is not a value, so it cannot be stored, captured or put in a cycle. Updates are transactional:
the old value stays until f returns, so an error leaves state unchanged. Cost: the value is shared while f
runs, so big values go through an overlay instead of in place. Re-entry is an error, as is use inside a macro.
Trees (40 x depth 16): 209 ms interpreted; SBCL native 61, LuaJIT 299, -joff 355, Janet 749, bb 745, Lua 5.1 2182.
Parity with native collectors needs native code; OCaml and compiled Chez were not available to compare.

**Rule 2, one owner.** Now bounded for shared values too. Over 64 elements, a write to a shared
value makes an *overlay*: the flat base, kept as it is, plus a persistent tree of changes (pages
of 32 for vectors, entries for maps). **Writes to a shared value are amortised O(log n)**; the first write after sharing no longer pauses. Sole
ownership of the base folds the changes back in; n writes to one overlay pay for a new
flat copy (a single O(n) step, prepaid). Two keys with one 64-bit hash also force a flat copy. This replaces E1's thaw-and-credits design in section 5, which paused for O(n) on
first share. Costs: a base is kept alive by its overlays; whole-value operations (printing, hashing,
`entries`, `reduce` over a shared version) flatten once, O(n), the same order as the walk.

1M updates, one alias held each step: map 267 ms (gate 400, was 77 us a step), vector of 100K 228 ms.
Alias taken once and then 1M unique updates: 20.7 ms against 21.4 never aliased.

`(recur (pop s) (peek s))` copied on every step (1,000 for 1,000). Arguments are now evaluated
in three groups: everything else in source order, then *pure writers*, then plain locals. The copies are gone. **The
order of errors among arguments is unspecified**; effects keep source order. Not covered: a writer
containing a call, as in `[(conj s (f x)) (peek s)]`.

**Rule 3, ask the stack.** Narrowed to state, errors, generators, async and I/O, with `finally`.
**Generic functions are split off**: `+` cannot be rebound and I/O cannot take methods, so treating
them as handler operations bought nothing. Generics become a separate table keyed on a type tag, filled while a
module loads and then sealed; the built-in miss path consults it. This reverses the "open on a miss through
handlers" half of decision 1. Arithmetic can now only return or raise, which is a cleaner basis for dropping
yield checks (E3) than the old ruling.

**Rule 4, early run time.** Evaluating a small expression tree takes 358 ms per million against 22.5 for its
hand-specialised residual, 28x net of loop overhead (`bench/static.lun`). So V2 starts with a
`^static` parameter (evaluate what depends on it at compile time, unfold, memoise on the argument's
value) and not with argument types. Gate: the specialiser gets within 1.5x of the hand residual.

**Small model, big optimiser.** The 100 KB binary and 748-line file exclude the optimiser. Lua's source is
the yardstick for the runtime only; budget the optimiser separately and expect the whole to be larger.

**AoC ports** (`aoc/`, 12 programs, all agree with babashka):
- Speed against bb, whole process: 2015d06 52 vs 130 ms; 2015d18 97 vs 348; 2017d05 1.25 vs 6.5 s; 2017d06 8 vs 88 ms.
- Destructuring, `for`, set literals, `apply`, `split`, `parse-int` were needed by nearly all; added.
- Early exit from `reduce` is missed; that is the first job for abortive handlers.
- Memo atoms became maps in a fold, and a token atom became `[value rest]` returns. The second is clumsy; state handlers should fix it.
- Mutual recursion needs a dummy `def`. Worth fixing: resolve globals at link time.
- Infinite sequences (`cycle`, `iterate`) all became loops without trouble.
- **Pipelines: eager vectors, not bare functions.** A lazy pipeline that is just a function cannot be printed,
  counted, compared or hashed, and reruns its work on every use. `map` and `filter` return vectors; the
  optimiser fuses them. `range` should become a compact value. Generators stay for on-demand work.

Next: (1) reentrant `call()` and cleanup of live frames on error; (2) abortive, tail-resumptive and
general handlers with `finally`; (3) sealed generics; (4) `^static`; (5) shapes.

Testing added: `tests/versions.py` (many live versions against a Python model, both builds, leak check).
Nine mutants of the new code: six were caught at once, three survived. The tests were strengthened until those three were caught too.

## Revision 41 (2026-12-14): a contributed branch taken in

neon's `fix/improvements` (one commit, 15560bb) came in whole after review. What it brought:

- **A weak hash cache.** An object in `hcache` is marked (`pad&0x8000`) and holds no count of it, so being hashed no
  longer stops a value being changed in place; whatever changes an object in place calls `hdrop` first (vectors, maps,
  overlays, `pinplace`), and the emitted in-place paths check the mark. Reader line numbers stay under 32767, clear of
  the bit.
- **Compiled code takes the runtime as an argument** (`const Rt*R`, `LN_ABI` bumped) in place of a static copy in
  each module, so VMs on several threads share native code; the `natvm` lock is gone. `defc` asks `ln_rt()`.
- LND1, a freeze format for plain data; `for` fused into the `reduce` around it; the uncounted alias (`'A'`) taken
  through `get`; stdlib hardening (`fs` checks links with `lstat`, `http`, control characters in `json`); macOS
  portability and a macOS job in CI that `tested` waits for; more of the embedding API; warnings fixed.

Rulings on taking it in:

1. **Built programs read the runtime at a fixed address.** As contributed, the pointer argument stayed live through
   every compiled function and cost built programs 3-12% (`vk` 1.08, 2016d12 1.12-1.16, 2022d20 1.05; interpreted
   unchanged). A built program has one VM, so its functions set `R=&ln_aot_rt` on entry (`LN_R0`, written only when
   `lunula build` emits); the compiler then treats `R` as a constant, as it did the old static. Code compiled in a
   running lunula keeps the argument, which is what lets VMs share it. After: 2022d20 0.98, `vk` 0.99, 2016d12 1.05.
2. **The rest of 2016d12's cost stays.** About 2.5% is the mark checked before an in-place `conj`; it is what makes
   the cache weak, and a cached vector changed in place would give a wrong hash.
3. **`rcmd` is `repl_cmd`.** macOS's `unistd.h` declares `rcmd`, so the REPL's own did not compile there: the first
   run of the new macOS job failed on it.

## Revision 40 (2026-12-12): no cliffs, a kept record of speed, maps measured, the source in files

The author asked what to improve and then for four things: take away the places where a natural spelling is much
slower than another, time real programs at every change and keep the history, find what makes maps slow, and split
`lunula.c` into files.

1. **Cliffs.** Measured first; two of the three listed in the warts had gone or were not what they seemed.
   - `(v k)` in an update chain (AoC 2020 #2) costs what `(get v k)` does, interpreted and built, under every
     `LN_NOINLINE` (the swap repro 30 ms either way; the day-23 chain 40/39 ms). Nothing to do but keep it timed.
   - `memoize` with a big argument (AoC 2025 #1, 140x on day 10): the big value's hash was already kept (`hcache`).
     The cost was `%cput`'s `reaches`, which walks the key to make sure the cache cannot come to hold itself, at
     every new entry. Now a vector or map of 64 items or more that holds only data (no fn, cache, run, tagged value
     or form at any depth) is marked so (`inert`, the byte `in` beside the hash in `hcache`; kept only while the
     cache holds the value, so the value cannot change), and `reaches` stops there. A key that holds a function is
     walked as before. Only such a verdict is kept: a cache is the one value whose contents change. 26 to 100 us a
     call became under 1 us; `bench/cliffs/memo.lun` 556 to 35 ms.
   - `vec` of a view (AoC 2020 #3) never copied: `vec` returns a vector as it is, and a view is one. The 1.3x was the
     call. `vec` is now among the built-ins the compiler copies into callers (`inl[]`); 192 to 172 ms on the
     repro, where no `vec` takes 162.
   - `(def g (memoize f))` where `f` uses an earmuffed name stays refused (a design limit with its message): such
     a function is given the names in scope where it is named, and a memoized one would have to key on them.
3. **A record of speed.** `make bench` (`bench/track.sh [BASE]`) builds the working tree and a base commit with
   `bench/prof`, runs the 16 AoC puzzles, `bench/compare` and the new `bench/cliffs` (one program per former
   cliff) interpreted and built, alternately, best CPU time (now from `getrusage`: `os.times` counts 10 ms ticks),
   flags ratios past 5% and appends the rows to `bench/history.tsv`, which is committed. The AoC inputs are not in
   the repository (the repository is public), so CI's Bench workflow times only the input-free programs, HEAD
   against HEAD~1, into the job summary; shared runners are too noisy for a gate, and it does not hold back
   `tested`. The first run of it, this revision against 1752e88: geometric mean 0.91 interpreted, 0.90 built,
   all of it the two cliffs; 2017d22 showed 1.21 once and 0.98 over seven runs (noise, as before).
2. **The source in files.** The C is now `src/`, 30 pieces cut at its section lines (and at `main`), and `make`
   joins them, in name order, into `lunula.c`, byte for byte the file it was (checked with `cmp` against the commit
   before). Ruled:
   - `lunula.c` stays committed, made and never edited. Every installed Lunula updates itself with the
     `install.sh` it was installed with, and that script takes a download of the `tested` commit to be Lunula only
     if it has `lunula.c`; a repository without it would end `lunula update` for every existing install. It also
     keeps the one file a reader can fetch, and old and new commits alike can be built from `lunula.c` (`mk.sh`).
     The cost is each change in two places in a commit; `.gitattributes` marks it generated, so diffs show the
     pieces. `tests/run.sh` fails when it is not the pieces joined, and `make` writes it read-only, so an edit made
     to it by mistake is caught; `make` joins them again before that test runs, so CI's test job first compares
     the pieces with `lunula.c` as committed, which is what a download builds.
   - Plain joining, no `#line`: the file that ships reads as before, and messages give `lunula.c`'s lines.
   - The pieces are one translation unit, not separate ones with headers: nothing in the C changed to make the
     split, and `#ifndef LN_LIB` still runs from the embedding piece to the end.
4. **Maps, measured.** `bench/compare/map` (5M `(assoc m k (+ 1 (get m k 0)))` over 100003 int keys) was the target:
   ~172 ms interpreted, 108 built, where C's own loop takes 10. gprof of the built program: `ln_getv` 80% of the
   time; interpreted, half of it on the probe line of `mfind`. Three quarters of lookups end at their first slot.
   Timed by key count (1009 / 10007 / 100003 / 1000003): interpreted 0.11 / 0.14 / 0.16 / 0.60 s, built 0.05 / 0.09 /
   0.11 / 0.36, C 0.00 / 0.01 / 0.01 / 0.10: the gap is a cost per operation more than the cache. A C replica of
   the table (`fmix64` of the key, probes kept in hash order, load at most 2/3) took 10 / 40 / 170 ms at 1009 /
   100003 / 1000003 keys: at the program's size the table itself is a third of the built time, the rest is around it.
   - Kept as it is: the hash of an int and the load. A load of 1/2 or 1/4 gained nothing; a cheaper hash of an
     int (no `fmix64`) 20% at a million keys and nothing below, and it would change the order maps print in, which
     programs and tests see. Not worth that.
   - Done: the C emitter reads and writes the table itself where the key is an int it knows. `(get m k)`/`(get m k
     d)` on a hashed map, and `(assoc m k v)` on one only that register holds with the key already in it, run with
     nothing spilled and no `at()` (nothing there can raise). Anything else takes the old path. This is a probe a
     site, which Revision 28 refused for the helpers (8% on `lunula build`); written for an int key only, it is 18
     sites in 2017d22 and 28 in 2023d17, whose build takes 4% longer (9.45 to 9.83 s; 2017d22 the same). Built `map` 108 to 93 ms (0.86; 0.89 in the full run), `bench/cliffs/vk` 0.86, no built program slower; geometric mean of the 25, built, 0.98.
   - Not done: the map of `(get m k d)` is a copy counted before the read and dropped after it (`alias` makes an
     uncounted copy only for a call of the copy); `getv` handing its entry to the `assoc` after it in compiled code (5 to 10% at 100k keys by hand, 0 at
     1k), and a table not sorted by hash.

## Revision 39 (2026-12-12): a tree-sitter grammar

The author asked for a tree-sitter parser. `editors/tree-sitter-lunula/grammar.js` follows the reader (`rd`, `delim`):
a name runs to a delimiter, so `x'` and `a/b` are names; `#` starts a set, a short fn, a raw string or a tag. `src/` is
generated (`tree-sitter generate --abi 14`, ABI 14 for Neovim 0.10 and later) and checked in, so `make install` builds
`parser/lunula.so` with the C compiler alone. The queries are in `editors/nvim/queries/lunula/` (highlights from the
syntax file's word lists, folds, `#html` strings injected as HTML). The ftplugin starts tree-sitter highlighting,
which turns the regex syntax off; the indent, which asked the syntax where strings are, now reads fmt's rules off the
tree (`lunulaindent.lua`), and keeps the Clojure-indent path for when there is no parser. Re-indenting a 340-line file
went from over a minute to a quarter of a second. `tests/treesitter.sh` (in `make test` when nvim is there) parses
every `.lun` file in the repository and compares the count of top-level forms with what the reader reads (403 files
agree), and re-indents six files against `lunula fmt`. A change to the reader's syntax needs the grammar changed too.

## Revision 38 (2026-12-12): Neovim: indent like fmt; vim-sexp's keys

The author found parinfer unreliable and vim-sexp's motions (`>)`, `)>`) gone in `.lun` buffers. vim-sexp and the
regular-people mappings make their keys on FileType for `g:sexp_filetypes` only, which has no `lunula`: the ftplugin
now runs their FileType autocommands for the buffer as for Clojure (after VimEnter, when the second plugin sets
itself up). Parinfer places closing brackets by indentation, and the buffers had Vim's `lisp` indent, which knows only
`( )`: `indent/lunula.vim` is now Neovim's Clojure indent with fmt's rules on top (`lua/lunulaindent.lua`: a form with
more arguments on its head's line than its special ones aligns under the first; a plain call aligns under its first
argument or goes one column in). Re-indenting the files tried (notebook.lun, build.lun, sicm/ch1, sicp/ch5-regsim,
fmt.lun) gives exactly what `lunula fmt` gives. `lunulaindent.lua`'s tables copy fmt's `%fmt-forms`.

## Revision 37 (2026-12-11): what a test expects is evaluated

The author asked that the right side of `(test expr expected)` be a form that is evaluated. It had only been compared, as
text, with what `expr` prints. Now a test passes when either holds: `expr` prints as `expected` is written (checked first,
so every snapshot still passes, and `(raises :kind)`, `(1 2)` and symbols need no quote), or `expr` is `=` to `expected`'s
value. A snapshot may hold names nothing defines, so `expected` is compiled inside `%lax`, where such a name is an error
when it runs and not before, and `lunula check` does not mention it; one that does not compile at all (a macro's expansion,
with a `defn` in it) is only compared (`%test-code?`). A failure shows the value too (`which is 4`). `--accept-all` still
writes over a wrong `expected`, an expression included.

## Revision 36 (2026-12-07): a live notebook runs only what changed; the PEG page

The user asked for both. Nothing in the language changed but item 3.

1. **A live notebook keeps its cells' results** (`tools/notebook.lun`, "What need not run again"; `docs/notebook.md`). The rule: the
   page is the one a fresh run of the file would make. `tests/notebook-live.py` holds it to that, with edits chosen to break it and
   random ones, comparing the live page with a fresh build after each.
   - **Dependencies are by name, and too many rather than too few:** every symbol in a cell's code, quoted and local ones too, that
     a cell above defines; through functions and macros, what those name in turn. A cell that defines only data ends the chain, and
     keeps its stamp if it runs again and defines equal data, so what is below it need not run.
   - **What a cell did is watched, not guessed** (`%watch`): the names it defined or tried to, macros' and imports' included, the
     files it read or imported, every question the host answered, and whether it added methods or kinds. Printing and reading files can be
     kept; anything else the host did makes the cell run at each save.
   - **A deleted definition goes** (`%undef`; built-in names and a library's are left). A cell that runs again has its names taken
     back first, and names that only cells below it define are taken back too, so it sees what it would in a fresh run.
   - **A name defined by two cells** makes both run each time. **Methods, kinds and promotions** cannot be taken back one by one:
     when a cell that added any is changed, they go back to what they were before the notebook (`%kinds`) and all of it runs.
   - **Dropped:** keeping results on disk (as clerk does), for now. A value may hold functions and paused programs, and
     `freeze` ties those to the build.
2. **`docs/peg.md`** is the site's PEG page: a tutorial and every pattern. `tests/guides.sh` runs its examples, and fails if the
   matcher has a pattern that the page does not mention.
3. **PEGs go by characters throughout:** `to`, `thru` and `split` could stop inside a UTF-8 character, `look`'s offset and the position
   in `(error)`'s message were in bytes. The doc strings of `peg-replace` and `peg-replace-all` had their arguments in the wrong order.

## Revision 35 (2026-12-06): building quickly, stopping what runs

The user asked what to improve next and said to go ahead. Nothing in the language changed but the `#!` line. Items 6 and 7 are from a second round the same day.

1. **`lunula build` compiles the runtime once.** Every build compiled `lunula.c` (over 8 s) beside the program (1.4 s, nearly all of it
   the 75 built-ins that are C in every program). The runtime's object is now kept in the cache (`rtobj`), named by the hash of its
   sources, flags, compiler and the compiler's `--version`. A one-line program: 8.0 to 1.4 s, the first build as before. The two
   were separate C files already, so the code a program runs is the same. With `LN_CFLAGS`, with no usable cache, or if compiling the
   runtime fails, it is compiled with the program as before. `-g0` (zig cc adds `-g`) takes the program from 4.0 to 1.75 MB.
   **Open:** to get under a second the built-ins' C would be compiled once too; it shares a C file with the program, so
   calls between the two can be copied, and splitting it has to be measured.
   `lunula build F -o OUT` is taken; before, `-o` was the name of the output and the linker failed.
2. **Ctrl-c at the REPL stops what is running** (`:interrupt`, "interrupted"; Revision 23 left it open for want of a check in the
   VM's loops). There is no check: the handler changes the dispatch table, so that the next jump or call by name raises
   (`op_INTR`). Raising before an instruction needs nothing new: the ownership map is the state before each. Timings
   are unchanged. Threaded builds only; with `LN_SWITCH`, or gcc, ctrl-c ends the process as it did. A `try` that catches everything can
   catch it, so a third ctrl-c ends the process, as does a second while C code has not let the first through. 750 interrupts
   at random moments of nine programs (recursion, maps, `try`, `sort-by`, `hold`), each followed by a check: no failure.
   That was the release build: the ASan build is not threaded, so this path has not run under ASan.
3. **`#!` on the first line is a comment** (`#!/` or `#! `, in `ws`). `lunula fmt` already kept one.
4. **Neovim shows `lunula check`'s warnings** after each write (`lua/lunulacheck.lua`). Not on opening a file: checking expands
   macros and runs imports.
5. **CI**: `.github/workflows/test.yml` runs `make test`. When main passes, it moves the branch `tested` to that commit, and
   `install.sh` and `lunula update` download `tested`, not main.
6. **`assoc` and `conj` take a key that is not made** (built programs; what Revision 34 left open). `(assoc m [x y] v)` and
   `(conj set [x y])` look the ints up as they are and make the vector only if it goes in (`R.massocw`, `R.conjw`), and such a key
   has its own hash and search (`whash`, `wfind`; the hashes are what they were, so the order of maps is too). A copy that is stored is still
   made, so that a point put in two collections is one vector. Built, best of 5: 2017d22 768 to 513 ms (0.67), p03 92.5 to 89.2,
   2023d17 1.02 (366 to 374 again over 9 runs, so probably real), everything else within 1% but layout.
7. **Unboxed sets and maps of small int vectors: not built.** The bar was p03 1.5x faster. The most they could save a lookup was
   measured with a build whose search trusts the hash and never reads the key: p03 1%, 2017d22 7%. The hash is kept whole in
   the entry, so a miss never reads the key as it is. What p03 spends is in making a million pairs for `reduce` to take apart:
   `for` fused into the `reduce` that reads it is what would move it.

## Revision 34 (2026-12-06, branch worktree-agent-ad27565c3a21ef8a2): collection-heavy programs, built

Start commit 1bd8da9. Three of the author's Advent of Code 2026 solutions (p03, p04, p05; private, run in place and
compared by md5) were barely faster built than interpreted. Each was profiled first (a SIGPROF sampler linked into
a `-g` build, since `perf` is not available here; hand-overs to the VM counted per site), then the causes were
fixed in order of worth. Nothing in the language changed: same values, output, errors and traces.

**What dominated, before** (built; share of samples):

| program | ms | where the time went |
|---|---|---|
| p03: points as `[row col]` in a set, `(v+ [r c] d)` for each pair | 160 | the reduce loop 18%, first touch of 29 MB of pair vectors (memmove under `rt_vec`) 16%, `freeobj` 14%, `rt_vec` 11%, `v+` as a function called 2.6M times 9%, `getv` 6%, `vhash_` 6%. 5.2M vectors made, 4.35M freed |
| p04: for each candidate length, `partition-all` over a 20K-character string | 600 | `freeobj` 39-52%, `f_entries` 24%, `osize`, memmove, `vown` 5-6% each: 9.7K calls of `entries` on the string made and freed 35M one-character strings. 1.79M hand-overs, 1.68M of them at the tail `apply` of an implicit-argument wrapper |
| p05: parse numbers, a generation step, sets | 180 | `exec` 13% (538K hand-overs at `parse-long`'s `try`), the step function 10%, `rt_call` 9%, `freeobj` 8%, `f_str` 7%, `mput` 7%, `f_tagof` 3%, `intern` 2.6% (`type` interning its answer at every call), `strtoll` 2.5% |

Interpreted the shapes were the same with `exec` on top (p03 75%, p05 50%; p04 15%, the rest the same strings).

**What was done**, one commit each, `make test` green before each:

1. *A string read as a collection shares its ASCII characters* (e8511d5). `entries` on a string makes its vector
   at its final size and takes each ASCII character from `vm->onech` (`ch1`, the cache `schr` already had). p04
   600 to 290 ms, both modes.
2. *A small function whose parameters are patterns is copied into its callers* (d30cc7c). `gcopyable` refused any
   parameter that was not a name; `fnform` has already rewritten a pattern to a name and a `let`, so the template
   is as plain as any. `(defn v+ [[a b] [c d]] ...)` is now copied where it is called.
3. *A vector of up to four ints is not made until something needs it* (60de7c0). Register kind 'W' in the emitter:
   `[(+ r dr) (+ c dc)]` is the C local `w_N`, read in place by `count`, a constant index, destructuring; made by
   `espill` before anything else. With 2, the pair `v+` takes apart is never made. p03 built 185 to 116 ms with 1-3.
4. *A tail call of a function value stays in compiled C* (4ccf0e3). `R.tail`: what `TCALL` does to the frame, then a
   `musttail` jump to the callee's C. p04's wrapper and every `(apply f xs)` or `(f x)` in tail position no longer
   hand the rest of the chain to the VM. p04 built another 10%.
5. *A vector of ints not made yet is looked up as it is* (29663b0). `R.getw`: the key of `get`, or of a map or set
   called, is a vector on the C stack for the length of the search. p03's membership tests allocate nothing.
6. *type gives its keyword without looking the name up* (13cb7d3). `(type x)` in a loop 25-35% faster.
7. *parse-long is a native* (3432d8b). `(try (parse-int s) (catch e nil))` left compiled code at every call.
   p05 built 187 to 156 ms with 6.
8. *A copy of such a vector is made once* (0b3ab00). Found by the regression run: 2017d22 was 10%
   slower built, because `(get grid [x y] :clean)` followed by `(assoc grid [x y] ...)` shares one key vector
   (Revision 31) and the copy for `get` and the original were each made. A copy now stays unmade only when its next
   reader reads it unmade (`wcopy`); `get` with a default takes an unmade key too.

**Measured** (best of 5 to 7 alternated runs, ms, `cmp.py -q 1.5` and the same for the three programs; the machine was
shared and busy, so read differences under 3% as nothing):

| program | interpreted before | after | ratio | built before | after | ratio |
|---|---|---|---|---|---|---|
| p03 | 206.8 | 187.6 | 0.91 | 166.5 | 101.3 | 0.61 |
| p04 | 621.0 | 311.7 | 0.50 | 612.4 | 252.9 | 0.41 |
| p05 | 305.1 | 282.4 | 0.93 | 175.6 | 142.4 | 0.81 |
| 2015d10 | 562.0 | 558.7 | 0.99 | 442.1 | 434.0 | 0.98 |
| 2015d18 | 1274.8 | 1267.7 | 0.99 | 290.6 | 270.8 | 0.93 |
| 2015d20 | 1119.9 | 1111.4 | 0.99 | 352.4 | 374.6 | 1.06 |
| 2016d12 | 1087.6 | 1081.1 | 0.99 | 420.1 | 420.3 | 1.00 |
| 2016d16 | 877.4 | 879.9 | 1.00 | 370.8 | 370.4 | 1.00 |
| 2017d05 | 707.2 | 699.8 | 0.99 | 93.1 | 90.7 | 0.97 |
| 2017d15 | 1802.2 | 1802.4 | 1.00 | 528.0 | 535.0 | 1.01 |
| 2017d22 | 1191.6 | 1264.9 | 1.06 | 729.8 | 759.9 | 1.04 |
| 2018d14 | 1720.8 | 1701.5 | 0.99 | 582.8 | 561.5 | 0.96 |
| 2018d18 | 1536.1 | 1510.1 | 0.98 | 439.4 | 465.2 | 1.06 |
| 2019d16 | 760.9 | 721.5 | 0.95 | 166.0 | 166.4 | 1.00 |
| 2020d15 | 1099.1 | 1061.6 | 0.97 | 544.5 | 537.5 | 0.99 |
| 2020d23 | 653.4 | 622.4 | 0.95 | 239.6 | 237.0 | 0.99 |
| 2022d20 | 972.9 | 979.6 | 1.01 | 414.9 | 416.2 | 1.00 |
| 2023d17 | 579.7 | 519.7 | 0.90 | 391.3 | 385.0 | 0.98 |
| 2024d06 | 1172.0 | 1161.3 | 0.99 | 474.6 | 472.1 | 0.99 |
| empty | 2.5 | 2.4 | 0.97 | 2.5 | 2.6 | 1.03 |
| fib | 247.1 | 245.3 | 0.99 | 44.4 | 43.9 | 0.99 |
| loop | 231.4 | 230.3 | 1.00 | 104.1 | 103.8 | 1.00 |
| trees | 185.0 | 184.3 | 1.00 | 121.2 | 121.3 | 1.00 |
| map | 167.7 | 168.3 | 1.00 | 103.5 | 102.6 | 0.99 |
| sieve | 345.5 | 347.4 | 1.01 | 146.9 | 147.8 | 1.01 |

The three programs: built 0.61, 0.41 and 0.81 of what they took; interpreted 0.91, 0.50, 0.93. The sixteen and
bench/compare are where they were, with three built outliers. 2015d20 (1.06) read 1.00 and 1.01 with the
builds one edit before and after, and nothing here touches it: layout. 2018d18 (1.06) gave 1.01, 0.98, 1.05 and
0.98 under `-falign-loops=32`, `=64`, `-falign-functions=128` and `-mbranches-within-32B-boundaries`: layout.
**2017d22 (1.04) is a real loss of 2 to 4% and is left open**: it kept its sign under all four flags (1.04, 1.02,
1.04, 1.01) with `zig cc`, though a `clang -O2 -march=native` build of the same C is 5% faster than before. Its
key is looked up unmade through `R.getw` and then made anyway for the `assoc`, so the lookup saves nothing and
pays one more call. Two rules that make the key first were tried (see below): each brings 2017d22 back to base
and costs p03 6%, because p03's membership test is the same shape with a store on one path only. The fix that
wins both is a store (`assoc`, `conj`) that takes an unmade key and makes it only when it inserts.
Interpreted, only the copy pass, `entries`, `type` and `parse-long` changed: 2023d17 (0.90) and 2019d16 and
2020d23 (0.95) were not traced to one of them; 2017d22 read 1.00, 1.06 and 1.01 in three runs, which is the machine.
`lunula build` of 2023d17 takes 1 to 2% longer (9.44 to 9.57 s) and its C is 3.6% bigger (4.5% for 2018d18).

**What did not pay.**
- A loop instead of `memcpy` in `rt_vec` for short vectors: 3% on p03 before 'W', nothing after. Dropped.
- A lower `ARENA_AT` (the size at which the allocator asks for huge pages; 8 MB gave p03 5%, 4 MB 7%): a memory
  trade for one program, not taken.
- Making a copied key before its lookup, either always (a copy stays unmade only to be taken apart) or when the
  next reader of the original in code order needs it made: 2017d22 back to 1.00-1.02, p03 6% slower (8 of its
  17 `R.getw` sites gone). Not kept.
- 'W' for items that are not ints (keywords, floats, anything counted): every exit and error path would have to
  drop or make them. Not built.

**What dominates now, and what going further takes.**
- p03 (101 ms built): the loop itself 28%, `getv` 13%, `rt_vec` 13%, `vhash_` 11%, `freeobj` 11%. The vectors
  still made are the ones the program keeps (the pairs in its result set). Next would be a set of small int
  vectors that stores them unboxed, or hashing two ints without the general `vhash_` walk.
- p04 (253 ms): `freeobj` 31%, `f_slice` 13%, `f_entries` 13%, memmove 9%. Each candidate length still turns the
  20K-character string into a vector and slices it into owned pieces, 800M item counts in all. Going further
  means a `partition-all` over a string that slices the string (substrings, no vector of characters), or
  slices that share their parent's storage; both are new representations, not emitter work.
- p05 (142 ms): spread thin: `rt_call` 12%, the step function 12%, `mput` 10%, `freeobj` 8%, `f_str` 7%,
  memmove 6%. No single cause above 12%.
- 2015d10 and 2023d17, named as limited by small vectors, did not move built (0.98 each): what they make is kept, or is
  not a literal of ints the emitter can see. They were not profiled in this revision.
- Rust runs these three in 4 to 9 ms. What is left is the cost of values that are counted, hashed and boxed one
  at a time; closing more of it needs typed or unboxed collections chosen by the runtime, which is a design
  question for another revision.

**For a later editor**: CLAUDE.md has the rules for 'W' (`waware`, `wcopy`, ints only, `rt_getw`'s stack key),
for `R.tail` (keep it in step with `TCALL`/`APPLY`), and for adding to `Rt` (`LN_ABI`, changed twice here: a branch that also changes it must take a third value). The
tail-call tests were also built once with gcc, which has no `musttail` here (`LN_TAIL` empty): they pass.

## Revision 33 (2026-12-06): how a program starts

Start commit 1bd8da9. A program made by `lunula build` started slower than the same program interpreted, and both
spent most of a short run getting ready. Now a start reads a few forms of the prelude and compiles almost nothing
of it, in `lunula` and in a built program alike, and a built program starts faster than the interpreter. Programs do
what they did: the suites, the traces, the fuzzers and the benchmarks' outputs are the same. So is every digest:
`LN_DIGESTS` of the suites is byte for byte what the start commit gives (that switch compiles from text, by the index),
and each function in the image has the digest and the key of the one its text compiles to (`LN_IMGCHECK`).

**Where the time went** (ms; `/bin/true` is 0.76; p01..p03 are the first puzzles of 2026, run where they read their
input; clock readings inside the process, since gprof's samples are too coarse at this scale):

| | before | now |
|---|---|---|
| process: exec, libc, exit | 0.8-1.0 | the same |
| boot, of which reading the prelude's text | 1.25, 0.8 | 0.34, a few forms |
| the built-ins p01 names (87), compiled when first named | 2.5 | 0.3 (the ones copied into callers, still from text) |
| a built program only: SHA-256 of each function compiled, to find its C | 1.4 | none |
| p01's own forms, compiled | 0.1 | 0.1 |
| p01 running | 1.8 interpreted, 1.2 built | the same |

**1. A built program finds its C by a key, not by SHA-256** (7cd8981). The program still compiles its text as it
starts, and `natattach` gives each function its C. It looked the function up by `digest`: canonical text, then
SHA-256, of every function compiled as the program starts, the built-ins it loads included. The table the build writes is now keyed by `fkey`: 128 bits of a fast hash (`fh128`)
of the same canonical text, kept in the function (`Proto.fk`), in which a nested function stands as its own key
rather than its digest. `digest` is what it was for `=`, `hash`, freeze and the order functions are emitted in.
A wrong match would run the wrong C, so the key is as wide as it is, and the build refuses two functions with one
key and different text. `bnum` (numbers in canonical text) went through `snprintf`, a large part of what was left:
it writes the same bytes without. `LN_NATSTAT=1` says how many functions found their C (2: which did not).

**2. The image: built-ins compiled ahead** (58fdec6). `force` compiled a built-in from its text when first named.
An image holds the function compiled (code, constants, nested functions, whether it is a macro, its `*names*`,
its docstring) and `force` takes it from there when it has an entry, and compiles the text when not. So an image
may hold any part of the prelude, and everything else in the system is as before: what `force` leaves in the
global is the same either way.
- `lunula` has one of 246 built-ins (464 functions, 105 KB), in `prelude.h`. `make` writes it: a first build of
  `lunula.c` at `-O0` (under a second), run as `lunula %image`. Only a build given `-DLN_IMG` includes it, so
  `lunula.c` alone still builds as it did: the embedding API, the browser, the runtime of a built program.
- `lunula build` writes one into each program: the built-ins the program loaded as it was compiled, in the form
  its C expects (`ENTER`), each with its C function beside it, so they are neither compiled nor looked up. The
  build also loads the built-ins the runtime asks for by name as a program runs (the host's names, `range` and
  `repeat` with no count, what calls a method when the program has any): no code names them, and they had no C.
- Compiling a built-in's text leaves more than the function: the built-ins it names are loaded (a macro it uses,
  a function it is given the body of), and the compiler and `gensym` take numbers from one counter (`gsn`), as
  macro expansions take marks (`hynext`). An entry holds those too: how many of each its own compile took, and the
  built-ins it named (`gfind` notes them while a text is being compiled). `force` adds the numbers and loads the
  named ones, so the same built-ins are loaded as when each compiles, and `(gensym)` gives the same name: with the
  image and without, the suites load the same number of built-ins and end on the same `g__N` (`tests/start.sh`).
- It is our own bytes in our own binary, so nothing is checked on the way in but a stamp (instruction set, ABI,
  the prelude's text). The checking is at writing: an entry is kept only if reading it back gives the function it
  was written from (`imgsame`), and `LN_IMGCHECK=1` compiles each built-in from text too and compares
  (`tests/start.sh`: three suites so, and `LN_IMGCHECK=2`, all 246 at once). `LN_NOIMG=1` runs without.
- Not in an image: a function the compiler copies into callers (`inl[]`, 18 of them: analysing its text is what
  makes the template), and anything while `LN_NOINLINE`, `LN_DIGESTS` or `lunula check` is on, where what a
  compile leaves besides the function matters.

**3. The index: the prelude is not read** (173001f). What reading the prelude left is written down by the same
`lunula %image` run: every name in the order reading made it, every global in the order of its slot, the names
the prelude uses, and for each top-level form where it starts and whether it is a function kept for later. `boot`
makes the names and slots from that, reads and runs the few forms that run at once (some tables, an op), and marks
each kept function's global with where its text is; `force` reads the form there if it has to compile it. Names,
keyword numbers and slots are the ones a full read gives, which the digests show. A built program carries the
index of the `lunula` that built it. `LN_NOIMG=1` and `LN_EAGER=1` read the prelude whole.

**Measurements** (ms, hyperfine, mean of 400 runs, 20 for p03; interpreted / built):

| | empty | p01 | p02 | p03 | fib | sieve |
|---|---|---|---|---|---|---|
| before | 2.3 / 2.3 | 7.3 / 8.3 | 7.3 / 8.6 | 202 / 162 | 247 / 44 | 333 / 140 |
| after 1 | 2.3 / 2.3 | 7.1 / 6.9 | 7.3 / 6.9 | 200 / 160 | | |
| after 3 | 1.4 / 1.4 | 4.1 / 3.6 | 4.3 / 3.7 | 198 / 157 | 241 / 42 | 331 / 139 |

Sizes in bytes, before and now: `lunula` 777,840 and 928,912; built, not stripped: empty 3,248,744 and 3,941,024,
p01 6,445,016 and 6,899,048, p03 10,081,024 and 10,447,000 (the C of the built-ins the build now loads for the
runtime, 75 functions, is most of it). `lunula build` of p01: 14.7 s and 15.2 s (compiling `lunula.c` is nearly
all of either). `make lunula` gains the first build: under a second with clang or zig cc.
Steady state (`bench/prof/cmp.py`, 22 programs): built 0.89-1.02 of before, interpreted 0.93-1.05; the same
binary with and without its image is within 0.6%, and the interpreted differences change sign with the alignment
flags, which is where the functions landed (Revision 31).

**Decided against.**
- *The program's own functions in the binary too*, so that nothing is compiled at a start. Compiling its own text
  is 0.1 ms for p01 and 4.4 ms of p03's 155, and that text being compiled is what keeps a built program the same
  program: a macro's expansion can do things (a test registered, a method added), the forms run in order between
  the definitions, `eval`, redefinition and what follows it (`imp_cascade`, the guards on copied functions, which
  compare function identity) work from what the compile left, and a function whose bytes differed in any way
  from the build's would silently run without its C. An image entry is a function with no such context: the
  prelude's are closed, pristine and the same in every program, and that is why they can be memoized.
- *The copied built-ins' templates in the image.* 0.3 ms of p01. A template is an analysis tree with its own
  sharing and marks, a second format to write, read and check; text gives it for nothing.
- *The freeze format for the image.* It names functions by SHA-256 and carries no lines or docstrings; thawing
  checks what a stranger wrote, which the image need not.
- *A cache on disk* of compiled programs: a second thing to invalidate, and nothing for a first run.
- *Matching C by order of compilation.* It holds only while the build and the run compile exactly the same things
  in the same order, which `eval`, imports and environment switches break; the key costs 0.1 ms.
- *The image for the embedding API and the browser by default.* It needs the two-step build; whoever builds
  `lunula.c` with `-DLN_IMG` and a `prelude.h` from the same source gets it (`vms-test` does).

**Tests.** `tests/start.sh` (in `make test`): the interpreter and three built programs take their built-ins from
the image and the prelude by its index, compile from text only the copied ones, give the same output with
`LN_NOIMG=1`, `LN_EAGER=1` and `LN_IMGCHECK=1`, the same traces without the image, and every function a built
program compiles finds its C; a program built by a `lunula` that read its prelude whole starts the same way.
`vms-test` and `vms-fast` have the image: several VMs, closed without leaks. `vms-fast` counts bytes in use, and
is now run without glibc's per-thread cache of freed blocks: a quicker start fills it over hundreds of VMs rather
than twenty, and the count never settled (with it off the count is the same at every VM).

**Left.** Built-ins first named by code a program evaluates as it runs (`eval`, a method defined at run time) are
compiled from text then, as bytecode, as before. The copied built-ins a program's built-ins name compile from text
at each start (0.3 ms in p01), also in a built program that no longer needs their bodies: loading what the text
path loads is what keeps `gensym`'s numbers. The browser build has no image (it builds and runs as before).
`Proto` grew by the key, and the stamp of frozen bytes covers its size: bytes frozen by an earlier build do not
thaw ("made by a different build"), as after any change to `Proto`. `LN_ABI` went up with each step.

## Revision 32 (2026-12-06, branch kernel): the VM's state in one struct

Start commit a9388f3. Revision 27, item 2: everything one interpreter holds is in `struct LnVM`, a process can
open several, and each can run on its own thread. Programs do what they did: the suites, the fuzzers and the
benchmarks' outputs are the same, and so is the C that `lunula build` writes (byte for byte, three programs).

**Inventory.** A build without optimization had 312 symbols of data and bss. By role:

| role | what | now |
|---|---|---|
| memory | size-class free lists, the arena (`bump`), `dead`, `keep`, live counts | `LnVM` |
| names | the intern table, the hygiene mark counter | `LnVM` |
| globals | `gl`, `symglob`, `bootv`, epoch and definition counters, docs | `LnVM` |
| host | questions, the names given, `io_vis`, `cur_env`, imports, `ldir` | `LnVM` |
| stacks | `stk`, `frs`, `cur`, `mtop`, `cstack`, tail-call log, `rt_top` | `LnVM` |
| handlers, runs, forces | `sp_*`, `tk`, `xq`, `qst`, slots of built-ins found once | `LnVM` |
| errors | `err_jb`, `err_val`, messages, the trace, `pend` | `LnVM` |
| scratch and caches | labels of `=`/hash, `scache`, `lastm`/`laste`, `hcache`, `gcache`, sort buffers, `*rand*` | `LnVM` |
| reader | `#()` state, `lunula test`'s list | `LnVM` |
| known symbols | `s_fn` and the rest (numbers in the VM's own table) | `LnVM` |
| compiler | arena, source position, `imp*`, macro cache, guarded-copy lists, every proto, `lunula check` | `LnVM` |
| natives | generics, output capture, peg operators, freeze's registry | `LnVM` |
| compiled code | `Rt`, modules loaded, `lunula build`'s lists | `LnVM` |
| function-local statics that changed | (`bumptot`, `hcache`, `onech`, `htabs`, `rngt`, `pkept`, `disflag`, `aalt`, `ipg`, `sortbuf`, ...) | fields |
| tables, constant once written | `nats`, `prims`, `specials`, `inl`, `bdocs`, `stdlibs`, `rl_*`, hash tables of sha/md5 | static |
| the VM's own frames | `unm_code`, `ipu_code`, `halt_code` and their protos | static: the same in every VM; the one word boot writes is written atomically |
| the process's own | the terminal and REPL history, the nREPL socket, `jout`, `huge.pg`, `ccmd.b`, `noinplace.o` (an environment variable read once) | static |
| new | `vm` (thread-local: the VM this thread runs), `natvm` (the VM that owns native code) | static |

About 250 names moved, 2,300 uses. What is left writable is some 25 symbols, listed above.

**The mechanism, chosen by measurement.** Six ways were prototyped on the hot state only (the allocator's lists,
the stacks, `cur`, the globals, the error jump, the map cache: what handlers and `alloc` touch) and timed against the
start commit: 21 programs, interpreted and built, CPU time from `wait4`, five runs in rotation, geometric mean of
the ratio of best times and of medians. `base2` is the start commit with one dead statement added: the noise floor.

| variant | interpreted best / median | built best / median |
|---|---|---|
| base2 (noise) | 0.995 / 0.993 | 1.003 / 1.001 |
| a static struct (no pointer) | 0.999 / 0.995 | 1.001 / 1.000 |
| a plain global pointer | 0.996 / 0.990 | 1.000 / 1.000 |
| a thread-local pointer | 0.995 / 0.995 | 1.004 / 1.005 |
| a thread-local struct | 0.995 / 0.989 | 0.999 / 1.003 |
| hybrid: the pointer as a fifth handler argument | 1.003 / 1.000 | 1.003 / 1.004 |
| hybrid: the pointer as the first handler argument | 1.002 / 0.996 | 1.004 / 1.004 |

No variant differs from the others or from the start by more than the floor; single programs move 3-6% either way
in every column, base2 included, which is layout. So the choice was made on the code: **one thread-local pointer,
`vm`, and every access written `vm->x`**. An explicit parameter would have added an argument to most
functions and a register to every handler for nothing measurable; a static struct cannot be two VMs; a plain
global cannot be two threads; a thread-local struct cannot be handed to another thread or closed. The pointer costs
one load from `%fs` where a static cost none (`mov rdx,fs:0` + a load, against one rip-relative load), and the C
compiler keeps it in a register across a stretch without calls. It has to be told the TLS model: `zig cc` compiles
position-independent by default and called `__tls_get_addr` at every use until `vm` was given
`tls_model("local-exec")`, which is right for `lunula` and for built programs (executables). An embedding build
(`LN_LIB`) leaves the model to the embedder's flags: linked into an executable it costs nothing; in a shared
object with the default model four loops ran 0, 3, 11 and 5% slower than linked in, and with
`-ftls-model=initial-exec` the same as linked in (146/322/59/229 ms linked in, 147/333/65/238, 147/327/57/226).

**The API** (`lunula.h`). `ln_open()` returns a `LnVM*`, every function takes it first, a host function gets the
VM that asks, `ln_close` frees one. Each `ln_x(L,...)` sets `vm=L`, runs the static `e_x`, and puts back what `vm`
was, so a host function of one VM can call into another and return. A VM is used by one thread at a time and has
no locks; a value, a keyword's number and a function belong to the VM that made them.

**Closing** frees by lists, not by counts (a value the embedder still holds goes too): a block that is malloc's
own has a 16-byte header with its place in `vm->big` (the builds without pools put every object there; a place
given up goes on a list of free places kept in the array itself, so a free touches no other block: filling the
hole with the last block, the first version, wrote that block's header and cost interpreted 2018d18, which frees
vectors past the pools' 512 bytes all the time, 3.6%), the arena's pieces are in `vm->chunk` (the mapped 4 MB ones marked), protos in `pkept` (thawed ones too, which no list had), and what
else is kept for the VM's life (templates, source text, a library's text, lists of copies) is registered with `vkeep`. A function's
list of copies (`Fc.oinl`) was grown with `realloc` and leaked when a compilation failed; it now doubles into
`vkeep`'d blocks. Opening and closing 60 VMs that each run a program leaves the process's heap where it was after
the 25th (malloc's own caches fill until then); LeakSanitizer finds nothing after `tests/vms.c`.

**Native code is one VM's at a time.** A compiled module (`native`, `defc`, a built program) keeps the runtime's
addresses in its own static `R`, which `natload` fills from the VM: two VMs cannot share it. The first VM that
loads native code owns it (`natvm`) until it is closed; another that asks for some gets an error ("native code is in use by another VM of
this process") and goes on interpreted. Lifting this means emitted functions take their `Rt*` as a parameter: a
change of `LN_ABI` and of every call in emitted C, to be measured on its own. Modules stay mapped after their VM is
closed (they are found again by the next owner).

**Cost** against the start commit, the whole change (same method; n=5; no output differs):

| | interpreted best / median | built best / median |
|---|---|---|
| this revision | 1.004 / 0.998 | 1.007 / 1.006 |
| base2 (noise, same session) | 1.001 / 0.998 | 1.007 / 1.008 |

(n=7. base2's built column holds one program 11% off, 2016d12, in this session and the one before; without it
base2 is 1.002, so the built cost is about half a percent.) Programs that moved 2% or more: interpreted 2015d10
+3.0/+3.3, 2020d23 +3.1/+3.8, map +2.8/+3.6, 2024d06 +2.9/+1.3, 2018d14 +2.3/+1.3 (base2: +1.9/+0.9), 2023d17
+2.2/+1.9, 2017d22 -5.1/-5.5; built 2022d20 +2.7/+2.8, 2015d10 +2.6/+2.1, trees +2.3/+1.1, 2023d17 +2.1/+2.1.
Of these, interpreted `map` and 2015d10 and built 2022d20 and 2015d10 were up by about as much in an earlier
session of the same comparison; the others were not. None was followed up across alignment flags. Startup and compiling, CPU ms, best / median
of 123-328 alternating runs (41 for the last four rows):

| | start | this revision | base2 |
|---|---|---|---|
| `lunula -e 1` | 1.43 / 2.32 | 1.41 / 2.35 | 1.38 / 2.31 |
| `LN_EAGER=1 lunula -e 1` | 8.80 / 10.37 | 8.95 / 10.45 | 8.75 / 10.34 |
| a built empty program | 1.70 / 2.40 | 1.71 / 2.43 | 1.66 / 2.38 |
| `lunula tests/core.lun` | 132.5 / 135.4 | 134.7 / 137.3 | 132.9 / 135.8 |
| `lunula build` to C, 2015d18 | 10.50 / 12.07 | 11.12 / 12.19 | 10.55 / 12.02 |
| the same, 2018d18 | 12.24 / 13.22 | 12.18 / 13.25 | 11.98 / 13.09 |
| the same, 2022d20 | 12.10 / 13.41 | 12.02 / 13.37 | 12.46 / 13.35 |

Startup is about 1% (0.03 ms) up and `tests/core.lun` 1.5%, in the tree before the allocation lists as well: that
is the pointer. Building is the same and writes the same C. (This table is of the tree one step before the last:
the list of free places and the keeping of thawed protos came after.)

**Tests.** `tests/vms.c`, three builds in `make test`: ASan with the leak check (`vms-test`), the release flags
with pools and threaded handlers (`vms-fast`), TSan (`vms-tsan`). Two VMs taking turns on one thread: the same
names defined differently, keywords interned in a different order, a macro only one has, a function redefined in
one while the other holds copies of its own, an error in each with the other's text untouched, a host function of
one calling the other three deep and an error coming back across, a run of one paused and resumed 200 times while
the other allocates (live counts of both steady), one closed while a value of it is still held and the other goes
on, a third opened in its place, native code refused to the second VM and given once the owner is closed, and a VM closed after thawing functions and a paused run, importing a library, defining a method and capturing output. Then 60
open/close cycles against the heap's size, six threads each with its own VM at once, and a VM made on one thread
and used on another. `tests/embed.c` is the same test as before with the VM passed.

**A function thawed beside its twin** (asked with this work). Freeze's registry found protos by digest alone, and
the digest leaves the name out: after `(freeze aa)`, thawing a frozen `bb` with the same body gave `aa`'s proto, and an
error in it was traced to `aa` and its line. The registry now matches code and name (`pfind`); `tests/freeze.lun`
has the case.

**Left.** `Rt*` as a parameter of compiled code (above). The browser engine (`web/repl.c`) makes its one VM by
hand. Three statics are written once from the environment without a lock (`huge.pg`, `ccmd.b`, `noinplace.o`):
every thread writes the same value. `ln_close` from inside the VM's own host function is not allowed and not
checked. A thaw that fails half way leaves the proto it was building (as before). The twin fix is by name: two
functions with no name, or the same name, and the same code are still one after a thaw, and a trace gives the
first's line; the sharing was only ever freeze's registry, a plain `defn` makes its own proto. The hand-over of
native code is tested on one thread; the thread tests run interpreted. Nothing shares between VMs: each reads the prelude itself (about 1.4 ms a VM).

## Revision 31 (2026-12-06, branch kernel): a slow-down traced, calls that stay compiled, keys built once

Start commit 39274af. Four things, in the order they were asked: a built 2022d20 and 2023d17 that had become 5%
slower between 112f0cb and f3d88f0; calls of functions with `& rest` or several arities, which left compiled C;
small vectors as map keys (2017d22); and 2015d10's `mapcat`. The language is unchanged.

**How it was measured.** `perf` is not available here, and gprof's `-pg` build hid the difference looked for, so
a sampler was written for the purpose (a `SIGPROF` handler loaded with `LD_PRELOAD` into the unmodified binary,
addresses resolved against its symbols). Times are CPU time from `wait4`, all runs printed sorted; on a quiet machine
they repeat within 1-2 ms, on a busy one they mean nothing, so runs waited for quiet. `bench/prof/cmp.py` now
alternates which build runs first (after its wait for calm the first run was always the slower, which made every A
column 10-25% worse) and no longer divides by a CPU time of zero.

### 1. The slow-down

Each commit on the way was built whole (`mk.sh`) and both programs timed (ms, median of 5-7):

| commit | 112f0cb | 9aa6394 | 74282ca | d8de996 | 5065b11 | e99ae61 | f3d88f0 |
|---|---|---|---|---|---|---|---|
| 2022d20 | 697 | 722 | 716 | 724 | 741 | 740 | 740 |
| 2023d17 | 385 | 391 | 393 | 397 | 402 | 404 | 400 |

**2022d20 has a cause in the code.** Its time is one loop, `index-of` over a vector of ints, 119M steps. Through
d8de996 that loop is compiled inside `mix`'s C function (860 lines, 27 registers); from 5065b11 (stage 4 of Revision
27's pass: `reduce` copied by the pass, then `mix` copied into `main`, twice) it sits in `main`'s (2427 lines, 42
registers). The emitted C of the loop is the same shape in both and both are about 45 instructions a step, but the
test `(= x item)` was emitted as `same(x,(V)i_N)`, and in the big function clang compiles that generic call with one
more tag test and a taken branch pair: it cannot tell that the second argument is an int. Alignment was ruled out
by experiment, not assumed: under six flag sets (the default, `-falign-loops=32`, `=64`,
`-mbranches-within-32B-boundaries`, `-falign-functions=32 -falign-loops=16`, `-falign-functions=128`) f3d88f0 was
slower than 112f0cb every time (+39, +18, +15, +17, +38, +40 ms), while the flags themselves moved either build
between 700 and 780. (d8de996 against 112f0cb changes sign with the flags: stage 3's 25 ms is layout.)
**The fix is in the emitter** (`etest`): when one side of `=` is a register known to hold an int, the other is
compared with `==` after the one check that it is no pointer and no expression still to be finished; an int equals
only itself, so `same` has nothing to add, and the C compiler no longer has anything to guess. By hand first (the
emitted C edited): 112f0cb 700 -> 595, f3d88f0 739 -> 610 under every flag set. In the tree: 598 -> 400 ms. This is
also the `index-of` loop of the fourth item.

**2023d17 has none.** The emitted C at the two ends has the same shape: nine functions differ, in capture indices
and symbol numbers only, and the hot function's machine code is instruction for instruction the same, the same
size to the byte. Not the order of the functions (they are emitted in digest order, so any change reshuffles all of
them: four random orders of each build gave 386 +-1 and 399 +-1), not address randomisation, not the size of the
environment, not where the heap starts. The sampler puts +9 ms in the emitted functions, +6 in the VM and -4 in
the runtime. Across the six flag sets the difference is +12, -4, +4, -5, -7, +2 ms: its sign flips, and a one-line
edit in `boot` (unrelated, a `malloc`) moved the *older* build from 381 to 393. So: where the program's and the
runtime's code land in memory, worth 3%, moved by any edit anywhere. Nothing was changed for it and nothing should
be; a 3% step on one program is not evidence of a regression unless it survives a change of alignment flags.
The 4% that never-run code behind a guard cost 2015d18 (Revision 27) was not looked at again in the time allowed.
A conjecture only, from the 2022d20 case: a hot loop that ends up in a larger C function is compiled a little
worse, and there the whole difference was one generic call. The version budget and register typing played no part
in 2022d20 or 2023d17; for 2015d18 they are untested.

### 2. Calls of functions with `& rest` or several arities

2023d17 handed over to the interpreter 2.45M times: `(range a b)` (several arities) and the closure `(fnil conj [])`
gives `update` (`& rest`, then `apply`). Compiled C called a function only when its `sig` was the argument count.
Now (`rt_vprep`, `rt_apply`, `Rt` and `LN_ABI` changed with them):
- a call whose callee has `& rest` or several arities asks `R.vprep`, which packs the rest or picks the arity
  (`enter_slow`, what the VM does) and gives back the function to run, or nothing when the count fits none (the VM
  then raises as it always did);
- `(apply f ...)` last in a function, with a native or a collection as `f`, spreads its last argument (`spread`,
  taken out of the VM's `APPLY` for both) and calls it;
- a tail call of a native or a collection with any number of arguments calls it (`R.callnat`) and returns.

2023d17: 2,451,295 hand-overs -> 61; 400 -> 350-362 ms when it was built (ms clock, medians; the table below has
the final tree on the 10 ms clock). An `apply` with code after it stays the VM's: compiling it made
the C of the programs 2% longer (what follows the call is then compiled too, in every typing) and saved no call in
any benchmark.

### 3. Small vectors as map keys

2017d22 as built at the start, 900 ms: `vhash_` 219, the emitted function 192, `mget` 117, `veq_` 83, `getv` 79,
`memcpy` 73, `mput` 44, `freeobj` 40, `rt_vec` 37. Each step reads `(get grid [x y])` and then writes
`(assoc grid [x y] s)`: two vectors made, two hashes, two searches. Bounds by hand first:

| what | by hand | built? |
|---|---|---|
| the key built once (source edited) | 893 -> 786 | yes: `share` |
| a put that starts at the entry the last get found (runtime) | 900 -> 820 | yes: `lastm`/`laste` |
| the same in compiled C's int-key path (`ln_getv`/`ln_massoc`, on `map`) | 99 -> 89 with no check at all (measured); with the check it needs, 3-5% is expected, not measured | no |
| the hash kept in the vector | no room in the header without growing every vector | no |
| a cheaper hash for short int vectors | hash values cannot change (maps print in hash order); the short path of Revision 28 is what the same values allow | no |

- **`share`** (after the pass, before `live`; the interpreter gets it too): a vector written out from names and
  immediate constants that is the key of a read (`get`, `contains?`, `assoc`, `dissoc`, `conj`, `update`, a local
  called with it) in a `let`'s value or an `if`'s test, and is written again as a key in what follows, is bound once
  and both places use it. Names do not change, so the two vectors were equal. What is given up: where one of the
  places stores the vector as an item (`conj` onto a vector) or gives it to a function, there is one vector where
  there were two, and a later update in place of either copies it first (8 items at most, against one vector not
  made). No benchmark does that; it was not measured.
- **The entry the last get found**: `getv` on a map records the map's address and the entry's; `mput` on a map at
  that address looks there first, and when the address is inside the table, the entry is in use and its key equals
  the new key, replaces the value with no hash and no search. Only addresses are kept, nothing is held: the map may
  be gone, replaced or rehashed, and the three checks are what make a stale pair harmless (an entry in use of this
  map that holds the key is the key's entry).

Together 2017d22: 900 -> 725 ms built, 1310 -> 1200 interpreted.

### 4. `mapcat` over a vector written out

2015d10 is `(mapcat (fn [run] [(count run) (first run)]) (partition-by identity ds))`: 11M two-item vectors made to
be copied and dropped. By hand (a `reduce` with two `conj`): 595 -> 405 ms. Built as two small things in the pass:
`%mapcat1`, mapcat's loop for one collection, joins the built-ins the pass copies into callers, and where the
copied loop binds what the function gave and that value is a vector written out, behind any lets and ifs
(`catlet`), its items are `conj`ed one by one in order and no vector is made. 597 -> 414 ms built, 740 -> 530
interpreted. The loop is copied only into the program's own functions and only when the function is a literal whose
body ends in such vectors: copied everywhere, it also rewrote the built-in that expands `match`, whose C doubled
(86 -> 164 KB) and made `lunula build` of the programs carrying it 18% slower.

### Results

CPU ms, best of 6, the two builds run alternately (`cmp.py -c`; its clock ticks in 10 ms), 39274af against this revision:

| program | interpreted before | after | | built before | after | |
|---|---|---|---|---|---|---|
| 2015d10 | 710 | 520 | 0.73 | 580 | 400 | 0.69 |
| 2015d18 | 1240 | 1230 | 0.99 | 260 | 260 | 1.00 |
| 2015d20 | 1040 | 1040 | 1.00 | 310 | 320 | 1.03 |
| 2016d12 | 1080 | 1110 | 1.03 | 390 | 400 | 1.03 |
| 2016d16 | 820 | 820 | 1.00 | 340 | 340 | 1.00 |
| 2017d05 | 670 | 650 | 0.97 | 80 | 80 | 1.00 |
| 2017d15 | 1740 | 1750 | 1.01 | 520 | 510 | 0.98 |
| 2017d22 | 1250 | 1210 | 0.97 | 850 | 720 | 0.85 |
| 2018d14 | 1750 | 1730 | 0.99 | 560 | 580 | 1.04 |
| 2018d18 | 1480 | 1550 | 1.05 | 420 | 420 | 1.00 |
| 2019d16 | 700 | 680 | 0.97 | 150 | 150 | 1.00 |
| 2020d15 | 940 | 960 | 1.02 | 540 | 490 | 0.91 |
| 2020d23 | 560 | 560 | 1.00 | 230 | 210 | 0.91 |
| 2022d20 | 990 | 990 | 1.00 | 580 | 420 | 0.72 |
| 2023d17 | 540 | 530 | 0.98 | 390 | 360 | 0.92 |
| 2024d06 | 1110 | 1070 | 0.96 | 450 | 440 | 0.98 |
| fib | 230 | 240 | 1.04 | 40 | 40 | 1.00 |
| loop | 210 | 210 | 1.00 | 100 | 100 | 1.00 |
| trees | 170 | 170 | 1.00 | 100 | 110 | 1.10 |
| map | 150 | 150 | 1.00 | 90 | 90 | 1.00 |
| sieve | 320 | 320 | 1.00 | 130 | 140 | 1.08 |

The four programs worked on: 2022d20 built 0.72, 2015d10 0.69 (0.73 interpreted), 2017d22 0.85, 2023d17 0.92; 2020d15
and 2020d23 (0.91) gain from the calls that no longer leave. The rows above 1.00 were timed again with a finer clock
(ms, sorted runs): 2018d14 563-568 against 581-584, 2016d12 402-407 against 411-419, trees 110-114 against 113-118,
sieve 138-143 against 139-142, 2015d20 329-340 against 334-344. For the two largest, the six flag sets of section 1:
2018d14 is faster after under four of the six (+15, -21, -16, -27, -13, +2 ms), 2016d12 mixed (+6, -2, +15, +7, +7,
-17): layout again, not code. `trees` is not layout: 2 ms slower under each of the six (115-119 against 117-121),
with nothing on its path changed but the test in front of each call, which now also names `R.vprep`. Telling the C
compiler which side of that test is likely got half back (114 -> 115 ms, 1%); the table was made just before that
change. Startup: `empty` runs in 3-4 ms built and 3-5 interpreted, before and after. Interpreted, the rows off 1.00 are the clock: 2018d18 1504-1568 against 1515-1581,
fib 242-246 against 243-244, 2016d12 1088-1147 against 1075-1116.

`lunula build` of all 22 benchmark programs: 392 -> 394 s of CPU; their C, 9.08 -> 9.16 MB.

### Tests

`tests/native.lun`: an int compared with every kind of value; calls with `& rest` and several arities at every
count, `apply`, natives in tail position, what they raise, and that nothing is left alive. `tests/data.lun`: a key
read then written, then written under another key, into another map, after a `dissoc`, in a map held twice.
`tests/inline.lun`: `mapcat` with vectors written out behind ifs and lets, order of evaluation, raising,
non-vectors. Fuzzers: `tests/native.py` (mixed compares, `vary`: variadic calls, apply, tail natives, mapcat, keys
read then written), `tests/maps.py` (read k then write k or another key, or remove one and write a third; vector
keys), `tests/versions.py` (the same against maps held several times). `native.py`'s helper `h0` now ends on a
NaN: the new random stream found a seed where it recursed for ever in the interpreter too.

### Left

- 2017d22 is still hash and compare: `getv` 184, the emitted function 167, `vhash_` 115, `veq_` 108 of 737 ms.
  The hash of a two-int vector is four `mix`es, fixed by the print order of maps.
- `share` sees one function's nodes: a key built in a caller and again in a callee that was not copied is built
  twice.
- The layout sensitivity (3% from an unrelated edit) is the floor under any claim smaller than that.

## Revision 30 (2026-12-06, branch kernel): `lunula check`

Revision 27, item 8 took a checker "as a tool, not a type system". Built; what it does, what it leaves out and
the measurements are in `spec/check.md`, the tests are `tests/check.sh`.

- **Ruling: it is the compiler, told not to stop.** The compiler already refuses an undefined name when it
  compiles the form that holds it (a name is known if it is a local, a global with a value, or a `def`/`defn` of
  the file, which `eval_src` declares before the first form). Running a file shows the first; `lunula build`'s
  mode (`defsonly`: analyse everything, run only definitions) never asked. Check is that mode with the error
  turned into a line of output, so there is no second analyser and a warning is what running would have said.
  Calls are noted where analysis makes the node and judged at the end of the file against the function's
  `Proto`, as `enter_slow` judges them.
- **Ruling: only what is sure.** A check people learn to ignore is worthless. A call is judged only when the
  global holds one known function: not when its last `def` did not run (`(def f (memoize f))`), not when it was
  redefined between the call and the end. Over the repository's 392 files it gives three warnings, all three
  true (suites calling with a wrong count on purpose); in a mutation test it found 321 of 322 wrong counts and
  321 of 323 undefined names put in, the rest being inside quotes and macro templates.
- **Ruling: `match` is left out.** Tags are open: a tag exists by being written or made from data, and nothing
  declares a closed set, so "misses a tag" has nothing to be measured against but the tags a file happens to
  mention. A declared closed set would be a language change; not proposed here.
- **Macros** are expanded, which runs them, as compiling does. Top-level `def`s of literals and functions run
  (the `simpledef` of `lunula build`); a macro that needs a computed `def` cannot be expanded, and its form is
  skipped with a note on stderr that is not a warning. **Imports** run as imports do (no I/O). **`*names*`** in
  functions are parameters; `main`'s are compared with what the host gives. **Names defined later** are
  declared by the scan `eval_src` already has; check extends it to a `def` anywhere in the text, so that
  `(eval '(def x 1))` at top level is no false warning. **`capture`** needs nothing: expansion is the real one.
- **Ruling: a file may be a library.** A library can define `peek` or `count`; a program cannot, and nothing in
  a file says which it is. A file with a top-level definition named as a built-in is read as its importer
  reads it (`renm`, every top-level name with the prefix `./`, so that a name its macros write is the file's,
  hygiene's rule 7); in any other file no name is renamed, because a macro that takes a name apart would then
  expand differently than in the program. A program that redefines a closed built-in gets no warning; it fails
  at once when run.
- **Ruling: the calls are noted by a hook, not a walk.** The task preferred walking the node tree. The tree has
  no generic visitor (each of `live`, `ncopy`, `quiet` switches over the kinds itself), every call node of a
  global is made at one place in `an_`, and only there is the number of names passed for you known. One line
  there against a third switch.
- **Cost:** 35 lines of `lunula.c` added, 9 changed; nothing on any path when not checking but one test in
  `eval_src`'s error handler and one `&&` at each of three places in analysis.
- **Open:** warnings come in two groups (compile-time, then counts) instead of sorted by line. A `def` of a map
  or vector literal does not run under `defsonly`, so a macro reading one is "not checked"; widening `simpledef`
  would change `lunula build` too. A lower bound for functions of several arities needs the arities kept.
  Editors: the output is the `file:line: message` that `:make`/quickfix read; nothing is wired up.

## Revision 29 (2026-12-05, branch kernel): macro hygiene

Revision 27, item 8 took hygiene on. Done; the rules, the code and the measurements are in `spec/hygiene.md`, the
suite is `tests/hygiene.lun`.

- **Ruling: the expander marks the arguments.** `(defmacro m [x] (list 'let ['t 1] (list '+ x 't)))` with
  `(let [t 10] (m t))` gives 11, and `(let [list 5] (pair 1))` calls the global `list`. A symbol's word carries a
  mark above its name's number. A macro gets its arguments with a bit set on every symbol; in the result, symbols
  without the bit are the macro's and get a number new for that expansion. A local is found by name and mark; a
  marked name that is no local is the global, special form or macro. `=`, hash and the printer ignore marks and
  `quote` removes them, so macros still take and return plain lists.
- **Why not the others.** A backquote that qualifies (Clojure) leaves every macro built with `list` and `quote`
  as it was, the motivating one and six of the prelude's included, and needs `x#` written by hand. Symbols as
  objects with sets of scopes (Racket) would make every macro that takes its arguments apart unwrap them, for
  local macros that Lunula does not have.
- **With it:** `quote if let fn def defmacro` cannot be names of locals. Names in earmuffs are never marked (they
  are passed by name); `(capture 'it)` is a plain name as the macro's user wrote it, and `~'it` is not. `def` in an
  expansion names the global. A library macro's own names are the library's. What the compiler and the reader
  write (`get`, `deref`, `hash-map`, `apply`, `do`...) means the globals. `x#` is read as a plain name
  (`autogensym` is gone): each expansion's `t#` is its own, where before a template had one `t__N` for all its
  expansions (`(vecof [] 1 2 3)` in the suite gave `[3 3 3]`). `gensym` stays for globals' names; the prelude's
  uses of it were left, they are correct either way.
- **Fixed on the way:** `{...}` and `#{...}` inside a backquote were built as calls, so
  `` `(let [{:keys [a b]} ~m] ...) `` was "bad binding pattern"; they stay literals (`qqf`, `%concat-list`).
- **Cost:** compile time +0% to +6% on six programs, run time unchanged, 94 lines of `lunula.c` added or changed. 287 of 10,800 digest
  lines differ, each for a symbol constant that was `x__N` and is `x#`, or for a backquoted map (spec, "Measured").
- **Not found:** Revision 27 says the copies of prelude functions are safe only because the prelude names its
  parameters `%x`. Six probes with locals of those names around `map filter some reduce update` gave the same
  values as `LN_NOINLINE=2`. No proof; the names stay.
- **Open:** `macroexpand-1` shows no marks, so two `t`s that differ print alike. `renm` could stop renaming
  inside backquotes if `core/NAME` got another home. The prelude's `(gensym)` temporaries could be plain names.

## Revision 28 (2026-12-05, branch kernel): where built programs spend their time in collections

The complaint: `lunula build` makes integer code 4-8x faster than the interpreter, but 2015d10, 2017d22, 2023d17,
2020d15, 2016d16, 2022d20 and the `map` benchmark only 1.1-1.7x. This revision profiles those seven as built, tests
four guesses about what would pay, builds what measured best for its risk, and says what is left.

**How it was measured.** `bench/prof/`: `mk.sh` makes a build of any commit with every benchmark built by it,
`cmp.py` runs two such builds alternately and prints the best time of each program both ways (outputs compared by
md5), `gprof.sh` profiles a built program (the emitted C and the runtime under clang -O2 -march=native -pg; gcc -O2
does not vectorize and put half of 2022d20 in `f_slice`, where the shipped build spends a sixth). gprof's seconds
leave out the kernel, which is where the first finding was: `/usr/bin/time` gives user, system and page faults.
Hand-overs were counted by rewriting `leave` in the emitted C to count per site; upper bounds were written by hand
(the benchmark's source changed, the emitted C edited, or a C loop over the runtime's own functions).

### The profile (start commit 74282ca, built)

| program | wall = user + sys, memory | where the time is |
|---|---|---|
| 2016d16 | 0.72 = 0.28 + **0.43**, 582 MB | page faults (221K): the kernel maps two 285 MB vectors 4 KB at a time. User: the emitted loop 0.19, `ovapply` 0.16 (the flat copy of a shared vector), `freeobj` 0.05 (35M ints tested one by one), `slice` 0.03 |
| 2015d10 | 0.69 = 0.53 + 0.16, 204 MB | 80K faults; `freeobj` 0.14 (11M two-item vectors), `f_runs` 0.14, emitted 0.17, calls of the closure 0.10 |
| 2020d15 | 0.70 = 0.58 + 0.11, 238 MB | 59K faults; the rest is the emitted loop reading and writing a 240 MB vector at random (the C port takes 0.50) |
| 2022d20 | 0.70 user | the emitted `index-of` loop 0.31 (275M steps of 4.6 cycles), `freeobj` 0.12 and `slice` 0.12: 220K slices of 2500 ints, each int tested for a pointer when copied and again when freed |
| 2017d22 | 0.94 user | per step of 10M: `[x y]` built twice and freed twice, hashed twice (`vhash_` 0.21 with two keyword hashes), `mget`/`getv` 0.23, `veq_` 0.09 (the stored key is behind a pointer), `mput`, emitted 0.17 |
| 2023d17 | 0.39 user | spread: emitted `moves` 0.14, 8.3M frees, 5.7M small vectors made, 2.45M hand-overs (below) |
| map | 0.137 | `mfind` twice an iteration through `R.getv` and `R.massoc`. The same loop in C over the runtime's functions: 100 ms calling `getv` and `rt_massoc`, 61 ms with one hash and one probe, 23 ms when the table fits the cache (1009 keys): 40 ms is the table (6.3 MB, a cache miss a probe) |

Reference counts on reads are a tag test where the item is an int and showed nowhere. Hand-overs to the interpreter:
under 1300 a run in every program but 2023d17, which has 2.45M: `(range a b)` (a variadic prelude function: compiled
code calls only a function whose `sig` is the argument count, 923K calls) and the closure `(fnil conj [])` gives
`update` (764K, at two sites: the caller leaves to call the closure, and the closure's C leaves at its tail call
of the `conj` it captured; `bench/prof/leaves.sh` counts them per site). Calling `%range` instead by hand: 0.45 ->
0.42 s.

### The four guesses

- **(a) vectors of small ints stored raw (no count per item, copied and freed as blocks): the gain is real, the
  representation is not needed for most of it.** 2022d20 built 713 ms; with every count test skipped (valid there:
  all ints) 449; with the items tested in blocks of 64, same representation, 551-559. So the representation is worth
  a further 1.23x on one program (and would let its `index-of` loop compare raw words), for a change to every
  native that reads a vector, freeze/thaw, the emitter and `lunula_rt.h`. Rejected; the block test is built (below).
  A flag "this vector holds no pointers" would give the 449 without the representation, but every in-place writer
  would have to clear it, and one that forgot would free live values. Narrower items (2016d16 holds 0s and 1s in
  8 bytes each, 2020d15's C port uses 4-byte ints) are the part of (a) nothing here replaces.
- **(b) `[x y]` cheap as a map key: confirmed as the cost, not built.** 2017d22 with the key built once a step (by
  hand): 0.94 -> 0.85 s; with an int key `(+ (* x 100000) y)`: 0.49 (interpreted 1.40 -> 0.76). The 1.9x needs the
  key inside the map's entry (no pointer to follow, no allocation), which means a new kind of immediate value: all
  eight tags are taken, and every reader of vectors would meet it. A hash kept in the vector has no room in the
  16-byte header and saves one of two hashes of two *different* vectors only if the compiler also shares the key.
  What was cheap is built: the two keyword lookups a step in 4-key maps no longer hash (below). Left: sharing
  `[x y]` between the `get` and the `assoc` in the compiler (10%).
- **(c) runtime fast paths visible to the C compiler: confirmed for maps, built.** Vector reads were inline already.
  `map` built: 148 -> 102 ms with the int-key probe of `get` and the in-place replace of `assoc` in the emitted C
  at every site, 107 as one copy a program, which is what was built (item 3 below).
- **(d) no count on reads the compiler can see are borrowed: rejected.** On an int the pair is two tag tests. In
  2022d20's `index-of` the loop's registers were spilled at its back edge (the emitter's limit of 4 versions a
  join); with the limit at 16 they stay in C locals and the program gains 5% (631 -> 597 ms, a noisy pair), for
  12% more C. The loop's 4.6 cycles are the vector test, the bounds test, `same` on two words and the overflow test.
  The count pair itself was not timed alone (that needs the emitted C edited by hand at each read): the 5% is for
  everything the spills cost, the pair included, so it is the bound this rejection rests on.

### Built

1. **2 MB pages for memory by the megabyte** (not one of the guesses: the profile's first line). Linux gives
   transparent huge pages only to memory that asks when `transparent_hugepage/enabled` is `madvise`, the usual
   setting; with `always` nothing changes, with `never` nothing can. A block of 4 MB or more (`HUGE_AT`) is asked
   for at `malloc` and `realloc` (`huge`), sized so that malloc's mapping is a whole number of 2 MB, which the
   kernel then aligns (`HUGESZ`); the small objects' arena, once it has passed 32 MB (`ARENA_AT`), grows by aligned
   4 MB mappings of its own. glibc's own threshold for mapping a block moves up to 32 MB as blocks are freed;
   `mallopt` pins it at 4 MB so that such a block is always a mapping (and keeps up to 32 MB of freed smaller
   blocks instead of returning them page by page). An embedding build leaves `mallopt` alone.
   - Found on the way: advice on *part* of malloc's mapping (the first version skipped the header's page, the second
     advised the size asked, not the size mapped) splits it in two, `mremap` then fails with EFAULT, and `realloc`
     copies: 180 ms to grow a vector to 256 MB against 135 with no advice and 30 with it right.
   - The arena starts at 32 MB, not 4, to be safe: a small program (`trees`: 9 MB of small objects, recycled) has
     nothing to gain and would hold 2 MB more. With it at 4 MB `trees` measured 2% slower, which is less than the
     same binary differs by between runs here, so that number decides nothing. 2015d10 keeps 34K of its 80K
     faults (medium blocks and the `dead` stack): left.
   - Page faults, interpreted: 2016d16 221K -> 19K, 2015d10 80K -> 34K, 2018d14 44K -> 3K, 2020d15 59K -> 2K
     (system time 0.43 -> 0.11 s, 0.16 -> 0.09, 0.11 -> 0.01, 0.11 -> 0.02). Peak memory: 582 -> 588 MB, 203 ->
     174, 169 -> 165, 238 -> 241; `trees` 7.3 MB both.
   - Cost in memory: a big block is rounded up to 2 MB, so each can hold up to 2 MB it does not use, and up to
     32 MB of freed blocks under 4 MB stay with the process.
2. **Items counted and dropped in blocks** (`anyptr`, `incs`): `freeobj`, `slice`, `vown`'s copy, `into` from a
   shared vector and `ovapply`'s flat copy test 64 items for a pointer in one pass (clang makes it wide compares)
   and walk only a block that has one; a short vector and the last few items are walked as before. `ovapply` and
   `into` copy with `memcpy` first.
3. **Maps with int keys in compiled C** (`ln_getv`, `ln_massoc`, `ln_mfi` in the preamble of `lunula_rt.h`): `get`, `(m k)`
   and the other reads find an int key of a hashed map with a probe that is in the program's own C; `assoc`
   replaces the value in place when the map is hashed, not a set, held once and has the key. Everything else is
   the runtime's as before. `Rt` is unchanged, so cached native code still loads. The two functions are one copy
   a program (`noinline`), not one a site: copied into each of 2017d22's 101 sites they made `lunula build` 8%
   slower (2.73 -> 2.97 s; 2023d17, 222 sites, 10.0 -> 10.25) for 4% on `map` (102 -> 107 ms); as one copy the
   build takes what it took (2.92 and 2.93 s in one alternated run). The names carry `ln_`/`Ln` because `defc`
   code is compiled after the same preamble.
4. **A packed map is searched by key** (`getv` in lunula.c): 16 entries or fewer and a key equal only to itself (int, keyword,
   nil, boolean): no hash is computed. The interpreter gains it too (`(turns s)` in 2017d22).

Programs cannot tell: no value, hash, print order, digest, error or copy count moves (`%copies` and `%live` count
what they did; the suites that pin them pass). Tests: `tests/data.lun` (a pointer at every position of vectors of
1 to 200 items through slice, into, conj, a view and an overlay, with `%live` back to where it was; a 9.6 MB vector
grown by `conj` and 300K small vectors), `tests/native.lun` and `hmap` in `tests/native.py` (hashed and packed maps,
sets, a map held twice, keys absent, float and past 61 bits, built against interpreted under ASan).

### Results

Start commit against this one, run alternately (`bench/prof/cmp.py`), wall time; the seven programs of the complaint
in bold. The machine was shared while this was measured: the same binary under two paths differed by up to 3%
built and 6% interpreted (2024d06: 1149 and 1083 ms), so a ratio within a few percent of 1.00 says nothing.

| ms, best of 5-7 | interpreted before | after | | built before | after | | built against interpreted, before | after |
|---|---|---|---|---|---|---|---|---|
| **2015d10** | 960 | 852 | 0.89 | 786 | 662 | 0.84 | 1.2x | 1.3x |
| 2015d18 | 1448 | 1371 | 0.95 | 299 | 298 | 1.00 | 4.8x | 4.6x |
| 2015d20 | 1172 | 1149 | 0.98 | 373 | 331 | 0.89 | 3.1x | 3.5x |
| 2016d12 | 1186 | 1169 | 0.99 | 433 | 428 | 0.99 | 2.7x | 2.7x |
| **2016d16** | 1295 | 882 | 0.68 | 780 | 363 | 0.47 | 1.7x | 2.4x |
| 2017d05 | 718 | 706 | 0.98 | 93 | 94 | 1.00 | 7.7x | 7.5x |
| 2017d15 | 1903 | 1937 | 1.02 | 556 | 556 | 1.00 | 3.4x | 3.5x |
| **2017d22** | 1482 | 1504 | 1.01 | 1116 | 1030 | 0.92 | 1.3x | 1.5x |
| 2018d14 | 1886 | 1843 | 0.98 | 695 | 614 | 0.88 | 2.7x | 3.0x |
| 2018d18 | 1713 | 1644 | 0.96 | 480 | 479 | 1.00 | 3.6x | 3.4x |
| 2019d16 | 738 | 746 | 1.01 | 170 | 171 | 1.01 | 4.3x | 4.4x |
| **2020d15** | 1223 | 1059 | 0.87 | 745 | 571 | 0.77 | 1.6x | 1.9x |
| 2020d23 | 580 | 572 | 0.99 | 339 | 276 | 0.81 | 1.7x | 2.1x |
| **2022d20** | 1235 | 1020 | 0.83 | 752 | 566 | 0.75 | 1.6x | 1.8x |
| **2023d17** | 567 | 571 | 1.01 | 429 | 428 | 1.00 | 1.3x | 1.3x |
| 2024d06 | 1132 | 1146 | 1.01 | 479 | 472 | 0.99 | 2.4x | 2.4x |
| empty | 3.0 | 2.2 | 0.74 | 2.9 | 2.5 | 0.86 | 1.0x | 0.9x |
| fib | 239 | 240 | 1.01 | 42 | 41 | 0.98 | 5.8x | 5.9x |
| loop | 222 | 219 | 0.99 | 104 | 104 | 1.01 | 2.1x | 2.1x |
| trees | 254 | 256 | 1.01 | 156 | 156 | 1.00 | 1.6x | 1.6x |
| **map** | 198 | 190 | 0.96 | 152 | 117 | 0.77 | 1.3x | 1.6x |
| sieve | 472 | 340 | 0.72 | 208 | 155 | 0.75 | 2.3x | 2.2x |

2018d18 built was 5% slower until the big-block path of `alloc` was moved out of line (`bigalloc`): `alloc` is
copied into its callers, and the extra code cost there without ever running (found by turning the changes off one
at a time). `trees` built read 1-3% slower in some runs and equal in others, with and without that change: layout.
Start-up (`empty`) is unchanged. The time `lunula build` takes is unchanged (2017d22: 2.92 and 2.93 s, best of 7, alternated).

### Left, and why

- 2017d22 and 2023d17: vector keys (guess b) and small vectors made and dropped by the million. The next step
  that pays is in the compiler, not the runtime: share `[x y]` between a `get` and the `assoc` that follows.
- Calls of variadic functions from compiled C leave to the interpreter (2023d17: 7%). The fix is a runtime entry
  that packs the rest arguments as `enter_slow` does and calls the callee's C.
- 2022d20: the `index-of` loop (half of what remains) and the second pass over each slice.
- 2015d10: 11M two-item vectors, each allocated, passed to a closure and freed; fusing `mapcat` over
  `partition-by` would remove them.
- `map`: 40 of its 100 ms are cache misses in a 6.3 MB table of 24-byte entries; one probe instead of two (a fused
  `(assoc m k (f (get m k d)))`) would save about 25 more.
- 2020d15 is within 20% of the C port (501 ms on 2026-12-04); what remains is 8-byte items where C has 4.

## Revision 27 (2026-12-05, branch kernel): rulings on two outside reviews

The user passed on two reviews of `lunula.c` (one proposing a redesign, one critiquing it). Rulings, in the order of
the work:

1. **Every copy of a function is guarded, and redefinition is never an error.** Done. Global functions copied into
   their callers sat behind `JNG` (Revision 26); the older inliners (a built-in's body, `reduce` fusion,
   `(update m k inc)`, with `-O` a function given fn literals) marked the global and refused a later `def` ("X has been
   copied into earlier code: define it before its first use"). That error is gone: all of them are guarded the same
   way, and a name defined again after code that copied it is what that code calls from then on, a loop that is
   running included (`tests/inline.lun`, in every mode the file runs in and built).
   - **The guard is not an instruction.** A `JNG` per copy would have put a dispatched instruction in front of every
     `(dec i)` in a hot loop. Instead a function carries a table of its copies (`Gsite`: where the copy starts, where
     the call it stands for is, which globals it took and what each must hold), and when `def` changes a global that
     has copies, the first instruction of each is overwritten with a jump to the call; it is put back if the global
     holds the old value again. Unchanged, a copy costs the VM nothing: `JNG` is deleted, and the copies of Revision
     26 lost theirs (2017d15 interpreted 1.99 s -> 1.77 s).
   - The call behind a copy is laid out past the function's last instruction with a jump back, so the copy does not
     jump over it (unless the copy ends in a move, which later peepholes look back at, or returns by itself). It is
     analysed as a plain call: nothing is copied into it (`cold`), or code would double at every level of nesting.
   - What a copy must hold: for a function of the program, that very function (a constant); for a built-in, the value
     the prelude gave the name (`bootv`). A built-in that the prelude itself names can never be redefined
     (`prelude_uses`, unchanged), so its copies need no guard and get none: the names are marked as the prelude is
     read (`pumark`; 69 of them, `inc`, `map`, `filter`, `reduce`, `range`... among them). Guarded in practice: `dec`,
     `sum`, the few built-ins only the std library names, `%` names, and the program's own functions. The prelude's own
     code is not guarded either (nothing in it can change).
   - Compiled C cannot be patched, so there a copy starts with a check: one flag (`*R.gsbad`: is any copy anywhere
     off), then the globals; if off, the function goes on in the VM at the call. A check in one arm of a small `if`
     kept the C compiler from making the `if` a select (2017d05 built 86 -> 116 ms, all of it mispredicted branches),
     so before a branch that leads straight to a copy the check is made early (`Ctx.ck`): 86 -> 92 ms, the cost of
     the flag test once an iteration, and what remains of this change in the built column. The fast tier checks on
     entry, as before.
   - Freeze writes the table (globals by name) after the code, thaw checks and registers it; a function's digest
     takes the table in place of the `JNG` instructions. **Digests change on purpose** for functions that hold a
     guarded copy: those with copies of program functions (the `JNG` words are gone) and those that copy `dec`,
     `sum` and the like (now guarded). Functions with no guarded copy keep their digest. `LN_ABI` went up (the
     runtime table gained `bootv` and `gsbad`).
   - Known difference from a plain call, as for Revision 26's copies: a copy that is already running when its
     function is redefined (by something the copy itself calls) runs to its end; the new definition is seen at the
     next entry. For a built-in's copy that includes the evaluation of its arguments.
   - Measured against 9f7a066, alternating, best of 3 (best of 5 for the six marked *), ms (interpreted before/after,
     built before/after): 2015d10 847/851 701/711, 2015d18 1261/1259 290/282, 2015d20 1090/1075 350/361, 2016d12*
     1108/1118 410/410, 2016d16* 1176/1199 699/697, 2017d05* 675/669 86/92, 2017d15 1992/1770 533/530, 2017d22
     1329/1325 959/953, 2018d14 1770/1816 651/642, 2018d18 1537/1500 432/429, 2019d16* 736/694 164/163, 2020d15*
     1138/1134 718/710, 2020d23 594/585 258/262, 2022d20* 1185/1182 682/707, 2023d17 557/542 407/398, 2024d06
     1112/1112 462/458; fib 245/245 44/44, loop 227/226 103/104, map 165/164 144/139, sieve 379/364 179/175, trees
     181/181 113/115. Two built numbers are worse and stay so on reruns: 2017d05 (+6 ms, the flag test above) and
     2022d20 (+25 ms of 682, not tracked down: its hot loop is the same C text as before, around a copy whose check
     now leaves for the VM where `JNG` jumped to a call compiled in place; with clang or gcc as the C compiler the
     same program is faster after than before). The interpreter runs the same instructions as before in these
     loops (checked for 2018d14 and 2022d20), and its differences of a few percent either way follow the C compiler
     that built it: 2018d14 is 3% slower built with zig cc or gcc, 7% faster with clang. Compile time is unchanged
     (`tests/core.lun` 137 -> 136 ms, `lunula test tests/std` 239 -> 245 ms; `lunula -e 1` 2.45 -> 2.46 ms and with `LN_EAGER=1` 12.4 -> 12.2 ms, best of 40 alternating).
2. **VM state goes into one struct** (`LnVM`), passed to what needs it, with no change in behaviour; measured, since
   every hot access moves. It is what embedding several VMs, and later running them on threads, needs.
   Done: Revision 32.
3. **One core form and one inliner**, replacing the four inlining paths in `an()`; ownership/liveness and what
   continuations capture belong to that form, or the complexity only moves. Done in stages, each green on `make test`
   and with the benchmarks; digests of frozen code stay as they are or change on purpose and are recorded.
   The design is `spec/ir.md`: keep the `Node` tree as the core form; analysis stops copying, and one pass between
   analysis and `live()` copies nodes from templates (a qualifying function's body as analysed), so no macro is
   expanded twice and a copy cannot differ from what it stands for. Seven stages: 0 remove assignment (nothing uses
   `%set!` any more; `N_SET`, cells, `anlet`'s retry go), 1 oracles (`LN_NOINLINE=2`, a digest dump), 2 `-O`'s
   unguarded copies go, 3 the pass for prelude functions (the speed risk, and the place to stop if instruction
   counts cannot be matched), 4 fusion as node rewrites, 5 let-bound fns, 6 program functions and tidying.
   Rulings on its open questions: its recommendations, except that `-O` is removed once it does what a plain run does
   (no flag that means nothing); the five opcodes no compiler emits keep their numbers until the digest's version
   changes on purpose; the trace is the one `LN_NOINLINE=1` gives; functions taking `*names*` or naming themselves are
   not copied yet; `imp_def`'s probe analyses are out of scope.
   - **Stage 0, assignment removed.** Done. Nothing used `%set!` (not the prelude, the std library or the tools),
     so the compiler's side of it is deleted: `anset` and its places, `N_SET`, `target`, `redo`/`dont`/`crossed`,
     `conflict`/`clash`/`asg`/`strict` and the strict branch of every argument order, `box`/`unbox`/`put`/`conv`,
     the `%mark` scopes, `Lf.bad` and `anlet`'s retry, and with them all of `Cell` (every field led only to `cap`
     or `set`), `Fc.par/capcell/bx/nbx`, `noval`, and the hint for "cannot assign". 76 lines of `lunula.c`
     (3709 -> 3633). `%set!` raises what `set!` raises (`:syntax`, "names do not change"). The VM, the verifier,
     the C emitter and thaw keep `WITH CELL CPUT RCELL RPUT` as ruled.
     Checked before deleting, on a build of the start commit that wrote a line to a file at every such place
     (entry of each function named above, each `strict`/`clash`/`boxed` that would answer true, each `->cap` test
     that would pass, each `conflict=true` and `bad=true`, the second trip of `anlet`'s loop, `asg` adding a
     variable): all of `tests/run.sh` (both builds, `-O`, ASan, the fuzzers, built code, `LN_EAGER=1`; not
     `tests/web.sh`, whose engine has no file to write to), then every suite, `aoc/`, `bench/` and `tests/std` under `LN_NOINLINE=1`, `LN_EAGER=1 -O` and
     `lunula build`, and the 255 programs of `experiments/aoc`. No place was reached (a mark put in `newid` was).
     **Digests unchanged**: name and digest of every function compiled by the start commit and by this one, over
     `tests/*.lun`, `tests/std`, `aoc/`, `bench/`, `bench/compare`, `tools/`, `experiments/aoc` (with their inputs)
     and the whole prelude (`LN_EAGER=1`), plain, `-O`, `LN_NOINLINE=1` and `lunula build`: 1225 runs, 254,980
     lines, equal in every file. One thing the comparison found: a `QGET` holds its keyword by number and `digest`
     hashes that number, so a digest depends on how many names were interned before the keyword. Dropping the
     intern of `%mark` at boot moved `:%none` and changed `get-in`'s digest; the intern is kept (one call in
     `boot()`), to go with the five opcodes when the digest's version changes, when `digest` should also write
     that keyword by name as it does for `JNEQI` (`kwword`).
     Speed, start commit twice (as is, and with the digest dump added) and this one, alternating, best of 5,
     interpreted, ms: 2017d15 1774/1719/1732, 2016d12 1077/1064/1080, 2023d17 526/529/535, 2018d14
     1749/1751/1780, 2020d15 1129/1119/1126: the bytecode is the same, and the three builds lie within 3% of each
     other in no fixed order.
   - **Stage 1, oracles.** Done. `LN_NOINLINE=2` copies nothing: no built-in's body (`copycall`: `map`, `inc`,
     the fused `reduce`, `-O`'s copies), no `(update m k inc)` in place (`updby`), no program function (`gcopy`),
     and a fn that `let` binds is a closure that its calls call (`anlet`); four tests of `nocopy`, checked one by
     one with `LN_DIS`. It holds while the prelude is compiled too, and in `lunula build` (a built
     program run in the other mode than it was built in still works: a function whose digest has no C runs as
     bytecode). Not turned off, because they are not
     copies: `((fn name [..] ..) args)` and a named fn's own tail calls as loops, `N_PRIM`/`N_NAT`, the lifted
     `try`/`handle`. `LN_NOINLINE=1` is what it was.
     `LN_DIGESTS=FILE` appends `name digest` for every function compiled to FILE when the process ends (`1`:
     stderr; `lunula test` writes each file's from its own process). The line is made when the function is
     compiled, not at the end: a form run at top level frees its constants, so its function cannot be hashed
     later. Both are in `--help`.
     **What mode 2 changes that a program can see.** No suite, guide, fuzzer or program tells; three
     differences are known, none of them new and none a bug to fix here:
     1. *When a wrong count is reported.* `(map (fn [a b] a) xs)` and `(map nth xs)` are refused when compiled
        in plain mode (`beta_`'s "fn: expected 2 arguments, got 1", and the native's count checked in the copied
        body); in mode 2 the `defn` compiles and the call raises the same `:arity` when run. Stage 3 moves plain
        mode to what mode 2 does (spec/ir.md, "known targets").
     2. *A built-in redefined while its copy runs* (item 1 above, "known difference from a plain call"):
        `(defn f [x] (dec (do (eval '(def dec (fn [y] (+ y 100)))) x)))`, `(f 1)` gives 0 plain and under
        `LN_NOINLINE=1` (the copy had started, its argument is evaluated inside it), 101 under mode 2 (the call
        finds the new `dec`); the second call gives 101 everywhere.
     3. *Traces*, as ruled: `tests/traces.sh` under mode 2 shows the frames of `sum` and of fn literals that
        plain mode's copies leave out.
     Run under it with no assertion changed:
     the 17 suites (both builds; `%live` and the copy counts included), `lunula test tests/std`, the guides'
     examples, `tests/test.sh`, `host.sh`, `notebook.sh`, `repl.sh`, `nrepl.sh`, `fmt.sh`, `aoc.sh`, the embed
     test, core, seq, inline and fast built, the prelude eagerly, and one seed of every fuzzer; `inline.py`,
     `fast.py` and `native.py` now also compare a mode 2 run in every seed. The 255 programs of `experiments/aoc`
     on their inputs and those of `aoc/`, `bench/` and `bench/compare` print the same under mode 2 as plain (by
     md5; the five that differ print timings). `tests/run.sh` now runs the suites, the std tests, the guides,
     three built suites and three fuzzers this way.
     Digests in the old modes are unchanged by this stage (same dump as stage 0, 254,980 lines equal). Under
     mode 2 the same programs give 60,934 lines; 5,546 of plain mode's 9,601 distinct functions keep their digest
     there, which is the size of what stages 3 to 6 will move.
     **A bug the dump found, fixed**: `digest` of a function holding a handler's label inside a constant (a
     closure given to `eval` in a form, as the notebook tool does) crashed, since `vcanon` printed the label with
     `pr`, which has no case for one. It now writes the label's number (a number of that run; `vcanon` already
     answered that such a value is not canonical). Seen only through the dump; `tests/run.sh` builds a notebook
     with `LN_DIGESTS` set, which crashed before the fix.
     Speed after both stages, start commit against this one, alternating, best of 5, interpreted, ms: 2017d15
     1682/1672, 2016d12 1049/1068, 2023d17 516/524, 2018d14 1707/1701, 2020d15 1112/1116. (An earlier pass with
     `bench/aoc/run.sh time`, best of 3, two pairs each, had this build 1 to 3% slower in seven of ten pairs
     and faster in three; the bytecode is the same, and a start build with only the dump added moved as much.)
   - **Stage 2, `-O` removed.** Done. `-O` copied a top-level `defn` given fn literals into its caller
     (`inlineuser`): guarded since item 1, but with no trial analysis and wherever the call stood, code that runs
     once included, where `gcopy` copies nothing. That path, `inuser`, `Glob.user` (with its branches in `copied`
     and `gwrap`, which made that guard) and the `optimise` flag are deleted (9 lines of `lunula.c`, 3640 ->
     3631), so the compiler copies the same in every run. As ruled, the flag is not kept as a
     no-op: `lunula -O FILE` is "unknown option -O" (exit 2) as any other option, `lunula run -O FILE` takes `-O`
     for the file's name as it does any word there, `lunula repl` ignores what follows it as before. Gone with it:
     the two `--help` lines, the cheat sheet's row (replaced by one for `lunula run`, so the sheet is two pages
     laid out as before), the `lunula -O` row and sentence of `bench/compare/README.md` and its `run.sh` line,
     `LnAot.optimised` (the struct, its text in `rt_preamble` and the initialiser the emitter writes; `LN_ABI` went
     up, and the built suites and `native.py` pass, so it went without harm). No environment variable enabled
     it, and neither the Neovim files nor the notebook tool passed it. `tests/run.sh` lost its `-O` runs (15
     suites and `inline.lun`, in each of the two builds), `inline.py` two of its nine runs, `kernel_fuzz.py` one of four,
     `bigint.py` one of five (its `LN_NOFAST=1` run is kept, plain); `make test` takes 6 min (it was about 10).
     `experiments/warts-*.md` and the older revisions here still name `-O`: they are dated records.
     - **What read `user` past the compiler**: the REPL's `,edit NAME`, which for a name with no input and no file
       to open wrote the function's form into the editor only when `user` was set, so only under `-O`; in a plain
       run it answered "NAME is built in" for a function the program had defined (by `eval`, or in a library).
       It now reads `Glob.std` (set while the prelude loads, cleared by a `def` of the program), which is the flag
       that says what the message says: a function of the program or of an imported library opens as its form,
       `map`, `inc` and a built-in not loaded yet (`juxt`) are built in. No new field was needed.
     - **What `-O` had been doing**: more than its name said. The test in `def` did not ask who was defining, so a
       prelude function loaded after start (lazily) was marked too and its calls went to `inlineuser` in place of
       the built-in path with its fusion: an empty program already compiled `apply` to other code and never
       compiled `reduce`. Of the 306 programs of the dump, 305 gave other digests under `-O` than plain.
     - **Digests unchanged** in plain mode, `LN_NOINLINE=1`, `=2` and `lunula build`: the dump of stages 0 and 1
       (`tests/*.lun`, `tests/std`, `aoc/`, `bench/`, `bench/compare`, `tools/`, the 255 programs of
       `experiments/aoc` on their inputs, the prelude eagerly), 66,424 + 63,818 + 60,934 + 57,303 lines, equal in
       every file. The C that `lunula build` writes for the 22 programs below differs in the three ABI lines only.
     - **Nothing relied on `-O`.** The start commit with `-O`, the same plain, and this commit, runs alternating,
       best of 5, outputs equal by md5, ms. Interpreted (`-O` before / plain before / plain now): fib 236/237/237,
       loop 219/220/218, trees 176/176/177, map 160/161/159, sieve 358/362/358, 2015d10 832/833/835, 2015d18
       1275/1249/1271, 2015d20 1111/1079/1098, 2016d12 1256/1103/1132, 2016d16 1366/1191/1208, 2017d05
       1011/664/671, 2017d15 2003/1746/1882, 2017d22 1427/1376/1328, 2018d14 1851/1769/1792, 2018d18
       1547/1537/1505, 2019d16 729/706/723, 2020d15 1294/1142/1140, 2020d23 710/591/597, 2022d20 1783/1172/1171,
       2023d17 634/535/531, 2024d06 1102/1104/1093. Built (`lunula -O build` before / `build` before / `build`
       now): fib 48/47/47, loop 105/104/104, trees 120/118/122, map 143/143/148, sieve 176/172/178, 2015d10
       730/733/728, 2015d18 325/290/290, 2015d20 426/419/419, 2016d12 586/425/423, 2016d16 814/734/736, 2017d05
       223/93/93, 2017d15 581/535/534, 2017d22 1076/997/988, 2018d14 694/651/650, 2018d18 428/440/440, 2019d16
       164/164/164, 2020d15 848/738/745, 2020d23 291/263/267, 2022d20 955/708/707, 2023d17 462/406/400, 2024d06
       482/460/462. Interpreted, no program is slower now than it was with `-O` by more than 1% (fib, trees,
       2015d10: 1 to 3 ms), and six are 12 to 34% faster (2016d16, 2017d05, 2020d15, 2020d23, 2022d20, 2023d17). Built, **one program had gained from `-O`:
       2018d18, 428 against 440 ms (2.7%; 445 against 455 in a second pass of 10)**; trees, map and sieve are 1 to
       4% above their `-O` time in the first pass, and in the second map is 5% and trees 2% above and sieve 2%
       below; their C text is what plain gave before, whose times moved as much (map 143 and 145 before, 148 and
       155 now), so that is taken to be the runtime's layout (not shown by an experiment, as it is for 2017d15 below). 2018d18 is not "much slower". The program defines no function
       that is given a fn literal: what differed under `-O` is the prelude's functions loaded after start and the
       copies of `mapv` and `filter` in its `step`, made by `inlineuser` in place of the built-in path. That code
       is what stages 3 and 4 write again (guarded where it must be), so 2018d18 built is one to measure there.
     - **Layout, once more.** 2017d15 interpreted is 9% slower in this build than in the start build plain
       (1734 against 1889, best of 10, and the same in three other passes) on the same bytecode. The same source
       with one, two, three or six unused functions put where `inlineuser` was gives 1939, 1901, 1838 and 1791 ms
       against 1793 for the start build in that pass; built with gcc this commit is the faster one (2682 against
       2728), with clang the slower. So it is where the C compiler put the VM, not what the VM does; no other of
       the 21 moves more than 3.5% either way. Not chased: stage 3 moves the code again.
   - **Stage 3, the pass, for prelude functions.** Done, in the smaller of the two shapes the design allows:
     the pass and the templates are in, `Node` is not slimmed and there is no fn record (below).
     - **What was built.** `def` of a prelude function named in `inl[]` (all but `reduce`: 16 functions) keeps its
       body as analysed, copied out of the arena (`tmsave`, `Glob.tm`, a `Tm`: body, parameter ids, how many
       locals, which parameters are read once and first). Analysis leaves a call of such a name an `N_CALL`.
       `compile_fn` runs `pass` over the body before `live()` (not under `LN_NOINLINE=2`): a call of a template's
       global whose arguments include a fn literal, a global or a fn that `let` binds (or any call of `inc`,
       `sum` and the like) becomes a copy of the template (`tcall`, `ncopy`, ids shifted past the function's);
       such arguments are put where the parameter is read, the others are let-bound. A fn literal is analysed
       once, in its own `Fc`, as the closure it would be; where a copy calls it, its body is copied and each
       capture replaced by a copy of the node it captured (`fcall`), so no closure is made when every use was a
       call. A global called inside a copy becomes the primitive or the native, another template's copy, or what
       `gcopy` makes from its form (`pgcopy`, which rebuilds the scope and the stack of copies from the line's
       context). A fn that `let` binds and a copy calls is copied under the budget `Lf` already had. Flags on
       the node say what analysis knew (`Node.fl`: prelude text, cold, a literal that can be copied, a pipeline's
       inner call). The guard is the one item 1 made: the copy with its arguments on one side, the call with the
       arguments analysed cold on the other.
     - **What was deleted.** The generic half of `inlinecall` with its 16-entry cache of rewritten forms:
       `inlinecall` is now the one line that calls `inreduce`. `lunula.c` is 3631 -> 3711 lines (121 added, 41
       removed): the stage adds a second mechanism before it removes the first, and the removal is stages 4 to 6.
     - **Not done.** `Node` is as it was (two fields more: `fl` and `lf`), and a fn literal is not a record but an
       `Fc` kept alive and copied from. `inreduce`, `gcopy` and `Lf` stay on forms, as the stage says.
     - **Room.** A function has 250 locals. Analysis-time copies (`inreduce`, `gcopy`, `Lf`) and the pass take
       them at different times and do not see each other, and a copy accepted outside leaves the loops inside
       it without room, which costs more than the outer copy saved. Three rules stand in for one budget, each
       found by a program that got slower without it: `Fc.est` counts, during analysis, the locals the pass
       will want for the calls seen so far, and the analysis-time tests add it (without: 2022d23 +3.7%, an
       outer `reduce` copied into `main` and the `map`s inside left as calls); `gcopy` asks that the whole
       body of the function fit (`Glob.gnl`; 2020d24 +6% without); and the pass puts a fn literal at a
       parameter only if its body, with what the pass will copy inside it, fits at every call there, else the
       literal stays one closure with a function's room of its own (2024d12 +0.8% without, and a closure made
       at each item where one had been made before the loop). Counting ids at analysis time alone, with no
       estimate, refused too much (2022d20 +94%); an estimate that also counted a program function given by
       name, too (2024d25 +2.2%). This is a patch for the time the two mechanisms live side by side: one budget
       is possible when stage 6 has moved `gcopy`.
     - **Instruction counts**, start commit against this one (a `-DLN_SWITCH` build counting at `dispatch:`),
       outputs equal by md5. `bench/compare`: fib 134373674/134373642, loop 210000524/210000492, map
       35300534/35300502, sieve 192101969 both, trees 76021870/76021838 (the 32 are once a run, not in a loop).
       The 16 AoC programs: twelve equal to the instruction (2015d10 241036109, 2015d18 600591908, 2016d16, 2017d05,
       2017d15 1305181352, 2017d22, 2018d14 1221986760, 2018d18 681036824, 2019d16, 2020d15, 2020d23, 2023d17),
       2015d20 -32, 2024d06 -32, 2022d20 -53 (508666516/508666463), 2016d12 +43 of 696858675 (while compiling:
       the program's own loop runs the same instructions). Over all 303 programs of the dump that run (suites,
       `aoc/`, `bench/`, the 255 of `experiments/aoc`): 26,952,646,446 -> 26,907,277,766 (-0.17%); 242 within
       0.01%, 52 fewer, 9 more: 2024d08 +0.43% (3465 instructions of 810 thousand: 242 closures more in
       `antinodes`; not looked into further), 2023d14 +0.37% (`spin` is now copied at both its calls in
       `spin-n`, and the copy of a copy calls `tilt-segment` where `spin` itself has it copied), 2015d07 +0.20%
       (303 instructions), 2017d16 +0.20% (66 thousand tail calls of a global became jumps, two instructions
       each), and five under 0.11%. The five `bench/*.lun` that print times differ from run to run in the start
       build too; with the digits removed their output is equal.
     - **Wall time**, builds alternating, best of 5, ms, before/after. Interpreted: fib 257/259, loop 233/234,
       trees 189/188, map 168/168, sieve 373/376, 2015d10 886/880, 2015d18 1340/1371, 2015d20 1117/1108, 2016d12
       1149/1136, 2016d16 1256/1251, 2017d05 705/681, 2017d15 1773/1766, 2017d22 1366/1395, 2018d14 1818/1801,
       2018d18 1569/1581, 2019d16 800/704, 2020d15 1154/1164, 2020d23 601/597, 2022d20 1194/1206, 2023d17
       542/538, 2024d06 1113/1110. Built: fib 45/45, loop 103/103, trees 119/117, map 145/142, sieve 174/175,
       2015d10 729/737, 2015d18 285/285, 2015d20 354/354, 2016d12 417/418, 2016d16 744/740, 2017d05 90/90, 2017d15
       528/529, 2017d22 973/971, 2018d14 651/650, 2018d18 440/428, 2019d16 163/162, 2020d15 718/714, 2020d23
       261/259, 2022d20 706/726, 2023d17 395/402, 2024d06 459/460. Interpreted, all within 2.3% but 2017d05
       (-3.3%) and 2019d16 (-12% in this pass, -4.4% in another: equal bytecode). **Built 2018d18**: its C
       differs from the start commit's in 4 lines (the ABI lines), and it measured 441/444, 440/442, 440/428 and
       433/424 in four passes: nothing changed for it, and what `-O` gave it is not back; that would be stage 4.
       **Built 2022d20 is the open row**: +4.3%, +3.2%, +2.9% and +2.8% in four passes (699/718 in the last, of
       9). Its instruction count is equal; its C differs in `main` (a `reduce` of 10 iterations over `mix` is
       now a loop there, where it had been a closure given to `reduce`), in that closure and in `reduce`, which
       are no longer compiled, and nowhere else once function numbers are normalised, so the hot function has
       the same text. Programs whose C is equal move 1 to 2.7% either way between these two builds (2023d17
       +1.1 to +2.7%, 2018d18 -2.7 to +0.6%), so this is at the edge of what layout explains and was not shown
       to be layout by an experiment.
     - **One layout was measured and dropped.** The first version evaluated a guarded built-in's arguments
       before the guard and gave the call behind it the values (as `LN_NOINLINE=2` orders them, and half the code
       in the cold call). It ran 2 million fewer instructions on 2015d18 (the no-op at a copy's start was needed
       less often) and was 3.7% slower built (278 -> 288 ms, three passes): the C emitter puts its check where the
       copy starts, which was then a join after the argument's branches, 35 checks in the file for 17. Putting
       the arguments back inside the copy gave 279. So the guard's layout is the one analysis-made copies have.
     - **Compile time**, alternating, best of 30, ms: `tests/core.lun` 138.5/134.6, `-e 1` 1.7/1.6, `LN_EAGER=1
       -e 1` 10.6/8.9, `tests/inline.lun` 44.4/43.5. `tests/web.sh` passes (`an_`'s frame did not grow; the pass
       recurses on nodes, one frame of `pass` a level).
     - **Digests.** `LN_NOINLINE=2`: unchanged in all 318 files (60,869 lines; the two suites that got tests have
       50 lines more). Plain: 194 of 318 programs have a function that differs, 2181 lines of 66,349 gone and 1249
       new; `LN_NOINLINE=1`: 171 programs, 1462 and 900; built: 178 of 305, 2489 and 1708. By what the function
       is, plain: 1781 anonymous fns, 89 `main`s, 202 macros and prelude functions, 68 named functions of
       programs (57 names in 53 programs). The kinds, each seen in the bytecode of samples:
       (a) macros whose expansions hold gensym'd names (`or`, `and`, `%for`, `doseq`, `match`, `if-let`,
       `when-let`, `dotimes`, `time`, `dbg`, `with-out-str`, `%try`, `%fn-arities`): the same instructions, a
       symbol constant with another number (the counter runs differently: fewer forms are analysed twice).
       In the prelude loaded eagerly these are 9 of the 10 named functions that differ (of 753
       lines), the tenth is `%c-wrap`, where `each` bound by `let` is now copied at both its uses.
       (b) fn literals: a literal given to a built-in is compiled as a closure only if a use needs the
       value; before, each trial and each copy that kept it compiled one. Most of the 1781 are these (932
       fewer lines in all): the same function compiled fewer or more times.
       (c) `reduce` itself is no longer compiled in programs that only called it through copies (19 programs).
       (d) functions where a copy is now made or not made: `main`s and the 68 named ones, by the rules under
       Room (a fn literal no longer uses its caller's locals until it is copied), and a fn bound by
       `let` to another name for a fn (`(let [g f] (map g xs))`) is copied.
       Nothing else was found in the samples; the oracle for values is mode 2, whose digests did not move.
     - **Behaviour**, all toward what `LN_NOINLINE=2` does. `(zero? (sum (map f xs)))` and the like evaluated
       the inner call twice when the outer built-in read its parameter twice (`(*println* x)` in `f` printed
       each line twice; `tests/core.lun` has it now): the inner call is put at a parameter only where it is
       read once. A fn literal given to `map` with the wrong number of parameters was an error when the form
       was compiled, outside any `try` in the function; it is `:arity` when the call runs. `def` inside an
       argument of a copied built-in at top level was "def belongs at top level" (the copy counted as being
       inside a function); it is allowed, as it is in a plain call's argument.
     - **Checks.** `make test` green (ASan, the fuzzers with their `LN_NOINLINE=1` and `=2` runs, `tests/traces.sh`:
       traces equal to `LN_NOINLINE=1`'s, `tests/web.sh`, the built suites, the guides). `tests/inline.lun` has
       the new cases: a redefined program function given to `map`, `filter` and `some` by name, fns bound by
       `let` captured by literals, the wrong count, three levels of built-ins.
   - **Stages 5 and 6: analysis copies nothing.** Done together (start 0c624f1); the pass is the one copying
     mechanism. `lunula.c` 3899 -> 3831 lines (118 added, 186 deleted), where this
     item expected the two stages to add about what they delete: the second analysis of the cold side and the
     stack of functions being copied turned out to have no successor. `sizeof(Glob)` 104 -> 80.
     - **Stage 5, a fn that `let` binds.** `anlet` makes a plain `N_LET` over the `N_FN` and writes the two
       budgets on the fn node (`id`: the size of its form, at most 80; `argc`: 240 nodes of copies); `fcall`
       copies the body where the local is called and the pass drops the `let` when no other reader is left. The
       local keeps the literal under another name when it is an argument of a copy (`barg`; `(total by-row)` in
       2025d06 lost its copy without it), and `chain` leaves out the `let` of a plain local nothing reads.
     - **Stage 6, a function of the program.** `def` keeps a template of a small plain `defn` (`gcopyable`,
       `tmsave` with the form's size; `Cp.perm` 2: the template holds the body's fn literals, each with a copy of
       its `Fc`). `tcall` copies it under the conditions analysis had: only where the call is in a loop, a fn or
       another copy, three deep, never into itself (`nest` reads the chain of trace contexts in `Fc.oinl`: no
       stack of functions being copied), 400 form nodes a function (`Fc.gbud`), and room for its locals. The
       layout is the old one: arguments bound outside the guard, the call behind it takes the locals and fn
       literals written again, a trace context for the copy (`ctxnew`). Whether the call a copy stands for was in
       tail position is now written by `gen` when it meets the copy's first node (`Inl.tail`; `incall` gives the
       node the call's line), since the pass does not know it.
     - **Cold code without a second analysis.** The call behind a guard was the arguments analysed again with
       `vm->cold` set. It is now a copy of the nodes made with `Cp.cold`: `ncopy` takes the call side of every
       guard it meets and marks what it copies `NF_COLD`. `anupdate` analyses its arguments once. `vm->cold`,
       `coldall` and the save and restore of analysis state around `eval` are gone.
     - **Room.** One rule for a program function: the caller's locals plus the template's `full` (the locals of
       the function as compiled, its own copies included, written when `gen` meets its `def`) at most 150. At 250
       `main` of 2022d20 took four more copies (608 -> 775 instructions, its C +5.1%), the case Revision 31
       traced a slow-down to; at 150 it has 656 and the C is 2.2% smaller than before. `Fc.est` is kept for one
       reader, the test in `tcall` that a fn literal fits at each call of its parameter: without it 13 programs
       ran more (2022d15 +13.4%, 2025d09 +3.1%, 2016d11 +2.1%). Deleting it too passes the limits set for this work (the 21 unchanged, the 304 at
       -0.111%), so it is a choice, taken for the 13. It is no longer read by analysis; `Glob.gnl` is gone. The copies 2022d15 and 2020d20 lost in a large `main` at stage 4 are not back (both run what they
       ran at 0c624f1).
     - **Deleted.** `Lf`, `lfcall`, `lfapply`, `lfval`, `Sc.lf`, `Node.lf`; `gcopy`, `pgcopy`, `newmac`, `beta_`,
       `bindform`, `formof`, `local`, `uses`, `copyable`, `outermost`; `Cx`, `cx_find`, `cx_add`, `Fc.copying`,
       `Fc.cx/ncx/ccx`, `Fc.depth`; `Sc.form/at/own/gc/pre` (a scope entry is a symbol, an id and the scope
       outside) with the form branch of `lookup` and of `an_`; `OWN`, the line maps of `cpline`; `NF_NOC`; the
       `ngstk` condition on a named fn's loop; `vm->gstk/ngstk/gnid/inpre/umx/cold/defseq/macchg/stdchg`,
       `Glob.gsrc/seq/mseq/gnl`, `coldall`. Kept: `Fc.est` (above), `Fc.gbud`, `gcopyable`, `fsize` (the unit of
       both budgets is still form nodes).
     - **Instruction counts** against 0c624f1 (a counting build; outputs equal by md5). The 21 benchmarks:
       9,903,561,968 -> 9,903,561,460, none moved by 0.001%. 304 programs (the suites, `aoc/`, `bench/`, 255 of
       `experiments/aoc` with their inputs): 26,727,469,259 -> 26,693,299,499 (-0.128%); 263 within 0.01%, 37
       fewer (2018d19 -10.0%, 2016d21 -7.9%, 2020d16 -4.8%; the suites -0.3 to -14%, which is compiling: nothing
       is analysed twice), 4 more: 2019d18 +0.563% (not explained: it moves with the room limit, +0.147% at 250,
       +0.709% at 200), 2021d16 +0.038%, 2024d16 +0.034%, 2020d14 +0.016%. `LN_NOINLINE=2`: counts equal on all
       304 and every `LN_DIGESTS` dump identical. `LN_NOINLINE=1`: -0.0004%, one program more (2024d16 +0.034%). Plain digests: of the 8458 distinct functions
       the 304 programs compile, 275 changed, in 78 programs.
     - **Time** (`bench/prof/mk.sh`, `cmp.py -n 7 -c -q 1.5`, CPU ms, best; base | new):

       | program | interpreted | | built | |
       |---|---|---|---|---|
       | 2015d10 | 550 | 550 | 480 | 450 |
       | 2015d18 | 1260 | 1260 | 340 | 270 |
       | 2015d20 | 1030 | 1020 | 360 | 350 |
       | 2016d12 | 1040 | 1030 | 410 | 420 |
       | 2016d16 | 810 | 810 | 380 | 340 |
       | 2017d05 | 650 | 670 | 120 | 120 |
       | 2017d15 | 1690 | 1670 | 510 | 510 |
       | 2017d22 | 1130 | 1160 | 700 | 700 |
       | 2018d14 | 1730 | 1630 | 540 | 550 |
       | 2018d18 | 1470 | 1500 | 460 | 400 |
       | 2019d16 | 720 | 710 | 230 | 230 |
       | 2020d15 | 940 | 950 | 520 | 500 |
       | 2020d23 | 540 | 530 | 310 | 200 |
       | 2022d20 | 960 | 940 | 410 | 410 |
       | 2023d17 | 500 | 510 | 420 | 410 |
       | 2024d06 | 1110 | 1050 | 430 | 430 |
       | fib | 340 | 330 | 60 | 50 |
       | loop | 300 | 300 | 150 | 150 |
       | trees | 250 | 250 | 150 | 150 |
       | map | 230 | 210 | 140 | 130 |
       | sieve | 410 | 400 | 150 | 150 |
       | sum | 17660 | 17480 | 7270 | 6920 |

       The clock ticks in 10 ms and the built column swings between passes with the code the same (2015d10
       built read 420 | 460 in an earlier pass of the same two builds, 2020d23 300 | 310): the large built gains
       are not claimed. The interpreted +3% rows of this pass (2017d05, 2017d22;
       2017d22 read +2% in the other pass too) run the same bytecode as before, every digest equal: what
       differs is where the interpreter's own code lies. The rows that read 3% or more slower in the
       first pass, with 2022d20, were run again with
       the interpreter and the programs built under four more flag sets (`-falign-loops=32`; `-falign-loops=64
       -mbranches-within-32B-boundaries`; `-falign-functions=128`; `-falign-functions=32 -falign-loops=16`),
       new/base interpreted and built: 2015d10 1.00 1.00 1.02 0.96 and 1.04 1.04 1.00 0.98; 2023d17 0.96 1.00
       1.02 1.00 and 1.00 0.98 1.05 0.88; 2020d23 1.04 1.02 0.95 1.02 and 1.03 0.97 1.03 0.94; 2015d20 0.99
       1.01 0.97 1.05 and 1.00 0.92 0.97 0.95; 2022d20 0.99 1.00 0.98 0.97 and 0.85 0.83 0.95 0.91; loop 0.93
       0.83 1.00 1.00 and 1.00 throughout. No row is slower under every set; built 2022d20 is
       faster under all of them. Built 2015d10 is the one to watch: 1.10 and 0.94 in the two default passes,
       then 1.04 1.04 1.00 0.98, with two of its 121 functions changed (`main` and a fn, 50 instructions fewer
       run) and the rest emitted in another order. Whether `LN_CFLAGS` changed the built programs was checked
       only by their binaries differing. The emitted C of the 22 programs is 0.19% smaller in all (2022d20 -2.2%,
       2015d18 -0.6%, the rest within 0.01% but in another order, since digests of functions with copies
       changed); building them all took 413 s of CPU against 420.
     - **Compiling.** Best of 9, ms, base | new: `tests/core.lun` 135.1 | 135.9, `tests/inline.lun` 48.0 | 47.2,
       a `let` of fns nested sixty deep 4.4 | 4.3, twelve deep 3.5 | 3.3, `-e 1` 3.2 | 3.2. Peak memory of
       `tests/core.lun` 36.9 -> 37.3 MB (the templates of program functions are kept for the VM's life).
     - **Checks.** `make test` green. `tests/inline.lun` has the new cases (a program function with a fn literal
       inside, a fn that `let` binds given under another name and three copies deep, redefinitions of the copied
       functions taking effect at the next call), run plain, under ASan and with `LN_NOINLINE=1` and `=2`;
       `tests/traces.sh` caught the tail flag of a copy whose whole body is another copy (`gen` now follows the
       chain).
     - **Left.** The order function and guard merging of `spec/ir.md` stage 6; `Fc.est`; form nodes as the unit
       of the two budgets (`fsize` on the source form, where the design wanted core nodes); 2019d18.
   - **Ruling after stage 4: 5 and 6 wait.** They would leave one copying mechanism in place of two and end the room
     effects, but not a shorter file (an end near 3631 lines is the estimate), and built 2022d20 and 2023d17 read
     about 5% slower than at the start of item 3 (one pass, on a loaded machine). First the collection-speed
     work (Revision 28) merges; then those two are measured on a quiet machine and, if slower, explained; then 5.
   - **Stage 4, fusion as node rewrites.** Done; `reduce` goes through the pass like the other built-ins and
     nothing copies a built-in during analysis any more.
     - **What was built.** `reduce` has a template. At a call of it the pass first tries `fuse`: it peels
       `map`, `filter` and `remove` calls off the last argument (up to 8, looking once through an argument a
       copied function reads once), and a final `(range n)`, while the folding function and each stage's
       function can at most raise (`quietf`, `quiet`: on nodes, through fn literals, their captures and fns
       that `let` binds, with the list of built-ins taken as quiet kept). The stages become one fn node the pass
       builds, `(fn [acc x] ...)` with the fold and the stage functions as its captures (`NF_SYN`); `reduce`'s
       template is copied with it, and its body with the captures put at their calls, as for any literal. A
       `range` source takes a loop over the numbers: a template with no global, analysed from text in C at its
       first use (`rngtm`), not the prelude function the design named, which would intern a name at boot and
       move every digest. A collection that is itself a call goes where `reduce` reads it, with no local.
       The design's one rewrite per stage (`(reduce f i (map g c))` to `(reduce F i c)`, applied again) is
       done in one step, since the result is the same node; there is no `eff` table, `quiet` answers the one
       question fusion asks. None of `reduce map filter remove range` can be redefined, so fusion has no guard.
       Behind a guard (the plain call a redefinition falls back to) nothing is copied, except `reduce` with a
       fn literal, which is still a loop there: see the built 2015d18 row below.
     - **What was deleted.** `inreduce`, `inlinecall`, `copycall`, `form()` and the text templates, `pureform`,
       `purefn`, `hides`, `gcall`, `intact`, `gsym`, `updby`, and the list of globals a copy took with its
       wrapper (`gacc`, `gbase`, `gact`, `gbad`, `copied`, `used`, `gwrap`): `anupdate`, the one caller left,
       makes its own guard. `lunula.c` is 3711 -> 3699 lines (59 added, 71 removed), 516,179 -> 514,967 bytes;
       against the start of item 3, +68 lines (3631) and +10,238 bytes (504,729).
     - **Which pipelines fuse.** Over 274 programs (the suites, `bench/`, `aoc/`, `examples/`, the 255 of
       `experiments/aoc`), by line, stages and source: 75 before, 79 after, none lost. New: 2022d16 line 36
       and 2025d09 line 49 (a `range` source; why analysis had not fused them was not looked into), and in the suite a
       stage function reached through a second `let` name (`(let [g (fn ..) h g] (reduce f 0 (map h xs)))`).
     - **Instruction counts**, stage 3's commit against this one, outputs equal by md5. `bench/compare`: fib,
       loop, map, sieve, trees equal to the instruction. The 16 AoC programs: fifteen equal, 2017d22 -1 (of
       382,909,081). Over the 303 programs: 26,907,287,607 -> 26,847,849,615 (-0.22%); 282 within 0.01%, 18
       fewer, 3 more. 2016d21 +8.7% (7451 of 85 thousand): 7330 of them while compiling (with `main`
       replaced the counts are 23,348 and 30,678): `scramble` and `unscramble`, given to `reduce` by name, are
       now copied into `main` like a function given to `map`, and their `match` forms are expanded again for
       the copy. 2022d15 +2.0% (1644 of 82 thousand, at run time: 593 more calls) and 2020d20 +0.12% (8652
       more calls): in both a fn that had been copied in a large `main` is now called; read from the opcode
       counts, and not confirmed by an experiment, the cause is room: the `for` loops of `main` are
       `reduce` calls that analysis used to refuse past 100 locals and the pass now copies up to 250, and
       their literals count in `Fc.est`, so a later copy (`some`'s literal; a fn bound by `let`) finds none.
     - **Wall time**, builds alternating. The machine was shared with another agent's builds while these
       ran, and a program whose bytecode and C are equal in both builds moved by up to 10% between passes
       (interpreted 2018d18: +0.9, -1.0, +9.8%), so the tables say less than the counts. Interpreted, best
       of 7, ms, before/after: fib 243/242, loop 223/221, trees 180/179, map 163/163, sieve 365/364, 2015d10
       859/859, 2015d18 1337/1298, 2015d20 1084/1103, 2016d12 1157/1100, 2016d16 1220/1224, 2017d05 692/688,
       2017d15 1844/1867, 2017d22 1401/1369, 2018d14 1892/1882, 2018d18 1705/1873, 2019d16 762/759, 2020d15
       1162/1181, 2020d23 721/768, 2022d20 1265/1255, 2023d17 593/586, 2024d06 1144/1185. Built: fib 43/43,
       loop 102/102, trees 113/113, map 136/136, sieve 171/170, 2015d10 714/715, 2015d18 279/274, 2015d20
       349/372, 2016d12 411/408, 2016d16 718/716, 2017d05 89/90, 2017d15 529/529, 2017d22 981/976, 2018d14
       675/672, 2018d18 559/552, 2019d16 173/172, 2020d15 718/719, 2020d23 349/354, 2022d20 761/780, 2023d17
       408/428, 2024d06 482/480. The rows that stood out, again, best of 9, with the load average at 6 to 10 (2020d23 has equal bytecode, and its C differs in 8 lines):
       | | interpreted before | after | | built before | after | |
       |---|---|---|---|---|---|---|
       | 2015d20 | 1350 | 1190 | -11.9% | 385 | 386 | +0.3% |
       | 2018d18 | 1658 | 1671 | +0.8% | 451 | 468 | +3.7% |
       | 2020d23 | 770 | 822 | +6.8% | 343 | 360 | +5.2% |
       | 2023d17 | 609 | 608 | -0.2% | 514 | 482 | -6.2% |
       | 2024d06 | 1257 | 1287 | +2.4% | 514 | 515 | +0.1% |
       Built programs were also timed under four sets of compiler flags (default, `-falign-loops=32`,
       `-falign-loops=64 -mbranches-within-32B-boundaries`, `-O3`; best of 11), to tell layout from
       code. 2018d18, whose C is equal but for the numbers of symbols: +2.7, +2.9, -1.3, +1.6%. 2022d20
       (the open row of stage 3; its C differs in `main` only): +2.9, -1.7, -1.3, +2.7%. So these two
       follow the layout. **Built 2023d17 is an open row**: +3.4, +0.3, +0.3, +3.1% there, and +2.6, +1.4,
       +1.9, +2.4% in an earlier pass of the same four: never faster, inside the band the program with equal
       C moves in, and not shown to be layout. Its C differs in `main` and in the order in which one closure
       takes its five captures (the same moves and one `clos`, and the closure reads them at other
       indices); its instruction count is equal. Against the commit item 3 started from, one pass, best of 9, built: 2022d20
       713/753 (+5.6%), 2023d17 401/419 (+4.5%), 2015d18 285/281: the two stages' few percent add up on
       these two, at equal instruction counts. **Built 2015d18 was slower, and is not now**: with a plain call of `reduce` behind the guard of
       `(sum (for ...))` in `step` it was +4.5, +6.4, +4.8, +3.8%, at an equal instruction count; with the
       loop kept there, as analysis-time copies had left it, -3.7, +2.1, +3.4, -1.3%. Why the code behind a
       guard that is never taken costs 4% in C was not found (the function's C has the same checks; the
       registers of the hot loop differ); the loop is kept there for `reduce` with a fn literal.
     - **Compile time**, alternating, best of 30, ms: `tests/core.lun` 141.1/139.8, `-e 1` 1.6/1.8 (1.9/1.9 and
       1.8/1.7 in two earlier passes), `LN_EAGER=1 -e 1` 9.5/9.1, `tests/inline.lun` 46.0/45.8. `tests/web.sh`
       passes.
     - **Digests.** `LN_NOINLINE=2`: unchanged but for `tests/inline.lun`, which has ten tests more (43 lines).
       The prelude loaded eagerly: unchanged in every mode (754 lines plain). Plain: 105 of 318 programs have
       a function that differs, 542 lines of 65,417 gone and 551 new; `LN_NOINLINE=1`: 95 programs, 442 and
       370; built: 93 of 305, 484 and 777 (290 of the new are two programs whose built dump of the stage 3
       build timed out). By what the function is, plain: 337 anonymous fns, 45 `main`s, 96 macros (`and`,
       `or`, `%try`, `%for`, `match`, `if-let`), 46 named functions of programs (36 names in 30 programs).
       The kinds: (a) the macros, as in stage 3: expansions that hold gensym'd names, whose counter runs
       differently (taken from stage 3's reading; not read again). In built C only, numbers of symbols:
       `inreduce` interned the names of its text templates (`%F`, `%y0`, ...) at the first `reduce` it
       copied, and no longer does; the C of 2018d18 and 2016d16 is equal but for these, and their plain
       digests are equal. (b) fn literals given to
       `reduce`: analysed once as a closure and compiled only if a use needs the value, as stage 3 did
       for the other built-ins; the order of a closure's captures can differ (2023d17). (c) the call behind
       a guard holds `reduce` copied by the pass, not what analysis had put there (stages are not fused
       in it). (d) functions where a copy is now made or not: the room effects above, a program
       function given to `reduce` by name, the four pipelines that newly fuse. Read: `nbr-sum` of `aoc/2015d18` in bytecode and the two functions of 2023d17 in C; for 2016d21,
       2020d20, 2022d15, 2022d20 and 2017d22 only which functions differ and how long they are; the rest is
       by kind of name, not by reading.
     - **Behaviour.** No difference from stage 3's build was found: values, errors and traces agree in the
       suites and the fuzzers, and the 303 programs print the same. Unchanged, and still different from `LN_NOINLINE=2`: in a
       fused pipeline the fold sees item 1 before the stage sees item 2, so when both raise, the error
       reported is the fold's, where the plain calls report the stage's (`(reduce (fn [a x] (+ a (quot 1 (-
       x 1)))) 0 (filter (fn [x] (pos? (nth [1 1] x))) [1 2 3]))` is `:divide` fused and `:range` in mode 2).
       The count of `(range n)` is read once, also when it is a global's name.
     - **Checks.** `make test` green. `tests/inline.lun` has the fusion cases: three kinds of stage, a
       `range` source, a stage with an effect and a fold with one (not fused: the order of the printing is
       the plain calls'), the wrong count for the fold, an error in a stage, keywords and built-ins as stage
       functions; and a function with `reduce` and `for` under `sum`, run before and after `sum` is redefined.
     - **Where this leaves the size, and stages 5 and 6.** Stages 3 and 4 moved two of the four copying
       paths to the pass and the file is 68 lines longer than before them. What is left to delete, counted
       in the file as it is: stage 5 (`anlet`'s bookkeeping, `lfapply`, `lfcall`, `lfval`, `cx`, `copyable`,
       `fsize`, `uses`, `Lf`) about 15 lines; stage 6 (`gcopy`, `gcopyable`, `beta_`, `bindform`, `formof`,
       `local`, `pgcopy`, `ctxnew`, `gstk`, the `Sc` fields, `Fc.est`, `Glob.gnl`) about 35. Each needs new
       code in the pass (a template that holds fn literals, which `tmsave` refuses today; the budgets `Lf` and
       `gcopy` enforce; trace entries for nested copies), and stages 3 and 4 show what that costs: about
       as much as is deleted. So the file should end near 3631, within some 30 lines either way; clearly
       below it is not expected. The room rules: `Fc.est` and `Glob.gnl` exist only because analysis-time
       copies and the pass take a function's locals at different times; they have users until `gcopy` and
       `Lf` move, and go with stage 6, not before. The test in `tcall` that a literal's body fits at every
       call is the budget itself (250 locals) and stays. What 5 and 6 would buy is one mechanism in place
       of two and the end of the room effects seen in 2020d20 and 2022d15, not fewer lines.

4. **Sequences stay values** (Revision 20): a sequence read as it goes compares, hashes and prints as a collection. No
   separate stream type; transducer-style fusion may come later as an optimization users cannot see.
5. **Implicit `*names*` and handlers stay two mechanisms.** The first is lexical (what a function needs travels with
   its calls), the second dynamic (delimited, captures continuations); merging them by evidence passing would be a
   new effect runtime, not a removal.
6. Natives keep owning their arguments: writers update in place because of it, and the read-only natives that are
   hot already skip the call in the VM. The deferred PEG action's marker is named (`LATER_N`). The test
   runner's hook stays in the reader (`judging`, in `rdseq`): it is how `lunula test` knows where each `(test ...)`
   form and its expected value lie in the text, nested ones included, so `--accept` can write values in place;
   taking it out would mean the reader recording a span for every list, or a second reader. It is six lines, and off
   unless `lunula test` runs.
7. **Sequences against separate streams, measured** (the user asked to look again at item 4, after a third review
   proposed finite collections, transducers and explicit streams). `bench/seqs.lun`, 300K items out of
   `take`/`map`/`filter` over a source that never ends, ms: a loop by hand 7; eager and fused 14; eager, not fused 17;
   step functions composed and pushed (what transducers are before any fusion) 30; cells with a plain thunk and no
   memo (the least a pull can cost) 97; sequences as built 390. A memoized thunk is ~150 ns against ~20 for a
   closure, so most of the 390 is the general `memoize` under `%lazy`, not the design. `rest` on a vector pays ~10 ns
   for `%seq?`. Outside tests and docs, no program here (`aoc/`, `lib/std`, `tools/`, `bench/`) uses `(range)`,
   `iterate`, `cycle`, `generate` or `lazy-cons`. Ruling: item 4 stands. A split would delete the `%l` functions
   (about 25), the `%seq?` branch in about 15 prelude functions and the `inf` rule, and add a second arity to each of
   those functions, `comp`/`into` forms, an early-exit protocol and a second vocabulary to teach, to win 3x on
   pipelines that are rare and that nothing fuses. Natives would still read a generator (`sort`, `count`), so
   `gen_safe` and `:pause` stay either way. Two speedups that change nothing a program can see are open, neither
   urgent: a cell of its own under `%lazy` in place of `memoize` (it must keep the quiet check), and fusing
   `take`-ended chains (Revision 20.12), which `spec/ir.md` stage 4 does not cover: it rewrites `reduce` only.
8. **The third review as a whole** (a sketch of a "v2": Perceus with a thread-shared bit, row types, second-class
   capabilities, transducers and streams, hashed IR with hygienic macros). Its five parts are one decision: static
   types. Capabilities that cannot escape, fusion a program can rely on and unboxed code that never hands back all
   need them. Rulings:
   - **Stays dynamic.** Types collide with what is promised here. Integers have no size limit (Revision 21), so
     unboxed arithmetic still needs a way out on overflow, which is what `GONE` is. Redefinition is never an error
     (item 1), against callers compiled for one type. `run` gives `k` to its caller and a paused program freezes and
     thaws elsewhere: the escape that second-class capabilities forbid is the feature. One C file with a WebAssembly
     build, against Cranelift. The review's own `fetch-all` returns what it spawned out of the block that made the
     scope.
   - **Already so:** last-use moves, in place at `rc==1`, overlays for shared writes, no identity, no `set!`,
     content digests (a renamed local leaves one unchanged: it is of bytecode), freeze/thaw, the pieces over `run`
     as library code, `match` guards (`(n :when test)`).
   - **Taken: hygiene** (done in Revision 29). `(defmacro m [x] (list 'let ['t 1] (list '+ x 't)))` then `(let [t 10] (m t))`
     gives 2, not 11, and the copies of prelude functions are safe only because the prelude names its parameters
     `%x`. The cheapest real fix in the review.
   - **Taken as a tool, not a type system:** a `lunula check` that warns of undefined names, wrong arities and
     `match` forms that miss a tag, which the compiler never depends on. Built in Revision 30, without `match`.
   - **Later, as an experiment:** a shared bit on objects handed to another thread, so graphs are shared without
     copying, against one heap per VM with values moved or copied (section 1). It puts a test on every count, and E4
     has counting at 4-13% already. After `LnVM` (item 2), when threads are being built.
   - **Not taken.** A `:using [log fail]` clause in place of inferring `*names*`: it would delete `imp_def`'s fixed
     point, but the names are implicit so that they need not be written (Revision 13), and a compiler would have to
     check a declared set against the callees anyway. Dependencies pinned by hash: needs a function's digest to
     take in what it calls, and globals enter by name (Revision 6) so that redefining is cheap. Streams apart from
     collections: item 7.
   - What is said here of Lean's shared bit, Effekt, Roc and Scala's capture checking is from memory, not checked
     (as in Caveats).

## Revision 26 (2026-12-05, branch kernel): more speed

- **A PEG capture that tags** (asked for by the user): `(tagged sym patt)` captures `(tagged 'sym x)`, so a grammar's
  results go straight into `match` on `#sym` patterns. x is patt's one capture, the text matched when patt captures
  nothing (so `(tagged num :d+)` works without `<-`), or a vector of the captures when there are several (as `group`).
  Shorter than `(/ patt ~(fn [m] (tagged 'sym m)))`, and the tag is checked to be a symbol when the grammar runs. Named
  after the function, with its argument order; Janet has no such operator. An optional last part is a backref tag, as
  for the other captures.

- **`import` checks its options** (the user found `(import "std/comb" as :comb)` accepted: the options went into a
  map, `as` was an unknown key, and the library loaded with no prefix). Now the options must come in pairs, each `:as`
  (a symbol) or `:sha256` (a string), once; anything else is a :syntax error that names the fault and shows
  `(import "path" :as name)`. A bare `as` or `sha256` is told to be a keyword.

- **A library's `{:keys [x]}` when the library also defines `x`** (found by a review the user passed on): `import`
  renames the library's own names through its source (`renm`), so the pattern became `{:keys [lib/x]}` and read the
  key `:lib/x`. `renm` now writes such an entry key first, `{:x lib/x}` (and `{"x" lib/x}` for `:strs`), so the key
  stays and the local is renamed with its uses and its `:or` default. Test: `tests/lib/keys.lun`.

- **fixes.** Four things Revision 25 found and left, each with a test that fails on the code before.
  - **A built program holds its names and globals at the numbers they had in the build.** The C names a global by its
    slot (`GLOB(448)`) and a symbol or keyword by its number, both given in order of first use, and the program runs
    its source again to make the same ones in the same order. Anything numbered at run time before a name the build
    knew shifted every later one: a global `eval` defines took the slot of the next one the program made (a `def`
    inside a top-level `let`, one a macro writes; top-level `def`s escaped because they are declared before the file
    runs), so `(eval '(def a 5)) (let [k 1] (def x (+ k 1)) (def y (+ x 14))) [x y]` printed `[5 2]`; and with
    `LN_EAGER=1` the whole prelude took names first and the program refused to start. Now the C carries the globals'
    names in slot order beside the names (`ln_globs`, `ln_names`), and `boot()` in a built program interns and
    `gslot`s them all, in order, before it does anything else: the prelude, eager or lazy, and whatever the program
    makes as it runs come after. So a program built with `LN_EAGER=1` runs without it and the other way round, with
    the same output. (Eager at run time compiles the prelude before the program's C is loaded, so those functions run
    interpreted: a flag for finding prelude errors, not for speed.) The test in `tests/core.lun` that had been placed
    before the `eval`s to pass built is after them again; `tests/native.lun` reads such globals from a compiled
    `defn`; `tests/repl.sh` builds one program both ways and compares three runs with the interpreter's output.
  - **A method called from a native runs on the frame at `cur.fs`, not one past the compiled code's.** `gen_safe`
    took the higher of the VM's frame and `rt_topf + 1`. But compiled code calls `at()` before every native call that
    can reach a method (`esee`: all 3675 such calls in `tests/generic.lun` built), so `cur.fs` is already its frame;
    `rt_topf` was the same frame, plus one, or a frame kept from some earlier, deeper call. Either way `call()` put
    its frame above one or more frames nothing had written, and the trace walk read them as live: null by luck under
    UBSan (`tests/generic.lun` built), otherwise whatever an earlier call left, a `K` that may be freed. Now the
    frame is `cur.fs`. `rt_topf` is still stored by compiled code (`*R.topf=fs`, two copies of `Rt` in `lunula_rt.h`)
    and no longer read: left for whoever next changes those emitter lines. `tests/generic.lun` is in the list that
    `tests/run.sh` runs built under ASan and UBSan.
  - **A built program shows an error at its top level as the interpreter does**: kind, source line, trace, hint. It
    printed the message alone (`main` already went through `errshow`). Traces of programs tried by hand (nested functions, a
    function given to `map`, `reduce`, `sort-by`, `group-by`, a method raising under `+`, a vector called out of
    range, a deep recursion before a method) are the same interpreted, built, and built with `LN_EAGER=1`.
  - **`tests/fast.py` counts the program's own fast functions.** It counted every `fz` function in the C, and since
    Revision 25 item 3 that includes the prelude's (`inc`): "6 of 5 functions fast", and its guard against a program
    with no fast function could not fire. The C now names each function that has a fast tier (`// fast: f0`, one
    line each, functions that hash the same included: `(defn a [n] (+ n 1))` and `inc` share one body), and the test
    counts the names that are the program's, says how many of the prelude's came with them, and fails when none of
    the program's is fast.

- **Small vectors, their hashes, and three prelude functions (targets: 2015 day 10, 2017 day 22, 2023 day 17).**
  gprof and a build that counts instructions and native calls showed three different things. 2017d22 runs 393M
  instructions in 1.7 s, 4.3 ns each, so its time is under the instructions: five calls of `vhash_` per step (the key
  `[x y]` hashed three times, by `get`, by `assoc`'s check that a key can be hashed, and by the write; two keyword
  lookups that hashed the keyword's name byte by byte each time), `mfind`, and `=` on two key vectors going through
  the general comparison. 2015d10 ran 662M instructions of which about 420M were `partition-by`'s loop (25 an item:
  a call of `identity`, `empty?`, `=`, `conj`), the rest `mapcat` (a call of `into` per item, which asks `entries`
  first). 2023d17 by hand: `(update b k (fnil conj []) x)` written as `assoc`/`conj`/`get` is slower (it copies the
  bucket), but `(sum (map f (range 1 (inc k))))` as a loop took 665 -> 485 ms, and most of that was `range` itself:
  a variadic function, some 40 instructions and a `conj` per item for a vector of three ints.
  - **A name keeps the hash of its bytes** (`Nm.h`, filled by `intern`): the hash of a keyword or symbol is one
    `mix`. **A flat vector under 64 items is hashed at the top of `vhash_`** and two strings or two flat vectors are
    compared at the top of `veq_`, before the checks the rarer kinds need; `veq` answers at once when either side is
    an int, a keyword, nil or a boolean. `kchk` skips a vector of up to 8 immediates (its hash cannot raise). Every
    hash value is what it was: maps and sets print in the same order (checked by md5 on a spread of keys).
  - **A vector is freed where its count reaches zero** (`freeobj`): its items are dropped in place and only those
    that reach zero themselves wait in `dead`, so a vector of immediates, or of items something else holds, never
    goes through the queue or `osize`. Still iterative: an item that reaches zero is queued, never freed by a nested call.
  - **`partition-by` splits in a native when no key's `=` can run code** (`%runs items keys`, `%plain?`). A key is
    plain when it is an immediate, a string, a float, a big integer, or a flat vector of up to 8 of those; a
    sequence made as it is read is not, since comparing reads it (and reading may print, raise, or call
    `partition-by` again). Bytecode calls `f` once an item, in order, and collects the keys while they are plain;
    then the native splits where two keys next to each other differ, by `veq` as `=` does. At the first key that is
    not plain it hands the keys so far to the loop `partition-by` was (`%pby`), which uses them and calls `f` only
    for the items after: `f` is never called twice, and its calls and the reads stay in the order they had. When `f`
    is `identity` itself (`%same?`, the same object) no key is computed: the items are the keys. `%runs` checks the
    keys again before it allocates anything and gives nil if one is not plain.
    `%mapcat1` hands a vector result straight to `%into`
    (which now takes an overlay too). **`range` of small ints with a step that is not 0 is one native** (`%range`);
    anything else (floats, big ints, a wrong type, step 0) gets nil from it and takes the loop, so values and errors
    are the loop's.

  Measured (ms, best of 5, the build before and after run alternately on a machine other work was loading, so the
  columns compare and the absolute numbers are high; every output the same by md5), interpreted and built:

  | | interpreted | built |
  |---|---|---|
  | 2015d10 | 1575 -> 912 | 1083 -> 742 |
  | 2017d22 | 2078 -> 1657 | 1376 -> 1177 |
  | 2023d17 | 780 -> 639 | 583 -> 466 |
  | 2022d20 | 1372 -> 1255 | 879 -> 781 |
  | 2018d18 | 1872 -> 1777 | 538 -> 497 |
  | 2020d15 | 1351 -> 1377 | 934 -> 865 |
  | 2019d16 | 1026 -> 965 | 191 -> 190 |
  | 2024d06 | 1298 -> 1248 | 477 -> 478 |

  The other eight (2015d18, 2015d20, 2016d12, 2016d16, 2017d05, 2017d15, 2018d14, 2020d23) are within 4% either way
  in both columns over repeated runs. Instructions: 2015d10 662M -> 263M, 2023d17 264M -> 203M.
  `partition-by` alone over a million ints, five times each with `odd?` and with a fn literal: 557 -> 397 ms; with
  `identity`, ten times: 487 -> 129. `bench/compare`:
  fib 259/258, loop 299/297, trees 212/194, map 180/184 interpreted, and built the same within noise; sieve 366 ->
  383 interpreted, which is where the code landed (the same source with one unused function added runs it in 372,
  360 ms of CPU against 360 before). Start-up 2.2 ms both.
  Not done, with what was measured: 2017d22 still spends its time in the map (a 90,000-entry map of `[x y]` keys
  is 6 MB of slots plus the keys, and a `get` of it costs 55-75 ns against 10 for a small one: cache misses on the
  slot and on the stored key, which a hash kept in the vector would not remove) and in 39 instructions a step;
  2015d10 is now 22 instructions and two small vectors per run in `%mapcat1` (44 ns a run; `partition-by` is 17),
  five of them the call of `first`, which inlining small global functions would remove; `(m :k)` and `(:k m)` still
  go through `CALL` (`QGET` and the `NATIVE` shortcuts for `get`/`assoc` take int keys only: a loop of four
  keyword lookups a step runs 64 ns a step, 10% better than before from the hash alone).
- **Integer operations as instructions; the program's small functions copied into their callers.** The target was
   2017 day 15 (4.05 s interpreted, 1.10 s built, OCaml 0.54 s): 140M calls of a one-line `gen`, through two fn
   literals given to a `judge` whose loop is a named fn. An instruction count showed two things: `mod` and `bit-and`
   each cost a NATIVE call with its argument moves, and the calls themselves (argument moves, frames, `CALL` of a
   closure) were most of the rest. Writing the program out by hand (the loop in `main`, `gen` in place) gave the
   bound: 2.05 s interpreted, 0.53 s built.
   - **`mod`, `quot`, `rem`, `bit-and`, `bit-or`, `bit-xor`, `bit-shift-left`, `bit-shift-right` are three-address
     instructions** like `ADD` (`MOD`..`SHR`, and `MODI`..`SHRI`, `MULI` with the right operand in the instruction when
     it is an int that fits 32 bits). On two small ints the VM, the C emitter and the fast tier compute in place (the
     tagged values directly for `mod`, `rem` and the bit operations); anything else (a bigint, a float, a zero divisor,
     a shift past 60, a value with a method) goes to the native of that name (`ari_slow`), so results and errors are
     the native's. The natives' fast paths in `O(NATIVE)` are gone. `ARI3`/`ARI3I` name the two groups for the code
     walkers.
   - **A call of a small function of the program gets the function's body, behind a check** (`gcopy`). The check is
     one instruction, `JNG`: is the global still the function whose body follows? If not it jumps to the call, which
     is compiled as the other branch. So defining the name again (to a function of another shape, to a vector, to a
     memoized version of itself, from an `eval` while the caller runs) changes what runs at the next call, as before;
     `tests/inline.lun` pins these against the behaviour with no copies (`LN_NOINLINE=1`). This is not `-O`'s
     copying, which is unchecked and makes redefinition an error; `-O` keeps that for calls given fn literals and
     gets the checked kind for the rest.
     What is copied: a `defn` at top level of at most 80 nodes and 8 plain parameters, with no rest, that does not
     mention itself or `recur`, takes no *names*, and expanded none of the program's own macros when it was compiled
     (expanding one again could repeat what the macro does). Where: only in code that runs more than once (inside a
     fn or a loop), at most three deep, 400 nodes a function. Arguments are bound with `let` in the order written;
     an argument that is a fn literal used once or twice in the body is bound as a form and runs in place, and
     inside a copy `((fn name [..] ..) args)` becomes a loop as it does at top level. That pair is what turns
     `judge` with its two literals into one loop in `main`.
     The body is analysed again where the call is, so it must come out as it did: nothing is copied whose analysis
     could differ (a name in it became a macro since, `newmac`; a built-in was redefined since, `stdchg`), and a body whose
     analysis raises is left a call (a `setjmp` around the attempt; the arguments are analysed before it, once). The global must hold exactly the function the
     saved form compiled to (`Glob.gsrc`/`srcp`, set together when the `def`'s code is generated).
     A fn's name used other than as a tail call, inside a copied body, used to be looked up past the copy's scope
     barrier as a global; `lookup` now checks the loop names that belong to the same side of the barrier.
   - **Traces say what the program says.** An instruction's line carries, above bit 20, the number of the copy it
     belongs to; each function keeps a table of its copies (`Proto.inl`: the function copied, the line of the call,
     whether the call was in tail position), and `trace_add` writes the frames the calls would have left, a tail
     call replacing its caller as the VM's own do. `tests/traces.sh` compares thirteen error traces (three of them also
     built) with the text `LN_NOINLINE=1` gives.
   - What can be told apart: `(= f g)` and the digest of two functions with the same text now also depend on the
     functions they copied (a function compiled before its callee was defined differs from one compiled after).
     A function frozen with a copy inside carries the callee; thawed elsewhere its check fails and it calls.
   - In the fast tier a `JNG` is checked once, on entry (`efastok`), and the call behind it is dead code there.
   - **Divisions divide the values, not the tagged words.** `mod`, `rem` and the bit operations give the same bits on
     the tagged words, and the first version computed them there. For the bit operations that is right. A division
     takes longer the longer its operands (Zen 3+ here), and the three tag bits cost 2017d15's part two a quarter
     of its time built (hand-written, 347 ms before, 443 with tagged words, 339 with values). The VM and the fast
     tier divide the values; the usual tier divides tagged words only by a constant, where the C compiler multiplies
     and it measured faster (158 against 176 ms for part one).
   - Measured (ms, best of 3, before and after run alternately on a quiet machine; before is a9777c2):

     | | interpreted before | after | built before | after |
     |---|---|---|---|---|
     | 2015d10 | 1488 | 1499 | 1028 | 1020 |
     | 2015d18 | 1278 | 1370 | 295 | 297 |
     | 2015d20 | 1108 | 1100 | 498 | 359 |
     | 2016d12 | 1065 | 1055 | 415 | 412 |
     | 2016d16 | 1197 | 1195 | 722 | 717 |
     | 2017d05 | 928 | 680 | 303 | 86 |
     | 2017d15 | 3829 | 1946 | 1044 | 533 |
     | 2017d22 | 1643 | 1662 | 1160 | 1139 |
     | 2018d14 | 2053 | 1791 | 722 | 657 |
     | 2018d18 | 1651 | 1688 | 482 | 477 |
     | 2019d16 | 871 | 715 | 180 | 168 |
     | 2020d15 | 1155 | 1164 | 726 | 726 |
     | 2020d23 | 599 | 604 | 241 | 256 |
     | 2022d20 | 1286 | 1282 | 832 | 767 |
     | 2023d17 | 679 | 700 | 492 | 493 |
     | 2024d06 | 1194 | 1182 | 449 | 462 |
     | fib | 237 | 244 | 44 | 44 |
     | loop | 272 | 226 | 111 | 104 |
     | trees | 188 | 192 | 126 | 125 |
     | map | 174 | 161 | 135 | 136 |
     | sieve | 370 | 372 | 177 | 181 |

     Three rows are slower and stay so over seven runs: 2015d18 interpreted (1312 to 1348), 2020d23 built (238 to
     255), 2024d06 built (445 to 457). `LN_NOINLINE=1` gives the same times for them, and they run almost none of
     the new instructions, so it is where the code landed (the VM has 18 more handlers), not what it does.
     2017d15 built is at OCaml's 0.54 s, and the same program written out by hand is 0.49 s. By part, built: the
     first (40M steps of the loop) 158 ms, 4 ns a step; the second 339 ms for 60M steps of `gen-multiple`, 5.6 ns
     each with two divisions, which is what is left.
     Compile time did not move (tests/core.lun 0.2 s, `lunula test tests/std` 0.24 s); a twelve-deep nest of calls
     given fn literals compiles in 8 ms, and each argument is analysed once whatever becomes of the copy.
   - Not done: a function that mentions itself is never copied (2017d15's `gen-multiple`), and a function that
     uses one of the program's macros is not either.

## Revision 25 (2026-12-05, branch kernel): speed

1. **Five slow interpreter rows, profiled; four general changes.** gprof says only "the VM" for most of them (`exec`
   is 84-99%), so the breakdown came from a build that counts instructions and native calls. What it showed:
   2016d16 spent 2.7 of its 3.0 s adding to a vector something else holds (37.7M `conj`, each through the overlay's
   tree: `ndput`, `writable` twice); 2022d20 ran `into`'s loop in bytecode for 275M items and `(v i)` as a call 127M
   times; 2018d14 is 1.39G instructions spread evenly (COPY 22%, DROP 16%, CALL 8%); 2017d15 is 2.5G instructions of
   which 53% move values into argument slots (MOV, COPY, LOADV, LOADK) for 140M calls of a three-instruction `gen`;
   2015d10 is 0.66G instructions around 22M small vectors. The interpreter runs 1.1 ns an instruction in a loop without
   calls and 1.5-1.7 ns with them, so what pays is running fewer instructions.
   - **An overlay keeps what is added at its end in a flat vector** (`Ov.tail`, items `t0` and up; `vadd`, `vslot`,
     `vat`, `ovapply`). The tail starts when the count is a multiple of 32 and the tree has no page there (`pmax`); it
     is written in place only while one overlay holds it and no page lies at or past `t0` (`OVOPEN`), and otherwise
     the tree takes the write as before and is read first. Credit is counted as for a write through the tree (two per
     `conj`), against the same limit (n/16 for a vector after item 3), so a flat copy is made when it would be anyway.
     Merged with item 3, the tail and the earlier flat copy together took 2016d16 from 1817 to 1241 ms interpreted. An overlay that is
     copied shares the tail; neither writes it in place while both live.
   - **`into` a vector is one native** (`%into`: one growth, the items copied, or moved when the source has no
     other holder). Other targets (maps, sets, nil) keep the loop of `conj`.
   - **`(f i)` with `f` a local gets a `QGET` in front of its argument moves**, as `(get m i)` has: when `f` is a flat
     vector or map and `i` an int it reads the item and jumps past the moves and the `CALL` (no copy of `f`, no count
     changed); anything else runs the call. `qset()` builds and checks it, so thawed code is checked the same way;
     the C emitter skips a `QGET` as before. A global vector or map called (`CALLG`) is answered in place too.
   - **`bit-and`, `bit-or`, `bit-xor` of two small ints** are answered in `O(NATIVE)`, and `(= 0 x)` compiles to
     the compare-with-constant jump as `(= x 0)` did.

   Interpreter, ms, best of 5, the build before and after run alternately, same output by md5:

   | | before | after |
   |---|---|---|
   | 2022d20 | 3600 | 1316 |
   | 2016d16 | 2922 | 1775 |
   | 2018d14 | 2487 | 2148 |
   | 2020d23 | 839 | 665 |
   | 2019d16 | 970 | 858 |
   | 2015d20 | 1416 | 1257 |
   | 2020d15 | 1323 | 1194 |
   | 2017d22 | 2055 | 1910 |
   | 2024d06 | 1537 | 1440 |
   | 2016d12 | 3431 | 3234 |
   | 2017d15 | 4129 | 4050 |
   | 2015d10 | 1735 | 1718 |

   2015d18, 2017d05, 2018d18 and 2023d17 are within 2% either way; fib 249/251, loop 290/289, map 231/212, trees
   194/195, sieve 382/374 (best of 12 for the ones that looked different at 5), start-up 2.7 ms both.

   Measured and not done: 2017d15 with `bit-and` replaced by `mod` (a native that already had a fast path) ran 3%
   faster, and with `gen` written out by hand at its three call sites 20% faster (3.34 s), so even with every call
   inlined it stays at 6x OCaml: its cost is the count of instructions, and the next step for it is `mod`, `quot`,
   `rem` and the bit operations as three-address instructions like `ADD` (two argument moves and a native dispatch
   less per use; it needs the C emitter and the fast tier, which read `NATIVE` for them now) and inlining small global
   functions under the redefinition epoch. 2015d10 did not move: its time is `partition-by` and `mapcat` in bytecode
   and 22M vectors of one or two items. In 2018d14 a third of the instructions on the early exit of `ends-with?` are
   `DROP`s of registers that hold ints: one instruction that drops several would cut them. 2016d16 still copies the
   whole vector once per doubling (the credit runs out at the last `conj`), 0.3 s of what is left.

2. **`match` on tagged vectors, small local functions, constant operands (the interpreter; target 2016 day 12).**
   gprof says only that the time is in the VM's loop (92%), so the profile is a count of instructions run: 1756M for
   28.6M assembunny instructions, 61 each, at about 1.4 ns apiece whatever they are. Time is the number of
   instructions; each step removes some. Sized by hand first: the `val` closure written in place 3.2 -> 3.0 s, the
   `match` as a `cond` over `(get i 0)` 3.2 -> 2.0, both 1.65, and `(update r x inc)` as an `assoc` 1.45.
   - **`JNVEC`**: one instruction asks "a vector of n items (or n or more), whose first is this keyword?" and jumps
     when not. `vector?`, `%vis`, `%vat` and the new `%vtag`/`%vtag+` compile to it as an `if`'s test (`cjump`).
     `match` writes a vector pattern that starts with a keyword as one `%vtag`, and under its `case` on the first item
     tests only the length. Before, each sub-pattern was a native call, a `get`, an `=` and `and`'s plumbing.
   - **`(if (if a b false) x y)`**, which `and` expands to, jumps straight to `y` when `a` is false; the inner value
     is never made. (On its own 2.70 -> 2.65 s: it pays once the tests are single instructions.)
   - **A fn literal that `let` binds is copied into its calls** (`anlet`, `lfapply`, `lfval`): each call is the
     literal's body, as `((fn [params] body) args)` already was, and when every use is such a call no closure is made.
     The name is bound to the form and the `let` body is analysed once: a use that cannot be a copy (the name as a
     value, a call from another fn or inside `try`, a call with the wrong count, a body over 80 nodes or more than 240
     nodes' worth of copies) takes a local, and the `let` fills that local with the closure only if something took it
     or nothing used the name. So a macro in the body expands once however the lets nest (sixty deep compiles at
     once), and one inside the fn expands once however many calls copy it (the expansion is kept by form for that one compilation, `cx_find`).
     The copied body is still a fn's: `def`, `defn`, `defmacro` and `defmethod` in it are refused as in any fn
     (`Fc.copying`, read by `top()`). Only the prelude, which assigns, can make a copy wrong; that `let` is done again
     without copies. What can show: a copied fn leaves no frame, so an error inside it has no "in a fn" line in its
     trace (the message and the line are the same). The trace of one program differs between plain and `-O`: a
     let-bound fn handed to a function of your own, `(app k v)`, is a closure there and the error reads "in a fn,
     called from app, called from work"; `-O` copies `app` and then `k`, and it reads "in work". Given to `map`/`filter`/`reduce` the fn is fused as a literal is (which
     failing stage reports is open in the spec); of two compile errors the other may be reported; the collection it
     would have captured is not held when no closure is made (spec/holds.md row 19); and one copy whose body alone
     adds some 150 locals would reach "too many locals" where the closure compiled.
   - **`GETI`**: `(get v 3)` with the index in the instruction. **`JNEQI` takes a keyword**: `(= x :k)` as a test
     compares words in one instruction; frozen code names the keyword (`kwword`), checked from one process to another.
   - **`(update m k inc)`**, and `dec`: the item is taken out, added to and put back, with no call.
   Measured (best of 3 to 5, alternating with the build before, every output equal by md5, `-O` and `lunula build`
   too): 2016d12 3.58 -> 1.21 s in the interpreter (773M instructions, 27 each; 49x OCaml's 73 ms before, 17x now)
   and 2.99 -> 0.73 s built. Loops of 30M: a two-clause match 1.80 -> 0.49 s, four clauses under a `case` 2.72 ->
   0.85, a `let`-bound fn 0.86 -> 0.33, `(update v 1 inc)` 0.57 -> 0.42. Of the other fifteen AoC programs three run
   fewer instructions: 2015d18 7% (1.46 -> 1.38 s), 2017d22 7% (2.06 -> 1.96), 2023d17 4% (0.79 -> 0.73). The rest,
   and fib, loop, map, trees and sieve, run exactly the instructions they did, and time within 6% either way (2016d16
   0.94x, 2019d16 and 2022d20 0.96x, 2020d23 1.19x): where the code landed. One unused function added to the build
   before moved 2019d16 by 15%.
   Two things met on the way. `nth` given a default and something that is no collection drops the default once (the
   unwind after the error drops what is still in the arguments; ASan caught the second drop). `(hash v)` of a
   collection of 64 items or more keeps the value beside its hash, in 256 slots, so `%live` rises over the first
   calls and then stays: bounded and tested, not a leak, left as it is. Found, not fixed: in a program made by
   `lunula build`, a global that `eval` defines while it runs takes the place of one a `def` inside a top-level `let`
   defines later (`(eval '(def a 5)) (let [k 1] (def x (+ k 1)) (def y (+ x 14))) [x y]` prints `[5 2]`).
   Not done: `(prog pc)` and `(r x)` are three instructions each (two copies and a call that finds a vector); a nested
   pattern costs a jump and a nil (a failed outer test is carried as nil); a name a pattern binds and nothing uses is
   still fetched (`get` can raise).

3. **Compiled code (`lunula build`) stays in C.** Profiles (gprof) and a count of where the C hands over to the
   interpreter showed three things on the AoC programs: `(v i)` going through `R.callnat`, `enter_slow` and `nthv`; a
   call of a global collection or of any prelude function leaving the C for the rest of the iteration; and the prelude
   itself (map, reduce, mapcat, destructuring) running interpreted. What changed:
   - **Collections called with no call** (`ecoll`): `(v i)`, `(m k)`, `(:k m)` in `CALL`, `CALLG` (a global collection:
     borrowed) and `TCALL`, as the VM's `COLLCALL`; the index stays an unboxed int. A key that is a pointer, an
     overlay, a set miss and every error go the usual way, so messages are `enter_slow`'s.
   - **A copy made only to call it is not counted** (kind 'A', `alias`/`aok`): `COPY v; ...; CALL` reads `v`'s
     register, so a vector that is 'U' stays 'U' across `(v i)` and the next `assoc` is still in place. Alone it is
     worth 16% on 2020d15, 23% on 2020d23, 7-11% on 2018d14 and 2017d05, nothing where the vector is captured.
   - `GET` and `(get m k)` read a flat vector inline; `(< a b c)` and its kin on ints, `not`, and what destructuring
     and `match` ask (`%nth0`, `%vis`, `vector?`, `entries` of a flat vector) need no native call; `=` on two strings
     compares bytes in the C (`same`).
   - **The prelude a program uses is built with it** (`natboot`): its functions get `ENTER` and C like the program's.
     For this a function must be the same function either way, and it was not for loops (a named fn with a loop
     already hashed differently built and interpreted): `digest` now skips the loop test written again at the loop's
     end, and `ENTER` no longer blocks `recur`'s retargeting, so the code differs by `ENTER` and that test only. 74
     prelude and user functions hash the same both ways; frozen in one and thawed in the other they are `=`.
   - **Runtime, so the interpreter too.** A one-character ASCII string is made once (`schr`). A vector overlay goes
     flat after n/16 writes, not n: its 32-item pages hold a copy's worth after n/32 scattered writes, and a write
     through the tree costs about 60 copied items (2016d16 pushed all of n items through it). Maps keep n.
   - `fzat` inline: 2-6%, barely above noise.
   Measured (ms, best of 3, alternating with the build before, output the same by md5), built before -> after, and
   interpreted before -> after:

   | | built | interpreted |
   |---|---|---|
   | 2015d10 | 1688 -> 986 | 1652 -> 1630 |
   | 2015d18 | 957 -> 298 | 1444 -> 1446 |
   | 2015d20 | 885 -> 480 | 1294 -> 1251 |
   | 2016d12 | 2870 -> 1150 | 3315 -> 3273 |
   | 2016d16 | 2835 -> 814 | 2932 -> 1339 |
   | 2017d05 | 576 -> 312 | 1081 -> 980 |
   | 2017d15 | 1067 -> 1065 | 4098 -> 4141 |
   | 2017d22 | 1808 -> 1156 | 2085 -> 2005 |
   | 2018d14 | 1521 -> 738 | 2365 -> 2265 |
   | 2018d18 | 1135 -> 516 | 1765 -> 1774 |
   | 2019d16 | 605 -> 183 | 1074 -> 963 |
   | 2020d15 | 1104 -> 721 | 1469 -> 1449 |
   | 2020d23 | 640 -> 238 | 956 -> 974 |
   | 2022d20 | 2420 -> 1368 | 3636 -> 3539 |
   | 2023d17 | 654 -> 484 | 758 -> 760 |
   | 2024d06 | 1051 -> 454 | 1482 -> 1249 |

   The `(v i)` search loop: 619 -> 149 ms built (447 interpreted). `bench/compare` (fib, loop, trees, map, sieve) is
   unchanged all three ways. Tests: the corners in `tests/native.lun`, collection forms in `tests/native.py`, and core,
   data, batteries and seq now also run built under ASan. Left: 2017d15 (a closure called 80M times: the frame and the
   indirect call), 2022d20 (freeing and slicing vectors of ints item by item), 2016d12 (a closure made per step),
   vector keys hashed in 2017d22. Found, not fixed: `tests/generic.lun` built under UBSan trips the trace walk on a
   frame with no `ip` (it did before this work); a built program refuses to run with `LN_EAGER=1` (also before).

## Revision 24 (2026-12-04, branch kernel): the REPL's editor

Asked for colours, bracket matching and maybe parinfer, after clove's REPL (colours, the matched pair reversed, brackets
paired as typed, whole forms in one buffer).

1. **One buffer per form.** The editor holds the whole form and draws it again on every key, every line with its
   prompt; up and down move between its lines and reach the history at the first and last. A paste arrives as it is
   (bracketed paste), line breaks included.
2. **Colours**: comments dim, strings green, keywords cyan, numbers yellow, earmuffed names magenta, the forms that
   shape code (`defn`, `let`, `fn`, `if`, `match`...) bold blue, brackets dim. `NO_COLOR` or `TERM=dumb` turns them off.
3. **Matching.** The bracket before or under the cursor and its partner are drawn reversed; red when the kinds differ
   or it has none. Every closer that does not match is red wherever it is.
4. **Closers are inferred, not typed for you** (the half of parinfer that fits a prompt). Brackets are not paired as
   they are typed: pairing puts a closer after the cursor, where a `;` comment then swallows it, and makes every form
   look complete, so Enter cannot tell running from going on. Instead the closers a form still needs are drawn dimly
   after its text. Enter runs a complete form and otherwise opens a new line indented to the bracket it is in (two
   past a `(`, one past a `[` or `{`); Alt-Enter runs the form with the dim closers added; Ctrl-J always opens a line.
   Indentation does not close brackets (parinfer's indent mode): at a prompt the form is typed once, top to bottom,
   and a dedent that silently closes is a surprise there.
5. **`loop` and `recur` are back, as Clojure has them.** The user found them easier to read than a named `fn`
   applied at once. `(loop [a ea b eb] body)` is `(let [a ea b eb] (%loop [a a b b] body))`, so each init sees the
   names before it, and a pattern is bound from a fresh name; `recur` jumps to the innermost `loop`, or, outside one,
   to the top of its `fn` (one with fixed parameters: not `&` and not several arities). It must be in tail position
   (a :syntax error otherwise), and takes as many values as there are names. The compiler already had both (`%loop`,
   `%recur`: a named fn calling itself compiles to them), so they cost nothing over a self call. A function calling
   itself by name stays, for recursion that is not a loop and for mutual recursion. This undoes "one way to repeat"
   (Revision 2's phase 2).
6. **Calling a collection costs no call.** `(v i)`, `(m k)` and `(:k m)` (a vector, map or set, or a keyword on a
   map) are answered inside the VM's `CALL` and `TCALL` (`COLLCALL`), not through `enter_slow`. A loop that searches
   a vector by `(v i)` went 527 -> 347 ms; on the AoC programs (interpreter, same output by md5, best of 3,
   alternating with the build before): 2022d20 3.77 -> 3.26 s, 2019d16 1.07 -> 0.89, 2020d15 1.31 -> 1.21, 2016d12
   unchanged (3.2 s: its time is closures and `match`); fib, loop, map, trees and startup unchanged. That loop now runs
   faster in the interpreter than as native code (642 ms), which still goes through `R.call`. This is the first step of the speed
   work asked for on 2026-12-04, chosen because the idiom is in every hot loop read and helps the default way of
   running, not only `lunula build`. Compiled code still calls through `R.call` for it. Not done yet, and where the
   remaining gap to OCaml (7-40x on these programs) lies: per-call-site kinds in the C emitter (a register known to
   hold a vector, a map or a keyword), inlining small closures such as `val` in 2016d12, compiling `match` on tagged
   vectors to tag and length tests, and vectors of unboxed ints.
7. **Fixed after a review** (a second model read the changes and ran each case):
   - `recur` in a function that takes implicit `*names*` counted them (`recurimp` passes them on).
   - A `fn` literal with `recur` given to `map`, `filter`, `reduce` or a small function was inlined without its loop
     (`isfn` now refuses it).
   - `(def In 5)` then `,hist` crashed (`rin`).
   - A paste could carry ESC to the terminal.
   - Enter inside a string dropped the spaces before the cursor.
   - `,edit` of a name with `/` took it for a file, and of a built-in opened an empty `defn` (it now points to `doc`).
   - The editor's exit status was the raw wait status.
   - Wide characters were one column (`rl_width` now counts East Asian wide characters and most emoji as two,
     combining marks as none).
   - A raw string over several lines changed when recalled from history (it is kept as an escaped string).
   - SIGTERM left bracketed paste on.
   - A read interrupted by a signal ended the REPL.
   - Not done: a `recur` that a macro writes inside a `fn` with no `loop` is not seen (the `fn`'s loop is decided
     before expansion); inside a `loop` it works.

## Revision 23 (2026-12-04, branch kernel): subcommands; a REPL like IPython's

1. **Subcommands instead of flags** (the user: "rather than flags, having subcommands for lunula is more
   ergonomic"). `lunula` is the REPL and `lunula FILE` runs a file, as before; the tools are `lunula test`, `fmt`,
   `notebook`, `nrepl`, `build` (was `-c`), `hash` (was `--sha256`), `eval` (also `-e`), `repl`, `run` (for a file named
   like a subcommand), `help` (also `-h`, `--help`). `-O` and `-e` stay as the short forms people expect from other
   interpreters. The tools
   written in Lunula still read `%argv`, whose first item is now the subcommand.
2. **The REPL keeps history, and nothing changes.** Each prompt is a new top-level form, so the REPL can give it names
   for what came before without any value changing: `*1 *2 *3` and `*e` (Clojure's), and `In`/`Out` (IPython's),
   vectors indexed by the prompt's number. They are globals the REPL sets between prompts (`rset`, `rpush`), the
   way the host sets `%argv`; a function that names them reads them when it runs.
3. **A line editor in C** (`rl_read`): raw mode only while a line is read (TCSANOW, so pasted lines are kept), arrows,
   ctrl keys, alt-b/f, history between sessions in `$XDG_STATE_HOME/lunula/history`, tab completion of global names
   (and of the commands). A form continues over lines while a bracket or a string is open (`rl_open`). Without a
   terminal (stdin piped) there are no prompts and no editing.
4. **,commands** as in Racket, Guile and Chez (`,` is whitespace in Lunula, so a line starting with it meant nothing):
   `,edit [N|NAME]` (the input, the def of NAME as typed, else its form, else a new defn, in `$VISUAL`/`$EDITOR`; it
   runs when the editor exits 0), `,time`, `,hist`, `,rerun`, `,load`, `,save`, `,who`, `,help`, `,quit`. A
   definition prints nothing. Not done: ctrl-c stopping running code (it needs a check in the VM's loops).
5. **History is one line per input**, so an input of several lines is kept as a form that reads the same: comments
   dropped, line breaks made spaces, and inside a string written `\n`. A raw string (`#"..."`) has no escapes, so a
   line break in one becomes a space when recalled (written down, not worked around).
6. **`In` and `Out` belong to the REPL.** `(def Out 5)` is allowed (names are global definitions like any other), and
   the REPL rebuilds the vector at the next prompt, numbered as before, rather than refusing the definition.
7. **`lunula build` uses the C compiler lunula was built with** (`LN_CCDEF`, from the Makefile's `CC`), then clang, then
   cc; `LN_CC` overrides. The runtime in a compiled program ran up to 1.5x slower built by clang 18 than by zig cc
   (clang 22), which made compiled code slower than the interpreter on some AoC puzzles.
8. **Nothing points to an earlier Lunula** (the user: "assume they have no context on the prior versions of lunula,
   only prior context from other languages"). No message for an old flag, and no hint for a name Lunula itself once
   had (`alone`, `world`, `cell`, `lmap`, `*io*`, ...): an unknown name gets a spelling suggestion, or a hint for what
   it is called in Clojure, Scheme, Python, Janet, Lua or JavaScript. The design history stays here in PLAN.md only.

## Revision 22 (2026-12-04, branch kernel): strings by character; `for` over sequences

The user (2026-12-04), after a list of distinctions Lunula still made them keep track of: "Do these improvements."

1. **Strings count and index by character.** `count`, `nth`, `get`, `subs`, `ord`'s index, `str/index-of`,
   `str/last-index-of` and every peg position (`$`, `col`, `peg-find`, the start argument, an integer pattern, `set` and
   `range`) are in UTF-8 characters, the same characters `(vec s)` gives (a byte that starts no character is one).
   `(count "λ")` is 1; `(nth s i)` never gives half a character. `(str/bytes s)` is the new way to the bytes (the URL
   and base64 encoders use it). Reverses the byte-indexed strings of the first design.
2. **What it costs.** A string's flag caches "all ASCII" (computed on first need, eight bytes at a time), and for
   such a string every operation is what it was. Another string has an entry in `scache` (64 slots, by address): its
   character count and the byte offset of every 64th character, so `nth` walks at most 63 characters; the entry goes
   when the string is freed (`freeobj`) or appended to in place (`str` on a string only it holds).
3. **`for` over a sequence is a sequence.** At each level, when the collection (or what earlier levels built) is a
   sequence made as it is read, the rest is joined lazily (`%for-lazy`); otherwise it is the eager loop it was. So
   `(take 5 (for [x (range) :when (even? x)] x))` works, and so does an infinite inner binding.
4. **Bit operations on integers of any size**, as Python's: as if in two's complement with the sign bit repeated
   forever (`bbit`, `bshr` in lunula.c). `(bit-and -1 x)` is x, `(bit-shift-right x n)` is the floor of x / 2^n, `bit-test`,
   `bit-set` and `bit-clear` take any bit number. 61-bit operands keep their one-instruction paths (`bit-set` of bit 60 on a
   small int used to wrap; it now gives the big). `tests/bigint.py` checks them against Python.
5. **`lunula --fmt [--check] [FILE ...]`** (`tools/fmt.lun`, in Lunula; the user asked "can we get a --fmt tool").
   It changes whitespace only: indentation by the rules cljfmt applies (a collection: one past the bracket; a body form
   such as defn, let, fn, when, cond: two past the paren, or under the first argument once the body began on the head's
   line, `%fmt-forms`; a call: under its first argument when that shares the head's line, else one past the paren; `if`
   always two, for `(if test then` / `  else)`), no space inside brackets, closing brackets on the line before, one
   blank line at most, no trailing spaces. Strings (and the lines inside them), comments and line breaks stay; long
   lines are not broken, so a file the author laid out by hand keeps its shape. It reads the input and the output and
   refuses to write when they differ. From stdin, an error gives the text back unchanged (so an editor's filter never
   loses a buffer). Neovim: `:LunulaFmt`, `<localleader>tf`, `vim.g.lunula_fmt_on_save`. The repository's own sources are
   formatted with it (the user asked; 90 files changed, mostly alignment under first arguments, outputs the same), and
   `tests/fmt.sh` fails when one is not.
6. **Natives that read a sequence let answers in place through.** `nth`, `count`, `sort`, `=` and the rest read a
   sequence in C (a nested call). An answer in place (`hold`'s state, `with-out-str`'s printing, `yields`) needs no
   continuation: its clause runs on top of the stack and returns. The check that refused it below a nested call
   (`t<=run_base` in `perform` and the ASK fast path) is gone, so `(hold 0 (fn [*n*] (nth (map (fn [x] (swap! *n* inc)
   x) (range)) 3)))` works. A question that needs the rest of the program (`escape`'s `*return*`, `all-results`'
   `*choose*`) still cannot cross the native's C frame and raises :pause with a hint to read with first, rest, take or
   doseq. Making those cross would mean compiling `=`, `count` and `nth` with a Lunula slow path behind every one
   (a branch the ownership, liveness, fast-tier and C emitter passes would all have to learn); not done.
8. **Review follow-ups.** `read-forms` gives `:start`/`:end` in characters (the notebook sliced source with them and
   lost prose before cells with non-ASCII text). A negated peg class (`:S`, `:D`, `:W`, `:A`) matches a whole
   character. `for` skips the sequence check at a level when it and every level after it iterate over a literal
   collection or a `(range ...)` call with arguments (none can make a sequence), and the check is one native
   (`%seq2?`) where it stays: a nested `for` over `(range n)` costs what it did before, since the compiler's counted
   loop for `(reduce f a (range n))` is kept. `(range 0 ##Inf)` (or a NaN end) raises :invalid instead of building
   forever. `--fmt` keeps blank lines inside strings. The Neovim stale-port check counts a server on `::1` as alive.
9. **A method's earmuffed names come from its caller** (the user: "fix the other issue you noticed": a method's
   `*print*` was the host's, so `(with-out-str (area x))` printed to the terminal, and a library's method could not
   print at all). For a generic function of the program's own, each method is a global `defn` (`area-method:sq`),
   taking its *names* as any defn does, and the generic is a `defn` the macro writes again at each defmethod
   (`%generic-form`): it asks `%mlookup` for the method's name (`%method-add!` stores the name) and calls it by name,
   so the generic needs the *names* of all its methods and `imp_cascade` recompiles its callers when that changes.
   The macro writes the generic over the methods it already has before the new method's defn, so a method can call
   its own generic. A promotion for such a generic gives the converted arguments and the generic calls itself with
   them. Methods of the built-in `+ - * / <` and math functions are unchanged: C calls them, so their *names* are
   where they are defined. A side effect: a method may now ask the code around it (`*yield*` in a method reaches the
   caller's `yields`), which used to raise :pause.
10. **Startup back to 0.7 ms of prelude.** Revision 20 ended the prelude with a vector naming the sequence helpers
   (`%lmap`, `%for-lazy`, ...), which compiled them and what they call, about 60 functions, at every start: 2.9 ms of
   a 5 ms `empty`. It was not needed: a lazy prelude definition compiles when first named (`gfind` forces it), from C
   (`cat`'s `%lconcat`) as from code, and freeze/thaw across processes does not depend on the order. Gone. The `loop`
   benchmark defined `run`, a built-in since Revision 18, and failed; its function is `steps` now.
7. **Fusion of chains: not done, on purpose.** Over collections, `(map f (filter p xs))` runs p on every item and then
   f; fused, they would interleave, which changes the order effects happen in ("nothing changes"). Over sequences the
   stages already interleave item by item, and fusing would save only a wrapper per stage.

## Revision 21 (2026-12-04, branch kernel): integers of any size

The user (2026-12-04): "we should have invisible big integers". Integers no longer raise on overflow.

1. **One kind, two representations.** Integers up to 61 bits stay tagged immediates. A result past that is a `T_BIG`:
   32-bit limbs (least significant first) with the sign in the object's flag. `(type x)` is `:int` for both, `int?`
   and `number?` are true, and generic functions see the kind `int`. There is no BigInt type, no `N` literal, no `*'`.
2. **One invariant.** A big never holds a value that fits 61 bits: every result goes through `bnorm`, which turns one
   that does back into an immediate. So `=` compares limbs, the hash is the limbs', and an int never equals a big.
3. **Where it costs nothing.** The fast paths are unchanged: the VM's `ADD`/`SUB`/`MUL` already left for `arith` on
   overflow, and compiled code and the fast tier give up to the interpreter there. `arith` now builds a big instead of
   raising (a product of two 61-bit ints goes through `__int128`). `bench/` and d17 are unchanged.
4. **What takes bigs.** `+ - *`, `quot`/`rem`/`mod` (Knuth's division, in `mdiv`), `pow` (by squaring), comparisons and
   `compare`, `min`/`max`, `abs`, `even?`/`odd?`, `gcd`, `/` (as a float), `double`, printing and `str`, the reader
   (decimal and 0x literals of any length), `parse-int` (any base), `freeze`/`thaw` (`'B'`: flag, count,
   limbs; thaw normalizes), `int`/`floor`/`ceil`/`round` (a whole float past 61 bits gives its exact integer: `(int 1e30)`
   is 1000000000000000019884624838656; infinity and NaN still raise :type), `bit-shift-left` (past 61 bits gives a big).
5. **What does not.** Indices and counts take 61-bit ints and raise otherwise (`range` works with bigs, through `+`).
   The bit operations first did too; Revision 22 item 4 gave them any size.
6. **The :overflow error is gone** (the errmap entry and its hint too). Guides, `std/ratio` (whose terms may now be big)
   and the tests say so. `tests/bigint.py` checks `+ - * quot rem mod pow < = compare parse-int hash` against Python's
   integers, around the 2^31/2^32/2^60/2^61/2^64 edges, with limbs that reach the division's correction steps, and
   with mixed signs; as literals and inside compiled functions that reuse the result; in the interpreter, `-O`, ASan,
   `LN_NOFAST=1` and a `-c` program. `tests/bigint.lun` covers the rest and checks for leaks.
7. **A size limit, with an error.** `pow` and `bit-shift-left` raise :invalid when the result would pass 2^30 bits,
   rather than working for hours. `format`'s `%d`/`%i` print a big (width and `-` apply); `%x`/`%o` take 61 bits; the
   float directives take a big as its float.

## Revision 20 (2026-12-04, branch kernel): one kind of sequence

The user (2026-12-04): "In the spirit of the invisible speed, I don't like that I have to keep track of the
differences between seqs and vectors and streams and use the special l forms", then "go for it". This reverses
"no lazy seqs" (Status) and "Lazy seqs: drop them" (section 2) in part: the memo write that made them a cycle risk
is memoize's, which already exists and is checked; a sequence adds no other mutation.

1. **Every sequence function takes every sequence.** A sequence made as it is read is `#seq [x next inf]`: its
   first item, `next` a memoized function of no arguments giving the rest (another one, or a collection that ends
   it), and `inf` true when it is known never to end. `(type s)` is `:seq`. The natives that take a collection
   (`first`, `rest`, `nth`, `count`, `drop`, `sort`, `apply`, `str/join`, `concat`, `entries`) read one by
   calling `next` (`gen_safe`), on their slow paths only, so a vector costs what it did.
2. **One rule for what comes back.** From collections, a vector, as before. From a sequence made as it is read,
   another: `map`, `filter`, `remove`, `keep`, `mapcat`, `map-indexed`, `distinct`, `take-nth`, `partition`,
   `partition-all`, `interleave`, `concat`, `drop`, `drop-while`, `rest`. `take`, `take-while`, `first`, `nth`,
   `some`, `every?` cut it down. Mixed with a collection (`(map vector (range) xs)`, `zipmap`, `interleave`), the
   result is a vector as long as the shortest collection.
3. **Sources**: `(range)`, `(iterate f x)`, `(cycle xs)`, `(repeat x)` never end; `(generate (fn [*yield*] ...))` is
   a generator that runs only as far as it is read (its rest resumes the run's `k`); `(lazy-cons x more)` is the
   constructor, `more` worked out on first read. `ltake`, `lmap`, `lfilter`, `lrest` are gone, with hints.
4. **Reading a sequence known never to end to its end raises** `:invalid` at once (`count`, `reduce`, `into`,
   `sort`, `last`, `vec`...) instead of running for good. `inf` is sound because a sequence made by `map`,
   `filter` and the rest from one that never ends can never be read to its end either (a `filter` may find
   nothing more and search for good, as in Clojure). A generator's is unknown, so it is read.
5. **Each item is worked out once** (memoize's rule): unless working it out asked the host something, in which case
   reading it again asks again. Printing shows the first ten items, working them out, then `...`.
6. `doseq` walks a sequence an item at a time (`%chunk`), so `(doseq [x (range)] ... (*return* x))` works. `for`
   is still eager (a vector).
7. Rulings: `empty?` of a sequence is false without reading (it has a first item by construction). Each wrapped
   built-in that the compiler inlines binds its collection once (`(let [%coll %coll] ...)`), since the check and
   the body would otherwise both evaluate the argument expression (the inline fuzzer found it). The fusion of
   `reduce` over `map`/`filter` chains is unchanged: over a sequence it reads it whole, which a `reduce` would.
   `err` no longer raises again from DEEP while it builds the error's value (a prelude too deep for the browser
   build looped there instead of reporting).
8. **A sequence is its items** for `=`, `hash` and `compare`: `(= (map inc g) [2 3 4])` is true, so a finite one
   written back by `--accept` as `(2 3 4)` equals it. Two that never end are equal only when they are the same value.
9. **Where an item is worked out.** `rest`, `drop`, `take`, `doseq` and the functions that make sequences work items
   out in Lunula (`%snext`), so what an item's work asks (a `*return*`, a print `with-out-str` catches, a `hold`)
   reaches the code around. The natives that read a sequence (`nth`, `count`, `sort`, `=`, printing) work items out
   through `gen_safe`; there a question that would have to pause raises `:pause`, with a hint naming `first`, `rest`,
   `take`, `doseq`. `rest` pays one `%seq?` call for this (about 7 ns); natives that only look (`%seq?`,
   `%count-e`) are marked aware, so a view passed to them is not flattened (it was: `(map f (rest v))` copied).
10. The tag is `" seq"`, which no reader writes: `#seq [...]` in a program is ordinary tagged data. `(tag s)` is nil,
   `untag` refuses one, `(type s)` and its kind for methods are `:seq`.
11. `(range)` and `(repeat x)` are found on the wrong-arity path of `range` and `repeat` (`arity_alt`), so their usual
   calls cost nothing more; a variadic `range` made `(range a b)` 25% slower. `empty?` is `(= 0 (%count-e v))`,
   the `COUNT` opcode with a flag that counts a sequence as 1 without reading it.
12. Not done: fusing `(take n (map f (filter p (iterate g x))))` into a loop. The lazy path allocates a cell and a
   memo per item; the benchmarks are unchanged since vectors take the old path.

## Revision 19 (2026-12-04, branch kernel): generic functions, and numbers as a library

The user asked (2026-12-04), after SICM: Julia's view that multiple dispatch removes the number system's complexity,
and Clojure's multimethods: "should we do that in Lunula?", then "go for it". This reverses, in part, "no protocols,
multimethods or records" (from-clojure.md).

1. **Dispatch on the kinds of all the arguments**, Julia's way, not on a dispatch function (Clojure's). A value's kind
   is its tag as a keyword (`#ratio [1 2]` is `:ratio`), else its `type` (`:int`, `:float`, `:vector`...).
   `(defmethod op [params] body)`: a parameter is `name` (any kind), `:kind name`, or `#tag pattern` (that kind, the
   pattern destructuring the untagged value as in `match`). The method whose kinds all fit and are each no less
   specific than every other fitting one is called; two fitting and neither more specific raises :type (at the
   call, as Julia). Kinds have parents: `:int` and `:float` are `:real`, `:real` is `:number`, everything is `:any`;
   `(derive :ratio :real)` adds one; `(isa? k parent)`. A Clojure dispatch function can come later if a program
   needs one: tagged values and `match` already give closed dispatch on any shape.
2. **Promotion** (Julia's `promote_rule` + `convert`): `(defpromote :int :ratio f)`. A call of two arguments of
   different kinds that no method fits converts one to the other's kind and calls the function again (so `+` written
   for two ratios also adds an int and a ratio, and a ratio and a float once ratio promotes to float); one argument
   with no method is promoted to `:float` if it can be. This is most of what removes the complexity: one method per
   kind, not one per pair.
3. **The built-in numeric functions are generic but closed**: `+ - * / <` and `sqrt floor ceil round int double pow
   quot rem mod atan exp log sin cos tan asin acos sinh cosh tanh` take methods, and cannot be redefined. `> <= >=`
   come from `<`; `=` and `compare` are by content for every value and have no methods; `abs`, `min`, `max`, `pos?`,
   `inc`... are built from the generic ones and follow. `number?` stays true of ints and floats only.
   **Numbers mean the same everywhere**: a method is consulted only where the built-in would raise, so no method
   can change what works; and a method of a built-in must name a kind other than `:int :float :real :number :any`
   (`derive` cannot move those either), so `(/ 1 2)` is 0.5 in every program, whatever it imports. Julia warns
   against "type piracy"; this refuses the part of it that touches numbers. Symbols, strings and functions may take
   methods: SICM's library makes `(+ 'a 1)` an expression (it `derive`s `:symbol` and `:fn` below its own kind).
4. **Speed is invisible**: the int and float paths are untouched. Dispatch happens only where the call would have
   raised :type: the VM's slow path for `ADD`... (`arith`, `ncmp`), the natives' check before `num()`, and compiled
   code, which leaves to the VM or calls the same natives. The method found is cached by (function, kinds) in a
   1024-entry table, cleared by any `defmethod`, `derive` or `defpromote`. Dispatching `+` on two ratios: ~60 ns
   over a direct call of the same function (1M: 147 -> 207 ms).
5. **How a method is called**: `call()`, reentrant, above whatever runs. Compiled code (`-c`, `native`) keeps no
   frame the VM knows of while it calls a native, so before each native call it stores the end of its registers and
   its frame (`*R.top`, `*R.topf`: two stores), and the call goes above the higher of those and the VM's. A method
   is called with its arguments only: its `*names*` are those where it was defined (a top-level method sees the
   host's). A method that raises leaves the native's arguments in their registers for the unwinding to drop
   (`genown`).
6. **A new name is a generic function**: `(defmethod area [#circle r] ...)` defines `area` if it is not defined, as
   a function that dispatches on all its arguments; `defmethod` on an ordinary function raises.
8. **Libraries**: a library's `(defmethod area ...)` of a name that is not built in makes `lib/area`, its own name,
   like a `defn` (the import's name scan counts `defmethod`); a method of a built-in (`+`) or of another library's
   function (`a/f`) adds to that one. An importer extends it with `(defmethod lib/area [#tri x] ...)`.
   Methods are program state, like globals: a frozen function that calls `+` on ratios finds the thawing program's
   methods (and its `std/ratio`, by name). The same kinds defined twice replace the method silently, as a `defn`
   redefined does.
9. **Limits**: a method is called from the host's side (`call()`), so a run cannot pause inside it (`:pause`, "cannot
   pause across a call from the host"); recursion through methods is bounded (~2000 deep, a clean :depth error).
   `compare`, and so `sort`, are not numeric for ratios (`(sort < xs)`); `number?` is false of them.
10. **Numbers as libraries**: `std/ratio` (exact fractions: `#ratio [n d]` in lowest terms, promoted from ints, to
   floats) is the first. A literal syntax (`1/2`) is left for later, as is a bigint.

## Revision 18 (2026-12-03, branch kernel): the host is the outermost answer; `*io*` is gone

The author asked (2026-12-03): make `*println*` a starred name the runner provides, and `*slurp*` and `*spit*` too;
"there should be an outermost handler, the host". Ruling, as built:

- The outside world is names in earmuffs, one per thing, given by the host: `*print*` `*println*` `*eprint*`
  `*eprintln*`, `*slurp*` `*spit*`, `*args*` (a vector), `*rand*`, and `*x*` for every other host question x:
  `*getenv*` `*env*` `*cwd*` `*chdir*` `*stat*` `*lstat*` `*list-dir*` `*mkdir*` `*rm*` `*rename*` `*read-line*`
  `*read-stdin*` `*tty?*` `*sh*` `*exit*` `*self-exe*` `*now*` `*clock*` `*sleep*` `*http-serve*`, and any an embedding
  adds with `ln_defop`. They are implicit arguments like any other, so `doc` lists exactly what a function can touch,
  and a test answers one with `with`: `(with [*slurp* (fn [p] "text")] ...)`.
- The host is the outermost answer: a program's top level (now including a file's), `main`, `-e`, `-`, the REPL,
  notebooks, `--judge`, a test file's top level (its printing dropped) and `ln_eval` see the names, and so
  does `eval` called there; an imported library's top level does not (a library's code takes them from its caller). `(%eval-with form env)` evaluates inside the host with env's names first.
- `*io*` and its keyword dispatch are gone, as are the plain `println`, `print`, `eprintln`, `slurp`, `spit`,
  `getenv`, `command-line-args`, `rand`, `read-file`... (each gives a hint naming its starred form), and `output-of`.
  `pr`, `prn`, `printf`, `pprint`, `rand-int`, `time`, `dbg` stay, as functions and macros over the starred names.
  `with-out-str` binds `*print*` and `*println*` to a cell. The test runner gives each test its own `*print*` and
  `*println*` and the host's for the rest (`%host-get`).
- Under them, `(%host :op args...)` is the raw question (the old io function); `%host-names` in the prelude builds the
  eight above; `hostget` in lunula.c gives the host question object itself for the rest (calling it asks the host).
- Found on the way: a proto with no constants kept its constants array only through a one-past-the-end pointer, and a
  `%handle`'s clause table could be dropped with an analysis; both looked like leaks to LeakSanitizer once the code
  around them changed. Protos and tables are now kept in lists (they live for good, as before). The table of a
  dropped analysis is still never freed: a small real leak, now out of LeakSanitizer's sight.
- Freeze: a value holding a host name freezes by name and thaws as this host's (a question object by its name, a
  prelude function as itself), so a thawed program carries what it was given; before, io could not be frozen.
- Open: `%host`, `%host-get` and `%eval-with` are ordinary globals, like the prelude's other `%` names, so `doc`
  shows the host names a function uses, not a sandbox. `*args*` is read once, at the first host lookup.

### State is a piece: `hold` (user asked, 2026-12-03)

- `(hold init (fn [*st*] body))` replaces `(with [*st* (cell init)] body)`. State is now the same shape as the other
  pieces (`escape`, `attempt`, `yields`): a function and a name it is given. `with` has no special case: it is `let`
  for earmuffed names. `cell` is gone (a hint points to `hold`). Same machinery as before (`%hold`, answered in place),
  so searches still fork state inside them, a paused program holding state still freezes, and nothing can make a cycle.
- Rejected, after a prototype: a host `*cell*` (a box the host keeps, like a file). Searches would share it instead of
  forking it, it could not be frozen, a cell could not hold a paused program that holds it (a cycle reference counts
  cannot free; the Nim table in tests/ideas.lun does exactly that), and it would outlive its scope like an atom.
- `with` is gone (user, 2026-12-04): once state left it, it was `let` with a pairs check. `let` binds earmuffed names
  too, `(let [*slurp* f] body)`; `with` gives a hint pointing to `let`.

### Fewer names (user asked "how can we simplify further?", 2026-12-04)

Each removed name gives a hint naming what replaces it.
- `lazy`, `force`, `lazy?` go: a delayed value is `(memoize (fn [] e))`, called to get it. One caching rule instead of
  two; the cache object is only memoize's now (no `#lazy`). Streams (`iterate`, `lmap`, `lfilter`) are `[x rest]`
  with `rest` a memoized thunk; `lrest` calls it.
- `coroutine`/`resume` go: a coroutine is a run stepped by hand, `(r (fn [v] [:done v]) (fn [k x] [:yield x k]))`.
- `attempt`/`*fail*` go: `escape` for "stop with this value", `try`/`raise` for errors.
- `defc` stays: it declares C functions from prototypes (an FFI), not `def` + `native`.
- `condp`, `while`, `cond->`, `cond->>`, `some->>` go (`match`/`cond`, a self-calling function, `let`).
- `*eprint*`, `pr`, `printf` go: `*eprintln*`, `(*print* (pr-str x))`, `(*print* (format ...))`.

### One kind of test (user asked, 2026-12-04: "just do the judge style tests but make them integrated in the tool")

- std/test (deftest, is, are, testing, fixtures, run-tests and its runner) is gone, and so is `--judge`. A test is
  `(test expr expected)`; a test file is a `*_test.lun` (or `*-test.lun`, `test_*.lun`) of them, with setup as plain
  code and `let` to share values. `lunula --test [--accept] [PATH ...]` (C, `test_main`) runs each file in its own
  process in judge mode (past failures), reports each failure or missing answer as `file:line:` with want/got, shows
  what a failing file printed (both streams, captured; the report goes to the real stderr through `jout`), and
  `--accept` writes what each test got into the file (no more `file.tested`: the diff is git's). A plain run still
  stops at the first failing test. A test in a function called twice keeps its first failure. Expected errors are
  `(raises :kind)`; a message is checked with `(str/includes? ((try x (catch e e)) :message) "...")`.
- tests/std/*_test.lun converted (301 tests); tests/test.sh replaces judge.sh; Neovim `:LunulaTest` (quickfix) and
  `:LunulaTestAccept` replace `:LunulaJudge*`. `deftest` and `(import "std/test")` give hints.
- The repo's own suites (tests/core.lun ...) keep their local `is` macro (an evaluated expected value, counting
  failures): they test the implementation and are not the user-facing tool.

### The open list again, AoC 2025, SICM (user asked "fix the open issues, and try to do 2025, and see if you can do SICM", 2026-12-04)

- **`(v k)` before an update no longer copies.** Ruling 11 lets pure writers run after their siblings; a call was
  never pure, so `(-> v (assoc j (v k)) (assoc k (v j)))` read `v` after the first `assoc`. Now, among siblings where
  a pure writer updates a local `v` (directly or down a chain of writers), a call `(v k)` with pure arguments counts
  as a read (`prt`, `wroot`, `sroot`, `ordrs` in lunula.c). If `v` is a collection it is a read; if it is a function,
  the writer raises anyway. 1M swaps: 181 -> 39 ms (`get`: 28).
- **A local recursive `memoize`.** `(memoize (fn fib [n] ... (fib ...)))` is rewritten by the compiler to
  `(%memo-self (fn [%memo-me n] (let [fib %memo-me] ...)))`: the memoized function passes itself in at each call, so
  the self calls go through the cache and there is no cycle. Only when the argument is a literal named fn and
  `memoize` is the built-in. `(fib 80)` is instant.
- **Big collections keep their hash**: a direct-mapped table of 256 (value, hash) for vectors, maps and strings of
  64+ items, holding a reference (so the value cannot change in place or be freed while it is there; at worst one
  update copies it). `memoize` over a 10k vector argument: 94 us a call -> 0.15 us.
- **`sort-by`** sorts an index vector by the keys in C (`%sort-keys`, stable): 500k triples by `first` 201 -> 82 ms,
  now faster than a plain `sort`.
- **A failing call made in tail position keeps its caller in the trace**: each depth remembers its last tail call
  (where from, into what: `tcs[]`), and the trace shows it when the function running there is the one called. Costs
  two stores per tail call (~5% on a tail-call ping-pong, within layout noise).
- **`match`**: clauses whose patterns are vectors starting with different literals (3 or more) dispatch on the first
  item once (`case`), each branch holding the clauses that can match it in order; nested vector patterns bind each
  sub-vector once (`%hoist`, `%clause`), and a vector test is one native `%vis`/`%vat`. Nested 3M dispatches:
  470 -> 380 ms; flat 240 -> 218.
- **`native`/`-c` on bit-heavy code**: `bit-and/or/xor` (any arity) and the shifts are inline C on ints, and int
  constants are known ints. Learning a register's type makes an int and a float version; past 40 versions it makes
  the int one only (floats go back to the VM), and the cap on versions is 400 (was 80, reached at once by unrolled
  code, which then ran fully generic). 2016's unrolled MD5 block under `native`: build 182 s -> 5 s, 4.3 us -> 0.34 us
  a block (12x the interpreter).
- New: `mulmod`, `powmod` (exact, 128-bit products), `take-nth`, `index-of` (vectors and strings; the earlier
  ruling against it is reversed: every program carried its own), `partition-all`. Hints: `(reduce + xs)` says reduce
  takes an initial value; `(apply min [])` says min needs a value; `nth` on a string gives the index and count.
- **From SICM** (experiments/sicm, warts-sicm.md): `--test --accept` now only fills in tests with no expected value;
  replacing a wrong one takes `--accept-all` (it silently overwrote two correct expectations), and a value whose
  printed form does not read back is never written. A library's top level runs while `-c` compiles a program that
  imports it, so its macros can read its `def`s (it was `undefined: l/tbl` under `-c` only). `mod` takes floats (the
  sign of the divisor, as for ints); `asin`, `acos`, `sinh`, `cosh`, `tanh`; `(atan y x)` is `atan2`.
  Kept, with reasons: tagged values are not callable and `+`/`sin` stay closed (generic arithmetic is a library's
  own names: opening `+` would slow every program's arithmetic and change what the prelude means); no rationals in
  the reader yet (a numeric tower is a larger decision than one book); `memoize` still refuses work that calls
  `gensym` (a fresh name is a question to the world; caching it would make two calls share one). Open: `-c` on the
  SICM chapters builds in ~60 s for no gain (779 functions, the largest 200 KB of C: the int/float versions of
  generic code), and float-heavy generic code is 64x the compiled expression.
- Kept: `swap!`/`update` inside `hold` shares the held value with the step (`%state-step` gives `[s s]`), so an
  `update` of a nested vector copies the small path; the time is the protocol (~600 ns a question), not the copy,
  and taking the value out would lose it if the function raised. Open.

### Older AoC years, and the rest of the open list (user asked "tackle the open things and do the older years", 2026-12-04)

- `str/md5`, `str/sha256` (of a string's bytes, hex; `digest` stays the identity of a value), `bit-set`, `bit-clear`,
  `(ord s i)` (the character at byte i). 2015 day 4 with `str/md5`: 42 s -> 3.4 s.
- No `insert-at`/`remove-at`/`index-of` for vectors (Clojure has none either): their names give the idiom as a hint.
- `(vec v)` of a vector is v (was a copy).
- An error in an imported file names it: the trace says `line N of lib.lun`; one found while compiling it shows the
  file's line (`srcs[]` keeps each imported text, since compiled code points into it; `eloc_*` keeps where a compile
  error was found, as the import puts the program's text back before the error is shown). `renm` keeps form lines.
- `lunula -c` compiles a program's top level with the host in scope, as it runs (`*println*` there was refused).
- From AoC 2016/2017/2018/2020 (agents, frozen binary; reports in experiments/warts-aoc-*.md):
  - `inc`, `dec`, `zero?`, `pos?`, `neg?`, `even?`, `odd?`, `some`, `every?` are inlined like `map`: a 20M count with
    `inc` ran 3x slower than `(+ i 1)` interpreted and 80x under `-c`; now the same. 2017 day 13 under `-c`:
    0.55 s -> 0.17 s.
  - A variadic prelude function called with only its fixed arguments is inlined, its rest bound to `[]`:
    `(map inc v)` was a call (150 ms interpreted, 200 ms `-c` for the benchmark); now 90 / 23 ms. A function that
    takes implicit names (`*seed*`) passed as a value is not inlined: it is wrapped where it is named (`filter`
    had the same bug, which `tests/implicit.lun` now covers through `map`).
  - `map`/`mapcat`/`mapv` of two collections is a direct loop (`%map2`): 108 -> 24 ms; three or more go through
    `apply` per element as before.
  - `max-key`/`min-key` call `f` once per item and keep the last of equal keys, as Clojure does.
  - `(partition n step coll)`; `(sort "cba")` sorts characters; comparing a number with a non-number names both
    values and points at `compare`; `(fn [x x] ...)` and a name repeated in a `match` pattern are errors (a repeat
    does not test equality: the error says to bind two names and add `:when (= a b)`).
  - `vec` of a vector is that vector (the 2020 report measured the copy on the older binary).
  - `(apropos "part")`: the globals whose names contain a string. `(int "12")` points at `parse-int`. The LN_CACHE
    mode error says to chmod 700. `~`/`~@` outside a backquote say so.
  - 2016 days 5/14/17 use `str/md5`: day 5 both parts 249 s (an MD5 in Lunula) -> 19 s; day 14 both parts 345 s -> 31 s.
  - From AoC 2019: **`-c` with an import gave wrong keywords.** A symbol in compiled code is its intern number; the
    compiler read the program's imports ahead of time, the runtime did not, so names after the first import were
    numbered differently (`{:dir 1}` printed as `{:status 1}`). A compiled program now carries its name table
    (`ln_names`) and interns it in order before running; a mismatch is an error asking to compile again. And `-c`
    did not compile imported functions: under `defsonly` the `import` form was skipped, so imported code ran in the
    VM (150 ms vs 29 ms for the same loop) and `std/comb` names were undefined. `import` now runs while compiling,
    from the program's folder. Intcode days 7/11/13/15/25 under `-c` agree with the interpreter.
  - `(/ a b c)` and `(/ x)`; `reduce-kv` over a vector gives indices.
  - `reduce` (and the `map`/`filter` chain it fuses) is not inlined over a function that takes implicit names either.
  - `(partition n step pad coll)` is an :arity error with the `into` idiom (it silently dropped the step).
  - `-c` builds with `-fomit-frame-pointer -falign-functions=64`, as the Makefile builds `lunula`: 2016 d18 3.9 ->
    3.6 s, 2017 d22 2.1 -> 1.9 s, others even.
  - Still open from the 2016-2020 reports: `swap!`/`update` on a map in `hold` copies (carried as an argument it
    does not); no `mulmod`/128-bit multiply (2019 d22 splits into 12-bit pieces); no `take-nth`; a failing tail call
    drops the caller from the trace; `(memoize (fn ...))` cannot call itself through the cache.
  - Kept: `(v k)` (calling a vector) before an `assoc` makes the update copy where `(get v k)` does not (holds.md
    ruling 11 counts only `get`/`nth`); `native` of a huge unrolled function makes a
    huge C file (the bit ops are calls); nested `match` patterns cost ~2x flat ones; a local recursive fn under
    `memoize` does not cache its inner calls (a top-level `def` does). Open.
- Kept: `partition-by` allocates a vector per run; 3M items, 2M runs take 170 ms, so a hand loop that counts runs
  without making them stays ~2x faster. `-O` slower on 2022 days 16/20: not reproducible beyond noise (5% either way).

### The open warts, tackled (user asked "tackle the open things", 2026-12-04)

- **`rest` and `drop` share.** A vector view: an overlay (`Ov`) with an offset `off` into its base and no changes
  (`root` NIL). `vat` reads `base[i+off]`; `flat`/`ovapply` copy from the offset; `writable` flattens a view at its
  first change. `%drop` (native, overlay-aware like `%nth0`, `count`, `get`) makes one; under 9 items it copies.
  Recursion by `first`/`rest` over 100k items: 4.5 s -> 5 ms. A view keeps its whole base alive until it is changed
  or flattened. `cons` still copies.
- **Built-in names are closed**, as the C ones were: `(defn map ...)` is an error naming the reason. Names starting
  with `%` stay open (std/test rebinds its own). `defc` cannot bind a C function under a built-in's name either.
- **Implicit names and callbacks**: kept lexical (a design limit). The error now says what happened when a function
  is named as a value where its names are not in scope, and how to take the name as a parameter instead.
- **No `letrec`**: kept. Values have no cycles, so a local stream cannot refer to itself; a named fn or a top-level
  `def` does it.
- **std/heap**: a binary heap in a vector of `[priority item]` (in place when unique): push, peek, pop.
- **`-c` slower than the interpreter**: compiled code left to the VM (and re-entered) at every call of a vector, map,
  keyword or set, since `rt_callnat` took natives only. It takes them now: 2024 day 6 is 1.3 s compiled vs 1.7 s.
- `(first-result f none)`; `match` guards `(pattern :when test)`, and a list pattern is a :syntax error saying to use a
  vector; a quoted PEG holding `~x` or `(fn ...)` is an error saying to use a backquote; `doc` loads lazy prelude
  docstrings and has a table for the rest; the overflow hint is prefix; labels have 30 bits.
- A memoized function used as a key of its own cache is not kept: storing it would make a cycle (by design).
- **Closed, narrowed** (after the AoC 2015/2021/2022 and SICP runs hit `check`, `answer`, `gcd`, `sum`): a built-in is
  closed only when another built-in names it (`prelude_uses` reads the prelude and the std library sources at the
  redefinition; C templates use only specials and natives); `gcd` is
  `%gcd` inside `lcm`, so `gcd` is free. The contract checker `check` is now `ensure` (`check` and `test` were the names
  every test helper reached for). Names the C reads by shape (`test` for --judge, `import` for -c) can still be redefined: the program's choice.
- From AoC 2015/2022: `native`/`-c` C named registers `i64`, `i65`... (`i64` is the type): registers are `i_N`, `f_N`,
  `u_N`. `-c` programs carry the files they import (read from the import forms at compile time; looked up by the path
  as written, so two different files imported under the same relative path from different folders would collide).
  An error inside a run kept only the frames from where the run passed it on (`throwx` takes the trace once per error
  value); prelude frames with no line are not shown. Errors found while compiling show the line of the innermost
  form; a literal raised again from elsewhere gets its own trace (`trace_again` keeps the first only when the new
  one is its tail). `bit-and`/`bit-or`/`bit-xor` take any count; `bit-shift-right` by 63 or more gives 0 or -1 (was mod 64);
  `(bit-shift-left 0 n)` is 0, and its overflow error names the shift. `(get-in m ks default)`; `update` at a
  vector's end appends, as `assoc` does. The `index-of` hint gives a form that stops at the first match. `std/comb`:
  permutations, combinations, subsets. `(rest '(x))` is an empty list, not an empty vector.
- From AoC 2021: an error inside an inlined prelude function showed line 1 (templates were read as at line 1; they and
  `read-string` data have no lines now); `apply` takes any collection last; `(parse-int s base)`, and an out-of-range
  number raises :overflow; `bit-not`, `bit-test`, `true?`, `false?`.

### Trying it on SICP and Advent of Code (user asked, 2026-12-04)

Agents wrote SICP chapters 1-5 (`experiments/sicp/`: the picture language, symbolic algebra, queues, circuits and
constraints as one hold, streams, the metacircular, lazy, amb and query evaluators, the register machine and the
explicit-control evaluator with SICP's stack counts) and AoC 2023 days 1-17 and 2024 days 1-25 (`experiments/aoc/`,
reading inputs from the user's own folder, which is not in the repository). Every answer matched. The warts, and what
was done:
- **Crash**: `regrow` kept a block past the pool's classes when the new size rounded to the same 16 bytes; those are
  malloc'd at their exact size. Fixed.
- **Errors say where**: every instruction has a source line (`Proto.lines`), and an error shows the line it happened
  on and the calls that led there ("in f, line 2 / called from g, line 3"). Tail calls leave no frame, so they are not
  in it. The prelude has no lines.
- **A stale question**: a run's label was its depth, so a `q` kept after its run ended was answered by any later run
  at the same depth (a `hold` counter's `swap!` updated another hold). A run's label is now fresh, like a cell's was;
  `=`, `hash` and `freeze` match labels up, so rule 1 holds (two paused runs of the same f are equal).
- `(def f (memoize f))` where f takes *names*: the wrapper named the global, so it called itself. It now holds the
  function as it was.
- Leaving a `hold` with a 100k-key map took 370 ms: the overlay was put back one key at a time into a table that grew
  (and clustered). It is sized once now: 7 ms.
- Sequence functions take any collection: `first`, `second`, `last`, `rest`, `take`, `drop`, `reverse` on a set or
  map took index 0 of the hash table (silently wrong).
- `(m k default)` for maps and sets; `zero?` of `0.0`; `==` compares numbers across int and float; `pow` of integers is
  an integer (raises on overflow); `bit-shift-left`, `gcd`, `lcm`; `parse-int` ignores surrounding blanks; `ord` reads
  a UTF-8 character.
- `split` and `lines` go: `str/split` takes a string or a PEG (`(str/split s '(some " "))` splits on blanks), and
  `str/split-lines`. (`lines` dropped blank lines; `str/split-lines` keeps them.)
- The reader: `#t`/`#f` and a dotted pair are errors with a hint; `x'` is one name; an integer literal too large is an
  error on its line.
- `-e` does not print a nil result; stdout is flushed before an error is written.
- Errors name the value (`not a collection: 5`); hints for Scheme names (`quotient`, `remainder`, `modulo`, `expt`,
  `pair?`, `caddr`, `exact->inexact`, `runtime`, `else`).

Open, and recorded here rather than fixed:
- `rest`, `drop` and `cons` copy, so recursion down a vector by `rest` is quadratic. SICP code reads naturally that
  way; Lunula's answer is an index or `reduce`. A slice that shares its parent would fix it at the cost of a new kind.
- Redefining a prelude function changes the prelude functions that call it (`map` and `mapv`), while C built-ins are
  closed. Closing the prelude too would match; left as is while the prelude is still changing.
- A function that takes *names* stored in a map or passed on is wrapped where it is named; calling it from a place
  without those names fails. This follows from lexical implicit arguments.
- `memoize` keeps nothing when the computation touches a hold or the host (by design: the value would not be one).
- No `letrec`: a local stream that refers to itself needs a top-level `def` or a named fn.
- No priority queue or sorted collection: Dijkstra uses a sorted vector or a map of buckets.
- `lunula -c` was slower than the interpreter on some tuned AoC code; not looked at yet.
- `first-result` gives nil for "no solution" and for a nil solution.
- Also open from the reports: `match` with a quoted-list pattern says "undefined"; a quoted PEG holding `~f` parses
  wrongly without a word; `doc` on a built-in gives only its arity; the overflow hint is written infix; a memoized
  function used as a key in its own cache is never found; maps print with commas, which the guides leave out.
- Run labels share the cell counter (`labels`, 28 bits, wraps): two live labels could meet after 2^28 runs.
- Costs measured against the commit before (same zig build): `first`/`second`/`last` are the same (a native `%nth0`
  with a vector fast path in QGET and NATIVE); `zero?` is ~15% slower in a loop of nothing else (it checks `0.0`
  too); a raise caught at once is ~15% slower (the trace is taken when raised).
- Rulings made here without asking: `split`/`lines` removed; `pow` of integers is an integer; `-e` hides a nil
  result; `'` inside a name is part of it; `#t`/`#f` cannot be tags; a q kept from two runs of the same f is no longer
  `=` to the other (each run's label is its own), while paused runs still are.
- `(def f (memoize f))` for f that takes *names* defines `f%self` (the value, with the names in scope where it is
  made) and f as a function taking the same names, which calls it: the calls already compiled inside f still fit.

## Revision 17 (2026-12-03, branch kernel): the pieces over `run`

The author asked (2026-12-03) for a small library over `run` where each piece is a name in earmuffs and a function,
for errors, early returns, generators, search, coroutines and state. Built in the prelude, a few lines each:

| for | the code asks | answered by | gives |
|---|---|---|---|
| early return | `(*return* v)` | `(escape (fn [*return*] ...))` | v there and then, or the value |
| planned failure | `(*fail* why)` | `(attempt (fn [*fail*] ...) on-fail)` | the value, or `(on-fail why)`; nil without on-fail |
| generators | `(*yield* x)` | `(yields (fn [*yield*] ...))` | every x, in order |
| coroutines | `(*yield* x)` gives what it is resumed with | `coroutine`, `(resume co a)` | `[:yield x next]` or `[:done v]` |
| search | `(*choose* xs)`, `(*choose* [])` gives up | `all-results`, `first-result` | every value, or the first (choices in order) |
| state | `@*st*`, `swap!`, `reset!` | `(with [*st* (cell v)] ...)` | the body's value |

Rulings: the function takes `(fn [*name*] ...)` rather than a macro hiding the binding, so the name is visible where
it is bound and the code it calls is passed it as an implicit argument. `attempt` is for failures planned for:
`raise` and bugs pass through it to `try`, which stays the way to catch errors. A coroutine is a function of the
answer giving a run; `resume` is the only thing that looks inside, and `next` from a yield may be resumed more than
once. `answer` stays as the general caller; anything else is a caller of `run` written by hand.

## Revision 16 (2026-12-03, branch kernel): state is a cell, bound by `with`

The author asked (2026-12-03) why state is not bound like the other earmuffed names, and suggested a cell. Ruling, as
built:

- `(with [*n* (cell 0) *seed* 42] body)`: one form binds every implicit name. A binding whose value is written
  `(cell e)` keeps a cell for the rest of the `with`: `@*n*`, `(reset! *n* v)`, `(swap! *n* f)`, and `(*n*)`/`(*n* v)`.
  `with-state` is gone (its name gives a hint). Bindings are taken in order, so a later one sees an earlier cell.
- What a cell is did not change: the `with` is a run that answers the cell's questions in place, so a cell still lives
  exactly as long as its `with`, is part of a paused program (a search forks it), and is reached only by functions
  that take its name (and so say so in `doc`). A free-standing mutable box was the other reading; it was not taken,
  as it would outlive its scope, be shared by the branches of a search, and change a value others hold (rule 1).
- `(cell v)` anywhere but a `with` binding is a `:syntax` error saying so. `cell` is recognised by the macro as written,
  so it must be the literal head of the binding's value.
- Open: a `swap!` still costs a question (~285 ns). A cell could be a slot in its `with`'s frame, read and written
  directly by `swap!`; copying frames into a continuation would still fork it.

## Revision 15 (2026-12-03, branch kernel): toward OCaml compiled and LuaJIT interpreted

The author's target: compiled Lunula comparable to OCaml, the interpreter similar to LuaJIT. Measured the same hour
(`bench/compare`, ms, best of 5; OCaml is not installed here, so it has no numbers yet; the `.ml` ports wait in
`bench/compare`):

| | fib | loop | trees | map | sieve |
|---|---|---|---|---|---|
| C | 16 | 86 | 71 | 22 | 17 |
| lunula -c | 39 | 109 | 139 | 175 | 227 |
| lunula | 224 | 260 | 173 | 213 | 440 |
| LuaJIT (JIT) | 76 | 187 | 290 | 17 | 195 |
| LuaJIT -joff | 291 | 438 | 360 | 70 | 340 |

- The interpreter already beats LuaJIT's interpreter on calls, loops and allocation. Matching LuaJIT with its JIT on
  `fib` (3x) is beyond interpreter tuning; it would take compiling hot functions as the program runs. That is a choice
  for the author, not started.
- LuaJIT's `map` is array indexing (dense int keys); with sparse keys it is 68 ms JIT, 232 interpreted.
- `map` with 1,009 keys took as long as with 100,003: the cost was path length, not memory.

Levers, one commit each, each judged on a second program too:
1. **Map fast paths (done).** `get` of a flat map by an int key, and `assoc` of an int key a unique flat map already
   has, run inside `O(NATIVE)` without the native call; compiled code calls `getv` and a new `rt.massoc` directly (ABI
   bumped). Hot 1,009-key map: get 21 -> 7 ns, get+assoc 43 -> 16 ns. `map`: 213 -> 188 interpreted, 175 -> 139
   compiled; the rest is the 100,003-key table's cache misses.
2. **Vectors in compiled code (done).** The emitted `assoc`/`conj` wrote down where it was (spills and four stores)
   before its in-place path; now only on the way to the call. Where the in-place path worked, the result is a new kind
   of known register, 'U': a flat vector only that register holds, in a C local, so the next `assoc`/`conj`/`nth`/
   `count` on it checks only the index (or the room). 'K' keeps an immediate (nil, a boolean, a keyword) in a local.
   Every other reader gets them spilled first (`ureads`, `uaware`). A join keeps up to 4 versions per set of 'U'
   registers before spilling numbers. `sieve -c`: 227 -> 171 ms. The C sieve uses bytes; the same C with 8-byte words
   takes 151 ms, so the rest is the representation (OCaml's `bool array` is words too).
3. **Sieve, interpreted (done).** Of 448 ms, `fill` with startup was about 140, the marking about 180, and the final
   `reduce` (a call of the counting fn per element) about 125. The mark loop was 7 instructions, mostly MOVs that put
   `assoc`'s arguments in place for the NATIVE. Now `(assoc v i x)` and `(conj v x)` compile to a new instruction,
   `QSET`, in front of those moves: it reads v, i and x where they already are, and when v is a flat vector (or, for
   assoc with an int key, a flat map) that only this code holds and the slot or room is there, it writes in place and
   jumps past the moves and the call. Otherwise the moves and the call run as before, so errors, unwinding and the
   ownership verifier see the same code as before; `QSET` itself changes no ownership. Its fields are wholly fixed
   by the instructions it skips (`qset()` derives them, and thaw checks a frozen one against that). The C emitter
   ignores it (its NATIVE has its own shortcut). Rejected: a three-register `assoc` instruction, because its slow
   path would need the arguments in a row for the native, and a native that raises must find them in registers the
   unwinder knows. `sieve`: 448 -> 381 ms; `map` 186 -> 180. A constant x (a single LOADV that is all of x's
   code, right before the moves) moves behind the QSET, which holds it as an immediate (k>>16, flag 16384).
   The compiler also stopped moving values about: a `let` bound to a name's last use takes that name's register
   (copy propagation, so the inlined fn of `reduce` binds its parameters for free), and `(if x ...)` on a name's
   last use tests it in place. `sieve` 381 -> 352 ms (LuaJIT's interpreter, the same hour: 336).
   `QGET` does the same for `(get m i)` and `(get m i d)` on a flat map or vector with an int i: no copies of m and i
   (so no count up and down), no moves, no call. `(+ 1 x)` is an `ADDI` like `(+ x 1)`. `map` 180 -> 168 ms.
4. **`=` in compiled code (done).** `same()` sent a pointer compared with nil (or an int, keyword or boolean) to
   `eq_d`, though those equal only themselves (the interpreter's `IDEQ`): `(= l nil)` in `trees` made 2.6 million
   calls. `trees -c`: 133 -> 124 ms.
5. **Trees, map:** after an OCaml number exists. `map -c` is two `mfind`s per step (get, then assoc), about half the
   time; `trees -c` is the call, `rt_vec` and `freeobj`.
6. **OCaml measured (2026-12-03, OCaml 4.14.1, no flambda), alternating with Lunula, ms:**

   | | fib | loop | trees | map | sieve |
   |---|---|---|---|---|---|
   | C | 15 | 86 | 71 | 22 | 18 |
   | OCaml | 33 | 116 | 44 | 302 | 160 |
   | lunula -c | 40-58 | 109 | 122 | 133 | 171 |
   | lunula | 222 | 263 | 174 | 169 | 362 |
   | LuaJIT -joff | 294 | 439 | 363 | 69 | 338 |

   Compiled Lunula is at OCaml on loop and sieve, ahead on map, 1.2-1.7x behind on fib and 2.8x behind on trees. The
   interpreter beats LuaJIT's interpreter everywhere but map. So the gap that matters is `trees`, allocation: OCaml
   bumps a pointer into its minor heap and never touches the dead trees; Lunula mallocs each node from a pool and frees
   it by count. Next lever: the call, `rt_vec` and `freeobj` in `trees -c`; then the interpreter's map.

## Revision 14 (2026-12-03, branch kernel): the fast tier

Asked for inference to speed the language up. What it buys was measured first: in the C that `-c` writes for `fib`,
the arithmetic was already unboxed; the time went to the call (reloading the global, saving the position for the
interpreter, a frame, stack checks) and to testing the kind of each result. A hand-written frameless `fib` on raw ints
ran 4x faster (146 -> 36 ms).

1. **Inference.** For the protos of one compiled module: assume every function is "ints in, int out, asks nothing",
   and drop any whose code does something else (an op other than int arithmetic, compares, jumps, `quot`/`rem`/`mod`/
   `min`/`max`, calls by global name to functions still in the set, its own tail calls), or that reads a register
   no int was written to. Repeat until nothing drops. Earmuffs make this sound: a function that can ask must name an
   earmuffed parameter, call a function value or call a function outside the set, and each of those drops it.
2. **Fast code.** Each survivor is also written as `static i64 fzN(i64...)` on tagged ints, with no frames. A tail
   call to itself is a jump; other calls are direct C calls.
3. **Giving up is rerunning.** Fast code cannot ask, allocate or change anything, so on an overflow, a division by 0
   (or by -1, for the lowest int) or a deep stack it returns 1 (9 for the stack), every caller passes that up, and the
   function runs from its start the usual way. Running a pure computation twice cannot be seen, so errors, their
   messages and their kinds are the usual way's. This is the ruling that makes the tier invisible.
4. **Entry.** The usual code of a fast function tries the fast code at its start when every argument is an int and
   every global its fast code may reach still holds the function it was written against (a redefined callee turns it
   off; `tests/c.lun` checks). A usual-code call to a fast function does the same at the call site, checking the
   callee too, and keeps the result as an unboxed int. After a give-up an entry waits 2, 4, 8 ... entries before
   trying again; after a stack give-up, 2^20.
5. **Depth.** Fast code goes no deeper than the usual way could from where it starts (each level takes a frame and
   fewer than the module's largest register count), counted in an argument (a tail call does not count it, as it takes
   no frame the usual way), and no deeper than 4 MB of C stack, so a recursion too deep fails with `:depth` as before.
6. **`native` fixed.** `(native f)` for a defined function compiled nothing: its argument is a value, and only
   functions written inside the form got code. It now compiles the function's definition again with code (equal by
   content, so the global and everything equal to it keep working), with every user function it names.
7. **Not done:** floats, vectors and maps (`trees`, `map`, `sieve` are unchanged), and the interpreter, which gets
   nothing from this. `LN_NOFAST=1` turns the tier off; `tests/fast.lun` and `tests/fast.py` compare it with the
   interpreter and with the compiled code without it.

Measured (`bench/compare`, ms, best of 5): `-c` fib 152 -> 40 (C 16), loop 115 -> 109, a loop calling a small int
helper (the whole loop fast) 17.3 -> 4.3, a loop over a vector calling it (only the helper fast) 7.9 -> 5.4,
a recursion 40,000 deep 3.2 -> 1.2. Every way gives up at the same depth (131,062 levels from a top-level test, with
clang and with gcc; gcc turns `(+ 1 (down (- n 1)))` into a loop, which is why the depth is an argument). A recursion too deep, which fails, costs one fast attempt more.

## Revision 13 (2026-12-03, branch kernel): implicit arguments

The user proposed (2026-12-03) that names in asterisks be arguments "you don't have to write in each call", as a
shorthand that keeps things simple: `(defn draw [n] ... *seed* ...)`, `(defn play [] (draw 6))`,
`(defn main [] (with [*seed* 42] (play)))`. Approved design, as built:

- **What it is.** A name `*x*` (earmuffs, more than the two stars) that a `defn` uses free, or that a function it
  calls needs, becomes a leading parameter of that function, the needed names sorted. Each call to it is compiled
  with those names inserted after the head, taken from the caller's scope. So it is lexical: a plain argument the
  compiler writes, never a dynamic binding. Nothing changes at run time (rule 1: values and names stay as they are).
- **Binding.** `(with [*x* v ...] body)` is `let`. A `fn` parameter may be an earmuff name. `def` of one is an error.
- **Inference.** `imp_def` analyses the body in probe mode from the empty set until the set stops changing (a free
  earmuff is recorded, not an error; mutual recursion settles in two rounds). Each macro in the body is expanded
  once (`mx[]`), so a macro with effects (deftest, is) runs once. The compiled def records which globals it used
  and what each needed (`gl[g].uses`).
- **Redefinition.** When a function's set changes, every def whose recorded assumption no longer holds is compiled
  again from its form (`imp_cascade`, at the end of the top-level eval), until nothing changes.
- **Values.** A function with implicit names, named as a value (`(map draw xs)`), is wrapped:
  `(fn [& a] (apply (%gref draw) *seed* a))`, so it keeps the names of the place it was named.
- **The host.** It calls main giving `*io*` when main needs it; a main that needs another name is an error that says
  to bind it inside. `test/main` likewise. `(%implicits 'f)` and `(%global-raw 'f)` let std/test call a deftest or a
  fixture by name and give it the runner's `*io*`.
- **io is `*io*`.** Step 5's `(println io x)` is undone: `(println x)`, `(slurp p)`, `(rand)`, the `time` and `dbg`
  macros, and plain wrappers for every host question (`write`, `read-file`, `getenv`, `now`, `exit`, `stat`,
  `list-dir`, `mkdir`, `rm`, `rename`, `cwd`, `sleep`, `sh`, `read-line`, `read-stdin`, `command-line-args`, ...).
  `with-out-str` is back, as `(output-of (fn [*io*] body))`; `output-of` keeps both arities. std functions drop their
  io parameter; `deftest` takes no `[io]`; the `:io` fixture marker is gone (a fixture named by a defn is given
  `*io*`). A test answers I/O with `(with [*io* fake] ...)` where it used `(answer (run (fn [io] ...)) fake)`.
- `(doc f)` ends with `passed for you: *io*`; its arity counts the written arguments only.
- Embedding: a function with implicit names takes them first, so C passes `ln_io()` to a main that prints.
- Kept straight: an arity error counts only the written arguments; a local shadowing such a global is not given
  anything; a function redefined as a non-function (a value, a macro) drops its names and its callers are compiled
  again; multi-arity, docstrings and destructured parameters take the names first. Macro expansions are kept by form
  for good, so a caller compiled again is the same code. Clojure's `*out*`, `*err*`, `*in*`,
  `*command-line-args*`... say what to use instead. `ln_call_global(name, args, n, &out)` gives a global the host's
  `*io*` when it takes it. A `-c` program's `(command-line-args)` were never set (since step 5): fixed.
- Not done: a `with-state` over earmuffs (a get/set question bound to a name, with `swap!`/`reset!`/`deref` over
  it) waits for step 6, when refs go.

## Revision 12 (2026-12-03, branch kernel): one kernel: run, raise, and a host that answers

Approved by the user (2026-12-03), to be built in this order, each step a green commit:

1. **run is sound.** A run's question goes straight to its run's frame (no passing through inner runs). A new run's
   depth is one more than the deepest run around it (the count could collide: a paused run resumed with fewer runs
   around it, which then started a run, took its own outer question). The depth lives in the run's handler frame
   (`aux`, set by `%mark-run`); freezing keeps it, while plain handler ids are written canonically.
2. **Three outcomes.** `(r done ask failed)`: `(failed e)` when the program stopped with an error; `failed` may be left
   out, and then the error is raised where r was called (it passes on). `failed` gets only e: to recover, go back to an
   earlier r (every question gave one) and answer differently.
3. **Errors.** Failures you plan for are questions (a parser takes a `fail` question). `raise` and bugs (dividing by
   zero) stop the program. `try` is a macro over run: `(try body (catch e x))` is
   `((run (fn [_] body)) identity nil (fn [e] x))`. No `finally`: nothing is hidden that needs cleaning up, and the host
   cleans up what it lent when its run ends. Dropping k is dropping a value.
4. **Speed (rule 3).** Done as a shortcut the loops in lib/kernel opt into: a loop that would answer every later
   question the same way and resume k at once answers with `(k (%in-place answer g state))` (or `%in-place-each answer
   f` with no state). The run's frame then keeps `[g state]` where its clause was, and each later question is answered
   on the spot as a plain clause (no capture): `(g state args)` gives `[answer state']`, kept by the clause's return
   (`ipu_code`, an UNM frame that stores the state). It runs outside the program (the UNM frame masks it), so its errors
   and questions skip the program, as they would from the loop. At the end the run gives `#%in-place-done [v state]`.
   `LN_NOINPLACE=1` turns it off, and tests/kernel_fuzz.py compares the two on random programs over answer, with-state,
   yields, all-results, try and raise (and -O). A k is never changed: the mode is set on the resumed copy. ns per
   question, built-in vs over run: answered 8 vs 48-52; state get+put 86 vs 148; generator step 46 vs 76. Still slow:
   making a run (raise+catch through a run 27 vs 124: `try` itself stays the built-in, the same thing in place), and
   loops written by hand, which capture k at every question.
5. **The host is a run.** `main` (a file's top level) gets one question, `io`: `(io :print "hi")`, `(io :read path)`.
   Only code holding io can print or touch files; a function's arguments show what it can do; anything without a
   question is pure. The host is `((run main) exit answer-io report)`.
   **Done as:** `io` is one native function, `(io :write s)`, `(io :read-file p)`, keyed by its first argument; the
   ops are the old host table (write, write-err, read-file, write-file, append-file, now, exit, getenv, env, cwd, stat,
   lstat, list-dir, mkdir, rm, rename, read-line, read-stdin, sleep, tty?, self-exe, random, sh) plus args (what
   follows the script), clock, http-serve and chdir; none is a global any more. A file is its definitions; then the
   host calls `(main io)` if it defines main (also in a `-c` binary). The REPL, `-e`, `-` (code on stdin), `--nrepl` and
   `ln_eval` are the host typing: `io` is in scope there, compiled as a constant (`cur_io`), and `(%eval-io form io2)`
   evaluates with another (the notebook gives each cell an io that also keeps the files it reads). So "the host is a
   run" is the model, not the mechanism: the host answers io natively, as a function, and a run can stand in for it
   (`(answer (run f) fake)`, `output-of`). Rulings:
   - Prelude printing takes io first: `(println io x)`, print, pr, prn, printf, pprint, eprintln; `(slurp io p)`,
     `(spit io p x)`; rand, rand-int, rand-nth and shuffle take io; the `time` and `dbg` macros take io.
   - `with-out-str` is gone: `(output-of f)` runs `(f io)` with an io that keeps `:write`, and gives the string;
     `(output-of io f)` passes other questions on to io. Both answer in place.
   - `answer`, `with-state`, `yields`, `all-results` moved into the prelude (lib/kernel is gone).
   - `:http-serve port handler state`: the handler is `(fn [state request] [[status type body] state'])`, so a
     server keeps its state without a ref (the notebook's live mode does).
   - `test` (the judge's form) keeps its log; `(test-summary io)` prints it.
   - Test suites print in `(defn main [io] ...)`; failures raise. The fuzzers run their programs on stdin (`lunula -`),
     where io is in scope.
   - ln_defop answers `(io :name ...)`; `ln_io()` gives the host's io for `ln_call(main, &io)`.
   - Found on the way: compiled code (`-c`) refers to symbols by intern order, so boot must intern the same names in
     every build (http-serve and chdir are interned in the AOT runtime too, with no answer). Nothing checked it: a
     mismatch silently turned `{:a 4}` into `{:init 4}`.
   - A library has no io: `import` compiles a file with io out of scope even from the REPL, `-e` or a notebook cell, so
     its code takes io from its caller. `-` (stdin) does give any file io: it is the REPL, typed from a file.
   - io cannot be frozen (freeze refuses it): a thawed program is handed io again by whoever resumes it. A frozen
     function that named io in the REPL thaws to an error, as io is no global.
   - An error from the host (a missing file) is raised inside the program, where a `try` around the question sees it.
     `output-of io f` does the same for what it passes on (answers are `[ok value]`, unpacked in the program), so f
     behaves alike under the host's io and under output-of's. `answer`'s function is the answerer's own code: an error
     there goes to whoever called answer (tests/kernel.lun checks both).
   - Outcomes for the rest of `eff[]`: `owned` reveals sharing (against rule 3) and goes private in step 6; `gensym`
     stays (macros, at expansion); `import`, `native`, `defc` and `eval` are loading code, the host's business, as are
     `%here` and `%argv` (constants of the program); `%clock` stays private for benchmarks, which use `(io :clock)` when
     they can; `%out-begin`/`%out-end` are the host capturing its own `:write` (notebook, nREPL); the rest are internal
     to the prelude, the world and freeze, and go or stay with them in step 6.
   - std library (lib/std, tests/std): every function that needs the outside takes io first (fs, process, http, json's
     read-file/write-file, time's now/since, test's main and run-tests); pure ones do not. `(deftest name [io] ...)`
     gets the runner's io, `:io` marks a fixture as `(f io run)`, and a test's output is captured with `output-of`.
     `fs/relativize` is pure and refuses to mix an absolute and a relative path.
   - Benchmarks and bench/compare print from main.
6. **Removed:** user `defop`/`handle` (internal as `%`), refs and the world, `alone`, purity checks, `finally`. Also
   going, as they were built on user handlers: `+` asking `arith`, `branch`, unknown values; host ops in lunula.h become
   io questions; `with-out-str`, `--test`, `--judge` and std functions are redone over io.
   **6.1 done as:** arithmetic and comparisons on what is not a number raise `:type`, and `if` never asks `branch`;
   `unknown`, `trace`, `staged`, `stage` and `grad` (dual numbers over `arith`) are gone, with bench/grad.lun. T_EXPR
   stays only for the PEG's later values (`%later-form`). The VM lost ARET/ABR and the ask paths in ADD..JNEQI and in
   native calls. Found on the way: tests/kernel_fuzz.py had been running nothing since step 5 (`%show` was not
   defined, and all three runs failed alike); it now defines it and fails unless every program printed.
   **6.2 done as:** std/test, the notebook and the prelude's `test` moved off refs first: deftest and use-fixtures
   define globals (a registry std/test reads back with eval), assertions report to an implicit `*test-run*` state the
   runner binds, a fixture may give tests names (`(run {'*server* s})`), and the notebook keeps its files and verdicts
   in a `*nb*` state. The prelude's `(test a b)` raises when they differ; `test-summary` is gone. Then refs, the
   world, `in-world`, `alone`, `image`/`restore-image` went in one commit, with OP_PUSHA. `deref`/`reset!`/`swap!` take
   a state only (:type otherwise, with a hint; `atom`, `ref`, `volatile!`, `alone`, `world` hint at what to use).
   **Ruling: what guards a cache.** `memoize` and `lazy` keep a value only when computing it asked nothing of the
   code around: no host operation (every impure native marks it) and no question answered by a handler below the
   marker depth `force` began at. `%quiet-begin`/`%quiet-end` keep that watermark per force on a small stack; a force
   left by an escape is noticed by depth (or by the C call it was in) and its watermark merged back. A question that
   a `with-state` inside the computation answers does not count, so a memoized search with its own table is kept.
   Then `defop` and `handle` became `%defop`/`%handle`: user code asks through runs (run, answer, yields,
   all-results, with-state) and earmuffed names; the guides teach those. Last, `finally` and `%protect` went, with
   OP_RERAISE and the finally path in unwind; cleanup is catch, do it, raise again.
7. Docs rewritten last.
   **Done as:** the tour's chapters 9-13 became implicit names and `*io*`, runs, `with-state`, memoize/lazy, and paused
   programs (the continuation-keyed tables of the old handler chapter, over a run); the special forms are six. Found on
   the way: web/repl.c gave cells no `*io*`, and forcing one lazy prelude definition inside another (each probed for
   implicits) overflowed the browser's stack, so the page boots eagerly; `(try ... (finally ...))` freed the form it
   borrowed before raising (a double free, under ASan in the tour's session). `swap!` on a state copies a flat value
   once per update (the state and the update both hold it); moving the value out for the update, with the old value
   put back on an error as refs' swap! did, is open. A `swap!` costs about 285 ns against 20 ns for a call (1M of each, measured), so the docs say so.
   The cache guard's table of forces under way grows as needed (it had a fixed 256, past which a memoized recursion
   lost its cache and went exponential), is trimmed where an error lands and where a question cuts frames into a
   continuation (stale entries had piled up under a long-lived `try`), and gives each force a fresh id, so a force
   resumed from a kept continuation finds no entry and keeps nothing, without spoiling the force around it.

## Revision 11 (2026-12-03, branch kernel): three rules and a kernel over `run` (prototype)

The user's rules (restated 2026-12-03):

1. **Nothing changes.** A name keeps its value and a value stays as it is.
2. **To do anything else, ask.** A program that wants to print, fail or remember something stops and asks. The code
   that ran it answers.
3. **Speed is invisible.** The language may take shortcuts, but you can never tell from the results.

Kernel aimed at: `quote if let fn def defmacro` plus `run`. Handlers, `try`, state, generators and search are short
functions over `run`; refs and streams could be libraries; eager by default. No backwards compatibility is kept (no
migration hints or tools); error hints are written for someone coming from Clojure or Scheme.

**Phase 1 (done, then replaced): `run` over a catch-all.** `(run f)` gave `[:done v]` or `[:ask op args k]`, over a
catch-all clause `(%any [op args] k ...)` that saw every `defop`. Removed: see phase 3. What it taught, kept:
- A run loop must forward, abandon and fail with care to match the built-in `handle` (found by rewriting every
  `handle` in the effects fuzzer into a loop over `run`): `(k (%fail-in e))` raises e where the question was asked (a
  forwarded question nobody answers, so a try around it sees it); `(k (%fail-out e))` raises it there as a failed
  answer: only finally blocks inside k run, and the first try that may catch it is outside k. Giving up on k is
  answering it with `%fail-out` of a fresh token and catching that outside, so k's finally blocks run. With these the
  old run matched the oracle on seeds 1-24 but one (seed 11 #88, nested handlers where an outer clause fails while an
  inner loop is forwarding).

**Phase 3 (done): a run's question is a parameter; r is a function of two.** (user, 2026-12-03)
- `(run f)` calls `(f q)`, where `q` asks this run's question, and returns `r`. `(r done ask)` is `(done v)` if f
  finished with v, or `(ask k args...)` if f called `(q args...)`; `(k answer)` carries on and gives the next r. There
  are no tags to check, and no value f returns can pass for a question.
- Each run has exactly one question, so the answering code knows which it was: for two kinds, nest two runs or say which
  in the first argument. No `defop` and no global `ask` are needed for this.
- A question is lexical: q belongs to its run. Asked inside an inner run it passes through untouched, and asked after
  its run has finished it raises :unhandled ("asked outside the run that gave it").
- How (prelude): a run's question is named by how many runs are around it (`%run-level`), not by a fresh id: the
  first try used a counter, and two runs of the same f were not `=` (rule 1). `q` is
  `(fn [& args] (%question level args))`; the run is a `handle` of the internal op `%question` whose clause answers its
  own level with `(fn [done ask] (apply ask k args))` and passes others outward (`%pass`). A q kept after its run ends
  asks whichever run is at that depth, or raises where there is none. (Changed 2026-12-04: a run's label is fresh, like a
  cell's, and paused programs compare with labels matched up, so rule 1 holds and a stale q always raises :unhandled.) The catch-all clause (`%any`) is gone.
- Freezing a continuation writes handler ids as their order of appearance, and thawing gives them fresh ids, so the
  bytes of two equal paused runs are equal (they carried a global counter before).
- `%fail-in`/`%fail-out` make the failing answers: tags no reader can write (`#%fail in`), so a legitimate answer is never
  mistaken for one (tested: an answer tagged `'%raise-out` comes back as itself).
- `(apply f args)` in tail position is now a tail call (APPLY with b=1 ends the block like TCALL; compiled code leaves to
  the interpreter there). Without it every answer through `(apply ask k args)` used stack.
- `lib/kernel`: `answer`, `abandon`, `try*`, `with-state` (one question: `(st)` reads, `(st v)` writes), `yields`,
  `all-results` (`(choose [])` gives up). tests/kernel.lun includes the user's game search (`winner`). `try*` and
  `(choose [])` abandon k, so finally blocks run.
- Not covered by a differential fuzzer any more: the effects fuzzer's run mode rewrote dynamic `handle`s, which a lexical
  question cannot express. tests/kernel.lun is hand-written.
- Cost, ns per step (bench/kernel.lun), built-in vs over run: op answered 10 vs 146 (most of it is capturing and
  resuming k: a built-in handle that resumes k in the same program costs 126 against run's 145); state 82 vs 336; raise+catch 27 vs
  166; generator step 48 vs 343; 8 queens 9.6 ms. Rule 3 needs the compiler to answer such loops in place.
- Also removed for having no Clojure or Scheme reader: the `&x` reader form and its errors.

**Phase 2 (done): one way to repeat.** `loop` and `recur` are :syntax errors whose hint shows the idiom
`((fn again [i acc] ... (again (+ i 1) acc2)) 0 [])`. Special forms: `quote if let fn def defmacro defop handle`.
- A named fn whose body mentions its name is analysed as a loop over its parameters, and a call to its own name in tail
  position (unshadowed, same count) becomes a jump. A `defn`'s name stays the global inside its body (tried the
  other way: `(def fib (memoize fib))` then recursed without the cache), so its tail self call is a tail call through
  the global, not a jump.
- `((fn name [params] body) args)` whose name is only called in tail position compiles to a plain loop with no closure:
  tried, and undone if the name is used any other way (a stack of names per function; the loop is matched by its form,
  so a loop in an argument cannot take the slot). Not inside a body the optimiser copied in (`f->depth`), where literals
  are analysed in other scopes. Speed: equal to the old loop (24 vs 24 ns per entry in a small inner loop, was 59 with a
  closure); bench/compare loop, sieve, map, trees within noise of main.
- Internally the prelude keeps `%loop`/`%recur` (the compiler's loop node; `%fn-arities` uses it per arity); user code,
  std, tools, tests, benches, aoc, fuzzers and docs were converted.
- Fixed on the way (pre-existing on main): compiled code entered mid-function (a loop head) skipped the stack checks, so
  deep non-tail recursion inside a loop wrote past the frame stack in `tests/native`; such entries now check and raise.

## Revision 10 (2026-12-03, branch simple-names): names never change

The user worried that Lunula had drifted toward easy, not simple, and named the overlap of locals, in-out parameters
and refs. Four ways to change something (local `set!`, `&x`, refs, redefining globals) each had their own exceptions,
and one was a silent trap: `(let [n 0] (map (fn [x] (set! n (+ n x))) xs) n)` gave 0 while the same code with `doseq`
gave the sum, because a fn copies what it names and a macro's loop does not. Nothing bought speed: in-place updates come
from reference counting, so 3M `conj`s took 51 ms with loop/recur, 42 ms with `set!` and 94 ms through a `&v` helper; a
nested update with `update` matched the place form (52 vs 50 ms for 800k). The ruling, one rule per idea:

1. **Values never change. Names never change.** `let` binds, `loop`/`recur` rebinds the loop's names. `set!` and `&x`
   (call site and parameter) are :syntax errors whose message says what to write instead. Special forms 12 -> 10:
   `quote if let fn loop recur def defmacro defop handle`. A fn keeps the values its names had, which is now just a
   closure: the copy rule, the handle-body exception and the `:changes`-style caveats are gone from the docs.
2. **Shared, changing state lives only in refs.** Refs of the global world are now reclaimed: `ref` registers its one
   ref object per cell (a weak table), freeing that object queues the cell, and the next `ref` drops queued cells from
   the world (never during a free; a thawed or forged duplicate, or a ref whose number was reused after `restore!`, never
   drops a live cell). A ref reachable from a deep handler's continuations (a memo table keyed by `k`) is a cycle that
   refcounting cannot free: such searches run in `(alone (fn [] ...))`, a world freed as a unit. `swap!` costs ~150 ns
   through a closure against ~2 ns for a loop variable: refs are for state that is really shared.
3. **What stays inside.** `in-world` keeps its world in a handler variable assigned from its clauses: the prelude-only
   `%set!` (rejected outside `booting`), so the box/WITH machinery and `anset` remain for it alone. A state-passing
   rewrite would make every ref operation a k-resuming clause, which cannot cross a host call (eval, natives' callbacks).
4. **Rewritten:** std (base64, cli, test), the notebook parser (a state map; its pages are byte-identical), the test
   suites (`is` now raises at the first failure rather than counting in a global), `tests/vars.lun` and `vars.py`
   deleted (they tested assignment), the effects/table/native generators rebind instead, the guides and chapters 3, 4,
   9, 10 and 19 of the tour.
5. **Fixed, pre-existing (main has it too):** an abort whose `finally` performs an op, when that op's k is resumed
   elsewhere, used to re-deliver the abort to whatever handler sat at the same *distance* below the try (so
   `(handle (handle (try (ask 0) (finally (tell 0))) (tell [x] k (handle (k 0) (ask [x] 1)))) (ask [x] k 6))` gave 1,
   not 6). Each `handle` frame now carries a fresh id in its aux (copies made by resuming a k keep it, as the oracle in
   tests/effects.py does); the finally keeps the target's id and RERAISE finds that handler on the stack. If it has
   returned, the abort raises `:gone`. Errors (not aborts) still use the relative floor. Effects seeds 3-47 pass. Known limit: ids restart in each process, so a thawed k
   whose finally is mid-abort to a handler outside it could match an unrelated live handler instead of raising :gone.
   Also: `apply` now spreads any number of arguments into natives and rest parameters (it stopped at 200, which broke
   `(apply str ...)` in the notebook tool on cells with many tokens).
6. **Done after:** the in-out call path is gone (`CALLIO`, `Proto.io`, `Node.out`, their verifier, emitter and freeze
   cases; the `&x` reader form stays so that `&x` still gets its :syntax hint). Bytecode for ordinary functions is
   unchanged. `tests/run.sh` now fails when a backgrounded fuzzer fails (a bare `wait` returned 0, which hid native-code
   mismatches during this change). **Next:** `let`/`loop` could become macros over `fn` (they stay forms for speed and
   error positions); `update-in` is ~5x `update` (closures per level); `swap!` goes through two prelude calls.

## Revision 9 (2026-12-03): a faster interpreter

The user asked for more speed after the comparison table. Measured with bench/compare (ms, interpreter; before -> after):
fib 215 -> 229 (noise: calls were already lean), loop 440 -> 265, trees 220 -> 191, map 240 -> 218, sieve 620 -> 440;
-c sieve 418 -> 230. reduce 9 -> 6 ns per element, map 29 -> 17, filter 39 -> 20, (map str v) 143 -> 45.

1. **Hot natives have fast paths inside NATIVE**, chosen by an id in `fl>>8` (assoc, conj, mod, quot, rem): assoc and
   conj on a vector nothing else holds change it in place; integer mod/quot/rem compute inline. Anything else takes the
   call. The C emitter inlines the vector paths too. Map paths were tried and dropped: inlining mput slowed every native.
2. **recur writes loop variables directly** when no later instruction reads the variable, instead of temp + MOV.
3. **Fewer instructions:** NTHI (nth with a constant index, the shape destructuring makes); JNEQI against nil, true and
   false (b bit 2); `=` with nil, a boolean, a keyword or an integer is identity, with no call.
4. **Loops test at the bottom.** Compare-and-jump instructions have an invert bit (c bit 4 for JNLT/JNLE/JNEQ, b bit 4
   for the immediate forms; ABR honours it when an ask answers the test). When a loop's body is `(if test ...)` on plain
   variables or constants, each recur emits the test inverted, jumping into the body, then a JMP to the head for the
   exit: one dispatch fewer per iteration.
5. **The prelude's sequence functions loop directly** (map filter remove keep into mapcat sum frequencies) instead of
   reduce with a closure. map, mapv and mapcat take several collections.
6. Functions are 64-byte aligned (-falign-functions=64): layout alone moved the sieve by 10% between builds.
7. **Multi-arity `fn`/`defn`** (user asked): `fnform` hands `([params] body ...)` clauses to the prelude's
   `%fn-arities`, which writes one `(fn name [%argc %a0 .. %a(m-1) & %rest] ...)` (m: the most fixed parameters of any
   arity; `& %rest` only when one arity is variadic) choosing by `%argc`, each arity's body a `loop` over its own
   parameters so `recur` stays in it. The first parameter being `%argc` marks the fn (`Fc.multi`) and its Proto gets
   sig -2, so every call takes `enter_slow`, which shifts the arguments up, puts the count in `%argc`, pads missing
   slots with nil and gathers arguments past m into `%rest`. No vector is made for a fixed arity. sig is frozen and
   digested already, so freeze, digests and -c needed nothing new. ~19 ns a call against ~10 ns for a one-arity fn
   (it was ~72 when the arguments went through a rest vector). Two arities of one count, or two variadic ones, are a
   :syntax error; no matching arity raises :arity naming the function (`defn` names multi-arity fns).
8. LN_DIS=1 lists bytecode. perf is not allowed on this machine; gprof works with gcc -pg.

Next: a GET fast path for vectors; per-call overhead in -c output (the `at` save before every call); hash-map inserts
are bound by cache misses (keys hash to random slots), which a different int hash cannot fix while maps keep their
sorted-by-hash layout.

## Revision 8 (2026-12-02): batteries, sets, startup

The user asked for a batteries-included language (babashka, clove and Janet's spork as references) with better
tooling, a real set type, Clojure's comparator and threading forms, and speed comparisons.

1. **Sets are their own type** (a map with flag 1, each member its own value). See the Open list item 6 below.
2. **The operating system is host ops**, never bare natives: getenv env cwd sh stat list-dir mkdir rm rename read-line
   read-stdin write-err sleep random tty? exit (and read-file write-file append-file). An embedding app answers or
   refuses each; a handler can answer any of them in a test (random, sh, now). `sh` takes an argv vector, no shell.
   `exit` inside an nREPL or notebook server raises instead. `%http-serve` exists only in the command-line binary.
3. **Core gaps go in the prelude; libraries load on demand.** Strings are `str/...` (clojure.string's usual alias),
   because core `replace` means something else; most are C natives. Math (floor ceil round int pow exp log trig).
   Printing (pr prn print printf eprintln pprint), control macros (if-let when-let doseq dotimes case condp time dbg
   with-out-str), the common sequence functions. All eager, as before.
4. **The standard library is compiled in.** lib/std/*.lun becomes std.h at build time; `(import "std/NAME" :as x)`
   resolves it from anywhere, in -c programs and in the tour. `lunula --test` is std/test's `main`.
5. **Startup: the prelude compiles on first use.** A top-level defn/defmacro in the prelude is kept as a form and
   compiled when gfind first resolves its name. Startup 4.7 -> 1.2 ms (the prelude itself 3.5 -> 0.5 ms); run time
   unchanged [M]. LN_EAGER=1 loads eagerly.
6. **Speed against other languages** is in bench/compare/README.md. (The assoc fast path is in Revision 9.)
7. **External review fixes**: immortal() could wrap its 32-bit count; conj/hash-map argument slots on error;
   eval_src leaks on error; thaw now checks operands b, c and call windows; sort's scratch buffer; nREPL bencode
   integers; clojure.core/ stripping inside strings; embedding API releases refused inputs. Open from the review:
   thaw does not yet run the ownership verifier on untrusted code; one VM per process (an ln_vm context);
   macOS paths (/proc/self/exe, st_mtim).
8. **What writing the libraries and the guides turned up**, fixed: map patterns take Clojure's `:keys :strs :or :as`
   (other map patterns stay key first) and vector patterns `:as`; `and` returns the first false value, not `false`
   (a comparison first keeps the old, faster expansion: a temporary cost 45% in a tight loop); `range` takes start,
   end and step; `nth` and `update-in` take Clojure's extra arguments; `defn` takes a docstring and `doc` describes
   special forms; strings are sequences of one-character strings to `entries` (so map, filter, vec, frequencies),
   while `count` stays bytes; `(catch Exception e ...)` ignores the class; reader escapes \u \x \r \0 \e;
   `*command-line-args*`; `byte`; `lstat`; `%http-serve` gives the handler {:method :target :headers :body} and
   takes response headers; `core/NAME` reaches a built-in that a library shadows; an import's later definitions can
   be named early, as in a file. New natives are closed names, so `byte`, `double` and `log` can no longer be
   user definitions (the tour and a test renamed theirs). Open: `apply` caps at about 200 arguments (it needs a heap
   path for natives); `-e` printing past a NUL is fixed.

## Revision 7 (2026-12-02): one rule for variables, the world, freezing, fewer forms, tools, libraries

1. **One rule for variables.** A fn copies what it names when it is made; assigning a captured variable changes only that call's
   copy, loaded at entry and never written back. A function never changes: `(&f ...)` on a function is a compile error. Gone:
   the `self` call path, `CALLV`/`SCAP`/`RETU`/`CAPT`, `Proto.upd`, the `:changes` error and the top-level rewrite. Still shared:
   `let`, `loop`, and the bodies and clauses of `handle` (they are not fns). The one exception left: a handle whose clause resumes k
   cannot have its body assign outer variables. In-out `&x` parameters stay. No interpreter regression [M].
2. **Refs live in one value, the world.** `#world [stamp next {n value}]`, `#ref [stamp n]`. `ref`, `@r`/`deref`, `reset!`, `swap!`,
   `(world)`, `(restore! w)`, `(in-world w f)` -> `[result world]`, `(empty-world)`. With no `in-world` in reach the world is a C
   global (fast path: one `findop` probe); inside one, a handler holds it in a variable, so a search that resumes k twice forks it.
   A new empty world takes a new stamp, so a ref never reads a cell of a world it was not made in (`:ref` error). `alone` runs its
   function in a fresh world: memoized and lazy code can use private refs. `swap!` with a built-in updates the cell in place and
   puts the old value back if it raises. Cells are never reclaimed: a scoped world is the unit of reclamation. Measured: `@r` ~27 ns,
   `swap! inc` ~120 ns, `(swap! v conj i)` ~160 ns with no copies, `set!` on a local ~5 ns. Paused-program equality ignores the
   global world.
3. **Freeze and thaw.** Any value to bytes and back: data, functions (bytecode + names of globals + the values they copied:
   capture by value is what makes this whole), lazy/memo cells, worlds, and paused programs (frames as proto + offset; handler labels
   renewed). Shared parts stay shared. Thawed code whose digest matches live code is that code (so thawing again costs nothing).
   `(image)`/`(restore-image b)` carry the program's own globals and ops and its world; `write-file` joins `read-file` as a host op.
   Bytes carry a checksum and a build stamp (opcode table), so bytes from another build are refused; thaw checks structure (bounds, kinds, jumps, immediates) but bytes are code: thaw only what you trust.
   Fuzzed: 6,400 mutated images under ASan, no crash in thaw.
4. **Special forms 15 -> 12**: quote if let fn loop recur def defmacro defop set! & handle. `quasiquote` and `do` are macros (a
   `let` with no bindings is not a scope, so defs in a top-level do stay top level); `try` is a macro over `handle`, which takes
   `(raise [pattern] answer)` clauses (catch only: they cannot resume) and one `(finally ...)`. Honestly: for try this is a
   cut of the surface, not the compiler. `handle` with raise/finally clauses rewrites to an internal `%try` node, which still compiles
   to the old catch frames, because errors from built-ins unwind in C rather than performing an op. Making raise a real op (resumable
   errors) is the next step if wanted. Run time unchanged [M]: static.lun median 474 ms against 488 before over 15 runs, trees
   248 against 253. Startup 2.7 -> 3.3 ms (more prelude). **Kept on purpose:** `let` is not `((fn [x] body) v)` and `loop` is not a named fn, because a fn
   copies the variables it names and let/loop bodies share them: the variable rule is exactly the difference. Dropping loop/recur
   would mean loops could no longer assign outer variables (state goes through loop variables), plus a self-tail-call-to-jump pass.
   That is a language decision, left open.
5. **Tools.** Errors print the message and kind, the source line, and a hint (did-you-mean by edit distance, common names from
   other Lisps, advice for unhandled ops, nil arithmetic, depth, the variable rule). `lunula --nrepl [port]`: bencode nREPL
   (clone, describe, eval, load-file, completions, info, lookup, interrupt, ls-sessions, close), writes .nrepl-port, answers the
   Clojure probes Conjure sends; editors/nvim registers the lunula filetype with Conjure's Clojure client and has it start the
   server. `(test expr expected)` and `lunula --judge file [--accept]` fill in and correct expected values (`file.tested`);
   :LunulaJudge / :LunulaJudgeAccept. `lunula --notebook` (tools/notebook.lun, written in Lunula): clerk-like notebooks from .lun files, static pages with a live engine,
   and `--serve` with reload. `macroexpand-1`, `macroexpand`, `doc`. `make install` (PREFIX, default ~/.local).
6. **Libraries.** `(import "lib.lun" :as m :sha256 "...")`: a file runs once per (content, prefix); its top-level names get the
   prefix `m/` (also inside quasiquote, not inside quote); paths are relative to the importing file; `:sha256` pins content
   (`lunula --sha256 file`). No registry and no version solving: two versions are two contents under two prefixes. Next: fetching
   by URL as a host op (so embedders decide), a lock file written by a tool, and private names.
7. **Open.** loop/recur (above). `{:keys [a b]}` binds nil silently; `##-Inf` prints but does not read; `#fn` does not print
   readably; sets are maps; maps print in hash order. Execution of damaged thawed code can still crash.

## Revision 6 (2026-12-02): native code, content identity, C interop, the tour

Built: a bytecode-to-C emitter, `native`, `lunula -c`, `digest`, `defc`, a WebAssembly build and a live tour (docs/).

1. **Native code.** One C function per proto. Ints and doubles live in unboxed C locals; blocks are versioned on the kinds of
   their registers (at most 4 versions per edge, past 80 the function falls back to one generic version). Anything the emitter does
   not handle leaves to the interpreter at that instruction (`leave`), so compiled and interpreted runs agree; `tests/native.py`
   checks that on generated programs, `tests/native.lun` holds the corners. Functions with try/handle frames or in-out parameters
   stay interpreted. Measured, whole process: fib 32 57 -> 38 ms (C -O2: 6), sieve 143 -> 74, trees 250 -> 142, static 511 -> 107;
   vec-alias got no faster (249 -> 265). Derivative of huber: staged 59 ns, `(native (staged ...))` 44 ns.
2. **Identity is content.** `digest` = SHA-256 of canonical bytecode and constants; functions and paused programs compare and hash
   by it plus what they capture. Globals enter by name. Paused programs have no digest. Native code attaches to protos by digest;
   built libraries are cached by the SHA-256 of their C text, compiler and flags (`LN_CACHE`).
3. **C interop.** `defc` (a macro, not a form) parses prototypes with a PEG and writes wrappers; numbers, bools, strings, numeric
   arrays and out-pointers map; structs by value and callbacks are refused. A prototype and its definition may both appear.
   `-c` programs link defc code statically and need no compiler at run time.
4. **WebAssembly.** `web/repl.c` + `make web/lunula.js` (emscripten; `LN_NOCC` stubs out the compiler, `LN_DEEP`/`LN_PEGDEEP` cap
   recursion for the browser stack). `docs/build.py` runs every tour cell, bakes the outputs in and inlines the engine.
5. Fixed on the way: a heap bug writing `gl[gslot(x)]` across a realloc; interpreter state left stale when `try` caught an error from
   `eval`; analysis arenas and C source buffers leaked when `eval`, `native` or `defc` raised (now freed); PEG recursion depth now
   bounded separately. Mutation check of the emitter: of 11 mutants, 9 fail the tests (2 of them, `mod` sign and a dropped `dec`,
   only since tests/native.lun), a wrong tail-call kind only hangs until the timeout, and the `min`/`max` NaN guard turned out
   redundant (the plain ternary already agrees with the interpreter).
6. **Done (user asked).** Sets are their own type: a map whose flag says set, each member its own value, so they share the hash table, in-place updates and overlays. `#{}` reads, prints, freezes and digests as a set; `conj`/`disj`/`union`/`intersection`/`difference`/`subset?`; `(set? x)`, `(type x)` is `:set`, `map?` is false. `tests/run.sh`
   runs ASan with leak detection off; protos (code) are never freed, by design, so they show at exit.

## Revision 5 (2026-12-02): variables change, values don't

Built, in this order: assignment (`set!`, `while`, in-out `&x`), equality of functions and paused programs, code run alone, tracing.

1. **Variables.** Every local is assignable; a `fn` copies what it mentions; a `fn` that assigns a captured variable is itself a value
   that changes when called through its variable, so copying it forks it. `with`, `@` and `swap!` are gone. `try`/`handle` bodies act on
   the enclosing variables, except a body whose clause resumes `k`. Calling a changing function any other way raises `:changes`.
2. **Keys.** Two functions are equal when they are the same compiled code holding equal values; two paused programs when every frame is.
   Dead locals and captures do not count. Re-evaluated source, and the copies `lunula -O` makes, are different code.
   Reads of globals are not part of identity.
3. **Alone.** `(alone f)` calls f where no outer handler, host operation, outside variable or `def` can be reached.
   `memoize` and `lazy` keep only what was computed alone. A value is not kept if the cache gained a holder meanwhile, so no cycles.
   Changing a global empties every cache.
4. **Tracing.** Arithmetic and comparison on a non-number ask `(arith op args)`; a test of an `unknown` asks `(branch c)`.
   `trace`, `stage` and `grad` are prelude functions. Handlers see the compiler's forms: `(- x 5)` is `+ -5`, `>` is `<` swapped.
   A loop on an unknown test does not end; it raises `:depth`.

5. **PEGs.** `peg-match`, `peg-find`, `peg-find-all`, `peg-replace(-all)`; patterns are data in Janet's vocabulary. Matching is pure;
   functions in `(/ p f)` run as ordinary code once the match has succeeded, so they may ask. No `cmt`, positions are bytes, no regex.
6. **Tagged data and literals.** `#name form` makes a tagged value (`tagged`, `tag`, `untag`, `match` patterns); `#"..."` is a string
   without escapes; a map or tag inside a quote is data, not code.
7. **Contracts.** `(check shape v)`: shapes are data, maps are open, `[:=> [in…] out]` wraps a function and blames caller or function.
8. **Special forms are capped at 15**: quote quasiquote if do let fn loop recur def defmacro defop set! & handle try. A new one has to
   replace an old one. `alone`, `lazy`, `grad`, `check`, `while` and the rest are functions or prelude macros.

Cost against before this revision: fib, trees and sieve 1-4% slower, map 1%; a generator step 20 frames deep about 7% slower (open).
Not built from the brief: self-hosting, serialisation, parallel map, whole-program flow analysis to C, open double-dispatch generics.

## Revision 4 (2026-12-02): embedding, cheaper questions, user functions copied

- **Embedding**: `lunula.h` + `lunula.c` built with `-DLN_LIB`. The host answers ops, calls in, is called back, and raises. Only
  `ln_` names are exported; the header compiles as C++. One VM per process. Pausing is done in Lunula (a handler that returns `k`), so the API needs no
  coroutine calls. A clause that abandons frames containing a host function reports status 2 to it and carries on when it
  returns. `tests/embed.c` runs under ASan and checks live objects for callbacks, aborts, errors and pauses.
- **Plain answers** (a dedicated instruction, and one frame that is both return address and mask): 17-18 ns to 9-10, against 6.4-7.1 for a call. Gate (2x) met.
- **Later definitions** in the same source can be named early, so mutual recursion needs no dummy `def`. A name never defined is still a compile error.
  Definitions made by a macro are not seen early. Reading the whole source first also means a syntax error now stops it before anything runs.
- **`lunula -O file`** copies your own functions (plain parameters, up to 80 nodes, not recursive, each literal used at most
  twice) where they are called with a function literal. Such a function cannot be redefined afterwards, which is why it is a flag.
  A fold over 3M ints with a literal: 40 to 30 ms, whole process.
- Compared with the build before Revision 3: map updates 1.02x, overlay vectors 1.05x, sieve 0.98x and 1.12x in separate runs (layout noise), trees 1.05x, fib equal.
- Open: compiled forms are never freed, so a host that evaluates *source* repeatedly grows (a one-line pipeline: 640 bytes plus about 19 small objects each time). Calling functions does not.

## Revision 3 (2026-12-02): frames, questions, the rest

Where this conflicts with anything below, this wins. `tests/notes.lun` holds the author's examples as written; all pass.

**Built.** `with`, `defstate`, `@n`, `swap!`, `reset!`; `defop`, `handle`; `raise`, `try`, `catch`, `finally`; `k` (many uses);
`match`; `owned`; `#()`; vectors as functions; variadic `update`; `println`, `read-file`, `now` as ops the host answers;
library loops copied into call sites, and fused. Removed: `state`, `set-state!`, `update-state!`, `error`, `slurp`, `{:keys}`.

**Rulings**
- *A `with` name is a place, not a value.* Closures hold the frame's number, so no cycle can form. Used after the frame has gone: `{:error :gone}`.
- *`swap!` moves the value out*, in `with` and `defstate` alike, so it is in place. Arguments are evaluated first. If f raises, the place is empty and reading it raises `{:error :empty}` until `reset!`.
- *`k` includes its handler* (deep). Frames between question and handler are copied by each call of `k`; those outside are shared.
- *A clause runs where its handler is*: its questions and raises go outward and skip the paused frames. Closures from the paused code still reach their own `with` names.
- *A clause that names `k` but never uses it* throws the paused frames away at once, running `finally` (from Koka). No capture happens, so it is the cheap early exit. A `k` that is merely dropped runs nothing.
- `finally` runs on return, on raise and on such a clause; with two resumes it runs twice.
- *Errors are values.* Built-in ones are `{:error kind :message text}`.
- *`owned`* checks the outer object only. Constants (a literal string, a quoted list) are held by the program, so it raises on them.
- *Compile time has no host*: an op with no handler raises inside a macro.
- *Fusion*: `reduce` over `map`/`filter`/`remove`/`range` becomes one loop when every stage, and the fold, can do no more than raise a built-in error. Which of several failing stages reports is unspecified; whether anything raises is not. A stage that calls an op, a local function or a user function is left alone.
- Copied library functions (reduce map filter remove into keep mapcat sum range) cannot be redefined after first use. Redefining other globals works as before.

**How it works**
- *Ownership maps.* For each function, a forward pass over its bytecode derives which registers hold a reference before each
  instruction, on first need. Unwinding and capture read it, so the fast path pays nothing for error cleanup. The ASan build
  derives it for every function and aborts if paths disagree, a reference is overwritten, or one is left at exit. It caught a real inliner bug.
- `handle` and `try` are compiled as their own function taking the locals they mention as arguments, so last uses still move and bodies still update in place.
- Markers sit on the frame stack, linked. Looking up an op walks markers, not frames. `k` is a heap copy of frames and registers with relative positions; a sole-held `k` is moved back, a shared one copied.
- Natives must leave each argument valid, or set it to nil, when they raise.

**Measured** (ns, per step, `bench/effects.lun`, noisy machine)

| | ns | gate |
|---|---|---|
| function call | 6-7 | |
| op with a plain answer | 17-18 | 2x a call: **missed**, 2.4-2.9x |
| `swap!` in its own function / through a closure (call included) | 5 / 17-19 | |
| `try`, nothing raised | 10-11 | |
| raise + catch | 31-32 | 5x a call: met |
| `handle` + abort clause | 49-50 | |
| generator step | 50-55 | 10x a call: met |
| same, 20 frames deep | 300-330 | grows with depth; section 4's write-only-what-is-new is not built |
| 8 queens by choose/fail | 3.1 ms | |

Sum of odd squares below 1M as a pipeline: 100 ms before, about 25 ms now, the same as a hand-written loop.
Cost to older code, A/B: map updates 1.11x slower (58.5 vs 52.8 ms, over the 50 ms gate on a slower day), overlay vectors 1.07x, fib and trees within 2.5%.

**Tests.** `tests/effects.py` compares random effect programs with a machine whose stack is an immutable list (about half
run to completion). `tests/inline.py` compares pipelines with babashka, with names shadowed on purpose. Both run on both
builds and check for leaks or order. Planted bugs: 17 in effects, 5 real ones in the inliner. Two first escaped (relocating a mask inside a
resumed rest; a parameter hiding a library name) and now have tests; one is equivalent (an abort always meets its handler before a lower catch).

**Other languages.** Koka: frames hold `var`, copied per resumption (same); plain answers run in place (same); `finally` on
non-resuming clauses (adopted); reuse of a matched block for a same-size constructor (wanted, with the specialiser); declaring an op always-plain (`linear`),
which would let fusion cross it (wanted). Effekt: state between handler and question backtracks, outside is shared (same); it tracks
escape in types where we raise `:gone`. Herd: same value model, so a check on rule 1. Prism: the outside world is a recorded trace of operations;
since all our I/O is ops, replay is a handler (worth shipping as a library), and checked code has a content hash, which suits caching specialised copies.
Janet: one fiber mechanism with signal masks; its embedding story, a single C file and header, is the model for ours.

**Not done** (see Revision 4 for what since was). `^static`; native code; sealed generics; shapes;
a `discard` for a `k` decided against at run time; a raise at a paused question;
macros remain unhygienic; `match` has no guards. An arity error through a global leaks a count on that function.

## 1. Ownership: making rule 2 a promise

"Nobody else holds it" needs a definition as syntactic as "tail position":

- A variable holds its value until its **last use** on the current path, not until scope exit.
- Arguments pass **owned**. Reading primitives (`get`, `count`, `nth`) borrow.
- A value is held by live variables, live values that contain it, and suspended frames.
- An update whose operand is at its last use and has count 1 reuses the storage.

The bytecode compiler does last-use analysis from the first commit, and native code must
produce the same holds. An optimiser may remove a hold, never add one.

Where uniqueness silently dies, and the proposed ruling:

| Place | Ruling |
|---|---|
| Nested update: `(assoc m :k (conj (get m :k) x))` | `get` leaves `m` holding the child, so it copies. `update` / `update-in` are primitives that **move the child out**, run f, and put it back. |
| State handler `get` then `put` | Handler still holds the state during f, so it copies. Clauses instead receive state owned and return the next state: `(update [s f] (next (f s) nil))`, as a multi-value, not a pair. |
| f throws while a child is moved out | The container is unreachable from f. Error path drops it. If anyone else held it, it was copied first, so nobody sees a hole. |
| Closure called more than once | A captured variable is held by the closure. Calling a unique closure at its last use moves captures out. |
| `def`, REPL `*1` | Holds. Expected; documented. |
| Destructure and rebuild | Dropping the unique parent transfers its children rather than inc/dec'ing them. Record rebuilds reuse the block. |
| f yields inside `update`, and is resumed twice | The copied frame holds a container with a hole, now shared. Holes are a tagged empty that copy and drop understand, and the put-back **re-checks uniqueness**. |
| Continuation resumed twice | Copies the frames, incrementing what they hold. Not unique, so updates copy. Correct with no special case. |

Debug aid to ship early: `(reuse-report f)` and an assert form that fails when an update copied.
Without a way to see it, the promise cannot be relied on. [D]

## 2. Closing the cycle leaks in rule 1

- **Recursive closures**: a `letrec` group is one environment plus code pointers; a member
  receives the group environment when called and never captures itself. Passing a member
  as a value makes a (code, env) pair pointing one way.
- **Lazy seqs**: the memo write is mutation and can tie knots. Drop them. Sequences are
  reducers/transducers; on-demand ones are generators (rule 3).
- **Globals**: slots in a table owned by the VM, not values. Code refers to slots by index.
- **Continuations**: `(resume k k)` looks like a cycle. The argument is a second hold, so k is
  shared, so its frames are copied; the copy points at the original. No cycle. [D]
  The proof obligation for the spec is "every store into an existing object goes
  through a uniqueness check, and nothing unique can be reachable from what is stored".
One exception: swapping an object's representation for one with the same children (§5).
It adds no edges, so it adds no cycles.

Memory management: non-atomic counts, one heap per VM; parallelism is several VMs that
move or copy values between them. Small ints, floats, bools, nil, keywords are uncounted.
Module constants are immortal. Freeing is iterative through a queue, so dropping a long
list cannot overflow the stack; a bounded quota per allocation avoids pauses but makes
memory release non-prompt. Host handles release promptly either way.

## 3. Resolving rule 3 against rule 4

The hardest conflict. If `+` takes meaning from surrounding code, argument types cannot
specialise `(+ a b)`; every specialisation is keyed on handlers too.

Per-`+` cost in compiled code, dependent chain [M]:

| Reading | ns |
|---|---|
| specialised to int, overflow checked | 0.44 |
| closed, tag + overflow check | 0.45 |
| open, handler guarded inline | 0.67 |
| open, indirect through handler | 1.34 |
| (tail-resumptive state operation) | 1.12 |

Proposal: **closed on built-in types, open on the miss**. `(+ 1 2)` always means addition.
When no built-in case applies, `+` performs an operation that handlers see. The miss branch
exists anyway, so this costs nothing over closed. Duals, matrices and symbolic values still
work; redefining int addition does not.

**Ruling:** the operations performed by a numeric miss or overflow accept only tail-resumptive
or abortive handlers, never capturing ones; installing a capturing handler for them is an error.
Otherwise every function doing arithmetic could yield and section 4's checks could never be removed.

Operations users declare are open. A specialisation key is then
`(code, argument types, shapes of handlers it uses)`. Effect inference finds which
operations a function can reach, so most keys carry no handler part. Cap copies per
function and widen to the generic version past the cap, or code size runs away.
Function identity is part of "type": `(reduce f ...)` must specialise on f.

### Handlers

Classified when defined:
- **tail-resumptive** (state, reader, logging, generics): a plain call; nothing captured.
- **abortive** (errors): unwind and drop.
- **general** (generators, async, multi-shot): capture.

Lookup is O(1) through a per-operation evidence slot restored on exit.

## 4. Frames: one mechanism for three jobs

C frames cannot be captured portably, yet emitting C is the cheapest route to native code.
Resolution [D]:

- The interpreter keeps frames in heap segments, with tagged slots. Moved-from slots are
  cleared so copy and drop see exactly the live references.
- Native functions run on the C stack. Those that can reach a general operation check a flag
  after each such call. On yield, each native frame **writes itself out as an interpreter
  frame** at that bytecode pc and returns. Resumption continues in the interpreter (later, at
  a compiled resume entry).
- Writing out uses one live map per call site. The same map serves **capture, deoptimisation
  (redefinition) and debugging**. Unboxed values are boxed only on that path.
- A uniquely held continuation resumes in place; a shared one copies. Rule 2 again.

Cost to verify: the post-call check, and generator throughput when each yield unwinds native
frames. Deep generators pay per frame on each yield. [?] E3 decides.

**Host frames.** A host C function may call back into Lunula, which then performs a general
operation handled outside it. That C frame cannot be written out. Ruling: callbacks are a
**barrier** (a general operation crossing one is an error; tail-resumptive and abortive
ones pass, with abort reported to the host as a status). Host functions that need to suspend
use a second API with an explicit continuation function. Async hosts should normally *be*
handlers, not callbacks.

Cleanup needs a ruling: an abort runs `finally` clauses while unwinding. *Dropping* a captured
continuation should not run user code, or any decrement could perform effects. Resources in
abandoned continuations are released by the host handle's own count.

## 5. Data representation

Nanoseconds per `(assoc m k (inc (get m k)))` [M]:

| n | flat, unique | trie, unique | trie, shared each step | flat, shared each step |
|---|---|---|---|---|
| 16 | 7.3 | 7.4 | 30.5 | 30.7 |
| 64 | 6.4 | 10.9 | 97.9 | 32.3 |
| 1,000 | 6.3 | 13.5 | 114 | 494 |
| 100,000 | 10.2 | 38.5 | 288 | 108,703 |
| 1,000,000 | 28.5 | 140 | 635 | 18.8 ms |

Vectors, unique: flat 0.4 / 0.7 / 3.1 against trie 4.4 / 6.7 / 21.7 (1K / 32K / 1M).

Flat is up to 5x faster for large unique maps and about 7-11x for vectors, with a ruinous
shared case. Proposal, **thaw to trie** [?]:

- Small (about 64 or fewer): always flat; copy when shared.
- Large: flat while unique. The first update to a *shared* flat converts **that object's
  storage** to a trie, once. Both versions then share structure.
- Replacing storage in an object is invisible. One-way conversion means it is O(n) once per
  flat build, charged to the n insertions that built it. So amortised O(log n), never
  O(n) repeatedly. (Holding the original and forking it repeatedly is the case that breaks
  naive copy-on-write; here the original was converted too.) Worst case is one O(n) pause.
- Immortal values (constants, the mapped prelude) cannot be rewritten. Build them as tries
  when large, or keep a side table from constant to thawed storage.
- **Known loss:** `(def m big)` then a long unique chain from `m`. The first update thaws, and
  the chain runs at trie speed (2-5x slower by the table), where one O(n) copy would have
  stayed flat. Possible fix: copy flat on the first shared write, thaw on a later one, at the
  cost of one bit of history per object. E1 must test it.
- Cost: one indirection, and shrinking tables so capacity tracks count.

**Order must not depend on representation**, or sharing becomes observable and rule 2 breaks
semantics. Use hash order for both: the trie consumes hash bits from the top, the flat table
is linear-probed by top bits and kept sorted by hash. Equal 64-bit hashes need a tie-break
independent of history. Known hazard: inserting in hash order into a smaller table clusters
quadratically, so `into` must presize. Alternative: insertion order, as clove does
with stamps, which costs the trie.

**Shapes**: small keyword maps are a shape pointer plus values. Because order is canonical,
a shape depends only on the key *set*, not on insertion history, so there are fewer shapes
than JavaScript-style transitions make. `(:x p)` is a shape check and a load.

**Word layout** [?]: low-bit-tagged ints (about 62 bit) against NaN-boxing (about 50-bit ints,
free doubles). NaN-boxing makes a vector of doubles flat; tagged ints match the `+` numbers
above. E2 decides. Integer overflow performs an operation or promotes: a spec decision.

## 6. Execution tiers

One IR; each tier optional.

0. **Register bytecode interpreter.** Also runs macros and the specialiser.
   Tail-call dispatch through `musttail` + `preserve_none`, with a `switch` fallback.
   Here: clang 18.1.3 ignores `preserve_none`; gcc 13.3 rejects both; `zig cc` (clang 22)
   compiled both without complaint [M]. So zig cc is the reference compiler and the `switch`
   build must stay correct and tested.
1. **Specialiser**, pure code over the IR: types, shapes, handler shapes, function identity;
   inlining; RC elision (borrow inference, drop specialisation, reuse tokens). Pure, so
   results cache by content hash. Macros get `fresh` names from a compile-time handler.
   Step budget, since macros need not terminate.
2. **Emit C**, ahead of time, for distribution. clove's `jit.clj` README reports fib(32)
   about 0.7 s to 12 ms this way. Once a program is frozen, calls through globals are direct.
3. **In-process JIT**, copy-and-patch from tier-0 stencils, only if tier 1 bytecode misses the
   gates. Stencils need clang on the build machine only.

Redefinition at the REPL changes a slot owned by the host layer and invalidates dependents.

## 7. Targets and baselines

Whole process, 5 runs on a Ryzen 7 6800H, startup included [M]:

| | fib(32) ms | 1M map increments ms | startup ms |
|---|---|---|---|
| LuaJIT | 18 | 4* | 1.1 |
| LuaJIT `-joff` | 70 | 17* | - |
| Lua 5.1 | 171 | 36* | 1.3 |
| Janet (mutable table) | 219 | 69 | 3.4 |
| babashka | 447 | 354 | 7.1 |
| clove | 486 | 913 | 9.5 |
| SBCL | 35 | - | 4.8 |
| Julia | 177 | 244 | 135 |
| Guile (uncompiled) | 780 | - | 7.8 |

\* Lua's 0..10006 keys may land in the table's array part. Not a fair hash comparison;
add string and scattered keys. Julia is mostly startup.

| Gate | Interpreter | Native |
|---|---|---|
| fib(32) | <= 120 ms, stretch 70 | <= 20 ms |
| 1M map increments, immutable code | <= 50 ms | <= 20 ms |
| same, alias held each step | <= 400 ms | <= 300 ms |
| same, alias taken once, then 1M unique updates | <= 1.5x unaliased plus one copy | same |
| specialise one 50-op function (no cc) | <= 1 ms | |
| state op, tail-resumptive | <= 2x a function call | <= 2 ns |
| generator step | <= 10x a call | <= 50 ns |
| raise + catch | <= 5x a call | <= 50 ns |
| multi-shot nqueens | measure, then set | |
| startup / stripped binary | <= 2 ms / <= 1 MB | |

Also track **RC operations per iteration** and **copies on unique paths** as CI counters:
deterministic, where timings are noisy. Startup <= 2 ms means the prelude ships as
precompiled bytecode (clove's 8 ms is reading and evaluating its prelude).

## 8. Order of work

| Step | Deliverable | Continue only if |
|---|---|---|
| E1 | Thaw-to-trie prototype in C, canonical order | within 1.5x flat when unique; no repeated O(n) case; alias-once chain within 1.5x of unaliased |
| E2 | Word layouts on mixed int/float/collection loops | a clear winner, else tagged ints |
| E3 | Yield-by-writing-out, hand-written C | checks <= 10% on fib; generator gate met |
| E4 | fib interpreter with RC and last-use moves | RC <= 25% over the same VM without it |
| S | `spec/`: holds, effects, numbers, as executable cases | author signs off |
| V0 | Reader, compiler, interpreter, flat data, RC | every `spec/holds.md` case passes |
| V1 | Handlers (three classes), shapes, big collections | interpreter gates |
| V2 | Specialiser, RC elision | `reduce`/`update` run with zero RC ops on ints |
| V3 | C emission, embedding API, single binary | native gates |

E3 and E4 are the kill criteria. If E4 fails, the design is right and the interpreter must be
thinner; if E3 fails, general effects stay interpreter-only.

## Caveats

- Collection numbers are int keys and unboxed values, so no child counting, no generic hash
  or equality, and reads done separately from writes. Ratios, not predictions.
- The `+` loop is one perfectly predicted site; real guards miss.
- No RC, interpreter or continuation cost has been measured yet. E2-E4 are there for that.
- Perceus, evidence passing, copy-and-patch, and block versioning are prior art from memory
  and search summaries. Their published speedups were not checked and are not used.
