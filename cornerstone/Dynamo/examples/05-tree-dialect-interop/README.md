# 05 — Tree dialect and multi-Pebble interop

**Status: illustrative.** No equality-saturation engine or cost extractor has
run these files. The costs in `cost.csv` are declared inputs, not measurements.

## What it demonstrates

A **tree-shaped expression dialect** whose analysis and rewrite facets each
bind to a different Pebble. This is the clearest example of Dynamo's rule: an
adapter translates contracts; it does not reimplement the Pebble's algorithm.

| File | Role |
| --- | --- |
| `Dynamo.toml` | IR kind `tree`; analysis and rewrite facets. |
| `treedialect.h` | C11 ABI for tree construction, saturation, extraction and verification. |
| `facets/ir.tree.lua` | Operators, widths, traits and structural invariants. |
| `facets/analysis.tree.lua` | Known-bits, interval and congruence domains. |
| `facets/rewrite.tree.lua` | Equality-saturation rules, limits and extraction objective. |
| `contracts/operators.schema.json` | Schema for the operator table (also governs the YAML canonical JSON view). |
| `contracts/operators.yaml` | The operator table in YAML. |
| `contracts/cost.schema.json` | Schema for the cost table's canonical JSON view. |
| `contracts/cost.csv` | Multidimensional cost contract used by extraction. |

## Pebbles bound

| Concern | Pebble |
| --- | --- |
| Terms and e-graphs | `firestone/libtrs`, `firestone/libeqsat` |
| Dialects and lowering | `flintstone/dialects`, `flintstone/pass` |
| Rewrite kernels | `blackstone/kernels` |
| Exact integer facts | `weighstone/CCINT` |
| Abstract interpretation | `wetstone/abstract-interp` |
| ABI bindings | `tourchstone/xbind` |
| Data plane | `third_party/valijson` |

## Limits

Equational reasoning here is restricted to pure, total expressions. Effectful
operations, traps and compiler-specific undefined behaviour need effect tokens
or directed refinement rules. The `verification = pure-total-only` line in the
rewrite facet is the explicit boundary.

## Planned workflow

```sh
dynamo check
dynamo build
dynamo facet analysis --contract contracts/operators.yaml
dynamo facet rewrite --cost contracts/cost.csv
```

Benchmarking is disabled. When a user asks for measurements, the Mahak profile
supplies the cost data with `provenance: "measured"`; this project's `cost.csv`
remains an authored input.
