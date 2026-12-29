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
   extends the frontier, and propagates clauses when relative-induction tests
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

The independent `check(graph, safe, evidence, limits)` replays either
`Init ⊆ I`, `post(I) ⊆ I`, and `I ⊆ Safe` for a submitted invariant `I`,
or a concrete path that starts in `Init`, follows a graph edge at each step,
and ends outside `Safe`. The three invariant conditions imply safety by
induction on path length. Any valid path with an unsafe endpoint is a
counterexample. Replay does not depend on search frames or statistics.

`prove_invariant(graph, safe, evidence, limits)` replays the finite evidence
and encodes the same invariant in the three existing Classical HOL
bitvector-state judgments. It tries bounded kernel finite reflection for
each judgment, with existing bit-blast/RUP generation and kernel replay as
a fallback. Encoding, reflection, generation, and kernel replay draw from
the same metered step budget. Each finite-reflection attempt gets half the
remaining steps so it can leave room for the fallback. The bridge may return
`ResourceLimit` even when direct finite evidence replays successfully. Use
`logics::check_safety` to reconstruct the judgments and independently replay
the returned certificates against the caller's graph and safe set. The
judgments establish the enumerated safety obligations, not a CTL embedding.

## CTL evidence

`certify_ctl(graph, formula, limits)` produces postorder CTL truth-set
rows with all least/greatest Kleene fixpoint derivations. The supported
operators are exactly the existing Henpeck `CTL` constructors. `check_ctl`
replays the truth sets against the supplied graph, labels, and formula.
Its `Checked` means the computed sets are correct. To check a property at the
model's initial states, use `check_ctl_initial`: it replays the same rows,
then returns `Checked` if every initial state satisfies the formula or
`Counterexample` with the least failing initial state. That state is a
witness to property failure; the result does not contain a path or lasso.

```cpp
auto formula = CTL::unary(CTL::Kind::AG, CTL::truth());
auto evidence = certify_ctl(graph, formula);
auto result = check_ctl_initial(graph, formula, evidence);
```

Rows are ordered left-to-right in formula postorder. Atoms use their exact
graph label sets; `true` is the state universe `S`; Boolean operators are
complement in `S`, intersection, and union. `EX` uses `PreE(X)`, the states
with some successor in `X`; `AX` uses `PreA(X)`, the states with all successors
in `X`. For the table, `Pre` is `PreE` or `PreA` according to the operator's
first letter, and `A` and `B` are the operand sets.

| Operator | Step `F(X)` | Extremum / first set |
|---|---|---|
| `EF`, `AF` | `A ∪ Pre(X)` | Least / `∅` |
| `EG`, `AG` | `A ∩ Pre(X)` | Greatest / `S` |
| `EU`, `AU` (strong until) | `B ∪ (A ∩ Pre(X))` | Least / `∅` |

Every step is monotone on the finite powerset of `S`. Starting at the
indicated bound gives at most `|S|` strict changes before stabilization.
By monotonicity every iterate stays below any fixed point for the least
case, or above any fixed point for the greatest case. Checking every
transition and the final equality therefore identifies the required
extremum, even when other fixed points exist. Structural induction over
formula postorder then gives the full truth set of the root. The producer
also checks the rows before returning them.

Finite evidence is an in-memory C++ value with no serialized theorem
status or wire format. Row and path checks are deterministic for the
supplied inputs. A receipt can replay on a different model only insofar as
it still proves the obligations there; e.g., changing the initial set
doesn't affect CTL truth sets, but can change the initial-state verdict.
For finite replay the trusted code is these replay rules, the existing
`Kripke` representation and validator, and the C++ runtime. The HOL
certificate claim additionally depends on the state/edge encoding and
Firestone's existing Classical HOL kernel, including its reflection
rules. Search statistics and proof-generation heuristics play no role in
replay.

## Bounds

The supported model is explicitly enumerated and total, with all paths
interpreted without fairness assumptions. Symbolic unbounded-state PDR,
arithmetic PDR, and infinite-state CTL translation are unsupported.
`steps` meters graph scans and replay effort; PDR search and replay share
this limit, as do CTL generation and replay. `check_ctl_initial` charges its
initial-state scan to the replay budget. `depth` bounds PDR frame/obligation
depth and CTL formula nesting. `nodes` caps graph states and separately caps
PDR reverse-edge entries, frame storage, clauses and trace length. CTL
accounts one cell per row and stored fixpoint iterate, plus one per state
identifier in those sets, against `nodes`. These are logical limits for
in-memory inputs; `bytes` is not a total C++ heap cap. Errors and limits
carry no definitive verdict.

| Feature | Status |
|---|---|
| Explicit-state PDR with replayed invariants and concrete paths | IMPLEMENTED |
| CTL truth-set and initial-state replay | IMPLEMENTED |
| Finite HOL safety certificate generation and replay | IMPLEMENTED |
| Portable finite evidence and finite CTL-to-HOL circuit translation | IMPLEMENTED |
| Generalized Büchi state-justice fair CTL and portable evidence | IMPLEMENTED |
| Mechanized meta-theorem of translation soundness | NOT IMPLEMENTED |

Reproduce the local tests from the repository root:

```sh
build=$(mktemp -d /tmp/opencode/henpeck-modelchecking.XXXXXX)
cmake -S cornerstone/Henpeck -B "$build" -DCMAKE_BUILD_TYPE=Debug
cmake --build "$build" --target hp_algorithm_modelchecking hp_test_solvers --parallel 2
ctest --test-dir "$build" --output-on-failure -V -R '^henpeck\.(algorithm\.modelchecking|solvers)$'
```

GCC 16.2.1 passed both suites (1,281 model-checking assertions and 749 solver
assertions). Coverage includes 300 seeded nondeterministic graphs compared
against worklist reachability and the existing CTL evaluator, corrupted
and stale evidence, strong until over a branching cycle, exhausted limits,
and finite/bit-blast HOL certificate replay. These tests are regression
coverage, not a mechanized proof of the implementation.

## Portable finite evidence and HOL circuit semantics

`TemporalWire.hpp` implements canonical `HPCTL1;` and `HPSAFE1;` bundles.
The reader compares the complete model, formula (for CTL), initial states and
property before replaying evidence. A valid certificate for a different model
is not accepted as a certificate for this model. No status is trusted on load.

`CTLHOL.hpp` implements **all twelve finite CTL constructors** as a
topologically ordered Boolean circuit. Least and greatest fixed points unroll
exactly N times from bottom and top, respectively, on an N-state graph.
Each monotone iteration can add/remove at most N elements before stabilization.
The translator is independent of the satisfaction table evaluator. Its exact
HOL judgment has acyclic gate equations as explicit assumptions, and asserts
the entire computed root truth table. These equations uniquely determine all
gate variables; they are not axioms added to the theory. The bit-blasting CDCL
provider constructs an FSP1 certificate, and `check_ctl_hol` reconstructs the
judgment from the original graph/formula and independently checks the finite
rows and kernel proof. Use `check_ctl_initial` to distinguish a refuted initial
state from a property holding at all initial states.

This is a finite translation validated by executable replay, not a mechanized
meta-theorem proving C++ checker soundness, nor fair or infinite-state CTL.

## Generalized Büchi fairness

`FairCTL.hpp` implements finite CTL under a list of state justice sets.
A fair infinite path visits every justice set infinitely often. The producer
uses cyclic SCCs intersecting each justice set, plus reverse reachability.
The verifier independently recomputes fair global properties with nested
least/greatest fixpoints, and compares every formula row. All CTL operators
(including strong universal until via its correct fair-path dual) have a
defined meaning. Universal quantifiers range over fair paths, hence
vacuously hold when there is no fair continuation; existential quantifiers
fail there. An empty justice list recovers ordinary total-graph CTL.

`serialize_fair_ctl` / `deserialize_fair_ctl` use `HPFCTL1;`, binding
the exact graph, initial set, formula and justice sets to checked rows.
This is checked finite evidence, not an FSP1 theorem of general temporal
logic. Transition fairness, arbitrary fairness acceptance conditions, and
infinite-state reasoning are outside this finite profile.
