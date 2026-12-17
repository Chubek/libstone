// Native snapshot of _binformat_facts.py, including toolchain enrichment.
// Kept in architecture order for BFD target enumeration.
{
    auto spec = object();
    put(spec.get(), "containers", strings({"elf", "pe", "mach-o"}));
    put(spec.get(), "native_container", string("elf"));
    put(spec.get(), "elf", string_fields({
        {"class", "ELF64"},
        {"endianness", "little"},
        {"machine", "EM_AARCH64"},
        {"e_flags_note", "EF_AARCH64_MASKARGS / LE_BE bits select endianness"},
    }));
    put(spec.get(), "pe", string_fields({
        {"machine", "IMAGE_FILE_MACHINE_ARM64"},
        {"format", "PE32+ (arm64-win)"},
    }));
    put(spec.get(), "mach_o", string_fields({
        {"cpu_type", "CPU_TYPE_ARM64"},
        {"format", "MH_OBJECT arm64"},
    }));
    put(spec.get(), "sections", strings({".text", ".rodata", ".data", ".bss", ".eh_frame"}));
    put(spec.get(), "special_sections", string_fields({
        {".eh_frame", "call-frame information for stack unwinding"},
        {".ARM.attributes", "build attributes recording ISA extensions in use"},
    }));
    put(spec.get(), "relocations", strings({
        "R_AARCH64_ADR_PREL_PG_HI21 (PC-relative page for ADRP)",
        "R_AARCH64_ADD_ABS_LO12_NC (low 12 bits for ADD)",
        "R_AARCH64_CALL26 / R_AARCH64_JUMP26 (BL/B range +/-128 MiB)",
        "R_AARCH64_ADR_PREL_LO19 (cond-branch range +/-1 MiB)",
        "R_AARCH64_ABS64 / R_AARCH64_PREL32/64",
    }));
    put(spec.get(), "pic_strategy", string("materialize globals with ADRP+ADD pairs against the GOT (R_AARCH64_ADR_GOT_PAGE + R_AARCH64_LD64_GOT_LO12_NC); calls use BL with PLT stubs and range-extension thunks"));
    put(spec.get(), "quirks", strings({
        "BL/B have +/-128 MiB range; linker may insert branch-range thunks",
        "load/store unsigned-immediate offsets are 12-bit scaled; address materialization is two-instruction ADRP+ADD",
        "Windows on ARM64 uses PE32+ with CFG and unwind via .pdata/.xdata",
    }));
    put(spec.get(), "toolchain", string("aarch64-linux-gnu-gcc / clang"));
    put(spec.get(), "linker", string("ld.lld / ld.gold"));
    put(spec.get(), "object_suffix", string(".o"));
    put(formats.get(), "aarch64", std::move(spec));
}
{
    auto spec = object();
    put(spec.get(), "containers", strings({"elf", "pe", "mach-o"}));
    put(spec.get(), "native_container", string("elf"));
    put(spec.get(), "elf", string_fields({
        {"class", "ELF64"},
        {"endianness", "little"},
        {"machine", "EM_X86_64"},
        {"e_flags_note", "none defined for x86-64"},
    }));
    put(spec.get(), "pe", string_fields({
        {"machine", "IMAGE_FILE_MACHINE_AMD64"},
        {"format", "PE32+ (win64)"},
    }));
    put(spec.get(), "mach_o", string_fields({
        {"cpu_type", "CPU_TYPE_X86_64"},
        {"format", "MH_OBJECT x86_64"},
    }));
    put(spec.get(), "sections", strings({".text", ".rodata", ".data", ".bss", ".eh_frame"}));
    put(spec.get(), "special_sections", string_fields({
        {".eh_frame", "call-frame information"},
        {".note.gnu.property", "CET/IBT feature flags"},
    }));
    put(spec.get(), "relocations", strings({
        "R_X86_64_PC32 (disp32, signed 32-bit PC-relative)",
        "R_X86_64_PLT32 (call through PLT)",
        "R_X86_64_REX_GOTPCRELX / R_X86_64_GOTPCRELX (RIP-relative GOT access, relaxable)",
        "R_X86_64_64 / R_X86_64_32 / R_X86_64_32S",
    }));
    put(spec.get(), "pic_strategy", string("RIP-relative addressing makes code position-independent for free; only GOT indirections (REX_GOTPCRELX) and PLT calls need relocations"));
    put(spec.get(), "quirks", strings({
        "GOTPCRELX relocations are linker-relaxable to LEA when the symbol is local",
        "R_X86_64_32/32S truncate and fail for objects above 2/4 GiB",
        "Windows x64 uses PE32+ with unwind via .pdata/.xdata and no red zone in kernel mode",
    }));
    put(spec.get(), "toolchain", string("x86_64-linux-gnu-gcc / clang"));
    put(spec.get(), "linker", string("ld.lld / mold / ld.gold"));
    put(spec.get(), "object_suffix", string(".o"));
    put(formats.get(), "amd64", std::move(spec));
}
{
    auto spec = object();
    put(spec.get(), "containers", strings({"elf", "hsaco"}));
    put(spec.get(), "native_container", string("elf"));
    put(spec.get(), "elf", string_fields({
        {"class", "ELF64"},
        {"endianness", "little"},
        {"machine", "EM_AMDGPU"},
        {"e_flags_note", "EF_AMDGPU_MACH selects the GFX processor family"},
    }));
    put(spec.get(), "sections", strings({
        ".text",
        ".rodata",
        ".data",
        ".bss",
        ".note",
        ".note.GNU-stack",
        ".rela.text",
        ".rodata",
    }));
    put(spec.get(), "special_sections", string_fields({
        {".note", "AMDGPU/HSA code-object notes and metadata"},
        {".rodata", "kernel descriptors and runtime metadata records"},
        {".rela.text", "ELF64 RELA relocations for code and descriptor references"},
    }));
    put(spec.get(), "relocations", strings({
        "R_AMDGPU_ABS32 / R_AMDGPU_ABS64 (absolute symbol references)",
        "R_AMDGPU_REL32 / R_AMDGPU_REL64 (PC-relative references)",
        "R_AMDGPU_GOTPCREL / R_AMDGPU_GOTPCREL32_LO/HI",
        "R_AMDGPU_REL32_LO / R_AMDGPU_REL32_HI",
    }));
    put(spec.get(), "pic_strategy", string("HSA code objects use ELF64 metadata and relocations; kernel descriptors in rodata carry kernarg, sgpr/vgpr, and LDS usage"));
    put(spec.get(), "quirks", strings({
        "wave32 and wave64 alter exec-mask semantics and register pressure",
        "kernarg segment pointers and queue pointers are preloaded SGPR pairs",
        "s_waitcnt placement is required for VMEM/DS/LDS ordering",
    }));
    put(spec.get(), "toolchain", string("clang -target amdgcn-amd-amdhsa"));
    put(spec.get(), "linker", string("ld.lld (HSA code object)"));
    put(spec.get(), "object_suffix", string(".hsaco"));
    put(formats.get(), "amdgpu", std::move(spec));
}
{
    auto spec = object();
    put(spec.get(), "containers", strings({"elf", "pe", "mach-o"}));
    put(spec.get(), "native_container", string("elf"));
    put(spec.get(), "elf", string_fields({
        {"class", "ELF32"},
        {"endianness", "bi (EF_ARM_BE8 selects big-endian instructions)"},
        {"machine", "EM_ARM"},
        {"e_flags_note", "EF_ARM_EABI_VER5, ABI-floating-point, ABI Hard/Soft floats"},
    }));
    put(spec.get(), "pe", string_fields({
        {"machine", "IMAGE_FILE_MACHINE_ARMNT"},
        {"format", "PE32 thumb2-only (winrt)"},
    }));
    put(spec.get(), "mach_o", string_fields({
        {"cpu_type", "CPU_TYPE_ARM"},
        {"format", "MH_OBJECT arm"},
    }));
    put(spec.get(), "sections", strings({
        ".text",
        ".rodata",
        ".data",
        ".bss",
        ".ARM.exidx",
        ".ARM.attributes",
    }));
    put(spec.get(), "special_sections", string_fields({
        {".ARM.exidx", "exception index tables (two-entry pairs per function) — gets relocations"},
        {".ARM.extab", "exception tables for functions needing full unwind data"},
        {".ARM.attributes", "build attributes: ISA version, FP ABI, Arch profile"},
    }));
    put(spec.get(), "relocations", strings({
        "R_ARM_CALL / R_ARM_JUMP24 (BL/B, with Thumb interworking via bit0)",
        "R_ARM_MOVW_ABS_NC / R_ARM_MOVT_ABS (16/16 immediate split)",
        "R_ARM_ABS32 / R_ARM_REL32 / R_ARM_PREL31 (in .ARM.exidx)",
        "R_ARM_THM_CALL / R_ARM_THM_JUMP24 (Thumb BL/B.W)",
        "R_ARM_GOT_BREL / R_ARM_TARGET1",
    }));
    put(spec.get(), "pic_strategy", string("MOVW/MOVT pairs or literal pools for address materialization; PIC uses GOT-relative literal pool entries (R_ARM_LDR_PC_G0)"));
    put(spec.get(), "quirks", strings({
        "Thumb bit: relocation addends force symbol|1 when the target is Thumb code",
        "literal pools live in .text and need 4-byte alignment and PC-relative loads",
        "ARM/Thumb interworking is encoded in relocations, not instructions",
    }));
    put(spec.get(), "toolchain", string("arm-none-eabi-gcc / clang"));
    put(spec.get(), "linker", string("arm-none-eabi-ld / ld.lld"));
    put(spec.get(), "object_suffix", string(".o"));
    put(formats.get(), "arm32", std::move(spec));
}
{
    auto spec = object();
    put(spec.get(), "containers", strings({"elf"}));
    put(spec.get(), "native_container", string("elf"));
    put(spec.get(), "elf", string_fields({
        {"class", "ELF32"},
        {"endianness", "little"},
        {"machine", "EM_AVR"},
        {"e_flags_note", "EF_AVR_MACH encodes the exact MCU (e.g. avr5)"},
    }));
    put(spec.get(), "sections", strings({".text", ".data", ".bss", ".eeprom", ".noinit"}));
    put(spec.get(), "special_sections", string_fields({
        {".data", "copied from flash to SRAM at startup by the crt"},
        {".eeprom", "placed in EEPROM address space, not SRAM"},
        {".noinit", "SRAM data not cleared at startup"},
    }));
    put(spec.get(), "relocations", strings({
        "R_AVR_CALL (word-wide address pair, +/-4 MiB flash parts)",
        "R_AVR_16 (data/EEPROM address)",
        "R_AVR_16_PM (word address of code, flash_size/2)",
        "R_AVR_LO8_LDI / R_AVR_HI8_LDI / R_AVR_HH8_LDI (split 24-bit flash addresses)",
        "R_AVR_LO8_LDI_GS / R_AVR_7_PCREL",
    }));
    put(spec.get(), "pic_strategy", string("no PIC — code lives in Harvard-architecture flash at fixed addresses chosen at link time; LDI relocation splits flash addresses into 8-bit immediates"));
    put(spec.get(), "quirks", strings({
        "Harvard architecture: data (SRAM) and code (flash) addresses need different relocation widths",
        "flash addresses are byte addresses in ELF but word addresses in LPM/JMP instructions",
        "small parts (<=8 KiB) need RJMP/RCALL wrapping for far calls",
    }));
    put(spec.get(), "toolchain", string("avr-gcc / clang -target avr"));
    put(spec.get(), "linker", string("avr-ld"));
    put(spec.get(), "object_suffix", string(".o"));
    put(formats.get(), "avr", std::move(spec));
}
{
    auto spec = object();
    put(spec.get(), "containers", strings({"elf"}));
    put(spec.get(), "native_container", string("elf"));
    put(spec.get(), "elf", string_fields({
        {"class", "ELF64"},
        {"endianness", "target endianness (bpfel/bfeb)"},
        {"machine", "EM_BPF"},
        {"e_flags_note", "endianness only; the verifier rejects other mismatch"},
    }));
    put(spec.get(), "sections", strings({".text", ".data", ".rodata", ".maps", ".BTF"}));
    put(spec.get(), "special_sections", string_fields({
        {".maps", "BPF map definitions consumed by the loader, not linked data"},
        {".BTF", "BPF Type Format — debug/CO-RE type information"},
        {".BTF.ext", "line and function info (per-instruction source mapping)"},
    }));
    put(spec.get(), "relocations", strings({
        "R_BPF_64_64 (full 64-bit absolute, used for ld_imm64 pseudo-instructions)",
        "R_BPF_64_32 (relative to section start, map references)",
        "R_BPF_64_ABS64 / R_BPF_64_ABS32 (legacy)",
    }));
    put(spec.get(), "pic_strategy", string("all code is position-independent by construction; references to maps and functions go through ld_imm64 pseudo-instructions the loader rewrites with file descriptors"));
    put(spec.get(), "quirks", strings({
        "the loader (libbpf) interprets sections — it is not a linker; unresolved symbols stay as pseudo-ld_imm64",
        "CO-RE relocations (.BTF-based) patch field offsets at load time, not link time",
        "instructions are fixed 8 bytes; ld_imm64 occupies two slots",
    }));
    put(spec.get(), "toolchain", string("clang -target bpf"));
    put(spec.get(), "linker", string("bpftool / libbpf loader"));
    put(spec.get(), "object_suffix", string(".o"));
    put(formats.get(), "bpf", std::move(spec));
}
{
    auto spec = object();
    put(spec.get(), "containers", strings({"dxil", "dxbc"}));
    put(spec.get(), "native_container", string("dxil"));
    put(spec.get(), "dxil", string_fields({
        {"container", "DXBC fourcc with DXIL part carrying LLVM bitcode"},
        {"validator", "DXIL validator/version metadata is part of the load contract"},
        {"endianness", "little"},
    }));
    put(spec.get(), "sections", strings({}));
    put(spec.get(), "special_sections", string_fields({
        {"DXIL", "LLVM bitcode payload for Shader Model 6 programs"},
        {"SFI0/ISG1/OSG1", "shader feature and input/output signature records"},
        {"RTS0", "root-signature record for resource binding layout"},
    }));
    put(spec.get(), "relocations", strings({
        "resource handles are bound through register/space metadata",
        "entry linkage is by named shader function and signature records",
        "library exports are resolved through DXIL module metadata",
    }));
    put(spec.get(), "pic_strategy", string("DXIL is shipped as a validated bitcode module inside a DX container; resources are resolved by binding metadata, not machine-code relocations"));
    put(spec.get(), "quirks", strings({
        "target profile and validator version constrain the legal opcode set",
        "root-signature and signature records must agree with resource and semantic metadata",
        "wave-size assumptions must be encoded as metadata or kept dynamically legal",
    }));
    put(spec.get(), "toolchain", string("dxc"));
    put(spec.get(), "linker", string("dxc / DXIL validator"));
    put(spec.get(), "object_suffix", string(".dxil"));
    put(formats.get(), "directx", std::move(spec));
}
{
    auto spec = object();
    put(spec.get(), "containers", strings({"elf"}));
    put(spec.get(), "native_container", string("elf"));
    put(spec.get(), "elf", string_fields({
        {"class", "ELF32"},
        {"endianness", "little"},
        {"machine", "EM_HEXAGON"},
        {"e_flags_note", "EF_HEXAGON_MACH selects V60/V62/V65/V66/V67/V68/V69/V73"},
    }));
    put(spec.get(), "sections", strings({".text", ".rodata", ".data", ".bss", ".rodata"}));
    put(spec.get(), "special_sections", string_fields({
        {".rodata", "constant pool, constant islands, and HVX constant tables"},
    }));
    put(spec.get(), "relocations", strings({
        "R_HEX_8 / R_HEX_16 / R_HEX_32 / R_HEX_32_PCREL (absolute/PC-relative)",
        "R_HEX_6_PCREL_X / R_HEX_6_X / R_HEX_11_X / R_HEX_12_X / R_HEX_16_X (signed/unsigned immediate)",
        "R_HEX_GOT_11_X / R_HEX_GOT_16_X / R_HEX_GOT_32 (GOT)",
        "R_HEX_B22_PCREL / R_HEX_B9_PCREL / R_HEX_PLT_B22_PCREL (branches/calls)",
    }));
    put(spec.get(), "pic_strategy", string("PC-relative branch and call forms plus GOT indirection through gp; out-of-range immediates are reached via constant islands in .rodata"));
    put(spec.get(), "quirks", strings({
        "32-bit words grouped into VLIW packets with end-of-loop/end-of-packet bits",
        "duplex and compound sub-instructions pack two operations into one word",
        "constant-island placement is required for immediates beyond the encoding range",
    }));
    put(spec.get(), "toolchain", string("hexagon-unknown-linux-gcc / clang -target hexagon"));
    put(spec.get(), "linker", string("hexagon-link / ld.lld"));
    put(spec.get(), "object_suffix", string(".o"));
    put(formats.get(), "hexagon", std::move(spec));
}
{
    auto spec = object();
    put(spec.get(), "containers", strings({"elf"}));
    put(spec.get(), "native_container", string("elf"));
    put(spec.get(), "elf", string_fields({
        {"class", "ELF32"},
        {"endianness", "little"},
        {"machine", "EM_LOONGARCH"},
        {"e_flags_note", "EF_LOONGARCH_ABI (ILP32 variants)"},
    }));
    put(spec.get(), "sections", strings({".text", ".rodata", ".data", ".bss"}));
    put(spec.get(), "special_sections", string_fields({
    }));
    put(spec.get(), "relocations", strings({
        "R_LARCH_PCALA_HI20 + R_LARCH_PCALA_LO12",
        "R_LARCH_32 / R_LARCH_32_PCREL",
        "R_LARCH_GOT_PC_HI20 + R_LARCH_GOT_PC_LO12",
    }));
    put(spec.get(), "pic_strategy", string("same PCALA pairs as loongarch64 within the 32-bit address space"));
    put(spec.get(), "quirks", strings({
        "32-bit builds are rare (LP64D dominates); relocation set is the 64-bit set minus 64-bit widths",
    }));
    put(spec.get(), "toolchain", string("loongarch32-linux-gnu-gcc / clang"));
    put(spec.get(), "linker", string("ld / ld.lld"));
    put(spec.get(), "object_suffix", string(".o"));
    put(formats.get(), "loongarch32", std::move(spec));
}
{
    auto spec = object();
    put(spec.get(), "containers", strings({"elf"}));
    put(spec.get(), "native_container", string("elf"));
    put(spec.get(), "elf", string_fields({
        {"class", "ELF64"},
        {"endianness", "little"},
        {"machine", "EM_LOONGARCH"},
        {"e_flags_note", "EF_LOONGARCH_ABI (LP64D double-float ABI by default)"},
    }));
    put(spec.get(), "sections", strings({".text", ".rodata", ".data", ".bss"}));
    put(spec.get(), "special_sections", string_fields({
    }));
    put(spec.get(), "relocations", strings({
        "R_LARCH_PCALA_HI20 + R_LARCH_PCALA_LO12 (paired PC-relative page access)",
        "R_LARCH_GOT_PC_HI20 + R_LARCH_GOT_PC_LO12 (GOT access)",
        "R_LARCH_B16 / R_LARCH_B21 / R_LARCH_B26 (branch ranges 128K/4M/128M)",
        "R_LARCH_SOP_PUSH_PCREL / R_LARCH_SOP_* (stack-op relocations)",
        "R_LARCH_64 / R_LARCH_32",
    }));
    put(spec.get(), "pic_strategy", string("PCALA_HI20+LO12 pairs address globals PC-relative; externals go through GOT_PC pairs with a PCADDI base"));
    put(spec.get(), "quirks", strings({
        "paired PC-relative relocations like RISC-V but with page-granularity PCALA and explicit SOP stack-op relocations",
        "three branch ranges (B16/B21/B26) mean branch relaxation has two escalation points",
    }));
    put(spec.get(), "toolchain", string("loongarch64-linux-gnu-gcc / clang"));
    put(spec.get(), "linker", string("ld / ld.lld"));
    put(spec.get(), "object_suffix", string(".o"));
    put(formats.get(), "loongarch64", std::move(spec));
}
{
    auto spec = object();
    put(spec.get(), "containers", strings({"elf", "a.out"}));
    put(spec.get(), "native_container", string("elf"));
    put(spec.get(), "elf", string_fields({
        {"class", "ELF32"},
        {"endianness", "big"},
        {"machine", "EM_68K"},
        {"e_flags_note", "EF_M68K_CPU32 / EF_M68K_M68000 select the 68000/ColdFire ISA variant"},
    }));
    put(spec.get(), "sections", strings({".text", ".rodata", ".data", ".bss"}));
    put(spec.get(), "special_sections", string_fields({
    }));
    put(spec.get(), "relocations", strings({
        "R_68K_8 / R_68K_16 / R_68K_32 (absolute)",
        "R_68K_PC8 / R_68K_PC16 / R_68K_PC32 (PC-relative)",
        "R_68K_GOT8 / R_68K_GOT16 / R_68K_GOT32 (GOT)",
        "R_68K_PLT8 / R_68K_PLT16 / R_68K_PLT32 (PLT)",
    }));
    put(spec.get(), "pic_strategy", string("PC-relative effective addresses make code position-independent; externals go through GOT16/GOT32 indirection anchored in a5 (the pic register)"));
    put(spec.get(), "quirks", strings({
        "variable-length instructions (2-10 bytes) mean fixup width varies with the effective address",
        "big-endian byte order with extension words following the opcode word",
        "a5 is conventionally the base/pic register and a6 the frame pointer",
    }));
    put(spec.get(), "toolchain", string("m68k-linux-gnu-gcc / clang -target m68k"));
    put(spec.get(), "linker", string("ld / ld.lld"));
    put(spec.get(), "object_suffix", string(".o"));
    put(formats.get(), "m68k", std::move(spec));
}
{
    auto spec = object();
    put(spec.get(), "containers", strings({"elf"}));
    put(spec.get(), "native_container", string("elf"));
    put(spec.get(), "elf", string_fields({
        {"class", "ELF32"},
        {"endianness", "bi (mips / mipsel selects byte order)"},
        {"machine", "EM_MIPS"},
        {"e_flags_note", "EF_MIPS_ARCH/ISA, EF_MIPS_ABI_O32, FP ABI (fp32/fp64) bits"},
    }));
    put(spec.get(), "sections", strings({
        ".text",
        ".rodata",
        ".data",
        ".bss",
        ".pdr",
        ".mdebug",
        ".MIPS.abiflags",
    }));
    put(spec.get(), "special_sections", string_fields({
        {".pdr", "procedure descriptor records — relocations name the function symbol"},
        {".mdebug", "IRIX-era symbolic debug info"},
        {".MIPS.abiflags", "records ISA level and FP ABI the loader checks"},
    }));
    put(spec.get(), "relocations", strings({
        "R_MIPS_32 (absolute 32-bit)",
        "R_MIPS_GPREL16 (gp-relative small data)",
        "R_MIPS_HI16 / R_MIPS_LO16 (paired %hi/%lo with carry from bit 15)",
        "R_MIPS_CALL16 / R_MIPS_GOT16 (GOT slot allocation)",
        "R_MIPS_PC16 (branch range, delay-slot adjusted)",
    }));
    put(spec.get(), "pic_strategy", string("the O32 ABI is PIC by construction: _gp is loaded from _GLOBAL_OFFSET_TABLE_ via a BAL/.cpload sequence, CALL16/GOT16 handle externals, GPREL16 reaches .sdata/.sbss"));
    put(spec.get(), "quirks", strings({
        "HI16/LO16 pairs carry the bit-15 rounding of %lo back into %hi",
        "every branch and jump has a delay slot; relocations and nops account for it",
        "the low bit of a function address selects microMIPS/ISA mode at call sites",
    }));
    put(spec.get(), "toolchain", string("mipsel-linux-gnu-gcc / clang"));
    put(spec.get(), "linker", string("ld / ld.lld"));
    put(spec.get(), "object_suffix", string(".o"));
    put(formats.get(), "mips32", std::move(spec));
}
{
    auto spec = object();
    put(spec.get(), "containers", strings({"elf"}));
    put(spec.get(), "native_container", string("elf"));
    put(spec.get(), "elf", string_fields({
        {"class", "ELF64"},
        {"endianness", "bi (ELF header byte order selects n32/o32/abi)"},
        {"machine", "EM_MIPS"},
        {"e_flags_note", "EF_MIPS_ABI2/O64, EF_MIPS_ARCH, nan-legacy bit"},
    }));
    put(spec.get(), "sections", strings({".text", ".rodata", ".data", ".bss", ".pdr", ".mdebug"}));
    put(spec.get(), "special_sections", string_fields({
        {".pdr", "procedure descriptor records — gets relocations to function symbols"},
        {".mdebug", "IRIX-era symbolic debug info"},
        {".MIPS.options/.MIPS.abiflags", "record ISA/FP ABI the loader checks"},
    }));
    put(spec.get(), "relocations", strings({
        "R_MIPS_64 (absolute 64-bit)",
        "R_MIPS_GPREL16/R_MIPS_GPREL32 (gp-relative, -mgpopt puts small data in .sdata)",
        "R_MIPS_HI16 / R_MIPS_LO16 (paired %hi/%lo with carry from bit 15)",
        "R_MIPS_CALL16 / R_MIPS_GOT_DISP (GOT slot allocation)",
        "R_MIPS_JALR (hint that a call site can be lazily bound)",
    }));
    put(spec.get(), "pic_strategy", string("standard O32/N32/N64 ABI is PIC: load the GOT pointer with BAL/LUI+DADDU, use CALL16/GOT_DISP for externals, GPREL16 for small data in .sdata/.sbss"));
    put(spec.get(), "quirks", strings({
        "HI16/LO16 relocations must be paired; the addend carry from bit 15 of %lo feeds back into %hi",
        "branch delay slots mean relocations land one slot before the architectural PC",
        "microMIPS encodes the mode in the low bit of function addresses (interworking)",
    }));
    put(spec.get(), "toolchain", string("mips64-linux-gnuabi64-gcc / clang"));
    put(spec.get(), "linker", string("ld / ld.lld"));
    put(spec.get(), "object_suffix", string(".o"));
    put(formats.get(), "mips64", std::move(spec));
}
{
    auto spec = object();
    put(spec.get(), "containers", strings({"ptx", "cubin", "fatbin"}));
    put(spec.get(), "native_container", string("ptx"));
    put(spec.get(), "ptx", string_fields({
        {"format", "textual PTX module with .version, .target, .address_size, and entry directives"},
        {"assembler", "ptxas lowers PTX to cubin/SASS for a specific sm target"},
    }));
    put(spec.get(), "sections", strings({}));
    put(spec.get(), "special_sections", string_fields({
        {".entry", "kernel entry declaration and parameter layout"},
        {".visible .func", "device function declaration"},
        {".shared/.const/.global", "state-space allocations emitted as PTX directives"},
    }));
    put(spec.get(), "relocations", strings({
        "external function and global references are resolved by ptxas or the CUDA driver linker",
        "state-space symbols are named PTX operands rather than ELF section offsets",
        "fatbin packaging records architecture-specific cubin/PTX images",
    }));
    put(spec.get(), "pic_strategy", string("PTX is virtual and symbol-based; ptxas/driver linking chooses final SASS addresses for the selected sm architecture"));
    put(spec.get(), "quirks", strings({
        "address-space casts must preserve global/shared/local/const provenance",
        "bar.sync and membar scopes have block/device/system visibility constraints",
        "warp-size-sensitive code must use lane masks and predication explicitly",
    }));
    put(spec.get(), "toolchain", string("clang -target nvptx64"));
    put(spec.get(), "linker", string("ptxas / nvlink"));
    put(spec.get(), "object_suffix", string(".ptx"));
    put(formats.get(), "nvptx", std::move(spec));
}
{
    auto spec = object();
    put(spec.get(), "containers", strings({"elf", "pe", "xcoff"}));
    put(spec.get(), "native_container", string("elf"));
    put(spec.get(), "elf", string_fields({
        {"class", "ELF32"},
        {"endianness", "bi"},
        {"machine", "EM_PPC"},
        {"e_flags_note", "EF_PPC_EMB / -mrelocatable bits"},
    }));
    put(spec.get(), "pe", string_fields({
        {"machine", "IMAGE_FILE_MACHINE_POWERPC"},
        {"format", "PE32 (old winnt)"},
    }));
    put(spec.get(), "xcoff", string_fields({
        {"machine", "XCOFF32 (AIX)"},
    }));
    put(spec.get(), "sections", strings({".text", ".rodata", ".data", ".bss"}));
    put(spec.get(), "special_sections", string_fields({
        {".got", "gpointer TOC-style table (embedded PIC)"},
        {".sdata/.sbss", "small data sections reached via the r13 small-data-area pointer"},
    }));
    put(spec.get(), "relocations", strings({
        "R_PPC_ADDR16_HA / R_PPC_ADDR16_LO (LIS+LWZ pair)",
        "R_PPC_REL24 / R_PPC_REL14 (B/BL and conditional branches)",
        "R_PPC_GOT16 / R_PPC_GOT16_HA/LO",
        "R_PPC_EMB_SDA21 (r13-relative small data)",
    }));
    put(spec.get(), "pic_strategy", string("embedded SVR4 ABI uses bl→lr to compute PC, then GOT16 relocations against the GOT; -mrelocatable uses a .got section fixed up by the loader"));
    put(spec.get(), "quirks", strings({
        "small data area (r13) means many globals need no explicit GOT access",
        "LIS+LWZ pairs use HA (round up carry) / LO — the classic reloc pair",
    }));
    put(spec.get(), "toolchain", string("powerpc-linux-gnu-gcc / clang"));
    put(spec.get(), "linker", string("ld / ld.lld"));
    put(spec.get(), "object_suffix", string(".o"));
    put(formats.get(), "ppc32", std::move(spec));
}
{
    auto spec = object();
    put(spec.get(), "containers", strings({"elf", "xcoff"}));
    put(spec.get(), "native_container", string("elf"));
    put(spec.get(), "elf", string_fields({
        {"class", "ELF64"},
        {"endianness", "bi (ELFv2 for LE, ELFv1 traditional for BE)"},
        {"machine", "EM_PPC64"},
        {"e_flags_note", "EF_PPC64_ABI (1=ELFv1, 0=ELFv2)"},
    }));
    put(spec.get(), "xcoff", string_fields({
        {"machine", "XCOFF64 (AIX .o format with TOC in .data)"},
    }));
    put(spec.get(), "sections", strings({
        ".text",
        ".rodata",
        ".data",
        ".bss",
        ".opd",
        ".toc",
        ".toc1",
        ".eh_frame",
    }));
    put(spec.get(), "special_sections", string_fields({
        {".opd", "official procedure descriptors (ELFv1 only): function address, TOC pointer, env pointer — gets relocations"},
        {".toc", "table of contents: r2-relative short data area for small globals"},
        {".toc1", "secondary TOC area used with -mminimal-toc"},
    }));
    put(spec.get(), "relocations", strings({
        "R_PPC64_ADDR64 / R_PPC64_ADDR16_HA (hi-adjusted with carry)",
        "R_PPC64_REL24 (BL/B to local calls, PLT stubs for far calls)",
        "R_PPC64_TOC16_HA / R_PPC64_TOC16_LO (r2-relative TOC access)",
        "R_PPC64_GOT16_HA / R_PPC64_GOT16_LO_DS (GOT access)",
        "R_PPC64_REL16_HA / R_PPC64_REL16_LO (pc-relative address materialization)",
    }));
    put(spec.get(), "pic_strategy", string("address globals via the TOC pointer in r2 (TOC16_HA/LO with ADDIS/LD); functions receive their TOC in r2 and callee-side .toc restore stubs realign it after long calls"));
    put(spec.get(), "quirks", strings({
        "ELFv1 (BE default) has a function descriptor in .opd — the symbol address is the descriptor, not the code",
        "ELFv2 (LE) has no .opd; the symbol is the code address and r2 is restored via a global entry prologue",
        "calls beyond +/-32 MiB need PLT stubs that restore r2 before the indirect branch",
    }));
    put(spec.get(), "toolchain", string("powerpc64le-linux-gnu-gcc / clang"));
    put(spec.get(), "linker", string("ld / ld.lld"));
    put(spec.get(), "object_suffix", string(".o"));
    put(formats.get(), "ppc64", std::move(spec));
}
{
    auto spec = object();
    put(spec.get(), "containers", strings({"elf"}));
    put(spec.get(), "native_container", string("elf"));
    put(spec.get(), "elf", string_fields({
        {"class", "ELF32"},
        {"endianness", "bi (riscv32 / riscv32be)"},
        {"machine", "EM_RISCV"},
        {"e_flags_note", "same EF_RISCV flags as rv64"},
    }));
    put(spec.get(), "sections", strings({".text", ".rodata", ".data", ".bss", ".riscv.attributes"}));
    put(spec.get(), "special_sections", string_fields({
        {".riscv.attributes", "records the enabled ISA string (e.g. rv32imac)"},
    }));
    put(spec.get(), "relocations", strings({
        "R_RISCV_PCREL_HI20 + R_RISCV_PCREL_LO12_I/S",
        "R_RISCV_HI20 + R_RISCV_LO12_I/S (absolute, 32-bit address space)",
        "R_RISCV_32 / R_RISCV_32_PCREL",
        "R_RISCV_CALL (AUIPC+JALR pair)",
    }));
    put(spec.get(), "pic_strategy", string("identical AUIPC-based scheme to rv64; the 32-bit address space makes the medlow model cover all memory so absolute LUI pairs suffice for non-PIC"));
    put(spec.get(), "quirks", strings({
        "same paired-relocation and relaxation rules as rv64",
        "rv32e halves the register count — codegen, not the object format, is affected",
    }));
    put(spec.get(), "toolchain", string("riscv32-unknown-elf-gcc / clang"));
    put(spec.get(), "linker", string("ld.lld / ld"));
    put(spec.get(), "object_suffix", string(".o"));
    put(formats.get(), "riscv32", std::move(spec));
}
{
    auto spec = object();
    put(spec.get(), "containers", strings({"elf"}));
    put(spec.get(), "native_container", string("elf"));
    put(spec.get(), "elf", string_fields({
        {"class", "ELF64"},
        {"endianness", "bi (riscv64 / riscv64be)"},
        {"machine", "EM_RISCV"},
        {"e_flags_note", "EF_RISCV_RVA (A ext), EF_RISCV_TSO memory model, EF_RISCV_FLOAT_ABI"},
    }));
    put(spec.get(), "sections", strings({".text", ".rodata", ".data", ".bss", ".riscv.attributes"}));
    put(spec.get(), "special_sections", string_fields({
        {".riscv.attributes", "records the enabled ISA string (e.g. rv64gc) and stack usage notes"},
    }));
    put(spec.get(), "relocations", strings({
        "R_RISCV_PCREL_HI20 + R_RISCV_PCREL_LO12_I/S (paired AUIPC+load/add)",
        "R_RISCV_CALL / R_RISCV_CALL_PLT (AUIPC+JALR pair)",
        "R_RISCV_HI20 + R_RISCV_LO12_I/S (absolute LUI pair)",
        "R_RISCV_BRANCH (B-type, ±4 KiB) / R_RISCV_JAL (J-type, ±1 MiB)",
        "R_RISCV_ALIGN / R_RISCV_RVC_BRANCH (relaxation markers)",
        "R_RISCV_SET6 / R_RISCV_SUB6 (sub-32-bit subtraction pairs)",
    }));
    put(spec.get(), "pic_strategy", string("AUIPC+ADD/LD against the GOT with PCREL_HI20/PCREL_LO12 pairs; calls use AUIPC+JALR with ±1 MiB range before range-extension thunks (medany code model)"));
    put(spec.get(), "quirks", strings({
        "PCREL_HI20/PCREL_LO12 relocations are paired across instructions: the LO12 refers back to the HI20 label, not the symbol",
        "linker relaxation shrinks instructions (R_RISCV_ALIGN pads, SUB6 restores offsets) — section sizes change after layout",
        "medlow code model limits data to ±2 GiB around zero; medany is PC-relative",
    }));
    put(spec.get(), "toolchain", string("riscv64-linux-gnu-gcc / clang"));
    put(spec.get(), "linker", string("ld.lld / ld"));
    put(spec.get(), "object_suffix", string(".o"));
    put(formats.get(), "riscv64", std::move(spec));
}
{
    auto spec = object();
    put(spec.get(), "containers", strings({"elf"}));
    put(spec.get(), "native_container", string("elf"));
    put(spec.get(), "elf", string_fields({
        {"class", "ELF64"},
        {"endianness", "big"},
        {"machine", "EM_S390"},
        {"e_flags_note", "ELFOSABI_NONE; the high GPR bit is carried in st_other for XPLINK"},
    }));
    put(spec.get(), "sections", strings({".text", ".rodata", ".data", ".bss", ".eh_frame"}));
    put(spec.get(), "special_sections", string_fields({
        {".eh_frame", "DWARF call-frame information for unwinding"},
        {".got", "global offset table reached via larl/GOT12 indirection"},
    }));
    put(spec.get(), "relocations", strings({
        "R_390_12 / R_390_16 / R_390_32 / R_390_64 (absolute, signed/unsigned)",
        "R_390_PC16 / R_390_PC32 / R_390_PC64 / R_390_PC32DBL (PC-relative)",
        "R_390_PLT32 / R_390_PLT64 / R_390_PLT16DBL (PLT calls)",
        "R_390_GOT12 / R_390_GOT16 / R_390_GOT32 / R_390_GOT64 (GOT)",
    }));
    put(spec.get(), "pic_strategy", string("larl materializes a 32-bit PC-relative displacement for locals; externals go through GOTENT entries loaded with LGF/LG and calls use brasl/BASR via PLT32"));
    put(spec.get(), "quirks", strings({
        "instructions are 2/4/6 bytes with 2-byte minimum alignment",
        "r0 cannot be used as a base/index register; r15 is the stack pointer",
        "big-endian ELF64; RIL/RXY long-displacement forms extend addressing reach",
    }));
    put(spec.get(), "toolchain", string("s390x-linux-gnu-gcc / clang -target systemz"));
    put(spec.get(), "linker", string("ld / ld.lld"));
    put(spec.get(), "object_suffix", string(".o"));
    put(formats.get(), "s390x", std::move(spec));
}
{
    auto spec = object();
    put(spec.get(), "containers", strings({"elf"}));
    put(spec.get(), "native_container", string("elf"));
    put(spec.get(), "elf", string_fields({
        {"class", "ELF64"},
        {"endianness", "bi (v9 default BE; -mlea selects little)"},
        {"machine", "EM_SPARCV9"},
        {"e_flags_note", "EF_SPARCV9_TSO/PSO/RMO memory model"},
    }));
    put(spec.get(), "sections", strings({".text", ".rodata", ".data", ".bss"}));
    put(spec.get(), "special_sections", string_fields({
    }));
    put(spec.get(), "relocations", strings({
        "R_SPARC_HI22 / R_SPARC_LO10 (SETHI+OR pair)",
        "R_SPARC_WDISP30 (CALL, ±2 GiB) / R_SPARC_WDISP22 (branch)",
        "R_SPARC_PC10 / R_SPARC_PC22 (PC-relative SETHI/OR)",
        "R_SPARC_GOT10 / R_SPARC_GOT13 / R_SPARC_GOT22 (GOT access)",
        "R_SPARC_64 / R_SPARC_OLO10",
    }));
    put(spec.get(), "pic_strategy", string("SETHI %hi(_GLOBAL_OFFSET_TABLE_-4) then PC-relative OR to load the GOT base into %l7/%g1; GOT10/GOT13 fetch externals"));
    put(spec.get(), "quirks", strings({
        "delayed control transfer: every branch/call is followed by an annulled or executed delay slot the relocation must account for",
        "SETHI HI22/LO10 need the classic %hi/%lo rounding (R_SPARC_OLO10 adds an offset)",
    }));
    put(spec.get(), "toolchain", string("sparc64-linux-gnu-gcc / clang"));
    put(spec.get(), "linker", string("ld / ld.lld"));
    put(spec.get(), "object_suffix", string(".o"));
    put(formats.get(), "sparc64", std::move(spec));
}
{
    auto spec = object();
    put(spec.get(), "containers", strings({"spv", "elf"}));
    put(spec.get(), "native_container", string("spv"));
    put(spec.get(), "spv", string_fields({
        {"magic", "0x07230203"},
        {"header", "magic, version, generator, bound, schema followed by 32-bit instruction words"},
        {"endianness", "little by canonical toolchain convention"},
    }));
    put(spec.get(), "elf", string_fields({
        {"note", "used only by embedding toolchains; native exchange format is .spv"},
    }));
    put(spec.get(), "sections", strings({}));
    put(spec.get(), "special_sections", string_fields({
        {"OpEntryPoint", "entry point records for shader or OpenCL kernel functions"},
        {"OpDecorate", "descriptor set, binding, location, built-in, and layout metadata"},
        {"OpExecutionMode", "workgroup size and execution behavior metadata"},
    }));
    put(spec.get(), "relocations", strings({
        "OpName / OpMemberName debug names are id-bound, not address relocations",
        "OpDecorate LinkageAttributes names unresolved import/export ids",
        "link-time id remapping updates all operand ids after module merge",
    }));
    put(spec.get(), "pic_strategy", string("SPIR-V is id-based and loaded as a logical module; code has no absolute code addresses, and linking remaps ids rather than patching bytes"));
    put(spec.get(), "quirks", strings({
        "the module header bound must exceed every result id after linking",
        "literal strings are packed as nul-terminated 32-bit words",
        "capability, extension, memory-model, and entry-point instructions must precede function bodies",
    }));
    put(spec.get(), "toolchain", string("spirv-as / glslangValidator / clang -target spirv"));
    put(spec.get(), "linker", string("spirv-link"));
    put(spec.get(), "object_suffix", string(".spv"));
    put(formats.get(), "spirv", std::move(spec));
}
{
    auto spec = object();
    put(spec.get(), "containers", strings({"elf"}));
    put(spec.get(), "native_container", string("elf"));
    put(spec.get(), "elf", string_fields({
        {"class", "ELF32"},
        {"endianness", "little"},
        {"machine", "EM_TRICORE"},
        {"e_flags_note", "EF_TRICORE identifies core (TC1xx/TC2xx/TC3xx)"},
    }));
    put(spec.get(), "sections", strings({".text", ".rodata", ".data", ".bss"}));
    put(spec.get(), "special_sections", string_fields({
        {".tricate", "TriCore-specific linker records (A11 save/restore conventions)"},
        {".sdata2", "small const data accessed via the A8 data pointer"},
    }));
    put(spec.get(), "relocations", strings({
        "R_TRICORE_32HI / R_TRICORE_32 (absolute data)",
        "R_TRICORE_CPU_REL (relative call via CALLA)",
        "R_TRICORE_SDAOLUT (small-data-area addressing)",
    }));
    put(spec.get(), "pic_strategy", string("bare-metal only; the toolchain uses small data areas anchored in A8/A9 and absolute CALLA for code, fixed at link time"));
    put(spec.get(), "quirks", strings({
        "TriCore ELF relocations are toolchain-specific (GCC/Tasking variants disagree on numbering)",
        "upper context (saved in .tricate-adjacent frames) means stack layout metadata travels with sections",
    }));
    put(spec.get(), "toolchain", string("tricore-elf-gcc (HighTec / Tasking)"));
    put(spec.get(), "linker", string("tricore-elf-ld"));
    put(spec.get(), "object_suffix", string(".o"));
    put(formats.get(), "tricore", std::move(spec));
}
{
    auto spec = object();
    put(spec.get(), "containers", strings({"wasm"}));
    put(spec.get(), "native_container", string("wasm"));
    auto container = object();
    put(container.get(), "magic", string("\\0asm version 1"));
    put(container.get(), "sections", strings({"type", "import", "function", "table", "memory", "global", "export", "start", "element", "code", "data", "datacount"}));
    put(container.get(), "encoding", string("LEB128 lengths, section ids one byte, order fixed except custom sections"));
    put(spec.get(), "wasm", std::move(container));
    put(spec.get(), "sections", strings({}));
    put(spec.get(), "special_sections", string_fields({
        {"custom sections", "name (function names), reloc, linking, producers — the object-file layer"},
    }));
    put(spec.get(), "relocations", strings({
        "R_WASM_FUNCTION_INDEX_LEB (function table indices)",
        "R_WASM_TABLE_INDEX_SLEB / R_WASM_TABLE_INDEX_I32 (indirect calls)",
        "R_WASM_MEMORY_ADDR_LEB / R_WASM_MEMORY_ADDR_SLEB (data addresses)",
        "R_WASM_GLOBAL_INDEX_LEB / R_WASM_TYPE_INDEX_LEB",
        "R_WASM_FUNCTION_OFFSET_I32 / R_WASM_SECTION_OFFSET_I32 (debug info)",
    }));
    put(spec.get(), "pic_strategy", string("code is inherently position-independent; linking is done in wasm-ld by resolving import/export indices, then the module is a single load unit"));
    put(spec.get(), "quirks", strings({
        "not ELF — a wasm .o is a module with linking/reloc custom sections; wasm-ld merges them into a final module",
        "indices not addresses: everything is a table/memory/global index encoded LEB128",
        "relocatable objects carry a 'linking' custom section with symbol table and init segments",
    }));
    put(spec.get(), "toolchain", string("clang --target=wasm32"));
    put(spec.get(), "linker", string("wasm-ld"));
    put(spec.get(), "object_suffix", string(".wasm"));
    put(formats.get(), "wasm", std::move(spec));
}
{
    auto spec = object();
    put(spec.get(), "containers", strings({"elf", "pe", "mach-o"}));
    put(spec.get(), "native_container", string("elf"));
    put(spec.get(), "elf", string_fields({
        {"class", "ELF32"},
        {"endianness", "little"},
        {"machine", "EM_386"},
        {"e_flags_note", "EF_386 flags can pin CS/DS limits"},
    }));
    put(spec.get(), "pe", string_fields({
        {"machine", "IMAGE_FILE_MACHINE_I386"},
        {"format", "PE32 (win32)"},
    }));
    put(spec.get(), "mach_o", string_fields({
        {"cpu_type", "CPU_TYPE_I386"},
        {"format", "MH_OBJECT i386"},
    }));
    put(spec.get(), "sections", strings({".text", ".rodata", ".data", ".bss"}));
    put(spec.get(), "special_sections", string_fields({
    }));
    put(spec.get(), "relocations", strings({
        "R_386_PC32 (signed disp32 PC-relative)",
        "R_386_GOT32X (GOT offset, relaxable to LEA)",
        "R_386_GOTPC (offset of _GLOBAL_OFFSET_TABLE_ itself)",
        "R_386_PLT32 / R_386_32",
    }));
    put(spec.get(), "pic_strategy", string("call the __x86.get_pc_thunk routines (or use a explicit PC-relative LCALL trick) to load EIP, then index the GOT; GOTPC establishes the table base"));
    put(spec.get(), "quirks", strings({
        "no RIP-relative addressing; PIC needs a GOT register populated by a thunk call",
        "16-bit segments (real mode) are addressed via objcopy -O binary or OMF, not ELF",
    }));
    put(spec.get(), "toolchain", string("i686-linux-gnu-gcc / clang"));
    put(spec.get(), "linker", string("ld / ld.lld"));
    put(spec.get(), "object_suffix", string(".o"));
    put(formats.get(), "x86", std::move(spec));
}
