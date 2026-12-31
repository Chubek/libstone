# Managed ELF guest preparation

`archlld::loader::prepare_elf`, declared in `<archlld/elf_loader.hpp>`, consumes
an ArchBFO-decoded ELF object. It returns an `ElfPrepared` whose `image` is a
fixed-base guest image, alongside dynamic exports, optional TLS template, and
ordered initializer/finalizer addresses. It never uses the host dynamic linker,
executes initializer code, or invokes a foreign ABI. Use `AddressSpace::plan`
and `commit` or `commit_batch` to publish the prepared bytes after validation.

```cpp
struct Scope : archlld::loader::GuestResolver {
    std::optional<archlld::loader::Address> resolve(
        std::string_view module, std::string_view symbol) const override {
        if (module.empty() && symbol == "external") return 0x12345000;
        return {};
    }
};
Scope scope;
auto prepared = archlld::loader::prepare_elf(object, 0x60000000, scope);
space.commit(space.plan("guest", prepared.image));
```

The empty module name designates the caller's explicit ELF global symbol
lookup scope, not the current OS process or an invented dependency. ELF
`DT_NEEDED` names remain in `image.imports`; dependencies must be provided
and loaded by the host. A default-visible global/weak reference consults the
resolver, then uses its own definition when available; local, hidden,
protected and symbolic self-references are resolved internally. Undefined
nonnull strong symbols without a resolver answer fail. Undefined weak
symbols without a definition evaluate to zero as specified; explicit resolver
answers must be nonzero and pointer-width representable. Imported relocation
slot, symbol and resolved integer address are recorded in `image.bindings`.
The returned export list contains admitted defined global/weak default or
protected ordinary symbols; TLS and IFUNC are not exported by this profile.

## Profiles and proof boundary

Supported little-endian `ET_DYN` architectures and native-word fixups:

| Machine | Word | Relocation families |
|---|---:|---|
| AMD64 | 64 | RELATIVE, 64, GLOB_DAT, JUMP_SLOT |
| AArch64 | 64 | RELATIVE, ABS64, GLOB_DAT, JUMP_SLOT |
| RISC-V | 64 | RELATIVE, 64, JUMP_SLOT |
| i386 | 32 | RELATIVE, 32, GLOB_DAT, JMP_SLOT |

REL and RELA tables, including `DT_JMPREL`, are bounded and evaluated eagerly;
implicit addends are read from the guest snapshot and explicit addends are
signed native words. `B+A` and `S+A` use checked signed-magnitude arithmetic
without overflow/wrapping; this deliberately excludes wraparound relocations.
ELF machine-specific GOT/PLT formulas are respected. Each applied fixup
records its guest field address, exact unsigned base/symbol, signed effective
addend, width and written bits in `image.fixups`. An ignored GOT/PLT addend
is recorded as zero; unresolved weak symbols use zero as their operand.
These claims can be replayed through `prove_relocation` and
`verify_relocation`; the proof is about exact arithmetic and field width,
not the truth of the resolver's symbol identity or arbitrary ELF semantics.
For a negative load bias in a RELATIVE relocation, the equivalent
`base+(A-preferred)` claim is used only when its signed normalized addend
is representable as int64; otherwise preparation rejects the image.
Relocations must target
writable mapped regions; overlapping tables, overlapping fixups, malformed
hash/symbol/metadata bounds and ambiguous dependencies fail closed. Dynamic
symbol counts come from bounded SysV or GNU hash tables, or a matching
ArchBFO dynamic-symbol section. Load-segment alignment and virtual/file
mapping of metadata are checked. `ET_EXEC` is supported at its original
preferred base only, with no `PT_INTERP`, dynamic table or normalized
relocation records. It cannot be rebased.

Nonzero `PT_LOAD` and `PT_TLS` alignments must be powers of two. When
`DT_RELACOUNT` or `DT_RELCOUNT` is present, its advertised prefix is
validated against the corresponding table: every counted entry must be a
symbol-free relative relocation. These hints do not skip relocation checks.

`ElfTLS` records the rebased template address, memory size, alignment and
initial bytes; zero fill is `size-initial.size()`. TLS relocation kinds and
TLS allocation are unsupported. `initializers` contains `DT_INIT` then the
forward relocated init array; `finalizers` contains the reverse fini array
then `DT_FINI`. Nonzero targets must fall inside an executable guest region.
No init/fini entry is executed. Prepared images disable native executable
mapping, and cannot be rebased again by the virtual namespace.

Unsupported: big endian and additional machines, interpreted executables,
dynamic ET_EXEC, RELR/packed Android relocations, versioned symbol resolution,
COPY/IFUNC/TLS/instruction/PC-relative relocations, static TLS, unsupported
OS/processor dynamic flags and tags, text relocations, dependency traversal,
lazy binding, C runtime initialization or native foreign execution. RPATH and
RUNPATH do not trigger search or I/O. This is a conservative guest-image
profile, not a Linux runtime linker replacement.

## Verification

The standalone test (`elf_loader_test <ArchBFO formats dir>`) creates synthetic
sectionless fixtures for all four profiles, testing import/weak/local symbol
binding, arbitrary guest base, TLS/init metadata, explicit rejection of
malformed or unsupported relocations, fixed-base ET_EXEC and checked namespace
publication and replay of each exact fixup claim (including altered-bit
rejection), as well as invalid segment alignments and relative-count prefixes.
Optional second/third arguments exercise the actual host-produced
shared and fixed executables. For the native AMD64 fixture:

```c
extern int external;
extern int hook(void);
static int local = 17;
int *local_pointer = &local;
int *import_pointer = &external;
int exported(void) { return hook() + external + local; }
__thread int tls_template = 41;
__attribute__((constructor)) static void init(void) { local++; }
```

```sh
cc -fPIC -nostdlib -shared -Wl,--hash-style=gnu fixture.c -o fixture.so
printf 'void _start(void) {}\n' > fixed.c
cc -nostdlib -static -no-pie fixed.c -o fixed
elf_loader_test ../ArchBFO/formats fixture.so fixed
```

Neither binary is executed. The shared-object test compares actual relocated
import pointer slots, TLS bytes and initialization metadata; the static test
checks the fixed entry address and rejects a different base. Cross-machine
fixtures are synthetic, not actual execution on those architectures.
