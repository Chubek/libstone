-- A metamethod that the interpreter invokes for a bytecode operation runs in
-- the caller's frame: it consumes no stack level, so debug.getinfo and error's
-- level argument number the frames exactly as Lua does. A metamethod invoked
-- from a C library function (tostring, string.gsub's replacement) does have
-- that C function above it. Level numbers are read directly in the metamethod
-- body: a helper call occupies a level of its own, and a helper call in tail
-- position would need tail-call lowering, which the lowerer does not emit.
local index = setmetatable({}, {__index = function(t, k)
  return debug.getinfo(2, 'S').what
end})
print('index', index.missing)

local add = setmetatable({}, {__add = function(a, b)
  return debug.getinfo(2, 'S').what
end})
print('add', add + add)

local eqseen
local eqmt = {__eq = function(a, b)
  eqseen = debug.getinfo(2, 'S').what
  return false
end}
local eqresult = setmetatable({}, eqmt) == setmetatable({}, eqmt)
print('eq', eqseen, eqresult)

local seen
local nt = setmetatable({}, {__newindex = function(t, k, v)
  seen = debug.getinfo(2, 'S').what
end})
nt.x = 1
print('newindex', seen)

local str = setmetatable({}, {__tostring = function(o)
  local self_what = debug.getinfo(1, 'S').what
  local caller_what = debug.getinfo(2, 'S').what
  return self_what .. '/' .. caller_what
end})
print('tostring', tostring(str))

local replaced = ('a'):gsub('a', function()
  local self_what = debug.getinfo(1, 'S').what
  local caller_what = debug.getinfo(2, 'S').what
  return self_what .. '/' .. caller_what
end)
print('gsub', replaced)

-- `error(value, level)` counts the same levels, so a level 2 inside a metamethod
-- invoked by bytecode names the chunk that performed the operation.
local function boom()
  local ok, err = pcall(function()
    local t = setmetatable({}, {__index = function() error('raised', 2) end})
    return t.k
  end)
  return ok, err
end
print('error level 2 in metamethod', boom())
