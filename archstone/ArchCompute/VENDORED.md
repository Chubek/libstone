# Dependencies and vendoring policy

The default build adds **no new vendored source trees** or submodules.
These Libstone components are consumed at the same repository revision:
Simdette, IPCtk (including its existing Polyflow/Grafitt DSLUtils snapshot),
Grafitt, ZethaDB ZethaLOG (and its existing Klyspec/IPCtk header), Henpeck,
Firestone LibProof/LibBigNum, and Headstone SMTLIB2. Optional scripted
placement consumes the actual installed or parent-built Extens1bl SDK.
Python architecture providers use the actual in-tree or installed ArchML and
ArchBE Python SDKs; no duplicate implementation is shipped.

## Optional third-party dependencies

| Dependency | Use | Acquisition |
|---|---|---|
| Khronos OpenCL-Headers, Apache-2.0 | OpenCL 1.2 C host interface | https://github.com/KhronosGroup/OpenCL-Headers |
| OpenCL ICD Loader, Apache-2.0 | Runtime entry point | https://github.com/KhronosGroup/OpenCL-ICD-Loader or system development package |
| Portable Computing Language (PoCL), MIT | Optional genuine CPU runtime for validation | https://github.com/pocl/pocl or system package |
| Linux kernel headers, GPL-2.0 with applicable UAPI exception | Build optional demo module against target kernel | Distribution kernel/header packages or https://kernel.org |
| pahole/dwarves | Optional module BTF tooling when configured by target kernel | Distribution package |

Tested OpenCL-Headers revision: 7bb4d0f409b4f8087e1a978f67f508d6fe9f2e7f.
The OpenCL test environment used the system ICD loader libOpenCL.so.1 and
Debian PoCL 6.0-6 CPU ICD with its LLVM/Clang 18 libraries; all were test-only
packages extracted locally, not committed. A hardware provider may be used
instead of PoCL. CMake does not fetch packages at configure time. The
kernel demo uses official Linux 6.12.117 Debian headers in compile tests.
No module is inserted automatically.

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
