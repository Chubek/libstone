if exists('b:did_ftplugin')
  finish
endif
let b:did_ftplugin = 1

setlocal shiftwidth=2 softtabstop=-1 expandtab
setlocal commentstring=;\ %s comments=:;
setlocal formatoptions-=t
setlocal iskeyword+=45,63,36
setlocal suffixesadd+=.am8
let b:undo_ftplugin = 'setlocal shiftwidth< softtabstop< expandtab< commentstring< comments< formatoptions< iskeyword< suffixesadd< include<'
let &l:include = '^\s*(import\s\+"\zs[^"]\+'
