local vm = {stack = {false}, limit = 10}
install(vm)
local g = vm.graphics
local device = g.device
assert(g.current.device == device and g.current.linewidth == 1)
g.current.path = {{1, 2}}
g.current.clip_stack = {{3}}
assert(op.apply(vm))
assert(vm.stack[1] == false and #g.saved == 1 and #g.current.clip_stack == 0)
g.current.path[1][1] = 9
g.current.linewidth = 4
device.record({shape = {1, 2}})
device.output(false)
device.marks[1].shape[1] = 7
assert(device.pages[1][1].shape[1] == 1)
assert(g.restore() and #g.saved == 0)
assert(g.current.linewidth == 1 and g.current.path[1][1] == 1)
assert(g.current.device == device and device.marks[1].shape[1] == 7)
device.output(true)
assert(#device.pages == 2 and #device.marks == 0)
g.limit = 1
assert(op.apply(vm))
local ok, err = op.apply(vm)
assert(not ok and err == "limitcheck" and #g.saved == 1)
g.current.linewidth = 7
assert(g.restoreall() and g.current.linewidth == 1 and #g.saved == 0)
assert(g.restore() and g.restoreall())
g.saved[1] = {kind = "save", state = g.current}
g.current = {linewidth = 77, device = device}
assert(g.restore() and #g.saved == 1 and g.current.linewidth == 1)
assert(g.restoreall() and #g.saved == 1)
return true
