# Type inference core

[Type inference family](mulib-typeinfer.md) · [Runnable example](../examples/modules/typeinfer-core.c)

`mulib-typeinfer-core.h` provides interned structural types and a shared
expression representation for the inference kernels. Define
`MULIB_IMPL_TYPEINFER_CORE` in one C11 translation unit. There are no external
dependencies beyond the C library.

## Types and ownership

Start with a zero-initialized `mulib_typeinfer_types_t`. Intern unit, Boolean,
integer, type variable, arrow, product, top, or bottom nodes with
`mulib_typeinfer_type_make`. A variable takes a caller-selected `size_t` symbol
(including zero) and a zero second operand. Arrows take the parameter and result
type IDs. Products take the first and second component type IDs. Every other
kind takes two zero operands. Composite operands must already exist in the
same arena, so the resulting graph is acyclic.

Type IDs are one-based, canonical within their arena, and stable as it grows.
`mulib_typeinfer_type_get` returns a borrowed pointer; copy the node if needed
across a call that can grow the arena. `mulib_typeinfer_types_free` releases all
storage and resets the arena; it accepts NULL. Do not copy the arena by value
or mutate its storage directly. Concurrent readers require that no other
thread change or release the arena.

Interning searches existing nodes linearly and grows the array geometrically
when necessary. `INVALID`, `LIMIT`, and `OOM` report invalid inputs, an
unrepresentable capacity, and allocation failure. On error, the arena and
output ID are unchanged. Output storage must not alias the arena.

## Expressions and bindings

An expression is a borrowed array of `mulib_typeinfer_expr_t`; IDs are array
indices plus one. Place each child before its parent. Expressions can share
children, but lexical scope is provided by each occurrence in the enclosing
expression.

| Expression | `a` | `b` | `c` |
|---|---|---|---|
| Unit, Boolean, integer | ignored | ignored | ignored |
| Variable | name | | |
| Lambda | parameter name | body ID | optional parameter type ID (zero if absent) |
| Application | callee ID | argument ID | |
| Let | binding name | value ID | body ID |
| If | condition ID | then ID | else ID |
| Pair | first ID | second ID | |
| First, second | pair ID | | |
| Ascription | expression ID | type ID | |

Empty fields are ignored. Names are `size_t` values, including zero. For
external lexical bindings, later entries shadow earlier entries with the same
name. `mulib_typeinfer_expr_get` checks the indicated node's kind and local
operand shape. It returns NULL for an empty array, invalid ID, or bad shape.
It does not visit children or validate arena-specific annotation IDs; the
algorithm using the expression performs those lookups.

The [core regression test](../tests/test_typeinfer_core.c) covers interning,
arena growth, invalid IDs and operands, and expression shape checks.

<!-- manual-reference -->
## Source and build reference

[Manual index](index.md) · [Integration guide](integration.md)

| Resource | Location |
| --- | --- |
| Header | [`kernels/mulib-typeinfer-core.h`](../kernels/mulib-typeinfer-core.h) |
| Implementation switch | `MULIB_IMPL_TYPEINFER_CORE` |
| Repository-local includes | None |
| Complete example | [`examples/modules/typeinfer-core.c`](../examples/modules/typeinfer-core.c) |

The include list includes conditional and implementation-only includes;
it is not a minimal link recipe. Use the example (and any setup header it
includes) for a complete switch configuration. See the integration guide
for dependency placement and platform-specific linking.

Compile the example from the repository root on Linux:

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -UNDEBUG -Ikernels examples/modules/typeinfer-core.c -pthread -lm -ldl -o mulib-example
```
<!-- /manual-reference -->
