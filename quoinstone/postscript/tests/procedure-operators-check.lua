local vm = new(3)
local add = {name = "add", apply = function() return true end}
vm.register(add.name, add)

local function procedure(kind, ...)
  local items = {...}
  local p = vm.composite_new(kind, #items)
  p.executable = true
  for i = 1, #items do p.data[i] = items[i] end
  return p
end

local function apply(name, stack)
  vm.stack = stack
  return ops[name].apply(vm)
end

local ok, err = apply("bind", {})
assert(not ok and err == "stackunderflow")
local literal = vm.composite_new("array", 0)
local bad = {false, literal}
ok, err = apply("bind", bad)
assert(not ok and err == "typecheck" and #bad == 2 and bad[1] == false and bad[2] == literal)

local add_name = vm.name_new("add", true)
local missing = vm.name_new("missing", true)
local literal_name = vm.name_new("add", false)
local nested = procedure("array", add_name)
local packed = procedure("packedarray", nested, add_name)
local restricted = assert(vm.composite_restrict(packed, "noaccess"))
local readonly = assert(vm.composite_restrict(procedure("array", add_name, nested), "readonly"))
local backing = procedure("array", false, restricted, readonly, add_name, missing, literal_name, 7)
local view = vm.composite_view(backing, 1, 5)
local operands = {false, vm.mark, view}
assert(apply("bind", operands))
assert(#operands == 3 and operands[1] == false and operands[2] == vm.mark and operands[3] == view)
assert(view.writable and backing.data[1] == false and backing.data[7] == 7)
assert(backing.data[2] == restricted and not restricted.readable and packed.data[2] == add)
assert(backing.data[3] == readonly and readonly.data[1] == add_name)
assert(backing.data[4] == add and backing.data[5] == missing and backing.data[6] == literal_name)
assert(packed.data[1].data == nested.data and not packed.data[1].writable and nested.writable)
assert(nested.data[1] == add)

local skipped_child = procedure("array", add_name)
local skipped = assert(vm.composite_restrict(procedure("array", skipped_child), "executeonly"))
assert(apply("bind", {skipped}) and skipped_child.data[1] == add_name)
local cycle = procedure("array", vm.null, add_name)
cycle.data[1] = cycle
assert(apply("bind", {cycle}))
assert(cycle.writable and not cycle.data[1].writable and cycle.data[1].data == cycle.data)
assert(cycle.data[2] == add)

local literal_operator = vm.operator_literal(add)
assert(vm.dictionary_put(vm.userdict, "literal_operator", literal_operator))
local operator_alias = procedure("array", vm.name_new("literal_operator", true))
assert(apply("bind", {operator_alias}) and operator_alias.data[1] == literal_operator)

local leaf = procedure("packedarray", add_name)
local deep = leaf
for i = 1, 300 do deep = procedure("array", deep) end
assert(apply("bind", {deep}) and leaf.data[1] == add)

local wrapped = {false, vm.null}
assert(apply("currentpacking", wrapped))
assert(#wrapped == 3 and wrapped[1] == false and wrapped[2] == vm.null and wrapped[3] == false)
assert(apply("setpacking", {true}))
ok, err = apply("currentpacking", wrapped)
assert(not ok and err == "stackoverflow" and #wrapped == 3 and wrapped[3] == false and vm.packing)
assert(apply("currentpacking", {}) and vm.stack[1] == true)
assert(apply("setpacking", {false}))
assert(apply("currentpacking", {}) and vm.stack[1] == false)
return true
