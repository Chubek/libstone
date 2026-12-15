local vm = new(3)
local prefix = {}
local function x(value) return vm.scalar_with_executable(value, true) end
local function binary(a, b, expected)
  vm.stack = {prefix, x(a), x(b)}
  assert(op.apply(vm) and #vm.stack == 2 and vm.stack[1] == prefix and vm.stack[2] == expected)
end
if op.name == "not" then
  vm.stack = {prefix, x(false)}
  assert(op.apply(vm) and vm.stack[1] == prefix and vm.stack[2] == true)
  vm.stack = {prefix, x(0)}
  assert(op.apply(vm) and vm.stack[2] == -1)
  local invalid = x(vm.null)
  vm.stack = {prefix, invalid}
  local ok, err = op.apply(vm)
  assert(not ok and err == "typecheck" and vm.stack[2] == invalid)
else
  if op.name == "bitshift" then
    binary(7, 3, 56)
    binary(142, -3, 17)
  else
    if op.name == "and" then binary(true, false, false); binary(12, 10, 8)
    elseif op.name == "or" then binary(true, false, true); binary(12, 10, 14)
    else binary(true, false, true); binary(12, 10, 6) end
  end
  local a, b = x(false), x(1)
  vm.stack = {prefix, a, b}
  local ok, err = op.apply(vm)
  assert(not ok and err == "typecheck" and vm.stack[1] == prefix and
         vm.stack[2] == a and vm.stack[3] == b)
end
return true
