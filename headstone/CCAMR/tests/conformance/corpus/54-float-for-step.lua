local out = {}
for i = 1, 2, 0.5 do out[#out + 1] = i end
print(table.concat(out, ","))
out = {}
for i = 0.0, 1.0, 0.25 do out[#out + 1] = i end
print(table.concat(out, ","))
