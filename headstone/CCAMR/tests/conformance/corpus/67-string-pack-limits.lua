-- Lua 5.4 packsize overflow, native `!` alignment, and digit overflow in `c`.
print(string.packsize("!xXi16"))
local ok, err = pcall(string.packsize, string.rep("c268435456", 8))
print(ok, err:find("too large") ~= nil)
ok, err = pcall(string.packsize, "c1" .. string.rep("0", 40))
print(ok, err:find("invalid format") ~= nil)
print(string.packsize("c0"), #string.pack("c0", ""))
print(string.unpack("c1", "ab", 0))
