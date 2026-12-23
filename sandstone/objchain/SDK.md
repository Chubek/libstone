# ObjChain SDK and extension API

Build the core with `make` or CMake's `core` preset. Consumers link
`libobjchain.a -lz -ldl` and the C++ standard library when using a C
compiler as linker driver. With CMake, link `Sandstone::ObjChain`.
The original path-based C API remains source compatible.

## Capabilities

| Feature | Native implementation | Explicit external driver |
|---|---|---|
| ELF64 AMD64, AArch64, RV64 objects | Reader, writer, builder, partial link | Yes |
| ELF32, Mach-O, COFF, other formats | Existing header recognition where specified | Toolchain-dependent |
| Strong, weak, common symbols | Yes | Yes |
| COMDAT and thin archives | Rejected | Supported by compatible tools |
| Static image base and section GC | SDK, entry/retained/explicit root reachability | Full linker options |
| Custom linker-script section placement | Input/search/entry subset only | GNU-style script with compatible linker |
| AMD64 GOT | Static local slots | Dynamic GOT/PLT with compatible linker |
| Dynamic ELF, PIE, TLS, constructors, symbol versions | No | Compatible compiler/linker |
| Relaxation, ICF, incremental/parallel links | No | Depends on chosen linker |
| LTO | Explicit GCC plugin materializes native objects | Compiler-specific |
| JIT | AMD64, trusted freestanding objects | External loader not included |

The driver backend forwards an explicit compiler command and options.
Its availability and target coverage depend on the locally installed compiler,
linker, target sysroot and runtime. It is not a native implementation of
the delegated features. There is no implicit fallback.

## Object model

Include `<objchain/objchain_sdk.h>`. Allocate an opaque object with
`objchain_object_create(machine, flags, &error)`, or read one using
`objchain_object_read`. Use the section, symbol and relocation getters to
inspect a file. Names and data returned by getters are borrowed, and their
validity ends at the next mutation or destruction.

```c
#include <objchain/objchain_sdk.h>
#include <stdio.h>
int main(void) {
    ObjChainError error;
    ObjChainObject *o = objchain_object_create(EM_X86_64, 0, &error);
    if (!o) return 1;
    uint32_t text, symbol;
    unsigned char code[] = {0xb8, 42, 0, 0, 0, 0xc3}; /* mov eax,42; ret */
    int rc = objchain_section_create(o, ".text", SHT_PROGBITS,
                         SHF_ALLOC | SHF_EXECINSTR, 16, &text, &error);
    if (!rc) rc = objchain_section_append(o, text, code, sizeof code, &error);
    ObjChainSymbolInfo sym = {"answer", text, 0, sizeof code,
                              ELF64_ST_INFO(STB_GLOBAL, STT_FUNC), STV_DEFAULT};
    if (!rc) rc = objchain_symbol_define(o, &sym, &symbol, &error);
    if (!rc) rc = objchain_object_write(o, "answer.o", &error);
    if (rc) fprintf(stderr, "%s\n", error.message);
    objchain_object_destroy(o);
    return rc != 0;
}
```

The SDK uses ELF constants and zero-based IDs. Undefined, absolute and
common symbols have special section IDs defined by the public header.
The value of a common symbol is its alignment. APIs return 0 on success or
-1 on failure, except object/image constructors (NULL on failure), counts,
and JIT lookup. Use `objchain_object_combine` for symbol resolution across
files. Direct in-memory links assume that symbols and relocations are already
resolved to unique object IDs. For DWARF annotations, call
`objchain_debug_location` and then `objchain_debug_finish` before writing.

The archive SDK opens indexed ordinary GNU archives and exposes its index,
member bytes and parsed object members. It does not create or modify archives.
Use the system archiver to generate an indexed archive.

## Native layout

`objchain_link_static_ex` and `objchain_object_link_static_ex` accept
`ObjChainStaticOptions`. A zero image base keeps the default. A nonzero
base must satisfy page and section alignment. GC traces relocation edges
from the entry section, extra named roots and SHF_GNU_RETAIN. It conservatively
retains common storage. Non-allocated data is omitted from native executables
regardless of GC. Use `objchain link-static-gc` for the default root policy.

Native final relocation coverage:

- AMD64: NONE, 64, 32, 32S, PC32, PC64, PLT32, GOTPCREL, GOTPCRELX,
  REX_GOTPCRELX, GOTPCREL64. GOT references are left unrelaxed.
- AArch64: NONE, ABS16/32/64, PREL16/32/64, CALL26, JUMP26,
  CONDBR19, TSTBR14, LD_PREL_LO19, ADR_PREL_LO21, ADR_PREL_PG_HI21
  (including NC), ADD_ABS_LO12_NC, LDST8/16/32/64/128_ABS_LO12_NC.
- RV64: NONE, 32, 64, 32_PCREL, BRANCH, JAL, CALL, CALL_PLT,
  HI20, LO12_I/S, PCREL_HI20, PCREL_LO12_I/S pairs. RELAX hints
  are ignored, because instructions are not shortened. ALIGN and others
  are rejected.

All other final relocation kinds produce diagnostics. The cross-target
tests check emitted ELF headers and branch instruction bytes. Execution on
AArch64/RV64 hardware and full ABI conformance require further validation.

## JIT

`objchain_jit_load` takes an AMD64 object, maps allocated sections, resolves
supported relocations, and finalizes each section's page permissions with
W^X. Get exports with `objchain_jit_lookup`; release the mapping with
`objchain_jit_destroy`. Object storage can be destroyed after loading.
Only invoke trusted code compiled for the host ABI. The JIT currently uses
the original seven AMD64 relocation kinds and has no external symbol resolver,
dynamic GOT, TLS, unwind registration or constructor dispatch.

## Link plugin ABI v1

A plugin exports `objchain_plugin_init`, returning a descriptor with ABI
version, name and synchronous link callback, defined in
`objchain_plugin.h`. The host provides a shell-free process runner and
native relocatable/static linker. Request fields identify the link mode,
entry symbol, output, private staging directory, input paths and optional
arguments. The plugin owns temporary files it creates. ObjChain publishes
a successful regular output by atomic rename and removes its staging tree.
An ABI mismatch or failure leaves the prior output untouched. Plugins run
as trusted native code with the same permissions as ObjChain.

### GCC LTO plugin

From the ObjChain directory:

```sh
make
gcc -O2 -flto -fno-fat-lto-objects -fno-pie -c examples/lto_a.c examples/lto_b.c
gcc -c examples/lto_start.S -o lto_start.o
./objchain link-plugin ./objchain-lto.so static _start program \
    lto_start.o lto_a.o lto_b.o -- gcc -O2
./program
echo $?  # 42
```

The plugin calls GCC with `-flto -flinker-output=nolto-rel -r -nostdlib`,
using GCC's actual LTO optimizer and object writer, then invokes ObjChain's
native linker on the materialized relocatable object. Both `rel` and
`static` modes work. The native reader rejects GNU LTO sections without
explicit plugin processing, avoiding silent loss of LTO code. GCC versions
and target flags must match the input LTO objects.

### External compiler-driver plugin

```sh
cc -fPIC -c lib.c
./objchain link-plugin ./objchain-driver.so shared - libexample.so lib.o -- cc
./objchain link-plugin ./objchain-driver.so pie - app main.o ./libexample.so \
    -- cc '-Wl,-rpath,$ORIGIN'
./objchain link-plugin ./objchain-driver.so static _start app start.o \
    -- cc -Wl,-T,layout.ld -Wl,--gc-sections
```

The first argument after `--` is the compiler driver. Subsequent
arguments are passed as argv elements, before the input list. The modes
are `rel`, `static`, `shared`, `pie`, and `exec`. For normal executable
startup, constructors and libc, use `exec` or `pie` with entry `-`.
For a cross-target use the matching compiler driver and ABI flags.

## Tests

`make check` builds and executes the original core tests plus object
construction, JIT execution, common-symbol handling, native section GC,
GOT linking, cross-target relocation-byte checks, COMDAT delegation, TLS
and PIE linking, staged failure handling, and actual GCC LTO.
