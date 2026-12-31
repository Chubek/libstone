# LibEvt 0.1

LibEvt is an event-loop library with a C11 ABI, a C++20 SDK, a native
reactor and worker pool, and deterministic virtual time. The core runtime
requires only the system and C++ runtime libraries. Frooty, its optional
Henpeck-backed scheduling DSL, uses LibEvt to execute checked event plans.

## Architecture

```text
                   Frooty source
                         |
                checked typed LoopIR
                         |
             Henpeck SyGuS + proof replay
                         |
                 checked event plan
                         |
  C / C++ SDK ----- LibEvt dispatcher ----- channel / mailbox
                         |
          deadline queue + bounded worker pool
                 /                    \
      POSIX poll reactor         virtual clock
         + wake pipe              (no OS I/O)
```

All managed timer and work callbacks run on the loop owner thread. Scheduler
operations and worker posting are thread-safe. Each timer has a stable
monotonically allocated cancellation ID; a sorted deadline/ID index provides
logarithmic insertion and cancellation. The native reactor waits on a
nonblocking self-pipe and level-triggered POSIX poll descriptors. On Windows,
the native backend supports timers, cross-thread posting, and worker jobs.
Real time uses a monotonic steady clock, in milliseconds since creation.

### Capability matrix

| Functionality | Native | Virtual |
|---|---|---|
| One-shot/repeating timers and ready queue | Yes | Exact virtual timestamps |
| Cross-thread post, stop, keepalive | Yes | Yes, deterministic when single-producer |
| Bounded native worker pool, cancellation, completion | Yes | Not available |
| Readiness for sockets, pipes, and TTYs | POSIX descriptors via `poll` | Not available |
| Blocking filesystem, DNS, subprocess, and other host operations | User worker jobs | Not available |
| Typed channels and actor mailboxes | Yes | Yes |

`EVT_REAL` selects `EVT_NATIVE`; `EVT_VIRTUAL` selects the virtual clock.
Use `evt_capabilities()` and `evt_backend_of()` to query a loop. The former
libuv backend is retired: `evt_loop_new_ex()` returns `EVT_ENOTSUP` for
`EVT_UV`, and `evt_uv_loop()` returns `NULL`. Signal and phase registration
are also retained as compatibility symbols and return `EVT_ENOTSUP` for
valid owner-thread calls.

## Build and installation

```sh
make -C leadstone/LibEvt check
# Or:
cmake -S leadstone/LibEvt -B build/libevt -DCMAKE_BUILD_TYPE=Release
cmake --build build/libevt
ctest --test-dir build/libevt --output-on-failure
cmake --install build/libevt --prefix /your/prefix
```

Options:

- `LIBEVT_BUILD_FROOTY=OFF`: core runtime only, no Henpeck dependency.
- `LIBEVT_WITH_EXTENS1BL=ON`: optional real CCAMR, Lazuli, Xtl event handler
  routes. Uses installed Extens1bl if available, otherwise builds in-tree.
- `BUILD_SHARED_LIBS=ON`: shared LibEvt runtime (the Frooty SDK is static).
- Aggregate Leadstone builds can opt in with `LIBSTONE_BUILD_LIBEVT=ON`.

The CMake package exports `LibEvt::evt`, `LibEvt::frooty` when built, and
`LibEvt::frooty_scripts` when the Extens1bl adapter is enabled. Installation
includes the C/C++ headers. If you enable script routes with an externally
installed Extens1bl, make its installation prefix available to CMake and
the platform's shared-library loader. The
`tests/consumer` project is a standalone package consumer.
CTest also installs into a temporary directory within the build tree and
builds and runs that consumer against the staged package. This smoke test is
omitted for cross-compilation and absolute install directories.

## C11 ABI

```c
#include <libevt/evt.h>
#include <stdio.h>
static void tick(evt_loop *loop, evt_id id, void *count) {
    unsigned *n = count;
    printf("%llu ms: %u\n", (unsigned long long)evt_now(loop), ++*n);
    if (*n == 3) (void)evt_cancel(loop, id);
}
int main(void) {
    evt_loop *loop = evt_loop_new(EVT_VIRTUAL);
    evt_id id;
    unsigned count=0;
    if (!loop) return 1;
    if (evt_timer_start(loop, 10, 10, tick, &count, &id) ||
        evt_advance(loop, 40)) return 2;
    return evt_loop_free(loop) != EVT_OK;
}
```

- `evt_run(DEFAULT)` processes pending real work until all referenced
  activity is idle, stopped, or a resource/callback limit is reached.
  `ONCE` executes one reactor iteration and bounded ready batches;
  `NOWAIT` does the same without blocking. Virtual run never advances time.
- `evt_advance(delta)` advances a virtual loop to the inclusive horizon,
  visiting every due time in chronological order, stable ID ties. On stop
  or budget failure it retains the last visited virtual time. Repeating
  timers are fixed-rate from their scheduled deadline; a late live loop
  may catch up subject to its callback budget.
- `evt_hold/release` retain real-loop liveness for external producers.
  They do not prevent shutdown by `evt_stop`. A post may otherwise arrive
  after a loop has become idle; run it again or hold it during producer work.
- Owner-thread operations: run, advance, free, readiness registration, and
  watch cancellation. Cross-thread post,
  timer start/cancellation, stop, worker submit/cancel and keepalive are
  synchronized. Already-claimed callbacks are not forcibly interrupted.
- `evt_work_submit` queues jobs in a bounded fixed-size pool. Queued
  cancellation produces a cancelled completion; running work must finish.
  After callbacks execute on the event-loop owner, and the optional disposal
  callback owns user data only after successful submission. Timer/post
  `_ex` operations have the same exactly-once disposal contract.
- Poll registration does not transfer descriptor ownership. Use nonblocking
  descriptors, consume readiness, and cancel before closing.
- `evt_loop_free` cancels queued timers and posts, but refuses while a run,
  keepalive, worker job, or poll watch remains.
  Quiesce producers before destroying the loop. Never destroy from a callback.
- `evt_default_options` exposes pending-record, managed callback and worker
  bounds. Errors are explicit negative status codes; `evt_backend_error`
  gives the last underlying `errno` for backend errors.

## C++ SDK and actors

```cpp
#include <libevt/evt.hpp>
libevt::Loop loop(EVT_VIRTUAL);
libevt::Mailbox<int> actor(loop, 64, [](int msg) { /* serial handler */ });
libevt::check(actor.send(42));
loop.run();
```

The SDK provides owning `Loop`, scope-bound `Hold`, callable timers/posts,
worker completion callbacks, bounded nonblocking `Channel<T>`, and
loop-dispatched FIFO `Mailbox<T>`. `Mailbox` drains at most 32 messages per
turn and rejects full mailboxes. Close discards undelivered actor messages;
closed channels drain queued values. Keep the loop alive until all
mailboxes/producers are quiescent. C++ Loop destructors fail fast on busy
lifetime violations; cancel watches and drain worker jobs
before leaving scope.

## Frooty

See [Frooty/README.md](Frooty/README.md) for syntax, typed LoopIR, policy
synthesis, proof replay, live and virtual execution, and optional CCAMR,
Lazuli and Xtl routes.

## Verification

The tests use real POSIX pipes, concurrent posting and worker cancellation,
C11/C++20 consumers, virtual timing and bounded dispatch. Frooty tests actual Henpeck
certificate replay, forged proofs, live-vs-virtual order, 70,000 virtual
events and optional execution with all three Extens1bl language adapters.
The code is designed for native providers on supported platforms; Linux
is the tested platform, not a claim of exhaustive cross-platform conformance.
