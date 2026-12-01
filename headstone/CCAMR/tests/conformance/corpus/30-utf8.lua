local s = "h\xc3\xa9llo"
print(utf8.len(s), #s)
print(utf8.char(104, 233, 108, 108, 111))
print(utf8.codepoint(s, 1, -1))
local sum = 0
local n = 0
for _, c in utf8.codes(s) do sum = sum + c; n = n + 1 end
print(n, sum)
print(utf8.offset(s, 2), utf8.offset(s, -1))
print(utf8.codepoint("\xf0\x9f\x98\x80"))
assert(select("#", utf8.codepoint("", 1, -1)) == 0)
assert(select("#", utf8.codepoint("a", 9, 1)) == 0)
local chars = {}
for char in string.gmatch("\0aé𐐷", utf8.charpattern) do chars[#chars + 1] = char end
assert(#chars == 4 and table.concat(chars) == "\0aé𐐷")
