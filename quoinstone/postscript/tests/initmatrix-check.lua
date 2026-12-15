local vm = {stack = {false}}
install(vm)
vm.graphics.current.ctm = {3, 0, 0, 3, 0, 0}
vm.graphics.current.device.default_matrix = {2, 0, 0, 2, 5, 6}
assert(op.apply(vm))
assert(vm.stack[1] == false and vm.graphics.current.ctm[1] == 2)
vm.graphics.current.ctm[1] = 9
assert(vm.graphics.current.device.default_matrix[1] == 2)
return true
