local vm = new(100)
local prefix = {}
local function call(a, b)
  vm.stack = {prefix, a, b}
  local ok, err = op.apply(vm)
  return ok, err
end
local function expect(a, b, value)
  local ok = call(a, b)
  assert(ok and #vm.stack == 2 and vm.stack[1] == prefix and vm.stack[2] == value)
end
local function str(...)
  local bytes = {...}
  local s = vm.composite_new("string", #bytes)
  for i = 1, #bytes do s.data[i] = bytes[i] end
  return s
end
local a, ab, hi = str(97), str(97, 98), str(255)
local same = str(97)
local view = vm.composite_view(ab, 0, 1)
local locked = vm.composite_view(a, 0, 1)
locked.readable = false
vm.stack = {false}
local ok, err = op.apply(vm)
assert(ok == nil and err == "stackunderflow" and vm.stack[1] == false)
local eq = op.name == "eq"
local ne = op.name == "ne"
if eq or ne then
  local function equal(x, y, value) expect(x, y, value == eq) end
  equal(7, 7.0, true)
  equal(false, false, true)
  equal(vm.null, vm.null, true)
  equal(vm.null, vm.mark, false)
  equal(0, false, false)
  equal(vm.scalar_with_executable(7, true), 7.0, true)
  equal(vm.scalar_with_executable(false, true), false, true)
  equal(vm.scalar_with_executable(vm.null, true), vm.null, true)
  equal(vm.scalar_with_executable(vm.mark, true), vm.mark, true)
  equal(vm.scalar_with_executable(vm.null, true), vm.mark, false)
  local command = {name = "sample", apply = function() return true end}
  vm.register("sample", command)
  equal(command, vm.operator_literal(command), true)
  equal(vm.name_new("a", true), vm.name_new("a", false), true)
  equal(a, same, true)
  equal(view, "a", true)
  equal("a", view, true)
  equal(a, ab, false)
  equal(str(), "", true)
  equal(locked, 7, false)
  local arr = vm.composite_new("array", 3)
  local arr2 = vm.composite_new("array", 3)
  local alias = vm.composite_view(arr, 0, 3)
  local interval = vm.composite_view(arr, 1, 2)
  alias.readable = false
  equal(arr, alias, true)
  equal(arr, interval, false)
  equal(arr, arr2, false)
  local d = vm.dictionary_new(4)
  local d2 = vm.composite_view(d, 0, 0)
  d2.readable = false
  assert(vm.dictionary_put(d, "x", 1))
  equal(d, d2, true)
  equal(d, vm.dictionary_new(4), false)
  ok, err = call(locked, a)
  assert(ok == nil and err == "invalidaccess" and vm.stack[2] == locked and vm.stack[3] == a)
  ok, err = call("a", locked)
  assert(ok == nil and err == "invalidaccess" and vm.stack[2] == "a" and vm.stack[3] == locked)
else
  local lt, le = op.name == "lt", op.name == "le"
  local gt, ge = op.name == "gt", op.name == "ge"
  expect(2, 3.0, lt or le)
  expect(3.0, 2, gt or ge)
  expect(2, 2.0, le or ge)
  expect(vm.scalar_with_executable(2, true), vm.scalar_with_executable(3.0, true), lt or le)
  local wrapped = vm.scalar_with_executable(false, true)
  ok, err = call(wrapped, 1)
  assert(ok == nil and err == "typecheck" and vm.stack[2] == wrapped and vm.stack[3] == 1)
  expect(a, ab, lt or le)
  expect(hi, ab, gt or ge)
  expect(view, same, le or ge)
  expect(str(), a, lt or le)
  ok, err = call(locked, a)
  assert(ok == nil and err == "invalidaccess" and vm.stack[2] == locked and vm.stack[3] == a)
  ok, err = call(a, locked)
  assert(ok == nil and err == "invalidaccess" and vm.stack[2] == a and vm.stack[3] == locked)
  ok, err = call("a", a)
  assert(ok == nil and err == "typecheck" and vm.stack[2] == "a" and vm.stack[3] == a)
  ok, err = call(locked, 1)
  assert(ok == nil and err == "typecheck" and vm.stack[2] == locked and vm.stack[3] == 1)
end
return true
