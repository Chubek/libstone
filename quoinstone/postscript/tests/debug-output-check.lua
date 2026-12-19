-- The skill's checker injects local op; load Runtime/vm.lua as local new_vm
-- immediately before this assertion body (no scanner or host I/O is needed).
local vm = new_vm(2)
local stdout = {}
local output, denied = "", false
vm.stdout = function() return stdout end
vm.streams = {write = function(file, bytes)
  assert(file == stdout)
  if denied then return nil, "limitcheck" end
  output = output .. bytes
  return true
end}

local consumes = op.name == "=" or op.name == "=="
local syntax = op.name == "==" or op.name == "pstack"
local ok, err = op.apply(vm)
if consumes then assert(not ok and err == "stackunderflow")
else assert(ok and output == "") end

local array = vm.composite_new("array", 2)
array.data[1], array.data[2] = false, vm.name_new("x", false)
vm.stack = {false, array}
assert(op.apply(vm))
local text = syntax and "[false /x]\n" or "--nostringval--\n"
if not consumes then text = text .. "false\n" end
assert(output == text)
assert(vm.stack[1] == false)
if consumes then assert(#vm.stack == 1)
else assert(#vm.stack == 2 and vm.stack[2] == array) end
assert(array.data[1] == false and array.data[2].text == "x")

local str = vm.composite_new("string", 3)
str.data[1], str.data[2], str.data[3] = 0, 40, 255
vm.stack, output = {str}, ""
assert(op.apply(vm))
assert(output == (syntax and "(\\000\\(\\377)\n" or "\0(\255\n"))
vm.stack = {false, str}
denied = true
ok, err = op.apply(vm)
assert(not ok and err == "limitcheck" and vm.stack[1] == false and vm.stack[2] == str)
return true
