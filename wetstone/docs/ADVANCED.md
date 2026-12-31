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
Multi-variable projection now chooses a low-cost elimination order based on
positive/negative coefficient pair counts. Explicit local comparison assumptions
are propagated. Budgets count eliminations/worklist operations and coefficient
scans, rather than arbitrary-precision bit complexity.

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

## Sparse symbolic heap and procedure calls

`symbolic-exec/HeapExec.hpp` defines `wetstone::symbolic::memory::execute`
and `execute_program`. Object identity, mathematical integer cell offsets,
and scalar values are distinct; cells contain scalar expressions or pointers.
The checked SSA profile recognizes:

- `Alloc(size)` with any positive mathematical integer extent, including
  symbolic extents. A sparse chronological write log is independent of the
  size of the allocation. Nonpositive sizes produce InvalidAllocation
  obligations. Optional allocation caps mark excluded paths incomplete;
  they default to disabled. `allocation_may_fail` models a nondeterministic
  null result in addition to the successful allocation.
- `AddressOf(symbol)` for globals supplied in the initial state. Global
  storage cannot be freed.
- Pointer addition/subtraction, equality/inequality, copy and parallel phi.
- `Load(pointer[,offset])`, `Store(pointer,value[,offset])`, `Free(pointer)`.
- Pure mathematical arithmetic, comparison, branch, assume, assert, return.
- Direct `Call(symbol,args...)` to functions in a supplied registry (or self
  recursion); frame-local SSA values and phi edges are independent while
  heap, globals and path formula are shared. Missing callees are incomplete.

Symbolic indexing splits into in-bounds, negative, and upper-bound cases
rather than enumerating every cell. Stores append symbolic index/value
pairs; loads read the latest matching write, with explicit non-alias guards
for newer writes. A residual uninitialized path is omitted only when exact
coverage or a definite matching write establishes initialization. Faults
retain the function, instruction and exact prefix path formula. Freed
object identities are never reused; null free is supported. Safety checking
requires SAT/UNSAT from the supplied solver, otherwise returns inconclusive.

```cpp
namespace H = wetstone::symbolic::memory;
H::Functions module;  // map function name to verified legacy SSA function
// module.emplace("main", main_function);
// module.emplace("helper", helper_function);
H::Limits limits;
limits.allocation_may_fail = true;
// auto run = H::execute_program(module, "main", {}, &solver, limits);
```

This is a sparse cell model, not a byte-accurate C ABI. It does not interpret
integer-to-pointer conversions, external calls, concurrent heap effects,
arbitrary native C layout or general separation logic. Exploration still
has instruction/state budgets; recursive and state-changing loops can be
inconclusive. Exact repeated block-entry states (including heap, frames,
environment and normalized path conjuncts) are subsumed; this closes
stuttering/finite-state loops without unrolling indefinitely. The result is a
safety reachability result, not a proof of termination or an enumeration of
all traces. Set `memoize_states=false` to enumerate traces within budgets.
Symbolic extent itself is not bounded.

## C11 concurrency

`concurrency/MemoryModel.hpp` and `concurrency/Values.hpp` implement bounded
execution enumeration over finite C11-style event graphs. The relation rules
target [N1570](https://www.open-std.org/jtc1/sc22/wg14/www/docs/n1570.pdf)
5.1.2.4 and 7.17.3–4, with the
[DR 406](https://www.open-std.org/jtc1/sc22/wg14/www/docs/summary.htm#dr_406)
coherence correction rather than the redundant visible-sequence restriction.

- All six C11 memory orders, including consume. The checker distinguishes
  synchronizes-with, carries-dependency, dependency-ordered-before and
  inter-thread happens-before. In particular a consume operation does not
  automatically order unrelated subsequent accesses.
- Atomic loads, stores, exchange, fetch-add/sub/and/or/xor, strong and weak
  compare-exchange (with separate validated failure ordering and observed
  expected operand), thread fences and signal fences. Atomic flags can be
  represented by exchange and store on a one-bit atomic location.
- Per-location modification order and all four atomic coherence constraints;
  RMWs must observe the immediate modification-order predecessor. C11 release
  sequences include same-thread writes and qualifying RMWs by other threads.
- An explicit witness for the single sequentially consistent order, respecting
  happens-before, modification order, the mixed-order load rule (7.17.3p6)
  and all three SC fence clauses (p9–11). This is not a substitution of the
  later C++ SC coherence rule. Consume thread fences have acquire fence
  semantics; signal fences introduce no inter-thread synchronization.
- Data-dependent writes and expected operands, guarded events, finite
  data-dependent addresses, per-location scalar widths (1–64 bits), explicit
  aliases of the same memory location, short-circuit evaluation and
  `kill_dependency`. Causal cycles in the justification of values, addresses
  and event activation are rejected; independent relaxed operations are not
  forced into an artificial global interleaving.
- Successful nonrecursive mutex lock/unlock and trylock, including spurious
  trylock failures, thread creation and joining. Explicit certified
  library-synchronizes-with edges admit other library synchronization events.
- Explicit partial sequenced-before, race and unsequenced-conflict
  witnesses; plain loads in defined executions must see their visible write.
  Undefined executions are diagnostic witnesses, not defined C outcomes.

### SDK example

```cpp
#include "concurrency/MemoryModel.hpp"
using namespace wetstone::concurrency::model;
Program p;
p.initial = {{"ready", 0}, {"data", 0}};
p.events = {
    {0, "data", Kind::PlainWrite, Order::None, 42},
    {0, "ready", Kind::AtomicWrite, Order::Release, 1},
    {1, "ready", Kind::AtomicRead, Order::Acquire},
    {1, "data", Kind::PlainRead}
};
p.events[3].guard = ValueExpr::read(2); // read data only if ready != 0
auto result = enumerate(p);
for (const auto& w : result.executions) {
    // w.active_events, w.observations, w.written_values,
    // w.reads_from, w.modification_order, w.sequential_order,
    // w.synchronizes_with, w.dependency_ordered_before, w.races, ...
    if (w.undefined_behavior()) continue;
}
```

By default event vector order within each thread defines sequenced-before.
Supply `Program::sequenced_before` for explicitly partial evaluation order
and `carries_dependency` for frontend-proven dependencies not expressed by
value terms. A frontend must represent indeterminately sequenced alternatives
as distinct input graphs (not as unsequenced actions). Aliases must name
canonical memory locations present in `initial`. For a successful
`ThreadCreate` or `ThreadJoin`, set the event's `peer_thread`; for other
library edges the caller must establish that synchronization actually occurs.
CAS failure observations supply the value for a frontend's writeback to the
source-level expected lvalue.

The API is a finite model checker, not a C source interpreter or a proof of
ISO conformance. The caller must lower source evaluation, object lifetimes,
pointer provenance, signed-overflow and other language UB, bit-field/overlap
layout, and indeterminate sequencing correctly. Bitvector expression
arithmetic is modular and does not infer C's type promotions. The constructive
causality policy is an explicit no-thin-air profile; C11 does not give a
complete executable specification of all thin-air cases. Actual asynchronous
signal delivery, condition-variable waiting, timed/recursive mutex runtime,
thread-local object lifetime and hardware/compiler lowering require external
models. Event and work budgets return `complete=false`; the default event
limit is 64 and the hard limit is 256. An incomplete result must not be used
to establish impossibility.

Run `make check-c11` for dedicated litmus regressions, including a differential
comparison of all-SC observations against a separate sequential interleaving
interpreter on 64 small programs.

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

The opt-in strict semantic IR SDK adds explicit target layout, typed modules,
instruction-point dominance and liveness, partitioned exceptional MemorySSA,
transitive effects, checked integer execution and rewriting, and WIR3 module
serialization. See [SEMANTIC-IR.md](SEMANTIC-IR.md) for executable semantics,
contracts, examples and limitations. WIR3 is not silently projected into
legacy single-function analysis.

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
its product encoding. Incremental keys now flatten shared dependency DAGs:
each ancestor's version, edge list and exact serialized product is included
once, avoiding exponential duplication of nested keys. WIR2 metadata and
the WIR1 body share a single decode item budget.

```sh
wetstone analyze input.wir
wetstone analyze-cached .cache input.wir
wetstone plugin ./my-analysis.so input.wir
```

## Component adapters

- Shiba30: structural CFG and verified LibIR SSA import; types and phi edges
  are imported, but signedness and overflow semantics require source/ABI
  evidence. Native `add_cfg_pass` and `add_ssa_pass` register analysis-only
  passes in Shiba30's pass manager. Frontend SDK clients can include
  `<shiba30/wetstone.hpp>` and call `frontend::enable_wetstone(plan)` to
  add an analyzed-stage diagnostic payload, without changing generated code.
- Dynamo: the native A04 `transfer` and `analyze` paths automatically use
  Wetstone's TypedInt abstract domain for pure modular SemExpr trees in a
  Libstone checkout. Definite operands use the authoritative evaluator;
  unsigned comparisons use interval transfer and select uses lazy evaluation.
  Unsupported/trapping pure transfers produce Top/Partial. Stateful/effectful
  trees retain the native engine. Standalone Dynamo can disable the bridge with
  `DYNAMO_DISABLE_WETSTONE_ANALYSIS`.
- KernIR: validated AST, binding, include and exported-symbol reference facts;
  no inferred full C memory effects.
- SequentIR: structural join graph import and reachability facts; linear
  resource semantics and cut execution are not claimed by this adapter.
- Henpeck: checked HOL export, independent claim replay and admission.
- MEMGraph: no matching tracked component was present in the pulled revision,
  so there is no consumer-specific adapter to validate.

The Dynamo scalar path is integrated into the native analysis entry points;
Shiba30's native stage and pass manager are opt-in. The other adapters remain
explicit SDK entry points, not automatic replacements for compiler semantics.

## Build and regression tests

From `wetstone/`:

```sh
make
make check
make check-advanced  # GMP and POSIX dlopen/pthreads
make check-c11       # C11 finite execution and differential litmus checks
make check-henpeck   # Firestone, Henpeck, SMTLIB2 and GMP
make check-adapters  # Shiba30, Dynamo, KernIR, SequentIR and vendored JSON
make check-core      # all ten baseline suites without CMake
make check-all       # full Make-based regression suite
```

The CMake build includes the optional advanced regression suite when GMP is
found, and consumer tests when `WETSTONE_BUILD_CONSUMER_TESTS=ON`.
`Wetstone::polyhedron` links the GMP libraries. POSIX SDK consumers use
`Wetstone::native` for thread/dynamic-loader linkage, and `Wetstone::c` for
the compiled C ABI. Installed CMake package config exposes the targets via
`find_package(Wetstone CONFIG REQUIRED)`. The baseline interface remains
usable without GMP if the optional polyhedral headers are not used.

Tests include strict/infeasible constraints, exact rational projection and
convex hull, CFG polyhedral reasoning, recursive IFDS/IDE with mismatched
returns, symbolic memory contents/faults, SC versus relaxed store buffering,
release/acquire message passing, linearized exchanges, typed wire roundtrip,
dynamic C plugin loading, persistence across cache instances and dependency
invalidation, shared dependency DAGs, parallel function analysis, Henpeck
certificate tampering and proof of safe unbounded symbolic extents, native
compiler analysis hooks, million-plus cell sparse storage, symbolic aliases,
procedure calls and recursion, exact loop-state subsumption, mixed
memory-order/fence/CAS/consume litmus tests, dynamic event graphs, mutex and
thread lifecycle synchronization, and CLI
smoke tests.
