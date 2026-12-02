-- Illustrative synthesis facet: CEGIS over a bounded instruction grammar.
-- {!dynamo.facet#synthesis:(superopt)}
-- {!dynamo.binds#headstone:(SMTLIB2)}
-- {!dynamo.contract#grammar:(grammar.schema.json)}
-- {!dynamo.contract#objective:(objective.yaml)}

local profile = {
    facet = "synthesis",
    ir = "superopt",
    form = "graphical",

    algorithm = "CEGIS",
    grammar = "contracts/grammar.json",
    bounds = {
        max_instructions = 4,
        max_virtual_registers = 5,
        max_expression_depth = 3,
    },
    objective = { "instruction_count", "estimated_latency" },
    equivalence = "SMT",
    preserve = { "observable_effects", "exception_behavior", "definedness" },
    counterexample = "contracts/equivalence.smt2",
}

return profile
