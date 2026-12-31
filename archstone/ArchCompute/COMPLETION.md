# ArchCompute continuation register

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
- CUDA, HIP, Vulkan compute, Metal and DirectCompute: actual provider
  registrations, kernel binary/source lifecycle, memory domains, error
  translation and platform feature testing. Do not silently substitute one
  vendor runtime when another is requested.
- NPU/TPU/DSP: start with documented vendor interfaces and fixed operators.
  Implement explicit unsupported-op negotiation. No invented compiler ABI.
- FPGA: integrate a legitimate HLS/HDL toolchain and board-specific runtime;
  test simulation, resource budgets, bitstream compatibility, and real hardware.
- ASIC, DPU/SmartNIC, MCU and custom devices: use device-specific command sets,
  declare only supported operations. CPU fallback must be policy-controlled.
- Linux: isolated VFIO/DRM or documented subsystem adapters and specific
  kernel drivers when warranted. Implement WDF on Windows and DriverKit on
  macOS; BSD needs its own native adapters. Keep signed module/driver install
  outside the framework. Test the demonstration Linux module on a disposable
  compatible VM; build alone is not runtime execution.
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
- Connect Dynamo, MLVM, KernCC/KernIR, Amalgam8 and ArchBE lowering through
  their actual APIs for admissible typed programs. Extend ArchML/ArchBE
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
- Integrate LibEvt once a suitable runtime is available in the checkout.
  Add asynchronous job handles, futures, completion events and scheduler
  cancellation. Do not hide thread creation or arbitrary process launch.
- Use ZethaDB journal/session facilities for revisioned device profiles,
  content-addressed binaries, crash-safe multiwriter state, cross-host
  resource identities and measured topology/transfer models.
- Add complete versioned C function-table surface, ABI layout tests on
  32/64-bit platforms, Python installed package and binary wheel strategy,
  independently compiled plugin loading with explicit authorization,
  scriptable analysis/filters through Extens1bl, and plugin manifest schemas.
- Provide ArchTensor/ArchBLAS/ArchInfer consumers as separate projects using
  the ArchCompute SDK, not special cases inside the scheduler.

## Validation still required

- Linux CPU, CPU OpenCL ICD, actual generated architecture models and
  process IPC are not evidence of physical GPU compatibility.
- Native module activation, remote-machine scheduling, Windows/macOS/BSD,
  device loss, dedicated hardware kernels, CUDA/HIP/Vulkan/Metal/NPU/FPGA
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
