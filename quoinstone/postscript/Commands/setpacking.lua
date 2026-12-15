-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/setpacking/index.html sha256=b34a7b14c44e39ed1693849416ce24a93f3a661589953d9a436060a9f32def79
{!PSCommand#apply:"setpacking"}
{!PSStack:"bool ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  local value = s[n]
  if vm.scalar_value then value = vm.scalar_value(value) end
  if type(value) ~= "boolean" then return nil, "typecheck" end
  vm.packing = value
  s[n] = nil
  return true
end
return {name = "setpacking", apply = apply}
