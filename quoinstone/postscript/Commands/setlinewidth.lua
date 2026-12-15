-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/setlinewidth/index.html sha256=647bab473f740967a8f4308d763b5e0390417faf5592fa284c7bb13fdd5e65ce
{!PSCommand#apply:"setlinewidth"}
{!PSStack:"num ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 1 then return nil, "stackunderflow" end
  local x = s[n]
  if vm.scalar_value then x = vm.scalar_value(x) end
  if type(x) ~= "number" then return nil, "typecheck" end
  vm.graphics.current.linewidth = x
  s[n] = nil
  return true
end
return {name = "setlinewidth", apply = apply}
