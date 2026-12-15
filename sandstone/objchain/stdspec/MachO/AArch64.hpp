#ifndef OBJCHAIN_STDSPEC_MACHO_AARCH64_HPP
#define OBJCHAIN_STDSPEC_MACHO_AARCH64_HPP

#include "../Target.hpp"

namespace objchain::stdspec::macho {

// UNSIGNED and SUBTRACTOR take their width from r_length. POINTER_TO_GOT
// has four- and eight-byte forms in LLVM; BFD accepts the four-byte PC-relative form.
// ADDEND carries its value in the relocation record.
inline constexpr Relocation aarch64_relocations[] = {
    {0, "UNSIGNED", -1}, {1, "SUBTRACTOR", -1}, {2, "BRANCH26", 4},
    {3, "PAGE21", 4}, {4, "PAGEOFF12", 4}, {5, "GOT_LOAD_PAGE21", 4},
    {6, "GOT_LOAD_PAGEOFF12", 4}, {7, "POINTER_TO_GOT", -1},
    {8, "TLVP_LOAD_PAGE21", 4}, {9, "TLVP_LOAD_PAGEOFF12", 4},
    {10, "ADDEND", 0}, {11, "AUTHENTICATED_POINTER", 8},
};
inline constexpr Target aarch64 = target("macho64-aarch64", "AArch64", Format::macho,
                                         0x0100000c, aarch64_relocations);

}
#endif
