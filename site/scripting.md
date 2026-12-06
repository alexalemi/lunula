# Scripts and the REPL

A Lunula script is a `.lun` file. `lunula file.lun` runs its top-level forms in order and then, if the file defines `main`, calls `(main)`. The transcripts on this page were made by running the commands when the site was built.

## A first script

```lunula file=hello.lun
(defn greeting [name] (str "Hello, " name "!"))

(defn main []
  (doseq [name (if (empty? *args*) ["world"] *args*)]
    (*println* (greeting name))))
```

```console
$ lunula hello.lun
$ lunula hello.lun Ada Grace
```

`*args*` is a vector of the arguments after the script's name. Printing is `(*println* ...)`, with the earmuffs: it is a name the host gives, and the host here is the `lunula` command. The [tutorial](tutorial.html#implicit) explains why; for a script it only means that the functions for the outside world are spelled `*like-this*`.

A file needs no `main`. Top-level forms run as they are read, so a three-line script is three lines:

```lunula file=sum.lun
(def numbers (map parse-int (str/split-lines (str/trim (*read-stdin*)))))
(*println* (count numbers) "numbers, sum" (reduce + 0 numbers))
```

```console
$ seq 1 100 | lunula sum.lun
```

Defining `main` is still worth it for anything longer: the file can then be imported or tested without running, and [`lunula build`](binaries.html) compiles it to an executable.

## The outside world

Everything a script can do to the world is one of these names:

| | |
|---|---|
| `(*println* x ...)`, `(*print* x ...)`, `(*eprintln* x ...)` | write to standard output, and to standard error |
| `(*read-line*)`, `(*read-stdin*)` | a line, or all, of standard input |
| `(*slurp* path)`, `(*spit* path text)`, `(*spit* path text :append true)` | read and write a whole file |
| `*args*`, `(*getenv* "HOME")`, `(*exit* code)` | arguments, the environment, the exit status |
| `(*sh* ["git" "status"] nil)` | run a program: `{:exit 0 :out "..." :err "..."}`; the second argument is options, `{:in :dir :env}` |
| `(*stat* path)`, `(*list-dir* path)`, `(*mkdir* path)`, `(*rm* path)`, `(*rename* from to)`, `(*cwd*)` | the file system |
| `(*now*)`, `(*sleep* ms)`, `(*rand*)` | milliseconds since 1970, a pause, a random float |

`prn`, `pprint`, `time` and `dbg` are ordinary functions over `*print*` and `*println*`. The [standard library](libraries.html) builds friendlier things on these names: `std/fs` for paths and globs, `std/process` for running programs, `std/cli` for options, `std/json`, `std/csv` and `std/http`.

## Options and exit codes

```lunula file=greet.lun
(import "std/cli" :as cli)

(def spec {:shout {:coerce :boolean :alias :s :desc "in capitals"}
           :times {:coerce :long :default 1 :alias :n :desc "how many times"}})

(defn main []
  (let [{:opts opts :args names} (cli/parse-args *args* spec)]
    (when (empty? names)
      (*eprintln* "usage: greet.lun [options] NAME...")
      (*eprintln* (cli/help spec))
      (*exit* 2))
    (doseq [name names]
      (dotimes [i (opts :times)]
        (*println* (if (opts :shout) (str/upper-case name) name))))))
```

```console
$ lunula greet.lun --times 2 -s moon
$! lunula greet.lun
```

An error nobody catches ends the script with status 1 and a message on standard error that names the line:

```lunula file=oops.lun
(defn average [xs] (/ (reduce + 0 xs) (count xs)))
(defn main [] (*println* (average [1 2 "three"])))
```

```console
$! lunula oops.lun
```

## Running programs and reading files

```lunula file=todo.lun
(import "std/fs" :as fs)
(import "std/process" :as p)

(defn main []
  (fs/write-lines "notes.txt" ["buy milk" "TODO call Ada" "TODO write the report"])
  (let [todo (filter (fn [l] (str/starts-with? l "TODO")) (fs/read-lines "notes.txt"))]
    (*println* (count todo) "things to do, the first:" (first todo))
    (*println* "wc says:" (p/out "wc -l notes.txt"))))
```

```console
$ lunula todo.lun
```

## One-liners

`lunula eval 'CODE'` (or `-e`) runs a string and prints the last value. `lunula -` runs the code on standard input.

```console
$ lunula eval '(frequencies (str/split "the cat and the hat" " "))'
$ lunula -e '(str/join ", " (map str/upper-case ["a" "b"]))'
$ echo '(*println* (* 6 7))' | lunula -
```

## The REPL

`lunula` with no arguments starts the REPL. It numbers its prompts, colours code as you type, shows the partner of the bracket at the cursor, and completes names with Tab. Enter runs a complete form; while a form is still open, Enter starts a new line indented to the bracket it is in. Up and down go through earlier inputs, which are kept between sessions.

Nothing is assigned at the REPL either. Each prompt is a new top-level form, and the REPL gives it names for what came before:

| | |
|---|---|
| `*1` `*2` `*3` | the last three values |
| `*e` | the last error, as a value |
| `(In 3)`, `(Out 3)` | what you typed at prompt 3, and its value |

Commands start with a comma:

| | |
|---|---|
| `,edit [N or NAME or FILE]` | edit an earlier input, a definition or a file in `$EDITOR`; it runs when the editor quits |
| `,time CODE` | run it and say how long it took |
| `,hist [N]`, `,rerun N ...` | the last inputs, numbered; run some again |
| `,load FILE`, `,save FILE` | run a file's definitions here; write this session's inputs to a file |
| `,who`, `,help`, `,quit` | the names you have defined; the commands; leave |

`(doc name)` says what a name is and how to call it, and `(apropos "text")` finds names:

```lunula
(doc reduce)
```

```lunula
(apropos "peg")
```

## Editors

`lunula nrepl` starts an nREPL server and writes `.nrepl-port`, so editors that speak Clojure's protocol can evaluate Lunula: Conjure in Neovim, CIDER in Emacs, Calva in VS Code. The install puts Neovim syntax files, indentation and a Conjure hookup under `~/.local/share/nvim/site`; with [Conjure](https://github.com/Olical/conjure) installed, a `.lun` buffer starts the server itself.

## What there is not

- No shebang line: a file that starts with `#!` does not read. Run a script as `lunula script.lun`, or make an executable of it with [`lunula build`](binaries.html).
- No threads. One interpreter runs one program.
- No package manager. A library is a file you import, by path, and can pin by its hash: see [Libraries](libraries.html).
