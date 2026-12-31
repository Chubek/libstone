# ArchLLD 0.1

ArchLLD is Libstone's persistent linking/loading engine. The linking result is
a materialization of a typed graph and a versioned linking session, rather
than an invocation of an external linker. The project lives in
`archstone/ArchLLD`. It uses ArchBFO descriptors, ZethaDB's actual ZethaLOG,
Henpeck/Firestone LibProof, sfsexp, Grafitt (the repository's spelling), and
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

## Example

```sh
export ARCHBFO_FORMAT_PATH="$PWD/archstone/ArchBFO/formats"
archlld inspect main.o --dot input.dot --gbin input.gbin
archlld link -o program --entry _start --proof program.llxproof \
  --dot dependencies.dot main.o lib.a
archlld verify program program.llxproof
archlld virtual-load program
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
| Loader | virtual transactions, guest PE32/PE64 binding, protected host mapping, native system-library leases |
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
it independently retains unaffected input analyses when other objects
change. Native binding/layout is recomputed on a changed input set; fine
fragment-level code reuse and stable-address allocation across arbitrary
edits are future work. Sessions can fork and restore without modifying
prior revisions. The C++ `speculate` API evaluates alternative link options
without publication. `profile_order` orders sections with supplied measured
hotness, and `Pipeline` supports compiler-owned IR/LTO and binary translation
callbacks. Replacement objects must pass ordinary linker validation; no
unsupported transformation is claimed equivalent.

## Loader and compatibility runtime

`loader::AddressSpace` separates plan, commit, leasing and unloading.
Independent guest address spaces may coexist. PE32/PE64 guest preparation
performs checked HIGHLOW/DIR64 base fixups, named/ordinal IAT binding via
an explicit guest resolver and fixed-base publication, without calling guest
code. System mode uses native `dlopen` or `LoadLibraryExW`. The managed
host provider maps bounded page-separated regions and enforces W^X; executable
permission is opt-in and limited to the supported position-independent
metadata profile. No foreign ABI is implicitly executable. ELF and Mach-O
inspection and virtual mapping expose load regions and library dependencies.
The C/Python API provides generation-bound plans, leases, guest resolver
callbacks and bounded reads; C++ also exposes the host mapping provider.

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

## Scope and next steps

The tested native link profile is little-endian ELF64 AMD64 freestanding
static executables (and exact single-object ET_REL preservation). It
supports five ordinary relocation forms including closed-image PLT32.
Its independent LLX-A linker does not yet emit general dynamic objects, shared libraries, arbitrary
partially linked ET_REL, PE or Mach-O executables, COFF static links, TLS,
COMDAT, full GNU script expressions or debug/unwind metadata rewriting.
Guest PE fixups and import bindings do not implement PE TLS, delay/bound
imports, CLR, exception registration, API-set lookup, Win32 environment or
entry-point invocation. ELF and Mach-O managed dynamic binding/initialization
remain open. Native platform adapters are implemented for Unix-like systems
and Windows, but the integrated suite is tested on Linux only; macOS/BSD/
Windows ABI and OS provider validation must precede compatibility claims.
The validated C++ build currently needs a compiler with `__int128`.

This is a working initial architecture and a basis for a Wine-like runtime,
not a replacement for the complete platform dynamic loaders yet.

See [LLX-A](docs/LLX.md), [native linker](docs/LINKER.md),
[session storage](docs/SESSIONS.md), [loader](docs/LOADER.md) and
[extensions](docs/EXTENSIONS.md).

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
