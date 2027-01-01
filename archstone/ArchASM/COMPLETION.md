# ArchASM completion and next implementation steps

## Implemented and tested

- The assembler consumes the actual ArchML API and ArchBE TargetIR. Structured
  .op admits all 886 declared operations in the 18 supplied architecture
  profiles; 871 have binary encoding paths. Unknown or invalid operand forms
  fail closed. Native syntax uses ArchML's actual patterns and codec, and
  extensions never bypass admission.
- Two-pass section layout with checked labels, affine expressions, alignment,
  data, raw and relocatable symbol references, structure offsets, reserve and
  explicit relocation directives. ArchBFO Layout constructs ELF32/64, COFF64
  and Mach-O64, then decodes and verifies the result. The latter two support
  only reviewed AMD64/AArch64 object identities and available relocation
  descriptors. ELF target identities are reviewed for AMD64, AArch64, RISC-V
  and MIPS32; explicit machine identity is available for other ArchDBs.
- Verified data relocation coverage includes MIPS32 O32 `R_MIPS_32` in both
  byte orders, AArch64 ELF `ABS16`/`ABS32`, RV64 ELF `R_RISCV_32`, and ARM64
  COFF `ADDR32`/`ADDR64`. COFF emits section-definition auxiliary records
  with checksums; Mach-O emits `LC_DYSYMTAB` partitions and uses aligned
  segment-relative section layout.
- Genuine QMR preprocessor, NeoTMG directive DSL with all default directive
  declarations, NeoTMG .asmsyn syntax profile DSL with actual LibLR LALR
  parser generation, script-defined macros and templates via Extens1bl,
  native macro recursion/size limits and explicit hygiene, trusted Python
  directive/action SDK.
- LLSynth-generated ArchHASM with real std.Sequences and std.Integer:
  global text/structured instructions, globals, scalar data, records, routines,
  repetition, coroutine state entries and relocation-bearing state tables.
- ELF `-g` emits DWARF32 v4 line tables using Yellowstone, plus compile units,
  function DIEs, address ranges, and scalar variable descriptions with
  section-relative relocations. Linked AMD64 results were independently
  verified; AArch64, RV32, RV64, and explicit big-endian MIPS32 were checked
  as relocatable objects.
- CLI, Python API, native C11 object bridge, CPython embedding C ABI and C++
  wrapper, installed CMake SDK, ArchBE-generated launcher provider.

## Remaining architecture substrate

The primary codec can only encode operations represented by its input ArchDB.
Reviewed native GAS supplements now admit scalar and relocation-bearing
forms under exact stock architecture/syntax fingerprints. 203 independent
GNU vectors cover these scalar supplements; generated ArchBE C scalar/MIR
objects execute via ArchLLD on AMD64 and external cross-link/QEMU on AArch64,
RV64I and RV64IM. ArchML still has bounded instruction subsets, especially
comprehensive AMD64 memory/REX forms,
structured VM control, LEB128 immediates, DEX payloads, and full shader
modules. Expand ArchML and EDIR/GED when new ISA source data is available
rather than inventing assembler-specific encodings. Add variable-length
instruction operand encodings, aliases and semantic constraints, multi-register
classes, compressed and relaxed forms, and complete machine-specific relocation
descriptions: complete scaled and split immediate fields, signed PC biases, call/branch,
GOT/PLT, TLS and paired relocations. Current instruction symbolic references in the original ArchML codec still require
admitted size and concrete operands. The reviewed supplementary native
relocation provider now covers AMD64 REL32/PLT32 and RIP-relative data
addressing; AArch64 ELF branches, literal loads, ADR/ADRP/ADD-low12 and
COFF/Mach-O supported variants; RV32/RV64 branch, JAL, CALL_PLT, PCREL_HI20
and paired LO12 relocations (including numeric local label anchors). ArchBFO
validates scaled/split fields, preserves opcode bits, and rejects invalid
ranges/alignment and unmatched RISC-V anchors. The provider is admitted by
exact reviewed ArchDB fingerprints and stock syntax. Native GNU AMD64
executable and cross GNU AArch64/RV64 linker byte comparisons passed; LLVM
lld-link and ld64.lld linked AMD64/AArch64 objects. Remaining work includes
GOT/TLS, relaxation and veneers, other machine families, additional native
admission forms, nonzero ARM64 implicit addends and rich Mach-O paired
relocations. Move supplementary encodings into ArchML once its field
expression model describes them faithfully.

## Layout and object ecosystem

Extend ArchBFO's reviewed object-emission contracts for full COFF and Mach-O
symbol classes, auxiliary records, section groups, COMDAT, weak semantics,
TLS, architecture-specific relocation kinds, dynamic sections and other
binary/record containers. Present ELF/COFF/Mach-O emitters handle simple
relocatable sections and admitted data and native instruction relocations; COFF/Mach-O do not
preserve every ELF symbol property. Other formats require explicit supported
providers. An AMD64 ELF64 fixture verifies static linking and link proofs with
ArchLLD; an AMD64 COFF fixture links with GNU ld and verifies that ArchLLD can
prepare the PE32+ image at a different guest base. Extend the fixtures to
other targets as their ABI and relocation support is established.
Native LLVM/SPIR-V/DXIL/PTX/Wasm/JVM/CLR/DEX module validation remains distinct
from instruction encoding. SPIR-V emits a record envelope with a declared
bound and version; adding module validation and full grammar is necessary
before claiming arbitrary valid shaders. Do not silently call host assemblers.

## Frontend, extensibility and high-level assembly

- Expand syntax profile grammar to richer addressing modes, operand modifiers,
  statement grammar and diagnostic recovery. Profiles can opt into additional
  dialect punctuation; .asmsyn forms remain finite token patterns with checked
  captures, and canonical syntax remains governed by ArchML. The RV64IM GAS
  profile adds four common aliases. Add more shipped profiles.
- Add a richer declarative directive action language with typed nested
  expressions, custom block forms, composable primitive actions, inspection
  and lifecycle contracts; layout directives now support bounded sequences of
  primitive/SDK actions. ArchHASM tracks statement locations for listings,
  diagnostics, and DWARF, labeling QMR-modified input as `:rendered`.
  Assembly listings include macro expansion traces. Full template-to-original
  multi-file provenance is not attached automatically.
- Add native SDK callbacks for directives, arbitrary structured extension
  providers, shared-library registration/versioning, and per-plugin authority
  policies. Python SDK callbacks are trusted; Extens1bl script returns typed
  rows and are checked by the ordinary assembler.
- Extend ArchHASM with explicit ABI-aware routine
  parameters/returns, typed operand expressions, control-flow verification,
  lowering of automatic frames
  and register allocation using ArchBE, and real stackless coroutine dispatch,
  suspension, resume state and frame lifetime. Current state entry points and
  state-address tables are tangible object artifacts, not automatic native
  coroutine execution or scheduling. Require target-specific instruction and
  ABI evidence for this expansion. Nested structures and checked field-offset
  emission are supported; array field paths address the first element.

## Debugging and verification

Extend the DWARF v4 compile units with aggregate types and local variables,
frame unwind, CFI, split debug, DWARF v5, richer inline/macro locations,
COFF/Mach-O DWARF, and disassembly/source correlation. Verify linked debug
images on AArch64, RISC-V, big-endian targets, and Windows/macOS target
toolchains. Host build/SDK validation is currently Linux AMD64.
Add differential testing against external assemblers for every expanded ISA,
malformed descriptor/property tests, fuzzing, large-output/performance checks
and binary layout round-trip verification. Deterministic model-based tests
cover nested macro expansion and hygiene. The native sanitizer test covers
short object headers and format-descriptor mismatches. Keep direct native
sanitizer coverage and the installed SDK check.

No new third-party vendor is required. The in-tree libraries and licenses
are retained; host tools for this build are Python, Perl, a C/C++ toolchain
and optional independent binutils/SPIR-V validation tools.
