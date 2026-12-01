-- table.* sequence ops use luaL_len, so a non-integer __len is an error and a
-- numeric __len is the default last index for unpack/concat.
local t = setmetatable({}, {__len = function() return "abc" end})
local ok, err = pcall(table.insert, t, 1)
print(ok, err:find("object length is not an integer") ~= nil)
local u = setmetatable({10, 20, 30, 40}, {__len = function() return 2 end})
print(table.concat({table.unpack(u)}, ","))
print(table.concat(u, "-"))
table.insert(u, 99)
print(u[3], select("#", table.unpack(u)))
