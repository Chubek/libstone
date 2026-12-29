# Higher-order Miller pattern unification

`#include <Algorithms/PatternUnification/PatternUnification.hpp>`.
Namespace: `Henpeck::algorithms::pattern`.

This extends Firestone's existing transactional structural metavariable
unifier with a typed lambda-pattern solver. It operates on actual LibProof
terms, using capture-safe de Bruijn operations and the same theory signature.
Only caller-designated metavariables are flexible. All others are rigid.

- `unify(theory,metavariables,equations,limits)`: solve a finite list
  of typed equations. Returns a substitution for the original
  metavariables with residual fresh parameters, or a distinguishable
  rigid clash, occurs/scope clash, outside-pattern rejection, invalid
  input or resource-limit status. No arbitrary higher-order guesses.
- `replay(theory,metavariables,equations,solution,limits)`: independently
  checks allowed free names, explicit fresh parameters, types,
  idempotence/cycles and reconstructs every equation after substitution.
  Performs Firestone beta/delta reduction then a separate type-directed
  eta-long canonicalization. A solution is not a theorem.
- `unify_into(theory,Metavariables&,equations,limits)`: resolves existing
  bindings, reserves all old names, then transactionally commits the
  checked result including residual metavariable declarations. An
  unresolved residual parameter remains a hole; old finalize continues
  to reject unsolved metavariables.
- `equivalent(theory,a,b,budget)`: beta/delta/eta equation replay for
  well-scoped simply typed terms.

The solver opens binders with globally fresh rigid variables, decomposes
rigid heads and same-operator terms, expands functional equations
extensionally, abstracts flex-rigid solutions over the exact argument
list, and performs flex-flex projections onto the common arguments
(or equal-position arguments of the same head). A flex-rigid dependency
on an unavailable bound variable is pruned from the dependent flexible
head using a new projection parameter; unavailable rigid dependencies
and occurs cycles fail. Composition resolves older substitutions as
new variables are bound. The complete result is independently replayed
rather than trusting a successful search flag.

The supported fragment is simply typed, beta-normalizable patterns
where each metavariable spine consists solely of distinct in-scope
bound variables, including functional bound arguments (in eta-short or
explicitly eta-expanded form) and eta-short partial application. Quantifier binders are rigid syntactic operators;
unification does not reason modulo associativity, logical equivalence
or arbitrary theorems. Existing acyclic theory definitions are unfolded.
No arbitrary higher-order unification, dependent-type metavariables,
nonpattern imitation, unresolved elaborator-local identities, or
unification modulo arbitrary equations is claimed. Outputs may contain
residual fresh parameters; the implementation checks unifier validity
but does not certify most-general status. Search and replay are bounded.

Example:
```cpp
using namespace Henpeck::algorithms::pattern;
auto s=p::Type::natural();
auto fn=p::Type::arrow(s,s);
auto m=p::Term::free("M",fn), x=p::Term::free("x",s);
p::Theory theory;
p::Budget b;
auto lhs=p::lambda(x,p::apply(m,x),b);
auto rhs=p::lambda(x,x,b);
auto result=unify(theory,{m},{{lhs,rhs}});
if(result.solution && replay(theory,{m},{{lhs,rhs}},*result.solution)){
    auto value=result.solution->bindings.at(m); // lambda x. x
}
```

## Test

```sh
c++ -std=c++17 -Wall -Wextra -Wpedantic -Werror -I firestone \
  cornerstone/Henpeck/Algorithms/PatternUnification/test.cpp -o /tmp/pattern
/tmp/pattern
```
