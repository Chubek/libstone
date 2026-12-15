-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/concat/index.html sha256=26fa19905eefcf471b0d1d68c49ab8b39067e4826566c9255b28089b49e174ed
{!PSCommand#apply:"concat"}
{!PSStack:"matrix ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 1 then return nil, "stackunderflow" end
  local m = s[n]
  local kind = vm.composite_kind(m)
  if kind ~= "array" and kind ~= "packedarray" then return nil, "typecheck" end
  if not m.readable then return nil, "invalidaccess" end
  if m.length ~= 6 then return nil, "rangecheck" end
  local x, y = {}, vm.graphics.current.ctm
  for i = 1, 6 do
    local v = m.data[m.offset + i]
    if vm.scalar_value then v = vm.scalar_value(v) end
    if type(v) ~= "number" then return nil, "typecheck" end
    x[i] = v * 1.0
  end
  local out = {
    x[1]*y[1]+x[2]*y[3], x[1]*y[2]+x[2]*y[4],
    x[3]*y[1]+x[4]*y[3], x[3]*y[2]+x[4]*y[4],
    x[5]*y[1]+x[6]*y[3]+y[5], x[5]*y[2]+x[6]*y[4]+y[6]
  }
  for i = 1, 6 do
    if out[i] - out[i] ~= 0 then return nil, "rangecheck" end
  end
  vm.graphics.current.ctm = out
  s[n] = nil
  return true
end
return {name = "concat", apply = apply}
