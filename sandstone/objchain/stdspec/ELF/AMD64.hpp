#ifndef OBJCHAIN_STDSPEC_ELF_AMD64_HPP
#define OBJCHAIN_STDSPEC_ELF_AMD64_HPP

#include "../Target.hpp"
#include <elf.h>

namespace objchain::stdspec::elf {

inline constexpr Relocation amd64_relocations[] = {
    {R_X86_64_NONE, "NONE", 0},
    {R_X86_64_64, "ABS64", 8},
    {R_X86_64_PC32, "PC32", 4},
    {R_X86_64_GOT32, "GOT32", 4},
    {R_X86_64_PLT32, "PLT32", 4},
    {R_X86_64_COPY, "COPY", -1, false},
    {R_X86_64_GLOB_DAT, "GLOB_DAT", 8, false},
    {R_X86_64_JUMP_SLOT, "JUMP_SLOT", 8, false},
    {R_X86_64_RELATIVE, "RELATIVE", 8, false},
    {R_X86_64_GOTPCREL, "GOTPCREL", 4},
    {R_X86_64_32, "ABS32", 4},
    {R_X86_64_32S, "ABS32S", 4},
    {R_X86_64_16, "ABS16", 2},
    {R_X86_64_PC16, "PC16", 2},
    {R_X86_64_8, "ABS8", 1},
    {R_X86_64_PC8, "PC8", 1},
    {R_X86_64_DTPMOD64, "DTPMOD64", 8, false},
    {R_X86_64_DTPOFF64, "DTPOFF64", 8},
    {R_X86_64_TPOFF64, "TPOFF64", 8},
    {R_X86_64_TLSGD, "TLSGD", 4},
    {R_X86_64_TLSLD, "TLSLD", 4},
    {R_X86_64_DTPOFF32, "DTPOFF32", 4},
    {R_X86_64_GOTTPOFF, "GOTTPOFF", 4},
    {R_X86_64_TPOFF32, "TPOFF32", 4},
    {R_X86_64_PC64, "PC64", 8},
    {R_X86_64_GOTOFF64, "GOTOFF64", 8},
    {R_X86_64_GOTPC32, "GOTPC32", 4},
    {R_X86_64_GOT64, "GOT64", 8},
    {R_X86_64_GOTPCREL64, "GOTPCREL64", 8},
    {R_X86_64_GOTPC64, "GOTPC64", 8},
    {R_X86_64_GOTPLT64, "GOTPLT64", 8},
    {R_X86_64_PLTOFF64, "PLTOFF64", 8},
    {R_X86_64_SIZE32, "SIZE32", 4},
    {R_X86_64_SIZE64, "SIZE64", 8},
    {R_X86_64_GOTPC32_TLSDESC, "GOTPC32_TLSDESC", 4},
    {R_X86_64_TLSDESC_CALL, "TLSDESC_CALL", 0},
    {R_X86_64_TLSDESC, "TLSDESC", 16, false},
    {R_X86_64_IRELATIVE, "IRELATIVE", 8, false},
    {R_X86_64_RELATIVE64, "RELATIVE64", 8, false},
    // Historical MPX relocations; their ABI slots are now reserved.
    {39, "PC32_BND", 4, false},
    {40, "PLT32_BND", 4, false},
    {R_X86_64_GOTPCRELX, "GOTPCRELX", 4},
    {R_X86_64_REX_GOTPCRELX, "REX_GOTPCRELX", 4},
    // APX relocation constants are absent from older system elf.h files.
    {43, "CODE_4_GOTPCRELX", 4},
    {44, "CODE_4_GOTTPOFF", 4},
    {45, "CODE_4_GOTPC32_TLSDESC", 4},
    {46, "CODE_5_GOTPCRELX", 4},
    {47, "CODE_5_GOTTPOFF", 4},
    {48, "CODE_5_GOTPC32_TLSDESC", 4},
    {49, "CODE_6_GOTPCRELX", 4},
    {50, "CODE_6_GOTTPOFF", 4},
    {51, "CODE_6_GOTPC32_TLSDESC", 4},
    // BFD's GNU vtable records carry no in-section fixup.
    {250, "GNU_VTINHERIT", 0},
    {251, "GNU_VTENTRY", 0},
};
inline constexpr Target amd64 = target("elf64-x86-64", "AMD64", Format::elf,
                                       EM_X86_64, amd64_relocations);

}
#endif
