#ifndef OBJCHAIN_STDSPEC_ELF_RISCV_HPP
#define OBJCHAIN_STDSPEC_ELF_RISCV_HPP

#include "../Target.hpp"
#include <elf.h>

namespace objchain::stdspec::elf {

template<int WordBytes>
inline constexpr Relocation riscv_relocations[] = {
    {R_RISCV_NONE, "NONE", 0},
    {R_RISCV_32, "ABS32", 4},
    {R_RISCV_64, "ABS64", 8},
    {R_RISCV_RELATIVE, "RELATIVE", WordBytes, false},
    {R_RISCV_COPY, "COPY", -1, false},
    {R_RISCV_JUMP_SLOT, "JUMP_SLOT", WordBytes, false},
    {R_RISCV_TLS_DTPMOD32, "TLS_DTPMOD32", 4, false},
    {R_RISCV_TLS_DTPMOD64, "TLS_DTPMOD64", 8, false},
    // DTPREL can also be resolved at static link time (e.g. for DWARF).
    {R_RISCV_TLS_DTPREL32, "TLS_DTPREL32", 4},
    {R_RISCV_TLS_DTPREL64, "TLS_DTPREL64", 8},
    {R_RISCV_TLS_TPREL32, "TLS_TPREL32", 4, false},
    {R_RISCV_TLS_TPREL64, "TLS_TPREL64", 8, false},
    {12, "TLSDESC", 2 * WordBytes, false},
    {R_RISCV_BRANCH, "BRANCH", 4},
    {R_RISCV_JAL, "JAL", 4},
    {R_RISCV_CALL, "CALL", 8},
    {R_RISCV_CALL_PLT, "CALL_PLT", 8},
    {R_RISCV_GOT_HI20, "GOT_HI20", 4},
    {R_RISCV_TLS_GOT_HI20, "TLS_GOT_HI20", 4},
    {R_RISCV_TLS_GD_HI20, "TLS_GD_HI20", 4},
    {R_RISCV_PCREL_HI20, "PCREL_HI20", 4},
    {R_RISCV_PCREL_LO12_I, "PCREL_LO12_I", 4},
    {R_RISCV_PCREL_LO12_S, "PCREL_LO12_S", 4},
    {R_RISCV_HI20, "HI20", 4},
    {R_RISCV_LO12_I, "LO12_I", 4},
    {R_RISCV_LO12_S, "LO12_S", 4},
    {R_RISCV_TPREL_HI20, "TPREL_HI20", 4},
    {R_RISCV_TPREL_LO12_I, "TPREL_LO12_I", 4},
    {R_RISCV_TPREL_LO12_S, "TPREL_LO12_S", 4},
    {R_RISCV_TPREL_ADD, "TPREL_ADD", 0},
    {R_RISCV_ADD8, "ADD8", 1},
    {R_RISCV_ADD16, "ADD16", 2},
    {R_RISCV_ADD32, "ADD32", 4},
    {R_RISCV_ADD64, "ADD64", 8},
    {R_RISCV_SUB8, "SUB8", 1},
    {R_RISCV_SUB16, "SUB16", 2},
    {R_RISCV_SUB32, "SUB32", 4},
    {R_RISCV_SUB64, "SUB64", 8},
    {41, "GOT32_PCREL", 4},
    {R_RISCV_ALIGN, "ALIGN", 0},
    {R_RISCV_RVC_BRANCH, "RVC_BRANCH", 2},
    {R_RISCV_RVC_JUMP, "RVC_JUMP", 2},
    {R_RISCV_RELAX, "RELAX", 0},
    {R_RISCV_SUB6, "SUB6", 1},
    {R_RISCV_SET6, "SET6", 1},
    {R_RISCV_SET8, "SET8", 1},
    {R_RISCV_SET16, "SET16", 2},
    {R_RISCV_SET32, "SET32", 4},
    {R_RISCV_32_PCREL, "PCREL32", 4},
    {R_RISCV_IRELATIVE, "IRELATIVE", WordBytes, false},
    // These psABI numbers are absent from older system elf.h files.
    {59, "PLT32", 4},
    {60, "SET_ULEB128", -1},
    {61, "SUB_ULEB128", -1},
    {62, "TLSDESC_HI20", 4},
    {63, "TLSDESC_LOAD_LO12", 4},
    {64, "TLSDESC_ADD_LO12", 4},
    {65, "TLSDESC_CALL", 0},
};
inline constexpr auto &riscv64_relocations = riscv_relocations<8>;
inline constexpr auto &riscv32_relocations = riscv_relocations<4>;
inline constexpr Target riscv64 = target("elf64-riscv64", "RISC-V", Format::elf,
                                         EM_RISCV, riscv64_relocations);
inline constexpr Target riscv32 = target("elf32-riscv32", "RISC-V", Format::elf,
                                         EM_RISCV, riscv32_relocations, 32);

}
#endif
