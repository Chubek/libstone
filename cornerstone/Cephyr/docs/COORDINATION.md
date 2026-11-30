# Cephyr multi-agent coordination record

Session: `ses_ddbcf28efffeiT35XuxwZx4BJr`  
Revision: `de4e2401edde52450892424525fa23e0c65b2d9a`  
Manifest schema: `cephyr-coordination-manifest/1`

This is the durable summary of the shared-memory coordination tree that ran the
session. The live tree (`/dev/shm/cephyr-work`) is temporary; this file preserves
the manifest, objectives, milestones and worker records.

## Baseline

```json
{
  "recorded_at": "2026-11-28T22:59:56Z",
  "build_dir": "/mnt/nvme/libstone/build/cephyr-profiles-make",
  "configure": "cmake -S cornerstone/Cephyr -B build/cephyr-profiles-make -DCMAKE_BUILD_TYPE=Release -DLIBSTONE_BUILD_TESTS=ON",
  "build": {
    "command": "cmake --build build/cephyr-profiles-make -j16",
    "status": "success"
  },
  "ctest": {
    "command": "ctest --test-dir build/cephyr-profiles-make --output-on-failure -j16",
    "passed": 57,
    "failed": 7,
    "total": 64,
    "failures": {
      "cephyr.c-api": "cross-target assembler case needs aarch64-linux-gnu-ld (absent)",
      "cephyr.driver": "cross DSO cases need aarch64/riscv64 ld (absent)",
      "cephyr.c11-rv64-soft-fp": "requires riscv64-linux-gnu-gcc (absent)",
      "cephyr.c11-rv64-long-double": "requires riscv64-linux-gnu-gcc (absent)",
      "cephyr.c11-aarch64-long-double": "requires aarch64-linux-gnu-gcc (absent)",
      "cephyr.libc": "stdlib/build.sh needs aarch64-linux-gnu-gcc (absent)",
      "cephyr.installed-api": "REAL BUG: cmake --install cannot find CMakeFiles/CMakeRelink.dir/sandstone-as"
    }
  },
  "environment_gaps": [
    "aarch64-linux-gnu-gcc",
    "aarch64-linux-gnu-ld",
    "riscv64-linux-gnu-gcc",
    "riscv64-linux-gnu-ld"
  ],
  "note": "Coordination tree was recreated after a host restart cleared /dev/shm; repository work is intact."
}
```

## Global objectives

1. Preserve the existing working AMD64/AArch64/RV64IM compilation paths and public APIs.
2. Strengthen the Sea-of-Nodes MIR and Archon backend rather than replacing them.
3. Add only functionality that is implemented, integrated and exercised by a real Cephyr path.
4. Reject unsupported cases explicitly; never present stubs or unexecuted tests as complete.
5. Keep optional dependency boundaries and standalone compilation working.
6. Record honest evidence for every claim in IMPLEMENTATION_REPORT.md.

## Integration milestones

| id | name | depends on | workers |
| --- | --- | --- | --- |
| M1 | frontend-and-hir | - | WorkerFred, WorkerBob |
| M2 | mir-contracts | M1 | WorkerGeorge, WorkerDiana |
| M3 | analyses-and-factir | M2 | WorkerAlice, WorkerBob |
| M4 | qml-and-optimisation | M3 | WorkerCharlie, WorkerDiana, WorkerIrene |
| M5 | native-lowering | M2 | WorkerFrank, WorkerGrace, WorkerEdward |
| M6 | runtime-and-sdk | M1, M5 | WorkerHenry, WorkerLouis, WorkerJack |
| M7 | build-and-incremental | M5 | WorkerKate |
| M8 | whole-system-verification | M1, M2, M3, M4, M5, M6, M7 | WorkerMary |

## Agreed interfaces

| interface | agreement |
| --- | --- |
| hir | src/declarations.hpp + src/semantics.cpp resolved declarations. |
| mir | cephyr::mir Graph in CephyrMIRModel.hpp; verification via src/mir_verify.h. |
| factir | FactIR.hpp header-only relations; deterministic ordering; proof status tag. |
| pass_manager | QML orchestrator (qml/Orchestrator.qml) plus Cephyr.toml [profiles]. |
| target_description | Archon stdspec packages + native-packages/{AMD64,AArch64,RISCV64IM}/provider.archdb. |
| abi | triples/*.toml + src/target.cpp classification; documented in docs/ABI.md. |
| diagnostics | Syren diagnostics through cephyr/diagnostics.hpp with stable codes. |
| verification | tests/factir_proof.cpp + FactIR proof status; UNKNOWN is never success. |

## Worker records

### WorkerFred — `COMPLETE`

**Mission.** C11 frontend, AST, semantic analysis and language conformance (ucpp + cparser-iso11).

**Goals.**
- Build a clause-indexed positive/negative C11 conformance suite under tests/c11_conformance/.
- Cover declaration, type-checking, initialisation, scope, linkage and expression rules.
- Report every rejected or unsupported C11 clause explicitly.

**Approach.** Drive the built driver with -fsyntax-only / --emit-ast=json; add fixtures plus a runner.

**Owned paths.**
- `cornerstone/Cephyr/tests/c11_conformance/**`
- `cornerstone/Cephyr/tests/test_c11_conformance.py`
- `cornerstone/Cephyr/docs/C11_CONFORMANCE.md`

**Dependencies.** WorkerFrank, WorkerHenry

**Acceptance tests.**
- `python3 tests/test_c11_conformance.py --cephyr build/cephyr-profiles-make/cephyr`

### WorkerGeorge — `COMPLETE`

**Mission.** Cephyr HIR, Sea-of-Nodes MIR, SSA and memory representation.

**Goals.**
- Add structural verification contracts to the MIR verifier.
- Reject malformed graphs with precise diagnostics; keep existing tests green.
- Document the contracts in docs/MIRModel.md.

**Approach.** Extend the verifier API additively and test both wire and graph entry points.

**Owned paths.**
- `cornerstone/Cephyr/src/mir_verify.c`
- `cornerstone/Cephyr/src/mir_verify.h`
- `cornerstone/Cephyr/tests/test_mir_verify_contracts.py`
- `cornerstone/Cephyr/docs/MIRModel.md`

**Dependencies.** WorkerAlice, WorkerDiana

**Acceptance tests.**
- `python3 tests/test_mir_verify_contracts.py`
- `ctest -R 'cephyr.mir|mir-model'`

### WorkerAlice — `COMPLETE`

**Mission.** Wetstone static analysis and advanced compiler analyses.

**Goals.**
- Add a sound, bounded analysis check with an explicit budget.
- Report through Syren diagnostics with stable codes; never claim completeness.
- Add adversarial C fixtures that must and must not trigger the check.

**Approach.** Read moonstone_analysis.cpp; add one provably sound check plus tests.

**Owned paths.**
- `cornerstone/Cephyr/src/moonstone_analysis.cpp`
- `cornerstone/Cephyr/src/moonstone_analysis.hpp`
- `cornerstone/Cephyr/tests/test_moonstone_analysis_checks.py`

**Dependencies.** WorkerGeorge, WorkerBob

**Acceptance tests.**
- `python3 tests/test_moonstone_analysis_checks.py`

### WorkerBob — `COMPLETE`

**Mission.** FactIR, Datalog, CCDB and relational compiler knowledge.

**Goals.**
- Extend FactIR.hpp with typed relations and proof-status tagging.
- Keep the header-only API source-compatible; deterministic export ordering.
- Document the new relations and add tests.

**Approach.** Additive C++20 header additions plus a compiling consumer test.

**Owned paths.**
- `cornerstone/Cephyr/FactIR.hpp`
- `cornerstone/Cephyr/docs/FactIR.md`
- `cornerstone/Cephyr/tests/test_factir_relations.py`

**Dependencies.** WorkerAlice, WorkerCharlie

**Acceptance tests.**
- `python3 tests/test_factir_relations.py`
- `ctest -R cephyr.factir`

### WorkerCharlie — `COMPLETE`

**Mission.** QML, LLSynth, declarative optimisation and pass orchestration.

**Goals.**
- Add a real QML pass composing existing passes with an analysis requirement.
- Document the pass sequence of each optimisation profile.
- Test the pass runs through the actual driver.

**Approach.** Data-driven QML rules only; no C++ changes.

**Owned paths.**
- `cornerstone/Cephyr/qml/**`
- `cornerstone/Cephyr/docs/OPTIMIZATION.md`
- `cornerstone/Cephyr/tests/test_qml_pipeline.py`

**Dependencies.** WorkerDiana, WorkerBob

**Acceptance tests.**
- `python3 tests/test_qml_pipeline.py`
- `ctest -R qml`

### WorkerDiana — `COMPLETE`

**Mission.** Scalar, memory, control-flow, loop and interprocedural optimisation.

**Goals.**
- Add a genuinely new MIR rewrite pass as a data-driven rule.
- Prove the rule and add negative tests.
- Register the rule and document it.

**Approach.** Inspect the mirror catalog; add rules and tests only.

**Owned paths.**
- `cornerstone/Cephyr/mir/*.mirpass`
- `cornerstone/Cephyr/tests/test_mir_passes_new.py`
- `cornerstone/Cephyr/docs/MIRModel.md`

**Dependencies.** WorkerGeorge, WorkerIrene

**Acceptance tests.**
- `python3 mir/test_catalog.py`
- `ctest -R 'cephyr.real-bits|cephyr.mir'`

### WorkerEdward — `COMPLETE`

**Mission.** Automatic vectorisation, SIMD and parallelism analysis.

**Goals.**
- Audit what vectorisation support exists and document the boundary.
- Make unsupported requests fail explicitly; test the rejection.
- Do not add a fake vectoriser.

**Approach.** Search for vector handling; document the boundary and test real behaviour.

**Owned paths.**
- `cornerstone/Cephyr/docs/VECTORIZATION.md`
- `cornerstone/Cephyr/tests/test_vectorize_rejection.py`

**Dependencies.** WorkerFrank, WorkerJack

**Acceptance tests.**
- `python3 tests/test_vectorize_rejection.py`

### WorkerFrank — `COMPLETE`

**Mission.** Archon backend generation, ABI lowering and machine instruction selection.

**Goals.**
- Add ABI conformance tests for aggregates, variadics and FP on all targets.
- Record any ABI defect; fix only local target-description issues.

**Approach.** Model on the record-ABI test; skip cleanly without cross toolchains.

**Owned paths.**
- `cornerstone/Cephyr/tests/test_cephyr_abi_aggregates.py`
- `cornerstone/Cephyr/docs/ABI.md`

**Dependencies.** WorkerFred, WorkerGrace, WorkerMary

**Acceptance tests.**
- `python3 tests/test_cephyr_abi_aggregates.py --cephyr build/cephyr-profiles-make/cephyr`

### WorkerGrace — `COMPLETE`

**Mission.** Machine scheduling, register allocation, assembly and linking.

**Goals.**
- Fix the install defect where cmake --install needs a CMakeRelink.dir artifact.
- Verify cephyr.installed-api passes.
- Add a regression test that runs cmake --install into a scratch prefix.

**Approach.** Install built tool files directly; re-run the installed-api test.

**Owned paths.**
- `cornerstone/Cephyr/cmake/NativeTools.cmake`
- `cornerstone/Cephyr/tests/test_install_packaging.py`

**Dependencies.** WorkerKate, WorkerMary

**Acceptance tests.**
- `cmake --install <dir>/build --prefix <dir>/stage`
- `ctest -R cephyr.installed-api`

### WorkerHenry — `COMPLETE`

**Mission.** Cephyr libc, compiler runtime, threading and operating-system interfaces.

**Goals.**
- Audit stdlib/include against mandatory C11 library clauses; list missing facilities.
- Implement the highest-value missing mandatory facilities testable on AMD64.
- Add tests that exercise new functions through a real Cephyr-compiled program.

**Approach.** Work in stdlib/src and stdlib/include; classify unsupported facilities explicitly.

**Owned paths.**
- `cornerstone/Cephyr/stdlib/src/**`
- `cornerstone/Cephyr/stdlib/include/**`
- `cornerstone/Cephyr/stdlib/README.md`
- `cornerstone/Cephyr/tests/test_cephyr_libc_gaps.py`

**Dependencies.** WorkerFred, WorkerGrace, WorkerJack

**Acceptance tests.**
- `stdlib/build.sh <out>`
- `ctest -R cephyr.libc`

### WorkerIrene — `COMPLETE`

**Mission.** Proof-carrying compilation, translation validation and superoptimisation.

**Goals.**
- Extend the proof test with additional verified identities and explicit proof status.
- Ensure UNKNOWN is never reported as success.
- Document the proof-status contract.

**Approach.** Add cases and negative cases to factir_proof.cpp.

**Owned paths.**
- `cornerstone/Cephyr/tests/factir_proof.cpp`
- `cornerstone/Cephyr/docs/PROOFS.md`

**Dependencies.** WorkerDiana, WorkerBob

**Acceptance tests.**
- `ctest -R factir-proof`

### WorkerJack — `COMPLETE`

**Mission.** Prolific profiling, CostCC, speculative optimisation and PGO.

**Goals.**
- Audit existing profiling/cost support and document what is implemented.
- Make profile flags behave explicitly and test the actual behaviour.
- Do not claim PGO that is not implemented.

**Approach.** Search for profile handling; document and test real behaviour.

**Owned paths.**
- `cornerstone/Cephyr/docs/PROFILING.md`
- `cornerstone/Cephyr/tests/test_profile_flags.py`

**Dependencies.** WorkerHenry, WorkerEdward

**Acceptance tests.**
- `python3 tests/test_profile_flags.py`

### WorkerKate — `COMPLETE`

**Mission.** Incremental compilation, LTO, parallel execution and build infrastructure.

**Goals.**
- Audit the incremental cache and document its schema and failure modes.
- Add a cache-correctness test.
- Verify a standalone Cephyr configure works and document required options.

**Approach.** Read cache.cpp and config extensions; add tests.

**Owned paths.**
- `cornerstone/Cephyr/tests/test_incremental_cache.py`
- `cornerstone/Cephyr/docs/INCREMENTAL.md`

**Dependencies.** WorkerGrace, WorkerMary

**Acceptance tests.**
- `python3 tests/test_incremental_cache.py --cephyr build/cephyr-profiles-make/cephyr`

### WorkerLouis — `COMPLETE`

**Mission.** SDK, language interoperability, plugins and developer experience.

**Goals.**
- Add one genuinely useful, versioned addition to the C SDK preserving ABI safety.
- Update SDK.md and the C/C++ tests.
- Add a Python binding test if the layer exposes it.

**Approach.** Read Cephyr.h, sdk.cpp, embedding.cpp; additive changes only.

**Owned paths.**
- `cornerstone/Cephyr/include/cephyr/Cephyr.h`
- `cornerstone/Cephyr/src/sdk.cpp`
- `cornerstone/Cephyr/tests/sdk.c`
- `cornerstone/Cephyr/SDK.md`

**Dependencies.** WorkerBob, WorkerMary

**Acceptance tests.**
- `ctest -R 'cephyr.sdk|cephyr.c-api'`

### WorkerMary — `COMPLETE`

**Mission.** Testing, benchmarking, compatibility and independent quality assurance.

**Goals.**
- Independently verify the baseline and every worker's acceptance claims.
- Build the regression matrix marking environment-skips explicitly.
- Reject unsupported completion claims and write the audit report.

**Approach.** Run ctest per configuration, capture logs and write tests/QA_REPORT.md.

**Owned paths.**
- `cornerstone/Cephyr/tests/QA_REPORT.md`
- `cornerstone/Cephyr/tests/qa_matrix.py`

**Dependencies.** all workers

**Acceptance tests.**
- `python3 tests/qa_matrix.py --build build/cephyr-profiles-make`


## Verification record

| configuration | command | result |
| --- | --- | --- |
| baseline | `ctest --test-dir build/cephyr-profiles-make -j8` | 57/64 (7 failures: 6 environment, 1 product) |
| Cephyr-only final | `ctest --test-dir build/cephyr-session -j8` | 70/76, 0 product failures, 6 environment failures |
| aggregate root final | `ctest --test-dir build/libstone-root -R ^cephyr -j8` | 71/77, 0 product failures, 6 environment failures |

Final manifest status: every worker `COMPLETE`; the results block records the
two verified configurations, the one product defect fixed, the four product
defects found and left unfixed (documented in `IMPLEMENTATION_REPORT.md`), and
the twelve new regression suites.
