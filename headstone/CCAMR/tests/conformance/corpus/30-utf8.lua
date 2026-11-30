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
