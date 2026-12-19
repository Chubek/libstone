local vm = {stack = {false}, limit = 3,
            graphics = {current = {ctm = {1, 0, 0, 1, 0, 0}}}}
local state = vm.graphics.current
local ok, err = op.apply(vm)
assert(not ok and err == "nocurrentpoint" and #vm.stack == 1)

state.point = {10, 20}
state.ctm = {2, 0, 0, 4, 2, 4}
assert(op.apply(vm))
assert(#vm.stack == 3 and vm.stack[1] == false)
assert(vm.stack[2] == 4 and vm.stack[3] == 4)
ok, err = op.apply(vm)
assert(not ok and err == "stackoverflow" and #vm.stack == 3)

vm.stack = {false}
state.ctm = {1, 0, 0, 0, 0, 0}
ok, err = op.apply(vm)
assert(not ok and err == "undefinedresult" and #vm.stack == 1)

state.point = {9223372036854775807, -9223372036854775807}
state.ctm = {1, 0, 0, 1, -9223372036854775807, 9223372036854775807}
assert(op.apply(vm))
assert(vm.stack[2] > 1e19 and vm.stack[3] < -1e19)
return true
