#include "skemata/skemata.hpp"

#include "parser_bridge.h"

#include <memory>
#include <stdexcept>

namespace skemata {
namespace {

std::runtime_error parse_error(std::string message, std::size_t offset)
{
    return std::runtime_error("SkML: " + message + " at byte " + std::to_string(offset));
}

} // namespace

Format parse(std::string_view input)
{
    if (const auto offset = input.find('\0'); offset != std::string_view::npos)
        throw parse_error("embedded NUL", offset);

    const std::string source(input);
    skml_parse_error error{};
    const std::unique_ptr<skml_parse_tree, decltype(&skml_parse_tree_destroy)> tree(
        skml_parse_tree_create(source.c_str(), &error), skml_parse_tree_destroy);
    if (!tree)
        throw parse_error(error.message, error.offset);

    const auto name = skml_parse_tree_name(tree.get());
    Format format{std::string(name.data, name.length), {}};
    const auto count = skml_parse_tree_aspect_count(tree.get());
    for (std::size_t i = 0; i < count; ++i) {
        const auto aspect = skml_parse_tree_aspect(tree.get(), i);
        const auto [entry, inserted] = format.aspects.try_emplace(
            std::string(aspect.key.data, aspect.key.length), aspect.value.data, aspect.value.length);
        if (!inserted)
            throw parse_error("duplicate aspect '" + entry->first + "'", aspect.offset);
    }
    return format;
}

} // namespace skemata
