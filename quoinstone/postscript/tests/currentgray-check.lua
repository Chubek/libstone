local vm = {stack = {false}, limit = 1}
install(vm)
local ok, err = op.apply(vm)
assert(not ok and err == "stackoverflow" and vm.stack[1] == false)
vm.limit = 2
assert(op.apply(vm) and vm.stack[1] == false and vm.stack[2] == 0)
vm.stack = {}
vm.graphics.current.colorspace = "DeviceRGB"
vm.graphics.current.color = {1, 0, 0}
assert(op.apply(vm) and vm.stack[1] == 0.3)
vm.stack = {}
vm.graphics.current.colorspace = "DeviceCMYK"
vm.graphics.current.color = {0, 0, 0, 0.25}
assert(op.apply(vm) and vm.stack[1] == 0.75)
return true
