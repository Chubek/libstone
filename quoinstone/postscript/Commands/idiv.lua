-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/idiv/index.html sha256=76024e83cd1cf8212daf7ccb6cb22356e5ef1b7770c7bb9dcb602f7c8d50efbb
{!PSCommand#apply:"idiv"}
{!PSStack:"int int -> int"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 2 then return nil, "stackunderflow" end
  local a, b = s[n - 1], s[n]
  if vm.scalar_value then a, b = vm.scalar_value(a), vm.scalar_value(b) end
  if math.type(a) ~= "integer" or math.type(b) ~= "integer" then return nil, "typecheck" end
  if b == 0 or (a == math.mininteger and b == -1) then return nil, "undefinedresult" end
  local r = a // b
  if ((a < 0 and b > 0) or (a > 0 and b < 0)) and math.fmod(a, b) ~= 0 then
    r = r + 1
  end
  s[n - 1], s[n] = r, nil
  return true
end
return {name = "idiv", apply = apply}
