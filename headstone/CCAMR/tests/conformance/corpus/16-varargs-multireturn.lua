local function f(...) return ... end
print(f(1, 2, 3))
print(select('#', f(1, 2)))
local function g() return 1, 2, 3 end
print(g())
local a, b, c, d = g()
print(a, b, c, d)
print((g()))
local t = {g()}
print(#t, t[1], t[3])
local function h(...) local x, y = ...; return x, y end
print(h(7, 8))
print(select('#', 1, 2, 3, 4))
local function tail(...) return ... end
print(tail(5, 6))
