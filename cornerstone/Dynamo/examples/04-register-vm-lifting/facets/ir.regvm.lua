-- Register-VM control plane with illustrative lifting metadata.
-- {!dynamo.ir#register_vm:(regvm)}
-- {!dynamo.binds#sandstone:(decoder, SymAS)}
-- {!dynamo.binds#yellowstone:(qbfd)}
-- {!dynamo.binds#limestone:(bin2bin)}

local typing = require("typing")

local Reg = typing.NewTerm("RegVM.Reg", function(v)
    return type(v) == "string" and v:match("^v[0-9]+$") ~= nil
end)

local ir = {
    name = "regvm",
    kind = "register_vm",
    register = Reg,
    registers = 256,
    state = {
        registers = "array<256, Word>",
        memory = "MainMemory",
        pc = "addr<64, MainMemory>",
    },
    operations = { "load", "store", "add", "sub", "branch", "call", "ret", "const", "eq", "jump" },
    semantics = {
        const = "i64.const",
        add = "i64.add.checked",
        sub = "i64.sub.checked",
        eq = "eq",
        jump = "jump",
        branch = "branch",
        ret = "i64.return",
    },
    lifting = {
        register_state = "SSA",
        memory_state = "MemorySSA",
        normalise = { "register_aliases", "implicit_operands", "addressing_modes" },
        recover = { "direct_branch_targets", "call_return_patterns", "stack_accesses" },
    },
}

return ir
