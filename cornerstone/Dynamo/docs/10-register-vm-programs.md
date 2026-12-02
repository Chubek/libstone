# 10. Verifying and running a register-VM program

The `register_vm` profile can bind names from its `operations` list to
Firestone operations using an optional `semantics` table. Unbound operation
names remain available for documentation. The execution subset is:

| Semantics | Destination | Sources | Extra fields |
| --- | --- | --- | --- |
| `i64.const` | Integer register | None | `imm`: signed 64-bit JSON integer |
| `i64.add.checked`, `i64.sub.checked` | Integer register | Two integer registers | — |
| `eq` | Boolean register | Two registers of the same kind (integer or Boolean) | — |
| `jump` | None | None | `targets`: one instruction index |
| `branch` | None | One Boolean register | `targets`: true index, then false index |
| `i64.return` | None | One integer register | — |

`dynamo.register-program.v1` describes one program with no parameters, starting
at instruction 0 with all registers unassigned. Instruction records have
`op`, and supply `dst`, `args`, `imm`, and `targets` as indicated above.
Registers and instruction targets are zero-based. The supported bounds are
1024 registers and 4096 instructions. The verifier checks instruction shape,
valid control targets, and definite assignment on reachable paths, including
at control-flow joins. Register value kinds are checked at execution;
verification alone does not establish that a program returns or avoids traps.

From [example 04](../examples/04-register-vm-lifting/README.md):

```sh
dynamo verify --register-program contracts/register-program.json
dynamo verify --register-program contracts/register-program.json --steps 6
```

Both use a declared, schema-validated JSON contract. The second runs the
verified program and returns `42`. A budget counts each executed instruction,
including branches and return. Loops are supported; exhausting the budget
returns `budget_exhausted` with no value. Arithmetic overflow and a mismatch
between a register's runtime value kind and its use trap. Invalid programs,
traps, and exhausted budgets exit unsuccessfully.

C++ callers use `parse_register_vm_program` and
`check_register_vm_program` in `<dynamo/register_vm.hpp>`. This interface works
with decoded instructions. [DRVM v1 toy bytecode](13-register-bytecode.md)
can also supply the scalar instructions through `--register-bytecode`.
Object-file ingestion and native calls are outside the execution subset.
The cell/call extension below is JSON-only and does not support lifting.
Add `--lift` for bounded acyclic SSA lifting of scalar instructions;
see [Binary lifting](11-binary-lifting.md) for its explicit refusals and
concrete differential check.

## Fixed cells and internal calls

The host API also accepts a bounded extension to `dynamo.register-program.v1`.
[Example 07](../examples/07-register-memory-calls/README.md) provides the
extended project schema and executable profile. Example 04 retains its narrower
scalar schema and its existing lifting contracts. Existing programs and CLI
options keep their behavior.

| Semantics | Destination | Sources | Extra fields |
| --- | --- | --- | --- |
| `i64.cell.load` | Integer register | None | `cell`: fixed cell index |
| `i64.cell.store` | None | One integer register | `cell`: fixed cell index |
| `i64.call` | Integer register | None | `callee`: internal function name |

`cell` and `callee` are accepted only by their corresponding operations. Every
operation still requires an explicit profile binding. No native-call or host
address binding is available.

The optional top-level `memory` array supplies the initial signed i64 value of
every cell. An omitted or empty array has zero cells; there is no implicit zero
initialization, sparse allocation, uninitialized cell, resize, release or address
arithmetic. Each cell access uses a literal zero-based index and is rejected
before execution if it is outside this array, even in unreachable code. Only
integer stores are permitted; a Boolean store traps at runtime. Every invocation
creates fresh memory. Cells are shared by all activations within that invocation
and discarded when it ends, traps or exhausts its budget. The API returns no
snapshot or memory image.

The optional `functions` array contains `{name, instructions}` records. The
entry function is the top-level instruction array and is named by `ir`; all
names must be distinct, nonempty and without NUL. Calls may name the entry or
any function, including forward references, self-recursion and mutual recursion.
Every function has zero parameters and returns exactly one i64 value. Parameters,
void returns, indirect calls and native calls are outside this subset.

Every activation starts at its instruction 0 with its own unassigned registers.
A call saves its continuation and writes only the returned value into its
required `dst`; other caller registers are preserved. A return must read one
assigned integer register. A callee return resumes the caller after its call;
returning from the entry completes execution. Branch targets are local source
instruction indices in the current function. Falling off any function is
invalid. Firestone verifies every function, including unused functions, for
instruction shape, control flow and definite assignment. Dynamic kind checks,
arithmetic overflow and activation limits remain runtime checks.

The optional `call_depth` integer is in [1, 64], default 64, and includes the
entry activation. A call that would exceed it traps with `vm.call.limit`.
Structural verification does not prove that the declared depth suffices. The
instruction budget is shared across all activations: each source instruction,
including calls, callee returns and memory accesses, costs one step. Zero steps
executes nothing; a return on the last allowed step succeeds. A budget exit
inside a callee is `budget_exhausted` with no value. Traps have no `steps` or
value. Diagnostics retain source instruction indices and add `function` for a
named callee; this field is absent for the entry function.

The limits are 1024 declared registers per activation, 1024 cells, 32 functions
including the entry, and 4096 source instructions summed over all functions.
The host checks these limits for both JSON and direct C++ input. Firestone's
verifier additionally has a 32768-evaluation limit per function; hitting it
rejects verification rather than running unchecked.

Dynamo lowers cells to fields of a typed Firestone-owned object. A hidden
register obtains that object's environment-local handle before a field access;
source register checks exclude this register. No object or address handle is
accepted in JSON, placed in the constant pool, exposed to the program, or
returned to a caller. Firestone owns kind enforcement, cell storage, call frames,
return handling and depth traps. Dynamo translates indices, enforces the fixed
contract limits and counts source instructions across the lowered groups.

Memory and calls are explicitly refused by `--lift` with `lift.unsupported`.
Nonempty memory or function declarations are also refused even when unused.
This extension provides concrete bounded execution, not SSA lifting, byte/object
ingestion, a termination proof or a memory-safety proof for arbitrary machines.
