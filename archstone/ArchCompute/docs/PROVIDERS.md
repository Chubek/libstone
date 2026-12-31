# Native providers, device drivers and IPC

## OpenCL

When enabled and a genuine ICD is installed, enumerate available devices,
check compiler and endian compatibility, query global memory and allocation
limits, create an OpenCL context and command queue, compile the fixed known
elementwise kernel and allocate/copy/read real buffers. OpenCL never receives
arbitrary user source from this API. Each state serializes dispatches. Devices
with the CPU type share the host CPU domain. No ICD or no available device
returns an empty resource list; an initialization or dispatch error is reported.

## Linux demo kernel UAPI

drivers/linux/acdemo.c is a real out-of-tree Linux miscdevice module. It provides
a fixed-size, pointer-free capability query and bounded pure u32 operation
request, with kernel-owned copied buffers, checked opcode/extent, and copied
results. It performs software computation in kernel space and is useful only
as an example of a driver/provider contract. It accesses no physical MMIO,
DMA, firmware, or other devices and does not provide a privileged execution hatch.

Build explicitly against headers for the target Linux kernel:

```sh
make -C drivers/linux KDIR=/lib/modules/$(uname -r)/build
```

The embedding owner/admin decides whether to install and load a module on a
compatible test machine using its normal module signing and access policy.
ArchCompute never installs or loads drivers, binds PCI devices, starts DMA,
or requires root automatically. The device defaults to mode 0600. The native
kernel_device(Resource, path) adapter opens only a caller-selected existing
character device, checks the capability handshake, intersects its limits,
and invokes bounded ioctls. /dev/null and incompatible descriptors fail.
The C ABI equivalent is ac_engine_add_kernel_device.

## IPCtk service

The current transport uses a real IPCtk FdHandle to own duplicates of
explicit inherited POSIX descriptors. They must be private, connected,
dedicated read/write endpoints. Duplicate descriptors share the nonblocking
status flag with the original file description; the service sets O_NONBLOCK.
The caller closes its own unused ends. A single client channel is serialized.
It can also run over existing trusted full-duplex streams (e.g. an already
authenticated SSH transport supplied by the embedding program). ArchCompute
itself neither starts SSH nor opens remote listeners.

`archcompute serve READ_FD WRITE_FD` runs the SIMD worker. The worker first
negotiates the protocol and capabilities. Every frame is little-endian u32
words. Header: magic 0x31435041, monotonically increasing sequence, ComputeIR
type, operation, count, status. Sequence zero is a hello; its successful
reply contains six words: type mask, op mask, max tile words, memory low word,
memory high word, protocol version. Each request carries one or two word
arrays (one for sum, two for binary operations). The reply carries exactly the
reported output word count. Errors, invalid order, unsupported capabilities,
truncated frames, peer closure or timeout fail closed. There is a per-frame
1,048,576-word ceiling, per-request timeout and service request-count ceiling.
The client intersects the peer's advertised capability with its own local
policy; it never grants privileges based on a remote descriptor alone. No
filesystem paths, native code, module loads, raw memory addresses or scripts
are accepted by this service.

## Further physical resource providers

Use native vendor APIs first; next scoped userspace driver providers through
the OS device framework; kernel modules only when a specific documented
device requires privileged access. A real device provider must define its
memory domains, command ABI, queue semantics, interrupts, reset/recovery,
permissions, isolation, DMA/IOMMU contract, driver version and capabilities.
GPU/NPU/DSP/FPGA/ASIC descriptors do not on their own implement any of those.
