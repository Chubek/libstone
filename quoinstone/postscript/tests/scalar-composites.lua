local vm = new(100)
local function x(v) return vm.scalar_with_executable(v, true) end
local function run(name, stack)
  vm.stack = stack
  local ok, err = ops[name].apply(vm)
  assert(ok, name .. ": " .. (err or "unknown"))
  assert(vm.stack[1] == "prefix")
  return vm.stack
end
local function fail(name, stack, expected)
  local before = {}
  for i = 1, #stack do before[i] = stack[i] end
  vm.stack = stack
  local ok, err = ops[name].apply(vm)
  assert(not ok and err == expected)
  assert(#vm.stack == #before)
  for i = 1, #before do assert(vm.stack[i] == before[i]) end
end
local a = run("array", {"prefix", x(2)})[2]
local str = run("string", {"prefix", x(2)})[2]
local d = run("dict", {"prefix", x(2)})[2]
local scalar = x(false)
local packed = run("packedarray", {"prefix", scalar, x(1)})[2]
assert(packed.data[1] == scalar)
run("put", {"prefix", a, x(0), scalar})
assert(run("get", {"prefix", a, x(0)})[2] == scalar)
run("put", {"prefix", str, x(0), x(65)})
assert(run("get", {"prefix", str, x(0)})[2] == 65)
local view = run("getinterval", {"prefix", a, x(0), x(1)})[2]
assert(view.data == a.data and view.length == 1)
run("putinterval", {"prefix", a, x(1), view})
assert(a.data[2] == scalar)
fail("get", {"prefix", a, x(-1)}, "rangecheck")
fail("getinterval", {"prefix", a, x(1), x(2)}, "rangecheck")
fail("put", {"prefix", str, x(0), x(256)}, "rangecheck")
fail("array", {"prefix", x(false)}, "typecheck")
run("put", {"prefix", d, x(7), scalar})
assert(run("get", {"prefix", d, 7})[2] == scalar)
assert(run("known", {"prefix", d, x(7)})[2] == true)
run("undef", {"prefix", d, x(7)})
assert(run("known", {"prefix", d, 7})[2] == false)
run("begin", {"prefix", d})
run("def", {"prefix", x(false), scalar})
assert(run("load", {"prefix", false})[2] == scalar)
assert(run("where", {"prefix", x(false)})[2] == d)
run("store", {"prefix", x(false), x(42)})
assert(vm.scalar_value(run("load", {"prefix", x(false)})[2]) == 42)
run("end", {"prefix"})
fail("known", {"prefix", d, x(vm.null)}, "typecheck")
return true
