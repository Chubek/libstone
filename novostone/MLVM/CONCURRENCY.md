# Concurrency and runtime

The C interchange protocol transfers numbered, string and structured values
as owned trees. The caller must not share mutable children between trees.
Independent kernel instances can execute concurrently when their executors,
contexts and inputs permit it. This rule does not establish a memory model for
MLVM programs.

The `MLVM::concurrency` C API (`MLVM/concurrency/plaid.h`) wraps Plaid channels,
actors and manual coroutines. Channels carry `int64_t`, support bounded
buffering or rendezvous, and distinguish closed, full and empty states.
The receive selector handles buffered channels and supports a timeout.
Actor callbacks consume messages serially; callback failure is observable.
Fibers are stackless and driven by the caller. The C API for finite-state CCS
(`MLVM/concurrency/ccs-model.h`) steps parallel components by interleaving or
synchronizing complementary visible labels into an internal transition.

Separate LANGSYS operations interpret checked integer stack and register
instructions, account for fuel, and analyze happens-before and data races
over caller-supplied event traces. Frame unwinding, virtual lookup and GC
operations operate over explicit model data rather than host stack or heap
instrumentation. The tests cover rendezvous, queue closure, invalid and
exhausted execution states, synchronization and race detection.

Runtime mechanisms should specify which scheduler chooses the next action,
which state belongs to a process, which values cross a message boundary, and
which operations can block. Closure, cancellation, refusal to make progress,
and exhausted execution budgets are distinct outcomes. Tests should use
deterministic schedules and assert the resulting values or transitions.

See [COMPLETION.md](COMPLETION.md) for scheduler, language integration and
memory-model gaps.
