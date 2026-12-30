# Henpeck algorithm layer

This layer makes the 15 algorithm families individually testable and
embeddable. It refines rather than replaces the existing LibProof LCF
kernel, and preserves earlier Henpeck solver names and file formats.

| Family | Implementation | Evidence boundary |
|---|---|---|
| Natural deduction | [NaturalDeduction](NaturalDeduction/README.md) | Checked inference DAG and exact FSP1 |
| Sequent calculus / focusing | [Sequent](Sequent/README.md) | Explicit left/right-rule derivation translated to FSP1 |
| Resolution / superposition | [Resolution](Resolution/README.md) | Sorted clause proof replay and HOL reconstruction for supported closed clauses |
| Higher-order pattern unification | [PatternUnification](PatternUnification/README.md) | Typed scoped substitutions, checked conversion |
| Congruence closure | [Congruence](Congruence/README.md) | Incremental proof-producing equality closure |
| Rewriting / completion | [Rewriting](Rewriting/README.md) | Checked oriented rule instances and critical-pair proofs |
| E-graphs | [EGraph](EGraph/README.md) | E-class equality explanations and checked extraction |
| Structural / well-founded induction | [Induction](Induction/README.md) | Nat/FHI1 eliminators and checked ranking/predecessor obligations |
| CDCL / bit-blast | [CDCL](CDCL/README.md) | Conflict analysis, learned RUP clauses, exact bitvector replay |
| DPLL(T) SMT | [SMT](SMT/README.md) | Boolean abstraction, checked theory lemmas, FSP1 |
| Presburger | [Presburger](Presburger/README.md) | Cooper projection and separate evidence; HOL linear/divisibility |
| Gröbner | [Groebner](Groebner/README.md) | Rational polynomial standard representations and ideal membership |
| Model checking / IC3/PDR | [ModelChecking](ModelChecking/README.md) | Finite transition invariants and traces, CTL fixedpoints |
| Symbolic execution / WP | [SymbolicExecution](SymbolicExecution/README.md) | Paths, VCs, concrete traces, HOL proof replay |
| CEGIS / SyGuS-style synthesis | [Synthesis](Synthesis/README.md) | Typed grammar derivation, verified counterexamples and exact FSP1 |

All modules expose explicit limits. Unproved, unsupported, or exhausted
searches are not theorem handles. A failed exhaustive computation is
not automatically a mathematical refutation. Some structured results
(Cooper, Gröbner, CTL, PDR, typed substitution, synthesis grammar, etc.)
have their own domain-specific checkers; these cannot be cast to a
LibProof theorem. Proof-producing adapters target the exact original
judgment, assumptions, foundation and policy.

## Default solver and replay

The SAT-backed algorithms use Headstone SMTLIB2 in-process. Henpeck retains
its HOL-to-CNF encoding, bit-blaster, and DPLL(T) theory-lemma construction.
It checks returned assignments against the input clauses and independently
replays refutations as LibProof RUP or BitBlastRUP evidence. In DPLL(T), an
assignment to abstract theory atoms is not a counterexample; each blocking
lemma needs its own checked derivation before it can enter the final proof.

This backend covers the `cdcl`, `cdcl_bv`, and `dpllt` tactics, the Boolean
bridges used by classical LK and resolution, and the SAT and bit-blast
bridges used by finite temporal proof production. Explicit-state PDR and
CTL truth-set computation still use graph operations. The shared LibProof
`auto` tactic retains its own proof-search implementation. The backend adds
no proof rules, axioms, or artifact versions, and exhaustion cannot admit
a theorem.

## Use from Henpeck source

The CLI and C workspace host register these additional named tactics:
`sequent`, `sequent_classical`, `lk`, `resolution`, `congruence_closure`,
`rewrite`, `egraph`, `nat_induction`, `cdcl`, `cdcl_bv`, `dpllt`,
`presburger`, and the ordered bounded `algorithm_solve` portfolio.
They coexist with the original `auto`, `solve`, `smt`, etc.

```sh
build/henpeck/henpeck algorithms
build/henpeck/henpeck check cornerstone/Henpeck/Stdlib/Algorithms.hen
```

The catalog lists each family's C++ header, expected evidence and source
tactic names where applicable. Structured algorithms without a source tactic
are still listed with their C++ entry point.
If `algorithm_solve` runs out of budget without a proof or counterexample,
the tactic reports a resource limit.

`sequent_classical` and `lk` remain subject to classical foundation and
policy permission. `resolution` accepts its documented universally closed CNF
fragment. `dpllt` accepts the supported scalar theories; array
read/store reasoning uses the explicit typed signature option in the
C++ API. The structured algorithms require their own problem model
rather than a single HOL judgment.

## Public C++ SDK

```cpp
#include <Algorithms/Tactics.hpp>
#include <Frontend/Frontend.hpp>
henpeck::Session session;
henpeck::algorithms::register_tactics(session);
henpeck::Workspace workspace(std::move(session));
workspace.load("theory T:HOL { theorem id:forall p:Bool,p->p proof {sequent;} }");
```

Link the CMake target `Henpeck::algorithms` for the registry, which
automatically links `Henpeck::henpeck`. Header-only algorithms can be used
directly with the latter target. Include the individual header or
`Algorithms/Algorithms.hpp` for everything; `families()` supplies the
available family names, header paths, tactic names and evidence types.
Registration is transactional, rejecting duplicate names.

## Verification

Each family has `test.cpp`. CMake discovers them as standalone
`henpeck.algorithm.*` tests. The integrated registry and CLI tests
also exercise the 12 individual proof-producing tactics and the portfolio
against the same source fixture and replay the full theorem certificates.

```sh
cmake -S cornerstone/Henpeck -B build/hen-algorithms
cmake --build build/hen-algorithms --parallel 2
ctest --test-dir build/hen-algorithms -R henpeck.algorithm --output-on-failure
```

No new trusted inference rules are added to LibProof. See each family
manual for precise algorithms, supported fragments and remaining work.
