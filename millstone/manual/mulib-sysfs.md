# mulib-sysfs

[Manuals](README.md) · [Library index](index.md)

Bounded text attributes, metadata and directory listings over a VFS
fixture/backend or native Linux files. This is not a device manager, permission
layer, filesystem sandbox or complete Linux sysfs API. No third-party libraries
or late feature-test macros are needed.

## Integration and example

Define `MULIB_IMPL_SYSFS` and dependency `MULIB_IMPL_VFS` exactly once each in C
implementation translation units. Include `mulib-sysfs.h` normally in other C/C++
translation units; no dependency switch is enabled by the header.

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -Ikernels examples/modules/sysfs.c -o /tmp/sysfs-example
/tmp/sysfs-example
```

The example resolves a path, reads a device number, vendor ID and speed, and
writes a boolean to a memory-backed fixture. It needs no privileges.

## Context and safe relative-path policy

`mulib_sysfs_init(&sys, vfs, root, max_bytes)` copies a normalized absolute root,
borrows the VFS pointer and sets a hard positive attribute-byte bound less than
`SIZE_MAX`. A NULL VFS selects **native Linux** I/O; initialization returns
`ENOTSUP` elsewhere. The context owns no allocation and needs no destructor.
VFS contexts/backends must outlive its use.

`mulib_sysfs_validate(relative)` enforces a nonempty slash-separated relative
path of at most 4095 bytes. It rejects absolute paths, repeated/leading/trailing
slashes, `.` and `..` components, backslashes, controls 0x01..0x1f and 0x7f.
Names such as `.hidden` and `name..suffix` are valid. No percent decoding, native
separator rewriting or Unicode normalization is performed.

`mulib_sysfs_resolve(sys, relative, output, capacity)` validates the relative
path and joins it to the normalized root without I/O. The **4095-byte combined
path** limit applies even when the caller provides a larger buffer. Capacity
includes the NUL terminator; output stays unchanged on failure. The relative
path may overlap the output buffer, which must be separate from the context.

**Native symlinks are followed**, as normal sysfs trees commonly contain them.
This is a lexical policy, not symlink-safe filesystem containment. Root and its
tree (including symlink targets) must be trusted. Do not use this API to confine
untrusted paths in a tree an attacker can modify. It has no `openat`/nofollow,
TOCTOU or mount-namespace guarantee. VFS normalization/routing also remains in
force: mounted descendants may intentionally route to another backend.

## Metadata and enumeration

`mulib_sysfs_getstat(sys, relative, &info)` reports `MULIB_VFS_FILE` or
`MULIB_VFS_DIRECTORY` and an advisory byte size. Output is unchanged on failure;
sysfs sizes often do not describe the data returned by a read.
`mulib_sysfs_list(sys, relative, visit, user)` visits immediate children with a
borrowed name and metadata, using `mulib_vfs_visit`. In both functions NULL or
the empty string selects the root; all other paths follow the relative-path
policy above. A nonzero callback stops enumeration with `ECANCELED`.

Native listings omit `.` and `..`, follow symlinks, and skip children that
disappear (including dangling symlinks) before their metadata lookup. Other
metadata errors abort the listing, potentially after callbacks. Special native
file types return `ENOTSUP`. The listing is unordered and is not a snapshot:
children may change after lookup, and a name reported by a callback is not a
guarantee that a subsequent operation will succeed. Callbacks must not retain
the borrowed arguments. VFS listings are delegated to the selected backend,
do not synthesize descendant mounts, and inherit its mutation and race rules.
Synchronize VFS access as required by the backend, including during callbacks.

## Bounded text I/O

`mulib_sysfs_read(sys, relative, output, capacity, &length)` reads complete text
including any newline. The buffer belongs to the caller; capacity includes a
convenience NUL padding byte. At most `min(max_bytes, capacity - 1)` bytes are
read, followed by a one-byte probe when needed. Additional data gives `ELIMIT`,
never silent truncation. An exact-boundary file is accepted. Embedded NUL gives
`EFORMAT`. Empty input is valid, including with capacity 1.

On any failure length is zero and output[0] is NUL when output/capacity are
provided; other bytes may have changed. NULL output, zero capacity or NULL length
is `EINVAL`. No read allocation occurs. Native reads use nonblocking open and
streaming reads plus an extra-byte probe, never `fseek` or reported file size.
Only regular native files are read; directories return `EISDIR` and other
opened file types return `ENOTSUP`, avoiding blocking reads from FIFOs.

`mulib_sysfs_write(sys, relative, data, length)` checks the same path and bound,
rejects embedded NUL and writes exactly the supplied text at offset zero. NULL
data is allowed only for zero length. It adds no newline and does not create or
truncate files. VFS writes first stat the attribute to require an existing file;
native Linux opens write-only and writes nonempty input in a single operation
(an `EINTR` before any bytes are written is retried).
Native write length must also fit `PTRDIFF_MAX`. Short writes are `EIO` and
are not retried: kernel store callbacks may have side effects, and retrying
could repeat an action.
The VFS stat and write are separate operations: a concurrent removal can allow
a creating backend to recreate the file. Callers must synchronize mutations if
that matters. Native writes open first and then check the opened object's type;
special files are not written, though opening a special path can itself fail.

On an ordinary file or VFS memory file, writing a shorter value **retains the
old suffix**. This API models offset-zero attribute store writes, not whole-file
replacement. Use `mulib_vfs_mem_put` for complete fixture replacement. Real
kernel attributes may reject bytes, trigger hardware actions or impose their own
format/permissions. Errors do not imply rollback; do not write arbitrary sysfs
attributes merely to test this module.

## Typed values

Typed reads use a 128-byte stack buffer: typed input is
limited to **127 bytes**, including whitespace, and also to `max_bytes`. Values
allow surrounding ASCII space/tab/LF/CR/vertical-tab/form-feed. Internal
whitespace, suffixes, units, empty input, and embedded NUL fail. Overflow
returns `ELIMIT`; malformed text gives `EFORMAT`.

- `mulib_sysfs_read_i64` and `mulib_sysfs_read_u64` parse decimal, including
  exact `INT64_MIN`, `INT64_MAX` and `UINT64_MAX` as applicable. Signed decimal
  permits one leading `+` or `-`; unsigned decimal permits neither. Leading
  zeros do not change the base.
- `mulib_sysfs_read_bool` accepts numeric 0 or 1 only, with optional leading
  zeros; another representable number is `EFORMAT`.
- `mulib_sysfs_read_hex_u64` parses unsigned hexadecimal up to `UINT64_MAX`,
  with or without a `0x` or `0X` prefix. For example, a PCI `vendor` attribute
  containing `0x8086` yields `0x8086`.
- `mulib_sysfs_read_devnum` parses a device `dev` attribute such as `"226:0\n"`.
  The major and minor numbers are unsigned decimal, each at most `UINT32_MAX`.
  Both output pointers are required and must be distinct.

`write_i64`/`write_u64` emit canonical decimal plus LF using a bounded 32-byte
stack buffer. `write_bool` accepts only integer 0 or 1 and writes `0\n` or `1\n`.
The attribute bound includes the emitted LF. Typed output pointers are required
and their values change only on success. Contexts and buffers are never retained.
All operations are synchronous and caller-synchronized.

## Errors and tests

Results share `mulib_vfs_result` (not errno): `EINVAL` for bad arguments/paths,
`ELIMIT` for path/content/capacity/numeric bounds, `EFORMAT` for bad text, `ENOENT`
for missing files, `EISDIR` for VFS directory writes, and propagated VFS errors.
Native `ENOENT`, `ENOTDIR` and `EISDIR` map to their VFS equivalents;
other native open/read/write/close failures map to `EIO`. Native access off Linux
is `ENOTSUP`. Lexical/typed helpers
allocate nothing; the chosen VFS backend may return `ENOMEM`.

`tests/test_virtual_files.c` covers traversal variants, missing attributes, exact
buffer/content boundaries, empty/NUL/malformed values, integer extrema/overflow,
typed writes, unchanged failed outputs, and optional read-only native Linux
`/proc/sys/kernel/pid_max` access. No host attribute write is part of the tests.
`tests/test-sysfs.c` separately covers native temporary files, listings, metadata,
callback cancellation, vanished entries and VFS races. Run with:
`cc -std=c11 -Wall -Wextra -Wpedantic -Werror -Ikernels tests/test-sysfs.c -o /tmp/test-sysfs && /tmp/test-sysfs`.

<!-- manual-reference -->
## Source and build reference

[Manual index](index.md) · [Integration guide](integration.md)

| Resource | Location |
| --- | --- |
| Header | [`kernels/mulib-sysfs.h`](../kernels/mulib-sysfs.h) |
| Implementation switch | `MULIB_IMPL_SYSFS` |
| Repository-local includes | [mulib-vfs](mulib-vfs.md) |
| Complete example | [`examples/modules/sysfs.c`](../examples/modules/sysfs.c) |

The include list includes conditional and implementation-only includes;
it is not a minimal link recipe. Use the example (and any setup header it
includes) for a complete switch configuration. See the integration guide
for dependency placement and platform-specific linking.

Compile the example from the repository root on Linux:

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -UNDEBUG -Ikernels examples/modules/sysfs.c -pthread -lm -ldl -o mulib-example
```
<!-- /manual-reference -->
