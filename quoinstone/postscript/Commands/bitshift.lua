-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/bitshift/index.html sha256=78f32c80ea52d9f517eae230d58f7728762d0ee7231ab4b509ef6b059f54bfdc
{!PSCommand#apply:"bitshift"}
{!PSStack:"int1 shift -> int2"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 2 then return nil, "stackunderflow" end
  local a, shift = s[n - 1], s[n]
  if vm.scalar_value then a, shift = vm.scalar_value(a), vm.scalar_value(shift) end
  if math.type(a) ~= "integer" or math.type(shift) ~= "integer" then
    return nil, "typecheck"
  end
  local result = a << shift
  s[n - 1], s[n] = result, nil
  return true
end
return {name = "bitshift", apply = apply}
