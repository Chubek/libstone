# Henpeck logical profiles

- **HOL / FOL / constructive reasoning** are provided by LibProof foundations,
  with proof-producing automation in `../Solvers`. FOL is a restricted term
  fragment, not an implicit conversion to another foundational calculus.
- **Intuitionistic multiplicative-additive linear logic** (`Linear.hpp`) has
  a separate version-tagged cut-free sequent checker and multiset context,
  including tensor, linear implication, multiplicative unit, additives with,
  plus, top and zero. Context splitting consumes each occurrence once; general
  weakening and contraction are not rules. `Search::prove` performs bounded
  partition/backward search and `Checker::replay` checks exact premise and
  conclusion contexts, backwards-only proof references and reachability.
  This is a separate checked proof artifact, not a HOL theorem, and does not
  support exponentials, polymorphism or unrestricted cut. Its small checker
  is implemented in C++, not itself mechanically verified.
- **Hoare verification** (`Hoare.hpp`) generates VCs using capture-avoiding
  mathematical assignment substitution, assertions, sequences, conditionals
  and user-supplied loop invariants. `verify_partial` returns each individual
  proof or unknown with the exact source obligation. This is a pure, classical
  state language; no C pointer/overflow/undefined-behavior or external I/O
  semantics is inferred. Loops establish partial correctness only, not
  termination; proofs are individual HOL judgments, not a new Hoare kernel
  inference or mechanically verified VC compiler.
- **Resource contracts** (`Resources.hpp`) generate explicit nonnegative
  integer availability/consumption/remainder obligations with exact balance
  and nonnegative half-open interval disjointness. No implicit ownership,
  heap allocation, physical memory semantics or separation-logic frame rule.
- **CTL** (`Temporal.hpp`) models finite explicit total Kripke graphs with
  labels, initial states and transitions. Least/greatest fixedpoints implement
  AX/EX, AF/EF, AG/EG, and strong AU/EU. It rejects dead ends (the caller may
  explicitly add a stutter step). `prove_safety` returns a concrete BFS path
  from an initial state to an unsafe state, or constructs three finite-state
  HOL obligations for initial inclusion, inductive transition closure and
  property inclusion. These obligations use explicit bitvector state indices
   and enumerated edges. `check_safety` replays the evidence against the
   consumer's graph and safe states.
  General CTL satisfaction itself is a bounded algorithm result, not a kernel
  theorem; only concrete AG safety has the explicit replayable encoding here.
  No LTL fairness, symbolic IC3/PDR, unbounded model, real-time clock-zone
  semantics or connection to an arbitrary program is inferred.

All models/checkers are opt-in and explicit. Never reinterpret one logic's
checked artifact as a theorem in another foundation without a checked bridge.

## Replaying a finite-state safety result

```cpp
#include "Logics/Temporal.hpp"

namespace hl = henpeck::logics;
hl::Kripke graph{{{1}, {1}}, {0}, {}};
hl::States safe{0, 1};
auto evidence = hl::prove_safety(graph, safe);
auto result = hl::check_safety(graph, safe, evidence);
// result.status == Firestone::proof::Status::Checked
```

In the `Checked` case, the verifier uses the reported `reachable` set as
an invariant candidate \(I\); replay need not establish that it is the
*least* invariant. For the caller's initial set \(Init\), transition relation
\(E\) and safe set \(Safe\), the three obligations, in order, are:

1. \(Init(s) \vdash I(s)\)
2. \(I(s), E(s,t) \vdash I(t)\)
3. \(I(s) \vdash Safe(s)\)

The width of the bitvector state indices is large enough to give each state
a distinct value. State-set and edge predicates are disjunctions of equality
tests on those values. Thus, for any concrete path from an initial state,
(1) gives the invariant at its first state and (2) preserves it at every
step. Then (3) gives safety at each position. The result is relative to the
supplied finite graph; the C++ encoding and path validator are part of the
trusted code, along with LibProof and its classical foundation. Proof search
and BFS are outside the replay trust base. This argument has not been
mechanized.

In the `Counterexample` case, replay requires a nonempty path whose first
state is initial, each adjacent pair is a graph edge, and last state is
unsafe. It does not attest to path minimality or to the reported reachable
set in this case. Malformed or mismatched evidence returns `Error`.
`ResourceLimit` indicates replay ran out of budget; the step budget is
shared across graph validation, encoding and the three kernel checks.

`SafetyResult` is a C++ SDK value; there is no standalone CTL artifact
format or CLI command. The three individual certificates use LibProof's
deterministic `FSP1` serialization, with the encoded proof version and exact
theory identity. `check_safety` uses empty classical HOL with no additional
axioms allowed. Supply the model and safe set separately, with the same
transition row order used when building the certificates. Labels are not
part of this safety claim because the safe set is supplied explicitly.

| Feature | Status |
|---|---|
| Finite explicit `AG` safety evidence replay and path checking | IMPLEMENTED |
| Finite CTL-to-HOL circuit translation and FSP1 replay | IMPLEMENTED (Algorithms/ModelChecking/CTLHOL.hpp) |
| Mechanized meta-theorem of translation soundness | NOT IMPLEMENTED |

Targeted test commands from the repo root:

```sh
cmake -S cornerstone/Henpeck -B /tmp/opencode/henpeck-worker6-ctl -DBUILD_TESTING=ON
cmake --build /tmp/opencode/henpeck-worker6-ctl --target hp_test_solvers hp_test_inductive -j2
ctest --test-dir /tmp/opencode/henpeck-worker6-ctl -R '^henpeck\.(solvers|inductive)$' -V
```

The test transcript reported 749 solver/logic checks and 148 inductive and
constructive checks passed.
