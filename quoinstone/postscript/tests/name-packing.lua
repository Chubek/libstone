local vm = new(100)
install_execution(vm, scan)
numeric.install(vm, scan)
local function str(text)
  local v = vm.composite_new("string", #text)
  for i = 1, #text do v.data[i] = string.byte(text, i) end
  return v
end
local function call(name, stack)
  vm.stack = stack
  return ops[name].apply(vm)
end
for _, name in ipairs({"cvn", "cvs", "type", "setpacking"}) do
  local ok, err = call(name, {})
  assert(not ok and err == "stackunderflow")
end
local ok, err = call("cvn", {false})
assert(not ok and err == "typecheck" and vm.stack[1] == false)
local locked = str("x")
locked.readable = false
ok, err = call("cvn", {locked})
assert(not ok and err == "invalidaccess" and vm.stack[1] == locked)
local source = str("abc")
assert(call("cvn", {false, source}))
local name = vm.stack[2]
assert(vm.name_text(name) == "abc" and not name.executable and vm.stack[1] == false)
assert(call("cvn", {source}) and vm.stack[1] == name)
source.executable = true
assert(call("cvn", {source}) and vm.stack[1].executable)
local too_long = vm.composite_new("string", vm.max_name_length + 1)
ok, err = call("cvn", {too_long})
assert(not ok and err == "limitcheck" and vm.stack[1] == too_long)
local dest = str("....................")
assert(call("cvs", {false, name, dest}))
assert(vm.stack[1] == false and vm.composite_bytes(vm.stack[2]) == "abc"
       and vm.stack[2].data == dest.data)
local short = str("x")
ok, err = call("cvs", {name, short})
assert(not ok and err == "rangecheck" and vm.composite_bytes(short) == "x")
dest.writable = false
ok, err = call("cvs", {name, dest})
assert(not ok and err == "invalidaccess" and vm.stack[2] == dest)
local overlap = str("abcd")
local inview = vm.composite_view(overlap, 0, 3)
local outview = vm.composite_view(overlap, 1, 3)
assert(call("cvs", {inview, outview}))
assert(vm.composite_bytes(overlap) == "aabc")
assert(call("type", {false}) and vm.name_text(vm.stack[1]) == "booleantype"
       and vm.stack[1].executable)
assert(call("type", {1}) and vm.name_text(vm.stack[1]) == "integertype")
assert(call("type", {name}) and vm.name_text(vm.stack[1]) == "nametype")
assert(call("type", {vm.null}) and vm.name_text(vm.stack[1]) == "nulltype")
ok, err = call("setpacking", {0})
assert(not ok and err == "typecheck" and vm.stack[1] == 0 and not vm.packing)
assert(call("setpacking", {false, true}) and vm.packing and #vm.stack == 1)
local proc, _, why = vm.read_object("{1 {2}}", 1)
assert(not why and vm.composite_kind(proc) == "packedarray")
assert(vm.composite_kind(proc.data[2]) == "packedarray")
assert(call("setpacking", {false}) and not vm.packing)
proc = vm.read_object("{}", 1)
assert(vm.composite_kind(proc) == "array")
local value, pos = vm.read_token("12  34", 1)
assert(value == 12 and pos == 4)
value, pos = vm.read_token("(a) x", 1)
assert(vm.composite_bytes(value) == "a" and pos == 4)
return true
