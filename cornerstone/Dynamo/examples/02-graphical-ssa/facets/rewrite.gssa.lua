-- Illustrative rewrite facet for a graphical SSA IR.
-- {!dynamo.facet#rewrite:(gssa)}
-- {!dynamo.binds#novostone:(QueryBasedIR)}
-- {!dynamo.requires#analysis:(liveness)}

local profile = {
    facet = "rewrite",
    ir = "gssa",
    form = "graphical",

    rules = {
        {
            name = "rooted-dce",
            match = { kind = "value", uses = 0, effect = "pure" },
            replace = nil,
            precondition = "not reachable_from(root, $node)",
        },
        {
            name = "phi-forward",
            match = { kind = "phi", incoming = { "$x", "$x" } },
            replace = { kind = "alias", src = "$x" },
            precondition = "same_type($x, $phi)",
        },
    },

    preservation = { "dominance", "ssa", "type_consistency" },
    verify = "refinement",
    transactional = true,
}

return profile
