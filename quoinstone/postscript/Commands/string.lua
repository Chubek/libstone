-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/string/index.html sha256=1f3abfb78f9f03829bab4130a4ac1963da2bbe6fff7c1ffaea6fa8f0d1efb134
{!PSCommand#apply:"string"}
{!PSStack:"int -> string"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 1 then return nil, "stackunderflow" end
  local size = vm.scalar_value(s[n])
  if math.type(size) ~= "integer" then return nil, "typecheck" end
  if size < 0 then return nil, "rangecheck" end
  if size > vm.max_composite_length then return nil, "limitcheck" end
  s[n] = vm.composite_new("string", size)
  return true
end
return {name = "string", apply = apply}
