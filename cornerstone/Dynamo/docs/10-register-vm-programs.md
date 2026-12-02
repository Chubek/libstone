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
can also supply these instructions through `--register-bytecode`;
object-file ingestion, memory and native calls are
outside the execution subset. Add `--lift` for bounded acyclic SSA lifting;
see [Binary lifting](11-binary-lifting.md) for its explicit refusals and
concrete differential check.
