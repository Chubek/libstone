# Tilly's optional ArchVirt launcher

`tilly-vm` launches freestanding guest programs using the ArchVirt C API.
It is separate from `tilly run` and `tilly marble run`. There is deliberately
no fallback to ordinary host execution, and Marble's package environment is
not a VM or an isolation boundary.

## Build and try

Use Linux x86-64, a C/C++20 toolchain, and a working ArchVirt installation
(see [ArchVirt build instructions](../../../cornerstone/ArchVirt/README.md)).
The installed C ABI is named `libdomvirt` for compatibility. The default
ArchVirt prefix is `/usr/local`; set `ARCHVIRT_PREFIX` (and, if needed,
`ARCHVIRT_INCLUDE` or `ARCHVIRT_LIBDIR`) to match your installation.

From the libstone root:

    make -C mortarstone/tilly/vm ARCHVIRT_PREFIX="$HOME/.local"
    printf '20 22\n' > /tmp/tilly-vm-input
    mortarstone/tilly/vm/build/tilly-vm run \
      mortarstone/tilly/vm/build/add.elf \
      --input /tmp/tilly-vm-input --memory-mib 64 --timeout-ms 5000

On a host with working `/dev/kvm` this example prints `42` followed by a
newline. `add.elf` actually adds its input numbers in the guest; the host
does not interpret the input or translate a host command. `--input` is
optional. The launcher accepts up to 16 MiB of guest ELF and up to 1 MiB
of input data, both copied from regular files. It does not expose host
paths to the guest. The selected files cannot be symlinks.

## Guest and isolation contract

- Only the native `x86_64` KVM backend is requested. No automatic backend,
  software emulation, BIOS disk, embedded Domix/firmware, host shell, host
  terminal input, control socket, network device, or filesystem sharing
  is configured. KVM initialization failures stop the launch.
- The worker gets sealed copies of the guest ELF and optional input in
  anonymous descriptors; before initialization it clears its environment,
  closes inherited descriptors, redirects its standard streams to
  `/dev/null`, and sets `no_new_privs`. This does not sandbox ArchVirt's host
  process itself. Use a trusted ArchVirt installation, and consider a
  separate OS-level sandbox for programs exposed to hostile users.
- The executable must implement the
  [ArchVirt direct-boot ABI](../../../cornerstone/ArchVirt/include/archvirt_boot.h).
  A normal Linux executable or a `.tly` Marble project is **not** a guest ELF.
  ArchVirt's bundled Domix does not provide the Linux/CCAMR/Tilly runtime
  needed to run such binaries. To run Tilly code in this VM, supply a
  freestanding guest runtime or a separately compiled Tilly guest binary.
  There is no host-side loading of Marble modules or conversion via a shell.
- ArchVirt starts the guest with `ArchVirtBootInfo*` in `RDI`. The input copy
  is in guest RAM at `image_base`/`image_size` when present. The example uses
  byte writes to `serial_base` and `HLT` to end execution. The linker script
  uses the x86-64 profile's `0x200000` identity-mapped kernel region.
- On successful halt stdout is buffered, escaped serial output (newlines,
  tabs, and printable ASCII remain readable; backslashes and other bytes
  are escaped). Guest bytes cannot supply the worker's success status or
  terminal escape sequences. More than 64 KiB of output is an error. A
  clean halt returns the launcher's status 0, not a Linux process exit
  code. A worker/VM error returns 1; wall-clock timeout terminates the
  worker and returns 124. Timeout includes ArchVirt initialization and run
  time, not copying the caller's input files.

`make -C mortarstone/tilly/vm test` builds the example ELF and tests the
real launcher process against an ArchVirt API test double. It exercises
the exact KVM configuration, descriptor staging and seals, stripped
environment, serial escaping, output limit, absent KVM error propagation
and timeout. It does not emulate or claim a VM boot.
`make -C mortarstone/tilly/vm test-kvm` links against the actual ArchVirt
library and checks the guest output; it skips if `/dev/kvm` is inaccessible.
