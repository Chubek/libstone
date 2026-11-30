local obj = {value = 10}
function obj:get() return self.value end
print(obj:get())
local function fact(n, acc)
  if n <= 1 then return acc end
  return fact(n - 1, n * acc)
end
print(fact(5, 1))
