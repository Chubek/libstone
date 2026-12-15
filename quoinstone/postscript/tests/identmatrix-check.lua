local vm = {stack = {}}
function vm.composite_kind(a)
  if type(a) == "table" then return a.kind end
end
local ok, err = op.apply(vm)
assert(not ok and err == "stackunderflow")
vm.stack = {false}
ok, err = op.apply(vm)
assert(not ok and err == "typecheck" and vm.stack[1] == false)
local data = {7, 8, 8, 8, 8, 8, 8, 9}
local m = {kind = "array", writable = true, length = 6, offset = 1, data = data}
vm.stack = {false, m}
assert(op.apply(vm) and vm.stack[1] == false and vm.stack[2] == m)
assert(data[1] == 7 and data[2] == 1 and data[3] == 0 and data[4] == 0)
assert(data[5] == 1 and data[6] == 0 and data[7] == 0 and data[8] == 9)
m.writable = false
ok, err = op.apply(vm)
assert(not ok and err == "invalidaccess" and vm.stack[2] == m)
m.writable = true
m.length = 7
ok, err = op.apply(vm)
assert(not ok and err == "rangecheck" and data[8] == 9)
return true
