# 16. Declaration-level binary lifting and lowering — precise capability & trust scope

Owner: W3 (fix round, 2026-12-03). Run id `run-20261203-090625-1460716`.
This document states **precisely** what Dynamo's lowering/lifting/ingest facets
support and — more importantly — what they do **not** support, so that no
capability is over-claimed (instruction 54). It is additive documentation; it
changes no behaviour. All claims below are about the header-only C++ library in
`host/include/dynamo/lowering.hpp` (namespace `dynamo::sem::a09`) and
`host/include/dynamo/ccamr_profile.hpp` (namespace `dynamo::sem::a02`).

> **Terminology.** The word "lifting" is used for two DISTINCT things in this
> repository. `docs/11-binary-lifting.md` describes the CLI
> `dynamo verify --register-program --lift`, a **bounded DRVM register-bytecode
> → SSA-program** transformation over the toy register VM. This document is
> about the **A09 C++ cross-IR lowering/lifting verification** between already
> parsed `dynamo::sem::SemanticModel` declaration objects. They are unrelated
> features; neither is a native machine-code decoder.

## 1. What IS supported

Everything below operates on **declarations that are already in memory as
`dynamo::sem::SemanticModel` objects** (the frozen canonical model,
`host/include/dynamo/semantic.hpp`, protocol `dynamo.semantic-model/v1`). The
`.sem.json` files such as `examples/09-wave-dialect/dialect.sem.json` are parsed
by `SemanticModel::from_json`; no bytes are disassembled, no object is inspected.

### 1.1 Verified lowering (existing, unchanged)
`a09::verify_lowering(src, dst, contract, budget)` proves a semantic
correspondence between operations of two DISTINCT IR profiles (e.g. `wave` →
`threeaddr`, protocol `dynamo.lowering-contract/v1`) by **sound canonicalization
+ reflexivity of the canonical form** (a finite, documented set of
semantics-preserving local rewrites: `NegToSub`, `CommutativeSort` on a sound
allowlist). It is a compositional/local fast path (instruction 79) with
versioned, independently-checkable certificates (instruction 78).

### 1.2 Bidirectional (round-trip) lifting (NEW, `a09::lift`)
`a09::lift(src, dst, contract, budget)` verifies a **BIDIRECTIONAL**
correspondence: the lowering `src → dst` (via the unchanged `verify_lowering`)
AND the lifting `dst → src` (the reversed correspondence, verified by building
the reversed contract and reusing the **same** sound canonicalization/reflexivity
machinery). A 5-argument overload lets a caller supply an explicit lifting
contract. Verdict is proof-grade **only** when both directions discharge, every
retagged certificate (`lowering:` / `lifting:` subjects, recomputed evidence) is
independently checkable, and the round trip is symmetric. A broken or
one-directional mapping is **not** proof-grade.

### 1.3 Richer (memory/state/call) and multi-instruction correspondences (NEW, `a09::verify_lowering_ext`)
`a09::verify_lowering_ext(src, dst, contract, budget)` additionally accepts
correspondences whose `SemExpr` contain `Load`/`Store`/`StateRead`/`StateWrite`/
`Call` nodes, and `sequence` correspondences where a source op maps to a `Seq`
of target operations. Richer pairs are **decomposed into LOCAL obligations**
(instruction 79) — effect compatibility (declared `EffectSet` + rigid-node
footprint), definedness (definedness signature), observable-state equivalence
(step-wise reflexivity of canonical forms) — each producing its **own** versioned,
independently-checkable `Certificate` (`kind="lowering_ext"`, re-derivable via
`a09::recheck_ext_certificate`). Pure pairs keep the single-certificate
reflexivity path, so the standard `wave → threeaddr` contract still proves.

Soundness contract for 1.1–1.3:
- **Reflexivity of the canonical form is the ONLY equivalence establisher.**
  `canonicalize` fires only pure rewrites; memory/state/call/`Seq`/`Parallel`/
  `Trap`/`Undef`/`Poison`/`Freeze` nodes stay rigid with their pure operands
  canonicalized. Identical canonical forms have identical value AND identical
  observable effects, so reflexivity is sound even for effectful expressions.
- Effect compatibility and definedness are **conservative exact-match gates**;
  they never by themselves establish equivalence.
- **Any obligation not discharged locally yields `Verdict::Unknown` / `ok=false`,
  never proof-grade.** Missing ops, unknown correspondence tags, mismatched
  effects, differing canonical forms, or failing step alignment all fail closed.
- Bounded concrete evaluation (`detail::bounded_crosscheck`) is recorded in
  `detail` as a **cross-check only — "NOT THE PROOF"**. We do **not** claim
  universal equivalence from differential/bounded execution (instruction 76).
- Verdicts are the strongly-typed `dynamo::sem::Verdict`; `Certified`/`Proved`
  only from a discharged sound obligation; `Unknown`/timeout/malformed/tampered
  certificate/unsupported are never proof-grade.

### 1.4 Immutable canonical declaration ingest (NEW, `a02::ingest_semantic_model`)
`a02::ingest_semantic_model(sem_json, budget)` provides an **alternative
immutable input** to A02's fixed CCAMR S-expression projection: it accepts the
canonical public `dynamo.semantic-model/v1` declaration form (the `.sem.json`
files) directly. It parses via `SemanticModel::from_json`, validates structurally
via `SemanticModel::validate()` (self-contained, no link/adapter dependency),
enforces the `Budget` (string-size + node-count ceilings; a tiny budget →
`BudgetExceeded`), returns `Malformed` on bad JSON / wrong protocol / bad
version, and treats unknown `representation` tags as **data** (allowed). It is
deterministic (identical `to_json()`/`canonical_hash()` on identical input).
Unknown memory/state/call ops are stored faithfully, not approximated.
**`ingest_semantic_model` executes NO callbacks.** The existing
`a02::eval_callback` pure-op capability whitelist (`capability_allowed`)
**continues to apply to any callback execution** — ingesting a declaration with
a `Load` does not make that `Load` executable through `eval_callback`.

### 1.5 Public API added by W3 (all additive, all `inline`, namespace as above)
| Function | Purpose |
| --- | --- |
| `a09::lift(src, dst, c, budget)` | Bidirectional round-trip (auto-derived inverse) |
| `a09::lift(src, dst, fwd, inv, budget)` | Bidirectional round-trip (explicit inverse) |
| `a09::verify_lowering_ext(...)` | Richer / sequence correspondences, compositional obligations |
| `a09::recheck_ext_certificate(c)` | Independent re-derivation of an ext certificate |
| `a09::LiftOutcome` | Result struct for `lift` |
| `a02::ingest_semantic_model(sem_json, budget)` | Canonical `.sem.json` declaration ingest |

The existing `a09::verify_lowering`, `a02::ingest`, `a02::eval_callback`, and
`a02::capability_allowed` are **unchanged in signature and behaviour**.

## 2. What is NOT supported / NOT claimed

### 2.1 NO native / binary decoding (instruction 54 — the core scope boundary)
**Dynamo does not decode native machine code, object files, executables, ELF,
COFF, Mach-O, WASM binaries, bytecode blobs, or any other byte stream into a
`SemanticModel`.** There is no disassembler, no instruction decoder, no object
reader, no symbol/relocation/DWARF parser, and no control-flow recovery from
bytes in this library. The only "decoding" performed is:

- `dynamo::sem::json::parse` of the JSON contracts / `.sem.json` declarations, and
- `dynamo::sem::sexp_to_expr` of the canonical `SemExpr` S-expressions already
  present **inside** an in-memory `SemanticModel`.

Any native/binary-to-`SemanticModel` ingestion is **explicitly OUT OF SCOPE**
and must not be attributed to A09/A02. The verification operates on two
**already-parsed** `SemanticModel` objects; it never lifts bytes.

### 2.2 Documented Pebble bindings ONLY — trust levels, no algorithm reimplemented
The following libstone Pebbles are **documented bindings** (trust levels from
`interop/PEBBLE_BINDINGS.yaml`, mirrored here for A12's registry). The A09/A02
path does not call these facilities or reimplement their algorithms
(FIX_BRIEF rule 5). For the separate native backend, see
[Linux x86-64 ELF lifting](11-binary-lifting.md#linux-x86-64-sysv-object-round-trip-c).

| Pebble | Facet / contract / trust | Documented capability (NOT provided by Dynamo) |
| --- | --- | --- |
| `cornerstone/Archon` | control_plane / `dynamo.isa.v1` / `checked` | ADL / ASIR / capability matrices; an ISA-level source that could produce a `SemanticModel` upstream. |
| `sandstone` | analysis / `dynamo.encoding.v1` / `checked` | SymAS/DSymspec/ArchML encodings, assemblers and **decoders** for instruction semantics. |
| `sandstone/objchain` | analysis / `dynamo.object.v1` / `checked` | ELF section, symbol, relocation and load-segment inspection for native lifting. |
| `limestone` | rewrite / `dynamo.mir.v1` / `checked` | Machine IR, binary translation, lowering infrastructure (Bin2Bin). |
| `flintstone` | control_plane / `dynamo.dialect.v1` / `verified` | precedent for parametric dialects & "verified lowering"; Dynamo implements its OWN sound canonicalization proof, not a binding. |
| `headstone/CCAMR` | control_plane / `dynamo.ast.v1` / `checked` | Lua → immutable S-expression AST (the fixed projection that `a02::ingest` consumes); Dynamo does NOT parse Lua. |

An `external` / opaque native hook can never make an A09 proof report
`proved`; A09's proof rests solely on its own sound canonicalization. This is
consistent with `interop/README.md` (no adapter is compiled/linked/executed by a
Dynamo driver in this revision).

### 2.3 Semantics out of scope
- **Unbounded loop iteration** and whole-program termination/equivalence are out
  of scope. `SemExpr` has no loop construct; `eval` is budgeted and bounded.
- **Trapping whole-program semantics** (exception propagation, precise traps,
  interrupts) are not modelled as a whole-program equivalence proof; traps are a
  definedness/effect concern handled conservatively at the local-obligation
  level only.
- **No whole-program unrestricted SMT expansion.** There is no embedded solver;
  proof is by sound canonicalization/reflexivity, not a satisfiability query over
  an entire program. (Solver-backed discharge, where present elsewhere, remains
  a documented adapter binding.)
- No recovery of high-level source structure, indirect control-flow targets, or
  original source types; no decompilation.
- `sequence` correspondences are verified by **structural step alignment** (equal
  step count + per-step reflexivity), not by synthesizing arbitrary fused-op
  decompositions; a source op that cannot be structurally aligned with the target
  step list is refused (`Unknown`), never approximated.

## 3. Truth conditions (summary)

- A result is **proof-grade** (`Certified`/`Proved`) only when every relevant
  obligation is discharged by a sound local check and backed by a versioned,
  independently-checkable certificate.
- `Unknown`, budget exhaustion, malformed input, tampered certificate, or
  unsupported semantics are **never** proof-grade.
- **Bounded / differential / concrete execution is evidence, never a universal
  proof.** No universal-equivalence claim is made from testing.
- All outputs are deterministic; modular arithmetic is preserved and UB-free.
- The work is **additive**: it preserves `dynamo.ir/v1`, the frozen
  `semantic.hpp`, and every existing public signature, driver verb and ctest.

## 4. Relationship to the rest of the repository

- `docs/11-binary-lifting.md` — the separate, bounded DRVM register-VM → SSA
  CLI lift (different feature; also not a native decoder).
- `contracts/A09-interface.md`, `contracts/A02-interface.md` — published
  per-module interface specs (read-only, owned by A09/A02).
- `contracts/W3-interface.md` — the additive API contract for this fix round.
- `docs/FINAL_REPORT.md` §7 — the honest limitations this work addresses
  (one-directional lowering / fixed A02 projection / native-decoding scope).

> This document is a capability and trust statement. The name, syntax, subsystem
> boundaries and APIs are proposed design decisions; the architecture excerpts
> elsewhere in the repository are illustrative, not complete ISA specifications.
