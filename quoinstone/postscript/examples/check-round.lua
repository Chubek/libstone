local vm = {stack = {}, limit = 1}
local ok, err = op.apply(vm)
assert(not ok and err == "stackunderflow")
vm.stack = {false}
ok, err = op.apply(vm)
assert(not ok and err == "typecheck" and vm.stack[1] == false)
vm.stack = {17}
assert(op.apply(vm) and vm.stack[1] == 17 and math.type(vm.stack[1]) == "integer")
vm.stack = {false, -6.5}
assert(op.apply(vm) and vm.stack[1] == false and vm.stack[2] == -6.0 and math.type(vm.stack[2]) == "float")
vm.stack = {6.5}
assert(op.apply(vm) and vm.stack[1] == 7.0 and math.type(vm.stack[1]) == "float")
vm.stack = {-6.6}
assert(op.apply(vm) and vm.stack[1] == -7.0)
return true
