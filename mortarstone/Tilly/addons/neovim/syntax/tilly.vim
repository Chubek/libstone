if exists('b:current_syntax')
  finish
endif
syntax case match
syntax keyword tillyTodo TODO FIXME XXX NOTE contained
syntax match tillyEscape /\\./ contained
syntax region tillyString start=/"/ skip=/\\./ end=/"/ oneline contains=tillyEscape
syntax match tillyNumber /-\=\<\d\+\%(\.\d\+\)\=\%([eE][+-]\=\d\+\)\=\>/
syntax keyword tillyBoolean true false
syntax match tillyDelimiter /[][(){};,]/
syntax match tillyComment /--.*$\|#[ \t].*$/ contains=tillyTodo,@Spell
syntax match tillyNamespace /\<[A-Za-z_]\w*\ze:[A-Za-z_]/
syntax match tillyForm /:\@<=[A-Za-z_]\w*/
syntax match tillyLabel /\<[A-Za-z_]\w*\ze:\%([A-Za-z_]\)\@!/
syntax match tillyVariable /\$[A-Za-z_]\w*/
syntax match tillyPath /\<[A-Za-z_]\w*\%(\.[A-Za-z_]\w*\)\+/
syntax keyword tillyKeyword as
syntax match tillyMeta /%{\ze\$/
syntax region tillyCommand start=/`/ skip=/\\./ end=/`/ contains=tillyEscape
syntax region tillySingle start=/'/ skip=/\\./ end=/'/ oneline contains=tillyEscape
" Leaf payloads are literal text even when they contain comment markers.
syntax region tillyRaw matchgroup=tillyDelimiter start=/\%(:\%(Literal\|Until\|Regex\|Eval\|System\|Exec\|SystemCall\|LoadLib\)\s*\%(([^()]*)\s*\)\=\)\@100<={/ end=/}/ contains=tillyEscape

syntax sync fromstart
highlight default link tillyTodo Todo
highlight default link tillyEscape SpecialChar
highlight default link tillyString String
highlight default link tillyNumber Number
highlight default link tillyBoolean Boolean
highlight default link tillyDelimiter Delimiter
highlight default link tillyComment Comment
highlight default link tillyNamespace Include
highlight default link tillyForm Function
highlight default link tillyKeyword Keyword
highlight default link tillyLabel Label
highlight default link tillyVariable Identifier
highlight default link tillyPath Include
highlight default link tillyMeta PreProc
highlight default link tillyCommand Special
highlight default link tillySingle String
highlight default link tillyRaw String
let b:current_syntax = 'tilly'
