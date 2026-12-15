local vm = {stack = {}}
function vm.composite_kind(a)
  if type(a) == "table" then return a.kind end
end
local ok, err = op.apply(vm)
assert(not ok and err == "stackunderflow")
local data = {2, 0, 0, 4, 8, 12}
local m = {kind = "array", readable = true, writable = true,
           data = data, offset = 0, length = 6}
vm.stack = {false, m, m}
assert(op.apply(vm) and #vm.stack == 2 and vm.stack[1] == false and vm.stack[2] == m)
assert(data[1] == 0.5 and data[2] == 0 and data[3] == 0 and data[4] == 0.25)
assert(data[5] == -4 and data[6] == -3)
local bad = {kind = "array", readable = true, writable = true,
             data = {1, 2, 2, 4, 0, 0}, offset = 0, length = 6}
vm.stack = {false, bad, m}
ok, err = op.apply(vm)
assert(not ok and err == "undefinedresult" and vm.stack[2] == bad and vm.stack[3] == m)
assert(data[1] == 0.5 and data[5] == -4)
bad.data[1] = false
ok, err = op.apply(vm)
assert(not ok and err == "typecheck" and data[1] == 0.5)
bad.readable = false
ok, err = op.apply(vm)
assert(not ok and err == "invalidaccess")
return true
