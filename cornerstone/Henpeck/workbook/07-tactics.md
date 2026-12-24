# 07 — Tactics, tacticals and proof search

## Goal model
```text
Goal(id, local_context, target, theory, metas)
Result = Success(goals, proof_builder, substitution)
       | Failure(reason) | Unknown(reason) | Limit(reason)
```

A tactic refines a goal: its proof builder accepts proofs of each new subgoal and constructs a candidate proof of the original goal. It must not issue checked theorems directly. Goal IDs and context snapshots prevent accidental cross-goal substitution. A branch failure restores its local context and metavariable state; no implicit side effects on the theory.

| Tactic | Example application |
|---|---|
| intro | P → Q becomes goal Q with P in context |
| exact | fill goal using matching hypothesis/theorem |
| apply | unify theorem conclusion, generate premise goals |
| assumption | search local hypotheses |
| reflexivity | establish definitional equality |
| rewrite | rewrite via checked equality and congruence |
| simp | repeat oriented rewrites with termination budgets |
| cases | apply a validated elimination rule |
| induction | apply a validated induction theorem |
| unfold | expand transparent definitions |
| congruence | derive equality with replayable congruence steps |
| auto | bounded backward search using indexed theorem rules |
| ring | normalize supported polynomial model and check certificate |
| smt | encode fragment and request replayable certificate |

## Tacticals
sequence, first, try, repeat, all_goals, focus, solve, progress, timeout. Repeat must test progress rather than looping forever on a no-op. Search has fuel, depth, time, branch limits and deterministic mode. Parallel search returns candidate proofs; admission is centralized or uses independent verified snapshots.

## Rewriting and proof search
Use typed matching with bound-variable handling; variables not in a rule's declared domain cannot be invented. Rewriting under binders requires congruence and freshness. Orient simplifications via explicit policy; detect loops. Saturation is useful for equality discovery but extraction needs a proof path, not merely e-class membership.

Index lemmas by head symbol, type and conclusion skeleton. Rank by size and locality; provide deterministic tie-breaking. Keep search indexing and hints out of the trusted kernel.

### Lab
Prove composition by intro/apply/exact. Add a cyclic rewrite pair, exhaust a deterministic budget and confirm no theorem is emitted. Write a deliberately malicious tactic returning a proof of an unrelated proposition; kernel must reject it.
