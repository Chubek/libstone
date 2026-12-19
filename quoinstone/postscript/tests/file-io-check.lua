-- Prepend the same new_vm/install_streams wrappers as for filter-check.lua.
local vm = new_vm(4)
install_streams(vm)
local function buffer(text)
  local object = vm.composite_new("string", #text)
  for i = 1, #text do object.data[i] = string.byte(text, i) end
  return object
end
local function fails(err, ...)
  local args = {...}
  vm.stack = {...}
  local ok, why = op.apply(vm)
  assert(not ok and why == err and #vm.stack == #args)
  for i = 1, #args do assert(vm.stack[i] == args[i]) end
end
local source = assert(vm.streams.open(buffer("00418042>"), nil, "ASCIIHexDecode"))
local params = vm.dictionary_new(1)
assert(vm.dictionary_put(params, "CloseSource", true))
local file = assert(vm.streams.open(source, params, "RunLengthDecode"))
fails("stackunderflow")
if op.name == "readstring" then
  local target = buffer("!?")
  fails("stackunderflow", false)
  fails("typecheck", false, file, false)
  fails("rangecheck", false, file, buffer(""))
  fails("invalidaccess", false, file, vm.composite_restrict(target, "readonly"))
  assert(not file.data.closed and not source.data.closed)
  vm.stack = {false, file, target}
  vm.limit = 3
  assert(op.apply(vm))
  assert(#vm.stack == 3 and vm.stack[1] == false and vm.stack[3] == false)
  assert(vm.stack[2].data == target.data and vm.composite_bytes(vm.stack[2]) == "A")
  assert(vm.composite_bytes(target) == "A?")
  assert(file.data.closed and source.data.closed)
else
  fails("typecheck", false, false)
  vm.stack = {false, file}
  assert(op.apply(vm) and #vm.stack == 1 and vm.stack[1] == false)
  assert(file.data.closed and source.data.closed)
  local sink = buffer("\0\0")
  local output = assert(vm.streams.open(sink, nil, "ASCIIHexEncode"))
  assert(vm.streams.write(output, "A"))
  vm.stack = {false, output}
  assert(op.apply(vm) and #vm.stack == 1 and vm.stack[1] == false)
  assert(vm.composite_bytes(sink) == "41" and not output.data.closed)
  local malformed = assert(vm.streams.open(buffer("!"), nil, "ASCIIHexDecode"))
  fails("ioerror", false, malformed)
  fails("ioerror", false, malformed)
end
return true
