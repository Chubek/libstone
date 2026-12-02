-- Illustrative analysis facet: known bits and exact integer facts.
-- {!dynamo.facet#analysis:(treedialect)}
-- {!dynamo.binds#weighstone:(CCINT)}
-- {!dynamo.binds#wetstone:(abstract-interp)}
-- {!dynamo.contract#facts:(operators.schema.json)}

local profile = {
    facet = "analysis",
    ir = "treedialect",
    form = "tree",

    domains = { "known_bits", "interval", "congruence" },
    transfer = {
        const = "exact value",
        add = "interval addition with wraparound check",
        mul = "power-of-two detection",
        shl = "known-zero low bits",
        ["and"] = "bitwise meet",
    },
    limits = { budget = 100000 },
}

return profile
