# P8Code 0.2 (draft)

P8CC's portable typed intermediate code, derived from the supplied
[Pascal P8 design](spec/Pascal-P8-Spec.md) and its
[183-opcode ISA](spec/Pascal-P8-ISA.yaml). This is a new P8 implementation;
historical UCSD/P2/P4/P6 bytecodes are not interchangeable with it.

## Build and embed

Requires a C++20 compiler and the checked-out Dynamo, Machina and MLVM sources.
The standalone build has no Lua, JSONCPP, external assembler or SMT solver
dependency. The checked-in catalogue is generated; regenerating it requires
Python 3 and PyYAML.

```sh
make check
build/p8code assemble examples/arithmetic.p8a build/arithmetic.p8
build/p8code verify build/arithmetic.p8
build/p8code run build/arithmetic.p8
build/p8code optimize build/arithmetic.p8 build/arithmetic.opt.p8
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
`encode`, `compile_object`, `decode`, `load_verified`, `optimize`, `Interpreter`, `lift_pure`,
`normalize_pure`. The library also installs `<p8code/p8code.h>`: a C11 ABI
with opaque immutable module handles, caller-owned error buffers, two-pass
object serialization and scalar bit-pattern arguments/results. A verified
module is not a host capability grant. The standalone VM and C ABI grant no native imports or process execution;
C++ embeddings can supply explicitly authorized HostServices. Raw-address
conversions are not supported.

[`CAL.HOST`](FORMAT.md#02-extension-descriptors) provides fixed-signature
clock and byte-stream operations. C++ embedders can grant individual
intrinsics through `HostServices::intrinsics`, using their own callbacks or the
adapters in `<p8code/host_intrinsics.hpp>`. For example:

```cpp
p8code::HostServices host;
using I = p8code::HostIntrinsic;
host.intrinsics.emplace(I::stdout_write_byte,
                        p8code::make_host_intrinsic(I::stdout_write_byte, stdout));
auto execution = p8code::Interpreter(module, {}, &host).run();
```

The adapters use the supplied `FILE*` and do not close it. The embedder
chooses the stream mode and observes normal libc buffering and blocking
behavior. Grant the corresponding flush intrinsic separately if a guest needs
to request a flush. The clock adapter's monotonic origin is its creation time.
`p8code --host-intrinsics run INPUT` opts into all seven operations using the
standard C streams and host clocks; this is also available to C++ embedders as
`p8code::standard_host_services()`.

## Execution and object emission

`Interpreter`, `p8code run` and the C ABI automatically use Machina for
supported synchronous functions. The P8 verifier always checks the typed
module first. Machina runs a word-level CFG derived from that function,
with one P8 fuel step per transition. The P8 runtime handles direct calls
between frames, including calls between the two engines.

The Machina profile supports Boolean and integer frame values, stack
reordering, scalar lexical locals and unprojected frame places, arithmetic,
conversions, checks, two-way branches, returns and explicit traps. Functions
can return at most one scalar; a direct call in Machina can take at most eight
scalar arguments. Unsupported instructions or function shapes use the reference
runtime for that frame. These include suspendable functions, captures,
projections, globals, host operations, exception handlers, tail calls, case
tables, unsigned 64-bit division/remainder and checked or
saturating 64-bit multiplication.

`p8code::compile_object(const p8code::Module&)`, available from
`<p8code/compiler.hpp>`, verifies executable P8Code and uses MLVM's bytecode
encoder for its instruction stream. P8 supplies its LEB operands and
container metadata. The result is canonical P8BC with the same bytes as
`encode` on a verified module. `encode` remains a structural codec and can
serialize declarations outside the executable profile.

## Bytecode optimization

`p8code optimize INPUT OUTPUT` reads assembly or P8BC and writes verified P8BC.
The C++ equivalent is `p8code::optimize(Module)`, which returns a verified
module and rejects invalid input using the ordinary verifier.

The optimizer folds block-local scalar literals through the interpreter's
arithmetic, bitwise, comparison, shift, and conversion semantics. It removes
`NOP`, scalar literal/discard pairs, and integer operations with a proven
right-hand identity. Checked operations that would trap stay in executable
code, even when their result is discarded. Folds must fit in the original
encoded space and use an immediate or an existing constant-pool entry.

The passes preserve block inputs, terminators, and all descriptors, including
case tables, handlers, and resume targets. They do not propagate values across
blocks, remove CFG edges, or move effects, ownership operations, safepoints,
or suspension points. Successful results and structural traps are preserved
with sufficient instruction fuel; step counts and the point at which a
fixed fuel quota is exhausted can change.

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

The generated catalogue retains all 182 original opcode numbers and 16 profile
declarations and adds `CAL.HOST`. Every mnemonic has a concrete verifier transfer and reference
execution path. This is instruction coverage, not unrestricted P8 conformance:
unsupported operand contracts fail closed. The unsafe-native profile is rejected.

| Profile | Operational support |
|---|---|
| core | Fixed-width scalars and ordinal sets, enum ordinals and char8/Unicode scalar checks, typed CFG, local/global/worker-local/task-local storage, direct and tail calls, records, arrays and recursive sums. |
| own | Linear boxed values, tracked partial field moves/reinitialization, checked field/array/sum projections, projected loans, region allocation, sequential buffers, bounded fat slices including mutable split/join. |
| higher-order / witness | Heap and nonescaping region closure environments, Fn/FnMut/FnOnce, capture places and checked witness methods. |
| async | Heap-resident generator/future frames, poll/await/yield, virtual timers, deterministic runnable tasks, nurseries, join and cooperative cancellation. |
| CSP / Pi | Bounded FIFO and zero-capacity rendezvous, asynchronous send/receive, offers, atomic select with loser recovery, explicitly cloned senders and acyclic mobile endpoint payload graphs. |
| actors / session | Typed actor mailbox tasks, self identity, nonblocking/backpressure send, receive and become; finite dual linear session states with explicit abort. |
| managed / pin | Rc/Arc/checked cells, dynamic borrow results, explicit clone, tracing collection of immutable resource-free GC graphs, stable owned pinning and conservative Unpin check. |
| parallel / memorder | Atomic load/store/CAS/RMW and fences with checked C++ memory orders; asynchronous mutex leases and guards. |
| DSL | UTF-8 literal descriptors, bounded byte-regex compile/search, structured command templates and exact argv binding. |
| host | Explicit native callback bindings, capability-authorized event registration and process-provider spawn/wait/pipe/terminate, deterministic resource release. |

### Boundaries

- The reference scheduler is cooperative and single-worker with deterministic
  task order and virtual time. True multi-worker execution, task migration,
  host OS thread-local scheduling, and remote/distributed actor transport are
  not claimed. TLS resolves the VM worker; nested await shares logical task
  storage. Atomics use actual std::atomic_ref operations and valid order
  combinations; this is not a full parallel happens-before proof.
- A nursery owns child lifetimes. Joins transfer the result once; cancellation
  is observed at scheduler boundaries and drains live frame values and registered
  function-scope defers. Structural traps terminate the instance rather than
  becoming recoverable language failures. The cancel-siblings-on-error policy
  has no recoverable cross-task exception propagation in this profile.
  In-process deadlock is reported rather than fabricated completion.
- Sessions are finite sequences, not recursive branching protocol languages.
  Mobile endpoint payloads may not create channel ownership cycles; cross-VM
  capability serialization is not implemented. Actors are scoped to the run;
  behavior descriptors select async state/mailbox bodies. Waiting actors are
  cancelled at root shutdown. No selective receive or external supervisor.
- Projected moves are tracked for statically identified paths; arbitrary dynamic
  partial moves are rejected. Whole storage overlap is used conservatively, and
  projected external partial moves are disallowed. Places/references cannot be
  stored in regular values or cross suspension. Cell-borrow results carry their
  linear loan through the explicit result switch; the successful loan cannot
  escape into an ordinary aggregate. Region closures are immediately consumed
  or dropped within the block, not escaping captures. Reborrow/split is one level.
- Typed raises unwind to the innermost matching handler in the same function,
  dropping exited region storage and running defers. No cross-function typed
  exception propagation. Suspended generator drop releases owned values;
  explicit defer registration inside generator bodies is deliberately rejected.
  Defer cleanup functions must be synchronous and unit-returning.
- GC performs mark/sweep of immutable, resource-free managed graphs. General
  cyclic mutable GC graphs, arbitrary finalizers, unrestricted Sync/Send
  inference, precise language-specific alias models and pinned self-references
  across await are not implemented. Arc/mutex payloads use a conservative
  structural shareability profile.
- Host execution requires an embedding-supplied HostServices including explicitly
  registered native callbacks, ProcessProvider and EventProvider implementations.
  The standalone interpreter grants none. The process interface uses opaque
  provider-owned handles, exact argv, nonblocking poll, explicit termination and
  RAII release. It does not silently invoke a shell or provide an unrestricted
  default OS process launcher. Provider conformance tests use deterministic
  in-process providers; a real service/OS adapter must implement its own allowlist,
  event wait/reaping, concurrency and shutdown policies.
- The [Pascal-P8 source frontend](../PascalP8/README.md) is a separate P8CC
  component. Legacy dialect translators, relocatable linker and AOT/native
  backend remain to be built. The P8BC
  layout remains a draft subprofile, not a frozen ABI.

## Literal helpers and host authority

The literal helper header contains a bounded, capture-free Thompson byte-regex
compiler with explicit work budgets and leftmost-longest byte-offset search.
Its subset supports groups, alternation, quantifiers, byte classes and anchors;
no backreferences, lookaround or Unicode/capture semantics. RX.COMPILE can
return a typed compile error; RX.ISMATCH and RX.FIND retain regex and input.
The text literal is validated UTF-8; match coordinates are byte offsets.

CMD.BIND preserves fixed arguments and whole argument slots. Metacharacters
remain ordinary argv bytes and NUL is rejected. PROC instructions execute only
through an explicitly granted host provider, whose capability is injected by
an authorized native import. No command construction by itself executes a process.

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

The advanced tests exercise actor transitions, sessions, mobile channels, cancellation, rendezvous/select, cell alias conflicts, GC and pinning, generators, typed exceptions/defers, atomic orders, projected moves, regex, witness calls and capability-restricted process/event providers. The original conformance test retains its arithmetic differential and object fuzz checks.
