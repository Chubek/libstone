local x, y = 10, 20
local function left() return x end
local function right() return y end

local name, value = debug.getupvalue(left, 1)
assert(name == "x" and value == 10)
assert(debug.setupvalue(left, 1, nil) == "x" and x == nil)
assert(debug.setupvalue(left, "1", 10) == "x" and left() == 10)
assert(select("#", debug.getupvalue(left, 2)) == 0)
assert(select("#", debug.setupvalue(left, 2, 1)) == 0)
assert(select("#", debug.upvalueid(left, 2)) == 1 and debug.upvalueid(left, 2) == nil)
assert(not pcall(debug.setupvalue, left, 1))
assert(not pcall(debug.getupvalue, {}, 1))
assert(not pcall(debug.upvaluejoin, left, 1, print, 1))

local xid, yid = debug.upvalueid(left, 1), debug.upvalueid(right, 1)
assert(type(xid) == "userdata" and xid ~= yid)
local identities = setmetatable({[xid] = true}, {__mode = "k"})
collectgarbage()
assert(identities[debug.upvalueid(left, 1)])

local function change()
  local prior = x
  assert(select("#", debug.upvaluejoin(change, 1, right, 1)) == 0)
  local function child() return x end
  return prior, x, child
end
local before, after, child = change()
assert(before == 10 and after == 20 and left() == 10)
assert(debug.upvalueid(child, 1) == yid)
assert(debug.setupvalue(child, 1, {}) == "x")
collectgarbage()
assert(child() == y and right() == y and type(y) == "table")

local function parked()
  local prior = x
  coroutine.yield(prior)
  return x
end
local thread = coroutine.create(parked)
local ok, first = coroutine.resume(thread)
assert(ok and first == 10)
debug.upvaluejoin(parked, 1, right, 1)
local finished, resumed = coroutine.resume(thread)
assert(finished and resumed == y)

assert(select("#", string.gmatch("x", ".")) == 1)
local a, b = string.gmatch("ab", "."), string.gmatch("xy", ".")
assert(a ~= b and debug.upvalueid(a, 1) ~= debug.upvalueid(b, 1))
assert(debug.getupvalue(a, 1) == "")
assert(a() == "a" and b() == "x" and a() == "b" and b() == "y" and not a() and not b())
assert(string.gmatch("abc", ".", -2)() == "b")
assert(string.gmatch("", "", 1)() == "" and string.gmatch("", "", 2)() == nil)
print("debug upvalues: OK")
