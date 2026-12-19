-- Prepend Runtime/vm.lua and Runtime/streams.lua, each wrapped in an IIFE
-- assigned to new_vm and install_streams respectively, before running check.
local vm = new_vm(5)
install_streams(vm)
local buffer = vm.composite_new("string", 8)
local params = vm.dictionary_new(1)
assert(vm.dictionary_put(params, "CloseTarget", false))

local function success(args)
  vm.stack = args
  assert(op.apply(vm))
  assert(#vm.stack == 2 and vm.stack[1] == false)
  local file = vm.stack[2]
  assert(vm.composite_kind(file) == "file")
  return file
end

local function failure(args, expected)
  local original = {}
  for i = 1, #args do original[i] = args[i] end
  vm.stack = args
  local ok, err = op.apply(vm)
  assert(not ok and err == expected and #vm.stack == #original)
  for i = 1, #original do assert(vm.stack[i] == original[i]) end
end

local encode = success({false, buffer, params, 2, "RunLengthEncode"})
assert(encode.writable and not encode.readable)
assert(vm.streams.write(encode, "A"))
assert(vm.streams.write(encode, "AAAB"))
assert(vm.streams.close(encode))
assert(vm.streams.close(encode))
assert(vm.composite_bytes(vm.composite_view(buffer, 0, 7)) == "\255A\255A\0B\128")
local decode = success({false, buffer, "RunLengthDecode"})
assert(decode.readable and not decode.writable)
local bytes, pos = vm.streams.input(decode)
assert(bytes == "AAAAB" and pos == 1)

vm.currentglobal = true
assert(not success({false, buffer, 0, "RunLengthEncode"}).global)
local global_buffer = vm.composite_new("string", 1)
vm.currentglobal = false
assert(success({false, global_buffer, params, "NullEncode"}).global)
assert(success({false, global_buffer, params, "ASCIIHexDecode"}).global)
assert(success({false, global_buffer, "NullEncode"}).writable)

failure({"RunLengthEncode"}, "stackunderflow")
failure({buffer, "RunLengthEncode"}, "stackunderflow")
failure({params, 0, "RunLengthEncode"}, "stackunderflow")
failure({false, buffer, 1.0, "RunLengthEncode"}, "typecheck")
failure({false, buffer, -1, "RunLengthEncode"}, "rangecheck")
failure({false, buffer, 0, true}, "typecheck")
failure({false, buffer, "UnknownFilter"}, "undefined")
failure({false, "not a string object", 0, "RunLengthEncode"}, "typecheck")
failure({false, decode, 0, "RunLengthEncode"}, "invalidaccess")
failure({false, encode, "RunLengthDecode"}, "invalidaccess")
params.readable = false
failure({false, buffer, params, 0, "RunLengthEncode"}, "invalidaccess")
params.readable = true
assert(vm.dictionary_put(params, "CloseTarget", 1))
failure({false, buffer, params, 0, "RunLengthEncode"}, "typecheck")

local small = vm.composite_new("string", 2)
local short = success({false, small, 0, "RunLengthEncode"})
assert(vm.streams.write(short, "X"))
for attempt = 1, 2 do
  local ok, err = vm.streams.close(short)
  assert(not ok and err == "ioerror" and vm.composite_bytes(small) == "\0\0")
end

assert(vm.dictionary_put(params, "CloseTarget", true))
local downstream = success({false, small, 0, "RunLengthEncode"})
local upstream = success({false, downstream, params, 0, "RunLengthEncode"})
assert(vm.streams.write(upstream, "X"))
for attempt = 1, 2 do
  local ok, err = vm.streams.close(upstream)
  assert(not ok and err == "ioerror" and downstream.data.length == 3)
end

local null = success({false, small, "NullEncode"})
assert(vm.streams.write(null, "Y") and vm.composite_bytes(small) == "Y\0")
local ok, err = vm.streams.write(null, "YZ")
assert(not ok and err == "ioerror" and vm.composite_bytes(small) == "Y\0")
assert(vm.streams.write(null, "Z") and vm.composite_bytes(small) == "YZ")

vm.max_composite_length = 4
local bounded = success({false, buffer, 0, "RunLengthEncode"})
assert(vm.streams.write(bounded, "AAAA"))
ok, err = vm.streams.write(bounded, "B")
assert(not ok and err == "limitcheck")
assert(vm.streams.close(bounded))
assert(vm.composite_bytes(vm.composite_view(buffer, 0, 3)) == "\253A\128")
local bomb = success({false, buffer, "RunLengthDecode"})
-- Change the underlying buffer before the first read.
buffer.data[1] = 129
bytes, err = vm.streams.input(bomb)
assert(not bytes and err == "limitcheck")

vm.max_composite_length = 65535
local function str(text)
  local object = vm.composite_new("string", #text)
  for i = 1, #text do object.data[i] = string.byte(text, i) end
  return object
end
local marker = vm.composite_view(str(".abab."), 1, 4)
local source = str("abaxababtail")
local dict = vm.dictionary_new(3)
local subfile = success({false, source, 0, marker, "SubFileDecode"})
assert(subfile.readable and not subfile.writable)
assert(vm.streams.read(subfile, 1) == "a")
assert(vm.streams.read(subfile, 8) == "bax")
assert(subfile.data.closed and vm.streams.read(subfile, 1) == "")
assert(vm.dictionary_put(dict, "EODString", marker))
assert(vm.dictionary_put(dict, "EODCount", 1))
subfile = success({false, source, dict, "SubFileDecode"})
assert(vm.dictionary_put(dict, "EODCount", 0))
assert(vm.streams.input(subfile) == "abaxabab")

vm.currentglobal = true
local global_marker, global_source = str("abab"), str("Xabab")
assert(not success({false, global_source, 0, marker, "SubFileDecode"}).global)
assert(not success({false, source, 0, global_marker, "SubFileDecode"}).global)
assert(vm.dictionary_put(dict, "EODString", global_marker))
assert(success({false, global_source, dict, "SubFileDecode"}).global)
vm.currentglobal = false

failure({0, marker, "SubFileDecode"}, "stackunderflow")
failure({dict, 0, marker, "SubFileDecode"}, "stackunderflow")
failure({false, source, -1, marker, "SubFileDecode"}, "rangecheck")
failure({false, source, 1.0, marker, "SubFileDecode"}, "typecheck")
failure({false, source, 0, false, "SubFileDecode"}, "typecheck")
failure({false, source, 0, vm.composite_restrict(marker, "noaccess"), "SubFileDecode"},
        "invalidaccess")
failure({false, vm.composite_restrict(source, "noaccess"), 0, marker, "SubFileDecode"},
        "invalidaccess")
assert(vm.dictionary_put(dict, "CloseSource", 0))
failure({false, source, dict, "SubFileDecode"}, "typecheck")
assert(vm.dictionary_put(dict, "CloseSource", false))
assert(vm.dictionary_put(dict, "EODCount", false))
failure({false, source, dict, "SubFileDecode"}, "typecheck")
dict.readable = false
failure({false, source, dict, "SubFileDecode"}, "invalidaccess")

local malformed = success({false, str("4142!"), "ASCIIHexDecode"})
subfile = success({false, malformed, 0, marker, "SubFileDecode"})
assert(vm.streams.read(subfile, 2) == "AB")
for attempt = 1, 2 do
  local ok, err = vm.streams.read(subfile, 1)
  assert(not ok and err == "ioerror")
  ok, err = vm.streams.flush(subfile)
  assert(not ok and err == "ioerror")
end

local lzw_data = str("\0\128\11\96\80\34\12\14\2\0")
local lzw_source = vm.composite_view(lzw_data, 1, 8)
local lzw = success({false, lzw_source, "LZWDecode"})
assert(lzw.readable and not lzw.writable and lzw.data.object == lzw_source)
assert(vm.streams.read(lzw, 5) == "-----")
assert(vm.streams.read(lzw, 5) == "A---")
assert(lzw.data.closed and vm.streams.read(lzw, 1) == "")

local lzw_params = vm.dictionary_new(4)
assert(vm.dictionary_put(lzw_params, "LowBitFirst", true))
local low_data = str("\0\91\8\20\24\100\96\64")
lzw = success({false, low_data, lzw_params, "LZWDecode"})
assert(vm.dictionary_put(lzw_params, "LowBitFirst", false))
assert(vm.streams.input(lzw) == "-----A---")
failure({false, vm.composite_restrict(lzw_source, "noaccess"), "LZWDecode"}, "invalidaccess")
failure({lzw_params, "LZWDecode"}, "stackunderflow")
assert(vm.dictionary_put(lzw_params, "UnitLength", 2))
failure({false, lzw_source, lzw_params, "LZWDecode"}, "rangecheck")
assert(vm.dictionary_put(lzw_params, "UnitLength", 8))
assert(vm.dictionary_put(lzw_params, "Predictor", 15))
assert(vm.dictionary_put(lzw_params, "Columns", 1.0))
failure({false, lzw_source, lzw_params, "LZWDecode"}, "typecheck")

vm.max_composite_length = 4
lzw = success({false, lzw_source, "LZWDecode"})
for attempt = 1, 2 do
  local ok, err = vm.streams.read(lzw, 8)
  assert(not ok and err == "limitcheck")
end
vm.max_composite_length = 65535
lzw = success({false, str("\128\64\128"), "LZWDecode"})
for attempt = 1, 2 do
  local ok, err = vm.streams.read(lzw, 1)
  assert(not ok and err == "ioerror")
end

-- Cross the late 12-bit transition without scanning a long PostScript
-- fixture within the driver's per-submission budget.
local encoded, pending, bits = {}, 0, 0
local function pack(code, width)
  pending, bits = (pending << width) | code, bits + width
  while bits >= 8 do
    bits = bits - 8
    encoded[#encoded + 1] = string.char(pending >> bits)
    pending = pending & ((1 << bits) - 1)
  end
end
pack(256, 9)
for i = 0, 1791 do
  local width = 9
  if i >= 1791 then width = 12
  elseif i >= 767 then width = 11
  elseif i >= 255 then width = 10 end
  pack(65, width)
end
pack(256, 12)
pack(66, 9)
pack(257, 9)
if bits > 0 then pack(0, 8 - bits) end
local late = vm.dictionary_new(1)
assert(vm.dictionary_put(late, "EarlyChange", 0))
lzw = success({false, str(table.concat(encoded)), late, "LZWDecode"})
assert(vm.streams.read(lzw, 1794) == string.rep("A", 1792) .. "B")
return true
