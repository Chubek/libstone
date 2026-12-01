-- Closure captures remain valid across explicit GC and a string-allocation
-- loop that can stop only after automatic GC removes a weak table entry.
local offset, calls = 0, {}
calls.count = 0
local function make_closures(delta)
    local closures = {}
    for i = 1, 1000 do
        local state = i
        closures[i] = function()
            state = state + delta
            calls.count = calls.count + 1
            return state + offset
        end
    end
    collectgarbage()
    assert(closures[1]() == 11 and closures[3]() == 13)
    return closures
end
local closures = make_closures(10)
local weak = setmetatable({{}}, {__mode = "kv"})
while weak[1] do
    local garbage = offset .. offset .. offset .. offset
    offset = offset + 1
end
assert(offset > 0)
assert(closures[1]() == 21 + offset)
assert(closures[2]() == 12 + offset)
collectgarbage()
assert(closures[3]() == 23 + offset and calls.count == 5)
print("closures survived GC")

-- A numeric display conversion alone must drive automatic finalization.
local finished = false
local u = setmetatable({}, {__gc = function() finished = true end})
local i = 0
repeat
    i = i + 1
    u = tostring(i)
until finished
assert(u == tostring(i))
