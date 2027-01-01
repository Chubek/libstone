# Embedding and extension SDK

Use `<archcompute/compute.h>` from C11, `<archcompute/compute.hpp>` from
C++20, or the installed archcompute Python package. C ABI v1 returns opaque
handles. Destroy them with the corresponding free function, and check errors
immediately with ac_last_error (thread-local). Pointer-returning fallible
functions return NULL. Integer status functions return zero on success or -1.

`ac_get_api(AC_ABI_VERSION)` negotiates an exact ABI version and returns an
immutable, static-lifetime function table, or NULL for an unsupported version.
The original v1 table prefix remains unchanged; newer v1 libraries append
entries. Before using an appended entry, check that `struct_size` is at least
`offsetof(ac_api, entry) + sizeof(api->entry)`. This lets consumers built
against newer headers use older libraries when the needed entries are present.
The direct C symbols remain available. Input descriptors must carry their v1
size and version; smaller or mismatched descriptors are rejected.

The C engine initially has no providers. Register scalar and Simdette CPU,
discover OpenCL, register an explicit virtual/kernel/IPC provider, or register
a native callback. A provider descriptor contains struct size, ABI version,
resource capability fields and an execution callback. Registration copies
resource strings and callback descriptors. The SDK takes ownership of user
data on successful registration and calls release once after the last
provider reference is dropped, including references in outstanding DAG jobs.
No exception may cross a C callback; report errors through the supplied buffer.

Resource strings are borrowed until the registry is modified or destroyed.
Tile, certificate and score strings are borrowed until the plan is destroyed.
Result names, data and samples are borrowed until its result is freed.
Input arrays remain caller-owned; the engine copies bindings before dispatch.
C++ and Python return owning values. C control objects are single-control-thread
affine; provider callbacks for independent domains may run concurrently.
Provider callbacks and placement hooks must not reenter or mutate the engine.
The Python Engine is context-managed. A Python callback receives immutable word
tuples and returns exactly the required number of 32-bit words. Exceptions
are converted to provider errors.

A plan is reusable after successful dispatch and profile updates. Validate it
against the program, current eligible providers and execution limits before
running it. The C++ Plan is mutable by design; verify() does not trust its
contents. Proof evidence binds local numerical placement claims rather than
attesting to exact machine code or whole-program semantics.

## Asynchronous DAG execution

Build with `-DARCHCOMPUTE_WITH_LIBEVT=ON` and provide the installed
`LibEvt::evt` package (or the same target from a parent build). Include
`<archcompute/dag.hpp>`, create a native LibEvt loop with a worker pool, and
call `Engine::submit_dag_v3(loop, program, plan, bindings, options)`.
The returned `DagJobV3` has a `std::future<Result>` named `completion`.
Run the loop on its owner thread until the future is ready. `cancel()` may be
called from another thread; already running provider calls drain before
`completion.get()` throws `DagCancelledV3`. An unobserved cancellation racing
successful completion may leave a successful result.

The job owns the submitted graph, plan, bindings, and provider snapshot.
Trusted callback data borrowed by those providers must remain valid. Within
a job the scheduler serializes each resource domain while independent
domains can run in parallel. Ready tiles in each domain are ordered by
remaining critical-path estimate and then by plan order. If jobs or
synchronous runs share providers with non-thread-safe state, serialize
those runs externally. The job does not update engine profiles or retry
failed tiles. Keep the loop alive and pump it through completion before
destroying it. Use LibEvt's loop configuration to bound worker counts and
pending work; submission errors are reported through the future after
in-flight calls drain.

The asynchronous budget is conservative: it charges all declared graph
values plus one word per reduction tile. Host values still retire at last
use. Provider allocations and caller-owned copies are outside the budget.
`run_memory_v2` can accept smaller budgets for sequential node execution.

### C ABI v1

The append-only DAG entries are available as direct symbols and in `ac_api`.
Check the size of a negotiated table before reading those fields, then call
`ac_dag_available()` (or `api->dag_available()`). It returns zero if this build
lacks LibEvt.

Create a native loop with `ac_dag_loop_create(workers, max_pending)`; zero
selects LibEvt defaults. C callers that already own a native `evt_loop` with
workers may supply it directly and pump it with LibEvt. Call
`ac_engine_submit_dag` on the owner thread. The engine, program, plan and
bindings may be freed after submission: the job retains copies and a
provider snapshot. Native provider data remains owned until its release
callback, which can run on a worker thread.

Use `ac_dag_loop_pump(loop, 0)` for a nonblocking iteration or pass `1` to
allow waiting. `ac_dag_job_poll` reports pending or ready without pumping.
On ready, call `ac_dag_job_take_result` once. It returns `AC_DAG_READY` with
an owning `ac_result` to free normally, `AC_DAG_CANCELLED`, or `-1` with
diagnostic text from `ac_last_error`. Cancel is thread-safe; synchronize it
with destruction of the job handle. `ac_dag_job_free` can abandon a pending
job and requests cancellation. Keep pumping its loop through delivery;
`ac_dag_loop_free` refuses pending posts or worker jobs and leaves the loop
valid. For a borrowed LibEvt loop, its owner must keep it alive through delivery.

### Python

```python
from archcompute import Engine

source = "computeir 1\ninput a u32 3\nlet b add a a\noutput b\n"
with Engine() as engine:
    if engine.dag_available():
        with engine.dag_loop(workers=2) as loop:
            with engine.submit_dag(loop, source, {"a": (1, 2, 3)}) as job:
                while not job.done():
                    loop.pump(block=True)
                assert job.result()["outputs"]["b"][1] == (2, 4, 6)
```

`job.cancel()` may be called from another thread. Collecting a cancelled job
raises `DagCancelledError`; provider exceptions become `RuntimeError` with the
provider diagnostic. Call `job.result()` once on the owner thread. Python
provider functions stay alive while any native job holds their provider
snapshot, even if the submitting engine has been closed. Closing a pending
job requests cancellation without draining; the owner must still pump before
closing the loop. A failed busy `loop.close()` leaves it open so you can drain
and try again.

## Vulkan provider

With Vulkan headers, the loader and `glslang` available at build time,
explicitly discover Vulkan 1.1 resources using `vulkan_devices()` in C++,
`ac_engine_discover_vulkan()` in C, or `Engine.discover_vulkan()` in Python.
`archcompute devices vulkan` lists registered-capable devices. The build-time
capability query does not guarantee that a compatible device is present.

The built-in shader supports eight u32 elementwise operations. Both inputs
are uploaded through host-coherent staging to a device-local storage buffer;
the result is copied back and synchronized by a Vulkan fence. The provider
caches its pipeline and buffers, caps allocations against probed limits, and
reports Vulkan errors without substituting another API. Software and virtual
Vulkan devices are labeled simulated. It does not expose arbitrary shaders,
Vulkan reductions, floating-point, or device-resident engine intermediates.

## Extens1bl

The optional C++ script_policy(language, source) returns a placement hook for
the actual registered interpreter. Language IDs are from extens1bl.h.
Each invocation creates a bounded registry/session; it exposes only these
native queries:

* compute.count() -> eligible candidate count.
* compute.resource(index) -> resource ID.
* compute.info(index, field) -> integer. Fields: 0 quantized score, 1 tile words,
  2 logical offset, 3 node index, 4 type, 5 operation.

The script returns the zero-based candidate index using Extens1bl's typed i64
result API. Scripts are trusted local code, not an OS sandbox, and are not
admitted from remote worker requests. A native C/C++ placement hook uses the
same constrained candidate list. See examples/placement.*.

## Architecture providers

The Python archcompute.targets module is an opt-in adapter. It compiles an
actual ArchML RISCV64IM specification, validates and assembles register
instructions, and executes the real ArchML reference model. It can also use
ArchBE's actual RTLGen generator to publish a C99 semantic model. The caller
compiles the emitted RTL.c and supplies the trusted shared library and manifest
symbol prefix to add_archbe_rtl. The adapter executes the machine instruction
bytes through the generated step API; it masks the 64-bit register result to
32 bits for the corresponding ComputeIR operation. Supported operations are
ADD, SUB, MUL, AND, OR and XOR. These are host simulations, not native RISC-V
remote execution.

The installed CMake package exposes ArchCompute::archcompute.
