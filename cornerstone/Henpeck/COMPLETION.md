# Completion pass: implemented scope and remaining proof obligations

This pass audits the current sources and acceptance matrix after the second
Henpeck regiment. It finds no zero-length source files. The following
implementation gaps now have executable entry points and regression tests.

| Feature | Entry point | Regression |
|---|---|---|
| Finite CTL circuit translation to classical HOL | CTLHOL.hpp | henpeck.temporal_wire |
| Portable exact-model CTL/safety evidence | TemporalWire.hpp | henpeck.temporal_wire |
| Generalized Büchi finite fair CTL | FairCTL.hpp | henpeck.fair_ctl |
| Fair `EG` lasso witnesses with exact-context `HPFEG1` replay | FairCTL.hpp, TemporalWire.hpp | henpeck.fair_ctl, henpeck.temporal_wire |
| Single-function SyGuS, including nested and distinct call sites | Sygus.hpp, henpeck synth | henpeck.sygus, henpeck.synthesis_cli |
| Height-minimal and bounded/finite-grammar exhaustion evidence for productive start derivations | Exhaustive.hpp | henpeck.synthesis_exhaustive |
| Total correctness, nested-loop coverage, and loop-bound and lexicographic rank discovery | Termination.hpp | henpeck.termination |
| Named dependent case elaboration with signature-inferred binder shorthand | Frontend/Dependent.hpp | henpeck.dependent |
| Generic checked dependent normalization with interleaved applications and Sigma projections | Extraction/Normalize.hpp, henpeck normalize | henpeck.normal_form, henpeck.cli |
| ChickenML parametric/mutual datatypes, nominal identity and equality, recursive values and higher-order Basis | ChickenML/chickenml.py | henpeck.chickenml.sml |
| ChickenML tactic recipes, complete-proof fallback, paired goals, Unicode previews and Markdown reports | Stdlib/ChickenTactics.sml, Stdlib/ChickenPresentation.sml | henpeck.chickenml.replay, henpeck.chickenml.sml, henpeck.chicken_cli |
| Ordered local SHA-256 lock and checker-bound build snapshots | henpeck-tool lock/build | henpeck.tooling |
| Stdio LSP incremental UTF-16 edits, full replacements and versioned diagnostics | henpeck-tool lsp | henpeck.tooling |
| Signed Int affine order and equality certificates, axiom-free LIA/EUF exchange | Firestone Arithmetic/LinearSearch, DPLL(T) | henpeck.signed_arithmetic, henpeck.algorithm.smt |
| Multiple-succedent classical LK with focused scheduling and compound quantifier witnesses | ClassicalLK.hpp, lk tactic | henpeck.classical_lk, henpeck.algorithm_cli, henpeck.cli |
| Checked universal matrix CNF and closed target refutation from supported assumptions | Resolution.hpp | henpeck.clausification |

Each proof-bearing operation uses independently checked FSP1, FSD1 or FHI1
artifacts where appropriate; the separate finite evidence formats retain
their specific semantics. The signed integer extension strengthens the
existing checked linear rule, without new implicit axioms. Older checkers
will not understand newly supported linear claim shapes.

## Reproduce the release checks

From the repository root, with Python 3.10+, Perl, and Tree-sitter 0.25+
available (or `CHICKENML_SML_PARSER` set to a built Shiba30 parser):

```sh
cmake -S cornerstone/Henpeck -B build/henpeck-first -DCMAKE_BUILD_TYPE=Debug
cmake --build build/henpeck-first --parallel 3
ctest --test-dir build/henpeck-first --output-on-failure --parallel 3
cmake -S firestone/libproof -B build/libproof-first -DCMAKE_BUILD_TYPE=Debug
cmake --build build/libproof-first --parallel 2
ctest --test-dir build/libproof-first --output-on-failure --parallel 2
python3 -B -m unittest discover -s cornerstone/Henpeck/tests -p 'test_*.py'
```

The Linux GCC 16.2.1 Debug release check passed 49/49 Henpeck CTests,
13/13 standalone LibProof CTests, and 14/14 miniature tests. The LK and
clausification regressions also passed under AddressSanitizer and
UndefinedBehaviorSanitizer. An installed SDK consumer round-tripped a fair
`EG` lasso. The installed tooling built a locked IHOL project, and the
installed ChickenML standard library checked all four example theorems.
Proofs from both workflows replayed in the standalone `hencheck`.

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
- Full SyGuS (multiple synthesis functions, higher-order arguments,
  additional SMT-LIB theories and grammar forms), remote package resolution,
  semantic completion and full language tooling.

Unsupported cases are explicitly rejected or yield inconclusive results,
not represented as checked theorems. Regression success is not a formal
soundness proof of the implementation.
