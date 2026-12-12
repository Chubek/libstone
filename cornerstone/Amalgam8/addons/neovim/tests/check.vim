set nocompatible
let s:root = expand('<sfile>:p:h:h')
execute 'set runtimepath^=' . fnameescape(s:root)
filetype plugin indent on
syntax enable
execute 'edit ' . fnameescape(s:root . '/../../examples/Generator.am8')
call assert_equal('amalgam8', &filetype)
call assert_equal('amalgam8', b:current_syntax)
call assert_equal('; %s', &commentstring)
call assert_equal(2, shiftwidth())
call assert_equal('am8Stage', synIDattr(synID(3, 5, 1), 'name'))
enew!
execute 'file ' . fnameescape(tempname() . '.am8')
doautocmd BufNewFile
call assert_equal('amalgam8', &filetype)
call setline(1, ['(library Demo', '; (((', '(stage-bind x -42)', '(syntax (id $x) $x)',
      \ '(c "foo(\";)', '   literal ) ;")', '(fn int f ()', '(block', '(return (+ 1 2))', ') )', ')'])
normal! gg=G
call assert_equal([0,2,2,2,2,3,2,4,6,2,0], map(range(1,11), 'indent(v:val)'))
for [ln, token, group] in [[2,';', 'Comment'], [3,'-42','Number'], [4,'$x','Capture'],
      \ [5,';', 'String'], [6,'literal','String'], [7,'int','Type'], [9,'+','Operator']]
  let col = stridx(getline(ln), token) + 1
  call assert_equal('am8'.group, synIDattr(synID(ln, col, 1), 'name'), token)
endfor
setlocal filetype=text
call assert_notequal('GetAmalgam8Indent(v:lnum)', &indentexpr)
call assert_notequal('; %s', &commentstring)
if !empty(v:errors)
  for err in v:errors
    echomsg err
  endfor
  cquit
endif
qa!
