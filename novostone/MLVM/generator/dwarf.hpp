#pragma once

#include "sections.hpp"

namespace mlvm::ilkern::detail::generator_sections {

inline Value dwarf_line(Node source)
{
    const auto entries = sequence(get(source, "source_map"), "source_map");
    const bool big = big_endian(source);
    const auto width_arg = get(source, "address_size");
    const auto width = width_arg ? number(width_arg, "address_size") : 8;
    if (width != 4 && width != 8)
        throw std::invalid_argument("DWARF address_size must be 4 or 8");
    if (entries.empty())
        throw std::invalid_argument("DWARF line program requires at least one source-map row");
    std::map<Text, size_t> files;
    std::vector<Text> file_names;
    for (const auto row : entries) {
        const auto location = get(row, "location");
        const auto file = required_text(get(location ? location : row, "file"), "file");
        if (files.emplace(file, files.size() + 1).second)
            file_names.push_back(file);
    }
    // DWARF v4 line number program prologue: min inst length, max ops per
    // instruction, initial is_stmt, line_base, line_range, opcode_base.
    Bytes header{1, 1, 1, 0xfb, 14, 13,
                 0, 1, 1, 1, 1, 0, 0, 0, 1, 0, 0, 1, // standard opcode arities
                 0}; // no directory table entries
    for (const auto file : file_names) {
        c_string(header, file);
        header.insert(header.end(), {0, 0, 0}); // directory index, timestamp, file size
    }
    header.push_back(0);

    const auto first_address = unsigned_number(get(entries.front(), "address"), "address");
    Bytes program{0, static_cast<std::uint8_t>(width + 1), 2}; // DW_LNE_set_address
    fixed(program, first_address, static_cast<unsigned>(width), big);
    std::uint64_t address = first_address, file_index = 1, column = 0;
    long long line = 1;
    for (const auto row : entries) {
        const auto next_address = unsigned_number(get(row, "address"), "address");
        const auto location = get(row, "location") ? get(row, "location") : row;
        const auto next_line = number(get(location, "line"), "line");
        const auto column_arg = get(location, "column");
        const auto next_column = column_arg ? unsigned_number(column_arg, "column") : 0;
        const auto next_file = files.at(text(get(location, "file")));
        if (next_line <= 0 || next_address < address || (width == 4 && next_address > UINT32_MAX))
            throw std::invalid_argument("DWARF row requires positive line and ordered in-range address");
        if (next_address != address) {
            program.push_back(2); // DW_LNS_advance_pc
            uleb(program, next_address - address);
            address = next_address;
        }
        if (next_line != line) {
            program.push_back(3); // DW_LNS_advance_line
            sleb(program, next_line - line);
            line = next_line;
        }
        if (next_file != file_index) {
            program.push_back(4); // DW_LNS_set_file
            uleb(program, next_file);
            file_index = next_file;
        }
        if (next_column != column) {
            program.push_back(5); // DW_LNS_set_column
            uleb(program, next_column);
            column = next_column;
        }
        program.push_back(1); // DW_LNS_copy
    }
    const auto end_arg = get(source, "end_address");
    const auto end = end_arg ? unsigned_number(end_arg, "end_address") : address + 1;
    if (end <= address || (width == 4 && end > UINT32_MAX))
        throw std::invalid_argument("DWARF end_address must follow the final mapped address");
    program.push_back(2);
    uleb(program, end - address);
    program.insert(program.end(), {0, 1, 1}); // DW_LNE_end_sequence
    const auto length = 6 + header.size() + program.size();
    if (length >= 0xfffffff0u)
        throw std::invalid_argument("DWARF section exceeds the supported DWARF32 range");
    Bytes bytes;
    fixed(bytes, length, 4, big);
    fixed(bytes, 4, 2, big);
    fixed(bytes, header.size(), 4, big);
    bytes.insert(bytes.end(), header.begin(), header.end());
    bytes.insert(bytes.end(), program.begin(), program.end());
    auto value = section(".debug_line", bytes);
    put(value.get(), "version", integer(4));
    put(value.get(), "address_size", integer(width));
    put(value.get(), "row_count", integer(entries.size()));
    return value;
}

inline Value dwarf_macros(Node source)
{
    Bytes bytes;
    size_t files = 0;
    for (const auto entry : sequence(get(source, "macros"), "macros")) {
        const auto op = required_text(get(entry, "kind"), "macro kind");
        if (op == "end_file") {
            if (!files)
                throw std::invalid_argument("DWARF macro end_file has no matching start_file");
            bytes.push_back(4); // DW_MACINFO_end_file
            --files;
            continue;
        }
        const auto line = unsigned_number(get(entry, "line"), "macro line");
        if (op == "start_file") {
            const auto index = unsigned_number(get(entry, "file"), "macro file index");
            if (!index)
                throw std::invalid_argument("DWARF macro file index is one-based");
            bytes.push_back(3); // DW_MACINFO_start_file
            uleb(bytes, line);
            uleb(bytes, index);
            ++files;
            continue;
        }
        if (op != "define" && op != "undef")
            throw std::invalid_argument("unsupported DWARF macro record: " + std::string(op));
        const auto definition = required_text(get(entry, "text"), "macro text");
        if (definition.find_first_of("\r\n") != Text::npos)
            throw std::invalid_argument("DWARF macro text must be on one line");
        bytes.push_back(op == "define" ? 1 : 2);
        uleb(bytes, line);
        c_string(bytes, definition);
    }
    if (files)
        throw std::invalid_argument("DWARF macro file scope was not closed");
    bytes.push_back(0);
    auto value = section(".debug_macinfo", bytes);
    put(value.get(), "version", integer(4));
    return value;
}

inline Value dwarf_die(Text op, Node source)
{
    const bool scopes = op == "emit_scope_info";
    const bool big = big_endian(source);
    const auto width_arg = get(source, "address_size");
    const auto width = width_arg ? number(width_arg, "address_size") : 8;
    if (width != 4 && width != 8)
        throw std::invalid_argument("DWARF address_size must be 4 or 8");
    constexpr unsigned compile_unit = 0x11, subprogram = 0x2e, lexical_block = 0x0b, base_type = 0x24;
    constexpr unsigned at_name = 0x03, at_low_pc = 0x11, at_high_pc = 0x12,
                       at_encoding = 0x3e, at_byte_size = 0x0b;
    constexpr unsigned form_addr = 0x01, form_data8 = 0x07, form_string = 0x08, form_data1 = 0x0b;
    Bytes abbreviations;
    const auto abbreviation = [&](unsigned code, unsigned tag, bool children,
                                  std::initializer_list<std::pair<unsigned, unsigned>> attributes) {
        uleb(abbreviations, code);
        uleb(abbreviations, tag);
        abbreviations.push_back(children ? 1 : 0);
        for (const auto &[attribute, form] : attributes) {
            uleb(abbreviations, attribute);
            uleb(abbreviations, form);
        }
        abbreviations.insert(abbreviations.end(), {0, 0});
    };
    abbreviation(1, compile_unit, true, {{at_name, form_string}});
    if (scopes) {
        abbreviation(2, subprogram, true,
                     {{at_name, form_string}, {at_low_pc, form_addr}, {at_high_pc, form_data8}});
        abbreviation(3, lexical_block, true, {{at_low_pc, form_addr}, {at_high_pc, form_data8}});
    } else {
        abbreviation(2, base_type, false,
                     {{at_name, form_string}, {at_encoding, form_data1}, {at_byte_size, form_data1}});
    }
    abbreviations.push_back(0);

    Bytes dies{1}; // abbreviation 1, compilation unit
    c_string(dies, required_text(get(source, "unit"), "compilation unit name"));
    size_t count = 0;
    if (scopes) {
        const auto emit_scope = [&](auto &&self, Node item, std::uint64_t lower,
                                    std::uint64_t upper, unsigned depth) -> void {
            if (depth > 64 || ++count > 100000)
                throw std::invalid_argument("DWARF scope tree exceeds its supported size");
            const auto start = unsigned_number(get(item, "start"), "scope start address");
            const auto end = unsigned_number(get(item, "end"), "scope end address");
            if (start >= end || start < lower || end > upper || (width == 4 && end > UINT32_MAX))
                throw std::invalid_argument("DWARF scope range must fit the address size and parent range");
            dies.push_back(depth == 0 ? 2 : 3);
            if (depth == 0)
                c_string(dies, required_text(get(item, "name"), "subprogram name"));
            fixed(dies, start, static_cast<unsigned>(width), big);
            fixed(dies, end - start, 8, big);
            for (const auto child : sequence(get(item, "scopes"), "nested lexical scopes", false))
                self(self, child, start, end, depth + 1);
            dies.push_back(0);
        };
        for (const auto scope : sequence(get(source, "scopes"), "scopes"))
            emit_scope(emit_scope, scope, 0, UINT64_MAX, 0);
    } else {
        for (const auto type : sequence(get(source, "types"), "types")) {
            const auto encoding = required_text(get(type, "encoding"), "encoding");
            constexpr std::pair<Text, unsigned> encodings[] = {
                {"address", 1}, {"boolean", 2}, {"complex_float", 3}, {"float", 4},
                {"signed", 5}, {"signed_char", 6}, {"unsigned", 7}, {"unsigned_char", 8}
            };
            const auto code = std::ranges::find(encodings, encoding, &std::pair<Text, unsigned>::first);
            const auto size = unsigned_number(get(type, "size"), "type size");
            if (code == std::end(encodings) || size == 0 || size > 255)
                throw std::invalid_argument("unsupported DWARF base type encoding or size");
            dies.push_back(2);
            c_string(dies, required_text(get(type, "name"), "type name"));
            dies.push_back(static_cast<std::uint8_t>(code->second));
            dies.push_back(static_cast<std::uint8_t>(size));
            ++count;
        }
    }
    dies.push_back(0); // end of compilation unit children
    if (dies.size() >= 0xfffffff0u - 7)
        throw std::invalid_argument("DWARF DIEs exceed the supported DWARF32 range");
    Bytes bytes;
    fixed(bytes, dies.size() + 7, 4, big);
    fixed(bytes, 4, 2, big);
    fixed(bytes, 0, 4, big); // offset into the companion .debug_abbrev section
    fixed(bytes, width, 1);
    bytes.insert(bytes.end(), dies.begin(), dies.end());
    auto value = section(".debug_info", bytes);
    put(value.get(), "abbreviations", section(".debug_abbrev", abbreviations));
    put(value.get(), "version", integer(4));
    put(value.get(), "die_count", integer(count));
    return value;
}

} // namespace mlvm::ilkern::detail::generator_sections
