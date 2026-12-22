-- Execution frames are private to the interpreter; PostScript objects remain
-- ordinary VM composites and retain their shared storage and access attributes.
-- PLRM Appendix F leaves indices 226–255 unassigned.
local system_names = {}
local function add_names(index, text)
  for word in string.gmatch(text, "%S+") do
    system_names[index], index = word, index + 1
  end
end
add_names(0, [[
abs add aload anchorsearch and arc arcn arct arcto array ashow astore awidthshow begin bind
bitshift ceiling charpath clear cleartomark clip clippath closepath concat concatmatrix copy
count counttomark currentcmykcolor currentdash currentdict currentfile currentfont currentgray
currentgstate currenthsbcolor currentlinecap currentlinejoin currentlinewidth currentmatrix
currentpoint currentrgbcolor currentshared curveto cvi cvlit cvn cvr cvrs cvs cvx def
defineusername dict div dtransform dup end eoclip eofill eoviewclip eq exch exec exit file
fill findfont flattenpath floor flush flushfile for forall ge get getinterval grestore gsave
gstate gt identmatrix idiv idtransform if ifelse image imagemask index ineofill infill
initviewclip inueofill inufill invertmatrix itransform known le length lineto load loop lt
makefont matrix maxlength mod moveto mul ne neg newpath not null or pathbbox pathforall pop
print printobject put putinterval rcurveto read readhexstring readline readstring rectclip
rectfill rectstroke rectviewclip repeat restore rlineto rmoveto roll rotate round save scale
scalefont search selectfont setbbox setcachedevice setcachedevice2 setcharwidth setcmykcolor
setdash setfont setgray setgstate sethsbcolor setlinecap setlinejoin setlinewidth setmatrix
setrgbcolor setshared shareddict show showpage stop stopped store string stringwidth stroke
strokepath sub systemdict token transform translate truncate type uappend ucache ueofill ufill
undef upath userdict ustroke viewclip viewclippath where widthshow write writehexstring
writeobject writestring wtranslation xor xshow xyshow yshow FontDirectory SharedFontDirectory
Courier Courier-Bold Courier-BoldOblique Courier-Oblique Helvetica Helvetica-Bold
Helvetica-BoldOblique Helvetica-Oblique Symbol Times-Bold Times-BoldItalic Times-Italic Times-Roman
execuserobject currentcolor currentcolorspace currentglobal execform filter findresource
globaldict makepattern setcolor setcolorspace setglobal setpagedevice setpattern
]])
add_names(256, [[
= == ISOLatin1Encoding StandardEncoding [ ] atan banddevice bytesavailable cachestatus
closefile colorimage condition copypage cos countdictstack countexecstack cshow
currentblackgeneration currentcacheparams currentcolorscreen currentcolortransfer
currentcontext currentflat currenthalftone currenthalftonephase currentmiterlimit
currentobjectformat currentpacking currentscreen currentstrokeadjust currenttransfer
currentundercolorremoval defaultmatrix definefont deletefile detach deviceinfo dictstack echo
erasepage errordict execstack executeonly exp false filenameforall fileposition fork
framedevice grestoreall handleerror initclip initgraphics initmatrix instroke inustroke join
kshow ln lock log mark monitor noaccess notify nulldevice packedarray quit rand rcheck
readonly realtime renamefile renderbands resetfile reversepath rootfont rrand run scheck
setblackgeneration setcachelimit setcacheparams setcolorscreen setcolortransfer
setfileposition setflat sethalftone sethalftonephase setmiterlimit setobjectformat setpacking
setscreen setstrokeadjust settransfer setucacheparams setundercolorremoval sin sqrt srand
stack status statusdict true ucachestatus undefinefont usertime ustrokepath version vmreclaim
vmstatus wait wcheck xcheck yield defineuserobject undefineuserobject UserObjects
cleardictstack A B C D E F G H I J K L M N O P Q R S T U V W X Y Z a b c d e f g h i j k l m n
o p q r s t u v w x y z setvmthreshold << >> currentcolorrendering currentdevparams
currentoverprint currentpagedevice currentsystemparams currentuserparams defineresource
findencoding gcheck glyphshow languagelevel product pstack resourceforall resourcestatus
revision serialnumber setcolorrendering setdevparams setoverprint setsystemparams
setuserparams startjob undefineresource GlobalFontDirectory ASCII85Decode ASCII85Encode
ASCIIHexDecode ASCIIHexEncode CCITTFaxDecode CCITTFaxEncode DCTDecode DCTEncode LZWDecode
LZWEncode NullEncode RunLengthDecode RunLengthEncode SubFileDecode CIEBasedA CIEBasedABC
DeviceCMYK DeviceGray DeviceRGB Indexed Pattern Separation CIEBasedDEF CIEBasedDEFG DeviceN
]])

local function install(vm, scan, step_limit)
  step_limit = step_limit or 4096
  vm.object_format = 1
  function vm.scan(source, pos)
    return scan(source, pos, vm.object_format ~= 0)
  end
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
  local function copy_string_bytes(data, text, first)
    -- Bound the temporary result list as string.byte returns one result per byte.
    for pos = first, #text, 256 do
      local last = math.min(pos + 255, #text)
      table.move({string.byte(text, pos, last)}, 1, last - pos + 1, pos - first + 1, data)
    end
  end
  local function string_object(text)
    if #text > vm.max_composite_length then return nil end
    local s = vm.composite_new("string", 0)
    copy_string_bytes(s.data, text, 1)
    s.length = #text
    return s
  end
  local function immediate_name(text)
    local d, index, err = vm.dictionary_find(text)
    if err then return nil, err end
    if not d then return nil, "undefined" end
    return d.data[index].value
  end
  local function binary_number(text, pos, width, endian, scale, native)
    if scale then
      local x = string.unpack(endian .. "i" .. width, text, pos)
      if scale == 0 then return x end
      return x / (2 ^ scale)
    end
    local x = string.unpack(native and "=f" or endian .. "f", text, pos)
    if x - x ~= 0 then return nil, "syntaxerror" end
    return x
  end
  local function binary_token(t)
    local code = string.byte(t.text, 1)
    local endian = t.little and "<" or ">"
    if code <= 140 then
      return binary_number(t.text, code == 137 and 3 or 2, t.width,
                           endian, t.scale, t.native)
    elseif code == 141 then
      local b = string.byte(t.text, 2)
      if b > 1 then return nil, "syntaxerror" end
      return b == 1
    elseif code <= 144 then
      local value = string_object(string.sub(t.text, code == 142 and 3 or 4))
      if not value then return nil, "limitcheck" end
      return value, nil, "string"
    elseif code <= 146 then
      local text = system_names[string.byte(t.text, 2)]
      if not text then return nil, "undefined" end
      return name(text, code == 146)
    end
    if t.count > vm.max_composite_length then return nil, "limitcheck" end
    local array = vm.composite_new("array", t.count)
    for i = 1, t.count do
      local value, err = binary_number(t.text, 5 + (i - 1) * t.width,
                                       t.width, endian, t.scale, t.native)
      if err then return nil, err end
      array.data[i] = value
    end
    return array
  end
  local function binary_sequence(t)
    if t.count > vm.max_composite_length then return nil, "limitcheck" end
    local text, base = t.text, t.header + 1
    local code = string.byte(text, 1)
    local endian = code % 2 == 0 and ">" or "<"
    local size = #text - t.header
    local array, strings = vm.composite_new("array", 0), vm.composite_new("string", 0)
    -- All offsets are relative to the object region. The first nonempty
    -- byte range referenced by a string or name ends the object region.
    -- Array and string views share backing stores, including overlapping ranges
    -- and forward/self references; decoding does not recurse through arrays.
    local offset, string_start, array_end = 0, size, t.count * 8
    local string_views, records = {}, ""
    local layout = endian .. "BBI2I4"
    while offset < string_start do
      if offset + 8 > string_start then return nil, "syntaxerror" end
      -- CCAMR's unpack copies its input. Limit each copy to a block of records.
      local pos = offset % 2048 + 1
      if pos == 1 then
        records = string.sub(text, base + offset, base + math.min(offset + 2048, string_start) - 1)
      end
      local attribute, reserved, length, bits = string.unpack(layout, records, pos)
      if reserved ~= 0 then return nil, "syntaxerror" end
      local kind, executable = attribute & 127, attribute >= 128
      local value, err
      if kind == 3 or kind == 6 or (kind == 5 and length ~= 0) then
        if (kind == 3 or kind == 6) and length == 65535 then
          value = system_names[bits]
          if not value then return nil, "undefined" end
        else
          if kind ~= 5 and (length == 0 or length >= 32768) then return nil, "syntaxerror" end
          if bits < offset + 8 or bits + length > size then return nil, "syntaxerror" end
          string_start = math.min(string_start, bits)
          if kind == 5 then
            if length > vm.max_composite_length then return nil, "limitcheck" end
            value = vm.composite_view(strings, bits, length)
            value.executable = executable
            string_views[#string_views + 1] = value
          else
            if length > vm.max_name_length then return nil, "limitcheck" end
            value = string.sub(text, base + bits, base + bits + length - 1)
          end
        end
        if kind == 3 then
          value = name(value, executable)
        elseif kind == 6 then
          value, err = immediate_name(value)
          if err then return nil, err end
          if not vm.composite_storable(array, value) then return nil, "invalidaccess" end
        end
      elseif kind == 5 or kind == 9 then
        if length > vm.max_composite_length then return nil, "limitcheck" end
        if length == 0 then bits = 0
        elseif bits % 8 ~= 0 or bits + length * 8 > size then return nil, "syntaxerror"
        else array_end = math.max(array_end, bits + length * 8) end
        if kind == 9 then
          value = vm.composite_view(array, bits // 8, length)
        else
          value = vm.composite_new("string", 0)
        end
        value.executable = executable
      else
        if kind ~= 2 and length ~= 0 then return nil, "syntaxerror" end
        if kind == 0 and bits == 0 then
          value = vm.null
        elseif kind == 1 then
          value = (bits ~ 0x80000000) - 0x80000000
        elseif kind == 2 and length <= 31 then
          value, err = binary_number(records, pos + 4, 4, endian,
                                     length ~= 0 and length or nil, code >= 130)
          if err then return nil, err end
        elseif kind == 4 and bits <= 1 then
          value = bits == 1
        elseif kind == 10 and bits == 0 then
          value = vm.mark
        else
          return nil, "syntaxerror"
        end
        value = vm.scalar_with_executable(value, executable)
      end
      array.data[offset // 8 + 1] = value
      if array_end > string_start then return nil, "syntaxerror" end
      offset = offset + 8
    end
    copy_string_bytes(strings.data, text, base + string_start)
    for i = 1, #string_views do
      local view = string_views[i]
      view.offset = view.offset - string_start
    end
    array.length, array.executable = t.count, true
    return array
  end
  function vm.encode_binary_object(object, tag)
    local format = vm.object_format
    if format == 0 then return nil, "undefined" end
    local endian = format % 2 == 1 and ">" or "<"
    local records, strings, active = {}, {}, {}
    local record_count, string_size = 1, 0
    local max_size = 1024 * 1024

    local function encode(o, index, depth)
      local value = vm.scalar_value(o)
      local kind = vm.composite_kind(o)
      local name_text = vm.name_text(o)
      local code, length, bits, bytes = 0, 0, 0, nil
      local executable = vm.scalar_executable(o)
      if value == vm.null then
        code = 0
      elseif value == vm.mark then
        code = 10
      elseif type(value) == "boolean" then
        code, bits = 4, value and 1 or 0
      elseif math.type(value) == "integer" then
        if value < -0x80000000 or value > 0x7fffffff then return nil, "rangecheck" end
        code, bits = 1, value & 0xffffffff
      elseif math.type(value) == "float" then
        if value - value ~= 0 or math.abs(value) > 0x1.fffffep127 then
          return nil, "rangecheck"
        end
        local real_format = format >= 3 and "=f" or endian .. "f"
        bytes = string.pack(real_format, value)
        code = 2
      elseif name_text then
        -- Zero-length names have no text encoding in PLRM 3.14.2.
        if #name_text == 0 or #name_text > 32767 then return nil, "rangecheck" end
        code, length, executable = 3, #name_text, vm.name_executable(o)
      elseif kind == "string" or kind == "array" then
        if not o.readable then return nil, "invalidaccess" end
        if o.length > 65535 then return nil, "limitcheck" end
        executable, length = o.executable, o.length
        if kind == "string" then
          code = 5
        else
          code = 9
          if depth >= 64 or active[o] then return nil, "limitcheck" end
          if length > 0 then
            local start = record_count
            bits, record_count = start * 8, start + length
            if record_count * 8 + string_size + 4 > max_size then return nil, "limitcheck" end
            active[o] = true
            for i = 1, length do
              local ok, err = encode(o.data[o.offset + i], start + i, depth + 1)
              if not ok then return nil, err end
            end
            active[o] = nil
          end
        end
      else
        return nil, "typecheck"
      end
      if (code == 3 or code == 5) and length ~= 0 then
        bits, string_size = string_size, string_size + length
        if record_count * 8 + string_size + 4 > max_size then return nil, "limitcheck" end
        strings[#strings + 1] = name_text or vm.composite_bytes(o)
      end
      records[index] = {code = code, attribute = executable and code + 128 or code,
                        length = length, bits = bits, bytes = bytes}
      return true
    end
    local ok, err = encode(object, 1, 0)
    if not ok then return nil, err end
    local record_bytes = record_count * 8
    local size = record_bytes + string_size + 4
    local header
    if size <= 65535 then
      header = string.pack(endian .. "BBI2", 127 + format, 1, size)
    else
      if size + 4 > max_size then return nil, "limitcheck" end
      header = string.pack(endian .. "BBI2I4", 127 + format, 0, 1, size + 4)
    end
    for i = 1, record_count do
      local r = records[i]
      if (r.code == 3 or r.code == 5) and r.length ~= 0 then r.bits = r.bits + record_bytes end
      records[i] = string.pack(endian .. "BBI2", r.attribute, i == 1 and tag or 0, r.length) ..
                   (r.bytes or string.pack(endian .. "I4", r.bits))
    end
    return header .. table.concat(records) .. table.concat(strings)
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
    local t, nextpos, err = vm.scan(source, pos)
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
        local close, after, e = vm.scan(source, p)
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
    if t.kind == "binary" then
      value, err, kind = binary_token(t)
      if err then return nil, t.start, err end
      kind = kind or "binary"
    elseif t.kind == "binary_sequence" then
      value, err = binary_sequence(t)
      if err then return nil, t.start, err end
      kind = t.kind
    elseif t.kind == "literal_name" then
      if #t.text - 1 > vm.max_name_length then return nil, t.start, "limitcheck" end
      value, kind = name(string.sub(t.text, 2), false), "literal_name"
    elseif t.kind == "immediate_name" then
      value, err = immediate_name(string.sub(t.text, 3))
      if err then return nil, t.start, err end
      kind = "immediate_name"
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
  -- The public stack contains PostScript objects, never the frame tables or
  -- the Lua callbacks for control operators. The latter have literal markers.
  local continuation = {
    loop = name("--loop--", false),
    stopped = name("--stopped--", false),
  }
  function vm.execution_object(index)
    local f = vm.execution[index]
    if f.kind == "procedure" or f.kind == "string" then
      local consumed = f.index - 1
      return vm.composite_view(f.value, consumed, f.value.length - consumed)
    elseif f.kind == "file" or f.kind == "object" then
      return f.value
    end
    return assert(continuation[f.kind], "unrecognized execution frame")
  end
  local execution_base, exit_base, callback_depth, steps = 0, 0, 0, 0
  function vm.reset_execution()
    vm.execution = {}
    vm.quit_requested = false
    execution_base, exit_base, callback_depth, steps = 0, 0, 0, 0
  end
  local function take_step()
    steps = steps + 1
    return steps <= step_limit
  end
  function vm.unwind(kind)
    local base = kind == "loop" and exit_base or execution_base
    for i = #vm.execution, base + 1, -1 do
      local f = vm.execution[i]
      if f.kind == kind then
        -- A stream callback must return through the suspended I/O before
        -- removing a caller's loop, so the stream can release its busy state.
        if i <= execution_base then return nil, "exit" end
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
      if not vm.composite_can_execute(o) then return nil, "invalidaccess" end
      vm.execution[#vm.execution + 1] = {kind = "file", value = o}
      return true
    end
    if kind == "string" and o.executable then
      if not vm.composite_can_execute(o) then return nil, "invalidaccess" end
      vm.execution[#vm.execution + 1] = {kind = "string", value = o,
        source = vm.composite_bytes(o), index = 1}
      return true
    end
    if force and vm.is_procedure(o) then
      if not vm.composite_can_execute(o) then return nil, "invalidaccess" end
      vm.execution[#vm.execution + 1] = {kind = "procedure", value = o, index = 1}
      return true
    end
    return push(o)
  end
  function vm.run(o, force)
    if not take_step() then return nil, "limitcheck" end
    local initial, initial_error = dispatch(o, force)
    if not initial then
      if initial_error == "quit" and vm.quit_requested then return true end
      if initial_error == "exit" then return vm.unwind("loop") end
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
        local value, nextpos, why, _, kind = read(f.source, f.index)
        if why then ok, err = nil, why
        elseif value == nil then vm.execution[n] = nil
        else
          f.index = nextpos
          ok, err = dispatch(value, kind == "binary_sequence")
        end
      elseif f.kind == "file" then
        local source, position = vm.streams.input(f.value, true)
        if not source then ok, err = nil, position
        else
          local value, nextpos, why, _, kind = vm.read_token(source, position)
          if why then ok, err = nil, why
          elseif value == nil then vm.execution[n] = nil
          else
            f.value.data.pos = nextpos
            ok, err = dispatch(value, kind == "binary_sequence")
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
      if not ok and err == "quit" and vm.quit_requested then return true end
      if not ok and err == "exit" then
        ok, err = vm.unwind("loop")
        if err == "exit" then return nil, err end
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
  function vm.call(o, stream)
    if not vm.is_procedure(o) then return nil, "typecheck" end
    local previous_base, previous_exit_base = execution_base, exit_base
    execution_base = #vm.execution
    if not stream then exit_base = execution_base end
    callback_depth = callback_depth + 1
    local ok, err = vm.run(o, true)
    for i = #vm.execution, execution_base + 1, -1 do vm.execution[i] = nil end
    execution_base, exit_base = previous_base, previous_exit_base
    callback_depth = callback_depth - 1
    if stream and vm.quit_requested then return nil, "quit" end
    return ok, err
  end
end
return install
