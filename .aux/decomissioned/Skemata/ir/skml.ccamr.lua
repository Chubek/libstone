{!dynamo_ir#linear:(skml)}

-- A format declaration followed by its present DX-A aspects.
return {
    name = "skml",
    kind = "linear",
    operations = {
        { name = "format",          operands = { "name" } },
        { name = "data_model",      operands = { "value" } },
        { name = "schema",          operands = { "value" } },
        { name = "serialization",   operands = { "value" } },
        { name = "deserialization", operands = { "value" } },
        { name = "codec",           operands = { "value" } },
        { name = "validator",       operands = { "value" } },
        { name = "wire_format",     operands = { "value" } },
        { name = "payload",         operands = { "value" } },
        { name = "envelope",        operands = { "value" } },
        { name = "frame",           operands = { "value" } },
        { name = "protocol",        operands = { "value" } },
        { name = "container",       operands = { "value" } },
        { name = "idl",             operands = { "value" } },
        { name = "binding",         operands = { "value" } },
    },
}
