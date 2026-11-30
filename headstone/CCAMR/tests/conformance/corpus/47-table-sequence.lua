local t = {}
for i = 1, 5 do t[#t + 1] = i * i end
print(#t, table.concat(t, ","))
t[#t] = nil
print(#t, table.concat(t, ","))
table.insert(t, 2, 99)
print(#t, table.concat(t, ","))
local shifted = {}
table.move(t, 2, #t, 1, shifted)
print(#shifted, table.concat(shifted, ","))
local words = {"pear", "apple", "fig"}
print(table.concat(words, ","))
local nested = {{1}, {2}, {3}}
print(nested[2][1], #nested)
