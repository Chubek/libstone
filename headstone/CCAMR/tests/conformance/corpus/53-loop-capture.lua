local fns = {}
for i = 1, 3 do fns[i] = function() return i end end
print(fns[1](), fns[2](), fns[3]())
local whiles = {}
local n = 1
while n <= 3 do
  local k = n
  whiles[k] = function() return k end
  n = n + 1
end
print(whiles[1](), whiles[2](), whiles[3]())
