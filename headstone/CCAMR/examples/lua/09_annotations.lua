-- Run with --check-type to verify these annotations.
local function describe(n: Int64): String
    return tostring(n)
end

local format: Int64 -> String = describe
local optional: String | Nil = nil
local total: Int64 = 0
for i: Int64 = 1, 3 do
    total = total + i
end
optional = format(total * 7)
assert(optional == "42")
return optional
