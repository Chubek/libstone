# Building and consuming MLVM

The standalone build requires CMake 3.20 or newer, a C11 compiler, a C++20
compiler and a build tool supported by CMake. MLVM reuses
`Tourchstone::extens1bl` from the enclosing build or an installed `Extens1bl`
package, otherwise it builds the repository copy. Select script adapters with
`EXTENS1BL_WITH_CCAMR`, `EXTENS1BL_WITH_LAZULI`, and `EXTENS1BL_WITH_XTL` when
building that copy. If `pkg-config` finds `isl`,
MLVM builds the native polyhedral operations. To build without it, configure
with `-DMLVM_WITH_ISL=OFF`.

The Linux `mlvm` command is built by default (`-DMLVM_BUILD_CLI=OFF` disables
it). `mlvm script --languages` lists the language adapters linked through
Extens1bl. Script execution is in-process; external interpreter executables
are unnecessary.

BEKERN assembly is enabled when the Sandstone assembler SDK is discoverable.
Use `-DCMAKE_PREFIX_PATH=/path/to/sandstone-prefix` to locate the SDK and its
transitive packages. The SDK needs built-in DSymspec profiles
(`SANDSTONE_ASSEMBLER_DSYMAS=ON`). Set `-DMLVM_WITH_SANDSTONE=OFF` for a
provider-free build; raw encoding and target record APIs still work.

From the repository root:

```sh
cmake -S novostone/MLVM -B build/mlvm -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON
cmake --build build/mlvm --parallel
ctest --test-dir build/mlvm --output-on-failure
cmake --install build/mlvm --prefix "$PWD/build/mlvm-prefix"
```

Set `CMAKE_BUILD_TYPE=Release` for an optimized single-configuration build.
With a multi-configuration generator, select the same configuration for build
(`--config`), test (`-C`) and install (`--config`).

Use the installed package in a downstream project with
`-DCMAKE_PREFIX_PATH=/path/to/mlvm-prefix`:

```cmake
cmake_minimum_required(VERSION 3.20)
project(Client LANGUAGES C CXX)
find_package(MLVM CONFIG REQUIRED)
add_executable(client client.c)
target_link_libraries(client PRIVATE MLVM::ilkern MLVM::bekern)
```

Enable C++ in downstream CMake projects that link the native C++ libraries,
even when the client source uses the C ABI. For header-only C consumers use
`MLVM::mlvm`. An install built against ISL requires the downstream package
lookup to find ISL as well. The `mlvm_install_consumer` test installs into a
fresh prefix, links a separate C client and checks a native frame result and an
unknown-kernel failure.

Canonical C headers are `MLVM/ir/compiler.h` and `MLVM/backend/native.h`.
Old public include paths are forwarded by CMake in build trees and installed
packages. Source-only consumers should use the canonical paths. The
`mlvm_ilkern` and `mlvm_bekern` archive names are unchanged. Link
`Tourchstone::extens1bl` when linking the compiler archive manually.

The optional Cephyr-facing Shiba30 semantic-to-ABI bridge is available in
`<MLVM/interop/shiba_amd64_abi.hpp>`. Set
`-DMLVM_TEST_SHIBA_AMD64_ABI=ON` with the Shiba30 C23 type-graph SDK
discoverable via `CMAKE_PREFIX_PATH` to test the complete handoff.
See [the AMD64 ABI profile](backend/AMD64-C-ABI.md).

To register the optional VMWeave tests, set `MLVM_VMWEAVE` to the tool path
or build MLVM in a project that already defines `vmweave-cli`. Python is used
for the CLI tests and generated-source checks when available.

For a GCC or Clang ASan/UBSan build, configure a separate directory with:

```sh
cmake -S novostone/MLVM -B build/mlvm-sanitized -DBUILD_TESTING=ON \
  -DCMAKE_BUILD_TYPE=Debug -DMLVM_WITH_ISL=OFF \
  '-DCMAKE_C_FLAGS=-fsanitize=address,undefined -fno-omit-frame-pointer' \
  '-DCMAKE_CXX_FLAGS=-fsanitize=address,undefined -fno-omit-frame-pointer'
cmake --build build/mlvm-sanitized --parallel
ctest --test-dir build/mlvm-sanitized --output-on-failure
```

Regenerate the checked-in kernel catalog from the repository root with
`python3 novostone/MLVM/tools/catalog_gen.py`. This maintenance command needs
the `.aux/sources-of-truth` checkout; normal native builds use the generated
files.
