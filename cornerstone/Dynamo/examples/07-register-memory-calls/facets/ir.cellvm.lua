-- Executable decoded register profile; no Lua callbacks are run.
-- {!dynamo.ir#register_vm:(cellvm)}
-- {!dynamo.binds#firestone:(libvm)}
return {
    name = "cellvm",
    kind = "register_vm",
    register = "CellVM.Reg",
    registers = 8,
    state = { registers = "array<8, i64-or-bool>", memory = "i64-cells", pc = "instruction-index" },
    operations = { "const", "add", "sub", "eq", "jump", "branch", "load", "store", "call", "ret" },
    semantics = {
        const = "i64.const",
        add = "i64.add.checked",
        sub = "i64.sub.checked",
        eq = "eq",
        jump = "jump",
        branch = "branch",
        load = "i64.cell.load",
        store = "i64.cell.store",
        call = "i64.call",
        ret = "i64.return",
    },
    -- Descriptive metadata only: memory and calls cannot be lifted to SSA.
    lifting = { register_state = "SSA", memory_state = "MemorySSA", normalise = {}, recover = {} },
}
