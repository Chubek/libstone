# 9. Verifying and running a stack-VM program

The `stack_vm` profile may bind an instruction to a built-in Firestone
operation by declaring its `semantics` in CCAMR Lua:

| Semantics | Pop | Push | Meaning |
| --- | ---: | ---: | --- |
| `i32.const` | 0 | 1 | Push the instruction's signed 32-bit immediate. |
| `i32.add.checked` | 2 | 1 | Pop the right operand, then the left, and push their signed sum. |
| `i32.sub.checked` | 2 | 1 | Pop the right operand, then the left, and push left minus right. |
| `i32.return` | 1 | 0 | Return the only value on the stack and end the program. |

These are bindings for a straight-line signed integer subset. Arithmetic
overflow traps. The instruction name is project-defined; the binding and stack
effect must agree with the table. Declarations without `semantics` can still be
documented. A program cannot use an instruction without supported semantics.

A `dynamo.stack-program.v1` contract names the IR and lists up to 4096
instructions, including one final return. Each instruction names an opcode from
the profile and supplies `imm` only for `i32.const`. For example:

```json
{
  "protocol": "dynamo.stack-program.v1",
  "ir": "stackvm",
  "instructions": [
    {"op": "iconst", "imm": 45},
    {"op": "iconst", "imm": 3},
    {"op": "isub"},
    {"op": "ireturn"}
  ]
}
```

From [example 03](../examples/03-stack-vm/README.md), verify the program or
execute it with an explicit instruction budget:

```sh
dynamo verify --stack-program contracts/stack-program.json
dynamo verify --stack-program contracts/stack-program.json --steps 4
```

The driver validates the selected project JSON contract, and Firestone checks
stack depth and return shape. With `--steps`, Dynamo also reports one of
`returned`, `budget_exhausted` or `trapped`. An invalid program, exhausted budget
or trap exits unsuccessfully; only `returned` carries a value. The nonnegative budget counts
all instructions, including the return. Without `--steps`, `verified` reports
structural verification only; it does not rule out arithmetic traps.

The C++ entry point is `dynamo::check_stack_vm_program` in
`<dynamo/stack_vm.hpp>`. Programs use declared opcode names directly. Binary
decoding, control flow, memory, calls and Lua/Scheme evaluation are outside
this subset.
