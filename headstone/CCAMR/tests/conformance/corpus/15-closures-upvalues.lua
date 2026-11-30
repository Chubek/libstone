local function counter()
  local n = 0
  return function() n = n + 1; return n end
end
local c = counter()
local a = c()
local b = c()
local d = c()
print(a, b, d)
local function add(x) return function(y) return x + y end end
print(add(40)(2))
local x = 1
local function get() return x end
x = 99
print(get())
local function pair()
  local v = 0
  return function() v = v + 1; return v end, function() return v end
end
local inc, read = pair()
print(read())
inc()
print(read())
