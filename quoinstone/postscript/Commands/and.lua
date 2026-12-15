-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/and/index.html sha256=819f7ee2b8cdc599c52eb4be87f91d1db44030b35483eea5695d431f4d41093e
{!PSCommand#apply:"and"}
{!PSStack:"bool1 bool2 -> bool3"}
{!PSStack:"int1 int2 -> int3"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 2 then return nil, "stackunderflow" end
  local a, b = s[n - 1], s[n]
  if vm.scalar_value then a, b = vm.scalar_value(a), vm.scalar_value(b) end
  local result
  if type(a) == "boolean" and type(b) == "boolean" then
    result = a and b
  elseif math.type(a) == "integer" and math.type(b) == "integer" then
    result = a & b
  else return nil, "typecheck" end
  s[n - 1], s[n] = result, nil
  return true
end
return {name = "and", apply = apply}
