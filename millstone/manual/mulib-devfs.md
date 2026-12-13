# mulib-devfs

[Manual index](index.md) · [Integration guide](integration.md)

Read-only discovery, identity and opening of Linux character and block devices.
Define `MULIB_IMPL_DEVFS` and its dependency `MULIB_IMPL_VFS` once each.

- `mulib_devfs_init` copies a normalized absolute root (`NULL` selects `/dev`).
  `mulib_devfs_resolve` joins a relative name such as `input/event0`. Absolute
  paths, dot components, repeated or trailing slashes, backslashes and control
  bytes are rejected.
- `mulib_devfs_stat` and `mulib_devfs_fstat` return the target kind and
  major/minor numbers. `mulib_devfs_list` visits immediate device-node children,
  optionally filtered by kind, in filesystem order (`NULL` path lists the root).
  It does not open devices. Names and device records are borrowed during each
  callback; returning nonzero stops the scan with `MULIB_VFS_ECANCELED`.
- `mulib_devfs_open` returns a caller-owned descriptor opened read-only,
  nonblocking and close-on-exec. Use `MULIB_DEVFS_ANY` or select a concrete
  kind. `mulib_devfs_open_device` requires the exact expected kind and device
  numbers. Both compare type, device numbers, filesystem device and inode
  before and after opening. Descriptors work with
  ordinary native APIs and must be closed by their owner.
- `mulib_devfs_sysfs_path` uses a device identity to format a path such as
  `dev/char/1:3`, relative to the [sysfs](mulib-sysfs.md) root.

Functions return `mulib_vfs_result` (`MULIB_VFS_OK` is zero). Path formatting and
device-number formatting are portable; native operations return
`MULIB_VFS_ENOTSUP` off Linux. Native lookup follows symlinks, including
`/dev/disk/by-*` and `/dev/input/by-*` aliases, even when they lead outside the
root. **The root, its ancestors, and all symlink targets must be trusted.**
Lexical path validation does not provide filesystem confinement.

Enumeration and identity checks are snapshots; entries can change during
hotplug. Listing opens a directory but looks up children by pathname, so a
renamed or replaced directory can yield entries from a different tree.
Pre/post-open comparisons detect many replacements, not all: inode numbers can
be reused, and an unexpected target's open operation has already happened
before the descriptor is checked. Even read-only, nonblocking opens can invoke
device-driver behavior. Do not use these checks to authorize hostile paths or
as a guarantee that a device is safe to open. Opening may fail due to device
permissions or hotplug. `EFORMAT` also reports an identity mismatch.

On platforms without an atomic close-on-exec open flag, the fallback sets
`FD_CLOEXEC` afterward and can race with a concurrent fork/exec.

See the [header](../kernels/mulib-devfs.h) and
[example](../examples/modules/devfs.c):

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -Ikernels examples/modules/devfs.c -o mulib-devfs-example
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -Ikernels tests/test-devfs.c -o test-devfs && ./test-devfs
```
