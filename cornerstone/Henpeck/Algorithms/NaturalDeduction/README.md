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

See `test.cpp` for adversarial inference, malformed claims, eigenvariable
escape, axiom-policy, deterministic replay and resource-limit tests.
