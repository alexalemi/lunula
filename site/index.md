# Lunula

A small Lisp.

```lunula repl
(map inc [1 2 3])
(pow 2 100)
```

## A taste

```lunula
(def x 2)
(*println* "hi")
(+ x 1)
```

```lunula error
(+ 1 :a)
```

```lunula native
(defn main [] (*println* "native"))
```

```console
$ lunula -e '(+ 1 2)'
```

See `docs/std.md` and [the tour](docs/tutorial.html#runs).
