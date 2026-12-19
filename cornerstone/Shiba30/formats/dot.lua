local target = lshiba30.argument
if target ~= "graph" and target ~= "linear" then
    lshiba30.write(lshiba30.data .. "\n")
    return
end

-- Graphviz interprets backslashes in labels after parsing quoted strings.
-- Display control bytes visibly, and distinguish them from literal escapes.
local escapes = {
    ['"'] = '\\"',
    ["\\"] = "\\\\\\\\",
    ["\t"] = "\\\\t",
    ["\n"] = "\\\\n",
    ["\r"] = "\\\\r",
    ["\127"] = "\\\\x7F",
}
for byte = 0, 31 do
    local char = string.char(byte)
    if not escapes[char] then
        escapes[char] = string.format("\\\\x%02X", byte)
    end
end

local function label(text)
    return (string.gsub(text, '[%z\1-\31\127\\"]', escapes))
end

lshiba30.write("digraph ir {\n")
for id = 0, lshiba30.instruction_count() - 1 do
    local instruction = lshiba30.instruction(id)
    local origin = instruction.origin or "-"
    local title = id .. ": " .. label(instruction.op)
    if instruction.text ~= "" then
        title = title .. "\\n" .. label(instruction.text)
    end
    lshiba30.write('  i' .. id .. ' [label="' .. title .. '", origin="' .. origin .. '"];\n')
end
if target == "graph" then
    for index = 0, lshiba30.edge_count() - 1 do
        local edge = lshiba30.edge(index)
        lshiba30.write('  i' .. edge.from .. ' -> i' .. edge.to
            .. ' [label="' .. label(edge.relation) .. '"];\n')
    end
end
lshiba30.write("}\n")
