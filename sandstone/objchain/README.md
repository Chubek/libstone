# Sandstone ObjChain

ObjChain handles little-endian ELF64 relocatable objects for AMD64, AArch64,
and RISC-V, and links freestanding static executables for these targets with
a restricted set of native relocations. Its
[target specifications](stdspec/README.md) also identify thin Mach-O and
PE/COFF targets. Executable object declarations and link plans use Xtl.

## Build and verify

From the repository root, with CMake 3.20+, a GCC- or Clang-compatible C/C++
toolchain, zlib development files, and Python 3 for the tests:

```sh
cmake -S sandstone/objchain -B build/objchain -DOBJCHAIN_WITH_XTL=ON
cmake --build build/objchain
ctest --test-dir build/objchain --output-on-failure
```

The Xtl build uses pkg-config and development libraries for LibTomMath,
PCRE2 (8-bit), zlib and utf8proc >=2.12. ObjChain embeds Xtl without its
optional JIT, FFI, and interactive shell dependencies.

Use `-DOBJCHAIN_WITH_XTL=OFF` for the native core only. For a minimal
POSIX Make build with GCC-compatible compilers, zlib, and Python:

```sh
cd sandstone/objchain
make
make check
```

The Makefile builds the native library, CLI and linker plugins.
It does not enable Xtl, CCAMR, the viewer or elfutils. CMake builds the
viewer only when TTyPack headers are available; set
`OBJCHAIN_TTYPACK_INCLUDE` to an external checkout or
`OBJCHAIN_BUILD_VIEWER=OFF` to disable discovery. The linker plugins
are enabled by default via `OBJCHAIN_BUILD_PLUGINS`. To build as part
of Sandstone, enable `SANDSTONE_BUILD_OBJCHAIN`; enable the ObjChain
Xtl/test switches separately as needed. Standalone `core` and `xtl`
CMake presets are also provided.

Set `-DOBJCHAIN_WITH_CCAMR=ON` to build `objchain-link-ccamr`. The tool
evaluates Lua in-process using the repository's CCAMR headers or an installed
`CCAMR` CMake package.

DWARF source lookup is enabled when pkg-config finds elfutils (`libdw`
>=0.171 and `libelf`). Set `-DOBJCHAIN_DWARF=ON` to require it, or
`-DOBJCHAIN_DWARF=OFF` to build without elfutils.

## Commands

See [native output and incremental SDK](SDK.md#native-dynamic-output-and-repeated-links) for link-dynamic, emit-text and the parsed input cache.

| Command | Behavior |
|---|---|
| `identify INPUT` | Report the target from a supported ELF, thin Mach-O, PE, or ordinary COFF header. |
| `dump INPUT.o` | Read and list ELF sections, symbols and RELA records. |
| `source IMAGE ADDRESS` | Print `file:line:column` for a linked ELF image with embedded DWARF. Use a decimal or `0x`-prefixed ELF virtual address before any runtime load bias. |
| `to-sexp INPUT.o` / `from-sexp INPUT.sexp OUTPUT.o` | Convert the supported object model through checked, versioned S-expressions. |
| `spec INPUT.txl OUTPUT.o` | Run trusted Xtl declarations and emit a native relocatable object with optional [DWARF source annotations](stdspec/README.md#dwarf-source-annotations). |
| `link-rel OUTPUT.o INPUT.o...` | Resolve global and weak symbols and emit an ELF relocatable object with rewritten indices; leave final relocation to a subsequent link. |
| `link-static ENTRY OUTPUT INPUT.o...` | Lay out load segments, resolve references, and emit a freestanding ELF executable with a non-executable stack. |
| `link-static-gc ENTRY OUTPUT INPUT.o...` | Drop unreachable allocated sections before native linking. |
| `link-plugin PLUGIN MODE ENTRY|- OUTPUT INPUT... [-- TOOL OPTIONS...]` | Invoke an explicit versioned linker plugin. |
| `kernel-ld PLUGIN -o OUTPUT [LD-ARGS...]` | Run the native AMD64 kernel link plugin with ordered linker arguments. |
| `link-spec PLAN.txl OUTPUT` | Evaluate a trusted Xtl plan for either native link mode. |
| `link-script SCRIPT.ld OUTPUT` | Link a native static image from a GNU-style input script. |
| `objchain-link-ccamr PLAN.lua OUTPUT` | Evaluate a CCAMR link plan for either native link mode. |
| `host-link TOOL [TOOL-ARGS...]` | Explicitly delegate to a named host linker or compiler driver; no shell or implicit fallback. |

`objchain-objdump` is a separate interactive disassembly viewer with search,
dark and light themes, and plain output. It requires GNU `objdump` at runtime;
see [OBJDUMP.md](OBJDUMP.md) for options and keyboard controls.

### POSIX shell wrappers

The build and install also provide `objchain-dump`, `objchain-to-sexp`,
`objchain-from-sexp`, `objchain-spec`, `objchain-link-rel`,
`objchain-link-static`, `objchain-link-spec`, and `objchain-host-link`.
Each invokes the corresponding `objchain` subcommand with the supplied
arguments unchanged. `objchain-view` invokes `objchain-objdump` instead.
The wrappers pass through the underlying program's exit status.

The wrappers look up `objchain` or `objchain-objdump` on `PATH` by default,
so put the build output directory or installed bindir on `PATH`. Alternatively,
set `OBJCHAIN_BIN` or `OBJCHAIN_OBJDUMP_BIN` to the desired executable path.
For example:

```sh
export PATH="$PWD/build/objchain:$PATH"
objchain-dump refs.o
OBJCHAIN_BIN="$PWD/build/objchain/objchain" objchain-link-rel combined.o first.o second.o
cmake --install build/objchain --prefix "$HOME/.local"
```

### Example

```sh
build/objchain/objchain spec sandstone/objchain/examples/reference.txl refs.o
readelf -SWsr refs.o
```

`--help` prints the command synopsis. Invalid commands or argument counts
exit with status 2; operation failures exit with status 1. Arguments after a
command are positional, including names beginning with `-`. `host-link`
passes all arguments after TOOL unchanged to the named program, and reports
an unsuccessful host invocation as an operation failure.

### Linker scripts and libraries

The native linker accepts indexed GNU archives alongside ELF object files.
It extracts members at the archive's position in the input list, resolving
strong undefined symbols and, for static links, the entry symbol. It rescans
the current archive for dependencies introduced by extracted members.
List an archive again if it must satisfy references from later inputs.
Thin archives are unsupported.

`objchain link-script build.ld program` accepts `ENTRY`, `INPUT`, and
`SEARCH_DIR`, with optional semicolons and `/* ... */` comments:

```ld
ENTRY(_start)
INPUT("start.o", -lanswer)
SEARCH_DIR("lib")
```

Paths are relative to the script directory. A bare `-lanswer` looks for
`libanswer.a`; `-l:filename` looks for an exact filename. Library lookup
searches the declared directories in order, then the script directory.
Use `objchain host-link ld -T layout.ld -o program start.o` for section
placement, `GROUP`, or other GNU linker directives.

For Linux kernel builds, use the [kernel linker plugin](SDK.md#linux-kernel-linker-plugin).
It is intended for replaying post-compilation AMD64 kernel link commands.

The equivalent CCAMR plan returns a table:

```lua
return {
    mode = "static",
    entry = "_start",
    inputs = { "start.o", { library = "answer" } },
    search_dirs = { "lib" },
}
```

Run it with `objchain-link-ccamr build.lua program`. `mode = "relocatable"`
writes an ELF object and does not take an entry. Lua host capabilities are
disabled; ObjChain reads the input files named by the returned plan.

### Scope

Native object inputs and selected archive members are little-endian ELF64
ET_REL files. Partial linking
requires matching targets and ELF header flags; for RISC-V, attribute
sections must agree when present in multiple inputs. It preserves separate
input contributions and handles local, strong, and weak symbols. Common symbols are preserved, coalesced by maximum size and alignment,
and allocated in writable storage for final links. Native COMDAT groups remain
unsupported; the compiler-driver plugin accepts them. S-expression version 1 retains
its default AMD64 target with flags zero. Version 2 records the target and
flags explicitly. The native static emitter uses page-aligned load segments,
honors larger section alignment, does not need libc, and omits output section headers. The executable must
supply an entry point and any startup logic it needs. Native output has no dynamic loader, TLS, constructor dispatch,
instruction relaxation, or arbitrary section placement. Static AMD64 GOT slots,
direct PLT32 references, basic AArch64 and RV64 instruction relocations, a
configurable image base and optional section GC are supported. The explicit
compiler-driver plugin can delegate advanced linker semantics. See
[SDK.md](SDK.md) for the exact support matrix and examples.

This is not a lossless editor for every ELF. The reader rejects unsupported
section relationships, ELF classes, machines and encodings. It preserves
unknown RELA kinds in the object model; the native final linker rejects
those kinds rather than guessing their meaning. Zlib-compressed ELF sections
are expanded on input; other compression formats are rejected. Clang's
address-significance hint is omitted on input, so it cannot retain stale
symbol indices. Debug sections may survive an object round trip. Source
lookup requires linked ELF with embedded DWARF and does not search for
separate debug files.

## Embedding

For the in-memory object builder, archive reader, JIT, static link options and
plugin ABI, see [SDK.md](SDK.md).

Include `<objchain/objchain_api.h>` from the installed include directory and
link `libobjchain.a` and zlib (for example, `-lobjchain -lz`). CMake consumers
can use `find_package(ObjChain CONFIG REQUIRED)` and link
`Sandstone::ObjChain`; the same target and include work when ObjChain is added
as a subdirectory. The public C API also
supports C++ callers:

```c
#include <objchain/objchain_api.h>
#include <stdio.h>

const char *inputs[] = {"first.o", "second.o"};
ObjChainError error;
if (objchain_link_relocatable("combined.o", inputs, 2, &error) != 0)
    fprintf(stderr, "%s\n", error.message);
/* Alternatively: objchain_link_static("program", "_start", inputs, 2, &error) */
```

`objchain_link_plan` runs a trusted
Xtl link plan; it reports an error when Xtl support is disabled.
`objchain_link_script` runs the native GNU-style input script described above.
`objchain_require_exported_function` checks an ELF64 shared object's dynamic
symbol table without loading the object. `objchain_lookup_source` uses
elfutils for source lookup; when linking without CMake, link `-ldw -lelf`
if you call it in a DWARF-enabled build. `<objchain/inspect_elf.h>` exposes
read-only ELF64 inspection for callers that already own the file bytes. Calls return
zero on success, or -1 on failure. Diagnostics are caller-owned, optional
(pass NULL), cleared on each call, and valid until the next call using that
error object. All paths and arrays are borrowed for the call. Outputs are
written to an adjacent temporary file and renamed only on success. Native
linking has the limitations described above. Xtl scripts are executable code,
not sandboxed input. When linking the installed static library built with Xtl,
the application must also link Xtl and its dependencies. The CMake target
propagates those dependencies; for an installed Xtl-enabled package, Xtl's
own CMake package must also be installed and discoverable. Building with the
bundled Xtl source does not install Xtl automatically (it is added with
`EXCLUDE_FROM_ALL`); install Xtl separately, or configure ObjChain against an
already installed Xtl with `-DOBJCHAIN_XTL_SOURCE=`. Xtl's installed package
also requires pkg-config, LibTomMath, PCRE2, utf8proc, zlib, and threads.

The internal object-model API in `objchain.h` is not the installed embedding
interface. Its objects must start zero-initialized, and successful readers
transfer ownership to the caller, which must call `oc_free`.
