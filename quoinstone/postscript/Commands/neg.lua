-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/neg/index.html sha256=7c55a67d3882753ee3e242f682eed0dae7728673303dc1a60d6a9fb5ecee3e7f
{!PSCommand#apply:"neg"}
{!PSStack:"int -> int_or_real"}
{!PSStack:"real -> real"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  local x = s[n]
  if vm.scalar_value then x = vm.scalar_value(x) end
  if type(x) ~= "number" then return nil, "typecheck" end
  if x ~= x or x == math.huge or x == -math.huge then return nil, "undefinedresult" end
  if math.type(x) == "integer" and x == math.mininteger then x = x + 0.0 end
  s[n] = -x
  return true
end
return {name = "neg", apply = apply}
