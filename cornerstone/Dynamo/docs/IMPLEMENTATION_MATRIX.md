# Implementation completeness matrix (FINAL — signed off by A00, 2026-12-03)

See `docs/STATUS.md` for the full supported scope, `docs/DECISION_LOG.md` for
governing decisions, and `docs/FINAL_REPORT.md` for the evidence-backed release
report. A row is **complete** only when backed by a passing compiled test that
A00 recompiled and ran on the merged tree — never a stub, placeholder or proposal
(instructions 87-88).

## How this was verified (post-merge, by A00)

All twelve agent branches were merged into `master` with **zero conflicts**
(disjoint ownership). A00 then ran a fresh CMake configure, a full build, the
complete CTest suite, and an ASan/UBSan standalone pass:

- `cmake -S host -B build/dynamo-final` → configure OK
- `cmake --build build/dynamo-final -j4` → build OK (includes the patched
  `adapters/proof.cpp` / `adapters/synthesis.cpp` in `ldynamo`)
- `ctest --test-dir build/dynamo-final` → **51/51 PASS** (38 pre-existing + 13
  new `dynamo.agent.*` targets); confirms backwards compatibility
- Sanitizer standalone pass (`-fsanitize=undefined,address`) over all 13 NEW
  tests → **13/13 clean, 0 diagnostics**
- `dynamo check examples/09-wave-dialect` → **PASS** (dynamo.ir/v1 clean)
- `integration_demo` → **39/39 PASS**, warning-free under `-Werror`

**Fix round W1–W3 (second integration):** a second fresh build
(`build/dynamo-fix`) after the three fix-worker merges passes **57/57** CTest
targets (51 above + 5 new standalone tests + 1 `dynamo.semantic-cli`), the
`dynamo semantic` verb returns a valid report, and all 5 new tests are
ASan/UBSan-clean. Details in `docs/FINAL_REPORT.md` §8.

## Legend

| Status | Meaning |
| --- | --- |
| `complete (verified)` | A00 recompiled and ran its standalone test on the merged tree (clean + sanitizers), AND it passes in the full CTest suite. |
| `delivered (validated)` | Docs/build deliverable; validated by CMake configure + gate checks; no C++ unit test by design. |

## Matrix (final)

| Facet | Agent | Deliverable | Capability | Status | Evidence (post-merge) |
| --- | --- | --- | --- | --- | --- |
| Canonical semantic model | A01 | `semantic.hpp` (frozen, A00) + `semantic_ext.hpp`, `semantic_model_test.cpp` | typed representation-independent model, deterministic (de)serialization, stable ids, versioning, strict validation, registry, queries | complete (verified) | `dynamo.agent.semantic_model_test` PASS (67/0); sanitizer clean; `integration_demo` 5 A01 checks |
| CCAMR ingestion / profiles | A02 | `ccamr_profile.hpp`, `ccamr_profile_test.cpp` | bounded, immutable, capability-restricted ingest + callbacks; explicit rejection | complete (verified) | `dynamo.agent.ccamr_profile_test` PASS (66/0); sanitizer clean |
| Generic IR generation | A03 | `ir_gen.hpp`, `ir_gen_test.cpp` | builders, type check, structural verifiers, standalone C11 emission (no hardcoded opcodes) | complete (verified) | `dynamo.agent.ir_gen_test` PASS (37 checks + C11 consumer compiles); sanitizer clean |
| Abstract interpretation | A04 | `abstract_analysis.hpp`, `abstract_analysis_test.cpp` | transfer functions derived from SemExpr, lattices, widening, fixed point, budgets | complete (verified) | `dynamo.agent.abstract_analysis_test` PASS (22/0); sanitizer clean |
| Rewriting / optimization | A05 | `rewrite_engine.hpp`, `rewrite_engine_test.cpp` | declarative patterns, guards, preservation, proof-gated adoption | complete (verified) | `dynamo.agent.rewrite_engine_test` PASS (34/0); sanitizer clean |
| Proof / translation validation | A06 | `proof_engine.hpp`, `proof_engine_test.cpp`, patch `adapters/proof.cpp` + `proof_test.cpp` | SMT-LIB2 derivation, typed verdicts, certificates, `expect:sat` fix | complete (verified) | `dynamo.agent.proof_engine_test` PASS (52/0); existing `dynamo.proof` PASS with patched adapter; sanitizer clean |
| Synthesis / superoptimization | A07 | `synthesis_engine.hpp`, `synthesis_engine_test.cpp`, patch `adapters/synthesis.cpp` | lazy cost-ordered memoized enumeration, shared budgets, verified adoption | complete (verified) | `dynamo.agent.synthesis_engine_test` PASS (32/0); existing `dynamo.synthesis` PASS with patched adapter; sanitizer clean |
| Effect system / interpreters | A08 | `effect_interp.hpp`, `effect_interp_test.cpp` | semantics-derived effects, concrete interpreters (no opcode switch), definedness | complete (verified) | `dynamo.agent.effect_interp_test` PASS (56/0); sanitizer clean |
| Lowering / lifting | A09 | `lowering.hpp`, `lowering_test.cpp` | typed lowering contracts, VERIFIED `wave -> threeaddr` lowering | complete (verified) | `dynamo.agent.lowering_test` PASS (38/0, `-Werror`+sanitizers); 11 checkable certificates |
| Facet composition / pipelines | A10 | `pipeline.hpp`, `pipeline_test.cpp` | Dynamo.toml/pipeline.json schedules, typed artifacts, dependency resolution, invalidation | complete (verified) | `dynamo.agent.pipeline_test` PASS (26/0); sanitizer clean |
| Correctness infrastructure | A11 | `testing.hpp`, `testing_test.cpp`, `dialect_demo_test.cpp` | property/fuzz/differential tests, boundary/adversarial cases | complete (verified) | `dynamo.agent.testing_test` + `dynamo.agent.dialect_demo_test` PASS; sanitizer clean |
| Integration / docs / build | A12 | `host/cmake/dynamo_agents.cmake`, docs, `PEBBLE_BINDINGS.yaml` | API consistency, merge order, compatibility, decision log, matrix | delivered (validated) | CMake configure SUCCESS; 13 agent targets registered; validation gates pass (reports/A12.md) |
| Full cross-engine demo (capstone) | A00 | `host/tests/integration_demo.cpp` | new dialect acquires all capabilities + verified lowering + A10 safety gate (instructions 81-83) | complete (verified) | `dynamo.agent.integration_demo` PASS; standalone `-Werror` build → **39/39 PASS**; sanitizer clean |
| Driver CLI reachability | W1 | `semantic_host.hpp`, `semantic_tool.cpp`, `semantic_host_test.cpp`, `semantic_cli.py`, `dynamo semantic` verb | canonical model reachable from the standalone driver; additive, all verbs preserved | complete (verified) | `dynamo.agent.semantic_host_test` PASS (20/20); `dynamo.semantic-cli` PASS (4/4); sanitizer clean |
| Proof solver/discharge depth | W2 | `proof_engine.hpp` (+), `proof_discharge_test.cpp` | interchangeable `SolverFn`, sound non-reflexive canonicalization, typed verdicts; `prove_equivalence` unchanged | complete (verified) | `dynamo.agent.proof_discharge_test` PASS (61/61); existing `proof_engine_test` 52/52 intact; sanitizer clean |
| Verifier-gated synthesis | W2 | `synthesis_engine.hpp` (+), `synthesis_discharge_test.cpp` | adopts non-reflexive candidates on a proof-grade verifier; `synthesize` unchanged | complete (verified) | `dynamo.agent.synthesis_discharge_test` PASS (38/38); existing `synthesis_engine_test` 32/32 intact; sanitizer clean |
| Bidirectional lift / richer lowering / canonical ingest | W3 | `lowering.hpp` (+), `ccamr_profile.hpp` (+), `lowering_ext_test.cpp`, `ccamr_ext_test.cpp`, `docs/16-…scope.md` | `lift()` round-trip, memory/state/call/sequence correspondences, `ingest_semantic_model`, precise native-decoding scope | complete (verified) | `dynamo.agent.lowering_ext_test` PASS (30/30); `dynamo.agent.ccamr_ext_test` PASS (21/21); existing tests intact; sanitizer clean |

## Capstone evidence (instructions 81-83)

`examples/09-wave-dialect/` adds the `wave` predicated-dataflow IR using **only
public semantic declarations** (`dialect.sem.json`, protocol
`dynamo.semantic-model/v1`) with **no hardcoded Dynamo C++ opcode entry**.
`integration_demo.cpp` demonstrates that, on one canonical model, the dialect
acquires interpretation (A08), analysis (A04), rewriting (A05), proof (A06),
synthesis (A07), IR generation/type-check (A03), ingestion (A02) and registry
(A01), and **verified lowering** to the distinct `threeaddr` linear IR (A09),
with proof-grade, independently-checkable certificates. Differential/bounded
checks are explicitly labelled evidence, not universal proof. Mahak benchmarking
remains opt-in and was not triggered.

## Sizable worked project — Forge examples (examples 10–12)

Three further example directories form **one sizable, coherent project** (see
`examples/README.md`): `10-forge-ir` (a 34-operation typed integer core IR in a
single public `.sem.json` declaration), `11-forge-facets` (five schema-governed
analysis/rewrite/proof/synthesis/pipeline contracts), and `12-forge-lowering`
(a three-level graph/SSA → linear → stack-VM IR stack with typed lowering
contracts and a bidirectional `lift()` round trip). All three are valid
`dynamo.ir/v1` projects (`dynamo check` PASS) driven by public declarations.

| Artifact | Status | Evidence |
| --- | --- | --- |
| `forge.sem.json` / `mirth.sem.json` / `stackvm.sem.json` | complete (verified) | `dynamo semantic` → 34/34/22 ops, `validation_ok=true`; `a01::validate_strict` ok |
| Data-plane + lowering contracts | delivered (validated) | `dynamo check` PASS on all 3 projects; paired strict-audit-safe schemas |
| `host/tests/forge_examples_test.cpp` | complete (verified) | `dynamo.agent.forge_examples_test` **29/29 PASS**, ASan/UBSan-clean — drives A01–A11 over the declarations |
| `host/tests/forge_examples_cli.py` | complete (verified) | `dynamo.forge-examples-cli` PASS — `dynamo semantic` on all 3 declarations |

Facet Lua files are labelled declarative companions and data-plane contracts are
validated documents (not executed); `pipeline.json` is additionally executed by
the C++ test. Native/binary decoding is NOT claimed. With these two targets the
fresh build passes **59/59** CTest (57 + 2). Details in
[FINAL_REPORT.md](FINAL_REPORT.md) §9.
