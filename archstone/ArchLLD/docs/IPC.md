# ArchLLD IPCtk request/reply service

ArchLLD optionally exposes its in-memory inspection, structural/proof-carrying
link, virtual-load inspection and proof-verification operations to other
processes. It uses **leadstone/IPCtk's actual `runtime::open_pipe(PipePair&)` and
`runtime::FdHandle`** for two directional local pipes. This overload is
additive to the toolkit's original `open_pipe()`; it permits retrieval of
move-only descriptors even when an existing DSLUtils `Result::unwrap` copies.

No listener, socket pathname, shared global queue, TCP port, shell process or
implicit discovery is created. The owner creates a pair and hands exactly one
endpoint to an authorized cooperating process. The endpoints have nonblocking
I/O and close-on-exec set; child processes must explicitly pass selected
descriptors across an exec using their own deliberate inheritance protocol.
The SDK also accepts explicitly inherited **pipe** descriptors, not arbitrary
files, terminals or network sockets. Possession of these private descriptors is
the authorization capability. Treat it as sensitive to prevent unintended peers.
After fork, close the unused endpoint in both processes.

## C++ usage

```cpp
#include <archlld/ipc.hpp>
#include <unistd.h>
#include <sys/wait.h>
using namespace archlld::ipc;

auto endpoints = make_pair();
auto child = fork(); // before starting threads
if (child == 0) {
    endpoints.client.close();
    auto* ctx = archlld_open("/trusted/catalogue");
    if (!ctx) _exit(1);
    Service service(endpoints.server, ctx);
    service.run(); // until clean EOF or request budget
    archlld_close(ctx);
    _exit(0);
}
endpoints.server.close();
Client client(endpoints.client);
Request request;
request.operation = Operation::link;
request.inputs.push_back({"main.o", object_bytes});  // logical names, supplied bytes
auto response = client.call(request);  // response.image, proofs, report, dot, gbin
if (response.status != Status::ok) throw std::runtime_error(response.error);
endpoints.client.close();
int status = 0;
waitpid(child, &status, 0);
```

Check `fork` errors in application code. An endpoint, its client or service and
the service context are single-thread-affine; use one Client or Service per
endpoint. In an existing multithreaded program create/start a service worker
using the application's normal process creation mechanism instead of calling
non-async-signal-safe library functions in a post-fork child.

## Embedding C ABI

`<archlld/ipc.h>` provides `archlld_ipc_available`,
`archlld_ipc_pair`, `archlld_ipc_adopt`, borrowed descriptor getters,
`archlld_ipc_request`, `archlld_ipc_serve`, `archlld_ipc_error` and
`archlld_ipc_close`. A successful request returns an ordinary caller-owned
`archlld_result`. Only the server needs an ArchLLD context or ArchBFO
catalogue. The client passes an explicit `archlld_input` byte array, with
optional standard `archlld_options`, requested format, or proof string.
There is no remote context construction. When available, `adopt` consumes
distinct nonnegative descriptors, including on failure. In a disabled build it
returns failure without consuming descriptors.

## Protocol version 1

Frames are little-endian and contain:

| Field | Bytes |
|---|---:|
| Magic `ALLD` | 4 |
| Version (1) | 2 |
| Kind (1 request / 2 reply) | 2 |
| Operation | 4 |
| Sequential request ID (starts at 1) | 8 |
| Status | 4 |
| Payload length | 4 |

A request contains u32 input count, then logical name and byte payload per
input (each u32 length-prefixed), format string, u64 base, entry string, u32
flags (collect=1, relocatable=2, proof_required=4), and proof string. Every
string is u32-length-prefixed; request strings may not contain embedded NUL.
Replies contain six length-prefixed fields: error, image, report, proofs,
DOT, GBIN. Every reply must match its request ID and operation.

Operations: 0 ping, 1 inspect, 2 link, 3 virtual-load inspection, 4 verify.
Statuses: 0 success, 1 engine failure, 2 malformed request, 3 denied by service
policy, 4 reply exceeds budget. Link is proof-required by default, as in the
local engine; it may be disabled entirely by the service owner.
There is no native library open, managed mapping, guest execution, arbitrary
host filesystem path, session directory selection, linker script, external
program, or plugin execution over this protocol. A request cannot gain
filesystem authority merely by naming an object. The context owner can
integrate these operations locally, under a separate trust boundary.

The defaults are 16 MiB per payload, 256 inputs, 1024 requests and a 30-second
I/O deadline. Limits are configurable but hard-capped at 64 MiB payload, 4096
inputs, 100000 requests and ten minutes. Oversized incoming header lengths are
rejected before allocation. Truncation, invalid framing, replayed IDs,
transport errors, timeout and cancellation close the endpoint. Application
errors return ordinary replies, allowing subsequent requests. C++ calls accept
a `std::stop_token` for cancellable I/O; service dispatch is synchronous and
cannot forcibly interrupt an already running in-process linker calculation.
Per-operation CPU/memory constraints remain those of the underlying ArchLLD
engine; use a restricted process if stronger isolation is needed.
The transport is supported on POSIX hosts; it reports unavailable when built
without `ARCHLLD_WITH_IPCTK`, including Windows. No remote or authenticated
network transport is advertised. No untested compatibility guarantee is made.

For a sparse source checkout, `leadstone/IPCtk/include` alone is not
sufficient: the current ArchLLD build also includes
`leadstone/ZethaDB/include/DSLUtils.hpp`, which forwards to
`leadstone/ZethaDB/third_party/klyspec/IPCtk/DSLUtils.hpp`. The latter must
be present even when IPC is disabled, because the session implementation
uses ZethaDB. The proof implementation also needs both `firestone/libproof`
and `firestone/libbignum`. See the platform workflow for its explicit sparse
paths. Its Windows job disables IPC and tests the native provider, not a
Windows IPC transport.

## Local subprocess service

The optional `archlld-ipc` service helper accepts only explicit inherited
descriptors:

```text
archlld-ipc serve --formats CATALOGUE --read-fd N --write-fd N --deny-link
```

The owner chooses the catalogue, limits and descriptors at process creation;
request payloads cannot override any of them. The program writes diagnostics
to stderr on fatal protocol or configuration errors; the reply pipe carries
only binary protocol frames. It exits normally on clean EOF.

## Owner-configured persistent sessions

The owner may preopen one existing local `archlld_session` and provide it
to `Service(channel, context, session)` or `archlld_ipc_serve_session`.
The CLI accepts `--session-store DIRECTORY` only in its startup arguments.
This capability grants access to the selected store as a whole; it is not a
per-session ACL. Use a separate store and endpoint for independent trust
domains. Session commands are denied unless the owner explicitly attaches a
store. Session names are 1–128 ASCII letters/digits/dot/underscore/hyphen
(excluding "." and ".."); they are opaque logical keys, never paths.
`--deny-link` also denies session linking, forking and restoring, while
allowing history and compare against an owner-configured store.

Protocol 1 adds operations 5 session_link, 6 session_history, 7
session_compare, 8 session_fork, and 9 session_restore. Existing operation
0–4 payload bytes are unchanged. Only operations 5–9 append fields to the
ordinary request payload: a length-prefixed session name, u64 revision,
u64 other_revision, u64 expected_revision. Compare supplies two positive
revisions and an empty name; fork uses a name and positive revision; restore
supplies a name, desired revision and expected current revision; link/history
only use the logical name (link also provides object bytes and link options).
All other metadata fields must be zero or empty. The C functions are
`archlld_ipc_serve_session` and `archlld_ipc_session_request`; the C++ request
has the corresponding fields.

The actual session API is used: a repeated exact link can reuse the persisted
artifact and proofs, changed objects or policies trigger invalidation,
and optimistic restore requires an exact current revision. Because a journal
commit can occur before a peer receives its reply, a transport error or reply
budget failure after a mutation means the outcome may be unknown. Reconnect
and inspect history before retrying fork/restore. Do not retry mutations just
because the transport disconnected. The service never executes native or guest
code to perform a session operation.

Python clients using the installed `archlld` wrapper can start an independent
service without requiring a named endpoint:

```python
import subprocess
from archlld import Engine
with Engine("/trusted/catalogue", library="/installed/lib/libarchlld.so") as engine:
    client, server = engine.ipc_pair()
    rfd, wfd = server.descriptors
    worker = subprocess.Popen(
        ["archlld-ipc", "serve", "--formats", "/trusted/catalogue",
         "--read-fd", str(rfd), "--write-fd", str(wfd)],
        pass_fds=(rfd, wfd))
    server.close()
    try:
        # The local reader chooses bytes; the service receives no host path.
        with open("main.o", "rb") as f:
            report = client.request("inspect", [("main.o", f.read())]).report
    finally:
        client.close()
        worker.wait(timeout=5)
```

As with other subprocess APIs, the launching application owns process
termination, follow-up on timeouts and stderr diagnostics.
