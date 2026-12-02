# 04 — Register-VM lifting and binary analysis

**Status:** `dynamo check` validates the JSON contracts, and `dynamo doc`
shows the register state, operations, execution bindings and lifting
declarations. `dynamo verify --register-program` checks and runs a decoded
integer program. With `--lift`, it lifts bounded acyclic decoded programs to
verified SSA and compares concrete returns. `--register-bytecode` decodes the
[bounded DRVM v1 toy format](../../docs/13-register-bytecode.md) through the
same path. Native decoding and object reading remain unimplemented; their
declarations are illustrative.

## What it demonstrates

A **register VM** control plane of the kind a lifter would recover from
object code, plus the object-level data plane a binary-analysis facet would
need. The addresses and symbols are illustrative.

| File | Role |
| --- | --- |
| `Dynamo.toml` | IR kind `register_vm`; analysis facet enabled. |
| `regvm.h` | C11 ABI for module creation, lifting and analysis. |
| `facets/ir.regvm.lua` | Registers, memory, PC and the lifting normalisation/recovery steps. |
| `facets/analysis.regvm.lua` | Branch targets, call sites, stack accesses, path constraints and budgets. |
| `contracts/lifted-facts.schema.json` | Schema for recovered facts, with explicit confidence. |
| `contracts/lifted-facts.json` | An illustrative, authored fact table; not lifter output. |
| `contracts/register-program.json`, `contracts/register-program.schema.json` | Executable register program and its schema. |
| `contracts/register-program.*.json` | Lifting fixtures: join order, multiple returns, Boolean phis, dead register kinds, invalid assignment, loops and checked overflow. The last three exercise rejection. |
| `contracts/ssa.lifted.json`, `contracts/ssa.schema.json` | Expected SSA lift of `register-program.json`, using the existing SSA interchange schema. |
| `contracts/symbols.csv` | A symbol table as a CSV contract. |
| `contracts/symbols.schema.json` | Schema for the symbol table's canonical JSON view. |
| `contracts/relocations.yaml` | Relocation expressions as a YAML contract. |
| `contracts/relocations.schema.json` | Schema for the relocation contract. |

## Pebbles bound

| Concern | Pebble |
| --- | --- |
| Verification and execution | `firestone/libvm` |
| Decoded acyclic SSA lifting | Firestone graph and dataflow utilities, `firestone/libir/SimpleSSAGraph`, existing Dynamo VM and SSA evaluators |
| Native encoding and decoding (illustrative) | `sandstone/decoder`, `sandstone/dsymspec` |
| Object inspection (illustrative) | `yellowstone/qbfd`, `yellowstone/qdwarf`, `yellowstone/ld` |
| Binary translation | `limestone/bin2bin`, `limestone/metacode/machine-ir` |
| Symbolic and pointer analysis | `wetstone/symbolic-exec`, `wetstone/pointer-analysis` |
| ISA descriptions | `cornerstone/Archon`, `sandstone/archml` |
| Data plane | `third_party/valijson` |

## Limits stated by the example

Recovering high-level source structure, indirect control-flow targets and
original types needs heuristic analysis. Formal instruction semantics alone do
not solve those problems. That is why every fact in
`lifted-facts.json` carries a `confidence` of `certain`, `inferred` or
`unknown`, and why the facet declares path and budget limits.

## Run the decoded example

```sh
dynamo check
dynamo doc
dynamo verify --register-program contracts/register-program.json
dynamo verify --register-program contracts/register-program.json --steps 6
dynamo verify --register-program contracts/register-program.json --lift
dynamo verify --register-program contracts/register-program.json --lift --steps 6
```

The concrete execution takes the false branch and returns `42`. With `--lift`,
stdout is the SSA document; the optional `--steps` execution report goes to
stderr. SSA verification and a matching concrete empty-input return are
required for every lift; no SMT equivalence proof is claimed. Loops and
trapping executions are explicitly refused. See
[Binary lifting](../../docs/11-binary-lifting.md) and
[Register VM programs](../../docs/10-register-vm-programs.md) for the execution subset.
