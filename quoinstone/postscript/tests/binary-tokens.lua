local vm = new(100)
install_execution(vm, scan)
numeric.install(vm, scan)
local function bytes(...)
  return string.char(...)
end
local function number(source, expected, integer)
  local value, pos, err, _, kind = vm.read_token(source .. " ", 1)
  assert(not err and value == expected and pos == #source + 1 and kind == "binary")
  assert(math.type(value) == (integer and "integer" or "float"))
end
number(bytes(132, 255, 255, 255, 254), -2, true)
number(bytes(133, 0, 0, 0, 128), -2147483648, true)
number(bytes(134, 128, 0), -32768, true)
number(bytes(135, 255, 127), 32767, true)
number(bytes(136, 128), -128, true)
number(bytes(137, 0, 0, 0, 0, 42), 42, true)
number(bytes(137, 33, 255, 253), -1.5, false)
number(bytes(137, 161, 3, 0), 1.5, false)
local value, pos, err = vm.read_token(bytes(141, 0) .. " ", 1)
assert(value == false and pos == 3 and not err)
value, pos, err = vm.read_token(bytes(141, 1), 1)
assert(value == true and pos == 3 and not err)
for _, s in ipairs({bytes(142, 3, 0, 128, 41), bytes(143, 0, 3, 0, 128, 41),
                    bytes(144, 3, 0, 0, 128, 41)}) do
  value, pos, err = vm.read_token(s .. " ", 1)
  assert(not err and pos == #s + 1 and vm.composite_bytes(value) == bytes(0, 128, 41))
end
local source = "12" .. bytes(136, 7) .. "/x" .. bytes(136, 8)
value, pos = vm.read_token(source, 1)
assert(value == 12 and pos == 3)
value, pos = vm.read_token(source, pos)
assert(value == 7 and pos == 5)
value, pos = vm.read_token(source, pos)
assert(vm.name_text(value) == "x" and pos == 7)
value, pos = vm.read_token(source, pos)
assert(value == 8 and pos == #source + 1)
for _, s in ipairs({bytes(132, 0), bytes(137), bytes(137, 48, 0, 0),
                    bytes(142, 2, 0), bytes(143, 0), bytes(141, 2),
                    bytes(150)}) do
  value, pos, err = vm.read_token(s, 1)
  assert(value == nil and pos == 1 and err == "syntaxerror")
end
value = vm.read_token("(" .. bytes(136) .. ")", 1)
assert(vm.composite_bytes(value) == bytes(136))
local program = bytes(136, 255, 141, 0, 142, 1, 120)
local executable = vm.composite_new("string", #program)
for i = 1, #program do executable.data[i] = string.byte(program, i) end
executable.executable = true
assert(vm.run(executable))
assert(vm.stack[1] == -1 and vm.stack[2] == false
       and vm.composite_bytes(vm.stack[3]) == "x")
return true
