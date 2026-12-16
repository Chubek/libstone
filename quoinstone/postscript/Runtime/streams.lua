-- Filter files are VM objects with shared cursors. No host paths are opened.
local function install(vm)
  local function whitespace(c)
    return c == 0 or c == 9 or c == 10 or c == 12 or c == 13 or c == 32
  end
  local function hex_decode(source)
    local out, high = {}, nil
    for i = 1, #source do
      local c = string.byte(source, i)
      if c == 62 then
        if high then out[#out + 1] = string.char(16 * high) end
        return table.concat(out), i
      end
      if not whitespace(c) then
        local hex = tonumber(string.char(c), 16)
        if not hex then return nil, "ioerror" end
        if high then
          out[#out + 1] = string.char(16 * high + hex)
          high = nil
        else
          high = hex
        end
      end
    end
    if high then out[#out + 1] = string.char(16 * high) end
    return table.concat(out), #source
  end
  local function ascii85_decode(source)
    local marker = string.find(source, "~", 1, true)
    if marker and string.byte(source, marker + 1) ~= 62 then return nil, "ioerror" end
    local data = marker and string.sub(source, 1, marker - 1) or source
    local decoded = vm.decode_ascii85(data)
    if not decoded then return nil, "ioerror" end
    return decoded, marker and marker + 1 or #source
  end
  local function run_length_decode(source)
    local out, pos, size = {}, 1, 0
    while pos <= #source do
      local length = string.byte(source, pos)
      if length == 128 then return table.concat(out), pos end
      local count = length + 1
      if length < 128 then
        if pos + count > #source then return nil, "ioerror" end
        out[#out + 1] = string.sub(source, pos + 1, pos + count)
        pos = pos + count + 1
      else
        local byte = string.byte(source, pos + 1)
        if not byte then return nil, "ioerror" end
        count = 257 - length
        out[#out + 1] = string.rep(string.char(byte), count)
        pos = pos + 2
      end
      size = size + count
      if size > vm.max_composite_length then return nil, "limitcheck" end
    end
    return table.concat(out), #source
  end
  local function wrap_lines(text, width)
    local lines = {}
    for i = 1, #text, width do lines[#lines + 1] = string.sub(text, i, i + width - 1) end
    return table.concat(lines, "\n")
  end
  local function hex_encode(source)
    local out = {}
    for i = 1, #source do out[i] = string.format("%02x", string.byte(source, i)) end
    return wrap_lines(table.concat(out), 80) .. ">"
  end
  local function ascii85_encode(source)
    local out = {}
    for i = 1, #source, 4 do
      local value, count = 0, math.min(4, #source - i + 1)
      for j = 0, 3 do value = value * 256 + (string.byte(source, i + j) or 0) end
      if value == 0 and count == 4 then
        out[#out + 1] = "z"
      else
        local digits = {}
        for j = 5, 1, -1 do
          digits[j] = string.char(33 + value % 85)
          value = value // 85
        end
        out[#out + 1] = table.concat(digits, "", 1, count + 1)
      end
    end
    return wrap_lines(table.concat(out), 80) .. "~>"
  end
  local decoders = {
    ASCIIHexDecode = hex_decode, ASCII85Decode = ascii85_decode, RunLengthDecode = run_length_decode
  }
  local encoders = {ASCIIHexEncode = hex_encode, ASCII85Encode = ascii85_encode}
  local streams = {}
  function streams.open(object, params, name)
    local decode, encode = decoders[name], encoders[name]
    if not decode and not encode then return nil, "undefined" end
    local kind = vm.composite_kind(object)
    if kind ~= "string" and kind ~= "file" then return nil, "typecheck" end
    if (decode and not object.readable) or (encode and not object.writable) then
      return nil, "invalidaccess"
    end
    local autoclose = false
    if params then
      if not params.readable then return nil, "invalidaccess" end
      local key = decode and "CloseSource" or "CloseTarget"
      local index = vm.dictionary_index(params, key)
      if index then
        autoclose = vm.scalar_value(params.data[index].value)
        if type(autoclose) ~= "boolean" then return nil, "typecheck" end
      end
    end
    local file = vm.composite_new("file", 0)
    if not vm.composite_storable(file, object) then return nil, "invalidaccess" end
    file.readable, file.writable = decode ~= nil, encode ~= nil
    file.data = {object = object, pos = 1, decode = decode, encode = encode,
                 autoclose = autoclose, chunks = {}, length = 0}
    return file
  end

  function streams.input(file)
    if not file.readable then return nil, "invalidaccess" end
    local data = file.data
    if data.closed then return "", 1 end
    if not data.bytes then
      local source, pos
      local object = data.object
      if vm.composite_kind(object) == "file" then
        source, pos = streams.input(object)
        if not source then return nil, pos end
      else
        source, pos = vm.composite_bytes(object), 1
      end
      local decoded, used = data.decode(string.sub(source, pos))
      if not decoded then return nil, used end
      if vm.composite_kind(object) == "file" then
        object.data.pos = pos + used
        if data.autoclose then object.data.closed = true end
      end
      data.bytes = decoded
    end
    return data.bytes, data.pos
  end
  function streams.write(file, bytes)
    if not file.writable then return nil, "invalidaccess" end
    local data = file.data
    if data.closed then return nil, "ioerror" end
    if data.length + #bytes > vm.max_composite_length then return nil, "limitcheck" end
    data.length = data.length + #bytes
    data.chunks[#data.chunks + 1] = bytes
    return true
  end
  function streams.close(file)
    local data = file.data
    if data.closed then return true end
    if data.encode then
      local bytes = data.encode(table.concat(data.chunks))
      local object = data.object
      if vm.composite_kind(object) == "file" then
        local ok, err = streams.write(object, bytes)
        if not ok then return nil, err end
        data.closed = true
        if data.autoclose then return streams.close(object) end
      else
        if #bytes > object.length then return nil, "ioerror" end
        for i = 1, #bytes do object.data[object.offset + i] = string.byte(bytes, i) end
      end
    elseif data.autoclose and vm.composite_kind(data.object) == "file" then
      local ok, err = streams.close(data.object)
      if not ok then return nil, err end
    end
    data.closed = true
    return true
  end
  vm.streams = streams
end
return install
