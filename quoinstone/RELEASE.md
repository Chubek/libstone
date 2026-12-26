# Clean checkout and release checks

Use a normal Git checkout containing Quoinstone and its sibling libraries.
Before building the modern document engine, populate the SheenBidi gitlink.
The repository does not currently provide a `.gitmodules` entry for it:

```sh
revision=$(git ls-files -s -- third_party/sheenbidi | awk '$1 == "160000" {print $2}')
test -n "$revision"
git -C third_party/sheenbidi init
git -C third_party/sheenbidi remote add origin https://github.com/Tehreer/SheenBidi.git
git -C third_party/sheenbidi fetch --depth=1 origin "$revision"
git -C third_party/sheenbidi checkout --detach FETCH_HEAD
```

The repository gitlink pins SheenBidi to commit
`cfe430e7375a7845b679adae9d51dac6deaa8858` of Tehreer/SheenBidi at the
release's baseline. Do not fetch a floating `master`, a version tag, or an
unrelated replacement library. When upgrading, update the gitlink deliberately;
`check-release.sh` verifies the checked-out revision against the actual gitlink
in the worktree's index and rejects uncommitted source modifications. HarfBuzz,
utf8proc, FreeType (for the bundled DVI driver), zlib (for QuoinPS), and the
other source dependencies are tracked trees of the enclosing libstone commit,
so an exact superproject commit pins their bytes. The build does not download
these dependencies. Host toolchains and optional system ICU/FreeType remain platform
dependencies; bit-for-bit cross-host binary reproducibility is not claimed.

On Linux, use CMake 3.20+, a C/C++20 toolchain, Python 3, and Make. Poppler and
Ghostscript are recommended independent PDF/PS validators. Install FreeType
development files for the standalone Type 1 test configuration.

Run the three independent release gates:

```sh
CMAKE_BUILD_PARALLEL_LEVEL=2 sh quoinstone/scripts/check-release.sh modern
CMAKE_BUILD_PARALLEL_LEVEL=2 sh quoinstone/scripts/check-release.sh postscript
CMAKE_BUILD_PARALLEL_LEVEL=2 sh quoinstone/scripts/check-release.sh make
```

Each gate builds in a fresh temporary directory. The modern gate tests the
CMake build with CCAMR, Xtl and ICU enabled, relocates the installation, compiles
an independent C/C++ package consumer, and exercises installed text/PDF CLI
output. QuoinPS is built independently with Type 1 support and tests, relocates
its installation, verifies a separate CMake package consumer, and checks its
installed stack and PDF drivers. The Make gate exercises the native Makefile
entry point and its tests. The optional historical TTyPack REPL and external QMR
adapter are not included in this release matrix. For the REPL, supply the
separate compatible TTyPack dependency and enable it explicitly.

The CI workflow fetches the exact commit triggering the run with sparse checkout;
it checks out only the Quoinstone-specific gitlink. It deliberately does not
traverse unrelated historical submodules in the monorepo. The checkout token
is scoped to the GitHub fetch step and is not saved in Git configuration.
