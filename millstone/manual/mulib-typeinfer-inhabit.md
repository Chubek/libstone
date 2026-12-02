# mulib-typeinfer-inhabit — type-directed term synthesis

[Manuals](README.md) · [Library index](index.md)

`mulib_typeinfer_inhabit` searches for a simply typed lambda-calculus
expression of a given type. The result uses the shared
[type and expression representation](mulib-typeinfer-core.md), so it can be
passed directly to the [bidirectional checker](mulib-typeinfer-bidirectional.md)
with the same arena, goal, and context. The search module has no checker
dependency.

## Integration and ownership

Use C11 or C++ with C linkage. In one implementation translation unit define
`MULIB_IMPL_TYPEINFER_INHABIT` and `MULIB_IMPL_TYPEINFER_CORE` before including
`mulib-typeinfer-inhabit.h`. The implementations may instead be placed in
separate translation units. Allocation uses the C standard library.

```c
mulib_typeinfer_status_t mulib_typeinfer_inhabit(
    const mulib_typeinfer_types_t *types, mulib_typeinfer_type_id_t goal,
    const mulib_typeinfer_binding_t *context, size_t context_count,
    size_t max_depth, size_t max_steps, mulib_typeinfer_expr_t **out_nodes,
    size_t *out_count);
```

Construct `goal` and all context types in the same live, interned core arena.
Initialize the caller-owned arena to zero before constructing types; this call
never changes it. Context entries are in lexical order, outermost first,
and later entries shadow earlier entries with the same name. An empty context
can be passed as `NULL, 0`. The arena and context are borrowed for the call;
keep them immutable during the search. Independent calls have no shared search
state.

Both output pointers are required and must point to separate writable objects
that do not overlap the inputs. On success, the caller owns the returned
array and releases it with `free`. The root is `*out_count`, also the
one-based ID of the last node. Children always precede their parents and all
returned nodes belong to the result. Lambda parameter annotations refer back
to the input arena; retain it and the corresponding context for later type
checking. The function does not release an earlier result when the same output
variables are reused.

## Search profile

* The primitive introduction forms are unit, false, and integer zero (all
  literal operands are zero). Arrows introduce lambdas with parameter type
  annotations. Products introduce pairs, first component before second.
* Elimination starts from a visible variable and can apply a function to a
  synthesized argument or project either field of a product. These operations
  can be composed, for example to apply a function obtained from a projection.
* Types are compared by exact interned ID. Type-variable symbols, top, and
  bottom act as rigid atoms. There is no unification, polymorphism, subtyping,
  top introduction, or bottom elimination. The result does not use `let`,
  conditionals, or standalone annotations.

The search tries introductions first, followed by local variables innermost
first and then visible input bindings newest first. For a product in an
elimination path, the first projection is tried before the second. New binder
names start at zero (or just after the innermost binder's name) and advance
until unused in the active context. The search returns the first successful
term; it does not rank terms by size. Repeated goals with the same local
assumption types on one proof branch are pruned. Duplicate assumptions confer
no additional proving power, and a cycle alone, such as a sole `A → A`
binding when trying to inhabit `A`, is not a proof.

## Results and bounds

| Status | Meaning |
| --- | --- |
| `MULIB_TYPEINFER_OK` | A term was found; both outputs are written. |
| `MULIB_TYPEINFER_NO_SOLUTION` | All alternatives in this profile were ruled out, including cyclic branches. |
| `MULIB_TYPEINFER_LIMIT` | A budget prevented the search from finishing, or the result exceeded the representable array size. This does not decide whether a term exists. |
| `MULIB_TYPEINFER_INVALID` | A required pointer, arena, or inspected type ID was invalid. A budget can stop the call before it inspects all context entries. |
| `MULIB_TYPEINFER_OOM` | An allocation failed. |

Every status other than `OK` leaves both outputs unchanged. Both budgets must
be nonzero to search:

* `max_depth` bounds nested search levels and is capped at 128. A literal or
  bare variable can be emitted at depth one. Descending into a lambda body or
  a pair component consumes one level. Each application or projection along
  a path from a variable consumes one level; any required application
  arguments are searched with the depth left at the end of that path. This
  bounds term height but can exclude some terms of that height. When one
  alternative exceeds the depth bound, another alternative can still succeed.
* `max_steps` is shared across the call, including failed alternatives.
  Each goal visit, ancestor goal comparison, elimination visit, context
  validation or name comparison, local binder comparison, and attempted node
  emission consumes one step. The search can take exponential work in the
  type and context without this budget. Live recursion is bounded by the
  depth budget; temporary expression storage grows with the largest trial
  reached and is released on failure. The number of emitted nodes is also
  bounded by `max_steps`.

The [standalone example](../examples/modules/typeinfer-inhabit.c) synthesizes
the identity function on a rigid atom. Build and run it from the repository root:

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -Ikernels \
  examples/modules/typeinfer-inhabit.c -o typeinfer-inhabit
./typeinfer-inhabit
```

The [focused tests](../tests/test_typeinfer_inhabit.c) cover both kinds of
introduction and elimination, literals, fresh names and shadowing, cycle
pruning, result ownership, budget boundaries, and allocation failures.

<!-- manual-reference -->
## Source and build reference

[Manual index](index.md) · [Integration guide](integration.md)

| Resource | Location |
| --- | --- |
| Header | [`kernels/mulib-typeinfer-inhabit.h`](../kernels/mulib-typeinfer-inhabit.h) |
| Implementation switch | `MULIB_IMPL_TYPEINFER_INHABIT` |
| Repository-local includes | [mulib-typeinfer-core](mulib-typeinfer-core.md) |
| Complete example | [`examples/modules/typeinfer-inhabit.c`](../examples/modules/typeinfer-inhabit.c) |

The include list includes conditional and implementation-only includes;
it is not a minimal link recipe. Use the example (and any setup header it
includes) for a complete switch configuration. See the integration guide
for dependency placement and platform-specific linking.

Compile the example from the repository root on Linux:

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -UNDEBUG -Ikernels examples/modules/typeinfer-inhabit.c -pthread -lm -ldl -o mulib-example
```
<!-- /manual-reference -->
