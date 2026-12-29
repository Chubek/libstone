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

Loops require explicit invariants in the existing command representation.
The executor generates the following proof obligations:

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
proves assertion safety and **partial correctness** for terminating
executions satisfying the precondition; it is not a termination proof.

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

No general loop invariant inference, termination proof, memory/alias
model, concurrency, path merging, or completeness guarantee. Resource
limits apply to term sizes, generated path/obligation storage, replay,
solver work and concrete execution/probes. Exhaustion and unresolved
obligations are explicit. No trusted Firestone inference rules changed.

Tests: `g++ -std=c++17 -Wall -Wextra -Wpedantic -Werror -I../../firestone Algorithms/SymbolicExecution/test.cpp -o /tmp/symbolic-execution-test`
from Henpeck root. Includes assignment, branching, loops, corrupted proof
records, wrong input domains, divergent partial-correctness behavior,
concrete unsafe witness replay, and differential comparison of 100 seeded
programs on all 2-bit/Boolean inputs against an independent scalar oracle.
