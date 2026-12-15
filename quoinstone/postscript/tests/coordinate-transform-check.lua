local vm = {stack = {}, graphics = {current = {ctm = {2, 1, 3, 4, 10, 20}}}}
function vm.composite_kind(a) if type(a) == "table" then return a.kind end end
local function matrix(values)
  return {kind="array", readable=true, writable=true, offset=1, length=6,
          data={false, values[1], values[2], values[3], values[4], values[5], values[6], false}}
end
local ok, err = op.apply(vm)
assert(not ok and err == "stackunderflow")
vm.stack = {false, inputx, inputy}
assert(op.apply(vm))
assert(#vm.stack == 3 and vm.stack[1] == false)
assert(math.abs(vm.stack[2] - resultx) < 1e-10)
assert(math.abs(vm.stack[3] - resulty) < 1e-10)
local m = matrix({2, 1, 3, 4, 10, 20})
vm.stack = {false, inputx, inputy, m}
assert(op.apply(vm) and #vm.stack == 3)
assert(vm.stack[1] == false and math.abs(vm.stack[2] - resultx) < 1e-10)
assert(math.abs(vm.stack[3] - resulty) < 1e-10)
assert(m.data[1] == false and m.data[8] == false)
m.kind = "packedarray"
vm.stack = {false, inputx, inputy, m}
assert(op.apply(vm) and math.abs(vm.stack[2] - resultx) < 1e-10)
m.kind = "array"
vm.stack = {false, inputx, inputy, m}
m.readable = false
ok, err = op.apply(vm)
assert(not ok and err == "invalidaccess" and #vm.stack == 4 and vm.stack[4] == m)
m.readable, m.length = true, 5
ok, err = op.apply(vm)
assert(not ok and err == "rangecheck" and #vm.stack == 4)
m.length, m.data[3] = 6, false
ok, err = op.apply(vm)
assert(not ok and err == "typecheck" and #vm.stack == 4)
vm.stack = {false, false, 1}
ok, err = op.apply(vm)
assert(not ok and err == "typecheck" and vm.stack[1] == false)
if inverse then
  m = matrix({1, 2, 2, 4, 0, 0})
  vm.stack = {false, 1, 2, m}
  ok, err = op.apply(vm)
  assert(not ok and err == "undefinedresult" and #vm.stack == 4)
  vm.graphics.current.ctm = {1, 2, 2, 4, 0, 0}
  vm.stack = {false, 1, 2}
  ok, err = op.apply(vm)
  assert(not ok and err == "undefinedresult" and #vm.stack == 3)
end
return true
