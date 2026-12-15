-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/array/index.html sha256=5e5a6dce83deade385ccbe49619948b1caeeb0fe72e31696dfbb999eeb48a00e
{!PSCommand#apply:"array"}
{!PSStack:"int -> array"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 1 then return nil, "stackunderflow" end
  local size = vm.scalar_value(s[n])
  if math.type(size) ~= "integer" then return nil, "typecheck" end
  if size < 0 then return nil, "rangecheck" end
  if size > vm.max_composite_length then return nil, "limitcheck" end
  s[n] = vm.composite_new("array", size)
  return true
end
return {name = "array", apply = apply}
