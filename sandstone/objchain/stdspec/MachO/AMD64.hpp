#ifndef OBJCHAIN_STDSPEC_MACHO_AMD64_HPP
#define OBJCHAIN_STDSPEC_MACHO_AMD64_HPP

#include "../Target.hpp"

namespace objchain::stdspec::macho {

// UNSIGNED and SUBTRACTOR both permit four- or eight-byte fields.
inline constexpr Relocation amd64_relocations[] = {
    {0, "UNSIGNED", -1}, {1, "SIGNED", 4}, {2, "BRANCH", 4},
    {3, "GOT_LOAD", 4}, {4, "GOT", 4}, {5, "SUBTRACTOR", -1},
    {6, "SIGNED_1", 4}, {7, "SIGNED_2", 4}, {8, "SIGNED_4", 4},
    {9, "TLV", 4},
};
inline constexpr Target amd64 = target("macho64-x86-64", "AMD64", Format::macho,
                                       0x01000007, amd64_relocations);

}
#endif
