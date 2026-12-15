-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/scale/index.html sha256=55f5453f0dcad662b224be06c092449cee5970c176c813c10dc138e2e98f1188
{!PSCommand#apply:"scale"}
{!PSStack:"sx sy ->"}
{!PSStack:"sx sy matrix -> matrix"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 1 then return nil, "stackunderflow" end
  local kind = vm.composite_kind(s[n])
  local explicit = kind == "array" or kind == "packedarray"
  local count = 2
  if explicit then count = 3 end
  if n < count then return nil, "stackunderflow" end
  local x, y = s[n - count + 1], s[n - count + 2]
  if vm.scalar_value then x, y = vm.scalar_value(x), vm.scalar_value(y) end
  if type(x) ~= "number" or type(y) ~= "number" then return nil, "typecheck" end
  if explicit then
    local dst = s[n]
    if kind ~= "array" then return nil, "typecheck" end
    if not dst.writable then return nil, "invalidaccess" end
    if dst.length ~= 6 then return nil, "rangecheck" end
  end
  x, y = x * 1.0, y * 1.0
  local out
  if explicit then out = {x, 0, 0, y, 0, 0}
  else
    local m = vm.graphics.current.ctm
    out = {x*m[1], x*m[2], y*m[3], y*m[4], m[5], m[6]}
  end
  for i = 1, 6 do if out[i] - out[i] ~= 0 then return nil, "rangecheck" end end
  if explicit then
    local dst = s[n]
    for i = 1, 6 do dst.data[dst.offset + i] = out[i] end
    s[n - 2], s[n - 1], s[n] = dst, nil, nil
  else
    vm.graphics.current.ctm = out
    s[n - 1], s[n] = nil, nil
  end
  return true
end
return {name = "scale", apply = apply}
