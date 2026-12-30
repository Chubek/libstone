# Firestone / libbranch

Header-only C++17 control-flow probability analysis, profile-guided optimization,
and branch-aware layout toolkit for Libstone. No third-party dependencies, build
system generators, compiler-specific intrinsics, or compiled library required.

## Installation

The archive's paths begin with `libstone/firestone/libbranch/`. Extract into the
parent directory of your Libstone checkout (or copy the libbranch directory into
`firestone/`). The implementation is standalone; no existing Libstone checkout
was modified or used as an integration baseline.

```sh
cd libstone/firestone/libbranch
make test
```

Include the umbrella header as `#include "firestone/libbranch/LibBranch.hpp"`
when your include path is the Libstone root. The namespace is
`libstone::firestone::libbranch`. All definitions are inline or member definitions
in headers and can be included from multiple translation units.

## Public modules

| Header | Entry point | Behavior |
|---|---|---|
| BranchProbabilityAnalysis.hpp | BranchProbabilityAnalysis::run | Assign edge probabilities and provenance using exact constants, profiles, programmer hints, cold successors, cyclic-edge heuristics, or uniform defaults. |
| BlockFrequencyAnalysis.hpp | BlockFrequencyAnalysis::run | Solve expected block and edge visit counts from a normalized probability model, including loops, irreducible regions, and closed recurrent classes. |
| ProfileInstrumentation.hpp | ProfileInstrumentation::run | Insert one counter trampoline per original CFG edge; collect and merge execution counters. |
| ProfileReader.hpp | ProfileReader::read/write/merge | Versioned portable text profiles, bounded parsing, structural identity validation, overflow-checked merging. |
| BranchFolding.hpp | BranchFolding::run | Fold constant branches and identical successors, thread empty jump chains, remove unreachable blocks. |
| IfConversion.hpp | IfConversion::run | Convert safe, profitable single-operation diamonds into unconditional operand computation and a select. |
| BranchCostModel.hpp | BranchCostModel::compare | Estimate branchy and branchless costs from target-adjustable parameters, with optional measured miss-rate override. |
| MachineBlockPlacement.hpp | MachineBlockPlacement::run | Construct a deterministic frequency-weighted trace layout and candidate fall-through edges. |
| HotColdSplitting.hpp | HotColdSplitting::run | Partition blocks into hot/cold groups and enumerate section-crossing edges. |

Supporting headers: BranchIR.hpp (CFG, instructions, profiles and validation);
ReferenceExecutor.hpp (small executable reference semantics for the IR);
LibBranch.hpp (umbrella).

## Typical pipelines

**Static optimization:**

```cpp
#include "LibBranch.hpp"
using namespace libstone::firestone::libbranch;

void optimize(CFG& cfg) {
    BranchFolding{}.run(cfg);
    auto p = BranchProbabilityAnalysis{}.run(cfg);
    IfConversion{}.run(cfg, p);
    // Transformations invalidate analysis results. Recompute.
    p = BranchProbabilityAnalysis{}.run(cfg);
    auto f = BlockFrequencyAnalysis{}.run(cfg, p);
    MachineBlockPlacement{}.run(cfg, f);
    auto sections = HotColdSplitting{}.run(cfg, f);
    // Pass cfg.layout and sections to the target code generator.
}
```

**PGO:**

1. Keep the original CFG and stable block IDs; build an instrumented copy from
   ProfileInstrumentation.
2. Execute it with one counter vector per thread. Native backends lower
   Op::Counter into a checked or equivalent runtime counter operation. For
   tests, use ReferenceExecutor. Counter vectors use 64-bit counts.
3. Join threads and merge counter vectors, then collect a Profile. Save it with
   ProfileReader::write.
4. Rebuild exactly the same pre-optimization CFG and read the profile against
   it with ProfileReader::read(stream, cfg).
5. Analyze probabilities before changing the CFG. Use the resulting statistics
   for profitability, placement or other decisions.
6. If a transformation changes the CFG, the old profile or analysis result
   cannot be reused directly. Recompute static probabilities or implement
   profile remapping in your integration. Layout changes alone preserve identity.

See examples/profile_pipeline.cpp for a runnable complete profiling cycle.

## CFG contract

- Stable unsigned 32-bit block IDs; ordered maps make traversal deterministic.
- Branch slots are significant: slot 0 is true and slot 1 is false. Jump slot
  0 is its sole edge. Return has no outgoing edges.
- Branch conditions are nonzero tests of unsigned 64-bit words. Operands are
  immediate constants or named variables. Arithmetic is modulo 2^64;
  comparisons return 0 or 1. Only declared parameters are initially defined.
- Blocks execute their instruction list in order, then their terminator.
  The IR is non-SSA; instruction destinations are overwritten. Programs must
  define every variable before use. The reference executor throws on invalid
  reads. Structural validation does not prove all semantic properties.
- There are no memory operations, calls, exceptions, PHIs, floating-point
  operations, indirect jumps or side effects other than explicit counters.
  Extend the IR or translate a host compiler's CFG into this representation.
  A host adapter must preserve edge identities and semantic effects.
- A nonempty layout is a complete permutation beginning with entry. Layout
  never changes control-flow semantics. The structural fingerprint ignores
  layout but includes block IDs, parameter names, instructions, hints and
  terminators; it is deterministic, not cryptographic. Include application
  build/function identity externally when managing multiple profiles.

## Analysis details

### Probabilities

Each outgoing edge probability is in [0,1] and sums to 1 per non-return
block. Priority: exact constant/jump, observed profile, explicit branch hint,
cold successor, loop heuristic, uniform. The loop heuristic tests whether
a successor can reach the source using graph reachability; it does not claim
to detect natural-loop nesting or predict hardware history. Options customize
all heuristic priors and profile pseudocounts. Unobserved sites use heuristics.
Observed sites are smoothed by default (Jeffreys-style 0.5 pseudocount per edge).
Extremely small nonzero profile probabilities are floored at half a double
ULP near 1 to avoid falsely declaring an edge impossible.

### Frequencies

Find reachable positive-probability SCCs with iterative Kosaraju. Closed
recurrent SCCs have infinite expected frequency; unreachable blocks have
zero. For transient blocks, solve the linear equations x = e + P^T x using
partial-pivoted Gaussian elimination in long double, then verify conservation.
An edge with zero probability has zero frequency, including from an infinite
frequency block. Default limit: 1024 transient blocks; configurable. Dense
solver uses O(N²) memory and O(N³) time, so production CFGs with many thousands
of blocks need a sparse or SCC-local solver. Very ill-conditioned systems
may fail explicitly rather than return invalid values.

### Conversion and folding

The folding pass bypasses only empty unconditional-jump blocks, never
instructions or counter operations; pure cyclic jump chains are preserved.
If-conversion considers private single-instruction branch arms with the same
destination and join. It checks must-defined operands, rejects counters and
nested selects, estimates profitability, and preserves pre-branch operand
values using collision-free temporary names. The force flag bypasses cost
only, never safety. Real native backends should lower Select via conditional
move, predication or an appropriate target instruction and retain the host
compiler's aliasing, trapping, exception, liveness and SSA guarantees.

### Layout and target costs

Placement greedily follows the highest frequency available outgoing edge,
then starts a trace at the hottest remaining block. It reports prospective
fall-through edges; the backend must emit fall-through, branch inversions or
jumps as appropriate. Splitting uses expected visits per function invocation
(default threshold 0.01); entry is always hot, unreachable blocks cold.
Recompute fall-through candidates after section partitioning; edges crossing
sections generally need explicit jumps. A section-aware backend is responsible
for actual code sections, alignment, relocations and instruction encoding.

The cost model is a simplified additive estimate: branch base cost, expected
chosen arm cost and expected misprediction penalty versus both arm costs,
select and register-pressure costs. The default miss-rate proxy is
min(p,1-p), not hardware branch predictor simulation. Supply a target estimate
or observed miss rate when available. It does not model instruction-level
parallelism, cache effects, speculative execution or full register allocation.

## Profile format (version 1)

```
LIBBRANCH 1 <fingerprint> <edge-count>
<source-block> <edge-slot> <count>
...
```

All integers are decimal unsigned values. The parser rejects malformed,
duplicate, out-of-range and trailing records and enforces a configurable
record limit. Profiles must contain exactly the original CFG edges; zero
counts are represented explicitly. Merges require matching fingerprints and
edge sets, and overflow throws rather than silently wrapping. The runtime
counter vector is not atomic; use one per thread or external synchronization.

## Integration boundaries

This package implements the nine algorithms on a portable executable CFG,
not direct integration with Shiba30, Cephyr, Dynamo, LibDSL, or a hardware
predictor. It deliberately keeps target code generation outside the library.
For integration, provide CFG import/export, native instrumentation lowering,
profile build-ID association, target cost configuration, analysis invalidation
and native section emission. No claim is made of performance improvements
until measured on representative production workloads.

## Test coverage

The regression suite exercises heuristic precedence, profile round trips,
invalid profiles, overflow, duplicate-successor edges, loop and irreducible
flow, infinite recurrent classes, unreachable nodes, stale analysis rejection,
constant folding, jump threading, if-conversion semantics and safety, cost
decisions, placement and section partitioning.
