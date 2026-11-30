local V = {}
V.__index = V
function V.new(x) return setmetatable({x = x}, V) end
function V.__add(a, b) return V.new(a.x + b.x) end
function V:get() return self.x end
local a = V.new(1) + V.new(2)
return a:get()
