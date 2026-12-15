local vm = {stack = {}}
function vm.composite_kind(v) if type(v) == "table" then return v.kind end end
local function array(data)
  return {kind="array", readable=true, writable=true, data=data, offset=0, length=6}
end
local ok, err = op.apply(vm)
assert(not ok and err == "stackunderflow")
local a = array({2, 0, 0, 3, 4, 5})
local b = array({1, 2, 3, 4, 6, 7})
vm.stack = {false, a, b, a}
assert(op.apply(vm))
assert(#vm.stack == 2 and vm.stack[1] == false and vm.stack[2] == a)
assert(a.data[1] == 2 and a.data[2] == 4 and a.data[3] == 9 and a.data[4] == 12)
assert(a.data[5] == 25 and a.data[6] == 35)
b.readable = false
vm.stack = {false, a, b, a}
ok, err = op.apply(vm)
assert(not ok and err == "invalidaccess" and #vm.stack == 4 and a.data[5] == 25)
b.readable = true
b.data[2] = false
ok, err = op.apply(vm)
assert(not ok and err == "typecheck" and a.data[5] == 25)
b.data[2] = 2
b.data[1] = 1e308
ok, err = op.apply(vm)
assert(not ok and err == "rangecheck" and a.data[5] == 25)
return true
