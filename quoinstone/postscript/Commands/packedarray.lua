-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/packedarray/index.html sha256=51def0a15d534ea6ea348f60f4736faa318dfbc34b54be394fdcf4ed06787881
{!PSCommand#apply:"packedarray"}
{!PSStack:"any0 ... anyn_1 n -> packedarray"}
local function apply(vm)
  local s, top = vm.stack, #vm.stack
  if top < 1 then return nil, "stackunderflow" end
  local n = vm.scalar_value(s[top])
  if math.type(n) ~= "integer" then return nil, "typecheck" end
  if n < 0 then return nil, "rangecheck" end
  if n > top - 1 then return nil, "stackunderflow" end
  local a = vm.composite_new("packedarray", n)
  for i = 1, n do
    local v = s[top - n - 1 + i]
    if not vm.composite_storable(a, v) then return nil, "invalidaccess" end
    a.data[i] = v
  end
  for i = top, top - n, -1 do s[i] = nil end
  s[top - n] = a
  return true
end
return {name = "packedarray", apply = apply}
