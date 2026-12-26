# Building Simdette

Simdette is header-only C++20, with no runtime dependencies. The canonical
builds are POSIX Make and CMake. No build exports mandatory AVX or AVX-512
flags.

```sh
make check
make examples
make benchmarks
make check CXXFLAGS='-std=c++20 -O2 -DSIMDETTE_FORCE_SCALAR'
```

```sh
cmake -S . -B build -DSIMDETTE_BUILD_TESTS=ON -DSIMDETTE_BUILD_EXAMPLES=ON -DSIMDETTE_BUILD_BENCHMARKS=ON -DSIMDETTE_BUILD_DOCS=OFF
cmake --build build
ctest --test-dir build --output-on-failure
```

Use CMake `SIMDETTE_FORCE_SCALAR` or `SIMDETTE_FORCE_PORTABLE` options for
explicit fallback builds. To compile for a specific ISA, pass a suitable
C++ compiler target flag to the build. Do not copy native-ISA flags onto
a different architecture. For testing target-specific code without running
it, see `scripts/check_cross.sh` (Zig 0.14.1 was used). For local native
variants, `scripts/check_matrix.sh`.

Optional Meson and Ninja entrypoints are supplied. The older Autotools
generator is historical; use the maintained Makefile or CMake to build
and install the current SDK.
