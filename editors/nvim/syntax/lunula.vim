" Lunula syntax. Special forms are the fifteen the core has; the rest are prelude macros and functions.
if exists('b:current_syntax') | finish | endif
syn iskeyword @,48-57,_,-,?,!,*,+,/,<,>,=,%,$,.,124

syn keyword lunulaSpecial quote quasiquote if do let fn def defmacro try catch with
syn keyword lunulaDefine defn defc
syn keyword lunulaMacro and or when while cond for match lazy ->
syn keyword lunulaBoolean true false
syn keyword lunulaNil nil
syn keyword lunulaFunc abs all-results answer apply apply-map assoc assoc-in check compare concat conj contains? count dec deref digest dissoc drop
syn keyword lunulaFunc empty? entries eval even? every? filter first force frequencies gensym get get-in group-by hash hash-map
syn keyword lunulaFunc identity inc into iterate keep keys keyword last lazy? lfilter lines list lmap lrest ltake map map? mapcat max
syn keyword lunulaFunc memoize min mod name native neg? nil? not not= nth odd? ord owned parse-int peek peg-find peg-find-all peg-match
syn keyword lunulaFunc peg-replace peg-replace-all pop pos? pr-str quot raise range reduce rem remove repeat rest reverse second
syn keyword lunulaFunc run set slice some sort sort-by split sqrt str subs sum symbol tag tagged take type untag yields escape attempt coroutine resume first-result all-results hold answer
syn keyword lunulaFunc update update-in vals vector vector? zero? reset! swap! with-out-str freeze thaw
syn match lunulaImplicit "\*[a-zA-Z0-9?!-]\+\*"
syn match lunulaFunc "\%(\s\|(\|\[\)\@<=\%(+\|-\|\*\|/\|<=\|>=\|<\|>\|=\)\ze\%(\s\|)\|]\)"

syn match lunulaKeyword ":\k\+"
syn match lunulaTag "#[a-zA-Z][^ \t\n()\[\]{}\"]*"
syn match lunulaNumber "\<-\=\d\+\%(\.\d\+\)\=\%([eE][-+]\=\d\+\)\=\>"
syn match lunulaNumber "##\%(NaN\|Inf\|-Inf\)"
syn match lunulaInOut "&\ze\k"
syn match lunulaQuote "\%(\~@\|['`\~@]\)"
syn match lunulaGensym "\k\+#\>"
syn region lunulaString start=/"/ skip=/\\\\\|\\"/ end=/"/ contains=lunulaEscape
syn match lunulaEscape contained "\\."
syn region lunulaRawString start=/#"/ end=/"/
syn match lunulaComment ";.*$" contains=@Spell
syn region lunulaDiscard start="#_" end="\ze\s"

syn cluster lunulaTop contains=TOP
syn region lunulaList matchgroup=lunulaParen start="(" end=")" contains=@lunulaTop
syn region lunulaVector matchgroup=lunulaParen start="\[" end="]" contains=@lunulaTop
syn region lunulaMap matchgroup=lunulaParen start="#\={" end="}" contains=@lunulaTop

hi def link lunulaSpecial Statement
hi def link lunulaDefine Define
hi def link lunulaMacro Macro
hi def link lunulaFunc Function
hi def link lunulaBoolean Boolean
hi def link lunulaNil Constant
hi def link lunulaKeyword Constant
hi def link lunulaTag Type
hi def link lunulaNumber Number
hi def link lunulaInOut Special
hi def link lunulaImplicit Identifier
hi def link lunulaQuote SpecialChar
hi def link lunulaGensym Identifier
hi def link lunulaString String
hi def link lunulaRawString String
hi def link lunulaEscape SpecialChar
hi def link lunulaComment Comment
hi def link lunulaDiscard Comment
hi def link lunulaParen Delimiter
let b:current_syntax = 'lunula'
