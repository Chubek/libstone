if exists('b:current_syntax')
  finish
endif
syntax case match
syntax keyword yantlrTodo TODO FIXME XXX NOTE contained
syntax match yantlrEscape /\\./ contained
syntax region yantlrString start=/"/ skip=/\\./ end=/"/ oneline contains=yantlrEscape
syntax match yantlrNumber /-\=\<\d\+\%(\.\d\+\)\=\%([eE][+-]\=\d\+\)\=\>/
syntax keyword yantlrBoolean true false
syntax match yantlrDelimiter /[][(){};,]/
syntax match yantlrComment +//.*$+ contains=yantlrTodo,@Spell
syntax region yantlrComment start=+/\*+ end=+\*/+ contains=yantlrTodo,@Spell
syntax keyword yantlrKeyword intermediary
syntax keyword yantlrKeyword set nextgroup=yantlrBinding skipwhite skipnl
syntax match yantlrBinding /[A-Za-z_]\w*/ contained
syntax keyword yantlrNull null
syntax match yantlrNamespace /\<[A-Za-z_]\w*\ze\%(\[\|::\)/
syntax match yantlrForm /\%(::\)\@<=[A-Za-z_]\w*/
syntax match yantlrField /\.\@<=[A-Za-z_]\w*/
syntax match yantlrOperator /::\|!\|->\|\\/
syntax match yantlrInfix /`[^`\n]\+`/
syntax match yantlrLambda /\\\@<=[A-Za-z_]\w*\%(\s\+[A-Za-z_]\w*\)*\ze\s*->/

syntax sync fromstart
highlight default link yantlrTodo Todo
highlight default link yantlrEscape SpecialChar
highlight default link yantlrString String
highlight default link yantlrNumber Number
highlight default link yantlrBoolean Boolean
highlight default link yantlrDelimiter Delimiter
highlight default link yantlrComment Comment
highlight default link yantlrNamespace Include
highlight default link yantlrForm Function
highlight default link yantlrKeyword Keyword
highlight default link yantlrBinding Identifier
highlight default link yantlrNull Constant
highlight default link yantlrField Identifier
highlight default link yantlrOperator Operator
highlight default link yantlrInfix Function
highlight default link yantlrLambda Identifier
let b:current_syntax = 'yantlr'
