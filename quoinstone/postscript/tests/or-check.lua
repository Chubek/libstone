local marker = {}
local vm = {stack = {marker, false, false}, limit = 3}
assert(op.apply(vm) and #vm.stack == 2 and vm.stack[1] == marker and vm.stack[2] == false)
vm.stack = {true, false}
assert(op.apply(vm) and vm.stack[1] == true)
vm.stack = {12, 10}
assert(op.apply(vm) and vm.stack[1] == 14)
vm.stack = {false, 0}
local ok, err = op.apply(vm)
assert(ok == nil and err == "typecheck" and vm.stack[1] == false and vm.stack[2] == 0)
vm.stack = {}
ok, err = op.apply(vm)
assert(ok == nil and err == "stackunderflow")
return true
