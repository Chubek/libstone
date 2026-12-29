# Certified rewriting and bounded completion

`Rule::orient` accepts a checked universally quantified equation (or an
actual member of the context via `Rule::assumption`). Its leading universal
binders become typed explicit parameters; other free symbols are rigid.
Only binder-free term patterns are supported. The orientation requires a
unit-weight Knuth–Bendix order (weight first; then fixed typed-symbol
precedence and recursive lexicographic argument status) and nonincrease
of every parameter's multiplicity. On the finite signature of the rules
and the input, this is a well-founded simplification order. Every
instantiated rewrite is independently checked to decrease the order.
Vacuous parameters on the matching side are rejected.

`Rewriter::normalize` performs deterministic bottom-up matching with
consistent repeated-variable substitutions and contextual congruence.
It produces a normal form, number of rewrites, work count, and replayed
equality certificate in the original context. `tactic()` normalizes
both sides of an equality and composes their exact certificates.

`Completion::run` is bounded Knuth–Bendix-style completion over this
restricted reduction order. It renames quantified variables apart, performs
typed occurs-checked first-order unification at nonvariable overlaps,
constructs both descendants of each critical fork, normalizes them, and
replays the derived critical equation using universal elimination,
congruence, symmetry, transitivity and fresh-variable generalization.
Orientable new equations are added; checked reflexive equations are
already joined and need no rule. On a bounded exit, `unresolved` includes
unorientable input equations and any nonorientable forks found in the last
explored pass. The list is not an exhaustive report of unfinished
overlaps. Saturated means all enumerated critical pairs in the final pass
joined, not a separately certified confluence theorem. ResourceLimit
is not saturation. This conservative implementation does not supply general
weighted KBO/RPO/LPO, AC completion, narrowing, conditional rules, or under-binder
rewriting. No generated equation gains authority without kernel replay.
