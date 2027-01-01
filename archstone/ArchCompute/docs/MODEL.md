# Model and execution semantics

## ComputeIR

A program is an ordered, typed, immutable graph of values. Inputs are
one-dimensional arrays with a nonzero static word extent. A binary operation
requires equal operand extents and types; its result has that extent. Sum is
an unsigned reduction that produces a one-word value. Multiple outputs are
allowed; outputs must be declared after their definition.

Unsigned arithmetic is modulo 2^32. Min and max compare unsigned words.
Floating add/sub/mul interpret each word as IEEE binary32 bits. No fast-math,
implicit conversion, fusion, approximate reduction or floating ordering is
introduced by the IR. Floating NaN payloads, exceptional flags, host rounding
modes and cross-device behavior are not a bit-identical assurance profile.
OpenCL floating capability requires denormals, infinity/NaN, and round-to-nearest
support; no floating reductions are supported. A caller requiring reproducible
integer results can use u32 exclusively and demand proofs of placement bounds.

The parser accepts ASCII identifiers of at most 127 bytes and at most 4096
nodes, 1 MiB source, and 2^24 words per logical value. Forward references,
duplicates, malformed records and inconsistent sizes fail. The C++ graph
builder is independently validated. Grafitt's actual graph is available as DOT.

## ComputeML

A descriptor defines eligibility, not permission to access hardware. Its
resource ID, execution domain, kind, access method, supported types, op set,
memory quota, maximum tile words and cost estimates are validated. A type/op
cross-product is further intersected with ComputeIR semantics. The inventory
API deliberately returns descriptive devices with zero operation capability.
A device only becomes executable once an embedding owner registers a provider.

ComputeML 2 is a separate static device description, parsed with
`parse_device_description`; it does not replace the version 1 resource API.
It records a bus, coherence, firmware compatibility identifier, power and reset
classification, DMA alignment and maximum transfer size, event and interrupt
presence, register blocks, command packet sizes and queue references. A pair
of zero DMA values means no DMA is described. Register offsets are relative to
one abstract address space; blocks cannot overlap. Alignments must be powers
of two and sizes and offsets must satisfy them. Queue references must name
declared blocks and packets. Firmware is an opaque identifier, not a version
constraint or a checked firmware measurement.

These are untrusted claims, not device discovery, an instruction set, or proof
that a device actually supports the described features. Validation performs no
I/O and grants no permission to map registers, submit commands, reset hardware
or perform DMA. The caller must independently authenticate hardware and
authorize any provider and I/O. No execution backend consumes version 2.

For an elementwise tile of N words, the working buffer cap is 12*N bytes
(two inputs plus output); sum requires 4*N + 4 bytes. Provider-specific costs
include a fixed startup latency, a per-word estimate and transfer estimate.
Actual samples include provider execution and staging overhead. Finer
resident-memory accounting is a future extension.

## Scheduling and ComputeSynth

The default scheduler estimates completion per useful word for each eligible
provider and chooses a tile subject to its capacity, maximum words and a common
tile budget. With parallel scheduling, queued cost is tracked per execution
domain; within a node, only one task per domain runs at a time. Shared device
aliases are not double-counted. Between nodes, all work completes first.
Host staging makes cross-device dependencies correct even when no peer-to-peer
transfer is supported.

This is a deterministic greedy scheduling policy for a fixed cost snapshot,
not a globally optimal graph scheduler. Profile measurements subsequently
change costs. Costs are estimates, not proof of actual future speed.

If integer_proofs is on, every tile carries an FSP1 certificate proving
positive length, capacity and offset+length <= workload extent. The checker
reconstructs that exact judgment and checks it against the axiom-free LibProof
kernel. Full graph dependency, coverage, provider eligibility and memory budget
are independently checked structurally.

For small graphs, `certify_dag_constraints` separately produces a LibProof
certificate for numeric dependency ordering, positive contiguous tile coverage
and the sum of graph value-buffer sizes against a caller-supplied byte budget.
`verify_dag_constraints` reconstructs and replays the claim for the supplied
program and plan. Both limit graphs and plans to 128 nodes and tiles. This
certificate does not check provider eligibility, queue execution, the actual
live-memory peak, temporary buffers, or cost estimates; use `Engine::verify`
as well. It is not a critical-path or global-optimality certificate.

If synth_selection is on, eligible placement scores are quantized to integers
in units of 1/1024 predicted nanoseconds per useful word. The actual Henpeck
synthesis grammar consists of the recorded score terminals. Its semantic
goal is a selected terminal <= every alternative. The checked certificate is
retained alongside the scores; replay checks grammar membership, exact claim
and proof, and verifies that every eligible provider was present. Ties use
lexicographically least resource ID. This is a proof of minimum *recorded
local model cost*, not proof of correctness of the provider, its measurements,
or optimality of the entire graph.

A trusted placement hook may instead select an index from the eligible
candidate list. It cannot change a tile extent or invoke unsupported hardware.
A script-selected plan is not described as proof-optimal; combining a hook
with synth_selection is rejected. Integer bounds certificates are compatible
with either policy.

## Profiling

The engine records actual elapsed monotonic nanoseconds, words and call counts
for completed tiles, grouped by resource identity, kind/access, type and op.
It learns average elapsed nanoseconds per word. As prior measurements are
not ground truth, consumers can disable profiling and supply a fixed resource
descriptor. ZethaDB ZethaLOG snapshots carry schema ACPROFILE1, checksummed
records, bounded entries and fsync-on-append. Reopen loads the latest complete
snapshot. The directory is embedding-owner controlled and must have one writer;
cross-process locking, adaptive fitting and persistent kernel binaries are
not implemented.
