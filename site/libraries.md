# Libraries

A library is a file. `(import "file.lun" :as m)` runs it once and gives each of its top-level names the prefix `m/`. There is no registry, no version solver and no package manager: you get a file by any means you like, name it when you import it, and can pin it to its exact content.

## Importing

This page has no files of its own, but `*spit*` writes into the page's memory, which is enough to try it. First a small library:

```lunula
(*spit* "stack.lun" ";; a tiny stack library
(defn empty-stack [] [])
(defn push [s x] (conj s x))
(defn top [s] (s (- (count s) 1)))")
```

```lunula
(import "stack.lun" :as st)
(st/top (st/push (st/push (st/empty-stack) 1) 2))
```

You choose the prefix, so two libraries cannot clash, with each other or with your own names:

```lunula
(defn push [x] [:mine x])
[(push 5) (st/push [] 5)]
```

A path is relative to the file that does the importing. Importing the same file under the same prefix again does nothing, so a library that many files import runs once. Under another prefix it is a separate copy, whose functions are equal to the first copy's, because a function's identity is its content:

```lunula
(import "stack.lun" :as other)
[(other/push [] 1) (= st/push other/push)]
```

A library's top level cannot print or read files: the host's names are given to your program, not to what it imports. Its functions use them as any function does, passed along by whoever calls them.

## Pinning

`:sha256` names the exact bytes you reviewed. An import of anything else fails, and the error tells you the hash it found, so you can look at what changed before you accept it:

```lunula error
(import "stack.lun" :as pinned :sha256 "00")
```

`lunula hash lib.lun` prints the hash to put there:

```lunula file=stack.lun
;; a tiny stack library
(defn empty-stack [] [])
(defn push [s x] (conj s x))
(defn top [s] (s (- (count s) 1)))
```

```console
$ lunula hash stack.lun
```

This is the idea behind Go's `go.sum` and Zig's package hashes, without the registry. Two versions of one library can live side by side under two prefixes.

## The standard library

@include docs/std.md
