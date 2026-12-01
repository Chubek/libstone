local names = {}
for key, value in ("mode=fast retries=3"):gmatch("(%w+)=(%w+)") do
    names[key] = value
end
assert(names.mode == "fast" and tonumber(names.retries) == 3)

local packet = string.pack("<I2I4", 7, 42)
local version, payload, next_byte = string.unpack("<I2I4", packet)
assert(version == 7 and payload == 42 and next_byte == #packet + 1)

local codepoints = {}
for _, codepoint in utf8.codes("Aλ") do
    codepoints[#codepoints + 1] = codepoint
end
assert(#codepoints == 2 and codepoints[2] == 0x03BB)
return payload
