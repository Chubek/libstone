# Structural and well-founded induction

The shared LibProof kernel already verifies the natural induction rule; the
Henpeck FHI1 dependent checker already admits strictly positive indexed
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
  each recursive positive leaf, and a result specialized to the constructor
  and its indices. Supports the existing level-zero strictly positive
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
   discharges each distinct predecessor hypothesis with an earlier proof, and
   produces a checked HOL conjunction of all state properties under exactly
   the original assumptions. `well_founded` throws `p::Error` for a mismatched
   branch or failed replay, preserving the kernel's diagnostic status for
   replay failures. Its step cap is shared by planning, branch checking, proof
   construction and final replay; branches use the remaining budget rather
   than equal slices.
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

## Finite ranked replay rule

For common assumptions `Γ`, let `P_i` be the motive instantiated at state
`i`. Branch `i` must prove exactly `Γ ∪ {P_j | j precedes i} ⊢ P_i`.
The planner checks `rank(j) < rank(i)` on every edge, so in ascending rank
order the proof of `Γ ⊢ P_j` is already available. If `P_j` is outside `Γ`,
replay applies `ImpIntro` to discharge it and immediately applies `ImpElim`
with that predecessor proof. This derived cut removes `P_j` without
reintroducing any other discharged hypotheses. If several predecessors have
the same property, a single cut suffices because contexts are sets.
Properties in `Γ` remain common assumptions. Each intermediate implication
has just one predecessor antecedent, so fan-in adds proof nodes rather than
forming a deeply nested implication.

The resulting `Γ ⊢ P_i` proofs are joined using `AndIntro` in state-index
order, recursively splitting the list at its midpoint. For an empty carrier,
the conclusion is `True`. These are ordinary natural-deduction inferences in
both HOL foundations, and the final exact judgment is replayed by LibProof.
This argument assumes the existing HOL checker and its foundation, and any
named axioms allowed by policy. The planner and composer are outside the
trusted admission path; FHI1 uses its separate checker.

For persistence, use `p::serialize(cert)` and
`p::check_serialized(theory, bytes, policy, limits)`. The existing versioned
`FSP1` certificate pins the exact judgment and theory identity. Replay
supplies the policy and recovers named axiom dependencies. The artifact proves
the conjunction, so a caller interested in the exact graph and branch
obligations must retain those inputs.

## Boundaries

The FHI1 checker supports closed, explicitly annotated motives in this
public planning API; arbitrary indexed expressions, universe-polymorphic
families, coinduction and
impredicative elimination remain outside the admitted profile. The rank
checker is proof-based for symbolic nonnegativity/decrease, but does not
automatically find measures or prove that a call graph is complete. Finite
well-founded HOL induction is separate from the accessibility-based source
recursor in `Inductives/WellFounded.hpp`. As with all LibProof tactics, budget
exhaustion or a missing branch proof does not admit a theorem.

| Feature | Status |
|---|---|
| Nat planning and exact kernel induction replay | IMPLEMENTED |
| Mutual indexed structural induction in the admitted FHI1 profile | IMPLEMENTED |
| Guarded lexicographic decrease evidence for declared transitions | IMPLEMENTED |
| Finite ranked induction and serialized HOL replay | IMPLEMENTED |
| Automatic loop rank discovery and exact loop coverage | IMPLEMENTED in SymbolicExecution/Termination.hpp |
| Accessibility-based source recursion over Nat-coded states | IMPLEMENTED in `Inductives/WellFounded.hpp` (explicit witnesses) |

The regression suite covers mutual indexed computation, lexicographic
decrease, malformed certificates and nondecreasing edges. The ranked replay
cases also exercise actual use of predecessor hypotheses, overlapping and
duplicate properties, a 48-predecessor state under a shallow term-depth cap,
an uneven branch workload, aggregate step exhaustion and exact theory and
axiom policy on serialized replay.

```sh
build_dir=$(mktemp -d /tmp/opencode/henpeck-induction.XXXXXX)
cmake -S cornerstone/Henpeck -B "$build_dir" -DCMAKE_BUILD_TYPE=Debug
cmake --build "$build_dir" --target hp_algorithm_induction --parallel 2
ctest --test-dir "$build_dir" -R '^henpeck\.algorithm\.induction$' --output-on-failure -V
```

Clean GCC 16.2.1 Debug build: `50 induction checks passed` in
`henpeck.algorithm.induction`. The related `henpeck.inductive` and
`henpeck.dependent` CTests passed in the same build.
