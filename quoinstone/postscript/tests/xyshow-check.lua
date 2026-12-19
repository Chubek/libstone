local vm = new(8)
install(vm)
vm.font_resources = new_resources(vm)
local text = vm.composite_new("string", 1)
text.data[1] = 65
local numbers = vm.composite_new("array", 4)
numbers.data[1], numbers.data[2] = 1, 2
numbers.data[3], numbers.data[4] = false, vm.null
local function run(stack)
  vm.stack = stack
  return op.apply(vm)
end
local ok, err = run({})
assert(not ok and err == "stackunderflow")
ok, err = run({false, 1, numbers})
assert(not ok and err == "typecheck" and vm.stack[1] == false)
text.readable = false
ok, err = run({false, text, numbers})
assert(not ok and err == "invalidaccess" and vm.stack[2] == text)
text.readable = true
numbers.readable = false
ok, err = run({false, text, numbers})
assert(not ok and err == "invalidaccess" and vm.stack[3] == numbers)
numbers.readable = true
-- Unused trailing non-numbers are ignored; execution reaches the font check.
ok, err = run({false, text, numbers})
assert(not ok and err == "invalidfont" and vm.stack[3] == numbers)
numbers.data[2] = false
ok, err = run({false, text, numbers})
assert(not ok and err == "typecheck" and vm.stack[3] == numbers)
return true
