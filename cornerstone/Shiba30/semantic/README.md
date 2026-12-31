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
rather than successful verification. The compiler handoff below covers ordinary ABI record layouts; implementation
attributes and all compound constant expressions remain outside that subset.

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

## C23 compiler handoff

The compiler driver should configure the semantic provider **before** handing
it a translation unit (or relinquishing Shiba's pipeline after analysis).
Include `<shiba30_semantic.h>` from C11 or C++20. Existing
`sh_semantic_type_at` is a lossy spelling/depth projection; do not lower C
function calls, pointer-to-array versus array-of-pointer, or aggregates from
that projection. The new `sh_c23_*` APIs retain C type constructors.

For an AMD64 System V LP64 target, for example:

```c
sh_semantic_target widths = {8,16,32,64,64,64,1};
sh_semantic_alignments alignments = {1,2,4,8,8,8,8,4,8,16};
sh_c23_representations reps = {1,4,8,16,8,SH_C23_SIZE_T_ULONG,
                               SH_C23_RECORD_NATURAL};
if (!sh_semantic_set_target(c, &widths) ||
    !sh_semantic_set_alignments(c, &alignments) ||
    !sh_c23_set_representations(c, &reps) ||
    !sh_set_semantic_analysis(c, 1)) {
    /* configuration rejected; do not proceed */
}
```

All sizes/alignments are **target C bytes**, integer widths are target bits.
The representations configure bool, float, double, long double, function
pointer storage and size_t's unsigned rank. Ordinary integer and data
pointer sizes follow the explicitly selected widths. Integer storage widths
are the standard two's-complement non-padding profile (unusual padding bits
need a future provider). A fresh context derives scalar defaults from its
host C/C++ ABI; on AMD64/AArch64/RISC-V hosts it also selects natural records.
Explicit width configuration clears both ABI policies, so cross-compilers
must supply them again. A target with different record layout needs its own
provider; do not select `SH_C23_RECORD_NATURAL` just to produce layouts.
Misaligned/inconsistent or unestablished representations yield unknown facts.

After a checked translation, query:

```c
sh_c23_type_id id = sh_c23_type_for_node(c, ast_node);
sh_c23_type_info t;
if (id != SH_C23_TYPE_NONE && sh_c23_type_at(c, id, &t)) {
    /* t.kind, inner, qualifiers, nominal_origin, integer_bits,
       signedness_known, is_unsigned, complete, has_extent, extent,
       variadic, parameters, members, layout */
}
```

* `sh_c23_type_parameter(c,id,index)` yields the adjusted function parameter
  type; `inner` is the return type. Variadic signatures carry their own flag.
* `sh_c23_type_member(c,id,index,&member)` yields declaration origin,
  semantic type, name, and a checked byte offset (guarded by `has_offset`).
  A bit-field has `bit_width != SH_NONE`; flexible arrays have an array type
  with `complete == 0`. These members are not interchangeable with normal
  fixed-size fields. A bit-field/opaque record never advertises guessed offsets.
* `sh_c23_layout_at(c,node,&layout)` reports the layout at the node, while
  `type_info.layout` describes the type after its final definition in this
  translation unit. Size and alignment each have their own validity bit.
  Forward record declarations may be incomplete at their first use.
* `sh_c23_declaration_at` exposes lexical declaration linkage, storage,
  declaration-only/tentative/definition classification and established
  effective object alignment (including literal explicit alignment).
  It does not replace a cross-translation-unit symbol table or C inline
  semantics. `sh_semantic_declaration` continues resolving identifier uses.
* `sh_c23_value_at` reports lvalue category and bit-field access where known.

Type IDs are revision-local graph references, **not canonical cross-unit
type IDs**. Identical structural types may have different IDs. A record
has nominal identity via its original tag AST node; recursive pointers
refer back to the same nominal record. Borrowed spelling/tag/member names
must be copied before the next context mutation. Custom semantic providers
do not synthesize C23 graph records by default. Failed or stale results
must not feed lowering; even `CHECKED` certifies only implemented checks.
A compiler must require all needed facts, not assume a size when a
validity flag is false.

Natural C record layout uses checked byte arithmetic, declaration-order
round-up of each field, union offset zero, max member alignment and tail
padding. It handles complete nested ordinary records, fixed literal
arrays, qualified ordinary scalars, fixed-underlying enums, explicit literal
or established type alignment, and a final flexible array (element alignment
included, zero payload). Recursive pointer fields do not recurse by value.
It exposes no physical layout for implementation-packed/opaque/anonymous
members, bit-fields, variable-layout members, atomic storage, _BitInt
padding, complex/decimal floating formats, or ordinary unfixed enum
representation. Dynamic/nonliteral aggregate member extents and unresolved
alignment expressions are intentionally unknown.

`sizeof` and `alignof` consult the actual typed operand rather than guessing
from the first syntactic specifier. Ordinary scalar operations and selected
integer constant expressions use target ranks/widths, CCINT signed overflow
and unsigned wrapping; explicit out-of-range signed conversions, negative
signed right shifts, execution encoding and floating constant arithmetic
remain conservative. Array bounds proved by constant/control analysis
become extents and byte layouts, and simple scalar brace/designated or
ordinary-string initializers establish previously unsized arrays. Overlarge
layouts exceeding configured size_t representation and runtime VLA bounds
never become claimed static byte sizes. Fixed enum underflow/overflow and variable record member
bounds reject when established. Conflicting linked declarations encountered
in distinct scopes report warnings and incomplete status, preserving previous
diagnostic behavior. Cross-unit compatibility still needs the compiler/linker.

An AMD64 ABI classifier can consume scalar rank/width and pointer facts,
ordinary records as explicit `{kind,size,align,fields:[{offset,type}]}` and
nested arrays as `{kind:"array",count,element}`. It must reject flexible
tails, bit-fields, unknown offsets or unsupported scalar representations
rather than invent a machine register classification. ABI register and
stack classification itself belongs to MLVM/ArchBE, not this frontend.

The native `shiba.c23_abi` test is registered even in lean C23 builds; the
existing C23 differential fixtures additionally compare supported
constraints with the host compiler.
