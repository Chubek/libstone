# Sandstone ObjChain

ObjChain is a Linux AMD64 ELF toolchain for relocatable objects and
freestanding static executables. The object model, native link steps and ELF
serialization are C; executable object declarations and link plans use
[the Xtl stdspec](stdspec/README.md). Headers from the old Yellowstone toolchain
are not needed to build ObjChain.

## Build and verify

From the repository root, with CMake 3.20+, a GCC- or Clang-compatible C/C++
toolchain, and Python 3 for the tests:

```sh
cmake -S sandstone/objchain -B build/objchain -DOBJCHAIN_WITH_XTL=ON
cmake --build build/objchain
ctest --test-dir build/objchain --output-on-failure
```

The Xtl build uses pkg-config and development libraries for LibTomMath,
PCRE2 (8-bit), zlib and utf8proc >=2.12. ObjChain embeds Xtl without its
optional JIT, FFI, and interactive shell dependencies. Xtl's former FFI
loader used Yellowstone's qBFD; Xtl's CMake now explicitly gates that
dependency. With the headers absent, FFI is disabled by default rather than
breaking the Xtl interpreter build.

Use `-DOBJCHAIN_WITH_XTL=OFF` for the native core only. To build as part
of Sandstone, enable `SANDSTONE_BUILD_OBJCHAIN`; enable the ObjChain
Xtl/test switches separately as needed. Standalone `core` and `xtl`
CMake presets are also provided.

## Commands

| Command | Behavior |
|---|---|
| `dump INPUT.o` | Read and list ELF sections, symbols and RELA records. |
| `to-sexp INPUT.o` / `from-sexp INPUT.sexp OUTPUT.o` | Convert the supported object model through checked, versioned S-expressions. |
| `spec INPUT.txl OUTPUT.o` | Run trusted Xtl declarations and emit a native relocatable object. |
| `link-rel OUTPUT.o INPUT.o...` | Resolve global and weak symbols and emit an ELF relocatable object with rewritten indices; leave final relocation to a subsequent link. |
| `link-static ENTRY OUTPUT INPUT.o...` | Lay out load segments, resolve references, and emit a freestanding ELF executable with a non-executable stack. |
| `link-spec PLAN.txl OUTPUT` | Evaluate a trusted Xtl plan for either native link mode. |
| `host-link TOOL TOOL-ARGS...` | Explicitly delegate to a named host linker or compiler driver; no shell or implicit fallback. |

```sh
build/objchain/objchain spec sandstone/objchain/examples/reference.txl refs.o
readelf -SWsr refs.o
```

### Scope

Native inputs are little-endian AMD64 ELF64 ET_REL files. Native partial
linking preserves separate input contributions and works with normal local,
strong and weak symbols; it does not accept common symbols or COMDAT
groups. The static emitter uses fixed-base, page-aligned load segments, does
not need libc, and omits output section headers. The executable must
supply an entry point and any startup logic it needs. It has no dynamic
loader, TLS, constructor dispatch, relaxation, archive extraction, or
linker-script emulation. Use `host-link` explicitly when you need those
features.

This is not a lossless editor for every ELF. The reader rejects unsupported
section relationships, ELF classes, machines and encodings. It preserves
unknown RELA kinds in the object model; the native final linker rejects
those kinds rather than guessing their meaning. Debug sections may survive
an object round trip, but DWARF decoding, position-dependent library
resolution, the reserved CCAMR adapter and GNU-style script grammar are not
implemented. Existing empty scaffolds for those follow-on features are
intentionally left untouched.

The C API requires objects to start zero-initialized. Successful readers
transfer ownership to the caller, which must call `oc_free`. The output
writer builds in memory and renames a temporary adjacent file only on
success. Xtl scripts are executable code, not sandboxed input.
