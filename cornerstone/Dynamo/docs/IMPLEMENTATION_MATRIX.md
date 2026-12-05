# Implementation completeness matrix (FINAL — signed off by A00, 2026-12-03)

> **Verified at baseline revision `4928da1ecca1a380e35afebb341e1c63a3ca69e4` /
> W06 `d33819d0e091caa1d9347b3c2647bc499600c5e9` (branch `completion/w06`),
> 2026-12-05.** `d33819d0` is the commit that produced these tables; the
> handoff in the round's coordination directory repeats it. The *status*
> column describes each round's
> own tree; only the "Current suite" counts, the open-register text for
> O-6/O-7/O-10 and the per-test numbers marked below were re-measured at this
> revision. Where a row quotes an older count it is that row's round, not this
> one.

> **Reading note.** The tables record the original and corrective rounds,
> including their test counts and open items. See [STATUS.md](STATUS.md) for
> the current state after the W13–W18 and embedding ABI merges.

See `docs/STATUS.md` for the full supported scope, `docs/DECISION_LOG.md` for
governing decisions, and `docs/FINAL_REPORT.md` for the evidence-backed release
report. A row is **complete** only when backed by a passing compiled test that
A00 recompiled and ran on the merged tree — never a stub, placeholder or proposal
(instructions 87-88).

## How the first round was verified (historical, by A00)

All twelve agent branches were merged into `master` with **zero conflicts**
(disjoint ownership). A00 then ran a fresh CMake configure, a full build, the
complete CTest suite, and an ASan/UBSan standalone pass. The counts in this
section (51/51, then 57/57, then 59/59) belong to their own rounds; the current
numbers are in the corrective-round matrix at the end of this file.

Original run:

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

## Corrective round (current) — demonstrated, documented, open

Date 2026-12-03. Base `master` @ `a30e6874a`. Owned and reconciled by W12
(sources: `reports/W01..W10` and `contracts/W01..W10` in the corrective
coordination root, plus W12's own runs). Evidence was **re-run in this
worktree**; where a number could not be reproduced it is marked as reported.

### Legend for this section

| Status | Meaning |
| --- | --- |
| `demonstrated` | A compiled test in this tree reproduces the claim; command + count recorded in `docs/FINAL_REPORT.md` §10.2. |
| `proved (finite)` | A closed finite-width identity discharged by a real solver (`unsat` on the negation) or by complete enumeration of a declared finite domain. Bounded to that obligation. |
| `documented` | A scope/design/binding statement with no executable evidence in this tree. |
| `open` | Known, reproduced (or reported) and **not fixed** in this tree. Never counted as done. |

### Matrix

| Area | Worker | Deliverable | Status | Evidence (this tree) |
| --- | --- | --- | --- | --- |
| Normative bit-vector semantics | W01 | `docs/17` §11–§14 + Appendix A; `host/include/dynamo/bitvec_ref.hpp`; extended `semantic_vectors_test.cpp` | `demonstrated` | `dynamo.agent.semantic_vectors_test` `PASS=99 FAIL=0`; ~2.29 M `eval`-vs-reference cross-checks; exhaustive widths 1–8 |
| Execution contract (parallel / undefinedness / budget / traps) | W02 | `docs/18`; `exec_contract.hpp`; `exec_contract_test.cpp` | `demonstrated` | `PASS=136`; **59 obligations** (54 normative, 5 interpretation) `conform=59 known_defect=0`; empty pinned-defect registry; 3 waivers asserted conforming; 3 mutant evaluators rejected |
| Independent normative oracle | W03 | `oracle.hpp`; `oracle_crosscheck_test.cpp` | `demonstrated` (2 probes were `open` in that round; all 9 agree at `4928da1e`) | 35 254 cases in that round's tree; **35 311 cases, 0 mismatches** when re-run at `4928da1e` (10 z3 `unsat` discharges + 1 `sat` control, 9/9 probes agree); divergences G3a/G3b recorded in the Open register |
| SMT encoder fidelity + gated real backend | W04 | `proof_engine.hpp` (additive); `proof_backend_test.cpp` | `demonstrated` / `proved (finite)` | `141/141`; **17 real z3 runs** (16 `unsat`: 12 proved-validity, 4 conditional-validity; 1 `sat` refutation) |
| Replayable certificates | W05 | `certificate.hpp`; `certificate_replay_test.cpp` | `demonstrated` / `proved (finite)` | `54/54`; forged/recomputed-hash/wrong-obligation/tampered-rule/`domain_too_large`/v1-self-hash all refused; 128 rule/width points re-derived sound |
| Fail-closed pipeline authorization | W06 | `pipeline.hpp` `a10::strict`; `pipeline_authorization_test.cpp`; legacy path fails closed (F-1) | `demonstrated` | `PASS=112` when re-run at `4928da1e` (the round's own tree printed `PASS=67`); untyped dependency, type disagreement, multi-producer ambiguity, stale provenance, self-issued/under-domained certificates refused |
| Shared normalization library | W07 | `normalize.hpp`; delegation in `rewrite_engine.hpp`/`synthesis_engine.hpp`/`lowering.hpp`; `normalize_test.cpp` | `demonstrated` | 86 checks; effectful subtrees never reordered; width changes insert `Zext` or decline; global synthesis budget; unsound mutant rejected |
| Canonical consolidation bridge | W08 | `canonical_bridge.hpp`; `bridge_test.cpp` | `demonstrated` | 119 checks; unbound/renamed/mistyped/unknown-semantics declarations rejected, never approximated |
| Executable facet orchestration | W09 | `facet_executor.hpp`; `orchestration_test.cpp`; `dynamo execute` + `dynamo-execute-project` tool | `demonstrated` | 65 checks over six Forge stages; `dynamo.execute-cli` runs the project through the public driver and fails closed on a missing project |
| Whole-program cross-IR lowering | W10 | `program_lowering.hpp`; `program_lowering_test.cpp` | `demonstrated` (bounded evidence) | 75 checks; 8/8 sampled inputs per hop; `add→sub` corruption refuted 2/8; certificates re-derive independently |
| Adversarial correctness audit | W11 | `adversarial_test.cpp` | `demonstrated` | 167 guards, 0 holes; SMT-vs-evaluator fuzz 1600/1600 definedness, 1457/1457 value agreement (z3-confirmed); D1–D3 fixed and guarded |
| Release docs reconciliation | W12 | `README.md`, `docs/STATUS.md`, `docs/FINAL_REPORT.md`, `docs/IMPLEMENTATION_MATRIX.md`, `reports/W12.md` | `demonstrated` (this file) | JSON validated with `python3 -m json.tool`; YAML parsed; relative links checked; fresh configure/build/`ctest` run; 8/8 corrective tests ASan/UBSan-clean |

### Defects fixed this round

Summarised here; the detailed evidence table is `docs/FINAL_REPORT.md` §10.1.

| Defect | Nature | Fixed by |
| --- | --- | --- |
| D-1 parallel write capture | A state diff cannot see a write equal to the pre-state, so a conflicting `Parallel` sibling was mis-merged | A00 `c7c88e088` (explicit `write_log`); W02 obligations |
| Freeze laundering | `freeze` manufactured a defined `0` after a trap / budget exhaustion | A00 `2c2d85af3` |
| Call recursion depth | `max_call_depth` bounded AST depth, not recursion | A00 `af41eb116` |
| F-1 legacy authorization | `verified` boolean / id prefix / self-hashed certificate accepted as proof | A00 `874182adf` (fail closed) |
| SMT encoding (comparison width, `sext`, shifts, `Select`, division) | Five divergences from docs/17, including a false "equality" for `eq_i32(2,4)` | W04 (additive) |
| Self-hash certificates | v1 `evidence` was a hash of the certificate's own fields | W05 v2 replay spine |
| D1 witness/hash binding | the pipeline replay adapter replayed witness terms from the document without binding them to the artifact hashes | A00 (adapter binding) |
| D2 occurrence-width binding | a wider nested variable occurrence escaped the declared-domain check, proving a false rewrite and authorizing a stage | A00 (both replay engines) |
| D3 freeze of a void statement | `freeze(store)` produced a defined width-0 value and bypassed `Parallel`'s value-less rule | A00 `freeze` void guard |

### Open register

Every item below is unfixed in this tree and is **not** claimed complete. IDs
are stable for follow-up.

| ID | Severity | Item | Reproduced? | Owner |
| --- | --- | --- | --- | --- |
| O-1 | closed | a05/a06 mixed-width narrowing: `Add_32(x_8,0_32)` is now `Zext` or declined, never `x_8`; the narrowing pair is `unknown`. W07 merged; A00 proof fix. | fixed | A00/W07 |
| O-2 | closed | `a07::semantic_hash` no longer sorts effectful commutative operands (W07). | fixed | W07 |
| O-3 | closed | W07 `normalize.hpp` + `normalize_test.cpp` merged. | fixed | A00 |
| O-4 | closed | W09 `facet_executor.hpp`/`orchestration_test.cpp` merged; public `dynamo execute` wired. | fixed | A00 |
| O-5 | closed | W11 `adversarial_test.cpp` merged; its D1–D3 findings fixed. | fixed | A00 |
| O-6 | medium | **Text corrected at 4928da1e; still open.** Enumerative replay is bounded: certificate rule soundness defaults to `max_assignments = 1 << 16` and refuses any metavariable of width ≥ 32 (`domain_too_large`); strict term replay enumerates at most 20 *total* input bits (`kMaxDomainBits`, width × variables) and at most `kMaxDomainVars = 4` variables. Beyond 20 bits, `modular-affine-v1` / `modular-polynomial-v1` coefficient comparison covers same-width domains up to 64 bits (limits: degree 16, depth 128, 512 monomials, 65,536 work units); a term in neither fragment is refused. Verified by probe: 8-bit → 256 assignments, 20-bit → 1,048,576, 4×5-bit → 1,048,576, 5 vars → `domain may declare at most 4 variables`, 64-bit `(x+1)*(x+1)` → polynomial verified, 24-bit `and` → `unsupported polynomial operation`. There is no 64-bit exhaustive replay, and 64-bit rule soundness is `machine_checked == false` (`trusted-smt`) or `Unknown/domain_too_large`. | yes | W05/W06 |
| O-7 | closed | **Closed by the completion round.** `dynamo execute --schedule FILE` parses a user-authored `dynamo.pipeline-strict/v1` document (`examples/14-strict-schedule`), refuses ambiguity, cycles, duplicate producers, undeclared outputs and stages with no backing adapter *before* execution, and `dynamo execute --replay REPORT` re-derives the obligation in a fresh process. Example 13 and the strict C++ API are unchanged; a project with only the legacy `dynamo.pipeline/v1` keeps the legacy path. Evidence: `dynamo.strict-driver-cli` (60 checks, including tampered payload/dependency/domain/certificate refusals) and `dynamo.execute-cli`. | fixed | W07 |
| O-8 | low | Widths 9–63 are boundary-tested, not exhaustive; 8/16/32/64 add boundary sets and fixed-seed sweeps only. | yes | W01/W03 |
| O-9 | low | Two oracle divergences on hand-built ill-formed nodes (`Shl 8` with a 16-bit amount: 1 vs 0; `AShr 16` of an 8-bit `0x80`: 0x40 vs 0xc0). `e_bin` never builds them, but oracle and encoder should agree. | yes, W12 | W03 |
| O-10 | low | **Mechanism recorded at 4928da1e; still open in a sparse checkout.** `dynamo.bench-cli` needs `moonstone/mahak/suites/dynamo-ir.json` *and* the example projects its fixtures point back into. `host/tests/bench_cli.py` resolves it as `Path(argv[1]).resolve().parents[3] / "moonstone/mahak/suites/dynamo-ir.json"`; CTest passes the `<build>/dynamo` symlink, which resolves into the source tree. `check_cases()` reads the file, so absence raises `FileNotFoundError` and the test **fails** (exit 1) — there is no skip. Reproduced; the present case passes here (`35/75 dynamo.bench-cli ... Passed`). | yes (environment) | A00 |
| O-11 | — | No native/machine-code/object decoding (by design; `docs/16`). The DRVM v1 / DSVM v1 readers are toy wire formats. | documented | — |
| O-12 | — | Bounded evidence is not proof: 8 sampled inputs/hop, 35 311 oracle cases (35 254 in the corrective round), ~2.29 M reference cross-checks, finite z3 identities. | documented | — |

### Current suite

**75 CTest targets: 75 pass, 0 fail** — measured at revision `4928da1e` on
2026-12-05 with `ctest -N` (`Total Tests: 75`) and
`ctest --output-on-failure` (`100% tests passed out of 75`, 65.10 s). W01
independently measured the same 75/75 in its own worktree (three runs, 64.18 s /
77.54 s / 63.17 s, with z3 on `PATH` so no solver section was skipped); see
`docs/BASELINE_EVIDENCE.md`. That run includes `dynamo.bench-cli`, which
validates the opt-in Mahak profile and performs no measurement; it passes only
because `moonstone/mahak/suites/dynamo-ir.json` is present (see O-10).

Enumerated from `ctest -N` at this revision, the 75 targets are:

| Group | Count | Examples |
| --- | --- | --- |
| `dynamo.agent.*` standalone agent/host tests | 33 | `dynamo.agent.pipeline_test`, `dynamo.agent.proof_backend_test`, `dynamo.agent.strict_example_test` |
| Legacy library, adapter, verifier and CLI targets | 39 | `dynamo.embed`, `dynamo.e2e`, `dynamo.bench-cli`, `dynamo.ssa-rewrite`, `dynamo.register-lift-cli` |
| Post-corrective CLI gates | 3 | `dynamo.execute-cli`, `dynamo.semantic-cli`, `dynamo.forge-examples-cli` |

The corrective round's own prose counted ten new agent targets plus the
`dynamo.execute-cli` gate over a 60-target baseline, which gives 71, not 75.
The difference is real and its provenance was not reconstructed; this table
records the measured groups instead of re-deriving the delta. Only the total is
asserted.

### Completion round 1 merge

The eight-worker completion round merged on 2026-12-05 at `b0f586630`
(`master`), adding eight targets to the 75 above:

| Target | Pins |
| --- | --- |
| `dynamo.width-discipline` | the single shift/rotate width rule across evaluator, oracle, normalizer and SMT encoder (O-9) |
| `dynamo.semantic-json-strict` | duplicate JSON keys, lossy versions, NUL/invalid UTF-8 refused at ingestion |
| `dynamo.input-hardening` | 70-document corpus over the SSA and VM parsers, with stable refusal codes |
| `dynamo.replay-crosscheck` | the three replay schemes forced onto identical terms, both sides of every budget |
| `dynamo.randomized-differential` | seeded 100k-case three-way differential, widths 9–63 and 64-bit edges |
| `dynamo.strict-driver-cli` | user-authored strict schedule, fresh-process replay, mutation refusals |
| `dynamo.bundle-replay` / `dynamo.bundle-cli` | versioned certificate bundles, offline replay, seven outcome classes |

**83 CTest targets: 83 pass, 0 fail** at `b0f586630`
(`100% tests passed out of 83`, 75.83 s, GCC 16.2.1, z3 5.0.0 on `PATH`).
`dynamo.bench-cli` still passes only because `moonstone/mahak` is present (O-10).
