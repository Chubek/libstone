-- Stack-VM declaration: the i32 operations bind to Firestone.
-- {!dynamo.ir#stack_vm:(stackvm)}
-- {!dynamo.binds#limestone:(vmweave)}

local typing = require("typing")

local Value = typing.NewTerm("StackVM.Value", function(v)
    return type(v) == "table" and v.width == 32
end)

local ir = {
    name = "stackvm",
    kind = "stack_vm",
    state = {
        operand_stack = "Stack<Value>",
        call_stack = "Stack<Frame>",
        ip = "uint<32>",
        memory = "Heap",
    },
    value = Value,
    instructions = {
        { name = "iconst", encoding = { 0x11, "leb128" }, effect = { pop = 0, push = 1 },
          semantics = "i32.const" },
        { name = "iadd",   encoding = { 0x10 },          effect = { pop = 2, push = 1 },
          semantics = "i32.add.checked" },
        { name = "isub",   encoding = { 0x12 },          effect = { pop = 2, push = 1 },
          semantics = "i32.sub.checked" },
        { name = "idup", encoding = { 0x14 }, effect = { pop = 1, push = 2 },
          semantics = "i32.dup" },
        { name = "iswap", encoding = { 0x15 }, effect = { pop = 2, push = 2 },
          semantics = "i32.swap" },
        { name = "ipop", encoding = { 0x16 }, effect = { pop = 1, push = 0 },
          semantics = "i32.pop" },
        { name = "ijump", encoding = { 0x17, "target" }, effect = { pop = 0, push = 0 },
          semantics = "i32.jump" },
        { name = "ibranchz", encoding = { 0x18, "target", "target" }, effect = { pop = 1, push = 0 },
          semantics = "i32.branchz" },
        { name = "ibranchnz", encoding = { 0x19, "target", "target" }, effect = { pop = 1, push = 0 },
          semantics = "i32.branchnz" },
        { name = "ireturn", encoding = { 0x13 },         effect = { pop = 1, push = 0 },
          semantics = "i32.return" },
    },
    verification = "stack_depth_consistency",
}

return ir
