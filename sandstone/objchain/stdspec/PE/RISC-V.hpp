#ifndef OBJCHAIN_STDSPEC_PE_RISCV_HPP
#define OBJCHAIN_STDSPEC_PE_RISCV_HPP

#include "../Target.hpp"

namespace objchain::stdspec::pe {

// Linux EFI emits these machine IDs with PE32 and PE32+, respectively.
// The BFD RV64 PE backend supplies no COFF relocation HOWTO table.
inline constexpr Target riscv32 = {"pe32-riscv32", "RISC-V", Format::pe,
                                   0x5032, nullptr, 0, 32};
inline constexpr Target riscv64 = {"pe64-riscv64", "RISC-V", Format::pe, 0x5064};

}
#endif
