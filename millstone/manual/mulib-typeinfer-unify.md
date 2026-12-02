# mulib-typeinfer-unify

Solve a batch of first-order type equalities over the interned type IDs from
[mulib-typeinfer-core](mulib-typeinfer-core.md). Include
`mulib-typeinfer-unify.h` and define `MULIB_IMPL_TYPEINFER_UNIFY` and
`MULIB_IMPL_TYPEINFER_CORE` in exactly one implementation translation unit each.
They may be placed in the same file. The API has C linkage in C++ and requires
only the C standard library.

## Solving and substitution

`mulib_typeinfer_solve(types, equations, equation_count, requested,
requested_count, out)` accepts an array of `mulib_typeinfer_equation_t`
records, each with a `left` and `right` ID. Each requested ID produces one
substituted ID in the corresponding output position.

- A variable can be equated to any finite type, including another variable.
  Bindings compose across equations, and substitution recurses into arrows and
  products. A class of variables without a constructor uses its earliest
  (lowest-ID) variable as its representative.
- Arrows and products unify only with the same constructor; their first and
  second operands must unify respectively. Unit, Bool, Int, Top and Bottom are
  distinct constants. The solver implements equality only; Top and Bottom do
  not introduce subtype rules.
- A binding such as `a = (a -> Int)`, including one implied by multiple equations,
  fails the occurs check. Equation solving is still performed when no results
  are requested. With no equations, the requested IDs are copied as-is.

## Ownership and failures

Zero-initialize the arena and create nodes through the core API. All IDs must
belong to the arena as it exists on entry; ID zero is invalid. Array lengths
count elements, and a pointer can be NULL when its corresponding length is
zero. The input and output arrays are borrowed for the call and must be
outside the arena object and node storage. The requested and output arrays
may overlap, including using the same array in place.

On success, results are interned in the same arena, so any newly needed nodes
are owned and eventually released by `mulib_typeinfer_types_free`. Original
IDs still have their original meaning. Substitutions apply for this batch only;
later calls need their own equations. Calls sharing an arena require external
synchronization.

| Status | Meaning |
| --- | --- |
| `MULIB_TYPEINFER_OK` | All equations hold; requested results were written. |
| `MULIB_TYPEINFER_INVALID` | Missing arena, invalid arena size metadata, missing nonempty array, or invalid ID. |
| `MULIB_TYPEINFER_MISMATCH` | Two distinct rigid constructors must be equal. |
| `MULIB_TYPEINFER_OCCURS` | The merged types contain a recursive binding. |
| `MULIB_TYPEINFER_LIMIT` | An item, traversal depth, allocation-size, or interning-work bound was exceeded. |
| `MULIB_TYPEINFER_OOM` | Scratch storage or arena allocation failed. |

On failure, the output array, original nodes, and arena count are unchanged.
Capacity and the backing address can change if the arena grew before a
failure. Keep IDs rather than pointers into the arena across a call. Rigid
constructor clashes are checked during merging, before the occurs check.

## Bounds

A nonempty call accepts up to 65,536 original arena nodes, 65,536 equations,
and 65,536 requested IDs. Decomposition recursion and the height of types
traversed for the occurs check are limited to 256 nodes per path. Shared nodes
are visited by equivalence class; the solver does not expand a DAG into a tree.
Interning rebuilt nodes has a separate work budget of 16,777,216 units, charged
at the current arena node count plus one for each rebuilt-node interning call.
Scratch storage is proportional to the original arena and requested result sizes.

## Example

[`examples/modules/typeinfer-unify.c`](../examples/modules/typeinfer-unify.c)
solves `a = b` and `b = Int` and prints the substituted type of `a -> b`.

[`tests/test_typeinfer_unify.c`](../tests/test_typeinfer_unify.c) covers
composition, rigid clashes, direct and indirect recursion, shared DAGs,
bounds, and rollback.

<!-- manual-reference -->
## Source and build reference

[Manual index](index.md) · [Integration guide](integration.md)

| Resource | Location |
| --- | --- |
| Header | [`kernels/mulib-typeinfer-unify.h`](../kernels/mulib-typeinfer-unify.h) |
| Implementation switch | `MULIB_IMPL_TYPEINFER_UNIFY` |
| Repository-local includes | [mulib-typeinfer-core](mulib-typeinfer-core.md) |
| Complete example | [`examples/modules/typeinfer-unify.c`](../examples/modules/typeinfer-unify.c) |

The include list includes conditional and implementation-only includes;
it is not a minimal link recipe. Use the example (and any setup header it
includes) for a complete switch configuration. See the integration guide
for dependency placement and platform-specific linking.

Compile the example from the repository root on Linux:

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -UNDEBUG -Ikernels examples/modules/typeinfer-unify.c -pthread -lm -ldl -o mulib-example
```
<!-- /manual-reference -->
