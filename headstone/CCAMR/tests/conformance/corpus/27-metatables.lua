local V = {}
V.__index = V
function V.new(x, y) return setmetatable({x = x, y = y}, V) end
function V.__add(a, b) return V.new(a.x + b.x, a.y + b.y) end
function V.__eq(a, b) return a.x == b.x and a.y == b.y end
function V.__lt(a, b) return a.x < b.x end
function V.__le(a, b) return a.x <= b.x end
function V:sum() return self.x + self.y end
local a = V.new(1, 2)
local b = V.new(3, 4)
local c = a + b
print(c.x, c.y, a == V.new(1, 2), a == b, a < b, a <= b)
print(a:sum())
local log = {}
local proxy = setmetatable({}, {
  __index = function(_, k) log[#log + 1] = "get:" .. k; return k .. "!" end,
  __newindex = function(t, k, v) rawset(t, k, v * 2) end,
})
print(proxy.foo)
proxy.n = 21
print(rawget(proxy, "n"), #log)
local callable = setmetatable({}, {__call = function(self, x) return x + 1 end})
print(callable(41))
local sized = setmetatable({}, {__len = function() return 7 end})
print(#sized)
