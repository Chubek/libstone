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
`replay(theory, goal, derivation, policy, limits)` checks the exact root,
earlier premise IDs, rule payloads and side conditions, then translates
the derivation through `natural_deduction::Arena`. Every supplied witness must be
well typed and scoped in the theory, even if its instance is already a
hypothesis. Elaborator locals are rejected. The existing LibProof kernel
checks the generated FSP1 certificate under the caller's theory and
policy.

```cpp
#include "Algorithms/Sequent/Sequent.hpp"
using namespace henpeck::algorithms::sequent;
fp::Theory theory(fp::Logic::IntuitionisticHOL);
auto P=fp::Term::free("P",fp::Type::boolean());
auto result=Search(theory).prove({{},fp::implies(P,P)});
if(result.certificate){
    auto admitted=fp::Kernel().check(theory,*result.certificate);
}
```

## Explicit cut

For a hand-written derivation, a `Rule::Cut` node with principal `A`,
no witness, and conclusion `Γ ⊢ C` requires these two premises in order:

```text
Γ ⊢ A        Γ ∪ {A} ⊢ C
──────────────────────── Cut
          Γ ⊢ C
```

For example, prove `P → P` once and use it in both branches of a conjunction.
The first premise proves `P → P` in the empty context; the second proves
`(P → P) ∧ (P → P)` with `P → P` available by `Initial`. The cut removes
the extra hypothesis from the final judgment. Replay translates cut to
implication introduction and elimination, preserving both premise DAGs
and their policy checks. `Search::prove` does not guess cut formulas.
`Derivation` is an in-memory replay input; the exported replay artifact
is the existing deterministic FSP1 format. There is no separate sequent
serialization or CLI command for supplying cuts.

This is a bounded G-style LJ search with two scheduling phases, not a
complete first-order or higher-order prover, not a full multiple-succedent
LK/LJF implementation or a proof of focused completeness. With
`Options.classical=true`, classical HOL and explicit policy permission,
finite propositional splits may also use excluded middle. No classical
step is admitted in an IHOL theory or under a policy that disables it.

The `tactic` adapter targets existing LibProof/Henpeck tactic APIs.

| Feature | Status |
|---|---|
| Exact sequent replay, including explicit cut | IMPLEMENTED |
| Focused search with bounded witness enumeration | PARTIAL |
| Multiple-succedent LK derivations and focused search | IMPLEMENTED |
| Mechanized focused completeness and full polarized LJF | NOT IMPLEMENTED |

## Tests

```sh
build=$(mktemp -d /tmp/opencode/henpeck-proof-replay.XXXXXX)
cmake -S cornerstone/Henpeck -B "$build" -DCMAKE_BUILD_TYPE=Debug
cmake --build "$build" --target hp_algorithm_naturaldeduction hp_algorithm_sequent --parallel 2
ctest --test-dir "$build" -R '^henpeck\.algorithm\.(naturaldeduction|sequent)$' --output-on-failure
```

## Multiple-succedent classical LK

`ClassicalLK.hpp` implements a set-context LK derivation, with explicit
weakening and cut, both sides of and/or/implication/negation, truth and
falsehood, typed quantifier rules, fresh eigenvariables and definitional
equality on the right. Every node has its exact antecedent and succedent;
replay reconstructs all premises and rejects dead nodes, forward references,
wrong principal/witness payloads and leaking eigenvariables.

The compiler maps a sequent to a refutation under the negations of its
succedent, applies independently checked HOL quantifier rules, and uses
checked RUP bridges for propositional steps. The exported theorem concludes
the balanced disjunction of the exact succedent (false for an empty
succedent). Search eagerly decomposes invertible connectives before focusing
on witness instantiation, with persistent quantified principals and cycle
and resource limits. Witnesses may include compound terms already present
outside binders, such as `g(x)` in a goal `P(g(x))` with an assumption
`∀v. P(v)`. `Options::witnesses` can supply additional typed terms. If no
derivation is found and a witness or search-depth cap was reached, the
result is `ResourceLimit`. The `lk` source tactic uses a singleton succedent.

This provides executable classical LK with focused scheduling, not an
unbounded complete proof search or a mechanized focused-completeness
meta-theorem. IHOL remains on the existing constructive LJ path; classical
policy is mandatory for LK.
