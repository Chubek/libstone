-- Upvalues retain state independently; varargs retain nil positions.
local function counter(start)
    local total = start
    return function(delta)
        total = total + delta
        return total
    end
end

local a, b = counter(10), counter(100)
assert(a(2) == 12 and a(5) == 17 and b(1) == 101)

local function capture(...)
    return select("#", ...), ...
end

local n, first, second, third = capture("left", nil, "right")
assert(n == 3 and first == "left" and second == nil and third == "right")
return n, first, second, third
