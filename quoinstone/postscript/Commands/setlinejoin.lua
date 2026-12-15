-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/setlinejoin/index.html sha256=3d1251f0fd3bb4ff44d303c795a986d0205506f70c64f4840b3f43fa28d796cc
{!PSCommand#apply:"setlinejoin"}
{!PSStack:"int ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  local x = s[n]
  if vm.scalar_value then x = vm.scalar_value(x) end
  if math.type(x) ~= "integer" then return nil, "typecheck" end
  if x < 0 or x > 2 then return nil, "rangecheck" end
  vm.graphics.current.linejoin = x
  s[n] = nil
  return true
end
return {name = "setlinejoin", apply = apply}
