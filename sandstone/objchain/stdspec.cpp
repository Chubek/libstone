#include "stdspec.h"
#include "stdspec/ELF/AMD64.hpp"
#include "stdspec/ELF/AArch64.hpp"
#include "stdspec/ELF/RISC-V.hpp"
#include "stdspec/MachO/AMD64.hpp"
#include "stdspec/MachO/AArch64.hpp"
#include "stdspec/MachO/RISC-V.hpp"
#include "stdspec/PE/AMD64.hpp"
#include "stdspec/PE/AArch64.hpp"
#include "stdspec/PE/RISC-V.hpp"
#include <cstring>
#include <elf.h>

namespace {
using namespace objchain::stdspec;

constexpr const Target *targets[] = {
    &elf::amd64, &elf::aarch64, &elf::riscv64, &elf::riscv32,
    &macho::amd64, &macho::aarch64, &macho::riscv32,
    &pe::amd64, &pe::aarch64, &pe::riscv64, &pe::riscv32,
};

const Target *find_target(Format format, std::uint32_t machine, unsigned bits = 0) {
    if (machine)
        for (const Target *target : targets)
            if (target->format == format && target->machine == machine &&
                (!bits || target->bits == bits))
                return target;
    return nullptr;
}

const Target *elf_target(uint16_t machine) {
    return find_target(Format::elf, machine ? machine : EM_X86_64, 64);
}

const Relocation *find_relocation(uint16_t machine, uint32_t type) {
    const Target *target = elf_target(machine);
    if (target)
        for (std::size_t i = 0; i < target->relocation_count; ++i)
            if (target->relocations[i].code == type)
                return &target->relocations[i];
    return nullptr;
}

const char *elf_reloc_prefix(uint32_t machine) {
    switch (machine) {
    case EM_X86_64: return "R_X86_64_";
    case EM_AARCH64: return "R_AARCH64_";
    case EM_RISCV: return "R_RISCV_";
    default: return nullptr;
    }
}

const char *elf_reloc_abi_suffix(uint32_t machine, const Relocation &rel) {
    if (machine == EM_X86_64 && !std::strncmp(rel.name, "ABS", 3))
        return rel.name + 3;
    if (machine == EM_AARCH64) {
        switch (rel.code) {
        case R_AARCH64_TLS_DTPMOD: return "TLS_DTPMOD";
        case R_AARCH64_TLS_DTPREL: return "TLS_DTPREL";
        case R_AARCH64_TLS_TPREL: return "TLS_TPREL";
        }
    }
    if (machine == EM_RISCV) {
        switch (rel.code) {
        case R_RISCV_32: return "32";
        case R_RISCV_64: return "64";
        case R_RISCV_32_PCREL: return "32_PCREL";
        }
    }
    return rel.name;
}

std::uint32_t u16(const unsigned char *p) {
    return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8);
}

std::uint32_t u32(const unsigned char *p) {
    return u16(p) | (u16(p + 2) << 16);
}
}

const char *oc_target_name(uint16_t machine) {
    const Target *target = elf_target(machine);
    return target ? target->name : nullptr;
}

const char *oc_target_arch(uint16_t machine) {
    const Target *target = elf_target(machine);
    return target ? target->architecture : "unknown";
}

uint16_t oc_target_machine(const char *name) {
    for (const Target *target : targets)
        if (target->format == Format::elf && target->bits == 64 && !std::strcmp(target->name, name))
            return static_cast<uint16_t>(target->machine);
    return 0;
}

int oc_target_width(uint16_t machine, uint32_t type) {
    const Relocation *rel = find_relocation(machine, type);
    return rel ? rel->width : -1;
}

int oc_target_reloc_declarable(uint16_t machine, uint32_t type) {
    const Relocation *rel = find_relocation(machine, type);
    return rel && rel->object_declarable && rel->width >= 0;
}

const char *oc_target_reloc_name(uint16_t machine, uint32_t type) {
    const Relocation *rel = find_relocation(machine, type);
    if (!rel)
        return "UNKNOWN";
    // Keep the original AMD64 dump spelling.
    if (!machine || machine == EM_X86_64)
        return elf_reloc_abi_suffix(EM_X86_64, *rel);
    return rel->name;
}

int oc_target_reloc_code(uint16_t machine, const char *name, uint32_t *type) {
    const Target *target = elf_target(machine);
    if (!target || !name || !type)
        return -1;
    const char *prefix = elf_reloc_prefix(target->machine);
    const size_t prefix_size = prefix ? std::strlen(prefix) : 0;
    const bool qualified = prefix && !std::strncmp(name, prefix, prefix_size);
    const char *suffix = qualified ? name + prefix_size : name;
    for (std::size_t i = 0; i < target->relocation_count; ++i) {
        const Relocation &rel = target->relocations[i];
        const char *candidate = qualified ? elf_reloc_abi_suffix(target->machine, rel) : rel.name;
        if (!std::strcmp(candidate, suffix) ||
            (qualified && target->machine == EM_AARCH64 && !std::strcmp(rel.name, suffix))) {
            *type = rel.code;
            return 0;
        }
    }
    return -1;
}

int oc_target_section(uint16_t machine, uint32_t type) {
    switch (type) {
    case SHT_PROGBITS: case SHT_NOBITS: case SHT_NOTE:
    case SHT_INIT_ARRAY: case SHT_FINI_ARRAY: case SHT_PREINIT_ARRAY:
        return 1;
    case SHT_X86_64_UNWIND:
        return !machine || machine == EM_X86_64;
    case SHT_RISCV_ATTRIBUTES:
        return machine == EM_RISCV;
    default:
        return 0;
    }
}

const char *oc_identify(const unsigned char *data, size_t size) {
    const Target *target = nullptr;
    if (size >= EI_NIDENT && !std::memcmp(data, ELFMAG, SELFMAG)) {
        if (data[EI_DATA] == ELFDATA2LSB && data[EI_VERSION] == EV_CURRENT) {
            if (data[EI_CLASS] == ELFCLASS64 && size >= sizeof(Elf64_Ehdr) &&
                u32(data + 20) == EV_CURRENT && u16(data + 52) == sizeof(Elf64_Ehdr))
                target = find_target(Format::elf, u16(data + 18), 64);
            else if (data[EI_CLASS] == ELFCLASS32 && size >= sizeof(Elf32_Ehdr) &&
                     u32(data + 20) == EV_CURRENT && u16(data + 40) == sizeof(Elf32_Ehdr))
                target = find_target(Format::elf, u16(data + 18), 32);
        }
    } else if (size >= 28 && (u32(data) == 0xfeedface || u32(data) == 0xfeedfacf)) {
        const bool wide = u32(data) == 0xfeedfacf;
        const size_t header_size = wide ? 32 : 28;
        if (size >= header_size && u32(data + 20) <= size - header_size &&
            u32(data + 16) <= u32(data + 20) / 8)
            target = find_target(Format::macho, u32(data + 4), wide ? 64 : 32);
    } else if (size >= 64 && data[0] == 'M' && data[1] == 'Z') {
        const auto offset = u32(data + 0x3c);
        if (offset >= 64 && offset <= size - 26 &&
            !std::memcmp(data + offset, "PE\0\0", 4)) {
            const auto optional_size = u16(data + offset + 20);
            const auto magic = u16(data + offset + 24);
            if (optional_size <= size - offset - 24) {
                if (magic == 0x20b && optional_size >= 112)
                    target = find_target(Format::pe, u16(data + offset + 4), 64);
                else if (magic == 0x10b && optional_size >= 96)
                    target = find_target(Format::pe, u16(data + offset + 4), 32);
            }
        }
    } else if (size >= 20 && u16(data + 16) == 0) {
        // Ordinary COFF object (no optional header).
        const auto sections = u16(data + 2);
        if (sections && sections <= (size - 20) / 40)
            target = find_target(Format::pe, u16(data));
    }
    return target ? target->name : nullptr;
}
