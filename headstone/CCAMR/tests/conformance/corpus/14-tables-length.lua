local t = {10, 20, 30}
print(#t, t[1], t[3])
t[4] = 40
print(#t)
local m = {x = 1, y = 2}
print(m.x, m.y, m.z)
local nested = {a = {b = 5}}
print(nested.a.b)
print(#"", #{}, #{1, 2, 3})
