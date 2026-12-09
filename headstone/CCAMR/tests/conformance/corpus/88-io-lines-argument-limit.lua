-- ccamr-profile: io
-- Lua 5.4 permits at most 250 read formats in a lines iterator.
local formats = {}
for i = 1, 250 do formats[i] = 1 end
print(type(io.lines(nil, table.unpack(formats))))
print(type(io.stdin:lines(table.unpack(formats))))
formats[251] = 1
local ok, err = pcall(io.lines, nil, table.unpack(formats))
print(ok, type(err) == "string" and err:find("too many arguments", 1, true) ~= nil)
ok, err = pcall(io.stdin.lines, io.stdin, table.unpack(formats))
print(ok, type(err) == "string" and err:find("too many arguments", 1, true) ~= nil)
