#ifndef OBJCHAIN_STDSPEC_TARGET_HPP
#define OBJCHAIN_STDSPEC_TARGET_HPP

#include <cstddef>
#include <cstdint>

namespace objchain::stdspec {

enum class Format { elf, macho, pe };

struct Relocation {
    std::uint32_t code;
    const char *name;
    // A byte span, zero for a marker, or -1 if the span is not fixed.
    int width;
    // Whether a fixed-width ELF record may be declared by an Xtl spec.
    bool object_declarable = true;
};

struct Target {
    const char *name;
    const char *architecture;
    Format format;
    std::uint32_t machine;
    const Relocation *relocations = nullptr;
    std::size_t relocation_count = 0;
    unsigned bits = 64; // Header class: ELF, thin Mach-O, or PE optional header.
};

template<std::size_t N>
constexpr Target target(const char *name, const char *architecture, Format format,
                        std::uint32_t machine, const Relocation (&relocations)[N],
                        unsigned bits = 64) {
    return {name, architecture, format, machine, relocations, N, bits};
}

}
#endif
