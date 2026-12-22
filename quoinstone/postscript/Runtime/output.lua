-- Host-only projection of recording-device pages. See OUTPUT.md for QPS1.
local path_ops = {moveto = 0, lineto = 1, curveto = 2, closepath = 3}
local path_coordinates = {2, 2, 6, 0}
local paint_ops = {fill = 0, eofill = 1, stroke = 2, shfill = 3}
local clip_rules = {nonzero = 0, evenodd = 1}
local max_bytes, max_entries = 1048576, 65535

local function finite(value)
  return type(value) == "number" and value - value == 0
end

local function encode_page(vm, page, page_device)
  local chunks, total, entries = {}, 0, 0
  local active = {}
  local function append(bytes)
    total = total + #bytes
    if total > max_bytes then error("recorded page byte limit", 0) end
    chunks[#chunks + 1] = bytes
  end
  local function byte(value)
    append(string.char(value))
  end
  local function count(value)
    entries = entries + value
    if entries > max_entries then error("recorded page entry limit", 0) end
    append(string.pack("<I4", value))
  end
  local function bytes(value)
    append(string.pack("<I4", #value))
    append(value)
  end
  local function number(value)
    if not finite(value) then error("invalid recorded page number", 0) end
    append(string.pack("<d", value))
  end
  local function numbers(values)
    count(#values)
    for i = 1, #values do number(values[i]) end
  end
  local function opaque(kind)
    byte(8)
    bytes(kind)
  end

  local value
  local function fields(object, depth)
    local keys = {}
    for key in pairs(object) do keys[#keys + 1] = key end
    count(#keys)
    table.sort(keys)
    for i = 1, #keys do
      local key = keys[i]
      bytes(key)
      value(object[key], depth)
    end
  end
  local function dictionary_fields(dictionary, depth)
    local names = {}
    for i = 1, #dictionary.data do
      local entry = dictionary.data[i]
      local name = vm.name_text(entry.key)
      if name then names[name] = entry.value end
    end
    active[dictionary] = true
    fields(names, depth)
    active[dictionary] = nil
  end
  value = function(item, depth)
    item = vm.scalar_value(item)
    local lua_type = type(item)
    if item == nil or item == vm.null then
      byte(0)
    elseif lua_type == "boolean" then
      byte(item and 2 or 1)
    elseif lua_type == "number" then
      if math.type(item) == "integer" then
        append("\3" .. string.pack("<i8", item))
      elseif finite(item) then
        append("\4" .. string.pack("<d", item))
      else
        opaque("nonfinite")
      end
    elseif lua_type == "string" or vm.name_is(item) then
      byte(5)
      bytes(vm.name_text(item))
    elseif lua_type ~= "table" then
      opaque(lua_type)
    elseif depth >= 24 then
      opaque("depth")
    elseif active[item] then
      opaque("cycle")
    else
      local kind = vm.composite_kind(item)
      if kind and not item.readable then
        opaque("inaccessible-" .. kind)
      elseif kind == "string" then
        byte(5)
        bytes(vm.composite_bytes(item))
      elseif (kind == "array" or kind == "packedarray") and item.executable then
        opaque(item.length == 0 and "empty-procedure" or "procedure")
      elseif kind == "array" or kind == "packedarray" then
        byte(6)
        count(item.length)
        active[item] = true
        for i = 1, item.length do value(item.data[item.offset + i], depth + 1) end
        active[item] = nil
      elseif kind == "dict" then
        byte(7)
        dictionary_fields(item, depth + 1)
      elseif kind or item.tag or item == vm.mark then
        opaque(kind or "object")
      elseif next(item) ~= nil and #item == 0 then
        byte(7)
        active[item] = true
        fields(item, depth + 1)
        active[item] = nil
      else
        byte(6)
        count(#item)
        active[item] = true
        for i = 1, #item do value(item[i], depth + 1) end
        active[item] = nil
      end
    end
  end

  local function positive_pair(item)
    local kind = vm.composite_kind(item)
    if (kind ~= "array" and kind ~= "packedarray") or not item.readable or
       item.length ~= 2 then return nil end
    local first = vm.scalar_value(item.data[item.offset + 1])
    local second = vm.scalar_value(item.data[item.offset + 2])
    if not finite(first) or first <= 0 or not finite(second) or second <= 0 then return nil end
    return first, second
  end
  local function path(segments)
    count(#segments)
    for i = 1, #segments do
      local segment = segments[i]
      local operation = path_ops[segment.op]
      byte(operation)
      for j = 1, path_coordinates[operation + 1] do number(segment.points[j]) end
    end
  end
  local function pattern_details(pattern)
    if not pattern then return nil end
    return {type = pattern.shading and 2 or 1, matrix = pattern.matrix,
            shading = pattern.shading, uncolored = pattern.uncolored,
            tiling = pattern.tiling, bbox = pattern.bbox, step = pattern.step}
  end
  local function marks(items, depth)
    if depth > 16 then error("recorded pattern cell depth limit", 0) end
    count(#items)
    for i = 1, #items do
      local mark = items[i]
      local state = mark.state
      byte(paint_ops[mark.operation])
      for j = 1, 6 do number(state.ctm[j]) end
      local width, height = positive_pair(state.page_device and state.page_device.PageSize)
      byte(width and 1 or 0)
      if width then number(width); number(height) end
      count(#state.clip)
      for j = 1, #state.clip do
        byte(clip_rules[state.clip[j].rule])
        path(state.clip[j].path)
      end
      path(state.path)
      bytes(state.colorspace)
      numbers(state.color)
      number(state.linewidth)
      byte(state.linecap)
      byte(state.linejoin)
      number(state.miterlimit)
      number(state.dash_offset or 0)
      numbers(state.dash_values or {})
      local color_device = state.page_device or state.pattern_page_device
      fields({color_space = state.color_space, pattern = pattern_details(state.pattern),
               pattern_underlying = state.pattern_underlying, shading = mark.shading,
               raster_color = mark.raster_color,
               use_cie_color = color_device and vm.scalar_value(color_device.UseCIEColor) == true or nil,
               custom_process_conversion = mark.custom_process_conversion,
              halftone = state.halftone, smoothness = state.smoothness,
              black_generation = state.black_generation,
              undercolor_removal = state.undercolor_removal}, 0)
      byte(mark.pattern_cell and 1 or 0)
      if mark.pattern_cell then marks(mark.pattern_cell, depth + 1) end
    end
  end
  local device = page_device or {}
  local width, height = positive_pair(device.PageSize)
  local x_dpi, y_dpi = positive_pair(device.HWResolution)
  append("QPS1")
  number(width or 612)
  number(height or 792)
  number(x_dpi or 72)
  number(y_dpi or 72)
  marks(page, 0)
  local metadata = vm.output_metadata
  if metadata == nil then
    count(0)
  elseif vm.composite_kind(metadata) == "dict" and metadata.readable then
    dictionary_fields(metadata, 0)
  else
    error("invalid recorded page metadata dictionary", 0)
  end
  return table.concat(chunks)
end

return encode_page
