local function inspect()
  local i = debug.getinfo(1, "n")
  return i.namewhat .. ":" .. i.name
end
local function invoke(parameter)
  local results = {parameter()}
  do local shadow = {field = parameter}; results[2] = shadow.field() end
  do local shadow = parameter; results[3] = shadow() end
  local receiver = { action = parameter }
  results[4] = receiver:action()
  table.insert(results, receiver:action())
  return table.concat(results, "/")
end
local restored = assert(load(string.dump(invoke)))
print(debug.getlocal(restored, 1), restored(inspect), invoke(inspect))
assert(debug.getlocal(load(string.dump(invoke, true)), 1) == nil)

local events, subject = {}, nil
subject = function(x) return x + 1 end
debug.sethook(function(event, line)
  if debug.getinfo(2, "f").func == subject then
    assert(debug.getinfo(1, "n").namewhat == "hook")
    events[#events + 1] = event
    assert((line ~= nil) == (event == "line"))
  end
end, "llrrcc")
assert(subject(40) == 41)
debug.sethook()
print(table.concat(events, ","))

local observed = {}
debug.sethook(function(event)
  local info = debug.getinfo(2, "fr")
  if info.func == select or info.func == subject then
    local values = {}
    for i = info.ftransfer, info.ftransfer + info.ntransfer - 1 do
      local _, value = debug.getlocal(2, i)
      values[#values+1] = value
    end
    observed[#observed + 1] = event .. ":" .. table.concat(values, "/")
  end
end, "cr")
select(2, 10, 20, 30)
subject(5)
debug.sethook()
print(table.concat(observed, ","))

local co = coroutine.create(function(x, ...)
  local n, v = debug.getlocal(1, -1)
  assert(n == "(vararg)" and v == "a")
  assert(debug.setlocal(1, -1, "b") == n)
  return x, ...
end)
local counter = 0
local function count(event)
  assert(event == "count")
  counter = counter + 1
  collectgarbage()
end
debug.sethook(co, count, "", 3)
local f, mask, interval = debug.gethook(co)
assert(f == count and mask == "" and interval == 3)
assert(debug.gethook() == nil)
print(coroutine.resume(co, 17, "a"))
assert(counter > 0)
debug.sethook(co)
print(select("#", debug.gethook(co)), debug.gethook(co))

local expected = {}
local failing = coroutine.create(subject)
debug.sethook(failing, function()
  debug.sethook()
  error(expected)
end, "l")
local ok, err = coroutine.resume(failing, 0)
assert(not ok and rawequal(err, expected))
assert(debug.gethook(failing) == nil)
local hooks = debug.getregistry()._HOOKKEY
local weak = setmetatable({}, {__mode = "v"})
do
  local function make()
    local thread = coroutine.create(subject)
    debug.sethook(thread, function() return thread end, "c")
    weak[1] = thread
  end
  make()
end
collectgarbage()
collectgarbage()
assert(getmetatable(hooks).__mode == "k" and weak[1] == nil)
