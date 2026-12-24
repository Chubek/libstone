# Advanced CCINT reference

All 25 extensions are header-only C++20, included from
`<Weighstone/CCINT.hpp>` and the existing `Weighstone::Weighstone` target.
They build on the repository's exact Boost.Multiprecision-based `BigInt`,
`Rational`, `BitVector`, `Interval`, `Polyhedron` and `AffineMap`.
They are algorithms and reusable numerical domains, not compiler IR
transformations. The consuming frontend supplies CFG/SCC/alias facts,
language semantics and the source of each assumption.

## Public headers

| Header | Implemented entry points and scope |
| --- | --- |
| IntegerSemantics.hpp | `IntegerSemantics`, `evaluate_integer`, `integer_shift`, `encode_integer` |
| AbstractBitVector.hpp | `AbstractBitVector`, `range_known_bits`, `abstract_evaluate` |
| WrappedInterval.hpp | Canonical unions of modular interval parts; meet, join, wrapped transfers |
| ReducedProduct.hpp | Unsigned-representative congruence + wrapped ranges + bit facts, bounded reduction |
| BitWidth.hpp | `unsigned_bits`, `signed_bits`, `required_bits`, `can_narrow` |
| ConstantFold.hpp | `fold_integer`, `fold_compare`, `fold_convert`, `fold_select` |
| ScalarEvolution.hpp | Affine initial value and constant step; evaluation, scaling, ranges |
| InductionVariable.hpp | `SSAArithmeticMap`, `recognize_induction`, `prove_induction_valid` |
| TripCount.hpp | `exact_trip_count`, `TripCountFormula`, `machine_trip_count` |
| StrengthReduction.hpp | `multiply_by_power_of_two`, `divide_by_power_of_two` |
| BoundsProof.hpp | `prove_index_bounds`, `prove_byte_bounds` |
| DifferenceBounds.hpp | Exact integer DBM closure, interval query, implied constraints, join/meet/forget |
| Octagon.hpp | Coherent signed-node integer octagons, tight unary/strong closure, join/meet |
| AffineEqualities.hpp | Rational equality RREF, implication, meet, affine-hull join, forget |
| IntegerProjection.hpp | `project_integer`, `strengthen_box`, `project_finite` |
| Presburger.hpp | Boolean linear/divisibility formulas, finite quantification, periodic one-variable unbounded decisions, affine existential solving |
| IntegerLattice.hpp | `smith_normal_form`, `row_hermite_normal_form`, `solve_integer_system` |
| DependenceSolver.hpp | `build_dependence_relations`, `prove_independent` |
| ScheduleLegality.hpp | `prove_schedule_legal`, `prove_parallel_schedule_axis` |
| ParametricPolyhedron.hpp | Exact parameter binding; coordinate/parameter projection |
| FloatingPoint.hpp | Binary16/32/64/128 and configurable binary formats, exact rational rounding, operations, FMA, conversion |
| Equivalence.hpp | `prove_affine_equivalence`, modeled outcome equivalence, finite machine expression evaluation |
| ProofCertificate.hpp | `certify_unsat`, `certify_universal`, independently checked linear combination evidence |
| Counterexample.hpp | `ProofStatus`, `prove_universal`, `integer_witness`, `verify_counterexample` |
| QueryCache.hpp | Bounded deterministic LRU keyed by exact revision/query/semantics/assumptions/budget |

## 1. Machine integer contracts

Select a width (1 to 1,048,576 bits), signedness, overflow policy, exceptional
policy and shift-count policy. Signed arithmetic uses mathematical signed
representatives; unsigned uses nonnegative representatives. Defined results
are encoded back into the fixed width. Overflow may wrap, saturate, trap,
produce poison, or be undefined. Division is truncation towards zero;
zero divisor follows the independent exceptional policy. For non-total
policies a quotient overflow also invalidates the paired remainder
operation. Saturating division clamps an out-of-range quotient; remainder
of the signed minimum by -1 is zero for total policies.

Shift counts are nonnegative mathematical integers in `integer_shift`;
the generic binary `evaluate_integer` takes the count from the operand's
unsigned bit pattern. Overshifts may be invalid, totalizing (matching
CCINT's legacy `BitVector` shifts), or reduced modulo the width. The optional
negative-left-shift rejection flag is distinct from overflow handling.
Arithmetic right shift sign-extends the bit pattern; logical right shift
does not. These are explicit modeled contracts, not an automatic model of
every C, LLVM, Java or hardware instruction.

```cpp
#include <Weighstone/CCINT.hpp>
using namespace weighstone::ccint;
IntegerSemantics policy{8, Signedness::signed_integer, OverflowMode::poison};
auto result = evaluate_integer(policy, IntOp::add,
                               BitVector(8,127), BitVector(8,1));
// result.status == IntStatus::poison; result.value is absent.
```

`fold_integer` takes already evaluated operand outcomes in left-to-right
order. It propagates nondefined status rather than inventing a constant.
`fold_select` observes only the selected branch after its one-bit condition
is defined. `fold_convert` converts mathematical value under the destination
overflow policy; raw bit reinterpretation uses the existing BitVector APIs.

### Abstract machine values

Wrapped intervals are inclusive unsigned representatives. Mapping a finite
mathematical interval modulo the width splits at the wrap point; a span
covering the entire modulus becomes top. Transfers use interval
overapproximations, and widening unions exceeding 64 parts collapse to top.
Meet retains exact part intersections (no widening cap). Signed hulls split
at the sign bit. `AbstractBitVector` intersects these ranges with known bits,
combines prefix-derived bit facts, implements modular arithmetic and bitwise
transfers, and supports truncation and extensions. The concrete
`contains` predicate tests both ranges and masks. Abstraction is conservative
and need not detect every contradiction.

`ReducedProduct` adds congruences over unsigned representatives, tightens
intervals to matching residue endpoints, and enumerates affordable residues
to improve range, congruence and bit facts. After modular arithmetic the
congruence modulus is reduced by gcd with the machine modulus, including the
exact singleton case. `abstract_evaluate` examines every represented operand
pair when affordable; `complete` means that enumeration finished, not that
the resulting abstract union has no extra values. Otherwise it uses sound
known-bit/modular and mathematical interval transfers, separating exceptional
statuses from may-defined result bits. Large abstract div/rem/shift sets
can conservatively fall back to top with potential exceptions. Never infer
lack of overflow or exceptions from an unavailable proof.

`required_bits` uses proven mathematical hulls and returns no answer for
unknown, empty or incompatible unsigned bounds. `can_narrow` proves that
truncation followed by matching sign/zero extension restores all represented
values. It does not by itself permit narrowing intermediate operations.

## 2. Loop reasoning and compiler adapters

`ScalarEvolution` denotes `initial(parameters) + step * ordinal` with
nonnegative mathematical ordinals. Steps are integers; adding/subtracting
recurrences or multiplying by constants preserves this grammar.

`SSAArithmeticMap` is a frontend-independent record set, not a particular
compiler's IR. For induction recognition the adapter must establish a
two-edge phi (preheader then latch), invariance of the initial value,
dominance and that the latch actually computes the stated update. Constants
are mathematical values interpreted under the supplied policy. A machine
recurrence is conditional on range preservation.

`exact_trip_count` covers <, <=, >, >=, == and != guards. It returns an
arbitrary-precision iteration count or mathematical nontermination. The
symbolic formula evaluates after parameter binding; for monotonic inequality
guards it also computes a conservative interval of possible finite counts,
not a proof of termination. `machine_trip_count` requires the final update
at ordinal n to remain representable. It returns Unknown rather than
assuming a mathematical nonterminating recurrence behaves identically in a
machine.

Power-of-two strength reduction returns a proposed shift and proof status,
not modified IR. It checks representable factors, width, left-shift
legality and no-overflow where required. Signed division with negative
operands is not replaced by arithmetic right shift (except division by 1)
without a rounding proof. An optimizer owns profitability, instruction
selection, side effects and preservation of evaluation order.

## 3. Relational domains and integer lattices

`DifferenceBounds` stores optional exact integer bounds on x-y, using
the empty string to denote the distinguished zero. Floyd-Warshall closure
detects negative cycles. Meet takes pointwise minimum then closes; join
uses pointwise maximum of closed matrices; forgetting keeps constraints
between other variables. The default dimension budget is 256.

`Octagon` represents ±x±y <= c with signed-coordinate pairs. Coherent
constraints, shortest-path closure and integer-tight unary/strong
strengthening establish valid relational bounds. It detects integer
inconsistency in coupled parity cases and supports meet and join.
Default dimension 64 (maximum 128).

`AffineEqualities` represents rational affine subspaces over named
coordinates. RREF gives canonical independent equations and implication;
meet adds equations, join computes the intersection of augmented equation
row spaces (the affine hull), and forget eliminates one coordinate through
linear combinations; affine assignment computes the exact rational image, eliminating or inverting the old variable as appropriate. Rational inconsistency implies integer inconsistency,
but rational feasibility does not imply integer feasibility. Use the
integer lattice solver for that.

`smith_normal_form(A)` returns D, U, V satisfying D=U*A*V, U and V
unimodular, nonnegative diagonal and divisibility of successive nonzero
pivots. `row_hermite_normal_form` returns H=U*A with positive leading
pivots in increasing columns, reduced entries above pivots and trailing
zero rows. They use Euclidean elimination, exact arithmetic and explicit
step/dimension/coefficient budgets; exhausted operations discard partial
normal forms. `solve_integer_system` checks divisibility of transformed
RHS coordinates and gives a particular integer solution plus a basis of
the integer kernel, or inconsistent/unknown.

## 4. Integer projection, Presburger and proof queries

Projection uses integer-strengthened Fourier-Motzkin elimination.
When all coefficients on one bound direction are unit (or one direction is
absent), eliminating that coordinate is integer-exact. Otherwise the result
is an explicit overapproximation: emptiness can be used, but feasibility
cannot be inferred from its solutions. `strengthen_box` uses projections
to add safe relationally derived unary bounds to a polyhedron.
`project_finite` enumerates the strengthened finite domain then deduplicates
projected points; it retains holes and returns incomplete rather than a
partial set masquerading as exact.

`PresburgerFormula` supports affine comparisons/equalities, divisibility
by positive constants, conjunction, disjunction, negation, and existential
or universal quantification. Bounded quantifiers evaluate exactly with
short-circuiting. A single unbounded variable with quantifier-free body and
other coordinates bound is decidable by partitioning at all affine roots
and checking one divisibility residue period in each interval. General
nested unbounded quantification remains Unknown unless the caller provides
a trusted backend; no external ISL or SMT solver is linked. The separate
affine existential procedure uses integer lattice consistency, concrete
witnesses, elimination and enumeration.

New proof APIs keep a stronger distinction from the legacy `Verdict`
(all-false versus mixed-domain unknown):

- `Proven`: the stated obligation holds for every admitted point.
- `Refuted`: for universal linear and schedule queries, a concrete feasible
  violation is returned. The old all-false meaning is not silently reused.
- `Unknown`: no sound proof or checked counterexample was established.
- `Unreachable`: the input domain was proved empty.

`ProofCertificate` constructs nonnegative integer combinations of original
inequalities deriving a constant contradiction. The independent verifier
recomputes the combination and rejects negative multipliers or incorrect
dimensions. For a universal equality, both negated branches are checked.
These are rational-style linear certificates valid over the integer domain;
integer-only modular contradictions may need a different certificate and
the producer returns no certificate in those cases. A certificate is not
fabricated from an inconclusive verdict. `Counterexample` validates
every returned violating point against the unmodified original domain.

## 5. Symbolic memory reasoning

`ParametricPolyhedron` declares ordered iteration variables and distinct
parameters, substitutes all bound parameter values exactly, and provides
integer projection for feasible coordinates or parameter values.

An `AffineAccess` specifies element-coordinate affine maps and read/write
mode. Distinct nonempty object IDs must be proven nonaliasing; equal IDs
must describe the same coordinate system. `build_dependence_relations`
constructs symbolic source/target coordinate pairs with equal addresses,
original lexicographic iteration order (then access-list order), and at
least one write. It enumerates relation branches, not loop iterations.
Missing alias identity or resource limits returns an incomplete relation
set and no usable partial results. Conditional accesses, non-affine
addresses, and non-memory effects need additional conservative constraints;
the host owns the completeness of its supplied access set.

```cpp
using namespace weighstone::ccint;
auto i = LinearExpr::variable("i");
auto n = LinearExpr::variable("n");
ParametricPolyhedron domain({"i"}, {"n"});
domain.add({n, Relation::greater_equal, 1})
      .add({i, Relation::greater_equal, 0})
      .add({i-n, Relation::less_equal, -1});
auto bounds = prove_index_bounds(domain.joint(),
    AffineMap({"i","n"}, {i}), {n});
// bounds.status == ProofStatus::Proven
```

`prove_byte_bounds` checks nonnegative offset and length and
offset+length <= allocation. It does not establish allocation lifetime,
physical storage, permission or pointer provenance.

`prove_schedule_legal` verifies explicit per-access affine schedules by
excluding all relations with an earlier target timestamp or illegal equal
timestamp. It can preserve the original access order as a final tie-breaker.
`prove_parallel_schedule_axis` first verifies the schedule then requires
no dependence with equal outer prefix and different selected axis.
A concrete witness refutes legality; incomplete proofs remain Unknown.
No automatic schedule synthesis, loop rewriting or profitability decision
is hidden in these APIs.

## 6. Binary floating point

`FloatValue` uses explicit sign, exponent and fraction bitfields, including
subnormal numbers, signed zeros, infinities and NaNs. Supported formats
have 2..15 exponent bits and 1..1024 fraction bits; helpers select binary16,
32, 64 and 128. Finite values decode to exact `Rational`. `round_float`
encodes using exact quotient/remainder and the chosen rounding mode
(nearest ties to even, toward zero, toward positive or negative infinity).
It tracks overflow, underflow (tininess after rounding), inexact,
divide-by-zero and invalid flags. Binary +, -, *, /, conversion, compare
and fused multiply-add are implemented; FMA rounds once after the exact
product and sum. Unordered NaN comparison returns no ordering. NaNs are
canonicalized; signaling NaNs raise invalid. This does not claim IEEE
payload propagation, transcendental functions, square root, decimal
formats or host FP environment management.

## 7. Equivalence and caching

`MachineExpr` is a small explicit machine-integer expression tree.
`prove_machine_equivalence` checks every point of the exact **independent
product** of supplied wrapped interval domains within the point/step/depth
budget. It compares defined bitvector outcomes or modeled exceptional
statuses; flags can additionally be compared. A differing point is returned
as the witness. Unknown evaluation or a limit cannot prove equality.
Compiler side effects, timing, nondeterminism, refinement ordering and
actual language semantics must be checked separately. For mathematical
affine equality, `prove_affine_equivalence` uses the relational proof API.

`QueryCache<T>` is a bounded LRU. A key uses exact revision, query,
semantics, assumptions and budget strings supplied by the adapter. Use
canonical encodings rather than ambiguous concatenation or only hashes;
do not recycle a revision for a modified IR. The cache may store Unknown
under the original budget but cannot reuse it at a different budget unless
the caller explicitly uses that same key. Invalidate affected snapshots
after rewrites. The cache is not thread-safe; a shared host must synchronize.

## Verification and limits

```sh
cmake -S weighstone -B build-weighstone -DWEIGHSTONE_BUILD_TESTS=ON
cmake --build build-weighstone --parallel
ctest --test-dir build-weighstone --output-on-failure
```

The two extension suites exercise small-width exhaustive semantics and
abstract transfers, signed-stride and overflow cases, finite binary16
round-trip enumeration and binary32 native differential arithmetic,
625 small 2x2 Smith/Hermite identities with unimodularity and known
solutions, relational projection, quantified reasoning, independently
checked certificates, concrete counterexamples, schedule legality and
cache invalidation. The existing suites remain enabled, and each public
header is compiled in an independent translation unit.

Numerical work limits bound chosen dimensions, elementary operations,
candidate points/relations, or recursion/steps as documented. They are
not a global wall-clock, memory, coefficient-size or thread-safety
guarantee over all APIs. The symbolic solver does not hide third-party
process calls. Complete general unbounded Presburger solving, external
SMT/ISL integrations, concrete compiler-specific adapters and automatic
schedule synthesis are distinct future work, not implied by these
implemented local numerical algorithms.
