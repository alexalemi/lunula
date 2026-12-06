# Standalone binaries

`lunula build program.lun out` compiles a program to a native executable. The executable needs no `lunula` on the machine that runs it: it links only the C library.

## Building one

```lunula file=primes.lun
(defn prime? [n]
  (and (> n 1)
       (loop [d 2]
         (cond (> (* d d) n) true
               (= 0 (mod n d)) false
               :else (recur (inc d))))))

(defn main []
  (let [limit (parse-int (or (first *args*) "100"))
        primes (filter prime? (range limit))]
    (*println* (count primes) "primes below" limit)
    (*println* "the last five:" (slice primes (- (count primes) 5)))))
```

```console
$ lunula primes.lun 1000
$ lunula build primes.lun primes
$ ./primes 1000
$ ./primes 2000000
$ wc -c < primes
```

The program is the same program either way: `lunula primes.lun` and `./primes` print the same thing. The executable runs the file's top-level forms and then calls `main` if there is one, as `lunula primes.lun` does, and `*args*` holds its command line.

## What it needs

- **A C compiler**, when you build. `lunula build` writes C and hands it to the compiler Lunula itself was built with; `LN_CC` names another, and `LN_CFLAGS` adds flags.
- **Lunula's own source**, `lunula.c` and its headers. An installed Lunula keeps them in `~/.local/share/lunula`; a checkout has them next to the binary. `LN_HOME` points somewhere else.
- **Nothing**, when you run the result.

The first build compiles Lunula's runtime, which takes several seconds, and keeps it in `~/.cache/lunula` (or `LN_CACHE`). Later builds compile only your program. Setting `LN_CFLAGS` compiles both every time, since the flags apply to both.

Without an output name, `lunula build program.lun` writes the C to standard output, if you want to read it or compile it yourself.

## What is in the executable

Each function of your program becomes a C function, with integers and floats kept in plain C locals where the compiler can tell what they are. The parts of the built-in library your program uses are compiled the same way. The whole interpreter is linked in as well, for two reasons:

- A program can still call `eval`, read code from a file or `import` at run time.
- Compiled code handles the common cases itself and hands anything else to the interpreter, at that exact instruction. So a program behaves the same built or interpreted, including its errors.

So an executable is never smaller than the interpreter, however small the program. The last line of the transcript above is this one's size in bytes; how big depends on the C compiler and on whether it links the C library statically.

A function whose every value is an integer, and which calls only such functions, is also written as plain C with no interpreter frames at all. If it meets something it cannot do (an overflow, a division by zero, a stack too deep), it gives up and the function runs again the ordinary way. It has changed nothing, so running it twice cannot be seen.

## How much faster

It depends on the program. On sixteen Advent of Code puzzles, built programs ran from 1.3 to 7.8 times as fast as the interpreter, and about 2.8 times as fast by geometric mean. Loops over integers gain the most; programs that spend their time making and dropping small collections gain the least, because that time is in the runtime either way. [How it's made](made.html#speed) has the table, against C, OCaml, Clojure, Python and JavaScript, with its caveats.

## Compiling one function instead

`(native f)` compiles a single function, and the functions it calls, while the program runs, and `defc` binds C functions from their prototypes. See [C and native code](native.html).
