local marker = {}
local vm = {stack = {false, marker}, execution = {marker}}
assert(op.apply(vm))
assert(vm.quit_requested == true)
assert(#vm.stack == 2 and vm.stack[1] == false and vm.stack[2] == marker)
assert(#vm.execution == 1 and vm.execution[1] == marker)
return true
