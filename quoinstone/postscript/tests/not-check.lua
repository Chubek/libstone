local marker = {}
local vm = {stack = {marker, true}, limit = 2}
assert(op.apply(vm) and #vm.stack == 2 and vm.stack[1] == marker and vm.stack[2] == false)
vm.stack = {false}
assert(op.apply(vm) and vm.stack[1] == true)
vm.stack = {0}
assert(op.apply(vm) and vm.stack[1] == -1)
vm.stack = {5}
assert(op.apply(vm) and vm.stack[1] == -6)
vm.stack = {1.0}
local ok, err = op.apply(vm)
assert(ok == nil and err == "typecheck" and vm.stack[1] == 1.0)
vm.stack = {}
ok, err = op.apply(vm)
assert(ok == nil and err == "stackunderflow")
return true
