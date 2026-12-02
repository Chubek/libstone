-- Illustrative rewrite facet: dead-code elimination over a linear IR.
-- {!dynamo.facet#rewrite:(threeaddr)}
-- {!dynamo.binds#blackstone:(kernels)}
-- {!dynamo.requires#analysis:(constants)}
-- {!dynamo.preserves#cfg:(true)}

local profile = {
    facet = "rewrite",
    ir = "threeaddr",
    form = "linear",

    rules = {
        {
            name = "add-zero",
            pattern = { name = "add", a = "$x", b = 0 },
            replace = { name = "copy", dst = "$dst", src = "$x" },
            precondition = "type($x) == type($dst)",
        },
        {
            name = "drop-dead",
            pattern = { name = "$op", dst = "$d" },
            replace = nil,
            precondition = "use_count($d) == 0 and $op ~= 'ret'",
        },
    },

    preservation = { "cfg", "types", "definedness" },
    verify = "refinement",
}

return profile
