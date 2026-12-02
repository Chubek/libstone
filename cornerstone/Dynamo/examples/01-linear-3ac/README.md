# 01 — Linear three-address IR

**Status:** the driver validates this project and generates a C11
operation-descriptor header from its CCAMR Lua declarations. The
`dynamo.e2e` CTest builds the model, runs all four facet adapters and checks
its generated Markdown reference. The hand-written C ABI, Lua typing and
analysis callbacks, `drop-dead` rule and S-expression contract are illustrative.

## What it demonstrates

A **linear** control plane with four semantic facet profiles and a validated
data plane.

| File | Role |
| --- | --- |
| `Dynamo.toml` | Project declaration: IR kind `linear`, ABI header, facet list. |
| `threeaddr.h` | C11 ABI declaration of the principal IR functions; no implementation. |
| `facets/ir.threeaddr.lua` | The control plane: four operations, typed operands, sequential evaluation. Uses `typing.NewTerm` for semantic hints. |
| `facets/analysis.threeaddr.lua` | Forward sparse constant propagation profile. The adapter runs Wetstone SCCP, not the Lua callbacks. |
| `facets/rewrite.threeaddr.lua` | Rewrite profile: `add-zero` and illustrative `drop-dead` rules with preconditions and a preservation contract. |
| `facets/proof.threeaddr.lua` | Proof profile for the `add-zero` rule. |
| `facets/synthesis.threeaddr.lua` | Bounded synthesis profile for an independent 8-bit increment expression. |
| `contracts/constants.json`, `contracts/constants.schema.json` | SCCP seed facts and schema. |
| `contracts/rewrites.json`, `contracts/rewrites.schema.json` | A concrete program containing `add(x, 0)` and its schema. |
| `contracts/obligation.json`, `contracts/obligation.schema.json` | Embedded SMT-LIB2 obligation for the pure 64-bit identity `add(x, 0) = copy(x)` and its schema. |
| `contracts/grammar.json`, `contracts/grammar.schema.json` | A bounded grammar for `add` with an immediate and its schema. |
| `contracts/rewrites.sexp` | Illustrative rewrite rules in homoiconic S-expression form. |
| `scaffold.sh` | An illustrative shebang-executed scaffold script for `dynamo init`. |

## Pebbles bound

| Facet | Pebble | Adapter |
| --- | --- | --- |
| Control plane | `headstone/CCAMR` | `interop/adapters/ccamr-ast.lua` |
| Analysis | `wetstone/dataflow-analysis` | [Analysis adapter](../../host/src/adapters/analysis.cpp) |
| Rewrite | `blackstone/kernels` | [Rewrite adapter](../../host/src/adapters/rewrite.cpp) |
| Proof | `headstone/SMTLIB2` | [Proof adapter](../../host/src/adapters/proof.cpp) |
| Synthesis | `headstone/SMTLIB2` | [Synthesis adapter](../../host/src/adapters/synthesis.cpp) |
| Data plane | `third_party/valijson`, `third_party/sfsexp` | `interop/adapters/valijson-schema.lua` |
| ABI | `tourchstone/xbind` | `interop/adapters/xbind-abi.lua` |

## Build and inspect

Build the standalone driver using the [driver README](../../driver/README.md).
From this example directory, with `build_dir` set to the absolute build path:

```sh
"$build_dir/dynamo" check
"$build_dir/dynamo" build --output-dir "$build_dir/generated"
"$build_dir/dynamo" doc --output-dir "$build_dir/generated"
"$build_dir/dynamo" facet analysis --run --contract contracts/constants.json
"$build_dir/dynamo" facet rewrite --run --contract contracts/rewrites.json
"$build_dir/dynamo" verify --contract contracts/obligation.json
"$build_dir/dynamo" facet synthesis --run --contract contracts/grammar.json
ctest --test-dir "$build_dir" -R '^dynamo\.e2e$' --output-on-failure
```

Expected results: Wetstone reports `r0=2`, `r1=40`, `r2=top` and
`r3=bottom`; Blackstone's `add_zero` kernel replaces `add(x, 0)` with
`copy(x)` in the adapter's output. `copy` is not part of this example's
C11 descriptor vocabulary. SMT-LIB2 proves the corresponding 64-bit
identity by finding its negation `unsat`. A separate synthesis exercise finds and checks the
one-instruction candidate `add(x, 1)` against `1 + x` over 8-bit bit vectors.

`[benchmark] enabled` is `false`. The Mahak profile `dynamo-ir.json` uses this
project's `Dynamo.toml` and `constants.json` as fixtures; it is run only when a
user asks for measurements. See [../../docs/07-benchmarking.md](../../docs/07-benchmarking.md).

## Why this example exists

The Lua scripts declare the operations and facets; the contracts carry the
concrete inputs and the bit-vector semantics used by the solvers. The proof
covers the same local rule as the rewrite fixture, but is authored separately,
not generated from the rewrite output. Analysis facts do not feed the rewrite,
and the independent synthesis candidate is not adopted into the IR.
