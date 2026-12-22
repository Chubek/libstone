local tria = require("tria")

local function checked(result, err)
    if not result then
        error(("%d:%d %s"):format(err.line, err.column, err.message), 2)
    end
    return result
end

local grammar = checked(tria.compile([[
    point = '(' integer ',' integer ')';
    integer = '-'? [0-9]+;
]]))
local captures = checked(grammar:parse(arg[1] or "(12,-7)"))

local point = {}
local i = 2
while i < captures[1].next do
    point[#point + 1] = tonumber(captures[i].text)
    i = captures[i].next
end
print(("x=%d y=%d"):format(point[1], point[2]))
