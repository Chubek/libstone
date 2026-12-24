# SequentIR higher-order calculus

The C++17 API in `sequentir/calculus.hpp` builds and checks typed, immutable
producers, consumers, and commands. A command is a cut `⟨p | k⟩`. A program
specifies a closed initial command, an answer type `R`, and a typing discipline.
There is an implicit answer destination `halt : R`. The scalar v1 file format
and its backends are separate entry points.

## Syntax and typing

`S` is a v1 scalar type (`u32`, `bool`, or either with `aff:` or `lin:`).
Logical types are structural:

```
A, B ::= S | 1 | A → B | A × B | A + B
      | I | A ⊗ B | A ⊕ B | A & B | A ⊸ B | !A

p ::= x | word | bool | λ(x : A).p | μ(a : A).c
    | () | (p, p) | inl[B](p) | inr[A](p) | op[S](p, ...)
k ::= a | halt[A] | p · k | μ̃(x : A).c
    | split(x : A, y : B).c
    | case { inl(x : A) ⇒ c; inr(y : B) ⇒ c }
    | discard-unit.c | if { true ⇒ c; false ⇒ c }
c ::= ⟨p | k⟩
```

The term forms for the linear connectives are listed below.

Producer judgments are `Γ ; Δ ⊢ p : A`, consumer judgments are
`Γ ; Δ ⊢ k consumes A`, and command judgments are `Γ ; Δ ⊢ c`. All three
judgments are relative to the program answer type `R`. `Γ` contains variables
and `Δ` contains covariables. A binding is lexical and shadows an earlier
binding with the same name in its own namespace. A name must be nonempty;
simultaneous product binders must have distinct names. Variable and
covariable references carry type annotations that must equal their lexical
bindings. There is no subtyping, type-variable inference, or implicit
coercion. `type_of` returns the syntactic type of a producer or consumer;
`verify` checks the derivation.

| Form | Judgment and premises |
|---|---|
| `x`, `a` | Look up `x : A` in `Γ`, or `a : A` in `Δ`. A variable produces `A`; a covariable consumes it. |
| `⟨p \| k⟩` | `p` produces `A` and `k` consumes `A`. |
| `halt[A]` | Consumes `R`; requires `A = R`. |
| `λ(x : A).p` | Produces `A → B` if `p` produces `B` with `x : A`. |
| `p · k` | Consumes `A → B` if `p` produces `A` and `k` consumes `B`. |
| `μ(a : A).c` | Produces `A` if `c` checks with `a : A`. |
| `μ̃(x : A).c` | Consumes `A` if `c` checks with `x : A`. |
| `()` / `discard-unit.c` | Produces / consumes `1`. The consumer's body must check. |
| `(p, q)` | Produces `A × B` when `p : A` and `q : B`. |
| `split(x : A, y : B).c` | Consumes `A × B` if `c` checks with both bindings. |
| `inl[B](p)` / `inr[A](p)` | Produces `A + B` from a producer of `A` / `B`, respectively. |
| `case { inl(x : A) ⇒ c; inr(y : B) ⇒ d }` | Consumes `A + B` if `c` checks with `x : A` and `d` checks with `y : B`. |
| `if { true ⇒ c; false ⇒ d }` | Consumes `bool`; both command bodies must check. |
| Literals / `op[S]` | Literals produce unqualified `u32` or `bool`. Primitive judgments follow the v1 signatures below. |

### Disciplines and resource judgments

**Classical** admits unrestricted types and unrestricted use of in-scope
covariables and `halt`, including references from a lambda body. Selecting
CBV or CBN resolves the critical pair between `μ` and `μ̃` differently.

**Structured** permits only local returns. The root destination is `halt`.
In a `μ` body, its own covariable is the only destination that can be named,
until a nested `μ` installs a new destination. A lambda body starts with no
named destination; a `μ` inside it can install one. Thus `μ` in this
discipline sequences a local computation. Checking `μ`'s body does not change
the enclosing destination. The restriction applies even to code that may not
be evaluated.

The structured discipline additionally permits qualified scalars and the
explicit linear connectives. A program whose annotations contain any such
type (including inside an ordinary arrow) must run under CBV. The ordinary
unit and arrow are unrestricted. An ordinary product or sum takes the stronger
usage of its components, in the order `unrestricted < affine < linear`.
A sum's usage is independent of its tag. An ordinary lambda cannot refer
to an outer variable with affine or linear usage; its own parameter and
variables bound within its body can have either usage.

To check a resource judgment, start each newly bound variable unused:

- Unrestricted references do not change the context. A qualified reference
  requires its binding to be unused and marks it used. On leaving a binder,
  a linear binding must be used; an affine one may remain unused.
- Thread the context through cut producer then consumer, application argument
  then result consumer, and pair fields or primitive operands left to right.
  An injection checks only its payload. The body of a local `μ` threads the
  updated context back to the enclosing judgment.
- In `case` and `if`, check both alternatives from the same incoming context.
  Remove each branch's local binders on exit. Surviving linear bindings must
  have identical usage in the two alternatives; for affine bindings take the
  union of the two used sets. This enforces the resource rules without
  depending on correlations between separate branches.

For example, `⟨acquire[lin:u32](42) | μ̃(x : lin:u32).
⟨release[u32](x) | halt[u32]⟩⟩` returns `42` under structured CBV. Dropping
or reusing `x` cannot be derived. Sending a qualified producer to a
same-typed destination transfers the token, including when that destination
is `halt`; the calculus does not track copies of the resulting host value.

### Explicit linear connectives

The following rules give an intuitionistic linear fragment within the
structured calculus. `I`, `⊗`, `⊕`, `&`, and `⊸` are distinct from the ordinary
connectives and always have linear outer usage, even on unrestricted components.
`!A` has unrestricted outer usage for every payload type `A`.
For elimination rules that take a result consumer, the selected or produced
value becomes that consumer's input.

| Type | Introduction | Elimination |
|---|---|---|
| `I` (`tensor_unit`) | `tensor_unit()` introduces the multiplicative unit with no resource references. | `discard_tensor_unit(c)` consumes exactly one unit, then enters `c` with the remaining context. |
| `A ⊗ B` (`tensor`) | `tensor(p, q)` evaluates `p : A` and `q : B` in sequence. Their qualified contexts must be disjoint. | `split_tensor(x : A, y : B, c)` binds both components in `c`. Each binding follows its component's usage. |
| `A ⊕ B` (`plus`) | `plus_left(p, B)` and `plus_right(A, q)` evaluate only the given payload. | `plus_cases(x : A, c, y : B, d)` checks both bodies from the same incoming context, using the sum/branch rule above. It enters only the tagged body with its payload binding. |
| `A & B` (`with`) | `with(p, q)` delays both producers. Check both from the same incoming context: each must use the same outer linear bindings, and the used affine bindings are merged conservatively. | `project_left(k, B)` and `project_right(A, k)` consume the choice and evaluate only the requested producer for `k`. |
| `A ⊸ B` (`linear_arrow`) | `linear_lambda(x : A, p)` delays `p : B` and may capture affine and linear variables. Its parameter follows the usage of `A`. | `linear_apply(q, k)` evaluates `q : A` and calls the function once, with its result going to `k`. |
| `!A` (`bang`) | `promote(p)` delays `p : A`. The body may refer only to unrestricted outer variables; bindings made inside the box follow their own usage. | `derelict(k)` evaluates the box's body for `k`. A variable bound at `!A` may be weakened or contracted, and each dereliction evaluates the body independently. |

Tensor, plus, and application use the same sequential or alternative context
rules as their ordinary counterparts. A linear function consumes its captures
when it is introduced, transferring them into the function value. A `with`
transfers the shared context into the choice, so executing one projection is
enough to use every captured linear variable. Neither delayed body can enter
an enclosing covariable or `halt`: only a `μ` installed within that body
introduces a named return destination. This restriction also applies to a
promoted body, so repeating it cannot re-enter a continuation from the
box's definition. For example, `promote(acquire[lin:u32](42))` may be
derelicted twice to produce two fresh tokens; `promote(x)` with
`x : lin:u32` is rejected. This is a mixed system: unqualified scalars and
ordinary unrestricted values still admit weakening and contraction without `!`.

## Closure machine

The machine alternates between entering a command, demanding a producer at
a continuation, delivering a value to a continuation, and halting. A source
closure records the immutable source expression and its lexical environment.
Variable bindings hold value cells or producer suspensions; covariable
bindings hold continuations. A continuation is a consumer closure or a
typed internal frame. Looking up a covariable in a consumer position yields
the saved continuation before applying the strategy rules. Binding extends
the originating environment, so stepping requires neither textual
substitution nor name generation and cannot capture free names accidentally.

Enter `⟨p | k⟩` by closing both sides in the command environment and demanding
`p` at the resolved `k`. For a demand:

- **CBV:** demand the producer first. `μ(a).c` binds `a` to the current
  continuation and enters `c`, even if that continuation is a `μ̃`.
  A `μ̃(x).c` receives a value and binds it to `x`. Products evaluate their
  left field and then the right; injections evaluate their payload. After a
  function is delivered to `q · k`, evaluate `q` before entering its body.
- **CBN:** a `μ̃(x).c` first binds a suspension of the whole producer and
  enters `c` without demanding it, even when it is a `μ`. Otherwise a
  demanded `μ` captures the continuation as above. Demand of a suspended
  variable replays the producer in its saved environment. A lambda receives
  a suspended argument; products and injections hold suspended fields.
- **Need:** uses the CBN order in unqualified structured programs. Binding
  allocates a shareable cell. A suspended variable demand marks the cell busy
  and evaluates the producer to a value at an update frame. Delivery to that
  frame caches the value and forwards it to the original continuation.
  Later demands return that cached value. A split or case binds existing field
  cells, so demanding a field of a shared constructor also shares the result.
  The local-return restriction keeps a suspended computation from escaping
  its update frame or exposing that frame to a later invocation. Classical
  control under call-by-need has no semantics in this API.

Lambda bodies run in the lambda's environment extended by the parameter.
Product and tensor elimination bind both fields in the split body's consumer
environment; sum and plus elimination bind only the selected payload in the
selected branch. A boolean selects one command. Discarding either unit enters
its command. `with` and `promote` produce closures immediately: a projection
or dereliction evaluates the relevant body in the producer's environment with
the result consumer closed in the eliminator's environment. A promoted body
is re-evaluated, including when its result is linear; it never shares a
memoized linear value. All primitives demand their operands strictly from
left to right. `halt` delivers a scalar or the weak head of a compound value.
The host `Result` gives the type, scalar bits for a scalar (boolean `0` or
`1`), and the side for a sum or plus. To inspect or apply compound values,
compose their consumers within the calculus.

Every runtime continuation has an input type. For example, an application
frame accepts `A` while the function body produces `B` for the saved result
continuation, a product frame accepts its next field's type, and an update
frame accepts its cell's type. The verifier establishes the lexical types.
The machine checks the equality of focused producer/value and continuation
types as it installs each demand or delivery. Beta binding, `μ`/`μ̃`,
constructor elimination and frame updates use the same types as those
premises, so stepping changes the focused cut type as work is decomposed while
preserving the type `R` of any answer. In particular, a projection changes the
focused type from `A & B` to the selected `A` or `B`; dereliction changes `!A`
to `A`. Structured branch selection follows a single resource derivation.
`Machine::current_cut_type()` exposes the focused type while stepping.

One unit of fuel is one call to `Machine::step()` on a non-halted state,
including command entry, administrative frame transitions, and delivery to
`halt`. `evaluate` throws `sequentir::Error` when the budget is exhausted.
Verification runs before execution, and has independent limits of 512 live
recursive visits and one million total visits through terms and types,
counting repeated occurrences of shared syntax. `Machine` can be stepped
manually without fuel. Its arenas retain closures, continuation frames, and
cells until destruction. `thunk_evaluations` counts demands of suspended
bindings; `memo_hits` counts demands of cached bindings under need.

## Relationship to scalar v1

The calculus uses `sequentir::Type`'s Firestone-backed storage and qualifier
checks for scalar leaves. Pure primitive semantics match v1: `copy` preserves
type; `acquire` qualifies a scalar; `release` unqualifies it with the same
payload. `add`, `sub`, `mul`, `and`, `or`, `xor`, `shl`, and `shr` accept two
unqualified `u32`s and produce `u32`, with wrapping arithmetic and a masked
shift amount. `eq`, `ne`, `lt`, `le`, `gt`, and `ge` operate on unqualified
`u32`s and produce `bool`. Qualified primitives model token transfer in the
calculus, with no external resource operation.

The structured CBV encoding of a scalar, straight-line join uses
`⟨op[S](args) | μ̃(x : S).rest⟩` for each v1 cut and `⟨p | halt[R]⟩`
for a return. A conditional can use `branch` with independently scoped
commands. The optional scalar `TypeOracle` receives `compatible` for
well-typed scalar cuts and `primitive` for well-typed scalar primitives;
the existing `TypusOracle` and `SequentIR.typ` can answer those goals.
Logical type and resource-context derivations are checked by the C++ verifier.

The explicit linear connectives have no v1 serialization or backend lowering.
The fragment does not include additive units, multiplicative par, the dual
exponential `?`, or unrestricted control over linear resources. The core
calculus has no text/ASDL syntax, foreign calls, or recursive definitions.
