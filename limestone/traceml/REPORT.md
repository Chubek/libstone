# TraceML implementation and verification report

TraceML now provides three reusable execution interfaces: the original
MetaKrivine/C99 source semantics, a resumable CESK-Theta tape engine, and
verified structured trace IR with portable and AMD64 scalar executors. The six
workers developed in separate Git worktrees. The [baseline audit](COORDINATION/BASELINE.md),
[architectural contract](COORDINATION/CONTRACT.md),
[dependency graph](COORDINATION/DEPENDENCIES.md),
[implementation ledger](COORDINATION/STATUS.md), and
[IPC record](COORDINATION/messages.jsonl) describe the work and its boundaries.

## Follow-up: automatic native replay and bridges

The tape engine can now execute recorded AMD64 scalar segments automatically
(`native_loops`) and record alternate paths from repeated side exits
(`bridge_threshold`). Native and prebound segments can alternate inside one
recorded path. Native guard exits publish the exact committed guest prefix:
live operand cells and depth, lexical store updates, flag, output, and resume
PC. The rest of the machine state stays live across the native boundary,
including caller stack cells and tags, environments, continuations, heap and
closure records. Native calls, allocation, and tagged-value arithmetic are
outside the scalar emitter; those steps still run through the CESK kernel.

The typed frontend now lowers booleans, floats, tuples, records and tagged
unions to CESK and converts their completed results to language values. It
also checks recursive lambda bindings, mutation of evaluated bindings,
and exhaustive match arms. The legacy source evaluator and pure C99
path retain their prior contract.

The new differential test compares entire states, side-exit records, GC
counts, and guest steps across interpreter, prebound replay, and native
replay. It also checks precise suspension, callback timing, and fault
diagnostics. See the [runtime documentation](README.md#cesk-theta-loop-metatracing)
for the options and fallback rules. The follow-up build passed all 19
TraceML tests; the full Limestone run passed 92 of 93 tests, with the same
installed Wasm consumer failure. The sections below describe the original
six-worker integration and its measured benchmark.

## Implemented and verified

| Area | What is executable |
| --- | --- |
| Frontend and lowering | The original lexical call-by-name evaluator and generated C99 path. The new monomorphic TraceLambda IR supports integer computations, higher-order functions, structured control, and explicit strict lambdas. Its verifier accepts externally constructed modules; its lowering emits executable CESK tapes and PC-to-source provenance. |
| Machine and runtime | Dynamic storage with configurable compatibility limits, tagged aggregate and closure references, typed mark/compact reclamation, tail calls, checked arithmetic, integer foreign callbacks, terminal guest exceptions, and owning resumable checkpoints. |
| Metatracing | Automatic prebound-handler replay still executes hot CESK loops. A separate recorder builds verified structured iterations from real CESK steps. The portable IR executor and optimizer preserve faults, observable effect ordering, guard recovery, and operation budgets. |
| Native execution | `jit::compile` emits AMD64 System V machine code for verified straight-line integer/Boolean operations, checked fixed-slot accesses and guard exits. Code lifetime is owned by an immutable handle. Guard recovery validates destinations before writing. Unsupported instructions are rejected. |
| Embedding | Opaque C tape handles, version and feature inquiry, structural verification, portable execution, bounded little-endian tape serialization, optional Python `TraceTape`, and a standalone pure-C99 module verifier. [Embedding examples](EMBEDDING.md) document the interfaces. |

## Validation

The integrated GCC 16.2.1 Release build used compatible EquinoxNG and MetaTk
source directories to provide Tunah's required dependency interfaces:

```sh
cmake -S limestone -B build/traceml-release \
  -DCMAKE_BUILD_TYPE=Release \
  -DLIMESTONE_BUILD_TESTS=ON \
  -DLIMESTONE_BUILD_PYTHON_BINDINGS=ON \
  -DLIMESTONE_BUILD_TRACEML_BENCHMARK=ON \
  -DLIBSTONE_EQUINOX_NG_SOURCE_DIR=/path/to/compatible/equinox-ng \
  -DLIBSTONE_METATK_SOURCE_DIR=/path/to/compatible/metatk
cmake --build build/traceml-release --parallel 6
ctest --test-dir build/traceml-release --output-on-failure
```

- **17 TraceML tests passed**, including Python tape embedding and AMD64
  differential testing. The AMD64 test executed emitted native code.
- **90 of 91 Limestone CTests passed**, including the C ABI symbol gate and
  MachineIR tests. The installed Wasm consumer failed because its fixture
  references `wasmutils/WASM-Core2.hpp`, which is absent. Independent consumers
  compiled and ran the TraceML native example and tape C API using the
  installed CMake package. The `TraceMLRuntime`-only component also compiled
  and ran its verifier with strict C99 and no C++ library linkage.
- Scoped ASan/UBSan and strict warning builds passed for runtime, lowering,
  structured trace, native host code and ABI tests as detailed in the worker
  messages. The generated machine code was executed but is not instrumented
  by C++ sanitizers. The [validation guide](docs/validation.md) records the
  vendored DParser UBSan exclusion required for the CMake sanitizer run.
- The Unix-domain socket and atomic fallback mailbox both passed a protocol
  smoke check covering sequencing, receipt and unread-message tracking.

### Measured benchmark

One Release run of `build/traceml-release/traceml-w6-bench` measured a
10,000-iteration countdown (70,005 guest steps per run), with three warmup runs
per tier and nine alternating samples of 20 runs. On a shared Intel Core
i7-11700K Linux host, the medians were **8.599 ns/guest step** for the
interpreter and **7.645 ns/guest step** for portable prebound replay. Timings
include recording and trace installation. There is no native performance
measurement or general speedup claim.

## Experimental, incomplete and deferred

- The value-construction model can describe booleans, floating-point and
  aggregate values, while executable TraceLambda lowering is still limited
  to monomorphic integers and functions. Source-level recursive types,
  aggregates, mutation, foreign syntax, and catchable exceptions are deferred.
  CESK tapes already have mutation and can express recursive calls manually.
- Typed reclamation is unavailable for legacy numeric closure aliases or
  pressure-mode runs with foreign callbacks. Checkpoints are in-process and
  restart profiling; they are not serialized execution snapshots.
- Structured replay of recorded loops is explicit and currently limited to
  raw integer CESK state. Function/recursive hotness, promotion, side-exit
  bridges, cache invalidation across runs and virtual-object optimizations
  remain deferred. Source execution events and runtime-call trampolines
  remain distinct from executable trace tiers.
- The native compiler's direct AMD64 emitter is a bounded backend. It does
  not lower through general LibStone MachineIR selection and allocation,
  emit native loops or helper calls, or restore arbitrary CESK continuations
  and heap state. The portable runner remains available for unsupported IR.
- The C/Python tape surface is limited to baseline integer tapes. Native
  compilation, typed state, suspension, foreign registration and serialized
  trace artifacts are not exposed through that ABI.

The next integration priority is a single typed-state and safepoint contract
shared by CESK, structured traces and native code. It enables automatic trace
dispatch, differential side-exit testing through the same execution entry
point, general backend lowering and an embedding ABI extending beyond raw
integer tapes. Expand the benchmark once those tiers can execute equivalent
workloads with separate startup, compilation, allocation and exit metrics.
