local marker = {}
local vm = {stack = {marker, true, false}, limit = 3}
assert(op.apply(vm) and #vm.stack == 2 and vm.stack[1] == marker and vm.stack[2] == false)
vm.stack = {12, 10}
assert(op.apply(vm) and vm.stack[1] == 8)
vm.stack = {-1, 0}
assert(op.apply(vm) and vm.stack[1] == 0)
vm.stack = {true, 1}
local ok, err = op.apply(vm)
assert(ok == nil and err == "typecheck" and vm.stack[1] == true and vm.stack[2] == 1)
vm.stack = {1.0, 1}
ok, err = op.apply(vm)
assert(ok == nil and err == "typecheck" and #vm.stack == 2)
vm.stack = {false}
ok, err = op.apply(vm)
assert(ok == nil and err == "stackunderflow" and vm.stack[1] == false)
return true
