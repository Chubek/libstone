-- Graphics state and an in-memory recording device. The device is deliberately
-- independent of the host filesystem or a renderer.
local function install(vm)
  local default_flatness = 0.25
  local function scalar(value)
    if vm.scalar_value then return vm.scalar_value(value) end
    return value
  end
  local function copy_value(value)
    if type(value) ~= "table" then return value end
    -- Composite PostScript objects have shared storage and their own identity.
    -- The null and mark sentinels must also keep their identity across gsave.
    if value.tag or value == vm.null or value == vm.mark then return value end
    local result = {}
    for k, v in pairs(value) do result[k] = copy_value(v) end
    return result
  end
  local device = {default_matrix = {1, 0, 0, 1, 0, 0}, marks = {}, pages = {}}
  function device.record(mark)
    device.marks[#device.marks + 1] = copy_value(mark)
  end
  function device.output(erase)
    device.pages[#device.pages + 1] = copy_value(device.marks)
    if erase then device.marks = {} end
    return true
  end
  local function clone(state)
    local result = {}
    for k, v in pairs(state) do
      if k == "device" then result[k] = v else result[k] = copy_value(v) end
    end
    return result
  end
  local initial = {
    device = device, ctm = {1, 0, 0, 1, 0, 0},
    path = {}, clip = {}, clip_stack = {},
    color = {0}, colorspace = "DeviceGray",
    linewidth = 1, linecap = 0, linejoin = 0, miterlimit = 10,
    flatness = default_flatness
  }
  local graphics = {current = initial, saved = {}, limit = 1024, device = device}
  function graphics.clear_path(state)
    state.path, state.point, state.subpath, state.path_box = {}, nil, nil, nil
  end

  local function points_in_box(box, points)
    if not box or not points then return true end
    for i = 1, #points, 2 do
      local x, y = points[i], points[i + 1]
      if not (x >= box[1] and x <= box[3] and y >= box[2] and y <= box[4]) then
        return false
      end
    end
    return true
  end

  -- The box constrains new coordinates in device space, even after a CTM
  -- change. A second declaration can enlarge it but cannot shrink it.
  function graphics.setbbox()
    local s, state = vm.stack, graphics.current
    local n = #s
    if n < 4 then return nil, "stackunderflow" end
    local llx, lly, urx, ury = scalar(s[n - 3]), scalar(s[n - 2]),
                              scalar(s[n - 1]), scalar(s[n])
    if type(llx) ~= "number" or type(lly) ~= "number" or
       type(urx) ~= "number" or type(ury) ~= "number" then return nil, "typecheck" end
    if llx > urx or lly > ury then return nil, "rangecheck" end
    local m, box = state.ctm, state.path_box
    for _, x in ipairs({llx * 1.0, urx * 1.0}) do
      for _, y in ipairs({lly * 1.0, ury * 1.0}) do
        local dx = x * m[1] + y * m[3] + m[5]
        local dy = x * m[2] + y * m[4] + m[6]
        if dx - dx ~= 0 or dy - dy ~= 0 then return nil, "rangecheck" end
        if box then
          box = {math.min(box[1], dx), math.min(box[2], dy),
                 math.max(box[3], dx), math.max(box[4], dy)}
        else
          box = {dx, dy, dx, dy}
        end
      end
    end
    state.path_box = box
    for i = n - 3, n do s[i] = nil end
    return true
  end

  -- Text showing appends an advance moveto. For charpath, validate the
  -- captured glyph geometry as well before appending either to the path.
  function graphics.append_text_path(segments, point)
    local state = graphics.current
    if point[1] - point[1] ~= 0 or point[2] - point[2] ~= 0 or
       not points_in_box(state.path_box, point) then return nil, "rangecheck" end
    if segments then
      for i = 1, #segments do
        if not points_in_box(state.path_box, segments[i].points) then return nil, "rangecheck" end
      end
      for i = 1, #segments do state.path[#state.path + 1] = segments[i] end
    end
    state.path[#state.path + 1] = {op = "moveto", points = point}
    state.point, state.subpath = point, point
    return true
  end

  -- State containers are copied, but PostScript composite values retain their
  -- identity. A global gstate may not contain local composite references.
  local function globally_storable(value)
    if type(value) ~= "table" then return true end
    if vm.composite_kind and vm.composite_kind(value) then return value.global end
    if value.tag or value == vm.null or value == vm.mark or value == device then return true end
    for _, v in pairs(value) do
      if not globally_storable(v) then return false end
    end
    return true
  end
  function graphics.snapshot(global)
    if global and not globally_storable(graphics.current) then
      return nil, "invalidaccess"
    end
    return clone(graphics.current)
  end
  function graphics.install_snapshot(state)
    graphics.current = clone(state)
  end
  function graphics.copy_snapshot(state, global)
    if global and not globally_storable(state) then return nil, "invalidaccess" end
    return clone(state)
  end
  -- The clip is a conjunction of device-space filled paths over the initial
  -- device clip. Keep each rule separately so later intersections do not
  -- reinterpret earlier winding rules.
  function graphics.intersect_clip(rule)
    local state = graphics.current
    if #state.clip >= graphics.limit then return nil, "limitcheck" end
    state.clip[#state.clip + 1] = {rule = rule, path = copy_value(state.path),
                                  flatness = state.flatness}
    return true
  end
  -- The recording device retains operations rather than rasterizing. Its
  -- consumer must apply the recorded clip and fill rule or stroke parameters.
  local record_mark
  function graphics.paint(name)
    local state = graphics.current
    local snapshot = clone(state)
    snapshot.device = nil
    local ok, err = record_mark(state.device, {operation = name, state = snapshot})
    if not ok then return nil, err end
    graphics.clear_path(state)
    return true
  end
  function graphics.arc(name)
    local s, state = vm.stack, graphics.current
    local n = #s
    if n < 5 then return nil, "stackunderflow" end
    local operands = {}
    for i = n - 4, n do
      local value = scalar(s[i])
      if type(value) ~= "number" then return nil, "typecheck" end
      if value - value ~= 0 then return nil, "rangecheck" end
      operands[i - n + 5] = value
    end
    local x, y, r = operands[1] * 1.0, operands[2] * 1.0, operands[3] * 1.0
    local a, b = operands[4] * 1.0, operands[5] * 1.0
    local delta = b - a
    if delta - delta ~= 0 then return nil, "rangecheck" end
    if name == "arc" and delta < 0 then
      delta = math.fmod(delta, 360)
      if delta < 0 then delta = delta + 360 end
    elseif name == "arcn" and delta > 0 then
      delta = math.fmod(delta, 360)
      if delta > 0 then delta = delta - 360 end
    end
    -- Bound work and reject before changing either stack or path.
    if delta > 368640 or delta < -368640 then return nil, "limitcheck" end
    local start = math.fmod(a, 360)
    local finish = start + delta
    local m, segments = state.ctm, {}
    local function point(px, py)
      local dx = px * m[1] + py * m[3] + m[5]
      local dy = px * m[2] + py * m[4] + m[6]
      if dx - dx ~= 0 or dy - dy ~= 0 then return nil end
      return {dx, dy}
    end
    local function direction(angle)
      angle = angle % 360
      -- Keep cardinal extrema exact for boxes tangent to an arc.
      if angle == 0 then return 1, 0 end
      if angle == 90 then return 0, 1 end
      if angle == 180 then return -1, 0 end
      if angle == 270 then return 0, -1 end
      angle = angle * (math.pi / 180)
      return math.cos(angle), math.sin(angle)
    end
    local c, sn = direction(start)
    local first = point(x + r * c, y + r * sn)
    if not first or not points_in_box(state.path_box, first) then return nil, "rangecheck" end
    local angle = start
    repeat
      -- Split at the quadrant boundaries so a cardinal extremum is itself
      -- an endpoint rather than being overshot by the surrounding controls.
      local nextangle
      if delta >= 0 then
        nextangle = math.min(finish, (math.floor(angle / 90) + 1) * 90)
      else
        nextangle = math.max(finish, (math.ceil(angle / 90) - 1) * 90)
      end
      local quarter = (nextangle - angle) * (math.pi / 720)
      local k = (4 / 3) * math.sin(quarter) / math.cos(quarter)
      local ec, es = direction(nextangle)
      local p1 = point(x + r * (c - k * sn), y + r * (sn + k * c))
      local p2 = point(x + r * (ec + k * es), y + r * (es - k * ec))
      local p3 = point(x + r * ec, y + r * es)
      if not p1 or not p2 or not p3 then return nil, "rangecheck" end
      local points = {p1[1], p1[2], p2[1], p2[2], p3[1], p3[2]}
      if not points_in_box(state.path_box, points) then return nil, "rangecheck" end
      segments[#segments + 1] = {op = "curveto", points = points}
      c, sn = ec, es
      angle = nextangle
    until angle == finish
    local path = state.path
    if state.point then
      if #path > 0 and path[#path].op == "closepath" then
        path[#path + 1] = {op = "moveto", points = {state.point[1], state.point[2]}}
        state.subpath = {state.point[1], state.point[2]}
      end
      path[#path + 1] = {op = "lineto", points = first}
    else
      path[#path + 1] = {op = "moveto", points = first}
      state.subpath = {first[1], first[2]}
    end
    for i = 1, #segments do path[#path + 1] = segments[i] end
    local endpoint = segments[#segments].points
    state.point = {endpoint[5], endpoint[6]}
    for i = n - 4, n do s[i] = nil end
    return true
  end
  -- Tangent geometry is computed in user space, then transformed by arc.
  function graphics.tangent(name)
    local s, state = vm.stack, graphics.current
    local n = #s
    if n < 5 then return nil, "stackunderflow" end
    local operands = {}
    for i = n - 4, n do
      local value = scalar(s[i])
      if type(value) ~= "number" then return nil, "typecheck" end
      if value - value ~= 0 then return nil, "rangecheck" end
      operands[i - n + 5] = value
    end
    if not state.point then return nil, "nocurrentpoint" end
    local m = state.ctm
    local det = m[1] * m[4] - m[2] * m[3]
    if det == 0 or det - det ~= 0 then return nil, "undefinedresult" end
    local dx, dy = state.point[1] - m[5], state.point[2] - m[6]
    local x0, y0 = (dx * m[4] - dy * m[3]) / det, (dy * m[1] - dx * m[2]) / det
    local x1, y1, x2, y2, r = operands[1], operands[2], operands[3], operands[4], operands[5]
    local ux, uy, vx, vy = x0-x1, y0-y1, x2-x1, y2-y1
    local lu, lv = math.sqrt(ux*ux + uy*uy), math.sqrt(vx*vx + vy*vy)
    if lu == 0 or lv == 0 or lu-lu ~= 0 or lv-lv ~= 0 then return nil, "undefinedresult" end
    ux, uy, vx, vy = ux/lu, uy/lu, vx/lv, vy/lv
    local cross, dot = ux*vy-uy*vx, ux*vx+uy*vy
    local t1x, t1y, t2x, t2y = x1, y1, x1, y1
    local scratch
    if cross ~= 0 and r ~= 0 then
      local distance = r * (1 + dot) / math.abs(cross)
      t1x, t1y = x1 + ux*distance, y1 + uy*distance
      t2x, t2y = x1 + vx*distance, y1 + vy*distance
      local sign = 1
      if cross < 0 then sign = -1 end
      local cx, cy = t1x - uy*r*sign, t1y + ux*r*sign
      local a = math.deg(math.atan(t1y-cy, t1x-cx))
      local b = math.deg(math.atan(t2y-cy, t2x-cx))
      scratch = {cx, cy, math.abs(r), a, b}
      for i = 1, 5 do if scratch[i]-scratch[i] ~= 0 then return nil, "rangecheck" end end
      vm.stack = scratch
      local ok, err
      if cross < 0 then ok, err = graphics.arc("arc")
      else ok, err = graphics.arc("arcn") end
      vm.stack = s
      if not ok then return nil, err end
    else
      vm.stack = {x1, y1}
      local ok, err = graphics.path_command("lineto")
      vm.stack = s
      if not ok then return nil, err end
    end
    for i = n-4, n do s[i] = nil end
    if name == "arcto" then
      s[n-4], s[n-3], s[n-2], s[n-1] = t1x, t1y, t2x, t2y
    end
    return true
  end
  -- Path coordinates are stored in device space, so later CTM changes do not
  -- move segments already constructed. Relative operands are displacements.
  function graphics.path_command(name)
    local s, state = vm.stack, graphics.current
    local n = #s
    if name == "newpath" then
      graphics.clear_path(state)
      return true
    end
    if name == "closepath" then
      if state.point and state.subpath then
        local p = state.path
        if #p > 0 and p[#p].op ~= "closepath" then
          p[#p + 1] = {op = "closepath"}
          state.point = {state.subpath[1], state.subpath[2]}
        end
      end
      return true
    end
    local count = 2
    if name == "curveto" or name == "rcurveto" then count = 6 end
    if n < count then return nil, "stackunderflow" end
    local operands = {}
    for i = n - count + 1, n do
      local value = scalar(s[i])
      if type(value) ~= "number" then return nil, "typecheck" end
      operands[i - n + count] = value
    end
    local relative = name == "rmoveto" or name == "rlineto" or name == "rcurveto"
    if name ~= "moveto" and not state.point then return nil, "nocurrentpoint" end
    local m, points = state.ctm, {}
    for i = 1, count, 2 do
      local x, y = operands[i] * 1.0, operands[i + 1] * 1.0
      local tx = x * m[1] + y * m[3]
      local ty = x * m[2] + y * m[4]
      if relative then tx, ty = tx + state.point[1], ty + state.point[2]
      else tx, ty = tx + m[5], ty + m[6] end
      if tx - tx ~= 0 or ty - ty ~= 0 then return nil, "rangecheck" end
      points[#points + 1], points[#points + 2] = tx, ty
    end
    if not points_in_box(state.path_box, points) then return nil, "rangecheck" end
    local operation = name
    if relative then operation = string.sub(name, 2) end
    local p = state.path
    if operation ~= "moveto" and #p > 0 and p[#p].op == "closepath" then
      p[#p + 1] = {op = "moveto", points = {state.point[1], state.point[2]}}
      state.subpath = {state.point[1], state.point[2]}
    end
    p[#p + 1] = {op = operation, points = points}
    state.point = {points[count - 1], points[count]}
    if operation == "moveto" then state.subpath = {points[1], points[2]} end
    for i = n - count + 1, n do s[i] = nil end
    return true
  end
  function graphics.save()
    if #graphics.saved >= graphics.limit then return nil, "limitcheck" end
    graphics.saved[#graphics.saved + 1] = {state = clone(graphics.current), kind = "gsave"}
    graphics.current.clip_stack = {}
    return true
  end
  function graphics.restore()
    local saved = graphics.saved
    local frame = saved[#saved]
    if frame then
      graphics.current = clone(frame.state)
      if frame.kind ~= "save" then saved[#saved] = nil end
    end
    return true
  end
  function graphics.restoreall()
    local saved = graphics.saved
    while #saved > 0 do
      local frame = saved[#saved]
      graphics.current = clone(frame.state)
      if frame.kind == "save" then break end
      saved[#saved] = nil
    end
    return true
  end

  -- ---------------------------------------------------------------------------
  -- Color spaces. A normalized space is a plain table; composite values it
  -- refers to (procedures, lookup strings, parameter dictionaries) keep their
  -- identity so gsave and grestore do not detach them.
  local function finite(x) return type(x) == "number" and x - x == 0 end
  local function clamp(x, lo, hi)
    if x < lo then return lo elseif x > hi then return hi end
    return x
  end
  local function make_array(values)
    if not vm.composite_new then return values end
    local a = vm.composite_new("array", #values)
    for i = 1, #values do a.data[i] = values[i] end
    return a
  end
  local function make_procedure(values)
    if not vm.composite_new then return {executable = true} end
    local p = vm.composite_new("array", #values)
    p.executable = true
    for i = 1, #values do p.data[i] = values[i] end
    return p
  end
  local identity_procedure = make_procedure({})
  local function array_values(o)
    local kind = vm.composite_kind(o)
    if kind ~= "array" and kind ~= "packedarray" then return nil end
    if not o.readable then return nil end
    local out = {}
    for i = 1, o.length do out[i] = o.data[o.offset + i] end
    return out
  end
  local function is_dictionary(o)
    return vm.composite_kind(o) == "dict"
  end
  local function dict_entry(d, key)
    if not is_dictionary(d) or not d.readable then return nil end
    local index = vm.dictionary_index(d, key)
    if index then return d.data[index].value end
  end
  local function is_name(o)
    return type(o) == "string" or (vm.name_is and vm.name_is(o))
  end
  local function name_text(o)
    if type(o) == "string" then return o end
    if vm.name_is and vm.name_is(o) then return o.text end
  end
  local function is_procedure(o)
    if vm.is_procedure then return vm.is_procedure(o) end
    local kind = vm.composite_kind(o)
    return (kind == "array" or kind == "packedarray") and o.executable == true
  end
  local function number_array(value, count)
    local items = array_values(value)
    if not items or #items ~= count then return nil end
    for i = 1, count do
      items[i] = scalar(items[i])
      if not finite(items[i]) then return nil end
    end
    return items
  end
  local function procedure_array(value, count)
    local items = array_values(value)
    if not items or #items ~= count then return nil end
    for i = 1, count do
      if not is_procedure(items[i]) then return nil end
    end
    return items
  end
  local function device_space(family)
    if family == "DeviceGray" then
      return {family = family, components = 1,
              ranges = {{0.0, 1.0}}, initial = {0.0}}
    elseif family == "DeviceRGB" then
      return {family = family, components = 3,
              ranges = {{0.0, 1.0}, {0.0, 1.0}, {0.0, 1.0}},
              initial = {0.0, 0.0, 0.0}}
    elseif family == "DeviceCMYK" then
      return {family = family, components = 4,
              ranges = {{0.0, 1.0}, {0.0, 1.0}, {0.0, 1.0}, {0.0, 1.0}},
              initial = {0.0, 0.0, 0.0, 1.0}}
    end
  end
  local function component_range(space, index)
    if space.ranges and space.ranges[index] then
      return space.ranges[index][1], space.ranges[index][2]
    end
    return 0.0, 1.0
  end
  local function space_initial(space)
    local out = {}
    if space.initial then
      for i = 1, space.components do
        out[i] = space.initial[i]
      end
    elseif space.components then
      for i = 1, space.components do
        local lo, hi = component_range(space, i)
        out[i] = clamp(0.0, lo, hi)
      end
    end
    return out
  end
  local function validate_cie_dictionary(d, family)
    if not is_dictionary(d) then return nil, "typecheck" end
    if not d.readable then return nil, "invalidaccess" end
    local white = dict_entry(d, "WhitePoint")
    if white == nil then return nil, "undefined" end
    local point = number_array(white, 3)
    if not point then return nil, "typecheck" end
    if point[1] <= 0 or point[3] <= 0 or point[2] ~= 1 then
      return nil, "rangecheck"
    end
    local black = dict_entry(d, "BlackPoint")
    if black ~= nil then
      local bp = number_array(black, 3)
      if not bp then return nil, "typecheck" end
      if bp[1] < 0 or bp[2] < 0 or bp[3] < 0 then return nil, "rangecheck" end
    end
    local abc = family == "CIEBasedABC" or family == "CIEBasedDEF" or
                family == "CIEBasedDEFG"
    local checks = {}
    if abc then
      checks[#checks + 1] = {"RangeABC", 6, "numbers"}
      checks[#checks + 1] = {"DecodeABC", 3, "procedures"}
      checks[#checks + 1] = {"MatrixABC", 9, "numbers"}
    else
      checks[#checks + 1] = {"RangeA", 2, "numbers"}
      checks[#checks + 1] = {"DecodeA", 1, "procedure"}
      checks[#checks + 1] = {"MatrixA", 3, "numbers"}
    end
    checks[#checks + 1] = {"RangeLMN", 6, "numbers"}
    checks[#checks + 1] = {"DecodeLMN", 3, "procedures"}
    checks[#checks + 1] = {"MatrixLMN", 9, "numbers"}
    if family == "CIEBasedDEF" then
      checks[#checks + 1] = {"RangeDEF", 6, "numbers"}
      checks[#checks + 1] = {"DecodeDEF", 3, "procedures"}
      checks[#checks + 1] = {"RangeHIJ", 6, "numbers"}
    elseif family == "CIEBasedDEFG" then
      checks[#checks + 1] = {"RangeDEFG", 8, "numbers"}
      checks[#checks + 1] = {"DecodeDEFG", 4, "procedures"}
      checks[#checks + 1] = {"RangeHIJK", 8, "numbers"}
    end
    for i = 1, #checks do
      local entry, count, kind = checks[i][1], checks[i][2], checks[i][3]
      local value = dict_entry(d, entry)
      if value ~= nil then
        if kind == "numbers" then
          if not number_array(value, count) then return nil, "typecheck" end
        elseif kind == "procedures" then
          if not procedure_array(value, count) then return nil, "typecheck" end
        else
          if not is_procedure(value) then return nil, "typecheck" end
        end
      end
    end
    if family == "CIEBasedDEF" or family == "CIEBasedDEFG" then
      local table_value = dict_entry(d, "Table")
      if table_value == nil then return nil, "undefined" end
      local items = array_values(table_value)
      local dimensions = (family == "CIEBasedDEF") and 3 or 4
      if not items or #items ~= dimensions + 1 then return nil, "typecheck" end
      local dims = {}
      for i = 1, dimensions do
        items[i] = scalar(items[i])
        if math.type(items[i]) ~= "integer" or items[i] <= 1 then
          return nil, "rangecheck"
        end
        dims[i] = items[i]
      end
      if family == "CIEBasedDEF" then
        local rows = array_values(items[4])
        if not rows or #rows ~= dims[1] then return nil, "typecheck" end
        for i = 1, #rows do
          if vm.composite_kind(rows[i]) ~= "string" or not rows[i].readable or
             rows[i].length // 3 // dims[2] < dims[3] then
            return nil, "rangecheck"
          end
        end
      else
        local rows = array_values(items[5])
        if not rows or #rows ~= dims[1] then return nil, "typecheck" end
        for h = 1, #rows do
          local strings = array_values(rows[h])
          if not strings or #strings ~= dims[2] then
            return nil, "typecheck"
          end
          for i = 1, #strings do
            if vm.composite_kind(strings[i]) ~= "string" or
               not strings[i].readable or strings[i].length // 3 // dims[3] < dims[4] then
              return nil, "rangecheck"
            end
          end
        end
      end
    end
    return true
  end
  local function parse_space(spec, depth)
    depth = depth or 0
    if depth >= 8 then return nil, "limitcheck" end
    local items
    if is_name(spec) then
      items = {spec}
    else
      local kind = vm.composite_kind(spec)
      if (kind == "array" or kind == "packedarray") and not spec.readable then
        return nil, "invalidaccess"
      end
      items = array_values(spec)
      if not items then return nil, "typecheck" end
    end
    local family = name_text(items[1])
    if not family then return nil, "typecheck" end
    local simple = device_space(family)
    if simple then
      if #items ~= 1 then return nil, "rangecheck" end
      return simple
    end
    if family == "Pattern" then
      local space = {family = family, components = 0, initial = {}}
      if #items == 1 then return space end
      if #items ~= 2 then return nil, "rangecheck" end
      local base, err = parse_space(items[2], depth + 1)
      if not base then return nil, err end
      if base.family == "Pattern" then return nil, "rangecheck" end
      space.base = base
      space.initial = {}
      return space
    elseif family == "Indexed" then
      if #items ~= 4 then return nil, "rangecheck" end
      local base, err = parse_space(items[2], depth + 1)
      if not base then return nil, err end
      if base.family == "Pattern" or base.family == "Indexed" then
        return nil, "rangecheck"
      end
      local hival = scalar(items[3])
      if math.type(hival) ~= "integer" then return nil, "typecheck" end
      if hival < 0 or hival > 4095 then return nil, "rangecheck" end
      local lookup = items[4]
      local expected = base.components * (hival + 1)
      if vm.composite_kind(lookup) == "string" then
        if not lookup.readable then return nil, "invalidaccess" end
        if lookup.length ~= expected then return nil, "rangecheck" end
      elseif not is_procedure(lookup) then
        return nil, "typecheck"
      end
      return {family = family, components = 1, base = base, hival = hival,
              lookup = lookup, ranges = {{0, hival}}, initial = {0}}
    elseif family == "Separation" then
      if #items ~= 4 then return nil, "rangecheck" end
      if not is_name(items[2]) then return nil, "typecheck" end
      local alternative, err = parse_space(items[3], depth + 1)
      if not alternative then return nil, err end
      if alternative.family == "Pattern" or alternative.family == "Indexed" or
         alternative.family == "Separation" or alternative.family == "DeviceN" then
        return nil, "rangecheck"
      end
      if not is_procedure(items[4]) then return nil, "typecheck" end
      return {family = family, components = 1, colorant = items[2],
              alternative = alternative, tint = items[4],
              ranges = {{0.0, 1.0}}, initial = {1.0}}
    elseif family == "DeviceN" then
      if #items ~= 4 then return nil, "rangecheck" end
      local names = array_values(items[2])
      if not names or #names == 0 then return nil, "typecheck" end
      for i = 1, #names do
        if not is_name(names[i]) then return nil, "typecheck" end
        local text = name_text(names[i])
        if text == "All" or text == "None" then return nil, "rangecheck" end
      end
      local alternative, err = parse_space(items[3], depth + 1)
      if not alternative then return nil, err end
      if alternative.family == "Pattern" or alternative.family == "Indexed" or
         alternative.family == "Separation" or alternative.family == "DeviceN" then
        return nil, "rangecheck"
      end
      if not is_procedure(items[4]) then return nil, "typecheck" end
      local ranges, initial = {}, {}
      for i = 1, #names do
        ranges[i], initial[i] = {0.0, 1.0}, 1.0
      end
      return {family = family, components = #names, names = names,
              alternative = alternative, tint = items[4],
               ranges = ranges, initial = initial}
    elseif family == "CIEBasedA" or family == "CIEBasedABC" or
           family == "CIEBasedDEF" or family == "CIEBasedDEFG" then
      if #items ~= 2 then return nil, "rangecheck" end
      local ok, err = validate_cie_dictionary(items[2], family)
      if not ok then return nil, err end
      local entries = 1
      local range_key = "RangeA"
      if family ~= "CIEBasedA" then entries = 3; range_key = "RangeABC" end
      if family == "CIEBasedDEF" then range_key = "RangeDEF" end
      if family == "CIEBasedDEFG" then
        entries = 4; range_key = "RangeDEFG"
      end
      local ranges = {}
      local range = number_array(dict_entry(items[2], range_key), entries * 2)
      for i = 1, entries do
        local lo, hi = 0.0, 1.0
        if range then lo, hi = range[i * 2 - 1], range[i * 2] end
        if lo > hi then return nil, "rangecheck" end
        ranges[i] = {lo, hi}
      end
      return {family = family, components = entries, ranges = ranges,
              dictionary = items[2]}
    end
    return nil, "rangecheck"
  end
  graphics.parse_space = parse_space
  function graphics.device_space(family) return device_space(family) end
  function graphics.space_initial(space) return space_initial(space) end
  function graphics.install_space(space)
    local state = graphics.current
    state.color_space = space
    state.colorspace = space.family
    state.color = space_initial(space)
    state.pattern = nil
    state.pattern_underlying = nil
    return true
  end
  function graphics.current_space()
    local state = graphics.current
    local space = state.color_space
    if space and space.family == state.colorspace then return space end
    local family = state.colorspace or "DeviceGray"
    local simple = device_space(family)
    if simple then return simple end
    if family == "Pattern" then
      return {family = family, components = 0, initial = {}}
    end
    local count = #state.color
    local ranges = {}
    for i = 1, count do ranges[i] = {0.0, 1.0} end
    return {family = family, components = count, ranges = ranges,
            initial = state.color}
  end
  local patterns = {}
  function graphics.set_color(choose_pattern)
    local s, n = vm.stack, #vm.stack
    local space = graphics.current_space()
    if choose_pattern and space.family ~= "Pattern" then
      space = {family = "Pattern", base = space, components = 0, initial = {}}
    end
    local pattern, component_space, top = nil, space, n
    if space.family == "Pattern" then
      if n == 0 then return nil, "stackunderflow" end
      local operand = s[n]
      if is_dictionary(operand) then pattern = patterns[operand.data] end
      if not pattern then return nil, "typecheck" end
      top = n - 1
      if pattern.uncolored then
        if not space.base then return nil, "rangecheck" end
        component_space = space.base
      end
    end
    if top < component_space.components then return nil, "stackunderflow" end
    local color = {}
    for i = 1, component_space.components do
      local value = scalar(s[top - component_space.components + i])
      if not finite(value) then return nil, "typecheck" end
      local lo, hi = component_range(component_space, i)
      color[i] = clamp(value, lo, hi)
    end
    local state = graphics.current
    state.colorspace, state.color_space = space.family, space
    state.color, state.pattern = color, pattern
    state.pattern_underlying = pattern and pattern.uncolored and component_space or nil
    for i = n, top - component_space.components + 1, -1 do s[i] = nil end
    return true
  end
  function graphics.sample(proc, arguments, count)
    if not is_procedure(proc) then return nil, "typecheck" end
    if not vm.call then return nil, "undefined" end
    if #arguments > vm.limit then return nil, "stackoverflow" end
    local saved = vm.stack
    local scratch = {}
    for i = 1, #arguments do scratch[i] = arguments[i] end
    vm.stack = scratch
    local ok, err = vm.call(proc)
    local results = {}
    if ok then
      for i = 1, #scratch do results[i] = scratch[i] end
    end
    vm.stack = saved
    if not ok then return nil, err end
    if count and #results ~= count then return nil, "typecheck" end
    for i = 1, #results do
      results[i] = scalar(results[i])
      if not finite(results[i]) then return nil, "typecheck" end
    end
    return results
  end
  local function lookup_index(space, index)
    local i = math.floor(index + 0.5)
    if i < 0 then i = 0 elseif i > space.hival then i = space.hival end
    local count = space.base.components
    local values = {}
    local lookup = space.lookup
    if vm.composite_kind(lookup) == "string" then
      local first = lookup.offset + i * count
      for c = 1, count do
        local lo, hi = component_range(space.base, c)
        values[c] = lo + (hi - lo) * (lookup.data[first + c] / 255.0)
      end
      return values
    end
    return graphics.sample(lookup, {i}, count)
  end
  local function transform_tint(space, components)
    return graphics.sample(space.tint, components, space.alternative.components)
  end
  local function device_color(space, components, depth, cie)
    if depth > 8 then return nil end
    if space.family == "DeviceGray" then
      return "DeviceGray", {clamp(components[1], 0.0, 1.0)}
    elseif space.family == "DeviceRGB" then
      return "DeviceRGB", {clamp(components[1], 0.0, 1.0),
                           clamp(components[2], 0.0, 1.0),
                           clamp(components[3], 0.0, 1.0)}
    elseif space.family == "DeviceCMYK" then
      return "DeviceCMYK", {clamp(components[1], 0.0, 1.0),
                            clamp(components[2], 0.0, 1.0),
                            clamp(components[3], 0.0, 1.0),
                            clamp(components[4], 0.0, 1.0)}
    elseif space.family == "Indexed" then
      local base, err = lookup_index(space, components[1])
      if not base then return nil, err end
      return device_color(space.base, base, depth + 1, cie)
    elseif space.family == "Separation" or space.family == "DeviceN" then
      if cie and space.family == "Separation" then
        local name = name_text(space.colorant)
        if name == "None" then return "None", {} end
        if name == "All" then return "DeviceGray", {components[1]} end
      end
      local alternative, err = transform_tint(space, components)
      if not alternative then return nil, err end
      return device_color(space.alternative, alternative, depth + 1, cie)
    elseif cie then
      return cie(space, components)
    end
    return nil
  end
  function graphics.gray_color()
    local state = graphics.current
    local family, components = device_color(graphics.current_space(), state.color, 0)
    if not family then
      if components then return nil, components end
      return 0.0
    end
    if family == "DeviceGray" then return components[1] end
    if family == "DeviceRGB" then
      return 0.3 * components[1] + 0.59 * components[2] + 0.11 * components[3]
    end
    return 1.0 - math.min(1.0, 0.3 * components[1] +
                          0.59 * components[2] + 0.11 * components[3] +
                          components[4])
  end
  function graphics.rgb_color()
    local state = graphics.current
    local family, components = device_color(graphics.current_space(),
                                            state.color, 0)
    if not family then
      if components then return nil, components end
      return 0.0, 0.0, 0.0
    end
    if family == "DeviceGray" then
      return components[1], components[1], components[1]
    elseif family == "DeviceRGB" then
      return components[1], components[2], components[3]
    end
    local c, m, y, k = components[1], components[2], components[3], components[4]
    return 1.0 - math.min(1.0, c + k),
           1.0 - math.min(1.0, m + k),
           1.0 - math.min(1.0, y + k)
  end
  local function rgb_to_cmyk(r, g, b, state)
    state = state or graphics.current
    local c, m, y = 1.0 - r, 1.0 - g, 1.0 - b
    local k = math.min(c, m, y)
    local under, err = graphics.sample(state.undercolor_removal or identity_procedure,
                                  {k}, 1)
    if not under then return nil, err end
    local black
    black, err = graphics.sample(state.black_generation or identity_procedure,
                                  {k}, 1)
    if not black then return nil, err end
    return clamp(c - under[1], 0.0, 1.0),
           clamp(m - under[1], 0.0, 1.0),
           clamp(y - under[1], 0.0, 1.0),
           clamp(black[1], 0.0, 1.0)
  end

  -- Resolve guest Decode procedures while the VM is available. The preview
  -- converts the resulting XYZ and source white to its display color space.
  local function cie_color(space, components)
    local family, d = space.family, space.dictionary
    if not d then return nil, "rangecheck" end
    local function range(key, size)
      local values = number_array(dict_entry(d, key), size * 2)
      if values then return values end
      values = {}
      for i = 1, size do values[2*i-1], values[2*i] = 0.0, 1.0 end
      return values
    end
    local function decode(values, suffix)
      local bounds = range("Range" .. suffix, #values)
      local entry = dict_entry(d, "Decode" .. suffix)
      local procedures = suffix == "A" and {entry} or procedure_array(entry, #values)
      local decoded = {}
      for i = 1, #values do
        local lo, hi = bounds[2*i-1], bounds[2*i]
        if lo > hi then return nil, "rangecheck" end
        local v = clamp(values[i], lo, hi)
        if procedures and procedures[i] then
          local result, err = graphics.sample(procedures[i], {v}, 1)
          if not result then return nil, err end
          v = result[1]
        end
        decoded[i] = v
      end
      return decoded
    end
    local function matrix(values, suffix)
      local m = number_array(dict_entry(d, "Matrix" .. suffix), 3 * #values)
      if not m then return suffix == "A" and {values[1], values[1], values[1]} or values end
      local out = {0.0, 0.0, 0.0}
      for i = 1, #values do
        for j = 1, 3 do out[j] = out[j] + m[3*i-3+j] * values[i] end
      end
      return out
    end
    if family == "CIEBasedDEF" or family == "CIEBasedDEFG" then
      local dim = #components
      local decoded, err = decode(components, dim == 3 and "DEF" or "DEFG")
      if not decoded then return nil, err end
      local bounds = range(dim == 3 and "RangeHIJ" or "RangeHIJK", dim)
      local table_values = array_values(dict_entry(d, "Table"))
      local rows = array_values(table_values[dim+1])
      local first, fraction = {}, {}
      for i = 1, dim do
        local lo, hi = bounds[2*i-1], bounds[2*i]
        if lo > hi then return nil, "rangecheck" end
        local size = scalar(table_values[i])
        local pos = hi == lo and 0 or (clamp(decoded[i], lo, hi)-lo)/(hi-lo)*(size-1)
        first[i] = math.min(math.floor(pos), size-2)
        fraction[i] = pos-first[i]
      end
      local rgb = {0.0, 0.0, 0.0}
      for corner = 0, (1 << dim)-1 do
        local index, weight = {}, 1.0
        for i = 1, dim do
          local high = (corner >> (i-1)) & 1
          index[i] = first[i]+high
          weight = weight * (high == 1 and fraction[i] or (1-fraction[i]))
        end
        local row, texel
        if dim == 3 then
          row = rows[index[1]+1]
          texel = index[2]*scalar(table_values[3])+index[3]
        else
          row = array_values(rows[index[1]+1])[index[2]+1]
          texel = index[3]*scalar(table_values[4])+index[4]
        end
        for i = 1, 3 do rgb[i] = rgb[i] + weight*row.data[row.offset+3*texel+i]/255.0 end
      end
      local abc = range("RangeABC", 3)
      for i = 1, 3 do rgb[i] = abc[2*i-1]+rgb[i]*(abc[2*i]-abc[2*i-1]) end
      components = rgb
    end
    local suffix = family == "CIEBasedA" and "A" or "ABC"
    local decoded, err = decode(components, suffix)
    if not decoded then return nil, err end
    decoded, err = decode(matrix(decoded, suffix), "LMN")
    if not decoded then return nil, err end
    local xyz = matrix(decoded, "LMN")
    local white = number_array(dict_entry(d, "WhitePoint"), 3)
    for i = 1, 3 do
      if not finite(xyz[i]) then return nil, "rangecheck" end
      xyz[3+i] = white[i]
    end
    return "CIE-XYZ", xyz
  end

  local function resolve_paint_color(state, process_model)
    local space = state.color_space or device_space(state.colorspace)
    local family, values = device_color(space, state.color, 0, cie_color)
    if not family then return nil, values or "rangecheck" end
    if process_model == "DeviceCMYK" then
      if family == "DeviceGray" then
        family, values = "DeviceCMYK", {0.0, 0.0, 0.0, 1.0-values[1]}
      elseif family == "DeviceRGB" then
        local c, m, y, k = rgb_to_cmyk(values[1], values[2], values[3], state)
        if not c then return nil, m end
        family, values = "DeviceCMYK", {c, m, y, k}
      end
    end
    return {space = family, components = values}
  end
  function graphics.cmyk_color()
    local state = graphics.current
    local family, components = device_color(graphics.current_space(),
                                            state.color, 0)
    if not family then
      if components then return nil, components end
      return 0.0, 0.0, 0.0, 0.0
    end
    if family == "DeviceCMYK" then
      return components[1], components[2], components[3], components[4]
    elseif family == "DeviceGray" then
      return 0.0, 0.0, 0.0, 1.0 - components[1]
    end
    return rgb_to_cmyk(components[1], components[2], components[3])
  end
  function graphics.rgb_to_hsb(r, g, b)
    local maximum = math.max(r, g, b)
    local minimum = math.min(r, g, b)
    local delta = maximum - minimum
    local hue = 0.0
    if delta > 0 then
      if maximum == r then hue = (g - b) / delta
      elseif maximum == g then hue = (b - r) / delta + 2.0
      else hue = (r - g) / delta + 4.0 end
      hue = (hue / 6.0) % 1.0
    end
    local saturation = 0.0
    if maximum > 0 then saturation = delta / maximum end
    return hue, saturation, maximum
  end
  function graphics.hsb_color()
    local r, g, b = graphics.rgb_color()
    if not r then return nil, g end
    return graphics.rgb_to_hsb(r, g, b)
  end
  function graphics.hsb_to_rgb(h, s, b)
    h, s, b = clamp(h, 0.0, 1.0), clamp(s, 0.0, 1.0), clamp(b, 0.0, 1.0)
    if s == 0 then return b, b, b end
    local position = h * 6.0
    if position >= 6.0 then position = 0.0 end
    local sector = math.floor(position)
    local fraction = position - sector
    local p = b * (1.0 - s)
    local q = b * (1.0 - s * fraction)
    local t = b * (1.0 - s * (1.0 - fraction))
    if sector == 0 then return b, t, p
    elseif sector == 1 then return q, b, p
    elseif sector == 2 then return p, b, t
    elseif sector == 3 then return p, q, b
    elseif sector == 4 then return t, p, b
    end
    return b, p, q
  end

  -- ---------------------------------------------------------------------------
  -- Page devices and page output. The page device is a plain table so that
  -- gsave and grestore copy its outer dictionary; composite values inside it
  -- retain their identity.
  local function default_page_device()
    return {
      PageSize = make_array({612.0, 792.0}),
      HWResolution = make_array({72.0, 72.0}),
      ProcessColorModel = "DeviceRGB",
      NumCopies = 1,
      Collate = false,
      Duplex = false,
      Orientation = 0,
      UseCIEColor = false,
      SeparationColorNames = make_array({}),
      PageOffset = make_array({0.0, 0.0}),
      Margins = make_array({0.0, 0.0})
    }
  end
  local null_device = {default_matrix = {1, 0, 0, 1, 0, 0}}
  function null_device.record() end
  function graphics.initclip()
    local state = graphics.current
    if state.device == null_device then
      state.clip = {{rule = "nonzero",
                     path = {{op = "moveto", points = {0.0, 0.0}}}}}
    else
      -- The recording device's PageSize rectangle is implicit.
      state.clip = {}
    end
    return true
  end
  local supported_page_keys = {
    PageSize = true, HWResolution = true, ProcessColorModel = true,
    NumCopies = true, Collate = true, Duplex = true, Orientation = true,
    UseCIEColor = true, SeparationColorNames = true, PageOffset = true,
    Margins = true, ImagingBBox = true, Policies = true,
    InputAttributes = true, OutputAttributes = true,
    BeginPage = true, EndPage = true, Install = true
  }
  local function validate_page_value(key, value)
    value = scalar(value)
    if key == "PageSize" or key == "HWResolution" or key == "PageOffset" or
       key == "Margins" or key == "ImagingBBox" then
      if value == vm.null then return true end
      local count = (key == "ImagingBBox") and 4 or 2
      local items = number_array(value, count)
      if not items then return nil, "typecheck" end
      if key == "PageSize" or key == "HWResolution" then
        for i = 1, count do
          if items[i] <= 0 then return nil, "rangecheck" end
        end
      end
      return true
    elseif key == "NumCopies" then
      if value == vm.null then return true end
      if math.type(value) ~= "integer" then return nil, "typecheck" end
      if value < 1 then return nil, "rangecheck" end
      return true
    elseif key == "Collate" or key == "UseCIEColor" then
      if value ~= vm.null and type(value) ~= "boolean" then
        return nil, "typecheck"
      end
      return true
    elseif key == "Duplex" then
      if value ~= vm.null and type(value) ~= "boolean" then
        return nil, "typecheck"
      end
      if value == true then return nil, "configurationerror" end
      return true
    elseif key == "Orientation" then
      if math.type(value) ~= "integer" or value < 0 or value > 3 then
        return nil, "rangecheck"
      end
      return true
    elseif key == "ProcessColorModel" then
      local text = name_text(value)
      if text ~= "DeviceGray" and text ~= "DeviceRGB" and
         text ~= "DeviceCMYK" then
        return nil, "rangecheck"
      end
      return true
    elseif key == "SeparationColorNames" then
      local names = array_values(value)
      if not names then return nil, "typecheck" end
      for i = 1, #names do
        if not is_name(names[i]) then return nil, "typecheck" end
      end
      return true
    elseif key == "Policies" or key == "InputAttributes" or
           key == "OutputAttributes" then
      if not is_dictionary(value) or not value.readable then
        return nil, "typecheck"
      end
      return true
    elseif key == "BeginPage" or key == "EndPage" or key == "Install" then
      if value ~= vm.null and not is_procedure(value) then
        return nil, "typecheck"
      end
      return true
    end
    return true
  end
  local function merge_subdictionary(old, new)
    if is_dictionary(old) and is_dictionary(new) then
      local merged = vm.dictionary_new(0)
      for i = 1, #old.data do
        local ok = vm.dictionary_put(merged, old.data[i].key, old.data[i].value)
        if not ok then return nil, "limitcheck" end
      end
      for i = 1, #new.data do
        local ok = vm.dictionary_put(merged, new.data[i].key, new.data[i].value)
        if not ok then return nil, "limitcheck" end
      end
      return merged
    end
    return new
  end
  local call_page_procedure
  function graphics.page_device_dictionary()
    local dictionary = vm.dictionary_new(0)
    dictionary.global = false
    local state = graphics.current
    if state.device == graphics.device and state.page_device then
      dictionary.writable = true
      for key, value in pairs(state.page_device) do
        local ok, err = vm.dictionary_put(dictionary, key, value)
        if not ok then return nil, err end
      end
    end
    dictionary.writable = false
    dictionary.readable = true
    return dictionary
  end
  function graphics.configure_page_device(request)
    if not is_dictionary(request) then return nil, "typecheck" end
    if not request.readable then return nil, "invalidaccess" end
    if graphics.in_page_procedure then return nil, "undefined" end
    local state = graphics.current
    local merged = {}
    if state.device == graphics.device and state.page_device then
      for key, value in pairs(state.page_device) do merged[key] = value end
    else
      for key, value in pairs(default_page_device()) do merged[key] = value end
    end
    for i = 1, #request.data do
      local key = vm.dictionary_key(request.data[i].key)
      if type(key) ~= "string" then return nil, "typecheck" end
      if supported_page_keys[key] then
        local value = request.data[i].value
        local ok, err = validate_page_value(key, value)
        if not ok then return nil, err end
        if key == "Policies" or key == "InputAttributes" or
           key == "OutputAttributes" then
          value, err = merge_subdictionary(merged[key], value)
          if not value then return nil, err end
        end
        merged[key] = value
      end
    end
    if state.device == graphics.device and state.page_device then
      local ok, transmit = call_page_procedure("EndPage", {graphics.page_count, 2})
      if not ok then return nil, transmit end
      if transmit == true then
        local delivered, err = graphics.device.output(true)
        if delivered == false or err then return nil, err or "ioerror" end
      end
    end
    state = graphics.current
    state.device = graphics.device
    state.page_device = merged
    state.default_matrix = nil
    graphics.reset(true)
    local installed, install_error = call_page_procedure("Install", {})
    if not installed then return nil, install_error end
    state = graphics.current
    state.default_matrix = copy_value(state.ctm)
    graphics.device.marks = {}
    graphics.reset()
    graphics.page_count = 0
    local ok, err = call_page_procedure("BeginPage", {0})
    if not ok then return nil, err end
    return true
  end
  function graphics.use_null_device()
    if graphics.in_page_procedure then return nil, "undefined" end
    local state = graphics.current
    state.device = null_device
    state.page_device = nil
    state.default_matrix = nil
    return graphics.initclip()
  end
  function graphics.is_null_device()
    return graphics.current.device ~= graphics.device
  end
  function graphics.output_page(kind)
    local state = graphics.current
    if state.device ~= graphics.device then return true end
    if graphics.in_page_procedure then return nil, "undefined" end
    local ok, transmit = call_page_procedure("EndPage",
                                             {graphics.page_count, 0})
    if not ok then return nil, transmit end
    if transmit ~= false then
      local copies = scalar(state.page_device.NumCopies)
      if copies == vm.null then
        local dict, index = vm.dictionary_find("#copies")
        copies = dict and scalar(dict.data[index].value)
        if math.type(copies) ~= "integer" or copies < 1 then copies = 1 end
      end
      if copies > graphics.limit then return nil, "limitcheck" end
      for i = 1, copies do
        local delivered, err = state.device.output(i == copies)
        if delivered == false or err then return nil, err or "ioerror" end
      end
    end
    if kind == "showpage" then
      graphics.reset()
      graphics.page_count = graphics.page_count + 1
    end
    ok, transmit = call_page_procedure("BeginPage", {graphics.page_count})
    if not ok then return nil, transmit end
    return true
  end
  call_page_procedure = function(name, arguments)
    local state = graphics.current
    local procedure = state.page_device and state.page_device[name]
    if procedure == nil or procedure == vm.null then return true, nil end
    if not is_procedure(procedure) then return nil, "typecheck" end
    if graphics.in_page_procedure then return nil, "undefined" end
    if #arguments > vm.limit then return nil, "stackoverflow" end
    graphics.in_page_procedure = true
    local saved = vm.stack
    local scratch = {}
    for i = 1, #arguments do scratch[i] = arguments[i] end
    vm.stack = scratch
    local ok, err = vm.call(procedure)
    local result
    if ok and name == "EndPage" then
      if #scratch ~= 1 then
        ok, err = nil, "typecheck"
      else
        result = scalar(scratch[#scratch])
        if type(result) ~= "boolean" then ok, err = nil, "typecheck" end
      end
    end
    vm.stack = saved
    graphics.in_page_procedure = false
    if not ok then return nil, err end
    return true, result
  end

  function graphics.reset(device_parameters)
    local state = graphics.current
    state.ctm = copy_value(state.default_matrix or state.device.default_matrix)
    graphics.clear_path(state)
    graphics.initclip()
    state.clip_stack = {}
    state.colorspace = "DeviceGray"
    state.color_space = device_space("DeviceGray")
    state.color = {0.0}
    state.pattern = nil
    state.pattern_underlying = nil
    state.linewidth, state.linecap, state.linejoin = 1.0, 0, 0
    state.miterlimit = 10.0
    state.dash, state.dash_values, state.dash_offset = nil, nil, nil
    if device_parameters then
      state.flatness = default_flatness
      state.smoothness = 0.0
      state.black_generation = identity_procedure
      state.undercolor_removal = identity_procedure
      state.halftone = nil
    end
    return true
  end

  initial.color_space = device_space("DeviceGray")
  initial.black_generation = identity_procedure
  initial.undercolor_removal = identity_procedure
  initial.smoothness = 0.0
  initial.page_device = default_page_device()
  graphics.page_count = 0
  graphics.in_page_procedure = false

  -- ---------------------------------------------------------------------
  -- Level 2 and Level 3 geometry: clipping boundaries, rectangle
  -- operands, stroke outlines, user paths and shading dictionaries.
  -- Everything below is additive. Paths stay in device space and the clip
  -- remains a conjunction of filled paths with explicit rules, so the
  -- Level 1 entry points above keep their contracts.
  -- ---------------------------------------------------------------------
  local PS_CURVE_DEPTH = 12
  local PS_AREA_EPSILON = 1e-9
  local PS_POINT_LIMIT = 32768

  local function ps_number(value)
    value = scalar(value)
    return type(value) == "number" and value - value == 0
  end

  local function ps_integer(value)
    value = scalar(value)
    if math.type(value) == "integer" then return value end
  end
  local function ps_sample_bits(bits)
    return bits == 1 or bits == 2 or bits == 4 or bits == 8 or bits == 12 or bits == 16
  end

  local function ps_point(matrix, x, y)
    return x * matrix[1] + y * matrix[3] + matrix[5],
           x * matrix[2] + y * matrix[4] + matrix[6]
  end

  local function ps_inverse(matrix)
    local a, b, c, d = matrix[1] * 1.0, matrix[2] * 1.0, matrix[3] * 1.0, matrix[4] * 1.0
    local det = a * d - b * c
    if det == 0 or det - det ~= 0 then return nil end
    return d / det, -b / det, -c / det, a / det,
           (c * matrix[6] - d * matrix[5]) / det,
           (b * matrix[5] - a * matrix[6]) / det
  end

  function graphics.pathforall()
    local s, n = vm.stack, #vm.stack
    if n < 4 then return nil, "stackunderflow" end
    for i = n - 3, n do
      if not is_procedure(s[i]) then return nil, "typecheck" end
    end
    for i = n - 3, n do
      if not vm.composite_can_execute(s[i]) then return nil, "invalidaccess" end
    end
    local procedures = {moveto = s[n - 3], lineto = s[n - 2],
                        curveto = s[n - 1], closepath = s[n]}
    local state, elements = graphics.current, {}
    local path = state.path
    if #path > 0 then
      local inverse = {ps_inverse(state.ctm)}
      if not inverse[1] then return nil, "undefinedresult" end
      for i = 1, #path do
        local segment = path[i]
        -- Path construction retains consecutive moves in the recording.
        -- Only the last one is an effective subpath start.
        if segment.op ~= "moveto" or i == #path or path[i + 1].op ~= "moveto" then
          local points = {}
          if segment.points then
            for j = 1, #segment.points, 2 do
              local x, y = ps_point(inverse, segment.points[j], segment.points[j + 1])
              if not finite(x) or not finite(y) then return nil, "rangecheck" end
              points[j], points[j + 1] = x, y
            end
          end
          elements[#elements + 1] = {op = segment.op, points = points}
        end
      end
    end
    for i = n - 3, n do s[i] = nil end
    if #elements > 0 then
      -- Use the normal loop frame so exit and stop unwind the enumeration.
      vm.execution[#vm.execution + 1] = {kind = "loop", index = 1, procedures = procedures,
        next = function(frame)
          local element = elements[frame.index]
          if not element then return nil end
          frame.index = frame.index + 1
          frame.proc = frame.procedures[element.op]
          return element.points
        end}
    end
    return true
  end

  local function ps_concatenate(first, second)
    local result = {
      first[1] * second[1] + first[2] * second[3],
      first[1] * second[2] + first[2] * second[4],
      first[3] * second[1] + first[4] * second[3],
      first[3] * second[2] + first[4] * second[4],
      first[5] * second[1] + first[6] * second[3] + second[5],
      first[5] * second[2] + first[6] * second[4] + second[6]
    }
    for i = 1, 6 do
      if result[i] - result[i] ~= 0 then return nil end
    end
    return result
  end

  local function ps_matrix_operand(object)
    local kind = vm.composite_kind(object)
    if kind ~= "array" and kind ~= "packedarray" then return nil, "typecheck" end
    if not object.readable then return nil, "invalidaccess" end
    if object.length ~= 6 then return nil, "rangecheck" end
    local result = {}
    for i = 1, 6 do
      local value = scalar(object.data[object.offset + i])
      if not ps_number(value) then return nil, "typecheck" end
      result[i] = value * 1.0
    end
    return result
  end

  -- A number array or an encoded number string (PLRM 3.14.5): a 4-byte
  -- homogeneous-array header followed by fixed-point or IEEE values.
  local function ps_number_sequence(object)
    local kind = vm.composite_kind(object)
    if kind == "array" or kind == "packedarray" then
      if not object.readable then return nil, "invalidaccess" end
      local values = {}
      for i = 1, object.length do
        local value = scalar(object.data[object.offset + i])
        if not ps_number(value) then return nil, "typecheck" end
        values[i] = value
      end
      return values
    end
    if kind ~= "string" then return nil, "typecheck" end
    if not object.readable then return nil, "invalidaccess" end
    local bytes = {}
    for i = 1, object.length do
      bytes[i] = string.char(object.data[object.offset + i])
    end
    local source = table.concat(bytes)
    if #source < 4 or string.byte(source, 1) ~= 149 then return nil, "rangecheck" end
    local representation = string.byte(source, 2)
    local little = representation >= 128
    if little then representation = representation - 128 end
    local order = "<"
    if not little then order = ">" end
    local count
    if little then
      count = string.byte(source, 4) * 256 + string.byte(source, 3)
    else
      count = string.byte(source, 3) * 256 + string.byte(source, 4)
    end
    local values = {}
    local position = 5
    if representation <= 31 or (representation >= 32 and representation <= 47) then
      local scale, format, width
      if representation <= 31 then
        scale, format, width = representation, order .. "i4", 4
      else
        scale, format, width = representation - 32, order .. "i2", 2
      end
      if #source < 4 + count * width then return nil, "rangecheck" end
      for i = 1, count do
        local raw = string.unpack(format, source, position)
        position = position + width
        if scale == 0 then
          values[i] = raw // 1
        else
          values[i] = raw / (2 ^ scale)
        end
      end
    elseif representation == 48 or representation == 49 then
      -- Representation 49 is the host-native real; the recording device has
      -- no host format, so it shares the IEEE high/low-order decoding.
      if #source < 4 + count * 4 then return nil, "rangecheck" end
      for i = 1, count do
        values[i] = string.unpack(order .. "f", source, position)
        position = position + 4
      end
    else
      return nil, "rangecheck"
    end
    return values
  end
  graphics.number_sequence = ps_number_sequence

  local function ps_flatten_curve(out, flatness, x0, y0, x1, y1, x2, y2, x3, y3, depth)
    -- Represent the chord as a cubic with equally spaced control points.
    -- The control points of the difference curve bound the approximation
    -- error, including for collinear curves that overshoot the chord.
    local dx, dy = (x3 - x0) / 3, (y3 - y0) / 3
    local dx1, dy1 = x1 - x0 - dx, y1 - y0 - dy
    local dx2, dy2 = x2 - x3 + dx, y2 - y3 + dy
    local tolerance2 = flatness * flatness
    if dx1 * dx1 + dy1 * dy1 <= tolerance2 and dx2 * dx2 + dy2 * dy2 <= tolerance2 then
      if #out >= PS_POINT_LIMIT then return nil end
      out[#out + 1] = {op = "lineto", points = {x3, y3}}
      return true
    end
    if depth >= PS_CURVE_DEPTH then return nil end
    local x01, y01 = x0 / 2 + x1 / 2, y0 / 2 + y1 / 2
    local x12, y12 = x1 / 2 + x2 / 2, y1 / 2 + y2 / 2
    local x23, y23 = x2 / 2 + x3 / 2, y2 / 2 + y3 / 2
    local x012, y012 = x01 / 2 + x12 / 2, y01 / 2 + y12 / 2
    local x123, y123 = x12 / 2 + x23 / 2, y12 / 2 + y23 / 2
    local xm, ym = x012 / 2 + x123 / 2, y012 / 2 + y123 / 2
    return ps_flatten_curve(out, flatness, x0, y0, x01, y01, x012, y012, xm, ym, depth + 1)
       and ps_flatten_curve(out, flatness, xm, ym, x123, y123, x23, y23, x3, y3, depth + 1)
  end

  local function ps_flatten_path(path, flatness)
    local out
    local x, y, start_x, start_y
    for i = 1, #path do
      local segment = path[i]
      local op, p = segment.op, segment.points
      if op == "curveto" then
        if not out then
          if #path > PS_POINT_LIMIT then return nil, "limitcheck" end
          out = {}
          for j = 1, i - 1 do out[j] = path[j] end
        end
        if not ps_flatten_curve(out, flatness, x, y, p[1], p[2], p[3], p[4], p[5], p[6], 0) then
          return nil, "limitcheck"
        end
        x, y = p[5], p[6]
      else
        if out then
          if #out >= PS_POINT_LIMIT then return nil, "limitcheck" end
          out[#out + 1] = segment
        end
        if op == "closepath" then
          x, y = start_x, start_y
        else
          x, y = p[1], p[2]
          if op == "moveto" then start_x, start_y = x, y end
        end
      end
    end
    return out or path
  end

  function graphics.flattenpath()
    local state = graphics.current
    local path, err = ps_flatten_path(state.path, state.flatness)
    if not path then return nil, err end
    state.path = path
    return true
  end

  -- Flatten a stored device-space path into subpaths of straight segments.
  local function ps_subpaths(path, flatness)
    local flat, err = ps_flatten_path(path, flatness)
    if not flat then return nil, err end
    local result, current = {}, nil
    local function finish()
      if current then
        result[#result + 1] = current
        current = nil
      end
    end
    for i = 1, #flat do
      local segment = flat[i]
      local op = segment.op
      if op == "moveto" then
        finish()
        local p = segment.points
        current = {points = {p[1], p[2]}, closed = false}
      elseif op == "lineto" then
        local p = segment.points
        if not current then current = {points = {}, closed = false} end
        current.points[#current.points + 1] = p[1]
        current.points[#current.points + 1] = p[2]
      elseif op == "closepath" then
        if current then
          current.closed = true
          finish()
        end
      end
    end
    finish()
    return result
  end

  local function ps_deduplicate(points)
    local out = {}
    for i = 1, #points, 2 do
      local x, y = points[i], points[i + 1]
      local n = #out
      if n == 0 or out[n - 1] ~= x or out[n] ~= y then
        out[#out + 1] = x
        out[#out + 1] = y
      end
    end
    return out
  end

  local function ps_reverse(points)
    local out = {}
    for i = #points - 1, 1, -2 do
      out[#out + 1] = points[i]
      out[#out + 1] = points[i + 1]
    end
    return out
  end

  local function ps_area(points)
    local count = #points / 2
    if count < 3 then return 0 end
    local sum = 0
    for i = 1, count do
      local j = i % count + 1
      sum = sum + points[2 * i - 1] * points[2 * j] - points[2 * j - 1] * points[2 * i]
    end
    return sum / 2
  end

  local function ps_edge_x(edge, y)
    return edge.x0 + (y - edge.y0) * (edge.x1 - edge.x0) / (edge.y1 - edge.y0)
  end

  -- Decompose filled subpaths into trapezoids. Split at edge crossings as
  -- well as at vertices so the winding order is constant within each slab.
  local function ps_trapezoids(subpaths, rule)
    local edges, ys, seen = {}, {}, {}
    local function split_at(y)
      if not seen[y] then
        seen[y] = true
        ys[#ys + 1] = y
      end
    end
    local function add_edge(x0, y0, x1, y1)
      if y0 == y1 then return end
      edges[#edges + 1] = {x0 = x0, y0 = y0, x1 = x1, y1 = y1,
                          low = math.min(y0, y1), high = math.max(y0, y1)}
      split_at(y0)
      split_at(y1)
    end
    for i = 1, #subpaths do
      local points = ps_deduplicate(subpaths[i].points)
      local count = #points / 2
      if count >= 2 then
        for k = 1, count do
          local next_index = k % count + 1
          add_edge(points[2 * k - 1], points[2 * k],
                   points[2 * next_index - 1], points[2 * next_index])
        end
      end
    end
    if #edges == 0 then return {} end
    if #edges > graphics.limit then return nil, "limitcheck" end
    for i = 1, #edges do
      local a = edges[i]
      for j = i + 1, #edges do
        local b = edges[j]
        local low, high = math.max(a.low, b.low), math.min(a.high, b.high)
        if low < high then
          local start = ps_edge_x(a, low) - ps_edge_x(b, low)
          local finish = ps_edge_x(a, high) - ps_edge_x(b, high)
          if (start < 0 and finish > 0) or (start > 0 and finish < 0) then
            local y = low + (high - low) * (start / (start - finish))
            if y > low and y < high then split_at(y) end
          end
          if #ys > graphics.limit then return nil, "limitcheck" end
        end
      end
    end
    table.sort(ys)
    local result = {}
    for s = 1, #ys - 1 do
      local y0, y1 = ys[s], ys[s + 1]
      if y1 > y0 then
        local middle = (y0 + y1) / 2
        local crossings = {}
        for e = 1, #edges do
          local edge = edges[e]
          if edge.low <= y0 and edge.high >= y1 then
            crossings[#crossings + 1] = {
              x = ps_edge_x(edge, middle),
              direction = edge.y1 > edge.y0 and 1 or -1,
              edge = edge
            }
          end
        end
        table.sort(crossings, function(a, b) return a.x < b.x end)
        local winding = 0
        for c = 1, #crossings - 1 do
          winding = winding + crossings[c].direction
          local inside
          if rule == "evenodd" then inside = c % 2 == 1 else inside = winding ~= 0 end
          if inside then
            local left, right = crossings[c], crossings[c + 1]
            local left0, left1 = ps_edge_x(left.edge, y0), ps_edge_x(left.edge, y1)
            local right0, right1 = ps_edge_x(right.edge, y0), ps_edge_x(right.edge, y1)
            local quad = {left0, y0, right0, y0, right1, y1, left1, y1}
            if ps_area(quad) < 0 then
              quad = {left0, y0, left1, y1, right1, y1, right0, y0}
            end
            if math.abs(ps_area(quad)) > PS_AREA_EPSILON then
              result[#result + 1] = quad
              if #result > graphics.limit then return nil, "limitcheck" end
            end
          end
        end
      end
    end
    return result
  end

  -- Sutherland-Hodgman clipping of a convex subject by a convex CCW clip.
  local function ps_clip_convex(subject, clip)
    local result = subject
    local count = #clip / 2
    for i = 1, count do
      local ax, ay = clip[2 * i - 1], clip[2 * i]
      local next_index = i % count + 1
      local bx, by = clip[2 * next_index - 1], clip[2 * next_index]
      local nx, ny = ay - by, bx - ax
      local input = result
      result = {}
      local n = #input / 2
      if n == 0 then return {} end
      local function side(px, py) return (px - ax) * nx + (py - ay) * ny end
      for k = 1, n do
        local mx, my = input[2 * k - 1], input[2 * k]
        local q = k % n + 1
        local ux, uy = input[2 * q - 1], input[2 * q]
        local sm, su = side(mx, my), side(ux, uy)
        if sm >= 0 then
          result[#result + 1] = mx
          result[#result + 1] = my
        end
        if (sm >= 0) ~= (su >= 0) then
          local t = sm / (sm - su)
          result[#result + 1] = mx + t * (ux - mx)
          result[#result + 1] = my + t * (uy - my)
        end
      end
    end
    return result
  end

  local function ps_intersect_regions(first, second)
    local result = {}
    for i = 1, #first do
      for j = 1, #second do
        local polygon = ps_clip_convex(first[i], second[j])
        if #polygon >= 6 and math.abs(ps_area(polygon)) > PS_AREA_EPSILON then
          result[#result + 1] = polygon
          if #result > graphics.limit then return nil end
        end
      end
    end
    return result
  end

  -- Materialize the clipping intersection as convex device-space polygons.
  local function ps_clip_region()
    local state = graphics.current
    local region
    local size = state.page_device and number_array(state.page_device.PageSize, 2)
    if size then
      region = {{0, 0, size[1], 0, size[1], size[2], 0, size[2]}}
    end
    for i = 1, #state.clip do
      local entry = state.clip[i]
      local subpaths, why = ps_subpaths(entry.path, entry.flatness or default_flatness)
      if not subpaths then return nil, why end
      local quads, err = ps_trapezoids(subpaths, entry.rule)
      if not quads then return nil, err end
      if #quads == 0 then return {} end
      if not region then
        region = quads
      else
        region = ps_intersect_regions(region, quads)
        if not region then return nil, "limitcheck" end
        if #region == 0 then return {} end
      end
    end
    return region or {}
  end

  function graphics.clippath()
    local state = graphics.current
    local region, err = ps_clip_region()
    if not region then return nil, err end
    if state.device == null_device and #state.clip == 1 then
      state.path = copy_value(state.clip[1].path)
      state.point, state.subpath = {0, 0}, {0, 0}
      state.path_box = nil
      return true
    end
    local path = {}
    for i = 1, #region do
      local polygon = region[i]
      path[#path + 1] = {op = "moveto", points = {polygon[1], polygon[2]}}
      for k = 3, #polygon, 2 do
        path[#path + 1] = {op = "lineto", points = {polygon[k], polygon[k + 1]}}
      end
      path[#path + 1] = {op = "closepath"}
    end
    state.path, state.path_box = path, nil
    if #path > 0 then
      local points = region[#region]
      state.point = {points[1], points[2]}
      state.subpath = {points[1], points[2]}
    else
      state.point, state.subpath = nil, nil
    end
    return true
  end

  -- Decode the rectangle operand forms shared by rectclip, rectfill and
  -- rectstroke. Returns rectangles, optional matrix and the operand count.
  local function ps_rectangles(allow_matrix)
    local s, n = vm.stack, #vm.stack
    if n < 1 then return nil, nil, nil, "stackunderflow" end
    local top = s[n]
    local kind = vm.composite_kind(top)
    local matrix, values, used
    if allow_matrix and (kind == "array" or kind == "packedarray") and n >= 2 then
      local candidate, candidate_error = ps_matrix_operand(top)
      if not candidate and candidate_error == "invalidaccess" then
        return nil, nil, nil, candidate_error
      end
      if candidate then
        local below = s[n - 1]
        local below_kind = vm.composite_kind(below)
        if ps_number(below) then
          if n < 5 then return nil, nil, nil, "stackunderflow" end
          for i = n - 4, n - 1 do
            if not ps_number(s[i]) then return nil, nil, nil, "typecheck" end
          end
          matrix, values, used = candidate, {scalar(s[n - 4]), scalar(s[n - 3]), scalar(s[n - 2]), scalar(s[n - 1])}, 5
        elseif below_kind == "array" or below_kind == "packedarray" or below_kind == "string" then
          local err
          values, err = ps_number_sequence(below)
          if not values then return nil, nil, nil, err end
          matrix, used = candidate, 2
        end
      end
    end
    if not values then
      if ps_number(top) then
        if n < 4 then return nil, nil, nil, "stackunderflow" end
        for i = n - 3, n do
          if not ps_number(s[i]) then return nil, nil, nil, "typecheck" end
        end
        values, used = {scalar(s[n - 3]), scalar(s[n - 2]), scalar(s[n - 1]), scalar(s[n])}, 4
      elseif kind == "array" or kind == "packedarray" or kind == "string" then
        local err
        values, err = ps_number_sequence(top)
        if not values then return nil, nil, nil, err end
        used = 1
      else
        return nil, nil, nil, "typecheck"
      end
    end
    if #values % 4 ~= 0 then return nil, nil, nil, "typecheck" end
    if #values / 4 > graphics.limit then return nil, nil, nil, "limitcheck" end
    local rectangles = {}
    for i = 1, #values, 4 do
      rectangles[#rectangles + 1] = {values[i], values[i + 1], values[i + 2], values[i + 3]}
    end
    return rectangles, matrix, used
  end

  -- Rectangles are counterclockwise in user space; the CTM maps them into
  -- the device-space path representation.
  local function ps_rect_path(rectangles, matrix)
    local path = {}
    for i = 1, #rectangles do
      local r = rectangles[i]
      local x, y = r[1] * 1.0, r[2] * 1.0
      local right, top = x + r[3], y + r[4]
      local corners = {{x, y}, {right, y}, {right, top}, {x, top}}
      if (r[3] < 0) ~= (r[4] < 0) then corners[2], corners[4] = corners[4], corners[2] end
      local points = {}
      for k = 1, 4 do
        local x, y = ps_point(matrix, corners[k][1] * 1.0, corners[k][2] * 1.0)
        if x - x ~= 0 or y - y ~= 0 then return nil, "rangecheck" end
        points[#points + 1] = x
        points[#points + 1] = y
      end
      path[#path + 1] = {op = "moveto", points = {points[1], points[2]}}
      for k = 3, 8, 2 do
        path[#path + 1] = {op = "lineto", points = {points[k], points[k + 1]}}
      end
      path[#path + 1] = {op = "closepath"}
    end
    return path
  end

  -- Record a painting of an explicit path. The current path, current point
  -- and CTM are not modified; the optional matrix is stored in the snapshot.
  function graphics.paint_path(operation, path, matrix)
    local state = graphics.current
    local snapshot = clone(state)
    snapshot.device = nil
    snapshot.path = copy_value(path)
    snapshot.path_box = nil
    if matrix then
      snapshot.ctm = {matrix[1], matrix[2], matrix[3], matrix[4], matrix[5], matrix[6]}
    end
    return record_mark(state.device, {operation = operation, state = snapshot})
  end

  function graphics.rect_paint(operation)
    local rectangles, matrix, used, err = ps_rectangles(operation == "stroke")
    if not rectangles then return nil, err end
    local state = graphics.current
    local path, build_error = ps_rect_path(rectangles, state.ctm)
    if not path then return nil, build_error end
    local ctm
    if matrix then
      ctm = ps_concatenate(matrix, state.ctm)
      if not ctm then return nil, "rangecheck" end
    end
    local ok, paint_error = graphics.paint_path(operation, path, ctm)
    if not ok then return nil, paint_error end
    local s, n = vm.stack, #vm.stack
    for i = 1, used do s[n - i + 1] = nil end
    return true
  end

  function graphics.rect_clip()
    local rectangles, _, used, err = ps_rectangles(false)
    if not rectangles then return nil, err end
    local state = graphics.current
    if #state.clip >= graphics.limit then return nil, "limitcheck" end
    local path, build_error = ps_rect_path(rectangles, state.ctm)
    if not path then return nil, build_error end
    local saved_path, saved_point, saved_subpath = state.path, state.point, state.subpath
    state.path = path
    local ok = graphics.intersect_clip("nonzero")
    if not ok then
      state.path, state.point, state.subpath = saved_path, saved_point, saved_subpath
      return nil, "limitcheck"
    end
    graphics.clear_path(state)
    local s, n = vm.stack, #vm.stack
    for i = 1, used do s[n - i + 1] = nil end
    return true
  end

  local function ps_arc_points(out, cx, cy, radius, from, to, direction)
    local sweep = to - from
    if direction > 0 then
      while sweep < 0 do sweep = sweep + 2 * math.pi end
      while sweep > 2 * math.pi do sweep = sweep - 2 * math.pi end
    else
      while sweep > 0 do sweep = sweep - 2 * math.pi end
      while sweep < -2 * math.pi do sweep = sweep + 2 * math.pi end
    end
    local steps = math.max(1, math.ceil(math.abs(sweep) / (math.pi / 8)))
    for i = 1, steps do
      local angle = from + sweep * i / steps
      out[#out + 1] = cx + radius * math.cos(angle)
      out[#out + 1] = cy + radius * math.sin(angle)
    end
  end

  local function ps_line_intersection(ax, ay, adx, ady, bx, by, bdx, bdy)
    local det = adx * bdy - ady * bdx
    if math.abs(det) < 1e-12 then return nil end
    local t = ((bx - ax) * bdy - (by - ay) * bdx) / det
    return ax + t * adx, ay + t * ady
  end

  local function ps_join(out, px, py, ax, ay, bx, by, adx, ady, bdx, bdy,
                         distance, join, miterlimit)
    local cross = adx * bdy - ady * bdx
    local function push(x, y)
      local n = #out
      if n > 0 and out[n - 1] == x and out[n] == y then return end
      out[#out + 1] = x
      out[#out + 1] = y
    end
    if math.abs(cross) < 1e-12 then
      push(bx, by)
      return
    end
    if cross * distance < 0 then
      if join == 1 then
        local from = math.atan(ay - py, ax - px)
        local to = math.atan(by - py, bx - px)
        local sweep = to - from
        while sweep > math.pi do sweep = sweep - 2 * math.pi end
        while sweep < -math.pi do sweep = sweep + 2 * math.pi end
        push(ax, ay)
        ps_arc_points(out, px, py, math.abs(distance), from, from + sweep,
                      sweep >= 0 and 1 or -1)
        return
      elseif join == 0 then
        local mx, my = ps_line_intersection(ax, ay, adx, ady, bx, by, bdx, bdy)
        if mx then
          local limit = math.abs(distance) * miterlimit
          local dx, dy = mx - px, my - py
          if dx * dx + dy * dy <= limit * limit then
            push(mx, my)
            return
          end
        end
      end
    else
      local mx, my = ps_line_intersection(ax, ay, adx, ady, bx, by, bdx, bdy)
      if mx then
        local dx, dy = mx - px, my - py
        if dx * dx + dy * dy <= 16 * distance * distance then
          push(mx, my)
          return
        end
      end
    end
    push(ax, ay)
    push(bx, by)
  end

  local function ps_offset_open(points, distance, join, miterlimit)
    local count = #points / 2
    local dirs, normals = {}, {}
    for i = 1, count - 1 do
      local dx = points[2 * i + 1] - points[2 * i - 1]
      local dy = points[2 * i + 2] - points[2 * i]
      local length = math.sqrt(dx * dx + dy * dy)
      dx, dy = dx / length, dy / length
      dirs[i] = {dx, dy}
      normals[i] = {-dy * distance, dx * distance}
    end
    local out = {}
    local function push(x, y)
      local n = #out
      if n > 0 and out[n - 1] == x and out[n] == y then return end
      out[#out + 1] = x
      out[#out + 1] = y
    end
    push(points[1] + normals[1][1], points[2] + normals[1][2])
    for i = 2, count - 1 do
      local px, py = points[2 * i - 1], points[2 * i]
      local ax, ay = px + normals[i - 1][1], py + normals[i - 1][2]
      local bx, by = px + normals[i][1], py + normals[i][2]
      ps_join(out, px, py, ax, ay, bx, by,
              dirs[i - 1][1], dirs[i - 1][2], dirs[i][1], dirs[i][2],
              distance, join, miterlimit)
      push(bx, by)
    end
    push(points[2 * count - 1] + normals[count - 1][1],
         points[2 * count] + normals[count - 1][2])
    return out
  end

  local function ps_offset_closed(points, distance, join, miterlimit)
    local count = #points / 2
    local dirs, normals = {}, {}
    for i = 1, count do
      local j = i % count + 1
      local dx = points[2 * j - 1] - points[2 * i - 1]
      local dy = points[2 * j] - points[2 * i]
      local length = math.sqrt(dx * dx + dy * dy)
      dx, dy = dx / length, dy / length
      dirs[i] = {dx, dy}
      normals[i] = {-dy * distance, dx * distance}
    end
    local out = {}
    for i = 1, count do
      local previous = i == 1 and count or i - 1
      local px, py = points[2 * i - 1], points[2 * i]
      local ax, ay = px + normals[previous][1], py + normals[previous][2]
      local bx, by = px + normals[i][1], py + normals[i][2]
      ps_join(out, px, py, ax, ay, bx, by,
              dirs[previous][1], dirs[previous][2], dirs[i][1], dirs[i][2],
              distance, join, miterlimit)
    end
    return out
  end

  local function ps_cap(out, cx, cy, dx, dy, halfwidth, cap, start)
    if cap == 0 then return end
    local angle = math.atan(dy, dx)
    local leftx, lefty = cx - dy * halfwidth, cy + dx * halfwidth
    local rightx, righty = cx + dy * halfwidth, cy - dx * halfwidth
    if cap == 1 then
      if start then
        ps_arc_points(out, cx, cy, halfwidth, angle - math.pi / 2, angle + math.pi / 2, -1)
      else
        ps_arc_points(out, cx, cy, halfwidth, angle + math.pi / 2, angle - math.pi / 2, -1)
      end
    else
      local ex, ey = dx * halfwidth, dy * halfwidth
      if start then
        ex, ey = -ex, -ey
        out[#out + 1] = rightx + ex
        out[#out + 1] = righty + ey
        out[#out + 1] = leftx + ex
        out[#out + 1] = lefty + ey
      else
        out[#out + 1] = leftx + ex
        out[#out + 1] = lefty + ey
        out[#out + 1] = rightx + ex
        out[#out + 1] = righty + ey
      end
    end
  end

  local function ps_open_outline(points, halfwidth, cap, join, miterlimit)
    local left = ps_offset_open(points, halfwidth, join, miterlimit)
    local right = ps_offset_open(points, -halfwidth, join, miterlimit)
    local count = #points / 2
    local dx = points[2 * count - 1] - points[2 * count - 3]
    local dy = points[2 * count] - points[2 * count - 2]
    local length = math.sqrt(dx * dx + dy * dy)
    dx, dy = dx / length, dy / length
    local polygon = {}
    for i = 1, #left do polygon[#polygon + 1] = left[i] end
    ps_cap(polygon, points[2 * count - 1], points[2 * count], dx, dy, halfwidth, cap, false)
    for i = #right - 1, 1, -2 do
      polygon[#polygon + 1] = right[i]
      polygon[#polygon + 1] = right[i + 1]
    end
    local sx = points[3] - points[1]
    local sy = points[4] - points[2]
    local slength = math.sqrt(sx * sx + sy * sy)
    sx, sy = sx / slength, sy / slength
    ps_cap(polygon, points[1], points[2], sx, sy, halfwidth, cap, true)
    return polygon
  end

  -- Split a flat polyline into dash pieces using the user-space pattern.
  local function ps_dash_pieces(points, pattern, phase)
    local sequence = {}
    for i = 1, #pattern do sequence[i] = pattern[i] end
    if #sequence == 0 then return {points} end
    if #sequence % 2 == 1 then
      for i = 1, #sequence do sequence[#sequence + 1] = sequence[i] end
    end
    local total = 0
    for i = 1, #sequence do total = total + sequence[i] end
    if total <= 0 then return {points} end
    local index, remaining, on = 1, sequence[1], true
    local position = phase % total
    if position < 0 then position = position + total end
    local guard = #sequence + 1
    while position > 0 and guard > 0 do
      if sequence[index] == 0 then
        index = index % #sequence + 1
        remaining = sequence[index]
        on = not on
      elseif position >= sequence[index] then
        position = position - sequence[index]
        index = index % #sequence + 1
        remaining = sequence[index]
        on = not on
      else
        remaining = sequence[index] - position
        position = 0
      end
      guard = guard - 1
    end
    local result, current = {}, nil
    if on then current = {points[1], points[2]} end
    local x, y = points[1], points[2]
    local i = 3
    while i <= #points do
      local nx, ny = points[i], points[i + 1]
      local dx, dy = nx - x, ny - y
      local length = math.sqrt(dx * dx + dy * dy)
      while length > 0 do
        if remaining <= 0 then
          local steps = #sequence + 1
          repeat
            index = index % #sequence + 1
            remaining = sequence[index]
            on = not on
            steps = steps - 1
          until remaining > 0 or steps <= 0
          if on then current = {x, y} end
        elseif remaining >= length then
          remaining = remaining - length
          if current then
            current[#current + 1] = nx
            current[#current + 1] = ny
          end
          x, y = nx, ny
          length = 0
        else
          local fraction = remaining / length
          local mx, my = x + dx * fraction, y + dy * fraction
          if current then
            current[#current + 1] = mx
            current[#current + 1] = my
            result[#result + 1] = current
            if #result > PS_POINT_LIMIT then return nil, "limitcheck" end
            current = nil
          end
          x, y = mx, my
          local rest = length - remaining
          if rest == length then return nil, "limitcheck" end
          length = rest
          remaining = 0
          index = index % #sequence + 1
          remaining = sequence[index]
          on = not on
          if on then current = {x, y} end
        end
      end
      i = i + 2
    end
    if current and #current >= 4 then result[#result + 1] = current end
    return result
  end

  -- Stroke-to-outline in user space, where the line width applies.
  local function ps_stroke_polygons(subpaths, width, cap, join, miterlimit, dash)
    local halfwidth = math.abs(width) / 2
    local polygons = {}
    if not (halfwidth > 0) then return polygons end
    for i = 1, #subpaths do
      local subpath = subpaths[i]
      local points = ps_deduplicate(subpath.points)
      local last = #points
      if subpath.closed and last > 2 and points[last - 1] == points[1] and points[last] == points[2] then
        points[last - 1], points[last] = nil, nil
      end
      local count = #points / 2
      if count == 1 then
        if subpath.closed then
          local x, y = points[1], points[2]
          if cap == 1 then
            local circle = {}
            ps_arc_points(circle, x, y, halfwidth, 0, 2 * math.pi, 1)
            polygons[#polygons + 1] = circle
          elseif cap == 2 then
            polygons[#polygons + 1] = {
              x - halfwidth, y - halfwidth, x + halfwidth, y - halfwidth,
              x + halfwidth, y + halfwidth, x - halfwidth, y + halfwidth
            }
          end
        end
      elseif count >= 2 then
        local pieces
        if dash and dash.array and #dash.array > 0 then
          local outline_points = points
          if subpath.closed then
            outline_points = {}
            for k = 1, #points do outline_points[k] = points[k] end
            outline_points[#outline_points + 1] = points[1]
            outline_points[#outline_points + 1] = points[2]
          end
          local err
          pieces, err = ps_dash_pieces(outline_points, dash.array, dash.phase or 0)
          if not pieces then return nil, err end
        elseif subpath.closed then
          local left = ps_offset_closed(points, halfwidth, join, miterlimit)
          local right = ps_offset_closed(points, -halfwidth, join, miterlimit)
          local outer, inner
          if math.abs(ps_area(left)) >= math.abs(ps_area(right)) then
            outer, inner = left, right
          else
            outer, inner = right, left
          end
          if ps_area(outer) < 0 then outer = ps_reverse(outer) end
          if ps_area(inner) > 0 then inner = ps_reverse(inner) end
          if #outer >= 6 then polygons[#polygons + 1] = outer end
          if #inner >= 6 then polygons[#polygons + 1] = inner end
        else
          pieces = {points}
        end
        if pieces then
          for k = 1, #pieces do
            local piece = ps_deduplicate(pieces[k])
            if #piece >= 4 then
              local polygon = ps_open_outline(piece, halfwidth, cap, join, miterlimit)
              if #polygon >= 6 then polygons[#polygons + 1] = polygon end
            end
          end
        end
      end
    end
    return polygons
  end

  local function ps_path_point(path)
    for i = #path, 1, -1 do
      local segment = path[i]
      if segment.op == "closepath" then
        for j = i - 1, 1, -1 do
          if path[j].op == "moveto" then
            return {path[j].points[1], path[j].points[2]}
          end
        end
      elseif segment.points then
        local p = segment.points
        return {p[#p - 1], p[#p]}
      end
    end
  end

  function graphics.strokepath()
    local state = graphics.current
    if #state.path == 0 then
      graphics.clear_path(state)
      return true
    end
    local a, b, c, d, e, f = ps_inverse(state.ctm)
    if not a then return nil, "undefinedresult" end
    local inverse = {a, b, c, d, e, f}
    local width = state.linewidth
    if type(width) ~= "number" or width ~= width then width = 1 end
    local cap = state.linecap
    if cap ~= 0 and cap ~= 1 and cap ~= 2 then cap = 0 end
    local join = state.linejoin
    if join ~= 0 and join ~= 1 and join ~= 2 then join = 0 end
    local miterlimit = state.miterlimit
    if type(miterlimit) ~= "number" or miterlimit < 1 then miterlimit = 10 end
    local dash
    if state.dash_values then
      dash = {array = state.dash_values, phase = state.dash_offset or 0}
    end
    local device_subpaths, why = ps_subpaths(state.path, state.flatness)
    if not device_subpaths then return nil, why end
    local user_subpaths = {}
    for i = 1, #device_subpaths do
      local source = device_subpaths[i]
      local target = {points = {}, closed = source.closed}
      for k = 1, #source.points, 2 do
        local x, y = ps_point(inverse, source.points[k], source.points[k + 1])
        if x - x ~= 0 or y - y ~= 0 then return nil, "rangecheck" end
        target.points[#target.points + 1] = x
        target.points[#target.points + 1] = y
      end
      user_subpaths[#user_subpaths + 1] = target
    end
    local polygons, err = ps_stroke_polygons(user_subpaths, width, cap, join, miterlimit, dash)
    if not polygons then return nil, err end
    local path, total = {}, 0
    for i = 1, #polygons do
      local polygon = polygons[i]
      total = total + #polygon / 2
      if total > PS_POINT_LIMIT then return nil, "limitcheck" end
      local points = {}
      for k = 1, #polygon, 2 do
        local x, y = ps_point(state.ctm, polygon[k], polygon[k + 1])
        if x - x ~= 0 or y - y ~= 0 then return nil, "limitcheck" end
        points[#points + 1] = x
        points[#points + 1] = y
      end
      if #points >= 6 then
        path[#path + 1] = {op = "moveto", points = {points[1], points[2]}}
        for k = 3, #points, 2 do
          path[#path + 1] = {op = "lineto", points = {points[k], points[k + 1]}}
        end
        path[#path + 1] = {op = "closepath"}
      end
    end
    state.path, state.path_box = path, nil
    local point = ps_path_point(path)
    if point then
      state.point = point
      state.subpath = {point[1], point[2]}
    else
      state.point, state.subpath = nil, nil
    end
    return true
  end

  -- User paths: ordinary arrays of numbers and operator names, or the
  -- encoded two-element form from PLRM 4.6.2.
  local PS_USER_PATH_OPERATORS = {
    ucache = 0, setbbox = 4, moveto = 2, rmoveto = 2, lineto = 2,
    rlineto = 2, curveto = 6, rcurveto = 6, arc = 5, arcn = 5,
    arct = 5, closepath = 0
  }
  local PS_USER_PATH_CODES = {
    [0] = "setbbox", [1] = "moveto", [2] = "rmoveto", [3] = "lineto",
    [4] = "rlineto", [5] = "curveto", [6] = "rcurveto", [7] = "arc",
    [8] = "arcn", [9] = "arct", [10] = "closepath", [11] = "ucache"
  }

  local function ps_operator_name(value)
    if vm.operator_is(value) then return value.name end
    return name_text(value)
  end

  local function ps_user_path_encoded(data, codes)
    local numbers
    local data_kind = vm.composite_kind(data)
    if data_kind == "string" or data_kind == "array" or data_kind == "packedarray" then
      local err
      numbers, err = ps_number_sequence(data)
      if not numbers then return nil, err end
    else
      return nil, "typecheck"
    end
    if vm.composite_kind(codes) ~= "string" then return nil, "typecheck" end
    if not codes.readable then return nil, "invalidaccess" end
    local ops, position = {}, 1
    local function emit(code)
      if #ops >= PS_POINT_LIMIT then return nil, "limitcheck" end
      local name = PS_USER_PATH_CODES[code]
      if not name then return nil, "typecheck" end
      local count = PS_USER_PATH_OPERATORS[name]
      local args = {}
      for k = 1, count do
        if position > #numbers then return nil, "typecheck" end
        args[k] = numbers[position]
        position = position + 1
      end
      ops[#ops + 1] = {name = name, args = args}
      return true
    end
    local index = 1
    while index <= codes.length do
      local code = codes.data[codes.offset + index]
      if code >= 32 then
        local repeat_count = code - 32
        if repeat_count == 0 or index + 1 > codes.length then return nil, "typecheck" end
        local next_code = codes.data[codes.offset + index + 1]
        if next_code >= 32 then return nil, "typecheck" end
        for _ = 1, repeat_count do
          local ok, err = emit(next_code)
          if not ok then return nil, err end
        end
        index = index + 2
      else
        local ok, err = emit(code)
        if not ok then return nil, err end
        index = index + 1
      end
    end
    if position <= #numbers then return nil, "typecheck" end
    return ops
  end

  local function ps_user_path_decode(object)
    local kind = vm.composite_kind(object)
    if kind ~= "array" and kind ~= "packedarray" then return nil, "typecheck" end
    if not object.readable then return nil, "invalidaccess" end
    local items = {}
    for i = 1, object.length do items[i] = object.data[object.offset + i] end
    if object.length == 2 and vm.composite_kind(items[2]) == "string" then
      return ps_user_path_encoded(items[1], items[2])
    end
    if object.length < 5 then return nil, "typecheck" end
    local ops, args = {}, {}
    for i = 1, object.length do
      local value = scalar(items[i])
      if ps_number(value) then
        args[#args + 1] = value
      else
        local name = ps_operator_name(value)
        if not name or PS_USER_PATH_OPERATORS[name] ~= #args then return nil, "typecheck" end
        ops[#ops + 1] = {name = name, args = args}
        args = {}
      end
    end
    if #args ~= 0 then return nil, "typecheck" end
    return ops
  end

  -- Structural rules from PLRM 4.6.1: optional ucache, mandatory setbbox,
  -- then path construction only.
  local function ps_user_path_check(ops)
    local index = 1
    if ops[1] and ops[1].name == "ucache" then index = 2 end
    local box_op = ops[index]
    if not box_op or box_op.name ~= "setbbox" then return nil, "typecheck" end
    local first_point = false
    for i = index + 1, #ops do
      local name = ops[i].name
      if name == "ucache" or name == "setbbox" then return nil, "typecheck" end
      if not first_point and name ~= "moveto" and name ~= "arc" and name ~= "arcn" then
        return nil, "typecheck"
      end
      if name == "moveto" or name == "arc" or name == "arcn" or name == "arct" then
        first_point = true
      end
    end
    return true
  end

  -- Execute the validated operations against a scratch graphics state and
  -- keep the resulting device-space path. The real state is untouched.
  local function ps_user_path_build(ops)
    local state = graphics.current
    local scratch = clone(state)
    graphics.clear_path(scratch)
    local saved_stack = vm.stack
    graphics.current = scratch
    local outcome, failure
    local raised = pcall(function()
      for i = 1, #ops do
        local name = ops[i].name
        if name ~= "ucache" then
          local arguments = {}
          for k = 1, #ops[i].args do arguments[k] = ops[i].args[k] end
          vm.stack = arguments
          local applied, err
          if name == "setbbox" then
            applied, err = graphics.setbbox()
          elseif name == "arc" or name == "arcn" then
            applied, err = graphics.arc(name)
          elseif name == "arct" then
            applied, err = graphics.tangent("arct")
          else
            applied, err = graphics.path_command(name)
          end
          if not applied then
            outcome, failure = false, err
            return
          end
        end
      end
      outcome = true
    end)
    vm.stack = saved_stack
    graphics.current = state
    if not raised then return nil, "typecheck" end
    if not outcome then return nil, failure end
    return scratch.path
  end

  -- Shared operand/validation path for ufill, ueofill and ustroke.
  function graphics.user_paint(operation)
    local s, n = vm.stack, #vm.stack
    if n < 1 then return nil, "stackunderflow" end
    local operand, matrix, used = s[n], nil, 1
    if operation == "stroke" and n >= 2 then
      local top_kind = vm.composite_kind(s[n])
      if top_kind == "array" or top_kind == "packedarray" then
        local candidate = ps_matrix_operand(s[n])
        local below_kind = vm.composite_kind(s[n - 1])
        if candidate and (below_kind == "array" or below_kind == "packedarray") then
          matrix, operand, used = candidate, s[n - 1], 2
        end
      end
    end
    local ops, err = ps_user_path_decode(operand)
    if not ops then return nil, err end
    local valid, check_error = ps_user_path_check(ops)
    if not valid then return nil, check_error end
    local path, build_error = ps_user_path_build(ops)
    if not path then return nil, build_error end
    local state = graphics.current
    local ctm
    if matrix then
      ctm = ps_concatenate(matrix, state.ctm)
      if not ctm then return nil, "rangecheck" end
    end
    local ok, paint_error = graphics.paint_path(operation, path, ctm)
    if not ok then return nil, paint_error end
    for i = 1, used do s[n - i + 1] = nil end
    return true
  end

  function graphics.user_stroke_path()
    local s, n = vm.stack, #vm.stack
    if n < 1 then return nil, "stackunderflow" end
    local operand, matrix, used = s[n], nil, 1
    if n >= 2 then
      local top_kind = vm.composite_kind(s[n])
      if top_kind == "array" or top_kind == "packedarray" then
        local candidate = ps_matrix_operand(s[n])
        local below_kind = vm.composite_kind(s[n - 1])
        if candidate and (below_kind == "array" or below_kind == "packedarray") then
          matrix, operand, used = candidate, s[n - 1], 2
        end
      end
    end
    local ops, err = ps_user_path_decode(operand)
    if not ops then return nil, err end
    local valid, check_error = ps_user_path_check(ops)
    if not valid then return nil, check_error end
    local path, build_error = ps_user_path_build(ops)
    if not path then return nil, build_error end
    local state = graphics.current
    local saved_path, saved_point, saved_subpath = state.path, state.point, state.subpath
    local saved_ctm = state.ctm
    local saved_box = state.path_box
    state.path = path
    local point = ps_path_point(path)
    state.point = point
    state.subpath = point and {point[1], point[2]} or nil
    if matrix then
      local ctm = ps_concatenate(matrix, saved_ctm)
      if not ctm then
        state.path, state.point, state.subpath = saved_path, saved_point, saved_subpath
        return nil, "rangecheck"
      end
      state.ctm = ctm
    end
    local result, stroke_error = graphics.strokepath()
    state.ctm = saved_ctm
    if not result then
      state.path, state.point, state.subpath = saved_path, saved_point, saved_subpath
      state.path_box = saved_box
      return nil, stroke_error
    end
    for i = 1, used do s[n - i + 1] = nil end
    return true
  end

  -- Shading dictionaries: validate the entries that shfill needs and record
  -- a shading mark for the deferred device.
  local function ps_dict_get(dictionary, key)
    local data = dictionary.data
    for i = 1, #data do
      if data[i].key == key then return data[i].value end
    end
  end

  local function ps_entry(dictionary, key)
    local value = ps_dict_get(dictionary, key)
    if value == nil then return nil, "undefined" end
    return value
  end

  local function ps_entry_numbers(dictionary, key)
    local value, err = ps_entry(dictionary, key)
    if value == nil then return nil, err end
    local values, number_error = ps_number_sequence(value)
    if not values then return nil, number_error end
    return values
  end

  local function ps_check_function(dictionary, inputs, components, depth)
    if depth >= 16 then return nil, "limitcheck" end
    if vm.composite_kind(dictionary) ~= "dict" then return nil, "typecheck" end
    if not dictionary.readable then return nil, "invalidaccess" end
    local ftype = ps_integer(ps_dict_get(dictionary, "FunctionType"))
    if not ftype then return nil, "typecheck" end
    if ftype ~= 0 and ftype ~= 2 and ftype ~= 3 then return nil, "rangecheck" end
    local domain, err = ps_entry_numbers(dictionary, "Domain")
    if not domain then return nil, err end
    if #domain ~= 2 * inputs then return nil, "rangecheck" end
    for i = 1, #domain, 2 do
      if domain[i] > domain[i + 1] then return nil, "rangecheck" end
    end
    local range = ps_dict_get(dictionary, "Range")
    if range ~= nil then
      range, err = ps_number_sequence(range)
      if not range then return nil, err end
      if #range ~= 2 * components then return nil, "rangecheck" end
      for i = 1, #range, 2 do
        if range[i] > range[i + 1] then return nil, "rangecheck" end
      end
    end
    if ftype == 0 then
      if not range then return nil, "undefined" end
      local data, data_error = ps_entry(dictionary, "DataSource")
      if data == nil then return nil, data_error end
      local kind = vm.composite_kind(data)
      if kind ~= "string" and kind ~= "file" then return nil, "typecheck" end
      if not data.readable then return nil, "invalidaccess" end
      local size, size_error = ps_entry_numbers(dictionary, "Size")
      if not size then return nil, size_error end
      if #size ~= inputs then return nil, "rangecheck" end
      local bits, bits_error = ps_entry(dictionary, "BitsPerSample")
      if bits == nil then return nil, bits_error end
      local bit_count = ps_integer(bits)
      if not bit_count then return nil, "typecheck" end
      if not ps_sample_bits(bit_count) and bit_count ~= 24 and bit_count ~= 32 then
        return nil, "rangecheck"
      end
      local samples = components * bit_count * 1.0
      for i = 1, #size do
        local value = ps_integer(size[i])
        if not value or value < 1 then return nil, "rangecheck" end
        samples = samples * value
      end
      if kind == "string" and samples > data.length * 8 then return nil, "rangecheck" end
    elseif ftype == 2 then
      if inputs ~= 1 then return nil, "rangecheck" end
      for _, key in ipairs({"C0", "C1"}) do
        local value = ps_dict_get(dictionary, key)
        if value == nil then
          if components ~= 1 then return nil, "rangecheck" end
        else
          local values, why = ps_number_sequence(value)
          if not values then return nil, why end
          if #values ~= components then return nil, "rangecheck" end
        end
      end
      local exponent, exponent_error = ps_entry(dictionary, "N")
      if exponent == nil then return nil, exponent_error end
      exponent = scalar(exponent)
      if type(exponent) ~= "number" then return nil, "typecheck" end
      if not finite(exponent) or (domain[1] < 0 and exponent % 1 ~= 0) or
         (exponent < 0 and domain[1] <= 0 and domain[2] >= 0) then return nil, "rangecheck" end
    else
      if inputs ~= 1 then return nil, "rangecheck" end
      local functions, functions_error = ps_entry(dictionary, "Functions")
      if functions == nil then return nil, functions_error end
      local values = array_values(functions)
      if not values then return nil, "typecheck" end
      if #values == 0 then return nil, "rangecheck" end
      for i = 1, #values do
        local ok, why = ps_check_function(values[i], 1, components, depth + 1)
        if not ok then return nil, why end
      end
      local bounds, bounds_error = ps_entry_numbers(dictionary, "Bounds")
      if not bounds then return nil, bounds_error end
      if #bounds ~= #values - 1 then return nil, "rangecheck" end
      local previous = domain[1]
      for i = 1, #bounds do
        if bounds[i] <= previous or bounds[i] >= domain[2] then return nil, "rangecheck" end
        previous = bounds[i]
      end
      local encode, encode_error = ps_entry_numbers(dictionary, "Encode")
      if not encode then return nil, encode_error end
      if #encode ~= 2 * #values then return nil, "rangecheck" end
    end
    return true
  end

  local function ps_shading_function(value, inputs, components)
    if is_dictionary(value) then return ps_check_function(value, inputs, components, 0) end
    local functions = array_values(value)
    if not functions then return nil, "typecheck" end
    if #functions ~= components then return nil, "rangecheck" end
    for i = 1, #functions do
      local ok, err = ps_check_function(functions[i], inputs, 1, 0)
      if not ok then return nil, err end
    end
    return true
  end

  local function ps_check_extend(dictionary)
    local extend = ps_dict_get(dictionary, "Extend")
    if extend == nil then return {false, false} end
    local kind = vm.composite_kind(extend)
    if kind ~= "array" and kind ~= "packedarray" then return nil, "typecheck" end
    if not extend.readable then return nil, "invalidaccess" end
    if extend.length ~= 2 then return nil, "rangecheck" end
    local values = {}
    for i = 1, 2 do
      local value = scalar(extend.data[extend.offset + i])
      if value ~= true and value ~= false then return nil, "typecheck" end
      values[i] = value
    end
    return values
  end

  local function validate_shading(dictionary)
    if vm.composite_kind(dictionary) ~= "dict" then return nil, "typecheck" end
    if not dictionary.readable then return nil, "invalidaccess" end
    local shading_type = ps_integer(ps_dict_get(dictionary, "ShadingType"))
    if not shading_type then return nil, "typecheck" end
    if shading_type < 1 or shading_type > 7 then return nil, "rangecheck" end
    local colorspace, colorspace_error = ps_entry(dictionary, "ColorSpace")
    if colorspace == nil then return nil, colorspace_error end
    local space, err = parse_space(colorspace)
    if not space then return nil, err end
    if space.family == "Pattern" then return nil, "rangecheck" end
    local components = space.components
    local box
    local bbox = ps_dict_get(dictionary, "BBox")
    if bbox ~= nil then
      local values = ps_number_sequence(bbox)
      if not values then return nil, "typecheck" end
      if #values ~= 4 then return nil, "rangecheck" end
      if values[1] > values[3] or values[2] > values[4] then return nil, "rangecheck" end
      box = values
    end
    local antialias = scalar(ps_dict_get(dictionary, "AntiAlias"))
    if antialias ~= nil and antialias ~= true and antialias ~= false then
      return nil, "typecheck"
    end
    local shading = {
      type = shading_type, colorspace = colorspace,
      color_components = components, bbox = box, anti_alias = antialias
    }
    local background = ps_dict_get(dictionary, "Background")
    if background ~= nil then
      local values, why = ps_number_sequence(background)
      if not values then return nil, why end
      if #values ~= components then return nil, "rangecheck" end
      shading.background = values
    end
    local func = ps_dict_get(dictionary, "Function")
    if shading_type <= 3 and func == nil then return nil, "undefined" end
    if func ~= nil then
      if space.family == "Indexed" then return nil, "rangecheck" end
      local ok, err = ps_shading_function(func, shading_type == 1 and 2 or 1, components)
      if not ok then return nil, err end
      shading["function"] = func
    end
    if shading_type == 1 then
      local domain = ps_dict_get(dictionary, "Domain")
      if domain ~= nil then
        local values = ps_number_sequence(domain)
        if not values then return nil, "typecheck" end
        if #values ~= 4 then return nil, "rangecheck" end
        if values[1] > values[2] or values[3] > values[4] then return nil, "rangecheck" end
        shading.domain = values
      end
      local matrix = ps_dict_get(dictionary, "Matrix")
      if matrix ~= nil then
        local values, matrix_error = ps_matrix_operand(matrix)
        if not values then return nil, matrix_error end
        shading.matrix = values
      end
    elseif shading_type == 2 or shading_type == 3 then
      local coords, coords_error = ps_entry_numbers(dictionary, "Coords")
      if not coords then return nil, coords_error end
      if #coords ~= (shading_type == 2 and 4 or 6) then return nil, "rangecheck" end
      if shading_type == 3 and (coords[3] < 0 or coords[6] < 0) then
        return nil, "rangecheck"
      end
      shading.coords = coords
      local extend, extend_error = ps_check_extend(dictionary)
      if not extend then return nil, extend_error end
      shading.extend = extend
      local domain = ps_dict_get(dictionary, "Domain")
      if domain ~= nil then
        local values, domain_error = ps_number_sequence(domain)
        if not values then return nil, domain_error end
        if #values ~= 2 or values[1] > values[2] then return nil, "rangecheck" end
        shading.domain = values
      end
    else
      local source, source_error = ps_entry(dictionary, "DataSource")
      if source == nil then return nil, source_error end
      local kind = vm.composite_kind(source)
      local channels = func ~= nil and 1 or components
      if kind == "array" or kind == "packedarray" then
        local values, why = ps_number_sequence(source)
        if not values then return nil, why end
        shading.data_source = values
      elseif kind == "file" or kind == "string" then
        if not source.readable then return nil, "invalidaccess" end
        local coordinate_bits, bit_error = ps_entry(dictionary, "BitsPerCoordinate")
        if coordinate_bits == nil then return nil, bit_error end
        local coordinate_count = ps_integer(coordinate_bits)
        if not coordinate_count then return nil, "typecheck" end
        if not ps_sample_bits(coordinate_count) and coordinate_count ~= 24 and coordinate_count ~= 32 then
          return nil, "rangecheck"
        end
        local component_bits, component_error = ps_entry(dictionary, "BitsPerComponent")
        if component_bits == nil then return nil, component_error end
        local component_count = ps_integer(component_bits)
        if not component_count then return nil, "typecheck" end
        if not ps_sample_bits(component_count) then return nil, "rangecheck" end
        local decode, decode_error = ps_entry_numbers(dictionary, "Decode")
        if not decode then return nil, decode_error end
        if #decode ~= 4 + 2 * channels then return nil, "rangecheck" end
        if shading_type ~= 5 then
          local value, flag_error = ps_entry(dictionary, "BitsPerFlag")
          if value == nil then return nil, flag_error end
          local flags = ps_integer(value)
          if not flags then return nil, "typecheck" end
          if flags ~= 2 and flags ~= 4 and flags ~= 8 then return nil, "rangecheck" end
          shading.bits_per_flag = flags
        end
        shading.data_source = source
        shading.bits_per_coordinate = coordinate_count
        shading.bits_per_component = component_count
        shading.decode = decode
      else
        return nil, "typecheck"
      end
      if shading_type == 5 then
        local vertices, vertices_error = ps_entry(dictionary, "VerticesPerRow")
        if vertices == nil then return nil, vertices_error end
        local rows = ps_integer(vertices)
        if not rows then return nil, "typecheck" end
        if rows < 2 then return nil, "rangecheck" end
        shading.vertices_per_row = rows
      end
    end
    return shading
  end

  local function color_conversion_metadata(state)
    local device = state.page_device or state.pattern_page_device
    return device and name_text(device.ProcessColorModel) == "DeviceCMYK" and
       (state.black_generation ~= identity_procedure or state.undercolor_removal ~= identity_procedure) or nil
  end

  function graphics.shfill()
    local s, n = vm.stack, #vm.stack
    if n < 1 then return nil, "stackunderflow" end
    local shading, err = validate_shading(s[n])
    if not shading then return nil, err end
    local state = graphics.current
    if not ps_inverse(state.ctm) then return nil, "undefinedresult" end
    local snapshot = clone(state)
    snapshot.device = nil
    snapshot.pattern, snapshot.pattern_underlying = nil, nil
    state.device.record({operation = "shfill", state = snapshot, shading = shading,
                         custom_process_conversion = color_conversion_metadata(snapshot)})
    s[n] = nil
    return true
  end

  local pattern_states, active_patterns = {}, {}
  function graphics.make_pattern(template, transform)
    if not is_dictionary(template) then return nil, "typecheck" end
    if not template.readable then return nil, "invalidaccess" end
    local matrix, err = ps_matrix_operand(transform)
    if not matrix then return nil, err end
    matrix = ps_concatenate(matrix, graphics.current.ctm)
    if not matrix then return nil, "rangecheck" end
    local kind, why = ps_entry(template, "PatternType")
    if kind == nil then return nil, why end
    kind = scalar(kind)
    if math.type(kind) ~= "integer" then return nil, "typecheck" end
    local pattern = {matrix = matrix}
    if kind == 1 then
      local paint, tiling, proc, box, xstep, ystep
      paint, err = ps_entry(template, "PaintType")
      if paint == nil then return nil, err end
      tiling, err = ps_entry(template, "TilingType")
      if tiling == nil then return nil, err end
      proc, err = ps_entry(template, "PaintProc")
      if proc == nil then return nil, err end
      box, err = ps_entry_numbers(template, "BBox")
      if box == nil then return nil, err end
      xstep, err = ps_entry(template, "XStep")
      if xstep == nil then return nil, err end
      ystep, err = ps_entry(template, "YStep")
      if ystep == nil then return nil, err end
      paint, tiling, xstep, ystep = scalar(paint), scalar(tiling), scalar(xstep), scalar(ystep)
      if math.type(paint) ~= "integer" or math.type(tiling) ~= "integer" or
         not is_procedure(proc) or not finite(xstep) or not finite(ystep) then
        return nil, "typecheck"
      end
      if paint < 1 or paint > 2 or tiling < 1 or tiling > 3 or xstep == 0 or ystep == 0 or
         #box ~= 4 or box[1] > box[3] or box[2] > box[4] then return nil, "rangecheck" end
      if not proc.readable then return nil, "invalidaccess" end
      pattern.uncolored, pattern.tiling = paint == 2, tiling
      pattern.paint, pattern.bbox, pattern.step = proc, box, {xstep, ystep}
    elseif kind == 2 then
      local shading, shading_error = ps_entry(template, "Shading")
      if shading == nil then return nil, shading_error end
      pattern.shading, err = validate_shading(shading)
      if not pattern.shading then return nil, err end
    else
      return nil, "rangecheck"
    end
    local instance = vm.dictionary_new(#template.data)
    instance.global = false
    for i = 1, #template.data do
      local item = template.data[i]
      local ok
      ok, err = vm.dictionary_put(instance, item.key, item.value)
      if not ok then return nil, err end
    end
    if pattern.paint then
      local state = clone(graphics.current)
      state.device, state.page_device = nil, nil
      state.pattern, state.pattern_underlying = nil, nil
      graphics.clear_path(state)
      state.ctm = matrix
      local box = pattern.bbox
      local path, build_error = ps_rect_path({{box[1], box[2], box[3] - box[1], box[4] - box[2]}}, matrix)
      if not path then return nil, build_error end
      state.clip = {{rule = "nonzero", path = path}}
      pattern_states[instance] = state
      pattern.instance = instance
    end
    instance.writable = false
    patterns[instance.data] = pattern
    return instance
  end

  record_mark = function(target, mark)
    local state = mark.state
    local pattern = state.pattern
    local color_device = state.page_device or state.pattern_page_device
    local process_model = color_device and name_text(color_device.ProcessColorModel)
    if target ~= null_device and state.colorspace ~= "Pattern" and
       (not device_space(state.colorspace) or
        (process_model == "DeviceCMYK" and state.colorspace ~= "DeviceCMYK")) then
      local resolved, err = resolve_paint_color(state, process_model)
      if not resolved then return nil, err end
      mark.raster_color = resolved
    end
    if pattern and pattern.shading then
      mark.custom_process_conversion = color_conversion_metadata(state)
    end
    -- A graphics snapshot copies plain tables. The instance is the shared VM
    -- dictionary; use it to identify recursive use of the same pattern.
    if pattern and pattern.paint and target ~= null_device then
      local instance = pattern.instance
      if active_patterns[instance] then return nil, "limitcheck" end
      if vm.limit < 1 then return nil, "stackoverflow" end
      local cell = clone(pattern_states[instance])
      local marks = {}
      cell.pattern_page_device = color_device
      cell.device = {default_matrix = cell.ctm,
        record = function(item) marks[#marks + 1] = item end}
      if pattern.uncolored then
        cell.color_space = mark.state.pattern_underlying
        cell.colorspace, cell.color = cell.color_space.family, mark.state.color
      else
        cell.colorspace, cell.color_space, cell.color = "DeviceGray", device_space("DeviceGray"), {0}
      end
      local state, stack, saved = graphics.current, vm.stack, graphics.saved
      active_patterns[instance] = true
      graphics.current, vm.stack, graphics.saved = cell, {instance}, {}
      local ok, err = vm.call(pattern.paint)
      graphics.current, vm.stack, graphics.saved = state, stack, saved
      active_patterns[instance] = nil
      if not ok then return nil, err end
      mark.pattern_cell = marks
    end
    target.record(mark)
    return true
  end

  function graphics.set_halftone(dictionary)
    if not is_dictionary(dictionary) then return nil, "typecheck" end
    if not dictionary.readable then return nil, "invalidaccess" end
    local kind, err = ps_entry(dictionary, "HalftoneType")
    if kind == nil then return nil, err end
    kind = scalar(kind)
    if math.type(kind) ~= "integer" then return nil, "typecheck" end
    if kind ~= 1 and kind ~= 3 then return nil, "rangecheck" end
    if kind == 1 then
      local frequency, angle, spot
      frequency, err = ps_entry(dictionary, "Frequency")
      if frequency == nil then return nil, err end
      angle, err = ps_entry(dictionary, "Angle")
      if angle == nil then return nil, err end
      spot, err = ps_entry(dictionary, "SpotFunction")
      if spot == nil then return nil, err end
      frequency, angle = scalar(frequency), scalar(angle)
      if not finite(frequency) or not finite(angle) or not is_procedure(spot) then
        return nil, "typecheck"
      end
      if frequency <= 0 then return nil, "rangecheck" end
      if not spot.readable then return nil, "invalidaccess" end
    else
      local width, height, thresholds
      width, err = ps_entry(dictionary, "Width")
      if width == nil then return nil, err end
      height, err = ps_entry(dictionary, "Height")
      if height == nil then return nil, err end
      thresholds, err = ps_entry(dictionary, "Thresholds")
      if thresholds == nil then return nil, err end
      width, height = scalar(width), scalar(height)
      if math.type(width) ~= "integer" or math.type(height) ~= "integer" or
         vm.composite_kind(thresholds) ~= "string" then return nil, "typecheck" end
      if not thresholds.readable then return nil, "invalidaccess" end
      if width <= 0 or height <= 0 or width > thresholds.length // height or
         width * height ~= thresholds.length then return nil, "rangecheck" end
    end
    graphics.current.halftone = dictionary
    return true
  end

  vm.graphics = graphics
end
return install
