# Status and roadmap

Dynamo builds as a standalone host library and driver. The implementation is
progressive: it can inspect declarations and execute individual Pebble adapters,
but it does not yet execute an IR's CCAMR Lua callbacks or compose the adapters
into an automatic optimization pipeline.

## Corrective round (current): demonstrated, documented, open

A corrective round hardened the canonical semantics and the verification gates
instead of adding features. It is additive except where an unsafe path now
fails closed. The normative semantics are
[17-bitvector-semantics.md](17-bitvector-semantics.md); the execution
obligations are [18-execution-contract.md](18-execution-contract.md). Full
evidence is in [FINAL_REPORT.md](FINAL_REPORT.md) §10 and per-facet status in
[IMPLEMENTATION_MATRIX.md](IMPLEMENTATION_MATRIX.md).

**Measured in this tree** (fresh `cmake` configure + build, then `ctest`):
**67 CTest targets, 66 pass, 1 environment-blocked**. The single failure,
`dynamo.bench-cli`, reads `moonstone/mahak/suites/dynamo-ir.json`, which is
absent from a sparse checkout; it is not a code regression. The eight
corrective-round tests below are also clean under `-fsanitize=address,undefined`.

**DEMONSTRATED** (compiled test in this tree; counts recorded):

| Capability | Evidence (CTest target) |
| --- | --- |
| Parallel write capture (D-1): explicit `write_log`, conflict traps, pre-state preserved, nothing logged | `dynamo.agent.exec_contract_test` — `PASS=136`, 59 obligations (54 normative + 5 interpretation), `conform=59 known_defect=0`, 3 former waivers asserted conforming, 3 mutant evaluators rejected |
| `Freeze` cannot launder a trap or budget exhaustion | obligations `freeze.does-not-launder-trap`, `freeze.does-not-launder-div0`, `freeze.does-not-launder-budget`, `freeze.in-child-no-launder`; oracle probes `W03-D3a/D3b` now agree |
| `max_call_depth` bounds recursion, not AST depth | obligations `call.deep-nesting-not-recursion`, `call.recursion-bounded`, `call.recursion-within-depth`; oracle probes `W03-D1a/D2a` now agree |
| Legacy pipeline authorization fails closed (defect F-1) | `dynamo.agent.pipeline_authorization_test` — `PASS=67`; forged, self-hashed, unrelated and under-domained certificates refused; `integration_demo` asserts the refusal |
| SMT encoder matches docs/17 (comparison width, `sext`, saturating shifts, non-zero `Select`, division definedness) | `dynamo.agent.proof_backend_test` — `141/141` checks, 17 real z3 runs (16 `unsat`: 12 proved-validity + 4 conditional; 1 `sat` refutation control) |
| Certificates must replay; self-hash is metadata | `dynamo.agent.certificate_replay_test` — `54/54`; forged verdict, recomputed-hash forgery, wrong obligation, tampered rule, 64-bit `domain_too_large` and the v1 self-hash document refused; 128 rule/width points re-derived |
| Strict, replay-bound pipeline authorization | `dynamo.pipeline-strict/v1` path in the same 67 checks (untyped dependency, type disagreement, multi-producer, stale provenance, out-of-bound domain refused) |
| Independent normative oracle (does not call `sem::eval`) | `dynamo.agent.oracle_crosscheck_test` — 35 254 cases, 0 mismatches, 7/9 probes agree, 10 z3 discharges + 1 sat control |
| Normative tables + independent reference | docs/17 §11–§14 + Appendix A; `dynamo.agent.semantic_vectors_test` — `PASS=99`, ~2.29 M `eval`-vs-`bitvec_ref` cross-checks |
| Canonical consolidation bridge (declarations, CCAMR projection, SSA, register/stack VM) | `dynamo.agent.bridge_test` — 119 checks; unbound/renamed/mistyped declarations rejected explicitly |
| Whole-program lowering Forge→Mirth→StackVM with executable evidence | `dynamo.agent.program_lowering_test` — 75 checks; 8/8 sampled inputs per hop; a corrupted `add→sub` is refuted by the sampler |

**DOCUMENTED only** (no executable evidence in this tree): native/machine-code
and object decoding (see [16-binary-lifting-and-lowering-scope.md](16-binary-lifting-and-lowering-scope.md));
facet Lua files and data-plane contracts as declarative companions; Pebble trust
levels in [../interop/PEBBLE_BINDINGS.yaml](../interop/PEBBLE_BINDINGS.yaml);
the verified lowering's compositional/local (not whole-program SMT) proof
principle.

**OPEN** (known, not fixed here — not claimed as done):

1. **Mixed-width narrowing yields a false `certified`.** a05
   (`rewrite_engine.hpp`) and a06 (`proof_engine.hpp`) still canonicalize
   `Add_32(x_8,0_32)` to `x_8`, so `slt(add32(x_8,0),y)` and `slt(x,y)` certify
   as equal although evaluation gives `0` vs `1` at `x = 0x80`. W07's
   `normalize.hpp` restores an explicit `Zext` but is **not merged**. The
   shipped `wave -> threeaddr` certificates are width-preserving and unaffected;
   the rule set is not width-sound in general.
2. **`a07::semantic_hash` sorts commutative operands without an effect gate**, so
   `Add(Store(8,5), SDiv(1,0))` and its swap hash equally although one commits
   the store and the other traps first.
3. **Replay is bounded.** Metavariable product ≤ 2^16; strict pipelines cap at
   `kMaxDomainBits = 20`/`kMaxDomainVars = 4`; 64-bit rule soundness is
   `machine_checked == false` or refused.
4. **Strict pipeline format only.** Both example pipelines use the legacy
   `dynamo.pipeline/v1` and declare `requires`, so the legacy executor refuses
   them by design; no example ships a strict document yet.
5. **Widths 9–63 are boundary-tested, not exhaustive**; widths 1–8 are
   exhaustive, 8/16/32/64 add fixed-seed sweeps.
6. **Two oracle divergences** remain on hand-built *ill-formed* nodes whose node
   width is narrower than an operand width (`Shl`/`AShr`); `e_bin` never builds
   them.
7. **W09 (`facet_executor.hpp`, `orchestration_test`) and W11
   (`adversarial_test.cpp`) are not merged.** Their targets are already in the
   `host/cmake/dynamo_agents.cmake` allowlist and register automatically.
8. **Bounded evidence is never a proof.** Sampled execution, the oracle corpus,
   the reference cross-checks and the z3 identities are evidence (or
   finite-identity proofs), not universal equivalence.

## Canonical semantic model and facets (current integration revision)

This revision adds a **second, additive path** on top of the driver described
above. It is exposed through the header-only C++ library, a standalone CTest
suite, and one NEW additive driver verb `dynamo semantic <FILE.sem.json>` (W1);
the legacy driver verbs are unchanged. The new engines **are compiled and
executed in this checkout**: the corrective-round tree has 67 CTest targets, 66
of which pass here (the one failure is the environment-blocked `dynamo.bench-cli`
described above), all corrective-round tests are ASan/UBSan-clean, and the
cross-engine `integration_demo` passes 40/40 checks. A second fix round
(W1–W3) closed the previously-open
driver-reachability, proof-solver, synthesis-verifier, bidirectional-lifting and
canonical-ingest gaps. The 59/59 and 39/39 counts quoted in earlier revisions of
this section were historically correct for those rounds and are superseded by
the corrective-round numbers above. See
[IMPLEMENTATION_MATRIX.md](IMPLEMENTATION_MATRIX.md) and
[FINAL_REPORT.md](FINAL_REPORT.md) §8 and §10.

- **Frozen canonical model.** `host/include/dynamo/semantic.hpp` is the single
  authoritative, representation-independent `dynamo::sem::SemanticModel`
  (protocol `dynamo.semantic-model/v1`, version 1.0.0). Its typed `SemExpr`
  semantics, stable content ids, deterministic (de)serialization, strongly typed
  verdicts and budgeted, UB-free evaluator are consumed by every facet engine.
  There is no competing opcode catalogue (ADR-001,
  [DECISION_LOG.md](DECISION_LOG.md)).
- **IRs as data declarations.** The `wave` (predicated dataflow) and `threeaddr`
  (linear) IRs are declared purely as `examples/09-wave-dialect/*.sem.json`
  public declarations plus a typed lowering contract and pipeline; adding an IR
  is a data declaration, not a C++ opcode change. `Dynamo.toml` pins
  `dynamo.ir/v1` and `benchmark.enabled=false`.
- **Header-only facet engines.** Eleven agents (A01..A11) deliver header-only
  C++20 modules in `host/include/dynamo/<mod>.hpp` (canonical model/registry,
  ingestion, IR generation, abstract analysis, rewriting, proof, synthesis,
  effect/interpreter, lowering, pipeline and correctness infrastructure), each
  in its own `dynamo::sem::aXX` namespace with a standalone
  `host/tests/<mod>_test.cpp`. Each is compiled and tested in its own worktree;
  see [IMPLEMENTATION_MATRIX.md](IMPLEMENTATION_MATRIX.md) for per-facet,
  evidence-backed status. A12 registers them as standalone CTest targets via
  `host/cmake/dynamo_agents.cmake` (an explicit allowlist, so no duplicate
  targets with the existing tests).
- **Verified lowering and truth rules.** Lowering `wave -> threeaddr` is
  proof-grade via sound canonicalization + reflexivity with independently
  checkable, versioned certificates; bounded/differential execution is evidence,
  never a universal proof (ADR-003, ADR-004). All verdicts are strongly typed.
  This holds for the shipped width-preserving rules and same-width fixtures; it
  is **not** a general claim about the a05/a06 rule set (see OPEN item 1).
- **Integration is complete and verified (post-merge, by A00).** The cross-engine
  `integration_demo.cpp` drives every facet over the `wave` dialect and proves
  the `wave -> threeaddr` lowering; the full `ctest` (66 of 67 targets pass here;
  `dynamo.bench-cli` is environment-blocked) and a sanitizer pass over the
  corrective-round tests have been run on the merged tree. Evidence in
  [FINAL_REPORT.md](FINAL_REPORT.md) §10. The verified-lowering claim is limited
  to width-preserving rules and the shipped same-width fixtures: the a05/a06
  canonicalizers are not width-sound for mixed-width nodes (OPEN, above).

The pre-existing driver verbs (`init/check/build/facet/verify/doc/bench`) are
unchanged and an additive `semantic` verb was added (W1); the completion table
below remains accurate for the legacy layer. The new layer does not alter
`dynamo.ir/v1`, existing public header signatures, or any existing driver verb
(ADR-005). Benchmarking stays opt-in.

## Completion

| Area | State | Evidence |
| --- | --- | --- |
| IR project specification | Pinned as `dynamo.ir/v1` | [Defining an IR](03-defining-an-ir.md), `driver/schema/dynamo-ir-v1.schema.json` |
| Driver and contract validation | `init`, `check`; valijson validates project JSON contracts | [Driver](../driver/README.md), `tools/validator/` |
| `ldynamo` | Normalizes linear operation signatures and graphical node and edge types, kinds, invariant names and effect names. Indexes facet descriptors without running Lua. | `host/src/model.cpp`, `dynamo.model`, `dynamo.graph-model` |
| Tree control plane | Normalizes expression and width type names, operator names, arities, types, traits and invariant names. | [05-tree-dialect-interop](../examples/05-tree-dialect-interop/README.md), `dynamo.model` |
| C11 generation | `build` emits operation and fixed-capacity program builders and structural verifiers for linear profiles. They check bounds, opcode, arity and presence of operand handles, not operand types, effects or control flow. | `host/src/emit_c11.cpp`, `dynamo.builder`, `dynamo.program` |
| VM control planes | `stack_vm` preserves state, instruction encodings and stack effects and runs explicitly bound i32 programs. `register_vm` preserves register state and lifting declarations and runs explicitly bound i64 programs with branches and jumps. Both use Firestone. | [Stack VM programs](09-stack-vm-programs.md), [Register VM programs](10-register-vm-programs.md), `dynamo.vm-cli` |
| Stack VM control flow | Signed i32 bindings include `dup`, `swap`, `pop`, jump and zero/nonzero branches. Firestone checks reachable join heights and executes loops under source-instruction budgets; unreachable stack states are ignored, but targets and fall-off are checked everywhere. Declared binary encodings and Lua callbacks remain illustrative; DSVM v1 is a separate wire contract. | [Stack VM programs](09-stack-vm-programs.md), `dynamo.stack-vm`, `dynamo.vm-cli` |
| Register VM cells and calls | Fixed explicitly initialized i64 cells, zero-argument internal i64 functions and recursion, private activation registers, shared run-local memory, call-depth limits and source-instruction budgets use Firestone typed objects and execution. Parameterized or native calls remain open. | [Register VM programs](10-register-vm-programs.md#fixed-cells-and-internal-calls), [example 07](../examples/07-register-memory-calls/README.md), `dynamo.register-memory-calls`, `dynamo.register-memory-calls-cli` |
| Stack VM cells and calls | Fixed explicitly initialized i32 cells, zero-argument internal i32 functions and recursion, private activation operand stacks, shared run-local memory, call-depth limits and source-instruction budgets use Firestone typed objects, hidden object handles and execution. Bytecode decoding, SSA lifting, parameterized and native calls remain outside this extension. | [Stack VM programs](09-stack-vm-programs.md#fixed-cells-and-internal-calls), [example 08](../examples/08-stack-memory-calls/README.md), `dynamo.stack-memory-calls`, `dynamo.stack-memory-calls-cli` |
| Markdown generation | `doc` writes a reference for linear, graphical, tree and VM profiles without executing their declarations. | `host/src/documentation.cpp`, `dynamo.documentation`, `dynamo.model`, `dynamo.vm-cli` |
| Analysis facet | Wetstone SCCP | `host/src/adapters/analysis.cpp`, `dynamo.analysis` |
| Rewrite facet | Blackstone kernels over a single-block SSA lift | `host/src/adapters/rewrite.cpp`, `dynamo.e2e` |
| Proof facet | `verify --contract` discharges an explicit schema-validated JSON obligation on `headstone/SMTLIB2`. Only `proved` exits successfully. This verdict concerns the supplied obligation, not the whole IR. | `host/src/adapters/proof.cpp`, `dynamo.proof`, `dynamo.verify-cli` |
| Typed SSA programs | `verify --program` checks concrete integer SSA programs with Firestone: terminators, branch targets, single assignment, dominance, types and phi edges. | [SSA format and verifier](08-ssa-programs.md), `dynamo.ssa`, `dynamo.ssa-cli` |
| Project-defined SSA invariants | `verify --program ... --invariants ...` evaluates eight structural predicates from a schema-validated `dynamo.invariants.v1` contract. `--allow-lua-invariants` explicitly enables a bounded pure `return EXPR` subset parsed by CCAMR over immutable verified SSA views; full Lua and facet callbacks remain unsupported. Profile names map to the baseline SSA verifier or explicit contract labels. Unsupported source, errors and exhaustion are `unknown` and fail. | [Project invariants](12-project-invariants.md), `dynamo.invariants`, `dynamo.invariants-cli`, `dynamo.lua-invariants`, `dynamo.lua-invariants-cli` |
| SSA translation validation | `verify --program ... --against ...` checks integer return-value equivalence on bounded acyclic CFGs, including branches and phis. | [Checking a rewrite candidate](08-ssa-programs.md#checking-a-rewrite-candidate), `dynamo.ssa-compare`, `dynamo.ssa-compare-cli` |
| Verified SSA rewrite | `verify --program ... --rewrite PASS[,PASS...]` applies the selected passes in order over the fixed integer SSA subset. For SMT-validated passes it verifies the final program and proves return-value equivalence with the source before emitting a changed candidate; per-pass change counts are reported. The exclusive loop rule is listed separately below. | [Generating a verified rewrite](08-ssa-programs.md#generating-a-verified-rewrite), `dynamo.ssa-rewrite`, `dynamo.ssa-compare-cli` |
| SMT-validated rewrite catalogue | `rooted-dce`, `const-fold` and `copy-prop`, plus `const-prop` for same-block constant operand substitution, `algebraic` for the specified typed modular identities, and `cse` for exact pure expressions within one block. The pipeline and report fields remain stable; final structural verification and a `proved` source comparison gate every changed candidate from these passes. Tests cover no-op and partial pipelines, types, dominance, block boundaries and final `unknown` proof rejection. | [Pass table](08-ssa-programs.md#generating-a-verified-rewrite), [combined fixture](../examples/02-graphical-ssa/contracts/ssa.catalogue.json), `dynamo.ssa-rewrite`, `dynamo.ssa-compare-cli` |
| Loop-aware SSA rewrite | Exclusive `loop-algebraic` replaces the specified identities in reachable cyclic blocks. Firestone SCCs select blocks; an independent structural checker requires identical CFG, phis, signature and instruction positions. Releases use `certified` and a `loop-algebraic.v1` certificate, with no SMT verdict. Nested, irreducible and nonterminating loops are supported within the SSA verifier's bounds; mixed pipelines and disconnected CFGs are refused. | [Structural rule and proof conditions](08-ssa-programs.md#a-checked-structural-rule-for-loops), [loop fixture](../examples/02-graphical-ssa/contracts/ssa.loop-algebraic.json), `dynamo.ssa-loop-rewrite`, `dynamo.ssa-compare-cli` |
| Concrete SSA evaluation | The C++ API evaluates verified integer SSA at one input. Loops are supported under an explicit step budget. | [Evaluating one input](08-ssa-programs.md#evaluating-one-input), `dynamo.ssa-evaluate` |
| Bounded binary lifting | `verify --register-program ... --lift` lifts decoded acyclic i64 register programs with live-register phis and multiple returns. Every emitted program passes SSA verification and a concrete VM/SSA return comparison at the empty input; this is not an SMT proof. Loops, trapping executions and inconsistent live register kinds are refused. | [Binary lifting](11-binary-lifting.md), `dynamo.register-vm-lift`, `dynamo.register-lift-cli` |
| Toy bytecode ingestion | `verify --register-bytecode` decodes canonical DRVM v1 bytes (at most 4096 records / 98,320 bytes), resolves explicit project semantic bindings and feeds the same checker and optional lifter. Malformed bytes and missing/ambiguous bindings fail. No object or native decoding is claimed. | [Wire format and limits](13-register-bytecode.md), `dynamo.register-bytecode`, `dynamo.register-bytecode-cli` |
| Toy stack bytecode ingestion | `verify --stack-bytecode` decodes canonical DSVM v1 bytes (at most 4096 records / 49,168 bytes) for the scalar and control opcodes, resolves explicit project semantic bindings and feeds the same stack checker. Malformed bytes, noncanonical fields and missing/ambiguous bindings fail. Cells, functions, lifting, objects and native instructions are outside this wire format. | [Wire format and limits](14-stack-bytecode.md), `dynamo.stack-bytecode`, `dynamo.stack-bytecode-cli` |
| Synthesis facet | Bounded enumeration and candidate equivalence checking on `headstone/SMTLIB2` | `host/src/adapters/synthesis.cpp`, `dynamo.synthesis` |
| Worked example | [01-linear-3ac](../examples/01-linear-3ac/README.md) uses all four adapters with separate contracts and generates documentation. The rewrite proof models add-zero; the synthesis request is independent. The CLI workflow is also exercised from outside the checkout. | `dynamo.e2e`, `dynamo.integration`, `dynamo.workflow-cli` |
| Mahak profile | `bench --plan` lists runnable cases; `bench` explicitly opts in to measurement. | [Benchmarking](07-benchmarking.md), `dynamo.bench-cli` |

## Roadmap

| Phase | Deliverable | Evidence or remaining work |
| --- | --- | --- |
| 1 | Specification, glossary, facet catalogue, examples, Pebble bindings, Mahak profile | [Documentation map](README.md) |
| 2 | Project schema, `init`, `check`, contract validator | All eight example projects are covered by the conformance suite. |
| 3 | CCAMR ingestion, descriptor dispatch, C11 emission | `dynamo.integration` builds a generated header and compiles a C11 consumer. |
| 4 | Four Pebble adapters | Each facet runs against a real Pebble, covered by `dynamo.e2e`. |
| 5 | Builders, verifiers, documentation and executed examples | Worked examples cover linear builders, typed SSA verification, an acyclic rewrite pipeline, certified `loop-algebraic`, structural invariants and bounded Lua predicates, VM execution with register and stack cells and internal calls, DRVM v1 and DSVM v1 byte ingestion and scalar lifting, and explicit SMT-LIB2 obligations. Native/object ingestion, broader loop transformations and arbitrary Lua callbacks remain open. |

## Open decisions

1. **TOML schema version.** **Resolved:** `dynamo.ir/v1`. The manifest keys in
   [Defining an IR](03-defining-an-ir.md) include the optional
   `[data_plane] homoiconic` path used by example 03.
2. **Facet ABI.** Dynamo reads returned tables statically and indexes
   descriptors by kind and name. The backend callback ABI remains open.
3. **Contract schema URIs.** Whether `$id` values are URNs, repository-relative
   paths or URLs, and where versioned schemas are stored.
4. **Normalised control-plane model.** The linear model preserves operation
   order and uses names as identifiers; it carries ordered operands and optional
   result types. The graphical model supports declaration inspection; richer
   graph semantics remain open. Stack, register VM and tree declarations are
   normalised. Executable tree semantics and custom control-plane models remain
   open.
5. **Driver CLI.** **Resolved:** the v1 verbs are `init`, `check`, `build`,
   `facet`, `verify`, `bench`, `doc`.
6. **Adapter trust levels.** What evidence upgrades an `external` adapter to
   `checked`, and who records it.
7. **Measurement integration.** Mahak records timings for the runnable cases.
   Driver-emitted workload metrics and cost-contract versioning remain open.

Resolve decisions here and update the affected examples, bindings and documents
in the same change.
