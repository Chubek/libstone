-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/not/index.html sha256=41b13e29b81332cd37ed8ffb29f6472ac4fbc7b930866855a8af3287dde24cb2
{!PSCommand#apply:"not"}
{!PSStack:"bool1 -> bool2"}
{!PSStack:"int1 -> int2"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 1 then return nil, "stackunderflow" end
  local a = s[n]
  if vm.scalar_value then a = vm.scalar_value(a) end
  local result
  if type(a) == "boolean" then result = not a
  elseif math.type(a) == "integer" then result = ~a
  else return nil, "typecheck" end
  s[n] = result
  return true
end
return {name = "not", apply = apply}
