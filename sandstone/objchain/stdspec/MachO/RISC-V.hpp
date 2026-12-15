#ifndef OBJCHAIN_STDSPEC_MACHO_RISCV_HPP
#define OBJCHAIN_STDSPEC_MACHO_RISCV_HPP

#include "../Target.hpp"

namespace objchain::stdspec::macho {

// LLVM's RISC-V Mach-O object format uses a 32-bit header and CPU type 24.
// Data relocations use r_length. LLVM defines POINTER_TO_GOT but its
// object writer does not emit it.
inline constexpr Relocation riscv32_relocations[] = {
    {0, "UNSIGNED", -1}, {1, "SUBTRACTOR", -1}, {2, "BRANCH21", 4},
    {3, "HI20", 4}, {4, "LO12", 4}, {5, "GOT_HI20", 4}, {6, "GOT_LO12", 4},
    {7, "POINTER_TO_GOT", -1}, {8, "ADDEND", 0},
};
inline constexpr Target riscv32 = target("macho32-riscv32", "RISC-V", Format::macho,
                                         24, riscv32_relocations, 32);

}
#endif
