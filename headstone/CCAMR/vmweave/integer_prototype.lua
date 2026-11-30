-- VMWeave smoke-test prototype, NOT the CCAMR Lua VM. Signed overflow traps,
-- whereas Lua integer arithmetic wraps. No floats, tables, frames or GC yet.
local v = require("vmweave")
return v.vm {
  name = "CCAMRIntegerPrototype",
  execution = "switch",
  stack = { cell = "int64_t", capacity = 64 },
  instructions = {
    { name = "PUSH", opcode = 1, operands = {"cell"}, abstract = "operand 0;" },
    { name = "ADD", opcode = 2, abstract = "add;" },
    { name = "SUB", opcode = 3, abstract = "sub;" },
    { name = "MUL", opcode = 4, abstract = "mul;" },
    { name = "HALT", opcode = 5, abstract = "halt;" },
  },
}
