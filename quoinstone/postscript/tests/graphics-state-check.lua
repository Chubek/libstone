local vm = new(50)
install(vm)
local function call(name, stack)
  vm.stack = stack
  return ops[name].apply(vm)
end
local function fails(name, stack, expected)
  local ok, err = call(name, stack)
  assert(not ok and err == expected)
end
for _, item in ipairs({{"linecap", 0}, {"linejoin", 0}, {"miterlimit", 10}}) do
  local field, initial = item[1], item[2]
  vm.limit = 1
  fails("current" .. field, {false}, "stackoverflow")
  vm.limit = 50
  assert(call("current" .. field, {false}))
  assert(vm.stack[1] == false and vm.stack[2] == initial)
  fails("set" .. field, {}, "stackunderflow")
  fails("set" .. field, {false}, "typecheck")
  local value = 2
  assert(call("set" .. field, {false, value}))
  assert(#vm.stack == 1 and vm.stack[1] == false and vm.graphics.current[field] == value)
  fails("set" .. field, {false, -1}, "rangecheck")
  assert(vm.graphics.current[field] == value and #vm.stack == 2)
end
fails("setlinecap", {1.0}, "typecheck")
fails("setlinejoin", {3}, "rangecheck")
fails("setmiterlimit", {0.5}, "rangecheck")
fails("currentpoint", {}, "nocurrentpoint")
vm.stack = {10, 20}
assert(vm.graphics.path_command("moveto"))
vm.graphics.current.ctm = {2, 0, 0, 4, 0, 0}
assert(call("currentpoint", {false}))
assert(vm.stack[1] == false and vm.stack[2] == 5 and vm.stack[3] == 5)
vm.limit = 2
fails("currentpoint", {false}, "stackoverflow")
vm.limit = 50
vm.graphics.current.ctm = {0, 0, 0, 0, 0, 0}
fails("currentpoint", {false}, "undefinedresult")
vm.graphics.current.ctm = {1, 0, 0, 1, 0, 0}
local a = vm.composite_new("array", 2)
a.data[1], a.data[2] = 3, 5
fails("setdash", {}, "stackunderflow")
fails("setdash", {false, 0}, "typecheck")
a.readable = false
fails("setdash", {a, 0}, "invalidaccess")
a.readable = true
a.data[1], a.data[2] = 0, 0
fails("setdash", {a, 0}, "rangecheck")
a.data[1], a.data[2] = 3, 5
assert(call("setdash", {false, a, 2}) and #vm.stack == 1)
assert(call("currentdash", {false}) and vm.stack[2] == a and vm.stack[3] == 2)
vm.limit = 2
fails("currentdash", {false}, "stackoverflow")
vm.limit = 50
assert(call("gstate", {false}))
local saved = vm.stack[2]
assert(vm.type_name(saved) == "gstatetype")
vm.graphics.current.path[1].points[1] = 99
vm.graphics.current.linecap = 1
assert(call("setgstate", {false, saved}) and #vm.stack == 1)
assert(vm.graphics.current.path[1].points[1] == 10 and vm.graphics.current.linecap == 2)
vm.graphics.current.linecap = 0
assert(call("currentgstate", {false, saved}) and vm.stack[2] == saved)
vm.graphics.current.linecap = 1
assert(call("setgstate", {saved}) and vm.graphics.current.linecap == 0)
assert(call("gstate", {}))
local other = vm.stack[1]
assert(call("copy", {false, saved, other}) and vm.stack[2] == other)
vm.graphics.current.linecap = 2
assert(call("currentgstate", {saved}))
assert(call("setgstate", {other}) and vm.graphics.current.linecap == 0)
fails("setgstate", {false}, "typecheck")
fails("currentgstate", {}, "stackunderflow")
vm.currentglobal = true
fails("gstate", {}, "invalidaccess")
vm.currentglobal = false
return true
