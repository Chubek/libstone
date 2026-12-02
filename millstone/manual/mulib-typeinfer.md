# Type inference, analysis, and synthesis

[Runnable example](../examples/modules/typeinfer.c)

Include `mulib-typeinfer.h` to access the family, or include one of the
individual headers. All kernels use ISO C11 and the C standard library.
The umbrella's `MULIB_IMPL_TYPEINFER` switch emits
`mulib_typeinfer_status_string`, which returns a static description of a status.
Define each selected algorithm's own switch, and its dependencies' switches,
exactly once in the program, before including their headers.

| Use case | Module | Implementation switch |
|---|---|---|
| Build and share types and expression DAGs | [Core](mulib-typeinfer-core.md) | `MULIB_IMPL_TYPEINFER_CORE` |
| Infer principal rank-1 types with let-polymorphism | [Hindley–Milner](mulib-typeinfer-hm.md) | `MULIB_IMPL_TYPEINFER_HM` |
| Check against an expected type or synthesize the type of an annotated expression | [Bidirectional typing](mulib-typeinfer-bidirectional.md) | `MULIB_IMPL_TYPEINFER_BIDIRECTIONAL` |
| Solve first-order type equality constraints | [Unification](mulib-typeinfer-unify.md) | `MULIB_IMPL_TYPEINFER_UNIFY` |
| Compare structural types and find joins and meets | [Subtyping](mulib-typeinfer-subtype.md) | `MULIB_IMPL_TYPEINFER_SUBTYPE` |
| Track possible runtime tags through branches and loops | [Flow-sensitive analysis](mulib-typeinfer-flow.md) | `MULIB_IMPL_TYPEINFER_FLOW` |
| Search for an expression with a given type | [Type inhabitation](mulib-typeinfer-inhabit.md) | `MULIB_IMPL_TYPEINFER_INHABIT` |

The shared arena gives structural types stable IDs. The algorithms give
type-variable nodes different meanings: unification can substitute them,
Hindley–Milner can infer them, and structural subtyping treats them as rigid.
Use each algorithm's documented profile when passing types between kernels.
For example, inhabitation produces expression nodes that can be passed
directly to the bidirectional checker with the same type arena and bindings.
Flow analysis takes a control-flow graph and works in its own finite tag domain.

The [integration regression](../tests/test_typeinfer.c) checks one synthesized
projection function with both expression typing kernels and specializes its
principal type with the equality solver.

<!-- manual-reference -->
## Source and build reference

[Manual index](index.md) · [Integration guide](integration.md)

| Resource | Location |
| --- | --- |
| Header | [`kernels/mulib-typeinfer.h`](../kernels/mulib-typeinfer.h) |
| Implementation switch | `MULIB_IMPL_TYPEINFER` |
| Repository-local includes | [mulib-typeinfer-bidirectional](mulib-typeinfer-bidirectional.md), [mulib-typeinfer-core](mulib-typeinfer-core.md), [mulib-typeinfer-flow](mulib-typeinfer-flow.md), [mulib-typeinfer-hm](mulib-typeinfer-hm.md), [mulib-typeinfer-inhabit](mulib-typeinfer-inhabit.md), [mulib-typeinfer-subtype](mulib-typeinfer-subtype.md), [mulib-typeinfer-unify](mulib-typeinfer-unify.md) |
| Complete example | [`examples/modules/typeinfer.c`](../examples/modules/typeinfer.c) |

The include list includes conditional and implementation-only includes;
it is not a minimal link recipe. Use the example (and any setup header it
includes) for a complete switch configuration. See the integration guide
for dependency placement and platform-specific linking.

Compile the example from the repository root on Linux:

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -UNDEBUG -Ikernels examples/modules/typeinfer.c -pthread -lm -ldl -o mulib-example
```
<!-- /manual-reference -->
