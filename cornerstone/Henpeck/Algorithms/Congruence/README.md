# Indexed congruence closure

`Closure(theory, assumptions, policy, limits)` imports equalities in a
fixed exact context. `add(term)` inserts a typed expression, `merge(cert)`
requires an independently checked equality certificate whose assumptions
are contained in that context, `rebuild()` restores congruence, and
`explain(a,b)` returns a compact, independently replayed FSP1 certificate
with the exact context. IDs are local to the closure. References from
`term(id)` and `children(id)` are
invalidated by insertion, so copy them before mutating.
`tactic()` integrates equality and predicate transport with LibProof.

Union by rank and path compression are independent of the explanation
forest. The losing class's parent-use set feeds a worklist; signatures
consist of the typed operator and current child representatives. Stale
signature entries are revalidated before collision merges. Every
successful union records an equality proof edge; path reconstruction
emits reflexivity, symmetry, transitivity and checked congruence.

`explain_without_inserting(id, target)` also supports a target absent from
the closure. For each nonbinder application, it finds a witness with the
same typed operator and equivalent children. Given child proofs
`Γ ⊢ sᵢ = tᵢ`, existing kernel congruence derives
`Γ ⊢ op(s₁, …) = op(t₁, …)`; symmetry and transitivity connect this
to the requested source. A missing leaf or signature yields no proof.
Explanation-only proof nodes are discarded after compaction and replay,
so repeated queries still spend work budget but leave the stored terms
and proof forest intact.

This is ground congruence over the admitted expression DAG: free symbols
are rigid, binder nodes opaque, no extensionality, theory combination
or implicit beta conversion. A missing explanation is not proof of
disequality. Budget exhaustion raises ResourceLimit and the mutable search
object should be discarded. The only theorem authority remains LibProof.

The congruence closure, e-graph extraction and rewrite completion changes
are **IMPLEMENTED** in the ground/first-order profiles described in their
local READMEs. Run their focused regressions from the repository root:

```sh
cmake -S cornerstone/Henpeck -B /tmp/opencode/henpeck-equality -DCMAKE_BUILD_TYPE=Debug
cmake --build /tmp/opencode/henpeck-equality --parallel 2 --target \
  hp_algorithm_congruence hp_algorithm_egraph hp_algorithm_rewriting
ctest --test-dir /tmp/opencode/henpeck-equality --output-on-failure \
  -R '^henpeck\.algorithm\.(congruence|egraph|rewriting)$'
```
