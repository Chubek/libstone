-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/astore/index.html sha256=2ae5ec1f8fb1e4ac6c99dce452797e21b78f3254fc43392695f87910a289da25
{!PSCommand#apply:"astore"}
{!PSStack:"any0 ... anyn_1 array -> array"}
local function apply(vm)
  local s, top = vm.stack, #vm.stack
  if top < 1 then return nil, "stackunderflow" end
  local a = s[top]
  local kind = vm.composite_kind(a)
  if kind ~= "array" and kind ~= "packedarray" then return nil, "typecheck" end
  if not a.writable then return nil, "invalidaccess" end
  if a.length > top - 1 then return nil, "stackunderflow" end
  for i = 1, a.length do
    if not vm.composite_storable(a, s[top - a.length - 1 + i]) then
      return nil, "invalidaccess"
    end
  end
  for i = 1, a.length do a.data[a.offset + i] = s[top - a.length - 1 + i] end
  for i = top, top - a.length, -1 do s[i] = nil end
  s[top - a.length] = a
  return true
end
return {name = "astore", apply = apply}
