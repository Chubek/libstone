-- Per-VM resource mappings and font dictionaries.
local function new(vm, catalog_field, type1_font)
  local local_entries, global_entries, checkpoints = {}, {}, {}
  local catalog, builtin_fonts = {}, {}
  local service = {}

  if type1_font then
    for name in string.gmatch(type1_font(), "%S+") do builtin_fonts[name] = true end
  end
  if catalog_field then
    local index = 1
    while true do
      local category = catalog_field(index, 1)
      if not category then break end
      if not catalog[category] then catalog[category] = {} end
      catalog[category][catalog_field(index, 2)] = index
      index = index + 1
    end
  end

  local function external(category, key)
    local entries = catalog[category]
    return entries and entries[key]
  end
  local function available(category, key)
    return external(category, key) or (category == "Font" and builtin_fonts[key])
  end

  local function scope(global)
    if global then return global_entries end
    return local_entries
  end

  local function put(category, key, value, global, original, loaded)
    local entries = scope(global)
    if not entries[category] then entries[category] = {} end
    entries[category][key] = {value = value, key = original, status = loaded and 1 or 0}
    return true
  end

  local function mapping(category, key, global)
    local category_entries = scope(global)[category]
    return category_entries and category_entries[key]
  end

  local function get(category, key, global)
    local entry = mapping(category, key, global)
    if not entry then return nil end
    return entry.value, nil, true
  end

  local function remove(category, key, global)
    local category_entries = scope(global)[category]
    if category_entries then category_entries[key] = nil end
    return true
  end

  -- The font-only operators and service tests also use these name-only primitives.
  local function named(category, key, global)
    return type(category) == "string" and type(key) == "string" and type(global) == "boolean"
  end
  function service.put(category, key, value, global)
    if not named(category, key, global) or value == nil then return nil, "typecheck" end
    return put(category, key, value, global, key)
  end
  function service.get(category, key, global)
    if not named(category, key, global) then return nil, "typecheck" end
    return get(category, key, global)
  end
  function service.remove(category, key, global)
    if not named(category, key, global) then return nil, "typecheck" end
    return remove(category, key, global)
  end

  local function visible(category, key, global)
    if not global then
      local local_entry = mapping(category, key, false)
      if local_entry then return local_entry end
    end
    return mapping(category, key, true)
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

  local font_id_tag, type1_program_tag = {}, {}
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
  local function encoding_items(vector, code, names)
    for label in string.gmatch(names, "%S+") do
      vector.data[code + 1] = vm.name_new(label, false)
      code = code + 1
    end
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
    return vm.composite_kind(font) == "dict" and font.data.is_font == true
  end
  function service.is_font_id(value)
    return type(value) == "table" and value.tag == font_id_tag
  end

  local function type1_face(font, encoding)
    local charstrings, private = entry(font, "CharStrings"), entry(font, "Private")
    if vm.composite_kind(charstrings) ~= "dict" or
       vm.composite_kind(private) ~= "dict" then return nil, "invalidfont" end
    local program = charstrings.data[type1_program_tag]
    local paint = vm.scalar_value(entry(font, "PaintType"))
    if not program or program.private ~= private.data or
       paint ~= 0 or math.type(paint) ~= "integer" or
       entry(font, "Metrics") ~= nil or entry(font, "Metrics2") ~= nil or
       entry(font, "CDevProc") ~= nil then return nil, "invalidfont" end
    local mode = entry(font, "WMode")
    if mode ~= nil and vm.scalar_value(mode) ~= 0 then return nil, "invalidfont" end
    -- §5.3 recommends 256 names for standalone fonts. Short vectors can
    -- leave codes unmapped; longer vectors can be used by composite fonts.
    for i = 1, encoding.length do
      if not vm.name_text(encoding.data[encoding.offset + i]) then return nil, "typecheck" end
    end
    return program.face
  end

  function service.define(key, font, original, loaded)
    if vm.composite_kind(font) ~= "dict" then return nil, "typecheck" end
    if not font.readable or (vm.currentglobal and not font.global) then
      return nil, "invalidaccess"
    end
    if not service.is_font(font) then
      if not font.writable then return nil, "invalidaccess" end
      if entry(font, "CIDFontType") ~= nil or
         not numeric_array(entry(font, "FontMatrix"), 6) or
         not numeric_array(entry(font, "FontBBox"), 4) then return nil, "invalidfont" end
      local encoding = entry(font, "Encoding")
      local kind = vm.composite_kind(encoding)
      if (kind ~= "array" and kind ~= "packedarray") or not encoding.readable then
        return nil, "invalidfont"
      end
      local font_type = vm.scalar_value(entry(font, "FontType"))
      local face, err
      if font_type == 1 and math.type(font_type) == "integer" then
        face, err = type1_face(font, encoding)
        if not face then return nil, err end
      elseif font_type == 3 then
        local build = entry(font, "BuildGlyph")
        if build == nil then build = entry(font, "BuildChar") end
        if entry(font, "FID") ~= nil or not vm.is_procedure(build) then return nil, "invalidfont" end
      else
        return nil, "invalidfont"
      end
      -- For a Type 1 copy, ignore any FID left by copy/forall (§5.9.1).
      -- The native face comes solely from the shared font program.
      local ok
      ok, err = vm.dictionary_put(font, "FID", {tag = font_id_tag, face = face})
      if not ok then return nil, err end
      font.data.is_font, font.writable = true, false
    end
    if vm.currentglobal and not loaded then remove("Font", key, false) end
    if original == nil then original = key end
    return put("Font", key, font, vm.currentglobal, original, loaded)
  end

  -- §3.9.1: strings are matched as names; other composite keys are matched
  -- by identity, including equivalent views onto the same array interval.
  local key_views = setmetatable({}, {__mode = "k"})
  local function resource_key(object)
    local key, err = vm.dictionary_key(object)
    if err then return nil, err end
    local kind = vm.composite_kind(key)
    if kind == "array" or kind == "packedarray" then
      local views = key_views[key.data]
      if not views then views = {}; key_views[key.data] = views end
      local interval = kind .. ":" .. key.offset .. ":" .. key.length
      if not views[interval] then views[interval] = {} end
      return views[interval]
    end
    if kind then return key.data end
    return vm.operator_base(key)
  end

  local methods = {
    DefineResource = 2, UndefineResource = 1, FindResource = 1,
    ResourceStatus = 1, ResourceForAll = 3
  }
  local implicit = {FontType = {[3] = true}}

  local function check_instance(dict, value)
    local expected = entry(dict, "InstanceType")
    if expected == nil then return true end
    local actual = vm.type_name(value)
    -- Packed arrays are interchangeable with arrays as encoding vectors.
    if vm.name_text(expected) == actual or
       (vm.name_text(entry(dict, "Category")) == "Encoding" and actual == "packedarraytype") then
      return true
    end
    return nil, "typecheck"
  end

  local function define_category(key, dict)
    if type(key) ~= "string" then return nil, "typecheck" end
    if not vm.currentglobal or not dict.global or not dict.writable then
      return nil, "invalidaccess"
    end
    for method in pairs(methods) do
      local proc = entry(dict, method)
      if not vm.is_procedure(proc) and not vm.operator_is(proc) then
        return nil, "typecheck"
      end
      if not vm.composite_can_execute(proc) then return nil, "invalidaccess" end
    end
    local expected = entry(dict, "InstanceType")
    if expected ~= nil and not vm.name_text(expected) then return nil, "typecheck" end
    return vm.dictionary_put(dict, "Category", vm.name_new(key, false))
  end

  local function define_resource(dict, category, key, original, value, loaded)
    local ok, err = check_instance(dict, value)
    if not ok then return nil, err end
    if vm.currentglobal and
       ((vm.composite_kind(value) and not value.global) or
        (type(key) ~= "string" and vm.composite_kind(original) and not original.global)) then
      return nil, "invalidaccess"
    end
    if category == "Font" then
      ok, err = service.define(key, value, original, loaded)
      if not ok then return nil, err end
      return value
    end
    if category == "CMap" then
      local compiled
      compiled, err = vm.composite_fonts.validate(value)
      if not compiled then return nil, err end
    end
    if implicit[category] then return nil, "invalidaccess" end
    if category == "Category" then
      ok, err = define_category(key, value)
      if not ok then return nil, err end
    end
    local kind = vm.composite_kind(value)
    if kind and kind ~= "gstate" and kind ~= "save" and value.readable and value.writable then
      value, err = vm.composite_restrict(value, "readonly")
      if err then return nil, err end
    end
    if vm.currentglobal and not loaded then remove(category, key, false) end
    if type(key) == "string" then original = key end
    put(category, key, value, vm.currentglobal, original, loaded)
    return value
  end

  -- Read an object description using the normal scanner. Brackets delimit
  -- literal data here; executable code inside a procedure is retained as data.
  local function read_external(source, position, depth)
    local value, after, err, _, kind = vm.read_object(source, position)
    if err then return nil, after, err end
    local name = vm.name_text(value)
    if kind == "delimiter" or kind == "dict_begin" or kind == "dict_end" then
      if name == "]" or name == ">>" then return nil, after, nil, name end
      if depth >= 64 then return nil, after, "limitcheck" end
      local close = name == "[" and "]" or ">>"
      local items = {}
      while true do
        local item, ending
        item, after, err, ending = read_external(source, after, depth + 1)
        if ending == close then break end
        if item == nil then return nil, after, err or "syntaxerror" end
        if #items >= vm.max_composite_length then return nil, after, "limitcheck" end
        items[#items + 1] = item
      end
      if name == "[" then return array(items, true), after end
      if #items % 2 ~= 0 then return nil, after, "syntaxerror" end
      local dict = vm.dictionary_new(#items // 2)
      for i = 1, #items, 2 do
        local key
        key, err = vm.dictionary_key(items[i])
        if err then return nil, after, err end
        local ok
        ok, err = vm.dictionary_put(dict, key, items[i + 1])
        if not ok then return nil, after, err end
      end
      return dict, after
    end
    if kind == "word" and name then
      if name == "true" then return true, after end
      if name == "false" then return false, after end
      if name == "null" then return vm.null, after end
      return nil, after, "syntaxerror"
    end
    return value, after
  end

  local function load_external(dict, category, key, index)
    local source = catalog_field(index, 3)
    local global, dictionaries, packing, format =
      vm.currentglobal, vm.dictionaries, vm.packing, vm.object_format
    -- In particular, //names in procedure literals cannot capture guest
    -- dictionary definitions at the time the resource is first looked up.
    vm.currentglobal, vm.dictionaries, vm.packing, vm.object_format = true, {vm.systemdict}, false, 0
    local value, after, err = read_external(source, 1, 0)
    if not err then
      local extra, _, trailing_error = vm.scan(source, after)
      if value == nil or extra or trailing_error then err = trailing_error or "syntaxerror" end
    end
    if not err then
      value, err = define_resource(dict, category, key, key, value, true)
    end
    vm.currentglobal, vm.dictionaries, vm.packing, vm.object_format =
      global, dictionaries, packing, format
    if err then return nil, err end
    return value
  end

  local function load_type1(key)
    local bbox = type1_font(key, "bbox")
    if not bbox then return nil, "invalidfont" end
    local box = {}
    for value in string.gmatch(bbox, "%S+") do box[#box + 1] = tonumber(value) end
    box = array(box, true)
    box.writable = false
    local matrix = array({0.001, 0, 0, 0.001, 0, 0}, true)
    matrix.writable = false
    local names = type1_font(key, "encoding")
    if not names then return nil, "invalidfont" end
    local encoding = entry(vm.systemdict, "StandardEncoding")
    if names ~= "standard" then
      encoding = vm.composite_new("array", 256)
      encoding.global, encoding.writable = true, false
      encoding_items(encoding, 0, names)
    end
    -- Keep native font programs opaque. The two dictionaries retain their
    -- identity across shallow copies, including the PLRM /FID-excluding copy.
    local charstrings = vm.dictionary_new(0)
    local private = vm.dictionary_new(0)
    charstrings.global, private.global = true, true
    charstrings.readable, charstrings.writable = false, false
    private.readable, private.writable = false, false
    charstrings.data[type1_program_tag] = {face = key, private = private.data}
    local font = vm.dictionary_new(9)
    font.global = true
    for name, value in pairs({
      FontType = 1, PaintType = 0, FontName = vm.name_new(key, false),
      Encoding = encoding, FontMatrix = matrix, FontBBox = box,
      CharStrings = charstrings, Private = private,
      FID = {tag = font_id_tag, face = key}
    }) do
      local ok, err = vm.dictionary_put(font, name, value)
      if not ok then return nil, err end
    end
    font.data.is_font, font.writable = true, false
    put("Font", key, font, true, key, true)
    return font
  end

  local function find(category, key, dict)
    local resource = visible(category, key, vm.currentglobal)
    if resource then return resource.value end
    local index = external(category, key)
    if index then return load_external(dict, category, key, index) end
    if category == "Font" and builtin_fonts[key] then return load_type1(key) end
    return nil, "undefinedresource"
  end

  local function private_operator(name, apply)
    -- These are real operator objects in category dictionaries, without
    -- adding their implementation names to systemdict.
    local operator = {name = "%resource:" .. name, apply = apply}
    vm.commands[operator.name] = operator
    return operator
  end

  local function wildcard(template)
    -- Match bytes, with backtracking only to the most recent unescaped '*'.
    local pattern, i = {}, 1
    while i <= #template do
      local byte = string.byte(template, i)
      if byte == 42 then byte = -1
      elseif byte == 63 then byte = -2
      elseif byte == 92 and i < #template then
        i = i + 1
        byte = string.byte(template, i)
      end
      pattern[#pattern + 1] = byte
      i = i + 1
    end
    return function(key)
      local k, p, star, retry = 1, 1
      while k <= #key do
        local token = pattern[p]
        if token == -1 then
          star, retry, p = p, k, p + 1
        elseif token == -2 or token == string.byte(key, k) then
          k, p = k + 1, p + 1
        elseif star then
          retry = retry + 1
          k, p = retry, star + 1
        else return false end
      end
      while pattern[p] == -1 do p = p + 1 end
      return p > #pattern
    end
  end

  local enumerations = {}
  local start_enumeration = array({private_operator("enumerate", function()
    vm.execution[#vm.execution + 1] = enumerations[#enumerations]
    return true
  end)}, true)
  start_enumeration.executable = true
  local scratch_error = private_operator("scratch", function()
    return nil, "rangecheck"
  end)

  local function enumerate(category, template, proc, scratch)
    if vm.composite_kind(template) ~= "string" or not vm.is_procedure(proc) or
       vm.composite_kind(scratch) ~= "string" then return nil, "typecheck" end
    if not template.readable or not vm.composite_can_execute(proc) or
       not scratch.writable then return nil, "invalidaccess" end
    template = vm.composite_bytes(template)
    local matches = wildcard(template)
    local groups, seen, global = {{}, {}, {}}, {}, vm.currentglobal
    local function collect(entries, status)
      for key, item in pairs(entries) do
        if not seen[key] and ((type(key) == "string" and matches(key)) or
           (type(key) ~= "string" and template == "*")) then
          local group = groups[(status or item.status) + 1]
          group[#group + 1] = key
          seen[key] = true
        end
      end
    end
    if not global then collect(local_entries[category] or {}) end
    collect(global_entries[category] or {})
    collect(catalog[category] or {}, 2)
    if category == "Font" then collect(builtin_fonts, 2) end
    if implicit[category] and template == "*" then
      collect(implicit[category], 0)
    end
    local keys = {}
    for _, group in ipairs(groups) do table.move(group, 1, #group, #keys + 1, keys) end
    return {kind = "loop", proc = proc, object = scratch, index = 1, next = function(frame)
      -- Recheck the mapping: a procedure can remove entries, including via
      -- restore. Do not retain local PostScript key objects in the snapshot.
      while frame.index <= #keys do
        local key = keys[frame.index]
        frame.index = frame.index + 1
        local resource = visible(category, key, global)
        if implicit[category] and implicit[category][key] then return {key} end
        if resource or available(category, key) then
          if type(key) ~= "string" then return {resource.key} end
          if #key > scratch.length then
            frame.proc = scratch_error
            return {}
          end
          -- The execution loop checks capacity before pushing the view.
          if #vm.stack >= vm.limit then return {scratch} end
          for i = 1, #key do scratch.data[scratch.offset + i] = string.byte(key, i) end
          return {vm.composite_view(scratch, 0, #key)}
        end
      end
    end}
  end

  local function run_method(method, from_operator)
    local s, n = vm.stack, #vm.stack
    local count = methods[method]
    if n < count then return nil, "stackunderflow" end
    local dict = vm.dictionaries[#vm.dictionaries]
    local category = vm.name_text(entry(dict, "Category"))
    if not category then return nil, "undefined" end
    local first = n - count + 1
    if method == "ResourceForAll" then
      if #vm.dictionaries <= 2 then return nil, "dictstackunderflow" end
      local frame, err = enumerate(category, s[first], s[first + 1], s[n])
      if not frame then return nil, err end
      for i = n, first, -1 do s[i] = nil end
      vm.dictionaries[#vm.dictionaries] = nil
      enumerations[#enumerations + 1] = frame
      local ok
      ok, err = vm.call(start_enumeration)
      enumerations[#enumerations] = nil
      if not from_operator then vm.dictionaries[#vm.dictionaries + 1] = dict end
      return ok, err, true
    end
    local original = s[first]
    local key, err = resource_key(original)
    if err then return nil, err end
    if method == "DefineResource" then
      local value
      value, err = define_resource(dict, category, key, original, s[n])
      if err then return nil, err end
      s[first], s[n] = value, nil
    elseif method == "UndefineResource" then
      if implicit[category] then return nil, "invalidaccess" end
      remove(category, key, false)
      if vm.currentglobal then remove(category, key, true) end
      s[n] = nil
    else
      local built_in = implicit[category] and implicit[category][key]
      if method == "FindResource" then
        if built_in then s[n] = original
        else
          local value, lookup_error = find(category, key, dict)
          if value == nil then return nil, lookup_error end
          s[n] = value
        end
      else
        local resource = visible(category, key, vm.currentglobal)
        local status = resource and resource.status
        if not status and built_in then status = 0 end
        if not status and available(category, key) then status = 2 end
        if status then
          if n + 2 > vm.limit then return nil, "stackoverflow" end
          s[n], s[n + 1], s[n + 2] = status, built_in and 0 or -1, true
        else
          s[n] = false
        end
      end
    end
    return true
  end

  local native_methods = {}
  for method in pairs(methods) do
    native_methods[method] = private_operator(method, function() return run_method(method) end)
  end
  local function builtin_category(category, instance_type)
    local dict = vm.dictionary_new(7)
    dict.global = true
    assert(vm.dictionary_put(dict, "Category", vm.name_new(category, false)))
    if instance_type then
      assert(vm.dictionary_put(dict, "InstanceType", vm.name_new(instance_type, false)))
    end
    for method, operator in pairs(native_methods) do
      assert(vm.dictionary_put(dict, method, operator))
    end
    dict.writable = false
    put("Category", category, dict, true, category)
    return dict
  end
  builtin_category("Category", "dicttype")
  builtin_category("Generic")
  local font_category = builtin_category("Font", "dicttype")
  builtin_category("FontType", "integertype")
  builtin_category("ProcSet", "dicttype")
  builtin_category("Encoding", "arraytype")
  builtin_category("Form", "dicttype")
  builtin_category("Pattern", "dicttype")
  builtin_category("ColorSpace", "arraytype")
  builtin_category("Halftone", "dicttype")
  builtin_category("ColorRendering", "dicttype")

  function service.find_font(key)
    local value, err = find("Font", key, font_category)
    if not value and err ~= "limitcheck" then return nil, "invalidfont" end
    return value, err
  end

  function service.defined_font(key)
    local resource = visible("Font", key, vm.currentglobal)
    return resource and resource.value
  end

  function service.enable_composite()
    builtin_category("CMap", "dicttype")
    builtin_category("FMapType", "integertype")
    implicit.FontType[0], implicit.FMapType = true, {[9] = true}
  end

  function service.find_composite_resource(category, operand)
    if not vm.name_text(operand) and vm.composite_kind(operand) ~= "string" then
      return nil, "typecheck"
    end
    local key, err = vm.dictionary_key(operand)
    if err then return nil, err end
    if category == "Font" and (visible("CIDFont", key, vm.currentglobal) or
                              external("CIDFont", key)) then return nil, "invalidfont" end
    local dict = get("Category", category, true)
    if not dict then return nil, "undefinedresource" end
    return find(category, key, dict)
  end

  function service.define_composite(original, font, compiled)
    local key, err = resource_key(original)
    if err then return nil, err end
    local ok
    ok, err = vm.dictionary_put(font, "FID", {tag = font_id_tag})
    if not ok then return nil, err end
    font.data.composite_cmap = compiled
    font.data.is_font, font.writable = true, false
    ok, err = service.define(key, font, original)
    if not ok then return nil, err end
    return font
  end

  -- PLRM §3.9.2 and Appendix E.6–E.7: both standard vectors are permanently
  -- visible in systemdict as well as being initial Encoding resources.
  local function encoding(name)
    local missing = vm.name_new(".notdef", false)
    local vector = vm.composite_new("array", 256)
    vector.global, vector.writable = true, false
    for i = 1, 256 do vector.data[i] = missing end
    encoding_items(vector, 32, [[
      space exclam quotedbl numbersign dollar percent ampersand quoteright parenleft
      parenright asterisk plus comma hyphen period slash zero one two three four five
      six seven eight nine colon semicolon less equal greater question at
    ]])
    for i = 65, 90 do
      vector.data[i + 1] = vm.name_new(string.char(i), false)
      vector.data[i + 33] = vm.name_new(string.char(i + 32), false)
    end
    encoding_items(vector, 91, "bracketleft backslash bracketright asciicircum underscore quoteleft")
    encoding_items(vector, 123, "braceleft bar braceright asciitilde")
    if name == "StandardEncoding" then
      encoding_items(vector, 161, [[
        exclamdown cent sterling fraction yen florin section currency quotesingle quotedblleft
        guillemotleft guilsinglleft guilsinglright fi fl .notdef endash dagger daggerdbl
        periodcentered .notdef paragraph bullet quotesinglbase quotedblbase quotedblright
        guillemotright ellipsis perthousand .notdef questiondown .notdef grave acute circumflex
        tilde macron breve dotaccent dieresis .notdef ring cedilla .notdef hungarumlaut ogonek
        caron emdash
      ]])
      encoding_items(vector, 225, [[
        AE .notdef ordfeminine .notdef .notdef .notdef .notdef Lslash Oslash OE ordmasculine
        .notdef .notdef .notdef .notdef .notdef ae .notdef .notdef .notdef dotlessi
        .notdef .notdef lslash oslash oe germandbls
      ]])
    else
      encoding_items(vector, 45, "minus")
      encoding_items(vector, 144, [[
        dotlessi grave acute circumflex tilde macron breve dotaccent dieresis .notdef ring
        cedilla .notdef hungarumlaut ogonek caron space exclamdown cent sterling currency yen
        brokenbar section dieresis copyright ordfeminine guillemotleft logicalnot hyphen
        registered macron degree plusminus twosuperior threesuperior acute mu paragraph
        periodcentered cedilla onesuperior ordmasculine guillemotright onequarter onehalf
        threequarters questiondown Agrave Aacute Acircumflex Atilde Adieresis Aring AE Ccedilla
        Egrave Eacute Ecircumflex Edieresis Igrave Iacute Icircumflex Idieresis Eth Ntilde
        Ograve Oacute Ocircumflex Otilde Odieresis multiply Oslash Ugrave Uacute Ucircumflex
        Udieresis Yacute Thorn germandbls agrave aacute acircumflex atilde adieresis aring ae
        ccedilla egrave eacute ecircumflex edieresis igrave iacute icircumflex idieresis eth
        ntilde ograve oacute ocircumflex otilde odieresis divide oslash ugrave uacute
        ucircumflex udieresis yacute thorn ydieresis
      ]])
    end
    local writable = vm.systemdict.writable
    vm.systemdict.writable = true
    assert(vm.dictionary_put(vm.systemdict, name, vector))
    vm.systemdict.writable = writable
    put("Encoding", name, vector, true, name)
  end
  encoding("StandardEncoding")
  encoding("ISOLatin1Encoding")

  function service.operate(method, category)
    local s, n = vm.stack, #vm.stack
    -- Font-specific wrappers can supply a category without pushing it.
    if category then n = n + 1 end
    local count = methods[method]
    if n <= count then return nil, "stackunderflow" end
    category = category or vm.name_text(s[n])
    if not category then return nil, "typecheck" end
    local dict = get("Category", category, true)
    if not dict then return nil, "undefined" end
    if method == "DefineResource" then
      local instance = s[n - 1]
      local ok, err = check_instance(dict, instance)
      if not ok then return nil, err end
      if vm.currentglobal and vm.composite_kind(instance) and not instance.global then
        return nil, "invalidaccess"
      end
    end
    local d = vm.dictionaries
    if #d >= vm.dict_limit then return nil, "dictstackoverflow" end
    local proc = entry(dict, method)
    local category_operand, level = s[n], #d + 1
    local ok, err
    if proc == native_methods[method] then
      d[level], s[n] = dict, nil
      local consumed
      ok, err, consumed = run_method(method, true)
      if consumed then return ok, err end
      if not ok then s[n] = category_operand end
    else
      local working, dictionaries = {}, {}
      table.move(s, 1, n - 1, 1, working)
      table.move(d, 1, #d, 1, dictionaries)
      d[level], vm.stack = dict, working
      if vm.operator_is(proc) then
        proc = array({proc}, true)
        proc.executable = true
      end
      ok, err = vm.call(proc)
      vm.stack = s
      if ok or method == "ResourceForAll" then
        for i = #s, 1, -1 do s[i] = nil end
        table.move(working, 1, #working, 1, s)
      else
        for i = #d, 1, -1 do d[i] = nil end
        table.move(dictionaries, 1, #dictionaries, 1, d)
      end
    end
    if d[level] == dict then table.remove(d, level) end
    return ok, err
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
    derived.data.is_font, derived.writable = true, false
    derived.data.composite_cmap = font.data.composite_cmap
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
    if count == 10 and metrics.vertical then
      local state = vm.graphics.current
      local m, glyph_ctm = state.ctm, metrics.ctm
      local vx, vy = values[9], values[10]
      local x = m[5] - vx*glyph_ctm[1] - vy*glyph_ctm[3]
      local y = m[6] - vx*glyph_ctm[2] - vy*glyph_ctm[4]
      if x - x ~= 0 or y - y ~= 0 then return nil, "rangecheck" end
      state.ctm = {m[1], m[2], m[3], m[4], x, y}
      metrics.width = {values[7], values[8]}
    else
      metrics.width = {values[1], values[2]}
    end
    for i = n, n - count + 1, -1 do s[i] = nil end
    return true
  end

  local function encoded_glyph(font, code)
    local encoding = entry(font, "Encoding")
    if code < encoding.length then
      local name = encoding.data[encoding.offset + code + 1]
      if vm.name_text(name) then return name end
    end
    return vm.name_new(".notdef", false)
  end

  local path_ops = {m = "moveto", l = "lineto", c = "curveto", z = "closepath"}
  local function type1_glyph(face, name, measure, capture, matrix, ctm)
    local data = type1_font(face, "glyph", name, not measure)
    if not data then return nil, "invalidfont" end
    local width, body = string.match(data, "^([^\n]+)(.*)$")
    width = tonumber(width)
    local path
    if not measure then
      path = {}
      for line in string.gmatch(body, "[^\n]+") do
        local op = path_ops[string.sub(line, 1, 1)]
        if op == "closepath" then
          path[#path + 1] = {op = op}
        else
          local points = {}
          for x, y in string.gmatch(line, " (%-?%d+) (%-?%d+)") do
            x, y = tonumber(x), tonumber(y)
            local px = x*ctm[1]+y*ctm[3]+ctm[5]
            local py = x*ctm[2]+y*ctm[4]+ctm[6]
            if px - px ~= 0 or py - py ~= 0 then return nil, "rangecheck" end
            points[#points + 1], points[#points + 2] = px, py
          end
          path[#path + 1] = {op = op, points = points}
        end
      end
      if capture == nil and #path > 0 then
        local ok, err = vm.graphics.paint_path("fill", path, ctm)
        if not ok then return nil, err end
      end
    end
    return width * matrix[1], width * matrix[2], capture ~= nil and path or nil
  end

  local function build_char_code(font, name)
    local encoding = entry(font, "Encoding")
    if not encoding.readable then return nil, "invalidaccess" end
    local missing
    for code = 0, encoding.length - 1 do
      local candidate = vm.name_text(encoding.data[encoding.offset + code + 1])
      if candidate == name then return code end
      if candidate == ".notdef" and missing == nil then missing = code end
    end
    return missing, "invalidfont"
  end

  -- A numeric selector comes from a string; a name object comes from glyphshow.
  local function glyph(font, selector, measure, capture, origin, root)
    local graphics = vm.graphics
    local base_matrix = entry(font, "FontMatrix")
    local matrix, err
    if root then
      matrix, err = service.font_matrix(base_matrix, entry(root, "FontMatrix"))
    else
      matrix = numeric_array(base_matrix, 6)
    end
    if not matrix then return nil, err or "invalidfont" end
    local ctm = graphics.current.ctm
    local glyph_ctm = {
      matrix[1]*ctm[1]+matrix[2]*ctm[3], matrix[1]*ctm[2]+matrix[2]*ctm[4],
      matrix[3]*ctm[1]+matrix[4]*ctm[3], matrix[3]*ctm[2]+matrix[4]*ctm[4],
      matrix[5]*ctm[1]+matrix[6]*ctm[3]+origin[1],
      matrix[5]*ctm[2]+matrix[6]*ctm[4]+origin[2]
    }
    local id = entry(font, "FID")
    local face = service.is_font_id(id) and id.face
    local name = vm.name_text(selector)
    if face then
      return type1_glyph(face, name or vm.name_text(encoded_glyph(font, selector)),
                         measure, capture, matrix, glyph_ctm)
    end
    local build, operand = entry(font, "BuildGlyph"), selector
    if build then
      operand = name and vm.name_new(name, false) or encoded_glyph(font, selector)
    else
      build = entry(font, "BuildChar")
      if name then
        local err
        operand, err = build_char_code(font, name)
        if operand == nil then return nil, err end
      end
    end
    if vm.limit < 2 then return nil, "stackoverflow" end
    local saved_state, saved_gstack, saved_stack = graphics.current, graphics.saved, vm.stack
    local saved_metrics = metrics
    local state = graphics.snapshot(false)
    state.ctm = glyph_ctm
    if root then state.font, state.root_font = font, root end
    graphics.clear_path(state)
    local marks = {}
    if measure or capture ~= nil then
      state.device = {default_matrix = state.device.default_matrix,
        record = function(mark)
          if capture ~= nil then marks[#marks + 1] = mark end
        end}
    end
    graphics.current, graphics.saved, vm.stack = state, {}, {font, operand}
    local mode_font = root or saved_state.root_font or font
    metrics = {ctm = glyph_ctm, vertical = vm.scalar_value(entry(mode_font, "WMode")) == 1,
               depth = saved_metrics and saved_metrics.depth + 1 or 1}
    local ok, err = vm.call(build)
    local width = metrics.width
    metrics = saved_metrics
    graphics.current, graphics.saved, vm.stack = saved_state, saved_gstack, saved_stack
    if not ok then return nil, err end
    if not width then return nil, "invalidfont" end
    local outline
    if capture ~= nil then
      outline = {}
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
            outline[#outline + 1] = mark.state.path[j]
          end
        end
      end
    end
    return width[1]*matrix[1]+width[2]*matrix[3],
           width[1]*matrix[2]+width[2]*matrix[4], outline
  end

  local function advance(state, dx, dy, outline)
    local m, p = state.ctm, state.point
    local point = {p[1]+dx*m[1]+dy*m[3], p[2]+dx*m[2]+dy*m[4]}
    return vm.graphics.append_text_path(outline, point)
  end

  function service.show_glyph(name)
    if not vm.name_text(name) then return nil, "typecheck" end
    local state = vm.graphics.current
    if not service.is_font(state.font) or state.font.data.composite_cmap then
      return nil, "invalidfont"
    end
    if not state.point then return nil, "nocurrentpoint" end
    -- Type 3 glyphs may themselves paint named glyphs. Bound nested callbacks
    -- before the interpreter reaches its host call-stack limit.
    if metrics and metrics.depth >= 32 then return nil, "limitcheck" end
    local dx, dy = glyph(state.font, name, false, nil, state.point)
    if dx == nil then return nil, dy end
    return advance(state, dx, dy)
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
    local root = font.data.composite_cmap and font or nil
    local callback_fonts = root and options.each and {}
    local i, character = 1, 0
    while i <= text.length do
      local code = text.data[text.offset + i]
      local selected, selector, callback, next_byte = font, code, code, i + 1
      if root then
        next_byte, selected, selector, code, callback = vm.composite_fonts.decode(root, text, i)
      end
      character = character + 1
      local dx, dy, outline = glyph(selected, selector, measure, options.capture,
                                    state.point or {0, 0}, root)
      if dx == nil then return nil, dy end
      if options.displacements then
        local d = options.displacements
        if options.axis == "x" then dx, dy = d[character], 0
        elseif options.axis == "y" then dx, dy = 0, d[character]
        else dx, dy = d[2 * character - 1], d[2 * character] end
        if dx == nil or dy == nil then return nil, "rangecheck" end
      else
        dx, dy = dx + (options.ax or 0), dy + (options.ay or 0)
        if code == options.code then dx, dy = dx + options.cx, dy + options.cy end
      end
      if options.each then
        local previous_root = state.root_font
        if callback_fonts then
          -- cshow exposes the descendant in the composite font's user space,
          -- so a callback can show encoded glyphs using the reported widths.
          local callback_font = callback_fonts[selected.data]
          if not callback_font then
            local why
            callback_font, why = service.transform(selected, entry(root, "FontMatrix"))
            if not callback_font then return nil, why end
            callback_fonts[selected.data] = callback_font
          end
          state.font, state.root_font = callback_font, root
        end
        local ok, err = options.each(callback, dx, dy)
        state = graphics.current
        if root then state.font, state.root_font = font, previous_root end
        if not ok then return nil, err end
      elseif measure then
        x, y = x + dx, y + dy
      else
        local ok, err = advance(state, dx, dy, outline)
        if not ok then return nil, err end
        if options.between and i < text.length then
          local ok, err = options.between(code, text.data[text.offset + i + 1])
          if not ok then return nil, err end
          state = graphics.current
          if not state.point then return nil, "nocurrentpoint" end
        end
      end
      i = next_byte
    end
    return true, x, y
  end
  function service.displaced_text(axis)
    local s, n = vm.stack, #vm.stack
    if n < 2 then return nil, "stackunderflow" end
    local text, sequence = s[n - 1], s[n]
    if vm.composite_kind(text) ~= "string" then return nil, "typecheck" end
    if not text.readable then return nil, "invalidaccess" end
    local count = text.length
    local font = vm.graphics.current.font
    if service.is_font(font) and font.data.composite_cmap then
      count = 0
      local position = 1
      while position <= text.length do
        position = vm.composite_fonts.decode(font, text, position)
        count = count + 1
      end
    end
    if axis == "xy" then count = count * 2 end
    -- Ignore surplus array elements, even if they are not numbers.
    local kind = vm.composite_kind(sequence)
    if (kind == "array" or kind == "packedarray") and sequence.length > count then
      sequence = vm.composite_view(sequence, 0, count)
    end
    local displacements, err = vm.graphics.number_sequence(sequence)
    if not displacements then return nil, err end
    if #displacements < count then return nil, "rangecheck" end
    local ok
    ok, err = service.text(text, {displacements = displacements, axis = axis})
    if not ok then return nil, err end
    s[n - 1], s[n] = nil, nil
    return true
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
    if mode == "between" and font.data.composite_cmap then return nil, "invalidfont" end
    if mode == "between" and not vm.graphics.current.point then return nil, "nocurrentpoint" end
    local root = vm.graphics.current.root_font
    local function invoke(...)
      local count = select("#", ...)
      if #s + count > vm.limit then return nil, "stackoverflow" end
      for i = 1, count do s[#s + 1] = select(i, ...) end
      local ok, err = vm.call(proc)
      vm.graphics.current.font, vm.graphics.current.root_font = font, root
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
      local font = vm.graphics.current.font
      if not (service.is_font(font) and font.data.composite_cmap) and
         (args[3] < 0 or args[3] > 255) then return nil, "rangecheck" end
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
