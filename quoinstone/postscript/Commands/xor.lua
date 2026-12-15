-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/xor/index.html sha256=6ccdc8d0e8eb55e3a950415953011ee1472b2e9f2239b078445e169dc0af84cf
{!PSCommand#apply:"xor"}
{!PSStack:"bool1 bool2 -> bool3"}
{!PSStack:"int1 int2 -> int3"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 2 then return nil, "stackunderflow" end
  local a, b = s[n - 1], s[n]
  if vm.scalar_value then a, b = vm.scalar_value(a), vm.scalar_value(b) end
  local result
  if type(a) == "boolean" and type(b) == "boolean" then
    result = a ~= b
  elseif math.type(a) == "integer" and math.type(b) == "integer" then
    result = a ~ b
  else return nil, "typecheck" end
  s[n - 1], s[n] = result, nil
  return true
end
return {name = "xor", apply = apply}
