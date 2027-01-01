# ArchASM 0.1

ArchASM is a specification-driven, programmable assembler for **any operation
ArchML can describe**, not a bank of hard-coded architecture assemblers. The
primary instruction/IR coverage is the exact content of a validated ArchDB.
Reviewed native supplements, admitted only by exact stock ArchDB and syntax
fingerprints, cover the scalar and symbolic forms needed to connect ArchBE to
ArchASM. Those supplemental forms are not fabricated TargetIR operations.
It does not pretend that ArchML's currently incomplete ISA descriptions are
complete hardware manuals.

## Pipeline

```text
source (.asm / .hasm)
  -> Moonstone QMR preprocessing (plain rendering, explicit include root)
  -> LLSynth-generated ArchHASM front end, when selected
  -> native / Extens1bl macro expansion and inline templates
  -> NeoTMG .asmdir directive plan + .asmsyn syntax profile
  -> Firestone LibLR conflict-free syntax recognition and normalization
  -> ArchML assembly candidates + ArchBE TargetIR validation
  -> section/symbol layout, expressions, checked data fixups
  -> ArchML/TargetIR exact binary encoding or validated textual IR
  -> optional Yellowstone DWARF line program
  -> ArchBFO layout and independently decoded ELF/COFF/Mach-O objects
```

QMR, NeoTMG, LLSynth, LibLR, Extens1bl, ArchML, ArchBE, ArchBFO and Yellowstone
are actual repository implementations. There is no host assembler fallback.
The CLI never executes assembled instructions or links binaries. Use ArchLLD
or a platform linker for object composition.

## Native compiler assembly

The checked `amd64-gas`, `aarch64`, `riscv32-gas`, `riscv64-gas` and
`riscv64im-gas` profiles include reviewed scalar forms not yet represented by
ArchML's original fixed-field codec: AMD64 integer/stack/memory and scalar SSE,
A64 integer/stack/memory and scalar FP, and RV32I/RV64I[M] scalar operations
including split-store encodings. M-extension operations are feature-gated.
Supplemental forms cannot bypass a custom profile or masquerade as TargetIR.
`tests/native_gas_vectors.json` contains 203 independently assembled GNU
binutils 2.44 golden vectors. The ArchBE C-facing SDK and canonical MIR CLI
execute end-to-end using these profiles; see [native compiler integration](../ArchBE/CEPHYR-BACKEND.md).

## Native instruction relocations

The reviewed AMD64, AArch64, RV32I, RV64I and RV64IM ArchDB fingerprints
also admit a checked native instruction-relocation provider for forms not
represented by the original contiguous-field ArchML v1 encodings. It emits
real object relocation records through ArchBFO, or resolves local labels in
raw images. No external assembler participates. Example:

```asm
.extern target
call target        # AMD64 rel32 / PLT32 in ELF
```

```asm
.extern data
adrp x9, data      # AArch64 page-relative relocation
add x9,x9,:lo12:data
```

```asm
.extern data
1: auipc x9,%pcrel_hi(data)
addi x9,x9,%pcrel_lo(1b)
lla x10,data       # RISC-V paired AUIPC/ADDI with synthesized anchor
```

Native labels may be written as `name`, `@name` or a numeric local `1f`/`1b`;
add a constant with `name+N`. Numeric branch operands mean byte displacement
from the next instruction on AMD64 and current instruction on AArch64/RISC-V.
RIP-relative load/store and LEA use Intel `[rip+symbol]` or GAS
`symbol(%rip)` spelling. AMD64 REL32/PLT32 include the exact -4 ELF addend
bias, unlike COFF and Mach-O implicit addends. AArch64 branches, conditional
and register/test-bit branches, literal loads, ADR, ADRP and ADD-low12 use
scaled/split immediate fields. RV BRANCH/JAL/CALL (two-word AUIPC/JALR),
PCREL_HI20 and paired LO12-I/S are supported without relaxation.

ELF supports these forms on all reviewed CPU profiles. COFF supports AMD64
REL32 and AArch64 branch26/19/14, ADR/ADRP/ADD-low12. Mach-O supports AMD64
BRANCH/SIGNED and ARM64 BRANCH26/PAGE21/PAGEOFF12. Nonzero ARM64 implicit
instruction addends in COFF/Mach-O are rejected until the requisite format
policies (including Mach-O paired ADDEND records) are implemented. Unsupported
GOT/TLS forms and branch range overflows are rejected, not guessed.
The supplementary forms are visible in listings as `native_form`; they cannot
be exported as ArchML TargetIR until equivalent ArchML operations exist.
Stock syntax profiles are `amd64-gas`, `amd64-intel`, `aarch64`, `riscv32-gas`,
`riscv64-gas` and `riscv64im-gas`.

## Build and installation

Requirements: C++20 with 128-bit integer support (GCC/Clang), CMake 3.20+,
Python 3.10+ and Perl 5.20+ with core modules. The optional embedding SDK
requires CPython development headers. QMR uses its existing vendored Lua and
Kaguya sources. No new third-party dependencies are downloaded by this build.

```sh
cmake -S archstone/ArchASM -B build/archasm -DCMAKE_BUILD_TYPE=Release
cmake --build build/archasm --parallel 2
ctest --test-dir build/archasm --output-on-failure
build/archasm/archasm targets
cmake --install build/archasm --prefix /desired/prefix
```

Or use `make -C archstone/ArchASM check`. The top-level opt-in is
`-DLIBSTONE_BUILD_ARCHASM=ON`. CCAMR and Lazuli are enabled by default via
Extens1bl; enable the actual Xtl compatibility interpreter with
`-DEXTENS1BL_WITH_XTL=ON`. Other adapters depend on Extens1bl's supported build
configuration. Use `-DARCHASM_WITH_EXTENS1BL=OFF` for the lean assembler;
QMR remains the preprocessor. Use `-DARCHASM_BUILD_EMBED=OFF` if only the
CLI/Python SDK is needed. The standalone build is validated on Linux AMD64;
object target and assembly host are independent.

## CLI and targets

```sh
archasm targets
archasm describe --target RISCV64IM
archasm asm -t AMD64 -D count=2 -f elf examples/native.asm -o native.o -g
archasm asm -t AMD64 --syntax amd64-gas source.s -o source.bin
archasm asm -t AMD64 --syntax amd64-intel -f coff source.s -o source.obj
archasm asm -t AArch64 --syntax aarch64 -f macho source.s -o source.o
archasm asm -t SPIRV -f spirv --spirv-bound 5 examples/spirv.asm -o shader.spv
archasm asm -t NVPTX -f text source.s -o fragment.ptx
archasm asm -t AMD64 --high-level -f elf examples/highlevel.hasm -o high.o
archasm dis -t RISCV64IM --structured source.bin
```

The target can also be a source .arch file (including its imports) or a
compiled .archdb. Feature/parameter selection happens in ArchML, before
the encoder sees the input. Manifest, listing and expanded-source output
are available via --manifest, --listing and --expanded. Outputs are
individually atomically renamed on success; failed assembly preserves an
existing output.

| Output | Meaning |
| --- | --- |
| bin | Checked native instruction or bytecode records and data, laid out with section alignment |
| tir | ArchBE TargetIR JSON for all declared operations, including semantic/textual ones |
| text | Canonical target instruction text, not an executable container |
| elf | ELF32/64 little/big-endian relocatable using reviewed machine mapping or caller-selected identity |
| coff | COFF64 relocatable for the reviewed AMD64/AArch64 profiles |
| macho | Thin Mach-O64 object for the reviewed AMD64/AArch64 profiles |
| spirv | SPIR-V header and encoded instruction records with explicit ID bound; not a whole-module verifier |

MIPS32 O32 ELF uses in-place addends for `R_MIPS_32`; AArch64 and RV64
support target-specific absolute data relocations. COFF includes section
definition auxiliary records and checksums. Mach-O includes dynamic symbol
table partitions and aligned segment-relative section layout.

The object ABI tests use independent Clang and binutils/LLVM inspection
tools when available. Set `ARCHASM_TEST_ARCHLLD` to the ArchLLD executable
to also run the AMD64 ELF link/proof and PE32+ image preparation fixtures.

An operation can always be expressed explicitly as a typed record, regardless
of display syntax:

```asm
.op ADDI {"rd":1,"rs1":0,"imm":9}
```

SPIR-V word records support variadic operands and UTF-8 strings through real
TargetIR encoding:

```asm
OpEntryPoint 6, %1, "kernel", %2
.op OpTypeFunctionVariadic {"result_id":3,"return_type":4,"parameter_types":[5,6]}
```

DirectX and PTX operations without binary encodings are restricted to TIR/text.
Wasm, JVM, CIL and DEX currently emit the described instruction records, not
complete Wasm modules, class files, CLR assemblies or APK/DEX containers.
Unsupported representations are errors rather than invented encodings.

## QMR, macros and templates

QMR is the plain-text preprocessor: {{ data.count }}, Lua control-flow tags,
and explicit-root includes are available:

```qmr
{% for i=1,data.count do %}
addi x1, x1, {{ i }}
{% end %}
```

Use -D count=5 and --include-root DIR. Use --no-qmr for literal assembly.
QMR's bounded execution is not an OS sandbox; assembly and template files are
trusted inputs. QMR coordinates refer to the template, while subsequent listing
coordinates refer to rendered source. ArchHASM reports statement origins
alongside the lowered listing positions; if QMR changes the input, the
origin filenames end in `:rendered`.

Native macros are defined in the directive DSL and use explicit parameters and
hygienic local labels:

```asm
.macro twice r,s
%%entry:
    add \r, \s, \s
    add \r, \r, \s
.endmacro
!twice x1,x2
```

With --scripts and an available Extens1bl library, macros may be implemented
in CCAMR, Lazuli, Xtl or other installed adapters:

```asm
.scriptmacro invert ccamr r
local reg=extens1bl("archasm.arg",1)
return { {kind="instruction",text="not "..reg} }
.endscript
!invert rax
```

The script result type is list<map<string>>. Supported records are instruction
text, structured ArchML operation plus JSON operands, hygienic label, or a
registered layout directive. Each proposed record goes through the ordinary
parser, layout checks and encoder. A .template LANGUAGE block ending with
.endscript runs the same AST-returning interface without formal arguments.
Inline scripts produce **one token**:

```asm
addi x1,x1,@{ccamr:i64|return 7}@
```

The callback registry provides archasm.target, argc, arg(i), arg_i64(i),
arg_reg(i), arg_kind(i), feature(name), and gensym(prefix). Indices start at 1.
Script sessions are fresh; native macros and script-generated names are
bounded and checked for collisions. Extens1bl code is trusted, not an OS
sandbox, and runs only by explicit opt-in. Scripts do not bypass the encoder
or return unchecked binary output.

## Directives and syntax profiles

See [original directive definitions](directives/standard.asmdir). All built-in
directive names, phases, arities and action argument mappings are declared
in the DSL compiled by NeoTMG's Directives.nt grammar:

```text
directive half layout 1 4096 emit_data [2,"$args"];
directive code layout 0 0 select_section [".text","ax",16,"progbits"];
```

A directive is a checked call to a primitive builder action. Literal JSON
arguments inject constants, "$1" selects the first operand, and "$args"
splices the complete operand vector. Layout directives can also compose
bounded [action sequences](directives/README.md). The trusted Python SDK may
register new actions or whole directives:

```python
engine.registry.register_action("emit_pair",
    lambda ctx, a, b: ctx.call("emit_data", 2, a, b))
engine.registry.load('directive pair layout 2 2 emit_pair ["$args"];')
engine.registry.register("double", 1, 1,
    lambda ctx, a: ctx.call("emit_data", 1, a, a))
```

Section, symbol, data, alignment, constant, assertion, structure, macro,
template, debug-location and relocation directives are supplied. Standard
.struct Name, field:u32, bytes:u8[4], pointer:ptr computes a natural
layout, publishing Name.field, Name.size and Name.align constants.
.instance Name, symbol reserves aligned zero-filled storage.
.define and .equ declare immutable integer/affine constants. Complex
nonlinear relocatable expressions and unsupported relocations are errors.
The DSL has no arbitrary host-evaluation escape hatch.

Syntax profiles use NeoTMG's Syntax.nt and genuine Firestone LibLR
LALR parsing. For example:

```text
profile amd64-gas AMD64 {"register_prefix":"%","immediate_prefix":"$","fallback":false};
form movq {"tokens":["REG",",","REG"],"render":"mov $3, $1"};
```

Forms declare a token sequence and canonical rendering using 1-based token
captures (not operand ordinals). The compiled LALR table must be conflict-free.
Profiles can opt into additional punctuation tokens with a `punctuation`
option, for example `"punctuation":["+","-"]` to recognize a form such as
`["REG",",","[","REG","+","IMM","]"]` even without whitespace. The supported
characters are `+`, `-`, `*`, `{`, `}`, `!`, `:` and `=`. Opting into `+` or
`-` also separates signs from numeric literals, so forms must account for them.
Default profiles: [AMD64 GAS](syntax/amd64-gas.asmsyn),
[AMD64 Intel](syntax/amd64-intel.asmsyn), [AArch64](syntax/aarch64.asmsyn),
and [RV64IM GAS aliases](syntax/riscv64im-gas.asmsyn).
Without a profile, use the actual ArchML instruction templates directly.
Profiles normalize syntax; they do not supply missing ISA encodings.

## High-level assembly: ArchHASM

[ArchHASM.llsynth](highlevel/ArchHASM.llsynth) generates a typed parser and
interpreter with the actual LLSynth standard libraries std.Sequences and
std.Integer. It admits global instructions, typed scalar data and globals,
structures, routines, repetitions and coroutine state entries:

```text
type Pair { first:u32; second:u64; }
type Box { item:Pair; }
global initial:u64 = 10;
routine transform {
    insn MOV "{\"dst\":0,\"src\":3}";
    repeat 2 { insn "not rax"; }
}
coroutine work {
    state enter { insn "mov rax, rbx"; }
    state resume { insn "bswap rax"; }
}
```

Structures can refer to other declared structures, including forward
references; cyclic types are rejected. `offset u32 "Box.item.second";` emits
the checked byte offset of a nested field. For an array field, a path denotes
the first element. Instructions can be written as target text or as a named
operation with a quoted JSON operand object, as shown above.

Routines become symbols with typed size metadata. Coroutine state entry
points and relocatable state-address tables are emitted explicitly;
architecture-specific dispatch, suspension, frame ABI and return instructions
must be supplied by the program/backend, not fabricated by ArchASM. The
language is a high-level assembly layer, not a C compiler or a claim of
finished coroutine machine synthesis.

## Native SDK, DWARF and ArchBE

- Python: archasm.api.assembler, Assembler.assemble, AssemblyResult,
  custom directive actions, target inspection and disassembly.
- C11: include archasm/native.h for QMR, LibLR, DWARF and the checked ArchBFO
  object bridge; archasm/archasm.h provides the optional CPython assembly
  facade. archasm/archasm.hpp wraps it with owned C++ results. The host
  initializes CPython and supplies trusted import roots; the facade does
  not finalize a host-owned interpreter.
- CMake targets ArchASM::native and ArchASM::embed are installable.
- `-g` emits ELF DWARF v4 line tables, compile units, functions, ranges, and
  scalar variable descriptions. Section addresses and debug offsets use ELF
  relocations. `.file` and `.loc` override source coordinates; `.debugvar
  symbol,type` describes a sized object symbol. ArchHASM supplies this
  metadata for its scalar globals. Unwind and non-ELF debug emission are
  still outside the supported scope.
- ArchBE's generated assembler launcher supports assembler=archasm,
  an adjacent validated ArchDB, assembler_format and optional named
  archasm_syntax. It calls the actual ArchASM CLI.

[COMPLETION.md](COMPLETION.md) describes the exact remaining boundaries.
