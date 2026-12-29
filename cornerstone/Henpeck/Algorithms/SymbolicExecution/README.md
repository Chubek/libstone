# Forward symbolic execution and backward weakest preconditions

Public C++17 header: `SymbolicExecution.hpp`.
Namespace: `henpeck::algorithms::symbolic_execution`.

The typed deterministic mathematical `logics::Command` language from
Henpeck Hoare is reused, augmented with an explicit declared variable set
and pre/postconditions (`Program`). Supported expression sorts: Bool,
exact Int, Nat, and fixed-width bitvectors, using the existing scalar
Firestone operators; no pointers, I/O, implicit overflow on mathematical
integers, external uninterpreted functions, quantifier-dependent runtime
expressions, exceptions, or C undefined behavior. Inputs must assign
exactly the declared typed variables. The verifier requires axiom-free
classical HOL. Names beginning with `$se.` are reserved.

## Symbolic execution

A `Path` carries a symbolic store mapping original variables to expressions
over input/fresh atoms, path condition, ordered structural program-point
trace, and a summary flag. Assignment performs simultaneous substitution
using the current store; branches retain both guard polarities. Assertions
emit safety obligations and only their successful continuations assume
the asserted expression. No unexplained path pruning is performed.

The existing command representation requires a Boolean invariant annotation
on each loop. In `Mode::Paths` the executor uses the annotation to generate
the following proof obligations:

* each reaching path establishes the invariant on entry;
* all and only transitively assigned variables are havocked to fresh,
  same-sort atoms at the loop head, while nonmodified variables and actual
  prior path constraints are retained;
* one arbitrary iteration from invariant + guard, with recursively generated
  body obligations, reestablishes the invariant on each normal body exit;
* the exit summary from invariant + negated guard continues the program,
  emitting the postcondition and later safety obligations.

The loop summary is an overapproximation, explicitly marked as such;
it is not claimed to be an actual execution or a concrete path witness.
The existing independent backward VC generator also supplies standard
invariant entry/preservation/exit and weakest-precondition obligations.

```cpp
using namespace henpeck::algorithms::symbolic_execution;
namespace f = Firestone::proof;
f::Theory theory;
auto x=f::Term::free("x",f::Type::bits(2));
auto nonzero=f::negate(f::equal(x,f::bits(0,2)));
Program p{{x}, f::Term::truth(true),
          Command::assign(x,f::bits(1,2)), nonzero};
auto generated=plan(theory,p);
auto report=verify(theory,p);
auto checked=check_report(theory,p,report);
```

`Mode::Paths` chooses the forward obligations; `Mode::WeakestPrecondition`
chooses the backward generator; `Mode::Both` (default) requires both.
The latter may be more conservative for unreachable annotated loops,
as backward obligations aren't path-specialized. `verify` uses an
extensible existing solver engine for goal-directed proof production.
`check_report` reconstructs the symbolic stores, path assumptions,
obligations and exact claims from the supplied program, and checks each
certificate independently using LibProof's kernel. A Checked report
in these three modes proves assertion safety and **partial correctness**:
every terminating execution satisfying the precondition meets the
postcondition. It does not show that the program terminates.

## Checked bounded loop expansion

`Mode::BoundedPaths` instead expands loops at their original program points.
The trailing `std::size_t unroll` argument to `plan`, `verify` and
`check_report` sets the maximum number of body executions **per loop
activation**. It defaults to zero and must be zero with the other modes.
Nested loops get a fresh count every time their enclosing body reaches
them. The invariant is validated as a program expression but contributes
no assumptions or obligations. There is no havoc or backward VC pass.

```cpp
auto guard = f::binary(f::Op::BvUlt, x, f::bits(3, 2));
auto increment = f::binary(f::Op::Add, x, f::bits(1, 2));
Program count{{x}, f::equal(x, f::bits(0, 2)),
              Command::loop(guard, f::Term::truth(true), Command::assign(x, increment)),
              f::equal(x, f::bits(3, 2))};
auto mode = Mode::BoundedPaths;
auto bounded = verify(theory, count, henpeck::solvers::Engine::standard(),
                      mode, {}, 10000, 3);
auto result = check_report(theory, count, bounded, mode, {}, 10000, 3);
```

For a path with condition `Γ` and store `σ`, a head below the limit
produces an exit with `Γ ∪ {¬g[σ]}` and executes the body under
`Γ ∪ {g[σ]}`. At the limit it emits a `LoopBound` obligation
`Γ ⊢ ¬g[σ]` **before** adding the negated guard to the exit condition.
This obligation excludes every reachable omitted iteration. Merely
reaching the limit in the generator is neither a failure witness nor
evidence that the loop stops.

The soundness argument is by structural induction on commands and by
induction on the number of expanded iterations. Under each path's
condition, evaluating its store in the input gives the concrete state
at that program point. Assignment preserves the relation by simultaneous
substitution; branches and loop guards partition the possible concrete
steps; each checked assertion permits continuation. Checked cutoff
obligations close the induction at the last head. For nested loops the
same argument applies to each body invocation. Since the language has
only finite sequences, total scalar expressions, and these bounded loops,
`Checked` in this mode establishes termination within the per-activation
bound, assertion safety and the postcondition for every legal input.
An insufficient bound can leave a safe program unproved. Concrete witness
replay can still report an actual failure beyond the expansion bound;
its independent limit is execution fuel.

## Evidence and trust

`Report` is an in-memory C++ record. For `Checked`, it contains the mode
and bound, the ordered exits and obligations, and one LibProof certificate
per obligation in the same order. Replay takes the caller's expected mode
and bound, reconstructs the plan, and compares all path and obligation
fields before replaying each exact judgment in the caller's theory with the
default policy and no additional declared axioms. The record's status
alone confers no authority. For `Counterexample`, the witness's input,
final state, outcome and event trace are the evidence; the generated plan
is diagnostic. This module has no report wire format or CLI command.
Individual HOL certificates use the existing Firestone kernel format and
theory identity; they do not carry the full program claim on their own.

The program-level trust base includes source validation, forward store
substitution and VC generation (or the Hoare VC generator for backward
mode), the classical HOL scalar semantics and the LibProof checker.
Concrete counterexamples depend on the independent command interpreter
and exact reflective scalar evaluator. Solver search and witness sampling
propose evidence. The semantic correspondence argument is not mechanized.

## Concrete witness replay

`execute(theory,program,input,limits,fuel)` runs the source program with
the exact scalar evaluator, independently from symbolic assignment,
loops and VC generation. Invariants are proof annotations, never dynamic
assumptions or executable failure checks. Outcomes distinguish precondition
failure, normal termination, assertion failure, bad postcondition, exhausted
fuel or invalid input. `check_witness` independently reproduces a claimed
unsafe run, including input, final state and program-point event trace.

After failed proof search, the verifier projects concrete solver models
back onto initial variables, then tries bounded small scalar valuations.
Only a validated concrete unsafe run receives Counterexample status.
Unreachable havoc assignments, invalid loop annotations, arithmetic/
solver limitations, and nontermination do not fabricate witnesses.
Testing all sampled inputs without a failure is never promoted to proof.

## Limits

No general loop invariant or ranking inference, memory/alias model,
concurrency, path merging, or completeness guarantee. Resource limits apply
to term sizes, generated path/obligation storage, replay, solver work and
concrete execution/probes. Planning, search, replay and probing use separate
budgets. The byte limit bounds counted evidence payload, not process memory.
Exhaustion and unresolved obligations are explicit.

| Feature | Status |
|---|---|
| Invariant-based forward paths and backward Hoare obligations | IMPLEMENTED |
| Checked bounded expansion and per-activation iteration bounds | IMPLEMENTED |
| Concrete unsafe execution replay | IMPLEMENTED |
| Checked total correctness with per-loop lexicographic ranks and rank discovery | IMPLEMENTED |
| Mechanized soundness meta-theorem or unrestricted termination decision | NOT IMPLEMENTED |

Focused build and test from the repository root (GCC 16.2.1, Debug: 1/1
CTest passed):

```sh
build=$(mktemp -d /tmp/opencode/henpeck-symbolic.XXXXXX)
cmake -S cornerstone/Henpeck -B "$build" -DCMAKE_BUILD_TYPE=Debug
cmake --build "$build" --target hp_algorithm_symbolicexecution hp_test_termination
ctest --test-dir "$build" --output-on-failure -R '^henpeck\.(algorithm\.symbolicexecution|termination)$'
```

Coverage includes nested expansion, zero and insufficient bounds, tampered
cutoff evidence, a foreign theory, invalid commands and inputs, resource
limits, unsafe witness replay, and a comparison of 100 seeded acyclic
programs on all 2-bit/Boolean inputs against an independent scalar oracle.

## Total correctness and automatic loop ranking

`Termination.hpp` adds `plan_total`, `verify_total`, `check_total` and
`discover_total`. A `Rankings` map assigns each syntactic loop's location
(the sequence of child indices from the root) a tuple of 1–16 Int expressions.
Missing and extraneous loop annotations fail.
For each symbolic loop entrance, the checker proves nonnegative coordinates
under the invariant and guard. Every possible completed iteration must
decrease the tuple strictly in lexicographic order. Nested loops are checked
independently before their summaries can justify an outer loop's termination.
All existing invariant, assertion and postcondition obligations must also
replay. At successive heads where the guard holds, the invariant and guard
establish that every rank coordinate is in the natural numbers. The decrease
checks order these tuples by the well-founded strict lexicographic order
for their fixed arity. An iteration that exits the loop needs no nonnegative
rank afterward. Induction on nested command structure justifies treating
each checked inner loop's summary as a terminating command.

Discovery first proposes distances between the integer operands of
comparisons in each loop's guard and invariant. For `while (n < 10) { n := n+1 }`
with invariant `n <= 10`, the first candidate is `10 - n`. The search also
tries signed variables, sums, differences and ordered lexicographic pairs.
`candidate_limit` caps the number of tuples tried per loop. Proof search
and each exact replay have bounded steps; replay shares a step budget
between planning and all kernel checks. A failed search is Unknown or
ResourceLimit, never evidence of divergence.

The final consumer `check_total(theory, program, rankings, certificates)`
regenerates every exact obligation and checks the corresponding FSP1
certificate in order. A successful `TotalReport` contains the ranking map
and those certificates. Replay requires the original program and ranks
separately from the certificates; there is no total-report wire format.
The program-level trust base is the same forward translation as for partial
correctness plus the ranking VC generation described here. Ranking discovery
and solvers propose evidence only. The semantic soundness meta-theorem for
the C++ implementation remains open.
