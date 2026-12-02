# 03 — Stack VM with homoiconic contracts

**Status:** `dynamo check` validates the JSON contract; `dynamo doc` reads
and shows the state, instruction encodings and stack effects.
`dynamo verify --stack-program` checks concrete stack programs and can
execute signed i32 arithmetic, stack manipulation, branches and loops via
Firestone. The analysis facet callback, declared byte encoding and Scheme
callback remain illustrative.

## What it demonstrates

Dynamo is not limited to register machines. This project describes a
**stack-based virtual machine** — an operand stack, a call stack, an instruction
pointer and a heap — and shows two things at once:

1. a `stack_vm` control plane with stack effect and verifier declarations;
2. a **homoiconic contract**: `contracts/homoiconic.scm` is both the data that
   declares stack effects and a small Scheme program that checks them.

| File | Role |
| --- | --- |
| `Dynamo.toml` | IR kind `stack_vm`; declares the homoiconic contract. |
| `stackvm.h` | C11 ABI for VM creation, push/pop and execution. |
| `facets/ir.stackvm.lua` | State, arithmetic, stack and control-flow instructions, encodings and Firestone semantics. |
| `facets/analysis.stackvm.lua` | Stack-effect and operand-type transfer function. |
| `contracts/stack-effects.schema.json` | Schema for the canonical JSON view. |
| `contracts/stack-effects.json` | The authored effect table. |
| `contracts/homoiconic.scm` | The same effects as executable data. |
| `contracts/stack-program.json`, `contracts/stack-program.schema.json` | The original straight-line program and the extended v1 schema. |
| `contracts/stack-program.branch.json` | Two control paths joining before `iswap` and `ipop`; the selected path returns 42 in 10 steps. |
| `contracts/stack-program.loop.json` | A countdown loop using `idup`, `ibranchz`, `isub` and `ijump`; returns 0 in 19 steps. |
| `contracts/stack-program.infinite.json` | A self-jump; any finite budget is exhausted without a value. |

## Pebbles bound

| Facet | Pebble |
| --- | --- |
| Control plane | `firestone/libvm` (verification and execution); `limestone/vmweave` (illustrative abstract semantics binding) |
| Analysis | `wetstone/abstract-interp`, `limestone/traceml` |
| Homoiconic data | `third_party/S7`, `third_party/sfsexp` |
| Encodings | `sandstone/dsymspec`, `cornerstone/Archon` |
| Data plane | `third_party/valijson` |

## Why homoiconic data is needed

A contract that is also a program lets a rule declare its own matcher.
The canonical JSON view is validated against the schema. The Scheme form
illustrates a future bounded evaluation context.

## Workflow

```sh
dynamo check
dynamo doc
dynamo verify --stack-program contracts/stack-program.json
dynamo verify --stack-program contracts/stack-program.json --steps 4
dynamo verify --stack-program contracts/stack-program.branch.json --steps 10
dynamo verify --stack-program contracts/stack-program.loop.json --steps 19
# Expected nonzero exit: budget_exhausted, no value.
dynamo verify --stack-program contracts/stack-program.infinite.json --steps 12
```

The straight-line and branch programs return `42`; the loop returns `0`.
The added instructions are `idup`, `iswap`, `ipop`, `ijump`, `ibranchz` and
`ibranchnz`. Jumps take one `targets` index; branches pop one signed i32 and
take two indices (matching condition first, other path second). All indices
are zero-based source instructions. Both branch arms must have consistent
stack heights at joins, even for a constant condition. Unreachable code is
checked for valid declarations, fields and control targets/fall-off, but its
stack effects are not propagated. Return may terminate any path and must
consume exactly one remaining value when reachable.

All JSON fixtures are included by `data_plane.documents = "contracts/*"`
and validated by `stack-program.schema.json`. `dynamo.stack-vm` and
`dynamo.vm-cli` execute them; the Scheme evaluator and analysis callback are
still illustrative. The bounded signed i32 subset binds to existing Firestone
operations; it adds no binary decoding or callback execution. See
[Stack VM programs](../../docs/09-stack-vm-programs.md) for the execution
subset and budget semantics. Benchmarking is opt-in; the Mahak suite uses
the program contract when explicitly requested.
