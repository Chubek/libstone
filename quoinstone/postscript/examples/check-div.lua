local vm = {stack = {}}
local ok, e = op.apply(vm)
assert(not ok and e == "stackunderflow")
vm.stack = {false, 0}
ok, e = op.apply(vm)
assert(not ok and e == "typecheck" and vm.stack[1] == false)
vm.stack = {false, 3, 0}
ok, e = op.apply(vm)
assert(not ok and e == "undefinedresult" and vm.stack[1] == false and #vm.stack == 3)
vm.stack = {4, 2}
assert(op.apply(vm) and vm.stack[1] == 2.0 and math.type(vm.stack[1]) == "float")
vm.stack = {-5.0, 2}
assert(op.apply(vm) and vm.stack[1] == -2.5 and math.type(vm.stack[1]) == "float")
vm.stack = {1e308, 0.1}
ok, e = op.apply(vm)
assert(not ok and e == "undefinedresult" and #vm.stack == 2)
return true
