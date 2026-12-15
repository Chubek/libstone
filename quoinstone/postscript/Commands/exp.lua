-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/exp/index.html sha256=9c34ae43a8f0be52868ce8821ddcf8464b61b7bde10c1d79f3cc2d79a86cf2c0
{!PSCommand#apply:"exp"}
{!PSStack:"base exponent -> real"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 2 then return nil, "stackunderflow" end
  local base, exponent = s[n - 1], s[n]
  if vm.scalar_value then base, exponent = vm.scalar_value(base), vm.scalar_value(exponent) end
  if type(base) ~= "number" or type(exponent) ~= "number" then return nil, "typecheck" end
  if (base < 0 and exponent ~= math.floor(exponent)) or (base == 0 and exponent < 0) then
    return nil, "undefinedresult"
  end
  local result = base ^ exponent
  if result ~= result or result == math.huge or result == -math.huge then
    return nil, "undefinedresult"
  end
  s[n - 1], s[n] = result, nil
  return true
end
return {name = "exp", apply = apply}
