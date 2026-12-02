-- Illustrative rewrite facet: equality saturation over a tree IR.
-- {!dynamo.facet#rewrite:(treedialect)}
-- {!dynamo.binds#firestone:(libeqsat)}
-- {!dynamo.binds#blackstone:(kernels)}
-- {!dynamo.contract#cost:(cost.csv)}

local profile = {
    facet = "rewrite",
    ir = "treedialect",
    form = "tree",
    engine = "equality_saturation",

    rules = {
        "add($x, 0) == $x",
        "add($a, $b) == add($b, $a)",
        "mul($a, add($b, $c)) == add(mul($a, $b), mul($a, $c))",
        "mul($x, constant($k)) == shl($x, log2($k)) when is_power_of_two($k)",
    },

    limits = { iterations = 30, enodes = 100000 },
    extraction = "contracts/cost.csv",
    verification = "pure-total-only",
}

return profile
