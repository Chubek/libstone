# 03 — Stack VM with homoiconic contracts

**Status:** `dynamo check` validates the JSON contract; `dynamo doc` reads
and shows the state, instruction encodings and stack effects. The interpreter,
stack verifier and Scheme callback remain illustrative.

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
| `facets/ir.stackvm.lua` | State, instructions (`iconst`, `iadd`, `isub`), encodings, verification. |
| `facets/analysis.stackvm.lua` | Stack-effect and operand-type transfer function. |
| `contracts/stack-effects.schema.json` | Schema for the canonical JSON view. |
| `contracts/stack-effects.json` | The authored effect table. |
| `contracts/homoiconic.scm` | The same effects as executable data. |

## Pebbles bound

| Facet | Pebble |
| --- | --- |
| Control plane | `limestone/vmweave` (checked abstract stack semantics), `firestone/libvm` |
| Analysis | `wetstone/abstract-interp`, `limestone/traceml` |
| Homoiconic data | `third_party/S7`, `third_party/sfsexp` |
| Encodings | `sandstone/dsymspec`, `cornerstone/Archon` |
| Data plane | `third_party/valijson` |

## Why homoiconic data is needed

A contract that is also a program lets a rule declare its own matcher. The
canonical JSON view is still validated against the schema, so the program is
never an escape hatch around validation, and it is evaluated in a bounded
context without unrestricted file, network or process access.

## Planned workflow

```sh
dynamo check
dynamo build
dynamo facet analysis --contract contracts/stack-effects.json
```

Benchmarking is disabled. `dynamo-ir.json` uses this project's `Dynamo.toml`
and `stack-effects.json` as fixtures when a user asks for measurements.
