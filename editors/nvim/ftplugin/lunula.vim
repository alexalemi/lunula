" Lunula: a Lisp; indent and edit like one.
if exists('b:did_ftplugin') | finish | endif
let b:did_ftplugin = 1
setlocal lisp autoindent
setlocal iskeyword=@,48-57,_,-,?,!,*,+,/,<,>,=,%,$,.,124
setlocal comments=:;;,:; commentstring=;\ %s
setlocal lispwords=def,defn,defmacro,defc,fn,let,do,when,while,for,match,try,catch,cond,if,with,with-state,with-out-str,lazy
let b:undo_ftplugin = 'setlocal lisp< autoindent< iskeyword< comments< commentstring< lispwords<'

