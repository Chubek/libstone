# Verification report

Base: 35ae926527c3401d6111769105fbff5ad2e36c45
Final exact tree: 8ea48e801ba61da29e8a10faf6f855628a0ba1bc

## Build and patch integrity

- All 15 patches applied via git am from a clean detached sparse worktree.
  Every tracked path in the complete Git tree matched the final tree.
- git diff --check succeeded; no remote push.
- Strict GCC 14.2 C++17 and C11, CMake 3.31.6, Linux x86-64.
- Final integrated CTest: 38/38 passed, including all 15 independent
  family suites, registry and CLI tests, prior Henpeck/LibProof consumers,
  actual CCAMR, native plugin, real Shiba30 SML parser (Tree-sitter 0.26.9),
  ChickenML, and generated artifact regressions.
- Relocated installed SDK: independent CMake C and C++ consumers used
  Henpeck::embedding and Henpeck::algorithms; both proved a theorem
  using a new tactic. C++ consumer included the umbrella header.
- All 11 new proof-producing tactics invoked via Henpeck source,
  then each admitted theorem independently replayed.
- ASan/UBSan with leak detection disabled executed for the algorithms;
  see below for selected family assertions and independent oracle counts.

## Selected family checks

Counts are specific to their test harness, not a uniform assertion metric.

- Natural deduction: 25 checks including wrong claim, axiom policy,
  eigenvariable escape, checked import, identical compact certificates.
- Focused sequent: 265 checks including independent propositional truth
  tables, quantifier proof replay, classical policy refusal, malformed DAG.
- Resolution/superposition: 160 deterministic independent truth-table
  comparisons plus typed resolution, factoring, equality resolution,
  superposition, certificate reconstruction and adversarial tampering.
- Higher-order patterns: 128 generated equations plus scoped flex-flex,
  eta-short/eta-expanded cases, pruning, transactional metavariables,
  forged substitution rejection.
- Congruence: 80 differential cases versus original LibProof closure,
  incremental rebuild, explanation, transport and proof chain.
- Rewriting/completion: quantified matches, typed KBO, contextual rewrites,
  root and nested overlaps, checked critical-pair evidence and bounds.
- E-graph: e-class repeated-variable matching, saturation, rebuilding,
  goal termination, positive-cost cyclic extraction, proof replay.
- Induction: 36 checks; exact Nat and FHI1 motive/method elaboration,
  ranking evidence and checked finite well-founded predecessor induction.
- CDCL: 2,286 oracle comparisons, 1,147 conflict encounters, watched
  literal movements and actual nonchronological backjump. Bitblast
  proof reconstruction and RUP/model replay included.
- SMT: 55 checked cases, 49 lazy learned theory lemmas, including multi-round
  conflicts, EUF/LIA, bitvectors, named order and array schemas; exact
  axiomatic provenance and rejection of forged provider evidence.
- Presburger: 2,632 checks with exact Cooper residue elimination, quantifier
  projection, witnessed solutions, independent replay and HOL linear
  and divisibility proofs.
- Gröbner: 382 checks; exact rational operations, Buchberger, reduction,
  leading-order constraints, standard representations and independently
  checked ideal membership/nonmembership.
- Model checking/PDR: 1,243 checks, including randomized explicit graphs
  compared with independent BFS and existing CTL; checked invariants and
  concrete traces; malformed evidence denied.
- Symbolic execution: 4,578 checks, including exhaustive 2-bit/Boolean
  programs versus independent scalar oracle, checked path/loop traces
  and exact HOL obligation replay.
- Synthesis: 92 checks, including grammar text, CEGIS candidate and
  counterexample replay, forged model refusal, and actual DSLGen integration.

## Limits

The new algorithms are intentionally scoped and return Unknown or
ResourceLimit when outside their solving profiles. All FSP1 theorem
admission is through the existing exact kernel replay; separate structured
certificate formats are not automatically HOL theorems.

* Single-succedent focused calculus, bounded witness/split search; not
  full complete multiple-succedent LK/LJF or higher-order search.
* Sorted first-order clauses, bounded resolution/superposition; no complete
  ordered superposition prover or general first-order clausification pipeline.
* Simply-typed Miller pattern fragment, not unrestricted higher-order
  unification or a most-general-unifier certification theorem.
* Conservative typed KBO/critical-pair completion and e-graphs; no general
  rewrite termination or confluence theorem. Binders opaque in e-matching.
* Checked direct structural induction and finite/symbolic ranking evidence;
  no general infinite accessibility/well-founded recursive function admission.
* CDCL first-UIP and lazy DPLL(T) restart; no complete general QF_AUFBV,
  extensional array solver, Nelson–Oppen completeness, or arbitrary
  unbounded integer model construction. Array read-over-write and optional
  integer order schemas are explicit named axioms denied by default.
* Bounded exact Cooper elimination, rational (not integer-ideal) Buchberger;
  algebraic evidence independently checked, not a new HOL proof axiom.
* Explicit-state IC3/PDR predecessor blocking and finite CTL fixedpoints;
  not a symbolic unbounded-state model checker.
* Contract-guided partial correctness and explicit symbolic/concrete paths;
  no unconditional termination proof for loops.
* Bounded grammar-guided CEGIS, SyGuS-style typed text subset, no full
  SyGuS SMT-LIB implementation nor impossibility claim on exhaustion.

No full Libstone monorepo build or optional Xtl/QuoinTeX recompilation
was performed for this algorithm-only series; the existing default
Henpeck regression suites were run. Native extension callbacks are not
an OS sandbox.
