local marker = {}
local vm = {stack = {marker, 7, 3}, limit = 3}
assert(op.apply(vm) and #vm.stack == 2 and vm.stack[1] == marker and vm.stack[2] == 56)
vm.stack = {142, -3}
assert(op.apply(vm) and vm.stack[1] == 17)
vm.stack = {-1, -1}
assert(op.apply(vm) and vm.stack[1] == 9223372036854775807)
vm.stack = {1, 64}
assert(op.apply(vm) and vm.stack[1] == 0)
vm.stack = {1, -64}
assert(op.apply(vm) and vm.stack[1] == 0)
vm.stack = {7, 3.0}
local ok, err = op.apply(vm)
assert(ok == nil and err == "typecheck" and vm.stack[1] == 7 and vm.stack[2] == 3.0)
vm.stack = {false}
ok, err = op.apply(vm)
assert(ok == nil and err == "stackunderflow" and vm.stack[1] == false)
return true
