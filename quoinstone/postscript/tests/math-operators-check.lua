local name = op.name
local vm = {stack = {}, limit = 10}
local function close(a, b)
  return math.abs(a - b) < 0.0000001
end
local function failure(stack, expected)
  vm.stack = stack
  local ok, err = op.apply(vm)
  assert(ok == nil and err == expected)
end
if name == "rand" or name == "rrand" then
  vm.stack = {false}
  vm.limit = 1
  vm.ps_random_state = 42
  failure(vm.stack, "stackoverflow")
  assert(vm.stack[1] == false and vm.ps_random_state == 42)
  vm.limit = 2
  assert(op.apply(vm))
  assert(vm.stack[1] == false and math.type(vm.stack[2]) == "integer")
  assert(vm.stack[2] >= 0 and vm.stack[2] <= 2147483647)
  if name == "rrand" then assert(vm.stack[2] == 42 and vm.ps_random_state == 42) end
elseif name == "srand" then
  failure({}, "stackunderflow")
  failure({false}, "typecheck")
  failure({1.0}, "typecheck")
  vm.stack = {false, -42}
  assert(op.apply(vm))
  assert(#vm.stack == 1 and vm.stack[1] == false and vm.ps_random_state == 2147483606)
elseif name == "atan" or name == "exp" then
  failure({false}, "stackunderflow")
  assert(vm.stack[1] == false)
  failure({false, 1}, "typecheck")
  assert(vm.stack[1] == false and vm.stack[2] == 1)
  if name == "atan" then
    failure({0, 0}, "undefinedresult")
    assert(vm.stack[1] == 0 and vm.stack[2] == 0)
    vm.stack = {false, -1, 1}
    assert(op.apply(vm) and vm.stack[1] == false and close(vm.stack[2], 315))
    vm.stack = {1, -1}
    assert(op.apply(vm) and close(vm.stack[1], 135))
  else
    failure({-2, 0.5}, "undefinedresult")
    failure({0, -1}, "undefinedresult")
    failure({10, 1000}, "undefinedresult")
    vm.stack = {false, -9, -1}
    assert(op.apply(vm) and vm.stack[1] == false and close(vm.stack[2], -1 / 9))
    vm.stack = {9, 0.5}
    assert(op.apply(vm) and close(vm.stack[1], 3))
  end
  assert(#vm.stack == 1)
else
  failure({}, "stackunderflow")
  failure({false}, "typecheck")
  assert(vm.stack[1] == false)
  if name == "sin" or name == "cos" then
    vm.stack = {false, 450}
    assert(op.apply(vm) and vm.stack[1] == false)
    assert(close(vm.stack[2], name == "sin" and 1 or 0))
  elseif name == "sqrt" then
    failure({-1}, "rangecheck")
    assert(vm.stack[1] == -1)
    vm.stack = {false, 0}
    assert(op.apply(vm) and vm.stack[1] == false and vm.stack[2] == 0)
    vm.stack = {9}
    assert(op.apply(vm) and vm.stack[1] == 3)
  else
    failure({0}, "rangecheck")
    failure({-1}, "rangecheck")
    assert(vm.stack[1] == -1)
    vm.stack = {false, name == "ln" and 1 or 100}
    assert(op.apply(vm) and vm.stack[1] == false)
    assert(close(vm.stack[2], name == "ln" and 0 or 2))
  end
end
return true
