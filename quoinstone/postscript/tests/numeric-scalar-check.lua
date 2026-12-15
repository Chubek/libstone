-- Run once per numeric module with the CCAMR operator checker.
local cases = {
  abs = {-4, nil, 4}, neg = {4, nil, -4},
  ceiling = {4, nil, 4}, floor = {4, nil, 4},
  round = {4, nil, 4}, truncate = {4, nil, 4},
  cvi = {4, nil, 4}, cvr = {4, nil, 4},
  ln = {1, nil, 0}, log = {1, nil, 0}, sqrt = {4, nil, 2},
  sin = {0, nil, 0}, cos = {0, nil, 1},
  add = {6, 2, 8}, sub = {6, 2, 4}, mul = {6, 2, 12},
  div = {6, 2, 3}, idiv = {6, 2, 3}, mod = {6, 2, 0},
  exp = {2, 3, 8}, atan = {0, 1, 0},
}
local c = cases[op.name]
assert(c)
local function unwrap(x)
  if type(x) == "table" and x.wrapped then return x.value end
  return x
end
local function numeric(x)
  if type(x) ~= "number" then return nil, "typecheck" end
  return x
end
local function run(wrapped, service)
  local prefix = {}
  local a = wrapped and {wrapped = true, value = c[1]} or c[1]
  local b = c[2]
  if b ~= nil and wrapped then b = {wrapped = true, value = b} end
  local stack = {prefix, a}
  if b ~= nil then stack[3] = b end
  local vm = {stack = stack, numeric_operand = numeric}
  if service then vm.scalar_value = unwrap end
  assert(op.apply(vm))
  assert(#stack == 2 and stack[1] == prefix)
  assert(type(stack[2]) == "number" and stack[2] == c[3])
  if op.name == "cvr" then assert(math.type(stack[2]) == "float") end
end
run(false, false)
run(true, true)
local prefix, bad = {}, {wrapped = true, value = false}
local a = {wrapped = true, value = c[1]}
local stack = {prefix, a}
if c[2] ~= nil then stack[3] = bad else stack[2] = bad end
local vm = {stack = stack, scalar_value = unwrap, numeric_operand = numeric}
local ok, err = op.apply(vm)
assert(not ok and err == "typecheck" and stack[1] == prefix)
if c[2] ~= nil then assert(stack[2] == a and stack[3] == bad)
else assert(stack[2] == bad) end
local empty = {stack = {}, scalar_value = unwrap, numeric_operand = numeric}
ok, err = op.apply(empty)
assert(not ok and err == "stackunderflow" and #empty.stack == 0)
local invalid = {div = {1, 0}, idiv = {1, 0}, mod = {1, 0},
  exp = {0, -1}, atan = {0, 0}, ln = {0}, log = {0}, sqrt = {-1}}
local d = invalid[op.name]
if d then
  local first = {wrapped = true, value = d[1]}
  local second = d[2] ~= nil and {wrapped = true, value = d[2]} or nil
  stack = {prefix, first}
  if second then stack[3] = second end
  ok, err = op.apply({stack = stack, scalar_value = unwrap, numeric_operand = numeric})
  assert(not ok and err and stack[1] == prefix and stack[2] == first)
  if second then assert(stack[3] == second) end
end
return true
