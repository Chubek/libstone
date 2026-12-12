local shared = {42}
local vm = {stack = {false, shared}, limit = 3}
assert(op.apply(vm))
assert(#vm.stack == 3 and vm.stack[1] == false)
assert(vm.stack[2] == shared and vm.stack[3] == shared)
local ok, err = op.apply(vm)
assert(ok == nil and err == "stackoverflow" and #vm.stack == 3)
vm.stack = {}
ok, err = op.apply(vm)
assert(ok == nil and err == "stackunderflow" and #vm.stack == 0)
vm.stack = {false}
assert(op.apply(vm) and #vm.stack == 2 and vm.stack[2] == false)
return true
