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
        { name = "ireturn", encoding = { 0x13 },         effect = { pop = 1, push = 0 },
          semantics = "i32.return" },
    },
    verification = "stack_depth_consistency",
}

return ir
