# Architectural decision log

Decisions are made in the transient coordination memory
(`/dev/shm/dynamo/<run-id>/decisions/`) and mirrored here because shared memory
is transient (instruction 16). Maintained by A12; seeded by A00. ADR-001…ADR-005
were accepted by A00 (principal architect) on **2026-12-03**; ADR-006 records the
**scope of completion round 1** (2026-12-05) and is a round decision, not an
architectural change from A00. This log is the persistent record; new decisions
are appended here with status and date.

## ADRs

| ADR | Title | Status | Date |
| --- | --- | --- | --- |
| ADR-001 | Canonical semantic model as the single authoritative source (`dynamo::sem::SemanticModel`, `semantic.hpp`) | Accepted | 2026-12-03 |
| ADR-002 | Header-only, independently-compilable facet modules (parallel-safe) | Accepted | 2026-12-03 |
| ADR-003 | Strongly typed verdicts + versioned, independently checkable certificates; fix `expect:sat` | Accepted | 2026-12-03 |
| ADR-004 | Resource budgets across generation and verification; lazy bounded synthesis; UB-free modular arithmetic | Accepted | 2026-12-03 |
| ADR-005 | Backwards compatibility with `dynamo.ir/v1`; new IR via public declarations; verified lowering; opt-in benchmarking | Accepted | 2026-12-03 |
| ADR-006 | Completion round 1 scope: eight parallel workers target P0 plus the P1 next milestone; P2–P6 remain open | Recorded | 2026-12-05 |

### One-line details (mirrored from `$ROOT/decisions/ADR-00N.md`)

- **ADR-001.** Freeze a header-only, representation-independent
  `dynamo::sem::SemanticModel` (`host/include/dynamo/semantic.hpp`, protocol
  `dynamo.semantic-model/v1`, `kModelVersion 1.0.0`); every downstream engine
  consumes it and no competing opcode catalogue is kept. Consequence: adding an
  IR is a data declaration, and semantics drive interpretation / analysis /
  rewrite / proof / synthesis / lowering uniformly.
- **ADR-002.** Each facet is a HEADER-ONLY C++20 module
  (`host/include/dynamo/<mod>.hpp`) plus a standalone
  `host/tests/<mod>_test.cpp` that includes only `semantic.hpp` + its own header;
  agents live in distinct `dynamo::sem::aXX` namespaces to avoid ODR collisions.
  Consequence: disjoint, conflict-free ownership and single-`g++` isolation
  tests; A00 assembles the cross-engine integration test after merge.
- **ADR-003.** Strongly typed enums (`Verdict`, `AnalysisStatus`,
  `RewriteStatus`, `SynthesisStatus`, `Truth`); `proved`/`certified` only from a
  discharged obligation or a sound fast path (reflexivity / canonical-form
  equality); `unknown`, timeout, solver-unknown, malformed/missing certificate
  and unsupported semantics are NEVER proof-grade; `Conditional` and
  `TrustedAssumption` are distinct from `Proved`. `Certificate` is versioned
  (`dynamo.certificate/v1`) with recomputable, independently checkable evidence.
  Consequence: A06 fixes `adapters/proof.cpp`; A05/A07/A09 gate adoption on
  certificates; A11 rejects unknown/timeout/tampered certificates.
- **ADR-004.** A shared `Budget{max_steps,max_candidates,max_nodes,max_depth}`
  is threaded through evaluation, ingestion (A02), analysis (A04), synthesis
  (A07), rewriting (A05), proof (A06) and lowering (A09); generation and
  verification share one global budget. A07 replaces eager recursive
  materialization with lazy, cost-ordered, memoized enumeration + semantic
  hashing + canonicalization + counterexample reuse + pruning (also patches
  `adapters/synthesis.cpp`). Exhaustion yields conservative `Unknown`/`Error`,
  never a silently partial or "proved" result; all arithmetic is modular and
  UB-free (instruction 75).
- **ADR-005.** Preserve `dynamo.ir/v1` schema keys, all existing public headers'
  existing signatures and every existing standalone driver verb
  (`init/check/build/facet/verify/doc/bench`); ADD only. The `wave` IR is added
  purely through `examples/09-wave-dialect/*.sem.json` public declarations +
  contracts, with `Dynamo.toml` pinning `dynamo.ir/v1` and
  `benchmark.enabled=false`. Verified lowering `wave (dataflow) -> threeaddr
  (linear)` carries proof-grade certificates. Deterministic outputs and
  standalone generated C11 consumers are preserved (A03). Mahak benchmarking
  stays opt-in. Final completeness is recorded in
  [IMPLEMENTATION_MATRIX.md](IMPLEMENTATION_MATRIX.md); decisions are mirrored
  into repo docs because shared memory is transient.
- **ADR-006.** Round 1 of the completion plan runs **eight parallel workers**
  against two targets only: **P0** ("Establish a reproducible correctness
  baseline") and the **P1 next milestone** ("run a user-authored strict
  schedule through the public driver, bind every transformation to its actual
  inputs and outputs, and independently replay the resulting report in a fresh
  process"). **P2–P6 remain open** and are not claimed as started. Reasoning:
  P0's exit gate is measurable inside one round (suite results plus a regression
  per reproduced discrepancy), and P1 is the milestone `COMPLETION.md` already
  names next; P2 (facet callback ABI), P3 (quantified and wide proofs), P4
  (native code generation), P5 (a practical superoptimizer) and P6 (release
  integration) each need a new subsystem, not a bounded repair, and a
  documentation round cannot discharge them. Within this round P6 item 4 is
  treated as a **synchronization obligation** on the documents rather than a
  milestone: the CLI help, feature matrix and worked examples are corrected in
  place, and P6 item 5's release-evidence table is owned by the baseline worker.
  Consequence: a document that mentions P2–P6 work must say "open" or "not
  claimed", and no round-1 change may tick a P2–P6 box.

## Decisions and clarifications recorded during integration (A12)

These are decisions/clarifications that arose during the run (from A00 and the
facet agents' `dependency` / `report` / `interface_proposal` messages), recorded
here so they persist. They are not new A00-authored ADRs.

| ID | Decision / clarification | Provenance | Status | Date |
| --- | --- | --- | --- | --- |
| ID-01 | `host/cmake/dynamo_agents.cmake` registers the NEW agent tests via an **explicit allowlist intersected with a `file(GLOB)` discovery**, NOT a bare glob of `tests/*_test.cpp`. A bare glob would create DUPLICATE `add_executable` targets for the ~22 pre-existing tests and break configuration. Empty glob (agent files absent) must yield ZERO targets so a local configure still works. | A00 `dependency` "dynamo_agents.cmake allowlist" (`1796277703384092673`) | Adopted by A12 | 2026-12-03 |
| ID-02 | `a01::structurally_equivalent` is a **reflexivity fast path ONLY**: a `false` result means `Unknown`, never `Disproved`. A01 is the designated authority on the frozen `semantic.hpp`; consume as-is (do not edit). | A01 `dependency` (`1796277726513732759`) | Recorded | 2026-12-03 |
| ID-03 | Trust/binding boundaries for the canonical-model sub-engines are recorded in `interop/PEBBLE_BINDINGS.yaml`: A02 = `checked` (not proof-grade); A04 = `TrustedAssumption` / soundness-contracted (wetstone + weighstone); A05 = `external-discharge-rechecked` / `glue-only` (blackstone + firestone/librewrite + firestone/libeqsat); A08 = `core-trusted` frozen `sem::eval`, **no** libstone Pebble reimplemented; A11 = **evidence-only**, no Pebble reimplemented. | A02/A04/A05/A08/A11 `dependency`/`report` messages in `$ROOT/inboxes/A12` | Recorded | 2026-12-03 |
| ID-04 | Pebble-path, facet, contract-schema, trust-level and version facts for binding rows come from agents' `dependency`/`report` messages **where available**, otherwise from the substrate table in Dynamo/AGENTS.md §3 and PROTOCOL.md §7. Agents' finer trust wording is preserved verbatim in each row's `trust_detail`/`usage` while `trust` keeps the registry's existing vocabulary. | A12 (task instruction 65 / AGENTS.md §7.6) | Recorded | 2026-12-03 |
| ID-05 | **Merge order for A06.** `host/src/adapters/proof.cpp` now `#include`s `<dynamo/proof_engine.hpp>`; both files must land together in A06's single commit. Do NOT reorder so `proof.cpp` merges without the header. `proof_engine.hpp` is header-only on the frozen `semantic.hpp` (no new link deps); A00's post-merge full `ctest` verifies the compiled-library patch. | A06 `blocker` (`1796278444408126300`) + `report` (`1796278497273815459`) | Recorded (merge constraint for A00) | 2026-12-03 |
| ID-06 | Several engines (A01, A03, A09, A10, A11) bind **no** libstone Pebble algorithm (core `dynamo::sem` primitives / prior-art references / composition glue / evidence-only). These are recorded as `documented_only: true` rows (or explicit usage notes) in `interop/PEBBLE_BINDINGS.yaml`, never as claims of reimplementation or execution. A09 explicitly claims NO native/binary decoding. Pebble rows for A07's evidence-only backends (moonstone/supersonic, novostone/ActionSemantics) are documented-only; A07 emits its OWN sound reflexivity certificate and trusts no Pebble verdict. | A01/A03/A07/A09/A10/A11 `dependency`/`report` messages | Recorded | 2026-12-03 |
| ID-07 | **Merge order for A07.** `host/src/adapters/synthesis.cpp` (the lazy, budgeted candidate stream) is patched by A07 and is part of the compiled `ldynamo` (already `cxx_std_20`); `host/tests/synthesis_test.cpp` is left UNCHANGED. It is a disjoint file (no other agent owns it), so the merge is conflict-free; A00's post-merge full `ctest` must confirm `synthesis_test` still passes. No schema / verb changes. | A07 `discovery` (`1796278972958831140`) + `report` (`1796279027535850921`) | Recorded (merge constraint for A00) | 2026-12-03 |

Details live alongside each ADR in the coordination directory; this log and the
matrix are the persistent record. Benchmarking remains opt-in and is never
enabled by default.

## Integration verification outcome (A00, 2026-12-03)

All twelve agent branches (`dynamo/run-20261203-090625-1460716/A01..A12`) were
merged into `master` with **zero conflicts** (disjoint file ownership). A00 then
finalized integration:

- Frozen `semantic.hpp` + 11 header-only facet engines + patched
  `adapters/proof.cpp` (corrected `expect:sat` truth table) and
  `adapters/synthesis.cpp` (lazy budgeted enumeration) all compile together in
  one translation unit (no ODR collisions — distinct `dynamo::sem::aXX`
  namespaces).
- `host/cmake/dynamo_agents.cmake` registers 13 new standalone CTest targets via
  an allowlist (no duplicate-target collision with the 38 legacy tests).
- `host/tests/integration_demo.cpp` loads the `wave`/`threeaddr` declarations and
  drives all facets, including A09's proof-grade verified lowering and A10's
  certificate safety gate; it passes **39/39** under `-Werror`.
- Fresh `cmake` configure + build OK; **51/51 CTest targets pass** (38 legacy +
  13 new); all 13 new tests clean under `-fsanitize=undefined,address`;
  `dynamo check examples/09-wave-dialect` passes (`dynamo.ir/v1` clean).
- The `wave` example's data-plane contracts were given governing schemas so it
  is a valid `dynamo.ir/v1` project (backwards-compatible `check`).

This is the persistent sign-off record; the transient `/dev/shm/dynamo/<run-id>/`
coordination memory (messages, status, contracts, reports) is not part of the
repository. Full evidence: [FINAL_REPORT.md](FINAL_REPORT.md) and
[IMPLEMENTATION_MATRIX.md](IMPLEMENTATION_MATRIX.md).

## Fix-round outcome — W1, W2, W3 (A00, 2026-12-03)

A second round of THREE isolated workers fixed the actionable limitations from
`docs/FINAL_REPORT.md` §7, additively (no existing behavior removed). All three
branches merged into `master` with zero conflicts.

- **W1 (driver reachability):** new additive `dynamo semantic <FILE.sem.json>`
  verb + standalone `dynamo-semantic` binary (`semantic_host.hpp`,
  `semantic_tool.cpp`) reaching the frozen canonical model. All existing verbs
  preserved. Addresses the original STATUS.md "does not compose ... into a
  driver command" gap and instruction 80.
- **W2 (proof/synthesis depth):** `proof_engine.hpp` gains an interchangeable
  `SolverFn`/`DischargeConfig` (headstone/SMTLIB2 as the documented supported
  backend), SOUND compositional `canonical_form` discharge for non-reflexive
  equivalences, and `prove_equivalence_ext`; `synthesis_engine.hpp` gains
  verifier-gated `synthesize_ext`. `prove_equivalence` / `synthesize` unchanged.
- **W3 (lowering/ingest scope):** `lowering.hpp` gains bidirectional `lift()`
  and compositional memory/state/call/sequence correspondences;
  `ccamr_profile.hpp` gains `ingest_semantic_model()` (canonical `.sem.json`);
  `docs/16-binary-lifting-and-lowering-scope.md` states precisely that NO native
  binary decoding is claimed (instruction 54 — documented bindings only).

Post-merge verification (A00): fresh `cmake` build OK (incl. `dynamo-semantic`);
**57/57 CTest PASS** (51 + 5 new standalone + 1 `dynamo.semantic-cli`);
`dynamo semantic` verb exit 0 with a valid `dynamo.semantic-report/v1`; all 5 new
tests ASan/UBSan-clean; existing 51 targets + `integration_demo` 39/39 +
`dynamo.ir/v1` unchanged. Persistent evidence: [FINAL_REPORT.md](FINAL_REPORT.md)
§8 and [IMPLEMENTATION_MATRIX.md](IMPLEMENTATION_MATRIX.md).

## Sizable worked project — Forge examples (A00, 2026-12-03)

Decision: exercise the framework at realistic scale with **one coherent project
across several example directories** (`examples/10-forge-ir`,
`examples/11-forge-facets`, `examples/12-forge-lowering`), rather than more tiny
mini-examples. All are driven by public `dynamo.semantic-model/v1` declarations
and `dynamo.ir/v1` manifests with paired data-plane contracts.

- `10-forge-ir/forge.sem.json`: a 34-operation typed integer core IR (single
  authoritative control plane).
- `11-forge-facets/`: five schema-governed facet/pipeline contracts (data plane).
- `12-forge-lowering/`: a three-level graph/SSA → linear → stack-VM IR stack with
  typed lowering contracts and a bidirectional lift round trip.

Decision: examples must carry **executable evidence**, not just illustrations.
`host/tests/forge_examples_test.cpp` (29/29, ASan/UBSan-clean) drives A01–A11
over the declarations; `host/tests/forge_examples_cli.py` exercises the
`dynamo semantic` verb; `dynamo check` passes on all three project dirs.
Facet Lua companions and data-plane contracts are honestly labelled declarative
/ validated-documents; native binary decoding is NOT claimed.

Post-merge verification: fresh build **59/59 CTest PASS** (57 + 2 new targets),
`dynamo.ir/v1` and all existing interfaces unchanged. Persistent evidence:
[FINAL_REPORT.md](FINAL_REPORT.md) §9, [IMPLEMENTATION_MATRIX.md](IMPLEMENTATION_MATRIX.md),
[examples/README.md](../examples/README.md).

## Completion round 1 — scope decision (2026-12-05)

Decision (**ADR-006**): the eight-worker completion round targets **P0** of the
completion plan (`COMPLETION.md`, an untracked planning file in this directory)
plus the **P1 next milestone**; **P2–P6 stay
open**. The reasoning is recorded with the ADR above. Two consequences are worth
repeating because they govern how this round's documents read:

1. **Documentation is a synchronization obligation, not a milestone.** P6 item 4
   ("keep CLI help, generated documentation, feature matrix and worked examples
   synchronized") is executed inside this round, but ticking P6 item 4 does not
   advance P6 as a phase. P6 item 5's release-evidence table belongs to the
   baseline worker and is likewise recorded per revision, not as a phase
   completion.
2. **A stale claim is a defect.** Where a document statement was falsified by the
   code at revision `4928da1e` — for example "no example ships a strict
   document", an outdated CTest total, or a driver verb list missing `semantic`
   and `execute` — the statement was corrected and the correction cites its
   evidence. Where a claim could not be re-measured in this round it is labelled
   with the revision or date at which it *was* measured instead of being silently
   kept or deleted.

Open items keep their stable IDs (O-6 … O-12). This round corrected the *text* of
O-6, O-7 and O-10; it closed none of them. Verification of this round's documents
is at revision `4928da1e`, with commands and outputs recorded in
[STATUS.md](STATUS.md#verified-at-this-revision).
