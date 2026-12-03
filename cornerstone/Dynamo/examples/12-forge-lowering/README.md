# 12 — forge-lowering: a three-level, verified IR stack

Part of the **Forge** worked project. Three genuinely distinct IR
representations, all defined by public `dynamo.semantic-model/v1` declarations:

1. `forge` (graph/SSA, examples/10-forge-ir/forge.sem.json) - 34 ops.
2. `mirth` (linear three-address, `mirth.sem.json`) - 34 ops; `neg` uses
   `Sub(0,x)` instead of `Neg(x)` so the lowering is a genuine **equivalence**
   pair, not just identity.
3. `stackvm` (stack VM, `stackvm.sem.json`) - a value-semantics subset.

Typed lowering contracts:
- `lowering.graph.json` : forge -> mirth (one `equivalence` pair for `neg`,
  discharged by the documented `NegToSub` sound canonicalization + reflexivity).
- `lowering.linear.json` : mirth -> stackvm (identity correspondences).

`host/tests/forge_examples_test.cpp` calls `a09::verify_lowering` on both hops and
`a09::lift` for the round trip, asserting **proof-grade verdicts and
independently-checkable certificates**. `stack_effects.json` is a **declarative**
stack-discipline contract (pops/pushes) - it is schema-validated, NOT executed:
the executable semantics are the value-transformation `SemExpr` trees. This is
stated precisely so nothing is presented as executable output that is not.

`dynamo check 12-forge-lowering` passes (paired contracts). `Dynamo.toml` pins
`dynamo.ir/v1`; benchmarking stays opt-in. Pebbles bound (documented, not
reimplemented): cornerstone/Archon, Sandstone, flintstone, limestone - NO native
binary/object decoding is claimed (see
[../../docs/16-binary-lifting-and-lowering-scope.md](../../docs/16-binary-lifting-and-lowering-scope.md)).
