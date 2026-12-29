-- PLRM §3.13: filter files have shared cursors and guest endpoints.
local function install(vm, flate_open, flate_process)
  local streams = {}
  local function whitespace(c)
    return c == 0 or c == 9 or c == 10 or c == 12 or c == 13 or c == 32
  end

  local callback_depth = 0
  local function call_endpoint(data, chunk, more)
    if not vm.call then return nil, "undefined" end
    -- Different filters may be used inside a callback; bound nesting before
    -- entering another synchronous interpreter invocation.
    if callback_depth >= 16 then return nil, "limitcheck" end
    local stack, depth = vm.stack, #vm.stack
    if chunk then
      if depth + 2 > vm.limit then return nil, "stackoverflow" end
      stack[depth + 1], stack[depth + 2] = chunk, more
    end
    callback_depth = callback_depth + 1
    local ok, err = vm.call(data.object, true)
    callback_depth = callback_depth - 1
    if not ok then return nil, err end
    local result = stack[depth + 1]
    if #stack ~= depth + 1 or vm.composite_kind(result) ~= "string" then
      return nil, "typecheck"
    end
    if not chunk and not result.readable then return nil, "invalidaccess" end
    if more then
      if not result.writable then return nil, "invalidaccess" end
      if result.length == 0 then return nil, "rangecheck" end
    end
    stack[depth + 1] = nil
    return result
  end

  local function source_window(data)
    if not data.source_procedure then return data.object end
    local buffer = data.source_buffer
    if not buffer or data.source_pos > buffer.length then
      local err
      buffer, err = call_endpoint(data)
      if not buffer then return nil, err end
      data.source_buffer, data.source_pos = buffer, 1
    end
    return buffer
  end

  local function stream_error(err)
    if err == "stop" or err == "exit" or err == "quit" then return "ioerror" end
    return err
  end

  local pull
  local function source_byte(data)
    local object = data.object
    if data.endpoint_file then
      local bytes, err = pull(object, 1)
      if not bytes then return nil, err end
      return string.byte(bytes, 1)
    end
    local err
    object, err = source_window(data)
    if not object then return nil, err end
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

  -- PLRM §3.13.3: read only the bytes needed for this code, leaving any
  -- bytes following the EOD marker available on a shared source.
  local function lzw_code(data, state)
    local width = state.width
    while state.bits < width do
      local byte, err = source_byte(data)
      if not byte then return nil, err end
      if state.low_first then
        state.buffer = state.buffer | (byte << state.bits)
      else
        state.buffer = (state.buffer << 8) | byte
      end
      state.bits = state.bits + 8
    end
    state.bits = state.bits - width
    local code
    if state.low_first then
      code = state.buffer & ((1 << width) - 1)
      state.buffer = state.buffer >> width
    else
      code = state.buffer >> state.bits
      state.buffer = state.buffer & ((1 << state.bits) - 1)
    end
    return code
  end

  local function lzw_reset(state)
    state.entries, state.previous = {}, nil
    state.width, state.next_code = state.initial_width, state.clear + 2
  end

  local function lzw_phrase(data, state)
    while true do
      local code, err = lzw_code(data, state)
      if err then return nil, err end
      -- Accept source exhaustion as EOD, as Ghostscript does.
      if not code or code == state.clear + 1 then return "", true end
      if code == state.clear then
        lzw_reset(state)
      else
        local phrase, previous = state.entries[code], state.previous
        if code < state.clear then
          phrase = string.char(code)
        elseif code == state.next_code and previous then
          -- The encoder can refer to an entry one code before we insert it.
          phrase = previous .. string.sub(previous, 1, 1)
        end
        if not phrase then return nil, "ioerror" end
        if previous and state.next_code < 4096 then
          state.entries[state.next_code] = previous .. string.sub(phrase, 1, 1)
          state.next_code = state.next_code + 1
          if state.width < 12 and state.next_code + state.early == (1 << state.width) then
            state.width = state.width + 1
          end
        end
        state.previous = phrase
        return phrase, false
      end
    end
  end

  local function tiff_predict_byte(state, byte, encoding)
    local bits = state.component_bits
    local per_byte, mask = 8 // bits, (1 << bits) - 1
    local first = (state.column - 1) * per_byte + 1
    local count = math.min(per_byte, state.samples - first + 1)
    for i = 1, count do
      local sample = first + i - 1
      local component = (sample - 1) % state.colors + 1
      local shift = 8 - i * bits
      local input = (byte >> shift) & mask
      local left = sample > state.colors and state.row[component] or 0
      local value = (input + (encoding and -left or left)) & mask
      state.row[component] = encoding and input or value
      byte = (byte & ~(mask << shift)) | (value << shift)
    end
    state.column = state.column == state.row_length and 1 or state.column + 1
    return byte
  end

  local function paeth(left, above, upper_left)
    local estimate = left + above - upper_left
    local dl = math.abs(estimate - left)
    local da = math.abs(estimate - above)
    local du = math.abs(estimate - upper_left)
    if dl <= da and dl <= du then return left end
    if da <= du then return above end
    return upper_left
  end

  local function png_predict_byte(state, byte, encoding)
    local column, row, prior = state.column, state.row, state.prior
    local left_column = column - state.pixel_bytes
    local left = row[left_column] or 0
    local above, upper_left = prior[column] or 0, prior[left_column] or 0
    local prediction = state.png_function(left, above, upper_left)
    local value = (byte + (encoding and -prediction or prediction)) % 256
    row[column] = encoding and byte or value
    if column == state.row_length then
      state.row, state.prior, state.column = prior, row, 0
    else
      state.column = column + 1
    end
    return value
  end

  local png_predictors = {
    [0] = function() return 0 end,
    function(left) return left end,
    function(_, above) return above end,
    function(left, above) return (left + above) // 2 end,
    paeth
  }

  local function predict_decode(state, bytes)
    local out, predictor = {}, state.predictor
    for i = 1, #bytes do
      local byte = string.byte(bytes, i)
      if predictor == 2 then
        out[#out + 1] = string.char(tiff_predict_byte(state, byte))
      elseif state.column == 0 then
        state.png_function = png_predictors[byte]
        if not state.png_function then return nil, "ioerror" end
        state.column = 1
      else
        out[#out + 1] = string.char(png_predict_byte(state, byte))
      end
    end
    return table.concat(out)
  end

  local function lzw_decode(data)
    local state = data.lzw
    while true do
      local phrase, eod = lzw_phrase(data, state)
      if not phrase or eod or state.predictor == 1 then return phrase, eod end
      local bytes, err = predict_decode(state, phrase)
      if not bytes or #bytes > 0 then return bytes, err or false end
    end
  end

  local function filter_integer(params, key, default, minimum, maximum)
    local index = params and vm.dictionary_index(params, key)
    if not index then return default end
    local value = vm.scalar_value(params.data[index].value)
    if math.type(value) ~= "integer" then return nil, "typecheck" end
    if value < minimum or value > maximum then return nil, "rangecheck" end
    return value
  end

  local function predictor_parameters(params, state)
    if state.predictor == 1 then return true end
    local columns, err = filter_integer(params, "Columns", 1, 1, 0x7fffffff)
    if not columns then return nil, err end
    local colors, err = filter_integer(params, "Colors", 1, 1, 0x7fffffff)
    if not colors then return nil, err end
    local bits, err = filter_integer(params, "BitsPerComponent", 8, 1, 8)
    if not bits then return nil, err end
    if bits ~= 1 and bits ~= 2 and bits ~= 4 and bits ~= 8 then return nil, "rangecheck" end
    -- PostScript integers are 32-bit; the sample count fits a Lua integer.
    -- Round up by division, avoiding a potentially overflowing bit count.
    -- Build row storage as bytes arrive; a declared size allocates nothing.
    local samples, per_byte = columns * colors, 8 // bits
    state.row_length, state.row = (samples - 1) // per_byte + 1, {}
    if state.predictor == 2 then
      state.samples, state.colors, state.component_bits = samples, colors, bits
      state.column = 1
    else
      state.pixel_bytes = (colors - 1) // per_byte + 1
      state.prior, state.column = {}, 0
    end
    return true
  end

  local function lzw_parameters(params)
    local early, err = filter_integer(params, "EarlyChange", 1, 0, 1)
    if not early then return nil, err end
    local unit, err = filter_integer(params, "UnitLength", 8, 3, 8)
    if not unit then return nil, err end
    local predictor, err = filter_integer(params, "Predictor", 1, 1, 15)
    if not predictor then return nil, err end
    if predictor > 2 and predictor < 10 then return nil, "rangecheck" end
    local low_first = false
    local index = params and vm.dictionary_index(params, "LowBitFirst")
    if index then
      low_first = vm.scalar_value(params.data[index].value)
      if type(low_first) ~= "boolean" then return nil, "typecheck" end
    end
    local state = {
      early = early, initial_width = unit + 1, clear = 1 << unit,
      low_first = low_first, buffer = 0, bits = 0, predictor = predictor
    }
    local ok, err = predictor_parameters(params, state)
    if not ok then return nil, err end
    lzw_reset(state)
    return state
  end

  local function flate_parameters(params, decoding)
    local predictor, err = filter_integer(params, "Predictor", 1, 1, 15)
    if not predictor then return nil, err end
    if predictor > 2 and predictor < 10 then return nil, "rangecheck" end
    local state = {predictor = predictor}
    local ok, err = predictor_parameters(params, state)
    if not ok then return nil, err end
    local effort = -1
    if not decoding then
      effort, err = filter_integer(params, "Effort", -1, -1, 9)
      if not effort then return nil, err end
      if predictor == 15 then state.pending_row, state.pending_length = {}, 0 end
    end
    local codec, err = flate_open(decoding, effort)
    if not codec then return nil, err end
    state.codec, state.input = codec, ""
    return state
  end

  local function flate_input(data)
    if data.endpoint_file then
      -- zlib can stop with unconsumed bytes. Feed shared files byte by
      -- byte so another reader starts immediately after this zlib member.
      local byte, err = source_byte(data)
      if not byte then return nil, err or "ioerror" end
      return string.char(byte)
    end
    local object, err = source_window(data)
    if not object then return nil, err end
    if data.source_pos > object.length then return nil, "ioerror" end
    local bytes = {}
    local last = math.min(data.source_pos + 127, object.length)
    for i = data.source_pos, last do
      bytes[#bytes + 1] = string.char(object.data[object.offset + i])
    end
    data.source_pos = last + 1
    return table.concat(bytes)
  end

  local function flate_decode(data)
    local state = data.flate
    while true do
      if #state.input == 0 and not state.drain then
        local err
        state.input, err = flate_input(data)
        if not state.input then return nil, err end
      end
      local bytes, eod, consumed, full = flate_process(state.codec, state.input, "read")
      if not bytes then return nil, eod end
      if consumed == 0 and #bytes == 0 and #state.input ~= 0 and not eod then
        return nil, "ioerror"
      end
      state.input, state.drain = string.sub(state.input, consumed + 1), full
      if state.predictor ~= 1 then
        local err
        bytes, err = predict_decode(state, bytes)
        if not bytes then return nil, err end
      end
      if #bytes > 0 or eod then return bytes, eod end
    end
  end

  local function choose_png_predictor(state, row)
    -- PNG's minimum sum of absolute (signed) differences heuristic.
    local best, best_score = 0, math.huge
    for tag = 0, 4 do
      local predict, score = png_predictors[tag], 0
      for i = 1, #row do
        local left = i - state.pixel_bytes
        local prediction = predict(left > 0 and string.byte(row, left) or 0, state.prior[i] or 0,
          state.prior[left] or 0)
        local difference = (string.byte(row, i) - prediction) % 256
        score = score + math.min(difference, 256 - difference)
      end
      if score < best_score then best, best_score = tag, score end
    end
    return best
  end

  local function append_png_row(state, out)
    local row = table.concat(state.pending_row)
    local tag = choose_png_predictor(state, row)
    state.png_function, state.column = png_predictors[tag], 1
    out[#out + 1] = string.char(tag)
    for i = 1, #row do
      out[#out + 1] = string.char(png_predict_byte(state, string.byte(row, i), true))
    end
    state.pending_row, state.pending_length = {}, 0
  end

  local function predict_encode(state, bytes, closing)
    local predictor, out = state.predictor, {}
    if predictor == 15 then
      local start = 1
      while start <= #bytes do
        local count = math.min(state.row_length - state.pending_length, #bytes - start + 1)
        local next_row = start + count
        local pending = state.pending_row
        pending[#pending + 1] = string.sub(bytes, start, next_row - 1)
        state.pending_length = state.pending_length + count
        if state.pending_length == state.row_length then append_png_row(state, out) end
        start = next_row
      end
      if closing and state.pending_length > 0 then append_png_row(state, out) end
    else
      for i = 1, #bytes do
        local byte = string.byte(bytes, i)
        if predictor == 2 then
          byte = tiff_predict_byte(state, byte, true)
        else
          if state.column == 0 then
            local tag = predictor - 10
            out[#out + 1] = string.char(tag)
            state.png_function, state.column = png_predictors[tag], 1
          end
          byte = png_predict_byte(state, byte, true)
        end
        out[#out + 1] = string.char(byte)
      end
    end
    return table.concat(out)
  end

  local function flate_encode(data, bytes, closing, flushing)
    local state = data.flate
    if state.predictor ~= 1 then bytes = predict_encode(state, bytes, closing) end
    local action = closing and "finish" or flushing and "flush" or "write"
    local result, err = flate_process(state.codec, bytes, action)
    if not result then return nil, err end
    return result, ""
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
    RunLengthDecode = run_length_decode, SubFileDecode = subfile_decode,
    LZWDecode = lzw_decode
  }
  local encoders = {
    ASCIIHexEncode = hex_encode, ASCII85Encode = ascii85_encode,
    RunLengthEncode = run_length_encode, NullEncode = function(_, bytes) return bytes, "" end
  }
  if flate_open then
    decoders.FlateDecode, encoders.FlateEncode = flate_decode, flate_encode
  end
  function streams.open(object, params, name, count, marker)
    local decode, encode = decoders[name], encoders[name]
    if not decode and not encode then return nil, "undefined" end
    local kind = vm.composite_kind(object)
    local procedure = vm.is_procedure and vm.is_procedure(object)
    if kind ~= "string" and kind ~= "file" and not procedure then return nil, "typecheck" end
    if procedure then
      if not vm.composite_can_execute(object) then return nil, "invalidaccess" end
    elseif (decode and not object.readable) or (encode and not object.writable) then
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
    local lzw
    if name == "LZWDecode" then
      local err
      lzw, err = lzw_parameters(params)
      if not lzw then return nil, err end
    end
    local flate
    if name == "FlateDecode" or name == "FlateEncode" then
      local err
      flate, err = flate_parameters(params, decode ~= nil)
      if not flate then return nil, err end
    end
    local file = vm.composite_new("file", 0)
    -- PLRM `filter`: allocation follows retained objects, not setglobal or
    -- the parameter dictionary.
    file.global = object.global and (marker == nil or marker.global)
    file.readable, file.writable = decode ~= nil, encode ~= nil
    local data = {object = object, autoclose = autoclose, length = 0, flate = flate,
      endpoint_file = kind == "file"}
    if decode then
      data.source_procedure = procedure
      data.callback_source = procedure or (data.endpoint_file and object.data.callback_source)
      data.decode, data.bytes, data.pos, data.source_pos = decode, "", 1, 1
      data.marker, data.remaining = marker, count
      data.lzw = lzw
    else
      data.target_procedure = procedure
      data.callback_target = procedure or (data.endpoint_file and object.data.callback_target)
      data.encode, data.pending, data.column, data.target_pos = encode, "", 0, 0
      data.recordsize = count
      data.remaining = count ~= 0 and count or nil
    end
    file.data = data
    return file
  end

  local function fill(data)
    if data.busy then return nil, "ioerror" end
    if data.pos <= #data.bytes then return true end
    if data.error then return nil, data.error end
    data.bytes, data.pos = "", 1
    if data.eod then return true end
    -- If the VM interrupts a live codec step, its cursor cannot be replayed.
    if data.flate then data.error = "ioerror" end
    data.busy = true
    local bytes, eod = data.decode(data)
    data.busy = nil
    if bytes and data.length + #bytes > vm.max_composite_length then
      bytes, eod = nil, "limitcheck"
    end
    if not bytes then
      -- Input already came from a shared cursor; retries must see the
      -- same failure rather than decoding from the middle of a packet.
      data.error = stream_error(eod)
      data.source_buffer = nil
      if data.flate then flate_process(data.flate.codec, "", "close") end
      return nil, eod
    end
    data.bytes, data.eod = bytes, eod
    if eod then data.source_buffer = nil end
    data.length = data.length + #bytes
    if data.flate then data.error = nil end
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
    -- Don't call guest code to look ahead after the requested read has
    -- completed. For passive sources, keep the existing eager EOD check.
    if data.pos > #data.bytes then
      if not data.eod and not data.callback_source then fill(data) end
      if data.eod and data.pos > #data.bytes then
        ok, err = streams.close(file)
        if not ok then return nil, err end
      end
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

  local function read_window(file)
    if not file.readable then return nil, "invalidaccess" end
    local data = file.data
    if data.closed then return nil end
    local ok, err = fill(data)
    if not ok then return nil, err end
    if data.eod and data.pos > #data.bytes then
      ok, err = streams.close(file)
      return nil, err
    end
    return data
  end

  function streams.peek_byte(file)
    local data, err = read_window(file)
    if not data then return nil, err end
    return string.byte(data.bytes, data.pos)
  end

  function streams.readline(file, count)
    local chunks, length = {}, 0
    while true do
      local data, err = read_window(file)
      if not data then
        if err then return nil, err end
        return table.concat(chunks), false
      end
      local newline = string.find(data.bytes, "[\r\n]", data.pos)
      local size = (newline or (#data.bytes + 1)) - data.pos
      if size > count - length then
        data.pos = data.pos + count - length
        return nil, "rangecheck"
      end

      local consumed, err = pull(file, size + (newline and 1 or 0))
      if not consumed then return nil, err end
      if newline then
        if string.byte(consumed, size + 1) == 13 then
          local next_byte, err = streams.peek_byte(file)
          if err then return nil, err end
          -- CRLF can span decoder packets. A different byte begins the next line.
          if next_byte == 10 then
            local lf, err = pull(file, 1)
            if not lf then return nil, err end
          end
        end
        chunks[#chunks + 1] = string.sub(consumed, 1, size)
        return table.concat(chunks), true
      end
      chunks[#chunks + 1], length = consumed, length + size
    end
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

  local function deliver(data, more)
    local buffer = data.target_buffer
    local chunk = buffer and vm.composite_view(buffer, 0, data.target_pos) or
                  vm.composite_new("string", 0)
    local next_buffer, err = call_endpoint(data, chunk, more)
    if not next_buffer then return nil, err end
    if more then data.target_buffer = next_buffer else data.target_buffer = nil end
    data.target_pos = 0
    return true
  end

  local function procedure_target(data, encoded, closing, flushing)
    local pos = 1
    while pos <= #encoded do
      local buffer = data.target_buffer
      if not buffer or data.target_pos == buffer.length then
        local ok, err = deliver(data, true)
        if not ok then return nil, err end
        buffer = data.target_buffer
      end
      local count = math.min(buffer.length - data.target_pos, #encoded - pos + 1)
      for i = 1, count do
        buffer.data[buffer.offset + data.target_pos + i] = string.byte(encoded, pos + i - 1)
      end
      data.target_pos, pos = data.target_pos + count, pos + count
    end
    if closing then return deliver(data, false) end
    if flushing and data.target_pos > 0 then return deliver(data, true) end
    return true
  end

  local function emit_to_target(data, bytes, closing, flushing)
    if data.target_procedure and not data.target_buffer and not (closing or flushing) then
      local ok, err = deliver(data, true)
      if not ok then return nil, err end
    end
    local encoded, pending, column, remaining = data.encode(data, data.pending .. bytes, closing, flushing)
    if not encoded then return nil, pending end
    local object = data.object
    if data.target_procedure then
      local ok, err = procedure_target(data, encoded, closing, flushing)
      if not ok then return nil, err end
    elseif data.endpoint_file then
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

  local function emit(data, bytes, closing, flushing)
    if data.busy then return nil, "ioerror" end
    if data.error then return nil, data.error end
    -- zlib and guest targets may have advanced even if the operation failed.
    local irreversible = data.flate or data.callback_target
    data.busy = true
    local ok, err = emit_to_target(data, bytes, closing, flushing)
    data.busy = nil
    if not ok then
      if irreversible then
        data.error = stream_error(err)
        data.target_buffer = nil
      end
      if data.flate then flate_process(data.flate.codec, "", "close") end
      return nil, err
    end
    data.length = data.length + #bytes
    return true
  end

  function streams.write(file, bytes)
    if not file.writable then return nil, "invalidaccess" end
    local data = file.data
    if data.closed or data.finished or data.busy then return nil, "ioerror" end
    if #bytes == 0 and not data.target_procedure then return true end
    if data.length + #bytes > vm.max_composite_length then return nil, "limitcheck" end
    local ok, err = emit(data, bytes, false, false)
    if not ok then return nil, err end
    return true
  end

  function streams.flush(file)
    local data = file.data
    if data.busy then return nil, "ioerror" end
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
    if data.endpoint_file then return streams.flush(data.object) end
    return true
  end

  -- Restore and collection do not execute guest target procedures (§3.13.1).
  function streams.discard(file)
    local data = file.data
    if data.flate then flate_process(data.flate.codec, "", "close") end
    data.closed, data.bytes, data.lzw, data.flate = true, nil, nil, nil
    data.source_buffer, data.target_buffer = nil, nil
  end

  function streams.close(file)
    local data = file.data
    if data.closed then return true end
    if data.busy then return nil, "ioerror" end
    if data.encode and not data.finished then
      local ok, err = emit(data, "", true, false)
      if not ok then return nil, err end
      -- Retry a failed target close without re-emitting this filter's EOD.
      data.finished = true
    end
    if data.autoclose and data.endpoint_file then
      data.busy = true
      local ok, err = streams.close(data.object)
      data.busy = nil
      if not ok then return nil, err end
    end
    streams.discard(file)
    return true
  end
  vm.streams = streams
end
return install
