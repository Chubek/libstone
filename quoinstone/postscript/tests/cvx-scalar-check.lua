local vm = new_vm(16)
local function convert(value)
  vm.stack = {"prefix", value}
  assert(op.apply(vm))
  assert(#vm.stack == 2 and vm.stack[1] == "prefix")
  return vm.stack[2]
end
vm.stack = {}
local ok, err = op.apply(vm)
assert(ok == nil and err == "stackunderflow" and #vm.stack == 0)
local values = {0, 1.5, false, true, vm.null, vm.mark}
for _, value in ipairs(values) do
  local x = convert(value)
  assert(vm.scalar_executable(x) and vm.scalar_value(x) == value)
  assert(vm.type_name(x) == vm.type_name(value))
  assert(vm.scalar_with_executable(x, true) == x)
  assert(vm.scalar_with_executable(x, false) == value)
  assert(not vm.scalar_executable(value))
  local a = vm.composite_new("array", 1)
  a.data[1] = x
  assert(a.data[1] == x and vm.scalar_executable(a.data[1]))
  vm.stack = {x, x}
  assert(vm.stack[1] == vm.stack[2])
end
assert(vm.dictionary_key(vm.scalar_with_executable(vm.null, true)) == nil)
local d = vm.dictionary_new(1)
assert(vm.dictionary_put(d, vm.scalar_with_executable(false, true), 7))
assert(vm.dictionary_index(d, false) == 1)
assert(vm.dictionary_index(d, vm.scalar_with_executable(false, true)) == 1)
assert(vm.dictionary_index(d, true) == nil)
assert(vm.dictionary_put(d, vm.scalar_with_executable(42, true), 8))
assert(vm.dictionary_index(d, 42) == 2)
local key = vm.composite_new("array", 2)
assert(vm.dictionary_put(d, key, 9))
assert(vm.dictionary_index(d, vm.composite_view(key, 0, 2)) == 3)
assert(vm.dictionary_index(d, vm.composite_view(key, 1, 1)) == nil)
assert(vm.dictionary_index(d, vm.composite_new("array", 2)) == nil)
local other = new_vm(1)
assert(vm.scalar_with_executable(other.null, true) == other.null)
assert(vm.scalar_value(vm.null) == vm.null and vm.scalar_value(vm.mark) == vm.mark)
local name = convert("hello")
assert(vm.name_is(name) and name.text == "hello" and name.executable)
local arr = vm.composite_new("array", 1)
local view = convert(arr)
assert(view ~= arr and view.data == arr.data and view.executable and not arr.executable)
local command = {name = "test", apply = function() return true end}
vm.register("test", command)
assert(convert(vm.operator_literal(command)) == command)
assert(convert(command) == command)
return true
