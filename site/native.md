# C and native code

Two things on this page need a C compiler on the machine while your program runs: `defc`, which calls C functions from their prototypes, and `native`, which compiles a Lunula function to machine code in the running process. Neither can run in a browser, so the outputs below were made with the `lunula` binary when the site was built.

Both use the compiler Lunula was built with. `LN_CC` names another, `LN_CFLAGS` adds flags, and what they build is kept in `~/.cache/lunula` (or `LN_CACHE`), named by its content, so the second run of a program compiles nothing.

## `defc`: C from a prototype

`defc` takes C prototypes as text. It reads them, writes the glue, compiles it and loads the result; the functions are then ordinary Lunula functions. A leading string starting with `-` is passed to the linker.

```lunula native
(defc "-lm" "double hypot(double x, double y); double cbrt(double x);")

(defn main []
  (*println* (hypot 3 4) (cbrt 27))
  (*println* (map (fn [x] (hypot x x)) [1 2 3])))
```

You can give the C too. The second string here is compiled along with the glue:

```lunula native
(defc "int scale(const double* xs, int n, double k, double* out);"
      "int scale(const double* xs, int n, double k, double* out) {
         for (int i = 0; i < n; i++) out[i] = k * xs[i];
         return n; }")

(defn main []
  (*println* (scale [1.0 2.0 3.0] 3 2.0 [0.0 0.0 0.0])))
```

What crosses the boundary:

| C | Lunula |
|---|---|
| integer types, `double`, `float`, `bool` | numbers and booleans |
| `const char*` | a string |
| `const double*`, `const int*` and the like | a vector of numbers, copied in |
| `double* out` and other non-const pointers | a vector to fill: the call gives back what C wrote |

Anything else in a prototype (a struct by value, a callback) is refused with an error that says which part, before anything is compiled.

Values never change in Lunula, and `defc` keeps to that: an output array is a new vector in the result, never a change to the vector you passed.

A C function is a question to the outside as far as Lunula knows, so [`memoize`](tutorial.html#caches) will not keep its results. Declare the prototypes `:pure` when the functions only compute, and it will:

```lunula native
(defc "-lm" :pure "double lgamma(double x);")
(def log-factorial (memoize (fn [n] (lgamma (+ n 1)))))

(defn main []
  (*println* (log-factorial 100) (log-factorial 100)))
```

## `native`: one function, compiled

`(native f)` compiles a function, and the functions it calls, to C, and loads the result. What you get back is the same function: it is equal to the one you gave, because the two have the same content.

```lunula native
(defn collatz [n]
  (loop [n n steps 0]
    (cond (= n 1) steps
          (even? n) (recur (quot n 2) (inc steps))
          :else (recur (+ 1 (* 3 n)) (inc steps)))))

(defn longest [f limit]
  (reduce (fn [best n] (max best (f n))) 0 (range 1 limit)))

(defn main []
  (time (longest collatz 300000))
  (let [fast (native collatz)]
    (*println* (= fast collatz) (map fast [1 7 27 97]))
    (time (longest fast 300000))))
```

The two `Elapsed` lines are the interpreter and the compiled function doing the same work. The times are from the machine that built this page, and will differ on yours. The first run also pays for the C compiler; later runs find the compiled code in the cache.

Compiled code keeps the language's meaning. An integer that outgrows a machine word still becomes a big integer, an error still names its line, and a function compiled this way can still ask its caller a question. Where the compiled code does not handle a case itself, it hands over to the interpreter at that instruction and carries on.

## A whole program

[`lunula build`](binaries.html) does for a whole program what `native` does for a function, and writes an executable. A program built that way can use `defc` too: the C it names is compiled into the executable.

## When to reach for which

- A C library already does the job: `defc`.
- One hot function in a script: `native`.
- A program you want to hand to someone, or run many times: `lunula build`.
- Otherwise, neither. The interpreter starts in a few milliseconds and needs no compiler.
