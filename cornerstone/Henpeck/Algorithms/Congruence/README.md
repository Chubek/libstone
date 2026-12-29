# Indexed congruence closure

`Closure(theory, assumptions, policy, limits)` imports equalities in a
fixed exact context. `add(term)` inserts a typed expression, `merge(cert)`
requires an independently checked equality certificate whose assumptions
are contained in that context, `rebuild()` restores congruence, and
`explain(a,b)` returns a compact, independently replayed FSP1 certificate
with the exact context. IDs are local to the closure. The returned term
reference is invalidated by insertion, so copy it before mutating.
`tactic()` integrates equality and predicate transport with LibProof.

Union by rank and path compression are independent of the explanation
forest. The losing class's parent-use set feeds a worklist; signatures
consist of the typed operator and current child representatives. Stale
signature entries are revalidated before collision merges. Every
successful union records an equality proof edge; path reconstruction
emits reflexivity, symmetry, transitivity and checked congruence.

This is ground congruence over the admitted expression DAG: free symbols
are rigid, binder nodes opaque, no extensionality, theory combination
or implicit beta conversion. A missing explanation is not proof of
disequality. Budget exhaustion raises ResourceLimit and the mutable search
object should be discarded. The only theorem authority remains LibProof.
