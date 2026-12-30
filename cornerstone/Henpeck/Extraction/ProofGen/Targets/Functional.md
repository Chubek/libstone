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

Every target exports `proofgen_entry`, the entry function. OCaml, SML and
Haskell use curried functions; an argument-free function takes unit. Scheme uses
ordinary multi-argument procedures, including zero-argument procedures.
OCaml/SML/Haskell pairs are native tuples; Scheme pairs are cons cells.
Constructors in the typed languages are `PGC_<datatype ordinal>_<constructor
ordinal>`, ordinals starting at zero. Scheme constructors are vectors with
a global zero-based constructor ordinal at index zero and remaining fields in
declaration order. Haskell sources use module `ProofGen` (file `ProofGen.hs`).

Nat is exact and nonnegative; subtraction saturates at zero. Int is exact and
signed. BV64 is represented by an integer in [0, 2^64); arithmetic, negation,
and complement normalize modulo 2^64, while shifts by 64 or more yield zero.
External callers must uphold these representation invariants and supply
finite, acyclic, correctly tagged data, and total higher-order functions
consistent with the IR types. These requirements matter especially in Scheme,
whose runtime type system alone cannot distinguish the IR's scalar domains.
Float or fixed-width machine representations are not silently substituted.

The emitter implements named acyclic calls, closures and applications, let
binding, scalar primitives, pairs and projections, conditional branches,
natural recursion (zero-based step index), first-order inductive constructors,
exhaustive matching, and direct structural folds. Fold handlers bind fields in
order, followed by folded results for each recursive field in order. Unsupported
IR structure is rejected by the IR verifier before emission; no generic
recursion, implicit external function, or opaque proof axiom is emitted.

The SML target uses the ordinary Standard ML grammar so it can also serve as a
source artifact for ChickenML/Shiba30. ChickenML's present evaluator may lack
the full Basis `IntInf` implementation or syntax profile necessary to run every
emitted source. This backend does not claim that ChickenML can evaluate the full
SML output.

Execution of emitted programs with independent compilers/interpreters checks
specific behavior against known IR fixtures. The language emitter and target
compiler are not mechanized proofs of semantic preservation. Host resource
limits, target evaluation strategy and failure behavior (including memory
exhaustion) are outside the extracted mathematical semantics.

## Regression tests

`Tests/proofgen/functional.cpp` validates deterministic generation, rejection
of invalid programs/targets, and emits a cross-language test fixture when
given an output directory. With toolchains installed, execute:

```sh
python3 Tests/proofgen/functional_exec.py /path/to/functional_test --require-all
```

The Python driver uses compiler/runtime executables from PATH or
`PG_OCAMLC`, `PG_OCAMLRUN`, `PG_POLY`, `PG_GUILE`, `PG_GHC` overrides.
Missing tools are reported as skips unless `--require-all` is set.
