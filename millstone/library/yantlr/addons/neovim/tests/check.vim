set nomore
execute 'set runtimepath^=' . fnameescape(expand('<sfile>:p:h:h'))
filetype plugin indent on
syntax on
execute 'edit ' . fnameescape(tempname() . '.y1')
call assert_equal('yantlr', &filetype)
call assert_equal('yantlr', get(b:, 'current_syntax', ''))
call assert_equal('// %s', &commentstring)
call assert_equal(2, shiftwidth())
call setline(1, [
      \ 'intermediary "Demo";',
      \ 'set Data {',
      \ '"items": [',
      \ '"// }",',
      \ '/* } ] */',
      \ 'true',
      \ ']',
      \ '};',
      \ 'set Answer Services[Array]::Map',
      \ '(\x -> x `mul` x)',
      \ 'Data.items;',
      \ ])
function! s:group(line, col) abort
  return synIDattr(synID(a:line, a:col, 1), 'name')
endfunction
call assert_equal('yantlrKeyword', s:group(1, 1))
call assert_equal('yantlrBinding', s:group(2, 5))
call assert_equal('yantlrString', s:group(4, 3))
call assert_equal('yantlrComment', s:group(5, 4))
call assert_equal('yantlrForm', s:group(9, 29))
call assert_equal('yantlrInfix', s:group(10, 11))
syntax off
silent normal! gg=G
call assert_equal([0, 0, 2, 4, 4, 4, 2, 0, 0, 2, 2], map(range(1, line('$')), 'indent(v:val)'))
setlocal filetype=text
call assert_notequal('GetYANTLRIndent(v:lnum)', &indentexpr)
if !empty(v:errors)
  for error in v:errors
    echom error
  endfor
  cquit
endif
qa!
