local function new(limit)
  local vm = {
    stack = {}, limit = limit, null = {}, mark = {},
    execution = {}, dictionaries = {}, graphics = {}, commands = {},
    packing = false
  }

  -- Composite objects are views over shared storage. Dictionary access is
  -- stored with the value; the other access attributes belong to the view.
  local composite_tag = {}
  local dictionary_access = {
    __index = function(d, key)
      if key == "readable" or key == "writable" then return d.data[key] end
    end,
    __newindex = function(d, key, value)
      if key == "readable" or key == "writable" then d.data[key] = value
      else rawset(d, key, value) end
    end
  }
  -- Literal scalars remain native values (including the VM's sentinels).
  -- Executable views are immutable by convention and carry a private tag.
  local scalar_tag = {}
  function vm.scalar_value(o)
    if type(o) == "table" and o.tag == scalar_tag then return o.value end
    return o
  end
  function vm.scalar_executable(o)
    return type(o) == "table" and o.tag == scalar_tag
  end
  function vm.scalar_with_executable(o, executable)
    if vm.scalar_executable(o) then
      if executable then return o end
      return o.value
    end
    if executable and (type(o) == "number" or type(o) == "boolean" or
                       o == vm.null or o == vm.mark) then
      return {tag = scalar_tag, value = o}
    end
    return o
  end
  vm.currentglobal = false
  vm.max_composite_length = 65535
  vm.max_name_length = 127
  function vm.composite_kind(o)
    if type(o) == "table" and o.tag == composite_tag then return o.kind end
  end
  function vm.composite_new(kind, n)
    local data = {}
    local initial = vm.null
    if kind == "string" then initial = 0 end
    for i = 1, n do data[i] = initial end
    local o = {tag = composite_tag, kind = kind, data = data, offset = 0,
               length = n, executable = false, global = vm.currentglobal}
    if kind == "dict" then
      data.readable, data.writable = true, true
      return setmetatable(o, dictionary_access)
    end
    o.readable, o.writable = true, kind ~= "packedarray"
    return o
  end
  function vm.composite_copy(o)
    local view = {}
    for k, v in pairs(o) do view[k] = v end
    if o.kind == "dict" then setmetatable(view, dictionary_access) end
    return view
  end
  function vm.composite_view(o, start, n)
    local view = vm.composite_copy(o)
    view.offset, view.length = o.offset + start, n
    return view
  end
  function vm.composite_can_execute(o)
    local kind = vm.composite_kind(o)
    if kind == "array" or kind == "packedarray" or kind == "file" or kind == "string" then
      return o.readable or o.execute_only == true
    end
    return true
  end
  function vm.composite_restrict(o, access)
    local kind = vm.composite_kind(o)
    if kind ~= "array" and kind ~= "packedarray" and kind ~= "file" and
       kind ~= "string" and (kind ~= "dict" or access == "executeonly") then
      return nil, "typecheck"
    end
    if access == "readonly" and not o.readable then return nil, "invalidaccess" end
    if access == "executeonly" and not vm.composite_can_execute(o) then
      return nil, "invalidaccess"
    end
    if kind == "dict" then
      if access == "noaccess" and o.readable and not o.writable then
        return nil, "invalidaccess"
      end
      o.readable, o.writable = access == "readonly", false
      return o
    end
    local view = vm.composite_copy(o)
    view.readable, view.writable = access == "readonly", false
    view.execute_only = access == "executeonly"
    return view
  end
  function vm.composite_storable(o, value)
    return not o.global or not vm.composite_kind(value) or value.global
  end
  function vm.composite_bytes(o)
    local bytes = {}
    for i = 1, o.length do bytes[i] = string.char(o.data[o.offset + i]) end
    return table.concat(bytes)
  end

  -- Names use one representation for the scanner, token, and operators. A
  -- plain Lua string is retained as a literal name for compatibility with the
  -- original scalar driver. Interning keeps equal names bit-identical while
  -- leaving the executable attribute on the object, not on the text.
  local name_tag, name_table = {}, {}
  vm.name_tag = name_tag
  function vm.name_is(o)
    return type(o) == "table" and o.tag == name_tag
  end
  function vm.name_new(text, executable)
    local key = (executable and "x" or "l") .. text
    local name = name_table[key]
    if not name then
      name = {tag = name_tag, text = text, executable = executable == true}
      name_table[key] = name
    end
    return name
  end
  function vm.name_text(o)
    if vm.name_is(o) then return o.text end
    if type(o) == "string" then return o end
  end
  function vm.name_executable(o)
    if vm.name_is(o) then return o.executable end
    return false
  end

  -- Operator objects are the registered command tables. cvlit needs a literal
  -- view without changing the systemdict entry, so the view carries the base
  -- operator and is unwrapped only when the object is made executable again.
  local operator_tag = {}
  function vm.operator_is(o)
    return type(o) == "table" and o.name ~= nil and vm.commands[o.name] == o
  end
  function vm.operator_is_literal(o)
    return type(o) == "table" and o.tag == operator_tag
  end
  function vm.operator_literal(o)
    return vm.operator_is_literal(o) and o or
      {tag = operator_tag, op = o, name = o.name, apply = o.apply,
       executable = false}
  end
  function vm.operator_base(o)
    if vm.operator_is_literal(o) then return o.op end
    return o
  end

  function vm.type_name(o)
    o = vm.scalar_value(o)
    if o == vm.null then return "nulltype" end
    if o == vm.mark then return "marktype" end
    if type(o) == "string" or vm.name_is(o) then return "nametype" end
    if type(o) == "boolean" then return "booleantype" end
    if type(o) == "number" then
      return math.type(o) == "integer" and "integertype" or "realtype"
    end
    if vm.operator_is(o) or vm.operator_is_literal(o) then return "operatortype" end
    local kind = vm.composite_kind(o)
    if kind == "array" then return "arraytype" end
    if kind == "packedarray" then return "packedarraytype" end
    if kind == "dict" then return "dicttype" end
    if kind == "string" then return "stringtype" end
    if kind == "file" then return "filetype" end
    if kind == "gstate" then return "gstatetype" end
    if vm.font_resources and vm.font_resources.is_font_id(o) then return "fonttype" end
    return "savetype"
  end

  function vm.cvs_text(value)
    if vm.scalar_value then value = vm.scalar_value(value) end
    if vm.composite_kind(value) == "string" then
      if not value.readable then return nil, "invalidaccess" end
      return vm.composite_bytes(value)
    end
    local name = vm.name_text(value)
    if name then return name end
    if vm.operator_is(value) or vm.operator_is_literal(value) then return value.name end
    if type(value) == "number" or type(value) == "boolean" then return tostring(value) end
    return "--nostringval--"
  end

  local function syntax_text(value)
    local parts, ancestors, bytes = {}, {}, 0
    local function append(text)
      bytes = bytes + #text
      -- Leave room for the newline within the session's 1 MiB output budget.
      if bytes >= 1048576 then return false end
      parts[#parts + 1] = text
      return true
    end
    local function format(item, depth)
      item = vm.scalar_value(item)
      if item == vm.null then return append("null") end
      if type(item) == "number" or type(item) == "boolean" then return append(tostring(item)) end
      local name = vm.name_text(item)
      if name then return append((vm.name_executable(item) and "" or "/") .. name) end
      if vm.operator_is(item) or vm.operator_is_literal(item) then
        return append("--" .. item.name .. "--")
      end
      local kind = vm.composite_kind(item)
      if kind == "string" and item.readable then
        local text = vm.composite_bytes(item)
        text = string.gsub(text, "[\\()]", "\\%0")
        text = string.gsub(text, "[^ -~]", function(byte)
          return string.format("\\%03o", string.byte(byte))
        end)
        return append("(" .. text .. ")")
      end
      if (kind == "array" or kind == "packedarray") and item.readable and
         depth < 8 and not ancestors[item] then
        ancestors[item] = true
        if not append(item.executable and "{" or "[") then return false end
        for i = 1, item.length do
          if i > 1 and not append(" ") then return false end
          if not format(item.data[item.offset + i], depth + 1) then return false end
        end
        ancestors[item] = nil
        return append(item.executable and "}" or "]")
      end
      return append("-" .. string.sub(vm.type_name(item), 1, -5) .. "-")
    end
    if not format(value, 0) then return nil, "limitcheck" end
    return table.concat(parts)
  end

  -- Writes one complete line at a time; the operand stack is never used as
  -- scratch space. Earlier lines survive an error in a later line.
  function vm.write_object_lines(first, syntax)
    local formatter = syntax and syntax_text or vm.cvs_text
    for i = #vm.stack, first, -1 do
      local text, err = formatter(vm.stack[i])
      if not text then return nil, err end
      local ok
      ok, err = vm.streams.write(vm.stdout(), text .. "\n")
      if not ok then return nil, err end
    end
    return true
  end

  -- Dictionary entries live in shared composite storage, not in the view.
  function vm.dictionary_new(capacity)
    local d = vm.composite_new("dict", 0)
    d.capacity = capacity
    d.data.capacity = capacity
    return d
  end

  function vm.dictionary_key(key)
    key = vm.scalar_value(key)
    if key == vm.null then return nil, "typecheck" end
    if vm.name_is(key) then return key.text end
    if vm.composite_kind(key) == "string" then
      if not key.readable then return nil, "invalidaccess" end
      return vm.composite_bytes(key)
    end
    return key
  end

  local function key_equal(a, b)
    if a == b then return true end
    local at, bt = type(a), type(b)
    -- System dictionary registration compares many distinct native names.
    -- Avoid helper calls and composite checks in that quadratic hot path.
    if at ~= "table" and bt ~= "table" then return false end
    if at == "table" and a.tag == scalar_tag then a = a.value end
    if bt == "table" and b.tag == scalar_tag then b = b.value end
    if a == b then return true end
    if type(a) ~= "table" or type(b) ~= "table" then return false end
    local ak, bk = vm.composite_kind(a), vm.composite_kind(b)
    if ak and bk then
      return ak == bk and a.data == b.data and a.offset == b.offset and a.length == b.length
    end
    return a == b
  end

  local system_data, system_names = nil, {}
  function vm.dictionary_index(d, key)
    if d.data == system_data and type(key) == "string" then return system_names[key] end
    for i = 1, #d.data do
      if key_equal(d.data[i].key, key) then return i end
    end
  end

  function vm.dictionary_put(d, key, value)
    if not d.writable then return nil, "invalidaccess" end
    if not vm.composite_storable(d, key) or not vm.composite_storable(d, value) then
      return nil, "invalidaccess"
    end
    local index = vm.dictionary_index(d, key)
    if not index then
      index = #d.data + 1
      if index > vm.max_composite_length then return nil, "limitcheck" end
      if index > d.data.capacity then d.data.capacity = index end
    end
    d.capacity = d.data.capacity
    d.data[index] = {key = key, value = value}
    if d.data == system_data and type(key) == "string" then system_names[key] = index end
    d.length = #d.data
    return true
  end

  function vm.dictionary_find(key, require_readable)
    for i = #vm.dictionaries, 1, -1 do
      local d = vm.dictionaries[i]
      -- Name resolution (including load) can still use a dictionary already
      -- on the dictionary stack. where and store explicitly inspect it.
      if require_readable and not d.readable then return nil, nil, "invalidaccess" end
      local index = vm.dictionary_index(d, key)
      if index then return d, index end
    end
  end

  vm.dict_limit = 256
  vm.systemdict = vm.dictionary_new(0)
  system_data = vm.systemdict.data
  vm.systemdict.global = true
  vm.systemdict.writable = false
  vm.userdict = vm.dictionary_new(0)
  vm.dictionaries = {vm.systemdict, vm.userdict}
  vm.dict_base = #vm.dictionaries

  function vm.register(name, op)
    assert(type(op) == "table" and op.name == name and type(op.apply) == "function",
           "invalid command module")
    assert(vm.commands[name] == nil, "duplicate command")
    -- Registration occurs only during bootstrap, before guest definitions.
    -- The command map already proves the name is absent from systemdict.
    vm.commands[name] = op
    local scoped = vm.command_dictionaries and vm.command_dictionaries[name]
    if scoped then
      scoped.writable = true
      assert(vm.dictionary_put(scoped, name, op))
      scoped.writable = false
      return
    end
    local dict = vm.systemdict
    local index = #dict.data + 1
    dict.data[index] = {key = name, value = op}
    system_names[name] = index
    dict.length, dict.capacity = index, index
    dict.data.capacity = index
  end

  function vm.execute(token)
    local value
    if string.sub(token, 1, 1) == "/" and string.sub(token, 2, 2) ~= "/" then
      if #vm.stack >= limit then return nil, "stackoverflow" end
      vm.stack[#vm.stack + 1] = string.sub(token, 2)
      return true
    end
    if token == "false" then value = false
    elseif token == "true" then value = true
    elseif token == "null" then value = vm.null
    elseif token == "mark" then value = vm.mark
    else value = tonumber(token) end
    if value ~= nil then
      if #vm.stack >= limit then return nil, "stackoverflow" end
      vm.stack[#vm.stack + 1] = value
      return true
    end
    local d, index, err = vm.dictionary_find(token)
    if err then return nil, err end
    if not d then return nil, "undefined" end
    value = d.data[index].value
    if type(value) == "table" and vm.commands[value.name] == value then
      return value.apply(vm)
    end
    if #vm.stack >= limit then return nil, "stackoverflow" end
    vm.stack[#vm.stack + 1] = value
    return true
  end

  local function render_value(x, depth, ancestors)
    x = vm.scalar_value(x)
    if x == vm.null then return "null" end
    if x == vm.mark then return "mark" end
    if vm.name_is(x) then
      return (x.executable and "" or "/") .. x.text
    end
    if type(x) == "string" then return "/" .. x end
    if type(x) == "number" or type(x) == "boolean" then return tostring(x) end
    if vm.operator_is_literal(x) then return x.name end
    if vm.operator_is(x) then return x.name end
    local kind = vm.composite_kind(x)
    if kind == "file" then return "--file--" end
    if kind and not x.readable then return "--nostringval--" end
    if kind == "string" then
      local bytes = vm.composite_bytes(x)
      bytes = string.gsub(bytes, "\\", "\\\\")
      bytes = string.gsub(bytes, "%(", "\\(")
      bytes = string.gsub(bytes, "%)", "\\)")
      return "(" .. bytes .. ")"
    end
    if kind == "array" or kind == "packedarray" then
      if depth > 8 or ancestors[x] then return "--nostringval--" end
      ancestors[x] = true
      local items = {}
      for i = 1, x.length do
        items[i] = render_value(x.data[x.offset + i], depth + 1, ancestors)
      end
      ancestors[x] = nil
      local open, close = "[", "]"
      if x.executable then open, close = "{", "}" end
      return open .. table.concat(items, " ") .. close
    end
    if kind == "dict" then
      if depth > 8 or ancestors[x.data] then return "--nostringval--" end
      ancestors[x.data] = true
      local items = {}
      for i = 1, #x.data do
        items[i] = render_value(x.data[i].key, depth + 1, ancestors) .. " " ..
          render_value(x.data[i].value, depth + 1, ancestors)
      end
      ancestors[x.data] = nil
      return "<< " .. table.concat(items, " ") .. " >>"
    end
    return "--nostringval--"
  end

  function vm.render()
    local items, ancestors = {}, {}
    for i = 1, #vm.stack do items[i] = render_value(vm.stack[i], 0, ancestors) end
    return table.concat(items, " ")
  end
  return vm
end
return new
