if exists('b:current_syntax')
  finish
endif
syn case match
syn keyword jymlKeyword let rec and in fun if then else match with when type of module struct sig end val open as external import
syn keyword jymlBoolean true false
syn keyword jymlType int float bool char string bytes unit list array ref option result Node Element Fragment Template DOM Handle Selector XPath Attribute Event Listener Promise
syn match jymlConstructor /\<[A-Z][[:alnum:]_']*/
syn match jymlTypeVariable /'[[:alpha:]_][[:alnum:]_]*/
syn match jymlNumber /\<\%(0[xX][[:xdigit:]_]\+\|0[oO][0-7_]\+\|0[bB][01_]\+\|\d[0-9_]*\%(\.[0-9_]\+\)\?\%([eE][+-]\=[0-9_]\+\)\?\)\>/
syn match jymlOperator /[+*/<>=!&|^~@:-]\+/
syn keyword jymlOperator mod
syn match jymlEscape /\\\%([nrt0"'\\]\|x[[:xdigit:]]\{2}\|u{[[:xdigit:]]\{1,6}}\)/ contained
syn match jymlCharacter /'\%([^'\\]\|\\\%([nrt0"'\\]\|x[[:xdigit:]]\{2}\|u{[[:xdigit:]]\{1,6}}\)\)'/ contains=jymlEscape
syn region jymlString start=/\%(\<b\)\="/ skip=/\\./ end=/"/ contains=jymlEscape
syn keyword jymlTodo TODO FIXME XXX NOTE contained
syn region jymlComment start=/(\*/ end=/\*)/ contains=jymlComment,jymlTodo,@Spell

syn cluster jymlML contains=jymlKeyword,jymlBoolean,jymlType,jymlConstructor,jymlTypeVariable,jymlNumber,jymlOperator,jymlCharacter,jymlString,jymlComment,jymlMarkup,jymlCss,jymlXPath
syn region jymlRecord contained transparent start=/{/ end=/}/ contains=@jymlML,jymlRecord
syn region jymlHole contained matchgroup=jymlEmbedded start=/\${/ end=/}/ contains=@jymlML,jymlRecord

syn region jymlMarkup matchgroup=jymlEmbedded start=/\<\%(html\|dom\)\>\_s*{/ skip=/\\./ end=/}/ contains=jymlMarkupBrace,jymlHole,jymlTag,jymlMarkupComment,jymlEntity
syn region jymlMarkupBrace contained transparent start=/{/ skip=/\\./ end=/}/ contains=jymlMarkupBrace,jymlHole,jymlTag,jymlMarkupComment,jymlEntity
syn region jymlMarkupComment contained start=/<!--/ end=/-->/
syn region jymlTag contained matchgroup=jymlTagName start=+<\%(/\)\=[A-Za-z][A-Za-z0-9-]*+ end=/>/ contains=jymlAttribute,jymlEvent,jymlAttributeString,jymlHole,jymlEntity
syn match jymlAttribute /\<[A-Za-z][A-Za-z0-9_-]*/ contained
syn match jymlEvent /\<on:\%(click\|input\|keydown\|submit\)\>/ contained
syn region jymlAttributeString contained start=/"/ skip=/\\./ end=/"/ contains=jymlHole,jymlEntity
syn region jymlAttributeString contained start=/'/ skip=/\\./ end=/'/ contains=jymlHole,jymlEntity
syn match jymlEntity /&\%([[:alnum:]]\+\|#[0-9]\+\|#[xX][[:xdigit:]]\+\);/ contained

syn region jymlCss matchgroup=jymlEmbedded start=/\<css\>\_s*{/ skip=/\\./ end=/}/ contains=jymlCssComment,jymlCssString,jymlCssSelector,jymlQueryOperator
syn region jymlCssComment contained start=+/\*+ end=+\*/+
syn region jymlCssString contained start=/"/ skip=/\\./ end=/"/
syn region jymlCssString contained start=/'/ skip=/\\./ end=/'/
syn match jymlCssSelector /\%([.#]\|:\)[[:alnum:]_-]\+/ contained
syn region jymlXPath matchgroup=jymlEmbedded start=/\<xpath\>\_s*{/ end=/}/ contains=jymlXPathString,jymlXPathName,jymlQueryOperator
syn region jymlXPathString contained start=/"/ end=/"/
syn region jymlXPathString contained start=/'/ end=/'/
syn match jymlXPathName /\%(@\)\=[[:alpha:]_][[:alnum:]_:-]*/ contained
syn match jymlQueryOperator #[][/>+~|=*]# contained
syn sync fromstart

hi def link jymlKeyword Keyword
hi def link jymlBoolean Boolean
hi def link jymlType Type
hi def link jymlConstructor Type
hi def link jymlTypeVariable Type
hi def link jymlNumber Number
hi def link jymlOperator Operator
hi def link jymlEscape SpecialChar
hi def link jymlCharacter Character
hi def link jymlString String
hi def link jymlTodo Todo
hi def link jymlComment Comment
hi def link jymlEmbedded Special
hi def link jymlTagName Statement
hi def link jymlAttribute Identifier
hi def link jymlEvent Function
hi def link jymlAttributeString String
hi def link jymlEntity SpecialChar
hi def link jymlMarkupComment Comment
hi def link jymlCssComment Comment
hi def link jymlCssString String
hi def link jymlCssSelector Identifier
hi def link jymlXPathString String
hi def link jymlXPathName Identifier
hi def link jymlQueryOperator Operator
let b:current_syntax = 'jyml'
