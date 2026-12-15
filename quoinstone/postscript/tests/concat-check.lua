local vm = {stack = {}, graphics = {current = {ctm = {1, 2, 3, 4, 6, 7}}}}
function vm.composite_kind(v) if type(v) == "table" then return v.kind end end
local ok, err = op.apply(vm)
assert(not ok and err == "stackunderflow")
local a = {kind="array", readable=true, data={2,0,0,3,4,5}, offset=0, length=6}
vm.stack = {false, a}
assert(op.apply(vm) and #vm.stack == 1 and vm.stack[1] == false)
local m = vm.graphics.current.ctm
assert(m[1] == 2 and m[2] == 4 and m[3] == 9 and m[4] == 12)
assert(m[5] == 25 and m[6] == 35 and a.data[5] == 4)
a.readable = false
vm.stack = {false, a}
ok, err = op.apply(vm)
assert(not ok and err == "invalidaccess" and vm.graphics.current.ctm == m)
a.readable = true
a.data[3] = false
ok, err = op.apply(vm)
assert(not ok and err == "typecheck" and vm.graphics.current.ctm == m)
a.data[3] = 0
a.data[1] = 1e308
ok, err = op.apply(vm)
assert(not ok and err == "rangecheck" and vm.graphics.current.ctm == m)
return true
