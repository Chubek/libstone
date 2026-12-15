local vm = {stack = {false}, limit = 1}
install(vm)
local ok, err = op.apply(vm)
assert(not ok and err == "stackoverflow" and vm.stack[1] == false)
vm.limit = 2
assert(op.apply(vm) and vm.stack[1] == false and vm.stack[2] == 1)
return true
