-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/setrgbcolor/index.html sha256=6ffe6c01218a3ef9212613340c93e5d3f25c8b1124f3012d6e30fbe6a2c9b7d3
{!PSCommand#apply:"setrgbcolor"}
{!PSStack:"red green blue ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 3 then return nil, "stackunderflow" end
  local color = {}
  for i = 1, 3 do
    local x = s[n - 3 + i]
    if vm.scalar_value then x = vm.scalar_value(x) end
    if type(x) ~= "number" then return nil, "typecheck" end
    if x ~= x then return nil, "rangecheck" end
    if x < 0 then x = 0 elseif x > 1 then x = 1 end
    color[i] = x
  end
  local state = vm.graphics.current
  state.colorspace, state.color = "DeviceRGB", color
  state.color_space, state.pattern, state.pattern_underlying = nil, nil, nil
  for i = n - 2, n do s[i] = nil end
  return true
end
return {name = "setrgbcolor", apply = apply}
