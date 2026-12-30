# PressAlgebra

PressAlgebra is an engine-independent, executable many-sorted model of Press
Calculus. It lives alongside Quoinstone, not inside the TeX scanner. Henpeck
checks the algebraic laws and certifies concrete packing arithmetic using its
actual Firestone LibProof kernel.

## Algebra and implementation

| Sort/operation | Header | Implementation |
|---|---|---|
| Dim, Point, Region, affine composition | Quantity.hpp | Exact normalized BigInt rationals; explicit precision limit |
| Box, anchors, logical content, ink, translation, overlay | Geometry.hpp | Ordered placement; distinct ink and logical bounds |
| Inline, Block, concatenation, ranked glue, kern, penalty, discretionary, packing | Sequence.hpp | Free sequences and exact four-priority elastic fitting |
| Flow, choices and optimization | Flow.hpp | Global finite DAG dynamic programming, fitness and repeated-break costs |
| Grid, region, page, document, tropical cost | Constraints.hpp | Shared-column constraints and bounded page fragmentation |
| Math, styles, textual shaping context | Math.hpp | Typed math tree, font-provider interfaces, 2D mathematical placement |
| Commands, scoped/global assignments, external effects | Effects.hpp | Explicit value state and ordered events with transactional execution |
| TeX interpretation | TeX.hpp | Scaled-point input, packing, spread, ranked glue, hard penalties, horizontal leaders |
| Fit and layout evidence | Proof.hpp, Wire.hpp | Henpeck admission and independent FSP1 replay, bounded PAF1/PAL1 wrappers |

The source theories are `theories/PressGeometry.hen` and
`theories/PressSequences.hdt`. The latter defines a genuine inductive free
sequence, append, both identities and associativity, using structural induction
and identity elimination. The former proves 17 universal integer-coordinate
laws by Henpeck's arithmetic certificate producer. Integer coordinates
represent a common rational unit; these laws do not by themselves prove the
C++ implementation. The classical HOL arithmetic rules are enabled, but
no external axioms are admitted. The FHI1 list proofs are separately replayed.

### Build

From the repository root:

```sh
make -C quoinstone/press-algebra check
# or an independent CMake build
cmake -S quoinstone/press-algebra -B build/press-algebra
cmake --build build/press-algebra
ctest --test-dir build/press-algebra --output-on-failure
```

The C++17 library is header-only. In-tree builds need Henpeck's headers and
Firestone BigInt, not any other Quoinstone third-party libraries. In a normal
Quoinstone CMake build enable `QUOINSTONE_BUILD_PRESS_ALGEBRA=ON`.
Installed consumers use an installed Henpeck package and:

```cmake
find_package(PressAlgebra CONFIG REQUIRED)
target_link_libraries(my_typesetter PRIVATE Quoinstone::PressAlgebra)
```

### Example

```cpp
#include <press/Press.hpp>
using namespace press;

auto a = glyph("A", "A", 20, 7, 2, Rect{0,-2,20,7});
auto b = glyph("B", "B", 30, 8, 2, Rect{0,-2,30,8});
auto c = glyph("C", "C", 20, 7, 3, Rect{0,-3,20,7});
Glue space{5,{10,0,0,0},{2,0,0,0}};
Inline line{{a,space,b,space,c}};
auto atoms = unbroken(line.items);
auto f = fit(atoms, Axis::Inline, Q(100));
if (!f) throw Error("infeasible");
auto checked = proof::certify(atoms, Axis::Inline, *f);
auto bytes = proof::encode(checked);
if (!proof::replay(atoms, Axis::Inline, *f, proof::decode_fit(bytes)))
    throw Error("replay failed");
auto box = materialize(atoms, Axis::Inline, *f);
```

For the CLI:

```sh
cd quoinstone/press-algebra
build/press-algebra check-theories theories
build/press-algebra pack inline 100 examples/justify.press /tmp/press-proof
build/press-algebra verify inline 100 examples/justify.press /tmp/press-proof
build/press-algebra flow inline 50 examples/justify.press /tmp/press-flow-proof
build/press-algebra verify-flow inline 50 examples/justify.press /tmp/press-flow-proof
```

Evidence directories must not exist when publishing. The input is declarative
line-based material (comments start with #), and quantities are exact integers
or fractions in TeX points:

- `box ID WIDTH HEIGHT DEPTH`: already-shaped logical material.
- `kern SIZE`: rigid spacing, including negative spacing.
- `glue NATURAL STRETCH SHRINK ORDER`: order 0 to 3; both capacities use the
  indicated priority. The C++ API accepts independent vectors.
- `break allow|forbid|force COST FLAG`: nonnegative cost and flag 0 or 1.

The C++ API additionally allows discretionary pre-break, post-break, and
unbroken material, contextual font providers, grids, effects, and pagination.
No CLI input is executed as code.

### Semantics

Logical coordinates use positive y upward with a reference baseline at zero.
Boxes can have overhanging ink or negative logical advance, and named anchors
and logical text are preserved in order. Translating content does not implicitly
alter the frame; `raise` changes the box metrics as well. Overlay is ordered.
Horizontal packing sums advances and takes maxima of heights/depths.
Vertical packing uses top-to-bottom advances and selects an explicit reference.
With negative kern, its actual logical envelope may exceed the nominal target.

Fit selects the greatest nonzero stretch or shrink priority, distributes the
signed ratio proportionally, and checks normal shrink and stretch tolerances.
Rigid infeasibility returns no solution, rather than inventing glue. Negative
stretch or shrink *capacities* are rejected. Ratios and cubic badness are exact,
not IEEE floating-point. Line and page breaks are choices over explicit segment
boundaries. A selected glue break removes that glue; discretionary breaks insert
their before and after alternatives. Required breaks cannot be crossed.
The cost includes fragment cost, cubic badness, finite break cost, consecutive
flagged breaks and fitness transitions. The solver retains previous fitness and
flag state and uses deterministic ties. Ragged policies can avoid stretching
underfull fragments. Geometry and feasibility are checked when reconstructing
a submitted witness; optimality is independently recomputed by the finite
solver and regression-tested against exhaustive enumeration for a small subset.

Math uses an external glyph, delimiter and metric provider; text shaping is
explicitly delegated to the caller's contextual provider. No fake shaping or
font metrics are baked into the library. It implements fractions, scripts,
under/over, radicals, delimiters, matrices, accents and class-sensitive spacing.
The host supplies glyph shaping, bidi, font selection and actual font-specific
math parameters. Grid supports rectangular non-spanning tables using shared
width constraints and exact weighted redistribution. Pagination respects
logical body dimensions and margins, not arbitrary ink protrusion.

### Evidence and trust

The Fit certificate encodes independent kernel-checked integer propositions
for the exact common scale, natural/target advance sums, individual adjustments,
selected priority, ratio, permitted shrink/stretch and cubic badness. The
verifier reconstructs the exact claims from the supplied material and witness,
then compares the checked theorem judgments, with empty assumptions and no named
axioms. A layout certificate additionally checks each segment, break choice,
logical marks, geometry and total cost against its input before replaying each
fragment's arithmetic evidence. PAF1/PAL1 are bounded length-prefixed bundles
of original FSP1 bytes; the verifier must be provided the original material
and witness. They are not signatures or a proof of non-arithmetic metadata
authenticity. Numeric proofs can legitimately coincide for different text
with identical metrics.

The kernel checks arithmetic facts, not the C++ interpreter's metatheory.
The DP optimality algorithm, geometry reconstruction, providers and native
effects remain trusted executable code. Limits throw explicit resource errors;
infeasibility is separate. This does not claim full TeX82 compatibility:
catcode-sensitive scanning, macro expansion, signed TeX glue coefficients,
exact TeX badness/demerit rounding, floats, insertions, output routines, variable
page templates and advanced constraint solving remain a TeX interpreter's
responsibility or future extensions. The existing Quoinstone document engine
is not replaced by this library. Arbitrary extensions are trusted host code,
not an OS sandbox.
