local vm = {stack = {}}
local ok, e = op.apply(vm)
assert(not ok and e == "stackunderflow")
vm.stack = {false, 0}
ok, e = op.apply(vm)
assert(not ok and e == "typecheck" and vm.stack[1] == false)
vm.stack = {5.0, 2}
ok, e = op.apply(vm)
assert(not ok and e == "typecheck" and #vm.stack == 2)
vm.stack = {false, 5, 0}
ok, e = op.apply(vm)
assert(not ok and e == "undefinedresult" and vm.stack[1] == false and #vm.stack == 3)
vm.stack = {math.mininteger, -1}
ok, e = op.apply(vm)
assert(not ok and e == "undefinedresult" and vm.stack[1] == math.mininteger)
vm.stack = {-5, 2}
assert(op.apply(vm) and vm.stack[1] == -2 and math.type(vm.stack[1]) == "integer")
vm.stack = {5, -2}
assert(op.apply(vm) and vm.stack[1] == -2)
vm.stack = {math.mininteger, 1}
assert(op.apply(vm) and vm.stack[1] == math.mininteger)
return true
