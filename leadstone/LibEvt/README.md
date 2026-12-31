# LibEvt 0.1

LibEvt is an event-loop management library with a C11 ABI, a C++20 SDK,
portable host providers, deterministic virtual time, a worker proactor and
Frooty, its Henpeck-synthesized scheduling DSL.

LibEvt is intended to grow into an alternative to libuv, not to hide which
parts are independent. The scheduler, timer queue, worker pool, cancellation,
channel and actor layer, POSIX readiness reactor, and virtual runtime are
**LibEvt implementations**. The optional full UV provider links the repository's
actual `third_party/libuv` and exposes its entire public API on the same live
loop. It makes libuv's full platform capability available now. It does **not**
claim that the independent native backend already reimplements every libuv API,
or that LibEvt is a drop-in ABI replacement for libuv.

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
         timer heap/order + bounded worker proactor
                 /          |           \
      POSIX poll reactor  virtual clock  full libuv provider
         + wake pipe     (no OS I/O)      epoll/kqueue/IOCP/etc.
                                             |
                                    borrowed uv_loop_t
```

All managed timer and work callbacks run on the loop owner thread. Scheduler
operations and worker posting are thread-safe. Each timer has a stable
monotonically allocated cancellation ID; a sorted deadline/ID index provides
logarithmic insertion and cancellation. The native reactor waits on a
nonblocking self-pipe and level-triggered POSIX poll descriptors. On Windows,
the independent native provider is limited to timers, cross-thread posting
and the worker pool; the UV provider supplies Windows-native I/O. Real time
uses a monotonic steady clock, in milliseconds since creation.

### Capability matrix

| Functionality | Independent native | Virtual | Full UV provider |
|---|---|---|---|
| One-shot/repeating timers and ready queue | Yes | Exact virtual timestamps | LibEvt scheduler |
| Cross-thread post, stop, keepalive | Yes | Yes, deterministic when single-producer | Yes |
| Bounded native worker pool, cancellation, completion | Yes | Rejected, no real worker threads | Yes |
| Readiness poll and wakeups | POSIX | Not available | Native libuv |
| Signal, idle/prepare/check phase adapters | Not independently implemented | Not available | LibEvt adapters |
| TCP, UDP, multicast, IPC pipes, TTY | Native descriptors via poll on POSIX | Not available | Full libuv API |
| Async filesystem and file/directory watchers | User worker jobs | Not available | Full libuv API |
| DNS/address conversion, subprocess/spawn | User worker/host code | Not available | Full libuv API |
| Thread/synchronization and OS utilities | C++ worker API | N/A | Full libuv API |
| Typed channel/actor mailbox and Frooty | Yes | Yes | Yes |

For maximum compatibility the full provider is enabled by default.
`EVT_REAL` selects it when built, or the independent native reactor when not.
`EVT_UV` explicitly selects the full provider; `EVT_NATIVE` explicitly selects
the independent one. Use `evt_capabilities()` and `evt_backend_of()` rather
than assuming facilities are supported. Link `LibEvt::evt` and, with the
provider enabled, include `<libevt/uv.h>`. It intentionally includes the
genuine libuv public header, so all supported libuv operations are accessible,
not a partial or fake compatibility header.

```c
#include <libevt/uv.h>
/* The loop is owned by LibEvt; uv_tcp_init, uv_udp_init, uv_fs_*, uv_spawn,
   uv_getaddrinfo and other native operations can use this borrowed loop. */
evt_loop *loop=evt_loop_new(EVT_UV);
uv_loop_t *native=evt_uv_loop(loop);
/* Initialize native handles and use evt_run(loop, EVT_RUN_DEFAULT).
   Close (uv_close) and drain all native handles/requests before freeing. */
```

Do not invoke `uv_run`, `uv_loop_close` or change the internal async/timer
handles of the borrowed loop. Native handles and requests remain caller owned
and must follow libuv's documented lifetime/thread rules. Arbitrary raw
libuv callbacks are not counted in the LibEvt managed callback budget.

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

- `LIBEVT_WITH_UV=OFF`: independent native and virtual scheduler, without
  libuv linkage. The native Windows provider has no descriptor support.
- `LIBEVT_USE_SYSTEM_UV=ON`: use an installed shared libuv CMake package
  instead of the vendored provider.
- `LIBEVT_BUILD_FROOTY=OFF`: core runtime only, no Henpeck dependency.
- `LIBEVT_WITH_EXTENS1BL=ON`: optional real CCAMR, Lazuli, Xtl event handler
  routes. Uses installed Extens1bl if available, otherwise builds in-tree.
- `BUILD_SHARED_LIBS=ON`: shared LibEvt runtime (the Frooty SDK is static).
- Aggregate Leadstone builds can opt in with `LIBSTONE_BUILD_LIBEVT=ON`.

The CMake package exports `LibEvt::evt`, `LibEvt::frooty` when built, and
`LibEvt::frooty_scripts` when the Extens1bl adapter is enabled. Installation
includes the C/C++ headers and provider's public headers/library. With an
externally installed dependency, make its installation prefix available
to CMake and the platform's shared-library loader. On Unix, vendored libraries
installed together are located relative to the installed binaries. The
`tests/consumer` project is a standalone package consumer.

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
- Owner-thread operations: run, advance, free, readiness/phase/signal
  registration, watch cancellation, borrowed UV access. Cross-thread post,
  timer start/cancellation, stop, worker submit/cancel and keepalive are
  synchronized. Already-claimed callbacks are not forcibly interrupted.
- `evt_work_submit` queues jobs in a bounded fixed-size pool. Queued
  cancellation produces a cancelled completion; running work must finish.
  After callbacks execute on the event-loop owner, and the optional disposal
  callback owns user data only after successful submission. Timer/post
  `_ex` operations have the same exactly-once disposal contract.
- Poll registration does not transfer descriptor ownership. Use nonblocking
  descriptors, consume readiness, and cancel before closing. On UV the
  provider follows libuv poll descriptor platform and nonblocking rules.
- `evt_loop_free` cancels queued timers and posts, but refuses while a run,
  keepalive, worker job or managed/foreign I/O handle/closing request remains.
  Quiesce producers before destroying the loop. Never destroy from a callback.
- `evt_default_options` exposes pending-record, managed callback and worker
  bounds. Errors are explicit negative status codes; `evt_backend_error`
  gives the last underlying errno/UV status for backend errors.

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
lifetime violations; explicitly close native handles and drain worker jobs
before leaving scope.

## Frooty

See [Frooty/README.md](Frooty/README.md) for syntax, typed LoopIR, policy
synthesis, proof replay, live and virtual execution, and optional CCAMR,
Lazuli and Xtl routes. Frooty does not synthesize arbitrary kernel I/O
operations. Its implemented profile is bounded named timer/emit programs
with finite, proof-checked dispatch ranking constraints. Independent OS
backends for all libuv services, coroutine cancellation and distributed CSP
or actor protocols remain future work.

## Verification

The tests use real POSIX pipes, concurrent posting and worker cancellation,
C11/C++20 consumers, virtual timing and bounded dispatch. The full provider
tests loopback TCP/UDP, subprocess, DNS localhost, asynchronous filesystem,
native async/worker, pipe, timers and signals. Frooty tests actual Henpeck
certificate replay, forged proofs, live-vs-virtual order, 70,000 virtual
events and optional execution with all three Extens1bl language adapters.
The code is designed for native providers on supported platforms; Linux
is the tested platform, not a claim of exhaustive cross-platform conformance.
