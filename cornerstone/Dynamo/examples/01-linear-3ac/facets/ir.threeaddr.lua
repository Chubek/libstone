-- Illustrative control plane for a linear three-address IR.
-- {!dynamo.ir#linear:(threeaddr)}
-- {!dynamo.serialise#ast:(sexp,json,yaml)}

local typing = require("typing")

local Value = typing.NewTerm("ThreeAddr.Value", function(v)
    return type(v) == "table" and v.kind ~= nil
end)
local Reg = typing.NewTerm("ThreeAddr.Reg", function(v)
    return type(v) == "string" and v:match("^r[0-9]+$") ~= nil
end)

local ir = {
    name = "threeaddr",
    kind = "linear",
    operations = {
        { name = "const", operands = { "dst", "imm" }, result = Value },
        { name = "add",   operands = { "dst", "a", "b" }, result = Value },
        { name = "mul",   operands = { "dst", "a", "b" }, result = Value },
        { name = "ret",   operands = { "src" }, result = nil },
    },
    operands = { reg = Reg, imm = "sint<64>" },
    evaluation = "sequential",
    next = "pc + 1",
}

return ir
