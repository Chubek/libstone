# 11 — forge-facets: analysis / rewrite / proof / synthesis / pipeline

Part of the **Forge** worked project. This directory is the **data plane** for
the sizable Forge IR: five schema-governed contract documents, one per facet.

| Contract | Protocol | Governs |
| --- | --- | --- |
| `analysis.json` | `dynamo.analysis/v1` | lattice/domain + transfer-function declarations (Constant/Interval/KnownBits) |
| `rewrites.json` | `dynamo.rewrites/v1` | declarative typed S-expression rewrite rules with guards |
| `obligation.json` | `dynamo.obligation.v1` | an SMT-LIB2 equivalence obligation (negated-goal, expect:unsat) |
| `synthesis.json` | `dynamo.synthesis/v1` | a bounded grammar + objective for superoptimization |
| `pipeline.json` | `dynamo.pipeline/v1` | a dependency-aware facet schedule with typed artifacts + certificate gates |

Every contract has a paired `*.schema.json` so `dynamo check 11-forge-facets`
passes. These are **validated documents** (valijson), not executed programs; the
`pipeline.json` schedule is additionally executed by `host/tests/forge_examples_test.cpp`
through `a10::parse_pipeline` / `a10::execute` (a real dependency-resolved,
certificate-gated pipeline run). `Dynamo.toml` pins `dynamo.ir/v1`; benchmarking
stays opt-in.

Pebbles bound (documented, not reimplemented): wetstone + weighstone (analysis),
blackstone + firestone/librewrite + libeqsat (rewrite), headstone/SMTLIB2 + novostone/PCC
(proof), moonstone/supersonic (synthesis), novostone (artifact exchange).
