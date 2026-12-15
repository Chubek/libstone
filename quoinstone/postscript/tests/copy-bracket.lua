local vm = new(100)
local function call(name, stack)
  vm.stack = stack
  return ops[name].apply(vm)
end
local ok, err = call("copy", {})
assert(not ok and err == "stackunderflow")
ok, err = call("copy", {-1})
assert(not ok and err == "rangecheck" and vm.stack[1] == -1)
ok, err = call("copy", {false, 2})
assert(not ok and err == "stackunderflow" and vm.stack[1] == false)
assert(call("copy", {"p", false, vm.null, 2}))
assert(#vm.stack == 5 and vm.stack[1] == "p" and vm.stack[4] == false and vm.stack[5] == vm.null)
assert(call("copy", {false, 0}) and #vm.stack == 1 and vm.stack[1] == false)
vm.limit = 3
ok, err = call("copy", {false, 0, 2})
assert(not ok and err == "stackoverflow" and #vm.stack == 3)
vm.limit = 100
local a = vm.composite_new("array", 4)
a.data[1], a.data[2], a.data[3], a.data[4] = false, 1, 2, 3
local src, dst = vm.composite_view(a, 0, 3), vm.composite_view(a, 1, 3)
assert(call("copy", {"p", src, dst}))
assert(vm.stack[1] == "p" and vm.stack[2].data == a.data and vm.stack[2].offset == 1)
assert(a.data[1] == false and a.data[2] == false and a.data[3] == 1 and a.data[4] == 2)
local packed = vm.composite_new("packedarray", 1)
packed.data[1] = vm.null
assert(call("copy", {packed, dst}) and dst.data[2] == vm.null and vm.stack[1].length == 1)
local str = vm.composite_new("string", 2)
local str2 = vm.composite_new("string", 3)
str.data[1], str.data[2] = 65, 66
assert(call("copy", {str, str2}) and vm.stack[1].length == 2 and str2.data[2] == 66)
ok, err = call("copy", {str2, str})
assert(not ok and err == "rangecheck" and str.data[1] == 65)
ok, err = call("copy", {str, dst})
assert(not ok and err == "typecheck")
src.readable = false
ok, err = call("copy", {src, dst})
assert(not ok and err == "invalidaccess")
src.readable = true
dst.writable = false
ok, err = call("copy", {src, dst})
assert(not ok and err == "invalidaccess")
dst.writable = true
local d1, d2 = vm.dictionary_new(1), vm.dictionary_new(1)
assert(vm.dictionary_put(d1, "x", false))
assert(vm.dictionary_put(d2, "y", 1))
assert(call("copy", {d1, d2}) and vm.stack[1] == d2 and #d2.data == 2)
assert(d2.data[2].key == "x" and d2.data[2].value == false)
assert(call("copy", {d2, d2}) and #d2.data == 2)
assert(call("setglobal", {true}) and vm.currentglobal)
local global = vm.composite_new("array", 1)
local gd = vm.dictionary_new(1)
assert(call("setglobal", {false}) and not vm.currentglobal)
local localarray = vm.composite_new("array", 1)
localarray.data[1] = a
ok, err = call("copy", {localarray, global})
assert(not ok and err == "invalidaccess" and global.data[1] == vm.null)
assert(vm.dictionary_put(d1, "z", a))
ok, err = call("copy", {d1, gd})
assert(not ok and err == "invalidaccess" and #gd.data == 0)
ok, err = call("setglobal", {0})
assert(not ok and err == "typecheck" and not vm.currentglobal)
ok, err = call("setglobal", {})
assert(not ok and err == "stackunderflow")
assert(call("currentglobal", {"p"}) and vm.stack[2] == false)
vm.limit = 1
ok, err = call("currentglobal", {"p"})
assert(not ok and err == "stackoverflow" and vm.stack[1] == "p")
vm.limit = 100
ok, err = call("]", {false})
assert(not ok and err == "unmatchedmark" and vm.stack[1] == false)
assert(call("]", {"p", vm.mark, false, vm.null}))
assert(vm.stack[1] == "p" and vm.stack[2].data[1] == false and vm.stack[2].data[2] == vm.null)
assert(call("]", {vm.mark}) and vm.stack[1].length == 0)
assert(call("]", {vm.mark, 1, vm.mark, 2}))
assert(#vm.stack == 3 and vm.stack[1] == vm.mark and vm.stack[3].data[1] == 2)
vm.currentglobal = true
ok, err = call("]", {vm.mark, a})
assert(not ok and err == "invalidaccess" and vm.stack[1] == vm.mark and vm.stack[2] == a)
vm.max_composite_length = 0
ok, err = call("]", {vm.mark, 1})
assert(not ok and err == "limitcheck" and vm.stack[2] == 1)
return true
