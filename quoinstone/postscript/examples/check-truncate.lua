local vm = {stack = {}, limit = 1}
local ok, err = op.apply(vm)
assert(not ok and err == "stackunderflow")
vm.stack = {false}
ok, err = op.apply(vm)
assert(not ok and err == "typecheck" and vm.stack[1] == false)
vm.stack = {17}
assert(op.apply(vm) and vm.stack[1] == 17 and math.type(vm.stack[1]) == "integer")
vm.stack = {false, -3.9}
assert(op.apply(vm) and vm.stack[1] == false and vm.stack[2] == -3.0 and math.type(vm.stack[2]) == "float")
vm.stack = {3.9}
assert(op.apply(vm) and vm.stack[1] == 3.0 and math.type(vm.stack[1]) == "float")
return true
