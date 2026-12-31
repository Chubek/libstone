-- Netstrings: decimal byte count, colon, payload, comma.
local action = extens1bl("skemata.action")
if action == "generate" then
    error("netstring does not provide code generation")
end

local input = extens1bl("skemata.input")
if action == "serialize" then
    return tostring(#input) .. ":" .. input .. ","
end

local size, first = string.match(input, "^([0-9]+):()")
if not size or (#size > 1 and string.sub(size, 1, 1) == "0") then
    error("invalid netstring length field")
end

if tonumber(size) ~= #input - first or string.sub(input, -1) ~= "," then
    error("netstring length or terminator does not match the payload")
end

if action == "validate" then
    return ""
end
return string.sub(input, first, -2)
