local vm = {stack = {}, limit = 10}
function vm.composite_kind(a) if type(a) == "table" then return a.kind end end
install(vm)
local ok, err = op.apply(vm)
assert(not ok and err == "stackunderflow")
vm.stack = {false}
ok, err = op.apply(vm)
assert(not ok and err == "typecheck")
local data = {7, 0, 0, 0, 0, 0, 0, 8}
local m = {kind = "array", writable = false, offset = 1, length = 6, data = data}
vm.stack = {false, m}
ok, err = op.apply(vm)
assert(not ok and err == "invalidaccess" and data[2] == 0)
m.writable = true
m.length = 5
ok, err = op.apply(vm)
assert(not ok and err == "rangecheck" and data[2] == 0)
m.length = 6
assert(op.apply(vm) and vm.stack[1] == false and vm.stack[2] == m)
assert(data[1] == 7 and data[2] == 1 and data[5] == 1 and data[8] == 8)
return true
