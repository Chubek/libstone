# Focused sequent calculus

An explicit single-succedent sequent calculus with persistent set contexts:
initial sequents, truth/falsehood, equality conversion, left/right logical
rules, universal/existential introductions and eliminations, and a
policy-gated classical case split.

The search processes invertible rules before selecting noninvertible
choices. Witness candidates use typed subterms and supplied terms; in the
absence of a suitable term the search tries a small lawful default pool.
Active-sequent detection, existential-left expansion tracking, depth, node,
step, and witness budgets bound search. A failed search is Unknown or
ResourceLimit, never evidence of invalidity.

The public `Derivation` DAG labels every proof step with an exact sequent,
rule, principal formula, witness (if needed) and earlier premise IDs.
`replay` checks all edge/claim/side conditions and translates each left
rule to checked natural deduction, using the previous NaturalDeduction
patch. The independent LibProof kernel rechecks the FSP1 certificate. No
direct theorem constructor or oracle is involved.

```cpp
#include "Algorithms/Sequent/Sequent.hpp"
using namespace henpeck::algorithms::sequent;
fp::Theory theory(fp::Logic::IntuitionisticHOL);
auto P=fp::Term::free("P",fp::Type::boolean());
auto result=Search(theory).prove({{},fp::implies(P,P)});
auto admitted=fp::Kernel().check(theory,*result.certificate);
```

This is a bounded G-style LJ search with two scheduling phases, not a
complete first-order or higher-order prover, not a full multiple-succedent
LK/LJF implementation or a proof of focused completeness. With
`Options.classical=true`, classical HOL and explicit policy permission,
finite propositional splits may also use excluded middle. No classical
step is admitted in an IHOL theory or under a policy that disables it.

The `tactic` adapter targets existing LibProof/Henpeck tactic APIs.
