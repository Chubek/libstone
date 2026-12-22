# Reading and source references

Design sources (consult official references before freezing actual calculus or proof formats):
- Isabelle overview: https://isabelle.in.tum.de/overview.html
- Isabelle documentation, especially Implementation Manual (logic/theorem kernel) and Isar Reference: https://isabelle.in.tum.de/documentation.html
- Rocq core language and kernel: https://rocq-prover.org/doc/v8.17/refman/language/core/index.html
- SMT-LIB language standard: https://smt-lib.org/language.shtml
- Alethe proof format: https://verit.gitlabpages.uliege.be/alethe/
- LFSC: https://github.com/cvc5/LFSC
- LRAT proof checking: https://arxiv.org/abs/1612.02353
- Libstone repository: https://github.com/Chubek/libstone

Libstone evidence examined in the preceding design conversation:
- firestone/libtype/SystemF.hpp (System F types, named substitution, alpha-equivalence)
- firestone/libsynth/ProofExtraction.hpp (caller-controlled derivation replay)
- wetstone/verification/ProofObligation.hpp (solver check of negated conclusion)
- novostone/PCC/README.md and SMTProof.hpp (scoped i32 semantic proof obligations)
- headstone/SMTLIB2/README.md (restricted supported fragments and limits)
- root, cornerstone, firestone, novostone, wetstone and headstone directory listings.

Links and paths are reference anchors, not a claim that the workbook was built against a pinned revision. Before implementation record a commit SHA and inspect signatures, conformance, license and build constraints. All examples in this workbook are original design sketches except the independently executable miniature and test code. No upstream implementation code is bundled.
