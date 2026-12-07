# PEGs

Lunula has no regular expressions. It has **PEGs**, parsing expression grammars: patterns written as ordinary data, that can name their parts, call themselves, and give back structured values instead of strings.

The first half of this page is a tutorial. The second half is a [reference](#reference) to every pattern. `;; =>` shows what a form gives, and you can edit and run any example.

## A first pattern

`(peg-match pattern text)` matches a pattern at the **start** of the text. It gives a vector of what the pattern captured, or `nil` if it did not match.

```lunula
(peg-match "moon" "moonlight")          ;; => []
(peg-match "moon" "full moon")          ;; => nil
(peg-match '(<- "moon") "moonlight")    ;; => ["moon"]
```

A string matches itself. It matched in the first example, but nothing was captured, so the result is an empty vector (which counts as true). The second fails because the text does not *start* with "moon". In the third, `(<- p)` captures the text that `p` matched.

The quote mark `'` is there because a pattern is data. Without it, Lunula would try to call `<-`.

## One after another, one or the other

`*` and `+` put patterns together. Read `*` as "then" and `+` as "or else".

```lunula
(peg-match '(* (<- :d+) "-" (<- :d+)) "12-34")      ;; => ["12" "34"]
(peg-match '(<- (+ "cat" "dog")) "dogs")            ;; => ["dog"]
(peg-match '(* (<- :d+) -1) "12ab")                 ;; => nil
```

`:d` is a digit, and `:d+` is one or more of them. Others you will use often are `:a` (a letter), `:w` (a letter or digit) and `:s` (a space, tab or newline).

A pattern need not use all the text. `-1` matches only at the **end** of it, so finish with `-1` to insist that nothing is left over.

## Again and again

```lunula
(peg-match '(some (* (<- :a+) :s*)) "waxing gibbous moon")     ;; => ["waxing" "gibbous" "moon"]
(peg-match '(* (<- :w+) (any (* "," (<- :w+)))) "a,b,c")       ;; => ["a" "b" "c"]
(peg-match '(* (? "-") (<- :d+)) "-5")                         ;; => ["5"]
```

`(any p)` is zero or more, `(some p)` is one or more, and `(? p)` is zero or one. The second line is the usual way to write a list: one item, then any number of *comma and item*.

## Up to something

There is no `.*`. To say "everything up to a comma", either use `to`, or say which characters you will accept: `(if-not x p)` matches `p` only where `x` would not match, and the number `1` matches any one character.

```lunula
(peg-match '(* (<- (to ":")) ":" :s* (<- (any 1))) "name: Io")        ;; => ["name" "Io"]
(peg-match '(* "\"" (<- (any (if-not "\"" 1))) "\"") "\"hi\" there")  ;; => ["hi"]
```

## Finding and replacing

`peg-match` looks only at the start. To look everywhere, use the other functions, or a pattern that steps over what it does not want: `(any (+ what-you-want 1))` tries to match what you want, or else skips one character.

```lunula
(peg-find :d "ab3")                                       ;; => 2
(peg-find-all "an" "banana")                              ;; => [1 3]
(peg-match '(any (+ (number :d+) 1)) "3 moons, 12 orbits")  ;; => [3 12]
(str/replace "a1b22" '(some :d) "#")                      ;; => "a#b#"
(str/replace "a1b22" '(some :d) (fn [s] (str "<" s ">"))) ;; => "a<1>b<22>"
(str/split "a, b;c" '(* (set ",;") (any " ")))            ;; => ["a" "b" "c"]
```

## Values, not just strings

`number` captures a number, `group` puts several captures into one vector, and `constant` captures a value of your own:

```lunula
(peg-match '(some (* (group (* (<- :a+) "=" (number :d+))) (? ","))) "a=1,b=22")   ;; => [["a" 1] ["b" 22]]
(peg-match '(+ (* "yes" (constant true)) (* "no" (constant false))) "yes")         ;; => [true]
(into {} (peg-match '(some (* (group (* (<- :a+) "=" (number :d+))) (? ","))) "a=1,b=22"))  ;; => {"a" 1 "b" 22}
```

`(/ p f)` passes the captures of `p` to a function and captures what it returns. The function itself has to be in the pattern, not just its name, so write the pattern with a backquote and put `~` before the function:

```lunula
(peg-match `(/ (<- :a+) ~str/upper-case) "moon")                        ;; => ["MOON"]
(peg-match `(/ (* (number :d+) "x" (number :d+)) ~(fn [w h] (* w h))) "3x4")  ;; => [12]
(peg-match '(/ (<- 1) {"U" :up "D" :down}) "D")                         ;; => [:down]
```

## Naming the parts

A map is a **grammar**: each key names a rule, a rule is used by its name, and matching starts at `:main`.

```lunula
(def log-line
  '{:main  (* :time " " :level " " :text -1)
    :time  (group (* :two ":" :two))
    :two   (number (* :d :d))
    :level (/ (<- (+ "INFO" "WARN" "ERROR")) {"INFO" :info "WARN" :warn "ERROR" :error})
    :text  (<- (any 1))})

(peg-match log-line "09:41 WARN low battery")     ;; => [[9 41] :warn "low battery"]
(peg-match log-line "09:41 HELP low battery")     ;; => nil
```

## Nesting

A rule can use itself, so a grammar can match brackets inside brackets, which a regular expression cannot:

```lunula
(def nested
  '{:main (* :list -1)
    :list (group (* "(" :s* (any (* :item :s*)) ")"))
    :item (+ :list (number :d+) (<- :a+))})

(peg-match nested "(add 1 (mul 2 3))")     ;; => [["add" 1 ["mul" 2 3]]]
(peg-match nested "(add 1 (mul 2 3)")      ;; => nil
```

## A calculator

With functions in the rules, a grammar can work out the answer as it reads. `:sum` is made of `:product`s and `:product` of `:atom`s, which is what makes `*` bind tighter than `+`:

```lunula
;; 1 + 2 - 3 is captured as 1, the function +, 2, the function -, 3: work through it from the left
(defn work-out [x & more]
  (reduce (fn [a [f b]] (f a b)) x (partition 2 more)))

(def calc
  `{:main    (* :s* :sum -1)
    :sum     (/ (* :product (any (* :plus :product))) ~work-out)
    :product (/ (* :atom (any (* :times :atom))) ~work-out)
    :plus    (* (/ (<- (set "+-")) {"+" ~+ "-" ~-}) :s*)
    :times   (* (/ (<- (set "*/")) {"*" ~* "/" ~quot}) :s*)
    :atom    (+ (* (number :d+) :s*)
                (* "(" :s* :sum ")" :s*))})

(peg-match calc "2 * (3 + 4) - 10/5")      ;; => [12]
```

## Four things that catch people out

**The first choice that matches wins.** `+` does not look for the longest match, so put longer alternatives first:

```lunula
(peg-match '(<- (+ "in" "integer")) "integer")     ;; => ["in"]
(peg-match '(<- (+ "integer" "in")) "integer")     ;; => ["integer"]
```

**Repetition never gives anything back.** `(any 1)` takes all the text, and there is nothing left for what follows. Say where to stop:

```lunula
(peg-match '(* (<- (any 1)) ";") "ab;")            ;; => nil
(peg-match '(* (<- (to ";")) ";") "ab;")           ;; => ["ab"]
```

**A rule must not begin with itself.** It would call itself for ever without reading anything. Write "one, then any more":

```lunula
(peg-match '{:main (+ (* :main "," :d) :d)} "1,2")   ;; raises :invalid
(peg-match '{:main (* :d (any (* "," :d)))} "1,2")   ;; => []
```

**A quoted pattern holds names, not functions.** Use a backquote and `~`:

```lunula
(peg-match '(/ (<- :d+) parse-int) "42")           ;; raises :invalid
(peg-match `(/ (<- :d+) ~parse-int) "42")          ;; => [42]
```

## Reference

In the tables, `p` and `q` stand for any pattern. Text is counted in characters, so an accented letter or an emoji code point counts as one.

### Functions

| | |
|---|---|
| `(peg-match p text)` | the captures of `p` at the start of the text, or `nil` |
| `(peg-match p text start)` | the same, from character number `start` on |
| `(peg-find p text)` | where `p` first matches, or `nil`; also takes a `start` |
| `(peg-find-all p text)` | every place `p` matches, not overlapping |
| `(peg-replace p r text)` | the text with the first match replaced by `r` |
| `(peg-replace-all p r text)` | the text with every match replaced |
| `(str/replace text p r)` | `peg-replace-all`, with the text first |
| `(str/split text p)` | the pieces of the text between matches |

`r` is a string, or a function. The function is called with the text that matched and then each capture.

```lunula
(peg-match '(<- :d) "a1" 1)                                                        ;; => ["1"]
(peg-find :d "1ab3" 1)                                                             ;; => 3
(peg-replace "a" "o" "banana")                                                     ;; => "bonana"
(peg-replace-all '(* (<- :a) "=" (<- :d)) (fn [all k v] (str v "=" k)) "a=1 b=2")  ;; => "1=a 2=b"
```

### Simple patterns

| Pattern | Matches |
|---|---|
| `"text"` | exactly that text |
| `1`, `2`, ... | that many characters, whatever they are |
| `-1` | the end of the text; `-n` matches where fewer than `n` characters are left. Uses up nothing |
| `(set "abc")` | one of these characters |
| `(range "az" "09")` | one character in any of these ranges |
| `true` | always, using up nothing |
| `false`, `nil` | never |
| `:name` | the rule of that name in the grammar, or else a class |
| `{:main p ...}` | a grammar: named rules, starting at `:main`. Grammars nest, and an inner one sees the outer one's rules |

```lunula
(peg-match '(<- 2) "λx.y")                             ;; => ["λx"]
(peg-match '(* 2 -1) "ab")                             ;; => []
(peg-match '(<- (some (set "+-"))) "+-+1")             ;; => ["+-+"]
(peg-match '(<- (some (range "az" "09"))) "moon42!")   ;; => ["moon42"]
(peg-match '(+ (* "a" true) false) "a")                ;; => []
(peg-match '(* "x" {:main (<- :y) :y 1}) "xy")         ;; => ["y"]
```

### Classes

| Class | One character that is |
|---|---|
| `:d` | a digit |
| `:a` | a letter, a to z or A to Z |
| `:l`, `:u` | a lower-case letter, an upper-case letter |
| `:w` | a letter or a digit (not `_`) |
| `:h` | a hexadecimal digit |
| `:s` | white space |

A capital letter means *not*: `:D` is any character that is not a digit. Adding `+`, `*` or `?` repeats it: `:d+` is one or more, `:d*` zero or more, `:d?` zero or one. The classes know only ASCII, so `é` is not an `:a`.

```lunula
(peg-match '(* (<- :u) (<- :l+) (<- :d*) (<- :S+)) "Moon-é x")   ;; => ["M" "oon" "" "-é"]
(peg-match '(<- (some (+ :w "_"))) "snake_case 1")               ;; => ["snake_case"]
```

### Combining

| Pattern | Also written | Matches |
|---|---|---|
| `(* p q ...)` | `sequence` | each in turn |
| `(+ p q ...)` | `choice` | the first of them that matches |
| `(any p)` | | zero or more |
| `(some p)` | | one or more |
| `(? p)` | `opt` | zero or one |
| `(between m n p)` | | from `m` to `n` times |
| `(at-least n p)` | | `n` times or more |
| `(at-most n p)` | | up to `n` times |
| `(n p)` | `(repeat n p)` | exactly `n` times |

```lunula
(peg-match '(sequence (<- "a") (choice "x" "y")) "ay")     ;; => ["a"]
(peg-match '(<- (between 2 3 :d)) "12345")                 ;; => ["123"]
(peg-match '(<- (at-least 2 :d)) "1")                      ;; => nil
(peg-match '(<- (at-most 2 :d)) "12345")                   ;; => ["12"]
(peg-match '(* (<- (4 :d)) "-" (<- (repeat 2 :d))) "2026-12")   ;; => ["2026" "12"]
(peg-match '(* (opt "+") (number :d+)) "7")                ;; => [7]
```

### Looking without taking

| Pattern | Also written | Matches |
|---|---|---|
| `(! p)` | `not` | where `p` does not. Uses up nothing |
| `(> p)` | `look` | where `p` does. Uses up nothing |
| `(> n p)` | `(look n p)` | where `p` would match `n` characters further on, or back if `n` is negative |
| `(if p q)` | | `q`, where `p` also matches |
| `(if-not p q)` | | `q`, where `p` does not match |
| `(to p)` | | everything up to the next `p`, but not `p` |
| `(thru p)` | | everything up to the next `p`, and `p` too |
| `(sub p q)` | | `p`, then matches `q` inside just the text that `p` took |
| `(split sep p)` | | all the text left, cut at each `sep`, with `p` matched on each piece |

`to` and `thru` fail if there is no `p` ahead.

```lunula
(peg-match '(* (! "#") (<- :a+)) "word")                        ;; => ["word"]
(peg-match '(* (not "#") (<- :a+)) "#word")                     ;; => nil
(peg-match '(* (> "ab") (<- 1)) "abc")                          ;; => ["a"]
(peg-match '(* :a+ (look -1 "s") (constant :plural)) "moons")   ;; => [:plural]
(peg-match '(if :u (<- :a+)) "Io")                              ;; => ["Io"]
(peg-match '(<- (some (if-not (set ",;") 1))) "a b;c")          ;; => ["a b"]
(peg-match '(* (<- (to ",")) (<- (thru ";"))) "ab,cd;e")        ;; => ["ab" ",cd;"]
(peg-match '(sub (to ";") (<- (any 1))) "abc;d")                ;; => ["abc"]
(peg-match '(split "," (group (any (<- :a)))) "ab,c,")          ;; => [["a" "b"] ["c"] []]
```

### Capturing

| Pattern | Also written | Captures |
|---|---|---|
| `(<- p)` | `capture`, `quote` | the text `p` matched |
| `(number p)` | | that text as a number; fails if it is not one. `(number p 16)` reads base 16 |
| `(constant x)` | | `x`. Uses up nothing |
| `(group p)` | | all of `p`'s captures, as one vector |
| `(% p)` | `accumulate` | all of `p`'s captures, joined into one string |
| `(drop p)` | | nothing: `p`'s captures are thrown away |
| `(/ p f)` | `replace` | what the function `f` gives for `p`'s captures. If `f` is a map, the last capture is looked up in it. Anything else is captured as it is |
| `(tagged name p)` | | `#name x`, a tagged value for `match`. `x` is `p`'s capture, a vector if there are several, or the text if there are none |
| `($)` | `position` | how many characters into the text we are |
| `(line)`, `(column)` | | the line and column we are at, counting from 1 |

`(<- p)` comes **after** the captures inside it. The functions in `/` run only once the whole pattern has matched, so a branch that is tried and given up has no effects, and a function cannot make the match fail.

```lunula
(peg-match '(capture (* "a" (<- "b"))) "ab")                         ;; => ["b" "ab"]
(peg-match ''(some :d) "12")                                         ;; => ["12"]
(peg-match '(* (number :h+ 16) " " (number (* :d+ "." :d+))) "ff 1.5")  ;; => [255 1.5]
(peg-match '(% (some (+ (* "\\n" (constant "\n")) (<- 1)))) "a\\nb")    ;; => ["a\nb"]
(peg-match '(accumulate (* (<- 1) "-" (<- 1))) "a-b")                ;; => ["ab"]
(peg-match '(* (drop (<- 1)) (<- 1)) "ab")                           ;; => ["b"]
(peg-match '(replace "~" :tilde) "~")                                ;; => [:tilde]
(peg-match '(some (+ (tagged num (number :d+)) (tagged word :a+) :s)) "moon 42")  ;; => [#word "moon" #num 42]
(peg-match '(* :a+ ($) " " (position)) "moon x")                     ;; => [4 5]
(peg-match '(* (thru "\n") 1 (line) (column)) "ab\ncd")              ;; => [2 2]
```

### Referring back

A capture can be given a name, a **tag**, by writing a keyword at the end: `(<- p :q)`. It works for `<-`, `group`, `%`, `constant`, `/`, `tagged`, `$`, `line`, `column` and `->`; for `number` it comes after the base, `(number p 10 :q)`.

| Pattern | Also written | |
|---|---|---|
| `(backmatch :q)` | | matches the same text that was captured as `:q` |
| `(-> :q)` | `backref` | captures what was captured as `:q` again. Uses up nothing |

```lunula
(peg-match '(* (<- (set "'\"") :q) (<- (to (backmatch :q)))) "\"it's\"")   ;; => ["\"" "it's"]
(peg-match '(* (<- :a :x) "-" (-> :x)) "a-")                                ;; => ["a" "a"]
(peg-match '(* (<- :a :x) (backref :x) (backmatch :x)) "ab")                ;; => nil
```

### Errors

| Pattern | |
|---|---|
| `(error)` | raises an `:invalid` error that says where in the text it is |
| `(error p)` | if `p` matches, raises the last thing it captured |

Use it as the last choice, to say what is wrong instead of giving `nil`:

```lunula
(def date
  '(* (number (4 :d)) "-"
      (+ (number (2 :d)) (error (constant {:error :date :message "the month needs two digits"})))))

(peg-match date "2026-12")                                    ;; => [2026 12]
(try (peg-match date "2026-1") (catch {:message m} m))        ;; => "the month needs two digits"
(try (peg-match '(* "a" (error)) "ab") (catch {:message m} m))  ;; => "peg: match error at 1"
```

## If you know regular expressions

| Regex | PEG |
|---|---|
| `abc` | `"abc"` |
| `.` | `1` (a newline too) |
| `[abc]`, `[a-z]` | `(set "abc")`, `(range "az")` |
| `[^abc]` | `(if-not (set "abc") 1)` |
| `\d+`, `\s*` | `:d+`, `:s*` |
| `\w` | `(+ :w "_")` |
| `x*`, `x+`, `x?` | `(any x)`, `(some x)`, `(? x)` |
| `x{2,5}` | `(between 2 5 x)` |
| `(x)` | `(<- x)` |
| `.*?x` | `(thru x)` |
| `(?=x)`, `(?!x)` | `(> x)`, `(! x)` |
| `^x$` | `(* x -1)` |
| `\1` | `(backmatch :tag)` |

If you know Janet, this is nearly its PEG dialect; the [Janet guide](from-janet.md#pegs-janets-dialect-with-differences) lists the differences.
