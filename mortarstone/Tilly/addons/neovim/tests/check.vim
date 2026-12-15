set nomore
execute 'set runtimepath^=' . fnameescape(expand('<sfile>:p:h:h'))
filetype plugin indent on
syntax on
execute 'edit ' . fnameescape(tempname() . '.tly')
call assert_equal('tilly', &filetype)
call assert_equal('tilly', get(b:, 'current_syntax', ''))
call assert_equal('-- %s', &commentstring)
call assert_equal(2, shiftwidth())
call setline(1, [
      \ 'G:Import(Grammar){std.parsers.peg};',
      \ 'Proc:Define(name: "demo") {',
      \ 'Grammar:Literal{--};',
      \ '# } ignored',
      \ 'Grammar:Sequence {',
      \ 'Grammar:Literal{(};',
      \ '};',
      \ '};',
      \ '%{$Name=`printf ''}''`}',
      \ ])
function! s:group(line, col) abort
  return synIDattr(synID(a:line, a:col, 1), 'name')
endfunction
call assert_equal('tillyForm', s:group(1, 3))
call assert_equal('tillyRaw', s:group(3, 17))
call assert_equal('tillyComment', s:group(4, 1))
call assert_equal('tillyVariable', s:group(9, 3))
syntax off
silent normal! gg=G
call assert_equal([0, 0, 2, 2, 2, 4, 2, 0, 0], map(range(1, line('$')), 'indent(v:val)'))
setlocal filetype=text
call assert_notequal('GetTillyIndent(v:lnum)', &indentexpr)
if !empty(v:errors)
  for error in v:errors
    echom error
  endfor
  cquit
endif
qa!
