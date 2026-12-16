# Cephyr runtime SDK v1

Language hosts can link Cephyr::Runtime and include `<cephyr/CephyrRuntime.h>`.
The standalone build needs C11 and C++20 compilers, Python 3.11+, PyYAML and pycparser. From the repository root run

```sh
python3 -m pip install -r mortarstone/Cephyr/extension/millstone/requirements.txt
cmake -S mortarstone/Cephyr/runtime -B build/runtime
cmake --build build/runtime
cmake --install build/runtime --prefix "$PWD/local"
```

Use `find_package(CephyrRuntime CONFIG REQUIRED)` after a standalone install or
`find_package(Cephyr CONFIG REQUIRED)` after a compiler install. FFI clients
can load libcephyr_runtime.so.1 and compare cephyr_rt_version() with 1.

## Selecting a binding profile

Set `-DCEPHYR_RUNTIME_PROFILE=runtime_containers` (the default) and
`-DCEPHYR_RUNTIME_MODE=shared` at configure time. The same options work
when building Tilly. All three builds retain ABI 1.

| Mode | Result |
| --- | --- |
| static | Archive including the generated profile implementation. Link with a C++ linker. |
| shared | Shared SDK including the generated profile implementation. |
| runtime | Shared SDK with embedded preprocessed C. On the first execution import per runtime, the configured C compiler builds the selected profile into a private shared object. |

Runtime mode requires native Linux x86-64, a compatible build and execution
toolchain, and CEPHYR_RT_NATIVE (Tilly uses TILLY_ALLOW_NATIVE_KERNELS=1).
The embedded profile fixes the allowed modules at build time. Check mode
uses generated descriptors without compiling or loading that image.
The separate native header importer remains available in all modes.

To select a subset, pass an absolute TOML path via CEPHYR_RUNTIME_CONFIG
and select the matching profile name. For example

```toml
[profiles.small]
kernels = ["queue", "set"]
bindings = true
```

The generator reads the selected C headers with pycparser and writes TOML
to `generated/PROFILE/MODE/bindings` in the runtime build directory.
CEPHYR_RUNTIME_BINDINGS selects an optional directory of per-kernel
overrides. Missing files use automatic generation. The generator
installs profile metadata and the CCAMR extension under share/cephyr/profiles.
Set CEPHYR_RUNTIME_DRIVER to an existing Cephyr executable to additionally
project the C declarations and validate the binding pragmas during generation.
See [profile generation](extension/README.md) for descriptor details.

## Host contract

Open one runtime per execution. Serialize access to each instance. Import by
name and enumerate operations with cephyr_rt_count and cephyr_rt_operation.
Cache indices only with their module. The runtime owns descriptors, names,
module pointers and live containers until cephyr_rt_close. Destroy invalidates
one container immediately. Handle tokens are process-local and belong to one
runtime and adapter. Never persist them or treat them as addresses.

```c
#include <cephyr/CephyrRuntime.h>
#include <string.h>

int make_queue(cephyr_runtime *rt, const cephyr_module **queue, cephyr_value *handle)
{
    if (cephyr_rt_import(rt, "kernels.millstone.queue", queue)) return -1;
    for (size_t i = 0; i < cephyr_rt_count(*queue); ++i) {
        const cephyr_operation *op = cephyr_rt_operation(*queue, i);
        if (!strcmp(op->name, "New"))
            return cephyr_rt_call(rt, *queue, i, NULL, 0, handle);
    }
    return -1;
}
```

Open with flags 0 for static or shared built-ins. Calls take up to eight tagged values.
Pass a writable result even for CEPHYR_VOID. Configure, import and call return
zero on success. On failure ignore outputs and copy cephyr_rt_error(rt)
before the next such operation. CEPHYR_RT_CHECK allows discovery and rejects
execution.

## Built-in modules

Append one suffix to `kernels.millstone.`. All modules expose New() returning a
handle, Size(h) returning an integer and Destroy(h) returning void. Each
operation below takes h first. Remaining arguments and nonvoid results are
signed 64-bit integers. Indices start at zero.

| Suffix | Operations after the handle |
| --- | --- |
| vec | Push(value), Pop(), Get(index), Set(index, value), Clear() |
| stack | Push(value), Pop() in LIFO order |
| queue | Push(value), Pop() in FIFO order |
| deque | PushFront(value), PushBack(value), PopFront(), PopBack() |
| set | Add(value), Contains(value), Remove(value) |
| map, avl | Set(key, value), Get(key), Remove(key). AVL also provides Validate() returning 0 or 1. |
| arena | Alloc(value), Get(index), Set(index, value), Reset() |

Pop and Get return values. Empty pops, missing reads and invalid indices fail.
Contains and Remove return 0 or 1. Arena Alloc returns a cell index. Reset
invalidates all indices and subsequent allocations may reuse them.
Other mutations return void. Map converts integer keys to decimal strings
internally. The AVL adapter uses integer keys directly.

## Native headers

On Linux x86-64, opt into trusted native code with CEPHYR_RT_NATIVE. Before
importing, call cephyr_rt_configure(rt, roots, driver, cc, timeout). Roots is
a colon-separated list of directories with v1 `.tilly` manifests. The last
three arguments default to cephyr, cc and 120 seconds when null. The host
supplies these strings explicitly. The runtime copies them. For example,
use root `millstone/kernels` and import `kernels.mulib.popcount`.

Cephyr projects the C interface. Check mode stops after projection. Execution
builds and loads a private shared object with the host compiler. Native imports
run with host privileges. The scalar projection accepts integer arguments and
integer or void results with range checks. Pointer ownership and struct layout
require explicit adapters. The built-in namespace is reserved and never
searches the filesystem.
