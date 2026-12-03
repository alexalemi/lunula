" Lunula: a Lisp; indent and edit like one.
if exists('b:did_ftplugin') | finish | endif
let b:did_ftplugin = 1
setlocal lisp autoindent
setlocal iskeyword=@,48-57,_,-,?,!,*,+,/,<,>,=,%,$,.,124
setlocal comments=:;;,:; commentstring=;\ %s
setlocal lispwords=def,defn,defmacro,defop,defc,fn,let,loop,do,when,while,for,match,handle,try,catch,finally,cond,if,alone,in-world,lazy
let b:undo_ftplugin = 'setlocal lisp< autoindent< iskeyword< comments< commentstring< lispwords<'

