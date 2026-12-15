#ifndef OBJCHAIN_STDSPEC_PE_AMD64_HPP
#define OBJCHAIN_STDSPEC_PE_AMD64_HPP

#include "../Target.hpp"

namespace objchain::stdspec::pe {

// IMAGE_REL_AMD64_* COFF object relocations. REL32_1 through REL32_5 use
// the same field width as REL32 with a different PC-relative bias.
inline constexpr Relocation amd64_relocations[] = {
    {0x0, "ABSOLUTE", 0}, {0x1, "ADDR64", 8}, {0x2, "ADDR32", 4},
    {0x3, "ADDR32NB", 4}, {0x4, "REL32", 4}, {0x5, "REL32_1", 4},
    {0x6, "REL32_2", 4}, {0x7, "REL32_3", 4}, {0x8, "REL32_4", 4},
    {0x9, "REL32_5", 4}, {0xa, "SECTION", 2}, {0xb, "SECREL", 4},
    {0xc, "SECREL7", 1}, {0xd, "TOKEN", 4}, {0xe, "SREL32", 4},
    {0xf, "PAIR", 0}, {0x10, "SSPAN32", 4},
};
inline constexpr Target amd64 = target("pe64-x86-64", "AMD64", Format::pe,
                                       0x8664, amd64_relocations);

}
#endif
