" Lunula: indented as `lunula fmt` lays it out (lua/lunulaindent.lua): from the tree-sitter parse when the parser is
" installed, else Neovim's Clojure indent (indent/clojure.vim) with fmt's rules on top. Vim's own 'lisp' indent knows
" only ( ) and gets [ ] and { } wrong; Parinfer, which places closing brackets by indentation, then moves them.
if exists('b:did_indent') | finish | endif
runtime! indent/clojure.vim
setlocal nolisp indentexpr=v:lua.require'lunulaindent'.indent()
let b:undo_indent = get(b:, 'undo_indent', '') . ' | setlocal lisp<'
