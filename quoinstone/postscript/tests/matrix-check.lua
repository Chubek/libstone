local vm = {stack = {false}, limit = 2, currentglobal = true}
function vm.composite_new(kind, n)
  return {kind = kind, data = {}, offset = 0, length = n, global = vm.currentglobal}
end
assert(op.apply(vm))
local m = vm.stack[2]
assert(vm.stack[1] == false and m.kind == "array" and m.length == 6 and m.global)
assert(m.data[1] == 1 and m.data[2] == 0 and m.data[3] == 0)
assert(m.data[4] == 1 and m.data[5] == 0 and m.data[6] == 0)
local ok, err = op.apply(vm)
assert(not ok and err == "stackoverflow" and vm.stack[2] == m)
vm.stack = {}
assert(op.apply(vm) and vm.stack[1] ~= m)
return true
