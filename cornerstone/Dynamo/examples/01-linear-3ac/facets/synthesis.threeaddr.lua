-- Bounded synthesis of an 8-bit increment expression, independent of add-zero.
-- {!dynamo.facet#synthesis:(threeaddr)}
-- {!dynamo.binds#headstone:(SMTLIB2)}
-- {!dynamo.contract#grammar:(grammar.schema.json)}

return {
    facet = "synthesis",
    ir = "threeaddr",
    form = "linear",
    algorithm = "bounded enumeration",
    grammar = "contracts/grammar.json",
    bounds = { max_instructions = 1, max_expression_depth = 2 },
    objective = { "instruction_count" },
    equivalence = "SMT",
}
