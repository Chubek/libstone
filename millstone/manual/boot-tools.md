# Linux boot and supervision kernels

These nine static-inline headers work independently. Define the listed dependencies'
implementation macros in exactly one C translation unit. Consumers can use their
own boot policy, event loop and service configuration.

## Build and test

From millstone with a C11 compiler and Make, run

```sh
make check-boot-tools build/mkinitramfs
build/mkinitramfs ./static-init > initrd.cpio
```

Supply a **statically linked** Linux PID 1 that stays alive. The example reads
one executable into memory and writes uncompressed newc to stdout. It includes
dev/console, dev/null and directories for proc, sys, run and tmp. It doesn't
check the ELF interpreter, add shared libraries or mount filesystems.

For Linux integration tests install libuv development files, libmount.so.1 and
libblkid.so.1. Use a kernel supporting waitid on pidfds and a mounted procfs.

```sh
make check-boot-linux
# Alternatively, after building the repository's third_party/libuv
make check-boot-linux UV_CFLAGS=-I../third_party/libuv/include \
    UV_LIBS=/absolute/path/to/libuv.a
```

The Linux test uses a temporary image, a child process, SIGUSR1 and a timer.
It needs no block devices, privileged mounts or firmware access.

## Boot and image construction

* **mulib-initramfs.h** uses MULIB_IMPL_CPIO. Pass a zero-initialized array
  of mulib_cpio_entry_t with relative NUL-terminated names, modes including
  file type, data and size, plus device numbers when needed. List directories
  before their children. Supply a nonempty executable regular file named init.
  Symlink data excludes a terminator. Duplicate names, dot segments, paths
  under symlinks, missing parents and hard-link semantics are unsupported.
  The builder derives name lengths, inode numbers and link counts. It preserves
  uid/gid and assigns one timestamp to all entries. Call with NULL output to
  measure, then supply disjoint storage. Return 0 means success.
* **mulib-e820-fit.h** accepts decoded mulib_bios_memory_t records. Set
  attribute bit 0 for enabled entries. Pass the loader, stack and occupied
  buffers as extra enabled type-2 records. The result is a physical address
  within one available record. The function neither reserves nor maps it.
* **mulib-efistub.h** uses MULIB_IMPL_UEFI and MULIB_IMPL_UEFIUTILS. Bind the
  native firmware callbacks and supply a complete device path to a Linux EFI
  application, including the volume path. Use a writable UTF-16 command line
  with the final NUL counted in units, e.g. `initrd=\boot\initrd.cpio console=ttyS0`.
  Keep buffers live through StartImage. On protocol lookup failure the helper
  attempts to unload the unstarted image. The Linux stub handles boot services
  exit. The unit test models firmware calls with the UEFI calling convention.
* **mulib-bootvm.h** fills a borrowed, NULL-terminated argument vector. Use
  20 slots and check the returned argc before passing the arguments to your
  process launcher. Direct mode uses kernel and initrd paths. BIOS and UEFI
  modes use trusted local images with QEMU format detection and snapshot mode.
  UEFI expects a standalone firmware ROM suitable for -bios. ArchVirt mode
  uses its x86_64 KVM BIOS contract and requires a disposable compatible disk.
  The helper doesn't spawn a VM. Tests inspect arguments only.

## Linux host and service management

* **mulib-util-linux.h** uses dlopen and requires -ldl on older glibc.
  mulib_mount_walk accepts an fstab or /proc/self/mountinfo path. Its callback
  receives context, source, target, type and options. Fields may be NULL.
  mulib_blkid_probe passes context, name, data and byte length for each
  discovered tag. Copy values during callbacks. Return zero to continue.
* **mulib-pidwatch.h** requires _GNU_SOURCE and MULIB_ENABLE_PIDWATCH before
  including headers. Open a pidfd before any other code reaps the child.
  Poll for readability, collect once, then close the descriptor. Keep a
  separate wait loop for adopted children when writing PID 1.
* **mulib-uvloop.h** requires MULIB_ENABLE_UVLOOP, libuv and platform feature
  macros such as _GNU_SOURCE. Use zeroed, stable watcher storage. UV_POLL
  borrows its fd. Stop watching before closing that fd. Close even one-shot
  timers and run the loop until each handle pointer clears before freeing
  storage. See tests/boot-tools-linux.c for the pidfd integration.
* **mulib-restart.h** uses a monotonic millisecond clock. One state per service
  tracks capped exponential delay and attempts in a fixed window. A return of
  1 schedules reconsideration at the window boundary. Reset the state on a
  deliberate policy change.

## Package planning

**mulib-pkgplan.h** uses MULIB_IMPL_SEMVER. Supply one candidate per name
and numeric major/minor/patch bounds. Each rule ties an owner index to a
required or conflicting name. Bounds include the minimum and exclude the
maximum. An all-zero maximum has no limit. Include retained packages among
the roots. Supply separate state and order arrays of n size_t entries.
On success order[0..used) contains indices with dependencies first. The plan
is deterministic for a fixed input order. Missing candidates, conflicts and
cycles return distinct errors. Version selection, repository trust and file
installation remain caller responsibilities.
