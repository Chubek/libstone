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
| Dynamic ELF, PIE, TLS, constructors, symbol versions | AMD64 shared objects and PIE subset, no TLS or versions | Compatible compiler/linker |
| Relaxation, ICF, incremental/parallel links | AMD64 GOT load relaxation and parsed input cache | Depends on chosen linker |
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
  REX_GOTPCRELX, GOTPCREL64. Canonical REX_GOTPCRELX loads can relax to LEA.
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
arguments. An invocation may supply only options when a plugin takes an
ordered argument vector containing both paths and flags. The plugin owns
temporary files it creates. ObjChain publishes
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

### Linux kernel linker plugin

`objchain-kernel.so` links AMD64 ELF objects in-process. Use it with objects from
a non-LTO Linux kernel build. It preserves the order of object and archive
arguments, including archive groups and whole-archive scopes. For final ELF
output, pass the generated kernel linker script with `-T` or `--script`.

Run from the existing kernel build directory so paths in the captured link
command and thin archives resolve as they did in the build. For example, a
relocatable link with a built-in archive is:

```sh
/path/to/objchain kernel-ld /path/to/objchain-kernel.so \
    -m elf_x86_64 -r -o vmlinux.o --whole-archive vmlinux.a --no-whole-archive
```

For a final link, replay the linker arguments from a verbose Kbuild log. Keep
the target flags, generated script, and generated objects, and provide an
explicit `-o` destination. For example, a `tinyconfig` build can be linked
with:

```sh
/path/to/objchain kernel-ld /path/to/objchain-kernel.so \
    -m elf_x86_64 -z noexecstack -z max-page-size=0x200000 \
    --build-id=sha1 --orphan-handling=warn \
    --script=arch/x86/kernel/vmlinux.lds -o vmlinux \
    --whole-archive vmlinux.a .vmlinux.export.o init/version-timestamp.o \
    --no-whole-archive --start-group --end-group
```

Kbuild's kallsyms, BTF, and boot image packaging are separate steps. A kernel
that uses kallsyms needs the same sequence of links and symbol generation it
would use with another linker.

The `objchain-kernel-ld` wrapper selects the plugin from `OBJCHAIN_KERNEL_PLUGIN`
and the executable from `OBJCHAIN_BIN` (default: `objchain` on `PATH`). Use it
to replay linker invocations without repeating the plugin path. Kbuild's
configure-time linker identification recognizes GNU ld and LLD; the wrapper
reports ObjChain's own identity.

ObjChain stages the primary output beside its destination and publishes it only
on success. A map requested with `-Map` is a separate output.

The plugin has relinked a non-LTO x86-64 Linux `tinyconfig` build and booted a
serial-console variant to userspace in QEMU. It supports retaining relocations
with `--emit-relocs`. Other architectures, LTO objects, linker-driven section
garbage collection, and arbitrary GNU linker scripts are outside this scope.
The existing ObjChain input and object size limits apply.

## Tests

`make check` builds and executes the original core tests plus object
construction, JIT execution, common-symbol handling, native section GC,
GOT linking, cross-target relocation-byte checks, COMDAT delegation, TLS
and PIE linking, staged failure handling, actual GCC LTO, and the Linux kernel
linker plugin's ordered arguments and ELF output.

## Native dynamic output and repeated links

Use the following commands with PIC AMD64 ELF64 inputs. They run in process.

```sh
objchain link-dynamic - libanswer.so answer.o
objchain link-dynamic _start program start.o -- ./libanswer.so
objchain emit-text elf32 answer i386.bin answer.o
objchain emit-text macho64 _answer amd64.bin answer.macho
objchain emit-text coff64 answer amd64.bin answer.obj
```

A dash selects a shared object. An entry name selects a freestanding PIE
using /lib64/ld-linux-x86-64.so.2. Arguments after the separator become
literal DT_NEEDED strings. Supply startup code and dependencies explicitly.
The output uses a SysV hash, eager GOT slots, PLT call stubs, RELATIVE,
GLOB_DAT and 64-bit dynamic relocations. Local calls bind directly.
Use one init and fini array at most. TLS, symbol versions, IFUNC, COPY,
lazy binding, complete interposition semantics and automatic dependency
search are outside this backend. Use -fno-common.

The three emit-text formats package raw target bytes as one exported
function with no relocations. They do not translate instruction sets or
convert general ELF objects. Supply the actual symbol spelling.

For repeated static links, create an ObjChainSession with one slot per
ELF64 object and call objchain_session_link repeatedly in the same process.
The reused count reports byte-identical inputs whose parsed representation
was retained. Each link rereads files and rebuilds symbol resolution, layout,
relocations and output. Archives and persistent caches are unsupported.
Release the cache with objchain_session_destroy.
