# Embedding and extension SDK

Use `<archcompute/compute.h>` from C11, `<archcompute/compute.hpp>` from
C++20, or the installed archcompute Python package. C ABI v1 returns opaque
handles. Destroy them with the corresponding free function, and check errors
immediately with ac_last_error (thread-local). Pointer-returning fallible
functions return NULL. Integer status functions return zero on success or -1.

The C engine initially has no providers. Register scalar and Simdette CPU,
discover OpenCL, register an explicit virtual/kernel/IPC provider, or register
a native callback. A provider descriptor contains struct size, ABI version,
resource capability fields and an execution callback. Registration copies
resource strings and callback descriptors. Ownership of the user's release
callback transfers only on successful registration; destroy invokes it once.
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
