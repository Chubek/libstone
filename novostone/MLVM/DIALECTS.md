# Dialects

## Multi-dialect IR

`MLVM::dialect` provides a context-owned schema registry. C callers use
`MLVM/dialect/registry.h`; C++ callers use `mlvm::dialect::Registry` from
`MLVM/dialect/registry.hpp`. Register a namespace and its operations together.
An operation schema declares exact operand and result types, region and
successor counts, and explicit effects.

The Tria grammar in [`syntax/mlvm.tria`](syntax/mlvm.tria) is the source of
truth for the flat textual IR. `MLVM::syntax` parses it against the same registry
and checks SSA definitions, operand types, and result counts. See
[`syntax/README.md`](syntax/README.md) for the syntax and its current scope.

CCAMR, Lazuli, and Xtl scripts can author the same schemas through Extens1bl.
Link `MLVM::scripting`, then call `mlvm::interop::load_script_dialect(language,
source)` from `MLVM/interop/extens1bl.hpp` and pass the result to `Registry::add`.
For example:

```lua
extens1bl("mlvm.dialect_name", "arith")
extens1bl("mlvm.dialect_operation", "arith.add", {"f64", "f64"}, {"f64"}, 0, 0, {"pure"})
```

In Tcl the equivalent is:

```tcl
extens1bl mlvm.dialect_name arith
extens1bl mlvm.dialect_operation arith.add {f64 f64} {f64} 0 0 {pure}
```

These are schema definitions; registering one makes its signature available to
the parser and verifier, but does not supply an implementation or a lowering rule.

### MuLL scalar lowering

Link `MLVM::mull` and include `<MLVM/backend/mull/pipeline.hpp>`. Register
the scalar `arith` and `func` schemas with
`mlvm::backend::mull::register_scalar_dialects(registry)`, then parse a module:

```
module {
  %left = arith.constant() [6];
  %right = arith.constant() [7];
  %product = arith.fmul(%left, %right);
  func.return(%product);
}
```

`lower_typed_scalar_to_mull(module)` verifies the scalar form and returns MuLL
source. It accepts flat syntax, a typed module record, or the shared
`mlvm::ir::scalar::Block`. Pass that source to
`compile` to get the transformed MuLL graph, Mu3AC, or final assembly. The
assembly stage currently supports `linux-amd64` and requires Firestone's
`rwbank/mull-native.sexpr` via `Options::selection_rules`. Link the emitted
assembly with Firestone's matching Mu3AC runtime. Scalar lowering uses MuLL's
finite `f64` and Boolean semantics.

### Limestone scalar bridge

`backend/limestone` provides a separate `MLVM::limestone` CMake target linked
to `Limestone::core`. `lower_block` and `compile_block` take the same scalar
SSA representation; the `ScalarInstruction` overloads adapt existing input
records to it. Limestone accepts `i64` constants, addition, subtraction,
multiplication and return. Its compile path uses caller-supplied Metacode
target metadata for Unisel or Limeburg selection, scheduling, and optional
RegTL allocation and encoding.

To build and test the bridge with the repository's Limestone dependencies:

```sh
cmake -S novostone/MLVM/backend/limestone -B build/mlvm-limestone
cmake --build build/mlvm-limestone
ctest --test-dir build/mlvm-limestone --output-on-failure
```

## Catalog dialect kernels

These kernels live in `dialect/kernels.cpp`; their interchange
contract comes from the dialect declarations under `.aux/sources-of-truth/ilkern`.
Inspect their individual operations before using them as compiler passes:
descriptive dialect metadata and a verifier for concrete operation instances
are different capabilities.

## Executable dialects

`MLVM/ir/ir.h` exposes immutable handles for `ccamr.ast`, `ccamr.semantic`
and `ccamr.bytecode`. Parse Lua-family CCAMR text, then call `lower` for
AST → semantic IR and semantic IR → bytecode. `verify` checks the current
level; `project` returns an inspection view. The semantic level is the
binary interchange boundary, with a hex representation in `mlvm_k_value`.
The bytecode executor returns the first scalar result. These are CCAMR's
concrete representations; user-defined operation schemas are not supported.

`MLVM/graphics/graphics.h` verifies `mlvm.vector.v1` scenes with named paths,
clear and fill operations. The path parser accepts SVG `M/L/H/V/Q/C/Z` and
relative variants; paths are flattened before lowering. `cpu` and `compute`
produce checked plans, and the Millstone reference rasterizer executes both
on the CPU. `examples/graphics_render.cpp` writes a PPM; the integration test
checks the reproducible output with a SHA-256 for both plans.

For a transformation between dialects, validate the source module, specify the
legal destination operations and value types, then validate the output before
handing it to the next stage. Treat an unsupported conversion as a diagnostic.
A transformation that returns its input unchanged is safe only when that
input already meets the destination contract.

Use stable textual operation names for interchange. When adding an operation,
document operand and result types, region structure, successor arguments and
effects before relying on it in a rewrite. In particular, effect-free
arithmetic and operations that may trap, read memory or perform I/O require
different rewrite rules.

## C++ dialect schema SDK

`MLVM/dialect/sdk.hpp` provides a header-only `mlvm::dialect::Dialect`
registry. Declare fully qualified operations with exact operand and result
type names, region and successor counts, and explicit effects (`pure` must be
used alone). `verify` checks an instance against that signature; it does not
check SSA, region contents, successor arguments, or effect semantics.
`reflect` returns a Firestone LibMeta `MetaObject` with fields `name`,
`operands`, `results`, `regions`, `successors`, and `effects`, suitable for
macro-time inspection. Registration does not extend the CCAMR IR or provide
parsing, execution, or lowering.

Consumers need C++17 and Firestone's LibMeta headers (e.g. link their CMake
target to `MLVM::mlvm` and `Firestone::meta`). An installed MLVM package does
not itself install or find Firestone.
