-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/invertmatrix/index.html sha256=6ab1a22e2f1ec8fde6eac8795c473d07606231fc9df5820b434e59283c8b8097
{!PSCommand#apply:"invertmatrix"}
{!PSStack:"matrix1 matrix2 -> matrix2"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 2 then return nil, "stackunderflow" end
  local src, dst = s[n - 1], s[n]
  local k = vm.composite_kind(src)
  if (k ~= "array" and k ~= "packedarray") or vm.composite_kind(dst) ~= "array" then
    return nil, "typecheck"
  end
  if not src.readable or not dst.writable then return nil, "invalidaccess" end
  if src.length ~= 6 or dst.length ~= 6 then return nil, "rangecheck" end
  local v = {}
  for i = 1, 6 do
    local x = src.data[src.offset + i]
    if vm.scalar_value then x = vm.scalar_value(x) end
    if type(x) ~= "number" then return nil, "typecheck" end
    v[i] = x + 0.0
  end
  local a, b, c, d, x, y = v[1], v[2], v[3], v[4], v[5], v[6]
  local det = a * d - b * c
  if det == 0 or det ~= det or det == math.huge or det == -math.huge then
    return nil, "undefinedresult"
  end
  local out = {d / det, -b / det, -c / det, a / det,
               (c * y - d * x) / det, (b * x - a * y) / det}
  for i = 1, 6 do
    local z = out[i]
    if z ~= z or z == math.huge or z == -math.huge then return nil, "undefinedresult" end
  end
  for i = 1, 6 do dst.data[dst.offset + i] = out[i] end
  s[n - 1], s[n] = dst, nil
  return true
end
return {name = "invertmatrix", apply = apply}
