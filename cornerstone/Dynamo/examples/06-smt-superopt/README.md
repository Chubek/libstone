# 06 — Bounded SMT superoptimization

**Status: partly executable.** The synthesis grammar contract
(`contracts/grammar.json`) is executed by the synthesis facet adapter against
real `headstone/SMTLIB2`; the remaining files (the objective, the standalone
`equivalence.smt2` script and the facet profiles) are illustrative and are not
executed by any solver or proof checker.

## What it demonstrates

The synthesis facet in isolation, and its gate: the proof facet. SMT-based
superoptimization searches for a program that is semantically equivalent to an
existing program while minimising an objective such as instruction count or
latency. SMT-LIB2 expresses the semantics, constraints and obligations; the
solver reasons; Dynamo orchestrates the search.

| File | Role |
| --- | --- |
| `Dynamo.toml` | Synthesis and proof facets enabled; benchmarking disabled. |
| `superopt.h` | C11 ABI for search, candidates and verdicts. |
| `facets/ir.superopt.lua` | Word type, grammar, semantics and observables. |
| `facets/synthesis.superopt.lua` | CEGIS algorithm, grammar bounds, objective, preserved properties. |
| `facets/proof.superopt.lua` | Obligation, verdicts, `accept_only: proved`. |
| `contracts/grammar.schema.json`, `grammar.json` | The bounded instruction grammar. |
| `contracts/equivalence.smt2` | The equivalence obligation. |
| `contracts/objective.schema.json` | Schema for the optimization objective. |
| `contracts/objective.yaml` | Weighted multidimensional cost objective. |

## Pebbles bound

| Concern | Pebble |
| --- | --- |
| SMT scripts and solving | `headstone/SMTLIB2`, `third_party/satie` |
| Instruction semantics | `sandstone/archml`, `cornerstone/Archon` |
| Selection cost | `firestone/libisel`, `novostone/CostCC` |
| Proof-carrying output | `novostone/PCC` |
| Data plane | `third_party/valijson` |

## Truth conditions

`accept_only` is `proved`. A timeout, an exhausted budget or an unavailable
solver yields `unknown`, which is never promoted. An `unknown` cost in
`objective.yaml` stays explicitly unknown rather than silently becoming zero.
Architectural undefined behaviour and compiler-IR poison remain distinct
concepts; this example restricts itself to pure modular 64-bit arithmetic.

## Workflow

```sh
dynamo check
dynamo build
dynamo facet synthesis --run --contract contracts/grammar.json
dynamo verify --certificate contracts/equivalence.smt2   # planned
```

`dynamo facet synthesis --run --contract contracts/grammar.json` runs the
bounded search through `headstone/SMTLIB2` and prints the checked candidate:
for this contract it reports `proved` with `ADDI(x, 1)`, expression
`(bvadd x (_ bv1 64))`. The candidate is reported with its own verification
verdict; nothing is adopted automatically.

`dynamo-ir.json` uses this project's `Dynamo.toml` and `grammar.json` as
fixtures when a user asks for measurements, with a `candidates` metric emitted
by the driver as a `MAHAK-METRIC` record.
