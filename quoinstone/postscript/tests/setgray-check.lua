local vm = {stack = {}, limit = 5}
install(vm)
local ok, err = op.apply(vm)
assert(not ok and err == "stackunderflow")
vm.stack = {false}
ok, err = op.apply(vm)
assert(not ok and err == "typecheck" and vm.stack[1] == false)
vm.stack = {false, 2}
assert(op.apply(vm) and vm.stack[1] == false and #vm.stack == 1)
assert(vm.graphics.current.colorspace == "DeviceGray" and vm.graphics.current.color[1] == 1)
vm.stack[2] = -1
assert(op.apply(vm) and vm.graphics.current.color[1] == 0)
return true
