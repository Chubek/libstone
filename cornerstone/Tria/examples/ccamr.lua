local tria = meta.load_library("tria")
local grammar = [[
setting = key '=' value;
key = [a-z]+;
value = [0-9]+;
]]
local input = "port=8080"
local captures = tria.parse(grammar, input)
assert(#captures == 3)
assert(captures[1].name == "setting" and captures[1].next == 4)

local function matched(node)
    return string.sub(input, node.begin + 1, node["end"])
end
assert(captures[2].name == "key" and matched(captures[2]) == "port")
local child = captures[captures[2].next]
assert(child.name == "value" and matched(child) == "8080")

local value = tria.parse(grammar, "8080", "value")[1]
assert(value.name == "value" and value.begin == 0 and value["end"] == 4)

local ok, message = pcall(tria.parse, grammar, "port=oops")
assert(not ok and string.find(message, "input at 1:6 (byte 5)", 1, true))
