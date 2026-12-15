local vm = new(8)
vm.font_resources = new_resources(vm)
local r = vm.font_resources
local localfont, globalfont = vm.dictionary_new(0), vm.dictionary_new(0)
assert(r.put("Font", "F", globalfont, true))
assert(r.put("Font", "F", localfont, false))
local function run(stack, global)
  vm.stack, vm.currentglobal = stack, global
  return op.apply(vm)
end
local ok, err = run({}, false)
assert(not ok and err == "stackunderflow")
ok, err = run({false, 42}, false)
assert(not ok and err == "typecheck" and vm.stack[1] == false and vm.stack[2] == 42)
local key = vm.composite_new("string", 1)
key.data[1] = 70
key.readable = false
ok, err = run({false, key}, false)
assert(not ok and err == "invalidaccess" and vm.stack[2] == key)
key.readable = true
if op.name == "findfont" then
  assert(run({false, key}, false))
  assert(vm.stack[1] == false and vm.stack[2] == localfont)
  assert(run({vm.name_new("F", false)}, false) and vm.stack[1] == localfont)
  assert(run({"F"}, true) and vm.stack[1] == globalfont)
  ok, err = run({false, "absent"}, false)
  assert(not ok and err == "invalidfont" and vm.stack[2] == "absent")
else
  assert(run({false, key}, false))
  assert(#vm.stack == 1 and vm.stack[1] == false)
  assert(r.get("Font", "F", false) == nil and r.get("Font", "F", true) == globalfont)
  assert(r.put("Font", "F", localfont, false))
  assert(run({"F"}, true))
  assert(r.get("Font", "F", false) == nil and r.get("Font", "F", true) == nil)
  assert(run({"absent"}, false) and #vm.stack == 0)
end
return true
