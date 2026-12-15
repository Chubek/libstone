local vm = {stack = {}, limit = 3}
local ok, err = op.apply(vm)
assert(not ok and err == "stackunderflow")
vm.stack = {false}
ok, err = op.apply(vm)
assert(not ok and err == "stackunderflow" and vm.stack[1] == false)
vm.stack = {false, 0}
ok, err = op.apply(vm)
assert(not ok and err == "typecheck" and vm.stack[1] == false and vm.stack[2] == 0)
vm.stack = {5, 0}
ok, err = op.apply(vm)
assert(not ok and err == "undefinedresult" and vm.stack[1] == 5 and vm.stack[2] == 0)
vm.stack = {false, -5, 3}
assert(op.apply(vm) and #vm.stack == 2 and vm.stack[1] == false and vm.stack[2] == -2)
vm.stack = {5, -3}
assert(op.apply(vm) and vm.stack[1] == 2 and math.type(vm.stack[1]) == "integer")
vm.stack = {math.mininteger, -1}
assert(op.apply(vm) and vm.stack[1] == 0 and math.type(vm.stack[1]) == "integer")
vm.stack = {5.0, 3}
ok, err = op.apply(vm)
assert(not ok and err == "typecheck" and #vm.stack == 2)
return true
