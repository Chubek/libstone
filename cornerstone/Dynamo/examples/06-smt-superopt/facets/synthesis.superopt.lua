-- Illustrative synthesis facet: CEGIS over a bounded instruction grammar.
{!dynamo_facet#synthesis:(superopt)}
{!dynamo_binds#headstone:(SMTLIB2)}
{!dynamo_contract#grammar:(grammar_schema_json)}
{!dynamo_contract#objective:(objective_yaml)}

local profile = {
    facet = "synthesis",
    ir = "superopt",
    form = "linear",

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
