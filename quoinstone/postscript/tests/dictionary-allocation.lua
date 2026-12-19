local vm = new(8)
for name, op in pairs(ops) do vm.register(name, op) end
assert(vm.systemdict.data.capacity == #vm.systemdict.data)
local function call(name, stack)
  vm.stack = stack
  return ops[name].apply(vm)
end
local ok, err = call("dict", {})
assert(not ok and err == "stackunderflow")
ok, err = call("dict", {"prefix", false})
assert(not ok and err == "typecheck" and vm.stack[1] == "prefix" and vm.stack[2] == false)
ok, err = call("dict", {-1})
assert(not ok and err == "limitcheck" and vm.stack[1] == -1)
ok, err = call("dict", {65536})
assert(not ok and err == "limitcheck")
assert(call("dict", {"prefix", 0}))
local d = vm.stack[2]
assert(vm.composite_kind(d) == "dict" and d.capacity == 0 and d.length == 0)
assert(d.readable and d.writable and not d.global)
assert(call("maxlength", {"prefix", d}))
assert(vm.stack[1] == "prefix" and vm.stack[2] == 0)
local alias = vm.composite_view(d, 0, 0)
assert(vm.dictionary_put(d, "first", false))
assert(vm.dictionary_put(d, "second", 0))
assert(call("maxlength", {alias}) and vm.stack[1] == 2)
assert(vm.dictionary_put(alias, "third", vm.null))
assert(call("maxlength", {d}) and vm.stack[1] == 3)
assert(vm.dictionary_put(d, "first", true))
assert(call("maxlength", {alias}) and vm.stack[1] == 3)
ok, err = call("maxlength", {false})
assert(not ok and err == "typecheck" and vm.stack[1] == false)
ok, err = call("maxlength", {})
assert(not ok and err == "stackunderflow")
d.readable = false
ok, err = call("maxlength", {d})
assert(not ok and err == "invalidaccess" and vm.stack[1] == d)
vm.currentglobal = true
assert(call("dict", {5}))
assert(vm.stack[1].global and vm.stack[1].capacity == 5)
vm.stack = {7}
assert(vm.execute("dict"))
assert(vm.execute("maxlength") and vm.stack[1] == 7)
return true
