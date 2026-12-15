local marker = {}
local vm = {stack = {marker, true, true}, limit = 3}
assert(op.apply(vm) and #vm.stack == 2 and vm.stack[1] == marker and vm.stack[2] == false)
vm.stack = {false, true}
assert(op.apply(vm) and vm.stack[1] == true)
vm.stack = {12, 10}
assert(op.apply(vm) and vm.stack[1] == 6)
vm.stack = {0, 1.0}
local ok, err = op.apply(vm)
assert(ok == nil and err == "typecheck" and #vm.stack == 2)
vm.stack = {false}
ok, err = op.apply(vm)
assert(ok == nil and err == "stackunderflow" and vm.stack[1] == false)
return true
