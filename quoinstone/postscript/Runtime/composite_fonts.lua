-- PLRM §§5.10 and 5.11: FMapType 9 with base-font descendants.
local function install(vm)
  local resources = vm.font_resources
  local service = {}
  local code_map_tag = {}
  local max_spaces = 256

  local function entry(dict, key)
    local index = vm.dictionary_index(dict, key)
    if index then return dict.data[index].value end
  end
  local function is_array(value)
    local kind = vm.composite_kind(value)
    return kind == "array" or kind == "packedarray"
  end
  local function integer(value)
    value = vm.scalar_value(value)
    if math.type(value) == "integer" then return value end
  end
  local function current_dict()
    return vm.dictionaries[#vm.dictionaries]
  end
  local function builder()
    local dict = current_dict()
    if not dict.writable then return nil, "invalidaccess" end
    if not dict.data.cmap_builder then return nil, "undefined" end
    return dict, dict.data.cmap_builder
  end

  -- Replace builder state rather than mutating it in place. Local dictionary
  -- snapshots then restore the pending block and all earlier completed blocks.
  function service.begin_cmap()
    local dict = current_dict()
    if not dict.writable then return nil, "invalidaccess" end
    if dict.data.cmap_builder or entry(dict, "CodeMap") ~= nil then
      return nil, "rangecheck"
    end
    dict.data.cmap_builder = {font = 0, spaces = 0, chars = 0}
    return true
  end

  function service.use_font()
    local s, n = vm.stack, #vm.stack
    if n < 1 then return nil, "stackunderflow" end
    local font = integer(s[n])
    if not font then return nil, "typecheck" end
    if font < 0 or font >= vm.max_composite_length then return nil, "rangecheck" end
    local dict, state = builder()
    if not dict then return nil, state end
    if state.pending then return nil, "rangecheck" end
    dict.data.cmap_builder = {font = font, spaces = state.spaces, chars = state.chars,
                             blocks = state.blocks}
    s[n] = nil
    return true
  end

  function service.begin_block(kind)
    local s, n = vm.stack, #vm.stack
    if n < 1 then return nil, "stackunderflow" end
    local count = integer(s[n])
    if not count then return nil, "typecheck" end
    if count < 0 then return nil, "rangecheck" end
    local dict, state = builder()
    if not dict then return nil, state end
    if state.pending then return nil, "rangecheck" end
    local old_count = kind == "codespace" and state.spaces or state.chars
    local limit = kind == "codespace" and max_spaces or vm.max_composite_length
    if count > limit - old_count then return nil, "limitcheck" end
    dict.data.cmap_builder = {font = state.font, spaces = state.spaces, chars = state.chars,
                             blocks = state.blocks, pending = {kind = kind, count = count}}
    s[n] = nil
    return true
  end

  local function code_bytes(value, limit)
    if vm.composite_kind(value) ~= "string" then return nil, "typecheck" end
    if not value.readable then return nil, "invalidaccess" end
    if value.length < 1 or value.length > limit then return nil, "rangecheck" end
    return vm.composite_bytes(value)
  end

  function service.end_block(kind)
    local dict, state = builder()
    if not dict then return nil, state end
    local pending = state.pending
    if not pending or pending.kind ~= kind then return nil, "undefined" end
    local s, n = vm.stack, #vm.stack
    local first = n - 2 * pending.count + 1
    if first < 1 then return nil, "stackunderflow" end
    local pairs = {}
    local is_space = kind == "codespace"
    for i = first, n, 2 do
      local lo, err = code_bytes(s[i], 4)
      if not lo then return nil, err end
      local hi
      if is_space then
        hi, err = code_bytes(s[i + 1], 4)
        if not hi then return nil, err end
        if #lo ~= #hi then return nil, "rangecheck" end
        for j = 1, #lo do
          if string.byte(lo, j) > string.byte(hi, j) then return nil, "rangecheck" end
        end
      else
        local name = vm.name_text(s[i + 1])
        if name then
          hi = vm.name_new(name, false)
        else
          hi, err = code_bytes(s[i + 1], 1)
          if not hi then return nil, err end
          hi = string.byte(hi)
        end
      end
      pairs[#pairs + 1] = {lo, hi}
    end
    local blocks = state.blocks
    if #pairs ~= 0 then
      blocks = {pairs = pairs, is_space = is_space, font = state.font, previous = blocks}
    end
    dict.data.cmap_builder = {
      font = state.font, spaces = state.spaces + (is_space and #pairs or 0),
      chars = state.chars + (is_space and 0 or #pairs),
      blocks = blocks
    }
    for i = n, first, -1 do s[i] = nil end
    return true
  end

  local function matching_prefix(code, range)
    local length = math.min(#code, #range[1])
    for i = 1, length do
      local byte = string.byte(code, i)
      if byte < string.byte(range[1], i) or byte > string.byte(range[2], i) then
        return i - 1
      end
    end
    return length
  end

  local function overlapping(a, b)
    for i = 1, math.min(#a[1], #b[1]) do
      if string.byte(a[1], i) > string.byte(b[2], i) or
         string.byte(b[1], i) > string.byte(a[2], i) then return false end
    end
    return true
  end

  local function compile(state)
    local spaces, chars, fonts = {}, {}, {}
    local block = state.blocks
    while block do
      for i = #block.pairs, 1, -1 do
        local item = block.pairs[i]
        if block.is_space then
          for _, other in ipairs(spaces) do
            if overlapping(item, other) then return nil, "rangecheck" end
          end
          spaces[#spaces + 1] = item
        else
          local kind = type(item[2])
          if fonts[block.font] and fonts[block.font] ~= kind then
            return nil, "rangecheck"
          end
          fonts[block.font] = kind
          -- Newer definitions replace older ones for the same source code.
          if not chars[item[1]] then chars[item[1]] = {block.font, item[2]} end
        end
      end
      block = block.previous
    end
    if #spaces == 0 then return nil, "rangecheck" end
    for code in pairs(chars) do
      local found = false
      for _, range in ipairs(spaces) do
        if #range[1] == #code and matching_prefix(code, range) == #code then
          found = true
          break
        end
      end
      if not found then return nil, "rangecheck" end
    end
    return {spaces = spaces, chars = chars, fonts = fonts}
  end

  function service.end_cmap()
    local dict, state = builder()
    if not dict then return nil, state end
    if state.pending then return nil, "rangecheck" end
    local compiled, err = compile(state)
    if not compiled then return nil, err end
    local object = vm.dictionary_new(0)
    object.global = dict.global
    object.data[code_map_tag], object.writable = compiled, false
    local ok
    ok, err = vm.dictionary_put(dict, "CodeMap", object)
    if not ok then return nil, err end
    dict.data.cmap_builder = nil
    return true
  end

  function service.validate(cmap)
    if vm.composite_kind(cmap) ~= "dict" then return nil, "typecheck" end
    if not cmap.readable then return nil, "invalidaccess" end
    local code_map = entry(cmap, "CodeMap")
    local compiled = vm.composite_kind(code_map) == "dict" and code_map.data[code_map_tag]
    local cmap_type = integer(entry(cmap, "CMapType"))
    if not compiled or (cmap_type ~= 0 and cmap_type ~= 1) or
       not vm.name_text(entry(cmap, "CMapName")) then return nil, "invalidfont" end
    local info = entry(cmap, "CIDSystemInfo")
    if not is_array(info) then return nil, "invalidfont" end
    if not info.readable then return nil, "invalidaccess" end
    for i = 1, info.length do
      if info.data[info.offset + i] ~= vm.null then return nil, "invalidfont" end
    end
    for font in pairs(compiled.fonts) do
      if font >= info.length then return nil, "rangecheck" end
    end
    local mode = entry(cmap, "WMode")
    if mode == nil then mode = 0 else mode = integer(mode) end
    if mode ~= 0 and mode ~= 1 then return nil, "invalidfont" end
    return compiled, mode
  end

  local function array(items)
    local object = vm.composite_new("array", #items)
    for i = 1, #items do object.data[i] = items[i] end
    object.writable = false
    return object
  end

  function service.compose(key, cmap, descendants)
    if not is_array(descendants) then return nil, "typecheck" end
    if not descendants.readable then return nil, "invalidaccess" end
    if vm.composite_kind(cmap) ~= "dict" then
      local err
      cmap, err = resources.find_composite_resource("CMap", cmap)
      if not cmap then return nil, err end
    end
    local compiled, mode = service.validate(cmap)
    if not compiled then return nil, mode end
    if vm.currentglobal and not cmap.global then return nil, "invalidaccess" end
    if descendants.length == 0 then return nil, "rangecheck" end
    for font in pairs(compiled.fonts) do
      if font >= descendants.length then return nil, "rangecheck" end
    end

    local fonts, encoding = {}, {}
    for i = 1, descendants.length do
      local font = descendants.data[descendants.offset + i]
      if vm.composite_kind(font) ~= "dict" then
        local err
        font, err = resources.find_composite_resource("Font", font)
        if not font then return nil, err end
      end
      if not font.readable or (vm.currentglobal and not font.global) then
        return nil, "invalidaccess"
      end
      local font_type = integer(entry(font, "FontType"))
      if not resources.is_font(font) or (font_type ~= 1 and font_type ~= 3) then
        return nil, "invalidfont"
      end
      fonts[i], encoding[i] = font, i - 1
    end
    local font = vm.dictionary_new(9)
    for name, value in pairs({
      CMap = cmap, Encoding = array(encoding), FDepVector = array(fonts), FMapType = 9,
      FontMatrix = array({1, 0, 0, 1, 0, 0}), FontName = key, FontType = 0, WMode = mode
    }) do
      local ok, err = vm.dictionary_put(font, name, value)
      if not ok then return nil, err end
    end
    return resources.define_composite(key, font, compiled)
  end

  local notdef = vm.name_new(".notdef", false)
  function service.decode(font, text, position)
    local compiled = font.data.composite_cmap
    local available = {}
    for i = position, math.min(position + 3, text.length) do
      available[#available + 1] = string.char(text.data[text.offset + i])
    end
    local code = table.concat(available)
    local length, best, matched = 5, -1, false
    -- Complete codespace matches are unique. On invalid input consume the
    -- shortest code among ranges with the longest matching prefix (§5.11.5).
    for _, range in ipairs(compiled.spaces) do
      local prefix, size = matching_prefix(code, range), #range[1]
      if prefix == size then
        length, matched = size, true
        break
      end
      if prefix > best or (prefix == best and size < length) then
        length, best = size, prefix
      end
    end
    local input = string.sub(code, 1, length)
    local mapping = matched and compiled.chars[input]
    local number, selector = 0, notdef
    if mapping then number, selector = mapping[1], mapping[2] end
    local compare, callback = 0, 0
    if type(selector) == "number" then
      compare, callback = number * 256 + selector, selector
    elseif mapping then
      for i = 1, #input do compare = compare * 256 + string.byte(input, i) end
      -- The entire input code is interpreted as a signed PostScript integer.
      if compare > 0x7fffffff then compare = compare - 0x100000000 end
      callback = string.byte(input, #input)
    end
    local vector = entry(font, "FDepVector")
    return position + length, vector.data[vector.offset + number + 1],
           selector, compare, callback
  end

  local cidinit = vm.dictionary_new(7)
  cidinit.global, cidinit.writable = true, false
  assert(resources.put("ProcSet", "CIDInit", cidinit, true))
  resources.enable_composite()
  vm.command_dictionaries = {
    begincmap = cidinit, endcmap = cidinit, begincodespacerange = cidinit,
    endcodespacerange = cidinit, beginbfchar = cidinit, endbfchar = cidinit,
    usefont = cidinit
  }
  vm.composite_fonts = service
end
return install
