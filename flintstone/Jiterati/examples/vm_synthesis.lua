-- Sum 1..n for a nonnegative argument. Locals: 1 = sum, 2 = remaining.
return {
    version = 1,
    name = "sum_to_n",
    arguments = 1,
    locals = 2,
    opcodes = {
        [0]   = { "arg" },
        [10]  = { "store" },
        [11]  = { "load" },
        [20]  = { "load", "add" },
        [21]  = { "push", "sub" },
        [30]  = { "jnz" },
        [31]  = { "jump" },
        [255] = { "load", "ret" },
    },
    program = {
        { 0, 1 },
        { 10, 2 },
        { 11, 2 },  -- loop
        { 30, 6 },
        { 255, 1 },
        { 11, 1 },  -- body
        { 20, 2 },
        { 10, 1 },
        { 11, 2 },
        { 21, 1 },
        { 10, 2 },
        { 31, 3 },
    },
}
