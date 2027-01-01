# Experimental tensor reference layer

`archcompute/tensor_ir.hpp` defines in-memory C++ tensor semantics. It is not
a serialized format or a provider API. `execute_vector` lowers the compatible
subset to the existing ComputeIR 1 engine.

Shapes have rank 0–8; rank zero denotes one scalar. Extents are positive, with
at most 2^24 elements. Inputs are u32 views with word offsets and nonnegative
word strides, checked against their backing storage with overflow checks.
Zero strides and overlapping addresses are allowed for read-only inputs.
Logical traversal is row-major regardless of physical layout. Outputs are dense
row-major tensors. No implicit broadcasting or type conversions occur.

## Operations

- **Elementwise:** `AC_ADD`, `AC_SUB`, and `AC_MUL` wrap modulo 2^32;
  `AC_AND`, `AC_OR`, and `AC_XOR` operate on individual bits; `AC_MIN` and
  `AC_MAX` use unsigned ordering. Both operands and the declared output must
  have identical shapes.
- **Whole-tensor sum:** `AC_SUM` with no `Node::axis` adds all logical elements
  modulo 2^32 and produces a rank-zero scalar.
- **Single-axis reduction:** `AC_SUM`, `AC_MIN`, or `AC_MAX` with `Node::axis`
  set uses only the left operand, dropping the specified zero-based axis from
  its shape. For each coordinate of the remaining axes, the corresponding
  elements along that axis are summed modulo 2^32 or compared with unsigned
  ordering. A length-one axis returns its element, a rank-one input produces a
  scalar, and rank-zero inputs have no valid axis.
- **Inclusive scan:** For the same operations and axis, setting
  `Node::axis_mode = AxisMode::inclusive_scan` keeps the input shape and emits
  the prefix sum, min, or max at each coordinate along the selected axis.
- **Matrix product:** `AC_MUL` with `Node::product = Product::matrix` requires
  left shape `[M, K]`, right shape `[K, N]`, and declared output `[M, N]`.
  Element `[i, j]` is `sum(k=0..K-1, left[i,k] * right[k,j])` modulo 2^32,
  with each product and addition reduced to its low 32 bits. All three shapes
  must fit the normal element limit, and `M * K * N` must be at most 2^26
  product terms per node. There is no vector promotion or batched matmul.

The default axis (unset) and product mode (`Product::elementwise`) retain the
original tensor interpreter semantics. An axis on any other operation, or
matrix mode on any operation other than `AC_MUL`, is rejected.

Operations are pure, and the interpreter computes nodes in dependency order.
Binding names must exactly match input names, node names must be unique, and
outputs cannot repeat. A program has 1–4096 nodes and 1–4096 output indices.
The interpreter validates bindings, dependencies, and output shapes before
execution. Its `Limits` bound simultaneous logical word payloads and total work.
One work unit is a lane materialized, processed, or reduced, or one matrix
product term. The default limits are 256 MiB and 2^28 units. Values are
released after their last consumer; designated outputs stay live. Limits do
not include caller-owned backing storage or container overhead.

`execute_vector(engine, program, bindings, options, limits)` handles
elementwise operations and whole-tensor sum using the normal resource
planner and memory-budgeted executor. Packed inputs and engine-owned word
buffers share the tensor memory limit. Axis operations and matrix products
require `interpret`; the vector entry point rejects them explicitly.
Floating-point, quantization, structured types, effects, and control flow
remain unsupported by the tensor layer.

The `archcompute-tensor-ir` CTest checks elementwise operations against the
scalar and SIMD providers, and axis reductions and matrix products against
independent coordinate-based oracles. It also checks scans, last-use budgets,
and results from tiled tensor-to-vector lowering.
