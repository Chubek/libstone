-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/log/index.html sha256=6de2c276173615a850416c67b374f0115e6f4bc778c98f1b24f696e259e06b9c
{!PSCommand#apply:"log"}
{!PSStack:"num -> real"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 1 then return nil, "stackunderflow" end
  local x = s[n]
  if vm.scalar_value then x = vm.scalar_value(x) end
  if type(x) ~= "number" then return nil, "typecheck" end
  if x <= 0 then return nil, "rangecheck" end
  s[n] = math.log(x, 10)
  return true
end
return {name = "log", apply = apply}
