-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/setmatrix/index.html sha256=85b9b73937a7bf9f27d725959da5445a382831b02171778bca7692080917595f
{!PSCommand#apply:"setmatrix"}
{!PSStack:"matrix ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  local m = s[n]
  local kind = vm.composite_kind(m)
  if kind ~= "array" and kind ~= "packedarray" then return nil, "typecheck" end
  if not m.readable then return nil, "invalidaccess" end
  if m.length ~= 6 then return nil, "rangecheck" end
  local values = {}
  for i = 1, 6 do
    local v = m.data[m.offset + i]
    if vm.scalar_value then v = vm.scalar_value(v) end
    if type(v) ~= "number" then return nil, "typecheck" end
    values[i] = v
  end
  vm.graphics.current.ctm = values
  s[n] = nil
  return true
end
return {name = "setmatrix", apply = apply}
