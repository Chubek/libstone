# 01 — Linear three-address IR

**Status:** the driver validates this project and generates a C11
operation-descriptor header from its CCAMR Lua profiles. The authored IR
functions, analysis and rewrite callbacks, and Pebble bindings are illustrative.

## What it demonstrates

The smallest complete Dynamo project: a **linear** control plane with two
semantic facet profiles and a validated data plane.

| File | Role |
| --- | --- |
| `Dynamo.toml` | Project declaration: IR kind `linear`, ABI header, facet list. |
| `threeaddr.h` | C11 ABI declaration of the principal IR functions; no implementation. |
| `facets/ir.threeaddr.lua` | The control plane: four operations, typed operands, sequential evaluation. Uses `typing.NewTerm` for semantic hints. |
| `facets/analysis.threeaddr.lua` | Analysis profile: forward sparse constant propagation with a transfer and a join function. |
| `facets/rewrite.threeaddr.lua` | Rewrite profile: `add-zero` and `drop-dead` rules with preconditions and a preservation contract. |
| `contracts/constants.schema.json` | JSON Schema for analysis facts; unknown keys are errors. |
| `contracts/constants.json` | An authored fact table, validated against the schema. |
| `contracts/rewrites.sexp` | The same rewrite ideas in homoiconic S-expression form. |
| `scaffold.sh` | An illustrative shebang-executed scaffold script for `dynamo init`. |

## Pebbles bound

| Facet | Pebble | Adapter |
| --- | --- | --- |
| Control plane | `headstone/CCAMR` | `interop/adapters/ccamr-ast.lua` |
| Analysis | `wetstone/dataflow-analysis`, `firestone/libir` | `interop/adapters/wetstone-analysis.lua` |
| Rewrite | `blackstone/kernels` | `host/src/adapters/rewrite.cpp` |
| Data plane | `third_party/valijson`, `third_party/sfsexp` | `interop/adapters/valijson-schema.lua` |
| ABI | `tourchstone/xbind` | `interop/adapters/xbind-abi.lua` |

## Build and inspect

Build the standalone driver using the [driver README](../../driver/README.md).
From this example directory, with `build_dir` set to the absolute build path:

```sh
"$build_dir/dynamo" check
"$build_dir/dynamo" build --output-dir "$build_dir/generated"
"$build_dir/dynamo" facet analysis
"$build_dir/dynamo" facet rewrite
"$build_dir/dynamo" facet rewrite --run --contract contracts/rewrites.json .
```

`[benchmark] enabled` is `false`. The Mahak profile `dynamo-ir.json` uses this
project's `Dynamo.toml` and `constants.json` as fixtures; it is run only when a
user asks for measurements. See [../../docs/07-benchmarking.md](../../docs/07-benchmarking.md).

## Why this example exists

It fixes the boundary between the two planes. The Lua scripts describe what
`add` means and which rewrites are legal; the contracts carry the facts and the
patterns. Neither file duplicates the other, and neither embeds Wetstone's or
Blackstone's algorithms — those are reached through adapters.
