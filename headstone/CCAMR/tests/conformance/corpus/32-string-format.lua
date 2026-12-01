print(string.format("%d %i", 42, -7))
print(string.format("%5d|%-5d|%05d", 42, 42, 42))
print(string.format("%.2f %.0f", 1.005, 2.5))
print(string.format("%q", 'a "quote" and \n newline'))
print(string.format("%s %s", true, nil))
print(string.format("%x %X %o", -1, 3054, 8))
print(string.format("%g %g", 1e20, 1e-7))
print(string.format("%.14g", 0.1 + 0.2))
print(string.format("%10.3s|", "abcdef"))
print(string.format("%+d", 9))

local function pointer(v) return string.format("%p", v) end
assert(pointer(nil) == "(null)" and pointer(false) == pointer(123))
assert(string.format("%8p|%-8p", 0.5, true) == "  (null)|(null)  ")
assert(string.format("%------8p", nil) == "(null)  ")
for _, bad in ipairs({"%0p", "%+p", "% p", "%#p", "%.1p"}) do
  assert(not pcall(string.format, bad, {}))
end
local t = setmetatable({}, {__tostring = function() error("unexpected tostring") end})
local f = function() end
local thread = coroutine.create(f)
assert(pointer(t) == pointer(t) and pointer(t) ~= pointer({}))
assert(pointer(f) == pointer(f) and pointer(thread) ~= pointer(f))
local short = string.rep("\0", 40)
assert(pointer(short) == pointer(string.rep("\0", 40)))
local long = string.rep("x", 41)
local copy = {long}
assert(pointer(long) == pointer(copy[1]) and pointer(long) ~= pointer(string.rep("x", 41)))
local kept, count = string.gsub(long, ".", function() return false end)
assert(count == 41 and pointer(kept) == pointer(long))
local rebuilt = string.gsub(long, ".", {x = "x"})
assert(rebuilt == long and pointer(rebuilt) ~= pointer(long))
