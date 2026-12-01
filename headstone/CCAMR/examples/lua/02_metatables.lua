-- One metatable supplies methods, arithmetic, and display for a small value type.
local Vector = {}
Vector.__index = Vector

local function vector(x, y)
    return setmetatable({x = x, y = y}, Vector)
end

function Vector:dot(other)
    return self.x * other.x + self.y * other.y
end

function Vector.__add(a, b)
    return vector(a.x + b.x, a.y + b.y)
end

function Vector.__tostring(v)
    return string.format("(%d, %d)", v.x, v.y)
end

local sum = vector(1, 2) + vector(3, 5)
assert(sum:dot(vector(2, 1)) == 15)
assert(tostring(sum) == "(4, 7)")
return tostring(sum)
