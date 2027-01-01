# ArchCompute continuation register

## Incremental implementation status

The following additions are partial and do not close the priorities below:

- Experimental u32 tensor layer with checked strides, work and live-memory
  limits, elementwise operations, whole-tensor sum, axis reductions and
  inclusive scans, and rank-2 matmul. Elementwise and whole-tensor sum
  graphs lower to the vector engine; axis and matrix operations use the
  reference interpreter.
- Host-only budgeted allocations with scoped, conflict-checked map leases.
  Separately, opt-in C++ engine budgeting releases values at last use and
  accounts for reduction scratch. It excludes provider memory and does not
  retile over-budget plans.
- ComputeML 2 metadata validation, without hardware access authorization.
- Persistent CPU worker pools, synchronous OpenCL buffer reuse, and OpenCL
  device-side u32 sum with internal event dependencies.
- Opt-in critical-path placement estimates queue and transfer costs. The
  LibEvt C++ DAG executor overlaps ready work across distinct domains, retires
  buffers after the last consumer, and provides futures, cooperative cancellation
  and exception propagation. It counts aggregate graph values and reduction
  staging against a conservative host budget. The separate small-DAG
  certificate covers structure and aggregate buffer size.
- Optional Vulkan 1.1 provider runs eight u32 elementwise operations through
  an in-tree GLSL shader compiled to SPIR-V, device-local buffers, explicit
  transfers and a fence. No Vulkan float, reduction or resident tensor profile
  is advertised.
- Optional Linux CUDA provider uses the actual NVIDIA driver and a fixed
  SM 7.5 device image with forward-JIT PTX. It advertises u32 elementwise
  operations and sum, plus f32 add/subtract/multiply. CUDA and Vulkan
  resources reporting the same hardware UUID share a scheduling domain.
- LibEvt jobs are exposed through appended C ABI v1 entries and a Python
  SDK with explicit loop pumping, owning results and cooperative cancellation.
- Optional Amalgam8 lowering emits deterministic C99 headers for the u32
  ComputeIR v1 vector profile. It does not invoke a native toolchain or load
  artifacts. See [compiler ABI and integration limits](docs/COMPILER.md).
- Append-only v1 C function-table additions, randomized DAG checks and an
  opt-in Clang parser fuzz target. See [parser validation](docs/VALIDATION.md)
  for the 20,000-run sanitizer smoke test and reproduction commands.
- Installable Python wrapper wheel (Python 3.10+) using the separately
  installed native SDK. Platform-specific native library wheels remain open.

Integrated validation on Linux 7.3.11-2-omarchy x86_64, Intel Core i5-4460,
GCC 16.2.1, repository base d0e15760d3cc8348b2bfe553b55bd80ae36b057a
plus the working-tree changes:

```
cmake -S archstone/ArchCompute -B /tmp/opencode/archcompute-integrated -DCMAKE_BUILD_TYPE=Debug -DARCHCOMPUTE_WITH_OPENCL=OFF -DARCHCOMPUTE_TEST_ARCHITECTURES=ON
cmake --build /tmp/opencode/archcompute-integrated -j 4
ctest --test-dir /tmp/opencode/archcompute-integrated --output-on-failure -j 2
```

Result: 11/11 tests passed, including IPC, the demo, and ArchBE. This run did
not exercise OpenCL. The previously observed demo failure during a concurrent
shared-workspace build was not reproduced in this clean build; its cause is
not established.

The OpenCL-enabled build at `/tmp/opencode/archcompute-opencl-build` was
also rebuilt after integration. With the locally built PoCL 8.0-pre CPU ICD
and the system OpenCL loader, the following produced 11/11 passing tests,
including the dedicated device-side u32 reduction test:

```
cmake --build /tmp/opencode/archcompute-opencl-build -j 4
env OCL_ICD_VENDORS=/tmp/opencode/archcompute-pocl/ocl-vendors POCL_BUILDING=1 ARCHCOMPUTE_REQUIRE_OPENCL=1 ctest --test-dir /tmp/opencode/archcompute-opencl-build --output-on-failure -j 1
env OCL_ICD_VENDORS=/tmp/opencode/archcompute-pocl/ocl-vendors POCL_BUILDING=1 ARCHCOMPUTE_REQUIRE_OPENCL=1 /tmp/opencode/archcompute-opencl-build/archcompute_test
```

This is CPU ICD validation, not evidence of physical GPU compatibility.

### Vulkan, LibEvt and Linux guest verification

On the Linux x86-64 host above, the combined GCC 16.2.1 Debug build with
Vulkan, OpenCL, LibEvt, IPCtk and ArchBE validation passed **14/14 CTests**.
Vulkan 1.1 dispatches passed on the NVIDIA GeForce GTX 1660 (discrete,
NVIDIA 620.85.02) and Intel HD Graphics 4600 (integrated, Mesa hasvk 26.3.1)
using Vulkan-Headers/Loader 1.4.363.0 and glslang 16.6.0. Checks compare all
advertised operations against the scalar provider and exercise upload/download,
buffer growth and reuse, tiling, aliased host output, and rejected dispatches.

```
cmake -S archstone/ArchCompute -B /tmp/opencode/archcompute-current -DCMAKE_BUILD_TYPE=Debug \
  -DARCHCOMPUTE_TEST_ARCHITECTURES=ON -DARCHCOMPUTE_WITH_LIBEVT=ON \
  -DLibEvt_DIR=/tmp/opencode/libelvi-stage/lib/cmake/LibEvt \
  -DOpenCL_INCLUDE_DIR="$PWD/third_party/OpenCL-Headers"
cmake --build /tmp/opencode/archcompute-current -j 4
OCL_ICD_VENDORS=/tmp/opencode/archcompute-pocl/ocl-vendors POCL_BUILDING=1 \
  ARCHCOMPUTE_REQUIRE_OPENCL=1 ARCHCOMPUTE_REQUIRE_VULKAN_GPU=1 \
  ctest --test-dir /tmp/opencode/archcompute-current --output-on-failure -j 2
```

The minimal GCC 16.2.1 build with strict C11 and C++ warnings as errors
passed 9/9 CTests with OpenCL, Vulkan, LibEvt and IPCtk disabled. The DAG
and tensor tests passed with Clang 23.1.5 ASan/UBSan instrumentation on
ArchCompute. The installed Python wheel passed the SDK test against the
separately built shared library and ran a vector multiply on the GTX 1660.

Separately, a diskless QEMU 11.1.3 guest booted Linux 7.3.11-2-omarchy,
loaded the demonstration module built against the same kernel, passed 27
differential dispatches and invalid UAPI requests, unloaded the module and
powered down. No module was loaded on the host. This tests the Linux kernel
software service, not a physical accelerator driver.

```
TMPDIR=/tmp/opencode python3 archstone/ArchCompute/tests/linux_kdev_vm.py \
  --kernel /usr/lib/modules/7.3.11-2-omarchy/vmlinuz \
  --headers /lib/modules/7.3.11-2-omarchy/build
```

### CUDA, asynchronous SDK and compiler verification

The combined Linux x86-64 build passed **19/19 CTests** with CUDA, Vulkan,
OpenCL, Amalgam8 and LibEvt enabled. The CUDA image was built using official
NVIDIA headers and `nvcc` 13.5.79. It ran on the GTX 1660 (SM 7.5, NVIDIA
620.85.02, Driver API 13.5) with both forced PTX JIT and PTX JIT disabled.
CUDA and Vulkan reported the same scheduling domain for that device.

```
python3 -m pip install --target /tmp/opencode/archcompute-cuda-sdk --no-compile \
  nvidia-cuda-runtime==13.5.76 nvidia-cuda-nvcc==13.5.79.post1
cmake -S archstone/ArchCompute -B /tmp/opencode/archcompute-cuda-build -DCMAKE_BUILD_TYPE=Debug \
  -DARCHCOMPUTE_WITH_CUDA=ON -DCUDAToolkit_ROOT=/tmp/opencode/archcompute-cuda-sdk/nvidia/cu13 \
  -DARCHCOMPUTE_WITH_AMALGAM8=ON -DARCHCOMPUTE_WITH_LIBEVT=ON \
  -DLibEvt_DIR=/tmp/opencode/libelvi-stage/lib/cmake/LibEvt \
  -DARCHCOMPUTE_TEST_ARCHITECTURES=ON -DOpenCL_INCLUDE_DIR="$PWD/third_party/OpenCL-Headers"
cmake --build /tmp/opencode/archcompute-cuda-build -j 4
OCL_ICD_VENDORS=/tmp/opencode/archcompute-pocl/ocl-vendors POCL_BUILDING=1 \
  ARCHCOMPUTE_REQUIRE_OPENCL=1 ARCHCOMPUTE_REQUIRE_VULKAN_GPU=1 ARCHCOMPUTE_REQUIRE_CUDA=1 \
  ctest --test-dir /tmp/opencode/archcompute-cuda-build --output-on-failure -j 2
```

Separately, strict GCC 16.2.1 C/C++ SDK builds passed 12/12 CTests with
LibEvt enabled and 11/11 with it disabled. Clang 23.1.5 ASan/UBSan tests
passed for the C, C++, and Python DAG interfaces (Python leak detection off).
The original C header worked against the enlarged v1 table, and the Python
wrapper worked with a pre-DAG library. Amalgam8-generated C99 matched the
scalar result for 10,755 output words when built with GCC and Clang.

## Baseline and acceptance

0.1.0 is a functional C++20/C11/Python resource runtime. Keep existing API and
protocol v1 compatibility. Extend via versioned types; do not relabel a virtual
provider as physical hardware. Every added provider needs executable tests
on a genuine supported device or explicitly labeled simulation plus failure
tests. Record precise source commit, hardware, driver, runtime, commands,
outputs, and supported operation profile. Keep disabled capabilities visible.

Implemented: typed vector DAG, bounded parsing, Grafitt graph, scalar, multicore and
Simdette providers, real OpenCL provider, optional native callback/Extens1bl
policy adapters, virtual resources, versioned C ABI, Python SDK, actual
ArchML and ArchBE RISCV64IM semantic providers, local cost synthesis with
Henpeck and replay, ZethaDB profile persistence, IPCtk local worker transport,
Linux read-only PCI/USB inventory, kernel demo UAPI and module.

## Priority 1: resource and memory models

- Generalize ComputeIR to typed tensor shapes/strides/layouts, structured and
  scalar types, quantized formats, indexing/maps, reductions/scans, matmul,
  control regions, events, barriers, pure and effectful calls and kernels.
- Specify IEEE, integer overflow, fixed-point, reproducibility, precision and
  observable effects per operation. Add a portable interpreter and differential
  checks before adding optimized backends.
- Add first-class ComputeMem domains, owned allocations, leases, map/unmap,
  shared/coherent/managed/pinned memory, explicit transfers, lifetime analysis,
  budgets for device allocations, fences and peer-to-peer access.
- Add liveness-aware memory reuse, tiled multidimensional kernels, resident
  intermediates, queue DAG scheduling, dependency overlap, cancellation,
  event propagation, device loss and fallback/retry policy. Do not retry
  effectful operations without an idempotency contract.
- Expand ComputeML to describe buses, register blocks, command packets,
  queue submission, DMA capabilities, alignment, memory coherence, events,
  interrupts, firmware compatibility, power states and reset behavior.
  Separate description validation from permission to perform I/O.

## Priority 2: physical providers

- Native CPU: topology, NUMA, persistent thread-pool and affinity; avoid double counting
  shared cores. Add runtime multiversioning using Simdette feature detection.
- OpenCL: persistent context/program/buffer caches, asynchronous queue/events,
  reductions, FP64/FP16, tensor kernels, explicit device feature validation,
  hardware tests across vendors and real discrete-device transfers.
- HIP, Metal and DirectCompute: actual provider
  registrations, kernel binary/source lifecycle, memory domains, error
  translation and platform feature testing. Do not silently substitute one
  vendor runtime when another is requested.
- CUDA and Vulkan compute: broaden the operation and hardware test profiles
  and add provider-native events and resident memory support.
- NPU/TPU/DSP: start with documented vendor interfaces and fixed operators.
  Implement explicit unsupported-op negotiation. No invented compiler ABI.
- FPGA: integrate a legitimate HLS/HDL toolchain and board-specific runtime;
  test simulation, resource budgets, bitstream compatibility, and real hardware.
- ASIC, DPU/SmartNIC, MCU and custom devices: use device-specific command sets,
  declare only supported operations. CPU fallback must be policy-controlled.
- Linux: isolated VFIO/DRM or documented subsystem adapters and specific
  kernel drivers when warranted. Implement WDF on Windows and DriverKit on
  macOS; BSD needs its own native adapters. Keep signed module/driver install
   outside the framework. The demonstration Linux module has a disposable
   VM runtime test; specific production drivers require their own tests.
- Add portable discovery, hot plug, resource identities, telemetry, power and
  thermal information, availability and error reasons. Never grant raw
  hardware access merely because a device is enumerated.

## Priority 3: synthesis and compiler integration

- Replace greedy cost placement with DAG-aware critical-path scheduling,
  constrained optimization, multi-objective optimization, bandwidth/topology
  models, explicit queues and configurable deterministic policy.
- Extend ComputeSynth from minimum local quantized score to proof-carrying
  partition, dependency and memory-lifetime constraints. Use genuine Henpeck
  synthesis and replay; never equate a performance prediction with theorem.
- Connect Dynamo, MLVM, KernCC/KernIR and ArchBE lowering through
  their actual APIs for admissible typed programs. The Amalgam8 C99 bridge
  currently stops at portable source. Extend ArchML/ArchBE
  only where a documented instruction/state/ABI model is missing.
- Generate/link/cache compute modules using ArchLLD, retain artifact
  identities and verified target features. Separate arbitrary untrusted
  kernel source from trusted native provider code.
- Expand reference ArchML/ArchBE adapter beyond RISCV64IM pure register ops;
  use checked target descriptions, memory and effects. Generated RTL is
  architectural semantics, not clocked hardware or native guest execution.

## Priority 4: distributed execution and SDK

- Extend IPCtk with a native Win32 provider, network transport abstraction,
  authenticated discovery, capability negotiation, resource quotas, encrypted
  and mutually authenticated transport, streaming/batched data, cancellable
  jobs and multi-client workers. The current inherited-descriptor channel is
  single-client and local/trusted, not a secure Internet service.
- Add provider-native event integration to the LibEvt DAG runtime, retaining
  caller control of loops and worker pools.
- Use ZethaDB journal/session facilities for revisioned device profiles,
  content-addressed binaries, crash-safe multiwriter state, cross-host
  resource identities and measured topology/transfer models.
- Add ABI layout tests on 32/64-bit platforms and native Python wheels,
  independently compiled plugin loading with explicit authorization,
  scriptable analysis/filters through Extens1bl, and plugin manifest schemas.
- Provide ArchTensor/ArchBLAS/ArchInfer consumers as separate projects using
  the ArchCompute SDK, not special cases inside the scheduler.

## Validation still required

- Linux CPU, CPU OpenCL ICD, actual generated architecture models and
  process IPC are not evidence of physical GPU compatibility.
- Remote-machine scheduling, Windows/macOS/BSD, device loss, broader
  CUDA and Vulkan coverage, HIP/Metal/NPU/FPGA
  and production driver packages require real platform-specific tests.
- Add cross-platform CI, fuzzers for parsers and wire format, fault injection,
  thread/race sanitizers, allocation budgets including temporary host staging,
  randomized DAGs, numerical differential tests and long-running service tests.
- Use actual third-party APIs and versions documented in VENDORED.md; no
  silent fallback, fake tests, or invented dependencies.

## Release verification record

- Strict GCC 14.2 C/C++ build: seven integrated CTests, including C11 ABI,
  forked IPCtk worker, Python subprocess IPC client, actual CCAMR and Lazuli
  placement adapters, and ArchML plus ArchBE-generated C99 RTL models.
- PoCL 6.0 CPU OpenCL ICD: 21,959 core checks with a real OpenCL device,
  all advertised elementwise operations compared with the scalar provider.
- ArchML/ArchBE: 666 differential lanes across scalar, ArchML and actual
  ArchBE-generated C99 shared runtime for six operations.
- Linux demo module: Kbuild produced acdemo.ko including BTF against
  Debian 6.12.117 headers. Host kernel was different and module installation
  was not attempted; native activation remains a VM/hardware test.
- Relocated installed SDK: independent CMake C++ consumer, strict C11
  consumer, Python SDK and CLI demo passed.
- A Linux CI workflow runs the genuine OpenCL CPU ICD and interpreter
  integrations. Do not equate its configuration with a successful CI run.
