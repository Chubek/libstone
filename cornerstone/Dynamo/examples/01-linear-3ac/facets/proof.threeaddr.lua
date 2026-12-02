-- SMT-LIB2 obligation for the pure 64-bit add-zero identity.
-- {!dynamo.facet#proof:(threeaddr)}
-- {!dynamo.binds#headstone:(SMTLIB2)}
-- {!dynamo.contract#obligation:(obligation.schema.json)}

return {
    facet = "proof",
    ir = "threeaddr",
    form = "linear",
    obligation = "threeaddr.add-zero",
    script = "contracts/obligation.json", -- embeds the SMT-LIB2 script
    checker = "headstone/SMTLIB2",
    on_timeout = "unknown",
}
