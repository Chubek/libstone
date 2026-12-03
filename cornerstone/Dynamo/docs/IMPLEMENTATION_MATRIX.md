# Implementation completeness matrix

Maintained by A12 (integration). See `docs/STATUS.md` for the pre-existing scope
and `docs/DECISION_LOG.md` for governing decisions. **Evidence** column names the
compiled test executable / command. This matrix is updated as facets land; a row is
"complete" only when backed by a passing compiled test, never a stub or proposal
(instructions 87-88).

| Facet | Agent | Deliverable (header + standalone test) | Capability | Status | Evidence |
| --- | --- | --- | --- | --- | --- |
| Canonical semantic model | A01 | `semantic_ext.hpp`, `semantic_model_test.cpp` | typed model, strict validation, versioning, registry, stable ids | pending | — |
| CCAMR ingestion / profiles | A02 | `ccamr_profile.hpp`, `ccamr_profile_test.cpp` | bounded, capability-restricted declaration ingest + callbacks | pending | — |
| Generic IR generation | A03 | `ir_gen.hpp`, `ir_gen_test.cpp` | builders, type check, structural verifiers, C11 emission (no hardcoded opcodes) | pending | — |
| Abstract interpretation | A04 | `abstract_analysis.hpp`, `abstract_analysis_test.cpp` | derived transfer functions, lattices, widening, fixed point, budgets | pending | — |
| Rewriting / optimization | A05 | `rewrite_engine.hpp`, `rewrite_engine_test.cpp` | declarative patterns, guards, preservation, proof-gated adoption | pending | — |
| Proof / translation validation | A06 | `proof_engine.hpp`, `proof_engine_test.cpp`, patch `adapters/proof.cpp` | SMT-LIB2 derivation, typed verdicts, certificate, `expect:sat` fix | pending | — |
| Synthesis / superoptimization | A07 | `synthesis_engine.hpp`, `synthesis_engine_test.cpp`, patch `adapters/synthesis.cpp` | lazy cost-ordered memoized enumeration, budgets, verified adoption | pending | — |
| Effect system / interpreters | A08 | `effect_interp.hpp`, `effect_interp_test.cpp` | semantics-derived effects, concrete interpreters, definedness | pending | — |
| Lowering / lifting | A09 | `lowering.hpp`, `lowering_test.cpp` | typed lowering contracts, verified `wave -> threeaddr` lowering | pending | — |
| Facet composition / pipelines | A10 | `pipeline.hpp`, `pipeline_test.cpp` | Dynamo.toml-driven schedules, typed artifacts, dependency resolution | pending | — |
| Correctness infrastructure | A11 | `testing.hpp`, `testing_test.cpp`, `dialect_demo_test.cpp` | property/fuzz/differential tests, boundary/adversarial cases | pending | — |
| Integration / docs / build | A12 | `host/cmake/dynamo_agents.cmake`, docs, `PEBBLE_BINDINGS.yaml` | API consistency, merge order, compatibility, decision log, matrix | pending | — |
| Full integration demo | A00 | `host/tests/integration_demo.cpp` | new dialect acquires all capabilities + verified lowering (instructions 81-83) | pending | — |

Existing (pre-integration): 38 CTest targets pass on `master` @ 21195f7c8
(`ctest --test-dir build/dynamo`). Benchmarking remains opt-in.
