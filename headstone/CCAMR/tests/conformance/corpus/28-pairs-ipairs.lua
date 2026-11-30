-- ccamr-sort-lines: 1
local t = {alpha = 1, beta = 2, gamma = 3}
local keys = {}
for k in pairs(t) do keys[#keys + 1] = k end
print(#keys)
for _, k in ipairs(keys) do print(k) end
local sum = 0
for k, v in pairs(t) do sum = sum + v end
print(sum)
local seq = {10, 20, 30}
local n = 0
for i, v in ipairs(seq) do n = n + 1 end
print(n, #seq)
local changed = {}
for i, v in ipairs({1, 2, 3}) do changed[i] = v * v end
print(table.concat(changed, " "))
local empty = 0
for _ in pairs({}) do empty = empty + 1 end
for _ in ipairs({}) do empty = empty + 1 end
print(empty)
