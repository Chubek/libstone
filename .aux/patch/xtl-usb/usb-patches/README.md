# Millstone USB communication kernels

Three sequential Git patches, seven C11 single-header modules. Prepared against
Libstone master manifest with 2335 modules (1591 implemented, 744 bounded).
Apply in order from repository root with `git apply --check` then `git apply`.
No external libraries: raw host access uses Linux kernel usbfs or Windows
system DLLs; serial uses OS APIs. The Windows SDK is needed to compile Win32.

| Patch | Modules |
|---|---|
| 0001 | usb, usb-host, usb-discovery |
| 0002 | usb-hid, usb-cdc, usb-msd |
| 0003 | usb-serial |

Each module has a manual, example, test, implementation switch and manifest
entry. Existing CMake test glob discovers `tests/test_usb*.c`; no CMake edit is
necessary. Counters become 2342 / 1598 / 744. The patches do not require the
previous barcode kernels at runtime, but manifest context assumes those three
entries are already present.

## Build and verification

From `millstone/`:

```sh
for f in tests/test_usb*.c; do
    cc -std=c11 -pedantic -Wall -Wextra -Werror -Ikernels "$f" -o /tmp/usb-test || exit 1
    /tmp/usb-test || exit 1
done
```

Observed: all seven tests with GCC and Clang, all seven with Clang ASan/UBSan,
combined C++17 compilation, all seven example programs compiled, Linux
pseudo-terminal loopback, and sequential patch application against a fixture
containing the inspected manifest prefix followed by all seven GCC tests.
Full repository build, Windows compilation, macOS/BSD compilation, physical USB
hardware tests and USB-IF compliance are not verified. Windows has an authored
WinUSB and SetupAPI implementation; macOS/BSD have POSIX serial source support
only. The transport abstraction allows more native backends without changes to
protocol kernels. No device driver is installed or automatically detached.

## Boundaries

- Raw USB synchronous control, bulk/interrupt, alternate settings and halt
  clearing on Linux/Win32. No native raw USB for macOS/BSD, isochronous transfer,
  async queues, hotplug monitoring, gadget stack or host controller driver.
- HID layout parsing, not a full HID usage tree or native hidraw/HIDClass API.
- CDC ACM controls only, not CDC networking.
- Mass storage BOT and SCSI read helpers, not UASP or a filesystem. Generic CDB
  operations may modify media; never use against a mounted disk.
- Serial 8N1 with OS-managed drivers, not vendor-specific chip protocols.
- Serialize use of each context, including close. A native device path does not
  imply permission or driver compatibility. Windows WinUSB devices must be
  bound to WinUSB; OS-owned classes often need a class-specific adapter.

See the module manuals for API and timeout details.
