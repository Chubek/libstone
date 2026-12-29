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
  and enumerated edges, and each returned certificate replays with LibProof.
  General CTL satisfaction itself is a bounded algorithm result, not a kernel
  theorem; only concrete AG safety has the explicit replayable encoding here.
  No LTL fairness, symbolic IC3/PDR, unbounded model, real-time clock-zone
  semantics or connection to an arbitrary program is inferred.

All models/checkers are opt-in and explicit. Never reinterpret one logic's
checked artifact as a theorem in another foundation without a checked bridge.
