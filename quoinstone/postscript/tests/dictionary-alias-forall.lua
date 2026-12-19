local vm = new(100)
install(vm)
local d = vm.dictionary_new(0)
local alias = vm.composite_view(d, 0, 0)
assert(vm.dictionary_put(d, "first", false))
assert(vm.dictionary_put(d, "second", 0))
local proc = vm.composite_new("array", 0)
proc.executable = true
vm.stack = {"prefix", alias, proc}
assert(op.apply(vm))
assert(#vm.stack == 1 and vm.stack[1] == "prefix")
local frame = vm.execution[#vm.execution]
local first, second = frame.next(frame), frame.next(frame)
assert(first[1] == "first" and first[2] == false)
assert(second[1] == "second" and second[2] == 0)
assert(frame.next(frame) == nil)
return true
