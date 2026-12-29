# Structural and well-founded induction

The shared LibProof kernel already verifies the natural induction rule; the
Henpeck FHI1 dependent checker already admits direct strictly positive indexed
families and verifies constructor elimination. This package stratifies those
mechanisms into obligation planning, proof construction and independent
admission. It adds finite well-founded induction and symbolic rank evidence.
It neither adds an unchecked inference rule nor treats termination analysis as
the admission of a general recursive function.

## Public API

`#include <Algorithms/Induction/Induction.hpp>`,
`henpeck::algorithms::induction`.

- `natural_plan(theory, goal)` accepts a universally quantified Nat goal and
  constructs fresh, scoped base and quantified step judgments with its exact
  assumption context. `assemble_natural` requires both independently checked,
  exact branch certificates and returns the checked combined NatInduction
  proof. `natural(base_solver, step_solver)` is a Firestone tactic provider.
- `structural_plan(signature, motives)` elaborates each motive and derives every
  constructor method type: constructor fields, one induction hypothesis for
  each immediate recursive field, and a result specialized to the constructor
  and its indices. Supports the existing level-zero direct strictly positive
  mutually recursive, Nat-indexed FHI1 families.
- `structural(signature, family, motives, methods)` builds a reusable
  dependent eliminator function over indices and scrutinees, using the checked
  FHI1 recursor. Its result has the pinned expected family motive type and is
  independently replayable through the existing FHI1 serializer/checker.
  Wrong family, index arity, branch count, or method type is rejected.
- `MeasureTransition {guard,before,after}` describes one symbolic transition
  with Int measure tuples. `measure_goal` reconstructs the conjunction that all
  coordinates before and after the guarded transition are nonnegative, and
  that the tuple decreases lexicographically. `certify_measure(..., solver)`
  produces the proof and `verify_measure` reconstructs the exact judgment and
  checks its certificate. No external solver success Boolean is accepted.
  Nonnegative Int tuples with strict lexicographic descent form a
  well-founded order. Proofs cover only the declared transitions and their
  exact guards; an external program analysis must establish call coverage.
- `RankedRelation` explicitly names a finite carrier of natural state
  identities (vector indices), the complete predecessor relation, and one
  nonnegative rank per state. `well_founded_plan` validates every edge and
  derives the local induction obligation at each state under its predecessor
  properties. `well_founded` checks each proof, schedules by increasing rank,
  discharges predecessor hypotheses by implication introduction/elimination
  using earlier proofs, and produces a checked HOL conjunction of all
  state properties under exactly the original assumptions.
- `ranked_fold<Value>` evaluates an explicit finite ranked relation from
  smaller to larger rank. Each method receives only predecessor results;
  descending dependencies are checked before any callback. This is a
  computational scheduling utility; totality of arbitrary native callbacks
  and correctness of their returned values are outside its guarantees.

Example (HOL Nat induction):

```cpp
namespace p = Firestone::proof;
namespace a = henpeck::algorithms::induction;
p::Theory theory;
auto n=p::Term::free("n",p::Type::natural());
p::Budget b;
p::Judgment goal{{},p::abstract(p::Op::Forall,n,p::equal(n,n),b)};
auto cert=p::run_tactic(a::natural(),theory,goal);
if(!cert) throw p::Error("induction failed");
```

Symbolic ranks use mathematical Int, not unchecked machine overflow.
For a guarded decrement from n to n-1, the guard 1 <= n is sufficient:

```cpp
auto n=p::Term::free("n",p::Type::integer());
a::MeasureTransition edge{{p::binary(p::Op::Le,p::integer(1),n)},
    {n},{p::binary(p::Op::Sub,n,p::integer(1))}};
auto cert=a::certify_measure(theory,edge,henpeck::solvers::focused());
```

## Boundaries

The FHI1 checker supports closed, explicitly annotated motives in this
public planning API; nested or higher-order recursive fields, arbitrary
indexed expressions, universe-polymorphic families, coinduction and
impredicative elimination remain outside the admitted profile. The rank
checker is proof-based for symbolic nonnegativity/decrease, but does not
automatically find measures or prove that a call graph is complete. Finite
well-founded induction does not claim general infinite accessibility or
arbitrary well-founded recursion. As with all LibProof tactics, budget
exhaustion or a missing branch proof does not admit a theorem.

The regression suite exercises kernel Nat induction, fresh eigenvariables,
reversed/malformed branch rejection, actual mutual indexed dependent induction
and computation, FHI1 replay, lexicographic symbolic obligations, nondecreasing
or invalid graph edges, branch context mismatch, finite DAG descent and
overlapping properties/contexts.

```sh
c++ -std=c++17 -Wall -Wextra -Wpedantic -Werror -I firestone \
  cornerstone/Henpeck/Algorithms/Induction/test.cpp -o /tmp/hen-induction
/tmp/hen-induction
```
