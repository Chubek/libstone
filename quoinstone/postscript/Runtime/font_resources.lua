-- Per-VM resource mappings and Type 3 font dictionaries.
local function new(vm)
  local local_entries, global_entries, checkpoints = {}, {}, {}
  local service = {}

  local function scope(global)
    if global then return global_entries end
    return local_entries
  end

  -- Category and key are already-normalized names. Entries wrap the value so
  -- that false is distinct from an absent definition.
  function service.put(category, key, value, global)
    if type(category) ~= "string" or type(key) ~= "string" or value == nil or
       type(global) ~= "boolean" then return nil, "typecheck" end
    local entries = scope(global)
    if not entries[category] then entries[category] = {} end
    entries[category][key] = {value = value}
    return true
  end

  function service.get(category, key, global)
    if type(category) ~= "string" or type(key) ~= "string" or
       type(global) ~= "boolean" then return nil, "typecheck" end
    local category_entries = scope(global)[category]
    local entry = category_entries and category_entries[key]
    if not entry then return nil end
    return entry.value, nil, true
  end

  function service.remove(category, key, global)
    if type(category) ~= "string" or type(key) ~= "string" or
       type(global) ~= "boolean" then return nil, "typecheck" end
    local category_entries = scope(global)[category]
    if category_entries then category_entries[key] = nil end
    return true
  end

  -- Snapshots cover only mappings, not mutations of resource objects. The VM's
  -- save/restore implementation must restore those objects independently.
  function service.checkpoint()
    local snapshot = {}
    for category, entries in pairs(local_entries) do
      local copy = {}
      for key, entry in pairs(entries) do copy[key] = entry end
      snapshot[category] = copy
    end
    local token = {}
    checkpoints[#checkpoints + 1] = {token = token, snapshot = snapshot}
    return token
  end

  function service.rollback(token)
    local index
    for i = #checkpoints, 1, -1 do
      if checkpoints[i].token == token then index = i; break end
    end
    if not index then return nil, "invalidrestore" end
    local_entries = checkpoints[index].snapshot
    for i = #checkpoints, index, -1 do checkpoints[i] = nil end
    return true
  end

  -- PLRM 3rd ed. makefont: concatenate the existing FontMatrix with the
  -- supplied transformation. Inputs are readable VM array views; output is
  -- fresh host-side numeric data, not a PostScript font or array object.
  function service.font_matrix(font_matrix, transform)
    local a, b = font_matrix, transform
    local ak, bk = vm.composite_kind(a), vm.composite_kind(b)
    if (ak ~= "array" and ak ~= "packedarray") or
       (bk ~= "array" and bk ~= "packedarray") then return nil, "typecheck" end
    if not a.readable or not b.readable then return nil, "invalidaccess" end
    if a.length ~= 6 or b.length ~= 6 then return nil, "rangecheck" end
    local x, y = {}, {}
    for i = 1, 6 do
      local av = vm.scalar_value(a.data[a.offset + i])
      local bv = vm.scalar_value(b.data[b.offset + i])
      if type(av) ~= "number" or type(bv) ~= "number" then return nil, "typecheck" end
      x[i], y[i] = av * 1.0, bv * 1.0
    end
    local out = {
      x[1]*y[1]+x[2]*y[3], x[1]*y[2]+x[2]*y[4],
      x[3]*y[1]+x[4]*y[3], x[3]*y[2]+x[4]*y[4],
      x[5]*y[1]+x[6]*y[3]+y[5], x[5]*y[2]+x[6]*y[4]+y[6]
    }
    for i = 1, 6 do
      if out[i] - out[i] ~= 0 then return nil, "undefinedresult" end
    end
    return out
  end

  local fonts, font_id_tag = {}, {}
  local function entry(dict, key)
    local index = vm.dictionary_index(dict, key)
    if index then return dict.data[index].value end
  end
  local function array(items, global)
    local value = vm.composite_new("array", #items)
    value.global = global
    for i = 1, #items do value.data[i] = items[i] end
    return value
  end
  local function numeric_array(value, length)
    local kind = vm.composite_kind(value)
    if (kind ~= "array" and kind ~= "packedarray") or
       not value.readable or value.length ~= length then return nil end
    local values = {}
    for i = 1, length do
      local number = vm.scalar_value(value.data[value.offset + i])
      if type(number) ~= "number" or number - number ~= 0 then return nil end
      values[i] = number * 1.0
    end
    return values
  end
  function service.is_font(font)
    return vm.composite_kind(font) == "dict" and fonts[font.data] == true
  end
  function service.is_font_id(value)
    return type(value) == "table" and value.tag == font_id_tag
  end
  function service.define(key, font)
    if vm.composite_kind(font) ~= "dict" then return nil, "typecheck" end
    if not font.readable or (vm.currentglobal and not font.global) then
      return nil, "invalidaccess"
    end
    if not service.is_font(font) then
      if not font.writable then return nil, "invalidaccess" end
      if vm.scalar_value(entry(font, "FontType")) ~= 3 or
         entry(font, "CIDFontType") ~= nil or entry(font, "FID") ~= nil or
         not numeric_array(entry(font, "FontMatrix"), 6) or
         not numeric_array(entry(font, "FontBBox"), 4) then return nil, "invalidfont" end
      local encoding = entry(font, "Encoding")
      local kind = vm.composite_kind(encoding)
      if (kind ~= "array" and kind ~= "packedarray") or not encoding.readable then
        return nil, "invalidfont"
      end
      local build = entry(font, "BuildGlyph")
      if build == nil then build = entry(font, "BuildChar") end
      if not vm.is_procedure(build) then return nil, "invalidfont" end
      local ok, err = vm.dictionary_put(font, "FID", {tag = font_id_tag})
      if not ok then return nil, err end
      fonts[font.data], font.writable = true, false
    end
    if vm.currentglobal then service.remove("Font", key, false) end
    return service.put("Font", key, font, vm.currentglobal)
  end
  function service.transform(font, transform)
    if vm.composite_kind(font) ~= "dict" then return nil, "typecheck" end
    if not service.is_font(font) then return nil, "invalidfont" end
    local values, err = service.font_matrix(entry(font, "FontMatrix"), transform)
    if not values then return nil, err end
    local derived = vm.dictionary_new(#font.data)
    derived.global = font.global
    for i = 1, #font.data do
      local item = font.data[i]
      local ok, why = vm.dictionary_put(derived, item.key, item.value)
      if not ok then return nil, why end
    end
    local ok
    ok, err = vm.dictionary_put(derived, "FontMatrix", array(values, font.global))
    if not ok then return nil, err end
    ok, err = vm.dictionary_put(derived, "OrigFont", font)
    if not ok then return nil, err end
    ok, err = vm.dictionary_put(derived, "ScaleMatrix", array(numeric_array(transform, 6), font.global))
    if not ok then return nil, err end
    fonts[derived.data], derived.writable = true, false
    return derived
  end
  function service.scale(font, factor)
    factor = vm.scalar_value(factor)
    if type(factor) ~= "number" then return nil, "typecheck" end
    if factor - factor ~= 0 then return nil, "rangecheck" end
    return service.transform(font, array({factor, 0, 0, factor, 0, 0}, false))
  end

  local metrics
  function service.set_metrics(count)
    local s, n = vm.stack, #vm.stack
    if n < count then return nil, "stackunderflow" end
    if not metrics or metrics.width then return nil, "undefined" end
    local values = {}
    for i = 1, count do
      local value = vm.scalar_value(s[n - count + i])
      if type(value) ~= "number" then return nil, "typecheck" end
      if value - value ~= 0 then return nil, "rangecheck" end
      values[i] = value * 1.0
    end
    metrics.width = {values[1], values[2]}
    for i = n, n - count + 1, -1 do s[i] = nil end
    return true
  end

  local function glyph(font, code, measure, capture, origin)
    local graphics = vm.graphics
    local matrix = numeric_array(entry(font, "FontMatrix"), 6)
    if not matrix then return nil, "invalidfont" end
    local build, operand = entry(font, "BuildGlyph"), code
    if build then
      local encoding = entry(font, "Encoding")
      operand = encoding.data[encoding.offset + code + 1]
      if code >= encoding.length or not vm.name_text(operand) then
        operand = vm.name_new(".notdef", false)
      end
    else
      build = entry(font, "BuildChar")
    end
    if vm.limit < 2 then return nil, "stackoverflow" end
    local saved_state, saved_gstack, saved_stack = graphics.current, graphics.saved, vm.stack
    local saved_metrics = metrics
    local state = graphics.snapshot(false)
    local ctm = saved_state.ctm
    state.ctm = {
      matrix[1]*ctm[1]+matrix[2]*ctm[3], matrix[1]*ctm[2]+matrix[2]*ctm[4],
      matrix[3]*ctm[1]+matrix[4]*ctm[3], matrix[3]*ctm[2]+matrix[4]*ctm[4],
      matrix[5]*ctm[1]+matrix[6]*ctm[3]+origin[1],
      matrix[5]*ctm[2]+matrix[6]*ctm[4]+origin[2]
    }
    state.path, state.point, state.subpath = {}, nil, nil
    local marks = {}
    if measure or capture ~= nil then
      state.device = {default_matrix = state.device.default_matrix,
        record = function(mark)
          if capture ~= nil then marks[#marks + 1] = mark end
        end}
    end
    graphics.current, graphics.saved, vm.stack = state, {}, {font, operand}
    metrics = {}
    local ok, err = vm.call(build)
    local width = metrics.width
    metrics = saved_metrics
    graphics.current, graphics.saved, vm.stack = saved_state, saved_gstack, saved_stack
    if not ok then return nil, err end
    if not width then return nil, "invalidfont" end
    if capture ~= nil then
      for i = 1, #marks do
        local mark = marks[i]
        if capture and mark.operation == "stroke" then
          graphics.current = mark.state
          ok, err = graphics.strokepath()
          graphics.current = saved_state
          if not ok then return nil, err end
        end
        if mark.operation == "fill" or mark.operation == "eofill" or mark.operation == "stroke" then
          for j = 1, #mark.state.path do
            saved_state.path[#saved_state.path + 1] = mark.state.path[j]
          end
        end
      end
    end
    return width[1]*matrix[1]+width[2]*matrix[3],
           width[1]*matrix[2]+width[2]*matrix[4]
  end

  function service.text(text, options)
    if vm.composite_kind(text) ~= "string" then return nil, "typecheck" end
    if not text.readable then return nil, "invalidaccess" end
    local graphics = vm.graphics
    local state = graphics.current
    local font = state.font
    if not service.is_font(font) then return nil, "invalidfont" end
    if metrics then return nil, "invalidfont" end
    local measure = options.measure or options.each
    if not measure and not state.point then return nil, "nocurrentpoint" end
    local x, y = 0.0, 0.0
    for i = 1, text.length do
      local code = text.data[text.offset + i]
      local dx, dy = glyph(font, code, measure, options.capture, state.point or {0, 0})
      if dx == nil then return nil, dy end
      if options.displacements then
        dx, dy = options.displacements[2 * i - 1], options.displacements[2 * i]
      else
        dx, dy = dx + (options.ax or 0), dy + (options.ay or 0)
        if code == options.code then dx, dy = dx + options.cx, dy + options.cy end
      end
      if options.each then
        local ok, err = options.each(code, dx, dy)
        if not ok then return nil, err end
        state = graphics.current
      elseif measure then
        x, y = x + dx, y + dy
      else
        local m, p = state.ctm, state.point
        local points = {p[1]+dx*m[1]+dy*m[3], p[2]+dx*m[2]+dy*m[4]}
        if points[1] - points[1] ~= 0 or points[2] - points[2] ~= 0 then return nil, "rangecheck" end
        state.point, state.subpath = points, points
        state.path[#state.path + 1] = {op = "moveto", points = points}
        if options.between and i < text.length then
          local ok, err = options.between(code, text.data[text.offset + i + 1])
          if not ok then return nil, err end
          state = graphics.current
          if not state.point then return nil, "nocurrentpoint" end
        end
      end
    end
    return true, x, y
  end
  function service.callback_text(mode)
    local s, n = vm.stack, #vm.stack
    if n < 2 then return nil, "stackunderflow" end
    local proc, text = s[n - 1], s[n]
    if not vm.is_procedure(proc) or vm.composite_kind(text) ~= "string" then
      return nil, "typecheck"
    end
    if not proc.readable or not text.readable then return nil, "invalidaccess" end
    local font = vm.graphics.current.font
    if not service.is_font(font) then return nil, "invalidfont" end
    if mode == "between" and not vm.graphics.current.point then return nil, "nocurrentpoint" end
    local function invoke(...)
      local count = select("#", ...)
      if #s + count > vm.limit then return nil, "stackoverflow" end
      for i = 1, count do s[#s + 1] = select(i, ...) end
      local ok, err = vm.call(proc)
      vm.graphics.current.font = font
      return ok, err
    end
    s[n - 1], s[n] = nil, nil
    return service.text(text, {[mode] = invoke})
  end
  function service.spaced_text(kind)
    local s, n = vm.stack, #vm.stack
    local count = 3
    if kind == "widthshow" then count = 4 end
    if kind == "awidthshow" then count = 6 end
    if n < count then return nil, "stackunderflow" end
    local args, options = {}, {}
    for i = 1, count - 1 do
      local value = vm.scalar_value(s[n - count + i])
      if type(value) ~= "number" then return nil, "typecheck" end
      if value - value ~= 0 then return nil, "rangecheck" end
      args[i] = value
    end
    if kind == "ashow" then
      options.ax, options.ay = args[1], args[2]
    else
      if math.type(args[3]) ~= "integer" then return nil, "typecheck" end
      if args[3] < 0 or args[3] > 255 then return nil, "rangecheck" end
      options.cx, options.cy, options.code = args[1], args[2], args[3]
      options.ax, options.ay = args[4], args[5]
    end
    local ok, err = service.text(s[n], options)
    if not ok then return nil, err end
    for i = n, n - count + 1, -1 do s[i] = nil end
    return true
  end
  return service
end
return new
