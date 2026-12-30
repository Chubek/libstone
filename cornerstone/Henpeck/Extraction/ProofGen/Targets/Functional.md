# Functional source targets

The verified ProofGen IR can be rendered by
`emit_functional(program, target[, limits])`, where the target is one of
`ocaml`, `sml`, `scheme`, or `haskell`. This is a deterministic structured
emitter, not substitution into arbitrary user-provided source fragments.
IR identifiers are mapped to generated ordinal and scope-local identifiers
rather than interpolated as language tokens.

| Target | Nat, Int and BV64 | External requirements |
|--------|--------------------|-----------------------|
| OCaml | Zarith `Z.t` | `ocamlc -I +zarith zarith.cma` |
| Standard ML | Basis `IntInf.int` | SML system with `IntInf` bit operations; tested Poly/ML |
| Scheme | Exact integers | R7RS with arbitrary-precision exact integers; tested Guile |
| Haskell | `Integer` | GHC and `base`, including `Data.Bits` |

## Calling generated code

The generated source includes its arithmetic and recursion helpers under the
`pg_` (Scheme: `pg-`) prefix. It does not need Henpeck at runtime. The caller
supplies the application, including any input or output. The public function
is `proofgen_entry`:

| Target | Calling from a client alongside the registry artifact |
|--------|-----------------------------------------------------|
| OCaml | `Program.proofgen_entry`; build with `ocamlc -I +zarith zarith.cma program.ml client.ml -o client` |
| Standard ML | `use "program.sml";` then `proofgen_entry`; execute with `poly --script client.sml` |
| Scheme | Place the client's R7RS imports before the emitted `program.scm` and its calls after that source; run with `guile --r7rs -s client.scm` |
| Haskell | `import ProofGen`; build with `ghc Main.hs Program.hs -o client`. If relying on module discovery rather than passing the source explicitly, name it `ProofGen.hs`. |

OCaml, SML and Haskell use curried functions; a nullary function takes `()`.
Scheme uses one procedure argument per IR argument, including zero arguments.
Scheme Unit is `'()`. OCaml/SML/Haskell pairs are native tuples; Scheme pairs
are cons cells. Constructors in the typed languages are
`PGC_<datatype ordinal>_<constructor ordinal>`; fields are positional. Haskell
constructors take curried fields; OCaml and SML constructors use tuple syntax
for multiple fields. Scheme constructors are vectors with the global
constructor ordinal at index zero and fields in declaration order. All
ordinals are zero-based and depend on declaration order in the emitted IR.
The other generated function and helper names are implementation details.

Nat is exact and nonnegative; subtraction saturates at zero. Int is exact and
signed. BV64 is represented by an integer in [0, 2^64); arithmetic, negation,
and complement normalize modulo 2^64, while shifts by 64 or more yield zero.
External callers must uphold these representation invariants and supply
finite, acyclic, correctly tagged data, and total higher-order functions
consistent with the IR types. When IR comes from dependent extraction, callers
must also satisfy the original constraints on erased indices. Callbacks must
be pure and must not mutate supplied values. The exported function does not validate
arbitrary host input, including Scheme vectors or Haskell values containing
bottom. The IR evaluator's portable argument API has no external closure
encoding; target clients can pass native closures subject to the same typed
calling convention.

## Semantics and boundaries

The emitter implements named acyclic calls, closures and applications, let
binding, scalar primitives, pairs and projections, conditional branches,
natural recursion (zero-based step index), first-order inductive constructors,
exhaustive matching, and direct structural folds. Fold handlers bind fields in
order, followed by folded results for each direct recursive field in order.

Expressions use lexical scope and strict left-to-right argument evaluation.
This includes both operands of `and`, `or`, and `imp`, even when the first
already determines the result. `if` and `match` evaluate only the chosen
branch. A fold computes recursive results before the corresponding handler;
natural recursion evaluates the count, base and step closure before iterating.
The emitter sequences operand evaluation with single bindings and uses `seq`
at those bindings in Haskell. This does not evaluate lambda bodies before
application. Target compiler optimization, exceptions and other behavior of
partial or effectful host callbacks are outside the contract.

The verified IR profile admits scalar equality only, first-order datatype
fields that are scalars or direct recursion back to the same datatype, and
requires every datatype to have a finite base constructor. It rejects nested
and mutually recursive datatype fields, pair and function fields, and recursive
named calls. It contains no unrestricted recursion, foreign calls, floating
point, or opaque axiom operation.

The SML target uses the ordinary Standard ML grammar so it can also serve as a
source artifact for ChickenML/Shiba30. ChickenML's present evaluator may lack
the full Basis `IntInf` implementation or syntax profile necessary to run every
emitted source. This backend does not claim that ChickenML can evaluate the full
SML output.

The registry's canonical-source replay checks the generated bytes. Independent
compilation and execution check specific behavior against known IR fixtures.
They do not prove semantic preservation for arbitrary output. The generated
code does not enforce the IR evaluator's step, depth, or intermediate bit
limits, and target stack or memory exhaustion is outside the mathematical
semantics.

## Regression tests

`Tests/proofgen/functional.cpp` validates deterministic generation and rejection
of invalid programs and targets. Given an output directory, it emits programs
for a fixed arithmetic fixture, seeded differential cases, and evaluation
order probes. The driver checks results against the IR evaluator and a Python
arithmetic model, including signed large integers, modular words and shifts,
lexical closures, natural recursion over closure values, and an ordered
two-child structural fold. With toolchains installed, execute:

```sh
python3 Tests/proofgen/functional_exec.py /path/to/functional_test --require-all
```

The Python driver uses compiler/runtime executables from PATH or
`PG_OCAMLC`, `PG_OCAMLRUN`, `PG_POLY`, `PG_GUILE`, `PG_GHC` overrides.
Missing tools are reported as skips unless `--require-all` is set.
