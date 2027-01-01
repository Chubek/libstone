.macro swap_twice left,right
%%begin:
    xchg \left, \right
    xchg \left, \right
.endmacro
!swap_twice rax,rbx
.scriptmacro invert ccamr r
local reg=extens1bl("archasm.arg",1)
return { {kind="instruction",text="not "..reg} }
.endscript
!invert rax
.template lazuli
[{"kind"=>"instruction","text"=>"bswap rax"}]
.endscript
