local backing = {3, 5}
local proxy = setmetatable({}, {
  __index = backing, __newindex = backing,
  __len = function(a, b) assert(a == b); return #backing end,
})
table.insert(proxy, 2, 4)
assert(table.concat(proxy, ",") == "3,4,5")
assert(table.remove(proxy, 2) == 4 and #backing == 2)
local no_length = setmetatable({}, {
  __index = backing, __len = function() error("unexpected length lookup") end,
})
assert(select(2, table.unpack(no_length, 1, 2)) == 5)
local wrapped = coroutine.wrap(function()
  local t = setmetatable({}, {
    __pairs = function() return coroutine.yield("iter") end,
    __lt = function() return coroutine.yield("compare") end,
    __newindex = function(_, k, v) coroutine.yield(k, v) end,
  })
  local iter = table.pack(pairs(t))
  assert(iter.n == 3 and iter[2] == 2 and iter[3] == nil)
  t.key = 42
  return t < {}
end)
assert(wrapped() == "iter")
local k, v = wrapped(next, 2)
assert(k == "key" and v == 42)
assert(wrapped() == "compare")
assert(wrapped("truthy") == true)

local guarded = setmetatable({}, {__metatable = "protected"})
assert(not pcall(setmetatable, guarded, nil))
assert(type(debug.getmetatable(guarded)) == "table")
assert(debug.setmetatable(guarded, nil) == guarded)
assert(getmetatable(guarded) == nil)

local co = coroutine.create(function() coroutine.yield(1, 2) end)
local returns = 0
debug.sethook(co, function(event)
  local info = debug.getinfo(2, "fr")
  if event == "return" and info.func == coroutine.yield then
    assert(info.ftransfer == 1 and info.ntransfer == 3)
    assert(select(2, debug.getlocal(2, 2)) == 7)
    returns = returns + 1
  end
end, "r")
assert(coroutine.resume(co))
assert(returns == 0)
assert(coroutine.resume(co, nil, 7, nil))
assert(returns == 1)

local close_trace = {}
local close_test = coroutine.wrap(function()
  local function guard(name)
    return setmetatable({}, {__close = function(_, err)
      assert(err == nil)
      close_trace[#close_trace + 1] = coroutine.yield(name)
    end})
  end
  local outer <close> = guard("outer")
  do local inner <close> = guard("inner") end
  local function values() return 1, nil, 3, nil end
  return values()
end)
assert(close_test() == "inner")
assert(close_test("first") == "outer")
local results = table.pack(close_test("second"))
assert(results.n == 4 and results[1] == 1 and results[3] == 3)
assert(table.concat(close_trace, ",") == "first,second")

local errors = {}
local ok, err, extra = xpcall(function()
  local guard <close> = setmetatable({}, {__close = function(_, message)
    assert(message == "handled:body")
    error("closer", 0)
  end})
  error("body", 0)
end, function(message)
  errors[#errors + 1] = message
  return "handled:" .. message, "discarded"
end)
assert(not ok and err == "handled:closer" and extra == nil)
assert(table.concat(errors, ",") == "body,closer")

local vars = {}
for i = 1, 150 do vars[i] = "v" .. i end
local names = table.concat(vars, ",")
local f = assert(load("local " .. names .. " = "
  .. string.rep("1,", 149) .. "1; return function() return "
  .. table.concat(vars, "+") .. " end"))()
assert(f() == 150 and type(string.dump(f)) == "string")
print("proxy, yield and dump OK")
