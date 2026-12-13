# Status and roadmap

Dynamo builds as a standalone host library and driver. It executes typed CCAMR
facet callbacks and composes typed strict stages with independently replayable
authorization. It also generates executable scalar C11 dialects, certifies
bounded SSA rewrites, and compiles a register-VM subset to Linux x86-64.

## Second completion round

| Area | Executable scope and evidence |
| --- | --- |
| Input boundaries | Bounded JSON for host stdin, invariants, contract adapters, and validator; bounded canonical JSON and term reads; replay mutation tests under ASan/UBSan. |
| Strict execution | [Wave, Forge, and example 13](21-strict-project-schedules.md) run through the driver and replay offline. Strict lowering independently reconstructs pure scalar source and target applications. The bundle CLI checks interrupted writes, retries, and concurrent publication. |
| Dialects | [Typed CCAMR callbacks](24-facet-callbacks.md) enforce input/output schemas, read-only import grants, and resource limits. [Embedding ABI v2](20-embedding-c-abi.md) exposes model artifacts, scalar execution, and replay alongside v1. The Skein fixture tests declaration parity and executable C11 consumers. |
| Proof and optimization | Registered modular rules replay over wide bit-vectors. The `branch-constants` pass certifies substitutions across joins and loop backedges; the test also checks a concrete counterexample and exhausted analysis budget. |
| Native code | [Register lifting and x86-64 ELF](11-binary-lifting.md): terminating loops and private cells lift to SSA; closed zero-argument functions compile, link, and execute natively. The object and executable validators reject changed branches, instructions, and call relocations. |
| Superoptimization | [Bounded SSA synthesis](ssa-synthesis.md) adopts strictly cheaper replacements after independent replay. The offline fixture cuts two SSA instructions to one; incorrect and more expensive proposals are rejected. |

General effectful and interprocedural transformations, wider ABI and native
code coverage, external proposal transport, native profitability measurements,
and release packaging remain open.

**Standalone build caveat:** a fresh configure succeeded during a documentation
audit, but `cmake --build ... --target dynamo` failed in
`native_x86_64.cpp`: `yellowstone/common/qdsl.hpp` could not find `DSLtk.hpp`.
The checkout contains the header, but the standalone target did not provide its
include path. The historical passing suite counts below do not verify this build.

The sections headed historical below record results and limitations at their
named revisions, not a fresh run or a current feature inventory. In particular,
later work added bounded typed callbacks, strict analysis/synthesis/lowering
adapters, and restricted native ELF support. See the relevant guides and the
completion table for their bounds.

## Verified baseline (historical)

Revision `4928da1ecca1a380e35afebb341e1c63a3ca69e4`, 2026-12-05, in a sparse
worktree containing the paths listed in [Prerequisites](#prerequisites-and-what-degrades-without-them).
Each row below was produced by the command in it, in this tree; numbers from
earlier rounds are presented as that round's, not re-measured. A pass is never
inferred from a skip.

| Check | Command | Result |
| --- | --- | --- |
| Suite size | `ctest -N` | `Total Tests: 75` |
| Suite result | `ctest --output-on-failure` | `100% tests passed out of 75`, 65.10 s |
| Suite after the completion round | `ctest -N` / `ctest` | `Total Tests: 83`; `100% tests passed out of 83`, 75.83 s (see §"Completion round 1") |
| Execution contract | `./exec_contract_test` | `PASS=136 FAIL=0`; `total=59 conform=59 known_defect=0 unregistered=0 CLEAN` |
| Independent oracle | `./oracle_crosscheck_test --strict` | `cross-check cases: 35311`, `mismatches: 0`, `discharged=10` (z3) |
| Certificate replay | `./certificate_replay_test` | `63/63 checks passed` |
| Pipeline authorization | `./pipeline_authorization_test` | `PASS=112 FAIL=0` |
| Normalizer | `./normalize_test` | `86 passed, 0 failed` |
| Cross-engine demo | `./integration_demo` | `PASS=40 FAIL=0` |
| Adversarial audit | `./adversarial_test` | `guards=167 holes=0 failures=0` |
| Mahak suite | `mahak validate moonstone/mahak/suites/dynamo-ir.json` | `ok (1 targets, 4 benchmarks)` |
| Mahak handoff | `dynamo bench --plan --mahak <mahak> --format json` | four cases listed, exit 0, no measurement |

The `dynamo.bench-cli` target passes **in this worktree** because
`moonstone/mahak/suites/dynamo-ir.json` is present (see [O-10](#open-register-reconciled-at-this-revision)).
In a truly sparse checkout that omits `moonstone/`, that target **fails**; it
does not skip.

## Completion round 1 (2026-12-05)

An eight-worker round merged at `b0f586630` completed the P0 correctness
baseline and the P1 strict-schedule milestone. **83 CTest targets, 83 pass, 0
fail** (`100% tests passed out of 83`, 75.83 s, GCC 16.2.1, z3 5.0.0 on `PATH`);
the 75-target figures below are the baseline that round started from.

What the round established, each with a new registered target:

- **One width rule** for shift and rotate amounts (`docs/17` §15), called by the
  evaluator, the independent oracle, the normalizer and the SMT encoder instead
  of re-derived in each; out-of-domain nodes are refused at ingestion and fail
  closed everywhere (`dynamo.width-discipline`). The historical O-9 *values* did
  not reproduce — the four backends already agreed on those two shapes; the
  defect was the per-backend rule, which is what is now removed.
- **Strict ingestion** of the semantic model: duplicate JSON keys, lossy version
  strings and NUL/invalid UTF-8 are refused (`dynamo.semantic-json-strict`).
- **Bounded raw input** for the SSA and VM parsers, with 20 stable refusal codes
  over a 70-document corpus (`dynamo.input-hardening`). Four entry points remain
  unbounded and are named here: the invariants contract, the adapter contract
  readers, the driver's stdin request and CCAMR ingestion.
- **The three replay schemes** forced onto identical terms, with both sides of
  every budget and byte-identical refusal (`dynamo.replay-crosscheck`).
- **Seeded randomized differential** testing over widths 9–63 and the 64-bit
  edges, with sanitizer runs and a mutation fuzzer
  (`dynamo.randomized-differential`, [23-randomized-testing.md](23-randomized-testing.md)).
  Its six findings — duplicate keys, lossy versions, NUL acceptance, `Parallel`
  same-value writes, `Freeze` of a void statement and width-0 division — are all
  fixed and now pinned as regression guards.
- **User-authored strict schedules through the public driver**
  (`dynamo execute --schedule`, `--replay`), with 60 refusal assertions and a
  fresh-process replay that labels each stage `re-derived` or `re-read`
  (`dynamo.strict-driver-cli`,
  [21-strict-project-schedules.md](21-strict-project-schedules.md)). O-7 is
  closed.
- **Versioned certificate bundles** with offline replay, invalidation and seven
  outcome classes (`dynamo.bundle-replay`, `dynamo.bundle-cli`, see
  [22-certificate-bundles.md](22-certificate-bundles.md)).

Still open after the round: adapter coverage for analysis/synthesis/lowering
stages in a strict schedule; replay fuzzing; native/object ingestion; and P2–P6.

## Corrective round (historical): demonstrated, documented, open

A corrective round hardened the canonical semantics and the verification gates
instead of adding features. It is additive except where an unsafe path now
fails closed. The normative semantics are
[17-bitvector-semantics.md](17-bitvector-semantics.md); the execution
obligations are [18-execution-contract.md](18-execution-contract.md). Full
evidence is in [FINAL_REPORT.md](FINAL_REPORT.md) §10 and per-facet status in
[IMPLEMENTATION_MATRIX.md](IMPLEMENTATION_MATRIX.md).

**Measured at revision `4928da1e`** (fresh `cmake` configure + build, then
`ctest`; commands and results in [Verified baseline](#verified-baseline-historical)):
**75 CTest targets, 75 pass, 0 fail**. `dynamo.bench-cli` validates the Mahak
profile without measuring, and only when
`moonstone/mahak/suites/dynamo-ir.json` is present. The separate opt-in
measurement is recorded in [20-benchmark-evidence.md](20-benchmark-evidence.md).

**DEMONSTRATED** (compiled test in this tree; counts recorded):

| Capability | Evidence (CTest target) |
| --- | --- |
| Parallel write capture (D-1): explicit `write_log`, conflict traps, pre-state preserved, nothing logged | `dynamo.agent.exec_contract_test` — `PASS=136`, 59 obligations (54 normative + 5 interpretation), `conform=59 known_defect=0`, 3 former waivers asserted conforming, 3 mutant evaluators rejected |
| `Freeze` cannot launder a trap or budget exhaustion | obligations `freeze.does-not-launder-trap`, `freeze.does-not-launder-div0`, `freeze.does-not-launder-budget`, `freeze.in-child-no-launder`; oracle probes `W03-D3a/D3b` now agree |
| `max_call_depth` bounds recursion, not AST depth | obligations `call.deep-nesting-not-recursion`, `call.recursion-bounded`, `call.recursion-within-depth`; oracle probes `W03-D1a/D2a` now agree |
| Legacy pipeline authorization fails closed (defect F-1) | `dynamo.agent.pipeline_authorization_test` refuses forged, self-hashed, unrelated and under-domained certificates; `integration_demo` asserts the refusal |
| SMT encoder matches docs/17 (comparison width, `sext`, saturating shifts, non-zero `Select`, division definedness) | `dynamo.agent.proof_backend_test` — `141/141` checks, 17 real z3 runs (16 `unsat`: 12 proved-validity + 4 conditional; 1 `sat` refutation control) |
| Certificates must replay; self-hash is metadata | `dynamo.agent.certificate_replay_test` — `63/63`; forged verdicts refused and unchecked wide rules return `Unknown` by default |
| Strict pipeline authorization | `dynamo.agent.strict_example_test` exercises term replay; `dynamo.agent.pipeline_authorization_test` also checks the exact bytes of restricted SysV AMD64 bodies and refuses unrelated stage outputs |
| Independent normative oracle (does not call `sem::eval`) | `dynamo.agent.oracle_crosscheck_test --strict` — 35,311 cases, 0 mismatches, 9/9 probes agree, 10 Z3 discharges + 1 `sat` control |
| Straight-line lifting and payload verification | `dynamo.agent.program_lifting_test` checks slot-stack to linear translation in one model; `dynamo.agent.payload_verification_test` checks the native affine subset |
| C embedding | `dynamo.embed` exercises the versioned static `ldynamo` ABI from a C consumer |
| Normative tables + independent reference | docs/17 §11–§14 + Appendix A; `dynamo.agent.semantic_vectors_test` — `PASS=99`, ~2.29 M `eval`-vs-`bitvec_ref` cross-checks |
| Canonical consolidation bridge (declarations, CCAMR projection, SSA, register/stack VM) | `dynamo.agent.bridge_test` — 119 checks; unbound/renamed/mistyped declarations rejected explicitly |
| Whole-program lowering Forge→Mirth→StackVM with executable evidence | `dynamo.agent.program_lowering_test` — 75 checks; 8/8 sampled inputs per hop; a corrupted `add→sub` is refuted by the sampler |
| One shared, effect-safe normalizer with explicit preconditions | `dynamo.agent.normalize_test` — 86 checks; `Add_32(x_8,0)` is `Zext` or declined, never narrowed; effectful subtrees are not reordered; an unsound mutant rule is rejected |
| Production facet execution over the real engines | `dynamo.agent.orchestration_test` — 65 checks; analysis facts, proof-gated rewrite, canonical proof, verified synthesis and IR-level lowering, with honest per-stage verdicts |
| Public driver end-to-end acceptance | `dynamo.execute-cli` — `dynamo execute` runs the Forge facet project through ingest/analyze/rewrite/prove/synthesize/lower; a missing project fails closed |
| Adversarial audit with a non-vacuity discipline | `dynamo.agent.adversarial_test` — 167 guards, 0 holes; 1600/1600 encoder-vs-evaluator definedness and 1457/1457 value agreement, z3-confirmed; certificate forgery and strict-pipeline refusals |

**DOCUMENTED only** (no executable evidence in this tree): general native lifting
and object decoding (see [16-binary-lifting-and-lowering-scope.md](16-binary-lifting-and-lowering-scope.md));
facet Lua files and data-plane contracts as declarative companions; Pebble trust
levels in [../interop/PEBBLE_BINDINGS.yaml](../interop/PEBBLE_BINDINGS.yaml);
the verified lowering's compositional/local (not whole-program SMT) proof
principle.

**OPEN** (known, not fixed here — not claimed as done):

1. **Term replay is bounded.** Certificate rule replay enumerates by default at
   most `max_assignments = 1 << 16` assignments (`ReplayOptions` in
   `certificate.hpp`) and refuses any metavariable of width ≥ 32 outright as
   `domain_too_large`. Strict *term* replay enumerates up to 20 total input bits
   (`kMaxDomainBits`, i.e. width × variables) with at most four variables
   (`kMaxDomainVars`), and covers wider same-width domains only through
   `modular-affine-v1` / `modular-polynomial-v1` coefficient comparison, whose
   own limits are degree 16, depth 128, 512 nonzero monomials and 65,536 shared
   work units. Wide rule use can require an explicitly trusted SMT checker,
   whose result is not machine-checked proof evidence.
2. **Strict CLI publication is now met for user-authored schedules.** `dynamo
   execute --schedule FILE` runs a `dynamo.pipeline-strict/v1` document and
   `dynamo execute --replay REPORT` re-derives its obligations in a fresh
   process; see [21-strict-project-schedules.md](21-strict-project-schedules.md)
   and O-7. The boundary that remains is adapter coverage: analysis, synthesis
   and lowering stages are refused with `unknown adapter`, and replay re-derives
   bit-vector equivalence rather than an SMT proof.
3. **Widths 9–63 are boundary-tested, not exhaustive**; widths 1–8 are
   exhaustive, 8/16/32/64 add fixed-seed sweeps.
4. **Bounded evidence is never a proof.** Sampled execution, the oracle corpus,
   the reference cross-checks and the z3 identities are evidence (or
   finite-identity proofs), not universal equivalence.

### Open register reconciled at this revision

Text only: **O-6, O-7 and O-10 remain open.** Their historical wording was
replaced because it no longer described the code; no status changed here.
Source of truth for each claim is named inline.

**O-6 (replay bounds) — text corrected.** The old text said strict pipelines
"cap at `kMaxDomainBits = 20` / `kMaxDomainVars = 4`" and that 64-bit rule
soundness is `machine_checked == false` or refused. The cap is true only of the
*enumerative* scheme:

- `a10::strict::Domain::well_formed` (`pipeline.hpp`) rejects `width == 0 ||
  width > 64` and more than `kMaxDomainVars = 4` variables, always.
- The exhaustive branch refuses when `width * variables > kMaxDomainBits = 20`,
  except for the single-variable canonical add-zero identity. Probes at
  4928da1e: 8 bits → `VERIFIED assignments=256`; 20 bits →
  `VERIFIED assignments=1048576`; 4 variables × 5 bits →
  `VERIFIED assignments=1048576`; 5 variables →
  `REJECTED ... domain may declare at most 4 variables`.
- Above 20 bits the certificate *generator* switches scheme
  (`StrictCertificate::to_json`): affine terms replay through
  `modular-affine-v1` (`x + 1 - 1 == x` at 21 and 64 bits →
  `VERIFIED ... equal modular affine coefficients`), non-affine polynomials
  through `modular-polynomial-v1` (`(x+1)*(x+1) == x*x + 2*x + 1` at 64 bits →
  `VERIFIED ... equal modular polynomial coefficients`; the `+2` variant →
  `REJECTED modular polynomial coefficients differ`). A term in neither fragment
  is refused (`REJECTED unsupported polynomial operation` at 24 bits). There is
  no 64-bit *exhaustive* replay.
- 64-bit certificate *rule* soundness is still `machine_checked == false` in
  `trusted-smt` mode, or `Unknown/domain_too_large` without an explicitly
  trusted solver — unchanged and correct.

**O-7 (strict pipeline format) — closed by the completion round.**
`examples/13-strict-pipeline/pipeline.json` line 2 is
`"protocol": "dynamo.pipeline-strict/v1"`, and
`examples/13-strict-pipeline/README.md` states that the document is read by
`host/tests/strict_example_test.cpp` through
`a10::strict::execute_strict_text`. So "no example ships a strict document" was
**false**. The other two example pipelines
(`examples/09-wave-dialect/contracts/pipeline.json`,
`examples/11-forge-facets/contracts/pipeline.json`) use the legacy
`dynamo.pipeline/v1`, and the legacy executor refuses proof-required stages by
design — that is unchanged and remains the correct behaviour for those files.

The gap recorded here earlier was real: at `4928da1e` `dynamo execute --strict`
*synthesized* a three-stage `project-replay` schedule for the project's final
term pairs and never parsed a document a user wrote. The completion round closed
it: `dynamo execute --schedule FILE` parses a user-authored
`dynamo.pipeline-strict/v1` document (`examples/14-strict-schedule`), validates
its graph before execution, and `dynamo execute --replay REPORT` re-derives the
obligation in a fresh process. See
[21-strict-project-schedules.md](21-strict-project-schedules.md).

**O-10 (Mahak profile in a sparse checkout) — mechanism recorded precisely.**
The needed file is `moonstone/mahak/suites/dynamo-ir.json`, plus the example
projects its `fixtures[].path` entries point back into
(`../../../cornerstone/Dynamo/examples/...`); the suite is not self-contained.
`host/tests/bench_cli.py` locates it as
`Path(argv[1]).resolve().parents[3] / "moonstone/mahak/suites/dynamo-ir.json"`,
where `argv[1]` is the driver. CTest passes the symlink
`<build>/dynamo`, which resolves to `cornerstone/Dynamo/driver/dynamo`, so
`parents[3]` is the repository root; a *copy* of the driver in an unrelated
build directory would resolve to the wrong root. `check_handoff()` runs first
against a fake Mahak script and does not read the suite; `check_cases()` then
calls `json.loads(suite.read_text())`. When the file is absent that raises
`FileNotFoundError`, the process exits 1 and CTest records a **failure** — there
is no skip path. Reproduced in a scratch tree with the driver copied four levels
below its root: `FileNotFoundError: ... /moonstone/mahak/suites/dynamo-ir.json`,
`exit=1`.

## Canonical semantic model and facets (historical integration revision)

This revision adds a **second, additive path** on top of the driver described
above. It is exposed through the header-only C++ library, a standalone CTest
suite, and two additive driver verbs, `dynamo semantic <FILE.sem.json>` (W1) and
`dynamo execute [--strict] [PROJECT_DIR]`; the legacy driver verbs are
unchanged. The new engines **are compiled and executed in this checkout**: the
merged tree has 83 CTest targets, all
passing here, and the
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
  This holds for the shipped width-preserving rules and same-width fixtures;
  mixed-width replacements insert an explicit `Zext` or are declined.
- **Integration is complete and verified (post-merge, by A00).** The cross-engine
  `integration_demo.cpp` drives every facet over the `wave` dialect and proves
  the `wave -> threeaddr` lowering. The full `ctest` suite passes
  (**75 of 75 targets**). Earlier corrective-round evidence is in
  [FINAL_REPORT.md](FINAL_REPORT.md) §10. The verified-lowering
  claim is limited to width-preserving rules and the shipped same-width fixtures.

The pre-existing driver verbs (`init/check/build/facet/verify/doc/bench`) are
unchanged and two additive verbs were added: `semantic` (W1) and `execute`. The
full list `dynamo --help` prints at this revision is `init`, `check`, `semantic`,
`execute`, `build`, `doc`, `facet`, `verify`, `bench`; the completion table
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
| Project-defined SSA invariants | `verify --program ... --invariants ...` evaluates eight structural predicates from a schema-validated `dynamo.invariants.v1` contract. `--allow-lua-invariants` explicitly enables a bounded pure `return EXPR` subset parsed by CCAMR over immutable verified SSA views; full Lua is unsupported. Typed facet callbacks are a separate bounded API. Profile names map to the baseline SSA verifier or explicit contract labels. Unsupported source, errors and exhaustion are `unknown` and fail. | [Project invariants](12-project-invariants.md), [facet callbacks](24-facet-callbacks.md), `dynamo.invariants`, `dynamo.lua-invariants` |
| SSA translation validation | `verify --program ... --against ...` checks integer return-value equivalence on bounded acyclic CFGs, including branches and phis. | [Checking a rewrite candidate](08-ssa-programs.md#checking-a-rewrite-candidate), `dynamo.ssa-compare`, `dynamo.ssa-compare-cli` |
| Verified SSA rewrite | `verify --program ... --rewrite PASS[,PASS...]` applies the selected passes in order over the fixed integer SSA subset. For SMT-validated passes it verifies the final program and proves return-value equivalence with the source before emitting a changed candidate; per-pass change counts are reported. The exclusive loop rule is listed separately below. | [Generating a verified rewrite](08-ssa-programs.md#generating-a-verified-rewrite), `dynamo.ssa-rewrite`, `dynamo.ssa-compare-cli` |
| SMT-validated rewrite catalogue | `rooted-dce`, `const-fold` and `copy-prop`, plus `const-prop` for same-block constant operand substitution, `algebraic` for the specified typed modular identities, and `cse` for exact pure expressions within one block. The pipeline and report fields remain stable; final structural verification and a `proved` source comparison gate every changed candidate from these passes. Tests cover no-op and partial pipelines, types, dominance, block boundaries and final `unknown` proof rejection. | [Pass table](08-ssa-programs.md#generating-a-verified-rewrite), [combined fixture](../examples/02-graphical-ssa/contracts/ssa.catalogue.json), `dynamo.ssa-rewrite`, `dynamo.ssa-compare-cli` |
| Loop-aware SSA rewrite | Exclusive `loop-algebraic` replaces the specified identities in reachable cyclic blocks. Firestone SCCs select blocks; an independent structural checker requires identical CFG, phis, signature and instruction positions. Releases use `certified` and a `loop-algebraic.v1` certificate, with no SMT verdict. Nested, irreducible and nonterminating loops are supported within the SSA verifier's bounds; mixed pipelines and disconnected CFGs are refused. | [Structural rule and proof conditions](08-ssa-programs.md#a-checked-structural-rule-for-loops), [loop fixture](../examples/02-graphical-ssa/contracts/ssa.loop-algebraic.json), `dynamo.ssa-loop-rewrite`, `dynamo.ssa-compare-cli` |
| Concrete SSA evaluation | The C++ API evaluates verified integer SSA at one input. Loops are supported under an explicit step budget. | [Evaluating one input](08-ssa-programs.md#evaluating-one-input), `dynamo.ssa-evaluate` |
| Bounded binary lifting | `verify --register-program ... --lift` lifts supported decoded i64 register programs, including bounded terminating loops and private initialized cells, with live-register phis and multiple returns. Every emitted program passes SSA verification and a concrete VM/SSA return comparison at the empty input; this is not an SMT proof. Calls, trapping executions, nonreturning loops and inconsistent live register kinds are refused. | [Binary lifting](11-binary-lifting.md), `dynamo.register-vm-lift`, `dynamo.register-lift-cli` |
| Toy bytecode ingestion | `verify --register-bytecode` decodes canonical DRVM v1 bytes (at most 4096 records / 98,320 bytes), resolves explicit project semantic bindings and feeds the same checker and optional lifter. Malformed bytes and missing/ambiguous bindings fail. No object or native decoding is claimed. | [Wire format and limits](13-register-bytecode.md), `dynamo.register-bytecode`, `dynamo.register-bytecode-cli` |
| Toy stack bytecode ingestion | `verify --stack-bytecode` decodes canonical DSVM v1 bytes (at most 4096 records / 49,168 bytes) for the scalar and control opcodes, resolves explicit project semantic bindings and feeds the same stack checker. Malformed bytes, noncanonical fields and missing/ambiguous bindings fail. Cells, functions, lifting, objects and native instructions are outside this wire format. | [Wire format and limits](14-stack-bytecode.md), `dynamo.stack-bytecode`, `dynamo.stack-bytecode-cli` |
| Synthesis facet | Bounded enumeration and candidate equivalence checking on `headstone/SMTLIB2` | `host/src/adapters/synthesis.cpp`, `dynamo.synthesis` |
| Worked example | [01-linear-3ac](../examples/01-linear-3ac/README.md) uses all four adapters with separate contracts and generates documentation. The rewrite proof models add-zero; the synthesis request is independent. The CLI workflow is also exercised from outside the checkout. | `dynamo.e2e`, `dynamo.integration`, `dynamo.workflow-cli` |
| Mahak profile | `bench --plan` lists runnable cases; `bench` explicitly opts in to measurement. Both paths need a Mahak executable — `--plan` shells out to `mahak plan` and performs no measurement. The plan path is verified at this revision (`mahak validate` → ok; `dynamo bench --plan --mahak <mahak>` → four cases, exit 0, no measurement). The measuring path is recorded separately in [20-benchmark-evidence.md](20-benchmark-evidence.md) and was not re-run here. | [Benchmarking](07-benchmarking.md), `dynamo.bench-cli` |

## Prerequisites and what degrades without them

Every row was checked against the source, and the "observed" rows were also run
in this worktree on 2026-12-05. Nothing here is a suggestion: an absent row item
changes what a green suite means.

| Prerequisite | Needed for | How to detect its absence | What actually happens without it |
| --- | --- | --- | --- |
| CMake ≥ 3.20 | configure | `cmake --version`; `cmake_minimum_required(VERSION 3.20)` in `host/CMakeLists.txt` | configuration is rejected by CMake. Not exercised here (this host has 4.4.3). |
| pkg-config plus jsoncpp development files (1.9.8 here) | `ldynamo`, `dynamo-host`, `dynamo-validate`, and every target that links them | `pkg-config --modversion jsoncpp`; `pkg_check_modules(JsonCpp REQUIRED IMPORTED_TARGET jsoncpp)` | **observed**: configure exits 1 with `Package 'jsoncpp' not found`. No target can be built. |
| C11 and C++20 compiler | everything | `cc --version`, `c++ --version` | configure or build fails. |
| `headstone/CCAMR` and `blackstone` source trees | configure (`add_subdirectory`) and link | the sibling directories exist next to the checkout | **observed**: configure exits 1 with `add_subdirectory given source "../../../blackstone" which is not an existing directory`. |
| `wetstone`, `firestone`, `headstone/SMTLIB2/include`, `third_party/lua` | the include paths of `ldynamo` | the same directories exist | compilation of the adapters fails on a missing include. Source-inspected (`host/CMakeLists.txt` target include directories). |
| `yellowstone/qbfd` and `yellowstone/common` | ELF ingestion in the native backend | include both directories in a sparse checkout | the native backend and linked `ldynamo` consumers need the qBFD headers. The link-and-run test additionally needs a native Linux x86-64 GNU-compatible toolchain. |
| `third_party/valijson` | `dynamo-validate` | directory exists | the validator cannot compile, and manifest and contract validation cannot run. |
| Python 3.11+ for the driver | `dynamo check` (the `tomllib` import) | `python3 -c 'import tomllib'` | `dynamo check` reports `python3 tomllib is unavailable; cannot parse Dynamo.toml` and fails. Source-inspected; the other verbs do not import `tomllib`. |
| `dynamo-validate` executable | `dynamo check` manifest and contract validation | build the standalone host, or set `DYNAMO_CONTRACT_VALIDATOR` | manifest validation fails closed if the executable is unavailable; no Python `jsonschema` package is needed. |
| the built host tools next to the driver (`dynamo-host`, `dynamo-init`, `dynamo-semantic`, `dynamo-execute-project`) | the driver is a dispatcher: `build`/`doc`/`facet`/`verify` exec `dynamo-host`, `init` execs `dynamo-init`, and so on | run `dynamo <verb>` from a directory whose `dynamo` is the CMake symlink, or set `DYNAMO_HOST_BINARY` / `DYNAMO_SEMANTIC_BINARY` / `DYNAMO_EXECUTE_BINARY` | **observed**: running a *copy* of `driver/dynamo` from a scratch tree prints `dynamo build: error: host binary not found; build the standalone Dynamo host and run its dynamo entry point` and exits 1. |
| Python 3 at configure time | any `BUILD_TESTING=ON` configure | `find_package(Python3 REQUIRED COMPONENTS Interpreter)` | configure fails. Source-inspected. |
| `z3` (or `cvc5`) on `PATH` | real solver discharge in `dynamo.agent.proof_backend_test`, `dynamo.agent.certificate_replay_test`, `dynamo.agent.oracle_crosscheck_test` | `command -v z3` | **observed and uneven**: `proof_backend_test` **fails** (exit 1, `121/141`, `RESULT: FAIL (20 failing)`); `certificate_replay_test` still passes (`61/61`) and prints `SKIP: Z3 not found; wide solver integration checks`; `oracle_crosscheck_test` still passes and prints `[SKIPPED] neither z3 nor cvc5 is on PATH; no SMT obligation was discharged. This is NOT evidence of correctness.` with `smt problems: 0`. A green oracle or certificate target therefore does **not** imply a solver discharge when z3 is absent. |
| `moonstone/mahak/suites/dynamo-ir.json` (and the example projects it references) | `dynamo.bench-cli` | the file exists under the repository root that `bench_cli.py` derives from the driver path | **observed**: the test exits 1 with `FileNotFoundError`; CTest records a failure. There is no skip. See [O-10](#open-register-reconciled-at-this-revision). |
| a `mahak` executable | every `dynamo bench` invocation, **including `--plan`**: the driver shells out to `mahak plan` | `command -v mahak`, or pass `--mahak PATH` | `dynamo bench` (plan or measure) fails with `Mahak executable not found` and exit 2 — asserted by `dynamo.bench-cli`, which drives a fake Mahak script and asserts `returncode == 2` for a missing binary. `--plan` performs no measurement, but it still needs the binary. |

Benchmarking stays opt-in: no prerequisite row above causes a measurement to
run.

## Roadmap

| Phase | Deliverable | Evidence or remaining work |
| --- | --- | --- |
| 1 | Specification, glossary, facet catalogue, examples, Pebble bindings, Mahak profile | [Documentation map](README.md) |
| 2 | Project schema, `init`, `check`, contract validator | `dynamo check` is exercised on the example projects used by the CLI CTest targets (`dynamo.verify-cli`, `dynamo.workflow-cli`, `dynamo.ssa-cli`, `dynamo.vm-cli`, `dynamo.e2e`). The Phase 2 driver regression in `driver/tests/run.sh` is **not** registered with CTest; there is no single "conformance suite" target, and no claim is made about all 13 example directories. |
| 3 | CCAMR ingestion, descriptor dispatch, C11 emission | `dynamo.integration` builds a generated header and compiles a C11 consumer. |
| 4 | Four Pebble adapters | Each facet runs against a real Pebble, covered by `dynamo.e2e`. |
| 5 | Builders, verifiers, documentation and executed examples | Worked examples cover linear builders, typed SSA verification, an acyclic rewrite pipeline, certified `loop-algebraic`, structural invariants and bounded Lua predicates, VM execution with register and stack cells and internal calls, DRVM v1 and DSVM v1 byte ingestion and scalar lifting, and explicit SMT-LIB2 obligations. General native/object ingestion, broader loop transformations and arbitrary Lua callbacks remain open. |

## Open decisions

1. **TOML schema version.** **Resolved:** `dynamo.ir/v1`. The manifest keys in
   [Defining an IR](03-defining-an-ir.md) include the optional
   `[data_plane] homoiconic` path used by example 03.
2. **Facet ABI.** Dynamo reads returned tables statically and indexes
   descriptors by kind and name. A bounded typed callback ABI is available;
   arbitrary Lua and general backend callbacks remain outside that ABI. See
   [facet callbacks](24-facet-callbacks.md).
3. **Contract schema URIs.** Whether `$id` values are URNs, repository-relative
   paths or URLs, and where versioned schemas are stored.
4. **Normalised control-plane model.** The linear model preserves operation
   order and uses names as identifiers; it carries ordered operands and optional
   result types. The graphical model supports declaration inspection; richer
   graph semantics remain open. Stack, register VM and tree declarations are
   normalised. Executable tree semantics and custom control-plane models remain
   open.
5. **Driver CLI.** **Resolved:** the nine driver verbs are `init`, `check`,
   `semantic`, `execute`, `build`, `doc`, `facet`, `verify`, `bench`. This is the
   list `dynamo --help` prints (verified at this revision); `semantic` and
   `execute` were added additively after `dynamo.ir/v1` was pinned.
6. **Adapter trust levels.** What evidence upgrades an `external` adapter to
   `checked`, and who records it.
7. **Measurement integration.** Mahak records timings for the runnable cases
   (recorded for one case on 2026-12-03 in
   [20-benchmark-evidence.md](20-benchmark-evidence.md); not re-run at this
   revision). Driver-emitted workload metrics and cost-contract versioning
   remain open.

Resolve decisions here and update the affected examples, bindings and documents
in the same change.
