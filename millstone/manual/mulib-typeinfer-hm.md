# MuLIB rank-1 Hindley–Milner inference

[Expression and type representation](mulib-typeinfer-core.md) ·
[Runnable example](../examples/modules/typeinfer-hm.c) ·
[Focused tests](../tests/test_typeinfer_hm.c)

`mulib_typeinfer_hm_infer(types, nodes, count, root, limits, out)` infers the
principal type of a closed expression. `root` and all expression child IDs are
one-based; each child must precede its parent. Only nodes reached during
inference are inspected. Identifiers are arbitrary `size_t` names, including
zero. An expression node shared by multiple parents is a separate occurrence
under each parent's lexical scope.

## Supported expressions and types

- Unit, Boolean, and integer literals have types `Unit`, `Bool`, and `Int`.
  Literal payloads are ignored.
- Lambda parameters are monomorphic; a parameter type annotation is optional.
  Application requires an arrow type and unifies its input with the argument.
- A `let` checks its value in the outer scope, generalizes variables that are
  free in the value type but not in the outer scope, and binds the resulting
  scheme in its body. Each reference instantiates the quantified variables
  freshly. Inner bindings shadow outer ones.
- A conditional requires a `Bool` condition and unifies the types of its two
  branches. Pair construction yields a product; `FIRST` and `SECOND` require
  a product and return the respective component type.
- A lambda parameter annotation or expression ascription must name a monotype
  in the same type arena, built from `Unit`, `Bool`, `Int`, `VAR`, arrows, and
  products. A `VAR` in an annotation is a flexible variable local to that
  annotation occurrence. Repeated symbols within that monotype name the same
  variable; separate occurrences get independent variables even when they use
  the same arena ID.

The kernel has no external bindings, recursive `let`, subtyping, coercions,
or syntax for explicit or higher-rank quantification. `TOP` and `BOTTOM`
are invalid in annotations.

## Ownership and output

Pass a zero-initialized or already initialized `mulib_typeinfer_types_t`.
The call borrows the expression array and limits and frees its inference
state before returning. `out` must point to separate writable storage. A
successful call interns the resulting type in `types` and writes its ID
to `*out`. The arena is reusable; release it with `mulib_typeinfer_types_free`.

All `VAR` symbols in a result are implicitly universally quantified at the
root. Numbering starts at zero and follows the first occurrence of each
variable in a left-to-right traversal of the solved type. For example,
`\x. x` yields `VAR(0) -> VAR(0)`. The scope of this implicit quantification is
the result type, so the same symbol in two independently inferred roots does
not bind the roots together.

On failure, `*out` and the arena's type count are unchanged. Existing type IDs
keep their meanings. Arena capacity may have grown during result interning,
even on failure, so obtain fresh node pointers after the call. Serialize
concurrent use of the same arena.

## Bounds and status codes

Pass `NULL` for default limits, or set `mulib_typeinfer_hm_limits_t` members
independently (`0` selects the default for that member). `max_work` defaults
to 1,000,000 work units. Expression and type visits, scope lookup, variable
links, scratch nodes, and type lookups consume work; each result interning
step also charges the current arena count for its linear lookup. Shared
expression DAGs can have exponentially many occurrences, so the work bound
applies even when `count` is small. `max_depth` bounds each recursive expression
or type walk, counting its root as depth 1. It defaults to 128 and cannot exceed
256.

| Status | Meaning |
| --- | --- |
| `MULIB_TYPEINFER_OK` | A principal type was interned and its ID written. |
| `MULIB_TYPEINFER_INVALID` | Missing or malformed input, invalid annotation, or an out-of-range depth option. |
| `MULIB_TYPEINFER_LIMIT` | Work, depth, or storage capacity limit reached. |
| `MULIB_TYPEINFER_OOM` | Allocation failed. |
| `MULIB_TYPEINFER_UNBOUND` | An identifier has no enclosing lexical binding. |
| `MULIB_TYPEINFER_MISMATCH` | Unification encountered incompatible type constructors. |
| `MULIB_TYPEINFER_OCCURS` | Unification would make a variable contain itself. |

## Integration

Define `MULIB_IMPL_TYPEINFER_HM` and the dependency switch
`MULIB_IMPL_TYPEINFER_CORE` once each, as in the example. There are no external
library dependencies.

<!-- manual-reference -->
## Source and build reference

[Manual index](index.md) · [Integration guide](integration.md)

| Resource | Location |
| --- | --- |
| Header | [`kernels/mulib-typeinfer-hm.h`](../kernels/mulib-typeinfer-hm.h) |
| Implementation switch | `MULIB_IMPL_TYPEINFER_HM` |
| Repository-local includes | [mulib-typeinfer-core](mulib-typeinfer-core.md) |
| Complete example | [`examples/modules/typeinfer-hm.c`](../examples/modules/typeinfer-hm.c) |

The include list includes conditional and implementation-only includes;
it is not a minimal link recipe. Use the example (and any setup header it
includes) for a complete switch configuration. See the integration guide
for dependency placement and platform-specific linking.

Compile the example from the repository root on Linux:

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -UNDEBUG -Ikernels examples/modules/typeinfer-hm.c -pthread -lm -ldl -o mulib-example
```
<!-- /manual-reference -->
