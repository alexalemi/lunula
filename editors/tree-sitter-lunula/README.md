# tree-sitter-lunula

A [tree-sitter](https://tree-sitter.github.io/) grammar for Lunula, written from the reader in `lunula.c`.

- `grammar.js` is the grammar; `src/` is what `tree-sitter generate --abi 14` makes of it, checked in so that
  building the parser needs only a C compiler: `cc -shared -fPIC -O2 -Isrc src/parser.c -o lunula.so`.
- `make install` builds it into `~/.local/share/nvim/site/parser/lunula.so`; the queries (highlights, folds,
  injections: `#html "..."` is HTML) are in `editors/nvim/queries/lunula/`.
- `tree-sitter test` runs `test/corpus/`; `tests/treesitter.sh` parses every `.lun` file in the repository and
  checks that it finds no error and as many top-level forms as the reader does.

Nodes: `list`, `vector`, `map`, `set` (`#{}`), `short_fn` (`#()`), `quote`, `quasiquote`, `unquote`,
`unquote_splicing`, `deref`, `tagged` (a `tag` such as `#html` and the form after it), `string` (with
`escape_sequence`), `raw_string` (`#"..."`), `number`, `keyword`, `nil`, `boolean`, `symbol`, `comment`, `shebang`.
