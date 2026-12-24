# 04 — Logic dialects

## Layering

| Dialect | Foundation / interpretation | Minimum entrance gate |
|---|---|---|
| PURE | Named meta-judgments and rule schemas | Validated rule applications; no arbitrary soundness claims |
| PROP | Natural deduction over propositions | All core connectives; soundness of rules |
| FOL | Quantification over first-order domains | Substitution and eigenvariable conditions |
| HOL | Simply typed terms with function/predicate quantification | Typed equality, definitions and pinned classical foundation |
| EQ | Equational fragment of HOL | Proof-producing congruence and rewrite |
| HOARE | Relations on state and commands | Sound rules relative to execution semantics |
| SEPARATION | Heap predicates, separating conjunction | Resource model and frame-rule side conditions |
| LTL | Linear trace formulas | Trace semantics; model-specific proof rules |
| CTL | Branching-time formulas | Transition system and path semantics |
| MODAL | Kripke models | Frame assumptions made explicit |
| LINEAR | Resource-sensitive sequents | Restriction of contraction/weakening |
| DTT | Separate dependent type theory backend | Versioned conversion, universes, inductives and termination |

A dialect is not just syntax and rule names. Its judgments have a semantics and a validated embedding in the base foundation or a separate trusted checking implementation. A generic rule file may be used for exploratory proof search; admission requires proof of each rule under a named trusted foundation, or explicit classification as an axiom-dependent calculus. Avoid treating imported HOL, FOL and DTT statements as interchangeable.

## Theory structure
- namespaced constants and types
- definitional extensions
- theorem declarations
- local variables, assumptions and sections
- explicit axiom dependencies
- import DAG and cycle detection
- theorem attributes (simp, intro, elim), which influence search but confer no truth

## Exercise
Prove conjunction elimination and commutativity in the PROP layer, either by validated primitive rules or derived terms. Add one intentionally invalid rule (P ⊢ Q); ensure registration as an ordinary derived rule fails. Check axiom-policy rejection when the rule is explicitly introduced as an axiom.
