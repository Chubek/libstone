#pragma once

#include "../generator/sections.hpp"
#include "../memory/layout.h"
#include "../runtime/execute.h"
#include "linking.hpp"

namespace mlvm::ilkern::detail::interop_kernels {

struct Member {
    Text name;
    Text type;
};

inline size_t member_width(Text type)
{
    if (type == "bool" || type == "i8") return 1;
    if (type == "i16") return 2;
    if (type == "i32" || type == "f32") return 4;
    if (type == "i64" || type == "f64") return 8;
    throw std::invalid_argument("unsupported object field type: " + std::string(type));
}

inline Value unbox_field(Text type, std::uint64_t bits, size_t width)
{
    if (type == "f32")
        return owned(mlvm_k_number(std::bit_cast<float>(static_cast<std::uint32_t>(bits))));
    if (type == "f64")
        return owned(mlvm_k_number(std::bit_cast<double>(bits)));
    if (type == "bool") {
        if (bits > 1)
            throw std::invalid_argument("boxed boolean must use byte 0 or 1");
        return boolean(bits != 0);
    }
    const auto count = width * 8;
    if (count < 64 && (bits & (std::uint64_t{1} << (count - 1))))
        bits |= UINT64_MAX << count;
    return integer(std::bit_cast<std::int64_t>(bits));
}

inline Value object_protocol(Text operation, Node source)
{
    auto value = object();
    if (operation == "resolve_method") {
        const char *error = nullptr;
        Value implementation(mlvm_runtime_class_lookup("resolve_virtual", source, nullptr, nullptr, &error));
        if (!implementation)
            throw std::invalid_argument(error ? error : "cannot resolve object method");
        put(value.get(), "implementation", std::move(implementation));
        return value;
    }

    const auto type = object_field(source, "object_type");
    const auto type_name = name(type, "name");
    const auto fields = sequence(get(type, "fields"), "object fields");
    if (fields.size() > 4096)
        throw std::invalid_argument("object type exceeds the supported field count");
    Names members;
    std::vector<Member> definition;
    std::vector<mlvm_memory_layout> layouts;
    for (auto field : fields) {
        const auto field_name = name(field, "name");
        const auto field_type = name(field, "type");
        if (!members.insert(field_name).second)
            throw std::invalid_argument("duplicate object member: " + std::string(field_name));
        const auto width = member_width(field_type);
        const auto alignment = get(field, "alignment") ? nonnegative(field, "alignment") : width;
        if (alignment > 64)
            throw std::invalid_argument("object member alignment must not exceed 64 bytes");
        definition.push_back({field_name, field_type});
        layouts.push_back({width, static_cast<size_t>(alignment)});
    }
    std::vector<size_t> offsets(fields.size());
    mlvm_memory_layout layout{};
    if (!mlvm_memory_layout_struct(layouts.data(), layouts.size(), offsets.data(), offsets.size(), &layout))
        throw std::invalid_argument("invalid object member alignment or aggregate size");
    const bool big = generator_sections::big_endian(source);
    put(value.get(), "type", string(type_name));
    put(value.get(), "endianness", string(big ? "big" : "little"));
    put(value.get(), "size", integer(layout.size));
    put(value.get(), "alignment", integer(layout.alignment));

    if (operation == "adapt_layout") {
        auto output = array();
        for (size_t i = 0; i < definition.size(); ++i) {
            auto field = clone(fields[i]);
            put(field.get(), "offset", integer(offsets[i]));
            put(field.get(), "size", integer(layouts[i].size));
            push(output.get(), std::move(field));
        }
        put(value.get(), "fields", std::move(output));
    } else if (operation == "box_object") {
        const auto input = object_field(source, "fields");
        if (input->as.object.len != definition.size())
            throw std::invalid_argument("box fields must match the declared object type");
        generator_sections::Bytes bytes(layout.size, 0);
        for (size_t i = 0; i < definition.size(); ++i) {
            const auto &member = definition[i];
            const auto field = get(input, member.name);
            if (!field)
                throw std::invalid_argument("missing object field: " + std::string(member.name));
            auto typed = object();
            put(typed.get(), "type", string(member.type));
            put(typed.get(), "value", clone(field));
            const auto encoded = generator_sections::read_constant(typed.get(), big);
            std::ranges::copy(encoded.bytes, bytes.begin() + offsets[i]);
        }
        auto output = array();
        for (auto byte : bytes)
            push(output.get(), integer(byte));
        put(value.get(), "bytes", std::move(output));
    } else {
        const auto input = sequence(get(source, "bytes"), "boxed bytes");
        if (input.size() != layout.size)
            throw std::invalid_argument("boxed bytes do not match the declared layout size");
        generator_sections::Bytes bytes;
        for (auto byte : input) {
            if (!kind(byte, MLVM_K_INTEGER) || byte->as.integer < 0 || byte->as.integer > 255)
                throw std::invalid_argument("boxed bytes must contain integers 0–255");
            bytes.push_back(static_cast<std::uint8_t>(byte->as.integer));
        }
        auto output = object();
        for (size_t i = 0; i < definition.size(); ++i) {
            const auto width = layouts[i].size;
            std::uint64_t bits = 0;
            for (size_t j = 0; j < width; ++j) {
                const auto shift = 8 * (big ? width - 1 - j : j);
                bits |= static_cast<std::uint64_t>(bytes[offsets[i] + j]) << shift;
            }
            put(output.get(), definition[i].name, unbox_field(definition[i].type, bits, width));
        }
        put(value.get(), "fields", std::move(output));
    }
    return value;
}

} // namespace mlvm::ilkern::detail::interop_kernels
