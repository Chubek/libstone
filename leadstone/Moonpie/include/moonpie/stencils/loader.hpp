#pragma once

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>
#include <elfio/elfio.hpp>
#include "../portable/hedley.h"

namespace moonpie::stencils {

struct StencilCode {
    std::vector<std::uint8_t> code;
    std::string symbol_name;
};

class StencilError : public std::runtime_error {
public:
    explicit StencilError(const std::string& message)
        : std::runtime_error(message) {}
};

inline StencilCode load_stencil(const std::string& object_file, const std::string& symbol) {
    ELFIO::elfio reader;
    if (!reader.load(object_file)) {
        throw StencilError("failed to load stencil object: " + object_file);
    }

    const ELFIO::section* symbol_table = nullptr;
    for (const auto& section : reader.sections) {
        if (section->get_type() == ELFIO::SHT_SYMTAB) {
            symbol_table = section.get();
            break;
        }
    }
    if (symbol_table == nullptr) {
        throw StencilError("no symbol table found in stencil object");
    }

    ELFIO::const_symbol_section_accessor accessor(reader, symbol_table);
    for (unsigned int index = 0; index < accessor.get_symbols_num(); ++index) {
        std::string name;
        ELFIO::Elf64_Addr value = 0;
        ELFIO::Elf_Xword size = 0;
        unsigned char bind = 0;
        unsigned char type = 0;
        unsigned char other = 0;
        ELFIO::Elf_Half section_index = 0;

        accessor.get_symbol(index, name, value, size, bind, type, section_index, other);
        if (name != symbol) {
            continue;
        }
        if (section_index >= reader.sections.size()) {
            throw StencilError("stencil symbol has invalid section index");
        }

        const auto* section = reader.sections[section_index];
        const char* data = section->get_data();
        if (data == nullptr) {
            throw StencilError("stencil section has no data");
        }
        if (value + size > section->get_size()) {
            throw StencilError("stencil symbol exceeds section bounds");
        }

        const auto begin = reinterpret_cast<const std::uint8_t*>(data) + value;
        return StencilCode{std::vector<std::uint8_t>(begin, begin + size), symbol};
    }

    throw StencilError("stencil symbol not found: " + symbol);
}

inline std::vector<std::string> builtin_stencil_symbols() {
    return {
        "moonpie_stencil_fast_add",
        "moonpie_stencil_fast_multiply",
        "moonpie_stencil_dyncall_invoke",
        "moonpie_stencil_ffi_dyncall",
        "moonpie_stencil_serialize_copy",
        "moonpie_stencil_serialize_string",
        "moonpie_stencil_ffi_lookup",
        "moonpie_stencil_ffi_has_symbol",
        "moonpie_stencil_syscall_passthrough",
        "moonpie_stencil_process_run"
    };
}

} // namespace moonpie::stencils
