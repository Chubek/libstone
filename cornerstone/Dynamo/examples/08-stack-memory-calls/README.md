# 08 — Stack VM memory and internal calls

**Status: executable.** The driver validates the contracts and verifies and
runs the decoded program through `firestone/libvm`. This extends example 03's
scalar stack execution with fixed initialized i32 cells and internal
functions. The C11 header is an **illustrative declaration**; Lua callbacks,
binary decoding, object ingestion and SSA lifting are outside this example.

From this directory, with the standalone driver on `PATH`:

```sh
dynamo check
dynamo verify --stack-program contracts/stack-program.json
dynamo verify --stack-program contracts/stack-program.json --steps 16
```

The entry calls `increment`, which reads cell 0 (initially 40), writes 41 and
calls `read`. The call to `read` observes the updated cell and its result is
discarded. `increment` returns 41, the entry loads cell 0 and returns
`41 + 41 = 82` after 16 source instructions. The declared depth of 3 includes
entry, `increment` and `read`. With 15 steps the budget expires before the
entry return; with depth 2 execution traps at the nested call. Every
invocation starts with cell 0 equal to 40 again.

| File | Role |
| --- | --- |
| `Dynamo.toml` | Standalone stack project; no measurement enabled. |
| `facets/ir.stackcell.lua` | Explicit scalar, cell and internal-call semantics. |
| `contracts/stack-program.schema.json` | Extended `dynamo.stack-program.v1` schema with closed records and bounded arrays. |
| `contracts/stack-program.json` | Initialized memory, forward internal call and nested returns. |
| `stackcell.h` | Illustrative C11 declaration only. |

The existing Firestone `Environment` owns a typed object whose integer fields
are the cells. A hidden `GetGlobal` pushes that object's handle immediately
before each field access; `Swap` places the handle beneath the stored value.
Firestone owns kind enforcement, cell storage, call frames, return handling
and depth traps. There are no native bindings, pointers, dynamic allocation or
uninitialized cells. Calls take no arguments and return one i32 value. The
operand stack is private to each activation; memory is shared within one run.
All calls and returns consume the same instruction budget.

See [Stack VM programs](../../docs/09-stack-vm-programs.md#fixed-cells-and-internal-calls)
for limits, initialization, bounds, call/return rules and traps. CTest
`dynamo.stack-memory-calls` and `dynamo.stack-memory-calls-cli` cover
execution, budgets, depth, bounds, runtime types and verification. No
equivalence or termination proof is claimed.
