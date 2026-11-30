local s = string.pack("<i4I4d", -2, 4000000000, 1.5)
local a, b, c = string.unpack("<i4I4d", s)
return a + b, c, string.packsize("<i4i8")
