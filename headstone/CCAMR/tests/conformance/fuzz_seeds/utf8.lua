local s = "h\xc3\xa9llo \xf0\x9f\x98\x80"
local n = 0
for _, c in utf8.codes(s) do n = n + c end
return n, utf8.len(s)
