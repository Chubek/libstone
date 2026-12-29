# RemoteCC and network substrates

These C11 single-header kernels provide a remote build protocol, deterministic
build identities, persistent artifacts, incremental tree transfer, scheduling,
and datagram/connection helpers. They are **not a listening RemoteCC service**.
An application such as leadstone/RemoteCC supplies peer authorization, a
transport, compiler policies, actual sandbox/resource enforcement, and UI.

## Building and integration

Define each documented `MULIB_IMPL_*` switch in exactly one C translation unit.
Include headers without switches in consumers (including C++17). Use
`-D_POSIX_C_SOURCE=200809L` before system headers on POSIX; compile
`mulib-process-stream.h` with `_GNU_SOURCE` on Linux. Link with `-pthread -lm`.
The storage, UDP, framing, tree and work-stealing kernels use POSIX interfaces;
the lease, budget, scheduler, compiler classification, backoff, heartbeat, RTT
and replay algorithms do not perform OS I/O. Time quantities in these APIs are
caller-clocked monotonic integer milliseconds unless otherwise noted.

```sh
make check-remotecc-kernels
```

This runs the strict C11 integration suite, an independent-TU/C++ link check, and
a trusted client/worker example which really compiles a C file, returns its
object blob, verifies the content digest and caches the result. The demo uses a
private inherited socket pair; it never exposes an unauthenticated listener.

## Error and ownership conventions

Unless explicitly documented as a boolean or count, functions return zero on
success and a negative errno-style status. Typical statuses: EINVAL invalid
argument, ENOSPC capacity, EAGAIN no available resource, ENOENT cache miss,
EEXIST conflicting immutable entry, ESTALE stale lease or changed file,
EBADMSG failed content verification, EPROTO invalid wire message. The socket
wrapper passes through an existing `mulib_ipc_framed` status on transport error.
Do not parse these statuses as wire exit codes. A nonzero callback status from
a tree diff is propagated. Get/decode APIs publish their output only on success
(except ordinary scratch buffers/formatting) and decoded allocations are owned
by the caller. Initialize owning handles with their INIT macro, or call init
once on unused storage; destroy/close before reinitializing. A snapshot scan
can put orphan blobs before failing; they are safe to garbage-collect separately.

## Artifact and action identity

| Header | Contract |
|---|---|
| `mulib-toolchainfingerprint.h` | `mulib_toolchain_hash_file` hashes a bounded regular file, detecting size/time changes during the read. The manifest API sorts logical relative paths, rejects duplicates, and hashes target, version, path/digest pairs with domain and length separation. Include the compiler, linker, compiler support executables, sysroot headers and libraries, wrapper/config files, and any target-dependent inputs in that manifest. The caller enumerates them and resolves legitimate system symlinks before hashing. |
| `mulib-contentstore.h` | SHA-256 names in a dedicated, local, owner-controlled directory (no group/world write). `put` atomically publishes an immutable file with openat/linkat, fsyncs file and directory; an existing name must verify. `get` bounds allocation, checks regular-file type, verifies complete bytes, returns malloc-owned bytes (free even for zero length). `has` returns 1 for verified presence, 0 for absent, negative for corruption or error. Explicit GC removal requires coordination with active builds. |
| `mulib-actioncache.h` | Action key hashes toolchain and input-tree digests, logical cwd, exact ordered argv/env/output lists. Environment names must be distinct; duplicate outputs and unsafe relative paths are rejected. Only successful reproducible results should be mapped by the caller. Maps are immutable 32-byte records in a separate directory; conflicting result is EEXIST. Referenced blob must exist and verify, or lookup fails. Cache operation never executes a command. |
| `mulib-treesync.h` | Scan a dedicated stable source root via directory descriptor, reject symlinks and special files, capture regular file path, mode (0777 only), size and SHA-256 CAS digest. Bound files, bytes and recursion. Manifest sorting, encoding, decoding and digest are canonical; reject path traversal/duplicates/file ancestors. Diff calls removals first, then additions/changes. Materialize via confined directory descriptors, no symlink following, atomic per-file rename, file and directory fsync. Apply preflights required blobs, deletes tracked files, prunes empty parents and writes changed files only. |

Snapshot **regular files only**: empty directories, links, ownership, timestamps,
ACLs and extended attributes are not part of this format. Keep the CAS outside
the scanned tree. The root must be stable and owned by the application; do not
run apply against a concurrently mutated or untrusted shared filesystem.
Application is not a multi-file transaction; on I/O failure rescan/reconcile.
Only remove tracked files and empty ancestors, never recursively delete an
unknown directory. Repeated application should be preceded by scanning the
current tree; concurrent mutation or wrong baseline voids the contract.
Both map and blob storage are per-entry bounded, not a global disk quota;
enforce cache-size, eviction and disk reservation at the application layer.

Tree wire format: `MTR1`, big-endian u32 count, then for each sorted entry
u32 path length, u64 byte length, u32 mode, 32 digest bytes, path bytes
(no NUL). Wire manifest capped at 64 MiB, count at 1,000,000, individual path
at 4096 bytes and component at 255. Decoding also enforces caller's file and
aggregate-byte limits.

## Scheduling and resource admission

| Header | Contract |
|---|---|
| `mulib-resourcebudget.h` | Checked slot/memory/scratch arithmetic. `fits` is a boolean, `take` and `release` update atomically with respect to the caller's lock. A reservation is an accounting cap, not an OS resource limit. |
| `mulib-workerpool.h` | Fixed-capacity worker and reservation tables. Register worker ID and SHA-256 toolchain profile, allocate unique epoch, reserve matching workers with most free slots, track unique reservation token, release exactly once, expire by last heartbeat. Offline epochs invalidate reservations. `valid` is a boolean. Tick regularly, serialize calls. |
| `mulib-joblease.h` | READY/RUNNING/DONE/FAILED state machine with monotonically growing fencing token, worker ID, deadline, attempts and retry cap. `expire` returns 1 for an expired running attempt, 0 otherwise. `finish` and `renew` reject stale or expired ownership. No time going backwards. |
| `mulib-worksteal.h` | Caller-sized mutex-protected worker deques: local LIFO and remote FIFO in round-robin victim order. Each pop consumes one item exactly once; caller ensures job IDs are unique. Destroy only when all concurrent users have joined. |
| `mulib-remotebuild.h` | DAG builder with cycle rejection on seal, prerequisite gating, capability/resource-aware dispatch, lease renewal, automatic requeue after expiry or worker loss, finite retry, failure propagation to dependent jobs. Status counts successes, terminal failures and running jobs. Call `tick` with heartbeat TTL before selecting new jobs. `next` returns EAGAIN if there is no dispatchable job (including after completion); inspect status. |

The scheduler is an in-memory coordinator. Persist job IDs/attempt history as
needed across daemon restarts. IDs/fences/epochs must be scoped to a coordinator
session. Only accept output artifacts after matching the active reservation and
fence; a stale result must never overwrite a fresh result. A scheduler release
does not kill a remote process: the worker must cancel/kill and confirm cleanup
before making physical capacity available. Worker heartbeats and scheduling
tick should share a monotonic clock domain. For actual Linux resource limits use
`mulib-cgroup2.h` plus a separately validated sandbox/process adapter. Do not
allow the build service to run as the owner's desktop account.

## Compilation and wire protocol

`mulib-compilercmd.h` conservatively recognizes an explicit single-source
GCC/Clang `-c` action with safe relative source and `-o` output. Supports common
optimization/debug/include/define/language options and explicit `-MD/-MMD -MF`.
Response files, unknown options, absolute include/output paths, plugin loading,
native CPU flags, multi-input jobs and unusual compiler modes stay local.
Classification is **not a sandbox or authorization policy**; a trusted
compiler's source inputs and preprocessor can still access files. The caller
must scan dependencies, configure the sysroot, and independently validate the
complete argv/environment and executable on the worker. Source-only dependency
discovery is not provided by this classifier.

`mulib-remoteexec.h` defines a transport-independent frame codec and connected
stream adapter built on bounded `mulib-ipc-framed.h`. Authenticate and encrypt the
transport (e.g. SSH or properly configured TLS) **before** dispatching any frame.
The adapter assumes a connected socket; for other transports use the byte codec
and their framing. A stream becomes poisoned on a malformed frame or failed
transfer; close it. No shell is evaluated by this kernel.

Frame header, 32 bytes, big-endian:

| Offset | Field |
|---|---|
| 0 | ASCII MREX |
| 4 | version 1 (u8) |
| 5 | kind (u8) |
| 6 | two reserved zero bytes |
| 8 | job ID (u64) |
| 16 | attempt fence (u64) |
| 24 | payload length (u32) |
| 28 | reserved zero (u32) |

Kinds: HELLO, HAVE, BLOB, TREE, SUBMIT, ACCEPT, STDOUT, STDERR, RESULT,
CANCEL, PING, PONG, ERROR. SUBMIT through CANCEL require nonzero job/fence;
connection HELLO/PING/PONG use zero job/fence. BLOB is SHA-256 (32 bytes)
followed by data, verified on decode; TREE uses the manifest above. SUBMIT
encodes toolchain/input digest, timeout, slot/memory/scratch budget, argument,
environment and output counts, then length-prefixed cwd and strings.
String limit 65536, list limit 4096, total frame max 64 MiB. Output lists contain
relative paths. RESULT is exit code u32, signal u32 (mutually exclusive when
nonzero, each at most 255), and result artifact digest. Generic HELLO/HAVE,
ACCEPT, diagnostics, CANCEL, PING/PONG and ERROR payload semantics are
application-defined; application must negotiate capabilities, validate message
ordering, enforce limits and authorize any cache access. The frame codec does
not authenticate a peer or implement a daemon state machine.

## Network utilities

| Header | Contract |
|---|---|
| `mulib-net-cidr.h` | Numeric IPv4/IPv6 CIDR parse and host-bit normalization, formatting, membership and subnet containment; families must match (IPv4-mapped IPv6 is not implicitly IPv4). |
| `mulib-net-udp.h` | Nonblocking, close-on-exec IPv4/IPv6 datagram sockets, explicit bind, address, local endpoint, broadcast opt-in, send/receive, truncation detection. Retry EAGAIN using poll; no partial datagram. Maximum payload 65507. IPv6 scope IDs may be supplied by populating sockaddr_in6 in the address struct; numeric parse accepts plain addresses. |
| `mulib-net-backoff.h` | Exponential retry with equal-range integer jitter from caller-provided entropy, bounded delay and attempts; reset after success. No sleep or RNG. |
| `mulib-net-heartbeat.h` | Caller-clocked liveness detector; poll returns idle 0, send 1, expired 2. Authenticate peer traffic before marking received. |
| `mulib-net-rtt.h` | RTT EWMA, variation and clamped RTO in milliseconds (minimum clock granularity 1 ms); doubles RTO on timeout, caller supplies unambiguous RTT samples (do not sample retransmitted packets). |
| `mulib-net-replay-window.h` | 128-sequence sliding bitmap accepting each in-window sequence once. Authenticate first; use separate window per key/session, rekey before sequence wrap, synchronize concurrent access. |
| `mulib-lan-discovery.h` | 100-byte query/offer datagram with magic RCD1, kind, nonce, worker, slots, TTL, port, toolchain digest, reserved zeros, and 32-byte keyed BLAKE2s tag over first 68 bytes. Nonzero unpredictable query nonce, offers must match that nonce; offers TTL 1–60000 ms. Caller generates nonce with its CSPRNG, limits outstanding requests and expires offers, rate-limits responders, chooses unicast or broadcast destination. No implicit network scan. |

Discovery keys are access-controlled, pre-provisioned 32-byte random secrets.
A valid offer is still only a discovery hint: make an independently authenticated
encrypted connection, verify the host identity, confirm capabilities and
authorize every job. UDP source IP addresses may be spoofed. Never expose a
build daemon to an untrusted interface merely because these primitives exist.
