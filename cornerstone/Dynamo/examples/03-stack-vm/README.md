# 03 — Stack VM with homoiconic contracts

**Status:** `dynamo check` validates the JSON contract; `dynamo doc` reads
and shows the state, instruction encodings and stack effects.
`dynamo verify --stack-program` checks concrete stack programs and can
execute the supported integer instructions via Firestone. The analysis
facet callback, declared byte encoding and Scheme callback remain illustrative.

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
| `facets/ir.stackvm.lua` | State, instructions (`iconst`, `iadd`, `isub`, `ireturn`), encodings and Firestone semantics. |
| `facets/analysis.stackvm.lua` | Stack-effect and operand-type transfer function. |
| `contracts/stack-effects.schema.json` | Schema for the canonical JSON view. |
| `contracts/stack-effects.json` | The authored effect table. |
| `contracts/homoiconic.scm` | The same effects as executable data. |
| `contracts/stack-program.json`, `contracts/stack-program.schema.json` | A runnable program and its schema. |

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
```

The last command returns `42`. See
[Stack VM programs](../../docs/09-stack-vm-programs.md) for the execution
subset and budget semantics. Benchmarking is opt-in; the Mahak suite uses
the program contract when explicitly requested.
