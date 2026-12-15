-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/sethsbcolor/index.html sha256=7807b96b34b4599013527e25d6119fa276134d9a630b65ab45b6770feeb76c6b
{!PSCommand#apply:"sethsbcolor"}
{!PSStack:"hue saturation brightness ->"}
local function apply(vm)
  local s, n = vm.stack, #vm.stack
  if n < 3 then return nil, "stackunderflow" end
  local v = {}
  for i = 1, 3 do
    local x = s[n - 3 + i]
    if vm.scalar_value then x = vm.scalar_value(x) end
    if type(x) ~= "number" then return nil, "typecheck" end
    if x ~= x then return nil, "rangecheck" end
    if x < 0 then x = 0 elseif x > 1 then x = 1 end
    v[i] = x
  end
  local h, sat, b = v[1] * 6, v[2], v[3]
  if h == 6 then h = 0 end
  local sector, fraction = math.floor(h), h - math.floor(h)
  local p, q, t = b * (1 - sat), b * (1 - sat * fraction),
                    b * (1 - sat * (1 - fraction))
  local color
  if sector == 0 then color = {b, t, p}
  elseif sector == 1 then color = {q, b, p}
  elseif sector == 2 then color = {p, b, t}
  elseif sector == 3 then color = {p, q, b}
  elseif sector == 4 then color = {t, p, b}
  else color = {b, p, q} end
  local state = vm.graphics.current
  state.colorspace, state.color = "DeviceRGB", color
  state.color_space, state.pattern, state.pattern_underlying = nil, nil, nil
  for i = n - 2, n do s[i] = nil end
  return true
end
return {name = "sethsbcolor", apply = apply}
