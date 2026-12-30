# Henpeck proof-producing solver SDK

All providers use `Firestone::proof::Tactic` (theory, exact judgment, policy,
limits -> optional certificate). `Engine::add(name, tactic)` registers ordered
providers; `Engine::standard()` is ready to embed. A provider may fail or
return a wrong certificate without obtaining any authority. Engine admission
requires both the exact original judgment and independent LibProof kernel
replay under the original policy. No changes to the HOL kernel's primitive
inferences are needed.

```cpp
#include "Solvers/Engine.hpp"
namespace lp = Firestone::proof;
auto p = lp::Term::free("p", lp::Type::boolean());
auto result = henpeck::solvers::Engine::standard().solve(
    lp::Theory(), {{}, lp::implies(p,p)});
// result.theorem and result.certificate exist only after replay.
```

| Provider | Implemented behavior |
|---|---|
| `focused` | Bounded constructive backward/forward ND search, decomposition, disjunction and existential elimination, quantifier introduction and matching by explicit typed witnesses, implication closure, positive affine leaf subproofs in the classical foundation. |
| `dpll` | Headstone SMTLIB2 exact-CNF CDCL search, independent RUP checking and exact final kernel replay. The former chronological implementation remains available as `LegacyDPLL`. |
| `ground-resolution` | Bounded first-order ground instantiation of universal prefixes with typed term pools and optional closure under named non-Boolean functions, followed by SMTLIB2 CDCL. Each instance has a `ForallElim` proof; universal goal variables are introduced by checked eigenvariable rules. No Skolemization or general FOL completeness. |
| `equality` | Existing LibProof congruence closure for equality, plus ground predicate transport using congruence and `EqMp`. |
| `linarith` | Existing exact positive affine contradiction multiplier search/checker. |
| `affine-smt` | Bounded propositional abstraction + independently proven positive affine theory conflict/implication lemmas. Every arithmetic lemma has a `Linear` proof, and its temporary SAT assumption is discharged and reapplied via ND. This restricted lemma-learning composition is not general DPLL(T) or complete QF_LIA. |
| `bitblast` | LibProof bitvector circuits, SMTLIB2 CDCL search and LibProof RUP replay. |
| `finite` | Existing exact finite reflection. |
| `auto` | Existing LibProof bounded natural deduction and propositional resolution. |

`Policy` and logical foundation are honored: classical SAT, finite reflection,
linear leaves and affine-SMT cannot prove a goal under the intuitionistic
foundation or a denied classical policy. An opaque SAT valuation is not a
countermodel of the source theory. Only LibProof's exact finite-model evaluator
can populate `Result::counterexample`; an axiomatic theory may invalidate that
valuation, so it remains `Unknown` in that case. Search failure is `Unknown` or
`ResourceLimit`, never a theorem or a refutation. Provider exceptions and
rejected candidates appear in `Result::attempts`, with the kernel diagnostic
when replay fails. Exhausting a candidate's replay budget contributes to
`ResourceLimit` if no proof or counterexample is found.

The standard engine divides the generation step budget among providers and a
finite-model fallback; each final checker has an independent limit. Native
providers are trusted executable code, not process-sandboxed by this SDK.
For hostile plugins, isolate the process; native callbacks cannot be forcibly
interrupted merely by passing `Limits`. Standalone DPLL objects are single-use.

Not claimed: general higher-order unification or superposition, complete FOL,
full SMT/DPLL(T), algebraic Gröbner-basis decision procedures, IC3/PDR,
SyGuS/CEGIS synthesis, complete Presburger arithmetic, floating-point theory,
or a verified solver implementation. Other implemented object logics and
verification-condition profiles are described in `../Logics/README.md`.

## Tests

From `cornerstone/Henpeck/Solvers`:

```sh
c++ -std=c++17 -Wall -Wextra -Wpedantic -Werror \
  -I ../../../firestone -I ../../../headstone/SMTLIB2/include \
  test_solvers.cpp -o /tmp/henpeck-solvers
/tmp/henpeck-solvers
```

The suite checks proof replay, classical policy denial, quantified elimination,
non-Horn ground resolution, exact arithmetic and bitvectors, malicious providers,
Hoare/CTL/resource profiles and a separate linear logic checker. It compares
DPLL with 256 exhaustive two-variable assumptions and 128 deterministic random
four-variable CNFs against independent direct Boolean enumeration.
