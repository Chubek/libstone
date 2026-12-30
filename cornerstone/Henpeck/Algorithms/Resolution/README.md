# Sorted first-order resolution and superposition

This layer generalizes Henpeck's existing ground first-order solver: variables
are unified instead of enumerating all ground terms. No new trusted Firestone
HOL rules are needed.

## Interfaces

`#include <Algorithms/Resolution/Resolution.hpp>`; all APIs live in
`Henpeck::algorithms::resolution`.

- `Literal`, `Clause`: typed Firestone terms; a clause is a finite
  disjunction of signed atoms, implicitly universally closed over **all**
  its free term variables. Empty is false. Atoms are fully applied named
  predicates or equality between object terms. Object sorts are named,
  Int, Nat and bitvector (nonfunction, non-Boolean); object terms are
  variables, numeric literals, constants, or fully applied named functions.
- `unify`: typed Robinson unification with occurs check and idempotent
  substitution composition; returns no substitution for a clash.
- `infer`: reconstruct a selected binary resolution, literal factoring,
  negative equality resolution, or positive-equality superposition
  inference. Two parents are always renamed apart, even on self-pairs.
  Superposition is unrestricted in orientation and literal choice, but
  rewrites only nonvariable object occurrences using a nonvariable side
  of the source equation. This is sound paramodulation-style superposition,
  not a claim of a complete ordered-superposition calculus.
- `saturate`: deterministic given-clause loop with alpha renaming, literal
  sorting, duplicate elimination and syntactic tautology deletion. A
  checked refutation is the only success state. A saturated or exhausted
  search is not a satisfying model; resource exhaustion is explicit.
- `replay`: independently reconstructs each inference from its parent
  indices, literal indices, direction and occurrence path, recomputes
  the unifier and result, checks scoped typed atoms, limits, and requires
  a designated empty clause. It never trusts a search-produced consequent.
  This certificate is for the explicit clause context provided by the caller.
- `hol_refutation`: lifts a checked clausal refutation to an actual
  Firestone proof. Uses exact universal closure, typed ForallElim/Intro,
  EqSubst/Sym/Refl and RUP proof nodes. Kernel replay checks the original
  canonical clause context. If proof reconstruction exceeds resources,
  returns no HOL certificate.
- `tactic()`: a Firestone tactic for leading-universal closed HOL
  assumptions with supported propositional matrices and closed quantifier-free
  goals; performs checked CNF conversion and refutation. Does not treat free terms in
  arbitrary HOL contexts as implicitly universally quantified.

Example:
```cpp
using namespace Henpeck::algorithms::resolution;
auto s = p::Type::named("Obj");
p::Theory theory = p::Theory{}.with_sort("Obj")
    .with_constant("P",p::Type::arrow(s,p::Type::boolean()))
    .with_constant("a",s);
auto pred=p::Term::constant("P",p::Type::arrow(s,p::Type::boolean()));
auto x=p::Term::free("x",s), a=p::Term::constant("a",s);
std::vector<Clause> clauses{
    {{true,p::apply(pred,x)}},
    {{false,p::apply(pred,a)}}
};
auto result=saturate(theory,clauses);
if(result.certificate){
    auto evidence=hol_refutation(theory,clauses,*result.certificate);
    // Admission still requires Kernel().check(theory,*evidence).
}
```

Limitations: no unrestricted clausification/Skolemization, existential
translation, Boolean-valued object arguments, higher-order terms,
ordered term selection, subsumption, equality factoring with positive
equalities, full background theories, or completeness guarantee on
satisfiable inputs. Clausal alpha renaming is deterministic for the
given variable ordering but not a canonical graph-isomorphism algorithm.
Search and independent checking are bounded by Firestone limits and local
clause/literal caps. Only checked HOL certificates authorize theorems.

## Test

```sh
c++ -std=c++17 -Wall -Wextra -Wpedantic -Werror -I firestone -I headstone/SMTLIB2/include \
  cornerstone/Henpeck/Algorithms/Resolution/test.cpp -o /tmp/resolution
/tmp/resolution
```

## Checked clausification and closed goals

The HOL tactic accepts a leading universal prefix followed by an arbitrary
supported propositional matrix, including conjunction, disjunction,
implication, negation, truth/falsehood and Boolean equality. CNF distribution,
literal sorting, tautology elimination and alpha renaming are bounded.
Every proposed canonical clause is derived from the exact source assumption
via typed universal elimination, checked RUP entailment and universal
introduction before it participates in superposition. The refutation is
then transported back to the original assumption context.

A closed quantifier-free target can also be proved by refuting its negation
and independently replaying double-negation elimination under classical
policy. If only some assumptions belong to the supported fragment, the
tactic may find a refutation using that subset and weaken it back to the
exact original context. Existential Skolemization is unsupported, and open
assumptions are never treated as universally quantified. General prenex
transformation and ordered superposition completeness remain separate
research/engineering obligations.
