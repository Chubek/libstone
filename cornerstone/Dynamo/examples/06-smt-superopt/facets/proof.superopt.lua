-- Illustrative proof facet: gate every synthesized candidate.
{!dynamo_facet#proof:(superopt)}
{!dynamo_binds#headstone:(SMTLIB2)}
{!dynamo_binds#novostone:(PCC)}

local profile = {
    facet = "proof",
    ir = "superopt",
    form = "linear",

    obligation = "semantic equivalence of source and candidate",
    script = "contracts/equivalence.smt2",
    verdicts = { "proved", "disproved", "unknown", "trusted assumption" },
    on_timeout = "unknown",
    accept_only = { "proved" },
    export = { "verified_rewrite_rules", "verified_selection_patterns" },
}

return profile
