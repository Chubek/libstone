local vm = {stack = {false}}
install(vm)
local g = vm.graphics
assert(op.apply(vm) and vm.stack[1] == false)
assert(g.save())
g.current.linewidth = 2
assert(g.save())
g.current.linewidth = 3
assert(op.apply(vm) and g.current.linewidth == expected and #g.saved == depth)
return true
