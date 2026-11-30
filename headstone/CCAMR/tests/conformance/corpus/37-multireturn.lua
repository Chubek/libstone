local function three() return 1, 2, 3 end
local a, b, c, d = three()
print(a, b, c, d)
print(three())
print((three()))
print(three(), 10)
local t = {three()}
print(#t, t[1], t[3])
local t2 = {three(), 10}
print(#t2, t2[2])
local function id(x) return x end
print(id(three()))
local function vararg(...) return select("#", ...) end
print(vararg(three()))
print(vararg(three(), 4))
local x, y = 1
print(x, y, three())
