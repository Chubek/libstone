-- SMT-LIB2 obligation for the pure 64-bit add-zero identity.
{!dynamo_facet#proof:(threeaddr)}
{!dynamo_binds#headstone:(SMTLIB2)}
{!dynamo_contract#obligation:(obligation_schema_json)}

return {
    facet = "proof",
    ir = "threeaddr",
    form = "linear",
    obligation = "threeaddr.add-zero",
    script = "contracts/obligation.json", -- embeds the SMT-LIB2 script
    checker = "headstone/SMTLIB2",
    on_timeout = "unknown",
}
