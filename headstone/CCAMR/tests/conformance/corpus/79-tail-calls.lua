local function recurse(self, n, ...)
  if n == 0 then
    assert(debug.getinfo(1, "t").istailcall)
    assert(debug.getinfo(8) == nil)
    return ...
  end
  return self:step(n - 1, ...)
end
for _, step in ipairs{recurse, assert(load(string.dump(recurse)))} do
  local r = table.pack(step({step = step}, 5000, "a", nil, "c", nil))
  assert(r.n == 4 and r[1] == "a" and r[3] == "c")
end

local function info() return debug.getinfo(1, "t").istailcall end
local function tail() return info() end
local function adjusted() return (info()) end
local events = {}
debug.sethook(function(event)
  local f = debug.getinfo(2, "f").func
  if f == tail or f == info then events[#events + 1] = event end
end, "cr")
assert(tail())
debug.sethook()
assert(table.concat(events, ",") == "call,tail call,return")
assert(not adjusted())

local closed
local function capture(x)
  local function read() return x end
  return (function() return read end)()
end
assert(capture(17)() == 17)
local function guarded(f)
  local guard <close> = setmetatable({}, {__close = function(_, err)
    closed = err or true
  end})
  return f()
end
local function body()
  assert(not closed and not debug.getinfo(1, "t").istailcall)
  return 1, nil, 3
end
local a, b, c = guarded(body)
assert(closed and a == 1 and b == nil and c == 3)
local marker = {}
assert(not pcall(guarded, function() error(marker) end) and closed == marker)
closed = false
local function from_loop()
  local guard = setmetatable({}, {__close = function() closed = true end})
  for _ in function() return true end, nil, nil, guard do
    return body()
  end
end
assert(select("#", from_loop()) == 3 and closed)
local co = coroutine.create(function() return coroutine.yield("pause") end)
assert(select(2, coroutine.resume(co)) == "pause")
local results = table.pack(coroutine.resume(co, nil, 9, nil))
assert(results.n == 4 and results[1] and results[3] == 9)
local wrapped = coroutine.wrap(function()
  return xpcall(pcall, tostring, function()
    coroutine.yield()
    error(marker)
  end)
end)
wrapped()
local outer, inner, err = wrapped()
assert(outer and not inner and err == marker)
print("tail calls OK")
