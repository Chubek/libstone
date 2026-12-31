# P8Code 0.1 (draft)

P8CC's portable typed intermediate code, derived from the supplied
[Pascal P8 design](spec/Pascal-P8-Spec.md) and its
[182-opcode ISA](spec/Pascal-P8-ISA.yaml). This is a new P8 implementation;
historical UCSD/P2/P4/P6 bytecodes are not interchangeable with it.

## Build and embed

Requires a C++20 compiler and the checked-out Dynamo canonical semantic headers.
The standalone build has no Lua, JSONCPP, external assembler or SMT solver
dependency. The checked-in catalogue is generated; regenerating it requires
Python 3 and PyYAML.

```sh
make check
build/p8code assemble examples/arithmetic.p8a build/arithmetic.p8
build/p8code verify build/arithmetic.p8
build/p8code run build/arithmetic.p8
build/p8code disassemble build/arithmetic.p8
build/p8code catalogue
build/p8code dynamo-model
build/p8code normalize examples/pure.p8a 0
```

Or configure: `cmake -S . -B /tmp/p8-build && cmake --build /tmp/p8-build &&
ctest --test-dir /tmp/p8-build --output-on-failure`. Installation exports
`P8Code::P8Code` via `find_package(P8Code CONFIG REQUIRED)`. For the aggregate
Libstone configuration enable `LIBSTONE_BUILD_P8CC=ON`.

C++: include `<p8code/p8code.hpp>` and use `Module`, `assemble`, `verify`,
`encode`, `decode`, `load_verified`, `Interpreter`, `lift_pure`,
`normalize_pure`. The library also installs `<p8code/p8code.h>`: a C11 ABI
with opaque immutable module handles, caller-owned error buffers, two-pass
object serialization and scalar bit-pattern arguments/results. A verified
module is not a host capability grant. There are no native imports, process
execution or raw-address conversions in this release.

## What Dynamo actually does

- `numeric.hpp` constructs real `dynamo::sem::OperationDecl` and
  `SemanticModel` entries for the modular bitvector kernels, including signed
  and unsigned comparisons; the exported JSON is a genuine
  `dynamo.semantic-model/v1` document.
- The P8 interpreter evaluates eligible numeric operations using Dynamo's
  canonical `sem::eval`. P8 checks overflow and division traps around the
  modular kernels, and keeps full-width shift counts. This distinction is
  essential: an unrestricted Dynamo modular identity is not a checked P8
  identity.
- `lift.hpp` lifts verified, effect-free, single-block scalar functions to
  actual Dynamo semantic expressions and produces replayed
  `dynamo.normalization/v1` certificates. Only total wrapping arithmetic,
  bitwise operations, comparisons and non-effectful stack operations are
  admitted; checked/saturating arithmetic, calls, drops of owners, control,
  suspension and host effects are excluded. This is a lift/certificate API,
  not a claim that arbitrary P8 bytecode has been optimized or proved.
- P8's own typed CFG/loan/region verifier remains authoritative for P8.
  The generic Dynamo scalar stack profile does not model P8 linear ownership.

## Executable scope

The complete draft instruction catalogue (all 182 original numeric codes and
16 profile declarations) is generated into `isa.hpp`. The structural codec
can encode/decode every declared instruction's operand schema. **Executable
support is narrower**. `p8code catalogue` identifies each supported opcode;
**107** are currently implemented. The verifier rejects unsupported opcodes
and unsupported required profiles, including in unused functions.
No unimplemented opcode is interpreted as NOP.

| Profile | Operational support in this release |
|---|---|
| core | Fixed-width bool/int8/16/32/64, constants, checked/wrap/sat arithmetic and comparisons, checked ranges/conversions, typed blocks and joins, local slots, direct calls/tail calls, records and discriminator-refined recursive ADTs. |
| own | Linear boxed values, explicit move/drop/replace, whole-place shared/exclusive/initialization loans and one-level reborrow; region allocation sites, sequential buffers, bounded fat slices including disjoint split/join. |
| higher_order | Heap closure environments with by-value captures, Fn/FnMut/FnOnce modes, borrowed and owning calls, explicit upvalue reads/moves/replacements. |
| async | Inert future construction, persistent typed frame slots, exact-stack await, verified resume table, cooperative yield, virtual monotonic timers. Explicit continuation chain; no suspended C++ call stacks. |
| csp | Typed bounded nonblocking FIFO send/receive, explicit sending endpoint cloning, close/drain, unsent payload returned in full/closed status; zero-capacity endpoints do not commit without an offer. |
| other profiles | Recognized structurally where possible; not executable. |

Important boundaries:

- No general lexical-depth evaluator, stack closures, shared capture cells,
  witness dispatch, indirect field/index places, arbitrary drop hooks, or
  exception unwind. Fixed 0–63 ordinal sets are supported; no general set domains, float, enum, vector or character model yet.
- Only whole-storage borrows, with ephemeral loan/slice/place values confined
  to one CFG block and one activation. Reference data cannot be encoded in
  constants, returned, stored in ordinary values or cross suspension.
  Reborrow/split is one level; nested projections and general lifetime
  inference are future work. Region allocation sites are single-use per
  active region, reset at exit. Owners must be explicitly discharged before
  normal return, except retained borrowed-closure captures. REG.LEAVE
  explicitly destroys its initialized scratch storage after loan checks.
- Async is a deterministic single-chain scheduler with a virtual clock, not a
  multithreaded runtime, OS event reactor or full structured-concurrency
  implementation. No nursery/spawn/join/cancel, generator or external waker
  API yet. Fuel failure traps and destroys the owned continuation chain.
- CSP is nonblocking only: no rendezvous pairing, async offers, atomic select,
  actor mailboxes, Pi-calculus name mobility or session protocols. Endpoint
  payload graphs exclude endpoint values, executable captures and futures.
- No TLS/task-local migration, atomics/locks, regex/shell execution, managed
  GC, host capability imports, native/AOT backend, linker/relocations,
  legacy dialect translators or Pascal source frontend yet.
- The object layout is a concrete **draft subprofile**, not the final ABI
  described in the design. Additional sections/types will need independent
  conformance work. See [FORMAT.md](FORMAT.md).

## Compiler-side literal helpers

`literals.hpp` includes a bounded, capture-free Thompson byte-regex compiler
with explicit work budgets and leftmost-longest byte-offset search. Its subset
supports groups, alternation, quantifiers, byte classes and anchors; no
backreferences, lookaround or Unicode/capture semantics. It also provides a
pure `CommandTemplate::bind` API whose arguments are either fixed strings
or whole argument slots. Metacharacters in a supplied argument remain ordinary
argv bytes, and NUL is rejected. Neither helper uses a shell or starts a process.
These APIs are available to P8 compiler frontends; their descriptors are not
yet wired into the P8BC constant pool or RX./CMD./PROC. instruction execution.

## Verification and resource model

Every execution re-verifies the module, including unused functions. Typed
block signatures are exact; a branch may forget a sum refinement but cannot
invent one. Joins require matching initializedness, allocated region sites and
ownership state. Unreachable blocks are rejected. Only Copy scalars can be
implicitly copied or popped; aggregates are conservatively linear. Owners
move through call boundaries and cannot be duplicated. Intra-frame loan
conflicts are checked by slot identity, and unresolved loan descendants cannot
be ended or cross a block edge. The reference evaluator uses semantically
typed values and no host address reconstruction. Fuel, call/continuation
depth, frame and aggregate limits bound execution; the parser bounds bytes,
section counts, operands and inline type depth.

The verifier and reference interpreter are not a mechanized proof of the whole
P8 design. Runtime quota/bounds/arithmetic failure is a structural trap, not
a recoverable language exception. The C boundary only admits canonical scalar
values; C++ can inspect returned owned aggregates.

## Examples

- `arithmetic.p8a` checked i32 calculation.
- `pure.p8a` modular scalar expression suitable for Dynamo normalization.
- `async.p8a` nested future plus cooperative yield with explicit persistent
  frame and resume descriptors.
- `channel.p8a` nonblocking channel send, close and drain.

See the conformance test for recursive sums, FnMut capture replacement,
region allocation, exclusive reborrowing, buffer slices and malformed
P8BC inputs.
