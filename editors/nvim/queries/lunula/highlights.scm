;; Lunula highlights (tree-sitter-lunula). Later patterns win over earlier ones.
;; The word lists are those of syntax/lunula.vim.

(symbol) @variable
(keyword) @string.special.symbol
(number) @number
(boolean) @boolean
(nil) @constant.builtin
(string) @string
(raw_string) @string
(escape_sequence) @string.escape
(comment) @comment @spell
(shebang) @keyword.directive
(tag) @attribute

((symbol) @variable.builtin
  (#lua-match? @variable.builtin "^%*[^*]+%*$"))

["(" ")" "[" "]" "{" "}" "#{" "#("] @punctuation.bracket
(quote "'" @operator)
(quasiquote "`" @operator)
(unquote "~" @operator)
(unquote_splicing "~@" @operator)
(deref "@" @operator)

; the head of a call
(list . (symbol) @function.call)

((list . (symbol) @function.builtin)
  (#any-of? @function.builtin
    "abs" "all-results" "answer" "apply" "apply-map" "assoc" "assoc-in" "compare" "concat" "conj" "contains?"
    "count" "dec" "deref" "digest" "dissoc" "drop" "empty?" "ensure" "entries" "eval" "even?" "every?"
    "filter" "first" "frequencies" "gensym" "get" "get-in" "group-by" "hash" "hash-map" "identity" "inc"
    "into" "iterate" "keep" "keys" "keyword" "last" "list" "map" "map?" "mapcat" "max" "memoize" "min" "mod"
    "name" "native" "neg?" "nil?" "not" "not=" "nth" "odd?" "ord" "owned" "parse-int" "peek" "peg-find"
    "peg-find-all" "peg-match" "peg-replace" "peg-replace-all" "pop" "pos?" "pr-str" "quot" "raise" "range"
    "reduce" "rem" "remove" "repeat" "rest" "reverse" "second" "run" "generate" "doseq" "set" "slice" "some"
    "sort" "sort-by" "sqrt" "str" "subs" "sum" "symbol" "tag" "tagged" "take" "type" "untag" "yields" "escape"
    "first-result" "hold" "update" "update-in" "vals" "vector" "vector?" "zero?" "reset!" "swap!"
    "with-out-str" "freeze" "thaw"))

((list . (symbol) @keyword)
  (#any-of? @keyword
    "quote" "quasiquote" "if" "do" "let" "fn" "def" "defmacro" "try" "catch" "loop" "recur" "and" "or" "when"
    "cond" "for" "match" "->" "defmethod" "defop" "import" "test" "while" "when-not" "if-not" "if-let"
    "when-let" "case" "hold" "ensure" "escape" "yields" "generate" "run" "answer" "all-results" "first-result"
    "->>" "with-out-str" "lazy" "doc"))

((list . (symbol) @keyword.function)
  (#any-of? @keyword.function "defn" "defc" "defmacro" "defmethod" "defop"))

; the name a definition defines
((list . (symbol) @_def . (symbol) @function)
  (#any-of? @_def "defn" "defmacro" "defc" "defmethod" "defop"))
((list . (symbol) @_def . (symbol) @variable)
  (#eq? @_def "def"))
