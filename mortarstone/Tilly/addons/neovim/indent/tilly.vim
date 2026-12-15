if exists('b:did_indent')
  finish
endif
let b:did_indent = 1
setlocal nolisp nocindent nosmartindent autoindent
setlocal indentexpr=GetTillyIndent(v:lnum)
setlocal indentkeys=o,O,0),0],0},!^F
let b:undo_indent = 'setlocal lisp< cindent< smartindent< autoindent< indentexpr< indentkeys< | unlet! b:tilly_scan'
if exists('*GetTillyIndent')
  finish
endif

" Cache lexical state for sequential reindentation, even with syntax off.
function! GetTillyIndent(lnum) abort
  if !exists('b:tilly_scan') || b:tilly_scan.tick != b:changedtick || b:tilly_scan.line > a:lnum
    let b:tilly_scan = {'tick': b:changedtick, 'line': 1, 'depth': 0, 'end': ''}
  endif
  let st = b:tilly_scan
  while st.line < a:lnum
    let text = getline(st.line)
    let i = 0
    while i < strlen(text)
      let c = text[i]
      if !empty(st.end)
        if text[i : i+strlen(st.end)-1] ==# st.end
          let i += strlen(st.end)
          let st.end = ''
          continue
        elseif strlen(st.end) == 1 && st.end !=# '}' && c ==# '\'
          let i += 1
        endif
      elseif text[i:i+1] ==# '--' || text[i:i+1] =~# '^#\s'
        break
      elseif c ==# '"' || c ==# "'" || c ==# '`'
        let st.end = c
      elseif c ==# '{' && strpart(text, 0, i) =~# ':\%(Regex\|Literal\|Until\|Eval\|Exec\|System\|SystemCall\|LoadLib\)\s*\%(([^()]*)\s*\)\=$'
        let st.end = '}'
      elseif c =~# '[[({]'
        let st.depth += 1
      elseif c =~# '[])}]'
        let st.depth = max([0, st.depth - 1])
      endif
      let i += 1
    endwhile
    let st.line += 1
  endwhile
  if !empty(st.end)
    return -1
  endif
  let closing = matchstr(getline(a:lnum), '^\s*\zs[])}]*')
  return max([0, st.depth - strlen(closing)]) * shiftwidth()
endfunction
