# ObjChain target specifications

The C++17 headers describe little-endian object targets. Machine codes and
relocation numbers are specific to the file format. The tables record the
span in bytes at the relocation site, rather than the number of bits in
an encoded immediate. A width of `0` denotes a marker or a record with no
payload at the site; `-1` means the span must be determined separately
(for example, from Mach-O `r_length`, an ELF symbol size, or a ULEB128
field's encoding).

| Format | AMD64 | AArch64 | RISC-V |
|---|---|---|---|
| ELF | `elf64-x86-64` (`EM_X86_64`, 62) | `elf64-aarch64` (`EM_AARCH64`, 183) | `elf64-riscv64`, `elf32-riscv32` (`EM_RISCV`, 243) |
| Thin Mach-O | `macho64-x86-64` (`0x01000007`) | `macho64-aarch64` (`0x0100000c`) | `macho32-riscv32` (`24`, LLVM RV32 format) |
| PE / ordinary COFF | `pe64-x86-64` (`0x8664`) | `pe64-aarch64` (`0xaa64`) | `pe64-riscv64` (`0x5064`), `pe32-riscv32` (`0x5032`); machine codes only |

`objchain identify INPUT` reports the target from the file header. The class
distinguishes RV32 and RV64 ELF; PE images must match the machine and PE32 or
PE32+ optional-header magic. Ordinary COFF has no optional header and
matches by machine. These targets do not include x86-64 x32, AArch64 ELF
ILP32, Mach-O `arm64_32` or universal binaries, PE/COFF bigobj or import
objects, or big-endian formats.

The native object model, object writer, and partial linker operate on
little-endian ELF64 relocatable files. ELF32, Mach-O, and PE/COFF are limited
to target identification and the metadata in these headers. The PE
relocation tables describe COFF section relocations; PE image base
relocations in `.reloc` have a separate numbering scheme. The native static
linker implements a subset of ELF64 AMD64, AArch64 and RV64 relocation
semantics, including AMD64 static GOT slots. The complete list of native
relocations and limitations is in [SDK.md](../SDK.md). Dynamic linking,
TLS, instruction relaxation and other format writers require an explicit
external tool. The format tables are metadata, and do not imply that
each recorded relocation is implemented in the native linker.

The ELF tables also describe some relocations used by dynamic loaders and
old objects. `object_declarable` distinguishes these records from ordinary
relocatable-object declarations when their widths are known. `COPY`
depends on the symbol size; dynamic `TLSDESC` occupies two pointer-sized
slots. RV32/RV64 share relocation numbers, but `RELATIVE`, `JUMP_SLOT`,
`IRELATIVE`, and `TLSDESC` have class-dependent spans. RISC-V vendor
namespaces and BFD's linker-internal relocations have no entries.

For AArch64 TLS data relocations, GNU spells the ABI suffixes `TLS_DTPMOD`,
`TLS_DTPREL`, and `TLS_TPREL` with an additional `64`. `TLS_DTPREL64` can
also occur in relocatable objects, for example in debug information; Xtl
accepts both `R_AARCH64_TLS_DTPREL` and `R_AARCH64_TLS_DTPREL64`.

### Source notes

The paths below are relative to `.aux/sources-of-truth/infobank/` at libstone
commit `6f003f41930e8faa495d11b4f73520b42fd61743`. The snapshot's target
backends were cross-checked against system `<elf.h>`, GNU `readelf`, and
LLVM 23.1.5 `llvm/BinaryFormat/{ELFRelocs,MachO.h,COFF.h}` definitions where
the BFD table uses symbolic constants or has missing entries.

| Target | Snapshot evidence |
|---|---|
| AMD64 ELF | `Binutils-BFD/elf64-x86-64.c:42–215,4647–4655`. The table includes APX codes 43–51, the historical MPX codes 39–40 (now reserved), and GNU vtable markers 250–251. |
| AArch64 ELF | `Binutils-BFD/elfnn-aarch64.c:67–79,436–2152,2196–2210`; `LLVM-Target/AArch64/MCTargetDesc/AArch64ELFObjectWriter.cpp:231–253,370–429`; [AAELF64 2026Q3](https://github.com/ARM-software/abi-aa/blob/2026Q3/aaelf64/aaelf64.rst) and [PAuthABI 2026Q3](https://github.com/ARM-software/abi-aa/blob/2026Q3/pauthabielf64/pauthabielf64.rst) for ABI entries beyond the backend. The table uses GNU/Linux's assignments for TLS codes 1028–1029, where the base ABI leaves the order implementation-defined. |
| RISC-V ELF | `Binutils-BFD/elfxx-riscv.c:46–963`; `Binutils-BFD/elfnn-riscv.c:326–329,3129–3132,3329–3341`; `LLVM-Target/RISCV/MCTargetDesc/RISCVELFObjectWriter.cpp:55–67,122–131`. LLVM emits `GOT32_PCREL` (41) and `PLT32` (59) as four-byte fixups in slots empty in the BFD backend. Legacy Linux header names at 41–42 and 47–50 (`Linux-Arch/riscv/include/uapi/asm/elf.h:80–88`) do not describe the current public psABI assignments. |
| AMD64 Mach-O | `Binutils-BFD/mach-o-x86-64.c:139–234`. The backend accepts only non-scattered relocations, with `r_length` 2 or 3 for `UNSIGNED` and `SUBTRACTOR` and 2 for the other listed kinds. |
| AArch64 Mach-O | `Binutils-BFD/mach-o-aarch64.c:149–274`; `LLVM-Target/AArch64/MCTargetDesc/AArch64MachObjectWriter.cpp:52–115,217–229,395–429`. LLVM extends the BFD coverage with TLVP forms, authenticated pointers, and an eight-byte `POINTER_TO_GOT` form. `ADDEND` stores a paired addend in the record. |
| RISC-V Mach-O | `LLVM-Target/RISCV/MCTargetDesc/RISCVAsmBackend.cpp:978–989`; `LLVM-Target/RISCV/MCTargetDesc/RISCVMachObjectWriter.cpp:35–107,241–247,293–341,411–434`. LLVM's RV32 format has no matching BFD backend in the snapshot; its writer does not emit `POINTER_TO_GOT`. |
| AMD64 COFF | `Binutils-BFD/coff-x86_64.c:237–438` confirms the common COFF fields. Codes `0x0c`–`0x10` here follow the Microsoft `IMAGE_REL_AMD64_*` assignments in LLVM's `COFF.h`; the BFD entries in this range include different backend-specific definitions. |
| AArch64 COFF | `Binutils-BFD/coff-aarch64.c:242–319,401–435` confirms the BFD-supported widths. `SECREL_LOW12A`, `SECREL_HIGH12A`, `SECREL_LOW12L`, and `TOKEN` are additional definitions in LLVM's `COFF.h`. |
| RISC-V PE | `Binutils-BFD/pei-riscv64.c:25–37`; `Binutils-BFD/peicode.h:1282–1286`; `Binutils-BFD/coff-riscv64.c:21–41`; `Linux-Arch/riscv/kernel/efi-header.S:11–33`. The backend has no COFF relocation HOWTO table; Linux EFI distinguishes RV32 PE32 from RV64 PE32+. |

## Xtl object declarations

`objchain spec INPUT.txl OUTPUT.o` loads the bundled prelude in a fresh
interpreter and evaluates a trusted script:

- `obj::target name ?flags?` selects an ELF64 target and optional numeric ELF
  header flags before section declarations. The default is `elf64-x86-64`
  with flags zero.
- `obj::section name progbits|nobits {flags...} alignment` creates and selects a
  uniquely named section. Flags are `alloc`, `write`, and `exec`; alignment
  is a positive power of two in bytes. W+X is rejected by this frontend.
- `obj::bytes hex` appends initialized bytes. `obj::zero count` appends zeros
  or expands the selected NOBITS section without file contents.
- `obj::loc path line ?column?` records a source location at the current
  offset in an allocated, executable PROGBITS section. See the example below.
- `obj::symbol name ?local|global|weak? ?notype|object|function? ?size?`
  declares a symbol at the current section offset.
- `obj::import name ?global|weak?` declares an undefined symbol.
- `obj::reloc offset kind symbol ?addend?` declares a target-specific
  relocation at a section-relative byte offset. The symbol may be declared
  later in the script. `kind` is a short name from the target's `ELF/`
  header, a full ABI name such as `R_X86_64_64`, `R_AARCH64_CALL26`, or
  `R_RISCV_32_PCREL`, or a decimal relocation number. The corresponding
  short names are `ABS64`, `CALL26`, and `PCREL32`. Declarations require a
  fixed-width field or a zero-width marker and a kind enabled for Xtl.
  The offset and field must fit in the section; a field with a nonzero
  width requires a PROGBITS section.
  Declaration writes an ELF relocation record; the script must supply any
  required instruction or data contents and respect the target ABI's
  symbol, alignment, addend, and pairing rules.

Numeric operands use decimal; Tcl `expr` can evaluate hexadecimal constants
and arithmetic. Xtl specifications are executable code.

### DWARF source annotations

```tcl
obj::section .text progbits {alloc exec} 16
obj::symbol answer global function
obj::loc {src/answer routine.s} 12 5
obj::bytes b82a000000
obj::loc {src/answer routine.s} 13
obj::bytes c3
```

An annotation covers bytes up to the next annotation or the end of the
section. Line numbers start at 1; column 0 (the default) means unspecified.
When several annotations share an offset, the last one wins. Put the
annotation before its bytes: a location at the final section offset is
an error. Source paths are stored as given.

The builder emits relocatable DWARF 4 line tables and compilation units in
`.debug_line`, `.debug_info`, and `.debug_abbrev` for all supported native
object targets. Those section names are reserved when annotations are
present. Emission does not require elfutils. Annotations survive
`to-sexp`/`from-sexp` and `link-rel`. Link the resulting object with a host
linker and use `addr2line` or `objchain source IMAGE ADDRESS` to read the
linked file and line. The native `link-static` emitter omits debug sections.

## Xtl link plans

Run `objchain link-spec PLAN.txl OUTPUT`. The plan selects
`link::mode static` or `link::mode relocatable` and declares one or more
inputs with `link::input path` or `link::library name`. A library name
selects `libNAME.a`, or an exact filename when it starts with `:`. Each
`link::search-dir path` adds a search directory; the plan directory is
searched last. Relative paths start at the plan directory. Inputs stay
in declaration order. Static mode takes an optional `link::entry name`,
defaulting to `_start`.
