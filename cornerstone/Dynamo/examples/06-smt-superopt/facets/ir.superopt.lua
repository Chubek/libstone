-- Illustrative control plane for a bounded superoptimization search.
-- {!dynamo.ir#graphical:(superopt)}
-- {!dynamo.binds#sandstone:(archml)}
-- {!dynamo.binds#cornerstone/Archon:(ASIR)}

local typing = require("typing")

local Word = typing.NewTerm("SuperOpt.Word", function(v)
    return type(v) == "table" and v.width == 64
end)

local ir = {
    name = "superopt",
    kind = "graphical",
    word = Word,
    grammar = "contracts/grammar.json",
    semantics = "modular 64-bit arithmetic; traps and memory effects excluded",
    observables = { "register_file", "exception_state" },
}

return ir
