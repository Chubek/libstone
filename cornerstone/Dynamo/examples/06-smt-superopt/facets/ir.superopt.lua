-- Control plane for a bounded superoptimization search, expressed as a
-- linear instruction grammar that the Dynamo host can normalize.
-- {!dynamo.ir#linear:(superopt)}

local typing = require("typing")

local Word = typing.NewTerm("SuperOpt.Word", function(v)
    return type(v) == "table" and v.width == 64
end)

local Reg = typing.NewTerm("SuperOpt.Reg", function(v)
    return type(v) == "string" and v:match("^r[0-9]+$") ~= nil
end)

local ir = {
    name = "superopt",
    kind = "linear",
    operations = {
        { name = "add",  operands = { "dst", "a", "b" },   result = Word },
        { name = "sub",  operands = { "dst", "a", "b" },   result = Word },
        { name = "and",  operands = { "dst", "a", "b" },   result = Word },
        { name = "or",   operands = { "dst", "a", "b" },   result = Word },
        { name = "xor",  operands = { "dst", "a", "b" },   result = Word },
        { name = "addi", operands = { "dst", "a", "imm" }, result = Word },
        { name = "slli", operands = { "dst", "a", "imm" }, result = Word },
        { name = "srli", operands = { "dst", "a", "imm" }, result = Word },
    },
    operands = { reg = Reg, imm = "sint<12>" },
    evaluation = "sequential",
    next = "pc + 1",
}

return ir
