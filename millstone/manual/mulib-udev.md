# mulib-udev

[Manuals](README.md) · [Library index](index.md)

Linux **kernel uevents**, parsed into borrowed views, with optional netlink
monitoring and device lookup through sysfs and devfs. The module handles
kernel multicast group 1. Its optional in-memory database, structured rules
and bounded rules-file parser are a small standalone subset, not the system
udev database or a replacement for libudev/systemd-udevd. There is no
userspace group-2 transport.

## Integration and packet grammar

Define `MULIB_IMPL_UDEV`, `MULIB_IMPL_PARSEC`, `MULIB_IMPL_DEVFS`,
`MULIB_IMPL_SYSFS` and `MULIB_IMPL_VFS` once each. Packet decoding is portable;
native monitoring requires Linux. The parser uses MuLIB
combinators for `[a-z]{1,32} '@' '/' path`: in actual bytes,
`action@/path\0KEY=value\0...`. Path bytes after the initial slash are
33..255; property keys are nonempty `[A-Z0-9_]+`, values any non-NUL bytes.

`parse(bytes,length,&event)` requires terminated fields and accepts trailing NUL
padding only. Maximum 65,536 packet bytes and 64 unique properties. Duplicate
keys, malformed headers and ACTION/DEVPATH properties contradicting the header
are invalid. Empty values are valid. Return OK=1, INVALID=-1, LIMIT=-2; outputs
unchanged on failure. Parser resource failure is also reported as INVALID.

The event borrows the **entire caller packet**. `action` has explicit length
and is not terminated; `path` and values are terminated. Property keys are spans
ending before '='. `get(&event,key)` returns a borrowed value or NULL. No heap
ownership or free operation for event views; keep the packet alive and unmodified.

`mulib_udev_seqnum` parses an event's decimal `SEQNUM` into `uint64_t`, with
distinct missing, malformed and overflow results. `mulib_udev_match` applies
optional exact action, subsystem, devtype, sysname and property predicates.
This filter is applied in userspace and does not change the socket subscription.

## Device lookup

The device helpers return `mulib_vfs_result` (`MULIB_VFS_OK` is zero).
`mulib_udev_sysfs_path` and `mulib_udev_devnode_path` construct paths for
`DEVPATH` and `DEVNAME` using the caller's [sysfs](mulib-sysfs.md) and
[devfs](mulib-devfs.md) roots; neither performs I/O. Unsafe relative paths
are rejected, and an event without `DEVNAME` has no device node.
`mulib_udev_read_attr` reads an attribute relative to the event's sysfs device.

`mulib_udev_device_info` checks the node type and major:minor numbers against
the current sysfs `dev` attribute and the event's `MAJOR`/`MINOR` pair and
`SUBSYSTEM`, when present. `mulib_udev_open_device` then opens the verified
identity read-only, nonblocking and close-on-exec; the caller owns the returned
descriptor. During hotplug a lookup can fail because the sysfs entry or node
has disappeared or changed. The event view remains valid while its packet
remains live.

`mulib_udev_enumerate_class` visits immediate directory entries under
`class/<subsystem>`, providing a name and a sysfs-relative path usable with
the sysfs APIs. It works with native sysfs or a VFS fixture; native symlinks
are followed. It is not a recursive scan or a libudev database query. The
callback's strings are borrowed, and returning nonzero cancels enumeration.

`mulib_udev_read_properties` reads a device's `uevent` attribute and
`mulib_udev_properties_parse` parses a caller-provided newline-separated
`KEY=value` buffer. Property keys and values are borrowed spans, not
NUL-terminated strings. `mulib_udev_properties_get` returns a span by key.
The parser rejects duplicates and malformed keys, accepts a final line with
or without LF, and is limited to 64 properties and 65,536 bytes. The buffer
must remain alive and unmodified while spans are used. The output property
view changes only on success.

## In-memory database and rules

Zero-initialize a caller-owned `mulib_udev_db` and feed parsed events to
`mulib_udev_db_apply`. `add` and `change` replace the entire record at the
event's DEVPATH with a copy of that event's properties, then apply the supplied
rules in order. A `change` does **not** merge prior properties; callers must
supply a complete snapshot if they require one. `remove` deletes the record
(also succeeds if absent) and does not run rules. Other actions are rejected.
`mulib_udev_db_find` and `mulib_udev_db_get` return borrowed pointers invalidated
by any database mutation. The database is in memory only, not thread-safe, and
its input event and rules must not alias it.

Separately, `mulib_udev_runtime_read` reads the `c<major>:<minor>` or
`b<major>:<minor>` file from a sysfs-style context rooted at `/run/udev/data`
(or a VFS fixture). `mulib_udev_runtime_read_id` instead takes an explicit
single-component device ID: `c<major>:<minor>`, `b<major>:<minor>`,
`n<ifindex>`, or `+<subsystem>:<sysname>`. The caller obtains the ID; this
function does not discover or verify device identity. Path separators and
malformed IDs are rejected. Both readers use `mulib_udev_runtime_parse` to
extract `E:KEY=value` records into borrowed spans, ignoring other tagged records.

`mulib_udev_runtime_records_parse` separately exposes every raw tagged line,
including `S:` devlinks, `G:`/`Q:` tags, `I:` initialization time and unknown
future tags. It does not interpret, validate, unescape or combine their values.
After a successful property read, pass the same buffer and returned length to
this parser. Alternatively, `mulib_udev_runtime_read_records_id` reads directly
to the raw view without imposing the property parser's restrictions.
It accepts at most 128 lines and 65,536 bytes; malformed lines and embedded NUL
are rejected, and output is unchanged on failure. The property parser has its
own 64-property limit and rejects duplicate or malformed property keys.
Neither reader modifies or automatically imports the database. All returned
spans borrow the buffer. This is systemd-udevd implementation data, not a
stable libudev API; records may change or disappear during hotplug.

Rules are opt-in: they run only when explicitly supplied to `db_apply`, never
automatically by monitoring or enumeration. Each structured `mulib_udev_rule`
ANDs optional action, subsystem, sysname and property patterns, then assigns
one literal property. Patterns support only `*` and `?` (byte matching,
case-sensitive); all other bytes are literal. `property_not` negates a present
property's match; missing properties never match. The property key and pattern
must be supplied together. Later rules see earlier assignments, including
changes to SUBSYSTEM. No interpolation occurs. All rules are validated even on
remove or when a predicate does not match.

### Rules-file subset

`mulib_udev_rules_parse(text, length, &rules, &error)` parses a bounded,
allocation-free subset of systemd udev rules into caller-owned storage.
Blank lines and lines whose first non-space byte is `#` are ignored; `#` in a
value is literal. A backslash immediately before LF or CRLF continues the
logical line. Clauses are comma-separated and have the form
`KEY[{argument}] OPERATOR VALUE`. Comments, quotes, escapes and clause
positions are not remembered as file metadata.

Supported keys and operators:

| Keys | Operators |
| --- | --- |
| `KERNEL`, `SUBSYSTEM`, `DRIVER`, `ACTION`, `ATTR{file}`, `ATTRS{file}`, `TEST{file}` | `==`, `!=` |
| `ENV{key}` | `==`, `!=`, `=`, `+=`, `-=`, `:=` |
| `TAG` | `==`, `!=`, `+=`, `-=` |
| `SYMLINK` | `=`, `+=`, `-=`, `:=` |
| `NAME` | `=`, `:=` |
| `RUN`, `RUN{...}` | `=`, `+=` (parsed only) |
| `IMPORT{...}` | `=` (parsed only) |
| `OWNER`, `GROUP`, `MODE`, `WAIT_FOR` | `=` (parsed only) |

Values may be double-quoted; unquoted values end at an unescaped comma.
Backslash escapes `\\`, `\"`, `\'`, `\n`, `\r`, `\t`, `\s`, a literal space,
`\,`, `\#`, `\/` and `\xHH` are decoded. `\x00` and unknown escapes are
rejected. Empty quoted values are allowed. `TEST{file}==""` tests for the
file's presence. Matching is byte-wise and case-sensitive and supports only
`*` and `?`; there is no interpolation of `$env{}`, `$kernel`, `%k` or any
other substitution.

`mulib_udev_rules_context` supplies `sysname`, `subsystem`, `driver`, `action`,
optional seed `ENV` pairs, and an optional attribute callback. The callback
receives `parent == 1` for `ATTRS` and `0` for `ATTR`/`TEST`, fills a
NUL-terminated value, returns positive on a hit, zero on a miss and negative
on error. Trailing whitespace in attribute values is removed before matching.
`mulib_udev_rules_eval` returns a bounded result containing an `ENV` table,
tag and symlink lists, and one `NAME`.

For each rule line all `==`/`!=` clauses are evaluated first; assignments run
only if every match clause succeeds. Later lines see earlier assignments.
Duplicate clauses are preserved. Later `=`/`+=`/`-=` assignments normally win
in order; `:=` freezes an `ENV`, `NAME` or `SYMLINK` value for the rest of the
evaluation. Missing context values satisfy neither `==` nor `!=`, except a
value-less `TEST`, which is an existence test.

Applied assignments are `ENV{key}=...` into the result's `ENV` table,
`TAG+=`/`TAG-=` into its tag list, `SYMLINK=...` into its symlink list, and
`NAME=...` into its name. `mulib_udev_rules_store` copies those values into a
`mulib_udev_db_record`: `ENV` entries become properties, `NAME` becomes
`NAME`, and tags and symlinks become space-separated `TAG` and `SYMLINK`
properties; each joined value must fit the database's 255-byte value limit.
The record's path is not changed. Nothing else is applied.

`RUN`, `RUN{...}`, `IMPORT{...}`, `OWNER`, `GROUP`, `MODE` and `WAIT_FOR`
are parsed, validated and counted in `result.inert`, but they are deliberately
inert: no process is started, no import is performed, no ownership, mode,
node, symlink or permission is changed, and no file is waited for. Parse
errors report a 1-based logical line, a byte column and a code; the rules
output is unchanged on INVALID or LIMIT, evaluation output is unchanged on
INVALID, LIMIT or EIO, and store output is unchanged on INVALID or LIMIT.

Limits are 32 logical rule lines, 8 clauses per line, a 63-byte argument, a
255-byte value, 65,536 source bytes and a 4,095-byte logical line. Evaluation
holds at most 32 `ENV` properties, 8 tags of 63 bytes and 8 symlinks of 255
bytes. The surrounding database still has 32 records, 32 properties per
record, 63-byte keys and 255-byte values/paths.

This is not systemd-udevd compatibility. There is no automatic discovery or
ordering across rule files, no `PROGRAM`/`RESULT` execution, no builtins, no
imports, no permission/node operations, no symlink creation, no `$`/`%`
substitution, no glob beyond `*` and `?`, no full escaping parity, and no
daemon integration or persistence. Within a line, all matches run before
assignments, which differs from systemd when match and assignment clauses are
interleaved. `ATTRS` does not walk parent devices itself; the caller's
callback decides which attribute is visible.

Limits for the database and structured rules: 32 records, 32 properties per
record, 63-byte keys, 255-byte values and paths, 32 structured rules per call,
and 255-byte patterns. Keys use `[A-Z0-9_]+`. LIMIT or INVALID leaves the
database unchanged. A stream can lose events; applications must rebuild or
reconcile the database from their own authoritative source after loss and
arrange their own initial population.

## Monitoring

Initialize monitor with `MULIB_UDEV_MONITOR_INIT`; never copy an owning monitor.
`monitor_open` subscribes to NETLINK_KOBJECT_UEVENT kernel multicast group 1,
nonblocking and close-on-exec. `monitor_read` fills caller storage, validates
kernel sender pid zero, rejects truncated packets and decodes a borrowed event.
AGAIN=0 indicates no data; EIO=-3 retains errno, ENOTSUP=-4, ESTATE=-5, and
LOST=-6 reports an `ENOBUFS` queue overflow. Reported
length is zero unless OK; event remains unchanged on failure. An undersized
buffer consumes/drops the datagram and returns LIMIT. `monitor_close` is idempotent.

Netlink is lossy: applications must reconcile state after ENOBUFS and cannot
treat this stream as a complete device database. Authentication here checks the
kernel netlink sender address; it is not a cryptographic event signature.
`mulib_udev_monitor_set_receive_buffer` requests a socket receive-buffer size
before or during monitoring; the kernel may clamp or double it. Neither a
larger buffer nor `SEQNUM` makes the stream lossless. Enumeration and monitoring
are independently changing views and do not provide an atomic snapshot.

`cc -std=c11 -Ikernels examples/modules/udev.c -o udev`. Tests decode synthetic
packets, duplicates, contradictions, truncated fields and limits, without devices.

<!-- manual-reference -->
## Source and build reference

[Manual index](index.md) · [Integration guide](integration.md)

| Resource | Location |
| --- | --- |
| Header | [`kernels/mulib-udev.h`](../kernels/mulib-udev.h) |
| Implementation switch | `MULIB_IMPL_UDEV` |
| Repository-local includes | [mulib-devfs](mulib-devfs.md), [mulib-parsec](mulib-parsec.md), [mulib-sysfs](mulib-sysfs.md) |
| Complete example | [`examples/modules/udev.c`](../examples/modules/udev.c) |

The include list includes conditional and implementation-only includes;
it is not a minimal link recipe. Use the example (and any setup header it
includes) for a complete switch configuration. See the integration guide
for dependency placement and platform-specific linking.

Compile the example from the repository root on Linux:

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -UNDEBUG -Ikernels examples/modules/udev.c -pthread -lm -ldl -o mulib-example
```
<!-- /manual-reference -->
