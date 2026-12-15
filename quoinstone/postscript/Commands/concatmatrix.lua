-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/concatmatrix/index.html sha256=5ee1979cbe09b3c2356cbf8236709ea35903c96f3f4389e038af997c5bdf97bc
{!PSCommand#apply:"concatmatrix"}
{!PSStack:"matrix1 matrix2 matrix3 -> matrix3"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 3 then return nil, "stackunderflow" end
  local a, b, dst = s[n - 2], s[n - 1], s[n]
  local ka, kb = vm.composite_kind(a), vm.composite_kind(b)
  if (ka ~= "array" and ka ~= "packedarray") or
     (kb ~= "array" and kb ~= "packedarray") or vm.composite_kind(dst) ~= "array" then
    return nil, "typecheck"
  end
  if not a.readable or not b.readable or not dst.writable then return nil, "invalidaccess" end
  if a.length ~= 6 or b.length ~= 6 or dst.length ~= 6 then return nil, "rangecheck" end
  local x, y = {}, {}
  for i = 1, 6 do
    local av, bv = a.data[a.offset + i], b.data[b.offset + i]
    if vm.scalar_value then av, bv = vm.scalar_value(av), vm.scalar_value(bv) end
    if type(av) ~= "number" or type(bv) ~= "number" then return nil, "typecheck" end
    x[i], y[i] = av * 1.0, bv * 1.0
  end
  local out = {
    x[1]*y[1]+x[2]*y[3], x[1]*y[2]+x[2]*y[4],
    x[3]*y[1]+x[4]*y[3], x[3]*y[2]+x[4]*y[4],
    x[5]*y[1]+x[6]*y[3]+y[5], x[5]*y[2]+x[6]*y[4]+y[6]
  }
  for i = 1, 6 do
    if out[i] - out[i] ~= 0 then return nil, "rangecheck" end
  end
  for i = 1, 6 do dst.data[dst.offset + i] = out[i] end
  s[n - 2], s[n - 1], s[n] = dst, nil, nil
  return true
end
return {name = "concatmatrix", apply = apply}
