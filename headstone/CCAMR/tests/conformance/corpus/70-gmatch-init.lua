-- string.gmatch's optional init uses posrelatI, including empty matches at end.
local s = 0
for k in string.gmatch("10 20 30", "%d+", 3) do s = s + tonumber(k) end
print(s)
s = 0
for k in string.gmatch("11 21 31", "%d+", -4) do s = s + tonumber(k) end
print(s)
s = 0
for _ in string.gmatch("11 21 31", "%w*", 9) do s = s + 1 end
print(s)
s = 0
for _ in string.gmatch("11 21 31", "%w*", 10) do s = s + 1 end
print(s)
local n = 0
for _ in string.gmatch("abcde", "()") do n = n + 1 end
print(n)
