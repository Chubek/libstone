local marker = {}
local file = {kind = "file", readable = true, data = {pos = 1}}
local text = {kind = "string", readable = true, length = 3, data = {}}
local object = {}
local vm = {stack = {}, limit = 10}
vm.composite_kind = function(o) return type(o) == "table" and o.kind end
vm.composite_bytes = function(o) return "a  " end
vm.composite_view = function(o, start, length)
  return {data = o.data, start = start, length = length}
end
vm.streams = {input = function(o) return "  %x", o.data.pos end}
vm.read_token = function(source, pos)
  if source == "  %x" then return nil, 5 end
  return object, 3
end

local function fails(stack, limit, error)
  vm.stack, vm.limit = stack, limit
  local ok, why = op.apply(vm)
  assert(ok == nil and why == error)
end

fails({}, 10, "stackunderflow")
fails({marker, 1}, 10, "typecheck")
assert(vm.stack[1] == marker and vm.stack[2] == 1)
local unreadable = {kind = "file", readable = false, data = {pos = 1}}
fails({marker, unreadable}, 10, "invalidaccess")
assert(vm.stack[2] == unreadable and unreadable.data.pos == 1)
fails({marker, text}, 3, "stackoverflow")
assert(vm.stack[1] == marker and vm.stack[2] == text)
vm.stack, vm.limit = {marker, text}, 4
assert(op.apply(vm))
assert(vm.stack[1] == marker and vm.stack[2].data == text.data)
assert(vm.stack[2].start == 2 and vm.stack[2].length == 1)
assert(vm.stack[3] == object and vm.stack[4] == true)
vm.stack = {marker, file}
assert(op.apply(vm))
assert(vm.stack[1] == marker and vm.stack[2] == false and file.data.pos == 5)
return true
