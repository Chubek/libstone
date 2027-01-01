# Dependencies and vendoring policy

The default build adds **no new vendored source trees** or submodules.
These Libstone components are consumed at the same repository revision:
Simdette, IPCtk (including its existing Polyflow/Grafitt DSLUtils snapshot),
Grafitt, ZethaDB ZethaLOG (and its existing Klyspec/IPCtk header), Henpeck,
Firestone LibProof/LibBigNum, and Headstone SMTLIB2. Optional scripted
placement consumes the actual installed or parent-built Extens1bl SDK.
The optional asynchronous DAG executor links to the installed or parent-built
LibEvt C runtime and uses its bounded worker pool and completion callbacks.
The optional C99 compiler uses the in-tree Amalgam8 compiler target.
Python architecture providers use the actual in-tree or installed ArchML and
ArchBE Python SDKs; no duplicate implementation is shipped.

## Optional third-party dependencies

| Dependency | Use | Acquisition |
|---|---|---|
| Khronos OpenCL-Headers, Apache-2.0 | OpenCL 1.2 C host interface | https://github.com/KhronosGroup/OpenCL-Headers |
| OpenCL ICD Loader, Apache-2.0 | Runtime entry point | https://github.com/KhronosGroup/OpenCL-ICD-Loader or system development package |
| Portable Computing Language (PoCL), MIT | Optional genuine CPU runtime for validation | https://github.com/pocl/pocl or system package |
| Khronos Vulkan-Headers and Vulkan-Loader, Apache-2.0 | Vulkan 1.1 host interface and runtime dispatch | https://github.com/KhronosGroup/Vulkan-Headers and https://github.com/KhronosGroup/Vulkan-Loader or system development packages |
| Khronos glslang, BSD-3-Clause and applicable component notices | Build-time compiler for the in-tree GLSL compute shader | https://github.com/KhronosGroup/glslang or system package |
| NVIDIA CUDA Toolkit 12.5+ (NVIDIA license terms) | CUDA Driver API headers and build-time `nvcc` for the fixed device image | https://developer.nvidia.com/cuda-downloads or official NVIDIA Python packages |
| Linux kernel headers, GPL-2.0 with applicable UAPI exception | Build optional demo module against target kernel | Distribution kernel/header packages or https://kernel.org |
| pahole/dwarves | Optional module BTF tooling when configured by target kernel | Distribution package |

Tested OpenCL-Headers revision: 7bb4d0f409b4f8087e1a978f67f508d6fe9f2e7f.
The OpenCL test environment used the system ICD loader libOpenCL.so.1 and
Debian PoCL 6.0-6 CPU ICD with its LLVM/Clang 18 libraries; all were test-only
packages extracted locally, not committed. A hardware provider may be used
instead of PoCL. CMake does not fetch packages at configure time. The
kernel demo uses official Linux 6.12.117 Debian headers in compile tests.
No module is inserted automatically.

The Vulkan build used system Vulkan-Headers/Loader 1.4.363.0 and glslang
16.6.0 (`glslang --target-env vulkan1.1 --vn …`); neither toolchain binaries
nor generated SPIR-V files are vendored. Runtime checks used NVIDIA
620.85.02 and Mesa hasvk 26.3.1 ICDs; see [COMPLETION.md](COMPLETION.md).
The CUDA build used official NVIDIA `nvidia-cuda-runtime==13.5.76` and
`nvidia-cuda-nvcc==13.5.79.post1` packages. It loads the separately installed
`libcuda.so.1`; no SDK headers, CUDA runtime library, compiler or prebuilt
device image is vendored.

Future providers should record exact upstream versions or commits, source
URLs, license notices, repository integration location, build flags,
dependency closure, security/update policy, and tests. Prefer system runtime
libraries and small isolated interfaces; vendor only when necessary and
review licensing before adding code. For CUDA, HIP, Metal, DirectCompute,
Vulkan, FPGA and NPU providers, obtain their appropriate official SDKs
and driver/runtime requirements before claiming support.

The original optional Linux demonstration module is marked GPL-2.0-only
for use with the Linux kernel. The ordinary userspace framework remains
under the Libstone repository's license. No third-party module binary,
headers, ICD, Python dependency, or compiler is included in this commit.
