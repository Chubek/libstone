local s = 0
for i = 10, 1, -2 do s = s + i end
print(s)
local n = 0
repeat n = n + 1 until n >= 3
print(n)
local w = 0
while true do w = w + 1; if w == 4 then break end end
print(w)
local count = 0
for k in next, {a = 1} do count = count + 1 end
print(count)
