local target = lshiba30.argument
if target ~= "graph" and target ~= "linear" then
    lshiba30.write(lshiba30.data .. "\n")
    return
end

local escapes = {
    ["\\"] = "\\\\",
    ["\t"] = "\\t",
    ["\n"] = "\\n",
    ["\r"] = "\\r",
    ["\127"] = "\\x7F",
}
for byte = 0, 31 do
    local char = string.char(byte)
    if not escapes[char] then
        escapes[char] = string.format("\\x%02X", byte)
    end
end

local function field(text)
    return (string.gsub(text, "[%z\1-\31\127\\]", escapes))
end

lshiba30.write("id\torigin\top\ttext\n")
for id = 0, lshiba30.instruction_count() - 1 do
    local instruction = lshiba30.instruction(id)
    local origin = instruction.origin or "-"
    lshiba30.write(id .. "\t" .. origin .. "\t" .. field(instruction.op)
        .. "\t" .. field(instruction.text) .. "\n")
end
