local vm = new(100)
local r = new_resources(vm)
local value, err, found = r.get("Font", "missing", false)
assert(value == nil and err == nil and not found)
assert(r.put("Font", "F", false, false))
value, err, found = r.get("Font", "F", false)
assert(value == false and err == nil and found)
local font = vm.dictionary_new(1)
assert(r.put("Font", "F", font, true))
assert(r.get("Font", "F", true) == font)
assert(r.get("Other", "F", true) == nil)
local outer = r.checkpoint()
assert(r.put("Font", "F", font, false))
local inner = r.checkpoint()
assert(r.remove("Font", "F", false))
assert(r.put("Font", "G", 42, true))
assert(r.rollback(inner))
assert(r.get("Font", "F", false) == font)
assert(r.rollback(outer))
value, err, found = r.get("Font", "F", false)
assert(value == false and found)
assert(r.get("Font", "G", true) == 42)
value, err = r.rollback(inner)
assert(not value and err == "invalidrestore")
local other = new_resources(vm)
value, err = other.rollback(outer)
assert(not value and err == "invalidrestore")
value, err = r.put("Font", "F", nil, false)
assert(not value and err == "typecheck")
value, err = r.get("Font", {}, false)
assert(not value and err == "typecheck")
local function matrix(values)
  local a = vm.composite_new("array", 8)
  for i = 1, 6 do a.data[i + 1] = values[i] end
  return vm.composite_view(a, 1, 6)
end
local a = matrix({1, 2, 3, 4, 5, 6})
local b = matrix({2, 0, 0, 3, 7, 8})
local out = assert(r.font_matrix(a, b))
assert(out[1] == 2 and out[2] == 6 and out[3] == 6 and out[4] == 12)
assert(out[5] == 17 and out[6] == 26 and a.data[2] == 1 and b.data[2] == 2)
local same = assert(r.font_matrix(a, a))
assert(same[1] == 7 and same[2] == 10 and same[5] == 28 and same[6] == 40)
b.readable = false
value, err = r.font_matrix(a, b)
assert(not value and err == "invalidaccess")
b.readable = true
b.data[b.offset + 1] = false
value, err = r.font_matrix(a, b)
assert(not value and err == "typecheck")
value, err = r.font_matrix(a, vm.composite_new("array", 5))
assert(not value and err == "rangecheck")
value, err = r.font_matrix(a, vm.null)
assert(not value and err == "typecheck")
b.data[b.offset + 1] = 1e308
value, err = r.font_matrix(b, b)
assert(not value and err == "undefinedresult")

vm.stack = {false, "named", false, "Generic"}
assert(r.operate("DefineResource"))
assert(#vm.stack == 2 and vm.stack[1] == false and vm.stack[2] == false)
vm.stack = {vm.mark, "named", "Generic"}
vm.limit = 3
local ok
ok, err = r.operate("ResourceStatus")
assert(not ok and err == "stackoverflow" and #vm.stack == 3)
assert(vm.stack[1] == vm.mark and vm.stack[2] == "named" and vm.stack[3] == "Generic")
assert(#vm.dictionaries == 2)
vm.stack[2] = "missing"
assert(r.operate("ResourceStatus"))
assert(#vm.stack == 2 and vm.stack[1] == vm.mark and vm.stack[2] == false)
vm.stack = {vm.mark, "named", "Generic"}
assert(r.operate("FindResource"))
assert(#vm.stack == 2 and vm.stack[1] == vm.mark and vm.stack[2] == false)
vm.stack = {vm.mark, "named", "Generic"}
assert(r.operate("UndefineResource"))
assert(#vm.stack == 1 and vm.stack[1] == vm.mark)
vm.stack = {vm.mark, "named", "Generic"}
ok, err = r.operate("FindResource")
assert(not ok and err == "undefinedresource" and #vm.stack == 3)
assert(vm.stack[1] == vm.mark and vm.stack[2] == "named" and vm.stack[3] == "Generic")
return true
