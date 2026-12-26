# Optional Firestone frontend SDK bridge

Include `<shiba30/firestone_front.hpp>` in an SDK extension, with Firestone
itself on the include path (`-I/path/to/libstone/firestone`). The header does
not change native C23 semantics or select a semantic provider.

`firestone_front::adapt(translation)` copies the native AST to LibFront
`Node` records, keeping native kinds, text, child ordering, IDs in the
`shiba30.id` tag and half-open spans in a named prepared buffer. Logical
source file/line metadata is separate because prepared byte offsets do not
refer to the original include file. Limits bound expansion; cycles fail.
Snapshots retain the semantic revision and owned data. They are bound to their
originating context: keep that context alive, and do not emit a snapshot into
another context or after the revision changes.

Pass an extension-specific `firestone::front::Contract` to `verify`,
or register a native rule that calls `verify_rule(t, contract)`. The rule
runs LibFront's real AST verifier and emits errors through
`sh_semantic_emit`, with ambiguous same-span locations emitted without
an arbitrary native node ID. The mini-language LibFront core contract,
binder and constraint generator are not C23 semantics.

An extension may submit its own type equations using `solve(snapshot,
equations)`, then emit the returned constraint errors during a native rule
callback with `emit(t, snapshot, solution.errors)`. This uses LibFront
unification, not C conversions.

After semantic facts exist, `project_scalar(t,id)` maps a known simple
integer or void fact to a signless LibType shape using the native target
widths, preserving C qualifiers, spelling and signedness separately.
Other, ambiguous or unavailable shapes return `std::nullopt`.
`unify_shape(pattern, shape)` is a LibType structural shape equation for
extension authors, not a C type compatibility or promotion check.

Run the standalone regression from the repository root:

```sh
c++ -std=c++20 -Ifirestone -Icornerstone/Shiba30/include \
  -Icornerstone/Shiba30/SDK/include cornerstone/Shiba30/tests/firestone_front.cpp \
  -Lbuild/shiba30 -lshiba30 -Wl,-rpath,build/shiba30 -o /tmp/shiba-front
/tmp/shiba-front
```

Replace the build library path with the actual Shiba30 build directory.
