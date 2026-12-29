# Finite model checking and property-directed reachability

Public C++17 headers: `ModelChecking.hpp`, `CTLReplay.hpp`, `CTLHOL.hpp`,
`TemporalWire.hpp`, and `FairCTL.hpp`.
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

Direct replay of in-memory evidence checks the given inputs; for example,
changing the initial set doesn't affect CTL truth sets, but can change the
initial-state verdict. The wire forms below additionally bind the exact
inputs. Neither form carries serialized theorem status.
For finite replay the trusted code is these replay rules, the existing
`Kripke` representation and validator, and the C++ runtime. The HOL
certificate claim additionally depends on the state/edge encoding and
Firestone's existing Classical HOL kernel, including its reflection
rules. Search statistics and proof-generation heuristics play no role in
replay.

## Bounds

The supported model is explicitly enumerated and total. Ordinary CTL and
safety range over all paths; fair CTL uses the separate state-justice profile
below. Symbolic unbounded-state PDR, arithmetic PDR, and infinite-state CTL
translation are unsupported.
`steps` meters graph scans and replay effort; PDR search and replay share
this limit, as do CTL generation and replay. `check_ctl_initial` charges its
initial-state scan to the replay budget. `depth` bounds PDR frame/obligation
depth and CTL formula nesting. `nodes` caps graph states and separately caps
PDR reverse-edge entries, frame storage, clauses and trace length. CTL
accounts one cell per row and stored fixpoint iterate, plus one per state
identifier in those sets, against `nodes`. Fair CTL similarly counts its
rows and their members, and bounds the reverse-edge index and justice list
separately. Formula walks check `depth` on entry and use explicit traversal
stacks. Wire readers enforce the evidence cell limit before building each
set or table and check the raw byte limit before decoding. HOL circuit
generation caps gate count, predecessor fan-in, and the total size of
equation and conclusion keys. The `bytes` limit is not a total C++ heap cap.
Errors and limits carry no definitive verdict.

| Feature | Status |
|---|---|
| Explicit-state PDR with replayed invariants and concrete paths | IMPLEMENTED |
| CTL truth-set and initial-state replay | IMPLEMENTED |
| Finite HOL safety certificate generation and replay | IMPLEMENTED |
| Portable finite evidence and finite CTL-to-HOL circuit translation | IMPLEMENTED |
| Generalized Büchi state-justice fair CTL and portable evidence | IMPLEMENTED |
| Fair `EG` lasso generation, independent replay and exact-model wire format | IMPLEMENTED |
| Mechanized meta-theorem of translation soundness | NOT IMPLEMENTED |

Reproduce the local tests from the repository root:

```sh
build=$(mktemp -d /tmp/opencode/henpeck-modelchecking.XXXXXX)
cmake -S cornerstone/Henpeck -B "$build" -DCMAKE_BUILD_TYPE=Debug
cmake --build "$build" --target hp_algorithm_modelchecking hp_test_solvers hp_test_temporal_wire hp_test_fair_ctl --parallel 2
ctest --test-dir "$build" --output-on-failure -R '^henpeck\.(algorithm\.modelchecking|solvers|temporal_wire|fair_ctl)$'
```

GCC 16.2.1 passed all four suites. Coverage includes 300 seeded
nondeterministic graphs compared against worklist reachability and the
ordinary CTL evaluator, generalized Büchi witness checks on 120 seeded
models, a multi-justice loop that must repeat a hub, corrupted and stale
evidence, strong until over a branching cycle, exhausted limits, and
finite/bit-blast HOL certificate replay.

## Portable finite evidence and HOL circuit semantics

`TemporalWire.hpp` implements canonical `HPCTL1;` and `HPSAFE1;` bundles.
`serialize_ctl` / `deserialize_ctl` and `serialize_safety` /
`deserialize_safety` compare the complete model, initial states, and formula
or safety set before replay. The wire functions throw `fp::Error` on
malformed or over-budget data. Deserialization must be given the consumer's
original inputs.

`CTLHOL.hpp` implements **all twelve finite CTL constructors** as a
topologically ordered Boolean circuit. Least and greatest fixed points unroll
exactly N times from bottom and top, respectively, on an N-state graph.
Each monotone iteration can add/remove at most N elements before stabilization.
The translator computes sets independently of the satisfaction table
evaluator. Its exact HOL judgment has acyclic gate equations as explicit
assumptions, and asserts
the entire computed root truth table. These equations uniquely determine all
gate variables; they are not axioms added to the theory. The bit-blasting CDCL
provider constructs an FSP1 certificate. `prove_ctl_hol` meters finite replay,
circuit encoding, SAT search and kernel replay against one step budget and
reports `ResourceLimit` if search or replay is exhausted. For portable HOL
replay, encode the finite rows with `serialize_ctl` and the proof with
Firestone's `serialize`; decode both and use `check_ctl_hol` to reconstruct
the exact judgment from the original graph and formula and replay the proof.
Use `check_ctl_initial` to distinguish a failing initial state from a
property that holds at all initial states.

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

For a concrete positive `EG(guard)` witness at a chosen state:

```cpp
Kripke graph{{{1}, {2,3}, {1}, {1}}, {0}, {}};
Justice justice{{2}, {3}};
auto guard = CTL::truth();
auto result = witness_fair_eg(graph, justice, guard, 0);
if (result.lasso) {
    auto bytes = serialize_fair_eg_lasso(graph, justice, guard, 0, *result.lasso);
    auto lasso = deserialize_fair_eg_lasso(graph, justice, guard, 0, bytes);
    auto replay = check_fair_eg_lasso(graph, justice, guard, 0, lasso);
}
```

In the example, `[0,1,2,1,3,1]` has `loop_start = 1`: follow the prefix
to state 1, then repeat `1 → 2 → 1 → 3 → 1`. The path includes a closing
copy of its loop entry and at least one transition in the loop. A path
can repeat states before the closing edge. Replay independently evaluates
the guard with nested fixed points, checks every state and edge, and
requires every justice set to meet the loop. Repeating the loop then
gives an infinite path satisfying the guard and each justice condition.
The checker does not use SCC search or trust the provided loop boundary.

Conversely, states that recur infinitely often on a fair path lie in one
cyclic SCC of the guard-induced graph, and that SCC meets all justice sets.
The producer finds a reachable such component and connects all visits by
paths inside it. If it finds no witness, it independently tests the start
in the greatest fixed point over guard states: each retained state must
be able, after at least one step, to reach a retained member of each
justice set using guard states. At a fixed point those segments can be
concatenated to visit the sets in order forever. With no justice sets
the step only asks for a successor in the retained set. A negative result
is `Counterexample` with no lasso; a search or replay limit is
`ResourceLimit`. `nodes` caps stored path states including the closing
copy, and the constructed lasso need not be shortest.

This C++ API provides positive witnesses for fair `EG` only. Fair evidence
is separate from HOL. Transition fairness, arbitrary fairness acceptance
conditions, and infinite-state reasoning are outside this finite profile.

### Wire layouts

The versioned magics are followed by these fields in order:

| Magic | Fields after magic |
|---|---|
| `HPCTL1;` | field(graph, formula); row count; for each postorder row: satisfying set, iterate count, iterate sets |
| `HPSAFE1;` | field(graph); safe set; tag (`0` invariant, `1` unsafe path); invariant set; trace sequence |
| `HPFCTL1;` | field(graph, formula, justice); row count; postorder satisfying sets |
| `HPFEG1;` | field(graph, guard, justice); start state; loop start index; path sequence |

Integers are canonical unsigned decimal followed by `;`, or by `:` when
used as the byte length of a raw field. A set or sequence is a count
followed by its elements; state sets are strictly increasing. Graph data
is the state count, each successor sequence in state order, the initial
set, and the label count with name-field/state-set pairs in name order.
Exact identity preserves successor order and multiplicity. Formula data
is preorder: each node has its `CTL::Kind` integer and a name field (empty
for non-atoms); arity follows from the kind. Justice data is a count then
state sets in the caller's order. Readers reject trailing bytes and replay
against the complete identity; the safety tag selects the replay rule.
The finite trusted code includes model validation, formula semantics, and
the relevant row, wire and path replay; SCC witness search and CDCL search
do not establish a verdict by themselves.
