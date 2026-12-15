-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/aload/index.html sha256=0aa55709f730d0a3ad4d747231bc26054873de8ead94c9febf9666752c908d6c
{!PSCommand#apply:"aload"}
{!PSStack:"array -> any0 ... anyn_1 array"}
{!PSStack:"packedarray -> any0 ... anyn_1 packedarray"}
local function apply(vm)
  local s, top = vm.stack, #vm.stack
  if top < 1 then return nil, "stackunderflow" end
  local a = s[top]
  local kind = vm.composite_kind(a)
  if kind ~= "array" and kind ~= "packedarray" then return nil, "typecheck" end
  if not a.readable then return nil, "invalidaccess" end
  if vm.limit and top + a.length > vm.limit then return nil, "stackoverflow" end
  for i = 1, a.length do s[top + i - 1] = a.data[a.offset + i] end
  s[top + a.length] = a
  return true
end
return {name = "aload", apply = apply}
