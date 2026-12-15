local old = {}
local vm = {stack = {}, graphics = {current = {black_generation = old}}}
vm.is_procedure = function(v)
  return type(v) == "table" and v.proc == true
end
local ok, err = op.apply(vm)
assert(ok == nil and err == "stackunderflow")
assert(vm.graphics.current.black_generation == old)
vm.stack = {false, 0}
ok, err = op.apply(vm)
assert(ok == nil and err == "typecheck")
assert(#vm.stack == 2 and vm.stack[1] == false and vm.stack[2] == 0)
assert(vm.graphics.current.black_generation == old)
local proc = {proc = true}
vm.stack = {false, proc}
assert(op.apply(vm))
assert(#vm.stack == 1 and vm.stack[1] == false)
assert(vm.graphics.current.black_generation == proc)
return true
