if exists('b:did_indent')
  finish
endif
let b:did_indent = 1
setlocal nolisp nosmartindent nocindent
setlocal indentexpr=GetAmalgam8Indent(v:lnum)
setlocal indentkeys=o,O,0),!^F
let b:undo_indent = 'setlocal lisp< smartindent< cindent< indentexpr< indentkeys< | unlet! b:am8_scan'

if exists('*GetAmalgam8Indent')
  finish
endif

" Cache the state immediately before the requested line, independently of syntax.
function! GetAmalgam8Indent(lnum) abort
  if !exists('b:am8_scan') || b:am8_scan.tick != b:changedtick
        \ || b:am8_scan.line > a:lnum
    let b:am8_scan = {'line': 1, 'depth': 0, 'quoted': 0, 'tick': b:changedtick}
  endif
  let st = b:am8_scan
  while st.line < a:lnum
    let text = getline(st.line)
    let i = 0
    while i < strlen(text)
      let i = match(text, st.quoted ? '["\\]' : '[();"]', i)
      if i < 0
        break
      endif
      if st.quoted
        if text[i] ==# '\'
          let i += 2
          continue
        endif
        let st.quoted = 0
      elseif text[i] ==# ';'
        break
      elseif text[i] ==# '"'
        let st.quoted = 1
      elseif text[i] ==# '('
        let st.depth += 1
      else
        let st.depth = max([0, st.depth - 1])
      endif
      let i += 1
    endwhile
    let st.line += 1
  endwhile
  if st.quoted
    return -1
  endif
  let leading = matchstr(getline(a:lnum), '^[)[:space:]]*')
  return max([0, st.depth - count(leading, ')')]) * shiftwidth()
endfunction
