local vm = {stack = {}}
local ok, e = op.apply(vm)
assert(not ok and e == "stackunderflow")
vm.stack = {false, 0}
ok, e = op.apply(vm)
assert(not ok and e == "typecheck" and vm.stack[1] == false and vm.stack[2] == 0)
vm.stack = {false, math.maxinteger, 1}
assert(op.apply(vm) and vm.stack[1] == false and math.type(vm.stack[2]) == "float" and vm.stack[2] > 0)
vm.stack = {math.mininteger, -1}
assert(op.apply(vm) and math.type(vm.stack[1]) == "float" and vm.stack[1] < 0)
vm.stack = {3, 4}
assert(op.apply(vm) and vm.stack[1] == 7 and math.type(vm.stack[1]) == "integer")
vm.stack = {1, 0.5}
assert(op.apply(vm) and vm.stack[1] == 1.5 and math.type(vm.stack[1]) == "float")
vm.stack = {1e308, 1e308}
ok, e = op.apply(vm)
assert(not ok and e == "undefinedresult" and #vm.stack == 2)
return true
