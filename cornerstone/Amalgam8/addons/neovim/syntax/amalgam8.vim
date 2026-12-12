if exists('b:current_syntax')
  finish
endif
syn case match
syn iskeyword @,48-57,_,45,63,36
syn keyword am8Module library module import export include use native
syn keyword am8Decl declarations def type record enum fn extern var cli cpp-type
syn keyword am8Stage syntax stage stage-bind stage-fn lambda equal? list quote quasiquote splice splice-list fresh
syn keyword am8Statement block let set if while return expr
syn keyword am8Builtin call field ptr-field index string raw c cpp
syn keyword am8Type void char short int long float double signed unsigned bool size_t ptrdiff_t ptr const volatile array function
syn keyword am8Boolean true false
syn match am8Type '\<u\?int\%(8\|16\|32\|64\)_t\>'
syn match am8Capture '\$[A-Za-z_][A-Za-z_0-9-]*'
syn match am8Qualified '\<[A-Za-z_]\w*\.[A-Za-z_]\w*\>'
syn match am8Delimiter '[()]'
syn match am8Operator '\%((\s*\)\@<=[+*/%<>=!&|^~-]\+\ze\%(\s\|[()]\|$\)'
syn match am8Number '\v%(^|[[:space:]()])@<=[+-]?%(0[xX]\x+%(\.\x*)?%([pP][+-]?\d+)?|%(\d+%(\.\d*)?|\.\d+)%([eE][+-]?\d+)?)[uUlLfF]*%($|[[:space:]();])@='
syn keyword am8Todo TODO FIXME XXX NOTE contained
syn match am8Comment ';.*$' contains=am8Todo,@Spell
syn region am8String start=+"+ skip=+\\\\\|\\"+ end=+"+ contains=am8Escape,am8BadEscape
syn match am8BadEscape '\\.' contained
syn match am8Escape '\\[nrt"\\]' contained
syn sync fromstart

hi def link am8Module Include
hi def link am8Decl Keyword
hi def link am8Stage Macro
hi def link am8Statement Statement
hi def link am8Builtin Function
hi def link am8Type Type
hi def link am8Boolean Boolean
hi def link am8Capture Identifier
hi def link am8Qualified Identifier
hi def link am8Delimiter Delimiter
hi def link am8Operator Operator
hi def link am8Number Number
hi def link am8Todo Todo
hi def link am8Comment Comment
hi def link am8String String
hi def link am8Escape SpecialChar
hi def link am8BadEscape Error
let b:current_syntax = 'amalgam8'
