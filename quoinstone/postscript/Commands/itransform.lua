-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/itransform/index.html sha256=0a8a09a024968656e118a21f73c068d158edb50e1b1f81f063137baf60f393c6
{!PSCommand#apply:"itransform"}
{!PSStack:"x' y' -> x y"}
{!PSStack:"x' y' matrix -> x y"}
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
  local m = vm.graphics.current.ctm
  if explicit then
    local src = s[n]
    if not src.readable then return nil, "invalidaccess" end
    if src.length ~= 6 then return nil, "rangecheck" end
    m = {}
    for i = 1, 6 do
      local v = src.data[src.offset + i]
      if vm.scalar_value then v = vm.scalar_value(v) end
      if type(v) ~= "number" then return nil, "typecheck" end
      m[i] = v * 1.0
    end
  end
  local det = (m[1] * 1.0) * m[4] - (m[2] * 1.0) * m[3]
  if det == 0 or det - det ~= 0 then return nil, "undefinedresult" end
  x, y = x * 1.0 - m[5], y * 1.0 - m[6]
  local a, b = (x * m[4] - y * m[3]) / det, (y * m[1] - x * m[2]) / det
  if a - a ~= 0 or b - b ~= 0 then return nil, "undefinedresult" end
  s[n - count + 1], s[n - count + 2] = a, b
  if explicit then s[n] = nil end
  return true
end
return {name = "itransform", apply = apply}
