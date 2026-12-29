# Finite model checking and property-directed reachability

Public C++17 headers: `ModelChecking.hpp`, `CTLReplay.hpp`.
Namespace: `henpeck::algorithms::model_checking`.

This layer reuses the original Henpeck `logics::Kripke` total, finite
transition-system representation. State identifiers are contiguous
`size_t` indices, transitions can be nondeterministic, the initial set is
nonempty, labels are exact sets. Partial transition relations are rejected
rather than silently adding deadlock self-loops.

## IC3/PDR

`pdr(graph, safe, limits)` is a finite **explicit-state** property-directed
reachability implementation; it is not BFS renamed. Frame zero is exactly
Init, following frames overapproximate reachable safe states. The algorithm:

1. Checks depth-zero and depth-one violations.
2. Finds an unsafe successor of the current frontier frame.
3. Recursively blocks the responsible state with predecessor queries in
   lower frames; hitting Init returns the actual initial-to-bad path.
4. Generalizes a state cube by greedily dropping state-index bits when
   it excludes Init and no transition from the preceding frame enters it.
   This stronger form of relative induction is sound, though potentially
   weaker than a SAT solver's inductiveness generalization.
5. Applies the cube's blocking clause across all preceding noninitial frames,
   extends the frontier, and pushes clauses when relative-induction tests
   succeed. Equal adjacent frames produce an inductive invariant.

Queries enumerate explicit predecessor edges, not abstract SAT formulas.
A counterexample path is reconstructed during obligation unwinding; no
substitution of an unrelated BFS witness. Statistics expose frame count,
predecessor requests, proof obligations, generalization, and clause pushing.

```cpp
using namespace henpeck::algorithms::model_checking;
Kripke graph{{{0}, {2}, {2}}, {0}, {}};
States safe{0,1};
auto r = pdr(graph, safe);
auto verdict = check(graph, safe, r.evidence);
```

The independent `check` function validates initial inclusion,
transition closure, and property inclusion for invariant evidence, or
every transition and the endpoints of counterexample evidence. It does
not trust search frames or counters. Checked finite evidence is not
itself a native HOL theorem. `prove_invariant(graph,safe,evidence)`
reconstructs the exact three existing Henpeck HOL bitvector-state
obligations and uses Firestone kernel replay to obtain certificates.
Its proof search may exhaust resources even when direct finite evidence
has already been checked.

## CTL evidence

`certify_ctl(graph, formula, limits)` produces postorder CTL truth-set
rows with all least/greatest Kleene fixpoint derivations. The supported
operators are exactly the existing Henpeck `CTL` constructors (including
strong EU/AU). `check_ctl` validates every row using supplied graph,
labels, formula and exact fixpoint steps starting from top/bottom.
This intentionally rejects arbitrary self-consistent endpoints: e.g.,
a smaller fixed point is not sufficient evidence for EG. The producer
also invokes the replay checker before returning a Checked status.

## Bounds

Finite explicit states only, binary cubes over valid identifiers, not
symbolic unbounded-state SAT-based PDR, liveness-to-safety reduction,
fairness, or SMT-based arithmetic PDR. All graph scans, frame storage,
cube counts, trace depth, CTL proof cells and iteration effort are bounded
by Firestone limits; ResourceLimit/Unknown never assert safety. No trusted
Firestone rules changed.

Tests: `g++ -std=c++17 -Wall -Wextra -Wpedantic -Werror -I../../firestone Algorithms/ModelChecking/test.cpp -o /tmp/model-pdr-test`
from the Henpeck directory. Includes independent reachability differential
testing of 300 seeded nondeterministic systems, CTL comparisons, corrupted
traces, forged invariants, invalid graphs, resource exhaustion, concrete
cube generalization/propagation, and HOL certificate replay.
