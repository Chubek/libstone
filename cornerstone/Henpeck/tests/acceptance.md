# Workbook acceptance gates and Henpeck refinement coverage

The IDs below are the original workbook gates, not a claim that every gate
has been met. The lowercase `tests/` Python suite covers the implicational
miniature; the native and integration suites are registered through CTest.

- K001: identity from empty context accepted.
- K002: composition from empty context accepted.
- K003: failed modus ponens (wrong premise) rejected.
- K004: bad binder index and ill-typed application rejected.
- K005: forged theorem claim, unjustified context discharge rejected.
- K006: invalid constant definition and recursive cycle rejected.
- K007: axiom dependency follows all imports and policy rejects extra axioms.
- K008: incompatible theory identity/rule version rejected.
- I001: canonical artifact roundtrip and deterministic digest.
- I002: malformed/oversize/cyclic/truncated artifact rejected.
- I003: altered root conclusion, assumption or premises rejected unless still a valid derivation of the exact claim.
- F001: precedence, qualified names, spans and explicit implicit args.
- F002: ambiguous elaboration or holes cannot export checked theorem.
- T001: tactics prove representative core theorem set.
- T002: runaway simplifier reports limit without admission.
- T003: malicious tactic or native plugin cannot manufacture checked theorem.
- S001: propositional refutation certificate replay.
- S002: valid bit-vector encoding + checked proof.
- S003: naked UNSAT, wrong encoding, incompatible proof or model not admitted.
- P001: exact PCC supported rewrite at both endpoints admitted.
- P002: modified endpoint, UB/trap mismatch, unsupported semantics not admitted.
- D001: DTT Pi intro/application and universe levels.
- D002: inconsistent universes, negative inductive and nonterminating recursion rejected.
- B001: pinned package build and deterministic replay under two schedules.
- B002: no implicit unsafe foreign code in kernel process.
- L001: stale editor revision never overwrites newer results.

## Refinement coverage

See [COMPLETION.md](../COMPLETION.md) for the later implementation pass and its exact open obligations.

| Feature | Status | Test coverage |
|---|---|---|
| ChickenML string filters, typed plan decoding, native replay and limits | IMPLEMENTED | `henpeck.chickenml.*`, `henpeck.chicken_host`, `henpeck.chicken_cli` |
| Typed universal specialization in HOL/IHOL and language-law scripts | IMPLEMENTED | `henpeck.frontend`, `henpeck.language`, `henpeck.malformed` |
| Constructive disjunction cases in source scripts and ChickenML plans | IMPLEMENTED | `henpeck.session`, `henpeck.frontend`, `henpeck.malformed`, `henpeck.chickenml.*` |
| ChickenML standard-library tactics, paired goals, fallback and Markdown reports | IMPLEMENTED | `henpeck.chickenml.*`, `henpeck.chicken_cli` |
| ChickenML collection utilities and bounded constructive search | IMPLEMENTED | `henpeck.stdlib.chicken_collections`, `henpeck.stdlib.chicken_logic` |
| Reusable natural-number and signed-integer HOL laws | IMPLEMENTED | `henpeck.stdlib.arithmetic` |
| Reusable intuitionistic predicate laws and dependent identity and transport | IMPLEMENTED | `henpeck.stdlib.constructive_logic`, `henpeck.stdlib.dependent` |
| C embedding replay and native, CCAMR and Xtl proof providers | IMPLEMENTED | `henpeck.embedding`, `henpeck.extensions`, `henpeck_extension_*`, adapter CLI tests |
| DSL canonicalization, typed CCLog trees and TeX policy metadata | IMPLEMENTED | `henpeck.generators`, `henpeck.generated_artifacts`, `henpeck.cc_log_model`, `henpeck.cli` |
| Finite-state safety evidence, PDR invariants and traces, and replayed CTL verdicts for initial states | IMPLEMENTED | `henpeck.solvers`, `henpeck.algorithm.modelchecking` |
| Finite CTL-to-HOL circuit translation and portable evidence | IMPLEMENTED | `henpeck.temporal_wire`; meta-theorem of translator soundness remains open |
| Positive fair `EG` claims with replayed finite lassos | IMPLEMENTED | `henpeck.fair_ctl`, `henpeck.temporal_wire` |
| Source tactic catalog, algorithm portfolio and C embedding registration | IMPLEMENTED | `henpeck.cli`, `henpeck.algorithm_cli`, `henpeck.algorithm_registry`, `henpeck.embedding` |
| Default SMTLIB2 SAT search with LibProof certificate replay | IMPLEMENTED | `henpeck.algorithm.cdcl`, `henpeck.algorithm.smt`, `henpeck.solvers`, `henpeck.temporal_wire`, `henpeck.proofgen.relocated_sdk` |
| SMTLIB2 disjunctive scalar synthesis witnesses | PARTIAL | `henpeck.sygus`; replayed witnesses only, incomplete beyond supported scalar fragments |
| Checked cut in natural deduction and explicit sequent replay | IMPLEMENTED | `henpeck.algorithm.naturaldeduction`, `henpeck.algorithm.sequent` |
| Classical LK with compound witnesses and closed-target resolution over supported assumptions | IMPLEMENTED | `henpeck.classical_lk`, `henpeck.clausification`, `henpeck.cli` |
| Named dependent case binders and proof-carrying application and projection | IMPLEMENTED | `henpeck.dependent`, `henpeck.normal_form`, `henpeck.cli` |
| Ranked finite induction with bounded, incremental premise discharge | IMPLEMENTED | `henpeck.algorithm.induction` |
| Equality explanations and bounded e-graph extraction and rewrite completion | IMPLEMENTED | `henpeck.algorithm.congruence`, `henpeck.algorithm.egraph`, `henpeck.algorithm.rewriting` |
| Typed grammar aliases and exact-height CEGIS enumeration | IMPLEMENTED | `henpeck.algorithm.synthesis` |
| Checked multi-call single-function SyGuS and finite-grammar exhaustion | IMPLEMENTED | `henpeck.sygus`, `henpeck.synthesis_exhaustive`, `henpeck.synthesis_cli` |
| Symbolic bounded paths and per-loop cutoff obligation replay | IMPLEMENTED | `henpeck.algorithm.symbolicexecution` |
| Total correctness with loop-bound distances and lexicographic ranks | IMPLEMENTED | `henpeck.termination` |
| Standard ML language coverage | PARTIAL | Executable pure ChickenML profile, parametric/mutual datatypes and recursive values |
| Local project locking, incremental UTF-16 edits and versioned LSP diagnostics | IMPLEMENTED | `henpeck.tooling`, exact SHA-256 locks and native checker snapshots |

To reproduce the integrated tests from a clean build directory, use Python
3.10+, Tree-sitter 0.25 or newer available through pkg-config, and Perl for
the generated-artifact tests:

```sh
cmake -S cornerstone/Henpeck -B build/henpeck-refinement -DCMAKE_BUILD_TYPE=Debug
cmake --build build/henpeck-refinement --parallel 2
ctest --test-dir build/henpeck-refinement --output-on-failure --parallel 2
```

Set `-DHENPECK_EXTENSIONS_XTL=ON` for the optional Xtl adapter and CLI
tests. Use `-DBUILD_TESTING=OFF` in a separate build to check packaging; the
installed ChickenML example is in the [CLI guide](../README.md#extending-source-proof-scripts).

The algorithm refinement passed 38/38 CTests in a clean Linux GCC 16.2.1
Debug build with Tree-sitter 0.26.9 and CCAMR. The 14 miniature tests also
passed. Installed C and C++ consumers exercised embedding, tactic
registration and independent replay.

The SMTLIB2 integration was also exercised with a separate GCC 16 C++17
profile (`HENPECK_WITH_SIMDETTE=OFF`): `henpeck.bigint_compat`,
`henpeck.sygus`, `henpeck.synthesis_general`, and `henpeck.solvers` passed.
A clean GCC 16 Debug Henpeck build passed 81/81 CTests, including relocated SDK
consumption. The standalone SMTLIB2 build passed all 31 CTests, including
installed consumers and the Python binding; its Firestone and LibDSL snapshot
regeneration target passed. These are regression results, not a proof of the
encoders or their semantics.

Before the algorithm series, the Linux GCC 16.2.1 Debug build passed 21/21
CTests with Tree-sitter 0.26.9 and CCAMR enabled. The separate Xtl-enabled
build passed all seven targeted embedding, extension and adapter tests.
The test-disabled build installed and ran the ChickenML example, and the
installed C11 shared library passed `Tests/embedding.c`.

HOL specialization adds no inference to the kernel: from `Γ ⊢ ∀x:A. P`
and a well-typed argument `t:A`, the script emits `ForallElim` to obtain
`Γ ⊢ P[t/x]` with capture-avoiding substitution. Normal checking and axiom
policy still apply to all proof fragments. Disjunction cases reuse the
existing `OrElim` rule, merging the two checked branches under the original
context; the [ChickenML manual](../ChickenML/README.md#native-proof-protocol)
describes the branch selection and plan opcode. See the [foundation inventory](../README.md#foundations-and-guarantees)
and [finite safety obligations](../Logics/README.md#replaying-a-finite-state-safety-result)
for the trust boundaries. Proof formats `FST`, `FSP1`, `FSD1`, `FHI1` and
the candidate-only `CHICKENML-PLAN/1` format retain their versions. Test
results check the exercised cases; they do not establish checker soundness.
