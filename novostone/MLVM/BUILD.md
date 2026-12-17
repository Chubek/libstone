# Building and consuming MLVM

The standalone build requires CMake 3.20 or newer, a C11 compiler, a C++20
compiler and a build tool supported by CMake. No sibling Libstone build is
needed for the C11 and native kernel targets. If `pkg-config` finds `isl`,
MLVM builds the native polyhedral operations. To build without it, configure
with `-DMLVM_WITH_ISL=OFF`.

The Linux `mlvm` command is built by default (`-DMLVM_BUILD_CLI=OFF` disables
it). Xtl project commands call `xtlsh` and `ildump` from `headstone/Xtl`; use
`PATH` or set the corresponding executable paths in `MLVM_XTLSH` and
`MLVM_ILDUMP` in the environment. The MLVM build has no link dependency on Xtl.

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

To register optional integration tests in a standalone build, set the CMake
paths `MLVM_XTLSH`, `MLVM_ILDUMP` and `MLVM_VMWEAVE`. A build inside Libstone
can use existing `xtlsh`, `ildump` and `vmweave-cli` CMake targets. Python is
used for the CLI tests and generated-source checks when available.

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
