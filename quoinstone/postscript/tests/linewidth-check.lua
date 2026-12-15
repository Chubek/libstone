local vm = {stack = {}, limit = 2}
install(vm)
local ok, err = op.apply(vm)
assert(not ok and err == "stackunderflow")
vm.stack = {false}
ok, err = op.apply(vm)
assert(not ok and err == "typecheck" and vm.stack[1] == false)
vm.stack = {false, -2}
assert(op.apply(vm) and #vm.stack == 1 and vm.stack[1] == false)
assert(vm.graphics.current.linewidth == -2)
return true
