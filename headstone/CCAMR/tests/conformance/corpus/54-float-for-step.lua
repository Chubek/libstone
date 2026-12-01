local out = {}
for i = 1, 2, 0.5 do out[#out + 1] = i end
print(table.concat(out, ","))
out = {}
for i = 0.0, 1.0, 0.25 do out[#out + 1] = i end
print(table.concat(out, ","))

local function show(first, last, step)
    local values = {}
    for i = first, last, step do
        values[#values + 1] = math.type(i) .. ":" .. i
        -- Allow a bounded sample of ranges that span the whole integer domain.
        if #values == 3 then break end
    end
    print(table.concat(values, ","))
end

show(1, "2.9", 1)
show(3, "1.1", -1)
show(" 0x2 ", 4, 1)
show(2, 4, "0x1")
show(3, 1, -0.5)
show(4, 1, 0.5)

local lo, hi = math.mininteger, math.maxinteger
show(hi - 1, hi, 1)
show(hi - 1, hi, 2)
show(lo + 1, lo, -1)
show(lo + 1, lo, -2)
show(hi, lo, lo)
show(lo, hi, 1)
show(hi, lo, -1)
show(hi, 2.0 ^ 63, 1)
show(hi, 2.0 ^ 63, -1)
show(lo, -1e100, -1)
show(lo, -1e100, 1)
show(hi, math.huge, 1)
show(lo, -math.huge, -1)
show(0.0, 4.0, math.huge)

local nan = 0.0 / 0.0
show(3, nan, 1)
show(lo, nan, -1)
show(3, nan, 1.0)
show(3, 1, nan)
local n = 0
for i = nan, 1, 1 do
    assert(i ~= i)
    n = n + 1
end
print(n)

local order = ""
local function arg(name, value)
    order = order .. name
    return value, 100
end
for i = arg("i", 1), arg("l", 2), arg("s", 1) do
    order = order .. i
    i = 99
end
print(order)

local function bad(first, last, step)
    local ok, err = pcall(function() for _ = first, last, step do end end)
    assert(not ok)
    print(err:match(":[0-9]+: (.*)") or err)
end
bad(2, 1, 0)
bad(2, 1, -0.0)
bad(2, 1, "0")
bad(1, false, 0)  -- integer zero step takes precedence over the invalid limit
bad(nil, false, {})  -- float path validates limit, then step, then initial value
bad(nil, 1, {})
bad(false, 1, 0)
bad(1, "oops", -1)
bad(setmetatable({}, {__name = "custom"}), 1, 1)

local loop = assert(load("for i = 1, 2, 0\n  do end", "=loop"))
local ok, err = pcall(loop)
print(ok, err)
