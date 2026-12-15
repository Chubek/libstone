local vm = new(100)
local function call(name, stack)
  vm.stack = stack
  return ops[name].apply(vm)
end
for _, name in ipairs({"rcheck", "wcheck"}) do
  local ok, err = call(name, {})
  assert(not ok and err == "stackunderflow")
end
for _, kind in ipairs({"array", "packedarray", "dict", "string", "file"}) do
  local obj = vm.composite_new(kind, 0)
  assert(call("rcheck", {false, obj}) and vm.stack[1] == false and vm.stack[2] == true)
  assert(call("wcheck", {obj}) and vm.stack[1] == (kind ~= "packedarray"))
  obj.readable, obj.writable = false, false
  assert(call("rcheck", {obj}) and vm.stack[1] == false)
  assert(call("wcheck", {obj}) and vm.stack[1] == false)
end
for _, name in ipairs({"rcheck", "wcheck"}) do
  for _, obj in ipairs({false, 0, "name", vm.null, vm.mark}) do
    local ok, err = call(name, {"prefix", obj})
    assert(not ok and err == "typecheck" and vm.stack[1] == "prefix" and vm.stack[2] == obj)
  end
end
return true
