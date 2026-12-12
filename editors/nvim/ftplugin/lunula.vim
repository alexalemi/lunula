" Lunula: a Lisp; indent and edit like one.
if exists('b:did_ftplugin') | finish | endif
let b:did_ftplugin = 1
setlocal autoindent
setlocal iskeyword=@,48-57,_,-,?,!,*,+,/,<,>,=,%,$,.,124
setlocal comments=:;;,:; commentstring=;\ %s
setlocal lispwords=def,defn,defmacro,defmethod,defc,native,fn,if,if-not,if-let,let,when,when-not,when-let,when-some,doseq,for,case,match,catch,hold,ensure,do,cond,try,escape,yields,all-results,first-result,answer,run,generate,comment,while,with-out-str,lazy
let b:undo_ftplugin = 'setlocal autoindent< iskeyword< comments< commentstring< lispwords<'

