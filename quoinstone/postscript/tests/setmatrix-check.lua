local vm = {stack = {}, limit = 10}
function vm.composite_kind(a) if type(a) == "table" then return a.kind end end
install(vm)
local ok, err = op.apply(vm)
assert(not ok and err == "stackunderflow")
local m = {kind = "array", readable = true, length = 6, offset = 0,
           data = {2, 0, 0, 3, 10, 20}}
vm.stack = {false, m}
assert(op.apply(vm) and #vm.stack == 1 and vm.stack[1] == false)
m.data[1] = 9
assert(vm.graphics.current.ctm[1] == 2 and vm.graphics.current.ctm[6] == 20)
m.data[3] = false
vm.stack[2] = m
ok, err = op.apply(vm)
assert(not ok and err == "typecheck" and vm.stack[2] == m)
assert(vm.graphics.current.ctm[1] == 2)
m.readable = false
ok, err = op.apply(vm)
assert(not ok and err == "invalidaccess")
return true
