# Henpeck algorithm regiment: 15 Git patches

Base: `35ae926527c3401d6111769105fbff5ad2e36c45`
(Implemented: the first regiment of Henpeck).

Final local commit: `f847e8ad8dd79eb5fc4aeb74c08bc141221c5fd4`.
Result tree: `8ea48e801ba61da29e8a10faf6f855628a0ba1bc`.

15 ordered Git patches, 60 changed files, 8,028 insertions, 10 deletions.
All changes are under `cornerstone/Henpeck`. No new trusted Firestone
LibProof inference rule or implicit axiom was introduced. Nothing was pushed.

## Apply

Unzip outside your Libstone checkout. Commit or stash unrelated local edits.

```sh
cd /path/to/libstone
git switch -c henpeck-algorithms
git am /path/to/unzipped/*.patch
```

The patch series was tested against the exact base above. If your master has
advanced, rebase or review conflicts rather than applying blindly.

## Ordered series (one algorithm family per patch)

| Patch | Algorithm | Added/refined functionality |
|---|---|---|
| 0001 | Natural deduction | Transactional checked inference arena, proof import/compaction, introduction/elimination |
| 0002 | Sequent calculus / focused search | Explicit left/right sequent DAG, invertible/focus phases, exact HOL replay |
| 0003 | First-order resolution and superposition | Sorted unification, factoring, equality resolution, superposition and supported HOL reconstruction |
| 0004 | Higher-order pattern unification | Miller patterns, flex-rigid/flex-flex, dependency pruning, scoped beta/eta replay |
| 0005 | Congruence closure | Incremental union-find, parent-use worklist, typed signatures, proof explanations |
| 0006 | Term rewriting and completion | First-order quantified matching, typed KBO orientation, root/nested critical pairs |
| 0007 | E-graphs/equality saturation | Canonical e-node interning, e-class matching, saturation and proof-producing cost extraction |
| 0008 | Structural/well-founded induction | Nat/FHI1 eliminators, ranked predecessor DAG, symbolic lexicographic rankings |
| 0009 | CDCL SAT/bit-blasting | Watched literals, first-UIP learning, nonchronological backjumping, RUP/bitblast replay |
| 0010 | DPLL(T) SMT | Lazy CDCL refinement, exact theory conflicts, arithmetic/EUF/BV and explicit array schemas |
| 0011 | Presburger | Exact bounded Cooper projection, concrete witnesses, checked linear/divisibility |
| 0012 | Gröbner | Rational sparse polynomial Buchberger, monic reduced bases, standard representations |
| 0013 | Model checking / IC3/PDR | Explicit-state frame blocking, cube generalization, propagation, invariant/trace and CTL replay |
| 0014 | Symbolic execution / WP | Typed stores/path/loop contracts, forward VCs/backward WP, validated counterexample traces |
| 0015 | CEGIS / SyGuS-style synthesis | Typed grammar enumeration, CEGIS, witness replay, DSLGen adapter and shared SDK/CLI registration |

Each family has its own public header(s), README, and independently
compiled and executed test. The final patch integrates native tactic
registration and the installed C++ SDK. The first patch establishes
CMake discovery of individual algorithm tests.

## Build and use

```sh
cmake -S cornerstone/Henpeck -B build/hen-algorithms
cmake --build build/hen-algorithms --parallel 2
ctest --test-dir build/hen-algorithms --output-on-failure
build/hen-algorithms/henpeck check cornerstone/Henpeck/Stdlib/Algorithms.hen
```

The 11 direct proof-producing tactics are available with their new names:
sequent, sequent_classical, resolution, congruence_closure, rewrite,
egraph, nat_induction, cdcl, cdcl_bv, dpllt and presburger. The bounded
algorithm_solve portfolio is also available. Original tactics remain
available. Structured algorithms (e.g. unification, Gröbner, PDR, synthesis)
have distinct typed problem/evidence APIs and are not passed off as
single-judgment HOL tactics.

Use `find_package(Henpeck CONFIG REQUIRED)` and
`target_link_libraries(app PRIVATE Henpeck::algorithms)` for the
installed registry. The umbrella is `<Algorithms/Algorithms.hpp>`;
individual algorithm headers can be used via `Henpeck::henpeck`.
The original C11 embedding automatically registers the new tactics.

Read the detailed per-family manuals and VERIFICATION.md. Versions
are real bounded implementations rather than a claim of exhaustive
algorithm completeness or verified underlying C++ code.
