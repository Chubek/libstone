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
A program cannot use an instruction without supported semantics. The three
cell/call bindings are listed separately in the extension below.

For this scalar subset, a `dynamo.stack-program.v1` contract names the IR and
lists at most 4096 instructions. Each instruction names an opcode from the
profile and supplies `imm` only for `i32.const`. The optional `targets` array contains exactly one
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
`<dynamo/stack_vm.hpp>`. Programs use declared opcode names directly.
[DSVM v1 toy bytecode](14-stack-bytecode.md) feeds the scalar subset described
above. Lua/Scheme evaluation and arbitrary facet callbacks remain outside this
subset.

## Fixed cells and internal calls

The host API also accepts a bounded extension to `dynamo.stack-program.v1`.
[Example 08](../examples/08-stack-memory-calls/README.md) provides the
extended project schema and executable profile. Example 03 retains its
narrower scalar schema and contracts. Existing programs and CLI options keep
their behavior.

| Semantics | Pop | Push | Extra fields |
| --- | ---: | ---: | --- |
| `i32.cell.load` | 0 | 1 | `cell`: fixed cell index |
| `i32.cell.store` | 1 | 0 | `cell`: fixed cell index |
| `i32.call` | 0 | 1 | `callee`: internal function name |

`cell` and `callee` are accepted only by their corresponding operations.
Every operation still requires an explicit profile binding. No native-call or
host address binding is available.

The optional top-level `memory` array supplies the initial signed i32 value of
every cell. An omitted or empty array has zero cells; there is no implicit zero
initialization, sparse allocation, uninitialized cell, resize, release or
address arithmetic. Each cell access uses a literal zero-based index and is
rejected before execution if it is outside this array, even in unreachable
code. Only integer stores are permitted; a Boolean store traps at runtime.
Every invocation creates fresh memory. Cells are shared by all activations
within that invocation and discarded when it ends, traps or exhausts its
budget. The API returns no snapshot or memory image.

The optional `functions` array contains `{name, instructions}` records. The
entry function is the top-level instruction array and is named by `ir`; all
names must be distinct, nonempty and without NUL. Calls may name the entry or
any function, including forward references, self-recursion and mutual
recursion. Every function has zero parameters and returns exactly one i32
value. Parameters, void returns, indirect calls and native calls are outside
this subset. A return must leave exactly one operand on that activation's
stack; returning from the entry completes execution. Branch targets are local
source instruction indices in the current function, and falling off any
function is invalid. Firestone verifies every function, including unused ones,
for instruction shape, control flow and reachable stack heights. Dynamic kind
checks, arithmetic overflow and activation limits remain runtime checks.

The optional `call_depth` integer is in [1, 64], default 64, and includes the
entry activation. A call that would exceed it traps with `vm.call.limit`.
Structural verification does not prove that the declared depth suffices. The
instruction budget is shared across all activations: each source instruction,
including calls, callee returns, cell accesses and expanded branches, costs one
step. Zero steps executes nothing; a return on the last allowed step succeeds.
A budget exit inside a callee is `budget_exhausted` with no value. Traps have
no `steps` or value. Diagnostics retain source instruction indices and add
`function` for a named callee; this field is absent for the entry function.

The limits are 1024 cells, 32 functions including the entry, and 4096 source
instructions summed over all functions. The host checks these limits for both
JSON and direct C++ input. Firestone's verifier additionally has a
32768-evaluation limit per function; hitting it rejects verification rather
than running unchecked. The operand stack is private to each activation; it
starts empty. Calls save their continuation and push only the callee's returned
value; the caller's other operands are preserved.

Dynamo lowers cells to fields of a typed Firestone-owned object. A hidden
`GetGlobal` pushes that object's environment-local handle immediately before a
field access. For a store, a hidden `Swap` places the handle beneath the
source value so Firestone receives `[object, value]`. No object or address
handle is accepted in JSON, placed in the constant pool, exposed to the
program, or returned to a caller. Firestone owns kind enforcement, cell
storage, call frames, return handling and depth traps. Dynamo translates
indices, enforces the fixed contract limits and counts source instructions
across the lowered groups.

Bytecode decoding does not carry cells or functions; it is limited to the
scalar opcodes in [DSVM v1](14-stack-bytecode.md). The cell/call extension
provides concrete bounded execution, not SSA lifting, byte/object ingestion, a
termination proof or a memory-safety proof for arbitrary machines.
