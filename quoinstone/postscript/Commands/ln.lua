-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/ln/index.html sha256=7f59c5c525efa1db6d620638b2adbd203105cbca892e3248555516a207ac87e0
{!PSCommand#apply:"ln"}
{!PSStack:"num -> real"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 1 then return nil, "stackunderflow" end
  local x = s[n]
  if vm.scalar_value then x = vm.scalar_value(x) end
  if type(x) ~= "number" then return nil, "typecheck" end
  if x <= 0 then return nil, "rangecheck" end
  s[n] = math.log(x)
  return true
end
return {name = "ln", apply = apply}
