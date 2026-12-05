-- Bounded synthesis of an 8-bit increment expression, independent of add-zero.
{!dynamo_facet#synthesis:(threeaddr)}
{!dynamo_binds#headstone:(SMTLIB2)}
{!dynamo_contract#grammar:(grammar_schema_json)}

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
