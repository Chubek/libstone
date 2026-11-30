local t = {3, 1, 2}
table.sort(t)
print(table.concat(t, ","))
table.insert(t, 4)
table.insert(t, 1, 9)
print(table.concat(t, ","))
print(table.remove(t), table.remove(t, 1), table.concat(t, ","))
print(table.unpack({10, 20, 30}))
print(table.unpack({10, 20, 30}, 2, 3))
local packed = table.pack("a", "b", "c")
print(packed.n, table.concat(packed, "-"))
local dst = {}
table.move({1, 2, 3}, 1, 3, 1, dst)
print(table.concat(dst, ","))
local dup = {1, 2, 3, 1, 2}
local seen, uniq = {}, {}
for _, v in ipairs(dup) do if not seen[v] then seen[v] = true; uniq[#uniq + 1] = v end end
print(table.concat(uniq, ","))
