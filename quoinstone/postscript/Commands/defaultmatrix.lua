-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/defaultmatrix/index.html sha256=7b3cec778cf20dc9f400c4b54f99777aa0ca0d12ee470f17098d5ab61e4a614b
{!PSCommand#apply:"defaultmatrix"}
{!PSStack:"matrix -> matrix"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  local m = s[n]
  if vm.composite_kind(m) ~= "array" then return nil, "typecheck" end
  if not m.writable then return nil, "invalidaccess" end
  if m.length ~= 6 then return nil, "rangecheck" end
  local state = vm.graphics.current
  local values = state.default_matrix or state.device.default_matrix
  for i = 1, 6 do m.data[m.offset + i] = values[i] end
  return true
end
return {name = "defaultmatrix", apply = apply}
