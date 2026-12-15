local vm = {stack = {}, graphics = {current = {ctm = {2, 1, 3, 4, 10, 20}}}}
function vm.composite_kind(a) if type(a) == "table" then return a.kind end end
local function close(a, b) return math.abs(a - b) < 1e-9 end
local function matrix()
  return {kind="array", readable=false, writable=true, offset=1, length=6,
          data={false, false, false, false, false, false, false, false}}
end
local ok, err = op.apply(vm)
assert(not ok and err == "stackunderflow")
local m = matrix()
if rotation then vm.stack = {false, 90, m}
else vm.stack = {false, 2, 3, m} end
assert(op.apply(vm) and #vm.stack == 2 and vm.stack[1] == false and vm.stack[2] == m)
for i = 1, 6 do assert(close(m.data[i + 1], expected_matrix[i])) end
assert(m.data[1] == false and m.data[8] == false)
assert(vm.graphics.current.ctm[1] == 2 and vm.graphics.current.ctm[5] == 10)
if rotation then vm.stack = {false, 90}
else vm.stack = {false, 2, 3} end
assert(op.apply(vm) and #vm.stack == 1 and vm.stack[1] == false)
for i = 1, 6 do assert(close(vm.graphics.current.ctm[i], expected_ctm[i])) end
if rotation then vm.stack = {false, 90, m}
else vm.stack = {false, 2, 3, m} end
m.writable = false
ok, err = op.apply(vm)
assert(not ok and err == "invalidaccess" and vm.stack[#vm.stack] == m)
m.writable, m.length = true, 5
ok, err = op.apply(vm)
assert(not ok and err == "rangecheck" and vm.stack[#vm.stack] == m)
m.kind, m.length = "packedarray", 6
ok, err = op.apply(vm)
assert(not ok and err == "typecheck" and vm.stack[#vm.stack] == m)
if rotation then vm.stack = {false}
else vm.stack = {false, 1} end
ok, err = op.apply(vm)
assert(not ok and err == "typecheck")
return true
