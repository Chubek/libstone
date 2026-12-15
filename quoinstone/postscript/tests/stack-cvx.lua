local vm = new(20)
local function x(value) return vm.scalar_with_executable(value, true) end
local function fails(name, expected, stack)
  vm.stack = stack
  local before = {}
  for i = 1, #stack do before[i] = stack[i] end
  local ok, err = ops[name].apply(vm)
  assert(not ok and err == expected and #stack == #before)
  for i = 1, #before do assert(stack[i] == before[i]) end
end
local number, mark, falsity = x(2), x(vm.mark), x(false)
vm.stack = {falsity, mark, number}
assert(ops.dup.apply(vm) and vm.stack[4] == number)
assert(ops.exch.apply(vm) and vm.stack[4] == number)
assert(ops.pop.apply(vm) and #vm.stack == 3)
vm.stack = {falsity, number, x(2)}
assert(ops.copy.apply(vm) and #vm.stack == 4)
assert(vm.stack[1] == falsity and vm.stack[2] == number)
assert(vm.stack[3] == falsity and vm.stack[4] == number)
vm.stack = {falsity, number, x(1)}
assert(ops.index.apply(vm) and vm.stack[3] == falsity)
vm.stack = {falsity, number, x(2), x(-1)}
assert(ops.roll.apply(vm) and vm.stack[1] == number and vm.stack[2] == falsity)
for _, name in ipairs({"copy", "index"}) do
  fails(name, "typecheck", {falsity, x(1.0)})
  fails(name, "rangecheck", {falsity, x(-1)})
  fails(name, "stackunderflow", {falsity, x(2)})
end
fails("roll", "typecheck", {falsity, x(1), x(false)})
fails("roll", "rangecheck", {falsity, x(-1), x(0)})
fails("roll", "stackunderflow", {falsity, x(2), x(0)})
vm.limit = 3
fails("copy", "stackoverflow", {falsity, number, x(2)})
vm.limit = 20
vm.stack = {vm.mark, falsity, mark, number}
assert(ops.counttomark.apply(vm) and vm.stack[5] == 1 and vm.stack[3] == mark)
vm.stack = {vm.mark, falsity, mark, number}
assert(ops.cleartomark.apply(vm) and #vm.stack == 2 and vm.stack[2] == falsity)
vm.stack = {falsity, mark, number, falsity}
assert(ops["]"].apply(vm))
local a = vm.stack[2]
assert(#vm.stack == 2 and vm.stack[1] == falsity and a.data[1] == number and a.data[2] == falsity)
for _, name in ipairs({"cleartomark", "counttomark", "]"}) do
  fails(name, "unmatchedmark", {falsity, x(vm.null)})
end
vm.limit = 2
fails("counttomark", "stackoverflow", {mark, falsity})
return true
