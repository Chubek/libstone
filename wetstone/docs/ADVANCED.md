# Advanced Wetstone profiles

These extensions build on the original Wetstone infrastructure and the
first expansion. Profiles state the semantics they actually model.
Incomplete results, approximate conversion, and untrusted plugin products
must not be treated as proofs.

## Exact rational polyhedra

`abstract-interp/Polyhedron.hpp` implements finite conjunctions of strict and
nonstrict rational linear inequalities. It uses GMP's arbitrary-precision
rationals (headers and libgmpxx/libgmp). Fourier-Motzkin existential projection
is exact over the rational coordinates. Operations include feasibility,
entailment, inclusion, intersection, affine assignment (including self-use),
closed convex hull and constraint widening. For unbounded polyhedra the
homogenized hull is a sound closed-hull abstraction. Empty inputs preserve the
other domain. Exhausted elimination budgets return `std::nullopt` and
widening may drop undecided constraints.

```cpp
#include "abstract-interp/Polyhedron.hpp"
using namespace wetstone::ai::poly;
Polyhedron p;
p.add({{{0,1},{1,1}},5}); // x + y <= 5
p.add({{{1,-1}},-2});     // y >= 2
Budget b;
auto projected = p.project(1,b);
auto implied = projected->entails({{{0,1}},3},b);
```

`PolyhedralAnalysis.hpp` integrates the domain into a CFG worklist with
affine transfers, simultaneous edge-phi assignments, branch comparison
refinement, convex merges and widening. It assumes mathematical-integer
source semantics with a rational relaxation. Unsupported operations havoc
their result; typed modular, atomic and exceptional semantics are rejected.
Budgets count eliminations/worklist operations, rather than bit complexity.

## Recursive interprocedural analysis

`interprocedural/Tabulation.hpp` computes a finite exploded graph with facts
provided by the caller. A balanced relation is saturated by reflexivity,
normal edges, concatenation and call/return wrapping with exactly equal
callsite labels. Valid-prefix reachability then traverses balanced summaries
and unmatched calls. Recursive depth is unbounded; finite facts and graph
nodes ensure a finite summary relation. `tabulate_ide` expands a finite
fact/value domain and joins the resulting values; distributive flow functions
and finite join operations are the caller's IDE contract. A finite work budget
can produce partial results. The legacy call-string API remains available.

## Symbolic heap

`symbolic-exec/HeapExec.hpp` defines `wetstone::symbolic::memory::execute`.
Object identity, mathematical integer cell offsets, and scalar values are
distinct; cells contain scalar expressions or pointers. The checked SSA
profile recognizes:

- `Alloc(size)` with positive literal sizes up to a configured limit, or
  symbolic sizes split into bounded positive candidates. Unmodeled sizes
  mark the run incomplete unless excluded by the supplied solver.
- `AddressOf(symbol)` for globals supplied in the initial state.
- Pointer addition/subtraction, equality/inequality, copy and parallel phi.
- `Load(pointer[,offset])`, `Store(pointer,value[,offset])`, `Free(pointer)`.
- Pure mathematical arithmetic, comparison, branch, assume, assert, return.

Symbolic indexing splits every in-bounds case and two out-of-bounds cases.
Faults retain the exact prefix path formula: null, freed/dangling objects,
bounds, uninitialized cells, invalid free, and assertion violations. Freed
object identities are never reused; null free is supported. Safety checking
requires SAT/UNSAT from the supplied solver, otherwise returns inconclusive.
This is a cell model, not a byte-accurate C ABI, and does not model arbitrary
pointers, integer-to-pointer casts, external calls, allocation failure,
unbounded allocation, memory concurrency, or general separation logic.

## Concurrency

`concurrency/MemoryModel.hpp` enumerates reads-from and modification orders
for fixed-event litmus programs with literal atomic stores and exchanges.
It computes sequenced-before, release-sequence synchronizes-with and transitive
happens-before; rejects cycles and enforces write/write, write/read,
read/write and read/read coherence. Exchanges read their immediate
modification-order predecessor. All-SC atomics additionally require an
acyclic graph of happens-before, modification order, reads-from and
from-read constraints, admitting a total SC order. Plain accesses are used
to detect happens-before races; plain read values are not computed.
Mixed SC/weak atomic programs, fences, compare-exchange, data-dependent writes
and dynamic control are excluded. Results enumerate only the stated fragment;
work or event limits return an incomplete result. A racy execution is a
witness, not a well-defined C execution.

## Henpeck proof export and replay

`proof/Henpeck.hpp` translates the mathematical Int/Bool expression
obligation into a Firestone HOL judgment. It attempts existing checked
linear, automatic and finite tactics with a fresh axiom-free theory. It exports
the canonical theory and certificate; replay reconstructs the expected
judgment, rejects altered or noncanonical certificates and invokes the
same proof kernel as Henpeck. Henpeck's own `Session::admit` independently
accepts the certificate in a compatible theory. `HenpeckSolver.hpp` supplies
a solver adapter that replay-checks UNSAT certificates and concretely
evaluates SAT candidates, reporting Unknown when it cannot decide.
`PolyhedralProof.hpp` scales rational inequalities by positive common
denominators and exports checked claims about *integer* coordinates.

No claim is made that bounded search proves an unbounded property. No
unverified arithmetic certificates are accepted and operations whose
meaning differs from HOL mathematical integers (such as C division,
modular overflow and pointer arithmetic) are excluded from this bridge.

## Embedding, dynamic plugins, incremental analyses

`semantic-ir/TypedWire.hpp` serializes semantic WIR2 with typed values,
nested types, source metadata, effect annotations and exceptional targets.
`read_any` supports WIR1 and WIR2. The C ABI and CLI accept both. Standard
analyses flag exceptional/atomic lifetime reasoning as unsupported and CFG
facts include exceptional edges.

On POSIX, `sdk/plugin.h` defines a versioned C ABI with length-delimited
WIR2 input, a budget callback, text fact publication and dependency lookup.
`sdk/DynamicPlugin.hpp` uses dlopen and holds the library alive while its
registered callbacks exist. Native plugins must be trusted code; their facts
are never automatically marked verified. `sdk/Parallel.hpp` schedules
independent functions; pass callbacks must be thread safe.

`sdk/PersistentCache.hpp` provides exact content/version/settings/budget/
dependency keys and atomic file replacement for complete products. The hash
is a bucket name only; the full key must match. Cache storage must be trusted
or the product independently replayed. `sdk/Incremental.hpp` evaluates
declared dependencies and persists versioned serialized products, invalidating
downstream results when any input key or dependency product changes. There
is no generic serialization of arbitrary std::any objects; a producer owns
its product encoding.

```sh
wetstone analyze input.wir
wetstone analyze-cached .cache input.wir
wetstone plugin ./my-analysis.so input.wir
```

## Component adapters

- Shiba30: structural CFG and verified LibIR SSA import; types and phi edges
  are imported, but signedness and overflow semantics require source/ABI evidence.
- Dynamo: Wetstone's TypedInt abstract domain over pure modular SemExpr
  trees; definite operands use the authoritative Dynamo evaluator. Unmodeled
  operations return Top with incomplete status, and division traps are retained.
- KernIR: validated AST, binding, include and exported-symbol reference facts;
  no inferred full C memory effects.
- SequentIR: structural join graph import and reachability facts; linear
  resource semantics and cut execution are not claimed by this adapter.
- Henpeck: checked HOL export, independent claim replay and admission.
- MEMGraph: no matching tracked component was present in the pulled revision,
  so there is no consumer-specific adapter to validate.

These are real SDK entry points built against the consumer headers. They are
not automatic replacements of the consumers' existing analysis pipelines.

## Build and regression tests

From `wetstone/`:

```sh
make
make check
make check-advanced  # GMP and POSIX dlopen/pthreads
make check-henpeck   # Firestone, Henpeck, SMTLIB2 and GMP
make check-adapters  # Shiba30, Dynamo, KernIR, SequentIR and vendored JSON
```

The CMake build includes the optional advanced regression suite when GMP is
found, and consumer tests when `WETSTONE_BUILD_CONSUMER_TESTS=ON`.
`Wetstone::polyhedron` links the GMP libraries. The baseline interface
remains usable without them if the optional polyhedral headers are not used.

Tests include strict/infeasible constraints, exact rational projection and
convex hull, CFG polyhedral reasoning, recursive IFDS/IDE with mismatched
returns, symbolic memory contents/faults, SC versus relaxed store buffering,
release/acquire message passing, linearized exchanges, typed wire roundtrip,
dynamic C plugin loading, persistence across cache instances and dependency
invalidation, parallel function analysis, Henpeck certificate tampering,
the real Henpeck session, compiler adapters and CLI smoke tests.
