# SequentIR quantified terms

`sequentir/polymorphism.hpp` is a C++17 frontend to the higher-order
calculus. It checks explicitly typed System F with products, sums, unit
and existential packages. Terms may pass, capture, return, and store
quantified values, and type arguments can themselves be quantified
(impredicative instantiation). The API neither infers type arguments nor
implicitly generalizes `let`.

## Types and binding

```
A, B ::= u32 | bool | 1 | X | A → B | A × B | A + B
       | ∀X. A | ∃X. A
```

In the term judgment `Δ; Γ ⊢ e : A`, `Δ` contains in-scope type
variables and `Γ` contains lexically bound value variables. The two
namespaces are independent. Named binders shadow earlier names and
must be nonempty. References to an earlier value retain the type it had
where it was bound, including references to earlier type variables.
Type equality is structural up to renaming of bound variables; free
names must match. `free_type_variables`, `substitute` and `instantiate`
also operate on open types. Instantiation opens a single quantifier by
substituting for its binder, freshening inner binders when needed to
preserve the argument's free names. The checker separately checks the
well-formedness of each argument in its lexical context.

| Term | Typing rule |
|---|---|
| `λ(x : A). e` | `A` is well formed in `Δ`. Produces `A → B` if the body has type `B` with `x : A`. |
| `f e` | The function has type `A → B` and the argument has type `A`. Produces `B`. |
| `let x = e in d` | If `e : A`, check `d` with `x : A` and use the type of `d`. |
| `(e, d)` / `split` | Introduces `A × B` from `e : A` and `d : B`. Split checks its body with two distinct field names of those types. |
| `inl[B] e`, `inr[A] d` / `cases` | Introduce `A + B`. The opposite component must be a well-formed annotation. A case checks both branches with the matching payload binding and requires equal result types. |
| `()` / `if b then e else d` | Unit produces `1`. A conditional tests `bool` and requires both branches to have the same type. |
| `ΛX. e` | Check `e : A` with a fresh rigid type variable `X`; produces `∀X. A`. |
| `e[B]` | If `e : ∀X. A` and `B` is well formed in `Δ`, produces `A[B/X]`. |
| `pack [B, e] as ∃X. A` | The package annotation and `B` are well formed in `Δ`. The payload has type `A[B/X]`; produces `∃X. A`. |
| `unpack [X, x] = e in d` | If `e : ∃Y. A`, check `d : R` with a fresh rigid `X` and `x : A[X/Y]`. The result `R` may not contain `X` free. |
| Scalar literals / primitives | Literals produce `u32` or `bool`. An operation requires operands already known to be scalars and the core calculus checks its signature. |

`check` starts with empty contexts and returns the inferred type. It
checks the abstraction body once with an opaque variable, including
code that might never execute. For instance `ΛX. λ(x : X). add(x, 1)`
is rejected, even when every use happens to instantiate `X` with `u32`.
An unpack likewise cannot use the package's hidden representation as a
specific scalar, and a closure whose **type** mentions that witness
cannot escape. A closure with a witness-independent type can retain the
payload internally, and a witness can be hidden again in another package.
These restrictions are derived before elaboration. There is no typecase,
cast, or scalar operation at an abstract type.

## Execution and relation to the core

`elaborate` takes a closed term whose result type consists of scalars, unit,
products or sums of first-order components, and returns a verified
`calculus::Program` in the structured discipline. Functions and quantified
values can occur anywhere inside the observation. `evaluate` uses the
calculus's call-by-value machine to run the elaboration and returns its
`calculus::Result`. As in the core API, a compound result exposes its type
(and a top-level sum's tag); use source eliminators to observe its contents.

Elaboration reduces higher-order introduction/elimination pairs in lexical
environments. Lambda and type-lambda create closures; the latter's body is
delayed until type application. A `pack` evaluates its payload and an
`unpack` binds that payload. Witnesses and type arguments affect checking
only. This erasure is possible because the language has no operation whose
behavior depends on an abstract type. Products and sums retain their
components or selected tag as elaboration values.

Pure scalar work remains in the core. In particular:

- The elaborator sequences a primitive by a cut to a fresh `μ̃` binder;
  operands are processed left to right and uses of the same scalar binding
  refer to that one result.
- A residual boolean test becomes a core `branch`. The remainder of the
  observation is elaborated under each alternative, so an intermediate
  value does not need a common core representation when, for example,
  the two alternatives select existential packages with different
  witnesses. Only the selected commands run in the core.
- The final continuation materializes first-order values with core
  constructors and cuts to `halt` at the declared result type.

Each residual scalar reference is introduced by an enclosing core cut.
Every alternative ends at the same first-order result type. The core
verifier checks those lexical and type invariants before execution. An
optional `TypeOracle` (including `TypusOracle`) receives the usual residual
scalar cut and primitive judgments. Quantifier judgments are local to the
frontend. Scalar leaves use the existing Firestone-backed SequentIR types;
the logical binders impose no storage layout.

This elaboration targets finite closed observations. Residual branches can
duplicate their continuation and System F normalization can be expensive.
The checker and standalone type operations limit depth to 512 and visits
to one million per call; elaboration has its own limit of 512 live visits and
100,000 visits total. The core enforces its own verification bounds, and
`evaluate` fuel measures core machine transitions.

## Example

```cpp
#include "sequentir/polymorphism.hpp"

namespace poly = sequentir::polymorphism;

auto a = poly::Type::variable("A");
auto id = poly::type_lambda("A", poly::lambda("x", a, poly::variable("x")));
auto use = poly::let("id", id,
    poly::branch(
        poly::apply(poly::type_apply(poly::variable("id"),
            poly::Type(sequentir::Type::parse("bool"))), poly::boolean(true)),
        poly::apply(poly::type_apply(poly::variable("id"), poly::Type{}), poly::u32(42)),
        poly::u32(0)));
auto answer = poly::evaluate(use); // u32 42
```

Products and sums support finite algebraic data directly. Recursive data can
be represented via polymorphic folds, for example a Church list of elements
`E` has type `∀R. (E → R → R) → R → R`; the regression tests evaluate one
such list at two fold result types. There are no native recursive types,
general recursion, resource-qualified types, classical control, or
changes to the v1 text format and its ABI.
