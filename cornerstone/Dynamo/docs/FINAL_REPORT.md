# Dynamo completion — final report (A00, principal compiler architect)

Date: 2026-12-03. Run id: `run-20261203-090625-1460716`.
Baseline: `master` @ `21195f7c8`. Frozen-foundation commit: `6ff5ee9ea`.
Integration: all 12 agent branches merged with **zero conflicts**.

> **Reading note.** §4, §8 and §9 record the CTest/check counts of their own
> rounds (51/51, 57/57, 59/59). They were accurate then and are kept as history.
> The **current** tree state, including what is demonstrated, merely documented
> and still open after the corrective round, is **§10** — read it first if you
> only read one section.

## 1. What was requested

Complete `libstone/cornerstone/Dynamo` as a **specification-driven,
representation-independent semantic IR generation framework** — finish the
existing architecture rather than replace it, preserve `dynamo.ir/v1` and all
documented public interfaces, reuse libstone Pebbles, and deliver a coherent,
working implementation with source, tests, examples, documentation and an
evidence-backed report. Twelve cooperating implementation agents (A01–A12) were
to work in isolated git worktrees coordinating through
`/dev/shm/dynamo/<run-id>/` with atomic messages, `flock`, published interface
contracts, disjoint ownership, and persistent decisions in repo docs.

## 2. Coordination (instructions 7–16, 67–71, 87)

- Coordination root `/dev/shm/dynamo/run-20261203-090625-1460716/` with
  `inboxes/`, `outboxes/`, `status/`, `contracts/`, `decisions/`, `locks/`,
  `reports/`; per-agent inbox/outbox/status. `msg.sh` writes messages by
  **atomic temp-file + `mv`** under `flock` (registry lock), with the nine
  mandatory fields (sender, recipient, task, type, dependencies, revision,
  requested_action, timestamp, body). `status.sh` uses `flock`.
- `PROTOCOL.md`, `AGENT_BRIEF.md`, `OWNERSHIP.md`, `contracts/00|10|20`,
  ADR-001…005 published. Each agent published `contracts/AXX-interface.md`
  before implementing; all consumed the frozen `semantic.hpp`.
- **12 sparse-checkout git worktrees** at
  `/mnt/nvme/dynamo-wt/<run-id>/A01..A12`, each on its own branch. Disjoint file
  ownership prevented concurrent edits; merges were conflict-free.
- Important decisions were **persisted in the repository**:
  `docs/DECISION_LOG.md` (ADR-001…005 + ID-01…07 + integration outcome),
  `docs/IMPLEMENTATION_MATRIX.md`, `docs/STATUS.md`, `README.md`.

## 3. Architecture delivered

The **frozen canonical semantic model** `host/include/dynamo/semantic.hpp`
(protocol `dynamo.semantic-model/v1`, version 1.0.0) is the single authoritative
source every engine consumes: typed `Type`/`TypeConstraint`, a `SemExpr`
semantic-expression tree, `OperationDecl` signatures (traits/effects/constraints/
representation tag), `SemanticModel` with deterministic JSON + canonical
S-expression (de)serialization, stable content ids, versioned validation, a
UB-free modular evaluator with resource budgets, strongly typed
`Verdict`/statuses, and shared `Certificate`/`Budget`/`Artifact` types. There is
**no competing opcode catalogue**; an operation is a state transformation with
semantics, not an enum entry.

Twelve facets, all header-only C++20 modules in distinct `dynamo::sem::aXX`
namespaces (ODR-safe when included together):

| Agent | Deliverable | Responsibility |
| --- | --- | --- |
| A01 | `semantic_ext.hpp` | strict validation, versioned `ModelRegistry`, queries, structural-equivalence fast path |
| A02 | `ccamr_profile.hpp` | bounded, immutable, capability-restricted CCAMR-declaration ingest + callbacks; explicit rejection |
| A03 | `ir_gen.hpp` | declaration-driven builders, type check, structural verifiers, standalone C11 emission (no hardcoded opcodes) |
| A04 | `abstract_analysis.hpp` | transfer functions derived from `SemExpr`, lattices/joins/widening/fixed point, budgets |
| A05 | `rewrite_engine.hpp` | declarative patterns, guards, preservation, proof/certificate-gated adoption |
| A06 | `proof_engine.hpp` + patch `adapters/proof.cpp` | SMT-LIB2 derivation, typed verdicts, certificates, **`expect:sat` fix** |
| A07 | `synthesis_engine.hpp` + patch `adapters/synthesis.cpp` | lazy, cost-ordered, memoized, budgeted enumeration; verified adoption |
| A08 | `effect_interp.hpp` | semantics-derived effects, concrete interpreters (no opcode switch), definedness |
| A09 | `lowering.hpp` | typed lowering contracts, **verified `wave -> threeaddr` lowering** |
| A10 | `pipeline.hpp` | Dynamo.toml/pipeline.json schedules, typed artifacts, dependency resolution, invalidation |
| A11 | `testing.hpp` | property/fuzz/differential correctness infrastructure |
| A12 | `host/cmake/dynamo_agents.cmake`, docs, `PEBBLE_BINDINGS.yaml` | integration, API consistency, docs, build engineering |

Each facet has a standalone `host/tests/<mod>_test.cpp` that compiles and passes
in isolation (`g++ -std=c++20 -I host/include ...`), and A00 assembled the
cross-engine `host/tests/integration_demo.cpp`.

## 4. Verification evidence (instructions 17, 85, 90)

Reproduce from `cornerstone/Dynamo` (or repo root for build):
```
cmake -S host -B ../../build/dynamo-final
cmake --build ../../build/dynamo-final -j4
ctest --test-dir ../../build/dynamo-final --output-on-failure
```

Results (A00, merged tree):
- Fresh CMake configure: **OK**; full build: **OK** (includes the two patched
  existing adapters compiled into `ldynamo`).
- `ctest`: **51/51 PASS** — 38 pre-existing + 13 new `dynamo.agent.*` targets.
  The existing `dynamo.proof` and `dynamo.synthesis` tests still pass with the
  patched adapters ⇒ backwards compatibility preserved.
  After the W1–W3 fix round (§8) the same fresh build passes **57/57**, and after
  the sizable Forge worked examples (§9) it passes **59/59**.
- Sanitizer standalone pass (`-fsanitize=undefined,address`): **13/13 clean**, 0
  diagnostics (modular arithmetic, no UB).
- `integration_demo.cpp`: **39/39 PASS**, warning-free under `-Werror`.
- `dynamo check examples/09-wave-dialect`: **PASS** (`dynamo.ir/v1` clean).
- `dynamo --help`: all existing verbs preserved.
- Mahak benchmarking: **not run** (opt-in, instruction 86).

Truth conditions (instructions 42, 72–79): `proved`/`certified` only from a
discharged obligation or sound fast path (reflexivity / canonical-form equality);
`unknown`, timeout, solver unknown, malformed/tampered certificate and
unsupported semantics are never proof-grade; `Conditional`/`TrustedAssumption`
are distinct from `Proved`. The `expect:sat` bug is fixed: a `sat` witness under
`expect:sat` is `disproved`, never `proved` (regression-tested in
`proof_test.cpp`). Certificates are versioned (`dynamo.certificate/v1`) with
recomputable evidence (`independently_checkable()`). Verification is
compositional/local (sound canonicalization), not unbounded whole-program SMT
expansion. Bounded/differential execution is explicitly labelled **evidence, not
a universal proof** (instruction 76).

## 5. Capstone — a new IR from declarations only (instructions 81–83)

`examples/09-wave-dialect/` defines the `wave` **predicated-dataflow** IR purely
through public declarations (`dialect.sem.json`, `threeaddr.sem.json`, typed
`lowering.contract.json`, `pipeline.json`, schemas, `Dynamo.toml` pinning
`dynamo.ir/v1`) — **no hardcoded Dynamo C++ opcode entry**. A03 generates its
C11 descriptors from the declaration table with the same code path used for
every other representation. On one canonical model, `integration_demo.cpp`
demonstrates the dialect acquiring interpretation (A08), analysis (A04),
rewriting (A05), proof (A06), synthesis (A07), IR generation/type check (A03),
ingestion (A02) and registry/validation (A01), plus **verified lowering between
two genuinely distinct IR representations** (`wave` dataflow → `threeaddr`
linear). The lowering verdict is proof-grade (`Certified`) with 11
independently-checkable certificates; the `wneg -> neg` equivalence pair is
discharged by a documented sound canonicalization rule (`Neg(x) -> Sub(0,x)`)
and reflexivity of canonical forms — not by bounded differential testing. A10's
pipeline safety gate is demonstrated to refuse a missing certificate and accept
a valid one.

## 6. Acceptance summary (instructions 1–90)

Met: acting as principal architect; reading AGENTS.md/docs/implementation (#2);
specification-driven, representation-independent model (#3); completing (not
replacing) Dynamo (#4); `dynamo.ir/v1` + public-interface compatibility (#5, #80,
#84); Pebble reuse as documented bindings without algorithm duplication (#6);
exactly 12 agents A01–A12 (#7); coordination dir + subdirs (#8–#9); per-agent
inbox/outbox/status + worktree (#10); /dev/shm messaging (#11); atomic rename +
flock (#12); 9-field messages (#13); published interface specs (#14); disjoint
ownership (#15); decisions persisted in repo docs (#16); real compile/test/debug
(#17); each A01–A12 task as specified (#18–#66); canonical model as authoritative
source (#21, #67); typed enums (#72); `expect:sat` fix (#73, #77); bounded lazy
synthesis with shared budgets (#44, #74); UB-free modular arithmetic (#75);
no universal-equivalence claims from differential testing (#76); versioned
independently-checkable certificates (#78); compositional/local verification
(#79); new IR dialect from declarations (#81); acquisition of all five facets
(#82); verified lowering between distinct IRs (#83); deterministic outputs and
standalone C11 consumers (#84); full unit/integration/conformance/sanitizer/
regression tests (#85); opt-in benchmarking (#86); per-agent publish of files/
features/evidence/limitations (#87); no stub/placeholder completion (#88);
continued integration to green with blockers reported (#89); coherent working
implementation + docs + report (#90).

## 7. Honest limitations / genuine blockers (instruction 89)

A second round of THREE workers (W1–W3, see §8) fixed the actionable items below.
Only genuine, inherent scope boundaries remain:

- **[FIXED by W1] New facets reachable from the driver CLI.** An additive
  `dynamo semantic <FILE.sem.json>` verb now reaches the canonical C++ model via a
  new standalone `dynamo-semantic` binary (`host/include/dynamo/semantic_host.hpp`,
  `host/src/semantic_tool.cpp`); all existing verbs are preserved.
- **[FIXED by W3] A02 canonical declaration ingest.** `ingest_semantic_model()`
  now accepts the public `dynamo.semantic-model/v1` `.sem.json` form directly
  (immutable, budgeted, capability-gated), in addition to the CCAMR-style
  projection. Raw CCAMR *Lua execution* remains a documented Pebble binding —
  executable semantics are recovered from immutable serialised declarations, by
  design (AGENTS.md §3); unsupported constructs are still rejected explicitly.
- **[FIXED by W2] A06 interchangeable solver / non-reflexive discharge.**
  `SolverFn`/`DischargeConfig`/`prove_equivalence_ext` add an interchangeable
  solver hook (headstone/SMTLIB2 is the supported backend via `adapters/proof.cpp`)
  plus SOUND compositional canonicalization that discharges non-reflexive
  equivalences; `discharge_with_solver` maps results through `classify_check`.
- **[FIXED by W2] A07 verifier-gated synthesis.** `synthesize_ext` can adopt a
  non-reflexive candidate when an injected proof-grade verifier discharges it,
  with an independently-checkable certificate; Unknown/timeout never adopted.
- **[DOCUMENTED by W3] A09 native/binary decoding.** NO native/machine-code/object
  decoding is claimed; Archon/Sandstone/yellowstone/limestone/flintstone are
  documented bindings only. `docs/16-binary-lifting-and-lowering-scope.md` states
  precisely what IS supported (declaration-level semantic lifting/lowering) and
  what is NOT (instruction 54). W3 also added **bidirectional `lift()`** and
  compositional memory/state/call/sequence correspondences.
- The verified lowering proof remains **compositional/local** (sound
  canonicalization + reflexivity + local effect/definedness obligations), not a
  whole-program SMT proof; this is intentional (instruction 79) and honestly
  scoped. W2's solver hook permits injection of a general solver while the
  standalone modules stay link-free.
- Decisions in `/dev/shm/dynamo/<run-id>/` are transient; the persistent record
  is `docs/DECISION_LOG.md` + `docs/IMPLEMENTATION_MATRIX.md` in this repo.

No acceptance criterion was left claimed-complete on a stub or placeholder. The
full build and test suite are green on the merged tree; the remaining items are
genuine scope boundaries, not broken functionality.

## 8. Fix round — W1, W2, W3 (2026-12-03)

Three isolated workers fixed the §7 actionable limitations additively (no
existing behavior removed). Details in `docs/DECISION_LOG.md` and
`docs/IMPLEMENTATION_MATRIX.md`; per-worker evidence in
`/dev/shm/dynamo/<run-id>/reports/W{1,2,3}.md`.

| Worker | Limitation fixed | Key additions |
| --- | --- | --- |
| W1 | driver CLI unreachable | `dynamo semantic` verb, `semantic_host.hpp`, `semantic_tool.cpp`, `semantic_host_test.cpp`, `semantic_cli.py` |
| W2 | proof solver/reflexivity-only; synthesis reflexivity-only | `proof_engine.hpp`: `SolverFn`/`DischargeConfig`/`canonical_form`/`prove_equivalence_ext`; `synthesis_engine.hpp`: `synthesize_ext`; 2 new tests |
| W3 | one-way lowering / fixed ingest / native-decoding scope | `lowering.hpp`: `lift()`/`verify_lowering_ext()`; `ccamr_profile.hpp`: `ingest_semantic_model()`; `docs/16-…scope.md`; 2 new tests |

Post-merge verification (A00, merged tree, fresh build):
- `cmake` configure + full build **OK** (incl. the `dynamo-semantic` executable).
- `ctest`: **57/57 PASS** — 51 previous + 5 new standalone `dynamo.agent.*` tests
  (`semantic_host_test`, `proof_discharge_test`, `synthesis_discharge_test`,
  `lowering_ext_test`, `ccamr_ext_test`) + 1 `dynamo.semantic-cli` CLI test.
- `dynamo semantic examples/09-wave-dialect/dialect.sem.json` → exit 0, valid
  `dynamo.semantic-report/v1` JSON (op_count 11, validation_ok true).
- Sanitizer pass (`-fsanitize=undefined,address`) over all 5 new tests: **clean**.
- Existing 51 targets, `integration_demo` (39/39), `dynamo.ir/v1` and all public
  interfaces remain green/unchanged. Mahak benchmarking still opt-in.

## 9. Sizable worked project — the Forge examples (examples 10–12)

To exercise the framework at realistic scale, three new example directories
form **one coherent, sizable project** (see `examples/README.md`):

- `examples/10-forge-ir/` — `forge.sem.json`, a **34-operation** typed 32/64-bit
  integer core IR (arithmetic, logic, shifts, comparisons, conversions,
  selection, trapping division, memory, control) defined by one public
  `dynamo.semantic-model/v1` declaration, plus `Dynamo.toml`, a C11 ABI header,
  a companion Lua profile and two paired data-plane contracts.
- `examples/11-forge-facets/` — the data plane: analysis, rewrite, proof,
  synthesis and pipeline contracts, each with a governing `*.schema.json` (all
  `dynamo check`-clean), including an executed 6-stage facet schedule.
- `examples/12-forge-lowering/` — a three-level IR stack: `forge` (graph/SSA) →
  `mirth` (linear) → `stackvm`, with typed lowering contracts for both hops,
  a bidirectional `lift()` round trip, and a declarative stack-effects contract.

These are **executable**, not illustrative: `dynamo semantic` reports each model
(34/34/22 ops, `validation_ok=true`), `dynamo check` passes on all three project
dirs, `a03::generate_c11` emits a 15 KB standalone C11 header for the 34-op IR
that compiles as a C11 consumer, and `host/tests/forge_examples_test.cpp` drives
A01–A11 (validation, registry, C11 generation, canonical ingest, interpretation
+ effects, analysis, rewriting, proof/solver, synthesis, verified multi-level
lowering + lift, pipeline execution, fuzzing) over the same declarations —
**29/29 PASS**, ASan/UBSan-clean. `host/tests/forge_examples_cli.py` exercises
the driver verb against all three declarations. Facet Lua files are declarative
companions and data-plane contracts are validated documents (both labelled
honestly); native binary decoding is NOT claimed.

With these two new CTest targets the fresh build passes **59/59** (57 + 1
`dynamo.agent.forge_examples_test` + 1 `dynamo.forge-examples-cli`).

## 10. Corrective round (current release state)

Date: 2026-12-03. Workers W01–W12 (W07, W09 and W11 are **not merged**; their
work is recorded as open, never as delivered). Base: `master` @ `a30e6874a` (which already
contains the A00 semantic repairs `c7c88e088`, `2c2d85af3`, `af41eb116`,
`874182adf` and the W01/W02/W03/W04/W05/W06/W08/W10 merges). W12 owns this
section and the four release documents; it did not edit `semantic.hpp`,
`docs/17`, `docs/18`, the frozen tests or any CMake file.

The round's mandate was not to add capability but to make existing guarantees
**sound and demonstrable**. Accordingly this section separates what is
**demonstrated** with a compiled test, what is **documented only**, and what is
**open**. It never treats a compiled interface, a documented binding, a mock, a
bounded differential run, a solver timeout or a self-reported verdict as a
proof.

### 10.1 Defects fixed this round, and the evidence for each

| # | Defect (before) | Fix | Evidence (this tree) |
| --- | --- | --- | --- |
| D-1 | `Parallel` captured a child's writes by **state diff**. A child writing the value already present produced no diff, so a conflicting sibling was merged instead of trapping. | `MachineState.write_log`; each child is captured from its own log slice. Conflict ⇒ trap `parallel write conflict`, pre-state preserved, **nothing logged**. A00 `c7c88e088`. | `host/tests/exec_contract_test.cpp`: `PASS=136 FAIL=0`; **59 obligations** (54 normative, 5 interpretation) `conform=59 known_defect=0 unregistered=0 CLEAN`; the three former waivers (`parallel.conflict.preexisting-equal-first/-second`, `parallel.conflict.memory-preexisting`) are asserted **conforming**; the pinned-defect registry is empty; three synthetic waivers and three mutant evaluators are rejected. |
| — | `Freeze` returned a **defined `0`** after a trap or after budget exhaustion, laundering an execution failure into a value (docs/17 §7 allows `freeze` to convert *undefined only*). | `Freeze` propagates when the machine is trapped or budget-exhausted. A00 `2c2d85af3`. | Obligations `freeze.does-not-launder-trap`, `…-div0`, `…-budget`, `freeze.in-child-no-launder`; the independent-oracle probes `W03-D3a/D3b` moved from DIVERGE to **AGREE**; `semantic_vectors_test` `PASS=99` includes the `Freeze` vectors. |
| — | `max_call_depth` was compared against **AST depth**, not `MachineState.call_depth`: a call nested 40 nodes deep became `undefined`, and recursion was cut off ~10× early. | Compare `st.call_depth >= st.max_call_depth` before entering the call. A00 `af41eb116`. | Obligations `call.deep-nesting-not-recursion`, `call.recursion-bounded`, `call.recursion-within-depth`; oracle probes `W03-D1a`, `W03-D2a` now **agree**; `countdown(100)` remains bounded in both engines. |
| F-1 | Legacy `a10::execute` / `a10::certificate_ok` authorized a proof-required stage from `Artifact.verified == true`, an identifier-**prefix** match (`requires="cert"` matched `certificate:anything`) and/or `Certificate::evidence`, which is a hash of the certificate's **own** fields. All producer self-reports. | **Fail closed**: any stage declaring `requires=…` is refused with a diagnostic naming `a10::strict::execute_strict`; `certificate_ok` never authorizes. A00 `874182adf`. | `host/tests/pipeline_authorization_test.cpp`: `PASS=67 FAIL=0` (forged verdict, recomputed-hash forgery, wrong obligation, tampered rule, stale provenance, untyped dependency, multi-producer ambiguity, domain beyond the replay bound all refused). `integration_demo` and `forge_examples_test` now **assert the refusal**; they pass 40/40 and 30/30. |
| — | SMT encoder diverged from docs/17 in five places: comparisons at the 1-bit result width (`eq_i32(2,4)` "proved" equal), `sext` as a width coercion, shifts relying on implicit SMT saturation, `Select` requiring the condition to equal exactly `1`, and division/remainder only ever rejected. | Compare at `ow = max(operand widths)` with the predicate at the declared width; real `((_ sign_extend d) x)`; explicit `ite` saturation (`s >= w` → 0 / sign fill); `(distinct c (_ bv0 cw))`; `bvudiv/bvurem/bvsdiv/bvsrem` plus an explicit `(distinct divisor (_ bv0 w))` **definedness condition**, path-conditional per `Select`. W04, additive. | `host/tests/proof_backend_test.cpp`: `141/141` checks; **17 real z3 runs** (16 `unsat` discharges — 12 `proved-validity`, 4 `conditional-validity` — and 1 `sat` **refutation** as a negative control); `z3 5.0.0` on `PATH`. The oracle test separately adds 10 z3 discharges + 1 `sat` control. |
| — | `Certificate` v1 self-hash was treatable as a proof: `evidence = stable_id(...)` over the certificate's own `source`, `target`, `verdict`, `subject` and `rules`, and `independently_checkable()` recomputed that same hash, so a producer could set `proved` and become "independently checkable". | `dynamo::sem::cert` v2 separates integrity, structure, provenance, declared verdict and **replay**; only replay returns `Proved` (rewrite-chain re-application, or complete finite-domain enumeration); producer-supplied SMT scripts are never promoted; evaluation-dropping rules require a machine-checked `pure-total` premise. W05. | `host/tests/certificate_replay_test.cpp`: `54/54`; forged verdict, recomputed-hash forgery, other-obligation certificate, tampered rule/step, continuity break, assumption missing/violated, model-line mismatch, 64-bit `domain_too_large` and the **v1 self-hash document** all refused; **128** rule/width points re-derived sound (plus a 54-point probe at widths 9–12). |

Two further audited-but-unchanged areas are documented, not repaired:

- `docs/17` was extended (W01) with exhaustive width-1..4 operator tables,
  8/16/32/64 boundary tables, an explicit mixed-width tie-break
  (`ow = max(operand widths)`, narrower operand **zero**-extended, `shl(1:i8, 8:i16) == 0x100`)
  and an executable transcription (Appendix A).
- `docs/18` (W02) states the execution contract over *observable outcomes*:
  the committed-write log, commit discipline, budget/trap stickiness, the four
  documented interpretations I-1..I-4, and the conformance/nonconformance
  definitions.

### 10.2 Reproduce (from `cornerstone/Dynamo`)

```
cmake -S host -B /tmp/w12_build -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/w12_build -j8
ctest --test-dir /tmp/w12_build --output-on-failure
```

Measured in this worktree at `a30e6874a` + the W12 documentation edits:

- configure **OK**, full build **OK**.
- `ctest`: **67 targets, 66 pass, 1 fail**. The only failure is
  `dynamo.bench-cli`, which opens
  `moonstone/mahak/suites/dynamo-ir.json`; `moonstone/` is outside this sparse
  checkout, so the test cannot pass here regardless of code. It is an
  environment block, not a regression, and it is reported as **blocked** — never
  as passing.
- Individual corrective targets (full output captured in `reports/W12.md`):

| Target | Result |
| --- | --- |
| `dynamo.agent.semantic_vectors_test` | `PASS=99 FAIL=0` (~2.29 M `eval`-vs-`bitvec_ref` cross-checks; original 56 vectors unchanged) |
| `dynamo.agent.exec_contract_test` | `PASS=136 FAIL=0`; 59/59 obligations conform; registry empty |
| `dynamo.agent.oracle_crosscheck_test` | 35 254 cases, **0 mismatches**; 7/9 probes agree; 10 z3 discharges + 1 `sat` control |
| `dynamo.agent.proof_backend_test` | `141/141`; 17 real z3 runs as above |
| `dynamo.agent.certificate_replay_test` | `54/54` |
| `dynamo.agent.pipeline_authorization_test` | `PASS=67 FAIL=0` |
| `dynamo.agent.bridge_test` | 119 checks |
| `dynamo.agent.program_lowering_test` | 75 checks; 8/8 sampled inputs per hop; `add→sub` corruption refuted |
| `dynamo.agent.integration_demo` | `PASS=40 FAIL=0` |
| `dynamo.agent.forge_examples_test` | `PASS=30 FAIL=0` |
| `dynamo.semantic-cli`, `dynamo.forge-examples-cli` | PASS |

- ASan/UBSan (`-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all`)
  over all eight corrective tests above: **8/8 clean**, no reports.
- `dynamo check examples/{09-wave-dialect,10-forge-ir,11-forge-facets,12-forge-lowering}`
  → **PASS** on all four.
- `dynamo semantic examples/10-forge-ir/forge.sem.json` →
  `{"protocol":"dynamo.semantic-report/v1", ..., "op_count":34, "validation_ok":true}`.
- Mahak benchmarking: **not run** (opt-in). The failing `dynamo.bench-cli` above
  does not measure anything; it fails while opening its suite manifest.

### 10.3 What is DEMONSTRATED

Reproduced by a compiled test in this tree, with the counts above:

1. The canonical evaluator's parallel capture, conflict detection, trap/budget
   stickiness, freeze non-laundering, call-depth accounting and budget sharing,
   against a **59-obligation** execution contract that is independent of the
   evaluator (a different `Evaluator` can be plugged in).
2. Agreement of the canonical evaluator with an **independent** oracle
   (`dynamo/oracle.hpp`, which never calls `sem::eval`/`mask_of`/`sext_i64`) on
   35 254 cases; and agreement of both with an independent reference
   (`bitvec_ref.hpp`) on ~2.29 M cases, exhaustively for widths 1–8.
3. That the SMT encoder is **faithful to docs/17** for the encoded fragment:
   16 closed identities discharged by real z3 `unsat`, 4 of them conditional on
   the non-zero-divisor definedness condition, and 1 `sat` refutation control.
4. That certificates must **replay**: self-hash metadata, forged verdicts,
   invented steps, wrong obligations, unsupported rules, assumption omissions
   and out-of-domain uses are refused; 128 rule/width points are re-derived
   sound by complete enumeration.
5. That proof-required pipeline stages **fail closed** unless authorized by a
   replay-bound, obligation-bound strict document; 67 checks.
6. That declarations from CCAMR projections, typed SSA, register/stack VM
   profiles and plain declaration tables consolidate into **one** canonical
   model, with unbound/renamed/mistyped inputs rejected explicitly (119 checks).
7. That whole-program Forge→Mirth→StackVM lowering is executable, deterministic
   and re-derivable, and that its bounded sampler can **refute** a corrupted
   lowering (75 checks).
8. That the four example projects remain `dynamo.ir/v1`-valid and the `semantic`
   verb reports all three Forge declarations.

### 10.4 What is DOCUMENTED only

- **No native, machine-code or object decoding.** `docs/16` states the scope;
  Archon, Sandstone, yellowstone, limestone and flintstone are bindings, not
  compiled integrations. The DRVM v1 / DSVM v1 readers are toy wire formats.
- **Facet Lua files and data-plane contracts** are declarative companions,
  schema-validated but not executed as Lua; `pipeline.json` is executed by C++
  tests, the Lua profiles are not.
- **Pebble trust levels** in `interop/PEBBLE_BINDINGS.yaml` describe intended
  bindings; only the adapters exercised by tests are compiled.
- **The verified lowering is compositional/local** (sound canonicalization +
  reflexivity + local effect/definedness obligations), not a whole-program SMT
  proof. This is a deliberate scope choice, stated in every certificate detail.
- **`docs/18` interpretations I-1..I-4** are rulings where docs/17 is silent or
  ambiguous; they are labelled as interpretations, not derivations.

### 10.5 What remains OPEN

These are real and unfixed in this tree. None is claimed as done, and the four
release documents say so consistently.

1. **Mixed-width narrowing still yields a false `certified` (highest severity).**
   a05 (`rewrite_engine.hpp`, `simplify_once`) and a06
   (`proof_engine.hpp`, `discharge_detail::canonical_form_rules`) rewrite
   `Add_32(x_8, 0_32)` to `x_8`, dropping the node width. Reproduced by W12 on
   this tree:

   ```
   a05 canon e1=(SLT 1 (Var 8 "x") (Var 8 "y"))
        canon e2=(SLT 1 (Var 8 "x") (Var 8 "y"))   equal=1
   a06 ext verdict=certified
   eval e1=0  e2=1        (x=0x80, y=1)
   ```

   W07's `normalize.hpp` fixes this by restoring an explicit `Zext` (or
   declining the rule) and by gating dropping rules on definedness, but **that
   module is not merged**, so the false proof is live. The shipped
   `wave -> threeaddr` certificates are unaffected because their rules are
   width-preserving and the fixtures are same-width, but the *rule set* cannot
   be described as width-sound. Any release claim of the form "canonicalization
   is sound" must be read as "sound on the width-preserving, effect-free domain
   it actually checks".
2. **`a07::semantic_hash` sorts commutative operands without an effect gate.**
   Reproduced: `Add(Store(8,5), SDiv(1,0))` and its swap get the same hash while
   one commits the store and the other traps first (memory written = 1 vs 0).
   The hash is an equality *proxy* used for memoization, not a proof, but the
   proxy is unsound for effectful operands. W07's gating fix is unmerged.
3. **Replay domains are bounded.** Certificate replay enumerates a finite
   metavariable domain (product ≤ 2^16; one variable ≤ width 16, two ≤ width 8);
   strict pipelines cap at `kMaxDomainBits = 20`, `kMaxDomainVars = 4`. A 64-bit
   rule use is `Proved` only against its documented identity with
   `machine_checked == false`, or refused under `require_machine_checked_rules`.
4. **Strict pipeline format only.** Both shipped example pipelines
   (`examples/09-wave-dialect/contracts/pipeline.json`,
   `examples/11-forge-facets/contracts/pipeline.json`) use the legacy
   `dynamo.pipeline/v1` and declare `requires`, so the legacy executor now
   **refuses** them by design. No example ships a `dynamo.pipeline-strict/v1`
   document yet; the strict path is exercised by the authorization test's
   in-memory documents.
5. **Widths 9–63 are boundary-tested, not exhaustive** (2^126 pairs is
   infeasible). Widths 1–8 are exhaustive; 8/16/32/64 add boundary sets and a
   1000-pair fixed-seed sweep per operator. This is evidence about the
   implementation, not a universal-equivalence proof.
6. **Two oracle divergences remain**, both on hand-built *ill-formed* nodes
   whose declared node width is narrower than an operand width:
   `Shl 8 (1:i8) (256:i16)` (canonical 1, oracle 0) and
   `AShr 16 (0x80:i8) (1:i8)` (canonical 0x40, oracle 0xc0). The canonical
   engine follows docs/17's node-width rule; the oracle uses the operand width.
   `e_bin` never constructs such nodes, so they lie outside the well-formed
   corpus — but the oracle and the encoder should still agree, so this is open.
   (A00's blotter entry "9/9 probes agree" predates the deliberate revert of
   the interim shift-threshold rule in `874182adf`; it is stale.)
7. **W09 and W11 are not merged.** `facet_executor.hpp`/`orchestration_test`
   (executable facet orchestration) and `adversarial_test.cpp` (independent
   adversarial audit) are absent. Their targets are already allowlisted in
   `host/cmake/dynamo_agents.cmake` and will register on merge; the pipeline
   demonstration still uses a synthetic runner (which now correctly fails
   closed).
8. **Bounded evidence is not proof.** 8 sampled inputs per lowering hop, the
   35 254 oracle cases, the ~2.29 M reference cross-checks and every z3
   identity are evidence or finite-identity proofs — never universal
   equivalence, and never a substitute for a discharged obligation.
9. **`dynamo.bench-cli` cannot pass in a sparse checkout** (missing `moonstone/`
   tree). It is reported as blocked, not as passing.

The full unresolved-scope register, including the exact commands and the
integration dependency graph, is `reports/W12.md` in the corrective-round
coordination root.

### 10.6 Truth conditions applied in this round

- `proved` / `certified` only from a discharged obligation, a real solver
  `unsat` on the negated goal, replayed certificate evidence, or a sound
  finite-domain enumeration — never from a metadata hash, a `verified` boolean,
  an identifier prefix, a mock, or a solver `unknown`/timeout.
- `unknown`, `malformed`, `error`, `sat` (when validity was claimed) and
  `domain_too_large` are all conservative outcomes; they never raise a status.
- Bounded/differential execution is labelled **evidence** in the test output
  itself, and is shown where possible to be able to **refute** (the
  `add→sub` lowering corruption, the `x+1 == x` SMT refutation, the
  `x^x == 0` enumeration with a witness).
- Where a fix could not be made without breaking a frozen file, the path is made
  to **fail closed** and the defect is recorded (F-1), not silently preserved.
