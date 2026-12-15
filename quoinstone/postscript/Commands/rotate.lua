-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/rotate/index.html sha256=7c95516a8a00e42f0144ff8bb76b9afcff29ff1a25f5ad0f121dcba8623b2d87
{!PSCommand#apply:"rotate"}
{!PSStack:"angle ->"}
{!PSStack:"angle matrix -> matrix"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 1 then return nil, "stackunderflow" end
  local kind = vm.composite_kind(s[n])
  local explicit = kind == "array" or kind == "packedarray"
  local count = 1
  if explicit then count = 2 end
  if n < count then return nil, "stackunderflow" end
  local angle = s[n - count + 1]
  if vm.scalar_value then angle = vm.scalar_value(angle) end
  if type(angle) ~= "number" then return nil, "typecheck" end
  if explicit then
    local dst = s[n]
    if kind ~= "array" then return nil, "typecheck" end
    if not dst.writable then return nil, "invalidaccess" end
    if dst.length ~= 6 then return nil, "rangecheck" end
  end
  if angle - angle ~= 0 then return nil, "rangecheck" end
  local radians = math.fmod(angle, 360) * (math.pi / 180)
  local c, sn = math.cos(radians), math.sin(radians)
  local out
  if explicit then out = {c, sn, -sn, c, 0, 0}
  else
    local m = vm.graphics.current.ctm
    out = {c*m[1]+sn*m[3], c*m[2]+sn*m[4],
           -sn*m[1]+c*m[3], -sn*m[2]+c*m[4], m[5], m[6]}
  end
  for i = 1, 6 do if out[i] - out[i] ~= 0 then return nil, "rangecheck" end end
  if explicit then
    local dst = s[n]
    for i = 1, 6 do dst.data[dst.offset + i] = out[i] end
    s[n - 1], s[n] = dst, nil
  else
    vm.graphics.current.ctm = out
    s[n] = nil
  end
  return true
end
return {name = "rotate", apply = apply}
