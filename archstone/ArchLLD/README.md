# ArchLLD 0.2

ArchLLD is Libstone's persistent linking/loading engine. The linking result is
a materialization of a typed graph and a versioned linking session, rather
than an invocation of an external linker. The project lives in
`archstone/ArchLLD`. It uses ArchBFO descriptors, ZethaDB's actual ZethaLOG,
Henpeck/Firestone LibProof, sfsexp, Grafitt, Yellowstone qdwarf, IPCtk and
optionally Extens1bl. It is designed to be embedded by compilers, language
runtimes and a future Windows compatibility environment.

## Build

C++20 (GCC or Clang with 128-bit integer arithmetic), C11, POSIX Make or
CMake 3.20+, OpenSSL Crypto and threads. With an installed Extens1bl SDK:

```sh
cmake -S archstone/ArchLLD -B /tmp/archlld-build \
  -DCMAKE_PREFIX_PATH="$HOME/.local" -DCMAKE_INSTALL_PREFIX="$HOME/.local"
cmake --build /tmp/archlld-build --parallel 2
ctest --test-dir /tmp/archlld-build --output-on-failure
cmake --install /tmp/archlld-build
```

For the independent core pass `-DARCHLLD_WITH_EXTENS1BL=OFF` or
`make -C archstone/ArchLLD EXTENS1BL=OFF check`. The top-level Archstone
component is opt-in via `LIBSTONE_BUILD_ARCHLLD=ON`.
Enable `ARCHLLD_SIMDETTE` (default) for ArchBFO's accelerated scanning;
disable it for the scalar profile. ArchBFO headers and descriptors are
installed alongside the SDK. The native linker does not delegate to LD/LLD.
External assembler/compiler commands in tests produce independent fixtures.
`ARCHLLD_WITH_YELLOWSTONE` enables linked DWARF preservation and lookup;
`ARCHLLD_WITH_IPCTK` enables a POSIX private-pipe service. Both are optional;
the service is disabled by default on Windows, where IPCtk currently has
no equivalent native pipe provider. The platform validation suite can be
run independently with Extens1bl/ObjChain disabled.

## Example

```sh
export ARCHBFO_FORMAT_PATH="$PWD/archstone/ArchBFO/formats"
archlld inspect main.o --dot input.dot --gbin input.gbin
archlld link -o program --entry _start --proof program.llxproof \
  --dot dependencies.dot main.o lib.a
archlld verify program program.llxproof
archlld virtual-load program
archlld debug program
archlld source program 0x401000
archlld session-link build/.lld main -o program main.o lib.a
archlld history build/.lld main
archlld fork build/.lld experiment REVISION
archlld restore build/.lld main CURRENT_REVISION OLD_REVISION
```

`--structural` disables the local proof requirement; use it for the
single-object exact relocatable mode (`-r`). It is not a request to execute
unverified image code. `--gc` conservatively eliminates disconnected local
executable sections while retaining all non-code sections, exports, explicit
retains and relocation targets. Sections remain separated by permissions.

## Architecture

| Layer | Implementation |
|---|---|
| ArchBFO input | typed normalized entities, object/section/reloc inspection, archive members |
| LLX-A | exact relocation and checked layout judgments, proof replay, sfsexp affine and graph pattern-actions |
| Link engine | AMD64 ELF64 static materialization, strong/weak/common/local binding, demanded archive members |
| Analysis | Grafitt graphs, dependency impact, SCCs, DOT and GBIN export, symbol/layout/relocation JSON |
| Sessions | ZethaLOG snapshots, SHA-256 content addressing, optimistic commit, fork/history/restore, dependency invalidation |
| Extensions | Extens1bl scripts, LD subset, native filter/whole-program transform/policy registry and profile-based ordering |
| Loader | ELF32/64, PE32/64 and thin Mach-O guest preparation, proof-bearing fixups, TLS metadata, atomic dependency groups/replacement, native system-library leases |
| Debug | Actual Yellowstone qdwarf linked source ranges and native DWARF relocation preservation |
| IPC | Actual IPCtk private pipe service, bounded object-byte RPC and owner-configured session operations |
| SDK | C++20 public headers, C11 shared-library ABI, typed Python ctypes wrappers, CLI |

The proof-required profile independently replays **local arithmetic**
certificates for each supported relocation and every PT_LOAD layout on
materialization; the LLXPROOF2 sidecar binds the exact output digest and
checks actual segment records and relocation bytes. The local certificate
does not by itself establish that a claim's source symbol is the correct
definition or that an arbitrary executable is safe. Full observational
equivalence, complete linker correctness, proof of general LTO and
operating-system semantics are not established. Recompute the link from
authoritative inputs for end-to-end provenance; proof manifests are not
signed authenticity tokens.

`SessionStore` journals content and snapshots independently. The integrated
session linker reuses full artifacts for exact matching inputs and policies;
it independently caches exact decoded objects and relocated section fragments,
including unchanged archive members across edits. Global symbol resolution
and layout are recomputed for correctness, and compatible same-size edits
retain stable addresses; arbitrary address-preserving allocation remains a
separate policy problem. Sessions can fork and restore without modifying
prior revisions. The C++ `speculate` API evaluates alternative link options
without publication. `profile_order` orders sections with supplied measured
hotness, and `Pipeline` supports compiler-owned IR/LTO and binary translation
callbacks. Replacement objects must pass ordinary linker validation; no
unsupported transformation is claimed equivalent.

## Loader and compatibility runtime

`loader::AddressSpace` separates plan, commit, leasing and unloading.
Independent guest address spaces may coexist. For an existing quiescent
module, a replacement plan requires the matching namespace generation
and no active leases, and is committed atomically. The embedding runtime
is responsible for actual foreign call quiescence and state migration.

- **ELF**: supported ELF64 AMD64/AArch64/RV64 RELA and ELF32 i386 REL profiles
  with relative/absolute/GLOB_DAT/JUMP_SLOT fixups, eager explicit symbol
  resolution, dynamic exports, TLS templates and initializer/finalizer
  metadata; fixed-base statically linked ET_EXEC.
- **PE**: PE32/PE64 HIGHLOW/DIR64 base fixups, IAT named/ordinal and eager
  delay-IAT binding, TLS index/template/callback declarations, exports and
  forwarded exports; provider-driven dependency graph preparation with
  atomic publication.
- **Mach-O**: thin 64-bit AMD64/AArch64 with classic dyld rebase/bind
  streams and common non-authenticated 64/64_OFFSET chained fixups,
  all three import formats and export-trie metadata.

Each supported fixup supplies the arithmetic operands and final guest
field bits. The embedding API defaults to generating and independently
replaying the LLX-A arithmetic and region-layout certificates before
publication; `archlld_prepared_image_verify` replays them on demand.
Proof scope is local arithmetic, not behavioral equivalence, guest ABI
correctness or a native execution authorization.

System mode uses native `dlopen` or `LoadLibraryExW`. The managed host
provider maps bounded page-separated regions and enforces W^X; executable
permission is opt-in and limited to the supported position-independent
metadata profile. No foreign ABI is implicitly executable.
The new C11 embedding API (`archlld/embedding.h`) includes a versioned
function table, image metadata, guest resolver and transactional memory
provider callbacks, TLS block instantiation, generation-bound plans,
dependency groups, quiescent replacement and proof replay. The C++20
RAII facade (`archlld/embedding.hpp`) complements the low-level native SDK.
Python exposes prepared image metadata, source lookup, namespace plans
and local IPC.

Example Python:

```python
from archlld import Engine
with Engine("/path/to/archbfo/formats", "/path/to/libarchlld.so") as engine:
    with engine.address_space() as space:
        with space.prepare_pe("guest.dll", 0x150000000,
                              lambda dll, symbol: exports.get((dll, symbol))) as plan:
            space.commit(plan)
        with space.lease("guest.dll") as image:
            header = image.read(0x150000000, 2)
        space.unload("guest.dll")
```

Here `exports` is a table supplied by the embedding runtime, whose values
are guest virtual addresses (not assumed to be host function pointers).
An unresolved import rejects the entire plan. Ordinals use the spelling
`#17`. Native system libraries may execute constructors as part of OS
loading; a database rollback cannot undo those effects. A leased module
must not be unloaded before its callers release it.

## Scope and remaining work

The independent LLX-A native emission profile is little-endian ELF64 AMD64
freestanding static executables (and exact single-object ET_REL preservation).
The separate explicit ObjChain provider adds its documented dynamic
shared-object, PIE and partial-link output profile. General native
PE/Mach-O/COFF executable emission, complete TLS/static link relocations,
COMDAT, arbitrary GNU script syntax and arbitrary target instruction
relocation forms remain unsupported.

Yellowstone preserves supported conventional uncompressed DWARF4/5
contributions and linked source mapping. Compressed/split/indexed DWARF,
DIE-level analysis, complete debug/unwind rewrites and PDB/dSYM output
remain outside that profile. Use `--strip-debug` (or extended C/C++ link
configuration) to explicitly omit debug information.

Managed loader limitations: ELF symbol versions/IFUNC/COPY/TLS relocation
execution and dynamic ET_EXEC; Mach-O authenticated ARM64e pointers,
threaded binds, unsupported chain formats, TLS and initializer invocation;
PE bound-import directory, true lazy delay-load/unload, CLR, API-set lookup,
exception registration and actual Win32 ABI/environment. Guest TLS blocks
can be instantiated from templates, but OS/guest thread registration and
entry/initializer execution are supplied by the embedding runtime, never
silently executed by ArchLLD. IPC is a private local POSIX transport, not
a remote/network endpoint. Native system loading retains the OS rules.

All bundled tests can run against their supported profile without a
host linker implementation for native static emission. Native OS provider
tests use a separately compiled native shared-library fixture; the integrated
suite is verified on Linux. macOS/BSD/Windows ABI execution validation is
still platform-specific. A GCC or Clang-compatible compiler with
`__int128` remains required.

This is a working multi-format linker/loader and a substantial foundation for
a Wine-like runtime, not a complete replacement for system dynamic loaders.
See [LLX-A](docs/LLX.md), [native linker](docs/LINKER.md),
[session storage](docs/SESSIONS.md), [loader](docs/LOADER.md),
[ELF](docs/ELF-LOADER.md), [Mach-O](docs/MACHO-LOADER.md),
[Yellowstone](docs/DEBUG.md), [embeddings](docs/EMBEDDING.md),
[IPC](docs/IPC.md) and [extensions](docs/EXTENSIONS.md).

### Optional ObjChain native artifact provider

For the existing Linux AMD64 PIC/PIE/shared and multi-object relocatable
profiles of Sandstone ObjChain, build/install ObjChain and configure
`-DARCHLLD_WITH_OBJCHAIN=ON -DCMAKE_PREFIX_PATH=<objchain-prefix>;<extens1bl-prefix>`.
This is an explicit in-process provider, with ArchBFO input and output checks,
not a call to a host linker. Its outputs are **structurally validated only**;
ArchLLD does not certify ObjChain's dynamic relocation/binding internals.

```sh
archlld native-link --mode partial --structural -o combined.o a.o b.o
archlld native-link --mode shared --structural -o libanswer.so answer.o
archlld native-link --mode pie --structural --needed ./libanswer.so -o program start.o
```

The ObjChain provider retains its documented AMD64 native dynamic
limitations, including TLS, lazy binding, complete interposition semantics,
symbol versioning and IFUNC. No implicit provider fallback is permitted.
