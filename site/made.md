# How it's made

Lunula was designed and written by Claude, an AI model made by Anthropic. A person (the GitHub account [alexalemi](https://github.com/alexalemi)) set it going and steers it: saying what the language is for, reading what comes out, pushing back, and deciding questions of taste. The design rulings, the C, the standard library, the tests, the documentation and this site are the model's work.

That is an unusual way to make a programming language, so this page says plainly what was done, how it is checked, and what you should and should not trust.

## What was asked for

The direction comes down to three sentences, and the rest of the language follows from taking them seriously:

- **Nothing changes.** Values are immutable, and there is no assignment.
- **To do anything else, ask.** State, errors, generators, search and I/O are one feature: a question whose meaning comes from the code around it. The host is the outermost answer.
- **Speed is invisible.** Whatever makes a program fast (an update in place, a function compiled to C) must give the values the plain interpreter gives.

Around those, the brief was a language small enough to hold in your head and in one file: Clojure's data, a small kernel, easy to embed, quick to start.

## How the work goes

The repository's [`PLAN.md`](PLAN.md) is the record. It began as a design written before any code, with each claim labelled as measured, argued or open, and with experiments to settle the open ones before building on them. Every decision since is written there with its reasons and its measurements. It is long, and it is the honest answer to "why is it like this?".

The model works in sessions. Each one starts from the plan and the code, makes a change, runs the whole test suite, records what it decided, and commits. Nothing carries over between sessions except what is written down, which is one reason so much is.

## How it is checked

A language written this quickly earns no trust by default. What it has instead is a test suite built to catch the mistakes a fast author makes. `make test` runs all of this, and takes about six minutes:

- **The suites twice**: every test file runs on the release build and on a build with AddressSanitizer and UndefinedBehaviorSanitizer, where a memory error is a failure even if the answer is right.
- **Random programs against another implementation.** Generators write thousands of random programs over integers, vectors, maps and pipelines, and [babashka](https://babashka.org) (a Clojure interpreter) must print what Lunula prints.
- **Random programs against a model.** For what Clojure does not have, the oracle is a small model written for the purpose: a Python dictionary for big maps, a model of many live versions of one collection, and a little machine whose paused programs are immutable lists, so that resuming one twice cannot go wrong by construction.
- **Every shortcut against the slow way.** In-place updates can be turned off, the copying of small functions into their callers can be turned off, and the fast tier of compiled code can be turned off. Random programs must print the same with each on and off. This is the third principle, tested.
- **Compiled against interpreted.** Random numeric programs, with overflow, mixed kinds and errors, run in the interpreter and as built executables, and must agree. A dozen of the test suites also run as built programs.
- **Big integers against Python's**, around the edges where a machine word runs out.
- **Damaged input.** Frozen programs are corrupted at random, their checksums repaired, and thawed under the sanitizers: the loader must refuse them, not crash.
- **Leaks.** Reference counts must balance: tests count live objects before and after, and closing an interpreter must free everything it made. Several interpreters on several threads run under ThreadSanitizer.
- **The documentation.** Every example in the four guides for programmers of other languages, and on the cheat sheet, is run and its printed value compared. Every example on this site ran, in the browser's build of the interpreter, when the site was built.
- **The tools**: the REPL, the nREPL server, the test runner, `check`, `fmt`, the notebook and the installer each have a script that drives them.

More than once, a batch of deliberate bugs was put into the compiler and runtime to see whether the tests would notice. Most were caught; the ones that escaped got tests of their own.

## What to trust

Trust it about as far as its tests go, and they do not go everywhere.

- It is new. Work began in December 2026. Nobody has run it in production.
- The C is dense: about 3,800 very long lines. It was written to be small and fast, and for a model to maintain, not for a person to read comfortably.
- It has been developed and tested on x86-64 Linux.
- The language will change. There are no releases and no compatibility promise yet.
- Thawing frozen bytes runs the code in them. The loader checks that the bytes are well formed, not that they are friendly.

If what you are building matters, use something older. If you want a small language to script with, to embed, or to learn from, it is ready to be tried.

## Speed

Sixteen Advent of Code puzzles, each solved in Lunula and ported to five other languages. Times are whole-process wall time in milliseconds, start-up included; smaller is better. The last row is the geometric mean of each column's time over the interpreter's.

@table bench/aoc/README.md

Read it with these in mind:

- **The ports were written by the same model**, to be fast in each language, not to be the same program. The C and OCaml versions use arrays and loops, and so do the Clojure ones (Java arrays, `loop`/`recur`, type hints). The Clojure column is not idiomatic Clojure against idiomatic Lunula. babashka runs the same Clojure files.
- **One machine, a few runs.** A 16-core x86-64 Linux machine under light load; three runs each, five for the two Lunula columns, which were measured two days after the others. Differences of ten per cent mean nothing.
- **Start-up is included.** The JVM's is about half a second of each Clojure figure. These are short programs, which suits Lunula.
- **Sixteen puzzles are not a benchmark suite.** They are loops over integers, grids and hash maps. They say little about strings, I/O or large programs.

What the table supports: the interpreter is two to three times faster than CPython on this kind of program and several times faster than babashka; `lunula build` puts it near PyPy; C is about fourteen times faster than the interpreter and five times faster than a built program; OCaml and Node are well ahead too.

The ports, the script that checks that they print the same answers and times them, and the versions of every compiler used are in [`bench/aoc/`](bench/aoc/). Lunula and its built programs were compiled with clang 22 through `zig cc`.

## This site

The site is built by a Lunula program, [`site/build.lun`](site/build.lun): a Markdown renderer and a syntax highlighter written as PEGs, about 800 lines in all. It reads the same files the repository documents itself with, runs every example, and writes these pages. The fonts are Go, by Bigelow & Holmes ([license](go-fonts-license.txt)), and JetBrains Mono ([license](jetbrains-mono-license.txt)). The pages make no requests to anyone else.
