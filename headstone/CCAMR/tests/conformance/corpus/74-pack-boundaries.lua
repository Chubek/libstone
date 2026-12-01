local pack, size, unpack = string.pack, string.packsize, string.unpack
for _, endian in ipairs{"<", ">"} do
  for _, width in ipairs{8, 9, 16} do
    local fmt = endian .. "I" .. width
    local bytes = pack(fmt, -1)
    local padding = string.rep("\0", width - 8)
    local word = string.rep("\255", 8)
    print(bytes == (endian == "<" and word .. padding or padding .. word))
    print(unpack(fmt, bytes))
  end
end
print((pcall(pack, "I7", -1)))
local fmt = "B\0?"
print(size(fmt), pack(fmt, 65), unpack(fmt, "A"))
for _, fn in ipairs{pack, size, unpack} do
  local ok, err = pcall(fn, "X\0i", "")
  print(ok, err:find("invalid next option", 1, true) ~= nil)
end
local ok, err = pcall(unpack, "!8xXi8", "a")
print(ok, err:find("data string too short", 1, true) ~= nil)
print(unpack("!8xXi8", "12345678"))
print(size("c2147483639"), (pcall(size, "c2147483640")))
