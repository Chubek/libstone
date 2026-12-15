local marker = {}
local vm = {stack = {}, graphics = {current = {}}, limit = 20}
local counts = {setrgbcolor = 3, setcmykcolor = 4, sethsbcolor = 3,
                setsmoothness = 1}
local count = counts[op.name]
local ok, err = op.apply(vm)
assert(not ok and err == "stackunderflow")
vm.stack = {marker}
for i = 1, count do vm.stack[i + 1] = 0.5 end
vm.stack[count + 1] = false
ok, err = op.apply(vm)
assert(not ok and err == "typecheck" and #vm.stack == count + 1)
assert(vm.stack[1] == marker and vm.stack[count + 1] == false)
vm.stack = {marker}
for i = 1, count do vm.stack[i + 1] = 0.5 end
assert(op.apply(vm) and #vm.stack == 1 and vm.stack[1] == marker)
local state = vm.graphics.current
if op.name == "setsmoothness" then
  assert(state.smoothness == 0.5)
  vm.stack = {2}
  assert(op.apply(vm) and state.smoothness == 1)
  vm.stack = {-1}
  assert(op.apply(vm) and state.smoothness == 0)
elseif op.name == "sethsbcolor" then
  assert(state.colorspace == "DeviceRGB")
  vm.stack = {0, 1, 1}
  assert(op.apply(vm) and state.color[1] == 1 and state.color[2] == 0 and state.color[3] == 0)
  vm.stack = {1, 1, 1}
  assert(op.apply(vm) and state.color[1] == 1 and state.color[2] == 0 and state.color[3] == 0)
  vm.stack = {0.5, 1, 1}
  assert(op.apply(vm) and state.color[1] == 0 and state.color[2] == 1 and state.color[3] == 1)
else
  assert(state.colorspace == (count == 3 and "DeviceRGB" or "DeviceCMYK"))
  vm.stack = {marker}
  for i = 1, count do vm.stack[i + 1] = i == 1 and -1 or 2 end
  assert(op.apply(vm) and vm.stack[1] == marker and #vm.stack == 1)
  assert(state.color[1] == 0 and state.color[count] == 1)
end
return true
