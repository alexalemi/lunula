" Lunula: indented as `lunula fmt` lays it out: Neovim's Clojure indent (indent/clojure.vim) and the one rule of fmt's
" it lacks (lua/lunulaindent.lua). Vim's own 'lisp' indent knows only ( ), and gets [ ] and { } wrong; Parinfer, which
" places closing brackets by indentation, then moves them.
if exists('b:did_indent') | finish | endif
runtime! indent/clojure.vim
setlocal nolisp indentexpr=v:lua.require'lunulaindent'.indent()
let b:undo_indent = get(b:, 'undo_indent', '') . ' | setlocal lisp<'
