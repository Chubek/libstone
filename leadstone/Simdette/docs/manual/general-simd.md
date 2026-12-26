# General SIMD API and semantics

The umbrella `<simdette/simdette.hpp>` includes the SDK. Individual headers
can be included independently. For stable ABI across modules, use spans or
raw scalar buffers at the module boundary instead of native register objects.

| Header | Public functions / types |
|---|---|
| core/batch.hpp, core/operators.hpp | batch, width, array, native/from_native/as_native, arithmetic, bitwise, logical and reduction operators |
| core/mask.hpp | mask / batch_mask, equal/not_equal/less/less_equal/greater/greater_equal, select, first/last true, count, words, bitmask <=64 |
| core/memory.hpp | aligned_allocator, aligned_vector, aligned_array, raw aligned memory helpers |
| core/masked_memory.hpp | load/store_partial, load/store_masked, gather, scatter, compress/compress_store, expand_load |
| core/integer.hpp | sat_add/sub/mul, logical and variable shifts, rotations, popcount, leading/trailing counts, byteswap, bit_reverse |
| core/convert.hpp | saturating_cast, convert, bitwise_cast, widen_low/high, narrow_saturate, rebind_batch_t |
| core/float16.hpp | binary16 and bfloat16 conversion with round-to-nearest-even |
| core/shuffle.hpp | permute, shuffle, reverse, rotate_lanes, slide_left/right, interleave/deinterleave, broadcast_lane, iota |
| algorithm/range.hpp | transform, transform_binary, find_if, count_if, filter, sum, sum_fast, scans, prefix_sum, mismatch, minmax |
| math/extended.hpp | named arithmetic, mul_add, fma, fmin/fmax, reciprocal, special functions, sincos, FP predicates |
| data/bytes.hpp, data/base64.hpp | ASCII predicates and case conversion, search/count, histogram, endian swap, UTF-8, strict hex/base64, CRC32C |
| dispatch/runtime.hpp | CPU features, backend selection, compiled-tag dispatch, multiversioned byte/CRC kernels |
| arch/scalable.hpp | real VLEN queries, native range availability, scalable binary arithmetic/comparison/FMA/reduction/filter |
| arch/indexed.hpp | checked indexed range gather/scatter; native SVE and RVV |
| signal/complex.hpp | complex_batch, dot, fir_valid |
| image/pixels.hpp | rgba8/rgba_batch, opaque alpha composition, luma |
| algorithm/fractal.hpp | mandelbrot_iterations |
| math/linalg.hpp | existing vec2/3/4, mat2/3/4, transformations |

## Lane contracts

- All fixed-width signed/unsigned integers wrap modulo their bit width on
  add/subtract/multiply/negation; no C++ signed-overflow UB. Signed abs(min)
  returns min (SIMD wrapping semantics); saturating operations use explicit
  min/max limits. Divide/remainder by zero return zero; signed min/-1
  returns min for quotient and zero for remainder. Check zero denominators
  first when such inputs are application errors.
- Shift counts at or beyond width are total: zeros for left/logical-right;
  sign-fill for signed arithmetic-right. Negative/too-large variable counts
  are treated as out of range. Rotates use modulo width.
- Ordinary floating-point operations follow normal C++/IEEE semantics,
  including NaN and signed zero (do not build with finite-math-only assumptions
  when these semantics matter). `fma` uses std::fma; `mul_add` follows
  ordinary compiler contraction rules. Transcendentals use platform libm,
  not a proprietary approximation or a guaranteed native instruction.
- Batch comparisons preserve the legacy batch-valued representation: all
  bits set for true, zero for false even for scalar. Floating-point masks
  are bit patterns, not numbers to add. Named predicates return typed masks.
  `select` is bitwise, preserving signed zero and NaN payloads.
- Default construction zeroes storage. Initializer lists of one element
  broadcast; shorter lists zero-fill; more than width throws length_error.
  Pointer loads require a full batch. Use partial loads for the final tile.
- `extract` / `insert` have ordinary valid-index preconditions; `permute`
  zero-fills invalid indices. `convert<U>` preserves lane count, using an
  alternative fixed-width tag when necessary; integer conversions saturate,
  including floating-to-integer NaN -> 0, truncation and clamping infinities.
  `bitwise_cast<U>` preserves exactly the object bytes and is available for
  equal register sizes. Binary16/bfloat16 are explicit storage encodings,
  not native half-precision arithmetic types.

## Memory and range contracts

Full loads/stores accept valid element buffers of at least width lanes.
Alignment helpers provide at least 64-byte alignment; no forced ISA flag or
unsafe assumption is injected. Raw allocation aborts on size overflow/OOM,
while standard allocator/vector propagates allocation exceptions.

All span-based memory functions are bounded, including zero-length spans.
Inactive and out-of-range gather lanes get the fill value and are marked
invalid. Scatter ignores invalid lanes and handles duplicate indices in
increasing lane order (last lane wins). Compression preserves lane order;
compression into too-small spans returns both writes and total matches.
Expansion returns the actual loaded mask and consumed count. No implicit
writes beyond a span. No overreading sentinel byte.

Range functions permit exact input/output aliasing unless documented
otherwise, but not partial overlap. Generic callbacks must accept both
the selected architecture and a one-lane scalar batch for the tail; no
padded invalid lanes execute callback arithmetic. Size mismatches in
transform/prefix functions return false before writes. `sum` and scans
retain sequential floating order; `sum_fast` reassociates (expected FP
rounding differences). Byte codec helpers have separate input/output storage;
invalid input or insufficient output capacity causes no writes.

## Example: checked SIMD memory

```cpp
using namespace simdette;
using B = batch<int, portable128>;
std::array<int, 3> input{7, 8, 9};
auto loaded = gather<int, portable128>(
    input, B{2, -1, 0, 100}, mask<int, portable128>(true), -1);
// loaded.values: [9,-1,7,-1]; loaded.valid.bitmask() == 5
auto packed = compress(loaded.values, loaded.valid);
// packed.count == 2; packed.values starts with [9,7].
```

## Scope

This is a portable abstraction, not a complete intrinsic-by-intrinsic
SIMDe clone, a vectorized libm replacement, or a full BLAS, DSP, graphics,
crypto, parser, database or ML framework. Common operations use a shared
core and the appropriate enabled compiler-vector or native range leaf.
Advanced algorithms remain user-extensible through the templates.
