local marker, shared = {}, {}
local vm = {stack = {}, mark = marker, limit = 20}
vm.scalar_value = function(value) return value end
local ok, err
if op.name == "dup" then
  vm.stack = {false, shared}
  assert(op.apply(vm) and #vm.stack == 3 and vm.stack[2] == shared and vm.stack[3] == shared)
  vm.limit = 3
  ok, err = op.apply(vm)
  assert(not ok and err == "stackoverflow" and #vm.stack == 3)
  vm.stack = {}
  ok, err = op.apply(vm)
  assert(not ok and err == "stackunderflow")
elseif op.name == "exch" then
  vm.stack = {shared, false, 0}
  assert(op.apply(vm) and vm.stack[1] == shared and vm.stack[2] == 0 and vm.stack[3] == false)
  vm.stack = {false}
  ok, err = op.apply(vm)
  assert(not ok and err == "stackunderflow" and vm.stack[1] == false)
elseif op.name == "pop" then
  vm.stack = {shared, false}
  assert(op.apply(vm) and #vm.stack == 1 and vm.stack[1] == shared)
  vm.stack = {}
  ok, err = op.apply(vm)
  assert(not ok and err == "stackunderflow")
elseif op.name == "clear" then
  vm.stack = {false, marker, shared}
  assert(op.apply(vm) and #vm.stack == 0)
  assert(op.apply(vm) and #vm.stack == 0)
elseif op.name == "count" then
  vm.stack = {false, shared}
  assert(op.apply(vm) and vm.stack[3] == 2 and vm.stack[2] == shared)
  vm.limit = 3
  ok, err = op.apply(vm)
  assert(not ok and err == "stackoverflow" and #vm.stack == 3)
elseif op.name == "index" then
  vm.stack = {false, shared, 1}
  assert(op.apply(vm) and vm.stack[3] == false and vm.stack[2] == shared)
  vm.stack = {shared, -1}
  ok, err = op.apply(vm)
  assert(not ok and err == "rangecheck" and vm.stack[2] == -1)
  vm.stack = {shared, 2}
  ok, err = op.apply(vm)
  assert(not ok and err == "stackunderflow" and vm.stack[2] == 2)
  vm.stack = {shared, 1.0}
  ok, err = op.apply(vm)
  assert(not ok and err == "typecheck")
  vm.stack = {}
  ok, err = op.apply(vm)
  assert(not ok and err == "stackunderflow")
elseif op.name == "roll" then
  vm.stack = {shared, false, 3, 4, 3, -1}
  assert(op.apply(vm))
  assert(#vm.stack == 4 and vm.stack[1] == shared and vm.stack[2] == 3 and vm.stack[3] == 4 and vm.stack[4] == false)
  vm.stack = {shared, 0, 5}
  assert(op.apply(vm) and #vm.stack == 1 and vm.stack[1] == shared)
  vm.stack = {shared, -1, 0}
  ok, err = op.apply(vm)
  assert(not ok and err == "rangecheck" and #vm.stack == 3)
  vm.stack = {shared, 2, 0}
  ok, err = op.apply(vm)
  assert(not ok and err == "stackunderflow" and #vm.stack == 3)
  vm.stack = {shared, 1, false}
  ok, err = op.apply(vm)
  assert(not ok and err == "typecheck" and #vm.stack == 3)
elseif op.name == "mark" or op.name == "[" or op.name == "true" or op.name == "false" then
  vm.stack = {shared}
  assert(op.apply(vm) and #vm.stack == 2 and vm.stack[1] == shared)
  if op.name == "true" then assert(vm.stack[2] == true)
  elseif op.name == "false" then assert(vm.stack[2] == false)
  else assert(vm.stack[2] == marker) end
  vm.limit = 2
  ok, err = op.apply(vm)
  assert(not ok and err == "stackoverflow" and #vm.stack == 2)
elseif op.name == "cleartomark" or op.name == "counttomark" then
  vm.stack = {shared, marker, false, marker, false}
  assert(op.apply(vm))
  if op.name == "cleartomark" then
    assert(#vm.stack == 3 and vm.stack[1] == shared and vm.stack[2] == marker and vm.stack[3] == false)
  else
    assert(#vm.stack == 6 and vm.stack[6] == 1 and vm.stack[5] == false)
    vm.limit = 6
    ok, err = op.apply(vm)
    assert(not ok and err == "stackoverflow" and #vm.stack == 6)
  end
  vm.stack = {shared, false}
  ok, err = op.apply(vm)
  assert(not ok and err == "unmatchedmark" and #vm.stack == 2 and vm.stack[2] == false)
else
  assert(false)
end
return true
