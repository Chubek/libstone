-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/setcmykcolor/index.html sha256=8982855616f9c335439c968a3b4020fbda7dc94e96b7311bb11c4ec94bd4fff4
{!PSCommand#apply:"setcmykcolor"}
{!PSStack:"cyan magenta yellow black ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 4 then return nil, "stackunderflow" end
  local color = {}
  for i = 1, 4 do
    local x = s[n - 4 + i]
    if vm.scalar_value then x = vm.scalar_value(x) end
    if type(x) ~= "number" then return nil, "typecheck" end
    if x ~= x then return nil, "rangecheck" end
    if x < 0 then x = 0 elseif x > 1 then x = 1 end
    color[i] = x
  end
  local state = vm.graphics.current
  state.colorspace, state.color = "DeviceCMYK", color
  state.color_space, state.pattern, state.pattern_underlying = nil, nil, nil
  for i = n - 3, n do s[i] = nil end
  return true
end
return {name = "setcmykcolor", apply = apply}
