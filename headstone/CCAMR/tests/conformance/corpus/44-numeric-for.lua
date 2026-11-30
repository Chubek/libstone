local out = {}
for i = 1, 5 do out[#out + 1] = i end
print(table.concat(out, ","))
out = {}
for i = 5, 1, -2 do out[#out + 1] = i end
print(table.concat(out, ","))
out = {}
for i = 1.5, 3 do out[#out + 1] = i end
print(table.concat(out, ","))
out = {}
for i = 1, 0 do out[#out + 1] = i end
print(#out)
out = {}
for i = 1, 3 do if i == 2 then break end; out[#out + 1] = i end
print(table.concat(out, ","))
