-- Illustrative analysis facet: known bits and exact integer facts.
{!dynamo_facet#analysis:(treedialect)}
{!dynamo_binds#weighstone:(CCINT)}
{!dynamo_binds#wetstone:(abstract_interp)}
{!dynamo_contract#facts:(operators_schema_json)}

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
