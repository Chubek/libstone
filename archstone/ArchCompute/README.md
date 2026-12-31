# ArchCompute 0.1.0

A heterogeneous compute resource framework for Libstone. The unit of
composition is a typed **ComputeProgram**, not a particular GPU API.
A **ComputeResource** advertises its precise capabilities, while a
**ComputePlan** partitions a program over eligible resources, with measurable
execution costs and optional independently replayable placement evidence.

This is an executable first release, not a claim that arbitrary silicon has
become programmable. It supports portable scalar, Simdette vector and multicore
execution, real OpenCL 1.2 devices when present, virtual devices, architecture
simulation through ArchML and generated ArchBE RTL, POSIX IPCtk workers,
trusted native/Python compute providers and a bounded Linux kernel-device UAPI.

## Quick start

```sh
cd archstone/ArchCompute
make check
./build/archcompute devices
./build/archcompute inventory
./build/archcompute graph examples/dot.acir
./build/archcompute plan examples/dot.acir
./build/archcompute demo
```

The Makefile is an entry point for the standalone CMake build. C++20 and
C11 SDKs are installable, as is the dependency-free Python ctypes wrapper.
Build without an OpenCL SDK using `-DARCHCOMPUTE_WITH_OPENCL=OFF`;
an absent SDK is not represented as a fictitious accelerator. The optional
Extens1bl policy adapter is enabled by
`-DARCHCOMPUTE_WITH_EXTENS1BL=ON -DCMAKE_PREFIX_PATH=<extens1bl-prefix>`.
IPCtk is enabled on Unix by default; disable it with
`-DARCHCOMPUTE_WITH_IPCTK=OFF`.

```python
from archcompute import Engine, Options
src = """computeir 1
input a u32 4
input b u32 4
let products mul a b
let dot sum products
output dot
"""
with Engine() as engine:
    result = engine.run(src, {"a": [1,2,3,4], "b": [5,6,7,8]},
                        Options(tile_words=2, integer_proofs=True,
                                synth_selection=True))
    print(result["outputs"]["dot"]) # (1, (70,))
```

Set `PYTHONPATH=<install-prefix>/share/archcompute/python` and
`ARCHCOMPUTE_LIBRARY=<installed-shared-library>` when not using a system-wide
installation. `Options.only_resource` permits forcing a particular device.

## Design

| Facility | Implemented |
|---|---|
| ComputeIR | Typed static vector DAG, 32-bit modular integers and binary32, 9 integer ops, 3 floating ops |
| ComputeML | Strict declarative resource capability, cost, domain and memory descriptors |
| ComputeSched | Bounded tiling, model-based placement, shared execution domains, parallel distinct domains |
| ComputeSynth | Actual Henpeck finite grammar search for minimum quantized candidate score, independent LibProof proof replay |
| ComputeMem | Explicit host buffers, per-tile capacity and graph allocation budget, staged device transfers |
| ComputeProf | Timings per operation/device, learned cost, persistent ZethaLOG snapshots |
| ComputeVirt | Deterministic reference providers; ArchML RISCV64IM semantics and ArchBE-generated C99 RTL |
| ComputeNet | Bounded versioned little-endian IPCtk worker protocol over inherited POSIX descriptors |
| ComputeDriver | Versioned native provider ABI; read-only Linux PCI/USB inventory, explicit character-device UAPI |
| Extensions | C/C++ callbacks and Python providers; optional actual Extens1bl policy interpreter |
| SDK | C11 opaque handles and version table, C++20 owning engine, Python context-managed SDK, CLI |
| Graph | Actual Grafitt graph and Graphviz DOT export |

Scalar, SIMD and architecture simulations share the host CPU execution
domain. Treating distinct implementations on one physical processor as
independent compute power would produce misleading placement estimates.
Virtual resources must be explicitly opted into; they are never automatically
claimed as hardware. OpenCL CPU devices also share that domain.

The scheduler may partition one operation across distinct devices. It
dispatches independent tiles concurrently by execution domain, waits for all
tiles, and only then exposes dependent results. Failed execution publishes no
result or learned profile. No arbitrary foreign executable or device firmware
is run by the engine.

See [ComputeIR and ComputeML](docs/MODEL.md), [SDK](docs/SDK.md),
[drivers and services](docs/PROVIDERS.md), [completion backlog](COMPLETION.md),
and [third-party prerequisites](VENDORED.md).

## Scope

The current portable data plane is host-staged vectors. ComputeIR is not yet a
general tensor IR, SIMD compiler, arbitrary kernel language, or FPGA toolchain.
There is no claim of native CUDA, DirectCompute, Metal, HIP, driver coverage
for arbitrary undocumented hardware, a distributed network scheduler, or
kernel ABI portability. Architecture simulation is explicitly labeled virtual;
the Linux demo driver is bounded software computation in kernel space.
