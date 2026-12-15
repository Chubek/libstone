# Dynamo — a multi-level, dynamic IR toolkit

Dynamo is a Cornerstone toolkit for defining intermediate representations and
running analyses, rewrites, proof obligations and synthesis searches over
supported subsets. Projects use CCAMR Lua declarations and data contracts;
canonical semantic models can also be supplied as JSON. Not every declaration
automatically gains executable semantics or a proof. Dynamo consumes other parts
of libstone rather than
to reimplement it: Firestone supplies IRs and rewriting engines, Wetstone and
Weighstone supply analyses, Novostone and SMTLIB2 supply proofs, and Mahak
supplies measurements.

> **Status:** the standalone driver supports `init`, `check`, `semantic`,
> `execute`, `build`, `doc`, `facet`, `verify`, and opt-in `bench` — the nine
> verbs `dynamo --help` prints (verified at revision `4928da1e`). `ldynamo`
> generates a C11 header with operation
> descriptors and structural operation and program builders for linear CCAMR
> profiles, and a Markdown reference for linear, graphical, tree, stack-VM and
> register-VM profiles. `verify` checks typed SSA, compares acyclic SSA
> programs, evaluates project-defined structural invariants from a validated
> contract (including an explicitly enabled bounded pure Lua expression subset),
> and runs a proved rewrite pipeline (`rooted-dce`, `const-fold`,
> `copy-prop`, `const-prop`, `algebraic`, `cse`) that releases a candidate only
> after structural verification and a return-value proof.
> `loop-algebraic` separately rewrites identities in cyclic blocks using a
> checked structural certificate (`certified`), without an SMT verdict.
> `branch-constants` checks constant invariants across joins and loop
> backedges and specializes branch conditions with a structural certificate.
> The verifier also discharges
> explicit SMT-LIB2 obligations, executes stack- and register-VM programs under
> a budget (including control flow, fixed initialized cells and internal calls
> in both VM kinds), and lifts acyclic scalar register programs to verified SSA.
> Bounded [DRVM v1](docs/13-register-bytecode.md) and
> [DSVM v1](docs/14-stack-bytecode.md) toy bytecode readers feed the scalar
> register and stack checkers; the former also feeds the lifter. C++ hosts can
> also evaluate the integer SSA subset. See
> [docs/STATUS.md](docs/STATUS.md) for supported scope, limitations and
> [its prerequisite table](docs/STATUS.md#prerequisites-and-what-degrades-without-them).

## The idea in one paragraph

Dynamo separates the **control plane** from the **data plane**. The control
plane is the IR: a linear three-address code, a tree dialect, a graphical SSA,
a stack VM, a register VM, or a custom profile defined in CCAMR Lua. The data
plane is a set of contracts — JSON, YAML, CSV, S-expression or SQLite documents
— that carry patterns, algorithms, sources of truth and synthesis requests.
Four **semantic facets** are profiled over every IR: **analysis**, **rewrite**,
**proof** and **synthesis**. A control plane without facets is a syntax; a
contract without a schema is a guess; Dynamo insists on both halves.

CCAMR is used because its AST can be serialised to S-expressions, JSON, YAML or
BSON, because `{!Name#target:(params)}` directives and global directives
survive that serialisation, and because `typing.NewTerm` carries semantic type
hints that are recorded without being judged. The serialised AST is the ground
zero from which Dynamo recovers the semantics of a facet.

## Canonical semantic model and facets (historical integration)

Alongside the driver described above, this revision adds a **canonical semantic
model** layer. The two layers are additive and the existing verbs are unchanged
([docs/STATUS.md](docs/STATUS.md)). The new facet engines are exposed through the
header-only C++ library, a standalone CTest suite, the `wave` example, and an
additive `dynamo semantic <FILE.sem.json>` driver verb that reaches the canonical
model (W1). They are **compiled and executed** in this checkout: at the
`b0f586630` completion-round merge the suite reports **83** CTest targets, all
passing (`ctest -N` → `Total Tests: 83`; `ctest` → `100% tests passed out of
83`, 75.83 s), up from the 75-target `4928da1e` baseline. The round added one
width rule across all four semantic backends, strict JSON ingestion, bounded
parsers, replay-scheme cross-checks, seeded randomized differentials,
user-authored strict schedules through the driver (`dynamo execute --schedule`,
`--replay`) and versioned certificate bundles. See
[docs/STATUS.md](docs/STATUS.md) §"Completion round 1" and the public `dynamo execute`
verb, which runs the Forge facet project end to end. See
[docs/FINAL_REPORT.md](docs/FINAL_REPORT.md) for the full evidence-backed
release report and §10 for the corrective round.

- `host/include/dynamo/semantic.hpp` is the frozen, authoritative,
  representation-independent `dynamo::sem::SemanticModel`
  (`dynamo.semantic-model/v1`, version 1.0.0). Every facet engine consumes it;
  there is no competing opcode catalogue.
- A new IR is a **public data declaration**, not a C++ change: `wave`
  (predicated dataflow) and `threeaddr` (linear) are declared in
  [examples/09-wave-dialect/](examples/09-wave-dialect/) with a typed lowering
  contract and pipeline. `Dynamo.toml` still pins `dynamo.ir/v1`.
- Eleven header-only C++20 facet engines (A01..A11) live in
  `host/include/dynamo/<mod>.hpp`, each in its own `dynamo::sem::aXX`
  namespace, with a standalone `host/tests/<mod>_test.cpp`. Verified lowering
  (`wave -> threeaddr`) is proof-grade via sound canonicalization with
  independently checkable, versioned certificates; bounded execution is
  evidence, never a universal proof.
- A12 registers these as standalone CTest targets through
  `host/cmake/dynamo_agents.cmake` (an explicit allowlist that avoids duplicate
  targets), records the Pebble/trust bindings in
  [interop/PEBBLE_BINDINGS.yaml](interop/PEBBLE_BINDINGS.yaml), mirrors decisions
  in [docs/DECISION_LOG.md](docs/DECISION_LOG.md) and tracks evidence-backed
  completeness in [docs/IMPLEMENTATION_MATRIX.md](docs/IMPLEMENTATION_MATRIX.md).

The full cross-engine `integration_demo.cpp` drives every facet over the `wave`
dialect and demonstrates the verified `wave -> threeaddr` lowering; it passes
40/40 checks. A second fix round (W1–W3) added the `dynamo semantic` verb, an
interchangeable proof solver hook with sound non-reflexive discharge,
verifier-gated synthesis, bidirectional lifting, canonical declaration ingest,
and a precise native-decoding scope doc; that round's tree passed 57/57.
A sizable multi-part worked project lives in
[examples/10-forge-ir](examples/10-forge-ir/README.md),
[11-forge-facets](examples/11-forge-facets/README.md) and
[12-forge-lowering](examples/12-forge-lowering/README.md) (a 34-operation IR,
full facet/pipeline contracts and a verified three-level lowering stack, all
driven by public declarations — see [examples/README.md](examples/README.md)).
`dynamo.ir/v1`, all
existing public header signatures and every driver verb are preserved (ADR-005).
Benchmarking remains opt-in ([Benchmarking](#benchmarking)).

## Corrective round: historical evidence and remaining limits

A corrective round (workers W01–W12, all merged) hardened the canonical
semantics and the verification gates instead of expanding the feature
catalogue. It is additive **except** where an unsafe path had to fail closed
(defects F-1 and the audit findings D1–D3, below). Full evidence in
[docs/FINAL_REPORT.md](docs/FINAL_REPORT.md) §10 and
[docs/19-corrective-round.md](docs/19-corrective-round.md); per-facet status
in [docs/IMPLEMENTATION_MATRIX.md](docs/IMPLEMENTATION_MATRIX.md); the normative
semantics are [docs/17-bitvector-semantics.md](docs/17-bitvector-semantics.md)
and the execution obligations are
[docs/18-execution-contract.md](docs/18-execution-contract.md).

The three labels below are used strictly throughout the release documents. A
compiled interface, a documented binding, a mock and bounded differential
execution are **not** proofs, and are never reported as one.

**DEMONSTRATED** — reproduced by a compiled test in this tree; command and
counts recorded.

- **Parallel write capture (defect D-1).** `Parallel` used to infer a child's
  writes from a state diff, so a child writing the value already held produced
  no diff and a conflicting sibling was mis-merged. `MachineState.write_log`
  now records every committed write; a conflict traps, preserves the pre-state
  and logs nothing. Evidence: `host/tests/exec_contract_test.cpp` —
  `PASS=136 FAIL=0`, **59 obligations** (54 normative, 5 interpretation)
  `conform=59 known_defect=0`, empty pinned-defect registry, the three former
  waivers asserted *conforming*, three mutant evaluators rejected.
- **`Freeze` no longer launders failure.** `Freeze` returned a defined `0`
  after a trap or budget exhaustion; docs/17 §7 says it converts *undefined*
  only. Evidence: obligations `freeze.does-not-launder-trap|div0|budget` and
  `freeze.in-child-no-launder`; the independent-oracle probes `W03-D3a/D3b` now
  **agree** with the canonical engine (they diverged before the fix).
- **Call recursion depth.** `max_call_depth` was compared against AST depth, so
  a deeply nested but non-recursive call became `undefined` and recursion was
  cut off roughly ten times too early. It is now checked against
  `MachineState.call_depth`. Evidence: `call.deep-nesting-not-recursion`,
  `call.recursion-bounded`, `call.recursion-within-depth`; oracle probes
  `W03-D1a/D2a` now agree; `countdown(100)` is still bounded in both engines.
- **Legacy pipeline authorization (defect F-1) now fails closed.**
  `a10::execute`/`certificate_ok` used to authorize a proof-required stage from
  `Artifact.verified == true`, an identifier-prefix match, or
  `Certificate::evidence` (a hash of the certificate's own fields). All three
  are producer self-reports. The legacy executor now refuses any stage that
  declares `requires=…` and directs callers to `a10::strict::execute_strict`.
  Evidence: `host/tests/pipeline_authorization_test.cpp` — `PASS=112 FAIL=0` at
  revision `4928da1e` (the corrective round's tree printed `PASS=67`); forged,
  self-hashed, unrelated and under-domained certificates are all refused, and
  `integration_demo` and the Forge test assert the refusal.
- **SMT encoding fidelity (5 defects).** Comparisons were encoded at the 1-bit
  result width (`eq_i32(2,4)` "proved" equal), `sext` was a width coercion,
  saturating shifts relied on the reader, `Select` required the condition to be
  exactly `1`, and division/remainder could only be rejected. Now: comparisons
  at the operand width with the predicate at the declared width, real
  `(_ sign_extend d)`, explicit `ite` shift saturation, non-zero `Select`
  conditions, and `bvudiv/bvurem/bvsdiv/bvsrem` with an explicit non-zero
  divisor **definedness condition**. Evidence: `host/tests/proof_backend_test.cpp`
  — `141/141` checks, **17 real z3 runs** (16 `unsat` discharges, of which 4 are
  conditional-validity; 1 `sat` refutation as a negative control) with
  `z3 5.0.0` on `PATH`.
- **Self-hash certificates are no longer proofs.** The frozen v1
  `Certificate` is metadata; the new `dynamo::sem::cert` v2 separates integrity,
  structure, provenance, declared verdict and **replay**, and only replay can
  return `Proved` (rewrite-chain re-application or a complete finite-domain
  enumeration). Evidence:
  `host/tests/certificate_replay_test.cpp` — `63/63` checks; a forged verdict,
  a recomputed-hash forgery, a certificate for another obligation, a tampered
  rule, an out-of-domain 64-bit use (`domain_too_large`) and the v1 self-hash
  document are all refused; 128 rule/width points are re-derived sound.
- **Fail-closed strict pipelines.** `dynamo.pipeline-strict/v1` +
  `dynamo.pipeline-replay/v1` refuse untyped dependencies, producer/consumer
  type disagreement, multi-producer ambiguity, self-issued certificates,
  stale provenance and unsupported wide terms. Each proof authorizes just
  the obligation’s named target. A separate
  native obligation checks the actual bytes of a restricted x86-64 subset;
  see the [strict pipeline example](examples/13-strict-pipeline/README.md).
- **Independent normative oracle.** `host/include/dynamo/oracle.hpp` re-derives
  docs/17 without calling `sem::eval`: **35,311 cross-check cases, 0
  mismatches**, all nine spec probes agree, and 10 finite identities are
  discharged by Z3. CTest runs the oracle in strict mode.
- **Normative tables and reference implementation.** docs/17 now carries
  exhaustive width-1..4 tables, 8/16/32/64 boundary tables, a mixed-width
  tie-break and an executable transcription; `semantic_vectors_test` reports
  `PASS=99 FAIL=0` (the original 56 vectors unchanged, plus ~2.29 M
  `eval`-vs-`bitvec_ref` cross-checks).
- **One shared normalizer (W07).** `normalize.hpp` replaces the four divergent
  private canonicalizers with per-rule preconditions and domains, refuses
  effectful/trapping/undefined subtrees, inserts an explicit `Zext` instead of
  narrowing, and charges a genuinely global synthesis budget. The former false
  `certified` for `Add_32(x_8,0) == x_8` is now `unknown`. Evidence:
  `normalize_test` (86 checks) plus the delegated engines' suites.
- **Production facet execution (W09).** `facet_executor.hpp` drives the real
  analysis/rewrite/proof/synthesis/lowering engines and the public
  `dynamo execute` verb runs the Forge project end to end with per-stage honest
  verdicts. Evidence: `orchestration_test` (65 checks) and `dynamo.execute-cli`.
- **Whole-program lowering (W10).** `program_lowering.hpp` transforms concrete
  Forge → Mirth → StackVM programs with structural obligations and bounded
  concrete correspondence evidence (8/8 inputs per hop, and a corrupted
  lowering is refuted). Evidence: `program_lowering_test` (75 checks).
- **Straight-line lifting and C embedding.** `program_lifting.hpp` lifts
  validated slot-stack programs to linear programs in the same model.
  The [C embedding ABI](docs/20-embedding-c-abi.md) exposes model construction,
  inspection and structural SSA verification through `ldynamo`.
- **Adversarial audit (W11).** `adversarial_test` holds 167 guards with an
  empty hole registry: SMT encoding vs evaluator (1600/1600 definedness,
  1457/1457 value agreement, z3-confirmed), 16 write-log conflict shapes,
  certificate forgery, and strict-pipeline refusals. Its three findings (D1
  witness-hash binding, D2 occurrence-width binding, D3 `freeze` of a void
  statement) were fixed and are now guarded.

The following bullets describe the corrective round; later additions are noted
inline. A historical absence is not necessarily a current limitation.

- **No general native lifting or object decoding.** A restricted register-VM to
  x86-64 ELF path was added later; see [binary lifting](docs/11-binary-lifting.md).
  Archon, Sandstone, Objchain, limestone and flintstone are documented Pebble
  bindings for this round
  ([docs/16-binary-lifting-and-lowering-scope.md](docs/16-binary-lifting-and-lowering-scope.md)).
  The DRVM v1 / DSVM v1 readers are toy wire formats, not native decoders.
- **Facet Lua files and data-plane contracts in the Forge examples are
  declarative companions.** Separately, explicitly declared typed callbacks
  support a bounded expression subset; see [facet callbacks](docs/24-facet-callbacks.md).
- **Pebble trust levels** are recorded in
  [interop/PEBBLE_BINDINGS.yaml](interop/PEBBLE_BINDINGS.yaml); only the
  adapters exercised by the tests are compiled integrations.
- **The verified lowering is compositional/local** (sound canonicalization +
  reflexivity + local effect/definedness obligations), not whole-program SMT.

**OPEN** — known, not fixed in this tree. None of these is claimed as done.

- **Replay domains are bounded.** Certificate rule soundness enumerates by
  default at most `max_assignments = 1 << 16` assignments and refuses a
  metavariable of width ≥ 32 as `domain_too_large`. Strict *term* replay
  enumerates at most 20 total input bits (`kMaxDomainBits`, i.e. width ×
  variables) with at most `kMaxDomainVars = 4` variables; wider same-width
  domains are covered only by `modular-affine-v1` /
  `modular-polynomial-v1` coefficient comparison, which refuses terms outside
  their fragment. There is no 64-bit exhaustive replay. For registered rules
  with pure-total substitutions, rewrite-chain replay can also re-derive a
  wide identity over fresh metavariables by checked modular coefficients.
  Rule uses beyond its fragment or budget return `Unknown` by default. Hosts may
  opt into trusted SMT results for unsupported fragments; those results are
  labeled `trusted-smt`, not independently checked certificates.
  Measured at `4928da1e`: 8-bit → 256 assignments, 20-bit → 1,048,576,
  5-variable domain → `domain may declare at most 4 variables`.
- **Strict lowering is limited to scalar applications.** The strict driver
  also supports analysis, rewriting, proof, and synthesis. General SSA,
  allocation, and native lowering still need their own strict-stage checkers.
- **No width-9..63 exhaustive coverage.** Widths 1–8 are exhaustive; 8/16/32/64
  have boundary sets plus fixed-seed sweeps; 9–63 are boundary-tested only.
- **Bounded evidence is not proof.** 8 sampled inputs per lowering hop, the
  35 311 oracle cases (35 254 in the corrective round), the ~2.29 M reference
  cross-checks and every z3 identity are evidence (or a finite-identity proof) —
  never universal equivalence.

## What is in this directory

| Path | Contents |
| --- | --- |
| `AGENTS.md` | Working contract, vocabulary, layout and validation gates for future agents (a local, untracked file; not part of the committed tree). |
| [docs/](docs/README.md) | Design, status, decision and completeness documents: architecture, facets, IR anatomy, contracts, interop, verification, benchmarking, status, decision log, implementation matrix, glossary. |
| [examples/](examples/README.md) | Worked IR projects, each with a `Dynamo.toml`, a C11 ABI header, CCAMR facet scripts, contracts and schemas. |
| [interop/](interop/README.md) | The Pebble binding registry and thin adapter sketches. |
| [bench/](bench/README.md) | How to reach the `dynamo` Mahak profile; benchmarking is opt-in. |
| [MANIFEST.yaml](../../MANIFEST.yaml) | Repository-wide, tag-based subsystem inventory. |

## A first look

The smallest example is [examples/01-linear-3ac/](examples/01-linear-3ac/): a
linear three-address IR with constant propagation, an add-zero rewrite,
proof and synthesis requests, schema-validated contracts and a C11 ABI declaration. Its
`README.md` says which parts are illustrative and which Pebbles it binds to.

```
examples/01-linear-3ac/
├── Dynamo.toml
├── threeaddr.h
├── facets/                 IR and facet declarations in CCAMR Lua
└── contracts/              data-plane documents and schemas
```

The planned workflow, described in [docs/03-defining-an-ir.md](docs/03-defining-an-ir.md),
is: initialise `Dynamo.toml`, declare the C11 ABI, choose the IR kind, write the
facet profiles, write and validate the contracts, bind the Pebbles, document the
example.

## Relations to other Pebbles

[interop/PEBBLE_BINDINGS.yaml](interop/PEBBLE_BINDINGS.yaml) is the
machine-readable registry. In prose:

- **Control plane**: `headstone/CCAMR`, `firestone`, `flintstone`,
  `cornerstone/Archon`.
- **Analysis facet**: `wetstone`, `weighstone`, `novostone/Datalog` + `CCDB`,
  `limestone/tunah`.
- **Rewrite facet**: `blackstone`, `firestone/librewrite` + `libeqsat`,
  `novostone/QueryBasedIR`, `limestone/metacode`.
- **Proof facet**: `headstone/SMTLIB2`, `novostone/PCC`,
  `wetstone/verification`, `third_party/satie`.
- **Synthesis facet**: `headstone/SMTLIB2`, `moonstone/supersonic`,
  `novostone/ActionSemantics`, `third_party/openaipp`.
- **Binary and object tooling**: `sandstone`, `sandstone/objchain`, `limestone/bin2bin`.
- **Binding and validation**: `tourchstone/xbind`, `third_party/valijson`,
  `third_party/S7`, `third_party/sfsexp`, `third_party/tomlc99`.
- **Measurement** (opt-in): `moonstone/mahak`, `moonstone/prolific`.

## Benchmarking

`moonstone/mahak/suites/dynamo-ir.json` is a Mahak suite profile for measuring
IR construction and facet execution. It is used **only when a user asks for
measurements**; nothing in Dynamo enables it by default. See
[docs/07-benchmarking.md](docs/07-benchmarking.md).

## Getting started

The host build uses Objchain on Linux for native ELF inspection and requires
the zlib and JsonCpp development files. From `cornerstone/Dynamo/`, configure
an out-of-tree build with tests and tools:

```sh
build_dir=/tmp/opencode/dynamo-build
cmake -S host -B "$build_dir" -DDYNAMO_BUILD_TESTS=ON -DDYNAMO_BUILD_TOOLS=ON
cmake --build "$build_dir" -j2
ctest --test-dir "$build_dir" --output-on-failure
"$build_dir/dynamo" --help
```

The build needs CMake 3.20+, C11 and C++20 compilers, pkg-config, JsonCpp
development files, and the repository dependencies listed in
[prerequisites](docs/STATUS.md#prerequisites-and-what-degrades-without-them).
Project checking also needs Python 3.11+ and the built Valijson-backed
`dynamo-validate` executable; some tests need a
solver and the native test can skip on unsupported platforms. Check test output
for skips; a passing test does not always mean a solver ran.

Try the linear example from the same directory:

```sh
"$build_dir/dynamo" check examples/01-linear-3ac
"$build_dir/dynamo" build --output-dir "$build_dir/generated" examples/01-linear-3ac
"$build_dir/dynamo" facet analysis examples/01-linear-3ac
"$build_dir/dynamo" doc --output-dir "$build_dir/generated" examples/01-linear-3ac
"$build_dir/dynamo" semantic examples/09-wave-dialect/dialect.sem.json
```

`check` validates project files and contracts; `facet analysis` lists descriptors
unless invoked with execution options. Neither command proves a project correct.
For CLI options and an executed facet workflow see the
[driver README](driver/README.md); see [SSA programs](docs/08-ssa-programs.md)
and [strict schedules](docs/21-strict-project-schedules.md) for verification.

### Strict publication

Add `--strict` to `dynamo execute` to replay each final rewrite and
synthesis pair through a generated strict schedule before printing the report.
Lowering retains its existing local checks. The report includes certificates
under `strict_replay`. Pass a saved program certificate with
`--certificate FILE` to require its replay for a single rewrite program.
Above 20 input bits, replay compares coefficients modulo 2^width for
up to four same-width variables (1–64 bits). Literal-scaled sums use
`modular-affine-v1`. Products of expressions use `modular-polynomial-v1`,
which expands addition, subtraction and multiplication. Every subtree
must qualify, even when multiplied by zero.

Polynomial expansion allows degree 16, depth 128 and 512 nonzero monomials
per intermediate polynomial. Both sides share a budget of 65,536 node
visits and coefficient updates. Exceeding any limit refuses authorization.
Coefficient equality suffices for equivalence. Some equivalent bit-vector
functions have different coefficients and will be refused.
Legacy single-variable add-zero certificates remain replayable.

Use `dynamo execute --schedule FILE PROJECT` for a user-authored schedule and
`dynamo execute --replay REPORT` to verify its report in a separate process.
See the [strict schedule guide](docs/21-strict-project-schedules.md) for the
Wave, Forge, and example 13 commands and offline bundle replay.

Run `python3 host/tests/strict_native.py /path/to/dynamo-execute-project`
on Linux x86-64 with C and C++20 compilers to exercise a Forge-derived
dialect, C11 generation, certificate tampering and a two-term native emitter.
Timing includes the call and result check.

CCAMR annotations use identifier spelling, for example
`{!dynamo_ir#linear:(threeaddr)}`. Paths and descriptions in annotation
arguments use underscore-separated identifiers. Consult the project contracts
for literal paths.
