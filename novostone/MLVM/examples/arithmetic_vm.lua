local vmweave = require("vmweave")

return vmweave.vm {
  name = "ArithmeticVM",
  stack = {cell = "int64_t", capacity = 64},
  instructions = {
    {name = "PUSH", operands = {"cell"}, abstract = "operand 0;"},
    {name = "ADD", abstract = "add;"},
    {name = "SUB", abstract = "sub;"},
    {name = "MUL", abstract = "mul;"},
    {name = "HALT", abstract = "halt;"}
  }
}
