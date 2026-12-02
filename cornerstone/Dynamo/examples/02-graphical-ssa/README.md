# 02 — Graphical SSA with a proof obligation

**Status: illustrative.** No driver, solver or generator has run these files.
The certificate verdict is deliberately `unknown`, not `proved`.

## What it demonstrates

A **graphical** control plane whose rewrite facet is gated by a proof facet.
The example shows the full chain: a rewrite rule states preconditions and a
preservation contract; a proof facet emits an SMT-LIB2 refinement obligation;
the result is a proof-carrying certificate with an explicit verdict.

| File | Role |
| --- | --- |
| `Dynamo.toml` | IR kind `graphical`; rewrite and proof facets enabled. |
| `gssa.h` | C11 ABI for graph construction and verification. |
| `facets/ir.gssa.lua` | Nodes, edges, SSA invariants and effect kinds. |
| `facets/rewrite.gssa.lua` | `rooted-dce` and `phi-forward` rules; transactional rewrites. |
| `facets/proof.gssa.lua` | Obligation, verdict vocabulary and certificate target. |
| `contracts/rewrites.schema.json` | Schema for rewrite rules. |
| `contracts/rewrites.json` | Two authored rules. |
| `contracts/refinement.smt2` | The SMT-LIB2 obligation. |
| `contracts/obligation.schema.json`, `obligation.json`, `obligation.disproved.json` | `dynamo.obligation.v1` input contracts the proof adapter discharges (a `proved` and a `disproved` case). |
| `contracts/certificate.schema.json`, `certificate.json` | Proof-carrying output with `verdict: unknown`. |
| `contracts/program.before.json`, `program.after.json` | The two graph endpoints of the obligation. |
| `contracts/program.schema.json` | Schema governing both graph endpoints. |

## Pebbles bound

| Facet | Pebble |
| --- | --- |
| Control plane | `firestone/libir` (`SimpleSSAGraph`, dominance verification) |
| Rewrite | `novostone/QueryBasedIR`, `blackstone/kernels` |
| Proof | `headstone/SMTLIB2`, `novostone/PCC`, `wetstone/verification` |
| Data plane | `third_party/valijson` |

## Truth conditions

`certificate.json` records `unknown` because no solver has discharged the
obligation in this revision. A timeout, an exhausted budget or an unavailable
checker stays `unknown`; it never becomes `proved`. Only a replayed obligation
may upgrade it. The `trusted assumption` verdict exists for declared inputs to
a proof, not for discharged ones.

## Planned workflow

```sh
dynamo check
dynamo build
dynamo facet rewrite --contract contracts/rewrites.json --verify
dynamo verify --certificate contracts/certificate.json
```

Benchmarking is disabled. `dynamo-ir.json` uses this project's `Dynamo.toml`
and `rewrites.json` as fixtures when a user asks for measurements.
