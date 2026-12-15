local vm = new(100)
local function wrap(x) return vm.scalar_with_executable(x, true) end
local function call(name, stack)
  vm.stack = stack
  return ops[name].apply(vm)
end
local prefix = {}
for _, name in ipairs({"setglobal", "setpacking", "srand", "cvs"}) do
  local ok, err = call(name, {})
  assert(not ok and err == "stackunderflow")
end
for _, name in ipairs({"setglobal", "setpacking"}) do
  local field = name == "setglobal" and "currentglobal" or "packing"
  assert(call(name, {prefix, wrap(true)}))
  assert(vm[field] == true and #vm.stack == 1 and vm.stack[1] == prefix)
  assert(call(name, {wrap(false)}))
  assert(vm[field] == false and #vm.stack == 0)
  local bad = wrap(1)
  local ok, err = call(name, {prefix, bad})
  assert(not ok and err == "typecheck" and vm[field] == false)
  assert(vm.stack[1] == prefix and vm.stack[2] == bad)
end
assert(call("srand", {prefix, wrap(-42)}))
assert(vm.ps_random_state == 2147483606 and #vm.stack == 1 and vm.stack[1] == prefix)
local bad = wrap(false)
local ok, err = call("srand", {prefix, bad})
assert(not ok and err == "typecheck" and vm.ps_random_state == 2147483606)
assert(vm.stack[1] == prefix and vm.stack[2] == bad)
bad = wrap(1.0)
ok, err = call("srand", {bad})
assert(not ok and err == "typecheck" and vm.stack[1] == bad)
for _, case in ipairs({{42, "42"}, {true, "true"}, {false, "false"}}) do
  local dest = vm.composite_new("string", 8)
  assert(call("cvs", {prefix, wrap(case[1]), dest}))
  assert(vm.stack[1] == prefix and vm.composite_bytes(vm.stack[2]) == case[2])
end
local value = wrap(123)
local short = vm.composite_new("string", 1)
short.data[1] = string.byte("x")
ok, err = call("cvs", {prefix, value, short})
assert(not ok and err == "rangecheck" and vm.stack[2] == value and vm.stack[3] == short)
assert(vm.composite_bytes(short) == "x")
local locked = vm.composite_new("string", 8)
locked.writable = false
ok, err = call("cvs", {prefix, value, locked})
assert(not ok and err == "invalidaccess" and vm.stack[2] == value and vm.stack[3] == locked)
bad = wrap(false)
ok, err = call("cvs", {prefix, value, bad})
assert(not ok and err == "typecheck" and vm.stack[2] == value and vm.stack[3] == bad)
vm.scalar_value = nil
assert(call("setglobal", {true}) and vm.currentglobal == true)
assert(call("setpacking", {false}) and vm.packing == false)
assert(call("srand", {3}) and vm.ps_random_state == 3)
local dest = vm.composite_new("string", 8)
assert(call("cvs", {42, dest}) and vm.composite_bytes(vm.stack[1]) == "42")
return true
