-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/setsmoothness/index.html sha256=8fb2dcbb514677774590088c5a560cc74f8805549367a5e91fce4e413d84bcfa
{!PSCommand#apply:"setsmoothness"}
{!PSStack:"num ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  local x = s[n]
  if vm.scalar_value then x = vm.scalar_value(x) end
  if type(x) ~= "number" then return nil, "typecheck" end
  if x ~= x then return nil, "rangecheck" end
  if x < 0 then x = 0 elseif x > 1 then x = 1 end
  vm.graphics.current.smoothness = x
  s[n] = nil
  return true
end
return {name = "setsmoothness", apply = apply}
