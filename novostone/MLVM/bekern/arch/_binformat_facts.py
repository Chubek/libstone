"""Per-architecture object-format facts for the ``<arch>_binformat`` kernels.

Each entry describes how a backend should lay out and relocate object files
for the target: the container format (ELF/PE-COFF/Mach-O/wasm module), ELF
class/endianness/machine when applicable, the canonical section plan,
typical relocation names, position-independent strategies, and any
target-specific quirks (``.opd``/``.toc`` for ppc64 ELFv1, ``.ARM.exidx``
for arm32, ``.pdr`` for mips64, ``.BTF`` for eBPF, ...).
"""

from __future__ import annotations

from copy import deepcopy
from typing import Any

_ELF_SECTIONS = (".text", ".rodata", ".data", ".bss")

BINFORMAT_SPECS: dict[str, dict[str, Any]] = {
    "aarch64": {
        "containers": ["elf", "pe", "mach-o"],
        "native_container": "elf",
        "elf": {
            "class": "ELF64",
            "endianness": "little",
            "machine": "EM_AARCH64",
            "e_flags_note": "EF_AARCH64_MASKARGS / LE_BE bits select endianness",
        },
        "pe": {"machine": "IMAGE_FILE_MACHINE_ARM64", "format": "PE32+ (arm64-win)"},
        "mach_o": {"cpu_type": "CPU_TYPE_ARM64", "format": "MH_OBJECT arm64"},
        "sections": _ELF_SECTIONS + (".eh_frame",),
        "special_sections": {
            ".eh_frame": "call-frame information for stack unwinding",
            ".ARM.attributes": "build attributes recording ISA extensions in use",
        },
        "relocations": [
            "R_AARCH64_ADR_PREL_PG_HI21 (PC-relative page for ADRP)",
            "R_AARCH64_ADD_ABS_LO12_NC (low 12 bits for ADD)",
            "R_AARCH64_CALL26 / R_AARCH64_JUMP26 (BL/B range +/-128 MiB)",
            "R_AARCH64_ADR_PREL_LO19 (cond-branch range +/-1 MiB)",
            "R_AARCH64_ABS64 / R_AARCH64_PREL32/64",
        ],
        "pic_strategy": (
            "materialize globals with ADRP+ADD pairs against the GOT "
            "(R_AARCH64_ADR_GOT_PAGE + R_AARCH64_LD64_GOT_LO12_NC); "
            "calls use BL with PLT stubs and range-extension thunks"
        ),
        "quirks": [
            "BL/B have +/-128 MiB range; linker may insert branch-range thunks",
            "load/store unsigned-immediate offsets are 12-bit scaled; address materialization is two-instruction ADRP+ADD",
            "Windows on ARM64 uses PE32+ with CFG and unwind via .pdata/.xdata",
        ],
    },
    "amd64": {
        "containers": ["elf", "pe", "mach-o"],
        "native_container": "elf",
        "elf": {
            "class": "ELF64",
            "endianness": "little",
            "machine": "EM_X86_64",
            "e_flags_note": "none defined for x86-64",
        },
        "pe": {"machine": "IMAGE_FILE_MACHINE_AMD64", "format": "PE32+ (win64)"},
        "mach_o": {"cpu_type": "CPU_TYPE_X86_64", "format": "MH_OBJECT x86_64"},
        "sections": _ELF_SECTIONS + (".eh_frame",),
        "special_sections": {
            ".eh_frame": "call-frame information",
            ".note.gnu.property": "CET/IBT feature flags",
        },
        "relocations": [
            "R_X86_64_PC32 (disp32, signed 32-bit PC-relative)",
            "R_X86_64_PLT32 (call through PLT)",
            "R_X86_64_REX_GOTPCRELX / R_X86_64_GOTPCRELX (RIP-relative GOT access, relaxable)",
            "R_X86_64_64 / R_X86_64_32 / R_X86_64_32S",
        ],
        "pic_strategy": (
            "RIP-relative addressing makes code position-independent for free; "
            "only GOT indirections (REX_GOTPCRELX) and PLT calls need relocations"
        ),
        "quirks": [
            "GOTPCRELX relocations are linker-relaxable to LEA when the symbol is local",
            "R_X86_64_32/32S truncate and fail for objects above 2/4 GiB",
            "Windows x64 uses PE32+ with unwind via .pdata/.xdata and no red zone in kernel mode",
        ],
    },
    "x86": {
        "containers": ["elf", "pe", "mach-o"],
        "native_container": "elf",
        "elf": {
            "class": "ELF32",
            "endianness": "little",
            "machine": "EM_386",
            "e_flags_note": "EF_386 flags can pin CS/DS limits",
        },
        "pe": {"machine": "IMAGE_FILE_MACHINE_I386", "format": "PE32 (win32)"},
        "mach_o": {"cpu_type": "CPU_TYPE_I386", "format": "MH_OBJECT i386"},
        "sections": _ELF_SECTIONS,
        "special_sections": {},
        "relocations": [
            "R_386_PC32 (signed disp32 PC-relative)",
            "R_386_GOT32X (GOT offset, relaxable to LEA)",
            "R_386_GOTPC (offset of _GLOBAL_OFFSET_TABLE_ itself)",
            "R_386_PLT32 / R_386_32",
        ],
        "pic_strategy": (
            "call the __x86.get_pc_thunk routines (or use a explicit "
            "PC-relative LCALL trick) to load EIP, then index the GOT; "
            "GOTPC establishes the table base"
        ),
        "quirks": [
            "no RIP-relative addressing; PIC needs a GOT register populated by a thunk call",
            "16-bit segments (real mode) are addressed via objcopy -O binary or OMF, not ELF",
        ],
    },
    "arm32": {
        "containers": ["elf", "pe", "mach-o"],
        "native_container": "elf",
        "elf": {
            "class": "ELF32",
            "endianness": "bi (EF_ARM_BE8 selects big-endian instructions)",
            "machine": "EM_ARM",
            "e_flags_note": "EF_ARM_EABI_VER5, ABI-floating-point, ABI Hard/Soft floats",
        },
        "pe": {"machine": "IMAGE_FILE_MACHINE_ARMNT", "format": "PE32 thumb2-only (winrt)"},
        "mach_o": {"cpu_type": "CPU_TYPE_ARM", "format": "MH_OBJECT arm"},
        "sections": _ELF_SECTIONS + (".ARM.exidx", ".ARM.attributes"),
        "special_sections": {
            ".ARM.exidx": "exception index tables (two-entry pairs per function) — gets relocations",
            ".ARM.extab": "exception tables for functions needing full unwind data",
            ".ARM.attributes": "build attributes: ISA version, FP ABI, Arch profile",
        },
        "relocations": [
            "R_ARM_CALL / R_ARM_JUMP24 (BL/B, with Thumb interworking via bit0)",
            "R_ARM_MOVW_ABS_NC / R_ARM_MOVT_ABS (16/16 immediate split)",
            "R_ARM_ABS32 / R_ARM_REL32 / R_ARM_PREL31 (in .ARM.exidx)",
            "R_ARM_THM_CALL / R_ARM_THM_JUMP24 (Thumb BL/B.W)",
            "R_ARM_GOT_BREL / R_ARM_TARGET1",
        ],
        "pic_strategy": (
            "MOVW/MOVT pairs or literal pools for address materialization; "
            "PIC uses GOT-relative literal pool entries (R_ARM_LDR_PC_G0)"
        ),
        "quirks": [
            "Thumb bit: relocation addends force symbol|1 when the target is Thumb code",
            "literal pools live in .text and need 4-byte alignment and PC-relative loads",
            "ARM/Thumb interworking is encoded in relocations, not instructions",
        ],
    },
    "avr": {
        "containers": ["elf"],
        "native_container": "elf",
        "elf": {
            "class": "ELF32",
            "endianness": "little",
            "machine": "EM_AVR",
            "e_flags_note": "EF_AVR_MACH encodes the exact MCU (e.g. avr5)",
        },
        "sections": (".text", ".data", ".bss", ".eeprom", ".noinit"),
        "special_sections": {
            ".data": "copied from flash to SRAM at startup by the crt",
            ".eeprom": "placed in EEPROM address space, not SRAM",
            ".noinit": "SRAM data not cleared at startup",
        },
        "relocations": [
            "R_AVR_CALL (word-wide address pair, +/-4 MiB flash parts)",
            "R_AVR_16 (data/EEPROM address)",
            "R_AVR_16_PM (word address of code, flash_size/2)",
            "R_AVR_LO8_LDI / R_AVR_HI8_LDI / R_AVR_HH8_LDI (split 24-bit flash addresses)",
            "R_AVR_LO8_LDI_GS / R_AVR_7_PCREL",
        ],
        "pic_strategy": (
            "no PIC — code lives in Harvard-architecture flash at fixed "
            "addresses chosen at link time; LDI relocation splits flash "
            "addresses into 8-bit immediates"
        ),
        "quirks": [
            "Harvard architecture: data (SRAM) and code (flash) addresses need different relocation widths",
            "flash addresses are byte addresses in ELF but word addresses in LPM/JMP instructions",
            "small parts (<=8 KiB) need RJMP/RCALL wrapping for far calls",
        ],
    },
    "bpf": {
        "containers": ["elf"],
        "native_container": "elf",
        "elf": {
            "class": "ELF64",
            "endianness": "target endianness (bpfel/bfeb)",
            "machine": "EM_BPF",
            "e_flags_note": "endianness only; the verifier rejects other mismatch",
        },
        "sections": (".text", ".data", ".rodata", ".maps", ".BTF"),
        "special_sections": {
            ".maps": "BPF map definitions consumed by the loader, not linked data",
            ".BTF": "BPF Type Format — debug/CO-RE type information",
            ".BTF.ext": "line and function info (per-instruction source mapping)",
        },
        "relocations": [
            "R_BPF_64_64 (full 64-bit absolute, used for ld_imm64 pseudo-instructions)",
            "R_BPF_64_32 (relative to section start, map references)",
            "R_BPF_64_ABS64 / R_BPF_64_ABS32 (legacy)",
        ],
        "pic_strategy": (
            "all code is position-independent by construction; references to "
            "maps and functions go through ld_imm64 pseudo-instructions the "
            "loader rewrites with file descriptors"
        ),
        "quirks": [
            "the loader (libbpf) interprets sections — it is not a linker; unresolved symbols stay as pseudo-ld_imm64",
            "CO-RE relocations (.BTF-based) patch field offsets at load time, not link time",
            "instructions are fixed 8 bytes; ld_imm64 occupies two slots",
        ],
    },
    "mips64": {
        "containers": ["elf"],
        "native_container": "elf",
        "elf": {
            "class": "ELF64",
            "endianness": "bi (ELF header byte order selects n32/o32/abi)",
            "machine": "EM_MIPS",
            "e_flags_note": "EF_MIPS_ABI2/O64, EF_MIPS_ARCH, nan-legacy bit",
        },
        "sections": _ELF_SECTIONS + (".pdr", ".mdebug"),
        "special_sections": {
            ".pdr": "procedure descriptor records — gets relocations to function symbols",
            ".mdebug": "IRIX-era symbolic debug info",
            ".MIPS.options/.MIPS.abiflags": "record ISA/FP ABI the loader checks",
        },
        "relocations": [
            "R_MIPS_64 (absolute 64-bit)",
            "R_MIPS_GPREL16/R_MIPS_GPREL32 (gp-relative, -mgpopt puts small data in .sdata)",
            "R_MIPS_HI16 / R_MIPS_LO16 (paired %hi/%lo with carry from bit 15)",
            "R_MIPS_CALL16 / R_MIPS_GOT_DISP (GOT slot allocation)",
            "R_MIPS_JALR (hint that a call site can be lazily bound)",
        ],
        "pic_strategy": (
            "standard O32/N32/N64 ABI is PIC: load the GOT pointer with "
            "BAL/LUI+DADDU, use CALL16/GOT_DISP for externals, GPREL16 for "
            "small data in .sdata/.sbss"
        ),
        "quirks": [
            "HI16/LO16 relocations must be paired; the addend carry from bit 15 of %lo feeds back into %hi",
            "branch delay slots mean relocations land one slot before the architectural PC",
            "microMIPS encodes the mode in the low bit of function addresses (interworking)",
        ],
    },
    "mips32": {
        "containers": ["elf"],
        "native_container": "elf",
        "elf": {
            "class": "ELF32",
            "endianness": "bi (mips / mipsel selects byte order)",
            "machine": "EM_MIPS",
            "e_flags_note": "EF_MIPS_ARCH/ISA, EF_MIPS_ABI_O32, FP ABI (fp32/fp64) bits",
        },
        "sections": _ELF_SECTIONS + (".pdr", ".mdebug", ".MIPS.abiflags"),
        "special_sections": {
            ".pdr": "procedure descriptor records — relocations name the function symbol",
            ".mdebug": "IRIX-era symbolic debug info",
            ".MIPS.abiflags": "records ISA level and FP ABI the loader checks",
        },
        "relocations": [
            "R_MIPS_32 (absolute 32-bit)",
            "R_MIPS_GPREL16 (gp-relative small data)",
            "R_MIPS_HI16 / R_MIPS_LO16 (paired %hi/%lo with carry from bit 15)",
            "R_MIPS_CALL16 / R_MIPS_GOT16 (GOT slot allocation)",
            "R_MIPS_PC16 (branch range, delay-slot adjusted)",
        ],
        "pic_strategy": (
            "the O32 ABI is PIC by construction: _gp is loaded from _GLOBAL_OFFSET_TABLE_ "
            "via a BAL/.cpload sequence, CALL16/GOT16 handle externals, GPREL16 reaches "
            ".sdata/.sbss"
        ),
        "quirks": [
            "HI16/LO16 pairs carry the bit-15 rounding of %lo back into %hi",
            "every branch and jump has a delay slot; relocations and nops account for it",
            "the low bit of a function address selects microMIPS/ISA mode at call sites",
        ],
    },
    "ppc64": {
        "containers": ["elf", "xcoff"],
        "native_container": "elf",
        "elf": {
            "class": "ELF64",
            "endianness": "bi (ELFv2 for LE, ELFv1 traditional for BE)",
            "machine": "EM_PPC64",
            "e_flags_note": "EF_PPC64_ABI (1=ELFv1, 0=ELFv2)",
        },
        "xcoff": {"machine": "XCOFF64 (AIX .o format with TOC in .data)"},
        "sections": _ELF_SECTIONS + (".opd", ".toc", ".toc1", ".eh_frame"),
        "special_sections": {
            ".opd": "official procedure descriptors (ELFv1 only): function address, TOC pointer, env pointer — gets relocations",
            ".toc": "table of contents: r2-relative short data area for small globals",
            ".toc1": "secondary TOC area used with -mminimal-toc",
        },
        "relocations": [
            "R_PPC64_ADDR64 / R_PPC64_ADDR16_HA (hi-adjusted with carry)",
            "R_PPC64_REL24 (BL/B to local calls, PLT stubs for far calls)",
            "R_PPC64_TOC16_HA / R_PPC64_TOC16_LO (r2-relative TOC access)",
            "R_PPC64_GOT16_HA / R_PPC64_GOT16_LO_DS (GOT access)",
            "R_PPC64_REL16_HA / R_PPC64_REL16_LO (pc-relative address materialization)",
        ],
        "pic_strategy": (
            "address globals via the TOC pointer in r2 (TOC16_HA/LO with "
            "ADDIS/LD); functions receive their TOC in r2 and callee-side "
            ".toc restore stubs realign it after long calls"
        ),
        "quirks": [
            "ELFv1 (BE default) has a function descriptor in .opd — the symbol address is the descriptor, not the code",
            "ELFv2 (LE) has no .opd; the symbol is the code address and r2 is restored via a global entry prologue",
            "calls beyond +/-32 MiB need PLT stubs that restore r2 before the indirect branch",
        ],
    },
    "ppc32": {
        "containers": ["elf", "pe", "xcoff"],
        "native_container": "elf",
        "elf": {
            "class": "ELF32",
            "endianness": "bi",
            "machine": "EM_PPC",
            "e_flags_note": "EF_PPC_EMB / -mrelocatable bits",
        },
        "pe": {"machine": "IMAGE_FILE_MACHINE_POWERPC", "format": "PE32 (old winnt)"},
        "xcoff": {"machine": "XCOFF32 (AIX)"},
        "sections": _ELF_SECTIONS,
        "special_sections": {
            ".got": "gpointer TOC-style table (embedded PIC)",
            ".sdata/.sbss": "small data sections reached via the r13 small-data-area pointer",
        },
        "relocations": [
            "R_PPC_ADDR16_HA / R_PPC_ADDR16_LO (LIS+LWZ pair)",
            "R_PPC_REL24 / R_PPC_REL14 (B/BL and conditional branches)",
            "R_PPC_GOT16 / R_PPC_GOT16_HA/LO",
            "R_PPC_EMB_SDA21 (r13-relative small data)",
        ],
        "pic_strategy": (
            "embedded SVR4 ABI uses bl→lr to compute PC, then GOT16 "
            "relocations against the GOT; -mrelocatable uses a .got section "
            "fixed up by the loader"
        ),
        "quirks": [
            "small data area (r13) means many globals need no explicit GOT access",
            "LIS+LWZ pairs use HA (round up carry) / LO — the classic reloc pair",
        ],
    },
    "riscv64": {
        "containers": ["elf"],
        "native_container": "elf",
        "elf": {
            "class": "ELF64",
            "endianness": "bi (riscv64 / riscv64be)",
            "machine": "EM_RISCV",
            "e_flags_note": "EF_RISCV_RVA (A ext), EF_RISCV_TSO memory model, EF_RISCV_FLOAT_ABI",
        },
        "sections": _ELF_SECTIONS + (".riscv.attributes",),
        "special_sections": {
            ".riscv.attributes": "records the enabled ISA string (e.g. rv64gc) and stack usage notes",
        },
        "relocations": [
            "R_RISCV_PCREL_HI20 + R_RISCV_PCREL_LO12_I/S (paired AUIPC+load/add)",
            "R_RISCV_CALL / R_RISCV_CALL_PLT (AUIPC+JALR pair)",
            "R_RISCV_HI20 + R_RISCV_LO12_I/S (absolute LUI pair)",
            "R_RISCV_BRANCH (B-type, ±4 KiB) / R_RISCV_JAL (J-type, ±1 MiB)",
            "R_RISCV_ALIGN / R_RISCV_RVC_BRANCH (relaxation markers)",
            "R_RISCV_SET6 / R_RISCV_SUB6 (sub-32-bit subtraction pairs)",
        ],
        "pic_strategy": (
            "AUIPC+ADD/LD against the GOT with PCREL_HI20/PCREL_LO12 pairs; "
            "calls use AUIPC+JALR with ±1 MiB range before range-extension "
            "thunks (medany code model)"
        ),
        "quirks": [
            "PCREL_HI20/PCREL_LO12 relocations are paired across instructions: the LO12 refers back to the HI20 label, not the symbol",
            "linker relaxation shrinks instructions (R_RISCV_ALIGN pads, SUB6 restores offsets) — section sizes change after layout",
            "medlow code model limits data to ±2 GiB around zero; medany is PC-relative",
        ],
    },
    "riscv32": {
        "containers": ["elf"],
        "native_container": "elf",
        "elf": {
            "class": "ELF32",
            "endianness": "bi (riscv32 / riscv32be)",
            "machine": "EM_RISCV",
            "e_flags_note": "same EF_RISCV flags as rv64",
        },
        "sections": _ELF_SECTIONS + (".riscv.attributes",),
        "special_sections": {
            ".riscv.attributes": "records the enabled ISA string (e.g. rv32imac)",
        },
        "relocations": [
            "R_RISCV_PCREL_HI20 + R_RISCV_PCREL_LO12_I/S",
            "R_RISCV_HI20 + R_RISCV_LO12_I/S (absolute, 32-bit address space)",
            "R_RISCV_32 / R_RISCV_32_PCREL",
            "R_RISCV_CALL (AUIPC+JALR pair)",
        ],
        "pic_strategy": (
            "identical AUIPC-based scheme to rv64; the 32-bit address space "
            "makes the medlow model cover all memory so absolute LUI pairs "
            "suffice for non-PIC"
        ),
        "quirks": [
            "same paired-relocation and relaxation rules as rv64",
            "rv32e halves the register count — codegen, not the object format, is affected",
        ],
    },
    "sparc64": {
        "containers": ["elf"],
        "native_container": "elf",
        "elf": {
            "class": "ELF64",
            "endianness": "bi (v9 default BE; -mlea selects little)",
            "machine": "EM_SPARCV9",
            "e_flags_note": "EF_SPARCV9_TSO/PSO/RMO memory model",
        },
        "sections": _ELF_SECTIONS,
        "special_sections": {},
        "relocations": [
            "R_SPARC_HI22 / R_SPARC_LO10 (SETHI+OR pair)",
            "R_SPARC_WDISP30 (CALL, ±2 GiB) / R_SPARC_WDISP22 (branch)",
            "R_SPARC_PC10 / R_SPARC_PC22 (PC-relative SETHI/OR)",
            "R_SPARC_GOT10 / R_SPARC_GOT13 / R_SPARC_GOT22 (GOT access)",
            "R_SPARC_64 / R_SPARC_OLO10",
        ],
        "pic_strategy": (
            "SETHI %hi(_GLOBAL_OFFSET_TABLE_-4) then PC-relative OR to load "
            "the GOT base into %l7/%g1; GOT10/GOT13 fetch externals"
        ),
        "quirks": [
            "delayed control transfer: every branch/call is followed by an annulled or executed delay slot the relocation must account for",
            "SETHI HI22/LO10 need the classic %hi/%lo rounding (R_SPARC_OLO10 adds an offset)",
        ],
    },
    "loongarch64": {
        "containers": ["elf"],
        "native_container": "elf",
        "elf": {
            "class": "ELF64",
            "endianness": "little",
            "machine": "EM_LOONGARCH",
            "e_flags_note": "EF_LOONGARCH_ABI (LP64D double-float ABI by default)",
        },
        "sections": _ELF_SECTIONS,
        "special_sections": {},
        "relocations": [
            "R_LARCH_PCALA_HI20 + R_LARCH_PCALA_LO12 (paired PC-relative page access)",
            "R_LARCH_GOT_PC_HI20 + R_LARCH_GOT_PC_LO12 (GOT access)",
            "R_LARCH_B16 / R_LARCH_B21 / R_LARCH_B26 (branch ranges 128K/4M/128M)",
            "R_LARCH_SOP_PUSH_PCREL / R_LARCH_SOP_* (stack-op relocations)",
            "R_LARCH_64 / R_LARCH_32",
        ],
        "pic_strategy": (
            "PCALA_HI20+LO12 pairs address globals PC-relative; externals "
            "go through GOT_PC pairs with a PCADDI base"
        ),
        "quirks": [
            "paired PC-relative relocations like RISC-V but with page-granularity PCALA and explicit SOP stack-op relocations",
            "three branch ranges (B16/B21/B26) mean branch relaxation has two escalation points",
        ],
    },
    "loongarch32": {
        "containers": ["elf"],
        "native_container": "elf",
        "elf": {
            "class": "ELF32",
            "endianness": "little",
            "machine": "EM_LOONGARCH",
            "e_flags_note": "EF_LOONGARCH_ABI (ILP32 variants)",
        },
        "sections": _ELF_SECTIONS,
        "special_sections": {},
        "relocations": [
            "R_LARCH_PCALA_HI20 + R_LARCH_PCALA_LO12",
            "R_LARCH_32 / R_LARCH_32_PCREL",
            "R_LARCH_GOT_PC_HI20 + R_LARCH_GOT_PC_LO12",
        ],
        "pic_strategy": "same PCALA pairs as loongarch64 within the 32-bit address space",
        "quirks": [
            "32-bit builds are rare (LP64D dominates); relocation set is the 64-bit set minus 64-bit widths",
        ],
    },
    "tricore": {
        "containers": ["elf"],
        "native_container": "elf",
        "elf": {
            "class": "ELF32",
            "endianness": "little",
            "machine": "EM_TRICORE",
            "e_flags_note": "EF_TRICORE identifies core (TC1xx/TC2xx/TC3xx)",
        },
        "sections": _ELF_SECTIONS,
        "special_sections": {
            ".tricate": "TriCore-specific linker records (A11 save/restore conventions)",
            ".sdata2": "small const data accessed via the A8 data pointer",
        },
        "relocations": [
            "R_TRICORE_32HI / R_TRICORE_32 (absolute data)",
            "R_TRICORE_CPU_REL (relative call via CALLA)",
            "R_TRICORE_SDAOLUT (small-data-area addressing)",
        ],
        "pic_strategy": (
            "bare-metal only; the toolchain uses small data areas anchored "
            "in A8/A9 and absolute CALLA for code, fixed at link time"
        ),
        "quirks": [
            "TriCore ELF relocations are toolchain-specific (GCC/Tasking variants disagree on numbering)",
            "upper context (saved in .tricate-adjacent frames) means stack layout metadata travels with sections",
        ],
    },
    "spirv": {
        "containers": ["spv", "elf"],
        "native_container": "spv",
        "spv": {
            "magic": "0x07230203",
            "header": "magic, version, generator, bound, schema followed by 32-bit instruction words",
            "endianness": "little by canonical toolchain convention",
        },
        "elf": {"note": "used only by embedding toolchains; native exchange format is .spv"},
        "sections": (),
        "special_sections": {
            "OpEntryPoint": "entry point records for shader or OpenCL kernel functions",
            "OpDecorate": "descriptor set, binding, location, built-in, and layout metadata",
            "OpExecutionMode": "workgroup size and execution behavior metadata",
        },
        "relocations": [
            "OpName / OpMemberName debug names are id-bound, not address relocations",
            "OpDecorate LinkageAttributes names unresolved import/export ids",
            "link-time id remapping updates all operand ids after module merge",
        ],
        "pic_strategy": (
            "SPIR-V is id-based and loaded as a logical module; code has no "
            "absolute code addresses, and linking remaps ids rather than patching bytes"
        ),
        "quirks": [
            "the module header bound must exceed every result id after linking",
            "literal strings are packed as nul-terminated 32-bit words",
            "capability, extension, memory-model, and entry-point instructions must precede function bodies",
        ],
    },
    "directx": {
        "containers": ["dxil", "dxbc"],
        "native_container": "dxil",
        "dxil": {
            "container": "DXBC fourcc with DXIL part carrying LLVM bitcode",
            "validator": "DXIL validator/version metadata is part of the load contract",
            "endianness": "little",
        },
        "sections": (),
        "special_sections": {
            "DXIL": "LLVM bitcode payload for Shader Model 6 programs",
            "SFI0/ISG1/OSG1": "shader feature and input/output signature records",
            "RTS0": "root-signature record for resource binding layout",
        },
        "relocations": [
            "resource handles are bound through register/space metadata",
            "entry linkage is by named shader function and signature records",
            "library exports are resolved through DXIL module metadata",
        ],
        "pic_strategy": (
            "DXIL is shipped as a validated bitcode module inside a DX container; "
            "resources are resolved by binding metadata, not machine-code relocations"
        ),
        "quirks": [
            "target profile and validator version constrain the legal opcode set",
            "root-signature and signature records must agree with resource and semantic metadata",
            "wave-size assumptions must be encoded as metadata or kept dynamically legal",
        ],
    },
    "amdgpu": {
        "containers": ["elf", "hsaco"],
        "native_container": "elf",
        "elf": {
            "class": "ELF64",
            "endianness": "little",
            "machine": "EM_AMDGPU",
            "e_flags_note": "EF_AMDGPU_MACH selects the GFX processor family",
        },
        "sections": _ELF_SECTIONS + (".note", ".note.GNU-stack", ".rela.text", ".rodata"),
        "special_sections": {
            ".note": "AMDGPU/HSA code-object notes and metadata",
            ".rodata": "kernel descriptors and runtime metadata records",
            ".rela.text": "ELF64 RELA relocations for code and descriptor references",
        },
        "relocations": [
            "R_AMDGPU_ABS32 / R_AMDGPU_ABS64 (absolute symbol references)",
            "R_AMDGPU_REL32 / R_AMDGPU_REL64 (PC-relative references)",
            "R_AMDGPU_GOTPCREL / R_AMDGPU_GOTPCREL32_LO/HI",
            "R_AMDGPU_REL32_LO / R_AMDGPU_REL32_HI",
        ],
        "pic_strategy": (
            "HSA code objects use ELF64 metadata and relocations; kernel "
            "descriptors in rodata carry kernarg, sgpr/vgpr, and LDS usage"
        ),
        "quirks": [
            "wave32 and wave64 alter exec-mask semantics and register pressure",
            "kernarg segment pointers and queue pointers are preloaded SGPR pairs",
            "s_waitcnt placement is required for VMEM/DS/LDS ordering",
        ],
    },
    "nvptx": {
        "containers": ["ptx", "cubin", "fatbin"],
        "native_container": "ptx",
        "ptx": {
            "format": "textual PTX module with .version, .target, .address_size, and entry directives",
            "assembler": "ptxas lowers PTX to cubin/SASS for a specific sm target",
        },
        "sections": (),
        "special_sections": {
            ".entry": "kernel entry declaration and parameter layout",
            ".visible .func": "device function declaration",
            ".shared/.const/.global": "state-space allocations emitted as PTX directives",
        },
        "relocations": [
            "external function and global references are resolved by ptxas or the CUDA driver linker",
            "state-space symbols are named PTX operands rather than ELF section offsets",
            "fatbin packaging records architecture-specific cubin/PTX images",
        ],
        "pic_strategy": (
            "PTX is virtual and symbol-based; ptxas/driver linking chooses final "
            "SASS addresses for the selected sm architecture"
        ),
        "quirks": [
            "address-space casts must preserve global/shared/local/const provenance",
            "bar.sync and membar scopes have block/device/system visibility constraints",
            "warp-size-sensitive code must use lane masks and predication explicitly",
        ],
    },
    "wasm": {
        "containers": ["wasm"],
        "native_container": "wasm",
        "wasm": {
            "magic": r"\0asm version 1",
            "sections": [
                "type", "import", "function", "table", "memory", "global",
                "export", "start", "element", "code", "data", "datacount",
            ],
            "encoding": "LEB128 lengths, section ids one byte, order fixed except custom sections",
        },
        "sections": (),
        "special_sections": {
            "custom sections": "name (function names), reloc, linking, producers — the object-file layer",
        },
        "relocations": [
            "R_WASM_FUNCTION_INDEX_LEB (function table indices)",
            "R_WASM_TABLE_INDEX_SLEB / R_WASM_TABLE_INDEX_I32 (indirect calls)",
            "R_WASM_MEMORY_ADDR_LEB / R_WASM_MEMORY_ADDR_SLEB (data addresses)",
            "R_WASM_GLOBAL_INDEX_LEB / R_WASM_TYPE_INDEX_LEB",
            "R_WASM_FUNCTION_OFFSET_I32 / R_WASM_SECTION_OFFSET_I32 (debug info)",
        ],
        "pic_strategy": (
            "code is inherently position-independent; linking is done in "
            "wasm-ld by resolving import/export indices, then the module is "
            "a single load unit"
        ),
        "quirks": [
            "not ELF — a wasm .o is a module with linking/reloc custom sections; wasm-ld merges them into a final module",
            "indices not addresses: everything is a table/memory/global index encoded LEB128",
            "relocatable objects carry a 'linking' custom section with symbol table and init segments",
        ],
    },
    "s390x": {
        "containers": ["elf"],
        "native_container": "elf",
        "elf": {
            "class": "ELF64",
            "endianness": "big",
            "machine": "EM_S390",
            "e_flags_note": "ELFOSABI_NONE; the high GPR bit is carried in st_other for XPLINK",
        },
        "sections": _ELF_SECTIONS + (".eh_frame",),
        "special_sections": {
            ".eh_frame": "DWARF call-frame information for unwinding",
            ".got": "global offset table reached via larl/GOT12 indirection",
        },
        "relocations": [
            "R_390_12 / R_390_16 / R_390_32 / R_390_64 (absolute, signed/unsigned)",
            "R_390_PC16 / R_390_PC32 / R_390_PC64 / R_390_PC32DBL (PC-relative)",
            "R_390_PLT32 / R_390_PLT64 / R_390_PLT16DBL (PLT calls)",
            "R_390_GOT12 / R_390_GOT16 / R_390_GOT32 / R_390_GOT64 (GOT)",
        ],
        "pic_strategy": (
            "larl materializes a 32-bit PC-relative displacement for locals; "
            "externals go through GOTENT entries loaded with LGF/LG and calls use brasl/BASR via PLT32"
        ),
        "quirks": [
            "instructions are 2/4/6 bytes with 2-byte minimum alignment",
            "r0 cannot be used as a base/index register; r15 is the stack pointer",
            "big-endian ELF64; RIL/RXY long-displacement forms extend addressing reach",
        ],
    },
    "m68k": {
        "containers": ["elf", "a.out"],
        "native_container": "elf",
        "elf": {
            "class": "ELF32",
            "endianness": "big",
            "machine": "EM_68K",
            "e_flags_note": "EF_M68K_CPU32 / EF_M68K_M68000 select the 68000/ColdFire ISA variant",
        },
        "sections": _ELF_SECTIONS,
        "special_sections": {},
        "relocations": [
            "R_68K_8 / R_68K_16 / R_68K_32 (absolute)",
            "R_68K_PC8 / R_68K_PC16 / R_68K_PC32 (PC-relative)",
            "R_68K_GOT8 / R_68K_GOT16 / R_68K_GOT32 (GOT)",
            "R_68K_PLT8 / R_68K_PLT16 / R_68K_PLT32 (PLT)",
        ],
        "pic_strategy": (
            "PC-relative effective addresses make code position-independent; "
            "externals go through GOT16/GOT32 indirection anchored in a5 (the pic register)"
        ),
        "quirks": [
            "variable-length instructions (2-10 bytes) mean fixup width varies with the effective address",
            "big-endian byte order with extension words following the opcode word",
            "a5 is conventionally the base/pic register and a6 the frame pointer",
        ],
    },
    "hexagon": {
        "containers": ["elf"],
        "native_container": "elf",
        "elf": {
            "class": "ELF32",
            "endianness": "little",
            "machine": "EM_HEXAGON",
            "e_flags_note": "EF_HEXAGON_MACH selects V60/V62/V65/V66/V67/V68/V69/V73",
        },
        "sections": _ELF_SECTIONS + (".rodata",),
        "special_sections": {
            ".rodata": "constant pool, constant islands, and HVX constant tables",
        },
        "relocations": [
            "R_HEX_8 / R_HEX_16 / R_HEX_32 / R_HEX_32_PCREL (absolute/PC-relative)",
            "R_HEX_6_PCREL_X / R_HEX_6_X / R_HEX_11_X / R_HEX_12_X / R_HEX_16_X (signed/unsigned immediate)",
            "R_HEX_GOT_11_X / R_HEX_GOT_16_X / R_HEX_GOT_32 (GOT)",
            "R_HEX_B22_PCREL / R_HEX_B9_PCREL / R_HEX_PLT_B22_PCREL (branches/calls)",
        ],
        "pic_strategy": (
            "PC-relative branch and call forms plus GOT indirection through gp; "
            "out-of-range immediates are reached via constant islands in .rodata"
        ),
        "quirks": [
            "32-bit words grouped into VLIW packets with end-of-loop/end-of-packet bits",
            "duplex and compound sub-instructions pack two operations into one word",
            "constant-island placement is required for immediates beyond the encoding range",
        ],
    },
}


# Fact-checked producer/consumer tooling per target.  These fields answer the
# "which tools consume this object and what do they emit" question the
# binformat kernels expose through ``describe_format``.
_BINFORMAT_ENRICHMENT: dict[str, dict[str, Any]] = {
    "aarch64": {"toolchain": "aarch64-linux-gnu-gcc / clang", "linker": "ld.lld / ld.gold", "object_suffix": ".o"},
    "amd64": {"toolchain": "x86_64-linux-gnu-gcc / clang", "linker": "ld.lld / mold / ld.gold", "object_suffix": ".o"},
    "x86": {"toolchain": "i686-linux-gnu-gcc / clang", "linker": "ld / ld.lld", "object_suffix": ".o"},
    "arm32": {"toolchain": "arm-none-eabi-gcc / clang", "linker": "arm-none-eabi-ld / ld.lld", "object_suffix": ".o"},
    "avr": {"toolchain": "avr-gcc / clang -target avr", "linker": "avr-ld", "object_suffix": ".o"},
    "bpf": {"toolchain": "clang -target bpf", "linker": "bpftool / libbpf loader", "object_suffix": ".o"},
    "mips64": {"toolchain": "mips64-linux-gnuabi64-gcc / clang", "linker": "ld / ld.lld", "object_suffix": ".o"},
    "mips32": {"toolchain": "mipsel-linux-gnu-gcc / clang", "linker": "ld / ld.lld", "object_suffix": ".o"},
    "ppc64": {"toolchain": "powerpc64le-linux-gnu-gcc / clang", "linker": "ld / ld.lld", "object_suffix": ".o"},
    "ppc32": {"toolchain": "powerpc-linux-gnu-gcc / clang", "linker": "ld / ld.lld", "object_suffix": ".o"},
    "riscv64": {"toolchain": "riscv64-linux-gnu-gcc / clang", "linker": "ld.lld / ld", "object_suffix": ".o"},
    "riscv32": {"toolchain": "riscv32-unknown-elf-gcc / clang", "linker": "ld.lld / ld", "object_suffix": ".o"},
    "sparc64": {"toolchain": "sparc64-linux-gnu-gcc / clang", "linker": "ld / ld.lld", "object_suffix": ".o"},
    "loongarch64": {"toolchain": "loongarch64-linux-gnu-gcc / clang", "linker": "ld / ld.lld", "object_suffix": ".o"},
    "loongarch32": {"toolchain": "loongarch32-linux-gnu-gcc / clang", "linker": "ld / ld.lld", "object_suffix": ".o"},
    "tricore": {"toolchain": "tricore-elf-gcc (HighTec / Tasking)", "linker": "tricore-elf-ld", "object_suffix": ".o"},
    "spirv": {"toolchain": "spirv-as / glslangValidator / clang -target spirv", "linker": "spirv-link", "object_suffix": ".spv"},
    "directx": {"toolchain": "dxc", "linker": "dxc / DXIL validator", "object_suffix": ".dxil"},
    "amdgpu": {"toolchain": "clang -target amdgcn-amd-amdhsa", "linker": "ld.lld (HSA code object)", "object_suffix": ".hsaco"},
    "nvptx": {"toolchain": "clang -target nvptx64", "linker": "ptxas / nvlink", "object_suffix": ".ptx"},
    "wasm": {"toolchain": "clang --target=wasm32", "linker": "wasm-ld", "object_suffix": ".wasm"},
    "s390x": {"toolchain": "s390x-linux-gnu-gcc / clang -target systemz", "linker": "ld / ld.lld", "object_suffix": ".o"},
    "m68k": {"toolchain": "m68k-linux-gnu-gcc / clang -target m68k", "linker": "ld / ld.lld", "object_suffix": ".o"},
    "hexagon": {"toolchain": "hexagon-unknown-linux-gcc / clang -target hexagon", "linker": "hexagon-link / ld.lld", "object_suffix": ".o"},
}


def _apply_binformat_enrichment() -> None:
    for name, extra in _BINFORMAT_ENRICHMENT.items():
        spec = BINFORMAT_SPECS.get(name)
        if spec is None:
            continue
        for key, value in extra.items():
            spec.setdefault(key, value)


_apply_binformat_enrichment()


def validate_binformat_spec(name: str, spec: Any) -> None:
    """Validate the fields the binformat kernels consume."""
    if not isinstance(spec, dict):
        raise TypeError(f"{name}: binformat descriptor must be a mapping")
    for field in ("containers", "native_container", "sections", "relocations", "pic_strategy", "quirks"):
        if field not in spec:
            raise ValueError(f"{name}: binformat descriptor is missing {field!r}")
    containers = spec["containers"]
    if not isinstance(containers, (list, tuple)) or not containers:
        raise ValueError(f"{name}: containers must be a non-empty sequence")
    if spec["native_container"] not in containers:
        raise ValueError(f"{name}: native_container {spec['native_container']!r} is not in containers")
    if not isinstance(spec["sections"], (list, tuple)):
        raise ValueError(f"{name}: sections must be a sequence")
    if not isinstance(spec["relocations"], (list, tuple)):
        raise ValueError(f"{name}: relocations must be a sequence")
    if not isinstance(spec["pic_strategy"], str):
        raise ValueError(f"{name}: pic_strategy must be a string")
    if not isinstance(spec["quirks"], (list, tuple)):
        raise ValueError(f"{name}: quirks must be a sequence")


for _name, _spec in BINFORMAT_SPECS.items():
    validate_binformat_spec(_name, _spec)


def get_binformat_spec(arch: str) -> dict[str, Any]:
    """Return a defensive copy of the object-format description for ``arch``."""
    key = arch.lower().replace("-", "").replace("_", "")
    if key not in BINFORMAT_SPECS:
        raise KeyError(f"unknown binformat target: {arch}")
    return deepcopy(BINFORMAT_SPECS[key])


__all__ = [
    "BINFORMAT_SPECS",
    "get_binformat_spec",
    "validate_binformat_spec",
]
