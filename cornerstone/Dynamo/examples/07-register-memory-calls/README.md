# 07 — Register VM memory and internal calls

**Status: executable.** The driver validates the contracts and verifies and
runs the decoded program through `firestone/libvm`. This extends example 04's
scalar execution with fixed initialized i64 cells and internal functions. The
C11 header is an **illustrative declaration**; Lua callbacks, binary decoding,
object ingestion and SSA lifting of this extension are outside this example.

From this directory, with the standalone driver on `PATH`:

```sh
dynamo check
dynamo verify --register-program contracts/register-program.json
dynamo verify --register-program contracts/register-program.json --steps 13
```

The entry calls `increment`, which reads cell 0 (initially 40), writes 41 and
calls `read`. That call returns 41 through both activations. The entry loads
the updated cell and returns `41 + 41 = 82` after 13 source instructions.
The declared depth of 3 includes entry, `increment` and `read`. With 12 steps
the budget expires before the entry return; with depth 2 execution traps at
the nested call. Every invocation starts with cell 0 equal to 40 again.

| File | Role |
| --- | --- |
| `Dynamo.toml` | Standalone register project; no measurement enabled. |
| `facets/ir.cellvm.lua` | Explicit scalar, cell and internal-call semantics. |
| `contracts/register-program.schema.json` | Extended `dynamo.register-program.v1` schema with closed records and bounded arrays. |
| `contracts/register-program.json` | Initialized memory, forward internal call and nested returns. |
| `cellvm.h` | Illustrative C11 declaration only. |

The existing Firestone `Environment` owns a typed object whose integer fields
are the cells; Firestone `Module`, verifier, interpreter and call stack supply
execution. There are no native bindings, pointers, dynamic allocation or
uninitialized cells. The program can name only fixed cells and declared
functions. Calls take no arguments and return one i64 value. Registers are
private to each activation; memory is shared within one run. All calls and
returns consume the same instruction budget.

See [Register VM programs](../../docs/10-register-vm-programs.md#fixed-cells-and-internal-calls)
for limits, initialization, bounds, call/return rules and traps. CTest
`dynamo.register-memory-calls` and `dynamo.register-memory-calls-cli` cover
execution, budgets, depth, bounds, runtime types, verification and explicit
lifting refusal. No equivalence or termination proof is claimed.
