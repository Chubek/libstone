local hex = {}
for byte = 0, 255 do
    hex[string.char(byte)] = string.format("%02x", byte)
end

local encoded = string.gsub(lshiba30.data, ".", hex)
lshiba30.write(encoded)
lshiba30.write("\n")
