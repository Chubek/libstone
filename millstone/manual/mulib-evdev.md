# mulib-evdev

[Manuals](README.md) · [Library index](index.md)

Open a Linux evdev device for read-only access, receive raw events, and query
its identity, capabilities, and current state. The API uses a pollable file
descriptor with no library-owned allocation. The optional synchronized reader
uses caller-owned state.

## Integration and example

Define `MULIB_IMPL_EVDEV`, `MULIB_IMPL_DEVFS`, `MULIB_IMPL_SYSFS`, and
`MULIB_IMPL_VFS` exactly once each. Other translation units can include
`mulib-evdev.h` without implementation switches. The event type
`mulib_input_event_t` comes from `mulib-input.h`; using it here requires no
`MULIB_IMPL_INPUT` switch. Linux device operations require the Linux input
UAPI headers; where unavailable they return `MULIB_VFS_ENOTSUP` for valid
arguments. `mulib_evdev_has_bit` is portable.

From `millstone/`:

```sh
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -Ikernels examples/modules/evdev.c -o evdev-example
./evdev-example input/event0
```

The standalone regression test runs with mocked ioctls, pipe-backed event
fixtures, and `/dev/null` for the open/probe path:

```sh
make build/test-evdev && ./build/test-evdev
```

The CMake test `mulib_evdev_wire_integration` additionally decodes records built
with Linux's native UAPI structure via an unprivileged pipe. On x86 systems
with suitable Linux and glibc headers and 32-bit libgcc, `sh
tests/evdev-wire-i386.sh` also checks i386 time32 and time64 record layouts
and executes freestanding 32-bit pipe-backed decoder tests. It uses a
temporary empty glibc stub and does not link or test 32-bit libc. The opt-in
`MULIB_BUILD_I386_DEVICE_TESTS` CMake option registers the same check.
Neither test substitutes for a real input device and ioctl integration.
To opt into reading one event from a device you choose, configure CMake with
`-DMULIB_EVDEV_LIVE_DEVICE=input/eventN` and run `ctest -R '^mulib_evdev_live$'`.
This test never grabs or writes to the device and does not print event contents;
it skips if access is denied or no event arrives within two seconds. It runs
only when explicitly configured with a `/dev`-relative path.

The [example](../examples/modules/evdev.c) queries an explicitly named device
and waits up to one second for events. The path is relative to `/dev`, including
for an `input/by-id/…` symlink. Reading requires the caller to have permission
to open the node.

## Opening and reading

`mulib_evdev_open` opens a devfs-relative character device nonblocking,
read-only, and close-on-exec. It checks the evdev protocol ioctl before
returning the descriptor. `ENOTSUP` means the node rejected that ioctl or the
native interface is unavailable. A failed protocol probe retains its `errno`
after closing the descriptor. Follow the [devfs root and symlink
policy](mulib-devfs.md). The caller owns the returned descriptor and closes it
with `close(fd)`; keep it nonblocking and synchronize reads, state queries and
close.

`mulib_evdev_read` attempts one batch of up to the supplied capacity (in
events), capped at `MULIB_EVDEV_READ_MAX`. It retries `EINTR`, and `OK` with
zero events means the queue is empty. With edge-triggered polling, keep reading
until that zero-count result. Unplug, revocation, or EOF returns `ENOENT`.
Event storage is unchanged on error; malformed records return `EFORMAT`
after consuming the batch. Events retain their raw Linux type, code and
value, with timestamps in microseconds in the device's existing clock domain.
Raw events can contain codes or values that the higher-level `mulib-input`
validation does not accept.

A batch can split a report. Use `EV_SYN/SYN_REPORT` to delimit reports. After
`EV_SYN/SYN_DROPPED`, ignore events through the next `SYN_REPORT` and resync
any state your application maintains. The raw reader exposes the marker and
does not perform automatic resynchronization.

## Opt-in dropped-event recovery

**Snapshots are not atomic with the event stream or with one another.** The
kernel can discard queued events of each queried key/switch/LED/sound type on
this fd. The reader drains the queue before querying, but events arriving
during queries can still be delivered afterwards even when their values are
already reflected in the snapshot. Changes between ioctls can produce a
mixed-time snapshot; multitouch axes and tracking IDs may disagree temporarily.
Consumers needing a
strictly ordered, atomic reconstruction cannot obtain one from this API.
Relative motion, repeats, and other transient events lost during overflow
cannot be reconstructed.

Initialize `mulib_evdev_sync sync = MULIB_EVDEV_SYNC_INIT` and call
`mulib_evdev_sync_read(fd, &sync, &event, &snapshot, &status)` repeatedly.
`EVENT` returns one raw event, `EMPTY` means the nonblocking queue is empty,
`WAITING` means recovery is in progress and the queue is empty, `MORE` means
the recovery work budget was exhausted and the caller must retry immediately,
and `SNAPSHOT` asks the caller to replace its tracked persistent state. Two
additional statuses report recovery that did not converge:

- `UNSTABLE` means the bounded snapshot retry limit
  (`MULIB_EVDEV_SYNC_RETRY_MAX`, currently 4) was reached because further
  `SYN_DROPPED` markers raced repeated snapshot attempts. No snapshot is
  published. The object stays in recovery and can be retried; a busy or
  overflow-prone device may keep returning `UNSTABLE`.
- `STALE` means the device identity changed between recovery attempts. No
  snapshot is published and the object is poisoned: every later call returns
  `STALE` without consuming events until the object is reinitialized. Discard
  tracked state and reopen the device rather than mixing two generations.

The reader consumes `SYN_DROPPED` and ignores everything through the next
`SYN_REPORT`, even across calls and repeated drops. It then discards queued
events until a nonblocking read finds the queue empty, before querying state.
A further drop encountered during this drain requires another report boundary.
Draining intentionally loses even valid queued transient events. It processes
at most `MULIB_EVDEV_READ_MAX` recovery records per call, whether it is waiting
for a report boundary or draining afterwards. `MORE` requires an immediate
retry without waiting for another readiness notification. `WAITING` means the
queue was empty before the boundary; wait for readiness. For edge-triggered
polling keep reading until `EMPTY` or `WAITING`. A continuously busy device
may delay a snapshot indefinitely.

Recovery adds two bounded consistency checks around each snapshot attempt:

1. At the first drop, and again before and after the state queries, it reads a
   bounded identity hash built from `EVIOCGVERSION`, `EVIOCGID` and the
   `EVIOCGNAME`, `EVIOCGPHYS` and `EVIOCGUNIQ` strings. Missing, unsupported
   and truncated strings are hashed as distinct stable markers. If an identity
   query fails in an unstable way, generation comparison is skipped for that
   attempt rather than producing a false `STALE`. A changed identity reports
   `STALE`, not a snapshot.
2. After draining and querying, it performs one nonblocking read. If that
   record is another `SYN_DROPPED`, the snapshot is discarded and the reader
   re-enters boundary recovery, up to `MULIB_EVDEV_SYNC_RETRY_MAX` attempts in
   the same recovery episode. If it is an ordinary event, the event is held in
   the sync object and returned by the next call as `EVENT`, so a record that
   raced the ioctls is neither lost nor reordered ahead of the snapshot.
   Nothing is published until this check completes.

A snapshot is therefore published only after the stream reached a
`SYN_REPORT` boundary, the queue drained under the per-call budget, and the
post-query check found no new drop. This narrows the race window; it does not
eliminate it. Ioctls are still not atomic with the stream, an event can still
arrive just after the check, and a drop that the kernel did not report cannot
be observed.

The snapshot contains event type and absolute-axis capability bitmaps,
key/switch/LED/sound state, supported absolute-axis info, and for type-B
multitouch each advertised `ABS_MT_TOUCH_MAJOR` through `ABS_MT_TOOL_Y` axis
at `slots[code - ABS_MT_TOUCH_MAJOR][slot]`. `slot_count` is zero without
`ABS_MT_SLOT`. Type-A multitouch contacts cannot be recovered as slots.
Other event classes are not reconstructed. The API does not maintain a running
cache or generate synthetic delta events like libevdev.

`mulib_evdev_sync_changes(&sync, &keys, &axes)` copies the `EV_KEY` and
`EV_ABS` codes whose events were observed and discarded during the most recent
recovery, and returns nonzero if either mask is nonempty. This lets a consumer
conservatively rescan or invalidate state for codes it missed. It is evidence
of change, not proof of completeness: the kernel can discard events before
reporting `SYN_DROPPED`, and `EV_REL`, repeats and other transient classes are
never represented. The masks do not contain values, and the reader never
invents relative-motion events to fill the gap.

Queries can fail after consuming the boundary and after earlier ioctls have
already modified the kernel queue. On failure the snapshot, event and status
outputs are unchanged and the reader remains in recovery: retrying repeats the
entire snapshot, not a rollback. A failed identity or snapshot attempt does not
publish partial state. A slot range over 256 returns `ELIMIT`; unsupported slot
ioctls return `ENOTSUP`. Unplug returns `ENOENT`. The application must treat
its old state as invalid throughout recovery, including a `WAITING` result; on
unrecoverable failure close or reopen the device. In particular, `EFORMAT`
from a malformed consumed event can hide a marker or boundary, so discard this
stream and reopen it rather than assuming retry recovers synchronization. Use
one sync object per open file description, exclusively own reads and state
ioctls, do not mix raw and synchronized reads, and do not reinitialize it
midstream. A snapshot is only produced after a drop, not at open; applications
needing initial state must establish it separately, with the same race
limitations. Snapshot output uses approximately 17 KiB; the sync object holds
two 128-byte change bitmaps plus one held event, and the implementation uses a
similar temporary stack allocation per call.

Residual limitations, stated plainly:

- The ioctl queries are not atomic with the stream or with each other. Values
  can be captured at different instants, and multitouch state can be
  internally inconsistent for a moment.
- Events, including drops, can arrive immediately after the final check. A
  snapshot may already reflect an event that is still queued, or a later event
  may change state again; the reader cannot close that window.
- The identity check is a bounded heuristic. Devices with identical IDs and
  identical or unreadable strings are indistinguishable, and transient ioctl
  errors disable comparison for that capture.
- Lost relative motion, autorepeat state, and other transient events are
  unrecoverable. The API never fabricates relative motion or synthetic deltas.
- A device that continuously drops events can prevent convergence; `UNSTABLE`
  is a report of that condition, not a repaired snapshot.

## Device queries

- `mulib_evdev_get_info` returns the evdev protocol version along with bus,
  vendor, product and hardware version.
- `mulib_evdev_get_string` reads a device name, physical path, or unique ID
  into a caller buffer. Missing strings return `ENOENT`; a result that
  would truncate returns `ELIMIT`. Capacity includes the terminating NUL.
- `mulib_evdev_capabilities(fd, 0, ...)` gets supported event types.
  Passing an event type such as `EV_KEY` or `EV_ABS` gets its supported
  codes. Use `mulib_evdev_properties` for `INPUT_PROP_*` bits. These queries
  return architecture-independent 1024-bit bitmaps; use `mulib_evdev_has_bit`
  with Linux event/property constants from `<linux/input.h>`.
- `mulib_evdev_state` queries current keys, switches, LEDs or sound state.
  The kernel may discard pending events of the queried type on the same
  fd. `mulib_evdev_get_absinfo` obtains the current value and limits of a
  supported absolute axis.
- `mulib_evdev_mt_slots` reads the first `count` type-B multitouch slots
  for one supported `ABS_MT_*` axis, using `EVIOCGMTSLOTS`. Query
  `ABS_MT_SLOT` with `mulib_evdev_get_absinfo` to discover the slot range;
  count must be positive, no larger than that range or
  `MULIB_EVDEV_MT_SLOTS_MAX`, and starts at slot zero. Unsupported axes or
  devices return `ENOTSUP`; older kernels may reject the ioctl. This is a
  snapshot for one axis, not an atomic snapshot across axes.
- `mulib_evdev_grab(fd, 1)` requests exclusive delivery; `grab(fd, 0)` releases
  it. A grab prevents other consumers from receiving events, so use it only
  deliberately and release it promptly. Closing the fd also releases it.
  `mulib_evdev_set_clock` requests a Linux `CLOCK_*` timestamp source with
  `EVIOCSCLOCKID`; support and accepted clocks depend on the kernel.
- `mulib_evdev_sysfs_path` reads the `dev/char/M:m/dev` attribute through the
  configured [sysfs context](mulib-sysfs.md), checks that it matches the open
  descriptor's device number, and returns the rooted `dev/char/M:m` link
  path. It accepts any character-device descriptor with matching sysfs
  identity and does not probe for evdev or canonicalize the symlink. The
  lookup can fail during hotplug, and a device number is not a permanent
  identity. Use the same machine's trusted devfs and sysfs views.

All operations use `mulib_vfs_result`. An unsupported ioctl or absent axis
can return `ENOTSUP`, invalid arguments or event types return `EINVAL`, other
native syscall failures generally return `EIO`, and devfs/sysfs errors pass
through unchanged.

This is a low-level subset of evdev, not a libevdev replacement: it does not
track a running event cache, enumerate devices, synthesize synchronization
events, or coordinate snapshots with concurrent readers.
