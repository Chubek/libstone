local vm = new(20)
install(vm)
-- The default black generation and undercolor removal are identity procedures.
vm.call = function(proc) return true end
local function query(name, expected)
  vm.stack = {false}
  assert(ops[name].apply(vm))
  assert(vm.stack[1] == false and #vm.stack == #expected + 1)
  for i = 1, #expected do
    assert(math.abs(vm.stack[i + 1] - expected[i]) < 0.000001)
  end
  vm.limit = #expected
  vm.stack = {false}
  local ok, err = ops[name].apply(vm)
  assert(not ok and err == "stackoverflow" and #vm.stack == 1 and vm.stack[1] == false)
  vm.limit = 20
end
vm.graphics.current.colorspace = "DeviceRGB"
vm.graphics.current.color = {1, 0, 0}
query("currentrgbcolor", {1, 0, 0})
query("currenthsbcolor", {0, 1, 1})
query("currentcmykcolor", {0, 1, 1, 0})
query("currentgray", {0.3})
vm.graphics.current.colorspace = "DeviceGray"
vm.graphics.current.color = {0.5}
query("currentrgbcolor", {0.5, 0.5, 0.5})
query("currenthsbcolor", {0, 0, 0.5})
query("currentcmykcolor", {0, 0, 0, 0.5})
query("currentgray", {0.5})
vm.graphics.current.colorspace = "DeviceCMYK"
vm.graphics.current.color = {0.25, 0.5, 0, 0.25}
query("currentrgbcolor", {0.5, 0.25, 0.75})
query("currentcmykcolor", {0.25, 0.5, 0, 0.25})
query("currentgray", {0.38})
vm.graphics.current.colorspace = "Pattern"
vm.graphics.current.color = {}
query("currentrgbcolor", {0, 0, 0})
query("currenthsbcolor", {0, 0, 0})
query("currentcmykcolor", {0, 0, 0, 0})
query("currentgray", {0})
local lookup = vm.composite_new("string", 6)
lookup.data[1], lookup.data[2], lookup.data[3] = 0, 0, 0
lookup.data[4], lookup.data[5], lookup.data[6] = 255, 0, 0
local rgb = vm.graphics.device_space("DeviceRGB")
vm.graphics.current.colorspace = "Indexed"
vm.graphics.current.color_space = {family = "Indexed", base = rgb,
                                  components = 1, hival = 1, lookup = lookup}
vm.graphics.current.color = {1}
query("currentgray", {0.3})
local tint = vm.composite_new("array", 0)
tint.executable = true
vm.graphics.current.colorspace = "Separation"
vm.graphics.current.color_space = {family = "Separation", components = 1,
                                  alternative = rgb, tint = tint}
vm.graphics.current.color = {0.5}
vm.call = function(proc)
  vm.stack[1], vm.stack[2], vm.stack[3] = 0, 1, 0
  return true
end
query("currentgray", {0.59})
vm.call = function(proc) return nil, "invalidaccess" end
vm.stack = {false}
local ok, err = ops.currentgray.apply(vm)
assert(not ok and err == "invalidaccess" and #vm.stack == 1 and vm.stack[1] == false)
vm.graphics.current.colorspace = "DeviceRGB"
vm.graphics.current.color = {0.5, 0.5, 0.5}
vm.call = function(proc) return nil, "invalidaccess" end
vm.stack = {false}
ok, err = ops.currentcmykcolor.apply(vm)
assert(not ok and err == "invalidaccess" and #vm.stack == 1 and vm.stack[1] == false)
return true
