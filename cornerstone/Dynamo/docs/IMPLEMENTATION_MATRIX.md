# Implementation completeness matrix

Maintained by A12 (integration). See `docs/STATUS.md` for the pre-existing scope
and `docs/DECISION_LOG.md` for governing decisions. **Evidence** column names the
compiled test executable / command. This matrix is updated as facets land; a row
is "complete" only when backed by a passing compiled test, never a stub or
proposal (instructions 87-88).

> **How this is filled (instruction 88).** A12's worktree is a sparse checkout:
> the agent header/test sources live in OTHER agents' worktrees and are absent
> here, so A12 cannot compile them. Evidence below is taken from the agents'
> published `reports/AXX.md` (full compile command + PASS output) and
> `status/AXX.status`. A12 marks a facet **complete (reported)** only when such a
> passing compiled test has been published; **pending** otherwise. The full
> post-merge `ctest` (all agent tests + `integration_demo`) is run by A00, not
> A12 — see the final row. "Do not mark complete without a passing compiled
> test" is honoured strictly.

## Legend

| Status | Meaning |
| --- | --- |
| `complete (reported)` | A passing standalone compiled test is published in `reports/AXX.md` (+ sanitizers where reported); cross-worktree, not recompiled by A12. |
| `delivered (validated)` | A12 docs/build deliverable, validated by `cmake` configure + validation gates; **no compiled C++ test by design** (A12 is integration/docs, not a facet module). |
| `pending` | No passing compiled test published yet (agent working / spawn-pending). |
| `deferred to A00` | Assembled and run only after all branches merge. |

## Matrix (as of 2026-12-03, this integration revision)

| Facet | Agent | Deliverable (header + standalone test) | Capability | Status | Evidence |
| --- | --- | --- | --- | --- | --- |
| Canonical semantic model | A01 | `semantic_ext.hpp`, `semantic_model_test.cpp` | typed model, strict validation, versioning, registry, stable ids | complete (reported) | `g++ -std=c++20 -I host/include host/tests/semantic_model_test.cpp` → **PASS=67 FAIL=0**, clean + ASan/UBSan (reports/A01.md) |
| CCAMR ingestion / profiles | A02 | `ccamr_profile.hpp`, `ccamr_profile_test.cpp` | bounded, capability-restricted declaration ingest + callbacks | complete (reported) | `g++ -std=c++20 -O1 -Wall -Wextra -I host/include host/tests/ccamr_profile_test.cpp` → **ALL PASS (66 checks)**, clean + `-fsanitize=undefined,address` (reports/A02.md) |
| Generic IR generation | A03 | `ir_gen.hpp`, `ir_gen_test.cpp` | builders, type check, structural verifiers, C11 emission (no hardcoded opcodes) | complete (reported) | `ir_gen_test.cpp` → **ALL PASS — A03 ir_gen**, clean + `-fsanitize=undefined,address` (reports/A03.md) |
| Abstract interpretation | A04 | `abstract_analysis.hpp`, `abstract_analysis_test.cpp` | derived transfer functions, lattices, widening, fixed point, budgets | complete (reported) | `abstract_analysis_test.cpp` → **ALL 22 CHECKS PASSED**, no ASan/UBSan findings (reports/A04.md) |
| Rewriting / optimization | A05 | `rewrite_engine.hpp`, `rewrite_engine_test.cpp` | declarative patterns, guards, preservation, proof-gated adoption | complete (reported) | `rewrite_engine_test.cpp` → **34 passed, 0 failed**, sanitizer-clean (reports/A05.md) |
| Proof / translation validation | A06 | `proof_engine.hpp`, `proof_engine_test.cpp`, patch `adapters/proof.cpp` | SMT-LIB2 derivation, typed verdicts, certificate, `expect:sat` fix | complete (reported) | `proof_engine_test.cpp` → **52/52 checks passed, RESULT: PASS**, no sanitizer diagnostics; compiled-library `proof_test.cpp` `expect:sat` fix (reports/A06.md) |
| Synthesis / superoptimization | A07 | `synthesis_engine.hpp`, `synthesis_engine_test.cpp`, patch `adapters/synthesis.cpp` | lazy cost-ordered memoized enumeration, budgets, verified adoption | complete (reported) | `synthesis_engine_test.cpp` → **32 passed, 0 failed**, clean + ASan/UBSan; patched `synthesis_test.cpp` 5 passed (reports/A07.md) |
| Effect system / interpreters | A08 | `effect_interp.hpp`, `effect_interp_test.cpp` | semantics-derived effects, concrete interpreters, definedness | complete (reported) | `g++ -std=c++20 -O1 -Wall -Wextra -I host/include host/tests/effect_interp_test.cpp` → **56 passed, 0 failed**, clean + UBSan/ASan; status `done` (reports/A08.md) |
| Lowering / lifting | A09 | `lowering.hpp`, `lowering_test.cpp` | typed lowering contracts, verified `wave -> threeaddr` lowering | complete (reported) | `lowering_test.cpp` → **ALL PASS (0 failed), 38 PASS**, `-Werror` + ASan/UBSan (reports/A09.md) |
| Facet composition / pipelines | A10 | `pipeline.hpp`, `pipeline_test.cpp` | versioned contracts, typed artifacts, dependency resolution | complete (reported) | `pipeline_test.cpp` → **26 PASS, ALL PASS**, clean + ASan/UBSan/LSan (reports/A10.md) |
| Correctness infrastructure | A11 | `testing.hpp`, `testing_test.cpp`, `dialect_demo_test.cpp` | property/fuzz/differential tests, boundary/adversarial cases | complete (reported) | two standalone tests → **12 checks 0 fail + 22 checks 0 fail**, NO ASan/UBSan (reports/A11.md) |
| Integration / docs / build | A12 | `host/cmake/dynamo_agents.cmake`, docs, `PEBBLE_BINDINGS.yaml` | API consistency, merge order, compatibility, decision log, matrix | delivered (validated) | `cmake -S host -B <build>` configure SUCCESS (full + fragment mini-project); validation gates pass; **no compiled C++ test** (see reports/A12.md) |
| Full integration demo | A00 | `host/tests/integration_demo.cpp` | new dialect acquires all capabilities + verified lowering (instructions 81-83) | deferred to A00 | Assembled and compiled by A00 AFTER all branches merge; no local evidence. `dynamo_agents.cmake` registers it via the allowlist; A00 re-runs cmake + `ctest`. |

## Notes

- **All 11 facet agents (A01..A11) now have a published passing standalone
  compiled test** (`complete (reported)`); only the A12 docs/build row
  (`delivered (validated)`, no C++ test by design) and A00's post-merge
  `integration_demo` remain non-`complete`. Final sign-off is A00's post-merge
  `ctest`.
- **A00's `integration_demo` row.** Owned by A00; it loads the
  `examples/09-wave-dialect` declarations, drives A01..A10 and demonstrates the
  verified `wave -> threeaddr` lowering. It is NOT present in this worktree and
  is NOT claimed to be executed here. A12's `dynamo_agents.cmake` includes
  `integration_demo` in the allowlist so A00's post-merge `cmake` re-run picks it
  up automatically.
- **Merge-order constraint (A06, DECISION_LOG ID-05).** `adapters/proof.cpp`
  `#include`s `<dynamo/proof_engine.hpp>`; both must merge together in A06's
  single commit. A00's full `ctest` verifies the compiled-library patch.
- **Existing (pre-integration) suite.** 38 CTest targets are registered by the
  unmodified `host/CMakeLists.txt`; A12 verified they are listed by
  `ctest -N` on a local full configure (all 38 present, 0 `dynamo.agent.*`
  duplicates). They were **not executed** by A12 (no full build/ctest here).
  `dynamo.ir/v1`, all existing driver verbs and public header signatures are
  unchanged (ADR-005); benchmarking remains opt-in.
- As further agents publish passing tests and A00 runs the post-merge `ctest`,
  A12/A00 update this matrix; final completeness is signed off by A00.
