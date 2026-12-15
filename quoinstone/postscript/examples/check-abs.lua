local vm = {stack = {}}
local ok, e = op.apply(vm)
assert(not ok and e == "stackunderflow")
vm.stack = {false}
ok, e = op.apply(vm)
assert(not ok and e == "typecheck" and vm.stack[1] == false)
vm.stack = {false, math.mininteger}
assert(op.apply(vm) and vm.stack[1] == false and vm.stack[2] == 9223372036854775808.0 and math.type(vm.stack[2]) == "float")
vm.stack = {-4}
assert(op.apply(vm) and vm.stack[1] == 4 and math.type(vm.stack[1]) == "integer")
vm.stack = {-2.5}
assert(op.apply(vm) and vm.stack[1] == 2.5 and math.type(vm.stack[1]) == "float")
return true
