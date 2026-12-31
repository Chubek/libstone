# libstone: LLVM on Crack!

libstone is a semi-experimental, semi-slop, semi-genuine monorepo containing several
subsystems for development of domain-specific and general-purpose languages. It
dogfoods several languages of its own. libstone contains no implementation of 
'original' general-purpose languages; but it has loads of genuinely innovative
and original DSLs. It also contains tools for static analysis, FFI, memory management,
it has a linker, an assembler, several architecture definition languages, tools for
constructing hardware desciription languages and it contains an HDL as well. It has
dozens of IRs, and moreso tools for develoing your own IR. Of any kind. It has 
some tools for language synthesis and program synthesis. It has a benchmarking tool
that specializes in compilers and interpreters. It has a WASM suite. We could go on.

I'll allow the following diagram to explain the curent state of libstone:

```
                                   LIBSTONE
             Language implementation and compiler infrastructure
                                      |
          +---------------------------+---------------------------+
          |                           |                           |
          v                           v                           v
  +----------------+         +------------------+       +------------------+
  | CORNERSTONE    |         | FLINTSTONE       |       | MOONSTONE        |
  | Generators     |         | Multi-level IL   |       | Language runtime |
  |                |         | and compiler SDK |       | and safety tools |
  | ArchML         |         |                  |       |                  |
  | ASDL           |         | Dialects, types  |       | ExoML / Exotract |
  | Aurocks        |         | passes, targets  |       | Plaid            |
  | LLSynth        |         | C ABI, CLI       |       | Chisel, Syren    |
  | Cephyr         |         |                  |       | Prolific, QMR    |
  | Amalgam8, etc. |         +--------+---------+       +------------------+
  +----------------+                  |
                                      | uses and integrates
                    +-----------------+------------------+
                    |                 |                  |
                    v                 v                  v
          +----------------+ +----------------+ +----------------+
          | FIRESTONE      | | BLACKSTONE     | | LIMESTONE      |
          | Compiler and   | | Optimization   | | Backend and VM |
          | runtime pieces | | kernel catalog | | infrastructure |
          |                | |                | |                |
          | IR, CFG, types | | Lua rewrites   | | RegTL          |
          | VMs, selection | | lrewrite       | | Schedrow       |
          | scheduling     | | Firestone      | | UniSel         |
          | register alloc | | adapter        | | VMWeave        |
          +----------------+ +----------------+ +-------+--------+
                                                        |
                                                        v
                                               +----------------+
                                               | SANDSTONE      |
                                               | ISA and native |
                                               | code tooling   |
                                               |                |
                                               | Architecture   |
                                               | descriptions   |
                                               | Assembly       |
                                               | Encoding       |
                                               | Decoding       |
                                               +----------------+


  +------------------+   +------------------+   +------------------+
  | WETSTONE         |   | WEIGHSTONE       |   | NOVOSTONE        |
  | Static analysis  |   | Integer and      |   | Compiler methods |
  |                  |   | affine reasoning |   |                  |
  | Dataflow, alias  |   |                  |   | Datalog, CCDB    |
  | Symbolic, CFG    |   | Bit vectors      |   | Database IR      |
  | Interprocedural  |   | Ranges, loops    |   | Speculative IR   |
  | Verification    |   | Polyhedra        |   | Cost models, PCC |
  +------------------+   +------------------+   | ActionSemantics  |
                                                +------------------+

  +------------------+   +------------------+   +------------------+
  | YELLOWSTONE      |   | TOURCHSTONE      |   | SHARED SUPPORT   |
  | Binary tooling   |<--| Native interop   |   |                  |
  |                  |   |                  |   | third_party/     |
  | qBFD, linker     |   | Dynamic loading  |   | scripts/         |
  | Object tools     |   | Foreign calls    |   | CMake, tests     |
  | qDWARF, qWasm    |   | XBind bindings   |   |                  |
  +------------------+   +------------------+   +------------------+
```

At this moment, the crown jewel of libstone is `mortarstone/Cephyr`, a *fully ISO/IEC
9899 C11* conformant implementation of C and its standard library. 

The top-level subsystems are the directories at the root ending in *stone. Their
names are sometimes semantic (for example, `headstone` is dedicated to
constructing header-only libraries and languages). The
[MANIFEST.yaml](MANIFEST.yaml) file is a fully machine-readable inventory of every
top-level subsystem and selected components. Each entry has structured fields
and a set of **tags** whose vocabulary is declared
up front in `tag_registry` (design principle, status, scope, kind and domain).
`scripts/manifest.py` validates and queries the manifest; see
[scripts/README.md](scripts/README.md) for the tooling.


## Mortarstone

[Mortarstone](mortarstone/) houses the [On1x reference interpreter](mortarstone/On1x/README.md)
and the [Tilly language and Marble project manager](mortarstone/Tilly/README.md).
The `mortarstone` preset builds and tests On1x. Tilly needs the Cephyr runtime,
whose sources are absent from this checkout.
[P8CC/P8Code](mortarstone/P8CC/P8Code/README.md) provides the draft Pascal P8
typed stack IR, assembler, verifier and reference interpreter on Dynamo. It
builds independently or with `LIBSTONE_BUILD_P8CC=ON`.

## Building libstone

First off, note that some of libstone's tools are header-only C++ libraries. "Building"
them means building their examples, test suite and fixtures.

See the [Libstone manual](manual/README.md) for the component guide, build and
configuration reference, first programs, embedding, extension points, and
troubleshooting.

The Stone components now build from this separated `libstone` checkout. CMake
never downloads dependencies; populate `libstone/third_party/` or pass explicit
`LIBSTONE_*_SOURCE_DIR` cache variables for vendored dependencies.

For object inspection, native loading, foreign calls and Lua bindings, see
[Libstone native interoperability](tourchstone/xbind/INTEROPERABILITY.md).

From inside this repository, the `default` and `release` presets configure
Debug and Release aggregate builds with tests and the full Limestone backend
disabled. The aggregate presets also leave off Sandstone's Boost.JSON-dependent
spec compiler and Tourchstone's native loader and invocation libraries, which
require a compatible qBFD implementation.

```sh
cmake --preset default
cmake --build --preset default --parallel
```

For an individual subsystem, use the same name for configuration, build, and
testing. `cmake --list-presets=all` lists the available entry points. For example:

```sh
cmake --preset mortarstone
cmake --build --preset mortarstone --parallel
ctest --preset mortarstone
```

| Preset | Build scope |
| --- | --- |
| `archstone` | ArchML embedding library and compiler tests |
| `blackstone` | Lua optimization kernels, catalog tool, and Firestone adapter |
| `cornerstone` | ASDL, Amalgam8, and Aurocks; focused Amalgam8 tests |
| `firestone` | Compiler construction libraries and MuLL tools |
| `flintstone` | Compiler framework, IL tool, and SDK; set `FLINTSTONE_BUILD_BINDING_TESTS=ON` to include binding tests with Python/Tk |
| `headstone` | CCAMR and SMTLIB2 |
| `leadstone` | ExolangTk, Simdette, and TTyPack |
| `limestone` | WebAssembly libraries and tools; see below for the full backend |
| `millstone` | MuLIB libraries and tools |
| `moonstone` | Runtime and program-safety libraries |
| `mortarstone` | On1x SysML interpreter |
| `novostone` | Compiler-method libraries and tools |
| `quoinstone` | Modern QuoinTeX and QuoinLaTeX |
| `quoinstone-postscript` | Modern document tools and the separate CCAMR PostScript interpreter |
| `sandstone` | Assembler, ArchML, and SymAS tooling; set `SANDSTONE_BUILD_COMPILER=ON` with Boost.JSON to add the JSON spec compiler |
| `tourchstone` | XBind library, generator, and focused XBind tests |
| `weighstone` | Integer and affine reasoning library |
| `wetstone` | Static-analysis library |
| `yellowstone` | qBFD, object utilities, and linker without the DomTERM pager |

`chainstone/` currently contains no sources or fixtures to build.

The Cornerstone test preset skips Amalgam8's snapshot audits, which expect an
older Firestone header snapshot and export layout. The Tourchstone test preset
skips the repository-wide inventory check, which references missing files, and
the combined codegen check, which needs Python/Tk. Use
`ctest --test-dir build/presets/<name>` to run every registered test.

For Millstone (MuLIB) alone, run `cmake --preset millstone` and
`cmake --build --preset millstone --parallel`. The focused test preset builds
and runs a subset of the existing suite from the root:

```sh
cmake --preset millstone-smoke
cmake --build --preset millstone-smoke --parallel
ctest --preset millstone-smoke
```

The full MuLIB suite can be enabled with `MULIB_BUILD_TESTS`. Some legacy
OCI compatibility headers currently refer to archived sources absent from this
checkout, which prevents the full suite from building.

The aggregate and individual components can also be configured directly.
Without a preset, the aggregate configuration enables tests and Limestone
by default:

```sh
cmake -S libstone -B build-stone
cmake -S libstone/sandstone -B build-sandstone
cmake -S libstone/flintstone -B build-flintstone
cmake -S libstone/millstone -B build-millstone -DMULIB_BUILD_TESTS=OFF
```

The [CCAMR](headstone/CCAMR/repl), [Xtl](headstone/Xtl/repl), and
[Lazuli](headstone/Lazuli/repl) REPLGen shells can be built together on POSIX
from the repository root:

```sh
cmake -S headstone -B build-headstone-repls \
  -DCCAMR_BUILD_ICCAMR=ON -DXTL_BUILD_IXTL=ON -DLAZULI_BUILD_ILAZULI=ON
cmake --build build-headstone-repls --target iccamr ixtl ilazuli
```

The binaries are in the corresponding language's `repl/` build directory.
Use `-DLIBSTONE_AMALGAM8_EXECUTABLE=/path/to/amalgam8` to supply a prebuilt
host compiler with REPLGen support.

## Options

- `LIBSTONE_BUILD_<COMPONENT>` selects Headstone, Blackstone, Firestone,
  Limestone, Sandstone, Yellowstone, Tourchstone, Novostone, Wetstone,
  Weighstone, Moonstone, Flintstone, Millstone, Archstone, Cornerstone,
  Leadstone, Mortarstone, and Quoinstone in the aggregate build. In a fresh
  build directory, set `LIBSTONE_BUILD_COMPONENTS=OFF` to opt in to individual
  components. Enabled components can still add required dependencies.
- `LIBSTONE_BUILD_WASMUTILS=ON` selects Limestone's WebAssembly tools without
  the rest of the backend.
- Optional Cornerstone projects are enabled individually with
  `LIBSTONE_BUILD_ASDL`, `LIBSTONE_BUILD_AMALGAM8`, `LIBSTONE_BUILD_AUROCKS`,
  `LIBSTONE_BUILD_DYNAMO`, `LIBSTONE_BUILD_HENPECK`, `LIBSTONE_BUILD_LLSYNTH`,
  `LIBSTONE_BUILD_SHIBA30`, and `LIBSTONE_BUILD_TRIA`. Archstone also exposes
  `LIBSTONE_BUILD_ARCHML`, `LIBSTONE_BUILD_ARCHBOX`, and `LIBSTONE_BUILD_ARCHVIRT`.
- `LIBSTONE_BUILD_YELLOWSTONE=ON` enables the active Yellowstone linker and
  object tools. The full suite is off by default; Tourchstone can still use
  the standalone qBFD reader when its native facilities are enabled.
- `LIBSTONE_BUILD_AMALGAM8=ON` enables [Amalgam8](cornerstone/Amalgam8/README.md),
  a staged DSL that emits C11-compatible header-only APIs and optional C++ CLIs.
- Flintstone provides parametric dialects/types/targets, verified high-to-core-to-VM
  lowering, Blackstone optimization, Firestone execution, Limestone/Sandstone
  native backend handoffs and a C ABI. The [Flintstone SDK](flintstone/manual/12-collective.md)
  groups the configured Libstone component libraries for CMake consumers.
- Novostone provides Datalog and CCDB foundations, database/query/speculative IRs,
  verified rewrites, resumable deoptimization, and learned cost ranking. See
  [its component guide](novostone/README.md).
- `TOURCHSTONE_BUILD_DYNLOAD` enables the qBFD-backed dynamic loader and
  `tdynload` inspection tool under `tourchstone/dynload`.
- `TOURCHSTONE_BUILD_DYNINVOKE` enables the libffi/dyncall-style foreign-call
  library and `dinvoke` tool under `tourchstone/dyninvoke` (ELF/Mach-O/PE with
  AMD64/AArch64/RISC-V layouts from Sandstone ISA data).
- `TOURCHSTONE_BUILD_XBIND` enables the XBind spec runner, JSON IR, signature
  probes and Lua/DomLuaBind generator under
  `tourchstone/xbind`. The committed `.xbind` specs target D, Go, Java, Lua,
  NodeJS, OCaml, Python, Ruby, and Rust; see `tourchstone/xbind/MANUAL.md`.
- `LIBSTONE_BUILD_TESTS`, `LIBSTONE_BUILD_TOOLS`, and
  `LIBSTONE_ENABLE_WARNINGS` are the top-level defaults. Most standalone
  projects use `BUILD_TESTING` as the default for tests.
- Millstone provides the `libstone::millstone` build-tree target (`mulib`) for its
  C11 headers. `MULIB_BUILD_TESTS`, `MULIB_BUILD_TOOLS`, and
  `MULIB_ENABLE_WARNINGS` inherit the top-level defaults in an aggregate
  build. Use `MULIB_BUILD_MUW3`, `MULIB_BUILD_VIRTIO`, and `MULIB_BUILD_SHIRAZ`
  to select the compiled components.
- Each component has its own `*_BUILD_TESTS` option. Components with tools also
  have `*_BUILD_TOOLS`. Tests may build CLI executables as test helpers even
  when tool installation is disabled.
- `DOMTERM_BUILD_STDLIB=ON` builds the optional Termscript standard library
  using `third_party/tomlc99` and `third_party/isocline`.

Set `LIBSTONE_THIRD_PARTY_DIR` on the first configure to relocate all dependency
defaults. Individual `LIBSTONE_<NAME>_SOURCE_DIR` cache variables override
specific checkouts, including `LIBSTONE_METATK_SOURCE_DIR`,
`LIBSTONE_DPARSER_SOURCE_DIR`, `LIBSTONE_LUA_SOURCE_DIR`, and
`LIBSTONE_KAGUYA_SOURCE_DIR`. Historical `MLVM_*` cache names are still accepted
as compatibility aliases. When changing the root in an existing build, clear the
cached per-dependency paths or use a fresh build.

Sandstone and Yellowstone use `metatk/DSLtk/DSLtk.hpp`, replacing the old
DomDSL copy. VMWeave builds Lua from sources and exports that library with
Limestone; installed consumers do not need a separately installed Lua.
Satie and VMWeave's allocator tests use the compatible DomMEMTk snapshot under
`third_party/satie/third_party/memtkx` by default. The separate upstream
`memtkx` checkout has a renamed API. The `exolayer-manifest` check and the
`19_exolayer.md` install are enabled only when the configured ExolangTk
checkout provides them; upstream checkouts without
`manifests/Exolayer-Modules.yaml` skip that test instead of failing.

System build prerequisites include a C/C++ compiler and CMake 3.20 or newer.
Parser generation requires Perl. Python is needed for the Python test suites.
Sandstone requires zlib and optionally uses zstd. Limestone uses libffi and
LMDB unless `LIMESTONE_ENABLE_NATIVE_FFI` or
`LIMESTONE_ENABLE_PERSISTENT_CACHE`, respectively, is disabled. SWIG Python
bindings and D MachineIR tests retain their separate optional toolchains.

## Limestone dependency revisions

The complete Limestone backend needs the extended Equinox-NG and EkippX APIs
used by its sources: `set_observers`, `set_interrupt`, `add_node`, and
`ekippx::MappedExpansion`. The current upstream Git checkouts do not provide
all of these APIs. Configure-time checks verify source files, not API
compatibility. Use compatible snapshots through explicit overrides. For example:

```sh
legacy=/path/to/compatible/limestone/third_party
cmake -S libstone/limestone -B build-limestone \
  -DLIBSTONE_EQUINOX_NG_SOURCE_DIR="$legacy/equinox-ng" \
  -DLIBSTONE_METATK_SOURCE_DIR="$legacy/metatk"
cmake --build build-limestone --parallel
ctest --test-dir build-limestone --output-on-failure
```

The same overrides work with the aggregate build. They are explicit
configuration inputs; no machine-specific lookup is built into CMake.

## Dependencies

The default dependency root is `libstone/third_party`. Packagers may vendor
dependencies there, or point individual `LIBSTONE_*_SOURCE_DIR` variables at
external read-only checkouts. Configure-time checks verify source files only;
they do not fetch or update dependencies.

## Quoinstone

[Quoinstone](quoinstone/README.md) is the native programmable document
compiler. Its modern document compiler uses Firestone LibMeta and LibFront
for macro expansion and semantic document processing, with Millstone
kernels for Unicode shaping and paged output. Build and test it independently
with `make -C quoinstone` and `make -C quoinstone test`.
