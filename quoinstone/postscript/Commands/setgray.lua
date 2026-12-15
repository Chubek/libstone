-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/setgray/index.html sha256=5c8cead4c44d13ba84f8c1bd2a04540a11631d3fe0f356aa3b4a24d4438dcc05
{!PSCommand#apply:"setgray"}
{!PSStack:"gray ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  local x = s[n]
  if vm.scalar_value then x = vm.scalar_value(x) end
  if type(x) ~= "number" then return nil, "typecheck" end
  if x < 0 then x = 0 elseif x > 1 then x = 1 end
  vm.graphics.current.colorspace = "DeviceGray"
  vm.graphics.current.color = {x}
  s[n] = nil
  return true
end
return {name = "setgray", apply = apply}
