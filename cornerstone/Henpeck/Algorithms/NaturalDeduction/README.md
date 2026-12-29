# Natural deduction

`Arena` is a checked, compositional producer layered on Firestone LibProof's
existing natural-deduction kernel. It is not a second authority for HOL.

- Typed convenience operations for introduction/elimination of implications,
  conjunction, disjunction, negation, quantifiers, identity, equality
  substitution, definitions and policy-controlled axioms.
- Structural contexts are sets, as in LibProof (weakening/contraction allowed).
  Forall/exists eigenvariable conditions and exact assumptions are checked by
  the kernel, not by a name-based heuristic.
- Every local derivation must replay successfully before its ID is published.
  Failed derivations leave nodes and the checked-root index unchanged
  (consumed budget is not refunded).
- Import verifies an exact FSP1 certificate, including theory and requested
  judgment; export compacts the reachable DAG and replays again. IDs are local
  to the arena; they are not serialized theorem capabilities.
- Advanced rules can be supplied through `derive(node, exact_claim)`.
  The existing Firestone checker validates all rule shapes and premises.
- Aggregate replay work and nodes are bounded. The intentionally auditable
  incremental checker replays a sub-DAG at each addition; large proofs can
  be constructed directly with Firestone's batch interface and imported.
  No unchecked logical oracle, proof normalization by arbitrary rewriting,
  or change to the trusted kernel is introduced.

```cpp
#include "Algorithms/NaturalDeduction/NaturalDeduction.hpp"
using namespace henpeck::algorithms::natural_deduction;
fp::Theory theory;
Arena arena(theory);
auto p=fp::Term::free("p",fp::Type::boolean());
auto evidence=arena.certificate(arena.imp_intro(arena.assume(p),p));
auto theorem=fp::Kernel().check(theory,evidence);
```

## Reusing a lemma

`Arena::cut(proof, branch)` takes two checked IDs from the same arena. From
`Δ ⊢ A` and `Γ ⊢ C` with `A ∈ Γ`, it derives
`Δ ∪ (Γ \ {A}) ⊢ C`. An exact occurrence of `A` is required in the branch
context. If the lemma itself depends on `A`, that assumption remains.

The helper discharges `A` from the branch by implication introduction, then
applies that implication to the lemma. Both premises stay reachable in the
exported proof, so replay carries the axiom dependencies of both. If either
step fails, the arena keeps neither new node; spent steps are still charged.

| Feature | Status |
|---|---|
| Checked inference, FSP1 import/export and lemma reuse via `cut` | IMPLEMENTED |
| Mechanized soundness proof of this implementation | NOT IMPLEMENTED |

The trusted replay code is the existing Firestone LibProof kernel and its
typed terms, theory and proof rules. `cut` adds no FSP1 opcode: the artifact
keeps the existing version, theory identity and exact claim. Callers must
provide their admission policy to the checker on replay.

`test.cpp` covers malformed claims, eigenvariable escape, axiom policy,
deterministic replay, and rollback on resource exhaustion. See the [sequent
test commands](../Sequent/README.md#tests) to run both suites.
