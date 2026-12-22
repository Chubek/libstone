# Dialects

The legacy dialect kernels live in `ilkern/dialects.cpp`; their interchange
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
