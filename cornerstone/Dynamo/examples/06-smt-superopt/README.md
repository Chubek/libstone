# 06 — Bounded SMT superoptimization

**Status: illustrative.** No solver, search or proof checker has run these
files; no candidate has been synthesised or verified.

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

## Planned workflow

```sh
dynamo check
dynamo build
dynamo facet synthesis --grammar contracts/grammar.json
dynamo verify --certificate contracts/equivalence.smt2
```

`dynamo-ir.json` uses this project's `Dynamo.toml` and `grammar.json` as
fixtures when a user asks for measurements, with a `candidates` metric emitted
by the driver as a `MAHAK-METRIC` record.
