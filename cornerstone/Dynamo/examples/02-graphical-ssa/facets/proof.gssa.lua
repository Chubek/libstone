-- Illustrative proof facet: emits and discharges refinement obligations.
-- {!dynamo.facet#proof:(gssa)}
-- {!dynamo.binds#headstone:(SMTLIB2)}
-- {!dynamo.binds#novostone:(PCC)}

local profile = {
    facet = "proof",
    ir = "gssa",
    form = "graphical",

    obligations = {
        {
            kind = "refinement",
            source = "contracts/program.before.json",
            candidate = "contracts/program.after.json",
            script = "contracts/refinement.smt2",
            assumptions = { "no undefined behaviour", "pure nodes only" },
        },
    },

    verdicts = { "proved", "disproved", "unknown", "trusted assumption" },
    on_timeout = "unknown",
    certificate = "contracts/certificate.json",
    checker = "headstone/SMTLIB2",
}

return profile
