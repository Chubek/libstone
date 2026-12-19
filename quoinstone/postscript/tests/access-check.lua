-- Run with the skill checker for each access operator, prepending vm.lua
-- wrapped as local new = (function() ... end)().
local vm = new(2)
local function success(value)
  vm.stack = {false, value}
  assert(op.apply(vm))
  assert(#vm.stack == 2 and vm.stack[1] == false)
  return vm.stack[2]
end
local function failure(stack, error_name)
  vm.stack = stack
  local n, operand = #stack, stack[#stack]
  local ok, err = op.apply(vm)
  assert(ok == nil and err == error_name and #stack == n and stack[n] == operand)
  if n == 2 then assert(stack[1] == false) end
end

failure({}, "stackunderflow")
failure({false, 0}, "typecheck")
failure({false, vm.composite_new("gstate", 1)}, "typecheck")
for _, kind in ipairs({"array", "packedarray", "file", "string"}) do
  local original = vm.composite_new(kind, 2)
  original.executable = true
  local alias = vm.composite_view(original, 1, 1)
  local result = success(alias)
  assert(result.data == original.data and result.offset == 1 and result.length == 1)
  assert(result.executable and result.global == original.global)
  assert(not result.writable and result.readable == (op.name == "readonly"))
  assert(vm.composite_can_execute(result) == (op.name ~= "noaccess"))
  assert(original.readable and alias.readable)
  assert(original.writable == (kind ~= "packedarray"))
  assert(vm.composite_can_execute(success(result)) == vm.composite_can_execute(result))
  if op.name ~= "noaccess" then
    local locked = assert(vm.composite_restrict(original, "noaccess"))
    failure({false, locked}, "invalidaccess")
  end
end

local d = vm.dictionary_new(1)
local alias = vm.composite_copy(d)
alias.executable = true
assert(vm.dictionary_put(d, "key", false))
if op.name == "executeonly" then
  failure({false, alias}, "typecheck")
  assert(d.readable and d.writable)
else
  assert(success(alias) == alias)
  assert(alias.executable and not d.executable)
  assert(d.readable == (op.name == "readonly") and not d.writable)
  assert(alias.readable == d.readable and alias.writable == d.writable)
  assert(success(d) == d)
  local ok, err = vm.dictionary_put(d, "key", 1)
  assert(ok == nil and err == "invalidaccess" and d.data[1].value == false)
  if op.name == "noaccess" then failure({false, vm.systemdict}, "invalidaccess") end
end
return true
