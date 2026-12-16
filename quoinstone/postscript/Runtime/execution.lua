-- Execution frames are private to the interpreter; PostScript objects remain
-- ordinary VM composites and retain their shared storage and access attributes.
local function install(vm, scan)
  local name_tag = vm.name_tag
  local function name(text, executable)
    if vm.name_new then return vm.name_new(text, executable) end
    return {tag = name_tag, text = text, executable = executable == true}
  end
  local function push(x)
    if #vm.stack >= vm.limit then return nil, "stackoverflow" end
    vm.stack[#vm.stack + 1] = x
    return true
  end
  local function string_object(text)
    if #text > vm.max_composite_length then return nil end
    local s = vm.composite_new("string", #text)
    for i = 1, #text do s.data[i] = string.byte(text, i) end
    return s
  end
  local function whitespace_byte(b)
    return b == 0 or b == 9 or b == 10 or b == 12 or b == 13 or b == 32
  end
  local function decode_ascii85(text)
    local out, value, count = {}, 0, 0
    local function emit(bytes)
      if value > 0xffffffff then return nil end
      for shift = 3, 4 - bytes, -1 do
        out[#out + 1] = string.char((value >> (shift * 8)) & 255)
      end
      value, count = 0, 0
      return true
    end
    for i = 1, #text do
      local c = string.byte(text, i)
      if c == 122 and count == 0 then
        if not emit(4) then return nil end
      elseif c >= 33 and c <= 117 then
        value, count = value * 85 + c - 33, count + 1
        if count == 5 and not emit(4) then return nil end
      elseif not whitespace_byte(c) then
        return nil
      end
    end
    if count == 1 then return nil end
    if count > 1 then
      local bytes = count - 1
      for i = count + 1, 5 do value = value * 85 + 84 end
      if not emit(bytes) then return nil end
    end
    return table.concat(out)
  end
  vm.decode_ascii85 = decode_ascii85
  local function decode_string(text)
    local out, i = {}, 2
    while i < #text do
      local c = string.byte(text, i)
      if c == 92 then
        i = i + 1
        c = string.byte(text, i)
        if c == 10 then
          c = nil
        elseif c == 13 then
          if string.byte(text, i + 1) == 10 then i = i + 1 end
          c = nil
        elseif c and c >= 48 and c <= 55 then
          local value, count = 0, 0
          while count < 3 and c and c >= 48 and c <= 55 do
            value = value * 8 + c - 48
            count = count + 1
            i = i + 1
            c = string.byte(text, i)
          end
          i = i - 1
          c = value % 256
        elseif c == 110 then c = 10
        elseif c == 114 then c = 13
        elseif c == 116 then c = 9
        elseif c == 98 then c = 8
        elseif c == 102 then c = 12 end
      elseif c == 13 then
        c = 10
        if string.byte(text, i + 1) == 10 then i = i + 1 end
      end
      if c then out[#out + 1] = string.char(c) end
      i = i + 1
    end
    return table.concat(out)
  end
  local read
  read = function(source, pos, depth)
    local t, nextpos, err = scan(source, pos)
    if err then return nil, nextpos, err end
    if not t then
      return nil, nextpos
    end
    if t.text == "}" then return nil, t.start, "syntaxerror" end
    if t.text == "{" then
      depth = depth or 0
      if depth >= 64 then return nil, t.start, "limitcheck" end
      local values = {}
      local p = nextpos
      while true do
        local close, after, e = scan(source, p)
        if e then return nil, after, e end
        if not close then return nil, t.start, "syntaxerror" end
        if close.text == "}" then
          local kind = vm.packing and "packedarray" or "array"
          local proc = vm.composite_new(kind, #values)
          proc.executable = true
          for i = 1, #values do proc.data[i] = values[i] end
          return proc, after, nil, t.start, "procedure"
        end
        local value
        value, p, e = read(source, p, depth + 1)
        if e then return nil, p, e end
        if #values >= vm.max_composite_length then return nil, t.start, "limitcheck" end
        if vm.currentglobal and vm.composite_kind(value) and not value.global then
          return nil, t.start, "invalidaccess"
        end
        values[#values + 1] = value
      end
    end
    local value, kind
    if t.kind == "literal_name" then
      if #t.text - 1 > vm.max_name_length then return nil, t.start, "limitcheck" end
      value, kind = name(string.sub(t.text, 2), false), "literal_name"
    elseif t.kind == "immediate_name" then
      local d, index, e = vm.dictionary_find(string.sub(t.text, 3))
      if e then return nil, t.start, e end
      if not d then return nil, t.start, "undefined" end
      value, kind = d.data[index].value, "immediate_name"
    elseif t.kind == "string" then
      value, kind = string_object(decode_string(t.text)), "string"
    elseif t.kind == "hex" then
      local digits = {}
      for i = 2, #t.text - 1 do
        local c = string.byte(t.text, i)
        if not (c == 0 or c == 9 or c == 10 or c == 12 or c == 13 or c == 32) then
          local x = tonumber(string.char(c), 16)
          if not x then return nil, t.start, "syntaxerror" end
          digits[#digits + 1] = x
        end
      end
      local bytes = {}
      for i = 1, #digits, 2 do bytes[#bytes + 1] = string.char(digits[i] * 16 + (digits[i+1] or 0)) end
      value, kind = string_object(table.concat(bytes)), "string"
    elseif t.kind == "ascii85" then
      local decoded = decode_ascii85(string.sub(t.text, 3, -3))
      if not decoded then return nil, t.start, "syntaxerror" end
      value, kind = string_object(decoded), "string"
    elseif t.kind == "word" then
      local number, why = vm.numeric_parse(t.text)
      if why == "notnumber" then
        if #t.text > vm.max_name_length then return nil, t.start, "limitcheck" end
        value = name(t.text, true)
      elseif why then return nil, t.start, why
      else value = number
      end
      kind = "word"
    elseif t.kind == "delimiter" or t.kind == "dict_begin" or t.kind == "dict_end" then
      value, kind = name(t.text, true), "delimiter"
    else
      return nil, t.start, "syntaxerror"
    end
    if kind == "string" and not value then
      return nil, t.start, "limitcheck"
    end
    return value, nextpos, nil, t.start, kind
  end
  vm.read_object = read
  vm.scan = scan
  -- Read one object and apply token's trailing character rule: names and
  -- numbers consume the first following white-space character, if any.
  function vm.read_token(source, pos)
    local value, nextpos, err, start, kind = read(source, pos)
    if err then return nil, nextpos, err end
    if value == nil then return nil, nextpos end
    if kind == "word" or kind == "literal_name" or kind == "immediate_name" then
      local b = string.byte(source, nextpos)
      if b and whitespace_byte(b) then nextpos = nextpos + 1 end
    end
    return value, nextpos, nil, start, kind
  end
  function vm.is_procedure(o)
    local k = vm.composite_kind(o)
    return (k == "array" or k == "packedarray") and o.executable == true
  end
  function vm.schedule(o)
    vm.execution[#vm.execution + 1] = {kind = "object", value = o}
  end
  local execution_base, callback_depth, steps = 0, 0, 0
  function vm.reset_execution()
    vm.execution = {}
    vm.quit_requested = false
    execution_base, callback_depth, steps = 0, 0, 0
  end
  local function take_step()
    steps = steps + 1
    return steps <= 4096
  end
  function vm.unwind(kind)
    for i = #vm.execution, execution_base + 1, -1 do
      local f = vm.execution[i]
      if f.kind == kind then
        for j = #vm.execution, i, -1 do vm.execution[j] = nil end
        return true
      end
      if kind == "loop" and f.kind == "stopped" then return nil, "invalidexit" end
    end
    if kind == "loop" then return nil, "invalidexit" end
    return nil, "invalidstop"
  end
  function vm.stop()
    local ok = vm.unwind("stopped")
    if not ok then
      if callback_depth > 0 then return nil, "stop" end
      vm.quit_requested = true
      return true
    end
    return push(true)
  end
  local function dispatch(o, force)
    -- Executable scalar objects still execute by pushing themselves. Keep the
    -- attribute-bearing object, rather than its underlying Lua value.
    if vm.scalar_value(o) ~= o then return push(o) end
    if vm.operator_is_literal(o) then return push(o) end
    local aliases = 0
    while vm.name_is(o) and o.executable do
      aliases = aliases + 1
      if aliases > vm.dict_limit then return nil, "limitcheck" end
      local d, index, err = vm.dictionary_find(o.text)
      if err then return nil, err end
      if not d then return nil, "undefined" end
      o, force = d.data[index].value, true
    end
    if vm.operator_is_literal(o) then return push(o) end
    if vm.operator_is(o) then return o.apply(vm) end
    local kind = vm.composite_kind(o)
    if kind == "file" and o.executable then
      if not o.readable then return nil, "invalidaccess" end
      vm.execution[#vm.execution + 1] = {kind = "file", value = o}
      return true
    end
    if kind == "string" and o.executable then
      if not o.readable then return nil, "invalidaccess" end
      vm.execution[#vm.execution + 1] = {kind = "string", value = o,
        source = vm.composite_bytes(o), index = 1}
      return true
    end
    if force and vm.is_procedure(o) then
      if not o.readable then return nil, "invalidaccess" end
      vm.execution[#vm.execution + 1] = {kind = "procedure", value = o, index = 1}
      return true
    end
    return push(o)
  end
  function vm.run(o, force)
    if not take_step() then return nil, "limitcheck" end
    local initial, initial_error = dispatch(o, force)
    if not initial then
      if initial_error == "stop" and callback_depth == 0 then return vm.stop() end
      return nil, initial_error
    end
    while #vm.execution > execution_base do
      if not take_step() then return nil, "limitcheck" end
      local n = #vm.execution
      local f = vm.execution[n]
      local ok, err = true, nil
      if f.kind == "object" then
        vm.execution[n] = nil
        ok, err = dispatch(f.value, true)
      elseif f.kind == "string" then
        local value, nextpos, why = read(f.source, f.index)
        if why then ok, err = nil, why
        elseif value == nil then vm.execution[n] = nil
        else
          f.index = nextpos
          ok, err = dispatch(value, false)
        end
      elseif f.kind == "file" then
        local source, position = vm.streams.input(f.value)
        if not source then ok, err = nil, position
        else
          local value, nextpos, why = vm.read_token(source, position)
          if why then ok, err = nil, why
          elseif value == nil then vm.execution[n] = nil
          else
            f.value.data.pos = nextpos
            ok, err = dispatch(value, false)
          end
        end
      elseif f.kind == "procedure" then
        if f.index > f.value.length then vm.execution[n] = nil
        else
          local v = f.value.data[f.value.offset + f.index]
          f.index = f.index + 1
          ok, err = dispatch(v, false)
        end
      elseif f.kind == "stopped" then
        vm.execution[n] = nil
        ok, err = push(false)
      elseif f.kind == "loop" then
        if f.next then
          local values = f.next(f)
          if not values then vm.execution[n] = nil
          elseif #vm.stack + #values > vm.limit then ok, err = nil, "stackoverflow"
          else
            for i = 1, #values do vm.stack[#vm.stack + 1] = values[i] end
            vm.schedule(f.proc)
          end
        else vm.schedule(f.proc) end
      end
      if not ok then
        local caught = vm.unwind("stopped")
        if not caught then
          if err == "stop" and callback_depth == 0 then return vm.stop() end
          return nil, err
        end
        ok, err = push(true)
        if not ok then return nil, err end
      end
      if vm.quit_requested then break end
    end
    return true
  end
  -- Execute a procedure object directly. The normal run entry point treats an
  -- initial object as a value; implementation services use call to invoke a
  -- user procedure without evaluating guest text.
  function vm.call(o)
    if not vm.is_procedure(o) then return nil, "typecheck" end
    local previous_base = execution_base
    execution_base = #vm.execution
    callback_depth = callback_depth + 1
    local ok, err = vm.run(o, true)
    for i = #vm.execution, execution_base + 1, -1 do vm.execution[i] = nil end
    execution_base = previous_base
    callback_depth = callback_depth - 1
    return ok, err
  end
end
return install
