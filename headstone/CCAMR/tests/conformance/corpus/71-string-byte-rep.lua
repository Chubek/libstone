-- string.byte's default end is the raw start argument; empty+empty rep is "".
print(string.byte("hi", 0))
print(string.byte("hi", 3))
print(select("#", string.byte("AZ", 1, 2)), string.byte("AZ", 1, 2))
print(string.rep("", 10, "."))
print(string.rep("ab", 0, "-") == "")
local ok, err = pcall(string.rep, "aa", 1 << 30)
print(ok, err:find("too large") ~= nil)
