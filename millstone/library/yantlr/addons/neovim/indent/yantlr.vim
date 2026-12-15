if exists('b:did_indent')
  finish
endif
let b:did_indent = 1
setlocal nolisp nocindent nosmartindent autoindent
setlocal indentexpr=GetYANTLRIndent(v:lnum)
setlocal indentkeys=o,O,0),0],0},!^F
let b:undo_indent = 'setlocal lisp< cindent< smartindent< autoindent< indentexpr< indentkeys< | unlet! b:yantlr_scan'
if exists('*GetYANTLRIndent')
  finish
endif

" Cache lexical state for sequential reindentation, even with syntax off.
function! GetYANTLRIndent(lnum) abort
  if !exists('b:yantlr_scan') || b:yantlr_scan.tick != b:changedtick || b:yantlr_scan.line > a:lnum
    let b:yantlr_scan = {'tick': b:changedtick, 'line': 1, 'depth': 0, 'pending': 0, 'end': ''}
  endif
  let st = b:yantlr_scan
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
        elseif strlen(st.end) == 1 && c ==# '\'
          let i += 1
        endif
      elseif text[i:i+1] ==# '//'
        break
      elseif text[i:i+1] ==# '/*'
        let st.end = '*/'
        let i += 1
      elseif st.depth == 0 && c ==# ';'
        let st.pending = 0
      elseif st.depth == 0 && !st.pending && text[i:i+12] =~# '^\%(set\|intermediary\)\>'
        let st.pending = 1
      elseif c ==# '"'
        let st.end = c
      elseif c ==# '`'
        let st.end = c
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
  if !st.depth && st.pending && getline(a:lnum) !~# '^\s*\%(set\>\|intermediary\>\|;\)'
    return shiftwidth()
  endif
  let closing = matchstr(getline(a:lnum), '^\s*\zs[])}]*')
  return max([0, st.depth - strlen(closing)]) * shiftwidth()
endfunction
