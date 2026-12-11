# Tests, `check` and `fmt`

Three tools come in the `lunula` binary: a test runner whose tests can write their own answers, a checker that reads a file without running it, and a formatter that changes only whitespace. The transcripts here were made when the site was built.

## One kind of test

`(test expr expected)` checks that `expr` gives `expected`, and raises an error when it does not. It works anywhere, the REPL and this page included:

```lunula
(defn twice [x] (* 2 x))
[(test (twice 21) 42) (test (map twice [1 2]) [2 4]) (test (twice 4))]
```

`expected` can be any expression, with the names in scope where the test is. It can also be a value as it prints, which is how `lunula test --accept` writes one: `(test (list 1 2) (1 2))` passes.

```lunula
(let [n 4] (test (twice n) (+ n n)))
```

A test that fails shows what it got and what it wanted:

```lunula error
(test (twice 2) 5)
```

A test that passes gives `nil`. `(test expr)`, with no expected value, gives the value as printed, like the third one above. So you can write the call first and fill in the answer when you have seen it, and `lunula test --accept` does the filling in for you.

## Test files

A test file is a file of `(test ...)` forms whose name ends in `_test.lun` or `-test.lun`, or starts with `test_`. Set things up with ordinary code, and use `let` to share values between tests. An expected error is written `(raises :kind)`.

```lunula file=tests/shapes_test.lun
(defn area [shape]
  (match shape
    #circle r         (* 3 r r)
    #rect {:w w :h h} (* w h)))

(test (area #circle 2) 12)
(test (area #rect {:w 2 :h 3}))
(test (area #rect {:w 2 :h 3}) 5)
(test (area :blob) (raises :no-match))
(let [shapes [#circle 1 #rect {:w 1 :h 1}]]
  (test (map area shapes) [3 1]))
```

`lunula test` runs every test file under `tests/`, or the files and folders you name, each in its own process. It does not stop at the first failure. Each test that failed, or has no answer yet, is shown at its file and line with what it got:

```console
$! lunula test
```

The exit status is 1 when anything failed, for CI. The second test has no expected value yet. `--accept` writes in what such tests got; `--accept-all` also replaces answers that are wrong, an expression included:

```console
$ lunula test --accept-all
$ lunula test
$ tail -6 tests/shapes_test.lun
```

Read the diff before you commit an accepted answer: a changed value is either the fix you meant or a bug you did not.

What tests print is kept, and shown only for a file that fails. A `(test ...)` can also sit inside a function, where it checks each time the function is called. In Neovim, `:LunulaTest` runs the tests of the buffer and marks each one passed, failed or not yet filled in.

## `lunula check`: mistakes found without running

`lunula check FILE ...` reads files and reports names that nothing defines and calls with a number of arguments the function does not take. Macros are expanded and imports are read; nothing else runs.

```lunula file=report.lun
(defn area [w h] (* w h))

(defn report [rooms]
  (doseq [r rooms]
    (*println* (r :name) (area (r :w)) (fromat "%.1f" (r :h)))))
```

```console
$! lunula check report.lun
```

It warns only when it is sure. There are no types, and it says nothing about a function it cannot see, such as one passed as an argument. The exit status is 1 when there is a warning.

## `lunula fmt`: layout

`lunula fmt` indents by the rules of the Clojure style guide, tidies the space inside brackets and puts closing brackets where they belong. It never changes what the code reads as (it reads the result back and compares), never touches strings or comments, and never breaks a long line.

```lunula file=messy.lun
(defn area [shape]
    (match shape
  #circle r   (* 3 r r)
        #rect {:w w :h h}
      (* w h)
  )
)
```

```console
$ lunula fmt messy.lun
$ cat messy.lun
```

With no file it reads standard input and writes standard output, which is what an editor wants. `lunula fmt --check FILE ...` changes nothing and names the files it would change, with status 1 if there are any.

## What the examples on this site are checked by

Every code block in the guides for [Clojure](from-clojure.html), [Python](from-python.html), [Scheme](from-scheme.html) and [Janet](from-janet.html) programmers ends its lines with `;; => value`, and `make test` runs them all and compares. The same blocks run again, in the browser's build of the interpreter, when this site is built.
