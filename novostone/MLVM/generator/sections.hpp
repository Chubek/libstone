#pragma once

#include "../ir/compiler_detail.hpp"

#include <algorithm>
#include <bit>
#include <cstdint>
#include <cmath>
#include <limits>
#include <map>
#include <vector>

namespace mlvm::ilkern::detail::generator_sections {

using Node = const mlvm_k_value *;
using Text = std::string_view;
using Bytes = std::vector<std::uint8_t>;

inline std::vector<Node> sequence(Node value, Text name, bool required = true)
{
    if ((!value && required) || (value && value->kind != MLVM_K_ARRAY))
        throw std::invalid_argument(std::string(name) + " must be an array");
    return items(value);
}

inline long long number(Node value, Text name)
{
    if (!value || value->kind != MLVM_K_INTEGER)
        throw std::invalid_argument(std::string(name) + " must be an integer");
    return value->as.integer;
}

inline std::uint64_t unsigned_number(Node value, Text name)
{
    const auto signed_value = number(value, name);
    if (signed_value < 0)
        throw std::invalid_argument(std::string(name) + " must be nonnegative");
    return static_cast<std::uint64_t>(signed_value);
}

inline Text required_text(Node value, Text label)
{
    if (text(value).empty())
        throw std::invalid_argument(std::string(label) + " must be a nonempty string");
    return text(value);
}

inline bool big_endian(Node source)
{
    const auto value = get(source, "endianness");
    const auto order = text(value, value ? "" : "little");
    if (order != "big" && order != "little")
        throw std::invalid_argument("endianness must be little or big");
    return order == "big";
}

inline void fixed(Bytes &out, std::uint64_t value, unsigned size, bool big = false)
{
    for (unsigned i = 0; i < size; ++i)
        out.push_back(static_cast<std::uint8_t>(value >> (8 * (big ? size - i - 1 : i))));
}

inline void uleb(Bytes &out, std::uint64_t value)
{
    do {
        const auto digit = static_cast<std::uint8_t>(value & 127);
        value >>= 7;
        out.push_back(digit | (value ? 128 : 0));
    } while (value);
}

inline void sleb(Bytes &out, std::int64_t value)
{
    bool more;
    do {
        const auto digit = static_cast<std::uint8_t>(value & 127);
        value >>= 7;
        more = value != (digit & 64 ? -1 : 0);
        out.push_back(digit | (more ? 128 : 0));
    } while (more);
}

inline void c_string(Bytes &out, Text value)
{
    out.insert(out.end(), value.begin(), value.end());
    out.push_back(0);
}

inline Value section(Text name, const Bytes &bytes)
{
    auto encoded = array();
    for (auto byte : bytes)
        push(encoded.get(), integer(byte));
    auto value = object();
    put(value.get(), "section", string(name));
    put(value.get(), "bytes", std::move(encoded));
    put(value.get(), "size", integer(bytes.size()));
    return value;
}

struct Constant {
    Text type;
    Node value;
    unsigned alignment;
    Bytes bytes;
};

inline Constant read_constant(Node input, bool big)
{
    const auto typed = input->kind == MLVM_K_OBJECT;
    const auto value = typed ? get(input, "value") : input;
    if (!value)
        throw std::invalid_argument("constant record requires value");
    Text type;
    if (typed)
        type = required_text(get(input, "type"), "constant type");
    else if (value->kind == MLVM_K_INTEGER)
        type = "i64";
    else if (value->kind == MLVM_K_NUMBER)
        type = "f64";
    else if (value->kind == MLVM_K_STRING)
        type = "string";
    else if (value->kind == MLVM_K_BOOL)
        type = "bool";
    unsigned align = 1;
    Bytes bytes;
    if (type == "string" && value->kind == MLVM_K_STRING) {
        c_string(bytes, text(value));
    } else if (type == "bool" && value->kind == MLVM_K_BOOL) {
        bytes.push_back(value->as.boolean ? 1 : 0);
    } else if (type == "f32" || type == "f64") {
        if (value->kind != MLVM_K_NUMBER)
            throw std::invalid_argument("floating constant value must be a floating number");
        const auto numeric = value->as.number;
        if (type == "f32") {
            if (std::isfinite(numeric) && std::abs(numeric) > std::numeric_limits<float>::max())
                throw std::invalid_argument("f32 constant exceeds the finite f32 range");
            align = 4;
            fixed(bytes, std::bit_cast<std::uint32_t>(static_cast<float>(numeric)), align, big);
        } else {
            align = 8;
            fixed(bytes, std::bit_cast<std::uint64_t>(static_cast<double>(numeric)), align, big);
        }
    } else {
        if (type == "i8") align = 1;
        else if (type == "i16") align = 2;
        else if (type == "i32") align = 4;
        else if (type == "i64") align = 8;
        else throw std::invalid_argument("unsupported constant type or value kind: " + std::string(type));
        const auto numeric = number(value, "integer constant");
        if (align < 8) {
            const auto upper = 1LL << (align * 8 - 1);
            if (numeric < -upper || numeric >= upper)
                throw std::invalid_argument("integer constant is out of range for " + std::string(type));
        }
        fixed(bytes, static_cast<std::uint64_t>(numeric), align, big);
    }
    return {type, value, align, std::move(bytes)};
}

inline Value constant_pool(Text operation, Node source)
{
    auto input = get(source, "constants");
    if (!input)
        input = get(source, "constant_pool");
    const bool big = big_endian(source);
    std::map<std::pair<Text, Bytes>, size_t> entries;
    auto pool = array();
    auto index_map = array();
    auto labels = array();
    Bytes bytes;
    unsigned alignment = 1;
    for (auto item : sequence(input, "constants")) {
        const auto constant = read_constant(item, big);
        const auto [index, inserted] = entries.try_emplace({constant.type, constant.bytes}, entries.size());
        const auto id = index->second;
        push(index_map.get(), integer(id));
        if (!inserted)
            continue;
        auto entry = object();
        put(entry.get(), "type", string(constant.type));
        put(entry.get(), "value", clone(constant.value));
        put(entry.get(), "id", integer(id));
        const auto label = ".LC" + std::to_string(id);
        if (operation == "assign_labels" || operation == "emit_data_section") {
            put(entry.get(), "label", string(label));
            auto mapping = object();
            put(mapping.get(), "id", integer(id));
            put(mapping.get(), "label", string(label));
            if (operation == "emit_data_section") {
                alignment = std::max(alignment, constant.alignment);
                const auto pad = (constant.alignment - bytes.size() % constant.alignment) % constant.alignment;
                bytes.resize(bytes.size() + pad, 0);
                put(mapping.get(), "offset", integer(bytes.size()));
                bytes.insert(bytes.end(), constant.bytes.begin(), constant.bytes.end());
            }
            push(labels.get(), std::move(mapping));
        }
        push(pool.get(), std::move(entry));
    }
    auto value = operation == "emit_data_section" ? section(".rodata", bytes) : object();
    if (operation == "emit_data_section")
        put(value.get(), "alignment", integer(alignment));
    put(value.get(), "constant_pool", std::move(pool));
    put(value.get(), "index_map", std::move(index_map));
    if (labels->as.array.len || operation == "assign_labels" || operation == "emit_data_section")
        put(value.get(), "label_map", std::move(labels));
    return value;
}

struct ExceptionRange {
    std::uint64_t start, end, landing_pad;
    Node record;
};

inline ExceptionRange read_range(Node source)
{
    const auto start = unsigned_number(get(source, "start"), "range start");
    const auto end = unsigned_number(get(source, "end"), "range end");
    const auto landing_pad = get(source, "landing_pad");
    if (start >= end)
        throw std::invalid_argument("try range end must follow the start");
    return {start, end, landing_pad ? unsigned_number(landing_pad, "landing pad") : 0, source};
}

inline Value exception_table(Text operation, Node source)
{
    auto value = object();
    if (operation == "build_try_range") {
        const auto range = read_range(source);
        put(value.get(), "start", integer(range.start));
        put(value.get(), "end", integer(range.end));
        put(value.get(), "length", integer(range.end - range.start));
        put(value.get(), "landing_pad", integer(range.landing_pad));
        return value;
    }
    if (operation == "build_catch_clause") {
        const auto landing_pad = unsigned_number(get(source, "landing_pad"), "landing pad");
        if (!landing_pad)
            throw std::invalid_argument("catch clause requires a nonzero landing pad");
        const auto type = get(source, "type");
        if (type && type->kind != MLVM_K_NULL && text(type).empty())
            throw std::invalid_argument("catch type must be null (catch-all) or a symbol name");
        put(value.get(), "landing_pad", integer(landing_pad));
        put(value.get(), "kind", string(!type || type->kind == MLVM_K_NULL ? "catch_all" : "typed"));
        put(value.get(), "type", clone(type));
        return value;
    }
    std::vector<ExceptionRange> ranges;
    for (auto record : sequence(get(source, "ranges"), "ranges"))
        ranges.push_back(read_range(record));
    std::stable_sort(ranges.begin(), ranges.end(), [](const auto &left, const auto &right) {
        return std::pair{left.start, left.end} < std::pair{right.start, right.end};
    });
    if (operation == "sort_ranges") {
        auto output = array();
        for (const auto &range : ranges)
            push(output.get(), clone(range.record));
        put(value.get(), "ranges", std::move(output));
        return value;
    }

    // Itanium EH ABI LSDAs: function-relative LPStart, no type table and
    // ULEB128 call-site fields. Action 0 designates an untyped cleanup.
    Bytes sites;
    std::uint64_t prior_end = 0;
    for (const auto &range : ranges) {
        if (range.start < prior_end)
            throw std::invalid_argument("LSDA call-site ranges overlap");
        if (const auto action = get(range.record, "action"); action && number(action, "action") != 0)
            throw std::invalid_argument("LSDA emission supports cleanup actions only");
        if (const auto catches = get(range.record, "catches");
            catches && (catches->kind != MLVM_K_ARRAY || catches->as.array.len))
            throw std::invalid_argument("LSDA emission does not support catch type tables");
        prior_end = range.end;
        uleb(sites, range.start);
        uleb(sites, range.end - range.start);
        uleb(sites, range.landing_pad);
        uleb(sites, 0);
    }
    Bytes bytes{0xff, 0xff, 0x01};
    uleb(bytes, sites.size());
    bytes.insert(bytes.end(), sites.begin(), sites.end());
    value = section(".gcc_except_table", bytes);
    put(value.get(), "call_site_count", integer(ranges.size()));
    return value;
}

} // namespace mlvm::ilkern::detail::generator_sections
