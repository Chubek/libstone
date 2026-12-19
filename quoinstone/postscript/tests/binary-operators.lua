local vm = new(8)
install_execution(vm, scan)
install_streams(vm)
local s = vm.stack
local function fails(error, ...)
  local operands = {...}
  assert(#s == 0)
  for i = 1, #operands do s[i] = operands[i] end
  local ok, why = op.apply(vm)
  assert(ok == nil and why == error)
  assert(#s == #operands)
  for i = 1, #operands do assert(s[i] == operands[i]); s[i] = nil end
end

if op.name == "currentobjectformat" then
  vm.limit = 1
  fails("stackoverflow", false)
  vm.limit = 2
  s[1] = false
  assert(op.apply(vm) and #s == 2 and s[1] == false and s[2] == 1)
  s[2], vm.object_format = nil, 0
  assert(op.apply(vm) and #s == 2 and s[1] == false and s[2] == 0)
elseif op.name == "setobjectformat" then
  fails("stackunderflow")
  fails("typecheck", false, 1.0)
  fails("rangecheck", false, -1)
  fails("rangecheck", false, 5)
  assert(vm.object_format == 1)
  s[1] = false
  for format = 0, 4 do
    s[2] = vm.scalar_with_executable(format, true)
    assert(op.apply(vm) and #s == 1 and s[1] == false and vm.object_format == format)
  end
else
  local sink = vm.composite_new("string", 30)
  local out = assert(vm.streams.open(sink, nil, "NullEncode"))
  local input = assert(vm.streams.open(sink, nil, "ASCIIHexDecode"))
  local string = vm.composite_new("string", 1)
  local packed = vm.composite_new("packedarray", 0)
  local cycle = vm.composite_new("array", 1)
  cycle.data[1] = cycle
  fails("stackunderflow", false, out)
  fails("typecheck", false, false, 1, 0)
  fails("typecheck", false, out, 1, 0.0)
  fails("typecheck", false, out, packed, 0)
  fails("rangecheck", false, out, 1, 256)
  fails("rangecheck", false, out, 0x80000000, 0)
  fails("invalidaccess", false, input, 1, 0)
  fails("invalidaccess", false, out, vm.composite_restrict(string, "executeonly"), 0)
  fails("limitcheck", false, out, cycle, 0)
  vm.object_format = 0
  fails("undefined", false, out, 1, 0)
  vm.object_format = 1
  assert(out.data.length == 0)

  s[1], s[2], s[3], s[4] = false, out, false, 77
  assert(op.apply(vm) and #s == 1 and s[1] == false and out.data.length == 12)
  s[1] = nil
  assert(vm.streams.close(out))
  assert(vm.composite_bytes(sink):sub(1, 12) == "\128\1\0\12\4M\0\0\0\0\0\0")
  fails("ioerror", false, out, 1, 0)
end
return true
