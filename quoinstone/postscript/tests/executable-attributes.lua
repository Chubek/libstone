local vm = new(20)
for _, name in ipairs({"cvlit", "xcheck"}) do
  local ok, err = ops[name].apply(vm)
  assert(not ok and err == "stackunderflow")
end
local function call(name, value)
  vm.stack = {false, value}
  assert(ops[name].apply(vm))
  assert(vm.stack[1] == false)
  return vm.stack[2]
end
for _, value in ipairs({false, 0, "name", vm.null, vm.mark}) do
  assert(call("xcheck", value) == false)
  assert(call("cvlit", value) == value)
end
for _, value in ipairs({false, true, 0, 42, 1.5, vm.null, vm.mark}) do
  local executable_scalar = vm.scalar_with_executable(value, true)
  assert(vm.scalar_value(executable_scalar) == value)
  assert(call("xcheck", executable_scalar) == true)
  local literal_scalar = call("cvlit", executable_scalar)
  assert(vm.scalar_value(literal_scalar) == value)
  assert(call("xcheck", literal_scalar) == false)
  assert(call("xcheck", executable_scalar) == true)
end
local literal = vm.name_new("alpha", false)
local executable = vm.name_new("alpha", true)
assert(call("xcheck", literal) == false)
assert(call("xcheck", executable) == true)
assert(call("cvlit", executable) == literal)
assert(executable.executable)
local proc = vm.composite_new("array", 2)
proc.data[1], proc.data[2], proc.executable = 1, false, true
local view = call("cvlit", proc)
assert(view ~= proc and view.data == proc.data and not view.executable)
assert(proc.executable and call("xcheck", proc) and not call("xcheck", view))
view.data[1] = 9
assert(proc.data[1] == 9)
local d = vm.dictionary_new(4)
d.executable = true
local dview = call("cvlit", d)
assert(dview.capacity == 4 and dview.data == d.data)
local command = {name = "test", apply = function() return true end}
vm.register("test", command)
assert(call("xcheck", command))
local litop = call("cvlit", command)
assert(vm.operator_is_literal(litop) and not call("xcheck", litop))
assert(vm.operator_base(litop) == command and call("xcheck", command))
return true
