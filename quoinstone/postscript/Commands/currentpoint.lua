-- Guide: .aux/sources-of-truth/postscript-guide/commands/references/currentpoint/index.html sha256=aa9caa63d4dff68284377ba83c2ccd421fa72504739c48b65261e85cccaf9775
{!PSCommand#apply:"currentpoint"}
{!PSStack:"-> x y"}
local function apply(vm)
  local s, n, state = vm.stack, #vm.stack, vm.graphics.current
  if not state.point then return nil, "nocurrentpoint" end
  if vm.limit and n + 2 > vm.limit then return nil, "stackoverflow" end
  local m = state.ctm
  local det = (m[1] * 1.0) * m[4] - (m[2] * 1.0) * m[3]
  if det == 0 or det - det ~= 0 then return nil, "undefinedresult" end
  -- Promote before subtracting: Lua integers wrap, while graphics
  -- coordinates and matrix arithmetic are real-valued.
  local x, y = state.point[1] * 1.0 - m[5], state.point[2] * 1.0 - m[6]
  local a, b = (x * m[4] - y * m[3]) / det, (y * m[1] - x * m[2]) / det
  if a - a ~= 0 or b - b ~= 0 then return nil, "undefinedresult" end
  s[n + 1], s[n + 2] = a, b
  return true
end
return {name = "currentpoint", apply = apply}
