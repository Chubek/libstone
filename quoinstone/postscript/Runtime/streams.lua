-- PLRM §3.13: filter files have shared cursors and guest string/file endpoints.
local function install(vm)
  local streams = {}
  local function whitespace(c)
    return c == 0 or c == 9 or c == 10 or c == 12 or c == 13 or c == 32
  end

  local pull
  local function source_byte(data)
    local object = data.object
    if vm.composite_kind(object) == "file" then
      local bytes, err = pull(object, 1)
      if not bytes then return nil, err end
      return string.byte(bytes, 1)
    end
    if data.source_pos > object.length then return nil end
    local byte = object.data[object.offset + data.source_pos]
    data.source_pos = data.source_pos + 1
    return byte
  end

  -- Each decoder produces one bounded packet and reports whether it met EOD.
  local function hex_decode(data)
    local high
    while true do
      local c, err = source_byte(data)
      if err then return nil, err end
      if not c or c == 62 then
        return high and string.char(16 * high) or "", true
      end
      if not whitespace(c) then
        local hex = tonumber(string.char(c), 16)
        if not hex then return nil, "ioerror" end
        if high then return string.char(16 * high + hex), false end
        high = hex
      end
    end
  end

  local function ascii85_decode(data)
    local digits = {}
    local eod = false
    while #digits < 5 do
      local c, err = source_byte(data)
      if err then return nil, err end
      if not c or c == 126 then
        if c then
          local marker, why = source_byte(data)
          if marker ~= 62 then return nil, why or "ioerror" end
        end
        eod = true
        break
      end
      if c == 122 and #digits == 0 then return "\0\0\0\0", false end
      if not whitespace(c) then
        if c < 33 or c > 117 then return nil, "ioerror" end
        digits[#digits + 1] = string.char(c)
      end
    end
    local bytes = vm.decode_ascii85(table.concat(digits))
    if not bytes then return nil, "ioerror" end
    return bytes, eod
  end

  local function run_length_decode(data)
    local control, err = source_byte(data)
    if err then return nil, err end
    if not control or control == 128 then return "", true end
    if control > 128 then
      local byte, why = source_byte(data)
      if not byte then return nil, why or "ioerror" end
      return string.rep(string.char(byte), 257 - control), false
    end
    local literal = {}
    for i = 1, control + 1 do
      local byte, why = source_byte(data)
      if not byte then return nil, why or "ioerror" end
      literal[i] = string.char(byte)
    end
    return table.concat(literal), false
  end

  -- PLRM §3.13.3. Keep the unresolved marker prefix out of the output
  -- until it either matches or is proved to be ordinary data. The prefix
  -- fallback table avoids rescanning prefixes when the marker overlaps itself.
  local function marker_fallback(marker, fallback, matched, byte)
    while matched > 0 and string.byte(marker, matched + 1) ~= byte do
      matched = fallback[matched]
    end
    if string.byte(marker, matched + 1) == byte then matched = matched + 1 end
    return matched
  end

  local function subfile_decode(data)
    if data.marker.length == 0 then
      local byte, err = source_byte(data)
      if err then return nil, err end
      if not byte then return "", true end
      if data.remaining == 0 then return string.char(byte), false end
      data.remaining = data.remaining - 1
      return string.char(byte), data.remaining == 0
    end
    if not data.marker_bytes then
      -- Retain the guest string and take the comparison bytes when reading starts.
      local marker, fallback = vm.composite_bytes(data.marker), {0}
      for i = 2, #marker do
        fallback[i] = marker_fallback(marker, fallback, fallback[i - 1], string.byte(marker, i))
      end
      data.marker_bytes, data.fallback, data.matched = marker, fallback, 0
    end
    local marker, fallback = data.marker_bytes, data.fallback
    while true do
      local byte, err = source_byte(data)
      if err then return nil, err end
      if not byte then
        -- Like Ghostscript, discard an incomplete marker at source EOF.
        return "", true
      end
      local previous = data.matched
      local matched = marker_fallback(marker, fallback, previous, byte)
      data.matched = matched
      if matched == #marker then
        if data.remaining == 0 then return "", true end
        data.remaining, data.matched = data.remaining - 1, 0
        return marker, data.remaining == 0
      end
      local released = previous + 1 - matched
      if matched == 0 then return string.sub(marker, 1, previous) .. string.char(byte), false end
      if released > 0 then return string.sub(marker, 1, released), false end
    end
  end

  local function append_group(out, group, column)
    if column + #group > 80 then
      out[#out + 1], column = "\n", 0
    end
    out[#out + 1] = group
    return column + #group
  end

  -- Encoder steps stage their output and next state before the target write.
  local function hex_encode(data, source, closing)
    local out, column = {}, data.column
    for i = 1, #source do
      column = append_group(out, string.format("%02x", string.byte(source, i)), column)
    end
    if closing then column = append_group(out, ">", column) end
    return table.concat(out), "", column
  end

  local function ascii85_encode(data, source, closing)
    local out, column = {}, data.column
    local last = closing and #source or #source - #source % 4
    for i = 1, last, 4 do
      local value, count = 0, math.min(4, #source - i + 1)
      for j = 0, 3 do value = value * 256 + (string.byte(source, i + j) or 0) end
      local group
      if value == 0 and count == 4 then
        group = "z"
      else
        local digits = {}
        for j = 5, 1, -1 do
          digits[j] = string.char(33 + value % 85)
          value = value // 85
        end
        group = table.concat(digits, "", 1, count + 1)
      end
      if count < 4 then group = group .. "~>" end
      column = append_group(out, group, column)
    end
    if closing and #source % 4 == 0 then column = append_group(out, "~>", column) end
    return table.concat(out), string.sub(source, last + 1), column
  end

  -- PLRM §3.13.3: packets contain at most 128 bytes and never cross a
  -- record boundary. Keep an unresolved tail (including literal lookahead).
  local function run_length_encode(data, source, closing, flushing)
    local out, pos, remaining = {}, 1, data.remaining
    while pos <= #source do
      local start = pos
      local capacity = math.min(128, remaining or 128)
      local record_end = remaining and start + remaining - 1 or #source + 1
      local last = math.min(start + capacity - 1, #source)
      local byte = string.byte(source, pos)
      pos = pos + 1
      if pos <= last and string.byte(source, pos) == byte then
        repeat pos = pos + 1 until pos > last or string.byte(source, pos) ~= byte
        if pos > #source and pos - start < capacity and not (closing or flushing) then
          pos = start
          break
        end
        out[#out + 1] = string.char(257 - (pos - start), byte)
      else
        while pos <= last do
          if pos < record_end and string.byte(source, pos) == string.byte(source, pos + 1) then
            break
          end
          pos = pos + 1
        end
        if pos > #source and last < record_end and not (closing or flushing) then
          pos = start
          break
        end
        out[#out + 1] = string.char(pos - start - 1) .. string.sub(source, start, pos - 1)
      end
      if remaining then
        remaining = remaining - (pos - start)
        if remaining == 0 then remaining = data.recordsize end
      end
    end
    if closing then out[#out + 1] = string.char(128) end
    return table.concat(out), string.sub(source, pos), nil, remaining
  end

  local decoders = {
    ASCIIHexDecode = hex_decode, ASCII85Decode = ascii85_decode,
    RunLengthDecode = run_length_decode, SubFileDecode = subfile_decode
  }
  local encoders = {
    ASCIIHexEncode = hex_encode, ASCII85Encode = ascii85_encode,
    RunLengthEncode = run_length_encode, NullEncode = function(_, bytes) return bytes, "" end
  }
  function streams.open(object, params, name, count, marker)
    local decode, encode = decoders[name], encoders[name]
    if not decode and not encode then return nil, "undefined" end
    local kind = vm.composite_kind(object)
    if kind ~= "string" and kind ~= "file" then return nil, "typecheck" end
    if (decode and not object.readable) or (encode and not object.writable) then
      return nil, "invalidaccess"
    end
    if encode and kind == "file" and (object.data.closed or object.data.finished) then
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
    if name == "SubFileDecode" then
      if marker == nil then
        if not params then return nil, "rangecheck" end
        local count_index = vm.dictionary_index(params, "EODCount")
        local marker_index = vm.dictionary_index(params, "EODString")
        if not count_index or not marker_index then return nil, "rangecheck" end
        count, marker = params.data[count_index].value, params.data[marker_index].value
      end
      count = vm.scalar_value(count)
      if math.type(count) ~= "integer" then return nil, "typecheck" end
      if count < 0 then return nil, "rangecheck" end
      if vm.composite_kind(marker) ~= "string" then return nil, "typecheck" end
      if not marker.readable then return nil, "invalidaccess" end
    end
    local file = vm.composite_new("file", 0)
    -- PLRM `filter`: allocation follows retained objects, not setglobal or
    -- the parameter dictionary.
    file.global = object.global and (marker == nil or marker.global)
    file.readable, file.writable = decode ~= nil, encode ~= nil
    local data = {object = object, autoclose = autoclose, length = 0}
    if decode then
      data.decode, data.bytes, data.pos, data.source_pos = decode, "", 1, 1
      data.marker, data.remaining = marker, count
    else
      data.encode, data.pending, data.column, data.target_pos = encode, "", 0, 0
      data.recordsize = count
      data.remaining = count ~= 0 and count or nil
    end
    file.data = data
    return file
  end

  local function fill(data)
    if data.pos <= #data.bytes then return true end
    if data.error then return nil, data.error end
    data.bytes, data.pos = "", 1
    if data.eod then return true end
    local bytes, eod = data.decode(data)
    if bytes and data.length + #bytes > vm.max_composite_length then
      bytes, eod = nil, "limitcheck"
    end
    if not bytes then
      -- Input already came from a shared cursor; retries must see the
      -- same failure rather than decoding from the middle of a packet.
      data.error = eod
      return nil, eod
    end
    data.bytes, data.eod = bytes, eod
    data.length = data.length + #bytes
    return true
  end

  pull = function(file, count)
    if not file.readable then return nil, "invalidaccess" end
    local data = file.data
    if data.closed then return "" end
    local ok, err = fill(data)
    if not ok then return nil, err end
    local bytes = string.sub(data.bytes, data.pos, data.pos + count - 1)
    data.pos = data.pos + #bytes
    -- Check for EOD after the last byte in a packet. Keep the next packet
    -- buffered, or defer its error until another read actually needs it.
    if data.pos > #data.bytes and fill(data) and data.eod and #data.bytes == 0 then
      ok, err = streams.close(file)
      if not ok then return nil, err end
    end
    return bytes
  end

  function streams.read(file, count)
    if not file.readable then return nil, "invalidaccess" end
    local chunks, length = {}, 0
    while length < count do
      local bytes, err = pull(file, count - length)
      if not bytes then return nil, err end
      if #bytes == 0 then break end
      chunks[#chunks + 1], length = bytes, length + #bytes
    end
    return table.concat(chunks)
  end

  -- The scanner currently needs a contiguous string, so only token and
  -- executable file consumers materialize the remaining decoded input.
  function streams.input(file, executing)
    if not file.readable and not (executing and vm.composite_can_execute(file)) then
      return nil, "invalidaccess"
    end
    local data = file.data
    if data.closed then return "", 1 end
    if not data.eod then
      local chunks = {}
      while not data.eod do
        local ok, err = fill(data)
        if not ok then return nil, err end
        chunks[#chunks + 1] = string.sub(data.bytes, data.pos)
        data.pos = #data.bytes + 1
      end
      data.bytes, data.pos = table.concat(chunks), 1
    end
    if data.pos > #data.bytes then
      local ok, err = streams.close(file)
      if not ok then return nil, err end
      return "", 1
    end
    return data.bytes, data.pos
  end

  local function emit(data, bytes, closing, flushing)
    local encoded, pending, column, remaining = data.encode(data, data.pending .. bytes, closing, flushing)
    local object = data.object
    if vm.composite_kind(object) == "file" then
      local ok, err = streams.write(object, encoded)
      if not ok then return nil, err end
    else
      if #encoded > object.length - data.target_pos then return nil, "ioerror" end
      for i = 1, #encoded do
        object.data[object.offset + data.target_pos + i] = string.byte(encoded, i)
      end
      data.target_pos = data.target_pos + #encoded
    end
    data.pending, data.column, data.remaining = pending, column, remaining
    return true
  end

  function streams.write(file, bytes)
    if not file.writable then return nil, "invalidaccess" end
    local data = file.data
    if data.closed or data.finished then return nil, "ioerror" end
    if #bytes == 0 then return true end
    if data.length + #bytes > vm.max_composite_length then return nil, "limitcheck" end
    local ok, err = emit(data, bytes, false, false)
    if not ok then return nil, err end
    data.length = data.length + #bytes
    return true
  end

  function streams.flush(file)
    local data = file.data
    if data.closed then
      if data.decode then return true end
      return nil, "ioerror"
    end
    if data.decode then
      -- Flushing input discards through EOD, leaving any trailing source
      -- bytes available to its other consumers unless CloseSource is set.
      repeat
        local ok, err = fill(data)
        if not ok then return nil, err end
        data.pos = #data.bytes + 1
      until data.eod
      return streams.close(file)
    end
    if not data.finished then
      local ok, err = emit(data, "", false, true)
      if not ok then return nil, err end
    end
    if vm.composite_kind(data.object) == "file" then return streams.flush(data.object) end
    return true
  end

  function streams.close(file)
    local data = file.data
    if data.closed then return true end
    if data.encode and not data.finished then
      local ok, err = emit(data, "", true, false)
      if not ok then return nil, err end
      -- Retry a failed target close without re-emitting this filter's EOD.
      data.finished = true
    end
    if data.autoclose and vm.composite_kind(data.object) == "file" then
      local ok, err = streams.close(data.object)
      if not ok then return nil, err end
    end
    data.closed, data.bytes = true, nil
    return true
  end
  vm.streams = streams
end
return install
