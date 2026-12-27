# A language-neutral semantic model SDK

Use `#include <shiba30/semantic_database.hpp>` with
`target_link_libraries(app PRIVATE Shiba30::semantic_model)`. This optional
C++20 dependency is separate from the C ABI, and uses the actual Firestone
LibType TypeUniverse, LibSema lexical SymbolTable and scalar conversion policy,
and Weighstone CCINT integer semantics. It is not a C23 type checker in disguise.

The database owns a snapshot of the reachable prepared AST, its native
semantic revision, and language-specific facts. It contains:

- a registry of named type constructors with arity and optional profile
  validation, their arguments/attributes, and optional structural LibType
  and exact integer-semantic projections;
- lexical scopes, separate language namespaces, symbol identity, ordered
  overload groups, mutable-value, declared effect and ownership information;
- per-node scopes, type assignments, resolved symbol bindings, visible
  names, effects and ownership facts;
- directional exact/ranked/explicit conversions, with conservative Firestone
  scalar conversion classification available **only when a profile opts in**;
- overload matching using each argument's conversion rank rather than a
  total cost that would hide incomparable choices;
- obligations with node origin, code, message, and explicit satisfied,
  violated, or unknown evidence, plus per-stage conclusions.

The `database::type_universe()` is a shape registry. Two nominal types with
identical shapes are still different semantic type IDs. Opaque/application
types need not have structural projections. The optional shape is not a
claim of layout, equivalence, or representability in a native ABI. Conversion
rules are deliberately direct rather than transitively closed. A profile
may register its own conversion policy and emit obligations implementing
language-specific subtyping, dependent type rules, or proofs.
`unify_shapes` calls LibType's actual structural unifier and returns its
substitution and evidence; absent projections report unknown. A shape
equation is never automatically treated as equality of nominal language types.

For exact integer domains, set the descriptor's `integer` to an explicit
`weighstone::ccint::IntegerSemantics`: bit width, signedness, overflow and
exceptional behavior. `evaluate_integer` rejects input outside that domain
before constructing bitvectors, evaluates using the actual CCINT library,
and `integer_evidence` describes defined or exceptional operations. This is
a fact about that concrete operation under the selected semantics, not an
unbounded proof of program behavior.

## Provider integration

A model is a custom whole-model native semantic provider with named,
dependency-ordered stages. Each invocation gets a fresh database and the
profile selects the stage graph. Dependencies are resolved before installing
the provider; cycles, unknown prerequisites and duplicate names are rejected.
A stage which returns `unknown` or `violated` prevents its dependents from
running, while unrelated stages can still contribute independently. Open
obligations can be produced by early stages and discharged by a later solver
stage (the stage return communicates whether that stage completed its own
job; the final DB state also considers all obligations). Stages publish
facts through the database rather than mutating the AST.

A complete simple model can use:

```cpp
namespace sem = shiba30::semantics;
auto m = std::make_unique<sem::model>("tiny.model");
m->add_stage({"types", {}, [](sem::database& db) {
    db.register_constructor({"integer", 0, 0});
    const auto type = db.intern({
        "integer", "Tiny.Int32", {}, {},
        sem::fs::type::Type::atomic(sem::fs::ir::Type::integer(32)),
        sem::cc::IntegerSemantics{32, sem::cc::Signedness::signed_integer,
                                 sem::cc::OverflowMode::trapping}
    });
    // For this tiny demonstration, this profile knows its AST's root is
    // an integer expression. A real language checks each syntax case.
    db.assign_type(db.root(), type);
    return sem::evidence{sem::verdict::satisfied, "root typing established"};
}});
if (!m->install(context)) throw std::runtime_error(sh_error(context));
// Existing sh_compile and sh_semantic_* calls work as before.
```

Keep the model alive until its context is destroyed. In a derived frontend
profile, allocate the model in a scoped native installer using
`frontend::lifetime::make<sem::model>()`; it is valid for one context only.
Trusted callbacks may communicate their richer results via a separately held
sink. `model::last_result(context)` is an immutable borrowed richer database
valid through the current semantic revision, next analysis, or destruction;
do not query with an invalid context pointer. Native fact and diagnostic
APIs continue to publish spelling, declaration identity, and visible names.
The richer type constructors, effect, ownership and evidence records stay
in the C++ database rather than pretending the legacy ABI fully represents
all possible type systems.

A violation produces ordinary structured Shiba30 diagnostics (including each
violated obligation's originating node). Unknown or undischarged obligations,
an unknown stage, or truncated visibility publication take the status to
INCOMPLETE, not CHECKED. CHECKED refers only to the registered model's rules:
Shiba30 cannot establish that the model implements a complete language
standard. The callbacks are trusted code. The database bounds structural
data and overload candidates; it does not sandbox arbitrary callbacks,
prove language semantics, implement a universal borrow checker, or infer
language-specific effects without rules.

## C23 constraint repairs and ABI layout

The C23 provider additionally rejects duplicate members/enumerators,
incompatible same-scope repeated tag definitions, non-integer bit-field
types, static-storage VLA objects (including through typedefs), non-null
integer pointer comparisons, and explicit alignment weaker than known
natural alignment. Valid C23 identical tag/enum repetitions, nested tag
shadowing, pointer/null constant comparisons, fixed-size arrays of pointers
to VLA and block-scope static pointers to VLA are preserved.

Some conditions require constants known only after type/control analysis.
Those checks are deferred to the exact/conservative CCINT-backed constants
stage. Unknown repeated-definition values or layout facts are incomplete,
rather than successful verification. Full record layout, implementation
attributes and all compound constant expressions remain outside the checked
subset.

The C ABI adds `sh_semantic_set_alignments` and
`sh_semantic_get_alignments`: scalar ABI alignments in target C bytes, zero
when unknown. A fresh context uses host alignment values; explicitly
configuring target widths clears them so widths alone never imply an ABI.
Provide the target layout afterwards if known. This is additive; prior
`sh_semantic_target` is unchanged.

Run `ctest -R 'shiba.frontend.semantic_database|shiba.c23.semantic|shiba.c23_firestone'`
after building. The new native test exercises type identity, namespace/scoping,
overload selection, conversion policy, integer overflow and literal domain,
effects/ownership, proof evidence, publication, stage dependency resolution,
unknown propagation, bad stage graphs, and stale-revision invalidation.
