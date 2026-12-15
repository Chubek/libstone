#ifndef OBJCHAIN_STDSPEC_PE_AARCH64_HPP
#define OBJCHAIN_STDSPEC_PE_AARCH64_HPP

#include "../Target.hpp"

namespace objchain::stdspec::pe {

// IMAGE_REL_ARM64_* COFF object relocations; load/store and branch forms
// span one instruction regardless of the immediate's encoded width.
inline constexpr Relocation aarch64_relocations[] = {
    {0x0, "ABSOLUTE", 0}, {0x1, "ADDR32", 4}, {0x2, "ADDR32NB", 4},
    {0x3, "BRANCH26", 4}, {0x4, "PAGEBASE_REL21", 4}, {0x5, "REL21", 4},
    {0x6, "PAGEOFFSET_12A", 4}, {0x7, "PAGEOFFSET_12L", 4},
    {0x8, "SECREL", 4}, {0x9, "SECREL_LOW12A", 4}, {0xa, "SECREL_HIGH12A", 4},
    {0xb, "SECREL_LOW12L", 4}, {0xc, "TOKEN", 4}, {0xd, "SECTION", 2},
    {0xe, "ADDR64", 8}, {0xf, "BRANCH19", 4}, {0x10, "BRANCH14", 4},
    {0x11, "REL32", 4},
};
inline constexpr Target aarch64 = target("pe64-aarch64", "AArch64", Format::pe,
                                         0xaa64, aarch64_relocations);

}
#endif
