# mulib-typeinfer-subtype

[Manuals](README.md) · [Library index](index.md)

Structural subtype checks, least upper bounds (`mulib_typeinfer_join`), and
greatest lower bounds (`mulib_typeinfer_meet`) for types in the
[shared type arena](mulib-typeinfer-core.md). Include `mulib-typeinfer-subtype.h`
and define `MULIB_IMPL_TYPEINFER_SUBTYPE` in one C11 or C++ translation unit.
Provide `MULIB_IMPL_TYPEINFER_CORE` once as well, in the same or a separate
translation unit. No additional libraries are required.

## Subtyping and bounds

Each type is a subtype of itself, `Bottom` is a subtype of every type, and
every type is a subtype of `Top`. `Unit`, `Bool`, `Int`, and variable symbols
are rigid: they have no subtype relationship with distinct rigid types.
A variable is identified by its symbol; the checker does not solve for it.

- A product is a subtype of another product when each component is a subtype
  of the corresponding component. Join and meet apply to both components.
- `A -> B` is a subtype of `C -> D` when `C <: A` and `B <: D`: the domain is
  contravariant and the range is covariant. The join is
  `(A meet C) -> (B join D)` and the meet is `(A join C) -> (B meet D)`.
- Other pairs of distinct types, after the `Top` and `Bottom` cases above,
  have join `Top` and meet `Bottom`. A product with `Bottom` components and
  an arrow involving `Top` or `Bottom` remain structured types.

## Arena and results

Zero-initialize a `mulib_typeinfer_types_t` and build its types using
`mulib_typeinfer_type_make`. Both arguments to an operation must be existing
nonzero IDs from that same arena. The arena owns all types, including bounds;
returned IDs are canonical and require no individual cleanup. Release the
arena with `mulib_typeinfer_types_free`. Do not modify the arena or its nodes
directly. Reads can share an arena; callers must synchronize joins, meets,
construction, and release against other uses of the same arena.

`mulib_typeinfer_is_subtype` borrows the arena without modifying it.
`MULIB_TYPEINFER_OK` writes `1` for true or `0` for false. Join and meet write
the bound ID on `MULIB_TYPEINFER_OK`, reusing existing nodes and interning
any needed nodes. A null arena, null output, or invalid ID returns
`MULIB_TYPEINFER_INVALID`; a depleted budget returns `MULIB_TYPEINFER_LIMIT`;
allocation failure returns `MULIB_TYPEINFER_OOM`.

On failure, the output and arena count stay unchanged and pre-existing IDs
remain valid. Join and meet may grow the backing allocation before a
failure, invalidating borrowed node pointers even when the count is
restored. Output storage must not alias the arena.

## Traversal limits

Pass `NULL` for default limits, or supply `mulib_typeinfer_subtype_limits_t`.
Each zero field selects its default: `max_work` is 65,536 units and
`max_depth` is 256 levels. Values of `max_depth` above 256 also use 256.
The root is level one. Equal IDs and decisive `Top`/`Bottom` cases can stop
at the current level.

Each call memoizes composite operand pairs by operation, so shared
subgraphs need not be expanded as trees. A cached result still has to fit
the depth remaining along the current path. The work budget charges for
pair visits, memo table probes (including during growth), and, for each
intern request, one plus the current arena node count to cover the lookup.
Scratch storage is released before returning.

See the [complete example](../examples/modules/typeinfer-subtype.c) and
[focused tests](../tests/test_typeinfer_subtype.c) for variance, canonical
bounds, limits on shared graphs, allocation failure, and arena rollback.

<!-- manual-reference -->
## Source and build reference

[Manual index](index.md) · [Integration guide](integration.md)

| Resource | Location |
| --- | --- |
| Header | [`kernels/mulib-typeinfer-subtype.h`](../kernels/mulib-typeinfer-subtype.h) |
| Implementation switch | `MULIB_IMPL_TYPEINFER_SUBTYPE` |
| Repository-local includes | [mulib-typeinfer-core](mulib-typeinfer-core.md) |
| Complete example | [`examples/modules/typeinfer-subtype.c`](../examples/modules/typeinfer-subtype.c) |

The include list includes conditional and implementation-only includes;
it is not a minimal link recipe. Use the example (and any setup header it
includes) for a complete switch configuration. See the integration guide
for dependency placement and platform-specific linking.

Compile the example from the repository root on Linux:

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -UNDEBUG -Ikernels examples/modules/typeinfer-subtype.c -pthread -lm -ldl -o mulib-example
```
<!-- /manual-reference -->
