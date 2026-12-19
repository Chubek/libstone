-- Reference: PostScript Language Reference, third edition, pathbbox (p. 631-632); guide page absent.
{!PSCommand#apply:"pathbbox"}
{!PSStack:"-> llx lly urx ury"}
local function apply(vm)
  local s, state = vm.stack, vm.graphics.current
  local path, n = state.path, #vm.stack
  local box = state.path_box
  if not box and (not state.point or #path == 0) then return nil, "nocurrentpoint" end
  if vm.limit and n + 4 > vm.limit then return nil, "stackoverflow" end
  local minx, miny, maxx, maxy
  if box then
    minx, miny, maxx, maxy = box[1], box[2], box[3], box[4]
  else
    for i = 1, #path do
      local segment = path[i]
      -- Consecutive movetos replace one another; a final isolated moveto is
      -- excluded unless it is the entire effective path.
      local skip = segment.op == "moveto" and
        ((i < #path and path[i + 1].op == "moveto") or (i == #path and i > 1))
      if not skip and segment.points then
        for j = 1, #segment.points, 2 do
          local x, y = segment.points[j], segment.points[j + 1]
          if not minx or x < minx then minx = x end
          if not maxx or x > maxx then maxx = x end
          if not miny or y < miny then miny = y end
          if not maxy or y > maxy then maxy = y end
        end
      end
    end
    -- A path made solely from multiple movetos has only the last point.
    if not minx then
      minx, maxx = state.point[1], state.point[1]
      miny, maxy = state.point[2], state.point[2]
    end
  end
  local m = state.ctm
  local det = m[1] * 1.0 * m[4] - m[2] * 1.0 * m[3]
  if det == 0 or det - det ~= 0 then return nil, "undefinedresult" end
  local llx, lly, urx, ury
  for i = 1, 4 do
    local x, y = minx, miny
    if i == 2 or i == 4 then x = maxx end
    if i >= 3 then y = maxy end
    x, y = x * 1.0 - m[5], y * 1.0 - m[6]
    local ux, uy = (x * m[4] - y * m[3]) / det, (y * m[1] - x * m[2]) / det
    if ux - ux ~= 0 or uy - uy ~= 0 then return nil, "undefinedresult" end
    if not llx or ux < llx then llx = ux end
    if not urx or ux > urx then urx = ux end
    if not lly or uy < lly then lly = uy end
    if not ury or uy > ury then ury = uy end
  end
  s[n + 1], s[n + 2], s[n + 3], s[n + 4] = llx, lly, urx, ury
  return true
end
return {name = "pathbbox", apply = apply}
