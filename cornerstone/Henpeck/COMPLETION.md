# Completion pass: implemented scope and remaining proof obligations

This pass audits the current sources and acceptance matrix after the second
Henpeck regiment. It finds no zero-length source files. The following
implementation gaps now have executable entry points and regression tests.

| Feature | Entry point | Regression |
|---|---|---|
| Finite CTL circuit translation to classical HOL | CTLHOL.hpp | henpeck.temporal_wire |
| Portable exact-model CTL/safety evidence | TemporalWire.hpp | henpeck.temporal_wire |
| Generalized Büchi finite fair CTL | FairCTL.hpp | henpeck.fair_ctl |
| Single-function SyGuS standalone command profile | Sygus.hpp, henpeck synth | henpeck.sygus, henpeck.synthesis_cli |
| Height-minimal and bounded/finite-grammar exhaustion evidence | Exhaustive.hpp | henpeck.synthesis_exhaustive |
| Total correctness, nested-loop coverage and affine rank discovery | Termination.hpp | henpeck.termination |
| Named dependent case elaboration | Frontend/Dependent.hpp | henpeck.dependent |
| Generic checked dependent normalization and applications | Extraction/Normalize.hpp, henpeck normalize | henpeck.normal_form, henpeck.cli |
| ChickenML parametric/mutual datatypes, nominal identity and equality, recursive values and higher-order Basis | ChickenML/chickenml.py | henpeck.chickenml.sml |
| Ordered local SHA-256 lock and checker-bound build snapshots | henpeck-tool lock/build | henpeck.tooling |
| Stdio LSP full-sync/versioned UTF-16 diagnostics | henpeck-tool lsp | henpeck.tooling |
| Signed Int affine order and equality certificates, axiom-free LIA/EUF exchange | Firestone Arithmetic/LinearSearch, DPLL(T) | henpeck.signed_arithmetic, henpeck.algorithm.smt |
| Multiple-succedent classical LK with focused scheduling | ClassicalLK.hpp, lk tactic | henpeck.classical_lk, henpeck.algorithm_cli |
| Checked universal matrix CNF, closed target refutation | Resolution.hpp | henpeck.clausification |

Each proof-bearing operation uses independently checked FSP1, FSD1 or FHI1
artifacts where appropriate; the separate finite evidence formats retain
their specific semantics. The signed integer extension strengthens the
existing checked linear rule, without new implicit axioms. Older checkers
will not understand newly supported linear claim shapes.

## Boundaries still open

The implemented algorithms are bounded, executable profiles; this is not
a formally verified prover distribution or a claim that arbitrary inputs
are decidable. The following documented research or major expansion tasks
remain distinct from implementation stubs:

- Mechanized soundness/completeness meta-theorems of the C++ kernel,
  normalization, focused calculus, translation and verification algorithms.
- General positive inductive families beyond the FHI1 profile, unrestricted
  well-founded recursive-term admission with accessibility proofs, and
  full polarized LJF. General termination decision is impossible.
- Complete unrestricted quantified reasoning including Skolemization and
  ordered superposition; arbitrary SMT theories, complete unbounded
  Presburger/SMT combination and infinite-state model checking/PDR.
- Full Standard ML '97 modules/functors, references, exceptions, records,
  generalized type annotations, local generative types, overloading and
  full Basis. ChickenML remains a deliberately pure metaprogramming profile.
- Fully verified compiler and generated-parser/evaluator correspondence
  theorem for every DSLGen, CCLog or NeoTMG target; the existing artifact
  indexes correctly retain those open obligations.
- Full SyGuS (multiple synthesis functions, arbitrary function arguments,
  all SMT-LIB theories, nested templates), remote package resolution,
  incremental LSP edits, semantic completion and full language tooling.

Unsupported cases are explicitly rejected or yield inconclusive results,
not represented as checked theorems. Regression success is not a formal
soundness proof of the implementation.
