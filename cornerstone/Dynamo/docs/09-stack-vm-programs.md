# 9. Verifying and running a stack-VM program

The `stack_vm` profile may bind an instruction to a built-in Firestone
operation by declaring its `semantics` in CCAMR Lua:

| Semantics | Pop | Push | Meaning |
| --- | ---: | ---: | --- |
| `i32.const` | 0 | 1 | Push the instruction's signed 32-bit immediate. |
| `i32.add.checked` | 2 | 1 | Pop the right operand, then the left, and push their signed sum. |
| `i32.sub.checked` | 2 | 1 | Pop the right operand, then the left, and push left minus right. |
| `i32.dup` | 1 | 2 | Duplicate the top value. |
| `i32.swap` | 2 | 2 | Exchange the top two values. |
| `i32.pop` | 1 | 0 | Discard the top value. |
| `i32.jump` | 0 | 0 | Continue at `targets[0]`. |
| `i32.branchz` | 1 | 0 | Pop an i32; continue at `targets[0]` if zero, otherwise `targets[1]`. |
| `i32.branchnz` | 1 | 0 | Pop an i32; continue at `targets[0]` if nonzero, otherwise `targets[1]`. |
| `i32.return` | 1 | 0 | Return the only value on the stack and end the program. |

These bindings support signed i32 values only. Arithmetic overflow traps.
The instruction name is project-defined; the binding and stack effect must
agree with the table. Declarations without `semantics` can still be documented.
A program cannot use an instruction without supported semantics.

A `dynamo.stack-program.v1` contract names the IR and lists at most 4096
instructions. Each instruction names an opcode from the profile and supplies
`imm` only for `i32.const`. The optional `targets` array contains exactly one
zero-based instruction index for a jump or two for a conditional branch; no
other operation accepts targets. Its entries are integers in [0, 4095] and
must also be within this program. Duplicate branch targets are allowed.
Existing straight-line contracts remain valid. For example:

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

Execution starts at instruction 0 with an empty stack. Ordinary operations
continue at the next instruction; jumps, branches and returns terminate that
sequence. A return may occur anywhere, and every return reached from entry
must have exactly one operand. Falling off the instruction array is invalid,
including after an ordinary final instruction. A program need not reach a
return: loops without exits are valid structurally.

Firestone checks stack height at every reachable instruction, including every
edge of a join and every loop back edge. Underflow or unequal incoming heights
is invalid. Both branch targets are considered reachable regardless of a
constant condition. Unreachable instructions still undergo declaration,
semantics, immediate, effect, target and fall-off checks; their stack heights,
underflow and return shape are ignored. No separate abstract type or value
shape analysis is performed: the accepted operations preserve i32 stack slots
by construction. The temporary boolean used to lower a conditional branch
cannot be named or targeted by a source instruction.

Dynamo binds stack manipulation and jumps directly to Firestone. Conditional
branches lower to Firestone's zero constant, `Eq`/`Ne` and boolean `Branch`.
Firestone owns arithmetic, comparisons, stack effects, CFG join verification
and instruction execution; Dynamo translates source instruction indices and
counts each complete source operation as one budget step.

From [example 03](../examples/03-stack-vm/README.md), verify the program or
execute it with an explicit instruction budget:

```sh
dynamo verify --stack-program contracts/stack-program.json
dynamo verify --stack-program contracts/stack-program.json --steps 4
dynamo verify --stack-program contracts/stack-program.loop.json --steps 19
dynamo verify --stack-program contracts/stack-program.infinite.json --steps 12
```

The driver validates the selected project JSON contract, and Firestone checks
the lowered program. With `--steps`, Dynamo also reports one of `returned`,
`budget_exhausted` or `trapped`. An invalid program, exhausted budget or trap
exits unsuccessfully; only `returned` carries a value. The nonnegative budget
counts source instructions, including branches, jumps and return. Zero steps
exhausts the budget before executing anything. A return on the last permitted
step succeeds. Diagnostics use source instruction indices. Traps have no
`steps` field, preserving the existing result contract.
Without `--steps`, `verified` reports structural verification only; it proves
neither termination nor absence of arithmetic traps.

The C++ entry point is `dynamo::check_stack_vm_program` in
`<dynamo/stack_vm.hpp>`. Programs use declared opcode names directly. Binary
decoding, memory, calls and Lua/Scheme evaluation are outside this subset.
