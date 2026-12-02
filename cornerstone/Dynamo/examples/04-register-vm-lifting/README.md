# 04 — Register-VM lifting and binary analysis

**Status:** `dynamo check` validates the JSON contract; `dynamo doc` reads
and shows the register state, operations and lifting declarations. The
lifter, decoder and object reader remain illustrative.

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
| `contracts/lifted-facts.json` | An authored fact table. |
| `contracts/symbols.csv` | A symbol table as a CSV contract. |
| `contracts/symbols.schema.json` | Schema for the symbol table's canonical JSON view. |
| `contracts/relocations.yaml` | Relocation expressions as a YAML contract. |
| `contracts/relocations.schema.json` | Schema for the relocation contract. |

## Pebbles bound

| Concern | Pebble |
| --- | --- |
| Encoding and decoding | `sandstone/decoder`, `sandstone/dsymspec` |
| Object inspection | `yellowstone/qbfd`, `yellowstone/qdwarf`, `yellowstone/ld` |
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

## Planned workflow

```sh
dynamo check
dynamo build --lift contracts/symbols.csv
dynamo facet analysis --contract contracts/lifted-facts.json
```

Benchmarking is disabled for this project.
