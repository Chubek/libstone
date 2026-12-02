-- Illustrative tree-dialect control plane.
-- {!dynamo.ir#tree:(treedialect)}
-- {!dynamo.binds#firestone:(libtrs, libeqsat)}
-- {!dynamo.binds#flintstone:(dialects)}

local typing = require("typing")

local Expr = typing.NewTerm("Tree.Expr", function(v)
    return type(v) == "table" and v.op ~= nil
end)
local Width = typing.NewTerm("Tree.Width", function(v)
    return type(v) == "number" and v > 0 and v <= 64
end)

local ir = {
    name = "treedialect",
    kind = "tree",
    expr = Expr,
    width = Width,
    operators = {
        { name = "const", arity = 0, type = "bits<N>" },
        { name = "add",   arity = 2, type = "bits<N>", traits = { "commutative" } },
        { name = "mul",   arity = 2, type = "bits<N>", traits = { "commutative" } },
        { name = "shl",   arity = 2, type = "bits<N>" },
        { name = "and",   arity = 2, type = "bits<N>" },
    },
    invariants = { "acyclic", "type_consistency", "width_consistency" },
}

return ir
