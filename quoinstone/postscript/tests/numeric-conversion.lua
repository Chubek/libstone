local vm = new(100)
install_execution(vm, scan)
numeric.install(vm, scan)
local function str(text)
  local o = vm.composite_new("string", #text)
  for i = 1, #text do o.data[i] = string.byte(text, i) end
  return o
end
local function call(name, value)
  vm.stack = {"prefix", value}
  return ops[name].apply(vm)
end
for _, name in ipairs({"cvi", "cvr"}) do
  vm.stack = {}
  local ok, err = ops[name].apply(vm)
  assert(not ok and err == "stackunderflow")
  for _, value in ipairs({false, vm.null, vm.mark}) do
    ok, err = call(name, value)
    assert(not ok and err == "typecheck" and vm.stack[1] == "prefix" and vm.stack[2] == value)
  end
  local locked = str("12")
  locked.readable = false
  ok, err = call(name, locked)
  assert(not ok and err == "invalidaccess" and vm.stack[2] == locked)
  for _, value in ipairs({"", "  % comment", "1e9999", "2#2", "abc", "(unterminated"}) do
    local expected = "typecheck"
    if value == "" or value == "  % comment" or value == "(unterminated" then expected = "syntaxerror" end
    if value == "1e9999" then expected = "limitcheck" end
    local input = str(value)
    ok, err = call(name, input)
    assert(not ok and err == expected and vm.stack[2] == input, value)
  end
end
assert(call("cvi", -47.8) and vm.stack[2] == -47 and math.type(vm.stack[2]) == "integer")
assert(call("cvi", 520.9) and vm.stack[2] == 520)
assert(call("cvi", str("  3.3E1 trailing")) and vm.stack[2] == 33)
assert(call("cvi", str("16#ffffffffffffffff")) and vm.stack[2] == -1)
assert(call("cvi", math.mininteger) and vm.stack[2] == math.mininteger)
local ok, err = call("cvi", 9223372036854775808.0)
assert(not ok and err == "rangecheck")
assert(call("cvr", 3) and vm.stack[2] == 3 and math.type(vm.stack[2]) == "float")
assert(call("cvr", -0.0) and 1 / vm.stack[2] == -math.huge)
assert(call("cvr", str("2#1000")) and vm.stack[2] == 8 and math.type(vm.stack[2]) == "float")
return true
