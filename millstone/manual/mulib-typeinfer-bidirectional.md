# MuLIB typeinfer-bidirectional

The bidirectional kernel assigns types to expressions in the
[shared type inference model](mulib-typeinfer-core.md). Use
`mulib_typeinfer_bidirectional_synth` when the caller needs an inferred type ID
and `mulib_typeinfer_bidirectional_check` when the caller already knows the
expected type. Both functions take an expression table, a root expression ID,
and an optional initial environment.

## Integration and ownership

Include `mulib-typeinfer-bidirectional.h`. Define
`MULIB_IMPL_TYPEINFER_BIDIRECTIONAL` and `MULIB_IMPL_TYPEINFER_CORE` in exactly
one translation unit each. The module uses C11 with C++ linkage guards and
requires no external libraries. See the [standalone C example](../examples/modules/typeinfer-bidirectional.c)
for an ascribed identity function applied to an integer.

Zero-initialize the type arena before first use and release it with
`mulib_typeinfer_types_free`. The kernel borrows the expression table and initial
bindings for the duration of a call; those inputs must not overlap the arena.
Type and expression IDs are one-based; expression children must have smaller
IDs than their parent. All binding, annotation, and expected type IDs must
belong to the same arena and identify a type present at the start of the call.
Only visited expression nodes are inspected. An empty table has no valid root.
The environment pointer may be `NULL` when its count is zero. Binding names are
arbitrary `size_t` values, including zero, and later entries shadow earlier
entries. Local bindings shadow both the initial environment and outer locals.

On success, synthesis stores an interned type ID at `out`, which must be
non-`NULL` and must not alias the inputs. Checking may also intern intermediate
types. On failure, `out`, the type count, and all pre-existing type IDs and
values are unchanged. Arena capacity can increase and borrowed node pointers
can become invalid even on failure. Use independent arenas for concurrent
calls, or synchronize access to a shared arena.

## Typing rules

Type equality is structural via the interned IDs. Type variables (`VAR`) are
rigid: different symbols are unequal. `TOP` and `BOTTOM` can occur in explicit
types but do not confer subtyping. The kernel does not unify, generalize, or
instantiate types, and `let` is nonrecursive.

| Expression | Synthesis | Checking against an expected type |
| --- | --- | --- |
| `UNIT`, `BOOL`, `INT` | The corresponding primitive type; literal payloads are ignored. | The expected type must be that primitive. |
| `VAR` | Look up the innermost binding for the name. | The binding's type must equal the expected type. |
| `LAMBDA` | The parameter needs a type annotation. Bind the parameter, synthesize the body, and form an arrow. | The expected type must be an arrow. Use its input type for the parameter and check the body against its output type. If present, the parameter annotation must match the input type. |
| `APPLY` | Synthesize the callee, require an arrow, and check the argument against the input type. The result is the arrow's output type. | Synthesize and compare. |
| `LET` | Synthesize the value in the outer scope, bind it by name, and synthesize the body. | Synthesize and bind the value the same way, then check the body against the expected type. |
| `IF` | Check the condition against `BOOL`. Synthesize both branches and require equal types. | Check the condition against `BOOL`, then check both branches against the expected type. |
| `PAIR` | Synthesize each component and form a product. | The expected type must be a product; check each component against its corresponding type. |
| `FIRST`, `SECOND` | Synthesize the operand, require a product, and select the corresponding component type. | Synthesize and compare. |
| `ANNOT` | Check the operand against the ascribed type and return that type. | Synthesize and compare. |

An unannotated lambda can therefore be passed directly as an argument when the
callee specifies an arrow type for that argument. If a position requires
synthesis, add a parameter type to the lambda or wrap it in an ascription giving
the whole function type. In particular, a `let` initializer always synthesizes.

## Statuses and bounds

| Status | Meaning |
| --- | --- |
| `MULIB_TYPEINFER_OK` | The requested rule succeeded. |
| `MULIB_TYPEINFER_INVALID` | Invalid arguments, a malformed visited expression, or an invalid type ID. |
| `MULIB_TYPEINFER_UNBOUND` | No binding for a visited variable. |
| `MULIB_TYPEINFER_NEEDS_ANNOTATION` | An unannotated lambda was encountered in a synthesis position. |
| `MULIB_TYPEINFER_MISMATCH` | A type differs from the required type or has the wrong shape. |
| `MULIB_TYPEINFER_LIMIT` | The depth, work, or arena capacity limit was exceeded. |
| `MULIB_TYPEINFER_OOM` | Type arena growth failed. |

The operation stops at the first error it encounters. Lexical lookup uses the
scopes on the stack and scans the initial environment from the end. There is no
expression cache: a shared node can refer to different bindings in different
visits. Recursion is limited to 128 levels
(`MULIB_TYPEINFER_BIDIRECTIONAL_MAX_DEPTH`), including the root. The per-call
budget is 32,768 work units (`MULIB_TYPEINFER_BIDIRECTIONAL_MAX_WORK`). The kernel
charges one unit per expression visit, initial binding validation, and binding
examined during lookup. Each interning request costs the current arena count
plus one, allowing for a full scan of the type table. A shallow shared
expression or a small expression using a large initial arena can reach the
limit. The only allocation is for type arena growth.

The [focused tests](../tests/test_typeinfer_bidirectional.c) cover the expression
rules, scoping, bounds, and preservation of the output and type count on errors.

<!-- manual-reference -->
## Source and build reference

[Manual index](index.md) · [Integration guide](integration.md)

| Resource | Location |
| --- | --- |
| Header | [`kernels/mulib-typeinfer-bidirectional.h`](../kernels/mulib-typeinfer-bidirectional.h) |
| Implementation switch | `MULIB_IMPL_TYPEINFER_BIDIRECTIONAL` |
| Repository-local includes | [mulib-typeinfer-core](mulib-typeinfer-core.md) |
| Complete example | [`examples/modules/typeinfer-bidirectional.c`](../examples/modules/typeinfer-bidirectional.c) |

The include list includes conditional and implementation-only includes;
it is not a minimal link recipe. Use the example (and any setup header it
includes) for a complete switch configuration. See the integration guide
for dependency placement and platform-specific linking.

Compile the example from the repository root on Linux:

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -UNDEBUG -Ikernels examples/modules/typeinfer-bidirectional.c -pthread -lm -ldl -o mulib-example
```
<!-- /manual-reference -->
